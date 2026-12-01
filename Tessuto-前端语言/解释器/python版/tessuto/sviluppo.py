"""Server di sviluppo Tessuto, senza Vite, Node o npm.

Funzioni:

* compila il progetto all'avvio;
* osserva i file `.tessuto` e i contratti `.trama` e ricompila al cambiamento;
* serve il pacchetto compilato con MIME corretti e protezione dal path traversal;
* notifica il browser via Server-Sent Events (`/__tessuto/eventi`): ricarica della pagina
  oppure pannello d'errore con file, riga e colonna;
* mantiene l'ultima compilazione valida se una modifica introduce errori.

L'hot reload conserva lo stato dei componenti? No: questa prima versione ricarica la pagina,
come dichiarato nel piano. La ricarica è affidabile e non dipende da strumenti esterni.
"""

from __future__ import annotations

import json
import mimetypes
import os
import posixpath
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from typing import Optional
from urllib.parse import unquote, urlparse

from .compilatore import compila, individua_ingresso
from .diagnostica import ErroreTessuto, RaccoltaDiagnosi


class StatoSviluppo:
    def __init__(self) -> None:
        self.lucchetto = threading.Lock()
        self.client: list = []
        self.ultimo_errore: Optional[dict] = None
        self.compilazioni = 0
        self.avviato = time.time()

    def aggiungi(self, wfile) -> None:
        with self.lucchetto:
            self.client.append(wfile)

    def rimuovi(self, wfile) -> None:
        with self.lucchetto:
            if wfile in self.client:
                self.client.remove(wfile)

    def invia(self, evento: str, dati: dict) -> None:
        messaggio = f"event: {evento}\ndata: {json.dumps(dati, ensure_ascii=False)}\n\n".encode("utf-8")
        with self.lucchetto:
            client = list(self.client)
        for wfile in client:
            try:
                wfile.write(messaggio)
                wfile.flush()
            except Exception:
                self.rimuovi(wfile)


def _mtime_albero(radice: str, uscita: str) -> dict[str, float]:
    risultato: dict[str, float] = {}
    uscita = os.path.abspath(uscita)
    for cartella, sottocartelle, file in os.walk(radice):
        sottocartelle[:] = [
            c for c in sottocartelle
            if c not in ("__pycache__", ".git", "node_modules", "dist", "distribuzione")
            and os.path.abspath(os.path.join(cartella, c)) != uscita
        ]
        for nome in file:
            if nome.endswith((".tessuto", ".trama", ".toml")):
                percorso = os.path.join(cartella, nome)
                try:
                    risultato[percorso] = os.path.getmtime(percorso)
                except OSError:
                    pass
    return risultato


def _scrivi_pagina_errore(uscita: str, diagnosi: RaccoltaDiagnosi) -> None:
    os.makedirs(uscita, exist_ok=True)
    contenuto = diagnosi.formatta() if diagnosi.voci else "Errore di compilazione sconosciuto."
    html = f"""<!DOCTYPE html>
<html lang="it"><head><meta charset="utf-8"><title>Errore Tessuto</title>
<style>body{{font-family:ui-monospace,monospace;background:#12100e;color:#f2e9dc;padding:40px}}
pre{{white-space:pre-wrap;background:#1b1712;padding:24px;border-radius:12px;border:1px solid #b91c1c;line-height:1.5}}
h1{{color:#e0b070}}</style></head>
<body><h1>Compilazione Tessuto non riuscita</h1><pre>{_escape(contenuto)}</pre>
<script>new EventSource('/__tessuto/eventi').addEventListener('ricarica',()=>location.reload());</script>
</body></html>"""
    with open(os.path.join(uscita, "index.html"), "w", encoding="utf-8") as file:
        file.write(html)


def _escape(testo: str) -> str:
    import html

    return html.escape(testo)


class ServerSviluppo:
    def __init__(
        self,
        ingresso: str,
        uscita: Optional[str] = None,
        porta: int = 5173,
        *,
        osserva: bool = True,
    ) -> None:
        self.ingresso = individua_ingresso(ingresso)
        self.uscita = os.path.abspath(uscita) if uscita else os.path.join(
            os.path.dirname(self.ingresso), "pubblico"
        )
        self.porta = porta
        self.osserva = osserva
        self.stato = StatoSviluppo()
        self.server: Optional[ThreadingHTTPServer] = None
        self._ultima_istantanea: dict[str, float] = {}
        self._fermo = threading.Event()
        self.radice = os.path.dirname(self.ingresso)
        while not os.path.isfile(os.path.join(self.radice, "trama.toml")):
            superiore = os.path.dirname(self.radice)
            if superiore == self.radice:
                break
            self.radice = superiore

    # ------------------------------------------------------------------ compilazione
    def compila(self) -> bool:
        risultato = compila(self.ingresso, self.uscita, sviluppo=True)
        self.stato.compilazioni += 1
        if risultato.riuscita:
            self.stato.ultimo_errore = None
            self.stato.invia("ricarica", {"tempo": time.time()})
            return True
        diagnosi = risultato.diagnosi
        primo = diagnosi.errori[0] if diagnosi.errori else None
        self.stato.ultimo_errore = {
            "messaggio": diagnosi.formatta() if diagnosi.voci else "Errore sconosciuto",
            "file": primo.posizione.file if primo and primo.posizione else "",
            "riga": primo.posizione.riga if primo and primo.posizione else 0,
            "colonna": primo.posizione.colonna if primo and primo.posizione else 0,
            "codice": primo.codice if primo else "TS-0801",
        }
        self.stato.invia("errore-compilazione", self.stato.ultimo_errore)
        if not os.path.isfile(os.path.join(self.uscita, "index.html")):
            _scrivi_pagina_errore(self.uscita, diagnosi)
        return False

    # ------------------------------------------------------------------ osservazione
    def _ciclo_osservazione(self) -> None:
        self._ultima_istantanea = _mtime_albero(self.radice, self.uscita)
        while not self._fermo.wait(0.45):
            nuova = _mtime_albero(self.radice, self.uscita)
            if nuova != self._ultima_istantanea:
                self._ultima_istantanea = nuova
                self.compila()

    # ------------------------------------------------------------------ server
    def avvia(self, in_secondo_piano: bool = False) -> ThreadingHTTPServer:
        self.compila()
        gestore = self

        class Gestore(BaseHTTPRequestHandler):
            server_version = "TessutoDev/0.2"

            def log_message(self, formato: str, *argomenti) -> None:
                pass

            def do_GET(self) -> None:  # noqa: N802
                percorso = unquote(urlparse(self.path).path)
                if percorso == "/__tessuto/eventi":
                    self._eventi()
                    return
                if percorso == "/__tessuto/stato":
                    self._json({
                        "ok": gestore.stato.ultimo_errore is None,
                        "errori": gestore.stato.ultimo_errore,
                        "compilazioni": gestore.stato.compilazioni,
                        "ingresso": gestore.ingresso,
                        "uscita": gestore.uscita,
                    })
                    return
                self._statico(percorso)

            def _eventi(self) -> None:
                self.send_response(200)
                self.send_header("Content-Type", "text/event-stream; charset=utf-8")
                self.send_header("Cache-Control", "no-cache")
                self.send_header("Connection", "keep-alive")
                self.end_headers()
                gestore.stato.aggiungi(self.wfile)
                try:
                    self.wfile.write(b"event: pronto\ndata: {}\n\n")
                    self.wfile.flush()
                    if gestore.stato.ultimo_errore:
                        dati = json.dumps(gestore.stato.ultimo_errore, ensure_ascii=False)
                        self.wfile.write(f"event: errore-compilazione\ndata: {dati}\n\n".encode())
                        self.wfile.flush()
                    while not gestore._fermo.wait(20):
                        self.wfile.write(b": battito\n\n")
                        self.wfile.flush()
                except Exception:
                    pass
                finally:
                    gestore.stato.rimuovi(self.wfile)

            def _json(self, dati: dict) -> None:
                corpo = json.dumps(dati, ensure_ascii=False).encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "application/json; charset=utf-8")
                self.send_header("Content-Length", str(len(corpo)))
                self.end_headers()
                self.wfile.write(corpo)

            def _statico(self, percorso: str) -> None:
                if percorso in ("/", ""):
                    percorso = "/index.html"
                relativo = posixpath.normpath(percorso).lstrip("/")
                if relativo.startswith(".."):
                    self.send_error(403)
                    return
                completo = os.path.join(gestore.uscita, relativo)
                if not os.path.isfile(completo):
                    # fallback per percorsi lato client (hash router): servire l'indice
                    completo = os.path.join(gestore.uscita, "index.html")
                    if not os.path.isfile(completo):
                        self.send_error(404)
                        return
                tipo, _ = mimetypes.guess_type(completo)
                with open(completo, "rb") as file:
                    corpo = file.read()
                self.send_response(200)
                self.send_header("Content-Type", (tipo or "application/octet-stream") + (
                    "; charset=utf-8" if tipo and tipo.startswith("text/") else ""
                ))
                self.send_header("Content-Length", str(len(corpo)))
                self.send_header("Cache-Control", "no-store")
                self.end_headers()
                self.wfile.write(corpo)

        self.server = ThreadingHTTPServer(("127.0.0.1", self.porta), Gestore)
        self.porta = self.server.server_address[1]
        if self.osserva:
            threading.Thread(target=self._ciclo_osservazione, daemon=True).start()
        if in_secondo_piano:
            threading.Thread(target=self.server.serve_forever, daemon=True).start()
        return self.server

    def servi(self) -> None:
        server = self.avvia()
        print(f"Tessuto in sviluppo: http://127.0.0.1:{self.porta}/")
        print(f"  ingresso: {self.ingresso}")
        print(f"  uscita:   {self.uscita}")
        print("  Premi Ctrl+C per fermare.")
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            print("\nArresto.")
        finally:
            self.chiudi()

    def chiudi(self) -> None:
        self._fermo.set()
        if self.server is not None:
            try:
                self.server.shutdown()
                self.server.server_close()
            except Exception:
                pass


def avvia_sviluppo(ingresso: str, uscita: Optional[str] = None, porta: int = 5173) -> None:
    ServerSviluppo(ingresso, uscita, porta).servi()

"""Rappresentazione intermedia (IR) di Tessuto.

L'IR è il contratto fra semantica e generatore di codice. È composta da dizionari
JSON-serializzabili con un campo `t` che indica l'operazione:

* espressioni: `lit`, `testo`, `rif`, `acc`, `ind`, `bin`, `un`, `call`, `ponte`,
  `funzione`, `lista`, `record`, `mappa`, `lambda`, `sel`;
* istruzioni: `aggiorna`, `locale`, `se`, `per`, `ripeti`, `mentre`, `scegli`, `prova`,
  `lancia`, `emetti`, `naviga`, `restituisci`, `ferma`, `continua`, `espr`;
* interfaccia: `el`, `testo`, `se`, `per`, `scegli`, `slot`, `dinamico`, `comp`;
* stile: già tradotto in CSS con ambito, più i metadati dei token.

Il generatore non consulta più l'AST: qualunque informazione necessaria alla generazione è
stata risolta qui. Questo rende l'IR ispezionabile (`trama tessuto ir file.tessuto`) e
permette di cambiare il target senza toccare la semantica.
"""

from __future__ import annotations

import decimal
import hashlib
import json
import os
from dataclasses import dataclass, field
from typing import Any, Optional

from . import VERSIONE_IR, ast
from .primitivi import PRIMITIVI, PROPRIETA_COMUNI
from .semantica import Analisi, ComponenteAnalizzato, SerbatoioAnalizzato, tipo_base, tipo_elemento
from .stile import PROPRIETA, genera_css, genera_css_tema


class ErroreIR(Exception):
    pass


def _chiave(componente: ComponenteAnalizzato) -> str:
    percorso = componente.modulo.percorso if componente.modulo else componente.nome
    return f"{percorso}::{componente.nome}"


def _scope(componente: ComponenteAnalizzato) -> str:
    materia = _chiave(componente).encode("utf-8")
    return "a" + hashlib.sha1(materia).hexdigest()[:9]


def _nome_file(componente: ComponenteAnalizzato) -> str:
    return componente.ast.posizione.file or (componente.modulo.percorso if componente.modulo else "")


class CostruttoreIR:
    """Trasforma un'`Analisi` semantica in un albero IR completo."""

    def __init__(self, analisi: Analisi) -> None:
        self.analisi = analisi
        self.componenti: dict[str, dict[str, Any]] = {}
        self.chiavi: dict[int, str] = {}
        self.scope: dict[int, str] = {}
        self.nomi_componenti: dict[str, str] = {}
        self.avvisi: list[str] = []

    # ------------------------------------------------------------------ espressioni
    def espressione(self, nodo: Optional[ast.NodoTessuto]) -> dict[str, Any]:
        if nodo is None:
            return {"t": "lit", "v": None}
        if isinstance(nodo, ast.Letterale):
            valore = nodo.valore
            if hasattr(valore, "a_python"):
                valore = valore.a_python()
            if isinstance(valore, decimal.Decimal):
                valore = float(valore)
            elif hasattr(valore, "isoformat"):
                valore = valore.isoformat()
            return {"t": "lit", "v": valore, "tipo": nodo.tipo}
        if isinstance(nodo, ast.TestoInterpolato):
            parti = []
            for parte in nodo.parti:
                if isinstance(parte, ast.NodoTessuto):
                    parti.append(self.espressione(parte))
                else:
                    parti.append(str(parte))
            return {"t": "testo", "parti": parti}
        if isinstance(nodo, ast.Riferimento):
            risoluzione = getattr(nodo, "risoluzione", None)
            if risoluzione is None:
                raise ErroreIR(f"Riferimento non risolto: {nodo.nome} ({nodo.posizione})")
            if risoluzione[0] == "locale":
                return {"t": "rif", "k": "locale", "n": risoluzione[1]}
            if risoluzione[0] == "proprieta":
                return {"t": "rif", "k": "proprieta", "n": risoluzione[1]}
            if risoluzione[0] == "stato":
                return {"t": "rif", "k": "stato", "n": risoluzione[1]}
            if risoluzione[0] == "derivato":
                return {"t": "rif", "k": "derivato", "n": risoluzione[1]}
            if risoluzione[0] == "azione":
                return {"t": "rif", "k": "azione", "n": risoluzione[1]}
            if risoluzione[0] == "serbatoio":
                return {"t": "rif", "k": "serbatoio", "n": risoluzione[1]}
            if risoluzione[0] == "evento":
                return {"t": "rif", "k": "evento"}
            if risoluzione[0] == "rotta":
                return {"t": "rif", "k": "rotta"}
            if risoluzione[0] == "ponte":
                return {"t": "rif", "k": "ponte", "n": risoluzione[1]}
            if risoluzione[0] == "funzione_globale":
                return {"t": "rif", "k": "funzione_globale", "n": risoluzione[1]}
            if risoluzione[0] == "modulo_funzioni":
                return {"t": "rif", "k": "modulo_funzioni", "n": risoluzione[1]}
            raise ErroreIR(f"Risoluzione sconosciuta {risoluzione!r} per {nodo.nome}")
        if isinstance(nodo, ast.Accesso):
            risoluzione = getattr(nodo, "risoluzione", None)
            base = self.espressione(nodo.oggetto)
            if risoluzione is not None and risoluzione[0] == "serbatoio_campo":
                return {"t": "campo_serbatoio", "serbatoio": risoluzione[1], "n": risoluzione[2]}
            if risoluzione is not None and risoluzione[0] == "serbatoio_azione":
                return {"t": "azione_serbatoio", "serbatoio": risoluzione[1], "n": risoluzione[2]}
            if risoluzione is not None and risoluzione[0] == "contratto":
                return {"t": "riferimento_contratto", "ns": risoluzione[1], "n": risoluzione[2]}
            if risoluzione is not None and risoluzione[0] == "funzione":
                return {"t": "riferimento_funzione", "mod": risoluzione[1], "n": risoluzione[2]}
            if risoluzione is not None and risoluzione[0] == "campo_struttura":
                return {"t": "acc", "o": base, "n": nodo.nome, "facoltativo": nodo.facoltativo}
            if risoluzione is not None and risoluzione[0] == "lista_lunghezza":
                return {"t": "lunghezza", "v": base}
            if risoluzione is not None and risoluzione[0] == "testo_lunghezza":
                return {"t": "lunghezza", "v": base}
            return {"t": "acc", "o": base, "n": nodo.nome, "facoltativo": nodo.facoltativo}
        if isinstance(nodo, ast.Indice):
            return {"t": "ind", "o": self.espressione(nodo.oggetto), "i": self.espressione(nodo.indice)}
        if isinstance(nodo, ast.Binaria):
            return {
                "t": "bin",
                "op": nodo.operatore,
                "s": self.espressione(nodo.sinistra),
                "d": self.espressione(nodo.destra),
            }
        if isinstance(nodo, ast.Unaria):
            return {"t": "un", "op": nodo.operatore, "v": self.espressione(nodo.operando)}
        if isinstance(nodo, ast.Chiamata):
            risoluzione = getattr(nodo, "risoluzione", None)
            argomenti = [
                {"n": a.nome, "v": self.espressione(a.valore)} for a in nodo.argomenti
            ]
            if risoluzione is not None and risoluzione[0] == "ponte":
                contratto = risoluzione[1]
                return {
                    "t": "ponte",
                    "ns": getattr(contratto, "namespace", "api"),
                    "n": contratto.nome,
                    "args": argomenti,
                }
            if risoluzione is not None and risoluzione[0] == "funzione":
                return {"t": "funzione", "mod": risoluzione[1], "n": risoluzione[2], "args": argomenti}
            if risoluzione is not None and risoluzione[0] == "funzione_globale":
                return {"t": "funzione_globale", "n": risoluzione[1], "args": argomenti}
            if risoluzione is not None and risoluzione[0] == "azione":
                return {"t": "azione", "n": risoluzione[1], "args": argomenti}
            if risoluzione is not None and risoluzione[0] == "serbatoio_azione":
                return {"t": "azione_serbatoio", "serbatoio": risoluzione[1], "n": risoluzione[2], "args": argomenti}
            raise ErroreIR(f"Chiamata non risolta ({nodo.posizione})")
        if isinstance(nodo, ast.ListaEspressione):
            return {"t": "lista", "e": [self.espressione(e) for e in nodo.elementi]}
        if isinstance(nodo, ast.RecordEspressione):
            return {"t": "record", "v": {n: self.espressione(e) for n, e in nodo.voci}}
        if isinstance(nodo, ast.MappaEspressione):
            return {
                "t": "mappa",
                "v": [[self.espressione(k), self.espressione(v)] for k, v in nodo.voci],
            }
        if isinstance(nodo, ast.Lambda):
            return {
                "t": "lambda",
                "p": list(nodo.parametri),
                "v": self.espressione(nodo.corpo),
            }
        if isinstance(nodo, ast.Selezione):
            return {
                "t": "sel",
                "c": self.espressione(nodo.condizione),
                "a": self.espressione(nodo.allora),
                "b": self.espressione(nodo.altrimenti),
            }
        raise ErroreIR(f"Espressione non supportata: {type(nodo).__name__}")

    # ------------------------------------------------------------------ istruzioni
    def istruzione(self, nodo: ast.NodoTessuto) -> dict[str, Any]:
        if isinstance(nodo, ast.Aggiorna):
            risoluzione = getattr(nodo, "risoluzione", None)
            if risoluzione is None:
                raise ErroreIR(f"«aggiorna» non risolto ({nodo.posizione})")
            base = {"t": "aggiorna", "v": self.espressione(nodo.espressione)}
            if risoluzione[0] == "locale":
                return {**base, "k": "locale", "n": risoluzione[1]}
            if risoluzione[0] == "stato":
                return {**base, "k": "stato", "n": risoluzione[1]}
            if risoluzione[0] == "serbatoio_campo":
                return {**base, "k": "serbatoio", "serbatoio": risoluzione[1], "n": risoluzione[2]}
            raise ErroreIR(f"Bersaglio di aggiornamento sconosciuto: {risoluzione!r}")
        if isinstance(nodo, ast.DichiarazioneLocale):
            return {
                "t": "locale",
                "n": nodo.nome,
                "v": self.espressione(nodo.valore),
                "tipo": nodo.tipo.a_testo() if nodo.tipo else None,
            }
        if isinstance(nodo, ast.Se):
            return {
                "t": "se",
                "c": self.espressione(nodo.condizione),
                "corpo": [self.istruzione(i) for i in nodo.corpo],
                "altrimenti": [self.istruzione(i) for i in nodo.altrimenti],
            }
        if isinstance(nodo, ast.PerOgni):
            return {
                "t": "per",
                "n": nodo.nome,
                "iter": self.espressione(nodo.iterabile),
                "corpo": [self.istruzione(i) for i in nodo.corpo],
            }
        if isinstance(nodo, ast.Ripeti):
            return {
                "t": "ripeti",
                "n": self.espressione(nodo.volte),
                "corpo": [self.istruzione(i) for i in nodo.corpo],
            }
        if isinstance(nodo, ast.Mentre):
            return {
                "t": "mentre",
                "c": self.espressione(nodo.condizione),
                "corpo": [self.istruzione(i) for i in nodo.corpo],
            }
        if isinstance(nodo, ast.Scegli):
            return {
                "t": "scegli",
                "v": self.espressione(nodo.soggetto),
                "rami": [
                    {
                        "valori": [self.espressione(v) for v in r.valori],
                        "corpo": [self.istruzione(i) for i in r.corpo],
                    }
                    for r in nodo.rami
                ],
                "altrimenti": [self.istruzione(i) for i in nodo.altrimenti],
            }
        if isinstance(nodo, ast.Prova):
            return {
                "t": "prova",
                "corpo": [self.istruzione(i) for i in nodo.corpo],
                "errore": nodo.nome_errore,
                "riprendi": [self.istruzione(i) for i in nodo.riprendi],
                "finalmente": [self.istruzione(i) for i in nodo.finalmente],
            }
        if isinstance(nodo, ast.Lancia):
            return {"t": "lancia", "v": self.espressione(nodo.espressione)}
        if isinstance(nodo, ast.Emetti):
            return {
                "t": "emetti",
                "n": nodo.nome,
                "v": self.espressione(nodo.espressione) if nodo.espressione is not None else None,
            }
        if isinstance(nodo, ast.Naviga):
            return {"t": "naviga", "v": self.espressione(nodo.espressione)}
        if isinstance(nodo, ast.Restituisci):
            return {"t": "restituisci", "v": self.espressione(nodo.espressione) if nodo.espressione else None}
        if isinstance(nodo, ast.Ferma):
            return {"t": "ferma"}
        if isinstance(nodo, ast.Continua):
            return {"t": "continua"}
        if isinstance(nodo, ast.EspressioneIstruzione):
            return {"t": "espr", "v": self.espressione(nodo.espressione)}
        raise ErroreIR(f"Istruzione non supportata: {type(nodo).__name__}")

    # ------------------------------------------------------------------ interfaccia
    def interfaccia(self, nodo: ast.NodoInterfaccia, profondita: int = 0) -> dict[str, Any]:
        if isinstance(nodo, ast.TestoUI):
            return {
                "t": "testo",
                "parti": [
                    self.espressione(p) if isinstance(p, ast.NodoTessuto) else str(p) for p in nodo.parti
                ],
            }
        if isinstance(nodo, ast.SeUI):
            return {
                "t": "se",
                "c": self.espressione(nodo.condizione),
                "corpo": [self.interfaccia(v, profondita) for v in nodo.corpo],
                "altrimenti": [self.interfaccia(v, profondita) for v in nodo.altrimenti],
            }
        if isinstance(nodo, ast.PerUI):
            return {
                "t": "per",
                "n": nodo.nome,
                "iter": self.espressione(nodo.iterabile),
                "chiave": self.espressione(nodo.chiave) if nodo.chiave is not None else None,
                "corpo": [self.interfaccia(v, profondita) for v in nodo.corpo],
                "vuoto": [self.interfaccia(v, profondita) for v in nodo.vuoto],
            }
        if isinstance(nodo, ast.ScegliUI):
            return {
                "t": "scegli",
                "v": self.espressione(nodo.soggetto),
                "casi": [
                    {
                        "valori": [self.espressione(v) for v in caso.valori],
                        "corpo": [self.interfaccia(v, profondita) for v in caso.corpo],
                    }
                    for caso in nodo.casi
                ],
                "altrimenti": [self.interfaccia(v, profondita) for v in nodo.altrimenti],
            }
        if isinstance(nodo, ast.Incavo):
            return {
                "t": "slot",
                "nome": nodo.nome,
                "fallback": [self.interfaccia(v, profondita) for v in nodo.figli],
            }
        if isinstance(nodo, ast.Dinamico):
            return {
                "t": "dinamico",
                "nome": self.espressione(nodo.componente),
                "dati": self.espressione(nodo.dati) if nodo.dati is not None else None,
            }
        if isinstance(nodo, ast.Elemento):
            return self.elemento(nodo, profondita)
        raise ErroreIR(f"Nodo di interfaccia non supportato: {type(nodo).__name__}")

    def _classifica_attributi(self, nodo: ast.Elemento, primitive, componente) -> dict[str, Any]:
        props: list[dict[str, Any]] = []
        eventi: list[dict[str, Any]] = []
        stile: list[dict[str, Any]] = []
        modello = None
        classe = None
        incavo = None
        contenuto = None
        eventi_nomi = set()
        if primitive is not None:
            eventi_nomi = set(primitive.eventi) | {
                "premuto", "doppio_premuto", "cambiato", "inviato", "selezionato", "entrato",
                "uscito", "premuto_tasto", "scorso", "trascinato", "trascinato_su", "lasciato",
                "fuoco", "perso_fuoco", "caricato", "errore_caricamento", "chiudi",
            }
        elif componente is not None:
            eventi_nomi = set(componente.eventi)
        for attributo in nodo.attributi:
            nome = attributo.nome
            if nome == "incavo":
                if isinstance(attributo.valore, ast.TestoInterpolato) and all(
                    isinstance(p, str) for p in attributo.valore.parti
                ):
                    incavo = "".join(attributo.valore.parti)
                continue
            if nome == "modello":
                risoluzione = getattr(attributo, "risoluzione", None)
                if risoluzione is None:
                    continue
                if risoluzione[0] == "stato":
                    modello = {"k": "stato", "n": risoluzione[1]}
                elif risoluzione[0] == "serbatoio_campo":
                    modello = {"k": "serbatoio", "serbatoio": risoluzione[1], "n": risoluzione[2]}
                continue
            if nome in eventi_nomi:
                valore = attributo.valore
                if isinstance(valore, ast.Riferimento):
                    eventi.append(
                        {
                            "n": nome,
                            "azione": valore.nome,
                            "componente": componente is not None,
                        }
                    )
                continue
            if nome == "contenuto":
                contenuto = self.espressione(attributo.valore)
                continue
            if nome == "classe":
                classe = self.espressione(attributo.valore)
                continue
            # Per i componenti ogni attributo è una proprietà (salvo classe/incavo/modello/eventi).
            # Per i primitivi il nome può essere una proprietà dichiarata dal primitivo oppure
            # una scorciatoia di stile inline: la precedenza va alla proprietà dichiarata.
            dedicata = (
                primitive is not None
                and nome in primitive.proprieta
                and primitive.nome in ("tabella", "grafico", "finestra", "progresso", "valutazione")
            )
            if componente is None and nome in PROPRIETA and not dedicata:
                stile.append(
                    {
                        "css": PROPRIETA[nome].css,
                        "categoria": PROPRIETA[nome].categoria,
                        "v": self.espressione(attributo.valore),
                    }
                )
                continue
            props.append({"n": nome, "v": self.espressione(attributo.valore)})
        return {
            "props": props,
            "eventi": eventi,
            "stile": stile,
            "modello": modello,
            "classe": classe,
            "incavo": incavo,
            "contenuto": contenuto,
        }

    def elemento(self, nodo: ast.Elemento, profondita: int) -> dict[str, Any]:
        primitive = getattr(nodo, "primitivo", None)
        componente: Optional[ComponenteAnalizzato] = getattr(nodo, "componente_analizzato", None)
        classificati = self._classifica_attributi(nodo, primitive, componente)
        if componente is not None:
            chiave = _chiave(componente)
            props = {
                p["n"]: p["v"]
                for p in classificati["props"]
                if p["n"] in componente.proprieta
            }
            classe = classificati["classe"]
            if classe is not None and "classe" in componente.proprieta:
                props["classe"] = classe
                classe = None
            for prop in list(props):
                if prop not in componente.proprieta:
                    del props[prop]
            eventi = {e["n"]: e["azione"] for e in classificati["eventi"]}
            slot: dict[str, list[dict[str, Any]]] = {}
            ha_incavi = any(isinstance(figlio, ast.Incavo) for figlio in nodo.figli)
            for figlio in nodo.figli:
                if isinstance(figlio, ast.Incavo):
                    slot[figlio.nome] = [self.interfaccia(v, 0) for v in figlio.figli]
                else:
                    nome_predefinito = "predefinito"
                    if not ha_incavi and classificati["incavo"] is None and len(componente.slots) == 1:
                        nome_predefinito = next(iter(componente.slots))
                    if not ha_incavi and classificati["incavo"] is not None:
                        nome_predefinito = classificati["incavo"]
                    slot.setdefault(nome_predefinito, []).append(self.interfaccia(figlio, 0))
            if not nodo.figli and classificati["incavo"]:
                slot[classificati["incavo"]] = []
            return {
                "t": "comp",
                "chiave": chiave,
                "nome": componente.nome,
                "props": props,
                "eventi": eventi,
                "slot": slot,
                "classe": classe,
                "contenuto": classificati["contenuto"],
            }
        figli = [self.interfaccia(v, profondita + 1) for v in nodo.figli]
        return {
            "t": "el",
            "nome": nodo.nome,
            "radice": profondita == 0,
            "props": classificati["props"],
            "eventi": classificati["eventi"],
            "stile": classificati["stile"],
            "modello": classificati["modello"],
            "classe": classificati["classe"],
            "contenuto": classificati["contenuto"],
            "figli": figli,
        }

    # ------------------------------------------------------------------ costruzione
    def costruisci(self) -> dict[str, Any]:
        for componente in self.analisi.componenti.values():
            chiave = _chiave(componente)
            self.chiavi[id(componente)] = chiave
            self.scope[id(componente)] = _scope(componente)
            self.nomi_componenti.setdefault(componente.nome, chiave)
        for componente in self.analisi.componenti.values():
            ir = self._componente(componente)
            if ir is not None:
                self.componenti[_chiave(componente)] = ir
        serbatoi = {
            nome: self._serbatoio(s)
            for nome, s in sorted(self.analisi.serbatoi.items())
        }
        app = self._applicazione()
        temi = {
            nome: genera_css_tema(nome, token) for nome, token in self.analisi.temi.items()
        }
        return {
            "versione_ir": VERSIONE_IR,
            "app": app,
            "componenti": self.componenti,
            "serbatoi": serbatoi,
            "temi": temi,
            "contratti": self._contratti(),
            "nomi_componenti": self.nomi_componenti,
            "file": [os.path.relpath(f, self.analisi.principale.percorso if self.analisi.principale else os.getcwd()) for f in self.analisi.file_analizzati],
        }

    def _componente(self, componente: ComponenteAnalizzato) -> Optional[dict[str, Any]]:
        scope = self.scope[id(componente)]
        css = genera_css(componente.ast.stile, scope)
        return {
            "nome": componente.nome,
            "chiave": self.chiavi[id(componente)],
            "scope": scope,
            "pagina": componente.è_pagina,
            "file": _nome_file(componente),
            "proprieta": [
                {
                    "nome": p.nome,
                    "default": self.espressione(p.predefinito) if p.predefinito is not None else None,
                    "tipo": p.tipo.a_testo() if p.tipo else "qualsiasi",
                }
                for p in componente.proprieta.values()
            ],
            "stato": [
                {
                    "nome": f.nome,
                    "fisso": f.fisso,
                    "v": self.espressione(f.valore) if f.valore is not None else {"t": "lit", "v": None},
                }
                for f in componente.stato.values()
            ],
            "derivati": [
                {"nome": n.nome, "v": self.espressione(n.espressione)}
                for n in componente.derivati.values()
            ],
            "azioni": [
                {
                    "nome": a.nome,
                    "corpo": [self.istruzione(i) for i in a.corpo],
                    "fonte": {
                        "file": a.posizione.file or _nome_file(componente),
                        "riga": a.posizione.riga,
                    },
                }
                for a in componente.azioni.values()
            ],
            "eventi": [e.nome for e in componente.eventi.values()],
            "nascita": [self.istruzione(i) for i in componente.ast.nascita],
            "morte": [self.istruzione(i) for i in componente.ast.morte],
            "usa_incavo": componente.usa_incavo,
            "slot": sorted(componente.slots),
            "css": css,
            "tessuto": [self.interfaccia(v, 0) for v in componente.ast.tessuto],
        }

    def _serbatoio(self, serbatoio: SerbatoioAnalizzato) -> dict[str, Any]:
        return {
            "nome": serbatoio.nome,
            "file": serbatoio.ast.posizione.file,
            "stato": [
                {
                    "nome": f.nome,
                    "fisso": f.fisso,
                    "v": self.espressione(f.valore) if f.valore is not None else {"t": "lit", "v": None},
                }
                for f in serbatoio.stato.values()
            ],
            "derivati": [
                {"nome": n.nome, "v": self.espressione(n.espressione)}
                for n in serbatoio.derivati.values()
            ],
            "azioni": [
                {
                    "nome": a.nome,
                    "corpo": [self.istruzione(i) for i in a.corpo],
                    "fonte": {"file": a.posizione.file, "riga": a.posizione.riga},
                }
                for a in serbatoio.azioni.values()
            ],
        }

    def _applicazione(self) -> dict[str, Any]:
        app = self.analisi.applicazione
        if app is None:
            raise ErroreIR("Manca l'applicazione")
        percorsi = []
        for percorso in app.percorsi:
            testo = "".join(p for p in percorso.percorso.parti if isinstance(p, str))
            pagina = getattr(percorso, "pagina_analizzata", None)
            if pagina is None:
                continue
            percorsi.append(
                {
                    "percorso": testo,
                    "chiave": _chiave(pagina),
                    "guardia": self.espressione(percorso.guardia) if percorso.guardia else None,
                }
            )
        altrimenti = getattr(app, "pagina_altrimenti", None)
        return {
            "nome": app.nome,
            "titolo": app.titolo,
            "tema": app.tema_predefinito,
            "avvio": app.avvio,
            "percorsi": percorsi,
            "altrimenti": _chiave(altrimenti) if altrimenti else None,
        }

    def _schema(self, tipo: str) -> dict[str, Any]:
        tipo = tipo.strip()
        facoltativo = tipo.endswith("?")
        if facoltativo:
            tipo = tipo[:-1]
        base = tipo_base(tipo)
        if base == "lista":
            return {"tipo": "lista", "elemento": self._schema(tipo_elemento(tipo)), "facoltativo": facoltativo}
        if base == "mappa":
            return {"tipo": "mappa", "facoltativo": facoltativo}
        if base in ("intero", "decimale", "reale", "testo", "logico", "data", "istante", "evento", "funzione", "qualsiasi", "nullo"):
            return {"tipo": base, "facoltativo": facoltativo}
        # struttura del contratto
        for modulo in self.analisi.contratti.values():
            struttura = modulo.struttura(base)
            if struttura is not None:
                return {
                    "tipo": "struttura",
                    "nome": base,
                    "campi": {c.nome: self._schema(c.tipo) for c in struttura.campi},
                    "facoltativo": facoltativo,
                }
        return {"tipo": "qualsiasi", "facoltativo": facoltativo}

    def _contratti(self) -> dict[str, Any]:
        risultato: dict[str, Any] = {}
        for namespace, modulo in self.analisi.contratti.items():
            risultato[namespace] = {
                "file": modulo.file,
                "strutture": {
                    nome: {c.nome: self._schema(c.tipo) for c in struttura.campi}
                    for nome, struttura in modulo.strutture.items()
                },
                "endpoint": {
                    nome: {
                        "percorso": c.percorso,
                        "metodo": c.metodo,
                        "richiesta": {
                            p.nome: {
                                "schema": self._schema(p.tipo),
                                "predefinito": p.predefinito,
                                "obbligatorio": p.obbligatorio,
                            }
                            for p in c.richiesta
                        },
                        "risposta": self._schema(c.risposta),
                        "errori": c.errori,
                        "descrizione": c.descrizione,
                    }
                    for nome, c in modulo.contratti.items()
                },
            }
        return risultato


def costruisci_ir(analisi: Analisi) -> dict[str, Any]:
    if analisi.diagnosi.ha_errori():
        raise ErroreIR("Impossibile costruire l'IR: la semantica ha segnalato errori.")
    return CostruttoreIR(analisi).costruisci()


def ir_a_json(ir: dict[str, Any]) -> str:
    return json.dumps(ir, ensure_ascii=False, indent=2)

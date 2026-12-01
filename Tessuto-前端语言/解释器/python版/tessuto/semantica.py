"""Analisi semantica di Tessuto.

La semantica è indipendente dal generatore di codice e produce:

* risoluzione dei nomi (stato, proprietà, derivati, azioni, eventi, serbatoi, ponte);
* controllo dei tipi delle espressioni, degli aggiornamenti e delle chiamate;
* validazione delle proprietà e degli eventi dei componenti;
* analisi delle dipendenze reattive e rilevazione dei cicli;
* validazione del foglio di stile e dei token di tema;
* diagnosi con file, riga e colonna del sorgente `.tessuto`.

Le informazioni risolte vengono annotate sui nodi AST (attributi dinamici) e raccolte in
`Analisi`: l'IR le userà senza dover rifare la risoluzione.
"""

from __future__ import annotations

import os
from dataclasses import dataclass, field
from typing import Any, Iterable, Optional

from linguaggio.diagnostica.errori import Posizione

from . import ast
from .contratti import Contratto, ModuloContratti, carica_contratti
from .diagnostica import ErroreTessuto, RaccoltaDiagnosi, errore
from .funzioni import FUNZIONI, GLOBALI, Firma, firma, moduli as moduli_funzioni
from .primitivi import EVENTI_DOM, PRIMITIVI, PROPRIETA_COMUNI, PROPRIETA_STILE_INLINE, NOMI_RISERVATI, Primitivo
from .stile import PROPRIETA as PROPRIETA_STILE, valida_foglio
from .sintassi import analizza_file

#: Tipi primitivi del linguaggio.
TIPI_PRIMITIVI = frozenset(
    {
        "intero", "decimale", "reale", "testo", "logico", "mappa", "lista", "insieme",
        "tupla", "data", "istante", "durata", "binario", "esito", "qualsiasi", "nullo",
        "funzione", "evento", "vuoto",
    }
)

TIPI_PARAMETRICI = frozenset({"lista", "mappa", "insieme", "tupla", "esito"})

#: Token predefiniti disponibili anche senza un blocco `tema`.
TOKEN_PREDEFINITI = {
    "sfondo": "#f8fafc",
    "superficie": "#ffffff",
    "testo": "#0f172a",
    "tenue": "#64748b",
    "bordo": "#e2e8f0",
    "primario": "#2563eb",
    "primario_testo": "#ffffff",
    "pericolo": "#b91c1c",
    "successo": "#15803d",
    "attenzione": "#b45309",
    "raggio": "10px",
}

#: Tipi compatibili per le proprietà dei primitivi.
_TIPO_PRIMITIVO_A_TESSUTO = {
    "testo": "testo",
    "intero": "intero",
    "logico": "logico",
    "lista": "lista(qualsiasi)",
    "mappa": "mappa",
    "qualsiasi": "qualsiasi",
}


# ============================================================================ tipi
def tipo_base(tipo: str) -> str:
    if tipo.endswith("?"):
        return tipo[:-1]
    if "(" in tipo:
        return tipo.split("(", 1)[0]
    return tipo


def tipo_facoltativo(tipo: str) -> bool:
    return tipo.endswith("?") or tipo == "nullo"


def tipo_elemento(tipo: str) -> str:
    if tipo.startswith("lista(") and tipo.endswith(")"):
        return tipo[6:-1].strip()
    return "qualsiasi"


def compatibile(atteso: str, effettivo: str) -> bool:
    """Compatibilità di assegnazione, con ampliamento numerico e facoltativi."""
    if atteso == effettivo or atteso == "qualsiasi" or effettivo == "qualsiasi":
        return True
    if atteso == "nullo" or effettivo == "nullo":
        return atteso == effettivo or tipo_facoltativo(atteso)
    if tipo_facoltativo(atteso):
        return compatibile(tipo_base(atteso), effettivo) or effettivo == "nullo"
    if tipo_facoltativo(effettivo):
        return False
    if atteso == "reale" and effettivo in ("intero", "decimale"):
        return True
    if atteso == "decimale" and effettivo == "intero":
        return True
    if tipo_base(atteso) in ("lista", "insieme") and tipo_base(effettivo) in ("lista", "insieme"):
        if atteso.endswith(")") and effettivo.endswith(")"):
            return compatibile(tipo_elemento(atteso), tipo_elemento(effettivo))
        return True
    if atteso == "mappa" or atteso.startswith("mappa("):
        # una struttura del contratto è una mappa con campi tipizzati: assegnarla a una
        # mappa è sicuro (il contratto ha già validato i campi lato ponte)
        return True
    if effettivo == "mappa":
        return False
    if atteso == "funzione" and effettivo == "funzione":
        return True
    return False


def unifica(a: str, b: str) -> str:
    if a == b:
        return a
    if a == "nullo":
        return b + ("?" if not tipo_facoltativo(b) else "")
    if b == "nullo":
        return a + ("?" if not tipo_facoltativo(a) else "")
    if tipo_facoltativo(a):
        return a
    if tipo_facoltativo(b):
        return b
    if a in ("intero", "decimale", "reale") and b in ("intero", "decimale", "reale"):
        ordine = ["intero", "decimale", "reale"]
        return ordine[max(ordine.index(a), ordine.index(b))]
    if tipo_base(a) in ("lista", "insieme") and tipo_base(b) in ("lista", "insieme"):
        return a
    return a


# ============================================================================ modelli
@dataclass
class ComponenteAnalizzato:
    nome: str
    ast: ast.Componente
    modulo: "ModuloCaricato"
    proprieta: dict[str, ast.Parametro] = field(default_factory=dict)
    stato: dict[str, ast.DichiarazioneFilo] = field(default_factory=dict)
    derivati: dict[str, ast.DichiarazioneNodo] = field(default_factory=dict)
    azioni: dict[str, ast.Azione] = field(default_factory=dict)
    eventi: dict[str, ast.DichiarazioneEvento] = field(default_factory=dict)
    dipendenze: dict[str, set[str]] = field(default_factory=dict)
    usa_incavo: bool = False
    slots: set[str] = field(default_factory=set)
    usa_componenti: set[str] = field(default_factory=set)
    analizzato: bool = False

    @property
    def è_pagina(self) -> bool:
        return self.ast.è_pagina

    def prop(self, nome: str) -> Optional[ast.Parametro]:
        return self.proprieta.get(nome)


@dataclass
class SerbatoioAnalizzato:
    nome: str
    ast: ast.Serbatoio
    stato: dict[str, ast.DichiarazioneFilo] = field(default_factory=dict)
    derivati: dict[str, ast.DichiarazioneNodo] = field(default_factory=dict)
    azioni: dict[str, ast.Azione] = field(default_factory=dict)
    dipendenze: dict[str, set[str]] = field(default_factory=dict)


@dataclass
class ModuloCaricato:
    percorso: str
    ast: ast.Modulo
    componenti: dict[str, ast.Componente] = field(default_factory=dict)
    pagine: dict[str, ast.Componente] = field(default_factory=dict)
    importati: dict[str, ast.Componente] = field(default_factory=dict)
    alias: dict[str, "ModuloCaricato"] = field(default_factory=dict)
    contratti: dict[str, ModuloContratti] = field(default_factory=dict)
    tema: dict[str, list[Any]] = field(default_factory=dict)
    serbatoi: dict[str, ast.Serbatoio] = field(default_factory=dict)


@dataclass
class Analisi:
    principale: Optional[ModuloCaricato] = None
    moduli: list[ModuloCaricato] = field(default_factory=list)
    stdlib: dict[str, ast.Componente] = field(default_factory=dict)
    componenti: dict[int, ComponenteAnalizzato] = field(default_factory=dict)
    serbatoi: dict[str, SerbatoioAnalizzato] = field(default_factory=dict)
    temi: dict[str, list[tuple[str, list[Any], Posizione]]] = field(default_factory=dict)
    contratti: dict[str, ModuloContratti] = field(default_factory=dict)
    applicazione: Optional[ast.Applicazione] = None
    app_modulo: Optional[ModuloCaricato] = None
    diagnosi: RaccoltaDiagnosi = field(default_factory=RaccoltaDiagnosi)
    token_tema: set[str] = field(default_factory=lambda: set(TOKEN_PREDEFINITI))
    file_analizzati: list[str] = field(default_factory=list)

    def componenti_tutti(self) -> list[ComponenteAnalizzato]:
        return list(self.componenti.values())

    def pagine_tutte(self) -> dict[str, ComponenteAnalizzato]:
        return {c.nome: c for c in self.componenti.values() if c.è_pagina}


# ============================================================================ ambito
@dataclass
class Ambito:
    componente: Optional[ComponenteAnalizzato] = None
    serbatoio: Optional[SerbatoioAnalizzato] = None
    locali: list[dict[str, str]] = field(default_factory=lambda: [{}])
    puro: bool = False
    async_consentito: bool = False
    dipendenze: Optional[set[str]] = None
    evento: Optional[str] = None

    def cerca(self, nome: str) -> Optional[str]:
        for livello in reversed(self.locali):
            if nome in livello:
                return livello[nome]
        return None

    def dichiara(self, nome: str, tipo: str) -> None:
        self.locali[-1][nome] = tipo

    def spingi(self) -> None:
        self.locali.append({})

    def pop(self) -> None:
        self.locali.pop()


# ============================================================================ analizzatore
class AnalizzatoreSemantico:
    """Carica i moduli e verifica un progetto Tessuto."""

    def __init__(self, radice: Optional[str] = None) -> None:
        self.radice = os.path.abspath(radice) if radice else None
        self.analisi = Analisi()
        self._moduli_per_percorso: dict[str, ModuloCaricato] = {}
        self._in_caricamento: set[str] = set()
        self._caricati_componenti: set[int] = set()
        self.stdlib_caricata = False

    # ------------------------------------------------------------------ ingresso
    def analizza(self, percorso: str) -> Analisi:
        percorso = os.path.abspath(percorso)
        if self.radice is None:
            self.radice = os.path.dirname(percorso)
        self._carica_stdlib()
        principale = self._carica_modulo(percorso)
        self.analisi.principale = principale
        self._raccogli_temi(principale)
        self._raccogli_componenti_tutti()
        self._analizza_serbatoi()
        for modulo in self.analisi.moduli:
            for componente in modulo.componenti.values():
                self._analizza_componente(componente, modulo, componente.è_pagina)
            for pagina in modulo.pagine.values():
                self._analizza_componente(pagina, modulo, True)
        self._analizza_applicazioni()
        self._rileva_ricorsioni()
        self._rileva_cicli_reattivi()
        return self.analisi

    # ------------------------------------------------------------------ caricamento
    def _carica_stdlib(self) -> None:
        if self.stdlib_caricata:
            return
        self.stdlib_caricata = True
        cartella = os.path.join(os.path.dirname(os.path.abspath(__file__)), "biblioteca")
        if not os.path.isdir(cartella):
            return
        for nome_file in sorted(os.listdir(cartella)):
            if not nome_file.endswith(".tessuto"):
                continue
            percorso = os.path.join(cartella, nome_file)
            modulo = self._carica_modulo(percorso, stdlib=True)
            for componente in list(modulo.componenti.values()) + list(modulo.pagine.values()):
                if componente.nome in self.analisi.stdlib:
                    self.analisi.diagnosi.errore(
                        errore(
                            "TS-0307",
                            f"Componente di libreria duplicato: «{componente.nome}».",
                            componente.posizione,
                        )
                    )
                self.analisi.stdlib[componente.nome] = componente

    def _carica_modulo(self, percorso: str, stdlib: bool = False) -> ModuloCaricato:
        percorso = os.path.abspath(percorso)
        if percorso in self._moduli_per_percorso:
            return self._moduli_per_percorso[percorso]
        if percorso in self._in_caricamento:
            raise errore(
                "TS-0702",
                f"Importazione circolare del modulo «{percorso}».",
                suggerimento="Rimuovere il ciclo di importazioni fra file .tessuto.",
            )
        if not os.path.isfile(percorso):
            raise errore("TS-0701", f"Il modulo Tessuto «{percorso}» non esiste.")
        self._in_caricamento.add(percorso)
        try:
            modulo_ast = analizza_file(percorso)
        except ErroreTessuto:
            raise
        finally:
            self._in_caricamento.discard(percorso)
        modulo = ModuloCaricato(percorso=percorso, ast=modulo_ast)
        self._moduli_per_percorso[percorso] = modulo
        self.analisi.moduli.append(modulo)
        self.analisi.file_analizzati.append(percorso)
        for componente in modulo_ast.componenti:
            if componente.nome in modulo.componenti:
                self.analisi.diagnosi.errore(
                    errore("TS-0307", f"Componente «{componente.nome}» dichiarato due volte.", componente.posizione)
                )
                continue
            if componente.nome in NOMI_RISERVATI and componente.nome not in PRIMITIVI:
                self.analisi.diagnosi.errore(
                    errore(
                        "TS-0307",
                        f"«{componente.nome}» è un nome riservato.",
                        componente.posizione,
                        "Scegliere un altro nome per il componente.",
                    )
                )
            modulo.componenti[componente.nome] = componente
        for pagina in modulo_ast.pagine:
            if pagina.nome in modulo.pagine or pagina.nome in modulo.componenti:
                self.analisi.diagnosi.errore(
                    errore("TS-0307", f"Pagina «{pagina.nome}» già dichiarata.", pagina.posizione)
                )
                continue
            modulo.pagine[pagina.nome] = pagina
        for serbatoio in modulo_ast.serbatoi:
            modulo.serbatoi[serbatoio.nome] = serbatoio
        for tema in modulo_ast.temi:
            token: dict[str, list[Any]] = {}
            for chiave, valori, posizione in tema.token:
                if chiave in token:
                    self.analisi.diagnosi.errore(
                        errore("TS-0307", f"Il token di tema «{chiave}» è dichiarato due volte.", posizione)
                    )
                token[chiave] = valori
                self.analisi.token_tema.add(chiave)
            if tema.nome in self.analisi.temi:
                self.analisi.diagnosi.errore(
                    errore("TS-0307", f"Il tema «{tema.nome}» è dichiarato due volte.", tema.posizione)
                )
            self.analisi.temi[tema.nome] = tema.token
        for importazione in modulo_ast.importazioni:
            self._carica_importazione(modulo, importazione, stdlib)
        if not stdlib and modulo_ast.applicazioni:
            if self.analisi.applicazione is not None:
                self.analisi.diagnosi.errore(
                    errore("TS-0411", "Il progetto dichiara più di un'applicazione.", modulo_ast.applicazioni[0].posizione)
                )
            else:
                self.analisi.applicazione = modulo_ast.applicazioni[0]
                self.analisi.app_modulo = modulo
        return modulo

    def _risolvi_percorso(self, modulo: ModuloCaricato, percorso: str) -> str:
        percorso = percorso.strip()
        if not os.path.splitext(percorso)[1]:
            percorso += ".tessuto"
        candidati = [
            os.path.join(os.path.dirname(modulo.percorso), percorso),
            os.path.join(self.radice or os.path.dirname(modulo.percorso), percorso),
        ]
        for candidato in candidati:
            if os.path.isfile(candidato):
                return os.path.abspath(candidato)
        raise errore(
            "TS-0701",
            f"Modulo «{percorso}» non trovato (importato da «{modulo.percorso}»).",
            suggerimento="Controllare il percorso nel comando «usa».",
        )

    def _carica_importazione(self, modulo: ModuloCaricato, importazione: ast.Importazione, stdlib: bool) -> None:
        percorso = importazione.percorso
        if importazione.contratto:
            percorso_file = self._risolvi_percorso(modulo, percorso)
            namespace = importazione.alias or "api"
            try:
                contratti = carica_contratti(percorso_file, namespace)
            except ErroreTessuto as causa:
                self.analisi.diagnosi.errore(causa)
                return
            modulo.contratti[namespace] = contratti
            self.analisi.contratti[namespace] = contratti
            return
        if percorso in ("standard", "tessuto/standard"):
            return  # la libreria standard è già caricata globalmente
        percorso_file = self._risolvi_percorso(modulo, percorso)
        try:
            importato = self._carica_modulo(percorso_file, stdlib=stdlib)
        except ErroreTessuto as causa:
            self.analisi.diagnosi.errore(causa)
            return
        if importazione.alias:
            modulo.alias[importazione.alias] = importato
        elif importazione.nomi:
            for nome in importazione.nomi:
                if nome in importato.componenti:
                    modulo.importati[nome] = importato.componenti[nome]
                elif nome in importato.pagine:
                    modulo.importati[nome] = importato.pagine[nome]
                else:
                    self.analisi.diagnosi.errore(
                        errore(
                            "TS-0703",
                            f"Il modulo «{percorso}» non esporta «{nome}».",
                            importazione.posizione,
                        )
                    )
        else:
            # importazione semplice: namespace con il nome del file
            nome_modulo = os.path.splitext(os.path.basename(percorso_file))[0]
            modulo.alias[nome_modulo] = importato

    def _raccogli_temi(self, principale: ModuloCaricato) -> None:
        if not self.analisi.temi:
            self.analisi.temi["chiaro"] = [
                (chiave, [valore], Posizione(0, 0, "")) for chiave, valore in TOKEN_PREDEFINITI.items()
            ]

    def _raccogli_componenti_tutti(self) -> None:
        for modulo in self.analisi.moduli:
            for componente in list(modulo.componenti.values()) + list(modulo.pagine.values()):
                analizzato = ComponenteAnalizzato(nome=componente.nome, ast=componente, modulo=modulo)
                self.analisi.componenti[id(componente)] = analizzato
                for parametro in componente.proprieta:
                    if parametro.nome in analizzato.proprieta:
                        self.analisi.diagnosi.errore(
                            errore("TS-0307", f"Proprietà «{parametro.nome}» duplicata.", parametro.posizione)
                        )
                    else:
                        analizzato.proprieta[parametro.nome] = parametro
                for filo in componente.stato:
                    if filo.nome in analizzato.stato or filo.nome in analizzato.proprieta:
                        self.analisi.diagnosi.errore(
                            errore("TS-0307", f"Stato «{filo.nome}» già dichiarato.", filo.posizione)
                        )
                    else:
                        analizzato.stato[filo.nome] = filo
                for nodo in componente.derivati:
                    if nodo.nome in analizzato.derivati or nodo.nome in analizzato.stato or nodo.nome in analizzato.proprieta:
                        self.analisi.diagnosi.errore(
                            errore("TS-0307", f"Derivato «{nodo.nome}» già dichiarato.", nodo.posizione)
                        )
                    else:
                        analizzato.derivati[nodo.nome] = nodo
                for azione in componente.azioni:
                    if azione.nome in analizzato.azioni:
                        self.analisi.diagnosi.errore(
                            errore("TS-0307", f"Azione «{azione.nome}» duplicata.", azione.posizione)
                        )
                    else:
                        analizzato.azioni[azione.nome] = azione
                for evento in componente.eventi:
                    if evento.nome in analizzato.eventi:
                        self.analisi.diagnosi.errore(
                            errore("TS-0307", f"Evento «{evento.nome}» duplicato.", evento.posizione)
                        )
                    else:
                        analizzato.eventi[evento.nome] = evento

    # ------------------------------------------------------------------ ricerca
    def _componente_visibile(self, modulo: ModuloCaricato, nome: str) -> Optional[ComponenteAnalizzato]:
        if "." in nome:
            alias, breve = nome.split(".", 1)
            importato = modulo.alias.get(alias)
            if importato is None:
                return None
            componente = importato.componenti.get(breve) or importato.pagine.get(breve)
        else:
            componente = (
                modulo.componenti.get(nome)
                or modulo.pagine.get(nome)
                or modulo.importati.get(nome)
            )
            if componente is None and nome in self.analisi.stdlib:
                componente = self.analisi.stdlib[nome]
        if componente is None:
            return None
        return self.analisi.componenti.get(id(componente))

    def _pagina_visibile(self, modulo: ModuloCaricato, nome: str) -> Optional[ComponenteAnalizzato]:
        componente = self._componente_visibile(modulo, nome)
        if componente is not None and componente.è_pagina:
            return componente
        # pagina locale o importata non ancora registrata fra i componenti?
        return None

    # ------------------------------------------------------------------ tipi
    def _tipo_valido(self, tipo: Optional[ast.Tipo]) -> bool:
        if tipo is None:
            return True
        base = tipo.nome
        if base in TIPI_PRIMITIVI:
            return all(self._tipo_valido(a) for a in tipo.argomenti)
        for modulo in self.analisi.contratti.values():
            if base in modulo.strutture:
                return True
        if base in TIPI_PARAMETRICI:
            return all(self._tipo_valido(a) for a in tipo.argomenti)
        return False

    def _tipo_testo(self, tipo: Optional[ast.Tipo]) -> str:
        if tipo is None:
            return "qualsiasi"
        base = tipo.nome
        if tipo.argomenti:
            base += "(" + " ; ".join(self._tipo_testo(a) for a in tipo.argomenti) + ")"
        return base + ("?" if tipo.facoltativo else "")

    # ------------------------------------------------------------------ componenti
    def _analizza_componente(self, componente: ast.Componente, modulo: ModuloCaricato, pagina: bool) -> None:
        analizzato = self.analisi.componenti.get(id(componente))
        if analizzato is None or analizzato.analizzato:
            return
        analizzato.analizzato = True
        ambito = Ambito(componente=analizzato, async_consentito=False)
        # proprietà
        for parametro in componente.proprieta:
            if not self._tipo_valido(parametro.tipo):
                self.analisi.diagnosi.errore(
                    errore(
                        "TS-0301",
                        f"Tipo sconosciuto per la proprietà «{parametro.nome}»: {self._tipo_testo(parametro.tipo)}.",
                        parametro.posizione,
                    )
                )
            if parametro.predefinito is not None:
                tipo = self._espressione(parametro.predefinito, ambito, consentito_async=False)
                atteso = self._tipo_testo(parametro.tipo)
                if parametro.tipo is not None and not compatibile(atteso, tipo):
                    self.analisi.diagnosi.errore(
                        errore(
                            "TS-0302",
                            f"Il valore predefinito di «{parametro.nome}» è {tipo}, atteso {atteso}.",
                            parametro.posizione,
                        )
                    )
            elif parametro.tipo is not None and tipo_facoltativo(self._tipo_testo(parametro.tipo)):
                pass
        # stato
        for filo in componente.stato:
            if not self._tipo_valido(filo.tipo):
                self.analisi.diagnosi.errore(
                    errore("TS-0301", f"Tipo sconosciuto per «{filo.nome}».", filo.posizione)
                )
            if filo.valore is None:
                if filo.tipo is not None and not tipo_facoltativo(self._tipo_testo(filo.tipo)):
                    self.analisi.diagnosi.errore(
                        errore(
                            "TS-0308",
                            f"Lo stato «{filo.nome}» non ha un valore iniziale e il tipo non è facoltativo.",
                            filo.posizione,
                            "Aggiungere «= valore» oppure rendere il tipo facoltativo con «?».",
                        )
                    )
                continue
            tipo = self._espressione(filo.valore, ambito, consentito_async=False)
            atteso = self._tipo_testo(filo.tipo)
            if filo.tipo is not None and not compatibile(atteso, tipo):
                self.analisi.diagnosi.errore(
                    errore(
                        "TS-0302",
                        f"Lo stato «{filo.nome}» è inizializzato con {tipo}, atteso {atteso}.",
                        filo.posizione,
                    )
                )
            ambito.locali[0][filo.nome] = atteso if filo.tipo is not None else tipo
        # derivati con raccolta dipendenze
        for nodo in componente.derivati:
            dipendenze: set[str] = set()
            sotto = Ambito(componente=analizzato, puro=True, dipendenze=dipendenze)
            tipo = self._espressione(nodo.espressione, sotto, consentito_async=False)
            atteso = self._tipo_testo(nodo.tipo)
            if nodo.tipo is not None and not compatibile(atteso, tipo):
                self.analisi.diagnosi.errore(
                    errore(
                        "TS-0302",
                        f"Il derivato «{nodo.nome}» produce {tipo}, atteso {atteso}.",
                        nodo.posizione,
                    )
                )
            analizzato.dipendenze[nodo.nome] = dipendenze
        # azioni
        for azione in componente.azioni:
            sotto = Ambito(componente=analizzato, async_consentito=True)
            self._istruzioni(azione.corpo, sotto)
        # ciclo di vita
        for blocco in (componente.nascita, componente.morte):
            if blocco:
                sotto = Ambito(componente=analizzato, async_consentito=True)
                self._istruzioni(blocco, sotto)
        # stile
        for e in valida_foglio(componente.stile, self._token_tema_componente()):
            self.analisi.diagnosi.errore(e)
        # template
        sotto = Ambito(componente=analizzato, async_consentito=False)
        for voce in componente.tessuto:
            self._interfaccia(voce, sotto, modulo, pagina)

    def _token_tema_componente(self) -> dict[str, Any]:
        token: dict[str, Any] = {k: [v] for k, v in TOKEN_PREDEFINITI.items()}
        for tema in self.analisi.temi.values():
            for chiave, valori, _pos in tema:
                token[chiave] = valori
        return token

    # ------------------------------------------------------------------ espressioni
    def _espressione(self, nodo: Optional[ast.NodoTessuto], ambito: Ambito, consentito_async: bool) -> str:
        if nodo is None:
            return "nullo"
        if isinstance(nodo, ast.Letterale):
            tipo = nodo.tipo
            nodo.tipo_calcolato = tipo  # type: ignore[attr-defined]
            return tipo
        if isinstance(nodo, ast.TestoInterpolato):
            for parte in nodo.parti:
                if isinstance(parte, ast.NodoTessuto):
                    self._espressione(parte, ambito, consentito_async)
            nodo.tipo_calcolato = "testo"  # type: ignore[attr-defined]
            return "testo"
        if isinstance(nodo, ast.Riferimento):
            return self._riferimento(nodo, ambito)
        if isinstance(nodo, ast.Accesso):
            return self._accesso(nodo, ambito, consentito_async)
        if isinstance(nodo, ast.Indice):
            base = self._espressione(nodo.oggetto, ambito, consentito_async)
            self._espressione(nodo.indice, ambito, consentito_async)
            if tipo_base(base) in ("lista", "mappa", "testo", "tupla"):
                tipo = "qualsiasi" if tipo_base(base) == "mappa" else (
                    "testo" if tipo_base(base) == "testo" else tipo_elemento(base)
                )
                nodo.tipo_calcolato = tipo  # type: ignore[attr-defined]
                return tipo
            self._errore_tipo(nodo, f"Non si può accedere con indice a un valore di tipo {base}.")
            return "qualsiasi"
        if isinstance(nodo, ast.Binaria):
            return self._binaria(nodo, ambito, consentito_async)
        if isinstance(nodo, ast.Unaria):
            tipo = self._espressione(nodo.operando, ambito, consentito_async)
            if nodo.operatore == "non":
                if tipo not in ("logico", "qualsiasi"):
                    self._errore_tipo(nodo, f"«non» richiede un valore logico, trovato {tipo}.")
                result = "logico"
            else:
                if tipo not in ("intero", "decimale", "reale", "qualsiasi"):
                    self._errore_tipo(nodo, f"L'operatore «{nodo.operatore}» richiede un numero, trovato {tipo}.")
                result = "decimale" if tipo == "intero" else tipo
            nodo.tipo_calcolato = result  # type: ignore[attr-defined]
            return result
        if isinstance(nodo, ast.Chiamata):
            return self._chiamata(nodo, ambito, consentito_async)
        if isinstance(nodo, ast.ListaEspressione):
            tipi = [self._espressione(e, ambito, consentito_async) for e in nodo.elementi]
            tipo = "lista(qualsiasi)"
            if tipi:
                elemento = tipi[0]
                for altro in tipi[1:]:
                    elemento = unifica(elemento, altro)
                if elemento != "nullo":
                    tipo = f"lista({elemento})"
            nodo.tipo_calcolato = tipo  # type: ignore[attr-defined]
            return tipo
        if isinstance(nodo, ast.RecordEspressione):
            for nome, valore in nodo.voci:
                self._espressione(valore, ambito, consentito_async)
            nodo.tipo_calcolato = "mappa"  # type: ignore[attr-defined]
            return "mappa"
        if isinstance(nodo, ast.MappaEspressione):
            for chiave, valore in nodo.voci:
                self._espressione(chiave, ambito, consentito_async)
                self._espressione(valore, ambito, consentito_async)
            nodo.tipo_calcolato = "mappa"  # type: ignore[attr-defined]
            return "mappa"
        if isinstance(nodo, ast.Lambda):
            ambito.spingi()
            for parametro in nodo.parametri:
                ambito.dichiara(parametro, "qualsiasi")
            self._espressione(nodo.corpo, ambito, consentito_async)
            ambito.pop()
            nodo.tipo_calcolato = "funzione"  # type: ignore[attr-defined]
            return "funzione"
        if isinstance(nodo, ast.Selezione):
            self._espressione(nodo.condizione, ambito, consentito_async)
            a = self._espressione(nodo.allora, ambito, consentito_async)
            b = self._espressione(nodo.altrimenti, ambito, consentito_async)
            tipo = unifica(a, b)
            nodo.tipo_calcolato = tipo  # type: ignore[attr-defined]
            return tipo
        return "qualsiasi"

    def _riferimento(self, nodo: ast.Riferimento, ambito: Ambito) -> str:
        nome = nodo.nome
        locale = ambito.cerca(nome)
        if locale is not None:
            nodo.risoluzione = ("locale", nome)  # type: ignore[attr-defined]
            nodo.tipo_calcolato = locale  # type: ignore[attr-defined]
            return locale
        if nome == "evento":
            nodo.risoluzione = ("evento",)  # type: ignore[attr-defined]
            nodo.tipo_calcolato = "mappa"  # type: ignore[attr-defined]
            return "mappa"
        if nome == "rotta":
            nodo.risoluzione = ("rotta",)  # type: ignore[attr-defined]
            nodo.tipo_calcolato = "testo"  # type: ignore[attr-defined]
            return "testo"
        componente = ambito.componente
        if componente is not None:
            if nome in componente.proprieta:
                parametro = componente.proprieta[nome]
                tipo = self._tipo_testo(parametro.tipo)
                nodo.risoluzione = ("proprieta", nome)  # type: ignore[attr-defined]
                nodo.tipo_calcolato = tipo  # type: ignore[attr-defined]
                if ambito.dipendenze is not None:
                    ambito.dipendenze.add(nome)
                return tipo
            if nome in componente.stato:
                tipo = self._tipo_testo(componente.stato[nome].tipo)
                nodo.risoluzione = ("stato", nome)  # type: ignore[attr-defined]
                nodo.tipo_calcolato = tipo  # type: ignore[attr-defined]
                if ambito.dipendenze is not None:
                    ambito.dipendenze.add(nome)
                return tipo
            if nome in componente.derivati:
                tipo = self._tipo_testo(componente.derivati[nome].tipo)
                nodo.risoluzione = ("derivato", nome)  # type: ignore[attr-defined]
                nodo.tipo_calcolato = tipo  # type: ignore[attr-defined]
                if ambito.dipendenze is not None:
                    ambito.dipendenze.add(nome)
                return tipo
            if nome in componente.azioni:
                nodo.risoluzione = ("azione", nome)  # type: ignore[attr-defined]
                nodo.tipo_calcolato = "azione"  # type: ignore[attr-defined]
                return "azione"
        if nome in self.analisi.serbatoi:
            nodo.risoluzione = ("serbatoio", nome)  # type: ignore[attr-defined]
            nodo.tipo_calcolato = f"serbatoio({nome})"  # type: ignore[attr-defined]
            return f"serbatoio({nome})"
        modulo = ambito.componente.modulo if ambito.componente else self.analisi.principale
        if modulo is not None and nome in modulo.contratti:
            nodo.risoluzione = ("ponte", nome)  # type: ignore[attr-defined]
            nodo.tipo_calcolato = f"ponte({nome})"  # type: ignore[attr-defined]
            return f"ponte({nome})"
        if nome in GLOBALI:
            nodo.risoluzione = ("funzione_globale", nome)  # type: ignore[attr-defined]
            nodo.tipo_calcolato = "funzione"  # type: ignore[attr-defined]
            return "funzione"
        if nome in moduli_funzioni():
            nodo.risoluzione = ("modulo_funzioni", nome)  # type: ignore[attr-defined]
            nodo.tipo_calcolato = f"modulo_funzioni({nome})"  # type: ignore[attr-defined]
            return f"modulo_funzioni({nome})"
        # costanti di tema? no, solo stile
        self.analisi.diagnosi.errore(
            errore(
                "TS-0306",
                f"«{nome}» non è dichiarato in questo ambito.",
                nodo.posizione,
                "Dichiarare il nome come filo, nodo, azione, proprietà o importarlo da un contratto.",
            )
        )
        nodo.tipo_calcolato = "qualsiasi"  # type: ignore[attr-defined]
        return "qualsiasi"

    def _accesso(self, nodo: ast.Accesso, ambito: Ambito, consentito_async: bool) -> str:
        # I moduli di funzioni hanno la precedenza sui nomi globali omonimi (`numero.formatta`
        # è il modulo, `numero(x)` è la conversione globale), salvo che il nome sia uno stato
        # o una proprietà locale del componente.
        if (
            isinstance(nodo.oggetto, ast.Riferimento)
            and nodo.oggetto.nome in moduli_funzioni()
            and not self._nome_noto(ambito, nodo.oggetto.nome)
            and firma(nodo.oggetto.nome, nodo.nome) is not None
        ):
            nodo.risoluzione = ("funzione", nodo.oggetto.nome, nodo.nome)  # type: ignore[attr-defined]
            nodo.tipo_calcolato = "funzione"  # type: ignore[attr-defined]
            return "funzione"
        base = self._espressione(nodo.oggetto, ambito, consentito_async)
        nome = nodo.nome
        if base.startswith("serbatoio("):
            nome_serbatoio = base[len("serbatoio("):-1]
            serbatoio = self.analisi.serbatoi.get(nome_serbatoio)
            if serbatoio is None:
                return "qualsiasi"
            if nome in serbatoio.stato:
                tipo = self._tipo_testo(serbatoio.stato[nome].tipo)
            elif nome in serbatoio.derivati:
                tipo = self._tipo_testo(serbatoio.derivati[nome].tipo)
            elif nome in serbatoio.azioni:
                nodo.risoluzione = ("serbatoio_azione", nome_serbatoio, nome)  # type: ignore[attr-defined]
                nodo.tipo_calcolato = "azione_serbatoio"  # type: ignore[attr-defined]
                return "azione_serbatoio"
            else:
                self._errore_tipo(nodo, f"Il serbatoio «{nome_serbatoio}» non ha «{nome}».")
                return "qualsiasi"
            nodo.risoluzione = ("serbatoio_campo", nome_serbatoio, nome)  # type: ignore[attr-defined]
            nodo.tipo_calcolato = tipo  # type: ignore[attr-defined]
            return tipo
        if base.startswith("ponte("):
            namespace = base[len("ponte("):-1]
            modulo = self._contratti_di(ambito, namespace)
            if modulo is None:
                return "qualsiasi"
            contratto = modulo.contratti.get(nome)
            if contratto is None:
                self._errore_tipo(nodo, f"Il contratto «{namespace}» non ha l'endpoint «{nome}».")
                return "qualsiasi"
            nodo.risoluzione = ("contratto", namespace, nome)  # type: ignore[attr-defined]
            nodo.contratto = contratto  # type: ignore[attr-defined]
            nodo.tipo_calcolato = "contratto"  # type: ignore[attr-defined]
            return "contratto"
        if base.startswith("modulo_funzioni("):
            modulo_nome = base[len("modulo_funzioni("):-1]
            firma_funzione = firma(modulo_nome, nome)
            if firma_funzione is None:
                self._errore_tipo(nodo, f"Il modulo «{modulo_nome}» non ha la funzione «{nome}».")
                return "qualsiasi"
            nodo.risoluzione = ("funzione", modulo_nome, nome)  # type: ignore[attr-defined]
            nodo.tipo_calcolato = "funzione"  # type: ignore[attr-defined]
            return "funzione"
        if base in ("mappa", "qualsiasi") or base.startswith("mappa("):
            nodo.tipo_calcolato = "qualsiasi"  # type: ignore[attr-defined]
            return "qualsiasi"
        if tipo_base(base) == "lista":
            if nome in ("lunghezza", "dimensione"):
                nodo.risoluzione = ("lista_lunghezza",)  # type: ignore[attr-defined]
                nodo.tipo_calcolato = "intero"  # type: ignore[attr-defined]
                return "intero"
            nodo.tipo_calcolato = "qualsiasi"  # type: ignore[attr-defined]
            return "qualsiasi"
        if tipo_base(base) == "testo":
            if nome == "lunghezza":
                nodo.risoluzione = ("testo_lunghezza",)  # type: ignore[attr-defined]
                nodo.tipo_calcolato = "intero"  # type: ignore[attr-defined]
                return "intero"
            nodo.tipo_calcolato = "qualsiasi"  # type: ignore[attr-defined]
            return "qualsiasi"
        # struttura del contratto
        struttura = self._struttura_di(ambito, tipo_base(base))
        if struttura is not None:
            campo = struttura.tipo_campo(nome)
            if campo is None:
                self._errore_tipo(nodo, f"La struttura «{struttura.nome}» non ha il campo «{nome}».")
                return "qualsiasi"
            nodo.risoluzione = ("campo_struttura", struttura.nome, nome)  # type: ignore[attr-defined]
            nodo.tipo_calcolato = campo  # type: ignore[attr-defined]
            return campo
        nodo.tipo_calcolato = "qualsiasi"  # type: ignore[attr-defined]
        return "qualsiasi"

    def _contratti_di(self, ambito: Ambito, namespace: str) -> Optional[ModuloContratti]:
        componente = ambito.componente
        modulo = componente.modulo if componente else self.analisi.principale
        if modulo is not None and namespace in modulo.contratti:
            return modulo.contratti[namespace]
        return self.analisi.contratti.get(namespace)

    def _struttura_di(self, ambito: Ambito, nome: str):
        for modulo in self.analisi.contratti.values():
            struttura = modulo.struttura(nome)
            if struttura is not None:
                return struttura
        return None

    def _binaria(self, nodo: ast.Binaria, ambito: Ambito, consentito_async: bool) -> str:
        sinistra = self._espressione(nodo.sinistra, ambito, consentito_async)
        destra = self._espressione(nodo.destra, ambito, consentito_async)
        operatore = nodo.operatore
        if operatore == "·":
            result = "testo"
        elif operatore in ("e", "o"):
            result = "logico"
        elif operatore in ("=", "==", "≠", "!=", "<>", "<", ">", "<=", ">=", "≤", "≥", "in"):
            result = "logico"
        elif operatore == "??":
            result = unifica(sinistra, destra)
        elif operatore in ("+", "-", "−", "*", "×", "/", "÷", "//", "%", "^"):
            if operatore == "+" and (sinistra == "testo" or destra == "testo" or sinistra == "nullo" or destra == "nullo"):
                result = "testo"
            elif sinistra in ("intero", "decimale", "reale", "qualsiasi") and destra in (
                "intero", "decimale", "reale", "qualsiasi"
            ):
                if sinistra == "reale" or destra == "reale":
                    result = "reale"
                elif sinistra == "decimale" or destra == "decimale" or operatore in ("/", "÷"):
                    result = "decimale"
                else:
                    result = "intero"
            elif sinistra in ("testo", "lista(qualsiasi)", "mappa", "qualsiasi") and operatore == "+":
                result = sinistra
            else:
                self._errore_tipo(nodo, f"L'operatore «{operatore}» non è definito per {sinistra} e {destra}.")
                result = "qualsiasi"
        else:
            result = "qualsiasi"
        nodo.tipo_calcolato = result  # type: ignore[attr-defined]
        return result

    def _chiamata(self, nodo: ast.Chiamata, ambito: Ambito, consentito_async: bool) -> str:
        funzione = nodo.funzione
        if isinstance(funzione, ast.Accesso):
            tipo_base_funzione = self._espressione(funzione, ambito, consentito_async)
        elif isinstance(funzione, ast.Riferimento):
            tipo_base_funzione = self._riferimento(funzione, ambito)
        else:
            tipo_base_funzione = self._espressione(funzione, ambito, consentito_async)
        if isinstance(funzione, ast.Accesso) and getattr(funzione, "contratto", None) is not None:
            contratto: Contratto = funzione.contratto  # type: ignore[attr-defined]
            if consentito_async is False:
                self.analisi.diagnosi.errore(
                    errore(
                        "TS-0706",
                        f"La chiamata al ponte «{contratto.nome}» è asincrona e non è ammessa in un'espressione sincrona.",
                        nodo.posizione,
                        "Spostare la chiamata in un'azione, in «nascita» o in «morte».",
                    )
                )
            self._valida_argomenti_ponte(nodo, contratto, ambito)
            nodo.risoluzione = ("ponte", contratto)  # type: ignore[attr-defined]
            nodo.tipo_calcolato = contratto.risposta  # type: ignore[attr-defined]
            return contratto.risposta
        if isinstance(funzione, ast.Riferimento) and getattr(funzione, "risoluzione", ("",))[0] == "funzione_globale":
            nome_globale = funzione.risoluzione[1]  # type: ignore[attr-defined]
            firma_funzione = GLOBALI.get(nome_globale)
            if firma_funzione is not None:
                self._valida_argomenti_builtin(nodo, firma_funzione, "base", nome_globale, ambito)
                nodo.risoluzione = ("funzione_globale", nome_globale)  # type: ignore[attr-defined]
                nodo.tipo_calcolato = firma_funzione.ritorno  # type: ignore[attr-defined]
                return firma_funzione.ritorno
        risoluzione_funzione = getattr(funzione, "risoluzione", None)
        if isinstance(funzione, ast.Accesso) and risoluzione_funzione and risoluzione_funzione[0] == "funzione":
            modulo_nome, nome_funzione = risoluzione_funzione[1], risoluzione_funzione[2]
            firma_funzione = firma(modulo_nome, nome_funzione)
            if firma_funzione is not None:
                self._valida_argomenti_builtin(nodo, firma_funzione, modulo_nome, nome_funzione, ambito)
                nodo.risoluzione = ("funzione", modulo_nome, nome_funzione)  # type: ignore[attr-defined]
                nodo.tipo_calcolato = firma_funzione.ritorno  # type: ignore[attr-defined]
                return firma_funzione.ritorno
        if isinstance(funzione, ast.Accesso) and getattr(funzione, "risoluzione", ("",))[0] == "serbatoio_azione":
            if ambito.puro:
                self.analisi.diagnosi.errore(
                    errore(
                        "TS-0503",
                        f"L'azione del serbatoio «{funzione.nome}» non può essere invocata da un nodo puro.",
                        nodo.posizione,
                    )
                )
            nodo.risoluzione = funzione.risoluzione  # type: ignore[attr-defined]
            nodo.tipo_calcolato = "vuoto"  # type: ignore[attr-defined]
            return "vuoto"
        if isinstance(funzione, ast.Riferimento) and getattr(funzione, "risoluzione", ("",))[0] == "azione":
            if ambito.puro:
                self.analisi.diagnosi.errore(
                    errore(
                        "TS-0503",
                        f"L'azione «{funzione.nome}» non può essere invocata da un nodo puro o da un template.",
                        nodo.posizione,
                    )
                )
            nodo.risoluzione = ("azione", funzione.nome)  # type: ignore[attr-defined]
            nodo.tipo_calcolato = "vuoto"  # type: ignore[attr-defined]
            return "vuoto"
        if getattr(funzione, "risoluzione", None) and funzione.risoluzione[0] in ("stato", "proprieta", "derivato"):  # type: ignore[attr-defined]
            self._errore_tipo(nodo, "Il valore non è una funzione e non può essere chiamato.")
            return "qualsiasi"
        self._errore_tipo(nodo, "Chiamata a una funzione non riconosciuta.")
        return "qualsiasi"

    def _valida_argomenti_builtin(self, nodo: ast.Chiamata, firma_funzione: Firma, modulo: str, nome: str, ambito: Ambito) -> None:
        parametri = firma_funzione.parametri
        if not firma_funzione.variadico and len(nodo.argomenti) > len(parametri):
            self.analisi.diagnosi.errore(
                errore(
                    "TS-0304",
                    f"«{modulo}.{nome}» accetta {len(parametri)} argomenti, ne ha ricevuti {len(nodo.argomenti)}.",
                    nodo.posizione,
                )
            )
        if not parametri and nodo.argomenti:
            self.analisi.diagnosi.errore(
                errore("TS-0304", f"«{modulo}.{nome}» non accetta argomenti.", nodo.posizione)
            )
        for indice, argomento in enumerate(nodo.argomenti):
            tipo = self._espressione(argomento.valore, ambito, consentito_async=True)
            if indice < len(parametri) and parametri[indice] != "qualsiasi":
                if not compatibile(parametri[indice], tipo):
                    self.analisi.diagnosi.errore(
                        errore(
                            "TS-0302",
                            f"L'argomento {indice + 1} di «{modulo}.{nome}» è {tipo}, atteso {parametri[indice]}.",
                            argomento.posizione,
                        )
                    )

    def _valida_argomenti_ponte(self, nodo: ast.Chiamata, contratto: Contratto, ambito: Ambito) -> None:
        forniti: dict[str, str] = {}
        posizionali = [a for a in nodo.argomenti if a.nome is None]
        nominati = {a.nome: a for a in nodo.argomenti if a.nome is not None}
        for indice, argomento in enumerate(posizionali):
            if indice >= len(contratto.richiesta):
                self.analisi.diagnosi.errore(
                    errore("TS-0305", f"Parametro in eccesso per «{contratto.nome}».", argomento.posizione)
                )
                continue
            parametro = contratto.richiesta[indice]
            if parametro.nome in nominati:
                self.analisi.diagnosi.errore(
                    errore("TS-0305", f"Parametro «{parametro.nome}» fornito due volte.", argomento.posizione)
                )
            forniti[parametro.nome] = self._espressione(argomento.valore, ambito, consentito_async=True)
        for nome, argomento in nominati.items():
            parametro = next((p for p in contratto.richiesta if p.nome == nome), None)
            if parametro is None:
                self.analisi.diagnosi.errore(
                    errore("TS-0305", f"«{contratto.nome}» non ha il parametro «{nome}».", argomento.posizione)
                )
                continue
            forniti[nome] = self._espressione(argomento.valore, ambito, consentito_async=True)
        for parametro in contratto.richiesta:
            if parametro.nome not in forniti:
                if parametro.obbligatorio:
                    self.analisi.diagnosi.errore(
                        errore(
                            "TS-0304",
                            f"Manca il parametro obbligatorio «{parametro.nome}» per «{contratto.nome}».",
                            nodo.posizione,
                        )
                    )
                continue
            tipo = forniti[parametro.nome]
            if not compatibile(parametro.tipo, tipo):
                self.analisi.diagnosi.errore(
                    errore(
                        "TS-0302",
                        f"Il parametro «{parametro.nome}» è {tipo}, atteso {parametro.tipo}.",
                        nodo.posizione,
                    )
                )

    def _errore_tipo(self, nodo: ast.NodoTessuto, messaggio: str) -> None:
        self.analisi.diagnosi.errore(errore("TS-0303", messaggio, nodo.posizione))

    # ------------------------------------------------------------------ istruzioni
    def _istruzioni(self, istruzioni: list[ast.NodoTessuto], ambito: Ambito) -> None:
        for istruzione in istruzioni:
            self._istruzione(istruzione, ambito)

    def _istruzione(self, nodo: ast.NodoTessuto, ambito: Ambito) -> None:
        if isinstance(nodo, ast.Aggiorna):
            self._aggiorna(nodo, ambito)
        elif isinstance(nodo, ast.DichiarazioneLocale):
            tipo = self._espressione(nodo.valore, ambito, consentito_async=True)
            if nodo.tipo is not None:
                atteso = self._tipo_testo(nodo.tipo)
                if not compatibile(atteso, tipo):
                    self.analisi.diagnosi.errore(
                        errore("TS-0302", f"«{nodo.nome}» è {tipo}, atteso {atteso}.", nodo.posizione)
                    )
                tipo = atteso
            if ambito.cerca(nodo.nome) is not None:
                self.analisi.diagnosi.errore(
                    errore("TS-0307", f"«{nodo.nome}» è già dichiarato in questo ambito.", nodo.posizione)
                )
            ambito.dichiara(nodo.nome, tipo)
            nodo.risoluzione = ("locale", nodo.nome)  # type: ignore[attr-defined]
        elif isinstance(nodo, ast.Se):
            self._espressione(nodo.condizione, ambito, consentito_async=True)
            ambito.spingi()
            self._istruzioni(nodo.corpo, ambito)
            ambito.pop()
            if nodo.altrimenti:
                ambito.spingi()
                self._istruzioni(nodo.altrimenti, ambito)
                ambito.pop()
        elif isinstance(nodo, ast.PerOgni):
            tipo = self._espressione(nodo.iterabile, ambito, consentito_async=True)
            elemento = tipo_elemento(tipo) if tipo_base(tipo) == "lista" else "qualsiasi"
            ambito.spingi()
            ambito.dichiara(nodo.nome, elemento)
            self._istruzioni(nodo.corpo, ambito)
            ambito.pop()
        elif isinstance(nodo, ast.Ripeti):
            self._espressione(nodo.volte, ambito, consentito_async=True)
            ambito.spingi()
            self._istruzioni(nodo.corpo, ambito)
            ambito.pop()
        elif isinstance(nodo, ast.Mentre):
            self._espressione(nodo.condizione, ambito, consentito_async=True)
            ambito.spingi()
            self._istruzioni(nodo.corpo, ambito)
            ambito.pop()
        elif isinstance(nodo, ast.Scegli):
            self._espressione(nodo.soggetto, ambito, consentito_async=True)
            for ramo in nodo.rami:
                for valore in ramo.valori:
                    self._espressione(valore, ambito, consentito_async=True)
                ambito.spingi()
                self._istruzioni(ramo.corpo, ambito)
                ambito.pop()
            if nodo.altrimenti:
                ambito.spingi()
                self._istruzioni(nodo.altrimenti, ambito)
                ambito.pop()
        elif isinstance(nodo, ast.Prova):
            ambito.spingi()
            self._istruzioni(nodo.corpo, ambito)
            ambito.pop()
            ambito.spingi()
            ambito.dichiara(nodo.nome_errore, "mappa")
            self._istruzioni(nodo.riprendi, ambito)
            ambito.pop()
            if nodo.finalmente:
                self._istruzioni(nodo.finalmente, ambito)
        elif isinstance(nodo, ast.Lancia):
            self._espressione(nodo.espressione, ambito, consentito_async=True)
        elif isinstance(nodo, ast.Emetti):
            if nodo.espressione is not None:
                tipo = self._espressione(nodo.espressione, ambito, consentito_async=True)
            else:
                tipo = "nullo"
            evento = None
            if ambito.componente is not None:
                evento = ambito.componente.eventi.get(nodo.nome)
            if evento is None:
                self.analisi.diagnosi.errore(
                    errore(
                        "TS-0410",
                        f"L'evento «{nodo.nome}» non è dichiarato nel componente.",
                        nodo.posizione,
                        "Dichiararlo con «evento nome : tipo».",
                    )
                )
            else:
                atteso = self._tipo_testo(evento.tipo)
                if not compatibile(atteso, tipo):
                    self.analisi.diagnosi.errore(
                        errore("TS-0302", f"L'evento «{nodo.nome}» emette {tipo}, atteso {atteso}.", nodo.posizione)
                    )
        elif isinstance(nodo, ast.Naviga):
            self._espressione(nodo.espressione, ambito, consentito_async=True)
        elif isinstance(nodo, ast.Restituisci):
            if nodo.espressione is not None:
                self._espressione(nodo.espressione, ambito, consentito_async=True)
        elif isinstance(nodo, ast.Ferma) or isinstance(nodo, ast.Continua):
            pass
        elif isinstance(nodo, ast.EspressioneIstruzione):
            self._espressione(nodo.espressione, ambito, consentito_async=True)
            nodo.esegui = True

    def _aggiorna(self, nodo: ast.Aggiorna, ambito: Ambito) -> None:
        bersaglio = nodo.bersaglio
        tipo_atteso = "qualsiasi"
        risoluzione = None
        if isinstance(bersaglio, ast.Riferimento):
            locale = ambito.cerca(bersaglio.nome)
            componente = ambito.componente
            if locale is not None:
                tipo_atteso = locale
                risoluzione = ("locale", bersaglio.nome)
            elif componente is not None and bersaglio.nome in componente.stato:
                filo = componente.stato[bersaglio.nome]
                if filo.fisso:
                    self.analisi.diagnosi.errore(
                        errore("TS-0406", f"Lo stato «{bersaglio.nome}» è fisso e non può essere aggiornato.", nodo.posizione)
                    )
                tipo_atteso = self._tipo_testo(filo.tipo)
                risoluzione = ("stato", bersaglio.nome)
            elif componente is not None and bersaglio.nome in componente.proprieta:
                self.analisi.diagnosi.errore(
                    errore(
                        "TS-0406",
                        f"La proprietà «{bersaglio.nome}» è immutabile: il componente non può modificarla.",
                        nodo.posizione,
                        "Emettere un evento verso il genitore oppure copiare il valore in uno stato locale.",
                    )
                )
            else:
                self.analisi.diagnosi.errore(
                    errore("TS-0306", f"«{bersaglio.nome}» non è uno stato aggiornabile.", nodo.posizione)
                )
        elif isinstance(bersaglio, ast.Accesso):
            base = self._espressione(bersaglio.oggetto, ambito, consentito_async=True)
            if base.startswith("serbatoio("):
                nome_serbatoio = base[len("serbatoio("):-1]
                serbatoio = self.analisi.serbatoi.get(nome_serbatoio)
                if serbatoio is not None and bersaglio.nome in serbatoio.stato:
                    filo = serbatoio.stato[bersaglio.nome]
                    if filo.fisso:
                        self.analisi.diagnosi.errore(
                            errore("TS-0406", f"Il campo «{bersaglio.nome}» del serbatoio è fisso.", nodo.posizione)
                        )
                    tipo_atteso = self._tipo_testo(filo.tipo)
                    risoluzione = ("serbatoio_campo", nome_serbatoio, bersaglio.nome)
                else:
                    self.analisi.diagnosi.errore(
                        errore("TS-0306", f"«{bersaglio.nome}» non è un campo aggiornabile del serbatoio.", nodo.posizione)
                    )
            else:
                self.analisi.diagnosi.errore(
                    errore(
                        "TS-0503",
                        "Si può aggiornare solo uno stato locale o un campo di serbatoio.",
                        nodo.posizione,
                    )
                )
        else:
            self.analisi.diagnosi.errore(
                errore("TS-0503", "Bersaglio di «aggiorna» non valido.", nodo.posizione)
            )
        tipo = self._espressione(nodo.espressione, ambito, consentito_async=True)
        if risoluzione is not None and not compatibile(tipo_atteso, tipo):
            self.analisi.diagnosi.errore(
                errore("TS-0302", f"«aggiorna» assegna {tipo}, atteso {tipo_atteso}.", nodo.posizione)
            )
        nodo.risoluzione = risoluzione  # type: ignore[attr-defined]

    # ------------------------------------------------------------------ interfaccia
    def _interfaccia(self, nodo: ast.NodoInterfaccia, ambito: Ambito, modulo: ModuloCaricato, pagina: bool) -> None:
        if isinstance(nodo, ast.TestoUI):
            for parte in nodo.parti:
                if isinstance(parte, ast.NodoTessuto):
                    self._espressione(parte, ambito, consentito_async=False)
            return
        if isinstance(nodo, ast.Elemento):
            self._elemento(nodo, ambito, modulo)
            return
        if isinstance(nodo, ast.SeUI):
            self._espressione(nodo.condizione, ambito, consentito_async=False)
            for voce in nodo.corpo:
                self._interfaccia(voce, ambito, modulo, pagina)
            for voce in nodo.altrimenti:
                self._interfaccia(voce, ambito, modulo, pagina)
            return
        if isinstance(nodo, ast.PerUI):
            tipo = self._espressione(nodo.iterabile, ambito, consentito_async=False)
            if tipo_base(tipo) not in ("lista", "insieme", "mappa", "qualsiasi"):
                self.analisi.diagnosi.errore(
                    errore("TS-0302", f"«per» richiede una lista, trovato {tipo}.", nodo.posizione)
                )
            elemento = tipo_elemento(tipo) if tipo_base(tipo) in ("lista", "insieme") else "qualsiasi"
            ambito.spingi()
            ambito.dichiara(nodo.nome, elemento)
            if nodo.chiave is not None:
                chiave = self._espressione(nodo.chiave, ambito, consentito_async=False)
                if chiave not in ("testo", "intero", "qualsiasi"):
                    self.analisi.diagnosi.errore(
                        errore("TS-0302", f"La chiave di elenco deve essere testo o intero, trovato {chiave}.", nodo.chiave.posizione)
                    )
            for voce in nodo.corpo:
                self._interfaccia(voce, ambito, modulo, pagina)
            ambito.pop()
            for voce in nodo.vuoto:
                self._interfaccia(voce, ambito, modulo, pagina)
            return
        if isinstance(nodo, ast.ScegliUI):
            self._espressione(nodo.soggetto, ambito, consentito_async=False)
            for caso in nodo.casi:
                for valore in caso.valori:
                    self._espressione(valore, ambito, consentito_async=False)
                for voce in caso.corpo:
                    self._interfaccia(voce, ambito, modulo, pagina)
            for voce in nodo.altrimenti:
                self._interfaccia(voce, ambito, modulo, pagina)
            return
        if isinstance(nodo, ast.Incavo):
            componente = ambito.componente
            if componente is None or componente.è_pagina:
                self.analisi.diagnosi.errore(
                    errore("TS-0409", "«incavo» è ammesso solo dentro un componente.", nodo.posizione)
                )
            else:
                componente.usa_incavo = True
                componente.slots.add(nodo.nome)
                for voce in nodo.figli:
                    self._interfaccia(voce, ambito, modulo, pagina)
            return
        if isinstance(nodo, ast.Dinamico):
            self._espressione(nodo.componente, ambito, consentito_async=False)
            if nodo.dati is not None:
                tipo = self._espressione(nodo.dati, ambito, consentito_async=False)
                if tipo_base(tipo) != "mappa":
                    self.analisi.diagnosi.errore(
                        errore("TS-0302", f"«dati» deve essere una mappa, trovato {tipo}.", nodo.dati.posizione)
                    )
            return

    def _elemento(self, nodo: ast.Elemento, ambito: Ambito, modulo: ModuloCaricato) -> None:
        primitive = PRIMITIVI.get(nodo.nome)
        componente = None if primitive else self._componente_visibile(modulo, nodo.nome)
        if primitive is None and componente is None:
            self.analisi.diagnosi.errore(
                errore(
                    "TS-0401",
                    f"Elemento o componente sconosciuto: «{nodo.nome}».",
                    nodo.posizione,
                    "Usare un primitivo (testo, riga, colonna, …) o un componente dichiarato.",
                )
            )
            return
        if componente is not None:
            nodo.componente_analizzato = componente  # type: ignore[attr-defined]
            if ambito.componente is not None:
                ambito.componente.usa_componenti.add(self._chiave_componente(componente))
            self._valida_componente_usato(nodo, componente, ambito)
        else:
            nodo.primitivo = primitive  # type: ignore[attr-defined]
            self._valida_primitivo(nodo, primitive, ambito)
        for figlio in nodo.figli:
            if componente is not None and isinstance(figlio, ast.Incavo):
                for voce in figlio.figli:
                    self._interfaccia(voce, ambito, modulo, componente.è_pagina)
            else:
                self._interfaccia(figlio, ambito, modulo, componente is not None and componente.è_pagina)

    def _chiave_componente(self, componente: ComponenteAnalizzato) -> str:
        return f"{componente.modulo.percorso}::{componente.nome}"

    def _valida_primitivo(self, nodo: ast.Elemento, primitive: Primitivo, ambito: Ambito) -> None:
        ammesse = primitive.proprieta_totale()
        eventi = set(primitive.eventi) | set(EVENTI_DOM)
        visti: set[str] = set()
        for attributo in nodo.attributi:
            nome = attributo.nome
            if nome in visti:
                self.analisi.diagnosi.errore(
                    errore("TS-0209", f"Attributo «{nome}» ripetuto su «{nodo.nome}».", attributo.posizione)
                )
            visti.add(nome)
            if nome in ("classe", "id"):
                tipo = self._espressione(attributo.valore, ambito, consentito_async=False)
                if not compatibile("testo", tipo):
                    self.analisi.diagnosi.errore(
                        errore("TS-0302", f"«{nome}» deve essere testo, trovato {tipo}.", attributo.posizione)
                    )
                continue
            if nome == "modello":
                self._valida_modello(attributo, primitive, ambito, nodo.nome)
                continue
            if nome in eventi:
                self._valida_gestore(attributo, ambito)
                continue
            if nome not in ammesse:
                self.analisi.diagnosi.errore(
                    errore(
                        "TS-0402",
                        f"«{nodo.nome}» non ha la proprietà «{nome}».",
                        attributo.posizione,
                        "Controllare la documentazione del primitivo.",
                    )
                )
                continue
            if nome in PROPRIETA_STILE_INLINE and isinstance(attributo.valore, ast.Riferimento):
                # nelle proprietà di stile inline una parola non dichiarata è un valore
                # (per esempio «posizione: relativo», «giustifica: fine»), non un riferimento
                if not self._nome_noto(ambito, attributo.valore.nome):
                    attributo.valore = ast.TestoInterpolato(
                        posizione=attributo.valore.posizione,
                        parti=[attributo.valore.nome],
                    )
            tipo = self._espressione(attributo.valore, ambito, consentito_async=False)
            specifica = ammesse[nome]
            atteso = _TIPO_PRIMITIVO_A_TESSUTO.get(specifica.tipo, "qualsiasi")
            if atteso != "qualsiasi" and not compatibile(atteso, tipo):
                self.analisi.diagnosi.errore(
                    errore("TS-0302", f"La proprietà «{nome}» di «{nodo.nome}» è {tipo}, atteso {atteso}.", attributo.posizione)
                )
            if specifica.valori:
                valore = attributo.valore
                if isinstance(valore, ast.TestoInterpolato) and all(isinstance(p, str) for p in valore.parti):
                    testo = "".join(valore.parti)
                    if testo not in specifica.valori:
                        self.analisi.diagnosi.errore(
                            errore(
                                "TS-0302",
                                f"«{nome}» vale «{testo}»; valori ammessi: {', '.join(specifica.valori)}.",
                                attributo.posizione,
                            )
                        )
        for nome, specifica in ammesse.items():
            if specifica.obbligatoria and nome not in visti:
                self.analisi.diagnosi.errore(
                    errore("TS-0403", f"«{nodo.nome}» richiede la proprietà «{nome}».", nodo.posizione)
                )
        if nodo.figli and not primitive.accetta_figli:
            self.analisi.diagnosi.errore(
                errore("TS-0407", f"«{nodo.nome}» non accetta contenuto annidato.", nodo.posizione)
            )
        if primitive.accetta_contenuto and nodo.figli:
            self.analisi.diagnosi.errore(
                errore("TS-0407", f"«{nodo.nome}» accetta «contenuto:», non figli annidati.", nodo.posizione)
            )

    def _nome_noto(self, ambito: Ambito, nome: str) -> bool:
        if ambito.cerca(nome) is not None:
            return True
        if nome in ("evento", "rotta"):
            return True
        componente = ambito.componente
        if componente is not None:
            if nome in componente.proprieta or nome in componente.stato or nome in componente.derivati:
                return True
            if nome in componente.azioni:
                return True
        return nome in self.analisi.serbatoi

    def _valida_modello(self, attributo: ast.Attributo, primitive: Primitivo, ambito: Ambito, nodo_nome: str) -> None:
        valore = attributo.valore
        risoluzione = None
        tipo = "qualsiasi"
        if isinstance(valore, ast.Riferimento):
            if ambito.cerca(valore.nome) is not None:
                self.analisi.diagnosi.errore(
                    errore("TS-0406", "«modello» non può puntare a una variabile locale di azione.", attributo.posizione)
                )
                return
            componente = ambito.componente
            if componente is not None and valore.nome in componente.stato:
                filo = componente.stato[valore.nome]
                if filo.fisso:
                    self.analisi.diagnosi.errore(
                        errore("TS-0406", f"Lo stato «{valore.nome}» è fisso e non può essere associato a un campo.", attributo.posizione)
                    )
                tipo = self._tipo_testo(filo.tipo)
                risoluzione = ("stato", valore.nome)
            elif componente is not None and valore.nome in componente.proprieta:
                self.analisi.diagnosi.errore(
                    errore("TS-0406", f"La proprietà «{valore.nome}» non è aggiornabile da un campo.", attributo.posizione)
                )
                return
            else:
                self.analisi.diagnosi.errore(
                    errore("TS-0306", f"«{valore.nome}» non è uno stato associabile al campo.", attributo.posizione)
                )
                return
        elif isinstance(valore, ast.Accesso):
            base = self._espressione(valore.oggetto, ambito, consentito_async=False)
            if base.startswith("serbatoio("):
                nome_serbatoio = base[len("serbatoio("):-1]
                serbatoio = self.analisi.serbatoi.get(nome_serbatoio)
                if serbatoio is not None and valore.nome in serbatoio.stato:
                    tipo = self._tipo_testo(serbatoio.stato[valore.nome].tipo)
                    risoluzione = ("serbatoio_campo", nome_serbatoio, valore.nome)
            if risoluzione is None:
                self.analisi.diagnosi.errore(
                    errore("TS-0306", "«modello» richiede uno stato o un campo di serbatoio.", attributo.posizione)
                )
                return
        else:
            self.analisi.diagnosi.errore(
                errore("TS-0306", "«modello» richiede il nome di uno stato.", attributo.posizione)
            )
            return
        atteso = "logico" if nodo_nome in ("casella", "interruttore") else "qualsiasi"
        attributo.risoluzione = risoluzione  # type: ignore[attr-defined]
        attributo.tipo_modello = tipo  # type: ignore[attr-defined]
        if nodo_nome in ("casella", "interruttore") and not compatibile("logico", tipo):
            self.analisi.diagnosi.errore(
                errore("TS-0302", f"«modello» di un interruttore deve essere logico, trovato {tipo}.", attributo.posizione)
            )
        if nodo_nome in ("ingresso", "area_testo", "selezione"):
            if tipo not in ("testo", "intero", "decimale", "reale", "qualsiasi"):
                self.analisi.diagnosi.errore(
                    errore("TS-0302", f"«modello» di un campo deve essere testo o numero, trovato {tipo}.", attributo.posizione)
                )

    def _valida_gestore(self, attributo: ast.Attributo, ambito: Ambito) -> None:
        valore = attributo.valore
        if not isinstance(valore, ast.Riferimento):
            self.analisi.diagnosi.errore(
                errore(
                    "TS-0405",
                    f"Il gestore di «{attributo.nome}» deve essere il nome di un'azione.",
                    attributo.posizione,
                )
            )
            return
        componente = ambito.componente
        if componente is None or valore.nome not in componente.azioni:
            self.analisi.diagnosi.errore(
                errore(
                    "TS-0405",
                    f"L'azione «{valore.nome}» non esiste nel componente.",
                    attributo.posizione,
                    "Dichiarare l'azione con «azione nome» oppure correggere il nome.",
                )
            )
            return
        attributo.gestore = True
        attributo.risoluzione = ("azione", valore.nome)  # type: ignore[attr-defined]
        valore.risoluzione = ("azione", valore.nome)  # type: ignore[attr-defined]
        valore.tipo_calcolato = "azione"  # type: ignore[attr-defined]

    def _valida_componente_usato(self, nodo: ast.Elemento, componente: ComponenteAnalizzato, ambito: Ambito) -> None:
        visti: set[str] = set()
        for attributo in nodo.attributi:
            nome = attributo.nome
            if nome in visti:
                self.analisi.diagnosi.errore(
                    errore("TS-0209", f"Proprietà «{nome}» ripetuta su «{nodo.nome}».", attributo.posizione)
                )
            visti.add(nome)
            if nome == "incavo":
                continue
            if nome in componente.eventi:
                self._valida_gestore(attributo, ambito)
                attributo.evento_componente = nome  # type: ignore[attr-defined]
                continue
            if nome not in componente.proprieta:
                self.analisi.diagnosi.errore(
                    errore(
                        "TS-0402",
                        f"Il componente «{componente.nome}» non ha la proprietà «{nome}».",
                        attributo.posizione,
                        "Le proprietà sono dichiarate nel blocco «fili» del componente.",
                    )
                )
                continue
            parametro = componente.proprieta[nome]
            tipo = self._espressione(attributo.valore, ambito, consentito_async=False)
            atteso = self._tipo_testo(parametro.tipo)
            if not compatibile(atteso, tipo):
                self.analisi.diagnosi.errore(
                    errore(
                        "TS-0302",
                        f"La proprietà «{nome}» di «{componente.nome}» riceve {tipo}, atteso {atteso}.",
                        attributo.posizione,
                    )
                )
            attributo.proprieta_componente = nome  # type: ignore[attr-defined]
        for nome, parametro in componente.proprieta.items():
            if nome not in visti and parametro.predefinito is None:
                self.analisi.diagnosi.errore(
                    errore(
                        "TS-0403",
                        f"«{componente.nome}» richiede la proprietà «{nome}».",
                        nodo.posizione,
                    )
                )
        if nodo.figli:
            if not componente.usa_incavo:
                self.analisi.diagnosi.errore(
                    errore(
                        "TS-0407",
                        f"«{componente.nome}» non dichiara un «incavo» e non accetta contenuto.",
                        nodo.posizione,
                    )
                )
            # Gli incavi diretti (`incavo nome: «…»` come figlio del componente) selezionano
            # uno slot nominato; i figli restanti vanno allo slot predefinito.
            nomi_slot: list[str] = []
            for figlio in nodo.figli:
                if isinstance(figlio, ast.Incavo):
                    nomi_slot.append(figlio.nome)
            if not nomi_slot:
                nome_incavo = "predefinito"
                esplicito = False
                for attributo in nodo.attributi:
                    if attributo.nome == "incavo":
                        esplicito = True
                        if isinstance(attributo.valore, ast.TestoInterpolato) and all(isinstance(p, str) for p in attributo.valore.parti):
                            nome_incavo = "".join(attributo.valore.parti)
                if not esplicito and len(componente.slots) == 1:
                    nome_incavo = next(iter(componente.slots))
                nomi_slot = [nome_incavo]
            for nome_incavo in nomi_slot:
                if componente.slots and nome_incavo not in componente.slots and "predefinito" not in componente.slots:
                    self.analisi.diagnosi.errore(
                        errore("TS-0407", f"Il componente «{componente.nome}» non ha l'incavo «{nome_incavo}».", nodo.posizione)
                    )

    # ------------------------------------------------------------------ serbatoi
    def _analizza_serbatoi(self) -> None:
        for modulo in self.analisi.moduli:
            for serbatoio in modulo.serbatoi.values():
                analizzato = SerbatoioAnalizzato(nome=serbatoio.nome, ast=serbatoio)
                if serbatoio.nome in self.analisi.serbatoi:
                    self.analisi.diagnosi.errore(
                        errore("TS-0307", f"Il serbatoio «{serbatoio.nome}» è dichiarato due volte.", serbatoio.posizione)
                    )
                self.analisi.serbatoi[serbatoio.nome] = analizzato
                for filo in serbatoio.stato:
                    if filo.nome in analizzato.stato:
                        self.analisi.diagnosi.errore(
                            errore("TS-0307", f"Campo «{filo.nome}» duplicato nel serbatoio.", filo.posizione)
                        )
                        continue
                    analizzato.stato[filo.nome] = filo
                    if filo.valore is not None:
                        tipo = self._espressione(filo.valore, Ambito(), consentito_async=False)
                        atteso = self._tipo_testo(filo.tipo)
                        if filo.tipo is not None and not compatibile(atteso, tipo):
                            self.analisi.diagnosi.errore(
                                errore("TS-0302", f"Il campo «{filo.nome}» è {tipo}, atteso {atteso}.", filo.posizione)
                            )
                for nodo in serbatoio.derivati:
                    if nodo.nome in analizzato.derivati or nodo.nome in analizzato.stato:
                        self.analisi.diagnosi.errore(
                            errore("TS-0307", f"«{nodo.nome}» duplicato nel serbatoio.", nodo.posizione)
                        )
                        continue
                    analizzato.derivati[nodo.nome] = nodo
                    dipendenze: set[str] = set()
                    ambito = Ambito(serbatoio=analizzato, puro=True, dipendenze=dipendenze)
                    self._espressione(nodo.espressione, ambito, consentito_async=False)
                    analizzato.dipendenze[nodo.nome] = dipendenze
                for azione in serbatoio.azioni:
                    if azione.nome in analizzato.azioni:
                        self.analisi.diagnosi.errore(
                            errore("TS-0307", f"Azione «{azione.nome}» duplicata nel serbatoio.", azione.posizione)
                        )
                        continue
                    analizzato.azioni[azione.nome] = azione
                    ambito = Ambito(serbatoio=analizzato, async_consentito=True)
                    self._istruzioni(azione.corpo, ambito)

    # ------------------------------------------------------------------ applicazione
    def _analizza_applicazioni(self) -> None:
        app = self.analisi.applicazione
        if app is None:
            self.analisi.diagnosi.errore(
                errore(
                    "TS-0411",
                    "Il progetto non dichiara un'applicazione Tessuto.",
                    suggerimento="Aggiungere un blocco «applicazione Nome» con almeno un «percorso».",
                )
            )
            return
        modulo = self.analisi.app_modulo
        if modulo is None:
            return
        if app.tema_predefinito not in self.analisi.temi:
            self.analisi.diagnosi.errore(
                errore(
                    "TS-0411",
                    f"Il tema predefinito «{app.tema_predefinito}» non esiste.",
                    app.posizione,
                    f"Temi dichiarati: {', '.join(sorted(self.analisi.temi))}.",
                )
            )
        visti: set[str] = set()
        for percorso in app.percorsi:
            if not isinstance(percorso.percorso, ast.TestoInterpolato) or not all(
                isinstance(p, str) for p in percorso.percorso.parti
            ):
                self.analisi.diagnosi.errore(
                    errore("TS-0411", "Il percorso di una rotta deve essere un testo letterale.", percorso.posizione)
                )
                continue
            testo = "".join(percorso.percorso.parti)
            if not testo.startswith("/"):
                self.analisi.diagnosi.errore(
                    errore("TS-0411", f"Il percorso «{testo}» deve iniziare con «/».", percorso.posizione)
                )
            # Lo stesso percorso può comparire più volte con guardie diverse (per esempio
            # «/» per l'accesso e «/» per la dashboard). Il router prova le rotte in ordine.
            visti.add(testo)
            pagina = self._pagina_visibile(modulo, percorso.pagina)
            if pagina is None:
                self.analisi.diagnosi.errore(
                    errore(
                        "TS-0411",
                        f"La pagina «{percorso.pagina}» non esiste.",
                        percorso.posizione,
                        "Dichiararla con «pagina Nome» nello stesso modulo o importarla.",
                    )
                )
            else:
                percorso.pagina_analizzata = pagina  # type: ignore[attr-defined]
            if percorso.guardia is not None:
                tipo = self._espressione(percorso.guardia, Ambito(), consentito_async=False)
                if tipo not in ("logico", "qualsiasi"):
                    self.analisi.diagnosi.errore(
                        errore("TS-0302", f"La guardia della rotta è {tipo}, attesa logica.", percorso.guardia.posizione)
                    )
        if app.altrimenti:
            pagina = self._pagina_visibile(modulo, app.altrimenti)
            if pagina is None:
                self.analisi.diagnosi.errore(
                    errore("TS-0411", f"La pagina di riserva «{app.altrimenti}» non esiste.", app.posizione)
                )
            else:
                app.pagina_altrimenti = pagina  # type: ignore[attr-defined]
        if not app.percorsi:
            self.analisi.diagnosi.errore(
                errore("TS-0411", "L'applicazione non dichiara alcun percorso.", app.posizione)
            )

    # ------------------------------------------------------------------ cicli
    def _rileva_ricorsioni(self) -> None:
        grafo: dict[str, set[str]] = {}
        nomi: dict[str, ComponenteAnalizzato] = {}
        for componente in self.analisi.componenti.values():
            chiave = self._chiave_componente(componente)
            nomi[chiave] = componente
            grafo[chiave] = set(componente.usa_componenti)
        stato: dict[str, int] = {}
        pila: list[str] = []

        def visita(nodo: str) -> None:
            stato[nodo] = 1
            pila.append(nodo)
            for successivo in grafo.get(nodo, set()):
                if successivo not in grafo:
                    continue
                if stato.get(successivo) == 1:
                    ciclo = pila[pila.index(successivo):] + [successivo]
                    nomi_ciclo = " → ".join(
                        (nomi[c].nome if c in nomi else c.split("::")[-1]) for c in ciclo
                    )
                    componente = nomi.get(nodo)
                    self.analisi.diagnosi.errore(
                        errore(
                            "TS-0408",
                            f"Ricorsione di componenti: {nomi_ciclo}.",
                            componente.ast.posizione if componente else None,
                            "Un componente non può contenere se stesso, nemmeno indirettamente.",
                        )
                    )
                elif stato.get(successivo, 0) == 0:
                    visita(successivo)
            pila.pop()
            stato[nodo] = 2

        for nodo in grafo:
            if stato.get(nodo, 0) == 0:
                visita(nodo)

    def _rileva_cicli_reattivi(self) -> None:
        for componente in self.analisi.componenti.values():
            grafo = componente.dipendenze
            stato: dict[str, int] = {}
            pila: list[str] = []

            def visita(nome: str) -> None:
                stato[nome] = 1
                pila.append(nome)
                for successivo in grafo.get(nome, set()):
                    if successivo not in grafo:
                        continue
                    if stato.get(successivo) == 1:
                        ciclo = pila[pila.index(successivo):] + [successivo]
                        self.analisi.diagnosi.errore(
                            errore(
                                "TS-0501",
                                f"Dipendenza circolare fra derivati: {' → '.join(ciclo)}.",
                                componente.derivati.get(nome).posizione if nome in componente.derivati else componente.ast.posizione,
                                "Rimuovere il riferimento che chiude il ciclo.",
                            )
                        )
                    elif stato.get(successivo, 0) == 0:
                        visita(successivo)
                pila.pop()
                stato[nome] = 2

            for nome in grafo:
                if stato.get(nome, 0) == 0:
                    visita(nome)
        for serbatoio in self.analisi.serbatoi.values():
            for nome, dipendenze in serbatoio.dipendenze.items():
                if nome in dipendenze:
                    self.analisi.diagnosi.errore(
                        errore(
                            "TS-0501",
                            f"Il derivato «{nome}» dipende da se stesso.",
                            serbatoio.derivati[nome].posizione,
                        )
                    )


def analizza_progetto(percorso: str, radice: Optional[str] = None) -> Analisi:
    return AnalizzatoreSemantico(radice).analizza(percorso)

"""Albero sintattico astratto (AST) di Tessuto.

L'AST è puramente descrittivo e indipendente dal compilatore e dal runtime. Ogni nodo porta la
posizione nel file `.tessuto`, così ogni diagnosi successiva può indicare il sorgente reale e
non il codice generato.

Famiglie di nodi:

* **modulo** — importazioni, temi, serbatoi, componenti, pagine, applicazione;
* **tipi** — nominali, parametrici, facoltativi;
* **espressioni** — letterali, riferimenti, operazioni, accessi, chiamate, interpolazioni;
* **istruzioni** — aggiornamenti, controllo, errori, eventi, navigazione, locali;
* **interfaccia** — elementi, testo, condizionali, cicli, scelta, incavo, dinamico;
* **stile** — regole, stati, richieste media, animazioni, token di tema.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import Any, ClassVar, Optional

from linguaggio.diagnostica.errori import Posizione


# ============================================================================ base
@dataclass
class NodoTessuto:
    posizione: Posizione = field(default_factory=lambda: Posizione(0, 0, ""))

    __test__: ClassVar[bool] = False

    def figli(self) -> list["NodoTessuto"]:
        risultato: list[NodoTessuto] = []
        for valore in vars(self).values():
            if isinstance(valore, NodoTessuto):
                risultato.append(valore)
            elif isinstance(valore, (list, tuple)):
                for elemento in valore:
                    if isinstance(elemento, NodoTessuto):
                        risultato.append(elemento)
                    elif isinstance(elemento, (list, tuple)):
                        risultato.extend(e for e in elemento if isinstance(e, NodoTessuto))
        return risultato


# ============================================================================ tipi
@dataclass
class Tipo(NodoTessuto):
    nome: str = ""
    argomenti: list["Tipo"] = field(default_factory=list)
    facoltativo: bool = False

    def a_testo(self) -> str:
        base = self.nome
        if self.argomenti:
            base += "(" + "; ".join(a.a_testo() for a in self.argomenti) + ")"
        return base + ("?" if self.facoltativo else "")


# ============================================================================ espressioni
@dataclass
class Letterale(NodoTessuto):
    valore: Any = None
    tipo: str = "nullo"


@dataclass
class Selezione(NodoTessuto):
    """Espressione condizionale: `se cond allora a altrimenti b`."""

    condizione: Optional[NodoTessuto] = None
    allora: Optional[NodoTessuto] = None
    altrimenti: Optional[NodoTessuto] = None


@dataclass
class TestoInterpolato(NodoTessuto):
    """Testo con parti letterali (`str`) ed espressioni (`Espressione`)."""

    parti: list[Any] = field(default_factory=list)


@dataclass
class Riferimento(NodoTessuto):
    nome: str = ""
    fuggito: bool = False


@dataclass
class Accesso(NodoTessuto):
    oggetto: Optional[NodoTessuto] = None
    nome: str = ""
    facoltativo: bool = False


@dataclass
class Indice(NodoTessuto):
    oggetto: Optional[NodoTessuto] = None
    indice: Optional[NodoTessuto] = None


@dataclass
class Binaria(NodoTessuto):
    operatore: str = ""
    sinistra: Optional[NodoTessuto] = None
    destra: Optional[NodoTessuto] = None


@dataclass
class Unaria(NodoTessuto):
    operatore: str = ""
    operando: Optional[NodoTessuto] = None


@dataclass
class Argomento(NodoTessuto):
    nome: Optional[str] = None
    valore: Optional[NodoTessuto] = None


@dataclass
class Chiamata(NodoTessuto):
    funzione: Optional[NodoTessuto] = None
    argomenti: list[Argomento] = field(default_factory=list)


@dataclass
class ListaEspressione(NodoTessuto):
    elementi: list[NodoTessuto] = field(default_factory=list)


@dataclass
class RecordEspressione(NodoTessuto):
    voci: list[tuple[str, NodoTessuto]] = field(default_factory=list)


@dataclass
class MappaEspressione(NodoTessuto):
    voci: list[tuple[NodoTessuto, NodoTessuto]] = field(default_factory=list)


@dataclass
class Lambda(NodoTessuto):
    """Funzione anonima `con x → espressione`, usata dalle funzioni di elenco."""

    parametri: list[str] = field(default_factory=list)
    corpo: Optional[NodoTessuto] = None


# ============================================================================ istruzioni
@dataclass
class Aggiorna(NodoTessuto):
    bersaglio: Optional[NodoTessuto] = None
    espressione: Optional[NodoTessuto] = None


@dataclass
class DichiarazioneLocale(NodoTessuto):
    nome: str = ""
    tipo: Optional[Tipo] = None
    valore: Optional[NodoTessuto] = None
    fisso: bool = False


@dataclass
class Se(NodoTessuto):
    condizione: Optional[NodoTessuto] = None
    corpo: list[NodoTessuto] = field(default_factory=list)
    altrimenti: list[NodoTessuto] = field(default_factory=list)


@dataclass
class PerOgni(NodoTessuto):
    nome: str = ""
    iterabile: Optional[NodoTessuto] = None
    corpo: list[NodoTessuto] = field(default_factory=list)


@dataclass
class Ripeti(NodoTessuto):
    volte: Optional[NodoTessuto] = None
    corpo: list[NodoTessuto] = field(default_factory=list)


@dataclass
class Mentre(NodoTessuto):
    condizione: Optional[NodoTessuto] = None
    corpo: list[NodoTessuto] = field(default_factory=list)


@dataclass
class RamoScegli(NodoTessuto):
    valori: list[NodoTessuto] = field(default_factory=list)
    corpo: list[NodoTessuto] = field(default_factory=list)


@dataclass
class Scegli(NodoTessuto):
    soggetto: Optional[NodoTessuto] = None
    rami: list[RamoScegli] = field(default_factory=list)
    altrimenti: list[NodoTessuto] = field(default_factory=list)


@dataclass
class Prova(NodoTessuto):
    corpo: list[NodoTessuto] = field(default_factory=list)
    nome_errore: str = "problema"
    riprendi: list[NodoTessuto] = field(default_factory=list)
    finalmente: list[NodoTessuto] = field(default_factory=list)


@dataclass
class Lancia(NodoTessuto):
    espressione: Optional[NodoTessuto] = None


@dataclass
class Emetti(NodoTessuto):
    nome: str = ""
    espressione: Optional[NodoTessuto] = None


@dataclass
class Naviga(NodoTessuto):
    espressione: Optional[NodoTessuto] = None


@dataclass
class Restituisci(NodoTessuto):
    espressione: Optional[NodoTessuto] = None


@dataclass
class Ferma(NodoTessuto):
    pass


@dataclass
class Continua(NodoTessuto):
    pass


@dataclass
class EspressioneIstruzione(NodoTessuto):
    espressione: Optional[NodoTessuto] = None
    esegui: bool = False


# ============================================================================ interfaccia
@dataclass
class Attributo(NodoTessuto):
    nome: str = ""
    valore: Optional[NodoTessuto] = None
    #: true quando il valore è un riferimento a un'azione (gestore di evento)
    gestore: bool = False


@dataclass
class Elemento(NodoTessuto):
    nome: str = ""
    attributi: list[Attributo] = field(default_factory=list)
    figli: list["NodoInterfaccia"] = field(default_factory=list)


@dataclass
class TestoUI(NodoTessuto):
    parti: list[Any] = field(default_factory=list)


@dataclass
class SeUI(NodoTessuto):
    condizione: Optional[NodoTessuto] = None
    corpo: list["NodoInterfaccia"] = field(default_factory=list)
    altrimenti: list["NodoInterfaccia"] = field(default_factory=list)


@dataclass
class PerUI(NodoTessuto):
    nome: str = ""
    iterabile: Optional[NodoTessuto] = None
    chiave: Optional[NodoTessuto] = None
    corpo: list["NodoInterfaccia"] = field(default_factory=list)
    vuoto: list["NodoInterfaccia"] = field(default_factory=list)


@dataclass
class CasoUI(NodoTessuto):
    valori: list[NodoTessuto] = field(default_factory=list)
    corpo: list["NodoInterfaccia"] = field(default_factory=list)


@dataclass
class ScegliUI(NodoTessuto):
    soggetto: Optional[NodoTessuto] = None
    casi: list[CasoUI] = field(default_factory=list)
    altrimenti: list["NodoInterfaccia"] = field(default_factory=list)


@dataclass
class Incavo(NodoTessuto):
    nome: str = "predefinito"
    figli: list["NodoInterfaccia"] = field(default_factory=list)


@dataclass
class Dinamico(NodoTessuto):
    componente: Optional[NodoTessuto] = None
    dati: Optional[NodoTessuto] = None


NodoInterfaccia = (Elemento, TestoUI, SeUI, PerUI, ScegliUI, Incavo, Dinamico)


# ============================================================================ stile
@dataclass
class DichiarazioneStile(NodoTessuto):
    proprieta: str = ""
    valori: list[Any] = field(default_factory=list)


@dataclass
class RegolaStile(NodoTessuto):
    selettore: str = ""
    dichiarazioni: list[DichiarazioneStile] = field(default_factory=list)
    stati: list["StatoStile"] = field(default_factory=list)
    #: richiesta media (larghezza) applicata alla regola, se presente
    media: Optional[str] = None


@dataclass
class StatoStile(NodoTessuto):
    nome: str = ""
    dichiarazioni: list[DichiarazioneStile] = field(default_factory=list)


@dataclass
class BloccoMedia(NodoTessuto):
    condizione: str = ""
    regole: list[RegolaStile] = field(default_factory=list)


@dataclass
class Fotogramma(NodoTessuto):
    nome: str = "da"
    dichiarazioni: list[DichiarazioneStile] = field(default_factory=list)


@dataclass
class Animazione(NodoTessuto):
    nome: str = ""
    fotogrammi: list[Fotogramma] = field(default_factory=list)


@dataclass
class VariabileStile(NodoTessuto):
    nome: str = ""
    valore: list[Any] = field(default_factory=list)


@dataclass
class FoglioStile(NodoTessuto):
    regole: list[RegolaStile] = field(default_factory=list)
    media: list[BloccoMedia] = field(default_factory=list)
    animazioni: list[Animazione] = field(default_factory=list)
    variabili: list[VariabileStile] = field(default_factory=list)


# ============================================================================ dichiarazioni
@dataclass
class Importazione(NodoTessuto):
    percorso: str = ""
    alias: Optional[str] = None
    nomi: list[str] = field(default_factory=list)
    #: importazione di un contratto `.trama`: percorso del file e alias del namespace
    contratto: bool = False


@dataclass
class Parametro(NodoTessuto):
    nome: str = ""
    tipo: Optional[Tipo] = None
    predefinito: Optional[NodoTessuto] = None


@dataclass
class DichiarazioneFilo(NodoTessuto):
    nome: str = ""
    tipo: Optional[Tipo] = None
    valore: Optional[NodoTessuto] = None
    fisso: bool = False


@dataclass
class DichiarazioneNodo(NodoTessuto):
    nome: str = ""
    tipo: Optional[Tipo] = None
    espressione: Optional[NodoTessuto] = None


@dataclass
class DichiarazioneEvento(NodoTessuto):
    nome: str = ""
    tipo: Optional[Tipo] = None


@dataclass
class Azione(NodoTessuto):
    nome: str = ""
    corpo: list[NodoTessuto] = field(default_factory=list)
    parametri: list[Parametro] = field(default_factory=list)


@dataclass
class Componente(NodoTessuto):
    nome: str = ""
    proprieta: list[Parametro] = field(default_factory=list)
    stato: list[DichiarazioneFilo] = field(default_factory=list)
    derivati: list[DichiarazioneNodo] = field(default_factory=list)
    azioni: list[Azione] = field(default_factory=list)
    eventi: list[DichiarazioneEvento] = field(default_factory=list)
    nascita: list[NodoTessuto] = field(default_factory=list)
    morte: list[NodoTessuto] = field(default_factory=list)
    stile: Optional[FoglioStile] = None
    tessuto: list[NodoInterfaccia] = field(default_factory=list)
    #: true per `pagina`
    è_pagina: bool = False


@dataclass
class Tema(NodoTessuto):
    nome: str = ""
    token: list[tuple[str, list[Any], Posizione]] = field(default_factory=list)


@dataclass
class Serbatoio(NodoTessuto):
    nome: str = ""
    stato: list[DichiarazioneFilo] = field(default_factory=list)
    derivati: list[DichiarazioneNodo] = field(default_factory=list)
    azioni: list[Azione] = field(default_factory=list)


@dataclass
class Percorso(NodoTessuto):
    percorso: Optional[NodoTessuto] = None
    pagina: str = ""
    guardia: Optional[NodoTessuto] = None


@dataclass
class Applicazione(NodoTessuto):
    nome: str = ""
    tema_predefinito: str = "chiaro"
    percorsi: list[Percorso] = field(default_factory=list)
    altrimenti: Optional[str] = None
    #: endpoint di avvio del ponte (per esempio `/api/sessione`)
    avvio: Optional[str] = None
    titolo: str = "Trama Tessuto"


@dataclass
class Modulo(NodoTessuto):
    percorso: str = ""
    importazioni: list[Importazione] = field(default_factory=list)
    temi: list[Tema] = field(default_factory=list)
    serbatoi: list[Serbatoio] = field(default_factory=list)
    componenti: list[Componente] = field(default_factory=list)
    pagine: list[Componente] = field(default_factory=list)
    applicazioni: list[Applicazione] = field(default_factory=list)
    #: mappa riga -> testo, per le diagnosi con la riga di sorgente
    righe: dict[int, str] = field(default_factory=dict)
    #: nomi importati dai moduli Tessuto
    percorsi_importati: dict[str, str] = field(default_factory=dict)

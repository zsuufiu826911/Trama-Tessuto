"""Nodi dell'albero sintattico astratto (AST) di Trama.

Le classi sono raggruppate per famiglie: tipi, espressioni, istruzioni, dichiarazioni.
Ogni nodo porta la posizione nel sorgente per le diagnosi. L'albero è puramente descrittivo:
non contiene valori né stato di esecuzione.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import Any, ClassVar, Optional

from ..diagnostica.errori import Posizione


# ============================================================================ base
@dataclass
class NodoAST:
    """Radice comune di tutti i nodi dell'albero."""

    posizione: Posizione = field(default_factory=lambda: Posizione(0, 0))

    #: impedisce a pytest di raccogliere i nodi dell'albero come classi di prova
    __test__: ClassVar[bool] = False

    def accetta(self, visitatore: "VisitatoreBase") -> Any:
        return visitatore.visita(self)

    def figli(self) -> list["NodoAST"]:
        """Restituisce i nodi figli immediati (usato dai visitatori generici)."""
        risultato: list[NodoAST] = []
        for valore in vars(self).values():
            if isinstance(valore, NodoAST):
                risultato.append(valore)
            elif isinstance(valore, (list, tuple)):
                for elemento in valore:
                    if isinstance(elemento, NodoAST):
                        risultato.append(elemento)
                    elif isinstance(elemento, (list, tuple)):
                        risultato.extend(e for e in elemento if isinstance(e, NodoAST))
        return risultato


class VisitatoreBase:
    """Visitatore con invio per nome di classe."""

    def visita(self, nodo: NodoAST) -> Any:
        metodo = getattr(self, "visita_" + type(nodo).__name__, None)
        if metodo is None:
            return self.visita_generico(nodo)
        return metodo(nodo)

    def visita_generico(self, nodo: NodoAST) -> Any:
        risultati = []
        for figlio in nodo.figli():
            risultati.append(self.visita(figlio))
        return risultati

    def visita_elenco(self, nodi: list[NodoAST]) -> list[Any]:
        return [self.visita(n) for n in nodi]


# ============================================================================ tipi
@dataclass
class TipoNome(NodoAST):
    """Tipo nominale, eventualmente parametrizzato: `lista(intero)`."""

    nome: str = ""
    argomenti: list["TipoNome"] = field(default_factory=list)
    facoltativo: bool = False


# ============================================================================ espressioni
@dataclass
class Letterale(NodoAST):
    valore: Any = None
    tipo: str = "nullo"


@dataclass
class TestoLetterale(NodoAST):
    """Testo con eventuali interpolazioni: elenco di str oppure Espressione."""

    parti: list[Any] = field(default_factory=list)


@dataclass
class Riferimento(NodoAST):
    nome: str = ""


@dataclass
class Binaria(NodoAST):
    operatore: str = ""
    sinistra: Optional[NodoAST] = None
    destra: Optional[NodoAST] = None


@dataclass
class Unaria(NodoAST):
    operatore: str = ""
    operando: Optional[NodoAST] = None


@dataclass
class Argomento(NodoAST):
    nome: Optional[str] = None
    valore: Optional[NodoAST] = None

    def è_posizionale(self) -> bool:
        return self.nome is None


@dataclass
class Chiamata(NodoAST):
    funzione: Optional[NodoAST] = None
    argomenti: list[Argomento] = field(default_factory=list)


@dataclass
class Accesso(NodoAST):
    oggetto: Optional[NodoAST] = None
    nome: str = ""
    #: accesso facoltativo (`?.`): restituisce nullo se l'oggetto è nullo o la chiave manca
    facoltativo: bool = False


@dataclass
class AccessoIndice(NodoAST):
    oggetto: Optional[NodoAST] = None
    indice: Optional[NodoAST] = None


@dataclass
class ListaEspressione(NodoAST):
    elementi: list[NodoAST] = field(default_factory=list)
    tipo_annotato: Optional[str] = None


@dataclass
class InsiemeEspressione(NodoAST):
    elementi: list[NodoAST] = field(default_factory=list)


@dataclass
class TuplaEspressione(NodoAST):
    elementi: list[NodoAST] = field(default_factory=list)


@dataclass
class VoceMappa(NodoAST):
    chiave: Optional[NodoAST] = None
    valore: Optional[NodoAST] = None


@dataclass
class MappaEspressione(NodoAST):
    voci: list[VoceMappa] = field(default_factory=list)


@dataclass
class IntervalloEspressione(NodoAST):
    inizio: Optional[NodoAST] = None
    fine: Optional[NodoAST] = None
    inclusivo: bool = False


@dataclass
class BloccoValori(NodoAST):
    """Più espressioni in un ramo di scelta scritto come blocco rientrato."""

    valori: list[NodoAST] = field(default_factory=list)


@dataclass
class RamoCondizionale(NodoAST):
    condizione: Optional[NodoAST] = None
    valore: Optional[NodoAST] = None


@dataclass
class Condizionale(NodoAST):
    rami: list[RamoCondizionale] = field(default_factory=list)
    altrimenti: Optional[NodoAST] = None


@dataclass
class RamoScelta(NodoAST):
    valori: list[NodoAST] = field(default_factory=list)
    corpo: Optional[NodoAST] = None


@dataclass
class SceltaEspressione(NodoAST):
    soggetto: Optional[NodoAST] = None
    rami: list[RamoScelta] = field(default_factory=list)
    altrimenti: Optional[NodoAST] = None


@dataclass
class CorpoCollezione(NodoAST):
    """Corpo di `ogni … in …`: filtro e/o produzione."""

    filtro: Optional[NodoAST] = None
    produzione: Optional[NodoAST] = None


@dataclass
class Collezione(NodoAST):
    nome: str = ""
    iterabile: Optional[NodoAST] = None
    corpo: Optional[CorpoCollezione] = None


@dataclass
class Trasformazione(NodoAST):
    """`valore → motivo(args)`."""

    valore: Optional[NodoAST] = None
    motivo: str = ""
    argomenti: list[Argomento] = field(default_factory=list)


# ============================================================================ istruzioni
@dataclass
class EseguiEspressione(NodoAST):
    """Uso di «esegui» come prefisso di espressione."""

    espressione: Optional[NodoAST] = None


@dataclass
class Mostra(NodoAST):
    espressione: Optional[NodoAST] = None


@dataclass
class Aggiorna(NodoAST):
    bersaglio: Optional[NodoAST] = None
    espressione: Optional[NodoAST] = None


@dataclass
class Legame(NodoAST):
    """Voce `annoda` dentro un blocco `applica`."""

    nome: str = ""
    risultato: Optional[str] = None


@dataclass
class Applica(NodoAST):
    motivo: str = ""
    argomenti: list[Argomento] = field(default_factory=list)
    legami: list[Legame] = field(default_factory=list)


@dataclass
class Esegui(NodoAST):
    espressione: Optional[NodoAST] = None
    una_volta: bool = False
    entro: Optional[NodoAST] = None


@dataclass
class BloccoSe(NodoAST):
    condizione: Optional[NodoAST] = None
    corpo: list[NodoAST] = field(default_factory=list)


@dataclass
class Se(NodoAST):
    rami: list[BloccoSe] = field(default_factory=list)
    altrimenti: list[NodoAST] = field(default_factory=list)


@dataclass
class RamoIstruzioneScegli(NodoAST):
    valori: list[NodoAST] = field(default_factory=list)
    corpo: list[NodoAST] = field(default_factory=list)


@dataclass
class Scegli(NodoAST):
    soggetto: Optional[NodoAST] = None
    rami: list[RamoIstruzioneScegli] = field(default_factory=list)
    altrimenti: list[NodoAST] = field(default_factory=list)


@dataclass
class PerOgni(NodoAST):
    nome: str = ""
    iterabile: Optional[NodoAST] = None
    corpo: list[NodoAST] = field(default_factory=list)


@dataclass
class Ripeti(NodoAST):
    volte: Optional[NodoAST] = None
    corpo: list[NodoAST] = field(default_factory=list)


@dataclass
class Mentre(NodoAST):
    condizione: Optional[NodoAST] = None
    corpo: list[NodoAST] = field(default_factory=list)


@dataclass
class Prova(NodoAST):
    corpo: list[NodoAST] = field(default_factory=list)
    nome_errore: str = ""
    corpo_riprendi: list[NodoAST] = field(default_factory=list)
    corpo_finalmente: list[NodoAST] = field(default_factory=list)


@dataclass
class Lancia(NodoAST):
    espressione: Optional[NodoAST] = None


@dataclass
class Attendi(NodoAST):
    genere: str = "tempo"  # tempo | attività | evento
    espressione: Optional[NodoAST] = None
    entro: Optional[NodoAST] = None


@dataclass
class Sospendi(NodoAST):
    espressione: Optional[NodoAST] = None


@dataclass
class UsaRisorsa(NodoAST):
    nome: str = ""
    espressione: Optional[NodoAST] = None
    corpo: list[NodoAST] = field(default_factory=list)


@dataclass
class ChiudiRisorsa(NodoAST):
    nome: str = ""


@dataclass
class EspressioneIstruzione(NodoAST):
    espressione: Optional[NodoAST] = None


@dataclass
class Ricevi(NodoAST):
    nome: str = ""


@dataclass
class Rispondi(NodoAST):
    espressione: Optional[NodoAST] = None
    tipo_contenuto: Optional[str] = None


@dataclass
class Ferma(NodoAST):
    pass


@dataclass
class Continua(NodoAST):
    pass


# ============================================================================ dichiarazioni
@dataclass
class DichiarazioneFilo(NodoAST):
    nome: str = ""
    tipo: Optional[TipoNome] = None
    valore: Optional[NodoAST] = None
    fisso: bool = False


@dataclass
class Parametro(NodoAST):
    nome: str = ""
    tipo: Optional[TipoNome] = None
    predefinito: Optional[NodoAST] = None


@dataclass
class DichiarazioneNodo(NodoAST):
    nome: str = ""
    tipo_ritorno: Optional[TipoNome] = None
    espressione: Optional[NodoAST] = None


@dataclass
class DichiarazioneMotivo(NodoAST):
    nome: str = ""
    parametri: list[Parametro] = field(default_factory=list)
    tipo_ritorno: Optional[TipoNome] = None
    corpo: list[NodoAST] = field(default_factory=list)
    è_azione: bool = False


@dataclass
class CampoStruttura(NodoAST):
    nome: str = ""
    tipo: Optional[TipoNome] = None
    predefinito: Optional[NodoAST] = None


@dataclass
class DichiarazioneStruttura(NodoAST):
    nome: str = ""
    campi: list[CampoStruttura] = field(default_factory=list)


@dataclass
class Restituisci(NodoAST):
    espressione: Optional[NodoAST] = None


@dataclass
class DichiarazioneTela(NodoAST):
    nome: str = ""
    corpo: list[NodoAST] = field(default_factory=list)


@dataclass
class Importazione(NodoAST):
    percorso: str = ""
    alias: Optional[str] = None
    membri: list[str] = field(default_factory=list)


@dataclass
class Esportazione(NodoAST):
    nomi: list[str] = field(default_factory=list)
    tutto: bool = False


@dataclass
class PercorsoServizio(NodoAST):
    percorso: Optional[NodoAST] = None
    metodo: str = "qualsiasi"
    corpo: list[NodoAST] = field(default_factory=list)


@dataclass
class DichiarazioneServizio(NodoAST):
    nome: str = ""
    porta: Optional[int] = None
    cartelle: list[tuple[str, str]] = field(default_factory=list)
    percorsi: list[PercorsoServizio] = field(default_factory=list)


@dataclass
class DichiarazioneRisorsa(NodoAST):
    nome: str = ""
    espressione: Optional[NodoAST] = None


@dataclass
class DichiarazioneContratto(NodoAST):
    """Contratto di interfaccia frontend/backend (Trama Bridge).

    Vive in un modulo `.trama`, descrive un endpoint consumabile da Tessuto e condivide i
    tipi con le `struttura` del programma. L'interprete lo ignora: è metadato di compilazione
    per il ponte, non un effetto a runtime.
    """

    nome: str = ""
    percorso: str = ""
    metodo: str = "GET"
    richiesta: list["Parametro"] = field(default_factory=list)
    risposta: Optional["TipoNome"] = None
    errori: list[int] = field(default_factory=list)
    descrizione: str = ""


#: Tipi di dichiarazione ammessi al primo livello di un modulo.
DICHIARAZIONI = (
    DichiarazioneFilo,
    DichiarazioneNodo,
    DichiarazioneMotivo,
    DichiarazioneStruttura,
    DichiarazioneTela,
    DichiarazioneServizio,
    DichiarazioneRisorsa,
    DichiarazioneContratto,
    Importazione,
    Esportazione,
)

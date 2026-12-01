"""Albero sintattico: contenitore del programma e utilità di ispezione.

`Programma` è il risultato dell'analisi sintattica di un file. Contiene le dichiarazioni, le
istruzioni di primo livello, la mappa del sorgente e il percorso del file.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import Iterator

from .nodi import (
    DICHIARAZIONI,
    DichiarazioneContratto,
    DichiarazioneFilo,
    DichiarazioneMotivo,
    DichiarazioneNodo,
    DichiarazioneServizio,
    DichiarazioneStruttura,
    Importazione,
    NodoAST,
)
from .posizioni import MappaSorgente


@dataclass
class Programma:
    """Unità di compilazione analizzata."""

    nome_file: str
    sorgente: MappaSorgente
    dichiarazioni: list[NodoAST] = field(default_factory=list)
    istruzioni: list[NodoAST] = field(default_factory=list)
    tele: list[NodoAST] = field(default_factory=list)

    # --- viste filtrate ---------------------------------------------------
    @property
    def fili(self) -> list[DichiarazioneFilo]:
        return [d for d in self.dichiarazioni if isinstance(d, DichiarazioneFilo)]

    @property
    def nodi(self) -> list[DichiarazioneNodo]:
        return [d for d in self.dichiarazioni if isinstance(d, DichiarazioneNodo)]

    @property
    def motivi(self) -> list[DichiarazioneMotivo]:
        return [
            d for d in self.dichiarazioni if isinstance(d, DichiarazioneMotivo) and not d.è_azione
        ]

    @property
    def azioni(self) -> list[DichiarazioneMotivo]:
        return [
            d for d in self.dichiarazioni if isinstance(d, DichiarazioneMotivo) and d.è_azione
        ]

    @property
    def strutture(self) -> list[DichiarazioneStruttura]:
        return [d for d in self.dichiarazioni if isinstance(d, DichiarazioneStruttura)]

    @property
    def importazioni(self) -> list[Importazione]:
        return [d for d in self.dichiarazioni if isinstance(d, Importazione)]

    @property
    def servizi(self) -> list[DichiarazioneServizio]:
        return [d for d in self.dichiarazioni if isinstance(d, DichiarazioneServizio)]

    @property
    def contratti(self) -> list[DichiarazioneContratto]:
        return [d for d in self.dichiarazioni if isinstance(d, DichiarazioneContratto)]

    # --- utilità ----------------------------------------------------------
    def tutte_le_istruzioni(self) -> Iterator[NodoAST]:
        """Itera su tutte le istruzioni, incluse quelle annidate."""
        pila = list(self.istruzioni)
        while pila:
            corrente = pila.pop()
            yield corrente
            pila.extend(reversed(corrente.figli()))

    def nodi_totali(self) -> int:
        """Conteggio dei nodi dell'albero (per `analizza`)."""
        totale = 0
        pila: list[NodoAST] = list(self.dichiarazioni) + list(self.istruzioni)
        while pila:
            corrente = pila.pop()
            totale += 1
            pila.extend(corrente.figli())
        return totale

    def dichiarazione_di(self, nome: str) -> NodoAST | None:
        for dichiarazione in self.dichiarazioni:
            if getattr(dichiarazione, "nome", None) == nome:
                return dichiarazione
        return None

    def è_dichiarazione(self, nodo: NodoAST) -> bool:
        return isinstance(nodo, DICHIARAZIONI)

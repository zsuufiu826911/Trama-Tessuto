"""Simboli del lessico: token, parti di testo e classificazione.

Un `Token` è l'unità prodotta dall'analizzatore lessicale. I testi interpolati contengono
token annidati, così il parser può analizzare le espressioni incorporate con le stesse
regole del resto del linguaggio.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import Any

from ..diagnostica.errori import Posizione

# Generi di token
IDENTIFICATORE = "identificatore"
PAROLA = "parola"
INTERO = "intero"
DECIMALE = "decimale"
REALE = "reale"
TESTO = "testo"
OPERATORE = "operatore"
FINE_RIGA = "fine_riga"
INDENTAZIONE = "indentazione"
DEDENTAZIONE = "dedentazione"
FINE_FILE = "fine_file"


@dataclass(frozen=True)
class ParteTesto:
    """Parte di un testo: letterale oppure espressione interpolata."""

    genere: str  # "letterale" | "interpolazione"
    valore: Any
    posizione: Posizione


@dataclass(frozen=True)
class Token:
    """Token del linguaggio Trama."""

    genere: str
    valore: Any
    posizione: Posizione
    livello: int = 0
    _testo: str = field(default="", repr=False)

    @property
    def è_parola(self) -> bool:
        return self.genere == PAROLA

    @property
    def è_operatore(self) -> bool:
        return self.genere == OPERATORE

    @property
    def è_identificatore(self) -> bool:
        return self.genere == IDENTIFICATORE

    @property
    def è_fine(self) -> bool:
        return self.genere in (FINE_RIGA, FINE_FILE)

    def parola(self, testo: str) -> bool:
        return self.genere == PAROLA and self.valore == testo

    def operatore(self, testo: str) -> bool:
        return self.genere == OPERATORE and self.valore == testo

    def nome(self) -> str:
        """Testo del token come appare nel sorgente (per le diagnosi)."""
        if self._testo:
            return self._testo
        if self.genere == TESTO:
            return "testo"
        return str(self.valore)

    def __str__(self) -> str:  # pragma: no cover - diagnostica
        return f"{self.genere}({self.nome()!r}) a {self.posizione}"


def token_identificatore(nome: str, posizione: Posizione, livello: int = 0) -> Token:
    return Token(IDENTIFICATORE, nome, posizione, livello, nome)


def token_parola(parola: str, posizione: Posizione, livello: int = 0) -> Token:
    return Token(PAROLA, parola, posizione, livello, parola)


def token_operatore(simbolo: str, posizione: Posizione, livello: int = 0) -> Token:
    return Token(OPERATORE, simbolo, posizione, livello, simbolo)

"""Diagnostica di Trama: codici, errori e posizioni."""

from .codici import CODICI, CATEGORIE, categoria, descrizione
from .errori import (
    POSIZIONE_IGNOTA,
    Diagnosi,
    ErroreInterno,
    ErroreTrama,
    Posizione,
    RaccoltaDiagnosi,
    errore,
)

__all__ = [
    "CODICI",
    "CATEGORIE",
    "categoria",
    "descrizione",
    "Posizione",
    "POSIZIONE_IGNOTA",
    "ErroreTrama",
    "ErroreInterno",
    "Diagnosi",
    "RaccoltaDiagnosi",
    "errore",
]

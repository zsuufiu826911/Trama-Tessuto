"""Gestione delle posizioni e del testo sorgente per le diagnosi.

`MappaSorgente` conserva le righe di un file per poter mostrare la riga interessata da un
errore e il carattere evidenziato. È condivisa da parser, analisi semantica e runtime.
"""

from __future__ import annotations

from dataclasses import dataclass, field

from ..diagnostica.errori import ErroreTrama, Posizione


@dataclass
class MappaSorgente:
    """Testo sorgente indicizzato per riga."""

    nome_file: str
    testo: str
    righe: list[str] = field(init=False)

    def __post_init__(self) -> None:
        self.testo = self.testo.replace("\r\n", "\n").replace("\r", "\n")
        self.righe = self.testo.split("\n")

    def riga(self, numero: int) -> str:
        if 1 <= numero <= len(self.righe):
            return self.righe[numero - 1]
        return ""

    def arricchisci(self, errore: ErroreTrama) -> ErroreTrama:
        """Aggiunge all'errore la riga sorgente, se mancante."""
        if not errore.riga_sorgente and errore.posizione.riga:
            errore.riga_sorgente = self.riga(errore.posizione.riga)
        if not errore.posizione.file:
            errore.posizione = Posizione(
                errore.posizione.riga, errore.posizione.colonna, self.nome_file
            )
        return errore

    def estratto(self, posizione: Posizione, lunghezza: int = 60) -> str:
        """Estratto della riga attorno alla colonna, per i suggerimenti."""
        riga = self.riga(posizione.riga)
        if not riga:
            return ""
        inizio = max(0, posizione.colonna - 20)
        fine = min(len(riga), posizione.colonna + lunghezza)
        return riga[inizio:fine].strip()

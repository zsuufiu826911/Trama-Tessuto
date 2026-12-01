"""Diagnostica del linguaggio Trama: posizioni, errori e resoconti.

Il modulo definisce le strutture usate da tutte le fasi (lessico, sintassi, semantica, rete,
esecuzione) per segnalare un problema all'utente in italiano, con posizione precisa e
suggerimento operativo.
"""

from __future__ import annotations

import os
from dataclasses import dataclass, field
from typing import Iterable

from . import codici


@dataclass(frozen=True, slots=True)
class Posizione:
    """Posizione di un elemento nel sorgente (riga e colonna a base 1)."""

    riga: int
    colonna: int
    file: str = ""

    def __str__(self) -> str:
        if self.file:
            return f"{self.file}:{self.riga}:{self.colonna}"
        return f"{self.riga}:{self.colonna}"

    def con_file(self, file: str) -> "Posizione":
        if self.file:
            return self
        return Posizione(self.riga, self.colonna, file)


POSIZIONE_IGNOTA = Posizione(0, 0, "")


@dataclass
class ErroreTrama(Exception):
    """Errore del linguaggio Trama.

    È l'unica eccezione che l'interprete mostra all'utente come errore del programma. Gli
    errori interni (bug dell'interprete) sono incapsulati in `ErroreInterno`.
    """

    codice: str
    messaggio: str
    posizione: Posizione = POSIZIONE_IGNOTA
    suggerimento: str = ""
    riga_sorgente: str = ""
    contesto: list[str] = field(default_factory=list)
    causa: BaseException | None = None

    def __post_init__(self) -> None:
        Exception.__init__(self, self.messaggio)

    # --- proprietà utili ---
    @property
    def categoria(self) -> str:
        return codici.categoria(self.codice)

    @property
    def descrizione_breve(self) -> str:
        return codici.descrizione(self.codice)

    def con_posizione(self, posizione: Posizione) -> "ErroreTrama":
        """Restituisce lo stesso errore con la posizione indicata, se ancora ignota."""
        if self.posizione is POSIZIONE_IGNOTA or self.posizione.riga == 0:
            self.posizione = posizione
        return self

    def con_file(self, file: str) -> "ErroreTrama":
        self.posizione = self.posizione.con_file(file)
        return self

    def aggiungi_contesto(self, riga: str) -> "ErroreTrama":
        self.contesto.append(riga)
        return self

    # --- resa ---
    def formatta(self, con_contesto: bool = True) -> str:
        """Restituisce il messaggio completo nel formato della specifica."""
        righe: list[str] = [f"Errore {self.codice}", ""]
        if self.posizione and self.posizione.riga:
            if self.posizione.file:
                righe.append(f"File: {self.posizione.file}")
            righe.append(f"Riga: {self.posizione.riga}")
            righe.append(f"Colonna: {self.posizione.colonna}")
            righe.append("")
        righe.append(self.messaggio)
        if self.riga_sorgente:
            righe.append("")
            righe.append(f"    {self.riga_sorgente.rstrip()}")
            if self.posizione and self.posizione.colonna > 0:
                larghezza = len(self.riga_sorgente.rstrip())
                if self.posizione.colonna <= larghezza + 1:
                    righe.append("    " + " " * (self.posizione.colonna - 1) + "^")
        if self.suggerimento:
            righe.append("")
            righe.append("Suggerimento:")
            for riga in self.suggerimento.splitlines():
                righe.append(f"  {riga}")
        if con_contesto and self.contesto:
            righe.append("")
            righe.append("Contesto:")
            for riga in self.contesto:
                righe.append(f"  {riga}")
        return "\n".join(righe)

    def __str__(self) -> str:  # pragma: no cover - usato nelle stampe rapide
        return self.formatta()


class ErroreInterno(Exception):
    """Errore interno dell'interprete (bug). Mostrato per intero solo in modalità sviluppo."""

    def __init__(self, messaggio: str, causa: BaseException | None = None):
        super().__init__(messaggio)
        self.messaggio = messaggio
        self.causa = causa

    def formatta(self) -> str:
        return (
            "Errore TR-0001\n\n"
            "Si è verificato un errore interno dell'interprete Trama.\n"
            "Questa non è una diagnosi sul programma: è un difetto dell'implementazione.\n\n"
            f"Dettaglio: {self.messaggio}\n"
            "Riportare il programma e il messaggio allo sviluppo del progetto."
        )


def errore(
    codice: str,
    messaggio: str,
    posizione: Posizione = POSIZIONE_IGNOTA,
    suggerimento: str = "",
    riga_sorgente: str = "",
) -> ErroreTrama:
    """Costruttore breve di un errore Trama."""
    return ErroreTrama(
        codice=codice,
        messaggio=messaggio,
        posizione=posizione,
        suggerimento=suggerimento,
        riga_sorgente=riga_sorgente,
    )


@dataclass
class Diagnosi:
    """Una singola voce di diagnosi (errore o avviso) con origine."""

    livello: str  # "errore" | "avviso" | "nota"
    errore: ErroreTrama


class RaccoltaDiagnosi:
    """Accumula diagnosi non bloccanti durante l'analisi.

    La fase di verifica raccoglie più errori e li presenta tutti insieme; la fase di
    esecuzione si ferma al primo.
    """

    def __init__(self) -> None:
        self.voci: list[Diagnosi] = []

    def errore(self, errore_trama: ErroreTrama) -> None:
        self.voci.append(Diagnosi("errore", errore_trama))

    def avviso(self, errore_trama: ErroreTrama) -> None:
        self.voci.append(Diagnosi("avviso", errore_trama))

    def nota(self, errore_trama: ErroreTrama) -> None:
        self.voci.append(Diagnosi("nota", errore_trama))

    @property
    def errori(self) -> list[ErroreTrama]:
        return [v.errore for v in self.voci if v.livello == "errore"]

    @property
    def avvisi(self) -> list[ErroreTrama]:
        return [v.errore for v in self.voci if v.livello == "avviso"]

    def ha_errori(self) -> bool:
        return any(v.livello == "errore" for v in self.voci)

    def estendi(self, altre: Iterable[Diagnosi]) -> None:
        self.voci.extend(altre)

    def formatta(self) -> str:
        blocchi = []
        for voce in self.voci:
            etichetta = {"errore": "", "avviso": "Avviso ", "nota": "Nota "}[voce.livello]
            testo = voce.errore.formatta()
            if etichetta:
                testo = testo.replace("Errore ", etichetta, 1)
            blocchi.append(testo)
        return "\n\n".join(blocchi)

    def riepilogo(self) -> str:
        n_err = len(self.errori)
        n_avv = len(self.avvisi)
        if n_err == 0 and n_avv == 0:
            return "Nessun problema rilevato."
        parti = []
        if n_err:
            parti.append(f"{n_err} errore/i")
        if n_avv:
            parti.append(f"{n_avv} avviso/i")
        return ", ".join(parti) + "."


def posizione_da_file(file: str, riga: int, colonna: int) -> Posizione:
    return Posizione(riga, colonna, os.path.basename(file))

"""Lettore di token: navigazione del flusso con diagnosi contestuali.

`Lettore` incapsula la lista di token e offre operazioni di ispezione e consumo con errori
in italiano. È usato dal parser delle dichiarazioni e da quello delle espressioni.
"""

from __future__ import annotations

from ..diagnostica.errori import ErroreTrama, Posizione, errore
from ..lessico.simboli import (
    DECIMALE,
    DEDENTAZIONE,
    FINE_FILE,
    FINE_RIGA,
    IDENTIFICATORE,
    INDENTAZIONE,
    INTERO,
    OPERATORE,
    PAROLA,
    REALE,
    TESTO,
    Token,
)
from ..rappresentazione.posizioni import MappaSorgente


class Lettore:
    """Cursore sul flusso di token, con aiuti per il parser."""

    def __init__(self, token: list[Token], mappa: MappaSorgente) -> None:
        self.token = token
        self.mappa = mappa
        self.indice = 0

    # ------------------------------------------------------------------ ispezione
    def corrente(self) -> Token:
        return self.token[self.indice]

    def salta_dedentazioni_verso(self, *parole: str) -> int:
        """Consuma le dedentazioni solo se portano a una delle parole indicate."""
        indice = self.indice
        while self.token[indice].genere == DEDENTAZIONE:
            indice += 1
        successivo = self.token[indice]
        if successivo.genere == "parola" and successivo.valore in parole:
            while self.corrente().genere == DEDENTAZIONE:
                self.avanza()
            return 1
        return 0

    def ritorna(self, posizione) -> None:
        """Riporta il cursore al token che coincide con la posizione data."""
        for indice, token in enumerate(self.token):
            if token.posizione == posizione:
                self.indice = indice
                return

    def ritorna_indice(self, indice: int) -> None:
        self.indice = max(0, min(indice, len(self.token) - 1))

    def salta_dedentazioni(self) -> int:
        """Consuma le DEDENTAZIONE immediate (usato quando un blocco è già chiuso)."""
        n = 0
        while self.corrente().genere == DEDENTAZIONE:
            self.avanza()
            n += 1
        return n

    def scosta(self, n: int = 1) -> Token:
        indice = min(self.indice + n, len(self.token) - 1)
        return self.token[indice]

    def è_fine(self) -> bool:
        return self.corrente().genere == FINE_FILE

    def è_fine_riga(self) -> bool:
        return self.corrente().genere in (FINE_RIGA, FINE_FILE)

    def è_parola(self, *parole: str) -> bool:
        t = self.corrente()
        return t.genere == PAROLA and t.valore in parole

    def è_operatore(self, *simboli: str) -> bool:
        t = self.corrente()
        return t.genere == OPERATORE and t.valore in simboli

    def è_identificatore(self) -> bool:
        return self.corrente().genere == IDENTIFICATORE

    def è_indentazione(self) -> bool:
        return self.corrente().genere == INDENTAZIONE

    def è_dedentazione(self) -> bool:
        return self.corrente().genere == DEDENTAZIONE

    def posizione(self) -> Posizione:
        return self.corrente().posizione

    # ------------------------------------------------------------------ consumo
    def avanza(self) -> Token:
        t = self.corrente()
        if self.indice < len(self.token) - 1:
            self.indice += 1
        return t

    def salta_fine_riga(self) -> bool:
        """Consuma una FINE_RIGA se presente."""
        if self.corrente().genere == FINE_RIGA:
            self.avanza()
            return True
        return False

    def salta_fini_riga(self) -> int:
        n = 0
        while self.corrente().genere == FINE_RIGA:
            self.avanza()
            n += 1
        return n

    def consuma_parola(self, parola: str, messaggio: str | None = None) -> Token:
        if self.è_parola(parola):
            return self.avanza()
        raise self.errore_atteso(messaggio or f"la parola «{parola}»")

    def consuma_operatore(self, simbolo: str, messaggio: str | None = None) -> Token:
        if self.è_operatore(simbolo):
            return self.avanza()
        raise self.errore_atteso(messaggio or f"il simbolo «{simbolo}»")

    def consuma_identificatore(self, messaggio: str | None = None) -> str:
        if self.è_identificatore():
            return self.avanza().valore
        raise self.errore_atteso(messaggio or "un nome")

    def consuma_fine_riga(self) -> Token:
        if self.corrente().genere == FINE_RIGA:
            return self.avanza()
        if self.corrente().genere == FINE_FILE:
            return self.corrente()
        if self.corrente().genere == DEDENTAZIONE:
            # una riga può finire subito prima di una dedentazione implicita
            return self.corrente()
        raise self.errore_atteso("la fine della riga")

    # ------------------------------------------------------------------ blocchi
    def apri_blocco(self) -> None:
        """Consuma una FINE_RIGA seguita da INDENTAZIONE (o solo l'INDENTAZIONE)."""
        if self.corrente().genere == INDENTAZIONE:
            self.avanza()
            return
        if self.corrente().genere != FINE_RIGA:
            raise self.errore_atteso("la fine della riga prima del blocco rientrato")
        self.avanza()
        if self.corrente().genere != INDENTAZIONE:
            raise errore(
                "TR-0205",
                "Atteso un blocco rientrato.",
                self.corrente().posizione,
                "Le righe del blocco devono essere rientrate rispetto alla riga che lo apre.",
                self.mappa.riga(self.corrente().posizione.riga),
            )
        self.avanza()

    def chiudi_blocco(self) -> bool:
        """Consuma una DEDENTAZIONE se presente. Restituisce True se consumata."""
        if self.corrente().genere == DEDENTAZIONE:
            self.avanza()
            return True
        return False

    # ------------------------------------------------------------------ errori
    def errore_atteso(self, atteso: str) -> ErroreTrama:
        t = self.corrente()
        if t.genere == FINE_FILE:
            return errore(
                "TR-0202",
                f"Fine del file inattesa: atteso {atteso}.",
                t.posizione,
                "Controllare che tutte le strutture aperte siano state chiuse.",
                "",
            )
        if t.genere == FINE_RIGA:
            return errore(
                "TR-0201",
                f"Fine della riga inattesa: atteso {atteso}.",
                t.posizione,
                "L'istruzione sembra incompleta: controllare la riga precedente.",
                self.mappa.riga(max(1, t.posizione.riga - 1)),
            )
        if t.genere == INDENTAZIONE:
            return errore(
                "TR-0201",
                f"Rientro inatteso: atteso {atteso}.",
                t.posizione,
                "Controllare l'indentazione: il blocco non è stato richiesto qui.",
                self.mappa.riga(t.posizione.riga),
            )
        if t.genere == DEDENTAZIONE:
            return errore(
                "TR-0202",
                f"Fine del blocco inattesa: atteso {atteso}.",
                t.posizione,
                "Il blocco è terminato troppo presto. Verificare l'indentazione e i «chiudi».",
                self.mappa.riga(t.posizione.riga),
            )
        return errore(
            "TR-0201",
            f"Trovato «{t.nome()}» dove era atteso {atteso}.",
            t.posizione,
            "Controllare la sintassi della riga secondo la specifica del linguaggio.",
            self.mappa.riga(t.posizione.riga),
        )

    def errore(self, codice: str, messaggio: str, suggerimento: str = "") -> ErroreTrama:
        t = self.corrente()
        return errore(
            codice,
            messaggio,
            t.posizione,
            suggerimento,
            self.mappa.riga(t.posizione.riga),
        )

    # ------------------------------------------------------------------ utilità
    def descrizione_corrente(self) -> str:
        t = self.corrente()
        if t.genere == FINE_FILE:
            return "fine del file"
        if t.genere == FINE_RIGA:
            return "fine della riga"
        if t.genere == INDENTAZIONE:
            return "un rientro"
        if t.genere == DEDENTAZIONE:
            return "la fine di un blocco"
        return f"«{t.nome()}»"

"""Diagnostica del linguaggio Tessuto.

Ogni errore ha un codice stabile `TS-nnnn`, una posizione nel file `.tessuto` (riga e colonna
a base 1) e, quando possibile, un suggerimento operativo. La formattazione è deliberatamente
simile a quella di Trama, ma il prefisso `TS-` distingue senza ambiguità i due linguaggi e
consente agli strumenti di indirizzare l'errore al sorgente frontend giusto.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import Iterable, Optional

from linguaggio.diagnostica.errori import Posizione

#: Categorie diagnostiche di Tessuto.
CATEGORIE = {
    "00": "errore interno del compilatore Tessuto",
    "01": "analisi lessicale Tessuto",
    "02": "analisi sintattica Tessuto",
    "03": "tipi e valori Tessuto",
    "04": "componenti e proprietà",
    "05": "reattività e dipendenze",
    "06": "stile e layout",
    "07": "moduli e contratti",
    "08": "compilazione e generazione",
    "09": "runtime browser",
}

#: Descrizione breve dei codici usati.
CODICI = {
    "TS-0101": "carattere non riconosciuto",
    "TS-0102": "numero malformato",
    "TS-0103": "testo non chiuso",
    "TS-0104": "escape non valido",
    "TS-0105": "interpolazione non chiusa",
    "TS-0106": "commento di blocco non chiuso",
    "TS-0107": "indentazione incoerente",
    "TS-0108": "tabulazione mischiata a spazi",
    "TS-0201": "simbolo inatteso",
    "TS-0202": "fine del file inattesa",
    "TS-0203": "atteso un nome",
    "TS-0204": "blocco atteso",
    "TS-0205": "chiusura di blocco mancante",
    "TS-0206": "chiusura di blocco non corrispondente",
    "TS-0207": "parola riservata usata come nome",
    "TS-0208": "costruzione non riconosciuta",
    "TS-0209": "attributo malformato",
    "TS-0301": "tipo sconosciuto",
    "TS-0302": "tipo incompatibile",
    "TS-0303": "operazione non valida per i tipi",
    "TS-0304": "argomento mancante",
    "TS-0305": "argomento sconosciuto",
    "TS-0306": "nome non dichiarato",
    "TS-0307": "nome già dichiarato",
    "TS-0308": "valore nullo non ammesso",
    "TS-0401": "componente sconosciuto",
    "TS-0402": "proprietà sconosciuta",
    "TS-0403": "proprietà obbligatoria mancante",
    "TS-0404": "evento sconosciuto",
    "TS-0405": "gestore di evento inesistente",
    "TS-0406": "aggiornamento di una proprietà immutabile",
    "TS-0407": "contenuto non ammesso",
    "TS-0408": "ricorsione di componente",
    "TS-0409": "uso di incavo fuori da un componente",
    "TS-0410": "evento emesso non dichiarato",
    "TS-0411": "pagina o applicazione mancante",
    "TS-0412": "attributo riservato al runtime",
    "TS-0501": "dipendenza circolare",
    "TS-0502": "nodo derivato non valido",
    "TS-0503": "modifica di stato in un nodo puro",
    "TS-0504": "stato letto prima dell'inizializzazione",
    "TS-0601": "proprietà di stile sconosciuta",
    "TS-0602": "valore di stile non valido",
    "TS-0603": "selettore non valido",
    "TS-0604": "token di tema sconosciuto",
    "TS-0605": "animazione sconosciuta",
    "TS-0701": "modulo non trovato",
    "TS-0702": "importazione circolare",
    "TS-0703": "membro importato inesistente",
    "TS-0704": "contratto non valido",
    "TS-0705": "contratto o rotta mancante",
    "TS-0706": "chiamata al ponte non valida",
    "TS-0801": "generazione non riuscita",
    "TS-0802": "file di uscita non scrivibile",
    "TS-0803": "configurazione di progetto non valida",
    "TS-0901": "errore del runtime browser",
    "TS-0902": "idratazione o montaggio fallito",
    "TS-0001": "errore interno del compilatore Tessuto",
}


def categoria(codice: str) -> str:
    return CATEGORIE.get(codice[3:5], "errore sconosciuto")


def descrizione(codice: str) -> str:
    return CODICI.get(codice, "errore non catalogato")


@dataclass
class ErroreTessuto(Exception):
    """Errore del linguaggio Tessuto, con posizione precisa nel sorgente `.tessuto`."""

    codice: str
    messaggio: str
    posizione: Posizione = field(default_factory=lambda: Posizione(0, 0, ""))
    suggerimento: str = ""
    riga_sorgente: str = ""

    def __post_init__(self) -> None:
        Exception.__init__(self, self.messaggio)

    @property
    def categoria(self) -> str:
        return categoria(self.codice)

    @property
    def descrizione_breve(self) -> str:
        return descrizione(self.codice)

    def formatta(self) -> str:
        righe = [f"Errore {self.codice}", ""]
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
        return "\n".join(righe)

    def __str__(self) -> str:  # pragma: no cover
        return self.formatta()


def errore(
    codice: str,
    messaggio: str,
    posizione: Optional[Posizione] = None,
    suggerimento: str = "",
    riga_sorgente: str = "",
) -> ErroreTessuto:
    return ErroreTessuto(
        codice=codice,
        messaggio=messaggio,
        posizione=posizione or Posizione(0, 0, ""),
        suggerimento=suggerimento,
        riga_sorgente=riga_sorgente,
    )


@dataclass
class Diagnosi:
    livello: str  # "errore" | "avviso" | "nota"
    errore: ErroreTessuto


class RaccoltaDiagnosi:
    """Accumula diagnosi di più file e più fasi, senza interrompere la compilazione."""

    def __init__(self) -> None:
        self.voci: list[Diagnosi] = []

    def errore(self, e: ErroreTessuto) -> None:
        self.voci.append(Diagnosi("errore", e))

    def avviso(self, e: ErroreTessuto) -> None:
        self.voci.append(Diagnosi("avviso", e))

    def nota(self, e: ErroreTessuto) -> None:
        self.voci.append(Diagnosi("nota", e))

    @property
    def errori(self) -> list[ErroreTessuto]:
        return [v.errore for v in self.voci if v.livello == "errore"]

    @property
    def avvisi(self) -> list[ErroreTessuto]:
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
    return Posizione(riga, colonna, file)

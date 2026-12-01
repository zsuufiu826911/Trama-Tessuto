"""Analizzatore lessicale di Tessuto.

Il lessico di Tessuto è indipendente da quello di Trama: ha propri tipi di token, proprie
regole di indentazione e un proprio trattamento dell'interpolazione. Le somiglianze con Trama
(rientro significativo, caporali, virgola decimale) sono scelte di famiglia linguistica, non
un riuso del lexer: questo file non importa `linguaggio.lessico`.

Tipi di token prodotti:

* `NOME` — identificatore Unicode normalizzato NFC;
* `INTERO`, `DECIMALE`, `REALE` — numeri, con virgola decimale;
* `TESTO` — testo con parti letterali e interpolazioni (ogni interpolazione conserva il testo
  grezzo e la posizione per essere analizzata dal parser);
* `OPERATORE` — operatori e punteggiatura;
* `FINE_RIGA`, `INDENTA`, `DEDENTA`, `FINE_FILE` — struttura dei blocchi.

La normalizzazione è NFC per gli identificatori; i testi conservano i code point originali.
"""

from __future__ import annotations

import unicodedata
from dataclasses import dataclass, field
from typing import Any, Optional

from .diagnostica import ErroreTessuto, Posizione, errore

NOME = "NOME"
INTERO = "INTERO"
DECIMALE = "DECIMALE"
REALE = "REALE"
TESTO = "TESTO"
OPERATORE = "OPERATORE"
FINE_RIGA = "FINE_RIGA"
INDENTA = "INDENTA"
DEDENTA = "DEDENTA"
FINE_FILE = "FINE_FILE"

#: Operatori riconosciuti, dal più lungo al più corto.
OPERATORI: tuple[str, ...] = (
    "..=",
    "??",
    "?.",
    "→",
    "·",
    "×",
    "÷",
    "−",
    "≤",
    "≥",
    "≠",
    "..",
    "<=",
    ">=",
    "<>",
    "==",
    "!=",
    "//",
    "+",
    "-",
    "*",
    "/",
    "%",
    "^",
    "=",
    "<",
    ">",
    "(",
    ")",
    "[",
    "]",
    "{",
    "}",
    ",",
    ";",
    ":",
    ".",
    "?",
    "!",
    "|",
    "&",
    "@",
)

#: Operatori che, se terminano una riga logica, la prolungano.
_CONTINUATORI = frozenset(
    {"+", "-", "−", "*", "×", "/", "÷", "//", "^", "·", "=", "==", "≠", "!=", "<>",
     "<", ">", "<=", ">=", "≤", "≥", "..", "..=", "→", ",", ";", "&", "|", "??"}
)

_APERTURE = {"(": ")", "[": "]", "{": "}"}
_CHIUSURE = set(_APERTURE.values())

#: Parole riservate del linguaggio. Un identificatore che coincide con una di queste parole
#: deve essere scritto con `@` (forma di escape) quando serve come nome.
PAROLE_RISERVATE: tuple[str, ...] = (
    "usa", "come", "di", "componente", "pagina", "applicazione", "serbatoio",
    "fili", "filo", "nodo", "intreccia", "azione", "nascita", "morte",
    "stile", "animazione", "quando", "tessuto", "se", "altrimenti", "scegli", "caso", "per",
    "in", "ripeti", "volte", "mentre", "prova", "riprendi", "finalmente",
    "lancia", "emetti", "naviga", "restituisci", "ferma", "continua", "aggiorna", "con",
    "fisso", "vero", "falso", "nullo", "e", "o", "non", "incavo", "dinamico", "variabile",
    "allora", "chiudi",
)
PAROLE = frozenset(PAROLE_RISERVATE)

#: Parole contestuali che non sono riservate e possono essere usate come attributi o campi.
PAROLE_CONTESTUALI = frozenset(
    {"larghezza", "altezza", "contenuto", "classe", "modello", "titolo", "errore", "valore"}
)


@dataclass(slots=True)
class Token:
    tipo: str
    valore: Any
    posizione: Posizione
    livello: int = 0
    #: per TESTO: lista di str oppure di tuple ("interpolazione", sorgente, riga, colonna, livello)
    parti: list[Any] = field(default_factory=list)
    #: true se il nome è stato scritto con `@` (non è una parola riservata)
    fuggito: bool = False

    def __repr__(self) -> str:  # pragma: no cover - diagnostica
        return f"Token({self.tipo}, {self.valore!r}, {self.posizione})"


def è_inizio_identificatore(carattere: str) -> bool:
    if carattere == "_":
        return True
    categoria = unicodedata.category(carattere) if carattere else ""
    return categoria.startswith("L") or categoria == "Nl"


def è_parte_identificatore(carattere: str) -> bool:
    if carattere == "_":
        return True
    categoria = unicodedata.category(carattere) if carattere else ""
    return (
        categoria.startswith("L")
        or categoria.startswith("M")
        or categoria == "Nl"
        or categoria == "Nd"
    )


def normalizza(nome: str) -> str:
    return unicodedata.normalize("NFC", nome)


class AnalizzatoreLessicale:
    """Analizzatore lessicale a scorrimento, con indentazione significativa."""

    def __init__(self, sorgente: str, nome_file: str = "<tessuto>") -> None:
        if sorgente.startswith("\ufeff"):
            sorgente = sorgente[1:]
        self.sorgente = sorgente.replace("\r\n", "\n").replace("\r", "\n")
        self.nome_file = nome_file
        self.lunghezza = len(self.sorgente)
        self.posizione = 0
        self.riga = 1
        self.colonna = 1
        self.token: list[Token] = []
        self.pile_indentazione: list[int] = [0]
        self.parentesi: list[str] = []
        self.a_inizio_riga = True
        self.attesa_fine_riga = False

    # ------------------------------------------------------------------ utilità
    def _pos(self) -> Posizione:
        return Posizione(self.riga, self.colonna, self.nome_file)

    def _riga_corrente(self) -> str:
        inizio = self.sorgente.rfind("\n", 0, self.posizione) + 1
        fine = self.sorgente.find("\n", self.posizione)
        if fine == -1:
            fine = self.lunghezza
        return self.sorgente[inizio:fine]

    def _errore(self, codice: str, messaggio: str, suggerimento: str = "") -> ErroreTessuto:
        return errore(codice, messaggio, self._pos(), suggerimento, self._riga_corrente())

    def _cur(self) -> str:
        return self.sorgente[self.posizione] if self.posizione < self.lunghezza else ""

    def _peek(self, scostamento: int = 1) -> str:
        indice = self.posizione + scostamento
        return self.sorgente[indice] if indice < self.lunghezza else ""

    def _avanza(self, passi: int = 1) -> str:
        testo = ""
        for _ in range(passi):
            if self.posizione >= self.lunghezza:
                break
            carattere = self.sorgente[self.posizione]
            testo += carattere
            self.posizione += 1
            if carattere == "\n":
                self.riga += 1
                self.colonna = 1
            else:
                self.colonna += 1
        return testo

    def _inizia_con(self, testo: str) -> bool:
        return self.sorgente.startswith(testo, self.posizione)

    def _emetti(self, tipo: str, valore: Any, posizione: Optional[Posizione] = None, **extra: Any) -> Token:
        token = Token(
            tipo,
            valore,
            posizione or self._pos(),
            len(self.pile_indentazione) - 1,
            **extra,
        )
        self.token.append(token)
        self.attesa_fine_riga = tipo not in (FINE_RIGA, INDENTA, DEDENTA)
        return token

    def _ultimo(self) -> Optional[Token]:
        return self.token[-1] if self.token else None

    # ------------------------------------------------------------------ ingresso
    def analizza(self) -> list[Token]:
        while self.posizione < self.lunghezza:
            if self.a_inizio_riga:
                self._indentazione()
                if self.posizione >= self.lunghezza:
                    break
                if self.a_inizio_riga:
                    continue
            carattere = self._cur()
            if carattere == "\n":
                self._fine_riga()
                continue
            if carattere in " \t":
                self._avanza()
                continue
            if carattere == "#":
                self._commento()
                continue
            if carattere == "@" and è_inizio_identificatore(self._peek()):
                self._avanza()
                self._identificatore(fuggito=True)
                continue
            if è_inizio_identificatore(carattere):
                self._identificatore()
                continue
            if carattere.isdigit():
                self._numero()
                continue
            if carattere in "«\"":
                self._testo()
                continue
            if self._operatore():
                continue
            raise self._errore(
                "TS-0101",
                f"Il carattere {carattere!r} non è riconosciuto dal lessico Tessuto.",
                "Sono ammessi lettere Unicode, cifre, caporali, operatori dell'elenco ufficiale "
                "e i simboli di punteggiatura.",
            )
        if self.token and self.attesa_fine_riga:
            self._emetti(FINE_RIGA, "\\n")
        while len(self.pile_indentazione) > 1:
            self.pile_indentazione.pop()
            self._emetti(DEDENTA, "", self._pos())
        self._emetti(FINE_FILE, "", self._pos())
        return self.token

    # ------------------------------------------------------------------ righe
    def _fine_riga(self) -> None:
        # dentro parentesi o dopo un operatore di continuazione la riga logica prosegue
        continua = bool(self.parentesi) or (
            self._ultimo() is not None and self._ultimo().valore in _CONTINUATORI
        )
        if continua:
            self._avanza()
            self._salta_indentazione_fisica()
            return
        if self.attesa_fine_riga:
            self._emetti(FINE_RIGA, "\\n", self._pos())
        self._avanza()
        self.a_inizio_riga = True

    def _salta_indentazione_fisica(self) -> None:
        while self._cur() in " \t":
            self._avanza()

    def _indentazione(self) -> None:
        larghezza = 0
        ha_tab = False
        ha_spazi = False
        while self._cur() in " \t":
            if self._cur() == "\t":
                ha_tab = True
                larghezza += 8 - (larghezza % 8)
            else:
                ha_spazi = True
                larghezza += 1
            self._avanza()
        carattere = self._cur()
        if carattere in ("\n", ""):
            # riga vuota
            if carattere == "\n":
                self._avanza()
            self.a_inizio_riga = True
            return
        if carattere == "#":
            self._commento()
            while self._cur() in (" ", "\t"):
                self._avanza()
            if self._cur() == "\n":
                self._avanza()
            self.a_inizio_riga = True
            return
        if ha_tab and ha_spazi:
            raise self._errore(
                "TS-0108",
                "L'indentazione mescola tabulazioni e spazi nella stessa riga.",
                "Usare solo spazi (consigliati quattro) per ogni livello di rientro.",
            )
        self.a_inizio_riga = False
        attuale = self.pile_indentazione[-1]
        if larghezza > attuale:
            self.pile_indentazione.append(larghezza)
            self._emetti(INDENTA, larghezza, self._pos())
        elif larghezza < attuale:
            while larghezza < self.pile_indentazione[-1]:
                self.pile_indentazione.pop()
                self._emetti(DEDENTA, larghezza, self._pos())
            if larghezza != self.pile_indentazione[-1]:
                raise self._errore(
                    "TS-0107",
                    "L'indentazione non corrisponde a nessun blocco aperto.",
                    "Allineare la riga a un livello di rientro già usato.",
                )

    # ------------------------------------------------------------------ commenti
    def _commento(self) -> None:
        if self._inizia_con("#="):
            posizione = self._pos()
            self._avanza(2)
            while self.posizione < self.lunghezza and not self._inizia_con("=#"):
                self._avanza()
            if self.posizione >= self.lunghezza:
                raise errore(
                    "TS-0106",
                    "Il commento di blocco non è mai stato chiuso.",
                    posizione,
                    "Chiudere il commento con «=#».",
                    self._riga_corrente(),
                )
            self._avanza(2)
            return
        while self.posizione < self.lunghezza and self._cur() != "\n":
            self._avanza()

    # ------------------------------------------------------------------ nomi
    def _identificatore(self, fuggito: bool = False) -> None:
        posizione = self._pos()
        inizio = self.posizione
        while self.posizione < self.lunghezza and è_parte_identificatore(self._cur()):
            self._avanza()
        nome = normalizza(self.sorgente[inizio:self.posizione])
        if not nome:
            raise self._errore("TS-0101", "Atteso un identificatore.")
        self._emetti(NOME, nome, posizione, fuggito=fuggito)

    # ------------------------------------------------------------------ numeri
    def _numero(self) -> None:
        posizione = self._pos()
        inizio = self.posizione
        while self._cur().isdigit() or self._cur() == "_":
            self._avanza()
        tipo = INTERO
        if self._cur() == "," and self._peek().isdigit():
            tipo = DECIMALE
            self._avanza()
            while self._cur().isdigit() or self._cur() == "_":
                self._avanza()
        if self._cur() in "eE":
            salvataggio = self.posizione
            self._avanza()
            if self._cur() in "+-":
                self._avanza()
            if self._cur().isdigit():
                tipo = REALE
                while self._cur().isdigit() or self._cur() == "_":
                    self._avanza()
            else:
                self.posizione = salvataggio
        grezzo = self.sorgente[inizio:self.posizione].replace("_", "")
        if grezzo.endswith(",") or grezzo.startswith(","):
            raise errore("TS-0102", "Numero malformato.", posizione, "", self._riga_corrente())
        try:
            if tipo == INTERO:
                valore: Any = int(grezzo)
            elif tipo == DECIMALE:
                import decimal

                valore = decimal.Decimal(grezzo.replace(",", "."))
            else:
                valore = float(grezzo.replace(",", "."))
        except Exception:
            raise errore(
                "TS-0102", f"Il numero «{grezzo}» non è valido.", posizione, "", self._riga_corrente()
            ) from None
        self._emetti(tipo, valore, posizione)

    # ------------------------------------------------------------------ testi
    def _testo(self) -> None:
        posizione = self._pos()
        apertura = self._cur()
        chiusura = "»" if apertura == "«" else '"'
        self._avanza()
        parti: list[Any] = []
        letterale: list[str] = []

        def chiudi_letterale() -> None:
            if letterale:
                parti.append("".join(letterale))
                letterale.clear()

        while self.posizione < self.lunghezza:
            carattere = self._cur()
            if carattere == chiusura:
                self._avanza()
                chiudi_letterale()
                self._emetti(TESTO, "", posizione, parti=parti)
                return
            if carattere == "\\":
                sequenza = self._escape()
                letterale.append(sequenza)
                continue
            if carattere == "{":
                chiudi_letterale()
                parti.append(self._interpolazione())
                continue
            letterale.append(carattere)
            self._avanza()
        raise errore(
            "TS-0103",
            "Il testo non è mai stato chiuso.",
            posizione,
            f"Chiudere il testo con «{chiusura}».",
            self._riga_corrente(),
        )

    def _escape(self) -> str:
        posizione = self._pos()
        self._avanza()
        carattere = self._cur()
        mappa = {
            '"': '"',
            "«": "«",
            "»": "»",
            "\\": "\\",
            "n": "\n",
            "t": "\t",
            "r": "\r",
            "0": "\0",
            "{": "{",
            "}": "}",
        }
        if carattere in mappa:
            self._avanza()
            return mappa[carattere]
        if carattere == "u" and self._peek() == "{":
            self._avanza(2)
            inizio = self.posizione
            while self._cur() and self._cur() != "}":
                self._avanza()
            cifre = self.sorgente[inizio:self.posizione]
            if self._cur() != "}":
                raise errore("TS-0104", "Sequenza Unicode non chiusa.", posizione)
            self._avanza()
            try:
                return chr(int(cifre, 16))
            except ValueError:
                raise errore(
                    "TS-0104", f"Code point Unicode non valido: «{cifre}».", posizione
                ) from None
        raise errore(
            "TS-0104",
            f"Sequenza di escape non valida: «\\{carattere}».",
            posizione,
            "Le sequenze ammesse sono \\\" \\« \\» \\\\ \\n \\t \\r \\0 \\u{XXXX} \\{ \\}.",
        )

    def _interpolazione(self) -> tuple[str, str, int, int, int]:
        """Legge `{espressione}` e restituisce la sorgente interna con la posizione."""
        posizione = self._pos()
        self._avanza()  # {
        inizio = self.posizione
        profondità = 1
        while self.posizione < self.lunghezza:
            carattere = self._cur()
            if carattere in "«\"":
                self._salta_testo_interpolato(carattere)
                continue
            if carattere == "{":
                profondità += 1
                self._avanza()
                continue
            if carattere == "}":
                profondità -= 1
                if profondità == 0:
                    sorgente = self.sorgente[inizio:self.posizione]
                    riga, colonna = posizione.riga, posizione.colonna + 1
                    self._avanza()
                    return ("interpolazione", sorgente, riga, colonna, len(self.pile_indentazione) - 1)
                self._avanza()
                continue
            self._avanza()
        raise errore(
            "TS-0105",
            "L'interpolazione non è mai stata chiusa.",
            posizione,
            "Chiudere l'espressione interpolata con «}».",
            self._riga_corrente(),
        )

    def _salta_testo_interpolato(self, apertura: str) -> None:
        chiusura = "»" if apertura == "«" else '"'
        self._avanza()
        while self.posizione < self.lunghezza and self._cur() != chiusura:
            if self._cur() == "\\":
                self._avanza()
            self._avanza()
        if self._cur() == chiusura:
            self._avanza()

    # ------------------------------------------------------------------ operatori
    def _operatore(self) -> bool:
        for operatore in OPERATORI:
            if self._inizia_con(operatore):
                posizione = self._pos()
                self._avanza(len(operatore))
                if operatore in _APERTURE:
                    self.parentesi.append(_APERTURE[operatore])
                elif operatore in _CHIUSURE:
                    if self.parentesi and self.parentesi[-1] == operatore:
                        self.parentesi.pop()
                    elif self.parentesi:
                        raise errore(
                            "TS-0201",
                            f"La chiusura «{operatore}» non corrisponde all'apertura «{self.parentesi[-1]}».",
                            posizione,
                        )
                self._emetti(OPERATORE, operatore, posizione)
                return True
        return False


def analizza_lessico(sorgente: str, nome_file: str = "<tessuto>") -> list[Token]:
    """Analizza un sorgente Tessuto e restituisce i token, terminati da FINE_FILE."""
    return AnalizzatoreLessicale(sorgente, nome_file).analizza()

"""Analizzatore lessicale di Trama.

Trasforma il testo sorgente in una sequenza di token con posizione (riga, colonna), gestendo:

* UTF-8, BOM, normalizzazione NFC degli identificatori;
* indentazione con INDENTAZIONE/DEDENTAZIONE e verifica della coerenza;
* numeri interi, decimali con virgola e reali con esponente;
* testi con caporali o virgolette doppie, escape e interpolazione;
* commenti di riga e di blocco;
* continuazione di riga dopo un operatore binario o dentro parentesi.

Non usa `eval`, `exec` né espressioni regolari "monolitiche": l'analisi è un automa a mano,
per poter controllare ogni carattere e produrre diagnosi precise.
"""

from __future__ import annotations

import unicodedata

from ..diagnostica.errori import ErroreTrama, Posizione, errore
from .parole import OPERATORI, PAROLE
from .simboli import (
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
    ParteTesto,
    Token,
)

#: Caratteri che possono iniziare un identificatore oltre alle lettere Unicode.
_CARATTERI_INIZIALI_EXTRA = "_"
#: Operatori che, a fine riga, prolungano la riga logica.
_CONTINUATORI = frozenset(
    {"+", "-", "−", "*", "×", "/", "÷", "//", "%", "^", "·", "=", "==", "≠", "!=", "<>",
     "<", ">", "<=", ">=", "≤", "≥", "..", ",", ";", "→", "&", "|"}
)
#: Operatori che aprono/chIudono un raggruppamento (la riga prosegue finché non è bilanciato).
_APERTURE = {"(": ")", "[": "]", "{": "}"}
_CHIUSURE = set(_APERTURE.values())


def è_inizio_identificatore(carattere: str) -> bool:
    if carattere in _CARATTERI_INIZIALI_EXTRA:
        return True
    categoria = unicodedata.category(carattere)
    return categoria.startswith("L") or categoria == "Nl"


def è_parte_identificatore(carattere: str) -> bool:
    if carattere == "_":
        return True
    categoria = unicodedata.category(carattere)
    # lettere, numeri e segni combinanti (necessari per gli accenti scritti in forma decomposta,
    # che vengono poi normalizzati in NFC)
    return (
        categoria.startswith("L")
        or categoria.startswith("M")
        or categoria == "Nl"
        or categoria == "Nd"
    )


def normalizza_identificatore(nome: str) -> str:
    """Normalizza un identificatore in NFC (specifica art. 3.2)."""
    return unicodedata.normalize("NFC", nome)


class AnalizzatoreLessicale:
    """Analizzatore lessicale a scorrimento su un singolo file sorgente."""

    def __init__(self, sorgente: str, nome_file: str = "<sorgente>") -> None:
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
        self.attesa_nuova_riga = False
        self.a_inizio_riga = True

    # ------------------------------------------------------------------ utilità
    def _pos(self) -> Posizione:
        return Posizione(self.riga, self.colonna, self.nome_file)

    def _riga_corrente(self) -> str:
        inizio = self.sorgente.rfind("\n", 0, self.posizione) + 1
        fine = self.sorgente.find("\n", self.posizione)
        if fine == -1:
            fine = self.lunghezza
        return self.sorgente[inizio:fine]

    def _errore(self, codice: str, messaggio: str, suggerimento: str = "") -> ErroreTrama:
        return errore(codice, messaggio, self._pos(), suggerimento, self._riga_corrente())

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

    def _cur(self) -> str:
        if self.posizione < self.lunghezza:
            return self.sorgente[self.posizione]
        return ""

    def _peek(self, scostamento: int = 1) -> str:
        indice = self.posizione + scostamento
        if indice < self.lunghezza:
            return self.sorgente[indice]
        return ""

    def _inizia_con(self, testo: str) -> bool:
        return self.sorgente.startswith(testo, self.posizione)

    def _emetti(self, token: Token) -> None:
        self.token.append(token)

    # ------------------------------------------------------------------ ingresso
    def analizza(self) -> list[Token]:
        """Esegue l'analisi e restituisce la lista di token, terminata da FINE_FILE."""
        while self.posizione < self.lunghezza:
            if self.a_inizio_riga:
                self._gestisci_indentazione()
                if self.posizione >= self.lunghezza:
                    break
                if self.a_inizio_riga:
                    # riga vuota o di solo commento: si riparte dall'inizio riga
                    continue
            carattere = self._cur()
            if carattere == "\n":
                self._fine_riga()
                continue
            if carattere == "#":
                self._commento()
                continue
            if carattere in " \t":
                self._avanza()
                continue
            if carattere == "@" and è_inizio_identificatore(self._peek()):
                posizione = self._pos()
                self._avanza()
                self.attesa_nuova_riga = False
                self._emetti(Token(OPERATORE, "@", posizione, len(self.pile_indentazione) - 1, "@"))
                self._identificatore(forza=True)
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
                "TR-0101",
                f"Il carattere {carattere!r} non è riconosciuto dal linguaggio Trama.",
                "Controllare il sorgente: sono ammessi lettere Unicode, cifre, operatori "
                "dell'elenco ufficiale e testo tra caporali.",
            )
        # chiusura del file
        if self.token and not self.attesa_nuova_riga:
            self._emetti(Token(FINE_RIGA, "\\n", self._pos(), len(self.pile_indentazione) - 1))
            self.attesa_nuova_riga = True
        while len(self.pile_indentazione) > 1:
            self.pile_indentazione.pop()
            self._emetti(Token(DEDENTAZIONE, "", self._pos(), len(self.pile_indentazione)))
        self._emetti(Token(FINE_FILE, "", self._pos(), 0))
        return self.token

    # ------------------------------------------------------------------ indentazione
    def _gestisci_indentazione(self) -> None:
        """Calcola il rientro della riga logica e produce INDENTAZIONE/DEDENTAZIONE."""
        larghezza = 0
        ha_tab = False
        ha_spazi = False
        inizio = self.posizione
        while self.posizione < self.lunghezza and self._cur() in " \t":
            if self._cur() == "\t":
                ha_tab = True
                larghezza += 8 - (larghezza % 8)
            else:
                ha_spazi = True
                larghezza += 1
            self._avanza()
        if self._cur() == "\n" or self._cur() == "" or self._cur() == "#":
            # riga vuota o di solo commento: non partecipa all'indentazione e non produce
            # token di fine riga (altrimenti il parser vedrebbe righe logiche vuote)
            self.a_inizio_riga = False
            if self._cur() == "#":
                self._commento()
            while self._cur() in (" ", "\t"):
                self._avanza()
            if self._cur() == "\n":
                self._avanza()
                self.a_inizio_riga = True
            elif self._cur() == "":
                self.posizione = self.lunghezza
                self.a_inizio_riga = True
            else:
                self.a_inizio_riga = True
            return
        if ha_tab and ha_spazi:
            self.posizione = inizio
            self.colonna = 1
            self._avanza(larghezza and 0)
            raise self._errore(
                "TR-0110",
                "L'indentazione mescola tabulazioni e spazi sulla stessa riga.",
                "Usare spazi oppure tabulazioni in modo uniforme; una tabulazione vale 8 spazi.",
            )
        self.a_inizio_riga = False
        if self.parentesi:
            # dentro un raggruppamento il rientro è solo impaginazione
            return
        livello = len(self.pile_indentazione) - 1
        corrente = self.pile_indentazione[-1]
        if larghezza > corrente:
            self.pile_indentazione.append(larghezza)
            self._emetti(Token(INDENTAZIONE, larghezza, self._pos(), livello + 1))
            self.attesa_nuova_riga = False
        elif larghezza < corrente:
            while len(self.pile_indentazione) > 1 and self.pile_indentazione[-1] > larghezza:
                self.pile_indentazione.pop()
                livello -= 1
                self._emetti(Token(DEDENTAZIONE, larghezza, self._pos(), livello))
            if self.pile_indentazione[-1] != larghezza:
                # un rientro a metà strada non è ammesso: ripristiniamo la pila per la diagnosi
                self.pile_indentazione.append(corrente)
                raise self._errore(
                    "TR-0104",
                    "Il rientro non corrisponde a nessun livello aperto.",
                    "Allineare il blocco a un rientro già usato nel file.",
                )
            self.attesa_nuova_riga = False
        else:
            self.attesa_nuova_riga = False

    def _fine_riga(self) -> None:
        posizione = self._pos()
        self._avanza()
        # se la riga è incompleta (operatore finale, parentesi aperte) non chiudiamo la riga
        # logica e non trattiamo la riga successiva come inizio di una nuova riga logica
        if self.parentesi:
            self.a_inizio_riga = False
            return
        if (
            self.token
            and self.token[-1].genere == OPERATORE
            and self.token[-1].valore in _CONTINUATORI
            and self.token[-1].posizione.riga == posizione.riga
        ):
            self.a_inizio_riga = False
            return
        self.a_inizio_riga = True
        if self.attesa_nuova_riga:
            return
        self._emetti(Token(FINE_RIGA, "\\n", posizione, len(self.pile_indentazione) - 1))
        self.attesa_nuova_riga = True

    # ------------------------------------------------------------------ commenti
    def _commento(self) -> None:
        posizione = self._pos()
        if self._peek() == "=":
            self._avanza(2)
            inizio = self.posizione
            while self.posizione < self.lunghezza and not self._inizia_con("=#"):
                self._avanza()
            if self.posizione >= self.lunghezza:
                raise errore(
                    "TR-0109",
                    "Il commento di blocco aperto con «#=» non è mai stato chiuso.",
                    posizione,
                    "Chiudere il commento con «=#».",
                    self._riga_corrente(),
                )
            self._avanza(2)
            return
        while self.posizione < self.lunghezza and self._cur() != "\n":
            self._avanza()

    # ------------------------------------------------------------------ identificatori
    def _identificatore(self, forza: bool = False) -> None:
        posizione = self._pos()
        inizio = self.posizione
        while self.posizione < self.lunghezza and è_parte_identificatore(self._cur()):
            self._avanza()
        grezzo = self.sorgente[inizio:self.posizione]
        nome = normalizza_identificatore(grezzo)
        if forza:
            self._emetti(
                Token(IDENTIFICATORE, nome, posizione, len(self.pile_indentazione) - 1, nome)
            )
            return
        if nome in PAROLE:
            self._emetti(Token(PAROLA, nome, posizione, len(self.pile_indentazione) - 1, nome))
        else:
            self._emetti(
                Token(IDENTIFICATORE, nome, posizione, len(self.pile_indentazione) - 1, nome)
            )

    # ------------------------------------------------------------------ numeri
    def _numero(self) -> None:
        posizione = self._pos()
        inizio = self.posizione
        while self._cur().isdigit() or self._cur() == "_":
            self._avanza()
        grezzo = self.sorgente[inizio:self.posizione]
        if grezzo.startswith("_") or grezzo.endswith("_") or "__" in grezzo:
            raise self._errore(
                "TR-0102",
                f"Il numero «{grezzo}» usa i separatori «_» in modo non valido.",
                "Usare «_» solo tra due gruppi di cifre, per esempio 1_000_000.",
            )
        if self._cur() == "," and self._peek().isdigit():
            self._avanza()
            inizio_decimali = self.posizione
            while self._cur().isdigit() or self._cur() == "_":
                self._avanza()
            decimali = self.sorgente[inizio_decimali:self.posizione]
            if decimali.startswith("_") or decimali.endswith("_") or "__" in decimali:
                raise self._errore(
                    "TR-0102",
                    "La parte decimale usa i separatori «_» in modo non valido.",
                    "Usare «_» solo tra due gruppi di cifre.",
                )
            valore = (grezzo + "," + decimali).replace("_", "")
            if self._cur() and self._cur() in "eE":
                self._esponente(valore, posizione)
                return
            self._emetti(Token(DECIMALE, valore, posizione, len(self.pile_indentazione) - 1, valore))
            return
        if self._cur() and self._cur() in "eE":
            self._esponente(grezzo, posizione)
            return
        valore = grezzo.replace("_", "")
        self._emetti(Token(INTERO, valore, posizione, len(self.pile_indentazione) - 1, valore))

    def _esponente(self, base: str, posizione: Posizione) -> None:
        inizio = self.posizione
        self._avanza()  # e/E
        if self._cur() and self._cur() in "+-":
            self._avanza()
        if not self._cur().isdigit():
            raise self._errore(
                "TR-0102",
                "La notazione esponenziale non è seguita da un esponente numerico.",
                "Scrivere per esempio 1,5e10 oppure 2e-3.",
            )
        while self._cur().isdigit():
            self._avanza()
        valore = self.sorgente[inizio:self.posizione]
        testo = (base + valore).replace(",", ".")
        self._emetti(Token(REALE, testo, posizione, len(self.pile_indentazione) - 1, testo))

    # ------------------------------------------------------------------ operatori
    def _operatore(self) -> bool:
        for simbolo in OPERATORI:
            if self._inizia_con(simbolo) and not self._è_commento_blocco():
                posizione = self._pos()
                # "→" è un simbolo singolo; gli operatori a due caratteri hanno precedenza
                self._avanza(len(simbolo))
                if simbolo in _APERTURE:
                    self.parentesi.append(_APERTURE[simbolo])
                elif simbolo in _CHIUSURE:
                    if not self.parentesi or self.parentesi[-1] != simbolo:
                        raise errore(
                            "TR-0201",
                            f"La chiusura {simbolo!r} non corrisponde a nessuna apertura aperta.",
                            posizione,
                            "Controllare le parentesi della riga.",
                            self._riga_corrente(),
                        )
                    self.parentesi.pop()
                self.attesa_nuova_riga = False
                self._emetti(Token(OPERATORE, simbolo, posizione, len(self.pile_indentazione) - 1, simbolo))
                return True
        return False

    def _è_commento_blocco(self) -> bool:
        return False

    # ------------------------------------------------------------------ testi
    def _testo(self) -> None:
        posizione = self._pos()
        apertura = self._cur()
        chiusura = "»" if apertura == "«" else '"'
        self._avanza()
        parti: list[ParteTesto] = []
        buffer: list[str] = []
        inizio_buffer = self._pos()

        def chiudi_buffer() -> None:
            if buffer:
                parti.append(ParteTesto("letterale", "".join(buffer), inizio_buffer))
                buffer.clear()

        while True:
            carattere = self._cur()
            if carattere == "":
                raise errore(
                    "TR-0106",
                    f"Il testo aperto con {apertura!r} non è stato chiuso con {chiusura!r}.",
                    posizione,
                    "Chiudere il testo sulla stessa riga oppure su una riga successiva.",
                    self._riga_corrente(),
                )
            if carattere == chiusura:
                self._avanza()
                break
            if carattere == "\\":
                self._avanza()
                buffer.append(self._escape(posizione))
                continue
            if carattere == "{":
                chiudi_buffer()
                parti.append(self._interpolazione(posizione))
                inizio_buffer = self._pos()
                continue
            buffer.append(carattere)
            self._avanza()
        chiudi_buffer()
        self._emetti(Token(TESTO, parti, posizione, len(self.pile_indentazione) - 1, "testo"))

    def _escape(self, posizione_testo: Posizione) -> str:
        carattere = self._cur()
        semplici = {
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
        if carattere in semplici:
            self._avanza()
            return semplici[carattere]
        if carattere == "u" and self._peek() == "{":
            self._avanza(2)
            inizio = self.posizione
            while self._cur() and self._cur() != "}":
                self._avanza()
            if self._cur() != "}":
                raise self._errore(
                    "TR-0107",
                    "La sequenza di escape «\\u{…}» non è chiusa da «}».",
                    "Scrivere per esempio \\u{1F600}.",
                )
            cifre = self.sorgente[inizio:self.posizione]
            self._avanza()
            try:
                codice = int(cifre, 16)
                return chr(codice)
            except ValueError:
                raise self._errore(
                    "TR-0107",
                    f"La sequenza «\\u{{{cifre}}}» non contiene un codice esadecimale valido.",
                    "Usare da 1 a 6 cifre esadecimali.",
                ) from None
        raise errore(
            "TR-0107",
            f"La sequenza di escape «\\{carattere}» non è riconosciuta.",
            posizione_testo,
            "Escape ammessi: \\\" \\« \\» \\\\ \\n \\t \\r \\0 \\u{XXXX} \\{ \\}.",
            self._riga_corrente(),
        )

    def _interpolazione(self, posizione_testo: Posizione) -> ParteTesto:
        posizione = self._pos()
        self._avanza()  # {
        inizio = self.posizione
        profondità = 1
        while self.posizione < self.lunghezza:
            carattere = self._cur()
            if carattere == "{":
                profondità += 1
            elif carattere == "}":
                profondità -= 1
                if profondità == 0:
                    break
            elif carattere in "«\"":
                # salta un testo annidato per non interpretarne le graffe
                self._salta_testo_annidato(carattere)
                continue
            elif carattere == "\n":
                # le interpolazioni possono stare su più righe
                pass
            self._avanza()
        if self.posizione >= self.lunghezza:
            raise errore(
                "TR-0108",
                "L'interpolazione aperta con «{» non è stata chiusa con «}».",
                posizione,
                "Chiudere l'espressione interpolata con «}», oppure scrivere «\\{» per una "
                "graffa letterale.",
                self._riga_corrente(),
            )
        contenuto = self.sorgente[inizio:self.posizione]
        self._avanza()  # }
        if not contenuto.strip():
            raise errore(
                "TR-0108",
                "L'interpolazione «{}» è vuota.",
                posizione,
                "Inserire un'espressione tra le graffe.",
                self._riga_corrente(),
            )
        sotto = AnalizzatoreLessicale(contenuto, self.nome_file)
        pezzi = sotto.analizza()
        # riallinea le posizioni dei token annidati alla posizione reale
        riallineati = _riallinea(pezzi, Posizione(self.riga, self.colonna - len(contenuto) - 1, self.nome_file))
        return ParteTesto("interpolazione", riallineati, posizione)

    def _salta_testo_annidato(self, apertura: str) -> None:
        chiusura = "»" if apertura == "«" else '"'
        self._avanza()
        while self.posizione < self.lunghezza and self._cur() != chiusura:
            if self._cur() == "\\":
                self._avanza()
            self._avanza()
        if self.posizione < self.lunghezza:
            self._avanza()


def _riallinea(token: list[Token], base: Posizione) -> list[Token]:
    """Sposta le posizioni dei token di un'interpolazione nella posizione reale."""
    risultato = []
    for t in token:
        riga = base.riga + t.posizione.riga - 1
        colonna = t.posizione.colonna if t.posizione.riga > 1 else base.colonna + t.posizione.colonna
        risultato.append(
            Token(t.genere, t.valore, Posizione(riga, colonna, t.posizione.file), t.livello, t._testo)
        )
    return risultato


def analizza_lessico(sorgente: str, nome_file: str = "<sorgente>") -> list[Token]:
    """Funzione di comodo: analizza un sorgente e restituisce i token."""
    return AnalizzatoreLessicale(sorgente, nome_file).analizza()

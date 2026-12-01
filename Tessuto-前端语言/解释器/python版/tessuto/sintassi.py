"""Analizzatore sintattico di Tessuto.

Discesa ricorsiva con precedenze (Pratt) per le espressioni, parser a blocchi per
dichiarazioni, istruzioni, interfaccia e stile. Il parser produce esclusivamente nodi di
`tessuto.ast`: non conosce il compilatore, il runtime né la rappresentazione intermedia.

Regole di superficie (riepilogo):

* i blocchi sono delimitati dal rientro; `chiudi <nome>` è ammesso e verificato ma facoltativo;
* gli attributi di un elemento sono `nome: espressione`, separati da `;`;
* le espressioni usano la virgola decimale e `;` come separatore di argomenti;
* le stringhe usano i caporali `«…»` o le virgolette doppie, con interpolazione `{…}`;
* le parole chiave strutturali sono riservate; per usarle come nomi si scrive `@parola`.
"""

from __future__ import annotations

from typing import Any, Iterable, Optional

from linguaggio.diagnostica.errori import Posizione

from . import ast
from .diagnostica import ErroreTessuto, errore
from .lessico import (
    DECIMALE,
    DEDENTA,
    FINE_FILE,
    FINE_RIGA,
    INDENTA,
    INTERO,
    NOME,
    OPERATORE,
    PAROLE,
    REALE,
    TESTO,
    Token,
    analizza_lessico,
)

#: Operatori binari: (precedenza, associatività a destra).
_BINARI: dict[str, tuple[int, bool]] = {
    "o": (1, False),
    "??": (5, True),
    "e": (3, False),
    "=": (4, False),
    "==": (4, False),
    "≠": (4, False),
    "!=": (4, False),
    "<>": (4, False),
    "<": (4, False),
    "<=": (4, False),
    "≤": (4, False),
    ">": (4, False),
    ">=": (4, False),
    "≥": (4, False),
    "in": (4, False),
    "+": (5, False),
    "-": (5, False),
    "−": (5, False),
    "·": (5, False),
    "×": (6, False),
    "*": (6, False),
    "/": (6, False),
    "÷": (6, False),
    "//": (6, False),
    "%": (6, False),
    "^": (7, True),
}

_STATI_STILE = {
    "sopravvolto": "hover",
    "fuoco": "focus",
    "premuto": "active",
    "disabilitato": "disabled",
    "selezionato": "checked",
    "errore": "invalid",
    "primo": "first-child",
    "ultimo": "last-child",
}

_MEDIA_OPERATORI = {"<": "<", "<=": "<=", ">": ">", ">=": ">=", "=": "=", "≤": "<=", "≥": ">="}


class AnalizzatoreTessuto:
    """Costruisce il `Modulo` Tessuto da un sorgente."""

    def __init__(self, sorgente: str, nome_file: str = "<tessuto>") -> None:
        self.sorgente = sorgente
        self.nome_file = nome_file
        self.righe = {i + 1: r for i, r in enumerate(sorgente.splitlines())}
        self.token = analizza_lessico(sorgente, nome_file)
        self.indice = 0
        self.modulo = ast.Modulo(percorso=nome_file, righe=self.righe)

    # ================================================================== lettura
    def _corrente(self) -> Token:
        if self.indice >= len(self.token):
            return self.token[-1]
        return self.token[self.indice]

    def _sbircia(self, scostamento: int = 1) -> Token:
        indice = self.indice + scostamento
        if indice >= len(self.token):
            return self.token[-1]
        return self.token[indice]

    def _avanza(self) -> Token:
        token = self._corrente()
        self.indice += 1
        return token

    def _è(self, valore: str) -> bool:
        token = self._corrente()
        return token.tipo in (NOME, OPERATORE) and token.valore == valore

    def _è_tipo(self, tipo: str) -> bool:
        return self._corrente().tipo == tipo

    def _accetta(self, valore: str) -> bool:
        if self._è(valore):
            self._avanza()
            return True
        return False

    def _attendi(self, valore: str, messaggio: str = "") -> Token:
        if self._è(valore):
            return self._avanza()
        raise self._errore(
            "TS-0201",
            messaggio or f"Atteso «{valore}», trovato «{self._descrizione_corrente()}».",
        )

    def _attendi_tipo(self, tipo: str, messaggio: str = "") -> Token:
        if self._corrente().tipo == tipo:
            return self._avanza()
        raise self._errore(
            "TS-0201",
            messaggio or f"Atteso {tipo}, trovato «{self._descrizione_corrente()}».",
        )

    def _fine_riga(self) -> None:
        if self._è_tipo(FINE_RIGA):
            self._avanza()
            return
        raise self._errore(
            "TS-0201",
            f"Attesa la fine della riga, trovato «{self._descrizione_corrente()}».",
        )

    def _salta_fini_riga(self) -> None:
        while self._è_tipo(FINE_RIGA):
            self._avanza()

    def _descrizione_corrente(self) -> str:
        token = self._corrente()
        if token.tipo == FINE_FILE:
            return "fine del file"
        if token.tipo == FINE_RIGA:
            return "fine della riga"
        if token.tipo == INDENTA:
            return "un nuovo blocco"
        if token.tipo == DEDENTA:
            return "la fine del blocco"
        return str(token.valore)

    def _pos(self) -> Posizione:
        return self._corrente().posizione

    def _errore(self, codice: str, messaggio: str, posizione: Optional[Posizione] = None, suggerimento: str = "") -> ErroreTessuto:
        pos = posizione or self._pos()
        return errore(codice, messaggio, pos, suggerimento, self.righe.get(pos.riga, ""))

    def _nome(self, cosa: str = "un nome") -> str:
        token = self._corrente()
        if token.tipo != NOME:
            raise self._errore("TS-0203", f"Atteso {cosa}, trovato «{self._descrizione_corrente()}».")
        if token.valore in PAROLE and not token.fuggito:
            raise self._errore(
                "TS-0207",
                f"«{token.valore}» è una parola riservata e non può essere usata come {cosa}.",
                token.posizione,
                f"Scrivere «@{token.valore}» per usarla come nome.",
            )
        self._avanza()
        return token.valore

    def _nome_qualificato(self, cosa: str = "un nome") -> str:
        nome = self._nome(cosa)
        while self._è_tipo(OPERATORE) and self._corrente().valore == ".":
            self._avanza()
            nome += "." + self._nome(cosa)
        return nome

    def _nome_attributo(self) -> str:
        token = self._corrente()
        if token.tipo != NOME:
            raise self._errore("TS-0209", "Atteso il nome di un attributo.")
        self._avanza()
        return token.valore

    # ================================================================== ingresso
    def analizza(self) -> ast.Modulo:
        while not self._è_tipo(FINE_FILE):
            self._salta_fini_riga()
            if self._è_tipo(FINE_FILE):
                break
            if self._è("usa"):
                self.modulo.importazioni.append(self._importazione())
                continue
            if self._è("tema"):
                self.modulo.temi.append(self._tema())
                continue
            if self._è("serbatoio"):
                self.modulo.serbatoi.append(self._serbatoio())
                continue
            if self._è("componente"):
                self.modulo.componenti.append(self._componente(False))
                continue
            if self._è("pagina"):
                self.modulo.pagine.append(self._componente(True))
                continue
            if self._è("applicazione"):
                self.modulo.applicazioni.append(self._applicazione())
                continue
            raise self._errore(
                "TS-0208",
                f"Dichiarazione non riconosciuta: «{self._descrizione_corrente()}».",
                suggerimento=(
                    "Le dichiarazioni di primo livello sono: usa, tema, serbatoio, componente, "
                    "pagina, applicazione."
                ),
            )
        return self.modulo

    def _chiusura_opzionale(self, parola: str, nome: Optional[str] = None) -> None:
        """Consuma un eventuale `chiudi <parola> [<nome>]` e ne verifica la corrispondenza."""
        if not self._è("chiudi"):
            return
        posizione = self._pos()
        self._avanza()
        fornita = None
        if self._corrente().tipo == NOME and not self._è_tipo(FINE_RIGA):
            fornita = self._avanza().valore
        if fornita is not None and fornita != parola:
            raise self._errore(
                "TS-0206",
                f"La chiusura «chiudi {fornita}» non corrisponde al blocco «{parola}».",
                posizione,
                f"Scrivere «chiudi {parola}» oppure omettere il nome.",
            )
        if nome is not None and self._corrente().tipo == NOME and not self._è_tipo(FINE_RIGA):
            secondo = self._avanza().valore
            if secondo != nome:
                raise self._errore(
                    "TS-0206",
                    f"La chiusura è per «{secondo}», ma il blocco aperto è «{nome}».",
                    posizione,
                )
        self._fine_riga()

    def _blocco_generico(self, lettore, cosa: str) -> list[Any]:
        self._fine_riga()
        if not self._è_tipo(INDENTA):
            raise self._errore(
                "TS-0204",
                f"Atteso un blocco rientrato per {cosa}.",
                suggerimento="Aumentare il rientro della riga successiva di quattro spazi.",
            )
        self._avanza()
        voci: list[Any] = []
        while not self._è_tipo(DEDENTA) and not self._è_tipo(FINE_FILE):
            self._salta_fini_riga()
            if self._è_tipo(DEDENTA) or self._è_tipo(FINE_FILE):
                break
            risultato = lettore()
            if risultato is not None:
                voci.append(risultato)
        if not self._è_tipo(DEDENTA):
            raise self._errore("TS-0204", f"Il blocco di {cosa} non è stato chiuso.")
        self._avanza()
        return voci

    # ================================================================== importazioni
    def _percorso_modulo(self) -> str:
        if self._è_tipo(TESTO):
            token = self._avanza()
            return "".join(p for p in token.parti if isinstance(p, str))
        parti = [self._nome("un nome di modulo")]
        while self._è_tipo(OPERATORE) and self._corrente().valore == "/":
            self._avanza()
            parti.append(self._nome("un nome di modulo"))
        return "/".join(parti)

    def _importazione(self) -> ast.Importazione:
        posizione = self._pos()
        self._attendi("usa")
        contratto = False
        if self._è("contratto"):
            self._avanza()
            contratto = True
        percorso = self._percorso_modulo()
        alias = None
        nomi: list[str] = []
        if self._accetta("come"):
            alias = self._nome("un alias")
        elif self._accetta("di"):
            self._attendi("{")
            while not self._è_tipo(OPERATORE) or self._corrente().valore != "}":
                nomi.append(self._nome("un nome importato"))
                if not self._accetta(";"):
                    break
            self._attendi("}")
        self._fine_riga()
        if percorso.endswith(".trama"):
            contratto = True
        if contratto and not alias:
            alias = "api"
        return ast.Importazione(
            posizione=posizione,
            percorso=percorso,
            alias=alias,
            nomi=nomi,
            contratto=contratto,
        )

    # ================================================================== temi
    def _valori_stile(self) -> list[Any]:
        valori: list[Any] = []
        while not self._è_tipo(FINE_RIGA) and not self._è_tipo(FINE_FILE):
            token = self._corrente()
            if token.tipo in (INTERO, DECIMALE, REALE):
                self._avanza()
                valore: Any = token.valore
                if self._corrente().tipo == NOME and self._corrente().valore in ("ms", "s", "px", "rem", "em", "vh", "vw", "fr", "%"):
                    unità = self._avanza().valore
                    valore = f"{valore}{unità}"
                elif self._corrente().tipo == OPERATORE and self._corrente().valore == "%":
                    self._avanza()
                    valore = f"{valore}%"
                valori.append(valore)
                continue
            if token.tipo == TESTO:
                self._avanza()
                valori.append("".join(p for p in token.parti if isinstance(p, str)))
                continue
            if token.tipo == NOME:
                self._avanza()
                if token.fuggito:
                    valori.append(("@", token.valore))
                else:
                    valori.append(token.valore)
                continue
            if token.tipo == OPERATORE and token.valore in ("-", "−"):
                self._avanza()
                valori.append("-")
                continue
            if token.tipo == OPERATORE and token.valore in (".", "#", ",", ">", "(", ")", "%", "/", "*"):
                self._avanza()
                valori.append(token.valore)
                continue
            raise self._errore("TS-0602", f"Valore di stile non valido: «{token.valore}».")
        if not valori:
            raise self._errore("TS-0602", "Atteso almeno un valore di stile.")
        return valori

    def _tema(self) -> ast.Tema:
        posizione = self._pos()
        self._attendi("tema")
        nome = self._nome("un nome di tema")
        token: list[tuple[str, list[Any], Posizione]] = []
        corpo = self._blocco_generico(lambda: self._voce_tema(), f"tema {nome}")
        token.extend(corpo)
        self._chiusura_opzionale("tema", nome)
        return ast.Tema(posizione=posizione, nome=nome, token=token)

    def _voce_tema(self) -> tuple[str, list[Any], Posizione]:
        posizione = self._pos()
        nome = self._nome_attributo()
        self._attendi(":")
        valori = self._valori_stile()
        self._fine_riga()
        return (nome, valori, posizione)

    # ================================================================== serbatoi
    def _serbatoio(self) -> ast.Serbatoio:
        posizione = self._pos()
        self._attendi("serbatoio")
        nome = self._nome("un nome di serbatoio")
        stato: list[ast.DichiarazioneFilo] = []
        derivati: list[ast.DichiarazioneNodo] = []
        azioni: list[ast.Azione] = []

        def voce() -> None:
            if self._è("filo"):
                stato.append(self._filo())
            elif self._è("nodo"):
                derivati.append(self._nodo())
            elif self._è("azione"):
                azioni.append(self._azione())
            else:
                raise self._errore(
                    "TS-0208",
                    "In un serbatoio sono ammessi filo, nodo e azione.",
                )

        self._blocco_generico(voce, f"serbatoio {nome}")
        self._chiusura_opzionale("serbatoio", nome)
        return ast.Serbatoio(
            posizione=posizione, nome=nome, stato=stato, derivati=derivati, azioni=azioni
        )

    # ================================================================== tipi
    def _tipo(self) -> ast.Tipo:
        nome = self._nome("un nome di tipo")
        argomenti: list[ast.Tipo] = []
        if self._è_tipo(OPERATORE) and self._corrente().valore == "(":
            self._avanza()
            while not (self._è_tipo(OPERATORE) and self._corrente().valore == ")"):
                argomenti.append(self._tipo())
                if not self._accetta(";"):
                    break
            self._attendi(")")
        facoltativo = False
        if self._è_tipo(OPERATORE) and self._corrente().valore == "?":
            self._avanza()
            facoltativo = True
        return ast.Tipo(posizione=self._corrente().posizione, nome=nome, argomenti=argomenti, facoltativo=facoltativo)

    def _parametri(self, cosa: str = "parametro") -> list[ast.Parametro]:
        parametri: list[ast.Parametro] = []
        while True:
            posizione = self._pos()
            token_nome = self._corrente()
            if token_nome.tipo != NOME:
                raise self._errore("TS-0203", f"Atteso {cosa}.")
            self._avanza()
            nome = token_nome.valore
            tipo = None
            predefinito = None
            if self._accetta(":"):
                tipo = self._tipo()
            if self._accetta("="):
                predefinito = self._espressione()
            elif self._accetta(":"):
                predefinito = self._espressione()
            parametri.append(
                ast.Parametro(posizione=posizione, nome=nome, tipo=tipo, predefinito=predefinito)
            )
            if not self._accetta(";"):
                break
        return parametri

    # ================================================================== componenti
    def _componente(self, pagina: bool) -> ast.Componente:
        posizione = self._pos()
        parola = "pagina" if pagina else "componente"
        self._attendi(parola)
        nome = self._nome(f"un nome di {parola}")
        componente = ast.Componente(posizione=posizione, nome=nome, è_pagina=pagina)

        def voce() -> None:
            if self._è("fili"):
                if componente.proprieta:
                    raise self._errore("TS-0307", "Le proprietà sono già state dichiarate.")
                self._avanza()
                componente.proprieta = self._parametri("una proprietà")
                self._fine_riga()
            elif self._è("filo"):
                componente.stato.append(self._filo())
            elif self._è("nodo"):
                componente.derivati.append(self._nodo())
            elif self._è("azione"):
                componente.azioni.append(self._azione())
            elif self._è("evento"):
                componente.eventi.append(self._evento())
            elif self._è("nascita"):
                self._avanza()
                componente.nascita = self._blocco_istruzioni("nascita")
            elif self._è("morte"):
                self._avanza()
                componente.morte = self._blocco_istruzioni("morte")
            elif self._è("stile"):
                componente.stile = self._stile()
            elif self._è("tessuto"):
                componente.tessuto = self._tessuto()
            else:
                raise self._errore(
                    "TS-0208",
                    f"Voce non riconosciuta in {parola} {nome}: «{self._descrizione_corrente()}».",
                    suggerimento=(
                        "Sono ammessi: fili, filo, nodo, azione, evento, nascita, morte, stile, "
                        "tessuto."
                    ),
                )

        self._blocco_generico(voce, f"{parola} {nome}")
        self._chiusura_opzionale(parola, nome)
        return componente

    def _filo(self) -> ast.DichiarazioneFilo:
        posizione = self._pos()
        self._attendi("filo")
        nome = self._nome("un nome di filo")
        tipo = None
        valore = None
        fisso = False
        if self._accetta(":"):
            if self._corrente().tipo == NOME and not self._è("fisso"):
                tipo = self._tipo()
            if self._accetta("="):
                valore = self._espressione()
            elif self._accetta(":"):
                valore = self._espressione()
        if self._accetta("fisso"):
            fisso = True
        if self._accetta("="):
            valore = self._espressione()
        self._fine_riga()
        return ast.DichiarazioneFilo(
            posizione=posizione, nome=nome, tipo=tipo, valore=valore, fisso=fisso
        )

    def _nodo(self) -> ast.DichiarazioneNodo:
        posizione = self._pos()
        self._attendi("nodo")
        nome = self._nome("un nome di nodo")
        tipo = None
        if self._accetta(":"):
            tipo = self._tipo()
        self._fine_riga()
        if not self._è_tipo(INDENTA):
            raise self._errore("TS-0204", f"Il nodo «{nome}» deve avere un corpo rientrato.")
        self._avanza()
        self._salta_fini_riga()
        self._attendi("intreccia", "Un nodo deve iniziare il corpo con «intreccia».")
        espressione = self._espressione()
        self._fine_riga()
        while self._è_tipo(FINE_RIGA):
            self._avanza()
        if not self._è_tipo(DEDENTA):
            raise self._errore("TS-0204", "Il corpo del nodo contiene più di un'espressione.")
        self._avanza()
        return ast.DichiarazioneNodo(
            posizione=posizione, nome=nome, tipo=tipo, espressione=espressione
        )

    def _evento(self) -> ast.DichiarazioneEvento:
        posizione = self._pos()
        self._attendi("evento")
        nome = self._nome_attributo()
        tipo = None
        if self._accetta(":"):
            tipo = self._tipo()
        self._fine_riga()
        return ast.DichiarazioneEvento(posizione=posizione, nome=nome, tipo=tipo)

    def _azione(self) -> ast.Azione:
        posizione = self._pos()
        self._attendi("azione")
        nome = self._nome_attributo()
        corpo = self._blocco_istruzioni(f"azione {nome}")
        return ast.Azione(posizione=posizione, nome=nome, corpo=corpo)

    # ================================================================== stile
    def _stile(self) -> ast.FoglioStile:
        self._attendi("stile")
        foglio = ast.FoglioStile(posizione=self._pos())

        def voce() -> None:
            if self._è("variabile"):
                posizione = self._pos()
                self._avanza()
                nome = self._nome("un nome di variabile")
                self._attendi(":")
                valore = self._valori_stile()
                self._fine_riga()
                foglio.variabili.append(ast.VariabileStile(posizione=posizione, nome=nome, valore=valore))
                return
            if self._è("animazione"):
                foglio.animazioni.append(self._animazione())
                return
            if self._è("quando") and self._media_o_stato():
                foglio.media.append(self._blocco_media())
                return
            foglio.regole.append(self._regola())

        self._blocco_generico(voce, "stile")
        return foglio

    def _media_o_stato(self) -> bool:
        # `quando larghezza <= 640` è una richiesta media; `quando sopravvolto` è uno stato
        successivo = self._sbircia()
        return successivo.tipo == NOME and successivo.valore in ("larghezza", "altezza")

    def _blocco_media(self) -> ast.BloccoMedia:
        posizione = self._pos()
        self._attendi("quando")
        parti: list[str] = []
        while not self._è_tipo(FINE_RIGA):
            token = self._avanza()
            parti.append(str(token.valore))
        condizione = " ".join(parti)
        regole: list[ast.RegolaStile] = []

        def voce() -> None:
            regole.append(self._regola())

        self._blocco_generico(voce, "richiesta media")
        return ast.BloccoMedia(posizione=posizione, condizione=condizione, regole=regole)

    def _selettore(self) -> str:
        inizio = self._pos()
        while not self._è_tipo(FINE_RIGA) and not self._è_tipo(FINE_FILE):
            self._avanza()
        riga = self.righe.get(inizio.riga, "")
        testo = riga[inizio.colonna - 1 :].strip() if riga else ""
        if not testo:
            raise self._errore("TS-0603", "Atteso un selettore di stile.")
        return testo

    def _regola(self, media: Optional[str] = None) -> ast.RegolaStile:
        posizione = self._pos()
        selettore = self._selettore()
        dichiarazioni: list[ast.DichiarazioneStile] = []
        stati: list[ast.StatoStile] = []

        def voce() -> None:
            if self._è("quando"):
                stato_pos = self._pos()
                self._avanza()
                nome = self._nome("uno stato di stile")
                if nome not in _STATI_STILE:
                    raise self._errore(
                        "TS-0602",
                        f"Stato di stile sconosciuto: «{nome}».",
                        stato_pos,
                        "Stati ammessi: sopravvolto, fuoco, premuto, disabilitato, selezionato, errore, primo, ultimo.",
                    )
                dichiarazioni_stato: list[ast.DichiarazioneStile] = []

                def voce_stato() -> None:
                    dichiarazioni_stato.append(self._dichiarazione_stile())

                self._blocco_generico(voce_stato, f"stato {nome}")
                stati.append(ast.StatoStile(posizione=stato_pos, nome=nome, dichiarazioni=dichiarazioni_stato))
                return
            dichiarazioni.append(self._dichiarazione_stile())

        self._blocco_generico(voce, f"regola {selettore}")
        return ast.RegolaStile(
            posizione=posizione,
            selettore=selettore,
            dichiarazioni=dichiarazioni,
            stati=stati,
            media=media,
        )

    def _dichiarazione_stile(self) -> ast.DichiarazioneStile:
        posizione = self._pos()
        nome = self._nome_attributo()
        self._attendi(":")
        valori = self._valori_stile()
        self._fine_riga()
        return ast.DichiarazioneStile(posizione=posizione, proprieta=nome, valori=valori)

    def _animazione(self) -> ast.Animazione:
        posizione = self._pos()
        self._attendi("animazione")
        nome = self._nome("un nome di animazione")
        fotogrammi: list[ast.Fotogramma] = []

        def voce() -> None:
            fotogramma_pos = self._pos()
            etichetta = self._nome("un fotogramma")
            if etichetta not in ("da", "a", "inizio", "fine") and not etichetta.endswith("%"):
                raise self._errore(
                    "TS-0605",
                    f"Fotogramma non valido: «{etichetta}».",
                    fotogramma_pos,
                    "Usare «da», «a» oppure una percentuale.",
                )
            dichiarazioni: list[ast.DichiarazioneStile] = []

            def voce_fotogramma() -> None:
                dichiarazioni.append(self._dichiarazione_stile())

            self._blocco_generico(voce_fotogramma, f"fotogramma {etichetta}")
            fotogrammi.append(ast.Fotogramma(posizione=fotogramma_pos, nome=etichetta, dichiarazioni=dichiarazioni))

        self._blocco_generico(voce, f"animazione {nome}")
        return ast.Animazione(posizione=posizione, nome=nome, fotogrammi=fotogrammi)

    # ================================================================== interfaccia
    def _tessuto(self) -> list[ast.NodoInterfaccia]:
        self._attendi("tessuto")
        voci: list[ast.NodoInterfaccia] = []

        def voce() -> None:
            voci.append(self._voce_interfaccia())

        self._blocco_generico(voce, "tessuto")
        return voci

    def _voce_interfaccia(self) -> ast.NodoInterfaccia:
        posizione = self._pos()
        if self._è("se"):
            self._avanza()
            condizione = self._espressione()
            corpo = self._blocco_interfaccia("se")
            altrimenti: list[ast.NodoInterfaccia] = []
            if self._è("altrimenti"):
                altrimenti = self._altrimenti_interfaccia()
            nodo = ast.SeUI(posizione=posizione, condizione=condizione, corpo=corpo, altrimenti=altrimenti)
            return nodo
        if self._è("per"):
            self._avanza()
            nome = self._nome("un nome di elemento")
            self._attendi("in", "Atteso «in» dopo il nome dell'elemento.")
            iterabile = self._espressione(stop={"chiave"})
            chiave = None
            if self._è("chiave"):
                self._avanza()
                self._attendi(":")
                chiave = self._espressione()
            corpo = self._blocco_interfaccia("per")
            vuoto: list[ast.NodoInterfaccia] = []
            if self._è("vuoto"):
                self._avanza()
                vuoto = self._blocco_interfaccia("vuoto")
            return ast.PerUI(
                posizione=posizione, nome=nome, iterabile=iterabile, chiave=chiave, corpo=corpo, vuoto=vuoto
            )
        if self._è("scegli"):
            return self._scegli_interfaccia()
        if self._è("incavo"):
            self._avanza()
            nome_incavo = "predefinito"
            if self._corrente().tipo == NOME and self._sbircia().tipo == OPERATORE and self._sbircia().valore == ":":
                chiave = self._avanza().valore
                self._attendi(":")
                if chiave != "nome":
                    raise self._errore("TS-0209", "L'incavo accetta solo l'attributo «nome».")
                valore = self._espressione()
                if isinstance(valore, ast.TestoInterpolato):
                    nome_incavo = "".join(p for p in valore.parti if isinstance(p, str))
            self._fine_riga()
            figli: list[ast.NodoInterfaccia] = []
            if self._è_tipo(INDENTA):
                self._avanza()
                self._salta_fini_riga()
                while not self._è_tipo(DEDENTA) and not self._è_tipo(FINE_FILE):
                    figli.append(self._voce_interfaccia())
                    self._salta_fini_riga()
                self._avanza()
            return ast.Incavo(posizione=posizione, nome=nome_incavo, figli=figli)
        if self._è("dinamico"):
            self._avanza()
            attributi = self._attributi()
            componente = None
            dati = None
            for attributo in attributi:
                if attributo.nome == "componente":
                    componente = attributo.valore
                elif attributo.nome in ("dati", "proprieta", "proprietà"):
                    dati = attributo.valore
                else:
                    raise self._errore(
                        "TS-0209",
                        f"Attributo non ammesso in «dinamico»: «{attributo.nome}».",
                        attributo.posizione,
                    )
            self._fine_riga()
            return ast.Dinamico(posizione=posizione, componente=componente, dati=dati)
        # elemento o componente (eventualmente qualificato: alias.Nome)
        nome = self._nome("il nome di un elemento")
        while self._è_tipo(OPERATORE) and self._corrente().valore == ".":
            self._avanza()
            nome += "." + self._nome("il nome del componente importato")
        if self._corrente().tipo == TESTO:
            # scorciatoia: `testo «ciao»` equivale a `testo contenuto: «ciao»`
            token_testo = self._avanza()
            attributi = [
                ast.Attributo(
                    posizione=token_testo.posizione,
                    nome="contenuto",
                    valore=self._testo_interpolato(token_testo),
                )
            ]
        else:
            attributi = self._attributi()
        self._fine_riga()
        figli: list[ast.NodoInterfaccia] = []
        if self._è_tipo(INDENTA):
            self._avanza()
            self._salta_fini_riga()
            while not self._è_tipo(DEDENTA) and not self._è_tipo(FINE_FILE):
                figli.append(self._voce_interfaccia())
                self._salta_fini_riga()
            if not self._è_tipo(DEDENTA):
                raise self._errore("TS-0204", f"Il contenuto di «{nome}» non è stato chiuso.")
            self._avanza()
        return ast.Elemento(posizione=posizione, nome=nome, attributi=attributi, figli=figli)

    def _attributi(self) -> list[ast.Attributo]:
        attributi: list[ast.Attributo] = []
        while not self._è_tipo(FINE_RIGA) and not self._è_tipo(FINE_FILE):
            posizione = self._pos()
            nome = self._nome_attributo()
            self._attendi(":", f"Atteso «:» dopo l'attributo «{nome}».")
            valore = self._espressione(stop={";"})
            attributi.append(ast.Attributo(posizione=posizione, nome=nome, valore=valore))
            if self._accetta(";"):
                continue
            # gli attributi possono essere separati anche da uno spazio: `spazio: 12 allinea: centro`
            if (
                self._corrente().tipo == NOME
                and self._sbircia().tipo == OPERATORE
                and self._sbircia().valore == ":"
            ):
                continue
            break
        return attributi

    def _blocco_interfaccia(self, cosa: str) -> list[ast.NodoInterfaccia]:
        voci: list[ast.NodoInterfaccia] = []

        def voce() -> None:
            voci.append(self._voce_interfaccia())

        self._blocco_generico(voce, cosa)
        return voci

    def _altrimenti_interfaccia(self) -> list[ast.NodoInterfaccia]:
        self._attendi("altrimenti")
        if self._è("se"):
            posizione = self._pos()
            self._avanza()
            condizione = self._espressione()
            corpo = self._blocco_interfaccia("altrimenti se")
            altrimenti: list[ast.NodoInterfaccia] = []
            if self._è("altrimenti"):
                altrimenti = self._altrimenti_interfaccia()
            return [
                ast.SeUI(
                    posizione=posizione,
                    condizione=condizione,
                    corpo=corpo,
                    altrimenti=altrimenti,
                )
            ]
        return self._blocco_interfaccia("altrimenti")

    def _scegli_interfaccia(self) -> ast.ScegliUI:
        posizione = self._pos()
        self._attendi("scegli")
        soggetto = self._espressione()
        casi: list[ast.CasoUI] = []
        altrimenti: list[ast.NodoInterfaccia] = []
        self._fine_riga()
        if not self._è_tipo(INDENTA):
            raise self._errore("TS-0204", "Il blocco «scegli» deve essere rientrato.")
        self._avanza()
        self._salta_fini_riga()
        while not self._è_tipo(DEDENTA) and not self._è_tipo(FINE_FILE):
            if self._è("caso"):
                caso_pos = self._pos()
                self._avanza()
                valori = [self._espressione(stop={";"})]
                while self._accetta(";"):
                    valori.append(self._espressione(stop={";"}))
                corpo = self._blocco_interfaccia("caso")
                casi.append(ast.CasoUI(posizione=caso_pos, valori=valori, corpo=corpo))
            elif self._è("altrimenti"):
                self._avanza()
                altrimenti = self._blocco_interfaccia("altrimenti")
            else:
                raise self._errore("TS-0208", "In «scegli» sono ammessi solo «caso» e «altrimenti».")
            self._salta_fini_riga()
        self._avanza()
        return ast.ScegliUI(posizione=posizione, soggetto=soggetto, casi=casi, altrimenti=altrimenti)

    # ================================================================== istruzioni
    def _blocco_istruzioni(self, cosa: str) -> list[ast.NodoTessuto]:
        voci: list[ast.NodoTessuto] = []

        def voce() -> None:
            voci.append(self._istruzione())

        self._blocco_generico(voce, cosa)
        return voci

    def _istruzione(self) -> ast.NodoTessuto:
        posizione = self._pos()
        if self._è("aggiorna"):
            self._avanza()
            bersaglio = self._espressione(stop={"con", "="})
            if not (self._accetta("con") or self._accetta("=")):
                raise self._errore("TS-0201", "Atteso «con» o «=» dopo il bersaglio di «aggiorna».")
            espressione = self._espressione()
            self._fine_riga()
            return ast.Aggiorna(posizione=posizione, bersaglio=bersaglio, espressione=espressione)
        if self._è("filo"):
            return self._filo_locale()
        if self._è("se"):
            self._avanza()
            condizione = self._espressione()
            corpo = self._blocco_istruzioni("se")
            altrimenti: list[ast.NodoTessuto] = []
            if self._è("altrimenti"):
                altrimenti = self._altrimenti_istruzioni()
            return ast.Se(posizione=posizione, condizione=condizione, corpo=corpo, altrimenti=altrimenti)
        if self._è("per"):
            self._avanza()
            nome = self._nome("un nome di elemento")
            self._attendi("in")
            iterabile = self._espressione()
            corpo = self._blocco_istruzioni("per")
            return ast.PerOgni(posizione=posizione, nome=nome, iterabile=iterabile, corpo=corpo)
        if self._è("ripeti"):
            self._avanza()
            volte = self._espressione(stop={"volte"})
            self._attendi("volte")
            corpo = self._blocco_istruzioni("ripeti")
            return ast.Ripeti(posizione=posizione, volte=volte, corpo=corpo)
        if self._è("mentre"):
            self._avanza()
            condizione = self._espressione()
            corpo = self._blocco_istruzioni("mentre")
            return ast.Mentre(posizione=posizione, condizione=condizione, corpo=corpo)
        if self._è("scegli"):
            return self._scegli_istruzioni()
        if self._è("prova"):
            self._avanza()
            corpo = self._blocco_istruzioni("prova")
            nome_errore = "problema"
            riprendi: list[ast.NodoTessuto] = []
            finalmente: list[ast.NodoTessuto] = []
            if self._è("riprendi"):
                self._avanza()
                if self._corrente().tipo == NOME and not self._è_tipo(FINE_RIGA):
                    nome_errore = self._nome("un nome di errore")
                riprendi = self._blocco_istruzioni("riprendi")
            if self._è("finalmente"):
                self._avanza()
                finalmente = self._blocco_istruzioni("finalmente")
            return ast.Prova(
                posizione=posizione,
                corpo=corpo,
                nome_errore=nome_errore,
                riprendi=riprendi,
                finalmente=finalmente,
            )
        if self._è("lancia"):
            self._avanza()
            espressione = self._espressione()
            self._fine_riga()
            return ast.Lancia(posizione=posizione, espressione=espressione)
        if self._è("emetti"):
            self._avanza()
            nome = self._nome_attributo()
            espressione = None
            if self._accetta("con"):
                espressione = self._espressione()
            self._fine_riga()
            return ast.Emetti(posizione=posizione, nome=nome, espressione=espressione)
        if self._è("naviga"):
            self._avanza()
            espressione = self._espressione()
            self._fine_riga()
            return ast.Naviga(posizione=posizione, espressione=espressione)
        if self._è("restituisci"):
            self._avanza()
            espressione = None
            if not self._è_tipo(FINE_RIGA):
                espressione = self._espressione()
            self._fine_riga()
            return ast.Restituisci(posizione=posizione, espressione=espressione)
        if self._è("ferma"):
            self._avanza()
            self._fine_riga()
            return ast.Ferma(posizione=posizione)
        if self._è("continua"):
            self._avanza()
            self._fine_riga()
            return ast.Continua(posizione=posizione)
        if self._è("esegui"):
            self._avanza()
            espressione = self._espressione()
            self._fine_riga()
            return ast.EspressioneIstruzione(posizione=posizione, espressione=espressione, esegui=True)
        espressione = self._espressione()
        self._fine_riga()
        return ast.EspressioneIstruzione(posizione=posizione, espressione=espressione)

    def _filo_locale(self) -> ast.DichiarazioneLocale:
        posizione = self._pos()
        self._attendi("filo")
        nome = self._nome("un nome di variabile")
        tipo = None
        valore = None
        fisso = False
        if self._accetta(":"):
            tipo = self._tipo()
        if self._accetta("="):
            valore = self._espressione()
        elif self._accetta(":"):
            valore = self._espressione()
        if self._accetta("fisso"):
            fisso = True
        if valore is None:
            raise self._errore("TS-0201", "Una variabile locale richiede un valore iniziale.")
        self._fine_riga()
        return ast.DichiarazioneLocale(
            posizione=posizione, nome=nome, tipo=tipo, valore=valore, fisso=fisso
        )

    def _altrimenti_istruzioni(self) -> list[ast.NodoTessuto]:
        self._attendi("altrimenti")
        if self._è("se"):
            posizione = self._pos()
            self._avanza()
            condizione = self._espressione()
            corpo = self._blocco_istruzioni("altrimenti se")
            altrimenti: list[ast.NodoTessuto] = []
            if self._è("altrimenti"):
                altrimenti = self._altrimenti_istruzioni()
            return [ast.Se(posizione=posizione, condizione=condizione, corpo=corpo, altrimenti=altrimenti)]
        return self._blocco_istruzioni("altrimenti")

    def _scegli_istruzioni(self) -> ast.Scegli:
        posizione = self._pos()
        self._attendi("scegli")
        soggetto = self._espressione()
        rami: list[ast.RamoScegli] = []
        altrimenti: list[ast.NodoTessuto] = []
        self._fine_riga()
        if not self._è_tipo(INDENTA):
            raise self._errore("TS-0204", "Il blocco «scegli» deve essere rientrato.")
        self._avanza()
        self._salta_fini_riga()
        while not self._è_tipo(DEDENTA) and not self._è_tipo(FINE_FILE):
            if self._è("caso"):
                caso_pos = self._pos()
                self._avanza()
                valori = [self._espressione(stop={";"})]
                while self._accetta(";"):
                    valori.append(self._espressione(stop={";"}))
                corpo = self._blocco_istruzioni("caso")
                rami.append(ast.RamoScegli(posizione=caso_pos, valori=valori, corpo=corpo))
            elif self._è("altrimenti"):
                self._avanza()
                altrimenti = self._blocco_istruzioni("altrimenti")
            else:
                raise self._errore("TS-0208", "In «scegli» sono ammessi solo «caso» e «altrimenti».")
            self._salta_fini_riga()
        self._avanza()
        return ast.Scegli(posizione=posizione, soggetto=soggetto, rami=rami, altrimenti=altrimenti)

    # ================================================================== applicazione
    def _applicazione(self) -> ast.Applicazione:
        posizione = self._pos()
        self._attendi("applicazione")
        nome = self._nome("un nome di applicazione")
        app = ast.Applicazione(posizione=posizione, nome=nome)

        def voce() -> None:
            pos = self._pos()
            if self._è("titolo"):
                self._avanza()
                self._attendi(":")
                valore = self._espressione()
                if isinstance(valore, ast.TestoInterpolato):
                    app.titolo = "".join(p for p in valore.parti if isinstance(p, str))
                self._fine_riga()
                return
            if self._è("tema"):
                self._avanza()
                if self._è("predefinito"):
                    self._avanza()
                self._attendi(":")
                valore = self._espressione()
                if isinstance(valore, ast.TestoInterpolato):
                    app.tema_predefinito = "".join(p for p in valore.parti if isinstance(p, str))
                self._fine_riga()
                return
            if self._è("avvio"):
                self._avanza()
                self._attendi(":")
                valore = self._espressione()
                if isinstance(valore, ast.TestoInterpolato):
                    app.avvio = "".join(p for p in valore.parti if isinstance(p, str))
                self._fine_riga()
                return
            if self._è("percorso"):
                self._avanza()
                percorso = self._espressione(stop={"pagina", "quando"})
                self._attendi("pagina")
                pagina = self._nome_qualificato("un nome di pagina")
                guardia = None
                if self._accetta("quando"):
                    guardia = self._espressione()
                self._fine_riga()
                app.percorsi.append(
                    ast.Percorso(posizione=pos, percorso=percorso, pagina=pagina, guardia=guardia)
                )
                return
            if self._è("altrimenti"):
                self._avanza()
                self._attendi("pagina")
                app.altrimenti = self._nome_qualificato("un nome di pagina")
                self._fine_riga()
                return
            raise self._errore(
                "TS-0208",
                f"Voce non riconosciuta in applicazione: «{self._descrizione_corrente()}».",
                suggerimento="Sono ammessi: titolo, tema, avvio, percorso, altrimenti.",
            )

        self._blocco_generico(voce, f"applicazione {nome}")
        self._chiusura_opzionale("applicazione", nome)
        return app

    # ================================================================== espressioni
    def _espressione(self, min_precedenza: int = 0, stop: Optional[set[str]] = None) -> ast.NodoTessuto:
        stop = stop or set()
        sinistra = self._unaria(stop)
        while True:
            token = self._corrente()
            if token.tipo == FINE_RIGA or token.tipo in (DEDENTA, INDENTA, FINE_FILE):
                break
            if token.tipo == NOME and token.valore in stop and not token.fuggito:
                break
            if token.tipo == OPERATORE and token.valore in stop:
                break
            operatore = str(token.valore)
            if token.tipo == NOME and operatore not in _BINARI:
                break
            if token.tipo == OPERATORE and operatore not in _BINARI:
                break
            if operatore not in _BINARI:
                break
            precedenza, destra = _BINARI[operatore]
            if precedenza < min_precedenza:
                break
            self._avanza()
            successiva = precedenza if destra else precedenza + 1
            destro = self._espressione(successiva, stop)
            sinistra = ast.Binaria(
                posizione=token.posizione, operatore=operatore, sinistra=sinistra, destra=destro
            )
        return sinistra

    def _unaria(self, stop: set[str]) -> ast.NodoTessuto:
        token = self._corrente()
        if token.tipo == NOME and token.valore in ("non", "not") and not token.fuggito:
            self._avanza()
            return ast.Unaria(
                posizione=token.posizione, operatore="non", operando=self._unaria(stop)
            )
        if token.tipo == OPERATORE and token.valore in ("-", "−", "+"):
            self._avanza()
            return ast.Unaria(
                posizione=token.posizione, operatore=str(token.valore), operando=self._unaria(stop)
            )
        return self._postfissa(stop)

    def _postfissa(self, stop: set[str]) -> ast.NodoTessuto:
        espressione = self._primaria(stop)
        while True:
            token = self._corrente()
            if token.tipo != OPERATORE:
                break
            if token.valore == ".":
                self._avanza()
                nome = self._nome_attributo()
                espressione = ast.Accesso(posizione=token.posizione, oggetto=espressione, nome=nome)
                continue
            if token.valore == "?.":
                self._avanza()
                nome = self._nome_attributo()
                espressione = ast.Accesso(
                    posizione=token.posizione, oggetto=espressione, nome=nome, facoltativo=True
                )
                continue
            if token.valore == "[":
                self._avanza()
                indice = self._espressione(stop={"]"})
                self._attendi("]")
                espressione = ast.Indice(posizione=token.posizione, oggetto=espressione, indice=indice)
                continue
            if token.valore == "(":
                espressione = self._chiamata(espressione, token.posizione)
                continue
            break
        return espressione

    def _chiamata(self, funzione: ast.NodoTessuto, posizione: Posizione) -> ast.Chiamata:
        self._attendi("(")
        argomenti: list[ast.Argomento] = []
        while not (self._è_tipo(OPERATORE) and self._corrente().valore == ")"):
            arg_pos = self._pos()
            nome = None
            if (
                self._corrente().tipo == NOME
                and self._sbircia().tipo == OPERATORE
                and self._sbircia().valore == ":"
            ):
                nome = self._avanza().valore
                self._avanza()
            valore = self._espressione(stop={";", ")"})
            argomenti.append(ast.Argomento(posizione=arg_pos, nome=nome, valore=valore))
            if not self._accetta(";"):
                break
        self._attendi(")")
        return ast.Chiamata(posizione=posizione, funzione=funzione, argomenti=argomenti)

    def _primaria(self, stop: set[str]) -> ast.NodoTessuto:
        token = self._corrente()
        if token.tipo in (INTERO, DECIMALE, REALE):
            self._avanza()
            tipo = {INTERO: "intero", DECIMALE: "decimale", REALE: "reale"}[token.tipo]
            return ast.Letterale(posizione=token.posizione, valore=token.valore, tipo=tipo)
        if token.tipo == TESTO:
            self._avanza()
            return self._testo_interpolato(token)
        if token.tipo == NOME:
            valore = token.valore
            if valore == "vero" and not token.fuggito:
                self._avanza()
                return ast.Letterale(posizione=token.posizione, valore=True, tipo="logico")
            if valore == "falso" and not token.fuggito:
                self._avanza()
                return ast.Letterale(posizione=token.posizione, valore=False, tipo="logico")
            if valore == "nullo" and not token.fuggito:
                self._avanza()
                return ast.Letterale(posizione=token.posizione, valore=None, tipo="nullo")
            if valore == "se" and not token.fuggito:
                return self._condizionale_espressione()
            if valore == "con" and not token.fuggito:
                return self._lambda()
            if valore == "esegui" and not token.fuggito:
                self._avanza()
                return self._espressione(stop=stop)
            self._avanza()
            return ast.Riferimento(posizione=token.posizione, nome=valore, fuggito=token.fuggito)
        if token.tipo == OPERATORE and token.valore == "(":
            self._avanza()
            if self._accetta(")"):
                return ast.RecordEspressione(posizione=token.posizione)
            # record `(nome: expr; …)` oppure espressione fra parentesi
            if (
                self._corrente().tipo == NOME
                and self._sbircia().tipo == OPERATORE
                and self._sbircia().valore == ":"
            ):
                voci: list[tuple[str, ast.NodoTessuto]] = []
                while not (self._è_tipo(OPERATORE) and self._corrente().valore == ")"):
                    nome = self._nome_attributo()
                    self._attendi(":")
                    valore = self._espressione(stop={";", ")"})
                    voci.append((nome, valore))
                    if not self._accetta(";"):
                        break
                self._attendi(")")
                return ast.RecordEspressione(posizione=token.posizione, voci=voci)
            espressione = self._espressione(stop={")"})
            self._attendi(")")
            return espressione
        if token.tipo == OPERATORE and token.valore == "[":
            self._avanza()
            elementi: list[ast.NodoTessuto] = []
            while not (self._è_tipo(OPERATORE) and self._corrente().valore == "]"):
                elementi.append(self._espressione(stop={";", "]"}))
                if not self._accetta(";"):
                    break
            self._attendi("]")
            return ast.ListaEspressione(posizione=token.posizione, elementi=elementi)
        if token.tipo == OPERATORE and token.valore == "{":
            self._avanza()
            voci_map: list[tuple[ast.NodoTessuto, ast.NodoTessuto]] = []
            while not (self._è_tipo(OPERATORE) and self._corrente().valore == "}"):
                chiave = self._espressione(stop={":"})
                self._attendi(":")
                valore = self._espressione(stop={";", "}"})
                voci_map.append((chiave, valore))
                if not self._accetta(";"):
                    break
            self._attendi("}")
            return ast.MappaEspressione(posizione=token.posizione, voci=voci_map)
        if token.tipo == FINE_RIGA or token.tipo in (DEDENTA, FINE_FILE):
            raise self._errore("TS-0203", "Attesa un'espressione, trovata la fine della riga.")
        raise self._errore(
            "TS-0201",
            f"Atteso un'espressione, trovato «{self._descrizione_corrente()}».",
        )

    def _condizionale_espressione(self) -> ast.NodoTessuto:
        posizione = self._pos()
        self._attendi("se")
        condizione = self._espressione(stop={"allora"})
        self._attendi("allora", "Atteso «allora» nell'espressione condizionale.")
        allora = self._espressione(stop={"altrimenti"})
        self._attendi("altrimenti", "Atteso «altrimenti» nell'espressione condizionale.")
        altrimenti = self._espressione()
        return ast.Selezione(
            posizione=posizione, condizione=condizione, allora=allora, altrimenti=altrimenti
        )

    def _lambda(self) -> ast.Lambda:
        posizione = self._pos()
        self._attendi("con")
        parametri: list[str] = []
        while not (self._corrente().tipo == OPERATORE and self._corrente().valore == "→"):
            parametri.append(self._nome("un parametro"))
            if not self._accetta(";"):
                break
        self._attendi("→", "Atteso «→» dopo i parametri della funzione anonima.")
        corpo = self._espressione()
        return ast.Lambda(posizione=posizione, parametri=parametri, corpo=corpo)

    def _testo_interpolato(self, token: Token) -> ast.TestoInterpolato:
        parti: list[Any] = []
        for parte in token.parti:
            if isinstance(parte, str):
                parti.append(parte)
                continue
            if isinstance(parte, tuple) and parte[0] == "interpolazione":
                _, sorgente, riga, colonna, livello = parte
                if not sorgente.strip():
                    raise errore(
                        "TS-0105",
                        "Interpolazione vuota: manca l'espressione.",
                        Posizione(riga, colonna, self.nome_file),
                    )
                sotto = AnalizzatoreTessuto(sorgente, self.nome_file)
                # riallinea le posizioni del sotto-sorgente alla posizione reale
                for t in sotto.token:
                    p = t.posizione
                    t.posizione = Posizione(
                        p.riga + riga - 1,
                        p.colonna + (colonna - 1 if p.riga == 1 else 0),
                        self.nome_file,
                    )
                sotto.indice = 0
                sotto._salta_fini_riga()
                espressione = sotto._espressione()
                sotto._salta_fini_riga()
                if not sotto._è_tipo(FINE_FILE):
                    raise sotto._errore(
                        "TS-0201",
                        "L'interpolazione contiene espressioni non valide.",
                    )
                parti.append(espressione)
                continue
            parti.append(str(parte))
        return ast.TestoInterpolato(posizione=token.posizione, parti=parti)


def analizza_sorgente(sorgente: str, nome_file: str = "<tessuto>") -> ast.Modulo:
    """Analizza un sorgente Tessuto completo e restituisce il modulo."""
    return AnalizzatoreTessuto(sorgente, nome_file).analizza()


def analizza_file(percorso: str) -> ast.Modulo:
    with open(percorso, encoding="utf-8") as file:
        sorgente = file.read()
    return analizza_sorgente(sorgente, percorso)

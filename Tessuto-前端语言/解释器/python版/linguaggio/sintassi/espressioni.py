"""Analisi sintattica delle espressioni di Trama.

Discesa ricorsiva con livelli di precedenza (specifica art. 8.1). Ogni funzione pubblica
restituisce un nodo dell'albero. Le espressioni non consumano la fine della riga: la gestione
delle righe logiche resta al parser delle dichiarazioni.
"""

from __future__ import annotations

from ..diagnostica.errori import Posizione, errore
from ..lessico.simboli import (
    DECIMALE,
    INDENTAZIONE,
    FINE_FILE,
    FINE_RIGA,
    IDENTIFICATORE,
    INTERO,
    OPERATORE,
    PAROLA,
    REALE,
    TESTO,
    Token,
)
from ..lessico.parole import UNITA_DURATA
from ..rappresentazione.nodi import (
    Accesso,
    AccessoIndice,
    Argomento,
    Binaria,
    Chiamata,
    Collezione,
    Condizionale,
    CorpoCollezione,
    InsiemeEspressione,
    IntervalloEspressione,
    Letterale,
    ListaEspressione,
    MappaEspressione,
    NodoAST,
    RamoCondizionale,
    RamoScelta,
    Riferimento,
    SceltaEspressione,
    EseguiEspressione,
    TestoLetterale,
    Trasformazione,
    TuplaEspressione,
    Unaria,
    VoceMappa,
)

#: Operatori di confronto e loro significato canonico.
_CONFRONTI = {
    "<": "<",
    "≤": "<=",
    "<=": "<=",
    ">": ">",
    "≥": ">=",
    ">=": ">=",
}

_UGUAGLIANZE = {"=": "=", "≠": "≠", "<>": "≠", "==": "=", "!=": "≠"}

#: `·` è l'operatore di intreccio (concatenazione con conversione a testo), non un prodotto.
_SOMME = {"+": "+", "-": "-", "−": "-", "·": "·"}

_PRODOTTI = {"*": "*", "×": "*", "/": "/", "÷": "/", "//": "//", "%": "%"}


def valore_testo(token: Token) -> TestoLetterale:
    """Costruisce un TestoLetterale da un token TESTO, con le interpolazioni analizzate."""
    parti: list[object] = []
    for parte in token.valore:
        if parte.genere == "letterale":
            parti.append(parte.valore)
        else:
            parti.append(_analizza_interpolazione(parte.valore, parte.posizione))
    return TestoLetterale(posizione=token.posizione, parti=parti)


def _analizza_interpolazione(token: list[Token], posizione: Posizione) -> NodoAST:
    """Analizza i token di un'interpolazione come espressione."""
    from .lettore import Lettore
    from ..rappresentazione.posizioni import MappaSorgente

    # rimuove le fini riga ma conserva FINE_FILE: senza il marcatore di fine il lettore
    # resterebbe sull'ultimo token e segnalerebbe un «elemento inatteso»
    utili = [t for t in token if t.genere != "fine_riga"]
    if not utili or utili[-1].genere != FINE_FILE:
        ultimo = utili[-1].posizione if utili else posizione
        utili.append(Token(FINE_FILE, "", ultimo, 0))
    mappa = MappaSorgente("<interpolazione>", "")
    lettore = Lettore(utili, mappa)
    from .espressioni import AnalizzatoreEspressioni

    analizzatore = AnalizzatoreEspressioni(lettore)
    espressione = analizzatore.espressione()
    if not lettore.è_fine():
        t = lettore.corrente()
        raise errore(
            "TR-0108",
            f"L'interpolazione contiene un elemento inatteso: «{t.nome()}».",
            posizione,
            "Ogni interpolazione deve contenere una sola espressione.",
        )
    return espressione


class AnalizzatoreEspressioni:
    """Parser di espressioni secondo la tabella di precedenza della specifica."""

    def __init__(self, lettore) -> None:
        self.lettore = lettore
        #: Livello di indentazione della riga che contiene l'espressione. Serve alle
        #: costruzioni che possono chiudersi con «chiudi» su una riga meno rientrata.
        self.livello_base = 0
        #: quando False, «→» non viene consumato come trasformazione (firme dei motivi)
        self.consenti_trasformazione = True

    def _consume_dedent_fino_a_base(self) -> bool:
        """Consuma le dedentazioni del blocco dell'espressione, se seguono un «chiudi».

        Serve a riconoscere `chiudi scelta` / `chiudi trama` che si trovano al livello della
        riga dell'espressione e non al livello del corpo appena concluso.
        """
        lettore = self.lettore
        indice = lettore.indice
        while lettore.token[indice].genere == "dedentazione" and lettore.token[indice].livello >= self.livello_base:
            indice += 1
        successivo = lettore.token[indice]
        if successivo.genere == "parola" and successivo.valore == "chiudi":
            lettore.indice = indice
            return True
        return False

    # ------------------------------------------------------------------ ingresso
    def espressione(self) -> NodoAST:
        return self.espressione_trasformazione()

    # ------------------------------------------------------------------ livelli
    def espressione_trasformazione(self) -> NodoAST:
        nodo = self.espressione_o()
        while self.consenti_trasformazione and self.lettore.è_operatore("→"):
            posizione = self.lettore.avanza().posizione
            nome = self.lettore.consuma_identificatore("il nome del motivo dopo «→»")
            argomenti = self.argomenti_chiamata() if self.lettore.è_operatore("(") else []
            nodo = Trasformazione(
                posizione=posizione, valore=nodo, motivo=nome, argomenti=argomenti
            )
        return nodo

    def espressione_o(self) -> NodoAST:
        nodo = self.espressione_coalescenza()
        while self.lettore.è_parola("o"):
            posizione = self.lettore.avanza().posizione
            # il secondo operando è una coalescenza: «a o b ?? c» è «a o (b ?? c)»
            destra = self.espressione_coalescenza()
            nodo = Binaria(posizione=posizione, operatore="o", sinistra=nodo, destra=destra)
        return nodo

    def espressione_coalescenza(self) -> NodoAST:
        """`a ?? b` restituisce b se a è nullo; valutazione pigra di b."""
        nodo = self.espressione_e()
        if self.lettore.è_operatore("??"):
            posizione = self.lettore.avanza().posizione
            destra = self.espressione_coalescenza()
            nodo = Binaria(posizione=posizione, operatore="??", sinistra=nodo, destra=destra)
        return nodo

    def espressione_e(self) -> NodoAST:
        nodo = self.espressione_non()
        while self.lettore.è_parola("e"):
            posizione = self.lettore.avanza().posizione
            destra = self.espressione_non()
            nodo = Binaria(posizione=posizione, operatore="e", sinistra=nodo, destra=destra)
        return nodo

    def espressione_non(self) -> NodoAST:
        """«non» si applica all'intera uguaglianza: `non a = b` significa `non (a = b)`."""
        if self.lettore.è_parola("non"):
            posizione = self.lettore.avanza().posizione
            operando = self.espressione_non()
            return Unaria(posizione=posizione, operatore="non", operando=operando)
        return self.espressione_uguaglianza()

    def espressione_uguaglianza(self) -> NodoAST:
        nodo = self.espressione_confronto()
        while self.lettore.corrente().genere == OPERATORE and self.lettore.corrente().valore in _UGUAGLIANZE:
            token = self.lettore.avanza()
            operatore = _UGUAGLIANZE[token.valore]
            destra = self.espressione_confronto()
            nodo = Binaria(posizione=token.posizione, operatore=operatore, sinistra=nodo, destra=destra)
        return nodo

    def espressione_confronto(self) -> NodoAST:
        nodo = self.espressione_intervallo()
        while self.lettore.corrente().genere == OPERATORE and self.lettore.corrente().valore in _CONFRONTI:
            token = self.lettore.avanza()
            operatore = _CONFRONTI[token.valore]
            destra = self.espressione_intervallo()
            nodo = Binaria(posizione=token.posizione, operatore=operatore, sinistra=nodo, destra=destra)
        return nodo

    def espressione_intervallo(self) -> NodoAST:
        nodo = self.espressione_somma()
        if self.lettore.è_operatore("..", "..="):
            token = self.lettore.avanza()
            fine = self.espressione_somma()
            nodo = IntervalloEspressione(
                posizione=token.posizione,
                inizio=nodo,
                fine=fine,
                inclusivo=token.valore == "..=",
            )
        return nodo

    def espressione_somma(self) -> NodoAST:
        nodo = self.espressione_prodotto()
        while self.lettore.corrente().genere == OPERATORE and self.lettore.corrente().valore in _SOMME:
            token = self.lettore.avanza()
            destra = self.espressione_prodotto()
            nodo = Binaria(
                posizione=token.posizione,
                operatore=_SOMME[token.valore],
                sinistra=nodo,
                destra=destra,
            )
        return nodo

    def espressione_prodotto(self) -> NodoAST:
        nodo = self.espressione_potenza()
        while self.lettore.corrente().genere == OPERATORE and self.lettore.corrente().valore in _PRODOTTI:
            token = self.lettore.avanza()
            destra = self.espressione_potenza()
            nodo = Binaria(
                posizione=token.posizione,
                operatore=_PRODOTTI[token.valore],
                sinistra=nodo,
                destra=destra,
            )
        return nodo

    def espressione_potenza(self) -> NodoAST:
        nodo = self.espressione_unaria()
        if self.lettore.è_operatore("^"):
            token = self.lettore.avanza()
            destra = self.espressione_potenza()  # associativa a destra
            nodo = Binaria(posizione=token.posizione, operatore="^", sinistra=nodo, destra=destra)
        return nodo

    def espressione_unaria(self) -> NodoAST:
        if self.lettore.è_operatore("-", "−", "+"):
            token = self.lettore.avanza()
            operando = self.espressione_unaria()
            if token.valore == "+":
                return operando
            return Unaria(posizione=token.posizione, operatore="-", operando=operando)
        return self.espressione_postfissa()

    # ------------------------------------------------------------------ postfissi
    def espressione_postfissa(self) -> NodoAST:
        nodo = self.primario()
        while True:
            facoltativo = False
            if self.lettore.è_operatore("?."):
                facoltativo = True
            if facoltativo or self.lettore.è_operatore("."):
                posizione = self.lettore.avanza().posizione
                # dopo «.» può comparire anche una parola riservata usata come nome di membro
                # (per esempio «grafici.chiudi»)
                token_nome = self.lettore.corrente()
                if token_nome.genere not in (IDENTIFICATORE, PAROLA):
                    raise self.lettore.errore_atteso("il nome del campo dopo «.»")
                nome = self.lettore.avanza().valore
                if self.lettore.è_operatore("("):
                    argomenti = self.argomenti_chiamata()
                    nodo = Chiamata(
                        posizione=posizione,
                        funzione=Accesso(
                            posizione=posizione, oggetto=nodo, nome=nome, facoltativo=facoltativo
                        ),
                        argomenti=argomenti,
                    )
                else:
                    nodo = Accesso(
                        posizione=posizione, oggetto=nodo, nome=nome, facoltativo=facoltativo
                    )
                continue
            if self.lettore.è_operatore("["):
                posizione = self.lettore.avanza().posizione
                indice = None
                if not self.lettore.è_operatore("]"):
                    indice = self.espressione()
                self.lettore.consuma_operatore("]")
                nodo = AccessoIndice(posizione=posizione, oggetto=nodo, indice=indice)
                continue
            if self.lettore.è_operatore("("):
                # chiamata diretta: funzione nome(argomenti)
                posizione = self.lettore.corrente().posizione
                argomenti = self.argomenti_chiamata()
                nodo = Chiamata(posizione=posizione, funzione=nodo, argomenti=argomenti)
                continue
            break
        return nodo

    def argomenti_chiamata(self) -> list[Argomento]:
        self.lettore.consuma_operatore("(")
        argomenti: list[Argomento] = []
        while not self.lettore.è_operatore(")"):
            posizione = self.lettore.posizione()
            nome = None
            if self.lettore.è_identificatore() and self.lettore.scosta().genere == OPERATORE and self.lettore.scosta().valore == ":":
                nome = self.lettore.avanza().valore
                self.lettore.avanza()  # :
            valore = self.espressione()
            argomenti.append(Argomento(posizione=posizione, nome=nome, valore=valore))
            if self.lettore.è_operatore(";"):
                self.lettore.avanza()
                continue
            if self.lettore.è_operatore(","):
                # tolleranza: virgola tra argomenti solo se seguita da spazio e non da cifra
                self.lettore.avanza()
                continue
            break
        self.lettore.consuma_operatore(")", "la chiusura «)» degli argomenti")
        return argomenti

    # ------------------------------------------------------------------ primari
    def primario(self) -> NodoAST:
        lettore = self.lettore
        token = lettore.corrente()
        if token.genere == INTERO:
            lettore.avanza()
            return Letterale(posizione=token.posizione, valore=int(token.valore), tipo="intero")
        if token.genere == DECIMALE:
            lettore.avanza()
            return Letterale(posizione=token.posizione, valore=token.valore, tipo="decimale")
        if token.genere == REALE:
            lettore.avanza()
            return Letterale(posizione=token.posizione, valore=float(token.valore), tipo="reale")
        if token.genere == TESTO:
            lettore.avanza()
            return valore_testo(token)
        if token.genere == IDENTIFICATORE:
            lettore.avanza()
            return Riferimento(posizione=token.posizione, nome=token.valore)
        if token.genere == OPERATORE and token.valore == "@":
            lettore.avanza()
            nome = lettore.consuma_identificatore("un nome dopo «@»")
            return Riferimento(posizione=token.posizione, nome=nome)
        if token.genere == PAROLA and lettore.scosta().genere == OPERATORE and lettore.scosta().valore == "(":
            # una parola riservata seguita da una parentesi è il nome di una funzione
            # (per esempio «campo(…)» della biblioteca finestre)
            lettore.avanza()
            return Riferimento(posizione=token.posizione, nome=token.valore)
        if token.genere == PAROLA:
            if token.valore == "vero":
                lettore.avanza()
                return Letterale(posizione=token.posizione, valore=True, tipo="logico")
            if token.valore == "falso":
                lettore.avanza()
                return Letterale(posizione=token.posizione, valore=False, tipo="logico")
            if token.valore == "nullo":
                lettore.avanza()
                return Letterale(posizione=token.posizione, valore=None, tipo="nullo")
            if token.valore == "se":
                return self.espressione_condizionale()
            if token.valore == "scegli":
                return self.espressione_scelta()
            if token.valore == "quando":
                return self.catena_quando()
            if token.valore == "esegui":
                # «esegui» come prefisso di espressione: rende esplicito che la valutazione
                # avviene in un contesto con effetti (azione, modulo, percorso)
                lettore.avanza()
                return EseguiEspressione(
                    posizione=token.posizione, espressione=self.espressione()
                )
            if token.valore == "ogni":
                return self.espressione_collezione()
            if token.valore in ("ferma", "continua"):
                posizione = lettore.avanza().posizione
                raise errore(
                    "TR-0309",
                    f"«{token.valore}» non può essere usato dentro un'espressione.",
                    posizione,
                    "Le istruzioni di controllo dei cicli valgono solo nei blocchi procedurali.",
                )
            raise errore(
                "TR-0201",
                f"La parola «{token.valore}» non può iniziare un'espressione.",
                token.posizione,
                "Controllare la sintassi dell'espressione.",
                lettore.mappa.riga(token.posizione.riga),
            )
        if token.genere == OPERATORE:
            if token.valore == "(":
                return self.raggruppamento_o_tupla()
            if token.valore == "[":
                return self.lista()
            if token.valore == "{":
                return self.graffe()
        raise lettore.errore_atteso("un'espressione")

    def raggruppamento_o_tupla(self) -> NodoAST:
        posizione = self.lettore.avanza().posizione  # (
        if self.lettore.è_operatore(")"):
            # «()» è la tupla vuota
            self.lettore.avanza()
            return TuplaEspressione(posizione=posizione, elementi=[])
        # «(nome: valore; …)» è un record: una mappa scritta con la sintassi delle parentesi,
        # comoda per le risposte e per i dati strutturati brevi
        if (
            self.lettore.è_identificatore()
            and self.lettore.scosta().genere == OPERATORE
            and self.lettore.scosta().valore == ":"
        ):
            return self._record(posizione)
        elementi: list[NodoAST] = [self.espressione()]
        è_tupla = False
        while self.lettore.è_operatore(";"):
            è_tupla = True
            self.lettore.avanza()
            if self.lettore.è_operatore(")"):
                break
            elementi.append(self.espressione())
        self.lettore.consuma_operatore(")", "la chiusura «)»")
        if è_tupla:
            return TuplaEspressione(posizione=posizione, elementi=elementi)
        return elementi[0]

    def _record(self, posizione: Posizione) -> NodoAST:
        voci: list[VoceMappa] = []
        while not self.lettore.è_operatore(")"):
            posizione_chiave = self.lettore.posizione()
            if self.lettore.corrente().genere not in (IDENTIFICATORE, PAROLA):
                raise self.lettore.errore_atteso("il nome del campo del record")
            nome = self.lettore.avanza().valore
            self.lettore.consuma_operatore(":", "«:» dopo il nome del campo")
            valore = self.espressione()
            voci.append(
                VoceMappa(
                    posizione=posizione_chiave,
                    chiave=TestoLetterale(posizione=posizione_chiave, parti=[nome]),
                    valore=valore,
                )
            )
            if self.lettore.è_operatore(";"):
                self.lettore.avanza()
                continue
            break
        self.lettore.consuma_operatore(")", "la chiusura «)» del record")
        return MappaEspressione(posizione=posizione, voci=voci)

    def lista(self) -> NodoAST:
        posizione = self.lettore.avanza().posizione  # [
        elementi: list[NodoAST] = []
        while not self.lettore.è_operatore("]"):
            elementi.append(self.espressione())
            if self.lettore.è_operatore(";"):
                self.lettore.avanza()
                continue
            if self.lettore.è_operatore(","):
                self.lettore.avanza()
                continue
            break
        self.lettore.consuma_operatore("]", "la chiusura «]» della lista")
        return ListaEspressione(posizione=posizione, elementi=elementi)

    def graffe(self) -> NodoAST:
        posizione = self.lettore.avanza().posizione  # {
        if self.lettore.è_operatore("}"):
            # «{}» è la mappa vuota (l'insieme vuoto si ottiene con «insieme_vuoto()»)
            self.lettore.avanza()
            return MappaEspressione(posizione=posizione, voci=[])
        primo = self.espressione()
        if self.lettore.è_operatore(":"):
            return self._mappa(posizione, primo)
        elementi = [primo]
        while self.lettore.è_operatore(";"):
            self.lettore.avanza()
            if self.lettore.è_operatore("}"):
                break
            elementi.append(self.espressione())
        self.lettore.consuma_operatore("}", "la chiusura «}» dell'insieme")
        return InsiemeEspressione(posizione=posizione, elementi=elementi)

    def _mappa(self, posizione: Posizione, prima_chiave: NodoAST) -> NodoAST:
        voci: list[VoceMappa] = []
        chiave = prima_chiave
        while True:
            self.lettore.consuma_operatore(":")
            valore = self.espressione()
            voci.append(VoceMappa(posizione=chiave.posizione, chiave=chiave, valore=valore))
            if self.lettore.è_operatore(";"):
                self.lettore.avanza()
                if self.lettore.è_operatore("}"):
                    break
                chiave = self.espressione()
                continue
            break
        self.lettore.consuma_operatore("}", "la chiusura «}» della mappa")
        return MappaEspressione(posizione=posizione, voci=voci)

    # ------------------------------------------------------------------ costruzioni
    def espressione_condizionale(self) -> NodoAST:
        posizione = self.lettore.consuma_parola("se").posizione
        rami: list[RamoCondizionale] = []
        condizione = self.espressione()
        valore = self._corpo_espressione()
        rami.append(RamoCondizionale(posizione=condizione.posizione, condizione=condizione, valore=valore))
        altrimenti: NodoAST | None = None
        while self.lettore.è_parola("altrimenti"):
            self.lettore.avanza()
            if self.lettore.è_parola("se"):
                self.lettore.avanza()
                condizione = self.espressione()
                valore = self._corpo_espressione()
                rami.append(
                    RamoCondizionale(posizione=condizione.posizione, condizione=condizione, valore=valore)
                )
                continue
            altrimenti = self._corpo_espressione()
            break
        if self.lettore.è_parola("chiudi"):
            self.lettore.avanza()
            if self.lettore.è_parola("se"):
                self.lettore.avanza()
        if altrimenti is None:
            raise errore(
                "TR-0201",
                "Un condizionale usato come espressione deve avere un ramo «altrimenti».",
                posizione,
                "Aggiungere un ramo «altrimenti» che copra il caso in cui nessuna condizione è vera.",
            )
        return Condizionale(posizione=posizione, rami=rami, altrimenti=altrimenti)

    def espressione_scelta(self) -> NodoAST:
        posizione = self.lettore.consuma_parola("scegli").posizione
        soggetto = self.espressione()
        self.lettore.consuma_fine_riga()
        self.lettore.apri_blocco()
        rami: list[RamoScelta] = []
        altrimenti: NodoAST | None = None
        while True:
            self.lettore.salta_fini_riga()
            if self.lettore.è_parola("caso"):
                self.lettore.avanza()
                valori = [self.espressione()]
                while self.lettore.è_operatore(";"):
                    self.lettore.avanza()
                    valori.append(self.espressione())
                self.lettore.consuma_operatore(":", "«:» dopo i valori del caso")
                corpo = self._valore_ramo_scelta()
                rami.append(RamoScelta(posizione=valori[0].posizione, valori=valori, corpo=corpo))
                continue
            if self.lettore.è_parola("altrimenti"):
                self.lettore.avanza()
                self.lettore.consuma_operatore(":", "«:» dopo «altrimenti»")
                altrimenti = self._valore_ramo_scelta()
                break
            raise self.lettore.errore_atteso("«caso» o «altrimenti» nella scelta")
        self.lettore.salta_fini_riga()
        # «chiudi scelta» può trovarsi al livello della riga che ha aperto la scelta: si
        # attraversano le dedentazioni che portano direttamente al «chiudi»
        while self.lettore.è_dedentazione() and self.lettore.scosta().parola("chiudi"):
            self.lettore.avanza()
        if self.lettore.è_parola("chiudi"):
            self.lettore.avanza()
            if self.lettore.è_identificatore() and self.lettore.corrente().valore == "scelta":
                self.lettore.avanza()
        self.lettore.chiudi_blocco()
        return SceltaEspressione(posizione=posizione, soggetto=soggetto, rami=rami, altrimenti=altrimenti)

    def _valore_ramo_scelta(self) -> NodoAST:
        if self.lettore.corrente().genere == FINE_RIGA:
            self.lettore.apri_blocco()
            valori: list[NodoAST] = []
            while not self.lettore.è_dedentazione() and not self.lettore.è_fine():
                self.lettore.salta_fini_riga()
                if self.lettore.è_dedentazione() or self.lettore.è_fine():
                    break
                valori.append(self.espressione())
                self.lettore.consuma_fine_riga()
            self.lettore.chiudi_blocco()
            if len(valori) == 1:
                return valori[0]
            from ..rappresentazione.nodi import BloccoValori

            return BloccoValori(posizione=valori[0].posizione if valori else self.lettore.posizione(), valori=valori)
        valore = self.espressione()
        self.lettore.consuma_fine_riga()
        return valore

    def catena_quando(self) -> NodoAST:
        """Catena condizionale nella forma usata dentro i nodi.

        ```
        quando condizione : valore
        quando altra : valore
        altrimenti : valore
        chiudi scelta
        ```
        """
        posizione = self.lettore.corrente().posizione
        rami: list[RamoCondizionale] = []
        altrimenti: NodoAST | None = None
        while self.lettore.è_parola("quando"):
            self.lettore.avanza()
            condizione = self.espressione()
            self.lettore.consuma_operatore(":", "«:» dopo la condizione del «quando»")
            valore = self._valore_ramo()
            rami.append(
                RamoCondizionale(posizione=condizione.posizione, condizione=condizione, valore=valore)
            )
        if self.lettore.è_parola("altrimenti"):
            self.lettore.avanza()
            self.lettore.consuma_operatore(":", "«:» dopo «altrimenti»")
            altrimenti = self._valore_ramo()
        if altrimenti is None:
            raise errore(
                "TR-0201",
                "La catena di «quando» deve terminare con un ramo «altrimenti».",
                posizione,
                "Aggiungere un ramo «altrimenti : …» che copra il caso in cui nessuna "
                "condizione sia vera.",
            )
        self.lettore.salta_fini_riga()
        self._consume_dedent_fino_a_base()
        if self.lettore.è_parola("chiudi"):
            self.lettore.avanza()
            if self.lettore.è_identificatore() and self.lettore.corrente().valore == "scelta":
                self.lettore.avanza()
            self.lettore.consuma_fine_riga()
        return Condizionale(posizione=posizione, rami=rami, altrimenti=altrimenti)

    def _valore_ramo(self) -> NodoAST:
        """Valore di un ramo: sulla stessa riga oppure in un blocco rientrato."""
        if self.lettore.corrente().genere == FINE_RIGA:
            self.lettore.apri_blocco()
            valore = self.espressione()
            self.lettore.consuma_fine_riga()
            self.lettore.chiudi_blocco()
            return valore
        valore = self.espressione()
        self.lettore.consuma_fine_riga()
        return valore

    def _corpo_espressione(self) -> NodoAST:
        """Corpo di un ramo nella forma `: espressione` oppure blocco rientrato."""
        if self.lettore.è_operatore(":"):
            self.lettore.avanza()
            return self.espressione()
        if self.lettore.corrente().genere == FINE_RIGA:
            self.lettore.apri_blocco()
            valore = self.espressione()
            self.lettore.consuma_fine_riga()
            self.lettore.chiudi_blocco()
            return valore
        return self.espressione()

    def espressione_collezione(self) -> NodoAST:
        posizione = self.lettore.consuma_parola("ogni").posizione
        nome = self.lettore.consuma_identificatore("il nome dell'elemento dopo «ogni»")
        self.lettore.consuma_parola("in", "«in» dopo il nome dell'elemento")
        iterabile = self.espressione()
        self.lettore.consuma_fine_riga()
        self.lettore.apri_blocco()
        filtro = None
        produzione = None
        while not self.lettore.è_dedentazione() and not self.lettore.è_fine():
            self.lettore.salta_fini_riga()
            if self.lettore.è_dedentazione() or self.lettore.è_fine():
                break
            if self.lettore.è_parola("produci"):
                self.lettore.avanza()
                produzione = self.espressione()
                self.lettore.consuma_fine_riga()
                continue
            if self.lettore.è_parola("quando"):
                self.lettore.avanza()
                condizione = self.espressione()
                if self.lettore.è_operatore(":"):
                    self.lettore.avanza()
                    filtro = condizione
                    # forma compatta: «quando cond : produci espressione»
                    if self.lettore.è_parola("produci"):
                        self.lettore.avanza()
                    produzione = self.espressione()
                    self.lettore.consuma_fine_riga()
                    continue
                filtro = condizione
                self.lettore.consuma_fine_riga()
                if self.lettore.corrente().genere == INDENTAZIONE:
                    # blocco rientrato con produci (forma ammessa dalla grammatica EBNF)
                    self.lettore.apri_blocco()
                    while not self.lettore.è_dedentazione() and not self.lettore.è_fine():
                        self.lettore.salta_fini_riga()
                        if self.lettore.è_dedentazione() or self.lettore.è_fine():
                            break
                        if self.lettore.è_parola("produci"):
                            self.lettore.avanza()
                            produzione = self.espressione()
                            self.lettore.consuma_fine_riga()
                            continue
                        raise self.lettore.errore_atteso("«produci» nel corpo del filtro")
                    self.lettore.chiudi_blocco()
                continue
            raise self.lettore.errore_atteso("«produci» o «quando» nel corpo della collezione")
        self.lettore.chiudi_blocco()
        # la chiusura «chiudi trama» è facoltativa; altre «chiudi» appartengono a blocchi esterni
        self.lettore.salta_fini_riga()
        self._consume_dedent_fino_a_base()
        if (
            self.lettore.è_parola("chiudi")
            and self.lettore.scosta().genere == IDENTIFICATORE
            and self.lettore.scosta().valore == "trama"
        ):
            self.lettore.avanza()
            self.lettore.avanza()
            self.lettore.consuma_fine_riga()
        if filtro is None and produzione is None:
            raise errore(
                "TR-0201",
                "Il corpo della collezione è vuoto.",
                posizione,
                "Aggiungere un «produci» oppure un «quando».",
            )
        corpo = CorpoCollezione(posizione=posizione, filtro=filtro, produzione=produzione)
        return Collezione(posizione=posizione, nome=nome, iterabile=iterabile, corpo=corpo)


def analizza_espressione_da_testo(testo: str, nome_file: str = "<espressione>") -> NodoAST:
    """Utilità per test: analizza una singola espressione da un testo."""
    from ..lessico import analizza_lessico
    from .lettore import Lettore
    from ..rappresentazione.posizioni import MappaSorgente

    token = analizza_lessico(testo, nome_file)
    mappa = MappaSorgente(nome_file, testo)
    lettore = Lettore(token, mappa)
    espressione = AnalizzatoreEspressioni(lettore).espressione()
    lettore.salta_fini_riga()
    if not lettore.è_fine():
        raise lettore.errore_atteso("la fine dell'espressione")
    return espressione

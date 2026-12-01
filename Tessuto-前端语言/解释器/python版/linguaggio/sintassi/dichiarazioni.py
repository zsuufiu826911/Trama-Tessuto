"""Analisi sintattica delle dichiarazioni e delle istruzioni di Trama.

`AnalizzatoreDichiarazioni` costruisce il `Programma` a partire dai token prodotti dal
lessico. È una discesa ricorsiva con recupero locale degli errori per le istruzioni semplici:
gli errori di struttura (blocchi non chiusi) interrompono l'analisi, gli altri producono una
diagnosi e consentono di proseguire quando è possibile.
"""

from __future__ import annotations

from typing import Callable

from ..diagnostica.errori import ErroreTrama, Posizione, errore
from ..lessico import analizza_lessico
from ..lessico.parole import UNITA_DURATA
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
)
from ..rappresentazione.albero import Programma
from ..rappresentazione.nodi import (
    Accesso,
    Aggiorna,
    Applica,
    Argomento,
    Attendi,
    BloccoSe,
    CampoStruttura,
    ChiudiRisorsa,
    Continua,
    DichiarazioneContratto,
    DichiarazioneFilo,
    DichiarazioneMotivo,
    DichiarazioneNodo,
    DichiarazioneRisorsa,
    DichiarazioneServizio,
    DichiarazioneStruttura,
    DichiarazioneTela,
    Esegui,
    Esportazione,
    EspressioneIstruzione,
    Ferma,
    Importazione,
    Riferimento,
    Lancia,
    Legame,
    Mentre,
    Mostra,
    NodoAST,
    Parametro,
    PercorsoServizio,
    PerOgni,
    Prova,
    RamoIstruzioneScegli,
    Ricevi,
    Ripeti,
    Rispondi,
    Restituisci,
    Scegli,
    Se,
    Sospendi,
    TipoNome,
    UsaRisorsa,
)
from ..rappresentazione.posizioni import MappaSorgente
from .espressioni import AnalizzatoreEspressioni
from .lettore import Lettore

#: Tipi ammessi in posizione di tipo (nomi noti).
_NOMI_TIPO_NOTI = frozenset(
    {
        "intero",
        "decimale",
        "reale",
        "testo",
        "logico",
        "lista",
        "mappa",
        "insieme",
        "tupla",
        "intervallo",
        "data",
        "istante",
        "durata",
        "binario",
        "esito",
        "qualsiasi",
        "nullo",
        "filo",
        "nodo",
        "struttura",
    }
)

_PAROLE_DI_CHIUSURA = {
    "tela",
    "nodo",
    "motivo",
    "azione",
    "se",
    "scelta",
    "per",
    "ripeti",
    "mentre",
    "prova",
    "servizio",
    "struttura",
    "uso",
    "trama",
}


class AnalizzatoreDichiarazioni:
    """Costruisce il `Programma` da un sorgente Trama."""

    def __init__(self, sorgente: str, nome_file: str = "<sorgente>") -> None:
        self.nome_file = nome_file
        self.mappa = MappaSorgente(nome_file, sorgente)
        self.token = analizza_lessico(sorgente, nome_file)
        self.lettore = Lettore(self.token, self.mappa)
        self.espressioni = AnalizzatoreEspressioni(self.lettore)
        self.dichiarazioni: list[NodoAST] = []
        self.istruzioni: list[NodoAST] = []
        self.tele: list[DichiarazioneTela] = []
        self._nomi_dichiarati: dict[str, Posizione] = {}

    # ================================================================== ingresso
    def analizza(self) -> Programma:
        lettore = self.lettore
        while not lettore.è_fine():
            lettore.salta_fini_riga()
            if lettore.è_fine():
                break
            if lettore.corrente().genere in (INDENTAZIONE, DEDENTAZIONE):
                lettore.avanza()
                continue
            nodo = self.dichiarazione_o_istruzione(primo_livello=True)
            if isinstance(nodo, DichiarazioneTela):
                # la tela è un raggruppamento: il suo corpo appartiene all'ambito corrente;
                # il blocco `fili` (tela senza nome) è invece un gruppo di dichiarazioni
                if nodo.nome != "":
                    self.tele.append(nodo)
                for voce in nodo.corpo:
                    if getattr(voce, "_è_dichiarazione", False) or isinstance(
                        voce, (DichiarazioneFilo,)
                    ):
                        self.dichiarazioni.append(voce)
                    else:
                        self.istruzioni.append(voce)
                continue
            if isinstance(nodo, Importazione):
                self.dichiarazioni.append(nodo)
            elif isinstance(nodo, Esportazione):
                self.dichiarazioni.append(nodo)
            elif isinstance(nodo, DichiarazioneTela) and nodo.nome == "":
                # blocco `fili`: le dichiarazioni che contiene sono di primo livello
                self.dichiarazioni.extend(nodo.corpo)
            elif isinstance(nodo, tuple) and len(nodo) == 2 and isinstance(nodo[0], TipoNome):
                # nome di tipo non valido al primo livello
                pass
            elif getattr(nodo, "_è_dichiarazione", False):
                self.dichiarazioni.append(nodo)
            else:
                self.istruzioni.append(nodo)
        return Programma(
            nome_file=self.nome_file,
            sorgente=self.mappa,
            dichiarazioni=self.dichiarazioni,
            istruzioni=self.istruzioni,
            tele=self.tele,
        )

    # ================================================================== dispaccio
    def _comando_contestuale(self, parola: str) -> bool:
        """Vero se il token corrente è un comando contestuale in posizione di comando."""
        token = self.lettore.corrente()
        if token.genere != IDENTIFICATORE or token.valore != parola:
            return False
        successivo = self.lettore.scosta()
        if parola == "ricevi":
            return successivo.genere == IDENTIFICATORE
        if parola == "rispondi":
            return True
        if parola == "percorso":
            return successivo.genere in (TESTO, IDENTIFICATORE) or (
                successivo.genere == OPERATORE and successivo.valore in ("«", "(")
            )
        if parola == "servizio":
            return successivo.genere == IDENTIFICATORE
        return False

    def dichiarazione_o_istruzione(self, primo_livello: bool = False) -> NodoAST:
        lettore = self.lettore
        token = lettore.corrente()
        # contratto del ponte: parola contestuale, non riservata
        if (
            token.genere == IDENTIFICATORE
            and token.valore == "contratto"
            and lettore.scosta().genere == IDENTIFICATORE
        ):
            return self.dichiarazione_contratto()
        # comandi contestuali del servizio web
        for comando, metodo in (
            ("servizio", self.dichiarazione_servizio),
            ("ricevi", self.istruzione_ricevi),
            ("rispondi", self.istruzione_rispondi),
        ):
            if self._comando_contestuale(comando):
                return metodo()
        if token.genere == IDENTIFICATORE and token.valore == "percorso" and self._comando_contestuale("percorso"):
            return self.percorso_servizio()
        if token.genere != PAROLA:
            return self.istruzione_semplice()
        parola = token.valore
        if parola == "usa":
            return self.importazione_o_risorsa()
        if parola == "esporta":
            return self.esportazione()
        if parola == "filo":
            return self.dichiarazione_filo()
        if parola == "fili":
            return self.blocco_fili()
        if parola == "nodo":
            return self.dichiarazione_nodo()
        if parola == "motivo":
            return self.dichiarazione_motivo(è_azione=False)
        if parola == "azione":
            return self.dichiarazione_motivo(è_azione=True)
        if parola == "struttura":
            return self.dichiarazione_struttura()
        if parola == "tela":
            return self.dichiarazione_tela()
        if parola == "risorsa":
            return self.dichiarazione_risorsa()
        if parola == "chiudi":
            # «chiudi risorsa nome» è un'istruzione, non la chiusura di un blocco
            if lettore.scosta().genere == PAROLA and lettore.scosta().valore == "risorsa":
                return self.istruzione_chiudi_risorsa()
            return self._chiudi_fuori_dal_blocco()
        return self.istruzione_semplice()

    # ================================================================== fili
    def _registra_nome(self, nome: str, posizione: Posizione) -> None:
        if nome in self._nomi_dichiarati:
            precedente = self._nomi_dichiarati[nome]
            raise errore(
                "TR-0204",
                f"Il nome «{nome}» è già dichiarato in questo ambito.",
                posizione,
                f"La dichiarazione precedente si trova alla riga {precedente.riga}. "
                "Usare un altro nome oppure rimuovere la dichiarazione duplicata.",
                self.mappa.riga(posizione.riga),
            )
        self._nomi_dichiarati[nome] = posizione

    def dichiarazione_filo(self) -> DichiarazioneFilo:
        lettore = self.lettore
        posizione = lettore.consuma_parola("filo").posizione
        nome = lettore.consuma_identificatore("il nome del filo")
        nodo = self._corpo_filo(nome, posizione)
        lettore.consuma_fine_riga()
        self._registra_nome(nome, posizione)
        nodo._è_dichiarazione = True  # type: ignore[attr-defined]
        return nodo

    def _corpo_filo(
        self, nome: str, posizione: Posizione, tipo_pre: TipoNome | None = None
    ) -> DichiarazioneFilo:
        """Analizza `: tipo = valore`, `= valore`, `: tipo` o `con valore` di un filo."""
        lettore = self.lettore
        tipo = tipo_pre
        valore: NodoAST | None = None
        if lettore.è_operatore(":"):
            lettore.avanza()
            if self._inizio_tipo():
                tipo = self._tipo()
                if lettore.è_operatore("=") or lettore.è_operatore(":"):
                    lettore.avanza()
                    valore = self.espressioni.espressione()
                elif lettore.è_parola("con"):
                    lettore.avanza()
                    valore = self.espressioni.espressione()
            else:
                # forma «filo nome : valore»: il tipo è inferito
                valore = self.espressioni.espressione()
        elif lettore.è_operatore("="):
            lettore.avanza()
            valore = self.espressioni.espressione()
        elif lettore.è_parola("con"):
            lettore.avanza()
            valore = self.espressioni.espressione()
        fisso = False
        if lettore.è_parola("fisso"):
            lettore.avanza()
            fisso = True
        return DichiarazioneFilo(
            posizione=posizione, nome=nome, tipo=tipo, valore=valore, fisso=fisso
        )

    def blocco_fili(self) -> NodoAST:
        """Blocco `fili` con più dichiarazioni senza la parola «filo»."""
        lettore = self.lettore
        posizione = lettore.consuma_parola("fili").posizione
        lettore.consuma_fine_riga()
        lettore.apri_blocco()
        blocco = DichiarazioneTela(posizione=posizione, nome="", corpo=[])
        blocco._è_dichiarazione = True  # type: ignore[attr-defined]
        # rappresentiamo il blocco come DichiarazioneTela con nome vuoto: il runtime lo tratta
        # come gruppo di dichiarazioni locali
        while not lettore.è_dedentazione() and not lettore.è_fine():
            lettore.salta_fini_riga()
            if lettore.è_dedentazione() or lettore.è_fine():
                break
            pos = lettore.posizione()
            nome = lettore.consuma_identificatore("il nome del filo")
            filo = self._corpo_filo(nome, pos)
            lettore.consuma_fine_riga()
            blocco.corpo.append(filo)
        lettore.chiudi_blocco()
        return blocco

    # ================================================================== nodi
    def dichiarazione_nodo(self) -> DichiarazioneNodo:
        lettore = self.lettore
        token_nodo = lettore.consuma_parola("nodo")
        posizione = token_nodo.posizione
        livello = token_nodo.livello
        nome = lettore.consuma_identificatore("il nome del nodo")
        tipo_ritorno = None
        if lettore.è_operatore(":"):
            lettore.avanza()
            tipo_ritorno = self._tipo()
        lettore.consuma_fine_riga()
        lettore.apri_blocco()
        espressione = self._corpo_nodo()
        self._chiudi_con_nome("nodo", livello)
        self._registra_nome(nome, posizione)
        nodo = DichiarazioneNodo(
            posizione=posizione, nome=nome, tipo_ritorno=tipo_ritorno, espressione=espressione
        )
        nodo._è_dichiarazione = True  # type: ignore[attr-defined]
        return nodo

    def _corpo_nodo(self) -> NodoAST:
        lettore = self.lettore
        lettore.salta_fini_riga()
        if lettore.è_parola("intreccia"):
            token_intreccio = lettore.avanza()
            posizione = token_intreccio.posizione
            self.espressioni.livello_base = token_intreccio.livello
            if lettore.corrente().genere == FINE_RIGA:
                lettore.apri_blocco()
                espressione = self.espressioni.espressione()
                lettore.consuma_fine_riga()
                lettore.chiudi_blocco()
            else:
                espressione = self.espressioni.espressione()
                lettore.consuma_fine_riga()
            espressione._posizione_intreccio = posizione  # type: ignore[attr-defined]
            return espressione
        if lettore.è_parola("se", "scegli", "ogni"):
            self.espressioni.livello_base = lettore.corrente().livello
            espressione = self.espressioni.espressione()
            lettore.consuma_fine_riga()
            return espressione
        raise lettore.errore_atteso("«intreccia» come corpo del nodo")

    # ================================================================== motivi
    def dichiarazione_motivo(self, è_azione: bool) -> DichiarazioneMotivo:
        lettore = self.lettore
        parola = "azione" if è_azione else "motivo"
        token_motivo = lettore.consuma_parola(parola)
        posizione = token_motivo.posizione
        livello = token_motivo.livello
        nome = lettore.consuma_identificatore(f"il nome dell'{parola}")
        lettore.consuma_fine_riga()
        lettore.apri_blocco()
        parametri: list[Parametro] = []
        tipo_ritorno = None
        lettore.salta_fini_riga()
        if lettore.è_parola("fili"):
            parametri, tipo_ritorno = self.firma_motivo()
        corpo: list[NodoAST] = []
        while not lettore.è_dedentazione() and not lettore.è_fine():
            lettore.salta_fini_riga()
            if lettore.è_dedentazione() or lettore.è_fine():
                break
            if lettore.è_parola("chiudi"):
                break
            if lettore.è_parola("restituisci"):
                posizione_r = lettore.avanza().posizione
                espressione = None
                if not lettore.è_fine_riga():
                    espressione = self.espressioni.espressione()
                lettore.consuma_fine_riga()
                corpo.append(Restituisci(posizione=posizione_r, espressione=espressione))
                continue
            corpo.append(self.dichiarazione_o_istruzione())
        self._chiudi_con_nome(parola, livello)
        self._registra_nome(nome, posizione)
        nodo = DichiarazioneMotivo(
            posizione=posizione,
            nome=nome,
            parametri=parametri,
            tipo_ritorno=tipo_ritorno,
            corpo=corpo,
            è_azione=è_azione,
        )
        nodo._è_dichiarazione = True  # type: ignore[attr-defined]
        return nodo

    def firma_motivo(self) -> tuple[list[Parametro], TipoNome | None]:
        """Analizza `fili p1 : t1 = v ; p2 : t2 → tipo`."""
        lettore = self.lettore
        lettore.consuma_parola("fili")
        parametri: list[Parametro] = []
        while True:
            posizione = lettore.posizione()
            nome = lettore.consuma_identificatore("il nome del parametro")
            tipo = None
            predefinito = None
            if lettore.è_operatore(":"):
                lettore.avanza()
                if self._inizio_tipo():
                    tipo = self._tipo()
            if lettore.è_operatore("="):
                lettore.avanza()
                precedente = self.espressioni.consenti_trasformazione
                self.espressioni.consenti_trasformazione = False
                try:
                    predefinito = self.espressioni.espressione()
                finally:
                    self.espressioni.consenti_trasformazione = precedente
            parametri.append(
                Parametro(posizione=posizione, nome=nome, tipo=tipo, predefinito=predefinito)
            )
            if lettore.è_operatore(";"):
                lettore.avanza()
                continue
            break
        tipo_ritorno = None
        if lettore.è_operatore("→"):
            lettore.avanza()
            tipo_ritorno = self._tipo()
        lettore.consuma_fine_riga()
        return parametri, tipo_ritorno

    # ================================================================== strutture
    def dichiarazione_struttura(self) -> DichiarazioneStruttura:
        lettore = self.lettore
        token_struttura = lettore.consuma_parola("struttura")
        posizione = token_struttura.posizione
        livello = token_struttura.livello
        nome = lettore.consuma_identificatore("il nome della struttura")
        lettore.consuma_fine_riga()
        lettore.apri_blocco()
        campi: list[CampoStruttura] = []
        while not lettore.è_dedentazione() and not lettore.è_fine():
            lettore.salta_fini_riga()
            if lettore.è_dedentazione() or lettore.è_fine():
                break
            if lettore.è_parola("chiudi"):
                break
            pos_campo = lettore.consuma_parola("campo", "«campo» nella struttura").posizione
            nome_campo = lettore.consuma_identificatore("il nome del campo")
            lettore.consuma_operatore(":", "«:» dopo il nome del campo")
            tipo_campo = self._tipo()
            predefinito = None
            if lettore.è_operatore("="):
                lettore.avanza()
                predefinito = self.espressioni.espressione()
            lettore.consuma_fine_riga()
            campi.append(
                CampoStruttura(
                    posizione=pos_campo, nome=nome_campo, tipo=tipo_campo, predefinito=predefinito
                )
            )
        self._chiudi_con_nome("struttura", livello)
        self._registra_nome(nome, posizione)
        nodo = DichiarazioneStruttura(posizione=posizione, nome=nome, campi=campi)
        nodo._è_dichiarazione = True  # type: ignore[attr-defined]
        return nodo

    # ================================================================== contratti
    def dichiarazione_contratto(self) -> DichiarazioneContratto:
        """Analizza un contratto del ponte frontend/backend.

        Forma:

            contratto nome_contratto
                percorso «/api/risorsa»
                metodo «GET»
                richiesta pagina : intero = 1 ; cerca : testo = «»
                risposta lista(Risorsa)
                errori 401 ; 403
            chiudi contratto
        """
        lettore = self.lettore
        token_contratto = lettore.avanza()
        posizione = token_contratto.posizione
        livello = getattr(token_contratto, "livello", 0)
        nome = lettore.consuma_identificatore("il nome del contratto")
        lettore.consuma_fine_riga()
        lettore.apri_blocco()
        percorso = ""
        metodo = "GET"
        richiesta: list[Parametro] = []
        risposta: TipoNome | None = None
        errori: list[int] = []
        descrizione = ""
        while not lettore.è_dedentazione() and not lettore.è_fine():
            lettore.salta_fini_riga()
            if lettore.è_dedentazione() or lettore.è_fine():
                break
            if lettore.è_parola("chiudi"):
                break
            if lettore.corrente().genere not in (IDENTIFICATORE, PAROLA):
                raise lettore.errore_atteso("una voce del contratto")
            parola = lettore.avanza().valore
            if parola == "percorso":
                percorso = self._testo_costante(self.espressioni.espressione())
                lettore.consuma_fine_riga()
            elif parola == "metodo":
                metodo = self._testo_costante(self.espressioni.espressione()).upper()
                lettore.consuma_fine_riga()
            elif parola == "descrizione":
                descrizione = self._testo_costante(self.espressioni.espressione())
                lettore.consuma_fine_riga()
            elif parola == "richiesta":
                while True:
                    pos_param = lettore.posizione()
                    nome_param = lettore.consuma_identificatore("il nome del parametro")
                    tipo_param = None
                    predefinito = None
                    if lettore.è_operatore(":"):
                        lettore.avanza()
                        tipo_param = self._tipo()
                    if lettore.è_operatore("="):
                        lettore.avanza()
                        predefinito = self.espressioni.espressione()
                    richiesta.append(
                        Parametro(
                            posizione=pos_param,
                            nome=nome_param,
                            tipo=tipo_param,
                            predefinito=predefinito,
                        )
                    )
                    if lettore.è_operatore(";"):
                        lettore.avanza()
                        continue
                    break
                lettore.consuma_fine_riga()
            elif parola == "risposta":
                risposta = self._tipo()
                lettore.consuma_fine_riga()
            elif parola == "errori":
                while lettore.corrente().genere == INTERO:
                    errori.append(int(lettore.avanza().valore))
                    if lettore.è_operatore(";"):
                        lettore.avanza()
                        continue
                    break
                lettore.consuma_fine_riga()
            else:
                raise lettore.errore_atteso("percorso, metodo, richiesta, risposta, errori o descrizione")
        self._chiudi_con_nome("contratto", livello)
        self._registra_nome(nome, posizione)
        nodo = DichiarazioneContratto(
            posizione=posizione,
            nome=nome,
            percorso=percorso,
            metodo=metodo,
            richiesta=richiesta,
            risposta=risposta,
            errori=errori,
            descrizione=descrizione,
        )
        nodo._è_dichiarazione = True  # type: ignore[attr-defined]
        return nodo

    def _livello_corrente(self) -> int:
        return self.lettore.corrente().livello

    # ================================================================== tele
    def dichiarazione_tela(self) -> DichiarazioneTela:
        lettore = self.lettore
        token_tela = lettore.consuma_parola("tela")
        posizione = token_tela.posizione
        livello = token_tela.livello
        nome = ""
        if lettore.corrente().genere == TESTO:
            from .espressioni import valore_testo

            testo = valore_testo(lettore.avanza())
            nome = "".join(str(p) for p in testo.parti if isinstance(p, str))
        lettore.consuma_fine_riga()
        lettore.apri_blocco()
        corpo: list[NodoAST] = []
        while not lettore.è_dedentazione() and not lettore.è_fine():
            lettore.salta_fini_riga()
            if lettore.è_dedentazione() or lettore.è_fine():
                break
            if lettore.è_parola("chiudi"):
                break
            corpo.append(self.dichiarazione_o_istruzione())
        self._chiudi_con_nome("tela", livello)
        nodo = DichiarazioneTela(posizione=posizione, nome=nome, corpo=corpo)
        nodo._è_dichiarazione = True  # type: ignore[attr-defined]
        return nodo

    # ================================================================== servizi
    def dichiarazione_servizio(self) -> DichiarazioneServizio:
        lettore = self.lettore
        token_servizio = lettore.avanza()
        posizione = token_servizio.posizione
        livello = token_servizio.livello
        nome = lettore.consuma_identificatore("il nome del servizio")
        lettore.consuma_fine_riga()
        lettore.apri_blocco()
        porta = None
        cartelle: list[tuple[str, str]] = []
        percorsi: list[PercorsoServizio] = []
        while not lettore.è_dedentazione() and not lettore.è_fine():
            lettore.salta_fini_riga()
            if lettore.è_dedentazione() or lettore.è_fine():
                break
            if lettore.è_parola("chiudi"):
                break
            if lettore.è_identificatore() and lettore.corrente().valore == "ascolta":
                lettore.avanza()
                if not (lettore.è_identificatore() and lettore.corrente().valore == "porta"):
                    raise lettore.errore_atteso("«porta» dopo «ascolta»")
                lettore.avanza()
                if lettore.corrente().genere != INTERO:
                    raise lettore.errore_atteso("il numero della porta")
                porta = int(lettore.avanza().valore)
                lettore.consuma_fine_riga()
                continue
            if lettore.è_identificatore() and lettore.corrente().valore == "monta":
                lettore.avanza()
                if not (lettore.è_identificatore() and lettore.corrente().valore == "cartella"):
                    raise lettore.errore_atteso("«cartella» dopo «monta»")
                lettore.avanza()
                cartella = self.espressioni.espressione()
                if not (
                    lettore.corrente().genere in (IDENTIFICATORE, PAROLA)
                    and lettore.corrente().valore == "su"
                ):
                    raise lettore.errore_atteso("«su» dopo il percorso della cartella")
                lettore.avanza()
                destinazione = self.espressioni.espressione()
                lettore.consuma_fine_riga()
                cartelle.append((self._testo_costante(cartella), self._testo_costante(destinazione)))
                continue
            if lettore.è_identificatore() and lettore.corrente().valore == "percorso":
                percorsi.append(self.percorso_servizio())
                continue
            raise lettore.errore_atteso("«ascolta», «monta» o «percorso» nel servizio")
        self._chiudi_con_nome("servizio", livello)
        self._registra_nome(nome, posizione)
        nodo = DichiarazioneServizio(
            posizione=posizione, nome=nome, porta=porta, cartelle=cartelle, percorsi=percorsi
        )
        nodo._è_dichiarazione = True  # type: ignore[attr-defined]
        return nodo

    def _testo_costante(self, nodo: NodoAST) -> str:
        from ..rappresentazione.nodi import TestoLetterale

        if isinstance(nodo, TestoLetterale) and all(isinstance(p, str) for p in nodo.parti):
            return "".join(nodo.parti)
        raise errore(
            "TR-0213",
            "In questa posizione è richiesto un testo letterale.",
            nodo.posizione,
            "Scrivere il percorso tra caporali, per esempio «/statico».",
        )

    def percorso_servizio(self) -> PercorsoServizio:
        lettore = self.lettore
        token_percorso = lettore.avanza()
        posizione = token_percorso.posizione
        livello = token_percorso.livello
        percorso = self.espressioni.espressione()
        metodo = "qualsiasi"
        if lettore.è_identificatore() and lettore.corrente().valore == "metodo":
            lettore.avanza()
            metodo = lettore.consuma_identificatore("il metodo HTTP")
        lettore.consuma_fine_riga()
        lettore.apri_blocco()
        corpo: list[NodoAST] = []
        while not lettore.è_dedentazione() and not lettore.è_fine():
            lettore.salta_fini_riga()
            if lettore.è_dedentazione() or lettore.è_fine():
                break
            if lettore.è_parola("chiudi"):
                break
            corpo.append(self.dichiarazione_o_istruzione())
        self._chiudi_con_nome("percorso", livello)
        return PercorsoServizio(
            posizione=posizione, percorso=percorso, metodo=metodo, corpo=corpo
        )

    # ================================================================== risorse
    def dichiarazione_risorsa(self) -> DichiarazioneRisorsa:
        lettore = self.lettore
        posizione = lettore.consuma_parola("risorsa").posizione
        nome = lettore.consuma_identificatore("il nome della risorsa")
        lettore.consuma_operatore("=", "«=» dopo il nome della risorsa")
        espressione = self.espressioni.espressione()
        lettore.consuma_fine_riga()
        self._registra_nome(nome, posizione)
        nodo = DichiarazioneRisorsa(posizione=posizione, nome=nome, espressione=espressione)
        nodo._è_dichiarazione = True  # type: ignore[attr-defined]
        return nodo

    def importazione_o_risorsa(self) -> NodoAST:
        lettore = self.lettore
        posizione = lettore.corrente().posizione
        livello = lettore.corrente().livello
        if lettore.scosta().genere == PAROLA and lettore.scosta().valore == "risorsa":
            lettore.avanza()
            lettore.avanza()
            nome = lettore.consuma_identificatore("il nome della risorsa")
            lettore.consuma_operatore("=", "«=» dopo il nome della risorsa")
            espressione = self.espressioni.espressione()
            lettore.consuma_fine_riga()
            lettore.apri_blocco()
            corpo = self._blocco_fino_a("uso", "chiudi")
            self._chiudi_con_nome("uso", livello)
            self._registra_nome(nome, posizione)
            return UsaRisorsa(posizione=posizione, nome=nome, espressione=espressione, corpo=corpo)
        return self.importazione()

    def importazione(self) -> Importazione:
        lettore = self.lettore
        posizione = lettore.consuma_parola("usa").posizione
        parti = [lettore.consuma_identificatore("il nome del modulo da importare")]
        while lettore.è_operatore("/"):
            lettore.avanza()
            parti.append(lettore.consuma_identificatore("il nome del sottomodulo"))
        percorso = "/".join(parti)
        alias = None
        membri: list[str] = []
        if lettore.è_parola("come"):
            lettore.avanza()
            alias = lettore.consuma_identificatore("l'alias del modulo")
        elif lettore.è_parola("di"):
            lettore.avanza()
            lettore.consuma_operatore("{", "«{» dopo «di»")
            while not lettore.è_operatore("}"):
                # il nome di un membro può coincidere con una parola riservata (per esempio
                # «esegui» della biblioteca basi_dati)
                if lettore.corrente().genere not in (IDENTIFICATORE, PAROLA):
                    raise lettore.errore_atteso("il nome del membro da importare")
                membri.append(lettore.avanza().valore)
                if lettore.è_operatore(";"):
                    lettore.avanza()
                    continue
                break
            lettore.consuma_operatore("}", "«}» dopo l'elenco dei membri")
        lettore.consuma_fine_riga()
        return Importazione(posizione=posizione, percorso=percorso, alias=alias, membri=membri)

    def esportazione(self) -> Esportazione:
        lettore = self.lettore
        posizione = lettore.consuma_parola("esporta").posizione
        nomi: list[str] = []
        tutto = False
        if lettore.è_fine_riga():
            tutto = True
        else:
            while True:
                if lettore.corrente().genere == IDENTIFICATORE:
                    nomi.append(lettore.avanza().valore)
                else:
                    break
                if lettore.è_operatore(";") or lettore.è_operatore(","):
                    lettore.avanza()
                    continue
                break
        lettore.consuma_fine_riga()
        return Esportazione(posizione=posizione, nomi=nomi, tutto=tutto)

    # ================================================================== istruzioni
    def istruzione_semplice(self) -> NodoAST:
        lettore = self.lettore
        token = lettore.corrente()
        if token.genere != PAROLA:
            posizione = token.posizione
            # assegnamento a una variabile locale: «nome = espressione»
            if (
                token.genere == IDENTIFICATORE
                and lettore.scosta().genere == OPERATORE
                and lettore.scosta().valore == "="
            ):
                lettore.avanza()
                lettore.avanza()
                espressione = self.espressioni.espressione()
                lettore.consuma_fine_riga()
                return Aggiorna(
                    posizione=posizione,
                    bersaglio=Riferimento(posizione=posizione, nome=token.valore),
                    espressione=espressione,
                )
            espressione = self.espressioni.espressione()
            lettore.consuma_fine_riga()
            return EspressioneIstruzione(posizione=posizione, espressione=espressione)
        parola = token.valore
        metodo: Callable[[], NodoAST] | None = {
            "mostra": self.istruzione_mostra,
            "aggiorna": self.istruzione_aggiorna,
            "applica": self.istruzione_applica,
            "esegui": self.istruzione_esegui,
            "se": self.istruzione_se,
            "scegli": self.istruzione_scegli,
            "per": self.istruzione_per,
            "ripeti": self.istruzione_ripeti,
            "mentre": self.istruzione_mentre,
            "prova": self.istruzione_prova,
            "lancia": self.istruzione_lancia,
            "attendi": self.istruzione_attendi,
            "sospendi": self.istruzione_sospendi,
            "ferma": self.istruzione_ferma,
            "continua": self.istruzione_continua,
            "restituisci": self.istruzione_restituisci,
            "chiudi": self.istruzione_chiudi_risorsa,
        }.get(parola)
        if metodo is not None:
            return metodo()
        # una parola riservata usata come nome: «campo = …», «chiave(…)»
        successivo = lettore.scosta()
        if (
            successivo.genere == OPERATORE
            and successivo.valore in ("=", "(")
            and parola not in ("se", "scegli", "ogni", "intreccia", "esegui")
        ):
            posizione_nome = lettore.posizione()
            lettore.avanza()
            if successivo.valore == "=":
                lettore.avanza()
                espressione = self.espressioni.espressione()
                lettore.consuma_fine_riga()
                return Aggiorna(
                    posizione=posizione_nome,
                    bersaglio=Riferimento(posizione=posizione_nome, nome=parola),
                    espressione=espressione,
                )
            espressione = self.espressioni.espressione_postfissa()
            lettore.consuma_fine_riga()
            return EspressioneIstruzione(posizione=posizione_nome, espressione=espressione)
        # espressione che inizia con una parola chiave espressiva (se, scegli, ogni)
        if parola in ("se", "scegli", "ogni"):
            posizione_c = lettore.posizione()
            espressione = self.espressioni.espressione()
            lettore.consuma_fine_riga()
            return EspressioneIstruzione(posizione=posizione_c, espressione=espressione)
        raise lettore.errore_atteso("l'inizio di un'istruzione")

    def istruzione_mostra(self) -> Mostra:
        lettore = self.lettore
        posizione = lettore.consuma_parola("mostra").posizione
        espressione = None
        if not lettore.è_fine_riga():
            espressione = self.espressioni.espressione()
        lettore.consuma_fine_riga()
        return Mostra(posizione=posizione, espressione=espressione)

    def istruzione_aggiorna(self) -> Aggiorna:
        lettore = self.lettore
        posizione = lettore.consuma_parola("aggiorna").posizione
        bersaglio = self.espressioni.espressione_postfissa()
        if lettore.è_parola("con"):
            lettore.avanza()
        elif lettore.è_operatore("="):
            lettore.avanza()
        else:
            raise lettore.errore_atteso("«con» o «=» dopo il nome del filo da aggiornare")
        espressione = self.espressioni.espressione()
        lettore.consuma_fine_riga()
        return Aggiorna(posizione=posizione, bersaglio=bersaglio, espressione=espressione)

    def istruzione_applica(self) -> Applica:
        lettore = self.lettore
        posizione = lettore.consuma_parola("applica").posizione
        motivo = lettore.consuma_identificatore("il nome del motivo da applicare")
        argomenti: list[Argomento] = []
        if lettore.è_parola("con"):
            lettore.avanza()
            argomenti = self._argomenti_senza_parentesi()
        lettore.consuma_fine_riga()
        lettore.apri_blocco()
        legami: list[Legame] = []
        while not lettore.è_dedentazione() and not lettore.è_fine():
            lettore.salta_fini_riga()
            if lettore.è_dedentazione() or lettore.è_fine():
                break
            pos_legame = lettore.consuma_parola("annoda", "«annoda» nel blocco dell'applicazione").posizione
            if lettore.è_operatore("("):
                lettore.avanza()
                while not lettore.è_operatore(")"):
                    nome = lettore.consuma_identificatore("il nome del filo da annodare")
                    legami.append(Legame(posizione=pos_legame, nome=nome))
                    if lettore.è_operatore(";"):
                        lettore.avanza()
                        continue
                    break
                lettore.consuma_operatore(")")
            else:
                nome = lettore.consuma_identificatore("il nome del filo da annodare")
                risultato = None
                if lettore.è_parola("come"):
                    lettore.avanza()
                    risultato = lettore.consuma_identificatore("il nome del risultato da annodare")
                legami.append(Legame(posizione=pos_legame, nome=nome, risultato=risultato))
            lettore.consuma_fine_riga()
        lettore.chiudi_blocco()
        return Applica(posizione=posizione, motivo=motivo, argomenti=argomenti, legami=legami)

    def _argomenti_senza_parentesi(self) -> list[Argomento]:
        lettore = self.lettore
        argomenti: list[Argomento] = []
        while True:
            posizione = lettore.posizione()
            nome = None
            if (
                lettore.è_identificatore()
                and lettore.scosta().genere == OPERATORE
                and lettore.scosta().valore == ":"
            ):
                nome = lettore.avanza().valore
                lettore.avanza()
            valore = self.espressioni.espressione()
            argomenti.append(Argomento(posizione=posizione, nome=nome, valore=valore))
            if lettore.è_operatore(";"):
                lettore.avanza()
                continue
            break
        return argomenti

    def istruzione_esegui(self) -> Esegui:
        lettore = self.lettore
        posizione = lettore.consuma_parola("esegui").posizione
        espressione = self.espressioni.espressione()
        una_volta = False
        entro = None
        if lettore.è_identificatore() and lettore.corrente().valore == "una":
            lettore.avanza()
            if lettore.è_identificatore() and lettore.corrente().valore == "volta":
                lettore.avanza()
                una_volta = True
        if lettore.è_parola("entro"):
            lettore.avanza()
            entro = self.espressioni.espressione()
        lettore.consuma_fine_riga()
        return Esegui(posizione=posizione, espressione=espressione, una_volta=una_volta, entro=entro)

    def istruzione_se(self) -> Se:
        lettore = self.lettore
        posizione = lettore.consuma_parola("se").posizione
        rami: list[BloccoSe] = []
        condizione = self.espressioni.espressione()
        corpo = self._blocco_dopo_condizione()
        rami.append(BloccoSe(posizione=condizione.posizione, condizione=condizione, corpo=corpo))
        altrimenti: list[NodoAST] = []
        while lettore.è_parola("altrimenti"):
            posizione_altrimenti = lettore.avanza().posizione
            if lettore.è_parola("se"):
                lettore.avanza()
                condizione = self.espressioni.espressione()
                corpo = self._blocco_dopo_condizione()
                rami.append(BloccoSe(posizione=condizione.posizione, condizione=condizione, corpo=corpo))
                continue
            altrimenti = self._blocco_dopo_condizione()
            break
        if lettore.è_parola("chiudi"):
            lettore.avanza()
            if lettore.è_parola("se"):
                lettore.avanza()
            lettore.consuma_fine_riga()
            lettore.chiudi_blocco()
        return Se(posizione=posizione, rami=rami, altrimenti=altrimenti)

    def _blocco_dopo_condizione(self) -> list[NodoAST]:
        lettore = self.lettore
        lettore.consuma_fine_riga()
        lettore.apri_blocco()
        corpo: list[NodoAST] = []
        while not lettore.è_dedentazione() and not lettore.è_fine():
            lettore.salta_fini_riga()
            if lettore.è_dedentazione() or lettore.è_fine():
                break
            if lettore.è_parola("chiudi", "altrimenti"):
                break
            corpo.append(self.dichiarazione_o_istruzione())
        lettore.salta_dedentazioni_verso("altrimenti", "chiudi")
        lettore.chiudi_blocco()
        return corpo

    def istruzione_scegli(self) -> Scegli:
        lettore = self.lettore
        token_scegli = lettore.consuma_parola("scegli")
        posizione = token_scegli.posizione
        livello = token_scegli.livello
        soggetto = self.espressioni.espressione()
        lettore.consuma_fine_riga()
        lettore.apri_blocco()
        rami: list[RamoIstruzioneScegli] = []
        altrimenti: list[NodoAST] = []
        while not lettore.è_dedentazione() and not lettore.è_fine():
            lettore.salta_fini_riga()
            if lettore.è_dedentazione() or lettore.è_fine():
                break
            if lettore.è_parola("chiudi"):
                break
            if lettore.è_parola("caso"):
                pos_caso = lettore.avanza().posizione
                valori = [self.espressioni.espressione()]
                while lettore.è_operatore(";"):
                    lettore.avanza()
                    valori.append(self.espressioni.espressione())
                lettore.consuma_operatore(":", "«:» dopo i valori del caso")
                lettore.consuma_fine_riga()
                lettore.apri_blocco()
                corpo: list[NodoAST] = []
                while not lettore.è_dedentazione() and not lettore.è_fine():
                    lettore.salta_fini_riga()
                    if lettore.è_dedentazione() or lettore.è_fine():
                        break
                    if lettore.è_parola("chiudi", "caso", "altrimenti"):
                        break
                    corpo.append(self.dichiarazione_o_istruzione())
                lettore.chiudi_blocco()
                rami.append(RamoIstruzioneScegli(posizione=pos_caso, valori=valori, corpo=corpo))
                continue
            if lettore.è_parola("altrimenti"):
                lettore.avanza()
                lettore.consuma_operatore(":", "«:» dopo «altrimenti»")
                lettore.consuma_fine_riga()
                lettore.apri_blocco()
                while not lettore.è_dedentazione() and not lettore.è_fine():
                    lettore.salta_fini_riga()
                    if lettore.è_dedentazione() or lettore.è_fine():
                        break
                    if lettore.è_parola("chiudi"):
                        break
                    altrimenti.append(self.dichiarazione_o_istruzione())
                lettore.chiudi_blocco()
                break
            raise lettore.errore_atteso("«caso» o «altrimenti» nella scelta")
        self._chiudi_con_nome("scelta", livello)
        return Scegli(posizione=posizione, soggetto=soggetto, rami=rami, altrimenti=altrimenti)

    def istruzione_per(self) -> PerOgni:
        lettore = self.lettore
        token_per = lettore.consuma_parola("per")
        posizione = token_per.posizione
        livello = token_per.livello
        lettore.consuma_parola("ogni", "«ogni» dopo «per»")
        nome = lettore.consuma_identificatore("il nome dell'elemento")
        lettore.consuma_parola("in", "«in» dopo il nome dell'elemento")
        iterabile = self.espressioni.espressione()
        lettore.consuma_fine_riga()
        lettore.apri_blocco()
        corpo: list[NodoAST] = []
        while not lettore.è_dedentazione() and not lettore.è_fine():
            lettore.salta_fini_riga()
            if lettore.è_dedentazione() or lettore.è_fine():
                break
            if lettore.è_parola("chiudi"):
                break
            corpo.append(self.dichiarazione_o_istruzione())
        self._chiudi_con_nome("per", livello, facoltativo=True)
        return PerOgni(posizione=posizione, nome=nome, iterabile=iterabile, corpo=corpo)

    def istruzione_ripeti(self) -> Ripeti:
        lettore = self.lettore
        token_ripeti = lettore.consuma_parola("ripeti")
        posizione = token_ripeti.posizione
        livello = token_ripeti.livello
        volte = self.espressioni.espressione()
        if lettore.è_identificatore() and lettore.corrente().valore == "volte":
            lettore.avanza()
        lettore.consuma_fine_riga()
        lettore.apri_blocco()
        corpo: list[NodoAST] = []
        while not lettore.è_dedentazione() and not lettore.è_fine():
            lettore.salta_fini_riga()
            if lettore.è_dedentazione() or lettore.è_fine():
                break
            if lettore.è_parola("chiudi"):
                break
            corpo.append(self.dichiarazione_o_istruzione())
        self._chiudi_con_nome("ripeti", livello)
        return Ripeti(posizione=posizione, volte=volte, corpo=corpo)

    def istruzione_mentre(self) -> Mentre:
        lettore = self.lettore
        token_mentre = lettore.consuma_parola("mentre")
        posizione = token_mentre.posizione
        livello = token_mentre.livello
        condizione = self.espressioni.espressione()
        lettore.consuma_fine_riga()
        lettore.apri_blocco()
        corpo: list[NodoAST] = []
        while not lettore.è_dedentazione() and not lettore.è_fine():
            lettore.salta_fini_riga()
            if lettore.è_dedentazione() or lettore.è_fine():
                break
            if lettore.è_parola("chiudi"):
                break
            corpo.append(self.dichiarazione_o_istruzione())
        self._chiudi_con_nome("mentre", livello)
        return Mentre(posizione=posizione, condizione=condizione, corpo=corpo)

    def istruzione_prova(self) -> Prova:
        lettore = self.lettore
        token_prova = lettore.consuma_parola("prova")
        posizione = token_prova.posizione
        livello = token_prova.livello
        lettore.consuma_fine_riga()
        lettore.apri_blocco()
        corpo = self._blocco_fino_a("riprendi", "finalmente", "chiudi")
        lettore.salta_dedentazioni_verso("riprendi", "finalmente", "chiudi")
        if not lettore.è_parola("riprendi"):
            raise lettore.errore_atteso("«riprendi» dopo il blocco «prova»")
        lettore.avanza()
        if lettore.corrente().genere not in (IDENTIFICATORE, PAROLA):
            raise lettore.errore_atteso("il nome dell'errore da riprendere")
        nome_errore = lettore.avanza().valore
        lettore.consuma_fine_riga()
        lettore.apri_blocco()
        corpo_riprendi = self._blocco_fino_a("finalmente", "chiudi")
        lettore.salta_dedentazioni_verso("finalmente", "chiudi")
        corpo_finalmente: list[NodoAST] = []
        if lettore.è_parola("finalmente"):
            lettore.avanza()
            lettore.consuma_fine_riga()
            lettore.apri_blocco()
            corpo_finalmente = self._blocco_fino_a("chiudi")
        self._chiudi_con_nome("prova", livello)
        return Prova(
            posizione=posizione,
            corpo=corpo,
            nome_errore=nome_errore,
            corpo_riprendi=corpo_riprendi,
            corpo_finalmente=corpo_finalmente,
        )

    def istruzione_lancia(self) -> Lancia:
        lettore = self.lettore
        posizione = lettore.consuma_parola("lancia").posizione
        espressione = self.espressioni.espressione()
        lettore.consuma_fine_riga()
        return Lancia(posizione=posizione, espressione=espressione)

    def istruzione_attendi(self) -> Attendi:
        lettore = self.lettore
        posizione = lettore.consuma_parola("attendi").posizione
        genere = "tempo"
        if lettore.è_identificatore() and lettore.corrente().valore == "attività":
            lettore.avanza()
            genere = "attività"
        elif lettore.è_identificatore() and lettore.corrente().valore == "evento":
            lettore.avanza()
            genere = "evento"
        espressione = self.espressioni.espressione()
        # unità di durata: «attendi 2 secondi», «attendi 5 minuti»
        if (
            lettore.corrente().genere == IDENTIFICATORE
            and lettore.corrente().valore in UNITA_DURATA
        ):
            unita = lettore.avanza().valore
            fattore = UNITA_DURATA[unita]
            espressione = _moltiplica_durata(espressione, fattore)
        entro = None
        if lettore.è_parola("entro"):
            lettore.avanza()
            entro = self.espressioni.espressione()
            if (
                lettore.corrente().genere == IDENTIFICATORE
                and lettore.corrente().valore in UNITA_DURATA
            ):
                unita = lettore.avanza().valore
                entro = _moltiplica_durata(entro, UNITA_DURATA[unita])
        lettore.consuma_fine_riga()
        return Attendi(posizione=posizione, genere=genere, espressione=espressione, entro=entro)

    def istruzione_sospendi(self) -> Sospendi:
        lettore = self.lettore
        posizione = lettore.consuma_parola("sospendi").posizione
        espressione = None
        if lettore.è_identificatore() and lettore.corrente().valore == "attività":
            lettore.avanza()
        if not lettore.è_fine_riga():
            espressione = self.espressioni.espressione()
        lettore.consuma_fine_riga()
        return Sospendi(posizione=posizione, espressione=espressione)

    def istruzione_ricevi(self) -> Ricevi:
        lettore = self.lettore
        posizione = lettore.avanza().posizione
        nome = lettore.consuma_identificatore("il nome della richiesta")
        lettore.consuma_fine_riga()
        return Ricevi(posizione=posizione, nome=nome)

    #: Parole che, dopo «rispondi», indicano il tipo di contenuto della risposta.
    _TIPI_RISPOSTA = {
        "testo": "text/plain; charset=utf-8",
        "html": "text/html; charset=utf-8",
        "json": "application/json; charset=utf-8",
        "binario": "application/octet-stream",
        "file": "application/octet-stream",
    }

    def istruzione_rispondi(self) -> Rispondi:
        lettore = self.lettore
        posizione = lettore.avanza().posizione
        espressione = None
        tipo = None
        if not lettore.è_fine_riga():
            # «rispondi json (…)»: la parola che segue «rispondi» è il tipo di contenuto
            # quando è uno dei tipi riconosciuti
            if (
                lettore.corrente().genere in (IDENTIFICATORE, PAROLA)
                and lettore.corrente().valore in self._TIPI_RISPOSTA
            ):
                tipo = self._TIPI_RISPOSTA[lettore.avanza().valore]
            espressione = self.espressioni.espressione()
        lettore.consuma_fine_riga()
        nodo = Rispondi(posizione=posizione, espressione=espressione)
        nodo.tipo_contenuto = tipo  # type: ignore[attr-defined]
        return nodo

    def istruzione_ferma(self) -> Ferma:
        posizione = self.lettore.consuma_parola("ferma").posizione
        self.lettore.consuma_fine_riga()
        return Ferma(posizione=posizione)

    def istruzione_continua(self) -> Continua:
        posizione = self.lettore.consuma_parola("continua").posizione
        self.lettore.consuma_fine_riga()
        return Continua(posizione=posizione)

    def istruzione_restituisci(self) -> Restituisci:
        lettore = self.lettore
        posizione = lettore.consuma_parola("restituisci").posizione
        espressione = None
        if not lettore.è_fine_riga():
            espressione = self.espressioni.espressione()
        lettore.consuma_fine_riga()
        return Restituisci(posizione=posizione, espressione=espressione)

    def istruzione_chiudi_risorsa(self) -> NodoAST:
        lettore = self.lettore
        posizione = lettore.consuma_parola("chiudi").posizione
        if lettore.è_parola("risorsa"):
            lettore.avanza()
            nome = lettore.consuma_identificatore("il nome della risorsa")
            lettore.consuma_fine_riga()
            return ChiudiRisorsa(posizione=posizione, nome=nome)
        raise lettore.errore_atteso("«risorsa» oppure la fine di un blocco")

    def _chiudi_fuori_dal_blocco(self) -> NodoAST:
        raise self.lettore.errore(
            "TR-0207",
            "«chiudi» compare senza un blocco aperto corrispondente.",
            "Rimuovere la riga oppure controllare l'indentazione del blocco che si intendeva chiudere.",
        )

    # ================================================================== utilità
    def _blocco_fino_a(self, *parole: str) -> list[NodoAST]:
        lettore = self.lettore
        corpo: list[NodoAST] = []
        while not lettore.è_dedentazione() and not lettore.è_fine():
            lettore.salta_fini_riga()
            if lettore.è_dedentazione() or lettore.è_fine():
                break
            if lettore.è_parola(*parole):
                break
            corpo.append(self.dichiarazione_o_istruzione())
        return corpo

    def _chiudi_con_nome(self, atteso: str, livello: int | None = None, facoltativo: bool = False) -> None:
        """Consuma le dedentazioni del blocco e un eventuale `chiudi [nome]`.

        `livello` è il livello di indentazione della riga che apre il blocco: le dedentazioni
        vengono consumate solo finché non si scende a quel livello, così i blocchi esterni non
        vengono chiusi per errore.
        """
        lettore = self.lettore
        lettore.salta_fini_riga()
        if livello is None:
            livello = 0
        while lettore.è_dedentazione() and lettore.corrente().livello >= livello:
            lettore.avanza()
        lettore.salta_fini_riga()
        if lettore.è_parola("chiudi"):
            indice_inizio = lettore.indice
            posizione = lettore.avanza().posizione
            if lettore.corrente().genere in (IDENTIFICATORE, PAROLA):
                nome = lettore.avanza().valore
                if nome != atteso and facoltativo:
                    # per i blocchi con chiusura facoltativa, un «chiudi» con un'altra etichetta
                    # appartiene a un blocco esterno: non consumarlo
                    lettore.ritorna_indice(indice_inizio)
                    return
                if nome != atteso:
                    raise errore(
                        "TR-0208",
                        f"L'etichetta di chiusura «chiudi {nome}» non corrisponde al blocco "
                        f"aperto («{atteso}»).",
                        posizione,
                        f"Scrivere «chiudi {atteso}» oppure rimuovere l'etichetta.",
                        self.mappa.riga(posizione.riga),
                    )
            lettore.consuma_fine_riga()
            return
        if lettore.è_dedentazione():
            lettore.avanza()

    def _inizio_tipo(self) -> bool:
        """Determina se il token corrente può iniziare un'annotazione di tipo."""
        t = self.lettore.corrente()
        if t.genere == IDENTIFICATORE:
            return True
        if t.genere == PAROLA and t.valore in ("nullo", "filo", "nodo", "struttura"):
            return True
        return False

    def _tipo(self) -> TipoNome:
        lettore = self.lettore
        t = lettore.corrente()
        if t.genere not in (IDENTIFICATORE, PAROLA):
            raise lettore.errore_atteso("un nome di tipo")
        nome = lettore.avanza().valore
        argomenti: list[TipoNome] = []
        if lettore.è_operatore("("):
            lettore.avanza()
            while not lettore.è_operatore(")"):
                argomenti.append(self._tipo())
                if lettore.è_operatore(";") or lettore.è_operatore(","):
                    lettore.avanza()
                    continue
                break
            lettore.consuma_operatore(")", "«)» nella dichiarazione di tipo")
        facoltativo = False
        if lettore.è_operatore("?"):
            lettore.avanza()
            facoltativo = True
        if nome not in _NOMI_TIPO_NOTI and not self._è_tipo_utente(nome):
            raise errore(
                "TR-0301",
                f"Il tipo «{nome}» non è conosciuto.",
                t.posizione,
                "I tipi predefiniti sono: " + ", ".join(sorted(_NOMI_TIPO_NOTI)) + ".",
                self.mappa.riga(t.posizione.riga),
            )
        return TipoNome(
            posizione=t.posizione, nome=nome, argomenti=argomenti, facoltativo=facoltativo
        )

    def _è_tipo_utente(self, nome: str) -> bool:
        for dichiarazione in self.dichiarazioni:
            if isinstance(dichiarazione, DichiarazioneStruttura) and dichiarazione.nome == nome:
                return True
        return False


def _moltiplica_durata(espressione: NodoAST, fattore: float) -> NodoAST:
    """Trasforma «2 secondi» nell'espressione «2 × 1» usando il fattore dell'unità."""
    from ..rappresentazione.nodi import Binaria, Letterale

    return Binaria(
        posizione=espressione.posizione,
        operatore="*",
        sinistra=espressione,
        destra=Letterale(posizione=espressione.posizione, valore=fattore, tipo="reale"),
    )


def analizza_sorgente(sorgente: str, nome_file: str = "<sorgente>") -> Programma:
    """Analizza un testo sorgente e restituisce il programma."""
    return AnalizzatoreDichiarazioni(sorgente, nome_file).analizza()


def analizza_file(percorso: str) -> Programma:
    """Legge un file `.trama` e ne restituisce l'albero."""
    import os

    if not os.path.exists(percorso):
        raise errore(
            "TR-0701",
            f"Il file «{percorso}» non esiste.",
            Posizione(0, 0, percorso),
            "Controllare il percorso indicato sulla riga di comando.",
        )
    with open(percorso, encoding="utf-8") as file:
        contenuto = file.read()
    return analizza_sorgente(contenuto, percorso)

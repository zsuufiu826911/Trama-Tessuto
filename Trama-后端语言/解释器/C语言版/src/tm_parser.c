/*  Trama — analisi sintattica completa.

    Il parser è una discesa ricorsiva, in un solo passaggio e senza tabelle generate: ogni
    funzione riconosce una costruzione della grammatica e restituisce il nodo corrispondente.
    Comprende le espressioni (con la tabella di precedenza della specifica) e le dichiarazioni
    e istruzioni dei moduli.
*/
#include "trama.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================ nodi */
NodoAST *tm_nodo_nuovo(TipoNodo genere, Posizione posizione) {
    NodoAST *nodo = tm_alloc(sizeof(NodoAST));
    nodo->genere = genere;
    nodo->posizione = posizione;
    return nodo;
}

void tm_nodo_aggiungi(NodoAST *nodo, NodoAST *figlio) {
    if (nodo == NULL) return;
    if (nodo->quanti_figli == nodo->capacita_figli) {
        nodo->capacita_figli = nodo->capacita_figli ? nodo->capacita_figli * 2 : 4;
        nodo->figli = tm_realloc(nodo->figli, sizeof(NodoAST *) * (size_t)nodo->capacita_figli);
    }
    nodo->figli[nodo->quanti_figli++] = figlio;
}

void tm_nodo_aggiungi_nome(NodoAST *nodo, char *nome) {
    if (nodo == NULL) return;
    if (nodo->quanti_nomi == nodo->capacita_nomi) {
        nodo->capacita_nomi = nodo->capacita_nomi ? nodo->capacita_nomi * 2 : 4;
        nodo->nomi = tm_realloc(nodo->nomi, sizeof(char *) * (size_t)nodo->capacita_nomi);
    }
    nodo->nomi[nodo->quanti_nomi++] = nome;
}

static void rilascia_parametri(NodoAST *nodo) {
    for (int i = 0; i < nodo->quanti_parametri; i++) {
        free(nodo->parametri[i].nome);
        tm_nodo_rilascia(nodo->parametri[i].tipo);
        tm_nodo_rilascia(nodo->parametri[i].predefinito);
    }
    free(nodo->parametri);
}

void tm_nodo_rilascia(NodoAST *nodo) {
    if (nodo == NULL) return;
    for (int i = 0; i < nodo->quanti_figli; i++) tm_nodo_rilascia(nodo->figli[i]);
    free(nodo->figli);
    for (int i = 0; i < nodo->quanti_nomi; i++) free(nodo->nomi[i]);
    free(nodo->nomi);
    for (int i = 0; i < nodo->quanti_valori_multipli; i++) free(nodo->valori_multipli[i]);
    free(nodo->valori_multipli);
    free(nodo->interi);
    tm_nodo_rilascia(nodo->sinistra);
    tm_nodo_rilascia(nodo->destra);
    tm_nodo_rilascia(nodo->operando);
    tm_nodo_rilascia(nodo->corpo);
    tm_nodo_rilascia(nodo->altrimenti);
    tm_nodo_rilascia(nodo->tipo);
    tm_nodo_rilascia(nodo->valore);
    tm_nodo_rilascia(nodo->espressione);
    tm_nodo_rilascia(nodo->bersaglio);
    tm_nodo_rilascia(nodo->condizione);
    tm_nodo_rilascia(nodo->iterabile);
    tm_nodo_rilascia(nodo->chiave);
    tm_nodo_rilascia(nodo->indice);
    tm_nodo_rilascia(nodo->funzione);
    tm_nodo_rilascia(nodo->oggetto);
    rilascia_parametri(nodo);
    free(nodo->testo);
    free(nodo->alias);
    free(nodo);
}

const char *tm_tipo_nome(const NodoAST *nodo) {
    if (nodo == NULL) return "qualsiasi";
    return nodo->testo ? nodo->testo : "qualsiasi";
}

/*: Nomi delle strutture dichiarate nel programma in corso: sono tipi validi. */
static char **tipi_utente = NULL;
static int quanti_tipi_utente = 0;
static int capacita_tipi_utente = 0;

static int tipo_utente_conosciuto(const char *nome) {
    for (int i = 0; i < quanti_tipi_utente; i++)
        if (strcmp(tipi_utente[i], nome) == 0) return 1;
    return 0;
}

static void tipo_utente_registra(const char *nome) {
    if (tipo_utente_conosciuto(nome)) return;
    if (quanti_tipi_utente == capacita_tipi_utente) {
        capacita_tipi_utente = capacita_tipi_utente ? capacita_tipi_utente * 2 : 8;
        tipi_utente = tm_realloc(tipi_utente, sizeof(char *) * (size_t)capacita_tipi_utente);
    }
    tipi_utente[quanti_tipi_utente++] = tm_strdup(nome);
}

static void tipi_utente_azzera(void) {
    for (int i = 0; i < quanti_tipi_utente; i++) free(tipi_utente[i]);
    free(tipi_utente);
    tipi_utente = NULL;
    quanti_tipi_utente = 0;
    capacita_tipi_utente = 0;
}

/* ============================================================================ lettore di token */
typedef struct {
    FlussoToken flusso;
    Token *token;
    int quanti;
    int indice;
    const char *sorgente;
    const char *nome_file;
    int livello_base;
} Parser;

static Posizione posizione_corrente(Parser *p) {
    if (p->indice < p->quanti) return p->token[p->indice].posizione;
    if (p->quanti > 0) return p->token[p->quanti - 1].posizione;
    Posizione z = {1, 1, NULL};
    z.file = p->nome_file;
    return z;
}

static Token *corrente(Parser *p) {
    if (p->indice < p->quanti) return &p->token[p->indice];
    return &p->token[p->quanti - 1];
}

static Token *scosta(Parser *p, int scostamento) {
    int i = p->indice + scostamento;
    if (i < 0) i = 0;
    if (i >= p->quanti) i = p->quanti - 1;
    return &p->token[i];
}

static Token *avanza(Parser *p) {
    Token *t = corrente(p);
    if (p->indice < p->quanti - 1) p->indice++;
    return t;
}

static int e_fine(Parser *p) { return corrente(p)->genere == TK_FINE_FILE; }
static int e_fine_riga(Parser *p) {
    return corrente(p)->genere == TK_FINE_RIGA || corrente(p)->genere == TK_FINE_FILE;
}

static int e_dedentazione(Parser *p) { return corrente(p)->genere == TK_DEDENTAZIONE; }

static int e_parola(Parser *p, const char *parola) {
    Token *t = corrente(p);
    return t->genere == TK_PAROLA && strcmp(t->valore, parola) == 0;
}

static int e_operatore(Parser *p, const char *operatore) {
    Token *t = corrente(p);
    return t->genere == TK_OPERATORE && strcmp(t->valore, operatore) == 0;
}

static int e_operatore_o(Parser *p, const char *a, const char *b) {
    return e_operatore(p, a) || e_operatore(p, b);
}

static int e_identificatore(Parser *p) { return corrente(p)->genere == TK_IDENTIFICATORE; }

/*: Comandi contestuali del servizio web, riconosciuti solo a inizio di comando. */
static int comando_contestuale(Parser *p, const char *parola) {
    Token *t = corrente(p);
    if (t->genere != TK_IDENTIFICATORE || strcmp(t->valore, parola) != 0) return 0;
    Token *s = scosta(p, 1);
    if (strcmp(parola, "ricevi") == 0) return s->genere == TK_IDENTIFICATORE;
    if (strcmp(parola, "rispondi") == 0) return 1;
    if (strcmp(parola, "percorso") == 0)
        return s->genere == TK_TESTO || s->genere == TK_IDENTIFICATORE ||
               (s->genere == TK_OPERATORE && strcmp(s->valore, "(") == 0);
    if (strcmp(parola, "servizio") == 0) return s->genere == TK_IDENTIFICATORE;
    return 0;
}

static void salta_fini_riga(Parser *p) {
    while (corrente(p)->genere == TK_FINE_RIGA) avanza(p);
}

static void errore_atteso(Parser *p, const char *atteso) {
    Token *t = corrente(p);
    tm_errore_imposta_sorgente(p->sorgente);
    tm_errore_lancia("TR-0201", t->posizione,
                     "Controllare la sintassi della riga secondo la specifica del linguaggio.",
                     "Trovato «%s» dove era atteso %s.",
                     t->genere == TK_FINE_RIGA
                         ? "fine riga"
                         : (t->genere == TK_FINE_FILE
                                ? "fine file"
                                : (t->testo && t->testo[0] ? t->testo : t->valore)),
                     atteso);
}

static void errore_codice(Parser *p, const char *codice, const char *suggerimento,
                          const char *formato, ...) {
    char messaggio[1024];
    va_list argomenti;
    va_start(argomenti, formato);
    vsnprintf(messaggio, sizeof(messaggio), formato, argomenti);
    va_end(argomenti);
    tm_errore_imposta_sorgente(p->sorgente);
    tm_errore_lancia(codice, posizione_corrente(p), suggerimento, "%s", messaggio);
}

static Token *consuma_parola(Parser *p, const char *parola, const char *contesto) {
    if (!e_parola(p, parola)) {
        char atteso[256];
        snprintf(atteso, sizeof(atteso), "«%s»%s%s", parola, contesto ? " " : "",
                 contesto ? contesto : "");
        errore_atteso(p, atteso);
    }
    return avanza(p);
}

static char *consuma_identificatore(Parser *p, const char *contesto) {
    Token *t = corrente(p);
    if (t->genere == TK_IDENTIFICATORE) {
        avanza(p);
        return tm_strdup(t->valore);
    }
    /* una parola riservata può comparire come nome dopo «@»; altrove è un errore */
    {
        char atteso[512];
        snprintf(atteso, sizeof(atteso), "%s", contesto ? contesto : "un identificatore");
        errore_atteso(p, atteso);
    }
    return tm_strdup("_");
}

static void consuma_fine_riga(Parser *p) {
    if (corrente(p)->genere == TK_FINE_RIGA) {
        avanza(p);
        return;
    }
    /* una dedentazione chiude anche la riga logica: la consuma il blocco chiamante */
    if (corrente(p)->genere == TK_FINE_FILE || corrente(p)->genere == TK_DEDENTAZIONE) return;
    errore_atteso(p, "la fine della riga");
}

static void consuma_operatore(Parser *p, const char *operatore, const char *contesto) {
    if (!e_operatore(p, operatore)) {
        char atteso[256];
        snprintf(atteso, sizeof(atteso), "«%s»%s%s", operatore, contesto ? " " : "",
                 contesto ? contesto : "");
        errore_atteso(p, atteso);
    }
    avanza(p);
}

static void apri_blocco(Parser *p) {
    while (corrente(p)->genere == TK_FINE_RIGA) avanza(p);
    if (corrente(p)->genere == TK_INDENTAZIONE) {
        p->livello_base = corrente(p)->livello;
        avanza(p);
        return;
    }
    if (corrente(p)->genere == TK_DEDENTAZIONE || corrente(p)->genere == TK_FINE_FILE) return;
    errore_atteso(p, "un blocco rientrato");
}

static void chiudi_blocco(Parser *p) {
    if (corrente(p)->genere == TK_DEDENTAZIONE) avanza(p);
}

/* ============================================================================ espressioni */
static NodoAST *espressione(Parser *p);

static int e_inizio_tipo(Parser *p) {
    Token *t = corrente(p);
    if (t->genere == TK_IDENTIFICATORE) return 1;
    if (t->genere == TK_PAROLA &&
        (strcmp(t->valore, "nullo") == 0 || strcmp(t->valore, "filo") == 0 ||
         strcmp(t->valore, "nodo") == 0 || strcmp(t->valore, "struttura") == 0))
        return 1;
    return 0;
}

static NodoAST *tipo(Parser *p) {
    Token *t = corrente(p);
    if (t->genere != TK_IDENTIFICATORE && t->genere != TK_PAROLA) errore_atteso(p, "un nome di tipo");
    char *nome = tm_strdup(t->valore);
    Posizione posizione = t->posizione;
    avanza(p);
    if (!tm_e_tipo_conosciuto(nome) && !tipo_utente_conosciuto(nome)) {
        char *messaggio = tm_formatta(
            "Il tipo «%s» non è conosciuto. I tipi predefiniti sono quelli della specifica: "
            "intero, decimale, reale, testo, logico, lista, mappa, insieme, tupla, intervallo, "
            "data, istante, durata, binario, esito, qualsiasi.",
            nome);
        tm_errore_imposta_sorgente(p->sorgente);
        tm_errore_lancia("TR-0301", posizione, NULL, "%s", messaggio);
        free(messaggio);
    }
    NodoAST *nodo = tm_nodo_nuovo(N_TIPO_NOME, posizione);
    nodo->testo = nome;
    if (e_operatore(p, "(")) {
        avanza(p);
        while (!e_operatore(p, ")")) {
            tm_nodo_aggiungi(nodo, tipo(p));
            if (e_operatore(p, ";") || e_operatore(p, ",")) {
                avanza(p);
                continue;
            }
            break;
        }
        consuma_operatore(p, ")", "nella dichiarazione di tipo");
    }
    if (e_operatore(p, "?")) {
        avanza(p);
        nodo->facoltativo = 1;
    }
    return nodo;
}

/* ============================================================================ testo interpolato */
static NodoAST *espressione_da_token(Token *token, int quanti, const char *nome_file);

static NodoAST *valore_testo(Parser *p, Token *token) {
    (void)p;
    NodoAST *nodo = tm_nodo_nuovo(N_TESTO, token->posizione);
    for (int i = 0; i < token->quanti_pezzi; i++) {
        PezzoTesto *pezzo = &token->pezzi[i];
        if (!pezzo->interpolazione) {
            tm_nodo_aggiungi(nodo, NULL);
            /* il testo letterale viene conservato nei nomi per non perdere l'ordine */
            tm_nodo_aggiungi_nome(nodo, tm_strdup(pezzo->testo ? pezzo->testo : ""));
            continue;
        }
        /* rimuove fini riga e FINE_FILE dall'interpolazione */
        int utili = 0;
        for (int j = 0; j < pezzo->quanti_token; j++) {
            GenereToken g = pezzo->token[j].genere;
            if (g != TK_FINE_RIGA && g != TK_FINE_FILE && g != TK_INDENTAZIONE &&
                g != TK_DEDENTAZIONE)
                utili++;
        }
        Token *filtro = tm_alloc(sizeof(Token) * (size_t)((utili > 0 ? utili : 0) + 1));
        int k = 0;
        for (int j = 0; j < pezzo->quanti_token; j++) {
            GenereToken g = pezzo->token[j].genere;
            if (g == TK_FINE_RIGA || g == TK_FINE_FILE || g == TK_INDENTAZIONE ||
                g == TK_DEDENTAZIONE)
                continue;
            filtro[k++] = pezzo->token[j];
        }
        memset(&filtro[k], 0, sizeof(Token));
        filtro[k].genere = TK_FINE_FILE;
        filtro[k].posizione = pezzo->posizione;
        k++;
        NodoAST *espressione = espressione_da_token(filtro, k, "<interpolazione>");
        tm_nodo_aggiungi(nodo, espressione);
        tm_nodo_aggiungi_nome(nodo, NULL);
        free(filtro);
    }
    return nodo;
}

/* ============================================================================ livelli */
typedef struct {
    Token *token;
    int quanti;
    int indice;
} Sottoparser;

static NodoAST *livello_trasformazione(Parser *p);
static NodoAST *livello_o(Parser *p);
static NodoAST *livello_coalescenza(Parser *p);
static NodoAST *livello_e(Parser *p);
static NodoAST *livello_non(Parser *p);
static NodoAST *livello_uguaglianza(Parser *p);
static NodoAST *livello_confronto(Parser *p);
static NodoAST *livello_intervallo(Parser *p);
static NodoAST *livello_somma(Parser *p);
static NodoAST *livello_prodotto(Parser *p);
static NodoAST *livello_potenza(Parser *p);
static NodoAST *livello_unario(Parser *p);
static NodoAST *livello_postfisso(Parser *p);
static NodoAST *primario(Parser *p);

static NodoAST *binaria(Parser *p, const char *operatore, Posizione posizione, NodoAST *sinistra,
                        NodoAST *destra) {
    (void)p;
    NodoAST *nodo = tm_nodo_nuovo(N_BINARIA, posizione);
    nodo->testo = tm_strdup(operatore);
    nodo->sinistra = sinistra;
    nodo->destra = destra;
    return nodo;
}

static NodoAST *espressione(Parser *p) { return livello_trasformazione(p); }

/*: quando vale 0, «→» non viene consumato (firme dei motivi). */
static int consenti_trasformazione = 1;

static NodoAST *livello_trasformazione(Parser *p) {
    NodoAST *nodo = livello_o(p);
    while (consenti_trasformazione && e_operatore(p, "→")) {
        Posizione posizione = avanza(p)->posizione;
        char *nome = consuma_identificatore(p, "il nome del motivo dopo «→»");
        NodoAST *tr = tm_nodo_nuovo(N_TRASFORMAZIONE, posizione);
        tr->testo = nome;
        tr->valore = nodo;
        if (e_operatore(p, "(")) {
            /* argomenti della trasformazione */
            avanza(p);
            while (!e_operatore(p, ")")) {
                Posizione pos_arg = posizione_corrente(p);
                char *nome_arg = NULL;
                if (e_identificatore(p) && scosta(p, 1)->genere == TK_OPERATORE &&
                    strcmp(scosta(p, 1)->valore, ":") == 0) {
                    nome_arg = tm_strdup(corrente(p)->valore);
                    avanza(p);
                    avanza(p);
                }
                NodoAST *arg = tm_nodo_nuovo(N_ARGOMENTO, pos_arg);
                arg->testo = nome_arg;
                arg->valore = espressione(p);
                tm_nodo_aggiungi(tr, arg);
                if (e_operatore(p, ";") || e_operatore(p, ",")) {
                    avanza(p);
                    continue;
                }
                break;
            }
            consuma_operatore(p, ")", "la chiusura degli argomenti");
        }
        nodo = tr;
    }
    return nodo;
}

static NodoAST *livello_o(Parser *p) {
    NodoAST *nodo = livello_coalescenza(p);
    while (e_parola(p, "o")) {
        Posizione posizione = avanza(p)->posizione;
        /* come la grammatica EBNF: «a o b ?? c» è «a o (b ?? c)» */
        nodo = binaria(p, "o", posizione, nodo, livello_coalescenza(p));
    }
    return nodo;
}

static NodoAST *livello_coalescenza(Parser *p) {
    NodoAST *nodo = livello_e(p);
    if (e_operatore(p, "??")) {
        Posizione posizione = avanza(p)->posizione;
        nodo = binaria(p, "??", posizione, nodo, livello_coalescenza(p));
    }
    return nodo;
}

static NodoAST *livello_e(Parser *p) {
    NodoAST *nodo = livello_non(p);
    while (e_parola(p, "e")) {
        Posizione posizione = avanza(p)->posizione;
        nodo = binaria(p, "e", posizione, nodo, livello_non(p));
    }
    return nodo;
}

static NodoAST *livello_non(Parser *p) {
    if (e_parola(p, "non")) {
        Posizione posizione = avanza(p)->posizione;
        NodoAST *nodo = tm_nodo_nuovo(N_UNARIA, posizione);
        nodo->testo = tm_strdup("non");
        nodo->operando = livello_non(p);
        return nodo;
    }
    return livello_uguaglianza(p);
}

static NodoAST *livello_uguaglianza(Parser *p) {
    NodoAST *nodo = livello_confronto(p);
    while (corrente(p)->genere == TK_OPERATORE) {
        const char *v = corrente(p)->valore;
        const char *canonico = NULL;
        if (strcmp(v, "=") == 0 || strcmp(v, "==") == 0) canonico = "=";
        else if (strcmp(v, "≠") == 0 || strcmp(v, "<>") == 0 || strcmp(v, "!=") == 0) canonico = "≠";
        if (canonico == NULL) break;
        Posizione posizione = avanza(p)->posizione;
        nodo = binaria(p, canonico, posizione, nodo, livello_confronto(p));
    }
    return nodo;
}

static NodoAST *livello_confronto(Parser *p) {
    NodoAST *nodo = livello_intervallo(p);
    while (corrente(p)->genere == TK_OPERATORE) {
        const char *v = corrente(p)->valore;
        const char *canonico = NULL;
        if (strcmp(v, "<") == 0) canonico = "<";
        else if (strcmp(v, "≤") == 0 || strcmp(v, "<=") == 0) canonico = "<=";
        else if (strcmp(v, ">") == 0) canonico = ">";
        else if (strcmp(v, "≥") == 0 || strcmp(v, ">=") == 0) canonico = ">=";
        if (canonico == NULL) break;
        Posizione posizione = avanza(p)->posizione;
        nodo = binaria(p, canonico, posizione, nodo, livello_intervallo(p));
    }
    return nodo;
}

static NodoAST *livello_intervallo(Parser *p) {
    NodoAST *nodo = livello_somma(p);
    if (e_operatore_o(p, "..", "..=")) {
        Posizione posizione = corrente(p)->posizione;
        int inclusivo = strcmp(corrente(p)->valore, "..=") == 0;
        avanza(p);
        NodoAST *intervallo = tm_nodo_nuovo(N_INTERVALLO, posizione);
        intervallo->sinistra = nodo;
        intervallo->destra = livello_somma(p);
        intervallo->inclusivo = inclusivo;
        return intervallo;
    }
    return nodo;
}

static NodoAST *livello_somma(Parser *p) {
    NodoAST *nodo = livello_prodotto(p);
    while (corrente(p)->genere == TK_OPERATORE) {
        const char *v = corrente(p)->valore;
        const char *canonico = NULL;
        if (strcmp(v, "+") == 0) canonico = "+";
        else if (strcmp(v, "-") == 0 || strcmp(v, "−") == 0) canonico = "-";
        else if (strcmp(v, "·") == 0) canonico = "·";
        if (canonico == NULL) break;
        Posizione posizione = avanza(p)->posizione;
        nodo = binaria(p, canonico, posizione, nodo, livello_prodotto(p));
    }
    return nodo;
}

static NodoAST *livello_prodotto(Parser *p) {
    NodoAST *nodo = livello_potenza(p);
    while (corrente(p)->genere == TK_OPERATORE) {
        const char *v = corrente(p)->valore;
        const char *canonico = NULL;
        if (strcmp(v, "*") == 0 || strcmp(v, "×") == 0) canonico = "*";
        else if (strcmp(v, "/") == 0 || strcmp(v, "÷") == 0) canonico = "/";
        else if (strcmp(v, "//") == 0) canonico = "//";
        else if (strcmp(v, "%") == 0) canonico = "%";
        if (canonico == NULL) break;
        Posizione posizione = avanza(p)->posizione;
        nodo = binaria(p, canonico, posizione, nodo, livello_potenza(p));
    }
    return nodo;
}

static NodoAST *livello_potenza(Parser *p) {
    NodoAST *nodo = livello_unario(p);
    if (e_operatore(p, "^")) {
        Posizione posizione = avanza(p)->posizione;
        nodo = binaria(p, "^", posizione, nodo, livello_potenza(p));
    }
    return nodo;
}

static NodoAST *livello_unario(Parser *p) {
    if (e_operatore_o(p, "-", "−") || e_operatore(p, "+")) {
        int meno = strcmp(corrente(p)->valore, "+") != 0;
        Posizione posizione = avanza(p)->posizione;
        NodoAST *operando = livello_unario(p);
        if (!meno) return operando;
        NodoAST *nodo = tm_nodo_nuovo(N_UNARIA, posizione);
        nodo->testo = tm_strdup("-");
        nodo->operando = operando;
        return nodo;
    }
    return livello_postfisso(p);
}

static NodoAST *argomenti_chiamata(Parser *p, Posizione posizione, NodoAST *funzione) {
    consuma_operatore(p, "(", NULL);
    NodoAST *chiamata = tm_nodo_nuovo(N_CHIAMATA, posizione);
    chiamata->funzione = funzione;
    while (!e_operatore(p, ")")) {
        if (e_fine(p)) errore_atteso(p, "la chiusura «)» degli argomenti");
        Posizione pos_arg = posizione_corrente(p);
        char *nome = NULL;
        if (e_identificatore(p) && scosta(p, 1)->genere == TK_OPERATORE &&
            strcmp(scosta(p, 1)->valore, ":") == 0) {
            nome = tm_strdup(corrente(p)->valore);
            avanza(p);
            avanza(p);
        }
        NodoAST *arg = tm_nodo_nuovo(N_ARGOMENTO, pos_arg);
        arg->testo = nome;
        arg->valore = espressione(p);
        tm_nodo_aggiungi(chiamata, arg);
        if (e_operatore(p, ";") || e_operatore(p, ",")) {
            avanza(p);
            continue;
        }
        break;
    }
    consuma_operatore(p, ")", "la chiusura «)» degli argomenti");
    return chiamata;
}

static NodoAST *livello_postfisso(Parser *p) {
    NodoAST *nodo = primario(p);
    while (1) {
        int facoltativo = 0;
        if (e_operatore(p, "?.")) facoltativo = 1;
        if (facoltativo || e_operatore(p, ".")) {
            Posizione posizione = avanza(p)->posizione;
            Token *t = corrente(p);
            if (t->genere != TK_IDENTIFICATORE && t->genere != TK_PAROLA)
                errore_atteso(p, "il nome del campo dopo «.»");
            char *nome = tm_strdup(t->valore);
            avanza(p);
            if (e_operatore(p, "(")) {
                NodoAST *accesso = tm_nodo_nuovo(N_ACCESSO, posizione);
                accesso->oggetto = nodo;
                accesso->testo = nome;
                accesso->facoltativo = facoltativo;
                nodo = argomenti_chiamata(p, posizione, accesso);
            } else {
                NodoAST *accesso = tm_nodo_nuovo(N_ACCESSO, posizione);
                accesso->oggetto = nodo;
                accesso->testo = nome;
                accesso->facoltativo = facoltativo;
                nodo = accesso;
            }
            continue;
        }
        if (e_operatore(p, "[")) {
            Posizione posizione = avanza(p)->posizione;
            NodoAST *indice = NULL;
            if (!e_operatore(p, "]")) indice = espressione(p);
            consuma_operatore(p, "]", "la chiusura «]» dell'indice");
            NodoAST *n = tm_nodo_nuovo(N_INDICE, posizione);
            n->oggetto = nodo;
            n->indice = indice;
            nodo = n;
            continue;
        }
        if (e_operatore(p, "(")) {
            NodoAST *chiamata = argomenti_chiamata(p, posizione_corrente(p), nodo);
            nodo = chiamata;
            continue;
        }
        break;
    }
    return nodo;
}

/* ============================================================================ costruzioni espressive */
static NodoAST *valore_ramo(Parser *p) {
    if (corrente(p)->genere == TK_FINE_RIGA) {
        apri_blocco(p);
        NodoAST *valore = espressione(p);
        consuma_fine_riga(p);
        chiudi_blocco(p);
        return valore;
    }
    NodoAST *valore = espressione(p);
    consuma_fine_riga(p);
    return valore;
}

static NodoAST *corpo_espressione(Parser *p) {
    if (e_operatore(p, ":")) {
        avanza(p);
        return espressione(p);
    }
    if (corrente(p)->genere == TK_FINE_RIGA) {
        apri_blocco(p);
        NodoAST *valore = espressione(p);
        consuma_fine_riga(p);
        chiudi_blocco(p);
        return valore;
    }
    return espressione(p);
}

static NodoAST *espressione_condizionale(Parser *p) {
    Posizione posizione = consuma_parola(p, "se", NULL)->posizione;
    NodoAST *nodo = tm_nodo_nuovo(N_CONDIZIONALE, posizione);
    while (1) {
        NodoAST *ramo = tm_nodo_nuovo(N_RAMO_CONDIZIONALE, posizione_corrente(p));
        ramo->condizione = espressione(p);
        ramo->valore = corpo_espressione(p);
        tm_nodo_aggiungi(nodo, ramo);
        if (e_parola(p, "altrimenti")) {
            avanza(p);
            if (e_parola(p, "se")) {
                avanza(p);
                continue;
            }
            nodo->altrimenti = corpo_espressione(p);
            break;
        }
        break;
    }
    if (e_parola(p, "chiudi")) {
        avanza(p);
        if (e_parola(p, "se")) avanza(p);
    }
    if (nodo->altrimenti == NULL) {
        errore_codice(p, "TR-0201",
                      "Aggiungere un ramo «altrimenti» che copra il caso in cui nessuna condizione è "
                      "vera.",
                      "Un condizionale usato come espressione deve avere un ramo «altrimenti».");
    }
    return nodo;
}

static NodoAST *catena_quando(Parser *p) {
    Posizione posizione = posizione_corrente(p);
    NodoAST *nodo = tm_nodo_nuovo(N_CONDIZIONALE, posizione);
    while (e_parola(p, "quando")) {
        avanza(p);
        NodoAST *ramo = tm_nodo_nuovo(N_RAMO_CONDIZIONALE, posizione_corrente(p));
        ramo->condizione = espressione(p);
        consuma_operatore(p, ":", "dopo la condizione del «quando»");
        ramo->valore = valore_ramo(p);
        tm_nodo_aggiungi(nodo, ramo);
    }
    if (e_parola(p, "altrimenti")) {
        avanza(p);
        consuma_operatore(p, ":", "dopo «altrimenti»");
        nodo->altrimenti = valore_ramo(p);
    }
    if (nodo->altrimenti == NULL) {
        errore_codice(p, "TR-0201",
                      "Aggiungere un ramo «altrimenti : …» che copra il caso in cui nessuna "
                      "condizione sia vera.",
                      "La catena di «quando» deve terminare con un ramo «altrimenti».");
    }
    salta_fini_riga(p);
    if (e_parola(p, "chiudi") && scosta(p, 1)->genere == TK_IDENTIFICATORE &&
        strcmp(scosta(p, 1)->valore, "scelta") == 0) {
        avanza(p);
        avanza(p);
        consuma_fine_riga(p);
    }
    return nodo;
}

static NodoAST *espressione_scelta(Parser *p) {
    Posizione posizione = consuma_parola(p, "scegli", NULL)->posizione;
    NodoAST *nodo = tm_nodo_nuovo(N_SCELTA, posizione);
    nodo->sinistra = espressione(p);
    consuma_fine_riga(p);
    apri_blocco(p);
    while (1) {
        salta_fini_riga(p);
        if (e_parola(p, "caso")) {
            avanza(p);
            NodoAST *ramo = tm_nodo_nuovo(N_RAMO_SCELTA, posizione_corrente(p));
            tm_nodo_aggiungi(ramo, espressione(p));
            while (e_operatore(p, ";")) {
                avanza(p);
                tm_nodo_aggiungi(ramo, espressione(p));
            }
            consuma_operatore(p, ":", "dopo i valori del caso");
            if (corrente(p)->genere == TK_FINE_RIGA) {
                apri_blocco(p);
                int quanti = 0;
                while (!e_dedentazione(p) && !e_fine(p)) {
                    salta_fini_riga(p);
                    if (e_dedentazione(p) || e_fine(p)) break;
                    NodoAST *valore = espressione(p);
                    tm_nodo_aggiungi(ramo, valore);
                    quanti++;
                    consuma_fine_riga(p);
                }
                chiudi_blocco(p);
                ramo->numero = quanti;
            } else {
                NodoAST *valore = espressione(p);
                tm_nodo_aggiungi(ramo, valore);
                consuma_fine_riga(p);
                ramo->numero = 1;
            }
            tm_nodo_aggiungi(nodo, ramo);
            continue;
        }
        if (e_parola(p, "altrimenti")) {
            avanza(p);
            consuma_operatore(p, ":", "dopo «altrimenti»");
            if (corrente(p)->genere == TK_FINE_RIGA) {
                apri_blocco(p);
                nodo->altrimenti = espressione(p);
                consuma_fine_riga(p);
                chiudi_blocco(p);
            } else {
                nodo->altrimenti = espressione(p);
                consuma_fine_riga(p);
            }
            break;
        }
        errore_atteso(p, "«caso» o «altrimenti» nella scelta");
    }
    salta_fini_riga(p);
    /* «chiudi scelta» può stare al livello della riga che ha aperto la scelta: si attraversano
       le dedentazioni che portano direttamente al «chiudi» */
    while (e_dedentazione(p) && scosta(p, 1)->genere == TK_PAROLA &&
           strcmp(scosta(p, 1)->valore, "chiudi") == 0)
        avanza(p);
    if (e_parola(p, "chiudi")) {
        avanza(p);
        if (e_identificatore(p) && strcmp(corrente(p)->valore, "scelta") == 0) avanza(p);
        consuma_fine_riga(p);
    }
    return nodo;
}

static NodoAST *espressione_collezione(Parser *p) {
    Posizione posizione = consuma_parola(p, "ogni", NULL)->posizione;
    char *nome = consuma_identificatore(p, "il nome dell'elemento dopo «ogni»");
    consuma_parola(p, "in", "dopo il nome dell'elemento");
    NodoAST *nodo = tm_nodo_nuovo(N_COLLEZIONE, posizione);
    nodo->testo = nome;
    nodo->iterabile = espressione(p);
    consuma_fine_riga(p);
    apri_blocco(p);
    NodoAST *filtro = NULL, *produzione = NULL;
    while (!e_dedentazione(p) && !e_fine(p)) {
        salta_fini_riga(p);
        if (e_dedentazione(p) || e_fine(p)) break;
        if (e_parola(p, "produci")) {
            avanza(p);
            produzione = espressione(p);
            consuma_fine_riga(p);
            continue;
        }
        if (e_parola(p, "quando")) {
            avanza(p);
            NodoAST *condizione = espressione(p);
            if (e_operatore(p, ":")) {
                avanza(p);
                filtro = condizione;
                if (e_parola(p, "produci")) avanza(p);
                produzione = espressione(p);
                consuma_fine_riga(p);
                continue;
            }
            filtro = condizione;
            consuma_fine_riga(p);
            if (corrente(p)->genere == TK_FINE_RIGA || corrente(p)->genere == TK_INDENTAZIONE) {
                apri_blocco(p);
                while (!e_dedentazione(p) && !e_fine(p)) {
                    salta_fini_riga(p);
                    if (e_dedentazione(p) || e_fine(p)) break;
                    if (e_parola(p, "produci")) {
                        avanza(p);
                        produzione = espressione(p);
                        consuma_fine_riga(p);
                        continue;
                    }
                    errore_atteso(p, "«produci» nel corpo del filtro");
                }
                chiudi_blocco(p);
            }
            continue;
        }
        errore_atteso(p, "«produci» o «quando» nel corpo della collezione");
    }
    chiudi_blocco(p);
    salta_fini_riga(p);
    if (e_parola(p, "chiudi") && scosta(p, 1)->genere == TK_IDENTIFICATORE &&
        strcmp(scosta(p, 1)->valore, "trama") == 0) {
        avanza(p);
        avanza(p);
        consuma_fine_riga(p);
    }
    if (filtro == NULL && produzione == NULL) {
        errore_codice(p, "TR-0201", "Aggiungere un «produci» oppure un «quando».",
                      "Il corpo della collezione è vuoto.");
    }
    nodo->condizione = filtro;
    nodo->valore = produzione;
    return nodo;
}

/* ============================================================================ primari */
static NodoAST *raggruppamento_o_tupla(Parser *p) {
    Posizione posizione = avanza(p)->posizione;  /* ( */
    if (e_operatore(p, ")")) {
        avanza(p);
        return tm_nodo_nuovo(N_TUPLA, posizione);
    }
    /* record: (nome: valore; …) — una mappa con chiavi testuali. Il nome del campo può
       coincidere con una parola riservata («quando», «tipo», …). */
    if ((e_identificatore(p) || corrente(p)->genere == TK_PAROLA) &&
        scosta(p, 1)->genere == TK_OPERATORE && strcmp(scosta(p, 1)->valore, ":") == 0) {
        NodoAST *mappa = tm_nodo_nuovo(N_MAPPA, posizione);
        while (!e_operatore(p, ")")) {
            Posizione pos_chiave = posizione_corrente(p);
            Token *tok_chiave = corrente(p);
            if (tok_chiave->genere != TK_IDENTIFICATORE && tok_chiave->genere != TK_PAROLA)
                errore_atteso(p, "il nome del campo del record");
            char *nome = tm_strdup(tok_chiave->valore);
            avanza(p);
            consuma_operatore(p, ":", "dopo il nome del campo");
            NodoAST *voce = tm_nodo_nuovo(N_VOCE_MAPPA, pos_chiave);
            NodoAST *chiave = tm_nodo_nuovo(N_TESTO, pos_chiave);
            tm_nodo_aggiungi(chiave, NULL);
            tm_nodo_aggiungi_nome(chiave, nome);
            voce->chiave = chiave;
            voce->valore = espressione(p);
            tm_nodo_aggiungi(mappa, voce);
            if (e_operatore(p, ";")) {
                avanza(p);
                continue;
            }
            break;
        }
        consuma_operatore(p, ")", "la chiusura «)» del record");
        return mappa;
    }
    NodoAST *primo = espressione(p);
    if (e_operatore(p, ";")) {
        NodoAST *tupla = tm_nodo_nuovo(N_TUPLA, posizione);
        tm_nodo_aggiungi(tupla, primo);
        while (e_operatore(p, ";")) {
            avanza(p);
            if (e_operatore(p, ")")) break;
            tm_nodo_aggiungi(tupla, espressione(p));
        }
        consuma_operatore(p, ")", "la chiusura «)»");
        return tupla;
    }
    consuma_operatore(p, ")", "la chiusura «)»");
    return primo;
}

static NodoAST *lista_letterale(Parser *p) {
    Posizione posizione = avanza(p)->posizione;
    NodoAST *lista = tm_nodo_nuovo(N_LISTA, posizione);
    while (!e_operatore(p, "]")) {
        if (e_fine(p)) errore_atteso(p, "la chiusura «]» della lista");
        tm_nodo_aggiungi(lista, espressione(p));
        if (e_operatore(p, ";") || e_operatore(p, ",")) {
            avanza(p);
            continue;
        }
        break;
    }
    consuma_operatore(p, "]", "la chiusura «]» della lista");
    return lista;
}

static NodoAST *graffe(Parser *p) {
    Posizione posizione = avanza(p)->posizione;
    if (e_operatore(p, "}")) {
        avanza(p);
        return tm_nodo_nuovo(N_MAPPA, posizione);
    }
    NodoAST *primo = espressione(p);
    if (e_operatore(p, ":")) {
        NodoAST *mappa = tm_nodo_nuovo(N_MAPPA, posizione);
        NodoAST *chiave = primo;
        while (1) {
            consuma_operatore(p, ":", NULL);
            NodoAST *voce = tm_nodo_nuovo(N_VOCE_MAPPA, chiave->posizione);
            voce->chiave = chiave;
            voce->valore = espressione(p);
            tm_nodo_aggiungi(mappa, voce);
            if (e_operatore(p, ";")) {
                avanza(p);
                if (e_operatore(p, "}")) break;
                chiave = espressione(p);
                continue;
            }
            break;
        }
        consuma_operatore(p, "}", "la chiusura «}» della mappa");
        return mappa;
    }
    NodoAST *insieme = tm_nodo_nuovo(N_INSIEME, posizione);
    tm_nodo_aggiungi(insieme, primo);
    while (e_operatore(p, ";")) {
        avanza(p);
        if (e_operatore(p, "}")) break;
        tm_nodo_aggiungi(insieme, espressione(p));
    }
    consuma_operatore(p, "}", "la chiusura «}» dell'insieme");
    return insieme;
}

static NodoAST *primario(Parser *p) {
    Token *t = corrente(p);
    switch (t->genere) {
        case TK_INTERO: {
            avanza(p);
            NodoAST *nodo = tm_nodo_nuovo(N_INTERO, t->posizione);
            nodo->intero = strtoll(t->valore, NULL, 10);
            nodo->testo = tm_strdup(t->valore);
            return nodo;
        }
        case TK_DECIMALE: {
            avanza(p);
            NodoAST *nodo = tm_nodo_nuovo(N_DECIMALE, t->posizione);
            nodo->testo = tm_strdup(t->valore);
            return nodo;
        }
        case TK_REALE: {
            avanza(p);
            NodoAST *nodo = tm_nodo_nuovo(N_REALE, t->posizione);
            nodo->reale = strtod(t->valore, NULL);
            nodo->testo = tm_strdup(t->valore);
            return nodo;
        }
        case TK_TESTO: {
            avanza(p);
            return valore_testo(p, t);
        }
        case TK_IDENTIFICATORE: {
            avanza(p);
            NodoAST *nodo = tm_nodo_nuovo(N_RIFERIMENTO, t->posizione);
            nodo->testo = tm_strdup(t->valore);
            return nodo;
        }
        case TK_OPERATORE: {
            if (strcmp(t->valore, "@") == 0) {
                avanza(p);
                Posizione posizione = t->posizione;
                if (corrente(p)->genere != TK_IDENTIFICATORE) errore_atteso(p, "un nome dopo «@»");
                NodoAST *nodo = tm_nodo_nuovo(N_RIFERIMENTO, posizione);
                nodo->testo = tm_strdup(corrente(p)->valore);
                avanza(p);
                return nodo;
            }
            if (strcmp(t->valore, "(") == 0) return raggruppamento_o_tupla(p);
            if (strcmp(t->valore, "[") == 0) return lista_letterale(p);
            if (strcmp(t->valore, "{") == 0) return graffe(p);
            break;
        }
        case TK_PAROLA: {
            if (strcmp(t->valore, "vero") == 0) {
                avanza(p);
                NodoAST *nodo = tm_nodo_nuovo(N_LOGICO, t->posizione);
                nodo->logico = 1;
                return nodo;
            }
            if (strcmp(t->valore, "falso") == 0) {
                avanza(p);
                NodoAST *nodo = tm_nodo_nuovo(N_LOGICO, t->posizione);
                nodo->logico = 0;
                return nodo;
            }
            if (strcmp(t->valore, "nullo") == 0) {
                avanza(p);
                return tm_nodo_nuovo(N_NULLO, t->posizione);
            }
            if (strcmp(t->valore, "se") == 0) return espressione_condizionale(p);
            if (strcmp(t->valore, "scegli") == 0) return espressione_scelta(p);
            if (strcmp(t->valore, "quando") == 0) return catena_quando(p);
            if (strcmp(t->valore, "ogni") == 0) return espressione_collezione(p);
            if (strcmp(t->valore, "esegui") == 0) {
                avanza(p);
                NodoAST *nodo = tm_nodo_nuovo(N_ESEGUI_ESPRESSIONE, t->posizione);
                nodo->espressione = espressione(p);
                return nodo;
            }
            if (strcmp(t->valore, "ferma") == 0 || strcmp(t->valore, "continua") == 0) {
                errore_codice(p, "TR-0309",
                              "Le istruzioni di controllo dei cicli valgono solo nei blocchi "
                              "procedurali.",
                              "«%s» non può essere usato dentro un'espressione.", t->valore);
                break;
            }
            /* una parola riservata seguita da «(» è il nome di una funzione di libreria */
            if (scosta(p, 1)->genere == TK_OPERATORE && strcmp(scosta(p, 1)->valore, "(") == 0) {
                avanza(p);
                NodoAST *nodo = tm_nodo_nuovo(N_RIFERIMENTO, t->posizione);
                nodo->testo = tm_strdup(t->valore);
                return nodo;
            }
            errore_codice(p, "TR-0201", "Controllare la sintassi dell'espressione.",
                          "La parola «%s» non può iniziare un'espressione.", t->valore);
            break;
        }
        default:
            break;
    }
    errore_atteso(p, "un'espressione");
    return tm_nodo_nuovo(N_NULLO, t->posizione);
}

/* ============================================================================ parser di espressione esterna */
typedef struct {
    Parser base;
} ContestoEspressione;

static NodoAST *espressione_da_token(Token *token, int quanti, const char *nome_file) {
    Parser p;
    memset(&p, 0, sizeof(p));
    p.token = token;
    p.quanti = quanti;
    p.indice = 0;
    p.sorgente = "";
    p.nome_file = nome_file;
    NodoAST *nodo = espressione(&p);
    while (corrente(&p)->genere == TK_FINE_RIGA) avanza(&p);
    if (!e_fine(&p)) errore_atteso(&p, "la fine dell'espressione");
    return nodo;
}

NodoAST *tm_espressione_da_testo(const char *testo, const char *nome_file) {
    int quanti = 0;
    Token *token = tm_lessico(testo, nome_file, &quanti);
    Parser p;
    memset(&p, 0, sizeof(p));
    p.token = token;
    p.quanti = quanti;
    p.indice = 0;
    p.sorgente = testo;
    p.nome_file = nome_file;
    NodoAST *nodo = espressione(&p);
    salta_fini_riga(&p);
    if (!e_fine(&p)) errore_atteso(&p, "la fine dell'espressione");
    tm_token_rilascia(token, quanti);
    return nodo;
}

/* ============================================================================ dichiarazioni */
static NodoAST *dichiarazione_o_istruzione(Parser *p);
static NodoAST *istruzione_semplice(Parser *p);

typedef struct {
    NodoAST **voci;
    int quante;
    int capacita;
} Elenco;

static void elenco_aggiungi(Elenco *e, NodoAST *nodo) {
    if (nodo == NULL) return;
    if (e->quante == e->capacita) {
        e->capacita = e->capacita ? e->capacita * 2 : 8;
        e->voci = tm_realloc(e->voci, sizeof(NodoAST *) * (size_t)e->capacita);
    }
    e->voci[e->quante++] = nodo;
}

/*: Nomi dichiarati al primo livello, per la diagnosi dei duplicati. */
typedef struct {
    char *nome;
    Posizione posizione;
} NomeDichiarato;

static NomeDichiarato *nomi_dichiarati = NULL;
static int quanti_nomi_dichiarati = 0;
static int capacita_nomi_dichiarati = 0;

static void registra_nome(Parser *p, const char *nome, Posizione posizione, int controlla) {
    if (!controlla) return;
    for (int i = 0; i < quanti_nomi_dichiarati; i++) {
        if (strcmp(nomi_dichiarati[i].nome, nome) == 0) {
            tm_errore_imposta_sorgente(p->sorgente);
            tm_errore_lancia("TR-0204", posizione,
                             tm_formatta("La dichiarazione precedente si trova alla riga %d. "
                                         "Usare un altro nome oppure rimuovere la dichiarazione "
                                         "duplicata.",
                                         nomi_dichiarati[i].posizione.riga),
                             "Il nome «%s» è già dichiarato in questo ambito.", nome);
        }
    }
    if (quanti_nomi_dichiarati == capacita_nomi_dichiarati) {
        capacita_nomi_dichiarati = capacita_nomi_dichiarati ? capacita_nomi_dichiarati * 2 : 16;
        nomi_dichiarati = tm_realloc(nomi_dichiarati,
                                     sizeof(NomeDichiarato) * (size_t)capacita_nomi_dichiarati);
    }
    nomi_dichiarati[quanti_nomi_dichiarati].nome = tm_strdup(nome);
    nomi_dichiarati[quanti_nomi_dichiarati].posizione = posizione;
    quanti_nomi_dichiarati++;
}

static void nomi_dichiarati_azzera(void) {
    for (int i = 0; i < quanti_nomi_dichiarati; i++) free(nomi_dichiarati[i].nome);
    free(nomi_dichiarati);
    nomi_dichiarati = NULL;
    quanti_nomi_dichiarati = 0;
    capacita_nomi_dichiarati = 0;
}

static void chiudi_con_nome(Parser *p, const char *atteso, int livello, int facoltativo);

static NodoAST *corpo_filo(Parser *p, char *nome, Posizione posizione) {
    NodoAST *nodo = tm_nodo_nuovo(N_DICHIARAZIONE_FILO, posizione);
    nodo->testo = nome;
    if (e_operatore(p, ":")) {
        avanza(p);
        if (e_inizio_tipo(p)) {
            nodo->tipo = tipo(p);
            if (e_operatore(p, "=") || e_operatore(p, ":")) {
                avanza(p);
                nodo->valore = espressione(p);
            } else if (e_parola(p, "con")) {
                avanza(p);
                nodo->valore = espressione(p);
            }
        } else {
            nodo->valore = espressione(p);
        }
    } else if (e_operatore(p, "=")) {
        avanza(p);
        nodo->valore = espressione(p);
    } else if (e_parola(p, "con")) {
        avanza(p);
        nodo->valore = espressione(p);
    }
    if (e_parola(p, "fisso")) {
        avanza(p);
        nodo->fisso = 1;
    }
    return nodo;
}

static NodoAST *dichiarazione_filo(Parser *p) {
    Posizione posizione = consuma_parola(p, "filo", NULL)->posizione;
    char *nome = consuma_identificatore(p, "il nome del filo");
    NodoAST *nodo = corpo_filo(p, nome, posizione);
    consuma_fine_riga(p);
    registra_nome(p, nome, posizione, 1);
    return nodo;
}

static NodoAST *blocco_fili(Parser *p) {
    Posizione posizione = consuma_parola(p, "fili", NULL)->posizione;
    consuma_fine_riga(p);
    apri_blocco(p);
    NodoAST *blocco = tm_nodo_nuovo(N_BLOCCO, posizione);
    while (!e_dedentazione(p) && !e_fine(p)) {
        salta_fini_riga(p);
        if (e_dedentazione(p) || e_fine(p)) break;
        Posizione pos = posizione_corrente(p);
        char *nome = consuma_identificatore(p, "il nome del filo");
        NodoAST *filo = corpo_filo(p, nome, pos);
        consuma_fine_riga(p);
        tm_nodo_aggiungi(blocco, filo);
    }
    chiudi_blocco(p);
    return blocco;
}

static NodoAST *corpo_nodo(Parser *p) {
    salta_fini_riga(p);
    if (e_parola(p, "intreccia")) {
        Token *t = avanza(p);
        p->livello_base = t->livello;
        NodoAST *espressione_nodo;
        if (corrente(p)->genere == TK_FINE_RIGA) {
            apri_blocco(p);
            espressione_nodo = espressione(p);
            consuma_fine_riga(p);
            /* la catena «quando …» può chiudersi con «chiudi scelta»: si consuma qui, prima
               che il chiamante cerchi il «chiudi nodo» */
            int indice = p->indice;
            salta_fini_riga(p);
            while (corrente(p)->genere == TK_DEDENTAZIONE) avanza(p);
            salta_fini_riga(p);
            if (e_parola(p, "chiudi") && scosta(p, 1)->genere == TK_IDENTIFICATORE &&
                strcmp(scosta(p, 1)->valore, "scelta") == 0) {
                avanza(p);
                avanza(p);
                consuma_fine_riga(p);
            } else {
                p->indice = indice;
            }
        } else {
            espressione_nodo = espressione(p);
            consuma_fine_riga(p);
        }
        return espressione_nodo;
    }
    if (e_parola(p, "se") || e_parola(p, "scegli") || e_parola(p, "ogni")) {
        p->livello_base = corrente(p)->livello;
        NodoAST *espressione_nodo = espressione(p);
        consuma_fine_riga(p);
        return espressione_nodo;
    }
    errore_atteso(p, "«intreccia» come corpo del nodo");
    return NULL;
}

static NodoAST *dichiarazione_nodo(Parser *p) {
    Token *t = consuma_parola(p, "nodo", NULL);
    Posizione posizione = t->posizione;
    int livello = t->livello;
    char *nome = consuma_identificatore(p, "il nome del nodo");
    NodoAST *tipo_ritorno = NULL;
    if (e_operatore(p, ":")) {
        avanza(p);
        tipo_ritorno = tipo(p);
    }
    consuma_fine_riga(p);
    apri_blocco(p);
    NodoAST *espressione_nodo = corpo_nodo(p);
    chiudi_con_nome(p, "nodo", livello, 0);
    registra_nome(p, nome, posizione, 1);
    NodoAST *nodo = tm_nodo_nuovo(N_DICHIARAZIONE_NODO, posizione);
    nodo->testo = nome;
    nodo->tipo = tipo_ritorno;
    nodo->corpo = espressione_nodo;
    return nodo;
}

static Parametro *parametri_motivo(Parser *p, int *quanti, NodoAST **tipo_ritorno) {
    consuma_parola(p, "fili", NULL);
    Parametro *parametri = NULL;
    *quanti = 0;
    int capacita = 0;
    while (1) {
        Posizione posizione = posizione_corrente(p);
        Parametro parametro;
        memset(&parametro, 0, sizeof(parametro));
        parametro.posizione = posizione;
        parametro.nome = consuma_identificatore(p, "il nome del parametro");
        if (e_operatore(p, ":")) {
            avanza(p);
            if (e_inizio_tipo(p)) parametro.tipo = tipo(p);
        }
        if (e_operatore(p, "=")) {
            avanza(p);
            int precedente = consenti_trasformazione;
            consenti_trasformazione = 0;
            parametro.predefinito = espressione(p);
            consenti_trasformazione = precedente;
        }
        if (*quanti == capacita) {
            capacita = capacita ? capacita * 2 : 4;
            parametri = tm_realloc(parametri, sizeof(Parametro) * (size_t)capacita);
        }
        parametri[(*quanti)++] = parametro;
        if (e_operatore(p, ";")) {
            avanza(p);
            continue;
        }
        break;
    }
    *tipo_ritorno = NULL;
    if (e_operatore(p, "→")) {
        avanza(p);
        *tipo_ritorno = tipo(p);
    }
    consuma_fine_riga(p);
    return parametri;
}

static NodoAST *dichiarazione_motivo(Parser *p, int e_azione) {
    const char *parola = e_azione ? "azione" : "motivo";
    Token *t = consuma_parola(p, parola, NULL);
    Posizione posizione = t->posizione;
    int livello = t->livello;
    char *nome = consuma_identificatore(p, e_azione ? "il nome dell'azione" : "il nome del motivo");
    consuma_fine_riga(p);
    apri_blocco(p);
    Parametro *parametri = NULL;
    int quanti_parametri = 0;
    NodoAST *tipo_ritorno = NULL;
    salta_fini_riga(p);
    if (e_parola(p, "fili")) {
        parametri = parametri_motivo(p, &quanti_parametri, &tipo_ritorno);
    }
    NodoAST *nodo = tm_nodo_nuovo(N_DICHIARAZIONE_MOTIVO, posizione);
    nodo->testo = nome;
    nodo->parametri = parametri;
    nodo->quanti_parametri = quanti_parametri;
    nodo->tipo = tipo_ritorno;
    nodo->è_azione = e_azione;
    while (!e_dedentazione(p) && !e_fine(p)) {
        salta_fini_riga(p);
        if (e_dedentazione(p) || e_fine(p)) break;
        if (e_parola(p, "chiudi")) break;
        if (e_parola(p, "restituisci")) {
            Posizione pos_r = avanza(p)->posizione;
            NodoAST *rest = tm_nodo_nuovo(N_RESTITUISCI, pos_r);
            if (!e_fine_riga(p)) rest->espressione = espressione(p);
            consuma_fine_riga(p);
            tm_nodo_aggiungi(nodo, rest);
            continue;
        }
        tm_nodo_aggiungi(nodo, dichiarazione_o_istruzione(p));
    }
    chiudi_con_nome(p, parola, livello, 0);
    registra_nome(p, nome, posizione, 1);
    return nodo;
}

static NodoAST *dichiarazione_struttura(Parser *p) {
    Token *t = consuma_parola(p, "struttura", NULL);
    Posizione posizione = t->posizione;
    int livello = t->livello;
    char *nome = consuma_identificatore(p, "il nome della struttura");
    tipo_utente_registra(nome);
    consuma_fine_riga(p);
    apri_blocco(p);
    NodoAST *nodo = tm_nodo_nuovo(N_DICHIARAZIONE_STRUTTURA, posizione);
    nodo->testo = nome;
    while (!e_dedentazione(p) && !e_fine(p)) {
        salta_fini_riga(p);
        if (e_dedentazione(p) || e_fine(p)) break;
        if (e_parola(p, "chiudi")) break;
        Posizione pos_campo = consuma_parola(p, "campo", "nella struttura")->posizione;
        char *nome_campo = consuma_identificatore(p, "il nome del campo");
        consuma_operatore(p, ":", "dopo il nome del campo");
        NodoAST *campo = tm_nodo_nuovo(N_CAMPO_STRUTTURA, pos_campo);
        campo->testo = nome_campo;
        campo->tipo = tipo(p);
        if (e_operatore(p, "=")) {
            avanza(p);
            campo->valore = espressione(p);
        }
        consuma_fine_riga(p);
        tm_nodo_aggiungi(nodo, campo);
    }
    chiudi_con_nome(p, "struttura", livello, 0);
    registra_nome(p, nome, posizione, 1);
    return nodo;
}

static char *testo_costante(Parser *p, NodoAST *nodo) {
    if (nodo != NULL && nodo->genere == N_TESTO) {
        /* concatena i pezzi letterali; le interpolazioni non sono ammesse qui */
        size_t totale = 1;
        for (int i = 0; i < nodo->quanti_nomi; i++)
            if (nodo->nomi[i]) totale += strlen(nodo->nomi[i]);
        char *risultato = tm_alloc(totale);
        risultato[0] = '\0';
        for (int i = 0; i < nodo->quanti_nomi; i++)
            if (nodo->nomi[i]) strcat(risultato, nodo->nomi[i]);
        return risultato;
    }
    errore_codice(p, "TR-0213", "Scrivere il percorso tra caporali, per esempio «/statico».",
                  "In questa posizione è richiesto un testo letterale.");
    return tm_strdup("");
}

static NodoAST *dichiarazione_tela(Parser *p) {
    Token *t = consuma_parola(p, "tela", NULL);
    Posizione posizione = t->posizione;
    int livello = t->livello;
    char *nome = tm_strdup("");
    if (corrente(p)->genere == TK_TESTO) {
        NodoAST *testo_nodo = valore_testo(p, corrente(p));
        avanza(p);
        free(nome);
        nome = testo_costante(p, testo_nodo);
        tm_nodo_rilascia(testo_nodo);
    }
    consuma_fine_riga(p);
    apri_blocco(p);
    NodoAST *nodo = tm_nodo_nuovo(N_DICHIARAZIONE_TELA, posizione);
    nodo->testo = nome;
    while (!e_dedentazione(p) && !e_fine(p)) {
        salta_fini_riga(p);
        if (e_dedentazione(p) || e_fine(p)) break;
        if (e_parola(p, "chiudi")) break;
        tm_nodo_aggiungi(nodo, dichiarazione_o_istruzione(p));
    }
    chiudi_con_nome(p, "tela", livello, 0);
    return nodo;
}

static NodoAST *dichiarazione_risorsa(Parser *p) {
    Posizione posizione = consuma_parola(p, "risorsa", NULL)->posizione;
    char *nome = consuma_identificatore(p, "il nome della risorsa");
    consuma_operatore(p, "=", "dopo il nome della risorsa");
    NodoAST *nodo = tm_nodo_nuovo(N_DICHIARAZIONE_RISORSA, posizione);
    nodo->testo = nome;
    nodo->espressione = espressione(p);
    consuma_fine_riga(p);
    registra_nome(p, nome, posizione, 1);
    return nodo;
}

static NodoAST *importazione(Parser *p) {
    Posizione posizione = consuma_parola(p, "usa", NULL)->posizione;
    NodoAST *nodo = tm_nodo_nuovo(N_IMPORTAZIONE, posizione);
    char *primo = consuma_identificatore(p, "il nome del modulo da importare");
    char *percorso = tm_strdup(primo);
    free(primo);
    while (e_operatore(p, "/")) {
        avanza(p);
        char *parte = consuma_identificatore(p, "il nome del sottomodulo");
        char *nuovo = tm_formatta("%s/%s", percorso, parte);
        free(percorso);
        free(parte);
        percorso = nuovo;
    }
    nodo->testo = percorso;
    if (e_parola(p, "come")) {
        avanza(p);
        nodo->alias = consuma_identificatore(p, "l'alias del modulo");
    } else if (e_parola(p, "di")) {
        avanza(p);
        consuma_operatore(p, "{", "dopo «di»");
        while (!e_operatore(p, "}")) {
            if (corrente(p)->genere != TK_IDENTIFICATORE && corrente(p)->genere != TK_PAROLA)
                errore_atteso(p, "il nome del membro da importare");
            tm_nodo_aggiungi_nome(nodo, tm_strdup(corrente(p)->valore));
            avanza(p);
            if (e_operatore(p, ";")) {
                avanza(p);
                continue;
            }
            break;
        }
        consuma_operatore(p, "}", "dopo l'elenco dei membri");
    }
    consuma_fine_riga(p);
    return nodo;
}

static NodoAST *importazione_o_risorsa(Parser *p) {
    if (scosta(p, 1)->genere == TK_PAROLA && strcmp(scosta(p, 1)->valore, "risorsa") == 0) {
        Posizione posizione = posizione_corrente(p);
        int livello = corrente(p)->livello;
        avanza(p);
        avanza(p);
        char *nome = consuma_identificatore(p, "il nome della risorsa");
        consuma_operatore(p, "=", "dopo il nome della risorsa");
        NodoAST *nodo = tm_nodo_nuovo(N_USA_RISORSA, posizione);
        nodo->testo = nome;
        nodo->espressione = espressione(p);
        consuma_fine_riga(p);
        apri_blocco(p);
        Elenco corpo = {0};
        while (!e_dedentazione(p) && !e_fine(p)) {
            salta_fini_riga(p);
            if (e_dedentazione(p) || e_fine(p)) break;
            if (e_parola(p, "chiudi")) break;
            elenco_aggiungi(&corpo, dichiarazione_o_istruzione(p));
        }
        chiudi_con_nome(p, "uso", livello, 0);
        registra_nome(p, nome, posizione, 1);
        nodo->figli = corpo.voci;
        nodo->quanti_figli = corpo.quante;
        return nodo;
    }
    return importazione(p);
}

static NodoAST *esportazione(Parser *p) {
    Posizione posizione = consuma_parola(p, "esporta", NULL)->posizione;
    NodoAST *nodo = tm_nodo_nuovo(N_ESPORTAZIONE, posizione);
    if (e_fine_riga(p)) {
        nodo->tutto_esportato = 1;
        consuma_fine_riga(p);
        return nodo;
    }
    while (e_identificatore(p)) {
        tm_nodo_aggiungi_nome(nodo, tm_strdup(corrente(p)->valore));
        avanza(p);
        if (e_operatore(p, ";") || e_operatore(p, ",")) {
            avanza(p);
            continue;
        }
        break;
    }
    consuma_fine_riga(p);
    return nodo;
}

static NodoAST *percorso_servizio(Parser *p) {
    Token *t = avanza(p);
    Posizione posizione = t->posizione;
    int livello = t->livello;
    NodoAST *nodo = tm_nodo_nuovo(N_PERCORSO, posizione);
    nodo->espressione = espressione(p);
    nodo->testo = tm_strdup("qualsiasi");
    if (e_identificatore(p) && strcmp(corrente(p)->valore, "metodo") == 0) {
        avanza(p);
        free(nodo->testo);
        nodo->testo = consuma_identificatore(p, "il metodo HTTP");
    }
    consuma_fine_riga(p);
    apri_blocco(p);
    Elenco corpo = {0};
    while (!e_dedentazione(p) && !e_fine(p)) {
        salta_fini_riga(p);
        if (e_dedentazione(p) || e_fine(p)) break;
        if (e_parola(p, "chiudi")) break;
        elenco_aggiungi(&corpo, dichiarazione_o_istruzione(p));
    }
    chiudi_con_nome(p, "percorso", livello, 0);
    nodo->figli = corpo.voci;
    nodo->quanti_figli = corpo.quante;
    return nodo;
}

static NodoAST *dichiarazione_servizio(Parser *p) {
    Token *t = avanza(p);
    Posizione posizione = t->posizione;
    int livello = t->livello;
    char *nome = consuma_identificatore(p, "il nome del servizio");
    consuma_fine_riga(p);
    apri_blocco(p);
    NodoAST *nodo = tm_nodo_nuovo(N_DICHIARAZIONE_SERVIZIO, posizione);
    nodo->testo = nome;
    while (!e_dedentazione(p) && !e_fine(p)) {
        salta_fini_riga(p);
        if (e_dedentazione(p) || e_fine(p)) break;
        if (e_parola(p, "chiudi")) break;
        if (e_identificatore(p) && strcmp(corrente(p)->valore, "ascolta") == 0) {
            avanza(p);
            if (!(e_identificatore(p) && strcmp(corrente(p)->valore, "porta") == 0))
                errore_atteso(p, "«porta» dopo «ascolta»");
            avanza(p);
            if (corrente(p)->genere != TK_INTERO) errore_atteso(p, "il numero della porta");
            nodo->numero = atoi(corrente(p)->valore);
            avanza(p);
            consuma_fine_riga(p);
            continue;
        }
        if (e_identificatore(p) && strcmp(corrente(p)->valore, "monta") == 0) {
            avanza(p);
            if (!(e_identificatore(p) && strcmp(corrente(p)->valore, "cartella") == 0))
                errore_atteso(p, "«cartella» dopo «monta»");
            avanza(p);
            NodoAST *cartella = espressione(p);
            if (!(corrente(p)->genere == TK_IDENTIFICATORE && strcmp(corrente(p)->valore, "su") == 0))
                errore_atteso(p, "«su» dopo il percorso della cartella");
            avanza(p);
            NodoAST *destinazione = espressione(p);
            consuma_fine_riga(p);
            char *sorgente_testo = testo_costante(p, cartella);
            char *destinazione_testo = testo_costante(p, destinazione);
            char *coppia = tm_formatta("%s|%s", sorgente_testo, destinazione_testo);
            free(sorgente_testo);
            free(destinazione_testo);
            tm_nodo_aggiungi_nome(nodo, coppia);
            tm_nodo_rilascia(cartella);
            tm_nodo_rilascia(destinazione);
            continue;
        }
        if (e_identificatore(p) && strcmp(corrente(p)->valore, "percorso") == 0) {
            tm_nodo_aggiungi(nodo, percorso_servizio(p));
            continue;
        }
        errore_atteso(p, "«ascolta», «monta» o «percorso» nel servizio");
    }
    chiudi_con_nome(p, "servizio", livello, 0);
    registra_nome(p, nome, posizione, 1);
    return nodo;
}

static NodoAST *dichiarazione_contratto(Parser *p) {
    Token *t = avanza(p);
    Posizione posizione = t->posizione;
    int livello = t->livello;
    char *nome = consuma_identificatore(p, "il nome del contratto");
    consuma_fine_riga(p);
    apri_blocco(p);
    NodoAST *nodo = tm_nodo_nuovo(N_DICHIARAZIONE_CONTRATTO, posizione);
    nodo->testo = nome;
    nodo->alias = tm_strdup("");
    while (!e_dedentazione(p) && !e_fine(p)) {
        salta_fini_riga(p);
        if (e_dedentazione(p) || e_fine(p)) break;
        if (e_parola(p, "chiudi")) break;
        if (corrente(p)->genere != TK_IDENTIFICATORE && corrente(p)->genere != TK_PAROLA)
            errore_atteso(p, "una voce del contratto");
        char *parola = tm_strdup(corrente(p)->valore);
        avanza(p);
        if (strcmp(parola, "percorso") == 0) {
            free(nodo->alias);
            nodo->alias = testo_costante(p, espressione(p));
            consuma_fine_riga(p);
        } else if (strcmp(parola, "metodo") == 0) {
            char *metodo = testo_costante(p, espressione(p));
            for (char *c = metodo; *c; c++) *c = (char)toupper((unsigned char)*c);
            nodo->valore = tm_nodo_nuovo(N_TESTO, posizione);
            tm_nodo_aggiungi(nodo->valore, NULL);
            tm_nodo_aggiungi_nome(nodo->valore, metodo);
            consuma_fine_riga(p);
        } else if (strcmp(parola, "descrizione") == 0) {
            tm_nodo_aggiungi_nome(nodo, testo_costante(p, espressione(p)));
            consuma_fine_riga(p);
        } else if (strcmp(parola, "richiesta") == 0) {
            while (1) {
                Posizione pos_param = posizione_corrente(p);
                Parametro parametro;
                memset(&parametro, 0, sizeof(parametro));
                parametro.posizione = pos_param;
                parametro.nome = consuma_identificatore(p, "il nome del parametro");
                if (e_operatore(p, ":")) {
                    avanza(p);
                    parametro.tipo = tipo(p);
                }
                if (e_operatore(p, "=")) {
                    avanza(p);
                    parametro.predefinito = espressione(p);
                }
                nodo->parametri = tm_realloc(nodo->parametri,
                                             sizeof(Parametro) * (size_t)(nodo->quanti_parametri + 1));
                nodo->parametri[nodo->quanti_parametri++] = parametro;
                if (e_operatore(p, ";")) {
                    avanza(p);
                    continue;
                }
                break;
            }
            consuma_fine_riga(p);
        } else if (strcmp(parola, "risposta") == 0) {
            nodo->tipo = tipo(p);
            consuma_fine_riga(p);
        } else if (strcmp(parola, "errori") == 0) {
            while (corrente(p)->genere == TK_INTERO) {
                nodo->interi = tm_realloc(nodo->interi,
                                          sizeof(int) * (size_t)(nodo->quanti_interi + 1));
                nodo->interi[nodo->quanti_interi++] = atoi(corrente(p)->valore);
                avanza(p);
                if (e_operatore(p, ";")) {
                    avanza(p);
                    continue;
                }
                break;
            }
            consuma_fine_riga(p);
        } else {
            errore_atteso(p, "percorso, metodo, richiesta, risposta, errori o descrizione");
        }
        free(parola);
    }
    chiudi_con_nome(p, "contratto", livello, 0);
    registra_nome(p, nome, posizione, 1);
    return nodo;
}

/* ============================================================================ istruzioni */
static Elenco blocco_fino_a(Parser *p, const char *a, const char *b, const char *c) {
    Elenco corpo = {0};
    while (!e_dedentazione(p) && !e_fine(p)) {
        salta_fini_riga(p);
        if (e_dedentazione(p) || e_fine(p)) break;
        if ((a && e_parola(p, a)) || (b && e_parola(p, b)) || (c && e_parola(p, c))) break;
        elenco_aggiungi(&corpo, dichiarazione_o_istruzione(p));
    }
    return corpo;
}

static void salta_dedentazioni_verso(Parser *p, const char *a, const char *b, const char *c) {
    while (e_dedentazione(p)) {
        Token *t = scosta(p, 1);
        if (t->genere == TK_PAROLA &&
            ((a && strcmp(t->valore, a) == 0) || (b && strcmp(t->valore, b) == 0) ||
             (c && strcmp(t->valore, c) == 0)))
            avanza(p);
        else
            break;
    }
}

static Elenco blocco_dopo_condizione(Parser *p) {
    consuma_fine_riga(p);
    apri_blocco(p);
    Elenco corpo = {0};
    while (!e_dedentazione(p) && !e_fine(p)) {
        salta_fini_riga(p);
        if (e_dedentazione(p) || e_fine(p)) break;
        if (e_parola(p, "chiudi") || e_parola(p, "altrimenti")) break;
        elenco_aggiungi(&corpo, dichiarazione_o_istruzione(p));
    }
    salta_dedentazioni_verso(p, "altrimenti", "chiudi", NULL);
    chiudi_blocco(p);
    return corpo;
}

static NodoAST *istruzione_mostra(Parser *p) {
    Posizione posizione = consuma_parola(p, "mostra", NULL)->posizione;
    NodoAST *nodo = tm_nodo_nuovo(N_MOSTRA, posizione);
    if (!e_fine_riga(p)) nodo->espressione = espressione(p);
    consuma_fine_riga(p);
    return nodo;
}

static NodoAST *istruzione_aggiorna(Parser *p) {
    Posizione posizione = consuma_parola(p, "aggiorna", NULL)->posizione;
    NodoAST *nodo = tm_nodo_nuovo(N_AGGIORNA, posizione);
    nodo->bersaglio = livello_postfisso(p);
    if (e_parola(p, "con") || e_operatore(p, "=")) avanza(p);
    else errore_atteso(p, "«con» o «=» dopo il nome del filo da aggiornare");
    nodo->espressione = espressione(p);
    consuma_fine_riga(p);
    return nodo;
}

static void argomenti_senza_parentesi(Parser *p, NodoAST *destinazione) {
    while (1) {
        Posizione posizione = posizione_corrente(p);
        char *nome = NULL;
        if (e_identificatore(p) && scosta(p, 1)->genere == TK_OPERATORE &&
            strcmp(scosta(p, 1)->valore, ":") == 0) {
            nome = tm_strdup(corrente(p)->valore);
            avanza(p);
            avanza(p);
        }
        NodoAST *argomento = tm_nodo_nuovo(N_ARGOMENTO, posizione);
        argomento->testo = nome;
        argomento->valore = espressione(p);
        tm_nodo_aggiungi(destinazione, argomento);
        if (e_operatore(p, ";")) {
            avanza(p);
            continue;
        }
        break;
    }
}

static NodoAST *istruzione_applica(Parser *p) {
    Posizione posizione = consuma_parola(p, "applica", NULL)->posizione;
    NodoAST *nodo = tm_nodo_nuovo(N_APPLICA, posizione);
    nodo->testo = consuma_identificatore(p, "il nome del motivo da applicare");
    if (e_parola(p, "con")) {
        avanza(p);
        NodoAST *argomenti = tm_nodo_nuovo(N_ARGOMENTO, posizione);
        /* gli argomenti sono raccolti in un nodo contenitore tramite i figli */
        argomenti_senza_parentesi(p, argomenti);
        nodo->valore = argomenti;
    }
    consuma_fine_riga(p);
    apri_blocco(p);
    while (!e_dedentazione(p) && !e_fine(p)) {
        salta_fini_riga(p);
        if (e_dedentazione(p) || e_fine(p)) break;
        Posizione pos_legame = consuma_parola(p, "annoda", "nel blocco dell'applicazione")->posizione;
        NodoAST *legame = tm_nodo_nuovo(N_LEGAME, pos_legame);
        if (e_operatore(p, "(")) {
            avanza(p);
            while (!e_operatore(p, ")")) {
                tm_nodo_aggiungi_nome(legame, consuma_identificatore(p, "il nome del filo da annodare"));
                if (e_operatore(p, ";")) {
                    avanza(p);
                    continue;
                }
                break;
            }
            consuma_operatore(p, ")", NULL);
        } else {
            tm_nodo_aggiungi_nome(legame, consuma_identificatore(p, "il nome del filo da annodare"));
            if (e_parola(p, "come")) {
                avanza(p);
                legame->testo = consuma_identificatore(p, "il nome del risultato da annodare");
            }
        }
        consuma_fine_riga(p);
        tm_nodo_aggiungi(nodo, legame);
    }
    chiudi_blocco(p);
    return nodo;
}

static NodoAST *istruzione_esegui(Parser *p) {
    Posizione posizione = consuma_parola(p, "esegui", NULL)->posizione;
    NodoAST *nodo = tm_nodo_nuovo(N_ESEGUI, posizione);
    nodo->espressione = espressione(p);
    if (e_identificatore(p) && strcmp(corrente(p)->valore, "una") == 0) {
        avanza(p);
        if (e_identificatore(p) && strcmp(corrente(p)->valore, "volta") == 0) {
            avanza(p);
            nodo->logico = 1;
        }
    }
    if (e_parola(p, "entro")) {
        avanza(p);
        nodo->valore = espressione(p);
    }
    consuma_fine_riga(p);
    return nodo;
}

static NodoAST *istruzione_se(Parser *p) {
    Posizione posizione = consuma_parola(p, "se", NULL)->posizione;
    NodoAST *nodo = tm_nodo_nuovo(N_SE, posizione);
    while (1) {
        NodoAST *ramo = tm_nodo_nuovo(N_RAMO_SE, posizione_corrente(p));
        ramo->condizione = espressione(p);
        Elenco corpo = blocco_dopo_condizione(p);
        ramo->figli = corpo.voci;
        ramo->quanti_figli = corpo.quante;
        tm_nodo_aggiungi(nodo, ramo);
        if (e_parola(p, "altrimenti")) {
            avanza(p);
            if (e_parola(p, "se")) {
                avanza(p);
                continue;
            }
            Elenco altrimenti = blocco_dopo_condizione(p);
            nodo->corpo = tm_nodo_nuovo(N_BLOCCO, posizione);
            nodo->corpo->figli = altrimenti.voci;
            nodo->corpo->quanti_figli = altrimenti.quante;
            break;
        }
        break;
    }
    if (e_parola(p, "chiudi")) {
        avanza(p);
        if (e_parola(p, "se")) avanza(p);
        consuma_fine_riga(p);
        chiudi_blocco(p);
    }
    return nodo;
}

static NodoAST *istruzione_scegli(Parser *p) {
    Token *t = consuma_parola(p, "scegli", NULL);
    Posizione posizione = t->posizione;
    int livello = t->livello;
    NodoAST *nodo = tm_nodo_nuovo(N_SCEGLI, posizione);
    nodo->sinistra = espressione(p);
    consuma_fine_riga(p);
    apri_blocco(p);
    while (!e_dedentazione(p) && !e_fine(p)) {
        salta_fini_riga(p);
        if (e_dedentazione(p) || e_fine(p)) break;
        if (e_parola(p, "chiudi")) break;
        if (e_parola(p, "caso")) {
            Posizione pos_caso = avanza(p)->posizione;
            NodoAST *ramo = tm_nodo_nuovo(N_RAMO_SCEGLI, pos_caso);
            tm_nodo_aggiungi(ramo, espressione(p));
            while (e_operatore(p, ";")) {
                avanza(p);
                tm_nodo_aggiungi(ramo, espressione(p));
            }
            consuma_operatore(p, ":", "dopo i valori del caso");
            consuma_fine_riga(p);
            apri_blocco(p);
            Elenco corpo = {0};
            while (!e_dedentazione(p) && !e_fine(p)) {
                salta_fini_riga(p);
                if (e_dedentazione(p) || e_fine(p)) break;
                if (e_parola(p, "chiudi") || e_parola(p, "caso") || e_parola(p, "altrimenti"))
                    break;
                elenco_aggiungi(&corpo, dichiarazione_o_istruzione(p));
            }
            chiudi_blocco(p);
            ramo->numero = corpo.quante;
            /* i valori dei casi restano in testa; il corpo viene accodato */
            for (int k = 0; k < corpo.quante; k++) tm_nodo_aggiungi(ramo, corpo.voci[k]);
            free(corpo.voci);
            tm_nodo_aggiungi(nodo, ramo);
            continue;
        }
        if (e_parola(p, "altrimenti")) {
            avanza(p);
            consuma_operatore(p, ":", "dopo «altrimenti»");
            consuma_fine_riga(p);
            apri_blocco(p);
            Elenco corpo = {0};
            while (!e_dedentazione(p) && !e_fine(p)) {
                salta_fini_riga(p);
                if (e_dedentazione(p) || e_fine(p)) break;
                if (e_parola(p, "chiudi")) break;
                elenco_aggiungi(&corpo, dichiarazione_o_istruzione(p));
            }
            chiudi_blocco(p);
            nodo->corpo = tm_nodo_nuovo(N_BLOCCO, posizione);
            nodo->corpo->figli = corpo.voci;
            nodo->corpo->quanti_figli = corpo.quante;
            break;
        }
        errore_atteso(p, "«caso» o «altrimenti» nella scelta");
    }
    chiudi_con_nome(p, "scelta", livello, 0);
    return nodo;
}

static Elenco blocco_semplice(Parser *p) {
    consuma_fine_riga(p);
    apri_blocco(p);
    Elenco corpo = {0};
    while (!e_dedentazione(p) && !e_fine(p)) {
        salta_fini_riga(p);
        if (e_dedentazione(p) || e_fine(p)) break;
        if (e_parola(p, "chiudi")) break;
        elenco_aggiungi(&corpo, dichiarazione_o_istruzione(p));
    }
    return corpo;
}

static NodoAST *istruzione_per(Parser *p) {
    Token *t = consuma_parola(p, "per", NULL);
    Posizione posizione = t->posizione;
    int livello = t->livello;
    NodoAST *nodo = tm_nodo_nuovo(N_PER_OGNI, posizione);
    consuma_parola(p, "ogni", "dopo «per»");
    nodo->testo = consuma_identificatore(p, "il nome dell'elemento");
    consuma_parola(p, "in", "dopo il nome dell'elemento");
    nodo->iterabile = espressione(p);
    Elenco corpo = blocco_semplice(p);
    chiudi_con_nome(p, "per", livello, 1);
    nodo->figli = corpo.voci;
    nodo->quanti_figli = corpo.quante;
    return nodo;
}

static NodoAST *istruzione_ripeti(Parser *p) {
    Token *t = consuma_parola(p, "ripeti", NULL);
    Posizione posizione = t->posizione;
    int livello = t->livello;
    NodoAST *nodo = tm_nodo_nuovo(N_RIPETI, posizione);
    nodo->espressione = espressione(p);
    if (e_identificatore(p) && strcmp(corrente(p)->valore, "volte") == 0) avanza(p);
    Elenco corpo = blocco_semplice(p);
    chiudi_con_nome(p, "ripeti", livello, 0);
    nodo->figli = corpo.voci;
    nodo->quanti_figli = corpo.quante;
    return nodo;
}

static NodoAST *istruzione_mentre(Parser *p) {
    Token *t = consuma_parola(p, "mentre", NULL);
    Posizione posizione = t->posizione;
    int livello = t->livello;
    NodoAST *nodo = tm_nodo_nuovo(N_MENTRE, posizione);
    nodo->condizione = espressione(p);
    Elenco corpo = blocco_semplice(p);
    chiudi_con_nome(p, "mentre", livello, 0);
    nodo->figli = corpo.voci;
    nodo->quanti_figli = corpo.quante;
    return nodo;
}

static NodoAST *istruzione_prova(Parser *p) {
    Token *t = consuma_parola(p, "prova", NULL);
    Posizione posizione = t->posizione;
    int livello = t->livello;
    consuma_fine_riga(p);
    apri_blocco(p);
    NodoAST *nodo = tm_nodo_nuovo(N_PROVA, posizione);
    Elenco corpo = blocco_fino_a(p, "riprendi", "finalmente", "chiudi");
    nodo->figli = corpo.voci;
    nodo->quanti_figli = corpo.quante;
    salta_dedentazioni_verso(p, "riprendi", "finalmente", "chiudi");
    if (!e_parola(p, "riprendi")) {
        tm_errore_imposta_sorgente(p->sorgente);
        tm_errore_lancia("TR-0202", posizione_corrente(p),
                         "Ogni «prova» deve avere un blocco «riprendi».",
                         "Manca «riprendi» dopo il blocco «prova».");
    }
    avanza(p);
    if (corrente(p)->genere != TK_IDENTIFICATORE && corrente(p)->genere != TK_PAROLA)
        errore_atteso(p, "il nome dell'errore da riprendere");
    nodo->testo = tm_strdup(corrente(p)->valore);
    avanza(p);
    consuma_fine_riga(p);
    apri_blocco(p);
    Elenco riprendi = blocco_fino_a(p, "finalmente", "chiudi", NULL);
    nodo->corpo = tm_nodo_nuovo(N_BLOCCO, posizione);
    nodo->corpo->figli = riprendi.voci;
    nodo->corpo->quanti_figli = riprendi.quante;
    salta_dedentazioni_verso(p, "finalmente", "chiudi", NULL);
    if (e_parola(p, "finalmente")) {
        avanza(p);
        consuma_fine_riga(p);
        apri_blocco(p);
        Elenco finalmente = blocco_fino_a(p, "chiudi", NULL, NULL);
        nodo->altrimenti = tm_nodo_nuovo(N_BLOCCO, posizione);
        nodo->altrimenti->figli = finalmente.voci;
        nodo->altrimenti->quanti_figli = finalmente.quante;
    }
    chiudi_con_nome(p, "prova", livello, 0);
    return nodo;
}

static NodoAST *istruzione_lancia(Parser *p) {
    Posizione posizione = consuma_parola(p, "lancia", NULL)->posizione;
    NodoAST *nodo = tm_nodo_nuovo(N_LANCIA, posizione);
    nodo->espressione = espressione(p);
    consuma_fine_riga(p);
    return nodo;
}

static void moltiplica_unita(Parser *p, NodoAST **espressione_nodo) {
    if (corrente(p)->genere == TK_IDENTIFICATORE) {
        const char *unita = corrente(p)->valore;
        double fattore = 0;
        if (strcmp(unita, "millisecondi") == 0) fattore = 0.001;
        else if (strcmp(unita, "secondi") == 0) fattore = 1;
        else if (strcmp(unita, "minuti") == 0) fattore = 60;
        else if (strcmp(unita, "ore") == 0) fattore = 3600;
        else if (strcmp(unita, "giorni") == 0) fattore = 86400;
        if (fattore > 0) {
            Posizione posizione = avanza(p)->posizione;
            NodoAST *reale = tm_nodo_nuovo(N_REALE, posizione);
            reale->reale = fattore;
            NodoAST *prodotto = tm_nodo_nuovo(N_BINARIA, posizione);
            prodotto->testo = tm_strdup("*");
            prodotto->sinistra = *espressione_nodo;
            prodotto->destra = reale;
            *espressione_nodo = prodotto;
        }
    }
}

static NodoAST *istruzione_attendi(Parser *p) {
    Posizione posizione = consuma_parola(p, "attendi", NULL)->posizione;
    NodoAST *nodo = tm_nodo_nuovo(N_ATTENDI, posizione);
    nodo->testo = tm_strdup("tempo");
    if (e_identificatore(p) && strcmp(corrente(p)->valore, "attività") == 0) {
        avanza(p);
        free(nodo->testo);
        nodo->testo = tm_strdup("attività");
    } else if (e_identificatore(p) && strcmp(corrente(p)->valore, "evento") == 0) {
        avanza(p);
        free(nodo->testo);
        nodo->testo = tm_strdup("evento");
    }
    nodo->espressione = espressione(p);
    moltiplica_unita(p, &nodo->espressione);
    if (e_parola(p, "entro")) {
        avanza(p);
        nodo->valore = espressione(p);
        moltiplica_unita(p, &nodo->valore);
    }
    consuma_fine_riga(p);
    return nodo;
}

static NodoAST *istruzione_sospendi(Parser *p) {
    Posizione posizione = consuma_parola(p, "sospendi", NULL)->posizione;
    NodoAST *nodo = tm_nodo_nuovo(N_SOSPENDI, posizione);
    if (e_identificatore(p) && strcmp(corrente(p)->valore, "attività") == 0) avanza(p);
    if (!e_fine_riga(p)) nodo->espressione = espressione(p);
    consuma_fine_riga(p);
    return nodo;
}

static NodoAST *istruzione_semplice(Parser *p) {
    Token *t = corrente(p);
    if (t->genere != TK_PAROLA) {
        Posizione posizione = t->posizione;
        if (t->genere == TK_IDENTIFICATORE && scosta(p, 1)->genere == TK_OPERATORE &&
            strcmp(scosta(p, 1)->valore, "=") == 0) {
            char *nome = tm_strdup(t->valore);
            avanza(p);
            avanza(p);
            NodoAST *nodo = tm_nodo_nuovo(N_AGGIORNA, posizione);
            nodo->bersaglio = tm_nodo_nuovo(N_RIFERIMENTO, posizione);
            nodo->bersaglio->testo = nome;
            nodo->espressione = espressione(p);
            consuma_fine_riga(p);
            return nodo;
        }
        NodoAST *nodo = tm_nodo_nuovo(N_ESPRESSIONE_ISTRUZIONE, posizione);
        nodo->espressione = espressione(p);
        consuma_fine_riga(p);
        return nodo;
    }
    const char *parola = t->valore;
    if (strcmp(parola, "mostra") == 0) return istruzione_mostra(p);
    if (strcmp(parola, "aggiorna") == 0) return istruzione_aggiorna(p);
    if (strcmp(parola, "applica") == 0) return istruzione_applica(p);
    if (strcmp(parola, "esegui") == 0) return istruzione_esegui(p);
    if (strcmp(parola, "se") == 0) return istruzione_se(p);
    if (strcmp(parola, "scegli") == 0) return istruzione_scegli(p);
    if (strcmp(parola, "per") == 0) return istruzione_per(p);
    if (strcmp(parola, "ripeti") == 0) return istruzione_ripeti(p);
    if (strcmp(parola, "mentre") == 0) return istruzione_mentre(p);
    if (strcmp(parola, "prova") == 0) return istruzione_prova(p);
    if (strcmp(parola, "lancia") == 0) return istruzione_lancia(p);
    if (strcmp(parola, "attendi") == 0) return istruzione_attendi(p);
    if (strcmp(parola, "sospendi") == 0) return istruzione_sospendi(p);
    if (strcmp(parola, "ferma") == 0) {
        Posizione posizione = avanza(p)->posizione;
        consuma_fine_riga(p);
        return tm_nodo_nuovo(N_FERMA, posizione);
    }
    if (strcmp(parola, "continua") == 0) {
        Posizione posizione = avanza(p)->posizione;
        consuma_fine_riga(p);
        return tm_nodo_nuovo(N_CONTINUA, posizione);
    }
    if (strcmp(parola, "restituisci") == 0) {
        Posizione posizione = avanza(p)->posizione;
        NodoAST *nodo = tm_nodo_nuovo(N_RESTITUISCI, posizione);
        if (!e_fine_riga(p)) nodo->espressione = espressione(p);
        consuma_fine_riga(p);
        return nodo;
    }
    if (strcmp(parola, "chiudi") == 0) {
        Posizione posizione = avanza(p)->posizione;
        if (e_parola(p, "risorsa")) {
            avanza(p);
            NodoAST *nodo = tm_nodo_nuovo(N_CHIUDI_RISORSA, posizione);
            nodo->testo = consuma_identificatore(p, "il nome della risorsa");
            consuma_fine_riga(p);
            return nodo;
        }
        tm_errore_imposta_sorgente(p->sorgente);
        tm_errore_lancia("TR-0207", posizione,
                         "Rimuovere la riga oppure controllare l'indentazione del blocco che si "
                         "intendeva chiudere.",
                         "«chiudi» compare senza un blocco aperto corrispondente.");
    }
    /* una parola riservata usata come nome: «campo = …», «chiave(…)» */
    Token *successivo = scosta(p, 1);
    if (successivo->genere == TK_OPERATORE &&
        (strcmp(successivo->valore, "=") == 0 || strcmp(successivo->valore, "(") == 0) &&
        strcmp(parola, "se") != 0 && strcmp(parola, "scegli") != 0 &&
        strcmp(parola, "ogni") != 0 && strcmp(parola, "intreccia") != 0 &&
        strcmp(parola, "esegui") != 0) {
        Posizione posizione = t->posizione;
        char *nome = tm_strdup(parola);
        avanza(p);
        if (strcmp(successivo->valore, "=") == 0) {
            avanza(p);
            NodoAST *nodo = tm_nodo_nuovo(N_AGGIORNA, posizione);
            nodo->bersaglio = tm_nodo_nuovo(N_RIFERIMENTO, posizione);
            nodo->bersaglio->testo = nome;
            nodo->espressione = espressione(p);
            consuma_fine_riga(p);
            return nodo;
        }
        NodoAST *nodo = tm_nodo_nuovo(N_ESPRESSIONE_ISTRUZIONE, posizione);
        nodo->espressione = livello_postfisso(p);
        consuma_fine_riga(p);
        return nodo;
    }
    if (strcmp(parola, "se") == 0 || strcmp(parola, "scegli") == 0 || strcmp(parola, "ogni") == 0) {
        Posizione posizione = t->posizione;
        NodoAST *nodo = tm_nodo_nuovo(N_ESPRESSIONE_ISTRUZIONE, posizione);
        nodo->espressione = espressione(p);
        consuma_fine_riga(p);
        return nodo;
    }
    errore_atteso(p, "l'inizio di un'istruzione");
    return NULL;
}

static NodoAST *istruzione_ricevi(Parser *p) {
    Posizione posizione = avanza(p)->posizione;
    NodoAST *nodo = tm_nodo_nuovo(N_RICEVI, posizione);
    nodo->testo = consuma_identificatore(p, "il nome della richiesta");
    consuma_fine_riga(p);
    return nodo;
}

static NodoAST *istruzione_rispondi(Parser *p) {
    Posizione posizione = avanza(p)->posizione;
    NodoAST *nodo = tm_nodo_nuovo(N_RISPOSTI, posizione);
    if (!e_fine_riga(p)) {
        static const struct {
            const char *nome;
            const char *tipo;
        } TIPI[] = {
            {"testo", "text/plain; charset=utf-8"},
            {"html", "text/html; charset=utf-8"},
            {"json", "application/json; charset=utf-8"},
            {"binario", "application/octet-stream"},
            {"file", "application/octet-stream"},
        };
        if (corrente(p)->genere == TK_IDENTIFICATORE || corrente(p)->genere == TK_PAROLA) {
            for (size_t i = 0; i < sizeof(TIPI) / sizeof(TIPI[0]); i++) {
                if (strcmp(corrente(p)->valore, TIPI[i].nome) == 0) {
                    nodo->testo = tm_strdup(TIPI[i].tipo);
                    avanza(p);
                    break;
                }
            }
        }
        nodo->espressione = espressione(p);
    }
    consuma_fine_riga(p);
    return nodo;
}

/* ============================================================================ dispaccio */
static NodoAST *dichiarazione_o_istruzione(Parser *p) {
    Token *t = corrente(p);
    if (t->genere == TK_IDENTIFICATORE && strcmp(t->valore, "contratto") == 0 &&
        scosta(p, 1)->genere == TK_IDENTIFICATORE)
        return dichiarazione_contratto(p);
    if (comando_contestuale(p, "servizio")) return dichiarazione_servizio(p);
    if (comando_contestuale(p, "ricevi")) return istruzione_ricevi(p);
    if (comando_contestuale(p, "rispondi")) return istruzione_rispondi(p);
    if (comando_contestuale(p, "percorso")) return percorso_servizio(p);
    if (t->genere != TK_PAROLA) return istruzione_semplice(p);
    const char *parola = t->valore;
    if (strcmp(parola, "usa") == 0) return importazione_o_risorsa(p);
    if (strcmp(parola, "esporta") == 0) return esportazione(p);
    if (strcmp(parola, "filo") == 0) return dichiarazione_filo(p);
    if (strcmp(parola, "fili") == 0) return blocco_fili(p);
    if (strcmp(parola, "nodo") == 0) return dichiarazione_nodo(p);
    if (strcmp(parola, "motivo") == 0) return dichiarazione_motivo(p, 0);
    if (strcmp(parola, "azione") == 0) return dichiarazione_motivo(p, 1);
    if (strcmp(parola, "struttura") == 0) return dichiarazione_struttura(p);
    if (strcmp(parola, "tela") == 0) return dichiarazione_tela(p);
    if (strcmp(parola, "risorsa") == 0) return dichiarazione_risorsa(p);
    if (strcmp(parola, "chiudi") == 0 &&
        (scosta(p, 1)->genere == TK_PAROLA && strcmp(scosta(p, 1)->valore, "risorsa") == 0))
        return istruzione_semplice(p);
    if (strcmp(parola, "chiudi") == 0) {
        Token *prossimo = scosta(p, 1);
        (void)prossimo;
        tm_errore_imposta_sorgente(p->sorgente);
        tm_errore_lancia("TR-0207", t->posizione,
                         "Rimuovere la riga oppure controllare l'indentazione del blocco che si "
                         "intendeva chiudere.",
                         "«chiudi» compare senza un blocco aperto corrispondente.");
    }
    return istruzione_semplice(p);
}

static void chiudi_con_nome(Parser *p, const char *atteso, int livello, int facoltativo) {
    salta_fini_riga(p);
    while (e_dedentazione(p) && corrente(p)->livello >= livello) avanza(p);
    salta_fini_riga(p);
    if (e_parola(p, "chiudi")) {
        int indice = p->indice;
        Posizione posizione = avanza(p)->posizione;
        if (corrente(p)->genere == TK_IDENTIFICATORE || corrente(p)->genere == TK_PAROLA) {
            const char *nome = corrente(p)->valore;
            if (strcmp(nome, atteso) != 0 && facoltativo) {
                p->indice = indice;
                return;
            }
            if (strcmp(nome, atteso) != 0) {
                tm_errore_imposta_sorgente(p->sorgente);
                tm_errore_lancia("TR-0208", posizione,
                                 tm_formatta("Scrivere «chiudi %s» oppure rimuovere l'etichetta.",
                                             atteso),
                                 "L'etichetta di chiusura «chiudi %s» non corrisponde al blocco "
                                 "aperto («%s»).",
                                 nome, atteso);
            }
            avanza(p);
        }
        consuma_fine_riga(p);
        return;
    }
    if (e_dedentazione(p)) avanza(p);
}

/* ============================================================================ ingresso */
static char **dividi_righe(const char *testo, int *quante) {
    int quanti = 0, capacita = 16;
    char **righe = tm_alloc(sizeof(char *) * (size_t)capacita);
    const char *inizio = testo;
    for (;;) {
        const char *fine = inizio;
        while (*fine && *fine != '\n') fine++;
        if (quanti == capacita) {
            capacita *= 2;
            righe = tm_realloc(righe, sizeof(char *) * (size_t)capacita);
        }
        righe[quanti++] = tm_strndup(inizio, (size_t)(fine - inizio));
        if (*fine == '\0') break;
        inizio = fine + 1;
    }
    *quante = quanti;
    return righe;
}

static Programma *analizza_interno(const char *sorgente, const char *nome_file);

Programma *tm_analizza(const char *sorgente, const char *nome_file) {
    /* la guardia intercetta gli errori lessicali e sintattici: senza di essa un errore
       farebbe proseguire il parser sul token sbagliato */
    Programma *risultato = NULL;
    TmGuardia guardia;
    tm_guardia_entra(&guardia);
    if (setjmp(guardia.salto) == 0) {
        risultato = analizza_interno(sorgente, nome_file);
        tm_guardia_esci(&guardia);
        return risultato;
    }
    tm_guardia_esci(&guardia);
    return NULL;
}

static Programma *analizza_interno(const char *sorgente, const char *nome_file) {
    int quanti = 0;
    Token *token = tm_lessico(sorgente, nome_file, &quanti);
    if (tm_errore_attivo()) {
        tm_token_rilascia(token, quanti);
        return NULL;
    }
    Parser p;
    memset(&p, 0, sizeof(p));
    p.token = token;
    p.quanti = quanti;
    p.indice = 0;
    p.sorgente = sorgente;
    p.nome_file = nome_file;
    tm_errore_imposta_sorgente(sorgente);
    tipi_utente_azzera();
    nomi_dichiarati_azzera();
    Programma *programma = tm_alloc(sizeof(Programma));
    programma->sorgente = tm_strdup(sorgente);
    programma->nome_file = tm_strdup(nome_file);
    programma->righe = dividi_righe(sorgente, &programma->quante_righe);
    Elenco dichiarazioni = {0}, istruzioni = {0}, tele = {0};
    while (!e_fine(&p)) {
        salta_fini_riga(&p);
        if (e_fine(&p)) break;
        if (corrente(&p)->genere == TK_INDENTAZIONE || corrente(&p)->genere == TK_DEDENTAZIONE) {
            avanza(&p);
            continue;
        }
        NodoAST *nodo = dichiarazione_o_istruzione(&p);
        if (nodo == NULL) break;
        if (nodo->genere == N_DICHIARAZIONE_TELA) {
            elenco_aggiungi(&tele, nodo);
            for (int i = 0; i < nodo->quanti_figli; i++) {
                NodoAST *voce = nodo->figli[i];
                switch (voce->genere) {
                    case N_DICHIARAZIONE_FILO:
                    case N_DICHIARAZIONE_NODO:
                    case N_DICHIARAZIONE_MOTIVO:
                    case N_DICHIARAZIONE_STRUTTURA:
                    case N_DICHIARAZIONE_SERVIZIO:
                    case N_DICHIARAZIONE_RISORSA:
                    case N_IMPORTAZIONE:
                    case N_ESPORTAZIONE:
                    case N_BLOCCO:
                        elenco_aggiungi(&dichiarazioni, voce);
                        break;
                    default:
                        elenco_aggiungi(&istruzioni, voce);
                        break;
                }
            }
            continue;
        }
        switch (nodo->genere) {
            case N_DICHIARAZIONE_FILO:
            case N_DICHIARAZIONE_NODO:
            case N_DICHIARAZIONE_MOTIVO:
            case N_DICHIARAZIONE_STRUTTURA:
            case N_DICHIARAZIONE_SERVIZIO:
            case N_DICHIARAZIONE_RISORSA:
            case N_IMPORTAZIONE:
            case N_ESPORTAZIONE:
            case N_BLOCCO:
            case N_DICHIARAZIONE_CONTRATTO:
                elenco_aggiungi(&dichiarazioni, nodo);
                break;
            default:
                elenco_aggiungi(&istruzioni, nodo);
                break;
        }
    }
    programma->dichiarazioni = dichiarazioni.voci;
    programma->quanti_dichiarazioni = dichiarazioni.quante;
    programma->istruzioni = istruzioni.voci;
    programma->quanti_istruzioni = istruzioni.quante;
    programma->tele = tele.voci;
    programma->quante_tele = tele.quante;
    tipi_utente_azzera();
    nomi_dichiarati_azzera();
    tm_token_rilascia(token, quanti);
    return programma;
}

void tm_programma_rilascia(Programma *programma) {
    if (programma == NULL) return;
    for (int i = 0; i < programma->quanti_dichiarazioni; i++)
        tm_nodo_rilascia(programma->dichiarazioni[i]);
    for (int i = 0; i < programma->quanti_istruzioni; i++)
        tm_nodo_rilascia(programma->istruzioni[i]);
    /* le tele condividono i figli con le liste precedenti: si libera solo il nodo contenitore */
    for (int i = 0; i < programma->quante_tele; i++) {
        NodoAST *tela = programma->tele[i];
        free(tela->figli);
        free(tela->nomi);
        free(tela->testo);
        free(tela);
    }
    free(programma->dichiarazioni);
    free(programma->istruzioni);
    free(programma->tele);
    for (int i = 0; i < programma->quante_righe; i++) free(programma->righe[i]);
    free(programma->righe);
    free((char *)programma->sorgente);
    free((char *)programma->nome_file);
    free(programma);
}

/*  Trama — motore di esecuzione.

    Coordina analisi, rete di tessitura e valutazione:

    * registra fili, nodi, motivi, strutture e biblioteche;
    * esegue le istruzioni procedurali nell'ordine in cui compaiono;
    * valuta i nodi *a richiesta*, con cache, rilevazione dei cicli e raccolta delle dipendenze;
    * applica i motivi creando istanze isolate;
    * fa rispettare il confine tra nodi puri e azioni con effetti;
    * offre le operazioni che la libreria standard usa (accesso a campi, iterazione, chiamate).

    Il motore esegue direttamente l'albero sintattico: non traduce il programma in un altro
    linguaggio e non usa valutazione dinamica di codice.
*/
#include "trama.h"

#include <math.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ============================================================================ interruzione */
/*: Ctrl-C nella console. L'handler del segnale registra la richiesta; il motore la
    controlla al confine di ogni istruzione e abbandona il blocco in corso con un errore
    interno che la console riconosce e non stampa come diagnosi. */
static volatile sig_atomic_t interruzione_richiesta = 0;

void tm_interruzione_imposta(void) { interruzione_richiesta = 1; }
void tm_interruzione_azzera(void) { interruzione_richiesta = 0; }
int tm_interruzione_attiva(void) { return interruzione_richiesta != 0; }

/* ============================================================================ segnali interni */
typedef struct {
    int genere; /* 0 = ferma, 1 = continua, 2 = restituisci */
    Valore *valore;
} Segnale;

static Segnale segnale_corrente;
static int segnale_attivo = 0;

static void segnale_invia(int genere, Valore *valore) {
    if (!segnale_attivo) {
        segnale_attivo = 1;
        segnale_corrente.genere = genere;
        segnale_corrente.valore = valore;
    }
    tm_errore_lancia_senza_posizione("TR-0000", "segnale interno");
}

static void segnale_azzera(void) {
    segnale_attivo = 0;
    segnale_corrente.genere = -1;
    segnale_corrente.valore = NULL;
}

/* ============================================================================ ambiti */
static Ambito *ambito_nuovo(const char *nome, Ambito *padre) {
    Ambito *a = tm_alloc(sizeof(Ambito));
    a->nome = tm_strdup(nome ? nome : "ambito");
    a->padre = padre;
    return a;
}

static Legame *legame_cerca(Ambito *ambito, const char *nome) {
    for (Ambito *a = ambito; a != NULL; a = a->padre)
        for (Legame *l = a->legami; l != NULL; l = l->successivo)
            if (strcmp(l->nome, nome) == 0) return l;
    return NULL;
}

/*: come legame_cerca, ma solo nell'ambito indicato (senza risalire ai padri) */
static Legame *legame_locale(Ambito *ambito, const char *nome) {
    for (Legame *l = ambito->legami; l != NULL; l = l->successivo)
        if (strcmp(l->nome, nome) == 0) return l;
    return NULL;
}

static Legame *legame_aggiungi(Ambito *ambito, const char *nome) {
    Legame *l = legame_locale(ambito, nome);
    if (l != NULL) return l;
    l = tm_alloc(sizeof(Legame));
    l->nome = tm_strdup(nome);
    l->successivo = ambito->legami;
    ambito->legami = l;
    return l;
}

/*: Assegna un valore a un legame trattenendone un riferimento: gli ambiti e i legami
    condividono valori (fili, elementi di collezione), e senza trattenere il riferimento
    l'uscita da un blocco libererebbe un valore ancora vivo altrove. */
static void legame_imposta(Legame *legame, Valore *valore) {
    if (legame == NULL) return;
    if (valore != NULL) tm_valore_trattieni(valore);
    tm_valore_rilascia(legame->valore);
    legame->valore = valore;
}

static void ambito_rilascia(Ambito *ambito) {
    if (ambito == NULL) return;
    Legame *l = ambito->legami;
    while (l != NULL) {
        Legame *successivo = l->successivo;
        free(l->nome);
        free(l->nome_filo);
        free(l->nome_nodo);
        tm_valore_rilascia(l->valore);
        free(l);
        l = successivo;
    }
    free(ambito->nome);
    free(ambito);
}

/* ============================================================================ rete: fili */
static Filo *rete_cerca_filo(Rete *rete, const char *nome) {
    for (int i = 0; i < rete->quanti_fili; i++)
        if (strcmp(rete->fili[i]->nome, nome) == 0) return rete->fili[i];
    return NULL;
}

static NodoRete *rete_cerca_nodo(Rete *rete, const char *nome) {
    for (int i = 0; i < rete->quanti_nodi; i++)
        if (strcmp(rete->nodi[i]->nome, nome) == 0) return rete->nodi[i];
    return NULL;
}

static void rete_aggiungi_filo(Rete *rete, Filo *filo) {
    if (rete->quanti_fili == rete->stabilita_fili) {
        rete->stabilita_fili = rete->stabilita_fili ? rete->stabilita_fili * 2 : 8;
        rete->fili = tm_realloc(rete->fili, sizeof(Filo *) * (size_t)rete->stabilita_fili);
    }
    rete->fili[rete->quanti_fili++] = filo;
}

static void rete_aggiungi_nodo(Rete *rete, NodoRete *nodo) {
    if (rete->quanti_nodi == rete->stabilita_nodi) {
        rete->stabilita_nodi = rete->stabilita_nodi ? rete->stabilita_nodi * 2 : 8;
        rete->nodi = tm_realloc(rete->nodi, sizeof(NodoRete *) * (size_t)rete->stabilita_nodi);
    }
    rete->nodi[rete->quanti_nodi++] = nodo;
}

/* ============================================================================ indice dipendenze */
static int indice_sorgente(Rete *rete, const char *nome) {
    for (int i = 0; i < rete->quante_sorgenti; i++)
        if (strcmp(rete->sorgenti[i], nome) == 0) return i;
    if (rete->quante_sorgenti == rete->stabilita_sorgenti) {
        rete->stabilita_sorgenti = rete->stabilita_sorgenti ? rete->stabilita_sorgenti * 2 : 16;
        rete->sorgenti =
            tm_realloc(rete->sorgenti, sizeof(char *) * (size_t)rete->stabilita_sorgenti);
        rete->lettori =
            tm_realloc(rete->lettori, sizeof(char **) * (size_t)rete->stabilita_sorgenti);
        rete->lettori_quanti =
            tm_realloc(rete->lettori_quanti, sizeof(int *) * (size_t)rete->stabilita_sorgenti);
        for (int i = rete->quante_sorgenti; i < rete->stabilita_sorgenti; i++) {
            rete->sorgenti[i] = NULL;
            rete->lettori[i] = NULL;
            rete->lettori_quanti[i] = NULL;
        }
    }
    int indice = rete->quante_sorgenti++;
    rete->sorgenti[indice] = tm_strdup(nome);
    rete->lettori[indice] = NULL;
    rete->lettori_quanti[indice] = tm_alloc(sizeof(int));
    rete->lettori_quanti[indice][0] = 0;
    return indice;
}

static int indice_quanti(Rete *rete, int indice) {
    if (indice < 0 || rete->lettori_quanti[indice] == NULL) return 0;
    return rete->lettori_quanti[indice][0];
}

static int indice_contiene(Rete *rete, int indice, const char *lettore) {
    if (indice < 0) return 0;
    int quanti = indice_quanti(rete, indice);
    for (int i = 0; i < quanti; i++)
        if (strcmp(rete->lettori[indice][i], lettore) == 0) return 1;
    return 0;
}

static void indice_aggiungi(Rete *rete, const char *sorgente, const char *lettore) {
    int indice = indice_sorgente(rete, sorgente);
    if (indice_contiene(rete, indice, lettore)) return;
    int quanti = indice_quanti(rete, indice);
    rete->lettori[indice] =
        tm_realloc(rete->lettori[indice], sizeof(char *) * (size_t)(quanti + 1));
    rete->lettori[indice][quanti] = tm_strdup(lettore);
    rete->lettori_quanti[indice][0] = quanti + 1;
}

static void indice_rimuovi(Rete *rete, const char *sorgente, const char *lettore) {
    for (int i = 0; i < rete->quante_sorgenti; i++) {
        if (strcmp(rete->sorgenti[i], sorgente) != 0) continue;
        int quanti = indice_quanti(rete, i);
        for (int j = 0; j < quanti; j++) {
            if (strcmp(rete->lettori[i][j], lettore) == 0) {
                free(rete->lettori[i][j]);
                for (int k = j; k < quanti - 1; k++) rete->lettori[i][k] = rete->lettori[i][k + 1];
                rete->lettori_quanti[i][0] = quanti - 1;
                return;
            }
        }
        return;
    }
}

/* ============================================================================ motore: creazione */
static void rete_inizializza(Rete *rete) { memset(rete, 0, sizeof(*rete)); }

Motore *tm_motore_nuovo(Programma *programma) {
    Motore *motore = tm_alloc(sizeof(Motore));
    rete_inizializza(&motore->rete);
    motore->programma = programma;
    motore->ambito_radice = ambito_nuovo("principale", NULL);
    motore->ambito = motore->ambito_radice;
    motore->uscita = stdout;
    motore->contesto_procedurale = 1;
    motore->interattivo = 0;
    motore->ultima_riga = tm_strdup("");
    segnale_azzera();
    tm_errore_imposta_sorgente(programma ? programma->sorgente : "");
    tm_preludio_registra(motore);
    tm_registra_biblioteche(motore);
    return motore;
}

/*: Imposta gli argomenti della riga di comando visibili a «sistema.argomenti()».
    La lista è una copia: il motore la libera insieme al resto dello stato. */
void tm_motore_imposta_argomenti(Motore *motore, int quanti, char **argomenti) {
    for (int i = 0; i < motore->quanti_argomenti; i++) free(motore->argomenti[i]);
    free(motore->argomenti);
    motore->argomenti = NULL;
    motore->quanti_argomenti = 0;
    if (quanti <= 0) return;
    motore->argomenti = tm_alloc(sizeof(char *) * (size_t)quanti);
    for (int i = 0; i < quanti; i++)
        motore->argomenti[i] = tm_strdup(argomenti[i] != NULL ? argomenti[i] : "");
    motore->quanti_argomenti = quanti;
}

static void rete_rilascia(Rete *rete) {
    for (int i = 0; i < rete->quanti_fili; i++) {
        free(rete->fili[i]->nome);
        free(rete->fili[i]->tipo_annotato);
        tm_valore_rilascia(rete->fili[i]->valore);
        free(rete->fili[i]);
    }
    free(rete->fili);
    for (int i = 0; i < rete->quanti_nodi; i++) {
        NodoRete *n = rete->nodi[i];
        free(n->nome);
        tm_valore_rilascia(n->valore);
        for (int j = 0; j < n->quante_dipendenze; j++) free(n->dipendenze[j]);
        free(n->dipendenze);
        free(n->versioni);
        if (n->ha_errore) {
            free(n->errore.messaggio);
            free(n->errore.suggerimento);
            free(n->errore.riga_sorgente);
        }
        free(n);
    }
    free(rete->nodi);
    for (int i = 0; i < rete->quante_sorgenti; i++) {
        free(rete->sorgenti[i]);
        int quanti = (rete->lettori_quanti && rete->lettori_quanti[i]) ? rete->lettori_quanti[i][0] : 0;
        for (int j = 0; j < quanti; j++) free(rete->lettori[i][j]);
        free(rete->lettori[i]);
        if (rete->lettori_quanti) free(rete->lettori_quanti[i]);
    }
    free(rete->sorgenti);
    free(rete->lettori);
    free(rete->lettori_quanti);
}

void tm_motore_rilascia(Motore *motore) {
    if (motore == NULL) return;
    rete_rilascia(&motore->rete);
    /* gli ambiti hanno struttura ad albero: si liberano i figli espliciti, poi la radice */
    ambito_rilascia(motore->ambito_radice);
    for (int i = 0; i < motore->quanti_motivi; i++) {
        free(motore->motivi[i]->nome);
        free(motore->motivi[i]);
    }
    free(motore->motivi);
    for (int i = 0; i < motore->quante_strutture; i++) {
        free(motore->strutture[i]->nome);
        free(motore->strutture[i]);
    }
    free(motore->strutture);
    for (int i = 0; i < motore->quante_biblioteche; i++) {
        BibliotecaC *b = motore->biblioteche[i];
        for (int j = 0; j < b->quante_funzioni; j++) {
            free(b->nomi_funzioni[j]);
            if (b->funzioni[j]) tm_valore_rilascia(b->funzioni[j]);
        }
        free(b->funzioni);
        free(b->nomi_funzioni);
        for (int j = 0; j < b->quante_costanti; j++) {
            free(b->costanti[j].nome);
            tm_valore_rilascia(b->costanti[j].valore);
        }
        free(b->costanti);
        free(b->nome);
        free(b);
    }
    free(motore->biblioteche);
    for (int i = 0; i < motore->quanti_moduli_importati; i++) free(motore->moduli_importati[i]);
    free(motore->moduli_importati);
    free(motore->righe_uscita);
    free(motore->in_esecuzione);
    for (int i = 0; i < motore->letture_aperte; i++) {
        for (int j = 0; j < motore->letture_quante[i]; j++) free(motore->letture_nomi[i][j]);
        free(motore->letture_nomi[i]);
        free(motore->letture_versioni[i]);
    }
    free(motore->letture_nomi);
    free(motore->letture_versioni);
    free(motore->letture_quante);
    free(motore->letture_stabilita);
    free(motore->cartella_lavoro);
    for (int i = 0; i < motore->quanti_argomenti; i++) free(motore->argomenti[i]);
    free(motore->argomenti);
    free(motore->ultima_riga);
    for (int i = 0; i < motore->quante_idempotenze; i++) {
        free(motore->chiavi_idempotenza[i]);
        tm_valore_rilascia(motore->risultati_idempotenza[i]);
    }
    free(motore->chiavi_idempotenza);
    free(motore->risultati_idempotenza);
    free(motore);
}

/* ============================================================================ uscita */
void tm_motore_scrivi(Motore *motore, const char *testo) {
    if (motore->uscita != NULL) {
        fputs(testo, motore->uscita);
        fputc('\n', motore->uscita);
        fflush(motore->uscita);
    }
    motore->righe_uscita =
        tm_realloc(motore->righe_uscita, sizeof(char *) * (size_t)(motore->quante_righe_uscita + 1));
    motore->righe_uscita[motore->quante_righe_uscita++] = tm_strdup(testo);
}

/* ============================================================================ letture */
static void lettura_apri(Motore *motore, const char *nodo) {
    if (motore->letture_aperte == motore->stabilita_letture) {
        motore->stabilita_letture = motore->stabilita_letture ? motore->stabilita_letture * 2 : 16;
        motore->letture_nomi = tm_realloc(motore->letture_nomi,
                                          sizeof(char **) * (size_t)motore->stabilita_letture);
        motore->letture_versioni = tm_realloc(
            motore->letture_versioni, sizeof(long long *) * (size_t)motore->stabilita_letture);
        motore->letture_quante =
            tm_realloc(motore->letture_quante, sizeof(int) * (size_t)motore->stabilita_letture);
        motore->letture_stabilita =
            tm_realloc(motore->letture_stabilita, sizeof(int) * (size_t)motore->stabilita_letture);
    }
    int indice = motore->letture_aperte++;
    motore->letture_nomi[indice] = NULL;
    motore->letture_versioni[indice] = NULL;
    motore->letture_quante[indice] = 0;
    motore->letture_stabilita[indice] = 0;
    if (motore->quanti_in_esecuzione == motore->stabilita_in_esecuzione) {
        motore->stabilita_in_esecuzione =
            motore->stabilita_in_esecuzione ? motore->stabilita_in_esecuzione * 2 : 16;
        motore->in_esecuzione = tm_realloc(
            motore->in_esecuzione, sizeof(char *) * (size_t)motore->stabilita_in_esecuzione);
    }
    motore->in_esecuzione[motore->quanti_in_esecuzione++] = tm_strdup(nodo);
}

static void lettura_chiudi(Motore *motore, char ***nomi, long long **versioni, int *quanti) {
    int indice = motore->letture_aperte - 1;
    if (indice < 0) {
        *nomi = NULL;
        *versioni = NULL;
        *quanti = 0;
        return;
    }
    *nomi = motore->letture_nomi[indice];
    *versioni = motore->letture_versioni[indice];
    *quanti = motore->letture_quante[indice];
    motore->letture_aperte--;
    if (motore->quanti_in_esecuzione > 0) {
        motore->quanti_in_esecuzione--;
        free(motore->in_esecuzione[motore->quanti_in_esecuzione]);
    }
}

static void lettura_registra(Motore *motore, const char *sorgente, long long versione) {
    if (motore->letture_aperte == 0) return;
    int indice = motore->letture_aperte - 1;
    for (int i = 0; i < motore->letture_quante[indice]; i++) {
        if (strcmp(motore->letture_nomi[indice][i], sorgente) == 0) {
            motore->letture_versioni[indice][i] = versione;
            return;
        }
    }
    if (motore->letture_quante[indice] == motore->letture_stabilita[indice]) {
        motore->letture_stabilita[indice] = motore->letture_stabilita[indice]
                                                ? motore->letture_stabilita[indice] * 2
                                                : 8;
        motore->letture_nomi[indice] =
            tm_realloc(motore->letture_nomi[indice],
                       sizeof(char *) * (size_t)motore->letture_stabilita[indice]);
        motore->letture_versioni[indice] =
            tm_realloc(motore->letture_versioni[indice],
                       sizeof(long long) * (size_t)motore->letture_stabilita[indice]);
    }
    int posizione = motore->letture_quante[indice]++;
    motore->letture_nomi[indice][posizione] = tm_strdup(sorgente);
    motore->letture_versioni[indice][posizione] = versione;
}

/* ============================================================================ lettura fili */
static Valore *rete_leggi_filo(Motore *motore, const char *nome, Posizione posizione) {
    Filo *filo = rete_cerca_filo(&motore->rete, nome);
    if (filo == NULL) {
        tm_errore_lancia("TR-0403", posizione,
                         "Dichiarare il filo prima di utilizzarlo, oppure controllare l'ortografia.",
                         "Il filo «%s» non è stato dichiarato.", nome);
    }
    lettura_registra(motore, nome, filo->versione);
    return filo->valore;
}

/* ============================================================================ fili */
static int filo_fisso_errore(Posizione posizione, const char *nome) {
    tm_errore_lancia("TR-0310", posizione,
                     "Rimuovere «fisso» dalla dichiarazione se il valore deve cambiare.",
                     "Il filo «%s» è dichiarato fisso e non può essere aggiornato.", nome);
    return 0;
}

static void rete_invalida_nodo(Rete *rete, const char *nome) {
    NodoRete *nodo = rete_cerca_nodo(rete, nome);
    if (nodo == NULL) return;
    if (nodo->stato == STATO_SPORCO) return;
    nodo->stato = STATO_SPORCO;
    rete->invalidazioni++;
}

static void rete_invalida_discendenti(Rete *rete, const char *sorgente, int profondita) {
    if (profondita > 512) return;
    for (int i = 0; i < rete->quante_sorgenti; i++) {
        if (strcmp(rete->sorgenti[i], sorgente) != 0) continue;
        int quanti = rete->lettori_quanti[i] ? rete->lettori_quanti[i][0] : 0;
        for (int j = 0; j < quanti; j++) {
            NodoRete *nodo = rete_cerca_nodo(rete, rete->lettori[i][j]);
            if (nodo == NULL) continue;
            int era_sporco = nodo->stato == STATO_SPORCO;
            rete_invalida_nodo(rete, nodo->nome);
            if (!era_sporco) rete_invalida_discendenti(rete, nodo->nome, profondita + 1);
        }
        return;
    }
}

void tm_motore_aggiorna_filo(Motore *motore, const char *nome, Valore *valore, Posizione posizione) {
    Filo *filo = rete_cerca_filo(&motore->rete, nome);
    if (filo == NULL) {
        tm_errore_lancia("TR-0403", posizione, "Dichiarare il filo prima di aggiornarlo.",
                         "Il filo «%s» non è stato dichiarato.", nome);
    }
    if (filo->fisso) filo_fisso_errore(posizione, nome);
    tm_valore_rilascia(filo->valore);
    filo->valore = valore;
    filo->versione++;
    rete_invalida_discendenti(&motore->rete, nome, 0);
}

/* ============================================================================ registrazione */
static void registra_sorgente_filo(Motore *motore, const char *nome, Valore *valore,
                                   const char *tipo, int fisso, Posizione posizione) {
    if (rete_cerca_filo(&motore->rete, nome) != NULL) {
        tm_errore_lancia("TR-0204", posizione,
                         "La dichiarazione precedente usa lo stesso nome.",
                         "Il filo «%s» è già stato dichiarato.", nome);
    }
    Filo *filo = tm_alloc(sizeof(Filo));
    filo->nome = tm_strdup(nome);
    filo->valore = valore ? valore : tm_valore_nullo();
    filo->tipo_annotato = tipo ? tm_strdup(tipo) : NULL;
    filo->fisso = fisso;
    filo->posizione = posizione;
    rete_aggiungi_filo(&motore->rete, filo);
    Legame *legame = legame_aggiungi(motore->ambito, nome);
    legame->è_filo = 1;
    legame->nome_filo = tm_strdup(nome);
    legame->fisso = fisso;
}

static int tipo_compatibile(Valore *valore, NodoAST *tipo);

static char *nome_tipo(NodoAST *tipo) {
    if (tipo == NULL) return NULL;
    return tipo->testo ? tm_strdup(tipo->testo) : tm_strdup("qualsiasi");
}

static void verifica_tipo_filo(Motore *motore, NodoAST *dichiarazione, Valore *valore) {
    (void)motore;
    if (dichiarazione->tipo == NULL) return;
    if (!tipo_compatibile(valore, dichiarazione->tipo)) {
        char *testo = tm_valore_testo_di(valore);
        tm_errore_lancia("TR-0303", dichiarazione->posizione,
                         tm_formatta("Il valore ha tipo «%s».", tm_valore_tipo_nome(valore)),
                         "Il valore %s non è compatibile con il tipo «%s» dichiarato per il filo "
                         "«%s».",
                         testo, tm_tipo_nome(dichiarazione->tipo), dichiarazione->testo);
    }
}

static void registra_dichiarazione(Motore *motore, NodoAST *dichiarazione);

static void registra_filo(Motore *motore, NodoAST *dichiarazione) {
    Valore *valore = NULL;
    if (dichiarazione->valore != NULL) {
        valore = tm_motore_valuta(motore, dichiarazione->valore);
        verifica_tipo_filo(motore, dichiarazione, valore);
    } else {
        valore = tm_valore_nullo();
    }
    char *tipo = nome_tipo(dichiarazione->tipo);
    registra_sorgente_filo(motore, dichiarazione->testo, valore, tipo, dichiarazione->fisso,
                           dichiarazione->posizione);
    free(tipo);
}

static void registra_nodo(Motore *motore, NodoAST *dichiarazione) {
    if (rete_cerca_nodo(&motore->rete, dichiarazione->testo) != NULL ||
        rete_cerca_filo(&motore->rete, dichiarazione->testo) != NULL) {
        tm_errore_lancia("TR-0204", dichiarazione->posizione,
                         "Un filo e un nodo non possono avere lo stesso nome nello stesso ambito.",
                         "Il nome «%s» è già usato.", dichiarazione->testo);
    }
    NodoRete *nodo = tm_alloc(sizeof(NodoRete));
    nodo->nome = tm_strdup(dichiarazione->testo);
    nodo->dichiarazione = dichiarazione;
    nodo->ambito = motore->ambito;
    nodo->posizione = dichiarazione->posizione;
    nodo->stato = STATO_SPORCO;
    rete_aggiungi_nodo(&motore->rete, nodo);
    Legame *legame = legame_aggiungi(motore->ambito, dichiarazione->testo);
    legame->è_nodo = 1;
    legame->nome_nodo = tm_strdup(dichiarazione->testo);
}

static Motivo *cerca_motivo(Motore *motore, const char *nome) {
    for (int i = 0; i < motore->quanti_motivi; i++)
        if (strcmp(motore->motivi[i]->nome, nome) == 0) return motore->motivi[i];
    return NULL;
}

static StrutturaDefinita *cerca_struttura(Motore *motore, const char *nome) {
    for (int i = 0; i < motore->quante_strutture; i++)
        if (strcmp(motore->strutture[i]->nome, nome) == 0) return motore->strutture[i];
    return NULL;
}

static void registra_motivo(Motore *motore, NodoAST *dichiarazione) {
    Motivo *motivo = cerca_motivo(motore, dichiarazione->testo);
    if (motivo == NULL) {
        if (motore->quanti_motivi == motore->stabilita_motivi) {
            motore->stabilita_motivi = motore->stabilita_motivi ? motore->stabilita_motivi * 2 : 8;
            motore->motivi =
                tm_realloc(motore->motivi, sizeof(Motivo *) * (size_t)motore->stabilita_motivi);
        }
        motivo = tm_alloc(sizeof(Motivo));
        motivo->nome = tm_strdup(dichiarazione->testo);
        motore->motivi[motore->quanti_motivi++] = motivo;
    }
    motivo->dichiarazione = dichiarazione;
    Legame *legame = legame_aggiungi(motore->ambito, dichiarazione->testo);
    Valore *valore = tm_valore_nuovo(V_MOTIVO);
    valore->nome = tm_strdup(dichiarazione->testo);
    legame_imposta(legame, valore);
}

static void registra_struttura(Motore *motore, NodoAST *dichiarazione) {
    if (cerca_struttura(motore, dichiarazione->testo) == NULL) {
        if (motore->quante_strutture == motore->stabilita_strutture) {
            motore->stabilita_strutture =
                motore->stabilita_strutture ? motore->stabilita_strutture * 2 : 8;
            motore->strutture = tm_realloc(
                motore->strutture, sizeof(StrutturaDefinita *) * (size_t)motore->stabilita_strutture);
        }
        StrutturaDefinita *struttura = tm_alloc(sizeof(StrutturaDefinita));
        struttura->nome = tm_strdup(dichiarazione->testo);
        struttura->dichiarazione = dichiarazione;
        motore->strutture[motore->quante_strutture++] = struttura;
    }
    Legame *legame = legame_aggiungi(motore->ambito, dichiarazione->testo);
    if (legame->valore == NULL) {
        Valore *valore = tm_valore_nuovo(V_COSTRUTTORE);
        valore->nome = tm_strdup(dichiarazione->testo);
        valore->dati_esterni = dichiarazione;
        legame_imposta(legame, valore);
    }
}

static int modulo_gia_importato(Motore *motore, const char *nome) {
    for (int i = 0; i < motore->quanti_moduli_importati; i++)
        if (strcmp(motore->moduli_importati[i], nome) == 0) return 1;
    return 0;
}

static void importa_modulo(Motore *motore, NodoAST *importazione) {
    const char *percorso = importazione->testo;
    if (tm_libreria_esiste(percorso)) {
        Legame *legame = legame_aggiungi(motore->ambito,
                                         importazione->alias ? importazione->alias : percorso);
        Valore *modulo = tm_valore_nuovo(V_MODULO);
        modulo->nome = tm_strdup(importazione->alias ? importazione->alias : percorso);
        modulo->testo = tm_strdup(percorso);
        legame_imposta(legame, modulo);
        if (motore->quanti_moduli_importati % 8 == 0) {
            motore->moduli_importati = tm_realloc(
                motore->moduli_importati,
                sizeof(char *) * (size_t)(motore->quanti_moduli_importati + 8));
        }
        motore->moduli_importati[motore->quanti_moduli_importati++] = tm_strdup(percorso);
        if (!modulo_gia_importato(motore, percorso)) {
            /* il modulo è già stato caricato dal registro */
        }
        /* come nell'interprete di riferimento, i membri della biblioteca sono disponibili
           sia con il prefisso del modulo sia senza */
        if (importazione->quanti_nomi == 0) {
            Valore **funzioni = NULL;
            char **nomi = NULL;
            int quanti = 0;
            if (tm_libreria_membri(motore, percorso, &funzioni, &nomi, &quanti)) {
                for (int i = 0; i < quanti; i++) {
                    if (legame_cerca(motore->ambito, nomi[i]) != NULL) continue;
                    Legame *l = legame_aggiungi(motore->ambito, nomi[i]);
                    legame_imposta(l, funzioni[i]);
                }
            }
        }
        /* membri importati con «di {…}»: diventano nomi dell'ambito corrente */
        for (int i = 0; i < importazione->quanti_nomi; i++) {
            const char *membro = importazione->nomi[i];
            Valore *funzione = tm_libreria_cerca(motore, percorso, membro);
            if (funzione == NULL) {
                /* come l'interprete di riferimento: senza riga di sorgente, con l'elenco */
                Valore **tutte = NULL;
                char **nomi_membri = NULL;
                int quante = 0;
                char *elenco = tm_strdup("");
                if (tm_libreria_membri(motore, percorso, &tutte, &nomi_membri, &quante)) {
                    for (int k = 0; k < quante; k++) {
                        char *nuovo = tm_formatta("%s%s%s", elenco, elenco[0] ? ", " : "",
                                                  nomi_membri[k]);
                        free(elenco);
                        elenco = nuovo;
                    }
                }
                /* ordina l'elenco alfabeticamente, come l'interprete di riferimento */
                for (int a = 0; a < quante; a++)
                    for (int b = a + 1; b < quante; b++)
                        if (strcmp(nomi_membri[a], nomi_membri[b]) > 0) {
                            char *t = nomi_membri[a];
                            nomi_membri[a] = nomi_membri[b];
                            nomi_membri[b] = t;
                        }
                free(elenco);
                elenco = tm_strdup("");
                for (int k = 0; k < quante; k++) {
                    char *nuovo = tm_formatta("%s%s%s", elenco, elenco[0] ? ", " : "",
                                              nomi_membri[k]);
                    free(elenco);
                    elenco = nuovo;
                }
                char *suggerimento = tm_formatta("Membri disponibili: %s.", elenco);
                free(elenco);
                tm_errore_sopprimi_riga(1);
                tm_errore_lancia("TR-0703", importazione->posizione, suggerimento,
                                 "La biblioteca «%s» non contiene «%s».", percorso, membro);
                tm_errore_sopprimi_riga(0);
            }
            Legame *l = legame_aggiungi(motore->ambito, membro);
            legame_imposta(l, funzione);
        }
        return;
    }
    tm_errore_lancia("TR-0701", importazione->posizione,
                     "Le biblioteche disponibili sono elencate in «trama biblioteche».",
                     "La biblioteca «%s» non esiste.", percorso);
}

static void registra_dichiarazione(Motore *motore, NodoAST *dichiarazione) {
    switch (dichiarazione->genere) {
        case N_DICHIARAZIONE_FILO:
            registra_filo(motore, dichiarazione);
            break;
        case N_DICHIARAZIONE_NODO:
            registra_nodo(motore, dichiarazione);
            break;
        case N_DICHIARAZIONE_MOTIVO:
            registra_motivo(motore, dichiarazione);
            break;
        case N_DICHIARAZIONE_STRUTTURA:
            registra_struttura(motore, dichiarazione);
            break;
        case N_DICHIARAZIONE_RISORSA: {
            Valore *valore = tm_motore_valuta(motore, dichiarazione->espressione);
            if (valore == NULL || valore->tipo != V_RISORSA) {
                tm_errore_lancia("TR-0601", dichiarazione->posizione,
                                 "Usare «apri(…)» della biblioteca archivi.",
                                 "La dichiarazione «risorsa» richiede un valore di tipo risorsa.");
            }
            Legame *legame = legame_aggiungi(motore->ambito, dichiarazione->testo);
            legame_imposta(legame, valore);
            break;
        }
        case N_DICHIARAZIONE_SERVIZIO:
            /* registrato: l'avvio avviene con «servi» o con la CLI */
            break;
        case N_DICHIARAZIONE_TELA:
            for (int i = 0; i < dichiarazione->quanti_figli; i++)
                registra_dichiarazione(motore, dichiarazione->figli[i]);
            break;
        case N_BLOCCO:
            for (int i = 0; i < dichiarazione->quanti_figli; i++)
                registra_dichiarazione(motore, dichiarazione->figli[i]);
            break;
        case N_IMPORTAZIONE:
            importa_modulo(motore, dichiarazione);
            break;
        case N_ESPORTAZIONE:
        case N_DICHIARAZIONE_CONTRATTO:
            break;
        default:
            break;
    }
}

void tm_motore_registra_programma(Motore *motore, Programma *programma) {
    if (programma == NULL) return;
    motore->programma = programma;
    tm_errore_imposta_sorgente(programma->sorgente);
    for (int i = 0; i < programma->quanti_dichiarazioni; i++)
        registra_dichiarazione(motore, programma->dichiarazioni[i]);
    /* le tele contengono dichiarazioni già registrate e istruzioni da eseguire */
}

/* ============================================================================ tipi */
static int tipo_compatibile(Valore *valore, NodoAST *tipo) {
    if (tipo == NULL) return 1;
    const char *nome = tipo->testo;
    if (valore == NULL) valore = tm_valore_nullo();
    if (tipo->facoltativo && valore->tipo == V_NULLO) return 1;
    if (strcmp(nome, "qualsiasi") == 0) return 1;
    if (strcmp(nome, "nullo") == 0) return valore->tipo == V_NULLO;
    if (strcmp(nome, "intero") == 0) return valore->tipo == V_INTERO;
    if (strcmp(nome, "decimale") == 0)
        return valore->tipo == V_DECIMALE || valore->tipo == V_INTERO;
    if (strcmp(nome, "reale") == 0)
        return valore->tipo == V_REALE || valore->tipo == V_DECIMALE || valore->tipo == V_INTERO;
    if (strcmp(nome, "testo") == 0) return valore->tipo == V_TESTO;
    if (strcmp(nome, "logico") == 0) return valore->tipo == V_LOGICO;
    if (strcmp(nome, "lista") == 0) return valore->tipo == V_LISTA;
    if (strcmp(nome, "mappa") == 0) return valore->tipo == V_MAPPA;
    if (strcmp(nome, "insieme") == 0) return valore->tipo == V_INSIEME;
    if (strcmp(nome, "tupla") == 0) return valore->tipo == V_TUPLA;
    if (strcmp(nome, "intervallo") == 0) return valore->tipo == V_INTERVALLO;
    if (strcmp(nome, "data") == 0) return valore->tipo == V_DATA;
    if (strcmp(nome, "istante") == 0) return valore->tipo == V_ISTANTE;
    if (strcmp(nome, "durata") == 0) return valore->tipo == V_DURATA;
    if (strcmp(nome, "binario") == 0) return valore->tipo == V_BINARIO;
    if (strcmp(nome, "esito") == 0) return valore->tipo == V_ESITO;
    if (strcmp(nome, "errore") == 0) return valore->tipo == V_ERRORE;
    if (strcmp(nome, "filo") == 0) return valore->tipo == V_RIFERIMENTO_FILO;
    if (strcmp(nome, "nodo") == 0) return valore->tipo == V_RIFERIMENTO_NODO;
    if (strcmp(nome, "struttura") == 0) return valore->tipo == V_STRUTTURA;
    if (valore->tipo == V_STRUTTURA && valore->nome && strcmp(valore->nome, nome) == 0) return 1;
    /* un tipo utente sconosciuto non blocca l'esecuzione */
    return 1;
}

/* ============================================================================ valutazione */
static Valore *valuta(Motore *motore, NodoAST *nodo);
static Valore *esegui_istruzione(Motore *motore, NodoAST *istruzione);
static Valore *valuta_nodo(Motore *motore, const char *nome, Posizione posizione);
static Valore *valuta_nodo_locale(Motore *motore, NodoRete *nodo, Posizione posizione);
static Valore *chiama(Motore *motore, NodoAST *funzione, Valore **posizionali, int quanti_posizionali,
                      char **nomi, Valore **nominati, int quanti_nominati, Posizione posizione);
static Valore *applica_motivo(Motore *motore, const char *nome, Valore **posizionali,
                             int quanti_posizionali, char **nomi, Valore **nominati,
                             int quanti_nominati, Posizione posizione);
static Valore *accedi_campo(Motore *motore, Valore *oggetto, const char *nome, Posizione posizione);

static Valore *valuta_binaria(Motore *motore, NodoAST *nodo) {
    const char *operatore = nodo->testo;
    if (strcmp(operatore, "e") == 0) {
        Valore *sinistra = valuta(motore, nodo->sinistra);
        if (!tm_valore_verita(sinistra, nodo->sinistra->posizione)) return tm_valore_logico(0);
        Valore *destra = valuta(motore, nodo->destra);
        return tm_valore_logico(tm_valore_verita(destra, nodo->destra->posizione));
    }
    if (strcmp(operatore, "o") == 0) {
        Valore *sinistra = valuta(motore, nodo->sinistra);
        if (tm_valore_verita(sinistra, nodo->sinistra->posizione)) return tm_valore_logico(1);
        Valore *destra = valuta(motore, nodo->destra);
        return tm_valore_logico(tm_valore_verita(destra, nodo->destra->posizione));
    }
    if (strcmp(operatore, "??") == 0) {
        Valore *sinistra = valuta(motore, nodo->sinistra);
        if (sinistra != NULL && sinistra->tipo != V_NULLO) return sinistra;
        return valuta(motore, nodo->destra);
    }
    Valore *a = valuta(motore, nodo->sinistra);
    Valore *b = valuta(motore, nodo->destra);
    if (strcmp(operatore, "=") == 0) return tm_valore_logico(tm_valore_uguale(a, b));
    if (strcmp(operatore, "≠") == 0) return tm_valore_logico(!tm_valore_uguale(a, b));
    if (strcmp(operatore, "<") == 0) return tm_valore_logico(tm_valore_confronta(a, b) < 0);
    if (strcmp(operatore, "<=") == 0) return tm_valore_logico(tm_valore_confronta(a, b) <= 0);
    if (strcmp(operatore, ">") == 0) return tm_valore_logico(tm_valore_confronta(a, b) > 0);
    if (strcmp(operatore, ">=") == 0) return tm_valore_logico(tm_valore_confronta(a, b) >= 0);
    if (strcmp(operatore, "·") == 0) {
        char *testo_a = tm_valore_testo_di(a);
        char *testo_b = tm_valore_testo_di(b);
        char *unito = tm_formatta("%s%s", testo_a, testo_b);
        free(testo_a);
        free(testo_b);
        Valore *risultato = tm_valore_testo(unito);
        free(unito);
        return risultato;
    }
    if (strcmp(operatore, "+") == 0) {
        if (a->tipo == V_TESTO || b->tipo == V_TESTO) {
            char *testo_a = tm_valore_testo_di(a);
            char *testo_b = tm_valore_testo_di(b);
            char *unito = tm_formatta("%s%s", testo_a, testo_b);
            free(testo_a);
            free(testo_b);
            Valore *risultato = tm_valore_testo(unito);
            free(unito);
            return risultato;
        }
        if (a->tipo == V_LISTA && b->tipo == V_LISTA) {
            Valore *lista = tm_valore_lista();
            for (int i = 0; i < a->quanti_elementi; i++)
                tm_valore_aggiungi_elemento(lista, tm_valore_copia(a->elementi[i]));
            for (int i = 0; i < b->quanti_elementi; i++)
                tm_valore_aggiungi_elemento(lista, tm_valore_copia(b->elementi[i]));
            return lista;
        }
    }
    int a_numero = a->tipo == V_INTERO || a->tipo == V_DECIMALE || a->tipo == V_REALE;
    int b_numero = b->tipo == V_INTERO || b->tipo == V_DECIMALE || b->tipo == V_REALE;
    if (!a_numero || !b_numero) {
        tm_errore_lancia("TR-0304", nodo->posizione,
                         "Convertire esplicitamente i valori, per esempio con «numero(…)» o "
                         "«testo(…)».",
                         "L'operatore «%s» non è definito tra %s e %s.", operatore,
                         tm_valore_tipo_nome(a), tm_valore_tipo_nome(b));
    }
    int reale = a->tipo == V_REALE || b->tipo == V_REALE;
    int decimale = a->tipo == V_DECIMALE || b->tipo == V_DECIMALE;
    int entrambi_interi = a->tipo == V_INTERO && b->tipo == V_INTERO;

    if (strcmp(operatore, "/") == 0) {
        if ((b->tipo == V_INTERO && b->intero == 0) ||
            (b->tipo == V_DECIMALE && tm_decimale_e_zero(b->decimale)) ||
            (b->tipo == V_REALE && b->reale == 0))
            tm_errore_lancia("TR-0306", nodo->posizione,
                             "Verificare che il divisore non sia nullo prima della divisione.",
                             "Divisione per zero.");
    }
    if (strcmp(operatore, "//") == 0 || strcmp(operatore, "%") == 0) {
        if ((b->tipo == V_INTERO && b->intero == 0) ||
            (b->tipo == V_DECIMALE && tm_decimale_e_zero(b->decimale)) ||
            (b->tipo == V_REALE && b->reale == 0))
            tm_errore_lancia("TR-0306", nodo->posizione, "Verificare il divisore.",
                             "Divisione per zero.");
    }
    char buffer_a[64], buffer_b[64];
    const char *da = a->tipo == V_INTERO
                         ? (snprintf(buffer_a, sizeof(buffer_a), "%lld", a->intero), buffer_a)
                         : (a->tipo == V_DECIMALE
                                ? a->decimale
                                : (snprintf(buffer_a, sizeof(buffer_a), "%.17g", a->reale),
                                   buffer_a));
    const char *db = b->tipo == V_INTERO
                         ? (snprintf(buffer_b, sizeof(buffer_b), "%lld", b->intero), buffer_b)
                         : (b->tipo == V_DECIMALE
                                ? b->decimale
                                : (snprintf(buffer_b, sizeof(buffer_b), "%.17g", b->reale),
                                   buffer_b));
    if (strcmp(operatore, "//") == 0) {
        char *divisione = tm_decimale_dividi(da, db);
        char *troncato = tm_decimale_tronca(divisione);
        /* la divisione intera arrotonda verso il basso */
        double valore_f = tm_decimale_a_reale(divisione);
        long long valore = (long long)floor(valore_f);
        (void)troncato;
        free(troncato);
        free(divisione);
        return tm_valore_intero(valore);
    }
    if (strcmp(operatore, "%") == 0) {
        char *resto = tm_decimale_resto(da, db);
        if (entrambi_interi) {
            long long valore = atoll(resto);
            free(resto);
            return tm_valore_intero(valore);
        }
        if (!reale) {
            Valore *v = tm_valore_decimale_da_testo(resto);
            free(resto);
            return v;
        }
        double valore = tm_decimale_a_reale(resto);
        free(resto);
        return tm_valore_reale(valore);
    }
    if (strcmp(operatore, "^") == 0) {
        long long esponente = b->tipo == V_INTERO ? b->intero : (long long)tm_valore_a_reale(b, nodo->posizione);
        int esponente_intero = (b->tipo == V_INTERO) ||
                               (tm_valore_a_reale(b, nodo->posizione) == (double)esponente);
        if (!esponente_intero || esponente < 0) {
            double base = tm_decimale_a_reale(da);
            double esponente_reale = tm_valore_a_reale(b, nodo->posizione);
            if (base < 0)
                tm_errore_lancia("TR-0304", nodo->posizione,
                                 "Usare una base non negativa con esponente frazionario.",
                                 "La potenza con esponente frazionario di un numero negativo non è "
                                 "definita.");
            return tm_valore_reale(pow(base, esponente_reale));
        }
        char *potenza = tm_decimale_potenza(da, esponente);
        Valore *v;
        if (entrambi_interi) {
            /* interi: precisione illimitata per gli esponenti ragionevoli */
            long long risultato = 1;
            long long base = a->intero;
            for (long long i = 0; i < esponente; i++) risultato *= base;
            free(potenza);
            return tm_valore_intero(risultato);
        } else if (reale) {
            v = tm_valore_reale(tm_decimale_a_reale(potenza));
        } else {
            v = tm_valore_decimale_da_testo(potenza);
        }
        free(potenza);
        return v;
    }
    if (strcmp(operatore, "/") == 0) {
        char *divisione = tm_decimale_dividi(da, db);
        Valore *v;
        if (reale || entrambi_interi)
            v = tm_valore_reale(tm_decimale_a_reale(divisione));
        else
            v = tm_valore_decimale_da_testo(divisione);
        free(divisione);
        return v;
    }
    char *(*operazione)(const char *, const char *) = tm_decimale_somma;
    if (strcmp(operatore, "-") == 0) operazione = tm_decimale_sottrai;
    else if (strcmp(operatore, "*") == 0) operazione = tm_decimale_moltiplica;
    char *risultato = operazione(da, db);
    Valore *v;
    if (reale) v = tm_valore_reale(tm_decimale_a_reale(risultato));
    else if (decimale) v = tm_valore_decimale_da_testo(risultato);
    else v = tm_valore_intero(atoll(risultato));
    (void)entrambi_interi;
    free(risultato);
    return v;
}

static Valore *valuta(Motore *motore, NodoAST *nodo) {
    if (nodo == NULL) return tm_valore_nullo();
    switch (nodo->genere) {
        case N_INTERO:
            return tm_valore_intero(nodo->intero);
        case N_DECIMALE: {
            /* il token usa la virgola: la rappresentazione interna usa il punto */
            size_t n = strlen(nodo->testo);
            char *punto = tm_alloc(n + 1);
            for (size_t i = 0; i <= n; i++) punto[i] = nodo->testo[i] == ',' ? '.' : nodo->testo[i];
            Valore *v = tm_valore_decimale_da_testo(punto);
            free(punto);
            return v;
        }
        case N_REALE:
            return tm_valore_reale(nodo->reale);
        case N_TESTO: {
            size_t capacita = 64, lunghezza = 0;
            char *buffer = tm_alloc(capacita);
            buffer[0] = '\0';
            for (int i = 0; i < nodo->quanti_figli; i++) {
                const char *pezzo;
                char *temporaneo = NULL;
                if (nodo->figli[i] == NULL) {
                    pezzo = nodo->nomi[i] ? nodo->nomi[i] : "";
                } else {
                    Valore *valore = valuta(motore, nodo->figli[i]);
                    temporaneo = tm_valore_testo_di(valore);
                    pezzo = temporaneo;
                }
                size_t n = strlen(pezzo);
                if (lunghezza + n + 1 > capacita) {
                    while (lunghezza + n + 1 > capacita) capacita *= 2;
                    buffer = tm_realloc(buffer, capacita);
                }
                memcpy(buffer + lunghezza, pezzo, n + 1);
                lunghezza += n;
                free(temporaneo);
            }
            Valore *v = tm_valore_testo(buffer);
            free(buffer);
            return v;
        }
        case N_LOGICO:
            return tm_valore_logico(nodo->logico);
        case N_NULLO:
            return tm_valore_nullo();
        case N_RIFERIMENTO: {
            Legame *legame = legame_cerca(motore->ambito, nodo->testo);
            if (legame != NULL) {
                if (legame->è_filo) return rete_leggi_filo(motore, legame->nome_filo, nodo->posizione);
                if (legame->è_nodo) {
                    if (legame->valore != NULL && legame->valore->tipo == V_RIFERIMENTO_NODO &&
                        legame->valore->dati_esterni != NULL)
                        return valuta_nodo_locale(motore,
                                                  (NodoRete *)legame->valore->dati_esterni,
                                                  nodo->posizione);
                    return valuta_nodo(motore, legame->nome_nodo, nodo->posizione);
                }
                if (legame->valore != NULL) return legame->valore;
            }
            if (rete_cerca_filo(&motore->rete, nodo->testo) != NULL)
                return rete_leggi_filo(motore, nodo->testo, nodo->posizione);
            if (rete_cerca_nodo(&motore->rete, nodo->testo) != NULL)
                return valuta_nodo(motore, nodo->testo, nodo->posizione);
            if (cerca_motivo(motore, nodo->testo) != NULL) {
                Valore *v = tm_valore_nuovo(V_MOTIVO);
                v->nome = tm_strdup(nodo->testo);
                return v;
            }
            if (cerca_struttura(motore, nodo->testo) != NULL) {
                Valore *v = tm_valore_nuovo(V_COSTRUTTORE);
                v->nome = tm_strdup(nodo->testo);
                v->dati_esterni = cerca_struttura(motore, nodo->testo)->dichiarazione;
                return v;
            }
            Valore *biblioteca = tm_preludio_cerca(motore, nodo->testo);
            if (biblioteca != NULL) return biblioteca;
            tm_errore_lancia("TR-0403", nodo->posizione,
                             "Dichiarare il filo prima di utilizzarlo, oppure controllare "
                             "l'ortografia.",
                             "Il filo «%s» non è stato dichiarato.", nodo->testo);
            return tm_valore_nullo();
        }
        case N_BINARIA:
            return valuta_binaria(motore, nodo);
        case N_UNARIA: {
            Valore *valore = valuta(motore, nodo->operando);
            if (strcmp(nodo->testo, "non") == 0)
                return tm_valore_logico(!tm_valore_verita(valore, nodo->posizione));
            switch (valore->tipo) {
                case V_INTERO: return tm_valore_intero(-valore->intero);
                case V_DECIMALE: {
                    char *negato = tm_formatta("-%s", valore->decimale);
                    Valore *v = tm_valore_decimale_da_testo(negato);
                    free(negato);
                    return v;
                }
                case V_REALE: return tm_valore_reale(-valore->reale);
                default:
                    tm_errore_lancia("TR-0304", nodo->posizione, "Il meno unario vale solo per i numeri.",
                                     "La negazione non è definita per il tipo %s.",
                                     tm_valore_tipo_nome(valore));
            }
            return tm_valore_nullo();
        }
        case N_LISTA: {
            Valore *lista = tm_valore_lista();
            for (int i = 0; i < nodo->quanti_figli; i++)
                tm_valore_aggiungi_elemento(lista, valuta(motore, nodo->figli[i]));
            return lista;
        }
        case N_TUPLA: {
            Valore *tupla = tm_valore_tupla();
            for (int i = 0; i < nodo->quanti_figli; i++)
                tm_valore_aggiungi_elemento(tupla, valuta(motore, nodo->figli[i]));
            return tupla;
        }
        case N_INSIEME: {
            Valore *insieme = tm_valore_insieme();
            for (int i = 0; i < nodo->quanti_figli; i++) {
                Valore *elemento = valuta(motore, nodo->figli[i]);
                int presente = 0;
                for (int j = 0; j < insieme->quanti_elementi; j++)
                    if (tm_valore_uguale(insieme->elementi[j], elemento)) presente = 1;
                if (!presente) tm_valore_aggiungi_elemento(insieme, elemento);
            }
            return insieme;
        }
        case N_MAPPA: {
            Valore *mappa = tm_valore_mappa();
            for (int i = 0; i < nodo->quanti_figli; i++) {
                NodoAST *voce = nodo->figli[i];
                Valore *chiave = valuta(motore, voce->chiave);
                Valore *valore = valuta(motore, voce->valore);
                tm_valore_aggiungi_voce(mappa, chiave, valore);
            }
            return mappa;
        }
        case N_INTERVALLO: {
            long long inizio = tm_valore_a_intero(valuta(motore, nodo->sinistra), nodo->posizione);
            long long fine = tm_valore_a_intero(valuta(motore, nodo->destra), nodo->posizione);
            long long passo = inizio <= fine ? 1 : -1;
            return tm_valore_intervalo(inizio, fine, passo);
        }
        case N_ACCESSO: {
            if (nodo->facoltativo) {
                TmGuardia guardia;
                tm_guardia_entra(&guardia);
                if (setjmp(guardia.salto)) {
                    tm_errore_azzera();
                    tm_guardia_esci(&guardia);
                    return tm_valore_nullo();
                }
                Valore *oggetto = valuta(motore, nodo->oggetto);
                tm_guardia_esci(&guardia);
                if (oggetto == NULL || oggetto->tipo == V_NULLO) return tm_valore_nullo();
                tm_guardia_entra(&guardia);
                if (setjmp(guardia.salto)) {
                    tm_errore_azzera();
                    tm_guardia_esci(&guardia);
                    return tm_valore_nullo();
                }
                Valore *campo = accedi_campo(motore, oggetto, nodo->testo, nodo->posizione);
                tm_guardia_esci(&guardia);
                return campo;
            }
            if (nodo->oggetto != NULL && nodo->oggetto->genere == N_RIFERIMENTO &&
                legame_cerca(motore->ambito, nodo->oggetto->testo) == NULL &&
                rete_cerca_filo(&motore->rete, nodo->oggetto->testo) == NULL &&
                rete_cerca_nodo(&motore->rete, nodo->oggetto->testo) == NULL) {
                if (tm_libreria_esiste(nodo->oggetto->testo)) {
                    Valore *funzione = tm_libreria_cerca(motore, nodo->oggetto->testo, nodo->testo);
                    if (funzione != NULL) return funzione;
                }
            }
            Valore *oggetto = valuta(motore, nodo->oggetto);
            return accedi_campo(motore, oggetto, nodo->testo, nodo->posizione);
        }
        case N_INDICE: {
            Valore *oggetto = valuta(motore, nodo->oggetto);
            Valore *indice = NULL;
            if (nodo->indice != NULL) indice = valuta(motore, nodo->indice);
            return tm_motore_accedi_indice(motore, oggetto, indice, nodo->posizione);
        }
        case N_CHIAMATA: {
            int quanti = nodo->quanti_figli;
            Valore **posizionali = tm_alloc(sizeof(Valore *) * (size_t)(quanti + 1));
            Valore **nominati = tm_alloc(sizeof(Valore *) * (size_t)(quanti + 1));
            char **nomi = tm_alloc(sizeof(char *) * (size_t)(quanti + 1));
            int quanti_posizionali = 0, quanti_nominati = 0;
            for (int i = 0; i < quanti; i++) {
                NodoAST *argomento = nodo->figli[i];
                Valore *valore = valuta(motore, argomento->valore);
                if (argomento->testo == NULL) {
                    if (quanti_nominati > 0) {
                        tm_errore_lancia("TR-0314", argomento->posizione,
                                         "Spostare gli argomenti denominati in fondo alla chiamata.",
                                         "Gli argomenti posizionali devono precedere quelli "
                                         "denominati.");
                    }
                    posizionali[quanti_posizionali++] = valore;
                } else {
                    nomi[quanti_nominati] = argomento->testo;
                    nominati[quanti_nominati++] = valore;
                }
            }
            Valore *risultato = chiama(motore, nodo->funzione, posizionali, quanti_posizionali, nomi,
                                       nominati, quanti_nominati, nodo->posizione);
            free(posizionali);
            free(nominati);
            free(nomi);
            return risultato;
        }
        case N_CONDIZIONALE: {
            for (int i = 0; i < nodo->quanti_figli; i++) {
                NodoAST *ramo = nodo->figli[i];
                Valore *condizione = valuta(motore, ramo->condizione);
                if (tm_valore_verita(condizione, ramo->condizione->posizione))
                    return valuta(motore, ramo->valore);
            }
            return valuta(motore, nodo->altrimenti);
        }
        case N_SCELTA: {
            Valore *soggetto = valuta(motore, nodo->sinistra);
            for (int i = 0; i < nodo->quanti_figli; i++) {
                NodoAST *ramo = nodo->figli[i];
                for (int j = 0; j < ramo->quanti_figli - ramo->numero; j++) {
                    Valore *valore = valuta(motore, ramo->figli[j]);
                    if (tm_valore_uguale(soggetto, valore)) {
                        Valore *ultimo = tm_valore_nullo();
                        for (int k = ramo->quanti_figli - ramo->numero; k < ramo->quanti_figli; k++)
                            ultimo = valuta(motore, ramo->figli[k]);
                        return ultimo;
                    }
                }
            }
            if (nodo->altrimenti != NULL) return valuta(motore, nodo->altrimenti);
            tm_errore_lancia("TR-0311", nodo->posizione, "Aggiungere un ramo «altrimenti» alla scelta.",
                             "Nessun ramo della scelta corrisponde al valore.");
            return tm_valore_nullo();
        }
        case N_COLLEZIONE: {
            Valore *iterabile = valuta(motore, nodo->iterabile);
            int quanti = 0;
            Valore **elementi = (Valore **)tm_motore_itera(motore, iterabile, nodo->iterabile->posizione,
                                                           &quanti);
            Valore *risultato = tm_valore_lista();
            Legame *precedente = legame_locale(motore->ambito, nodo->testo);
            Legame *creato = NULL;
            for (int i = 0; i < quanti; i++) {
                if (creato == NULL) {
                    creato = legame_aggiungi(motore->ambito, nodo->testo);
                }
                creato->valore = elementi[i];
                if (nodo->condizione != NULL) {
                    Valore *condizione = valuta(motore, nodo->condizione);
                    if (!tm_valore_verita(condizione, nodo->condizione->posizione)) continue;
                }
                if (nodo->valore != NULL)
                    tm_valore_aggiungi_elemento(risultato, valuta(motore, nodo->valore));
                else
                    tm_valore_aggiungi_elemento(risultato, elementi[i]);
            }
            if (creato != NULL && precedente == NULL) {
                /* rimuove il legame temporaneo */
                Legame **puntatore = &motore->ambito->legami;
                while (*puntatore != NULL) {
                    if (*puntatore == creato) {
                        *puntatore = creato->successivo;
                        free(creato->nome);
                        free(creato);
                        break;
                    }
                    puntatore = &(*puntatore)->successivo;
                }
            }
            free(elementi);
            return risultato;
        }
        case N_TRASFORMAZIONE: {
            Valore *valore = valuta(motore, nodo->valore);
            int quanti = nodo->quanti_figli + 1;
            Valore **posizionali = tm_alloc(sizeof(Valore *) * (size_t)quanti);
            Valore **nominati = tm_alloc(sizeof(Valore *) * (size_t)quanti);
            char **nomi = tm_alloc(sizeof(char *) * (size_t)quanti);
            int quanti_posizionali = 1, quanti_nominati = 0;
            posizionali[0] = valore;
            for (int i = 0; i < nodo->quanti_figli; i++) {
                NodoAST *argomento = nodo->figli[i];
                Valore *v = valuta(motore, argomento->valore);
                if (argomento->testo == NULL) posizionali[quanti_posizionali++] = v;
                else {
                    nomi[quanti_nominati] = argomento->testo;
                    nominati[quanti_nominati++] = v;
                }
            }
            Valore *risultato = applica_motivo(motore, nodo->testo, posizionali, quanti_posizionali,
                                               nomi, nominati, quanti_nominati, nodo->posizione);
            free(posizionali);
            free(nominati);
            free(nomi);
            return risultato;
        }
        case N_ESEGUI_ESPRESSIONE:
            /* «esegui» rende esplicito l'effetto ma non cambia il contesto: un nodo puro
               resta tale, e le funzioni con effetti vengono rifiutate con TR-0606 */
            return valuta(motore, nodo->espressione);
        default: {
            /* dichiarazioni usate come espressioni: valutazione del corpo */
            tm_errore_lancia("TR-0001", nodo->posizione, NULL,
                             "Espressione non gestita dal valutatore (codice %d).", (int)nodo->genere);
            return tm_valore_nullo();
        }
    }
}

/* ============================================================================ nodi a richiesta */
static int nodo_valido(Rete *rete, NodoRete *nodo) {
    if (nodo->stato != STATO_VALIDO && nodo->stato != STATO_FALLITO) return 0;
    for (int i = 0; i < nodo->quante_dipendenze; i++) {
        const char *nome = nodo->dipendenze[i];
        Filo *filo = rete_cerca_filo(rete, nome);
        if (filo != NULL) {
            if (filo->versione != nodo->versioni[i]) return 0;
            continue;
        }
        NodoRete *altro = rete_cerca_nodo(rete, nome);
        if (altro != NULL) {
            if (altro->generazione != nodo->versioni[i]) return 0;
            continue;
        }
        return 0;
    }
    return 1;
}

static Valore *valuta_nodo(Motore *motore, const char *nome, Posizione posizione) {
    NodoRete *nodo = rete_cerca_nodo(&motore->rete, nome);
    if (nodo == NULL) {
        /* come l'interprete di riferimento: il nodo inesistente non mostra la riga sorgente */
        tm_errore_sopprimi_riga(1);
        tm_errore_lancia("TR-0402", posizione, "Controllare il nome del nodo e l'ambito in cui è "
                                               "dichiarato.",
                         "Il nodo «%s» non esiste in questa tela.", nome);
    }
    for (int i = 0; i < motore->quanti_in_esecuzione; i++) {
        if (strcmp(motore->in_esecuzione[i], nome) == 0) {
            /* costruisce il percorso del ciclo */
            char *percorso = tm_strdup("");
            int iniziato = 0;
            for (int j = 0; j < motore->quanti_in_esecuzione; j++) {
                if (strcmp(motore->in_esecuzione[j], nome) == 0) iniziato = 1;
                if (!iniziato) continue;
                char *nuovo = tm_formatta("%s%s%s", percorso, percorso[0] ? " → " : "",
                                          motore->in_esecuzione[j]);
                free(percorso);
                percorso = nuovo;
            }
            char *completo = tm_formatta("%s → %s", percorso, nome);
            tm_errore_lancia("TR-0401", posizione, "Rendere aciclico il grafo delle dipendenze.",
                             "Dipendenza circolare: %s.", completo);
        }
    }
    if (nodo_valido(&motore->rete, nodo)) {
        motore->rete.successi_cache++;
        lettura_registra(motore, nome, nodo->generazione);
        if (nodo->stato == STATO_FALLITO && nodo->ha_errore) {
            Errore copia = nodo->errore;
            copia.messaggio = tm_strdup(nodo->errore.messaggio);
            copia.suggerimento = tm_strdup(nodo->errore.suggerimento);
            copia.riga_sorgente = tm_strdup(nodo->errore.riga_sorgente);
            tm_errore_ripristina(&copia);
        }
        return nodo->valore ? nodo->valore : tm_valore_nullo();
    }
    motore->rete.fallimenti_cache++;
    Ambito *precedente_ambito = motore->ambito;
    int precedente_contesto = motore->contesto_procedurale;
    motore->ambito = nodo->ambito;
    motore->contesto_procedurale = 0;
    nodo->stato = STATO_IN_CORSO;
    lettura_apri(motore, nome);
    TmGuardia guardia;
    tm_guardia_entra(&guardia);
    if (setjmp(guardia.salto)) {
        char **nomi = NULL;
        long long *versioni = NULL;
        int quanti = 0;
        lettura_chiudi(motore, &nomi, &versioni, &quanti);
        /* libera le letture del nodo: verranno ricostruite al prossimo tentativo */
        for (int i = 0; i < quanti; i++) free(nomi[i]);
        free(nomi);
        free(versioni);
        nodo->esecuzioni++;
        tm_errore_copia(&nodo->errore);
        nodo->ha_errore = 1;
        nodo->stato = STATO_FALLITO;
        motore->rete.generazione++;
        nodo->generazione = motore->rete.generazione;
        tm_guardia_esci(&guardia);
        motore->ambito = precedente_ambito;
        motore->contesto_procedurale = precedente_contesto;
        tm_errore_rilancia();
        return tm_valore_nullo();
    }
    Valore *valore = valuta(motore, nodo->dichiarazione->corpo);
    tm_guardia_esci(&guardia);
    if (nodo->dichiarazione->tipo != NULL && !tipo_compatibile(valore, nodo->dichiarazione->tipo)) {
        char **nomi = NULL;
        long long *versioni = NULL;
        int quanti = 0;
        lettura_chiudi(motore, &nomi, &versioni, &quanti);
        for (int i = 0; i < quanti; i++) free(nomi[i]);
        free(nomi);
        free(versioni);
        tm_errore_lancia("TR-0303", nodo->posizione,
                         "Allineare il tipo dichiarato al valore prodotto dal nodo.",
                         "Il nodo «%s» deve produrre un valore di tipo «%s», ma ha prodotto «%s».",
                         nodo->nome, tm_tipo_nome(nodo->dichiarazione->tipo),
                         tm_valore_tipo_nome(valore));
    }
    char **nomi = NULL;
    long long *versioni = NULL;
    int quanti = 0;
    lettura_chiudi(motore, &nomi, &versioni, &quanti);
    /* sostituisce le dipendenze */
    for (int i = 0; i < nodo->quante_dipendenze; i++) {
        indice_rimuovi(&motore->rete, nodo->dipendenze[i], nome);
        free(nodo->dipendenze[i]);
    }
    free(nodo->dipendenze);
    free(nodo->versioni);
    nodo->dipendenze = nomi;
    nodo->versioni = versioni;
    nodo->quante_dipendenze = quanti;
    nodo->stabilita_dipendenze = quanti;
    for (int i = 0; i < quanti; i++) indice_aggiungi(&motore->rete, nomi[i], nome);
    nodo->esecuzioni++;
    nodo->valore = valore;
    nodo->ha_errore = 0;
    nodo->stato = STATO_VALIDO;
    motore->rete.generazione++;
    nodo->generazione = motore->rete.generazione;
    motore->rete.calcoli++;
    motore->ambito = precedente_ambito;
    motore->contesto_procedurale = precedente_contesto;
    lettura_registra(motore, nome, nodo->generazione);
    return valore;
}

/* ============================================================================ nodi locali */
/*: Un nodo dichiarato dentro un motivo è valutato a ogni istanza, con le proprie dipendenze. */
static Valore *valuta_nodo_locale(Motore *motore, NodoRete *nodo, Posizione posizione) {
    if (nodo->stato == STATO_IN_CORSO) {
        tm_errore_lancia("TR-0401", posizione, "Rendere aciclico il grafo delle dipendenze.",
                         "Dipendenza circolare nel nodo locale «%s».", nodo->nome);
    }
    int valido = 0;
    if (nodo->stato == STATO_VALIDO || nodo->stato == STATO_FALLITO) {
        valido = 1;
        for (int i = 0; i < nodo->quante_dipendenze; i++) {
            Filo *filo = rete_cerca_filo(&motore->rete, nodo->dipendenze[i]);
            if (filo != NULL) {
                if (filo->versione != nodo->versioni[i]) valido = 0;
                continue;
            }
            valido = 0;  /* un nodo locale dipende da valori dell'istanza: nessuna cache */
        }
    }
    if (valido && nodo->valore != NULL) return nodo->valore;
    Ambito *precedente_ambito = motore->ambito;
    int precedente_contesto = motore->contesto_procedurale;
    motore->ambito = nodo->ambito;
    motore->contesto_procedurale = 0;
    nodo->stato = STATO_IN_CORSO;
    lettura_apri(motore, nodo->nome);
    TmGuardia guardia;
    tm_guardia_entra(&guardia);
    if (setjmp(guardia.salto)) {
        tm_guardia_esci(&guardia);
        char **nomi = NULL;
        long long *versioni = NULL;
        int quanti = 0;
        lettura_chiudi(motore, &nomi, &versioni, &quanti);
        for (int i = 0; i < quanti; i++) free(nomi[i]);
        free(nomi);
        free(versioni);
        nodo->stato = STATO_SPORCO;
        motore->ambito = precedente_ambito;
        motore->contesto_procedurale = precedente_contesto;
        tm_errore_rilancia();
        return tm_valore_nullo();
    }
    Valore *valore = valuta(motore, nodo->dichiarazione->corpo);
    tm_guardia_esci(&guardia);
    if (nodo->dichiarazione->tipo != NULL && !tipo_compatibile(valore, nodo->dichiarazione->tipo)) {
        char **nomi = NULL;
        long long *versioni = NULL;
        int quanti = 0;
        lettura_chiudi(motore, &nomi, &versioni, &quanti);
        for (int i = 0; i < quanti; i++) free(nomi[i]);
        free(nomi);
        free(versioni);
        tm_errore_lancia("TR-0303", nodo->posizione,
                         "Allineare il tipo dichiarato al valore prodotto dal nodo.",
                         "Il nodo «%s» deve produrre un valore di tipo «%s», ma ha prodotto «%s».",
                         nodo->nome, tm_tipo_nome(nodo->dichiarazione->tipo),
                         tm_valore_tipo_nome(valore));
    }
    char **nomi = NULL;
    long long *versioni = NULL;
    int quanti = 0;
    lettura_chiudi(motore, &nomi, &versioni, &quanti);
    for (int i = 0; i < nodo->quante_dipendenze; i++) free(nodo->dipendenze[i]);
    free(nodo->dipendenze);
    free(nodo->versioni);
    nodo->dipendenze = nomi;
    nodo->versioni = versioni;
    nodo->quante_dipendenze = quanti;
    nodo->esecuzioni++;
    nodo->valore = valore;
    nodo->stato = STATO_VALIDO;
    motore->ambito = precedente_ambito;
    motore->contesto_procedurale = precedente_contesto;
    return valore;
}

/* ============================================================================ motivi */
typedef struct {
    char *nome;
    Valore *valore;
} LegameParametro;

static Valore *esegui_istanza_motivo(Motore *motore, Motivo *motivo, LegameParametro *legami,
                                     int quanti_legami, Posizione posizione);

static Valore *applica_motivo(Motore *motore, const char *nome, Valore **posizionali,
                             int quanti_posizionali, char **nomi, Valore **nominati,
                             int quanti_nominati, Posizione posizione) {
    Motivo *motivo = cerca_motivo(motore, nome);
    if (motivo == NULL) {
        tm_errore_lancia("TR-0501", posizione,
                         "Controllare il nome e l'importazione del modulo che lo definisce.",
                         "Il motivo «%s» non esiste in questo modulo.", nome);
    }
    NodoAST *dichiarazione = motivo->dichiarazione;
    if (motore->profondita_chiamate >= 256) {
        tm_errore_lancia("TR-0507", posizione,
                         "Ridurre la ricorsione oppure aumentare il limite con "
                         "«limite_profondita».",
                         "Limite di profondità delle chiamate superato (256).");
    }
    if (quanti_posizionali > dichiarazione->quanti_parametri) {
        tm_errore_lancia("TR-0503", posizione, NULL,
                         "Il motivo «%s» accetta %d parametri, ne sono stati forniti %d.", nome,
                         dichiarazione->quanti_parametri, quanti_posizionali);
    }
    LegameParametro *legami =
        tm_alloc(sizeof(LegameParametro) * (size_t)(dichiarazione->quanti_parametri + 1));
    int quanti_legami = 0;
    for (int i = 0; i < dichiarazione->quanti_parametri; i++) {
        legami[i].nome = dichiarazione->parametri[i].nome;
        legami[i].valore = NULL;
    }
    for (int i = 0; i < quanti_posizionali; i++) legami[i].valore = posizionali[i];
    for (int i = 0; i < quanti_nominati; i++) {
        int trovato = 0;
        for (int j = 0; j < dichiarazione->quanti_parametri; j++) {
            if (strcmp(dichiarazione->parametri[j].nome, nomi[i]) != 0) continue;
            if (legami[j].valore != NULL) {
                tm_errore_lancia("TR-0504", posizione, NULL, "Il parametro «%s» è stato fornito "
                                                             "due volte.",
                                 nomi[i]);
            }
            legami[j].valore = nominati[i];
            trovato = 1;
            break;
        }
        if (!trovato) {
            tm_errore_lancia("TR-0503", posizione,
                             "Controllare i nomi dei parametri nella firma del motivo.",
                             "Il motivo «%s» non ha un parametro chiamato «%s».", nome, nomi[i]);
        }
    }
    for (int i = 0; i < dichiarazione->quanti_parametri; i++) {
        Parametro *parametro = &dichiarazione->parametri[i];
        if (legami[i].valore == NULL) {
            if (parametro->predefinito != NULL) {
                legami[i].valore = valuta(motore, parametro->predefinito);
            } else {
                tm_errore_lancia("TR-0502", posizione,
                                 "Fornire il valore mancante, oppure dichiarare un valore "
                                 "predefinito.",
                                 "Manca il parametro obbligatorio «%s» del motivo «%s».",
                                 parametro->nome, nome);
            }
        }
        if (parametro->tipo != NULL && !tipo_compatibile(legami[i].valore, parametro->tipo)) {
            tm_errore_lancia("TR-0505", posizione, NULL,
                             "L'argomento per il parametro «%s» non è compatibile con il tipo "
                             "«%s».",
                             parametro->nome, tm_tipo_nome(parametro->tipo));
        }
        quanti_legami++;
    }
    Valore *risultato = esegui_istanza_motivo(motore, motivo, legami, quanti_legami, posizione);
    free(legami);
    return risultato;
}

static Valore *esegui_istanza_motivo(Motore *motore, Motivo *motivo, LegameParametro *legami,
                                     int quanti_legami, Posizione posizione) {
    Ambito *precedente = motore->ambito;
    Ambito *istanza = ambito_nuovo("motivo", precedente);
    motore->ambito = istanza;
    motore->profondita_chiamate++;
    NodoAST *dichiarazione = motivo->dichiarazione;
    for (int i = 0; i < quanti_legami; i++) {
        Legame *legame = legame_aggiungi(istanza, legami[i].nome);
        legame_imposta(legame, legami[i].valore);
    }
    /* registra le dichiarazioni locali del motivo */
    for (int i = 0; i < dichiarazione->quanti_figli; i++) {
        NodoAST *voce = dichiarazione->figli[i];
        switch (voce->genere) {
            case N_DICHIARAZIONE_FILO: {
                Valore *valore = voce->valore ? valuta(motore, voce->valore) : tm_valore_nullo();
                if (voce->tipo != NULL && !tipo_compatibile(valore, voce->tipo)) {
                    tm_errore_lancia("TR-0303", voce->posizione, NULL,
                                     "Il valore non è compatibile con il tipo «%s».",
                                     tm_tipo_nome(voce->tipo));
                }
                Legame *legame = legame_aggiungi(istanza, voce->testo);
                legame_imposta(legame, valore);
                break;
            }
            case N_DICHIARAZIONE_NODO: {
                /* i nodi dell'istanza sono calcolati a richiesta e non entrano nella rete del
                   modulo: ogni istanza ha i propri, isolati. Il valore del legame è il nodo
                   stesso (V_RIFERIMENTO_NODO), non un nome globale. */
                NodoRete *nodo = tm_alloc(sizeof(NodoRete));
                nodo->nome = tm_strdup(voce->testo);
                nodo->dichiarazione = voce;
                nodo->ambito = istanza;
                nodo->posizione = voce->posizione;
                nodo->stato = STATO_SPORCO;
                Valore *nodo_valore = tm_valore_nuovo(V_RIFERIMENTO_NODO);
                nodo_valore->nome = tm_strdup(voce->testo);
                nodo_valore->dati_esterni = nodo;
                nodo_valore->dati_esterni = nodo;
                if (motore->nodi_locali_quanti < 256)
                    motore->nodi_locali[motore->nodi_locali_quanti++] = nodo;
                Legame *legame = legame_aggiungi(istanza, voce->testo);
                legame->è_nodo = 1;
                legame->nome_nodo = tm_strdup(voce->testo);
                legame_imposta(legame, nodo_valore);
                break;
            }
            case N_DICHIARAZIONE_MOTIVO: {
                Motivo *locale = cerca_motivo(motore, voce->testo);
                if (locale == NULL) {
                    if (motore->quanti_motivi == motore->stabilita_motivi) {
                        motore->stabilita_motivi =
                            motore->stabilita_motivi ? motore->stabilita_motivi * 2 : 8;
                        motore->motivi = tm_realloc(
                            motore->motivi, sizeof(Motivo *) * (size_t)motore->stabilita_motivi);
                    }
                    locale = tm_alloc(sizeof(Motivo));
                    locale->nome = tm_strdup(voce->testo);
                    motore->motivi[motore->quanti_motivi++] = locale;
                }
                locale->dichiarazione = voce;
                Legame *legame = legame_aggiungi(istanza, voce->testo);
                Valore *valore = tm_valore_nuovo(V_MOTIVO);
                valore->nome = tm_strdup(voce->testo);
                legame_imposta(legame, valore);
                break;
            }
            case N_DICHIARAZIONE_STRUTTURA:
                registra_struttura(motore, voce);
                break;
            default:
                break;
        }
    }
    /* i parametri del motivo sono già legati: quelli con predefinito mancanti sono stati
       risolti in «applica_motivo» */
    Valore *risultato = tm_valore_nullo();
    TmGuardia guardia;
    tm_guardia_entra(&guardia);
    if (setjmp(guardia.salto) == 0) {
        for (int i = 0; i < dichiarazione->quanti_figli; i++) {
            NodoAST *voce = dichiarazione->figli[i];
            switch (voce->genere) {
                case N_DICHIARAZIONE_FILO:
                case N_DICHIARAZIONE_NODO:
                case N_DICHIARAZIONE_MOTIVO:
                case N_DICHIARAZIONE_STRUTTURA:
                    break;
                case N_RESTITUISCI: {
                    Valore *valore = voce->espressione ? valuta(motore, voce->espressione)
                                                       : tm_valore_nullo();
                    if (dichiarazione->tipo != NULL && !tipo_compatibile(valore, dichiarazione->tipo)) {
                        tm_errore_lancia("TR-0506", posizione,
                                         "La firma del motivo dichiara il tipo restituito.",
                                         "Il motivo «%s» deve restituire un valore di tipo «%s».",
                                         motivo->nome, tm_tipo_nome(dichiarazione->tipo));
                    }
                    risultato = valore;
                    tm_guardia_esci(&guardia);
                    goto fine;
                }
                default:
                    esegui_istruzione(motore, voce);
                    break;
            }
        }
        tm_guardia_esci(&guardia);
    } else {
        tm_guardia_esci(&guardia);
        if (segnale_attivo && segnale_corrente.genere == 2) {
            risultato = segnale_corrente.valore ? segnale_corrente.valore : tm_valore_nullo();
            segnale_azzera();
            tm_errore_azzera();
        } else if (segnale_attivo) {
            /* un ciclo non può uscire da un motivo: il segnale si propaga */
            motore->ambito = precedente;
            motore->profondita_chiamate--;
            return tm_valore_nullo();
        } else {
            motore->ambito = precedente;
            motore->profondita_chiamate--;
            tm_errore_rilancia();
            return tm_valore_nullo();
        }
    }
fine:
    for (int i = 0; i < motore->nodi_locali_quanti; i++) {
        NodoRete *nodo = motore->nodi_locali[i];
        free(nodo->nome);
        if (nodo->valore != risultato) tm_valore_rilascia(nodo->valore);
        for (int j = 0; j < nodo->quante_dipendenze; j++) free(nodo->dipendenze[j]);
        free(nodo->dipendenze);
        free(nodo->versioni);
        free(nodo);
    }
    motore->nodi_locali_quanti = 0;
    motore->ambito = precedente;
    motore->profondita_chiamate--;
    return risultato;
}

/* ============================================================================ chiamate */
static Valore *costruisci_struttura(Motore *motore, NodoAST *dichiarazione, Valore **posizionali,
                                    int quanti_posizionali, char **nomi, Valore **nominati,
                                    int quanti_nominati, Posizione posizione) {
    if (quanti_posizionali > dichiarazione->quanti_figli) {
        tm_errore_lancia("TR-0314", posizione, NULL,
                         "La struttura «%s» ha %d campi, ne sono stati forniti %d.",
                         dichiarazione->testo, dichiarazione->quanti_figli, quanti_posizionali);
    }
    for (int i = 0; i < quanti_nominati; i++) {
        int trovato = 0;
        for (int j = 0; j < dichiarazione->quanti_figli; j++)
            if (strcmp(dichiarazione->figli[j]->testo, nomi[i]) == 0) trovato = 1;
        if (!trovato) {
            tm_errore_lancia("TR-0314", posizione, NULL,
                             "La struttura «%s» non ha un campo «%s».", dichiarazione->testo,
                             nomi[i]);
        }
    }
    Valore *struttura = tm_valore_struttura(dichiarazione->testo);
    for (int i = 0; i < dichiarazione->quanti_figli; i++) {
        NodoAST *campo = dichiarazione->figli[i];
        Valore *valore = NULL;
        if (i < quanti_posizionali) valore = posizionali[i];
        for (int j = 0; j < quanti_nominati && valore == NULL; j++)
            if (strcmp(nomi[j], campo->testo) == 0) valore = nominati[j];
        if (valore == NULL) {
            if (campo->valore != NULL) valore = valuta(motore, campo->valore);
            else {
                tm_errore_lancia("TR-0314", posizione, NULL,
                                 "Manca il valore per il campo obbligatorio «%s» della struttura "
                                 "«%s».",
                                 campo->testo, dichiarazione->testo);
            }
        }
        if (campo->tipo != NULL && !tipo_compatibile(valore, campo->tipo)) {
            tm_errore_lancia("TR-0303", posizione, NULL,
                             "Il campo «%s» deve essere di tipo «%s».", campo->testo,
                             tm_tipo_nome(campo->tipo));
        }
        tm_valore_aggiungi_voce(struttura, tm_valore_testo(campo->testo), valore);
    }
    return struttura;
}

static Valore *chiama_funzione_nativa(Motore *motore, Valore *funzione, Valore **posizionali,
                                      int quanti_posizionali, char **nomi, Valore **nominati,
                                      int quanti_nominati, Posizione posizione) {
    if (funzione->ha_effetti && !motore->contesto_procedurale) {
        tm_errore_lancia("TR-0606", posizione,
                         "Avvolgere la chiamata in un'azione e invocarla con «esegui».",
                         "La funzione «%s» produce effetti e può essere invocata solo dentro "
                         "un'azione, con «esegui».",
                         funzione->nome);
    }
    /* gli errori della funzione risalgono alla guardia più vicina (prova o programma) */
    Valore *risultato = funzione->nativa(motore, posizionali, quanti_posizionali, nomi, nominati,
                                        quanti_nominati, posizione);
    return risultato ? risultato : tm_valore_nullo();
}

static Valore *chiama(Motore *motore, NodoAST *funzione, Valore **posizionali, int quanti_posizionali,
                      char **nomi, Valore **nominati, int quanti_nominati, Posizione posizione) {
    if (funzione->genere == N_RIFERIMENTO) {
        const char *nome = funzione->testo;
        Legame *legame = legame_cerca(motore->ambito, nome);
        if (legame != NULL) {
            if (legame->valore != NULL && legame->valore->tipo == V_MOTIVO)
                return applica_motivo(motore, nome, posizionali, quanti_posizionali, nomi, nominati,
                                      quanti_nominati, posizione);
            if (legame->valore != NULL && legame->valore->tipo == V_COSTRUTTORE)
                return costruisci_struttura(motore, (NodoAST *)legame->valore->dati_esterni,
                                            posizionali, quanti_posizionali, nomi, nominati,
                                            quanti_nominati, posizione);
            if (legame->valore != NULL && legame->valore->tipo == V_FUNZIONE)
                return chiama_funzione_nativa(motore, legame->valore, posizionali, quanti_posizionali,
                                              nomi, nominati, quanti_nominati, posizione);
        }
        Motivo *motivo = cerca_motivo(motore, nome);
        if (motivo != NULL)
            return applica_motivo(motore, nome, posizionali, quanti_posizionali, nomi, nominati,
                                  quanti_nominati, posizione);
        StrutturaDefinita *struttura = cerca_struttura(motore, nome);
        if (struttura != NULL)
            return costruisci_struttura(motore, struttura->dichiarazione, posizionali,
                                        quanti_posizionali, nomi, nominati, quanti_nominati,
                                        posizione);
        /* funzione del preludio o della libreria standard usata come nome semplice */
        Valore *nativa = tm_preludio_cerca(motore, nome);
        if (nativa != NULL && nativa->tipo == V_FUNZIONE)
            return chiama_funzione_nativa(motore, nativa, posizionali, quanti_posizionali, nomi,
                                          nominati, quanti_nominati, posizione);
        if (legame != NULL && legame->valore != NULL) {
            tm_errore_lancia("TR-0314", funzione->posizione, NULL,
                             "Il valore di tipo %s non è chiamabile.",
                             tm_valore_tipo_nome(legame->valore));
        }
        tm_errore_lancia("TR-0403", funzione->posizione,
                         "Dichiarare il filo prima di utilizzarlo, oppure controllare "
                         "l'ortografia.",
                         "Il filo «%s» non è stato dichiarato.", nome);
    }
    if (funzione->genere == N_ACCESSO) {
        /* funzione.membro(…): membro di un modulo o metodo di un valore */
        if (funzione->oggetto->genere == N_RIFERIMENTO && tm_libreria_esiste(funzione->oggetto->testo) &&
            legame_cerca(motore->ambito, funzione->oggetto->testo) == NULL) {
            Valore *nativa = tm_libreria_cerca(motore, funzione->oggetto->testo, funzione->testo);
            if (nativa == NULL) {
                tm_errore_lancia("TR-0703", funzione->posizione,
                                 "Controllare il nome del membro nella documentazione della "
                                 "biblioteca.",
                                 "Il modulo «%s» non esporta «%s».", funzione->oggetto->testo,
                                 funzione->testo);
            }
            return chiama_funzione_nativa(motore, nativa, posizionali, quanti_posizionali, nomi,
                                          nominati, quanti_nominati, posizione);
        }
        Valore *oggetto = valuta(motore, funzione->oggetto);
        if (oggetto->tipo == V_MODULO) {
            Valore *membro = tm_libreria_cerca(motore, oggetto->testo ? oggetto->testo : oggetto->nome,
                                               funzione->testo);
            if (membro != NULL)
                return chiama_funzione_nativa(motore, membro, posizionali, quanti_posizionali, nomi,
                                              nominati, quanti_nominati, posizione);
        }
        return tm_motore_chiama_metodo(motore, oggetto, funzione->testo, posizionali,
                                       quanti_posizionali, nominati, quanti_nominati, posizione);
    }
    Valore *valore = valuta(motore, funzione);
    if (valore != NULL && valore->tipo == V_FUNZIONE)
        return chiama_funzione_nativa(motore, valore, posizionali, quanti_posizionali, nomi, nominati,
                                      quanti_nominati, posizione);
    if (valore != NULL && valore->tipo == V_MOTIVO)
        return applica_motivo(motore, valore->nome, posizionali, quanti_posizionali, nomi, nominati,
                              quanti_nominati, posizione);
    tm_errore_lancia("TR-0314", posizione,
                     "Chiamare una funzione della libreria standard, un motivo o una struttura.",
                     "Il valore di tipo %s non è chiamabile.", tm_valore_tipo_nome(valore));
    return tm_valore_nullo();
}

/* ============================================================================ accessi */
static Valore *accedi_campo(Motore *motore, Valore *oggetto, const char *nome, Posizione posizione) {
    (void)motore;
    if (oggetto == NULL) oggetto = tm_valore_nullo();
    switch (oggetto->tipo) {
        case V_STRUTTURA: {
            Valore *valore = tm_mappa_cerca(oggetto, tm_valore_testo(nome));
            if (valore == NULL) {
                tm_errore_lancia("TR-0312", posizione,
                                 "Controllare il nome del campo nella definizione della struttura.",
                                 "La struttura %s non ha un campo chiamato «%s».",
                                 oggetto->nome ? oggetto->nome : "", nome);
            }
            return valore;
        }
        case V_MAPPA: {
            Valore *valore = tm_mappa_cerca(oggetto, tm_valore_testo(nome));
            if (valore == NULL) {
                tm_errore_lancia("TR-0311", posizione,
                                 "Usare «ha_chiave(mappa; «nome»)» per verificare la presenza.",
                                 "La mappa non contiene la chiave «%s».", nome);
            }
            return valore;
        }
        case V_ESITO:
            if (strcmp(nome, "riuscito") == 0) return tm_valore_logico(oggetto->logico);
            if (strcmp(nome, "valore") == 0)
                return oggetto->logico ? oggetto->valore_interno : tm_valore_nullo();
            if (strcmp(nome, "errore") == 0)
                return oggetto->logico ? tm_valore_nullo() : oggetto->valore_interno;
            break;
        case V_ERRORE:
            if (strcmp(nome, "messaggio") == 0) return tm_valore_testo(oggetto->messaggio);
            if (strcmp(nome, "codice") == 0) return tm_valore_testo(oggetto->codice);
            if (strcmp(nome, "origine") == 0) return tm_valore_testo("");
            break;
        case V_RISORSA:
            if (strcmp(nome, "nome") == 0) return tm_valore_testo(oggetto->nome);
            if (strcmp(nome, "chiusa") == 0) return tm_valore_logico(oggetto->logico);
            break;
        case V_RIFERIMENTO_FILO:
            if (strcmp(nome, "nome") == 0) return tm_valore_testo(oggetto->nome);
            break;
        case V_RIFERIMENTO_NODO:
            if (strcmp(nome, "nome") == 0) return tm_valore_testo(oggetto->nome);
            break;
        case V_MODULO: {
            Valore *membro = tm_libreria_cerca(motore, oggetto->testo ? oggetto->testo : oggetto->nome,
                                               nome);
            if (membro != NULL) return membro;
            tm_errore_lancia("TR-0703", posizione, "Controllare il nome del membro.",
                             "Il modulo «%s» non esporta «%s».",
                             oggetto->nome ? oggetto->nome : "", nome);
        }
        default:
            break;
    }
    tm_errore_lancia("TR-0312", posizione,
                     "Controllare il nome del campo nella definizione della struttura.",
                     "Il valore di tipo %s non ha un campo chiamato «%s».",
                     tm_valore_tipo_nome(oggetto), nome);
    return tm_valore_nullo();
}

Valore *tm_motore_accedi_campo(Motore *motore, Valore *oggetto, const char *nome, Posizione posizione) {
    return accedi_campo(motore, oggetto, nome, posizione);
}

Valore *tm_motore_accedi_indice(Motore *motore, Valore *oggetto, Valore *indice, Posizione posizione) {
    (void)motore;
    if (oggetto == NULL) oggetto = tm_valore_nullo();
    if (oggetto->tipo == V_LISTA || oggetto->tipo == V_TUPLA) {
        if (indice == NULL) {
            Valore *lista = tm_valore_lista();
            for (int i = 0; i < oggetto->quanti_elementi; i++)
                tm_valore_aggiungi_elemento(lista, oggetto->elementi[i]);
            return lista;
        }
        long long posizione_i = tm_valore_a_intero(indice, posizione);
        long long quanti = oggetto->quanti_elementi;
        if (posizione_i < 0) posizione_i += quanti;
        if (posizione_i < 0 || posizione_i >= quanti) {
            tm_errore_lancia("TR-0308", posizione, NULL,
                             "L'indice %lld è fuori dai limiti (lunghezza %lld).", posizione_i,
                             quanti);
        }
        return oggetto->elementi[posizione_i];
    }
    if (oggetto->tipo == V_TESTO) {
        size_t quanti = tm_utf8_lunghezza(oggetto->testo);
        if (indice == NULL) return tm_valore_testo(oggetto->testo);
        long long posizione_i = tm_valore_a_intero(indice, posizione);
        if (posizione_i < 0) posizione_i += (long long)quanti;
        if (posizione_i < 0 || posizione_i >= (long long)quanti) {
            tm_errore_lancia("TR-0308", posizione, NULL,
                             "L'indice %lld è fuori dai limiti del testo (lunghezza %zu).",
                             posizione_i, quanti);
        }
        char *carattere = tm_utf8_carattere(oggetto->testo, (size_t)posizione_i, NULL);
        Valore *v = tm_valore_testo(carattere);
        free(carattere);
        return v;
    }
    if (oggetto->tipo == V_MAPPA) {
        if (indice == NULL) {
            Valore *lista = tm_valore_lista();
            for (int i = 0; i < oggetto->quante_voci; i++)
                tm_valore_aggiungi_elemento(lista, oggetto->voci[i].chiave);
            return lista;
        }
        Valore *valore = tm_mappa_cerca(oggetto, indice);
        if (valore == NULL) {
            char *testo = tm_valore_testo_di(indice);
            tm_errore_lancia("TR-0311", posizione, NULL, "La chiave %s non è presente nella mappa.",
                             testo);
        }
        return valore;
    }
    if (oggetto->tipo == V_INTERVALLO) {
        long long quanti = 0;
        for (long long v = oggetto->inizio; oggetto->passo > 0 ? v <= oggetto->fine
                                                               : v >= oggetto->fine;
             v += oggetto->passo)
            quanti++;
        if (indice == NULL) {
            Valore *lista = tm_valore_lista();
            for (long long v = oggetto->inizio; oggetto->passo > 0 ? v <= oggetto->fine
                                                                   : v >= oggetto->fine;
                 v += oggetto->passo)
                tm_valore_aggiungi_elemento(lista, tm_valore_intero(v));
            return lista;
        }
        long long posizione_i = tm_valore_a_intero(indice, posizione);
        if (posizione_i < 0) posizione_i += quanti;
        if (posizione_i < 0 || posizione_i >= quanti) {
            tm_errore_lancia("TR-0308", posizione, NULL,
                             "L'indice %lld è fuori dai limiti dell'intervallo.", posizione_i);
        }
        return tm_valore_intero(oggetto->inizio + posizione_i * oggetto->passo);
    }
    tm_errore_lancia("TR-0304", posizione, NULL,
                     "Il tipo %s non supporta l'indicizzazione.", tm_valore_tipo_nome(oggetto));
    return tm_valore_nullo();
}

Valore *tm_motore_itera(Motore *motore, Valore *valore, Posizione posizione, int *quanti) {
    (void)motore;
    *quanti = 0;
    if (valore == NULL) valore = tm_valore_nullo();
    switch (valore->tipo) {
        case V_LISTA:
        case V_TUPLA:
        case V_INSIEME: {
            Valore **elementi =
                tm_alloc(sizeof(Valore *) * (size_t)(valore->quanti_elementi + 1));
            for (int i = 0; i < valore->quanti_elementi; i++) elementi[i] = valore->elementi[i];
            *quanti = valore->quanti_elementi;
            return (Valore *)elementi;
        }
        case V_MAPPA: {
            Valore **elementi = tm_alloc(sizeof(Valore *) * (size_t)(valore->quante_voci + 1));
            for (int i = 0; i < valore->quante_voci; i++) {
                Valore *coppia = tm_valore_tupla();
                tm_valore_aggiungi_elemento(coppia, valore->voci[i].chiave);
                tm_valore_aggiungi_elemento(coppia, valore->voci[i].valore);
                elementi[i] = coppia;
            }
            *quanti = valore->quante_voci;
            return (Valore *)elementi;
        }
        case V_TESTO: {
            size_t n = tm_utf8_lunghezza(valore->testo);
            Valore **elementi = tm_alloc(sizeof(Valore *) * (n + 1));
            size_t consumati = 0, i = 0;
            const char *p = valore->testo;
            while (*p && i < n) {
                tm_utf8_code_point(p, &consumati);
                char *carattere = tm_strndup(p, consumati);
                elementi[i++] = tm_valore_testo(carattere);
                free(carattere);
                p += consumati;
            }
            *quanti = (int)n;
            return (Valore *)elementi;
        }
        case V_INTERVALLO: {
            long long quanti_stimati = 0;
            for (long long v = valore->inizio; valore->passo > 0 ? v <= valore->fine
                                                                 : v >= valore->fine;
                 v += valore->passo)
                quanti_stimati++;
            Valore **elementi = tm_alloc(sizeof(Valore *) * (size_t)(quanti_stimati + 1));
            long long i = 0;
            for (long long v = valore->inizio; valore->passo > 0 ? v <= valore->fine
                                                                 : v >= valore->fine;
                 v += valore->passo)
                elementi[i++] = tm_valore_intero(v);
            *quanti = (int)quanti_stimati;
            return (Valore *)elementi;
        }
        default:
            break;
    }
    tm_errore_lancia("TR-0304", posizione,
                     "Iterare una lista, una tupla, un insieme, una mappa, un testo o un intervallo.",
                     "Il valore di tipo %s non è iterabile.", tm_valore_tipo_nome(valore));
    return NULL;
}

/* ============================================================================ istruzioni */
static Valore *esegui_blocco(Motore *motore, NodoAST **istruzioni, int quante, int nuovo_ambito) {
    Ambito *precedente = motore->ambito;
    if (nuovo_ambito) motore->ambito = ambito_nuovo("blocco", precedente);
    Valore *ultimo = tm_valore_nullo();
    for (int i = 0; i < quante; i++) {
        ultimo = esegui_istruzione(motore, istruzioni[i]);
        if (segnale_attivo) break;
    }
    if (nuovo_ambito) {
        Ambito *creato = motore->ambito;
        motore->ambito = precedente;
        ambito_rilascia(creato);
    }
    return ultimo;
}

Valore *tm_motore_esegui_blocco(Motore *motore, NodoAST **istruzioni, int quante, int nuovo_ambito) {
    return esegui_blocco(motore, istruzioni, quante, nuovo_ambito);
}

static Valore *esegui_mostra(Motore *motore, NodoAST *istruzione) {
    Valore *valore = valuta(motore, istruzione->espressione);
    char *testo = tm_valore_testo_di(valore);
    tm_motore_scrivi(motore, testo);
    free(testo);
    return valore;
}

static void assegna_bersaglio(Motore *motore, NodoAST *bersaglio, Valore *nuovo, Posizione posizione) {
    if (bersaglio->genere == N_RIFERIMENTO) {
        const char *nome = bersaglio->testo;
        Filo *filo = rete_cerca_filo(&motore->rete, nome);
        if (filo != NULL) {
            if (filo->tipo_annotato != NULL) {
                NodoAST tipo;
                memset(&tipo, 0, sizeof(tipo));
                tipo.testo = filo->tipo_annotato;
                tipo.genere = N_TIPO_NOME;
                if (!tipo_compatibile(nuovo, &tipo))
                    tm_errore_lancia("TR-0303", posizione, NULL,
                                     "Il valore non è compatibile con il tipo «%s» del filo «%s».",
                                     filo->tipo_annotato, nome);
            }
            tm_motore_aggiorna_filo(motore, nome, nuovo, posizione);
            return;
        }
        Legame *legame = legame_cerca(motore->ambito, nome);
        if (legame == NULL || (!legame->è_filo && !legame->è_nodo)) {
            /* assegnamento a un nome nuovo nell'ambito corrente */
            Legame *nuovo_legame = legame_aggiungi(motore->ambito, nome);
            legame_imposta(nuovo_legame, nuovo);
            return;
        }
        if (legame->è_filo) {
            tm_motore_aggiorna_filo(motore, legame->nome_filo, nuovo, posizione);
            return;
        }
        tm_errore_lancia("TR-0310", posizione, NULL, "Il nome «%s» non è aggiornabile.", nome);
    }
    if (bersaglio->genere == N_ACCESSO || bersaglio->genere == N_INDICE) {
        /* ricostruisce la catena fino al filo radice */
        NodoAST *catena[64];
        int quanti = 0;
        NodoAST *corrente = bersaglio;
        while ((corrente->genere == N_ACCESSO || corrente->genere == N_INDICE) && quanti < 64) {
            catena[quanti++] = corrente;
            corrente = corrente->oggetto;
        }
        if (corrente->genere != N_RIFERIMENTO)
            tm_errore_lancia("TR-0214", posizione, NULL,
                             "La destinazione di «aggiorna» deve partire da un filo.");
        const char *nome = corrente->testo;
        Legame *legame = legame_cerca(motore->ambito, nome);
        Valore *radice = NULL;
        if (legame != NULL && legame->è_filo) radice = rete_leggi_filo(motore, legame->nome_filo, posizione);
        else radice = rete_leggi_filo(motore, nome, posizione);
        Valore *valore = nuovo;
        for (int i = quanti - 1; i >= 0; i--) {
            NodoAST *passo = catena[i];
            if (passo->genere == N_ACCESSO) {
                /* l'accesso a un campo vale solo per strutture; per una mappa si usa
                   l'indicizzazione (dati[«chiave»]) */
                if (radice->tipo != V_STRUTTURA) {
                    tm_errore_lancia("TR-0312", posizione, NULL,
                                     "Il valore di tipo %s non ha campi.",
                                     tm_valore_tipo_nome(radice));
                }
                int trovata = 0;
                for (int j = 0; j < radice->quante_voci; j++)
                    if (radice->voci[j].chiave->tipo == V_TESTO &&
                        strcmp(radice->voci[j].chiave->testo, passo->testo) == 0)
                        trovata = 1;
                if (!trovata) {
                    tm_errore_lancia("TR-0312", posizione, NULL,
                                     "Il valore non ha un campo chiamato «%s».", passo->testo);
                }
                Valore *aggiornata = tm_valore_nuovo(V_STRUTTURA);
                aggiornata->nome = tm_strdup(radice->nome);
                for (int j = 0; j < radice->quante_voci; j++) {
                    int chiave = radice->voci[j].chiave->tipo == V_TESTO &&
                                 strcmp(radice->voci[j].chiave->testo, passo->testo) == 0;
                    tm_valore_aggiungi_voce(aggiornata, tm_valore_copia(radice->voci[j].chiave),
                                            chiave ? valore
                                                   : tm_valore_copia(radice->voci[j].valore));
                }
                radice = aggiornata;
            } else {
                Valore *indice = passo->indice ? valuta(motore, passo->indice) : NULL;
                if (radice->tipo == V_LISTA) {
                    long long posizione_i = tm_valore_a_intero(indice, posizione);
                    if (posizione_i < 0) posizione_i += radice->quanti_elementi;
                    if (posizione_i < 0 || posizione_i >= radice->quanti_elementi)
                        tm_errore_lancia("TR-0308", posizione, NULL,
                                         "L'indice %lld è fuori dai limiti.", posizione_i);
                    Valore *lista = tm_valore_lista();
                    for (int j = 0; j < radice->quanti_elementi; j++)
                        tm_valore_aggiungi_elemento(
                            lista, j == posizione_i ? valore : tm_valore_copia(radice->elementi[j]));
                    radice = lista;
                } else if (radice->tipo == V_MAPPA) {
                    Valore *mappa = tm_valore_mappa();
                    int sostituita = 0;
                    for (int j = 0; j < radice->quante_voci; j++) {
                        int uguale = tm_valore_uguale(radice->voci[j].chiave, indice);
                        tm_valore_aggiungi_voce(mappa, tm_valore_copia(radice->voci[j].chiave),
                                                uguale ? valore : tm_valore_copia(radice->voci[j].valore));
                        if (uguale) sostituita = 1;
                    }
                    if (!sostituita)
                        tm_valore_aggiungi_voce(mappa, indice, valore);
                    radice = mappa;
                } else {
                    tm_errore_lancia("TR-0304", posizione, NULL,
                                     "Il tipo %s non supporta l'aggiornamento per indice.",
                                     tm_valore_tipo_nome(radice));
                }
            }
        }
        if (legame != NULL && legame->è_filo)
            tm_motore_aggiorna_filo(motore, legame->nome_filo, radice, posizione);
        else
            tm_motore_aggiorna_filo(motore, nome, radice, posizione);
        return;
    }
    tm_errore_lancia("TR-0214", posizione,
                     "Aggiornare un filo, un campo di struttura o un elemento di collezione.",
                     "La destinazione di «aggiorna» non è una posizione valida.");
}

static Valore *esegui_aggiorna(Motore *motore, NodoAST *istruzione) {
    Valore *nuovo = valuta(motore, istruzione->espressione);
    assegna_bersaglio(motore, istruzione->bersaglio, nuovo, istruzione->posizione);
    return nuovo;
}

static Valore *esegui_applica(Motore *motore, NodoAST *istruzione) {
    NodoAST *contenitore = istruzione->valore;
    int quanti = contenitore ? contenitore->quanti_figli : 0;
    Valore **posizionali = tm_alloc(sizeof(Valore *) * (size_t)(quanti + 1));
    Valore **nominati = tm_alloc(sizeof(Valore *) * (size_t)(quanti + 1));
    char **nomi = tm_alloc(sizeof(char *) * (size_t)(quanti + 1));
    int quanti_posizionali = 0, quanti_nominati = 0;
    for (int i = 0; i < quanti; i++) {
        NodoAST *argomento = contenitore->figli[i];
        Valore *valore = valuta(motore, argomento->valore);
        if (argomento->testo == NULL) posizionali[quanti_posizionali++] = valore;
        else {
            nomi[quanti_nominati] = argomento->testo;
            nominati[quanti_nominati++] = valore;
        }
    }
    Valore *risultato = applica_motivo(motore, istruzione->testo, posizionali, quanti_posizionali,
                                       nomi, nominati, quanti_nominati, istruzione->posizione);
    free(posizionali);
    free(nominati);
    free(nomi);
    for (int i = 0; i < istruzione->quanti_figli; i++) {
        NodoAST *legame = istruzione->figli[i];
        Valore *valore = risultato;
        if (legame->quanti_nomi > 1) {
            /* «annoda (a; b)» lega lo stesso risultato a più nomi, senza destrutturarlo:
               è la semantica dell'interprete di riferimento, in cui il motivo restituisce
               un solo valore */
            for (int j = 0; j < legame->quanti_nomi; j++) {
                Legame *l = legame_aggiungi(motore->ambito, legame->nomi[j]);
                if (l->valore == NULL) legame_imposta(l, risultato ? risultato : tm_valore_nullo());
            }
            continue;
        }
        const char *nome = legame->nomi[0];
        if (legame->testo != NULL) {
            tm_errore_lancia("TR-0506", legame->posizione, NULL,
                             "Il motivo restituisce un solo valore: impossibile annodarlo con "
                             "«come».");
        }
        if (legame->testo != NULL && risultato->tipo == V_MAPPA) {
            Valore *pezzo = tm_mappa_cerca(risultato, tm_valore_testo(legame->testo));
            if (pezzo == NULL)
                tm_errore_lancia("TR-0506", legame->posizione, NULL,
                                 "Il motivo non restituisce un risultato chiamato «%s».",
                                 legame->testo);
            Legame *l = legame_aggiungi(motore->ambito, nome);
            if (l->valore == NULL) legame_imposta(l, pezzo);
            continue;
        }
        /* il valore annodato è il risultato del motivo, qualunque sia la sua forma */
        Legame *l = legame_aggiungi(motore->ambito, nome);
        if (l->valore == NULL) legame_imposta(l, valore ? valore : tm_valore_nullo());
    }
    return tm_valore_nullo();
}

static Valore *esegui_effetto(Motore *motore, NodoAST *istruzione) {
    /* idempotenza per «esegui … una volta»: chiave espressione + argomenti valutati */
    char *chiave = NULL;
    if (istruzione->logico) {
        char *descrizione = tm_formatta("%p", (void *)istruzione->espressione);
        chiave = descrizione;
        for (int i = 0; i < motore->quante_idempotenze; i++) {
            if (strcmp(motore->chiavi_idempotenza[i], chiave) == 0) {
                free(chiave);
                return motore->risultati_idempotenza[i];
            }
        }
    }
    motore->profondita_effetti++;
    Valore *valore = valuta(motore, istruzione->espressione);
    motore->profondita_effetti--;
    if (chiave != NULL) {
        if (motore->quante_idempotenze == motore->stabilita_idempotenze) {
            motore->stabilita_idempotenze =
                motore->stabilita_idempotenze ? motore->stabilita_idempotenze * 2 : 8;
            motore->chiavi_idempotenza = tm_realloc(
                motore->chiavi_idempotenza,
                sizeof(char *) * (size_t)motore->stabilita_idempotenze);
            motore->risultati_idempotenza = tm_realloc(
                motore->risultati_idempotenza,
                sizeof(Valore *) * (size_t)motore->stabilita_idempotenze);
        }
        motore->chiavi_idempotenza[motore->quante_idempotenze] = chiave;
        motore->risultati_idempotenza[motore->quante_idempotenze] = valore;
        motore->quante_idempotenze++;
    }
    return valore;
}

static Valore *esegui_se(Motore *motore, NodoAST *istruzione) {
    for (int i = 0; i < istruzione->quanti_figli; i++) {
        NodoAST *ramo = istruzione->figli[i];
        Valore *condizione = valuta(motore, ramo->condizione);
        if (tm_valore_verita(condizione, ramo->condizione->posizione))
            return esegui_blocco(motore, ramo->figli, ramo->quanti_figli, 1);
    }
    if (istruzione->corpo != NULL)
        return esegui_blocco(motore, istruzione->corpo->figli, istruzione->corpo->quanti_figli, 1);
    return tm_valore_nullo();
}

static Valore *esegui_scegli(Motore *motore, NodoAST *istruzione) {
    Valore *soggetto = valuta(motore, istruzione->sinistra);
    for (int i = 0; i < istruzione->quanti_figli; i++) {
        NodoAST *ramo = istruzione->figli[i];
        /* i primi `quanti_casi` figli sono i valori dei casi, quelli in coda il corpo */
        int quanti_corpo = ramo->numero;
        int quanti_casi = ramo->quanti_figli - quanti_corpo;
        for (int j = 0; j < quanti_casi; j++) {
            Valore *valore = valuta(motore, ramo->figli[j]);
            if (tm_valore_uguale(soggetto, valore))
                return esegui_blocco(motore, ramo->figli + quanti_casi, quanti_corpo, 1);
        }
    }
    if (istruzione->corpo != NULL)
        return esegui_blocco(motore, istruzione->corpo->figli, istruzione->corpo->quanti_figli, 1);
    return tm_valore_nullo();
}

static Valore *esegui_per(Motore *motore, NodoAST *istruzione) {
    Valore *iterabile = valuta(motore, istruzione->iterabile);
    int quanti = 0;
    Valore **elementi = (Valore **)tm_motore_itera(motore, iterabile, istruzione->iterabile->posizione,
                                                   &quanti);
    Valore *ultimo = tm_valore_nullo();
    for (int i = 0; i < quanti; i++) {
        Legame *legame = legame_aggiungi(motore->ambito, istruzione->testo);
        legame_imposta(legame, elementi[i]);
        ultimo = esegui_blocco(motore, istruzione->figli, istruzione->quanti_figli, 1);
        if (segnale_attivo) {
            if (segnale_corrente.genere == 0) {
                segnale_azzera();
                tm_errore_azzera();
                break;
            }
            if (segnale_corrente.genere == 1) {
                segnale_azzera();
                tm_errore_azzera();
                continue;
            }
            break;
        }
    }
    free(elementi);
    return ultimo;
}

static Valore *esegui_ripeti(Motore *motore, NodoAST *istruzione) {
    long long volte = tm_valore_a_intero(valuta(motore, istruzione->espressione), istruzione->posizione);
    Valore *ultimo = tm_valore_nullo();
    for (long long i = 0; i < volte; i++) {
        ultimo = esegui_blocco(motore, istruzione->figli, istruzione->quanti_figli, 1);
        if (segnale_attivo) {
            if (segnale_corrente.genere == 0) {
                segnale_azzera();
                tm_errore_azzera();
                break;
            }
            if (segnale_corrente.genere == 1) {
                segnale_azzera();
                tm_errore_azzera();
                continue;
            }
            break;
        }
    }
    return ultimo;
}

static Valore *esegui_mentre(Motore *motore, NodoAST *istruzione) {
    Valore *ultimo = tm_valore_nullo();
    long long giri = 0;
    while (1) {
        Valore *condizione = valuta(motore, istruzione->condizione);
        if (!tm_valore_verita(condizione, istruzione->condizione->posizione)) break;
        ultimo = esegui_blocco(motore, istruzione->figli, istruzione->quanti_figli, 1);
        if (segnale_attivo) {
            if (segnale_corrente.genere == 0) {
                segnale_azzera();
                tm_errore_azzera();
                break;
            }
            if (segnale_corrente.genere == 1) {
                segnale_azzera();
                tm_errore_azzera();
                giri++;
                continue;
            }
            break;
        }
        giri++;
        if (giri > 10000000) {
            tm_errore_lancia("TR-0309", istruzione->posizione,
                             "Verificare che la condizione possa diventare falsa.",
                             "Il ciclo «mentre» ha superato dieci milioni di iterazioni.");
        }
    }
    return ultimo;
}

static void errore_libera_copia(Errore *e) {
    if (e == NULL) return;
    free(e->messaggio);
    free(e->suggerimento);
    free(e->riga_sorgente);
    memset(e, 0, sizeof(*e));
}

/*: Cattura l'errore attivo in una copia e azzera lo stato di errore. */
static void errore_cattura(Errore *destinazione) {
    tm_errore_copia(destinazione);
    tm_errore_azzera();
    tm_errore_sopprimi_riga(0);
}

static Valore *esegui_prova(Motore *motore, NodoAST *istruzione) {
    Valore *risultato = tm_valore_nullo();
    Errore da_rilanciare;
    memset(&da_rilanciare, 0, sizeof(da_rilanciare));
    int rilanciare = 0;

    /* --- corpo della prova ------------------------------------------------ */
    TmGuardia g1;
    tm_guardia_entra(&g1);
    if (setjmp(g1.salto) == 0) {
        risultato = esegui_blocco(motore, istruzione->figli, istruzione->quanti_figli, 1);
        tm_guardia_esci(&g1);
    } else {
        tm_guardia_esci(&g1);
        if (!segnale_attivo && tm_errore_attivo()) {
            errore_cattura(&da_rilanciare);
            Valore *errore = tm_valore_errore(da_rilanciare.messaggio, da_rilanciare.codice);
            Legame *legame = legame_aggiungi(motore->ambito, istruzione->testo);
            Valore *precedente = legame->valore;
            legame_imposta(legame, errore);
            TmGuardia g2;
            tm_guardia_entra(&g2);
            if (setjmp(g2.salto) == 0) {
                if (istruzione->corpo != NULL)
                    risultato = esegui_blocco(motore, istruzione->corpo->figli,
                                              istruzione->corpo->quanti_figli, 1);
                tm_guardia_esci(&g2);
                errore_libera_copia(&da_rilanciare);
            } else {
                tm_guardia_esci(&g2);
                errore_libera_copia(&da_rilanciare);
                if (!segnale_attivo && tm_errore_attivo()) {
                    errore_cattura(&da_rilanciare);
                    rilanciare = 1;
                }
            }
            tm_valore_trattieni(precedente);
            tm_valore_rilascia(legame->valore);
            legame->valore = precedente;
            tm_valore_rilascia(errore);
        }
    }

    /* --- finalmente: viene eseguito in ogni caso ------------------------- */
    if (istruzione->altrimenti != NULL && !segnale_attivo) {
        TmGuardia g3;
        tm_guardia_entra(&g3);
        if (setjmp(g3.salto) == 0) {
            esegui_blocco(motore, istruzione->altrimenti->figli, istruzione->altrimenti->quanti_figli, 1);
            tm_guardia_esci(&g3);
        } else {
            tm_guardia_esci(&g3);
            errore_libera_copia(&da_rilanciare);
            if (!segnale_attivo && tm_errore_attivo()) {
                errore_cattura(&da_rilanciare);
                rilanciare = 1;
            }
        }
    }

    if (rilanciare) {
        tm_errore_ripristina(&da_rilanciare);
        errore_libera_copia(&da_rilanciare);
        tm_errore_rilancia();
    }
    errore_libera_copia(&da_rilanciare);
    return risultato;
}

static Valore *esegui_lancia(Motore *motore, NodoAST *istruzione) {
    Valore *valore = valuta(motore, istruzione->espressione);
    if (valore == NULL || valore->tipo != V_ERRORE) {
        tm_errore_lancia("TR-0309", istruzione->posizione,
                         "Usare «errore(«messaggio»; codice: «…»)» per costruire l'errore.",
                         "«lancia» richiede un valore di tipo errore.");
    }
    tm_errore_lancia(valore->codice, istruzione->posizione, NULL, "%s", valore->messaggio);
    return tm_valore_nullo();
}

static Valore *esegui_attendi(Motore *motore, NodoAST *istruzione) {
    if (strcmp(istruzione->testo, "tempo") == 0) {
        double secondi = tm_valore_a_reale(valuta(motore, istruzione->espressione),
                                           istruzione->posizione);
        if (secondi > 60) {
            tm_errore_lancia("TR-0602", istruzione->posizione,
                             "Le attese lunghe appartengono ai servizi, non ai programmi batch.",
                             "L'attesa supera il limite consentito di 60 secondi in un programma "
                             "non interattivo.");
        }
        if (secondi > 0) {
            struct timespec richiesta;
            richiesta.tv_sec = (time_t)secondi;
            richiesta.tv_nsec = (long)((secondi - (double)richiesta.tv_sec) * 1e9);
            nanosleep(&richiesta, NULL);
        }
        return tm_valore_nullo();
    }
    if (strcmp(istruzione->testo, "attività") == 0) {
        Valore *nome = valuta(motore, istruzione->espressione);
        char *testo = tm_valore_testo_di(nome);
        tm_errore_lancia("TR-0603", istruzione->posizione,
                         "Le attività concorrenti sono fornite dai servizi.",
                         "Nessuna attività chiamata «%s» è in esecuzione.", testo);
    }
    tm_errore_lancia("TR-0603", istruzione->posizione,
                     "Dichiarare un servizio web prima di attendere eventi.",
                     "L'attesa di un evento richiede un servizio attivo che lo produca.");
    return tm_valore_nullo();
}

/*: Chiude una risorsa: invoca il chiudi registrato dalla biblioteca, una sola volta. */
static void chiudi_risorsa_valore(Valore *risorsa) {
    if (risorsa == NULL || risorsa->tipo != V_RISORSA || risorsa->logico) return;
    risorsa->logico = 1;
    if (risorsa->nativa != NULL) {
        /* la funzione di chiusura è memorizzata nel campo nativa della risorsa */
        risorsa->nativa(NULL, NULL, 0, NULL, NULL, 0, (Posizione){0, 0, NULL});
    }
}

static Valore *esegui_istruzione(Motore *motore, NodoAST *istruzione) {
    if (tm_interruzione_attiva()) {
        /* il segnale resta alzato: la console lo consuma dopo aver riconosciuto l'errore */
        tm_errore_lancia_senza_posizione("TR-0001", "Interrotto.");
    }
    switch (istruzione->genere) {
        case N_MOSTRA:
            return esegui_mostra(motore, istruzione);
        case N_AGGIORNA:
            return esegui_aggiorna(motore, istruzione);
        case N_APPLICA:
            return esegui_applica(motore, istruzione);
        case N_ESEGUI:
            return esegui_effetto(motore, istruzione);
        case N_SE:
            return esegui_se(motore, istruzione);
        case N_SCEGLI:
            return esegui_scegli(motore, istruzione);
        case N_PER_OGNI:
            return esegui_per(motore, istruzione);
        case N_RIPETI:
            return esegui_ripeti(motore, istruzione);
        case N_MENTRE:
            return esegui_mentre(motore, istruzione);
        case N_PROVA:
            return esegui_prova(motore, istruzione);
        case N_LANCIA:
            return esegui_lancia(motore, istruzione);
        case N_ATTENDI:
            return esegui_attendi(motore, istruzione);
        case N_SOSPENDI:
            return tm_valore_nullo();
        case N_FERMA:
            segnale_invia(0, NULL);
            return tm_valore_nullo();
        case N_CONTINUA:
            segnale_invia(1, NULL);
            return tm_valore_nullo();
        case N_RESTITUISCI: {
            Valore *valore = istruzione->espressione ? valuta(motore, istruzione->espressione)
                                                     : tm_valore_nullo();
            segnale_invia(2, valore);
            return valore;
        }
        case N_ESPRESSIONE_ISTRUZIONE:
            return valuta(motore, istruzione->espressione);
        case N_DICHIARAZIONE_FILO: {
            Valore *valore = istruzione->valore ? valuta(motore, istruzione->valore)
                                                : tm_valore_nullo();
            if (legame_locale(motore->ambito, istruzione->testo) != NULL) {
                tm_errore_lancia("TR-0204", istruzione->posizione, NULL,
                                 "Il nome «%s» è già dichiarato in questo ambito.",
                                 istruzione->testo);
            }
            Legame *legame = legame_aggiungi(motore->ambito, istruzione->testo);
            legame_imposta(legame, valore);
            legame->fisso = istruzione->fisso;
            return valore;
        }
        case N_IMPORTAZIONE:
            importa_modulo(motore, istruzione);
            return tm_valore_nullo();
        case N_USA_RISORSA: {
            Valore *risorsa = valuta(motore, istruzione->espressione);
            Legame *legame = legame_aggiungi(motore->ambito, istruzione->testo);
            legame_imposta(legame, risorsa);
            Valore *ultimo = tm_valore_nullo();
            TmGuardia guardia;
            tm_guardia_entra(&guardia);
            if (setjmp(guardia.salto) == 0) {
                ultimo = esegui_blocco(motore, istruzione->figli, istruzione->quanti_figli, 0);
                tm_guardia_esci(&guardia);
            } else {
                tm_guardia_esci(&guardia);
                if (risorsa->tipo == V_RISORSA) risorsa->logico = 1;
                tm_errore_lancia_senza_posizione("TR-0604", "la risorsa è stata chiusa");
            }
            if (risorsa->tipo == V_RISORSA) risorsa->logico = 1;
            return ultimo;
        }
        case N_CHIUDI_RISORSA: {
            /* la risorsa può essere stata aperta con «risorsa nome = …» oppure con
               «usa risorsa nome = …»: in entrambi i casi è un legame dell'ambito corrente */
            Legame *legame = legame_cerca(motore->ambito, istruzione->testo);
            if (legame == NULL || legame->valore == NULL || legame->valore->tipo != V_RISORSA) {
                tm_errore_lancia("TR-0604", istruzione->posizione, NULL,
                                 "La risorsa «%s» non è aperta.", istruzione->testo);
            }
            if (legame->valore->logico) {
                tm_errore_lancia("TR-0604", istruzione->posizione, NULL,
                                 "La risorsa «%s» è già stata chiusa.", istruzione->testo);
            }
            chiudi_risorsa_valore(legame->valore);
            return tm_valore_nullo();
        }
        default:
            /* dichiarazioni eseguite al momento della registrazione */
            return tm_valore_nullo();
    }
}

/* ============================================================================ ingresso */
Valore *tm_motore_esegui(Motore *motore) {
    if (motore->programma == NULL) return tm_valore_nullo();
    tm_motore_registra_programma(motore, motore->programma);
    Valore *ultimo = tm_valore_nullo();
    for (int i = 0; i < motore->programma->quanti_istruzioni; i++) {
        ultimo = esegui_istruzione(motore, motore->programma->istruzioni[i]);
        if (segnale_attivo) {
            if (segnale_corrente.genere == 2) {
                segnale_azzera();
                tm_errore_azzera();
            } else {
                segnale_azzera();
                tm_errore_azzera();
            }
        }
    }
    return ultimo;
}

Valore *tm_motore_valuta(Motore *motore, NodoAST *nodo) { return valuta(motore, nodo); }

Valore *tm_motore_esegui_istruzione(Motore *motore, NodoAST *istruzione) {
    return esegui_istruzione(motore, istruzione);
}

Valore *tm_motore_valuta_nodo(Motore *motore, const char *nome, Posizione posizione) {
    return valuta_nodo(motore, nome, posizione);
}

Valore *tm_motore_chiama(Motore *motore, NodoAST *funzione, Valore **posizionali,
                         int quanti_posizionali, char **nomi, Valore **nominati,
                         int quanti_nominati, Posizione posizione) {
    return chiama(motore, funzione, posizionali, quanti_posizionali, nomi, nominati, quanti_nominati,
                  posizione);
}

Valore *tm_motore_applica_motivo(Motore *motore, const char *nome, Valore **posizionali,
                                 int quanti_posizionali, char **nomi, Valore **nominati,
                                 int quanti_nominati, Posizione posizione) {
    return applica_motivo(motore, nome, posizionali, quanti_posizionali, nomi, nominati,
                          quanti_nominati, posizione);
}

/* ============================================================================ ispezione */
/*: Dipendenze dichiarate staticamente da un nodo, ricavate dal suo albero. */
static int dipendenze_statiche(Motore *motore, NodoAST *nodo, char ***nomi, int *quanti);

static void raccogli_riferimenti(Motore *motore, NodoAST *nodo, char ***nomi, int *quanti,
                                 int *capacita) {
    if (nodo == NULL) return;
    if (nodo->genere == N_RIFERIMENTO && nodo->testo != NULL) {
        int noto = rete_cerca_filo(&motore->rete, nodo->testo) != NULL ||
                   rete_cerca_nodo(&motore->rete, nodo->testo) != NULL;
        if (noto) {
            for (int i = 0; i < *quanti; i++)
                if (strcmp((*nomi)[i], nodo->testo) == 0) return;
            if (*quanti == *capacita) {
                *capacita = *capacita ? *capacita * 2 : 8;
                *nomi = tm_realloc(*nomi, sizeof(char *) * (size_t)*capacita);
            }
            (*nomi)[(*quanti)++] = tm_strdup(nodo->testo);
        }
        return;
    }
    for (int i = 0; i < nodo->quanti_figli; i++)
        raccogli_riferimenti(motore, nodo->figli[i], nomi, quanti, capacita);
    raccogli_riferimenti(motore, nodo->sinistra, nomi, quanti, capacita);
    raccogli_riferimenti(motore, nodo->destra, nomi, quanti, capacita);
    raccogli_riferimenti(motore, nodo->operando, nomi, quanti, capacita);
    raccogli_riferimenti(motore, nodo->corpo, nomi, quanti, capacita);
    raccogli_riferimenti(motore, nodo->altrimenti, nomi, quanti, capacita);
    raccogli_riferimenti(motore, nodo->valore, nomi, quanti, capacita);
    raccogli_riferimenti(motore, nodo->espressione, nomi, quanti, capacita);
    raccogli_riferimenti(motore, nodo->bersaglio, nomi, quanti, capacita);
    raccogli_riferimenti(motore, nodo->condizione, nomi, quanti, capacita);
    raccogli_riferimenti(motore, nodo->iterabile, nomi, quanti, capacita);
    raccogli_riferimenti(motore, nodo->chiave, nomi, quanti, capacita);
    raccogli_riferimenti(motore, nodo->indice, nomi, quanti, capacita);
    raccogli_riferimenti(motore, nodo->oggetto, nomi, quanti, capacita);
    /* gli identificatori di un accesso non sono dipendenze */
    (void)nodo;
}

static int dipendenze_statiche(Motore *motore, NodoAST *nodo, char ***nomi, int *quanti) {
    *nomi = NULL;
    *quanti = 0;
    int capacita = 0;
    raccogli_riferimenti(motore, nodo, nomi, quanti, &capacita);
    /* ordina alfabeticamente, come l'interprete di riferimento */
    for (int i = 0; i < *quanti; i++)
        for (int j = i + 1; j < *quanti; j++)
            if (strcmp((*nomi)[i], (*nomi)[j]) > 0) {
                char *t = (*nomi)[i];
                (*nomi)[i] = (*nomi)[j];
                (*nomi)[j] = t;
            }
    return *quanti;
}

/*: Rileva i cicli del grafo dichiarato e produce il testo «a → b → a». */
static char *rileva_cicli(Motore *motore) {
    int quanti = motore->rete.quanti_nodi;
    if (quanti == 0) return NULL;
    /* stato: 0 = non visitato, 1 = in visita, 2 = concluso */
    int *stato = tm_alloc(sizeof(int) * (size_t)quanti);
    char *risultato = NULL;
    /* visita iterativa con pila esplicita per ogni radice */
    for (int radice = 0; radice < quanti && risultato == NULL; radice++) {
        if (stato[radice] != 0) continue;
        int *cammino = tm_alloc(sizeof(int) * (size_t)(quanti + 1));
        int *indice_figlio = tm_alloc(sizeof(int) * (size_t)(quanti + 1));
        char ***figli = tm_alloc(sizeof(char **) * (size_t)(quanti + 1));
        int *quanti_figli = tm_alloc(sizeof(int) * (size_t)(quanti + 1));
        int profondita = 0;
        cammino[0] = radice;
        stato[radice] = 1;
        indice_figlio[0] = 0;
        quanti_figli[0] = dipendenze_statiche(motore, motore->rete.nodi[radice]->dichiarazione,
                                              &figli[0], &quanti_figli[0]);
        while (profondita >= 0 && risultato == NULL) {
            int corrente = cammino[profondita];
            if (indice_figlio[profondita] >= quanti_figli[profondita]) {
                stato[corrente] = 2;
                for (int k = 0; k < quanti_figli[profondita]; k++) free(figli[profondita][k]);
                free(figli[profondita]);
                profondita--;
                continue;
            }
            const char *nome_figlio = figli[profondita][indice_figlio[profondita]++];
            int indice = -1;
            for (int k = 0; k < quanti; k++)
                if (strcmp(motore->rete.nodi[k]->nome, nome_figlio) == 0) indice = k;
            if (indice < 0) continue;
            if (stato[indice] == 1) {
                /* ciclo: dal primo incontro del nodo fino a qui, più il nodo stesso */
                size_t capacita = 64, lunghezza = 0;
                char *testo = tm_alloc(capacita);
                testo[0] = '\0';
                int inizio = 0;
                for (int k = 0; k <= profondita; k++)
                    if (cammino[k] == indice) {
                        inizio = k;
                        break;
                    }
                for (int k = inizio; k <= profondita; k++) {
                    const char *nome = motore->rete.nodi[cammino[k]]->nome;
                    size_t n = strlen(nome) + 4;
                    if (lunghezza + n + 1 > capacita) {
                        while (lunghezza + n + 1 > capacita) capacita *= 2;
                        testo = tm_realloc(testo, capacita);
                    }
                    if (lunghezza) strcat(testo, " → ");
                    strcat(testo, nome);
                    lunghezza += strlen(nome) + (lunghezza ? 4 : 0);
                }
                char *completo = tm_formatta("%s → %s", testo, motore->rete.nodi[indice]->nome);
                free(testo);
                risultato = completo;
                break;
            }
            if (stato[indice] == 0) {
                stato[indice] = 1;
                profondita++;
                cammino[profondita] = indice;
                indice_figlio[profondita] = 0;
                quanti_figli[profondita] = dipendenze_statiche(
                    motore, motore->rete.nodi[indice]->dichiarazione, &figli[profondita],
                    &quanti_figli[profondita]);
            }
        }
        free(cammino);
        free(indice_figlio);
        free(figli);
        free(quanti_figli);
    }
    free(stato);
    return risultato;
}

char *tm_motore_stato_rete(Motore *motore) {
    size_t capacita = 512, lunghezza = 0;
    char *buffer = tm_alloc(capacita);
    buffer[0] = '\0';
#define AGGIUNGI(t)                                                                  \
    do {                                                                             \
        size_t n = strlen(t);                                                        \
        if (lunghezza + n + 1 > capacita) {                                          \
            while (lunghezza + n + 1 > capacita) capacita *= 2;                      \
            buffer = tm_realloc(buffer, capacita);                                    \
        }                                                                            \
        memcpy(buffer + lunghezza, t, n + 1);                                         \
        lunghezza += n;                                                               \
    } while (0)
    {
        char *riga = tm_formatta("Rete «principale»: %d fili, %d nodi\n\n",
                                 motore->rete.quanti_fili, motore->rete.quanti_nodi);
        AGGIUNGI(riga);
        free(riga);
    }
    if (motore->rete.quanti_fili > 0) {
        /* fili in ordine alfabetico */
        int *ordine = tm_alloc(sizeof(int) * (size_t)motore->rete.quanti_fili);
        for (int i = 0; i < motore->rete.quanti_fili; i++) ordine[i] = i;
        for (int i = 0; i < motore->rete.quanti_fili; i++)
            for (int j = i + 1; j < motore->rete.quanti_fili; j++)
                if (strcmp(motore->rete.fili[ordine[i]]->nome, motore->rete.fili[ordine[j]]->nome) >
                    0) {
                    int t = ordine[i];
                    ordine[i] = ordine[j];
                    ordine[j] = t;
                }
        AGGIUNGI("Fili:\n");
        for (int i = 0; i < motore->rete.quanti_fili; i++) {
            Filo *filo = motore->rete.fili[ordine[i]];
            char *valore = tm_valore_testo_di(filo->valore);
            char *stato = filo->fisso ? tm_strdup("fisso")
                                      : tm_formatta("v%lld", filo->versione);
            char *riga = tm_formatta("  %-24s %-12s %-10s %s", filo->nome,
                                     tm_valore_tipo_nome(filo->valore), stato, valore);
            AGGIUNGI(riga);
            free(riga);
            free(valore);
            free(stato);
            /* lettori: i nodi che hanno dichiarato questa dipendenza */
            char *lettori = tm_strdup("");
            for (int n = 0; n < motore->rete.quanti_nodi; n++) {
                char **nomi = NULL;
                int quanti_nomi = 0;
                dipendenze_statiche(motore, motore->rete.nodi[n]->dichiarazione, &nomi,
                                    &quanti_nomi);
                for (int k = 0; k < quanti_nomi; k++) {
                    if (strcmp(nomi[k], filo->nome) == 0) {
                        char *nuovo = tm_formatta("%s%s%s", lettori, lettori[0] ? ", " : "",
                                                  motore->rete.nodi[n]->nome);
                        free(lettori);
                        lettori = nuovo;
                    }
                    free(nomi[k]);
                }
                free(nomi);
            }
            if (lettori[0]) {
                char *riga2 = tm_formatta("   → %s", lettori);
                AGGIUNGI(riga2);
                free(riga2);
            }
            free(lettori);
            AGGIUNGI("\n");
        }
        free(ordine);
        AGGIUNGI("\n");
    }
    if (motore->rete.quanti_nodi > 0) {
        int *ordine = tm_alloc(sizeof(int) * (size_t)motore->rete.quanti_nodi);
        for (int i = 0; i < motore->rete.quanti_nodi; i++) ordine[i] = i;
        for (int i = 0; i < motore->rete.quanti_nodi; i++)
            for (int j = i + 1; j < motore->rete.quanti_nodi; j++)
                if (strcmp(motore->rete.nodi[ordine[i]]->nome, motore->rete.nodi[ordine[j]]->nome) >
                    0) {
                    int t = ordine[i];
                    ordine[i] = ordine[j];
                    ordine[j] = t;
                }
        AGGIUNGI("Nodi:\n");
        static const char *nomi_stato[] = {"sporco", "in_corso", "valido", "fallito"};
        for (int i = 0; i < motore->rete.quanti_nodi; i++) {
            NodoRete *nodo = motore->rete.nodi[ordine[i]];
            char **nomi = NULL;
            int quanti_nomi = 0;
            dipendenze_statiche(motore, nodo->dichiarazione, &nomi, &quanti_nomi);
            char *sorgenti = tm_strdup("");
            for (int k = 0; k < quanti_nomi; k++) {
                char *nuovo = tm_formatta("%s%s%s", sorgenti, sorgenti[0] ? ", " : "", nomi[k]);
                free(sorgenti);
                sorgenti = nuovo;
                free(nomi[k]);
            }
            free(nomi);
            char *riga = tm_formatta("  %-24s [%-8s] ← %s\n", nodo->nome,
                                     nomi_stato[nodo->stato],
                                     sorgenti[0] ? sorgenti : "(nessuna)");
            AGGIUNGI(riga);
            free(riga);
            free(sorgenti);
            if (nodo->valore != NULL) {
                char *valore = tm_valore_testo_di(nodo->valore);
                char *riga2 = tm_formatta("  %-24s valore: %s\n", "", valore);
                AGGIUNGI(riga2);
                free(riga2);
                free(valore);
            }
        }
        free(ordine);
        AGGIUNGI("\n");
    }
    char *ciclo = rileva_cicli(motore);
    if (ciclo != NULL) {
        char *riga = tm_formatta("Cicli rilevati:\n  %s\n", ciclo);
        AGGIUNGI(riga);
        free(riga);
        free(ciclo);
    } else {
        AGGIUNGI("Nessun ciclo di dipendenza.\n");
    }
#undef AGGIUNGI
    return buffer;
}

char *tm_motore_riepilogo(Motore *motore) {
    int validi = 0, sporchi = 0, falliti = 0;
    for (int i = 0; i < motore->rete.quanti_nodi; i++) {
        switch (motore->rete.nodi[i]->stato) {
            case STATO_VALIDO: validi++; break;
            case STATO_SPORCO: sporchi++; break;
            case STATO_FALLITO: falliti++; break;
            default: break;
        }
    }
    return tm_formatta(
        "Fili: %d, nodi: %d (validi %d, sporchi %d, falliti %d)\nCalcoli: %lld, cache: %lld "
        "successi, %lld ricalcoli, %lld invalidazioni.",
        motore->rete.quanti_fili, motore->rete.quanti_nodi, validi, sporchi, falliti,
        motore->rete.calcoli, motore->rete.successi_cache, motore->rete.fallimenti_cache,
        motore->rete.invalidazioni);
}

char *tm_motore_riepilogo_compat(Motore *motore) { return tm_motore_riepilogo(motore); }

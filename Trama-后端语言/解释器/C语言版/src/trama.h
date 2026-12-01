/*  Trama — interprete in C.
 *
 *  Implementazione completa e autonoma del linguaggio Trama (specifica 0.1.0):
 *  lessico, sintassi, AST, semantica dei tipi, motore a rete di tessitura con cache
 *  incrementale, motivi, azioni, strutture, gestione degli errori, libreria standard e
 *  console interattiva. Nessun file host, nessuno script di supporto: solo C99 e libc.
 *
 *  Questo file dichiara i tipi condivisi da tutti i moduli dell'interprete.
 */
#ifndef TRAMA_H
#define TRAMA_H

#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* ============================================================ versione */
#define TRAMA_VERSIONE "0.1.0"
#define TRAMA_NOME "Trama"
#define TRAMA_MOTTO "Intrecciare idee, costruire programmi."

/* ============================================================ utilità */
void *tm_alloc(size_t dimensione);
void *tm_realloc(void *p, size_t dimensione);
char *tm_strdup(const char *testo);
char *tm_strndup(const char *testo, size_t lunghezza);
char *tm_formatta(const char *formato, ...);
size_t tm_utf8_lunghezza(const char *testo);
char *tm_utf8_carattere(const char *testo, size_t indice, size_t *ottetti);
int tm_utf8_code_point(const char *testo, size_t *consumati);
void tm_utf8_aggiungi(char **buffer, size_t *lunghezza, size_t *capacita, uint32_t codice);
int tm_utf8_valido(const char *testo);
int tm_percorso_e_cartella(const char *percorso);
char *tm_testo_maiuscolo(const char *testo);
char *tm_testo_minuscolo(const char *testo);
char *tm_testo_titolo(const char *testo);
void tm_pulisci_terminale(void);
int tm_e_terminale(void);
int tm_stdin_interattivo(void);
char *tm_lingua_console(void);
void tm_interruzione_imposta(void);
void tm_interruzione_azzera(void);
int tm_interruzione_attiva(void);

/* ============================================================ diagnostica */
typedef struct {
    int riga;
    int colonna;
    const char *file;
} Posizione;

typedef struct {
    char codice[8];       /* «TR-0403» */
    char *messaggio;
    char *suggerimento;
    char *riga_sorgente;
    Posizione posizione;
    int ha_posizione;
} Errore;

/* Guardia di salto usata dagli strati che devono intercettare gli errori Trama. */
typedef struct TmGuardia {
    jmp_buf salto;
    struct TmGuardia *precedente;
} TmGuardia;

void tm_errore_init(void);
void tm_errore_rilascia(void);
void tm_errore_lancia(const char *codice, Posizione posizione, const char *suggerimento,
                      const char *formato, ...);
void tm_errore_lancia_senza_posizione(const char *codice, const char *formato, ...);
int tm_errore_attivo(void);
Errore *tm_errore_corrente(void);
void tm_errore_azzera(void);
char *tm_errore_formatta(void);
void tm_errore_copia(Errore *destinazione);
void tm_errore_ripristina(Errore *origine);
void tm_errore_imposta_riga(const char *riga);
void tm_errore_senza_riga(void);
void tm_errore_sopprimi_riga(int attivo);
void tm_errore_imposta_sorgente(const char *sorgente);
TmGuardia *tm_guardia_corrente(void);
void tm_guardia_entra(TmGuardia *guardia);
void tm_guardia_esci(TmGuardia *guardia);
void tm_errore_rilancia(void);

/* ============================================================ token */
typedef enum {
    TK_FINE_FILE = 0,
    TK_FINE_RIGA,
    TK_INDENTAZIONE,
    TK_DEDENTAZIONE,
    TK_IDENTIFICATORE,
    TK_PAROLA,
    TK_INTERO,
    TK_DECIMALE,
    TK_REALE,
    TK_TESTO,
    TK_OPERATORE
} GenereToken;

typedef struct {
    int interpolazione;   /* 0 = pezzo letterale, 1 = espressione */
    char *testo;          /* pezzo letterale */
    struct Token *token;  /* espressione interpolata */
    int quanti_token;
    Posizione posizione;
} PezzoTesto;

typedef struct Token {
    GenereToken genere;
    char *valore;          /* testo del token (identificatore, parola, operatore, numeri) */
    char *testo;           /* rappresentazione per le diagnosi */
    Posizione posizione;
    int livello;
    PezzoTesto *pezzi;     /* solo per TK_TESTO */
    int quanti_pezzi;
} Token;

typedef struct {
    Token *token;
    int quanti;
    int indice;
    const char *sorgente;
    const char *nome_file;
    char **righe;
    int quante_righe;
} FlussoToken;

Token *tm_lessico(const char *sorgente, const char *nome_file, int *quanti);
void tm_token_rilascia(Token *token, int quanti);
int tm_e_parola_riservata(const char *nome);
int tm_e_tipo_conosciuto(const char *nome);

/* ============================================================ AST */
typedef enum {
    /* espressioni */
    N_INTERO, N_DECIMALE, N_REALE, N_TESTO, N_LOGICO, N_NULLO,
    N_RIFERIMENTO, N_BINARIA, N_UNARIA, N_LISTA, N_TUPLA, N_INSIEME, N_MAPPA,
    N_VOCE_MAPPA, N_ACCESSO, N_INDICE, N_CHIAMATA, N_ARGOMENTO,
    N_CONDIZIONALE, N_RAMO_CONDIZIONALE, N_SCELTA, N_RAMO_SCELTA,
    N_COLLEZIONE, N_INTERVALLO, N_TRASFORMAZIONE, N_ESEGUI_ESPRESSIONE,
    N_BLOCCO_VALORI,
    /* dichiarazioni e istruzioni */
    N_DICHIARAZIONE_FILO, N_DICHIARAZIONE_NODO, N_DICHIARAZIONE_MOTIVO,
    N_DICHIARAZIONE_STRUTTURA, N_DICHIARAZIONE_TELA, N_DICHIARAZIONE_RISORSA,
    N_DICHIARAZIONE_SERVIZIO, N_DICHIARAZIONE_CONTRATTO,
    N_PARAMETRO, N_CAMPO_STRUTTURA, N_TIPO_NOME,
    N_MOSTRA, N_AGGIORNA, N_APPLICA, N_LEGAME, N_ESEGUI, N_SE, N_RAMO_SE,
    N_SCEGLI, N_RAMO_SCEGLI, N_PER_OGNI, N_RIPETI, N_MENTRE, N_PROVA,
    N_LANCIA, N_ATTENDI, N_SOSPENDI, N_FERMA, N_CONTINUA, N_RESTITUISCI,
    N_USA_RISORSA, N_CHIUDI_RISORSA, N_ESPRESSIONE_ISTRUZIONE,
    N_IMPORTAZIONE, N_ESPORTAZIONE, N_PERCORSO, N_RICEVI, N_RISPOSTI, N_BLOCCO
} TipoNodo;

typedef struct NodoAST NodoAST;
typedef struct Valore Valore;
typedef struct Motore Motore;

typedef struct {
    char *nome;
    NodoAST *tipo;
    NodoAST *predefinito;
    Posizione posizione;
} Parametro;

struct NodoAST {
    TipoNodo genere;
    Posizione posizione;
    /* testo: identificatore, operatore, testo letterale semplice, etichetta, tipo */
    char *testo;
    /* letterali numerici e logici */
    long long intero;
    double reale;
    int logico;
    int inclusivo;
    /* figli generici (elementi di collezione, corpo di un blocco, rami, argomenti) */
    NodoAST **figli;
    int quanti_figli;
    int capacita_figli;
    /* nomi paralleli ai figli (argomenti denominati, membri importati, ecc.) */
    char **nomi;
    int quanti_nomi;
    int capacita_nomi;
    /* riferimenti tipizzati */
    NodoAST *sinistra;
    NodoAST *destra;
    NodoAST *operando;
    NodoAST *corpo;
    NodoAST *altrimenti;
    NodoAST *tipo;
    NodoAST *valore;
    NodoAST *espressione;
    NodoAST *bersaglio;
    NodoAST *condizione;
    NodoAST *iterabile;
    NodoAST *chiave;
    NodoAST *indice;
    NodoAST *funzione;
    NodoAST *oggetto;
    Parametro *parametri;
    int quanti_parametri;
    char **valori_multipli;      /* nomi dei casi di una scelta, membri importati */
    int quanti_valori_multipli;
    int fisso;
    int facoltativo;
    int è_azione;
    int numero;
    int tutto_esportato;
    char *alias;
    int *interi;                 /* elenco di numeri (codici di errore, porte) */
    int quanti_interi;
};

typedef struct {
    NodoAST **dichiarazioni;
    int quanti_dichiarazioni;
    NodoAST **istruzioni;
    int quanti_istruzioni;
    NodoAST **tele;
    int quante_tele;
    const char *sorgente;
    const char *nome_file;
    char **righe;
    int quante_righe;
} Programma;

NodoAST *tm_nodo_nuovo(TipoNodo tipo, Posizione posizione);
void tm_nodo_aggiungi(NodoAST *nodo, NodoAST *figlio);
void tm_nodo_aggiungi_nome(NodoAST *nodo, char *nome);
void tm_nodo_rilascia(NodoAST *nodo);
Programma *tm_analizza(const char *sorgente, const char *nome_file);
void tm_programma_rilascia(Programma *programma);
NodoAST *tm_espressione_da_testo(const char *testo, const char *nome_file);
const char *tm_tipo_nome(const NodoAST *nodo);

/* ============================================================ valori */
typedef enum {
    V_NULLO = 0,
    V_INTERO,
    V_DECIMALE,
    V_REALE,
    V_TESTO,
    V_LOGICO,
    V_LISTA,
    V_TUPLA,
    V_INSIEME,
    V_MAPPA,
    V_INTERVALLO,
    V_STRUTTURA,
    V_ESITO,
    V_ERRORE,
    V_FUNZIONE,
    V_MOTIVO,
    V_RISORSA,
    V_RIFERIMENTO_FILO,
    V_RIFERIMENTO_NODO,
    V_COSTRUTTORE,
    V_MODULO,
    V_BINARIO,
    V_DATA,
    V_ISTANTE,
    V_DURATA
} TipoValore;

typedef struct {
    Valore *chiave;
    Valore *valore;
} VoceMappa;

struct Valore {
    TipoValore tipo;
    int riferimenti;
    /* numeri */
    long long intero;
    double reale;
    char *decimale;        /* rappresentazione decimale esatta, normalizzata */
    /* testi e binari */
    char *testo;
    unsigned char *dati;
    size_t lunghezza_dati;
    /* logico */
    int logico;
    /* collezioni */
    Valore **elementi;
    int quanti_elementi;
    int stabilita_elementi;
    VoceMappa *voci;
    int quante_voci;
    int stabilita_voci;
    /* intervallo */
    long long inizio, fine, passo;
    /* struttura, esito, errore */
    char *nome;
    Valore *valore_interno;
    char *messaggio;
    char *codice;
    /* funzioni e oggetti eseguibili */
    Valore *(*nativa)(Motore *motore, Valore **posizionali, int quanti_posizionali,
                      char **nomi, Valore **nominati, int quanti_nominati, Posizione posizione);
    int ha_effetti;
    void *dati_esterni;
};

Valore *tm_valore_nuovo(TipoValore tipo);
Valore *tm_valore_nullo(void);
Valore *tm_valore_intero(long long valore);
Valore *tm_valore_reale(double valore);
Valore *tm_valore_decimale_da_testo(const char *testo);
Valore *tm_valore_decimale_da_double(double valore);
Valore *tm_valore_testo(const char *testo);
Valore *tm_valore_testo_copia(const char *testo, size_t lunghezza);
Valore *tm_valore_logico(int valore);
Valore *tm_valore_lista(void);
Valore *tm_valore_tupla(void);
Valore *tm_valore_insieme(void);
Valore *tm_valore_mappa(void);
Valore *tm_valore_struttura(const char *nome);
Valore *tm_valore_intervalo(long long inizio, long long fine, long long passo);
Valore *tm_valore_errore(const char *messaggio, const char *codice);
Valore *tm_valore_trattieni(Valore *valore);
void tm_valore_rilascia(Valore *valore);
Valore *tm_valore_copia(Valore *valore);
char *tm_valore_testo_di(Valore *valore);
int tm_valore_uguale(Valore *a, Valore *b);
int tm_valore_confronta(Valore *a, Valore *b);
int tm_valore_verita(Valore *valore, Posizione posizione);
const char *tm_valore_tipo_nome(Valore *valore);
long long tm_valore_a_intero(Valore *valore, Posizione posizione);
double tm_valore_a_reale(Valore *valore, Posizione posizione);
void tm_valore_aggiungi_elemento(Valore *collezione, Valore *elemento);
void tm_valore_aggiungi_voce(Valore *mappa, Valore *chiave, Valore *valore);
Valore *tm_mappa_cerca(Valore *mappa, Valore *chiave);

/* ============================================================ decimali esatti */
char *tm_decimale_somma(const char *a, const char *b);
char *tm_decimale_sottrai(const char *a, const char *b);
char *tm_decimale_moltiplica(const char *a, const char *b);
char *tm_decimale_dividi(const char *a, const char *b);
char *tm_decimale_resto(const char *a, const char *b);
char *tm_decimale_potenza(const char *a, long long esponente);
int tm_decimale_confronta(const char *a, const char *b);
int tm_decimale_confronta_quadrato(const char *base, const char *target);
char *tm_decimale_quadrato_esatto(const char *base);
char *tm_decimale_precisione(const char *testo, int cifre);
char *tm_decimale_medio(const char *a, const char *b);
char *tm_decimale_radice(const char *testo, int cifre);
char *tm_decimale_quantizza(const char *a, int cifre);
int tm_decimale_e_zero(const char *a);
char *tm_decimale_tronca(const char *a);
double tm_decimale_a_reale(const char *a);
char *tm_decimale_da_reale(double valore);
char *tm_decimale_normalizza_testo(const char *testo);

/* ============================================================ motore */
typedef enum { STATO_SPORCO, STATO_IN_CORSO, STATO_VALIDO, STATO_FALLITO } StatoNodo;

struct Ambito {
    char *nome;
    struct Legame *legami;
    struct Ambito *padre;
};
typedef struct Ambito Ambito;


typedef struct {
    char *nome;
    Valore *valore;
    long long versione;
    char *tipo_annotato;
    int fisso;
    Posizione posizione;
} Filo;

typedef struct NodoRete {
    char *nome;
    NodoAST *dichiarazione;
    Ambito *ambito;
    Posizione posizione;
    StatoNodo stato;
    Valore *valore;
    Errore errore;
    int ha_errore;
    long long generazione;
    /* dipendenze osservate: nomi e versioni */
    char **dipendenze;
    long long *versioni;
    int quante_dipendenze;
    int stabilita_dipendenze;
    int esecuzioni;
    double tempo_totale;
} NodoRete;

typedef struct Legame {
    char *nome;
    Valore *valore;
    int è_filo;
    char *nome_filo;
    int è_nodo;
    char *nome_nodo;
    int fisso;
    struct Legame *successivo;
} Legame;

typedef struct {
    char *nome;
    NodoAST *dichiarazione;
} Motivo;

typedef struct {
    char *nome;
    NodoAST *dichiarazione;
} StrutturaDefinita;

typedef struct {
    char *nome;
    Valore *valore;
} CostanteModulo;

typedef struct {
    char *nome;
    Valore **funzioni;
    int quante_funzioni;
    char **nomi_funzioni;
    CostanteModulo *costanti;
    int quante_costanti;
} BibliotecaC;

typedef struct {
    int porta;
    char *indirizzo;
    void *grembo;
} ServizioAvviato;

typedef struct {
    /* rete */
    Filo **fili;
    int quanti_fili;
    int stabilita_fili;
    NodoRete **nodi;
    int quanti_nodi;
    int stabilita_nodi;
    /* indice delle dipendenze: per ogni filo/nodo, i nodi che lo leggono */
    char **sorgenti;
    int quante_sorgenti;
    int stabilita_sorgenti;
    char ***lettori;
    int **lettori_quanti;
    long long generazione;
    long long calcoli;
    long long successi_cache;
    long long fallimenti_cache;
    long long invalidazioni;
} Rete;

struct Motore {
    Programma *programma;
    Rete rete;
    Ambito *ambito;
    Ambito *ambito_radice;
    Motivo **motivi;
    int quanti_motivi;
    int stabilita_motivi;
    StrutturaDefinita **strutture;
    int quante_strutture;
    int stabilita_strutture;
    BibliotecaC **biblioteche;
    int quante_biblioteche;
    int stabilita_biblioteche;
    char **moduli_importati;
    int quanti_moduli_importati;
    FILE *uscita;
    char **righe_uscita;
    int quante_righe_uscita;
    int silenzioso;
    int contesto_procedurale;
    int profondita_chiamate;
    int profondita_effetti;
    char **in_esecuzione;
    int quanti_in_esecuzione;
    int stabilita_in_esecuzione;
    /* pile delle letture: una per ogni nodo attivo */
    char ***letture_nomi;
    long long **letture_versioni;
    int *letture_quante;
    int *letture_stabilita;
    int letture_aperte;
    int stabilita_letture;
    char *cartella_lavoro;
    char **argomenti;
    int quanti_argomenti;
    int interattivo;
    char *ultima_riga;
    Valore *richiesta_corrente;
    Valore *risposta_corrente;
    /* contatori per «esegui … una volta» */
    char **chiavi_idempotenza;
    Valore **risultati_idempotenza;
    int quante_idempotenze;
    int stabilita_idempotenze;
    char *chiave_esecuzione;
    NodoRete *nodi_locali[256];
    int nodi_locali_quanti;
};

Motore *tm_motore_nuovo(Programma *programma);
void tm_motore_rilascia(Motore *motore);
void tm_motore_imposta_argomenti(Motore *motore, int quanti, char **argomenti);
void tm_console_carica_file(Motore **motore, const char *percorso);
Valore *tm_motore_esegui(Motore *motore);
Valore *tm_motore_valuta_nodo(Motore *motore, const char *nome, Posizione posizione);
void tm_motore_scrivi(Motore *motore, const char *testo);
Valore *tm_motore_valuta(Motore *motore, NodoAST *nodo);
Valore *tm_motore_esegui_istruzione(Motore *motore, NodoAST *istruzione);
Valore *tm_motore_esegui_blocco(Motore *motore, NodoAST **istruzioni, int quante, int nuovo_ambito);
void tm_motore_registra_programma(Motore *motore, Programma *programma);
char *tm_motore_stato_rete(Motore *motore);
char *tm_motore_riepilogo(Motore *motore);
int tm_motore_avvia_servizio(Motore *motore, int apri_browser);
int tm_registra_biblioteche(Motore *motore);
void tm_registra_preludio(Motore *motore);
Valore *tm_motore_chiama(Motore *motore, NodoAST *funzione, Valore **posizionali,
                         int quanti_posizionali, char **nomi, Valore **nominati,
                         int quanti_nominati, Posizione posizione);
Valore *tm_motore_applica_motivo(Motore *motore, const char *nome, Valore **posizionali,
                                 int quanti_posizionali, char **nomi, Valore **nominati,
                                 int quanti_nominati, Posizione posizione);
Valore *tm_motore_accedi_campo(Motore *motore, Valore *oggetto, const char *nome, Posizione posizione);
Valore *tm_motore_accedi_indice(Motore *motore, Valore *oggetto, Valore *indice, Posizione posizione);
void tm_motore_aggiorna_filo(Motore *motore, const char *nome, Valore *valore, Posizione posizione);
Valore *tm_motore_itera(Motore *motore, Valore *valore, Posizione posizione, int *quanti);

/* ============================================================ libreria */
Valore *tm_funzione(TipoValore tipo, const char *nome,
                    Valore *(*nativa)(Motore *, Valore **, int, char **, Valore **, int, Posizione));
void tm_modulo_aggiungi(Motore *motore, const char *nome);
Valore *tm_libreria_cerca(Motore *motore, const char *modulo, const char *membro);
int tm_libreria_membri(Motore *motore, const char *modulo, Valore ***funzioni, char ***nomi,
                       int *quanti);
char *tm_libreria_cerca_testo(const char *cercato);
int tm_libreria_esiste(const char *nome);
Valore *tm_preludio_cerca(Motore *motore, const char *nome);
void tm_preludio_registra(Motore *motore);

Valore *tm_motore_chiama_metodo(Motore *motore, Valore *oggetto, const char *nome,
                                Valore **posizionali, int quanti_posizionali, Valore **nominati,
                                int quanti_nominati, Posizione posizione);

/* ============================================================ console */
int tm_console_avvia(Motore *motore, int carica_esempi);
int tm_main(int argc, char **argv);

#endif /* TRAMA_H */

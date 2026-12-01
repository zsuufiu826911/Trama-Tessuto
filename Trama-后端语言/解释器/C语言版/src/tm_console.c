/*  Trama — console interattiva.

    Legge righe dal terminale, le esegue nello stesso motore (stessi fili, stessi nodi, stessa
    cache) e mostra i risultati. La console funziona anche come programma principale quando
    l'eseguibile viene aperto con un doppio clic: in quel caso mostra il messaggio di benvenuto
    e attende i comandi.

    Comandi della console (tutti in italiano):

        :aiuto, :fili, :nodi, :rete, :cache, :dipendenze <nodo>, :valuta <espressione>,
        :apri <file>, :esegui <file>, :pulisci, :esci
*/
#include "trama.h"

#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

#define MAX_RIGHE_STORICO 200

/*: Interruzione richiesta con Ctrl-C. L'handler registra la richiesta nel motore; la
    lettura interrotta torna al ciclo, che stampa l'avviso e ripropone il prompt. */
static int riga_interrotta = 0;

static void su_interruzione(int segnale) {
    (void)segnale;
    tm_interruzione_imposta();
}

static void installa_interruzione(void) {
    struct sigaction azione;
    memset(&azione, 0, sizeof(azione));
    azione.sa_handler = su_interruzione;
    sigemptyset(&azione.sa_mask);
    azione.sa_flags = 0; /* niente SA_RESTART: fgets deve tornare con EINTR */
    sigaction(SIGINT, &azione, NULL);
}

typedef struct {
    char *righe[MAX_RIGHE_STORICO];
    int quante;
    int posizione;
} Storico;

static Storico storico;

static void storico_aggiungi(const char *riga) {
    if (riga[0] == '\0') return;
    if (storico.quante > 0 && strcmp(storico.righe[storico.quante - 1], riga) == 0) return;
    if (storico.quante == MAX_RIGHE_STORICO) {
        free(storico.righe[0]);
        for (int i = 1; i < MAX_RIGHE_STORICO; i++) storico.righe[i - 1] = storico.righe[i];
        storico.quante--;
    }
    storico.righe[storico.quante++] = tm_strdup(riga);
}

static void benvenuto(void) {
    printf("\n  %s %s\n", TRAMA_NOME, TRAMA_VERSIONE);
    printf("  %s\n\n", TRAMA_MOTTO);
    printf("  Interpretazione di programmi .trama, in C, senza dipendenze esterne.\n\n");
    printf("  Come usare la console:\n");
    printf("    • scrivere un’istruzione Trama e premere Invio;\n");
    printf("    • per un blocco su più righe, terminare con una riga vuota;\n");
    printf("    • «Ctrl-C» interrompe la riga o il calcolo in corso;\n");
    printf("    • «:aiuto» elenca i comandi, «:esci» termina.\n\n");
    printf("  Esempi:\n");
    printf("    filo prezzo : 19,95\n");
    printf("    filo quantità : 3\n");
    printf("    nodo totale\n");
    printf("        intreccia prezzo × quantità\n");
    printf("    \n");
    printf("    mostra «Totale: » · totale\n\n");
    printf("  I programmi completi si eseguono con:  trama esegui file.trama\n\n");
}

static void mostra_aiuto(void) {
    printf("\nComandi della console:\n");
    printf("  :aiuto                 mostra questo elenco\n");
    printf("  :fili                  elenca i fili con valore e versione\n");
    printf("  :nodi                  elenca i nodi con stato e cache\n");
    printf("  :rete                  mostra il grafo delle dipendenze\n");
    printf("  :cache                 mostra le statistiche della cache\n");
    printf("  :dipendenze <nodo>     mostra le dipendenze osservate di un nodo\n");
    printf("  :valuta <espressione>  valuta un’espressione e ne mostra il valore\n");
    printf("  :apri <file>           carica ed esegue un file .trama\n");
    printf("  :pulisci               azzera la tela corrente\n");
    printf("  :esci                  termina la console (anche Ctrl-D)\n");
    printf("  Ctrl-C                 interrompe la riga o il calcolo in corso\n\n");
}

static void mostra_fili(Motore *motore) {
    if (motore->rete.quanti_fili == 0) {
        printf("  Nessun filo dichiarato.\n\n");
        return;
    }
    printf("\n");
    for (int i = 0; i < motore->rete.quanti_fili; i++) {
        Filo *filo = motore->rete.fili[i];
        char *valore = tm_valore_testo_di(filo->valore);
        printf("  %-20s %-12s v%-6lld %s%s\n", filo->nome,
               filo->tipo_annotato ? filo->tipo_annotato : tm_valore_tipo_nome(filo->valore),
               filo->versione, valore, filo->fisso ? "  fisso" : "");
        free(valore);
    }
    printf("\n");
}

static void mostra_nodi(Motore *motore) {
    if (motore->rete.quanti_nodi == 0) {
        printf("  Nessun nodo dichiarato.\n\n");
        return;
    }
    static const char *stati[] = {"sporco", "in_corso", "valido", "fallito"};
    printf("\n");
    for (int i = 0; i < motore->rete.quanti_nodi; i++) {
        NodoRete *nodo = motore->rete.nodi[i];
        char *valore = nodo->valore ? tm_valore_testo_di(nodo->valore) : tm_strdup("—");
        printf("  %-20s %-10s esecuzioni %-4d valore %s\n", nodo->nome, stati[nodo->stato],
               nodo->esecuzioni, valore);
        free(valore);
    }
    printf("\n");
}

static void mostra_dipendenze(Motore *motore, const char *nome) {
    NodoRete *nodo = NULL;
    for (int i = 0; i < motore->rete.quanti_nodi; i++)
        if (strcmp(motore->rete.nodi[i]->nome, nome) == 0) nodo = motore->rete.nodi[i];
    if (nodo == NULL) {
        printf("  Il nodo «%s» non esiste.\n\n", nome);
        return;
    }
    static const char *stati[] = {"sporco", "in_corso", "valido", "fallito"};
    printf("\n  Nodo %s: stato %s, esecuzioni %d\n", nodo->nome, stati[nodo->stato],
           nodo->esecuzioni);
    printf("  Dipendenze osservate:\n");
    for (int i = 0; i < nodo->quante_dipendenze; i++)
        printf("    %s (versione %lld)\n", nodo->dipendenze[i], nodo->versioni[i]);
    printf("\n");
}

static int e_continuazione(const char *riga) {
    size_t n = strlen(riga);
    if (n == 0) return 0;
    /* righe che aprono un blocco o un’espressione incompleta */
    if (riga[n - 1] == ':' || riga[n - 1] == '(' || riga[n - 1] == '[' || riga[n - 1] == '{' ||
        riga[n - 1] == '+' || riga[n - 1] == '-' || riga[n - 1] == '*' || riga[n - 1] == '/' ||
        (unsigned char)riga[n - 1] >= 0xC0)
        return 1;
    static const char *inizi[] = {"nodo ",   "motivo ", "azione ", "struttura ", "tela ",
                                  "servizio ", "prova",  "se ",     "mentre ",    "ripeti ",
                                  "per ogni ", "scegli ", "applica ", "ogni ",     "intreccia",
                                  "altrimenti", "finalmente"};
    for (size_t i = 0; i < sizeof(inizi) / sizeof(inizi[0]); i++) {
        size_t l = strlen(inizi[i]);
        if (strncmp(riga, inizi[i], l) == 0) return 1;
    }
    static const char *finali[] = {"nodo", "motivo", "azione", "struttura", "servizio", "prova",
                                   "intreccia", "finalmente", "altrimenti"};
    const char *ultimo = riga;
    for (const char *p = riga; *p; p++)
        if (*p == ' ' || *p == '\t') ultimo = p + 1;
    for (size_t i = 0; i < sizeof(finali) / sizeof(finali[0]); i++)
        if (strcmp(ultimo, finali[i]) == 0) return 1;
    return 0;
}

static int esegui_sorgente(Motore **motore, const char *sorgente, const char *nome, int mostra_errore) {
    Programma *programma = tm_analizza(sorgente, nome);
    if (programma == NULL || tm_errore_attivo()) {
        if (mostra_errore) {
            char *testo = tm_errore_formatta();
            printf("\n%s\n", testo);
            free(testo);
            tm_errore_azzera();
        }
        return 1;
    }
    (*motore)->programma = programma;
    (*motore)->uscita = stdout;
    TmGuardia guardia;
    tm_guardia_entra(&guardia);
    if (setjmp(guardia.salto)) {
        tm_guardia_esci(&guardia);
        if (tm_interruzione_attiva()) {
            tm_interruzione_azzera();
            tm_errore_azzera();
            if (mostra_errore)
                printf("\nInterrotto. La sessione continua; «:esci» per terminare.\n\n");
            /* il programma non si libera: i nodi registrati possono riferirsi al suo albero */
            return 1;
        }
        if (mostra_errore && tm_errore_attivo()) {
            char *testo = tm_errore_formatta();
            printf("\n%s\n", testo);
            free(testo);
        }
        tm_errore_azzera();
        tm_programma_rilascia(programma);
        return 1;
    }
    /* registra le dichiarazioni e poi esegue le istruzioni di primo livello */
    tm_motore_registra_programma(*motore, programma);
    for (int i = 0; i < programma->quanti_istruzioni; i++) {
        tm_motore_esegui_istruzione(*motore, programma->istruzioni[i]);
        if (tm_errore_attivo()) break;
    }
    tm_guardia_esci(&guardia);
    if (tm_interruzione_attiva()) {
        tm_interruzione_azzera();
        if (mostra_errore)
            printf("\nInterrotto. La sessione continua; «:esci» per terminare.\n\n");
        return 1;
    }
    if (tm_errore_attivo()) {
        if (mostra_errore) {
            char *testo = tm_errore_formatta();
            printf("\n%s\n", testo);
            free(testo);
        }
        tm_errore_azzera();
    }
    return 0;
}

static char *leggi_riga(const char *prompt) {
    static char buffer[8192];
    for (;;) {
        printf("%s", prompt);
        fflush(stdout);
        if (tm_interruzione_attiva()) {
            tm_interruzione_azzera();
            riga_interrotta = 1;
            buffer[0] = '\0';
            printf("\n");
            return buffer;
        }
        errno = 0;
        if (fgets(buffer, sizeof(buffer), stdin) != NULL) {
            size_t n = strlen(buffer);
            while (n > 0 && (buffer[n - 1] == '\n' || buffer[n - 1] == '\r')) buffer[--n] = '\0';
            return buffer;
        }
        if (tm_interruzione_attiva() && !feof(stdin)) {
            tm_interruzione_azzera();
            clearerr(stdin);
            riga_interrotta = 1;
            buffer[0] = '\0';
            printf("\n");
            return buffer;
        }
        return NULL;
    }
}

static void carica_file(Motore **motore, const char *percorso) {
    if (tm_percorso_e_cartella(percorso)) {
        printf("  Il percorso «%s» è una cartella, non un file.\n\n", percorso);
        return;
    }
    FILE *file = fopen(percorso, "rb");
    if (file == NULL) {
        if (tm_percorso_e_cartella(percorso))
            printf("  Il percorso «%s» è una cartella, non un file.\n\n", percorso);
        else
            printf("  Il file «%s» non esiste.\n\n", percorso);
        return;
    }
    fseek(file, 0, SEEK_END);
    long dimensione = ftell(file);
    fseek(file, 0, SEEK_SET);
    char *sorgente = tm_alloc((size_t)(dimensione > 0 ? dimensione : 0) + 1);
    size_t letti = fread(sorgente, 1, (size_t)(dimensione > 0 ? dimensione : 0), file);
    sorgente[letti] = '\0';
    fclose(file);
    esegui_sorgente(motore, sorgente, percorso, 1);
    free(sorgente);
    printf("\n");
}

/*: Esegue un comando «:…». Restituisce 1 se la console deve terminare. */
static int esegui_comando(Motore **motore, const char *riga) {
    char *comando = tm_strdup(riga);
    char *argomento = strchr(comando, ' ');
    if (argomento) {
        *argomento = '\0';
        argomento++;
        while (*argomento == ' ') argomento++;
    }
    int esci = 0;
    if (strcmp(comando, ":esci") == 0 || strcmp(comando, ":q") == 0 ||
        strcmp(comando, ":quit") == 0) {
        esci = 1;
    } else if (strcmp(comando, ":aiuto") == 0 || strcmp(comando, ":h") == 0 ||
               strcmp(comando, ":help") == 0) {
        mostra_aiuto();
    } else if (strcmp(comando, ":fili") == 0) {
        mostra_fili(*motore);
    } else if (strcmp(comando, ":nodi") == 0) {
        mostra_nodi(*motore);
    } else if (strcmp(comando, ":rete") == 0) {
        char *testo = tm_motore_stato_rete(*motore);
        printf("\n%s\n", testo);
        free(testo);
    } else if (strcmp(comando, ":cache") == 0) {
        char *testo = tm_motore_riepilogo(*motore);
        printf("\n%s\n\n", testo);
        free(testo);
    } else if (strcmp(comando, ":dipendenze") == 0) {
        if (argomento == NULL || argomento[0] == '\0')
            printf("  Uso: :dipendenze <nodo>\n\n");
        else
            mostra_dipendenze(*motore, argomento);
    } else if (strcmp(comando, ":apri") == 0 || strcmp(comando, ":esegui") == 0) {
        if (argomento == NULL || argomento[0] == '\0')
            printf("  Uso: :apri <file.trama>\n\n");
        else
            carica_file(motore, argomento);
    } else if (strcmp(comando, ":valuta") == 0) {
        if (argomento == NULL || argomento[0] == '\0') {
            printf("  Uso: :valuta <espressione>\n\n");
        } else {
            NodoAST *espressione = tm_espressione_da_testo(argomento, "<console>");
            if (espressione != NULL) {
                TmGuardia guardia;
                tm_guardia_entra(&guardia);
                if (setjmp(guardia.salto) == 0) {
                    Valore *valore = tm_motore_valuta(*motore, espressione);
                    char *testo = tm_valore_testo_di(valore);
                    printf("  %s\n\n", testo);
                    free(testo);
                    tm_guardia_esci(&guardia);
                } else {
                    tm_guardia_esci(&guardia);
                    char *testo = tm_errore_formatta();
                    printf("\n%s\n", testo);
                    free(testo);
                    tm_errore_azzera();
                }
                tm_nodo_rilascia(espressione);
            }
        }
    } else if (strcmp(comando, ":pulisci") == 0) {
        tm_motore_rilascia(*motore);
        *motore = tm_motore_nuovo(NULL);
        (*motore)->uscita = stdout;
        printf("  Tela azzerata.\n\n");
    } else {
        printf("  Comando «%s» non riconosciuto. Scrivere «:aiuto» per l’elenco.\n\n", comando);
    }
    free(comando);
    return esci;
}

/*: Esegue un blocco di sorgente accumulato dalla console. */
static void esegui_blocco(Motore **motore, const char *blocco) {
    if (blocco[0] == '\0') return;
    storico_aggiungi(blocco);
    char *sorgente = tm_formatta("%s\n", blocco);
    esegui_sorgente(motore, sorgente, "<console>", 1);
    free(sorgente);
}

int tm_console_avvia(Motore *motore, int carica_esempi) {
    (void)carica_esempi;
    tm_errore_init();
    benvenuto();
    int interattivo = tm_stdin_interattivo();
    if (interattivo) installa_interruzione();
    char *accumulo = NULL;
    while (1) {
        char *riga = leggi_riga(interattivo ? (accumulo ? "... " : ">>> ") : "");
        if (riga_interrotta) {
            riga_interrotta = 0;
            free(accumulo);
            accumulo = NULL;
            printf("Interrotto. La sessione continua; «:esci» per terminare.\n\n");
            continue;
        }
        if (riga == NULL) {
            if (interattivo) printf("\n");
            break;
        }
        if (accumulo != NULL) {
            if (riga[0] == '\0') {
                esegui_blocco(&motore, accumulo);
                free(accumulo);
                accumulo = NULL;
                continue;
            }
            if (riga[0] == ':') {
                /* un comando chiude sempre il blocco in sospeso */
                esegui_blocco(&motore, accumulo);
                free(accumulo);
                accumulo = NULL;
                if (esegui_comando(&motore, riga)) break;
                continue;
            }
            char *nuovo = tm_formatta("%s\n%s", accumulo, riga);
            free(accumulo);
            accumulo = nuovo;
            /* se il blocco è già sintatticamente completo, si esegue subito */
            {
                int quanti_token = 0;
                Token *token = tm_lessico(accumulo, "<console>", &quanti_token);
                int completo = 1;
                for (int i = 0; i < quanti_token; i++)
                    if (token[i].genere == TK_INDENTAZIONE) completo = 0;
                tm_token_rilascia(token, quanti_token);
                if (completo) {
                    esegui_blocco(&motore, accumulo);
                    free(accumulo);
                    accumulo = NULL;
                }
            }
            continue;
        }
        if (riga[0] == '\0') continue;
        if (riga[0] == ':') {
            if (esegui_comando(&motore, riga)) break;
            continue;
        }
        if (e_continuazione(riga)) {
            accumulo = tm_strdup(riga);
            continue;
        }
        esegui_blocco(&motore, riga);
    }
    if (accumulo != NULL) {
        esegui_blocco(&motore, accumulo);
        free(accumulo);
    }
    return 0;
}

/*: Carica ed esegue un file nella console, come il comando «:apri» del riferimento.
    È usata da «trama console file.trama»: il file prepara lo stato prima del prompt. */
void tm_console_carica_file(Motore **motore, const char *percorso) {
    carica_file(motore, percorso);
}

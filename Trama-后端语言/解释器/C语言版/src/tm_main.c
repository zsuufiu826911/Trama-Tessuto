/*  Trama — interfaccia a riga di comando (in italiano).

    L'eseguibile è autonomo: contiene il lessico, il parser, il motore e la libreria standard.
    Senza argomenti avvia la console interattiva, così un doppio clic sul programma apre una
    finestra di terminale utilizzabile.

        trama esegui programma.trama
        trama verifica programma.trama
        trama analizza programma.trama
        trama rete programma.trama
        trama console [programma.trama]
        trama biblioteche
        trama cerca nome
        trama versione
        trama aiuto
*/
#include "trama.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef _WIN32
#include <direct.h>
#define cartella_corrente _getcwd
#else
#include <unistd.h>
#define cartella_corrente getcwd
#endif

static const char *AIUTO =    "Trama " TRAMA_VERSIONE " — " TRAMA_MOTTO "\n"
    "\n"
    "Uso: trama <comando> [file] [opzioni]\n"
    "\n"
    "Comandi:\n"
    "  esegui <file>        Esegue un programma Trama.\n"
    "  verifica <file>      Controlla lessico e sintassi senza eseguire.\n"
    "  analizza <file>      Elenca fili, nodi, motivi, azioni e strutture.\n"
    "  rete <file>          Mostra il grafo delle dipendenze dichiarate.\n"
    "  traccia <file>       Esegue mostrando le esecuzioni dei nodi e i tempi.\n"
    "  console [file]       Avvia la console interattiva, con un file facoltativo.\n"
    "  biblioteche          Elenca le biblioteche della libreria standard.\n"
    "  cerca <nome>         Cerca una funzione della libreria standard.\n"
    "  versione             Mostra la versione dell’interprete.\n"
    "  aiuto                Mostra questo elenco.\n"
    "\n"
    "Senza comando, l’eseguibile apre la console interattiva: è il comportamento del doppio\n"
    "clic sull’applicazione.\n"
    "\n"
    "Opzioni generali:\n"
    "  --silenzioso         Non stampa le intestazioni dei comandi.\n";

/*: Argomenti della riga di comando, senza le opzioni consumate dall'eseguibile.
    Sono gli stessi che «sistema.argomenti()» restituisce al programma. */
static int argomenti_generali = 0;
static char **valori_generali = NULL;

static void imposta_argomenti_programma(Motore *motore) {
    if (motore == NULL || argomenti_generali <= 1) return;
    tm_motore_imposta_argomenti(motore, argomenti_generali - 1, valori_generali + 1);
}

/*: Cartella assoluta che contiene il file indicato. Corrisponde a
    «os.path.dirname(os.path.abspath(percorso))» del riferimento Python: normalizza
    lessicalmente «.» e «..», senza risolvere i collegamenti simbolici. */
static char *cartella_del_file(const char *percorso) {
    char *base;
    const char *ultima = strrchr(percorso, '/');
    if (ultima == NULL)
        base = tm_strdup(".");
    else if (ultima == percorso)
        base = tm_strdup("/");
    else
        base = tm_strndup(percorso, (size_t)(ultima - percorso));
    if (base[0] != '/') {
        char corrente[4096];
        if (cartella_corrente(corrente, sizeof(corrente)) != NULL) {
            char *unito = tm_formatta("%s/%s", corrente, base);
            free(base);
            base = unito;
        }
    }
    char *risultato = tm_alloc(strlen(base) + 2);
    size_t usati = 0;
    risultato[usati++] = '/';
    const char *p = base;
    while (*p != '\0') {
        while (*p == '/') p++;
        const char *inizio = p;
        while (*p != '\0' && *p != '/') p++;
        size_t n = (size_t)(p - inizio);
        if (n == 0) break;
        if (n == 1 && inizio[0] == '.') continue;
        if (n == 2 && inizio[0] == '.' && inizio[1] == '.') {
            while (usati > 1 && risultato[usati - 1] != '/') usati--;
            if (usati > 1) usati--;
            continue;
        }
        if (usati > 1) risultato[usati++] = '/';
        memcpy(risultato + usati, inizio, n);
        usati += n;
    }
    risultato[usati] = '\0';
    free(base);
    return risultato;
}

static void segnala_percorso_non_leggibile(const char *percorso) {
    if (tm_percorso_e_cartella(percorso))
        printf("Errore TR-0701\n\nIl percorso «%s» è una cartella, non un file.\n", percorso);
    else
        printf("Errore TR-0701\n\nIl file «%s» non esiste.\n", percorso);
}

static char *leggi_file(const char *percorso) {
    if (tm_percorso_e_cartella(percorso)) return NULL;
    FILE *file = fopen(percorso, "rb");
    if (file == NULL) return NULL;
    fseek(file, 0, SEEK_END);
    long dimensione = ftell(file);
    fseek(file, 0, SEEK_SET);
    char *contenuto = tm_alloc((size_t)(dimensione > 0 ? dimensione : 0) + 1);
    size_t letti = fread(contenuto, 1, (size_t)(dimensione > 0 ? dimensione : 0), file);
    contenuto[letti] = '\0';
    fclose(file);
    return contenuto;
}

static const char *nome_comando(const char *comando) {
    if (strcmp(comando, "esegui") == 0 || strcmp(comando, "avvia") == 0) return "esegui";
    if (strcmp(comando, "verifica") == 0 || strcmp(comando, "controlla") == 0) return "verifica";
    if (strcmp(comando, "analizza") == 0) return "analizza";
    if (strcmp(comando, "rete") == 0) return "rete";
    if (strcmp(comando, "traccia") == 0) return "traccia";
    if (strcmp(comando, "console") == 0 || strcmp(comando, "repl") == 0) return "console";
    if (strcmp(comando, "biblioteche") == 0) return "biblioteche";
    if (strcmp(comando, "cerca") == 0) return "cerca";
    if (strcmp(comando, "versione") == 0 || strcmp(comando, "--version") == 0 ||
        strcmp(comando, "-v") == 0)
        return "versione";
    if (strcmp(comando, "aiuto") == 0 || strcmp(comando, "--help") == 0 ||
        strcmp(comando, "-h") == 0)
        return "aiuto";
    return NULL;
}

static int comando_esegui(const char *percorso, int silenzioso) {
    char *sorgente = leggi_file(percorso);
    if (sorgente == NULL) {
        segnala_percorso_non_leggibile(percorso);
        return 2;
    }
    Programma *programma = tm_analizza(sorgente, percorso);
    if (programma == NULL || tm_errore_attivo()) {
        char *testo = tm_errore_formatta();
        printf("\n%s", testo);
        free(testo);
        free(sorgente);
        return 1;
    }
    Motore *motore = tm_motore_nuovo(programma);
    motore->uscita = stdout;
    /* la cartella del file è la cartella di lavoro delle biblioteche */
    motore->cartella_lavoro = cartella_del_file(percorso);
    imposta_argomenti_programma(motore);
    TmGuardia guardia;
    tm_guardia_entra(&guardia);
    if (setjmp(guardia.salto)) {
        tm_guardia_esci(&guardia);
        char *testo = tm_errore_formatta();
        printf("\n%s\n", testo);
        free(testo);
        tm_errore_azzera();
        tm_motore_rilascia(motore);
        tm_programma_rilascia(programma);
        free(sorgente);
        return 1;
    }
    tm_motore_esegui(motore);
    tm_guardia_esci(&guardia);
    if (tm_errore_attivo()) {
        char *testo = tm_errore_formatta();
        printf("\n%s\n", testo);
        free(testo);
        tm_errore_azzera();
        tm_motore_rilascia(motore);
        tm_programma_rilascia(programma);
        free(sorgente);
        return 1;
    }
    (void)silenzioso;
    tm_motore_rilascia(motore);
    tm_programma_rilascia(programma);
    free(sorgente);
    return 0;
}

static int comando_verifica(const char *percorso, int silenzioso) {
    char *sorgente = leggi_file(percorso);
    if (sorgente == NULL) {
        segnala_percorso_non_leggibile(percorso);
        return 2;
    }
    Programma *programma = tm_analizza(sorgente, percorso);
    if (programma == NULL || tm_errore_attivo()) {
        char *testo = tm_errore_formatta();
        printf("\n%s", testo);
        free(testo);
        free(sorgente);
        tm_errore_azzera();
        return 1;
    }
    if (!silenzioso) {
        int fili = 0, nodi = 0, motivi = 0, azioni = 0, strutture = 0;
        for (int i = 0; i < programma->quanti_dichiarazioni; i++) {
            switch (programma->dichiarazioni[i]->genere) {
                case N_DICHIARAZIONE_FILO: fili++; break;
                case N_DICHIARAZIONE_NODO: nodi++; break;
                case N_DICHIARAZIONE_MOTIVO:
                    if (programma->dichiarazioni[i]->è_azione) azioni++;
                    else motivi++;
                    break;
                case N_DICHIARAZIONE_STRUTTURA: strutture++; break;
                case N_BLOCCO:
                    for (int j = 0; j < programma->dichiarazioni[i]->quanti_figli; j++)
                        if (programma->dichiarazioni[i]->figli[j]->genere == N_DICHIARAZIONE_FILO)
                            fili++;
                    break;
                default: break;
            }
        }
        printf("Verifica completata: %d fili, %d nodi, %d motivi, %d azioni, %d strutture.\n", fili,
               nodi, motivi, azioni, strutture);
    }
    tm_programma_rilascia(programma);
    free(sorgente);
    return 0;
}

static int comando_analizza(const char *percorso) {
    char *sorgente = leggi_file(percorso);
    if (sorgente == NULL) {
        segnala_percorso_non_leggibile(percorso);
        return 2;
    }
    Programma *programma = tm_analizza(sorgente, percorso);
    if (programma == NULL || tm_errore_attivo()) {
        char *testo = tm_errore_formatta();
        printf("\n%s", testo);
        free(testo);
        free(sorgente);
        tm_errore_azzera();
        return 1;
    }
    printf("Programma «%s»\n\n", percorso);
    for (int i = 0; i < programma->quanti_dichiarazioni; i++) {
        NodoAST *d = programma->dichiarazioni[i];
        switch (d->genere) {
            case N_DICHIARAZIONE_FILO:
                printf("  filo      %s\n", d->testo);
                break;
            case N_DICHIARAZIONE_NODO:
                printf("  nodo      %s\n", d->testo);
                break;
            case N_DICHIARAZIONE_MOTIVO:
                printf("  %s  %s\n", d->è_azione ? "azione   " : "motivo   ", d->testo);
                break;
            case N_DICHIARAZIONE_STRUTTURA:
                printf("  struttura %s\n", d->testo);
                break;
            case N_BLOCCO:
                for (int j = 0; j < d->quanti_figli; j++)
                    if (d->figli[j]->genere == N_DICHIARAZIONE_FILO)
                        printf("  filo      %s\n", d->figli[j]->testo);
                break;
            case N_IMPORTAZIONE:
                printf("  usa       %s\n", d->testo);
                break;
            case N_DICHIARAZIONE_SERVIZIO:
                printf("  servizio  %s\n", d->testo);
                break;
            default: break;
        }
    }
    printf("\n  %d istruzioni di primo livello.\n", programma->quanti_istruzioni);
    tm_programma_rilascia(programma);
    free(sorgente);
    return 0;
}

static int comando_traccia(const char *percorso, int silenzioso) {
    char *sorgente = leggi_file(percorso);
    if (sorgente == NULL) {
        segnala_percorso_non_leggibile(percorso);
        return 2;
    }
    Programma *programma = tm_analizza(sorgente, percorso);
    if (programma == NULL || tm_errore_attivo()) {
        char *testo = tm_errore_formatta();
        printf("\n%s", testo);
        free(testo);
        free(sorgente);
        tm_errore_azzera();
        return 1;
    }
    Motore *motore = tm_motore_nuovo(programma);
    motore->uscita = stdout;
    motore->cartella_lavoro = cartella_del_file(percorso);
    imposta_argomenti_programma(motore);
    if (!silenzioso) printf("Traccia di esecuzione di %s\n", percorso);
    TmGuardia guardia;
    tm_guardia_entra(&guardia);
    int esito = 0;
    if (setjmp(guardia.salto)) {
        tm_guardia_esci(&guardia);
        char *testo = tm_errore_formatta();
        printf("\n%s", testo);
        free(testo);
        tm_errore_azzera();
        esito = 1;
    } else {
        tm_motore_esegui(motore);
        tm_guardia_esci(&guardia);
    }
    printf("\nNodi:\n");
    for (int i = 0; i < motore->rete.quanti_nodi; i++) {
        NodoRete *nodo = motore->rete.nodi[i];
        printf("  %-20s esecuzioni %-4d %.3f ms\n", nodo->nome, nodo->esecuzioni,
               nodo->esecuzioni ? nodo->tempo_totale / nodo->esecuzioni * 1000.0 : 0.0);
    }
    printf("\n");
    char *riepilogo = tm_motore_riepilogo(motore);
    printf("%s\n", riepilogo);
    free(riepilogo);
    tm_motore_rilascia(motore);
    tm_programma_rilascia(programma);
    free(sorgente);
    return esito;
}

static int comando_rete(const char *percorso) {
    char *sorgente = leggi_file(percorso);
    if (sorgente == NULL) {
        segnala_percorso_non_leggibile(percorso);
        return 2;
    }
    Programma *programma = tm_analizza(sorgente, percorso);
    if (programma == NULL || tm_errore_attivo()) {
        char *testo = tm_errore_formatta();
        printf("\n%s", testo);
        free(testo);
        free(sorgente);
        tm_errore_azzera();
        return 1;
    }
    Motore *motore = tm_motore_nuovo(programma);
    tm_motore_registra_programma(motore, programma);
    char *testo = tm_motore_stato_rete(motore);
    printf("%s", testo);
    free(testo);
    tm_motore_rilascia(motore);
    tm_programma_rilascia(programma);
    free(sorgente);
    return 0;
}

static int comando_biblioteche(void) {
    printf("Biblioteche disponibili in questo interprete:\n\n");
    printf("  calcolo       matematica, arrotondamenti, combinatoria\n");
    printf("  testi         ricerca, sostituzione, formattazione, espressioni regolari\n");
    printf("  raccolte      mappe, filtri, riduzioni, ordinamenti, raggruppamenti\n");
    printf("  statistiche   media, mediana, quartili, correlazione, regressione\n");
    printf("  tempo         oggi, adesso\n");
    printf("  archivi       file di testo e binari, CSV, JSON, copia e spostamento\n");
    printf("  sistema       argomenti, cartella di lavoro, versione\n");
    printf("  tessitura     ispezione della rete: calcoli, cache, esecuzioni\n");
    printf("  casualita     scelta casuale da una collezione\n");
    printf("\nBiblioteche previste dalla specifica ma non incluse in questo interprete\n");
    printf("autonomo (richiedono motori esterni): basi_dati, pagine, finestre, eventi,\n");
    printf("messaggi, dispositivi, documenti, tabelle, grafici, immagini, rete,\n");
    printf("algoritmi, sicurezza, collaudo, cartelle, json.\n");
    return 0;
}

static int comando_versione(void) {
    printf("%s %s\n", TRAMA_NOME, TRAMA_VERSIONE);
    printf("%s\n", TRAMA_MOTTO);
    printf("Interprete in C99, senza dipendenze esterne.\n");
    return 0;
}

/*: Percorso dell'eseguibile in corso (per riaprirsi in un terminale). */
static char *percorso_eseguibile(void) {
#ifdef __APPLE__
    extern int _NSGetExecutablePath(char *buffer, uint32_t *dimensione);
    uint32_t dimensione = 4096;
    char *buffer = tm_alloc(dimensione);
    if (_NSGetExecutablePath(buffer, &dimensione) == 0) return buffer;
    free(buffer);
#endif
    return tm_strdup("trama");
}

/*: Cartella delle risorse accanto all'eseguibile (dentro un pacchetto .app). */
static char *cartella_risorse(void) {
    char *eseguibile = percorso_eseguibile();
    char *ultima = strrchr(eseguibile, '/');
    if (ultima == NULL) {
        free(eseguibile);
        return NULL;
    }
    *ultima = '\0';
    /* MacOS/ → Contents/ → Resources/ */
    char *contenuti = tm_strdup(eseguibile);
    char *barra = strrchr(contenuti, '/');
    if (barra != NULL) {
        *barra = '\0';
        char *risorse = tm_formatta("%s/Resources", contenuti);
        FILE *prova = fopen(tm_formatta("%s/esempi/saluto.trama", risorse), "rb");
        if (prova != NULL) {
            fclose(prova);
            free(contenuti);
            free(eseguibile);
            return risorse;
        }
        free(risorse);
    }
    free(contenuti);
    free(eseguibile);
    return NULL;
}

/*: Vero se l'eseguibile è dentro un pacchetto .app (percorso …/X.app/Contents/MacOS/…). */
static int dentro_un_pacchetto(void) {
    char *eseguibile = percorso_eseguibile();
    int esito = strstr(eseguibile, ".app/Contents/MacOS/") != NULL;
    free(eseguibile);
    return esito;
}

/*: Vero se il processo è stato avviato da LaunchServices (Finder, doppio clic) e non da una
    shell: il padre è launchd e lo standard input non è un terminale. */
static int avviato_dal_finder(void) {
#ifdef __APPLE__
    if (getppid() != 1) return 0;
    if (tm_stdin_interattivo()) return 0;
    if (getenv("__CFBundleIdentifier") == NULL) return 0;
    return dentro_un_pacchetto();
#else
    return 0;
#endif
}

/*: Costruisce il comando di shell che avvia l'interprete in modalità interattiva. */
static char *comando_console(const char *eseguibile, const char *risorse, int argc, char **argv) {
    size_t capacita = strlen(eseguibile) + 64;
    char *comando = tm_alloc(capacita);
    snprintf(comando, capacita, "\"%s\" --nel-terminale console", eseguibile);
    for (int i = 1; i < argc; i++) {
        char *nuovo = tm_formatta("%s \"%s\"", comando, argv[i]);
        free(comando);
        comando = nuovo;
    }
    if (risorse != NULL) {
        char *nuovo = tm_formatta("%s --cartella \"%s\"", comando, risorse);
        free(comando);
        comando = nuovo;
    }
    return comando;
}

/*: Se il programma è stato aperto dal Finder senza terminale, si riapre in Terminale.
    Si usa AppleScript: `open -a Terminal` su un eseguibile è bloccato dalle politiche di
    sicurezza di macOS, mentre l'apertura di una finestra via Apple Event è consentita. */
static int riapri_in_terminale(int argc, char **argv) {
#ifdef __APPLE__
    if (getenv("TRAMA_NON_RIAVVIARE") != NULL) return 0;
    for (int i = 1; i < argc; i++)
        if (strcmp(argv[i], "--nel-terminale") == 0) return 0;
    if (!avviato_dal_finder()) return 0;
    char *eseguibile = percorso_eseguibile();
    char *risorse = cartella_risorse();
    char *comando = comando_console(eseguibile, risorse, argc, argv);
    /* l'argomento dello script va protetto: si raddoppiano le virgolette e le barre */
    size_t n = strlen(comando);
    char *protetto = tm_alloc(n * 2 + 8);
    size_t usati = 0;
    for (size_t i = 0; i < n; i++) {
        if (comando[i] == '"' || comando[i] == '\\') protetto[usati++] = '\\';
        protetto[usati++] = comando[i];
    }
    protetto[usati] = '\0';
    char *script = tm_formatta(
        "tell application \"Terminal\"\n"
        "  do script \"%s\"\n"
        "  activate\n"
        "end tell",
        protetto);
    char *completo = tm_formatta("osascript -e '%s' >/dev/null 2>&1", script);
    int esito = system(completo) == 0;
    free(completo);
    free(script);
    free(protetto);
    /* seconda via: un file .command temporaneo aperto con «open». Terminale lo esegue come
       script di shell, senza bisogno dell'autorizzazione di Automazione. */
    if (!esito) {
        const char *temporanea = getenv("TMPDIR");
        if (temporanea == NULL) temporanea = "/tmp";
        char *script_file = tm_formatta("%s/trama-avvio.command", temporanea);
        FILE *file = fopen(script_file, "w");
        if (file != NULL) {
            fprintf(file, "#!/bin/sh\n%s\n", comando);
            fclose(file);
            chmod(script_file, 0755);
            char *apertura = tm_formatta("open \"%s\" >/dev/null 2>&1", script_file);
            esito = system(apertura) == 0;
            free(apertura);
        }
        free(script_file);
    }
    /* terza via: apertura diretta dell'eseguibile in Terminale. */
    if (!esito) {
        char *diretta;
        if (risorse != NULL)
            diretta = tm_formatta("open -a Terminal \"%s\" --args --nel-terminale console "
                                  "--cartella \"%s\" >/dev/null 2>&1",
                                  eseguibile, risorse);
        else
            diretta = tm_formatta("open -a Terminal \"%s\" --args --nel-terminale console "
                                  ">/dev/null 2>&1", eseguibile);
        int esito_diretto = system(diretta) == 0;
        free(diretta);
        esito = esito_diretto;
    }
    if (!esito) {
        /* terza via: registra il motivo in un file, così il guasto è diagnosticabile */
        const char *casa = getenv("HOME");
        if (casa != NULL) {
            char *percorso = tm_formatta("%s/.trama/avvio.log", casa);
            char *cartella = tm_formatta("%s/.trama", casa);
            mkdir(cartella, 0755);
            FILE *log = fopen(percorso, "a");
            if (log != NULL) {
                fprintf(log,
                        "Avvio dal Finder non riuscito.\n"
                        "Per usare la console: aprire il Terminale ed eseguire\n  %s\n"
                        "oppure consentire a Trama di controllare Terminale in\n"
                        "Impostazioni di Sistema > Privacy e sicurezza > Automazione.\n\n",
                        comando);
                fclose(log);
            }
            free(cartella);
            free(percorso);
        }
    }
    free(comando);
    free(risorse);
    free(eseguibile);
    return esito ? 1 : 0;
#else
    (void)argc;
    (void)argv;
    return 0;
#endif
}

/*: Rimuove un argomento dall'elenco (spostando i successivi). */
static void rimuovi_argomento(int *argc, char **argv, int indice) {
    for (int i = indice; i + 1 < *argc; i++) argv[i] = argv[i + 1];
    (*argc)--;
}

int tm_main(int argc, char **argv) {
    tm_errore_init();
    /* «--cartella <percorso>»: cartella di lavoro iniziale (usata dal pacchetto .app) */
    for (int i = 1; i + 1 < argc; i++) {
        if (strcmp(argv[i], "--cartella") == 0) {
            if (chdir(argv[i + 1]) != 0) {
                /* la cartella indicata non esiste: si resta in quella corrente */
            }
            rimuovi_argomento(&argc, argv, i);
            rimuovi_argomento(&argc, argv, i);
            break;
        }
    }
    /* «--nel-terminale» è un contrassegno, non un comando: si toglie dall'elenco */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--nel-terminale") == 0) {
            rimuovi_argomento(&argc, argv, i);
            i--;
        }
    }
    char *cartella = tm_alloc(4096);
    if (cartella_corrente(cartella, 4096) == NULL) cartella[0] = '\0';
    if (riapri_in_terminale(argc, argv)) return 0;
    /* «--silenzioso» è un'opzione dell'eseguibile, non un argomento del programma */
    int silenzioso = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--silenzioso") == 0) {
            silenzioso = 1;
            rimuovi_argomento(&argc, argv, i);
            i--;
        }
    }
    argomenti_generali = argc;
    valori_generali = argv;
    if (argc <= 1) {
        Motore *motore = tm_motore_nuovo(NULL);
        motore->uscita = stdout;
        motore->cartella_lavoro = cartella;
        motore->interattivo = 1;
        int codice = tm_console_avvia(motore, 1);
        tm_motore_rilascia(motore);
        return codice;
    }
    const char *comando = nome_comando(argv[1]);
    if (comando == NULL) {
        /* un file .trama come primo argomento: esecuzione diretta */
        size_t n = strlen(argv[1]);
        if (n > 6 && strcmp(argv[1] + n - 6, ".trama") == 0) {
            int codice = comando_esegui(argv[1], 0);
            free(cartella);
            return codice;
        }
        printf("Comando «%s» non riconosciuto.\n\n", argv[1]);
        printf("%s", AIUTO);
        free(cartella);
        return 2;
    }
    (void)cartella;
    if (strcmp(comando, "versione") == 0) {
        int codice = comando_versione();
        free(cartella);
        return codice;
    }
    if (strcmp(comando, "aiuto") == 0) {
        printf("%s", AIUTO);
        free(cartella);
        return 0;
    }
    if (strcmp(comando, "biblioteche") == 0) {
        int codice = comando_biblioteche();
        free(cartella);
        return codice;
    }
    if (strcmp(comando, "console") == 0) {
        const char *percorso = argc > 2 && argv[2][0] != '-' ? argv[2] : NULL;
        Motore *motore = tm_motore_nuovo(NULL);
        motore->uscita = stdout;
        motore->cartella_lavoro = cartella;
        imposta_argomenti_programma(motore);
        /* come il riferimento: il file indicato è eseguito prima del prompt */
        if (percorso != NULL) tm_console_carica_file(&motore, percorso);
        int codice = tm_console_avvia(motore, 1);
        tm_motore_rilascia(motore); /* libera anche cartella_lavoro */
        return codice;
    }
    if (strcmp(comando, "cerca") == 0) {
        if (argc < 3) {
            printf("Uso: trama cerca <nome_funzione>\n");
            free(cartella);
            return 1;
        }
        char *testo = tm_libreria_cerca_testo(argv[2]);
        printf("%s", testo);
        free(testo);
        free(cartella);
        return 0;
    }
    if (argc < 3) {
        printf("Il comando «%s» richiede il percorso di un file .trama.\n", comando);
        free(cartella);
        return 2;
    }
    const char *percorso = NULL;
    for (int i = 2; i < argc; i++)
        if (argv[i][0] != '-') {
            percorso = argv[i];
            break;
        }
    if (percorso == NULL) {
        printf("Il comando «%s» richiede il percorso di un file .trama.\n", comando);
        free(cartella);
        return 2;
    }
    int codice = 0;
    if (strcmp(comando, "esegui") == 0) codice = comando_esegui(percorso, silenzioso);
    else if (strcmp(comando, "verifica") == 0) codice = comando_verifica(percorso, silenzioso);
    else if (strcmp(comando, "analizza") == 0) codice = comando_analizza(percorso);
    else if (strcmp(comando, "rete") == 0) codice = comando_rete(percorso);
    else if (strcmp(comando, "traccia") == 0) codice = comando_traccia(percorso, silenzioso);
    free(cartella);
    return codice;
}

int main(int argc, char **argv) { return tm_main(argc, argv); }

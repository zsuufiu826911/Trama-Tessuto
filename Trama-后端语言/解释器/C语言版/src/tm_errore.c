/*  Trama — diagnostica: errori con codice, posizione, suggerimento e riga sorgente.

    Il formato è quello della specifica (art. 10.1):

        Errore TR-0403

        File: magazzino.trama
        Riga: 18
        Colonna: 12

        Il filo «quantità» non è stato dichiarato.

        Suggerimento:
        Dichiarare il filo prima di utilizzarlo.
*/
#include "trama.h"

#include <setjmp.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static Errore errore_corrente;
static int errore_attivo = 0;
static TmGuardia *guardia_corrente = NULL;
static const char *sorgente_corrente = NULL;

void tm_errore_init(void) { errore_attivo = 0; }

void tm_errore_rilascia(void) {
    free(errore_corrente.messaggio);
    free(errore_corrente.suggerimento);
    free(errore_corrente.riga_sorgente);
    memset(&errore_corrente, 0, sizeof(errore_corrente));
}

int tm_errore_attivo(void) { return errore_attivo; }

void tm_errore_senza_riga(void) {
    free(errore_corrente.riga_sorgente);
    errore_corrente.riga_sorgente = tm_strdup("");
}

Errore *tm_errore_corrente(void) { return &errore_corrente; }

void tm_errore_azzera(void) {
    tm_errore_rilascia();
    errore_attivo = 0;
}

void tm_errore_copia(Errore *destinazione) {
    memset(destinazione, 0, sizeof(*destinazione));
    *destinazione = errore_corrente;
    destinazione->messaggio = tm_strdup(errore_corrente.messaggio);
    destinazione->suggerimento = tm_strdup(errore_corrente.suggerimento);
    destinazione->riga_sorgente = tm_strdup(errore_corrente.riga_sorgente);
}

void tm_errore_ripristina(Errore *origine) {
    tm_errore_rilascia();
    *tm_errore_corrente() = *origine;
    errore_corrente.messaggio = tm_strdup(origine->messaggio);
    errore_corrente.suggerimento = tm_strdup(origine->suggerimento);
    errore_corrente.riga_sorgente = tm_strdup(origine->riga_sorgente);
    errore_attivo = 1;
}

void tm_errore_imposta_sorgente(const char *sorgente) { sorgente_corrente = sorgente; }

void tm_errore_imposta_riga(const char *riga) {
    free(errore_corrente.riga_sorgente);
    errore_corrente.riga_sorgente = riga ? tm_strdup(riga) : NULL;
}

static void estrai_riga(void) {
    if (!sorgente_corrente || !errore_corrente.ha_posizione || errore_corrente.posizione.riga <= 0)
        return;
    int riga = 1;
    const char *inizio = sorgente_corrente;
    while (*inizio && riga < errore_corrente.posizione.riga) {
        if (*inizio == '\n') riga++;
        inizio++;
    }
    if (*inizio == '\0') return;
    const char *fine = inizio;
    while (*fine && *fine != '\n') fine++;
    free(errore_corrente.riga_sorgente);
    errore_corrente.riga_sorgente = tm_strndup(inizio, (size_t)(fine - inizio));
}

static int sopprimi_riga = 0;

void tm_errore_sopprimi_riga(int attivo) { sopprimi_riga = attivo; }

static void lancia(const char *codice, Posizione posizione, int ha_posizione,
                   const char *suggerimento, const char *formato, va_list argomenti) {
    if (errore_attivo) {
        /* un errore già attivo non viene sovrascritto: vince il primo, il più profondo */
        return;
    }
    tm_errore_rilascia();
    memset(&errore_corrente, 0, sizeof(errore_corrente));
    snprintf(errore_corrente.codice, sizeof(errore_corrente.codice), "%s", codice ? codice : "TR-0000");
    errore_corrente.posizione = posizione;
    errore_corrente.ha_posizione = ha_posizione;
    va_list copia;
    va_copy(copia, argomenti);
    int n = vsnprintf(NULL, 0, formato, copia);
    va_end(copia);
    if (n < 0) n = 0;
    errore_corrente.messaggio = tm_alloc((size_t)n + 1);
    vsnprintf(errore_corrente.messaggio, (size_t)n + 1, formato, argomenti);
    errore_corrente.suggerimento = suggerimento ? tm_strdup(suggerimento) : NULL;
    errore_attivo = 1;
    if (!sopprimi_riga) estrai_riga();
    if (guardia_corrente != NULL) {
        TmGuardia *destinazione = guardia_corrente;
        guardia_corrente = guardia_corrente->precedente;
        longjmp(destinazione->salto, 1);
    }
}

void tm_errore_lancia(const char *codice, Posizione posizione, const char *suggerimento,
                      const char *formato, ...) {
    va_list argomenti;
    va_start(argomenti, formato);
    lancia(codice, posizione, 1, suggerimento, formato, argomenti);
    va_end(argomenti);
}

void tm_errore_lancia_senza_posizione(const char *codice, const char *formato, ...) {
    Posizione p = {0, 0, NULL};
    va_list argomenti;
    va_start(argomenti, formato);
    lancia(codice, p, 0, NULL, formato, argomenti);
    va_end(argomenti);
}

TmGuardia *tm_guardia_corrente(void) { return guardia_corrente; }

/*: Ripropaga un errore già attivo alla guardia più vicina. */
void tm_errore_rilancia(void) {
    if (!errore_attivo) return;
    if (guardia_corrente != NULL) {
        TmGuardia *destinazione = guardia_corrente;
        guardia_corrente = guardia_corrente->precedente;
        longjmp(destinazione->salto, 1);
    }
}

void tm_guardia_entra(TmGuardia *guardia) {
    guardia->precedente = guardia_corrente;
    guardia_corrente = guardia;
}

void tm_guardia_esci(TmGuardia *guardia) {
    if (guardia_corrente == guardia) {
        guardia_corrente = guardia->precedente;
    } else {
        /* rimuove la guardia anche se non è in cima (uscita da più livelli) */
        TmGuardia *corrente = guardia_corrente;
        TmGuardia *precedente = NULL;
        while (corrente != NULL && corrente != guardia) {
            precedente = corrente;
            corrente = corrente->precedente;
        }
        if (corrente == guardia && precedente != NULL) precedente->precedente = guardia->precedente;
        else if (corrente == guardia) guardia_corrente = guardia->precedente;
    }
}

static void aggiungi(char **buffer, size_t *lunghezza, size_t *capacita, const char *testo) {
    size_t n = strlen(testo);
    if (*lunghezza + n + 1 > *capacita) {
        while (*lunghezza + n + 1 > *capacita) *capacita = *capacita ? *capacita * 2 : 256;
        *buffer = tm_realloc(*buffer, *capacita);
    }
    memcpy(*buffer + *lunghezza, testo, n + 1);
    *lunghezza += n;
}

char *tm_errore_formatta(void) {
    if (!errore_attivo) return tm_strdup("");
    size_t capacita = 512, lunghezza = 0;
    char *buffer = tm_alloc(capacita);
    buffer[0] = '\0';
    char *riga = tm_formatta("Errore %s\n", errore_corrente.codice);
    aggiungi(&buffer, &lunghezza, &capacita, riga);
    free(riga);
    if (errore_corrente.ha_posizione) {
        aggiungi(&buffer, &lunghezza, &capacita, "\n");
        riga = tm_formatta("File: %s\n", errore_corrente.posizione.file
                                            ? errore_corrente.posizione.file
                                            : "<sorgente>");
        aggiungi(&buffer, &lunghezza, &capacita, riga);
        free(riga);
        riga = tm_formatta("Riga: %d\nColonna: %d\n", errore_corrente.posizione.riga,
                           errore_corrente.posizione.colonna);
        aggiungi(&buffer, &lunghezza, &capacita, riga);
        free(riga);
    }
    aggiungi(&buffer, &lunghezza, &capacita, "\n");
    aggiungi(&buffer, &lunghezza, &capacita,
             errore_corrente.messaggio ? errore_corrente.messaggio : "");
    aggiungi(&buffer, &lunghezza, &capacita, "\n");
    if (errore_corrente.riga_sorgente && errore_corrente.riga_sorgente[0]) {
        aggiungi(&buffer, &lunghezza, &capacita, "\n    ");
        aggiungi(&buffer, &lunghezza, &capacita, errore_corrente.riga_sorgente);
        aggiungi(&buffer, &lunghezza, &capacita, "\n");
        /* riga di indicazione: la colonna è in code point, quindi si converte in ottetti */
        if (errore_corrente.ha_posizione && errore_corrente.posizione.colonna > 0) {
            size_t colonna_ottetti = 0;
            const char *p = errore_corrente.riga_sorgente;
            int indice = 1;
            while (*p && indice < errore_corrente.posizione.colonna) {
                size_t consumati = 0;
                tm_utf8_code_point(p, &consumati);
                if (consumati == 0) break;
                colonna_ottetti += consumati;
                p += consumati;
                indice++;
            }
            size_t spazi = colonna_ottetti + 4;
            char *indicatore = tm_alloc(spazi + 2);
            memset(indicatore, ' ', spazi);
            indicatore[spazi] = '^';
            indicatore[spazi + 1] = '\0';
            aggiungi(&buffer, &lunghezza, &capacita, indicatore);
            aggiungi(&buffer, &lunghezza, &capacita, "\n");
            free(indicatore);
        }
    }
    if (errore_corrente.suggerimento && errore_corrente.suggerimento[0]) {
        aggiungi(&buffer, &lunghezza, &capacita, "\nSuggerimento:\n  ");
        aggiungi(&buffer, &lunghezza, &capacita, errore_corrente.suggerimento);
        aggiungi(&buffer, &lunghezza, &capacita, "\n");
    }
    return buffer;
}

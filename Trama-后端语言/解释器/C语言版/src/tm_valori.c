/*  Trama — modello dei valori.

    Ogni valore Trama è un oggetto di questo modulo, con la propria rappresentazione testuale,
    la propria nozione di uguaglianza strutturale e la propria copia. Le collezioni sono
    sequenze ordinate (liste, tuple, insiemi con unicità, mappe con l'ordine di inserimento),
    come stabilisce la specifica (art. 3.9 e 11).
*/
#include "trama.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================ ciclo di vita */
static Valore *valore_base(TipoValore tipo) {
    Valore *v = tm_alloc(sizeof(Valore));
    v->tipo = tipo;
    v->riferimenti = 1;
    v->stabilita_elementi = 0;
    v->quanti_elementi = 0;
    v->stabilita_voci = 0;
    v->quante_voci = 0;
    return v;
}

static Valore *singleton_nullo = NULL;

Valore *tm_valore_nullo(void) {
    if (singleton_nullo == NULL) {
        singleton_nullo = valore_base(V_NULLO);
        singleton_nullo->riferimenti = 1000000;
    }
    return singleton_nullo;
}

Valore *tm_valore_trattieni(Valore *valore) {
    if (valore == NULL) return tm_valore_nullo();
    valore->riferimenti++;
    return valore;
}

void tm_valore_rilascia(Valore *v) {
    if (v == NULL) return;
    if (v->riferimenti <= 0) return;
    v->riferimenti--;
    if (v->riferimenti > 0) return;
    for (int i = 0; i < v->quanti_elementi; i++) tm_valore_rilascia(v->elementi[i]);
    free(v->elementi);
    for (int i = 0; i < v->quante_voci; i++) {
        tm_valore_rilascia(v->voci[i].chiave);
        tm_valore_rilascia(v->voci[i].valore);
    }
    free(v->voci);
    free(v->testo);
    free(v->decimale);
    free(v->dati);
    free(v->nome);
    free(v->messaggio);
    free(v->codice);
    tm_valore_rilascia(v->valore_interno);
    if (v == singleton_nullo) return;
    free(v);
}

Valore *tm_valore_nuovo(TipoValore tipo) { return valore_base(tipo); }

Valore *tm_valore_intero(long long valore) {
    Valore *v = valore_base(V_INTERO);
    v->intero = valore;
    return v;
}

Valore *tm_valore_reale(double valore) {
    Valore *v = valore_base(V_REALE);
    v->reale = valore;
    return v;
}

Valore *tm_valore_decimale_da_testo(const char *testo) {
    Valore *v = valore_base(V_DECIMALE);
    /* memorizzato senza zeri superflui, con il punto come separatore */
    v->decimale = tm_decimale_normalizza_testo(testo);
    return v;
}

Valore *tm_valore_decimale_da_double(double valore) {
    Valore *v = valore_base(V_DECIMALE);
    v->decimale = tm_decimale_da_reale(valore);
    return v;
}

Valore *tm_valore_testo(const char *testo) {
    Valore *v = valore_base(V_TESTO);
    v->testo = tm_strdup(testo ? testo : "");
    return v;
}

Valore *tm_valore_testo_copia(const char *testo, size_t lunghezza) {
    Valore *v = valore_base(V_TESTO);
    v->testo = tm_strndup(testo ? testo : "", lunghezza);
    return v;
}

Valore *tm_valore_logico(int valore) {
    Valore *v = valore_base(V_LOGICO);
    v->logico = valore ? 1 : 0;
    return v;
}

Valore *tm_valore_lista(void) { return valore_base(V_LISTA); }
Valore *tm_valore_tupla(void) { return valore_base(V_TUPLA); }
Valore *tm_valore_insieme(void) { return valore_base(V_INSIEME); }
Valore *tm_valore_mappa(void) { return valore_base(V_MAPPA); }

Valore *tm_valore_struttura(const char *nome) {
    Valore *v = valore_base(V_STRUTTURA);
    v->nome = tm_strdup(nome ? nome : "");
    v->tipo = V_STRUTTURA;
    return v;
}

Valore *tm_valore_intervalo(long long inizio, long long fine, long long passo) {
    Valore *v = valore_base(V_INTERVALLO);
    v->inizio = inizio;
    v->fine = fine;
    v->passo = passo;
    return v;
}

Valore *tm_valore_errore(const char *messaggio, const char *codice) {
    Valore *v = valore_base(V_ERRORE);
    v->messaggio = tm_strdup(messaggio ? messaggio : "");
    v->codice = tm_strdup(codice ? codice : "TR-0000");
    return v;
}

/* ============================================================================ collezioni */
void tm_valore_aggiungi_elemento(Valore *collezione, Valore *elemento) {
    if (collezione == NULL) return;
    if (collezione->quanti_elementi == collezione->stabilita_elementi) {
        collezione->stabilita_elementi = collezione->stabilita_elementi
                                             ? collezione->stabilita_elementi * 2
                                             : 4;
        collezione->elementi = tm_realloc(
            collezione->elementi, sizeof(Valore *) * (size_t)collezione->stabilita_elementi);
    }
    collezione->elementi[collezione->quanti_elementi++] = elemento;
}

void tm_valore_aggiungi_voce(Valore *mappa, Valore *chiave, Valore *valore) {
    if (mappa == NULL) return;
    /* le chiavi duplicate vengono sostituite: vince l'ultima (Mappa.di) */
    for (int i = 0; i < mappa->quante_voci; i++) {
        if (tm_valore_uguale(mappa->voci[i].chiave, chiave)) {
            tm_valore_rilascia(mappa->voci[i].chiave);
            tm_valore_rilascia(mappa->voci[i].valore);
            mappa->voci[i].chiave = chiave;
            mappa->voci[i].valore = valore;
            return;
        }
    }
    if (mappa->quante_voci == mappa->stabilita_voci) {
        mappa->stabilita_voci = mappa->stabilita_voci ? mappa->stabilita_voci * 2 : 4;
        mappa->voci =
            tm_realloc(mappa->voci, sizeof(VoceMappa) * (size_t)mappa->stabilita_voci);
    }
    mappa->voci[mappa->quante_voci].chiave = chiave;
    mappa->voci[mappa->quante_voci].valore = valore;
    mappa->quante_voci++;
}

Valore *tm_mappa_cerca(Valore *mappa, Valore *chiave) {
    if (mappa == NULL) return NULL;
    if (mappa->tipo != V_MAPPA && mappa->tipo != V_STRUTTURA) return NULL;
    for (int i = 0; i < mappa->quante_voci; i++)
        if (tm_valore_uguale(mappa->voci[i].chiave, chiave)) return mappa->voci[i].valore;
    return NULL;
}

/* ============================================================================ tipi */
const char *tm_valore_tipo_nome(Valore *v) {
    if (v == NULL) return "nullo";
    switch (v->tipo) {
        case V_NULLO: return "nullo";
        case V_INTERO: return "intero";
        case V_DECIMALE: return "decimale";
        case V_REALE: return "reale";
        case V_TESTO: return "testo";
        case V_LOGICO: return "logico";
        case V_LISTA: return "lista";
        case V_TUPLA: return "tupla";
        case V_INSIEME: return "insieme";
        case V_MAPPA: return "mappa";
        case V_INTERVALLO: return "intervallo";
        case V_STRUTTURA: return "struttura";
        case V_ESITO: return "esito";
        case V_ERRORE: return "errore";
        case V_FUNZIONE: return "funzione";
        case V_MOTIVO: return "motivo";
        case V_RISORSA: return "risorsa";
        case V_RIFERIMENTO_FILO: return "filo";
        case V_RIFERIMENTO_NODO: return "nodo";
        case V_COSTRUTTORE: return "struttura";
        case V_MODULO: return "modulo";
        case V_BINARIO: return "binario";
        case V_DATA: return "data";
        case V_ISTANTE: return "istante";
        case V_DURATA: return "durata";
    }
    return "qualsiasi";
}

/* ============================================================================ rappresentazione */
static char *mostra_elemento(Valore *v);

static char *decimale_a_testo_italiano(const char *decimale) {
    /* rimuove gli zeri finali superflui e usa la virgola */
    size_t n = strlen(decimale);
    char *testo = tm_strdup(decimale);
    if (strchr(testo, '.')) {
        while (n > 0 && testo[n - 1] == '0') testo[--n] = '\0';
        if (n > 0 && testo[n - 1] == '.') testo[--n] = '\0';
    }
    for (size_t i = 0; i < n; i++)
        if (testo[i] == '.') testo[i] = ',';
    if (strcmp(testo, "-0") == 0 || testo[0] == '\0') {
        free(testo);
        return tm_strdup("0");
    }
    return testo;
}

static char *formatta_reale(double valore) {
    if (isnan(valore)) return tm_strdup("nan");
    if (isinf(valore)) return tm_strdup(valore > 0 ? "inf" : "-inf");
    char buffer[64];
    /* come repr(float) di Python: la rappresentazione più breve che ritorna al valore */
    for (int precisione = 1; precisione <= 17; precisione++) {
        snprintf(buffer, sizeof(buffer), "%.*g", precisione, valore);
        if (strtod(buffer, NULL) == valore) break;
    }
    /* come repr(float): la notazione esponenziale si usa solo fuori da [1e-4, 1e16) */
    if (strchr(buffer, 'e') != NULL || strchr(buffer, 'E') != NULL) {
        double assoluto = fabs(valore);
        if (assoluto != 0.0 && assoluto >= 1e-4 && assoluto < 1e16) {
            snprintf(buffer, sizeof(buffer), "%.17g", valore);
        }
    }
    if (strchr(buffer, 'e') == NULL && strchr(buffer, 'E') == NULL) {
        if (strchr(buffer, '.') == NULL) {
            size_t n = strlen(buffer);
            buffer[n] = '.';
            buffer[n + 1] = '0';
            buffer[n + 2] = '\0';
        }
        /* come Python: 2.0 diventa 2.00, ma 2.5 resta 2.5 */
        if (strcmp(buffer + strlen(buffer) - 2, ".0") == 0) {
            size_t n = strlen(buffer);
            buffer[n] = '0';
            buffer[n + 1] = '\0';
        }
    }
    for (char *p = buffer; *p; p++)
        if (*p == '.') *p = ',';
    return tm_strdup(buffer);
}

static char *collezione_a_testo(Valore *v, const char *aperta, const char *chiusa) {
    size_t capacita = 64, lunghezza = 0;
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
    AGGIUNGI(aperta);
    for (int i = 0; i < v->quanti_elementi; i++) {
        if (i) AGGIUNGI("; ");
        char *elemento = mostra_elemento(v->elementi[i]);
        AGGIUNGI(elemento);
        free(elemento);
    }
    AGGIUNGI(chiusa);
#undef AGGIUNGI
    return buffer;
}

static char *mostra_elemento(Valore *v) {
    if (v != NULL && v->tipo == V_TESTO) {
        /* i testi dentro le collezioni sono racchiusi tra caporali «…» */
        size_t n = strlen(v->testo);
        char *risultato = tm_alloc(n + 5);
        risultato[0] = (char)0xC2;
        risultato[1] = (char)0xAB;
        memcpy(risultato + 2, v->testo, n);
        risultato[n + 2] = (char)0xC2;
        risultato[n + 3] = (char)0xBB;
        risultato[n + 4] = '\0';
        return risultato;
    }
    return tm_valore_testo_di(v);
}

char *tm_valore_testo_di(Valore *v) {
    if (v == NULL) return tm_strdup("nullo");
    switch (v->tipo) {
        case V_NULLO:
            return tm_strdup("nullo");
        case V_INTERO:
            return tm_formatta("%lld", v->intero);
        case V_DECIMALE:
            return decimale_a_testo_italiano(v->decimale ? v->decimale : "0");
        case V_REALE:
            return formatta_reale(v->reale);
        case V_TESTO:
            return tm_strdup(v->testo ? v->testo : "");
        case V_LOGICO:
            return tm_strdup(v->logico ? "vero" : "falso");
        case V_LISTA:
            return collezione_a_testo(v, "[", "]");
        case V_TUPLA: {
            if (v->quanti_elementi == 1) {
                char *elemento = mostra_elemento(v->elementi[0]);
                char *risultato = tm_formatta("(%s;)", elemento);
                free(elemento);
                return risultato;
            }
            return collezione_a_testo(v, "(", ")");
        }
        case V_INSIEME:
            return collezione_a_testo(v, "{", "}");
        case V_MAPPA: {
            size_t capacita = 64, lunghezza = 0;
            char *buffer = tm_alloc(capacita);
            buffer[0] = '\0';
#define AGGIUNGI2(t)                                                                \
    do {                                                                             \
        size_t n = strlen(t);                                                        \
        if (lunghezza + n + 1 > capacita) {                                          \
            while (lunghezza + n + 1 > capacita) capacita *= 2;                      \
            buffer = tm_realloc(buffer, capacita);                                    \
        }                                                                            \
        memcpy(buffer + lunghezza, t, n + 1);                                         \
        lunghezza += n;                                                               \
    } while (0)
            AGGIUNGI2("{");
            for (int i = 0; i < v->quante_voci; i++) {
                if (i) AGGIUNGI2("; ");
                char *chiave = mostra_elemento(v->voci[i].chiave);
                AGGIUNGI2(chiave);
                free(chiave);
                AGGIUNGI2(": ");
                char *valore = mostra_elemento(v->voci[i].valore);
                AGGIUNGI2(valore);
                free(valore);
            }
            AGGIUNGI2("}");
#undef AGGIUNGI2
            return buffer;
        }
        case V_INTERVALLO:
            if (v->passo == 1) return tm_formatta("%lld..%lld", v->inizio, v->fine);
            return tm_formatta("%lld..%lld passo %lld", v->inizio, v->fine, v->passo);
        case V_STRUTTURA: {
            size_t lunghezza = 0;
            size_t capacita = 64;
            char *buffer = tm_alloc(capacita);
            buffer[0] = '\0';
#define AGGIUNGI3(t)                                                                \
    do {                                                                             \
        size_t n = strlen(t);                                                        \
        if (lunghezza + n + 1 > capacita) {                                          \
            while (lunghezza + n + 1 > capacita) capacita *= 2;                      \
            buffer = tm_realloc(buffer, capacita);                                    \
        }                                                                            \
        memcpy(buffer + lunghezza, t, n + 1);                                         \
        lunghezza += n;                                                               \
    } while (0)
            AGGIUNGI3(v->nome ? v->nome : "struttura");
            AGGIUNGI3("{");
            for (int i = 0; i < v->quante_voci; i++) {
                if (i) AGGIUNGI3("; ");
                AGGIUNGI3(v->voci[i].chiave->testo ? v->voci[i].chiave->testo : "");
                AGGIUNGI3(": ");
                char *valore = mostra_elemento(v->voci[i].valore);
                AGGIUNGI3(valore);
                free(valore);
            }
            AGGIUNGI3("}");
#undef AGGIUNGI3
            return buffer;
        }
        case V_ESITO:
            if (v->logico) {
                char *valore = mostra_elemento(v->valore_interno);
                char *risultato = tm_formatta("esito{riuscito: vero; valore: %s}", valore);
                free(valore);
                return risultato;
            } else {
                char *valore = mostra_elemento(v->valore_interno);
                char *risultato = tm_formatta("esito{riuscito: falso; errore: %s}", valore);
                free(valore);
                return risultato;
            }
        case V_ERRORE:
            return tm_formatta("errore{messaggio: «%s»; codice: «%s»}", v->messaggio ? v->messaggio : "",
                               v->codice ? v->codice : "");
        case V_RIFERIMENTO_FILO:
            return tm_formatta("<filo %s>", v->nome ? v->nome : "");
        case V_RIFERIMENTO_NODO:
            return tm_formatta("<nodo %s>", v->nome ? v->nome : "");
        case V_FUNZIONE:
            return tm_formatta("<funzione %s>", v->nome ? v->nome : "");
        case V_MOTIVO:
            return tm_formatta("<motivo %s>", v->nome ? v->nome : "");
        case V_RISORSA:
            return tm_formatta("<risorsa %s: %s>", v->nome ? v->nome : "",
                               v->logico ? "chiusa" : "aperta");
        case V_COSTRUTTORE:
            return tm_formatta("<struttura %s>", v->nome ? v->nome : "");
        case V_MODULO:
            return tm_formatta("<modulo %s>", v->nome ? v->nome : "");
        case V_BINARIO:
            return tm_formatta("<binario: %zu ottetti>", v->lunghezza_dati);
        case V_DATA:
        case V_ISTANTE: {
            /* memorizzate come testo ISO nel campo testo, mostrate all'italiana */
            if (v->testo && strlen(v->testo) >= 10) {
                int anno = atoi(v->testo);
                int mese = atoi(v->testo + 5);
                int giorno = atoi(v->testo + 8);
                if (v->tipo == V_ISTANTE && strlen(v->testo) >= 19) {
                    return tm_formatta("%02d/%02d/%04d %s", giorno, mese, anno, v->testo + 11);
                }
                return tm_formatta("%02d/%02d/%04d", giorno, mese, anno);
            }
            return tm_strdup(v->testo ? v->testo : "");
        }
        case V_DURATA: {
            double totale = v->reale;
            if (totale == 0) return tm_strdup("0 secondi");
            char *parti[5];
            int quante = 0;
            int negativo = totale < 0;
            if (negativo) totale = -totale;
            long long giorni = (long long)(totale / 86400);
            double resto = totale - (double)giorni * 86400;
            long long ore = (long long)(resto / 3600);
            resto -= (double)ore * 3600;
            long long minuti = (long long)(resto / 60);
            double secondi = resto - (double)minuti * 60;
            if (giorni) parti[quante++] = tm_formatta("%lld giorn%s", giorni, giorni == 1 ? "o" : "i");
            if (ore) parti[quante++] = tm_formatta("%lld or%s", ore, ore == 1 ? "a" : "e");
            if (minuti) parti[quante++] = tm_formatta("%lld minut%s", minuti, minuti == 1 ? "o" : "i");
            if (secondi > 0.000000001 || quante == 0) {
                double arrotondato = round(secondi);
                if (fabs(secondi - arrotondato) < 1e-9) {
                    long long s = (long long)arrotondato;
                    parti[quante++] = tm_formatta("%lld second%s", s, s == 1 ? "o" : "i");
                } else {
                    char buffer[64];
                    snprintf(buffer, sizeof(buffer), "%.3f", secondi);
                    char *punto = strchr(buffer, '.');
                    if (punto) {
                        char *fine = buffer + strlen(buffer) - 1;
                        while (fine > punto && *fine == '0') { *fine = '\0'; fine--; }
                        if (fine == punto) *fine = '\0';
                        *punto = ',';
                    }
                    parti[quante++] = tm_formatta("%s secondi", buffer);
                }
            }
            size_t lunghezza = 16;
            for (int i = 0; i < quante; i++) lunghezza += strlen(parti[i]) + 1;
            char *buffer = tm_alloc(lunghezza);
            buffer[0] = '\0';
            if (negativo) strcat(buffer, "-");
            for (int i = 0; i < quante; i++) {
                if (i) strcat(buffer, " ");
                strcat(buffer, parti[i]);
                free(parti[i]);
            }
            return buffer;
        }
    }
    return tm_strdup("nullo");
}

/* ============================================================================ uguaglianza */
int tm_valore_uguale(Valore *a, Valore *b) {
    if (a == b) return 1;
    if (a == NULL) a = tm_valore_nullo();
    if (b == NULL) b = tm_valore_nullo();
    int a_numero = a->tipo == V_INTERO || a->tipo == V_DECIMALE || a->tipo == V_REALE;
    int b_numero = b->tipo == V_INTERO || b->tipo == V_DECIMALE || b->tipo == V_REALE;
    if (a_numero && b_numero) {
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
        return tm_decimale_confronta(da, db) == 0;
    }
    if (a->tipo != b->tipo) return 0;
    switch (a->tipo) {
        case V_NULLO: return 1;
        case V_TESTO: return strcmp(a->testo, b->testo) == 0;
        case V_LOGICO: return a->logico == b->logico;
        case V_LISTA:
        case V_TUPLA:
            if (a->quanti_elementi != b->quanti_elementi) return 0;
            for (int i = 0; i < a->quanti_elementi; i++)
                if (!tm_valore_uguale(a->elementi[i], b->elementi[i])) return 0;
            return 1;
        case V_INSIEME:
            if (a->quanti_elementi != b->quanti_elementi) return 0;
            for (int i = 0; i < a->quanti_elementi; i++) {
                int trovato = 0;
                for (int j = 0; j < b->quanti_elementi; j++)
                    if (tm_valore_uguale(a->elementi[i], b->elementi[j])) {
                        trovato = 1;
                        break;
                    }
                if (!trovato) return 0;
            }
            return 1;
        case V_MAPPA:
            if (a->quante_voci != b->quante_voci) return 0;
            for (int i = 0; i < a->quante_voci; i++) {
                Valore *altro = tm_mappa_cerca(b, a->voci[i].chiave);
                if (altro == NULL || !tm_valore_uguale(a->voci[i].valore, altro)) return 0;
            }
            return 1;
        case V_INTERVALLO:
            return a->inizio == b->inizio && a->fine == b->fine && a->passo == b->passo;
        case V_STRUTTURA:
            if (strcmp(a->nome ? a->nome : "", b->nome ? b->nome : "") != 0) return 0;
            if (a->quante_voci != b->quante_voci) return 0;
            for (int i = 0; i < a->quante_voci; i++) {
                Valore *altro = tm_mappa_cerca(b, a->voci[i].chiave);
                if (altro == NULL || !tm_valore_uguale(a->voci[i].valore, altro)) return 0;
            }
            return 1;
        case V_ESITO:
            if (a->logico != b->logico) return 0;
            return tm_valore_uguale(a->valore_interno, b->valore_interno);
        case V_ERRORE:
            return strcmp(a->messaggio ? a->messaggio : "", b->messaggio ? b->messaggio : "") == 0 &&
                   strcmp(a->codice ? a->codice : "", b->codice ? b->codice : "") == 0;
        case V_DURATA:
            return fabs(a->reale - b->reale) < 1e-9;
        case V_BINARIO:
            return a->lunghezza_dati == b->lunghezza_dati &&
                   memcmp(a->dati, b->dati, a->lunghezza_dati) == 0;
        default:
            return 0;
    }
}

/* ============================================================================ confronto */
int tm_valore_confronta(Valore *a, Valore *b) {
    int a_numero = a && (a->tipo == V_INTERO || a->tipo == V_DECIMALE || a->tipo == V_REALE);
    int b_numero = b && (b->tipo == V_INTERO || b->tipo == V_DECIMALE || b->tipo == V_REALE);
    if (a_numero && b_numero) {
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
        return tm_decimale_confronta(da, db);
    }
    if (a && b && a->tipo == V_TESTO && b->tipo == V_TESTO) {
        int c = strcmp(a->testo, b->testo);
        return c < 0 ? -1 : (c > 0 ? 1 : 0);
    }
    if (a && b && a->tipo == V_DATA && b->tipo == V_DATA) {
        int c = strcmp(a->testo, b->testo);
        return c < 0 ? -1 : (c > 0 ? 1 : 0);
    }
    if (a && b && a->tipo == V_ISTANTE && b->tipo == V_ISTANTE) {
        int c = strcmp(a->testo, b->testo);
        return c < 0 ? -1 : (c > 0 ? 1 : 0);
    }
    if (a && b && a->tipo == V_DURATA && b->tipo == V_DURATA) {
        return a->reale < b->reale ? -1 : (a->reale > b->reale ? 1 : 0);
    }
    tm_errore_lancia_senza_posizione(
        "TR-0305", "Il confronto tra un valore di tipo %s e uno di tipo %s non è definito.",
        a ? tm_valore_tipo_nome(a) : "nullo", b ? tm_valore_tipo_nome(b) : "nullo");
    return 0;
}

/* ============================================================================ verità */
int tm_valore_verita(Valore *v, Posizione posizione) {
    if (v == NULL) return 0;
    switch (v->tipo) {
        case V_LOGICO: return v->logico;
        case V_NULLO: return 0;
        case V_INTERO: return v->intero != 0;
        case V_DECIMALE: return !tm_decimale_e_zero(v->decimale ? v->decimale : "0");
        case V_REALE: return v->reale != 0;
        case V_TESTO: return v->testo && v->testo[0] != '\0';
        case V_LISTA:
        case V_TUPLA:
        case V_INSIEME: return v->quanti_elementi > 0;
        case V_MAPPA:
        case V_STRUTTURA: return v->quante_voci > 0;
        case V_INTERVALLO: {
            long long distanza = v->fine - v->inizio;
            if (v->passo == 0) return 0;
            long long quanti = distanza / v->passo;
            return quanti > 0;
        }
        default: break;
    }
    tm_errore_lancia("TR-0307", posizione, "Usare un'espressione logica (confronto, «e», «o», «non»).",
                     "Il valore di tipo %s non può essere usato come condizione.",
                     tm_valore_tipo_nome(v));
    return 0;
}

/* ============================================================================ conversioni numeriche */
long long tm_valore_a_intero(Valore *v, Posizione posizione) {
    switch (v ? v->tipo : V_NULLO) {
        case V_INTERO: return v->intero;
        case V_DECIMALE: {
            char *troncato = tm_decimale_tronca(v->decimale ? v->decimale : "0");
            long long risultato = atoll(troncato);
            free(troncato);
            return risultato;
        }
        case V_REALE: return (long long)v->reale;
        default: break;
    }
    tm_errore_lancia("TR-0304", posizione, "Usare un valore intero, decimale o reale.",
                     "Il valore di tipo %s non è un numero.", tm_valore_tipo_nome(v));
    return 0;
}

double tm_valore_a_reale(Valore *v, Posizione posizione) {
    switch (v ? v->tipo : V_NULLO) {
        case V_INTERO: return (double)v->intero;
        case V_DECIMALE: return tm_decimale_a_reale(v->decimale ? v->decimale : "0");
        case V_REALE: return v->reale;
        default: break;
    }
    tm_errore_lancia("TR-0304", posizione, "Usare un valore intero, decimale o reale.",
                     "Il valore di tipo %s non è un numero.", tm_valore_tipo_nome(v));
    return 0;
}

/* ============================================================================ copia */
Valore *tm_valore_copia(Valore *v) {
    if (v == NULL) return tm_valore_nullo();
    switch (v->tipo) {
        case V_INTERO: return tm_valore_intero(v->intero);
        case V_DECIMALE: {
            Valore *copia = valore_base(V_DECIMALE);
            copia->decimale = tm_strdup(v->decimale);
            return copia;
        }
        case V_REALE: return tm_valore_reale(v->reale);
        case V_TESTO: return tm_valore_testo(v->testo);
        case V_LOGICO: return tm_valore_logico(v->logico);
        case V_NULLO: return tm_valore_nullo();
        default: break;
    }
    return tm_valore_trattieni(v);
}

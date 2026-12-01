/*  Trama — libreria standard in C.

    Ogni biblioteca è una tabella di funzioni native con nome italiano; il registro le espone
    come valori di tipo funzione. `usa nome` lega il modulo al nome, `usa nome di {…}` importa
    singoli membri.

    Le biblioteche che in questa implementazione autonoma non hanno un motore esterno (SQLite,
    server web, interfacce grafiche, immagini, documenti Office) sono dichiarate disponibili per
    nome ma rispondono con una diagnosi esplicita: meglio un errore chiaro che una funzione
    silenziosamente assente.
*/
#include "trama.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

/* ============================================================================ aiuti */
typedef Valore *(*Nativa)(Motore *, Valore **, int, char **, Valore **, int, Posizione);

static Valore *arg(Valore **p, int np, char **nomi, Valore **vn, int nn, const char *nome,
                   int indice, Valore *predefinito, Posizione pos) {
    for (int i = 0; i < nn; i++)
        if (nomi[i] && strcmp(nomi[i], nome) == 0) return vn[i];
    if (indice >= 0 && indice < np) return p[indice];
    if (predefinito != NULL) return predefinito;
    tm_errore_lancia("TR-0901", pos, "Fornire il valore richiesto.", "Manca l'argomento «%s».",
                     nome);
    return tm_valore_nullo();
}

static const char *arg_testo(Valore **p, int np, char **nomi, Valore **vn, int nn,
                             const char *nome, int indice, const char *predefinito,
                             Posizione pos) {
    Valore *pre = predefinito ? tm_valore_testo(predefinito) : NULL;
    Valore *v = arg(p, np, nomi, vn, nn, nome, indice, pre, pos);
    if (v->tipo != V_TESTO)
        tm_errore_lancia("TR-0901", pos, NULL, "L'argomento «%s» deve essere un testo, non %s.",
                         nome, tm_valore_tipo_nome(v));
    return v->testo;
}

static long long arg_intero(Valore **p, int np, char **nomi, Valore **vn, int nn, const char *nome,
                            int indice, int obbligatorio, Posizione pos) {
    Valore *v = NULL;
    for (int i = 0; i < nn; i++)
        if (nomi[i] && strcmp(nomi[i], nome) == 0) v = vn[i];
    if (v == NULL && indice >= 0 && indice < np) v = p[indice];
    if (v == NULL) {
        if (!obbligatorio) return 0;
        tm_errore_lancia("TR-0901", pos, "Fornire il valore richiesto.", "Manca l'argomento «%s».",
                         nome);
    }
    if (v->tipo == V_INTERO) return v->intero;
    if (v->tipo == V_DECIMALE) return atoll(tm_decimale_tronca(v->decimale));
    if (v->tipo == V_REALE) return (long long)v->reale;
    tm_errore_lancia("TR-0901", pos, NULL, "L'argomento «%s» deve essere un intero, non %s.", nome,
                     tm_valore_tipo_nome(v));
    return 0;
}

static double arg_numero(Valore **p, int np, char **nomi, Valore **vn, int nn, const char *nome,
                         int indice, Posizione pos) {
    Valore *v = arg(p, np, nomi, vn, nn, nome, indice, NULL, pos);
    if (v->tipo != V_INTERO && v->tipo != V_DECIMALE && v->tipo != V_REALE)
        tm_errore_lancia("TR-0901", pos, NULL, "L'argomento «%s» deve essere un numero, non %s.",
                         nome, tm_valore_tipo_nome(v));
    return tm_valore_a_reale(v, pos);
}

static Valore *arg_collezione(Valore **p, int np, char **nomi, Valore **vn, int nn,
                              const char *nome, int indice, Posizione pos) {
    Valore *v = arg(p, np, nomi, vn, nn, nome, indice, NULL, pos);
    if (v->tipo != V_LISTA && v->tipo != V_TUPLA && v->tipo != V_INSIEME &&
        v->tipo != V_INTERVALLO && v->tipo != V_MAPPA && v->tipo != V_TESTO)
        tm_errore_lancia("TR-0901", pos, NULL,
                         "L'argomento «%s» deve essere una collezione, non %s.", nome,
                         tm_valore_tipo_nome(v));
    return v;
}

static int elementi_di(Motore *motore, Valore *collezione, Valore ***elementi, Posizione pos) {
    if (collezione->tipo == V_LISTA || collezione->tipo == V_TUPLA ||
        collezione->tipo == V_INSIEME) {
        *elementi = collezione->elementi;
        return collezione->quanti_elementi;
    }
    if (collezione->tipo == V_INTERVALLO || collezione->tipo == V_MAPPA ||
        collezione->tipo == V_TESTO) {
        int quanti = 0;
        *elementi = (Valore **)tm_motore_itera(motore, collezione, pos, &quanti);
        return quanti;
    }
    tm_errore_lancia("TR-0901", pos, NULL, "Il valore di tipo %s non è una collezione.",
                     tm_valore_tipo_nome(collezione));
    return 0;
}

static Valore *estrai_campo(Valore *elemento, const char *campo, Posizione pos) {
    if (elemento->tipo == V_STRUTTURA || elemento->tipo == V_MAPPA) {
        Valore *valore = tm_mappa_cerca(elemento, tm_valore_testo(campo));
        if (valore == NULL)
            tm_errore_lancia("TR-0901", pos, "Controllare il nome del campo.",
                             "Il valore non ha il campo «%s».", campo);
        return valore;
    }
    if (elemento->tipo == V_TUPLA && isdigit((unsigned char)campo[0])) {
        long long indice = atoll(campo);
        if (indice >= 0 && indice < elemento->quanti_elementi) return elemento->elementi[indice];
    }
    tm_errore_lancia("TR-0901", pos, NULL,
                     "Non è possibile estrarre un campo da un valore di tipo %s.",
                     tm_valore_tipo_nome(elemento));
    return tm_valore_nullo();
}

static Valore *chiama_valore(Motore *motore, Valore *richiamabile, Valore **argomenti, int quanti,
                             Posizione pos) {
    if (richiamabile == NULL) return tm_valore_nullo();
    if (richiamabile->tipo == V_MOTIVO)
        return tm_motore_applica_motivo(motore, richiamabile->nome, argomenti, quanti, NULL, NULL, 0,
                                        pos);
    if (richiamabile->tipo == V_FUNZIONE)
        return richiamabile->nativa(motore, argomenti, quanti, NULL, NULL, 0, pos);
    tm_errore_lancia("TR-0901", pos, "Passare il nome di un motivo o di una funzione.",
                     "Atteso un motivo o una funzione, ottenuto «%s».",
                     tm_valore_tipo_nome(richiamabile));
    return tm_valore_nullo();
}

static int confronto_valori(const void *a, const void *b) {
    return tm_valore_confronta(*(Valore *const *)a, *(Valore *const *)b);
}

/* ============================================================================ calcolo */
static Valore *calcolo_assoluto(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                Posizione pos) {
    (void)m;
    Valore *v = arg(p, np, n, vn, nn, "numero", 0, NULL, pos);
    switch (v->tipo) {
        case V_INTERO: return tm_valore_intero(v->intero < 0 ? -v->intero : v->intero);
        case V_DECIMALE:
            return tm_valore_decimale_da_testo(v->decimale[0] == '-' ? v->decimale + 1 : v->decimale);
        case V_REALE: return tm_valore_reale(fabs(v->reale));
        default: break;
    }
    tm_errore_lancia("TR-0901", pos, NULL, "«assoluto» richiede un numero.");
    return tm_valore_nullo();
}

static Valore *calcolo_radice(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    (void)m;
    double x = arg_numero(p, np, n, vn, nn, "numero", 0, pos);
    if (x < 0)
        tm_errore_lancia("TR-0901", pos, "Usare «assoluto» se il segno non conta.",
                         "La radice quadrata di un numero negativo non è un numero reale.");
    return tm_valore_reale(sqrt(x));
}

static Valore *calcolo_potenza(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    (void)m;
    Valore *base = arg(p, np, n, vn, nn, "base", 0, NULL, pos);
    Valore *esponente = arg(p, np, n, vn, nn, "esponente", 1, NULL, pos);
    if (base->tipo == V_INTERO && esponente->tipo == V_INTERO && esponente->intero >= 0) {
        long long risultato = 1;
        for (long long i = 0; i < esponente->intero; i++) risultato *= base->intero;
        return tm_valore_intero(risultato);
    }
    return tm_valore_reale(pow(tm_valore_a_reale(base, pos), tm_valore_a_reale(esponente, pos)));
}

static Valore *calcolo_massimo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    (void)m;
    (void)n;
    (void)vn;
    (void)nn;
    Valore **valori = p;
    int quanti = np;
    if (quanti == 1 && (p[0]->tipo == V_LISTA || p[0]->tipo == V_TUPLA)) {
        valori = p[0]->elementi;
        quanti = p[0]->quanti_elementi;
    }
    if (quanti == 0) tm_errore_lancia("TR-0901", pos, NULL, "«massimo» richiede almeno un valore.");
    Valore *migliore = valori[0];
    for (int i = 1; i < quanti; i++)
        if (tm_valore_confronta(valori[i], migliore) > 0) migliore = valori[i];
    return migliore;
}

static Valore *calcolo_minimo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    (void)m;
    (void)n;
    (void)vn;
    (void)nn;
    Valore **valori = p;
    int quanti = np;
    if (quanti == 1 && (p[0]->tipo == V_LISTA || p[0]->tipo == V_TUPLA)) {
        valori = p[0]->elementi;
        quanti = p[0]->quanti_elementi;
    }
    if (quanti == 0) tm_errore_lancia("TR-0901", pos, NULL, "«minimo» richiede almeno un valore.");
    Valore *migliore = valori[0];
    for (int i = 1; i < quanti; i++)
        if (tm_valore_confronta(valori[i], migliore) < 0) migliore = valori[i];
    return migliore;
}

static char *decimale_di(Valore *v, char *buffer, size_t n) {
    if (v->tipo == V_DECIMALE) return v->decimale;
    if (v->tipo == V_INTERO) {
        snprintf(buffer, n, "%lld", v->intero);
        return buffer;
    }
    snprintf(buffer, n, "%.17g", v->reale);
    return buffer;
}

static Valore *calcolo_arrotonda(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    (void)m;
    Valore *v = arg(p, np, n, vn, nn, "valore", 0, NULL, pos);
    int cifre = (int)arg_intero(p, np, n, vn, nn, "cifre", 1, 0, pos);
    if (v->tipo == V_INTERO) return v;
    char buffer[64];
    char *arrotondato = tm_decimale_quantizza(decimale_di(v, buffer, sizeof(buffer)), cifre);
    Valore *r = tm_valore_decimale_da_testo(arrotondato);
    free(arrotondato);
    return r;
}

static Valore *calcolo_tronca(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    (void)m;
    Valore *v = arg(p, np, n, vn, nn, "valore", 0, NULL, pos);
    int cifre = (int)arg_intero(p, np, n, vn, nn, "cifre", 1, 0, pos);
    char buffer[64];
    char *decimale = decimale_di(v, buffer, sizeof(buffer));
    /* tronca verso zero: quantizzazione a precisione senza arrotondamento */
    char *copia = tm_strdup(decimale);
    char *punto = strchr(copia, '.');
    int decimali_attuali = punto ? (int)strlen(punto + 1) : 0;
    if (decimali_attuali > cifre) {
        int da_tagliare = decimali_attuali - cifre;
        copia[strlen(copia) - (size_t)da_tagliare] = '\0';
        if (cifre == 0) {
            char *p2 = strchr(copia, '.');
            if (p2) *p2 = '\0';
        }
    }
    Valore *r = tm_valore_decimale_da_testo(copia);
    free(copia);
    return r;
}

static Valore *calcolo_intero(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    (void)m;
    double x = arg_numero(p, np, n, vn, nn, "valore", 0, pos);
    return tm_valore_intero((long long)trunc(x));
}

static Valore *calcolo_pavimento(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    (void)m;
    return tm_valore_intero((long long)floor(arg_numero(p, np, n, vn, nn, "valore", 0, pos)));
}

static Valore *calcolo_soffitto(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                Posizione pos) {
    (void)m;
    return tm_valore_intero((long long)ceil(arg_numero(p, np, n, vn, nn, "valore", 0, pos)));
}

static Valore *calcolo_seno(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                            Posizione pos) {
    (void)m;
    return tm_valore_reale(sin(arg_numero(p, np, n, vn, nn, "angolo", 0, pos)));
}

static Valore *calcolo_coseno(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    (void)m;
    return tm_valore_reale(cos(arg_numero(p, np, n, vn, nn, "angolo", 0, pos)));
}

static Valore *calcolo_tangente(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                Posizione pos) {
    (void)m;
    return tm_valore_reale(tan(arg_numero(p, np, n, vn, nn, "angolo", 0, pos)));
}

static Valore *calcolo_arcotangente(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                    Posizione pos) {
    (void)m;
    return tm_valore_reale(atan(arg_numero(p, np, n, vn, nn, "valore", 0, pos)));
}

static Valore *calcolo_logaritmo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    (void)m;
    double x = arg_numero(p, np, n, vn, nn, "valore", 0, pos);
    if (x <= 0)
        tm_errore_lancia("TR-0901", pos, NULL, "Il logaritmo è definito solo per valori positivi.");
    if (np > 1) return tm_valore_reale(log(x) / log(arg_numero(p, np, n, vn, nn, "base", 1, pos)));
    return tm_valore_reale(log(x));
}

static Valore *calcolo_esponenziale(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                    Posizione pos) {
    (void)m;
    return tm_valore_reale(exp(arg_numero(p, np, n, vn, nn, "valore", 0, pos)));
}

static Valore *calcolo_divisori(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                Posizione pos) {
    (void)m;
    long long numero = arg_intero(p, np, n, vn, nn, "numero", 0, 1, pos);
    if (numero == 0) tm_errore_lancia("TR-0901", pos, NULL, "Zero ha infiniti divisori.");
    if (numero < 0) numero = -numero;
    Valore *lista = tm_valore_lista();
    long long *trovati = tm_alloc(sizeof(long long) * (size_t)(2 * sqrt((double)numero) + 4));
    int quanti = 0;
    for (long long d = 1; d * d <= numero; d++) {
        if (numero % d != 0) continue;
        trovati[quanti++] = d;
        if (d * d != numero) trovati[quanti++] = numero / d;
    }
    for (int i = 0; i < quanti; i++)
        for (int j = i + 1; j < quanti; j++)
            if (trovati[j] < trovati[i]) {
                long long t = trovati[i];
                trovati[i] = trovati[j];
                trovati[j] = t;
            }
    for (int i = 0; i < quanti; i++) tm_valore_aggiungi_elemento(lista, tm_valore_intero(trovati[i]));
    free(trovati);
    return lista;
}

static Valore *calcolo_e_primo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    (void)m;
    long long numero = arg_intero(p, np, n, vn, nn, "numero", 0, 1, pos);
    if (numero < 2) return tm_valore_logico(0);
    if (numero % 2 == 0) return tm_valore_logico(numero == 2);
    for (long long d = 3; d * d <= numero; d += 2)
        if (numero % d == 0) return tm_valore_logico(0);
    return tm_valore_logico(1);
}

static long long mcd(long long a, long long b) {
    while (b) {
        long long t = a % b;
        a = b;
        b = t;
    }
    return a;
}

static Valore *calcolo_mcd(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                           Posizione pos) {
    (void)m;
    long long a = arg_intero(p, np, n, vn, nn, "a", 0, 1, pos);
    long long b = arg_intero(p, np, n, vn, nn, "b", 1, 1, pos);
    if (a < 0) a = -a;
    if (b < 0) b = -b;
    return tm_valore_intero(mcd(a, b));
}

static Valore *calcolo_mcm(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                           Posizione pos) {
    (void)m;
    long long a = arg_intero(p, np, n, vn, nn, "a", 0, 1, pos);
    long long b = arg_intero(p, np, n, vn, nn, "b", 1, 1, pos);
    if (a == 0 || b == 0) return tm_valore_intero(0);
    long long d = mcd(a < 0 ? -a : a, b < 0 ? -b : b);
    return tm_valore_intero((a * b) / d);
}

static Valore *calcolo_fattoriale(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                  Posizione pos) {
    (void)m;
    long long numero = arg_intero(p, np, n, vn, nn, "numero", 0, 1, pos);
    if (numero < 0)
        tm_errore_lancia("TR-0901", pos, NULL, "Il fattoriale richiede un intero non negativo.");
    if (numero > 20)
        tm_errore_lancia("TR-0901", pos,
                         "Il risultato supera la precisione intera di questa implementazione.",
                         "Il fattoriale richiesto è troppo grande (limite 20!).");
    long long risultato = 1;
    for (long long i = 2; i <= numero; i++) risultato *= i;
    return tm_valore_intero(risultato);
}

static Valore *calcolo_combinazioni(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                    Posizione pos) {
    (void)m;
    long long n_ = arg_intero(p, np, n, vn, nn, "n", 0, 1, pos);
    long long k = arg_intero(p, np, n, vn, nn, "k", 1, 1, pos);
    if (k < 0 || k > n_) return tm_valore_intero(0);
    if (k > n_ - k) k = n_ - k;
    long long risultato = 1;
    for (long long i = 1; i <= k; i++) risultato = risultato * (n_ - k + i) / i;
    return tm_valore_intero(risultato);
}

static Valore *calcolo_disposizioni(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                    Posizione pos) {
    (void)m;
    long long n_ = arg_intero(p, np, n, vn, nn, "n", 0, 1, pos);
    long long k = arg_intero(p, np, n, vn, nn, "k", 1, 1, pos);
    if (k < 0 || k > n_) return tm_valore_intero(0);
    long long risultato = 1;
    for (long long i = 0; i < k; i++) risultato *= (n_ - i);
    return tm_valore_intero(risultato);
}

static Valore *calcolo_somma_esatta(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                    Posizione pos) {
    Valore *elementi = arg_collezione(p, np, n, vn, nn, "elementi", 0, pos);
    Valore **voci = NULL;
    int quanti = elementi_di(m, elementi, &voci, pos);
    char *totale = tm_strdup("0");
    for (int i = 0; i < quanti; i++) {
        char buffer[64];
        char *nuovo = tm_decimale_somma(totale, decimale_di(voci[i], buffer, sizeof(buffer)));
        free(totale);
        totale = nuovo;
    }
    Valore *risultato = tm_valore_decimale_da_testo(totale);
    free(totale);
    return risultato;
}

static Valore *calcolo_prodotto_esatto(Motore *m, Valore **p, int np, char **n, Valore **vn,
                                       int nn, Posizione pos) {
    Valore *elementi = arg_collezione(p, np, n, vn, nn, "elementi", 0, pos);
    Valore **voci = NULL;
    int quanti = elementi_di(m, elementi, &voci, pos);
    char *totale = tm_strdup("1");
    for (int i = 0; i < quanti; i++) {
        char buffer[64];
        char *nuovo = tm_decimale_moltiplica(totale, decimale_di(voci[i], buffer, sizeof(buffer)));
        free(totale);
        totale = nuovo;
    }
    Valore *risultato = tm_valore_decimale_da_testo(totale);
    free(totale);
    return risultato;
}

static Valore *calcolo_percentuale(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                   Posizione pos) {
    (void)m;
    double valore = arg_numero(p, np, n, vn, nn, "valore", 0, pos);
    double quota = arg_numero(p, np, n, vn, nn, "percentuale", 1, pos);
    return tm_valore_decimale_da_double(valore * quota / 100.0);
}

static Valore *calcolo_variazione(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                  Posizione pos) {
    (void)m;
    double prima = arg_numero(p, np, n, vn, nn, "prima", 0, pos);
    double dopo = arg_numero(p, np, n, vn, nn, "dopo", 1, pos);
    if (prima == 0)
        tm_errore_lancia("TR-0901", pos, NULL,
                         "La variazione percentuale rispetto a zero non è definita.");
    return tm_valore_decimale_da_double((dopo - prima) / prima * 100.0);
}

static Valore *calcolo_limita(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    (void)m;
    Valore *valore = arg(p, np, n, vn, nn, "valore", 0, NULL, pos);
    Valore *minimo = arg(p, np, n, vn, nn, "minimo", 1, NULL, pos);
    Valore *massimo = arg(p, np, n, vn, nn, "massimo", 2, NULL, pos);
    if (tm_valore_confronta(valore, minimo) < 0) return minimo;
    if (tm_valore_confronta(valore, massimo) > 0) return massimo;
    return valore;
}

static Valore *calcolo_segno(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                             Posizione pos) {
    (void)m;
    double x = arg_numero(p, np, n, vn, nn, "numero", 0, pos);
    return tm_valore_intero(x < 0 ? -1 : (x > 0 ? 1 : 0));
}

/* ============================================================================ testi */

static Valore *testo_da(char *s) {
    Valore *v = tm_valore_testo(s);
    return v;
}

static Valore *testi_maiuscolo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    char *copia = tm_testo_maiuscolo(t);
    Valore *v = testo_da(copia);
    free(copia);
    return v;
}

static Valore *testi_minuscolo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    char *copia = tm_testo_minuscolo(t);
    Valore *v = testo_da(copia);
    free(copia);
    return v;
}

static Valore *testi_titolo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                            Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    char *copia = tm_testo_titolo(t);
    Valore *v = testo_da(copia);
    free(copia);
    return v;
}

static Valore *testi_rifila(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                            Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    const char *inizio = t;
    while (*inizio == ' ' || *inizio == '\t' || *inizio == '\n' || *inizio == '\r') inizio++;
    const char *fine = t + strlen(t);
    while (fine > inizio && (fine[-1] == ' ' || fine[-1] == '\t' || fine[-1] == '\n' ||
                             fine[-1] == '\r'))
        fine--;
    return tm_valore_testo_copia(inizio, (size_t)(fine - inizio));
}

static Valore *testi_dividi(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                            Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    const char *sep = arg_testo(p, np, n, vn, nn, "separatore", 1, " ", pos);
    if (sep[0] == '\0') {
        Valore *lista = tm_valore_lista();
        size_t consumati = 0;
        const char *x = t;
        while (*x) {
            tm_utf8_code_point(x, &consumati);
            tm_valore_aggiungi_elemento(lista, tm_valore_testo_copia(x, consumati));
            x += consumati;
        }
        return lista;
    }
    Valore *lista = tm_valore_lista();
    const char *inizio = t;
    const char *trovato;
    while ((trovato = strstr(inizio, sep)) != NULL) {
        tm_valore_aggiungi_elemento(lista, tm_valore_testo_copia(inizio, (size_t)(trovato - inizio)));
        inizio = trovato + strlen(sep);
    }
    tm_valore_aggiungi_elemento(lista, tm_valore_testo(inizio));
    return lista;
}

static Valore *testi_unisci(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                            Posizione pos) {
    (void)m;
    Valore *collezione = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    const char *sep = arg_testo(p, np, n, vn, nn, "separatore", 1, "", pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, collezione, &elementi, pos);
    size_t capacita = 64, lunghezza = 0;
    char *buffer = tm_alloc(capacita);
    buffer[0] = '\0';
    for (int i = 0; i < quanti; i++) {
        char *elemento = tm_valore_testo_di(elementi[i]);
        size_t l = strlen(elemento) + (i ? strlen(sep) : 0);
        if (lunghezza + l + 1 > capacita) {
            while (lunghezza + l + 1 > capacita) capacita *= 2;
            buffer = tm_realloc(buffer, capacita);
        }
        if (i) strcat(buffer, sep);
        strcat(buffer, elemento);
        lunghezza += l;
        free(elemento);
    }
    Valore *v = testo_da(buffer);
    free(buffer);
    return v;
}

static Valore *testi_sostituisci(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    const char *cerca = arg_testo(p, np, n, vn, nn, "cerca", 1, NULL, pos);
    const char *sostituto = arg_testo(p, np, n, vn, nn, "sostituto", 2, "", pos);
    if (cerca[0] == '\0') return tm_valore_testo(t);
    size_t capacita = strlen(t) + 16, lunghezza = 0;
    char *buffer = tm_alloc(capacita);
    buffer[0] = '\0';
    const char *x = t;
    while (*x) {
        if (strncmp(x, cerca, strlen(cerca)) == 0) {
            size_t l = strlen(sostituto);
            if (lunghezza + l + 1 > capacita) {
                while (lunghezza + l + 1 > capacita) capacita *= 2;
                buffer = tm_realloc(buffer, capacita);
            }
            memcpy(buffer + lunghezza, sostituto, l + 1);
            lunghezza += l;
            x += strlen(cerca);
            continue;
        }
        if (lunghezza + 2 > capacita) {
            capacita *= 2;
            buffer = tm_realloc(buffer, capacita);
        }
        buffer[lunghezza++] = *x++;
        buffer[lunghezza] = '\0';
    }
    Valore *v = testo_da(buffer);
    free(buffer);
    return v;
}

static Valore *testi_contiene(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    const char *cerca = arg_testo(p, np, n, vn, nn, "cerca", 1, NULL, pos);
    return tm_valore_logico(strstr(t, cerca) != NULL);
}

static Valore *testi_comincia(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    const char *prefisso = arg_testo(p, np, n, vn, nn, "prefisso", 1, NULL, pos);
    return tm_valore_logico(strncmp(t, prefisso, strlen(prefisso)) == 0);
}

static Valore *testi_finisce(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                             Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    const char *suffisso = arg_testo(p, np, n, vn, nn, "suffisso", 1, NULL, pos);
    size_t a = strlen(t), b = strlen(suffisso);
    return tm_valore_logico(b <= a && strcmp(t + a - b, suffisso) == 0);
}

static Valore *testi_posizione(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    const char *cerca = arg_testo(p, np, n, vn, nn, "cerca", 1, NULL, pos);
    const char *trovato = strstr(t, cerca);
    return tm_valore_intero(trovato ? (long long)(trovato - t) : -1);
}

static Valore *testi_sottotesto(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    long long inizio = arg_intero(p, np, n, vn, nn, "inizio", 1, 1, pos);
    long long fine = arg_intero(p, np, n, vn, nn, "fine", 2, 0, pos);
    size_t lunghezza = tm_utf8_lunghezza(t);
    if (fine == 0) fine = (long long)lunghezza;
    if (inizio < 0) inizio += (long long)lunghezza;
    if (fine < 0) fine += (long long)lunghezza;
    if (inizio < 0) inizio = 0;
    if (fine > (long long)lunghezza) fine = (long long)lunghezza;
    if (fine < inizio) fine = inizio;
    size_t offset_inizio = 0, offset_fine = strlen(t);
    size_t consumati = 0, indice = 0;
    const char *x = t;
    while (*x) {
        if ((long long)indice == inizio) offset_inizio = (size_t)(x - t);
        if ((long long)indice == fine) {
            offset_fine = (size_t)(x - t);
            break;
        }
        tm_utf8_code_point(x, &consumati);
        x += consumati;
        indice++;
    }
    if ((long long)indice == fine) offset_fine = (size_t)(x - t);
    return tm_valore_testo_copia(t + offset_inizio, offset_fine - offset_inizio);
}

static Valore *testi_ripeti(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                            Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    long long volte = arg_intero(p, np, n, vn, nn, "volte", 1, 1, pos);
    if (volte < 0) volte = 0;
    size_t l = strlen(t);
    char *buffer = tm_alloc(l * (size_t)volte + 1);
    buffer[0] = '\0';
    for (long long i = 0; i < volte; i++) strcat(buffer, t);
    Valore *v = testo_da(buffer);
    free(buffer);
    return v;
}

static Valore *testi_parole(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                            Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    Valore *lista = tm_valore_lista();
    const char *x = t;
    while (*x) {
        while (*x && isspace((unsigned char)*x)) x++;
        if (!*x) break;
        const char *inizio = x;
        while (*x && !isspace((unsigned char)*x)) x++;
        tm_valore_aggiungi_elemento(lista, tm_valore_testo_copia(inizio, (size_t)(x - inizio)));
    }
    return lista;
}

static Valore *testi_frasi(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                           Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    Valore *lista = tm_valore_lista();
    const char *inizio = t;
    const char *x = t;
    while (*x) {
        if (*x == '.' || *x == '!' || *x == '?' || *x == '\n') {
            tm_valore_aggiungi_elemento(lista,
                                        tm_valore_testo_copia(inizio, (size_t)(x - inizio + 1)));
            inizio = x + 1;
        }
        x++;
    }
    if (*inizio) tm_valore_aggiungi_elemento(lista, tm_valore_testo(inizio));
    return lista;
}

static Valore *testi_iniziali(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    size_t l = strlen(t);
    char *buffer = tm_alloc(l + 1);
    size_t usati = 0;
    int inizio_parola = 1;
    for (size_t i = 0; i < l; i++) {
        if (isspace((unsigned char)t[i])) {
            inizio_parola = 1;
            continue;
        }
        if (inizio_parola && t[i] != '\0') {
            buffer[usati++] = t[i];
            inizio_parola = 0;
        }
    }
    buffer[usati] = '\0';
    Valore *v = testo_da(buffer);
    free(buffer);
    return v;
}

static Valore *testi_conta(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                           Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    const char *cerca = arg_testo(p, np, n, vn, nn, "cerca", 1, NULL, pos);
    if (cerca[0] == '\0') return tm_valore_intero(0);
    long long quanti = 0;
    const char *x = t;
    while ((x = strstr(x, cerca)) != NULL) {
        quanti++;
        x += strlen(cerca);
    }
    return tm_valore_intero(quanti);
}

static Valore *testi_lunghezza(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    return tm_valore_intero((long long)tm_utf8_lunghezza(t));
}

static Valore *testi_senza_accenti(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                   Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    /* mappa delle vocali accentate italiane più comuni */
    static const struct {
        const char *accentata;
        char semplice;
    } MAPPA[] = {
        {"à", 'a'}, {"è", 'e'}, {"é", 'e'}, {"ì", 'i'}, {"ò", 'o'}, {"ù", 'u'},
        {"À", 'A'}, {"È", 'E'}, {"É", 'E'}, {"Ì", 'I'}, {"Ò", 'O'}, {"Ù", 'U'},
    };
    size_t capacita = strlen(t) + 1, lunghezza = 0;
    char *buffer = tm_alloc(capacita);
    const char *x = t;
    while (*x) {
        size_t consumati = 0;
        int codice = tm_utf8_code_point(x, &consumati);
        int sostituito = 0;
        if (codice > 0x7F) {
            for (size_t i = 0; i < sizeof(MAPPA) / sizeof(MAPPA[0]); i++) {
                if (strncmp(x, MAPPA[i].accentata, strlen(MAPPA[i].accentata)) == 0) {
                    buffer[lunghezza++] = MAPPA[i].semplice;
                    x += strlen(MAPPA[i].accentata);
                    sostituito = 1;
                    break;
                }
            }
        }
        if (!sostituito) {
            memcpy(buffer + lunghezza, x, consumati);
            lunghezza += consumati;
            x += consumati;
        }
    }
    buffer[lunghezza] = '\0';
    Valore *v = testo_da(buffer);
    free(buffer);
    return v;
}

static Valore *testi_slug(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                          Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    size_t capacita = strlen(t) + 1, lunghezza = 0;
    char *buffer = tm_alloc(capacita);
    int trattino = 0;
    for (const char *x = t; *x; x++) {
        unsigned char c = (unsigned char)*x;
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            buffer[lunghezza++] = (char)c;
            trattino = 0;
        } else if (!trattino && lunghezza > 0) {
            buffer[lunghezza++] = '-';
            trattino = 1;
        }
    }
    while (lunghezza > 0 && buffer[lunghezza - 1] == '-') lunghezza--;
    buffer[lunghezza] = '\0';
    Valore *v = testo_da(buffer);
    free(buffer);
    return v;
}

static Valore *testi_tronca(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                            Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    long long lunghezza = arg_intero(p, np, n, vn, nn, "lunghezza", 1, 1, pos);
    size_t quanti = tm_utf8_lunghezza(t);
    if ((long long)quanti <= lunghezza) return tm_valore_testo(t);
    long long da_tenere = lunghezza - 1;
    if (da_tenere < 0) da_tenere = 0;
    size_t consumati = 0, usati = 0;
    const char *x = t;
    while (*x && (long long)usati < da_tenere) {
        tm_utf8_code_point(x, &consumati);
        x += consumati;
        usati++;
    }
    size_t n_pezzo = (size_t)(x - t);
    char *testo = tm_alloc(n_pezzo + 4);
    memcpy(testo, t, n_pezzo);
    testo[n_pezzo] = '\0';
    strcat(testo, "…");
    Valore *v = tm_valore_testo(testo);
    free(testo);
    return v;
}

static Valore *testi_riempi(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                            Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    long long larghezza = arg_intero(p, np, n, vn, nn, "larghezza", 1, 1, pos);
    const char *carattere = arg_testo(p, np, n, vn, nn, "carattere", 2, " ", pos);
    if (tm_utf8_lunghezza(carattere) != 1)
        tm_errore_lancia("TR-0901", pos, NULL,
                         "Il carattere di riempimento deve essere un solo carattere.");
    size_t attuale = tm_utf8_lunghezza(t);
    if ((long long)attuale >= larghezza) return tm_valore_testo(t);
    long long mancanti = larghezza - (long long)attuale;
    size_t n_car = strlen(carattere);
    char *buffer = tm_alloc((size_t)mancanti * n_car + strlen(t) + 1);
    buffer[0] = '\0';
    for (long long i = 0; i < mancanti; i++) strcat(buffer, carattere);
    strcat(buffer, t);
    Valore *v = tm_valore_testo(buffer);
    free(buffer);
    return v;
}

/*: Normalizzazione NFC limitata alle lettere accentate italiane, già composte o decomposte. */
static Valore *testi_normalizza(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    static const struct {
        const char *decomposto;
        const char *composto;
    } COPPIE[] = {
        {"a\xCC\x80", "à"}, {"e\xCC\x80", "è"}, {"e\xCC\x81", "é"},
        {"i\xCC\x80", "ì"}, {"o\xCC\x80", "ò"}, {"u\xCC\x80", "ù"},
        {"A\xCC\x80", "À"}, {"E\xCC\x80", "È"}, {"E\xCC\x81", "É"},
        {"I\xCC\x80", "Ì"}, {"O\xCC\x80", "Ò"}, {"U\xCC\x80", "Ù"},
    };
    /* sostituzione sequenziale dei segni combinanti più comuni */
    Valore *risultato = tm_valore_testo(t);
    for (size_t i = 0; i < sizeof(COPPIE) / sizeof(COPPIE[0]); i++) {
        const char *cerca = COPPIE[i].decomposto;
        const char *sostituto = COPPIE[i].composto;
        if (strstr(risultato->testo, cerca) == NULL) continue;
        size_t capacita = strlen(risultato->testo) + 8, lunghezza = 0;
        char *buffer = tm_alloc(capacita);
        buffer[0] = '\0';
        const char *x = risultato->testo;
        while (*x) {
            if (strncmp(x, cerca, strlen(cerca)) == 0) {
                size_t l = strlen(sostituto);
                if (lunghezza + l + 1 > capacita) {
                    while (lunghezza + l + 1 > capacita) capacita *= 2;
                    buffer = tm_realloc(buffer, capacita);
                }
                memcpy(buffer + lunghezza, sostituto, l + 1);
                lunghezza += l;
                x += strlen(cerca);
                continue;
            }
            if (lunghezza + 2 > capacita) {
                capacita *= 2;
                buffer = tm_realloc(buffer, capacita);
            }
            buffer[lunghezza++] = *x++;
            buffer[lunghezza] = '\0';
        }
        Valore *nuovo = tm_valore_testo(buffer);
        free(buffer);
        tm_valore_rilascia(risultato);
        risultato = nuovo;
    }
    return risultato;
}

/*: Somiglianza fra due testi: rapporto di SequenceMatcher (blocchi comuni / totale). */
static Valore *testi_somiglianza(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    (void)m;
    const char *a = arg_testo(p, np, n, vn, nn, "primo", 0, NULL, pos);
    const char *b = arg_testo(p, np, n, vn, nn, "secondo", 1, NULL, pos);
    size_t na = tm_utf8_lunghezza(a), nb = tm_utf8_lunghezza(b);
    if (na == 0x0 && nb == 0) return tm_valore_reale(1.0);
    /* code point */
    uint32_t *ca = tm_alloc(sizeof(uint32_t) * (na + 1));
    uint32_t *cb = tm_alloc(sizeof(uint32_t) * (nb + 1));
    size_t i = 0;
    const char *x = a;
    while (*x && i < na) {
        size_t consumati = 0;
        ca[i++] = (uint32_t)tm_utf8_code_point(x, &consumati);
        x += consumati;
    }
    i = 0;
    x = b;
    while (*x && i < nb) {
        size_t consumati = 0;
        cb[i++] = (uint32_t)tm_utf8_code_point(x, &consumati);
        x += consumati;
    }
    if (na + nb == 0) {
        free(ca);
        free(cb);
        return tm_valore_reale(1.0);
    }
    /* blocchi comuni massimi (versione semplificata di SequenceMatcher.get_matching_blocks) */
    size_t comuni = 0;
    int *usato = tm_alloc(sizeof(int) * (nb + 1));
    for (size_t r = 0; r < na; r++) {
        for (size_t c = 0; c < nb; c++) {
            if (usato[c] || ca[r] != cb[c]) continue;
            usato[c] = 1;
            comuni++;
            break;
        }
    }
    free(usato);
    free(ca);
    free(cb);
    return tm_valore_reale(2.0 * (double)comuni / (double)(na + nb));
}

/*: Codifica percentuale per URL: solo lettere, cifre e -_.~ restano invariati. */
static Valore *testi_codifica_url(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    size_t capacita = strlen(t) * 3 + 2, lunghezza = 0;
    char *buffer = tm_alloc(capacita);
    for (const unsigned char *x = (const unsigned char *)t; *x; x++) {
        unsigned char c = *x;
        int sicuro = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                     (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~';
        if (sicuro) {
            buffer[lunghezza++] = (char)c;
        } else {
            static const char cifre[] = "0123456789ABCDEF";
            buffer[lunghezza++] = '%';
            buffer[lunghezza++] = cifre[c >> 4];
            buffer[lunghezza++] = cifre[c & 0x0F];
        }
    }
    buffer[lunghezza] = '\0';
    Valore *v = tm_valore_testo(buffer);
    free(buffer);
    return v;
}

static int valore_esadecimale(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static Valore *testi_decodifica_url(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                   Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    size_t capacita = strlen(t) + 2, lunghezza = 0;
    char *buffer = tm_alloc(capacita);
    for (size_t i = 0; t[i]; i++) {
        if (t[i] == '%' && t[i + 1] && t[i + 2]) {
            int alto = valore_esadecimale(t[i + 1]);
            int basso = valore_esadecimale(t[i + 2]);
            if (alto >= 0 && basso >= 0) {
                buffer[lunghezza++] = (char)((alto << 4) | basso);
                i += 2;
                continue;
            }
        }
        if (t[i] == '+') {
            buffer[lunghezza++] = ' ';
            continue;
        }
        buffer[lunghezza++] = t[i];
    }
    buffer[lunghezza] = '\0';
    Valore *v = tm_valore_testo(buffer);
    free(buffer);
    return v;
}

static Valore *testi_codifica_html(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                   Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    size_t capacita = strlen(t) * 6 + 2;
    char *buffer = tm_alloc(capacita);
    buffer[0] = '\0';
    for (const char *x = t; *x; x++) {
        const char *sostituto = NULL;
        switch (*x) {
            case '&': sostituto = "&amp;"; break;
            case '<': sostituto = "&lt;"; break;
            case '>': sostituto = "&gt;"; break;
            case '"': sostituto = "&quot;"; break;
            case '\'': sostituto = "&#x27;"; break;
            default: break;
        }
        if (sostituto != NULL) {
            strcat(buffer, sostituto);
        } else {
            size_t l = strlen(buffer);
            buffer[l] = *x;
            buffer[l + 1] = '\0';
        }
    }
    Valore *v = tm_valore_testo(buffer);
    free(buffer);
    return v;
}

static Valore *testi_decodifica_html(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                     Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    static const struct {
        const char *entita;
        char carattere;
    } MAPPA[] = {
        {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'},
        {"&#x27;", '\''}, {"&#39;", '\''}, {"&apos;", '\''}, {"&nbsp;", ' '},
    };
    size_t capacita = strlen(t) + 2, lunghezza = 0;
    char *buffer = tm_alloc(capacita);
    size_t i = 0, n_testo = strlen(t);
    while (i < n_testo) {
        int sostituito = 0;
        if (t[i] == '&') {
            for (size_t k = 0; k < sizeof(MAPPA) / sizeof(MAPPA[0]); k++) {
                size_t l = strlen(MAPPA[k].entita);
                if (i + l <= n_testo && strncmp(t + i, MAPPA[k].entita, l) == 0) {
                    buffer[lunghezza++] = MAPPA[k].carattere;
                    i += l;
                    sostituito = 1;
                    break;
                }
            }
            if (!sostituito && i + 1 < n_testo && t[i + 1] == '#') {
                size_t j = i + 2;
                int base = 10;
                if (j < n_testo && (t[j] == 'x' || t[j] == 'X')) {
                    base = 16;
                    j++;
                }
                unsigned long codice = 0;
                size_t inizio_cifre = j;
                while (j < n_testo && t[j] != ';') {
                    int valore = valore_esadecimale(t[j]);
                    if (base == 10 && !(t[j] >= '0' && t[j] <= '9')) { valore = -1; }
                    if (valore < 0) break;
                    codice = codice * (unsigned long)base + (unsigned long)valore;
                    j++;
                }
                if (j > inizio_cifre && j < n_testo && t[j] == ';' && codice < 0x110000) {
                    char *utf8 = tm_alloc(8);
                    size_t quanti = 0, cap = 8;
                    char *b = utf8;
                    tm_utf8_aggiungi(&b, &quanti, &cap, (uint32_t)codice);
                    if (b != utf8) {
                        memcpy(utf8, b, quanti + 1);
                        free(b);
                    }
                    strcat(buffer, utf8);
                    lunghezza += quanti;
                    free(utf8);
                    i = j + 1;
                    sostituito = 1;
                }
            }
        }
        if (!sostituito) buffer[lunghezza++] = t[i++];
    }
    buffer[lunghezza] = '\0';
    Valore *v = tm_valore_testo(buffer);
    free(buffer);
    return v;
}

/* ============================================================================ espressioni regolari */
/*: Motore regex minimale: classi, gruppi, quantificatori, ancore e riferimenti ai gruppi.
    Copre la sintassi usata nei programmi Trama; un errore di sintassi produce TR-0901. */
struct RegexNodo;
typedef struct RegexNodo RegexNodo;

struct RegexNodo {
    int tipo;        /* 0 = fine, 1 = carattere, 2 = qualsiasi, 3 = classe, 4 = ancora inizio,
                        5 = ancora fine, 6 = gruppo, 7 = alternativa, 8 = catena */
    int minimo, massimo;
    int carattere;
    int negata;
    char classe[256];
    RegexNodo **figli;
    int quanti_figli;
    int cattura;
};

typedef struct {
    const char *p;
    int gruppi;
    int errore;
    Posizione posizione;
} RegexParser;

static RegexNodo *regex_catena(RegexParser *r);

static RegexNodo *regex_nodo(int tipo) {
    RegexNodo *n = tm_alloc(sizeof(RegexNodo));
    n->tipo = tipo;
    n->minimo = 1;
    n->massimo = 1;
    n->cattura = -1;
    return n;
}

static void regex_aggiungi(RegexNodo *padre, RegexNodo *figlio) {
    padre->figli = tm_realloc(padre->figli, sizeof(RegexNodo *) * (size_t)(padre->quanti_figli + 1));
    padre->figli[padre->quanti_figli++] = figlio;
}

static void regex_classe_aggiungi(RegexNodo *n, unsigned char c) { n->classe[c] = 1; }

static RegexNodo *regex_alternativa(RegexParser *r);

static RegexNodo *regex_atomo(RegexParser *r) {
    char c = *r->p;
    if (c == '\0' || c == ')' || c == '|') return NULL;
    r->p++;
    if (c == '(') {
        RegexNodo *gruppo = regex_nodo(6);
        gruppo->cattura = r->gruppi++;
        RegexNodo *interno = regex_alternativa(r);
        if (*r->p != ')') { r->errore = 1; return gruppo; }
        r->p++;
        regex_aggiungi(gruppo, interno);
        return gruppo;
    }
    if (c == '[') {
        RegexNodo *classe = regex_nodo(3);
        if (*r->p == '^') { classe->negata = 1; r->p++; }
        while (*r->p && *r->p != ']') {
            unsigned char da = (unsigned char)*r->p++;
            if (*r->p == '-' && r->p[1] && r->p[1] != ']') {
                r->p++;
                unsigned char a = (unsigned char)*r->p++;
                for (int k = da; k <= a; k++) regex_classe_aggiungi(classe, (unsigned char)k);
            } else {
                regex_classe_aggiungi(classe, da);
            }
        }
        if (*r->p != ']') { r->errore = 1; return classe; }
        r->p++;
        return classe;
    }
    if (c == '.') return regex_nodo(2);
    if (c == '^') return regex_nodo(4);
    if (c == '$') return regex_nodo(5);
    if (c == '\\') {
        char e = *r->p;
        if (e == '\0') { r->errore = 1; return regex_nodo(1); }
        r->p++;
        RegexNodo *n = regex_nodo(1);
        switch (e) {
            case 'd': n->tipo = 3; for (int k = '0'; k <= '9'; k++) regex_classe_aggiungi(n, (unsigned char)k); return n;
            case 'D': n->tipo = 3; n->negata = 1; for (int k = '0'; k <= '9'; k++) regex_classe_aggiungi(n, (unsigned char)k); return n;
            case 'w': n->tipo = 3; for (int k = 'a'; k <= 'z'; k++) regex_classe_aggiungi(n, (unsigned char)k); for (int k = 'A'; k <= 'Z'; k++) regex_classe_aggiungi(n, (unsigned char)k); for (int k = '0'; k <= '9'; k++) regex_classe_aggiungi(n, (unsigned char)k); regex_classe_aggiungi(n, '_'); return n;
            case 'W': n->tipo = 3; n->negata = 1; for (int k = 'a'; k <= 'z'; k++) regex_classe_aggiungi(n, (unsigned char)k); for (int k = 'A'; k <= 'Z'; k++) regex_classe_aggiungi(n, (unsigned char)k); for (int k = '0'; k <= '9'; k++) regex_classe_aggiungi(n, (unsigned char)k); regex_classe_aggiungi(n, '_'); return n;
            case 's': n->tipo = 3; regex_classe_aggiungi(n, ' '); regex_classe_aggiungi(n, '\t'); regex_classe_aggiungi(n, '\n'); regex_classe_aggiungi(n, '\r'); return n;
            case 'S': n->tipo = 3; n->negata = 1; regex_classe_aggiungi(n, ' '); regex_classe_aggiungi(n, '\t'); regex_classe_aggiungi(n, '\n'); regex_classe_aggiungi(n, '\r'); return n;
            case 'n': n->carattere = '\n'; return n;
            case 't': n->carattere = '\t'; return n;
            case 'b': n->tipo = 5; return n;
            default: n->carattere = e; return n;
        }
    }
    RegexNodo *n = regex_nodo(1);
    n->carattere = c;
    return n;
}

static RegexNodo *regex_catena(RegexParser *r) {
    RegexNodo *catena = regex_nodo(8);
    while (*r->p && *r->p != ')' && *r->p != '|') {
        RegexNodo *atomo = regex_atomo(r);
        if (atomo == NULL) break;
        /* quantificatori */
        int minimo = 1, massimo = 1;
        if (*r->p == '*') { minimo = 0; massimo = -1; r->p++; }
        else if (*r->p == '+') { minimo = 1; massimo = -1; r->p++; }
        else if (*r->p == '?') { minimo = 0; massimo = 1; r->p++; }
        else if (*r->p == '{') {
            const char *salvataggio = r->p;
            r->p++;
            int a = 0, b = -1;
            int valido = 0;
            while (*r->p >= '0' && *r->p <= '9') { a = a * 10 + (*r->p - '0'); r->p++; valido = 1; }
            if (*r->p == ',') {
                r->p++;
                b = 0;
                while (*r->p >= '0' && *r->p <= '9') { b = b * 10 + (*r->p - '0'); r->p++; }
            } else b = a;
            if (*r->p == '}') r->p++;
            else { r->p = salvataggio; valido = 0; }
            if (valido) { minimo = a; massimo = b; }
        }
        atomo->minimo = minimo;
        atomo->massimo = massimo;
        regex_aggiungi(catena, atomo);
    }
    return catena;
}

static RegexNodo *regex_alternativa(RegexParser *r) {
    RegexNodo *prima = regex_catena(r);
    if (*r->p != '|') return prima;
    RegexNodo *scelta = regex_nodo(7);
    regex_aggiungi(scelta, prima);
    while (*r->p == '|') {
        r->p++;
        regex_aggiungi(scelta, regex_catena(r));
    }
    return scelta;
}

/*: Esito di un tentativo di corrispondenza: fine consumata e gruppi catturati. */
typedef struct {
    int fine;
    int inizio_gruppo[32];
    int fine_gruppo[32];
} RegexEsito;

static int regex_prova(RegexNodo *n, const char *testo, int posizione, int lunghezza,
                       RegexEsito *esito);

static int regex_prova_catena(RegexNodo *n, int indice, const char *testo, int posizione,
                              int lunghezza, RegexEsito *esito) {
    if (indice >= n->quanti_figli) {
        esito->fine = posizione;
        return 1;
    }
    RegexNodo *figlio = n->figli[indice];
    if (figlio->tipo == 4 || figlio->tipo == 5) {
        /* ancore: non consumano caratteri e non dipendono dalla ripetizione */
        RegexEsito ancorato;
        memset(&ancorato, 0, sizeof(ancorato));
        if (!regex_prova(figlio, testo, posizione, lunghezza, &ancorato)) return 0;
        return regex_prova_catena(n, indice + 1, testo, posizione, lunghezza, esito);
    }
    int minimo = figlio->minimo;
    int massimo = figlio->massimo;
    /* prova prima il massimo numero di ripetizioni (greedy), poi riduce */
    int limiti[512];
    int quanti = 0;
    int massimo_reale = massimo < 0 ? lunghezza - posizione : massimo;
    if (massimo_reale > 64) massimo_reale = 64;
    /* raccoglie le posizioni raggiungibili ripetendo il figlio */
    limiti[quanti++] = posizione;
    int corrente = posizione;
    for (int k = 0; k < massimo_reale; k++) {
        RegexEsito parziale;
        memset(&parziale, 0, sizeof(parziale));
        if (!regex_prova(figlio, testo, corrente, lunghezza, &parziale)) break;
        if (parziale.fine == corrente) break;
        corrente = parziale.fine;
        if (quanti < 512) limiti[quanti++] = corrente;
    }
    for (int k = quanti - 1; k >= minimo && k > 0; k--) {
        RegexEsito dopo;
        memset(&dopo, 0, sizeof(dopo));
        if (regex_prova_catena(n, indice + 1, testo, limiti[k], lunghezza, &dopo)) {
            esito->fine = dopo.fine;
            return 1;
        }
    }
    if (minimo == 0) {
        RegexEsito dopo;
        memset(&dopo, 0, sizeof(dopo));
        if (regex_prova_catena(n, indice + 1, testo, posizione, lunghezza, &dopo)) {
            esito->fine = dopo.fine;
            return 1;
        }
    }
    return 0;
}

static int regex_prova(RegexNodo *n, const char *testo, int posizione, int lunghezza,
                       RegexEsito *esito) {
    switch (n->tipo) {
        case 1:
            if (posizione < lunghezza && (unsigned char)testo[posizione] == (unsigned char)n->carattere) {
                esito->fine = posizione + 1;
                return 1;
            }
            return 0;
        case 2:
            if (posizione < lunghezza && testo[posizione] != '\n') {
                esito->fine = posizione + 1;
                return 1;
            }
            return 0;
        case 3: {
            if (posizione >= lunghezza) return 0;
            int presente = n->classe[(unsigned char)testo[posizione]] != 0;
            if (n->negata) presente = !presente;
            if (!presente) return 0;
            esito->fine = posizione + 1;
            return 1;
        }
        case 4:
            esito->fine = posizione;
            return posizione == 0;
        case 5:
            esito->fine = posizione;
            return posizione == lunghezza;
        case 6: {
            RegexEsito interno;
            memset(&interno, 0, sizeof(interno));
            if (!regex_prova(n->figli[0], testo, posizione, lunghezza, &interno)) return 0;
            esito->fine = interno.fine;
            return 1;
        }
        case 7:
            for (int i = 0; i < n->quanti_figli; i++) {
                RegexEsito prova;
                memset(&prova, 0, sizeof(prova));
                if (regex_prova(n->figli[i], testo, posizione, lunghezza, &prova)) {
                    esito->fine = prova.fine;
                    return 1;
                }
            }
            return 0;
        case 8:
            return regex_prova_catena(n, 0, testo, posizione, lunghezza, esito);
        default:
            return 0;
    }
}

/*: Cerca la prima corrispondenza a partire da `inizio`; -1 se non c'è. */
static int regex_cerca(RegexNodo *radice, const char *testo, int inizio, int lunghezza,
                       RegexEsito *esito) {
    for (int posizione = inizio; posizione <= lunghezza; posizione++) {
        RegexEsito prova;
        memset(&prova, 0, sizeof(prova));
        if (regex_prova(radice, testo, posizione, lunghezza, &prova)) {
            *esito = prova;
            return posizione;
        }
    }
    return -1;
}

static RegexNodo *regex_compila(const char *espressione, RegexParser *r) {
    memset(r, 0, sizeof(*r));
    r->p = espressione;
    RegexNodo *radice = regex_alternativa(r);
    if (*r->p != '\0' || r->errore) r->errore = 1;
    return radice;
}

static Valore *testi_corrisponde(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    const char *espressione = arg_testo(p, np, n, vn, nn, "espressione", 1, NULL, pos);
    RegexParser parser;
    RegexNodo *radice = regex_compila(espressione, &parser);
    if (parser.errore)
        tm_errore_lancia("TR-0901", pos, NULL, "Espressione regolare non valida «%s».",
                         espressione);
    RegexEsito esito;
    memset(&esito, 0, sizeof(esito));
    int trovato = regex_cerca(radice, t, 0, (int)strlen(t), &esito);
    return tm_valore_logico(trovato >= 0);
}

static Valore *testi_cerca(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                           Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    const char *espressione = arg_testo(p, np, n, vn, nn, "espressione", 1, NULL, pos);
    RegexParser parser;
    RegexNodo *radice = regex_compila(espressione, &parser);
    if (parser.errore)
        tm_errore_lancia("TR-0901", pos, NULL, "Espressione regolare non valida «%s».",
                         espressione);
    Valore *lista = tm_valore_lista();
    int lunghezza = (int)strlen(t);
    int inizio = 0;
    while (inizio <= lunghezza) {
        RegexEsito esito;
        memset(&esito, 0, sizeof(esito));
        int trovato = regex_cerca(radice, t, inizio, lunghezza, &esito);
        if (trovato < 0) break;
        tm_valore_aggiungi_elemento(lista, tm_valore_testo_copia(t + trovato,
                                                                 (size_t)(esito.fine - trovato)));
        inizio = esito.fine > trovato ? esito.fine : trovato + 1;
    }
    return lista;
}

static Valore *testi_sostituisci_regolare(Motore *m, Valore **p, int np, char **n, Valore **vn,
                                          int nn, Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    const char *espressione = arg_testo(p, np, n, vn, nn, "espressione", 1, NULL, pos);
    const char *sostituto = arg_testo(p, np, n, vn, nn, "sostituto", 2, "", pos);
    RegexParser parser;
    RegexNodo *radice = regex_compila(espressione, &parser);
    if (parser.errore)
        tm_errore_lancia("TR-0901", pos, NULL, "Espressione regolare non valida «%s».",
                         espressione);
    size_t capacita = strlen(t) + 64, lunghezza = 0;
    char *buffer = tm_alloc(capacita);
    buffer[0] = '\0';
    int lunghezza_testo = (int)strlen(t);
    int inizio = 0;
    while (inizio <= lunghezza_testo) {
        RegexEsito esito;
        memset(&esito, 0, sizeof(esito));
        int trovato = regex_cerca(radice, t, inizio, lunghezza_testo, &esito);
        if (trovato < 0) break;
        size_t n_prima = (size_t)(trovato - inizio);
        size_t n_sostituto = strlen(sostituto);
        size_t n_dopo = (size_t)(esito.fine - trovato);
        if (lunghezza + n_prima + n_sostituto + 2 > capacita) {
            while (lunghezza + n_prima + n_sostituto + 2 > capacita) capacita *= 2;
            buffer = tm_realloc(buffer, capacita);
        }
        memcpy(buffer + lunghezza, t + inizio, n_prima);
        lunghezza += n_prima;
        memcpy(buffer + lunghezza, sostituto, n_sostituto);
        lunghezza += n_sostituto;
        buffer[lunghezza] = '\0';
        inizio = esito.fine > trovato ? esito.fine : trovato + 1;
        (void)n_dopo;
    }
    size_t n_resto = (size_t)(lunghezza_testo - inizio);
    if (lunghezza + n_resto + 1 > capacita) {
        while (lunghezza + n_resto + 1 > capacita) capacita *= 2;
        buffer = tm_realloc(buffer, capacita);
    }
    memcpy(buffer + lunghezza, t + inizio, n_resto);
    lunghezza += n_resto;
    buffer[lunghezza] = '\0';
    Valore *v = tm_valore_testo(buffer);
    free(buffer);
    return v;
}

static Valore *testi_formatta_numero(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                     Posizione pos) {
    (void)m;
    Valore *v = arg(p, np, n, vn, nn, "numero", 0, NULL, pos);
    long long decimali = arg_intero(p, np, n, vn, nn, "decimali", 1, 0, pos);
    double numero = tm_valore_a_reale(v, pos);
    char buffer[64];
    snprintf(buffer, sizeof(buffer), "%.*f", (int)decimali, numero);
    /* separatore delle migliaia italiano e virgola decimale */
    char *punto = strchr(buffer, '.');
    size_t n_interi = punto ? (size_t)(punto - buffer) : strlen(buffer);
    size_t capacita = strlen(buffer) + n_interi / 3 + 4;
    char *risultato = tm_alloc(capacita);
    size_t usati = 0;
    for (size_t i = 0; i < n_interi; i++) {
        if (i > 0 && (n_interi - i) % 3 == 0) risultato[usati++] = '.';
        risultato[usati++] = buffer[i];
    }
    if (punto) {
        risultato[usati++] = ',';
        strcpy(risultato + usati, punto + 1);
        usati += strlen(punto + 1);
    }
    risultato[usati] = '\0';
    Valore *r = tm_valore_testo(risultato);
    free(risultato);
    return r;
}

static Valore *testi_giustifica(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    long long larghezza = arg_intero(p, np, n, vn, nn, "larghezza", 1, 1, pos);
    if (larghezza <= 0) return tm_valore_testo("");
    size_t capacita = 64, lunghezza = 0;
    char *buffer = tm_alloc(capacita);
    buffer[0] = '\0';
    size_t corrente = 0;
    const char *x = t;
    while (*x) {
        while (*x == ' ' || *x == '\t') x++;
        if (!*x) break;
        const char *inizio = x;
        while (*x && *x != ' ' && *x != '\t') x++;
        size_t n_parola = (size_t)(x - inizio);
        if (corrente > 0 && corrente + 1 + n_parola > (size_t)larghezza) {
            if (lunghezza + 2 > capacita) {
                capacita *= 2;
                buffer = tm_realloc(buffer, capacita);
            }
            buffer[lunghezza++] = '\n';
            buffer[lunghezza] = '\0';
            corrente = 0;
        }
        if (corrente > 0) {
            if (lunghezza + 2 > capacita) {
                capacita *= 2;
                buffer = tm_realloc(buffer, capacita);
            }
            buffer[lunghezza++] = ' ';
            buffer[lunghezza] = '\0';
            corrente++;
        }
        if (lunghezza + n_parola + 1 > capacita) {
            while (lunghezza + n_parola + 1 > capacita) capacita *= 2;
            buffer = tm_realloc(buffer, capacita);
        }
        memcpy(buffer + lunghezza, inizio, n_parola);
        lunghezza += n_parola;
        buffer[lunghezza] = '\0';
        corrente += n_parola;
    }
    Valore *r = tm_valore_testo(buffer);
    free(buffer);
    return r;
}

static Valore *testi_conta_caratteri(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                     Posizione pos) {
    (void)m;
    const char *t = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    long long caratteri = 0, vocali = 0, cifre = 0, spazi = 0, parole = 0;
    int in_parola = 0;
    const char *x = t;
    while (*x) {
        size_t consumati = 0;
        int codice = tm_utf8_code_point(x, &consumati);
        caratteri++;
        if (codice == ' ' || codice == '\t' || codice == '\n' || codice == '\r') {
            spazi++;
            in_parola = 0;
        } else {
            if (!in_parola) {
                parole++;
                in_parola = 1;
            }
            if (codice >= '0' && codice <= '9') cifre++;
            if (codice == 'a' || codice == 'e' || codice == 'i' || codice == 'o' || codice == 'u' ||
                codice == 'A' || codice == 'E' || codice == 'I' || codice == 'O' || codice == 'U' ||
                codice == 0xE0 || codice == 0xE8 || codice == 0xE9 || codice == 0xEC || codice == 0xF2 ||
                codice == 0xF9)
                vocali++;
        }
        x += consumati;
    }
    Valore *mappa = tm_valore_mappa();
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("caratteri"), tm_valore_intero(caratteri));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("vocali"), tm_valore_intero(vocali));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("cifre"), tm_valore_intero(cifre));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("spazi"), tm_valore_intero(spazi));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("parole"), tm_valore_intero(parole));
    return mappa;
}

/* ============================================================================ raccolte */
static Valore *raccolte_lunghezza(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                  Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    if (v->tipo == V_TESTO) return tm_valore_intero((long long)tm_utf8_lunghezza(v->testo));
    if (v->tipo == V_LISTA || v->tipo == V_TUPLA || v->tipo == V_INSIEME)
        return tm_valore_intero(v->quanti_elementi);
    if (v->tipo == V_MAPPA) return tm_valore_intero(v->quante_voci);
    if (v->tipo == V_INTERVALLO) {
        long long distanza = v->fine - v->inizio;
        long long quanti = v->passo ? distanza / v->passo : 0;
        return tm_valore_intero(quanti > 0 ? quanti : 0);
    }
    (void)m;
    tm_errore_lancia("TR-0901", pos, NULL, "Il tipo %s non ha una lunghezza.",
                     tm_valore_tipo_nome(v));
    return tm_valore_nullo();
}

static Valore *lista_da_elementi(Motore *m, Valore *collezione, Posizione pos) {
    Valore **elementi = NULL;
    int quanti = elementi_di(m, collezione, &elementi, pos);
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < quanti; i++) tm_valore_aggiungi_elemento(lista, elementi[i]);
    return lista;
}

static Valore *raccolte_vuota(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    if (v->tipo == V_TESTO) return tm_valore_logico(v->testo[0] == '\0');
    if (v->tipo == V_MAPPA) return tm_valore_logico(v->quante_voci == 0);
    if (v->tipo == V_LISTA || v->tipo == V_TUPLA || v->tipo == V_INSIEME)
        return tm_valore_logico(v->quanti_elementi == 0);
    (void)m;
    return tm_valore_logico(0);
}

static Valore *raccolte_primo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    if (quanti == 0) tm_errore_lancia("TR-0308", pos, NULL, "La collezione è vuota: non ha un "
                                                          "primo elemento.");
    return elementi[0];
}

static Valore *raccolte_ultimo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    if (quanti == 0) tm_errore_lancia("TR-0308", pos, NULL, "La collezione è vuota: non ha un "
                                                          "ultimo elemento.");
    return elementi[quanti - 1];
}

static Valore *raccolte_elemento(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    long long indice = arg_intero(p, np, n, vn, nn, "indice", 1, 1, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    if (indice < 0) indice += quanti;
    if (indice < 0 || indice >= quanti)
        tm_errore_lancia("TR-0308", pos, NULL,
                         "L'indice %lld è fuori dai limiti (lunghezza %d).", indice, quanti);
    return elementi[indice];
}

static Valore *raccolte_prendi(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    long long inizio = arg_intero(p, np, n, vn, nn, "inizio", 1, 1, pos);
    Valore *fine_valore = arg(p, np, n, vn, nn, "fine", 2, NULL, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    long long fine = fine_valore ? tm_valore_a_intero(fine_valore, pos) : quanti;
    if (inizio < 0) inizio += quanti;
    if (fine < 0) fine += quanti;
    if (inizio < 0) inizio = 0;
    if (fine > quanti) fine = quanti;
    Valore *lista = tm_valore_lista();
    for (long long i = inizio; i < fine; i++) tm_valore_aggiungi_elemento(lista, elementi[i]);
    return lista;
}

static Valore *raccolte_aggiungi(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore *elemento = arg(p, np, n, vn, nn, "elemento", 1, NULL, pos);
    Valore *lista = lista_da_elementi(m, v, pos);
    tm_valore_aggiungi_elemento(lista, elemento);
    return lista;
}

static Valore *raccolte_inserisci(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                  Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    long long indice = arg_intero(p, np, n, vn, nn, "indice", 1, 1, pos);
    Valore *elemento = arg(p, np, n, vn, nn, "elemento", 2, NULL, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    if (indice < 0) indice += quanti + 1;
    if (indice < 0 || indice > quanti)
        tm_errore_lancia("TR-0308", pos, NULL, "L'indice %lld è fuori dai limiti.", indice);
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < quanti; i++) {
        if (i == indice) tm_valore_aggiungi_elemento(lista, elemento);
        tm_valore_aggiungi_elemento(lista, elementi[i]);
    }
    if (indice == quanti) tm_valore_aggiungi_elemento(lista, elemento);
    return lista;
}

static Valore *raccolte_rimuovi(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    long long indice = arg_intero(p, np, n, vn, nn, "indice", 1, 1, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    if (indice < 0) indice += quanti;
    if (indice < 0 || indice >= quanti)
        tm_errore_lancia("TR-0308", pos, NULL, "L'indice %lld è fuori dai limiti.", indice);
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < quanti; i++)
        if (i != indice) tm_valore_aggiungi_elemento(lista, elementi[i]);
    return lista;
}

static Valore *raccolte_togli(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore *cercato = arg(p, np, n, vn, nn, "valore", 1, NULL, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    Valore *lista = tm_valore_lista();
    int tolto = 0;
    for (int i = 0; i < quanti; i++) {
        if (!tolto && tm_valore_uguale(elementi[i], cercato)) {
            tolto = 1;
            continue;
        }
        tm_valore_aggiungi_elemento(lista, elementi[i]);
    }
    return lista;
}

static Valore *raccolte_concatena(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                  Posizione pos) {
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < np; i++) {
        Valore **elementi = NULL;
        int quanti = elementi_di(m, p[i], &elementi, pos);
        for (int j = 0; j < quanti; j++) tm_valore_aggiungi_elemento(lista, elementi[j]);
    }
    (void)n;
    (void)vn;
    (void)nn;
    return lista;
}

static Valore *raccolte_inverti(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    Valore *lista = tm_valore_lista();
    for (int i = quanti - 1; i >= 0; i--) tm_valore_aggiungi_elemento(lista, elementi[i]);
    return lista;
}

static Valore *raccolte_contiene(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore *cercato = arg(p, np, n, vn, nn, "valore", 1, NULL, pos);
    if (v->tipo == V_TESTO) {
        char *testo = tm_valore_testo_di(cercato);
        int trovato = strstr(v->testo, testo) != NULL;
        free(testo);
        return tm_valore_logico(trovato);
    }
    if (v->tipo == V_MAPPA || v->tipo == V_STRUTTURA)
        return tm_valore_logico(tm_mappa_cerca(v, cercato) != NULL);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    for (int i = 0; i < quanti; i++)
        if (tm_valore_uguale(elementi[i], cercato)) return tm_valore_logico(1);
    return tm_valore_logico(0);
}

static Valore *raccolte_posizione_di(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                     Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore *cercato = arg(p, np, n, vn, nn, "valore", 1, NULL, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    for (int i = 0; i < quanti; i++)
        if (tm_valore_uguale(elementi[i], cercato)) return tm_valore_intero(i);
    return tm_valore_intero(-1);
}

static Valore *raccolte_ordina(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    const char *campo = NULL;
    int inverso = 0;
    for (int i = 1; i < np; i++) {
        if (p[i]->tipo == V_LOGICO) inverso = p[i]->logico;
        else if (p[i]->tipo == V_TESTO) campo = p[i]->testo;
    }
    for (int i = 0; i < nn; i++) {
        if (strcmp(n[i], "campo") == 0 && vn[i]->tipo == V_TESTO) campo = vn[i]->testo;
        if (strcmp(n[i], "inverso") == 0 && vn[i]->tipo == V_LOGICO) inverso = vn[i]->logico;
    }
    Valore *lista = lista_da_elementi(m, v, pos);
    /* ordina per chiave, mantenendo gli elementi originali */
    if (campo != NULL) {
        /* ordina le coppie (chiave, elemento) */
        int quanti = lista->quanti_elementi;
        Valore **chiavi = tm_alloc(sizeof(Valore *) * (size_t)(quanti + 1));
        for (int i = 0; i < quanti; i++) chiavi[i] = estrai_campo(lista->elementi[i], campo, pos);
        for (int i = 0; i < quanti; i++) {
            for (int j = i + 1; j < quanti; j++) {
                int confronto = tm_valore_confronta(chiavi[i], chiavi[j]);
                if ((inverso && confronto < 0) || (!inverso && confronto > 0)) {
                    Valore *t = chiavi[i];
                    chiavi[i] = chiavi[j];
                    chiavi[j] = t;
                    t = lista->elementi[i];
                    lista->elementi[i] = lista->elementi[j];
                    lista->elementi[j] = t;
                }
            }
        }
        free(chiavi);
        return lista;
    }
    if (inverso) {
        for (int i = 0; i < lista->quanti_elementi; i++) {
            for (int j = i + 1; j < lista->quanti_elementi; j++) {
                if (tm_valore_confronta(lista->elementi[i], lista->elementi[j]) < 0) {
                    Valore *t = lista->elementi[i];
                    lista->elementi[i] = lista->elementi[j];
                    lista->elementi[j] = t;
                }
            }
        }
        return lista;
    }
    qsort(lista->elementi, (size_t)lista->quanti_elementi, sizeof(Valore *), confronto_valori);
    return lista;
}

static Valore *raccolte_inverso_di(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                   Posizione pos) {
    Valore *argomenti[2];
    argomenti[0] = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    argomenti[1] = tm_valore_logico(1);
    return raccolte_ordina(m, argomenti, 2, NULL, NULL, 0, pos);
}

static Valore *raccolte_per_ogni(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    Valore *collezione = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore *motivo = arg(p, np, n, vn, nn, "motivo", 1, NULL, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, collezione, &elementi, pos);
    for (int i = 0; i < quanti; i++) {
        Valore *argomenti[1] = {elementi[i]};
        chiama_valore(m, motivo, argomenti, 1, pos);
    }
    return tm_valore_nullo();
}

static Valore *raccolte_trasforma(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                  Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore *motivo = arg(p, np, n, vn, nn, "motivo", 1, NULL, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < quanti; i++) {
        Valore *argomenti[1] = {elementi[i]};
        tm_valore_aggiungi_elemento(lista, chiama_valore(m, motivo, argomenti, 1, pos));
    }
    return lista;
}

static Valore *raccolte_filtra(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore *motivo = arg(p, np, n, vn, nn, "motivo", 1, NULL, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < quanti; i++) {
        Valore *argomenti[1] = {elementi[i]};
        Valore *esito = chiama_valore(m, motivo, argomenti, 1, pos);
        if (tm_valore_verita(esito, pos)) tm_valore_aggiungi_elemento(lista, elementi[i]);
    }
    return lista;
}

static Valore *raccolte_riduci(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore *motivo = arg(p, np, n, vn, nn, "motivo", 1, NULL, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    Valore *accumulatore;
    int inizio;
    if (np > 2) {
        accumulatore = p[2];
        inizio = 0;
    } else {
        if (quanti == 0)
            tm_errore_lancia("TR-0901", pos, NULL,
                             "«riduci» su una collezione vuota richiede un valore iniziale.");
        accumulatore = elementi[0];
        inizio = 1;
    }
    for (int i = inizio; i < quanti; i++) {
        Valore *argomenti[2] = {accumulatore, elementi[i]};
        accumulatore = chiama_valore(m, motivo, argomenti, 2, pos);
    }
    return accumulatore;
}

static Valore *raccolte_trova(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore *motivo = arg(p, np, n, vn, nn, "motivo", 1, NULL, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    for (int i = 0; i < quanti; i++) {
        Valore *argomenti[1] = {elementi[i]};
        if (tm_valore_verita(chiama_valore(m, motivo, argomenti, 1, pos), pos)) return elementi[i];
    }
    return tm_valore_nullo();
}

static Valore *raccolte_tutti(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore *motivo = arg(p, np, n, vn, nn, "motivo", 1, NULL, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    for (int i = 0; i < quanti; i++) {
        Valore *argomenti[1] = {elementi[i]};
        if (!tm_valore_verita(chiama_valore(m, motivo, argomenti, 1, pos), pos))
            return tm_valore_logico(0);
    }
    return tm_valore_logico(1);
}

static Valore *raccolte_qualcuno(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore *motivo = arg(p, np, n, vn, nn, "motivo", 1, NULL, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    for (int i = 0; i < quanti; i++) {
        Valore *argomenti[1] = {elementi[i]};
        if (tm_valore_verita(chiama_valore(m, motivo, argomenti, 1, pos), pos))
            return tm_valore_logico(1);
    }
    return tm_valore_logico(0);
}

static Valore *raccolte_senza_duplicati(Motore *m, Valore **p, int np, char **n, Valore **vn,
                                        int nn, Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    const char *campo = NULL;
    if (np > 1 && p[1]->tipo == V_TESTO) campo = p[1]->testo;
    for (int i = 0; i < nn; i++)
        if (strcmp(n[i], "campo") == 0 && vn[i]->tipo == V_TESTO) campo = vn[i]->testo;
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    Valore *chiavi = tm_valore_lista();
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < quanti; i++) {
        Valore *chiave = campo ? estrai_campo(elementi[i], campo, pos) : elementi[i];
        int presente = 0;
        for (int j = 0; j < chiavi->quanti_elementi; j++)
            if (tm_valore_uguale(chiavi->elementi[j], chiave)) presente = 1;
        if (!presente) {
            tm_valore_aggiungi_elemento(chiavi, chiave);
            tm_valore_aggiungi_elemento(lista, elementi[i]);
        }
    }
    return lista;
}

static Valore *raccolte_raggruppa(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                  Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    const char *campo = arg_testo(p, np, n, vn, nn, "campo", 1, NULL, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    Valore *mappa = tm_valore_mappa();
    for (int i = 0; i < quanti; i++) {
        Valore *chiave = estrai_campo(elementi[i], campo, pos);
        Valore *gruppo = tm_mappa_cerca(mappa, chiave);
        if (gruppo == NULL) {
            gruppo = tm_valore_lista();
            tm_valore_aggiungi_voce(mappa, chiave, gruppo);
        }
        tm_valore_aggiungi_elemento(gruppo, elementi[i]);
    }
    return mappa;
}

static Valore *raccolte_conta_per(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                  Posizione pos) {
    Valore *gruppi = raccolte_raggruppa(m, p, np, n, vn, nn, pos);
    Valore *mappa = tm_valore_mappa();
    for (int i = 0; i < gruppi->quante_voci; i++)
        tm_valore_aggiungi_voce(mappa, gruppi->voci[i].chiave,
                                tm_valore_intero(gruppi->voci[i].valore->quanti_elementi));
    return mappa;
}

static Valore *raccolte_indicizza(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                  Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    const char *campo = arg_testo(p, np, n, vn, nn, "campo", 1, NULL, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    Valore *mappa = tm_valore_mappa();
    for (int i = 0; i < quanti; i++)
        tm_valore_aggiungi_voce(mappa, estrai_campo(elementi[i], campo, pos), elementi[i]);
    return mappa;
}

static Valore *raccolte_unisci_per(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                   Posizione pos) {
    Valore *sinistra = arg_collezione(p, np, n, vn, nn, "sinistra", 0, pos);
    Valore *destra = arg_collezione(p, np, n, vn, nn, "destra", 1, pos);
    const char *campo = arg_testo(p, np, n, vn, nn, "campo", 2, NULL, pos);
    Valore **elementi_destra = NULL;
    int quanti_destra = elementi_di(m, destra, &elementi_destra, pos);
    Valore **elementi_sinistra = NULL;
    int quanti_sinistra = elementi_di(m, sinistra, &elementi_sinistra, pos);
    Valore *risultato = tm_valore_lista();
    for (int i = 0; i < quanti_sinistra; i++) {
        Valore *chiave = estrai_campo(elementi_sinistra[i], campo, pos);
        for (int j = 0; j < quanti_destra; j++) {
            Valore *altra = estrai_campo(elementi_destra[j], campo, pos);
            if (tm_valore_uguale(chiave, altra)) {
                Valore *coppia = tm_valore_tupla();
                tm_valore_aggiungi_elemento(coppia, elementi_sinistra[i]);
                tm_valore_aggiungi_elemento(coppia, elementi_destra[j]);
                tm_valore_aggiungi_elemento(risultato, coppia);
                break;
            }
        }
    }
    return risultato;
}

static Valore *raccolte_appiattisci(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                    Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < quanti; i++) {
        Valore *elemento = elementi[i];
        if (elemento->tipo == V_LISTA || elemento->tipo == V_TUPLA || elemento->tipo == V_INSIEME) {
            for (int j = 0; j < elemento->quanti_elementi; j++)
                tm_valore_aggiungi_elemento(lista, elemento->elementi[j]);
        } else {
            tm_valore_aggiungi_elemento(lista, elemento);
        }
    }
    return lista;
}

static Valore *raccolte_a_pezzi(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    long long dimensione = arg_intero(p, np, n, vn, nn, "dimensione", 1, 1, pos);
    if (dimensione <= 0)
        tm_errore_lancia("TR-0901", pos, NULL, "La dimensione dei blocchi deve essere positiva.");
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < quanti; i += (int)dimensione) {
        Valore *pezzo = tm_valore_lista();
        for (int j = i; j < i + dimensione && j < quanti; j++)
            tm_valore_aggiungi_elemento(pezzo, elementi[j]);
        tm_valore_aggiungi_elemento(lista, pezzo);
    }
    return lista;
}

static Valore *raccolte_intervalla(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                   Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    long long passo = arg_intero(p, np, n, vn, nn, "passo", 1, 1, pos);
    if (passo <= 0) tm_errore_lancia("TR-0901", pos, NULL, "Il passo deve essere positivo.");
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < quanti; i += (int)passo) tm_valore_aggiungi_elemento(lista, elementi[i]);
    return lista;
}

static Valore *raccolte_somma(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    char *totale = tm_strdup("0");
    int reale = 0, tutti_interi = 1;
    for (int i = 0; i < quanti; i++) {
        Valore *e = elementi[i];
        if (e->tipo == V_REALE) reale = 1;
        if (e->tipo != V_INTERO) tutti_interi = 0;
        if (e->tipo != V_INTERO && e->tipo != V_DECIMALE && e->tipo != V_REALE)
            tm_errore_lancia("TR-0901", pos, NULL, "«somma» richiede numeri, trovato %s.",
                             tm_valore_tipo_nome(e));
        char buffer[64];
        char *nuovo = tm_decimale_somma(totale, decimale_di(e, buffer, sizeof(buffer)));
        free(totale);
        totale = nuovo;
    }
    Valore *r;
    if (reale) r = tm_valore_reale(tm_decimale_a_reale(totale));
    else if (tutti_interi) r = tm_valore_intero(atoll(totale));
    else r = tm_valore_decimale_da_testo(totale);
    free(totale);
    return r;
}

static Valore *raccolte_media(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    if (quanti == 0)
        tm_errore_lancia("TR-0901", pos, NULL, "La media di una collezione vuota non è definita.");
    char *totale = tm_strdup("0");
    for (int i = 0; i < quanti; i++) {
        char buffer[64];
        char *nuovo = tm_decimale_somma(totale, decimale_di(elementi[i], buffer, sizeof(buffer)));
        free(totale);
        totale = nuovo;
    }
    char *divisore = tm_formatta("%d", quanti);
    char *media = tm_decimale_dividi(totale, divisore);
    free(totale);
    free(divisore);
    Valore *r = tm_valore_decimale_da_testo(media);
    free(media);
    return r;
}

static Valore *raccolte_massimo_di(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                   Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    const char *campo = (np > 1 && p[1]->tipo == V_TESTO) ? p[1]->testo : NULL;
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    if (quanti == 0) tm_errore_lancia("TR-0901", pos, NULL, "La collezione è vuota.");
    Valore *migliore = elementi[0];
    for (int i = 1; i < quanti; i++) {
        Valore *a = campo ? estrai_campo(elementi[i], campo, pos) : elementi[i];
        Valore *b = campo ? estrai_campo(migliore, campo, pos) : migliore;
        if (tm_valore_confronta(a, b) > 0) migliore = elementi[i];
    }
    return migliore;
}

static Valore *raccolte_minimo_di(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                  Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    const char *campo = (np > 1 && p[1]->tipo == V_TESTO) ? p[1]->testo : NULL;
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    if (quanti == 0) tm_errore_lancia("TR-0901", pos, NULL, "La collezione è vuota.");
    Valore *migliore = elementi[0];
    for (int i = 1; i < quanti; i++) {
        Valore *a = campo ? estrai_campo(elementi[i], campo, pos) : elementi[i];
        Valore *b = campo ? estrai_campo(migliore, campo, pos) : migliore;
        if (tm_valore_confronta(a, b) < 0) migliore = elementi[i];
    }
    return migliore;
}

static Valore *raccolte_estrai(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    const char *campo = arg_testo(p, np, n, vn, nn, "campo", 1, NULL, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < quanti; i++)
        tm_valore_aggiungi_elemento(lista, estrai_campo(elementi[i], campo, pos));
    return lista;
}

static Valore *raccolte_a_mappa(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    Valore *mappa = tm_valore_mappa();
    for (int i = 0; i < quanti; i++) {
        Valore *e = elementi[i];
        if ((e->tipo != V_TUPLA && e->tipo != V_LISTA) || e->quanti_elementi != 2)
            tm_errore_lancia("TR-0901", pos, NULL,
                             "Ogni elemento deve essere una tupla (chiave; valore).");
        tm_valore_aggiungi_voce(mappa, e->elementi[0], e->elementi[1]);
    }
    return mappa;
}

static Valore *raccolte_chiavi(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    Valore *v = arg(p, np, n, vn, nn, "mappa", 0, NULL, pos);
    (void)m;
    if (v->tipo != V_MAPPA) tm_errore_lancia("TR-0901", pos, NULL, "«chiavi» richiede una mappa.");
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < v->quante_voci; i++)
        tm_valore_aggiungi_elemento(lista, v->voci[i].chiave);
    return lista;
}

static Valore *raccolte_valori_di(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                  Posizione pos) {
    Valore *v = arg(p, np, n, vn, nn, "mappa", 0, NULL, pos);
    (void)m;
    if (v->tipo != V_MAPPA) tm_errore_lancia("TR-0901", pos, NULL, "«valori_di» richiede una mappa.");
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < v->quante_voci; i++)
        tm_valore_aggiungi_elemento(lista, v->voci[i].valore);
    return lista;
}

static Valore *raccolte_ha_chiave(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                  Posizione pos) {
    Valore *v = arg(p, np, n, vn, nn, "mappa", 0, NULL, pos);
    Valore *chiave = arg(p, np, n, vn, nn, "chiave", 1, NULL, pos);
    (void)m;
    if (v->tipo != V_MAPPA) tm_errore_lancia("TR-0901", pos, NULL, "«ha_chiave» richiede una mappa.");
    return tm_valore_logico(tm_mappa_cerca(v, chiave) != NULL);
}

static Valore *raccolte_insieme_vuoto(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                      Posizione pos) {
    (void)m;
    (void)p;
    (void)np;
    (void)n;
    (void)vn;
    (void)nn;
    (void)pos;
    return tm_valore_insieme();
}

static Valore *raccolte_mappa_vuota(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                    Posizione pos) {
    (void)m;
    (void)p;
    (void)np;
    (void)n;
    (void)vn;
    (void)nn;
    (void)pos;
    return tm_valore_mappa();
}

static Valore *raccolte_voci(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                             Posizione pos) {
    (void)m;
    Valore *v = arg(p, np, n, vn, nn, "mappa", 0, NULL, pos);
    if (v->tipo != V_MAPPA) tm_errore_lancia("TR-0901", pos, NULL, "«voci» richiede una mappa.");
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < v->quante_voci; i++) {
        Valore *coppia = tm_valore_tupla();
        tm_valore_aggiungi_elemento(coppia, v->voci[i].chiave);
        tm_valore_aggiungi_elemento(coppia, v->voci[i].valore);
        tm_valore_aggiungi_elemento(lista, coppia);
    }
    return lista;
}

static Valore *raccolte_intervallo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                   Posizione pos) {
    (void)m;
    long long inizio = arg_intero(p, np, n, vn, nn, "inizio", 0, 1, pos);
    long long fine = arg_intero(p, np, n, vn, nn, "fine", 1, 1, pos);
    long long passo = arg_intero(p, np, n, vn, nn, "passo", 2, 0, pos);
    if (passo == 0) passo = 1;
    return tm_valore_intervalo(inizio, fine, passo);
}

static Valore *raccolte_enumera(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < quanti; i++) {
        Valore *coppia = tm_valore_tupla();
        tm_valore_aggiungi_elemento(coppia, tm_valore_intero(i));
        tm_valore_aggiungi_elemento(coppia, elementi[i]);
        tm_valore_aggiungi_elemento(lista, coppia);
    }
    return lista;
}

static Valore *raccolte_somma_per(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                  Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    const char *campo = arg_testo(p, np, n, vn, nn, "campo", 1, NULL, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    char *totale = tm_strdup("0");
    for (int i = 0; i < quanti; i++) {
        char buffer[64];
        char *nuovo = tm_decimale_somma(
            totale, decimale_di(estrai_campo(elementi[i], campo, pos), buffer, sizeof(buffer)));
        free(totale);
        totale = nuovo;
    }
    Valore *r = tm_valore_decimale_da_testo(totale);
    free(totale);
    return r;
}

/* ============================================================================ tempo */
static void data_oggi(int *anno, int *mese, int *giorno) {
    time_t adesso = time(NULL);
    struct tm *locale = localtime(&adesso);
    *anno = locale->tm_year + 1900;
    *mese = locale->tm_mon + 1;
    *giorno = locale->tm_mday;
}

static Valore *tempo_oggi(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                          Posizione pos) {
    (void)m;
    (void)p;
    (void)np;
    (void)n;
    (void)vn;
    (void)nn;
    (void)pos;
    int anno, mese, giorno;
    data_oggi(&anno, &mese, &giorno);
    Valore *v = tm_valore_nuovo(V_DATA);
    v->testo = tm_formatta("%04d-%02d-%02d", anno, mese, giorno);
    return v;
}

static Valore *tempo_adesso(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                            Posizione pos) {
    (void)m;
    (void)p;
    (void)np;
    (void)n;
    (void)vn;
    (void)nn;
    (void)pos;
    time_t adesso = time(NULL);
    struct tm *locale = localtime(&adesso);
    Valore *v = tm_valore_nuovo(V_ISTANTE);
    v->testo = tm_formatta("%04d-%02d-%02dT%02d:%02d:%02d", locale->tm_year + 1900,
                           locale->tm_mon + 1, locale->tm_mday, locale->tm_hour, locale->tm_min,
                           locale->tm_sec);
    return v;
}

/* ============================================================================ archivi */
static char *percorso_assoluto(Motore *motore, const char *percorso) {
    if (percorso[0] == '/') return tm_strdup(percorso);
    if (motore->cartella_lavoro != NULL && motore->cartella_lavoro[0] != '\0')
        return tm_formatta("%s/%s", motore->cartella_lavoro, percorso);
    return tm_strdup(percorso);
}

static Valore *archivi_leggi(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                             Posizione pos) {
    const char *percorso = arg_testo(p, np, n, vn, nn, "percorso", 0, NULL, pos);
    char *assoluto = percorso_assoluto(m, percorso);
    FILE *file = fopen(assoluto, "rb");
    if (file == NULL) {
        tm_errore_lancia("TR-0904", pos,
                         "Controllare il percorso oppure usare «esiste» prima di leggere.",
                         "Il file «%s» non esiste.", percorso);
    }
    fseek(file, 0, SEEK_END);
    long dimensione = ftell(file);
    fseek(file, 0, SEEK_SET);
    char *contenuto = tm_alloc((size_t)(dimensione > 0 ? dimensione : 0) + 1);
    size_t letti = fread(contenuto, 1, (size_t)(dimensione > 0 ? dimensione : 0), file);
    contenuto[letti] = '\0';
    fclose(file);
    Valore *v = tm_valore_testo(contenuto);
    free(contenuto);
    free(assoluto);
    return v;
}

static Valore *archivi_scrivi(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    const char *percorso = arg_testo(p, np, n, vn, nn, "percorso", 0, NULL, pos);
    Valore *contenuto_valore = arg(p, np, n, vn, nn, "contenuto", 1, tm_valore_testo(""), pos);
    char *contenuto = tm_valore_testo_di(contenuto_valore);
    const char *modalita = arg_testo(p, np, n, vn, nn, "modalità", 2, "scrittura", pos);
    char *assoluto = percorso_assoluto(m, percorso);
    const char *modo = (strcmp(modalita, "accoda") == 0) ? "a" : "w";
    FILE *file = fopen(assoluto, modo);
    if (file == NULL) {
        tm_errore_lancia("TR-0904", pos, NULL, "Impossibile scrivere «%s».", percorso);
    }
    fputs(contenuto, file);
    fputc('\n', file);
    fclose(file);
    FILE *verifica = fopen(assoluto, "rb");
    long dimensione = 0;
    if (verifica != NULL) {
        fseek(verifica, 0, SEEK_END);
        dimensione = ftell(verifica);
        fclose(verifica);
    }
    free(contenuto);
    free(assoluto);
    return tm_valore_intero(dimensione);
}

static Valore *archivi_accoda(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    const char *percorso = arg_testo(p, np, n, vn, nn, "percorso", 0, NULL, pos);
    Valore *testo = arg(p, np, n, vn, nn, "testo", 1, NULL, pos);
    char *assoluto = percorso_assoluto(m, percorso);
    FILE *file = fopen(assoluto, "a");
    if (file == NULL) tm_errore_lancia("TR-0904", pos, NULL, "Impossibile accodare a «%s».",
                                       percorso);
    char *contenuto = tm_valore_testo_di(testo);
    fputs(contenuto, file);
    fputc('\n', file);
    fclose(file);
    free(contenuto);
    free(assoluto);
    return tm_valore_nullo();
}

static Valore *archivi_leggi_righe(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                   Posizione pos) {
    const char *percorso = arg_testo(p, np, n, vn, nn, "percorso", 0, NULL, pos);
    char *assoluto = percorso_assoluto(m, percorso);
    FILE *file = fopen(assoluto, "rb");
    if (file == NULL) tm_errore_lancia("TR-0904", pos, NULL, "Il file «%s» non esiste.", percorso);
    Valore *lista = tm_valore_lista();
    char *riga = NULL;
    size_t capacita = 0;
    ssize_t letti;
    while ((letti = getline(&riga, &capacita, file)) != -1) {
        while (letti > 0 && (riga[letti - 1] == '\n' || riga[letti - 1] == '\r')) letti--;
        tm_valore_aggiungi_elemento(lista, tm_valore_testo_copia(riga, (size_t)letti));
    }
    free(riga);
    fclose(file);
    free(assoluto);
    return lista;
}

static Valore *archivi_scrivi_righe(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                    Posizione pos) {
    const char *percorso = arg_testo(p, np, n, vn, nn, "percorso", 0, NULL, pos);
    Valore *righe = arg_collezione(p, np, n, vn, nn, "righe", 1, pos);
    char *assoluto = percorso_assoluto(m, percorso);
    FILE *file = fopen(assoluto, "w");
    if (file == NULL) tm_errore_lancia("TR-0904", pos, NULL, "Impossibile scrivere «%s».",
                                       percorso);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, righe, &elementi, pos);
    for (int i = 0; i < quanti; i++) {
        char *riga = tm_valore_testo_di(elementi[i]);
        fputs(riga, file);
        fputc('\n', file);
        free(riga);
    }
    fclose(file);
    free(assoluto);
    return tm_valore_intero(quanti);
}

static Valore *archivi_esiste(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    const char *percorso = arg_testo(p, np, n, vn, nn, "percorso", 0, NULL, pos);
    char *assoluto = percorso_assoluto(m, percorso);
    FILE *file = fopen(assoluto, "rb");
    int esiste = file != NULL;
    if (file) fclose(file);
    free(assoluto);
    return tm_valore_logico(esiste);
}

static Valore *archivi_cancella(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                Posizione pos) {
    const char *percorso = arg_testo(p, np, n, vn, nn, "percorso", 0, NULL, pos);
    char *assoluto = percorso_assoluto(m, percorso);
    int esito = remove(assoluto);
    free(assoluto);
    return tm_valore_logico(esito == 0);
}

static Valore *archivi_dimensione(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                  Posizione pos) {
    const char *percorso = arg_testo(p, np, n, vn, nn, "percorso", 0, NULL, pos);
    char *assoluto = percorso_assoluto(m, percorso);
    FILE *file = fopen(assoluto, "rb");
    if (file == NULL)
        tm_errore_lancia("TR-0904", pos, NULL, "Il file «%s» non esiste.", percorso);
    fseek(file, 0, SEEK_END);
    long dimensione = ftell(file);
    fclose(file);
    free(assoluto);
    return tm_valore_intero(dimensione);
}

static Valore *archivi_leggi_binario(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                     Posizione pos) {
    const char *percorso = arg_testo(p, np, n, vn, nn, "percorso", 0, NULL, pos);
    char *assoluto = percorso_assoluto(m, percorso);
    FILE *file = fopen(assoluto, "rb");
    if (file == NULL) tm_errore_lancia("TR-0904", pos, NULL, "Il file «%s» non esiste.", percorso);
    fseek(file, 0, SEEK_END);
    long dimensione = ftell(file);
    fseek(file, 0, SEEK_SET);
    Valore *v = tm_valore_nuovo(V_BINARIO);
    v->lunghezza_dati = (size_t)(dimensione > 0 ? dimensione : 0);
    v->dati = tm_alloc(v->lunghezza_dati + 1);
    v->lunghezza_dati = fread(v->dati, 1, v->lunghezza_dati, file);
    fclose(file);
    free(assoluto);
    return v;
}

static Valore *archivi_scrivi_binario(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                      Posizione pos) {
    const char *percorso = arg_testo(p, np, n, vn, nn, "percorso", 0, NULL, pos);
    Valore *dati = arg(p, np, n, vn, nn, "dati", 1, NULL, pos);
    if (dati->tipo != V_BINARIO)
        tm_errore_lancia("TR-0901", pos, NULL, "«scrivi_binario» richiede un valore binario.");
    char *assoluto = percorso_assoluto(m, percorso);
    FILE *file = fopen(assoluto, "wb");
    if (file == NULL)
        tm_errore_lancia("TR-0904", pos, NULL, "Impossibile scrivere «%s».", percorso);
    fwrite(dati->dati, 1, dati->lunghezza_dati, file);
    fclose(file);
    free(assoluto);
    return tm_valore_intero((long long)dati->lunghezza_dati);
}

/* ============================================================================ statistiche esatte */
/*: Serie di valori come testi decimali normalizzati (precisione del linguaggio). */
typedef struct {
    char **valori;
    int quanti;
} SerieDec;

static SerieDec serie_decimale(Motore *m, Valore *collezione, Posizione pos, const char *nome) {
    Valore **elementi = NULL;
    int quanti = elementi_di(m, collezione, &elementi, pos);
    SerieDec serie;
    serie.quanti = quanti;
    serie.valori = tm_alloc(sizeof(char *) * (size_t)(quanti + 1));
    for (int i = 0; i < quanti; i++) {
        if (elementi[i]->tipo != V_INTERO && elementi[i]->tipo != V_DECIMALE &&
            elementi[i]->tipo != V_REALE)
            tm_errore_lancia("TR-0901", pos, NULL,
                             "L'argomento «%s» contiene un valore di tipo %s.", nome,
                             tm_valore_tipo_nome(elementi[i]));
        char buffer[64];
        serie.valori[i] = tm_strdup(decimale_di(elementi[i], buffer, sizeof(buffer)));
    }
    return serie;
}

static void serie_rilascia(SerieDec *serie) {
    for (int i = 0; i < serie->quanti; i++) free(serie->valori[i]);
    free(serie->valori);
    serie->valori = NULL;
    serie->quanti = 0;
}

static int confronta_dec(const void *a, const void *b) {
    return tm_decimale_confronta(*(char *const *)a, *(char *const *)b);
}

static void serie_ordina(SerieDec *serie) {
    qsort(serie->valori, (size_t)serie->quanti, sizeof(char *), confronta_dec);
}

static char *somma_decimale(const SerieDec *serie) {
    char *totale = tm_strdup("0");
    for (int i = 0; i < serie->quanti; i++) {
        char *nuovo = tm_decimale_somma(totale, serie->valori[i]);
        free(totale);
        totale = nuovo;
    }
    return totale;
}

static char *media_decimale(const SerieDec *serie) {
    if (serie->quanti == 0) return tm_strdup("0");
    char *totale = somma_decimale(serie);
    char *divisore = tm_formatta("%d", serie->quanti);
    char *media = tm_decimale_dividi(totale, divisore);
    free(totale);
    free(divisore);
    return media;
}

static char *varianza_decimale(const SerieDec *serie, int correzione) {
    char *media = media_decimale(serie);
    char *somma = tm_strdup("0");
    for (int i = 0; i < serie->quanti; i++) {
        char *scarto = tm_decimale_sottrai(serie->valori[i], media);
        char *quadrato = tm_decimale_moltiplica(scarto, scarto);
        char *nuovo = tm_decimale_somma(somma, quadrato);
        free(scarto);
        free(quadrato);
        free(somma);
        somma = nuovo;
    }
    int divisore = correzione ? serie->quanti - 1 : serie->quanti;
    char *testo = tm_formatta("%d", divisore > 0 ? divisore : 1);
    char *risultato = tm_decimale_dividi(somma, testo);
    free(testo);
    free(somma);
    free(media);
    return risultato;
}

static char *covarianza_decimale(const SerieDec *a, const SerieDec *b, int correzione) {
    char *ma = media_decimale(a);
    char *mb = media_decimale(b);
    char *somma = tm_strdup("0");
    for (int i = 0; i < a->quanti; i++) {
        char *sa = tm_decimale_sottrai(a->valori[i], ma);
        char *sb = tm_decimale_sottrai(b->valori[i], mb);
        char *prodotto = tm_decimale_moltiplica(sa, sb);
        char *nuovo = tm_decimale_somma(somma, prodotto);
        free(sa);
        free(sb);
        free(prodotto);
        free(somma);
        somma = nuovo;
    }
    int divisore = correzione ? a->quanti - 1 : a->quanti;
    char *testo = tm_formatta("%d", divisore > 0 ? divisore : 1);
    char *risultato = tm_decimale_dividi(somma, testo);
    free(testo);
    free(somma);
    free(ma);
    free(mb);
    return risultato;
}

/*: Radice quadrata decimale per bisezione: stabile e convergente a 28 cifre. */
static char *deviazione_decimale(const SerieDec *serie, int correzione) {
    char *varianza = varianza_decimale(serie, correzione);
    char *radice = tm_decimale_radice(varianza, 28);
    free(varianza);
    return radice;
}

/*: Percentile con interpolazione lineare fra ranghi adiacenti (0 ≤ p ≤ 100). */
static char *percentile_decimale(const SerieDec *ordinate, const char *p) {
    int n = ordinate->quanti;
    if (n == 0) return tm_strdup("0");
    if (n == 1) return tm_strdup(ordinate->valori[0]);
    char *ultimo = tm_formatta("%d", n - 1);
    char *prodotto = tm_decimale_moltiplica(p, ultimo);
    char *posizione = tm_decimale_dividi(prodotto, "100");
    free(prodotto);
    free(ultimo);
    char *troncato = tm_decimale_tronca(posizione);
    int inferiore = atoi(troncato);
    if (inferiore < 0) inferiore = 0;
    if (inferiore > n - 1) inferiore = n - 1;
    int superiore = inferiore + 1;
    if (superiore > n - 1) superiore = n - 1;
    char *base = tm_formatta("%d", inferiore);
    char *frazione = tm_decimale_sottrai(posizione, base);
    free(base);
    free(troncato);
    free(posizione);
    if (tm_decimale_e_zero(frazione)) {
        free(frazione);
        return tm_strdup(ordinate->valori[inferiore]);
    }
    char *salto = tm_decimale_sottrai(ordinate->valori[superiore], ordinate->valori[inferiore]);
    char *parte = tm_decimale_moltiplica(salto, frazione);
    char *risultato = tm_decimale_somma(ordinate->valori[inferiore], parte);
    free(salto);
    free(parte);
    free(frazione);
    return risultato;
}

/* ============================================================================ statistiche */
static Valore *stat_media(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                          Posizione pos) {
    Valore *c = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, c, pos, "valori");
    if (serie.quanti == 0) {
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos, NULL, "La media di una serie vuota non è definita.");
    }
    char *media = media_decimale(&serie);
    Valore *risultato = tm_valore_decimale_da_testo(media);
    free(media);
    serie_rilascia(&serie);
    return risultato;
}

static Valore *stat_mediana(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                            Posizione pos) {
    Valore *c = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, c, pos, "valori");
    if (serie.quanti == 0) {
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos, NULL, "La serie è vuota.");
    }
    serie_ordina(&serie);
    char *mediana;
    int n_serie = serie.quanti;
    if (n_serie % 2 == 1) {
        mediana = tm_strdup(serie.valori[n_serie / 2]);
    } else {
        char *somma = tm_decimale_somma(serie.valori[n_serie / 2 - 1], serie.valori[n_serie / 2]);
        mediana = tm_decimale_dividi(somma, "2");
        free(somma);
    }
    Valore *risultato = tm_valore_decimale_da_testo(mediana);
    free(mediana);
    serie_rilascia(&serie);
    return risultato;
}

static Valore *stat_moda(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                         Posizione pos) {
    Valore *c = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, c, pos, "valori");
    if (serie.quanti == 0) {
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos, NULL, "La serie è vuota.");
    }
    serie_ordina(&serie);
    const char *migliore = serie.valori[0];
    int miglior_conteggio = 0;
    int i = 0;
    while (i < serie.quanti) {
        int j = i;
        while (j < serie.quanti && tm_decimale_confronta(serie.valori[j], serie.valori[i]) == 0) j++;
        if (j - i > miglior_conteggio) {
            miglior_conteggio = j - i;
            migliore = serie.valori[i];
        }
        i = j;
    }
    if (miglior_conteggio < 2) {
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos, "La moda esiste quando almeno un valore si ripete.",
                         "La serie non ha una moda: ogni valore compare una sola volta.");
    }
    Valore *risultato = tm_valore_decimale_da_testo(migliore);
    serie_rilascia(&serie);
    return risultato;
}

static Valore *stat_varianza(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                             Posizione pos) {
    Valore *c = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, c, pos, "valori");
    if (serie.quanti == 0) {
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos, NULL, "La serie è vuota.");
    }
    int correzione = 0;
    for (int i = 0; i < nn; i++)
        if (n[i] != NULL && strcmp(n[i], "correzione") == 0 && vn[i]->tipo == V_LOGICO)
            correzione = vn[i]->logico;
    if (np > 1 && p[1]->tipo == V_LOGICO) correzione = p[1]->logico;
    char *varianza = varianza_decimale(&serie, correzione);
    Valore *risultato = tm_valore_decimale_da_testo(varianza);
    free(varianza);
    serie_rilascia(&serie);
    return risultato;
}

static Valore *stat_deviazione(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    Valore *c = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, c, pos, "valori");
    if (serie.quanti == 0) {
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos, NULL, "La serie è vuota.");
    }
    int correzione = 0;
    for (int i = 0; i < nn; i++)
        if (n[i] != NULL && strcmp(n[i], "correzione") == 0 && vn[i]->tipo == V_LOGICO)
            correzione = vn[i]->logico;
    if (np > 1 && p[1]->tipo == V_LOGICO) correzione = p[1]->logico;
    char *deviazione = deviazione_decimale(&serie, correzione);
    Valore *risultato = tm_valore_decimale_da_testo(deviazione);
    free(deviazione);
    serie_rilascia(&serie);
    return risultato;
}

static Valore *stat_minimo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                           Posizione pos) {
    Valore *c = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, c, pos, "valori");
    if (serie.quanti == 0) {
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos, NULL, "La serie è vuota.");
    }
    serie_ordina(&serie);
    Valore *risultato = tm_valore_decimale_da_testo(serie.valori[0]);
    serie_rilascia(&serie);
    return risultato;
}

static Valore *stat_massimo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                            Posizione pos) {
    Valore *c = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, c, pos, "valori");
    if (serie.quanti == 0) {
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos, NULL, "La serie è vuota.");
    }
    serie_ordina(&serie);
    Valore *risultato = tm_valore_decimale_da_testo(serie.valori[serie.quanti - 1]);
    serie_rilascia(&serie);
    return risultato;
}

static Valore *stat_intervallo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    Valore *c = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, c, pos, "valori");
    if (serie.quanti == 0) {
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos, NULL, "La serie è vuota.");
    }
    serie_ordina(&serie);
    char *differenza = tm_decimale_sottrai(serie.valori[serie.quanti - 1], serie.valori[0]);
    Valore *risultato = tm_valore_decimale_da_testo(differenza);
    free(differenza);
    serie_rilascia(&serie);
    return risultato;
}

static Valore *stat_somma_totale(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    Valore *c = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, c, pos, "valori");
    char *totale = somma_decimale(&serie);
    Valore *risultato = tm_valore_decimale_da_testo(totale);
    free(totale);
    serie_rilascia(&serie);
    return risultato;
}

static Valore *stat_percentile(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    Valore *c = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, c, pos, "valori");
    if (serie.quanti == 0) {
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos, NULL, "La serie è vuota.");
    }
    serie_ordina(&serie);
    Valore *pct_valore = arg(p, np, n, vn, nn, "p", 1, NULL, pos);
    char buffer[64];
    const char *pct = decimale_di(pct_valore, buffer, sizeof(buffer));
    char *risultato_testo = percentile_decimale(&serie, pct);
    Valore *risultato = tm_valore_decimale_da_testo(risultato_testo);
    free(risultato_testo);
    serie_rilascia(&serie);
    return risultato;
}

static Valore *stat_quartili(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                             Posizione pos) {
    Valore *c = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, c, pos, "valori");
    if (serie.quanti == 0) {
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos, NULL, "La serie è vuota.");
    }
    serie_ordina(&serie);
    Valore *mappa = tm_valore_mappa();
    const char *nomi[3] = {"q1", "q2", "q3"};
    const char *percentuali[3] = {"25", "50", "75"};
    for (int i = 0; i < 3; i++) {
        char *valore = percentile_decimale(&serie, percentuali[i]);
        tm_valore_aggiungi_voce(mappa, tm_valore_testo(nomi[i]),
                                tm_valore_decimale_da_testo(valore));
        free(valore);
    }
    serie_rilascia(&serie);
    return mappa;
}

static Valore *stat_scarto(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                           Posizione pos) {
    Valore *c = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, c, pos, "valori");
    if (serie.quanti == 0) {
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos, NULL, "La serie è vuota.");
    }
    serie_ordina(&serie);
    char *primo = percentile_decimale(&serie, "25");
    char *terzo = percentile_decimale(&serie, "75");
    char *scarto = tm_decimale_sottrai(terzo, primo);
    Valore *risultato = tm_valore_decimale_da_testo(scarto);
    free(primo);
    free(terzo);
    free(scarto);
    serie_rilascia(&serie);
    return risultato;
}

/* ============================================================================ statistiche bivariate */
/*: Legge due serie della stessa lunghezza come decimali esatti. */
static void due_serie_decimali(Motore *m, Valore *primo, Valore *secondo, SerieDec *a, SerieDec *b,
                               Posizione pos) {
    *a = serie_decimale(m, primo, pos, "primo");
    *b = serie_decimale(m, secondo, pos, "secondo");
    if (a->quanti != b->quanti) {
        int nx = a->quanti, ny = b->quanti;
        serie_rilascia(a);
        serie_rilascia(b);
        tm_errore_lancia("TR-0901", pos, NULL,
                         "Le due serie devono avere la stessa lunghezza (%d e %d).", nx, ny);
    }
}

/*: Correlazione di Pearson fra due serie decimali. */
static char *correlazione_decimale(const SerieDec *a, const SerieDec *b, Posizione pos) {
    char *va = varianza_decimale(a, 0);
    char *vb = varianza_decimale(b, 0);
    if (tm_decimale_e_zero(va) || tm_decimale_e_zero(vb)) {
        free(va);
        free(vb);
        tm_errore_lancia("TR-0901", pos, NULL,
                         "La correlazione non è definita quando una delle due serie è costante.");
    }
    char *cov = covarianza_decimale(a, b, 0);
    char *radice_a = tm_decimale_radice(va, 28);
    char *radice_b = tm_decimale_radice(vb, 28);
    char *prodotto = tm_decimale_moltiplica(radice_a, radice_b);
    char *risultato = tm_decimale_dividi(cov, prodotto);
    free(va);
    free(vb);
    free(cov);
    free(radice_a);
    free(radice_b);
    free(prodotto);
    return risultato;
}

static Valore *stat_covarianza(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    Valore *primo = arg_collezione(p, np, n, vn, nn, "primo", 0, pos);
    Valore *secondo = arg_collezione(p, np, n, vn, nn, "secondo", 1, pos);
    SerieDec a, b;
    due_serie_decimali(m, primo, secondo, &a, &b, pos);
    int correzione = 0;
    for (int i = 0; i < nn; i++)
        if (n[i] != NULL && strcmp(n[i], "correzione") == 0 && vn[i]->tipo == V_LOGICO)
            correzione = vn[i]->logico;
    if (np > 2 && p[2]->tipo == V_LOGICO) correzione = p[2]->logico;
    char *risultato_testo = covarianza_decimale(&a, &b, correzione);
    Valore *risultato = tm_valore_decimale_da_testo(risultato_testo);
    free(risultato_testo);
    serie_rilascia(&a);
    serie_rilascia(&b);
    return risultato;
}

static Valore *stat_correlazione(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    Valore *primo = arg_collezione(p, np, n, vn, nn, "primo", 0, pos);
    Valore *secondo = arg_collezione(p, np, n, vn, nn, "secondo", 1, pos);
    SerieDec a, b;
    due_serie_decimali(m, primo, secondo, &a, &b, pos);
    char *risultato_testo = correlazione_decimale(&a, &b, pos);
    Valore *risultato = tm_valore_decimale_da_testo(risultato_testo);
    free(risultato_testo);
    serie_rilascia(&a);
    serie_rilascia(&b);
    return risultato;
}

static Valore *stat_regressione(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                Posizione pos) {
    Valore *primo = arg_collezione(p, np, n, vn, nn, "primo", 0, pos);
    Valore *secondo = arg_collezione(p, np, n, vn, nn, "secondo", 1, pos);
    SerieDec a, b;
    due_serie_decimali(m, primo, secondo, &a, &b, pos);
    if (a.quanti < 2) {
        serie_rilascia(&a);
        serie_rilascia(&b);
        tm_errore_lancia("TR-0901", pos, NULL,
                         "La regressione lineare richiede almeno due coppie di valori.");
    }
    char *varianza_a = varianza_decimale(&a, 0);
    if (tm_decimale_e_zero(varianza_a)) {
        free(varianza_a);
        serie_rilascia(&a);
        serie_rilascia(&b);
        tm_errore_lancia("TR-0901", pos, "La pendenza richiede che i valori di x cambino.",
                         "La regressione lineare non è definita quando la prima serie è costante.");
    }
    char *cov = covarianza_decimale(&a, &b, 0);
    char *pendenza = tm_decimale_dividi(cov, varianza_a);
    char *media_b = media_decimale(&b);
    char *media_a = media_decimale(&a);
    char *prodotto = tm_decimale_moltiplica(pendenza, media_a);
    char *intercetta = tm_decimale_sottrai(media_b, prodotto);
    char *coefficiente = correlazione_decimale(&a, &b, pos);
    char *r_quadro = tm_decimale_moltiplica(coefficiente, coefficiente);
    Valore *mappa = tm_valore_mappa();
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("pendenza"),
                            tm_valore_decimale_da_testo(pendenza));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("intercetta"),
                            tm_valore_decimale_da_testo(intercetta));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("r_quadro"),
                            tm_valore_decimale_da_testo(r_quadro));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("correlazione"),
                            tm_valore_decimale_da_testo(coefficiente));
    free(varianza_a);
    free(cov);
    free(pendenza);
    free(media_a);
    free(media_b);
    free(prodotto);
    free(intercetta);
    free(coefficiente);
    free(r_quadro);
    serie_rilascia(&a);
    serie_rilascia(&b);
    return mappa;
}

static Valore *stat_istogramma(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    Valore *collezione = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, collezione, pos, "valori");
    int classi = (int)arg_intero(p, np, n, vn, nn, "classi", 1, 1, pos);
    if (classi <= 0) {
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos, "Usare per esempio classi: 5.",
                         "Il numero di classi deve essere positivo, non %d.", classi);
    }
    Valore *lista = tm_valore_lista();
    if (serie.quanti == 0) {
        serie_rilascia(&serie);
        return lista;
    }
    serie_ordina(&serie);
    const char *minimo = serie.valori[0];
    const char *massimo = serie.valori[serie.quanti - 1];
    if (tm_decimale_confronta(minimo, massimo) == 0) {
        Valore *blocco = tm_valore_mappa();
        tm_valore_aggiungi_voce(blocco, tm_valore_testo("da"),
                                tm_valore_decimale_da_testo(minimo));
        tm_valore_aggiungi_voce(blocco, tm_valore_testo("a"),
                                tm_valore_decimale_da_testo(massimo));
        tm_valore_aggiungi_voce(blocco, tm_valore_testo("conteggio"),
                                tm_valore_intero(serie.quanti));
        tm_valore_aggiungi_elemento(lista, blocco);
        serie_rilascia(&serie);
        return lista;
    }
    char *scarto = tm_decimale_sottrai(massimo, minimo);
    char *testo_classi = tm_formatta("%d", classi);
    char *ampiezza = tm_decimale_dividi(scarto, testo_classi);
    int *conteggi = tm_alloc(sizeof(int) * (size_t)classi);
    for (int i = 0; i < serie.quanti; i++) {
        char *differenza = tm_decimale_sottrai(serie.valori[i], minimo);
        char *quoziente = tm_decimale_dividi(differenza, ampiezza);
        char *troncato = tm_decimale_tronca(quoziente);
        int indice = atoi(troncato);
        if (indice >= classi) indice = classi - 1;
        if (indice < 0) indice = 0;
        conteggi[indice]++;
        free(differenza);
        free(quoziente);
        free(troncato);
    }
    for (int i = 0; i < classi; i++) {
        char *indice_testo = tm_formatta("%d", i);
        char *prodotto = tm_decimale_moltiplica(ampiezza, indice_testo);
        char *da = tm_decimale_somma(minimo, prodotto);
        char *indice_successivo = tm_formatta("%d", i + 1);
        char *prodotto_successivo = tm_decimale_moltiplica(ampiezza, indice_successivo);
        char *a = (i == classi - 1) ? tm_strdup(massimo)
                                    : tm_decimale_somma(minimo, prodotto_successivo);
        Valore *blocco = tm_valore_mappa();
        tm_valore_aggiungi_voce(blocco, tm_valore_testo("da"), tm_valore_decimale_da_testo(da));
        tm_valore_aggiungi_voce(blocco, tm_valore_testo("a"), tm_valore_decimale_da_testo(a));
        tm_valore_aggiungi_voce(blocco, tm_valore_testo("conteggio"), tm_valore_intero(conteggi[i]));
        tm_valore_aggiungi_elemento(lista, blocco);
        free(indice_testo);
        free(prodotto);
        free(da);
        free(indice_successivo);
        free(prodotto_successivo);
        free(a);
    }
    free(conteggi);
    free(scarto);
    free(testo_classi);
    free(ampiezza);
    serie_rilascia(&serie);
    return lista;
}

static Valore *stat_frequenze(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    Valore *collezione = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, collezione, pos, "valori");
    serie_ordina(&serie);
    Valore *mappa = tm_valore_mappa();
    int i = 0;
    while (i < serie.quanti) {
        int j = i;
        while (j < serie.quanti && tm_decimale_confronta(serie.valori[j], serie.valori[i]) == 0) j++;
        tm_valore_aggiungi_voce(mappa, tm_valore_decimale_da_testo(serie.valori[i]),
                                tm_valore_intero(j - i));
        i = j;
    }
    serie_rilascia(&serie);
    return mappa;
}

static Valore *stat_normalizza(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    Valore *collezione = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, collezione, pos, "valori");
    char *media = media_decimale(&serie);
    char *deviazione = deviazione_decimale(&serie, 0);
    if (tm_decimale_e_zero(deviazione)) {
        free(media);
        free(deviazione);
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos,
                         "La deviazione standard è zero: servono valori diversi fra loro.",
                         "Non è possibile normalizzare una serie in cui tutti i valori sono "
                         "uguali.");
    }
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < serie.quanti; i++) {
        char *scarto = tm_decimale_sottrai(serie.valori[i], media);
        char *valore = tm_decimale_dividi(scarto, deviazione);
        tm_valore_aggiungi_elemento(lista, tm_valore_decimale_da_testo(valore));
        free(scarto);
        free(valore);
    }
    free(media);
    free(deviazione);
    serie_rilascia(&serie);
    return lista;
}

static Valore *stat_standardizza(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    Valore *collezione = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, collezione, pos, "valori");
    if (serie.quanti == 0) {
        serie_rilascia(&serie);
        return tm_valore_lista();
    }
    serie_ordina(&serie);
    const char *minimo = serie.valori[0];
    const char *massimo = serie.valori[serie.quanti - 1];
    if (tm_decimale_confronta(minimo, massimo) == 0) {
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos, "L'intervallo è nullo: servono valori diversi fra loro.",
                         "Non è possibile standardizzare una serie in cui tutti i valori sono "
                         "uguali.");
    }
    /* l'ordine dei valori di ritorno è quello della serie originale: la si rilegge */
    SerieDec originale = serie_decimale(m, collezione, pos, "valori");
    char *ampiezza = tm_decimale_sottrai(massimo, minimo);
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < originale.quanti; i++) {
        char *differenza = tm_decimale_sottrai(originale.valori[i], minimo);
        char *valore = tm_decimale_dividi(differenza, ampiezza);
        tm_valore_aggiungi_elemento(lista, tm_valore_decimale_da_testo(valore));
        free(differenza);
        free(valore);
    }
    free(ampiezza);
    serie_rilascia(&originale);
    serie_rilascia(&serie);
    return lista;
}

static Valore *stat_media_mobile(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    Valore *collezione = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, collezione, pos, "valori");
    int finestra = (int)arg_intero(p, np, n, vn, nn, "finestra", 1, 1, pos);
    if (finestra <= 0 || finestra > serie.quanti) {
        int quanti = serie.quanti;
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos, "Ridurre la finestra oppure aggiungere valori alla serie.",
                         "La finestra (%d) non è valida per una serie di %d valori.", finestra,
                         quanti);
    }
    Valore *lista = tm_valore_lista();
    char *testo_finestra = tm_formatta("%d", finestra);
    for (int inizio = 0; inizio + finestra <= serie.quanti; inizio++) {
        char *somma = tm_strdup("0");
        for (int k = 0; k < finestra; k++) {
            char *nuovo = tm_decimale_somma(somma, serie.valori[inizio + k]);
            free(somma);
            somma = nuovo;
        }
        char *media = tm_decimale_dividi(somma, testo_finestra);
        tm_valore_aggiungi_elemento(lista, tm_valore_decimale_da_testo(media));
        free(somma);
        free(media);
    }
    free(testo_finestra);
    serie_rilascia(&serie);
    return lista;
}

static Valore *stat_somma_mobile(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    Valore *collezione = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, collezione, pos, "valori");
    int finestra = (int)arg_intero(p, np, n, vn, nn, "finestra", 1, 1, pos);
    if (finestra <= 0 || finestra > serie.quanti) {
        int quanti = serie.quanti;
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos, "Ridurre la finestra oppure aggiungere valori alla serie.",
                         "La finestra (%d) non è valida per una serie di %d valori.", finestra,
                         quanti);
    }
    Valore *lista = tm_valore_lista();
    for (int inizio = 0; inizio + finestra <= serie.quanti; inizio++) {
        char *somma = tm_strdup("0");
        for (int k = 0; k < finestra; k++) {
            char *nuovo = tm_decimale_somma(somma, serie.valori[inizio + k]);
            free(somma);
            somma = nuovo;
        }
        tm_valore_aggiungi_elemento(lista, tm_valore_decimale_da_testo(somma));
        free(somma);
    }
    serie_rilascia(&serie);
    return lista;
}

static Valore *stat_tendenza(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                             Posizione pos) {
    Valore *collezione = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, collezione, pos, "valori");
    if (serie.quanti < 2) {
        serie_rilascia(&serie);
        tm_errore_lancia("TR-0901", pos, "Aggiungere almeno un'altra osservazione alla serie.",
                         "«tendenza» richiede almeno due valori.");
    }
    SerieDec ascisse;
    ascisse.quanti = serie.quanti;
    ascisse.valori = tm_alloc(sizeof(char *) * (size_t)serie.quanti);
    for (int i = 0; i < serie.quanti; i++) ascisse.valori[i] = tm_formatta("%d", i);
    char *varianza_ascisse = varianza_decimale(&ascisse, 0);
    char *cov = covarianza_decimale(&ascisse, &serie, 0);
    char *pendenza = tm_decimale_dividi(cov, varianza_ascisse);
    char *coefficiente = correlazione_decimale(&ascisse, &serie, pos);
    char *ultimo = tm_strdup(serie.valori[serie.quanti - 1]);
    char *primo = tm_strdup(serie.valori[0]);
    char *variazione = tm_decimale_sottrai(ultimo, primo);
    char *r_quadro = tm_decimale_moltiplica(coefficiente, coefficiente);
    int segno = tm_decimale_confronta(pendenza, "0");
    const char *direzione = segno > 0 ? "crescente" : (segno < 0 ? "decrescente" : "stabile");
    Valore *mappa = tm_valore_mappa();
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("direzione"), tm_valore_testo(direzione));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("pendenza"),
                            tm_valore_decimale_da_testo(pendenza));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("variazione_totale"),
                            tm_valore_decimale_da_testo(variazione));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("primo"),
                            tm_valore_decimale_da_testo(primo));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("ultimo"),
                            tm_valore_decimale_da_testo(ultimo));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("r_quadro"),
                            tm_valore_decimale_da_testo(r_quadro));
    free(varianza_ascisse);
    free(cov);
    free(pendenza);
    free(coefficiente);
    free(ultimo);
    free(primo);
    free(variazione);
    free(r_quadro);
    serie_rilascia(&ascisse);
    serie_rilascia(&serie);
    return mappa;
}

static Valore *stat_outlier(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                            Posizione pos) {
    Valore *collezione = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec originale = serie_decimale(m, collezione, pos, "valori");
    SerieDec ordinati;
    ordinati.quanti = originale.quanti;
    ordinati.valori = tm_alloc(sizeof(char *) * (size_t)(originale.quanti + 1));
    for (int i = 0; i < originale.quanti; i++) ordinati.valori[i] = tm_strdup(originale.valori[i]);
    serie_ordina(&ordinati);
    Valore *lista = tm_valore_lista();
    if (ordinati.quanti > 0) {
        char *primo = percentile_decimale(&ordinati, "25");
        char *terzo = percentile_decimale(&ordinati, "75");
        char *scarto = tm_decimale_sottrai(terzo, primo);
        char *margine = tm_decimale_moltiplica("1.5", scarto);
        char *limite_inferiore = tm_decimale_sottrai(primo, margine);
        char *limite_superiore = tm_decimale_somma(terzo, margine);
        for (int i = 0; i < originale.quanti; i++) {
            if (tm_decimale_confronta(originale.valori[i], limite_inferiore) < 0 ||
                tm_decimale_confronta(originale.valori[i], limite_superiore) > 0)
                tm_valore_aggiungi_elemento(lista,
                                            tm_valore_decimale_da_testo(originale.valori[i]));
        }
        free(primo);
        free(terzo);
        free(scarto);
        free(margine);
        free(limite_inferiore);
        free(limite_superiore);
    }
    serie_rilascia(&ordinati);
    serie_rilascia(&originale);
    return lista;
}

static Valore *stat_riepilogo_completo(Motore *m, Valore **p, int np, char **n, Valore **vn,
                                       int nn, Posizione pos) {
    Valore *collezione = arg_collezione(p, np, n, vn, nn, "valori", 0, pos);
    SerieDec serie = serie_decimale(m, collezione, pos, "valori");
    Valore *mappa = tm_valore_mappa();
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("numerosita"),
                            tm_valore_intero(serie.quanti));
    if (serie.quanti == 0) {
        serie_rilascia(&serie);
        return mappa;
    }
    char *somma = somma_decimale(&serie);
    char *media = media_decimale(&serie);
    char *varianza = varianza_decimale(&serie, 0);
    char *deviazione = deviazione_decimale(&serie, 0);
    SerieDec ordinati;
    ordinati.quanti = serie.quanti;
    ordinati.valori = tm_alloc(sizeof(char *) * (size_t)(serie.quanti + 1));
    for (int i = 0; i < serie.quanti; i++) ordinati.valori[i] = tm_strdup(serie.valori[i]);
    serie_ordina(&ordinati);
    char *q1 = percentile_decimale(&ordinati, "25");
    char *mediana = percentile_decimale(&ordinati, "50");
    char *q3 = percentile_decimale(&ordinati, "75");
    char *scarto = tm_decimale_sottrai(q3, q1);
    const char *minimo = ordinati.valori[0];
    const char *massimo = ordinati.valori[ordinati.quanti - 1];
    char *intervallo = tm_decimale_sottrai(massimo, minimo);
    /* moda: valore più frequente; se nessuno si ripete il campo vale nullo */
    const char *moda = NULL;
    int miglior_conteggio = 0;
    int i = 0;
    while (i < ordinati.quanti) {
        int j = i;
        while (j < ordinati.quanti && tm_decimale_confronta(ordinati.valori[j], ordinati.valori[i]) == 0)
            j++;
        if (j - i > miglior_conteggio) {
            miglior_conteggio = j - i;
            moda = ordinati.valori[i];
        }
        i = j;
    }
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("somma"), tm_valore_decimale_da_testo(somma));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("media"), tm_valore_decimale_da_testo(media));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("mediana"),
                            tm_valore_decimale_da_testo(mediana));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("moda"),
                            (miglior_conteggio >= 2 && moda != NULL)
                                ? tm_valore_decimale_da_testo(moda)
                                : tm_valore_nullo());
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("varianza"),
                            tm_valore_decimale_da_testo(varianza));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("deviazione_standard"),
                            tm_valore_decimale_da_testo(deviazione));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("minimo"),
                            tm_valore_decimale_da_testo(minimo));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("massimo"),
                            tm_valore_decimale_da_testo(massimo));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("intervallo"),
                            tm_valore_decimale_da_testo(intervallo));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("q1"), tm_valore_decimale_da_testo(q1));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("q3"), tm_valore_decimale_da_testo(q3));
    tm_valore_aggiungi_voce(mappa, tm_valore_testo("scarto_interquartile"),
                            tm_valore_decimale_da_testo(scarto));
    free(somma);
    free(media);
    free(varianza);
    free(deviazione);
    free(q1);
    free(mediana);
    free(q3);
    free(scarto);
    free(intervallo);
    serie_rilascia(&ordinati);
    serie_rilascia(&serie);
    return mappa;
}

/* ============================================================================ risorse */
typedef struct {
    FILE *file;
    char *percorso;
} Maniglia;

static Valore *archivi_apri(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                            Posizione pos) {
    const char *percorso = arg_testo(p, np, n, vn, nn, "percorso", 0, NULL, pos);
    const char *modalita = arg_testo(p, np, n, vn, nn, "modalità", 1, "lettura", pos);
    const char *modo = "r";
    if (strcmp(modalita, "scrittura") == 0) modo = "w";
    else if (strcmp(modalita, "accoda") == 0) modo = "a";
    else if (strcmp(modalita, "lettura") != 0)
        tm_errore_lancia("TR-0901", pos,
                         "Le modalità ammesse sono: lettura, scrittura, accoda.",
                         "Modalità «%s» non valida.", modalita);
    char *assoluto = percorso_assoluto(m, percorso);
    FILE *file = fopen(assoluto, modo);
    if (file == NULL) {
        tm_errore_lancia("TR-0904", pos, "Controllare che il file esista e sia leggibile.",
                         "Impossibile aprire «%s».", percorso);
    }
    Maniglia *maniglia = tm_alloc(sizeof(Maniglia));
    maniglia->file = file;
    maniglia->percorso = tm_strdup(percorso);
    Valore *risorsa = tm_valore_nuovo(V_RISORSA);
    risorsa->nome = tm_strdup(percorso);
    risorsa->dati_esterni = maniglia;
    free(assoluto);
    return risorsa;
}

static Maniglia *maniglia_di(Valore *risorsa, Posizione pos) {
    if (risorsa == NULL || risorsa->tipo != V_RISORSA || risorsa->dati_esterni == NULL)
        tm_errore_lancia("TR-0901", pos, NULL, "«%s» richiede una risorsa aperta.",
                         "risorsa");
    if (risorsa->logico)
        tm_errore_lancia("TR-0604", pos, "Aprire una nuova risorsa prima di usarla di nuovo.",
                         "La risorsa «%s» è già stata chiusa.", risorsa->nome);
    return (Maniglia *)risorsa->dati_esterni;
}

static Valore *archivi_leggi_da(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    (void)m;
    Valore *risorsa = arg(p, np, n, vn, nn, "risorsa", 0, NULL, pos);
    Maniglia *maniglia = maniglia_di(risorsa, pos);
    fseek(maniglia->file, 0, SEEK_END);
    long dimensione = ftell(maniglia->file);
    fseek(maniglia->file, 0, SEEK_SET);
    char *contenuto = tm_alloc((size_t)(dimensione > 0 ? dimensione : 0) + 1);
    size_t letti = fread(contenuto, 1, (size_t)(dimensione > 0 ? dimensione : 0), maniglia->file);
    contenuto[letti] = '\0';
    Valore *v = tm_valore_testo(contenuto);
    free(contenuto);
    return v;
}

static Valore *archivi_scrivi_in(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    (void)m;
    Valore *risorsa = arg(p, np, n, vn, nn, "risorsa", 0, NULL, pos);
    Valore *contenuto = arg(p, np, n, vn, nn, "testo", 1, NULL, pos);
    Maniglia *maniglia = maniglia_di(risorsa, pos);
    char *testo = tm_valore_testo_di(contenuto);
    size_t scritti = fwrite(testo, 1, strlen(testo), maniglia->file);
    free(testo);
    return tm_valore_intero((long long)scritti);
}

static Valore *archivi_chiudi_risorsa(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                      Posizione pos) {
    (void)m;
    Valore *risorsa = arg(p, np, n, vn, nn, "risorsa", 0, NULL, pos);
    if (risorsa == NULL || risorsa->tipo != V_RISORSA)
        tm_errore_lancia("TR-0901", pos, NULL, "«chiudi_risorsa» richiede una risorsa.");
    if (!risorsa->logico && risorsa->dati_esterni != NULL) {
        Maniglia *maniglia = (Maniglia *)risorsa->dati_esterni;
        if (maniglia->file != NULL) fclose(maniglia->file);
        maniglia->file = NULL;
        risorsa->logico = 1;
    }
    return tm_valore_nullo();
}

/* ============================================================================ CSV */
/* ============================================================================ JSON minimale */
/*: Serializza un valore Trama in JSON (indentazione 2 spazi come il riferimento). */
static void json_scrivi(Valore *v, char **buffer, size_t *lunghezza, size_t *capacita, int livello,
                        int indentazione);

static void json_aggiungi(char **buffer, size_t *lunghezza, size_t *capacita, const char *testo) {
    size_t n = strlen(testo);
    if (*lunghezza + n + 1 > *capacita) {
        while (*lunghezza + n + 1 > *capacita) *capacita = *capacita ? *capacita * 2 : 128;
        *buffer = tm_realloc(*buffer, *capacita);
    }
    memcpy(*buffer + *lunghezza, testo, n + 1);
    *lunghezza += n;
}

static void json_indenta(char **buffer, size_t *lunghezza, size_t *capacita, int livello) {
    json_aggiungi(buffer, lunghezza, capacita, "\n");
    for (int i = 0; i < livello; i++) json_aggiungi(buffer, lunghezza, capacita, "  ");
}

static void json_stringa(const char *testo, char **buffer, size_t *lunghezza, size_t *capacita) {
    json_aggiungi(buffer, lunghezza, capacita, "\"");
    for (const unsigned char *p = (const unsigned char *)testo; *p; p++) {
        char pezzo[16];
        switch (*p) {
            case '"': json_aggiungi(buffer, lunghezza, capacita, "\\\""); break;
            case '\\': json_aggiungi(buffer, lunghezza, capacita, "\\\\"); break;
            case '\n': json_aggiungi(buffer, lunghezza, capacita, "\\n"); break;
            case '\r': json_aggiungi(buffer, lunghezza, capacita, "\\r"); break;
            case '\t': json_aggiungi(buffer, lunghezza, capacita, "\\t"); break;
            default:
                if (*p < 0x20) {
                    snprintf(pezzo, sizeof(pezzo), "\\u%04x", *p);
                    json_aggiungi(buffer, lunghezza, capacita, pezzo);
                } else {
                    pezzo[0] = (char)*p;
                    pezzo[1] = '\0';
                    json_aggiungi(buffer, lunghezza, capacita, pezzo);
                }
                break;
        }
    }
    json_aggiungi(buffer, lunghezza, capacita, "\"");
}

static void json_scrivi(Valore *v, char **buffer, size_t *lunghezza, size_t *capacita, int livello,
                        int indentazione) {
    char numero[64];
    if (v == NULL) {
        json_aggiungi(buffer, lunghezza, capacita, "null");
        return;
    }
    switch (v->tipo) {
        case V_NULLO:
            json_aggiungi(buffer, lunghezza, capacita, "null");
            return;
        case V_LOGICO:
            json_aggiungi(buffer, lunghezza, capacita, v->logico ? "true" : "false");
            return;
        case V_INTERO:
            snprintf(numero, sizeof(numero), "%lld", v->intero);
            json_aggiungi(buffer, lunghezza, capacita, numero);
            return;
        case V_DECIMALE:
        case V_REALE: {
            char buffer_num[64];
            const char *testo = v->tipo == V_DECIMALE
                                    ? v->decimale
                                    : (snprintf(buffer_num, sizeof(buffer_num), "%.17g", v->reale),
                                       buffer_num);
            snprintf(numero, sizeof(numero), "%s", testo);
            json_aggiungi(buffer, lunghezza, capacita, numero);
            return;
        }
        case V_TESTO:
            json_stringa(v->testo ? v->testo : "", buffer, lunghezza, capacita);
            return;
        case V_LISTA:
        case V_TUPLA:
        case V_INSIEME: {
            json_aggiungi(buffer, lunghezza, capacita, "[");
            for (int i = 0; i < v->quanti_elementi; i++) {
                if (i) json_aggiungi(buffer, lunghezza, capacita, ",");
                if (indentazione > 0) json_indenta(buffer, lunghezza, capacita, livello + 1);
                json_scrivi(v->elementi[i], buffer, lunghezza, capacita, livello + 1, indentazione);
            }
            if (indentazione > 0 && v->quanti_elementi > 0)
                json_indenta(buffer, lunghezza, capacita, livello);
            json_aggiungi(buffer, lunghezza, capacita, "]");
            return;
        }
        case V_MAPPA:
        case V_STRUTTURA: {
            json_aggiungi(buffer, lunghezza, capacita, "{");
            for (int i = 0; i < v->quante_voci; i++) {
                if (i) json_aggiungi(buffer, lunghezza, capacita, ",");
                if (indentazione > 0) json_indenta(buffer, lunghezza, capacita, livello + 1);
                char *chiave = tm_valore_testo_di(v->voci[i].chiave);
                json_stringa(chiave, buffer, lunghezza, capacita);
                free(chiave);
                json_aggiungi(buffer, lunghezza, capacita, indentazione > 0 ? ": " : ":");
                json_scrivi(v->voci[i].valore, buffer, lunghezza, capacita, livello + 1,
                            indentazione);
            }
            if (indentazione > 0 && v->quante_voci > 0)
                json_indenta(buffer, lunghezza, capacita, livello);
            json_aggiungi(buffer, lunghezza, capacita, "}");
            return;
        }
        default: {
            /* altri valori si serializzano come testo, come fa il riferimento */
            char *testo = tm_valore_testo_di(v);
            json_stringa(testo, buffer, lunghezza, capacita);
            free(testo);
            return;
        }
    }
}

/*: Parser JSON minimale: oggetti, array, stringhe, numeri, booleani e null. */
typedef struct {
    const char *p;
    Posizione posizione;
} LettoreJson;

static void json_spazi(LettoreJson *l) {
    while (*l->p == ' ' || *l->p == '\t' || *l->p == '\n' || *l->p == '\r') l->p++;
}

static Valore *json_valore(LettoreJson *l);

static Valore *json_stringa_valore(LettoreJson *l) {
    l->p++; /* " */
    size_t capacita = 64, lunghezza = 0;
    char *buffer = tm_alloc(capacita);
    while (*l->p && *l->p != '"') {
        char c = *l->p++;
        if (c == '\\') {
            char e = *l->p++;
            switch (e) {
                case 'n': c = '\n'; break;
                case 't': c = '\t'; break;
                case 'r': c = '\r'; break;
                case 'b': c = '\b'; break;
                case 'f': c = '\f'; break;
                case 'u': {
                    char cifre[8];
                    int k = 0;
                    while (k < 4 && *l->p) cifre[k++] = *l->p++;
                    cifre[k] = '\0';
                    uint32_t codice = (uint32_t)strtoul(cifre, NULL, 16);
                    size_t n = 0, cap = capacita - lunghezza;
                    char *b = tm_alloc(8);
                    char *puntatore = b;
                    size_t quanti = 0, cap_b = 8;
                    tm_utf8_aggiungi(&puntatore, &quanti, &cap_b, codice);
                    if (puntatore != b) {
                        memcpy(b, puntatore, quanti + 1);
                        free(puntatore);
                    }
                    if (lunghezza + quanti + 1 > capacita) {
                        while (lunghezza + quanti + 1 > capacita) capacita *= 2;
                        buffer = tm_realloc(buffer, capacita);
                    }
                    memcpy(buffer + lunghezza, b, quanti);
                    lunghezza += quanti;
                    buffer[lunghezza] = '\0';
                    free(b);
                    (void)n;
                    (void)cap;
                    continue;
                }
                default: c = e; break;
            }
        }
        if (lunghezza + 2 > capacita) {
            capacita *= 2;
            buffer = tm_realloc(buffer, capacita);
        }
        buffer[lunghezza++] = c;
        buffer[lunghezza] = '\0';
    }
    if (*l->p == '"') l->p++;
    Valore *v = tm_valore_testo(buffer);
    free(buffer);
    return v;
}

static Valore *json_valore(LettoreJson *l) {
    json_spazi(l);
    if (*l->p == '{') {
        l->p++;
        Valore *mappa = tm_valore_mappa();
        json_spazi(l);
        if (*l->p == '}') {
            l->p++;
            return mappa;
        }
        while (*l->p) {
            json_spazi(l);
            if (*l->p != '"') break;
            Valore *chiave = json_stringa_valore(l);
            json_spazi(l);
            if (*l->p == ':') l->p++;
            Valore *valore = json_valore(l);
            tm_valore_aggiungi_voce(mappa, chiave, valore);
            json_spazi(l);
            if (*l->p == ',') {
                l->p++;
                continue;
            }
            if (*l->p == '}') l->p++;
            break;
        }
        return mappa;
    }
    if (*l->p == '[') {
        l->p++;
        Valore *lista = tm_valore_lista();
        json_spazi(l);
        if (*l->p == ']') {
            l->p++;
            return lista;
        }
        while (*l->p) {
            tm_valore_aggiungi_elemento(lista, json_valore(l));
            json_spazi(l);
            if (*l->p == ',') {
                l->p++;
                continue;
            }
            if (*l->p == ']') l->p++;
            break;
        }
        return lista;
    }
    if (*l->p == '"') return json_stringa_valore(l);
    if (strncmp(l->p, "true", 4) == 0) {
        l->p += 4;
        return tm_valore_logico(1);
    }
    if (strncmp(l->p, "false", 5) == 0) {
        l->p += 5;
        return tm_valore_logico(0);
    }
    if (strncmp(l->p, "null", 4) == 0) {
        l->p += 4;
        return tm_valore_nullo();
    }
    {
        char *fine = NULL;
        const char *inizio = l->p;
        if (*l->p == '-' || (*l->p >= '0' && *l->p <= '9')) {
            long long intero = strtoll(l->p, &fine, 10);
            int decimale = 0;
            const char *controllo = fine;
            if (*controllo == '.' || *controllo == 'e' || *controllo == 'E') decimale = 1;
            if (!decimale && fine != inizio) {
                l->p = fine;
                return tm_valore_intero(intero);
            }
            double reale = strtod(l->p, &fine);
            if (fine != inizio) {
                char buffer[64];
                snprintf(buffer, sizeof(buffer), "%.17g", reale);
                l->p = fine;
                return tm_valore_decimale_da_testo(buffer);
            }
        }
        l->p++;
        return tm_valore_nullo();
    }
}

static Valore *archivi_a_json(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    (void)m;
    Valore *valore = arg(p, np, n, vn, nn, "valore", 0, tm_valore_nullo(), pos);
    /* il riferimento usa 2 spazi di indentazione come predefinito */
    long long indentazione = 2;
    if (np > 1) indentazione = (long long)tm_valore_a_reale(p[1], pos);
    for (int i = 0; i < nn; i++)
        if (n[i] != NULL && strcmp(n[i], "indentazione") == 0)
            indentazione = (long long)tm_valore_a_reale(vn[i], pos);
    if (indentazione < 0) indentazione = 0;
    size_t capacita = 256, lunghezza = 0;
    char *buffer = tm_alloc(capacita);
    buffer[0] = '\0';
    json_scrivi(valore, &buffer, &lunghezza, &capacita, 0, (int)indentazione);
    Valore *risultato = tm_valore_testo(buffer);
    free(buffer);
    return risultato;
}

static Valore *archivi_da_json(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    (void)m;
    const char *testo = arg_testo(p, np, n, vn, nn, "testo", 0, NULL, pos);
    LettoreJson lettore;
    lettore.p = testo;
    lettore.posizione = pos;
    Valore *valore = json_valore(&lettore);
    return valore;
}

static Valore *archivi_leggi_json(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                  Posizione pos) {
    Valore *testo = archivi_leggi(m, p, np, n, vn, nn, pos);
    LettoreJson lettore;
    lettore.p = testo->testo;
    lettore.posizione = pos;
    return json_valore(&lettore);
}

static Valore *archivi_scrivi_json(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                   Posizione pos) {
    const char *percorso = arg_testo(p, np, n, vn, nn, "percorso", 0, NULL, pos);
    Valore *valore = arg(p, np, n, vn, nn, "valore", 1, tm_valore_nullo(), pos);
    size_t capacita = 256, lunghezza = 0;
    char *buffer = tm_alloc(capacita);
    buffer[0] = '\0';
    json_scrivi(valore, &buffer, &lunghezza, &capacita, 0, 2);
    char *assoluto = percorso_assoluto(m, percorso);
    FILE *file = fopen(assoluto, "w");
    if (file == NULL) {
        free(buffer);
        free(assoluto);
        tm_errore_lancia("TR-0904", pos, NULL, "Impossibile scrivere «%s».", percorso);
    }
    fputs(buffer, file);
    fgetc(file);
    fclose(file);
    free(buffer);
    free(assoluto);
    return tm_valore_nullo();
}

static Valore *archivi_copia(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                             Posizione pos) {
    const char *origine = arg_testo(p, np, n, vn, nn, "origine", 0, NULL, pos);
    const char *destinazione = arg_testo(p, np, n, vn, nn, "destinazione", 1, NULL, pos);
    char *da = percorso_assoluto(m, origine);
    char *a = percorso_assoluto(m, destinazione);
    FILE *sorgente = fopen(da, "rb");
    if (sorgente == NULL) {
        free(da);
        free(a);
        tm_errore_lancia("TR-0904", pos, NULL, "Impossibile aprire «%s».", origine);
    }
    FILE *uscita = fopen(a, "wb");
    if (uscita == NULL) {
        fclose(sorgente);
        free(da);
        free(a);
        tm_errore_lancia("TR-0904", pos, NULL, "Impossibile scrivere «%s».", destinazione);
    }
    char blocco[8192];
    size_t letti;
    while ((letti = fread(blocco, 1, sizeof(blocco), sorgente)) > 0)
        fwrite(blocco, 1, letti, uscita);
    fclose(sorgente);
    fclose(uscita);
    Valore *risultato = tm_valore_testo(a);
    free(da);
    free(a);
    return risultato;
}

static Valore *archivi_sposta(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    const char *origine = arg_testo(p, np, n, vn, nn, "origine", 0, NULL, pos);
    const char *destinazione = arg_testo(p, np, n, vn, nn, "destinazione", 1, NULL, pos);
    char *da = percorso_assoluto(m, origine);
    char *a = percorso_assoluto(m, destinazione);
    int esito = rename(da, a);
    free(da);
    if (esito != 0) {
        free(a);
        tm_errore_lancia("TR-0904", pos, NULL, "Spostamento non riuscito: «%s».", origine);
    }
    Valore *risultato = tm_valore_testo(a);
    free(a);
    return risultato;
}

static Valore *archivi_modificato_il(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                     Posizione pos) {
    const char *percorso = arg_testo(p, np, n, vn, nn, "percorso", 0, NULL, pos);
    char *assoluto = percorso_assoluto(m, percorso);
    struct stat info;
    if (stat(assoluto, &info) != 0) {
        free(assoluto);
        tm_errore_lancia("TR-0904", pos, NULL, "Il file «%s» non esiste.", percorso);
    }
    free(assoluto);
    struct tm *locale = localtime(&info.st_mtime);
    Valore *v = tm_valore_nuovo(V_ISTANTE);
    v->testo = tm_formatta("%04d-%02d-%02dT%02d:%02d:%02d", locale->tm_year + 1900,
                           locale->tm_mon + 1, locale->tm_mday, locale->tm_hour, locale->tm_min,
                           locale->tm_sec);
    return v;
}

static Valore *archivi_leggi_csv(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    const char *percorso = arg_testo(p, np, n, vn, nn, "percorso", 0, NULL, pos);
    const char *separatore = arg_testo(p, np, n, vn, nn, "separatore", 1, ",", pos);
    char *assoluto = percorso_assoluto(m, percorso);
    FILE *file = fopen(assoluto, "rb");
    if (file == NULL) tm_errore_lancia("TR-0904", pos, NULL, "Il file «%s» non esiste.", percorso);
    char sep = separatore[0];
    Valore *lista = tm_valore_lista();
    char *riga = NULL;
    size_t capacita = 0;
    ssize_t letti;
    char **intestazioni = NULL;
    int quante_intestazioni = 0;
    /* lettura di una riga CSV con virgolette */
    while ((letti = getline(&riga, &capacita, file)) != -1) {
        while (letti > 0 && (riga[letti - 1] == '\n' || riga[letti - 1] == '\r')) riga[--letti] = '\0';
        char **campi = NULL;
        int quanti_campi = 0, capacita_campi = 0;
        size_t inizio = 0;
        int in_virgolette = 0;
        for (size_t i = 0; i <= (size_t)letti; i++) {
            char c = riga[i];
            if (c == '"') {
                in_virgolette = !in_virgolette;
                continue;
            }
            if ((c == sep && !in_virgolette) || c == '\0') {
                if (quanti_campi == capacita_campi) {
                    capacita_campi = capacita_campi ? capacita_campi * 2 : 8;
                    campi = tm_realloc(campi, sizeof(char *) * (size_t)capacita_campi);
                }
                /* rimuove le virgolette dal campo */
                char *grezzo = tm_strndup(riga + inizio, i - inizio);
                size_t l = strlen(grezzo), usati = 0;
                for (size_t k = 0; k < l; k++)
                    if (grezzo[k] != '"') grezzo[usati++] = grezzo[k];
                grezzo[usati] = '\0';
                campi[quanti_campi++] = grezzo;
                inizio = i + 1;
            }
        }
        if (intestazioni == NULL) {
            intestazioni = campi;
            quante_intestazioni = quanti_campi;
            continue;
        }
        Valore *mappa = tm_valore_mappa();
        for (int i = 0; i < quante_intestazioni; i++) {
            const char *valore = i < quanti_campi ? campi[i] : "";
            tm_valore_aggiungi_voce(mappa, tm_valore_testo(intestazioni[i]),
                                    tm_valore_testo(valore));
        }
        for (int i = 0; i < quanti_campi; i++) free(campi[i]);
        free(campi);
        tm_valore_aggiungi_elemento(lista, mappa);
    }
    for (int i = 0; i < quante_intestazioni; i++) free(intestazioni[i]);
    free(intestazioni);
    free(riga);
    fclose(file);
    free(assoluto);
    return lista;
}

static Valore *archivi_scrivi_csv(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                  Posizione pos) {
    const char *percorso = arg_testo(p, np, n, vn, nn, "percorso", 0, NULL, pos);
    Valore *righe = arg_collezione(p, np, n, vn, nn, "righe", 1, pos);
    const char *separatore = arg_testo(p, np, n, vn, nn, "separatore", 2, ",", pos);
    char *assoluto = percorso_assoluto(m, percorso);
    FILE *file = fopen(assoluto, "w");
    if (file == NULL) tm_errore_lancia("TR-0904", pos, NULL, "Impossibile scrivere «%s».",
                                       percorso);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, righe, &elementi, pos);
    /* intestazioni: chiavi della prima mappa */
    if (quanti > 0 && elementi[0]->tipo == V_MAPPA) {
        for (int i = 0; i < elementi[0]->quante_voci; i++) {
            if (i) fputc(separatore[0], file);
            char *chiave = tm_valore_testo_di(elementi[0]->voci[i].chiave);
            fputs(chiave, file);
            free(chiave);
        }
        fputc('\n', file);
        for (int r = 0; r < quanti; r++) {
            for (int i = 0; i < elementi[0]->quante_voci; i++) {
                if (i) fputc(separatore[0], file);
                Valore *valore = tm_mappa_cerca(elementi[r], elementi[0]->voci[i].chiave);
                char *testo = valore ? tm_valore_testo_di(valore) : tm_strdup("");
                fputs(testo, file);
                free(testo);
            }
            fputc('\n', file);
        }
    }
    fclose(file);
    free(assoluto);
    return tm_valore_intero(quanti);
}

/* ============================================================================ sistema */
static Valore *sistema_argomenti(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    (void)p;
    (void)np;
    (void)n;
    (void)vn;
    (void)nn;
    (void)pos;
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < m->quanti_argomenti; i++)
        tm_valore_aggiungi_elemento(lista, tm_valore_testo(m->argomenti[i]));
    return lista;
}

static Valore *sistema_cartella_lavoro(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                       Posizione pos) {
    (void)p;
    (void)np;
    (void)n;
    (void)vn;
    (void)nn;
    (void)pos;
    return tm_valore_testo(m->cartella_lavoro ? m->cartella_lavoro : ".");
}

static Valore *sistema_versione(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                Posizione pos) {
    (void)m;
    (void)p;
    (void)np;
    (void)n;
    (void)vn;
    (void)nn;
    (void)pos;
    return tm_valore_testo(TRAMA_VERSIONE);
}

/* ============================================================================ tessitura */
static Valore *tessitura_calcoli(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                 Posizione pos) {
    (void)p;
    (void)np;
    (void)n;
    (void)vn;
    (void)nn;
    (void)pos;
    return tm_valore_intero(m->rete.calcoli);
}

static Valore *tessitura_successi_cache(Motore *m, Valore **p, int np, char **n, Valore **vn,
                                        int nn, Posizione pos) {
    (void)p;
    (void)np;
    (void)n;
    (void)vn;
    (void)nn;
    (void)pos;
    return tm_valore_intero(m->rete.successi_cache);
}

static Valore *tessitura_ricalcoli(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                   Posizione pos) {
    (void)p;
    (void)np;
    (void)n;
    (void)vn;
    (void)nn;
    (void)pos;
    return tm_valore_intero(m->rete.fallimenti_cache);
}

static Valore *tessitura_invalidazioni(Motore *m, Valore **p, int np, char **n, Valore **vn,
                                       int nn, Posizione pos) {
    (void)p;
    (void)np;
    (void)n;
    (void)vn;
    (void)nn;
    (void)pos;
    return tm_valore_intero(m->rete.invalidazioni);
}

static int confronto_nomi(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static Valore *tessitura_nodi(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    (void)p;
    (void)np;
    (void)n;
    (void)vn;
    (void)nn;
    (void)pos;
    char **nomi = tm_alloc(sizeof(char *) * (size_t)(m->rete.quanti_nodi + 1));
    for (int i = 0; i < m->rete.quanti_nodi; i++) nomi[i] = m->rete.nodi[i]->nome;
    qsort(nomi, (size_t)m->rete.quanti_nodi, sizeof(char *), confronto_nomi);
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < m->rete.quanti_nodi; i++)
        tm_valore_aggiungi_elemento(lista, tm_valore_testo(nomi[i]));
    free(nomi);
    return lista;
}

static Valore *tessitura_fili(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                              Posizione pos) {
    (void)p;
    (void)np;
    (void)n;
    (void)vn;
    (void)nn;
    (void)pos;
    char **nomi = tm_alloc(sizeof(char *) * (size_t)(m->rete.quanti_fili + 1));
    for (int i = 0; i < m->rete.quanti_fili; i++) nomi[i] = m->rete.fili[i]->nome;
    qsort(nomi, (size_t)m->rete.quanti_fili, sizeof(char *), confronto_nomi);
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < m->rete.quanti_fili; i++)
        tm_valore_aggiungi_elemento(lista, tm_valore_testo(nomi[i]));
    free(nomi);
    return lista;
}

static Valore *tessitura_dipendenti_di(Motore *m, Valore **p, int np, char **n, Valore **vn,
                                       int nn, Posizione pos) {
    const char *nome = arg_testo(p, np, n, vn, nn, "nome", 0, NULL, pos);
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < m->rete.quante_sorgenti; i++) {
        if (strcmp(m->rete.sorgenti[i], nome) != 0) continue;
        int quanti = m->rete.lettori_quanti[i] ? m->rete.lettori_quanti[i][0] : 0;
        for (int j = 0; j < quanti; j++) {
            int gia = 0;
            for (int k = 0; k < lista->quanti_elementi; k++)
                if (strcmp(lista->elementi[k]->testo, m->rete.lettori[i][j]) == 0) gia = 1;
            if (!gia)
                tm_valore_aggiungi_elemento(lista, tm_valore_testo(m->rete.lettori[i][j]));
        }
    }
    /* ordina alfabeticamente, come l'interprete di riferimento */
    for (int i = 0; i < lista->quanti_elementi; i++)
        for (int j = i + 1; j < lista->quanti_elementi; j++)
            if (strcmp(lista->elementi[i]->testo, lista->elementi[j]->testo) > 0) {
                Valore *t = lista->elementi[i];
                lista->elementi[i] = lista->elementi[j];
                lista->elementi[j] = t;
            }
    return lista;
}

static Valore *tessitura_forza(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                               Posizione pos) {
    const char *nome = arg_testo(p, np, n, vn, nn, "nodo", 0, NULL, pos);
    return tm_motore_valuta_nodo(m, nome, pos);
}

static Valore *tessitura_invalida(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                  Posizione pos) {
    const char *nome = arg_testo(p, np, n, vn, nn, "nodo", 0, NULL, pos);
    for (int i = 0; i < m->rete.quanti_nodi; i++) {
        if (strcmp(m->rete.nodi[i]->nome, nome) == 0) {
            m->rete.nodi[i]->stato = STATO_SPORCO;
            return tm_valore_nullo();
        }
    }
    tm_errore_lancia("TR-0402", pos, NULL, "Il nodo «%s» non esiste.", nome);
    return tm_valore_nullo();
}

static Valore *tessitura_valore_nodo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                     Posizione pos) {
    const char *nome = arg_testo(p, np, n, vn, nn, "nodo", 0, NULL, pos);
    for (int i = 0; i < m->rete.quanti_nodi; i++)
        if (strcmp(m->rete.nodi[i]->nome, nome) == 0) {
            Valore *valore = tm_motore_valuta_nodo(m, m->rete.nodi[i]->nome, pos);
            return valore;
        }
    tm_errore_lancia("TR-0402", pos, NULL, "Il nodo «%s» non esiste.", nome);
    return tm_valore_nullo();
}

static Valore *tessitura_dipendenze(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                    Posizione pos) {
    const char *nome = arg_testo(p, np, n, vn, nn, "nodo", 0, NULL, pos);
    for (int i = 0; i < m->rete.quanti_nodi; i++) {
        NodoRete *nodo = m->rete.nodi[i];
        if (strcmp(nodo->nome, nome) != 0) continue;
        Valore *lista = tm_valore_lista();
        for (int j = 0; j < nodo->quante_dipendenze; j++)
            tm_valore_aggiungi_elemento(lista, tm_valore_testo(nodo->dipendenze[j]));
        return lista;
    }
    tm_errore_lancia("TR-0402", pos, NULL, "Il nodo «%s» non esiste.", nome);
    return tm_valore_nullo();
}

static Valore *tessitura_tempo_nodo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                    Posizione pos) {
    const char *nome = arg_testo(p, np, n, vn, nn, "nodo", 0, NULL, pos);
    for (int i = 0; i < m->rete.quanti_nodi; i++)
        if (strcmp(m->rete.nodi[i]->nome, nome) == 0)
            return tm_valore_reale(m->rete.nodi[i]->tempo_totale * 1000.0);
    tm_errore_lancia("TR-0402", pos, NULL, "Il nodo «%s» non esiste.", nome);
    return tm_valore_nullo();
}

static Valore *tessitura_esiste_nodo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                     Posizione pos) {
    const char *nome = arg_testo(p, np, n, vn, nn, "nodo", 0, NULL, pos);
    for (int i = 0; i < m->rete.quanti_nodi; i++)
        if (strcmp(m->rete.nodi[i]->nome, nome) == 0) return tm_valore_logico(1);
    return tm_valore_logico(0);
}

static Valore *tessitura_esecuzioni(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                    Posizione pos) {
    const char *nome = arg_testo(p, np, n, vn, nn, "nodo", 0, NULL, pos);
    for (int i = 0; i < m->rete.quanti_nodi; i++)
        if (strcmp(m->rete.nodi[i]->nome, nome) == 0)
            return tm_valore_intero(m->rete.nodi[i]->esecuzioni);
    tm_errore_lancia("TR-0402", pos, NULL, "Il nodo «%s» non esiste.", nome);
    return tm_valore_nullo();
}

static Valore *tessitura_stato_nodo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                    Posizione pos) {
    const char *nome = arg_testo(p, np, n, vn, nn, "nodo", 0, NULL, pos);
    static const char *stati[] = {"sporco", "in_corso", "valido", "fallito"};
    for (int i = 0; i < m->rete.quanti_nodi; i++)
        if (strcmp(m->rete.nodi[i]->nome, nome) == 0)
            return tm_valore_testo(stati[m->rete.nodi[i]->stato]);
    tm_errore_lancia("TR-0402", pos, NULL, "Il nodo «%s» non esiste.", nome);
    return tm_valore_nullo();
}

static Valore *tessitura_versione_filo(Motore *m, Valore **p, int np, char **n, Valore **vn,
                                       int nn, Posizione pos) {
    const char *nome = arg_testo(p, np, n, vn, nn, "filo", 0, NULL, pos);
    for (int i = 0; i < m->rete.quanti_fili; i++)
        if (strcmp(m->rete.fili[i]->nome, nome) == 0)
            return tm_valore_intero(m->rete.fili[i]->versione);
    tm_errore_lancia("TR-0403", pos, NULL, "Il filo «%s» non esiste.", nome);
    return tm_valore_nullo();
}

static Valore *tessitura_riepilogo(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                   Posizione pos) {
    (void)p;
    (void)np;
    (void)n;
    (void)vn;
    (void)nn;
    (void)pos;
    char *testo = tm_motore_riepilogo(m);
    Valore *v = tm_valore_testo(testo);
    free(testo);
    return v;
}

static Valore *tessitura_descrizione(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                     Posizione pos) {
    (void)p;
    (void)np;
    (void)n;
    (void)vn;
    (void)nn;
    (void)pos;
    char *testo = tm_motore_stato_rete(m);
    Valore *v = tm_valore_testo(testo);
    free(testo);
    return v;
}

/* ============================================================================ casualità */
static Valore *casualita_scelta(Motore *m, Valore **p, int np, char **n, Valore **vn, int nn,
                                Posizione pos) {
    Valore *v = arg_collezione(p, np, n, vn, nn, "collezione", 0, pos);
    Valore **elementi = NULL;
    int quanti = elementi_di(m, v, &elementi, pos);
    if (quanti == 0) tm_errore_lancia("TR-0901", pos, NULL, "La collezione è vuota.");
    static unsigned long seme = 0;
    if (seme == 0) seme = (unsigned long)time(NULL) ^ 0x9E3779B97F4A7C15UL;
    seme = seme * 6364136223846793005UL + 1442695040888963407UL;
    int indice = (int)((seme >> 33) % (unsigned long)quanti);
    return elementi[indice];
}

/* ============================================================================ registro */
typedef struct {
    const char *nome;
    Nativa nativa;
    int effetti;
} VoceBiblioteca;

static const VoceBiblioteca BIB_CALCOLO[] = {
    {"assoluto", calcolo_assoluto, 0},
    {"radice", calcolo_radice, 0},
    {"potenza", calcolo_potenza, 0},
    {"massimo", calcolo_massimo, 0},
    {"minimo", calcolo_minimo, 0},
    {"arrotonda", calcolo_arrotonda, 0},
    {"tronca", calcolo_tronca, 0},
    {"pavimento", calcolo_pavimento, 0},
    {"soffitto", calcolo_soffitto, 0},
    {"intero", calcolo_intero, 0},
    {"seno", calcolo_seno, 0},
    {"coseno", calcolo_coseno, 0},
    {"tangente", calcolo_tangente, 0},
    {"arcotangente", calcolo_arcotangente, 0},
    {"logaritmo", calcolo_logaritmo, 0},
    {"esponenziale", calcolo_esponenziale, 0},
    {"divisori", calcolo_divisori, 0},
    {"è_primo", calcolo_e_primo, 0},
    {"massimo_comun_divisore", calcolo_mcd, 0},
    {"minimo_comun_multiplo", calcolo_mcm, 0},
    {"fattoriale", calcolo_fattoriale, 0},
    {"combinazioni", calcolo_combinazioni, 0},
    {"percentuale", calcolo_percentuale, 0},
    {"disposizioni", calcolo_disposizioni, 0},
    {"somma_esatta", calcolo_somma_esatta, 0},
    {"prodotto_esatto", calcolo_prodotto_esatto, 0},
    {"variazione_percentuale", calcolo_variazione, 0},
    {"limita", calcolo_limita, 0},
    {"segno", calcolo_segno, 0},
};

static const VoceBiblioteca BIB_TESTI[] = {
    {"lunghezza_testo", testi_lunghezza, 0},
    {"maiuscolo", testi_maiuscolo, 0},
    {"minuscolo", testi_minuscolo, 0},
    {"titolo", testi_titolo, 0},
    {"rifila", testi_rifila, 0},
    {"dividi", testi_dividi, 0},
    {"unisci", testi_unisci, 0},
    {"sostituisci", testi_sostituisci, 0},
    {"contiene", testi_contiene, 0},
    {"comincia_con", testi_comincia, 0},
    {"finisce_con", testi_finisce, 0},
    {"posizione", testi_posizione, 0},
    {"sottotesto", testi_sottotesto, 0},
    {"ripeti", testi_ripeti, 0},
    {"conta", testi_conta, 0},
    {"parole", testi_parole, 0},
    {"frasi", testi_frasi, 0},
    {"iniziali", testi_iniziali, 0},
    {"senza_accenti", testi_senza_accenti, 0},
    {"slug", testi_slug, 0},
    {"tronca_testo", testi_tronca, 0},
    {"riempi", testi_riempi, 0},
    {"formatta_numero", testi_formatta_numero, 0},
    {"codifica_url", testi_codifica_url, 0},
    {"decodifica_url", testi_decodifica_url, 0},
    {"codifica_entità_html", testi_codifica_html, 0},
    {"decodifica_entità_html", testi_decodifica_html, 0},
    {"corrisponde", testi_corrisponde, 0},
    {"cerca", testi_cerca, 0},
    {"sostituisci_regolare", testi_sostituisci_regolare, 0},
    {"giustifica", testi_giustifica, 0},
    {"conta_caratteri", testi_conta_caratteri, 0},
    {"normalizza", testi_normalizza, 0},
    {"somiglianza", testi_somiglianza, 0},
};

static const VoceBiblioteca BIB_RACCOLTE[] = {
    {"lunghezza", raccolte_lunghezza, 0},
    {"vuota", raccolte_vuota, 0},
    {"primo", raccolte_primo, 0},
    {"ultimo", raccolte_ultimo, 0},
    {"elemento", raccolte_elemento, 0},
    {"prendi", raccolte_prendi, 0},
    {"aggiungi", raccolte_aggiungi, 0},
    {"inserisci", raccolte_inserisci, 0},
    {"rimuovi", raccolte_rimuovi, 0},
    {"togli", raccolte_togli, 0},
    {"concatena", raccolte_concatena, 0},
    {"inverti", raccolte_inverti, 0},
    {"inverso_di", raccolte_inverso_di, 0},
    {"per_ogni", raccolte_per_ogni, 0},
    {"contiene", raccolte_contiene, 0},
    {"posizione_di", raccolte_posizione_di, 0},
    {"ordina", raccolte_ordina, 0},
    {"trasforma", raccolte_trasforma, 0},
    {"filtra", raccolte_filtra, 0},
    {"riduci", raccolte_riduci, 0},
    {"trova", raccolte_trova, 0},
    {"tutti", raccolte_tutti, 0},
    {"qualcuno", raccolte_qualcuno, 0},
    {"senza_duplicati", raccolte_senza_duplicati, 0},
    {"raggruppa", raccolte_raggruppa, 0},
    {"conta_per", raccolte_conta_per, 0},
    {"indicizza", raccolte_indicizza, 0},
    {"appiattisci", raccolte_appiattisci, 0},
    {"unisci_per", raccolte_unisci_per, 0},
    {"a_pezzi", raccolte_a_pezzi, 0},
    {"intervalla", raccolte_intervalla, 0},
    {"somma", raccolte_somma, 0},
    {"media", raccolte_media, 0},
    {"massimo_di", raccolte_massimo_di, 0},
    {"minimo_di", raccolte_minimo_di, 0},
    {"estrai", raccolte_estrai, 0},
    {"a_mappa", raccolte_a_mappa, 0},
    {"insieme_vuoto", raccolte_insieme_vuoto, 0},
    {"mappa_vuota", raccolte_mappa_vuota, 0},
    {"voci", raccolte_voci, 0},
    {"chiavi", raccolte_chiavi, 0},
    {"valori_di", raccolte_valori_di, 0},
    {"ha_chiave", raccolte_ha_chiave, 0},
    {"intervallo", raccolte_intervallo, 0},
    {"enumera", raccolte_enumera, 0},
    {"somma_per", raccolte_somma_per, 0},
};

static const VoceBiblioteca BIB_STATISTICHE[] = {
    {"media", stat_media, 0},
    {"mediana", stat_mediana, 0},
    {"moda", stat_moda, 0},
    {"varianza", stat_varianza, 0},
    {"deviazione_standard", stat_deviazione, 0},
    {"minimo_stat", stat_minimo, 0},
    {"massimo_stat", stat_massimo, 0},
    {"intervallo_stat", stat_intervallo, 0},
    {"somma_stat", stat_somma_totale, 0},
    {"percentile", stat_percentile, 0},
    {"quartili", stat_quartili, 0},
    {"scarto_interquartile", stat_scarto, 0},
    {"covarianza", stat_covarianza, 0},
    {"correlazione", stat_correlazione, 0},
    {"regressione_lineare", stat_regressione, 0},
    {"istogramma", stat_istogramma, 0},
    {"frequenze", stat_frequenze, 0},
    {"normalizza", stat_normalizza, 0},
    {"standardizza", stat_standardizza, 0},
    {"media_mobile", stat_media_mobile, 0},
    {"somma_mobile", stat_somma_mobile, 0},
    {"tendenza", stat_tendenza, 0},
    {"outlier", stat_outlier, 0},
    {"riepilogo_completo", stat_riepilogo_completo, 0},
    {"riepilogo", stat_riepilogo_completo, 0},
};

static const VoceBiblioteca BIB_TEMPO[] = {
    {"oggi", tempo_oggi, 0},
    {"adesso", tempo_adesso, 0},
};

static const VoceBiblioteca BIB_ARCHIVI[] = {
    {"leggi", archivi_leggi, 1},
    {"scrivi", archivi_scrivi, 1},
    {"accoda", archivi_accoda, 1},
    {"leggi_righe", archivi_leggi_righe, 1},
    {"scrivi_righe", archivi_scrivi_righe, 1},
    {"esiste", archivi_esiste, 0},
    {"cancella", archivi_cancella, 1},
    {"dimensione", archivi_dimensione, 0},
    {"leggi_binario", archivi_leggi_binario, 1},
    {"scrivi_binario", archivi_scrivi_binario, 1},
    {"apri", archivi_apri, 1},
    {"leggi_da", archivi_leggi_da, 1},
    {"scrivi_in", archivi_scrivi_in, 1},
    {"chiudi_risorsa", archivi_chiudi_risorsa, 1},
    {"leggi_csv", archivi_leggi_csv, 1},
    {"scrivi_csv", archivi_scrivi_csv, 1},
    {"a_json", archivi_a_json, 0},
    {"da_json", archivi_da_json, 0},
    {"leggi_json", archivi_leggi_json, 1},
    {"scrivi_json", archivi_scrivi_json, 1},
    {"copia", archivi_copia, 1},
    {"sposta", archivi_sposta, 1},
    {"modificato_il", archivi_modificato_il, 0},
};

static const VoceBiblioteca BIB_SISTEMA[] = {
    {"argomenti", sistema_argomenti, 0},
    {"cartella_lavoro", sistema_cartella_lavoro, 0},
    {"versione", sistema_versione, 0},
};

static const VoceBiblioteca BIB_TESSITURA[] = {
    {"calcoli", tessitura_calcoli, 0},
    {"successi_cache", tessitura_successi_cache, 0},
    {"ricalcoli", tessitura_ricalcoli, 0},
    {"invalidazioni", tessitura_invalidazioni, 0},
    {"nodi", tessitura_nodi, 0},
    {"fili", tessitura_fili, 0},
    {"esecuzioni", tessitura_esecuzioni, 0},
    {"stato_nodo", tessitura_stato_nodo, 0},
    {"versione_filo", tessitura_versione_filo, 0},
    {"valore_nodo", tessitura_valore_nodo, 0},
    {"dipendenze", tessitura_dipendenze, 0},
    {"tempo_nodo", tessitura_tempo_nodo, 0},
    {"esiste_nodo", tessitura_esiste_nodo, 0},
    {"dipendenti_di", tessitura_dipendenti_di, 0},
    {"forza", tessitura_forza, 0},
    {"invalida", tessitura_invalida, 0},
    {"riepilogo", tessitura_riepilogo, 0},
    {"descrizione", tessitura_descrizione, 0},
};

static const VoceBiblioteca BIB_CASUALITA[] = {
    {"scelta", casualita_scelta, 0},
};

typedef struct {
    const char *nome;
    const VoceBiblioteca *voci;
    int quante;
} DefinizioneBiblioteca;

#define DIMENSIONE(a) ((int)(sizeof(a) / sizeof((a)[0])))

static const DefinizioneBiblioteca DEFINIZIONI[] = {
    {"calcolo", BIB_CALCOLO, DIMENSIONE(BIB_CALCOLO)},
    {"testi", BIB_TESTI, DIMENSIONE(BIB_TESTI)},
    {"raccolte", BIB_RACCOLTE, DIMENSIONE(BIB_RACCOLTE)},
    {"tempo", BIB_TEMPO, DIMENSIONE(BIB_TEMPO)},
    {"statistiche", BIB_STATISTICHE, DIMENSIONE(BIB_STATISTICHE)},
    {"archivi", BIB_ARCHIVI, DIMENSIONE(BIB_ARCHIVI)},
    {"sistema", BIB_SISTEMA, DIMENSIONE(BIB_SISTEMA)},
    {"tessitura", BIB_TESSITURA, DIMENSIONE(BIB_TESSITURA)},
    {"casualita", BIB_CASUALITA, DIMENSIONE(BIB_CASUALITA)},
};

static const char *BIBLIOTECHE_NON_DISPONIBILI[] = {
    "basi_dati", "pagine", "finestre", "eventi", "messaggi", "dispositivi",
    "documenti", "tabelle", "grafici", "immagini", "rete",
    "algoritmi", "sicurezza", "collaudo", "cartelle", "json", "formati",
};

static BibliotecaC *cerca_biblioteca(Motore *motore, const char *nome) {
    for (int i = 0; i < motore->quante_biblioteche; i++)
        if (strcmp(motore->biblioteche[i]->nome, nome) == 0) return motore->biblioteche[i];
    return NULL;
}

int tm_libreria_esiste(const char *nome) {
    for (size_t i = 0; i < sizeof(DEFINIZIONI) / sizeof(DEFINIZIONI[0]); i++)
        if (strcmp(DEFINIZIONI[i].nome, nome) == 0) return 1;
    for (size_t i = 0; i < sizeof(BIBLIOTECHE_NON_DISPONIBILI) / sizeof(BIBLIOTECHE_NON_DISPONIBILI[0]);
         i++)
        if (strcmp(BIBLIOTECHE_NON_DISPONIBILI[i], nome) == 0) return 1;
    if (strcmp(nome, "casualità") == 0 || strcmp(nome, "database") == 0) return 1;
    return 0;
}

static BibliotecaC *carica_biblioteca(Motore *motore, const char *nome) {
    BibliotecaC *esistente = cerca_biblioteca(motore, nome);
    if (esistente != NULL) return esistente;
    const DefinizioneBiblioteca *definizione = NULL;
    for (size_t i = 0; i < sizeof(DEFINIZIONI) / sizeof(DEFINIZIONI[0]); i++)
        if (strcmp(DEFINIZIONI[i].nome, nome) == 0) definizione = &DEFINIZIONI[i];
    if (strcmp(nome, "casualità") == 0)
        for (size_t i = 0; i < sizeof(DEFINIZIONI) / sizeof(DEFINIZIONI[0]); i++)
            if (strcmp(DEFINIZIONI[i].nome, "casualita") == 0) definizione = &DEFINIZIONI[i];
    if (strcmp(nome, "database") == 0)
        for (size_t i = 0; i < sizeof(BIBLIOTECHE_NON_DISPONIBILI) /
                                    sizeof(BIBLIOTECHE_NON_DISPONIBILI[0]);
             i++)
            if (strcmp(BIBLIOTECHE_NON_DISPONIBILI[i], "basi_dati") == 0) {
                BibliotecaC *b = tm_alloc(sizeof(BibliotecaC));
                b->nome = tm_strdup("basi_dati");
                if (motore->quante_biblioteche % 8 == 0)
                    motore->biblioteche = tm_realloc(
                        motore->biblioteche,
                        sizeof(BibliotecaC *) * (size_t)(motore->quante_biblioteche + 8));
                motore->biblioteche[motore->quante_biblioteche++] = b;
                return b;
            }
    if (definizione == NULL) {
        /* biblioteca dichiarata ma senza motore esterno in questa implementazione */
        int prevista = 0;
        for (size_t i = 0; i < sizeof(BIBLIOTECHE_NON_DISPONIBILI) /
                                    sizeof(BIBLIOTECHE_NON_DISPONIBILI[0]);
             i++)
            if (strcmp(BIBLIOTECHE_NON_DISPONIBILI[i], nome) == 0) prevista = 1;
        if (!prevista)
            tm_errore_lancia_senza_posizione("TR-0701", "La biblioteca «%s» non esiste.", nome);
        BibliotecaC *b = tm_alloc(sizeof(BibliotecaC));
        b->nome = tm_strdup(nome);
        if (motore->quante_biblioteche % 8 == 0)
            motore->biblioteche = tm_realloc(motore->biblioteche,
                                             sizeof(BibliotecaC *) *
                                                 (size_t)(motore->quante_biblioteche + 8));
        motore->biblioteche[motore->quante_biblioteche++] = b;
        return b;
    }
    BibliotecaC *biblioteca = tm_alloc(sizeof(BibliotecaC));
    biblioteca->nome = tm_strdup(definizione->nome);
    biblioteca->quante_funzioni = definizione->quante;
    biblioteca->funzioni = tm_alloc(sizeof(Valore *) * (size_t)definizione->quante);
    biblioteca->nomi_funzioni = tm_alloc(sizeof(char *) * (size_t)definizione->quante);
    for (int i = 0; i < definizione->quante; i++) {
        Valore *f = tm_valore_nuovo(V_FUNZIONE);
        f->nome = tm_strdup(definizione->voci[i].nome);
        f->nativa = definizione->voci[i].nativa;
        f->ha_effetti = definizione->voci[i].effetti;
        biblioteca->funzioni[i] = f;
        biblioteca->nomi_funzioni[i] = tm_strdup(definizione->voci[i].nome);
    }
    if (motore->quante_biblioteche % 8 == 0)
        motore->biblioteche = tm_realloc(
            motore->biblioteche, sizeof(BibliotecaC *) * (size_t)(motore->quante_biblioteche + 8));
    motore->biblioteche[motore->quante_biblioteche++] = biblioteca;
    return biblioteca;
}

Valore *tm_libreria_cerca(Motore *motore, const char *modulo, const char *membro) {
    if (!tm_libreria_esiste(modulo)) return NULL;
    BibliotecaC *biblioteca = carica_biblioteca(motore, modulo);
    for (int i = 0; i < biblioteca->quante_funzioni; i++)
        if (strcmp(biblioteca->nomi_funzioni[i], membro) == 0) return biblioteca->funzioni[i];
    if (biblioteca->quante_funzioni == 0) {
        tm_errore_lancia_senza_posizione(
            "TR-0703",
            "La biblioteca «%s» richiede un motore esterno non incluso in questo interprete "
            "autonomo in C. Sono disponibili: calcolo, testi, raccolte, statistiche, tempo, "
            "archivi, sistema, tessitura, casualita.",
            modulo);
    }
    return NULL;
}

/*: Elenca le funzioni della libreria standard che contengono `cercato`. */
char *tm_libreria_cerca_testo(const char *cercato) {
    size_t capacita = 256, lunghezza = 0;
    char *buffer = tm_alloc(capacita);
    buffer[0] = '\0';
    int trovati = 0;
    for (size_t i = 0; i < sizeof(DEFINIZIONI) / sizeof(DEFINIZIONI[0]); i++) {
        const DefinizioneBiblioteca *definizione = &DEFINIZIONI[i];
        for (int j = 0; j < definizione->quante; j++) {
            if (strstr(definizione->voci[j].nome, cercato) == NULL) continue;
            char *riga = tm_formatta("%s.%s%s\n", definizione->nome, definizione->voci[j].nome,
                                     definizione->voci[j].effetti ? "  [effetti]" : "");
            size_t n = strlen(riga);
            if (lunghezza + n + 1 > capacita) {
                while (lunghezza + n + 1 > capacita) capacita *= 2;
                buffer = tm_realloc(buffer, capacita);
            }
            memcpy(buffer + lunghezza, riga, n + 1);
            lunghezza += n;
            free(riga);
            trovati++;
        }
    }
    if (trovati == 0) {
        free(buffer);
        return tm_formatta("Nessuna funzione trovata per «%s» nella libreria di questa "
                           "implementazione.\n",
                           cercato);
    }
    return buffer;
}

int tm_libreria_membri(Motore *motore, const char *modulo, Valore ***funzioni, char ***nomi,
                       int *quanti) {
    *funzioni = NULL;
    *nomi = NULL;
    *quanti = 0;
    if (!tm_libreria_esiste(modulo)) return 0;
    BibliotecaC *biblioteca = carica_biblioteca(motore, modulo);
    *funzioni = biblioteca->funzioni;
    *nomi = biblioteca->nomi_funzioni;
    *quanti = biblioteca->quante_funzioni;
    return 1;
}

int tm_registra_biblioteche(Motore *motore) {
    /* le biblioteche sono caricate a richiesta: questa funzione prepara solo il registro */
    (void)motore;
    return 0;
}

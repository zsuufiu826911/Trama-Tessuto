/*  Trama — aritmetica decimale esatta.

    I decimali Trama hanno 28 cifre significative e arrotondamento bancario (ROUND_HALF_EVEN),
    come il contesto decimale della specifica. La rappresentazione interna è:

        segno (0/1) · cifre (senza zeri superflui) · esponente

    per cui il valore è (-1)^segno × cifre × 10^esponente. Le stringhe scambiate con il resto
    dell'interprete sono in forma decimale piana, con il punto come separatore («59.85»).
*/
#include "trama.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PRECISIONE 28

typedef struct {
    int segno;     /* 0 = positivo, 1 = negativo */
    char *cifre;   /* cifre significative, senza zeri iniziali */
    int quante;
    int esponente; /* valore = cifre × 10^esponente */
} Decimale;

static Decimale decimale_zero(void) {
    Decimale d;
    d.segno = 0;
    d.cifre = tm_strdup("0");
    d.quante = 1;
    d.esponente = 0;
    return d;
}

static void decimale_normalizza(Decimale *d) {
    /* toglie gli zeri iniziali */
    int inizio = 0;
    while (inizio < d->quante - 1 && d->cifre[inizio] == '0') inizio++;
    if (inizio > 0) {
        memmove(d->cifre, d->cifre + inizio, (size_t)(d->quante - inizio));
        d->quante -= inizio;
        d->cifre[d->quante] = '\0';
    }
    /* toglie gli zeri finali, aumentando l'esponente */
    while (d->quante > 1 && d->cifre[d->quante - 1] == '0') {
        d->quante--;
        d->cifre[d->quante] = '\0';
        d->esponente++;
    }
    if (d->quante == 1 && d->cifre[0] == '0') {
        d->segno = 0;
        d->esponente = 0;
    }
}

static Decimale decimale_da_testo(const char *testo) {
    Decimale d = decimale_zero();
    const char *p = testo;
    int segno = 0;
    if (*p == '+' || *p == '-') {
        segno = *p == '-';
        p++;
    }
    /* parte intera e parte frazionaria */
    size_t capacita = strlen(p) + 2;
    char *cifre = tm_alloc(capacita);
    int quante = 0;
    int decimali = 0;
    int visto_punto = 0;
    for (; *p; p++) {
        if (*p == '.') {
            visto_punto = 1;
            continue;
        }
        if (*p == 'e' || *p == 'E') {
            int esponente = atoi(p + 1);
            if (visto_punto) d.esponente = -decimali + esponente;
            else d.esponente = esponente;
            free(d.cifre);
            d.cifre = cifre;
            d.quante = quante;
            d.segno = segno;
            decimale_normalizza(&d);
            return d;
        }
        if (!isdigit((unsigned char)*p)) continue;
        cifre[quante++] = *p;
        if (visto_punto) decimali++;
    }
    free(d.cifre);
    d.cifre = cifre;
    d.quante = quante > 0 ? quante : 1;
    if (quante == 0) cifre[0] = '0';
    d.cifre[d.quante] = '\0';
    d.esponente = -decimali;
    d.segno = segno;
    decimale_normalizza(&d);
    return d;
}

static char *decimale_a_testo(Decimale d) {
    decimale_normalizza(&d);
    /* valore = cifre × 10^esponente; forma piana con il punto */
    int quanti_interi = d.quante + d.esponente;
    if (quanti_interi < 1) quanti_interi = 1;
    int quanti_decimali = d.esponente < 0 ? -d.esponente : 0;
    size_t lunghezza = (size_t)(d.segno + quanti_interi + (quanti_decimali ? 1 : 0) +
                                quanti_decimali + 4);
    char *testo = tm_alloc(lunghezza);
    size_t n = 0;
    if (d.segno) testo[n++] = '-';
    /* cifra della posizione con valore 10^pos: indice = quante - 1 - (pos - esponente) */
    for (int pos = quanti_interi - 1; pos >= 0; pos--) {
        int indice = d.quante - 1 - (pos - d.esponente);
        testo[n++] = (indice >= 0 && indice < d.quante) ? d.cifre[indice] : '0';
    }
    if (quanti_decimali > 0) {
        testo[n++] = '.';
        for (int pos = -1; pos >= d.esponente; pos--) {
            int indice = d.quante - 1 - (pos - d.esponente);
            testo[n++] = (indice >= 0 && indice < d.quante) ? d.cifre[indice] : '0';
        }
    }
    testo[n] = '\0';
    return testo;
}

/* ============================================================================ arrotondamento */
static Decimale arrotonda_a_precisione(Decimale d, int precisione) {
    if (d.quante <= precisione) return d;
    int eccedenti = d.quante - precisione;
    char prima = d.cifre[precisione];
    int resto_maggiore = 0, resto_esatto_meta = 0;
    if (prima > '5') resto_maggiore = 1;
    else if (prima == '5') {
        int altri = 0;
        for (int i = precisione + 1; i < d.quante; i++)
            if (d.cifre[i] != '0') altri = 1;
        if (altri) resto_maggiore = 1;
        else resto_esatto_meta = 1;
    }
    int arrotonda_su = 0;
    if (resto_maggiore) arrotonda_su = 1;
    else if (resto_esatto_meta) {
        int ultima = d.cifre[precisione - 1] - '0';
        arrotonda_su = (ultima % 2) == 1;
    }
    Decimale risultato;
    risultato.segno = d.segno;
    risultato.quante = precisione;
    risultato.cifre = tm_alloc((size_t)precisione + 2);
    memcpy(risultato.cifre, d.cifre, (size_t)precisione);
    risultato.cifre[precisione] = '\0';
    risultato.esponente = d.esponente + eccedenti;
    if (arrotonda_su) {
        int i = precisione - 1;
        while (i >= 0) {
            if (risultato.cifre[i] == '9') {
                risultato.cifre[i] = '0';
                i--;
            } else {
                risultato.cifre[i]++;
                break;
            }
        }
        if (i < 0) {
            /* riporto oltre la prima cifra: 999 → 1000 */
            char *nuove = tm_alloc((size_t)precisione + 2);
            nuove[0] = '1';
            memcpy(nuove + 1, risultato.cifre, (size_t)precisione);
            nuove[precisione + 1] = '\0';
            free(risultato.cifre);
            risultato.cifre = nuove;
            risultato.quante = precisione + 1;
            risultato.esponente -= 1;
        }
    }
    decimale_normalizza(&risultato);
    return risultato;
}

/* ============================================================================ somma */
/*: Allinea due decimali allo stesso esponente e restituisce le cifre affiancate. */
static void allinea(Decimale a, Decimale b, int *minimo, char **x, char **y, int *lunghezza) {
    *minimo = a.esponente < b.esponente ? a.esponente : b.esponente;
    int cifre_a = a.quante + (a.esponente - *minimo);
    int cifre_b = b.quante + (b.esponente - *minimo);
    int massimo = cifre_a > cifre_b ? cifre_a : cifre_b;
    *lunghezza = massimo + 1; /* posto per il riporto */
    *x = tm_alloc((size_t)*lunghezza + 1);
    *y = tm_alloc((size_t)*lunghezza + 1);
    memset(*x, '0', (size_t)*lunghezza);
    memset(*y, '0', (size_t)*lunghezza);
    (*x)[*lunghezza] = '\0';
    (*y)[*lunghezza] = '\0';
    memcpy(*x + (*lunghezza - cifre_a), a.cifre, (size_t)a.quante);
    memcpy(*y + (*lunghezza - cifre_b), b.cifre, (size_t)b.quante);
}

static Decimale decimale_somma(Decimale a, Decimale b) {
    int minimo = 0, lunghezza = 0;
    char *x = NULL, *y = NULL;
    allinea(a, b, &minimo, &x, &y, &lunghezza);
    char *risultato = tm_alloc((size_t)lunghezza + 1);
    memset(risultato, '0', (size_t)lunghezza);
    risultato[lunghezza] = '\0';
    if (a.segno == b.segno) {
        int riporto = 0;
        for (int i = lunghezza - 1; i >= 0; i--) {
            int somma = (x[i] - '0') + (y[i] - '0') + riporto;
            risultato[i] = (char)('0' + somma % 10);
            riporto = somma / 10;
        }
        Decimale d;
        d.segno = a.segno;
        d.cifre = risultato;
        d.quante = lunghezza;
        d.esponente = minimo;
        decimale_normalizza(&d);
        d = arrotonda_a_precisione(d, PRECISIONE);
        free(x);
        free(y);
        return d;
    }
    /* segni opposti: sottrazione del minore dal maggiore */
    int confronto = 0;
    for (int i = 0; i < lunghezza; i++) {
        if (x[i] != y[i]) {
            confronto = x[i] > y[i] ? 1 : -1;
            break;
        }
    }
    if (confronto == 0) {
        free(x);
        free(y);
        free(risultato);
        return decimale_zero();
    }
    char *maggiore = confronto > 0 ? x : y;
    char *minore = confronto > 0 ? y : x;
    int prestito = 0;
    for (int i = lunghezza - 1; i >= 0; i--) {
        int differenza = (maggiore[i] - '0') - (minore[i] - '0') - prestito;
        if (differenza < 0) {
            differenza += 10;
            prestito = 1;
        } else {
            prestito = 0;
        }
        risultato[i] = (char)('0' + differenza);
    }
    Decimale d;
    d.segno = confronto > 0 ? a.segno : b.segno;
    d.cifre = risultato;
    d.quante = lunghezza;
    d.esponente = minimo;
    decimale_normalizza(&d);
    d = arrotonda_a_precisione(d, PRECISIONE);
    free(x);
    free(y);
    return d;
}

static Decimale decimale_sottrai(Decimale a, Decimale b) {
    Decimale negativo = b;
    negativo.segno = !b.segno;
    return decimale_somma(a, negativo);
}

/* ============================================================================ prodotto */
static Decimale decimale_moltiplica(Decimale a, Decimale b) {
    if ((a.quante == 1 && a.cifre[0] == '0') || (b.quante == 1 && b.cifre[0] == '0'))
        return decimale_zero();
    int lunghezza = a.quante + b.quante;
    int *cifre = tm_alloc(sizeof(int) * (size_t)(lunghezza + 1));
    for (int i = a.quante - 1; i >= 0; i--)
        for (int j = b.quante - 1; j >= 0; j--)
            cifre[i + j + 1] += (a.cifre[i] - '0') * (b.cifre[j] - '0');
    for (int i = lunghezza; i > 0; i--) {
        cifre[i - 1] += cifre[i] / 10;
        cifre[i] %= 10;
    }
    char *testo = tm_alloc((size_t)lunghezza + 1);
    for (int i = 0; i < lunghezza; i++) testo[i] = (char)('0' + cifre[i]);
    testo[lunghezza] = '\0';
    free(cifre);
    Decimale d;
    d.segno = a.segno ^ b.segno;
    d.cifre = testo;
    d.quante = lunghezza;
    d.esponente = a.esponente + b.esponente;
    decimale_normalizza(&d);
    d = arrotonda_a_precisione(d, PRECISIONE);
    return d;
}

/* ============================================================================ divisione */
/*: Divisione decimale: quoziente esatto poi arrotondato a 28 cifre significative. */
static Decimale decimale_dividi(Decimale a, Decimale b) {
    if (b.quante == 1 && b.cifre[0] == '0')
        tm_errore_lancia_senza_posizione("TR-0306", "Divisione per zero.");
    if (a.quante == 1 && a.cifre[0] == '0') return decimale_zero();
    /* Divisione lunga su cifre decimali. Numeratore: cifre di a seguite da S zeri, con S
       scelto perché il quoziente abbia almeno PRECISIONE+2 cifre significative. */
    int S = PRECISIONE + 2 + b.quante - a.quante;
    if (S < 0) S = 0;
    /* due cifre di margine: il resto può superare il divisore di una cifra */
    size_t lunghezza = (size_t)a.quante + (size_t)S + 2;
    char *numeratore = tm_alloc(lunghezza + 1);
    memcpy(numeratore, a.cifre, (size_t)a.quante);
    memset(numeratore + a.quante, '0', (size_t)S + 2);
    numeratore[a.quante + S] = '\0';
    size_t lunghezza_utile = (size_t)a.quante + (size_t)S;
    char *quoziente = tm_alloc(lunghezza_utile + 3);
    int quanti = 0;
    size_t capacita_resto = (size_t)b.quante + 8;
    char *resto = tm_alloc(capacita_resto);
    resto[0] = '0';
    resto[1] = '\0';
    for (size_t indice = 0; indice < lunghezza_utile; indice++) {
        /* resto = resto × 10 + cifra */
        size_t n_resto = strlen(resto);
        if (n_resto + 3 > capacita_resto) {
            capacita_resto = (n_resto + 3) * 2;
            resto = tm_realloc(resto, capacita_resto);
        }
        char *nuovo = tm_alloc(n_resto + 3);
        memcpy(nuovo, resto, n_resto + 1);
        nuovo[n_resto] = numeratore[indice];
        nuovo[n_resto + 1] = '\0';
        free(resto);
        resto = nuovo;
        size_t zeri = 0;
        while (resto[zeri] == '0' && resto[zeri + 1] != '\0') zeri++;
        if (zeri > 0) memmove(resto, resto + zeri, strlen(resto + zeri) + 1);
        int cifra = 0;
        while (1) {
            size_t lr = strlen(resto);
            int confronto;
            if (lr != (size_t)b.quante) {
                confronto = lr > (size_t)b.quante ? 1 : -1;
            } else {
                confronto = strcmp(resto, b.cifre);
            }
            if (confronto < 0) break;
            /* resto -= b, allineati a destra */
            size_t cifre_sottrazione = lr > (size_t)b.quante ? lr : (size_t)b.quante;
            char *allineato = tm_alloc(cifre_sottrazione + 1);
            char *sottrattore = tm_alloc(cifre_sottrazione + 1);
            memset(allineato, '0', cifre_sottrazione);
            memset(sottrattore, '0', cifre_sottrazione);
            allineato[cifre_sottrazione] = '\0';
            sottrattore[cifre_sottrazione] = '\0';
            memcpy(allineato + (cifre_sottrazione - lr), resto, lr);
            memcpy(sottrattore + (cifre_sottrazione - (size_t)b.quante), b.cifre,
                   (size_t)b.quante);
            int prestito = 0;
            for (long i = (long)cifre_sottrazione - 1; i >= 0; i--) {
                int differenza = (allineato[i] - '0') - (sottrattore[i] - '0') - prestito;
                if (differenza < 0) {
                    differenza += 10;
                    prestito = 1;
                } else {
                    prestito = 0;
                }
                allineato[i] = (char)('0' + differenza);
            }
            free(sottrattore);
            size_t primo = 0;
            while (allineato[primo] == '0' && allineato[primo + 1] != '\0') primo++;
            char *pulito = tm_strdup(allineato + primo);
            free(allineato);
            free(resto);
            resto = pulito;
            cifra++;
        }
        quoziente[quanti++] = (char)('0' + cifra);
    }
    free(resto);
    free(numeratore);
    quoziente[quanti] = '\0';
    Decimale d;
    d.segno = a.segno ^ b.segno;
    d.cifre = quoziente;
    d.quante = quanti;
    /* valore = Q × 10^(a.esponente - b.esponente - S) */
    d.esponente = (a.esponente - b.esponente) - S;
    decimale_normalizza(&d);
    d = arrotonda_a_precisione(d, PRECISIONE);
    return d;
}

/* ============================================================================ resto */
static Decimale decimale_resto(Decimale a, Decimale b) {
    /* resto troncato verso zero: a - b × tronc(a / b) */
    Decimale quoziente = decimale_dividi(a, b);
    /* tronca la parte frazionaria */
    if (quoziente.esponente < 0) {
        int da_togliere = -quoziente.esponente;
        if (da_togliere >= quoziente.quante) {
            quoziente.cifre[0] = '0';
            quoziente.quante = 1;
            quoziente.esponente = 0;
            quoziente.segno = 0;
        } else {
            quoziente.quante -= da_togliere;
            quoziente.cifre[quoziente.quante] = '\0';
            quoziente.esponente = 0;
        }
    }
    Decimale prodotto = decimale_moltiplica(quoziente, b);
    return decimale_sottrai(a, prodotto);
}

/* ============================================================================ potenza */
static Decimale decimale_zero_uno(void);
static Decimale decimale_potenza(Decimale base, long long esponente) {
    Decimale risultato;
    risultato.segno = 0;
    risultato.cifre = tm_strdup("1");
    risultato.quante = 1;
    risultato.esponente = 0;
    Decimale fattore = base;
    long long n = esponente < 0 ? -esponente : esponente;
    while (n > 0) {
        if (n & 1) risultato = decimale_moltiplica(risultato, fattore);
        n >>= 1;
        if (n) fattore = decimale_moltiplica(fattore, fattore);
    }
    if (esponente < 0) risultato = decimale_dividi(decimale_zero_uno(), risultato);
    return risultato;
}

static Decimale decimale_zero_uno(void) {
    Decimale d;
    d.segno = 0;
    d.cifre = tm_strdup("1");
    d.quante = 1;
    d.esponente = 0;
    return d;
}

/* ============================================================================ confronto */
static int decimale_confronta(Decimale a, Decimale b) {
    decimale_normalizza(&a);
    decimale_normalizza(&b);
    int zero_a = (a.quante == 1 && a.cifre[0] == '0');
    int zero_b = (b.quante == 1 && b.cifre[0] == '0');
    if (zero_a && zero_b) return 0;
    if (zero_a) return b.segno ? 1 : -1;
    if (zero_b) return a.segno ? -1 : 1;
    if (a.segno != b.segno) return a.segno ? -1 : 1;
    int segno = a.segno ? -1 : 1;
    /* confronto per grandezza: prima l'ordine di grandezza, poi le cifre */
    int ordine_a = a.esponente + a.quante;
    int ordine_b = b.esponente + b.quante;
    if (ordine_a != ordine_b) return segno * (ordine_a > ordine_b ? 1 : -1);
    int lunghezza = a.quante > b.quante ? a.quante : b.quante;
    for (int i = 0; i < lunghezza; i++) {
        char ca = i < a.quante ? a.cifre[i] : '0';
        char cb = i < b.quante ? b.cifre[i] : '0';
        if (ca != cb) return segno * (ca > cb ? 1 : -1);
    }
    return 0;
}

static Decimale decimale_quantizza(Decimale d, int cifre) {
    /* arrotonda a `cifre` decimali (mezzo pari) */
    int esponente_voluto = -cifre;
    if (d.esponente >= esponente_voluto) return d;
    int da_eliminare = esponente_voluto - d.esponente;
    int da_mantenere = d.quante - da_eliminare;
    if (da_mantenere <= 0) {
        /* il valore è più piccolo dell'unità di arrotondamento */
        Decimale zero = decimale_zero();
        if (da_mantenere == 0) {
            int cifra = d.cifre[0] - '0';
            int arrotonda = cifra > 5 || (cifra == 5 && (d.quante > 1 || d.segno == 0));
            if (arrotonda) {
                zero.cifre[0] = '1';
                zero.esponente = esponente_voluto;
                zero.segno = d.segno;
            }
        }
        return zero;
    }
    return arrotonda_a_precisione(d, da_mantenere);
}

/*: Punto medio esatto di due decimali, senza arrotondare alla precisione del contesto. */
char *tm_decimale_medio(const char *a_testo, const char *b_testo) {
    Decimale a = decimale_da_testo(a_testo);
    Decimale b = decimale_da_testo(b_testo);
    int minimo = a.esponente < b.esponente ? a.esponente : b.esponente;
    int cifre_a = a.quante + (a.esponente - minimo);
    int cifre_b = b.quante + (b.esponente - minimo);
    int massimo = cifre_a > cifre_b ? cifre_a : cifre_b;
    char *x = tm_alloc((size_t)massimo + 1);
    char *y = tm_alloc((size_t)massimo + 1);
    memset(x, '0', (size_t)massimo);
    memset(y, '0', (size_t)massimo);
    x[massimo] = '\0';
    y[massimo] = '\0';
    memcpy(x + (massimo - cifre_a), a.cifre, (size_t)a.quante);
    memcpy(y + (massimo - cifre_b), b.cifre, (size_t)b.quante);
    char *somma = tm_alloc((size_t)massimo + 2);
    memset(somma, '0', (size_t)(massimo + 1));
    somma[massimo + 1] = '\0';
    int riporto = 0;
    for (int i = massimo - 1; i >= 0; i--) {
        int v = (x[i] - '0') + (y[i] - '0') + riporto;
        somma[i + 1] = (char)('0' + v % 10);
        riporto = v / 10;
    }
    somma[0] = (char)('0' + riporto);
    free(x);
    free(y);
    /* La somma è un intero di (massimo+1) cifre con esponente `minimo`.
       Dividere per 2 equivale a moltiplicare per 5 e diminuire l'esponente di 1:
       così non si perde la cifra dispari. */
    int lunghezza_somma = massimo + 1;
    int lunghezza_prodotto = lunghezza_somma + 1;
    char *prodotto = tm_alloc((size_t)lunghezza_prodotto + 1);
    memset(prodotto, '0', (size_t)lunghezza_prodotto);
    prodotto[lunghezza_prodotto] = '\0';
    int resto = 0;
    for (int i = lunghezza_somma - 1; i >= 0; i--) {
        int v = (somma[i] - '0') * 5 + resto;
        prodotto[i + 1] = (char)('0' + v % 10);
        resto = v / 10;
    }
    prodotto[0] = (char)('0' + resto);
    free(somma);
    Decimale risultato;
    risultato.segno = 0;
    risultato.cifre = prodotto;
    risultato.quante = lunghezza_prodotto;
    risultato.esponente = minimo - 1;
    decimale_normalizza(&risultato);
    char *testo = decimale_a_testo(risultato);
    free(risultato.cifre);
    return testo;
}

/*: Arrotonda al più vicino un decimale a `cifre` cifre significative (mezzo pari). */
char *tm_decimale_precisione(const char *testo, int cifre) {
    Decimale d = decimale_da_testo(testo);
    if (cifre <= 0) cifre = 1;
    if (d.quante <= cifre) return decimale_a_testo(d);
    Decimale r = arrotonda_a_precisione(d, cifre);
    char *risultato = decimale_a_testo(r);
    free(r.cifre);
    return risultato;
}

/*: Quadrato esatto di un decimale come testo (senza arrotondare a 28 cifre). */
char *tm_decimale_quadrato_esatto(const char *base_testo) {
    Decimale b = decimale_da_testo(base_testo);
    int lunghezza = b.quante * 2;
    int *cifre = tm_alloc(sizeof(int) * (size_t)(lunghezza + 1));
    for (int i = b.quante - 1; i >= 0; i--)
        for (int j = b.quante - 1; j >= 0; j--)
            cifre[i + j + 1] += (b.cifre[i] - '0') * (b.cifre[j] - '0');
    for (int i = lunghezza; i > 0; i--) {
        cifre[i - 1] += cifre[i] / 10;
        cifre[i] %= 10;
    }
    char *testo = tm_alloc((size_t)lunghezza + 1);
    for (int i = 0; i < lunghezza; i++) testo[i] = (char)('0' + cifre[i]);
    testo[lunghezza] = '\0';
    free(cifre);
    Decimale prodotto;
    prodotto.segno = 0;
    prodotto.cifre = testo;
    prodotto.quante = lunghezza;
    prodotto.esponente = b.esponente * 2;
    decimale_normalizza(&prodotto);
    char *risultato = decimale_a_testo(prodotto);
    free(prodotto.cifre);
    return risultato;
}

/*: Confronta base² con target senza arrotondare il prodotto: serve alla radice quadrata. */
int tm_decimale_confronta_quadrato(const char *base_testo, const char *target_testo) {
    Decimale b = decimale_da_testo(base_testo);
    Decimale t = decimale_da_testo(target_testo);
    if (b.quante == 1 && b.cifre[0] == '0') return -decimale_confronta(t, b);
    /* prodotto esatto, fino a 2 × quante cifre */
    int lunghezza = b.quante * 2;
    int *cifre = tm_alloc(sizeof(int) * (size_t)(lunghezza + 1));
    for (int i = b.quante - 1; i >= 0; i--)
        for (int j = b.quante - 1; j >= 0; j--)
            cifre[i + j + 1] += (b.cifre[i] - '0') * (b.cifre[j] - '0');
    for (int i = lunghezza; i > 0; i--) {
        cifre[i - 1] += cifre[i] / 10;
        cifre[i] %= 10;
    }
    char *testo = tm_alloc((size_t)lunghezza + 1);
    for (int i = 0; i < lunghezza; i++) testo[i] = (char)('0' + cifre[i]);
    testo[lunghezza] = '\0';
    free(cifre);
    Decimale prodotto;
    prodotto.segno = 0;
    prodotto.cifre = testo;
    prodotto.quante = lunghezza;
    prodotto.esponente = b.esponente * 2;
    decimale_normalizza(&prodotto);
    int confronto = decimale_confronta(prodotto, t);
    free(prodotto.cifre);
    return confronto;
}

/*: Radice quadrata decimale correttamente arrotondata a `cifre` cifre significative.
    Bisezione con punto medio calcolato in modo esatto (×5 invece di ÷2), così l'ultima
    cifra non si perde prima dell'arrotondamento finale. */
char *tm_decimale_radice(const char *testo, int cifre) {
    if (tm_decimale_confronta(testo, "0") <= 0) return tm_strdup("0");
    double stima = tm_decimale_a_reale(testo);
    char *basso = tm_strdup("0");
    char *alto = tm_formatta("%.17g", (stima > 1 ? stima : 1.0) + 1.0);
    for (int giro = 0; giro < 400; giro++) {
        if (strcmp(basso, alto) == 0) break;
        char *medio = tm_decimale_medio(basso, alto);
        if (strcmp(medio, basso) == 0 || strcmp(medio, alto) == 0) {
            free(medio);
            break;
        }
        int confronto = tm_decimale_confronta_quadrato(medio, testo);
        if (confronto <= 0) {
            free(basso);
            basso = medio;
        } else {
            free(alto);
            alto = medio;
        }
    }
    char *punto = tm_decimale_medio(basso, alto);
    char *risultato = tm_decimale_precisione(punto, cifre);
    free(punto);
    free(basso);
    free(alto);
    return risultato;
}

/* ============================================================================ interfaccia */
char *tm_decimale_somma(const char *a, const char *b) {
    Decimale x = decimale_da_testo(a);
    Decimale y = decimale_da_testo(b);
    Decimale r = decimale_somma(x, y);
    return decimale_a_testo(r);
}

char *tm_decimale_sottrai(const char *a, const char *b) {
    Decimale x = decimale_da_testo(a);
    Decimale y = decimale_da_testo(b);
    return decimale_a_testo(decimale_sottrai(x, y));
}

char *tm_decimale_moltiplica(const char *a, const char *b) {
    Decimale x = decimale_da_testo(a);
    Decimale y = decimale_da_testo(b);
    return decimale_a_testo(decimale_moltiplica(x, y));
}

char *tm_decimale_dividi(const char *a, const char *b) {
    Decimale x = decimale_da_testo(a);
    Decimale y = decimale_da_testo(b);
    return decimale_a_testo(decimale_dividi(x, y));
}

char *tm_decimale_resto(const char *a, const char *b) {
    Decimale x = decimale_da_testo(a);
    Decimale y = decimale_da_testo(b);
    return decimale_a_testo(decimale_resto(x, y));
}

char *tm_decimale_potenza(const char *a, long long esponente) {
    Decimale x = decimale_da_testo(a);
    if (esponente < 0) {
        Decimale uno;
        uno.segno = 0;
        uno.cifre = tm_strdup("1");
        uno.quante = 1;
        uno.esponente = 0;
        Decimale positivo = decimale_potenza(x, -esponente);
        return decimale_a_testo(decimale_dividi(uno, positivo));
    }
    return decimale_a_testo(decimale_potenza(x, esponente));
}

int tm_decimale_confronta(const char *a, const char *b) {
    Decimale x = decimale_da_testo(a);
    Decimale y = decimale_da_testo(b);
    return decimale_confronta(x, y);
}

char *tm_decimale_quantizza(const char *a, int cifre) {
    Decimale x = decimale_da_testo(a);
    return decimale_a_testo(decimale_quantizza(x, cifre));
}

int tm_decimale_e_zero(const char *a) {
    Decimale x = decimale_da_testo(a);
    return x.quante == 1 && x.cifre[0] == '0';
}

char *tm_decimale_tronca(const char *a) {
    Decimale x = decimale_da_testo(a);
    if (x.esponente < 0) {
        int da_togliere = -x.esponente;
        if (da_togliere >= x.quante) {
            return tm_strdup("0");
        }
        x.quante -= da_togliere;
        x.cifre[x.quante] = '\0';
        x.esponente = 0;
    }
    return decimale_a_testo(x);
}

double tm_decimale_a_reale(const char *a) { return strtod(a, NULL); }

char *tm_decimale_da_reale(double valore) {
    char buffer[64];
    snprintf(buffer, sizeof(buffer), "%.17g", valore);
    Decimale d = decimale_da_testo(buffer);
    return decimale_a_testo(d);
}

char *tm_decimale_normalizza_testo(const char *testo) {
    Decimale d = decimale_da_testo(testo);
    return decimale_a_testo(d);
}

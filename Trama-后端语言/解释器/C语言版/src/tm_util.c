/*  Trama — utilità di base: allocazione, testo Unicode, terminale. */
#include "trama.h"

#include <sys/stat.h>

#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ============================================================================ memoria */
void *tm_alloc(size_t dimensione) {
    void *p = calloc(1, dimensione == 0 ? 1 : dimensione);
    if (p == NULL) {
        fputs("Trama: memoria esaurita.\n", stderr);
        exit(70);
    }
    return p;
}

void *tm_realloc(void *p, size_t dimensione) {
    void *q = realloc(p, dimensione == 0 ? 1 : dimensione);
    if (q == NULL) {
        fputs("Trama: memoria esaurita.\n", stderr);
        exit(70);
    }
    return q;
}

char *tm_strdup(const char *testo) {
    if (testo == NULL) return NULL;
    size_t n = strlen(testo);
    char *copia = tm_alloc(n + 1);
    memcpy(copia, testo, n + 1);
    return copia;
}

char *tm_strndup(const char *testo, size_t lunghezza) {
    char *copia = tm_alloc(lunghezza + 1);
    memcpy(copia, testo, lunghezza);
    copia[lunghezza] = '\0';
    return copia;
}

char *tm_formatta(const char *formato, ...) {
    va_list argomenti;
    va_start(argomenti, formato);
    va_list copia;
    va_copy(copia, argomenti);
    int n = vsnprintf(NULL, 0, formato, copia);
    va_end(copia);
    if (n < 0) n = 0;
    char *risultato = tm_alloc((size_t)n + 1);
    vsnprintf(risultato, (size_t)n + 1, formato, argomenti);
    va_end(argomenti);
    return risultato;
}

/* ============================================================================ UTF-8 */
int tm_utf8_code_point(const char *testo, size_t *consumati) {
    const unsigned char *s = (const unsigned char *)testo;
    if (s[0] == 0) {
        *consumati = 0;
        return -1;
    }
    if (s[0] < 0x80) {
        *consumati = 1;
        return s[0];
    }
    if ((s[0] & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
        *consumati = 2;
        return ((s[0] & 0x1F) << 6) | (s[1] & 0x3F);
    }
    if ((s[0] & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        *consumati = 3;
        return ((s[0] & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
    }
    if ((s[0] & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 &&
        (s[3] & 0xC0) == 0x80) {
        *consumati = 4;
        return ((s[0] & 0x07) << 18) | ((s[1] & 0x3F) << 12) | ((s[2] & 0x3F) << 6) |
               (s[3] & 0x3F);
    }
    *consumati = 1;
    return s[0];
}

size_t tm_utf8_lunghezza(const char *testo) {
    size_t quanti = 0;
    size_t consumati = 0;
    while (*testo) {
        tm_utf8_code_point(testo, &consumati);
        if (consumati == 0) break;
        testo += consumati;
        quanti++;
    }
    return quanti;
}

char *tm_utf8_carattere(const char *testo, size_t indice, size_t *ottetti) {
    size_t corrente = 0;
    size_t consumati = 0;
    while (*testo) {
        if (corrente == indice) {
            tm_utf8_code_point(testo, &consumati);
            if (ottetti) *ottetti = consumati;
            return tm_strndup(testo, consumati);
        }
        tm_utf8_code_point(testo, &consumati);
        if (consumati == 0) break;
        testo += consumati;
        corrente++;
    }
    if (ottetti) *ottetti = 0;
    return NULL;
}

void tm_utf8_aggiungi(char **buffer, size_t *lunghezza, size_t *capacita, uint32_t codice) {
    unsigned char byte[4];
    size_t n = 0;
    if (codice < 0x80) {
        byte[0] = (unsigned char)codice;
        n = 1;
    } else if (codice < 0x800) {
        byte[0] = (unsigned char)(0xC0 | (codice >> 6));
        byte[1] = (unsigned char)(0x80 | (codice & 0x3F));
        n = 2;
    } else if (codice < 0x10000) {
        byte[0] = (unsigned char)(0xE0 | (codice >> 12));
        byte[1] = (unsigned char)(0x80 | ((codice >> 6) & 0x3F));
        byte[2] = (unsigned char)(0x80 | (codice & 0x3F));
        n = 3;
    } else {
        byte[0] = (unsigned char)(0xF0 | (codice >> 18));
        byte[1] = (unsigned char)(0x80 | ((codice >> 12) & 0x3F));
        byte[2] = (unsigned char)(0x80 | ((codice >> 6) & 0x3F));
        byte[3] = (unsigned char)(0x80 | (codice & 0x3F));
        n = 4;
    }
    if (*lunghezza + n + 1 > *capacita) {
        while (*lunghezza + n + 1 > *capacita) *capacita = *capacita ? *capacita * 2 : 64;
        *buffer = tm_realloc(*buffer, *capacita);
    }
    memcpy(*buffer + *lunghezza, byte, n);
    *lunghezza += n;
    (*buffer)[*lunghezza] = '\0';
}

int tm_percorso_e_cartella(const char *percorso) {
    struct stat info;
    return percorso != NULL && stat(percorso, &info) == 0 && S_ISDIR(info.st_mode);
}

int tm_utf8_valido(const char *testo) {
    const unsigned char *s = (const unsigned char *)testo;
    while (*s) {
        if (*s < 0x80) {
            s++;
            continue;
        }
        if ((*s & 0xE0) == 0xC0) {
            if ((s[1] & 0xC0) != 0x80) return 0;
            s += 2;
            continue;
        }
        if ((*s & 0xF0) == 0xE0) {
            if ((s[1] & 0xC0) != 0x80 || (s[2] & 0xC0) != 0x80) return 0;
            s += 3;
            continue;
        }
        if ((*s & 0xF8) == 0xF0) {
            if ((s[1] & 0xC0) != 0x80 || (s[2] & 0xC0) != 0x80 || (s[3] & 0xC0) != 0x80)
                return 0;
            s += 4;
            continue;
        }
        return 0;
    }
    return 1;
}

/* ============================================================================ maiuscole */
/* Le conversioni seguono il riferimento Python per le scritture usate dai testi del
   progetto: ASCII, Latino-1, Latino esteso A, Greco e Cirillico. Fuori da questi intervalli
   il punto di codice resta invariato. «ß» diventa «SS» e «İ» diventa «i» più punto
   combinante, come nelle conversioni Unicode complete. */

static int punto_maiuscolo(uint32_t c, uint32_t *uscita) {
    uscita[0] = c;
    if (c < 0x80) {
        if (c >= 'a' && c <= 'z') uscita[0] = c - 32;
        return 1;
    }
    switch (c) {
        case 0x00DF: uscita[0] = 'S'; uscita[1] = 'S'; return 2;      /* ß */
        case 0x00B5: uscita[0] = 0x039C; return 1;                    /* µ */
        case 0x00FF: uscita[0] = 0x0178; return 1;                    /* ÿ */
        case 0x0131: uscita[0] = 'I'; return 1;                       /* ı */
        case 0x0149: uscita[0] = 0x02BC; uscita[1] = 'N'; return 2;   /* ŉ */
        case 0x017F: uscita[0] = 'S'; return 1;                       /* ſ */
        case 0x03C2: uscita[0] = 0x03A3; return 1;                    /* ς */
        case 0x0390:                                                  /* ΐ */
            uscita[0] = 0x0399;
            uscita[1] = 0x0308;
            uscita[2] = 0x0301;
            return 3;
        case 0x03B0:                                                  /* ΰ */
            uscita[0] = 0x03A5;
            uscita[1] = 0x0308;
            uscita[2] = 0x0301;
            return 3;
        case 0x03AC: uscita[0] = 0x0386; return 1;                    /* ά */
        case 0x03AD: uscita[0] = 0x0388; return 1;                    /* έ */
        case 0x03AE: uscita[0] = 0x0389; return 1;                    /* ή */
        case 0x03AF: uscita[0] = 0x038A; return 1;                    /* ί */
        case 0x03CC: uscita[0] = 0x038C; return 1;                    /* ό */
        case 0x03CD: uscita[0] = 0x038E; return 1;                    /* ύ */
        case 0x03CE: uscita[0] = 0x038F; return 1;                    /* ώ */
        default: break;
    }
    if ((c >= 0x00E0 && c <= 0x00F6 && c != 0x00F7) || (c >= 0x00F8 && c <= 0x00FE)) {
        uscita[0] = c - 0x20;
        return 1;
    }
    if ((c >= 0x0100 && c <= 0x012F) || (c >= 0x0132 && c <= 0x0137) ||
        (c >= 0x014A && c <= 0x0177)) {
        if (c % 2 == 1) uscita[0] = c - 1;
        return 1;
    }
    if ((c >= 0x0139 && c <= 0x0148) || (c >= 0x0179 && c <= 0x017E)) {
        if (c % 2 == 0) uscita[0] = c - 1;
        return 1;
    }
    if ((c >= 0x03B1 && c <= 0x03C1) || (c >= 0x03C3 && c <= 0x03CB)) {
        uscita[0] = c - 0x20;
        return 1;
    }
    if (c >= 0x0430 && c <= 0x044F) {
        uscita[0] = c - 0x20;
        return 1;
    }
    if (c >= 0x0450 && c <= 0x045F) {
        uscita[0] = c - 0x50;
        return 1;
    }
    return 1;
}

static int punto_minuscolo(uint32_t c, uint32_t *uscita) {
    uscita[0] = c;
    if (c < 0x80) {
        if (c >= 'A' && c <= 'Z') uscita[0] = c + 32;
        return 1;
    }
    switch (c) {
        case 0x0130: uscita[0] = 'i'; uscita[1] = 0x0307; return 2;   /* İ */
        case 0x0178: uscita[0] = 0x00FF; return 1;                    /* Ÿ */
        case 0x03A3: uscita[0] = 0x03C3; return 1;                    /* Σ */
        case 0x0386: uscita[0] = 0x03AC; return 1;                    /* Ά */
        case 0x0388: uscita[0] = 0x03AD; return 1;                    /* Έ */
        case 0x0389: uscita[0] = 0x03AE; return 1;                    /* Ή */
        case 0x038A: uscita[0] = 0x03AF; return 1;                    /* Ί */
        case 0x038C: uscita[0] = 0x03CC; return 1;                    /* Ό */
        case 0x038E: uscita[0] = 0x03CD; return 1;                    /* Ύ */
        case 0x038F: uscita[0] = 0x03CE; return 1;                    /* Ώ */
        default: break;
    }
    if ((c >= 0x00C0 && c <= 0x00D6 && c != 0x00D7) || (c >= 0x00D8 && c <= 0x00DE)) {
        uscita[0] = c + 0x20;
        return 1;
    }
    if ((c >= 0x0100 && c <= 0x012F) || (c >= 0x0132 && c <= 0x0137) ||
        (c >= 0x014A && c <= 0x0177)) {
        if (c % 2 == 0) uscita[0] = c + 1;
        return 1;
    }
    if ((c >= 0x0139 && c <= 0x0148) || (c >= 0x0179 && c <= 0x017E)) {
        if (c % 2 == 1) uscita[0] = c + 1;
        return 1;
    }
    if ((c >= 0x0391 && c <= 0x03A1) || (c >= 0x03A3 && c <= 0x03AB)) {
        uscita[0] = c + 0x20;
        return 1;
    }
    if (c >= 0x0410 && c <= 0x042F) {
        uscita[0] = c + 0x20;
        return 1;
    }
    if (c >= 0x0400 && c <= 0x040F) {
        uscita[0] = c + 0x50;
        return 1;
    }
    return 1;
}

/*: Vero se il punto di codice è una lettera con maiuscola e minuscola. */
static int punto_ha_caso(uint32_t c) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return 1;
    if (c >= 0x00C0 && c <= 0x00FF && c != 0x00D7 && c != 0x00F7) return 1;
    if (c >= 0x0100 && c <= 0x017F) return c != 0x0138;
    if (c >= 0x0386 && c <= 0x03CE && c != 0x0387) return 1;
    if ((c >= 0x0400 && c <= 0x042F) || (c >= 0x0430 && c <= 0x045F)) return 1;
    return 0;
}

/*: modo 0 = maiuscolo, 1 = minuscolo, 2 = stile titolo. */
static char *cambia_caso(const char *testo, int modo) {
    char *risultato = NULL;
    size_t lunghezza = 0;
    size_t capacita = 0;
    int precedente_lettera = 0;
    const char *p = testo;
    while (*p != '\0') {
        size_t consumati = 0;
        int codice = tm_utf8_code_point(p, &consumati);
        if (codice < 0 || consumati == 0) break;
        uint32_t c = (uint32_t)codice;
        uint32_t uscita[3];
        int quanti;
        if (modo == 2) {
            if (punto_ha_caso(c)) {
                if (!precedente_lettera && c == 0x00DF) {
                    uscita[0] = 'S';
                    uscita[1] = 's';
                    quanti = 2;
                } else {
                    quanti = precedente_lettera ? punto_minuscolo(c, uscita)
                                                : punto_maiuscolo(c, uscita);
                }
                precedente_lettera = 1;
            } else {
                uscita[0] = c;
                quanti = 1;
                /* i segni combinanti non interrompono la parola */
                if (!(c >= 0x0300 && c <= 0x036F)) precedente_lettera = 0;
            }
        } else {
            quanti = modo == 0 ? punto_maiuscolo(c, uscita) : punto_minuscolo(c, uscita);
        }
        for (int i = 0; i < quanti; i++)
            tm_utf8_aggiungi(&risultato, &lunghezza, &capacita, uscita[i]);
        p += consumati;
    }
    if (risultato == NULL) return tm_strdup("");
    return risultato;
}

char *tm_testo_maiuscolo(const char *testo) { return cambia_caso(testo, 0); }
char *tm_testo_minuscolo(const char *testo) { return cambia_caso(testo, 1); }
char *tm_testo_titolo(const char *testo) { return cambia_caso(testo, 2); }

/* ============================================================================ terminale */
int tm_e_terminale(void) {
    return isatty(fileno(stdout)) != 0;
}

int tm_stdin_interattivo(void) {
    return isatty(fileno(stdin)) != 0;
}

void tm_pulisci_terminale(void) {
    if (!tm_e_terminale()) return;
    fputs("\033[2J\033[H", stdout);
    fflush(stdout);
}

char *tm_lingua_console(void) {
    const char *lingua = getenv("LANG");
    if (lingua == NULL) lingua = getenv("LC_ALL");
    if (lingua == NULL) lingua = getenv("LC_MESSAGES");
    if (lingua == NULL) return tm_strdup("it");
    if (strncmp(lingua, "it", 2) == 0) return tm_strdup("it");
    return tm_strdup("it");
}

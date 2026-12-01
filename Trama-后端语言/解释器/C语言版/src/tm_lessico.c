/*  Trama — analizzatore lessicale.

    Trasforma il sorgente UTF-8 in token con posizione (riga, colonna), gestendo:

    * BOM e normalizzazione delle fine di riga (CRLF → LF);
    * indentazione logica con INDENTAZIONE/DEDENTAZIONE (una tabulazione vale 8 spazi);
    * numeri interi con «_», decimali con virgola e reali con esponente;
    * testi con caporali «…» o virgolette doppie, escape e interpolazione {…};
    * commenti di riga «#» e di blocco «#= … =#»;
    * continuazione della riga logica dopo un operatore binario o dentro parentesi.
*/
#include "trama.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================ vocabolario */
static const char *const PAROLE_RISERVATE[] = {
    "azione",   "aggiorna", "altrimenti", "annoda",    "applica",  "attendi",  "campo",
    "caso",     "chiudi",   "come",       "con",       "continua", "di",       "e",
    "entro",    "esegui",   "esporta",    "falso",     "ferma",    "fili",     "filo",
    "finalmente", "fisso",  "in",         "intreccia", "lancia",   "mentre",   "mostra",
    "motivo",   "non",      "nodo",       "nullo",     "o",        "ogni",     "per",
    "produci",  "prova",    "quando",     "restituisci", "riprendi", "ripeti",  "risorsa",
    "scegli",   "se",       "sospendi",   "struttura", "tela",     "usa",      "vero",
};

static const char *const TIPI_CONOSCIUTI[] = {
    "intero", "decimale", "reale", "testo", "logico", "lista", "mappa", "insieme",
    "tupla", "intervallo", "data", "istante", "durata", "binario", "esito", "qualsiasi",
    "nullo", "filo", "nodo", "struttura",
};

int tm_e_parola_riservata(const char *nome) {
    for (size_t i = 0; i < sizeof(PAROLE_RISERVATE) / sizeof(PAROLE_RISERVATE[0]); i++) {
        if (strcmp(nome, PAROLE_RISERVATE[i]) == 0) return 1;
    }
    return 0;
}

int tm_e_tipo_conosciuto(const char *nome) {
    for (size_t i = 0; i < sizeof(TIPI_CONOSCIUTI) / sizeof(TIPI_CONOSCIUTI[0]); i++) {
        if (strcmp(nome, TIPI_CONOSCIUTI[i]) == 0) return 1;
    }
    return 0;
}

/*: Operatori, dal più lungo al più corto: l'ordine conta nel riconoscimento. */
static const char *const OPERATORI[] = {
    "..=", "??", "?.", "→", "×", "÷", "−", "·", "≤", "≥", "≠", "..", "<=", ">=", "<>",
    "!=", "==", "//", "+", "-", "*", "/", "%", "^", "=", "<", ">", "(", ")", "[", "]",
    "{", "}", ",", ";", ":", ".", "?", "!", "|", "&", "@", "#",
};

static const char *const CONTINUATORI[] = {
    "+", "-", "−", "*", "×", "/", "÷", "//", "%", "^", "·", "=", "==", "≠", "!=", "<>",
    "<", ">", "<=", ">=", "≤", "≥", "..", "..=", "→", ",", ";", "&", "|",
};

/* ============================================================================ stato */
typedef struct {
    char *sorgente;
    size_t lunghezza;
    size_t posizione;
    int riga;
    int colonna;
    const char *nome_file;
    Token *token;
    int quanti;
    int capacita;
    long *pile_indentazione;
    int quante_indentazioni;
    int capacita_indentazioni;
    char *parentesi;   /* pila dei delimitatori aperti */
    int quante_parentesi;
    int capacita_parentesi;
    int attesa_nuova_riga;
    int a_inizio_riga;
} Lessico;

static void emetti(Lessico *l, Token token) {
    if (l->quanti == l->capacita) {
        l->capacita = l->capacita ? l->capacita * 2 : 64;
        l->token = tm_realloc(l->token, sizeof(Token) * (size_t)l->capacita);
    }
    l->token[l->quanti++] = token;
}

static Token token_nuovo(GenereToken genere, char *valore, Posizione posizione, int livello) {
    Token t;
    memset(&t, 0, sizeof(t));
    t.genere = genere;
    t.valore = valore;
    t.testo = valore ? tm_strdup(valore) : NULL;
    t.posizione = posizione;
    t.livello = livello;
    return t;
}

static Posizione pos_corrente(Lessico *l) {
    Posizione p;
    p.riga = l->riga;
    p.colonna = l->colonna;
    p.file = l->nome_file;
    return p;
}

static char cur(Lessico *l) {
    if (l->posizione < l->lunghezza) return l->sorgente[l->posizione];
    return '\0';
}

static char peek(Lessico *l, size_t scostamento) {
    if (l->posizione + scostamento < l->lunghezza)
        return l->sorgente[l->posizione + scostamento];
    return '\0';
}

static int inizia_con(Lessico *l, const char *testo) {
    size_t n = strlen(testo);
    if (l->posizione + n > l->lunghezza) return 0;
    return memcmp(l->sorgente + l->posizione, testo, n) == 0;
}

static void avanza(Lessico *l, size_t passi) {
    for (size_t i = 0; i < passi; i++) {
        if (l->posizione >= l->lunghezza) break;
        if (l->sorgente[l->posizione] == '\n') {
            l->riga++;
            l->colonna = 1;
        } else {
            l->colonna++;
        }
        l->posizione++;
    }
}

static int livello_corrente(Lessico *l) { return l->quante_indentazioni - 1; }

/* ============================================================================ categorie */
static int byte_parte(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
           c == '_' || c >= 0xC0 || (c >= 0x80 && c < 0xC0);
}

static int e_cifra(char c) { return c >= '0' && c <= '9'; }

/* ============================================================================ errori */
static void errore_lessicale(Lessico *l, const char *codice, Posizione posizione,
                             const char *suggerimento, const char *formato, ...) {
    char messaggio[1024];
    va_list argomenti;
    va_start(argomenti, formato);
    vsnprintf(messaggio, sizeof(messaggio), formato, argomenti);
    va_end(argomenti);
    tm_errore_imposta_sorgente(l->sorgente);
    tm_errore_lancia(codice, posizione, suggerimento, "%s", messaggio);
}

/* ============================================================================ sono un testo? */
/* « e » iniziano entrambi con il byte 0xC2; il secondo byte è 0xAB o 0xBB. */
static int e_caporale_aperto(Lessico *l) { return (unsigned char)cur(l) == 0xC2 && (unsigned char)peek(l, 1) == 0xAB; }
static int e_caporale_chiuso(Lessico *l) { return (unsigned char)cur(l) == 0xC2 && (unsigned char)peek(l, 1) == 0xBB; }
static int testo_annidato_apre(Lessico *l) { return e_caporale_aperto(l) || cur(l) == '"'; }

/* ============================================================================ numeri */
static void numero(Lessico *l) {
    Posizione posizione = pos_corrente(l);
    size_t inizio = l->posizione;
    while (e_cifra(cur(l)) || cur(l) == '_') avanza(l, 1);
    char *grezzo = tm_strndup(l->sorgente + inizio, l->posizione - inizio);
    if (grezzo[0] == '_' || grezzo[strlen(grezzo) - 1] == '_' || strstr(grezzo, "__") != NULL) {
        free(grezzo);
        errore_lessicale(l, "TR-0102", posizione,
                         "Usare «_» solo tra due gruppi di cifre, per esempio 1_000_000.",
                         "Il numero usa i separatori «_» in modo non valido.");
        return;
    }
    if (cur(l) == ',' && e_cifra(peek(l, 1))) {
        avanza(l, 1);
        size_t inizio_decimali = l->posizione;
        while (e_cifra(cur(l)) || cur(l) == '_') avanza(l, 1);
        char *decimali = tm_strndup(l->sorgente + inizio_decimali, l->posizione - inizio_decimali);
        if (decimali[0] == '_' || decimali[strlen(decimali) - 1] == '_' ||
            strstr(decimali, "__") != NULL) {
            free(grezzo);
            free(decimali);
            errore_lessicale(l, "TR-0102", posizione,
                             "Usare «_» solo tra due gruppi di cifre.",
                             "La parte decimale usa i separatori «_» in modo non valido.");
            return;
        }
        char *valore = tm_formatta("%s,%s", grezzo, decimali);
        free(decimali);
        if (cur(l) == 'e' || cur(l) == 'E') {
            /* reale con esponente */
            size_t inizio_esponente = l->posizione;
            avanza(l, 1);
            if (cur(l) == '+' || cur(l) == '-') avanza(l, 1);
            if (!e_cifra(cur(l))) {
                free(grezzo);
                free(valore);
                errore_lessicale(l, "TR-0102", posizione,
                                 "Scrivere per esempio 1,5e10 oppure 2e-3.",
                                 "La notazione esponenziale non è seguita da un esponente numerico.");
                return;
            }
            while (e_cifra(cur(l))) avanza(l, 1);
            char *esponente = tm_strndup(l->sorgente + inizio_esponente, l->posizione - inizio_esponente);
            char *testo = tm_formatta("%s%s", valore, esponente);
            for (char *p = testo; *p; p++)
                if (*p == ',') *p = '.';
            free(esponente);
            free(valore);
            emetti(l, token_nuovo(TK_REALE, testo, posizione, livello_corrente(l)));
            free(grezzo);
            return;
        }
        {
            char *pulito = tm_strdup(valore);
            char *destinazione = pulito;
            for (char *s = valore; *s; s++)
                if (*s != '_') *destinazione++ = *s;
            *destinazione = '\0';
            free(valore);
            emetti(l, token_nuovo(TK_DECIMALE, pulito, posizione, livello_corrente(l)));
        }
        free(grezzo);
        return;
    }
    if (cur(l) == 'e' || cur(l) == 'E') {
        size_t inizio_esponente = l->posizione;
        avanza(l, 1);
        if (cur(l) == '+' || cur(l) == '-') avanza(l, 1);
        if (!e_cifra(cur(l))) {
            free(grezzo);
            errore_lessicale(l, "TR-0102", posizione,
                             "Scrivere per esempio 1,5e10 oppure 2e-3.",
                             "La notazione esponenziale non è seguita da un esponente numerico.");
            return;
        }
        while (e_cifra(cur(l))) avanza(l, 1);
        char *esponente = tm_strndup(l->sorgente + inizio_esponente, l->posizione - inizio_esponente);
        char *testo = tm_formatta("%s%s", grezzo, esponente);
        free(esponente);
        emetti(l, token_nuovo(TK_REALE, testo, posizione, livello_corrente(l)));
        free(grezzo);
        return;
    }
    char *pulito = tm_alloc(strlen(grezzo) + 1);
    char *destinazione = pulito;
    for (char *s = grezzo; *s; s++)
        if (*s != '_') *destinazione++ = *s;
    *destinazione = '\0';
    free(grezzo);
    emetti(l, token_nuovo(TK_INTERO, pulito, posizione, livello_corrente(l)));
}

/* ============================================================================ testi */
char tm_escape_multibyte[8];

static char escape(Lessico *l, Posizione posizione_testo) {
    char carattere = cur(l);
    avanza(l, 1);
    /* \« e \»: caporali protetti dall'escape, due ottetti */
    if ((unsigned char)carattere == 0xC2) {
        unsigned char secondo = (unsigned char)cur(l);
        if (secondo == 0xAB || secondo == 0xBB) {
            avanza(l, 1);
            tm_escape_multibyte[0] = (char)0xC2;
            tm_escape_multibyte[1] = (char)secondo;
            tm_escape_multibyte[2] = '\0';
            return 1;
        }
    }
    switch (carattere) {
        case '"': return '"';
        case '\\': return '\\';
        case 'n': return '\n';
        case 't': return '\t';
        case 'r': return '\r';
        case '0': return '\0';
        case '{': return '{';
        case '}': return '}';
        case 'u': {
            if (cur(l) != '{') break;
            avanza(l, 1);
            size_t inizio = l->posizione;
            while (cur(l) && cur(l) != '}') avanza(l, 1);
            if (cur(l) != '}') {
                errore_lessicale(l, "TR-0107", posizione_testo,
                                 "Scrivere per esempio \\u{1F600}.",
                                 "La sequenza di escape «\\u{…}» non è chiusa da «}».");
                return 0;
            }
            char *cifre = tm_strndup(l->sorgente + inizio, l->posizione - inizio);
            avanza(l, 1);
            unsigned long codice = 0;
            int valido = strlen(cifre) > 0 && strlen(cifre) <= 8;
            for (char *p = cifre; *p && valido; p++) {
                int c = (unsigned char)*p;
                int valore;
                if (c >= '0' && c <= '9') valore = c - '0';
                else if (c >= 'a' && c <= 'f') valore = c - 'a' + 10;
                else if (c >= 'A' && c <= 'F') valore = c - 'A' + 10;
                else { valido = 0; break; }
                codice = codice * 16 + (unsigned long)valore;
                if (codice > 0x10FFFF) valido = 0;
            }
            if (!valido) {
                char messaggio[256];
                snprintf(messaggio, sizeof(messaggio),
                         "La sequenza «\\u{%s}» non contiene un codice esadecimale valido.", cifre);
                free(cifre);
                errore_lessicale(l, "TR-0107", posizione_testo,
                                 "Usare da 1 a 6 cifre esadecimali.", "%s", messaggio);
                return 0;
            }
            free(cifre);
            /* restituisce il primo byte, gli altri vengono accodati dal chiamante */
            l->colonna = l->colonna; /* nessuna azione */
            {
                /* codifichiamo il code point in una stringa statica a scorrimento */
                char buffer[8];
                memset(buffer, 0, sizeof(buffer));
                size_t lunghezza = 0, capacita = sizeof(buffer);
                char *b = buffer;
                tm_utf8_aggiungi(&b, &lunghezza, &capacita, (uint32_t)codice);
                if (b != buffer) {
                    memcpy(buffer, b, lunghezza + 1);
                    free(b);
                }
                /* il chiamante accoda il contenuto tramite una variabile globale */
                memcpy(tm_escape_multibyte, buffer, sizeof(buffer));
                return buffer[0] == 0 ? 0 : 1; /* segnala multibyte */
            }
        }
        default: break;
    }
    errore_lessicale(l, "TR-0107", posizione_testo,
                     "Escape ammessi: \\\" \\« \\» \\\\ \\n \\t \\r \\0 \\u{XXXX} \\{ \\}.",
                     "La sequenza di escape «\\%c» non è riconosciuta.", carattere);
    return 0;
}

static void analizza_testo(Lessico *l) {
    Posizione posizione = pos_corrente(l);
    int caporali = e_caporale_aperto(l);
    const char *apertura = caporali ? "«" : "\"";
    const char *chiusura = caporali ? "»" : "\"";
    avanza(l, caporali ? 2 : 1);
    PezzoTesto *pezzi = NULL;
    int quanti = 0, capacita = 0;
    char *buffer = tm_alloc(64);
    size_t lunghezza = 0, cap_buffer = 64;
    Posizione inizio_pezzo = pos_corrente(l);
    buffer[0] = '\0';

#define CHIUDI_PEZZO()                                                                    \
    do {                                                                                  \
        if (lunghezza > 0) {                                                              \
            if (quanti == capacita) {                                                     \
                capacita = capacita ? capacita * 2 : 8;                                    \
                pezzi = tm_realloc(pezzi, sizeof(PezzoTesto) * (size_t)capacita);          \
            }                                                                             \
            memset(&pezzi[quanti], 0, sizeof(PezzoTesto));                                 \
            pezzi[quanti].interpolazione = 0;                                              \
            pezzi[quanti].testo = tm_strdup(buffer);                                       \
            pezzi[quanti].posizione = inizio_pezzo;                                        \
            quanti++;                                                                      \
            buffer[0] = '\0';                                                              \
            lunghezza = 0;                                                                 \
        }                                                                                 \
        inizio_pezzo = pos_corrente(l);                                                    \
    } while (0)

    while (1) {
        char carattere = cur(l);
        /* i caporali e le virgolette sono sequenze UTF-8: si confrontano per intero */
        if (carattere == '"') {
            if (!caporali) {
                avanza(l, 1);
                break;
            }
            /* in un testo tra caporali la virgoletta è un carattere come gli altri */
        } else if (e_caporale_chiuso(l)) {
            if (caporali) {
                avanza(l, 2);
                break;
            }
            /* «» in un testo tra virgolette doppie è un carattere come gli altri */
        }
        if (carattere == '\0') {
            free(buffer);
            for (int i = 0; i < quanti; i++) free(pezzi[i].testo);
            free(pezzi);
            errore_lessicale(l, "TR-0106", posizione,
                             "Chiudere il testo sulla stessa riga oppure su una riga successiva.",
                             "Il testo aperto con %s non è stato chiuso con %s.", apertura,
                             chiusura);
            return;
        }
        if ((unsigned char)carattere >= 0x80) {
            /* carattere multibyte (lettere accentuate, simboli): si copia per intero */
            size_t consumati = 0;
            tm_utf8_code_point(l->sorgente + l->posizione, &consumati);
            for (size_t k = 0; k < consumati; k++) {
                if (lunghezza + 2 > cap_buffer) {
                    cap_buffer *= 2;
                    buffer = tm_realloc(buffer, cap_buffer);
                }
                buffer[lunghezza++] = l->sorgente[l->posizione + k];
                buffer[lunghezza] = '\0';
            }
            avanza(l, consumati);
            continue;
        }
        if (carattere == '\\') {
            Posizione pos_escape = pos_corrente(l);
            avanza(l, 1);
            char valore = escape(l, pos_escape);
            if (valore == 1 && tm_escape_multibyte[0] != 0) {
                for (int i = 0; tm_escape_multibyte[i]; i++) {
                    char c = tm_escape_multibyte[i];
                    if (lunghezza + 2 > cap_buffer) {
                        cap_buffer *= 2;
                        buffer = tm_realloc(buffer, cap_buffer);
                    }
                    buffer[lunghezza++] = c;
                    buffer[lunghezza] = '\0';
                }
                tm_escape_multibyte[0] = 0;
            } else if (valore != 0) {
                if (lunghezza + 2 > cap_buffer) {
                    cap_buffer *= 2;
                    buffer = tm_realloc(buffer, cap_buffer);
                }
                buffer[lunghezza++] = valore;
                buffer[lunghezza] = '\0';
            } else if (tm_errore_attivo()) {
                free(buffer);
                return;
            }
            continue;
        }
        if (carattere != '{') {
            /* carattere normale: si copia nel buffer corrente */
            if (lunghezza + 2 > cap_buffer) {
                cap_buffer *= 2;
                buffer = tm_realloc(buffer, cap_buffer);
            }
            buffer[lunghezza++] = carattere;
            buffer[lunghezza] = '\0';
            avanza(l, 1);
            continue;
        }
        if (carattere == '{') {
            CHIUDI_PEZZO();
            /* analisi dell'interpolazione */
            Posizione pos_interpolazione = pos_corrente(l);
            avanza(l, 1);
            size_t inizio = l->posizione;
            int profondita = 1;
            while (l->posizione < l->lunghezza) {
                char c = cur(l);
                if (c == '{') profondita++;
                else if (c == '}') {
                    profondita--;
                    if (profondita == 0) break;
                } else if (testo_annidato_apre(l)) {
                    int annidato_caporali = e_caporale_aperto(l);
                    avanza(l, annidato_caporali ? 2 : 1);
                    while (l->posizione < l->lunghezza &&
                           !(annidato_caporali ? e_caporale_chiuso(l) : cur(l) == '"')) {
                        if (cur(l) == '\\') avanza(l, 1);
                        avanza(l, 1);
                    }
                    if (l->posizione < l->lunghezza) avanza(l, annidato_caporali ? 2 : 1);
                    continue;
                }
                avanza(l, 1);
            }
            if (l->posizione >= l->lunghezza) {
                free(buffer);
                errore_lessicale(l, "TR-0108", pos_interpolazione,
                                 "Chiudere l'espressione interpolata con «}», oppure scrivere «\\{» "
                                 "per una graffa letterale.",
                                 "L'interpolazione aperta con «{» non è stata chiusa con «}».");
                return;
            }
            char *contenuto = tm_strndup(l->sorgente + inizio, l->posizione - inizio);
            avanza(l, 1);
            if (contenuto[0] == '\0' || strspn(contenuto, " \t\n") == strlen(contenuto)) {
                free(contenuto);
                free(buffer);
                errore_lessicale(l, "TR-0108", pos_interpolazione,
                                 "Inserire un'espressione tra le graffe.",
                                 "L'interpolazione «{}» è vuota.");
                return;
            }
            int quanti_sotto = 0;
            Token *sotto = tm_lessico(contenuto, l->nome_file, &quanti_sotto);
            if (quanti == capacita) {
                capacita = capacita ? capacita * 2 : 8;
                pezzi = tm_realloc(pezzi, sizeof(PezzoTesto) * (size_t)capacita);
            }
            memset(&pezzi[quanti], 0, sizeof(PezzoTesto));
            pezzi[quanti].interpolazione = 1;
            pezzi[quanti].token = sotto;
            pezzi[quanti].quanti_token = quanti_sotto;
            pezzi[quanti].posizione = pos_interpolazione;
            quanti++;
            free(contenuto);
            inizio_pezzo = pos_corrente(l);
            continue;
        }
        if (lunghezza + 2 > cap_buffer) {
            cap_buffer *= 2;
            buffer = tm_realloc(buffer, cap_buffer);
        }
        buffer[lunghezza++] = carattere;
        buffer[lunghezza] = '\0';
        avanza(l, 1);
    }
    CHIUDI_PEZZO();
#undef CHIUDI_PEZZO
    free(buffer);
    Token t = token_nuovo(TK_TESTO, tm_strdup("testo"), posizione, livello_corrente(l));
    t.pezzi = pezzi;
    t.quanti_pezzi = quanti;
    emetti(l, t);
}

/* ============================================================================ commenti */
static void commento(Lessico *l) {
    Posizione posizione = pos_corrente(l);
    if (peek(l, 1) == '=') {
        avanza(l, 2);
        while (l->posizione < l->lunghezza && !inizia_con(l, "=#")) avanza(l, 1);
        if (l->posizione >= l->lunghezza) {
            errore_lessicale(l, "TR-0109", posizione, "Chiudere il commento con «=#».",
                             "Il commento di blocco aperto con «#=» non è mai stato chiuso.");
            return;
        }
        avanza(l, 2);
        return;
    }
    while (l->posizione < l->lunghezza && cur(l) != '\n') avanza(l, 1);
}

/* ============================================================================ identificatori */
static void identificatore(Lessico *l, int forza) {
    Posizione posizione = pos_corrente(l);
    size_t inizio = l->posizione;
    while (l->posizione < l->lunghezza) {
        unsigned char c = (unsigned char)cur(l);
        /* i caporali « (C2 AB) e » (C2 BB) non fanno parte di un identificatore */
        if (c == 0xC2) {
            unsigned char secondo = (unsigned char)peek(l, 1);
            if (secondo == 0xAB || secondo == 0xBB) break;
        }
        if (!byte_parte(c)) break;
        avanza(l, 1);
    }
    if (l->posizione == inizio) {
        /* nessun byte consumato: il carattere isolato non è un identificatore valido */
        char messaggio[128];
        if ((unsigned char)cur(l) == 0xC2 && (unsigned char)peek(l, 1) == 0xBB)
            snprintf(messaggio, sizeof(messaggio),
                     "Il carattere «» non è riconosciuto dal linguaggio Trama.");
        else
            snprintf(messaggio, sizeof(messaggio),
                     "Il carattere al byte %zu non è riconosciuto dal linguaggio Trama.",
                     l->posizione);
        tm_errore_imposta_riga("");
        errore_lessicale(l, "TR-0101", posizione,
                         "Controllare il sorgente: sono ammessi lettere Unicode, cifre, "
                         "operatori dell'elenco ufficiale e testo tra caporali.",
                         "%s", messaggio);
        return;
    }
    char *nome = tm_strndup(l->sorgente + inizio, l->posizione - inizio);
    if (forza || !tm_e_parola_riservata(nome)) {
        emetti(l, token_nuovo(TK_IDENTIFICATORE, nome, posizione, livello_corrente(l)));
    } else {
        emetti(l, token_nuovo(TK_PAROLA, nome, posizione, livello_corrente(l)));
    }
}

/* ============================================================================ operatori */
static int operatore(Lessico *l) {
    for (size_t i = 0; i < sizeof(OPERATORI) / sizeof(OPERATORI[0]); i++) {
        const char *simbolo = OPERATORI[i];
        if (!inizia_con(l, simbolo)) continue;
        Posizione posizione = pos_corrente(l);
        size_t n = strlen(simbolo);
        avanza(l, n);
        if (l->quante_parentesi == l->capacita_parentesi) {
            l->capacita_parentesi = l->capacita_parentesi ? l->capacita_parentesi * 2 : 16;
            l->parentesi = tm_realloc(l->parentesi, (size_t)l->capacita_parentesi);
        }
        if (strcmp(simbolo, "(") == 0 || strcmp(simbolo, "[") == 0 || strcmp(simbolo, "{") == 0) {
            l->parentesi[l->quante_parentesi++] = simbolo[0];
        } else if (strcmp(simbolo, ")") == 0 || strcmp(simbolo, "]") == 0 ||
                   strcmp(simbolo, "}") == 0) {
            char atteso = simbolo[0] == ')' ? '(' : (simbolo[0] == ']' ? '[' : '{');
            if (l->quante_parentesi == 0 || l->parentesi[l->quante_parentesi - 1] != atteso) {
                errore_lessicale(l, "TR-0201", posizione,
                                 "Controllare le parentesi della riga.",
                                 "La chiusura «%s» non corrisponde a nessuna apertura aperta.",
                                 simbolo);
                return 1;
            }
            l->quante_parentesi--;
        }
        l->attesa_nuova_riga = 0;
        emetti(l, token_nuovo(TK_OPERATORE, tm_strdup(simbolo), posizione, livello_corrente(l)));
        return 1;
    }
    return 0;
}

/* ============================================================================ indentazione */
static void gestisci_indentazione(Lessico *l) {
    long larghezza = 0;
    int ha_tab = 0, ha_spazi = 0;
    size_t inizio = l->posizione;
    while (l->posizione < l->lunghezza && (cur(l) == ' ' || cur(l) == '\t')) {
        if (cur(l) == '\t') {
            ha_tab = 1;
            larghezza += 8 - (larghezza % 8);
        } else {
            ha_spazi = 1;
            larghezza += 1;
        }
        avanza(l, 1);
    }
    if (cur(l) == '\n' || cur(l) == '\0' || cur(l) == '#') {
        l->a_inizio_riga = 0;
        if (cur(l) == '#') commento(l);
        while (cur(l) == ' ' || cur(l) == '\t') avanza(l, 1);
        if (cur(l) == '\n') {
            avanza(l, 1);
            l->a_inizio_riga = 1;
        } else if (cur(l) == '\0') {
            l->posizione = l->lunghezza;
            l->a_inizio_riga = 1;
        } else {
            l->a_inizio_riga = 1;
        }
        return;
    }
    if (ha_tab && ha_spazi) {
        l->posizione = inizio;
        l->colonna = 1;
        errore_lessicale(l, "TR-0110", pos_corrente(l),
                         "Usare spazi oppure tabulazioni in modo uniforme; una tabulazione vale "
                         "8 spazi.",
                         "L'indentazione mescola tabulazioni e spazi sulla stessa riga.");
        return;
    }
    l->a_inizio_riga = 0;
    if (l->quante_parentesi > 0) return; /* dentro un raggruppamento il rientro è impaginazione */
    int livello = l->quante_indentazioni - 1;
    long corrente = l->pile_indentazione[l->quante_indentazioni - 1];
    if (larghezza > corrente) {
        if (l->quante_indentazioni == l->capacita_indentazioni) {
            l->capacita_indentazioni = l->capacita_indentazioni ? l->capacita_indentazioni * 2 : 16;
            l->pile_indentazione =
                tm_realloc(l->pile_indentazione, sizeof(long) * (size_t)l->capacita_indentazioni);
        }
        l->pile_indentazione[l->quante_indentazioni++] = larghezza;
        emetti(l, token_nuovo(TK_INDENTAZIONE, tm_formatta("%ld", larghezza), pos_corrente(l),
                              livello + 1));
        l->attesa_nuova_riga = 0;
    } else if (larghezza < corrente) {
        while (l->quante_indentazioni > 1 && l->pile_indentazione[l->quante_indentazioni - 1] > larghezza) {
            l->quante_indentazioni--;
            livello--;
            emetti(l, token_nuovo(TK_DEDENTAZIONE, tm_strdup(""), pos_corrente(l), livello));
        }
        if (l->pile_indentazione[l->quante_indentazioni - 1] != larghezza) {
            l->quante_indentazioni++;
            errore_lessicale(l, "TR-0104", pos_corrente(l),
                             "Allineare il blocco a un rientro già usato nel file.",
                             "Il rientro non corrisponde a nessun livello aperto.");
            return;
        }
        l->attesa_nuova_riga = 0;
    } else {
        l->attesa_nuova_riga = 0;
    }
}

/* ============================================================================ fine riga */
static void fine_riga(Lessico *l) {
    Posizione posizione = pos_corrente(l);
    avanza(l, 1);
    if (l->quante_parentesi > 0) {
        l->a_inizio_riga = 0;
        return;
    }
    if (l->quanti > 0 && l->token[l->quanti - 1].genere == TK_OPERATORE &&
        l->token[l->quanti - 1].posizione.riga == posizione.riga) {
        const char *valore = l->token[l->quanti - 1].valore;
        for (size_t i = 0; i < sizeof(CONTINUATORI) / sizeof(CONTINUATORI[0]); i++) {
            if (strcmp(valore, CONTINUATORI[i]) == 0) {
                l->a_inizio_riga = 0;
                return;
            }
        }
    }
    l->a_inizio_riga = 1;
    if (l->attesa_nuova_riga) return;
    emetti(l, token_nuovo(TK_FINE_RIGA, tm_strdup("\\n"), posizione, l->quante_indentazioni - 1));
    l->attesa_nuova_riga = 1;
}

/* ============================================================================ ingresso */
Token *tm_lessico(const char *testo, const char *nome_file, int *quanti) {
    Lessico l;
    memset(&l, 0, sizeof(l));
    size_t lunghezza = strlen(testo);
    /* BOM */
    if (lunghezza >= 3 && (unsigned char)testo[0] == 0xEF && (unsigned char)testo[1] == 0xBB &&
        (unsigned char)testo[2] == 0xBF) {
        testo += 3;
        lunghezza -= 3;
    }
    l.sorgente = tm_alloc(lunghezza + 1);
    size_t j = 0;
    for (size_t i = 0; i < lunghezza; i++) {
        if (testo[i] == '\r' && i + 1 < lunghezza && testo[i + 1] == '\n') continue;
        if (testo[i] == '\r') {
            l.sorgente[j++] = '\n';
            continue;
        }
        l.sorgente[j++] = testo[i];
    }
    l.sorgente[j] = '\0';
    l.lunghezza = j;
    l.nome_file = nome_file;
    l.riga = 1;
    l.colonna = 1;
    l.a_inizio_riga = 1;
    l.capacita_indentazioni = 16;
    l.pile_indentazione = tm_alloc(sizeof(long) * (size_t)l.capacita_indentazioni);
    l.pile_indentazione[0] = 0;
    l.quante_indentazioni = 1;

    while (l.posizione < l.lunghezza) {
        if (l.a_inizio_riga) {
            gestisci_indentazione(&l);
            if (l.posizione >= l.lunghezza) break;
            if (tm_errore_attivo()) break;
            if (l.a_inizio_riga) continue;
        }
        char carattere = cur(&l);
        if (carattere == '\n') {
            fine_riga(&l);
            continue;
        }
        if (carattere == '#') {
            commento(&l);
            continue;
        }
        if (carattere == ' ' || carattere == '\t') {
            avanza(&l, 1);
            continue;
        }
        if (carattere == '@' && (unsigned char)peek(&l, 1) >= 0x20 &&
            (char)peek(&l, 1) != '\0') {
            Posizione posizione = pos_corrente(&l);
            avanza(&l, 1);
            l.attesa_nuova_riga = 0;
            emetti(&l, token_nuovo(TK_OPERATORE, tm_strdup("@"), posizione, livello_corrente(&l)));
            identificatore(&l, 1);
            continue;
        }
        if (e_caporale_aperto(&l) || carattere == '"') {
            analizza_testo(&l);
            continue;
        }
        if (e_caporale_chiuso(&l)) {
            Posizione posizione = pos_corrente(&l);
            errore_lessicale(&l, "TR-0101", posizione,
                             "Controllare il sorgente: sono ammessi lettere Unicode, cifre, "
                             "operatori dell'elenco ufficiale e testo tra caporali.",
                             "Il carattere '»' non è riconosciuto dal linguaggio Trama.");
            break;
        }
        if (operatore(&l)) continue;
        unsigned char b = (unsigned char)carattere;
        if ((b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || b == '_' || b >= 0x80) {
            identificatore(&l, 0);
            continue;
        }
        if (e_cifra(carattere)) {
            numero(&l);
            continue;
        }
        {
            char messaggio[256];
            snprintf(messaggio, sizeof(messaggio),
                     "Il carattere «%.4s» non è riconosciuto dal linguaggio Trama.", &carattere);
            errore_lessicale(&l, "TR-0101", pos_corrente(&l),
                             "Controllare il sorgente: sono ammessi lettere Unicode, cifre, "
                             "operatori dell'elenco ufficiale e testo tra caporali.",
                             "%s", messaggio);
        }
    }
    if (!tm_errore_attivo()) {
        if (l.quanti > 0 && !l.attesa_nuova_riga) {
            emetti(&l, token_nuovo(TK_FINE_RIGA, tm_strdup("\\n"), pos_corrente(&l),
                                   l.quante_indentazioni - 1));
            l.attesa_nuova_riga = 1;
        }
        while (l.quante_indentazioni > 1) {
            l.quante_indentazioni--;
            emetti(&l, token_nuovo(TK_DEDENTAZIONE, tm_strdup(""), pos_corrente(&l),
                                   l.quante_indentazioni - 1));
        }
        emetti(&l, token_nuovo(TK_FINE_FILE, tm_strdup(""), pos_corrente(&l), 0));
    }
    *quanti = l.quanti;
    free(l.pile_indentazione);
    free(l.parentesi);
    return l.token;
}

void tm_token_rilascia(Token *token, int quanti) {
    if (token == NULL) return;
    for (int i = 0; i < quanti; i++) {
        free(token[i].valore);
        free(token[i].testo);
        for (int j = 0; j < token[i].quanti_pezzi; j++) {
            free(token[i].pezzi[j].testo);
            tm_token_rilascia(token[i].pezzi[j].token, token[i].pezzi[j].quanti_token);
        }
        free(token[i].pezzi);
    }
    free(token);
}

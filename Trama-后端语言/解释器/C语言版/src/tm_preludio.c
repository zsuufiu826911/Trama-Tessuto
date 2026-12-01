/*  Trama — preludio: funzioni sempre disponibili in ogni programma.

    Conversioni di tipo, costruzione e interrogazione dei valori, gestione degli errori.
    Nessuna di queste funzioni produce effetti esterni.
*/
#include "trama.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static Valore *argomento_nominato(Valore **posizionali, int quanti_posizionali, char **nomi,
                                  Valore **nominati, int quanti_nominati, const char *nome,
                                  int indice, Valore *predefinito, Posizione posizione) {
    for (int i = 0; i < quanti_nominati; i++)
        if (strcmp(nomi[i], nome) == 0) return nominati[i];
    if (indice >= 0 && indice < quanti_posizionali) return posizionali[indice];
    if (predefinito != NULL) return predefinito;
    tm_errore_lancia("TR-0901", posizione, "Fornire il valore richiesto.",
                     "Manca l'argomento «%s».", nome);
    return tm_valore_nullo();
}

static Valore *funzione(const char *nome, int effetti,
                        Valore *(*nativa)(Motore *, Valore **, int, char **, Valore **, int,
                                          Posizione)) {
    Valore *v = tm_valore_nuovo(V_FUNZIONE);
    v->nome = tm_strdup(nome);
    v->nativa = nativa;
    v->ha_effetti = effetti;
    return v;
}

/* ============================================================================ conversioni */
static Valore *preludio_numero(Motore *motore, Valore **posizionali, int quanti_posizionali,
                               char **nomi, Valore **nominati, int quanti_nominati,
                               Posizione posizione) {
    (void)motore;
    Valore *valore = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                        quanti_nominati, "valore", 0, NULL, posizione);
    if (valore->tipo == V_INTERO || valore->tipo == V_DECIMALE || valore->tipo == V_REALE)
        return valore;
    if (valore->tipo == V_LOGICO) return tm_valore_intero(valore->logico ? 1 : 0);
    if (valore->tipo == V_TESTO) {
        const char *testo = valore->testo;
        while (*testo == ' ' || *testo == '\t') testo++;
        int quanti_punti = 0, quanti_virgole = 0;
        for (const char *p = testo; *p; p++) {
            if (*p == '.') quanti_punti++;
            if (*p == ',') quanti_virgole++;
        }
        char *copia = tm_strdup(testo);
        if (quanti_virgole == 1) {
            for (char *p = copia; *p; p++)
                if (*p == ',') *p = '.';
        } else if (quanti_punti == 1 && quanti_virgole > 1) {
            /* formato italiano: 1.234,56 → 1234.56 */
            char *destinazione = copia;
            for (char *p = copia; *p; p++) {
                if (*p == '.') continue;
                if (*p == ',') *destinazione++ = '.';
                else *destinazione++ = *p;
            }
            *destinazione = '\0';
        }
        char *fine = NULL;
        long long intero = strtoll(copia, &fine, 10);
        if (fine != NULL && *fine == '\0' && strchr(copia, '.') == NULL) {
            free(copia);
            return tm_valore_intero(intero);
        }
        if (strchr(copia, '.') != NULL || strchr(copia, 'e') != NULL || strchr(copia, 'E') != NULL) {
            Valore *v = tm_valore_decimale_da_testo(copia);
            free(copia);
            return v;
        }
        free(copia);
        tm_errore_lancia("TR-0313", posizione,
                         "Usare la virgola per i decimali, senza simboli di valuta.",
                         "Il testo «%s» non rappresenta un numero.", valore->testo);
    }
    tm_errore_lancia("TR-0313", posizione, NULL,
                     "Il valore di tipo %s non può essere convertito in numero.",
                     tm_valore_tipo_nome(valore));
    return tm_valore_nullo();
}

static Valore *preludio_intero(Motore *motore, Valore **posizionali, int quanti_posizionali,
                               char **nomi, Valore **nominati, int quanti_nominati,
                               Posizione posizione) {
    Valore *valore = preludio_numero(motore, posizionali, quanti_posizionali, nomi, nominati,
                                     quanti_nominati, posizione);
    return tm_valore_intero(tm_valore_a_intero(valore, posizione));
}

static Valore *preludio_decimale(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                 char **nomi, Valore **nominati, int quanti_nominati,
                                 Posizione posizione) {
    Valore *valore = preludio_numero(motore, posizionali, quanti_posizionali, nomi, nominati,
                                     quanti_nominati, posizione);
    if (valore->tipo == V_DECIMALE) return valore;
    char buffer[64];
    if (valore->tipo == V_INTERO) snprintf(buffer, sizeof(buffer), "%lld", valore->intero);
    else snprintf(buffer, sizeof(buffer), "%.17g", valore->reale);
    return tm_valore_decimale_da_testo(buffer);
}

static Valore *preludio_reale(Motore *motore, Valore **posizionali, int quanti_posizionali,
                              char **nomi, Valore **nominati, int quanti_nominati,
                              Posizione posizione) {
    Valore *valore = preludio_numero(motore, posizionali, quanti_posizionali, nomi, nominati,
                                     quanti_nominati, posizione);
    return tm_valore_reale(tm_valore_a_reale(valore, posizione));
}

static Valore *preludio_testo(Motore *motore, Valore **posizionali, int quanti_posizionali,
                              char **nomi, Valore **nominati, int quanti_nominati,
                              Posizione posizione) {
    (void)motore;
    Valore *valore = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                        quanti_nominati, "valore", 0, tm_valore_nullo(), posizione);
    char *testo = tm_valore_testo_di(valore);
    Valore *v = tm_valore_testo(testo);
    free(testo);
    return v;
}

static Valore *preludio_logico(Motore *motore, Valore **posizionali, int quanti_posizionali,
                               char **nomi, Valore **nominati, int quanti_nominati,
                               Posizione posizione) {
    (void)motore;
    Valore *valore = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                        quanti_nominati, "valore", 0, tm_valore_nullo(), posizione);
    if (valore->tipo == V_LOGICO) return valore;
    return tm_valore_logico(tm_valore_verita(valore, posizione));
}

/* ============================================================================ tipi */
static Valore *preludio_tipo_di(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                char **nomi, Valore **nominati, int quanti_nominati,
                                Posizione posizione) {
    (void)motore;
    Valore *valore = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                        quanti_nominati, "valore", 0, tm_valore_nullo(), posizione);
    return tm_valore_testo(tm_valore_tipo_nome(valore));
}

static int e_nullo(Valore *v) { return v->tipo == V_NULLO; }
static int e_numero(Valore *v) {
    return v->tipo == V_INTERO || v->tipo == V_DECIMALE || v->tipo == V_REALE;
}
static int e_testo(Valore *v) { return v->tipo == V_TESTO; }
static int e_lista(Valore *v) { return v->tipo == V_LISTA || v->tipo == V_TUPLA; }
static int e_mappa(Valore *v) { return v->tipo == V_MAPPA; }

static Valore *preludio_predicato(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                  char **nomi, Valore **nominati, int quanti_nominati,
                                  Posizione posizione, int (*predicato)(Valore *)) {
    (void)motore;
    Valore *valore = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                        quanti_nominati, "valore", 0, tm_valore_nullo(), posizione);
    return tm_valore_logico(predicato(valore));
}

#define PREDICATO(nome_funzione, nome_valore, predicato_usato)                                     \
    static Valore *nome_funzione(Motore *motore, Valore **posizionali, int quanti_posizionali,     \
                                 char **nomi, Valore **nominati, int quanti_nominati,              \
                                 Posizione posizione) {                                            \
        return preludio_predicato(motore, posizionali, quanti_posizionali, nomi, nominati,          \
                                  quanti_nominati, posizione, predicato_usato);                     \
    }

PREDICATO(preludio_e_nullo, "è_nullo", e_nullo)
PREDICATO(preludio_e_numero, "è_numero", e_numero)
PREDICATO(preludio_e_testo, "è_testo", e_testo)
PREDICATO(preludio_e_lista, "è_lista", e_lista)
PREDICATO(preludio_e_mappa, "è_mappa", e_mappa)
#undef PREDICATO

/* ============================================================================ costruzione */
static Valore *preludio_lista(Motore *motore, Valore **posizionali, int quanti_posizionali,
                              char **nomi, Valore **nominati, int quanti_nominati,
                              Posizione posizione) {
    (void)motore;
    (void)nomi;
    (void)nominati;
    (void)quanti_nominati;
    (void)posizione;
    Valore *lista = tm_valore_lista();
    if (quanti_posizionali == 1 &&
        (posizionali[0]->tipo == V_LISTA || posizionali[0]->tipo == V_TUPLA)) {
        for (int i = 0; i < posizionali[0]->quanti_elementi; i++)
            tm_valore_aggiungi_elemento(lista, posizionali[0]->elementi[i]);
        return lista;
    }
    if (quanti_posizionali == 1 && posizionali[0]->tipo == V_INTERVALLO) {
        for (long long v = posizionali[0]->inizio;
             posizionali[0]->passo > 0 ? v <= posizionali[0]->fine : v >= posizionali[0]->fine;
             v += posizionali[0]->passo)
            tm_valore_aggiungi_elemento(lista, tm_valore_intero(v));
        return lista;
    }
    for (int i = 0; i < quanti_posizionali; i++)
        tm_valore_aggiungi_elemento(lista, posizionali[i]);
    return lista;
}

static Valore *preludio_mappa(Motore *motore, Valore **posizionali, int quanti_posizionali,
                              char **nomi, Valore **nominati, int quanti_nominati,
                              Posizione posizione) {
    (void)motore;
    (void)nomi;
    (void)nominati;
    (void)quanti_nominati;
    Valore *mappa = tm_valore_mappa();
    for (int i = 0; i < quanti_posizionali; i++) {
        Valore *coppia = posizionali[i];
        if ((coppia->tipo == V_TUPLA || coppia->tipo == V_LISTA) && coppia->quanti_elementi == 2) {
            tm_valore_aggiungi_voce(mappa, coppia->elementi[0], coppia->elementi[1]);
            continue;
        }
        tm_errore_lancia("TR-0901", posizione, NULL, "«mappa» richiede coppie (chiave; valore).");
    }
    return mappa;
}

static Valore *preludio_insieme(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                char **nomi, Valore **nominati, int quanti_nominati,
                                Posizione posizione) {
    (void)motore;
    (void)nomi;
    (void)nominati;
    (void)quanti_nominati;
    (void)posizione;
    Valore *insieme = tm_valore_insieme();
    for (int i = 0; i < quanti_posizionali; i++) {
        Valore *valore = posizionali[i];
        if (valore->tipo == V_LISTA || valore->tipo == V_TUPLA || valore->tipo == V_INSIEME) {
            for (int j = 0; j < valore->quanti_elementi; j++) {
                int presente = 0;
                for (int k = 0; k < insieme->quanti_elementi; k++)
                    if (tm_valore_uguale(insieme->elementi[k], valore->elementi[j])) presente = 1;
                if (!presente) tm_valore_aggiungi_elemento(insieme, valore->elementi[j]);
            }
            continue;
        }
        int presente = 0;
        for (int k = 0; k < insieme->quanti_elementi; k++)
            if (tm_valore_uguale(insieme->elementi[k], valore)) presente = 1;
        if (!presente) tm_valore_aggiungi_elemento(insieme, valore);
    }
    return insieme;
}

static Valore *preludio_tupla(Motore *motore, Valore **posizionali, int quanti_posizionali,
                              char **nomi, Valore **nominati, int quanti_nominati,
                              Posizione posizione) {
    (void)motore;
    (void)nomi;
    (void)nominati;
    (void)quanti_nominati;
    (void)posizione;
    Valore *tupla = tm_valore_tupla();
    if (quanti_posizionali == 1 && posizionali[0]->tipo == V_LISTA) {
        for (int i = 0; i < posizionali[0]->quanti_elementi; i++)
            tm_valore_aggiungi_elemento(tupla, posizionali[0]->elementi[i]);
        return tupla;
    }
    for (int i = 0; i < quanti_posizionali; i++) tm_valore_aggiungi_elemento(tupla, posizionali[i]);
    return tupla;
}

static Valore *preludio_errore(Motore *motore, Valore **posizionali, int quanti_posizionali,
                               char **nomi, Valore **nominati, int quanti_nominati,
                               Posizione posizione) {
    (void)motore;
    const char *messaggio = "";
    if (quanti_posizionali > 0) messaggio = tm_valore_testo_di(posizionali[0]);
    char *copia = tm_strdup(messaggio);
    Valore *codice = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                        quanti_nominati, "codice", 1, tm_valore_nullo(), posizione);
    char *codice_testo = tm_valore_testo_di(codice);
    Valore *v = tm_valore_errore(copia, codice_testo);
    free(copia);
    free(codice_testo);
    return v;
}

static Valore *preludio_esito_riuscito(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                       char **nomi, Valore **nominati, int quanti_nominati,
                                       Posizione posizione) {
    (void)motore;
    Valore *valore = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                        quanti_nominati, "valore", 0, tm_valore_nullo(), posizione);
    Valore *esito = tm_valore_nuovo(V_ESITO);
    esito->logico = 1;
    esito->valore_interno = valore;
    return esito;
}

static Valore *preludio_esito_fallito(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                      char **nomi, Valore **nominati, int quanti_nominati,
                                      Posizione posizione) {
    (void)motore;
    Valore *valore = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                        quanti_nominati, "errore", 0, tm_valore_nullo(), posizione);
    Valore *esito = tm_valore_nuovo(V_ESITO);
    esito->logico = 0;
    if (valore->tipo == V_ERRORE) {
        esito->valore_interno = valore;
    } else {
        char *testo = tm_valore_testo_di(valore);
        esito->valore_interno = tm_valore_errore(testo, "TR-0000");
        free(testo);
    }
    return esito;
}

/* ============================================================================ interrogazione */
static Valore *preludio_vuoto(Motore *motore, Valore **posizionali, int quanti_posizionali,
                              char **nomi, Valore **nominati, int quanti_nominati,
                              Posizione posizione) {
    (void)motore;
    Valore *valore = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                        quanti_nominati, "valore", 0, tm_valore_nullo(), posizione);
    switch (valore->tipo) {
        case V_NULLO: return tm_valore_logico(1);
        case V_TESTO: return tm_valore_logico(valore->testo[0] == '\0');
        case V_LISTA:
        case V_TUPLA:
        case V_INSIEME: return tm_valore_logico(valore->quanti_elementi == 0);
        case V_MAPPA:
        case V_STRUTTURA: return tm_valore_logico(valore->quante_voci == 0);
        case V_INTERVALLO: {
            long long distanza = valore->fine - valore->inizio;
            return tm_valore_logico(valore->passo == 0 || distanza / valore->passo <= 0);
        }
        default: return tm_valore_logico(0);
    }
}

static long long dimensione_valore(Valore *valore) {
    switch (valore->tipo) {
        case V_TESTO: return (long long)tm_utf8_lunghezza(valore->testo);
        case V_LISTA:
        case V_TUPLA:
        case V_INSIEME: return valore->quanti_elementi;
        case V_MAPPA:
        case V_STRUTTURA: return valore->quante_voci;
        case V_INTERVALLO: {
            long long distanza = valore->fine - valore->inizio;
            long long quanti = valore->passo ? distanza / valore->passo : 0;
            return quanti > 0 ? quanti : 0;
        }
        default: return -1;
    }
}

static Valore *preludio_dimensione(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                   char **nomi, Valore **nominati, int quanti_nominati,
                                   Posizione posizione) {
    (void)motore;
    Valore *valore = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                        quanti_nominati, "valore", 0, tm_valore_nullo(), posizione);
    long long n = dimensione_valore(valore);
    if (n < 0)
        tm_errore_lancia("TR-0901", posizione, NULL, "Il valore di tipo %s non ha una dimensione.",
                         tm_valore_tipo_nome(valore));
    return tm_valore_intero(n);
}

static Valore *preludio_chiavi_di(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                  char **nomi, Valore **nominati, int quanti_nominati,
                                  Posizione posizione) {
    (void)motore;
    Valore *valore = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                        quanti_nominati, "mappa", 0, NULL, posizione);
    if (valore->tipo != V_MAPPA && valore->tipo != V_STRUTTURA)
        tm_errore_lancia("TR-0901", posizione, NULL, "«chiavi_di» richiede una mappa.");
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < valore->quante_voci; i++)
        tm_valore_aggiungi_elemento(lista, valore->voci[i].chiave);
    return lista;
}

static Valore *preludio_valori_di(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                  char **nomi, Valore **nominati, int quanti_nominati,
                                  Posizione posizione) {
    (void)motore;
    Valore *valore = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                        quanti_nominati, "mappa", 0, NULL, posizione);
    if (valore->tipo != V_MAPPA && valore->tipo != V_STRUTTURA)
        tm_errore_lancia("TR-0901", posizione, NULL, "«valori_di» richiede una mappa.");
    Valore *lista = tm_valore_lista();
    for (int i = 0; i < valore->quante_voci; i++)
        tm_valore_aggiungi_elemento(lista, valore->voci[i].valore);
    return lista;
}

static Valore *preludio_ha_chiave(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                  char **nomi, Valore **nominati, int quanti_nominati,
                                  Posizione posizione) {
    (void)motore;
    Valore *mappa = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                       quanti_nominati, "mappa", 0, NULL, posizione);
    Valore *chiave = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                        quanti_nominati, "chiave", 1, NULL, posizione);
    if (mappa->tipo != V_MAPPA && mappa->tipo != V_STRUTTURA)
        tm_errore_lancia("TR-0901", posizione, NULL, "«ha_chiave» richiede una mappa.");
    return tm_valore_logico(tm_mappa_cerca(mappa, chiave) != NULL);
}

static Valore *preludio_ha_campo(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                 char **nomi, Valore **nominati, int quanti_nominati,
                                 Posizione posizione) {
    (void)motore;
    Valore *valore = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                        quanti_nominati, "struttura", 0, NULL, posizione);
    Valore *campo = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                       quanti_nominati, "campo", 1, NULL, posizione);
    char *testo = tm_valore_testo_di(campo);
    int trovato = 0;
    if (valore->tipo == V_STRUTTURA || valore->tipo == V_MAPPA)
        trovato = tm_mappa_cerca(valore, tm_valore_testo(testo)) != NULL;
    free(testo);
    return tm_valore_logico(trovato);
}

/* ============================================================================ testi */
static Valore *preludio_unisci_testi(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                     char **nomi, Valore **nominati, int quanti_nominati,
                                     Posizione posizione) {
    (void)motore;
    Valore *elementi = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                          quanti_nominati, "elementi", 0, NULL, posizione);
    Valore *separatore = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                            quanti_nominati, "separatore", 1, tm_valore_testo(""),
                                            posizione);
    if (elementi->tipo != V_LISTA && elementi->tipo != V_TUPLA)
        tm_errore_lancia("TR-0901", posizione, NULL, "«unisci_testi» richiede una lista.");
    char *sep = tm_valore_testo_di(separatore);
    size_t capacita = 64, lunghezza = 0;
    char *buffer = tm_alloc(capacita);
    buffer[0] = '\0';
    for (int i = 0; i < elementi->quanti_elementi; i++) {
        char *elemento = tm_valore_testo_di(elementi->elementi[i]);
        size_t n = strlen(elemento) + (i ? strlen(sep) : 0);
        if (lunghezza + n + 1 > capacita) {
            while (lunghezza + n + 1 > capacita) capacita *= 2;
            buffer = tm_realloc(buffer, capacita);
        }
        if (i) strcat(buffer, sep);
        strcat(buffer, elemento);
        lunghezza += n;
        free(elemento);
    }
    Valore *v = tm_valore_testo(buffer);
    free(buffer);
    free(sep);
    return v;
}

static Valore *preludio_lunghezza(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                  char **nomi, Valore **nominati, int quanti_nominati,
                                  Posizione posizione) {
    return preludio_dimensione(motore, posizionali, quanti_posizionali, nomi, nominati,
                               quanti_nominati, posizione);
}

static Valore *preludio_massimo(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                char **nomi, Valore **nominati, int quanti_nominati,
                                Posizione posizione) {
    (void)motore;
    (void)nomi;
    (void)nominati;
    (void)quanti_nominati;
    Valore **valori = posizionali;
    int quanti = quanti_posizionali;
    if (quanti == 1 && (posizionali[0]->tipo == V_LISTA || posizionali[0]->tipo == V_TUPLA)) {
        valori = posizionali[0]->elementi;
        quanti = posizionali[0]->quanti_elementi;
    }
    if (quanti == 0)
        tm_errore_lancia("TR-0901", posizione, NULL, "«massimo» richiede almeno un valore.");
    Valore *migliore = valori[0];
    for (int i = 1; i < quanti; i++)
        if (tm_valore_confronta(valori[i], migliore) > 0) migliore = valori[i];
    return migliore;
}

static Valore *preludio_minimo(Motore *motore, Valore **posizionali, int quanti_posizionali,
                               char **nomi, Valore **nominati, int quanti_nominati,
                               Posizione posizione) {
    (void)motore;
    (void)nomi;
    (void)nominati;
    (void)quanti_nominati;
    Valore **valori = posizionali;
    int quanti = quanti_posizionali;
    if (quanti == 1 && (posizionali[0]->tipo == V_LISTA || posizionali[0]->tipo == V_TUPLA)) {
        valori = posizionali[0]->elementi;
        quanti = posizionali[0]->quanti_elementi;
    }
    if (quanti == 0) tm_errore_lancia("TR-0901", posizione, NULL, "«minimo» richiede almeno un valore.");
    Valore *migliore = valori[0];
    for (int i = 1; i < quanti; i++)
        if (tm_valore_confronta(valori[i], migliore) < 0) migliore = valori[i];
    return migliore;
}

static Valore *preludio_soffitto(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                 char **nomi, Valore **nominati, int quanti_nominati,
                                 Posizione posizione) {
    Valore *valore = preludio_numero(motore, posizionali, quanti_posizionali, nomi, nominati,
                                     quanti_nominati, posizione);
    return tm_valore_intero((long long)ceil(tm_valore_a_reale(valore, posizione)));
}

static Valore *preludio_pavimento(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                  char **nomi, Valore **nominati, int quanti_nominati,
                                  Posizione posizione) {
    Valore *valore = preludio_numero(motore, posizionali, quanti_posizionali, nomi, nominati,
                                     quanti_nominati, posizione);
    return tm_valore_intero((long long)floor(tm_valore_a_reale(valore, posizione)));
}

static Valore *preludio_arrotonda(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                  char **nomi, Valore **nominati, int quanti_nominati,
                                  Posizione posizione) {
    Valore *valore = preludio_numero(motore, posizionali, quanti_posizionali, nomi, nominati,
                                     quanti_nominati, posizione);
    Valore *cifre = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                       quanti_nominati, "cifre", 1, tm_valore_intero(0), posizione);
    int quante = (int)tm_valore_a_intero(cifre, posizione);
    if (valore->tipo == V_INTERO) return valore;
    char buffer[64];
    const char *decimale = valore->tipo == V_DECIMALE
                               ? valore->decimale
                               : (snprintf(buffer, sizeof(buffer), "%.17g", valore->reale), buffer);
    char *arrotondato = tm_decimale_quantizza(decimale, quante);
    Valore *v = tm_valore_decimale_da_testo(arrotondato);
    free(arrotondato);
    return v;
}

static Valore *preludio_assoluto(Motore *motore, Valore **posizionali, int quanti_posizionali,
                                 char **nomi, Valore **nominati, int quanti_nominati,
                                 Posizione posizione) {
    (void)motore;
    Valore *valore = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                        quanti_nominati, "valore", 0, NULL, posizione);
    switch (valore->tipo) {
        case V_INTERO: return tm_valore_intero(valore->intero < 0 ? -valore->intero : valore->intero);
        case V_DECIMALE: {
            const char *testo = valore->decimale;
            if (testo[0] == '-') testo++;
            return tm_valore_decimale_da_testo(testo);
        }
        case V_REALE: return tm_valore_reale(fabs(valore->reale));
        default: break;
    }
    tm_errore_lancia("TR-0901", posizione, NULL, "«assoluto» richiede un numero.");
    return tm_valore_nullo();
}

static Valore *preludio_somma(Motore *motore, Valore **posizionali, int quanti_posizionali,
                              char **nomi, Valore **nominati, int quanti_nominati,
                              Posizione posizione) {
    (void)motore;
    Valore *elementi = argomento_nominato(posizionali, quanti_posizionali, nomi, nominati,
                                          quanti_nominati, "elementi", 0, NULL, posizione);
    if (elementi->tipo != V_LISTA && elementi->tipo != V_TUPLA)
        tm_errore_lancia("TR-0901", posizione, NULL, "«somma» richiede una lista.");
    int tutti_interi = 1, qualcuno_reale = 0, qualcuno_decimale = 0;
    char *totale = tm_strdup("0");
    for (int i = 0; i < elementi->quanti_elementi; i++) {
        Valore *elemento = elementi->elementi[i];
        if (elemento->tipo == V_REALE) qualcuno_reale = 1;
        if (elemento->tipo == V_DECIMALE) qualcuno_decimale = 1;
        if (elemento->tipo != V_INTERO) tutti_interi = 0;
        if (elemento->tipo != V_INTERO && elemento->tipo != V_DECIMALE && elemento->tipo != V_REALE) {
            tm_errore_lancia("TR-0901", posizione, NULL, "«somma» richiede numeri, trovato %s.",
                             tm_valore_tipo_nome(elemento));
        }
        char buffer[64];
        const char *da = elemento->tipo == V_INTERO
                             ? (snprintf(buffer, sizeof(buffer), "%lld", elemento->intero), buffer)
                             : (elemento->tipo == V_DECIMALE
                                    ? elemento->decimale
                                    : (snprintf(buffer, sizeof(buffer), "%.17g", elemento->reale),
                                       buffer));
        char *nuovo = tm_decimale_somma(totale, da);
        free(totale);
        totale = nuovo;
    }
    Valore *risultato;
    if (qualcuno_reale) risultato = tm_valore_reale(tm_decimale_a_reale(totale));
    else if (tutti_interi) risultato = tm_valore_intero(atoll(totale));
    else risultato = tm_valore_decimale_da_testo(totale);
    free(totale);
    (void)qualcuno_decimale;
    return risultato;
}

/* ============================================================================ registrazione */
typedef struct {
    const char *nome;
    int effetti;
    Valore *(*nativa)(Motore *, Valore **, int, char **, Valore **, int, Posizione);
} VocePreludio;

static const VocePreludio PRELUDIO[] = {
    {"numero", 0, preludio_numero},
    {"intero", 0, preludio_intero},
    {"decimale", 0, preludio_decimale},
    {"reale", 0, preludio_reale},
    {"testo", 0, preludio_testo},
    {"logico", 0, preludio_logico},
    {"tipo_di", 0, preludio_tipo_di},
    {"è_nullo", 0, preludio_e_nullo},
    {"è_numero", 0, preludio_e_numero},
    {"è_testo", 0, preludio_e_testo},
    {"è_lista", 0, preludio_e_lista},
    {"è_mappa", 0, preludio_e_mappa},
    {"lista", 0, preludio_lista},
    {"mappa", 0, preludio_mappa},
    {"insieme", 0, preludio_insieme},
    {"tupla", 0, preludio_tupla},
    {"errore", 0, preludio_errore},
    {"esito_riuscito", 0, preludio_esito_riuscito},
    {"esito_fallito", 0, preludio_esito_fallito},
    {"vuoto", 0, preludio_vuoto},
    {"dimensione", 0, preludio_dimensione},
    {"chiavi_di", 0, preludio_chiavi_di},
    {"valori_di", 0, preludio_valori_di},
    {"ha_chiave", 0, preludio_ha_chiave},
    {"ha_campo", 0, preludio_ha_campo},
    {"unisci_testi", 0, preludio_unisci_testi},
    {"lunghezza", 0, preludio_lunghezza},
    {"massimo", 0, preludio_massimo},
    {"minimo", 0, preludio_minimo},
    {"soffitto", 0, preludio_soffitto},
    {"pavimento", 0, preludio_pavimento},
    {"arrotonda", 0, preludio_arrotonda},
    {"assoluto", 0, preludio_assoluto},
    {"somma", 0, preludio_somma},
};

static Valore **funzioni_preludio = NULL;
static char **nomi_preludio = NULL;
static int quante_funzioni_preludio = 0;

static void registra_legame(Motore *motore, const char *nome, Valore *valore) {
    Legame *legame = tm_alloc(sizeof(Legame));
    legame->nome = tm_strdup(nome);
    legame->valore = valore;
    legame->successivo = motore->ambito_radice->legami;
    motore->ambito_radice->legami = legame;
}

void tm_preludio_registra(Motore *motore) {
    static int inizializzato = 0;
    if (!inizializzato) {
        quante_funzioni_preludio = (int)(sizeof(PRELUDIO) / sizeof(PRELUDIO[0]));
        funzioni_preludio = tm_alloc(sizeof(Valore *) * (size_t)quante_funzioni_preludio);
        nomi_preludio = tm_alloc(sizeof(char *) * (size_t)quante_funzioni_preludio);
        for (int i = 0; i < quante_funzioni_preludio; i++) {
            funzioni_preludio[i] = funzione(PRELUDIO[i].nome, PRELUDIO[i].effetti, PRELUDIO[i].nativa);
            nomi_preludio[i] = tm_strdup(PRELUDIO[i].nome);
        }
        inizializzato = 1;
    }
    for (int i = 0; i < quante_funzioni_preludio; i++) registra_legame(motore, nomi_preludio[i],
                                                                       funzioni_preludio[i]);
}

Valore *tm_preludio_cerca(Motore *motore, const char *nome) {
    (void)motore;
    for (int i = 0; i < quante_funzioni_preludio; i++)
        if (strcmp(nomi_preludio[i], nome) == 0) return funzioni_preludio[i];
    return NULL;
}

void tm_registra_preludio(Motore *motore) { tm_preludio_registra(motore); }

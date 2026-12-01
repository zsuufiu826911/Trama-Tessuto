/*  Trama — metodi nativi sui valori.

    Testi, liste, mappe, insiemi e tuple espongono metodi con nome italiano, risolti dal
    valutatore con «valore.metodo(argomenti)». I metodi sono operazioni pure e riusano le
    stesse regole dei valori (confronto strutturale, copia, ordine di inserimento).
*/
#include "trama.h"

#include <stdlib.h>
#include <string.h>

static Valore *errore_metodo(const char *nome, const char *messaggio, Posizione posizione) {
    tm_errore_lancia("TR-0314", posizione, "Controllare il nome e gli argomenti del metodo.", "%s",
                     messaggio);
    (void)nome;
    return tm_valore_nullo();
}

static int controlla_argomenti(const char *nome, int quanti, int attesi, int quanti_nominati,
                               Posizione posizione) {
    if (quanti_nominati > 0) {
        tm_errore_lancia("TR-0314", posizione, NULL,
                         "Il metodo «%s» non accetta argomenti denominati.", nome);
    }
    if (quanti != attesi) {
        tm_errore_lancia("TR-0314", posizione, NULL,
                         "Il metodo «%s» richiede %d argomenti, ne sono stati forniti %d.", nome,
                         attesi, quanti);
    }
    return attesi;
}

static Valore *testo_di_argomento(Valore *valore) { return valore; }

static int confronto_ordinamento(const void *a, const void *b) {
    Valore *x = *(Valore *const *)a;
    Valore *y = *(Valore *const *)b;
    return tm_valore_confronta(x, y);
}

/* ============================================================================ testo */
static Valore *metodo_testo(Valore *oggetto, const char *nome, Valore **argomenti, int quanti,
                            int quanti_nominati, Posizione posizione) {
    const char *testo = oggetto->testo ? oggetto->testo : "";
    if (strcmp(nome, "maiuscolo") == 0) {
        controlla_argomenti(nome, quanti, 0, quanti_nominati, posizione);
        char *copia = tm_testo_maiuscolo(testo);
        Valore *v = tm_valore_testo(copia);
        free(copia);
        return v;
    }
    if (strcmp(nome, "minuscolo") == 0) {
        controlla_argomenti(nome, quanti, 0, quanti_nominati, posizione);
        char *copia = tm_testo_minuscolo(testo);
        Valore *v = tm_valore_testo(copia);
        free(copia);
        return v;
    }
    if (strcmp(nome, "dividi") == 0) {
        controlla_argomenti(nome, quanti, 1, quanti_nominati, posizione);
        if (argomenti[0]->tipo != V_TESTO)
            return errore_metodo(nome, "«dividi» richiede un separatore testuale.", posizione);
        Valore *lista = tm_valore_lista();
        const char *separatore = argomenti[0]->testo;
        size_t lunghezza_separatore = strlen(separatore);
        if (lunghezza_separatore == 0) {
            size_t consumati = 0;
            const char *p = testo;
            while (*p) {
                tm_utf8_code_point(p, &consumati);
                tm_valore_aggiungi_elemento(lista, tm_valore_testo_copia(p, consumati));
                p += consumati;
            }
            return lista;
        }
        const char *inizio = testo;
        const char *trovato;
        while ((trovato = strstr(inizio, separatore)) != NULL) {
            tm_valore_aggiungi_elemento(lista, tm_valore_testo_copia(inizio, (size_t)(trovato - inizio)));
            inizio = trovato + lunghezza_separatore;
        }
        tm_valore_aggiungi_elemento(lista, tm_valore_testo(inizio));
        return lista;
    }
    if (strcmp(nome, "sostituisci") == 0) {
        controlla_argomenti(nome, quanti, 2, quanti_nominati, posizione);
        if (argomenti[0]->tipo != V_TESTO || argomenti[1]->tipo != V_TESTO)
            return errore_metodo(nome, "«sostituisci» richiede due testi.", posizione);
        const char *cerca = argomenti[0]->testo;
        const char *sostituto = argomenti[1]->testo;
        size_t lunghezza_cerca = strlen(cerca);
        if (lunghezza_cerca == 0) return tm_valore_testo(testo);
        size_t capacita = strlen(testo) + 16, lunghezza = 0;
        char *buffer = tm_alloc(capacita);
        buffer[0] = '\0';
        const char *p = testo;
        while (*p) {
            if (strncmp(p, cerca, lunghezza_cerca) == 0) {
                size_t n = strlen(sostituto);
                if (lunghezza + n + 1 > capacita) {
                    while (lunghezza + n + 1 > capacita) capacita *= 2;
                    buffer = tm_realloc(buffer, capacita);
                }
                memcpy(buffer + lunghezza, sostituto, n + 1);
                lunghezza += n;
                p += lunghezza_cerca;
                continue;
            }
            if (lunghezza + 2 > capacita) {
                capacita *= 2;
                buffer = tm_realloc(buffer, capacita);
            }
            buffer[lunghezza++] = *p++;
            buffer[lunghezza] = '\0';
        }
        Valore *v = tm_valore_testo(buffer);
        free(buffer);
        return v;
    }
    if (strcmp(nome, "contiene") == 0) {
        controlla_argomenti(nome, quanti, 1, quanti_nominati, posizione);
        char *ago = tm_valore_testo_di(argomenti[0]);
        int trovato = strstr(testo, ago) != NULL;
        free(ago);
        return tm_valore_logico(trovato);
    }
    if (strcmp(nome, "inizia_con") == 0) {
        controlla_argomenti(nome, quanti, 1, quanti_nominati, posizione);
        char *prefisso = tm_valore_testo_di(argomenti[0]);
        int trovato = strncmp(testo, prefisso, strlen(prefisso)) == 0;
        free(prefisso);
        return tm_valore_logico(trovato);
    }
    if (strcmp(nome, "finisce_con") == 0) {
        controlla_argomenti(nome, quanti, 1, quanti_nominati, posizione);
        char *suffisso = tm_valore_testo_di(argomenti[0]);
        size_t n = strlen(testo), m = strlen(suffisso);
        int trovato = m <= n && strcmp(testo + n - m, suffisso) == 0;
        free(suffisso);
        return tm_valore_logico(trovato);
    }
    if (strcmp(nome, "rifila") == 0) {
        controlla_argomenti(nome, quanti, 0, quanti_nominati, posizione);
        const char *inizio = testo;
        while (*inizio == ' ' || *inizio == '\t' || *inizio == '\n' || *inizio == '\r') inizio++;
        const char *fine = testo + strlen(testo);
        while (fine > inizio &&
               (fine[-1] == ' ' || fine[-1] == '\t' || fine[-1] == '\n' || fine[-1] == '\r'))
            fine--;
        return tm_valore_testo_copia(inizio, (size_t)(fine - inizio));
    }
    if (strcmp(nome, "trova") == 0) {
        controlla_argomenti(nome, quanti, 1, quanti_nominati, posizione);
        char *ago = tm_valore_testo_di(argomenti[0]);
        const char *trovato = strstr(testo, ago);
        long long indice = trovato ? (long long)(trovato - testo) : -1;
        free(ago);
        return tm_valore_intero(indice);
    }
    if (strcmp(nome, "sottotesto") == 0) {
        if (quanti < 1 || quanti > 2 || quanti_nominati > 0)
            return errore_metodo(nome, "«sottotesto» richiede l'inizio e, facoltativamente, la fine.",
                                 posizione);
        size_t lunghezza = tm_utf8_lunghezza(testo);
        long long inizio = tm_valore_a_intero(argomenti[0], posizione);
        long long fine = quanti == 2 ? tm_valore_a_intero(argomenti[1], posizione) : (long long)lunghezza;
        if (inizio < 0) inizio += (long long)lunghezza;
        if (fine < 0) fine += (long long)lunghezza;
        if (inizio < 0) inizio = 0;
        if (fine > (long long)lunghezza) fine = (long long)lunghezza;
        if (fine < inizio) fine = inizio;
        /* converte gli indici in caratteri in offset di ottetti */
        size_t offset_inizio = 0, offset_fine = strlen(testo);
        size_t consumati = 0, indice = 0;
        const char *p = testo;
        while (*p && indice <= (size_t)lunghezza) {
            if ((long long)indice == inizio) offset_inizio = (size_t)(p - testo);
            if ((long long)indice == fine) {
                offset_fine = (size_t)(p - testo);
                break;
            }
            tm_utf8_code_point(p, &consumati);
            p += consumati;
            indice++;
        }
        return tm_valore_testo_copia(testo + offset_inizio, offset_fine - offset_inizio);
    }
    if (strcmp(nome, "caratteri") == 0) {
        controlla_argomenti(nome, quanti, 0, quanti_nominati, posizione);
        Valore *lista = tm_valore_lista();
        size_t consumati = 0;
        const char *p = testo;
        while (*p) {
            tm_utf8_code_point(p, &consumati);
            tm_valore_aggiungi_elemento(lista, tm_valore_testo_copia(p, consumati));
            p += consumati;
        }
        return lista;
    }
    return errore_metodo(nome,
                         "Il testo non ha questo metodo. Metodi disponibili: maiuscolo, minuscolo, "
                         "dividi, sostituisci, contiene, inizia_con, finisce_con, rifila, trova, "
                         "sottotesto, caratteri.",
                         posizione);
}

/* ============================================================================ lista */
static Valore *metodo_lista(Valore *oggetto, const char *nome, Valore **argomenti, int quanti,
                            int quanti_nominati, Posizione posizione) {
    if (strcmp(nome, "aggiungi") == 0) {
        controlla_argomenti(nome, quanti, 1, quanti_nominati, posizione);
        Valore *lista = tm_valore_lista();
        for (int i = 0; i < oggetto->quanti_elementi; i++)
            tm_valore_aggiungi_elemento(lista, oggetto->elementi[i]);
        tm_valore_aggiungi_elemento(lista, argomenti[0]);
        return lista;
    }
    if (strcmp(nome, "estendi") == 0) {
        controlla_argomenti(nome, quanti, 1, quanti_nominati, posizione);
        if (argomenti[0]->tipo != V_LISTA && argomenti[0]->tipo != V_TUPLA)
            return errore_metodo(nome, "«estendi» richiede una lista.", posizione);
        Valore *lista = tm_valore_lista();
        for (int i = 0; i < oggetto->quanti_elementi; i++)
            tm_valore_aggiungi_elemento(lista, oggetto->elementi[i]);
        for (int i = 0; i < argomenti[0]->quanti_elementi; i++)
            tm_valore_aggiungi_elemento(lista, argomenti[0]->elementi[i]);
        return lista;
    }
    if (strcmp(nome, "ordina") == 0) {
        int inverso = 0;
        if (quanti == 1 && argomenti[0]->tipo == V_LOGICO) inverso = argomenti[0]->logico;
        else if (quanti > 0 || quanti_nominati > 0)
            return errore_metodo(nome, "«ordina» accetta al più un valore logico.", posizione);
        Valore *copia = tm_valore_lista();
        for (int i = 0; i < oggetto->quanti_elementi; i++)
            tm_valore_aggiungi_elemento(copia, oggetto->elementi[i]);
        /* controllo di confrontabilità */
        for (int i = 1; i < copia->quanti_elementi; i++) {
            tm_valore_confronta(copia->elementi[0], copia->elementi[i]);
        }
        qsort(copia->elementi, (size_t)copia->quanti_elementi, sizeof(Valore *),
              confronto_ordinamento);
        if (inverso) {
            for (int i = 0; i < copia->quanti_elementi / 2; i++) {
                Valore *temporaneo = copia->elementi[i];
                copia->elementi[i] = copia->elementi[copia->quanti_elementi - 1 - i];
                copia->elementi[copia->quanti_elementi - 1 - i] = temporaneo;
            }
        }
        return copia;
    }
    if (strcmp(nome, "inverti") == 0) {
        controlla_argomenti(nome, quanti, 0, quanti_nominati, posizione);
        Valore *lista = tm_valore_lista();
        for (int i = oggetto->quanti_elementi - 1; i >= 0; i--)
            tm_valore_aggiungi_elemento(lista, oggetto->elementi[i]);
        return lista;
    }
    if (strcmp(nome, "contiene") == 0) {
        controlla_argomenti(nome, quanti, 1, quanti_nominati, posizione);
        for (int i = 0; i < oggetto->quanti_elementi; i++)
            if (tm_valore_uguale(oggetto->elementi[i], argomenti[0])) return tm_valore_logico(1);
        return tm_valore_logico(0);
    }
    if (strcmp(nome, "indice_di") == 0) {
        controlla_argomenti(nome, quanti, 1, quanti_nominati, posizione);
        for (int i = 0; i < oggetto->quanti_elementi; i++)
            if (tm_valore_uguale(oggetto->elementi[i], argomenti[0]))
                return tm_valore_intero(i);
        return tm_valore_intero(-1);
    }
    if (strcmp(nome, "prendi") == 0) {
        if (quanti < 1 || quanti > 2 || quanti_nominati > 0)
            return errore_metodo(nome, "«prendi» richiede inizio e facoltativamente fine.",
                                 posizione);
        long long inizio = tm_valore_a_intero(argomenti[0], posizione);
        long long fine = quanti == 2 ? tm_valore_a_intero(argomenti[1], posizione)
                                     : oggetto->quanti_elementi;
        if (inizio < 0) inizio += oggetto->quanti_elementi;
        if (fine < 0) fine += oggetto->quanti_elementi;
        if (inizio < 0) inizio = 0;
        if (fine > oggetto->quanti_elementi) fine = oggetto->quanti_elementi;
        Valore *lista = tm_valore_lista();
        for (long long i = inizio; i < fine; i++)
            tm_valore_aggiungi_elemento(lista, oggetto->elementi[i]);
        return lista;
    }
    if (strcmp(nome, "unisci") == 0) {
        controlla_argomenti(nome, quanti, 1, quanti_nominati, posizione);
        char *separatore = tm_valore_testo_di(argomenti[0]);
        size_t capacita = 64, lunghezza = 0;
        char *buffer = tm_alloc(capacita);
        buffer[0] = '\0';
        for (int i = 0; i < oggetto->quanti_elementi; i++) {
            char *elemento = tm_valore_testo_di(oggetto->elementi[i]);
            size_t n = strlen(elemento) + (i ? strlen(separatore) : 0);
            if (lunghezza + n + 1 > capacita) {
                while (lunghezza + n + 1 > capacita) capacita *= 2;
                buffer = tm_realloc(buffer, capacita);
            }
            if (i) strcat(buffer, separatore);
            strcat(buffer, elemento);
            lunghezza += n;
            free(elemento);
        }
        Valore *v = tm_valore_testo(buffer);
        free(buffer);
        free(separatore);
        return v;
    }
    if (strcmp(nome, "senza_duplicati") == 0) {
        controlla_argomenti(nome, quanti, 0, quanti_nominati, posizione);
        Valore *lista = tm_valore_lista();
        for (int i = 0; i < oggetto->quanti_elementi; i++) {
            int presente = 0;
            for (int j = 0; j < lista->quanti_elementi; j++)
                if (tm_valore_uguale(lista->elementi[j], oggetto->elementi[i])) presente = 1;
            if (!presente) tm_valore_aggiungi_elemento(lista, oggetto->elementi[i]);
        }
        return lista;
    }
    return errore_metodo(nome,
                         "La lista non ha questo metodo. Metodi disponibili: aggiungi, estendi, "
                         "ordina, inverti, contiene, indice_di, prendi, unisci, senza_duplicati.",
                         posizione);
}

/* ============================================================================ mappa */
static Valore *metodo_mappa(Valore *oggetto, const char *nome, Valore **argomenti, int quanti,
                            int quanti_nominati, Posizione posizione) {
    if (strcmp(nome, "chiavi") == 0) {
        controlla_argomenti(nome, quanti, 0, quanti_nominati, posizione);
        Valore *lista = tm_valore_lista();
        for (int i = 0; i < oggetto->quante_voci; i++)
            tm_valore_aggiungi_elemento(lista, oggetto->voci[i].chiave);
        return lista;
    }
    if (strcmp(nome, "valori") == 0) {
        controlla_argomenti(nome, quanti, 0, quanti_nominati, posizione);
        Valore *lista = tm_valore_lista();
        for (int i = 0; i < oggetto->quante_voci; i++)
            tm_valore_aggiungi_elemento(lista, oggetto->voci[i].valore);
        return lista;
    }
    if (strcmp(nome, "ha") == 0) {
        controlla_argomenti(nome, quanti, 1, quanti_nominati, posizione);
        return tm_valore_logico(tm_mappa_cerca(oggetto, argomenti[0]) != NULL);
    }
    if (strcmp(nome, "prendi") == 0) {
        controlla_argomenti(nome, quanti, 1, quanti_nominati, posizione);
        Valore *valore = tm_mappa_cerca(oggetto, argomenti[0]);
        if (valore == NULL) {
            char *chiave = tm_valore_testo_di(argomenti[0]);
            tm_errore_lancia("TR-0311", posizione, NULL, "La chiave %s non è presente nella mappa.",
                             chiave);
        }
        return valore;
    }
    if (strcmp(nome, "metti") == 0) {
        controlla_argomenti(nome, quanti, 2, quanti_nominati, posizione);
        Valore *mappa = tm_valore_mappa();
        for (int i = 0; i < oggetto->quante_voci; i++)
            tm_valore_aggiungi_voce(mappa, oggetto->voci[i].chiave, oggetto->voci[i].valore);
        tm_valore_aggiungi_voce(mappa, argomenti[0], argomenti[1]);
        return mappa;
    }
    if (strcmp(nome, "togli") == 0) {
        controlla_argomenti(nome, quanti, 1, quanti_nominati, posizione);
        Valore *mappa = tm_valore_mappa();
        for (int i = 0; i < oggetto->quante_voci; i++)
            if (!tm_valore_uguale(oggetto->voci[i].chiave, argomenti[0]))
                tm_valore_aggiungi_voce(mappa, oggetto->voci[i].chiave, oggetto->voci[i].valore);
        return mappa;
    }
    return errore_metodo(nome,
                         "La mappa non ha questo metodo. Metodi disponibili: chiavi, valori, ha, "
                         "prendi, metti, togli.",
                         posizione);
}

/* ============================================================================ insieme e tupla */
static Valore *metodo_insieme(Valore *oggetto, const char *nome, Valore **argomenti, int quanti,
                              int quanti_nominati, Posizione posizione) {
    if (strcmp(nome, "contiene") == 0) {
        controlla_argomenti(nome, quanti, 1, quanti_nominati, posizione);
        for (int i = 0; i < oggetto->quanti_elementi; i++)
            if (tm_valore_uguale(oggetto->elementi[i], argomenti[0])) return tm_valore_logico(1);
        return tm_valore_logico(0);
    }
    if (strcmp(nome, "unione") == 0) {
        controlla_argomenti(nome, quanti, 1, quanti_nominati, posizione);
        if (argomenti[0]->tipo != V_INSIEME)
            return errore_metodo(nome, "«unione» richiede un insieme.", posizione);
        Valore *insieme = tm_valore_insieme();
        for (int i = 0; i < oggetto->quanti_elementi; i++)
            tm_valore_aggiungi_elemento(insieme, oggetto->elementi[i]);
        for (int i = 0; i < argomenti[0]->quanti_elementi; i++) {
            int presente = 0;
            for (int j = 0; j < insieme->quanti_elementi; j++)
                if (tm_valore_uguale(insieme->elementi[j], argomenti[0]->elementi[i])) presente = 1;
            if (!presente) tm_valore_aggiungi_elemento(insieme, argomenti[0]->elementi[i]);
        }
        return insieme;
    }
    if (strcmp(nome, "intersezione") == 0) {
        controlla_argomenti(nome, quanti, 1, quanti_nominati, posizione);
        if (argomenti[0]->tipo != V_INSIEME)
            return errore_metodo(nome, "«intersezione» richiede un insieme.", posizione);
        Valore *insieme = tm_valore_insieme();
        for (int i = 0; i < oggetto->quanti_elementi; i++) {
            for (int j = 0; j < argomenti[0]->quanti_elementi; j++)
                if (tm_valore_uguale(oggetto->elementi[i], argomenti[0]->elementi[j])) {
                    tm_valore_aggiungi_elemento(insieme, oggetto->elementi[i]);
                    break;
                }
        }
        return insieme;
    }
    if (strcmp(nome, "elenco") == 0) {
        controlla_argomenti(nome, quanti, 0, quanti_nominati, posizione);
        Valore *lista = tm_valore_lista();
        for (int i = 0; i < oggetto->quanti_elementi; i++)
            tm_valore_aggiungi_elemento(lista, oggetto->elementi[i]);
        return lista;
    }
    return errore_metodo(nome,
                         "L'insieme non ha questo metodo. Metodi disponibili: contiene, unione, "
                         "intersezione, elenco.",
                         posizione);
}

static Valore *metodo_tupla(Valore *oggetto, const char *nome, Valore **argomenti, int quanti,
                            int quanti_nominati, Posizione posizione) {
    (void)argomenti;
    if (strcmp(nome, "elenco") == 0) {
        controlla_argomenti(nome, quanti, 0, quanti_nominati, posizione);
        Valore *lista = tm_valore_lista();
        for (int i = 0; i < oggetto->quanti_elementi; i++)
            tm_valore_aggiungi_elemento(lista, oggetto->elementi[i]);
        return lista;
    }
    return errore_metodo(nome, "La tupla non ha questo metodo. Metodo disponibile: elenco.",
                         posizione);
}

/* ============================================================================ ingresso */
Valore *tm_motore_chiama_metodo(Motore *motore, Valore *oggetto, const char *nome,
                                Valore **posizionali, int quanti_posizionali, Valore **nominati,
                                int quanti_nominati, Posizione posizione) {
    (void)motore;
    (void)testo_di_argomento;
    if (oggetto == NULL) oggetto = tm_valore_nullo();
    switch (oggetto->tipo) {
        case V_TESTO:
            return metodo_testo(oggetto, nome, posizionali, quanti_posizionali, quanti_nominati,
                                posizione);
        case V_LISTA:
            return metodo_lista(oggetto, nome, posizionali, quanti_posizionali, quanti_nominati,
                                posizione);
        case V_MAPPA:
            return metodo_mappa(oggetto, nome, posizionali, quanti_posizionali, quanti_nominati,
                                posizione);
        case V_INSIEME:
            return metodo_insieme(oggetto, nome, posizionali, quanti_posizionali, quanti_nominati,
                                  posizione);
        case V_TUPLA:
            return metodo_tupla(oggetto, nome, posizionali, quanti_posizionali, quanti_nominati,
                                posizione);
        default:
            break;
    }
    (void)nominati;
    tm_errore_lancia("TR-0314", posizione, NULL, "Il valore di tipo %s non ha metodi.",
                     tm_valore_tipo_nome(oggetto));
    return tm_valore_nullo();
}

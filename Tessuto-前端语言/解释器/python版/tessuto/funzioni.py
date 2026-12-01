"""Registro delle funzioni di libreria disponibili nelle espressioni Tessuto.

La semantica usa questo registro per verificare nome, arità e tipi delle chiamate; il
compilatore genera una chiamata al runtime browser; il runtime implementa le funzioni con gli
stessi nomi. Non esiste codice Python eseguito nel browser: il registro è solo metadato.

Le funzioni sono raggruppate per modulo (`testo`, `elenco`, `numero`, `data`, `casuale`,
`locale`, `pagina`). Il programmatore le invoca come `testo.maiuscolo(t)`.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import Optional


@dataclass(frozen=True)
class Firma:
    ritorno: str = "qualsiasi"
    parametri: tuple[str, ...] = ()
    variadico: bool = False
    descrizione: str = ""


#: Funzioni globali richiamabili senza namespace.
GLOBALI: dict[str, Firma] = {
    "testo": Firma("testo", ("qualsiasi",), descrizione="Rappresentazione testuale di un valore."),
    "numero": Firma("decimale", ("qualsiasi",), descrizione="Converte in numero."),
    "intero": Firma("intero", ("qualsiasi",), descrizione="Converte in intero."),
    "decimale": Firma("decimale", ("qualsiasi",), descrizione="Converte in decimale."),
    "reale": Firma("reale", ("qualsiasi",), descrizione="Converte in reale."),
    "logico": Firma("logico", ("qualsiasi",), descrizione="Converte in logico."),
    "lunghezza": Firma("intero", ("qualsiasi",), descrizione="Lunghezza di testo, lista o mappa."),
    "vuoto": Firma("logico", ("qualsiasi",), descrizione="Vero se il valore è vuoto o nullo."),
}

#: Registro: modulo -> nome -> firma.
FUNZIONI: dict[str, dict[str, Firma]] = {
    "testo": {
        "maiuscolo": Firma("testo", ("testo",), descrizione="Converte in maiuscolo."),
        "minuscolo": Firma("testo", ("testo",), descrizione="Converte in minuscolo."),
        "lunghezza": Firma("intero", ("testo",), descrizione="Numero di caratteri."),
        "contiene": Firma("logico", ("testo", "testo"), descrizione="Vero se contiene la sottostringa."),
        "inizia_con": Firma("logico", ("testo", "testo")),
        "finisce_con": Firma("logico", ("testo", "testo")),
        "sostituisci": Firma("testo", ("testo", "testo", "testo")),
        "dividi": Firma("lista(testo)", ("testo", "testo")),
        "unito": Firma("testo", ("lista(testo)", "testo")),
        "ritaglia": Firma("testo", ("testo",)),
        "ripeti": Firma("testo", ("testo", "intero")),
        "tronca": Firma("testo", ("testo", "intero")),
        "formatta": Firma("testo", ("qualsiasi", "qualsiasi"), descrizione="Sostituisce {0}, {1}… oppure interpola i campi di una mappa."),
        "iniziali": Firma("testo", ("testo",)),
        "in_codice": Firma("testo", ("testo",)),
        "da_codice": Firma("testo", ("testo",)),
        "confronta": Firma("intero", ("testo", "testo")),
    },
    "elenco": {
        "lunghezza": Firma("intero", ("lista(qualsiasi)",)),
        "vuoto": Firma("logico", ("lista(qualsiasi)",)),
        "somma": Firma("decimale", ("lista(qualsiasi)",)),
        "media": Firma("decimale", ("lista(qualsiasi)",)),
        "minimo": Firma("qualsiasi", ("lista(qualsiasi)",)),
        "massimo": Firma("qualsiasi", ("lista(qualsiasi)",)),
        "primo": Firma("qualsiasi", ("lista(qualsiasi)",)),
        "ultimo": Firma("qualsiasi", ("lista(qualsiasi)",)),
        "primi": Firma("lista(qualsiasi)", ("lista(qualsiasi)", "intero")),
        "ultimi": Firma("lista(qualsiasi)", ("lista(qualsiasi)", "intero")),
        "ordinato": Firma("lista(qualsiasi)", ("lista(qualsiasi)",)),
        "invertito": Firma("lista(qualsiasi)", ("lista(qualsiasi)",)),
        "unito": Firma("lista(qualsiasi)", ("lista(qualsiasi)", "lista(qualsiasi)")),
        "filtra": Firma("lista(qualsiasi)", ("lista(qualsiasi)", "funzione")),
        "mappa": Firma("lista(qualsiasi)", ("lista(qualsiasi)", "funzione")),
        "trova": Firma("qualsiasi", ("lista(qualsiasi)", "funzione")),
        "contiene": Firma("logico", ("lista(qualsiasi)", "qualsiasi")),
        "indice_di": Firma("intero", ("lista(qualsiasi)", "qualsiasi")),
        "intervallo": Firma("lista(intero)", ("intero", "intero")),
        "a_testo": Firma("lista(testo)", ("lista(qualsiasi)",)),
        "raggruppa": Firma("mappa", ("lista(qualsiasi)", "testo")),
        "somma_per": Firma("lista(mappa)", ("lista(qualsiasi)", "testo", "testo")),
    },
    "numero": {
        "intero": Firma("intero", ("qualsiasi",)),
        "decimale": Firma("decimale", ("qualsiasi",)),
        "reale": Firma("reale", ("qualsiasi",)),
        "arrotonda": Firma("decimale", ("qualsiasi", "intero")),
        "formatta": Firma("testo", ("qualsiasi", "intero")),
        "assoluto": Firma("qualsiasi", ("qualsiasi",)),
        "limite": Firma("qualsiasi", ("qualsiasi", "qualsiasi", "qualsiasi")),
        "casuale": Firma("reale", ("qualsiasi", "qualsiasi")),
    },
    "data": {
        "adesso": Firma("istante", ()),
        "oggi": Firma("data", ()),
        "formatta": Firma("testo", ("qualsiasi", "testo")),
        "parti": Firma("mappa", ("qualsiasi",)),
        "differenza_giorni": Firma("intero", ("qualsiasi", "qualsiasi")),
        "aggiungi_giorni": Firma("istante", ("qualsiasi", "intero")),
    },
    "casuale": {
        "numero": Firma("reale", ("qualsiasi", "qualsiasi")),
        "intero": Firma("intero", ("intero", "intero")),
        "scelta": Firma("qualsiasi", ("lista(qualsiasi)",)),
    },
    "locale": {
        "leggi": Firma("qualsiasi", ("testo", "qualsiasi")),
        "scrivi": Firma("logico", ("testo", "qualsiasi")),
        "elimina": Firma("logico", ("testo",)),
        "tutto": Firma("mappa", ()),
    },
    "ponte": {
        "carica": Firma("mappa", ("testo", "qualsiasi", "mappa"), descrizione="Carica un file multipart verso un percorso del ponte."),
        "scarica": Firma("logico", ("testo", "testo"), descrizione="Scarica un file dal server."),
        "ascolta": Firma("logico", ("testo", "qualsiasi"), descrizione="Apre un flusso Server-Sent Events e invoca un'azione per ogni messaggio."),
    },
    "pagina": {
        "corrente": Firma("testo", ()),
        "parametri": Firma("mappa", ()),
        "vai": Firma("nullo", ("testo",)),
        "indietro": Firma("nullo", ()),
        "tema": Firma("nullo", ("testo",)),
    },
}


def firma(modulo: str, nome: str) -> Optional[Firma]:
    return FUNZIONI.get(modulo, {}).get(nome)


def moduli() -> frozenset[str]:
    return frozenset(FUNZIONI)

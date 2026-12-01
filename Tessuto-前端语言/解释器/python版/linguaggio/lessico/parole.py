"""Vocabolario del linguaggio Trama: parole riservate, tipi, unità, operatori.

Questo modulo è la sola fonte di verità lessicale: lessico, parser, formattatore e
documentazione leggono da qui. Aggiungere una parola riservata richiede una modifica
registrata in `documentazione/registro_delle_decisioni.md`.
"""

from __future__ import annotations

#: Le 56 parole riservate del linguaggio (specifica 0.1.0, art. 3.3).
PAROLE_RISERVATE: tuple[str, ...] = (
    "azione",
    "aggiorna",
    "altrimenti",
    "annoda",
    "applica",
    "attendi",
    "campo",
    "caso",
    "chiudi",
    "come",
    "con",
    "continua",
    "di",
    "e",
    "entro",
    "esegui",
    "esporta",
    "falso",
    "ferma",
    "fili",
    "filo",
    "finalmente",
    "fisso",
    "in",
    "intreccia",
    "lancia",
    "mentre",
    "mostra",
    "motivo",
    "non",
    "nodo",
    "nullo",
    "o",
    "ogni",
    "per",
    "produci",
    "prova",
    "quando",
    "restituisci",
    "riprendi",
    "ripeti",
    "risorsa",
    "scegli",
    "se",
    "sospendi",
    "struttura",
    "tela",
    "usa",
    "vero",
)

assert len(PAROLE_RISERVATE) == 49, f"parole riservate: {len(PAROLE_RISERVATE)}"
assert len(set(PAROLE_RISERVATE)) == 49
PAROLE = frozenset(PAROLE_RISERVATE)

#: Nomi dei tipi predefiniti. Non sono parole riservate: sono riconosciuti solo in posizione
#: di tipo (dopo `:`, dentro un tipo parametrizzato o dopo `→`).
TIPI_PRIMITIVI: dict[str, str] = {
    "intero": "numero intero a precisione arbitraria",
    "decimale": "numero decimale esatto",
    "reale": "numero in virgola mobile",
    "testo": "sequenza di caratteri Unicode",
    "logico": "valore di verità",
    "lista": "collezione ordinata di valori",
    "mappa": "associazione chiave-valore",
    "insieme": "collezione senza duplicati",
    "tupla": "gruppo ordinato e immutabile di valori",
    "intervallo": "sequenza numerica con passo",
    "data": "data di calendario",
    "istante": "data e ora",
    "durata": "intervallo di tempo",
    "binario": "sequenza di ottetti",
    "esito": "successo o fallimento con valore o errore",
    "qualsiasi": "qualsiasi valore",
    "nullo": "assenza di valore",
    "filo": "riferimento a un filo",
    "nodo": "riferimento a un nodo",
}

#: Tipi che accettano parametri, nella forma `nome(tipo1; tipo2)`.
TIPI_PARAMETRICI = frozenset({"lista", "mappa", "insieme", "esito", "tupla"})

#: Unità di durata riconosciute dopo un'espressione numerica.
UNITA_DURATA: dict[str, float] = {
    "millisecondi": 0.001,
    "secondi": 1.0,
    "minuti": 60.0,
    "ore": 3600.0,
    "giorni": 86400.0,
}

#: Modalità riconosciute nel contesto delle risorse.
MODALITA = frozenset({"lettura", "scrittura", "accoda", "sovrascrivi"})

#: Parole contestuali: non riservate, riconosciute dalla grammatica in posizione.
#: Comandi del linguaggio riconosciuti solo a inizio riga (parole contestuali, non riservate).
COMANDI_CONTESTUALI = frozenset(
    {"servizio", "percorso", "ricevi", "rispondi", "ascolta", "monta", "porta"}
)

PAROLE_CONTESTUALI = (
    frozenset({"volte", "una", "metodo", "trama", "scelta", "uso"})
    | frozenset(UNITA_DURATA)
    | MODALITA
    | COMANDI_CONTESTUALI
)

#: Operatori, dal più lungo al più corto (l'ordine conta nel riconoscimento).
OPERATORI: tuple[str, ...] = (
    "..=",
    "??",
    "?.",
    "→",
    "×",
    "÷",
    "−",
    "·",
    "≤",
    "≥",
    "≠",
    "..",
    "<=",
    ">=",
    "<>",
    "!=",
    "==",
    "//",
    "+",
    "-",
    "*",
    "/",
    "%",
    "^",
    "=",
    "<",
    ">",
    "(",
    ")",
    "[",
    "]",
    "{",
    "}",
    ",",
    ";",
    ":",
    ".",
    "?",
    "!",
    "|",
    "&",
    "@",
    "#",
)

#: Operatori che, se terminano una riga, la prolungano sulla successiva.
OPERATORI_DI_CONTINUAZIONE = frozenset(
    {"+", "-", "−", "*", "×", "/", "÷", "//", "%", "^", "·", "=", "==", "≠", "!=", "<>",
     "<", ">", "<=", ">=", "≤", "≥", "..", "..=", "→", ",", ";"}
)


def è_parola_riservata(testo: str) -> bool:
    return testo in PAROLE


def è_tipo(testo: str) -> bool:
    return testo in TIPI_PRIMITIVI

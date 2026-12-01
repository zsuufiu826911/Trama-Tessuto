"""Registro dei primitivi di interfaccia di Tessuto.

I *primitivi* sono gli atomi che il runtime browser sa materializzare. Non sono tag HTML
esposti al programmatore: sono concetti di interfaccia con proprietà ed eventi propri, e il
runtime decide come tradurli in DOM accessibile. Tutto ciò che è componibile (schede, tabelle,
modali, menu, grafici) è scritto in `.tessuto` nella libreria standard e usa questi atomi.

Questo modulo è la sola fonte di verità per proprietà, eventi e contenuto dei primitivi:
semantica, compilatore e documentazione leggono da qui.
"""

from __future__ import annotations

from dataclasses import dataclass, field


@dataclass(frozen=True)
class SpecificaProp:
    tipo: str = "qualsiasi"
    obbligatoria: bool = False
    valori: tuple[str, ...] = ()
    descrizione: str = ""


@dataclass(frozen=True)
class Primitivo:
    nome: str
    categoria: str
    tag: str
    proprieta: dict[str, SpecificaProp] = field(default_factory=dict)
    eventi: tuple[str, ...] = ()
    accetta_figli: bool = False
    accetta_contenuto: bool = False
    descrizione: str = ""

    def proprieta_totale(self) -> dict[str, SpecificaProp]:
        return {**PROPRIETA_COMUNI, **self.proprieta}


#: Proprietà ammesse su ogni primitivo. Le proprietà di stile inline sono validate dal
#: compilatore di stile; qui interessa soprattutto che il nome esista.
PROPRIETA_COMUNI: dict[str, SpecificaProp] = {
    "classe": SpecificaProp("testo", descrizione="Classi di stile dello scope del componente."),
    "id": SpecificaProp("testo", descrizione="Identificatore DOM stabile."),
    "titolo": SpecificaProp("testo", descrizione="Suggerimento nativo mostrato al passaggio del mouse."),
    "ruolo": SpecificaProp("testo", descrizione="Ruolo ARIA esplicito dell'elemento."),
    "larghezza": SpecificaProp("qualsiasi"),
    "altezza": SpecificaProp("qualsiasi"),
    "minima_larghezza": SpecificaProp("qualsiasi"),
    "massima_larghezza": SpecificaProp("qualsiasi"),
    "minima_altezza": SpecificaProp("qualsiasi"),
    "massima_altezza": SpecificaProp("qualsiasi"),
    "spazio": SpecificaProp("qualsiasi"),
    "spaziatura": SpecificaProp("qualsiasi"),
    "margine": SpecificaProp("qualsiasi"),
    "margine_sinistro": SpecificaProp("qualsiasi"),
    "margine_destro": SpecificaProp("qualsiasi"),
    "margine_superiore": SpecificaProp("qualsiasi"),
    "margine_inferiore": SpecificaProp("qualsiasi"),
    "allinea": SpecificaProp("testo"),
    "giustifica": SpecificaProp("testo"),
    "crescita": SpecificaProp("qualsiasi"),
    "avvolgimento": SpecificaProp("testo"),
    "colonne": SpecificaProp("qualsiasi"),
    "sfondo": SpecificaProp("testo"),
    "testo": SpecificaProp("testo"),
    "bordo": SpecificaProp("qualsiasi"),
    "raggio": SpecificaProp("qualsiasi"),
    "ombra": SpecificaProp("qualsiasi"),
    "opacita": SpecificaProp("qualsiasi"),
    "dimensione": SpecificaProp("qualsiasi"),
    "peso": SpecificaProp("qualsiasi"),
    "carattere": SpecificaProp("testo"),
    "interlinea": SpecificaProp("qualsiasi"),
    "allineamento_testo": SpecificaProp("testo"),
    "overflow": SpecificaProp("testo"),
    "posizione": SpecificaProp("testo"),
    "cursore": SpecificaProp("testo"),
    "transizione": SpecificaProp("qualsiasi"),
    "animazione": SpecificaProp("qualsiasi"),
    "trasformazione": SpecificaProp("testo"),
    "visibilita": SpecificaProp("testo"),
    "descrizione_accessibile": SpecificaProp("testo"),
}

#: Eventi DOM comuni a tutti gli elementi interattivi.
EVENTI_DOM = {
    "premuto": "evento",
    "doppio_premuto": "evento",
    "cambiato": "evento",
    "inviato": "evento",
    "selezionato": "evento",
    "entrato": "evento",
    "uscito": "evento",
    "premuto_tasto": "evento",
    "scorso": "evento",
    "trascinato": "evento",
    "trascinato_su": "evento",
    "lasciato": "evento",
    "fuoco": "evento",
    "perso_fuoco": "evento",
    "caricato": "evento",
    "errore_caricamento": "evento",
    "chiudi": "evento",
}

#: Proprietà che accettano un'espressione di stile inline.
PROPRIETA_STILE_INLINE = frozenset(
    {
        "larghezza", "altezza", "minima_larghezza", "massima_larghezza", "spazio",
        "spaziatura", "margine", "allinea", "giustifica", "crescita", "avvolgimento",
        "colonne", "sfondo", "testo", "bordo", "raggio", "ombra", "opacita", "dimensione",
        "peso", "carattere", "interlinea", "allineamento_testo", "overflow", "posizione",
        "cursore", "transizione", "animazione", "trasformazione", "visibilita",
    }
)


def _p(nome: str, categoria: str, tag: str, proprieta: dict[str, SpecificaProp] | None = None,
       eventi: tuple[str, ...] = (), figli: bool = False, contenuto: bool = False,
       descrizione: str = "") -> Primitivo:
    return Primitivo(
        nome=nome,
        categoria=categoria,
        tag=tag,
        proprieta=proprieta or {},
        eventi=eventi,
        accetta_figli=figli,
        accetta_contenuto=contenuto,
        descrizione=descrizione,
    )


PRIMITIVI: dict[str, Primitivo] = {
    "testo": _p(
        "testo", "base", "span",
        {"contenuto": SpecificaProp("qualsiasi"), "titolo": SpecificaProp("testo"),
         "evidenzia": SpecificaProp("logico"), "tronca": SpecificaProp("logico")},
        contenuto=True,
        descrizione="Testo leggibile e codificato; il contenuto non è mai HTML grezzo.",
    ),
    "riquadro": _p(
        "riquadro", "layout", "div",
        {"direzione": SpecificaProp("testo"), "ritaglio": SpecificaProp("testo")},
        figli=True,
        descrizione="Contenitore neutro per raggruppare e stilare.",
    ),
    "riga": _p(
        "riga", "layout", "div",
        {"direzione": SpecificaProp("testo", valori=("orizzontale",))},
        figli=True, descrizione="Disposizione orizzontale con spazio e allineamento.",
    ),
    "colonna": _p(
        "colonna", "layout", "div",
        {"direzione": SpecificaProp("testo", valori=("verticale",))},
        figli=True, descrizione="Disposizione verticale con spazio e allineamento.",
    ),
    "griglia": _p(
        "griglia", "layout", "div",
        {"colonne": SpecificaProp("qualsiasi"), "righe": SpecificaProp("qualsiasi"),
         "spazio": SpecificaProp("qualsiasi"), "minima": SpecificaProp("qualsiasi")},
        figli=True, descrizione="Griglia responsiva a colonne fisse o adattive.",
    ),
    "area": _p(
        "area", "layout", "div",
        {"crescita": SpecificaProp("qualsiasi"), "scorrimento": SpecificaProp("logico")},
        figli=True, descrizione="Area elastica che occupa lo spazio disponibile.",
    ),
    "scorrimento": _p(
        "scorrimento", "layout", "div",
        {"direzione": SpecificaProp("testo"), "altezza_massima": SpecificaProp("qualsiasi")},
        figli=True, descrizione="Contenitore con scorrimento controllato.",
    ),
    "gruppo": _p(
        "gruppo", "layout", "div", figli=True,
        descrizione="Raggruppa nodi senza introdurre disposizione.",
    ),
    "immagine": _p(
        "immagine", "base", "img",
        {"sorgente": SpecificaProp("testo", obbligatoria=True), "alternativa": SpecificaProp("testo"),
         "adatta": SpecificaProp("testo"), "caricamento": SpecificaProp("testo")},
        eventi=("caricato", "errore_caricamento"),
        descrizione="Immagine con testo alternativo obbligatorio per accessibilità.",
    ),
    "icona": _p(
        "icona", "base", "svg",
        {"nome": SpecificaProp("testo", obbligatoria=True), "dimensione": SpecificaProp("qualsiasi"),
         "descrizione": SpecificaProp("testo")},
        descrizione="Icona del set integrato, resa in SVG.",
    ),
    "separatore": _p(
        "separatore", "base", "hr",
        {"verticale": SpecificaProp("logico")},
        descrizione="Linea di separazione semantica.",
    ),
    "bottone": _p(
        "bottone", "input", "button",
        {"tipo": SpecificaProp("testo", valori=("primario", "secondario", "testo", "pericolo", "successo")),
         "disabilitato": SpecificaProp("logico"), "caricamento": SpecificaProp("logico"),
         "nome": SpecificaProp("testo"), "valore": SpecificaProp("testo")},
        eventi=("premuto", "doppio_premuto", "fuoco", "perso_fuoco"),
        figli=True, descrizione="Pulsante accessibile, attivabile da tastiera.",
    ),
    "collegamento": _p(
        "collegamento", "input", "a",
        {"a": SpecificaProp("testo", obbligatoria=True), "esterno": SpecificaProp("logico"),
         "tipo": SpecificaProp("testo")},
        eventi=("premuto",),
        figli=True, descrizione="Collegamento di navigazione interno o esterno.",
    ),
    "ingresso": _p(
        "ingresso", "input", "input",
        {"tipo": SpecificaProp("testo", valori=("testo", "password", "numero", "email", "data", "ora",
                                                "ricerca", "telefono", "url")),
         "modello": SpecificaProp("qualsiasi"), "valore": SpecificaProp("qualsiasi"),
         "segnaposto": SpecificaProp("testo"), "disabilitato": SpecificaProp("logico"),
         "obbligatorio": SpecificaProp("logico"), "nome": SpecificaProp("testo"),
         "lunghezza_massima": SpecificaProp("intero"), "minimo": SpecificaProp("qualsiasi"),
         "massimo": SpecificaProp("qualsiasi"), "passo": SpecificaProp("qualsiasi"),
         "errore": SpecificaProp("testo"), "etichetta": SpecificaProp("testo")},
        eventi=("cambiato", "inviato", "premuto_tasto", "fuoco", "perso_fuoco"),
        descrizione="Campo di input con associazione reattiva e gestione degli errori.",
    ),
    "area_testo": _p(
        "area_testo", "input", "textarea",
        {"modello": SpecificaProp("qualsiasi"), "valore": SpecificaProp("qualsiasi"),
         "segnaposto": SpecificaProp("testo"), "righe": SpecificaProp("intero"),
         "disabilitato": SpecificaProp("logico"), "obbligatorio": SpecificaProp("logico"),
         "errore": SpecificaProp("testo"), "etichetta": SpecificaProp("testo")},
        eventi=("cambiato", "premuto_tasto", "fuoco", "perso_fuoco"),
        descrizione="Area di testo multilinea.",
    ),
    "selezione": _p(
        "selezione", "input", "select",
        {"modello": SpecificaProp("qualsiasi"), "valore": SpecificaProp("qualsiasi"),
         "disabilitato": SpecificaProp("logico"), "obbligatorio": SpecificaProp("logico"),
         "errore": SpecificaProp("testo"), "etichetta": SpecificaProp("testo")},
        eventi=("cambiato", "fuoco", "perso_fuoco"),
        figli=True, descrizione="Selezione a elenco con opzioni dichiarative.",
    ),
    "opzione": _p(
        "opzione", "input", "option",
        {"valore": SpecificaProp("qualsiasi", obbligatoria=True), "disabilitato": SpecificaProp("logico")},
        figli=True, descrizione="Voce di una selezione.",
    ),
    "radio": _p(
        "radio", "input", "input",
        {"valore": SpecificaProp("testo", obbligatoria=True), "nome": SpecificaProp("testo"),
         "attivo": SpecificaProp("logico"), "disabilitato": SpecificaProp("logico"),
         "etichetta": SpecificaProp("testo")},
        eventi=("cambiato", "fuoco", "perso_fuoco"),
        descrizione="Voce di un gruppo di scelta singola.",
    ),
    "casella": _p(
        "casella", "input", "input",
        {"modello": SpecificaProp("logico"), "valore": SpecificaProp("logico"),
         "disabilitato": SpecificaProp("logico"), "etichetta": SpecificaProp("testo"),
         "errore": SpecificaProp("testo")},
        eventi=("cambiato", "fuoco", "perso_fuoco"),
        descrizione="Casella di controllo con etichetta.",
    ),
    "interruttore": _p(
        "interruttore", "input", "button",
        {"modello": SpecificaProp("logico"), "valore": SpecificaProp("logico"),
         "disabilitato": SpecificaProp("logico"), "etichetta": SpecificaProp("testo")},
        eventi=("cambiato", "fuoco", "perso_fuoco"),
        descrizione="Interruttore on/off accessibile.",
    ),
    "allegato": _p(
        "allegato", "input", "input",
        {"etichetta": SpecificaProp("testo"), "accetta": SpecificaProp("testo"),
         "multiplo": SpecificaProp("logico"), "disabilitato": SpecificaProp("logico")},
        eventi=("scelto", "fuoco", "perso_fuoco"),
        descrizione="Selettore di file con evento «scelto» che espone il file.",
    ),
    "modulo": _p(
        "modulo", "input", "form",
        {"nome": SpecificaProp("testo"), "annulla_invio": SpecificaProp("logico")},
        eventi=("inviato",), figli=True,
        descrizione="Modulo: l'evento «inviato» annulla il comportamento predefinito.",
    ),
    "grafico": _p(
        "grafico", "dati", "svg",
        {"tipo": SpecificaProp("testo", obbligatoria=True,
                               valori=("linea", "barre", "area", "punti", "torta")),
         "dati": SpecificaProp("lista", obbligatoria=True),
         "x": SpecificaProp("testo"), "y": SpecificaProp("testo"),
         "serie": SpecificaProp("testo"), "titolo": SpecificaProp("testo"),
         "altezza": SpecificaProp("qualsiasi"), "colori": SpecificaProp("lista"),
         "legenda": SpecificaProp("logico"), "griglia": SpecificaProp("logico"),
         "formato": SpecificaProp("testo")},
        eventi=("selezionato",),
        descrizione="Grafico SVG nativo con dati, assi, legenda e selezione.",
    ),
    "tabella": _p(
        "tabella", "dati", "table",
        {"colonne": SpecificaProp("lista", obbligatoria=True), "righe": SpecificaProp("lista", obbligatoria=True),
         "chiave": SpecificaProp("testo"), "vuoto": SpecificaProp("testo"),
         "selezionabile": SpecificaProp("logico"), "caricamento": SpecificaProp("logico")},
        eventi=("selezionato",), descrizione="Tabella dati con intestazioni e righe.",
    ),
    "progresso": _p(
        "progresso", "dati", "div",
        {"valore": SpecificaProp("qualsiasi", obbligatoria=True), "massimo": SpecificaProp("qualsiasi"),
         "etichetta": SpecificaProp("testo")},
        descrizione="Barra di avanzamento determinata.",
    ),
    "valutazione": _p(
        "valutazione", "dati", "span",
        {"valore": SpecificaProp("qualsiasi"), "massimo": SpecificaProp("qualsiasi"),
         "descrizione": SpecificaProp("testo")},
        descrizione="Valutazione a stelle accessibile.",
    ),
    "finestra": _p(
        "finestra", "feedback", "div",
        {"aperto": SpecificaProp("logico", obbligatoria=True), "titolo": SpecificaProp("testo"),
         "chiusura_su_sfondo": SpecificaProp("logico"), "larghezza": SpecificaProp("qualsiasi"),
         "lato": SpecificaProp("testo", valori=("centro", "destra", "sinistra")),
         "classe": SpecificaProp("testo")},
        eventi=("chiudi",), figli=True,
        descrizione="Finestra modale con gestione del fuoco, Esc e ritorno del focus.",
    ),
}

#: Nomi che non possono essere usati da componenti utente o di libreria.
NOMI_RISERVATI = frozenset(PRIMITIVI) | frozenset(
    {"incavo", "dinamico", "se", "per", "scegli", "testo", "pagina", "applicazione"}
)


def primitivo(nome: str):
    return PRIMITIVI.get(nome)

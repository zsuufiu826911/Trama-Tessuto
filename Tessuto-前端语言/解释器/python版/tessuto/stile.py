"""Sistema di stile di Tessuto: validazione e generazione CSS con ambito.

Lo stile non è CSS rinominato: è un linguaggio di dichiarazioni semantiche con:

* proprietà dichiarative validate (direzione, giustifica, spazio, elevazione, …);
* token di tema (`@superficie`) risolti in variabili CSS;
* variabili locali al componente;
* stati (`quando sopravvolto`, `quando fuoco`, …) con priorità esplicita;
* richieste media (`quando larghezza <= 640`);
* animazioni con fotogrammi;
* isolamento per componente tramite attributi di ambito.

Il compilatore genera un selettore con l'attributo `data-a="<scope>"`: solo gli elementi
prodotti dal template di quel componente corrispondono. Un componente figlio ha un proprio
scope e non eredita le regole del padre, salvo le proprietà CSS ereditate (testo, carattere,
dimensione, peso, interlinea, allineamento, cursore), come documentato.
"""

from __future__ import annotations

import decimal
from dataclasses import dataclass
from typing import Any, Iterable, Optional

from . import ast
from .diagnostica import ErroreTessuto, errore


@dataclass(frozen=True)
class Proprieta:
    css: str
    categoria: str
    valori: frozenset[str] = frozenset()
    suffisso: str = ""
    descrizione: str = ""


_STATI_CSS = {
    "sopravvolto": ":hover",
    "fuoco": ":focus-visible",
    "premuto": ":active",
    "disabilitato": ":disabled",
    "selezionato": ":checked",
    "errore": "[aria-invalid=\"true\"]",
    "primo": ":first-child",
    "ultimo": ":last-child",
}

_ALLINEA = {
    "inizio": "flex-start",
    "centro": "center",
    "fine": "flex-end",
    "stira": "stretch",
    "base": "baseline",
    "spazio_tra": "space-between",
    "spazio_attorno": "space-around",
    "spazio_uniforme": "space-evenly",
}
_DIREZIONE = {"orizzontale": "row", "verticale": "column", "riga": "row", "colonna": "column"}
_AVVOLGIMENTO = {"avvolgi": "wrap", "no": "nowrap", "inverso": "wrap-reverse"}
_PESO = {"leggero": "300", "normale": "400", "medio": "500", "forte": "700", "pesante": "800"}
_CARATTERE = {
    "sistema": "system-ui, -apple-system, 'Segoe UI', sans-serif",
    "serif": "Georgia, 'Times New Roman', serif",
    "monospazio": "'SFMono-Regular', Consolas, monospace",
}
_CURSORE = {"mano": "pointer", "puntatore": "pointer", "testo": "text", "attesa": "wait", "default": "default"}
_ALLINEAMENTO = {"sinistra": "left", "centro": "center", "destra": "right", "giustificato": "justify"}
_OVERFLOW = {"nascosto": "hidden", "scorre": "auto", "visibile": "visible", "ellissi": "hidden"}
_POSIZIONE = {"relativo": "relative", "assoluto": "absolute", "fisso": "fixed", "statico": "static", "appiccicoso": "sticky"}

PROPRIETA: dict[str, Proprieta] = {
    "direzione": Proprieta("flex-direction", "parola", frozenset(_DIREZIONE)),
    "giustifica": Proprieta("justify-content", "parola", frozenset(_ALLINEA)),
    "allinea": Proprieta("align-items", "parola", frozenset(_ALLINEA)),
    "allineamento_contenuto": Proprieta("align-content", "parola", frozenset(_ALLINEA)),
    "spazio": Proprieta("gap", "misura"),
    "spaziatura": Proprieta("padding", "misure"),
    "spaziatura_orizzontale": Proprieta("padding-inline", "misure"),
    "spaziatura_verticale": Proprieta("padding-block", "misure"),
    "margine": Proprieta("margin", "misure"),
    "margine_superiore": Proprieta("margin-top", "misura"),
    "margine_inferiore": Proprieta("margin-bottom", "misura"),
    "margine_sinistro": Proprieta("margin-left", "misura"),
    "margine_destro": Proprieta("margin-right", "misura"),
    "larghezza": Proprieta("width", "misura"),
    "altezza": Proprieta("height", "misura"),
    "minima_larghezza": Proprieta("min-width", "misura"),
    "massima_larghezza": Proprieta("max-width", "misura"),
    "minima_altezza": Proprieta("min-height", "misura"),
    "massima_altezza": Proprieta("max-height", "misura"),
    "altezza_massima": Proprieta("max-height", "misura"),
    "crescita": Proprieta("flex-grow", "numero"),
    "riduzione": Proprieta("flex-shrink", "numero"),
    "base": Proprieta("flex-basis", "misura"),
    "avvolgimento": Proprieta("flex-wrap", "parola", frozenset(_AVVOLGIMENTO)),
    "colonne": Proprieta("grid-template-columns", "griglia"),
    "righe": Proprieta("grid-template-rows", "griglia"),
    "flusso": Proprieta("grid-auto-flow", "parola", frozenset({"riga", "colonna", "denso"})),
    "sfondo": Proprieta("background", "colore"),
    "testo": Proprieta("color", "colore"),
    "bordo": Proprieta("border", "bordo"),
    "bordo_superiore": Proprieta("border-top", "bordo"),
    "bordo_inferiore": Proprieta("border-bottom", "bordo"),
    "raggio": Proprieta("border-radius", "misura"),
    "ombra": Proprieta("box-shadow", "ombra"),
    "opacita": Proprieta("opacity", "numero"),
    "dimensione": Proprieta("font-size", "misura"),
    "peso": Proprieta("font-weight", "peso", frozenset(_PESO)),
    "carattere": Proprieta("font-family", "carattere", frozenset(_CARATTERE)),
    "interlinea": Proprieta("line-height", "numero"),
    "spaziatura_caratteri": Proprieta("letter-spacing", "misura"),
    "allineamento_testo": Proprieta("text-align", "parola", frozenset(_ALLINEAMENTO)),
    "trasformazione_testo": Proprieta("text-transform", "parola", frozenset({"maiuscolo", "minuscolo", "capitale", "nessuna"})),
    "decorazione": Proprieta("text-decoration", "parola", frozenset({"sottolineato", "nessuna", "barrato"})),
    "overflow": Proprieta("overflow", "parola", frozenset(_OVERFLOW)),
    "ritaglio": Proprieta("overflow", "parola", frozenset(_OVERFLOW)),
    "posizione": Proprieta("position", "parola", frozenset(_POSIZIONE)),
    "alto": Proprieta("top", "misura"),
    "basso": Proprieta("bottom", "misura"),
    "sinistra": Proprieta("left", "misura"),
    "destra": Proprieta("right", "misura"),
    "cursore": Proprieta("cursor", "parola", frozenset(_CURSORE)),
    "transizione": Proprieta("transition", "transizione"),
    "animazione": Proprieta("animation", "animazione"),
    "trasformazione": Proprieta("transform", "trasformazione"),
    "filtro": Proprieta("filter", "filtro"),
    "visibilita": Proprieta("visibility", "parola", frozenset({"visibile", "nascosto"})),
    "direzione_testo": Proprieta("direction", "parola", frozenset({"ltr", "rtl"})),
    "larghezza_colonna": Proprieta("column-width", "misura"),
    "contenuto_prima": Proprieta("content", "testo"),
    "ordine": Proprieta("order", "numero"),
    "z_ordine": Proprieta("z-index", "numero"),
    "contorno": Proprieta("outline", "bordo"),
}

#: Proprietà che ereditano ai discendenti (per documentazione e test).
EREDITATE = frozenset(
    {"testo", "carattere", "dimensione", "peso", "interlinea", "allineamento_testo", "cursore", "visibilita"}
)


def _errore(proprieta: str, posizione, messaggio: str, suggerimento: str = "") -> ErroreTessuto:
    return errore("TS-0602", messaggio, posizione, suggerimento)


def valida_foglio(
    foglio: Optional[ast.FoglioStile],
    tema: dict[str, Any],
    *,
    nome_componente: str = "",
) -> list[ErroreTessuto]:
    """Valida un foglio di stile e restituisce gli errori trovati."""
    errori: list[ErroreTessuto] = []
    if foglio is None:
        return errori
    variabili = {v.nome for v in foglio.variabili}
    animazioni = {a.nome for a in foglio.animazioni}
    for variabile in foglio.variabili:
        errori.extend(_valida_valori(variabile.valore, variabile.posizione, "variabile", tema, variabili, animazioni))
    for animazione in foglio.animazioni:
        if not animazione.fotogrammi:
            errori.append(
                errore("TS-0605", f"L'animazione «{animazione.nome}» non ha fotogrammi.", animazione.posizione)
            )
        for fotogramma in animazione.fotogrammi:
            for dichiarazione in fotogramma.dichiarazioni:
                errori.extend(_valida_dichiarazione(dichiarazione, tema, variabili, animazioni))
    for regola in foglio.regole:
        errori.extend(_valida_regola(regola, tema, variabili, animazioni))
    for media in foglio.media:
        errori.extend(_valida_media(media.condizione, media.posizione))
        for regola in media.regole:
            errori.extend(_valida_regola(regola, tema, variabili, animazioni))
    return errori


def _valida_regola(regola, tema, variabili, animazioni) -> list[ErroreTessuto]:
    errori = []
    if not regola.selettore.strip():
        errori.append(errore("TS-0603", "Selettore vuoto.", regola.posizione))
    else:
        errori.extend(_valida_selettore(regola.selettore, regola.posizione))
    for dichiarazione in regola.dichiarazioni:
        errori.extend(_valida_dichiarazione(dichiarazione, tema, variabili, animazioni))
    for stato in regola.stati:
        for dichiarazione in stato.dichiarazioni:
            errori.extend(_valida_dichiarazione(dichiarazione, tema, variabili, animazioni))
    return errori


def _valida_selettore(selettore: str, posizione) -> list[ErroreTessuto]:
    parti = selettore.replace(">", " > ").split()
    if not parti:
        return [errore("TS-0603", "Selettore vuoto.", posizione)]
    errori = []
    for parte in parti:
        if parte == ">":
            continue
        if parte == "radice" or parte.startswith("."):
            continue
        if parte.startswith("[") and parte.endswith("]"):
            continue
        if parte == "*":
            continue
        if parte and (parte[0].isalpha() or parte[0] == "_"):
            if parte in PROPRIETA:
                errori.append(
                    errore(
                        "TS-0603",
                        f"«{parte}» è una proprietà, non un selettore.",
                        posizione,
                        "Usare «radice», un nome di primitivo (per esempio «bottone») o una classe «.nome».",
                    )
                )
            continue
        errori.append(errore("TS-0603", f"Parte di selettore non valida: «{parte}».", posizione))
    return errori


def _valida_media(condizione: str, posizione) -> list[ErroreTessuto]:
    parti = condizione.split()
    if len(parti) != 3:
        return [
            errore(
                "TS-0602",
                f"Richiesta media non valida: «{condizione}».",
                posizione,
                "La forma ammessa è «quando larghezza <= 640» oppure «quando altezza > 800».",
            )
        ]
    if parti[0] not in ("larghezza", "altezza") or parti[1] not in ("<", "<=", ">", ">=", "=", "≤", "≥"):
        return [errore("TS-0602", f"Richiesta media non valida: «{condizione}».", posizione)]
    try:
        int(float(parti[2]))
    except ValueError:
        return [errore("TS-0602", f"La soglia media deve essere un numero: «{parti[2]}».", posizione)]
    return []


def _valida_dichiarazione(dichiarazione, tema, variabili, animazioni) -> list[ErroreTessuto]:
    proprieta = PROPRIETA.get(dichiarazione.proprieta)
    if proprieta is None:
        return [
            errore(
                "TS-0601",
                f"Proprietà di stile sconosciuta: «{dichiarazione.proprieta}».",
                dichiarazione.posizione,
                "Le proprietà ammesse sono elencate nella documentazione «Stile e layout».",
            )
        ]
    return _valida_valori(
        dichiarazione.valori,
        dichiarazione.posizione,
        proprieta.categoria,
        tema,
        variabili,
        animazioni,
        proprieta.valori,
    )


def _valida_valori(
    valori: list[Any],
    posizione,
    categoria: str,
    tema: dict[str, Any],
    variabili: set[str],
    animazioni: set[str],
    ammessi: frozenset[str] = frozenset(),
) -> list[ErroreTessuto]:
    errori: list[ErroreTessuto] = []
    if not valori:
        return [errore("TS-0602", "Manca il valore della dichiarazione di stile.", posizione)]
    if qualsiasi := any(isinstance(v, str) and v.strip().lower() == "qualsiasi" for v in valori):
        return errori
    for valore in valori:
        if isinstance(valore, tuple) and valore and valore[0] == "@":
            nome = valore[1]
            if nome not in tema and nome not in variabili:
                errori.append(
                    errore(
                        "TS-0604",
                        f"Token di tema sconosciuto: «@{nome}».",
                        posizione,
                        "Dichiarare il token in un blocco «tema» oppure usare un colore letterale.",
                    )
                )
            continue
        if isinstance(valore, str):
            if ammessi and valore not in ammessi and valore not in _PAROLE_LIBERE:
                errori.append(
                    errore(
                        "TS-0602",
                        f"Valore «{valore}» non ammesso; valori validi: {', '.join(sorted(ammessi))}.",
                        posizione,
                    )
                )
            if categoria == "animazione" and valore not in animazioni and not valore.startswith("tessuto_"):
                import re as _re

                if _re.fullmatch(r"\d+(?:\.\d+)?(?:ms|s)", valore):
                    continue
                if valore in _PAROLE_LIBERE:
                    continue
                if valore not in ("entrata", "uscita", "comparsa", "pulsazione"):
                    errori.append(
                        errore(
                            "TS-0605",
                            f"Animazione sconosciuta: «{valore}».",
                            posizione,
                            "Dichiarare l'animazione con «animazione nome» nello stesso foglio.",
                        )
                    )
            continue
        if isinstance(valore, (int, float, decimal.Decimal)):
            continue
        # stringhe con unità già incorporate, per esempio "160ms"
        errori.append(errore("TS-0602", f"Valore di stile non valido: {valore!r}.", posizione))
    return errori


#: Parole che possono comparire in un valore anche se la proprietà ha un elenco di valori.
_PAROLE_LIBERE = frozenset(
    {
        "solido", "tratteggiato", "punteggiato", "nessuna", "nessuno", "auto", "iniziale",
        "eredita", "entrata", "uscita", "comparsa", "pulsazione", "solleva", "ruota",
        "scala", "sfoca", "parallelo", "sequenza", "entrambi", "ripeti", "infinita",
        "alternato", "facile", "lineare", "entrata-uscita", "scatto", "in", "out",
        "ms", "s", "px", "rem", "em", "vh", "vw", "fr", "%",
    }
)


# ============================================================================ CSS
def _token_css(nome: str, variabili: set[str]) -> str:
    if nome in variabili:
        return f"var(--tv-{nome})"
    return f"var(--t-{nome})"


def _valore_css(valori: list[Any], proprieta: Proprieta, variabili: set[str], scope: str) -> str:
    categoria = proprieta.categoria
    pezzi: list[str] = []
    for valore in valori:
        if isinstance(valore, tuple) and valore and valore[0] == "@":
            pezzi.append(_token_css(valore[1], variabili))
            continue
        if isinstance(valore, bool):
            pezzi.append("1" if valore else "0")
            continue
        if isinstance(valore, decimal.Decimal):
            valore = float(valore)
        if isinstance(valore, (int, float)):
            if categoria == "misura":
                pezzi.append(f"{valore}px")
            elif categoria == "misure":
                pezzi.append(f"{valore}px")
            elif categoria == "numero":
                pezzi.append(f"{valore:g}" if isinstance(valore, float) else str(valore))
            elif categoria in ("bordo", "ombra"):
                pezzi.append(f"{valore}px")
            elif categoria == "griglia":
                pezzi.append(f"repeat({int(valore)}, minmax(0, 1fr))" if int(valore) > 1 else "1fr")
            else:
                pezzi.append(f"{valore}px")
            continue
        testo = str(valore)
        if categoria == "parola":
            mappa = {
                **_ALLINEA, **_DIREZIONE, **_AVVOLGIMENTO, **_CURSORE, **_ALLINEAMENTO,
                **_OVERFLOW, **_POSIZIONE, **{k: v for k, v in _PESO.items()},
            }
            if testo in _CARATTERE:
                pezzi.append(_CARATTERE[testo])
            elif testo in mappa:
                pezzi.append(mappa[testo])
            elif testo == "nascosto" and proprieta.css == "visibility":
                pezzi.append("hidden")
            elif testo == "visibile" and proprieta.css == "visibility":
                pezzi.append("visible")
            elif testo in ("maiuscolo", "minuscolo", "capitale", "nessuna"):
                pezzi.append({"maiuscolo": "uppercase", "minuscolo": "lowercase", "capitale": "capitalize", "nessuna": "none"}[testo])
            elif testo == "sottolineato":
                pezzi.append("underline")
            elif testo == "barrato":
                pezzi.append("line-through")
            elif testo in ("riga", "colonna", "denso"):
                pezzi.append(testo)
            elif testo in ("ltr", "rtl"):
                pezzi.append(testo)
            elif testo in ("solido", "tratteggiato", "punteggiato", "nessuna"):
                pezzi.append({"solido": "solid", "tratteggiato": "dashed", "punteggiato": "dotted", "nessuna": "none"}[testo])
            elif testo in ("parallelo", "sequenza"):
                pezzi.append("normal" if testo == "parallelo" else "reverse")
            elif testo in ("ripeti", "infinita"):
                pezzi.append("infinite" if testo == "infinita" else "normal")
            elif testo == "alternato":
                pezzi.append("alternate")
            elif testo in ("facile", "lineare", "entrata-uscita", "scatto"):
                pezzi.append({"facile": "ease", "lineare": "linear", "entrata-uscita": "ease-in-out", "scatto": "steps(4,end)"}[testo])
            elif testo in ("entrata", "uscita", "comparsa", "pulsazione"):
                pezzi.append(f"tessuto_{scope}_{testo}")
            elif testo in animazioni_correnti(scope):
                pezzi.append(f"tessuto_{scope}_{testo}")
            elif testo in ("solleva", "ruota", "scala", "sfoca"):
                pezzi.append(_trasformazione(testo))
            else:
                pezzi.append(testo)
            continue
        if categoria == "colore":
            pezzi.append(testo)
        elif categoria == "carattere":
            pezzi.append(f'"{testo}"' if " " in testo and not testo.startswith(("'", '"')) else testo)
        elif categoria == "testo":
            pezzi.append(f'"{testo}"' if not testo.startswith(("'", '"')) else testo)
        elif categoria in ("transizione", "animazione"):
            pezzi.append(f"tessuto_{scope}_{testo}" if testo in animazioni_correnti(scope) else testo)
        elif categoria == "trasformazione":
            pezzi.append(_trasformazione(testo))
        elif categoria == "filtro":
            pezzi.append(_filtro(testo))
        else:
            pezzi.append(testo)
    return " ".join(pezzi).strip()


_ANIMAZIONI_CORRENTI: dict[str, set[str]] = {}


def animazioni_correnti(scope: str) -> set[str]:
    return _ANIMAZIONI_CORRENTI.get(scope, set())


def _trasformazione(testo: str) -> str:
    return {
        "solleva": "translateY(-2px)",
        "ruota": "rotate(2deg)",
        "scala": "scale(1.02)",
        "sfoca": "blur(1px)",
        "nessuna": "none",
    }.get(testo, testo)


def _filtro(testo: str) -> str:
    return {"sfoca": "blur(2px)", "seppia": "sepia(0.6)", "grigio": "grayscale(0.4)"}.get(testo, testo)


def _selettore_css(selettore: str, scope: str) -> str:
    """Trasforma un selettore Tessuto in un selettore CSS con ambito."""
    pezzi = selettore.replace(">", " > ").split()
    risultato: list[str] = []
    for indice, pezzo in enumerate(pezzi):
        if pezzo == ">":
            risultato.append(">")
            continue
        if pezzo == "radice":
            base = f'[data-a="{scope}"][data-radice]'
        elif pezzo.startswith("."):
            base = f'{pezzo}[data-a="{scope}"]'
        elif pezzo.startswith("["):
            base = f'{pezzo}[data-a="{scope}"]'
        elif pezzo == "*":
            base = f'[data-a="{scope}"]'
        else:
            base = f'[data-c="{pezzo}"][data-a="{scope}"]'
        if indice > 0 and pezzi[indice - 1] != ">":
            risultato.append(" ")
        elif indice > 0:
            risultato.append(" ")
        risultato.append(base)
    return "".join(risultato).replace("> ", " > ")


def _media_css(condizione: str) -> str:
    parti = condizione.split()
    if len(parti) != 3:
        return ""
    tipo, operatore, soglia = parti
    valore = float(soglia)
    if valore.is_integer():
        soglia = str(int(valore))
    proprieta = "width" if tipo == "larghezza" else "height"
    if operatore == "=":
        return f"@{proprieta} (min-width: {soglia}px) and (max-{proprieta}: {soglia}px)"
    if operatore in ("<", "≤"):
        if operatore == "<":
            valore -= 0.02
        return f"(max-{proprieta}: {soglia}px)"
    return f"(min-{proprieta}: {soglia}px)"


def _dichiarazioni_css(dichiarazioni, variabili: set[str], scope: str) -> list[str]:
    righe = []
    for dichiarazione in dichiarazioni:
        proprieta = PROPRIETA.get(dichiarazione.proprieta)
        if proprieta is None:
            continue
        valore = _valore_css(dichiarazione.valori, proprieta, variabili, scope)
        if valore:
            righe.append(f"  {proprieta.css}: {valore};")
    return righe


def genera_css(foglio: Optional[ast.FoglioStile], scope: str) -> str:
    """Genera il CSS con ambito per un foglio di stile di componente."""
    if foglio is None:
        return ""
    variabili = {v.nome for v in foglio.variabili}
    animazioni = {a.nome for a in foglio.animazioni}
    _ANIMAZIONI_CORRENTI[scope] = animazioni
    blocchi: list[str] = []
    if foglio.variabili:
        righe = [f'[data-a="{scope}"] {{']
        for variabile in foglio.variabili:
            # variabili locali: usano una proprietà fittizia per la validazione
            finta = Proprieta("--", "colore")
            valore = _valore_css(variabile.valore, finta, variabili, scope)
            righe.append(f"  --tv-{variabile.nome}: {valore};")
        righe.append("}")
        blocchi.append("\n".join(righe))
    for animazione in foglio.animazioni:
        righe = [f"@keyframes tessuto_{scope}_{animazione.nome} {{"]
        for fotogramma in animazione.fotogrammi:
            etichetta = {"inizio": "from", "fine": "to", "da": "from", "a": "to"}.get(
                fotogramma.nome, fotogramma.nome
            )
            righe.append(f"  {etichetta} {{")
            righe.extend("  " + linea for linea in _dichiarazioni_css(fotogramma.dichiarazioni, variabili, scope))
            righe.append("  }")
        righe.append("}")
        blocchi.append("\n".join(righe))
    for regola in foglio.regole:
        selettore = _selettore_css(regola.selettore, scope)
        righe = [f"{selettore} {{"]
        righe.extend(_dichiarazioni_css(regola.dichiarazioni, variabili, scope))
        righe.append("}")
        blocchi.append("\n".join(righe))
        for stato in regola.stati:
            pseudo = _STATI_CSS.get(stato.nome)
            if not pseudo:
                continue
            righe = [f"{selettore}{pseudo} {{"]
            righe.extend(_dichiarazioni_css(stato.dichiarazioni, variabili, scope))
            righe.append("}")
            blocchi.append("\n".join(righe))
    for media in foglio.media:
        condizione = _media_css(media.condizione)
        if condizione.startswith("@"):
            # intervallo esatto: due richieste separate
            condizione = condizione[1:]
        righe = [f"@media {condizione} {{"]
        for regola in media.regole:
            selettore = _selettore_css(regola.selettore, scope)
            righe.append(f"  {selettore} {{")
            righe.extend("  " + linea for linea in _dichiarazioni_css(regola.dichiarazioni, variabili, scope))
            righe.append("  }")
            for stato in regola.stati:
                pseudo = _STATI_CSS.get(stato.nome)
                if not pseudo:
                    continue
                righe.append(f"  {selettore}{pseudo} {{")
                righe.extend("  " + linea for linea in _dichiarazioni_css(stato.dichiarazioni, variabili, scope))
                righe.append("  }")
        righe.append("}")
        blocchi.append("\n".join(righe))
    return "\n\n".join(blocchi)


def genera_css_tema(nome: str, token: list[tuple[str, list[Any], Any]], predefinito: bool = False) -> str:
    """Genera le variabili CSS di un tema."""
    righe = [f':root[data-tema="{nome}"] {{']
    for chiave, valori, _posizione in token:
        finta = Proprieta("--", "colore")
        valore = _valore_css(valori, finta, set(), "tema")
        righe.append(f"  --t-{chiave}: {valore};")
    righe.append("}")
    return "\n".join(righe)


def genera_css_base() -> str:
    """Reset minimo e stili strutturali dei primitivi (non sono CSS dell'applicazione)."""
    return """/* Tessuto — foglio di base del runtime */
*, *::before, *::after { box-sizing: border-box; }
html, body { margin: 0; padding: 0; }
body {
  font-family: system-ui, -apple-system, 'Segoe UI', sans-serif;
  background: var(--t-sfondo, #f8fafc);
  color: var(--t-testo, #0f172a);
  min-height: 100vh;
}
[data-c="riga"] { display: flex; flex-direction: row; }
[data-c="colonna"] { display: flex; flex-direction: column; }
[data-c="riquadro"], [data-c="gruppo"], [data-c="area"] { display: flex; flex-direction: column; }
[data-c="griglia"] { display: grid; }
[data-c="area"] { flex: 1 1 auto; min-width: 0; }
[data-c="testo"] { white-space: pre-wrap; overflow-wrap: anywhere; }
[data-c="bottone"] {
  font: inherit; border: 1px solid transparent; border-radius: 8px; padding: 0.55rem 1rem;
  cursor: pointer; display: inline-flex; align-items: center; justify-content: center;
  gap: 0.45rem; background: #e2e8f0; color: #0f172a; transition: background 140ms ease, opacity 140ms ease;
}
[data-c="bottone"][data-tipo="primario"] { background: var(--t-primario, #2563eb); color: var(--t-primario-testo, #fff); }
[data-c="bottone"][data-tipo="secondario"] { background: transparent; border-color: var(--t-bordo, #cbd5e1); color: inherit; }
[data-c="bottone"][data-tipo="testo"] { background: transparent; color: var(--t-primario, #2563eb); padding-inline: 0.4rem; }
[data-c="bottone"][data-tipo="pericolo"] { background: var(--t-pericolo, #b91c1c); color: #fff; }
[data-c="bottone"][data-tipo="successo"] { background: var(--t-successo, #15803d); color: #fff; }
[data-c="bottone"]:hover:not(:disabled) { filter: brightness(1.04); }
[data-c="bottone"]:focus-visible { outline: 2px solid var(--t-primario, #2563eb); outline-offset: 2px; }
[data-c="bottone"]:disabled { opacity: 0.55; cursor: not-allowed; }
[data-c="ingresso"], [data-c="area_testo"], [data-c="selezione"] {
  font: inherit; width: 100%; padding: 0.5rem 0.65rem; border-radius: 8px;
  border: 1px solid var(--t-bordo, #cbd5e1); background: var(--t-superficie, #fff); color: inherit;
}
[data-c="ingresso"]:focus-visible, [data-c="area_testo"]:focus-visible, [data-c="selezione"]:focus-visible {
  outline: 2px solid var(--t-primario, #2563eb); outline-offset: 1px;
}
[data-c="ingresso"][aria-invalid="true"], [data-c="area_testo"][aria-invalid="true"], [data-c="selezione"][aria-invalid="true"] {
  border-color: var(--t-pericolo, #b91c1c);
}
[data-c="immagine"] { max-width: 100%; height: auto; display: block; }
[data-c="separatore"] { border: 0; border-top: 1px solid var(--t-bordo, #e2e8f0); width: 100%; }
[data-c="separatore"][data-verticale="true"] { border-top: 0; border-left: 1px solid var(--t-bordo, #e2e8f0); height: 100%; width: 0; }
[data-c="collegamento"] { color: var(--t-primario, #2563eb); text-decoration: none; }
[data-c="collegamento"]:hover { text-decoration: underline; }
[data-c="collegamento"]:focus-visible { outline: 2px solid var(--t-primario, #2563eb); outline-offset: 2px; }
[data-c="tabella"] { width: 100%; border-collapse: collapse; font-size: 0.92rem; }
[data-c="tabella"] th, [data-c="tabella"] td { text-align: left; padding: 0.6rem 0.65rem; border-bottom: 1px solid var(--t-bordo, #e2e8f0); }
[data-c="tabella"] th { font-weight: 600; color: var(--t-tenue, #475569); background: var(--t-superficie, #fff); }
[data-c="tabella"] tr[data-selezionata="true"] td { background: color-mix(in srgb, var(--t-primario, #2563eb) 10%, transparent); }
[data-c="progresso"] { height: 8px; border-radius: 999px; background: var(--t-bordo, #e2e8f0); overflow: hidden; }
[data-c="progresso"] > span { display: block; height: 100%; background: var(--t-primario, #2563eb); }
[data-c="grafico"] { width: 100%; height: auto; display: block; overflow: visible; }
[data-c="icona"] { width: 1.1em; height: 1.1em; display: inline-block; vertical-align: -0.15em; fill: currentColor; }
.sr-only { position: absolute; width: 1px; height: 1px; padding: 0; margin: -1px; overflow: hidden; clip: rect(0,0,0,0); white-space: nowrap; border: 0; }
""" + _CSS_RUNTIME




_CSS_RUNTIME = """
/* Componenti di runtime */
.t-finestra-overlay {
  position: fixed; inset: 0; z-index: 90; display: none; align-items: center;
  justify-content: center; padding: 24px; background: rgba(15, 23, 42, 0.48);
  backdrop-filter: blur(2px);
}
.t-finestra {
  width: 100%; max-width: 560px; max-height: 88vh; overflow: auto; background: var(--t-superficie, #fff);
  border-radius: calc(var(--t-raggio, 10px) + 2px); box-shadow: 0 24px 60px rgba(15, 23, 42, 0.28);
  padding: 0; border: 1px solid var(--t-bordo, #e2e8f0);
}
.t-finestra-testa { display: flex; align-items: center; justify-content: space-between; gap: 16px; padding: 18px 20px; border-bottom: 1px solid var(--t-bordo, #e2e8f0); position: sticky; top: 0; background: inherit; }
.t-finestra-titolo { margin: 0; font-size: 16px; font-weight: 700; }
.t-finestra-chiudi { border: 0; background: transparent; font-size: 22px; line-height: 1; cursor: pointer; color: var(--t-tenue, #64748b); padding: 2px 6px; border-radius: 6px; }
.t-finestra-chiudi:focus-visible { outline: 2px solid var(--t-primario, #2563eb); }
.t-finestra-contenuto { padding: 20px; }
.t-finestra-overlay[data-lato="destra"] { justify-content: flex-end; align-items: stretch; padding: 0; }
.t-finestra-overlay[data-lato="sinistra"] { justify-content: flex-start; align-items: stretch; padding: 0; }
.t-finestra-overlay[data-lato="destra"] .t-finestra, .t-finestra-overlay[data-lato="sinistra"] .t-finestra {
  height: 100vh; max-height: 100vh; border-radius: 0; border-top: 0; border-bottom: 0;
}
.t-finestra-overlay[data-lato="destra"] .t-finestra { border-right: 0; }
.t-finestra-overlay[data-lato="sinistra"] .t-finestra { border-left: 0; }
.t-interruttore { width: 42px; height: 24px; border-radius: 999px; border: 0; padding: 2px; background: var(--t-bordo, #cbd5e1); cursor: pointer; position: relative; transition: background 140ms ease; flex: none; }
.t-interruttore::after { content: ""; display: block; width: 20px; height: 20px; border-radius: 999px; background: #fff; box-shadow: 0 1px 3px rgba(0,0,0,.25); transition: transform 140ms ease; }
.t-interruttore[data-attivo="true"] { background: var(--t-primario, #2563eb); }
.t-interruttore[data-attivo="true"]::after { transform: translateX(18px); }
.t-interruttore:focus-visible { outline: 2px solid var(--t-primario, #2563eb); outline-offset: 2px; }
.t-tabella-dati table { width: 100%; border-collapse: collapse; }
.t-tabella-dati th, .t-tabella-dati td { text-align: left; padding: 0.6rem 0.75rem; border-bottom: 1px solid var(--t-bordo, #e2e8f0); }
.t-tabella-dati th { font-size: 12px; text-transform: uppercase; letter-spacing: .05em; color: var(--t-tenue, #64748b); }
.t-tabella-dati tbody tr:hover td { background: color-mix(in srgb, var(--t-primario, #2563eb) 6%, transparent); }
.t-caricamento, .t-stato-vuoto { padding: 28px 16px; text-align: center; color: var(--t-tenue, #64748b); font-size: 13px; }
.t-iniziale { display: inline-flex; width: 34px; height: 34px; border-radius: 999px; align-items: center; justify-content: center; background: var(--t-primario, #2563eb); color: var(--t-primario-testo, #fff); font-weight: 700; }
"""

def proprieta_valida(nome: str) -> bool:
    return nome in PROPRIETA

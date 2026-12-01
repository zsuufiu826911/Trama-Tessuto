"""Generatore di codice di Tessuto.

Trasforma l'IR in un pacchetto eseguibile nel browser:

* `app.js` — runtime Tessuto incorporato, fabbriche dei componenti, serbatoi e avvio;
* `app.css` — foglio di base, temi e stili con ambito;
* `index.html` — guscio minimo generato dal compilatore (non scritto dall'applicazione);
* `manifest.json` — metadati, mappa delle fonti e versione dell'IR.

Nessun file generato contiene codice applicativo scritto a mano: tutto deriva dall'IR.
"""

from __future__ import annotations

import hashlib
import json
import os
import re
from dataclasses import dataclass, field
from typing import Any, Optional

from . import VERSIONE_IR, VERSIONE
from .diagnostica import errore
from .stile import genera_css_base

#: Percorso del runtime incluso nel bundle.
RUNTIME_FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "runtime", "tessuto_runtime.js")


def _leggi_runtime() -> str:
    with open(RUNTIME_FILE, encoding="utf-8") as file:
        return file.read()


def _hash(testo: str) -> str:
    return hashlib.sha1(testo.encode("utf-8")).hexdigest()[:10]


def _json(valore: Any) -> str:
    return json.dumps(valore, ensure_ascii=False, separators=(",", ":"))


def _ident(nome: str) -> str:
    """Identificatore JavaScript per un nome Tessuto, senza perdere la chiave originale."""
    return nome


@dataclass
class Pacchetto:
    cartella: str
    file: list[str] = field(default_factory=list)
    dimensione: int = 0
    componenti: int = 0
    avvisi: list[str] = field(default_factory=list)


class Generatore:
    """Genera JavaScript, CSS e HTML dall'IR."""

    def __init__(self, ir: dict[str, Any], cartella: str, *, sviluppo: bool = False) -> None:
        self.ir = ir
        self.cartella = os.path.abspath(cartella)
        self.sviluppo = sviluppo
        self.contatore_locali = 0
        self.righe: list[str] = []
        self.mappa_fonti: dict[str, Any] = {}

    # ------------------------------------------------------------------ utilità
    def _nuovo_locale(self) -> str:
        self.contatore_locali += 1
        return f"__v{self.contatore_locali}"

    def _js_stringa(self, testo: str) -> str:
        return json.dumps(testo, ensure_ascii=False)

    def _testo_interpolato(self, parti: list[Any], ambiente: dict[str, str], asincrono: bool) -> str:
        pezzi: list[str] = []
        for parte in parti:
            if isinstance(parte, str):
                pezzi.append(self._js_stringa(parte))
            else:
                pezzi.append(f"C.testo({self.espressione(parte, ambiente, asincrono)})")
        if not pezzi:
            return '""'
        if len(pezzi) == 1:
            return pezzi[0]
        return "(" + " + ".join(pezzi) + ")"

    # ------------------------------------------------------------------ espressioni
    def espressione(self, ir: dict[str, Any], ambiente: dict[str, str], asincrono: bool) -> str:
        tipo = ir.get("t")
        if tipo == "lit":
            valore = ir.get("v")
            if hasattr(valore, "a_python"):
                valore = valore.a_python()
            if hasattr(valore, "isoformat"):
                valore = valore.isoformat()
            if isinstance(valore, float):
                return repr(valore)
            if valore is None:
                return "null"
            if isinstance(valore, bool):
                return "true" if valore else "false"
            return _json(valore)
        if tipo == "testo":
            return self._testo_interpolato(ir["parti"], ambiente, asincrono)
        if tipo == "rif":
            k = ir["k"]
            n = ir.get("n", "")
            if k == "locale":
                if n not in ambiente:
                    raise errore("TS-0801", f"Variabile locale non risolta nel generatore: {n}")
                return ambiente[n]
            if k == "proprieta":
                return f"__p[{_json(n)}]()"
            if k == "stato":
                return f"__s[{_json(n)}]()"
            if k == "derivato":
                return f"__c[{_json(n)}]()"
            if k == "azione":
                return f"__azioni[{_json(n)}]"
            if k == "serbatoio":
                return f'C.s[{_json(n)}]'
            if k == "evento":
                return "__evento"
            if k == "rotta":
                return "C.rotta()"
            if k == "ponte":
                return f'C.api[{_json(n)}]'
            if k == "modulo_funzioni":
                return f'C.f[{_json(n)}]'
            if k == "funzione_globale":
                return f'C.g[{_json(n)}]'
            raise errore("TS-0801", f"Riferimento IR sconosciuto: {k}")
        if tipo == "campo_serbatoio":
            return f'C.s[{_json(ir["serbatoio"])}][{_json(ir["n"])}]()'
        if tipo == "azione_serbatoio":
            return f'C.s[{_json(ir["serbatoio"])}].azioni[{_json(ir["n"])}]'
        if tipo == "riferimento_contratto":
            return f'C.api[{_json(ir["ns"])}]'
        if tipo == "riferimento_funzione":
            return f'C.f[{_json(ir["mod"])}][{_json(ir["n"])}]'
        if tipo == "acc":
            return f'C.campo({self.espressione(ir["o"], ambiente, asincrono)}, {_json(ir["n"])}, {"true" if ir.get("facoltativo") else "false"})'
        if tipo == "ind":
            return f'C.indice({self.espressione(ir["o"], ambiente, asincrono)}, {self.espressione(ir["i"], ambiente, asincrono)})'
        if tipo == "lunghezza":
            return f'C.lunghezza({self.espressione(ir["v"], ambiente, asincrono)})'
        if tipo == "bin":
            return self._binaria(ir, ambiente, asincrono)
        if tipo == "un":
            v = self.espressione(ir["v"], ambiente, asincrono)
            if ir["op"] == "non":
                return f"(!C.vero({v}))"
            if ir["op"] in ("-", "−"):
                return f"(-C.numero({v}))"
            return f"C.numero({v})"
        if tipo == "lista":
            return "[" + ", ".join(self.espressione(e, ambiente, asincrono) for e in ir["e"]) + "]"
        if tipo == "record":
            return "{" + ", ".join(f"{_json(k)}: {self.espressione(v, ambiente, asincrono)}" for k, v in ir["v"].items()) + "}"
        if tipo == "mappa":
            coppie = ", ".join(
                f"[{self.espressione(k, ambiente, asincrono)}, {self.espressione(v, ambiente, asincrono)}]"
                for k, v in ir["v"]
            )
            return f"C.mappa([{coppie}])"
        if tipo == "lambda":
            parametri = ", ".join(_ident(p) for p in ir["p"])
            sotto = dict(ambiente)
            for p in ir["p"]:
                sotto[p] = p
            return f"(({parametri}) => ({self.espressione(ir['v'], sotto, asincrono)}))"
        if tipo == "sel":
            return (
                f"(C.vero({self.espressione(ir['c'], ambiente, asincrono)}) ? "
                f"{self.espressione(ir['a'], ambiente, asincrono)} : "
                f"{self.espressione(ir['b'], ambiente, asincrono)})"
            )
        if tipo == "funzione":
            argomenti = ", ".join(self.espressione(a["v"], ambiente, asincrono) for a in ir["args"])
            chiamata = f'C.f[{_json(ir["mod"])}][{_json(ir["n"])}]({argomenti})'
            if ir["mod"] == "ponte":
                if not asincrono:
                    raise errore("TS-0801", "Chiamata al ponte in un'espressione sincrona.")
                return "await " + chiamata
            return chiamata
        if tipo == "funzione_globale":
            argomenti = ", ".join(self.espressione(a["v"], ambiente, asincrono) for a in ir["args"])
            return f'C.g[{_json(ir["n"])}]({argomenti})'
        if tipo == "ponte":
            if not asincrono:
                raise errore("TS-0801", "Chiamata al ponte in un'espressione sincrona durante la generazione.")
            posizionali = []
            nominati = {}
            for argomento in ir["args"]:
                if argomento.get("n"):
                    nominati[argomento["n"]] = self.espressione(argomento["v"], ambiente, asincrono)
                else:
                    posizionali.append(self.espressione(argomento["v"], ambiente, asincrono))
            oggetto = "{" + f"p:[{', '.join(posizionali)}], n:{{" + ", ".join(
                f"{_json(k)}: {v}" for k, v in nominati.items()
            ) + "}}"
            return f'await C.ponte({_json(ir["ns"])}, {_json(ir["n"])}, {oggetto})'
        if tipo == "azione":
            argomenti = [self.espressione(a["v"], ambiente, asincrono) for a in ir["args"]]
            evento = "{" + f"valore: {argomenti[0] if argomenti else 'null'}" + "}"
            return f'await __azioni[{_json(ir["n"])}]({evento})'
        if tipo == "azione_serbatoio":
            argomenti = [self.espressione(a["v"], ambiente, asincrono) for a in ir.get("args", [])]
            evento = "{" + f"valore: {argomenti[0] if argomenti else 'null'}" + "}"
            return f'await C.s[{_json(ir["serbatoio"])}].azioni[{_json(ir["n"])}]({evento})'
        raise errore("TS-0801", f"Espressione IR non supportata: {tipo}")

    def _binaria(self, ir: dict[str, Any], ambiente: dict[str, str], asincrono: bool) -> str:
        op = ir["op"]
        a = self.espressione(ir["s"], ambiente, asincrono)
        b = self.espressione(ir["d"], ambiente, asincrono)
        if op == "e":
            return f"({a} && {b})"
        if op == "o":
            return f"({a} || {b})"
        if op == "??":
            return f"({a} ?? {b})"
        if op == "+":
            return f"C.somma({a}, {b})"
        if op == "·":
            return f"(C.testo({a}) + C.testo({b}))"
        if op in ("-", "−"):
            return f"(C.numero({a}) - C.numero({b}))"
        if op in ("*", "×"):
            return f"(C.numero({a}) * C.numero({b}))"
        if op in ("/", "÷"):
            return f"(C.numero({a}) / C.numero({b}))"
        if op == "//":
            return f"Math.floor(C.numero({a}) / C.numero({b}))"
        if op == "%":
            return f"(C.numero({a}) % C.numero({b}))"
        if op == "^":
            return f"Math.pow(C.numero({a}), C.numero({b}))"
        if op in ("=", "=="):
            return f"C.uguale({a}, {b})"
        if op in ("≠", "!=", "<>"):
            return f"(!C.uguale({a}, {b}))"
        if op in ("<", "<=", "≤", ">", ">=", "≥"):
            segno = {"<": "< 0", "<=": "<= 0", "≤": "<= 0", ">": "> 0", ">=": ">= 0", "≥": ">= 0"}[op]
            return f"(C.confronta({a}, {b}) {segno})"
        if op == "in":
            return f"C.contiene({b}, {a})"
        raise errore("TS-0801", f"Operatore IR non supportato: {op}")

    # ------------------------------------------------------------------ istruzioni
    def istruzioni(self, lista: list[dict[str, Any]], ambiente: dict[str, str], rientro: int) -> list[str]:
        righe: list[str] = []
        for istruzione in lista:
            righe.extend(self.istruzione(istruzione, ambiente, rientro))
        return righe

    def _spazi(self, rientro: int) -> str:
        return "  " * rientro

    def istruzione(self, ir: dict[str, Any], ambiente: dict[str, str], rientro: int) -> list[str]:
        pad = self._spazi(rientro)
        tipo = ir["t"]
        if tipo == "locale":
            js_nome = self._nuovo_locale()
            ambiente[ir["n"]] = js_nome
            return [f"{pad}let {js_nome} = {self.espressione(ir['v'], ambiente, True)};"]
        if tipo == "aggiorna":
            valore = self.espressione(ir["v"], ambiente, True)
            if ir["k"] == "locale":
                js_nome = ambiente.get(ir["n"])
                if js_nome is None:
                    raise errore("TS-0801", f"Variabile locale non risolta: {ir['n']}")
                return [f"{pad}{js_nome} = {valore};"]
            if ir["k"] == "stato":
                return [f"{pad}__s[{_json(ir['n'])}].set({valore});"]
            if ir["k"] == "serbatoio":
                return [f"{pad}C.s[{_json(ir['serbatoio'])}][{_json(ir['n'])}].set({valore});"]
        if tipo == "se":
            righe = [f"{pad}if (C.vero({self.espressione(ir['c'], ambiente, True)})) {{"]
            righe.extend(self.istruzioni(ir["corpo"], ambiente, rientro + 1))
            if ir.get("altrimenti"):
                righe.append(f"{pad}}} else {{")
                righe.extend(self.istruzioni(ir["altrimenti"], ambiente, rientro + 1))
            righe.append(f"{pad}}}")
            return righe
        if tipo == "per":
            js_iter = self._nuovo_locale()
            js_item = self._nuovo_locale()
            sotto = dict(ambiente)
            sotto[ir["n"]] = js_item
            righe = [f"{pad}for (const {js_item} of C.iterabile({self.espressione(ir['iter'], ambiente, True)})) {{"]
            righe.extend(self.istruzioni(ir["corpo"], sotto, rientro + 1))
            righe.append(f"{pad}}}")
            return righe
        if tipo == "ripeti":
            js_i = self._nuovo_locale()
            righe = [f"{pad}for (let {js_i} = 0; {js_i} < C.numero({self.espressione(ir['n'], ambiente, True)}); {js_i}++) {{"]
            righe.extend(self.istruzioni(ir["corpo"], ambiente, rientro + 1))
            righe.append(f"{pad}}}")
            return righe
        if tipo == "mentre":
            righe = [f"{pad}while (C.vero({self.espressione(ir['c'], ambiente, True)})) {{"]
            righe.extend(self.istruzioni(ir["corpo"], ambiente, rientro + 1))
            righe.append(f"{pad}}}")
            return righe
        if tipo == "scegli":
            js_val = self._nuovo_locale()
            righe = [f"{pad}const {js_val} = {self.espressione(ir['v'], ambiente, True)};"]
            for indice, ramo in enumerate(ir["rami"]):
                condizioni = " || ".join(
                    f"C.uguale({js_val}, {self.espressione(v, ambiente, True)})" for v in ramo["valori"]
                )
                parola = "if" if indice == 0 else "} else if"
                righe.append(f"{pad}{parola} ({condizioni}) {{")
                righe.extend(self.istruzioni(ramo["corpo"], ambiente, rientro + 1))
            if ir.get("altrimenti"):
                righe.append(f"{pad}}} else {{")
                righe.extend(self.istruzioni(ir["altrimenti"], ambiente, rientro + 1))
            righe.append(f"{pad}}}")
            return righe
        if tipo == "prova":
            righe = [f"{pad}try {{"]
            righe.extend(self.istruzioni(ir["corpo"], ambiente, rientro + 1))
            righe.append(f"{pad}}} catch (__causa) {{")
            js_errore = self._nuovo_locale()
            sotto = dict(ambiente)
            sotto[ir["errore"]] = js_errore
            righe.append(f"{pad}  const {js_errore} = C.errore(__causa);")
            righe.extend(self.istruzioni(ir["riprendi"], sotto, rientro + 1))
            if ir.get("finalmente"):
                righe.append(f"{pad}}} finally {{")
                righe.extend(self.istruzioni(ir["finalmente"], ambiente, rientro + 1))
            righe.append(f"{pad}}}")
            return righe
        if tipo == "lancia":
            return [f"{pad}C.lancia({self.espressione(ir['v'], ambiente, True)});"]
        if tipo == "emetti":
            valore = self.espressione(ir["v"], ambiente, True) if ir.get("v") else "null"
            return [f"{pad}C.emetti({_json(ir['n'])}, {valore});"]
        if tipo == "naviga":
            return [f"{pad}C.naviga({self.espressione(ir['v'], ambiente, True)});"]
        if tipo == "restituisci":
            return [f"{pad}return {self.espressione(ir['v'], ambiente, True) if ir.get('v') else 'null'};"]
        if tipo == "ferma":
            return [f"{pad}break;"]
        if tipo == "continua":
            return [f"{pad}continue;"]
        if tipo == "espr":
            espressione = ir["v"]
            if espressione.get("t") == "rif" and espressione.get("k") == "azione":
                return [f"{pad}await __azioni[{_json(espressione['n'])}]({{}});"]
            if espressione.get("t") == "azione_serbatoio" and not espressione.get("args"):
                return [
                    f"{pad}await C.s[{_json(espressione['serbatoio'])}].azioni[{_json(espressione['n'])}]({{}});"
                ]
            return [f"{pad}{self.espressione(espressione, ambiente, True)};"]
        raise errore("TS-0801", f"Istruzione IR non supportata: {tipo}")

    # ------------------------------------------------------------------ interfaccia
    def interfaccia(self, ir: dict[str, Any], ambiente: dict[str, str]) -> str:
        tipo = ir["t"]
        if tipo == "testo":
            return self._testo_interpolato(ir["parti"], ambiente, False)
        if tipo == "se":
            return (
                f"C.se(() => {self.espressione(ir['c'], ambiente, False)}, "
                f"() => [{', '.join(self.interfaccia(v, ambiente) for v in ir['corpo'])}], "
                f"() => [{', '.join(self.interfaccia(v, ambiente) for v in ir['altrimenti'])}])"
            )
        if tipo == "per":
            js_iter = self._nuovo_locale()
            js_item = self._nuovo_locale()
            sotto = dict(ambiente)
            sotto[ir["n"]] = js_item
            chiave = "null"
            if ir.get("chiave"):
                chiave = f"({js_item}) => {self.espressione(ir['chiave'], sotto, False)}"
            corpo = ", ".join(self.interfaccia(v, sotto) for v in ir["corpo"])
            vuoto = ", ".join(self.interfaccia(v, ambiente) for v in ir["vuoto"])
            return (
                f"C.per(() => {self.espressione(ir['iter'], ambiente, False)}, {chiave}, "
                f"({js_item}) => [{corpo}], () => [{vuoto}])"
            )
        if tipo == "scegli":
            js_val = self._nuovo_locale()
            casi = []
            for caso in ir["casi"]:
                valori = ", ".join(self.espressione(v, ambiente, False) for v in caso["valori"])
                corpo = ", ".join(self.interfaccia(v, ambiente) for v in caso["corpo"])
                casi.append(f"{{ valori: [{valori}], corpo: () => [{corpo}] }}")
            altrimenti = ", ".join(self.interfaccia(v, ambiente) for v in ir["altrimenti"])
            return (
                f"C.scegli(() => {self.espressione(ir['v'], ambiente, False)}, "
                f"[{', '.join(casi)}], () => [{altrimenti}])"
            )
        if tipo == "slot":
            fallback = ", ".join(self.interfaccia(v, ambiente) for v in ir["fallback"])
            return f'C.slot({_json(ir["nome"])}, () => [{fallback}])'
        if tipo == "dinamico":
            nome = self.espressione(ir["nome"], ambiente, False)
            dati = self.espressione(ir["dati"], ambiente, False) if ir.get("dati") else "({})"
            return f"C.dinamico(() => {nome}, () => ({dati}))"
        if tipo == "el":
            return self._elemento(ir, ambiente)
        if tipo == "comp":
            return self._componente(ir, ambiente)
        raise errore("TS-0801", f"Nodo di interfaccia IR non supportato: {tipo}")

    def _props_oggetto(self, ir: dict[str, Any], ambiente: dict[str, str]) -> tuple[str, dict[str, str]]:
        voci: list[str] = []
        if ir.get("radice"):
            voci.append("radice: true")
        if ir.get("classe"):
            voci.append(f"classe: () => ({self.espressione(ir['classe'], ambiente, False)})")
        if ir.get("stile"):
            stile = []
            for voce in ir["stile"]:
                stile.append(
                    f"{_json(voce['css'])}: () => C.css({_json(voce['css'])}, "
                    f"{self.espressione(voce['v'], ambiente, False)}, {_json(voce['categoria'])})"
                )
            voci.append("stile: {" + ", ".join(stile) + "}")
        props = []
        for prop in ir.get("props", []):
            props.append(f"{_json(prop['n'])}: () => ({self.espressione(prop['v'], ambiente, False)})")
        if props:
            voci.append("props: {" + ", ".join(props) + "}")
        eventi = []
        for evento in ir.get("eventi", []):
            if evento.get("componente"):
                eventi.append(
                    f"{_json(evento['n'])}: (valore) => __azioni[{_json(evento['azione'])}](C.eventoComponente(valore))"
                )
            else:
                eventi.append(f"{_json(evento['n'])}: __azioni[{_json(evento['azione'])}]")
        if eventi:
            voci.append("eventi: {" + ", ".join(eventi) + "}")
        if ir.get("modello"):
            m = ir["modello"]
            if m["k"] == "stato":
                voci.append(f"modello: __s[{_json(m['n'])}]")
            else:
                voci.append(f"modello: C.s[{_json(m['serbatoio'])}][{_json(m['n'])}]")
        if ir.get("contenuto"):
            voci.append(f"contenuto: () => ({self.espressione(ir['contenuto'], ambiente, False)})")
        return "{" + ", ".join(voci) + "}", ambiente

    def _elemento(self, ir: dict[str, Any], ambiente: dict[str, str]) -> str:
        opzioni, _ = self._props_oggetto(ir, ambiente)
        figli = ", ".join(self.interfaccia(v, ambiente) for v in ir.get("figli", []))
        return f'C.el({_json(ir["nome"])}, __scope, {opzioni}, [{figli}])'

    def _componente(self, ir: dict[str, Any], ambiente: dict[str, str]) -> str:
        props = ", ".join(
            f"{_json(nome)}: () => ({self.espressione(valore, ambiente, False)})"
            for nome, valore in ir.get("props", {}).items()
        )
        slot = []
        for nome, voci in ir.get("slot", {}).items():
            corpo = ", ".join(self.interfaccia(v, ambiente) for v in voci)
            slot.append(f"{_json(nome)}: () => [{corpo}]")
        eventi = []
        for nome, azione in ir.get("eventi", {}).items():
            eventi.append(
                f"{_json(nome)}: (valore) => __azioni[{_json(azione)}](C.eventoComponente(valore))"
            )
        classe = "null"
        if ir.get("classe"):
            classe = f"() => ({self.espressione(ir['classe'], ambiente, False)})"
        return (
            f'C.comp(FABBRICHE[{_json(ir["chiave"])}], {{{props}}}, {{{", ".join(slot)}}}, '
            f'{{{", ".join(eventi)}}}, {classe}, {_json(ir.get("nome", ""))})'
        )

    # ------------------------------------------------------------------ componenti
    def componente(self, chiave: str, ir: dict[str, Any]) -> list[str]:
        nome_js = "F_" + _hash(chiave)
        righe = [f"function {nome_js}(C, props, slots, eventi) {{"]
        righe.append("  const __scope = " + _json(ir["scope"]) + ";")
        righe.append("  const __s = {};")
        righe.append("  const __c = {};")
        righe.append("  const __azioni = {};")
        if ir.get("proprieta"):
            predefiniti = []
            for prop in ir["proprieta"]:
                if prop.get("default") is not None:
                    predefiniti.append(f"{_json(prop['nome'])}: () => ({self.espressione(prop['default'], {}, False)})")
            righe.append("  const __p = C.props(props, {" + ", ".join(predefiniti) + "});")
        else:
            righe.append("  const __p = C.props(props, {});")
        for stato in ir.get("stato", []):
            righe.append(
                f"  __s[{_json(stato['nome'])}] = C.stato("
                f"{self.espressione(stato['v'], {}, False)}, {_json(stato['nome'])});"
            )
        for derivato in ir.get("derivati", []):
            righe.append(
                f"  __c[{_json(derivato['nome'])}] = C.derivato(() => ({self.espressione(derivato['v'], {}, False)}));"
            )
        for azione in ir.get("azioni", []):
            righe.append(f"  __azioni[{_json(azione['nome'])}] = async function (__evento = {{}}) {{")
            righe.append("    try {")
            righe.extend(self.istruzioni(azione["corpo"], {}, 3))
            righe.append("    } catch (__causa) {")
            fonte = azione.get("fonte") or {}
            righe.append(
                f"      throw C.fonteErrore(__causa, {_json(fonte)});"
            )
            righe.append("    }")
            righe.append("  };")
        if ir.get("nascita"):
            righe.append("  C.nascita(async function () {")
            righe.extend(self.istruzioni(ir["nascita"], {}, 2))
            righe.append("  });")
        if ir.get("morte"):
            righe.append("  C.morte(function () {")
            righe.extend(self.istruzioni(ir["morte"], {}, 2))
            righe.append("  });")
        righe.append("  const __vista = () => [")
        for voce in ir.get("tessuto", []):
            righe.append("    " + self.interfaccia(voce, {}) + ",")
        righe.append("  ];")
        righe.append("  __vista.scope = __scope;")
        righe.append(f"  __vista.fonte = {_json({'file': ir.get('file', ''), 'componente': ir.get('nome', '')})};")
        righe.append("  return __vista;")
        righe.append("}")
        self.mappa_fonti[chiave] = {"funzione": nome_js, "file": ir.get("file", ""), "componente": ir.get("nome", "")}
        return righe

    def serbatoio(self, nome: str, ir: dict[str, Any]) -> list[str]:
        nome_js = "S_" + _hash(nome)
        righe = [f"function {nome_js}(C) {{", "  const __s = {};", "  const __c = {};", "  const __azioni = {};"]
        for stato in ir.get("stato", []):
            righe.append(
                f"  __s[{_json(stato['nome'])}] = C.stato("
                f"{self.espressione(stato['v'], {}, False)}, {_json(stato['nome'])});"
            )
        for derivato in ir.get("derivati", []):
            righe.append(
                f"  __c[{_json(derivato['nome'])}] = C.derivato(() => ({self.espressione(derivato['v'], {}, False)}));"
            )
        for azione in ir.get("azioni", []):
            righe.append(f"  __azioni[{_json(azione['nome'])}] = async function (__evento = {{}}) {{")
            righe.append("    try {")
            righe.extend(self.istruzioni(azione["corpo"], {}, 3))
            righe.append("    } catch (__causa) {")
            fonte = azione.get("fonte") or {}
            righe.append(
                f"      throw C.fonteErrore(__causa, {_json(fonte)});"
            )
            righe.append("    }")
            righe.append("  };")
        righe.append("  return { stato: __s, derivati: __c, azioni: __azioni };")
        righe.append("}")
        return righe

    # ------------------------------------------------------------------ pacchetto
    def genera(self) -> Pacchetto:
        os.makedirs(self.cartella, exist_ok=True)
        componenti = self.ir.get("componenti", {})
        # fabbriche
        righe_fabbriche: list[str] = ["const FABBRICHE = {};"]
        mappa_nomi: dict[str, str] = dict(self.ir.get("nomi_componenti", {}))
        for chiave, ir in componenti.items():
            righe_fabbriche.append(f"FABBRICHE[{_json(chiave)}] = {('F_' + _hash(chiave))};")
        righe_componenti: list[str] = []
        for chiave, ir in componenti.items():
            righe_componenti.extend(self.componente(chiave, ir))
            righe_componenti.append("")
        righe_store: list[str] = []
        for nome, ir in self.ir.get("serbatoi", {}).items():
            righe_store.extend(self.serbatoio(nome, ir))
            righe_store.append("")

        # CSS
        css = [genera_css_base()]
        for css_tema in self.ir.get("temi", {}).values():
            css.append(css_tema)
        for ir in componenti.values():
            if ir.get("css"):
                css.append(ir["css"])
        css_testo = "\n\n".join(css) + "\n"

        # applicazione e guardie
        app = dict(self.ir.get("app", {}))
        guardie: list[str] = []
        for indice, rotta in enumerate(app.get("percorsi", [])):
            guardia = rotta.pop("guardia", None)
            if guardia is not None:
                guardie.append(
                    f"ROTTE_GUARDIE[{indice}] = (C) => {self.espressione(guardia, {}, False)};"
                )
        app.setdefault("percorsi", [])
        pacchetto = {
            "versione_ir": VERSIONE_IR,
            "versione_tessuto": VERSIONE,
            "app": app,
            "contratti": self.ir.get("contratti", {}),
            "serbatoi": self.ir.get("serbatoi", {}),
            "nomi_componenti": mappa_nomi,
            "fabbricheNomi": mappa_nomi,
            "file": self.ir.get("file", []),
        }

        corpo_js: list[str] = []
        corpo_js.append(_leggi_runtime())
        corpo_js.append("")
        corpo_js.append("(function () {")
        corpo_js.append('"use strict";')
        corpo_js.append("const FABBRICHE_STORE = {};")
        corpo_js.append("const ROTTE_GUARDIE = {};")
        corpo_js.extend(righe_fabbriche)
        corpo_js.append("")
        corpo_js.extend(righe_store)
        corpo_js.extend(righe_componenti)
        corpo_js.extend(guardie)
        for nome, ir in self.ir.get("serbatoi", {}).items():
            corpo_js.append(f'FABBRICHE_STORE[{_json(nome)}] = S_{_hash(nome)};')
        corpo_js.append("const PACCHETTO = " + _json(pacchetto) + ";")
        corpo_js.append("for (const indice of Object.keys(ROTTE_GUARDIE)) {")
        corpo_js.append("  if (PACCHETTO.app.percorsi[indice]) PACCHETTO.app.percorsi[indice].guardia = ROTTE_GUARDIE[indice];")
        corpo_js.append("}")
        corpo_js.append("PACCHETTO.fabbriche = FABBRICHE;")
        corpo_js.append("PACCHETTO.fabbricheStore = FABBRICHE_STORE;")
        corpo_js.append("window.TessutoRuntime.avvia(PACCHETTO);")
        corpo_js.append("})();")
        js = "\n".join(corpo_js) + "\n"

        # HTML
        titolo = app.get("titolo") or "Trama Tessuto"
        html = f"""<!DOCTYPE html>
<html lang="it" data-tema="{_html_attr(app.get('tema', 'chiaro'))}">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <meta name="generator" content="Trama Tessuto {VERSIONE}">
  <title>{_html(titolo)}</title>
  <link rel="stylesheet" href="app.css">
  {'<script>window.__TESSUTO_DEV__ = true; window.__TESSUTO_IR__ = ' + str(VERSIONE_IR) + ';</script>' if self.sviluppo else ''}
</head>
<body>
  <div id="tessuto-app" role="application"></div>
  <noscript>Questa applicazione richiede JavaScript per il runtime Tessuto.</noscript>
  <script src="app.js"></script>
</body>
</html>
"""
        manifest = {
            "nome": app.get("nome", "applicazione"),
            "titolo": titolo,
            "versione_tessuto": VERSIONE,
            "versione_ir": VERSIONE_IR,
            "tema": app.get("tema", "chiaro"),
            "componenti": len(componenti),
            "pagine": len([c for c in componenti.values() if c.get("pagina")]),
            "percorsi": [r.get("percorso") for r in app.get("percorsi", [])],
            "file_sorgenti": self.ir.get("file", []),
            "mappa_fonti": self.mappa_fonti,
            "sviluppo": self.sviluppo,
        }
        self._scrivi("app.js", js)
        self._scrivi("app.css", css_testo)
        self._scrivi("index.html", html)
        self._scrivi("manifest.json", json.dumps(manifest, ensure_ascii=False, indent=2) + "\n")
        dimensione = sum(os.path.getsize(os.path.join(self.cartella, f)) for f in os.listdir(self.cartella))
        return Pacchetto(
            cartella=self.cartella,
            file=sorted(os.listdir(self.cartella)),
            dimensione=dimensione,
            componenti=len(componenti),
        )

    def _scrivi(self, nome: str, contenuto: str) -> None:
        percorso = os.path.join(self.cartella, nome)
        with open(percorso, "w", encoding="utf-8") as file:
            file.write(contenuto)


def _html(testo: str) -> str:
    import html as modulo

    return modulo.escape(testo)


def _html_attr(testo: str) -> str:
    import html as modulo

    return modulo.escape(testo, quote=True)


def genera_pacchetto(ir: dict[str, Any], cartella: str, *, sviluppo: bool = False) -> Pacchetto:
    return Generatore(ir, cartella, sviluppo=sviluppo).genera()

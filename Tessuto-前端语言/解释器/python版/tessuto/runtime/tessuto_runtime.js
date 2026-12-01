/* =====================================================================
 * Trama Tessuto — runtime browser
 *
 * Questo file è infrastruttura del linguaggio, non codice applicativo.
 * Realizza: segnali e derivati reattivi, montaggio DOM, componenti,
 * aggiornamenti locali, eventi, router, ponte HTTP e grafici SVG.
 *
 * Non dipende da framework, Node, npm o Vite. È incluso nel bundle dal
 * compilatore e non richiede alcun passo di build nel browser.
 * ===================================================================== */
(function (global) {
  "use strict";

  const VERSIONE_IR = 1;

  // =================================================================== utilità
  const èOggetto = (v) => v !== null && typeof v === "object";
  const èMappa = (v) => èOggetto(v) && !Array.isArray(v) && !(v instanceof Node);
  const vero = (v) => v === true || v === 1 || (typeof v === "string" && v !== "" && v !== "falso");
  const testo = (v) => {
    if (v === null || v === undefined) return "";
    if (typeof v === "boolean") return v ? "vero" : "falso";
    if (typeof v === "number") return Number.isInteger(v) ? String(v) : String(v).replace(".", ",");
    if (Array.isArray(v)) return "[" + v.map(testo).join("; ") + "]";
    if (èMappa(v)) return "{" + Object.keys(v).map((k) => k + ": " + testo(v[k])).join("; ") + "}";
    return String(v);
  };
  const numero = (v) => {
    if (typeof v === "number") return v;
    if (v === null || v === undefined || v === "") return 0;
    const n = Number(String(v).replace(",", "."));
    return Number.isNaN(n) ? 0 : n;
  };
  const arrotonda = (n, cifre) => {
    const f = Math.pow(10, cifre || 0);
    return Math.round((Number(n) + Number.EPSILON) * f) / f;
  };
  const formattaNumero = (n, cifre) => {
    const v = arrotonda(n, cifre == null ? 2 : cifre);
    return v.toLocaleString("it-IT", {
      minimumFractionDigits: cifre == null ? 0 : cifre,
      maximumFractionDigits: cifre == null ? 20 : cifre,
    });
  };
  const uguale = (a, b) => {
    if (a === b) return true;
    if (typeof a === "number" && typeof b === "number") return a === b;
    if (Array.isArray(a) && Array.isArray(b)) {
      if (a.length !== b.length) return false;
      return a.every((v, i) => uguale(v, b[i]));
    }
    if (èMappa(a) && èMappa(b)) {
      const ka = Object.keys(a), kb = Object.keys(b);
      if (ka.length !== kb.length) return false;
      return ka.every((k) => uguale(a[k], b[k]));
    }
    return false;
  };
  const confronta = (a, b) => {
    if (typeof a === "number" && typeof b === "number") return a < b ? -1 : a > b ? 1 : 0;
    const sa = testo(a), sb = testo(b);
    return sa < sb ? -1 : sa > sb ? 1 : 0;
  };
  const copia = (v) => {
    if (Array.isArray(v)) return v.map(copia);
    if (èMappa(v)) {
      const o = {};
      for (const k of Object.keys(v)) o[k] = copia(v[k]);
      return o;
    }
    return v;
  };
  const campo = (o, n, facoltativo) => {
    if (o === null || o === undefined) {
      if (facoltativo) return null;
      return null;
    }
    if (typeof o === "function") return null;
    if (n in Object(o)) return o[n];
    return null;
  };
  const indice = (o, i) => {
    if (o === null || o === undefined) return null;
    if (typeof o === "string" || Array.isArray(o)) return o[Number(i)] ?? null;
    if (èMappa(o)) return o[String(i)] ?? null;
    return null;
  };

  // =================================================================== segnali
  let effettoAttivo = null;
  const codaEffetti = new Set();
  let codaPianificata = false;
  let profonditaCalcolo = 0;

  function pianificaEffetto(e) {
    if (!e.attivo) return;
    codaEffetti.add(e);
    if (!codaPianificata) {
      codaPianificata = true;
      queueMicrotask(eseguiCoda);
    }
  }

  function eseguiCoda() {
    codaPianificata = false;
    const daEseguire = Array.from(codaEffetti);
    codaEffetti.clear();
    for (const e of daEseguire) {
      if (!e.attivo) continue;
      try {
        e.esegui();
      } catch (errore) {
        segnalaErrore(errore);
      }
    }
    if (codaEffetti.size) {
      codaPianificata = true;
      queueMicrotask(eseguiCoda);
    }
  }

  function creaEffetto(fn, opzioni) {
    opzioni = opzioni || {};
    const e = {
      fn,
      deps: new Set(),
      attivo: true,
      esegui() {
        if (!e.attivo) return;
        if (e.inCorso) {
          throw new ErroreRuntime(
            "TS-0501",
            "Dipendenza circolare rilevata durante il calcolo reattivo.",
            { dettaglio: "Un derivato o un effetto legge se stesso." }
          );
        }
        e.inCorso = true;
        for (const d of e.deps) d.delete(e);
        e.deps.clear();
        const precedente = effettoAttivo;
        effettoAttivo = e;
        try {
          fn();
        } finally {
          effettoAttivo = precedente;
          e.inCorso = false;
        }
      },
      smonta() {
        e.attivo = false;
        for (const d of e.deps) d.delete(e);
        e.deps.clear();
        codaEffetti.delete(e);
      },
    };
    e.esegui();
    return e;
  }

  function creaSegnale(iniziale) {
    let valore = iniziale;
    const iscritti = new Set();
    const s = function () {
      if (effettoAttivo) {
        iscritti.add(effettoAttivo);
        effettoAttivo.deps.add(iscritti);
      }
      return valore;
    };
    s.set = function (nuovo) {
      if (uguale(nuovo, valore)) return valore;
      valore = nuovo;
      for (const e of Array.from(iscritti)) pianificaEffetto(e);
      return valore;
    };
    s.peek = () => valore;
    s.iscritti = iscritti;
    return s;
  }

  function creaDerivato(fn, istanza) {
    const segnale = creaSegnale(undefined);
    const effetto = creaEffetto(() => {
      if (profonditaCalcolo > 200) {
        throw new ErroreRuntime("TS-0501", "Troppe dipendenze reattive annidate.", {});
      }
      profonditaCalcolo++;
      try {
        segnale.set(fn());
      } finally {
        profonditaCalcolo--;
      }
    });
    if (istanza) istanza.effetti.push(effetto);
    segnale.smonta = () => effetto.smonta();
    return segnale;
  }

  // =================================================================== errori
  class ErroreRuntime extends Error {
    constructor(codice, messaggio, dati) {
      super(messaggio);
      this.name = "ErroreTessuto";
      this.codice = codice || "TS-0901";
      this.dati = dati || {};
      this.file = this.dati.file || "";
      this.riga = this.dati.riga || 0;
    }
  }

  class ErrorePonte extends ErroreRuntime {
    constructor(messaggio, dati) {
      super((dati && dati.codice) || "TS-0706", messaggio, dati || {});
      this.name = "ErrorePonte";
      this.stato = (dati && dati.stato) || 0;
    }
  }

  function segnalaErrore(errore) {
    const dettaglio =
      errore instanceof ErroreRuntime
        ? { codice: errore.codice, messaggio: errore.message, file: errore.file, riga: errore.riga }
        : { codice: "TS-0901", messaggio: String((errore && errore.message) || errore) };
    console.error("[Tessuto]", dettaglio, errore);
    if (global.__TESSUTO_DEV__) mostraErroreSviluppo(dettaglio);
  }

  function mostraErroreSviluppo(dettaglio) {
    let pannello = document.getElementById("__tessuto_errore__");
    if (!pannello) {
      pannello = document.createElement("div");
      pannello.id = "__tessuto_errore__";
      pannello.setAttribute("role", "alert");
      pannello.style.cssText =
        "position:fixed;inset:auto 16px 16px 16px;z-index:99999;background:#1b1712;color:#f8e9d2;" +
        "border:1px solid #b91c1c;border-radius:12px;padding:16px 18px;font:13px/1.5 ui-monospace,monospace;" +
        "box-shadow:0 18px 40px #0008;max-height:42vh;overflow:auto";
      document.body.appendChild(pannello);
    }
    pannello.textContent =
      "Errore " + dettaglio.codice + "\n" + dettaglio.messaggio +
      (dettaglio.file ? "\n" + dettaglio.file + ":" + dettaglio.riga : "");
  }

  // =================================================================== contesto
  const TAGS = {
    testo: "span", riquadro: "div", riga: "div", colonna: "div", griglia: "div",
    area: "div", scorrimento: "div", gruppo: "div", immagine: "img", icona: "svg",
    separatore: "hr", bottone: "button", collegamento: "a", ingresso: "input",
    area_testo: "textarea", selezione: "select", opzione: "option", casella: "input",
    allegato: "input", radio: "input",
    interruttore: "button", modulo: "form", grafico: "svg", tabella: "div",
    progresso: "div", valutazione: "span", finestra: "div",
  };
  const EVENTI_DOM = new Set([
    "premuto", "doppio_premuto", "cambiato", "inviato", "selezionato", "entrato", "uscito",
    "premuto_tasto", "scorso", "trascinato", "trascinato_su", "lasciato", "fuoco",
    "perso_fuoco", "caricato", "errore_caricamento", "chiudi",
  ]);

  function creaContesto(istanza) {
    const C = {};
    C.istanza = istanza;
    C.stato = (iniziale, nome) => {
      const segnale = creaSegnale(iniziale);
      const chiave = nome === undefined ? "@" + istanza.stati.length : String(nome);
      istanza.stati.push([chiave, segnale]);
      return segnale;
    };
    C.derivato = (fn) => creaDerivato(fn, istanza);
    C.effetto = (fn) => {
      const e = creaEffetto(fn);
      istanza.effetti.push(e);
      return e;
    };
    C.nascita = (fn) => istanza.nascita.push(fn);
    C.morte = (fn) => istanza.morte.push(fn);
    C.props = (fornite, predefiniti) => {
      fornite = fornite || {};
      predefiniti = predefiniti || {};
      const risultato = {};
      for (const chiave of Object.keys(predefiniti)) {
        const fornitore = fornite[chiave];
        const predefinito = predefiniti[chiave];
        risultato[chiave] = () => (fornitore ? fornitore() : predefinito());
      }
      for (const chiave of Object.keys(fornite)) {
        if (!(chiave in risultato)) risultato[chiave] = () => fornite[chiave]();
      }
      return risultato;
    };
    C.el = (nome, scope, opzioni, figli) => ({
      k: "el", nome, scope, opzioni: opzioni || {}, figli: figli || [],
    });
    C.se = (condizione, allora, altrimenti) => ({
      k: "regione",
      render: () => (vero(condizione()) ? allora() : (altrimenti ? altrimenti() : [])),
    });
    C.per = (elenco, chiave, elemento, vuoto) => ({
      k: "lista", elenco, chiave, elemento, vuoto: vuoto || (() => []),
    });
    C.scegli = (soggetto, casi, altrimenti) => ({
      k: "regione",
      render: () => {
        const v = soggetto();
        for (const caso of casi) {
          if (caso.valori.some((x) => uguale(x, v))) return caso.corpo();
        }
        return altrimenti ? altrimenti() : [];
      },
    });
    C.slot = (nome, fallback) => ({
      k: "slot", nome: nome || "predefinito", fallback: fallback || (() => []), owner: istanza,
    });
    C.comp = (fabbrica, props, slot, eventi, classe, nome) => ({
      k: "comp", fabbrica, props: props || {}, slot: slot || {}, eventi: eventi || {},
      classe: classe || null, nome: nome || "",
    });
    C.dinamico = (nome, dati, slot) => ({
      k: "dinamico", nome, dati: dati || (() => ({})), slot: slot || {},
    });
    C.emetti = (nome, valore) => {
      const gestore = istanza.eventi[nome];
      if (typeof gestore === "function") {
        eseguiAzione(gestore, valore);
      }
    };
    C.naviga = (percorso) => naviga(testo(percorso));
    C.evento = (evento) => evento || {};
    C.eventoComponente = (valore) => {
      const evento = { valore, dato: valore };
      if (typeof File !== "undefined" && valore instanceof File) evento.file = valore;
      if (valore && valore.file instanceof File) evento.file = valore.file;
      return evento;
    };
    C.fonteErrore = (e, fonte) => {
      if (fonte && fonte.file) {
        if (e instanceof ErroreRuntime) {
          if (!e.file) {
            e.file = fonte.file;
            e.riga = fonte.riga || 0;
            e.dati = Object.assign({}, e.dati || {}, fonte);
          }
        } else if (e && typeof e === "object") {
          e.file = e.file || fonte.file;
          e.riga = e.riga || fonte.riga || 0;
        }
      }
      return e;
    };
    C.errore = (e) => {
      if (e instanceof ErroreRuntime) {
        return { messaggio: e.message, codice: e.codice, stato: e.stato || null, dati: e.dati || {} };
      }
      return { messaggio: String((e && e.message) || e), codice: "TS-0901", stato: null, dati: {} };
    };
    C.lancia = (v) => {
      if (v instanceof Error) throw v;
      if (èMappa(v) && (v.messaggio || v.codice)) {
        throw new ErroreRuntime(v.codice || "TS-0901", v.messaggio || "Errore", v);
      }
      throw new ErroreRuntime("TS-0901", testo(v), {});
    };
    C.testo = testo;
    C.numero = numero;
    C.vero = vero;
    C.uguale = uguale;
    C.confronta = confronta;
    C.campo = campo;
    C.indice = indice;
    C.mappa = (coppie) => {
      const o = {};
      for (const [k, v] of coppie) o[String(k)] = v;
      return o;
    };
    C.iterabile = (v) => {
      if (v == null) return [];
      if (Array.isArray(v)) return v;
      if (typeof v === "string") return Array.from(v);
      if (èMappa(v)) return Object.keys(v).map((k) => v[k]);
      return [];
    };
    C.contiene = (contenitore, elemento) => {
      if (Array.isArray(contenitore)) return contenitore.some((x) => uguale(x, elemento));
      if (typeof contenitore === "string") return contenitore.includes(testo(elemento));
      if (èMappa(contenitore)) return Object.prototype.hasOwnProperty.call(contenitore, testo(elemento));
      return false;
    };
    C.lunghezza = (v) => (v == null ? 0 : v.length != null ? v.length : Object.keys(v).length);
    C.somma = (a, b) => {
      if (typeof a === "string" || typeof b === "string" || a == null || b == null) return testo(a) + testo(b);
      if (Array.isArray(a) && Array.isArray(b)) return a.concat(b);
      return numero(a) + numero(b);
    };
    C.css = cssInline;
    C.s = istanza.radice.stores;
    C.rotta = () => istanza.radice.rotta();
    C.parametri = () => istanza.radice.parametri();
    C.tema = (nome) => {
      istanza.radice.tema(testo(nome));
      return null;
    };
    C.f = apiFunzioni(istanza);
    C.g = {
      testo,
      numero,
      intero: (v) => Math.trunc(numero(v)),
      decimale: numero,
      reale: numero,
      logico: vero,
      lunghezza: (v) => (v == null ? 0 : v.length != null ? v.length : Object.keys(v).length),
      vuoto: (v) => v == null || v === "" || (Array.isArray(v) && v.length === 0) ||
        (èMappa(v) && Object.keys(v).length === 0),
    };
    C.ponte = (ns, n, args) => ponte(istanza, ns, n, args);
    C.file = { carica: (percorso, file, campi) => caricaFile(istanza, percorso, file, campi) };
    return C;
  }

  function cssInline(proprieta, valore, categoria) {
    if (valore === null || valore === undefined || valore === "") return "";
    if (categoria === "griglia") {
      if (typeof valore === "number" || /^\d+$/.test(String(valore))) {
        const n = Math.max(1, parseInt(valore, 10));
        return n === 1 ? "1fr" : "repeat(" + n + ", minmax(0, 1fr))";
      }
      return testo(valore);
    }
    if (typeof valore === "number") {
      if (categoria === "numero") return String(valore);
      if (categoria === "misura" || categoria === "misure" || categoria === "bordo" || categoria === "ombra") {
        return valore + "px";
      }
      return String(valore);
    }
    return testo(valore);
  }

  // =================================================================== azioni
  async function eseguiAzione(fn, evento) {
    // Un'azione è un effetto procedurale: non deve registrare dipendenze reattive
    // dell'effetto che l'ha avviata (per esempio il montaggio di un componente in una
    // regione). Senza questa sospensione, una scrittura in «nascita» riavvierebbe la
    // regione che ha montato il componente, causando un ciclo di montaggio.
    const precedente = effettoAttivo;
    effettoAttivo = null;
    try {
      return await fn(evento || {});
    } catch (e) {
      segnalaErrore(e);
      return null;
    } finally {
      effettoAttivo = precedente;
    }
  }

  // =================================================================== montaggio
  function creaCommento(testoCommento) {
    return document.createComment(testoCommento);
  }

  function smontaNodi(registri) {
    if (!registri) return;
    for (const registro of registri) {
      try {
        registro();
      } catch (e) {
        console.error(e);
      }
    }
  }

  function montaNodo(spec, istanza, genitore, primaDi) {
    const registri = [];
    if (spec === null || spec === undefined || spec === false || spec === true) {
      return registri;
    }
    if (Array.isArray(spec)) {
      for (const s of spec) registri.push(...montaNodo(s, istanza, genitore, primaDi));
      return registri;
    }
    if (typeof spec === "string" || typeof spec === "number") {
      const nodo = document.createTextNode(String(spec));
      if (genitore) genitore.insertBefore(nodo, primaDi || null);
      registri.push(() => nodo.remove());
      return registri;
    }
    if (typeof spec === "function") {
      return montaRegione({ k: "regione", render: spec }, istanza, genitore, primaDi);
    }
    if (spec.k === "regione") return montaRegione(spec, istanza, genitore, primaDi);
    if (spec.k === "lista") return montaLista(spec, istanza, genitore, primaDi);
    if (spec.k === "el") return montaElemento(spec, istanza, genitore, primaDi, registri);
    if (spec.k === "comp") return montaComponente(spec, istanza, genitore, primaDi);
    if (spec.k === "slot") return montaSlot(spec, istanza, genitore, primaDi);
    if (spec.k === "dinamico") return montaDinamico(spec, istanza, genitore, primaDi);
    return registri;
  }

  function montaRegione(spec, istanza, genitore, primaDi) {
    const registri = [];
    const inizio = creaCommento("t-inizio");
    const fine = creaCommento("t-fine");
    if (genitore) {
      genitore.insertBefore(inizio, primaDi || null);
      genitore.insertBefore(fine, primaDi || null);
    }
    let correnti = [];
    let prima = true;
    const effetto = creaEffetto(() => {
      const nuoviRegistri = [];
      const frammento = document.createDocumentFragment();
      nuoviRegistri.push(...montaNodo(spec.render(), istanza, frammento, null));
      const nodi = Array.from(frammento.childNodes);
      if (prima) {
        prima = false;
        if (inizio.parentNode) {
          for (const nodo of nodi) inizio.parentNode.insertBefore(nodo, fine);
        }
      } else if (inizio.parentNode) {
        for (const nodo of nodi) inizio.parentNode.insertBefore(nodo, fine);
        for (const r of correnti) r();
      }
      correnti = nuoviRegistri;
    });
    istanza.effetti.push(effetto);
    registri.push(() => {
      effetto.smonta();
      smontaNodi(correnti);
      inizio.remove();
      fine.remove();
    });
    return registri;
  }

  function montaLista(spec, istanza, genitore, primaDi) {
    const registri = [];
    const inizio = creaCommento("t-lista-inizio");
    const fine = creaCommento("t-lista-fine");
    if (genitore) {
      genitore.insertBefore(inizio, primaDi || null);
      genitore.insertBefore(fine, primaDi || null);
    }
    const record = new Map();
    const effetto = creaEffetto(() => {
      const valori = spec.elenco();
      const elenco = Array.isArray(valori) ? valori : valori == null ? [] : Array.from(valori);
      if (!elenco.length) {
        for (const r of record.values()) {
          smontaNodi(r.registri);
          r.nodi.forEach((n) => n.remove());
        }
        record.clear();
        const frammento = document.createDocumentFragment();
        const regs = montaNodo(spec.vuoto(), istanza, frammento, null);
        const nodi = Array.from(frammento.childNodes);
        if (inizio.parentNode) {
          for (const nodo of nodi) inizio.parentNode.insertBefore(nodo, fine);
        }
        record.set("__vuoto__", { nodi, registri: regs, valore: null });
        return;
      }
      const vecchioVuoto = record.get("__vuoto__");
      if (vecchioVuoto) {
        smontaNodi(vecchioVuoto.registri);
        vecchioVuoto.nodi.forEach((n) => n.remove());
        record.delete("__vuoto__");
      }
      const nuove = new Map();
      elenco.forEach((valore, indiceCorrente) => {
        const chiave = spec.chiave ? testo(spec.chiave(valore)) : String(indiceCorrente);
        let r = record.get(chiave);
        if (r && Object.is(r.valore, valore)) {
          nuove.set(chiave, r);
          record.delete(chiave);
          return;
        }
        if (r) {
          smontaNodi(r.registri);
          r.nodi.forEach((n) => n.remove());
        }
        const frammento = document.createDocumentFragment();
        const regs = montaNodo(spec.elemento(valore, indiceCorrente), istanza, frammento, null);
        const nodi = Array.from(frammento.childNodes);
        nuove.set(chiave, { nodi, registri: regs, valore });
      });
      for (const r of record.values()) {
        smontaNodi(r.registri);
        r.nodi.forEach((n) => n.remove());
      }
      record.clear();
      if (inizio.parentNode) {
        for (const [chiave, r] of nuove) {
          for (const nodo of r.nodi) inizio.parentNode.insertBefore(nodo, fine);
          record.set(chiave, r);
        }
      } else {
        for (const [chiave, r] of nuove) record.set(chiave, r);
      }
    });
    istanza.effetti.push(effetto);
    registri.push(() => {
      effetto.smonta();
      for (const r of record.values()) {
        smontaNodi(r.registri);
        r.nodi.forEach((n) => n.remove());
      }
      inizio.remove();
      fine.remove();
    });
    return registri;
  }

  function montaSlot(spec, istanza, genitore, primaDi) {
    const proprietario = spec.owner || istanza;
    const funzione = proprietario.slots[spec.nome];
    const contenuto = funzione ? funzione() : spec.fallback();
    return montaNodo(contenuto, istanza, genitore, primaDi);
  }

  function montaComponente(spec, istanza, genitore, primaDi) {
    return creaComponente(
      spec.fabbrica,
      spec.props,
      spec.slot,
      spec.eventi,
      istanza,
      genitore,
      primaDi,
      spec.classe
    );
  }

  function montaDinamico(spec, istanza, genitore, primaDi) {
    return montaRegione({
      k: "regione",
      render: () => {
        const nome = testo(spec.nome());
        const fabbrica = istanza.radice.fabbrichePerNome[nome];
        if (!fabbrica) {
          console.warn("[Tessuto] Componente dinamico sconosciuto:", nome);
          return [];
        }
        const dati = spec.dati();
        const props = {};
        if (èMappa(dati)) {
          for (const k of Object.keys(dati)) props[k] = () => dati[k];
        }
        return { k: "comp", fabbrica, props, slot: {}, eventi: {}, classe: null, nome };
      },
    }, istanza, genitore, primaDi);
  }

  function creaComponente(fabbrica, props, slot, eventi, genitoreIstanza, genitore, primaDi, classe, nome) {
    const istanza = {
      radice: genitoreIstanza.radice,
      genitore: genitoreIstanza,
      effetti: [],
      nascita: [],
      morte: [],
      figli: [],
      slots: {},
      eventi: eventi || {},
      contatoreFigli: 0,
      vivo: true,
      controllers: [],
      eventSources: [],
      scope: "",
      stati: [],
      percorso: genitoreIstanza ? genitoreIstanza.percorso + "." + (genitoreIstanza.contatoreFigli++) : "",
    };
    const valoriSalvati = genitoreIstanza && genitoreIstanza.radice.salvataggi
      ? genitoreIstanza.radice.salvataggi.get(istanza.percorso)
      : null;
    if (valoriSalvati) istanza.valoriSalvati = valoriSalvati;
    const C = creaContesto(istanza);
    const slotFunzioni = {};
    for (const chiave of Object.keys(slot || {})) {
      const funzione = slot[chiave];
      slotFunzioni[chiave] = () => funzione();
    }
    istanza.slots = slotFunzioni;
    const Cprops = C.props(props, {});
    let vista;
    try {
      vista = fabbrica(C, Cprops, slotFunzioni, eventi || {});
    } catch (e) {
      segnalaErrore(e);
      vista = () => [];
    }
    istanza.scope = vista.scope || "";
    if (istanza.valoriSalvati) {
      for (const [chiave, segnale] of istanza.stati) {
        if (Object.prototype.hasOwnProperty.call(istanza.valoriSalvati, chiave)) {
          segnale.set(istanza.valoriSalvati[chiave]);
        }
      }
    }
    const frammento = document.createDocumentFragment();
    const registri = montaNodo(vista(), istanza, frammento, null);
    const nodi = Array.from(frammento.childNodes);
    if (genitore) {
      for (const nodo of nodi) genitore.insertBefore(nodo, primaDi || null);
    }
    if (classe) {
      const valoreClasse = typeof classe === "function" ? classe() : classe;
      for (const nodo of nodi) {
        if (nodo.nodeType === 1) {
          const attuale = nodo.getAttribute("class") || "";
          nodo.setAttribute("class", (attuale + " " + testo(valoreClasse)).trim());
        }
      }
    }
    for (const vita of istanza.nascita) eseguiAzione(vita, {});
    if (genitoreIstanza) genitoreIstanza.figli.push(istanza);
    const smonta = () => {
      if (!istanza.vivo) return;
      istanza.vivo = false;
      for (const morte of istanza.morte) {
        try {
          morte();
        } catch (e) {
          segnalaErrore(e);
        }
      }
      for (const c of istanza.controllers) {
        try {
          c.abort();
        } catch (e) {}
      }
      for (const sorgente of istanza.eventSources || []) {
        try { sorgente.close(); } catch (e) {}
      }
      for (const e of istanza.effetti) e.smonta();
      smontaNodi(registri);
      for (const nodo of nodi) nodo.remove();
      if (genitoreIstanza) {
        const pos = genitoreIstanza.figli.indexOf(istanza);
        if (pos >= 0) genitoreIstanza.figli.splice(pos, 1);
      }
    };
    return [smonta];
  }

  // =================================================================== montaggio DOM
  function montaElemento(spec, istanza, genitore, primaDi, registri) {
    const nome = spec.nome;
    const tag = TAGS[nome] || "div";
    const NS_SVG = "http://www.w3.org/2000/svg";
    const el = (tag === "svg")
      ? document.createElementNS(NS_SVG, "svg")
      : document.createElement(tag);
    el.setAttribute("data-c", nome);
    el.setAttribute("data-a", spec.scope || "");
    if (spec.opzioni.radice) el.setAttribute("data-radice", "");
    const opzioni = spec.opzioni || {};
    const props = opzioni.props || {};
    const stile = opzioni.stile || {};
    const eventi = opzioni.eventi || {};
    const modello = opzioni.modello || null;
    let classiUtente = "";

    function aggiornaClasse(valore) {
      const base = "t-" + nome;
      classiUtente = valore ? testo(valore) : "";
      el.setAttribute("class", (base + " " + classiUtente).trim());
    }
    if (typeof opzioni.classe === "function") {
      istanza.effetti.push(creaEffetto(() => aggiornaClasse(opzioni.classe())));
    } else {
      aggiornaClasse(opzioni.classe);
    }

    // stile inline
    if (Object.keys(stile).length) {
      istanza.effetti.push(creaEffetto(() => {
        for (const proprieta of Object.keys(stile)) {
          const valore = stile[proprieta]();
          if (valore === null || valore === undefined || valore === "") {
            el.style.removeProperty(proprieta);
          } else {
            el.style.setProperty(proprieta, String(valore));
          }
        }
      }));
    }

    // contenuto testuale
    if (opzioni.contenuto) {
      istanza.effetti.push(creaEffetto(() => {
        el.textContent = testo(opzioni.contenuto());
      }));
    }

    // proprietà
    const proprietaSpeciali = new Set([
      "tipo", "disabilitato", "caricamento", "segnaposto", "sorgente", "alternativa",
      "adatta", "caricamento", "a", "esterno", "nome", "valore", "obbligatorio",
      "lunghezza_massima", "minimo", "massimo", "passo", "errore", "etichetta",
      "righe", "colonne", "righe", "dati", "x", "y", "serie", "titolo", "altezza",
      "colori", "legenda", "griglia", "formato", "vuoto", "selezionabile", "massimo",
      "descrizione", "descrizione_accessibile", "verticale", "chiusura_su_sfondo",
      "larghezza", "annulla_invio", "aperto", "icona", "punto", "evidenzia", "tronca",
      "tipo", "adatta", "caricamento",
    ]);
    for (const chiave of Object.keys(props)) {
      const valore = props[chiave];
      if (spec.k === "el" && (nome === "tabella" || nome === "grafico" || nome === "finestra")) {
        continue; // gestiti dai renderer dedicati
      }
      istanza.effetti.push(creaEffetto(() => applicaProp(el, nome, chiave, valore())));
    }

    // eventi
    for (const chiave of Object.keys(eventi)) {
      if (nome === "allegato" && chiave === "scelto") continue;
      const azione = eventi[chiave];
      const gestore = (evento) => {
        const normalizzato = normalizzaEvento(evento, el, nome, chiave);
        if (chiave === "inviato" || chiave === "premuto") {
          if (nome === "modulo" || nome === "bottone") normalizzato.predefinito = evento;
        }
        if (chiave === "inviato") {
          evento.preventDefault();
        }
        return eseguiAzione(azione, normalizzato);
      };
      let tipiEvento = [mappaEvento(chiave)];
      if (chiave === "cambiato" && (nome === "ingresso" || nome === "area_testo")) {
        // Solo «input»: aggiungere «change» farebbe scattare un secondo aggiornamento al blur,
        // che può sostituire la riga su cui l'utente sta cliccando (per esempio una ricerca).
        tipiEvento = ["input"];
      }
      for (const tipoEvento of tipiEvento) {
        el.addEventListener(tipoEvento, gestore);
        registri.push(() => el.removeEventListener(tipoEvento, gestore));
      }
    }

    // modello (associazione bidirezionale)
    if (modello) {
      istanza.effetti.push(creaEffetto(() => {
        const v = modello();
        if (nome === "casella") el.checked = vero(v);
        else if (nome === "interruttore") {
          el.setAttribute("aria-checked", vero(v) ? "true" : "false");
          el.dataset.attivo = vero(v) ? "true" : "false";
        } else if (nome === "selezione") el.value = testo(v);
        else if (document.activeElement !== el) el.value = v == null ? "" : String(v);
      }));
      const gestoreModello = () => {
        let nuovo;
        if (nome === "casella") nuovo = el.checked;
        else if (nome === "interruttore") nuovo = !vero(modello());
        else if (nome === "ingresso" && (props.tipo && props.tipo() === "numero" || typeof modello.peek() === "number")) {
          nuovo = numero(el.value);
        } else nuovo = el.value;
        modello.set(nuovo);
      };
      const eventiModello = nome === "ingresso" || nome === "area_testo" ? ["input", "change"] : ["change"];
      for (const tipo of eventiModello) {
        el.addEventListener(tipo, gestoreModello);
        registri.push(() => el.removeEventListener(tipo, gestoreModello));
      }
      if (nome === "interruttore") {
        const toggle = () => modello.set(!vero(modello()));
        el.addEventListener("click", toggle);
        registri.push(() => el.removeEventListener("click", toggle));
      }
    }

    // primitive con comportamento dedicato
    if (nome === "bottone") {
      el.type = "button";
      istanza.effetti.push(creaEffetto(() => {
        const tipo = props.tipo ? testo(props.tipo()) : "primario";
        el.dataset.tipo = tipo;
        if (props.disabilitato) el.disabled = vero(props.disabilitato());
        if (props.caricamento && vero(props.caricamento())) {
          el.setAttribute("aria-busy", "true");
          el.disabled = true;
        }
      }));
    } else if (nome === "immagine") {
      el.loading = "lazy";
    } else if (nome === "radio") {
      el.type = "radio";
      istanza.effetti.push(creaEffetto(() => {
        if (props.nome) el.name = testo(props.nome());
        if (props.valore) el.value = testo(props.valore());
        el.checked = props.attivo ? vero(props.attivo()) : false;
        if (props.disabilitato) el.disabled = vero(props.disabilitato());
        if (props.etichetta) el.setAttribute("aria-label", testo(props.etichetta()));
      }));
    } else if (nome === "casella") {
      el.type = "checkbox";
      istanza.effetti.push(creaEffetto(() => {
        if (props.etichetta) el.setAttribute("aria-label", testo(props.etichetta()));
        if (props.disabilitato) el.disabled = vero(props.disabilitato());
        if (props.valore) el.checked = vero(props.valore());
        if (props.errore) {
          if (testo(props.errore())) el.setAttribute("aria-invalid", "true");
          else el.removeAttribute("aria-invalid");
        }
      }));
    } else if (nome === "allegato") {
      el.type = "file";
      istanza.effetti.push(creaEffetto(() => {
        if (props.accetta) el.accept = testo(props.accetta());
        el.multiple = props.multiplo ? vero(props.multiplo()) : false;
        if (props.disabilitato) el.disabled = vero(props.disabilitato());
        el.setAttribute("aria-label", testo(props.etichetta ? props.etichetta() : "Seleziona un file"));
      }));
      el.addEventListener("change", (evento) => {
        const file = el.files && el.files[0] ? el.files[0] : null;
        if (eventi.scelto) {
          eseguiAzione(eventi.scelto, {
            file, valore: file, dato: file, nome: file ? file.name : "",
            dimensione: file ? file.size : 0, tipo: file ? file.type : "",
            predefinito: evento, originale: evento,
          });
        }
      });
    } else if (nome === "ingresso") {
      istanza.effetti.push(creaEffetto(() => {
        el.type = props.tipo ? mappaTipoIngresso(testo(props.tipo())) : "text";
        if (props.etichetta) el.setAttribute("aria-label", testo(props.etichetta()));
        if (props.descrizione_accessibile) el.setAttribute("aria-label", testo(props.descrizione_accessibile()));
        if (props.errore && testo(props.errore())) {
          el.setAttribute("aria-invalid", "true");
          el.setAttribute("title", testo(props.errore()));
        } else {
          el.removeAttribute("aria-invalid");
        }
        if (props.obbligatorio) el.required = vero(props.obbligatorio());
        if (props.lunghezza_massima != null) el.maxLength = numero(props.lunghezza_massima());
        if (props.minimo != null) el.min = String(props.minimo());
        if (props.massimo != null) el.max = String(props.massimo());
        if (props.passo != null) el.step = String(props.passo());
      }));
    } else if (nome === "collegamento") {
      el.addEventListener("click", (evento) => {
        const href = el.getAttribute("href") || "";
        const esterno = props.esterno ? vero(props.esterno()) : false;
        if (!esterno && href.startsWith("/") && !evento.ctrlKey && !evento.metaKey && !evento.shiftKey) {
          evento.preventDefault();
          naviga(href);
        }
      });
      if (props.esterno && vero(props.esterno())) {
        el.target = "_blank";
        el.rel = "noopener noreferrer";
      }
    } else if (nome === "icona" || nome === "grafico" || nome === "tabella" || nome === "finestra" ||
               nome === "progresso" || nome === "valutazione" || nome === "interruttore") {
      costruisciDedicato(nome, el, props, istanza, spec, registri, eventi);
    }

    // figli (la finestra modale li colloca nel proprio contenuto)
    const destinazioneFigli = el.__destinazioneFigli || el;
    for (const figlio of spec.figli || []) {
      registri.push(...montaNodo(figlio, istanza, destinazioneFigli, null));
    }

    // Le opzioni di una selezione arrivano dopo le proprietà: senza questo
    // secondo passaggio il valore iniziale non trova ancora la sua <option>
    // e il browser ripiega sulla prima voce dell'elenco.
    if (nome === "selezione" && props.valore) {
      const iniziale = props.valore();
      if (iniziale !== null && iniziale !== undefined && String(iniziale) !== "") {
        el.value = String(iniziale);
      }
    }

    if (genitore) genitore.insertBefore(el, primaDi || null);
    registri.push(() => el.remove());
    return registri;
  }

  function applicaProp(el, nomeElemento, chiave, valore) {
    switch (chiave) {
      case "tipo":
        if (nomeElemento === "bottone") el.dataset.tipo = testo(valore);
        else if (nomeElemento === "ingresso") el.type = mappaTipoIngresso(testo(valore));
        else if (nomeElemento === "collegamento") el.dataset.tipo = testo(valore);
        return;
      case "disabilitato":
        el.disabled = vero(valore);
        if (vero(valore)) el.setAttribute("aria-disabled", "true");
        else el.removeAttribute("aria-disabled");
        return;
      case "segnaposto": el.placeholder = testo(valore); return;
      case "sorgente": el.setAttribute("src", testo(valore)); return;
      case "alternativa": el.setAttribute("alt", testo(valore)); return;
      case "a":
        if (nomeElemento === "collegamento") el.setAttribute("href", testo(valore));
        return;
      case "nome": if (valore != null) el.setAttribute("name", testo(valore)); return;
      case "valore":
        el.__valoreTessuto = valore;
        el.dataset.valore = testo(valore);
        if (nomeElemento === "opzione" || nomeElemento === "bottone") el.value = testo(valore);
        else if (nomeElemento === "selezione") {
          // Il valore può arrivare prima che la <option> corrispondente esista:
          // in quel caso il browser scarta l'assegnazione e la selezione resta vuota.
          // Si riprova finché l'opzione non compare (microtask, frame, breve attesa).
          const atteso = valore == null ? "" : String(valore);
          if (document.activeElement !== el) el.value = atteso;
          if (atteso === "" || el.value === atteso) return;
          const riprova = (tentativi) => {
            if (document.activeElement === el) return;
            if (el.value === atteso) return;
            el.value = atteso;
            if (el.value === atteso) return;
            if (tentativi <= 0) return;
            if (tentativi % 2 === 0) {
              requestAnimationFrame(() => riprova(tentativi - 1));
            } else {
              setTimeout(() => riprova(tentativi - 1), 30);
            }
          };
          queueMicrotask(() => riprova(8));
        }
        else if (nomeElemento === "ingresso" || nomeElemento === "area_testo") {
          if (document.activeElement !== el) el.value = valore == null ? "" : String(valore);
        } else if (nomeElemento === "casella") el.checked = vero(valore);
        return;
      case "obbligatorio": if (vero(valore)) el.setAttribute("required", ""); else el.removeAttribute("required"); return;
      case "errore":
        if (testo(valore)) {
          el.setAttribute("aria-invalid", "true");
          el.setAttribute("title", testo(valore));
        } else el.removeAttribute("aria-invalid");
        return;
      case "etichetta":
        if (nomeElemento === "ingresso" || nomeElemento === "area_testo" || nomeElemento === "selezione" ||
            nomeElemento === "casella" || nomeElemento === "allegato") {
          el.setAttribute("aria-label", testo(valore));
        }
        return;
      case "descrizione_accessibile": el.setAttribute("aria-label", testo(valore)); return;
      case "titolo": el.setAttribute("title", testo(valore)); return;
      case "ruolo": el.setAttribute("role", testo(valore)); return;
      case "larghezza":
        if (nomeElemento === "finestra") return;
        el.style.width = cssInline("width", valore, "misura");
        return;
      case "altezza":
        if (nomeElemento === "finestra" || nomeElemento === "grafico") return;
        el.style.height = cssInline("height", valore, "misura");
        return;
      case "righe": if (nomeElemento === "area_testo") el.rows = numero(valore); return;
      case "adatta": el.style.objectFit = testo(valore); return;
      case "caricamento": return;
      case "sicurezza": return;
      default:
        if (valore === null || valore === undefined) return;
        if (typeof valore === "boolean") {
          if (valore) el.setAttribute(kebab(chiave), "");
          else el.removeAttribute(kebab(chiave));
          return;
        }
        if (typeof valore === "object") return;
        el.setAttribute(kebab(chiave), testo(valore));
    }
  }

  function kebab(nome) {
    return nome.replace(/_/g, "-");
  }

  function mappaTipoIngresso(tipo) {
    const mappa = {
      testo: "text", password: "password", numero: "number", email: "email",
      data: "date", ora: "time", ricerca: "search", telefono: "tel", url: "url",
    };
    return mappa[tipo] || "text";
  }

  function mappaEvento(nome) {
    const mappa = {
      premuto: "click", doppio_premuto: "dblclick", cambiato: "change", inviato: "submit",
      selezionato: "change", entrato: "mouseenter", uscito: "mouseleave",
      premuto_tasto: "keydown", scorso: "scroll", trascinato: "drag", trascinato_su: "dragover",
      lasciato: "drop", fuoco: "focus", perso_fuoco: "blur", caricato: "load",
      errore_caricamento: "error", chiudi: "tessuto:chiudi", scelto: "change",
    };
    return mappa[nome] || nome;
  }

  function normalizzaEvento(evento, el, nomeElemento, tipo) {
    const campoTipo = nomeElemento === "ingresso" || nomeElemento === "area_testo" || nomeElemento === "selezione";
    const base = {
      tipo,
      valore: campoTipo ? el.value : (el.__valoreTessuto !== undefined ? el.__valoreTessuto : (el.value !== undefined ? el.value : null)),
      dato: el.dataset ? el.dataset.valore : null,
      tasto: evento.key || "",
      codice: evento.code || "",
      x: evento.clientX || 0,
      y: evento.clientY || 0,
      predefinito: evento,
      originale: evento,
    };
    if (nomeElemento === "casella") base.valore = el.checked;
    if (nomeElemento === "radio") base.valore = el.checked ? el.value : null;
    if (nomeElemento === "interruttore") base.valore = el.dataset.attivo === "true";
    return base;
  }

  // =================================================================== primitive dedicate
  function costruisciDedicato(nome, el, props, istanza, spec, registri, eventi) {
    if (nome === "icona") {
      istanza.effetti.push(creaEffetto(() => {
        const icona = testo(props.nome ? props.nome() : "");
        disegnaIcona(el, icona);
        const dimensione = props.dimensione ? props.dimensione() : null;
        if (dimensione != null) {
          el.style.width = cssInline("width", dimensione, "misura");
          el.style.height = cssInline("height", dimensione, "misura");
        }
        el.setAttribute("aria-hidden", props.descrizione && testo(props.descrizione()) ? "false" : "true");
        if (props.descrizione && testo(props.descrizione())) {
          el.setAttribute("role", "img");
          el.setAttribute("aria-label", testo(props.descrizione()));
        }
      }));
    } else if (nome === "interruttore") {
      el.setAttribute("role", "switch");
      el.setAttribute("type", "button");
      istanza.effetti.push(creaEffetto(() => {
        const attivo = props.valore ? vero(props.valore()) : el.dataset.attivo === "true";
        el.dataset.attivo = attivo ? "true" : "false";
        el.setAttribute("aria-checked", attivo ? "true" : "false");
        el.setAttribute("aria-label", testo(props.etichetta ? props.etichetta() : "Interruttore"));
        el.setAttribute("class", "t-interruttore " + (attivo ? "attivo" : ""));
      }));
      if (!eventi.cambiato) {
        el.addEventListener("click", () => {
          el.dataset.attivo = el.dataset.attivo === "true" ? "false" : "true";
          el.setAttribute("aria-checked", el.dataset.attivo);
        });
      }
    } else if (nome === "progresso") {
      el.setAttribute("role", "progressbar");
      el.innerHTML = "";
      const barra = document.createElement("span");
      el.appendChild(barra);
      istanza.effetti.push(creaEffetto(() => {
        const valore = numero(props.valore ? props.valore() : 0);
        const massimo = numero(props.massimo ? props.massimo() : 100) || 100;
        const percentuale = Math.max(0, Math.min(100, (valore / massimo) * 100));
        barra.style.width = percentuale + "%";
        el.setAttribute("aria-valuenow", String(valore));
        el.setAttribute("aria-valuemax", String(massimo));
        el.setAttribute("aria-label", testo(props.etichetta ? props.etichetta() : "Avanzamento"));
      }));
    } else if (nome === "valutazione") {
      istanza.effetti.push(creaEffetto(() => {
        const valore = numero(props.valore ? props.valore() : 0);
        const massimo = numero(props.massimo ? props.massimo() : 5);
        el.textContent = "★".repeat(Math.round(valore)) + "☆".repeat(Math.max(0, massimo - Math.round(valore)));
        el.setAttribute("aria-label", testo(props.descrizione ? props.descrizione() : valore + " su " + massimo));
      }));
    } else if (nome === "tabella") {
      costruisciTabella(el, props, istanza, registri, eventi);
    } else if (nome === "grafico") {
      costruisciGrafico(el, props, istanza, registri, eventi);
    } else if (nome === "finestra") {
      costruisciFinestra(el, props, istanza, spec, registri, eventi);
    }
  }

  // =================================================================== icone
  const ICONE = {
    utente: "M12 12a4 4 0 1 0 0-8 4 4 0 0 0 0 8Zm0 2c-4 0-7 2-7 5v1h14v-1c0-3-3-5-7-5Z",
    utenti: "M9 11a3.5 3.5 0 1 0 0-7 3.5 3.5 0 0 0 0 7Zm6.5.5a3 3 0 1 0 0-6 3 3 0 0 0 0 6ZM9 13c-3.3 0-6 1.8-6 4.2V19h12v-1.8C15 14.8 12.3 13 9 13Zm6.6.2c2.5.6 4.4 2.1 4.4 4V19h-3v-1.8c0-1.6-.7-2.9-1.8-3.9l.4-.1Z",
    casa: "M12 3 2 11h3v9h6v-6h2v6h6v-9h3L12 3Z",
    elenco: "M4 6h2v2H4V6Zm4 0h12v2H8V6ZM4 11h2v2H4v-2Zm4 0h12v2H8v-2ZM4 16h2v2H4v-2Zm4 0h12v2H8v-2Z",
    impostazioni: "M12 8a4 4 0 1 0 0 8 4 4 0 0 0 0-8Zm9 4-1.7-.9.1-1.9-1.9-1.1-1.6 1L14 8.3 13.6 6h-3.2L10 8.3l-1.9.8-1.6-1-1.9 1.1.1 1.9L3 12l1.7.9-.1 1.9 1.9 1.1 1.6-1 1.9.8.4 2.3h3.2l.4-2.3 1.9-.8 1.6 1 1.9-1.1-.1-1.9L21 12Z",
    ricerca: "M10 4a6 6 0 1 0 3.5 10.9l4.8 4.8 1.4-1.4-4.8-4.8A6 6 0 0 0 10 4Zm0 2a4 4 0 1 1 0 8 4 4 0 0 1 0-8Z",
    chiudi: "M6.4 5 5 6.4 10.6 12 5 17.6 6.4 19 12 13.4 17.6 19 19 17.6 13.4 12 19 6.4 17.6 5 12 10.6 6.4 5Z",
    spunta: "m9 16.2-3.5-3.5L4 14.1 9 19 20 8l-1.4-1.4L9 16.2Z",
    freccia_su: "m12 4-8 8h5v8h6v-8h5l-8-8Z",
    freccia_giu: "m12 20 8-8h-5V4H9v8H4l8 8Z",
    freccia_sinistra: "M20 11H7.8l5.6-5.6L12 4l-8 8 8 8 1.4-1.4L7.8 13H20v-2Z",
    freccia_destra: "M4 11h12.2l-5.6-5.6L12 4l8 8-8 8-1.4-1.4 5.6-5.6H4v-2Z",
    piu: "M11 5h2v6h6v2h-6v6h-2v-6H5v-2h6V5Z",
    meno: "M5 11h14v2H5v-2Z",
    modifica: "M4 17.2V20h2.8L18 8.8 15.2 6 4 17.2ZM20.7 6.6l-1.3 1.3-2.8-2.8 1.3-1.3a1 1 0 0 1 1.4 0l1.4 1.4a1 1 0 0 1 0 1.4Z",
    cestino: "M9 3h6l1 2h4v2H4V5h4l1-2Zm-3 6h12l-1 12H7L6 9Zm3 2v8h2v-8H9Zm4 0v8h2v-8h-2Z",
    grafico: "M4 19h16v2H2V3h2v16Zm3-2V9h3v8H7Zm5 0V5h3v12h-3Zm5 0v-6h3v6h-3Z",
    attività: "M3 12h4l2-6 4 12 2-6h6v2h-4.5l-2.8 8L9.5 10 8.5 12H3v0Z",
    attivita: "M3 12h4l2-7 4 14 2-7h6v2h-4.6l-2.8 9L9.5 9 8.5 12H3Z",
    campana: "M12 22a2.5 2.5 0 0 0 2.4-2H9.6A2.5 2.5 0 0 0 12 22Zm7-6V11a7 7 0 0 0-5.5-6.8V3a1.5 1.5 0 0 0-3 0v1.2A7 7 0 0 0 5 11v5l-2 2v1h18v-1l-2-2Z",
    uscita: "M10 4H4v16h6v-2H6V6h4V4Zm5.6 3.6L14.2 9l2 2H8v2h8.2l-2 2 1.4 1.4L20 12l-4.4-4.4Z",
    login: "M14 4h6v16h-6v-2h4V6h-4V4Zm-3.6 3.6L11.8 9l-2 2H18v2H9.8l2 2-1.4 1.4L6 12l4.4-4.4Z",
    file: "M6 2h8l4 4v16H6V2Zm7 1.5V7h3.5L13 3.5ZM8 11h8v2H8v-2Zm0 4h8v2H8v-2Z",
    cartella: "M3 5h6l2 2h10v12H3V5Zm2 4v8h14V9H5Z",
    calendario: "M7 2v2H4v18h16V4h-3V2h-2v2H9V2H7Zm-1 8h12v10H6V10Zm2 2v2h2v-2H8Zm4 0v2h2v-2h-2Zm4 0v2h2v-2h-2Z",
    avviso: "M12 2 1 21h22L12 2Zm-1 6h2v7h-2V8Zm0 9h2v2h-2v-2Z",
    info: "M12 2a10 10 0 1 0 0 20 10 10 0 0 0 0-20Zm-1 5h2v2h-2V7Zm0 4h2v7h-2v-7Z",
    successo: "M12 2a10 10 0 1 0 0 20 10 10 0 0 0 0-20Zm-1.2 14.2-4-4 1.4-1.4 2.6 2.6 5.6-5.6 1.4 1.4-7 7Z",
    pericolo: "M12 2 1 21h22L12 2Zm-1 6h2v6h-2V8Zm0 8h2v2h-2v-2Z",
    download: "M11 3h2v9.2l3.6-3.6L18 10l-6 6-6-6 1.4-1.4L11 12.2V3ZM4 19h16v2H4v-2Z",
    upload: "M11 21h2v-9.2l3.6 3.6L18 14l-6-6-6 6 1.4 1.4L11 11.8V21ZM4 3h16v2H4V3Z",
    menu: "M3 6h18v2H3V6Zm0 5h18v2H3v-2Zm0 5h18v2H3v-2Z",
    luna: "M12 3a9 9 0 1 0 9 9c0-.4 0-.8-.1-1.2A7 7 0 0 1 12 3Z",
    sole: "M12 6a6 6 0 1 0 0 12 6 6 0 0 0 0-12Zm0-5h0v3m0 16v3M1 12h3m16 0h3M4.2 4.2l2.1 2.1m11.4 11.4 2.1 2.1M4.2 19.8l2.1-2.1M17.7 6.3l2.1-2.1",
    filtro: "M3 5h18v2l-7 7v7l-4-2v-5L3 7V5Z",
    refresh: "M12 5V2L7 6l5 4V7a5 5 0 1 1-5 5H5a7 7 0 1 0 7-7Z",
    occhio: "M12 5C6 5 1.7 8.9 1 12c.7 3.1 5 7 11 7s10.3-3.9 11-7c-.7-3.1-5-7-11-7Zm0 12a5 5 0 1 1 0-10 5 5 0 0 1 0 10Zm0-2.5a2.5 2.5 0 1 0 0-5 2.5 2.5 0 0 0 0 5Z",
    blocco: "M12 2a10 10 0 1 0 0 20 10 10 0 0 0 0-20Zm0 2c1.8 0 3.5.6 4.9 1.7L5.7 16.9A8 8 0 0 1 12 4Zm0 16c-1.8 0-3.5-.6-4.9-1.7L18.3 7.1A8 8 0 0 1 12 20Z",
    chiave: "M14 2a6 6 0 0 0-5.7 8L2 16.3V22h5.7l1.4-1.4V18h2v-2h2l1.3-1.3A6 6 0 1 0 14 2Zm2.5 6.5a1.5 1.5 0 1 1 0-3 1.5 1.5 0 0 1 0 3Z",
    database: "M12 2C7.6 2 4 3.6 4 5.5S7.6 9 12 9s8-1.6 8-3.5S16.4 2 12 2ZM4 8v4c0 1.9 3.6 3.5 8 3.5s8-1.6 8-3.5V8c-2 1.4-5 2-8 2S6 9.4 4 8Zm0 6v4c0 1.9 3.6 3.5 8 3.5s8-1.6 8-3.5v-4c-2 1.4-5 2-8 2s-6-.6-8-2Z",
    sparkle: "m12 2 2.4 6.6L21 11l-6.6 2.4L12 20l-2.4-6.6L3 11l6.6-2.4L12 2Z",
    attesa: "M12 2a10 10 0 1 0 0 20 10 10 0 0 0 0-20Zm1 5v5.6l4 2.4-1 1.7-5-3V7h2Z",
    link: "M10 13a4 4 0 0 0 5.7.1l2.3-2.3a4 4 0 0 0-5.7-5.7L11 6.4l1.4 1.4 1.3-1.3a2 2 0 0 1 2.9 2.9l-2.3 2.3a2 2 0 0 1-2.9 0L10 13Zm4-2a4 4 0 0 0-5.7-.1l-2.3 2.3a4 4 0 0 0 5.7 5.7l1.3-1.3-1.4-1.4-1.3 1.3a2 2 0 0 1-2.9-2.9l2.3-2.3a2 2 0 0 1 2.9 0L14 11Z",
  };

  function disegnaIcona(el, nome) {
    el.innerHTML = "";
    el.setAttribute("viewBox", "0 0 24 24");
    el.setAttribute("aria-hidden", "true");
    el.setAttribute("focusable", "false");
    const path = document.createElementNS("http://www.w3.org/2000/svg", "path");
    path.setAttribute("d", ICONE[nome] || ICONE.info);
    el.appendChild(path);
  }

  // =================================================================== tabella
  function valoreCella(riga, colonna) {
    const campoNome = colonna.campo || colonna.nome || colonna.titolo || colonna;
    let valore = èMappa(riga) ? riga[campoNome] : null;
    const formato = colonna.formato || "";
    if (formato === "valuta") return formattaNumero(numero(valore), 2) + " €";
    if (formato === "numero") return formattaNumero(numero(valore), colonna.decimali == null ? 0 : numero(colonna.decimali));
    if (formato === "percentuale") return formattaNumero(numero(valore), 1) + "%";
    if (formato === "data") {
      if (!valore) return "";
      const d = new Date(valore);
      return Number.isNaN(d.getTime()) ? testo(valore) : d.toLocaleDateString("it-IT");
    }
    return valore == null ? "" : testo(valore);
  }

  function costruisciTabella(el, props, istanza, registri, eventi) {
    istanza.effetti.push(creaEffetto(() => {
      const colonne = props.colonne ? props.colonne() : [];
      const righe = props.righe ? props.righe() : [];
      const caricamento = props.caricamento ? vero(props.caricamento()) : false;
      const selezionabile = props.selezionabile ? vero(props.selezionabile()) : false;
      el.innerHTML = "";
      if (caricamento) {
        const attesa = document.createElement("div");
        attesa.className = "t-caricamento";
        attesa.textContent = "Caricamento…";
        el.appendChild(attesa);
        return;
      }
      if (!Array.isArray(righe) || righe.length === 0) {
        const vuoto = document.createElement("div");
        vuoto.className = "t-stato-vuoto";
        vuoto.textContent = testo(props.vuoto ? props.vuoto() : "Nessun elemento");
        el.appendChild(vuoto);
        return;
      }
      const tabella = document.createElement("table");
      const thead = document.createElement("thead");
      const tr = document.createElement("tr");
      for (const colonna of Array.isArray(colonne) ? colonne : []) {
        const th = document.createElement("th");
        th.scope = "col";
        th.textContent = testo(colonna.titolo || colonna.nome || colonna);
        tr.appendChild(th);
      }
      thead.appendChild(tr);
      tabella.appendChild(thead);
      const tbody = document.createElement("tbody");
      righe.forEach((riga, indiceRiga) => {
        const rigaEl = document.createElement("tr");
        const chiave = props.chiave
          ? testo(props.chiave(riga))
          : String((èMappa(riga) && (riga.id ?? riga.chiave)) ?? indiceRiga);
        rigaEl.dataset.chiave = chiave;
        if (selezionabile) {
          rigaEl.tabIndex = 0;
          rigaEl.style.cursor = "pointer";
          const seleziona = () => {
            if (!eventi.selezionato) return;
            eseguiAzione(eventi.selezionato, {
              dato: riga, valore: chiave, indice: indiceRiga,
              predefinito: null, originale: null,
            });
          };
          rigaEl.addEventListener("click", seleziona);
          rigaEl.addEventListener("keydown", (e) => {
            if (e.key === "Enter" || e.key === " ") {
              e.preventDefault();
              seleziona();
            }
          });
        }
        for (const colonna of Array.isArray(colonne) ? colonne : []) {
          const td = document.createElement("td");
          td.textContent = valoreCella(riga, colonna);
          rigaEl.appendChild(td);
        }
        tbody.appendChild(rigaEl);
      });
      tabella.appendChild(tbody);
      el.appendChild(tabella);
    }));
  }

  // =================================================================== grafico
  const COLORI_GRAFICO = ["#2563eb", "#0d9488", "#d97706", "#b91c1c", "#7c3aed", "#0891b2"];

  function numeroDa(valore) {
    const n = typeof valore === "number" ? valore : Number(String(valore).replace(",", "."));
    return Number.isFinite(n) ? n : 0;
  }

  function costruisciGrafico(el, props, istanza, registri, eventi) {
    const NS = "http://www.w3.org/2000/svg";
    istanza.effetti.push(creaEffetto(() => {
      const tipo = testo(props.tipo ? props.tipo() : "barre");
      const dati = props.dati ? props.dati() : [];
      const campoX = testo(props.x ? props.x() : "etichetta");
      const campoY = testo(props.y ? props.y() : "valore");
      const campoS = props.serie ? testo(props.serie()) : "";
      const titolo = testo(props.titolo ? props.titolo() : "");
      const mostraLegenda = props.legenda == null ? true : vero(props.legenda());
      const mostraGriglia = props.griglia == null ? true : vero(props.griglia());
      const colori = props.colori ? props.colori() : COLORI_GRAFICO;
      const palette = Array.isArray(colori) && colori.length ? colori : COLORI_GRAFICO;
      const altezza = props.altezza ? props.altezza() : "300px";
      el.innerHTML = "";
      el.setAttribute("viewBox", "0 0 760 340");
      el.setAttribute("role", "img");
      el.setAttribute("aria-label", titolo || "Grafico " + tipo);
      el.style.width = "100%";
      el.style.height = cssInline("height", altezza, "misura");
      if (titolo) el.setAttribute("title", titolo);
      if (!Array.isArray(dati) || dati.length === 0) {
        const testoVuoto = document.createElementNS(NS, "text");
        testoVuoto.setAttribute("x", "380");
        testoVuoto.setAttribute("y", "170");
        testoVuoto.setAttribute("text-anchor", "middle");
        testoVuoto.setAttribute("fill", "var(--t-tenue, #64748b)");
        testoVuoto.setAttribute("font-size", "14");
        testoVuoto.textContent = "Nessun dato da mostrare";
        el.appendChild(testoVuoto);
        registri.push(() => el.remove());
        return;
      }
      const margine = { s: 54, d: 24, a: 44, b: 38 };
      const larghezza = 760, altezzaTela = 340;
      const areaL = larghezza - margine.s - margine.d;
      const areaA = altezzaTela - margine.a - margine.b;
      if (tipo === "torta") {
        disegnaTorta(el, dati, campoX, campoY, palette, larghezza, altezzaTela, eventi, registri);
        return;
      }
      // raggruppa per serie
      const serie = new Map();
      if (campoS) {
        for (const voce of dati) {
          const nome = testo(voce[campoS] ?? "serie");
          if (!serie.has(nome)) serie.set(nome, []);
          serie.get(nome).push(voce);
        }
      } else {
        serie.set("valori", dati);
      }
      const tuttiValori = [];
      for (const voci of serie.values()) for (const voce of voci) tuttiValori.push(numeroDa(voce[campoY]));
      let minimo = Math.min(0, ...tuttiValori);
      let massimo = Math.max(...tuttiValori, 1);
      if (minimo === massimo) massimo = minimo + 1;
      const scalaY = (v) => margine.a + areaA - ((v - minimo) / (massimo - minimo)) * areaA;
      const etichette = [];
      const viste = new Set();
      for (const voce of dati) {
        const e = testo(voce[campoX] ?? "");
        if (!viste.has(e)) { viste.add(e); etichette.push(e); }
      }
      const passoX = etichette.length > 1 ? areaL / (etichette.length - 1) : areaL;
      const xPer = (voce) => {
        const pos = etichette.indexOf(testo(voce[campoX] ?? ""));
        return margine.s + (pos < 0 ? 0 : pos * passoX);
      };
      // griglia e assi
      if (mostraGriglia) {
        for (let i = 0; i <= 4; i++) {
          const y = margine.a + (areaA / 4) * i;
          const linea = document.createElementNS(NS, "line");
          linea.setAttribute("x1", margine.s);
          linea.setAttribute("x2", margine.s + areaL);
          linea.setAttribute("y1", y);
          linea.setAttribute("y2", y);
          linea.setAttribute("stroke", "var(--t-bordo, #e2e8f0)");
          linea.setAttribute("stroke-width", "1");
          el.appendChild(linea);
          const valore = massimo - ((massimo - minimo) / 4) * i;
          const etichetta = document.createElementNS(NS, "text");
          etichetta.setAttribute("x", margine.s - 8);
          etichetta.setAttribute("y", y + 4);
          etichetta.setAttribute("text-anchor", "end");
          etichetta.setAttribute("fill", "var(--t-tenue, #64748b)");
          etichetta.setAttribute("font-size", "11");
          etichetta.textContent = formattaNumero(valore, 0);
          el.appendChild(etichetta);
        }
      }
      etichette.forEach((etichetta, indiceEtichetta) => {
        const x = margine.s + indiceEtichetta * passoX;
        const t = document.createElementNS(NS, "text");
        t.setAttribute("x", x);
        t.setAttribute("y", altezzaTela - 14);
        t.setAttribute("text-anchor", "middle");
        t.setAttribute("fill", "var(--t-tenue, #64748b)");
        t.setAttribute("font-size", "11");
        t.textContent = etichetta;
        el.appendChild(t);
      });
      const nomiSerie = Array.from(serie.keys());
      const larghezzaBarra = Math.max(8, Math.min(34, (areaL / Math.max(etichette.length, 1)) / (nomiSerie.length + 0.6)));
      for (let indiceSerie = 0; indiceSerie < nomiSerie.length; indiceSerie++) {
        const nomeSerie = nomiSerie[indiceSerie];
        const voci = serie.get(nomeSerie);
        const colore = palette[indiceSerie % palette.length];
        if (tipo === "linea" || tipo === "area") {
          const punti = voci.map((voce) => [xPer(voce), scalaY(numeroDa(voce[campoY]))]);
          if (tipo === "area" && punti.length) {
            const area = document.createElementNS(NS, "path");
            const d = "M " + punti[0][0] + " " + (margine.a + areaA) + " L " +
              punti.map((p) => p[0] + " " + p[1]).join(" L ") +
              " L " + punti[punti.length - 1][0] + " " + (margine.a + areaA) + " Z";
            area.setAttribute("d", d);
            area.setAttribute("fill", colore);
            area.setAttribute("opacity", "0.14");
            el.appendChild(area);
          }
          const path = document.createElementNS(NS, "path");
          path.setAttribute("d", punti.map((p, i) => (i === 0 ? "M " : "L ") + p[0] + " " + p[1]).join(" "));
          path.setAttribute("fill", "none");
          path.setAttribute("stroke", colore);
          path.setAttribute("stroke-width", "2.4");
          path.setAttribute("stroke-linejoin", "round");
          path.setAttribute("stroke-linecap", "round");
          el.appendChild(path);
          voci.forEach((voce, i) => {
            const cerchio = document.createElementNS(NS, "circle");
            cerchio.setAttribute("cx", punti[i][0]);
            cerchio.setAttribute("cy", punti[i][1]);
            cerchio.setAttribute("r", "3.5");
            cerchio.setAttribute("fill", colore);
            cerchio.style.cursor = "pointer";
            const titoloPunto = document.createElementNS(NS, "title");
            titoloPunto.textContent = testo(voce[campoX]) + ": " + formattaNumero(numeroDa(voce[campoY]), 2);
            cerchio.appendChild(titoloPunto);
            cerchio.addEventListener("click", () => {
              if (eventi.selezionato) eseguiAzione(eventi.selezionato, { dato: voce, valore: voce[campoX], predefinito: null });
            });
            el.appendChild(cerchio);
          });
        } else if (tipo === "punti") {
          voci.forEach((voce) => {
            const cerchio = document.createElementNS(NS, "circle");
            cerchio.setAttribute("cx", xPer(voce));
            cerchio.setAttribute("cy", scalaY(numeroDa(voce[campoY])));
            cerchio.setAttribute("r", "5");
            cerchio.setAttribute("fill", colore);
            cerchio.style.cursor = "pointer";
            const titoloPunto = document.createElementNS(NS, "title");
            titoloPunto.textContent = testo(voce[campoX]) + ": " + formattaNumero(numeroDa(voce[campoY]), 2);
            cerchio.appendChild(titoloPunto);
            cerchio.addEventListener("click", () => {
              if (eventi.selezionato) eseguiAzione(eventi.selezionato, { dato: voce, valore: voce[campoX], predefinito: null });
            });
            el.appendChild(cerchio);
          });
        } else {
          voci.forEach((voce) => {
            const altezzaBarra = Math.abs(scalaY(numeroDa(voce[campoY])) - scalaY(minimo));
            const x = xPer(voce) - (larghezzaBarra * nomiSerie.length) / 2 + indiceSerie * larghezzaBarra;
            const rect = document.createElementNS(NS, "rect");
            rect.setAttribute("x", x);
            rect.setAttribute("y", scalaY(Math.max(numeroDa(voce[campoY]), 0)));
            rect.setAttribute("width", larghezzaBarra - 2);
            rect.setAttribute("height", Math.max(1, altezzaBarra));
            rect.setAttribute("rx", "3");
            rect.setAttribute("fill", colore);
            rect.style.cursor = "pointer";
            const titoloBarra = document.createElementNS(NS, "title");
            titoloBarra.textContent = testo(voce[campoX]) + ": " + formattaNumero(numeroDa(voce[campoY]), 2);
            rect.appendChild(titoloBarra);
            rect.addEventListener("click", () => {
              if (eventi.selezionato) eseguiAzione(eventi.selezionato, { dato: voce, valore: voce[campoX], predefinito: null });
            });
            el.appendChild(rect);
          });
        }
      }
      if (mostraLegenda && nomiSerie.length > 1) {
        let x = margine.s;
        nomiSerie.forEach((nome, i) => {
          const rett = document.createElementNS(NS, "rect");
          rett.setAttribute("x", x);
          rett.setAttribute("y", 14);
          rett.setAttribute("width", 10);
          rett.setAttribute("height", 10);
          rett.setAttribute("rx", 2);
          rett.setAttribute("fill", palette[i % palette.length]);
          el.appendChild(rett);
          const t = document.createElementNS(NS, "text");
          t.setAttribute("x", x + 14);
          t.setAttribute("y", 23);
          t.setAttribute("font-size", "11");
          t.setAttribute("fill", "var(--t-tenue, #64748b)");
          t.textContent = nome;
          el.appendChild(t);
          x += 24 + nome.length * 6.2;
        });
      }
    }));
  }

  function disegnaTorta(el, dati, campoX, campoY, palette, larghezza, altezza, eventi, registri) {
    const NS = "http://www.w3.org/2000/svg";
    const valori = dati.map((v) => Math.max(0, numeroDa(v[campoY])));
    const totale = valori.reduce((a, b) => a + b, 0) || 1;
    const cx = larghezza / 2 - 120, cy = altezza / 2, r = 112;
    let angolo = -Math.PI / 2;
    dati.forEach((voce, i) => {
      const parte = valori[i] / totale;
      const fine = angolo + parte * Math.PI * 2;
      const x1 = cx + r * Math.cos(angolo), y1 = cy + r * Math.sin(angolo);
      const x2 = cx + r * Math.cos(fine), y2 = cy + r * Math.sin(fine);
      const grande = parte > 0.5 ? 1 : 0;
      const path = document.createElementNS(NS, "path");
      path.setAttribute("d", `M ${cx} ${cy} L ${x1} ${y1} A ${r} ${r} 0 ${grande} 1 ${x2} ${y2} Z`);
      path.setAttribute("fill", palette[i % palette.length]);
      path.style.cursor = "pointer";
      const titolo = document.createElementNS(NS, "title");
      titolo.textContent = testo(voce[campoX]) + ": " + formattaNumero(valori[i], 2);
      path.appendChild(titolo);
      path.addEventListener("click", () => {
        if (eventi.selezionato) eseguiAzione(eventi.selezionato, { dato: voce, valore: voce[campoX], predefinito: null });
      });
      el.appendChild(path);
      angolo = fine;
    });
    // legenda a destra
    let y = cy - Math.min(dati.length, 10) * 11;
    dati.slice(0, 10).forEach((voce, i) => {
      const rett = document.createElementNS(NS, "rect");
      rett.setAttribute("x", cx + r + 34);
      rett.setAttribute("y", y);
      rett.setAttribute("width", 10);
      rett.setAttribute("height", 10);
      rett.setAttribute("rx", 2);
      rett.setAttribute("fill", palette[i % palette.length]);
      el.appendChild(rett);
      const t = document.createElementNS(NS, "text");
      t.setAttribute("x", cx + r + 50);
      t.setAttribute("y", y + 9);
      t.setAttribute("font-size", "11");
      t.setAttribute("fill", "var(--t-tenue, #64748b)");
      t.textContent = testo(voce[campoX]) + " (" + Math.round((valori[i] / totale) * 100) + "%)";
      el.appendChild(t);
      y += 22;
    });
  }

  // =================================================================== finestra modale
  function costruisciFinestra(el, props, istanza, spec, registri, eventi) {
    el.className = "t-finestra-overlay";
    el.setAttribute("role", "presentation");
    const dialogo = document.createElement("div");
    dialogo.className = "t-finestra";
    dialogo.setAttribute("role", "dialog");
    dialogo.setAttribute("aria-modal", "true");
    const intestazione = document.createElement("div");
    intestazione.className = "t-finestra-testa";
    const titolo = document.createElement("h2");
    titolo.className = "t-finestra-titolo";
    const chiudi = document.createElement("button");
    chiudi.type = "button";
    chiudi.className = "t-finestra-chiudi";
    chiudi.setAttribute("aria-label", "Chiudi finestra");
    chiudi.textContent = "×";
    intestazione.appendChild(titolo);
    intestazione.appendChild(chiudi);
    const contenuto = document.createElement("div");
    contenuto.className = "t-finestra-contenuto";
    dialogo.appendChild(intestazione);
    dialogo.appendChild(contenuto);
    el.appendChild(dialogo);
    el.__destinazioneFigli = contenuto;
    let ultimoFuoco = null;
    let ascoltatoreTasto = null;
    const chiudiFinestra = () => {
      if (eventi.chiudi) eseguiAzione(eventi.chiudi, { predefinito: null });
    };
    chiudi.addEventListener("click", chiudiFinestra);
    el.addEventListener("click", (e) => {
      if (e.target === el && (props.chiusura_su_sfondo == null || vero(props.chiusura_su_sfondo()))) {
        chiudiFinestra();
      }
    });
    istanza.effetti.push(creaEffetto(() => {
      const aperto = props.aperto ? vero(props.aperto()) : false;
      el.style.display = aperto ? "flex" : "none";
      el.setAttribute("aria-hidden", aperto ? "false" : "true");
      titolo.textContent = testo(props.titolo ? props.titolo() : "");
      if (props.larghezza) dialogo.style.maxWidth = cssInline("max-width", props.larghezza(), "misura");
      const lato = props.lato ? testo(props.lato()) : "centro";
      el.dataset.lato = lato;
      if (aperto && !ultimoFuoco) {
        ultimoFuoco = document.activeElement;
        const focusable = dialogo.querySelector("button, [href], input, select, textarea, [tabindex]:not([tabindex='-1'])");
        if (focusable) setTimeout(() => focusable.focus(), 0);
        ascoltatoreTasto = (e) => {
          if (e.key === "Escape") {
            e.preventDefault();
            chiudiFinestra();
          }
          if (e.key === "Tab") {
            const elementi = Array.from(dialogo.querySelectorAll("button, [href], input, select, textarea, [tabindex]:not([tabindex='-1'])"))
              .filter((n) => !n.disabled && n.offsetParent !== null);
            if (!elementi.length) return;
            const primo = elementi[0], ultimo = elementi[elementi.length - 1];
            if (e.shiftKey && document.activeElement === primo) {
              e.preventDefault(); ultimo.focus();
            } else if (!e.shiftKey && document.activeElement === ultimo) {
              e.preventDefault(); primo.focus();
            }
          }
        };
        document.addEventListener("keydown", ascoltatoreTasto);
      } else if (!aperto && ultimoFuoco) {
        if (ascoltatoreTasto) document.removeEventListener("keydown", ascoltatoreTasto);
        ascoltatoreTasto = null;
        try { ultimoFuoco.focus(); } catch (e) {}
        ultimoFuoco = null;
      }
    }));
    registri.push(() => {
      if (ascoltatoreTasto) document.removeEventListener("keydown", ascoltatoreTasto);
    });
  }

  // =================================================================== funzioni di libreria
  function apiFunzioni(istanza) {
    const radice = istanza.radice;
    const locale = {
      leggi: (chiave, predefinito) => {
        try {
          const v = localStorage.getItem("tessuto:" + testo(chiave));
          return v == null ? predefinito ?? null : JSON.parse(v);
        } catch (e) {
          return predefinito ?? null;
        }
      },
      scrivi: (chiave, valore) => {
        try {
          localStorage.setItem("tessuto:" + testo(chiave), JSON.stringify(valore));
          return true;
        } catch (e) {
          return false;
        }
      },
      elimina: (chiave) => {
        try {
          localStorage.removeItem("tessuto:" + testo(chiave));
          return true;
        } catch (e) {
          return false;
        }
      },
      tutto: () => {
        const risultato = {};
        try {
          for (let i = 0; i < localStorage.length; i++) {
            const chiave = localStorage.key(i);
            if (chiave && chiave.startsWith("tessuto:")) {
              risultato[chiave.slice(8)] = JSON.parse(localStorage.getItem(chiave));
            }
          }
        } catch (e) {}
        return risultato;
      },
    };
    return {
      testo: {
        maiuscolo: (v) => testo(v).toUpperCase(),
        minuscolo: (v) => testo(v).toLowerCase(),
        lunghezza: (v) => Array.from(testo(v)).length,
        contiene: (v, cercato) => testo(v).includes(testo(cercato)),
        inizia_con: (v, cercato) => testo(v).startsWith(testo(cercato)),
        finisce_con: (v, cercato) => testo(v).endsWith(testo(cercato)),
        sostituisci: (v, da, a) => testo(v).split(testo(da)).join(testo(a)),
        dividi: (v, separatore) => testo(v).split(testo(separatore)),
        unito: (elenco, separatore) => (Array.isArray(elenco) ? elenco.map(testo) : []).join(testo(separatore)),
        ritaglia: (v) => testo(v).trim(),
        ripeti: (v, n) => testo(v).repeat(Math.max(0, numero(n))),
        tronca: (v, n) => {
          const s = testo(v), limite = numero(n);
          return s.length > limite ? s.slice(0, limite) + "…" : s;
        },
        formatta: (modello, dati) => {
          let s = testo(modello);
          if (èMappa(dati)) {
            for (const k of Object.keys(dati)) s = s.split("{" + k + "}").join(testo(dati[k]));
          } else if (Array.isArray(dati)) {
            dati.forEach((v, i) => { s = s.split("{" + i + "}").join(testo(v)); });
          }
          return s;
        },
        in_codice: (v) => encodeURIComponent(testo(v)),
        da_codice: (v) => {
          try { return decodeURIComponent(testo(v)); } catch (e) { return testo(v); }
        },
        confronta: (a, b) => confronta(a, b),
        iniziali: (v) => testo(v).split(/\s+/).filter(Boolean).slice(0, 2).map((p) => p[0]).join("").toUpperCase(),
      },
      elenco: {
        lunghezza: (v) => (Array.isArray(v) ? v.length : 0),
        vuoto: (v) => !Array.isArray(v) || v.length === 0,
        somma: (v) => (Array.isArray(v) ? v.reduce((a, b) => a + numero(b), 0) : 0),
        media: (v) => (Array.isArray(v) && v.length ? v.reduce((a, b) => a + numero(b), 0) / v.length : 0),
        minimo: (v) => (Array.isArray(v) && v.length ? Math.min(...v.map(numero)) : null),
        massimo: (v) => (Array.isArray(v) && v.length ? Math.max(...v.map(numero)) : null),
        primo: (v) => (Array.isArray(v) && v.length ? v[0] : null),
        ultimo: (v) => (Array.isArray(v) && v.length ? v[v.length - 1] : null),
        primi: (v, n) => (Array.isArray(v) ? v.slice(0, Math.max(0, numero(n))) : []),
        ultimi: (v, n) => (Array.isArray(v) ? v.slice(Math.max(0, v.length - numero(n))) : []),
        ordinato: (v) => (Array.isArray(v) ? copia(v).sort(confronta) : []),
        invertito: (v) => (Array.isArray(v) ? copia(v).reverse() : []),
        unito: (a, b) => (Array.isArray(a) ? a : []).concat(Array.isArray(b) ? b : []),
        filtra: (v, f) => (Array.isArray(v) && typeof f === "function" ? v.filter((x) => vero(f(x))) : []),
        mappa: (v, f) => (Array.isArray(v) && typeof f === "function" ? v.map((x) => f(x)) : []),
        trova: (v, f) => (Array.isArray(v) && typeof f === "function" ? (v.find((x) => vero(f(x))) ?? null) : null),
        contiene: (v, x) => (Array.isArray(v) ? v.some((y) => uguale(y, x)) : false),
        indice_di: (v, x) => (Array.isArray(v) ? v.findIndex((y) => uguale(y, x)) : -1),
        intervallo: (a, b) => {
          const inizio = numero(a), fine = numero(b), r = [];
          for (let i = inizio; i <= fine; i++) r.push(i);
          return r;
        },
        a_testo: (v) => (Array.isArray(v) ? v.map(testo) : []),
        raggruppa: (v, campoNome) => {
          const r = {};
          if (Array.isArray(v)) {
            for (const voce of v) {
              const chiave = testo(campo(voce, testo(campoNome)));
              if (!r[chiave]) r[chiave] = [];
              r[chiave].push(voce);
            }
          }
          return r;
        },
        somma_per: (v, campoGruppo, campoValore) => {
          const mappa = {};
          if (Array.isArray(v)) {
            for (const voce of v) {
              const chiave = testo(campo(voce, testo(campoGruppo)));
              mappa[chiave] = (mappa[chiave] || 0) + numero(campo(voce, testo(campoValore)));
            }
          }
          return Object.keys(mappa).map((k) => ({ chiave: k, valore: mappa[k] }));
        },
      },
      numero: {
        intero: (v) => Math.trunc(numero(v)),
        decimale: (v) => numero(v),
        reale: (v) => numero(v),
        arrotonda: (v, cifre) => arrotonda(numero(v), numero(cifre)),
        formatta: (v, cifre) => formattaNumero(numero(v), numero(cifre)),
        assoluto: (v) => Math.abs(numero(v)),
        limite: (v, minimo, massimo) => Math.min(numero(massimo), Math.max(numero(minimo), numero(v))),
        casuale: (minimo, massimo) => numero(minimo) + Math.random() * (numero(massimo) - numero(minimo)),
      },
      data: {
        adesso: () => new Date().toISOString(),
        oggi: () => new Date().toISOString().slice(0, 10),
        formatta: (v, formato) => formattaData(v, formato),
        parti: (v) => {
          const d = v instanceof Date ? v : new Date(v);
          if (Number.isNaN(d.getTime())) return {};
          return {
            anno: d.getFullYear(), mese: d.getMonth() + 1, giorno: d.getDate(),
            ore: d.getHours(), minuti: d.getMinutes(), secondi: d.getSeconds(),
          };
        },
        differenza_giorni: (a, b) => {
          const da = new Date(a), a2 = new Date(b);
          return Math.round((a2 - da) / 86400000);
        },
        aggiungi_giorni: (v, giorni) => {
          const d = new Date(v);
          d.setDate(d.getDate() + numero(giorni));
          return d.toISOString();
        },
      },
      casuale: {
        numero: (minimo, massimo) => numero(minimo) + Math.random() * (numero(massimo) - numero(minimo)),
        intero: (minimo, massimo) => Math.floor(numero(minimo) + Math.random() * (numero(massimo) - numero(minimo) + 1)),
        scelta: (v) => (Array.isArray(v) && v.length ? v[Math.floor(Math.random() * v.length)] : null),
      },
      locale,
      pagina: {
        corrente: () => rottaCorrente(),
        parametri: () => radice.parametri(),
        vai: (percorso) => { naviga(testo(percorso)); return null; },
        indietro: () => { history.back(); return null; },
        tema: (nome) => { radice.tema(testo(nome)); return null; },
      },
      ponte: {
        carica: (percorso, file, campi) => caricaFile(istanza, percorso, file, campi),
        scarica: (percorso, nome) => scaricaFile(percorso, nome),
        ascolta: (percorso, azione) => ascoltaEventi(istanza, percorso, azione),
      },
    };
  }

  function formattaData(valore, formato) {
    const d = valore instanceof Date ? valore : new Date(valore);
    if (Number.isNaN(d.getTime())) return "";
    const f = formato || "%d/%m/%Y";
    const p2 = (n) => String(n).padStart(2, "0");
    return f
      .replace(/%Y/g, String(d.getFullYear()))
      .replace(/%m/g, p2(d.getMonth() + 1))
      .replace(/%d/g, p2(d.getDate()))
      .replace(/%H/g, p2(d.getHours()))
      .replace(/%M/g, p2(d.getMinutes()))
      .replace(/%S/g, p2(d.getSeconds()));
  }

  // =================================================================== ponte HTTP
  function leggiCookie(nome) {
    const parti = document.cookie ? document.cookie.split(";") : [];
    for (const parte of parti) {
      const [k, ...v] = parte.trim().split("=");
      if (k === nome) return decodeURIComponent(v.join("="));
    }
    return "";
  }

  function ponte(istanza, namespace, nome, argomenti) {
    const radice = istanza.radice;
    const contratto = radice.contratti[namespace];
    if (!contratto || !contratto.endpoint[nome]) {
      return Promise.reject(new ErrorePonte("Contratto non trovato: " + namespace + "." + nome, { codice: "TS-0705" }));
    }
    const endpoint = contratto.endpoint[nome];
    const posizionali = (argomenti && argomenti.p) || [];
    const nominati = (argomenti && argomenti.n) || {};
    const parametri = {};
    const nomi = Object.keys(endpoint.richiesta);
    nomi.forEach((nomeParametro, indice) => {
      if (Object.prototype.hasOwnProperty.call(nominati, nomeParametro)) {
        parametri[nomeParametro] = nominati[nomeParametro];
      } else if (indice < posizionali.length) {
        parametri[nomeParametro] = posizionali[indice];
      } else if (endpoint.richiesta[nomeParametro].obbligatorio) {
        throw new ErrorePonte("Parametro obbligatorio mancante: " + nomeParametro, {
          codice: "TS-0304", endpoint: endpoint.percorso,
        });
      } else {
        parametri[nomeParametro] = endpoint.richiesta[nomeParametro].predefinito;
      }
    });
    let percorso = endpoint.percorso;
    const query = [];
    for (const chiave of Object.keys(parametri)) {
      const segnaposto = ":" + chiave;
      if (percorso.indexOf(segnaposto) >= 0) {
        percorso = percorso.split(segnaposto).join(encodeURIComponent(testo(parametri[chiave])));
        delete parametri[chiave];
      }
    }
    for (const chiave of Object.keys(parametri)) {
      const v = parametri[chiave];
      if (v === null || v === undefined) continue;
      if (Array.isArray(v)) {
        for (const elemento of v) query.push(encodeURIComponent(chiave) + "=" + encodeURIComponent(testo(elemento)));
      } else {
        query.push(encodeURIComponent(chiave) + "=" + encodeURIComponent(testo(v)));
      }
    }
    const metodo = endpoint.metodo || "GET";
    const intestazioni = { Accept: "application/json" };
    const csrf = leggiCookie("trama_csrf");
    if (csrf) intestazioni["X-Trama-CSRF"] = csrf;
    let corpo = null;
    let url = percorso;
    if (metodo === "GET" || metodo === "HEAD") {
      if (query.length) url += (url.indexOf("?") >= 0 ? "&" : "?") + query.join("&");
    } else {
      intestazioni["Content-Type"] = "application/json";
      corpo = JSON.stringify(parametri);
    }
    const controllore = new AbortController();
    istanza.controllers.push(controllore);
    const timeout = setTimeout(() => controllore.abort(), 20000);
    return fetch(url, {
      method: metodo,
      headers: intestazioni,
      body: corpo,
      credentials: "same-origin",
      signal: controllore.signal,
    })
      .then(async (risposta) => {
        const tipo = risposta.headers.get("content-type") || "";
        let dati = null;
        if (tipo.indexOf("application/json") >= 0) {
          try { dati = await risposta.json(); } catch (e) { dati = null; }
        } else {
          dati = await risposta.text();
        }
        if (!risposta.ok) {
          const messaggio = èMappa(dati) && (dati.messaggio || dati.errore)
            ? dati.messaggio || dati.errore
            : "Richiesta fallita (" + risposta.status + ")";
          throw new ErrorePonte(messaggio, {
            codice: (èMappa(dati) && dati.codice) || "TS-0903",
            stato: risposta.status,
            dati,
            endpoint: endpoint.percorso,
          });
        }
        if (endpoint.risposta && endpoint.risposta.tipo !== "qualsiasi") {
          validaRisposta(endpoint.risposta, dati, endpoint.percorso);
        }
        return dati;
      })
      .catch((e) => {
        if (e instanceof ErrorePonte) throw e;
        if (e && e.name === "AbortError") {
          throw new ErrorePonte("La richiesta è stata annullata o è scaduta.", {
            codice: "TS-0903", endpoint: endpoint.percorso,
          });
        }
        throw new ErrorePonte("Errore di rete: " + (e && e.message ? e.message : e), {
          codice: "TS-0903", endpoint: endpoint.percorso,
        });
      })
      .finally(() => {
        clearTimeout(timeout);
        const pos = istanza.controllers.indexOf(controllore);
        if (pos >= 0) istanza.controllers.splice(pos, 1);
      });
  }

  function validaRisposta(schema, valore, percorso) {
    if (!schema) return;
    if (schema.facoltativo && (valore === null || valore === undefined)) return;
    const erroreTipo = (atteso) => {
      throw new ErrorePonte("Risposta non conforme al contratto: " + percorso + " dovrebbe essere " + atteso, {
        codice: "TS-0706", atteso, ricevuto: valore,
      });
    };
    switch (schema.tipo) {
      case "struttura":
        if (!èMappa(valore)) erroreTipo("una struttura " + schema.nome);
        for (const campoNome of Object.keys(schema.campi)) {
          const sotto = schema.campi[campoNome];
          if (!(campoNome in valore)) {
            if (sotto.facoltativo) continue;
            throw new ErrorePonte("Risposta non conforme: manca il campo " + percorso + "." + campoNome, {
              codice: "TS-0706",
            });
          }
          validaRisposta(sotto, valore[campoNome], percorso + "." + campoNome);
        }
        return;
      case "lista":
        if (!Array.isArray(valore)) erroreTipo("una lista");
        valore.forEach((v, i) => validaRisposta(schema.elemento, v, percorso + "[" + i + "]"));
        return;
      case "intero":
      case "decimale":
      case "reale":
        if (typeof valore !== "number") erroreTipo("un numero");
        return;
      case "logico":
        if (typeof valore !== "boolean") erroreTipo("un logico");
        return;
      case "testo":
      case "data":
      case "istante":
        if (typeof valore !== "string") erroreTipo("un testo");
        return;
      case "mappa":
        if (!èMappa(valore)) erroreTipo("una mappa");
        return;
      default:
        return;
    }
  }

  function caricaFile(istanza, percorso, file, campi) {
    const dati = new FormData();
    if (file && file.file) dati.append("file", file.file);
    else if (file instanceof File) dati.append("file", file);
    if (èMappa(campi)) for (const k of Object.keys(campi)) dati.append(k, testo(campi[k]));
    const controllore = new AbortController();
    istanza.controllers.push(controllore);
    const csrf = leggiCookie("trama_csrf");
    const intestazioni = csrf ? { "X-Trama-CSRF": csrf } : {};
    return fetch(testo(percorso), {
      method: "POST", body: dati, headers: intestazioni, credentials: "same-origin",
      signal: controllore.signal,
    }).then(async (r) => {
      const datiRisposta = await r.json().catch(() => null);
      if (!r.ok) throw new ErrorePonte("Caricamento fallito", { stato: r.status, dati: datiRisposta });
      return datiRisposta;
    });
  }

  function ascoltaEventi(istanza, percorso, azione) {
    if (!global.EventSource) return false;
    try {
      const sorgente = new EventSource(testo(percorso), { withCredentials: true });
      istanza.eventSources = istanza.eventSources || [];
      istanza.eventSources.push(sorgente);
      const gestisci = (evento) => {
        let dato = evento.data;
        try { dato = JSON.parse(evento.data); } catch (e) {}
        const normalizzato = { valore: dato, dato, tipo: evento.type, predefinito: null };
        if (typeof azione === "function") eseguiAzione(azione, normalizzato);
      };
      sorgente.addEventListener("messaggio", gestisci);
      sorgente.onmessage = gestisci;
      return true;
    } catch (e) {
      return false;
    }
  }

  function scaricaFile(percorso, nome) {
    return fetch(testo(percorso), { credentials: "same-origin" })
      .then((r) => {
        if (!r.ok) throw new ErrorePonte("Download fallito", { stato: r.status });
        return r.blob();
      })
      .then((blob) => {
        const url = URL.createObjectURL(blob);
        const a = document.createElement("a");
        a.href = url;
        a.download = testo(nome || "download");
        document.body.appendChild(a);
        a.click();
        a.remove();
        setTimeout(() => URL.revokeObjectURL(url), 1000);
        return true;
      });
  }

  // =================================================================== router e avvio
  function rottaCorrente() {
    const grezzo = (global.location.hash || "").replace(/^#/, "");
    if (!grezzo) return "/";
    return grezzo.startsWith("/") ? grezzo : "/" + grezzo;
  }

  function naviga(percorso) {
    let p = testo(percorso).trim();
    if (!p.startsWith("/")) p = "/" + p;
    const attuale = rottaCorrente();
    if (p === attuale) {
      if (typeof global.__tessutoRicarica === "function") global.__tessutoRicarica();
      return;
    }
    global.location.hash = p;
  }

  function corrisponde(percorso, modello) {
    const p = percorso.replace(/\/+$/, "") || "/";
    const m = modello.replace(/\/+$/, "") || "/";
    const ps = p.split("/").filter(Boolean);
    const ms = m.split("/").filter(Boolean);
    if (ps.length !== ms.length) return null;
    const parametri = {};
    for (let i = 0; i < ms.length; i++) {
      if (ms[i].startsWith(":")) parametri[ms[i].slice(1)] = decodeURIComponent(ps[i]);
      else if (ms[i] !== ps[i]) return null;
    }
    return parametri;
  }

  function avvia(pacchetto) {
    if (!pacchetto || pacchetto.versione_ir !== VERSIONE_IR) {
      throw new ErroreRuntime("TS-0902", "Il pacchetto è stato compilato con un IR incompatibile.", {
        atteso: VERSIONE_IR, ricevuto: pacchetto && pacchetto.versione_ir,
      });
    }
    if (global.__TESSUTO_AVVIATO__) return;
    global.__TESSUTO_AVVIATO__ = true;
    const app = pacchetto.app || {};
    const fabbriche = pacchetto.fabbriche || {};
    const fabbricheStore = pacchetto.fabbricheStore || {};
    const fabbrichePerNome = {};
    for (const nome of Object.keys(pacchetto.fabbricheNomi || {})) {
      const chiave = pacchetto.fabbricheNomi[nome];
      if (fabbriche[chiave]) fabbrichePerNome[nome] = fabbriche[chiave];
    }
    const radice = {
      stores: {},
      contratti: pacchetto.contratti || {},
      fabbrichePerNome,
      rotta: creaSegnale(rottaCorrente()),
      parametri: creaSegnale({}),
      avvio: creaSegnale(null),
      effetti: [],
      figli: [],
      slots: {},
      eventi: {},
      controllers: [],
      vivo: true,
      salvataggi: new Map(),
      tema: (nome) => {
        document.documentElement.setAttribute("data-tema", testo(nome));
        try { localStorage.setItem("tessuto:tema", testo(nome)); } catch (e) {}
      },
    };
    const istanzaRadice = {
      radice,
      genitore: null,
      effetti: [],
      nascita: [],
      morte: [],
      figli: [],
      slots: {},
      eventi: {},
      controllers: [],
      vivo: true,
      scope: "",
      stati: [],
      contatoreFigli: 0,
      percorso: "",
    };
    // Sviluppo: ripristina la fotografia dello stato salvata prima della ricarica.
    let fotografia = null;
    if (global.__TESSUTO_DEV__) {
      try {
        const grezzo = global.sessionStorage.getItem("tessuto:stato");
        if (grezzo) {
          fotografia = JSON.parse(grezzo);
          if (fotografia && fotografia.rotta === rottaCorrente() && èMappa(fotografia.istanze)) {
            for (const percorso of Object.keys(fotografia.istanze)) {
              radice.salvataggi.set(percorso, fotografia.istanze[percorso]);
            }
          }
        }
      } catch (e) {
        fotografia = null;
      }
    }
    const Cbase = creaContesto(istanzaRadice);
    // temi
    const temaIniziale = (() => {
      try { return localStorage.getItem("tessuto:tema") || app.tema || "chiaro"; }
      catch (e) { return app.tema || "chiaro"; }
    })();
    radice.tema(temaIniziale);
    if (app.titolo) document.title = app.titolo;

    // serbatoi globali
    for (const nome of Object.keys(pacchetto.serbatoi || {})) {
      const definizione = pacchetto.serbatoi[nome];
      const fabbrica = fabbricheStore[nome];
      if (!fabbrica) continue;
      try {
        const risultato = fabbrica(Cbase);
        radice.stores[nome] = Object.assign({}, risultato.stato || {}, risultato.derivati || {});
        radice.stores[nome].azioni = risultato.azioni || {};
      } catch (e) {
        segnalaErrore(e);
        radice.stores[nome] = { stato: {}, derivati: {}, azioni: {} };
      }
    }

    const contenitore = document.getElementById("tessuto-app") || (() => {
      const d = document.createElement("div");
      d.id = "tessuto-app";
      document.body.appendChild(d);
      return d;
    })();
    contenitore.innerHTML = "";
    let smontaPagina = null;

    function paginaPerPercorso(percorso) {
      const percorsi = app.percorsi || [];
      for (const rotta of percorsi) {
        const parametri = corrisponde(percorso, rotta.percorso);
        if (parametri === null) continue;
        if (typeof rotta.guardia === "function") {
          let consentito = false;
          try {
            consentito = vero(rotta.guardia(Cbase));
          } catch (e) {
            segnalaErrore(e);
            consentito = false;
          }
          if (!consentito) continue;
        }
        return { chiave: rotta.chiave, percorso: rotta.percorso, parametri };
      }
      return null;
    }

    function mostraNonTrovata(percorso) {
      const blocco = document.createElement("div");
      blocco.style.cssText = "max-width:640px;margin:12vh auto;padding:32px;font-family:system-ui;text-align:center";
      const titolo = document.createElement("h1");
      titolo.textContent = "Pagina non trovata";
      const testoP = document.createElement("p");
      testoP.textContent = "Nessuna pagina corrisponde a " + percorso + ".";
      const link = document.createElement("a");
      link.href = "#/";
      link.textContent = "Torna alla pagina iniziale";
      blocco.appendChild(titolo);
      blocco.appendChild(testoP);
      blocco.appendChild(link);
      contenitore.appendChild(blocco);
      return () => blocco.remove();
    }

    function montaPagina() {
      const percorso = rottaCorrente();
      radice.rotta.set(percorso);
      if (smontaPagina) {
        try { smontaPagina(); } catch (e) { segnalaErrore(e); }
        smontaPagina = null;
      }
      contenitore.innerHTML = "";
      const trovata = paginaPerPercorso(percorso);
      if (!trovata) {
        const chiaveRiserva = app.altrimenti;
        if (chiaveRiserva && fabbriche[chiaveRiserva]) {
          radice.parametri.set({});
          smontaPagina = creaComponente(fabbriche[chiaveRiserva], {}, {}, {}, istanzaRadice, contenitore, null, null, "altrimenti")[0];
          return;
        }
        smontaPagina = mostraNonTrovata(percorso);
        return;
      }
      radice.parametri.set(trovata.parametri || {});
      const fabbrica = fabbriche[trovata.chiave];
      if (!fabbrica) {
        smontaPagina = mostraNonTrovata(percorso);
        return;
      }
      smontaPagina = creaComponente(fabbrica, {}, {}, {}, istanzaRadice, contenitore, null, null, trovata.chiave)[0];
      global.scrollTo({ top: 0, behavior: "instant" in global ? "instant" : "auto" });
    }

    function raccogliStato(istanza, risultato) {
      if (!istanza || !istanza.vivo) return risultato;
      if (istanza.percorso && istanza.stati.length) {
        const valori = {};
        let utile = false;
        for (const [chiave, segnale] of istanza.stati) {
          const valore = segnale.peek();
          if (typeof valore === "function") continue;
          valori[chiave] = valore;
          utile = true;
        }
        if (utile) risultato[istanza.percorso] = valori;
      }
      for (const figlio of istanza.figli || []) raccogliStato(figlio, risultato);
      return risultato;
    }

    function salvaStatoSviluppo() {
      if (!global.__TESSUTO_DEV__) return;
      try {
        const istanze = raccogliStato(istanzaRadice, {});
        global.sessionStorage.setItem(
          "tessuto:stato",
          JSON.stringify({ rotta: rottaCorrente(), istanze, quando: Date.now() })
        );
      } catch (e) {
        /* stato non serializzabile: si ricade sulla ricarica senza conservazione */
      }
    }

    function consumaStatoSviluppo() {
      if (!global.__TESSUTO_DEV__) return;
      try {
        global.sessionStorage.removeItem("tessuto:stato");
      } catch (e) {
        /* niente da fare */
      }
    }

    global.__tessutoSalvaStato = salvaStatoSviluppo;
    global.__tessutoRicarica = montaPagina;
    global.addEventListener("hashchange", () => {
      try { montaPagina(); } catch (e) { segnalaErrore(e); }
    });

    if (app.avvio) {
      fetch(app.avvio, { credentials: "same-origin", headers: { Accept: "application/json" } })
        .then((r) => (r.ok ? r.json() : null))
        .then((dati) => {
          radice.avvio.set(dati);
          // convenzione: se esiste un serbatoio «Sessione», i campi restituiti dall'endpoint
          // di avvio popolano gli stati omonimi. È ciò che permette di ripristinare la sessione
          // dopo un ricaricamento senza duplicare la logica nel frontend.
          const sessione = radice.stores.Sessione;
          if (sessione && èMappa(dati)) {
            for (const chiave of Object.keys(dati)) {
              if (sessione[chiave] && typeof sessione[chiave].set === "function") {
                sessione[chiave].set(dati[chiave]);
              }
            }
          }
        })
        .catch(() => {})
        .finally(() => {
          try { montaPagina(); } catch (e) { segnalaErrore(e); }
          consumaStatoSviluppo();
        });
    } else {
      montaPagina();
      consumaStatoSviluppo();
    }

    // sviluppo: ricarica automatica via Server-Sent Events
    if (global.__TESSUTO_DEV__ && global.EventSource) {
      try {
        const sorgente = new EventSource("/__tessuto/eventi");
        sorgente.addEventListener("ricarica", () => {
          salvaStatoSviluppo();
          global.location.reload();
        });
        sorgente.addEventListener("errore-compilazione", (evento) => {
          try {
            const dati = JSON.parse(evento.data);
            mostraErroreSviluppo({ codice: "TS-0801", messaggio: dati.messaggio || "Errore di compilazione", file: dati.file || "", riga: dati.riga || 0 });
          } catch (e) {}
        });
      } catch (e) {}
    }
  }

  global.TessutoRuntime = {
    versione: VERSIONE_IR,
    avvia,
    naviga,
    ErroreRuntime,
    ErrorePonte,
    _interni: { creaSegnale, creaDerivato, creaEffetto, validaRisposta },
  };
})(typeof window !== "undefined" ? window : globalThis);

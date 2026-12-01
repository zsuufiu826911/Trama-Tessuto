"""Compilatore di progetto Tessuto.

Orchestrada le fasi:

    sorgente .tessuto
      → lessico → sintassi → AST
      → semantica (nomi, tipi, componenti, stile, reattività)
      → IR
      → generazione HTML/CSS/JavaScript

`compila` è l'unico punto d'ingresso usato dalla CLI e dagli strumenti di sviluppo.
"""

from __future__ import annotations

import os
from dataclasses import dataclass, field
from typing import Optional

from .diagnostica import ErroreTessuto, RaccoltaDiagnosi, errore
from .generatore import Pacchetto, genera_pacchetto
from .ir import ErroreIR, costruisci_ir
from .semantica import Analisi, analizza_progetto


@dataclass
class RisultatoCompilazione:
    ingresso: str
    uscita: str
    analisi: Optional[Analisi] = None
    ir: Optional[dict] = None
    pacchetto: Optional[Pacchetto] = None
    diagnosi: RaccoltaDiagnosi = field(default_factory=RaccoltaDiagnosi)

    @property
    def riuscita(self) -> bool:
        return self.pacchetto is not None and not self.diagnosi.ha_errori()

    def riepilogo(self) -> str:
        if self.riuscita and self.pacchetto is not None:
            return (
                f"Compilazione riuscita: {self.pacchetto.componenti} componenti, "
                f"{len(self.pacchetto.file)} file in {self.uscita} "
                f"({self.pacchetto.dimensione // 1024} KB)."
            )
        if self.diagnosi.ha_errori():
            return "Compilazione non riuscita:\n\n" + self.diagnosi.formatta() + "\n\n" + self.diagnosi.riepilogo()
        return "Compilazione non riuscita."


# ============================================================================ ingresso
def _candidati(cartella: str) -> list[str]:
    return [
        os.path.join(cartella, "app.tessuto"),
        os.path.join(cartella, "tessuto.tessuto"),
        os.path.join(cartella, "pagine", "app.tessuto"),
        os.path.join(cartella, "frontend", "app.tessuto"),
        os.path.join(cartella, "src", "app.tessuto"),
    ]


def individua_ingresso(percorso: str) -> str:
    """Trova il file `.tessuto` d'ingresso a partire da un file o da una cartella."""
    percorso = os.path.abspath(percorso)
    if os.path.isfile(percorso):
        if not percorso.endswith(".tessuto"):
            raise errore(
                "TS-0803",
                f"Il file «{percorso}» non è un sorgente Tessuto.",
                suggerimento="Indicare un file con estensione .tessuto.",
            )
        return percorso
    if not os.path.isdir(percorso):
        raise errore("TS-0701", f"Il percorso «{percorso}» non esiste.")
    for candidato in _candidati(percorso):
        if os.path.isfile(candidato):
            return candidato
    # prima applicazione trovata, escludendo le cartelle di uscita
    esclusi = {"pubblico", "dist", "distribuzione", "node_modules", ".git", "__pycache__"}
    for radice, cartelle, file in os.walk(percorso):
        cartelle[:] = [c for c in cartelle if c not in esclusi]
        for nome in sorted(file):
            if nome.endswith(".tessuto"):
                return os.path.join(radice, nome)
    raise errore(
        "TS-0803",
        f"Nessun sorgente Tessuto trovato in «{percorso}».",
        suggerimento="Aggiungere un file app.tessuto nella cartella del progetto.",
    )


def cartella_progetto(ingresso: str) -> str:
    """Risale fino alla cartella che contiene `trama.toml`, se esiste."""
    cartella = os.path.dirname(os.path.abspath(ingresso))
    while True:
        if os.path.isfile(os.path.join(cartella, "trama.toml")):
            return cartella
        superiore = os.path.dirname(cartella)
        if superiore == cartella:
            return os.path.dirname(os.path.abspath(ingresso))
        cartella = superiore


def cartella_uscita_predefinita(ingresso: str) -> str:
    return os.path.join(cartella_progetto(ingresso), "pubblico")


# ============================================================================ controllo
def controlla(ingresso: str) -> RisultatoCompilazione:
    """Esegue lessico, sintassi e semantica senza generare codice."""
    ingresso = os.path.abspath(ingresso)
    risultato = RisultatoCompilazione(ingresso=ingresso, uscita="")
    try:
        analisi = analizza_progetto(ingresso)
    except ErroreTessuto as causa:
        risultato.diagnosi.errore(causa)
        return risultato
    risultato.analisi = analisi
    risultato.diagnosi.estendi(analisi.diagnosi.voci)
    return risultato


# ============================================================================ compilazione
def compila(
    ingresso: str,
    uscita: Optional[str] = None,
    *,
    sviluppo: bool = False,
    radice: Optional[str] = None,
) -> RisultatoCompilazione:
    """Compila un progetto Tessuto e scrive il pacchetto nella cartella di uscita."""
    ingresso = os.path.abspath(ingresso)
    uscita = os.path.abspath(uscita or cartella_uscita_predefinita(ingresso))
    risultato = RisultatoCompilazione(ingresso=ingresso, uscita=uscita)
    try:
        analisi = analizza_progetto(ingresso, radice)
    except ErroreTessuto as causa:
        risultato.diagnosi.errore(causa)
        return risultato
    risultato.analisi = analisi
    risultato.diagnosi.estendi(analisi.diagnosi.voci)
    if risultato.diagnosi.ha_errori():
        return risultato
    try:
        ir = costruisci_ir(analisi)
        risultato.ir = ir
        pacchetto = genera_pacchetto(ir, uscita, sviluppo=sviluppo)
    except ErroreIR as causa:
        risultato.diagnosi.errore(errore("TS-0801", str(causa)))
        return risultato
    except OSError as causa:
        risultato.diagnosi.errore(
            errore("TS-0802", f"Impossibile scrivere il pacchetto in «{uscita}»: {causa}")
        )
        return risultato
    risultato.pacchetto = pacchetto
    return risultato


def compila_progetto(percorso: str, **opzioni) -> RisultatoCompilazione:
    return compila(individua_ingresso(percorso), **opzioni)


# ============================================================================ creazione
TESSUTO_INIZIALE = """# Applicazione Tessuto generata da «trama crea».
# Avvio: trama sviluppa

componente Benvenuto
    filo conteggio : intero = 0

    azione incrementa
        aggiorna conteggio con conteggio + 1

    stile
        radice
            spaziatura: 28
            spazio: 16
            sfondo: @superficie
            bordo: 1 solido @bordo
            raggio: @raggio
        .numero
            dimensione: 32
            peso: forte
        .testo
            testo: @tenue
            dimensione: 14

    tessuto
        colonna
            testo contenuto: «Ciao da Trama Tessuto» classe: «numero»
            testo contenuto: «Hai premuto {conteggio} volte.» classe: «testo»
            bottone tipo: «primario» premuto: incrementa
                testo «Incrementa»

pagina Home
    tessuto
        colonna spaziatura: 24
            IntestazionePagina titolo: «La tua applicazione Tessuto»; sottotitolo: «Modifica app.tessuto per iniziare.»
            Scheda
                Benvenuto

applicazione Applicazione
    titolo: «Trama Tessuto»
    tema: «chiaro»
    percorso «/» pagina Home
    altrimenti pagina Home
chiudi applicazione
"""

TEMA_INIZIALE = """tema chiaro
    sfondo: «#f8fafc»
    superficie: «#ffffff»
    testo: «#0f172a»
    tenue: «#64748b»
    bordo: «#e2e8f0»
    primario: «#2563eb»
    primario_testo: «#ffffff»
    pericolo: «#b91c1c»
    successo: «#15803d»
    attenzione: «#b45309»
    raggio: 10
"""

SERVIZIO_INIZIALE = """# Servizio Trama per l'applicazione Tessuto.
# Compilare il frontend con «trama compila» e avviare con «trama servi servizi/app.trama».

servizio Applicazione
    ascolta porta 47823
    monta cartella «../pubblico» su «/»

    percorso «/api/salute» metodo GET
        rispondi (stato: 200; tipo: «application/json»; corpo: (stato: «ok»))
    chiudi percorso
chiudi servizio
"""


def crea_progetto(cartella: str, nome: Optional[str] = None) -> list[str]:
    """Crea un progetto Tessuto minimo ma eseguibile. Restituisce i file creati."""
    cartella = os.path.abspath(cartella)
    nome = nome or os.path.basename(cartella.rstrip(os.sep)) or "applicazione"
    if os.path.exists(cartella) and os.listdir(cartella):
        raise errore(
            "TS-0803",
            f"La cartella «{cartella}» non è vuota.",
            suggerimento="Creare il progetto in una cartella nuova o vuota.",
        )
    os.makedirs(os.path.join(cartella, "servizi"), exist_ok=True)
    os.makedirs(os.path.join(cartella, "pubblico"), exist_ok=True)
    file: list[str] = []
    manifesto = f"""[progetto]
nome = "{nome}"
versione = "0.1.0"
ingresso = "servizi/app.trama"
descrizione = "Applicazione Trama + Tessuto"
licenza = "didattico"

[frontend]
ingresso = "app.tessuto"
uscita = "pubblico"
"""
    for percorso, contenuto in (
        ("trama.toml", manifesto),
        ("app.tessuto", TESSUTO_INIZIALE),
        ("servizi/app.trama", SERVIZIO_INIZIALE),
        (".gitignore", "pubblico/\n*.db\n__pycache__/\n"),
    ):
        completo = os.path.join(cartella, percorso)
        with open(completo, "w", encoding="utf-8") as f:
            f.write(contenuto)
        file.append(completo)
    return file

"""Trama Tessuto — linguaggio nativo per interfacce web.

Tessuto è il sottosistema frontend dell'ecosistema Trama. Ha un proprio lessico, una propria
grammatica, un proprio albero sintattico, una propria semantica e un proprio compilatore verso
HTML/CSS/JavaScript. Non è un modello HTML con parole italiane: descrive *tele di componenti*
con stato reattivo, stile con ambito e un runtime browser dedicato.

Il nome riprende la metafora tessile di Trama: i componenti sono tessuti, lo stato è l'ordito,
le dipendenze reattive sono fili e il montaggio è la tessitura.
"""

from __future__ import annotations

NOME = "Trama Tessuto"
VERSIONE = "0.2.0"
ESTENSIONE = ".tessuto"
MOTTO = "Ordire stato, tessere interfacce."

#: Versione del formato dell'IR e del runtime browser. Compilatore e runtime devono
#: dichiarare la stessa versione: il runtime rifiuta un pacchetto prodotto da un IR diverso.
VERSIONE_IR = 1

__all__ = ["NOME", "VERSIONE", "ESTENSIONE", "MOTTO", "VERSIONE_IR"]

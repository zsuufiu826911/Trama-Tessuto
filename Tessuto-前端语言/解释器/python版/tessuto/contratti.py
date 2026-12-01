"""Lettura dei contratti Trama Bridge.

Un contratto vive in un file `.trama`, accanto alle `struttura` che descrive:

    struttura Utente
        campo id : intero
        campo nome : testo

    contratto elenco_utenti
        percorso «/api/utenti»
        metodo «GET»
        richiesta pagina : intero = 1 ; cerca : testo = «»
        risposta lista(Utente)
        errori 401 ; 403
    chiudi contratto

Tessuto importa il file con `usa contratto «…/api.trama» come api` e ottiene un namespace
tipizzato `api.elenco_utenti(...)`. I tipi non vengono duplicati nel frontend: sono letti
dall'unica dichiarazione Trama. Il compilatore genera anche i validatori di risposta.
"""

from __future__ import annotations

import os
from dataclasses import dataclass, field
from typing import Any, Optional

from linguaggio.rappresentazione.nodi import (
    DichiarazioneContratto,
    DichiarazioneStruttura,
    Letterale,
    ListaEspressione,
    MappaEspressione,
    TestoLetterale,
    TipoNome,
    VoceMappa,
)
from linguaggio.sintassi.dichiarazioni import analizza_file

from .diagnostica import ErroreTessuto, errore


@dataclass
class CampoContratto:
    nome: str
    tipo: str
    predefinito: Optional[Any] = None


@dataclass
class StrutturaContratto:
    nome: str
    campi: list[CampoContratto] = field(default_factory=list)

    def tipo_campo(self, nome: str) -> Optional[str]:
        for campo in self.campi:
            if campo.nome == nome:
                return campo.tipo
        return None


@dataclass
class ParametroContratto:
    nome: str
    tipo: str
    predefinito: Optional[Any] = None
    obbligatorio: bool = True


@dataclass
class Contratto:
    nome: str
    percorso: str
    metodo: str
    richiesta: list[ParametroContratto] = field(default_factory=list)
    risposta: str = "qualsiasi"
    errori: list[int] = field(default_factory=list)
    descrizione: str = ""
    file: str = ""
    namespace: str = "api"


@dataclass
class ModuloContratti:
    file: str
    namespace: str
    strutture: dict[str, StrutturaContratto] = field(default_factory=dict)
    contratti: dict[str, Contratto] = field(default_factory=dict)
    rotte: set[tuple[str, str]] = field(default_factory=set)

    def struttura(self, nome: str) -> Optional[StrutturaContratto]:
        return self.strutture.get(nome)

    def contratto(self, nome: str) -> Optional[Contratto]:
        return self.contratti.get(nome)

    def tipi_noti(self) -> set[str]:
        return set(self.strutture)


# ============================================================================ conversione
def _tipo_trama(tipo: Optional[TipoNome]) -> str:
    if tipo is None:
        return "qualsiasi"
    nome = tipo.nome
    argomenti = " ; ".join(_tipo_trama(a) for a in tipo.argomenti)
    base = f"{nome}({argomenti})" if tipo.argomenti else nome
    return base + ("?" if tipo.facoltativo else "")


def _valore_costante(nodo: Any) -> Any:
    """Converte un'espressione Trama costante in un valore JSON-like."""
    if isinstance(nodo, Letterale):
        valore = nodo.valore
        if hasattr(valore, "a_python"):
            return valore.a_python()
        return valore
    if isinstance(nodo, TestoLetterale):
        if all(isinstance(p, str) for p in nodo.parti):
            return "".join(nodo.parti)
        raise ValueError("testo interpolato non ammesso come predefinito")
    if isinstance(nodo, ListaEspressione):
        return [_valore_costante(e) for e in nodo.elementi]
    if isinstance(nodo, MappaEspressione):
        risultato: dict[str, Any] = {}
        for voce in nodo.voci:
            if isinstance(voce, VoceMappa):
                chiave = _valore_costante(voce.chiave)
                risultato[str(chiave)] = _valore_costante(voce.valore)
        return risultato
    raise ValueError(f"espressione non costante: {type(nodo).__name__}")


def _percorso_rotta(programma: Any) -> set[tuple[str, str]]:
    rotte: set[tuple[str, str]] = set()
    for servizio in programma.servizi:
        for percorso in servizio.percorsi:
            try:
                valore = _valore_costante(percorso.percorso)
            except ValueError:
                continue
            rotte.add((str(valore), percorso.metodo.upper()))
    return rotte


# ============================================================================ caricamento
def carica_contratti(percorso: str, namespace: str = "api") -> ModuloContratti:
    """Analizza un file `.trama` e ne estrae strutture, contratti e rotte."""
    percorso = os.path.abspath(percorso)
    if not os.path.isfile(percorso):
        raise errore(
            "TS-0701",
            f"Il file di contratto «{percorso}» non esiste.",
            suggerimento="Controllare il percorso nel comando «usa contratto».",
        )
    try:
        programma = analizza_file(percorso)
    except ErroreTessuto:
        raise
    except Exception as causa:  # errore Trama nel file di contratto
        raise errore(
            "TS-0704",
            f"Il file di contratto «{percorso}» non è un programma Trama valido: {causa}",
        ) from None

    modulo = ModuloContratti(file=percorso, namespace=namespace, rotte=_percorso_rotta(programma))
    for struttura in programma.strutture:
        modulo.strutture[struttura.nome] = _converti_struttura(struttura)
    for dichiarazione in programma.contratti:
        contratto = _converti_contratto(dichiarazione, percorso)
        contratto.namespace = namespace
        modulo.contratti[contratto.nome] = contratto
    return modulo


def _converti_struttura(struttura: DichiarazioneStruttura) -> StrutturaContratto:
    campi = []
    for campo in struttura.campi:
        predefinito = None
        if campo.predefinito is not None:
            try:
                predefinito = _valore_costante(campo.predefinito)
            except ValueError:
                predefinito = None
        campi.append(CampoContratto(campo.nome, _tipo_trama(campo.tipo), predefinito))
    return StrutturaContratto(struttura.nome, campi)


def _converti_contratto(dichiarazione: DichiarazioneContratto, file: str) -> Contratto:
    richiesta = []
    for parametro in dichiarazione.richiesta:
        predefinito = None
        if parametro.predefinito is not None:
            predefinito = _valore_costante(parametro.predefinito)
        richiesta.append(
            ParametroContratto(
                nome=parametro.nome,
                tipo=_tipo_trama(parametro.tipo),
                predefinito=predefinito,
                obbligatorio=parametro.predefinito is None,
            )
        )
    return Contratto(
        nome=dichiarazione.nome,
        percorso=dichiarazione.percorso,
        metodo=dichiarazione.metodo.upper(),
        richiesta=richiesta,
        risposta=_tipo_trama(dichiarazione.risposta),
        errori=list(dichiarazione.errori),
        descrizione=dichiarazione.descrizione,
        file=file,
    )

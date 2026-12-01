"""Tessuto 命令行：编译、检查、开发服务器、创建项目。

发布版不依赖 Trama 的 Python 解释器：本包自带 Tessuto 编译器与它需要的
Trama 词法/语法/AST 子集（见 ../linguaggio/），因此可以独立运行。

    tessuto crea <cartella>            创建项目
    tessuto compila [file|cartella]    编译为 HTML/CSS/JS
    tessuto controlla [file|cartella]  词法、语法、语义检查
    tessuto sviluppa [file|cartella]   开发服务器（默认 5173）
    tessuto versione / tessuto aiuto
"""

from __future__ import annotations

import os
import sys
from typing import Optional

from tessuto import VERSIONE
from tessuto.compilatore import (
    compila,
    controlla,
    crea_progetto,
    individua_ingresso,
)
from tessuto.diagnostica import ErroreTessuto
from tessuto.sviluppo import ServerSviluppo


def _stampa_diagnosi(diagnosi, silenzioso: bool = False) -> int:
    if diagnosi.ha_errori():
        print(diagnosi.formatta())
        print()
        print(diagnosi.riepilogo())
        return 1
    testo = diagnosi.formatta()
    if testo and not silenzioso:
        print(testo)
        print()
    if not silenzioso:
        print(diagnosi.riepilogo())
    return 0


def comando_crea(argomenti: list[str], silenzioso: bool = False) -> int:
    if not argomenti:
        print("Uso: tessuto crea <cartella> [--nome Nome]")
        return 2
    cartella = argomenti[0]
    nome = None
    indice = 1
    while indice < len(argomenti):
        if argomenti[indice] in ("--nome", "-n") and indice + 1 < len(argomenti):
            nome = argomenti[indice + 1]
            indice += 2
            continue
        indice += 1
    try:
        file = crea_progetto(cartella, nome)
    except ErroreTessuto as causa:
        print(causa.formatta())
        return 1
    print(f"Progetto Tessuto creato in {os.path.abspath(cartella)}")
    for percorso in file:
        print(f"  {os.path.relpath(percorso, os.path.abspath(cartella))}")
    print()
    print("Prossimi passi:")
    print(f"  cd {cartella}")
    print("  tessuto sviluppa")
    return 0


def comando_compila(percorso: str, argomenti: list[str], silenzioso: bool = False) -> int:
    uscita = None
    sviluppo = "--sviluppo" in argomenti or "--dev" in argomenti
    indice = 0
    while indice < len(argomenti):
        if argomenti[indice] in ("--uscita", "-o") and indice + 1 < len(argomenti):
            uscita = argomenti[indice + 1]
            indice += 2
            continue
        indice += 1
    try:
        ingresso = individua_ingresso(percorso)
    except ErroreTessuto as causa:
        print(causa.formatta())
        return 1
    risultato = compila(ingresso, uscita, sviluppo=sviluppo)
    if risultato.diagnosi.ha_errori():
        print(risultato.diagnosi.formatta())
        print()
        print(risultato.diagnosi.riepilogo())
        return 1
    if not silenzioso:
        print(risultato.riepilogo())
        if risultato.analisi is not None:
            print(
                f"  Origine: {ingresso}\n"
                f"  Componenti: {len(risultato.analisi.componenti)} · "
                f"Pagine: {len(risultato.analisi.pagine_tutte())} · "
                f"Serbatoi: {len(risultato.analisi.serbatoi)} · "
                f"Temi: {len(risultato.analisi.temi)}"
            )
    return 0


def comando_controlla(percorso: str, argomenti: list[str], silenzioso: bool = False) -> int:
    try:
        ingresso = individua_ingresso(percorso)
    except ErroreTessuto as causa:
        print(causa.formatta())
        return 1
    risultato = controlla(ingresso)
    if risultato.diagnosi.ha_errori():
        print(risultato.diagnosi.formatta())
        print()
        print(risultato.diagnosi.riepilogo())
        return 1
    if not silenzioso:
        analisi = risultato.analisi
        if analisi is None:
            print("Nessun errore rilevato.")
            return 0
        testo = analisi.diagnosi.formatta()
        if testo:
            print(testo)
            print()
        print(
            f"Verifica Tessuto completata: {len(analisi.componenti)} componenti, "
            f"{len(analisi.pagine_tutte())} pagine, {len(analisi.serbatoi)} serbatoi, "
            f"{len(analisi.temi)} temi, {len(analisi.contratti)} contratti."
        )
    return 0


def comando_sviluppa(percorso: str, argomenti: list[str], silenzioso: bool = False) -> int:
    porta = 5173
    uscita = None
    indice = 0
    while indice < len(argomenti):
        if argomenti[indice] in ("--porta", "-p") and indice + 1 < len(argomenti):
            try:
                porta = int(argomenti[indice + 1])
            except ValueError:
                print("La porta deve essere un numero intero.")
                return 2
            indice += 2
            continue
        if argomenti[indice] in ("--uscita", "-o") and indice + 1 < len(argomenti):
            uscita = argomenti[indice + 1]
            indice += 2
            continue
        indice += 1
    try:
        ingresso = individua_ingresso(percorso)
    except ErroreTessuto as causa:
        print(causa.formatta())
        return 1
    server = ServerSviluppo(ingresso, uscita, porta)
    try:
        server.servi()
    except OSError as causa:
        print(f"Impossibile avviare il server di sviluppo: {causa}")
        return 1
    return 0


def aiuto_tessuto() -> str:
    return f"""Tessuto {VERSIONE} — Trama 前端语言

  tessuto crea <cartella>              crea un progetto Trama + Tessuto
  tessuto compila [file|cartella]      compila .tessuto in HTML/CSS/JS
  tessuto controlla [file|cartella]    analisi lessicale, sintattica e semantica
  tessuto sviluppa [file|cartella]     server di sviluppo con ricarica automatica
"""


COMANDI = {
    "crea": None,  # 特殊：参数形式不同
    "compila": comando_compila,
    "controlla": comando_controlla,
    "sviluppa": comando_sviluppa,
}


def main(argv=None) -> int:
    """命令行入口，返回进程退出码。"""
    argomenti = list(sys.argv[1:] if argv is None else argv)
    if not argomenti or argomenti[0] in ("aiuto", "--aiuto", "-h", "--help"):
        print(aiuto_tessuto())
        return 0
    comando, resto = argomenti[0], argomenti[1:]
    if comando == "versione":
        print(f"Tessuto {VERSIONE}")
        return 0
    if comando == "crea":
        return comando_crea(resto)
    if comando in ("compila", "controlla", "sviluppa"):
        percorso = resto[0] if resto else "."
        return COMANDI[comando](percorso, resto[1:])
    print(f"Comando «{comando}» non riconosciuto.")
    print()
    print(aiuto_tessuto())
    return 2


if __name__ == "__main__":
    sys.exit(main())

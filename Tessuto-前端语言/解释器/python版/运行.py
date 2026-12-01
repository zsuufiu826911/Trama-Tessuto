#!/usr/bin/env python3
"""Tessuto 前端语言命令行入口（独立运行，不依赖 Trama 的 Python 解释器）。

用法：
    python3 运行.py compila ../示例/contatore
    python3 运行.py sviluppa ../示例/contatore
    python3 运行.py versione

本目录自带 ``tessuto`` 编译器与 ``linguaggio``（Trama 词法/语法/AST 子集），
只需要 Python 3.11+。
"""

from __future__ import annotations

import os
import sys

QUI = os.path.dirname(os.path.abspath(__file__))
if QUI not in sys.path:
    sys.path.insert(0, QUI)

from tessuto.cli import main  # noqa: E402

if __name__ == "__main__":
    sys.exit(main())

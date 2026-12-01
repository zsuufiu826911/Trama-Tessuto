# Trama in C — 独立解释器

**C99 · 单个可执行文件 · 零外部依赖。**
本目录是 Trama 0.1.0 的完整解释器实现：词法、语法、语法树、值模型、28 位精确十进制、
计算网络与增量缓存、`motivo`、`azione`、`risorsa`、控制台、标准库，全部用 C 写在本目录内。
它只依赖系统 C 库与 `libm`，不使用 Python、Node、npm、Vite 或任何启动脚本。

```
C语言版/
├── README.md                本文件
├── 原始说明-意大利语.md      原项目意大利语说明（历史原文）
├── Makefile                 构建
├── 打包-macOS.sh            生成 ../可执行程序/Trama.app
└── src/
    ├── trama.h              共享类型：token、AST、值、引擎
    ├── tm_util.c            内存、UTF-8、终端
    ├── tm_errore.c          TR-xxxx 诊断（位置与建议）
    ├── tm_lessico.c         词法：UTF-8、缩进、插值
    ├── tm_parser.c          递归下降：声明、语句、表达式
    ├── tm_decimale.c        28 位精确十进制、银行家舍入
    ├── tm_valori.c          值模型与文本表示
    ├── tm_motore.c          计算网络、缓存、motivo、效果
    ├── tm_metodi.c          文本、列表、映射、集合、元组的方法
    ├── tm_preludio.c        常用内建函数（numero、testo、tipo_di …）
    ├── tm_biblioteche.c     C 标准库（calcolo、testi、raccolte …）
    ├── tm_console.c         交互式控制台（REPL）
    └── tm_main.c            命令行入口
```

## 构建

```bash
make                 # 生成 ./trama
./trama versione
./trama esegui ../../示例/saluto.trama
./trama console
make prova           # 依次运行 ../../示例 中的全部程序
make pulisci         # 删除 .o 与可执行文件
```

要求：C99 编译器（`cc`、`clang`、`gcc`）与 `make`。macOS 装好 Xcode 命令行工具即可；
Linux 安装 `build-essential`。

## 生成 macOS 双击包

```bash
./打包-macOS.sh
open ../可执行程序/Trama.app
```

包内是编译好的二进制、示例与文档，不含启动脚本。直接运行二进制时，没有参数会进入交互式
控制台；用 Finder 双击时，程序检测到由 LaunchServices 启动，会重新以
`--nel-terminale console` 在终端窗口中打开自己（依次尝试 AppleScript、临时 `.command`、
`open -a Terminal`；都失败则把命令写入 `~/.trama/avvio.log`）。

## 控制台

```
  Trama 0.1.0
  Intrecciare idee, costruire programmi.

>>> filo prezzo : 19,95
>>> filo quantità : 3
>>> nodo totale
...     intreccia prezzo × quantità
>>> mostra totale
59,85
>>> :esci
```

命令：`:aiuto`、`:fili`、`:nodi`、`:rete`、`:cache`、`:dipendenze <nodo>`、
`:valuta <表达式>`、`:apri <文件>`、`:pulisci`、`:esci`。Ctrl-C 中断当前行/块，不退出；
Ctrl-D 以状态 0 退出；SIGTERM 终止。

## 实现范围

**语言核心全部实现：**

* Unicode 标识符、`_` 数字分隔、逗号小数、指数实数、`«»` 文本、转义、插值、注释、
  缩进（制表符按 8 空格）、续行；
* `filo`、`fili`、`nodo`、`motivo`、`azione`、`struttura`、`tela`、`risorsa`、`servizio`、
  `contratto`、导入导出（`servizio` / `tela` 目前只解析，不提供 HTTP 与模板运行时）；
* `mostra`、`aggiorna`、`applica`/`annoda`、`esegui`、`se`、`scegli`、`per ogni`、
  `ripeti`、`mentre`、`prova`/`riprendi`/`finalmente`、`lancia`、`attendi`、`usa risorsa`；
* 规范中的运算符优先级、短路求值、`?.`、`??`、`·`、区间、集合、记录、条件与选择表达式、
  `ogni … produci`、`→` 管道；
* 计算网络：按需求值、带版本快照的缓存、下游定向失效、循环检测、执行计数；
* `motivo` 实例隔离，节点按需计算，递归上限；
* `filo`、参数、字段与返回值的类型检查；
* `intero`、28 位精确 `decimale`（银行家舍入）、IEEE-754 `reale`；`//` 向下取整、
  `%` 符号随除数；
* 与规范一致的文本表示（`[…; …]`、`{«键»: …}`、`nome{campo: …}`、`vero`/`falso`、
  `nullo`、`gg/mm/aaaa` 日期）；
* `TR-xxxx` 诊断，含文件、行、列、源码行与建议。

## 标准库（C 版，181 个函数）

`calcolo`、`testi`、`raccolte`、`statistiche`、`tempo`、`archivi`、`sistema`、
`tessitura`、`casualita`。

* `archivi`：资源、CSV、JSON 与文件操作；
* `statistiche`：精确十进制，不用浮点；
* `testi`：内置正则引擎。

需要 SQLite、HTTP 页面/事件框架、图形界面、图像、Office、MQTT、加密的库**不在本版中**，
共 16 个。调用时按名字识别并返回 `TR-0703` 与可用库列表，不会静默失败。

同样，`servizio` 声明可以解析，但本版**不启动 HTTP 服务**；需要 Web 后端时应在完整实现中
补回 `pagine` / `eventi` 与监听循环。

## 开发期的交叉验证

开发仓库中曾保留一套 Python 参考实现，并用 `collaudi_c/confronto.sh` 与 C 版执行同一批程序、
逐字比较输出；最近一次为 40 个程序全部一致。参考实现不随本发布提供。当时允许且已声明的差异：

1. **外部库**：16 个依赖外部引擎的库不可用，返回 `TR-0703`（本版仍如此）；
2. **十进制开方**：`statistiche.deviazione_standard` 末位可能差 1（Python 用正确舍入的
   开方，这里用牛顿迭代），两位小数结果相同；
3. **诊断措辞**：个别句子不同，错误码、文件、行、列相同；
4. **控制台 Ctrl-C**：参考实现关闭控制台；C 版放弃当前行/块并重新给出提示符
   （可用性选择，不影响程序执行）。

历史说明：早期文档列出的三个运算符优先级差异（`??` 与 `o`、`-2 ^ 2`、`non`）实际上是
参考实现的缺陷；规范与 EBNF 本来就是 `a o (b ?? c)`、`(-2) ^ 2`、`non (a = b)`。
参考实现已修正，两版现已一致。

## 许可

教学与实验性项目。正式发布前请在发布根目录补充 `LICENSE`。

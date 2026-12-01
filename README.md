# Trama · Tessuto

**Intrecciare idee, costruire programmi.**
**把想法编织成程序。**

Trama 是一门通用编程语言：词汇、语法和语义全部使用意大利语，程序围绕一张**计算网络**
组织，而不是围绕一条指令序列。Tessuto 是同一生态中的原生前端语言：用 `.tessuto` 描述界面、
状态、事件、样式与路由，由自有编译器生成 `app.js`、`app.css` 和 `index.html`。

```trama
filo prezzo : 100
filo quantità : 5
filo imposta : 0,13

nodo imponibile
    intreccia prezzo × quantità

nodo tributo
    intreccia imponibile × imposta

nodo totale
    intreccia imponibile + tributo

mostra totale
```

→ `565`

每个 `nodo` 是一个带缓存的计算单元，依赖关系在运行时被观察。`filo` 一旦改变，只有读过它的
节点会被重新计算。

```tessuto
componente Contatore
    filo valore : intero = 0

    azione aumenta
        aggiorna valore con valore + 1

    tessuto
        colonna spazio: 12
            testo contenuto: «Valore: {valore}»
            bottone premuto: aumenta
                testo «Aumenta»
```

---

## 一、这个目录是什么

这是一个**只包含语言本体的开源发布目录**：

* Trama 解释器**只有 C99 版**：一个可执行程序 + 全部 C 源码，不需要 Python、Node 或任何宿主运行时；
* Tessuto 前端编译器（Python）及其自带运行时；
* 这门语言的专用浏览器及其 Swift 源码；
* 可在中文环境下按顺序学习的语法文档；
* 两门语言的示例。

**不包含宿主应用。** 之前用 Trama 与 Tessuto 写的业务系统（素材管理平台及其数据、页面、
构建产物）不在本目录中；专用浏览器已从宿主应用中拆出，改为独立的 Trama 浏览器。

```
Trama-开源版/
├── README.md                     本文件
├── trama                         统一入口（Trama → C 解释器；Tessuto → Python 编译器）
├── trama.cmd                     Windows 统一入口
│
├── Trama-后端语言/                Trama 语言本体
│   ├── README.md
│   ├── 文档/                     语言规范、语法、语义、教程、开发与设计记录
│   ├── 示例/                     6 个可运行的 .trama 程序
│   └── 解释器/
│       ├── 可执行程序/           trama 独立可执行程序 + Trama.app
│       └── C语言版/              C99 解释器完整源码（无依赖）
│
└── Tessuto-前端语言/              Tessuto 前端语言
    ├── README.md
    ├── __init__.py
    ├── 文档/                     语言规范、语法、组件、样式、运行时、全栈文档
    ├── 解释器/python版/          Tessuto 编译器 + 内置运行时 + Trama 语法解析子集
    ├── 浏览器/                   Trama 专用浏览器（源代码 + 可执行程序）
    └── 示例/                     7 个只用 .trama / .tessuto 写成的应用
```

---

## 二、十分钟上手

### 1. 直接运行 Trama（不需要 Python）

```bash
cd Trama-开源版
./Trama-后端语言/解释器/可执行程序/trama esegui Trama-后端语言/示例/saluto.trama
./Trama-后端语言/解释器/可执行程序/trama console
```

也可以使用统一入口（它会自动转给 C 解释器）：

```bash
./trama esegui Trama-后端语言/示例/conti.trama
./trama versione
```

macOS 下可双击 `解释器/可执行程序/Trama.app`。这是用 C99 写成、只依赖系统 C 库与
`libm` 的完整解释器：一个文件，不含宿主运行时、不含启动脚本。

### 2. 编译并运行 Tessuto 前端

Tessuto 编译器是 Python 写的（这是**前端编译器**，不是 Trama 解释器），需要
Python 3.11+，不需要 Node、npm、Vite。

```bash
./trama sviluppa Tessuto-前端语言/示例/contatore
# 打开 http://127.0.0.1:5173/
```

也可以只编译：

```bash
./trama compila Tessuto-前端语言/示例/gestionale
# 产物：Tessuto-前端语言/示例/gestionale/pubblico/{app.js,app.css,index.html}
```

> 前五个示例是纯前端应用，可直接用开发服务器运行。`ponte` 与 `gestionale` 的后端使用了
> `pagine`、`eventi`、`basi_dati` 等依赖外部引擎的库，**这些库与 HTTP 服务运行时都不在 C 版
> 解释器中**，因此本发布版只保证它们的前端编译通过。

### 3. 使用 Trama 专用浏览器

```bash
open Tessuto-前端语言/浏览器/可执行程序/Trama浏览器.app
# 默认打开 http://127.0.0.1:5173/
# 指定地址：TRAMA_URL=http://127.0.0.1:5173/ open ...
```

浏览器是 Swift + WebKit 写的独立 macOS 应用，源代码在 `浏览器/源代码/`，可用
`./构建-macOS.sh` 重新编译。

---

## 三、怎么学这门语言

文档按“先会用、再读规范”的顺序编号。完整导读见
[后端文档导读](Trama-后端语言/文档/00-学习路线.md) 与
[前端文档导读](Tessuto-前端语言/文档/00-学习路线.md)。

| 顺序 | 后端 Trama | 前端 Tessuto |
|---|---|---|
| 1 | [语法速查（中文）](Trama-后端语言/文档/01-语法速查.md) | [语法速查（中文）](Tessuto-前端语言/文档/01-语法速查.md) |
| 2 | [入门教程](Trama-后端语言/文档/02-入门教程.md) | [组件指南](Tessuto-前端语言/文档/05-组件指南.md) |
| 3 | [语言规范](Trama-后端语言/文档/03-语言规范.md) | [语言规范](Tessuto-前端语言/文档/02-语言规范.md) |
| 4 | [形式语法 EBNF](Trama-后端语言/文档/04-形式语法EBNF.md) | [形式语法 EBNF](Tessuto-前端语言/文档/03-形式语法EBNF.md) |
| 5 | [语义规则](Trama-后端语言/文档/05-语义规则.md) | [响应式状态](Tessuto-前端语言/文档/06-响应式状态.md) |
| 6 | [架构设计](Trama-后端语言/文档/06-架构设计.md) | [编译器架构](Tessuto-前端语言/文档/12-编译器架构.md) |

> 规范性文档保留意大利语原文，因为语言的保留字、诊断信息和标准库 API 都是意大利语；
> 每门语言另配中文速查与中文导读，降低入门门槛。

---

## 四、两门语言的分工

| 项目 | Trama | Tessuto |
|---|---|---|
| 源文件 | `.trama` | `.tessuto` |
| 角色 | 后端：数据、计算（Web 服务运行时不在本版） | 前端：界面、状态、事件、样式、路由 |
| 核心理念 | 计算网络（`filo` + `nodo` + 缓存与增量重算） | 组件 + 信号式响应式状态 |
| 实现 | **仅 C99**，单文件、无依赖 | Python 编译器 + 自带 JS 浏览器运行时 |
| 版本 | 0.1.0 | 0.2.0 |
| 入口 | `解释器/可执行程序/trama` | `./trama compila` / `./trama sviluppa` |

Tessuto 编译器需要解析 `.trama` 中的 `contratto` 与 `struttura`，因此它的 Python 目录中
内置了 Trama 的**词法、语法、AST 与诊断**子集（`解释器/python版/linguaggio/`）。这只是
编译器前端的依赖，不含解释器的执行引擎，也不是另一套 Trama 解释器。

---

## 五、解释器与源码

| 内容 | 位置 | 说明 |
|---|---|---|
| 可执行程序 | `解释器/可执行程序/trama`、`Trama.app` | Mach-O arm64，未签名 |
| C99 源码 | `解释器/C语言版/` | 12 个 `.c` + `trama.h`，约 1.6 万行；`make` 直接生成 |
| 标准库（C） | `C语言版/src/tm_biblioteche.c` | 9 个可用纯 C 实现的库，181 个函数 |
| 前端编译器 | `Tessuto-前端语言/解释器/python版/` | Tessuto → HTML/CSS/JS，含运行时 |

C 版的 9 个标准库：`calcolo`、`testi`、`raccolte`、`statistiche`、`tempo`、`archivi`、
`sistema`、`tessitura`、`casualita`。依赖 SQLite、HTTP 服务框架、图形界面、图像、Office、
MQTT、加密的 16 个库不在本版中；调用时会得到明确的 `TR-0703` 诊断，而不是静默失败。

---

## 六、验证状态

* 6 个后端示例分别用 C 解释器执行通过；
* 7 个 Tessuto 示例全部通过 `controlla` 与 `compila`；
* `gestionale` 与 `ponte` 的前端可正常编译；其后端依赖的外部库不在 C 版中（见上）；
* 文档中所有相对链接经检查无坏链；
* 开发仓库中曾将 C 解释器与参考实现用 40 个程序逐字对比，输出一致；本发布版只保留
  C 实现，参考实现不在目录中。

---

## 七、已知边界

* Trama 的计算引擎目前是**顺序执行**：规范允许节点并发，但实现尚未并发化（决策 D-018）。
* C 版不包含需要外部引擎的库，因此数据库、桌面、MQTT、图像、Office 相关章节只具有语言
  说明价值，不能在本发布版直接运行。
* `Trama.app` 与 `Trama浏览器.app` 为 **arm64、未签名、未公证**；Windows 包需要在 Windows
  上重新构建，本发布不声称已通过。
* `sicurezza` 库的加密是教学性构造（该库本身不在 C 版中），不能用于生产密码学。
* 本目录不包含自动化测试、业务演示应用与编辑器插件；这些属于开发仓库内容。

---

## 八、许可

原项目声明为**教学与实验性项目**。Trama 与 Tessuto 自身的源码、文档与示例可用于学习、
研究与二次开发；第三方可选库各自遵循其原许可证。

正式对外发布前，请补充一个明确的 `LICENSE`（例如 MIT 或 Apache-2.0）。本目录不擅自替你
选择许可证。

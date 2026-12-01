# Trama — 后端语言

**Trama 0.1.0** · 意大利语词汇、语法与语义的通用编程语言。
解释器**只有一个实现：C99**，单文件、无外部依赖。

Trama 不把程序看成一条指令序列，而看成一张**编织网**：`filo`（线）是数据，`nodo`（结）
是由数据和其他结计算出的值，`intreccia`（编织）是节点产生的表达式。网络在运行时记录依赖，
一个 `filo` 变化时只重新计算真正读过它的节点。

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

---

## 一、快速开始

不需要 Python、Node 或任何运行时。

```bash
cd 解释器/可执行程序
./trama esegui ../../示例/saluto.trama
./trama console
```

在发布目录根部：

```bash
./trama esegui Trama-后端语言/示例/conti.trama
./trama versione
```

macOS 也可以双击 `解释器/可执行程序/Trama.app`。

### 命令

```
trama esegui 文件.trama        执行
trama verifica 文件.trama      检查词法与语法，不执行
trama analizza 文件.trama      列出 filo / nodo / motivo / azione / struttura
trama rete 文件.trama          显示声明的依赖图
trama traccia 文件.trama       执行并显示每个节点的计算与耗时
trama console [文件.trama]     交互式控制台
trama biblioteche              列出内置标准库
trama cerca 名称               查找标准库函数
trama versione / trama aiuto
```

---

## 二、目录

```
Trama-后端语言/
├── README.md                 本文件
├── 文档/                     规范、语法、语义、教程、架构、开发与决策记录
├── 示例/                     6 个由浅入深的 .trama 程序
└── 解释器/
    ├── README.md
    ├── 可执行程序/           trama（Mach-O arm64）与 Trama.app
    └── C语言版/              C99 源码、Makefile、macOS 打包脚本
```

---

## 三、语言要点

| 概念 | 关键字 | 作用 |
|---|---|---|
| 数据 | `filo` | 带版本的值，可更新 |
| 计算 | `nodo` | 读取 filo / 其他 nodo，结果缓存 |
| 节点表达式 | `intreccia` | 节点的返回值 |
| 可复用子网 | `motivo` | 带参数的函数式网络 |
| 显式效果 | `azione` | 可以接触外部世界的代码块 |
| 绑定 | `annoda` | 把结果接回新的 filo |
| 结构 | `struttura` | 带类型的记录 |
| 服务 | `servizio` | HTTP 路由与响应（仅语法；本版无 HTTP 运行时） |
| 资源 | `risorsa` / `usa risorsa` | 自动关闭的资源 |

支持类型：`intero`、`decimale`（28 位精确十进制）、`reale`、`logico`、`testo`、
`lista`、`mappa`、`insieme`、`tupla`、自定义 `struttura`。控制流：`se`、`scegli`、
`per ogni`、`ripeti`、`mentre`、`prova`/`riprendi`/`finalmente`。集合表达式：
`ogni x in xs` + `produci`，以及 `→` 管道。

完整语法见 [04-形式语法EBNF.md](文档/04-形式语法EBNF.md)，中文速查见
[01-语法速查.md](文档/01-语法速查.md)。

---

## 四、标准库（C 版）

9 个可用纯 C 实现的库、181 个函数：

`calcolo`、`testi`、`raccolte`、`statistiche`、`tempo`、`archivi`、`sistema`、
`tessitura`、`casualita`。

* `archivi`：资源、CSV、JSON、文件操作；
* `statistiche`：精确十进制；
* `testi`：内置正则引擎。

依赖 SQLite、HTTP 页面/事件框架、图形界面、图像、Office、MQTT、加密的 16 个库**不在
本版中**。调用时会得到 `TR-0703` 与可用库列表，不会静默失败。

`servizio`、`percorso`、`tela` 等声明可以被解析，但本版**不包含 HTTP 服务运行时**，
不会监听端口或提供页面；它们是语言规范的一部分，留给需要补回运行时的实现。

---

## 五、文档怎么读

| 顺序 | 文档 | 内容 |
|---|---|---|
| 0 | [00-学习路线.md](文档/00-学习路线.md) | 学习顺序、文档地图、验证方式 |
| 1 | [01-语法速查.md](文档/01-语法速查.md) | 中文速查：词法、声明、控制流、表达式 |
| 2 | [02-入门教程.md](文档/02-入门教程.md) | 从零开始的完整教程（意大利语） |
| 3 | [03-语言规范.md](文档/03-语言规范.md) | 规范性文本：每个构造的约束 |
| 4 | [04-形式语法EBNF.md](文档/04-形式语法EBNF.md) | 可机读的形式语法 |
| 5 | [05-语义规则.md](文档/05-语义规则.md) | 求值、缓存、失效、错误 |
| 6 | [06-架构设计.md](文档/06-架构设计.md) | C 解释器的分层与数据流 |
| 7 | [07-开发指南.md](文档/07-开发指南.md) | 修改解释器、扩展标准库 |
| 8 | [08-分发与打包.md](文档/08-分发与打包.md) | 构建、分发、平台与数据目录 |
| 9 | [09-设计决策.md](文档/09-设计决策.md) | 关键选择与理由（含历史条目） |
| 10 | [10-项目现状.md](文档/10-项目现状.md) | 当前状态与限制 |
| 11 | [11-开发计划.md](文档/11-开发计划.md) | 阶段与后续工作 |
| 12 | [12-测试记录.md](文档/12-测试记录.md) | 真实测试结果（开发仓库） |
| 13 | [13-原创性调研.md](文档/13-原创性调研.md) | 名称冲突与技术对比 |
| 14 | [14-代码统计.md](文档/14-代码统计.md) | 源码规模与构成 |

---

## 六、示例

| 文件 | 演示 |
|---|---|
| [saluto.trama](示例/saluto.trama) | 最小程序：`filo`、`nodo`、`mostra` |
| [conti.trama](示例/conti.trama) | 精确十进制、货币计算、标准库 |
| [incrementale.trama](示例/incrementale.trama) | 缓存与增量重算 |
| [motivo.trama](示例/motivo.trama) | 可复用子网与多个实例 |
| [collezioni.trama](示例/collezioni.trama) | 列表、过滤、聚合、文本 |
| [errori.trama](示例/errori.trama) | 错误与诊断 |

```bash
./解释器/可执行程序/trama esegui 示例/conti.trama
```

---

## 七、可执行程序与源码

* 可执行程序：`解释器/可执行程序/trama` 与 `Trama.app`；arm64、未签名、未公证。
* 源码：`解释器/C语言版/`，`make` 即生成；构建、打包与覆盖范围见
  [C语言版 README](解释器/C语言版/README.md)。

---

## 八、许可

教学与实验性项目；第三方可选库遵循各自许可证。正式发布前请在根目录补充 `LICENSE`。

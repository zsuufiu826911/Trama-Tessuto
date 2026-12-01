# Tessuto — 前端语言

**Trama Tessuto 0.2.0** · Trama 生态的原生前端语言。

Tessuto 用 `.tessuto` 文件描述组件、状态、事件、样式、路由与页面。自有编译器生成
`app.js`、`app.css`、`index.html`； Runtime 随产物一起发布，实现信号、派生状态、组件、
事件、路由、作用域样式、SVG 图表、类型化 HTTP 桥与 SSE 实时通道。

不写 HTML/CSS/JS，不使用 Vue、React、Angular、Svelte，不需要 Node、npm、Vite。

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

## 一、目录

```
Tessuto-前端语言/
├── README.md                 本文件
├── __init__.py               标记文件：本目录是 Tessuto 语言根
├── 文档/                     规范、语法、类型、组件、状态、样式、事件、桥、编译器、运行时
├── 解释器/
│   └── python版/             Tessuto 编译器 + 内置运行时 + Trama 解析子集 + 运行.py
├── 浏览器/
│   ├── 源代码/               Swift + WebKit 源码、Info.plist、构建脚本
│   └── 可执行程序/           Trama浏览器.app（arm64）
└── 示例/                     7 个只用 .trama / .tessuto 写成的应用
```

---

## 二、快速开始

在发布根目录：

```bash
./trama sviluppa Tessuto-前端语言/示例/contatore
# 浏览器打开 http://127.0.0.1:5173/
```

开发服务器会编译、启动、监听文件变化，并在重载时尽量保留组件状态。

只编译、不启动服务器：

```bash
./trama compila Tessuto-前端语言/示例/contatore
# 产物在 示例/contatore/pubblico/{app.js,app.css,index.html}
```

如果直接使用前端 Python 目录（不经过根目录的 `trama`）：

```bash
cd Tessuto-前端语言/解释器/python版
python3 运行.py compila ../../示例/contatore
python3 运行.py sviluppa ../../示例/contatore
```

本目录是**独立**的：`tessuto/` 旁边带有 `linguaggio/`，后者只包含 Tessuto 解析 `.trama`
契约所需的 Trama 词法、语法、AST 与诊断，不含解释器执行引擎。只需要 Python 3.11+。

> 本发布版的 Trama 解释器只有 C99 版，且不包含 `pagine`、`eventi`、`basi_dati` 等外部引擎库。
> 因此 `ponte` 与 `gestionale` 的后端服务不能在本发布版直接运行；它们的前端可以正常编译，
> 用于展示 Tessuto 的契约、表单、路由与组件能力。

---

## 三、语言要点

| 概念 | 关键字 | 作用 |
|---|---|---|
| 组件 | `componente` | 可复用的 UI 单元，可带属性、状态、动作 |
| 页面 | `pagina` | 应用中的一个路由页面 |
| 应用 | `applicazione` | 标题、主题、路由表、兜底页 |
| 状态 | `filo` | 信号式响应式值 |
| 派生 | `nodo` | 由 `filo` 计算出的只读值 |
| 动作 | `azione` | 事件处理与状态更新 |
| 生命周期 | `nascita` / `morte` | 挂载与卸载 |
| 界面 | `tessuto` | 组件树，缩进即层级 |
| 样式 | `stile` | 作用域样式、变量、状态、媒体查询、动画 |
| 主题 | `tema` | 颜色、间距、圆角等设计令牌 |
| 事件 | `evento` / `emetti` | 子组件向父组件发事件 |
| 契约 | `usa contratto` | 引用 `.trama` 的 `contratto`，生成类型化 API |
| 路由 | `percorso` | 声明式路径与页面映射 |

表达式用 `se … allora … altrimenti …`，集合用 `per x in lista chiave: …`，样式值引用主题
写作 `@primario`，文本插值写作 `«{valore}»`。数值小数点用逗号，元素与参数之间用 `;` 分隔。

完整规范见 [02-语言规范.md](文档/02-语言规范.md)，中文速查见
[01-语法速查.md](文档/01-语法速查.md)。

---

## 四、七个示例

| 项目 | 演示 |
|---|---|
| [contatore](示例/contatore) | 状态、派生、动作、局部更新、响应式布局 |
| [modulo](示例/modulo) | 动态表单、校验、条件字段、进度条 |
| [attivita](示例/attivita) | 带 key 的列表、过滤、`localStorage` |
| [navigazione](示例/navigazione) | 多页路由、历史记录、组件复用 |
| [statistiche](示例/statistiche) | SVG 图表、选择、响应式网格 |
| [ponte](示例/ponte) | `.trama` 契约、GET/POST、SSE 实时看板 |
| [gestionale](示例/gestionale) | 登录、角色、SQLite、CRUD、搜索、分页、上传下载、图表、日志 |

运行方式见 [示例/README.md](示例/README.md)。

---

## 五、专用浏览器

`浏览器/可执行程序/Trama浏览器.app` 是 Swift + WebKit 写的 macOS 浏览器，为 Trama/Tessuto
应用准备：地址栏、前进后退、刷新、文件选择、JS 弹窗与确认框，以及一组用于自动化测试的
`/tmp/trama_browser_command.json` 命令接口。

```bash
open 浏览器/可执行程序/Trama浏览器.app
# 默认 http://127.0.0.1:5173/
TRAMA_URL=http://127.0.0.1:47840/ open 浏览器/可执行程序/Trama浏览器.app
```

源码与构建方法见 [浏览器/README.md](浏览器/README.md)。它不是宿主应用：不内置任何业务
系统，不自动启动服务，只负责加载你指定的地址。

---

## 六、文档

| 顺序 | 文档 | 内容 |
|---|---|---|
| 0 | [00-学习路线.md](文档/00-学习路线.md) | 学习顺序与文档地图 |
| 1 | [01-语法速查.md](文档/01-语法速查.md) | 中文速查：组件、状态、UI、样式、事件、路由 |
| 2 | [02-语言规范.md](文档/02-语言规范.md) | 规范性文本 |
| 3 | [03-形式语法EBNF.md](文档/03-形式语法EBNF.md) | 形式语法 |
| 4 | [04-类型系统.md](文档/04-类型系统.md) | 类型、兼容性、契约 |
| 5 | [05-组件指南.md](文档/05-组件指南.md) | 组件、属性、事件、插槽、生命周期 |
| 6 | [06-响应式状态.md](文档/06-响应式状态.md) | 信号、派生、依赖、循环、局部更新 |
| 7 | [07-样式与布局.md](文档/07-样式与布局.md) | 属性、令牌、状态、媒体查询、动画 |
| 8 | [08-事件系统.md](文档/08-事件系统.md) | DOM 与组件事件、传播、异步、清理 |
| 9 | [09-组件库.md](文档/09-组件库.md) | 全部内置组件与基础件 |
| 10 | [10-前后端接口.md](文档/10-前后端接口.md) | 契约、共享类型、错误、上传下载 |
| 11 | [11-全栈开发.md](文档/11-全栈开发.md) | 用 `.trama` + `.tessuto` 写完整应用 |
| 12 | [12-编译器架构.md](文档/12-编译器架构.md) | 编译阶段、IR、代码生成 |
| 13 | [13-浏览器运行时.md](文档/13-浏览器运行时.md) | DOM、信号、路由、更新、API |
| 14 | [14-命令行.md](文档/14-命令行.md) | CLI 命令与选项 |
| 15 | [15-分发与打包.md](文档/15-分发与打包.md) | 构建、打包、资源与数据 |
| 16 | [16-错误与调试.md](文档/16-错误与调试.md) | TS 错误码、开发面板 |
| 17 | [17-版本与兼容.md](文档/17-版本与兼容.md) | IR 版本、兼容性、已知限制 |
| 18 | [18-测试记录.md](文档/18-测试记录.md) | 浏览器测试结果 |

> 规范性文档为意大利语原文；00、01 为中文导读与速查。

---

## 七、许可

教学与实验性项目；第三方可选依赖遵循各自许可证。正式发布前请在发布根目录补充 `LICENSE`。

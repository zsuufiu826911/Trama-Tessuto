# Tessuto 编译器（Python 版）

**Trama Tessuto 0.2.0。** `.tessuto` → 词法 → 语法 → AST → 语义 → IR → `app.js` / `app.css` /
`index.html`。运行时随产物发布，在浏览器中实现信号、组件、事件、路由、样式隔离与桥。

```
python版/
├── README.md
├── 运行.py                  独立命令行入口
├── linguaggio/              Trama 词法/语法/AST/诊断（编译器依赖，不含执行引擎）
└── tessuto/
    ├── __init__.py          版本与元信息
    ├── lessico.py           词法：Unicode、缩进、文本插值
    ├── sintassi.py          递归下降解析器（约 56 KB）
    ├── ast.py               AST 节点
    ├── semantica.py         语义检查、类型、组件、事件、契约（约 87 KB）
    ├── ir.py                中间表示
    ├── generatore.py        JS/CSS/HTML 生成器
    ├── compilatore.py       编译流水线与入口识别
    ├── cli.py               命令行：crea / compila / controlla / sviluppa
    ├── contratti.py         读取 .trama 的 struttura / contratto
    ├── primitivi.py         内置元素与属性规范
    ├── funzioni.py          内建函数签名
    ├── stile.py             样式校验与 CSS 生成
    ├── diagnostica.py       TS-xxxx 诊断
    ├── sviluppo.py          开发服务器与热重载
    ├── biblioteca/          内置组件库（.tessuto）
    │   ├── base.tessuto
    │   ├── dati.tessuto
    │   ├── feedback.tessuto
    │   ├── grafici.tessuto
    │   ├── input.tessuto
    │   ├── layout.tessuto
    │   └── navigazione.tessuto
    └── runtime/
        └── tessuto_runtime.js   浏览器运行时（随 app.js 一起生成/引用）
```

## 运行

本目录是独立的，只依赖 Python 3.11+：

```bash
# 在发布根目录（统一入口转给本编译器）
./trama compila Tessuto-前端语言/示例/contatore
./trama sviluppa Tessuto-前端语言/示例/contatore

# 或直接使用本目录
cd Tessuto-前端语言/解释器/python版
python3 运行.py compila ../../示例/contatore
python3 运行.py versione
```

`运行.py` 把本目录加入 `sys.path`，调用 `tessuto.cli`。旁边的 `linguaggio/` 是 Tessuto
解析 `.trama` 契约所需的 Trama **前端**（词法、语法、AST、错误位置），不是 Trama 解释器：
没有求值器、没有计算网络、没有标准库。Trama 解释器本体只有
`Trama-后端语言/解释器/C语言版/` 的 C99 实现。

## 编译什么

输入：一个目录（或入口 `.tessuto` 文件），要求有 `trama.toml`，入口通常是 `app.tessuto`。

输出到 `pubblico/`：

| 文件 | 内容 |
|---|---|
| `index.html` | 最小外壳，挂载点 `#tessuto-app` |
| `app.js` | 组件模板、信号、事件、路由、桥客户端 + 运行时 |
| `app.css` | 每个组件的作用域样式、主题变量、状态与媒体查询 |
| `manifest.json` | 组件、页面、路由、契约与源码映射清单 |

编译会检查：词法/语法、类型、组件属性、事件、插槽、响应式循环、样式属性、契约方法、
异步上下文、路由守卫。错误统一为 `TS-nnnn`，带文件、行、列与建议。

## 开发服务器

`trama sviluppa 目录` 启动（默认 `127.0.0.1:5173`）：

* 首次编译后提供页面；
* 监听 `.tessuto` / `.trama` / 资源变化，重新编译；
* 通过 SSE 通知页面重载；
* 重载前把组件状态写入 `sessionStorage`，同一路由下恢复；
* 页面内显示错误面板（开发模式专用）。

生产包不包含重载逻辑，也不读取 `sessionStorage`。

## 内置组件库

`biblioteca/*.tessuto` 是纯 Tessuto 写的组件：布局、输入、反馈、数据展示、图表、导航。
它们与用户组件走同一条编译路径，没有特殊运行时特权。清单见
[09-组件库.md](../../文档/09-组件库.md)。

## 测试与验证

开发仓库中的测试覆盖：词法、语法、语义、类型、样式、契约、编译、CLI、热重载、浏览器交互
（Chromium）、WebKit 专项、SSE 实时、权限与安全。七个示例项目全部参与编译测试。本发布目录
不含测试代码；结果记录见 [18-测试记录.md](../../文档/18-测试记录.md)。

## 许可

教学与实验性项目。正式发布前请在发布根目录补充 `LICENSE`。

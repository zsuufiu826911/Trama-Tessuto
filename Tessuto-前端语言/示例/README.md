# 示例：七个只用 Trama / Tessuto 写成的应用

每个项目都有 `trama.toml`，由 Tessuto 编译器生成 `pubblico/`。没有 HTML 模板、
没有手写 CSS/JS、没有 Node 依赖。

| 项目 | 演示 | 端口 |
|---|---|---|
| [contatore](contatore) | 状态、派生、动作、局部更新、响应式布局 | 5173 |
| [modulo](modulo) | 动态表单、校验、条件字段、进度条 | 5173 |
| [attivita](attivita) | 带 key 的列表、过滤、`localStorage` | 5173 |
| [navigazione](navigazione) | 多页路由、历史记录、组件复用 | 5173 |
| [statistiche](statistiche) | SVG 图表、选择、响应式网格 | 5173 |
| [ponte](ponte) | 契约、GET/POST、SSE 实时看板 | 需外部库 |
| [gestionale](gestionale) | 登录、角色、SQLite、CRUD、搜索、分页、上传下载、图表、日志 | 需外部库 |

## 纯前端（前五个）

在发布根目录执行：

```bash
./trama sviluppa Tessuto-前端语言/示例/contatore
# 打开 http://127.0.0.1:5173/
```

或进入项目目录：

```bash
cd Tessuto-前端语言/示例/attivita
../../解释器/python版/运行.py sviluppa .
```

## 带后端：ponte 与 gestionale

这两个项目演示 Tessuto 的契约、请求、SSE、登录、角色与数据页面。**它们的后端依赖
`pagine`、`eventi`、`basi_dati` 等库，而这些库不在本发布版的 C 解释器中**，所以本版
只能编译和查看它们的静态界面：

```bash
./trama compila Tessuto-前端语言/示例/ponte
./trama compila Tessuto-前端语言/示例/gestionale
./trama sviluppa Tessuto-前端语言/示例/gestionale
# 打开 http://127.0.0.1:5173/ —— 前端可用；涉及 API 的操作会报连接错误
```

要完整运行后端，需要补回相应标准库，或使用带这些库的完整开发仓库。

`gestionale` 的功能面：登录、仪表盘统计与图表、用户管理（仅管理员）、记录 CRUD、搜索、
分类过滤、分页、删除确认、附件上传下载、操作日志、SQLite、角色与“拒绝访问”页。

`gestionale.db` 与 `allegati/` 是运行时数据，首次启动时创建，不属于程序资源。

## 编译产物

`pubblico/` 由编译器生成，包含：

```
pubblico/
├── index.html
├── app.js       编译器生成的页面逻辑 + 内置运行时
├── app.css      作用域样式
└── manifest.json
```

不要手改 `pubblico/`；改 `.tessuto` 后重新 `compila`。

## 浏览器

编译后的应用可以直接用系统浏览器打开，也可以用仓库自带的
[Trama 浏览器](../浏览器/可执行程序/Trama浏览器.app)：

```bash
TRAMA_URL=http://127.0.0.1:47840/ open Tessuto-前端语言/浏览器/可执行程序/Trama浏览器.app
```

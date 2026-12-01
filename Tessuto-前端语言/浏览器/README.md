# Trama 浏览器

**Trama 专用浏览器 · macOS · Swift + WebKit。**

一个轻量的原生浏览器外壳，用来加载 Trama/Tessuto 应用：地址栏、前进/后退/刷新、文件选择、
JS 弹窗与确认框，以及便于自动化测试的 JSON 命令接口。它**不内置任何业务系统**，也不自动
启动后端服务——你给它一个地址，它打开那个地址。

```
浏览器/
├── README.md
├── 源代码/
│   ├── TramaBrowser.swift     全部源码（约 280 行）
│   ├── Info.plist             Bundle 配置
│   └── 构建-macOS.sh          swiftc 构建脚本
└── 可执行程序/
    └── Trama浏览器.app        可直接双击（arm64）
```

## 运行

```bash
open 可执行程序/Trama浏览器.app
# 默认打开 http://127.0.0.1:5173/（Tessuto 开发服务器）

TRAMA_URL=http://127.0.0.1:47840/ open 可执行程序/Trama浏览器.app
# 打开指定地址
```

也可以从终端启动：

```bash
TRAMA_URL=http://127.0.0.1:47840/ \
  ./可执行程序/Trama浏览器.app/Contents/MacOS/TramaBrowser
```

默认地址是 `http://127.0.0.1:5173/`；地址栏回车时若省略协议，会自动补 `http://`。

## 从源码构建

需要 Xcode 命令行工具（`swiftc`），macOS 12+。

```bash
cd 源代码
./构建-macOS.sh
# 输出：../可执行程序/Trama浏览器.app
```

`构建-macOS.sh` 会调用：

```bash
swiftc -O TramaBrowser.swift -o Trama浏览器.app/Contents/MacOS/TramaBrowser \
  -framework Cocoa -framework WebKit
```

## 功能

* WKWebView + 原生工具栏（后退、前进、刷新、地址栏）；
* 文件选择框（`<input type="file">`）——WKWebView 默认不处理，这里实现了 `WKUIDelegate`；
* JS `alert` / `confirm` 转为原生对话框；
* 地址栏在导航完成后自动同步；
* 禁用缓存，调试时总是取最新资源；
* 退出窗口即退出应用。

## 自动化接口（可选）

为了截图与端到端测试，浏览器会轮询一个命令文件，便于外部脚本控制：

| 文件 | 方向 | 内容 |
|---|---|---|
| `/tmp/trama_browser_command.json` | 外部 → 浏览器 | `{"seq": 1, "action": "navigate", "url": "..."}` |
| `/tmp/trama_browser_ack.json` | 浏览器 → 外部 | `{"seq": 1, "ok": true, "result": "..."}` |
| `/tmp/trama_browser_ready.json` | 浏览器 → 外部 | 启动后写入 `{"ready": true, "window": N}` |

支持的动作：`navigate`（`url`）、`address`（`value`）、`reload`、`js`（`javascript`）。
`seq` 必须递增，浏览器只处理比上一条更大的序号。这个接口对普通使用没有影响。

## 与原宿主应用的区别

本发布版从原业务系统中拆出，做了三件事：

1. 标题与 Bundle 标识改为 `Trama 浏览器` / `org.trama.browser`；
2. 起始地址改为可用环境变量 `TRAMA_URL` 覆盖，默认指向 Tessuto 开发服务器；
3. 删除宿主应用专用的“服务未启动就自动拉起业务系统”的逻辑。

窗口、导航、文件选择、对话框与自动化接口保持原行为。

## 平台与签名

* 架构：**arm64**（Apple Silicon）；Intel Mac 需重新编译。
* 最低系统：macOS 12。
* **未签名、未公证**。首次打开如被拦截：右键 →“打开”，或
  `xattr -d com.apple.quarantine 可执行程序/Trama浏览器.app`。

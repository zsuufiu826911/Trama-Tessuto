# 可执行程序

**Trama 0.1.0 · C99 独立解释器 · 一个文件，无宿主运行时。**

```
可执行程序/
├── README.md
├── trama                       命令行解释器（Mach-O arm64）
└── Trama.app/                  macOS 双击包（内部同一解释器 + 示例）
```

## 运行

```bash
./trama versione
./trama esegui ../../示例/conti.trama
./trama console
```

`Trama.app` 可以直接双击，也可以在终端运行：

```bash
./Trama.app/Contents/MacOS/trama esegui ../../示例/saluto.trama
```

在 Finder 中双击时，如果没有为 `.trama` 文件指定打开方式，可以右键 →
“打开方式 → Trama”。应用会打开终端窗口进入交互式控制台。

## 命令

```
trama esegui 文件       执行
trama verifica 文件     只检查词法与语法
trama analizza 文件     列出 filo / nodo / motivo / azione / struttura
trama rete 文件         输出依赖图
trama traccia 文件      执行并显示节点计算
trama console [文件]    交互式控制台
trama biblioteche       列出内置标准库
trama versione / aiuto
```

## 校验

```text
SHA-256  trama
d66ac29b9c2e7a7ea1d2da1e088005b3be7cfc6cb86b87a6233f673a0cc29d1b

SHA-256  Trama.app/Contents/MacOS/trama
95c5234b04669e16aea6340b6faeb614054297d43baab371b2919ffaa78a4164
```

```bash
shasum -a 256 trama
```

## 平台与签名

* 架构：**arm64**（Apple Silicon）。Intel Mac 请用 `lipo`/Rosetta 或从 C 源码重编。
* 最低系统：macOS 11（见 Info.plist）。
* 签名：**未签名、未公证**。首次打开如被 Gatekeeper 拦截，右键 →“打开”，或执行
  `xattr -d com.apple.quarantine Trama.app`。
* `Trama.app` 内附解释器说明与示例快照；最新文档以本仓库 `文档/` 为准。

## 从源码重建

见 [../C语言版/README.md](../C语言版/README.md)：

```bash
cd ../C语言版
make
./打包-macOS.sh        # 重新生成 Trama.app
```

## 为什么强调“无宿主”

解释器不依赖 Python、Node、npm、Vite 或任何启动脚本：词法、语法、值模型、计算网络、
标准库、控制台全部编译进同一个 Mach-O 文件。把它单独复制到另一台 arm64 Mac 上即可运行。
需要 SQLite、图形界面、图像、Office、MQTT 等外部引擎的程序不在本版覆盖范围内。

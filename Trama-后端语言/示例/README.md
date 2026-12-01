# 示例

六个可直接运行的 `.trama` 程序，按学习顺序排列。

| 文件 | 难度 | 演示 |
|---|---|---|
| [saluto.trama](saluto.trama) | ★ | 最小程序：`filo`、`nodo`、`mostra` |
| [conti.trama](conti.trama) | ★★ | 精确十进制、货币、`calcolo` 库 |
| [incrementale.trama](incrementale.trama) | ★★ | 缓存与增量重算（`tessitura`） |
| [motivo.trama](motivo.trama) | ★★ | 可复用子网、隔离实例、`annoda` |
| [collezioni.trama](collezioni.trama) | ★★★ | 列表、过滤、排序、聚合、文本 |
| [errori.trama](errori.trama) | ★★★ | 错误处理与 `TR-xxxx` 诊断 |

## 运行

用 C 解释器（无需 Python）：

```bash
../解释器/可执行程序/trama esegui saluto.trama
```

在发布根目录：

```bash
./trama esegui Trama-后端语言/示例/conti.trama
```

## 观察缓存

```bash
../解释器/可执行程序/trama traccia incrementale.trama
```

会逐行打印每个节点的计算、耗时与是否命中缓存。这是理解 Trama 最直观的方式。

# Hacker News 热门（hn-top-stories）

桌搭子 WASM 工具：设备连 Wi-Fi 直接读取 Hacker News 官方公开接口（没有 Wi-Fi 时可经 USB 由电脑客户端转发），浏览首页前 30 条热门文章，每页 5 条，可进入详情查看完整标题、来源网站、作者、分数、评论数和发布时间，并逐条查看前 5 条热门评论。有 Wi-Fi 时不需要电脑运行，也不需要账号或 Key。

<img src="package/pc/cover.png" width="400" alt="列表画面">

组件打开期间每 10 分钟自动刷新，也可以手动刷新，两次至少间隔 20 秒。关闭后不再请求。评论只在打开详情时获取。

## 操作

| 按键 | 列表 | 详情 |
|---|---|---|
| 摇杆上下 | 选择文章 | 换一篇文章 |
| 旋钮左右 | 翻页 | 在文章和前 5 条评论之间切换 |
| SW1 | 进入详情 | 返回列表 |
| SW2 | 刷新 | 刷新 |

## 设备要求

需要支持组件联网的设备，连上 Wi-Fi 或通过 USB 连接 0.1.287 及以上的电脑客户端，并已完成校时。USB 路径下 TLS 仍在设备上终止，电脑只转发加密数据。设备连着 Wi-Fi 时只走 Wi-Fi，使用 USB 联网时请确认设备没有连接 Wi-Fi。具体能力：`hachi-wasm-v1`、`640x480-v1`、`component-network-v1`、`hachi-host-v1`。

联网只允许对 `https://hacker-news.firebaseio.com` 发 GET 请求，声明在 `package/runtime/widget.json` 的 `hachiNetwork` 里。

## 目录

| 路径 | 内容 |
|---|---|
| `app.c` | 组件源码（WASM，无 libc）：JSON 解析、HTML 清理、转写为 ASCII、分页、详情和评论 |
| `package/` | 清单、按键映射、运行时声明和封面 |
| `game.trace` | 设备回放，构建时自动检查 |
| `gen/harness.mjs` | 本地渲染截图，模拟组件联网 |
| `gen/adv.mjs` | 从客户端字库导出 ASCII 字宽表，即 `app.c` 里的 `ADV` |

## 构建

```
./build.sh              # 构建（含设备回放）和校验
./build.sh --publish    # 再发布到本地组件库
```

## 本地截图

`harness.mjs` 需要设置 `HACHIMODOCK_PC`，还需要一份测试数据：`<目录>/top.json` 和 `<目录>/items/<id>.json`，格式和 HN 接口返回一致。抓下来的数据放在 `testdata/`，它已在 `.gitignore` 里。

```
./build.sh
unzip -o build/hn-top-stories.hachiapp runtime/app.wasm -d /tmp/hn-un
mkdir -p shots
node gen/harness.mjs /tmp/hn-un/runtime/app.wasm testdata shots 'f:200,shot:list'
node gen/harness.mjs /tmp/hn-un/runtime/app.wasm testdata shots 'f:2,shot:nonet' none
node gen/harness.mjs /tmp/hn-un/runtime/app.wasm testdata shots 'f:5,shot:fail' fail
```

第四个参数是操作序列：`f:N` 跑 N 帧，`k:up|down|left|right|a|b` 按键，`shot:名字` 截图。最后一个参数切换模拟网络：默认正常返回，`none` 表示没有联网能力，`fail` 表示请求失败。

## 每帧指令预算

设备每帧最多执行 160,000 条 WASM 指令，超过会停止组件（“组件运行失败”）。构建时的设备回放没有模拟联网，所以覆盖不到加载数据后的路径。`app.c` 因此把每篇文章的处理拆到两帧，长字符串按字扫描，列表行和评论在数据到达时排版一次。改动解析或绘制后，应该用真实数据和超长数据测一遍每帧指令数。

## 已知限制

- 标题、正文和评论是英文原文。
- 只显示每篇文章的前 5 条顶层评论，不显示回复；很长的正文或评论会截断。
- 设备字库没有的弯引号、破折号、重音字母等，会替换成相近的 ASCII 字符。
- 数据不保存在设备上，设备重启或切换组件后会重新获取。

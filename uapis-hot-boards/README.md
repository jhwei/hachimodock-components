# 多源热榜（uapis-hot-boards）

桌搭子声明式工具：Pet Manager 客户端从 [uapis.cn](https://uapis.cn) 获取微博热搜、知乎热榜、虎嗅热文、抖音热榜四个榜单，推给设备显示。每个来源最多 20 条，每页 5 条。设备上左右切换来源、上下循环翻页，顶栏按来源变色，并显示数据更新时间。

<img src="package/pc/cover.png" width="400" alt="微博热搜画面">

## 运行要求

- 需要电脑开着、Pet Manager 在运行。数据由客户端获取，通过 USB 或配对的 Wi-Fi 推给设备。
- 设备需要支持应用宿主（`p4-app-host-v1`）。
- 不需要账号或 Key，用的是 uapis.cn 的访客额度。

## 额度和刷新

- uapis.cn 的访客额度是每个 IP 每 30 天 1500 次，热榜每次请求消耗 1 次，命中对方缓存时常常不扣。同一网络下的其他使用会共享这份额度。每天打开 8 小时，一个月大约用 960 次。
- 组件只在打开时获取数据，打开期间每 60 分钟刷新一次。
- 获取的数据保存在客户端内存里，切换组件、设备重连都不会丢，客户端重启后会重新获取。

## 目录

| 路径 | 内容 |
|---|---|
| `gen/make.py` | 生成器。`package/` 下的 JSON 都由它生成，改组件请改这里 |
| `gen/share.json` | 社区发布用的简介、分类、详细说明和更新说明，`make.py` 原样写进 `package/share.json` |
| `package/` | 生成结果和封面 `pc/cover.png`。`pc/application.json` 是电脑端的数据源，`runtime/widget.json` 是设备画面 |
| `gen/render.mjs` | 用客户端的 App Surface 预览渲染截图 |

来源、颜色和刷新间隔写在 `gen/make.py` 开头的 `SOURCES` 和 `REFRESH_MIN` 里。

## 构建

```
./build.sh              # 由 make.py 生成 package/，再打包和校验
./build.sh --publish    # 再发布到本地组件库
```

改了 `gen/make.py` 后，把重新生成的 `package/` 一起提交。

## 本地截图

`render.mjs` 需要设置 `HACHIMODOCK_PC`，需要客户端的开发服务器，还需要一份变量快照 JSON：

```
(cd "$HACHIMODOCK_PC" && npx vite --port 4199 --strictPort --host 127.0.0.1) &
mkdir -p shots
node gen/render.mjs http://127.0.0.1:4199 package testdata/<变量快照.json> shots/out.png
```

## 已知限制

- 客户端推给设备的字符串有 63 字节上限，超过约 20 个汉字的标题会用 `truncate` 截断并以“…”结尾。`truncate` 从 0.1.287 客户端开始提供，旧客户端会拒绝这个组件。知乎的问题标题通常更长，截断后大约保留前一半。
- 更新时间显示的是 UTC 时间。
- 切换来源时不会自动回到第 1 页。
- 来源暂时不能在电脑上自己选，改来源要改 `gen/make.py`。
- 客户端获取接口返回时有 64 KiB 的上限，所以返回内容太大的榜单（比如 B 站）用不了。
- 组合最多 8 个数据源，其中 2 个计数器和 2 个计算步骤固定占用，所以最多 4 个榜单。
- 只能看标题列表，没有详情页，也不能手动刷新。
- 使用前请确认 uapis.cn 的服务条款。

# Hacker News 热门（hn-top-stories）

桌搭子 WASM 组件：设备通过 Wi-Fi 直接读取 Hacker News 官方接口，浏览首页前 30 条热门文章，每页 5 条，可查看详情。

## 目录

- `app.c`：组件源码（WASM，无 libc）
- `package/`：清单、按键、运行时声明和封面，原样打进包
- `game.trace`：设备回放，构建时自动检查
- `gen/harness.mjs`：本地渲染截图，模拟组件联网
- `gen/adv.mjs`：从客户端字库导出 ASCII 字宽表（`app.c` 里的 `ADV`）

## 构建与发布

```
P=~/.claw-pet/authoring/petui
$P build app.c package hn.hachiapp --trace game.trace
$P validate hn.hachiapp
$P publish hn.hachiapp
```

## 本地截图

`harness.mjs` 需要一份测试数据：`<dir>/top.json` 和 `<dir>/items/<id>.json`，格式与 HN 接口返回一致。

```
unzip -o hn.hachiapp runtime/app.wasm -d /tmp/hn-un
node gen/harness.mjs /tmp/hn-un/runtime/app.wasm <测试数据目录> shots 'f:200,shot:list'
node gen/harness.mjs /tmp/hn-un/runtime/app.wasm <测试数据目录> shots 'f:2,shot:nonet' none
```

脚本依赖 HachimoDock 客户端源码中的预览运行时，运行前设置 `HACHIMODOCK_PC` 为 HachimoDock 源码的 `pc/` 目录。

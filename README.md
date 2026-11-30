# hachimodock-components

个人维护的 [HachimoDock](https://github.com/ai-maker-lab/HachimoDock) 桌搭子组件源码。这里不是官方仓库，组件也不是官方出品。

| 目录 | 组件 | 类型 | 说明 |
|---|---|---|---|
| [`morse-tree/`](morse-tree/) | 莫斯电码树 | WASM 游戏 | 用二叉树学莫斯电码，离线运行 |
| [`hn-top-stories/`](hn-top-stories/) | Hacker News 热门 | WASM 工具 | WiFi6 设备直接读取 HN 首页热门 |
| [`uapis-hot-boards/`](uapis-hot-boards/) | 多源热榜 | 声明式工具 | 电脑端从 uapis.cn 获取微博、虎嗅、抖音热榜 |

每个目录的 `component.json` 里的 `id` 是组件身份，升级时保持不变。

## 构建

需要安装 Pet Manager 客户端。进入组件中心后，客户端会把构建工具放到 `~/.claw-pet/authoring/petui`。各组件目录的 README 写了具体命令，通常是：

```
~/.claw-pet/authoring/petui build <app.c> package out.hachiapp --trace game.trace   # WASM 组件
~/.claw-pet/authoring/petui pack package out.hachiapp                               # 声明式组件
~/.claw-pet/authoring/petui validate out.hachiapp
~/.claw-pet/authoring/petui publish out.hachiapp
```

## 截图和回放脚本

`gen/` 下的渲染和回放脚本会用到 HachimoDock 客户端源码里的预览运行时。运行前设置：

```
export HACHIMODOCK_PC=/path/to/HachimoDock/pc
```

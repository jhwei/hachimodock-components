# hachimodock-components

个人维护的 [HachimoDock](https://github.com/ai-maker-lab/HachimoDock) 桌搭子组件源码。这里不是官方仓库，组件也不是官方出品。

## 组件

| | 组件 | 类型 | 运行方式 |
|---|---|---|---|
| <img src="morse-tree/package/pc/cover.png" width="240" alt="莫斯电码树"> | **[莫斯电码树](morse-tree/)**<br>`morse-tree` 1.0.0<br>用一棵二叉树学莫斯电码：摇杆左点右划，走到哪个节点就是哪个字母。含自由发报、练习、听码和限时挑战。 | WASM 游戏 | 设备离线运行 |
| <img src="hn-top-stories/package/pc/cover.png" width="240" alt="Hacker News 热门"> | **[Hacker News 热门](hn-top-stories/)**<br>`hn-top-stories` 1.0.0<br>浏览 Hacker News 首页前 30 条热门文章，可查看详情。 | WASM 工具 | 设备通过 Wi-Fi 直接联网 |
| <img src="uapis-hot-boards/package/pc/cover.png" width="240" alt="多源热榜"> | **[多源热榜](uapis-hot-boards/)**<br>`uapis-hot-boards` 1.0.0<br>微博、虎嗅、抖音三个热榜，左右切换来源，上下翻页。 | 声明式工具 | 电脑端客户端取数据，推给设备 |

### 设备要求

| 组件 | 需要设备支持 | 需要电脑开着 |
|---|---|---|
| 莫斯电码树 | WASM 组件（`hachi-wasm-v1`）、640×480 画布 | 否 |
| Hacker News 热门 | 上面两项，加组件联网（`component-network-v1`）和宿主能力（`hachi-host-v1`），即 WiFi6 设备 | 否 |
| 多源热榜 | 应用宿主（`p4-app-host-v1`） | 是，数据由 Pet Manager 获取 |

同步前，Pet Manager 会按设备实际报告的能力检查。

## 构建

需要安装 Pet Manager 客户端。打开一次组件中心后，构建工具会出现在 `~/.claw-pet/authoring/petui`。

每个组件目录里都有一个 `build.sh`，依次运行测试、构建和校验，输出到该目录的 `build/` 下：

```
./morse-tree/build.sh              # 只构建和校验
./morse-tree/build.sh --publish    # 再发布到本地组件库
```

发布到本地组件库后，在 Pet Manager 组件中心打开组件卡片，点「保存并同步」装到设备上。发布到社区要在客户端里操作。

构建工具不在默认位置时，用 `PETUI=/path/to/petui ./morse-tree/build.sh` 指定。

### 截图、回放和预览检查

`gen/` 下的截图和回放脚本，以及莫斯电码树的预览检查，会用到 HachimoDock 源码里的预览运行时。运行前设置：

```
export HACHIMODOCK_PC=/path/to/HachimoDock/pc
```

不设置时，`build.sh` 会跳过这些检查，构建本身不受影响。

## 仓库约定

- **目录名就是组件 ID。** 它和 `package/component.json` 里的 `id` 相同。升级时 ID 保持不变，否则组件中心会把它当成另一个组件，设备上的存档也不会沿用。
- **`package/` 原样进包。** 清单、按键映射、运行时声明和封面 `pc/cover.png` 都在这里。
- **生成的文件也提交。** 比如莫斯电码树的精灵图头文件和多源热榜的 `package/*.json`。这样构建不依赖生成脚本的运行环境。改的时候改生成器，再把生成结果一起提交。
- **WASM 组件带 `game.trace`。** 这是设备回放，构建时用固件同源的解释器逐步检查画面和存档。
- **不提交的内容**：构建产物、截图、抓取的接口样例，见根目录的 `.gitignore`。

### 新增一个组件

1. 新建目录，名字用组件 ID。
2. 放进 `package/`（至少有 `component.json`、`buttons.json`、`share.json`、`negative-screen.json`、`runtime/widget.json` 和 `pc/cover.png`），WASM 组件再加源码和 `game.trace`。
3. 照着现有组件写一个 `build.sh` 和 README。
4. 在上面的组件表里加一行。

## 许可证

[MIT](LICENSE)

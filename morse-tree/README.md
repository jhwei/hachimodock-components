# 莫斯电码树（morse-tree）

桌搭子 WASM 游戏：用一棵二叉树学莫斯电码。从树顶出发，点往左走，划往右走，走到哪个节点就是哪个字母。摇杆左发点、右发划，屏幕高亮走过的路径，所以不用先背电码表。

<img src="package/pc/cover.png" width="400" alt="自由发报画面">

## 玩法

- **SOS 教学**：首次打开时出现，十几秒教会发一封电报。
- **自由发报**：随便发，实时翻译成文字并显示速度。
- **发报练习**：照着题目发出字母，走错会演示正确路径。
- **听码**：设备播放电码，你把听到的发回来。
- **限时挑战**：60 秒内发尽可能多的字母，全部解锁后改出英文单词。

26 个字母按树的层级分 5 关解锁。在练习和听码里，同一字母连续答对 3 次算掌握，掌握后它在树上会变淡。

设置里可以调电码速度（慢、中、快，敲击和听码共用）、开关声音，以及重置进度。

## 目录

| 路径 | 内容 |
|---|---|
| `src/morse.c` | 纯逻辑：电码树、关卡、掌握规则、发报输入。不依赖设备接口，可以用本机 cc 测试 |
| `src/app.c` | 界面、输入和声音，开头 `#include "morse.c"`，作为单文件交给构建工具 |
| `src/sprites/*.h` | 精灵图头文件，由 `gen/sprites.py` 生成，已提交 |
| `package/` | 清单、按键映射、运行时声明和封面 |
| `game.trace` | 设备回放，由 `gen/make_trace.mjs` 生成 |
| `tests/` | 单元测试和预览检查脚本 |
| `gen/` | 生成精灵图、回放和截图的脚本 |
| `docs/` | 设计文档和最初的实现计划 |

## 构建

```
./build.sh              # 单元测试、构建（含设备回放）、校验
./build.sh --publish    # 再发布到本地组件库
```

设置了 `HACHIMODOCK_PC` 时，`build.sh` 还会跑三项预览检查：

- `tests/check_tones.sh`：三档速度下，自己敲的点划长度和听码一致。
- `tests/check_listen.sh`：听码播放时，树上不提示答案。
- `tests/check_tutorial.sh`：首次打开进入 SOS 教学，完成后保存标记并回到菜单。

## 修改后要重新生成的文件

- **改了 `app.c` 里的流程或文字**：重新生成回放，因为练习、听码和挑战的字母是随机的，回放要从画面读出来。

  ```
  ./build.sh
  unzip -o build/morse-tree.hachiapp runtime/app.wasm -d /tmp/morse-un
  node gen/make_trace.mjs /tmp/morse-un/runtime/app.wasm > game.trace
  ./build.sh
  ```

  第一次构建可能因为旧回放对不上而失败，这一步只是为了得到新的 `app.wasm`。

- **改了树、节点、箭头这些图**：改 `gen/sprites.py` 再运行，它会用构建工具的 `petui sprite` 重新生成 `src/sprites/*.h`。需要 Python 和 Pillow。

  ```
  python3 gen/sprites.py
  ```

## 存档槽位

升级时不要改这些槽位的含义，否则用户的旧存档会被读错。

| 槽位 | 内容 |
|---|---|
| 0 | 当前关卡（1–5） |
| 1 | 已掌握字母的位图（bit0 = A … bit25 = Z） |
| 2 | 限时挑战最高分 |
| 3 | 听码最高连对 |
| 4 | 最快速度（字母/分 × 10） |
| 5 | 设置：bit0–1 速度（0 慢、1 中、2 快），bit2 静音，bit3 SOS 教学已完成 |
| 6–7 | 未使用 |

# 莫斯电码树 实现计划

> **历史文档**：这是 1.0.0 之前最初的实现计划，保留作记录。其中的路径、步骤和部分数值已经过时，后来的改动见设计文档第 7 节，以代码为准。

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 做一个 WASM 桌搭子组件：摇杆左右发点划，用二叉树提示学莫斯电码，包含自由发报、发报练习、听码、限时挑战和设置。

**Architecture:** 纯逻辑放在 `src/morse.c`（不引用 hachi 接口，可以用本机 cc 做单元测试），界面、输入和声音放在 `src/app.c`，它在开头 `#include "morse.c"`，作为单文件交给 `petui build`。时间完全用 `hachi_frame(elapsed_ms)` 累加，声音用 `hachi_tone`。

**Tech Stack:** C（wasm32，无 libc），petui SDK `hachi.h`，petui build/validate/publish，本机 cc 跑逻辑测试，Node 帧渲染器出 PNG。

**Spec:** `docs/2026-11-27-morse-tree-design.md`

## 计划阶段发现的、对设计的两处简化

- SDK 有 `hachi_tone(hz, ms, volume)`，可以直接合成蜂鸣，不需要 `assets/speech.hab` 音频文件，也就不需要 `widgetWasmAudio`。
- `hachi_clock_read` 只能在帧回调里读，按键事件里读不到。改为在 `hachi_frame` 里累加 `elapsed_ms` 得到当前时间，不需要 `widgetWasmHost`。
- 需要实测：`hachi_tone` 能否在 `hachi_frame` 里调用，听码播放要用到。如果只能在事件里调用，一个字母的多个点划就没法按节奏连续播放，听码会退回到只用信号灯闪烁，并告知用户。任务 4 第 1 步先验证这一点。

## Global Constraints

- 画布 640×480（`#define HACHI_NATIVE_CANVAS 1`，`hachi_init` 里调用 `hachi_canvas640()`）。
- 每次调用不超过 160,000 条指令；每帧文字不超过 40 行，"字符数×字号²"总和不超过 240,000。
- 只有 A–Z 共 26 个字母，没有数字和标点。
- 无 libc：自带 `memcpy`、`memset`。
- 声音：`hachi_tone(700, 时长, 80)`，声音关时不调用。
- 按键映射（`buttons.json`）：`lab.left`=`knob.rotate_ccw`（摇杆左）、`lab.right`=`knob.rotate_cw`（摇杆右）、`lab.up`=`joystick.up`、`lab.down`=`joystick.down`、`lab.a`=`button.sw1.short_press`、`lab.b`=`button.sw2.short_press`。不绑定 SW3。
- 画面文案不写物理键名（不写 SW1、SW2），用方向箭头和动作名。
- 存档槽：0 关卡(1–5)，1 掌握位图(bit0=A)，2 挑战最高分，3 听码最高连对，4 最快速度(字/分×10)，5 设置(bit0–1 速度 0慢1中2快，bit2 声音关，bit3 SOS 教学已完成)，6–7 不用。
- 停顿：字母结束 800 ms；自由发报加空格 2000 ms。
- 组件 ID：`morse-tree`，名称：`莫斯电码树`，kind：`game`，版本 `0.1.0`。
- 工作目录：`morse-tree/`。这里不是 git 仓库，"提交"一步改为跑一遍全部测试。

## Review Focus

- 连按超过 4 下（树里没有）：显示"无此字母"，清空当前码，不崩溃、不进入错误字母。→ 任务 2 测试 `test_overflow_resets`。
- 当前码为空时按下（结束）或上（删除）：什么都不发生，不加空字母，不删到负数。→ 任务 2 测试 `test_empty_commit_and_delete`。
- 存档里是旧值或非法值（关卡 0 或 9、位图高位有 1）：夹到合法范围再用。→ 任务 1 测试 `test_sanitize_save`。
- 输入行写满：自由发报的文字行超过显示宽度时丢弃最早的字符，不越界写内存。→ 任务 2 测试 `test_output_scrolls`。
- 听码播放中途按键：立即停止播放并按正常输入处理，不出现播放和输入同时进行。→ 任务 4 回放断言。

---

### Task 1: 莫斯树和学习进度逻辑

**Files:**
- Create: `src/morse.c`
- Test: `tests/test_morse.c`、`tests/run.sh`（`cc -O1 -Wall -o /tmp/morse_test tests/test_morse.c && /tmp/morse_test`）

**Interfaces:**
- Produces:
  - `int morse_node(const char *code)`：code 为 ".-" 形式，返回树节点下标（根=1，左子=2i，右子=2i+1，深度 ≤4，共 31 个位置），超过 4 位返回 0。
  - `char morse_letter(int node)`：节点上的字母，空位返回 0。
  - `int morse_code_of(char letter, char out[5])`：写出 ".-" 串，返回长度。
  - `int level_letters(int level, char out[27])`：返回该关累计解锁的字母（含之前各关）。关卡：1 `ET`，2 `+IANM`，3 `+SURWDKGO`，4 `+HVFLPB`，5 `+JXCYZQ`。
  - `typedef struct { int level; uint32_t mastered; uint8_t streak[26]; } progress_t;`
  - `void progress_answer(progress_t *p, char letter, int correct)`：答对 streak+1，满 3 置掌握位；答错 streak 清零；掌握位不会清除。当前关所有字母掌握且关卡 <5 时关卡 +1。
  - `void progress_sanitize(progress_t *p)`：关卡夹到 1–5，位图只保留低 26 位。

- [ ] **Step 1: 写失败测试** `tests/test_morse.c` 包含 `../src/morse.c`，断言：
  - `morse_letter(morse_node(".-"))=='A'`，`"-.--"→'Y'`，`"...."→'H'`，`"..--"`→0（空位），`"....."`→节点 0。
  - 26 个字母 `morse_code_of` 再 `morse_node` 往返得到原字母。
  - `level_letters(1)` 为 "ET"，`level_letters(5)` 长度 26。
  - `test_mastery`：关卡 1，E 连对 3 次、T 对 2 错 1 对 3 → 两个都掌握，关卡变 2；再答错 E，E 仍掌握。
  - `test_sanitize_save`：level=0→1，level=9→5，mastered=0xFFFFFFFF→0x3FFFFFF。
- [ ] **Step 2:** `sh tests/run.sh`，预期编译失败（函数未定义）。
- [ ] **Step 3:** 实现上面接口。树用 32 字节数组 `"\0\0ETIANMSURWDKGOHVF\0L\0PJBXCYZQ\0\0"`（下标即节点号，0 和空位为 0）。
- [ ] **Step 4:** `sh tests/run.sh`，预期输出 `ALL PASS`。

### Task 2: 发报输入引擎

**Files:**
- Modify: `src/morse.c`
- Test: `tests/test_morse.c`

**Interfaces:**
- Consumes: 任务 1 的 `morse_node`、`morse_letter`。
- Produces:
  - `typedef struct { char code[5]; int len; uint32_t last_ms; char out[24]; int out_len; int word_gap; } keyer_t;`（`word_gap` 为 1 时启用 2000 ms 自动空格）
  - `enum { K_NONE, K_LETTER, K_INVALID, K_SPACE };`
  - `void keyer_press(keyer_t *k, int dah, uint32_t now)`：加一个点或划。第 5 下时清空并在下次 `keyer_tick` 返回 K_INVALID。
  - `int keyer_tick(keyer_t *k, uint32_t now, char *letter)`：当前码非空且距最后一下 ≥800 ms → 结束字母，追加到 out，返回 K_LETTER；out 末尾不是空格且停顿 ≥2000 ms 且 word_gap → 追加空格，返回 K_SPACE。
  - `int keyer_commit(keyer_t *k, char *letter)`：立刻结束（摇杆下）。
  - `void keyer_backspace(keyer_t *k)`：当前码非空则清空当前码，否则删 out 最后一个字符。
  - `int keyer_wpm10(...)`：用最近字母的完成时间估算字/分×10（标准 PARIS 换算：字/分 = 1200 / 点长毫秒），实现者自定具体窗口。

- [ ] **Step 1: 写失败测试**：
  - `.-` 后 tick(799)→K_NONE，tick(800)→K_LETTER 且 letter=='A'。
  - `test_overflow_resets`：连按 5 下 → tick 返回 K_INVALID，code 为空，out 不变。
  - `test_empty_commit_and_delete`：空状态 commit 返回 K_NONE，backspace 后 out_len 仍为 0。
  - word_gap=1：发 E 后 tick(2000+)→K_SPACE，再 tick 不再追加第二个空格。
  - `test_output_scrolls`：连续结束 40 个字母后 out_len ≤23，最后一个字符是最新的字母。
- [ ] **Step 2:** 运行，预期失败。
- [ ] **Step 3:** 实现。
- [ ] **Step 4:** 运行，预期 `ALL PASS`。

### Task 3: 画面骨架、菜单、自由发报，可构建试玩

**Files:**
- Create: `src/app.c`、`package/component.json`、`package/buttons.json`、`package/pc/cover.png`（先用渲染帧）、`game.trace`、`gen/render.mjs`（从 `/tmp/hn-work/gen/harness.mjs` 改，去掉网络模拟，按 trace 输入出 PNG）

**Interfaces:**
- Consumes: 任务 1、2 全部。
- Produces:
  - `static void draw_tree(int highlight_node, int target_node, uint32_t dim_mask, int show_labels)`：上半屏画 4 层树，节点圆点加字母，已掌握变暗，路径高亮，目标加框。
  - `static void draw_lamp(int on)`、`static void draw_footer(const char *hints[4])`。
  - 场景枚举 `enum { SC_TUTORIAL, SC_MENU, SC_FREE, SC_PRACTICE, SC_LISTEN, SC_CHALLENGE, SC_SETTINGS };` 以及 `static void enter(int scene)`。
  - 全局 `static uint32_t g_now;`（帧里累加 elapsed_ms）。

- [ ] **Step 1:** 写 `game.trace`：首帧 `text 莫斯电码树`；（seed-save 5 8 跳过教学）进菜单后 `input knob.rotate_ccw` 不崩；`input button.sw1.short_press` 进自由发报，断言 `appeared 自由发报`；发 `.-` 后 `frame 900` 断言 `appeared A`。
- [ ] **Step 2:** `~/.claw-pet/authoring/petui build src/app.c package morse.hachiapp --trace game.trace`，预期失败（app.c 不存在）。
- [ ] **Step 3:** 实现菜单（摇杆上下选、SW1 进入、5 项）、自由发报、树、信号灯（按键后亮 120 ms）、按键音（点 80 ms、划 240 ms）。每帧统计文字行数，断言不超过 40。
- [ ] **Step 4:** 再跑 build，预期构建、启动、连续帧和回放全部通过。
- [ ] **Step 5:** 用 `gen/render.mjs` 出菜单和自由发报两张 PNG，自己看一遍布局：树节点不重叠，文字不裁切。

### Task 4: 发报练习和听码

**Files:**
- Modify: `src/app.c`、`game.trace`

**Interfaces:**
- Consumes: `progress_t`、`progress_answer`、`level_letters`、`keyer_*`、`draw_tree`。
- Produces: `static void listen_play(char letter)`，按速度档（慢/中/快点长 = 160/110/80 ms，划=3 倍，元素间隔=1 倍）在帧里排程 `hachi_tone` 和信号灯。

- [ ] **Step 1:** 在 render.mjs 里验证 `hachi_tone` 在 `hachi_frame` 中调用不报错（打包检查器也会报告非法调用）。不行则按上面"发现"一节处理并告知用户。
- [ ] **Step 2:** 追加 trace：练习模式首题为 E 或 T（关卡 1），按正确码后 `slot-changed` 不触发直到第 3 次答对，第 3 次后 `slot-changed 1 <对应位>`；两个字母都掌握后 `slot-changed 0 2`。答错时 `appeared` 正确码提示。听码：SW1 开始播放，播放中按左 → 播放停止并计入输入；答对后连对计数显示加一。
- [ ] **Step 3:** 运行 build，预期新断言失败。
- [ ] **Step 4:** 实现。出题从 `level_letters(当前关)` 随机（`hachi_random_u32`），不连续出同一个字母。答错：错误节点红 400 ms，再逐步演示正确路径。答对和答错都经过 `progress_answer` 并立刻 `hachi_save` 槽 0、1。听码最高连对写槽 3。
- [ ] **Step 5:** 运行 build，预期全部通过；出练习、答错、听码三张 PNG 自查。

### Task 5: 限时挑战、设置、SOS 教学

**Files:**
- Modify: `src/app.c`、`game.trace`

**Interfaces:**
- Consumes: 前面全部。
- Produces: `static const char *WORDS[]`（约 60 个 3–5 字母常用英文单词，仅 A–Z，大写）。

- [ ] **Step 1:** 追加 trace：
  - 不带 seed-save 启动 → 首屏是 SOS 教学；发完 SOS → `slot-changed 5 8`，进入菜单。
  - 设置：左右改速度 → `slot-changed 5` 的值变化；声音开关同理。
  - 挑战：进入后 `frame 60000` 推进到结束，断言 `appeared 时间到`；有得分时 `slot-changed 2`；SW1 重开。
- [ ] **Step 2:** 运行 build，预期失败。
- [ ] **Step 3:** 实现。挑战：未满 5 关时从已解锁字母随机组 3–5 位串，满 5 关出 WORDS；每个正确字母 1 分，整词完成额外 +2；答错该字母只换下一个字母，不计分；不调用 `progress_answer`。自由发报的最快速度写槽 4。
- [ ] **Step 4:** 运行 build，预期全部通过。

### Task 6: 打包、封面、发布

**Files:**
- Modify: `package/component.json`（description：说明目标、4 种玩法、按树层级解锁、结束条件，不写物理键名）、`package/pc/cover.png`（用练习模式的真实渲染帧）

- [ ] **Step 1:** 用渲染帧生成 `pc/cover.png`，检查 64×48 缩略图能认出树。
- [ ] **Step 2:** `petui build ... --trace game.trace` 与 `petui validate morse.hachiapp`，预期都通过。
- [ ] **Step 3:** `petui publish morse.hachiapp`，确认在本地组件库出现 `morse-tree`。
- [ ] **Step 4:** 向用户报告：构建、回放、发布结果，附各模式截图；说明实机待验项（按键手感、蜂鸣延迟、`hachi_tone` 在设备上的音色）。

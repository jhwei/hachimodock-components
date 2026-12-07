import json, pathlib, sys
out = pathlib.Path(sys.argv[1]); (out / "runtime").mkdir(parents=True, exist_ok=True); (out / "pc").mkdir(exist_ok=True)
REFRESH_MIN = 60
SOURCES = [("weibo", "微博热搜", "#e6162d"), ("zhihu", "知乎热榜", "#056de8"), ("huxiu", "虎嗅热文", "#f26b1d"), ("douyin", "抖音热榜", "#161823")]
PER = 5
MAX_ITEMS = 20  # every source shows the same number of items
CN = "零一二三四五六七八"
def c(h):
    r, g, b = int(h[1:3], 16), int(h[3:5], 16), int(h[5:7], 16)
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
BG, ACC, INK, MUTED, LINE, FOOT, WHITE = c("#f7f7f5"), c("#2f6fed"), c("#1d1d1f"), c("#86868b"), c("#e6e6e3"), c("#ececea"), c("#ffffff")
el = []
def text(x, y, w, h, color, size, **k): el.append({"type": "text", "x": x, "y": y, "w": w, "h": h, "color": color, "font_size": size, **k})
for k, (_, name, color) in enumerate(SOURCES):
    show = {"var": "si", "min": k, "max": k}
    el.append({"type": "panel", "x": 0, "y": 0, "w": 640, "h": 64, "color": c(color), "show": show})
    text(24, 12, 220, 40, WHITE, 30, text=name, weight=600, valign="center", show=show)
text(244, 12, 372, 40, WHITE, 15, var_bind="stamp", align="right", valign="center")
for i in range(PER):
    y = 72 + i * 68
    if i: el.append({"type": "panel", "x": 24, "y": y, "w": 592, "h": 1, "color": LINE})
    el.append({"type": "panel", "x": 32, "y": y + 30, "w": 8, "h": 8, "color": MUTED, "radius": 4})
    text(56, y + 4, 564, 60, INK, 22, var_bind=f"t{i}", valign="center")
el.append({"type": "panel", "x": 0, "y": 416, "w": 640, "h": 64, "color": FOOT})
text(24, 420, 596, 28, INK, 16, var_bind="foot", valign="center")
def key(x, action, fallback):
    el.append({"type": "button", "x": x, "y": 449, "w": 28, "h": 24, "color": WHITE, "radius": 5, "stroke": LINE, "stroke_width": 1,
               "foreground": INK, "font_size": 13, "padding": 0, "key_for": action, "text": fallback})
key(24, "host.src_prev", "左"); key(56, "host.src_next", "右")
text(90, 449, 70, 24, MUTED, 14, text="换来源", valign="center")
key(168, "host.page_prev", "上"); key(200, "host.page_next", "下")
text(234, 449, 60, 24, MUTED, 14, text="翻页", valign="center")
text(420, 449, 196, 24, MUTED, 13, text=f"uapis.cn · 每 {REFRESH_MIN} 分钟刷新", valign="center")
vars_ = {f"t{i}": {"type": "string", "init": ""} for i in range(PER)}
vars_.update({"si": {"type": "int", "init": 0}, "stamp": {"type": "string", "init": ""}, "foot": {"type": "string", "init": "等待电脑连接"}})
actions = {"host.src_prev": "src:decrement", "host.src_next": "src:increment", "host.page_prev": "page:decrement", "host.page_next": "page:increment"}
dash = {"title": "多源热榜", "headline": "等待电脑连接", "footer": "需要电脑客户端运行"}
runtime = {"schema_version": 1, "engine": "p4-bounded-runtime-v4", "host": True,
    "host_context": "p4-host-context-v1", "input": {"engine": "p4-input-v1"},
    "vars": vars_, "states": ["ready"], "initial_state": "ready", "tick": [],
    "transitions": [{"from": "*", "on": a} for a in actions], "dashboard": dash, "limits": {"si": [0, len(SOURCES) - 1]},
    "surface": {"engine": "p4-app-surface-v1", "graphics": "p4-app-graphics-v1", "bindings": "p4-variable-bindings-v1", "typography": "p4-app-type-v1", "interaction": "p4-app-interaction-v1", "background": BG, "elements": el}}
R = lambda p: {"ref": p}
op = lambda o, *a: {"op": o, "args": list(a)}
N = len(SOURCES)
def wrap(v, n): return op("mod", op("add", op("mod", v, n), n), n)
s = wrap(R("/sources/src/value"), N)
# Every operation result must stay within 1024 values and 8192 bytes, so the full
# source lists are chosen with a lazy if chain; only small values go through an array.
def pick(values):
    e = values[-1]
    for k in range(N - 2, -1, -1): e = op("if", op("eq", s, k), values[k], e)
    return e
def pick_small(values): return op("get", op("array", *values), s)
lists = [op("coalesce", R(f"/sources/{key}/list"), {"literal": []}) for key, *_ in SOURCES]
# The composition allows 8 sources: N lists, two counters and two computed steps, so
# cur also carries pages, which would otherwise need their own step.
# Cut each title inside map: the mapped list must itself fit the 8192-byte result budget
# before slice, and 50 titles of up to 63 bytes always do. str() keeps a non-string title
# from failing the whole step; device string variables hold at most 63 bytes.
short_title = op("truncate", op("str", op("coalesce", R("/row/title"), "")), 63, "…")
cur = {"object": {"list": op("slice", {"op": "map", "args": [pick(lists)], "value": short_title}, 0, MAX_ITEMS), "si": s,
                  "stamp": pick_small([op("coalesce", R(f"/sources/{key}/update_time"), "") for key, *_ in SOURCES]),
                  "pages": op("clamp", op("div", op("add", op("len", pick(lists)), PER - 1), PER), 1, MAX_ITEMS // PER)}}
lst = R("/sources/cur/list")
count = op("len", lst)
first = op("mul", wrap(R("/sources/page/value"), R("/sources/cur/pages")), PER)
def title(i): return op("coalesce", op("get", lst, op("add", first, i)), "")
view = {"object": {
    **{f"t{i}": title(i) for i in range(PER)},
    "si": R("/sources/cur/si"),
    "stamp": op("if", op("eq", count, 0), "", op("concat", "更新于 ", op("str", R("/sources/cur/stamp")))),
    "foot": op("if", op("eq", count, 0), "正在获取或暂不可用，请稍候",
               op("concat", "第 ", op("str", op("add", first, 1)), "-", op("str", op("min", count, op("add", first, PER))), " 条，共 ", op("str", count), " 条"))}}
binds = {f"t{i}": {"source": "view", "pointer": f"/t{i}", "fallback": "（标题无法显示）"} for i in range(PER)}
binds.update({"si": {"source": "view", "pointer": "/si", "fallback": 0},
              "stamp": {"source": "view", "pointer": "/stamp", "fallback": ""},
              "foot": {"source": "view", "pointer": "/foot", "fallback": "状态不可用"}})
sources = {key: {"kind": "json-get", "endpoint": f"https://uapis.cn/api/v1/misc/hotboard?type={key}", "hosts": ["uapis.cn"], "refresh_sec": REFRESH_MIN * 60} for key, *_ in SOURCES}
big = 1_000_000_000
sources.update({"src": {"kind": "counter", "initial": 0, "min": -big, "max": big, "step": 1},
                "page": {"kind": "counter", "initial": 0, "min": -big, "max": big, "step": 1},
                "cur": {"kind": "computed", "expression": cur},
                "view": {"kind": "computed", "expression": view}})
app = {"schemaVersion": 1, "engine": "pc-app-composition-v2", "service": "composition", "actions": actions,
       "content": [{"sources": sources, "bindings": binds}]}
buttons = [
    {"action": "host.src_prev", "control": "前方摇杆", "event": "knob.rotate_ccw", "label": "上一个来源"},
    {"action": "host.src_next", "control": "前方摇杆", "event": "knob.rotate_cw", "label": "下一个来源"},
    {"action": "host.page_prev", "control": "前方摇杆", "event": "joystick.up", "label": "上一页"},
    {"action": "host.page_next", "control": "前方摇杆", "event": "joystick.down", "label": "下一页"}]
names = "、".join(n.replace("热搜", "").replace("热榜", "").replace("热文", "") for _, n, _ in SOURCES)
comp = {"id": "uapis-hot-boards", "name": "多源热榜", "version": "1.1.0", "kind": "tool",
    "description": f"在桌搭子上查看{names} {CN[N]}个热榜，每个来源最多 {MAX_ITEMS} 条、每页 {PER} 条，切换来源和循环翻页，顶栏按来源变色并显示数据更新时间。数据由电脑通过 uapis.cn 公开接口获取，不需要账号或 Key，需要电脑上的 Pet Manager 保持运行并连接设备。组件打开时每 {REFRESH_MIN} 分钟刷新一次全部来源，关闭后不再请求；切换组件或设备重新上电不会额外请求，电脑客户端重启后会重新获取一次。uapis 的访客额度按 IP 计算，每月 1500 次，同一网络下的其他使用会共享这份额度，每天打开 8 小时一个月大约用 {N * 8 * 30 * 60 // REFRESH_MIN} 次。需要 0.1.287 或更新版本的电脑客户端。已知限制：超过约 20 个汉字的标题会截断并以“…”结尾；更新时间为 UTC 时间；切换来源时不会自动回到第 1 页；来源暂时不能在电脑上自行选择。"}
w = lambda n, o: (out / n).write_text(json.dumps(o, ensure_ascii=False, separators=(",", ":")) + "\n", encoding="utf-8")
w("runtime/widget.json", runtime); w("pc/application.json", app); w("buttons.json", buttons); w("component.json", comp)
w("negative-screen.json", {"dashboard": dash}); w("share.json", json.loads((pathlib.Path(__file__).parent / "share.json").read_text(encoding="utf-8")))
print("widget.json", len((out / "runtime/widget.json").read_bytes()), "B, nodes", len(el), "| application.json", len((out / "pc/application.json").read_bytes()), "B")

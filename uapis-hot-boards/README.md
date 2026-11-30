# 多源热榜（uapis-hot-boards）

桌搭子声明式组件：电脑端客户端从 uapis.cn 获取微博、虎嗅、抖音三个热榜，设备上左右切换来源、上下翻页。

## 目录

- `gen/make.py`：生成器。`package/` 下的 JSON 都由它生成，改组件请改这里
- `package/`：生成结果和封面 `pc/cover.png`
- `gen/render.mjs`：用客户端的 App Surface 预览渲染截图

## 构建与发布

```
python3 -I gen/make.py package
P=~/.claw-pet/authoring/petui
$P pack package hot.hachiapp
$P validate hot.hachiapp
$P publish hot.hachiapp
```

## 本地截图

`render.mjs` 需要客户端开发服务器、一份变量快照 JSON，并设置 `HACHIMODOCK_PC` 为 HachimoDock 源码的 `pc/` 目录：

```
cd <HachimoDock>/pc && npx vite --port 4199 --strictPort --host 127.0.0.1
node gen/render.mjs http://127.0.0.1:4199 package <变量快照.json> shots/out.png
```

## 额度

uapis.cn 访客额度为每 IP 每 30 天 1500 次，热榜每次请求 1 次。组件打开期间每 60 分钟刷新。

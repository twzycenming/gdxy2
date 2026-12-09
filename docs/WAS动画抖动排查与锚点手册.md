# WAS / TCP 动画「抖动」排查与锚点手册

> 适用：`assets/*.was`、`assets/data/**/*.tcp`（NPC、特效、UI 小动画、气泡装饰等）在 C++ 端播放时出现的**左右抖、上下蹦、节奏一顿一顿**。
> 结论先行：**抖动 90% 不是帧率问题，是「锚点口径」问题**。这份素材的每一帧自带 `key`（注册点），一旦绕过 `Was` 的锚点系统、自己拿 `SDL_RenderCopy` 按贴图左上角画，帧宽高每变 1px，整只精灵就跟着蹭 1px，看起来就是抖。

---

## 1. 判据：先分清是「空间抖」还是「时间抖」

| 现象 | 本质 | 去查哪里 |
|---|---|---|
| 精灵**整体左右/上下跳**，单帧定格时位置正常 | 锚点口径错（最常见） | `Was::Anchor` / 是否绕过 `RenderEx` |
| 精灵**一顿一顿、忽快忽慢** | 帧间隔或更新频率被改 | `SetFrameTime` / `Update` 调用点 |
| 只有**某个部位**动（环在晃、脚在飘） | 素材本身内容在帧内位移 | `ContentBase` / `ContentBottom` 锚点 |
| 冻住单帧看位置就是错的 | 放置点算错（不是抖） | 调用方的 x/y 基准 |

**第一步永远是定格单帧**：肉眼在动态下根本分不清是「抖动」还是「放置点错」。

---

## 2. 根因：帧宽高不同 + 逐帧 key

WAS 的帧头里每帧都有独立尺寸和 key：

```
271991A6.was（9 帧，气泡旁小精灵）
帧0 57x59 key=5,57   帧1 57x59 key=5,57   帧2 57x60 key=5,58
帧3 58x60 key=6,58   帧4 56x60 key=5,58   帧5 56x60 key=4,58
帧6 57x60 key=5,58   帧7 58x59 key=6,57   帧8 57x59 key=5,57
```

注意 `keyX` 和 `width` 是**联动**的：`w=56→keyX=4`、`w=57→keyX=5`、`w=58→keyX=6`（等价于 `keyX = w - 52`，key 在画布右侧 52px 处）。这意味着：

- **按贴图左上角钉死画**（`dst.x = 固定值`）：内容跟着帧宽变化左右蹭 2px → **左右抖**。
- **按帧 key 画**（`dst.x = 固定点 - keyX`）：`固定点 - (w-52) + 内容偏移`，内容落点几乎恒定 → **不抖**。

实测验证（同一批 9 帧，屏幕坐标下主体重心）：

| 锚点 | 主体重心 x 波动 |
|---|---|
| 左上角钉死（旧写法） | 27~29，抖 2px |
| `FrameKey` | 恒为「锚点 +23」，抖 ≤0.5px |
| `ContentBase` | 也稳（重心自对齐），但会跟着内容重心走，姿态变化时反而漂 |

> 结论：**多方向/带 key 的素材一律用 `FrameKey`**，这是 lua `动画:显示(x,y)` 的原生口径，也是 `mapani/change_point.tcp`（33 帧、帧尺寸偏移更大但不抖）当前在用的口径（见 `main.cpp` 传送点初始化处 `csq->SetAnchor(Was::Anchor::FrameKey)`）。

---

## 3. Was 锚点速查（include/res/Was.h）

| Anchor | 横向基准 | 纵向基准 | 适用 |
|---|---|---|---|
| `FrameKey`（默认） | 帧 keyX | 帧 keyY | **角色动作、带 key 的 UI 动画（首选）** |
| `TopLeft` | 0 | 0 | 无 key 的老素材、纯贴图 |
| `FrameCenter` | w/2 | h/2 | 内容严格居中的素材；帧宽一变就会蹭 |
| `FrameBottom` / `FrameBottomKey` | 0 / keyX | h（底边） | 站在地面的图标、表情行内（横向要 key） |
| `ContentBottom` | 帧 keyX | 内容底边 | 贴地特效（地面光圈）；配 `SetAnchorOffset(0, GetContentBottomRef())` |
| `ContentBase` | 实心带 alpha 重心 `baseX` | 实心带下沿 `baseRow` | 环/圈类特效用；姿态变化大的角色会漂 |

放置公式（**唯一正确写法**）：

```cpp
// 只想让「贴图左边 / 上边」落在某个位置时，用帧0的 key 反推锚点
const WasFrame* kf = anim->GetFrame(0);
const int left = 目标左边;
const int top  = 目标上边;
anim->SetAnchor(Was::Anchor::FrameKey);
anim->RenderEx(r, left + kf->keyX, top + kf->keyY, 1.0f, alpha);
```

**禁止**再出现这种写法（会抖）：

```cpp
SDL_Rect dst = { x, y, frame->width, frame->height };   // 左上角钉死 → 帧宽一变就蹭
SDL_RenderCopy(r, frame->tex, nullptr, &dst);
```

同理 `Anchor::FrameCenter` 在帧宽 56/57/58 交替时也会蹭 ±1px，只有当素材内容严格居中才可以接受。

---

## 4. 时间抖动：帧率与更新时机

1. **不要随手 `SetFrameTime`**。lua 侧只有在明确 `置帧率(1/20)` 的地方才有自定义节奏；`头顶聊天.lua` 里的小精灵从头到尾没调过，走的就是引擎默认（本端 `Was` 默认 125ms）。硬改成 100ms/50ms 等于把客户端节奏改掉，观感就是一顿一顿。
2. **更新时机对齐 lua**：lua 是 `显示()` 里先 `biaoq:更新()` 再 `biaoq:显示()`，即「画之前更新，用内部高精度时钟」。C++ 对应写法是在绘制函数里调无参 `anim->Update()`，而不是靠主循环 `Update(dt)` —— 后者一旦所在分支被跳过或一帧调两次，速度就飘。
3. `Was::Tick` 内部用 `SDL_GetPerformanceCounter`（微秒级）而非 `SDL_GetTicks`，就是为了避免 16/17ms 取整导致的「停 4 tick 再停 2 tick」。

---

## 5. 排查流程（照做即可）

1. **定格**：`GDXY2_GMANIM_FRAME=0..N`（或代码内 `SetFrame/Pause`）逐帧截图。
2. **量**：对每帧算主体（alpha≥96 或纯白像素）的水平重心 / 包围盒，看屏幕坐标下的**波动范围**。
   - 波动 0~1px → 锚点已对；
   - 波动 2px 以上 → 锚点口径错，换 `FrameKey`。
3. **看 key**：`GDXY2_GMANIM_DBG=1` 之类的调试开关打印 `width,height,keyX,keyY,baseX,baseRow`，确认 `keyX` 是否随 `width` 联动（联动 = 必须用 key 锚点）。
4. **对位置**：先不管抖动，用 `left/top + 帧0 key` 的公式把「贴图左上角」对到目标像素，再看动态。
5. **最后才调帧率**：只有确认「空间完全稳定、仍然一顿一顿」时才动 `SetFrameTime`。

---

## 6. 本端已有的调试开关

| 环境变量 | 作用 |
|---|---|
| `GDXY2_GMANIM_DBG=1` | 打印 ＧＭ 小精灵每帧 `w,h,key,baseX,baseRow` |
| `GDXY2_GMANIM_FRAME=N` | 定格在第 N 帧（配合 `Pause()`） |
| `GDXY2_GMANIM_MS=50` | 临时覆盖帧间隔 |
| `GDXY2_GMANIM_DX / DY` | 像素级平移，调位置不用重编译 |
| `GDXY2_FXRATE=1` | 打印所有动画的帧间隔（找出谁和 lua 不同步） |
| `GDXY2_ANIMTRACE=<tag子串>` | 只打该动画的**实际换帧间隔**，验证节奏 |
| `GDXY2_WASDUMP=<路径>` | 导出全部帧 PNG，配合 `tools/was_bbox.py` 量尺寸/重心 |
| `tools/was_bbox.py <file.was>` | 逐帧输出 `w,h,不透明包围盒,主体白 bbox` |

---

## 7. 两个实战案例

### 案例 A：`assets/271991A6.was`（ＧＭ 气泡旁的小精灵，9 帧）

- 现象：左右抖 2px；同时因为早先自己设过 100ms/50ms，节奏也不对。
- 错因 1：`SDL_RenderCopy` 左上角钉死 + 固定 58×60 槽位 → 帧宽 56/57/58 变化全变成位移。
- 错因 2：自己 `SetFrameTime(100)`，客户端是默认 125ms。
- 修法：`SetAnchor(FrameKey)` + `RenderEx(left + keyX0, top + keyY0, 1.0f, a)`；帧率交回默认；更新放在绘制前（无参 `Update()`）。
- 结果：9 帧主体重心波动 ≤0.5px，位置与客户端观感一致。

### 案例 B：`assets/data/mapani/change_point.tcp`（传送点，33 帧）

- 帧尺寸偏移比案例 A 更大，但**不抖**。
- 原因：一直是 `FrameKey` 口径（`main.cpp` 传送点初始化：`csq->SetAnchor(Was::Anchor::FrameKey)`，注释写明「lua: 每帧帧头 key 当中心」）。
- 曾用 `ContentBase`（F4）解决「环上下摆」，用 `FrameKey`（F3）解决「整体左移/串位」；两者只影响 dst，不改像素。

---

## 8. ＧＭ 顶部气泡：素材位置 / 随机小精灵 / 队列

### 8.1 素材位置（2026-12 调整）

全部搬到 `assets/data/dbq/`（`ResDataPath("dbq/xxx.was")`，`dataRoot = assets/data`）：

| 文件 | 用途 | 规格 |
|---|---|---|
| `9368F59D.was` | ＧＭ 气泡底图（黑底金虚线 + 红心） | 1 帧 77×72，四角 16×16 |
| `8DF8B757.was` | 小精灵·张嘴巴 | 11 帧，58×60 |
| `333A64CB.was` | 小精灵·带眼镜 | 10 帧，60×60 |
| `271991A6.was` | 小精灵·默认 | 9 帧，57×59 |
| `DC43001F.was` | 小精灵·红爱心眼 | 7 帧，57×60 |

### 8.2 小精灵随机

`LoadGmAnim()` 一次把 4 只全加载到 `gmAnims_`，每条消息轮到显示时由 `StartGmAnim()` 随机挑一只（避免连续两次同一只），并 `SetFrame(0) + Play()` 从头播。全部 `Anchor::FrameKey` + 默认 125ms，理由见第 2、3 节。

槽位常量：`kGmFaceW = 60`（最宽的 333A64CB）、`kGmFaceH = 60`、`kGmFaceGap = 6`、`kGmFaceDrop = 0`。

### 8.3 队列（不再叠多个气泡）

- `gm_` 是 **FIFO 队列**：`SayGm()` 只做 `push_back`，绘制只画 `gm_.front()`，所以**任何时候屏幕上只有 1 个 ＧＭ 气泡**。
- 队首存活 `kGmHold = 6s`，之后按 `a -= floor(dt*300)` 淡出（约 0.85s），到 0 就 `erase(begin())`，下一条自动接上并从第 0 帧开播。
- 队列上限 `kGmMaxQueue = 8`，超出时丢「最老的待显示条」（`erase(begin()+1)`），不会打断正在显示的那条。
- 与地图喊话（`ui/hhk.png` 九宫拉伸、多条往上叠）**完全隔离**：`list_` 那套逻辑没动，聊天框里依旧是多气泡。

### 8.4 自检

| 环境变量 | 作用 |
|---|---|
| `GDXY2_GMSHOUT="文本"` | 启动即走 ＧＭ 频道，入队 1 条 |
| `GDXY2_GMSHOUT_QUEUE=1` | 再补 2 条，验证「同时只显示 1 个」与出队节奏 |
| `GDXY2_GMANIM_FRAME / _MS / _DX / _DY` | 同第 6 节，作用于当前显示的那只小精灵 |

日志关键字：`ＧＭ 气泡入队`（含队列长度）、`ＧＭ 气泡使用小精灵 #n`、`ＧＭ 气泡显示完毕出队（t=...ms dt=...）`。

---

## 9. 一句话检查清单

- [ ] 用的是 `RenderEx` + 锚点，而不是手算 `SDL_Rect`？
- [ ] 带 key 的素材用 `FrameKey`？
- [ ] 没乱调 `SetFrameTime`？
- [ ] 更新在绘制前、用内部时钟？
- [ ] 定格单帧量过重心波动 ≤1px？
- [ ] 位置是用「帧0 key 反推锚点」算出来的，而不是猜的？
# CCB 支线评估与迁移

 > 本文合并原 `docs/35`、`36`、`37` 三份 CCB 支线文档（2026-12-08）。
> **定位：交付之后的支线，不承载游玩**。主线是 0.I 整合包（钉死 `79ff3527`）；
> CCB 只做定期同步与交付之后可选的 PR，内容与整合包适配无限期推迟。
> 理由与决策见 [`docs/14`](archive/14-迁移CCB评估.md) §9（归档 stub，正文在 `archive/14`），
> 进度见 [`docs/15`](15-当前状态与接手指南.md)。

## 章节导航

| 章 | 内容 | 原文档 |
|---|---|---|
| §A | 可行性：基线、体量、可迁三件、不能整文件搬的四条证据 | 35-从CCB迁移UI的可行性评估 |
| §B | 回迁成本：按层分解、SDL 硬分叉、增量收益、五条降本约束 | 36-回迁CCB的成本与增量收益 |
| §C | 迁移清单：不变量、SDL 改写点、API 映射、ImGui 版本、i18n、验收 | 37-迁移清单-0I到CCB |

---

## A. 可行性：基线、体量、可迁三件、不能整文件搬的四条证据

### A.1 结论

1. **"迁 CCB 的 UI"实际可迁的东西很小，且不是文件级迁移。** CCB 相对 0.I 真正有价值
   的增量是三层机制：事件闸门（约 80 行）、同帧 overlay 与残留清理（约 20 行）、
   以及 `mouse_button_capture`（34 行）。这些是**结构**，不是可整体拷贝的模块。
2. **不能整文件搬 `cata_imgui` / `ui_manager` / `sdltiles`。** CCB 的 `sdltiles.cpp`
   是 8715 行，0.I 是 4295 行；差异主要来自 0.I 完全没有的一套着色器与渲染目标恢复
   子系统（`cata_shader`、`variant_pass`、`permanent_render_target_bind`、
   `renderer_should_abort_frame` 等 7 个符号在 0.I 源码里命中数为 0）。搬一个文件等于
   搬一个子系统，且是 0.I 不需要的（为 Android 渲染器重建服务）。
3. **CCB 的 `cataimgui::window` 反而比 0.I 少东西。** 我们为了新 UI 给 0.I 打了
   `manual_window` / `disable_uis_below` 补丁（`patch_src.py:812-931`），CCB 树里
   这两个名字出现 0 次；CCB 的构造函数只有 `(flags)` 与 `(id, flags)` 两种。把 CCB
   的头文件覆盖过来，我们唯一的窗口类 `shell_panel` 立刻编译不过。
4. **"走到底"的正确形态是让 0.I 的集成层与 CCB 同构，而不是把 CCB 的引擎代码搬进来。**
   同构之后，将来迁移这一层是零成本；搬代码则会先把 0.I 拖进一个它没有的渲染子系统，
   在交付期内增加的是风险，不是速度。
5. **顺带修正 docs/34 的一处判断：HUD 不需要第二个 ImGui 帧，也不需要延后
   `RenderDrawData`。** 0.I 的渲染目标平常就是 `display_buffer`，ImGui 画进去会被
   `refresh_display()` 一起 blit，alpha 本来就成立。之前的亮度累积是"overlay 重绘在
   旧像素上"的重绘时机问题，CCB 用 `request_clear()` + 重发作废解决，不是靠换帧。

### A.2 测量：两边各有什么

#### A.2.1 基线不同源

| | CCB | 0.I（本项目） |
|---|---|---|
| 上游 | `cdda/master` commit `221c786e7d` | `0.I-branch`，钉死 `79ff3527` |
| 版本串 | `2026-11-18-ccb-master` | 整合包 build `2026-06-17-1645` |
| 交付角色 | 支线，迁移目标 | 主线，交付与游玩 |

两者不是同一条分支的两个时间点，是 master 与 0.I 两条线。这一点决定了下面所有成本。

#### A.2.2 文件体量

| 文件 | 0.I | CCB | 说明 |
|---|---|---|---|
| `sdltiles.cpp` | 4295 行 | 8715 行 | CCB 多出着色器、变体通道、渲染目标恢复、触摸 |
| `sdltiles.h` | 72 行 | 214 行 | 多出 `display_buffer_draw_scope`、坐标转换、恢复接口 |
| `cata_imgui.cpp` | 45654 B | 55018 B | 多出后端生命周期、`want_capture_*`、触摸手势 |
| `cata_imgui.h` | 5329 B | 10993 B | 多出 `HEADLESS`、缩放字号、`TextKeybinding` 等 |
| `ui_manager.cpp` | 18460 B | 21260 B | 多出 draw scope、`redraw_uis_below` |
| `adaptive_imgui_dialog.* | 不存在 | 24 KB | CCB 的自适应对话框，0.I 没有 |
| 页面层 `ui_shell_*` | 约 1.1 MB | 37 KB | **CCB 基本还是原版 UI，页面资产在 0.I 这边** |

#### A.2.3 CCB 独有的底层符号（0.I 命中数全为 0）

`permanent_render_target_bind`、`cata_shader`、`bind_result`、`variant_pass`、
`renderer_should_abort_frame`、`get_shared_variant_pass`、`RenderTexturedMesh`。
这些是 CCB `display_buffer_draw_scope` 的依赖链。也就是说，那个看起来很合适的
RAII 类不能单独摘出来用，摘它就要连带摘整套渲染后端改造。

### A.3 真正值得迁的三件东西

#### A.3.1 事件闸门（约 80 行）

CCB 在 SDL 事件泵里做四件事（`sdltiles.cpp:6955-6990`、`7303-7373`）：

1. `convert_event_to_display_buffer_coords()` 把窗口坐标换成显示缓冲坐标；
2. 喂给 ImGui：`imclient->process_input()`；
3. `ui_shell::on_event()` 命中就 `continue`，游戏侧完全收不到；
4. `mouse_button_capture::process()` 锁存"这次按下归 UI"，释放时即使 UI 已关也吃掉；
5. `want_capture_mouse()` 在移动、按下、释放、滚轮四处拦住游戏；
   `want_text_input()` 拦住键盘与文本输入。

其中可直接照抄的部分：

| 件 | 位置 | 体量 |
|---|---|---|
| `mouse_button_capture.h` | CCB `src/mouse_button_capture.h` | 34 行，无依赖 |
| `want_capture_mouse()` | `cata_imgui.cpp:732-753` | 约 22 行，依赖 `ui_adaptor::has_imgui()` 与 `ImGui::GetIO().WantCaptureMouse` |
| `want_text_input()` | `cata_imgui.cpp:754-757` | 3 行 |
| `clear_active_item()` / `clear_text_focus()` | `cata_imgui.cpp:803-813` | 8 行 |
| 事件泵接线 | `sdltiles.cpp` 五处 | 约 20 行 |

`ui_adaptor::has_imgui()` 在 0.I 已有，`WantCaptureMouse` 是 ImGui 自带字段，
所以这部分**没有 0.I 缺失的依赖**，是本轮唯一"照抄即可"的部分。
`mouse_button_capture.h` 已经复制进 `tools/ui_hub/src/`（11-29 05:10）。

#### A.3.2 同帧 overlay 与残留清理（约 20 行）

CCB 的 overlay 不建 ImGui 窗口，用 `ImGui::GetForegroundDrawList()` 在
`redraw_invalidated()` 末尾、`end_frame()` 之前画。残留由
`request_clear()` / `clear_pending()`（`cata_imgui.cpp:637-645`，8 行）加
`clear_sdl_window()` 处理；触发点是 `ui_manager.cpp:393-398`：当某个
`ui_adaptor` 标记了 `redraw_uis_below`，就清缓冲并把整个 UI 栈标记为作废，
让地形连同 overlay 一起重画一遍。

这个模式在 0.I 上可以用现成设施等价实现，不需要 `redraw_uis_below` 这个新字段：

- 0.I 有 `game::invalidate_main_ui_adaptor()`，HUD 的拖动分支已经在用
  （`ui_shell_hud.cpp` 的 `g_modules_moving` 分支）；
- 只要把"拖动时作废底图"推广成"HUD 重绘时作废底图"，累积就不会发生。

代价是 HUD 重绘的那一帧要连地形一起重画。这本来就是 CDDA 在界面变化时的行为，
不是新增开销；关键是**只在 HUD 真的重绘时才作废**，静止时两边都不画。

#### A.3.3 不需要迁的部分（明确排除）

- `display_buffer_draw_scope` 及其恢复机制：依赖第 2.3 节的 7 个符号，0.I 没有，
  而且它的用途是 Android 渲染器重建后不崩，与桌面端无关。
- 触摸与手势：`handle_vertical_swipe`、`scoped_interaction_suppression`、
  `vertical_scroll_window_at`、`min_screen_res_*`、`HEADLESS`。
- 缩放字号、`TextKeybinding`、`BeginTabItem`、后端生命周期包装：与本次问题无关，
  属于 CCB 自己的 UI 需求。
- CCB 的 `ui_shell.cpp`（7 KB）：是我们早先在 CCB 做的标签条 prototype，
  0.I 的页面层已经远超它，没有回流价值。

### A.4 反向成本：把我们的页面搬到 CCB

这个方向必须一起算，否则"迁 CCB"只看到了收益的一半。

| 项 | 事实 | 结论 |
|---|---|---|
| 窗口类耦合 | 全项目只有 `shell_panel` 一个类继承 `cataimgui::window`（`ui_shell_inv.cpp:2192`） | 耦合集中，改造点少 |
| 但构造函数 | 它用的是 `(id, flags, disable_uis_below, manual_window)`，CCB 没有后两个参数 | 要重新实现 `patch_src.py:812-931` 的补丁 |
| 数据层补丁 | `inv_dump_all`、`sort_worn_by_layer` 是我们加到 0.I 的 `item`/`outfit` 上的，CCB 里 0 命中 | 要在 master 的 item 结构上重做 |
| API 漂移 | 页面代码约 1.1 MB，依赖 Character/item/map 的 0.I 形态 | 未知量最大的一项，只能靠真编译量 |
| 交付约束 | 交付与游玩是 0.I 整合包（195 个 mod 目录，为 0.I 数据制作） | 换基线等于整合包全部重测 |

所以"把页面搬到 CCB"不是一个 UI 任务，是一次整包迁移；它被
`docs/14` §9 的结论（内容与整合包适配无限期推迟）挡着，不是本轮能解的。

### A.5 关键修正：HUD 不需要第二个帧

这一条推翻 `docs/31` §D4（HUD 审查） 里"最终要做 C（延后 `RenderDrawData`）"的推断。

0.I 的实际渲染顺序（`sdltiles.cpp:235-250`、`540-562`）：

1. 初始化时 `SDL_SetRenderTarget(renderer, display_buffer)`，此后目标一直是它；
2. 一帧里地形与 ImGui 都画进 `display_buffer`；
3. `refresh_display()` 临时切到窗口，`ClearScreen()`、`RenderCopy(display_buffer)`、
   安卓附加件、`RenderPresent()`，再切回缓冲。

也就是说 **ImGui 与地形本来就在同一张缓冲上合成**，半透明从来不需要额外机制。
之前把 HUD 挪到 `refresh_display()` 里画，是画在**窗口**上，那才会脱离缓冲、
才需要第二个帧，才丢失鼠标边沿。这是一个自我制造的问题。

亮度累积的真实成因是：HUD 重绘时地形没有重画，半透明像素叠在上一帧的自己上面。
正确解法是"重绘 overlay 的那一帧同时作废底图"，即第 3.2 节；不是换帧，也不是
延后 `RenderDrawData`。

### A.6 建议路线

**做"同构"，不做"搬迁"。**

1. **第 0 步（解阻）**：HUD 回正常帧（`ui_adaptor` + `on_redraw`），删掉
   `hud_redraw()` 与它在 `patch_src.py` 的两处注入。这一步已经改了一半：源码侧
   `hud_redraw` 已删，`patch_src.py:1904` 与 `:2871` 还留着注入，构建会报未定义符号。
2. **第 1 步（照抄 CCB 的可移植件）**：`mouse_button_capture.h`（已拷贝）、
   `want_capture_mouse` / `want_text_input` / `clear_active_item` 加进 0.I 的
   `cata_imgui`，事件泵按 `sdltiles.cpp:6955-6990` 的方式接线。这是唯一"以后迁 CCB
   时一行不用改"的部分，也是本轮收益最高的部分。
3. **第 2 步（残留）**：HUD 重绘时调 `g->invalidate_main_ui_adaptor()`。先实测；
   如果帧时间不可接受，再考虑给 0.I 加一个 `request_clear` 式的清缓冲钩子
   （8 行，依赖 0.I 已有的 `ClearScreen`），而不是引入 CCB 的 draw scope。
4. **第 3 步（可选，独立评估）**：如果以后要接 Android 或高 DPI 缩放，那是
   `display_buffer` 尺寸与坐标转换的问题，届时按 CCB 的
   `get_display_buffer_dims` / `convert_event_to_display_buffer_coords` 重新实现，
   仍然不需要搬 CCB 的着色器层。

**明确不做的**：

- 不用 CCB 的 `cata_imgui.*` / `ui_manager.*` / `sdltiles.*` 覆盖 0.I 的同名文件；
- 不引入 `display_buffer_draw_scope`、`cata_shader`、`variant_pass`；
- 不在本轮讨论"把项目基线换成 CCB"。

### A.7 待确认

反向问题（做完之后回迁 CCB 要付多少、CCB 除 UI 之外能带来什么）单独写在
[docs/35](35-CCB支线评估与迁移.md)：结论是回迁的主成本在页面层的游戏 API 漂移
（`character.h` 语义差异 923 行）与 SDL2 到 SDL3 的改写，与集成方案无关；
而 CCB 的增量（SDL3 GPU 通道、5576 行 3D、Android 触摸）全部依赖 SDL3，
现在无法回流 0.I。

1. 是否认可"同构不搬迁"，即只把第 3.1 / 3.2 节的机制移植进 0.I？
2. 第 0 步要不要现在做完（删 `patch_src.py` 两处 `hud_redraw` 注入），让树恢复可构建？
3. 第 2 步先按 `invalidate_main_ui_adaptor` 实测，还是直接加 `request_clear` 式钩子？
   前者零新增接口但有地形重画开销，后者多 8 行但要动 `sdltiles` 的清屏路径。


## B. 回迁成本：按层分解、SDL 硬分叉、增量收益、五条降本约束

### B.1 结论

1. **回迁的主要成本不在 UI 集成层，在页面层的游戏 API 漂移与 SDL2 到 SDL3 的改写。**
   这两项与“搬结构还是搬文件”无关，现在无论怎么选都省不掉。
2. **同构让事件闸门这一层回迁成本归零。** 我们自己写的那约 140 行，迁移时是删除，
   不是移植，因为 CCB 已经有同一套东西。
3. **CCB 的增量全部是平台级的，现在无法回流到 0.I。** SDL3 的 GPU 变体通道、
   5576 行 3D 渲染、Android 触摸，都建立在 SDL3 之上；0.I 是 SDL2。
   它们只能在整体迁移时一次性到手，不能提前搬。
4. **所以“部分搬迁”不增加回迁成本，反而减少一层。** 真正该做的是现在就约束 API 表面，
   把回迁变成机械工作（见 §5）。

### B.2 两个基线的真实距离

| 项 | 值 |
|---|---|
| 0.I 固定提交 `79ff3527` | 2026-06-17 |
| CCB 基线 `221c786e7d`（`cdda/master`） | 2026-06-01 |
| 时间间隔 | 16 天 |
| 分支形态 | 0.I 是 stable 分支（只 backport）；CCB 是 master 加自有内容 |
| 渲染后端 | 0.I 是 SDL2；CCB 是 SDL3 only（`CMakeLists.txt:3`，要求 SDL3 3.4.0 以上） |

时间上只差 16 天，但**渲染后端是硬分叉**：CCB 的 `CMakeLists.txt` 明写
“SDL2 support was removed; SDL3 is the only tiles backend”，
`SDL_SetGPURenderState`、`SDL_RenderTexture`、`SDL_RenderTextureRotated`
在 0.I 源码里命中数全为 0。

核心头文件的语义漂移（忽略空白与空行后统计，`+`/`-` 行合计）：

| 头文件 | 0.I 行数 | CCB 行数 | 差异行 |
|---|---|---|---|
| `character.h` | 4239 | 4746 | 923 |
| `item.h` | 3493 | 3911 | 614 |
| `map.h` | 2557 | 2917 | 590 |
| `avatar.h` | 442 | 459 | 213 |
| `uistate.h` | 278 | 329 | 135 |

这个差异同时包含 master 在 16 天里的上游改动与 CCB 自己的内容改动，
两者都要求改我们的调用点，不能靠“等等就好了”消掉。

### B.3 回迁成本分解

按我们将来会写出来的东西分层。体量是目前工作区的实测值。

| 层 | 我们的形态与体量 | 回迁动作 | 成本 |
|---|---|---|---|
| 页面层 | 24,034 行：`ui_shell_inv.cpp` 10,742、`char` 5,120、`craft` 3,453、`construct` 1,650、`faction` 1,169、`text` 569、`hud` 1,331；其中 1394 处 `ImGui::` 调用 | 编译，按 master 的 Character/item/map API 逐个修 | **主成本**，只能真编译量化 |
| SDL 触碰 | `patch_src.py` 里 4 处 `sdltiles.cpp` 补丁，加 `pixel_minimap::render_texture()` 约 17 行 | 改写为 SDL3（`SDL_RenderTexture` / `render_target_scope`） | 小，但要逐处确认 |
| `cata_imgui` 补丁 | `manual_window` / `disable_uis_below`（`patch_src.py:812-931`），消费面是 `shell_panel` 一个类（`ui_shell_inv.cpp:2192-2767`，576 行）加 7 个调用点 | 在 CCB 的 `cata_imgui` 上重做补丁，或改用 CCB 的窗口机制 | 小 |
| 事件闸门 | 约 140 行（`mouse_button_capture`、`want_capture_mouse`、`want_text_input`、事件泵接线） | **删除**，改用 CCB 现成的 | 零 |
| HUD 模块层 | `ui_shell_hud.cpp` 1331 行，其中 124 处 `ImGui::` | 绘制与数据部分编译；小地图纹理部分按 SDL3 重写 | 中 |
| i18n | `tools/ui_hub/l10n/zh_CN.po` 759 条 `msgid`（758 条已译，1 条未译） | 走 CCB 的翻译流程；CCB 源码树 `lang/po` 是空目录（只有 README） | 流程成本，非代码 |

页面层为什么是主成本：`ImGui::` 本身跨版本稳定，真正会挡编译的是游戏数据 API。
而这一层的 1394 处 UI 调用只依赖 24 处 `cataimgui::`，说明页面代码对 UI 框架的耦合
极低；反过来说，**耦合都压在游戏数据上**，而游戏数据正是漂移最大的部分。

### B.4 CCB 在 UI 之外的增量

#### B.4.1 版本级差异（实测）

| 项 | 0.I | CCB | 对我们的影响 |
|---|---|---|---|
| ImGui | 1.91.5 | 1.92.8 | **无影响**，见下 |
| SDL | 2 | 3（3.4.0 以上） | 只影响平台胶水，见 4.3 |
| zh_CN 已译 msgid | 87,106 | 96,463 | CCB 多 13,083 条，但我们只有 758 条自己的文案 |

ImGui 1.92 把绘制函数的纹理参数从 `ImTextureID` 改成 `ImTextureRef`，但
`ImTextureRef(ImTextureID)` 是非 explicit 构造，我们 6 处 `AddImage` 不改就能编译；
`PushFont`（1.92 改了签名）我们一处没用，`ImGui::Image()` 直接调用 0 次。
所以这个版本跨越**不构成迁移成本**。

#### B.4.2 CCB 的本地化资产

用 release 的 zh_CN mo 与 0.I、我们的 po 三方对比：

- CCB 96,463 条已译，比 0.I 多 13,083 条；两版译法不同的有若干，集中在方位词
  （0.I「北方」对 CCB「北侧」）。
- 我们 759 条 `msgid`（758 条已译）里，0.I 已有现成译法 211 条，CCB 有 217 条，
  **仅 CCB 有、0.I 没有的只有 14 条**（如 `Carried weight` 到「承载重量」、
  `Dispersion` 到「散布」）。
- 结论：CCB 的 mo 不是"大量可复用资产"，但可以当**术语参照**用，
  尤其那 14 条与 §5 的术语分歧。真正的收益是合并时不必重译 217 条。

#### B.4.3 CCB 的平台级增量

| 能力 | 体量 | 对现在的我们 | 能否回流 0.I |
|---|---|---|---|
| SDL3 加 `cata_shader` / `variant_pass` | `SDL_SetGPURenderState` 命中 3 个文件 | GPU 滤镜、缩放、色调；桌面端不是刚需 | 不能，SDL3 专属 |
| 3D 渲染 | `render3d.cpp` 5576 行加 `render3d.h` 74 行 | 可选 3D 视图 | 不能，依赖 GPU 渲染状态 |
| Android 触摸交互 | `display_buffer` 缩放、`handle_vertical_swipe`、快捷栏、虚拟摇杆 | 只有做移动端才用得上 | 不能，整套基于 SDL3 与触摸事件 |
| master 16 天的上游修复 | 未知 | 0.I stable 会选择性 backport | 部分可以，走普通补丁 |
| 翻译资产 | zh_CN mo 96,463 条 | 术语参照，非直接复用 | 见 4.2 |
| 页面层代码 | CCB `ui_shell_*` 约 37 KB，基本是原版 UI | 无 | 无 |
| 内容与平衡改动 | CCB 自有 | 与我们的整合包无关 | 不适用 |

**小结**：CCB 的增量是"换一个更现代的平台（SDL3 桌面、移动端、3D）"，
不是"多出一批可拼装的 UI 组件"。它不能提前搬进 0.I，只会在整体迁移时一次性到手。
这也意味着**现在为"拿到 CCB 的能力"而搬迁是没有收益的**，因为拿不到。

#### B.4.4 SDL3 会不会妨碍后续开发

不会，但边界要说清：

- **UI 逻辑开发无影响。** 页面层 1394 处 `ImGui::` 与后端无关；`cataimgui::window`
  是 0.I 与 CCB 都有的抽象。
- **平台胶水有影响，但集中在 3 个文件、约 20 个 API 名。** 清单在
  [docs/35](35-CCB支线评估与迁移.md) §2：光标枚举改名、`SDL_*Surface` 改名、
  `SDL_QueryTexture` 到 `SDL_GetTextureSize`、`IMG_Load_RW` 到 `IMG_Load_IO`。
  都是机械替换，不是重设计。
- **其中 27 处（光标块）可能是多余的，删掉更省事。** 我们手写了 8 个系统光标并在
  `apply_shell_mouse_cursor()` 里自己 `SDL_SetCursor`，但 ImGui 后端本来就做这件事：
  0.I `imgui_impl_sdl2.cpp:528-536` 在 init 建光标，`ImGui_ImplSDL2_NewFrame()`
  在 `cata_imgui.cpp:574` 被调用；CCB 的 `imgui_impl_sdl3.cpp:715` 同样有
  `UpdateMouseCursor`，而 CCB 源码里零光标代码。删前需实测悬停窗口边缘时的形状变化。
- **原先需要提前决定的一处已经解决**：HUD 曾把边环 PNG 嵌进 `.h` 再从内存加载
  （`IMG_Load_RW`，SDL2 专属写法，CCB 没有先例）。11-29 05:40 改为
  `data/ui/hud_ring.png` 按路径加载，源码侧用项目的 `load_image()`（CCB 也有），
  内存加载路径彻底消失。素材落在 `tools/ui_hub/assets/`，`.gitignore` 开了定向例外。

### B.5 现在就能降低回迁成本的五条约束

1. **不新增 `cata_imgui` 补丁。** 已有两个补丁的消费面锁死在 `shell_panel` 一个类；
   任何新页面都不许再传 `manual_window` 或新增基类方法。
2. **页面层只用 ImGui 核心加我们自己的 helper。** 现在是 1394 比 24，
   保持这个比例，不往 `cataimgui` 上加新方法。
3. **三个数据层补丁（`inv_dump_all`、`move_worn_item`、`sort_worn_by_layer`）
   的调用点保持在 7 个。** 每多一个调用点，回迁时多一处要改。
4. **SDL 触碰集中在 `patch_src.py` 的 4 处加小地图纹理一处**，并在每处注释里写明
   “SDL3 迁移时改这里”，避免以后有人在新文件里直接调 SDL。
5. **i18n 统一走 `tools/ui_hub/l10n/zh_CN.po`。** 现在 759 条、1 条未译；
   字符串散落在代码里会让回迁时的翻译合并变成人工翻找。

这五条不需要新代码，只需要在后续开发里当纪律用。它们的作用是把回迁从
“重新设计”降级为“逐文件编译并改 API”。

### B.6 什么条件下才该整体迁

- 整合包内容（195 个 mod 目录）在 CCB 上重新验证通过；
- 本地能出 SDL3 构建；
- 页面层编译通过率与改动量可接受（这一项要先用一个页面做探针，不要一次全上）。

在此之前，交付是 0.I 整合包，CCB 内容适配按 `docs/14` §9 仍然无限期推迟。
所以“部分搬迁”不是折中，而是把迁移成本压到最低、同时不阻塞交付的唯一解。

### B.7 待确认

1. **回迁时 CCB 是否接受我们给 `cata_imgui` 打的 `manual_window` 补丁？**
   用户已答复：UI 没有别人在做，只要补丁没有性能问题、不引入新 bug、遵守开发规范，
   上游就会接受。因此这一项从"风险"降为"工程要求"：落地时要自证不启用时零影响，
   并说明为什么需要（可拖动/缩放的窗口矩形）。
   若最终不接受，`shell_panel` 要改用 CCB 的 `set_redraw_underlay` 与 `hide_ui`
   （语义不同），那会让 §3 里那一行从"小"变成"中"。
2. **i18n 走哪个流程？** CCB 源码树 `lang/po` 是空目录，需要确认他们用哪个翻译平台，
   否则 758 条字符串迁移时会散掉。
3. **迁移清单已建**：[docs/35](35-CCB支线评估与迁移.md)，含开发期不变量、
   SDL 改写点、ImGui 版本影响、探针编译顺序与 i18n 合并步骤。后续每加一个页面补一行。


## C. 迁移清单：不变量、SDL 改写点、API 映射、ImGui 版本、i18n、验收

### C.1 开发期不变量（现在就要守）

这几条不需要新代码，作用是让回迁从"重新设计"降级为"逐文件编译改 API"。

- [ ] **I1 不新增 `cata_imgui` 补丁。** 现有 `manual_window` 与 `disable_uis_below`
      的消费面锁死在 `shell_panel` 一个类。
      验证：`grep -c manual_window tools/ui_hub/src/*.cpp` 结果应为 1（当前 1）。
- [ ] **I2 页面层不直接调 SDL。** 当前只有 3 个文件碰 SDL，按 `SDL_` 出现次数计：
      `ui_shell_inv.cpp` 49（其中光标块 27）、`ui_shell_hud.cpp` 8、`ui_shell_icon.cpp` 2。
      验证：`grep -rhoE "\b(SDL|IMG)_[A-Za-z0-9_]+" tools/ui_hub/src/*.cpp | sort -u`
      的清单不再变长。需要新平台能力时，写进上面 3 个文件之一，不要新开文件。
- [ ] **I3 页面逻辑只用 ImGui 核心加自己的 helper。** 当前比例 1394 处 `ImGui::`
      比 24 处 `cataimgui::`；不往 `cataimgui` 上加新方法。
- [ ] **I4 三个数据层补丁的调用点保持 7 个。** `inv_dump_all` 3、`move_worn_item` 2、
      `sort_worn_by_layer` 1、`manual_window` 1。
      验证：`for s in inv_dump_all move_worn_item sort_worn_by_layer manual_window; do
      grep -rho "$s" tools/ui_hub/src/*.cpp | wc -l; done`
- [ ] **I5 i18n 只走 `tools/ui_hub/l10n/zh_CN.po`。** 当前 759 条 `msgid`，758 条已译、1 条未译。
      字符串不写死在代码里，否则回迁时翻译合并要人工翻找。
- [ ] **I6 每个新页面在 `docs/15` 登记、写 `logs/`，并在本清单 §2 补它的平台改写点。**

### C.2 平台层改写点（SDL2 到 SDL3）

#### C.2.1 已验证的 API 改名（CCB 源码中实际在用）

| 我们用到的 | SDL3 对应 | 依据 |
|---|---|---|
| `SDL_CreateRGBSurface` | `SDL_CreateSurface` | CCB 3 个文件在用 |
| `SDL_FreeSurface` | `SDL_DestroySurface` | CCB 4 个文件在用 |
| `SDL_MapRGBA` | `SDL_MapSurfaceRGBA` | CCB 2 个文件在用 |
| `SDL_QueryTexture` | `SDL_GetTextureSize` | CCB 1 个文件在用 |
| `SDL_LockSurface` / `SDL_UnlockSurface` | 同名保留 | SDL3 未改名 |

#### C.2.2 需自行确认的改写（CCB 没有先例）

| 我们用到的 | 建议 | 备注 |
|---|---|---|
| ~~`SDL_RWFromConstMem` 加 `IMG_Load_RW`~~（已解决，11-29 05:40） | 改为按路径加载 `data/ui/hud_ring.png`，用项目的 `load_image()`，内存加载路径已删除 | SDL2 与 SDL3 都能用同一个 `load_image()`，不再有 `IMG_Load_RW` 到 `IMG_Load_IO` 的改写 |
| ~~`SDL_CreateRGBSurface` 加手工遮罩~~（已解决，11-29 05:40） | 该函数本来就是死代码（无调用点），已随 `ensure_minimap_mask()` 一并删除 | 省掉 `SDL_CreateSurface` / `SDL_MapSurfaceRGBA` / `SDL_DestroySurface` 三处改写 |
| `SDL_SYSTEM_CURSOR_*` 枚举（`ui_shell_inv.cpp:232-239`，8 个） | 首选**整段删除**；次选改名 `SDL_SYSTEM_CURSOR_DEFAULT` / `_TEXT` / `_POINTER` / `_EW_RESIZE` / `_NS_RESIZE` / `_NWSE_RESIZE` / `_NESW_RESIZE` / `_MOVE` | 后端本来就会处理光标：0.I `imgui_impl_sdl2.cpp:528-536` 在 init 建光标，`ImGui_ImplSDL2_NewFrame()` 在 `cata_imgui.cpp:574` 被调用；CCB 的 `imgui_impl_sdl3.cpp:715` 同样有 `UpdateMouseCursor`。CCB 源码里零光标代码，说明它靠后端就够。删前要实测：悬停窗口边缘时 `ImGui::SetMouseCursor` 是否真的改变形状 |
| `SDL_SetRenderTarget`（`patch_src.py` 的 `pixel_minimap::render_texture`，约 17 行） | CCB 用 `cata_shader::render_target_scope` 加 `permanent_render_target_bind` | 需与该层的 `variant_pass` 配合，不能直接 `SDL_SetRenderTarget` |
| `patch_src.py` 的 4 处 `sdltiles.cpp` 补丁 | 事件闸门部分**删除**（CCB 已有）；`TERMX` 守卫与 `hud_sidebar_hidden` 保留 | 删除项见 §3 |

#### C.2.3 逐文件勾选

- [ ] `ui_shell_inv.cpp`：光标块 27 处（**建议先验证后端能否替代，能则整段删除**，
      删掉后该文件的 `SDL_` 出现次数从 49 降到 22）
- [x] `ui_shell_hud.cpp`：已从 18 处降到 8 处（删内嵌 PNG 加载与死掉的遮罩生成），
      剩余 `SDL_CreateTextureFromSurface`、`SDL_DestroyTexture`、
      `SDL_SetTextureBlendMode`、`SDL_BLENDMODE_BLEND` 在 SDL3 下同名，无需改写
- [ ] `ui_shell_icon.cpp`：`SDL_QueryTexture` 1 处
- [ ] `patch_src.py`：`pixel_minimap::render_texture` 的渲染目标处理
- [x] **事件闸门（11-29 05:52 已接线，回迁时整段删除）**：`cata_imgui.h/cpp` 的
      `want_capture_mouse` / `want_text_input` / `clear_active_item`，
      `mouse_button_capture.h`，以及 `sdltiles.cpp` 事件泵里的 5 处调用
      （移动、按下、释放、滚轮、锁存）。CCB 已有同一套，迁移时删掉自己的、
      改用 CCB 的即可，这就是「同构」省下来的那一层。
- [ ] `patch_src.py`：`sdltiles.cpp` 其余补丁逐个复核（`TERMX` 守卫等）

### C.3 ImGui 从 1.91.5 到 1.92.8 的影响

结论：**对我们现有代码无影响**，已核实。

- `ImDrawList::AddImage` 的纹理参数从 `ImTextureID` 变成 `ImTextureRef`，
  但 `ImTextureRef(ImTextureID)` 是**非 explicit** 构造，我们的 6 处
  `reinterpret_cast<ImTextureID>(...)` 不改就能编译。
- `PushFont` 在 1.92 改了签名，我们**一处没用**（0 次）。
- `ImGui::Image()` 我们直接调用 0 次，全部走 `AddImage`。
- `ImGui::GetFont`（104 处）、`ImDrawList`（68 处）、`ImGuiCol_*`、`BeginChild`、
  `TableNextColumn` 均为稳定接口。

仍需在第一次 CCB 编译时实测的点：`ImGuiWindowFlags_*` 组合、
`PushStyleVar/Color` 的配对、`ImGui_ImplSDL3` 的坐标与缩放行为。

### C.4 游戏数据 API 漂移（真正的主成本）

- [ ] 用**一个页面**做探针编译，不要一次全上。建议 `ui_shell_text.cpp`（569 行，
      依赖最少），其次 `ui_shell_construct.cpp`（1650 行）。
- [ ] 记录探针的改动量与错误类型，用它估算其余 23,465 行。

漂移参考值（忽略空白与空行的语义差异行数）：
`character.h` 923、`item.h` 614、`map.h` 590、`avatar.h` 213、`uistate.h` 135。

### C.5 i18n 合并

- [ ] 确认 CCB 的翻译平台（源码树 `lang/po` 是空目录，只有一个 README）。
- [ ] 导出我们的 759 条 `msgid`（758 条已译），其中 **217 条**在 CCB 或 0.I 的 mo 里已有译法，
      可对齐术语而不是重译。
- [ ] 复核下列术语分歧，决定统一到哪一侧（括号内为 0.I / CCB / 我们）：

| msgid | 0.I | CCB | 我们 |
|---|---|---|---|
| `Outer` | 外 | 外套 | 外层 |
| `Normal` | 普通 | 普通 | 常规 |
| `Head` | 头部 | 头部 | 头 |
| `north` 及其余七个方位 | 北方 / 东北方 | 北侧 / 东北 | 北方 |
| `Broken` | 损坏 | 杆体断裂 | 损坏 |

`Broken` 这一行说明 CCB 的译法带武器耐久上下文，直接复用会串味；
合并时要看 `msgctxt`，不能只对 `msgid`。

### C.6 前置确认（需要 CCB 侧回答）

- [ ] 我们给 `cata_imgui` 打的 `manual_window` / `disable_uis_below` 补丁是否能被接受。
      用户已说明：UI 无人处理，只要补丁没有性能问题、不引入新 bug、遵守开发规范，
      上游会接受。落地时要准备：补丁说明、为什么需要（拖动/缩放的窗口矩形）、
      以及不启用时零影响的证据。
- [ ] 我们 758 条新 UI 文案进哪个翻译流程。
- [ ] CCB 是否已有统一的 ImGui 光标处理。如果有，§2.3 第一行直接删除而不是改写。

### C.7 验收

- [ ] 0.I 侧：迁移改动落地后，现有页面（背包/人物/制作/建造/任务/帮助/派系/设置）
      无回归；`tools/ui_hub/test_ui.py` 通过。
- [ ] CCB 侧：探针页面编译通过并能在游戏内打开；F9 与 HUD 不崩。
- [ ] 两侧：帧时间对比，确认没有把 CCB 的渲染层拖慢。


## D. 事实归属

| 内容 | 权威位置 |
|---|---|
| 主线与 CCB 的定位 | `docs/15` §2；`archive/14-迁移CCB评估.md` §9 |
| 0.I 开发纪律 / 引擎坑 | `docs/24` |
| 交付后可选 PR | 需用户明确要求，否则不做 |

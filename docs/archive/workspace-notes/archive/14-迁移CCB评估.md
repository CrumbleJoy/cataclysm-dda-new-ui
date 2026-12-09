# 是否把开发基线迁到 CCB（评估）

> 状态：**历史评估（2026-11-18）**。§1–§7 保留当时的查证过程；§8.1 / §8.3 的
> "CCB 唯一开发基线"结论**已撤回**，§8.2 的开关与补丁分析仍有效。**§9 的基线结论仍有效**
> （交付在 0.I，CCB 是交付之后的支线），阶段表以 §9.3 为准。
> 背包页规格已由 [`docs/20`](../20-背包页设计规格.md) 取代（旧三栏设计
> docs/13 已归档，源码研究见 docs/21）；本文只记录查证事实与判断依据，不代替设计定稿。

## 1. 触发

背包页的设计越谈越大（三栏、双投影、拖拽、双模式、执行模型、装备区），
已经不是"在旧界面上加个浮层"的量级。用户提出：既然最终要迁到 CCB，
在 0.I 上继续做可能是在给一个不存在的目标写代码。

## 2. 查证到的事实

### 2.1 两个基线不是同一个东西

| | 本项目现状 | CCB |
|---|---|---|
| 上游 | CDDA **0.I 稳定版** `79ff3527` | `cdda/master` **`221c786e7d`** |
| 图形层 | **SDL2** | **SDL3**（`ImGui_ImplSDL3` + `SDLRenderer3`） |
| 语言标准 | 我们用的是 g++16，未强制 | 仓库明确 C++20 |
| 构建 | Makefile（我们自己的脚本） | CMake + Make 两套，文档有独立构建章节 |
| 平台 | 桌面 | 桌面 + **Android**（`android_hud` / `android_imgui_touch` / `android_native_ui`） |

**这意味着迁过去不是"换个目录"，是换图形后端 + 换构建入口。**
好消息是 `221c786e7d` 大概率比 0.I 更新（CCB 仓库 2026-11 仍活跃），
所以方向是向前，不是回退。

### 2.2 CCB 已有的 UI 设施比 0.I 多

从 `src/` 目录看到的、0.I 里没有或更弱的东西：

| 文件 | 作用 | 对我们的意义 |
|---|---|---|
| `adaptive_imgui_dialog.cpp` | ImGui 对话框自适应尺寸 | 我们的 `?` 帮助页、确认框可直接复用 |
| `bodygraph.cpp` | 身体图 | 第 1 栏如果哪天要画人形，已有底子 |
| `armor_layers.cpp` | 装备层界面 | 层显示已有实现可参考 |
| `advanced_inv_pagination.cpp` | 高级物品管理**分页**（CCB 独有） | **说明已经有人在动物品界面**，可能撞车 |
| `android_imgui_touch.cpp` / `android_hud.cpp` / `android_ui_mode.h` | 触摸与移动端 UI | 我们的拖拽设计正好对口，但也要考虑触摸 |
| `cata_imgui.cpp` 内的 `scoped_interaction_suppression`、`handle_vertical_swipe`、样式文件加载、TUI+SDL3 双后端 | 输入抑制、手势、主题 | 我们的"一个事件一个主人"规则可以用现成的抑制器，不必自己造 |

### 2.3 我们的补丁锚点在 CCB 里还在（逐条核对）

这是决定迁移成本的关键。已核对：

| 锚点 | 位置 | CCB 中 |
|---|---|---|
| `window_adaptor = std::make_unique<ui_adaptor>();` | `cata_imgui.cpp` | **仍在** |
| `imclient->end_frame();` + `imgui_frame_started = false;` | `ui_manager.cpp` | **仍在** |
| `continue; // Ignore mouse movement.` | `input_context.cpp` | **仍在**（且同样没有回调） |
| `ui_adaptor( ui_adaptor::disable_uis_below )` tag 构造 | `ui_manager.cpp/h` | **仍在** |
| `sdltiles.cpp` 的事件循环 | — | **未核对**（SDL3 下文件可能改名或改结构） |

所以最脆的两个改动（`disable_uis_below`、`on_mouse_move` 回调）都是"照抄过去就能用"，
不是重写。

### 2.4 CCB 的开发规范和我们现在的工作方式冲突明显

读了 `ccb-dev-rules` 的 `SKILL.md`，其中与本项目现状直接冲突的硬约束：

| CCB 要求 | 我们现在 |
|---|---|
| 代码、注释、提交、仓库内文档**一律英文** | 源码注释、docs、commit 全中文 |
| **极度克制**注释，只在非写不可时写 | `ui_shell*` 里每段都有解释性长注释 |
| 文档**不得记录 AI 历史修改**（`docs/05` 那种流水账、`logs/` 逐批记录） | 正是我们现在的做法 |
| **不得自行推送**（每次 push 触发完整 CI，会挤占资源） | 我们每轮改完就 commit + push |
| 不得编辑 vendored 第三方代码 | 我们改的是 `cata_imgui.cpp`（仓内代码，不违规）；但 `.dev/third-party` 需回避 |
| 改公共接口要同步声明/契约 | 我们目前只做 UI 层，暂不涉及 |

**这一条最容易被低估**：迁过去不只是搬代码，还要改写作习惯。
我们现在的"中文长注释 + 逐批日志 + 频繁 push"，在 CCB 里是明确不允许的。

### 2.5 不迁的代价

- 每多写一行 UI 代码，迁移成本线性增加
- 0.I 的 ImGui 比 CCB 旧（CCB 用 1.91/1.92 的 `PushFont(font,size)` 两参数 API），
  我们为旧 API 写的代码到 CCB 要再改一遍
- 0.I 是稳定版快照，拿不到上游修复

### 2.6 不受影响的部分

mod 汉化 / 整合包那条线是**数据层**，与 UI 基线无关。
迁 CCB 不影响它，但整合包本身要在 CCB 上另做一次适配（CCB 有额外 modding API，
独有 mod 工程可能无法回上游）。

## 3. 三种走法

| | A. 迁到 CCB，自用 | B. 迁到 CCB，按仓库规范做 | C. 继续 0.I，之后再搬 |
|---|---|---|---|
| 环境重搭 | 要（SDL3） | 要 | 不要 |
| 代码搬家 | 4 文件 + 修编译错误 | 同左 + 注释/命名按规范重写 | 每次改动累积 |
| 规范成本 | 低 | **高**（英文、少注释、不频繁 push） | 无 |
| 后续同步 | 自己 rebase | 可提 PR、并入上游 | 越拖越贵 |
| 风险 | 自用分支长期偏离 | 要过 review，节奏受外部影响 | 白做 |

## 4. 初步判断（未定）

倾向 **A 起步**：先在 CCB 上把东西跑起来，验证"搬家成本"到底多少；
"符合仓库规范"作为第二阶段目标，而不是一开始就卡住。

理由：
1. 现在最大的风险是"设计定了却要重写一遍"，而不是"代码风格不合规"
2. 环境重搭（SDL3）是一次性成本，早做早受益
3. 规范改造主要是注释语言与 push 频率，可以随写随改，不阻塞功能

## 5. 三个缺口的答复

上一版列了三条待补信息，现在都有答案：

| 缺口 | 答复 |
|---|---|
| CCB 相对 0.I 新多少、接口变了没有 | 用实测回答，见 §6：**只有 14 条机械错误** |
| 目标是自用还是贡献 | 自用。写作规范不重要（只 push 自己的 git）；将来要提 PR，也在终版一次性改造，不会把中间版本递上去 |
| CCB 是否已在做背包 UI | 没有。`advanced_inv_pagination.cpp` 只是分页计算，`advanced_inv` 用 ImGui 画的只是按键提示条，不是界面重制 |

## 6. 空手移植实测（2026-11-18 完成）

### 6.1 环境

| 项 | 情况 |
|---|---|
| 源码 | `CrimsonCrossBunker/Cataclysm-Cleanwater-Bomb` master 快照（`codeload` tar.gz，76 MB / 解压 268 MB / 672 个 `.cpp`） |
| 工具链 | 复用现有 `.dev/msys64`（g++ 16.2.0），**没有重建** |
| 需要新装的包 | `mingw-w64-x86_64-sdl3-ttf`、`-sdl3-image`、`-sdl3-mixer`、`-glslang` |
| 已有的 | `mingw-w64-x86_64-sdl3` **3.4.20**（CCB 要求 ≥ 3.4.0，正好够） |
| 构建方式 | Makefile（`MSYS2=1 TILES=1 SOUND=1 RELEASE=1 LOCALIZE=0 ...`），参数与 0.I 那套几乎一致 |

三个环境坑，都是一次性的：

1. CCB 的 tiles 构建要 **glslangValidator** 编 shader（`data/shaders/*.glsl` → spv）。
   没有它会在 `build-spv.stamp` 失败，报错信息里写明了要装什么。
2. 标准库是 **C++17**（0.I 也是），不是 C++20。用了 PCH（`-include pch/main-pch.hpp`）。
3. 默认会编 **Rust 写的 coop-runtime**（联机运行时），要 `cargo`。单机构建加
   `RUST_COOP=0`（`build-scripts/coop.mk` 自己的注释就这么写），否则报
   `FileNotFoundError: [WinError 2]`。本机没装 Rust，我们不需要联机。

另外 `ccache` 在这台机器上 fork 偶发失败（0.I 时也遇到过），`-j12` 会挂，
降到 `-j6` 重跑即可，不是 CCB 的问题。

**可复制的完整构建命令**（MSYS2 / mingw64，工作区根）：

```bash
MSYSTEM=MINGW64 .dev/msys64/usr/bin/bash -lc \
  "cd .dev/ccb-master && make -j6 RUST_COOP=0 MSYS2=1 TILES=1 SOUND=1 RELEASE=1 \
   LOCALIZE=0 BACKTRACE=0 ASTYLE=0 LINTJSON=0 RUNTESTS=0 CCACHE=1 \
   WARNINGS='-Wall -Wextra -Wno-error' VERSION='ccb-master' \
   LD='g++ -fuse-ld=lld' cataclysm-tiles.exe"
```

改过 `src/*.h` 之后先执行
`find .dev/ccb-master/objwin-lua/tiles -name '*.o' -delete`（原因见 §6.5）。

### 6.2 编译结果：14 条错误

把 `ui_hub.*` / `ui_shell.*` / `ui_shell_inv.cpp` 原样拷进 `src/`，各编一次：

| 文件 | 行数 | 错误数 | 性质 |
|---|---|---|---|
| `ui_hub.cpp` | 260 | **0** | 直接通过 |
| `ui_shell_inv.cpp` | 766 | **1** | 缺我们自己的 `input_context::on_mouse_move`（补丁还没打） |
| `ui_shell.cpp` | 229 | **13** | 全是 SDL3 / ImGui 1.92 的重命名 |

13 条按原因归类，只有四类：

| 类别 | 0.I 写法 | CCB 写法 | 条数 |
|---|---|---|---|
| 事件常量 | `SDL_KEYDOWN` / `SDL_KEYUP` / `SDL_MOUSEBUTTONDOWN` | `SDL_EVENT_KEY_DOWN` / `_KEY_UP` / `_MOUSE_BUTTON_DOWN` | 4 |
| 键盘事件成员 | `ev.key.state`、`ev.key.keysym.sym`、`SDL_PRESSED` | `ev.key.down`、`ev.key.key`、`ev.key.scancode` | 5 |
| 头文件 | `#include <SDL_events.h>` | `#include "sdl_wrappers.h"`（CCB 的统一入口，转 `<SDL3/SDL.h>`） | 1 |
| ImGui 1.92 | `font->FontSize` | `ImGui::GetFontSize()` / `font->LegacySize` | 3 |

**这 14 条全部改完后，三个 `.o` 都生成了。** 也就是说 `item`、`item_location`、
`item_pocket`、`inventory`、`Character`、`avatar_action`、`cataimgui::window` 这些
我们重度依赖的接口，**一个都没变**。

### 6.3 CCB 已经替我们做掉的事（重要）

这是本次评估最有价值的发现：我们在 0.I 上花了几天解决的输入问题，CCB 已经做完了。

| 我们的实现 | CCB 现成的 | 结论 |
|---|---|---|
| `ui_shell::wants_keyboard()`（`io.WantTextInput`） | `cataimgui::client::want_text_input()` + `sdltiles.cpp` 里的 `imgui_owns_text_event` | **删掉我们的**。它更完整：含 `KEYUP`/`TEXTEDITING`，且对 Enter/Esc 有"提交/取消仍要转发给游戏"的例外 |
| `ui_shell::on_event()` 里手算 `DisplaySize.x / WindowWidth` 缩放 | `convert_event_to_display_buffer_coords()`，喂给 ImGui 的已是 display 坐标 | **改写我们的**。再乘一次就是双重换算 |
| `parse_spans()` + 逐段 `TextColored`（60 行） | `cataimgui::draw_colored_text()` | **删掉我们的**，直接用现成的 |
| 手写 `ImGui::InputTextWithHint` + 手动聚焦 | `cataimgui::window::draw_filter()` | 可换，风格更统一（`FILTER` / `RESET_FILTER` / `TEXT.CONFIRM` 动作它都处理了） |
| 确认弹窗（将来） | `adaptive_imgui_dialog::confirm/message/select` | 直接用 |
| 交互抑制（将来） | `scoped_interaction_suppression` | 直接用 |

### 6.4 我们仍然需要的上游补丁：4 个

逐条核对后的结论（行号是本次快照的）：

| 补丁 | CCB 里的现状 | 还需要吗 |
|---|---|---|
| `ui_adaptor::disable_uis_below` | `cata_imgui.cpp:1092` 仍是 `make_unique<ui_adaptor>()`（裸构造） | **需要**。这是我们"绘制 0.1 ms"的来源 |
| `input_context::on_mouse_move` | `input_context.cpp:607` 仍是裸 `continue` | **需要**。本次已打，`ui_shell_inv` 因此编译通过 |
| `ui_shell::draw()`（`ui_manager.cpp` end_frame 前） | `ui_manager.cpp:553` 结构相同 | 需要，位置照旧 |
| 事件层拦截点击 / 回地图收条 | `sdltiles.cpp:6918` 事件循环；`game.cpp` 的 `draw_ter` | 需要，但**挂点行号全变了**（sdltiles 从 2660 涨到 6918） |

### 6.5 构建坑（血泪）：改公共头必须全量重编

打完全部挂点后，exe 能编译链接，但**启动就段错误**。gdb 栈：

```
input_context::register_action(string const&, translation const&)
input_context::register_action(string const&)
query_popup_impl::fold_query / main
canonicalize_mod_list -> mod_manager -> game::game() -> main
```

原因是 CCB（准确说是这套 Makefile + PCH + ccache 组合）的 `.d` 文件
**不记录项目头**：

```
$ cat objwin-lua/tiles/game.d
game.o: src/game.cpp pch/main-pch.hpp src/sdl_wrappers.h
```

`game.cpp` 明明 include 了几十个项目头，`.d` 里一个都没有。于是我们给
`input_context.h` 加了一个实例成员后，make 只重编了直接改动的 `.cpp`，
另外 **83 个 include 它的 `.cpp` 仍用旧的类布局** —— 新代码按大对象写成员、
旧代码按小对象读，启动期第一个 `input_context` 就崩在 `register_action`。

窗口渲染器换 direct3d11 / software 都照样崩，正好说明不是 Vulkan 问题。

**两条修法，都要做**：

1. 把 `on_mouse_move` 改成 **`static` 成员**（`std::function<void()>
   input_context::on_mouse_move;` 定义在 `.cpp`）。静态成员不占实例空间，
   以后再改也不会产生布局不一致。语义上全局共享对我们够用：模态面板打开时
   才设置回调，同一时刻只有一个 `input_context` 在顶层循环。
2. **改过任何 `src/*.h` 之后，删掉全部 `.o` 重编一次**：

   ```bash
   find objwin-lua/tiles -name '*.o' -delete
   ```

   PCH 只有系统头（`pch/main-pch.hpp` 95 行，无项目头），可以保留。

`patch_ccb.py` 现在每次执行完都会打印这条警告。这条规则同样适用于以后任何
UI 改动 —— 它是构建系统的坑，不是我们代码的坑。

### 6.6 结论

**迁移成本远低于上一版的估计：不是"重写"，是"改名 + 删掉重复实现"。**

具体量级：

- 代码改动：**14 行级别**的机械替换 + 1 个上游补丁 + 4 个挂点重新定位
- 环境：一次 `pacman -S` 四个包，工具链没重建
- 收益：`draw_colored_text`、`draw_filter`、`adaptive_imgui_dialog`、输入归属、坐标转换全部白拿

### 6.7 端到端验证结果

| 检查 | 结果 |
|---|---|
| CCB 本体全量编译 + 链接（747 个 `.o`） | **通过**，0 error，98 MB exe |
| 打完全部补丁后增量编译 + 链接 | **通过**，0 error |
| 首次启动 | SIGSEGV（§6.5 的 ABI 坑，已修） |
| 全量重编后启动 | **`timeout 25` 跑满（退出码 124），无崩溃，日志 0 ERROR** |
| F8 键位 | 已写入，全表检查无冲突 |

也就是说 **阶段 1、2 都已完成**：CCB 能在现有工具链上完整构建，我们的
5 个文件 + 8 处挂点 + F8 入口已接进去并稳定运行。剩下的只有人工按一次
F8 看面板观感（本机不能模拟按键）。

**结论：迁移已经不是"要不要"的问题，代码层面已经落地。**

## 7. 走法建议（实测后）

> **本节已由 §9 撤回**（2026-11-18 晚）：交付基线回到 0.I 整合包，CCB 降为支线。
> 下表与「直接以 CCB 为主基线」只保留作当时的判断过程，**不要照它执行**；
> 现行阶段表见 §9.3，当前进度见 `docs/15-当前状态与接手指南.md`。

仍建议 **A 起步**，但含义变了：不是"先凑合跑起来"，而是**直接以 CCB 为主基线**，
把 0.I 当作"设计验证场"。

| 阶段 | 状态 |
|---|---|
| 1 CCB 完整构建 | ✅ 已通过（98 MB exe，0 error） |
| 2 补丁 + 挂点 + F8 入口 | ✅ 已落地并稳定启动（待人工按 F8 看观感） |
| 3 按 `docs/13` 讨论稿做背包页 | ~~下一步，直接在 CCB 上做~~ → **已撤回**；后改为在 0.I 上实现旧三栏设计（docs/13，现已被 docs/20 取代），见 §9.3 / `docs/15` |
| 4 整合包适配 | 等 UI 主体完成（用户已定） |
| 5 终版按 CCB 规范改造 / PR | 最后一次性做，不会递中间版本 |

注意阶段 3 开始时，先把 0.I 上那套重复实现删掉而不是照搬：
`parse_spans()` → `cataimgui::draw_colored_text()`、手写过滤框 →
`window::draw_filter()`、`wants_keyboard()` → CCB 既有的 `imgui_owns_text_event`。

0.I 那边不再继续加功能，只保留"设计已验证过"的结论。  <!-- 已撤回：0.I 才是交付基线 -->

## 8. PR 目标确定后的架构约束（2026-11-18 晚）

用户确认最终要向 **CCB 官方仓库**（`CrimsonCrossBunker/Cataclysm-Cleanwater-Bomb`）提 PR。
同时修正了"能玩"的定义：**没有新 UI 就不算能玩** —— 老 UI 的交互逻辑使游玩乐趣降到不值得玩的程度；
CCB 官方构建进游戏正常，后续游玩中是否有 bug 未知。于是内容层风险降级、
UI 层成为"能玩"的唯一关键路径，0.I 作为"游玩基线"的价值消失。

### 8.1 基底与阶段（**已撤回**，见 §9）

> 同日晚些时候已撤回本节结论：**PR 目标不等于开发基线**，交付必须落在内容稳定的
> 0.I 整合包上。保留原文只为记录判断链；以下 §8.2 的技术分析不受影响。

- **CCB 为唯一开发基线，取消"0.I 开发 → 迁移 CCB"阶段**。0.I 只保留设计验证结论。
- 理由：① 反向迁移要把 CCB 现成设施重新写回 0.I（`draw_colored_text` / `draw_filter` /
  `imgui_owns_text_event` / 坐标换算 / `adaptive_imgui_dialog`，外加 SDL2 与旧 ImGui API 反向适配）；
  ② PR 要求代码直接落在目标仓库的 API、规范、CI 上；③ 加了开关之后，迁移成本不再是 14 行，
  而是两套挂点 + 两套选项注册 + 两套规范。终点即交付，不设中间态。
- 迭代速度不吃亏：CCB 改 `.cpp` 是增量，只有改 `src/*.h` 才需删 `.o` 全量重编（§6.5）。
  UI 开发期可用 `CATA_ENABLE_LUA_PLATFORM=0`（`Makefile:176`）剔掉 61 个 `lua_platform_*.cpp`
  当编译快车道，但换的是另一套 obj 目录，且最终验收仍要 `=1`。
- **源码规范从现在起生效**：新增源码按 `ccb-dev-rules` 写英文、注释克制；
  此前"终版再一次性改造规范"的约定作废。现有 5 个文件共 1,392 行、其中 **143 行含中文注释**
  （`ui_shell_inv.cpp` 91、`ui_hub.cpp` 35、`ui_shell.cpp` 15、两个 `.h` 各 1），终版前仍需清理。
  `docs/` 与 `logs/` 是工作区文档，不进 PR，不用改。

### 8.2 新 UI 必须做成设置页可选开关

用户要求：在某个设置页面切换，以提高兼容性。**开关只作用于入口层**；页面内部的键位、鼠标、
拖拽、双模式仍按当时背包页设计（docs/13，现由 docs/20 取代）的新逻辑，不受"照旧"约束。但"清空旧键位 / 删旧 UI"正式不可行：
旧界面既要供原版路径使用，也被 Lua 调用（`uilist` / `popup` / `query_yn` /
`game_menus::inv::pickup`、`titled_filter_menu`、`string_input_popup_imgui`，见下）。

CCB 已有现成写法可照抄：`options.cpp` 的 `RENDER3D_EXPERIMENTAL`（实验性 bool、默认 false、
`COPT_CURSES_HIDE`）、`setPrerequisite()`、`game::on_options_changed()`，以及 ImGui 版设置页
`options_imgui_page`。建议一个总开关（如 `USE_MODERN_UI_SHELL`，默认 false），实时读
`get_option<bool>`，不写存档、不改变存档格式。

8 处挂点在开关关闭时的要求：

| 挂点 | 开关关闭时 |
|---|---|
| `ui_manager.cpp` 标签条 `ui_shell::draw()` | 不画 |
| `sdltiles.cpp` 事件层 `ui_shell::on_event()` | 不吞点击 |
| `game.cpp` `ui_shell::on_map_drawn()` | 不收条 |
| `game.cpp` 注册 `UI_SHELL_INV` | 不注册（或注册但默认键位留空，不抢占 F8） |
| `handle_action.cpp` 字符串动作拦截 | 不拦截 |
| `data/raw/keybindings.json` | 动作条目可留，默认绑定为空 |
| `input_context.h/.cpp` 的 `on_mouse_move` | 静态回调默认为空 = no-op，可无条件保留，PR 阻力最小 |
| **`cata_imgui.cpp` 的 `disable_uis_below`** | **必须改造，见下** |

**必须先解决的一项**：`cata_imgui.cpp:1092` 的 `disable_uis_below` 是**全局行为改动**，
作用于所有 `cataimgui::window` 派生类（含 Lua 的 `platform_canvas_window`）。只要它无条件存在，
"关掉开关 = 原版行为"就不成立，PR 的兼容性目标直接破功。查证：该构造设的是
`disabling_uis_below = true`（`ui_manager.cpp:50`）；CCB 的 `set_redraw_underlay()` 改的是
`redraw_uis_below`（`cata_imgui.cpp:1160`），**不是同一件事**，不能拿来替换（0.I 连这个 API 都没有）。
拟定做法：给 `cataimgui::window` 加一个**默认 false 的可选构造标志**，只在我们自己的窗口传 true ——
默认行为逐字节不变，我们的窗口仍拿到"绘制 0.1 ms"的收益。此项须在写背包页之前定案。

**回退验收清单（PR 兼容性）**：开关关闭时，原版所有界面、键位、输入路径逐项一致；
存档不写 UI 状态（当前实现天然满足）；curses 构建不编这些代码（`#if defined( TILES )`）。

### 8.3 修订后的阶段表（**已由 §9.3 取代**）

| 阶段 | 状态 |
|---|---|
| 1 CCB 完整构建 | ✅ 已通过（98 MB exe，0 error） |
| 2 补丁 + 挂点 + F8 入口 | ✅ 已落地并稳定启动（待人工按 F8 看观感） |
| 3 **开关架构 + 全局补丁改造** | **下一步**，先于背包页；决定 PR 成败 |
| 4 按当时背包页设计（docs/13，已归档）做背包页（CCB 单端） | 待 3 |
| 5 CCB 内容可玩性验证（最小 mod 集） | 与 3/4 并行，独立工作面 |
| 6 整合包适配 / 游玩基线切换 | 待内容层收敛，**不再绑死"UI 主体做完"** |
| 7 终版规范清理 + PR | 最后一次性做 |

## 9. 修正：交付基线回到 0.I 整合包（2026-11-18 晚，同日）

用户指出 §8 的结论"完全没意义"：只做 CCB，等于要在 **CCB 本身频繁更新、内置或 CDDA 热门 mod
没有完全支持、制作组开发时间不明** 的版本上游戏，还要替大型 mod 逐个做兼容；
"玩游戏又不是只看 UI"，内容上的问题会变成"玩一段时间、做一段时间"的无底洞。
这个质疑成立，§8.1 / §8.3 撤回。

### 9.1 把三件事拆开

| | 内容 / 游玩 | UI 代码 | PR |
|---|---|---|---|
| §8 的错误合并 | CCB | CCB | CCB |
| 修正后 | **0.I 整合包** | **0.I 主开发**，平台无关，定期同步 CCB | 支线，终版之后、可选 |

"能玩"需要两件事同时成立：**内容完整稳定** + **新 UI**。
0.I 有前者、缺后者；CCB 两者都缺。补一件（UI）显然比补两件
（UI + 113 个 mod 适配 + 内容层 bug）便宜得多。PR 是"开发完成时"的条件句约束，
不是当下的交付目标，不该拿来反推开发基线。

### 9.2 实测依据

- 我们的 UI 源码（`tools/ui_hub/` 5 文件）对 `mod_manager` / `DynamicDataLoader` /
  `worldfactory` / JSON / 存档写入的引用数为 **0**：只调 `item` / `item_location` /
  `Character` / `avatar_action`。所以把 UI 落到 0.I **不引入任何 mod 兼容工作**；
  用户担心的"给大型 mod 全部做兼容"只发生在"把整合包搬到 CCB"那条路上，
  而那条路现已移出关键路径，可无限期推迟或不做。
- 0.I 整合包是钉死 commit `79ff3527` 的稳定快照，113 个可玩 mod + 汉化 + 贴图已跑通；
  内容层是既定事实，不需要边玩边修。CCB 的内容层 bug 属于另一条线，不进入关键路径。
- CCB 侧我们用的也是固定快照（`.dev/ccb-master`，非持续更新的工作树），"上游频繁更新"
  本来就不直接冲击构建；真正的问题是内容与 mod 生态。
- 双端成本低且已实测：5 个文件里 **4 个逐字节相同**，仅 `ui_shell.cpp` 30 行差异；
  `tools/ccb_migrate/patch_ccb.py` 幂等。故"0.I 主开发 + 定期同步 CCB"
  ≈ 每次改动后跑一次脚本 + 一次 CCB 增量编译，**不是同时制作两端**。
- 0.I 的选项机制齐备：`get_option<bool>`、`add( ..., false )`、`setPrerequisite()`、
  `COPT_CURSES_HIDE`（`options.cpp:669`）。差别只是没有 CCB 的 `options_imgui_page`
  （ImGui 版设置页），开关会出现在旧式设置页里，不影响功能。

### 9.3 修订后的阶段表（取代 §8.3）

| 阶段 | 状态 |
|---|---|
| 1 CCB 完整构建 / 挂点 / F8 | ✅ 已完成，作为支线保留 |
| 2 **开关架构 + 全局补丁改造，落在 0.I** | ✅ **已完成**（2026-11-18 晚；编译 272 s / 0 error，开关两条路径启动冒烟 0 ERROR，详见 §9.5） |
| 3 按 `docs/13` 做背包页（0.I 主开发，旧三栏） | ✅ 已实现并验收（第四批 `53656fd`，后续修复 `e476469` / `f907f5f`）；2026-11-20 起该规格由 docs/20 取代，按 docs/20 阶段表重做，见 `docs/15` |
| 4 定期把平台无关部分同步到 CCB（幂等脚本） | 随 2/3 顺带，不阻塞游玩 |
| 5 可选：CCB 内容可玩性验证 / 整合包适配 | **无限期推迟**，不再是交付前提 |
| 6 可选：终版规范清理 + PR 到 CCB | 交付之后，一次性支线工作 |

### 9.4 保留的约束

- **新 UI 做成设置页可选开关**、默认关闭，不改原版 UI 主体、不动旧键位、不动数据层
  —— 用户明确认同"UI 大部分情况不改是对的"，这也是 PR 兼容性的前提。
- `disable_uis_below` 全局补丁必须先改成默认 false 的单窗口标志（§8.2 的分析仍有效）。
- "按 ccb-dev-rules 写英文"降级为**仅 CCB 支线源码**的要求；0.I 主线沿用现有习惯
  （用户此前明确"写作规范最没所谓，只 push 自己的 git，终版再按规范改造"）。

### 9.5 阶段 2 实现要点（2026-11-18 晚，已完成）

| 项 | 落地方式 |
|---|---|
| 总开关 | `options.cpp` 加 `USE_MODERN_UI_SHELL`（interface 页、默认 false、`COPT_CURSES_HIDE`）；`ui_shell::enabled()` 统一读 `get_option<bool>` |
| 入口早退 | `note_page` / `on_map_drawn` / `draw` / `on_event` / `wants_keyboard` / `open_inventory` 六处 |
| 动作注册与拦截 | `game.cpp` 与 `handle_action.cpp` 按 `ui_shell::enabled()` 决定是否注册 / 拦截 `UI_SHELL_INV`；原 marker 不变，`patch_src.py` 保持幂等 |
| 单窗口标志 | `cata_imgui::window` 加第三参数 `bool disable_uis_below = false`；`window_impl` 按标志在 `ui_adaptor( disable_uis_below{} )` 与裸构造间选择；仅 `inventory_panel` 传 true |
| 可重放性 | 新增 `patch_underlay()`，兼容"全新树（裸构造）"与"已打过旧全局补丁的树"；`INCLUDE_FOR` 支持 `None`（不给 `options.cpp` / `cata_imgui.*` 插 `ui_hub.h`） |

验证：`JOBS=12 bash tools/dev_build.sh --test` → 272 s / 0 error / 36 MB exe。
开关关闭 `timeout 25` 跑满、0 ERROR、`ui_shell:` 日志 0、选项落盘 `"false"`；
临时置 true 后 `timeout 12` 跑满、0 ERROR、无新崩溃，随后改回 false。
**未验证**：面板观感与实际交互（本机不能模拟按键，需人工）。入口后来改为 `i`，
F8 保留为预览动作；统一验收清单见 `docs/15` §5。

CCB 支线故意不同步 `ui_shell_inv.cpp` 那 1 行窗口构造差异，`patch_ccb.py` 的
docstring 已注明将来同步时要做适配（`ui_shell::enabled()` + 同样的第三参数或保留全局补丁）。

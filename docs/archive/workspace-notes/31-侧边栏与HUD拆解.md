# 侧边栏与 HUD 拆解

> 本文合并原 `docs/31`、`32`、`33`、`34`、`38` 五份侧边栏/HUD 文档（2026-12-08）。
> **范围**：原版侧栏机制盘点、模块拆分口径、小地图、HUD 探针审查、模块总表与布局。
> 当前进度与手测状态看 [`docs/15`](15-当前状态与接手指南.md)；
> 跨页契约看 [`docs/24`](24-新版UI-跨页契约与开发纪律.md)；操作层 why 看
> [`docs/46-操作层设计依据.md`](46-操作层设计依据.md)。
> **透镜键已定为 `Tab`**（2026-12-02），原文中的 `Tab` 透镜均已在本合并版更正。

## 章节导航

| 章 | 内容 | 原文档 |
|---|---|---|
| §A | 侧边栏盘点：原版机制、当前面板、问题清单、拆分原则 | 31-侧边栏-盘点与拆分 |
| §B | 模块清单：候选模块、合并/拆分压力、模块数量口径 | 32-侧边栏模块清单与拆分评估 |
| §C | 小地图模块：内容分层、布局、环境合并、设置项 | 33-小地图模块-设计方案 |
| §D | HUD 探针审查：输入根因、回归时间线、修复清单与验收 | 34-HUD探针-代码审查与修复方案 |
| §E | 模块总表：模块与落点、透镜键、各模块规格、编辑页、外观约定 | 38-模块总表与布局 |

---

## A. 侧边栏盘点：原版机制、当前面板、问题清单、拆分原则

### A.1 结论先行

原版侧边栏是一列**固定宽度、按 JSON 顺序从上往下摆的终端面板**。面板可以开关和换顺序，
但不能独立定宽、不能左右分栏、不能重叠，也没有真正的“日志层”或“小地图层”。

当前 testrun 配置为 `legacy_compact_sidebar`（宽 36 列），截图内容与该配置的
身体、声音、属性、疲惫、时间、罗盘组一致；实际效果是：

- 身体、声音、属性、疲惫、时间、需求、载具、罗盘占上方；
- `Log` 是高度为“剩余全部”的特殊面板，吃掉下方空间；
- `Map` 排在 `Log` 之后，按源码顺序与高度规则分不到高度，当前布局下实际不可见；
- 设置界面本身也是键盘驱动的模式窗口（开关、排序、换布局），没有鼠标拖动、没有逐面板宽度。

因此新设计不能继续在 `window_panel` 上加字段，而应先把信息拆成四层：

| 层 | 放什么 | 是否随地形常驻 | 是否可配置 |
|---|---|---|---|
| **HUD 层** | 身体与部位、需求、耐力、姿势、武器、罗盘、资源 | 是 | 位置/显隐/紧凑度 |
| **侧边栈** | 环境、载具、护甲、活动、阵营、详细列表等次级信息 | 是，可收起 | 左右独立、逐面板宽高、可重叠 |
| **日志层** | 消息、使用物品的结果 | 是，顶部独立 | 高度、行数、滚动 |
| **全屏页** | 地图、背包、制作等 | 否 | 页面自己负责右栏或整屏 |

其中日志必须是**独立顶层**，不是侧边栏的一个面板；否则背包内使用物品时仍看不到完整结果。
小地图和大地图不占侧边栈，前者是可选的 HUD 覆盖层，后者是全屏页。

当前采用方向一“模块宿主 + 兼容层”：放弃纯键盘兼容，只保留旧侧边栏开关；HUD 与模块可
自由拖动、允许重叠，受屏幕边界约束；提供回退默认布局；小地图常驻右上并吸收罗盘/威胁；
身体默认白模、数字条目可切换；mod 侧以 widget JSON 通用渲染和文本降级保证功能不丢。
HUD 外观、小地图四角与透镜、日志显示、`F9` 的勾选/模块拖动/缩放/重置布局均已手测通过，
点击不再穿透游戏；实现走同帧 HUD + 事件闸门 + 地形底板 + 编辑态自驱重绘，
根因与方案见 [docs/31](31-侧边栏与HUD拆解.md)。当前模块表与小地图实现见
[docs/15](15-当前状态与接手指南.md) §2 与 [docs/31](31-侧边栏与HUD拆解.md) §8；
后续按 [docs/31](31-侧边栏与HUD拆解.md) 加模块，具体布局由手测定。

### A.2 原版机制

#### A.2.1 数据模型：widget 与 sidebar

侧边栏内容全部由 `data/json/ui/*.json` 的 `type: "widget"` 定义，`widget` 可以嵌套成
`layout`，最后被一个 `style: "sidebar"` 的 widget 串起来。

- `widget` 的核心字段：`style`（`number` / `graph` / `text` / `layout` / `sidebar`）、
  `var`（`widget_var`）、`label`、`width`、`height`、`arrange`（`rows` / `columns`）、
  `widgets`、`flags`、`colors`、`symbols`、`clauses`。
- `widget_var` 是取数枚举，见 `src/widget.h:31-104`，覆盖生命、部位、需求、属性、移动、
  声音、武器、武术、罗盘、环境、时间、载具、能量、魔力、辐射、日志用文本等。
- `layout` 用 `rows` 时高度是子项高度之和；`columns` 时只占一行。见
  `src/widget.cpp:92-102,1097-1128`。
- 面板的默认开关来自 widget 的 `W_DISABLED_BY_DEFAULT`；`W_DISABLED_WHEN_EMPTY` 让空内容
  在绘制时退还高度；`W_DYNAMIC_HEIGHT` 允许行布局按实际行数改高度。见
  `src/widget.cpp:1014-1095`。
- `style: "sidebar"` 只提供宽度、分隔符、内边距和子 widget 列表，本身不直接画。见
  `data/json/ui/sidebar.json:2-38`。

#### A.2.2 panel_manager：只有一列

`src/panels.h:62-159`、`src/panels.cpp:373-585`：

- `panel_manager::init()` 为每个 `style: "sidebar"` 的 widget 建一个 `panel_layout`；
  `initialize_default_custom_panels()` 给每个子 widget 建 `window_panel`，再追加两个特殊项：
  `Log`（`draw_messages`，高度 `-2`）和 `Map`（`draw_mminimap`，高度 `-1`，仅 TILES）。
- 面板宽度统一取 sidebar 的 `width`，当前常用值是 36；每个面板都是同一宽度。
- `update_offsets( get_current_layout().panels().begin()->get_width() )` 只设**一个**侧边宽度：
  `width_right = x`，`width_left = 0`。`SIDEBAR_POSITION=left/right` 只是把这个宽度换到另一侧，
  不是左右各一列。见 `src/panels.cpp:455-486`。
- `config/panel_options.json` 保存 `current_layout_id` 和每个布局的面板顺序/开关；面板 id 是
  **翻译后的 label**，所以配置里的名字会随语言变化。见 `src/panels.cpp:503-585`。
- `SIDEBAR_SPACERS` 在面板之间加一行空行；`PIXEL_MINIMAP*` 控制小地图；`FONT_HEIGHT` 当前 26。

#### A.2.3 绘制：一列终端窗口，日志吃剩余高度

`src/game.cpp:4355-4429` 的 `game::draw_panels()`：

- 先算所有非日志面板的高度和（`p_height != -2`），`log_height = max(TERMY - 该和, 3)`。
- 再按顺序画：每个面板开一个 `catacurses::window`，调用 `panel.draw({u, w, panel.get_widget()})`；
  日志的 `-2` 在此时替换成 `log_height`；`-1` 的小地图按 `PIXEL_MINIMAP_HEIGHT` 或 `width/2` 取高。
- `panel.always_draw || draw_this_turn` 控制是否每回合重画；`Map` 的 `always_draw=true`，
  `Log` 没有该标志，但主绘制调用 `draw_panels(true)` 时仍会每帧画。
- 面板内容由 `custom_draw_func()` 把 widget 渲染成带颜色标记的字符串，再写到 curses 窗口；
  小地图由 `g->draw_pixel_minimap(w)` 把窗口交给像素小地图渲染器；日志由
  `Messages::display_messages()` 写窗口。见 `src/panels.cpp:342-361,1014-1095`。
- 面板高度按“声明高度”而不是“实际行数”扣减；行布局的高度是子项高度之和，所以空内容、
  隐藏项和固定行高会留下空白或挤压后面的面板。

#### A.2.4 设置界面

`panel_manager::show_adm()`（`src/panels.cpp:711-881`）是原版侧边栏设置：

- 三列：左列当前布局的面板列表（开关、排序），中列操作说明和当前项描述，右列所有布局。
- 键位：`Tab` 开关面板，`S`/Enter 进入排序，`Esc`/`q`/`0`/空格退出；`↑/↓` 移动，
  `←/→` 在左右列间切换。
- 只能开关和换顺序，不能设逐面板宽度、不能左右分栏、不能拖动；保存写到
  `config/panel_options.json`。

#### A.2.5 当前新壳与侧边栏的关系

新壳没有接管侧边栏，原版侧边栏仍在右侧照常绘制；shell 窗口关闭时它继续存在。背包页底部
只显示最近两条消息（`ui_shell_inv.cpp:2288-2289` 的注释明确说“原生侧边栏仍是持久日志，
直到独立日志窗口出现”）。因此：

- shell 打开时，日志不在顶层，使用物品/活动产生的结果只能靠底部两条或浮动文字；
- 侧边栏的终端行高（当前 26px）限制了信息密度，细条和图标无法压扁；
- 侧边栏和 shell 各自绘制，主题、鼠标、缩放和键盘焦点都不统一。

### A.3 当前实机盘点

#### A.3.1 当前布局与选项

`.dev/testrun/config/panel_options.json` 当前为 `legacy_compact_sidebar`；
`.dev/testrun/config/options.json` 当前：

- `SIDEBAR_POSITION=right`
- `SIDEBAR_SPACERS=false`
- `FONT_HEIGHT=26`
- `PIXEL_MINIMAP=true`，`PIXEL_MINIMAP_MODE=squares`，亮度 130，按侧边栏缩放，保持方形，
  `PIXEL_MINIMAP_HEIGHT=0`，`PIXEL_MINIMAP_BKG=black`。

`legacy_compact_sidebar` 的 JSON 宽 36、`separator` 一个空格、`padding` 1。见
`data/json/ui/sidebar-legacy-compact.json:274-298`。Xedra Evolved 与 Magiclysm 等 mod 会
`copy-from` 并 `extend` 这个布局，追加资源类 widget；见
`data/mods/Xedra_Evolved/ui/sidebar.json:91-108`、`data/mods/Magiclysm/ui/sidebar.json:72-84`。

#### A.3.2 当前面板清单（按配置与截图）

| 面板 label | 来源 widget | 内容 | 当前 |
|---|---|---|---|
| 四肢（数字） | `lcom_limbs_sa_layout` | 头/躯干/左右臂/左右腿 HP 数字 | 开 |
| 声音 | `lcom_sound_layout` | 速度、移动模式、声音 | 开 |
| 状态 | `lcom_stats_layout` | 力量、敏捷、智力、感知 | 开 |
| 疲惫 | `all_weariness_layout` | 疲惫等级与惩罚 | 开 |
| 时间 | `lcom_time_layout` | 日期、时间 | 开 |
| 需求 | `lcom_needs_layout` | 饥饿、口渴、睡眠、疼痛、体温、专注 | 开 |
| 载具 | `lcom_vehicle_layout` | 燃料、方位、巡航 | 开 |
| 罗盘 | `compass_all_danger_layout` | 八向威胁/生物计数 | 开 |
| Log | `draw_messages` | 消息日志 | 开，吃剩余高度 |
| Map | `draw_mminimap` | 像素小地图 | 开，排在 Log 之后 |
| 资源（mod） | Xedra/Magiclysm 等 | 当前/最大魔力、魔力图/池、血、Ruach | 开 |
| 四肢（图） | `lcom_limbs_layout` | 部位 HP 图 | 关 |
| 需求（数字） | `lcom_needs_sa_layout` | 数字疼痛等 | 关 |
| 环境 | `lcom_env_layout` | 武器、流派、地点、天气、光照、风、温度 | 关 |
| 环境（新版） | `lcom_env_alt_layout` | 同上，无标签版 | 关 |
| 护甲 | `bodypart_armor_outer_layout` | 各部位最外层护甲 | 关 |
| 身体状态 | `bodygraph_hp_layout` | 全身图 HP | 关 |
| 日晷 | `sundial_desc_no_label` | 日晷时间 | 关 |

当前截图右侧实际看到的是数字部位、声音、属性、疲惫、时间、罗盘、日志内容和 mod 资源；
`需求` 和 `载具` 受高度/内容影响，是否完整可见要以实机为准。

#### A.3.3 日志与小地图的冲突（已由源码确认）

`initialize_default_custom_panels()` 的顺序是：所有 sidebar 子 widget，然后 `Log`，最后 `Map`
（`src/panels.cpp:381-394`）。`draw_panels()` 先给 `Log` 分配剩余高度，再画 `Map`；`Map` 的
`h = min(get_height(), TERMY - y)` 在 `Log` 吃满后为 0。

因此在当前布局下：

- 日志越占越多，小地图越没有位置；
- 截图里的大块 `NEON NETWORK ONLINE` 文本看起来是 Log 的消息内容（ASCII 艺术文本），
  不是地图；具体消息来源未核对；
- 当前截图没有像素小地图，与“Map 在 Log 之后且高度 0”的推断一致。

这不是单纯的排版偏好，而是原版“日志必须占满剩余高度、地图只能排在它后面”的结构性限制。
新设计必须把日志和地图从同一列里拆出去。

#### A.3.4 widget 变体与重复

同一个信息在 JSON 里往往有多个变体，靠布局选择：

- HP：`hp_*_graph`、`hp_*_num`、`status_hpg_*`、`status_hpn_*`、`bodypart_*_status_text`、
  `bodygraph_*`；见 `data/json/ui/hp.json`、`body_graph.json`、`bodypart_status.json`。
- 需求：`needs_desc_layout_label`、`needs_desc_layout_no_label`、`needs_desc_sa_layout_label`；
  见 `data/json/ui/layout.json:35-79`。
- 罗盘：`compass_all_layout`、`compass_all_layout_alt`、`compass_all_danger_layout`；
  见 `data/json/ui/compass.json`、`compass_danger.json`。
- 部位伤情：`bodypart_status_layout`、`bodypart_status_sym_layout` 只在自定义布局中可选，
  当前 `legacy_compact` 没有这两项。
- 环境：`light_moon_wind_temp_layout`、`all_location_info_rows_layout`、`place_date_time_layout`；
  见 `data/json/ui/layout.json:235-265`。
- 资源：Magiclysm 与 Xedra 各自定义 mana/blood/ruach 的数值、图、池变体。

这些变体说明原版用“多份 JSON 布局”补偿“不能逐项组合”的缺陷；新设计应把它们收敛成
“同一信息一个值提供者，多个显示形态”，而不是继续复制布局。

#### A.3.5 mod 的耦合

- `data/mods/*/ui/sidebar*.json` 会 `copy-from` 基础布局并 `extend.widgets` 追加资源面板；
- 布局 id 是共享的（`legacy_compact_sidebar` 等），mod 追加后基础布局被改写；
- `panel_options.json` 按翻译后的 label 匹配面板，所以语言切换、label 改动会让配置对不上；
- 新系统如果直接废弃 widget/panel，需要给 mod 资源 widget 一个注册/兼容路径，不能只支持
  内置列表。

### A.4 问题清单

按“原版机制导致”和“新需求导致”分开：

#### A.4.1 结构问题

1. **单列、固定宽**：所有面板同宽，宽度由布局第一个面板决定；没有左右两列，也没有逐面板宽度。
2. **不能重叠、不能自由定位**：只有开关和顺序；不能在空白处叠放，也不能把身体区移到左上角。
3. **日志吃剩余高度**：日志是 `-2` 特殊面板，必然占满剩余；小地图排在它后面，当前为 0 高。
4. **日志不是顶层**：shell 打开时日志不在最上层，背包内使用物品的结果只能靠底部两条。
5. **终端行高**：所有信息按 26px 行高排；细条、图标、紧凑的资源条无法压扁，信息密度低。
6. **设置是键盘模式窗口**：没有鼠标拖动、没有实时预览、没有逐面板宽高，和现代 UI 不一致。
7. **配置按翻译 label 匹配**：语言或 label 改动会破坏 panel_options；mod 扩展也依赖这个字符串。
8. **地图页右栏与侧边栏是两套占位**：地图图例是 `OVERMAP_LEGEND_WIDTH = clamp(TERMX/5,28,55)`
   的独立窗口（`src/overmap_ui.cpp:1953-1967`），和侧边栏宽度/位置无共享抽象；新设计需要
   把“右栏”抽成可复用区域，地图页才能自然使用。

#### A.4.2 信息问题

1. 同一信息有多个变体，玩家需要在设置里选择“图/数字/带标签/不带标签”，而不是在同一位置
   切换密度。
2. 空内容、隐藏项、固定高度造成空白；`W_DISABLED_WHEN_EMPTY` 只在绘制时退高度，无法解决
   整列堆叠的空白。
3. 重要信息（身体、需求、耐力）和低优先级信息（日期、天气、载具）在同一条列里竞争高度。
4. 日志越长，小地图越不可见；玩家无法同时看地图和消息。
5. 罗盘、怪物计数、护甲、身体图等有图形潜力的信息被迫用字符行表达。

### A.5 拆分原则

拆分不是按“数据源”切，而是按**玩家何时需要、需要多快、是否需要持续占用视野**切：

1. **持续可见、决策直接相关**：HUD 层（身体、需求、耐力、姿势、武器、罗盘、资源）。
2. **持续可见但可收起、信息量大**：侧边栈（环境、载具、护甲、活动、阵营、详细列表）。
3. **事件流、必须完整**：日志层（顶部独立，跨页面）。
4. **空间型、全屏操作**：地图页与背包/制作等全屏页；地图页自己管右栏。
5. **可选覆盖层**：小地图（像素小地图或简化地图）不占侧边栈，独立开关。
6. **mod 资源**：HUD 层预留可注册的资源槽，不硬编码 Magiclysm/Xedra。

同时遵守：

- 一个信息只有一个主显示位置；详情页/角色页可以重复，但常驻 HUD 不重复。
- 左右侧优先：CDDA 是圆形视野，左右边缘比上下边缘保留更多可见地形；常驻信息放左右，
  顶部只放日志/临时提示。
- 手机/窄屏：宽屏左右列常驻，窄屏折叠为可拉出的抽屉或顶部条；不把 36 列或固定像素写死。
- 不依赖终端行高：条、图标、白模用像素绘制；文字仍按 S=26 排版。
- 零值可见、边界可定位、多链并列、口径写源头、推荐不是唯一解、hover-only 需第二通道
  （[docs/24 §6](24-新版UI-跨页契约与开发纪律.md)）。

### A.6 推荐拆分

下表是“当前信息 → 新层”的建议，不是最终视觉稿；位置只给锚点，具体坐标待设计。

| 当前信息 | 建议层 | 理由 | 备注 |
|---|---|---|---|
| 部位 HP、出血/咬伤/感染、护甲、身体图 | HUD 左上 | 战斗/医疗第一决策；塔科夫白模的核心 | 白模 + 部位色；右侧紧贴状态图标列；点/悬停出部位详情 |
| 需求（饥饿/口渴/睡眠/疼痛/体温）、耐力、疲惫、专注 | HUD 左下 | 与行动成本直接相关；可用细条+图标 | 疼痛是连续量，用符号/阈值，不画格 |
| 姿势（站/蹲/卧/跑）、移动模式 | HUD 左下 | 塔科夫左下小人；CDDA 还多跑步/爬行 | 与耐力条同组，避免另开面板 |
| 力量/敏捷/智力/感知 | HUD 左上或角色页 | 低频但影响判定 | 可收进白模旁的次级行，不必单独占面板 |
| 武器/流派/弹药、安全模式、声音 | HUD 右侧或右下 | 战斗即时信息 | 与罗盘/威胁同组；武器名保留物品色 |
| 罗盘、威胁计数、怪物图例 | HUD 右边缘 | 塔科夫式边缘信息；不占侧边栈 | 八向计数；图例可折叠 |
| 地点、日期/时间、天气、光照、风、温度、月相 | HUD 顶部条或侧边栈 | 低频环境信息 | 顶部条优先；窄屏折叠为图标 |
| 载具（燃料/方位/巡航） | 侧边栈或 HUD 右下 | 仅驾驶时相关 | 上下文出现，不常驻占高 |
| 活动/制作/建造进度 | HUD 顶部中央或日志上方 | 长活动需要持续反馈 | 可复用活动文本；不占侧边栏 |
| 阵营领地、overmap 位置 | 侧边栈或地图页 | 低频/空间信息 | 地图页右栏可显示 |
| 详细护甲、身体状态、怪物图例、阵营列表 | 侧边栈/详情 | 信息量大，非每帧需要 | 可滚动、可收起 |
| 日志 | 顶部独立覆盖层 | 事件流必须完整、跨页面 | 显示最近 N 行，可滚动/展开；在 shell 之上 |
| 像素小地图/地图 | 可选 HUD 覆盖层 + 地图页 | 空间信息不适合塞进侧边列 | 地图页全屏，右栏放光标详情和键位 |
| 魔力/血/Ruach/生化电/辐射 | HUD 资源槽 | mod 差异大，需可注册 | 数值+细条+图标；无资源时不占位 |
| 状态/详情（旧 labels 布局的合并块） | 侧边栈 | 旧布局的折中，不是新设计目标 | 作为兼容预设保留 |

#### A.6.1 层与锚点

```
+--------------------------------------------------------------+
| 地点/时间/天气（顶部条）              [ 日志覆盖层，顶部居中 ] |
| +----------------+                            +-------------+ |
| | 身体白模        |                            | 武器/罗盘    | |
| | + 状态图标列    |          地形              | 威胁/安全    | |
| +----------------+                            +-------------+ |
| [需求图标] [耐力条] [姿势小人]        [资源槽] [载具/活动]     |
+--------------------------------------------------------------+
```

- HUD 锚定四角/边缘，不占地形中央；白模左上、需求/耐力左下、武器/罗盘右侧、资源右下。
- 侧边栈是左右独立的可收起列；每项可有自己的宽度，允许重叠/浮层；默认只开一项。
- 日志覆盖层在顶部，独立于 shell 和页面；不随侧边栈收起。
- 地图页隐藏 HUD 与侧边栈，只用地图 + 右栏（光标详情、键位帮助、图例）。

### A.7 数据与实现拆分

#### A.7.1 保留什么

- `widget_var` 的取数逻辑和 `widget::show()`/`layout()` 的文本、颜色语义可以复用；
  它们是“值提供者”，不是布局。
- `body_graph`、`overmap_text`、`compass_text` 等文本生成可复用；但不要复用它们的 curses
  窗口和 `custom_draw_func`。
- `Messages` 仍是日志数据源；`pixel_minimap` 仍是小地图渲染器；地图页仍用 `overmap_ui` 数据。

#### A.7.2 新抽象

1. **HudItem**：id、label、值提供者（widget var 或回调）、显示形态（数字/条/图标/白模/文本）、
   颜色语义、优先级、最小/最大宽度、零值形态、可点击动作。
2. **HudZone**：锚点（左上/左下/右上/右下/顶部/底部）、方向、padding、允许重叠、层号。
3. **SideStack**：左右各一列；每项有宽度、高度、折叠状态、顺序；支持浮层。
4. **LogOverlay**：独立窗口/覆盖层；高度、行数、滚动、时间戳、颜色；跨页面常驻。
5. **MapOverlay/MapPage**：小地图覆盖层与全屏地图页；共享地图数据，不共享布局。
6. **Settings**：鼠标拖动、逐项显隐/宽度/区域、预设；保存到 `config/ui_shell.json` 或新文件；
   不依赖翻译 label，使用稳定 id。
7. **Mod 注册**：读取 `widget` 的扩展，给资源类 widget 注册 HudItem；未注册的 mod widget
   进入“其他”侧边栈，不静默丢弃。

#### A.7.3 迁移顺序

1. 先做只读盘点与探针：用现有数据渲染一个不写存档的 HUD 预览，确认白模/条/图标尺寸。
2. 实现 HUD 左上身体 + 左下需求/耐力/姿势；保留原版侧边栏作为 fallback。
3. 实现顶部日志覆盖层，先覆盖 shell 页面，再覆盖游玩界面。
4. 实现右侧武器/罗盘/资源；把环境/载具/护甲移入侧边栈。
5. 实现小地图覆盖层与地图页右栏；地图页隐藏 HUD。
6. 最后删除或禁用原版侧边栏；保留 `SIDEBAR_POSITION` 等旧选项的迁移说明。

#### A.7.4 第一阶段探针

探针只验证运行时可行性和观感，不写游戏存档；布局、尺寸与开关在测试后定。

当前状态（11-29）：HUD 外观、F9 交互、模块拖动/缩放/重置均已通过手测；F9 的输入
问题根因与修法见 [docs/31](31-侧边栏与HUD拆解.md)。进入游戏后右上角为小地图，
左上身体（剪影，按住 Tab 出数值），左中战斗，左下需求/耐力/姿势，右中日志，右下载具
（视界内有载具时）；`widget` 兜底模块默认隐藏，要用时在 F9 的小部件页选。`F9` 是一个面板
加「布局 + 每模块一页」的页签，每页可改显示、透明度、内容缩放与内容开关。
模块位置、大小、显隐、开关与侧栏开关保存在 `config/hud_probe.json`，退出重进恢复旧值；
模块规格见 [docs/31](31-侧边栏与HUD拆解.md)。
测试前先关闭 mod 的初始弹窗；HUD 只在正常游戏回合开始后绘制。

日志在正常游玩和 shell 页面上方显示；shell 内日志为被动覆盖层（`NoInputs` + 命中洞），
点击穿透，不能用鼠标滚动。已知限制：原版侧栏隐藏仍是宽度置 0 的兼容路径；HUD tooltip
暂未提供；HUD 双绘和小地图纹理的长期开销未测；`F9` 失效时没有第二个入口。

1. **常驻透明 HUD**：`ui_adaptor` + `is_imgui`，游戏内每帧绘制；确认不被
   `create_or_get_main_ui_adaptor`、shell 窗口和 `disable_uis_below` 破坏。
2. **右上像素小地图**：把 `tilecontext->draw_minimap()` 画到 SDL render target 纹理，
   再用 `ImGui::Image` 显示；确认纹理、坐标、缩放和每帧开销。罗盘/威胁先在内侧边缘
   画方向刻度和敌情标记，不单独做罗盘面板。
3. **身体白模**：已落地为剪影贴图 + 按部位血量上色 + `Tab` 透镜（不做数字条目切换，
   见 [docs/31 §7](31-侧边栏与HUD拆解.md)）；变异肢体与体型变化没有对应素材，仍是固定人形。
4. **自由拖动模块**：编辑模式下拖窗口、允许重叠、限制在屏幕内；提供“回退默认布局”；
   不做锚点/吸附/自由画布以外的布局编辑器。
5. **通用 widget 模块**：已做通用注册——F9 小部件页用过滤框 + 下拉枚举 `widget` id，
   选中值写 `hud_probe.json` 的 `widget_id`；渲染走 `widget::layout()`，颜色标记、宽度与
   文本降级由 widget 自己决定。模块默认隐藏，未归类的 mod widget 由它兜底。
6. **旧侧边栏开关**：新 HUD 生效时把原版侧边栏宽度置 0 或隐藏；保留一键回旧侧栏。
   确认地形窗口宽度、构造/消息/瞄准等依赖宽度的地方不崩。

#### A.7.5 风险

- 白模/部位状态数据要覆盖出血、咬伤、感染、骨折、夹板、绷带等状态，不能只画 HP。
- 日志在 shell 打开时仍要更新；要确认 ImGui 日志窗口不被 `disable_uis_below` 或 shell 的
  顶层窗口盖住。
- 像素小地图是 SDL 纹理，ImGui 覆盖层需要拿到纹理或绘制区域；不能直接复用 curses 窗口。
- mod 资源 widget 的 label/顺序不稳定；需要稳定 id 和注册顺序。
- 旧 `panel_options.json` 的 label 匹配会失效；迁移时按布局 id + widget id 映射，不按翻译名。
- 地图页的右栏宽度 `TERMX/5` 与侧边栏 36 列不是同一单位；新右栏要按像素/S 计算。

### A.8 与地图页的关系

地图页当前是 `overmap_ui::display()`：

- 地图窗口宽 `TERMX - OVERMAP_LEGEND_WIDTH`，右栏 `OVERMAP_LEGEND_WIDTH = clamp(TERMX/5,28,55)`，
  全高；右栏画光标处地形、怪物群、任务、键位帮助等（`src/overmap_ui.cpp:968-1239,1953-1967`）。
- 它不是侧边栏系统，也不读 `panel_options.json`；地图页自己算右栏宽度，游玩侧边栏在地图页
  不参与绘制。

所以地图页不应等侧边栏“空出位置”，而应复用新的**右栏抽象**：

- 全屏地图 + 右栏（光标详情、图例、键位帮助）；
- 游戏 HUD/侧边栈/日志在地图页隐藏或按页面策略显示；
- 右栏宽度按 S 和窗口宽度计算，不再写死 36 列；
- 地图页的键位帮助是“右栏内容”，不是侧边栏面板。

地图页的具体布局、鼠标/键盘、缩放和 note 交互，等本文件的拆分方向拍板后另写规格。

### A.9 已定方向与待测试决定

当前采用方向一“模块宿主 + 兼容层”，已定：

1. **身体区**：默认白模 + 部位色 + 状态图标列；数字条目作为可切换选项。
2. **小地图**：常驻 HUD，默认右上；罗盘/威胁内化进小地图，不单独占一列。
3. **布局**：自由画布 + 可拖动窗口，允许重叠，限制在屏幕内；提供回退默认布局；
   不做锚点/吸附式布局编辑器。拖动/缩放的交互当前不可用，见
   [docs/31](31-侧边栏与HUD拆解.md)。
4. **键盘**：不要求纯键盘完成 HUD 编辑；旧侧边栏保留为一个开关/回退。
5. **日志**：仍是独立顶层。shell 内为被动覆盖层，点击穿透且不滚动；具体位置、高度与是否可展开历史待测试后定。
6. **mod**：优先保证功能不丢；用 widget JSON 通用渲染（数字/条/文本/布局）和文本降级，
   不承诺新 C++ `widget_var`。

仍需在探针/测试后定：

- HUD 各模块的尺寸、默认位置、是否允许重叠到什么程度；
- 日志的高度、位置和是否提供可展开历史；
- 小地图的大小、缩放、威胁标记样式和性能；
- 旧侧边栏开关的入口与 `panel_options.json` 是否迁移；
- mod widget 的稳定 id、顺序和可选元数据；
- HUD tooltip/悬停详情的第二通道；
- 原版侧栏的干净隐藏方式与 HUD 双绘的每帧开销。

#### A.9.1 悬停 tooltip 与详情键（2026-11-29 定方向，未实现）

关闭经典侧栏后，原版 `live_view`（悬停格信息框）被 `live_view::show()` 的宽度守卫
跳过了（见 [docs/31 §8](31-侧边栏与HUD拆解.md)），格子上有什么、物品和生物是什么
就失去了出口。用户（2026-11-29）选择在新 HUD 做 tooltip，并接一个详情键显示完整描述。
这里只是待做记录，不是已确认的规格：

- tooltip 内容：地形/家具名、地上物品（合并计数）、生物名与敌我、场；不含完整描述。
- 出现方式：悬停约 200ms 后跟随鼠标偏移出现，贴屏幕边翻转；离开地形区或进入 HUD 编辑、
  shell 页面立即消失。是否要延迟、是否只显示名称，未定。
- 详情键：候选 (a) `x` 打开原版 look 界面并定位到悬停格（复用 `item::info` 与生物描述，
  旧式界面）；(b) 新写 ImGui 详情浮层（物品可复用 `draw_item_sheet_body`，生物另写）；
  (c) 只做 tooltip。键位与打开方式未定。
- 出现条件：只在经典侧栏隐藏时出现（避免与原版悬停框重复），还是始终出现；作用于鼠标
  悬停格还是玩家脚下格。未定。

### A.10 证据与未验证

已证实（源码/配置/截图）：

- 侧边栏单列、固定宽、只支持开关/排序；设置是键盘模式窗口；
- `Log` 高度 `-2`、`Map` 高度 `-1`，Log 在 Map 前；
- 当前 `legacy_compact_sidebar`、宽 36、右侧、像素小地图开启；
- 地图页右栏独立，宽度 `TERMX/5`；
- 新壳页面本身未接管侧边栏；HUD 探针代码里有 `Hide classic sidebar`，但 F9 交互失效，
  当前无法操作；实现见 `ui_shell_hud.cpp` 的 `apply_sidebar()`。

推断/待运行时确认：

- 当前布局下 `Map` 实际高度为 0、截图没有小地图，是按源码高度规则的推断；
- 截图中的 `NEON NETWORK ONLINE` 属于日志内容（ASCII 文本），具体来源与可见性未核对；
- Xedra/Magiclysm 资源面板在当前存档的完整顺序/显隐，按配置与截图推断，未逐项核对。

### A.11 参考

- 数据：`data/json/ui/sidebar.json`、`sidebar-legacy-compact.json`、`layout.json`、
  `body_graph.json`、`hp.json`、`compass*.json`、`needs` 相关 JSON。
- 源码：`src/panels.h`、`src/panels.cpp`、`src/widget.h`、`src/widget.cpp`、
  `src/game.cpp`、`src/overmap_ui.cpp`。
- 配置：`.dev/testrun/config/panel_options.json`、`options.json`。
- 跨页契约：[docs/24](24-新版UI-跨页契约与开发纪律.md)。
- 背包页消息区：[docs/16 §5](archive/16-风格与设置.md)。
- 人物页身体/部位设计：[docs/25](25-人物页-设计规格.md)。


## B. 模块清单：候选模块、合并/拆分压力、模块数量口径

本文清点原版侧边栏承载的内容，评估哪些可以合并进同一个新 UI 模块，给出模块数量。数据来自 `data/json/ui/*.json` 与 mod 的 `ui/*.json`，以及当前 `legacy_compact_sidebar` 布局。小地图模块的细化方案见 [docs/31](31-侧边栏与HUD拆解.md)。

### B.1 统计口径

- 基础游戏：710 个 `type: "widget"` 定义、65 个不同的 `var`。
- 已装 mod：另 69 个 widget 定义；新增 `var` 主要是 `custom`，`mana` / `max_mana` 沿用基础游戏的定义。
- 合计 779 个 widget 定义、66 个不同 `var`。widget 数量远大于内容种类，因为同一内容有数字/图形/带标签/窄版/多套 sidebar 布局等变体。
- `Legacy compact` 布局当前串联 15 个 layout；`panel_options.json` 里另有 14 套布局，面板名和顺序各不相同。

### B.2 原版内容清点

按内容来源归类，不按旧布局归类。

| 内容组 | 主要 `var` | 说明 |
|---|---|---|
| 身体图 | `body_graph`, `body_graph_encumb`, `body_graph_status`, `body_graph_temp` | 全身 HP/累赘/状态/体温图，有数字与图形变体 |
| 部位数值 | `bp_hp`, `bp_encumb`, `bp_warmth`, `bp_wetness` | 头/躯干/四肢的 HP、累赘、保暖、潮湿 |
| 部位状态 | `bodypart_status_text`, `bodypart_status_sym_text`, `bp_armor_outer_text` | 出血/咬伤/感染/骨折/夹板等状态图标与护甲外层 |
| 生命与健康 | `health`, `daily_health`, `pain`, `pain_text`, `radiation`（`rad_badge_*`） | 健康、日健康、疼痛、辐射 |
| 需求 | `hunger`, `thirst`, `sleepiness`, `focus`, `mood_text`, `morale_level` | 饥饿、口渴、困倦、专注、心情 |
| 耐力与疲惫 | `stamina`, `weariness_level`, `weariness_text`, `weary_malus_text`, `weary_transition_level`, `cardio_acc`, `cardio_fit` | 耐力、疲惫等级/减益/过渡、心肺 |
| 体温与环境温度 | `body_temp_*`, `env_temp_text` | 体温、环境温度 |
| 时间 | `date_text`, `time_text`, `sundial_text`, `sundial_time_text`, `moon_*` | 日期、时间、日晷、月相 |
| 地点与环境 | `place_text`, `weather_text`, `wind_text`, `lighting_text`, `faction_territory` | 地点、天气、风、光照、领地 |
| 声音与安全 | `sound`, `safe_mode_text`, `safe_mode_classic_text` | 噪音、安全模式 |
| 移动 | `speed`, `move`, `move_cost`, `move_count_mode_text`, `move_mode_*` | 速度、行动点、移动成本、移动模式 |
| 战斗 | `wielding_text`, `wielding_ammo_text`, `wielding_mode_text`, `style_text`, `ma_buff_*` | 持握、弹药、射击模式、武术流派与效果 |
| 罗盘 | `compass_text`, `compass_legend_text`, `compass_danger_*` | 八方向、图例、危险度 |
| 大地图 | `overmap_text`, `overmap_loc_text` | 小地图/大地图文字块、地点信息 |
| 载具 | `veh_fuel_text`, `veh_azimuth_text`, `veh_cruise_text` | 燃料、方位、巡航 |
| 属性与负重 | `stat_str`, `stat_dex`, `stat_int`, `stat_per`, `carry_weight`, `carry_weight_text` | 四属性、负重 |
| 生化/资源 | `power_text`, `power_percentage`, `power_balance_text`, `log_power_balance` | 生化能量与平衡 |
| 施法资源 | `mana`, `max_mana`, `custom` | 魔力；`custom` 供 Xedra 的 Ruach、吸血鬼血等使用 |
| 运动强度 | `activity_desc` | 运动强度等级（None/Light/Moderate/Brisk/Active/Extreme），**不是**进行中的活动；后者原版只在等待弹窗里显示 |
| 日志 | `Messages`（不是 widget） | 消息流 |

### B.3 候选模块

把内容按“同一时间需要一起看、数据来源相近、可以共用一块区域”合并，得到 9 个模块。7 个常驻，2 个按条件出现。

后续拍板：环境的大部分并入小地图（常驻四角 + Tab 透镜层），资源并入生命与需求，
属性留在人物页档案列；下表的 9 模块是评估基线，最终模块数以逐模块设计为准。

| # | 模块 | 吸收内容 | 常驻 |
|---|---|---|---|
| 1 | 身体 | 身体图、部位 HP/累赘/保暖/潮湿、部位状态、护甲外层 | 是 |
| 2 | 生命与需求 | 健康、日健康、疼痛、辐射、饥饿、口渴、困倦、专注、心情、耐力、疲惫、心肺、体温 | 是 |
| 3 | 日志 | `Messages`，独立顶层，shell 内为被动覆盖 | 是 |
| 4 | 小地图 | 像素小地图、`overmap_text`、`overmap_loc_text`、罗盘八方向、危险图例 | 是 |
| 5 | 战斗 | 持握、弹药、射击模式、武术流派/效果、移动模式、速度、行动点、移动成本 | 是 |
| 6 | 环境 | 地点、日期、时间、日晷、月相、天气、风、光照、环境温度、领地、安全模式、声音 | 是 |
| 7 | 属性与负重 | 力量/敏捷/智力/感知、负重 | 是 |
| 8 | 载具 | 燃料、方位、巡航 | 否，仅在载具内 |
| 9 | 资源 | 生化能量/平衡、魔力、Ruach、虚空共鸣、吸血鬼血 | 否，仅在角色有对应资源时 |

### B.4 合并与拆分评估

#### B.4.1 强合并

- **罗盘、大地图、威胁 → 小地图**：三者都在回答“周围有什么、在哪”，并且都有方向语义。像素小地图已经能画 N/E/S/W 和敌人方向点；把罗盘图例、危险度、`overmap_loc_text` 并进同一个模块，比保留三个独立块更省空间。旧侧栏把罗盘和 Map 分开，是字符网格限制造成的。
- **护甲、保暖、潮湿、累赘 → 身体**：全部以 `bp_*` 为数据源，和身体部位一一对应；分开放会让同一个部位在多个窗口出现。建议身体模块内部用“模型/数字/防护/状态”子视图，而不是再开模块。
- **健康、疼痛、辐射 → 生命与需求**：都是角色状态的短数值，和需求条共用一行/一列；单独开模块信息量太少。
- **安全模式、声音、领地 → 环境**：都是环境/情境状态，变化频率低；可以并进环境模块底部。
- **运动强度与当前活动分开处理**：`data/json/ui/activity.json` 的 `activity_desc` 是运动强度
  （`u_val('activity_level')`，取值 None/Light/Moderate/Brisk/Active/Extreme），已由需求模块
  首行显示；进行中的活动与进度在原版**没有侧栏 widget**，只在等待弹窗里出现
  （`do_turn.cpp:705-731` 把 `player_activity::get_progress_message()` 交给 `wait_popup`），
  所以 HUD 不新增这一条。
- **移动成本、速度、移动模式 → 战斗**：这些数值在战斗中才需要频繁看；和持握/武术同屏更符合使用场景。

#### B.4.2 拆分压力

- **身体**是最大的一组：身体图 4 种、部位 4 类数值、部位状态、护甲外层。若不做子视图，单模块会非常高；建议模块内分页/折叠，而不是拆成多个窗口。若最终不做子视图，则需要把“防护”（护甲/保暖/潮湿）拆成第 10 个模块。
- **生命与需求**有 9 条左右：健康、疼痛、辐射、饥饿、口渴、困倦、专注、心情、耐力、疲惫、心肺、体温。26px 字体下全部竖排约 280px，可以接受；建议用分隔线分成“生命/需求/体能”三组，不拆模块。
- **战斗**的武术效果是可变长列表；建议默认只显示当前流派和 1–2 个关键效果，完整列表折叠。
- **资源**是插件式的：不同 mod 提供不同资源，模块要能按可用资源增减条数；没有资源时整个模块隐藏。不要为每个 mod 建模块。

#### B.4.3 不建议保留为模块

- 旧布局的 separator、spacer、label-only、alternate style：这些是字符排版的填充物，新 UI 用间距和对齐解决。
- 数字/图形/带标签/窄版的重复定义：同一内容保留一个渲染器，其余作为模块内选项。
- `bodypart_status_layout` 与 `bodygraph_*` 的重复表达：状态图与身体图合并为一个身体模块的子视图。
- `compass_all_layout` / `compass_all_danger_layout` 两套罗盘：合并为小地图上的方向与危险标记。

### B.5 模块数量结论

按已落地的拆分，HUD 只有 5 个常驻模块：身体、生命与需求、日志、小地图、战斗；载具在
`display::vehicle_driven` 有值时出现，widget 兜底模块默认隐藏。原评估里的 9 模块收敛为：

- **环境**并入小地图：天气/日期/时间/体温/环境温度/声音/安全在四角，地点/风/光照/月相/领地/坐标在
  Tab 透镜里（`ui_shell_hud.cpp:2466-2569`）。
- **资源**并入生命与需求：电力、魔力、mod 资源都是需求模块的资源条，条数由可用资源决定。
- **属性与负重**不单独成块：负重是需求模块的资源条，四属性留在人物页档案列（`docs/25` §3）。
- 原版 65 个 `var` 并不对应 65 个模块；其余是同一模块的渲染变体或子项。

### B.6 已拍板

- 身体模块**不做**“模型/数字/防护/状态”子视图，也不拆出防护模块。装备相关只覆盖护甲：
  装备名留在战斗模块的常驻行里，护甲数值进战斗的透镜窗口（四列钝/斩/刺/弹，一行一个部位，
  与战斗模块的六个部位同序）；窗口形态见 [docs/31 §13](31-侧边栏与HUD拆解.md)。更深的内容去人物页看。
- 属性与负重不独立成模块；四属性留在人物页的档案列。
- 资源条没有条数上限，按注册顺序排（体力、负重、电力、魔力、mod 资源）。
- 载具按原版行为：只有 `display::vehicle_driven( u )` 有值时才显示，离开载具不保留最后状态。
- 当前活动不新增 HUD 条目：原版只在等待弹窗显示进行中的活动，侧栏的 `activity_desc` 是运动强度。


## C. 小地图模块：内容分层、布局、环境合并、设置项

本文只覆盖小地图模块。其他模块的顺序与数量见 [docs/31](31-侧边栏与HUD拆解.md)。

### C.1 范围

小地图承担“周围空间与附近单位”的信息，默认位于右上角，可拖动、缩放、隐藏。它不是大地图页；日期、详细环境这类低频信息按 Tab 透镜层临时显示，不常驻。

### C.2 内容分层

#### C.2.1 默认显示

| 内容 | 来源 | 说明 |
|---|---|---|
| 地形/家具/载具 | 像素小地图纹理 | 沿用 `pixel_minimap` 的已见地形渲染 |
| 玩家位置与朝向 | `get_avatar()` | 地图中心画玩家标记；朝向用短箭头或缺口 |
| 罗盘 | 固定 N/E/S/W | 贴在地图内侧四边，不单独占罗盘面板 |
| 可见生物 | 像素小地图纹理 + `get_mon_visible()` | 纹理里已有生物 beacon；外圈再画方向点与危险色 |
| 当前地点 | `place_text` / `overmap_loc_text` | 不常驻；按住 Tab 的透镜层显示 |

#### C.2.2 可选显示

| 内容 | 默认 | 说明 |
|---|---|---|
| 单位方向计数 | 开 | 八方向圆点；数量只在透镜层的单位名称后，跟随该行颜色 |
| 天气 | 开 | 左上角短文本；按住 Tab 时改为全文 |
| 时间 | 开 | 右上角 `HH:MM`；按住 Tab 时上方加日期 |
| 体温 | 开 | 左下角 `体温 舒适`，带前缀 |
| 环境温度 | 开 | 左下角 `环境 12°C`，与体温上下并列 |
| 声音 | 开 | 右下角 `声音 0`，放在安全模式上方 |
| 安全模式 | 开 | 右下角状态字 |
| 罗盘字母 | 开 | N/E/S/W 贴地图内侧四边 |

地点/领地、光照/月相、风、坐标、载具、附近单位明细只在 Tab 透镜层出现；地点与领地共第一行，光照与月相共第二行，风为第三行。

#### C.2.3 按住 Tab 的透镜层

低频环境不常驻四角，按住 Tab 时以半透明覆盖层显示；松开即消失，不改变地图尺寸：

- 第一行：地点全名与领地（有领地时同一行并列）；
- 第二行：光照与月相（有月相时同一行并列）；
- 第三行：风向风速；
- **敌对单位**一行：敌对 NPC（`NPCATT_KILL`）与 `agro > 0` 的怪物，统一红色；名称后括号内为合并数量，括号红色；
- **其他单位**一行：跟随 NPC 浅绿、中立 NPC 浅蓝、`agro == 0` 的怪物浅灰；名称后括号内为合并数量，括号黄色；
- 坐标；在载具内时追加燃料（地点/领地、光照/月相、风已在前三行）。

不再单列日晷；日晷在透镜里显示的就是时间，和右上角重复。

日期和天气不再占透镜行：按住 Tab 时天气角显示全文，时间角上方显示日期。这些内容仍属于小地图模块，但不占用常驻空间。只有“详细天气预报、任务全文、大地图导航”留到大地图页右栏。

### C.3 布局

- 默认正方形，边长约 `10*S`（S 为字体高，当前 26），可拖动缩放；F9 交互与拖动/缩放
  已通过手测（输入问题的根因见 [docs/31](31-侧边栏与HUD拆解.md)）。位置与大小进 `hud_probe.json`。
- 地形纹理占满模块；四边内侧留 1 行给 N/E/S/W；附近单位点画在地图内侧的环上，不遮地形中心。
- 玩家标记在地图几何中心；如果玩家不在中心（以后支持平移），标记跟随玩家屏幕位置，不固定中心。
- 四角文字直接贴在地图内侧；地图小于 `7*S` 时隐藏四角，避免挤占地形。
- 按住 Tab 时在地图下半部叠半透明面板，最多 9 行；面板不改变地图尺寸，松开恢复原样；普通行超长截断，附近单位行可以折一行。
- 点击地图：第一版只把焦点切到小地图模块；打开大地图页留到后续，需要坐标映射。

### C.4 原版小地图是否需要修改

#### C.4.1 可以直接复用

`pixel_minimap` 已经负责：

- 已见地形、家具、载具的颜色渲染；
- 可见生物 beacon，敌对/跟踪生物带红色闪烁；
- 光照过滤（黑暗/空白格不画生物）；
- 子地图缓存与纹理池。

HUD 探针已经加了 `pixel_minimap::render_texture()`，把结果作为 `SDL_Texture*` 交给 `ImGui::Image`，这条链路继续用。

#### C.4.2 已经改过的引擎部分

为了让 ImGui 能画小地图，`pixel_minimap` 加了 `render_texture()`；为了让原版侧栏
不再抢走 HUD 正在显示的纹理，`cata_tiles` 加了独立的 `hud_minimap` 实例（完整原因见 §8）。
除此之外，第一版的覆盖层只做 ImGui，不改 `pixel_minimap` 的绘制语义：

- 玩家标记、朝向；
- 罗盘字母；
- 方向单位计数与危险色；
- 四角天气/时间/体温/环境温度/声音/安全模式；
- 按住 Tab 时天气角切全文、时间角加日期；
- Tab 透镜层的地点/领地、光照/月相、风、敌对单位、其他单位、坐标、载具；地点与领地同占第一行，光照与月相同占第二行，风为第三行。

这些都能从现有公开接口取数，不需要改 `pixel_minimap`。

#### C.4.3 需要改引擎的情况

只有以下需求才改 `pixel_minimap` 或其调用层：

| 需求 | 需要的改动 |
|---|---|
| 点击地图打开大地图并定位到该格 | 暴露 `projector` 的像素→地图坐标映射，或加 `screen_to_tile()` |
| 每模块独立的 drawing mode/brightness/beacon size | 独立 `hud_minimap` 实例已经隔离了原版侧栏；真要逐次不同参数时再给 `render_texture()` 加 per-call settings，不改全局 `PIXEL_MINIMAP_*` |
| 地图内显示物品/尸体/掉落 | 不做：原版小地图不显示这些，保持行为一致 |
| NPC/友军与怪物分色、图例 | 改 `get_critter_color()` 或新增实体分类查询 |
| 平移/缩放后玩家不在中心 | 让 `render_texture()` 接受独立 center，并让 HUD 保存自己的 center |

第一版不需要这些；先把覆盖层和模块设置做出来。

### C.5 环境合并

小地图吸收“影响当前视野/ stealth 的即时环境”，并按频率分层：

- 天气、时间、体温、环境温度、声音、安全模式：常驻四角；地图太小时隐藏；
- 日期在时间角、天气全文在天气角，按住 Tab 时切换；
- 地点/领地、光照/月相、风、坐标、载具及敌对/其他单位：按住 Tab 的透镜层；地点与领地同一行，光照与月相同一行，风单独一行；
- 详细天气预报、任务全文、大地图导航：留大地图页右栏。

这样右上角不会变成第二个侧边栏，同时低频信息不必离开小地图。

### C.6 模块设置

建议每个模块自己保存一组开关，而不是全局 HUD 开关：

- `compass`：N/E/S/W；
- `threat_counts`：附近单位方向点，数量显示在透镜层单位名称后；
- `weather`、`time`、`body_temperature`、`environment`、`sound`、`safe_mode`：四角；
- `player_marker`：玩家标记；
- `scale` / `size`：地图尺寸。

当前实验版实现以上八项（`hud_probe.json` 的 `minimap_*`）；透镜层内容固定全开，暂不做逐项开关。默认值见 §2.1/§2.2。

### C.7 实现顺序

1. 现有 `draw_minimap` 拆成“纹理 + 覆盖层”两部分，覆盖层先补四角与透镜骨架。
2. 把罗盘字母移到纹理内侧四边，保留方向单位点。
3. 加天气/光照图标，数据从现有环境 widget 或角色状态取。
4. 加模块设置面板（当前的 F9 → 小地图页签），保存到 `hud_probe.json`。
5. 最后再接点击打开大地图/坐标映射；这步需要引擎小改，单独做。

### C.8 当前实现状态

第一版 HUD 小地图已实现并手测通过。本节只写当前口径，实施流水见 `logs/`。

**地图本体**

- 四角：左上天气、右上 `HH:MM`、左下体温 + 环境温度、右下声音 + 安全模式；
  角落用约 `0.62*S` 的小字号，地图边长小于 `7*S` 时隐藏。角色没有体温计时，
  `display::get_temp()` 返回 `-`，环境温度整行不画，不显示「环境 -」。
- 按住 `Tab` 显示透镜层：天气角切全文、时间角加日期；地点、风、光照、月相，
  敌对单位一行（红），其他单位按名称合并计数（跟随浅绿 / 中立浅蓝 / 非敌对怪物浅灰），
  领地、坐标、载具燃料。松开消失。
- 地图边长取模块内容区的正方形边长，按 ring 内径 `0.867` 缩放，随模块拖放变化，
  不再固定 `9.8*S`。
- 纹理来自 `pixel_minimap::render_texture()`。它是**地形颜色的色块图**，
  不是贴图细节图：格子数固定 121（`MAX_VIEW_DISTANCE*2+1`），正常表现是细密色块，
  不要按「贴图」去评判。圆形遮罩在 GPU 上按尺寸重建，圆外 alpha 为 0 直接透出地形。
- 分辨率变化时，贴右或贴底的模块按保存的 `display_w` / `display_h` 平移；旧配置没有
  display 字段时按最右或最下模块推断。

**边框与素材**

- 边框来自 `PNG/Double/minimap_ring_grey_detail.png`（256px），存为
  `<游戏目录>/data/ui/hud_ring.png`，源码副本在 `tools/ui_hub/assets/hud_ring.png`，
  运行时按 `PATH_INFO::datadir() + "ui/hud_ring.png"` 加载。文件缺失只少一圈边框并
  记一条日志，不影响小地图本身。**不内嵌字节数组**：素材要能单独替换。
- 纹理清屏 alpha 设为 0 并显式设 `SDL_BLENDMODE_BLEND`，否则 ImGui 的 SDL 后端按纹理
  自身混合模式绘制，圆外会画成黑块。
- 模块隐藏标题与自身边框，`NoBackground`；圆环外接正方形内先铺一层与角落文字底色
  相同的半透明黑 `(10,10,10,170)`，正方形外（模块更宽或更高时的边条）仍透明。
  外框只留 1px 圆角线。N/E/S/W 按实际字形尺寸居中；编辑态绿色边线画在窗口矩形
  （含内边距）上。

**交互与开关**

- 拖柄和四边 resize 已可用；四边判定允许指针在边框外 `7px` 内，斜向拖拽不退化成单轴。
- `F9 → 小地图` 页签有八个小地图开关（天气、时间、体温、环境温度、声音、安全模式、罗盘、
  单位方向点），写进 `hud_probe.json`；F9 交互已按同帧方案修好，见
  [docs/31](31-侧边栏与HUD拆解.md)。
- 未改键位；`Space` 目前只是临时透镜键，后续统一设计键位。

**必须遵守的引擎约束**

- HUD 必须用独立的 `pixel_minimap` 实例（`cata_tiles::hud_minimap`）。原版侧栏的
  `w_pixel_minimap` 和 HUD 共用一份时，侧栏一出现就按自己的尺寸重建 `main_tex`，
  HUD 缓存的指针随即悬空；D3D11 下地址被 chunk 纹理复用，表现为一张 12x12 chunk
  铺满整块小地图。侧栏关掉就正常，是这条问题的判据。
- 布局变化（侧栏切换、窗口 resize）必须调 `invalidate_hud_caches()` 清底板与纹理缓存。
  隐藏再恢复侧栏时要用 panel_manager 的实际宽度并设下限 8 列，否则 widget 布局算出
  负宽度，触发 `trim_by_length` 报错与随后的 ImGui 帧嵌套断言。
- 隐藏侧栏后 `panel_manager` 宽度为 0，原版 `live_view`（悬停格信息框）会按 0 列
  建窗口：`print_items_info()` 算出 `max_width = -2`，格子上的物品名进
  `trim_by_length()` 触发 debugmsg，弹窗又结束当前 ImGui 帧，连锁撞
  `imgui.cpp:7039/7040`。`live_view::show()` 已在两侧栏宽度 ≤ 2 时直接返回
  （`patch_src.py` 的 `live_view.cpp` 补丁），隐藏侧栏时不再有原版悬停框；
  悬停格信息改由 HUD 自己的 tooltip 承担（尚未实现，见 [docs/31 §9](31-侧边栏与HUD拆解.md)）。

### C.9 待定

- 小地图默认尺寸：`10*S` 还是 `12*S`；当前按模块内容区取正方形。
- 透镜层每项是否给独立开关（当前固定全开）。
- 外框、地图底色与文字块的美术统一：已用深色底板加 ring 过渡，方形地图塞进圆形边框，
  四角由边框遮住。
- 天气 / 光照用图标还是文字；外部图标可用 game-icons.net（CC BY 3.0）或 Kenney（CC0），
  需要图片加载与授权记录后再换。
- ring 素材的原始来源与授权仍未确认。
- 物品 / 尸体标记不做，原版小地图不显示，保持行为一致。
- 透镜键最终是按住还是切换；当前按住 `Tab`。


### C.10 默认布局与屏幕中心圆环目标箭头（2026-12-09）
- **默认布局**：`reset_layout()` 改为按用户手调后的 1960×1118 参考布局等比例缩放：
  人物 (0,0,130×247)、战斗 (0,497.2,276×305.7)、资源 (0,804.18,315×313.8)、
  小地图 (1687,0,273×312)、日志 (1633,779.48,327×234, scale 0.6)、
  载具 (1700,1014,260×104)、widget (1636,937,312×169, 默认隐藏)；
  各自的 `bg` 也与该布局一致。已有 `config/hud_probe.json` 不会被覆盖。
- **目标箭头**：`draw_screen_edge_arrows()` 在 `hud_draw()` 里画到 ImGui
  foreground draw list。只遍历 `g->all_creatures()` 中 `u.sees()` 为真、已死亡之外、
  当前 tile 完全出屏的生物；用 `tilecontext->player_to_screen()` 取屏幕坐标，
  以屏幕中心为圆心、半径基准 `d.y * 0.45`（直径 0.9 屏高）的圆环上取箭尖，画朝外的三角。
  快捷栏可见时把半径再收到 `cy - (快捷栏底 + 8px)`，保证正上方箭头不压快捷栏；
  快捷栏隐藏后恢复 0.45 倍。基础尺寸 `28 * scale`（半宽 `12 * scale`）。
  态度取 `critter.attitude_to(u)`：敌对红、友好绿、其余白。
- **F9 Arrows 页**：顶栏 **Show** 开关、透明度 0–100%、缩放 50–200%（百分比）；
  参数写 `hud_probe.json` 的 `offscreen_arrows`。已知边界：不接记忆目标/视野外目标；
  多个同向箭头会重叠，暂不做错位。
- **F9 透明度与缩放口径**：Tooltip、Arrows、Hotbar、模块页签的透明度滑条统一显示
  0–100%“透明度”，数值越大越透明；缩放也统一显示百分比，并和透明度共用
  “左标签 + 右滑条（`SetNextItemWidth(-1)`）”布局，避免两行滑条错位。
  存储仍是 `alpha`（0 不透明、1 全透明）与 `scale`，配置格式不变。
- **组件开关**：Tooltip、Arrows、Hotbar 与每个模块页签顶部都有 **Show** 勾选框，
  分别写 `tooltip.enabled`、`offscreen_arrows.enabled`、`hotbar_visible`、
  `modules.<id>.visible`；旧配置缺字段时默认开。
- **F9 Layout 页**：已删除。原版侧栏在现代 UI 下默认停用，这页只剩一行说明，不再有用。
- 状态：19:52 编译并部署到新游戏目录；用户短暂实机测试新内容基本正常，
  帮助页右缘、箭头圆环/避让与 F9 控件未逐项复测（按用户要求不自动测试）。

## D. HUD 探针审查：输入根因、回归时间线、修复清单与验收

### D.1 结论

1. **F9 编辑页失效的根因是绘制时机，不是某个控件写错。** HUD 在
   `refresh_display()` 的窗口 pass 里单独跑第二个 ImGui 帧；鼠标点击边沿与
   位移在第一个帧的 `NewFrame()` 就被消费，第二个帧拿到 `MouseClicked=false`、
   `MouseDelta=0`；悬停又按上一帧的 `WasActive` 计算，HUD 窗口只在第二个帧
   `Begin`，所以第二个帧里它不在 `HoveredWindow` 中。按钮、勾选、拖动、缩放
   全部依赖这两条，因此一起失效。F9 开关本身还活着，只是因为它用
   `IsKeyDown` 自己做了边沿检测。另外 CDDA 不检查 `WantCaptureMouse`，左键还会
   走 `ACTION_SELECT`；所以只修帧结构也不够，编辑态必须独占鼠标。
2. **回归时间线与用户手测一致。** 用户确认：小地图多轮透明化之前 F9 正常，
   加入边框素材后仍有一段时间正常。`ui_shell_hud_ring.h` 的时间是 11-29 01:49；
   `hud_probe.json` 在 04:17 的格式与 `save_layout()` 一致（像拖动结果，需排除手改）；
   04:34 是 `ui_shell_hud.cpp` 与 exe 的最后一次时间。高置信指向 04:34 前后的
   “窗口 pass / 亮度修复”，但工作区没有提交历史，不能做二分，仍需一次受控实验。
3. **当前 HUD 是视觉探针，不是模块宿主。** 身体、需求、小地图的画法可以留用；
   但通用 widget 只覆盖两个固定 id，模块没有 z-order，持久化字段不全，死代码
   与未使用告警还在，HUD 相关改动没有 `logs/` 流水，也没有可复核的 F9 验收截图。
   **不建议在修好输入/渲染契约前继续加模块。**
4. **CCB 已给出输入层答案，0.I 不再自创第二套。** CCB 的 `ui_shell::draw()` 在
   同一个 ImGui 帧里用 `GetForegroundDrawList()` 画 overlay，鼠标点击在 SDL 事件层
   由 `on_event()` 命中并消费，`mouse_button_capture` 保证按下/释放同属 UI，
   `want_capture_mouse()`/`want_text_input()` 拦住游戏侧。0.I 应照这套做：HUD 回到
   正常帧，加事件闸门；不做第二个 ImGui 帧。透明叠加是渲染问题，先在同帧方案下
   实测；只有确认 `display_buffer` 累积才加渲染层（C 或 B2），且要单独评估。

### D.2 证据链

#### D.2.1 每个显示帧有两个 ImGui 帧

- `game.cpp` 的绘制路径是成对的 `ui_manager::redraw(); refresh_display();`
  （`src/game.cpp:794-795,916-917,1646-1647` 等多处）。
- `refresh_display()` 先把 `display_buffer` 复制到窗口，再调用
  `ui_shell::hud_redraw()`，最后 `SDL_RenderPresent`（`src/sdltiles.cpp:540-575`）。
- `hud_redraw()` 设置 `g_hud_in_refresh=true`，再调用一次
  `ui_manager::redraw()`（`ui_shell_hud.cpp:1262-1308`）。
- `ui_manager::redraw()` 在 `imgui_frame_started` 为 false 时调用
  `imclient->new_frame()`，结束时 `end_frame()` 并把标志置回 false
  （`src/ui_manager.cpp:359-476`）。`end_frame()` 立即 `ImGui::Render()` 并
  `RenderDrawData`（`src/cata_imgui.cpp:576-590`）。
- `hud_draw()` 只在 `g_hud_in_refresh` 为真时绘制（`ui_shell_hud.cpp:1198-1235`）。
  普通帧里 HUD 的 `ui_adaptor` 回调会被调用，但直接返回。

因此每个显示帧的顺序是：

```
普通帧：terrain/页面 -> ImGui 帧 A -> RenderDrawData 到 display_buffer
        -> RenderCopy(display_buffer -> window)
窗口帧：ImGui 帧 B（只画 HUD）-> RenderDrawData 到 window -> Present
```

#### D.2.2 鼠标边沿在帧 A 就被消费

`ImGui::NewFrame()` 里的 `UpdateMouseInputs()` 计算：

```cpp
io.MouseDelta = io.MousePos - io.MousePosPrev;
io.MouseClicked[i] = io.MouseDown[i] && io.MouseDownDuration[i] < 0.0f;
```

（`imgui.cpp:9746-9777`）。窗口 pass 的帧 B 在同一个事件循环里紧接着帧 A，
`MousePos` 没变，`MouseDownPrev` 已经更新过，所以：

- `MouseClicked[0] == false`；
- `MouseDelta == (0,0)`；
- `MouseDown[0]` 在按住时仍为 true，但 `ButtonBehavior` 只在
  `MouseClicked`、`MouseReleased` 或按住拖动时激活，单靠 `MouseDown` 不会让
  复选框改变状态。

`hud_redraw()` 里的 F9 是唯一的例外：

```cpp
static bool f9_prev = false;
const bool f9_down = ImGui::IsKeyDown( ImGuiKey_F9 );
if( f9_down && !f9_prev ) { g_edit = !g_edit; ... }
f9_prev = f9_down;
```

（`ui_shell_hud.cpp:1295-1303`）。它不依赖 `IsKeyPressed`，所以在帧 B 仍能工作。
这也解释了“F9 能开关，但窗口里的功能全死”的现象。

#### D.2.3 悬停按上一帧的 WasActive 计算

`ImGui::NewFrame()` 先执行：

```cpp
window->WasActive = window->Active;
window->Active = false;
...
UpdateHoveredWindowAndCaptureFlags();
```

（`imgui.cpp:5263-5273`）。`FindHoveredWindowEx()` 只考虑 `WasActive` 为真的窗口
（`imgui.cpp:5754-5790`）。而 `ItemHoverable()` 的第一条就是：

```cpp
if( g.HoveredWindow != window )
    return false;
```

（`imgui.cpp:4596`）。

HUD 窗口只在帧 B 的 `hud_draw()` 里 `Begin`，帧 A 不提交。于是：

- 帧 B 算悬停时，HUD 窗口的 `WasActive` 来自帧 A，为 false，不在
  `HoveredWindow` 中，所有 HUD 条目 `ItemHoverable` 为 false；
- 帧 A 算悬停时，HUD 窗口的 `WasActive` 来自上一轮的帧 B，为 true，反而会被
  算进 `HoveredWindow` 与鼠标捕获，但帧 A 并没有画它。

这造成两个后果：帧 B 里控件无法点击也无法悬停高亮；帧 A 里一个不可见的 HUD
窗口会参与命中测试。用户看到的“闪动”很可能来自这套两帧交替，具体是整窗闪还是
勾选框闪，需要在修复 A 之后复核。

#### D.2.4 点击会同时落到游戏

用户已确认：点 F9 窗口里的勾选框时，游戏世界也会响应。代码侧的原因是：

- CDDA 的游戏输入不检查 `ImGui::GetIO().WantCaptureMouse`；在 `src/*.cpp` 与
  `src/*.h` 中检索为 0 处，所以 ImGui 的捕获状态不会拦住游戏输入。
- 帧 A 里 HUD 窗口因上一帧 `WasActive=true` 被算进捕获，但没画；帧 B 里它被画
  出来，却不在 `HoveredWindow` 中。点击既没有被 HUD 控件消费，也没有被游戏
  忽略，于是“窗口没反应，角色却在动”。

这不是“点击穿透”配置错误，是两帧错位的结果。修复时必须同时保证控件消费点击，
不能让设置窗口的点击继续驱动游戏。

还有一层：即使 ImGui 收到点击，游戏仍会把左键转成 `ACTION_SELECT` 并处理
（`handle_action.cpp:3228-3248` 取 `w_terrain` 坐标、调用
`try_get_left_click_action`）。所以只修 ImGui 的帧结构还不够，编辑态必须独占
鼠标：在 `ACTION_SELECT`/`ACTION_SEC_SELECT` 分支前短路，或让编辑态进入一个
类似 shell 页面的模态输入循环。

#### D.2.5 回归时间线

| 时间 | 事实 | 说明 |
|---|---|---|
| 11-27 08:44-09:07 | `.dev/ui_test_runs/20261127-hud_probe/` 截图 | 只看到 HUD 外观，没有 F9 窗口；截图是浏览器/视频上叠 HUD，不是干净的验收证据 |
| 11-29 01:49 | `ui_shell_hud_ring.h` mtime | 边框 PNG 内嵌；用户确认这之后仍有一段时间 F9 正常 |
| 11-29 04:17 | `hud_probe.json` mtime，内容为 `save_layout()` 格式 | 模块坐标/尺寸像拖动结果；若是手改，需用户确认 |
| 11-29 04:34 | `ui_shell_hud.cpp` mtime = `.dev/testrun/cataclysm-tiles.exe` mtime | 最后一次源码与构建；本报告怀疑的回归点 |
| 11-29 04:35 | `config/debug.log` 开始，tileset 加载 | 这版至少启动到加载完成；没有 F9 交互记录 |
| 11-29 04:37-04:38 | `docs/31`、`本文 §C`、`docs/15` 更新 | 写入“F9 交互暂停”，但没有可复核的验收记录 |

用户的口径是“多轮透明化处理之前正常，甚至加入边框后仍有效”，与 04:34
“窗口 pass / 亮度修复”的时间吻合。`docs/31 §8` 第 143 行自己记录了这次改动：

> HUD 只在窗口 pass 绘制……避免 display_buffer 旧像素累积和两遍叠加造成亮度抖动；
> F9 在这个第二帧用 IsKeyDown 边沿检测，避免 IsKeyPressed 被普通 pass 先消费。

这段文字把“输入边沿被消费”写成了 F9 的局部绕过，但没有处理鼠标边沿和悬停，
因此是一次不完整的修复。

#### D.2.6 反证与未确认

- 没有 git 历史：`ui_shell_hud.cpp`、`ui_shell_hud_ring.h` 未跟踪，
  `patch_src.py` 的 HUD 补丁也只是工作区改动；没有旧 exe 可回退。因此
  “04:34 是回归点”是高置信推断，不是提交级证据。
- `hud_probe.json` 可能是手工编辑的；若是，不能拿它证明“04:17 拖动仍有效”。
- `debug.log` 只记录到加载，无法证明 04:34 这版做过 F9 手测。
- 受控实验可以确认：把 `draw_edit_window()` 临时移出 `g_hud_in_refresh` 门控，
  在普通帧也提交，点击若恢复，则根因确认。实验需要改一处代码并由用户手测。

### D.3 代码审查清单

#### D.3.1 P0：阻断继续开发

> **状态：3 项全部关闭（11-29 07:45，用户手测通过）。** 修复形态见 §5 第 2、3 步；
> 表内保留原始证据，便于以后追溯为什么不能用「第二个 ImGui 帧」。

| # | 问题 | 证据 | 影响 |
|---|---|---|---|
| P0-1 | HUD 只在窗口 pass 画，输入边沿与悬停都在上一帧被消费（已修） | `ui_shell_hud.cpp:1198-1235,1262-1308`；`ui_manager.cpp:359-476`；`imgui.cpp:9746-9777,5754-5790,4596` | F9 窗勾选/按钮/拖动/缩放/重置全部失效。11-29 05:43 起 HUD 改在 `game::draw_panels` 同一趟绘制，用户手测勾选框可点、显示正常 |
| P0-2 | 编辑窗口与模块交互全部依赖帧 B 的 ImGui 输入（随 P0-1 一并消失） | `draw_edit_window()` 只从 `hud_draw()` 调用（`:1144-1196`）；拖动/缩放在 `end_module()`（`:385-456`） | 现在编辑窗在正常帧内提交，输入边沿与悬停都来自当前帧 |
| P0-3 | 点击同时驱动游戏（已修） | 用户手测；CDDA 不检查 `WantCaptureMouse`；`handle_action.cpp:3228-3248` 把左键转成 `ACTION_SELECT` | 设置窗口点击会移动角色/选中地面。11-29 05:52 起在 SDL 事件泵接线：`cataimgui::client::want_capture_mouse()` 拦移动/按下/释放/滚轮，`mouse_button_capture` 保证按下与释放同属界面 |

#### D.3.2 P1：功能与契约缺口

| # | 问题 | 证据 | 影响 |
|---|---|---|---|
| P1-1 | 模块拖动/缩放与绘制耦合在 `end_module()`，没有独立输入 pass | `:385-456` | 修帧结构后仍需重做命中测试；不能复用 ImGui 的 resize 逻辑 |
| P1-2 | “通用 widget 模块”没有落地（部分修） | `draw_widget()` 只尝试 `xe_current_max_mana_nums_layout` 与 `health_num` | 11-29 07:55 去掉了 HUD 上直接打印 widget 原始 id 的那行，并支持 `hud_probe.json` 里 `widget_id` 指定；枚举 UI 归 `hud_host` |
| P1-3 | 模块没有 z-order，重叠时顺序固定；日志总是被提到最前（已修） | `begin_module` 的 `NoBringToFrontOnFocus`；`draw_log` 的 `BringWindowToDisplayFront` | 11-29 07:55：编辑态去掉 `NoBringToFrontOnFocus`，点谁谁到最前；编辑态不再强制日志置顶。层序是**会话内**的，未写盘 |
| P1-4 | 持久化字段不全（已修） | `save_layout()`/`load_layout()` | `body_numbers` 早已保存（表内原判断已过期）；11-29 07:55 补 `version`、`widget_id`，小地图八个开关补 `g_layout_dirty`（原来只置重绘、不写盘）。**踩过一次坑**：先只写 `version` 没在读取端消费，`JsonObject` 的 `error_skipped_members` 直接终止游戏（退出码 3）；写进 JSON 的字段必须逐个读掉 |
| P1-5 | 旧侧栏只能从 F9 开关隐藏；F9 一坏就没有回退入口 | `apply_sidebar()`（`:296-314`）；唯一入口在 `draw_edit_window()`（`:1167-1170`） | 当前既不能隐藏也不能恢复，只能改 JSON |
| P1-6 | `output.cpp` 为 HUD 的零宽度面板改了全局行为 | `patch_src.py:1786-1800` | 所有 `width<=0` 的截断不再报 debugmsg，影响面大于 HUD |
| P1-7 | 文档把探针写成已完成 | `docs/15 §3`、`docs/31 §7.4`、`docs/31 §3/§8` | “通用 widget”“可拖动缩放”“手测通过”与代码/现状不符；后续接手会继承错误结论 |
| P1-8 | HUD 改动没有流水、没有提交、没有基线 | `logs/` 最后一条 11-27 02:30；HUD 文件未跟踪 | 无法二分回归；审查与回滚都没有基线 |

#### D.3.3 P2：质量与维护

| # | 问题 | 证据 | 影响 |
|---|---|---|---|
| P2-1 | 未使用函数与死变量（已修） | 构建日志曾报 `ui_shell_hud.cpp:662`、`:821` 的 `-Wunused-function`；`g_minimap_mask_tex`（`:99`）。11-29 05:40 删除 `ensure_minimap_mask()` 与 `draw_minimap_corner_line()`，HUD 文件不再有告警 | 实验代码没清，后续读者会误以为有 mask 逻辑 |
| P2-2 | 边框 PNG 曾以 31KB 字节数组内嵌，来源/授权/替换接口没记录（已修） | 原 `ui_shell_hud_ring.h` 已删除；素材改为 `tools/ui_hub/assets/hud_ring.png`（5830 字节，sha256 与工作区根同名文件一致），运行时从 `PATH_INFO::datadir() + "ui/hud_ring.png"` 加载；`.gitignore` 对 `tools/ui_hub/assets/*.png` 开例外；来源与替换方式记在 `tools/ui_hub/assets/README.md` | 素材不可替换、不可审计；长期应走资源加载 |
| P2-3 | “HUD settings”没有进 `zh_CN.po` | 检索 `zh_CN.po` 为 0 条 | 中文界面里窗口标题是英文 |
| P2-4 | `render_texture()` 不保证新建纹理的混合模式 | `patch_src.py:1928-1960` 只在 `render()` 里设 `SDL_BLENDMODE_BLEND`；`set_screen_rect()` 会重建 `main_tex`（`pixel_minimap.cpp:383-402`） | 拖动改尺寸后透明区可能变黑块，边缘由 ring 遮住时不一定暴露 |
| P2-5 | 每帧两套 ImGui 提交与渲染；日志每帧重建 120 条字符串（双帧已消除） | `hud_redraw()` 已删除，HUD 改在 `game::draw_panels` 所在的同一帧绘制（`ui_shell::hud_terrain_drawn()`）；日志每帧重建仍是待办（`draw_log()`，`:1103-1132`） | 结构性的双份提交已消失；日志分配仍需测量 |
| P2-6 | `begin_module()` 永远返回 true，外层 `if(!...)` 是死分支 | `:324-383`，调用点 `:470,559,839,1070,1105` | 误导后续扩展；若将来 `Begin()` 返回 false，`end_module()` 会弹出没压入的样式栈 |
| P2-7 | `draw_status_icon()` 忽略 `tip` 参数 | `:458-466` | 身体状态图标没有 tooltip，文档说的悬停详情未实现 |
| P2-8 | 透镜层最多 7 行，文档说最多 9 行；单位行换行时面板高度可能不足 | `:1000-1012`；`docs/31 §3` | 领土地点/坐标/载具可能被静默截断 |
| P2-9 | F9 在 `UI_SHELL_INV` 已是“保存当前布局为默认” | `ui_shell_inv.cpp:2103,10552-10557`；运行时键位表 `UI_SHELL_SAVE_DEFAULT` | 上下文隔离不冲突，但同一物理键有两个“设置/保存”语义，统一键位时要处理 |
| P2-10 | `g_minimap_ring_tex` 在 `hud_leave()` 不释放，`g_minimap_ring_tried` 不重置（已修） | 11-29 05:40 起 `hud_leave()` 调 `SDL_DestroyTexture` 并重置 tried，下次进游戏从数据文件重新加载 | 退出/重进或渲染器重建时可能留下失效纹理 |
| P2-11 | `clamp_module()` 只夹位置，不夹尺寸 | `:122-128` | 模块可被拉到比屏幕更大，部分永久出屏 |
| P2-12 | HUD 每帧把鼠标光标设为 Arrow | `hud_draw()` 末尾 `apply_mouse_cursor`（`:1233-1234`） | 可能覆盖游戏自己的光标状态；需要确认是否只应在编辑态设置 |

### D.4 修复方案

#### D.4.1 A：局部修，先让 F9 可测

做法：

1. 在普通帧也提交 `draw_edit_window()`。普通帧负责命中与点击，窗口帧负责最终显示。
   由于 `RenderCopy` 会把普通帧的显示结果覆盖，窗口帧再画一次不会造成可见的双绘。
   对话框底色可在普通帧用不透明值，避免 `display_buffer` 的 alpha 累积。
2. 把模块拖动/缩放的命中与位移从 `end_module()` 移到普通帧的
   `hud_input_pass()`：用 `g_modules` 的矩形与 `ImGui::IsMouseClicked`、
   `IsMouseDown`、`GetIO().MouseDelta` 做命中、夹取、写 `g_layout_dirty`。
   窗口帧只负责画拖拽柄与绿色边线，不再处理输入。
3. `begin_module()` 的拖拽柄只保留视觉，不再用 `IsItemActive` 改坐标。
4. 编辑态独占鼠标：在 `handle_action.cpp` 的 `ACTION_SELECT`/`ACTION_SEC_SELECT`
   分支前加 `ui_shell::hud_edit_active()` 短路；`handle_mouseview()` 与边缘滚动
   是否也要屏蔽，按实际手感确认，至少不能让设置窗口的点击移动角色或选中地面。
5. 修 P2-4（`render_texture()` 重建纹理后设 blend）、P2-10（释放 ring）、
   P2-11（尺寸夹取）这三个低风险项。

代价：HUD 编辑逻辑与渲染分离，需要两处特殊处理；对话框在普通帧绘制会经过
`display_buffer`，半透明底要改成不透明或接受轻微累积。收益：不动引擎，能把
F9 恢复成可手测状态，并为 B/C 提供验证过的行为基线。

#### D.4.2 B：结构修，HUD 回到正常 UI 栈

做法：HUD 改成正常的 `ui_adaptor` 或 `cataimgui::window`，与页面同一个 ImGui 帧；
模块拖动/缩放直接用 ImGui 的常规输入。半透明累积有两种解法：

- B1：模块底板改为不透明。最简单，但失去“透出地形”的效果。
- B2：HUD 单独渲染到一张透明纹理，`RenderCopy` 之后把整张纹理贴到窗口。
  输入仍在普通帧，视觉保留半透明；代价是多一层 FBO/纹理合成与每帧一次贴图。
  注意：ImGui 一次 `RenderDrawData` 会画整帧所有窗口，要把 HUD 窗口的 draw list
  从整帧中分离，才能只把 HUD 画进纹理；可行做法是按窗口拆分 `ImDrawData` 的
  命令列表，或引入第二个 ImGui 上下文。后者会重新引入输入同步问题，不建议。
  因此 B2 的实际成本高于“加一层纹理”的字面描述，接近一次渲染后端改造。

B1/B2 都要加编辑态独占鼠标：帧结构只解决 ImGui 能否收到点击，不解决游戏是否
也处理同一个 `ACTION_SELECT`。这一步与 A 第 4 条相同。

代价：B1 牺牲视觉；B2 增加渲染层与纹理生命周期管理。收益：输入契约与页面一致，
不再有“第二个 ImGui 帧”的特殊路径。

#### D.4.3 C：引擎修，单帧合成（已撤回）

做法：把 `cataimgui::client::end_frame()` 里的 `RenderDrawData` 延后到
`refresh_display()` 的 `RenderCopy` 之后；普通帧只 `ImGui::Render()` 并保存
`ImDrawData`，窗口复制完成后再统一提交。这样页面与 HUD 在同一个输入帧里绘制，
既没有 alpha 累积，也不需要第二个 ImGui 帧。

**本方案在 2026-11-29 按实测撤回。** 0.I 的渲染目标平常就是 `display_buffer`
（`sdltiles.cpp:235-250`），地形与 ImGui 本来就画进同一张缓冲，
`refresh_display()` 才切到窗口 blit（`:540-562`）。所以“单帧合成”已经是现状，
不需要延后 `RenderDrawData`。真正的问题是 overlay 重绘时地形没有重画，
见 §4.4 与 [docs/35](35-CCB支线评估与迁移.md) §5。

C 唯一还成立的部分是“编辑态必须独占鼠标”：单帧只保证 ImGui 能收到点击，
不保证游戏不处理同一个 `ACTION_SELECT`。这一条已由 §4.4 的事件闸门覆盖。

#### D.4.4 CCB 的现成方案（迁移目标）

CCB 没有用第二个 ImGui 帧，也没有延后 `RenderDrawData`。它的做法是：

1. **同帧 overlay**：`ui_manager::redraw_invalidated()` 在 curses 栈画完、`end_frame()`
   之前调用 `ui_shell::draw()`（CCB `src/ui_manager.cpp:554-558`）。`draw()` 用
   `ImGui::GetForegroundDrawList()` 直接画标签条（`src/ui_shell.cpp:105`），不创建
   ImGui 窗口，所以没有窗口焦点、没有 hover 状态错位。
2. **事件层命中**：SDL 事件先 `imclient->process_input()` 喂给 ImGui，再调用
   `ui_shell::on_event()` 用手工 hit box 判断；命中就 `continue`，游戏侧完全收不到
   这次点击（CCB `src/sdltiles.cpp:6955-6973`，`src/ui_shell.cpp:174-205`）。
3. **按下与释放同属 UI**：`mouse_button_capture` 记录按下时是否被 UI 捕获，释放时
   即使窗口已经关闭也继续吃掉，避免“按下在 UI、释放在地图”导致误点
   （`src/mouse_button_capture.h`）。
4. **游戏侧闸门**：`cataimgui::client::want_capture_mouse()` 把
   `ui_adaptor::has_imgui()` 与 `ImGui::GetIO().WantCaptureMouse` 合起来
   （CCB `src/cata_imgui.cpp:732-746`）；鼠标移动、按下、释放、滚轮都按它跳过
   （`src/sdltiles.cpp:7303-7373`）。键盘用 `want_text_input()` 与
   `set_owns_keyboard()` 做“一事件一归属”。

CCB 也有残留清理，但不是靠换帧：`cataimgui::request_clear()` / `clear_pending()`
（`src/cata_imgui.cpp:637-645`）置位后由 `end_frame()` 清显示缓冲；
`ui_adaptor::redraw_uis_below` 为真时（`src/ui_manager.cpp:393-398`）先清缓冲再把整个
UI 栈标记作废，让地形连同 overlay 一起重画一遍。

这两个字段 0.I 没有（`redraw_uis_below`、`clear_sdl_window` 在 0.I 源码里命中数为 0），
但 0.I 的 `ui_adaptor` 有一条更直接的路：重绘条件是 `ui.invalidated || ui.is_imgui`，
所以 HUD 这种 `is_imgui` 的适配器每趟都会被访问。于是 0.I 的实现是：

1. `game::draw_panels` 开头调 `ui_shell::hud_terrain_drawn()`，置位 `g_terrain_drawn`；
2. `hud_draw()` 只在该位置位时绘制，绘制后立刻清零。

这样 HUD 只在“地形刚重绘完”的那一趟画，半透明模块始终叠在新像素上；地形不重绘的
趟直接跳过，不会累积。编辑态另有一条：鼠标位置变化时主动
`g->invalidate_main_ui_adaptor()`，让编辑器有连续的悬停反馈。

**因此不需要换帧，也不需要延后 `RenderDrawData`。** 本节原先“只有确认累积才做渲染层
改造（C）”的推断据此撤回，理由见 [docs/35](35-CCB支线评估与迁移.md) §5。

#### D.4.5 对比与推荐

| 方案 | 改动面 | 输入 | 半透明 | 风险 | 适用 |
|---|---|---|---|---|---|
| D（CCB 方案） | HUD 回正常帧 + `sdltiles` 事件闸门 + `mouse_button_capture` + 重绘时作废底图 | 恢复 | 保留（同一张 `display_buffer`） | 低到中，迁移友好 | 采用 |
| A | HUD 文件与少量补丁 | 恢复 | 保留（对话框改不透明） | 中，属于桥接方案 | 只在 D 不可行时 |
| B1 | HUD 文件 | 恢复 | 失去 | 低 | 半透明是硬要求，已排除 |
| B2 | HUD 文件 + 纹理层/命令列表拆分 | 恢复 | 保留 | 中高，接近渲染后端改造 | 不再需要 |
| C | `cata_imgui`/`ui_manager`/`sdltiles` | 恢复 | 保留 | 高，需全页面回归 | 已撤回，见 §4.3 |

选择口径：**做 D**。D 是 CCB 已经跑通的输入与 overlay 结构，迁移时可以直接对照；
半透明不需要额外机制，因为 ImGui 与地形本来就画进同一张 `display_buffer`。
A 的“双帧提交编辑窗”不再需要，B1 因半透明是硬要求而排除，B2 与 C 在
[docs/35](35-CCB支线评估与迁移.md) §5 的实测后不再成立。无论走哪条，
都不要继续在 `ui_shell_hud.cpp` 里加新模块，先把 `hud_host` 的输入/渲染契约定下来。

### D.5 建议实施顺序

1. **冻结与留痕**：在用户授权下给当前工作区做快照（提交或本地归档），把
   11-27 以来的 HUD 改动补进 `logs/`；在此之前不再改 HUD 行为。
2. **做 D（已完成，11-29 07:45）**：HUD 回正常 ImGui 帧，去掉 `hud_redraw()` 第二帧；
   `sdltiles.cpp` 事件泵加 `mouse_button_capture` 与 `want_capture_mouse()` 闸门，
   编辑态界面独占鼠标。手测通过：勾选、拖动、缩放、重置布局可用，点击不穿透，
   关 F9 后点地图仍能选中地块。
   **顺带查明的性能事实**：拖动卡顿不是「合成太多次」，而是**合成太少**。
   `handle_action.cpp:335` 的 `ctxt.set_timeout( 125 )` 决定输入循环空闲时每 125 ms 才
   转一圈，HUD 因此只有约 8 次/秒重绘（实测 `15 draws / 2s`、`0.86 ms/draw`）。
   修复是编辑态自驱：`ui_shell::hud_request_edit_redraw()` 只作废 HUD 适配器，
   由 `sdltiles.cpp` 的 `hud_edit_pump()`（挂在 `CheckMessages()` 开头）以 15 ms 节流
   驱动 `redraw_invalidated()` + `refresh_display()`，实测升到 55 次/秒。
   这条对以后任何「需要连续刷新」的编辑器都适用，不要再用「限流」的思路去猜。
3. **残留处理**：已实现为「HUD 只在地形重绘的同一趟绘制」（`hud_terrain_drawn()` 门闩，
   见 §4.4），不引入 `request_clear` 式的清缓冲钩子，也不改渲染后端。
4. **抽 `hud_host`**（11-29 完成第一步）：已做模块注册表 `g_module_defs[]`
   （id / 标题 / 绘制入口收在一处，数组顺序即 z-order）与通用 widget 枚举 UI
   （过滤框 + 下拉，选中写进 `hud_probe.json`）。模块矩形、显隐、持久化版本号
   （现为 version 4，含每模块的透明度/缩放/内容开关）、i18n 与素材按路径加载此前已具备。
   **稳定 id 已定档（2026-12-06）**：`hud_probe.json` 的模块键就是 `g_module_defs[].id`
   （`modules.<id>.{x,y,w,h,bg,scale,visible,opts}`），`id` 发布后不得改名；载入时按版本号兜底
   （v1 无 `widget_id`、v2 无 `resources` 时清空重来），未知的旧字段读掉即丢，避免
   `error_skipped_members` 中止游戏。剩余：死代码清理。现有模块作为绘制实现移植，不重写数据逻辑。
   **F9 第二入口按用户 2026-12-06 决定不做**（"毫无意义"）：F9 就是唯一入口，坏了改 json 也能恢复。
5. **恢复模块开发**：按 `本文 §B` 的顺序加战斗、环境、载具、资源；每加一个模块
   先补验收项，不把“编译通过”写成“功能通过”。

### D.6 验收清单

F9 交互（D 完成后；原「Hide classic sidebar」已改为强制，见 §6.1；Layout 页已删除）：

1. 打开 F9，逐个点击各模块页签的「显示」复选框，模块立即显示/隐藏；`hud_probe.json`
   在关闭 F9 或退出游戏后出现对应字段。
2. 点击 Reset layout，七个模块回到默认位置与尺寸（`widget` 兜底模块默认隐藏）。
3. 点击 Done，窗口关闭且保存；再开 F9，状态保持。
4. Tooltip、Arrows、Hotbar 三页顶部的 Show 复选框分别隐藏/恢复 tooltip、目标箭头、
   快捷栏；隐藏快捷栏后正上方箭头回到 0.45 屏高半径。
5. 点击任意勾选框时，角色不移动、地面不被选中、不弹游戏菜单。

模块拖动与缩放：

6. 拖动每个模块的拖拽柄，位置跟手；允许重叠；松手后 `hud_probe.json` 写入新坐标。
7. 拖左/右/下/右下边，尺寸变化且不小于最小尺寸；不能把模块拖出屏幕。
8. 退出游戏重进，位置/尺寸/显隐恢复；换分辨率后贴边模块仍在可见区。

显示与日志：

9. 半透明面板静置 10 秒不变暗；反复开关 F9 不留下更深的残影。
10. 小地图四角、N/E/S/W、方向点、按住 Tab 的透镜层正常；改尺寸后不出现黑块。
11. 日志在正常游玩与 shell 页面都显示；shell 内点击穿透，不抢页面点击。
12. 背包页 F9 仍然是“保存当前布局为默认”，不与 HUD 设置互相触发。

#### D.6.1 原版侧栏的处置（2026-12-06 定，已实现）

现代 UI 打开期间**原版侧栏一律停用**，不再由玩家勾选：

- `ui_shell::hud_sidebar_hidden()` 现在只看总开关（`ui_shell::enabled()`）；`game::draw_panels` 因此直接返回。
- 侧栏宽度由 `apply_sidebar(bool)` 管理：现代 UI 打开时把 `panel_manager::set_width(0)`（地形吃满宽度），
  关闭时还原玩家原来的宽度（首次记录进 `g_old_sidebar_width`）。
- 总开关切换后**不必重启**：`hud_terrain_drawn()`（`draw_panels` 每帧开头调用）比较上一帧的模式，变了就应用一次。
  第一次调用只记录状态，不动玩家已有的原版权栏宽度。
- F9 的 Layout 页签已删除，原因与当前 F9 页签列表见 §C.10。

**迁移说明（写进这里，不另立文档）**：原版的侧栏相关选项（`SIDEBAR_POSITION`、`SIDEBAR_SPACERS`、
`toggle_panel_adm` 的侧栏开关、`hud_probe.json` 里的 `sidebar_hidden`）在现代 UI 下**不再起作用**——
`sidebar_hidden` 字段仍会读写以兼容旧档，但值不再影响显示。要拿回原版侧栏，关掉总开关 `USE_MODERN_UI_SHELL`。

模块页签与内容开关（11-29 新增）：

13. 每个模块页签的「显示」「透明度」「内容缩放」即时生效；透明度拖到 100% 时只剩文字与框，
    写回 `modules.<id>.bg`。
14. 内容缩放拖到 50% / 200% 时该模块内文字与行距变化、矩形不变；相邻模块的字号不受影响。
15. 逐项关掉内容开关，对应内容消失；矩形不自动缩回；重新勾选立即恢复。
16. 按住 Tab：战斗模块旁出现护甲数值窗口（四列钝/斩/刺/弹 × 六部位），载具模块旁出现
    安全速度/最高速度、噪音与引擎、故障、油箱窗口；松手消失，鼠标点击可穿透窗口。
17. 战斗页「护甲数值」与载具页「透镜」两个开关关掉后，按 Tab 不再出现对应窗口。

环境：

18. 1920x1080 与 2560x1400 各开一次；S=16 与 S=26 各开一次。

### D.7 当前未决

1. **工作区快照或提交**：实验已获授权，提交仍按项目纪律单独确认；
   用户只提交源码，编译与 release 由他人完成。
2. **HUD 在游戏结束画面、角色创建、主菜单切换时的行为**：未测，不属于已通过手测的范围。

已了结的旧问题：D 方案验收通过后 HUD 已作为常驻功能继续开发；模块允许重叠，
编辑态点击某层即把它提到最前；实测没有半透明累积，B2 / C 的渲染层改造不需要。

### D.8 仍未验证

- 模块页签、透明度、内容缩放只由用户在 11-29 轻度试过，§6 的 13–17 未逐条核对。
- 额外透镜窗口（[docs/31 §13](31-侧边栏与HUD拆解.md)，战斗护甲数值与载具透镜）编译通过，
  未在游戏里看过：落点方向、会不会压住小地图或日志、护甲四列的列宽都未实测。
- 04:34 是否为精确回归点：无 git 历史，只有时间线与代码机制，无法二分。
- `hud_probe.json` 早期那份是否由手改产生：后来的版本已确认由 `save_layout()` 写入，
  但无法回溯最初那份。
- 04:34 那版是否做过 F9 手测：当时的 `debug.log` 只到加载完成；后续版本已手测通过。
- 两帧结构的帧时间：当时未测，后续实测单帧约 0.86 ms、约 8 次/秒，确认瓶颈在输入循环
  的 125 ms 超时而不是渲染开销。
- `render_texture()` 重建纹理后的混合模式：后来实机验证半透明正常，未复现问题。
- 小地图 ring 的素材来源与授权：仍未确认。

### D.9 参考

- HUD 源码：`tools/ui_hub/src/ui_shell_hud.cpp`、`tools/ui_hub/assets/hud_ring.png`。
- 补丁：`tools/ui_hub/patch_src.py:1750-1800,1864-1918,1928-1992`。
- 渲染路径：`src/sdltiles.cpp:540-575`、`src/ui_manager.cpp:359-476`、
  `src/cata_imgui.cpp:576-590`。
- ImGui：`src/third-party/imgui/imgui.cpp:4596,5263-5273,5754-5790,9746-9777`。
- 原版小地图：`src/pixel_minimap.cpp:383-402,512-525`。
- CCB 对照：`src/ui_manager.cpp:554-558`、`src/ui_shell.cpp:105,174-205`、
  `src/mouse_button_capture.h`、`src/cata_imgui.cpp:732-746`、
  `src/sdltiles.cpp:6955-6973,7303-7373`（路径均在 `.dev/ccb-master/`）。
- 文档：`docs/15`、`docs/24`、`docs/31`、`本文 §B`、`本文 §C`。


## E. 模块总表：模块与落点、透镜键、各模块规格、编辑页、外观约定

本文固定新版 HUD 的模块清单、落点与默认尺寸，以及"常驻 / 透镜 / 壳页面"三层信息的归属。
模块内部的具体条目，在该模块开始实现时再讨论，本文不预先空谈。

### E.1 原则

- 新 UI 在设计上**没有侧栏**。经典侧栏的隐藏只是过渡手段，不再作为"某个界面只在侧栏隐藏时出现"的条件。
- 中间横向区域留空，保证主要视野；信息按左"角色状态"、右"世界信息"两条竖列分布。
- 常驻尺寸克制，默认宽度从 10S 起；玩家需要更长/更宽时在 F9 编辑模式里拖，写进 `hud_probe.json`。
- 三层归属：
  - **常驻**：每回合会变、战斗或移动时要一眼看到的。
  - **透镜**（按住 Tab）：变化间隔长，或需要完整列表才看得懂的。
  - **壳页面**（人物页等）：需要表格、翻页、搜索的。

### E.2 模块与落点

| id | 模块 | 位置 | 默认尺寸 | 职责（粗粒度） | 状态 |
|---|---|---|---|---|---|
| `body` | 身体 | 左上 | 11S × 9.5S | 身体轮廓（只表达健康）、Tab 透镜（规格见 §7） | 已实现 |
| `combat` | 战斗 | 左中 | 16S × 内容高 | 持握、武术+增益、速度/耗时/声音、护甲 6 部位，Tab 透镜给护甲数值（§6 / §13） | 已实现 |
| `needs` | 生命与需求 | 左下 | 12S × 内容高（约 10S） | 体态/运动强度、状态词格、体力与资源条 | 已实现（规格见 §5） |
| `minimap` | 小地图 | 右上 | 10.5S × 12S | 像素小地图、四角、威胁点、Tab 透镜 | 已实现 |
| `log` | 日志 | 右中 | 18S × 9S | 消息流（规格见 §4） | 已实现 |
| `vehicle` | 载具 | 右下 | 10S × 3 行 | 仪表：名称/状态、方位/巡航、燃料/总重，Tab 透镜窗口（§8 / §13） | 已实现 |

默认锚点（S = 字体高，W/H = 显示尺寸）：

- 身体 `(12, 12)`；战斗 `(12, 0.40H)`；生命与需求底边贴 `H - 12`，高度随内容向上长；
- 小地图 `(W - 10.5S - 12, 12)`；日志 `(W - 18S - 12, 0.36H)`；载具 `(W - 10S - 12, H - 4S - 12)`，
  高度随内容长，底边不动。

```
┌──────────────────────────────────────────────┐
│ 身体（白模）                      小地图      │
│                                              │
│ 战斗（左中）                      日志（右中）│
│                                              │
│ 生命与需求（左下）                             │
│                                  载具（右下） │
└──────────────────────────────────────────────┘
```

现有 `widget` 探针模块不再占布局位置：转为默认隐藏的兜底模块，用于渲染未归类的 mod widget。
资源类 widget（`mana` / `power` / `custom`）在生命与需求底部成条，规格见 §5。

### E.3 透镜键

`Space` 是全局透镜键：按住时各模块显示自己的透镜内容，松开恢复
（`IsKeyDown( ImGuiKey_Space )`，输入状态为文本输入时不触发）。

- 小地图透镜：地点、风、光照、月相、附近单位明细、领地、坐标、载具燃料（见 [docs/31](31-侧边栏与HUD拆解.md)）。
- 身体透镜：部位血条 + 部位伤情图标 + 底部汇总（角标计数）+ 右侧增量卡片（血量/累赘/保暖）
  + 效果清单（名字/强度/剩余时间），见 §7.1。
- 战斗透镜：护甲数值，四列（钝/斩/刺/弹）× 六部位，另开窗口，见 §13。
- 载具透镜：安全速度、最高速度、噪音、引擎状态、故障名、各油箱余量，另开窗口，见 §8 / §13。

判定"该不该常驻"时用 §1 的三层归属；需要表格/翻页的内容不放 HUD。

### E.4 日志模块规格（已实现，悬停交互待实测）

位置右中，默认 18S × 9S（约 7 行），可拖动/缩放。做成"博德之门 3 消息栏"式：静置不挡视野，交互时才显形。
实现于 `tools/ui_hub/src/ui_shell_hud.cpp` 的 `draw_log()`：不用 ImGui 子窗口，自己维护
滚动位置与滚动条（悬停时要动态开关 `NoInputs`，子窗口的滚动条宽度会让折行在悬停瞬间重排）。

| 状态 | 背景 | 边框/滚动条 | 鼠标 |
|---|---|---|---|
| 静置（指针不在其上） | 完全透明 | 无 | 穿透 |
| 悬停 | `(0,0,0,0.55)` | 1px 边框 + 纵向滚动条 | 接管滚轮与滚动条拖动 |
| 上滚过 | 保持悬停外观 | 同上 | 停止自动跟随，显示「↓ N 条新消息」 |
| 新消息且未上滚 | 透明（若未悬停） | 无 | 自动滚到底 |
| 壳页面之上（背包等） | 透明 | 无 | 被动覆盖，点击穿透、不滚动 |

- **交互归日志**：正常游玩时指针进入日志矩形，该矩形内的地图点击（预移动/自动走）归日志，
  不再传给地图。原版侧栏同样占用这块区域，所以最坏情况不比原版差；代价由日志尺寸控制。
- **颜色**：消息类型色固定（`msgtype_to_color(type,false)`），按行龄压暗——最新 2 行 100%、
  其后 8 行 70%、更老 40%；不依赖 `curmes`。冷却期消息与超过 TTL 的消息照原版侧栏跳过。
- **文本**：剥掉内嵌色标，用类型色绘制；保留 `x N` 折叠；时间列 `HH:MM` 压暗显示。
- **滚动**：滚轮一格滚一行；快速滚动用拖动滚动条。滚动单位是**折行后的行**，不是消息条数。
- **上限**：跟随 `MESSAGE_LIMIT`（默认 255），HUD 只回看这 255 条折出来的行；不改该选项。
- **换行**（已修）：旧实现把父窗口的内容宽度当折行宽度、又强制横向滚动条，导致折行后仍溢出。
  现在改成按像素逐字折行（`fold_by_pixels`）：引擎 `foldstring` 以字符格数计宽，CJK 一格占两列，
  用像素宽除以空格宽会高估容量，中文行会溢出近一倍。滚动条宽度恒定预留，指针进入日志时不重排。
- **时间列**：宽度按当前时间格式的实际字符串算（24h 是 `HH:MM:SS`，12h 还带 AM/PM，
  military 是 `HHMM.SS`），折行与绘制共用同一份宽度；旧实现固定按 `00:00` 算，
  秒数与消息文字会叠在一起。
- **标点**：断行点正好落在收尾标点前时，把标点前一个字一起移到下一行，避免「。」独占一行。
- **数据接口**（已加）：`Messages::recent_log_entries()`（`patch_src.py` 补丁）返回
  `(时刻, 文本, 类型, 冷却隐藏, 超 TTL)`，`Messages::recent_messages()` 保持原样。
- **实现细节**：行高 `GetTextLineHeight() + 2`；文字按类型色 + 行龄 alpha 用 draw list 直接画，
  固定 0.55 的 1px 底影保证老行在亮地形上仍可读；「↓ N 条新消息」提示条可点击回到最新。
- **翻译**：新文案 `↓ %d new messages` 已加入 `tools/ui_hub/l10n/zh_CN.po`（ui_shell context）。

### E.5 生命与需求模块规格（已实现）

位置左下，默认宽 12S，高度按内容自适应（约 10S 起，底边固定向上长，不裁切）。
实现于 `tools/ui_hub/src/ui_shell_hud.cpp` 的 `draw_needs()`。

原则：**有上限、线性消耗的量用条；梯级状态用词**。
状态词与颜色全部来自 `display::*_text_color`（`.dev/cdda-v79/src/display.cpp`），
与原版侧栏一致，中文取自游戏自带词表；HUD 只做排版。

#### E.5.1 顶部一行

姿态 + 移动模式 + 运动强度，空格分隔（不用 `·`），如 `站立 行走 中度`：

- 姿态：站立 / 蹲伏 / 匍匐。站立时再补移动模式（行走 / 奔跑）；
  蹲伏、匍匐时移动模式名本身等于姿态，只写一次（用 `move_mode::name()` 的官方译名）。
  只看 `is_prone()` / `is_crouching()` 会把「走」和「跑」都显示成站立。
  `data/json/move_modes.json`：移动速度 ×1.0 / ×2.0 / ×0.5 / ×0.2，音量 ×1.5 / ×0.5 / ×0.2，
  奔跑耐力消耗 ×7。
- 运动强度：`display::activity_text_color()` → 无 / 轻度 / 中度 / 重度 / 剧烈 / 极度，
  是**上一回合的实际活动负荷**，不是当前姿态。
  空闲（瞬时等级 1.0，对应「无」）时只写移动模式，不画「· 无」。

当前持续动作**不显示**：原版是屏幕顶部的等待弹窗（`player_activity::get_progress_message()`，
`do_turn.cpp:705`），HUD 不重复。

#### E.5.2 状态网格（2 列 × 5 行，固定 10 格）

| 格 | 数据源 | 中性态 |
|---|---|---|
| 食物 | `display::hunger_text_color` | 原版空串 → 暗色「正常」 |
| 水分 | `display::thirst_text_color`（内部用 `get_instant_thirst`） | 同上 |
| 睡眠 | `display::sleepiness_text_color` | 同上 |
| 疼痛 | `display::pain_text_color`（Character 重载） | 同上 |
| 体温 | `display::temp_text_color`（最热/最冷部位） | 舒适 |
| 劳累 | `display::weariness_text_color` | 正常 |
| 心情 | `display::morale_face_color`（ASCII 表情） | — |
| 健康 | `display::health_text_color`（隐藏值） | 感觉还行 |
| 专注 | `get_focus()` 数字 + 原版 4 色（90-110 不染色） | 100 |
| 辐射 | 见 §5.4；无仪器时**整格不画**，格线不跳 | —— |

- 标签不用「饥饿 / 口渴」：状态词条本身就叫「饥饿 / 口渴」（`"Hungry"`→饥饿、`"Thirsty"`→口渴），
  会出现「口渴 口渴」。所以用资源向的「食物 / 水分」。
- 值过长时按像素截断加省略号，不压到右列。
- 格子位置固定，中性态也显示，避免整行跳动。

#### E.5.3 资源条（单列，文字压在条上）

名字靠左、数值靠右，都画在条上（带 1px 底影）。不限条数，条多了模块向上长。

| 条 | 显示条件 | 填充 | 条上数值 |
|---|---|---|---|
| 耐力 | 常驻 | `get_stamina()/get_stamina_max()` | 百分比 |
| 负重 | 常驻（可开关），排在耐力后 | `weight_carried()/weight_capacity()` | **实际/上限 + 单位**（`display::carry_weight_value_color`，跟随游戏单位设置，中文显示「千克」） |
| 电力 | `u.has_max_power()` | 电量/上限 | `display::power_text_color()`（mJ/J/kJ 自动换单位） |
| 魔力 | 存在 `mana`+`max_mana` widget | 当前/上限 | `当前/上限`（原版 `custom_mana_total_num_layout` 的写法） |
| mod 资源 | `var: custom` 的 widget | 值/`custom_var.range` 末项 | `当前/上限` |

- 数值形态跟原版：电力用原版的带单位字符串，负重用「实际/上限 + 单位」，魔力用「当前/上限」，
  mod 资源也用「当前/上限」（原版 mod 文字是「当前  Max: 上限」，条上压成紧凑写法）。
  **耐力是唯一例外**：原版侧栏只有字符条（`stamina_graph`）、没有数字，所以这里用百分比。
- 颜色：电力取 `power_text_color` 的色，负重取 `carry_weight_value_color` 的 5 档色（按 25/50/75/100% 分档），
  魔力与 mod 资源取 `widget::value_color()`（模块声明的 `colors`/`breaks`），耐力按 5 档比例配色。
- `W_DISABLED_WHEN_EMPTY` 且值为 0 的资源不画（例如吸血鬼血量）；其余 0 值也画。
- **编辑页**（F9）有「资源」勾选区，逐个开关，默认全开；开关存 `hud_probe.json` v3 的
  `"resources": { "<widget id>": bool }`。

#### E.5.4 辐射

照原版 `rad_badge_desc`（`data/json/ui/radiation.json:86-104`）的规则：

- 只在**穿戴或手持带 `RAD_DETECT` 标志的装备**时显示（原版就是 `rad_badge`）。
- 数值取该物品自己的 `irradiation`（`talker_character.cpp:881-890`），不是角色隐藏剂量。
- 6 档：绿/蓝/黄/橙/红/黑（阈值 0/30/60/120/240/500，同 `output.cpp:2838-2845`）。
- 不显示环境辐射；盖革计（`geiger_off/on`）与仿生 `bio_geiger` 不触发。
- 原版 `rad_badge_color` 的 orange 档在中文里撞上水果词条（`zh_CN.po` 把 `"orange"` 译成「橙子」），
  HUD 用自己的 `ui_shell` 词条绕开。

#### E.5.5 限制

- 没有 widget 声明的 mod 资源不会出现（契约就是 widget JSON）。
- 资源发现规则：`var` 为 `mana/max_mana/power_percentage/custom`，跳过 `layout/text/clause/symbol/legend`，
  同名 label 只取第一个。
- 负重已进模块（§5.3），可单独开关。

### E.6 战斗模块规格（已实现）

位置左中，默认宽 16S，高按内容（标题 + 行数），向下长。实现于 `tools/ui_hub/src/ui_shell_hud.cpp` 的 `draw_combat()`。

**物品名取色（批次 67 修）**：持握/护甲这类物品名串自带颜色标签，但标签**不在开头**——
`weapname()` 形如 `"Glock 19 (<color_c_white>17/17</color>)"`（`character.cpp:8104-8138`，
`colorize()` 生成的是注册名 `c_white`）。`get_color_from_tag()` 只认"以 '<' 开头"
（`color.cpp:719-721`），整串传进去就落 `non_color_tag`，返回默认 `nc_color()`
（pair 0 → 调色板 0 号 = 纯黑），整行武器名黑得看不清（用户 2026-12-09 报告）。
现在 `value_color()` 从第一个 `'<'` 起解析并校验 `open_color_tag`，否则回退正文色；
一行只能一种颜色，原版"名字浅灰 + 弹药白"的分段做不到（要分段得走 markup 解析）。

| 行 | 内容 | 来源 |
|---|---|---|
| 1 | 持握（射击模式、剩余弹药都在这一串里） | `u.weapname()`（`character.cpp:8055-8069`） |
| 2 | 武术架势（无则「无」） | `martial_arts_data->selected_style_name()` |
| 3 | 武术增益，单行 ` | ` 分隔，没有则不占行 | `u.get_effects()` 中 `mabuff:` 前缀的 `disp_name()` |
| 4 | 速度 · 耗时 · 声音 | `get_speed()` / `run_cost( 100 )` / `u.volume` |
| 5-10 | 护甲六部位，**一行一个部位**（头、躯干、手臂、腿部、手部、脚部） | `u.worn.get_armor_display( bp )`（`character_attire.cpp:2594-2602`） |

- **速度**：回合制行动点基准，100 正常。换算 `base_moves = run_cost × 100 / get_speed()`（`game.cpp:10951`），
  速度越高同一个动作消耗的行动点越少，不只影响移动。
- **耗时**：当前地形/姿态下走一步的行动点（基准 100，趴下 500-600，`widget.cpp:739-742`）。
- **声音**：`Character::volume`，每回合清零（`do_turn.cpp:769`），累计本回合脚步/动作/开枪的噪音，
  决定怪物听觉能否发现你。
- **护甲**：每部位一行，只显示该部位**最外层**那件装备的名称（`outfit::get_armor_display`），
  物品名后面的 ` > 内容物` 是容器后缀，绘制前截掉；带原版 `++` 损坏前缀，
  颜色取物品名里的颜色标签，列宽不足按像素截断加省略号。两列排版会把长物品名截得太狠，用单列。
- 除护甲外的装备细节（累赘、保暖、潮湿、各层穿着）不进 HUD，去人物页看。
- 行数 9-10（增益 0-1 行），高度约 9-10S，随内容变。
- 护甲数值（按伤害类型累计的防护值）不进常驻行：六部位 × 四种伤害是 24 个数字，塞进来会把
  装备名挤掉。按住 Tab 另开透镜窗口，规格见 §13。

### E.7 身体模块规格（已实现）

左上角，默认 11S × 9.5S。目的只是"一眼看健康"：轮廓常驻，按住 Tab 才展开数值与伤情。

#### E.7.1 轮廓

- 不再用代码画几何人体，也不再铺原版 bodygraph 字符方格：直接用美术剪影贴图。
- 素材是 Wikimedia Commons 的两张公共领域剪影：男性 `File:Human body silhouette.svg`，
  女性 `File:Female shadow.svg`（作者 Mikael Häggström）。光栅化到 1280px 后由
  `tools/ui_hub/make_body_masks.py` 离线切成 6 块部位掩膜，脚本里两套参数分开（切分高度、
  血条带宽都不同），源头文件一并留在 `tools/ui_hub/assets/`。来源与作者记在
  `tools/ui_hub/assets/BODY_SILHOUETTE_LICENSE.txt`。
- 按 `Character::male` 选整套贴图，男女各 13 张，运行时同名不同性别，都在 `data/ui/`：
  `hud_body_<gender>_all.png`（整幅底图，画深色当描边）、
  `hud_body_<gender>_{head,torso,arm_r,arm_l,leg_r,leg_l}.png`（白色掩膜，按部位血量上色）、
  同名的 `_edge.png`（1px 外描边，只在部位报废时画）。
- 贴图随会话销毁：`hud_leave()` 释放两套贴图并清掉重试标记，下一次进入游戏由 `draw_body()`
  重新从 `data/ui/` 读取。读档、回主菜单再开新游戏都会走这条重建路径。
- 读取失败（缺图、贴图创建失败）按 1 秒节流重试，成功后自动恢复，不用重启；
  首轮失败打 `HUD body texture failed: <path>: <reason>`（`D_WARNING` + `D_MAIN`：release 下
  只有 `D_MAIN` 类与 `D_ERROR` 级进 `debug.log`，这里选前者，失败是降级不是崩溃），
  恢复时打 `HUD body textures recovered: <gender>`。一直读不到就退化为深色方块 + 身体标题，
  不阻塞 HUD 其余模块。
- 绘制顺序：底图铺深色 → 各部位掩膜上色（`AddImage` 的 tint = 血量色）→ 报废部位先画浅色描边再盖深色。
  面板里高度用满、宽度按贴图比例居中。
- 归一化锚点（血条位置）由切图脚本一起算出、写在 `draw_body` 里，两套图各一份。男性：
  头 (0.497, 0.081)、躯干 (0.498, 0.388)、右臂 (0.215, 0.374)、左臂 (0.785, 0.371)、
  右腿 (0.375, 0.751)、左腿 (0.653, 0.754)。女性：头 (0.522, 0.084)、躯干 (0.505, 0.357)、
  右臂 (0.135, 0.338)、左臂 (0.857, 0.336)、右腿 (0.334, 0.715)、左腿 (0.653, 0.713)。
  血条宽度同理各存一套归一化值（头/躯干/臂/腿各一个），乘实际绘制宽度得到像素长度。
- 上色仍只用 6 个有独立血量的主部位（手/脚/眼/口的伤害统一结算到 `main_part`，
  `src/character.cpp:8299-8303`）。血量色是**连续渐变**（`body_hp_color()`，按百分比在 7 个停靠色
  之间线性插值：0% 深红 → 15% 红 → 35% 橙红 → 55% 橙黄 → 75% 黄绿 → 88% 浅绿 → 100% 绿），
  不再按阈值跳色；=0 的部位另外画深色 + 浅描边。
- 剪影是固定姿势：变异肢体、不同体型都还是这张人形；部位分界是肩/髋处的直线切分，
  只有相邻部位颜色不同时才会看见接缝。

**常驻状态列（模块右边缘外侧，前景层，不受模块裁剪）**

- 前 6 项是部位伤情汇总：断 / 出血 / 咬伤 / 感染 / 包扎 / 消毒，出现几个部位就在右上角标几个。
- 之后是角色级持续效果：`Creature::get_effects()` 全量枚举，跳过 6 类部位伤情（已在上面汇总）、
  `sleep` / `lying_down` / `downed`（姿态由需求模块首行表达），以及没有显示名的标记效果（如 `hunger_blank`）。
- **图标 = 效果显示名的首字，颜色 = `effect_type::get_rating()` 对应的游戏消息色**
  （`src/effect.cpp:610`；和日志的类型色同一套），名字取 `effect::disp_name()`（原版状态页同一个名字）。
  因此 **mod 新加的效果不需要任何适配**：只要照常写 `name` / `rating`，就会以「首字 + 对应颜色」出现。
- 同一效果挂在多个部位时合并成一个图标并标数量；排序按 坏 → 混合 → 警告 → 中性 → 信息 → 好，
  同档按名字排。一列放不下时向右换第二列，不往屏幕外长。
- 透镜里的「效果」卡片列全名、强度（xN）、剩余时间（永久的效果写「永久」），
  这是 mod 效果唯一能读到完整名字的地方；条目超过一屏会显示 "+N"。

**未做**：专用图标（现在全部是首字占位，没有美术图标来源，mod 也没有统一图标约定）。
#### E.7.2 待定 / 可继续优化

- 报废部位用"深色填充 + 浅描边"；真实受伤状态没实测过（只用临时构造成了 0 血预览）。
- 剪影姿势固定；变异肢体、体型变化没有对应素材。
- 部位分界（肩、髋）是直线切分，相邻部位颜色差大时能看出接缝，需要的话可以改用羽化过渡。

### E.8 载具模块规格（已实现）

右下角，默认 10S × 3 行，高度按内容向上长（底边不动）。**视界里没有载具时整块不出现**，
编辑态留一行「无载具」占位，好让玩家把模块拖到想要的位置。

- 载具取 `display::vehicle_driven( u )`（`display.cpp:132-139`）：远程控制载具时
  `u.in_vehicle` 为假，但方位/巡航/燃料同样有值；原版 widget 的三个载具值也走这个函数。
- 常驻三行：
  1. 载具名（`vehicle::name`，建车时取自原型名）。打滑、自动驾驶、跟随、巡逻只在为真时
     追加标记，正常行驶不占宽度。
  2. 方位 + 巡航：复用 `display::vehicle_azimuth_text()`（`90°`）与
     `display::vehicle_cruise_text_color()`（`目标 < 当前 mph`，颜色按 `strain()` 分四档：
     <=0 淡蓝、<=0.2 黄、<=0.4 淡红、否则红）。
  3. 燃料 + 总重：`display::vehicle_fuel_percent_text_color()`（`12 %`，<10 红、<25 黄）
     与总重的整数千克（`convert_weight` 取整 + `weight_units()`，`1082 千克`；两位小数
     在常驻行里既放不下也没意义）。熄火、纯肌肉、永动引擎时燃料百分比是空串，这一段
     整段不写，不拿 0% 冒充。
- 透镜（**独立窗口**，不在模块矩形内加行，见 §13）：
  - 安全速度、最高速度**各占一行**。两个值合成一行时最高速度会被截断（10S 宽度不够，
    实际截图里只剩「最高速度 ...」）；按 `USE_METRIC_SPEEDS` 换算。
  - 噪音 + 引擎是否运行。
  - 故障名：遍历 `part_count()` 取 `part(i).faults()`，跳过 `removed` 部件。
  - 油箱：`fuels_left()` 的每种燃料按 `fuel_left * 100 / fuel_capacity` 写成百分比。
    原始值是充能数（汽油 `60000`），玩家读不出含义；原版油箱指示器同样按百分比显示
    （`vehicle_display.cpp:412-424`）。
- 故障与油箱一行排完，不换行；透镜窗口宽度按最宽的一行量，所以模块被拉窄也不会全是省略号。
  模块矩形不因透镜变高：右下角的模块向上顶到日志底边就无处可长（当前布局里两者只差 14px）。
- 颜色：名称 0.96 亮、次值 0.88 灰、标签 0.52 灰；打滑与故障红、自动驾驶青。
- 模块以 id `vehicle` 注册进 `g_module_defs[]`，位置/尺寸/显隐照常存 `hud_probe.json`。

### E.9 模块页签与内容开关（编辑页）

F9 面板一个模块一个页签，顺序同 `g_module_defs`：布局、身体、战斗、小地图、需求、
小部件、日志、载具。每个模块页签内自上而下是：**显示**勾选框、**透明度**滑条、
**内容缩放**滑条，随后按内容分组列一组缩进勾选框，最后是该模块独有的设置
（需求的资源条开关、小部件的选择器与过滤框、小地图的四角开关）。原先汇总所有模块的
「模块」页已取消，资源条与小部件选择也随各自模块搬到对应页签。

开关存 `hud_probe.json` 的 `modules.<id>.opts`，**缺省全开**，所以旧配置不需要迁移。
分组只列真正画得出来的内容，不预留「以后可能有用」的项。

| 模块 | key | 控制的内容 |
|---|---|---|
| `body` | `status` | 右外侧的部位伤情汇总（断/出/咬/感/包/消） |
| `body` | `effects` | 右外侧的持续效果图标 |
| `body` | `lens` | 按住 Tab 的透镜（血条/伤情字/增量卡片/效果清单） |
| `combat` | `stance` | 持握、武术架势、武术增益 |
| `combat` | `economy` | 速度/移动耗时/声音一行 |
| `combat` | `armor` | 护甲六部位（最外层装备名） |
| `combat` | `lens` | 护甲数值透镜窗口（钝/斩/刺/弹 × 六部位） |
| `needs` | `posture` | 首行姿态与运动强度 |
| `needs` | `grid` | 状态词格（2 列 × 5 行） |
| `needs` | `bars` | 资源条（负重/电力/魔力/mod 与体力）；单条开关仍在「资源」区 |
| `vehicle` | `identity` | 载具名与状态标记 |
| `vehicle` | `heading` | 方位与巡航 |
| `vehicle` | `mass` | 燃料与总重 |
| `vehicle` | `lens` | 载具透镜窗口（安全/最高速度、噪音与引擎、故障、各油箱） |
| `log` | `time` | 时间戳列（关掉后折行宽度整条还给正文） |

- 关掉内容后模块矩形**不会自动缩回**（只长不缩，和需求/战斗模块原有行为一致），
  空出来的位置在 F9 里拖一下尺寸即可。载具四组全关时不画空框（编辑态除外），
  日志的时间戳关掉后由 `g_log_cache_time` 进重排键，下一帧就生效。
- 小地图与 widget 没有这一组选项：它们的内容选择在各自页签的设置区（小地图四角、
  widget 选择器）。
- **内容缩放**：`modules.<id>.scale`，滑条范围 50%–200%，缺省 100%，写盘后重启仍在。
  它只放大模块内部的字号与随字号走的间距（身体的血条/伤情字/透镜字号、需求与战斗的
  行高与列宽、载具的行高、日志的字号与折行宽度、小地图的角落文字、widget 的字号），
  **模块矩形不跟着变**——矩形归边框拖拽，两者互不代劳。实现上每个模块窗口在
  `ImGui::Begin` 之后调用 `ImGui::SetWindowFontScale( m.scale )`，于是走
  `ImGui::CalcTextSize` 的测量（日志折行、小地图方位字、widget 排版）自动跟着变；
  在 `Begin` 之前就要用字号算尺寸的模块（身体/战斗/需求/载具）显式写
  `const float s = S0() * mod_scale( "<id>" )`（`S0()` = `FontBaseSize`，因为 `End()` 不复位
  `g.FontSize`）。日志的缩放值进重排键（`g_log_cache_scale`），
  改完下一帧就重新折行，不用等下一条消息。
- 缩放到 200% 时内容可能超出当前矩形：需求/战斗/载具按内容加高，日志在固定高度里滚动，
  身体与小地图只放大叠加文字、轮廓与地图仍按矩形铺满，所以这两块放大后显得更挤。

### E.10 模块外观约定

- **所有模块都不画标题**（和小地图一致）：标题行取消后内容从窗口上内边距直接开始，
  模块靠位置/内容辨识；编辑页改由一个模块一个页签、页签名就是模块名。
- 有框模块（身体、需求、战斗、载具、widget）不再用 ImGui 的 1px 直角边框，
  改由 `draw_module_frame()` 自绘：7px 圆角、深色玻璃底（alpha 每模块独立，默认 0.78，
  压在亮地形上仍可读）、顶部 1px 高光、内外两层细描边（外暖灰、内白 alpha 18）。
- **每个模块的底板透明度在设置面板里单独调**：F9 的模块页签里是
  0–100% 的**透明度**滑条（100% 全透明、0% 完全不透明，显示值是 `1 - bg_alpha`），
  改的是 `hud_module::bg_alpha`，退出编辑写进 `hud_probe.json` 的 `modules.<id>.bg`。滑条不跟着模块走，避免挡住模块本体，
  也避免每个模块顶部多一行。小地图的圆环外接方形底色、日志的悬停底色也读同一个值
  （默认分别 0.67 / 0.55）。
- **设置面板是固定尺寸 + 页签 + 每页内部滚动**（布局 + 每个模块一页），
  选项再多也不会把窗口撑出屏幕。配色改成 HUD 的灰调（不再用 ImGui 默认蓝）。
- 文字亮度分三层：正文/标签 0.88 灰、次要值 0.75 灰（原版词条色）、分隔点与弱提示 0.52 灰；
  `ImGuiCol_TextDisabled` 统一压到 0.62（默认 0.5 偏暗）。
- 无框模块（小地图、日志）自绘各自的底板/悬停底，不受这条影响。

### E.11 待做顺序

1. 日志：已完成换行修复、数据接口、透明/悬停/滚动/跟随；悬停与滚动条拖动待真实游玩实测。
2. 生命与需求：已按 §5 实现（状态词格 + 资源条 + 负重 + 编辑页资源开关）。
3. 战斗：已按 §6 实现（持握/武术+增益/速度/耗时/声音/护甲），护甲数值走 §13 透镜窗口；
   武术增益行尚无实战数据。
4. 载具模块：已按 §8 实现（常驻三行），透镜走 §13 独立窗口；真实行驶中未测。
5. 身体模块的伤情图标行（与 buff/debuff 列表一起定）；透镜是否列全 12 部位待定。
6. mod widget 兜底模块（`widget`）默认隐藏（`reset_layout()` 里写 false），要用时在 F9
   的小部件页签打开。

### E.12 未验证

- 悬浮交互（日志矩形接管地图点击）没有在真实操作里验证过：测试环境的注入鼠标事件不进游戏
  （SDL 层就没有 `MOUSE_MOTION`），只能由真实游玩确认。
- 战斗模块：增益行（`mabuff:` 效果）在测试存档里没有可触发的架势增益，未见过真实渲染；
  护甲列在长物品名下的截断长度也只在这个存档的装备上验证过。
- 载具模块：常驻三行在测试存档里看过一次（静止、满油、无故障），行驶/熄火/自动驾驶/
  带故障四种状态仍未看过；故障名太长时的截断也没有实例。透镜改成独立窗口后还没看过。
- 模块内容开关：页签、缩放与开关在游戏里轻度试过（用户 11-29 反馈「其他轻度测试没什么问题」），
  但没有逐模块核对，50%/200% 的排版也没有截图对照。关掉内容后矩形不缩回是已知行为，
  没有做自动收缩。
- §11 第 4 项（载具）与 §9 开关表的中文文案靠 `zh_CN.po` + `install_testrun_lang.py`，
  未在游戏里逐个核对。
- 模块页签与内容缩放：编译通过，尚未在游戏里打开 F9 看过；八个页签能否在面板宽度内
  排下、滑条拖到 50%/200% 的实际排版、缩放后的日志折行与小地图角落字，都还没实测。
- 透镜窗口（§13）：编译通过，未在游戏里看过。窗口落在哪个方向、会不会压住小地图或日志、
  护甲四列在 100% 字号下的列宽、载具透镜的故障长名截断，都要实测；载具透镜里的故障与
  油箱两行在测试存档中一直是空行（无故障、满油），没有见过有内容的样子。

### E.13 额外透镜窗口（战斗护甲数值、载具透镜）

需要「按住 Tab 才看、而且塞不进模块矩形」的内容不在模块里加行，另开一个无框窗口。
载具模块在右下角，向上只剩十几像素，模块内加行会立刻顶出屏幕；战斗模块在左中，
24 个护甲数字会把装备名挤掉。两边共用一套窗口构造。

- 实现：`begin_lens_window( id, module_id, content_w, content_h )` / `end_lens_window()`
  （`tools/ui_hub/src/ui_shell_hud.cpp`，`end_module()` 之后）。窗口位置每帧现算，
  **不写 `hud_probe.json`**，也不进 F9 的模块页签列表——它不是模块，没有独立的尺寸/透明度/
  缩放设置：字号跟随所属模块的 `modules.<id>.scale`，底色跟随所属模块的 `bg_alpha`。
- 放置：候选方向按「下 → 上 → 右 → 左」试，顺序由模块中心相对屏幕中心的主轴决定
  （模块偏向哪边，就先往屏幕中间那侧放）。每个方向先把窗口 clamp 回屏幕内边距 12px，
  再算它与「其它可见模块矩形 + 本帧已放置的透镜窗口」的重叠面积，取重叠最小的方向；
  严格更小才替换，所以并列时按中心方向优先。
- 位置只由模块矩形与屏幕决定，没有「每个模块自选方向」的设置：方向设置多一项配置，
  收益只是个别布局下的微调，而避让已经能处理贴边的情况。
- 窗口无标题、不可拖动/缩放、不写 ini（`NoSavedSettings`）、不接收输入（`NoInputs`），
  但每帧 `BringWindowToDisplayFront`，所以压在别的模块上时不会被遮住；框用
  `draw_module_frame( bg_alpha )` 自绘，和普通模块同一套外观。
- 战斗：`draw_combat_armor_lens()`，表头四列 `钝/斩/刺/弹`（伤害类型 `bash/cut/stab/bullet`），
  一行一个部位（头、躯干、双臂、双腿、双手、双脚，与战斗模块常驻的六行同序）。
  数值取 `Character::get_armor_type( damage_type_id, bodypart_id )`，已经包含穿着层、仿生、
  突变与部位自身防护，与物品信息里的防护条目同源。零值用弱色，数字右对齐。
- 载具：`draw_vehicle_lens( vehicle &, map & )`，安全速度与最高速度各一行、噪音与引擎、
  故障名、各油箱百分比。窗口宽度按最宽的一行量，模块被拉窄时透镜里不会只剩省略号。
- 开关：`modules.combat.opts.lens` 与 `modules.vehicle.opts.lens`，缺省开。关掉后按 Tab
  不再出现窗口；`lens` 与常驻内容互不影响（`combat.opts.armor` 只管装备名那一列）。


## F. 事实归属

| 内容 | 权威位置 |
|---|---|
| 当前进度 / 手测状态 | `docs/15` §2 侧边栏与 HUD |
| 跨页契约 / 尺度 / 引擎坑 | `docs/24` |
| 透镜键 `Tab` 的设计理由 | `docs/46` §C |
| HUD 持久化 `config/hud_probe.json` version 3 | 源码为准 |

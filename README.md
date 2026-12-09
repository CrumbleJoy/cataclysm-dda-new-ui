# Cataclysm DDA 0.I-1 · 新 UI（干净基底）

A clean Cataclysm: Dark Days Ahead **0.I-1** source tree with a modern ImGui UI shell.

> 上游项目：[CleverRaven/Cataclysm-DDA](https://github.com/CleverRaven/Cataclysm-DDA)
> 本仓库是 UI 改造分支，与 CleverRaven 无隶属关系；玩法内容、数据与许可归上游及贡献者。

## 1. 这是什么

本仓库把一套现代 ImGui 界面壳移植到 **0.I-1**，作为 0.I 分支上的最终新 UI 基线。
目标有三个：

1. 在 0.I-1 上提供完整可编译的新 UI，而不是继续维护 0.I 的补丁生成树。
2. 给 CCB 等整合包一个可直接拉取的干净源码基底，由整合包作者自行叠加 mod、图像、音效与存档。
3. 修改尽量止于**界面、输入、序列化与取数钩子**，不改 data 的玩法数值与内容平衡。

上游基线：**0.I-1**，tag/commit `7b2efa5`。相对 0.I（`79ff3527`）是纯前进
（ahead 39 / behind 0），不是换分支。

## 2. 修改面

以 0.I-1 干净源码为基准，本仓库的差异是：**新增 16 个文件、修改 61 个文件、删除 0 个**。
数据面：**修改 1 个文件、新增 32 个文件**。

### 2.1 新 UI 外壳（新增 16 个）

```
src/ui_hub.cpp/.h
src/ui_shell.cpp/.h
src/ui_shell_inv.cpp          背包、载具页与壳内共用交互
src/ui_shell_char.cpp         人物页
src/ui_shell_craft.cpp        制作页
src/ui_shell_construct.cpp    建造页
src/ui_shell_map.cpp          地图页
src/ui_shell_faction.cpp      派系页
src/ui_shell_hud.cpp          侧边栏、HUD、tooltip/透镜
src/ui_shell_cell.cpp         格/区域相关界面
src/ui_shell_text.cpp         文本与排版
src/ui_shell_icon.cpp/.h      物品图标
src/ui_shell_markup.cpp/.h    行内标记解析
src/mouse_button_capture.h    鼠标捕获辅助
```

覆盖的页面与交互：背包、人物、制作、建造、地图、任务、派系、帮助、载具总览；
世界层侧边栏/HUD、悬停 tooltip、Tab 透镜、鼠标拖拽视野、右键菜单、键位页，以及
`USE_MODERN_UI_SHELL` 总开关。页面切换用 Tab / Shift+Tab；关闭总开关时回退原版界面。
F9 另有 **Arrows** 页：给屏幕外但仍可见的生物在屏幕中心圆环（直径约 0.9 屏高）上画方向箭头
（敌对红、友好绿、其余白）；快捷栏可见时圆环收缩避让。Tooltip/Arrows/Hotbar 三页都有 Show
开关，透明度统一为 0–100%（数值越大越透明），缩放统一为百分比；参数存 `config/hud_probe.json`
的 `tooltip` / `offscreen_arrows` / `hotbar_*`。

### 2.2 引擎接线（修改 61 个）

不新增玩法，只加页面需要的取数、输入接管、序列化与绘制钩子。主要类别：

- **UI 框架与输入**：`cata_imgui.*`（manual window、hide_ui、字体图集范围）、
  `input.*`/`input_context.*`（鼠标移动回调）、`ui_manager.*`、`uilist.cpp`、
  `popup.*`、`output.*`、`widget.cpp`、`panels.*`（侧栏宽度）、`sdltiles.cpp`、
  `messages.*`、`help.*`、`overmap_ui.*`、`live_view.*`、`path_info.*`、`main.cpp`、`version.h`。
- **游戏与页面接线**：`game.*`、`handle_action.cpp`、`game_inventory.*`、
  `inventory_ui.*`、`uistate.h`（每存档 UI 状态）、`character.*`、`character_attire.*`、
  `character_martial_arts.*`、`activity_actor.cpp`、`bionics.cpp`、`construction.*`、
  `do_turn.cpp`、`faction.cpp`、`morale.*`、`mutation.cpp`、`npc.h`、`ranged.cpp`、
  `cata_tiles.*`（载具部件子图）、`veh_interact.*`（安装/修理活动入口）。
- UI 内部设置存 `config/ui_shell.json`；游戏 options 只增加 `USE_MODERN_UI_SHELL` 一个总开关。

### 2.3 数据、素材与文案

- `data/raw/keybindings.json`：加入 UI 动作与新默认键位（修改）。
- `data/raw/keybindings/modern.json`：现代档键位（新增；原版档/现代档切换时各用一份）。
- `data/raw/keybindings/vehicle.json`：未改。
- `data/ui/`：人物轮廓（男/女底图、6 部位掩膜与描边）、小地图边框 `hud_ring.png`、
  素材许可与来源说明（新增 31 个文件）。
- `l10n/ui_shell_zh_CN.po`：UI 私有 gettext 上下文 `ui_shell` 的中文翻译；运行时合并进
  `lang/mo/zh_CN/LC_MESSAGES/cataclysm-dda.mo`，不改上游 `.po`。

### 2.4 构建

- `Makefile`：MSYS2 下改用 SDL2 系列 DLL 导入库，补 WebP/AVIF/JXL 依赖；上游 Makefile
  在 MSYS2 下会因静态 `SDL2_image`/`SDL2_mixer` 链接失败。
- `build-msys2.sh`：本仓库的一键构建脚本。用 `LOCALIZE=1 LANGUAGES=` 保留运行时
  gettext（发布包自带 `lang/`），但不在这里编译全量翻译，因此仓库可以不带 `lang/`。

## 3. 不包含什么

本仓库**有意不包含**：

- `gfx/`（图块集）、`data/sound/`（音效）、`lang/`（全量翻译与 `.mo`）；
- CCB 整合包的 mod、图像包、存档、玩家配置；
- 任何可执行文件、编译产物、DLL。

运行时从完整整合包或官方 0.I-1 构建复制这些资源；本仓库只保证源码、data、UI 素材、
键位与 UI 文案。

## 4. 构建

需要 MSYS2 + mingw64 的 g++、SDL2/SDL2_image/SDL2_mixer、lld、ccache。在 MSYS2 bash 中：

```bash
./build-msys2.sh
# 或
make MSYS2=1 TILES=1 SOUND=1 RELEASE=1 LOCALIZE=1 LANGUAGES= \
  BACKTRACE=0 ASTYLE=0 LINTJSON=0 RUNTESTS=0 CCACHE=1 \
  WARNINGS='-Wall -Wextra -Wno-error' VERSION='0.I-1_7b2efa5' \
  LD='g++ -fuse-ld=lld' -j16 cataclysm-tiles.exe
```

产物为 `cataclysm-tiles.exe`。通用编译说明见上游仓库的
[doc/c++](https://github.com/CleverRaven/Cataclysm-DDA/tree/master/doc)；本仓库不再复制上游文档。

## 5. 运行

1. 复制或目录联接完整包的 `gfx/`、`data/sound/`、`lang/`；需要 CCB mod 时一并放入 `data/mods/`。
2. `config/options.json` 设 `USE_MODERN_UI_SHELL` 为 `true`，语言设 `zh_CN`。
3. 启动 `cataclysm-tiles.exe`。

UI 中文需要把本仓库的 PO 合并进运行时的 MO：

```bash
msgunfmt lang/mo/zh_CN/LC_MESSAGES/cataclysm-dda.mo -o /tmp/base.po
msgcat --use-first l10n/ui_shell_zh_CN.po /tmp/base.po -o /tmp/merged.po
msgfmt /tmp/merged.po -o lang/mo/zh_CN/LC_MESSAGES/cataclysm-dda.mo
```

## 6. 已知限制

- 源码是**补丁后**的 0.I-1，不提供 `patch_src.py` 重放。后续 UI 改动直接改 `src/`，
  或从 Cataslysm 仓库同步 UI 源文件；升级 0.I-1 基线时整体替换源码与 data。
- 不含全量资源，不能只靠本仓库直接启动。

## 7. 上游与许可

- 上游仓库：<https://github.com/CleverRaven/Cataclysm-DDA>
- 基线：0.I-1 / `7b2efa5`（0.I 分支）。
- 代码与内容沿用上游许可；总许可见 `LICENSE.txt`，部分代码与素材有单独许可
  （见 `LICENSE-OFL-Terminus-Font.txt`、`LICENSE-Apache-Robot-Font.txt`、
  `data/ui/BODY_SILHOUETTE_LICENSE.txt` 与各文件头）。
- 上游的构建、贡献、翻译与社区文档仍以上游仓库为准。

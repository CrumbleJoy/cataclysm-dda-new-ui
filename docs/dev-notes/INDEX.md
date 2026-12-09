# 索引与路径地图

> 路径与命令入口。接手顺序：**先 [`docs/15`](15-当前状态与接手指南.md)（当前状态）**，
> 再看本文（路径 / 命令 / 排障），然后按需读跨页契约 `docs/24` 与各页规格。
> **操作层（键位 / 鼠标 / 透镜）不按编号顺序读，唯一入口是
> [`docs/58`](58-操作层改造总纲.md)**：它汇总定案、实施顺序、代码位置与未决项。
> `docs/47` 已归档；`docs/58` 的历史决策与废弃方案归档在
> [`docs/archive/58-历史决策与废弃项.md`](archive/58-历史决策与废弃项.md)。
> `docs/46`、`docs/46 §B`–`53` 是**依据层**（冲突一律以 58 为准）；
> `docs/46 §H`–`55` 是频次数据，`docs/56`–`57` 是模块规格。
> 本文不维护当前状态，只指路；`.workbuddy/memory/` 不入库，交接不依赖它。
---

## 0. 测试前必读

跑 `.dev/testrun` 前先读 [00-测试运行与桌面操作须知.md](00-测试运行与桌面操作须知.md)
（开局弹窗、键盘优先、前台确认）。

---

## 1. 一句话定位

工作区根 = `E:\game\Cataslysm`。游戏本体是子目录 `CataslysmDDA 0.i稳定版整合包/`；
我们自己的一切产出（文档、脚本、修好的 mod）都在根目录的 `docs/ tools/ workspace/ logs/`。

## 2. 顶层结构

| 路径 | 是什么 | 会不会被 git 跟踪 |
|---|---|---|
| `CataslysmDDA 0.i稳定版整合包/` | 游戏本体，直接双击 `cataclysm-tiles.exe` 运行 | 部分：`data/json`、`data/mods` 的文本进库；音效/贴图/字体/exe 不进 |
| `_local/` | 本地大文件区：CCB / CDDA 官方构建、`cdda-modern-mode` 源码包与 release、原始整合包 zip（约 3.9 GB） | 否（整目录忽略） |
| `CDDA-0.i新增文件/` | 3DM 补充包：贴图、字体、材质裁剪工具、零散 mod 压缩包 | 否（正文已在游戏目录里） |
| `docs/` | 全部文档（页面规格 `docs/20/25/27/28/29/30`，侧边栏 `docs/31`，模块评估 `docs/32`，历史归档在 `docs/archive/`） | 是 |
| `docs/archive/` | 已归档文档（只读、不维护；规则见 `docs/archive/README.md`） | 是 |
| `tools/` | 校验/清册/部署脚本 | 是 |
| `workspace/mods-fixed/` | 我们移植或修好的 mod **源**（权威副本） | 是 |
| `workspace/mods-dev/` | 自己新写的 mod | 是 |
| `workspace/patches/` | 对本体/第三方 mod 的补丁留档 | 是 |
| `logs/` | 每日工作日志 | 是 |
| `archive/` | 早期零散文件（旧脚本、旧下载） | 是（不含二进制） |
| `.workbuddy/memory/` | 会话记忆（IDE 生成） | 否 |
| `.dev/` | 本地编译环境：MSYS2 工具链、0.I/CCB 源码树、测试沙盒、参考版源码、编译日志（约 5 GB） | 否（整目录忽略） |
| `tools/ui_hub/src/` | **新版 UI 源码的权威副本**；`patch_src.py` 在上一级，幂等重放进 `.dev/cdda-v79` | 是 |
| `tools/ui_hub/test_ui.py` | 批量游戏内测试（截图 + 按键/拖拽注入 + 日志）；场景在 `scenarios/`。用户测试优先，自动探针不抢窗口 | 是 |
| `tools/ui_hub/l10n/` | UI 文案 `zh_CN.po`（`ui_shell` context）与 testrun 中文目录合并脚本 | 是 |
| `tools/content_index/` | 内容索引工具 `cdda_index.py`（SQLite，开发期查询用） + README | 是 |
| `tools/ccb_migrate/` | CCB 支线源码副本 + `patch_ccb.py` | 是 |

`_local/` 里具体是：CCB 两个 release（`ccb-windows-with-graphics-x64-2026-11-12-1437/`
与 `-2026-11-19-2133/`）、`cdda-windows-with-graphics-and-sounds-x64-2026-09-19-2324/`
（官方构建，供内容与行为对照）、`CDDA-Modern-Mode-alpha0.4.0-Windows-x64/`
（可直接运行的参考版 release）、`ccb-dev-rules/`，以及原始整合包 zip。
**保留在根目录的 `Kenan-Modpack-Mod.zip` 与 `CDDA-0.i新增文件/` 不要移走**：
前者被 §4 的旧汉化迁移命令引用，后者有 2 个文件已被 git 跟踪，且 `docs/01` 引用过它。

## 3. 游戏目录内关键路径

设 `GAME = E:\game\Cataslysm\CataslysmDDA 0.i稳定版整合包`（旧 0.I，内容源/回滚），
`GAME2 = E:\game\Cataslysm\CataslysmDDA 0.I-1-新UI`（0.I-1 新 UI）：

| 路径 | 用途 | 备注 |
|---|---|---|
| `GAME/VERSION.txt` | 旧整合包版本来源 | `build 2026-06-17-1645`，commit `79ff3527`（0.I 分支 backport 提交） |
| `GAME2/cataclysm-tiles.exe` | 新 UI 运行体 | 版本串 `0.I-1_7b2efa5`；源码树 `.dev/cdda-v79-0i1` |
| `GAME2/data/ui/` | HUD 外部素材 | `hud_body_*.png`、`hud_ring.png` |
| `GAME/data/json/` | **本体数据**，3,013 个 json / 49 MB | 改本体平衡或修 bug 在这里；目录分 32 个子目录 |
| `GAME/data/json/LOADING_ORDER.md` | 官方加载顺序说明 | **BFS 逐层加载，同层按字典序**；这是 `copy-from` 失效的根因来源 |
| `GAME/data/mods/` | 113 个可玩 mod + 82 个纯贴图目录 | 清单见 `docs/02-mod清册.md` |
| `GAME/data/mods/<mod>/modinfo.json` | mod 元数据：`id` `name` `dependencies` `category` | 存档 `mods.json` 里记的就是这里的 `id` |
| `GAME/data/sound/` | 音效 1.6 GB | 不入库 |
| `GAME/gfx/` | 图块集 80 MB | 不入库 |
| `GAME/config/` | 玩家配置（含 `debug.log`） | 不入库，但排障要读 |
| `GAME/save/<世界名>/mods.json` | 该存档启用的 mod id 列表 | 读档失败时改这里对齐 |
| `GAME/lang/` | 官方翻译 `.po/.mo` | `.mo` 不入库，`.po` 可入库 |
| `GAME/doc/` | 上游文档（JSON 字段手册等） | 只读参考 |

### data/json 子目录速查（32 个）

按用途分组，查字段时先看对应组：

- **物品与制作**：`items/`、`recipes/`、`requirements/`、`construction/`
- **载具**：`vehicles/`、`vehicleparts/`
- **怪物**：`monsters/`、`monstergroups/`、`monsterdrops/`、`monster_weakpoints/`、
  `monster_special_attacks/`
- **角色**：`mutations/`、`npcs/`、`proficiencies/`、`effects_on_condition/`
- **地图与地形**：`mapgen/`、`mapgen_palettes/`、`furniture_and_terrain/`、`fields/`、
  `overmap/`
- **其他**：`flags/`、`faults/`、`snippets/`、`ui/`、`artifact/`
- **废弃迁移表**：`obsoletion_and_migration_0.I/`、`obsoletion_and_migration_0.J/`
  （**改字段前先查这里**）

## 4. 常用命令

```bash
cd /e/game/Cataslysm

# 校验单个 mod（最常用；改完必跑。参数可写目录名，也可写 mod id）
bash tools/check_mod.sh Tankmod_Revived
bash tools/check_mod.sh 车载冰箱.冰柜.货架

# 重扫 mod 清册
python tools/gen_inventory.py

# 把 workspace/mods-fixed/<mod> 部署进游戏 data/mods/（整目录替换，加 --force 才覆盖）
bash tools/deploy_mod.sh <mod目录名>

# 检查某个 mod 的 copy-from 引用是否都存在（路径含空格要加引号）
python tools/check_refs.py "CataslysmDDA 0.i稳定版整合包/data/mods/<mod>"

# 统计各 mod 汉化率
python tools/audit_i18n.py

# 内容索引：当前存档实际加载后的物品/配方/建造（先 build，换 mod 后重建）
python tools/content_index/cdda_index.py build
python tools/content_index/cdda_index.py item battery
python tools/content_index/cdda_index.py flag NO_DROP
python tools/content_index/cdda_index.py recipe veh_tools_kitchen
python tools/content_index/cdda_index.py construction constr_remove_window_empty
python tools/content_index/cdda_index.py categories
python tools/content_index/cdda_index.py inventory
# 旧式 grep 仍可用于找“定义在哪个文件”，但看不到 final/copy-from；索引用法见 docs/18

# 直接从游戏里查某个 id 定义在哪
grep -rl '"id": *"目标id"' "CataslysmDDA 0.i稳定版整合包/data/json" "CataslysmDDA 0.i稳定版整合包/data/mods" | head

# 旧汉化迁移（Kenan 包 → 当前版本；脚本里 GAME/KENAN 两个路径改成目标 mod 即可复用，
# 流程与坑见 docs/04-汉化与翻译.md §7）
unzip -o -q Kenan-Modpack-Mod.zip "Kenan-Modpack-Chinese/<mod>/*" -d workspace/tmp_kenan
python tools/tank_probe.py                                   # 探两版结构
python tools/tank_diff.py --json workspace/tank_migration_plan.json   # 生成逐条替换计划
python tools/tank_migrate.py --dry                           # 预览，确认后去掉 --dry 写盘

# 键位审计与统一（旧方案见 archive/08-操作与UI整合方案.md，未落地）
python tools/keybind_audit.py                       # 冲突/一致性/键位稀缺度总览
python tools/keybind_audit.py --context VEHICLE      # 某个界面全表
python tools/keybind_unify.py --tier a --dry         # 预览变更（默认只生成候选文件）
python tools/keybind_unify.py --tier a               # 生成 workspace/keybindings.tier-a.json
python tools/keybind_unify.py --tier a --apply       # 写进 config/（自动备份）

# 本地编译（详见 docs/10；环境在 .dev/，已 gitignore）
SRC=/e/game/Cataslysm/.dev/cdda-v79-0i1 \
GAME="/e/game/Cataslysm/CataslysmDDA 0.I-1-新UI" \
bash tools/dev_build.sh --deploy       # 0.I-1 新 UI，编译并部署
SRC=/e/game/Cataslysm/.dev/cdda-v79 bash tools/dev_build.sh --test  # 旧 0.I 沙盒

# 本机 objwin/tiles 有一个 NTFS 损坏的 .d（可读，不可写/删/改名），改用新目录：
MAKE_EXTRA="ODIR=objwin2/tiles" JOBS=6 bash tools/dev_build.sh --test

# --deploy 会复制 exe + 59 个 DLL；部署前关游戏。见 docs/17 §4。
python tools/ui_hub/patch_src.py .dev/cdda-v79          # 仅旧 0.I 树；0.I-1 新树不要跑
python tools/ui_hub/patch_src.py .dev/cdda-v79 --dry    # 干跑，复跑应全部跳过
python tools/ui_hub/l10n/install_testrun_lang.py        # 旧 testrun 的 UI 中文（不改整合包）
# 0.I-1 新游戏的 mo 合并流程见 docs/60 §5（msgunfmt/msgcat/msgfmt）

# 游戏外 ImGui 视觉沙盒（只量视觉/布局，不做行为测试；详见 docs/23）
export PATH="/e/game/Cataslysm/.dev/msys64/mingw64/bin:$PATH"
# 然后按 docs/23 §2 构建 .dev/ui_probe
```

**三条已验证的坑：**

1. `--check-mods` 要的是 **mod id**，不是目录名（`Tankmod_Revived` 恰好二者相同，中文目录则完全不同）。`check_mod.sh` 已自动解析。
2. `--check-mods` 的**进程退出码不可靠**：只要整合包里其它 mod 有既有错误，它就返回 1，哪怕目标 mod 完全正常。判定要看输出里的 `Checking mod ...` 和与目标 mod 相关的 ERROR，脚本已按此处理。
3. **`professions.json` 的 `skills[].name` 是技能 id，不是文本**，翻成中文会让职业加成失效。`audit_i18n.py` 却把它算作"未汉化"——所以低分 mod 的百分比里可能混着这类假缺口，动它之前先看字段含义。

## 5. 排障速查

| 现象 | 先看哪里 |
|---|---|
| 进游戏一串红字 | `GAME/config/debug.log` 最后 100 行；区分本体自带（东方 mod 的 `\n` 写法、`military` item group 冲突）和新引入的 |
| mod 列表里找不到刚装的 mod | 是否有 `modinfo.json`；82 个纯贴图目录天生不出现 |
| 报 `aoe` / 字段类型错 | `docs/03-移植手册.md` 的 schema 变更表 |
| 报 `Stale game data` | 改过文件后首次运行正常现象，可忽略 |
| 存档读不进 | `save/<世界>/mods.json` 的 id 与 `data/mods/*/modinfo.json` 对齐 |
| 中文变方块/缺字 | `GAME/config/` 字体配置 + `GAME/font/` |

## 6. 文档地图

文档按「当前状态 / 设计规格 / 跨页契约 / 依据册 / 专题 / 归档 / 流水」维护。
**历史都在 `docs/archive/`（只读），逐日流水在 `logs/`；顶层不写日期流水。**
`docs/` 顶层现有 36 份（2026-12-08 精简：合并操作层依据层 9→1、CCB 3→1、侧栏/HUD 5→1，
删 8 个 stub，归档 4 份一次性文档）。

### 6.1 分层与事实归属

| 层 | 放什么 | 权威位置 |
|---|---|---|
| 当前状态 | 基线、已完成、待办、验收口径 | `docs/15`（唯一） |
| 页面规格 | 单页设计决策、交互语义、验收 | `docs/20/25/27/28/29/30/40/41/59` |
| 跨页契约 | 共用键位语义与 why、开发纪律、引擎坑、尺度 | `docs/24` |
| 操作层定案 | 键位/鼠标/透镜的定案、代码位置、验收 | `docs/58`（唯一入口） |
| 操作层依据 | 上述定案背后的 why、外部参照、频次数据 | `docs/46`（合并册） |
| 专题 | 环境/路径/命令/源码研究/内容索引 | `docs/00–18`、`docs/21`、`docs/23` |
| 归档 | 被取代的旧设计、旧状态、旧台账 | `docs/archive/`（只读） |
| 流水 | 每日流水、批次时间线 | `logs/` |

> **一个事实只在一个层维护**。若 `docs/46` 与 `docs/58` 冲突，以 `docs/58` 为准；
> 若两者与代码冲突，以代码为准。新页面先改 `docs/15` 快照、按 `docs/24` 查契约，
> 再建规格；实施流水只进 `logs/`。

### 6.2 按文档查

| 文档 | 内容 |
|---|---|
| **[`15-当前状态与接手指南.md`](15-当前状态与接手指南.md)** | **唯一当前状态**：基线/已完成/待办/工作流 |
| **[`INDEX.md`](INDEX.md)** | 本文：路径、命令、排障、文档地图 |
| **[`24-新版UI-跨页契约与开发纪律.md`](24-新版UI-跨页契约与开发纪律.md)** | 跨页键位语义与 why、开发纪律、引擎坑、尺度契约 |
| [`00-测试运行与桌面操作须知.md`](00-测试运行与桌面操作须知.md) | testrun 启动、焦点/键盘、GDI 句柄限制；跑测试前必读 |
| [`00-环境与版本.md`](00-环境与版本.md) | 版本事实、目录体积、工具链、git 边界 |
| [`01-数据结构.md`](01-数据结构.md) | JSON 加载机制、modinfo、copy-from、0.I 字段 |
| `02-mod清册.md` / `06-汉化现状.md` | 自动生成，勿手改 |
| [`03-移植手册.md`](03-移植手册.md) / [`04-汉化与翻译.md`](04-汉化与翻译.md) | 0.H→0.I 移植流程与坑；PO/MO 流程、Kenan 语料迁移 |
| [`05-变更记录.md`](05-变更记录.md) | **只作归档入口**；正文在 `archive/05-变更记录-*.md` |
| [`07-git-远程接入.md`](07-git-远程接入.md) | 远程仓库、SSH、推送约定 |
| [`10-本地编译环境.md`](10-本地编译环境.md) | MSYS2 工具链、版本钉死、测试沙盒与坑 |
| [`18-内容索引与查询.md`](18-内容索引与查询.md) | 内容索引工具：数据源、SQLite、查询样例 |
| [`23-游戏外ImGui视觉沙盒.md`](23-游戏外ImGui视觉沙盒.md) | 游戏外 ImGui 沙盒构建、能力边界 |

**页面规格**（每份只写设计语义与验收，不写流水）：

| 文档 | 页面 |
|---|---|
| [`20-背包页设计规格.md`](20-背包页设计规格.md) | 背包页（§1–9，已冻结；实施复盘见 archive） |
| [`21-新版UI源码研究笔记.md`](21-新版UI源码研究笔记.md) | 新版 UI 通用源码研究（含背包入口与参考版复核） |
| [`25-人物页-设计规格.md`](25-人物页-设计规格.md) | 人物页：收编、原版盘点、信息架构、字段、交互、验收 |
| [`26-制作页-研究与设计依据.md`](26-制作页-研究与设计依据.md) | 制作页原版结构/动作/子页/字段、数据体量、fork 对照 |
| [`27-制作页-设计方案.md`](27-制作页-设计方案.md) | 制作页四区骨架、列表/详情、配方链、键位、验收 |
| [`28-建造页-设计方案.md`](28-建造页-设计方案.md) | 建造页地图条、三栏、8 格框、键位、引擎接口、验收 |
| [`29-任务与帮助页-设计方案.md`](29-任务与帮助页-设计方案.md) | 任务页与帮助页：页签/列表/正文、字段、键位、引擎口子 |
| [`30-派系页-设计方案.md`](30-派系页-设计方案.md) | 派系页五页签、字段、搜索、原生交谈/基地任务、验收 |
| [`39-键位分层与人物页新分类-设计方案.md`](39-键位分层与人物页新分类-设计方案.md) | 变异/生化/武术页内接入、激活动作深度、WASD 冲突审计 |
| [`40-地图页-研究与设计方案.md`](40-地图页-研究与设计方案.md) | 地图页原版约束、七原则、逐项决定、M1–M4 实现、设计张力 |
| [`41-地图页-手测清单.md`](41-地图页-手测清单.md) | 地图页人工验收：P0 八项反馈、回归、记录模板 |
| [`45-控制面与入口盘点.md`](45-控制面与入口盘点.md) | 控制面：75 个 context、原版窗口去留、已覆盖/可释放入口 |
| [`59-载具页设计与实现.md`](59-载具页设计与实现.md) | 载具页：原版 `veh_interact` 机制、三列、模型/视图拆分、实现与验收 |

**操作层**（先看定案，再看依据）：

| 文档 | 内容 |
|---|---|
| **[`58-操作层改造总纲.md`](58-操作层改造总纲.md)** | **唯一入口**：两层模型、引擎改动、左键、右键、射击页、透镜、键位分配、窗口去留、未决项 |
| **[`46-操作层设计依据.md`](46-操作层设计依据.md)** | why 册：操控面分类、交互模型、交互设计判据、输入相位层、鼠标分工、流派与左手热区、两层模型、键位频次（章 A–I） |
| [`56-悬停提示与透镜信息层.md`](56-悬停提示与透镜信息层.md) | tooltip/透镜模块规格：数值常驻/叙述进透镜判据、延迟、缓存、P1–P6 |
| [`57-左键语义与视野操作.md`](57-左键语义与视野操作.md) | 左键四态、两段确认、拖拽平移、模块边界与实现位置 |

**侧边栏 / HUD / CCB**：

| 文档 | 内容 |
|---|---|
| [`31-侧边栏与HUD拆解.md`](31-侧边栏与HUD拆解.md) | 合并册：侧栏盘点（A）、模块清单（B）、小地图（C）、HUD 审查（D）、模块总表（E） |
| [`35-CCB支线评估与迁移.md`](35-CCB支线评估与迁移.md) | 合并册：可行性（A）、回迁成本（B）、迁移清单（C）；支线不承载游玩 |

### 6.3 归档

`docs/archive/` 只读，正文与规则见 [`archive/README.md`](archive/README.md)。
被取代的旧设计/状态/台账均在归档；顶层不再为归档文件保留 stub，找内容直接进归档：
`08` 操作与 UI 整合、`09` 界面中枢、`11` 信息架构、`12` UI 重制评估、
`13` 旧背包设计、`14` 旧 CCB 评估、`19` 分类与容器、`47` 动词键位方案、
`16` 风格与设置、`17` 外部验证方法、`43` 逐页检查报告、`44` 优化计划。

`logs/YYYY-MM-DD.md` 为每日流水；[`logs/00-按页面索引.md`](../logs/00-按页面索引.md) 按页面归类。

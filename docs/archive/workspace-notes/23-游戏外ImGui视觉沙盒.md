# 游戏外 ImGui 视觉沙盒（.dev/ui_probe）

> 2026-11-20 记录。用途：不启动游戏，量 ImGui 布局与视觉；不承担行为测试。
> 源码与构建脚本在 `.dev/ui_probe/`（`.dev/` 已 gitignore，不入库）。
> 本页实测数据来自 imgui-harness，2026-11-20 03:16。
>
> **2026-11-20 06:0x 补充**：游戏内批量测试已先落地
> [`tools/ui_hub/test_ui.py`](../tools/ui_hub/test_ui.py)（一次启动跑一组检查点、
> 自动截图/收日志），解决了“每改一行都开游戏”的主要成本；本沙盒仍是布局预览的
> 可选加速器，不是必经路径。

## 1. 能做什么、不能做什么

- 能：1 秒级的视觉沙盒，改一次 `main.cpp` 重新构建约 1 s，用来试布局、配色、
  列宽、字体缩放和 ImGui Tables。
- 能：与游戏内同版本 ImGui（1.91.5）+ SDL2 + SDL_Renderer2，控件和渲染路径一致。
- 不能：复用 `ui_shell_inv.cpp` 建新原型。沙盒只放纯视觉代码，正式背包页仍改
  `tools/ui_hub/src/`，不在 `ui_shell_inv.cpp` 里加 `#ifdef` 分支。
- 不能替代 testrun：物品树、真实 `item_location`、动作执行、输入归属、持久化
  都在 testrun 验证。

## 2. 构建实测

- 工具链：GCC 16.2.0；ImGui 1.91.5。
- 全量构建 **12.79 s**；保留 `.o` 后只改 `main.cpp` 约 **1 s**。
- 构建前必须把 MSYS2 的 mingw64 目录放进 `PATH`：

  ```bash
  export PATH="/e/game/Cataslysm/.dev/msys64/mingw64/bin:$PATH"
  ```

  否则 `cc1plus` 静默失败，进程只报 `STATUS_DLL_NOT_FOUND`，看不到编译错误原文。

## 3. 与游戏内的差异

- 相同：ImGui 1.91.5、SDL2、SDL_Renderer2、同一套 MSYS2 工具链。
- 不同：探针没有 CJK 字体、没有游戏 ImGui 主题、没有真实物品数据。
- 要量真实行高和中文截断，必须换游戏字体链（`FONT_HEIGHT=26`、`ChineseFull`、
  FreeType）并照抄游戏主题；直接用探针默认字体量出的数字不能当验收值。

## 4. 建议用法（0.5–1.5 天，预估）

- 把探针升级成纯视觉/布局沙盒：固定 1920×1080、2560×1400 两档分辨率；
  内容缩放 50/100/125/150% 四档；只量列宽、文本截断、分隔线、按钮和图标尺寸。
- 行为、数据和输入一律回 testrun；沙盒不读真实存档。
- 产出按批次写进 `logs/YYYY-MM-DD.md`（见 `logs/00-按页面索引.md`）；
  默认值的历史依据见 `docs/archive/20-实施记录-20261120_21.md`；
  量完再冻结数值。
- 工作量是推断，以试做结果为准。

## 5. 可选：拆分 `ui_shell_inv.cpp` 的编译单元（推断，需实测）

- 现状：整文件重编约 **9.33 s**；空 PCH 文件 0.24 s。
- 拆成 2–3 个编译单元后，单次只编改动单元，有望降到数秒。需要先验证跨单元
  符号与文件级 static 状态的边界，拆分方式未定，未实测。
- 它只影响游戏内迭代速度，不替代视觉沙盒。

## 6. 依赖与已知坑

- 探针 exe 依赖同目录 `SDL2.dll`、`SDL3.dll`、`libiconv-2.dll` 和 3 个 MinGW
  运行时 DLL。`SDL2.dll` 是 sdl2-compat，运行时加载 `SDL3.dll`。
- 报 `Failed loading SDL3 library.` 时先查 `SDL3.dll` 和 `libiconv-2.dll`，
  不要按"缺 MinGW 运行时"排查。
- 不要把探针做成第二个游戏；它只回答"ImGui 能不能、长什么样"。

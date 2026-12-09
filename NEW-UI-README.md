# Cataclysm DDA 0.I-1 + New UI (clean base)

这是从 CCB 整合包中拆出的干净 0.I-1 基底 + 新 UI，用于 CCB 联系人拉取后做 CCB 适配；
不包含 CCB 的 mod、图像包、音效、存档或玩家配置。

## 基线

- 游戏源码：Cataclysm-DDA 0.I-1，commit 7b2efa5。
- 新 UI：来自 Cataslysm 项目（tools/ui_hub/src 的 UI 源文件已复制进 src/）。
- 本仓库是独立初始提交，不是上游 git 历史；升级基线时整体替换。

## 目录

- src/：0.I-1 源码 + 新 UI 补丁（ui_shell*.cpp 等）。
- data/：0.I-1 本体 JSON + 上游 mod；data/ui/ 是 HUD 外部图片。
- data/raw/keybindings.json：已含 UI 动作的默认键位。
- data/raw/keybindings/modern.json：现代档键位。
- l10n/ui_shell_zh_CN.po：UI 私有上下文 ui_shell 的中文翻译。
- Makefile：MSYS2 下可链接的版本（上游 Makefile 会缺 WebP/AVIF/JXL 符号）。
- build-msys2.sh：MSYS2 构建脚本。

有意不包含：gfx/、sound/、lang/ 全量翻译、CCB mod、save/、config/。
运行时从 CCB 整合包复制这些资源；本仓库只保证源码、data、UI 素材与键位。

## 构建（Windows / MSYS2）

    ./build-msys2.sh

或手动：

    make MSYS2=1 TILES=1 SOUND=1 RELEASE=1 LOCALIZE=0 LANGUAGES=zh_CN \
      BACKTRACE=0 ASTYLE=0 LINTJSON=0 RUNTESTS=0 CCACHE=1 \
      WARNINGS='-Wall -Wextra -Wno-error' VERSION='0.I-1_7b2efa5' \
      LD='g++ -fuse-ld=lld' -j16

产物：cataclysm-tiles.exe。DLL 闭包需要 MSYS2 的 SDL2/SDL2_image/SDL2_mixer 等。

## 运行

1. 把整合包的 gfx/、data/sound/、lang/ 复制到本目录（或做目录联接）。
2. 在 config/options.json 设 USE_MODERN_UI_SHELL 为 true；语言设 zh_CN。
3. 启动 cataclysm-tiles.exe。

UI 中文需要把 l10n/ui_shell_zh_CN.po 合并进运行时的
lang/mo/zh_CN/LC_MESSAGES/cataclysm-dda.mo：

    msgunfmt lang/mo/zh_CN/LC_MESSAGES/cataclysm-dda.mo -o /tmp/base.po
    msgcat --use-first l10n/ui_shell_zh_CN.po /tmp/base.po -o /tmp/merged.po
    msgfmt /tmp/merged.po -o lang/mo/zh_CN/LC_MESSAGES/cataclysm-dda.mo

## 已知限制

- 0.I-1 给 LIXA 地形加了 NO_ROTATE；0.I 旧存档里的 LIXA_device_unfolded_*_east
  等 ID 在 0.I-1 下无效。旧存档不作为兼容目标；新世界正常。
- src/ 是补丁后的源码，不提供 patch_src.py 重放；后续 UI 改动请直接改 src/，
  或从 Cataslysm 仓库同步 UI 源文件。
- 未包含 gfx/、sound/、lang/ 全量资源，见上。

## 许可

源码与数据沿用 Cataclysm-DDA 的许可（见 LICENSE.txt 与上游文件头）。

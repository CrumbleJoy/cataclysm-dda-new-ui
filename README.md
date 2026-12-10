# Cataclysm DDA 0.I-1 · 新 UI

A clean Cataclysm: Dark Days Ahead **0.I-1** source tree with a modern ImGui UI shell.

> 上游项目：[CleverRaven/Cataclysm-DDA](https://github.com/CleverRaven/Cataclysm-DDA)
> 本仓库是 UI 改造分支，与 CleverRaven 无隶属关系；玩法内容、数据与许可见上游。

## 下载与运行

Windows x64 运行包：[Release new-ui-0.I-1](https://github.com/CrumbleJoy/cataclysm-dda-new-ui/releases/tag/new-ui-0.I-1)。

```text
Cataclysm-DDA-0.I-1-NewUI-windows-x64.zip
SHA256: 8D61131FD8FC9B3DF5275C257633290DBB5FE0934DC66C29B9B0DF10FAB96966
```

1. 解压到全新目录；覆盖旧目录前先删除其中的 `data/cache` 与 `cache`。
2. 运行 `cataclysm-tiles.exe`。
3. 现代 UI 与简体中文已默认开启。

F9 打开 UI 设置；`Tab` / `Shift+Tab` 切换页面；左键拖拽移动视野，
右键打开上下文菜单。完整入口见 [docs/20-操作与设置](docs/20-操作与设置.md)。

## 项目定位

本仓库把新 UI 合入 0.I-1 源码，作为可编译、可分发的干净基线。

- 上游基线：**0.I-1**，commit `7b2efa5`。
- 改动范围：界面、输入、序列化与取数钩子；不改玩法数值与内容平衡。
- 运行时资源：官方 0.I-1 release 的 `data`、`gfx`、`data/sound`、`lang`。
  本仓库只保存源码、`data/ui`、键位与 UI 文案，不能单独启动。

## 构建

需要 MSYS2 + mingw64 的 g++、SDL2/SDL2_image/SDL2_mixer、lld 与 ccache。
在 MSYS2 bash 中：

```bash
./build-msys2.sh
```

等价命令：

```bash
make MSYS2=1 TILES=1 SOUND=1 RELEASE=1 LOCALIZE=1 LANGUAGES= \
  BACKTRACE=0 ASTYLE=0 LINTJSON=0 RUNTESTS=0 CCACHE=1 \
  WARNINGS='-Wall -Wextra -Wno-error' VERSION='0.I-1_7b2efa5' \
  LD='g++ -fuse-ld=lld' -j16 cataclysm-tiles.exe
```

产物是 `cataclysm-tiles.exe`；运行还需要从 MSYS2 复制 SDL2 等 DLL。
构建与发布细节见 [docs/10-构建与发布](docs/10-构建与发布.md)。

## 源码布局

- `src/ui_shell*.cpp/.h`：页面壳、HUD、tooltip/透镜、键位页。
- `src/cata_imgui.cpp`：ImGui 窗口、输入接线与像素折行。
- `data/ui/`：HUD 人物轮廓与小地图边框。
- `data/raw/keybindings.json` / `modern.json`：原版档与现代档键位。
- `l10n/ui_shell_zh_CN.po`：UI 中文文案。

详细结构见 [docs/30-架构与维护](docs/30-架构与维护.md)。

## 文档

- [当前状态](docs/00-当前状态.md)：发布、已确认项、游玩观察期重点。
- [构建与发布](docs/10-构建与发布.md)：资源边界、构建、打包与缓存清理。
- [操作与设置](docs/20-操作与设置.md)：页面入口、F9、鼠标和键位档。
- [架构与维护](docs/30-架构与维护.md)：源码布局、引擎接线与本地化。
- [归档](docs/archive/)：旧工作区开发笔记，只读参考，不作为规范。

## 已知限制

- 项目处于游玩观察期；帮助页折行、箭头圆环、F9 控件和各页细节尚未逐项复测。
- 发布包必须解压到全新目录；复用旧目录会保留旧的 flexbuffer 缓存。
- 源码是已合入补丁的 0.I-1，不提供 `patch_src.py` 重放；升级基线时整体替换源码与 data。

## 上游与许可

- 上游：<https://github.com/CleverRaven/Cataclysm-DDA>
- 基线：0.I-1 / `7b2efa5`
- 总许可见 `LICENSE.txt`；字体与 HUD 素材有单独许可，见
  `LICENSE-OFL-Terminus-Font.txt`、`LICENSE-Apache-Robot-Font.txt`、
  `data/ui/BODY_SILHOUETTE_LICENSE.txt` 与各文件头。
- 上游构建、贡献、翻译与社区文档以上游仓库为准。

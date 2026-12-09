# 新版 UI 的位图素材

这里只放**单文件、KB 级、必须随源码分发**的素材。贴图（gfx/、mod_tileset.png 等）
不入库，规则见仓库根的 `.gitignore`。

## hud_ring.png

| 项 | 值 |
|---|---|
| 用途 | HUD 小地图模块的圆角边框（256 像素） |
| 运行时位置 | `<游戏目录>/data/ui/hud_ring.png`，由 `PATH_INFO::datadir() + "ui/hud_ring.png"` 定位 |
| 大小 | 5830 字节 |
| sha256 | `51ccdc235a856427...`（完整值见 `sha256sum`） |
| 来源 | **未确认**。文件名沿用 `minimap_ring_grey_detail_double.png`，与工作区根目录的同名文件字节一致；推测来自某贴图包的 `PNG/Double/` 目录，但无法追溯到具体包与授权 |
| 缺失时行为 | `ensure_minimap_ring()` 记一条 `D_WARNING`，小地图只少一圈边框，不崩、不阻塞 |

**待办**：确认授权，或换成自绘边框 / CC0 素材。替换时只改这个文件，
代码不用动（路径固定，尺寸按 256 像素方形绘制）。

## hud_body_*.png

HUD 身体模块的剪影与部位掩膜，男女各一套共 26 张（468,964 字节），另有 2 张源头图。
单张都是 KB 级，但整套是运行时必需、且拆不出更小的粒度，所以整套入库；
`.gitignore` 里对 `assets/*.png` 开了白名单。

| 项 | 值 |
|---|---|
| 用途 | 身体模块的底图、6 块部位掩膜、6 张报废描边 |
| 运行时位置 | `<游戏目录>/data/ui/hud_body_<gender>_*.png`，由 `PATH_INFO::datadir() + "ui/hud_body_<gender>_" + <part> + ".png"` 定位 |
| 生成方式 | `python tools/ui_hub/make_body_masks.py` 读 `hud_body_{male,female}_source.png`，同时打印归一化锚点 |
| 来源 | 两张源头图都是 Wikimedia Commons 的公共领域剪影，作者与链接见 `BODY_SILHOUETTE_LICENSE.txt` |
| 缺失时行为 | 按 1 秒节流重试并记 `D_ERROR` 日志；一直失败则身体模块退化为深色方块，不影响其他模块 |

改锚点或切分高度时改脚本里的 `SHAPES` 表，重新生成后同步 `ui_shell_hud.cpp` 里
`g_body_male` / `g_body_female` 的 `cx` / `cy` / `bw`。

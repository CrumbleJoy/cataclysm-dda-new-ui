#if defined( TILES )

#include "ui_shell.h"
#include "ui_shell_icon.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <SDL_image.h>

#include "avatar.h"
#include "bodygraph.h"
#include "bodypart.h"
#include "cata_imgui.h"
#include "cata_tiles.h"
#include "catacharset.h"
#include "calendar.h"
#include "character_attire.h"
#include "character_martial_arts.h"
#include "color.h"
#include "cursesdef.h"
#include "cursesport.h"
#include "debug.h"
#include "display.h"
#include "effect.h"
#include "fault.h"
#include "flag.h"
#include "cata_utility.h"
#include "game.h"
#include "imgui/imgui.h"
#include "imgui/imgui_internal.h"
#include "item.h"
#include "item_location.h"
#include "json.h"
#include "map.h"
#include "messages.h"
#include "move_mode.h"
#include "mtype.h"
#include "npc.h"
#include "options.h"
#include "output.h"
#include "overmapbuffer.h"
#include "panels.h"
#include "path_info.h"
#include "sdl_wrappers.h"
#include "sdltiles.h"
#include "string_formatter.h"
#include "translations.h"
#include "ui_manager.h"
#include "units.h"
#include "units_utility.h"
#include "vehicle.h"
#include "widget.h"

namespace ui_shell
{
namespace
{

const char *t( const char *msgid )
{
    return pgettext( "ui_shell", msgid );
}

float S()
{
    return ImGui::GetFontSize();
}

// 模块外的基准字号。ImGui 在 End() 之后不会把 g.FontSize 复位，最后一个画过的模块若用了
// 内容缩放，下一次 S() 读到的就是被缩放过的值；模块矩形与高度按 FontBaseSize 算才稳。
float S0()
{
    const ImGuiContext *ctx = ImGui::GetCurrentContext();
    return ctx != nullptr ? ctx->FontBaseSize : S();
}

struct hud_module {
    ImVec2 pos;         // position currently used for drawing, clamped to the display
    ImVec2 size;
    ImVec2 layout_pos = ImVec2( 0.0f, 0.0f );  // intended position, clamped temporarily while resizing
    // 模块底色的不透明度（0..1）。编辑态里每个模块各有一条滑条，写进 hud_probe.json。
    float bg_alpha = 0.78f;
    // 模块内部内容的开关（见 g_module_opts），同样存进 hud_probe.json；缺省为开，
    // 所以老配置不需要迁移。
    std::map<std::string, bool> opts;
    // 模块内容缩放（字号与随字号走的间距）。模块矩形本身不跟着变，那是边框拖拽的事；
    // 缺省 1.0，进 hud_probe.json 的 modules.<id>.scale。
    float scale = 1.0f;
};

std::map<std::string, hud_module> g_modules;
std::map<std::string, bool> g_visible;
bool g_layout_ready = false;
bool g_layout_dirty = false;
bool g_modules_moving = false;
int g_resize_mode = 0;
hud_module *g_resize_owner = nullptr;
ImGuiMouseCursor g_hud_cursor = ImGuiMouseCursor_Arrow;
bool g_hud_cursor_set = false;
bool g_log_passive = false;
bool g_log_nav_pushed = false;
bool g_edit = false;
bool g_detail = false;
// widget 模块选定的 widget id；空串表示走默认候选链。
std::string g_widget_id;
// needs 资源条的开关（key 与 hud_probe.json 持久化一致）。缺省为开。
std::map<std::string, bool> g_res_enabled;
bool g_mm_weather = true;
bool g_mm_time = true;
bool g_mm_temp = true;
bool g_mm_env_temp = true;
bool g_mm_sound = true;
bool g_mm_safe = true;
bool g_mm_compass = true;
bool g_mm_threats = true;
bool g_sidebar_hidden = false;
int g_old_sidebar_width = 0;
bool g_sidebar_pending = false;
float g_saved_display_w = 0.0f;
float g_saved_display_h = 0.0f;
std::unique_ptr<ui_adaptor> g_hud;

bool g_game_started = false;

SDL_Texture *g_minimap_tex = nullptr;
SDL_Texture *g_minimap_ring_tex = nullptr;
bool g_minimap_ring_tried = false;
// 小地图纹理缓存。编辑器每帧都要重绘，而重画一次小地图要跑 process_cache、
// 切换两次渲染目标、再整张重绘；尺寸一变 pixel_minimap 还会重建纹理。
// 只有尺寸、角色位置或回合变化时才重建，拖拽期间直接复用。
point g_minimap_cache_pos;
int g_minimap_cache_w = -1;
int g_minimap_cache_h = -1;
int g_minimap_cache_turn = -1;

// 本帧有控件被操作（勾选、重置等），需要再要一帧把变化画出来。
bool g_hud_dirty = false;

// ---- 日志（BG3 式消息栏）----
// 显式维护滚动位置，不用 ImGui 子窗口：悬停要动态开关 NoInputs，而子窗口的
// 滚动条与内容宽度会跟着变，折行结果会在悬停瞬间跳一次。
struct hud_log_row {
    std::string time;    // 条目首行是 HH:MM；续行留空，但仍按时间列缩进
    std::string text;
    ImVec4 color;        // 类型色，alpha 已按行龄压过
};

std::vector<hud_log_row> g_log_rows;
std::size_t g_log_cache_size = 0;
std::string g_log_cache_newest;
bool g_log_cache_time = true;
float g_log_cache_scale = 1.0f;
float g_log_cache_wrap = -1.0f;
// 时间列宽：按实际时间串算好后折行与绘制共用，避免两处各算一份。
float g_log_time_w = 0.0f;
std::size_t g_log_last_size = 0;
int g_log_pending = 0;
float g_log_scroll = 0.0f;   // 距内容顶部的像素
bool g_log_follow = true;
bool g_log_hovered = false;
bool g_log_interactive = false;
bool g_log_sb_drag = false;

// Set by hud_terrain_drawn() when game::draw_panels runs, i.e. in the pass that
// redraws the terrain.  The HUD adaptor is is_imgui (so it is always visited),
// but it must only paint when the terrain under it was repainted: drawing a
// semi-transparent module over its own previous pixels darkens it.
bool g_terrain_drawn = false;

// 世界层快捷栏的显示参数（F9 → Hotbar 页），存 hud_probe.json。
bool g_hotbar_visible = true;
float g_hotbar_alpha = 0.86f;
float g_hotbar_scale = 1.0f;
int g_hotbar_edit = -1;

// 编辑期间的「地形底板」：进入编辑时把地形与面板抓成一张纹理，之后每帧只把它
// 贴回显示缓冲再画 HUD，不再重画地形。没有它，编辑态每帧都要重画地形，拖拽时
// 帧率会被地形绘制吃掉；每次鼠标移动都会申请一次全屏重绘。
SDL_Texture *g_plate = nullptr;
bool g_plate_ready = false;
int g_plate_turn = -1;

// 模块注册表：id、标题、绘制入口集中一处，取代原来「map 存标题 + hud_draw 里
// 五个 if + 编辑器里再遍历一遍 map」的三份重复。数组顺序就是 z-order，先画的
// 在下层；新模块追加到末尾。
// id 是 hud_probe.json 的持久化 key，发布后不能改，否则玩家布局会丢。
void draw_body();
void draw_combat();
void draw_minimap();
void draw_needs();
void draw_widget();
void draw_log();
void draw_vehicle();
void draw_hotbar();
bool hotbar_hover_blocked();

struct hud_module_def {
    const char *id;
    const char *title;
    void ( *draw )();
};

const hud_module_def g_module_defs[] = {
    { "body",    "Body",     draw_body },
    { "combat",  "Combat",   draw_combat },
    { "minimap", "Minimap",  draw_minimap },
    { "needs",   "Needs",    draw_needs },
    { "widget",  "Widgets",  draw_widget },
    { "log",     "Log",      draw_log },
    { "vehicle", "Vehicle",  draw_vehicle },
};

// 每个模块能在编辑页里关掉的内容分组。只列画得出来的分组，不预留「以后可能有用」的项：
// 新内容要么挂在已有分组下，要么先加分组再加控件。
struct hud_module_opt {
    const char *key;
    const char *title;
};

const hud_module_opt g_body_opts[] = {
    { "status", "Injury summary" },
    { "effects", "Effect icons" },
    { "lens", "Lens" },
};
const hud_module_opt g_combat_opts[] = {
    { "stance", "Wield and style" },
    { "economy", "Action economy" },
    { "armor", "Armor" },
    { "lens", "Armor values" },
};
const hud_module_opt g_needs_opts[] = {
    { "posture", "Posture" },
    { "grid", "Status grid" },
    { "bars", "Resource bars" },
};
const hud_module_opt g_vehicle_opts[] = {
    { "identity", "Name and status" },
    { "heading", "Heading and cruise" },
    { "mass", "Fuel and mass" },
    { "lens", "Lens" },
};
const hud_module_opt g_log_opts[] = {
    { "time", "Timestamps" },
};

struct hud_module_opts_def {
    const char *id;
    const hud_module_opt *opts;
    std::size_t count;
};

template <std::size_t N>
constexpr hud_module_opts_def module_opts_def( const char *id, const hud_module_opt ( &opts )[N] )
{
    return { id, opts, N };
}

const hud_module_opts_def g_module_opts[] = {
    module_opts_def( "body", g_body_opts ),
    module_opts_def( "combat", g_combat_opts ),
    module_opts_def( "needs", g_needs_opts ),
    module_opts_def( "vehicle", g_vehicle_opts ),
    module_opts_def( "log", g_log_opts ),
};

const hud_module_opt *module_opts( const char *id, std::size_t &count )
{
    for( const hud_module_opts_def &def : g_module_opts ) {
        if( std::string( id ) == def.id ) {
            count = def.count;
            return def.opts;
        }
    }
    count = 0;
    return nullptr;
}

ImVec4 tier_color( int hp, int hp_max )
{
    if( hp_max <= 0 || hp <= 0 || hp * 4 < hp_max ) {
        return ImVec4( 0.82f, 0.24f, 0.22f, 0.90f );
    }
    if( hp * 4 < hp_max * 3 ) {
        return ImVec4( 0.86f, 0.70f, 0.22f, 0.90f );
    }
    return ImVec4( 0.36f, 0.72f, 0.40f, 0.90f );
}

ImU32 col_u32( const ImVec4 &c )
{
    return ImGui::ColorConvertFloat4ToU32( c );
}

void clamp_module( hud_module &m, const ImVec2 &display )
{
    const float max_x = std::max( 0.0f, display.x - m.size.x );
    const float max_y = std::max( 0.0f, display.y - m.size.y );
    m.pos.x = std::max( 0.0f, std::min( m.pos.x, max_x ) );
    m.pos.y = std::max( 0.0f, std::min( m.pos.y, max_y ) );
}

void place_module( hud_module &m, const ImVec2 &display )
{
    m.pos = m.layout_pos;
    clamp_module( m, display );
}

// Keep a layout's relationship to the window edges when the window changes
// size. Modules near an edge keep their pixel margin; modules in the middle
// keep their relative centre. Module rectangles stay the same size, because
// text should not grow or shrink with the window.  Positions are stored in
// layout_pos so a temporary clamp on a small window cannot destroy the anchor.
void reflow_layout( const ImVec2 &from, const ImVec2 &to )
{
    if( from.x <= 0.0f || from.y <= 0.0f || to.x <= 0.0f || to.y <= 0.0f ||
        ( std::fabs( from.x - to.x ) < 0.5f && std::fabs( from.y - to.y ) < 0.5f ) ) {
        return;
    }
    const float edge_x = std::max( 24.0f, from.x * 0.03f );
    const float edge_y = std::max( 24.0f, from.y * 0.03f );
    for( auto &it : g_modules ) {
        hud_module &m = it.second;
        const ImVec2 p = m.layout_pos;
        const float right = from.x - ( p.x + m.size.x );
        const float bottom = from.y - ( p.y + m.size.y );
        const bool anchor_right = right <= edge_x && ( p.x < 0.0f || right < p.x );
        const bool anchor_left = !anchor_right && p.x >= 0.0f && p.x <= edge_x;
        const bool anchor_bottom = bottom <= edge_y && ( p.y < 0.0f || bottom < p.y );
        const bool anchor_top = !anchor_bottom && p.y >= 0.0f && p.y <= edge_y;

        float x = 0.0f;
        if( anchor_right ) {
            x = to.x - right - m.size.x;
        } else if( anchor_left ) {
            x = p.x;
        } else {
            x = ( p.x + m.size.x * 0.5f ) / from.x * to.x - m.size.x * 0.5f;
        }
        float y = 0.0f;
        if( anchor_bottom ) {
            y = to.y - bottom - m.size.y;
        } else if( anchor_top ) {
            y = p.y;
        } else {
            y = ( p.y + m.size.y * 0.5f ) / from.y * to.y - m.size.y * 0.5f;
        }
        m.layout_pos = ImVec2( x, y );
        place_module( m, to );
    }
}

void init_registry()
{
    if( !g_visible.empty() ) {
        return;
    }
    for( const hud_module_def &def : g_module_defs ) {
        g_visible.emplace( def.id, true );
    }
}

void reset_layout()
{
    init_registry();
    const ImVec2 d = ImGui::GetIO().DisplaySize;
    // 参照分辨率取 1960x1118（用户手动调整后的默认布局），按屏幕比例缩放。
    // 位置/尺寸保留用户当时拖出的紧凑排法：左上人物贴角、右上小地图、左侧
    // 近底资源条与战斗窗、右下载具、右侧日志；日志与 widget 的缩放也一并保留。
    const float sx = d.x / 1960.0f;
    const float sy = d.y / 1118.0f;
    g_modules["body"] = { ImVec2( 0.0f, 0.0f ),
        ImVec2( 130.0f * sx, 247.0f * sy )
    };
    g_modules["body"].bg_alpha = 0.20f;
    g_modules["minimap"] = { ImVec2( 1687.0f * sx, 0.0f ),
        ImVec2( 273.0f * sx, 312.0f * sy )
    };
    g_modules["minimap"].bg_alpha = 0.40f;
    // 高度只是起点：draw_needs 会按内容（资源条数）向上长，底边不动。
    g_modules["needs"] = { ImVec2( 0.0f, 804.18f * sy ),
        ImVec2( 315.0f * sx, 313.82f * sy )
    };
    g_modules["needs"].bg_alpha = 0.50f;
    // 高度同样按内容在 draw_combat 里长；这里只是起点。
    g_modules["combat"] = { ImVec2( 0.0f, 497.2f * sy ),
        ImVec2( 276.0f * sx, 305.7f * sy )
    };
    g_modules["combat"].bg_alpha = 0.50f;
    g_modules["widget"] = { ImVec2( 1636.0f * sx, 937.0f * sy ),
        ImVec2( 312.0f * sx, 169.0f * sy )
    };
    g_modules["widget"].bg_alpha = 0.78f;
    g_modules["log"] = { ImVec2( 1633.0f * sx, 779.48f * sy ),
        ImVec2( 327.0f * sx, 234.0f * sy )
    };
    g_modules["log"].bg_alpha = 0.20f;
    g_modules["log"].scale = 0.60f;
    // 右下角；高度按 3 行算，draw_vehicle 会按内容与透镜往上长。
    g_modules["vehicle"] = { ImVec2( 1700.0f * sx, 1014.0f * sy ),
        ImVec2( 260.0f * sx, 104.0f * sy )
    };
    g_modules["vehicle"].bg_alpha = 0.75f;
    // widget 是兜底模块（渲染未归类的 mod widget），默认不占布局位置。
    g_visible["widget"] = false;
    for( auto &it : g_modules ) {
        it.second.layout_pos = it.second.pos;
        clamp_module( it.second, d );
    }
    g_layout_ready = true;
}

cata_path hud_config_path()
{
    return PATH_INFO::config_dir_path() / "hud_probe.json";
}

// Hover tooltip preferences (F9 → Tooltip page), persisted in hud_probe.json.
struct tooltip_prefs {
    bool enabled = true;
    float alpha_normal = 0.72f;
    float alpha_lens = 0.72f;
    float width_normal = 420.0f;
    float width_lens = 420.0f;
    float height_normal = 0.50f;
    float height_lens = 0.65f;
    int blocks_per_column = 2;
};

tooltip_prefs g_tooltip;

// 屏幕边缘目标箭头（F9 → Arrows 页）。默认开启，透明度/缩放可调；只指示
// 玩家看得见、但当前位置已经出屏的生物。存 hud_probe.json。
struct screen_edge_arrow_prefs {
    bool enabled = true;
    float alpha = 0.85f;
    float scale = 1.0f;
};

screen_edge_arrow_prefs g_screen_edge_arrows;

struct shot_prefs {
    ImVec4 col_normal = ImVec4( 0.84f, 0.27f, 0.27f, 0.92f );
    ImVec4 col_crit = ImVec4( 0.94f, 0.78f, 0.22f, 0.92f );
    ImVec4 col_graze = ImVec4( 0.36f, 0.78f, 0.36f, 0.92f );
    float width_scale = 1.0f;
    float height_scale = 1.0f;
    float wing_scale = 1.0f;
    float font_scale = 1.0f;
    float target_width = 220.0f;
    float target_alpha = 0.80f;
    float target_font = 1.0f;
};

shot_prefs g_shot;

const char *tooltip_block_key( tile_info_block b )
{
    switch( b ) {
        case tile_info_block::terrain:
            return "terrain";
        case tile_info_block::creature:
            return "creature";
        case tile_info_block::vehicle:
            return "vehicle";
        case tile_info_block::items:
            return "items";
        case tile_info_block::extras:
            return "extras";
        case tile_info_block::visibility:
            return "visibility";
    }
    return "terrain";
}

const char *tooltip_block_label( tile_info_block b )
{
    switch( b ) {
        case tile_info_block::terrain:
            return "Terrain";
        case tile_info_block::creature:
            return "Creature";
        case tile_info_block::vehicle:
            return "Vehicle";
        case tile_info_block::items:
            return "Items";
        case tile_info_block::extras:
            return "Extras";
        case tile_info_block::visibility:
            return "Visibility";
    }
    return "Terrain";
}

std::vector<tile_info_block> g_tooltip_order = {
    tile_info_block::terrain, tile_info_block::creature, tile_info_block::vehicle,
    tile_info_block::items, tile_info_block::extras, tile_info_block::visibility
};

void save_layout()
{
    if( g_modules.empty() ) {
        return;
    }
    g_saved_display_w = ImGui::GetIO().DisplaySize.x;
    g_saved_display_h = ImGui::GetIO().DisplaySize.y;
    write_to_file( hud_config_path(), []( std::ostream & fout ) {
        JsonOut j( fout );
        j.start_object();
        // 版本号给以后迁移用（字段增删时按版本分支）。
        j.member( "version", 4 );
        j.member( "sidebar_hidden", g_sidebar_hidden );
        j.member( "hotbar_visible", g_hotbar_visible );
        j.member( "hotbar_alpha", g_hotbar_alpha );
        j.member( "hotbar_scale", g_hotbar_scale );
        j.member( "display_w", g_saved_display_w );
        j.member( "display_h", g_saved_display_h );
        j.member( "minimap_weather", g_mm_weather );
        j.member( "minimap_time", g_mm_time );
        j.member( "minimap_body_temperature", g_mm_temp );
        j.member( "minimap_env_temperature", g_mm_env_temp );
        j.member( "minimap_sound", g_mm_sound );
        j.member( "minimap_safe_mode", g_mm_safe );
        j.member( "minimap_compass", g_mm_compass );
        j.member( "minimap_threats", g_mm_threats );
        j.member( "widget_id", g_widget_id );
        // needs 资源条的开关：key 是 widget id（或 core:power），缺省为开。
        j.member( "resources" );
        j.start_object();
        for( const auto &it : g_res_enabled ) {
            j.member( it.first, it.second );
        }
        j.end_object();
        j.member( "modules" );
        j.start_object();
        for( const auto &it : g_modules ) {
            j.member( it.first );
            j.start_object();
            j.member( "x", it.second.layout_pos.x );
            j.member( "y", it.second.layout_pos.y );
            j.member( "w", it.second.size.x );
            j.member( "h", it.second.size.y );
            j.member( "bg", it.second.bg_alpha );
            j.member( "scale", it.second.scale );
            const auto vis = g_visible.find( it.first );
            j.member( "visible", vis != g_visible.end() && vis->second );
            // 只写改过的开关；没写过的 key 读时按「开」处理。
            j.member( "opts" );
            j.start_object();
            for( const auto &opt : it.second.opts ) {
                j.member( opt.first, opt.second );
            }
            j.end_object();
            j.end_object();
        }
        j.end_object();
        j.member( "tooltip" );
        j.start_object();
        j.member( "enabled", g_tooltip.enabled );
        j.member( "alpha_normal", g_tooltip.alpha_normal );
        j.member( "alpha_lens", g_tooltip.alpha_lens );
        j.member( "width_normal", g_tooltip.width_normal );
        j.member( "width_lens", g_tooltip.width_lens );
        j.member( "height_normal", g_tooltip.height_normal );
        j.member( "height_lens", g_tooltip.height_lens );
        j.member( "blocks_per_column", g_tooltip.blocks_per_column );
        j.end_object();
        j.member( "offscreen_arrows" );
        j.start_object();
        j.member( "enabled", g_screen_edge_arrows.enabled );
        j.member( "alpha", g_screen_edge_arrows.alpha );
        j.member( "scale", g_screen_edge_arrows.scale );
        j.end_object();
        j.member( "shot" );
        j.start_object();
        j.member( "col_normal" );
        j.start_array();
        j.write( g_shot.col_normal.x );
        j.write( g_shot.col_normal.y );
        j.write( g_shot.col_normal.z );
        j.end_array();
        j.member( "col_crit" );
        j.start_array();
        j.write( g_shot.col_crit.x );
        j.write( g_shot.col_crit.y );
        j.write( g_shot.col_crit.z );
        j.end_array();
        j.member( "col_graze" );
        j.start_array();
        j.write( g_shot.col_graze.x );
        j.write( g_shot.col_graze.y );
        j.write( g_shot.col_graze.z );
        j.end_array();
        j.member( "width_scale", g_shot.width_scale );
        j.member( "height_scale", g_shot.height_scale );
        j.member( "wing_scale", g_shot.wing_scale );
        j.member( "font_scale", g_shot.font_scale );
        j.member( "target_width", g_shot.target_width );
        j.member( "target_alpha", g_shot.target_alpha );
        j.member( "target_font", g_shot.target_font );
        j.end_object();
        j.member( "tooltip_order" );
        j.start_array();
        for( const tile_info_block block : g_tooltip_order ) {
            j.write( tooltip_block_key( block ) );
        }
        j.end_array();
        j.end_object();
    } );
}

void load_layout()
{
    read_from_file_optional_json( hud_config_path(), []( const JsonValue & jv ) {
        if( !jv.test_object() ) {
            return;
        }
        JsonObject jo = jv.get_object();
        // 版本号必须读掉：JsonObject 会把「没被读过的成员」当成错误并终止游戏
        // （error_skipped_members）。当前只在 v1 缺 widget_id 时兜底，字段增删
        // 以后按这个分支迁移。
        const int version = jo.get_int( "version", 1 );
        if( version < 2 ) {
            g_widget_id.clear();
        }
        if( version < 3 ) {
            g_res_enabled.clear();
        }
        g_sidebar_hidden = jo.get_bool( "sidebar_hidden", g_sidebar_hidden );
        g_hotbar_visible = jo.get_bool( "hotbar_visible", g_hotbar_visible );
        g_hotbar_alpha = std::clamp( static_cast<float>( jo.get_float( "hotbar_alpha", g_hotbar_alpha ) ), 0.0f, 1.0f );
        g_hotbar_scale = std::clamp( static_cast<float>( jo.get_float( "hotbar_scale", g_hotbar_scale ) ), 0.6f, 1.6f );
        g_saved_display_w = static_cast<float>( jo.get_float( "display_w", 0.0 ) );
        g_saved_display_h = static_cast<float>( jo.get_float( "display_h", 0.0 ) );
        g_mm_weather = jo.get_bool( "minimap_weather", g_mm_weather );
        g_mm_time = jo.get_bool( "minimap_time", g_mm_time );
        g_mm_temp = jo.get_bool( "minimap_body_temperature", g_mm_temp );
        g_mm_env_temp = jo.get_bool( "minimap_env_temperature", g_mm_env_temp );
        g_mm_sound = jo.get_bool( "minimap_sound", g_mm_sound );
        g_mm_safe = jo.get_bool( "minimap_safe_mode", g_mm_safe );
        g_mm_compass = jo.get_bool( "minimap_compass", g_mm_compass );
        g_mm_threats = jo.get_bool( "minimap_threats", g_mm_threats );
        // 旧版布局字段：人物模块不再有数字开关，读一下丢掉，避免严格校验报未知字段。
        ( void )jo.get_bool( "body_numbers", false );
        g_widget_id = jo.get_string( "widget_id", g_widget_id );
        if( jo.has_object( "resources" ) ) {
            for( const JsonMember member : jo.get_object( "resources" ) ) {
                g_res_enabled[member.name()] = member.get_bool();
            }
        }
        if( jo.has_object( "shot" ) ) {
            JsonObject sh = jo.get_object( "shot" );
            const auto read_col = [&]( const char *key, ImVec4 &out ) {
                if( !sh.has_array( key ) ) {
                    return;
                }
                std::vector<float> v;
                for( const JsonValue entry : sh.get_array( key ) ) {
                    v.push_back( static_cast<float>( entry.get_float() ) );
                }
                if( v.size() >= 3 ) {
                    out = ImVec4( v[0], v[1], v[2], 0.92f );
                }
            };
            read_col( "col_normal", g_shot.col_normal );
            read_col( "col_crit", g_shot.col_crit );
            read_col( "col_graze", g_shot.col_graze );
            g_shot.width_scale = std::clamp( static_cast<float>( sh.get_float( "width_scale",
                                  g_shot.width_scale ) ), 0.60f, 1.80f );
            g_shot.height_scale = std::clamp( static_cast<float>( sh.get_float( "height_scale",
                                   g_shot.height_scale ) ), 0.60f, 1.80f );
            g_shot.wing_scale = std::clamp( static_cast<float>( sh.get_float( "wing_scale",
                                 g_shot.wing_scale ) ), 0.60f, 1.80f );
            g_shot.font_scale = std::clamp( static_cast<float>( sh.get_float( "font_scale",
                                 g_shot.font_scale ) ), 0.70f, 1.60f );
            g_shot.target_width = std::clamp( static_cast<float>( sh.get_float( "target_width",
                                  g_shot.target_width ) ), 120.0f, 420.0f );
            g_shot.target_alpha = std::clamp( static_cast<float>( sh.get_float( "target_alpha",
                                  g_shot.target_alpha ) ), 0.20f, 1.0f );
            g_shot.target_font = std::clamp( static_cast<float>( sh.get_float( "target_font",
                                 g_shot.target_font ) ), 0.70f, 1.60f );
        }
        if( jo.has_object( "tooltip" ) ) {
            JsonObject tip = jo.get_object( "tooltip" );
            g_tooltip.enabled = tip.get_bool( "enabled", g_tooltip.enabled );
            g_tooltip.alpha_normal = std::max( 0.0f, std::min( 1.0f,
                                              static_cast<float>( tip.get_float( "alpha_normal", g_tooltip.alpha_normal ) ) ) );
            g_tooltip.alpha_lens = std::max( 0.0f, std::min( 1.0f,
                                            static_cast<float>( tip.get_float( "alpha_lens", g_tooltip.alpha_lens ) ) ) );
            g_tooltip.width_normal = std::max( 200.0f, std::min( 1400.0f,
                                               static_cast<float>( tip.get_float( "width_normal", g_tooltip.width_normal ) ) ) );
            g_tooltip.width_lens = std::max( 200.0f, std::min( 1400.0f,
                                             static_cast<float>( tip.get_float( "width_lens", g_tooltip.width_lens ) ) ) );
            g_tooltip.height_normal = std::max( 0.2f, std::min( 0.9f,
                                                static_cast<float>( tip.get_float( "height_normal", g_tooltip.height_normal ) ) ) );
            g_tooltip.height_lens = std::max( 0.2f, std::min( 0.9f,
                                              static_cast<float>( tip.get_float( "height_lens", g_tooltip.height_lens ) ) ) );
            g_tooltip.blocks_per_column = std::max( 1, std::min( 4,
                                           tip.get_int( "blocks_per_column", g_tooltip.blocks_per_column ) ) );
        }
        if( jo.has_object( "offscreen_arrows" ) ) {
            JsonObject arrows = jo.get_object( "offscreen_arrows" );
            g_screen_edge_arrows.enabled = arrows.get_bool( "enabled", g_screen_edge_arrows.enabled );
            g_screen_edge_arrows.alpha = std::max( 0.0f, std::min( 1.0f,
                                            static_cast<float>( arrows.get_float( "alpha", g_screen_edge_arrows.alpha ) ) ) );
            g_screen_edge_arrows.scale = std::max( 0.5f, std::min( 2.0f,
                                            static_cast<float>( arrows.get_float( "scale", g_screen_edge_arrows.scale ) ) ) );
        }
        if( jo.has_array( "tooltip_order" ) ) {
            std::vector<tile_info_block> order;
            for( const JsonValue entry : jo.get_array( "tooltip_order" ) ) {
                const std::string key = entry.get_string();
                for( const tile_info_block block : g_tooltip_order ) {
                    if( key == tooltip_block_key( block ) ) {
                        order.push_back( block );
                    }
                }
            }
            if( order.size() == g_tooltip_order.size() ) {
                g_tooltip_order = order;
            }
        }
        // 现代 UI 下原版侧栏一律停用（HUD 已接管，docs/34 §5.4）；总开关关掉时
        // hud_sidebar_hidden() 返回 false，原版侧栏照原样回来。
        if( g_sidebar_hidden || ui_shell::enabled() ) {
            g_sidebar_pending = true;
        }
        if( !jo.has_object( "modules" ) ) {
            return;
        }
        JsonObject mods = jo.get_object( "modules" );
        for( auto &it : g_modules ) {
            if( !mods.has_object( it.first ) ) {
                continue;
            }
            JsonObject m = mods.get_object( it.first );
            it.second.pos.x = static_cast<float>( m.get_float( "x", it.second.pos.x ) );
            it.second.pos.y = static_cast<float>( m.get_float( "y", it.second.pos.y ) );
            it.second.size.x = static_cast<float>( m.get_float( "w", it.second.size.x ) );
            it.second.size.y = static_cast<float>( m.get_float( "h", it.second.size.y ) );
            it.second.bg_alpha = std::max( 0.0f, std::min( 1.0f,
                                                  static_cast<float>( m.get_float( "bg",
                                                          it.second.bg_alpha ) ) ) );
            auto vis = g_visible.find( it.first );
            if( vis != g_visible.end() ) {
                vis->second = m.get_bool( "visible", vis->second );
            }
            it.second.scale = std::max( 0.5f, std::min( 2.0f,
                                                      static_cast<float>( m.get_float( "scale", it.second.scale ) ) ) );
            if( m.has_object( "opts" ) ) {
                for( const JsonMember opt : m.get_object( "opts" ) ) {
                    it.second.opts[opt.name()] = opt.get_bool();
                }
            }
            it.second.layout_pos = it.second.pos;
        }

        // Rebuild positions from the saved display size so a layout survives a
        // window that was smaller or larger when it was last written.  Old
        // configs without display dimensions keep their coordinates unchanged.
        const ImVec2 display = ImGui::GetIO().DisplaySize;
        if( g_saved_display_w > 0.0f && g_saved_display_h > 0.0f ) {
            reflow_layout( ImVec2( g_saved_display_w, g_saved_display_h ), display );
        }
        for( auto &it : g_modules ) {
            place_module( it.second, display );
        }
    } );
}

// 布局一变（隐藏/恢复侧栏、窗口尺寸变化），所有「记住的像素」都得作废：
//   - 底板：它是某一帧的整屏快照，侧栏一变内容就过期，继续贴回去会和新帧交替，
//     表现就是「侧栏一直闪」；
//   - 小地图纹理：它归 pixel_minimap 所有，resize 时会被重建，我们缓存的那个
//     指针会悬空；而缓存键（宽/高/位置/回合）这时往往没变，于是继续画悬空纹理，
//     表现就是一片大色块。
void invalidate_hud_caches()
{
    g_plate_ready = false;
    g_plate_turn = -1;
    g_minimap_tex = nullptr;
    g_minimap_cache_w = -1;
    g_minimap_cache_h = -1;
    g_minimap_cache_turn = -1;
}

void apply_sidebar( bool hidden )
{
    panel_manager &mgr = panel_manager::get_manager();
    if( hidden ) {
        if( g_old_sidebar_width <= 0 ) {
            // 侧栏宽度就是 panel_manager 的宽度，不是某个 panel 内容的宽度。
            // 取 panels.begin()->get_width() 在窄布局上会得到个位数，恢复时
            // 侧栏只剩几列，里面的 widget 再算 width - 2 就是负数，
            // 一路传到 trim_by_length 触发 debugmsg。
            const int cur = mgr.get_width_right();
            g_old_sidebar_width = cur >= 8 ? cur : 36;
        }
        mgr.set_width( 0 );
    } else {
        mgr.set_width( g_old_sidebar_width >= 8 ? g_old_sidebar_width : 36 );
    }
    invalidate_hud_caches();
    if( g ) {
        if( auto ui = g->create_or_get_main_ui_adaptor() ) {
            ui->mark_resize();
        }
        g->invalidate_main_ui_adaptor();
    }
}

bool module_on( const char *key )
{
    const auto it = g_visible.find( key );
    return it == g_visible.end() || it->second;
}

// 悬停浮层的存活标记：世界循环每轮调用 touch_hover_live()，这里记一个时间戳，
// 浮层在 300ms 租约内每趟 HUD 都画。不能用「消费一次」：一次输入循环会触发多趟
// HUD（鼠标移动的直接重绘 + 循环顶上的 redraw_invalidated），一次性的令牌会被
// 第一趟吃掉，后面几趟浮层就消失，表现为鼠标一动一亮、停住就没。
// 菜单/uilist/施法页跑自己的循环，不会刷新这个时间戳，于是 300ms 后浮层自动收掉。
uint32_t g_hover_live_tick = 0;
constexpr uint32_t hover_live_lease_ms = 300;
// 光标压在 HUD 模块上：此时不画浮层（也不为它重绘，见 game::handle_mouseview）。
bool g_hover_blocked = false;

bool hud_hover_blocked()
{
    // F9 编辑窗自己是一堆 ImGui 控件，世界 tooltip 在它下面闪现毫无意义（用户实测会闪）。
    if( g_edit ) {
        return true;
    }
    // 快捷栏与它的菜单不需要世界 tooltip（实测还会卡顿）。
    if( hotbar_hover_blocked() ) {
        return true;
    }
    const ImVec2 p = ImGui::GetIO().MousePos;
    for( const hud_module_def &def : g_module_defs ) {
        if( !module_on( def.id ) ) {
            continue;
        }
        const auto it = g_modules.find( def.id );
        if( it == g_modules.end() || it->second.size.x <= 0.0f || it->second.size.y <= 0.0f ) {
            continue;
        }
        const hud_module &m = it->second;
        if( p.x >= m.pos.x && p.x <= m.pos.x + m.size.x && p.y >= m.pos.y &&
            p.y <= m.pos.y + m.size.y ) {
            return true;
        }
    }
    return false;
}

float mod_scale( const char *module )
{
    const auto it = g_modules.find( module );
    return it == g_modules.end() ? 1.0f : it->second.scale;
}

bool mod_opt( const char *module, const char *key )
{
    const auto mit = g_modules.find( module );
    if( mit == g_modules.end() ) {
        return true;
    }
    const auto oit = mit->second.opts.find( key );
    return oit == mit->second.opts.end() || oit->second;
}

hud_module *g_current_module = nullptr;
// 正在拖动的模块与抓取偏移：位移在 Begin 之前按鼠标绝对位置应用，
// 既不会慢一帧，掉帧也不会累积误差。
hud_module *g_drag_owner = nullptr;
ImVec2 g_drag_offset( 0.0f, 0.0f );

// 模块外框：圆角玻璃底 + 顶部高光 + 内外两层细描边。画在窗口绘图列表最前面，
// 等于模块自己的背景；ImGui 自带的 1px 直角边框太素，底色也只留 alpha 0。
void draw_module_frame( float alpha )
{
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetWindowPos();
    const ImVec2 ws = ImGui::GetWindowSize();
    const ImVec2 p1( p0.x + ws.x, p0.y + ws.y );
    const float r = 7.0f;
    dl->AddRectFilled( p0, p1,
                       IM_COL32( 9, 10, 12, static_cast<int>( 255.0f * alpha + 0.5f ) ), r );
    // 顶部 1px 高光：圆角之内的一小段，给平面一点厚度感。
    dl->AddLine( ImVec2( p0.x + r, p0.y + 1.0f ), ImVec2( p1.x - r, p0.y + 1.0f ),
                 IM_COL32( 255, 255, 255, 24 ), 1.0f );
    // 内侧亮 1px、外侧暖灰 1px，两层描边比单层更"收边"。
    dl->AddRect( ImVec2( p0.x + 1.0f, p0.y + 1.0f ), ImVec2( p1.x - 1.0f, p1.y - 1.0f ),
                 IM_COL32( 255, 255, 255, 18 ), r - 1.0f, 0, 1.0f );
    dl->AddRect( ImVec2( p0.x + 0.5f, p0.y + 0.5f ), ImVec2( p1.x - 0.5f, p1.y - 0.5f ),
                 IM_COL32( 141, 137, 127, 188 ), r, 0, 1.0f );
}

bool begin_module( const char *key, bool edit, bool framed = true, bool opaque_bg = true )
{
    hud_module &m = g_modules[key];
    g_current_module = &m;
    // 拖动中的模块在本帧 Begin 之前就用鼠标绝对位置重定位：位移不累积、
    // 掉帧也不会漂移，窗口与光标同帧对齐。
    if( g_drag_owner == &m && ImGui::GetIO().MouseDown[0] ) {
        const ImVec2 mp = ImGui::GetIO().MousePos;
        m.layout_pos.x = mp.x - g_drag_offset.x;
        m.layout_pos.y = mp.y - g_drag_offset.y;
    }
    place_module( m, ImGui::GetIO().DisplaySize );
    ImGui::SetNextWindowPos( m.pos, ImGuiCond_Always );
    ImGui::SetNextWindowSize( m.size, ImGuiCond_Always );
    // 有框的模块自己画底和描边（见 draw_module_frame），ImGui 的直角边框让位。
    ImGui::PushStyleColor( ImGuiCol_WindowBg,
                           ( opaque_bg && !framed ) ? ImVec4( 0.020f, 0.020f, 0.020f, 0.74f ) :
                           ImVec4( 0.0f, 0.0f, 0.0f, 0.0f ) );
    ImGui::PushStyleColor( ImGuiCol_Border, ImVec4( 0.0f, 0.0f, 0.0f, 0.0f ) );
    ImGui::PushStyleVar( ImGuiStyleVar_WindowRounding, 7.0f );
    ImGui::PushStyleVar( ImGuiStyleVar_WindowBorderSize, 0.0f );
    const bool is_log = std::string( key ) == "log";
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoNavFocus;
    if( !edit ) {
        // 普通游玩时 HUD 是显示层，不许被点击提到其它窗口前面。
        // 编辑态反过来：允许重叠，按下去的那一块提到最前（ImGui 的
        // UpdateMouseMovingWindowEndFrame 会做 BringWindowToFront）。
        flags |= ImGuiWindowFlags_NoBringToFrontOnFocus;
    }
    // HUD modules are a display overlay during normal play: clicks must reach
    // the map.  Only edit mode makes them interactive (drag / resize), except
    // the log, which takes the mouse over while the pointer is inside it.
    if( ( !edit || ( g_log_passive && is_log ) ) &&
        !( is_log && g_log_interactive ) ) {
        flags |= ImGuiWindowFlags_NoInputs;
    }
    if( is_log && !edit ) {
        // 悬停态窗口有输入，若不锁住会被 ImGui 当成可拖动/可滚动的普通窗口。
        flags |= ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollWithMouse;
    }
    if( !opaque_bg ) {
        flags |= ImGuiWindowFlags_NoBackground;
        ImGui::SetNextWindowBgAlpha( 0.0f );
    }
    if( is_log ) {
        flags |= ImGuiWindowFlags_NoFocusOnAppearing;
        ImGui::PushStyleColor( ImGuiCol_NavHighlight, ImVec4( 0.0f, 0.0f, 0.0f, 0.0f ) );
        g_log_nav_pushed = true;
    }
    ImGui::Begin( key, nullptr, flags );
    // 缩放用 per-window 字号：模块里那些走 ImGui::CalcTextSize 的测量（日志折行、
    // 小地图方位字、widget 排版）会跟着变，和显式乘过 scale 的绘制字号对得上。
    ImGui::SetWindowFontScale( m.scale );
    if( framed && opaque_bg ) {
        draw_module_frame( m.bg_alpha );
    }
    if( std::string( key ) == "log" ) {
        // The shell raises itself to the display front at the end of its own
        // draw; the log must be raised again afterwards to stay above it.
        // 编辑态例外：那时要求自由层序（点击置顶），日志不该永远压在最上面。
        if( !edit ) {
            if( !ImGui::IsAnyItemActive() ) {
            static int last_frame = -1;
            if( last_frame != ImGui::GetFrameCount() ) {
                last_frame = ImGui::GetFrameCount();
                ImGui::BringWindowToDisplayFront( ImGui::GetCurrentWindow() );
            }
        }
        }
        if( g_log_passive ) {
            // NoInputs alone still leaves the window in the hit-test order in
            // this ImGui build; punch a hole so the shell below receives clicks.
            ImGui::SetWindowHitTestHole( ImGui::GetCurrentWindow(),
                                         ImGui::GetWindowPos(), ImGui::GetWindowSize() );
        }
    }
    if( edit ) {
        ImGui::PushStyleColor( ImGuiCol_Button, ImVec4( 0.16f, 0.16f, 0.18f, 0.85f ) );
        ImGui::PushStyleColor( ImGuiCol_ButtonHovered, ImVec4( 0.26f, 0.26f, 0.28f, 0.95f ) );
        ImGui::PushStyleColor( ImGuiCol_ButtonActive, ImVec4( 0.34f, 0.34f, 0.36f, 1.0f ) );
        ImGui::Button( "::##hud_drag", ImVec2( S() * 2.0f, S() * 0.6f ) );
        ImGui::PopStyleColor( 3 );
        if( ImGui::IsItemActive() && ImGui::IsMouseDragging( 0 ) ) {
            if( g_drag_owner != &m ) {
                // 记下「抓取点相对模块左上角」的偏移，之后按绝对位置重定位。
                const ImVec2 mp = ImGui::GetIO().MousePos;
                g_drag_offset = ImVec2( mp.x - m.pos.x, mp.y - m.pos.y );
                g_drag_owner = &m;
            }
            g_layout_dirty = true;
            g_modules_moving = true;
        } else if( g_drag_owner == &m && !ImGui::IsMouseDown( 0 ) ) {
            g_drag_owner = nullptr;
        }
    }
    return true;
}

void end_module()
{
    if( g_edit && g_current_module != nullptr ) {
        hud_module &m = *g_current_module;
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        const ImVec2 mp = ImGui::GetIO().MousePos;
        const float edge = 7.0f;
        const bool near_left = mp.y >= wp.y - edge && mp.y <= wp.y + ws.y + edge &&
                               std::fabs( mp.x - wp.x ) <= edge;
        const bool near_right = mp.y >= wp.y - edge && mp.y <= wp.y + ws.y + edge &&
                                std::fabs( mp.x - ( wp.x + ws.x ) ) <= edge;
        const bool near_bottom = mp.x >= wp.x - edge && mp.x <= wp.x + ws.x + edge &&
                                 std::fabs( mp.y - ( wp.y + ws.y ) ) <= edge;
        const bool near_corner = near_right && near_bottom;

        // 只有点在空白处才算开始缩放。拖拽柄就在窗口左缘附近，不排除命中控件
        // 的话，按拖拽柄会被同时判成「从左缘缩放」：位置每帧前移 delta、尺寸
        // 每帧缩小 delta，表现为拖得越快模块越小。
        if( g_resize_mode == 0 && ImGui::IsMouseClicked( 0 ) &&
            !ImGui::IsAnyItemHovered() && !ImGui::IsAnyItemActive() ) {
            if( near_corner ) {
                g_resize_mode = 4;
            } else if( near_left ) {
                g_resize_mode = 1;
            } else if( near_right ) {
                g_resize_mode = 2;
            } else if( near_bottom ) {
                g_resize_mode = 3;
            }
            if( g_resize_mode != 0 ) {
                g_resize_owner = &m;
            }
        }
        if( g_resize_mode != 0 && g_resize_owner == &m && ImGui::IsMouseDown( 0 ) ) {
            const ImVec2 delta = ImGui::GetIO().MouseDelta;
            if( g_resize_mode == 1 ) {
                const float min_w = 5.0f * S();
                const float new_w = std::max( min_w, m.size.x - delta.x );
                m.pos.x += m.size.x - new_w;
                m.size.x = new_w;
            } else if( g_resize_mode == 2 || g_resize_mode == 4 ) {
                m.size.x = std::max( 5.0f * S(), m.size.x + delta.x );
            }
            if( g_resize_mode == 3 || g_resize_mode == 4 ) {
                m.size.y = std::max( 3.0f * S(), m.size.y + delta.y );
            }
            m.layout_pos = m.pos;
            clamp_module( m, ImGui::GetIO().DisplaySize );
            // 同上：尺寸也只改 m.size，由下一帧的 SetNextWindowSize 生效。
            // 在 Begin() 之后改尺寸会让背景/边框与内容错位。
            g_layout_dirty = true;
            g_modules_moving = true;
        }
        if( ImGui::IsMouseReleased( 0 ) ) {
            g_resize_mode = 0;
            g_resize_owner = nullptr;
        }
        if( g_resize_mode != 0 || near_corner || near_left || near_right || near_bottom ) {
            g_hud_cursor = g_resize_mode == 3 ? ImGuiMouseCursor_ResizeNS :
                           ( g_resize_mode == 1 || g_resize_mode == 2 ) ? ImGuiMouseCursor_ResizeEW :
                           g_resize_mode == 4 ? ImGuiMouseCursor_ResizeNWSE :
                           near_corner ? ImGuiMouseCursor_ResizeNWSE :
                           ( near_left || near_right ) ? ImGuiMouseCursor_ResizeEW :
                           ImGuiMouseCursor_ResizeNS;
            g_hud_cursor_set = true;
        }
    }
    g_current_module = nullptr;
    ImGui::End();
    if( g_log_nav_pushed ) {
        g_log_nav_pushed = false;
        ImGui::PopStyleColor();
    }
    ImGui::PopStyleVar( 2 );
    ImGui::PopStyleColor( 2 );
}

// ---------------- 额外透镜窗口 ----------------
// 有些透镜内容放不进模块矩形：载具模块在右下，拉小之后按 Space 再加高就会顶出屏幕；
// 战斗的护甲数值也挤不进常驻行。这类内容的做法是另开一个窗口——独立矩形、不进
// hud_probe.json、不参与编辑页模块列表、鼠标点击穿透、每帧提到显示最前。
// 位置按模块四边各算一个候选，取与其它模块重叠面积最小的那个，见 begin_lens_window()。

struct hud_rect {
    float x0 = 0.0f;
    float y0 = 0.0f;
    float x1 = 0.0f;
    float y1 = 0.0f;
};

float hud_rect_overlap( const hud_rect &a, const hud_rect &b )
{
    const float w = std::min( a.x1, b.x1 ) - std::max( a.x0, b.x0 );
    const float h = std::min( a.y1, b.y1 ) - std::max( a.y0, b.y0 );
    return ( w > 0.0f && h > 0.0f ) ? w * h : 0.0f;
}

// 本帧已经放好的透镜矩形：后面的透镜把它们也当障碍，两个透镜不会互相压住。
std::vector<hud_rect> g_lens_rects;

ImVec2 begin_lens_window( const char *id, const char *module_id, float content_w, float content_h )
{
    hud_module &m = g_modules[module_id];
    const ImVec2 d = ImGui::GetIO().DisplaySize;
    const float gap = 8.0f;
    const float margin = 12.0f;
    const float pad_x = 6.0f;
    const float pad_y = 5.0f;
    const float w = std::min( content_w + pad_x * 2.0f, d.x - margin * 2.0f );
    const float h = std::min( content_h + pad_y * 2.0f, d.y - margin * 2.0f );

    const hud_rect self{ m.pos.x, m.pos.y, m.pos.x + m.size.x, m.pos.y + m.size.y };
    // 候选 0-3：下、上、右、左。
    hud_rect cand[4] = {
        { self.x0, self.y1 + gap, self.x0 + w, self.y1 + gap + h },
        { self.x0, self.y0 - gap - h, self.x0 + w, self.y0 - gap },
        { self.x1 + gap, self.y0, self.x1 + gap + w, self.y0 + h },
        { self.x0 - gap - w, self.y0, self.x0 - gap, self.y0 + h },
    };
    // 夹回屏幕边距内：只平移，不改尺寸。贴边模块的候选常常大半出屏，
    // 平移回来之后的重叠面积才是真实的重叠面积。
    for( hud_rect &c : cand ) {
        if( c.x0 < margin ) {
            c.x1 += margin - c.x0;
            c.x0 = margin;
        }
        if( c.x1 > d.x - margin ) {
            c.x0 -= c.x1 - ( d.x - margin );
            c.x1 = d.x - margin;
        }
        if( c.y0 < margin ) {
            c.y1 += margin - c.y0;
            c.y0 = margin;
        }
        if( c.y1 > d.y - margin ) {
            c.y0 -= c.y1 - ( d.y - margin );
            c.y1 = d.y - margin;
        }
    }

    std::vector<hud_rect> obstacles;
    for( const hud_module_def &def : g_module_defs ) {
        if( std::string( def.id ) == module_id || !module_on( def.id ) ) {
            continue;
        }
        const hud_module &om = g_modules[def.id];
        if( om.size.x <= 0.0f || om.size.y <= 0.0f ) {
            continue;
        }
        obstacles.push_back( { om.pos.x, om.pos.y, om.pos.x + om.size.x, om.pos.y + om.size.y } );
    }
    obstacles.insert( obstacles.end(), g_lens_rects.begin(), g_lens_rects.end() );

    // 并列时的优先顺序：模块中心指向屏幕中心的主轴方向先试，再试反方向与次轴。
    const float cx = ( self.x0 + self.x1 ) * 0.5f;
    const float cy = ( self.y0 + self.y1 ) * 0.5f;
    const float vx = d.x * 0.5f - cx;
    const float vy = d.y * 0.5f - cy;
    int order[4] = { 0, 1, 2, 3 };
    {
        int k = 0;
        if( std::fabs( vx ) >= std::fabs( vy ) ) {
            order[k++] = vx >= 0.0f ? 2 : 3;
            order[k++] = vx >= 0.0f ? 3 : 2;
            order[k++] = vy >= 0.0f ? 0 : 1;
            order[k++] = vy >= 0.0f ? 1 : 0;
        } else {
            order[k++] = vy >= 0.0f ? 0 : 1;
            order[k++] = vy >= 0.0f ? 1 : 0;
            order[k++] = vx >= 0.0f ? 2 : 3;
            order[k++] = vx >= 0.0f ? 3 : 2;
        }
    }
    int best = order[0];
    float best_overlap = FLT_MAX;
    for( int i = 0; i < 4; i++ ) {
        const hud_rect &c = cand[order[i]];
        float overlap = 0.0f;
        for( const hud_rect &o : obstacles ) {
            overlap += hud_rect_overlap( c, o );
        }
        // 严格小于：重叠相同时保留先试的方向。
        if( overlap < best_overlap - 0.5f ) {
            best_overlap = overlap;
            best = order[i];
        }
    }

    const hud_rect &pick = cand[best];
    ImGui::SetNextWindowPos( ImVec2( pick.x0, pick.y0 ), ImGuiCond_Always );
    ImGui::SetNextWindowSize( ImVec2( w, h ), ImGuiCond_Always );
    ImGui::PushStyleColor( ImGuiCol_WindowBg, ImVec4( 0.0f, 0.0f, 0.0f, 0.0f ) );
    ImGui::PushStyleColor( ImGuiCol_Border, ImVec4( 0.0f, 0.0f, 0.0f, 0.0f ) );
    ImGui::PushStyleVar( ImGuiStyleVar_WindowRounding, 7.0f );
    ImGui::PushStyleVar( ImGuiStyleVar_WindowBorderSize, 0.0f );
    ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( pad_x, pad_y ) );
    ImGui::Begin( id, nullptr,
                  ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                  ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                  ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse |
                  ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoInputs |
                  ImGuiWindowFlags_NoBringToFrontOnFocus );
    // 字号跟所属模块一致，编辑页调内容缩放时透镜一起变。
    ImGui::SetWindowFontScale( m.scale );
    ImGui::BringWindowToDisplayFront( ImGui::GetCurrentWindow() );
    draw_module_frame( m.bg_alpha );
    g_lens_rects.push_back( { pick.x0, pick.y0, pick.x1, pick.y1 } );
    return ImGui::GetCursorScreenPos();
}

void end_lens_window()
{
    ImGui::End();
    ImGui::PopStyleVar( 3 );
    ImGui::PopStyleColor( 2 );
}

// 部位伤情：bleed 等效果都挂在具体部位上（display.cpp 的原版健康页同样读这些）。
const efftype_id effect_bleed( "bleed" );
const efftype_id effect_bite( "bite" );
const efftype_id effect_infected( "infected" );
const efftype_id effect_bandaged( "bandaged" );
const efftype_id effect_disinfected( "disinfected" );
const efftype_id effect_sleep( "sleep" );
const efftype_id effect_lying_down( "lying_down" );
const efftype_id effect_downed( "downed" );

// 状态列要不要显示这个效果：部位伤情已经由上面 6 类汇总表达，姿态由需求模块首行表达。
bool effect_in_status_column( const efftype_id &id )
{
    return !( id == effect_bleed || id == effect_bite || id == effect_infected ||
              id == effect_bandaged || id == effect_disinfected ||
              id == effect_sleep || id == effect_lying_down || id == effect_downed );
}

// effect::disp_name() 就是原版状态页里显示的名字（按强度取档），mod 写 name 就有。
std::string effect_display_name( const effect &e )
{
    return e.disp_name();
}

// 取 UTF-8 首字符当状态列图标。
std::string first_glyph( const std::string &s )
{
    if( s.empty() ) {
        return s;
    }
    const unsigned char c = static_cast<unsigned char>( s[0] );
    std::size_t n = 1;
    if( ( c & 0xE0 ) == 0xC0 ) {
        n = 2;
    } else if( ( c & 0xF0 ) == 0xE0 ) {
        n = 3;
    } else if( ( c & 0xF8 ) == 0xF0 ) {
        n = 4;
    }
    return s.substr( 0, std::min( n, s.size() ) );
}

// 好/坏/中性直接用游戏的消息配色（和日志的类型色同一套）；mod 写了 rating 就跟着变。
ImU32 effect_rating_color( game_message_type r )
{
    nc_color c = msgtype_to_color( r, false );
    return col_u32( cataimgui::imvec4_from_color( c ) );
}

int effect_rating_rank( game_message_type r )
{
    switch( r ) {
        case m_bad:
            return 0;
        case m_mixed:
            return 1;
        case m_warning:
            return 2;
        case m_info:
            return 3;
        case m_good:
            return 5;
        default:
            return 4;
    }
}

// 6 个主部位才有独立血量：手/脚/眼/口的伤害统一结算到 main_part
// （character.cpp:8299-8303），它们自己的 hp_cur 永远是满值，不能用来上色。
// 血量色域连续插值：按百分比在几个停靠色之间线性过渡，不做阈值跳色。
// 阈值会让「半血」和「满血」落在同一档（30/86 曾经还是绿色），渐变才能一眼看出损伤。
ImVec4 body_hp_color( float f )
{
    struct hp_stop {
        float at;
        ImVec4 color;
    };
    static const hp_stop stops[] = {
        { 0.00f, ImVec4( 0.52f, 0.07f, 0.07f, 1.0f ) },  // 濒死深红
        { 0.15f, ImVec4( 0.80f, 0.14f, 0.11f, 1.0f ) },  // 红
        { 0.35f, ImVec4( 0.88f, 0.36f, 0.12f, 1.0f ) },  // 橙红
        { 0.55f, ImVec4( 0.90f, 0.66f, 0.16f, 1.0f ) },  // 橙黄
        { 0.75f, ImVec4( 0.76f, 0.82f, 0.26f, 1.0f ) },  // 黄绿
        { 0.88f, ImVec4( 0.47f, 0.80f, 0.38f, 1.0f ) },  // 浅绿
        { 1.00f, ImVec4( 0.33f, 0.78f, 0.40f, 1.0f ) },  // 健康绿
    };
    const int n = static_cast<int>( sizeof( stops ) / sizeof( stops[0] ) );
    if( f <= stops[0].at ) {
        return stops[0].color;
    }
    for( int i = 1; i < n; i++ ) {
        if( f <= stops[i].at ) {
            const float span = stops[i].at - stops[i - 1].at;
            const float t = span > 0.0f ? ( f - stops[i - 1].at ) / span : 0.0f;
            const ImVec4 &a = stops[i - 1].color;
            const ImVec4 &b = stops[i].color;
            return ImVec4( a.x + ( b.x - a.x ) * t, a.y + ( b.y - a.y ) * t,
                           a.z + ( b.z - a.z ) * t, 1.0f );
        }
    }
    return stops[n - 1].color;
}

// 6 个主部位才有独立血量：手/脚/眼/口的伤害统一结算到 main_part
// （character.cpp:8299-8303），它们自己的 hp_cur 永远是满值，不能用来上色。
ImU32 body_hp_fill( const avatar &u, const bodypart_id &main )
{
    const int cur = u.get_part_hp_cur( main );
    const int mx = std::max( 1, u.get_part_hp_max( main ) );
    return col_u32( body_hp_color( static_cast<float>( cur ) / static_cast<float>( mx ) ) );
}

void draw_needs_text( ImDrawList *dl, const ImVec2 &pos, const std::string &text, float font_size,
                      const ImVec4 &color );

// 人物轮廓：外部贴图，美术资源是 PD 人体剪影（见 docs/38 §7），离线切成 6 块白色
// 掩膜 + 整幅底图 + 每块的外描边，运行时按部位血量给掩膜上色。没有名称、没有数字、
// 没有开关，那些属于透镜（按住 Space）。
// 男女两套图由同一个脚本产出，部位锚点与血条宽度按各自底图量出来，不能共用。
struct hud_body_shape {
    const char *gender;
    float cx[6];
    float cy[6];
    float bw[6];
    SDL_Texture *base = nullptr;
    SDL_Texture *part[6] = {};
    SDL_Texture *edge[6] = {};
    bool tried = false;
    bool logged = false;
    Uint32 retry_at = 0;
};
const char *const g_body_part_ids[6] = { "head", "torso", "arm_r", "arm_l", "leg_r", "leg_l" };

hud_body_shape g_body_male = {
    "male",
    { 0.497f, 0.498f, 0.215f, 0.785f, 0.375f, 0.653f },
    { 0.081f, 0.388f, 0.374f, 0.371f, 0.751f, 0.754f },
    { 0.240f, 0.300f, 0.085f, 0.085f, 0.110f, 0.110f },
};

hud_body_shape g_body_female = {
    "female",
    { 0.522f, 0.505f, 0.135f, 0.857f, 0.334f, 0.653f },
    { 0.084f, 0.357f, 0.338f, 0.336f, 0.715f, 0.713f },
    { 0.320f, 0.368f, 0.116f, 0.110f, 0.195f, 0.183f },
};

// 缺图或创建失败时按 1 秒节流重试，并把失败写进日志。release 构建的过滤是
// "( lev & debugLevel && cl & debugClass ) || lev & D_ERROR || cl & D_MAIN"
// （debug.cpp:1512），D_GAME 类整类被丢弃，只有 D_MAIN 类与 D_ERROR 级能进 debug.log；
// 这里用 D_WARNING + D_MAIN：失败是降级不是崩溃，不需要 D_ERROR 的调用栈与错误标记。
void ensure_body_textures( hud_body_shape &sh )
{
    const Uint32 now = SDL_GetTicks();
    bool missing = sh.base == nullptr;
    for( int i = 0; i < 6 && !missing; i++ ) {
        missing = sh.part[i] == nullptr || sh.edge[i] == nullptr;
    }
    if( sh.tried && ( !missing || now < sh.retry_at ) ) {
        return;
    }
    sh.tried = true;
    sh.retry_at = now + 1000;
    const std::string prefix = PATH_INFO::datadir() + "ui/hud_body_" + sh.gender + "_";
    int failed = 0;
    const auto log_fail = [&]( const std::string &path, const std::string &reason ) {
        failed++;
        if( !sh.logged ) {
            DebugLog( D_WARNING, D_MAIN ) << "HUD body texture failed: " << path << ": " << reason;
        }
    };
    const auto load_tex = [&]( const std::string &path ) -> SDL_Texture * {
        try {
            SDL_Surface_Ptr surf = load_image( path.c_str() );
            SDL_Texture *tex =
                SDL_CreateTextureFromSurface( get_sdl_renderer().get(), surf.get() );
            if( tex == nullptr ) {
                log_fail( path, SDL_GetError() );
                return nullptr;
            }
            SDL_SetTextureBlendMode( tex, SDL_BLENDMODE_BLEND );
            return tex;
        } catch( const std::exception &err ) {
            log_fail( path, err.what() );
            return nullptr;
        }
    };
    if( sh.base == nullptr ) {
        sh.base = load_tex( prefix + "all.png" );
    }
    for( int i = 0; i < 6; i++ ) {
        const std::string base = prefix + g_body_part_ids[i];
        if( sh.part[i] == nullptr ) {
            sh.part[i] = load_tex( base + ".png" );
        }
        if( sh.edge[i] == nullptr ) {
            sh.edge[i] = load_tex( base + "_edge.png" );
        }
    }
    if( failed == 0 ) {
        if( sh.logged ) {
            DebugLog( D_INFO, D_MAIN ) << "HUD body textures recovered: " << sh.gender;
        }
        sh.logged = false;
        sh.retry_at = 0;
    } else {
        sh.logged = true;
    }
}

void draw_body()
{
    avatar &u = get_avatar();
    // 内容缩放只作用在模块内部：字形、血条、透镜字号都乘它，矩形仍由边框拖拽决定。
    const float s = S0() * mod_scale( "body" );
    const ImGuiStyle &style = ImGui::GetStyle();
    hud_module &m = g_modules["body"];
    if( m.size.x <= 0.0f ) {
        m.size.x = 11.0f * s;
    }

    if( !begin_module( "body", g_edit ) ) {
        end_module();
        return;
    }

    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    ImFont *font = ImGui::GetFont();
    const ImU32 shadow = IM_COL32( 0, 0, 0, 200 );

    hud_body_shape &shape = u.male ? g_body_male : g_body_female;
    ensure_body_textures( shape );
    const bodypart_id part_bps[6] = {
        bodypart_str_id( "head" ).id(), bodypart_str_id( "torso" ).id(),
        bodypart_str_id( "arm_r" ).id(), bodypart_str_id( "arm_l" ).id(),
        bodypart_str_id( "leg_r" ).id(), bodypart_str_id( "leg_l" ).id()
    };
    const auto present = [&]( const bodypart_id &bp ) {
        return u.has_part( bp, body_part_filter::equivalent );
    };
    const auto is_broken = [&]( const bodypart_id &bp ) {
        return u.get_part_hp_cur( bp ) <= 0;
    };

    // 高度用满、宽度按贴图比例，居中。
    float aspect = 512.0f / 1169.0f;
    if( shape.base != nullptr ) {
        int tw = 0;
        int th = 0;
        if( SDL_QueryTexture( shape.base, nullptr, nullptr, &tw, &th ) == 0 && tw > 0 &&
            th > 0 ) {
            aspect = static_cast<float>( tw ) / static_cast<float>( th );
        }
    }
    float draw_h = std::max( 1.0f, avail.y );
    float draw_w = draw_h * aspect;
    if( draw_w > std::max( 1.0f, avail.x ) ) {
        draw_w = std::max( 1.0f, avail.x );
        draw_h = draw_w / aspect;
    }
    const ImVec2 b0( origin.x + ( avail.x - draw_w ) * 0.5f, origin.y );
    const ImVec2 b1( b0.x + draw_w, b0.y + draw_h );
    const auto part_pos = [&]( int i ) {
        return ImVec2( b0.x + shape.cx[i] * draw_w, b0.y + shape.cy[i] * draw_h );
    };

    if( shape.base != nullptr ) {
        // 底图先铺成深色，掩膜只盖住内部；边缘会留出 1px 左右的暗描边。
        dl->AddImage( reinterpret_cast<ImTextureID>( shape.base ), b0, b1, ImVec2( 0, 0 ),
                      ImVec2( 1, 1 ), IM_COL32( 8, 8, 10, 255 ) );
        for( int i = 0; i < 6; i++ ) {
            if( !present( part_bps[i] ) || shape.part[i] == nullptr ) {
                continue;
            }
            if( is_broken( part_bps[i] ) ) {
                if( shape.edge[i] != nullptr ) {
                    dl->AddImage( reinterpret_cast<ImTextureID>( shape.edge[i] ), b0, b1,
                                  ImVec2( 0, 0 ), ImVec2( 1, 1 ),
                                  IM_COL32( 176, 176, 168, 210 ) );
                }
                dl->AddImage( reinterpret_cast<ImTextureID>( shape.part[i] ), b0, b1,
                              ImVec2( 0, 0 ), ImVec2( 1, 1 ), IM_COL32( 14, 14, 16, 255 ) );
            } else {
                dl->AddImage( reinterpret_cast<ImTextureID>( shape.part[i] ), b0, b1,
                              ImVec2( 0, 0 ), ImVec2( 1, 1 ), body_hp_fill( u, part_bps[i] ) );
            }
        }
    } else {
        dl->AddRectFilled( b0, b1, IM_COL32( 30, 30, 34, 200 ), 6.0f );
        dl->AddText( font, s * 0.7f, ImVec2( b0.x + 6.0f, b0.y + 6.0f ),
                     IM_COL32( 200, 200, 196, 255 ), t( "Body" ) );
    }

    // ---- 常驻状态列（前景层、模块右侧外侧）：部位伤情汇总 + 角色级持续效果 ----
    struct hud_status {
        std::string icon;
        ImU32 color;
        int count;
        int rank;
    };
    std::vector<hud_status> statuses;
    if( mod_opt( "body", "status" ) ) {
        int n_broken = 0;
        int n_bleed = 0;
        int n_bite = 0;
        int n_infected = 0;
        int n_bandaged = 0;
        int n_disinfected = 0;
        for( int i = 0; i < 6; i++ ) {
            const bodypart_id &bp = part_bps[i];
            if( !present( bp ) ) {
                continue;
            }
            n_broken += is_broken( bp ) ? 1 : 0;
            n_bleed += u.get_effect_int( effect_bleed, bp ) > 0 ? 1 : 0;
            n_bite += u.has_effect( effect_bite, bp ) ? 1 : 0;
            n_infected += u.get_effect_int( effect_infected, bp ) > 0 ? 1 : 0;
            n_bandaged += u.has_effect( effect_bandaged, bp ) ? 1 : 0;
            n_disinfected += u.has_effect( effect_disinfected, bp ) ? 1 : 0;
        }
        if( n_broken > 0 ) {
            statuses.push_back( { "断", IM_COL32( 228, 228, 222, 255 ), n_broken, 0 } );
        }
        if( n_bleed > 0 ) {
            statuses.push_back( { "出", IM_COL32( 232, 84, 72, 255 ), n_bleed, 0 } );
        }
        if( n_bite > 0 ) {
            statuses.push_back( { "咬", IM_COL32( 232, 152, 62, 255 ), n_bite, 0 } );
        }
        if( n_infected > 0 ) {
            statuses.push_back( { "感", IM_COL32( 152, 212, 110, 255 ), n_infected, 0 } );
        }
        if( n_bandaged > 0 ) {
            statuses.push_back( { "包", IM_COL32( 142, 182, 222, 255 ), n_bandaged, 0 } );
        }
        if( n_disinfected > 0 ) {
            statuses.push_back( { "消", IM_COL32( 122, 212, 216, 255 ), n_disinfected, 0 } );
        }
    }
    if( mod_opt( "body", "effects" ) ) {
        // 持续效果：名字首字当图标，颜色取 effect_type::get_rating。
        // mod 新加的效果只要照常写 name/rating，不用任何适配就会出现在列里。
        std::map<std::string, hud_status> by_id;
        for( const effect &e : u.get_effects() ) {
            const efftype_id &id = e.get_id();
            if( !effect_in_status_column( id ) ) {
                continue;
            }
            const auto found = by_id.find( id.str() );
            if( found != by_id.end() ) {
                found->second.count++;
                continue;
            }
            const effect_type *et = e.get_effect_type();
            const game_message_type rating =
                et != nullptr ? et->get_rating( e.get_intensity() ) : m_neutral;
            hud_status st;
            st.icon = first_glyph( effect_display_name( e ) );
            st.color = effect_rating_color( rating );
            st.count = 1;
            st.rank = effect_rating_rank( rating );
            by_id.emplace( id.str(), st );
        }
        std::vector<hud_status> buffs;
        buffs.reserve( by_id.size() );
        for( const auto &it : by_id ) {
            buffs.push_back( it.second );
        }
        std::stable_sort( buffs.begin(), buffs.end(),
        []( const hud_status & a, const hud_status & b ) {
            if( a.rank != b.rank ) {
                return a.rank < b.rank;
            }
            return a.icon < b.icon;
        } );
        statuses.insert( statuses.end(), buffs.begin(), buffs.end() );
    }
    float status_col_w = 0.0f;
    float status_right = 0.0f;
    if( !statuses.empty() ) {
        const float af = s * 0.62f;
        float max_w = 0.0f;
        for( const hud_status &st : statuses ) {
            max_w = std::max( max_w, font->CalcTextSizeA( af, FLT_MAX, 0.0f,
                                                         st.icon.c_str() ).x );
        }
        status_col_w = max_w + af * 0.6f;
        const ImVec2 wpos = ImGui::GetWindowPos();
        const ImVec2 wsize = ImGui::GetWindowSize();
        const float ax0 = wpos.x + wsize.x + 7.0f;
        const float ay0 = wpos.y + style.WindowPadding.y;
        const float bottom = ImGui::GetIO().DisplaySize.y - 4.0f;
        const float step = af + 4.0f;
        float ax = ax0;
        float ay = ay0;
        ImDrawList *fg = ImGui::GetForegroundDrawList();
        for( const hud_status &st : statuses ) {
            if( ay + af > bottom && ay > ay0 ) {
                // 一列放不下就换到更右边一列，不往屏幕外长。
                ax += status_col_w + 6.0f;
                ay = ay0;
            }
            const float gw = font->CalcTextSizeA( af, FLT_MAX, 0.0f, st.icon.c_str() ).x;
            fg->AddText( font, af, ImVec2( ax + 1.0f, ay + 1.0f ), shadow, st.icon.c_str() );
            fg->AddText( font, af, ImVec2( ax, ay ), st.color, st.icon.c_str() );
            if( st.count > 1 ) {
                const std::string n = string_format( "%d", st.count );
                fg->AddText( font, af * 0.66f, ImVec2( ax + gw - af * 0.10f, ay - af * 0.28f ),
                             shadow, n.c_str() );
                fg->AddText( font, af * 0.66f, ImVec2( ax + gw - af * 0.11f, ay - af * 0.29f ),
                             st.color, n.c_str() );
            }
            ay += step;
        }
        status_right = ax + status_col_w;
    }

    const bool lens = mod_opt( "body", "lens" ) && ImGui::IsKeyDown( ImGuiKey_Tab ) &&
                      !ImGui::GetIO().WantTextInput;
    if( !lens ) {
        end_module();
        return;
    }

    // ---- 透镜：部位血条 + 部位伤情图标 + 右侧数值卡片 ----
    const float lf = s * 0.60f;
    for( int i = 0; i < 6; i++ ) {
        const bodypart_id &bp = part_bps[i];
        if( !present( bp ) ) {
            continue;
        }
        const int hp = u.get_part_hp_cur( bp );
        const int mx = std::max( 1, u.get_part_hp_max( bp ) );
        const float bw = std::max( 12.0f, shape.bw[i] * draw_w );
        const float bh = std::max( 4.0f, s * 0.20f );
        const ImVec2 pc = part_pos( i );
        const ImVec2 bar0( pc.x - bw * 0.5f, pc.y - bh * 0.5f );
        const ImVec2 bar1( bar0.x + bw, bar0.y + bh );
        const float frac = static_cast<float>( hp ) / static_cast<float>( mx );

        dl->AddRectFilled( ImVec2( bar0.x - 2.0f, bar0.y - 2.0f ),
                           ImVec2( bar1.x + 2.0f, bar1.y + 2.0f ), IM_COL32( 4, 4, 6, 210 ),
                           bh * 0.5f + 2.0f );
        if( frac > 0.0f ) {
            ImVec4 hc = ImGui::ColorConvertU32ToFloat4( body_hp_fill( u, bp ) );
            hc.x = hc.x + ( 1.0f - hc.x ) * 0.30f;
            hc.y = hc.y + ( 1.0f - hc.y ) * 0.30f;
            hc.z = hc.z + ( 1.0f - hc.z ) * 0.30f;
            dl->AddRectFilled( bar0, ImVec2( bar0.x + bw * frac, bar1.y ),
                               ImGui::ColorConvertFloat4ToU32( hc ), bh * 0.5f );
        }
        dl->AddRect( bar0, bar1, IM_COL32( 255, 255, 255, 110 ), bh * 0.5f, 0, 1.0f );

        // 部位伤情：单字占位 + 强度，逐行居中排在血条下方（每部位最多 2 个）。
        std::vector<std::pair<std::string, ImU32>> icons;
        if( is_broken( bp ) ) {
            icons.emplace_back( "断", IM_COL32( 228, 228, 222, 255 ) );
        }
        const int bleed = u.get_effect_int( effect_bleed, bp );
        if( bleed > 0 ) {
            icons.emplace_back( string_format( "出%d", bleed ), IM_COL32( 232, 84, 72, 255 ) );
        }
        if( u.has_effect( effect_bite, bp ) ) {
            icons.emplace_back( "咬", IM_COL32( 232, 152, 62, 255 ) );
        }
        const int inf = u.get_effect_int( effect_infected, bp );
        if( inf > 0 ) {
            icons.emplace_back( string_format( "感%d", inf ), IM_COL32( 152, 212, 110, 255 ) );
        }
        if( u.has_effect( effect_bandaged, bp ) ) {
            icons.emplace_back( "包", IM_COL32( 142, 182, 222, 255 ) );
        }
        if( u.has_effect( effect_disinfected, bp ) ) {
            icons.emplace_back( "消", IM_COL32( 122, 212, 216, 255 ) );
        }
        if( icons.size() > 2 ) {
            icons.resize( 2 );
        }
        const float nf = lf * 0.8f;
        float iy = bar1.y + 2.0f;
        for( const std::pair<std::string, ImU32> &ic : icons ) {
            const float iw = font->CalcTextSizeA( nf, FLT_MAX, 0.0f, ic.first.c_str() ).x;
            dl->AddText( font, nf, ImVec2( pc.x - iw * 0.5f + 1.0f, iy + 1.0f ), shadow,
                         ic.first.c_str() );
            dl->AddText( font, nf, ImVec2( pc.x - iw * 0.5f, iy ), ic.second, ic.first.c_str() );
            iy += nf + 1.0f;
        }
    }

    // 右侧增量卡片：部位 / 血量 / 累赘 / 保暖。
    ImVec2 part_card0( 0.0f, 0.0f );
    float part_card_bottom = 0.0f;
    {
        const float cf = s * 0.66f;
        const float ch = cf + 7.0f;
        const float pad = 9.0f;
        const std::map<bodypart_id, int> warmth = u.worn.warmth( u );

        float name_w = 0.0f;
        for( int i = 0; i < 6; i++ ) {
            name_w = std::max( name_w, font->CalcTextSizeA(
                                   cf, FLT_MAX, 0.0f,
                                   body_part_name_as_heading( part_bps[i], 1 ).c_str() ).x );
        }
        name_w += cf * 0.4f;
        const float hp_w =
            std::max( font->CalcTextSizeA( cf, FLT_MAX, 0.0f, t( "Health points" ) ).x,
                      font->CalcTextSizeA( cf, FLT_MAX, 0.0f, "000/000" ).x ) + cf * 0.5f;
        const float enc_w =
            std::max( font->CalcTextSizeA( cf, FLT_MAX, 0.0f, t( "Encumbrance" ) ).x,
                      font->CalcTextSizeA( cf, FLT_MAX, 0.0f, "00" ).x ) + cf * 0.5f;
        const float warm_w =
            std::max( font->CalcTextSizeA( cf, FLT_MAX, 0.0f, t( "Warmth" ) ).x,
                      font->CalcTextSizeA( cf, FLT_MAX, 0.0f, "00" ).x ) + cf * 0.5f;
        const float card_w = pad * 2.0f + name_w + hp_w + enc_w + warm_w;
        const float card_h = pad * 2.0f + ch * 7.0f;

        const ImVec2 wpos = ImGui::GetWindowPos();
        const ImVec2 wsize = ImGui::GetWindowSize();
        ImVec2 c0( ( status_right > 0.0f ? status_right : wpos.x + wsize.x ) + 7.0f,
                   wpos.y + style.WindowPadding.y - 2.0f );
        if( c0.x + card_w > ImGui::GetIO().DisplaySize.x - 6.0f ) {
            c0.x = wpos.x - 7.0f - card_w;
        }
        if( c0.x < 4.0f ) {
            c0.x = 4.0f;
        }
        if( c0.y + card_h > ImGui::GetIO().DisplaySize.y - 6.0f ) {
            c0.y = ImGui::GetIO().DisplaySize.y - 6.0f - card_h;
        }
        const ImVec2 c1( c0.x + card_w, c0.y + card_h );
        part_card0 = c0;
        part_card_bottom = c1.y;
        ImDrawList *fg = ImGui::GetForegroundDrawList();
        fg->AddRectFilled( c0, c1, IM_COL32( 10, 10, 12, 232 ), 8.0f );
        fg->AddRect( c0, c1, IM_COL32( 128, 128, 124, 90 ), 8.0f, 0, 1.0f );
        const ImU32 faint = IM_COL32( 150, 150, 146, 255 );
        const ImU32 dim = IM_COL32( 226, 226, 222, 255 );
        float cy = c0.y + pad;
        fg->AddText( font, cf, ImVec2( c0.x + pad, cy ), faint, t( "Part" ) );
        fg->AddText( font, cf, ImVec2( c0.x + pad + name_w, cy ), faint,
                     t( "Health points" ) );
        fg->AddText( font, cf, ImVec2( c0.x + pad + name_w + hp_w, cy ), faint,
                     t( "Encumbrance" ) );
        fg->AddText( font, cf, ImVec2( c0.x + pad + name_w + hp_w + enc_w, cy ), faint,
                     t( "Warmth" ) );
        cy += ch;
        for( int i = 0; i < 6; i++ ) {
            const bodypart_id &bp = part_bps[i];
            const int enc = u.get_part_encumbrance( bp );
            const auto w_it = warmth.find( bp );
            const int warm = w_it == warmth.end() ? 0 : w_it->second;
            nc_color ec = display::encumb_color( enc );
            const int hp = u.get_part_hp_cur( bp );
            const int mx = std::max( 1, u.get_part_hp_max( bp ) );
            fg->AddText( font, cf, ImVec2( c0.x + pad, cy ), dim,
                         body_part_name_as_heading( bp, 1 ).c_str() );
            fg->AddText( font, cf, ImVec2( c0.x + pad + name_w, cy ),
                         col_u32( ImGui::ColorConvertU32ToFloat4( body_hp_fill( u, bp ) ) ),
                         string_format( "%d/%d", hp, mx ).c_str() );
            fg->AddText( font, cf, ImVec2( c0.x + pad + name_w + hp_w, cy ),
                         col_u32( cataimgui::imvec4_from_color( ec ) ),
                         string_format( "%d", enc ).c_str() );
            fg->AddText( font, cf, ImVec2( c0.x + pad + name_w + hp_w + enc_w, cy ), dim,
                         string_format( "%d", warm ).c_str() );
            cy += ch;
        }
    }

    // ---- 透镜：效果清单（完整名字 + 强度 + 剩余时间）----
    // 状态列只放首字图标，mod 效果要靠这张卡片才能读到全名。
    {
        struct eff_row {
            std::string name;
            int intensity = 1;
            int rank = 4;
            std::string time;
        };
        std::map<std::string, eff_row> rows;
        for( const effect &e : u.get_effects() ) {
            const efftype_id &id = e.get_id();
            if( !effect_in_status_column( id ) ) {
                continue;
            }
            const std::string name = effect_display_name( e );
            if( name.empty() ) {
                // hunger_blank 之类没有显示名的标记效果，不占列位也不进清单。
                continue;
            }
            const auto found = rows.find( name );
            if( found != rows.end() ) {
                found->second.intensity = std::max( found->second.intensity, e.get_intensity() );
                continue;
            }
            eff_row r;
            r.name = name;
            const effect_type *et = e.get_effect_type();
            r.intensity = e.get_intensity();
            r.rank = effect_rating_rank(
                         et != nullptr ? et->get_rating( e.get_intensity() ) : m_neutral );
            r.time = e.is_permanent() ? t( "Permanent" )
                     : to_string_approx( e.get_duration(), false );
            rows.emplace( name, r );
        }
        if( !rows.empty() ) {
            const float cf = s * 0.66f;
            const float ch = cf + 7.0f;
            const float pad = 9.0f;
            float name_w = font->CalcTextSizeA( cf, FLT_MAX, 0.0f, t( "Effects" ) ).x;
            float tail_w = 0.0f;
            for( const auto &it : rows ) {
                name_w = std::max( name_w, font->CalcTextSizeA(
                                       cf, FLT_MAX, 0.0f, it.second.name.c_str() ).x );
                const std::string tail = ( it.second.intensity > 1
                                           ? string_format( "x%d ", it.second.intensity )
                                           : std::string() ) + it.second.time;
                tail_w = std::max( tail_w, font->CalcTextSizeA(
                                       cf, FLT_MAX, 0.0f, tail.c_str() ).x );
            }
            name_w += cf * 1.4f;
            float card_w = pad * 2.0f + name_w + tail_w;
            card_w = std::min( card_w, ImGui::GetIO().DisplaySize.x * 0.42f );
            std::vector<const std::pair<const std::string, eff_row> *> ordered;
            ordered.reserve( rows.size() );
            for( const auto &it : rows ) {
                ordered.push_back( &it );
            }
            std::stable_sort( ordered.begin(), ordered.end(),
            []( const std::pair<const std::string, eff_row> *a,
            const std::pair<const std::string, eff_row> *b ) {
                if( a->second.rank != b->second.rank ) {
                    return a->second.rank < b->second.rank;
                }
                return a->first < b->first;
            } );
            const float room = ImGui::GetIO().DisplaySize.y - 6.0f - ( part_card_bottom + 6.0f );
            int max_rows = std::max( 2, static_cast<int>( ( room - pad * 2.0f - ch ) / ch ) );
            max_rows = std::min<int>( max_rows, 12 );
            const int shown = std::min<int>( static_cast<int>( ordered.size() ), max_rows );
            const bool more = static_cast<int>( ordered.size() ) > shown;
            const float card_h = pad * 2.0f + ch * ( 1 + shown + ( more ? 1 : 0 ) );
            ImVec2 c0( part_card0.x, part_card_bottom + 6.0f );
            if( c0.y + card_h > ImGui::GetIO().DisplaySize.y - 6.0f ) {
                c0.y = ImGui::GetIO().DisplaySize.y - 6.0f - card_h;
            }
            c0.y = std::max( 4.0f, c0.y );
            const ImVec2 c1( c0.x + card_w, c0.y + card_h );
            ImDrawList *fg = ImGui::GetForegroundDrawList();
            fg->AddRectFilled( c0, c1, IM_COL32( 10, 10, 12, 232 ), 8.0f );
            fg->AddRect( c0, c1, IM_COL32( 128, 128, 124, 90 ), 8.0f, 0, 1.0f );
            const ImU32 faint = IM_COL32( 150, 150, 146, 255 );
            const ImU32 dim = IM_COL32( 226, 226, 222, 255 );
            fg->PushClipRect( c0, c1, true );
            float cy = c0.y + pad;
            fg->AddText( font, cf, ImVec2( c0.x + pad, cy ), faint, t( "Effects" ) );
            fg->AddText( font, cf, ImVec2( c0.x + pad + name_w, cy ), faint, t( "Remaining" ) );
            cy += ch;
            for( int i = 0; i < shown; i++ ) {
                const eff_row &r = ordered[i]->second;
                fg->AddText( font, cf, ImVec2( c0.x + pad, cy ), dim, r.name.c_str() );
                const std::string tail = ( r.intensity > 1
                                           ? string_format( "x%d ", r.intensity )
                                           : std::string() ) + r.time;
                fg->AddText( font, cf, ImVec2( c0.x + pad + name_w, cy ), dim, tail.c_str() );
                cy += ch;
            }
            if( more ) {
                fg->AddText( font, cf, ImVec2( c0.x + pad, cy ), faint,
                             string_format( "+%d",
                                            static_cast<int>( ordered.size() ) - shown ).c_str() );
            }
            fg->PopClipRect();
        }
    }

    end_module();
}

// ---------------- needs 模块 ----------------
// 规格见 docs/38-模块总表与布局.md §5：分级状态用词、有上限的量用条。
// 状态词与颜色全部来自 display::*_text_color（与原版侧栏一致，中文来自游戏词表）；
// 资源条的数字形态跟原版 widget，原版没有数字形态的体力用百分比。

struct hud_needs_bar {
    std::string key;      // 稳定 id，hud_probe.json 的持久化 key
    std::string label;
    float frac = 0.0f;
    std::string text;
    ImVec4 color = ImVec4( 0.60f, 0.60f, 0.60f, 0.95f );
    bool enabled = true;  // 编辑页勾选
    bool visible = true;  // 值为 0 且 W_DISABLED_WHEN_EMPTY 时不画
};

struct hud_needs_cell {
    std::string label;
    std::string value;
    nc_color color = c_light_gray;
    bool hidden = false;  // 没有测量仪器（辐射）
};

float needs_clamp01( double v )
{
    return static_cast<float>( std::max( 0.0, std::min( 1.0, v ) ) );
}

ImVec4 stamina_tier( float frac )
{
    // 与原版 stamina 的 5 档同序：红 → 浅红 → 黄 → 浅绿 → 绿（stamina.json）。
    if( frac < 0.2f ) {
        return ImVec4( 0.78f, 0.22f, 0.20f, 0.95f );
    }
    if( frac < 0.4f ) {
        return ImVec4( 0.86f, 0.42f, 0.30f, 0.95f );
    }
    if( frac < 0.6f ) {
        return ImVec4( 0.85f, 0.72f, 0.25f, 0.95f );
    }
    if( frac < 0.8f ) {
        return ImVec4( 0.55f, 0.75f, 0.35f, 0.95f );
    }
    return ImVec4( 0.36f, 0.72f, 0.40f, 0.95f );
}

hud_needs_cell needs_text_cell( const char *label,
                                const std::pair<std::string, nc_color> &text )
{
    hud_needs_cell cell;
    cell.label = t( label );
    cell.value = text.first;
    cell.color = text.second;
    if( cell.value.empty() ) {
        // 原版把「不饿也不撑」「不渴」「不困」「不痛」画成空串；
        // 固定格要显示占位词，否则格子看起来缺一块。
        cell.value = t( "Nominal" );
        cell.color = c_light_gray;
    }
    return cell;
}

hud_needs_cell needs_focus_cell( avatar &u )
{
    hud_needs_cell cell;
    cell.label = t( "Focus" );
    const int focus = u.get_focus();
    cell.value = string_format( "%d", focus );
    // 原版 focus.json 的 4 色，90..110 不染色（widget.cpp:687-692）。
    if( focus >= 90 && focus <= 110 ) {
        cell.color = c_white;
    } else if( focus < 50 ) {
        cell.color = c_red;
    } else if( focus < 90 ) {
        cell.color = c_light_red;
    } else if( focus < 150 ) {
        cell.color = c_light_green;
    } else {
        cell.color = c_green;
    }
    return cell;
}

struct rad_tier_entry {
    int max_rad;
    const char *word;
    nc_color color;
};

hud_needs_cell needs_rad_cell()
{
    static const flag_id flag_rad_detect( "RAD_DETECT" );
    avatar &u = get_avatar();
    int reading = -1;
    u.cache_visit_items_with( flag_rad_detect, [&]( const item & it ) {
        if( u.is_worn( it ) || u.is_wielding( it ) ) {
            reading = std::max( reading, it.irradiation );
        }
    } );
    hud_needs_cell cell;
    cell.label = t( "Radiation" );
    if( reading < 0 ) {
        // 原版 rad_badge_desc 只在穿戴/手持 RAD_DETECT 装备时出现，这里同规则。
        cell.hidden = true;
        return cell;
    }
    // 档位同 output.cpp:2838-2845；词条用自己的：原版 orange 档的中文撞上了
    // 水果词条（zh_CN.po 把 "orange" 译成「橙子」）。
    static const std::array<rad_tier_entry, 6> tiers = { {
            { 0,   "green",  c_white_green },
            { 30,  "blue",   c_light_blue },
            { 60,  "yellow", c_yellow },
            { 120, "orange", c_light_red },
            { 240, "red",    c_red },
            { 500, "black",  c_magenta },
        } };
    for( const rad_tier_entry &tier : tiers ) {
        if( reading <= tier.max_rad ) {
            cell.value = t( tier.word );
            cell.color = tier.color;
            break;
        }
    }
    return cell;
}

std::vector<hud_needs_bar> needs_bars( avatar &u )
{
    std::vector<hud_needs_bar> out;
    const auto enabled_for = []( const std::string & key ) {
        const auto it = g_res_enabled.find( key );
        return it == g_res_enabled.end() ? true : it->second;
    };

    // 体力：常驻。原版侧栏只有字符条、没有数字，这里用百分比（条自身就是比例）。
    {
        const int cur = static_cast<int>( u.get_stamina() );
        const int vmax = std::max( 1, static_cast<int>( u.get_stamina_max() ) );
        hud_needs_bar b;
        b.key = "core:stamina";
        b.label = t( "Stamina" );
        b.frac = needs_clamp01( static_cast<double>( cur ) / vmax );
        b.text = string_format( "%d%%", static_cast<int>( b.frac * 100.0f + 0.5f ) );
        b.color = stamina_tier( b.frac );
        out.push_back( b );
    }
    // 负重：常驻，排在耐力后面。文字用原版 carry_weight_value 的「实际/上限 kg」写法。
    {
        hud_needs_bar b;
        b.key = "core:carry";
        b.label = t( "Load" );
        const std::pair<std::string, nc_color> cw = display::carry_weight_value_color( u );
        b.text = cw.first;
        nc_color cw_color = cw.second;
        b.color = cataimgui::imvec4_from_color( cw_color );
        const int cap = units::to_gram( u.weight_capacity() );
        const int cur = units::to_gram( u.weight_carried() );
        b.frac = cap > 0 ? needs_clamp01( static_cast<double>( cur ) / cap ) : 1.0f;
        b.enabled = enabled_for( b.key );
        out.push_back( b );
    }
    // 电力：有仿生电量才显示；数值照原版 power_text（mJ/J/kJ 自动换单位）。
    if( u.has_max_power() ) {
        const std::pair<std::string, nc_color> pwr = display::power_text_color( u );
        hud_needs_bar b;
        b.key = "core:power";
        b.label = t( "Power" );
        const long long power_max = std::max<long long>( 1, u.get_max_power_level().value() );
        b.frac = needs_clamp01( static_cast<double>( u.get_power_level().value() ) / power_max );
        b.text = pwr.first;
        nc_color pwr_color = pwr.second;
        b.color = cataimgui::imvec4_from_color( pwr_color );
        b.enabled = enabled_for( b.key );
        out.push_back( b );
    }
    // 魔力：mana/max_mana 配对成一条，文字「当前/上限」（原版 custom_mana_total_num_layout）。
    const widget *mana_w = nullptr;
    const widget *mana_max_w = nullptr;
    for( const widget &w : widget::get_all() ) {
        if( w._style == "layout" ) {
            continue;
        }
        if( mana_w == nullptr && w._var == widget_var::mana ) {
            mana_w = &w;
        } else if( mana_max_w == nullptr && w._var == widget_var::max_mana ) {
            mana_max_w = &w;
        }
    }
    if( mana_w != nullptr && mana_max_w != nullptr ) {
        const int cur = mana_w->get_var_value( u );
        const int vmax = mana_max_w->get_var_value( u );
        if( vmax > 0 ) {
            widget &mw = const_cast<widget &>( *mana_w );
            mw.set_default_var_range( u );
            hud_needs_bar b;
            b.key = "widget:" + mana_w->getId().str();
            b.label = mana_w->_label.translated();
            if( b.label.empty() ) {
                b.label = t( "Mana" );
            }
            b.frac = needs_clamp01( static_cast<double>( cur ) / vmax );
            b.text = string_format( "%d/%d", cur, vmax );
            nc_color col = mw.value_color( cur );
            if( col == c_unset ) {
                col = c_light_blue;
            }
            b.color = cataimgui::imvec4_from_color( col );
            b.enabled = enabled_for( b.key );
            out.push_back( b );
        }
    }
    // mod 资源：var=custom。上限取 custom_var.range 末项，颜色取 widget 自己的档位。
    std::set<std::string> seen_labels;
    std::vector<hud_needs_bar> custom;
    for( const widget &cw : widget::get_all() ) {
        if( cw._var != widget_var::custom ) {
            continue;
        }
        if( cw._style == "layout" || cw._style == "text" || cw._style == "clause" ||
            cw._style == "symbol" || cw._style == "legend" ) {
            continue;
        }
        const std::string label = cw._label.translated();
        if( label.empty() || seen_labels.count( label ) != 0 ) {
            continue;
        }
        widget &w = const_cast<widget &>( cw );
        w.set_default_var_range( u );
        const int cur = w.get_var_value( u );
        const int vmax = w._var_max;
        if( vmax <= 0 ) {
            continue;
        }
        seen_labels.insert( label );
        hud_needs_bar b;
        b.key = "widget:" + cw.getId().str();
        b.label = label;
        b.frac = needs_clamp01( static_cast<double>( std::max( cur, 0 ) ) / vmax );
        // mod 自己的文字是「当前  Max: 上限」（Xedra），这里压成条上的「当前/上限」。
        b.text = string_format( "%d/%d", cur, vmax );
        nc_color col = w.value_color( cur );
        if( col == c_unset ) {
            col = c_light_gray;
        }
        b.color = cataimgui::imvec4_from_color( col );
        b.enabled = enabled_for( b.key );
        b.visible = !( cur <= 0 && cw.has_flag( "W_DISABLED_WHEN_EMPTY" ) );
        custom.push_back( b );
    }
    std::sort( custom.begin(), custom.end(),
    []( const hud_needs_bar & a, const hud_needs_bar & b ) {
        return a.label < b.label;
    } );
    out.insert( out.end(), custom.begin(), custom.end() );
    return out;
}

void draw_needs_text( ImDrawList *dl, const ImVec2 &pos, const std::string &text, float font_size,
                      const ImVec4 &color )
{
    dl->AddText( ImGui::GetFont(), font_size, pos, col_u32( color ), text.c_str() );
}

// 单元格放不下时按像素截断并补省略号，避免右列文字压到下一格。
std::string needs_ellipsize( const std::string &text, float font_size, float max_px )
{
    ImFont *font = ImGui::GetFont();
    if( max_px <= 0.0f ||
        font->CalcTextSizeA( font_size, FLT_MAX, 0.0f, text.c_str() ).x <= max_px ) {
        return text;
    }
    std::string out = text;
    while( !out.empty() ) {
        std::size_t cut = out.size() - 1;
        while( cut > 0 && ( static_cast<unsigned char>( out[cut] ) & 0xC0 ) == 0x80 ) {
            cut--;
        }
        out.erase( cut );
        const std::string with = out + "…";
        if( font->CalcTextSizeA( font_size, FLT_MAX, 0.0f, with.c_str() ).x <= max_px ) {
            return with;
        }
    }
    return "…";
}

// 战斗护甲数值透镜：六个部位 × 四种伤害（钝/斩/刺/弹）的有效防护值。数值取自
// Character::get_armor_type()（穿着层 + 仿生 + 突变 + 部位自身，character_armor.cpp:70），
// 部位与战斗模块的护甲行同一套（右侧代表）。透镜内容放不进常驻行，所以单独开窗口。
void draw_combat_armor_lens()
{
    avatar &u = get_avatar();
    const float s = S0() * mod_scale( "combat" );
    const float fs = s * 0.80f;
    const float row_h = fs + 7.0f;
    const ImVec4 dim( 0.88f, 0.88f, 0.86f, 1.0f );
    const ImVec4 faint( 0.52f, 0.52f, 0.50f, 1.0f );
    const ImVec4 head( 0.74f, 0.74f, 0.72f, 1.0f );

    struct part_row {
        const char *bp;
        const char *label;
    };
    const std::array<part_row, 6> parts = { {
            { "head", "Head" }, { "torso", "Torso" }, { "arm_r", "Arms" },
            { "leg_r", "Legs" }, { "hand_r", "Hands" }, { "foot_r", "Feet" },
        } };
    const std::array<std::pair<const char *, const char *>, 4> types = { {
            { "bash", "Bash" }, { "cut", "Cut" }, { "stab", "Stab" }, { "bullet", "Bullet" },
        } };

    ImFont *font = ImGui::GetFont();
    const auto text_w = [&]( const std::string & text ) {
        return font->CalcTextSizeA( fs, FLT_MAX, 0.0f, text.c_str() ).x;
    };

    float label_w = 0.0f;
    for( const part_row &p : parts ) {
        label_w = std::max( label_w, text_w( t( p.label ) ) );
    }
    float col_w[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    for( int c = 0; c < 4; c++ ) {
        col_w[c] = text_w( t( types[c].second ) );
    }
    std::array<std::array<int, 4>, 6> vals{};
    for( int r = 0; r < 6; r++ ) {
        for( int c = 0; c < 4; c++ ) {
            vals[r][c] = u.get_armor_type( damage_type_id( types[c].first ),
                                           bodypart_str_id( parts[r].bp ).id() );
            col_w[c] = std::max( col_w[c], text_w( string_format( "%d", vals[r][c] ) ) );
        }
    }

    const float gap = fs * 0.55f;
    const float total_w = label_w + gap +
                          ( col_w[0] + col_w[1] + col_w[2] + col_w[3] ) + gap * 4.0f;
    const ImVec2 origin = begin_lens_window( "##hud_combat_lens", "combat", total_w,
                                             static_cast<float>( 7 ) * row_h );
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float y = origin.y;
    float x = origin.x + label_w + gap;
    for( int c = 0; c < 4; c++ ) {
        dl->AddText( font, fs, ImVec2( x, y ), col_u32( head ), t( types[c].second ) );
        x += col_w[c] + gap;
    }
    y += row_h;
    for( int r = 0; r < 6; r++ ) {
        dl->AddText( font, fs, ImVec2( origin.x, y ), col_u32( faint ), t( parts[r].label ) );
        x = origin.x + label_w + gap;
        for( int c = 0; c < 4; c++ ) {
            const std::string num = string_format( "%d", vals[r][c] );
            // 数字右对齐；零值压暗，透镜是扫一眼用的，先看非零。
            dl->AddText( font, fs,
                         ImVec2( x + col_w[c] - text_w( num ), y ),
                         col_u32( vals[r][c] > 0 ? dim : faint ), num.c_str() );
            x += col_w[c] + gap;
        }
        y += row_h;
    }
    end_lens_window();
}

// 战斗模块：持握、武术架势与增益、速度/移动耗时/声音、护甲六部位。
// 行数由内容决定（buff 有才占一行），高度在 Begin 之前算好，向下长。
void draw_combat()
{
    avatar &u = get_avatar();
    const ImGuiStyle &style = ImGui::GetStyle();
    const float s = S0() * mod_scale( "combat" );
    const float font = s * 0.85f;
    const float row_h = font + 7.0f;
    const float sep_h = s * 0.30f;

    const std::string wield = remove_color_tags( u.weapname() );
    std::string style_name = u.martial_arts_data->selected_style_name( u );
    std::string buffs;
    for( const effect &eff : u.get_effects() ) {
        const std::string id = eff.get_id().str();
        if( id.rfind( "mabuff:", 0 ) != 0 ) {
            continue;
        }
        if( !buffs.empty() ) {
            buffs += " | ";
        }
        buffs += eff.disp_name();
    }

    const bool opt_stance = mod_opt( "combat", "stance" );
    const bool opt_econ = mod_opt( "combat", "economy" );
    const bool opt_armor = mod_opt( "combat", "armor" );
    const bool want_sep = opt_armor && ( opt_stance || opt_econ );
    int rows = 0;
    if( opt_stance ) {
        rows += 2 + ( buffs.empty() ? 0 : 1 );
    }
    if( opt_econ ) {
        rows += 1;
    }
    if( opt_armor ) {
        rows += 6;
    }
    hud_module &m = g_modules["combat"];
    if( m.size.x <= 0.0f ) {
        m.size.x = 16.0f * s;
    }
    const float content_h = style.WindowPadding.y * 2.0f + rows * row_h +
                            ( want_sep ? sep_h : 0.0f );
    if( m.size.y < content_h ) {
        m.size.y = content_h;
        clamp_module( m, ImGui::GetIO().DisplaySize );
    }

    if( !begin_module( "combat", g_edit ) ) {
        end_module();
        return;
    }

    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float avail = std::max( 1.0f, ImGui::GetContentRegionAvail().x );
    const ImVec4 dim( 0.88f, 0.88f, 0.86f, 1.0f );
    const ImVec4 faint( 0.52f, 0.52f, 0.50f, 1.0f );
    const ImVec4 val( 0.95f, 0.95f, 0.93f, 0.98f );

    // 物品名自带颜色标签：取第一个标签的颜色作文字色，再剥掉标签绘制。
    // get_color_from_tag 只认"字符串以 '<' 开头"，而 weapname()/tname() 是"名字在前、
    // 弹药颜色标签在后"（"Glock 19 (<color_c_white>17/17</color>)"），直接传整串会落进
    // non_color_tag 分支，返回默认构造的 nc_color()（pair 0 → 调色板 0 号 = 纯黑），
    // 于是整行武器名黑得看不清（用户 2026-12-09 反馈世界层战斗 UI）。这里从第一个 '<'
    // 起解析，并校验确实是一个开标签，否则回退正文色。
    const auto value_color = []( const std::string &text ) -> ImVec4 {
        const std::size_t tag_pos = text.find( '<' );
        if( tag_pos != std::string::npos ) {
            color_tag_parse_result tag = get_color_from_tag( text.substr( tag_pos ) );
            if( tag.type == color_tag_parse_result::open_color_tag ) {
                return cataimgui::imvec4_from_color( tag.color );
            }
        }
        return ImVec4( 0.95f, 0.95f, 0.93f, 0.98f );
    };

    float label_w = ImGui::GetFont()->CalcTextSizeA( font, FLT_MAX, 0.0f, t( "Torso" ) ).x;
    label_w += font * 0.45f;

    float y = origin.y + 1.0f;
    const auto text_row = [&]( const char *label, const std::string &value,
    const ImVec4 & color ) {
        draw_needs_text( dl, ImVec2( origin.x + 1.0f, y ), label, font, dim );
        const std::string shown = needs_ellipsize( value, font, avail - label_w - 2.0f );
        draw_needs_text( dl, ImVec2( origin.x + 1.0f + label_w, y ), shown, font, color );
        y += row_h;
    };

    if( opt_stance ) {
        text_row( t( "Wield" ), wield, value_color( u.weapname() ) );
        if( style_name.empty() ) {
            text_row( t( "Style" ), t( "None" ), faint );
        } else {
            text_row( t( "Style" ), style_name, val );
        }
        if( !buffs.empty() ) {
            text_row( t( "Buffs" ), buffs, val );
        }
    }

    // 行动经济：速度是每回合行动点基准（100 正常），耗时是当前地形/姿态下一步的代价，
    // 声音是本回合制造的噪音强度（决定怪物能否听到）。
    if( opt_econ ) {
        const float ly = y + font * 0.5f;
        const std::string speed = string_format( "%d", u.get_speed() );
        const std::string cost = string_format( "%d", u.run_cost( 100 ) );
        const std::string noise = string_format( "%d", u.volume );
        float x = origin.x + 1.0f;
        const auto pair = [&]( const char *label, const std::string & value ) {
            draw_needs_text( dl, ImVec2( x, y ), label, font, dim );
            x += ImGui::GetFont()->CalcTextSizeA( font, FLT_MAX, 0.0f, label ).x + 6.0f;
            draw_needs_text( dl, ImVec2( x, y ), value, font, val );
            x += ImGui::GetFont()->CalcTextSizeA( font, FLT_MAX, 0.0f, value.c_str() ).x + 14.0f;
        };
        pair( t( "Speed" ), speed );
        pair( t( "Move cost" ), cost );
        pair( t( "Sound" ), noise );
        ( void )ly;
        y += row_h;
    }

    // 分隔线只在护甲与上方内容之间画
    if( want_sep ) {
        const float line_y = y + sep_h * 0.35f;
        dl->AddLine( ImVec2( origin.x, line_y ), ImVec2( origin.x + avail, line_y ),
                     IM_COL32( 255, 255, 255, 26 ), 1.0f );
        y += sep_h;
    }

    // 护甲：六部位最外层，一行一个部位（两列会把长物品名截得太狠）。
    if( opt_armor ) {
        const std::array<std::pair<const char *, const char *>, 6> armor = { {
                { "head", "Head" }, { "torso", "Torso" }, { "arm_r", "Arms" },
                { "leg_r", "Legs" }, { "hand_r", "Hands" }, { "foot_r", "Feet" },
            } };
        for( std::size_t i = 0; i < armor.size(); i++ ) {
            const float ry = y + static_cast<float>( i ) * row_h;
            const std::string label = t( armor[i].second );
            const std::string raw = u.worn.get_armor_display( bodypart_str_id( armor[i].first ).id() );
            // 只显示最外层这件：物品名后面的「 > 内容物」是容器后缀，去掉。
            std::string shown = remove_color_tags( raw );
            const std::size_t arrow = shown.find( " > " );
            if( arrow != std::string::npos ) {
                shown = shown.substr( 0, arrow );
            }
            draw_needs_text( dl, ImVec2( origin.x + 1.0f, ry ), label, font, dim );
            const std::string cut = needs_ellipsize( shown, font, avail - label_w - 2.0f );
            const ImVec4 col = shown == "-" ? faint : value_color( raw );
            draw_needs_text( dl, ImVec2( origin.x + 1.0f + label_w, ry ), cut, font, col );
        }
        y += row_h * static_cast<float>( armor.size() );
    }

    end_module();
    // 护甲数值放不进常驻行（6 部位 × 4 种伤害），按住 Space 另开一个透镜窗口。
    if( mod_opt( "combat", "lens" ) && g_detail ) {
        draw_combat_armor_lens();
    }
}

void draw_needs()
{
    avatar &u = get_avatar();
    const std::vector<hud_needs_bar> all_bars = needs_bars( u );
    std::vector<const hud_needs_bar *> bars;
    for( const hud_needs_bar &b : all_bars ) {
        if( b.enabled && b.visible ) {
            bars.push_back( &b );
        }
    }

    const float s = S0() * mod_scale( "needs" );
    const ImGuiStyle &style = ImGui::GetStyle();
    const bool opt_posture = mod_opt( "needs", "posture" );
    const bool opt_grid = mod_opt( "needs", "grid" );
    const bool opt_bars = mod_opt( "needs", "bars" );
    const float top_h = opt_posture ? ImGui::GetTextLineHeight() + 2.0f : 0.0f;
    const float grid_font = s * 0.85f;
    const float grid_row = grid_font + 6.0f;
    const float sep_h = s * 0.30f;
    const float bar_h = s * 0.95f;
    const float bar_gap = s * 0.18f;
    const float bars_h = ( opt_bars && !bars.empty() ) ? bars.size() * ( bar_h + bar_gap ) : 0.0f;

    hud_module &m = g_modules["needs"];
    if( m.size.x <= 0.0f ) {
        m.size.x = 12.0f * s;
    }
    const float content_h = style.WindowPadding.y * 2.0f + top_h +
                            ( opt_grid ? 4.0f + grid_row * 5.0f : 0.0f ) +
                            ( bars_h > 0.0f ? sep_h + bars_h : 0.0f );
    // 条数不限、不裁切：内容高于当前矩形就往上长，底边不动。
    if( m.size.y < content_h ) {
        const float bottom = m.layout_pos.y + m.size.y;
        m.size.y = content_h;
        m.layout_pos.y = bottom - m.size.y;
        place_module( m, ImGui::GetIO().DisplaySize );
    }

    if( !begin_module( "needs", g_edit ) ) {
        end_module();
        return;
    }

    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float avail = std::max( 1.0f, ImGui::GetContentRegionAvail().x );
    // 标签的灰不能太暗：模块底是半透明黑，压在亮地形上时 0.75 的灰会显得脏。
    const ImVec4 dim( 0.88f, 0.88f, 0.86f, 1.0f );
    const ImVec4 faint( 0.52f, 0.52f, 0.50f, 1.0f );

    // 顶部：姿态 + 移动模式 + 运动强度，空格分隔（不用「·」）。
    if( opt_posture ) {
        // 站立时姿态与「行走/奔跑」是两回事，都写；蹲伏/匍匐时移动模式名本身就等于姿态，
        // 只写一次（用 move_mode 的官方译名：蹲伏 / 匍匐）。
        const std::string mode = u.current_movement_mode()->name();
        const bool standing = !u.is_prone() && !u.is_crouching();
        const std::string posture = standing ? t( "Standing" ) : mode;
        const std::pair<std::string, nc_color> act = display::activity_text_color( u );
        float x = origin.x + 1.0f;
        const float y = origin.y + 1.0f;
        const auto wide_gap = [&]() {
            return ImGui::GetFont()->CalcTextSizeA( s, FLT_MAX, 0.0f, "  " ).x;
        };
        draw_needs_text( dl, ImVec2( x, y ), posture, s, dim );
        x += ImGui::GetFont()->CalcTextSizeA( s, FLT_MAX, 0.0f, posture.c_str() ).x;
        if( standing ) {
            x += wide_gap();
            draw_needs_text( dl, ImVec2( x, y ), mode, s, dim );
            x += ImGui::GetFont()->CalcTextSizeA( s, FLT_MAX, 0.0f, mode.c_str() ).x;
        }
        // 空闲（瞬时等级 1.0，对应「无」）时不写强度。
        if( u.instantaneous_activity_level() > 1.0f ) {
            x += wide_gap();
            nc_color act_color = act.second;
            draw_needs_text( dl, ImVec2( x, y ), act.first, s,
                             cataimgui::imvec4_from_color( act_color ) );
        }
    }

    // 状态网格：2 列 × 5 行，固定 10 格（第 10 格是辐射，无仪器时留空）
    const std::array<hud_needs_cell, 10> cells = { {
            // 标签不能用「饥饿/口渴」：状态词条正好也叫这个（"Hungry"→饥饿、
            // "Thirsty"→口渴），会出现「口渴 口渴」。改用资源向的标签。
            needs_text_cell( "Food", display::hunger_text_color( u ) ),
            needs_text_cell( "Water", display::thirst_text_color( u ) ),
            needs_text_cell( "Sleep", display::sleepiness_text_color( u ) ),
            needs_text_cell( "Pain", display::pain_text_color( u ) ),
            needs_text_cell( "Body temp", display::temp_text_color( u ) ),
            needs_text_cell( "Weariness", display::weariness_text_color( u ) ),
            needs_text_cell( "Mood", display::morale_face_color( u ) ),
            needs_text_cell( "Health", display::health_text_color( u ) ),
            needs_focus_cell( u ),
            needs_rad_cell(),
        } };

    float label_w = 0.0f;
    for( const hud_needs_cell &c : cells ) {
        label_w = std::max( label_w, ImGui::GetFont()->CalcTextSizeA(
                                grid_font, FLT_MAX, 0.0f, c.label.c_str() ).x );
    }
    label_w += grid_font * 0.35f;

    const float gy = origin.y + top_h + ( opt_grid ? 4.0f : 0.0f );
    const float gap = 10.0f;
    const float col_w = std::max( 1.0f, ( avail - gap ) * 0.5f );
    for( std::size_t i = 0; opt_grid && i < cells.size(); i++ ) {
        const hud_needs_cell &c = cells[i];
        if( c.hidden ) {
            continue;
        }
        const int col = static_cast<int>( i % 2 );
        const int row = static_cast<int>( i / 2 );
        const float x = origin.x + col * ( col_w + gap );
        const float y = gy + row * grid_row;
        draw_needs_text( dl, ImVec2( x, y ), c.label, grid_font, dim );
        const std::string value = needs_ellipsize( c.value, grid_font, col_w - label_w - 4.0f );
        nc_color cell_color = c.color;
        draw_needs_text( dl, ImVec2( x + label_w, y ), value, grid_font,
                         cataimgui::imvec4_from_color( cell_color ) );
    }

    // 资源条：单列，文字压在条上（名字靠左、数值靠右）
    float by = gy + ( opt_grid ? grid_row * 5.0f : 0.0f );
    if( bars_h > 0.0f ) {
        const float line_y = by + sep_h * 0.35f;
        dl->AddLine( ImVec2( origin.x, line_y ), ImVec2( origin.x + avail, line_y ),
                     IM_COL32( 255, 255, 255, 26 ), 1.0f );
        by += sep_h;
        const ImVec4 name_col( 0.96f, 0.96f, 0.94f, 0.98f );
        const ImVec4 shadow( 0.0f, 0.0f, 0.0f, 0.55f );
        for( const hud_needs_bar *b : bars ) {
            const ImVec2 p0( origin.x, by );
            const ImVec2 p1( origin.x + avail, by + bar_h );
            dl->AddRectFilled( p0, p1, IM_COL32( 255, 255, 255, 22 ), 2.5f );
            const float fw = avail * b->frac;
            if( fw > 1.0f ) {
                dl->AddRectFilled( p0, ImVec2( p0.x + fw, p1.y ), col_u32( b->color ), 2.5f );
            }
            dl->AddRect( p0, p1, IM_COL32( 255, 255, 255, 46 ), 2.5f );
            const float fs = s * 0.80f;
            const float ty = by + ( bar_h - fs ) * 0.5f - 1.0f;
            draw_needs_text( dl, ImVec2( p0.x + 9.0f, ty + 1.0f ), b->label, fs, shadow );
            draw_needs_text( dl, ImVec2( p0.x + 8.0f, ty ), b->label, fs, name_col );
            const float tw = ImGui::GetFont()->CalcTextSizeA(
                                 fs, FLT_MAX, 0.0f, b->text.c_str() ).x;
            const float tx = p1.x - 8.0f - tw;
            draw_needs_text( dl, ImVec2( tx + 1.0f, ty + 1.0f ), b->text, fs, shadow );
            draw_needs_text( dl, ImVec2( tx, ty ), b->text, fs, name_col );
            by += bar_h + bar_gap;
        }
    }
    end_module();
}

// 载具模块：坐在载具里（或被远程载具当作驾驶员）时才出现，没有载具时连框都不画。
// 常驻只放每回合会变、开车时要一眼看到的值；安全/最高速度、噪音、故障与各油箱余量
// 留给 Space 透镜。载具取 display::vehicle_driven()：远程控制时 u.in_vehicle 为假，
// 但方位/巡航/燃料同样有效，按 u.in_vehicle 判断会整块漏掉。
struct hud_veh_seg {
    std::string text;
    ImVec4 color;
    float gap;   // 这一段之前的留白
};

// 载具透镜：安全/最高速度、噪音、引擎、故障、各油箱余量。模块在右下角，拉小之后
// 按 Space 再加高会顶出屏幕，所以整块内容另开窗口，位置由 begin_lens_window() 算。
void draw_vehicle_lens( vehicle &veh, map &here )
{
    const float s = S0() * mod_scale( "vehicle" );
    const float fs = s * 0.80f;
    const float row_h = fs + 7.0f;
    const ImVec4 dim( 0.88f, 0.88f, 0.86f, 1.0f );
    const ImVec4 faint( 0.52f, 0.52f, 0.50f, 1.0f );
    const ImVec4 warn( 0.91f, 0.35f, 0.30f, 1.0f );

    const std::string units = get_option<std::string>( "USE_METRIC_SPEEDS" );
    const auto speed_text = [&]( int raw ) {
        return string_format( "%d %s",
                              static_cast<int>( convert_velocity( raw, VU_VEHICLE ) ), units );
    };

    std::vector<std::vector<hud_veh_seg>> rows;
    rows.push_back( { { t( "Safe speed" ), faint, 0.0f },
        { speed_text( veh.safe_velocity( here ) ), dim, fs * 0.35f } } );
    rows.push_back( { { t( "Max speed" ), faint, 0.0f },
        { speed_text( veh.max_velocity( here ) ), dim, fs * 0.35f } } );
    rows.push_back( {
        { t( "Noise" ), faint, 0.0f },
        { string_format( "%d", static_cast<int>( veh.vehicle_noise ) ), dim, fs * 0.35f },
        { t( "Engine" ), faint, fs * 0.9f },
        { veh.engine_on ? t( "Running" ) : t( "Off" ), veh.engine_on ? dim : faint, fs * 0.35f },
    } );

    std::string faults;
    for( int i = 0; i < veh.part_count(); i++ ) {
        const vehicle_part &pt = veh.part( i );
        if( pt.removed ) {
            continue;
        }
        for( const fault_id &fid : pt.faults() ) {
            if( !faults.empty() ) {
                faults += " ";
            }
            faults += fid->name();
        }
    }
    if( !faults.empty() ) {
        rows.push_back( { { t( "Faults" ), faint, 0.0f }, { faults, warn, fs * 0.35f } } );
    }

    // 燃料按百分比写：fuels_left() 的原始单位是充能数（汽油 60000 这种数字玩家读不懂），
    // 原版的油箱指示器也是按 percent 显示（vehicle_display.cpp:412-424）。
    std::string fuels;
    for( const auto &it : veh.fuels_left() ) {
        const int cap = veh.fuel_capacity( here, it.first );
        if( cap <= 0 ) {
            continue;
        }
        if( !fuels.empty() ) {
            fuels += " ";
        }
        fuels += string_format( "%s %d%%", item::nname( it.first ), it.second * 100 / cap );
    }
    if( !fuels.empty() ) {
        rows.push_back( { { t( "Fuel tanks" ), faint, 0.0f }, { fuels, dim, fs * 0.35f } } );
    }

    ImFont *font = ImGui::GetFont();
    // 窗口宽度按最宽的一行量：模块被拉窄时，透镜里不该全是省略号。
    float widest = 0.0f;
    for( const std::vector<hud_veh_seg> &row : rows ) {
        float w = 0.0f;
        for( const hud_veh_seg &seg : row ) {
            w += seg.gap + font->CalcTextSizeA( fs, FLT_MAX, 0.0f, seg.text.c_str() ).x;
        }
        widest = std::max( widest, w );
    }
    const ImVec2 origin = begin_lens_window( "##hud_veh_lens", "vehicle", widest + 2.0f,
                                             static_cast<float>( rows.size() ) * row_h );
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float avail = std::max( 1.0f, ImGui::GetContentRegionAvail().x );
    float y = origin.y;
    for( const std::vector<hud_veh_seg> &row : rows ) {
        float x = origin.x;
        for( const hud_veh_seg &seg : row ) {
            x += seg.gap;
            const std::string text = needs_ellipsize( seg.text, fs, avail - ( x - origin.x ) );
            dl->AddText( font, fs, ImVec2( x, y ), col_u32( seg.color ), text.c_str() );
            x += font->CalcTextSizeA( fs, FLT_MAX, 0.0f, text.c_str() ).x;
        }
        y += row_h;
    }
    end_lens_window();
}

void draw_vehicle()
{
    avatar &u = get_avatar();
    vehicle *veh = display::vehicle_driven( u );
    if( veh == nullptr && !g_edit ) {
        return;
    }

    const float s = S0() * mod_scale( "vehicle" );
    const ImGuiStyle &style = ImGui::GetStyle();
    const float fs = s * 0.80f;
    const float row_h = fs + 7.0f;
    const ImVec4 bright( 0.96f, 0.96f, 0.94f, 1.0f );
    const ImVec4 dim( 0.88f, 0.88f, 0.86f, 1.0f );
    const ImVec4 faint( 0.52f, 0.52f, 0.50f, 1.0f );
    const ImVec4 warn( 0.91f, 0.35f, 0.30f, 1.0f );
    const ImVec4 auto_col( 0.48f, 0.83f, 0.85f, 1.0f );

    const bool opt_identity = mod_opt( "vehicle", "identity" );
    const bool opt_heading = mod_opt( "vehicle", "heading" );
    const bool opt_mass = mod_opt( "vehicle", "mass" );
    const bool opt_lens = mod_opt( "vehicle", "lens" );

    std::vector<std::vector<hud_veh_seg>> rows;
    if( veh == nullptr ) {
        // 编辑态、附近没有载具：留一行占位，玩家能把模块拖到想要的位置。
        rows.push_back( { { t( "No vehicle" ), faint, 0.0f } } );
    } else {
        map &here = get_map();
        std::vector<hud_veh_seg> top{ { veh->name, bright, 0.0f } };
        // 只在状态确实异常或自动时才加标记，正常行驶不占宽度。
        if( veh->skidding ) {
            top.push_back( { t( "Skidding" ), warn, fs * 0.6f } );
        }
        if( veh->is_autodriving ) {
            top.push_back( { t( "Auto" ), auto_col, fs * 0.6f } );
        }
        if( veh->is_following ) {
            top.push_back( { t( "Following" ), dim, fs * 0.6f } );
        }
        if( veh->is_patrolling ) {
            top.push_back( { t( "Patrolling" ), dim, fs * 0.6f } );
        }
        if( opt_identity ) {
            rows.push_back( top );
        }

        const std::pair<std::string, nc_color> cruise = display::vehicle_cruise_text_color( u );
        nc_color cruise_color = cruise.second;
        if( opt_heading ) {
            rows.push_back( {
                { t( "Heading" ), faint, 0.0f },
                { display::vehicle_azimuth_text( u ), dim, fs * 0.35f },
                { t( "Cruise" ), faint, fs * 0.9f },
                { cruise.first, cataimgui::imvec4_from_color( cruise_color ), fs * 0.35f },
            } );
        }

        std::vector<hud_veh_seg> bottom;
        const std::pair<std::string, nc_color> fuel =
            display::vehicle_fuel_percent_text_color( u );
        // 熄火、纯肌肉或永动引擎没有燃料百分比，这里整段不写：空串不是 0%。
        if( !fuel.first.empty() ) {
            nc_color fuel_color = fuel.second;
            bottom.push_back( { t( "Fuel" ), faint, 0.0f } );
            bottom.push_back( { fuel.first, cataimgui::imvec4_from_color( fuel_color ), fs * 0.35f } );
        }
        bottom.push_back( { t( "Total mass" ), faint, bottom.empty() ? 0.0f : fs * 0.9f } );
        // 整数千克：车重的两位小数在常驻行里是噪音（"1082.04 千克" 也放不下）。
        bottom.push_back( { string_format( "%d %s",
                                           static_cast<int>( std::lround( convert_weight( veh->total_mass( here ) ) ) ),
                                           weight_units() ), dim, fs * 0.35f } );
        if( opt_mass ) {
            rows.push_back( bottom );
        }

    }

    // 四组内容全关时不画空框（编辑态留着，方便重新打开）。
    if( rows.empty() && !g_edit ) {
        return;
    }

    hud_module &m = g_modules["vehicle"];
    if( m.size.x <= 0.0f ) {
        m.size.x = 10.0f * s;
    }
    const float content_h = style.WindowPadding.y * 2.0f + rows.size() * row_h;
    // 右下角锚定：内容变高时底边不动，往上长。透镜不在这里加行，所以按 Space 不会再撑大。
    if( m.size.y < content_h ) {
        const float bottom = m.layout_pos.y + m.size.y;
        m.size.y = content_h;
        m.layout_pos.y = bottom - m.size.y;
        place_module( m, ImGui::GetIO().DisplaySize );
    }

    if( !begin_module( "vehicle", g_edit ) ) {
        end_module();
        return;
    }

    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float avail = std::max( 1.0f, ImGui::GetContentRegionAvail().x );
    ImFont *font = ImGui::GetFont();
    float y = origin.y + 1.0f;
    for( const std::vector<hud_veh_seg> &row : rows ) {
        float x = origin.x + 1.0f;
        for( const hud_veh_seg &seg : row ) {
            x += seg.gap;
            const float left = avail - ( x - origin.x ) - 2.0f;
            if( left <= 2.0f ) {
                break;
            }
            // 放不下就从这一段的尾巴截断并停掉后面的段：名称长的时候先保名称。
            const std::string text = needs_ellipsize( seg.text, fs, left );
            dl->AddText( font, fs, ImVec2( x, y ), col_u32( seg.color ), text.c_str() );
            if( text != seg.text ) {
                break;
            }
            x += font->CalcTextSizeA( fs, FLT_MAX, 0.0f, text.c_str() ).x;
        }
        y += row_h;
    }

    end_module();
    if( opt_lens && g_detail && veh != nullptr ) {
        draw_vehicle_lens( *veh, get_map() );
    }
}

void draw_minimap_texture( int w, int h )
{
    if( !tilecontext ) {
        g_minimap_tex = nullptr;
        return;
    }
    const tripoint_bub_ms center = get_avatar().pos_bub();
    const point center_xy = center.xy().raw();
    const int turn = to_turn<int>( calendar::turn );
    // 按住鼠标不放时（拖动或缩放）不重建纹理：缩放会改尺寸，而重建 SDL 纹理
    // 加整张小地图重绘是这个交互里最贵的一步。此期间旧纹理由 ImGui 拉伸显示，
    // 松手后再按最终尺寸重建一次。
    const bool gesture = ImGui::GetIO().MouseDown[0];
    if( g_minimap_tex ) {
        const bool same = w == g_minimap_cache_w && h == g_minimap_cache_h &&
                          center_xy == g_minimap_cache_pos && turn == g_minimap_cache_turn;
        // 命中缓存就不重画；手势期间尺寸随时会变，也等松手再重建。
        if( same || gesture ) {
            return;
        }
    }
    g_minimap_tex = tilecontext->draw_minimap_texture( point::zero, center, w, h );
    g_minimap_cache_w = w;
    g_minimap_cache_h = h;
    g_minimap_cache_pos = center_xy;
    g_minimap_cache_turn = turn;
}

void ensure_minimap_ring()
{
    if( g_minimap_ring_tried ) {
        return;
    }
    g_minimap_ring_tried = true;
    // Shipped as a data file, not an embedded byte array: assets stay editable
    // without recompiling, and the loader is the same on SDL2 and SDL3.
    // A missing file only costs the bezel, so it must not be fatal.
    const std::string ring_path = PATH_INFO::datadir() + "ui/hud_ring.png";
    SDL_Surface_Ptr surf;
    try {
        surf = load_image( ring_path.c_str() );
    } catch( const std::exception &err ) {
        DebugLog( D_WARNING, D_GAME ) << "HUD minimap ring not loaded from " << ring_path
                                      << ": " << err.what();
        return;
    }
    g_minimap_ring_tex = SDL_CreateTextureFromSurface( get_sdl_renderer().get(), surf.get() );
    if( g_minimap_ring_tex != nullptr ) {
        SDL_SetTextureBlendMode( g_minimap_ring_tex, SDL_BLENDMODE_BLEND );
    }
}

void draw_minimap_corner( ImDrawList *dl, const ImVec2 &anchor, const std::string &text,
                          nc_color color, bool align_right, bool align_bottom )
{
    if( text.empty() ) {
        return;
    }
    ImFont *font = ImGui::GetFont();
    const float font_size = S() * 0.62f;
    const ImVec2 text_size = font->CalcTextSizeA( font_size, 10000.0f, 0.0f, text.c_str() );
    ImVec2 pos( anchor.x - ( align_right ? text_size.x : 0.0f ),
                anchor.y - ( align_bottom ? text_size.y : 0.0f ) );
    dl->AddRectFilled( ImVec2( pos.x - 3.0f, pos.y - 2.0f ),
                       ImVec2( pos.x + text_size.x + 3.0f, pos.y + text_size.y + 2.0f ),
                       IM_COL32( 10, 10, 10, 170 ), 2.0f );
    dl->AddText( font, font_size, pos, col_u32( cataimgui::imvec4_from_color( color ) ), text.c_str() );
}

std::string hud_widget_text( widget_var var )
{
    avatar &u = get_avatar();
    for( const widget &cw : widget::get_all() ) {
        if( cw._var == var && cw.uses_text_function() ) {
            widget w = cw;
            return remove_color_tags( w.color_text_function_string( u, 0 ) );
        }
    }
    return std::string();
}

std::string hud_moon_phase()
{
    switch( get_moon_phase( calendar::turn ) ) {
        case moon_phase::MOON_NEW:
            return t( "New moon" );
        case moon_phase::MOON_WAXING_CRESCENT:
            return t( "Waxing crescent" );
        case moon_phase::MOON_HALF_MOON_WAXING:
            return t( "First quarter" );
        case moon_phase::MOON_WAXING_GIBBOUS:
            return t( "Waxing gibbous" );
        case moon_phase::MOON_FULL:
            return t( "Full moon" );
        case moon_phase::MOON_WANING_CRESCENT:
            return t( "Waning crescent" );
        case moon_phase::MOON_HALF_MOON_WANING:
            return t( "Last quarter" );
        case moon_phase::MOON_WANING_GIBBOUS:
            return t( "Waning gibbous" );
        default:
            return std::string();
    }
}

struct hud_unit_entry {
    std::string name;
    nc_color color;
    int count = 1;
    nc_color count_color;
};

struct hud_unit_legend_data {
    std::vector<hud_unit_entry> hostile;
    std::vector<hud_unit_entry> other;
};

hud_unit_legend_data hud_collect_units()
{
    const monster_visible_info &mv = get_avatar().get_mon_visible();
    hud_unit_legend_data data;

    // The direction lists can contain the same NPC several times; fold by name
    // so the legend reports a count instead of repeating "(1)".
    std::map<std::string, int> hostile_npcs;
    std::map<std::string, int> follower_npcs;
    std::map<std::string, int> neutral_npcs;
    for( const std::vector<npc *> &nv : mv.unique_types ) {
        for( const npc *n : nv ) {
            switch( n->get_attitude() ) {
                case NPCATT_KILL:
                    hostile_npcs[n->get_name()]++;
                    break;
                case NPCATT_FOLLOW:
                    follower_npcs[n->get_name()]++;
                    break;
                default:
                    neutral_npcs[n->get_name()]++;
                    break;
            }
        }
    }
    for( const auto &n : hostile_npcs ) {
        data.hostile.push_back( hud_unit_entry{ n.first, c_red, n.second, c_red } );
    }
    for( const auto &n : follower_npcs ) {
        data.other.push_back( hud_unit_entry{ n.first, c_light_green, n.second, c_yellow } );
    }
    for( const auto &n : neutral_npcs ) {
        data.other.push_back( hud_unit_entry{ n.first, c_light_blue, n.second, c_yellow } );
    }

    std::map<const mtype *, int> mlist;
    for( const auto &mv_dir : mv.unique_mons ) {
        for( const std::pair<const mtype *, int> &m : mv_dir ) {
            mlist[m.first] += m.second;
        }
    }
    for( const auto &m : mlist ) {
        const std::string name = m.first->nname( m.second );
        if( m.first->agro > 0 ) {
            data.hostile.push_back( hud_unit_entry{ name, c_red, m.second, c_red } );
        } else {
            data.other.push_back( hud_unit_entry{ name, c_light_gray, m.second, c_yellow } );
        }
    }
    return data;
}


void draw_minimap()
{
    if( !begin_module( "minimap", g_edit, false, false ) ) {
        end_module();
        return;
    }
    const float s = S();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float frame = std::max( 1.0f, std::min( avail.x, avail.y ) );
    const float ring_side = frame;
    const float map_side = std::max( 1.0f, ring_side * 0.8671875f );
    if( avail.x > frame ) {
        ImGui::SetCursorPosX( ImGui::GetCursorPosX() + ( avail.x - frame ) * 0.5f );
    }
    const ImVec2 outer = ImGui::GetCursorScreenPos();
    ImGui::Dummy( ImVec2( frame, frame ) );
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 outer_end( outer.x + frame, outer.y + frame );
    // 圆环 PNG 除圆环本身外都是透明像素，四角会直接透出地形；先铺一层与
    // 角落文字底色相同的半透明黑，圆环与文字才有统一的深色底。
    dl->AddRectFilled( outer, outer_end, IM_COL32( 10, 10, 10,
                                                  static_cast<int>( 255.0f * g_modules["minimap"].bg_alpha ) ), 12.0f );
    const ImVec2 ring_p0( outer.x + ( frame - ring_side ) * 0.5f,
                          outer.y + ( frame - ring_side ) * 0.5f );
    const ImVec2 ring_end( ring_p0.x + ring_side, ring_p0.y + ring_side );
    const int w = static_cast<int>( map_side );
    const int h = w;
    draw_minimap_texture( w, h );
    const ImVec2 p0( ring_p0.x + ( ring_side - map_side ) * 0.5f,
                     ring_p0.y + ( ring_side - map_side ) * 0.5f );
    if( g_minimap_tex ) {
        dl->AddImage( reinterpret_cast<ImTextureID>( g_minimap_tex ), p0,
                      ImVec2( p0.x + w, p0.y + h ) );
    } else {
        dl->AddRectFilled( p0, ImVec2( p0.x + w, p0.y + h ), IM_COL32( 15, 15, 15, 220 ) );
    }
    ensure_minimap_ring();
    if( g_minimap_ring_tex ) {
        dl->AddImage( reinterpret_cast<ImTextureID>( g_minimap_ring_tex ), ring_p0, ring_end );
    }
    dl->AddRect( outer, outer_end, IM_COL32( 120, 128, 138, 200 ), 12.0f, 0, 1.0f );
    if( g_edit ) {
        // The window's own border is hidden; outline the actual window rect,
        // including padding, so the drag/resize area is findable.
        const ImVec2 wpos = ImGui::GetWindowPos();
        const ImVec2 wsize = ImGui::GetWindowSize();
        dl->AddRect( wpos, ImVec2( wpos.x + wsize.x, wpos.y + wsize.y ),
                     IM_COL32( 150, 210, 160, 230 ), 12.0f, 0, 1.5f );
    }

    const float cx = p0.x + w * 0.5f;
    const float cy = p0.y + h * 0.5f;
    if( g_mm_compass ) {
        const ImU32 compass_col = IM_COL32( 220, 220, 220, 200 );
        const ImVec2 n_size = ImGui::CalcTextSize( "N" );
        const ImVec2 s_size = ImGui::CalcTextSize( "S" );
        const ImVec2 e_size = ImGui::CalcTextSize( "E" );
        const ImVec2 w_size = ImGui::CalcTextSize( "W" );
        dl->AddText( ImVec2( cx - n_size.x * 0.5f, p0.y + 2 ), compass_col, "N" );
        dl->AddText( ImVec2( cx - s_size.x * 0.5f, p0.y + h - s_size.y - 2 ), compass_col, "S" );
        dl->AddText( ImVec2( p0.x + w - e_size.x - 2, cy - e_size.y * 0.5f ), compass_col, "E" );
        dl->AddText( ImVec2( p0.x + 2, cy - w_size.y * 0.5f ), compass_col, "W" );
    }

    if( frame >= 7.0f * s ) {
        avatar &u = get_avatar();
        const float pad = 5.0f;
        const float line_h = s * 0.75f;
        if( g_mm_weather ) {
            const std::pair<std::string, nc_color> weather = display::weather_text_color( u );
            draw_minimap_corner( dl, ImVec2( outer.x + pad, outer.y + pad ),
                                 g_detail ? weather.first : utf8_truncate( weather.first, 3 ),
                                 weather.second, false, false );
        }
        if( g_mm_time ) {
            const std::string clock = string_format( "%02d:%02d",
                                      hour_of_day<int>( calendar::turn ), minute_of_hour<int>( calendar::turn ) );
            if( g_detail ) {
                const std::string date = hud_widget_text( widget_var::date_text );
                if( !date.empty() ) {
                    draw_minimap_corner( dl, ImVec2( outer_end.x - pad, outer.y + pad ),
                                         date, c_light_gray, true, false );
                    draw_minimap_corner( dl, ImVec2( outer_end.x - pad, outer.y + pad + line_h ),
                                         clock, c_light_gray, true, false );
                } else {
                    draw_minimap_corner( dl, ImVec2( outer_end.x - pad, outer.y + pad ),
                                         clock, c_light_gray, true, false );
                }
            } else {
                draw_minimap_corner( dl, ImVec2( outer_end.x - pad, outer.y + pad ),
                                     clock, c_light_gray, true, false );
            }
        }
        if( g_mm_temp ) {
            const std::pair<std::string, nc_color> temp = display::temp_text_color( u );
            draw_minimap_corner( dl, ImVec2( outer.x + pad, outer_end.y - pad ),
                                 string_format( "%s %s", t( "Body temperature" ), temp.first ),
                                 temp.second, false, true );
        }
        if( g_mm_env_temp ) {
            // display::get_temp() 在角色没有体温计时返回 "-"；这时整行不画，
            // 而不是显示「环境 -」。
            const std::string env_temp = display::get_temp( u );
            if( env_temp != "-" ) {
                draw_minimap_corner( dl, ImVec2( outer.x + pad, outer_end.y - pad - line_h ),
                                     string_format( "%s %s", t( "Environment" ), env_temp ),
                                     c_light_gray, false, true );
            }
        }
        if( g_mm_safe ) {
            const std::pair<std::string, nc_color> safe = display::safe_mode_text_color( false );
            draw_minimap_corner( dl, ImVec2( outer_end.x - pad, outer_end.y - pad ),
                                 safe.first, safe.second, true, true );
        }
        if( g_mm_sound ) {
            draw_minimap_corner( dl, ImVec2( outer_end.x - pad, outer_end.y - pad - line_h ),
                                 string_format( "%s %d", t( "Sound" ), u.volume ),
                                 c_light_gray, true, true );
        }
    }

    const monster_visible_info &mv = get_avatar().get_mon_visible();
    for( int dir = 0; g_mm_threats && dir < 8; ++dir ) {
        size_t count = mv.unique_types[dir].size();
        for( const std::pair<const mtype *, int> &m : mv.unique_mons[dir] ) {
            count += static_cast<size_t>( m.second );
        }
        if( count == 0 ) {
            continue;
        }
        const float angle = static_cast<float>( dir ) * 45.0f / 180.0f * 3.14159265f;
        const float rx = std::sin( angle ) * ( w * 0.40f );
        const float ry = -std::cos( angle ) * ( h * 0.40f );
        const ImVec2 dot( cx + rx, cy + ry );
        const ImU32 col = mv.dangerous[dir] ? IM_COL32( 220, 70, 60, 230 ) :
                          IM_COL32( 230, 190, 80, 220 );
        dl->AddCircleFilled( dot, 4.0f, col );
    }

    if( g_detail && frame >= 7.0f * s ) {
        avatar &u = get_avatar();
        struct lens_field {
            std::string label;
            std::string value;
        };
        struct lens_line {
            std::vector<lens_field> fields;
        };
        const std::string place = overmap_buffer.ter( u.pos_abs_omt() )->get_name( om_vision_level::full );
        const std::string wind = hud_widget_text( widget_var::wind_text );
        const std::string light = string_format( "%d", static_cast<int>( g->natural_light_level( u.posz() ) ) );
        const std::string moon = hud_moon_phase();
        const std::string territory = hud_widget_text( widget_var::faction_territory );
        const std::string overmap = hud_widget_text( widget_var::overmap_loc_text );
        std::string fuel;
        if( u.in_vehicle ) {
            fuel = hud_widget_text( widget_var::veh_fuel_text );
        }
        std::vector<lens_line> lines;
        lens_line location;
        location.fields.push_back( { t( "Place" ), place } );
        if( !territory.empty() ) {
            location.fields.push_back( { t( "Territory" ), territory } );
        }
        lines.push_back( std::move( location ) );
        lens_line sky;
        sky.fields.push_back( { t( "Light" ), light } );
        if( !moon.empty() ) {
            sky.fields.push_back( { t( "Moon phase" ), moon } );
        }
        lines.push_back( std::move( sky ) );
        const auto push_single = [&]( const char *label, const std::string & value ) {
            lens_line line;
            line.fields.push_back( { t( label ), value } );
            lines.push_back( std::move( line ) );
        };
        if( !wind.empty() ) {
            push_single( "Wind", wind );
        }
        if( !overmap.empty() ) {
            push_single( "Coordinates", overmap );
        }
        if( !fuel.empty() ) {
            push_single( "Vehicle", fuel );
        }
        if( !lines.empty() ) {
            const float font_size = s * 0.60f;
            const float line_h = font_size + 4.0f;
            ImFont *font = ImGui::GetFont();
            const int shown = std::min<int>( static_cast<int>( lines.size() ), 7 );
            const hud_unit_legend_data units = hud_collect_units();
            int legend_lines = 0;
            if( !units.hostile.empty() ) {
                legend_lines += 2;
            }
            if( !units.other.empty() ) {
                legend_lines += 2;
            }
            const float panel_h = std::min( h * 0.78f, ( shown + legend_lines ) * line_h + 8.0f );
            const ImVec2 panel( p0.x, p0.y + h - panel_h );
            const float panel_bottom = panel.y + panel_h;
            dl->AddRectFilled( panel, ImVec2( p0.x + w, p0.y + h ), IM_COL32( 8, 8, 8, 218 ), 2.0f );
            dl->PushClipRect( panel, ImVec2( p0.x + w, p0.y + h ), true );
            const auto text_w = [&]( const std::string & text ) {
                return font->CalcTextSizeA( font_size, 10000.0f, 0.0f, text.c_str() ).x;
            };
            const float right = panel.x + w - 4.0f;
            for( int i = 0; i < shown; ++i ) {
                const float y = panel.y + 4.0f + i * line_h;
                const lens_line &line = lines[i];
                float x = panel.x + 5.0f;
                for( size_t f = 0; f < line.fields.size(); ++f ) {
                    const lens_field &field = line.fields[f];
                    const std::string label = field.label + ":";
                    const float label_w = text_w( label );
                    if( x + label_w + 5.0f > right ) {
                        break;
                    }
                    dl->AddText( font, font_size, ImVec2( x, y ), IM_COL32( 150, 150, 150, 235 ),
                                 label.c_str() );
                    x += label_w + 5.0f;
                    float value_max = right - x;
                    if( f + 1 < line.fields.size() ) {
                        value_max -= text_w( line.fields[f + 1].label + ":" ) + 5.0f + 10.0f;
                        value_max = std::max( 1.0f, value_max );
                    }
                    const std::string value = needs_ellipsize( field.value, font_size, value_max );
                    dl->AddText( font, font_size, ImVec2( x, y ), IM_COL32( 232, 232, 232, 240 ),
                                 value.c_str() );
                    x += text_w( value ) + 10.0f;
                }
            }
            const auto draw_units_row = [&]( const char *label_id,
                                             const std::vector<hud_unit_entry> &segs,
                                             float y ) {
                const std::string label = std::string( t( label_id ) ) + ":";
                const float label_w = font->CalcTextSizeA( font_size, 10000.0f, 0.0f, label.c_str() ).x;
                dl->AddText( font, font_size, ImVec2( panel.x + 5.0f, y ),
                             IM_COL32( 150, 150, 150, 235 ), label.c_str() );
                float x = panel.x + 5.0f + label_w + 5.0f;
                float ly = y;
                const float right = panel.x + w - 4.0f;
                for( hud_unit_entry seg : segs ) {
                    const std::string count = string_format( " (%d)", seg.count );
                    const ImVec2 name_size = font->CalcTextSizeA( font_size, 10000.0f, 0.0f, seg.name.c_str() );
                    const ImVec2 count_size = font->CalcTextSizeA( font_size, 10000.0f, 0.0f, count.c_str() );
                    if( x + name_size.x + count_size.x > right &&
                        x > panel.x + 5.0f + label_w + 5.0f ) {
                        x = panel.x + 5.0f;
                        ly += line_h;
                    }
                    if( ly + font_size > panel_bottom ) {
                        return ly;
                    }
                    nc_color name_color = seg.color;
                    nc_color count_color = seg.count_color;
                    dl->AddText( font, font_size, ImVec2( x, ly ),
                                 col_u32( cataimgui::imvec4_from_color( name_color ) ), seg.name.c_str() );
                    dl->AddText( font, font_size, ImVec2( x + name_size.x, ly ),
                                 col_u32( cataimgui::imvec4_from_color( count_color ) ), count.c_str() );
                    x += name_size.x + count_size.x + 8.0f;
                }
                return ly + line_h;
            };
            float unit_y = panel.y + 4.0f + shown * line_h;
            if( !units.hostile.empty() ) {
                unit_y = draw_units_row( "Hostile units", units.hostile, unit_y );
            }
            if( !units.other.empty() ) {
                draw_units_row( "Other units", units.other, unit_y );
            }
            dl->PopClipRect();
        }
    }
    end_module();
}

void draw_widget()
{
    if( !begin_module( "widget", g_edit ) ) {
        end_module();
        return;
    }
    const widget *found = nullptr;
    // 允许按 id 指定；留空则走默认候选链。
    if( !g_widget_id.empty() ) {
        for( const widget &w : widget::get_all() ) {
            if( w.getId().str() == g_widget_id ) {
                found = &w;
                break;
            }
        }
    }
    if( found == nullptr ) {
        for( const widget &w : widget::get_all() ) {
            if( w.getId().str() == "xe_current_max_mana_nums_layout" ) {
                found = &w;
                break;
            }
        }
    }
    if( found == nullptr ) {
        for( const widget &w : widget::get_all() ) {
            if( w.getId().str() == "health_num" ) {
                found = &w;
                break;
            }
        }
    }
    if( found == nullptr ) {
        ImGui::TextDisabled( "%s", t( "No widget" ) );
        end_module();
        return;
    }
    // 不打印 widget 的 id：那是数据标识，不是玩家该看到的东西。
    const std::string text = const_cast<widget *>( found )->layout(
                                       get_avatar(), static_cast<unsigned int>( 11.0f * S() ) );
    cataimgui::draw_colored_text( text, std::max( 80.0f, ImGui::GetContentRegionAvail().x ) );
    end_module();
}

float log_line_height()
{
    // 行距统一，滚轮一步正好一行。
    return ImGui::GetTextLineHeight() + 2.0f;
}

// 行首禁排的收尾标点（UTF-8）。判断时只看首个字符。
bool is_closing_punct( const std::string &text, std::size_t pos )
{
    static const char *const puncts[] = {
        "\xE3\x80\x82", // 。
        "\xEF\xBC\x8C", // ，
        "\xE3\x80\x81", // 、
        "\xEF\xBC\x81", // ！
        "\xEF\xBC\x9F", // ？
        "\xEF\xBC\x9B", // ；
        "\xEF\xBC\x9A", // ：
        "\xEF\xBC\x89", // ）
        "\xE3\x80\x91", // 】
        "\xE3\x80\x8D", // 」
        "\xE3\x80\x8F", // 』
        "\xE2\x80\xA6", // …
    };
    for( const char *p : puncts ) {
        const std::string punct( p );
        if( text.compare( pos, punct.size(), punct ) == 0 ) {
            return true;
        }
    }
    return false;
}

// 按像素宽折行。引擎的 foldstring 以「字符格数」计宽（CJK 占两格），
// 而这里拿到的是像素宽度；直接除以空格宽会高估容量，中文行溢出接近一倍
// （实测「联邦调查局特工 手持了…」被右边缘裁掉）。所以逐字测量像素宽，
// 优先在空格处断开；中文没有空格，就在像素边界处断。
std::vector<std::string> fold_by_pixels( const std::string &text, float max_px )
{
    std::vector<std::string> out;
    if( text.empty() ) {
        out.emplace_back();
        return out;
    }
    ImFont *font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize();
    // 同一批消息里字符重复率高，按字的 UTF-8 字节缓存宽度，省掉逐字查表。
    std::map<std::string, float> widths;
    const auto char_width = [&]( std::size_t begin, std::size_t end ) -> float {
        const std::string key = text.substr( begin, end - begin );
        const auto it = widths.find( key );
        if( it != widths.end() ) {
            return it->second;
        }
        const float w = font->CalcTextSizeA( fs, FLT_MAX, 0.0f, text.data() + begin,
                                             text.data() + end ).x;
        widths.emplace( key, w );
        return w;
    };
    std::size_t pos = 0;
    while( pos < text.size() ) {
        const std::size_t line_begin = pos;
        std::size_t end = pos;
        std::size_t last_space = std::string::npos;
        float width = 0.0f;
        while( end < text.size() ) {
            // UTF-8 字符边界；非法字节按单字节走，宁可少断也不死循环。
            const unsigned char c = static_cast<unsigned char>( text[end] );
            std::size_t next = end + ( c < 0x80 ? 1 : ( c >> 5 ) == 0x6 ? 2 :
                                       ( c >> 4 ) == 0xE ? 3 : 4 );
            next = std::min( next, text.size() );
            const float cw = char_width( end, next );
            if( width + cw > max_px && end > line_begin ) {
                break;
            }
            width += cw;
            if( text[end] == ' ' ) {
                last_space = next;
            }
            end = next;
        }
        if( end >= text.size() ) {
            out.push_back( text.substr( line_begin ) );
            break;
        }
        std::size_t cut = last_space != std::string::npos && last_space > line_begin
                          ? last_space : end;
        // 收尾标点不该排到下一行行首（窄宽度下经常只剩一个「。」独占一行）。
        // 断点正好落在标点前时，把标点前一个字一起下移，行内少一个字即可。
        if( cut > line_begin + 1 && cut < text.size() &&
            is_closing_punct( text, cut ) ) {
            std::size_t back = cut - 1;
            while( back > line_begin &&
                   ( static_cast<unsigned char>( text[back] ) & 0xC0 ) == 0x80 ) {
                --back;
            }
            if( back > line_begin ) {
                cut = back;
            }
        }
        out.push_back( text.substr( line_begin, cut - line_begin ) );
        pos = cut;
        while( pos < text.size() && text[pos] == ' ' ) {
            ++pos;
        }
    }
    return out;
}

void rebuild_log_rows( float wrap )
{
    g_log_rows.clear();
    const std::vector<Messages::log_entry> entries = Messages::recent_log_entries( 255 );
    std::vector<const Messages::log_entry *> kept;
    kept.reserve( entries.size() );
    for( const Messages::log_entry &e : entries ) {
        // 照原版侧栏：冷却期隐藏的、超过 TTL 的都不显示。
        if( e.in_cooldown || e.ttl_expired ) {
            continue;
        }
        kept.push_back( &e );
    }
    // 时间列宽按实际时间串算：24h 是 HH:MM:SS，12h 还带 AM/PM，固定写
    // "00:00" 会让秒数与消息文字重叠。关掉时间戳时列宽归零，折行宽度整条还给正文。
    const bool show_time = mod_opt( "log", "time" );
    float time_w = 0.0f;
    if( show_time ) {
        for( const Messages::log_entry *e : kept ) {
            time_w = std::max( time_w, ImGui::CalcTextSize( ( e->time + " " ).c_str() ).x );
        }
    }
    g_log_time_w = time_w;
    const float max_px = std::max( 24.0f, wrap - time_w );
    const std::size_t n = kept.size();
    for( std::size_t i = 0; i < n; ++i ) {
        // 行龄：最新 2 条 100%，其后 8 条 70%，更老 40%。一条消息折出的
        // 续行沿用本条的亮度，避免同一条消息自己深浅不一。
        const std::size_t age = n - 1 - i;
        const float alpha = age < 2 ? 1.0f : ( age < 10 ? 0.7f : 0.4f );
        nc_color type_color = msgtype_to_color( kept[i]->type, false );
        ImVec4 color = cataimgui::imvec4_from_color( type_color );
        color.w = alpha;
        const std::string plain = remove_color_tags( kept[i]->text );
        bool first_line = true;
        std::size_t start = 0;
        while( true ) {
            // 消息里可能有换行（mod 的多行提示），先按换行切段再折行。
            const std::size_t nl = plain.find( '\n', start );
            const std::string seg = plain.substr( start, nl == std::string::npos
                                                  ? std::string::npos : nl - start );
            for( const std::string &line : fold_by_pixels( seg, max_px ) ) {
                hud_log_row row;
                if( first_line && show_time ) {
                    row.time = kept[i]->time;
                }
                row.text = line;
                row.color = color;
                g_log_rows.push_back( row );
                first_line = false;
            }
            if( nl == std::string::npos ) {
                break;
            }
            start = nl + 1;
        }
    }
}

void draw_log()
{
    const hud_module &m = g_modules["log"];
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool over = !g_log_passive &&
                      mouse.x >= m.pos.x && mouse.x <= m.pos.x + m.size.x &&
                      mouse.y >= m.pos.y && mouse.y <= m.pos.y + m.size.y;
    g_log_hovered = over;
    g_log_interactive = g_edit || over;

    const std::size_t msg_size = Messages::size();
    if( msg_size > g_log_last_size && !g_log_follow ) {
        g_log_pending += static_cast<int>( msg_size - g_log_last_size );
    }
    g_log_last_size = msg_size;

    if( !begin_module( "log", g_edit, false, false ) ) {
        end_module();
        return;
    }

    std::string newest;
    {
        const std::vector<Messages::log_entry> one = Messages::recent_log_entries( 1 );
        if( !one.empty() ) {
            newest = one.front().time + one.front().text;
        }
    }
    const ImVec2 c0 = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImGuiStyle &st = ImGui::GetStyle();
    // 滚动条宽度永远预留：悬停时才画它，但折行宽度不能跟着变，否则指针
    // 进入日志的一瞬间整块文字会重排。
    const float sb_w = st.ScrollbarSize + 4.0f;
    const float wrap = std::max( 1.0f, avail.x - sb_w );
    const float view_h = std::max( 1.0f, avail.y );
    // 条数、最新一条、折行宽度任一变化才重排；最新一条的文本会随 "x N"
    // 合并增长而变，所以必须拿它当键，不能只比条数。
    // 时间戳开关与内容缩放也进重排键，否则改完要等下一条消息才生效。
    const bool show_time = mod_opt( "log", "time" );
    const float log_scale = mod_scale( "log" );
    if( msg_size != g_log_cache_size || newest != g_log_cache_newest ||
        show_time != g_log_cache_time || std::fabs( log_scale - g_log_cache_scale ) > 0.001f ||
        std::fabs( wrap - g_log_cache_wrap ) > 0.5f ) {
        rebuild_log_rows( wrap );
        g_log_cache_size = msg_size;
        g_log_cache_newest = newest;
        g_log_cache_time = show_time;
        g_log_cache_scale = log_scale;
        g_log_cache_wrap = wrap;
    }

    const float line_h = log_line_height();
    const float total_h = static_cast<float>( g_log_rows.size() ) * line_h;
    const float max_scroll = std::max( 0.0f, total_h - view_h );

    // 滚轮一格一行。窗口本身加了 NoScrollWithMouse，所以这里直接读写
    // io.MouseWheel，不会被 ImGui 自己的 5 行步长抢走。
    if( g_log_hovered && ImGui::GetIO().MouseWheel != 0.0f ) {
        g_log_follow = false;
        g_log_scroll -= ImGui::GetIO().MouseWheel * line_h;
    }
    if( g_log_follow ) {
        g_log_scroll = max_scroll;
    }
    g_log_scroll = std::max( 0.0f, std::min( g_log_scroll, max_scroll ) );

    // 滚动条几何。拖动时才改变 scroll，thumb 位置在拖动之后再算。
    const float track_x = c0.x + avail.x - st.ScrollbarSize;
    const float track_top = c0.y;
    const float track_h = view_h;
    const float thumb_h = max_scroll > 0.0f
                          ? std::max( 16.0f, track_h * view_h / std::max( 1.0f, total_h ) )
                          : track_h;
    const bool over_track = g_log_interactive && max_scroll > 0.0f &&
                            mouse.x >= track_x && mouse.x <= track_x + st.ScrollbarSize &&
                            mouse.y >= track_top && mouse.y <= track_top + track_h;
    if( over_track && ImGui::IsMouseClicked( 0 ) ) {
        g_log_sb_drag = true;
    }
    if( g_log_sb_drag ) {
        if( ImGui::IsMouseDown( 0 ) ) {
            const float span = std::max( 1.0f, track_h - thumb_h );
            const float t = ( mouse.y - track_top - thumb_h * 0.5f ) / span;
            g_log_scroll = std::max( 0.0f, std::min( 1.0f, t ) ) * max_scroll;
            g_log_follow = false;
        } else {
            g_log_sb_drag = false;
        }
    }
    g_log_scroll = std::max( 0.0f, std::min( g_log_scroll, max_scroll ) );
    if( g_log_scroll >= max_scroll - 0.5f ) {
        g_log_follow = true;
        g_log_pending = 0;
    }
    const float thumb_y = max_scroll > 0.0f
                          ? track_top + ( g_log_scroll / max_scroll ) * ( track_h - thumb_h )
                          : track_top;

    // 静置时连窗口底色都不画，只有文字；悬停或编辑态才显形。
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos();
    const ImVec2 ws = ImGui::GetWindowSize();
    if( g_log_hovered || g_edit ) {
        dl->AddRectFilled( wp, ImVec2( wp.x + ws.x, wp.y + ws.y ),
                           ImGui::GetColorU32( ImVec4( 0.0f, 0.0f, 0.0f,
                                                       g_modules["log"].bg_alpha ) ), 2.0f );
        dl->AddRect( wp, ImVec2( wp.x + ws.x, wp.y + ws.y ),
                     ImGui::GetColorU32( ImVec4( 0.32f, 0.31f, 0.29f, 1.0f ) ), 2.0f );
    }

    ImFont *font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize();
    const float time_w = g_log_time_w;
    dl->PushClipRect( c0, ImVec2( c0.x + avail.x, c0.y + view_h ), true );
    if( g_log_rows.empty() ) {
        dl->AddText( font, fs, ImVec2( c0.x, c0.y ),
                     ImGui::GetColorU32( ImVec4( 0.55f, 0.55f, 0.55f, 0.8f ) ), t( "No messages." ) );
    }
    for( std::size_t i = 0; i < g_log_rows.size(); ++i ) {
        const float y = c0.y - g_log_scroll + static_cast<float>( i ) * line_h;
        if( y + line_h <= c0.y || y >= c0.y + view_h ) {
            continue;
        }
        const hud_log_row &row = g_log_rows[i];
        const ImVec2 pos( c0.x, y );
        // 1px 深色投影：静置时没有背景，亮地形上光靠颜色会糊。
        // 底影不随行龄变淡：老行文字只有 40% 不透明度，亮地形上需要
        // 固定浓度的 1px 投影才读得出来。
        const ImU32 shadow = ImGui::ColorConvertFloat4ToU32( ImVec4( 0.0f, 0.0f, 0.0f, 0.55f ) );
        const ImU32 text_col = ImGui::ColorConvertFloat4ToU32( row.color );
        dl->AddText( font, fs, ImVec2( pos.x + time_w + 1.0f, pos.y + 1.0f ), shadow, row.text.c_str() );
        dl->AddText( font, fs, ImVec2( pos.x + time_w, pos.y ), text_col, row.text.c_str() );
        if( !row.time.empty() ) {
            const ImU32 time_col = ImGui::ColorConvertFloat4ToU32(
                                       ImVec4( 0.62f, 0.62f, 0.60f, row.color.w * 0.55f ) );
            dl->AddText( font, fs, ImVec2( pos.x + 1.0f, pos.y + 1.0f ), shadow, row.time.c_str() );
            dl->AddText( font, fs, pos, time_col, row.time.c_str() );
        }
    }
    dl->PopClipRect();

    if( g_log_interactive && max_scroll > 0.0f ) {
        dl->AddRectFilled( ImVec2( track_x, track_top ),
                           ImVec2( track_x + st.ScrollbarSize, track_top + track_h ),
                           ImGui::GetColorU32( ImVec4( 1.0f, 1.0f, 1.0f, 0.05f ) ), 2.0f );
        dl->AddRectFilled( ImVec2( track_x + 2.0f, thumb_y ),
                           ImVec2( track_x + st.ScrollbarSize - 2.0f, thumb_y + thumb_h ),
                           ImGui::GetColorU32( ImVec4( 1.0f, 1.0f, 1.0f,
                                              g_log_sb_drag ? 0.55f : 0.32f ) ), 3.0f );
    }

    if( g_log_pending > 0 ) {
        const std::string label = string_format( t( "↓ %d new messages" ), g_log_pending );
        const ImVec2 ts = ImGui::CalcTextSize( label.c_str() );
        const ImVec2 bp( wp.x + ( ws.x - ts.x ) * 0.5f, wp.y + ws.y - ts.y - 8.0f );
        dl->AddRectFilled( ImVec2( bp.x - 7.0f, bp.y - 3.0f ),
                           ImVec2( bp.x + ts.x + 7.0f, bp.y + ts.y + 3.0f ),
                           ImGui::GetColorU32( ImVec4( 0.10f, 0.09f, 0.08f, 0.88f ) ), 3.0f );
        dl->AddText( bp, ImGui::GetColorU32( ImVec4( 0.95f, 0.88f, 0.62f, 1.0f ) ), label.c_str() );
        if( g_log_interactive && ImGui::IsMouseClicked( 0 ) &&
            mouse.x >= bp.x - 7.0f && mouse.x <= bp.x + ts.x + 7.0f &&
            mouse.y >= bp.y - 3.0f && mouse.y <= bp.y + ts.y + 3.0f ) {
            g_log_follow = true;
            g_log_pending = 0;
        }
    }

    end_module();
}

void draw_log_passive()
{
    if( !g_game_started || g_modules.empty() || !module_on( "log" ) ) {
        return;
    }
    g_log_passive = true;
    draw_log();
    g_log_passive = false;
}

// 模块页签：显隐、底色、内容缩放、内容开关，以及该模块独有的选项（需求的资源条、
// 小部件的选择器、小地图的四角）。页签名就是模块标题，顺序与 g_module_defs 一致。
void draw_module_tab( const hud_module_def &def )
{
    const float s = S();
    hud_module &m = g_modules[def.id];
    bool vis = g_visible[def.id];
    if( ImGui::Checkbox( t( "Show" ), &vis ) ) {
        g_visible[def.id] = vis;
        g_layout_dirty = true;
        g_hud_dirty = true;
    }
    // 标签放左边、滑条占满余宽：滑条用 "##" 隐藏自己的标签，否则 -1 宽度
    // 会把标签挤出窗口右边缘，只剩一个百分比看不出是哪一项。
    // 滑条按透明度显示（100% 全透明），存储仍是 bg_alpha：0 不透明、1 全透明。
    ImGui::TextUnformatted( t( "Transparency" ) );
    ImGui::SameLine( 4.8f * s );
    ImGui::SetNextItemWidth( -1.0f );
    float transparency = ( 1.0f - m.bg_alpha ) * 100.0f;
    if( ImGui::SliderFloat( "##bg", &transparency, 0.0f, 100.0f, "%.0f%%" ) ) {
        m.bg_alpha = std::max( 0.0f, std::min( 1.0f, 1.0f - transparency / 100.0f ) );
        g_layout_dirty = true;
        g_hud_dirty = true;
    }
    // 内容缩放只影响模块内部的字号与随字号走的间距；模块矩形仍由边框拖拽决定。
    ImGui::TextUnformatted( t( "Content scale" ) );
    ImGui::SameLine( 4.8f * s );
    ImGui::SetNextItemWidth( -1.0f );
    float scale = m.scale * 100.0f;
    if( ImGui::SliderFloat( "##scale", &scale, 50.0f, 200.0f, "%.0f%%" ) ) {
        m.scale = std::max( 0.5f, std::min( 2.0f, scale / 100.0f ) );
        g_layout_dirty = true;
        g_hud_dirty = true;
    }

    std::size_t n_opt = 0;
    const hud_module_opt *opts = module_opts( def.id, n_opt );
    for( std::size_t i = 0; i < n_opt; i++ ) {
        bool on = mod_opt( def.id, opts[i].key );
        if( ImGui::Checkbox( t( opts[i].title ), &on ) ) {
            m.opts[opts[i].key] = on;
            g_layout_dirty = true;
            g_hud_dirty = true;
        }
    }

    const std::string id( def.id );
    if( id == "needs" ) {
        ImGui::SeparatorText( t( "Resources" ) );
        // 动态资源条（负重/电力/魔力/mod）默认全开；体力常驻，不列。
        bool any = false;
        for( const hud_needs_bar &bar : needs_bars( get_avatar() ) ) {
            if( bar.key == "core:stamina" ) {
                continue;
            }
            any = true;
            bool on = bar.enabled;
            if( ImGui::Checkbox( bar.label.c_str(), &on ) ) {
                g_res_enabled[bar.key] = on;
                g_layout_dirty = true;
                g_hud_dirty = true;
            }
        }
        if( !any ) {
            ImGui::TextDisabled( "%s", "—" );
        }
    } else if( id == "widget" ) {
        ImGui::SeparatorText( t( "Widget" ) );
        // widget id 是数据标识、玩家看不出含义，所以选中项先显示 id，够用了；
        // 列表用输入框过滤，上百个 widget 也翻得动。过滤框不自动聚焦，
        // 否则 WantTextInput 恒真会吞掉全部键盘动作。
        static char widget_filter[64] = "";
        ImGui::SetNextItemWidth( 10.0f * s );
        ImGui::InputTextWithHint( "##widget_filter", t( "Filter" ), widget_filter,
                                  static_cast<int>( sizeof( widget_filter ) ) );
        const std::string widget_label =
            g_widget_id.empty() ? std::string( t( "Automatic" ) ) : g_widget_id;
        ImGui::SetNextItemWidth( 14.0f * s );
        if( ImGui::BeginCombo( "##widget_pick", widget_label.c_str() ) ) {
            if( ImGui::Selectable( t( "Automatic" ), g_widget_id.empty() ) ) {
                g_widget_id.clear();
                g_layout_dirty = true;
                g_hud_dirty = true;
            }
            const std::string filter( widget_filter );
            for( const widget &w : widget::get_all() ) {
                const std::string wid = w.getId().str();
                if( !filter.empty() && wid.find( filter ) == std::string::npos ) {
                    continue;
                }
                if( ImGui::Selectable( wid.c_str(), g_widget_id == wid ) ) {
                    g_widget_id = wid;
                    g_layout_dirty = true;
                    g_hud_dirty = true;
                }
            }
            ImGui::EndCombo();
        }
    } else if( id == "minimap" ) {
        ImGui::SeparatorText( t( "Minimap corners" ) );
        // 这组开关要同时置「重绘」与「布局脏」：前者管本帧显示，
        // 后者管写进 hud_probe.json，缺一个就会重启后回默认。
        g_hud_dirty |= ImGui::Checkbox( t( "Weather" ), &g_mm_weather );
        g_hud_dirty |= ImGui::Checkbox( t( "Clock" ), &g_mm_time );
        g_hud_dirty |= ImGui::Checkbox( t( "Body temperature" ), &g_mm_temp );
        g_hud_dirty |= ImGui::Checkbox( t( "Environment" ), &g_mm_env_temp );
        g_hud_dirty |= ImGui::Checkbox( t( "Sound" ), &g_mm_sound );
        g_hud_dirty |= ImGui::Checkbox( t( "Safe mode" ), &g_mm_safe );
        g_hud_dirty |= ImGui::Checkbox( t( "Compass" ), &g_mm_compass );
        g_hud_dirty |= ImGui::Checkbox( t( "Unit direction dots" ), &g_mm_threats );
        g_layout_dirty |= g_hud_dirty;
    }
}

std::string tooltip_fmt( const char *label, const char *value_fmt )
{
    return std::string( t( label ) ) + " " + value_fmt;
}

// F9 透明度统一口径：滑条显示百分比“透明度”，数值越大越透明；0-100%
// 全部可用，存储仍沿用 alpha（0 不透明、1 全透明）。这是背景透明度，
// 拉到 100% 时文字与图标仍会绘制，不会把内容一起隐藏。
static bool transparency_slider( const char *id, float &alpha, const char *fmt )
{
    float transparency = ( 1.0f - alpha ) * 100.0f;
    if( ImGui::SliderFloat( id, &transparency, 0.0f, 100.0f, fmt ) ) {
        alpha = std::clamp( 1.0f - transparency / 100.0f, 0.0f, 1.0f );
        return true;
    }
    return false;
}

// F9 缩放统一用百分比显示，和透明度滑条共用同一套左标签/右滑条布局。
static bool scale_slider( const char *id, float &scale, float min_scale, float max_scale )
{
    float pct = scale * 100.0f;
    ImGui::SetNextItemWidth( -1.0f );
    if( ImGui::SliderFloat( id, &pct, min_scale * 100.0f, max_scale * 100.0f, "%.0f%%" ) ) {
        scale = std::clamp( pct / 100.0f, min_scale, max_scale );
        return true;
    }
    return false;
}

// F9 → Tooltip 页：常驻/透镜两档的透明度、宽度、高度，每列模块数与模块顺序。
void draw_tooltip_tab()
{
    bool changed = false;
    changed |= ImGui::Checkbox( t( "Show" ), &g_tooltip.enabled );
    ImGui::TextUnformatted( t( "Transparency" ) );
    ImGui::SameLine( 4.8f * S() );
    ImGui::SetNextItemWidth( -1.0f );
    changed |= transparency_slider( "##alpha_normal", g_tooltip.alpha_normal,
                                    tooltip_fmt( "idle", "%.0f%%" ).c_str() );
    ImGui::TextUnformatted( t( "Transparency" ) );
    ImGui::SameLine( 4.8f * S() );
    ImGui::SetNextItemWidth( -1.0f );
    changed |= transparency_slider( "##alpha_lens", g_tooltip.alpha_lens,
                                    tooltip_fmt( "lens", "%.0f%%" ).c_str() );
    ImGui::TextUnformatted( t( "Width (px)" ) );
    ImGui::SetNextItemWidth( -1.0f );
    changed |= ImGui::SliderFloat( "##width_normal", &g_tooltip.width_normal, 200.0f, 1400.0f,
                                   tooltip_fmt( "idle", "%.0f" ).c_str() );
    ImGui::SetNextItemWidth( -1.0f );
    changed |= ImGui::SliderFloat( "##width_lens", &g_tooltip.width_lens, 200.0f, 1400.0f,
                                   tooltip_fmt( "lens", "%.0f" ).c_str() );
    ImGui::TextUnformatted( t( "Height (share of screen)" ) );
    ImGui::SetNextItemWidth( -1.0f );
    changed |= ImGui::SliderFloat( "##height_normal", &g_tooltip.height_normal, 0.2f, 0.9f,
                                   tooltip_fmt( "idle", "%.2f" ).c_str() );
    ImGui::SetNextItemWidth( -1.0f );
    changed |= ImGui::SliderFloat( "##height_lens", &g_tooltip.height_lens, 0.2f, 0.9f,
                                   tooltip_fmt( "lens", "%.2f" ).c_str() );
    ImGui::TextUnformatted( t( "Modules per column" ) );
    ImGui::SetNextItemWidth( -1.0f );
    changed |= ImGui::SliderInt( "##blocks_per_column", &g_tooltip.blocks_per_column, 1, 4 );

    ImGui::Separator();
    ImGui::TextUnformatted( t( "Module order" ) );
    for( size_t i = 0; i < g_tooltip_order.size(); ++i ) {
        ImGui::PushID( static_cast<int>( i ) );
        if( ImGui::Button( "^##up" ) && i > 0 ) {
            std::swap( g_tooltip_order[i - 1], g_tooltip_order[i] );
            changed = true;
        }
        ImGui::SameLine();
        if( ImGui::Button( "v##down" ) && i + 1 < g_tooltip_order.size() ) {
            std::swap( g_tooltip_order[i + 1], g_tooltip_order[i] );
            changed = true;
        }
        ImGui::SameLine();
        ImGui::TextUnformatted( t( tooltip_block_label( g_tooltip_order[i] ) ) );
        ImGui::PopID();
    }
    if( changed ) {
        g_layout_dirty = true;
        g_hud_dirty = true;
    }
}
void draw_screen_edge_arrow_tab()
{
    bool changed = false;
    changed |= ImGui::Checkbox( t( "Show" ), &g_screen_edge_arrows.enabled );
    ImGui::TextWrapped( "%s", t( "Visible creatures outside the view get a coloured arrow on a ring around the screen centre." ) );
    ImGui::TextUnformatted( t( "Transparency" ) );
    ImGui::SameLine( 4.8f * S() );
    ImGui::SetNextItemWidth( -1.0f );
    changed |= transparency_slider( "##alpha", g_screen_edge_arrows.alpha, "%.0f%%" );
    ImGui::TextUnformatted( t( "Scale" ) );
    ImGui::SameLine( 4.8f * S() );
    changed |= scale_slider( "##scale", g_screen_edge_arrows.scale, 0.5f, 2.0f );
    ImGui::TextWrapped( "%s", t( "White: neutral, red: hostile, green: friendly." ) );
    if( changed ) {
        g_layout_dirty = true;
        g_hud_dirty = true;
    }
}

void draw_edit_window()
{
    if( !g_edit ) {
        return;
    }
    const ImVec2 d = ImGui::GetIO().DisplaySize;
    const float s = S0();
    // 页签按 g_module_defs 生成，下面要用 g_visible[def.id]；operator[] 会插入
    // false，所以先确保注册表与显隐表都已初始化。
    init_registry();
    ImGui::SetNextWindowPos( ImVec2( d.x * 0.5f, 8.0f ), ImGuiCond_Always, ImVec2( 0.5f, 0.0f ) );
    // 固定尺寸 + 每个页签内部滚动：选项再多也不会把窗口撑出屏幕。
    const float win_w = std::min( 30.0f * s, std::max( 320.0f, d.x - 40.0f ) );
    ImGui::SetNextWindowSize( ImVec2( win_w, std::min( d.y * 0.72f, 30.0f * s ) ),
                              ImGuiCond_Always );
    ImGui::PushStyleColor( ImGuiCol_WindowBg, ImVec4( 0.06f, 0.06f, 0.055f, 0.96f ) );
    ImGui::PushStyleColor( ImGuiCol_Border, ImVec4( 0.55f, 0.50f, 0.32f, 1.0f ) );
    ImGui::PushStyleVar( ImGuiStyleVar_WindowRounding, 6.0f );
    ImGui::PushStyleColor( ImGuiCol_FrameBg, ImVec4( 0.12f, 0.12f, 0.13f, 0.90f ) );
    ImGui::PushStyleColor( ImGuiCol_FrameBgHovered, ImVec4( 0.18f, 0.18f, 0.19f, 1.0f ) );
    ImGui::PushStyleColor( ImGuiCol_FrameBgActive, ImVec4( 0.22f, 0.22f, 0.23f, 1.0f ) );
    ImGui::PushStyleColor( ImGuiCol_CheckMark, ImVec4( 0.80f, 0.82f, 0.78f, 1.0f ) );
    ImGui::PushStyleColor( ImGuiCol_SliderGrab, ImVec4( 0.58f, 0.58f, 0.54f, 0.95f ) );
    ImGui::PushStyleColor( ImGuiCol_SliderGrabActive, ImVec4( 0.76f, 0.76f, 0.72f, 1.0f ) );
    ImGui::PushStyleColor( ImGuiCol_Button, ImVec4( 0.16f, 0.16f, 0.18f, 0.85f ) );
    ImGui::PushStyleColor( ImGuiCol_ButtonHovered, ImVec4( 0.26f, 0.26f, 0.28f, 0.95f ) );
    ImGui::PushStyleColor( ImGuiCol_ButtonActive, ImVec4( 0.34f, 0.34f, 0.36f, 1.0f ) );
    ImGui::PushStyleColor( ImGuiCol_Tab, ImVec4( 0.12f, 0.12f, 0.13f, 1.0f ) );
    ImGui::PushStyleColor( ImGuiCol_TabHovered, ImVec4( 0.22f, 0.22f, 0.23f, 1.0f ) );
    ImGui::PushStyleColor( ImGuiCol_TabSelected, ImVec4( 0.30f, 0.30f, 0.31f, 1.0f ) );
    ImGui::PushStyleColor( ImGuiCol_TabSelectedOverline, ImVec4( 0.62f, 0.62f, 0.58f, 1.0f ) );
    ImGui::Begin( t( "HUD settings" ), nullptr, ImGuiWindowFlags_NoTitleBar |
                  ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                  ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoResize );
    if( ImGui::Button( t( "Reset layout" ) ) ) {
        reset_layout();
        g_layout_dirty = true;
        g_hud_dirty = true;
    }
    ImGui::SameLine();
    if( ImGui::Button( t( "Done" ) ) ) {
        g_edit = false;
        save_layout();
        g_hud_dirty = true;
    }
    ImGui::Separator();
    if( ImGui::BeginTabBar( "##hud_tabs" ) ) {
        if( ImGui::BeginTabItem( t( "Tooltip" ) ) ) {
            ImGui::BeginChild( "##tooltip_tab", ImVec2( 0.0f, 0.0f ), false );
            draw_tooltip_tab();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if( ImGui::BeginTabItem( t( "Arrows" ) ) ) {
            ImGui::BeginChild( "##arrows_tab", ImVec2( 0.0f, 0.0f ), false );
            draw_screen_edge_arrow_tab();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if( ImGui::BeginTabItem( t( "Hotbar" ) ) ) {
            ImGui::BeginChild( "##hotbar_tab", ImVec2( 0.0f, 0.0f ), false );
            bool changed = false;
            if( ImGui::Checkbox( t( "Show" ), &g_hotbar_visible ) ) {
                if( !g_hotbar_visible ) {
                    g_hotbar_edit = -1;
                }
                changed = true;
            }
            ImGui::TextWrapped( "%s", t( "Bind items from the inventory item menu; right-click a slot to pick how it is used." ) );
            ImGui::TextUnformatted( t( "Transparency" ) );
            ImGui::SameLine( 4.8f * S() );
            ImGui::SetNextItemWidth( -1.0f );
            changed |= transparency_slider( "##hotbar_alpha", g_hotbar_alpha, "%.0f%%" );
            ImGui::TextUnformatted( t( "Scale" ) );
            ImGui::SameLine( 4.8f * S() );
            changed |= scale_slider( "##hotbar_scale", g_hotbar_scale, 0.6f, 1.6f );
            if( changed ) {
                g_layout_dirty = true;
                g_hud_dirty = true;
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        for( const hud_module_def &def : g_module_defs ) {
            if( ImGui::BeginTabItem( t( def.title ) ) ) {
                const std::string child = std::string( "##tab_" ) + def.id;
                ImGui::BeginChild( child.c_str(), ImVec2( 0.0f, 0.0f ), false );
                draw_module_tab( def );
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor( 15 );
}

// 编辑态有底板时只重画 HUD，否则才申请整屏重绘（含地形）。
void hud_request_redraw()
{
    if( g_edit && g_plate_ready ) {
        if( g_hud ) {
            g_hud->invalidate_ui();
        }
    } else if( g ) {
        g->invalidate_main_ui_adaptor();
    }
}

// 悬停 tooltip（docs/56 步骤①）：内容仍由 print_all_tile_info 生成，先写进一个临时
// curses 窗口，再按颜色分段画成 ImGui 浮层。几何是 (16,16) 偏移、贴边翻转、限宽限高。
hud_rect g_tooltip_rect;
bool g_tooltip_rect_valid = false;

ImVec4 tooltip_color( catacurses::base_color c )
{
    const size_t idx = static_cast<size_t>( c );
    if( idx >= windowsPalette.size() ) {
        return ImVec4( 1.0f, 1.0f, 1.0f, 1.0f );
    }
    const SDL_Color &s = windowsPalette[idx];
    ImVec4 col( s.r / 255.0f, s.g / 255.0f, s.b / 255.0f, 1.0f );
    // 深色词（如「光照：黑暗」）在近乎不透明的深底浮层上看不见，抬到可见下限并保留色相。
    const float brightest = std::max( col.x, std::max( col.y, col.z ) );
    if( brightest < 0.30f ) {
        const float lift = 0.30f - brightest;
        col.x += lift;
        col.y += lift;
        col.z += lift;
    }
    return col;
}

struct tooltip_run {
    std::string text;
    ImVec4 color;
};

using tooltip_line = std::vector<tooltip_run>;

struct tooltip_block_lines {
    std::vector<tooltip_line> lines;
};

// 生物块常驻只留 4 行（装备清单进透镜）。
constexpr int resident_creature_lines = 4;
// 物品块常驻 4 行、透镜下最多 8 行（再多就该用滚轮看）。
constexpr int resident_items_lines = 4;
constexpr int lens_items_lines = 8;

std::optional<tripoint_bub_ms> g_tooltip_cell;
int g_tooltip_turn = -1;
bool g_tooltip_lens = false;
int g_tooltip_gen_cols = 0;
std::vector<tooltip_block_lines> g_tooltip_blocks;

void append_run( tooltip_line &line, const std::string &text, const ImVec4 &color )
{
    if( text.empty() ) {
        return;
    }
    if( !line.empty() && line.back().color.x == color.x && line.back().color.y == color.y &&
        line.back().color.z == color.z ) {
        line.back().text += text;
    } else {
        line.push_back( { text, color } );
    }
}

void read_window_lines( const catacurses::window &win, int cols, int rows,
                        std::vector<tooltip_line> &out )
{
    const cata_cursesport::WINDOW *native = win.get<cata_cursesport::WINDOW>();
    if( native == nullptr ) {
        return;
    }
    for( int y = 1; y < rows && y < static_cast<int>( native->line.size() ); ++y ) {
        const std::vector<cata_cursesport::cursecell> &cells = native->line[y].chars;
        tooltip_line runs;
        std::string text;
        catacurses::base_color cur = cells.empty() ? catacurses::white : cells[0].FG;
        for( int x = 0; x < cols && x < static_cast<int>( cells.size() ); ++x ) {
            if( cells[x].FG != cur ) {
                while( !text.empty() && text.back() == ' ' ) {
                    text.pop_back();
                }
                append_run( runs, text, tooltip_color( cur ) );
                text.clear();
                cur = cells[x].FG;
            }
            text += cells[x].ch;
        }
        while( !text.empty() && text.back() == ' ' ) {
            text.pop_back();
        }
        append_run( runs, text, tooltip_color( cur ) );
        out.push_back( runs );
    }
    size_t trailing = out.size();
    while( trailing > 0 && out[trailing - 1].empty() ) {
        --trailing;
    }
    out.resize( trailing );
}

// 按像素宽度重新折行：curses 那边按列折，这里按 ImGui 实际字宽折，保证不越出列宽。
void wrap_lines( const std::vector<tooltip_line> &in, float col_px,
                  std::vector<tooltip_line> &out )
{
    for( const tooltip_line &line : in ) {
        tooltip_line cur;
        float cur_w = 0.0f;
        for( const tooltip_run &run : line ) {
            const std::string &text = run.text;
            size_t i = 0;
            while( i < text.size() ) {
                const unsigned char lead = static_cast<unsigned char>( text[i] );
                size_t len = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
                len = std::min( len, text.size() - i );
                const std::string ch = text.substr( i, len );
                i += len;
                const float ch_w = ImGui::CalcTextSize( ch.c_str() ).x;
                if( cur_w + ch_w > col_px && cur_w > 0.0f ) {
                    out.push_back( cur );
                    cur.clear();
                    cur_w = 0.0f;
                }
                append_run( cur, ch, run.color );
                cur_w += ch_w;
            }
        }
        if( !cur.empty() ) {
            out.push_back( cur );
        }
    }
}

void build_tooltip_blocks( const tripoint_bub_ms &cell, int cols, int max_rows, bool lens )
{
    g_tooltip_blocks.clear();
    tile_info_options opts;
    opts.terrain_description = lens;
    opts.compact = true;
    for( const tile_info_block block : g_tooltip_order ) {
        int rows = max_rows;
        if( block == tile_info_block::creature && !lens ) {
            rows = std::min( rows, resident_creature_lines );
        } else if( block == tile_info_block::items ) {
            rows = std::min( rows, lens ? lens_items_lines : resident_items_lines );
        }
        catacurses::window win = catacurses::newwin( rows + 2, cols, point::zero );
        if( !g->print_tile_info_block( block, cell, win, rows, opts ) ) {
            continue;
        }
        tooltip_block_lines blk;
        read_window_lines( win, cols, rows + 2, blk.lines );
        if( blk.lines.empty() ) {
            continue;
        }
        const bool capped = ( block == tile_info_block::creature && !lens ) ||
                            block == tile_info_block::items;
        if( capped && static_cast<int>( blk.lines.size() ) >= rows ) {
            tooltip_line more;
            append_run( more, "…", tooltip_color( catacurses::dark_gray ) );
            blk.lines.push_back( more );
        }
        g_tooltip_blocks.push_back( std::move( blk ) );
    }
}

void draw_hover_tooltip()
{
    g_tooltip_rect_valid = false;
    if( !ui_shell::enabled() || !g_tooltip.enabled ) {
        return;
    }
    g_hover_blocked = hud_hover_blocked();
    // 世界循环最近没打过招呼（菜单、uilist、施法页）或者光标压在模块上：都不画。
    if( g_hover_blocked || !ui_shell::hover_live() ) {
        return;
    }
    // 射击页自己就在显示目标信息，两个框会叠在一起（docs/58 §5）。
    if( ui_shell::shot_page().has_value() ) {
        return;
    }
    const std::optional<tripoint_bub_ms> cell = ui_shell::hover_tile();
    ImGuiIO &io = ImGui::GetIO();
    if( !cell || io.DisplaySize.x <= 0.0f ) {
        return;
    }

    const float char_w = std::max( 1.0f, ImGui::CalcTextSize( "0" ).x );
    const float cap_px = std::max( 200.0f, std::min( g_detail ? g_tooltip.width_lens :
                                   g_tooltip.width_normal, io.DisplaySize.x * 0.9f ) );
    const float rows_frac = g_detail ? g_tooltip.height_lens : g_tooltip.height_normal;
    const float line_h = ImGui::GetTextLineHeightWithSpacing();
    const int max_rows = std::max( 4, static_cast<int>( io.DisplaySize.y * rows_frac / line_h ) );
    const int gen_cols = std::max( 24, static_cast<int>( cap_px / char_w ) );

    const int turn = to_turn<int>( calendar::turn );
    if( !g_tooltip_cell || *g_tooltip_cell != *cell || g_tooltip_turn != turn ||
        g_tooltip_lens != g_detail || g_tooltip_gen_cols != gen_cols ) {
        g_tooltip_cell = cell;
        g_tooltip_turn = turn;
        g_tooltip_lens = g_detail;
        g_tooltip_gen_cols = gen_cols;
        build_tooltip_blocks( *cell, gen_cols, max_rows, g_detail );
    }
    if( g_tooltip_blocks.empty() ) {
        return;
    }

    // 两个模块一列；列太多就并成更少的列，保证每列不至于窄到不可读。
    const float gap = 10.0f;
    const int per_col_cfg = std::max( 1, g_tooltip.blocks_per_column );
    size_t ncols = ( g_tooltip_blocks.size() + per_col_cfg - 1 ) / per_col_cfg;
    while( ncols > 1 && ( cap_px - gap * static_cast<float>( ncols - 1 ) ) /
          static_cast<float>( ncols ) < 150.0f ) {
        --ncols;
    }
    const float col_px = ( cap_px - gap * static_cast<float>( ncols - 1 ) ) /
                          static_cast<float>( ncols );
    const size_t per_col = ( g_tooltip_blocks.size() + ncols - 1 ) / ncols;

    std::vector<std::vector<tooltip_line>> columns;
    for( size_t i = 0; i < g_tooltip_blocks.size(); i += per_col ) {
        std::vector<tooltip_line> col;
        for( size_t k = i; k < std::min( i + per_col, g_tooltip_blocks.size() ); ++k ) {
            if( !col.empty() ) {
                col.push_back( tooltip_line() );
            }
            wrap_lines( g_tooltip_blocks[k].lines, col_px, col );
        }
        columns.push_back( std::move( col ) );
    }

    const ImGuiStyle &style = ImGui::GetStyle();
    std::vector<float> col_width( columns.size(), 0.0f );
    size_t max_lines = 0;
    for( size_t c = 0; c < columns.size(); ++c ) {
        for( const tooltip_line &line : columns[c] ) {
            float sum = 0.0f;
            for( const tooltip_run &run : line ) {
                sum += ImGui::CalcTextSize( run.text.c_str() ).x;
            }
            col_width[c] = std::max( col_width[c], sum );
        }
        max_lines = std::max( max_lines, columns[c].size() );
    }
    float content_w = gap * static_cast<float>( columns.size() - 1 );
    for( const float cw : col_width ) {
        content_w += cw;
    }
    const float width = content_w + style.WindowPadding.x * 2.0f;
    const float height = static_cast<float>( max_lines ) * line_h - style.ItemSpacing.y +
                         style.WindowPadding.y * 2.0f;

    ImVec2 pos( io.MousePos.x + 16.0f, io.MousePos.y + 16.0f );
    pos.x = std::min( pos.x, io.DisplaySize.x - width - 8.0f );
    pos.y = std::min( pos.y, io.DisplaySize.y - height - 8.0f );
    pos.x = std::max( pos.x, 8.0f );
    pos.y = std::max( pos.y, 8.0f );

    ImGui::SetNextWindowPos( pos, ImGuiCond_Always );
    ImGui::SetNextWindowSize( ImVec2( width, height ), ImGuiCond_Always );
    const float alpha = g_detail ? g_tooltip.alpha_lens : g_tooltip.alpha_normal;
    ImGui::PushStyleColor( ImGuiCol_WindowBg, ImVec4( 0.02f, 0.02f, 0.03f, alpha ) );
    ImGui::PushStyleColor( ImGuiCol_Border, ImVec4( 0.45f, 0.45f, 0.50f, 0.45f ) );
    ImGui::PushStyleVar( ImGuiStyleVar_WindowRounding, 6.0f );
    ImGui::PushStyleVar( ImGuiStyleVar_WindowBorderSize, 1.0f );
    ImGui::Begin( "##hover_tooltip", nullptr,
                  ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                  ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                  ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse |
                  ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoInputs |
                  ImGuiWindowFlags_NoBringToFrontOnFocus );
    ImGui::BringWindowToDisplayFront( ImGui::GetCurrentWindow() );

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    float offset_x = 0.0f;
    for( size_t c = 0; c < columns.size(); ++c ) {
        for( size_t r = 0; r < columns[c].size(); ++r ) {
            const tooltip_line &line = columns[c][r];
            if( line.empty() ) {
                continue;
            }
            ImGui::SetCursorScreenPos( ImVec2( origin.x + offset_x,
                                              origin.y + static_cast<float>( r ) * line_h ) );
            for( size_t i = 0; i < line.size(); ++i ) {
                if( i > 0 ) {
                    ImGui::SameLine( 0.0f, 0.0f );
                }
                ImGui::PushStyleColor( ImGuiCol_Text, line[i].color );
                ImGui::TextUnformatted( line[i].text.c_str() );
                ImGui::PopStyleColor();
            }
        }
        offset_x += col_width[c] + gap;
    }
    ImGui::End();
    ImGui::PopStyleVar( 2 );
    ImGui::PopStyleColor( 2 );

    g_tooltip_rect = { pos.x, pos.y, pos.x + width, pos.y + height };
    g_tooltip_rect_valid = true;
}

const char *recoil_text( int level )
{
    switch( level ) {
        case 3:
            return t( "High" );
        case 2:
            return t( "Medium" );
        case 1:
            return t( "Low" );
        default:
            return t( "None" );
    }
}

constexpr ImU32 shot_col_track = IM_COL32( 34, 34, 38, 210 );
constexpr ImU32 shot_col_picked = IM_COL32( 62, 66, 78, 235 );
constexpr ImU32 shot_col_accent = IM_COL32( 230, 200, 120, 255 );

// 射击页底部条（docs/58 §5）：只渲染引擎交过来的数据。
// 主条一行标签、一行数值，条在中间、伤害在条下；两侧是可收起的翼。
void draw_shot_page()
{
    if( g_edit ) {
        // 编辑 HUD 时页面不画，但矩形/悬停必须清掉：否则旧矩形会继续吞地图点击。
        ui_shell::set_shot_rects( {} );
        ui_shell::set_shot_regions( {} );
        ui_shell::set_shot_hover( false );
        return;
    }
    const std::optional<shot_page_data> page = ui_shell::shot_page();
    if( !page ) {
        return;
    }
    ImGuiIO &io = ImGui::GetIO();
    const ImGuiStyle &style = ImGui::GetStyle();
    const ImU32 shot_col_normal = ImGui::ColorConvertFloat4ToU32( g_shot.col_normal );
    const ImU32 shot_col_crit = ImGui::ColorConvertFloat4ToU32( g_shot.col_crit );
    const ImU32 shot_col_graze = ImGui::ColorConvertFloat4ToU32( g_shot.col_graze );
    const float lh = ImGui::GetTextLineHeightWithSpacing();
    const float bar_h = std::max( 10.0f, lh * 0.6f );
    const int n_modes = static_cast<int>( page->modes.size() );

    const shot_mode_row *cur = nullptr;
    for( const shot_mode_row &row : page->modes ) {
        if( row.selected ) {
            cur = &row;
            break;
        }
    }
    if( cur == nullptr && !page->modes.empty() ) {
        cur = &page->modes.front();
    }
    const int hit = cur ? cur->hit : 0;
    const int crit = cur ? cur->crit : 0;
    const int graze = cur ? cur->graze : 0;
    const int normal = std::max( 0, hit - crit - graze );

    // 列宽：命中 / 暴击 / 条(含条下伤害) / 擦伤 / 行动点。
    const float col_w = std::max( 66.0f,
                        ImGui::CalcTextSize( "1000" ).x * 1.55f + 12.0f );
    const float bar_w = 250.0f;
    const float cgap = 16.0f;
    const float pad = style.WindowPadding.x * 2.0f;
    const float main_w = ( col_w * 4.0f + bar_w + cgap * 4.0f + pad + 16.0f ) * g_shot.width_scale;
    const float cell_h = lh * 1.9f + 4.0f;
    const float main_h = ( bar_h + lh * 1.85f + ImGui::GetFontSize() * 1.5f * 1.05f + cell_h +
                           style.WindowPadding.y * 2.0f + 2.0f ) * g_shot.height_scale;
    // 翼宽按实测内容定（中文比英文宽，写死 200 会截字）。
    float wing_w = 190.0f;
    for( const shot_mode_row &row : page->modes ) {
        wing_w = std::max( wing_w, ImGui::CalcTextSize(
                               string_format( "%s %s", row.name, t( "Aim" ) ).c_str() ).x + 40.0f );
    }
    wing_w = std::max( wing_w, ImGui::CalcTextSize( ( page->weapon_name + " 0000" ).c_str() ).x + 40.0f );
    wing_w = std::max( wing_w, ImGui::CalcTextSize( ( page->ammo + " 0000" ).c_str() ).x + 40.0f );
    wing_w = std::max( wing_w, ImGui::CalcTextSize( string_format( "%s 100%%", t( "Aim completion" ) ).c_str() ).x + 40.0f );
        wing_w = std::min( wing_w, 300.0f ) * 0.88f * g_shot.wing_scale;

    float total_w = main_w + 20.0f;
    if( g_shot_left_open ) {
        total_w += wing_w;
    }
    if( g_shot_right_open ) {
        total_w += wing_w;
    }
    const float center_x = ( io.DisplaySize.x - total_w ) * 0.5f;
    const float bottom_y = io.DisplaySize.y;
    float main_x = center_x;
    if( g_shot_left_open ) {
        main_x += wing_w;
    }
    const ImVec2 main_pos( main_x, bottom_y - main_h );

    const auto begin_panel = [&]( const char *id, const ImVec2 &pos, const ImVec2 &size ) {
        ImGui::SetNextWindowPos( pos, ImGuiCond_Always );
        ImGui::SetNextWindowSize( size, ImGuiCond_Always );
        ImGui::PushStyleColor( ImGuiCol_WindowBg, ImVec4( 0.02f, 0.02f, 0.03f, 0.84f ) );
        ImGui::PushStyleColor( ImGuiCol_Border, ImVec4( 0.42f, 0.42f, 0.47f, 0.5f ) );
        ImGui::PushStyleVar( ImGuiStyleVar_WindowRounding, 3.0f );
        ImGui::PushStyleVar( ImGuiStyleVar_WindowBorderSize, 1.0f );
        ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 12.0f, 8.0f ) );
        ImGui::Begin( id, nullptr,
                      ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse |
                      ImGuiWindowFlags_NoNavFocus );
        ImGui::BringWindowToDisplayFront( ImGui::GetCurrentWindow() );
        ImGui::SetWindowFontScale( g_shot.font_scale );
    };
    const auto end_panel = [&]() {
        if( ImGui::IsWindowHovered( ImGuiHoveredFlags_AllowWhenBlockedByActiveItem ) &&
            ImGui::IsMouseClicked( ImGuiMouseButton_Left ) ) {
            ui_shell::note_shot_click();
        }
        ImGui::End();
        ImGui::PopStyleVar( 3 );
        ImGui::PopStyleColor( 2 );
    };

    // 自己数按键：ImGui 的 IsMouseClicked 在这个 HUD 帧里拿不到点击（实测日志里从未为真），
    // 直接用 SDL 的按键状态做上升沿检测。
    static bool prev_down = false;
    int shell_btn_x = 0;
    int shell_btn_y = 0;
    const Uint32 shell_btn_state = SDL_GetMouseState( &shell_btn_x, &shell_btn_y );
    const bool now_down = ( shell_btn_state & SDL_BUTTON_LMASK ) != 0;
    const bool clicked = now_down && !prev_down;
    prev_down = now_down;
    bool consumed = false;
    bool pointer_on_page = false;
    std::vector<ui_shell::shot_rect> page_rects;
    std::vector<ui_shell::shot_region> page_regions;
    const auto in_rect = [&]( const ImVec2 &a2, const ImVec2 &b2 ) {
        const ImVec2 m = io.MousePos;
        return m.x >= a2.x && m.x <= b2.x && m.y >= a2.y && m.y <= b2.y;
    };

    // ---- 左翼：默认射击行为（全部自绘，避免 ImGui 控件抢 active-id）。
    if( g_shot_left_open ) {
        begin_panel( "##shot_left", ImVec2( center_x, bottom_y - main_h ),
                     ImVec2( wing_w, main_h ) );
        page_rects.push_back( { center_x, bottom_y - main_h, wing_w, main_h } );
        ImDrawList *wdl = ImGui::GetWindowDrawList();
        ImFont *wfont = ImGui::GetFont();
        const float wsize = ImGui::GetFontSize() * 0.88f;
        const ImVec2 wo = ImGui::GetCursorScreenPos();
        const double aim_pct = ui_shell::shot_aim_pct();
        // 不要标题行：三档直接顶格，滑条吃满翼宽（2026-12-06 用户定）。
        float by = wo.y + 2.0f;
        // 右侧留出「开火模式」按钮列（放右翼会被截字，2026-12-06 用户反馈）。
        const float mode_w = 92.0f;
        const float bw = wing_w - 24.0f - mode_w - 8.0f;
        const char *names[3] = { t( "Regular aim" ), t( "Careful aim" ), t( "Precise aim" ) };
        // 原版三档散布阈值（ranged.cpp:2243-2247）：10% / 2.5% / 0%，
        // 按 threshold = sight + (MAX_RECOIL - sight) × (100 - p)/100 反解成完成度。
        const double pcts[3] = { 90.0, 97.5, 100.0 };
        const auto pct_text = []( double p ) {
            const double rounded = std::round( p );
            if( std::abs( p - rounded ) < 0.05 ) {
                return string_format( "%d%%", static_cast<int>( rounded ) );
            }
            return string_format( "%.1f%%", p );
        };
        const float presets_top = by;
        for( int i = 0; i < 3; ++i ) {
            const ImVec2 a2( wo.x, by );
            const ImVec2 b2( wo.x + bw, by + wsize + 8.0f );
            const bool hot = in_rect( a2, b2 );
            const bool on = std::abs( aim_pct - pcts[i] ) < 0.05;
            wdl->AddRectFilled( a2, b2, on ? shot_col_picked :
                                  ( hot ? IM_COL32( 52, 52, 58, 235 ) : IM_COL32( 34, 34, 38, 220 ) ), 3.0f );
            if( on ) {
                wdl->AddRectFilled( a2, ImVec2( a2.x + 3.0f, b2.y ), shot_col_accent, 2.0f );
            }
            wdl->AddText( wfont, wsize, ImVec2( a2.x + 8.0f, a2.y + 4.0f ),
                          IM_COL32( 232, 232, 228, 255 ), names[i] );
            page_regions.push_back( { 200 + i, { a2.x, a2.y, b2.x - a2.x, b2.y - a2.y } } );
            by += wsize + 12.0f;
        }
        // 模式按钮：竖着占三档的高度，三行小字（标题 / 模式名 / 切换）。
        // 只有一种模式时不可点（不登记区域）——等价原版「Your %s has only one firing mode.」的静默版。
        {
            const ImVec2 ma( wo.x + bw + 8.0f, presets_top );
            const ImVec2 mb( ma.x + mode_w, by - 12.0f );
            const bool can = page->multi_mode;
            const bool mhot = can && in_rect( ma, mb );
            wdl->AddRectFilled( ma, mb, mhot ? IM_COL32( 52, 52, 58, 235 ) : IM_COL32( 34, 34, 38, 220 ), 3.0f );
            wdl->AddRect( ma, mb, can ? IM_COL32( 96, 96, 104, 200 ) : IM_COL32( 70, 70, 76, 140 ), 3.0f );
            if( can ) {
                page_regions.push_back( { 600, { ma.x, ma.y, mode_w, mb.y - ma.y } } );
            }
            const float ms = wsize * 0.82f;
            const auto ctext = [&]( const std::string &txt, float y, ImU32 col ) {
                const float tw = wfont->CalcTextSizeA( ms, FLT_MAX, 0.0f, txt.c_str() ).x;
                wdl->AddText( wfont, ms, ImVec2( ma.x + ( mode_w - tw ) * 0.5f, y ), col, txt.c_str() );
            };
            const float gap = ms + 3.0f;
            float my = ma.y + ( ( mb.y - ma.y ) - gap * 3.0f ) * 0.5f;
            ctext( t( "Fire mode" ), my, IM_COL32( 168, 168, 172, 255 ) );
            my += gap;
            ctext( page->fire_mode, my, can ? IM_COL32( 240, 240, 236, 255 ) : IM_COL32( 190, 190, 186, 255 ) );
            if( can ) {
                my += gap;
                ctext( t( "Switch" ), my, IM_COL32( 150, 180, 220, 255 ) );
            }
        }
        // 滑条：占满翼宽，提示与百分比写在条内（省一行字、扩大可拖范围）。
        const float slider_h = std::max( 20.0f, lh * 1.25f );
        const ImVec2 ta( wo.x, by + 6.0f );
        const ImVec2 tb( wo.x + wing_w - 24.0f, ta.y + slider_h );
        wdl->AddRectFilled( ta, tb, shot_col_track, 3.0f );
        const float frac = static_cast<float>( aim_pct ) / 100.0f;
        wdl->AddRectFilled( ta, ImVec2( ta.x + ( tb.x - ta.x ) * frac, tb.y ),
                            IM_COL32( 88, 118, 190, 235 ), 3.0f );
        const float sts = wsize * 0.86f;
        const float sty = ta.y + ( slider_h - sts ) * 0.5f - 1.0f;
        wdl->AddText( wfont, sts, ImVec2( ta.x + 8.0f, sty ), IM_COL32( 212, 212, 206, 255 ),
                      t( "Aim completion" ) );
        const std::string pv = pct_text( aim_pct );
        const float pvw = wfont->CalcTextSizeA( sts, FLT_MAX, 0.0f, pv.c_str() ).x;
        wdl->AddText( wfont, sts, ImVec2( tb.x - 8.0f - pvw, sty ), IM_COL32( 240, 240, 236, 255 ),
                      pv.c_str() );
        const float knob = ta.x + ( tb.x - ta.x ) * frac;
        wdl->AddRectFilled( ImVec2( knob - 1.5f, ta.y - 2.0f ),
                            ImVec2( knob + 1.5f, tb.y + 2.0f ), IM_COL32( 236, 236, 230, 255 ) );
        page_regions.push_back( { 400, { ta.x, ta.y, tb.x - ta.x, tb.y - ta.y } } );
        ui_shell::set_shot_slider( ta.x, ta.y, tb.x - ta.x, tb.y - ta.y );

        if( ImGui::IsWindowHovered( ImGuiHoveredFlags_AllowWhenBlockedByActiveItem ) ) {
            pointer_on_page = true;
            if( clicked ) {
                consumed = true;
            }
        }
        end_panel();
    }

    // ---- 右翼：一行一项，字号略小。
    if( g_shot_right_open ) {
        begin_panel( "##shot_right", ImVec2( main_pos.x + main_w, bottom_y - main_h ),
                     ImVec2( wing_w, main_h ) );
        page_rects.push_back( { main_pos.x + main_w, bottom_y - main_h, wing_w, main_h } );
        ImDrawList *rdl = ImGui::GetWindowDrawList();
        ImFont *rfont = ImGui::GetFont();
        const float rsize = ImGui::GetFontSize() * 0.88f;
        const ImVec2 ro = ImGui::GetCursorScreenPos();
        float ry = ro.y;
        const auto line = [&]( const std::string &text, ImU32 col ) {
            rdl->AddText( rfont, rsize, ImVec2( ro.x, ry ), col, text.c_str() );
            ry += rsize + 6.0f;
        };
        line( page->weapon_name, IM_COL32( 240, 240, 236, 255 ) );
        line( string_format( "%s: %s", t( "Recoil" ), recoil_text( page->recoil_level ) ),
              IM_COL32( 205, 205, 200, 255 ) );
        if( !page->ammo.empty() ) {
            // 弹药拆两行：种类一行、余量一行（"9x19mm 空尖弹 (17/17)"）。
            std::string ammo_type = page->ammo;
            std::string ammo_count;
            const size_t paren = ammo_type.rfind( " (" );
            if( paren != std::string::npos ) {
                ammo_count = ammo_type.substr( paren + 2 );
                if( !ammo_count.empty() && ammo_count.back() == ')' ) {
                    ammo_count.pop_back();
                }
                ammo_type = ammo_type.substr( 0, paren );
            }
            line( string_format( "%s: %s", t( "Ammo" ), ammo_type.c_str() ),
                  IM_COL32( 205, 205, 200, 255 ) );
            if( !ammo_count.empty() ) {
                line( string_format( "%s: %s", t( "Amount" ), ammo_count.c_str() ),
                      IM_COL32( 205, 205, 200, 255 ) );
            }
        }
        line( string_format( "%s: %d/%d", t( "Range" ),
                             page->target.valid ? page->target.dist : 0, page->range ),
              IM_COL32( 205, 205, 200, 255 ) );
        if( clicked && ImGui::IsWindowHovered( ImGuiHoveredFlags_AllowWhenBlockedByActiveItem ) ) {
            consumed = true;
        }
        end_panel();
    }
    // ---- 主条。
    begin_panel( "##shot_bar", main_pos, ImVec2( main_w, main_h ) );
    page_rects.push_back( { main_pos.x, main_pos.y, main_w, main_h } );
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    ImFont *font = ImGui::GetFont();
    const float base_size = ImGui::GetFontSize();
    const float big_size = base_size * 1.55f;
    const ImU32 label_col = IM_COL32( 168, 168, 172, 255 );
    const ImU32 value_col = IM_COL32( 242, 242, 238, 255 );

    const float y_bar = o.y + 2.0f;
    const float y_label = o.y + 2.0f;
    const float y_value = o.y + bar_h + lh * 0.30f;
    const float x_hit = o.x;
    const float x_crit = x_hit + col_w + cgap;
    const float x_bar = x_crit + col_w + cgap;
    const float x_graze = x_bar + bar_w + cgap;
    const float x_ap = x_graze + col_w + cgap;

    // 标签行。
    dl->AddText( ImVec2( x_hit, y_label ), label_col, t( "Hit" ) );
    dl->AddText( ImVec2( x_crit, y_label ), label_col, t( "Crit" ) );
    dl->AddText( ImVec2( x_graze, y_label ), label_col, t( "Graze" ) );
    dl->AddText( ImVec2( x_ap, y_label ), label_col, t( "AP" ) );
    // 数值行。
    dl->AddText( font, big_size, ImVec2( x_hit, y_value ), value_col,
                 string_format( "%d%%", hit ).c_str() );
    dl->AddText( font, big_size, ImVec2( x_crit, y_value ), shot_col_crit,
                 string_format( "%d%%", crit ).c_str() );
    dl->AddText( font, big_size, ImVec2( x_graze, y_value ), shot_col_graze,
                 string_format( "%d%%", graze ).c_str() );
    dl->AddText( font, big_size, ImVec2( x_ap, y_value ), value_col,
                 string_format( "%d", cur ? cur->moves : 0 ).c_str() );
    // 三色条。
    const float bar_y = y_bar;
    dl->AddRectFilled( ImVec2( x_bar, bar_y ), ImVec2( x_bar + bar_w, bar_y + bar_h ),
                       shot_col_track, 3.0f );
    {
        float x = x_bar;
        const auto seg = [&]( int pct, ImU32 col ) {
            const float sw = bar_w * ( static_cast<float>( pct ) / 100.0f );
            if( sw <= 0.0f ) {
                return;
            }
            dl->AddRectFilled( ImVec2( x, bar_y ), ImVec2( x + sw, bar_y + bar_h ), col );
            x += sw;
        };
        seg( normal, shot_col_normal );
        seg( crit, shot_col_crit );
        seg( graze, shot_col_graze );
    }
    // 条下的伤害（图2 里在条正下方）。
    const std::string dmg = string_format( "%s %d", t( "Damage" ), page->damage );
    const float dmg_w = ImGui::CalcTextSize( dmg.c_str() ).x;
    dl->AddText( ImVec2( x_bar + ( bar_w - dmg_w ) * 0.5f, y_value + big_size * 0.35f ),
                 IM_COL32( 225, 225, 220, 255 ), dmg.c_str() );

    // 模式格。
    const float cells_y = y_value + big_size * 1.05f;
    const float inner_w = main_w - pad;
    const float cell_w = n_modes > 0 ? ( inner_w - 8.0f * static_cast<float>( n_modes - 1 ) ) /
                                     static_cast<float>( n_modes ) : inner_w;
    for( int i = 0; i < n_modes; ++i ) {
        const shot_mode_row &row = page->modes[i];
        const float x0 = o.x + static_cast<float>( i ) * ( cell_w + 8.0f );
        const ImVec2 c0( x0, cells_y );
        const ImVec2 c1( x0 + cell_w, cells_y + cell_h );
        if( row.selected ) {
            dl->AddRectFilled( c0, c1, shot_col_picked, 4.0f );
            dl->AddRectFilled( c0, ImVec2( c0.x + 3.0f, c1.y ), shot_col_accent, 2.0f );
        } else {
            dl->AddRectFilled( c0, c1, IM_COL32( 28, 28, 32, 150 ), 4.0f );
        }
        page_regions.push_back( { 100 + i, { c0.x, c0.y, cell_w, cell_h } } );
        if( clicked && in_rect( c0, c1 ) ) {
            ui_shell::set_shot_command( i );
            consumed = true;
        }
        const bool is_default_row = &row == &page->modes.front();
        const std::string title = is_default_row ? t( "Default aim" ) :
                                  string_format( "%s %s", row.name, t( "Aim" ) );
        dl->AddText( ImVec2( c0.x + 8.0f, c0.y + 4.0f ), IM_COL32( 215, 215, 210, 255 ),
                     title.c_str() );
        float tx = c0.x + 8.0f;
        const float ty = c0.y + 4.0f + lh;
        const auto put = [&]( const std::string &text, ImU32 col ) {
            dl->AddText( ImVec2( tx, ty ), col, text.c_str() );
            tx += ImGui::CalcTextSize( text.c_str() ).x;
        };
        put( string_format( "%d", std::max( 0, row.hit - row.crit - row.graze ) ), shot_col_normal );
        put( "/", IM_COL32( 130, 130, 135, 255 ) );
        put( string_format( "%d", row.crit ), shot_col_crit );
        put( "/", IM_COL32( 130, 130, 135, 255 ) );
        put( string_format( "%d", row.graze ), shot_col_graze );
        put( "%", IM_COL32( 130, 130, 135, 255 ) );
        tx += 8.0f;
        put( string_format( "%d", row.moves ), IM_COL32( 150, 150, 155, 255 ) );
    }

    {
        const ImVec2 gp( main_pos.x + main_w - 20.0f, main_pos.y + main_h - 20.0f );
        const ImU32 gc = ui_shell::shot_settings() ? shot_col_accent : IM_COL32( 165, 165, 170, 255 );
        const ImVec2 gc0( gp.x + 9.0f, gp.y + 9.0f );
        dl->AddCircleFilled( gc0, 5.2f, gc, 14 );
        dl->AddCircleFilled( gc0, 2.0f, IM_COL32( 20, 20, 24, 255 ), 10 );
        for( int k = 0; k < 8; ++k ) {
            const float a = static_cast<float>( k ) * 3.14159265f / 4.0f;
            const float dx = std::cos( a );
            const float dy = std::sin( a );
            const ImVec2 t0( gc0.x + dx * 5.0f, gc0.y + dy * 5.0f );
            const ImVec2 t1( gc0.x + dx * 8.2f, gc0.y + dy * 8.2f );
            dl->AddLine( t0, t1, gc, 2.4f );
        }
        page_regions.push_back( { 500, { gp.x, gp.y, 18.0f, 18.0f } } );
    }

    // 主条两端的收起/展开箭头。
    const ImVec2 toggle_y( 0.0f, main_h * 0.5f - lh * 0.5f );
    {
        const float ty = main_pos.y + main_h * 0.5f - lh * 0.5f;
        const ImVec2 la( o.x - 2.0f, ty );
        const ImVec2 lb( o.x + lh + 2.0f, ty + lh );
        {
            const ImU32 ac = IM_COL32( 235, 205, 130, 255 );
            const float cy = la.y + lh * 0.5f;
            if( g_shot_left_open ) {
                dl->AddTriangleFilled( ImVec2( la.x, cy ), ImVec2( la.x + 10.0f, cy - 8.0f ),
                                       ImVec2( la.x + 10.0f, cy + 8.0f ), ac );
            } else {
                dl->AddTriangleFilled( ImVec2( la.x + 10.0f, cy ), ImVec2( la.x, cy - 8.0f ),
                                       ImVec2( la.x, cy + 8.0f ), ac );
            }
        }
        page_regions.push_back( { 300, { la.x - 4.0f, la.y - 6.0f, 28.0f, lh + 12.0f } } );
        page_rects.push_back( { la.x - 4.0f, la.y - 6.0f, 28.0f, lh + 12.0f } );
        const ImVec2 ra( o.x + inner_w - lh, ty );
        const ImVec2 rb( o.x + inner_w, ty + lh );
        {
            const ImU32 ac = IM_COL32( 235, 205, 130, 255 );
            const float cy = ra.y + lh * 0.5f;
            if( g_shot_right_open ) {
                dl->AddTriangleFilled( ImVec2( ra.x + 10.0f, cy ), ImVec2( ra.x, cy - 8.0f ),
                                       ImVec2( ra.x, cy + 8.0f ), ac );
            } else {
                dl->AddTriangleFilled( ImVec2( ra.x, cy ), ImVec2( ra.x + 10.0f, cy - 8.0f ),
                                       ImVec2( ra.x + 10.0f, cy + 8.0f ), ac );
            }
        }
        page_regions.push_back( { 301, { ra.x - 14.0f, ra.y - 6.0f, 28.0f, lh + 12.0f } } );
        page_rects.push_back( { ra.x - 14.0f, ra.y - 6.0f, 28.0f, lh + 12.0f } );
    }
    if( ImGui::IsWindowHovered( ImGuiHoveredFlags_AllowWhenBlockedByActiveItem ) ) {
        pointer_on_page = true;
        if( clicked ) {
            consumed = true;
        }
    }
    end_panel();

    if( consumed ) {
        ui_shell::note_shot_click();
    }
    ui_shell::set_shot_hover( pointer_on_page );
    ui_shell::set_shot_rects( page_rects );
    ui_shell::set_shot_regions( page_regions );
        // 走 ImGui 官方的鼠标捕获开关：下一帧 WantCaptureMouse 直接为 true/false，
    // 引擎的 SDL 泵（sdltiles.cpp:3158）就会像对待日志模块那样把点击交给界面。
    ImGui::SetNextFrameWantCaptureMouse( pointer_on_page );

    // 目标格标记：四角括号，画在最前层的地图上。
    if( page->target.valid && tilecontext && tilecontext->is_valid() ) {
        const point tp = tilecontext->player_to_screen( page->target.pos.xy() );
        const float tsz = static_cast<float>( std::max( 1, tilecontext->get_tile_width() ) );
        const float x0 = static_cast<float>( tp.x );
        const float y0 = static_cast<float>( tp.y );
        const float L = std::max( 4.0f, tsz * 0.35f );
        ImDrawList *fdl = ImGui::GetForegroundDrawList();
        const ImU32 mc = IM_COL32( 235, 120, 110, 235 );
        fdl->AddLine( ImVec2( x0, y0 ), ImVec2( x0 + L, y0 ), mc, 2.0f );
        fdl->AddLine( ImVec2( x0, y0 ), ImVec2( x0, y0 + L ), mc, 2.0f );
        fdl->AddLine( ImVec2( x0 + tsz, y0 ), ImVec2( x0 + tsz - L, y0 ), mc, 2.0f );
        fdl->AddLine( ImVec2( x0 + tsz, y0 ), ImVec2( x0 + tsz, y0 + L ), mc, 2.0f );
        fdl->AddLine( ImVec2( x0, y0 + tsz ), ImVec2( x0 + L, y0 + tsz ), mc, 2.0f );
        fdl->AddLine( ImVec2( x0, y0 + tsz ), ImVec2( x0, y0 + tsz - L ), mc, 2.0f );
        fdl->AddLine( ImVec2( x0 + tsz, y0 + tsz ), ImVec2( x0 + tsz - L, y0 + tsz ), mc, 2.0f );
        fdl->AddLine( ImVec2( x0 + tsz, y0 + tsz ), ImVec2( x0 + tsz, y0 + tsz - L ), mc, 2.0f );
    }

    // 目标面板：放在目标背向玩家的一侧。
    const bool target_panel = page->target.valid && tilecontext != nullptr &&
                              tilecontext->is_valid();
    if( target_panel ) {
    const point tgt_px = tilecontext->player_to_screen( page->target.pos.xy() );
    const point me_px = tilecontext->player_to_screen( get_avatar().pos_bub().xy() );
    const float tw = static_cast<float>( std::max( 1, tilecontext->get_tile_width() ) );
    const float tp_w = g_shot.target_width;
    const float tp_font = g_shot.target_font;
    // 内容行数：名字 + 血条 + 距离 + 态度 (+ 发现你)。
    const float tp_h = ( 3.0f + ( page->target.sees_you ? 1.0f : 0.0f ) ) * lh * tp_font +
                       bar_h + style.WindowPadding.y * 2.0f + 6.0f;
    const bool player_on_left = me_px.x < tgt_px.x;
    float x = player_on_left ? static_cast<float>( tgt_px.x ) + tw + 10.0f
                             : static_cast<float>( tgt_px.x ) - tp_w - 10.0f;
    if( x < 8.0f ) {
        x = static_cast<float>( tgt_px.x ) + tw + 10.0f;
    } else if( x + tp_w > io.DisplaySize.x - 8.0f ) {
        x = static_cast<float>( tgt_px.x ) - tp_w - 10.0f;
    }
    x = std::max( 8.0f, x );
    float y = std::clamp( static_cast<float>( tgt_px.y ) - tp_h * 0.5f, 8.0f,
                          io.DisplaySize.y - tp_h - main_h - 8.0f );
    if( ui_shell::shot_settings() ) {
        // 设置浮层期间把目标面板挪到右上角，避免两块互相遮挡。
        x = io.DisplaySize.x - tp_w - 8.0f;
        y = 8.0f;
    }
    page_rects.push_back( { x, y, tp_w, tp_h } );
    ui_shell::set_shot_rects( page_rects );
    ImGui::SetNextWindowPos( ImVec2( x, y ), ImGuiCond_Always );
    ImGui::SetNextWindowSize( ImVec2( tp_w, tp_h ), ImGuiCond_Always );
    ImGui::PushStyleColor( ImGuiCol_WindowBg,
                           ImVec4( 0.02f, 0.02f, 0.03f, g_shot.target_alpha ) );
    ImGui::PushStyleColor( ImGuiCol_Border, ImVec4( 0.42f, 0.42f, 0.47f, 0.5f ) );
    ImGui::PushStyleVar( ImGuiStyleVar_WindowRounding, 4.0f );
    ImGui::PushStyleVar( ImGuiStyleVar_WindowBorderSize, 1.0f );
    ImGui::Begin( "##shot_target", nullptr,
                  ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                  ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                  ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse |
                  ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoInputs );
    ImGui::BringWindowToDisplayFront( ImGui::GetCurrentWindow() );
    ImGui::SetWindowFontScale( tp_font );
    ImGui::TextUnformatted( page->target.name.c_str() );
    const float hp_w = ImGui::GetContentRegionAvail().x;
    const float hp_frac = page->target.hp_max > 0 ?
                          static_cast<float>( page->target.hp ) / page->target.hp_max : 0.0f;
    const ImVec2 hp0 = ImGui::GetCursorScreenPos();
    ImDrawList *tdl = ImGui::GetWindowDrawList();
    tdl->AddRectFilled( hp0, ImVec2( hp0.x + hp_w, hp0.y + bar_h ), shot_col_track, 3.0f );
    tdl->AddRectFilled( hp0, ImVec2( hp0.x + hp_w * hp_frac, hp0.y + bar_h ),
                        IM_COL32( 200, 60, 60, 220 ), 3.0f );
    ImGui::Dummy( ImVec2( hp_w, bar_h ) );
    ImGui::Text( "%s: %d", t( "Distance" ), page->target.dist );
    ImGui::TextUnformatted( page->target.attitude.c_str() );
    if( page->target.sees_you ) {
        ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 0.95f, 0.80f, 0.20f, 1.0f ) );
        ImGui::TextUnformatted( t( "It can see you" ) );
        ImGui::PopStyleColor();
    }
    ImGui::End();
    ImGui::PopStyleVar( 2 );
    ImGui::PopStyleColor( 2 );
    }
    ui_shell::set_shot_rects( page_rects );

    if( ui_shell::shot_settings() ) {
        ImGui::SetNextWindowPos( ImVec2( main_pos.x + main_w * 0.5f, main_pos.y - 10.0f ),
                                 ImGuiCond_Always, ImVec2( 0.5f, 1.0f ) );
        ImGui::PushStyleColor( ImGuiCol_WindowBg, ImVec4( 0.05f, 0.05f, 0.06f, 0.97f ) );
        ImGui::PushStyleColor( ImGuiCol_Border, ImVec4( 0.45f, 0.45f, 0.50f, 0.60f ) );
        ImGui::PushStyleVar( ImGuiStyleVar_WindowRounding, 4.0f );
        ImGui::PushStyleVar( ImGuiStyleVar_WindowBorderSize, 1.0f );
        ImGui::Begin( "##shot_settings", nullptr,
                      ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                      ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize );
        ImGui::TextUnformatted( t( "Shooting page" ) );
        ImGui::Separator();
        // 一列标签 + 右侧控件：颜色块与滑条共用同一列，左边才不会参差。
        const float label_col = 108.0f;
        const float widget_w = 168.0f;
        const auto row_label = [&]( const char *text ) {
            ImGui::TextUnformatted( text );
            ImGui::SameLine( label_col );
        };
        // 控件自己的 id 用固定串：标签是译文，换语言不该改变控件的 ImGui 身份。
        const auto color_row = [&]( const char *id, const char *label, ImVec4 &col ) {
            row_label( label );
            ImGui::PushID( id );
            ImGui::ColorEdit3( "##swatch", &col.x,
                               ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel );
            ImGui::PopID();
        };
        color_row( "hit", t( "Hit" ), g_shot.col_normal );
        color_row( "crit", t( "Crit" ), g_shot.col_crit );
        color_row( "graze", t( "Graze" ), g_shot.col_graze );
        ImGui::Separator();
        const auto slider_row = [&]( const char *id, const char *label, float &v, float lo,
                                    float hi, const char *fmt ) {
            row_label( label );
            ImGui::PushID( id );
            ImGui::SetNextItemWidth( widget_w );
            ImGui::SliderFloat( "##v", &v, lo, hi, fmt );
            ImGui::PopID();
        };
        slider_row( "width", t( "Width" ), g_shot.width_scale, 0.60f, 1.80f, "%.2f" );
        slider_row( "height", t( "Height" ), g_shot.height_scale, 0.60f, 1.80f, "%.2f" );
        slider_row( "wing", t( "Wing width" ), g_shot.wing_scale, 0.60f, 1.80f, "%.2f" );
        slider_row( "font", t( "Font size" ), g_shot.font_scale, 0.70f, 1.60f, "%.2f" );
        ImGui::Separator();
        slider_row( "target_w", t( "Target width" ), g_shot.target_width, 120.0f, 420.0f,
                    "%.0f" );
        slider_row( "target_a", t( "Target alpha" ), g_shot.target_alpha, 0.20f, 1.0f,
                    "%.2f" );
        slider_row( "target_f", t( "Target font" ), g_shot.target_font, 0.70f, 1.60f,
                    "%.2f" );
        ImGui::Separator();
        if( ImGui::Button( t( "Restore defaults" ) ) ) {
            g_shot = shot_prefs();
            save_layout();
        }
        ImGui::SameLine();
        if( ImGui::Button( t( "Done" ) ) ) {
            ui_shell::toggle_shot_settings();
            save_layout();
        }
        ImGui::End();
        ImGui::PopStyleVar( 2 );
        ImGui::PopStyleColor( 2 );
    }

    // F1 详情窗：比目标块更全的只读一览。
    // F1 详情窗：目标侧的完整信息（身份、防护、装备）。
    const std::optional<ui_shell::shot_detail_data> det = ui_shell::shot_detail_data_now();
    if( ui_shell::shot_detail() && det ) {
        const float dw = 520.0f;
        ImGui::SetNextWindowPos( ImVec2( io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f ),
                                 ImGuiCond_Always, ImVec2( 0.5f, 0.5f ) );
        ImGui::PushStyleColor( ImGuiCol_WindowBg, ImVec4( 0.04f, 0.04f, 0.05f, 0.96f ) );
        ImGui::PushStyleColor( ImGuiCol_Border, ImVec4( 0.45f, 0.45f, 0.50f, 0.60f ) );
        ImGui::PushStyleVar( ImGuiStyleVar_WindowRounding, 4.0f );
        ImGui::PushStyleVar( ImGuiStyleVar_WindowBorderSize, 1.0f );
        ImGui::Begin( "##shot_detail", nullptr,
                      ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                      ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize );
        ImGui::BringWindowToDisplayFront( ImGui::GetCurrentWindow() );
        ImGui::PushTextWrapPos( dw - 24.0f );
        ImGui::TextUnformatted( det->name.c_str() );
        ImGui::SameLine( 0.0f, 16.0f );
        ImGui::TextColored( ImVec4( 0.62f, 0.62f, 0.66f, 1.0f ), "%s  ·  %s  ·  %s",
                            det->kind.c_str(), det->attitude.c_str(),
                            det->sees_you ? t( "It can see you" ) : t( "Unaware of you" ) );
        const float hp_frac = det->hp_max > 0 ?
                              static_cast<float>( det->hp ) / det->hp_max : 0.0f;
        const ImVec2 hp0 = ImGui::GetCursorScreenPos();
        const float hp_w = ImGui::GetContentRegionAvail().x;
        ImDrawList *ddl = ImGui::GetWindowDrawList();
        ddl->AddRectFilled( hp0, ImVec2( hp0.x + hp_w, hp0.y + bar_h ), shot_col_track, 3.0f );
        ddl->AddRectFilled( hp0, ImVec2( hp0.x + hp_w * hp_frac, hp0.y + bar_h ),
                            IM_COL32( 200, 60, 60, 220 ), 3.0f );
        ImGui::Dummy( ImVec2( hp_w, bar_h ) );
        ImGui::TextColored( ImVec4( 0.62f, 0.62f, 0.66f, 1.0f ),
                            "%s %d   %s %d   %s %d   %s %d",
                            t( "Distance" ), det->dist, t( "Speed" ), det->speed,
                            t( "Dodge" ), det->dodge, t( "Hit" ), det->hit );
        ImGui::Separator();
        ImGui::TextUnformatted( t( "Protection" ) );
        if( ImGui::BeginTable( "##prot", static_cast<int>( det->types.size() ) + 1 ) ) {
            ImGui::TableSetupColumn( "##part" );
            for( const std::string &ty : det->types ) {
                ImGui::TableSetupColumn( ty.c_str() );
            }
            ImGui::TableHeadersRow();
            for( const ui_shell::shot_protect_row &row : det->protect ) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted( det->per_part ? row.part.c_str() : t( "Overall" ) );
                for( const int v : row.values ) {
                    ImGui::TableNextColumn();
                    ImGui::Text( "%d", v );
                }
            }
            ImGui::EndTable();
        }
        ImGui::Separator();
        ImGui::TextUnformatted( t( "Equipment" ) );
        if( !det->wielded.empty() ) {
            ImGui::Bullet();
            ImGui::SameLine();
            ImGui::TextUnformatted( t( "Wielded" ) );
            ImGui::SameLine();
            cataimgui::draw_colored_text( det->wielded );
        }
        for( const std::string &g : det->gear ) {
            ImGui::Bullet();
            ImGui::SameLine();
            cataimgui::draw_colored_text( g );
        }
        ImGui::PopTextWrapPos();
        ImGui::End();
        ImGui::PopStyleVar( 2 );
        ImGui::PopStyleColor( 2 );
    }
}
void draw_screen_edge_arrows()
{
    if( !g_screen_edge_arrows.enabled || g_edit || !g_game_started ||
        tilecontext == nullptr || !tilecontext->is_valid() ) {
        return;
    }
    const ImVec2 d = ImGui::GetIO().DisplaySize;
    if( d.x <= 0.0f || d.y <= 0.0f ) {
        return;
    }
    const float tw = static_cast<float>( std::max( 1, tilecontext->get_tile_width() ) );
    const float th = static_cast<float>( std::max( 1, tilecontext->get_tile_height() ) );
    const float scale = std::clamp( g_screen_edge_arrows.scale, 0.5f, 2.0f );
    const int alpha = std::clamp( static_cast<int>( g_screen_edge_arrows.alpha * 255.0f ), 0, 255 );
    const float cx = d.x * 0.5f;
    const float cy = d.y * 0.5f;
    // 箭头画在以屏幕中心为圆心、直径约等于 0.9 个屏高的圆上，而不是贴屏幕
    // 边框：玩家视线集中在角色附近，圆环比四边更容易被看到。快捷栏占着顶部
    // 中央时，把圆环再收一点，保证正上方的箭头落在快捷栏下方；快捷栏隐藏时
    // 恢复 0.45 倍屏高，避免缩得太小而圈住角色、挡住视野。
    float radius = d.y * 0.45f;
    if( g_hotbar_visible ) {
        const float hb_scale = std::clamp( g_hotbar_scale, 0.6f, 1.6f );
        const float hb_cell = std::round( S0() * 2.1f * hb_scale );
        const float hb_bottom = 4.0f + hb_cell;
        radius = std::min( radius, cy - hb_bottom - 8.0f );
    }
    radius = std::max( 1.0f, radius );
    const float size = 28.0f * scale;
    const float half = 12.0f * scale;
    const float eps = 0.001f;
    avatar &u = get_avatar();
    // 画在最前层：圆环上可能压着 HUD 模块，画在背景层会被模块吃掉。
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    for( Creature &critter : g->all_creatures() ) {
        if( &critter == &u || critter.is_dead_state() ||
            !u.sees( get_map(), critter ) ) {
            continue;
        }
        const point p = tilecontext->player_to_screen( critter.pos_bub().xy() );
        const bool on_screen = p.x + tw > 0.0f && p.x < d.x &&
                               p.y + th > 0.0f && p.y < d.y;
        if( on_screen ) {
            continue;
        }
        const float tx = static_cast<float>( p.x ) + tw * 0.5f;
        const float ty = static_cast<float>( p.y ) + th * 0.5f;
        const float vx = tx - cx;
        const float vy = ty - cy;
        if( std::fabs( vx ) < eps && std::fabs( vy ) < eps ) {
            continue;
        }
        const float len = std::sqrt( vx * vx + vy * vy );
        const float ux = vx / len;
        const float uy = vy / len;
        const float ex = cx + ux * radius;
        const float ey = cy + uy * radius;
        const ImVec2 tip( ex, ey );
        const ImVec2 base( ex - ux * size, ey - uy * size );
        const ImVec2 perp( -uy * half, ux * half );
        ImU32 col = IM_COL32( 235, 235, 230, alpha );
        switch( critter.attitude_to( u ) ) {
            case Creature::Attitude::HOSTILE:
                col = IM_COL32( 235, 75, 65, alpha );
                break;
            case Creature::Attitude::FRIENDLY:
                col = IM_COL32( 85, 210, 110, alpha );
                break;
            default:
                break;
        }
        dl->AddTriangleFilled( tip, ImVec2( base.x + perp.x, base.y + perp.y ),
                               ImVec2( base.x - perp.x, base.y - perp.y ), col );
        dl->AddTriangle( tip, ImVec2( base.x + perp.x, base.y + perp.y ),
                         ImVec2( base.x - perp.x, base.y - perp.y ),
                         IM_COL32( 10, 10, 10, std::min( 220, alpha ) ), 1.0f );
    }
}

void hud_draw()
{
    // 总开关关闭：整块新 HUD 都不画，原版侧边栏原样回来。
    // 开关本身要在运行时切换，所以变化时请求一次整屏重绘，否则旧像素留在屏幕上。
    static bool last_enabled = true;
    const bool ui_on = ui_shell::enabled();
    if( ui_on != last_enabled ) {
        last_enabled = ui_on;
        if( g ) {
            g->invalidate_main_ui_adaptor();
        }
        if( g_hud ) {
            g_hud->invalidate_ui();
        }
    }
    if( !ui_on ) {
        return;
    }
    if( !ImGui::GetCurrentContext() || !g || !g_game_started || ui_shell::shell_open() ) {
        return;
    }
    // 普通游玩必须与地形同帧，否则半透明模块会叠在自己身上；编辑态有底板兜底。
    if( !g_terrain_drawn && !g_edit ) {
        return;
    }
    if( g_terrain_drawn ) {
        g_terrain_drawn = false;
        // 地形刚重画、HUD 还没画，正是抓底板的时机。
        if( g_edit ) {
            hud_capture_plate();
        }
    } else {
        // 这一趟只重画 HUD：贴回底板代替重画地形。节奏由 hud_request_edit_redraw()
        // 的 60 Hz 自驱控制（输入循环本身只有 8 次/秒），这里不再重复限流。
        if( g_plate_ready && g_plate != nullptr ) {
            SDL_RenderCopy( get_sdl_renderer().get(), g_plate, nullptr, nullptr );
        }
    }
    // Keep one ImGui window alive even when every module is hidden, so ImGui
    // still receives key events and F9 can reopen the editor.
    ImGui::SetNextWindowPos( ImVec2( 0.0f, 0.0f ), ImGuiCond_Always );
    ImGui::SetNextWindowSize( ImVec2( 1.0f, 1.0f ), ImGuiCond_Always );
    ImGui::Begin( "##hud_anchor", nullptr,
                  ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                  ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                  ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                  ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                  ImGuiWindowFlags_NoBringToFrontOnFocus );
    ImGui::End();

    bool layout_loaded = false;
    if( !g_layout_ready ) {
        reset_layout();
        load_layout();
        layout_loaded = true;
    } else if( g_modules.empty() || ImGui::GetIO().DisplaySize.x <= 0.0f ) {
        reset_layout();
        layout_loaded = true;
    }
    // The ImGui display size follows the drawable window, not the font grid.
    // Track it so edge anchors can be restored after a shrink/grow cycle.
    static ImVec2 last_display( 0.0f, 0.0f );
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    if( !layout_loaded && last_display.x > 0.0f && last_display.y > 0.0f &&
        ( std::fabs( display.x - last_display.x ) > 0.5f ||
          std::fabs( display.y - last_display.y ) > 0.5f ) ) {
        reflow_layout( last_display, display );
        g_layout_dirty = true;
    }
    last_display = display;
    if( g_sidebar_pending ) {
        g_sidebar_pending = false;
        apply_sidebar( ui_shell::enabled() || g_sidebar_hidden );
    }
    g_hud_cursor_set = false;
    g_hud_cursor = ImGuiMouseCursor_Arrow;
    g_detail = ImGui::IsKeyDown( ImGuiKey_Tab ) && !ImGui::GetIO().WantTextInput;

    // F9 is read in the normal frame now.  Keep the key-down edge so holding
    // F9 does not alternate edit mode every frame.
    static bool f9_prev = false;
    const bool f9_down = ImGui::IsKeyDown( ImGuiKey_F9 );
    if( f9_down && !f9_prev ) {
        g_edit = !g_edit;
        if( g_edit ) {
            // 进入编辑：要一趟完整地形重绘，好在其中抓底板。
            if( g ) {
                g->invalidate_main_ui_adaptor();
            }
        } else {
            save_layout();
            // 退出编辑：扔掉底板，恢复正常的地形 + HUD 同帧绘制。
            g_plate_ready = false;
            if( g ) {
                g->invalidate_main_ui_adaptor();
            }
        }
    }
    f9_prev = f9_down;

    // 透镜窗口的避让列表每帧重算：上一帧的位置没有意义。
    g_lens_rects.clear();
    // tooltip 在模块之后才画（它要知道模块占了哪里），所以本帧先按上一帧的矩形避让。
    if( g_tooltip_rect_valid ) {
        g_lens_rects.push_back( g_tooltip_rect );
    }
    // 模块里的灰字默认是 50% 灰，压在深底上偏暗；统一提到 62%。
    ImGui::PushStyleColor( ImGuiCol_TextDisabled, ImVec4( 0.62f, 0.62f, 0.60f, 1.0f ) );
    for( const hud_module_def &def : g_module_defs ) {
        if( module_on( def.id ) ) {
            def.draw();
        }
    }
    ImGui::PopStyleColor();
    if( g_edit ) {
        draw_edit_window();
    }
    if( g_layout_dirty && !ImGui::GetIO().MouseDown[0] ) {
        g_layout_dirty = false;
        save_layout();
    }
    if( g_modules_moving ) {
        // 有底板时重画 HUD 就够了：底板会把上一帧的模块像素擦掉。
        hud_request_redraw();
        if( !ImGui::GetIO().MouseDown[0] ) {
            g_modules_moving = false;
        }
    }
    if( g_edit ) {
        // 编辑器要悬停反馈，但每次鼠标移动都申请一次地形重绘会把帧率打下来。
        // 只在真正有可见变化时再要一帧 —— 拖动/缩放（上面的分支已申请）、
        // 本帧有控件被操作、或悬停目标换了。
        static ImGuiID last_hover = 0;
        const ImGuiContext *ctx = ImGui::GetCurrentContext();
        const ImGuiID hover = ctx != nullptr ? ctx->HoveredId : 0;
        const bool changed = g_hud_dirty || hover != last_hover;
        last_hover = hover;
        g_hud_dirty = false;
        if( changed ) {
            hud_request_redraw();
        }
    }
    draw_screen_edge_arrows();
    draw_hover_tooltip();
    draw_shot_page();
    draw_hotbar();
    ui_shell::apply_mouse_cursor( static_cast<int>( g_hud_cursor_set ? g_hud_cursor :
                             ImGuiMouseCursor_Arrow ) );
}

} // namespace

void draw_hud_log()
{
    draw_log_passive();
}

void hud_enter()
{
    if( !enabled() || g_hud ) {
        return;
    }
    g_game_started = false;
    g_layout_ready = false;
    g_hud = std::make_unique<ui_adaptor>();
    g_hud->is_imgui = true;
    g_hud->on_screen_resize( []( ui_adaptor &ui ) {
        ui.position( point::zero, point( TERMX, TERMY ) );
        // 尺寸变了，底板与缓存的小地图纹理都不可信。
        invalidate_hud_caches();
    } );
    g_hud->on_redraw( []( ui_adaptor & ) {
        hud_draw();
    } );
    g_hud->mark_resize();
}

void hud_game_started()
{
    g_game_started = true;
}

void hud_terrain_drawn()
{
    // 总开关被切换时立刻调整原版侧栏，不必重启：现代 UI 打开就把侧栏宽度收成 0，
    // 关掉就还原（docs/34 §5.4）。放在这里是因为 draw_panels 每帧都会调它，
    // 且总开关关掉后 HUD 自己不再跑，只有这里还能收到"该恢复"的信号。
    // 第一次调用时若现代 UI 已经开着（例如选项在启动时就是 true），必须立刻把原版
    // 侧栏收成 0；否则 draw_panels 仍按旧宽度留白，旧侧栏像素留在原地，表现为
    // 右侧一层"残影"。若第一次调用时总开关是关的，则只记录、不动玩家已有宽度。
    static int sidebar_applied = -1;
    const int sidebar_want = ui_shell::enabled() ? 1 : 0;
    if( sidebar_applied < 0 ) {
        sidebar_applied = sidebar_want;
        if( sidebar_want == 1 || g_sidebar_hidden ) {
            apply_sidebar( true );
        }
    } else if( sidebar_applied != sidebar_want ) {
        sidebar_applied = sidebar_want;
        apply_sidebar( sidebar_want == 1 || g_sidebar_hidden );
    }
    // Same pass as the terrain, so the HUD composites over fresh pixels and a
    // half-transparent module never layers onto its own previous frame.
    g_terrain_drawn = true;
    if( g_hud ) {
        g_hud->invalidate_ui();
    }
}

void hud_capture_plate()
{
    if( !g_edit || !g_game_started ) {
        return;
    }
    // 只在编辑态、且确有地形重画的这一趟抓取（此时缓冲里是地形与面板、还没画
    // HUD）。回读整屏很贵，所以按「尺寸 + 回合」判定是否真的需要重抓：编辑时游戏
    // 是暂停的，回合不变意味着地形不会变，一张底板够整段编辑用。
    const SDL_Renderer_Ptr &r = get_sdl_renderer();
    if( !r ) {
        return;
    }
    // 此刻渲染目标是 display_buffer，内容刚画完地形与面板、还没画 HUD
    // （上一趟的 HUD 已被地形覆盖）。目标是窗口时直接跳过。
    SDL_Texture *target = SDL_GetRenderTarget( r.get() );
    if( target == nullptr ) {
        return;
    }
    int w = 0;
    int h = 0;
    if( SDL_QueryTexture( target, nullptr, nullptr, &w, &h ) != 0 || w <= 0 || h <= 0 ) {
        return;
    }
    const int turn = to_turn<int>( calendar::turn );
    if( g_plate_ready && turn == g_plate_turn && g_plate != nullptr ) {
        int pw = 0;
        int ph = 0;
        if( SDL_QueryTexture( g_plate, nullptr, nullptr, &pw, &ph ) == 0 &&
            pw == w && ph == h ) {
            return;
        }
    }
    if( g_plate != nullptr ) {
        int pw = 0;
        int ph = 0;
        SDL_QueryTexture( g_plate, nullptr, nullptr, &pw, &ph );
        if( pw != w || ph != h ) {
            SDL_DestroyTexture( g_plate );
            g_plate = nullptr;
        }
    }
    if( g_plate == nullptr ) {
        g_plate = SDL_CreateTexture( r.get(), SDL_PIXELFORMAT_ARGB8888,
                                    SDL_TEXTUREACCESS_TARGET, w, h );
    }
    if( g_plate == nullptr ) {
        return;
    }
    SDL_Surface *surf = SDL_CreateRGBSurfaceWithFormat( 0, w, h, 32,
                       SDL_PIXELFORMAT_ARGB8888 );
    if( surf == nullptr ) {
        return;
    }
    if( SDL_RenderReadPixels( r.get(), nullptr, SDL_PIXELFORMAT_ARGB8888, surf->pixels,
                              surf->pitch ) == 0 &&
        SDL_UpdateTexture( g_plate, nullptr, surf->pixels, surf->pitch ) == 0 ) {
        SDL_SetTextureBlendMode( g_plate, SDL_BLENDMODE_NONE );
        g_plate_ready = true;
        g_plate_turn = turn;
    }
    SDL_FreeSurface( surf );
}

void hud_leave()
{
    save_layout();
    g_hud.reset();
    if( ui_shell::enabled() || g_sidebar_hidden ) {
        g_sidebar_hidden = false;
        apply_sidebar( false );
    }
    g_minimap_tex = nullptr;
    g_minimap_cache_w = -1;
    g_minimap_cache_h = -1;
    g_minimap_cache_turn = -1;
    g_log_rows.clear();
    g_log_cache_size = 0;
    g_log_cache_newest.clear();
    g_log_cache_time = true;
    g_log_cache_scale = 1.0f;
    g_log_cache_wrap = -1.0f;
    g_log_time_w = 0.0f;
    g_log_last_size = 0;
    g_log_pending = 0;
    g_log_scroll = 0.0f;
    g_log_follow = true;
    g_log_hovered = false;
    g_log_interactive = false;
    g_log_sb_drag = false;
    // 身体贴图随会话销毁：渲染器在回主菜单后可能已经重建，留到下一局就是野指针。
    // tried 标记必须跟着贴图一起清，否则下一局跳过重载，身体模块画成空块。
    const auto drop_body = []( hud_body_shape & sh ) {
        if( sh.base != nullptr ) {
            SDL_DestroyTexture( sh.base );
            sh.base = nullptr;
        }
        for( int i = 0; i < 6; i++ ) {
            if( sh.part[i] != nullptr ) {
                SDL_DestroyTexture( sh.part[i] );
                sh.part[i] = nullptr;
            }
            if( sh.edge[i] != nullptr ) {
                SDL_DestroyTexture( sh.edge[i] );
                sh.edge[i] = nullptr;
            }
        }
        sh.tried = false;
        sh.logged = false;
        sh.retry_at = 0;
    };
    drop_body( g_body_male );
    drop_body( g_body_female );
    if( g_minimap_ring_tex != nullptr ) {
        SDL_DestroyTexture( g_minimap_ring_tex );
        g_minimap_ring_tex = nullptr;
    }
    g_minimap_ring_tried = false;
    if( g_plate != nullptr ) {
        SDL_DestroyTexture( g_plate );
        g_plate = nullptr;
    }
    g_plate_ready = false;
    g_plate_turn = -1;
    g_drag_owner = nullptr;
    g_edit = false;
    g_game_started = false;
}



// ---- 世界层快捷栏（docs/58 §7.8）----
namespace
{
const int g_hotbar_slots = 10;

// 一个槽只绑一件物品及其用法（使用/投掷/吃/读/持握）。空槽按键与点击都不做事
// （玩家的快捷栏不预填）。世界动作已有自己的按键，不进快捷栏。
struct hotbar_bind {
    std::string item;
    std::string verb;
};

std::array<hotbar_bind, 10> g_hotbar;
bool g_hotbar_loaded = false;
std::string g_hotbar_pending_item;
std::string g_hotbar_pending_verb;
std::array<float, 4> g_hotbar_bar_rect = { { 0.0f, 0.0f, 0.0f, 0.0f } };
std::array<float, 4> g_hotbar_editor_rect = { { 0.0f, 0.0f, 0.0f, 0.0f } };

struct hotbar_verb_row {
    const char *id;
    const char *label;
};

const hotbar_verb_row g_hotbar_verbs[] = {
    { "activate", "使用" },
    { "throw", "投掷" },
    { "eat", "吃/喝" },
    { "read", "阅读" },
    { "wield", "持握" }
};
constexpr int g_hotbar_verbs_n =
    static_cast<int>( sizeof( g_hotbar_verbs ) / sizeof( g_hotbar_verbs[0] ) );

cata_path hotbar_config_path()
{
    return PATH_INFO::config_dir_path() / "hotbar.json";
}

void hotbar_load()
{
    if( g_hotbar_loaded ) {
        return;
    }
    g_hotbar_loaded = true;
    for( hotbar_bind &b : g_hotbar ) {
        b = hotbar_bind();
    }
    read_from_file_optional_json( hotbar_config_path(), []( const JsonValue & jv ) {
        if( !jv.test_array() ) {
            return;
        }
        int i = 0;
        for( const JsonValue row : jv.get_array() ) {
            if( i >= g_hotbar_slots ) {
                break;
            }
            if( row.test_object() ) {
                JsonObject jo = row.get_object();
                hotbar_bind b;
                b.item = jo.get_string( "item", "" );
                b.verb = jo.get_string( "verb", "activate" );
                if( b.verb.empty() ) {
                    b.verb = "activate";
                }
                g_hotbar[i] = b;
            }
            ++i;
        }
    } );
}

void hotbar_save()
{
    write_to_file( hotbar_config_path(), []( std::ostream & fout ) {
        JsonOut j( fout, true );
        j.start_array();
        for( const hotbar_bind &b : g_hotbar ) {
            j.start_object();
            if( !b.item.empty() ) {
                j.member( "item" );
                j.write( b.item );
                j.member( "verb" );
                j.write( b.verb.empty() ? std::string( "activate" ) : b.verb );
            }
            j.end_object();
        }
        j.end_array();
    }, _( "hotbar" ) );
}

bool hotbar_in_rect( float x, float y, const std::array<float, 4> &r )
{
    return r[2] > 0.0f && x >= r[0] && x <= r[0] + r[2] && y >= r[1] && y <= r[1] + r[3];
}

bool hotbar_hover_blocked()
{
    if( !g_hotbar_visible || !ui_shell::enabled() || ui_shell::shell_open() ) {
        return false;
    }
    const ImVec2 p = ImGui::GetIO().MousePos;
    if( hotbar_in_rect( p.x, p.y, g_hotbar_bar_rect ) ) {
        return true;
    }
    return g_hotbar_edit >= 0 && hotbar_in_rect( p.x, p.y, g_hotbar_editor_rect );
}
} // namespace

std::vector<hotbar_slot_info> hotbar_slots()
{
    hotbar_load();
    std::vector<hotbar_slot_info> out;
    for( const hotbar_bind &b : g_hotbar ) {
        hotbar_slot_info s;
        s.item = b.item;
        s.verb = b.verb;
        out.push_back( s );
    }
    return out;
}

bool hotbar_use( int slot )
{
    hotbar_load();
    if( slot < 0 || slot >= g_hotbar_slots ) {
        return false;
    }
    const hotbar_bind &b = g_hotbar[slot];
    if( !b.item.empty() ) {
        g_hotbar_pending_item = b.item;
        g_hotbar_pending_verb = b.verb.empty() ? std::string( "activate" ) : b.verb;
        return true;
    }
    return false;
}

bool take_hotbar_item( std::string &item, std::string &verb )
{
    if( g_hotbar_pending_item.empty() ) {
        return false;
    }
    item = g_hotbar_pending_item;
    verb = g_hotbar_pending_verb;
    g_hotbar_pending_item.clear();
    g_hotbar_pending_verb.clear();
    return true;
}

void hotbar_assign_item( int slot, const std::string &itype, const std::string &verb )
{
    hotbar_load();
    if( slot < 0 || slot >= g_hotbar_slots ) {
        return;
    }
    g_hotbar[slot].item = itype;
    g_hotbar[slot].verb = verb.empty() ? std::string( "activate" ) : verb;
    hotbar_save();
}

void hotbar_set_verb( int slot, const std::string &verb )
{
    hotbar_load();
    if( slot < 0 || slot >= g_hotbar_slots ) {
        return;
    }
    g_hotbar[slot].verb = verb.empty() ? std::string( "activate" ) : verb;
    hotbar_save();
}

void hotbar_clear( int slot )
{
    hotbar_load();
    if( slot < 0 || slot >= g_hotbar_slots ) {
        return;
    }
    g_hotbar[slot] = hotbar_bind();
    hotbar_save();
}

bool hotbar_owns_mouse()
{
    return hotbar_hover_blocked();
}

void hotbar_close_editor()
{
    g_hotbar_edit = -1;
}

namespace
{
void draw_hotbar()
{
    if( !g_hotbar_visible ) {
        g_hotbar_bar_rect = { { 0.0f, 0.0f, 0.0f, 0.0f } };
        g_hotbar_editor_rect = { { 0.0f, 0.0f, 0.0f, 0.0f } };
        g_hotbar_edit = -1;
        return;
    }
    hotbar_load();
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const float scale = std::clamp( g_hotbar_scale, 0.6f, 1.6f );
    const float cell = std::round( S0() * 2.1f * scale );
    const float gap = std::round( cell * 0.09f );
    const float bar_w = cell * 10.0f + gap * 9.0f;
    const float x0 = std::round( ( disp.x - bar_w ) * 0.5f );
    const float y0 = 4.0f;
    g_hotbar_bar_rect = { { x0, y0, bar_w, cell } };

    // ImGui 的点击在 HUD 帧里不可靠（实测 IsMouseClicked 从未为真），用 SDL 状态做上升沿。
    static bool prev_left = false;
    static bool prev_right = false;
    int mx = 0;
    int my = 0;
    const Uint32 btn = SDL_GetMouseState( &mx, &my );
    const bool left_down = ( btn & SDL_BUTTON_LMASK ) != 0;
    const bool right_down = ( btn & SDL_BUTTON_RMASK ) != 0;
    const bool left_edge = left_down && !prev_left;
    const bool right_edge = right_down && !prev_right;
    prev_left = left_down;
    prev_right = right_down;

    if( g_hotbar_edit >= 0 && left_edge &&
        !hotbar_in_rect( static_cast<float>( mx ), static_cast<float>( my ), g_hotbar_bar_rect ) &&
        !hotbar_in_rect( static_cast<float>( mx ), static_cast<float>( my ), g_hotbar_editor_rect ) ) {
        g_hotbar_edit = -1;
    }

    ImGui::SetNextWindowPos( ImVec2( x0, y0 ), ImGuiCond_Always );
    ImGui::SetNextWindowSize( ImVec2( bar_w, cell ), ImGuiCond_Always );
    ImGui::Begin( "##hotbar", nullptr,
                  ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                  ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                  ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                  ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBringToFrontOnFocus );
    ImDrawList *dl = ImGui::GetWindowDrawList();

    const float alpha = std::clamp( g_hotbar_alpha, 0.0f, 1.0f );
    const ImU32 bg_normal = ImGui::GetColorU32( ImVec4( 0.08f, 0.08f, 0.09f, alpha ) );
    const ImU32 bg_hover = ImGui::GetColorU32( ImVec4( 0.16f, 0.16f, 0.18f, std::min( 1.0f, alpha + 0.1f ) ) );
    const ImU32 edge_normal = ImGui::GetColorU32( ImVec4( 0.42f, 0.42f, 0.45f, 0.85f ) );
    const ImU32 edge_hover = ImGui::GetColorU32( ImVec4( 0.85f, 0.85f, 0.82f, 1.0f ) );
    avatar &you = get_avatar();
    const float icon_pad = std::max( 1.0f, std::round( cell * 0.04f ) );

    for( int i = 0; i < g_hotbar_slots; i++ ) {
        const ImVec2 mn( x0 + i * ( cell + gap ), y0 );
        const ImVec2 mxb( mn.x + cell, mn.y + cell );
        const bool hover = mx >= static_cast<int>( mn.x ) && mx <= static_cast<int>( mxb.x ) &&
                           my >= static_cast<int>( mn.y ) && my <= static_cast<int>( mxb.y );
        dl->AddRectFilled( mn, mxb, hover ? bg_hover : bg_normal, 4.0f );
        dl->AddRect( mn, mxb, hover ? edge_hover : edge_normal, 4.0f );
        const hotbar_bind &b = g_hotbar[i];
        if( !b.item.empty() ) {
            const itype_id type( b.item );
            const std::vector<item *> hit = you.cache_get_items_with( type );
            const std::string name = item::nname( type );
            if( !hit.empty() && hit.front() != nullptr ) {
                const item_icon_info info = item_icon_for( *hit.front(), name, false );
                draw_icon_graphic( info, ImVec2( mn.x + icon_pad, mn.y + icon_pad ),
                                   ImVec2( mxb.x - icon_pad, mxb.y - icon_pad ) );
            } else {
                std::string short_name = utf8_truncate( name, 2 );
                const ImVec2 ts = ImGui::CalcTextSize( short_name.c_str() );
                dl->AddText( ImVec2( mn.x + ( cell - ts.x ) * 0.5f, mn.y + ( cell - ts.y ) * 0.5f - 2.0f ),
                             IM_COL32( 225, 225, 225, 210 ), short_name.c_str() );
            }
        } else {
            dl->AddText( ImVec2( mn.x + cell * 0.5f - 2.0f, mn.y + cell * 0.5f - S0() * 0.55f ),
                         ImGui::GetColorU32( ImVec4( 0.55f, 0.55f, 0.55f, 0.55f ) ), "-" );
        }
        const std::string num = i == 9 ? std::string( "0" ) : std::to_string( i + 1 );
        dl->AddText( ImVec2( mn.x + 3.0f, mxb.y - S0() * 0.95f ),
                     ImGui::GetColorU32( ImVec4( 0.85f, 0.85f, 0.85f, 0.9f ) ), num.c_str() );
        if( hover && left_edge ) {
            hotbar_use( i );
            g_hotbar_edit = -1;
        }
        if( hover && right_edge ) {
            g_hotbar_edit = g_hotbar_edit == i ? -1 : i;
        }
    }
    ImGui::End();

    if( g_hotbar_edit < 0 ) {
        g_hotbar_editor_rect = { { 0.0f, 0.0f, 0.0f, 0.0f } };
        return;
    }

    // 右键菜单：物品槽的“怎么用”（使用/投掷/吃/读/持握）和清空。
    // 物品本身在背包页绑定（右键物品 → 快捷栏 1–0）。
    const int slot = g_hotbar_edit;
    const hotbar_bind &bind = g_hotbar[slot];
    const bool has_item = !bind.item.empty();
    const float row_h = std::round( S0() * 1.35f );
    const int rows = 1 + 1 + g_hotbar_verbs_n + 1;
    const float ex = std::min( x0 + slot * ( cell + gap ), disp.x - 230.0f );
    const float ey = y0 + cell + 4.0f;
    const float ew = 226.0f;
    const float eh = row_h * rows + 10.0f;
    g_hotbar_editor_rect = { { ex, ey, ew, eh } };
    ImGui::SetNextWindowPos( ImVec2( ex, ey ), ImGuiCond_Always );
    ImGui::SetNextWindowSize( ImVec2( ew, eh ), ImGuiCond_Always );
    ImGui::Begin( "##hotbar_edit", nullptr,
                  ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                  ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                  ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs |
                  ImGuiWindowFlags_NoBringToFrontOnFocus );
    ImDrawList *edl = ImGui::GetWindowDrawList();
    edl->AddRectFilled( ImVec2( ex, ey ), ImVec2( ex + ew, ey + eh ),
                        ImGui::GetColorU32( ImVec4( 0.06f, 0.06f, 0.07f, 0.96f ) ), 4.0f );
    edl->AddRect( ImVec2( ex, ey ), ImVec2( ex + ew, ey + eh ), edge_normal, 4.0f );

    int row = 0;
    const auto row_rect = [&]( int idx, ImVec2 &mn, ImVec2 &mxb ) {
        mn = ImVec2( ex + 5.0f, ey + 5.0f + idx * row_h );
        mxb = ImVec2( ex + ew - 5.0f, mn.y + row_h );
    };
    const auto row_clicked = [&]( const ImVec2 & mn, const ImVec2 & mxb ) {
        return mx >= static_cast<int>( mn.x ) && mx <= static_cast<int>( mxb.x ) &&
               my >= static_cast<int>( mn.y ) && my <= static_cast<int>( mxb.y );
    };
    const auto draw_row = [&]( const char *text, ImU32 color, bool clickable,
                               const std::function<void()> &on_click ) {
        ImVec2 mn;
        ImVec2 mxb;
        row_rect( row, mn, mxb );
        const bool hover = clickable && row_clicked( mn, mxb );
        if( hover ) {
            edl->AddRectFilled( mn, mxb, ImGui::GetColorU32( ImVec4( 0.20f, 0.20f, 0.23f, 0.95f ) ) );
        }
        edl->AddText( ImVec2( mn.x + 4.0f, mn.y + 1.0f ), color, text );
        if( hover && left_edge && on_click ) {
            on_click();
        }
        ++row;
    };
    const auto header_row = [&]( const char *text ) {
        ImVec2 mn;
        ImVec2 mxb;
        row_rect( row, mn, mxb );
        edl->AddText( ImVec2( mn.x + 2.0f, mn.y + 2.0f ),
                      ImGui::GetColorU32( ImVec4( 0.62f, 0.62f, 0.58f, 1.0f ) ), text );
        ++row;
    };
    const ImU32 dim = ImGui::GetColorU32( ImVec4( 0.58f, 0.58f, 0.58f, 1.0f ) );
    const ImU32 bright = ImGui::GetColorU32( ImVec4( 0.92f, 0.92f, 0.90f, 1.0f ) );

    {
        ImVec2 mn;
        ImVec2 mxb;
        row_rect( row, mn, mxb );
        const std::string num = slot == 9 ? std::string( "0" ) : std::to_string( slot + 1 );
        const std::string hint = string_format( t( "Bind items from the inventory item menu (Hotbar %s)." ),
                                                num.c_str() );
        edl->AddText( ImVec2( mn.x + 2.0f, mn.y + 2.0f ), dim, hint.c_str() );
        ++row;
    }
    header_row( t( "Verb" ) );
    for( int v = 0; v < g_hotbar_verbs_n; v++ ) {
        const hotbar_verb_row &verb = g_hotbar_verbs[v];
        const bool selected = has_item && bind.verb == verb.id;
        const std::string label = std::string( selected ? "> " : "  " ) + t( verb.label );
        draw_row( label.c_str(), has_item ? ( selected ? bright : dim ) : dim, has_item,
        [&, v]() {
            hotbar_set_verb( slot, g_hotbar_verbs[v].id );
            g_hotbar_edit = -1;
        } );
    }
    draw_row( t( "Clear" ), ImGui::GetColorU32( ImVec4( 0.85f, 0.62f, 0.60f, 1.0f ) ), true, [&]() {
        hotbar_clear( slot );
        g_hotbar_edit = -1;
    } );
    ImGui::End();
    if( right_edge && !hotbar_in_rect( static_cast<float>( mx ), static_cast<float>( my ),
                                       g_hotbar_editor_rect ) &&
        !hotbar_in_rect( static_cast<float>( mx ), static_cast<float>( my ), g_hotbar_bar_rect ) ) {
        g_hotbar_edit = -1;
    }
}
} // namespace

bool hud_wants_mouse()
{
    return g_edit || ui_shell::shot_settings() || hotbar_owns_mouse();
}


bool hud_request_shot_redraw()
{
    if( !ui_shell::enabled() || !ui_shell::shot_page().has_value() ) {
        return false;
    }
    if( ImGui::GetCurrentContext() == nullptr || ui_manager::imgui_frame_active() ) {
        return false;
    }
    // 15 ms 节拍：输入循环本身只有 8 次/秒，靠这个把射击页拉到 60 Hz。
    static uint32_t last = 0;
    const uint32_t now = SDL_GetTicks();
    if( now - last < 15 ) {
        return false;
    }
    last = now;
    // （实测：标它没用）。tooltip 那条路能刷新，是因为它标脏的是主 adaptor。
    // The HUD adaptor itself is not in redraw_invalidated()'s set; the main adaptor is.
    if( g ) {
        g->invalidate_main_ui_adaptor();
    }
    return true;
}

bool hud_request_tooltip_redraw()
{
    if( !ui_shell::enabled() || !ui_shell::hover_tile() || !g ) {
        return false;
    }
    if( ImGui::GetCurrentContext() == nullptr || ui_manager::imgui_frame_active() ) {
        return false;
    }
    static bool last_lens = false;
    const bool lens = ImGui::IsKeyDown( ImGuiKey_Tab );
    if( lens != last_lens ) {
        last_lens = lens;
        g->invalidate_main_ui_adaptor();
        return true;
    }
    // 光标停住后补一趟整屏重绘：连续移动时 touch_hover_live() 只在
    // handle_mouseview() 入口调用，300ms 租约会在移动途中过期；停下后若只等
    // 回合超时再重绘，浮层要等约半秒才出现（Tab 因为直接触发重绘所以不延迟）。
    // 这里在指针静止一小段时间后刷新租约并申请一次重绘；每次停住只申请一次，
    // 浮层已经显示或指针还在动时都不申请。
    if( g_edit || ui_shell::shot_page().has_value() || !ui_shell::hover_waiting() ) {
        return false;
    }
    static int last_x = 0;
    static int last_y = 0;
    static uint32_t last_move = 0;
    static bool requested = false;
    int mx = 0;
    int my = 0;
    const Uint32 buttons = SDL_GetMouseState( &mx, &my );
    const uint32_t now = SDL_GetTicks();
    if( mx != last_x || my != last_y ) {
        last_x = mx;
        last_y = my;
        last_move = now;
        requested = false;
        return false;
    }
    if( ( buttons & SDL_BUTTON_LMASK ) != 0 || ui_shell::hover_blocked() ) {
        requested = false;
        return false;
    }
    if( ui_shell::tooltip_visible() ) {
        requested = false;
        return false;
    }
    constexpr uint32_t stop_debounce_ms = 40;
    if( requested || now - last_move < stop_debounce_ms ) {
        return false;
    }
    requested = true;
    ui_shell::touch_hover_live();
    g->invalidate_main_ui_adaptor();
    return true;
}

void touch_hover_live()
{
    g_hover_live_tick = SDL_GetTicks();
}

bool hover_live()
{
    if( g_hover_live_tick == 0 ) {
        return false;
    }
    return SDL_GetTicks() - g_hover_live_tick <= hover_live_lease_ms;
}

bool hover_blocked()
{
    return g_hover_blocked;
}

bool tooltip_visible()
{
    return g_tooltip_rect_valid;
}

bool hud_request_edit_redraw()
{
    // 编辑态的重绘节奏被输入循环的 125 ms 超时卡住（handle_action.cpp:335），
    // 只有约 8 次/秒，拖动看起来一顿一顿。由 sdltiles 的空转循环以 60 Hz 调用
    // 这里自驱：只作废 HUD 适配器，不重画地形。
    //
    // 这里**不做「指针没动就不画」的省电判断**：ImGui 的按钮是在「看见松开」的那
    // 一帧才触发的，而松开的瞬间 MouseDown 已经是假。按旧条件（moved || 按下）
    // 就不再出帧，这一次点击整个丢掉；指针恰好又动一下才补上帧，于是表现为
    // 「勾选框要点好几次」。编辑态本来就是临时状态，60 Hz 全速重绘的代价
    // （实测 1.7 ms/帧）远小于点不上的体验损失。
    if( !g_edit || !g_plate || !g_hud ) {
        return false;
    }
    // 关键守卫：redraw_invalidated() 只在没有已开始的帧时才 new_frame()，但它
    // 无论如何都会 end_frame()。若我们从「已经处在某次重绘内部」的 CheckMessages
    // 里再调一次，内层会把外层的帧提前结束，外层随后的 Begin 就撞上
    // `g.WithinFrameScope`（imgui.cpp:7039）与 FrameCountEnded 断言。
    // 调试弹窗（debugmsg）就会让 CheckMessages 跑在重绘内部。
    if( ui_manager::imgui_frame_active() ) {
        return false;
    }
    g_hud->invalidate_ui();
    return true;
}

bool hud_sidebar_hidden()
{
    // 现代 UI 打开期间原版侧栏一律不画；总开关关闭时必须原样回来，
    // 否则"关了壳"仍有新 UI 残留（docs/34 §5.4）。
    return ui_shell::enabled();
}

} // namespace ui_shell

#endif // TILES

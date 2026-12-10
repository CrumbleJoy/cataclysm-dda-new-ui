#if defined( TILES )

#include "ui_shell.h"
#include "fault.h"      // 部件故障名/描述（原版概览在消息栏打印的那两条）

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <limits>
#include <list>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "activity_actor_definitions.h"
#include "addiction.h"
#include "avatar.h"
#include "bionics.h"
#include "avatar_action.h"
#include "bodygraph.h"
#include "calendar.h"
#include "cata_imgui.h"
#include "cata_tiles.h"
#include "cata_utility.h"
#include "character.h"
#include "mutation.h"
#include "overmapbuffer.h"
#include "construction.h"
#include "crafting.h"
#include "character_attire.h"
#include "creature_tracker.h"
#include "localized_comparator.h"
#include "catacharset.h"
#include "color.h"
#include "coordinates.h"
#include "debug.h"
#include "enums.h"
#include "flag.h"
#include "game.h"
#include "game_inventory.h"
#include "iuse_actor.h"
#include "effect.h"
#include "requirements.h"
#include "imgui/imgui.h"
#include "imgui/imgui_internal.h"
#include "input.h"
#include "input_context.h"
#include "inventory.h"
#include "item.h"
#include "item_category.h"
#include "item_location.h"
#include "iteminfo_query.h"
#include "damage.h"
#include "vitamin.h"
#include "item_pocket.h"
#include "itype.h"
#include "json.h"
#include "map.h"
#include "map_selector.h"
#include "messages.h"
#include "npc.h"
#include "output.h"
#include "filesystem.h"
#include "path_info.h"
#include "pickup.h"
#include "ret_val.h"
#include "sdltiles.h"
#include "sdl_wrappers.h"
#include "translations.h"
#include "ui_hub.h"
#include "ui_shell_markup.h"
#include "ui_manager.h"
#include "ui_shell_icon.h"
#include "uistate.h"
#include "units.h"
#include "units_utility.h"
#include "uilist.h"
#include "vehicle.h"
#include "vehicle_selector.h"
#include "vpart_position.h"
#include "veh_interact.h"
#include "veh_utils.h"
#include "veh_type.h"

namespace ui_shell
{

namespace
{

bool g_shell_open = false;

// 原版 vehicle_display.cpp:27 是同一口径的 file-local 常量：vpart_info::location 为
// "structure" 的是结构件（车架），左栏分类括号要靠它区分车架/装甲/其它。
const std::string part_location_structure( "structure" );

// Vehicle context page state.  The page is opened from game::exam_vehicle(),
// lives only while open_shell() owns the screen, and is read-only in P0.
vehicle *g_vehicle = nullptr;
point_rel_ms g_vehicle_c = point_rel_ms::zero;
point_rel_ms g_vehicle_mount = point_rel_ms::zero;
vehicle_part *g_vehicle_sel = nullptr;
// 右列两层显示：true=已明确选中某个部件（只显示该件描述）；false=格层（显示该格
// 全部部件的描述，与原版 display_details 口径一致）。点网格格时回落到格层。
bool g_vehicle_part_focused = false;
// 0 = 概览，1 = 安装候选，2 = 任务候选（g_vehicle_task；拆除也走这里：
// 点右列「移除」先进候选视角看需求，确认才派发活动，不再一按就开工）。
int g_vehicle_mode = 0;
const vpart_info *g_vehicle_install_info = nullptr;
// Install tab/filter are page-local state; cleared when a vehicle page opens.
std::string g_vehicle_install_cat;
std::string g_vehicle_install_filter;
bool g_vehicle_only_installable = false;
bool g_vehicle_kb_scroll = false;
// The install list and the selected part's requirements are expensive: every
// candidate asks the crafting inventory whether its requirements are met, and
// the requirements themselves build a folded tool/component list.  They only
// change when the page opens (the game is paused while it owns input), so
// cache them instead of rebuilding every frame.
struct vehicle_install_entry {
    const vpart_info *vpi = nullptr;
    bool installable = false;
    bool mountable = false;
};
std::vector<vehicle_install_entry> g_vehicle_install_cache;
bool g_vehicle_install_cache_valid = false;
const vpart_info *g_vehicle_check_vpi = nullptr;
veh_interact::install_check_result g_vehicle_check;
bool g_vehicle_check_valid = false;
// 拆除视角的需求文本同样昂贵（要查工具/技能/可得物品），按部件缓存。
vehicle_part *g_vehicle_remove_check_part = nullptr;
veh_interact::remove_check_result g_vehicle_remove_check;
bool g_vehicle_remove_check_valid = false;
// 修理视角同理：需求 = 材料/技能/工具（可修件 × repairable_levels，破损件走安装需求）。
vehicle_part *g_vehicle_repair_check_part = nullptr;
veh_interact::repair_check_result g_vehicle_repair_check;
bool g_vehicle_repair_check_valid = false;
bool g_vehicle_leave = false;
char g_vehicle_rename_buf[128] = "";
char g_vehicle_label_buf[128] = "";
// 重命名/标签都是"点铅笔后就地展开"的一次性编辑态，不再常驻输入框。
bool g_vehicle_rename_editing = false;
bool g_vehicle_rename_focus = false;
vehicle_part *g_vehicle_label_edit_for = nullptr;  // 正在编辑标签的部件
bool g_vehicle_label_focus = false;
std::string g_vehicle_error;
int g_vehicle_focus = 0; // 0 = left, 1 = middle, 2 = right

// 任务态（中列第三形态）。原版把 repair/remove/mend/refill/siphon/assign_crew
// 都做成"进入过滤后的候选列表→高亮→确认"的子循环；这里把它落成页面内一个
// 不阻塞的状态：g_vehicle_mode=2 时中列渲染 g_vehicle_task 对应的候选集，
// 用 g_vehicle_task_sel 记录当前高亮的部件指针。
enum class veh_task {
    none,
    install,    // 安装视角（模式 1）：只为前置门槛复用同一套判定，候选列表另走 g_vehicle_mode
    repair,     // 损坏件，确认→ repair_activity 活动，关页
    remove,     // 本格可拆件，确认→ remove_activity 活动，关页
    mend,       // 有故障件，确认→ 关壳后 mend_item（原生菜单）
    refill,     // 可加油件，确认→ 关壳后 inv_map_splice 选物品→'f' 活动
    siphon,     // 液体油箱，确认→ 关壳后 liquid_handler
    crew,       // 座位，确认→ 关壳后 uilist
    shape,      // 变形（底栏按钮）：只用于前置门槛（原版 CAN'T while driving，静默）
    unload,     // 卸下燃料仓（底栏按钮）：同上，只为门槛用
};
veh_task g_vehicle_task = veh_task::none;
vehicle_part *g_vehicle_task_sel = nullptr;
// 左栏点了某件、但当前帧中列的候选集还没算出来：先记在这里，由中列算完候选后消费。
// （直接在中列写 g_vehicle_task_sel 会被"选中项不在候选集就换首项"那段覆盖掉。）
vehicle_part *g_vehicle_task_sync = nullptr;

// 关壳后要跑的原生子模态（阻塞 UI）。页面不能在自己的一帧里开 uilist /
// inv_map_splice / liquid_handler，会叠在 ImGui 面板下且抢不到鼠标；按
// construct/faction 的既有做法：关壳→uistate.open_menu 里跑→按需重开载具页。
enum class veh_pending {
    none,
    mend,
    refill,
    siphon,
    crew,
    unload,
    shape,
};
veh_pending g_vehicle_pending = veh_pending::none;
int g_vehicle_pending_part = -1;  // vehicle_part index；unload 不用
// 两段式确认：原版在派发安装/拆除/修理前会 query_yn 两种情况——车不属于玩家
// （handle_potential_theft 会问），以及"装/拆/修旋翼件会让车不再可飞"。页内开不了
// 原生框，于是第一次点"确认"只把警告挂起，点"继续"才派发；派发前补做原版副作用
// （登记偷窃状态 / set_flyable(false)）。
struct veh_confirm_warn {
    bool active = false;
    veh_task task = veh_task::none;
    int part_idx = -1;
    const vpart_info *vpi = nullptr;   // 安装用
    bool theft = false;
    bool flyable = false;
    bool unfoldable = false;
    std::string text;                  // 已着色的警告正文
};
veh_confirm_warn g_vehicle_confirm_warn;
// 关壳后重开载具页需要的锚点：车的绝对坐标 + 打开时的相对光标。
tripoint_abs_ms g_vehicle_abs = tripoint_abs_ms::zero;

// 底栏“损坏最重/需要修理”：原版 display_stats 每次重绘调用
// veh_utils::most_repairable_part，该函数对每件逐个构建修理需求并扫材料
// （veh_utils.cpp:64-99）。ImGui 页面每帧重绘，照抄会把这套每帧跑一遍，
// 因此按 0.2s 缓存；页面重开时清空，缓存值存部件下标以免拆件后指针悬空。
static const vehicle *g_vehicle_repair_cache_veh = nullptr;
static int g_vehicle_repair_cache_idx = -1;
static double g_vehicle_repair_cache_time = -1.0;

// UI shell text uses a private gettext context so these msgids never collide
// with the main game catalog; the English msgid is also the fallback string.
const char *ui_txt( const char *msgid )
{
    return pgettext( "ui_shell", msgid );
}

constexpr ImU32 kText          = IM_COL32( 230, 230, 230, 255 );
constexpr ImU32 kTextSecondary = IM_COL32( 205, 205, 205, 255 );
constexpr ImU32 kTextDisabled  = IM_COL32( 140, 140, 140, 255 );

void text_primary( const char *fmt, ... )
{
    va_list args;
    va_start( args, fmt );
    ImGui::TextColoredV( ImGui::ColorConvertU32ToFloat4( kText ), fmt, args );
    va_end( args );
}

void text_meta( const char *fmt, ... )
{
    va_list args;
    va_start( args, fmt );
    ImGui::TextColoredV( ImGui::ColorConvertU32ToFloat4( kTextSecondary ), fmt, args );
    va_end( args );
}

void text_disabled( const char *fmt, ... )
{
    va_list args;
    va_start( args, fmt );
    ImGui::TextColoredV( ImGui::ColorConvertU32ToFloat4( kTextDisabled ), fmt, args );
    va_end( args );
}

const flag_id flag_hidden_cloth( "HIDDEN" );

// Right-click action ids come from game::inventory_item_actions(); labels stay
// here so the engine helper does not depend on the UI translation context.
const char *item_action_label( const std::string &id )
{
    if( id == "activate" ) { return ui_txt( "Activate" ); }
    if( id == "read" ) { return ui_txt( "Read" ); }
    if( id == "eat" ) { return ui_txt( "Eat / consume" ); }
    if( id == "wear" ) { return ui_txt( "Wear" ); }
    if( id == "wield" ) { return ui_txt( "Wield" ); }
    if( id == "unwield" ) { return ui_txt( "Unwield" ); }
    if( id == "throw" ) { return ui_txt( "Throw" ); }
    if( id == "change_side" ) { return ui_txt( "Change side" ); }
    if( id == "take_off" ) { return ui_txt( "Take off" ); }
    if( id == "drop" ) { return ui_txt( "Drop" ); }
    if( id == "unload" ) { return ui_txt( "Unload" ); }
    if( id == "reload" ) { return ui_txt( "Reload" ); }
    if( id == "mend" ) { return ui_txt( "Mend" ); }
    if( id == "disassemble" ) { return ui_txt( "Disassemble" ); }
    if( id == "insert" ) { return ui_txt( "Insert items" ); }
    if( id == "open" ) { return ui_txt( "Open" ); }
    if( id == "pocket_settings" ) { return ui_txt( "Pocket settings" ); }
    if( id == "favorite" ) { return ui_txt( "Favorite" ); }
    if( id == "unfavorite" ) { return ui_txt( "Unfavorite" ); }
    if( id == "view_recipe" ) { return ui_txt( "View recipe" ); }
    if( id == "hide_contents" ) { return ui_txt( "Hide contents" ); }
    if( id == "show_contents" ) { return ui_txt( "Show contents" ); }
    if( id == "reassign" ) { return ui_txt( "Reassign letter" ); }
    if( id == "auto_pickup_add" ) { return ui_txt( "Add to auto pickup" ); }
    if( id == "auto_pickup_remove" ) { return ui_txt( "Remove from auto pickup" ); }
    return nullptr;
}

// Visual grouping only: consecutive entries in the same group stay together.
int item_action_group( const std::string &id )
{
    if( id == "activate" || id == "read" || id == "eat" ) { return 0; }
    if( id == "wear" || id == "wield" || id == "unwield" || id == "throw" ) { return 1; }
    if( id == "change_side" || id == "take_off" || id == "drop" ) { return 2; }
    if( id == "unload" || id == "reload" ) { return 3; }
    if( id == "mend" || id == "disassemble" ) { return 4; }
    if( id == "insert" || id == "open" || id == "pocket_settings" ) { return 5; }
    if( id == "favorite" || id == "unfavorite" || id == "view_recipe" ) { return 6; }
    if( id == "hide_contents" || id == "show_contents" ) { return 7; }
    return 8;
}

// Actions whose original implementation opens a uilist or targeting loop. They
// cannot run while the ImGui panel owns the screen: queue them and let the shell
// close first, otherwise the old screen would be drawn underneath the panel.
bool item_action_is_modal( const std::string &id )
{
    return id == "activate" || id == "read" || id == "eat" || id == "throw" ||
           id == "reload" || id == "part_reload" || id == "mend" ||
           id == "disassemble" || id == "insert" || id == "open" ||
           id == "pocket_settings" || id == "view_recipe" || id == "reassign" ||
           id == "unwield";
}

// The original activate path falls back to item_action_menu when the item has
// several uses. Only the single-use branches can run while the shell stays open.
bool item_activates_in_place( const item_location &loc )
{
    if( !loc || !loc.get_item() ) {
        return false;
    }
    const item &it = *loc.get_item();
    // Healing items open the native body-part picker even when there is nothing
    // to treat; that screen owns the UI and must run after the shell closes.
    if( it.type->can_use( "heal" ) ) {
        return false;
    }
    const bool recursive = it.item_has_uses_recursive( true );
    return ( it.type->has_use() && !recursive ) ||
           ( !it.item_has_uses_recursive() && it.has_relic_activation() );
}

// Window rect set by dragging or resizing; the global default applies while unset.
cataimgui::bounds g_manual_bounds = { -1.f, -1.f, -1.f, -1.f };
bool g_manual_bounds_valid = false;

// Column ratios are per-save too; the splitter drags update these.
float g_col1_ratio = 0.20f;
float g_col2_ratio = 0.46f;
// Row index of the icon being dragged; -1 when idle.
int g_icon_drag_src = -1;
// Height of the reserved player-image box at the top of the equipment column.
// -1 = not set yet, use the default share of the column. Kept for the session:
// tilesets differ in character proportions, so the player drags it to fit.
// Player image frame height in font-size units; -1 = default. Pixels are derived
// at draw time so the saved value survives content-scale and resolution changes.
float g_avatar_h_units = -1.0f;
// Current content scale, applied explicitly to every child pane: child windows
// do not reliably inherit the parent window font scale.
float g_content_scale = 1.0f;

// The SDL2 ImGui backend's cursor updater is disabled in this codebase, so a
// widget's requested cursor never reaches SDL. Apply it here; this is what gives
// the splitters their Windows resize-arrow hint and inputs their I-beam.
SDL_Cursor *g_cursor_arrow = nullptr;
SDL_Cursor *g_cursor_resize_ew = nullptr;
SDL_Cursor *g_cursor_resize_ns = nullptr;
SDL_Cursor *g_cursor_resize_nwse = nullptr;
SDL_Cursor *g_cursor_resize_nesw = nullptr;
SDL_Cursor *g_cursor_resize_all = nullptr;
SDL_Cursor *g_cursor_text = nullptr;
SDL_Cursor *g_cursor_hand = nullptr;
SDL_Cursor *g_cursor_applied = nullptr;

void apply_shell_mouse_cursor( ImGuiMouseCursor requested )
{
    if( g_cursor_arrow == nullptr ) {
        g_cursor_arrow = SDL_CreateSystemCursor( SDL_SYSTEM_CURSOR_ARROW );
        g_cursor_resize_ew = SDL_CreateSystemCursor( SDL_SYSTEM_CURSOR_SIZEWE );
        g_cursor_resize_ns = SDL_CreateSystemCursor( SDL_SYSTEM_CURSOR_SIZENS );
        g_cursor_resize_nwse = SDL_CreateSystemCursor( SDL_SYSTEM_CURSOR_SIZENWSE );
        g_cursor_resize_nesw = SDL_CreateSystemCursor( SDL_SYSTEM_CURSOR_SIZENESW );
        g_cursor_resize_all = SDL_CreateSystemCursor( SDL_SYSTEM_CURSOR_SIZEALL );
        g_cursor_text = SDL_CreateSystemCursor( SDL_SYSTEM_CURSOR_IBEAM );
        g_cursor_hand = SDL_CreateSystemCursor( SDL_SYSTEM_CURSOR_HAND );
    }
    SDL_Cursor *wanted = g_cursor_arrow;
    switch( requested ) {
        case ImGuiMouseCursor_ResizeEW:
            wanted = g_cursor_resize_ew;
            break;
        case ImGuiMouseCursor_ResizeNS:
            wanted = g_cursor_resize_ns;
            break;
        case ImGuiMouseCursor_ResizeNWSE:
            wanted = g_cursor_resize_nwse;
            break;
        case ImGuiMouseCursor_ResizeNESW:
            wanted = g_cursor_resize_nesw;
            break;
        case ImGuiMouseCursor_ResizeAll:
            wanted = g_cursor_resize_all;
            break;
        case ImGuiMouseCursor_TextInput:
            wanted = g_cursor_text;
            break;
        case ImGuiMouseCursor_Hand:
            wanted = g_cursor_hand;
            break;
        default:
            break;
    }
    if( wanted != nullptr && wanted != g_cursor_applied ) {
        SDL_SetCursor( wanted );
        g_cursor_applied = wanted;
    }
}


// ImGui draws into the persistent SDL target, so the clean game frame is
// captured once and blitted back every frame.
SDL_Texture_Ptr g_bg_tex;
int g_bg_tex_w = 0;
int g_bg_tex_h = 0;
bool g_bg_capture_pending = true;

void clear_bg_snapshot()
{
    g_bg_tex.reset();
    g_bg_tex_w = 0;
    g_bg_tex_h = 0;
}

// Must run after the curses frame is drawn and before the ImGui frame.
void capture_bg_snapshot()
{
    if( g_bg_tex ) {
        return;
    }
    const SDL_Renderer_Ptr &renderer = get_sdl_renderer();
    if( !renderer ) {
        return;
    }
    int w = 0;
    int h = 0;
    if( SDL_GetRendererOutputSize( renderer.get(), &w, &h ) != 0 || w <= 0 || h <= 0 ) {
        DebugLog( D_INFO, D_GAME ) << "ui_shell: background snapshot: output size failed";
        return;
    }
    std::vector<Uint32> pixels( static_cast<size_t>( w ) * static_cast<size_t>( h ) );
    if( SDL_RenderReadPixels( renderer.get(), nullptr, SDL_PIXELFORMAT_ARGB8888,
                              pixels.data(), w * 4 ) != 0 ) {
        DebugLog( D_INFO, D_GAME ) << "ui_shell: background snapshot: read pixels failed: "
                                   << SDL_GetError();
        return;
    }
    g_bg_tex = CreateTexture( renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h );
    if( !g_bg_tex ) {
        return;
    }
    SDL_UpdateTexture( g_bg_tex.get(), nullptr, pixels.data(), w * 4 );
    SetTextureBlendMode( g_bg_tex, SDL_BLENDMODE_NONE );
    g_bg_tex_w = w;
    g_bg_tex_h = h;
    DebugLog( D_INFO, D_GAME ) << "ui_shell: background snapshot " << w << "x" << h;
}

// The avatar frame is a character-only render, not a crop of the map snapshot:
// a crop would carry terrain/other creatures and the local light with it.
SDL_Texture_Ptr g_player_tex;
int g_player_tex_w = 0;
int g_player_tex_h = 0;
bool g_player_tex_dirty = true;
// Non-transparent part of the render, so the visible sprite (not its padding)
// is what gets scaled and centred.
int g_player_crop_x = 0;
int g_player_crop_y = 0;
int g_player_crop_w = 0;
int g_player_crop_h = 0;
// Centre of the player image inside its frame, as a 0..1 fraction. Moved by
// dragging the image; persisted per save in uistate.
float g_avatar_x_frac = 0.5f;
float g_avatar_y_frac = 0.5f;

void clear_player_texture()
{
    g_player_tex.reset();
    g_player_tex_w = 0;
    g_player_tex_h = 0;
    g_player_crop_x = 0;
    g_player_crop_y = 0;
    g_player_crop_w = 0;
    g_player_crop_h = 0;
    g_player_tex_dirty = true;
}

void ensure_player_texture()
{
    if( g_player_tex && !g_player_tex_dirty ) {
        return;
    }
    if( !tilecontext || !tilecontext->is_valid() ) {
        return;
    }
    const SDL_Renderer_Ptr &renderer = get_sdl_renderer();
    if( !renderer ) {
        return;
    }
    const int tw = std::max( 1, tilecontext->get_tile_width() );
    const int th = std::max( 1, tilecontext->get_tile_height() );
    const int w = tw * 2;
    const int h = th * 3;
    SDL_Texture_Ptr tex = CreateTexture( renderer, SDL_PIXELFORMAT_ARGB8888,
                                         SDL_TEXTUREACCESS_TARGET, w, h );
    if( !tex ) {
        return;
    }
    SetTextureBlendMode( tex, SDL_BLENDMODE_BLEND );
    tilecontext->render_player_image( tex.get(), w, h );

    // The texture canvas is larger than the character (and the character can
    // sit off-centre inside it). Read it back once and keep only the opaque
    // bounds; that makes "centre" mean the visible sprite, across tilesets.
    g_player_crop_x = 0;
    g_player_crop_y = 0;
    g_player_crop_w = w;
    g_player_crop_h = h;
    SDL_Texture *const old_target = SDL_GetRenderTarget( renderer.get() );
    if( SDL_SetRenderTarget( renderer.get(), tex.get() ) == 0 ) {
        std::vector<Uint32> pixels( static_cast<size_t>( w ) * static_cast<size_t>( h ) );
        if( SDL_RenderReadPixels( renderer.get(), nullptr, SDL_PIXELFORMAT_ARGB8888,
                                  pixels.data(), w * 4 ) == 0 ) {
            int min_x = w;
            int min_y = h;
            int max_x = -1;
            int max_y = -1;
            for( int y = 0; y < h; ++y ) {
                for( int x = 0; x < w; ++x ) {
                    if( ( pixels[static_cast<size_t>( y ) * w + x] >> 24 ) == 0 ) {
                        continue;
                    }
                    min_x = std::min( min_x, x );
                    min_y = std::min( min_y, y );
                    max_x = std::max( max_x, x );
                    max_y = std::max( max_y, y );
                }
            }
            if( max_x >= min_x && max_y >= min_y ) {
                g_player_crop_x = min_x;
                g_player_crop_y = min_y;
                g_player_crop_w = max_x - min_x + 1;
                g_player_crop_h = max_y - min_y + 1;
            }
        }
        SDL_SetRenderTarget( renderer.get(), old_target );
    }

    g_player_tex = std::move( tex );
    g_player_tex_w = w;
    g_player_tex_h = h;
    g_player_tex_dirty = false;
    DebugLog( D_INFO, D_GAME ) << "ui_shell: player image " << w << "x" << h
                               << " crop " << g_player_crop_w << "x" << g_player_crop_h;
}

// Load the per-save rect chosen by the player; 0/0 fields mean "use default".
void load_manual_bounds()
{
    const bool valid = uistate.inv_shell_window_valid &&
                       uistate.inv_shell_window_w > 0 && uistate.inv_shell_window_h > 0;
    g_manual_bounds_valid = valid;
    if( valid ) {
        g_manual_bounds = { static_cast<float>( uistate.inv_shell_window_x ),
                            static_cast<float>( uistate.inv_shell_window_y ),
                            static_cast<float>( uistate.inv_shell_window_w ),
                            static_cast<float>( uistate.inv_shell_window_h ) };
    }
}

void remember_manual_bounds( const cataimgui::bounds &b )
{
    g_manual_bounds_valid = true;
    uistate.inv_shell_window_valid = true;
    uistate.inv_shell_window_x = static_cast<int>( std::lround( b.x ) );
    uistate.inv_shell_window_y = static_cast<int>( std::lround( b.y ) );
    uistate.inv_shell_window_w = static_cast<int>( std::lround( b.w ) );
    uistate.inv_shell_window_h = static_cast<int>( std::lround( b.h ) );
}

void forget_manual_bounds()
{
    g_manual_bounds_valid = false;
    uistate.inv_shell_window_valid = false;
}

// Ratios use percent so the values survive display-size changes; 0 means unset.
void load_column_ratios()
{
    const int p1 = uistate.inv_shell_col1_pct;
    const int p2 = uistate.inv_shell_col2_pct;
    g_col1_ratio = ( p1 >= 5 && p1 <= 90 ) ? p1 / 100.0f : 0.20f;
    g_col2_ratio = ( p2 >= 5 && p2 <= 90 ) ? p2 / 100.0f : 0.46f;
}

void remember_column_ratios( float w1, float w2, float total, bool include_col1 )
{
    if( total <= 1.0f ) {
        return;
    }
    if( include_col1 ) {
        uistate.inv_shell_col1_pct =
            std::max( 5, std::min( 90, static_cast<int>( std::lround( w1 / total * 100.0f ) ) ) );
    }
    uistate.inv_shell_col2_pct =
        std::max( 5, std::min( 90, static_cast<int>( std::lround( w2 / total * 100.0f ) ) ) );
}

void forget_column_ratios()
{
    g_col1_ratio = 0.20f;
    g_col2_ratio = 0.46f;
    uistate.inv_shell_col1_pct = 0;
    uistate.inv_shell_col2_pct = 0;
}

void forget_icon_layout()
{
    uistate.inv_shell_icon_order.clear();
    uistate.inv_shell_icon_locked = false;
}

void forget_avatar_height()
{
    g_avatar_h_units = -1.0f;
    uistate.inv_shell_avatar_h = 0;
}

void forget_avatar_position()
{
    g_avatar_x_frac = 0.5f;
    g_avatar_y_frac = 0.5f;
    uistate.inv_shell_avatar_x = -1;
    uistate.inv_shell_avatar_y = -1;
}

// Internal UI preferences live in config/ui_shell.json. They are deliberately
// not registered as game options: the options page should expose player-facing
// gameplay settings only, and the old hidden UI_SHELL_* block was clutter.
struct ui_shell_options {
    int content_scale = 100;
    int window_width = 95;
    int window_height = 93;
    bool equip_collapsed = false;
    // Sticky keyboard move mode: true = whole row/container (the default),
    // false = one item. Mouse drags use Ctrl for the one-item variant instead.
    bool whole_mode = true;
    bool pocket_detail = false;
    bool icon_text = false;
};

ui_shell_options &shell_options()
{
    static ui_shell_options opts;
    static bool loaded = false;
    if( loaded ) {
        return opts;
    }
    loaded = true;
    const cata_path path = PATH_INFO::config_dir_path() / "ui_shell.json";
    read_from_file_optional_json( path, [&]( const JsonValue & jv ) {
        JsonObject jo = jv;
        jo.read( "content_scale", opts.content_scale );
        jo.read( "window_width", opts.window_width );
        jo.read( "window_height", opts.window_height );
        jo.read( "equip_collapsed", opts.equip_collapsed );
        jo.read( "whole_mode", opts.whole_mode );
        jo.read( "pocket_detail", opts.pocket_detail );
        jo.read( "icon_text", opts.icon_text );
    } );
    opts.content_scale = std::max( 50, std::min( 150, opts.content_scale ) );
    opts.window_width = std::max( 50, std::min( 100, opts.window_width ) );
    opts.window_height = std::max( 50, std::min( 100, opts.window_height ) );
    return opts;
}

void save_shell_options()
{
    ui_shell_options &opts = shell_options();
    const cata_path path = PATH_INFO::config_dir_path() / "ui_shell.json";
    write_to_file( path, [&]( std::ostream & fout ) {
        JsonOut jout( fout, true );
        jout.start_object();
        jout.member( "content_scale" );
        jout.write( opts.content_scale );
        jout.member( "window_width" );
        jout.write( opts.window_width );
        jout.member( "window_height" );
        jout.write( opts.window_height );
        jout.member( "equip_collapsed" );
        jout.write( opts.equip_collapsed );
        jout.member( "whole_mode" );
        jout.write( opts.whole_mode );
        jout.member( "pocket_detail" );
        jout.write( opts.pocket_detail );
        jout.member( "icon_text" );
        jout.write( opts.icon_text );
        jout.end_object();
    }, _( "modern UI settings" ) );
}

// The vehicle page is a workbench, not a small inspection panel: default to
// nearly the whole window, centered.  A manually dragged rect still wins.
cataimgui::bounds default_vehicle_bounds()
{
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    const float w = size.x * 0.97f;
    const float h = size.y * 0.96f;
    return { ( size.x - w ) * 0.5f, ( size.y - h ) * 0.5f, w, h };
}

// Centered default rect from the global size options.
cataimgui::bounds default_shell_bounds()
{
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    const ui_shell_options &opts = shell_options();
    int wpct = std::max( 50, std::min( 100, opts.window_width ) );
    int hpct = std::max( 50, std::min( 100, opts.window_height ) );
    const float w = size.x * wpct / 100.0f;
    const float h = size.y * hpct / 100.0f;
    return { ( size.x - w ) * 0.5f, ( size.y - h ) * 0.5f, w, h };
}

struct span {
    std::string text;
    nc_color color;
    bool use_default = false;
};

std::vector<span> parse_spans( const std::string &text )
{
    std::vector<span> out;
    size_t pos = 0;
    bool is_default = true;
    nc_color color = c_white;
    while( pos < text.size() ) {
        const size_t tag = text.find( '<', pos );
        if( tag == std::string::npos ) {
            out.push_back( { text.substr( pos ), color, is_default } );
            break;
        }
        if( tag > pos ) {
            out.push_back( { text.substr( pos, tag - pos ), color, is_default } );
        }
        const size_t end = text.find( '>', tag );
        if( end == std::string::npos ) {
            out.push_back( { text.substr( tag ), color, is_default } );
            break;
        }
        const std::string name = text.substr( tag + 1, end - tag - 1 );
        if( name == "/color" ) {
            is_default = true;
        } else if( name.rfind( "color_", 0 ) == 0 ) {
            color = color_from_string( name.substr( 6 ) );
            is_default = false;
        }
        pos = end + 1;
    }
    return out;
}

void draw_spans( const std::vector<span> &spans, const ImVec4 &base )
{
    for( const span &s : spans ) {
        ImVec4 c = base;
        if( !s.use_default ) {
            nc_color raw = s.color;
            c = cataimgui::imvec4_from_color( raw );
        }
        ImGui::PushStyleColor( ImGuiCol_Text, c );
        ImGui::TextUnformatted( s.text.c_str() );
        ImGui::PopStyleColor();
        ImGui::SameLine( 0.0f, 0.0f );
    }
    ImGui::NewLine();
}

size_t utf8_codepoint_len( unsigned char c )
{
    if( c < 0x80 ) {
        return 1;
    }
    if( ( c & 0xE0 ) == 0xC0 ) {
        return 2;
    }
    if( ( c & 0xF0 ) == 0xE0 ) {
        return 3;
    }
    if( ( c & 0xF8 ) == 0xF0 ) {
        return 4;
    }
    return 1;
}

// Longest UTF-8 prefix whose rendered width fits. Names may contain CJK and
// color-span boundaries, so byte truncation would cut a glyph in half.
std::string fit_text_width( const std::string &text, float max_w )
{
    if( max_w <= 0.0f ) {
        return std::string();
    }
    if( ImGui::CalcTextSize( text.c_str() ).x <= max_w ) {
        return text;
    }
    std::string out;
    for( size_t i = 0; i < text.size(); ) {
        const size_t n = std::min( utf8_codepoint_len( static_cast<unsigned char>( text[i] ) ),
                                   text.size() - i );
        const std::string next = out + text.substr( i, n );
        if( ImGui::CalcTextSize( next.c_str() ).x > max_w ) {
            break;
        }
        out = next;
        i += n;
    }
    return out;
}

// Same as draw_spans, but keeps the name cell inside max_w and ends a clipped
// name with an ellipsis instead of cutting the last glyph at the column edge.
void draw_spans_ellipsized( const std::vector<span> &spans, const ImVec4 &base,
                            float max_w )
{
    const float ell_w = ImGui::CalcTextSize( "…" ).x;
    float used = 0.0f;
    for( const span &s : spans ) {
        if( s.text.empty() ) {
            continue;
        }
        ImVec4 c = base;
        if( !s.use_default ) {
            nc_color raw = s.color;
            c = cataimgui::imvec4_from_color( raw );
        }
        ImGui::PushStyleColor( ImGuiCol_Text, c );
        const float w = ImGui::CalcTextSize( s.text.c_str() ).x;
        const float remaining = max_w - used;
        if( w <= remaining ) {
            ImGui::TextUnformatted( s.text.c_str() );
            used += w;
            ImGui::PopStyleColor();
            ImGui::SameLine( 0.0f, 0.0f );
            continue;
        }
        const std::string prefix = fit_text_width( s.text, std::max( 0.0f, remaining - ell_w ) );
        if( !prefix.empty() ) {
            ImGui::TextUnformatted( prefix.c_str() );
            ImGui::SameLine( 0.0f, 0.0f );
        }
        ImGui::TextUnformatted( "…" );
        ImGui::PopStyleColor();
        ImGui::SameLine( 0.0f, 0.0f );
        break;
    }
    ImGui::NewLine();
}

ImVec4 name_color( const item &it, bool worn, bool wielded )
{
    nc_color raw = it.color_in_inventory();
    if( wielded ) {
        raw = c_light_blue;
    } else if( worn ) {
        raw = c_cyan;
    }
    ImVec4 color = cataimgui::imvec4_from_color( raw );
    // Very dark item colours disappear on the dark inventory background. Lift
    // the brightest channel to a readable floor without changing the hue.
    const float brightest = std::max( color.x, std::max( color.y, color.z ) );
    constexpr float readable = 0.90f;
    if( brightest < readable ) {
        if( brightest > 0.02f ) {
            const float scale = readable / brightest;
            color.x = std::min( 1.0f, color.x * scale );
            color.y = std::min( 1.0f, color.y * scale );
            color.z = std::min( 1.0f, color.z * scale );
        } else {
            color = ImVec4( readable, readable, readable, 1.0f );
        }
    }
    return color;
}

std::string fmt_num( float v, int prec = 1 )
{
    char buf[64];
    snprintf( buf, sizeof( buf ), "%.*f", prec, v );
    return buf;
}

std::string fmt_l( float v )
{
    return fmt_num( v, 2 );
}

std::string lower( std::string s )
{
    std::transform( s.begin(), s.end(), s.begin(), []( unsigned char c ) {
        return static_cast<char>( std::tolower( c ) );
    } );
    return s;
}

std::string part_label( const std::string &id )
{
    static const std::unordered_map<std::string, const char *> labels = {
        { "head", ui_txt( "Head" ) }, { "eyes", ui_txt( "Eyes" ) }, { "mouth", ui_txt( "Mouth" ) },
        { "torso", ui_txt( "Torso" ) },
        { "arm_l", ui_txt( "Left arm" ) }, { "arm_r", ui_txt( "Right arm" ) },
        { "hand_l", ui_txt( "Left hand" ) }, { "hand_r", ui_txt( "Right hand" ) },
        { "leg_l", ui_txt( "Left leg" ) }, { "leg_r", ui_txt( "Right leg" ) },
        { "foot_l", ui_txt( "Left foot" ) }, { "foot_r", ui_txt( "Right foot" ) },
    };
    const auto it = labels.find( id );
    return it == labels.end() ? id : it->second;
}

std::string structure_name( const item &it )
{
    tname::segment_bitset segs( tname::unprefixed_tname );
    segs.set( tname::segments::CONTENTS, false );
    segs.set( tname::segments::CONTENTS_FULL, false );
    segs.set( tname::segments::CONTENTS_ABREV, false );
    segs.set( tname::segments::CONTENTS_COUNT, false );
    return remove_color_tags( it.tname( 1, segs ) );
}

const char *layer_label( const item &it )
{
    static const std::unordered_map<int, const char *> names = {
        { 0, ui_txt( "Close to skin" ) }, { 1, ui_txt( "Normal" ) }, { 2, ui_txt( "Waist" ) },
        { 3, ui_txt( "Outer" ) }, { 4, ui_txt( "Back" ) }, { 5, ui_txt( "Accessory" ) }, { 6, ui_txt( "Aura" ) },
    };
    const std::vector<layer_level> layers = it.get_layer();
    const int lv = layers.empty() ? -1 : static_cast<int>( layers.front() );
    const auto it2 = names.find( lv );
    return it2 == names.end() ? "" : it2->second;
}


// icon is a drop-only destination: dropping an item row onto a container icon.
enum class pane { equip, structure, contents, nearby, icon };

struct sort_spec {
    // Empty column = no sort (the original position/category grouping).
    std::string column;
    bool desc = false;
};

struct sort_option {
    std::string column;
    std::string label;
    bool default_desc = true;
};

// Session state: survives closing and reopening the screen.
// 世界层请求"按这个格子打开附近栏"时暂存 0..8 的档位；open_shell 消费一次。
static int g_pending_near_tile = -1;

struct view_state {
    pane focus = pane::contents;
    int equip_sel = 0;
    int struct_sel = 0;
    int sel = 0;
    int target_struct = -1;
    sort_spec contents_sort;
    sort_spec nearby_sort;
    bool pocket_detail = false;
    bool whole_mode = false;
    bool icon_text = false;
    std::unordered_set<std::string> collapsed;
    std::unordered_set<std::string> struct_collapsed;
    // 分类焦点的收起状态，按 ITEM_CATEGORY id 记忆（不含容器维度）。
    std::unordered_set<std::string> flat_collapsed;
    // Empty = root/category view; otherwise icon_persist_key() of a primary container
    // (type id + invlet), which must not change when the container's contents change.
    std::string icon_sel_key;

    // Third pane source. The pane deliberately has no memory across sessions
    // (docs/20 §4.1), so open_shell() resets these back to the category view —
    // except for the reopen that an activity triggers itself, see
    // g_reopen_after_activity.
    enum class nearby_src {
        category,   // everything in the 3x3, grouped by ITEM_CATEGORY
        tile,       // one of the nine ground tiles
        container   // one ground container slot (3B)
    };
    nearby_src near_src = nearby_src::category;
    int near_tile = 4;   // centre tile; 0..8 with the north row first
    int near_slot = -1;  // index into the slot strip, -1 = none
    // Depth of the container the slot view is rooted at: the list shows its
    // contents, so indentation has to be measured from there, not from the tile.
    int near_base_depth = 0;
    int near_sel = 0;    // selected row inside the nearby list
    // Icon bar cursor. -1 = the root icon (category view), otherwise an index into
    // icon_rows. Only meaningful while the icon strip has keyboard focus.
    int icon_sel = -1;
    // Keyboard focus inside the third pane. The pane has two layers: the content
    // list (where the cursor lands on entering the column) and the header strip
    // above it. ↑ on the first list row — or on an empty list — enters the strip
    // at the source the list currently shows; ↓ on the bottom line of the strip
    // returns to the list. ←/→ in the list switch columns immediately.
    bool near_top = false;
    // 0 = "all nine tiles" switch, 1..9 = tile 0..8, 10+i = ground slot i.
    int near_top_sel = 0;
    // Tile the "all nine" switch returns to on →. Set whenever the cursor leaves
    // the grid towards the switch, so leaving and re-entering does not teleport.
    int near_top_back = 3;
    std::unordered_set<std::string> near_collapsed;
    // One horizontal offset per slot row. The three rows map one-to-one to the
    // three 3x3 rows, so a wide north row must not push the south row sideways.
    // Session-only: reopening the shell starts the rows at their left edge.
    float near_slot_scroll[3] = { 0.0f, 0.0f, 0.0f };
    int near_scroll_src = 0;   // static_cast<int>( nearby_src ) the offsets belong to
    int near_scroll_slot = -1;
    // Last slot that received keyboard focus. Auto-follow runs only when this
    // changes, so a manual wheel scroll is not pulled back to the focused slot.
    int near_follow_sel = -1;

    bool initialized = false;
};
static view_state vs;
// Set when the screen closes itself to run an activity and reopens right after
// (queue_reopen). The player did not ask for a new view then, so open_shell keeps
// the third pane where it was instead of snapping back to the category switch.
static bool g_reopen_after_activity = false;
// Messages produced by an action that had to close the shell. They are shown
// once the shell reopens; a floating label drawn before the close would be
// discarded with the ImGui frame.
static std::vector<std::string> g_reopened_feedback;

void init_view_state()
{
    if( vs.initialized ) {
        return;
    }
    vs.initialized = true;
    vs.pocket_detail = shell_options().pocket_detail;
    vs.whole_mode = shell_options().whole_mode;
    vs.icon_text = shell_options().icon_text;
    g_avatar_h_units = uistate.inv_shell_avatar_h > 0 ?
                       uistate.inv_shell_avatar_h / 100.0f : -1.0f;
    if( uistate.inv_shell_avatar_x >= 0 ) {
        g_avatar_x_frac = std::max( 0.0f, std::min( 1.0f, uistate.inv_shell_avatar_x / 1000.0f ) );
    }
    if( uistate.inv_shell_avatar_y >= 0 ) {
        g_avatar_y_frac = std::max( 0.0f, std::min( 1.0f, uistate.inv_shell_avatar_y / 1000.0f ) );
    }
}

struct row {
    item_location loc;
    const item *it = nullptr;
    std::string name_plain;
    std::string name_lower;
    std::string name_markup;
    std::string owner;
    std::string suffix;
    std::vector<span> spans;
    int depth = 0;
    int parent = -1;
    int tier = 3;
    int group = -1;
    int worn_index = -1;
    bool expandable = false;
    bool is_header = false;
    bool is_pocket = false;
    bool is_aggregate = false;
    bool worn = false;
    bool wielded = false;
    bool nearby = false;
    // A top-level item is carried/worn/held by the player or lying loose on the
    // ground. Contents are flattened into the same category list, so this is the
    // only thing that distinguishes a primary container from a nested one.
    bool top_level = true;
    // Ground tile this row came from: 0..8 in reading order with the north row
    // first and the player's own tile at 4. -1 = not a nearby row.
    int nearby_tile = -1;
    // A vehicle cargo part modelled as a container: the part itself has no
    // item_location of its own, so `it` points at the part's base item while this
    // flag marks it as cargo storage. Its children are the items in the part.
    bool is_cargo = false;
    // ITEM_CATEGORY of the item, used by the third pane's category grouping.
    std::string cat_id;
    std::string cat_name;
    int cat_rank = 0;
    float used_l = 0.0f;
    float cap_l = 0.0f;
    float used_kg = 0.0f;
    float cap_kg = 0.0f;
    bool has_weight_limit = false;
    bool has_capacity = false;
    int charges = 0;
    // Merged stack: identical items in the same container collapse into one line,
    // the way the vanilla inventory does (inventory_ui.cpp add_entry). `loc` holds
    // the representative item; the rest are kept for a future batch action, the
    // count drives what the line displays. Cleared at the start of every refilter.
    int agg_count = 1;
    std::vector<item_location> agg_extra;
};

// One ground container shown as a slot beside the 3x3 (docs/20 §2.2). Slots are
// kept in tile order, so the strip draws as three lines -- north, middle, south --
// with no orientation table in between: reading order and space are the same thing.

// --- Configurable item columns -------------------------------------------------
// Widths are stored in font units so content scale and resolution changes keep the
// same visual proportions. Type-specific columns are hidden by default; each cell
// is empty when the item does not have that kind of stat.
struct column_def {
    const char *id;
    const char *label;
    const char *group;
    float default_units;
    float min_units;
    bool numeric;
    bool default_visible = true;
    // Sort direction when the column is first clicked. Text columns and
    // "lower is better" numeric columns override this in the catalog below.
    bool default_desc = true;
};

const std::vector<column_def> &column_catalog()
{
    static const std::vector<column_def> defs = {
        // Quantity is already part of the row name ("6 bandages"), so it starts
        // hidden and remains available in the settings list.
        { "qty", "Quantity", "General", 3.2f, 2.2f, true, false },
        { "weight", "Weight", "General", 6.5f, 4.0f, true },
        { "volume", "Volume", "General", 6.0f, 4.0f, true },
        { "value", "Value", "General", 6.5f, 4.0f, true },
        // Per-item value stays the default; the stacked total is a separate,
        // hidden column so the two numbers cannot be confused. Type-specific
        // columns below use the item's real stat functions, never sort fields.
        { "total_value", "Total value", "General", 7.5f, 5.0f, true, false },
        { "price", "Price", "General", 6.5f, 4.0f, true, false },
        { "damage", "Durability", "Details", 5.5f, 3.5f, true, false },
        { "category", "Category", "Details", 9.5f, 5.0f, false, false, false },
        { "source", "Source", "Details", 10.0f, 6.0f, false, false, false },

        { "melee_bash", "Bash", "Melee", 4.0f, 2.5f, true, false },
        { "melee_cut", "Cut", "Melee", 4.0f, 2.5f, true, false },
        { "melee_stab", "Stab", "Melee", 4.0f, 2.5f, true, false },
        { "melee_to_hit", "To-hit", "Melee", 4.5f, 3.0f, true, false },
        { "melee_moves", "Attack moves", "Melee", 7.0f, 5.0f, true, false, false },

        { "gun_damage", "Gun damage", "Ranged", 6.5f, 4.0f, true, false },
        { "gun_range", "Range", "Ranged", 4.5f, 3.0f, true, false },
        { "gun_dispersion", "Dispersion", "Ranged", 6.0f, 4.0f, true, false, false },
        { "gun_reload", "Reload time", "Ranged", 7.0f, 5.0f, true, false, false },
        { "gun_magazine", "Magazine", "Ranged", 5.5f, 3.5f, true, false },

        { "armor_coverage", "Coverage", "Armor", 5.5f, 3.5f, true, false },
        { "armor_warmth", "Warmth", "Armor", 4.5f, 3.0f, true, false },
        { "armor_encumbrance", "Encumbrance", "Armor", 7.0f, 4.5f, true, false, false },
        { "armor_bash", "Bash protection", "Armor", 7.0f, 4.5f, true, false },
        { "armor_cut", "Cut protection", "Armor", 7.0f, 4.5f, true, false },

        { "food_kcal", "Calories", "Food", 6.0f, 4.0f, true, false },
        { "food_quench", "Quench", "Food", 4.5f, 3.0f, true, false },
        { "food_fun", "Enjoyability", "Food", 6.5f, 4.0f, true, false },
        { "food_rot", "Spoilage", "Food", 7.0f, 4.5f, false, false, false },

        { "tool_charges", "Charges", "Tool/Container", 5.0f, 3.5f, true, false },
        { "capacity", "Capacity", "Tool/Container", 6.5f, 4.0f, false, false },
    };
    return defs;
}

struct column_state {
    std::string id;
    float width_units = 0.0f;
    bool visible = true;
};

std::vector<column_state> g_contents_columns;
std::vector<column_state> g_nearby_columns;
// Extra name-column width in font units; 0 keeps the width derived from the
// default numeric widths. Dragging the separator left of the first numeric
// column changes this, without touching any numeric column width.
float g_contents_name_units = 0.0f;
float g_nearby_name_units = 0.0f;
// Horizontal scroll of the numeric table only; the name column stays put.
float g_contents_hscroll = 0.0f;
float g_nearby_hscroll = 0.0f;
bool g_columns_initialized = false;

const column_def *find_column_def( const std::string &id )
{
    for( const column_def &d : column_catalog() ) {
        if( id == d.id ) {
            return &d;
        }
    }
    return nullptr;
}

void reset_column_state( std::vector<column_state> &state )
{
    state.clear();
    for( const column_def &d : column_catalog() ) {
        state.push_back( column_state{ d.id, d.default_units, d.default_visible } );
    }
}

// Column state is stored in uistate as one "id|width*100|visible" string per
// column. Unknown ids are ignored and new catalog ids are appended with their
// defaults, so adding optional columns later does not invalidate old saves.
std::vector<std::string> encode_column_state( const std::vector<column_state> &state )
{
    std::vector<std::string> out;
    out.reserve( state.size() );
    for( const column_state &c : state ) {
        std::string entry = c.id;
        entry += '|';
        entry += std::to_string( static_cast<int>( std::lround( c.width_units * 100.0f ) ) );
        entry += '|';
        entry += c.visible ? '1' : '0';
        out.push_back( std::move( entry ) );
    }
    return out;
}

bool decode_column_state( std::vector<column_state> &state,
                          const std::vector<std::string> &encoded )
{
    state.clear();
    for( const std::string &entry : encoded ) {
        const size_t p1 = entry.find( '|' );
        const size_t p2 = p1 == std::string::npos ? std::string::npos : entry.find( '|', p1 + 1 );
        if( p1 == std::string::npos || p2 == std::string::npos ) {
            continue;
        }
        const std::string id = entry.substr( 0, p1 );
        const column_def *d = find_column_def( id );
        if( d == nullptr ) {
            continue;
        }
        int width_100 = 0;
        bool width_ok = p2 > p1 + 1;
        for( size_t k = p1 + 1; k < p2; ++k ) {
            const char ch = entry[k];
            if( ch < '0' || ch > '9' ) {
                width_ok = false;
                break;
            }
            width_100 = width_100 * 10 + ( ch - '0' );
        }
        if( !width_ok ) {
            width_100 = static_cast<int>( std::lround( d->default_units * 100.0f ) );
        }
        column_state c;
        c.id = id;
        c.width_units = std::max( d->min_units, static_cast<float>( width_100 ) / 100.0f );
        c.visible = p2 + 1 < entry.size() && entry[p2 + 1] == '1';
        state.push_back( c );
    }
    if( state.empty() ) {
        return false;
    }
    for( const column_def &d : column_catalog() ) {
        bool found = false;
        for( const column_state &c : state ) {
            if( c.id == d.id ) {
                found = true;
                break;
            }
        }
        if( !found ) {
            state.push_back( column_state{ d.id, d.default_units, d.default_visible } );
        }
    }
    return true;
}

void remember_column_state()
{
    uistate.inv_shell_contents_columns = encode_column_state( g_contents_columns );
    uistate.inv_shell_nearby_columns = encode_column_state( g_nearby_columns );
    uistate.inv_shell_contents_name =
        static_cast<int>( std::lround( g_contents_name_units * 100.0f ) );
    uistate.inv_shell_nearby_name =
        static_cast<int>( std::lround( g_nearby_name_units * 100.0f ) );
}

void ensure_column_state()
{
    if( g_columns_initialized ) {
        return;
    }
    if( !decode_column_state( g_contents_columns, uistate.inv_shell_contents_columns ) ) {
        reset_column_state( g_contents_columns );
    }
    if( !decode_column_state( g_nearby_columns, uistate.inv_shell_nearby_columns ) ) {
        reset_column_state( g_nearby_columns );
    }
    g_contents_name_units = static_cast<float>( uistate.inv_shell_contents_name ) / 100.0f;
    g_nearby_name_units = static_cast<float>( uistate.inv_shell_nearby_name ) / 100.0f;
    g_columns_initialized = true;
}

// Pixel widths for one visible column set. The name column keeps at least
// min_name; if the pane is too narrow, columns are scaled down to their minimum
// widths and may clip at the right edge rather than disappearing.
struct column_layout {
    float start = 0.0f;          // x offset from the row/list left edge
    float total = 0.0f;
    float name_end = 0.0f;       // where the name cell must stop
    float right_limit = 0.0f;    // outer edge available for the numeric table
    std::vector<float> widths;   // pixels, visible columns only
    std::vector<int> state_index; // index into column_state
    std::vector<float> offsets;  // left edge of each column, relative to list left
};

column_layout make_column_layout( float available, const std::vector<column_state> &state,
                                     float name_offset_units = 0.0f )
{
    column_layout out;
    const float fsize = std::max( 1.0f, ImGui::GetFontSize() );
    const float right_pad = std::max( 2.0f, 0.4f * fsize );
    const float min_name = 8.0f * fsize;
    std::vector<float> preferred;
    float default_total = 0.0f;
    for( size_t i = 0; i < state.size(); ++i ) {
        if( !state[i].visible ) {
            continue;
        }
        const column_def *d = find_column_def( state[i].id );
        if( d == nullptr ) {
            continue;
        }
        out.state_index.push_back( static_cast<int>( i ) );
        preferred.push_back( state[i].width_units * fsize );
        default_total += d->default_units * fsize;
    }
    for( size_t i = 0; i < preferred.size(); ++i ) {
        const column_def *d = find_column_def( state[out.state_index[i]].id );
        const float min_w = d != nullptr ? d->min_units * fsize : preferred[i];
        out.widths.push_back( std::max( min_w, preferred[i] ) );
    }
    out.total = 0.0f;
    for( float w : out.widths ) {
        out.total += w;
    }
    // The numeric table is anchored where its default widths end, not where the
    // current widths end. Otherwise a wider column would steal the space from
    // the name cell and the dragged separator would stay at the same screen x
    // instead of following the mouse. Wider-than-default tables run off the
    // pane's right edge (clipped); the user can shrink another column.
    out.start = std::max( min_name, available - default_total - right_pad +
                          name_offset_units * fsize );
    out.name_end = std::max( 2.0f * fsize, out.start - 0.5f * fsize );
    out.right_limit = std::max( out.start, available - right_pad );
    float x = out.start;
    for( float w : out.widths ) {
        out.offsets.push_back( x );
        x += w;
    }
    return out;
}

std::string signed_number( int value )
{
    return ( value > 0 ? "+" : "" ) + std::to_string( value );
}

int ammo_capacity_number( const item &it )
{
    const std::set<ammotype> &types = it.ammo_types();
    if( types.empty() ) {
        return 0;
    }
    int capacity = it.ammo_capacity( *types.begin() );
    if( capacity <= 0 && it.is_gun() ) {
        const itype_id default_mag = it.magazine_default();
        if( !default_mag.is_null() ) {
            const itype *mag_type = item::find_type( default_mag );
            if( mag_type != nullptr && mag_type->magazine ) {
                capacity = mag_type->magazine->capacity;
            }
        }
    }
    return capacity;
}

std::string ammo_capacity_text( const item &it )
{
    const int capacity = ammo_capacity_number( it );
    return capacity > 0 ? std::to_string( capacity ) : std::string();
}

// Items the shell's own reload flow handles: guns and the magazines they take.
// Tools, batteries and liquid containers keep the original reload screen.
bool reload_by_hand( const item &it )
{
    if( it.has_flag( flag_RELOAD_AND_SHOOT ) || it.is_tool() || it.is_battery() ) {
        return false;
    }
    return it.is_gun() || it.is_magazine();
}

// Ammo input of a reload: rounds, magazines, belts and speedloaders. Guns are
// destinations, never input, even though a gun with a chamber counts as a
// magazine for item::is_magazine().
bool reload_ammo_like( const item &it )
{
    if( it.is_gun() ) {
        return false;
    }
    return it.is_ammo() || it.is_magazine() || it.is_ammo_belt() ||
           it.has_flag( flag_SPEEDLOADER ) || it.has_flag( flag_SPEEDLOADER_CLIP );
}

// Rows that accept a reload drop: a carried gun or magazine. Other rows keep the
// old rule where only container rows are drop targets of their own.
bool reload_drop_row( const row &r )
{
    return r.it != nullptr && reload_by_hand( *r.it ) &&
           r.loc.where_recursive() == item_location::type::character;
}

// Reload targets of one item: itself, the magazine it already holds, its gunmods
// and the magazines those hold. The same set and order as the original reload
// picker, so a drag onto the gun reaches the pocket the picker would offer.
std::vector<item_location> possible_reload_targets( const item_location &target )
{
    std::vector<item_location> out;
    out.push_back( target );
    if( target->magazine_current() != nullptr ) {
        out.emplace_back( target, const_cast<item *>( target->magazine_current() ) );
    }
    for( const item *mod : target->gunmods() ) {
        const item_location mod_loc( target, const_cast<item *>( mod ) );
        out.push_back( mod_loc );
        if( mod->magazine_current() != nullptr ) {
            out.emplace_back( mod_loc, const_cast<item *>( mod->magazine_current() ) );
        }
    }
    return out;
}

// The pocket that would take `ammo`, if any. A gun holding a magazine takes the
// rounds into that magazine; the gun itself only takes a round when its data
// gives it a chamber pocket.
bool reload_target_for( const item_location &base, const item_location &ammo,
                        item_location &out )
{
    if( !base || !ammo || ammo.get_item() == nullptr ) {
        return false;
    }
    for( const item_location &target : possible_reload_targets( base ) ) {
        if( target && target.get_item() != nullptr && target.can_reload_with( ammo, true ) ) {
            out = target;
            return true;
        }
    }
    return false;
}

std::string column_text( const std::string &id, const row &r );

std::string column_sort_label( const std::string &id )
{
    if( id == "name" ) {
        return ui_txt( "Name" );
    }
    const column_def *d = find_column_def( id );
    return d != nullptr ? ui_txt( d->label ) : id;
}

std::string sort_arrow( bool desc )
{
    return desc ? " ▼" : " ▲";
}

std::string sort_label( const sort_spec &spec )
{
    if( spec.column.empty() ) {
        return ui_txt( "Unsorted (by position)" );
    }
    return column_sort_label( spec.column ) + sort_arrow( spec.desc );
}

std::string sort_footer_text( const sort_spec &spec )
{
    if( spec.column.empty() ) {
        return ui_txt( "Back to position grouping" );
    }
    return string_format( ui_txt( "Sort: %s (flat view)" ), sort_label( spec ).c_str() );
}

struct sort_key {
    bool valid = false;
    bool text = false;
    double number = 0.0;
    std::string text_value;
};

sort_key make_sort_key( const std::string &id, const row &r )
{
    sort_key key;
    if( r.it == nullptr ) {
        return key;
    }
    const item &it = *r.it;
    if( id == "name" ) {
        key.valid = true;
        key.text = true;
        key.text_value = r.name_lower;
        return key;
    }
    if( id == "category" ) {
        key.valid = !r.cat_name.empty();
        key.text = true;
        key.text_value = r.cat_name;
        return key;
    }
    if( id == "source" ) {
        const std::string source = column_text( id, r );
        key.valid = !source.empty();
        key.text = true;
        key.text_value = source;
        return key;
    }
    if( id == "qty" ) {
        key.valid = true;
        key.number = r.agg_count > 1 ? r.agg_count : ( r.charges > 0 ? r.charges : 1 );
        return key;
    }
    if( id == "weight" ) {
        key.valid = true;
        key.number = units::to_gram( it.weight() ) * r.agg_count / 1000.0;
        return key;
    }
    if( id == "volume" ) {
        key.valid = true;
        key.number = units::to_milliliter( it.volume() ) * r.agg_count / 1000.0;
        return key;
    }
    if( id == "value" ) {
        key.valid = true;
        key.number = static_cast<double>( it.price( true ) ) / 100.0;
        return key;
    }
    if( id == "total_value" ) {
        key.valid = true;
        key.number = static_cast<double>( it.price( true ) ) * r.agg_count / 100.0;
        return key;
    }
    if( id == "price" ) {
        key.valid = true;
        key.number = static_cast<double>( it.price( false ) ) / 100.0;
        return key;
    }
    if( id == "damage" ) {
        key.valid = true;
        key.number = it.damage_level();
        return key;
    }
    if( id == "melee_bash" || id == "melee_cut" || id == "melee_stab" ) {
        if( !it.is_melee() ) {
            return key;
        }
        const damage_type_id type( id == "melee_bash" ? "bash" :
                                   ( id == "melee_cut" ? "cut" : "stab" ) );
        key.valid = true;
        key.number = it.damage_melee( type );
        return key;
    }
    if( id == "melee_to_hit" ) {
        if( it.is_melee() ) {
            key.valid = true;
            key.number = it.get_to_hit();
        }
        return key;
    }
    if( id == "melee_moves" ) {
        if( it.is_melee() ) {
            key.valid = true;
            key.number = it.attack_time( get_avatar() );
        }
        return key;
    }
    if( id == "gun_damage" ) {
        if( it.is_gun() ) {
            key.valid = true;
            key.number = it.gun_damage( true ).total_damage();
        }
        return key;
    }
    if( id == "gun_range" ) {
        if( it.is_gun() ) {
            key.valid = true;
            key.number = it.gun_range( &get_avatar() );
        }
        return key;
    }
    if( id == "gun_dispersion" ) {
        if( it.is_gun() ) {
            key.valid = true;
            key.number = it.gun_dispersion( true, false );
        }
        return key;
    }
    if( id == "gun_reload" ) {
        if( it.is_gun() ) {
            key.valid = true;
            key.number = it.get_reload_time();
        }
        return key;
    }
    if( id == "gun_magazine" ) {
        if( it.is_gun() ) {
            const int capacity = ammo_capacity_number( it );
            key.valid = capacity > 0;
            key.number = capacity;
        }
        return key;
    }
    if( id == "armor_coverage" ) {
        if( it.is_armor() ) {
            key.valid = true;
            key.number = it.get_avg_coverage();
        }
        return key;
    }
    if( id == "armor_warmth" ) {
        if( it.is_armor() ) {
            key.valid = true;
            key.number = it.get_warmth();
        }
        return key;
    }
    if( id == "armor_encumbrance" ) {
        if( it.is_armor() ) {
            key.valid = true;
            key.number = it.get_avg_encumber( get_avatar() );
        }
        return key;
    }
    if( id == "armor_bash" || id == "armor_cut" ) {
        if( it.is_armor() ) {
            key.valid = true;
            key.number = it.resist( damage_type_id( id == "armor_bash" ? "bash" : "cut" ) );
        }
        return key;
    }
    if( id == "food_kcal" ) {
        if( it.is_comestible() ) {
            key.valid = true;
            key.number = get_avatar().compute_effective_nutrients( it ).kcal();
        }
        return key;
    }
    if( id == "food_quench" ) {
        if( it.is_comestible() ) {
            key.valid = true;
            key.number = it.get_comestible()->quench;
        }
        return key;
    }
    if( id == "food_fun" ) {
        if( it.is_comestible() ) {
            key.valid = true;
            key.number = get_avatar().fun_for( it ).first;
        }
        return key;
    }
    if( id == "food_rot" ) {
        if( it.goes_bad() ) {
            key.valid = true;
            key.number = it.spoilage_sort_order();
        }
        return key;
    }
    if( id == "tool_charges" ) {
        if( it.is_tool() ) {
            key.valid = true;
            key.number = it.ammo_types().empty() ? it.charges : it.ammo_remaining();
        }
        return key;
    }
    if( id == "capacity" ) {
        if( it.is_tool() ) {
            const int capacity = ammo_capacity_number( it );
            if( capacity > 0 ) {
                key.valid = true;
                key.number = capacity;
            } else if( it.type->maximum_charges() > 0 ) {
                key.valid = true;
                key.number = it.type->maximum_charges();
            }
        } else if( r.has_capacity ) {
            key.valid = true;
            key.number = r.cap_l;
        }
        return key;
    }
    return key;
}

void sort_rows_by_column( std::vector<int> &list, const sort_spec &spec,
                          const std::vector<row> &rows )
{
    if( spec.column.empty() || list.size() < 2 ) {
        return;
    }
    struct entry {
        int idx;
        sort_key key;
    };
    std::vector<entry> entries;
    entries.reserve( list.size() );
    for( int idx : list ) {
        entry e;
        e.idx = idx;
        e.key = make_sort_key( spec.column, rows[static_cast<size_t>( idx )] );
        entries.push_back( std::move( e ) );
    }
    std::stable_sort( entries.begin(), entries.end(),
                      [&]( const entry &a, const entry &b ) {
        if( a.key.valid != b.key.valid ) {
            return a.key.valid;
        }
        if( !a.key.valid ) {
            return false;
        }
        int cmp = 0;
        if( a.key.text ) {
            cmp = a.key.text_value.compare( b.key.text_value );
        } else if( a.key.number < b.key.number ) {
            cmp = -1;
        } else if( a.key.number > b.key.number ) {
            cmp = 1;
        }
        if( cmp == 0 ) {
            return false;
        }
        return spec.desc ? cmp > 0 : cmp < 0;
    } );
    list.clear();
    list.reserve( entries.size() );
    for( const entry &e : entries ) {
        list.push_back( e.idx );
    }
}

std::string column_text( const std::string &id, const row &r )
{
    if( r.it == nullptr ) {
        return std::string();
    }
    if( id == "qty" ) {
        const int shown = r.agg_count > 1 ? r.agg_count : ( r.charges > 0 ? r.charges : 1 );
        return std::to_string( shown );
    }
    if( id == "weight" ) {
        return fmt_num( units::to_gram( r.it->weight() ) * r.agg_count / 1000.0, 2 ) + " kg";
    }
    if( id == "volume" ) {
        return fmt_num( units::to_milliliter( r.it->volume() ) * r.agg_count / 1000.0, 2 ) + " L";
    }
    if( id == "value" ) {
        // Barter value, the agreed default; price(false) is the optional
        // pre-Cataclysm nominal price.
        return "$" + fmt_num( static_cast<float>( r.it->price( true ) ) / 100.0f, 2 );
    }
    if( id == "total_value" ) {
        return "$" + fmt_num( static_cast<float>( r.it->price( true ) * r.agg_count ) / 100.0f, 2 );
    }
    if( id == "price" ) {
        return "$" + fmt_num( static_cast<float>( r.it->price( false ) ) / 100.0f, 2 );
    }
    if( id == "category" ) {
        return r.cat_name;
    }
    if( id == "damage" ) {
        return std::to_string( r.it->damage_level() );
    }
    if( id == "source" ) {
        // where_recursive() never returns "container"; the immediate parent item
        // is the container whose name the column should show.
        if( !r.loc ) {
            return std::string();
        }
        const item_location parent = r.loc.parent_item();
        const item *container = parent.get_item();
        return container == nullptr ? std::string() : remove_color_tags( container->tname( 1, false ) );
    }
    if( id == "melee_bash" || id == "melee_cut" || id == "melee_stab" ) {
        if( !r.it->is_melee() ) {
            return std::string();
        }
        const damage_type_id type( id == "melee_bash" ? "bash" :
                                   ( id == "melee_cut" ? "cut" : "stab" ) );
        return std::to_string( r.it->damage_melee( type ) );
    }
    if( id == "melee_to_hit" ) {
        return r.it->is_melee() ? signed_number( r.it->get_to_hit() ) : std::string();
    }
    if( id == "melee_moves" ) {
        return r.it->is_melee() ? std::to_string( r.it->attack_time( get_avatar() ) ) : std::string();
    }
    if( id == "gun_damage" ) {
        return r.it->is_gun() ? std::to_string( static_cast<int>(
                                   std::lround( r.it->gun_damage( true ).total_damage() ) ) ) : std::string();
    }
    if( id == "gun_range" ) {
        return r.it->is_gun() ? std::to_string( r.it->gun_range( &get_avatar() ) ) : std::string();
    }
    if( id == "gun_dispersion" ) {
        return r.it->is_gun() ? std::to_string( r.it->gun_dispersion( true, false ) ) : std::string();
    }
    if( id == "gun_reload" ) {
        return r.it->is_gun() ? std::to_string( r.it->get_reload_time() ) : std::string();
    }
    if( id == "gun_magazine" ) {
        return r.it->is_gun() ? ammo_capacity_text( *r.it ) : std::string();
    }
    if( id == "armor_coverage" ) {
        return r.it->is_armor() ? std::to_string( r.it->get_avg_coverage() ) + "%" : std::string();
    }
    if( id == "armor_warmth" ) {
        return r.it->is_armor() ? std::to_string( r.it->get_warmth() ) : std::string();
    }
    if( id == "armor_encumbrance" ) {
        return r.it->is_armor() ? std::to_string( r.it->get_avg_encumber( get_avatar() ) ) : std::string();
    }
    if( id == "armor_bash" || id == "armor_cut" ) {
        if( !r.it->is_armor() ) {
            return std::string();
        }
        const damage_type_id type( id == "armor_bash" ? "bash" : "cut" );
        return fmt_num( r.it->resist( type ), 1 );
    }
    if( id == "food_kcal" ) {
        return r.it->is_comestible() ?
               std::to_string( get_avatar().compute_effective_nutrients( *r.it ).kcal() ) : std::string();
    }
    if( id == "food_quench" ) {
        return r.it->is_comestible() ? std::to_string( r.it->get_comestible()->quench ) : std::string();
    }
    if( id == "food_fun" ) {
        return r.it->is_comestible() ? signed_number( get_avatar().fun_for( *r.it ).first ) : std::string();
    }
    if( id == "food_rot" ) {
        return r.it->goes_bad() ?
               remove_color_tags( to_string_clipped( r.it->get_shelf_life() ) ) : std::string();
    }
    if( id == "tool_charges" ) {
        if( !r.it->is_tool() ) {
            return std::string();
        }
        if( !r.it->ammo_types().empty() ) {
            return std::to_string( r.it->ammo_remaining() );
        }
        return r.it->type->maximum_charges() > 0 ? std::to_string( r.it->charges ) : std::string();
    }
    if( id == "capacity" ) {
        if( r.it->is_tool() ) {
            const std::string ammo = ammo_capacity_text( *r.it );
            if( !ammo.empty() ) {
                return ammo;
            }
            if( r.it->type->maximum_charges() > 0 ) {
                return std::to_string( r.it->type->maximum_charges() );
            }
        }
        return r.has_capacity ? fmt_l( r.cap_l ) + " L" : std::string();
    }
    return std::string();
}


void draw_column_cells( const row &r, const column_layout &lay,
                        const std::vector<column_state> &state,
                        float origin_x, float origin_y, float scroll_x )
{
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float fsize = std::max( 1.0f, ImGui::GetFontSize() );
    const float pad = 0.35f * fsize;
    const float view_left = origin_x + lay.start;
    const float view_right = origin_x + lay.right_limit;
    for( size_t i = 0; i < lay.widths.size(); ++i ) {
        const std::string text = column_text( state[lay.state_index[i]].id, r );
        if( text.empty() ) {
            continue;
        }
        const float x0 = origin_x + lay.offsets[i] - scroll_x;
        const float x1 = x0 + lay.widths[i];
        if( x1 <= view_left || x0 >= view_right ) {
            continue;
        }
        dl->PushClipRect( ImVec2( std::max( x0, view_left ), origin_y ),
                          ImVec2( std::min( x1, view_right ),
                                  origin_y + ImGui::GetTextLineHeight() + 2.0f ), true );
        const ImVec2 ts = ImGui::CalcTextSize( text.c_str() );
        dl->AddText( ImVec2( std::max( x0, x1 - pad - ts.x ), origin_y ),
                     kTextSecondary, text.c_str() );
        dl->PopClipRect();
    }
}

// A thin horizontal scrollbar for the numeric columns. The name column is
// drawn outside this range, so only the table shifts. Returns true when a bar
// was needed; the caller reserves its height before creating the row child.
bool draw_column_hscrollbar( float width, float view_width, float content_width,
                             float &scroll, const char *id )
{
    const float fsize = std::max( 1.0f, ImGui::GetFontSize() );
    const float max_scroll = std::max( 0.0f, content_width - view_width );
    if( max_scroll <= 0.5f || view_width <= 1.0f || width <= 1.0f ) {
        scroll = 0.0f;
        return false;
    }
    scroll = std::max( 0.0f, std::min( scroll, max_scroll ) );
    const float h = std::max( 5.0f, fsize * 0.7f );
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton( id, ImVec2( width, h ) );
    const bool active = ImGui::IsItemActive();
    const bool hovered = ImGui::IsItemHovered();
    const float thumb_w = std::max( 2.0f * fsize, width * view_width / content_width );
    const float travel = std::max( 1.0f, width - thumb_w );
    if( active ) {
        scroll += ImGui::GetIO().MouseDelta.x * max_scroll / travel;
        scroll = std::max( 0.0f, std::min( scroll, max_scroll ) );
    }
    if( active || hovered ) {
        ImGui::SetMouseCursor( ImGuiMouseCursor_ResizeEW );
    }
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float thumb_x = p.x + scroll / max_scroll * travel;
    dl->AddRectFilled( p, ImVec2( p.x + width, p.y + h ),
                       IM_COL32( 38, 42, 38, 190 ), 2.0f );
    dl->AddRectFilled( ImVec2( thumb_x, p.y + 1.0f ),
                       ImVec2( thumb_x + thumb_w, p.y + h - 1.0f ),
                       active ? IM_COL32( 190, 205, 190, 230 ) :
                       hovered ? IM_COL32( 165, 180, 165, 210 ) :
                       IM_COL32( 125, 138, 125, 190 ), 2.0f );
    return true;
}

// Draw the header labels and the draggable separators at an absolute screen
// origin. The caller draws the name/title on the left before calling this.
void draw_column_headers( const column_layout &lay, std::vector<column_state> &state,
                          float origin_x, float origin_y, const char *id_prefix,
                          float &name_offset_units, float scroll_x,
                          const sort_spec &sort, const std::function<void( const std::string & )> &on_sort )
{
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float fsize = std::max( 1.0f, ImGui::GetFontSize() );
    const float line_h = ImGui::GetTextLineHeight();
    const float pad = 0.35f * fsize;
    const float view_left = origin_x + lay.start;
    const float view_right = origin_x + lay.right_limit;
    for( size_t i = 0; i < lay.widths.size(); ++i ) {
        const column_def *d = find_column_def( state[lay.state_index[i]].id );
        if( d == nullptr ) {
            continue;
        }
        const float cell_x0 = origin_x + lay.offsets[i] - scroll_x;
        const float cell_x1 = cell_x0 + lay.widths[i];
        if( cell_x1 <= view_left || cell_x0 >= view_right ) {
            continue;
        }
        const bool active = d->id == sort.column;
        std::string label = ui_txt( d->label );
        if( active ) {
            label += sort_arrow( sort.desc );
        }
        const ImVec2 ts = ImGui::CalcTextSize( label.c_str() );
        const float right = cell_x1 - pad;
        const float x = d->numeric ? right - ts.x : cell_x0 + pad;
        dl->PushClipRect( ImVec2( std::max( cell_x0, view_left ), origin_y ),
                          ImVec2( std::min( cell_x1, view_right ), origin_y + line_h + 2.0f ),
                          true );
        dl->AddText( ImVec2( std::max( std::max( cell_x0, view_left ), x ), origin_y ),
                     active ? IM_COL32( 214, 240, 208, 255 ) :
                     kTextSecondary, label.c_str() );
        dl->PopClipRect();
        const float button_x0 = std::max( cell_x0 + 3.0f, view_left );
        const float button_x1 = std::min( cell_x1 - 8.0f, view_right );
        if( button_x1 > button_x0 + 4.0f ) {
            ImGui::PushID( id_prefix );
            ImGui::PushID( d->id );
            ImGui::SetCursorScreenPos( ImVec2( button_x0, origin_y ) );
            ImGui::InvisibleButton( "##sort_click",
                                    ImVec2( button_x1 - button_x0, std::max( line_h, 2.0f ) ) );
            if( ImGui::IsItemHovered() ) {
                ImGui::SetMouseCursor( ImGuiMouseCursor_Hand );
            }
            if( ImGui::IsItemClicked() ) {
                on_sort( d->id );
            }
            ImGui::PopID();
            ImGui::PopID();
        }
    }
    // Separator between the name cell and the first numeric column. Dragging it
    // changes only the name width; the numeric table moves right/left with it.
    {
        const float x = origin_x + lay.start;
        ImGui::PushID( id_prefix );
        ImGui::PushID( "##name_sep" );
        ImGui::SetCursorScreenPos( ImVec2( x - 3.0f, origin_y ) );
        ImGui::InvisibleButton( "##name_sep_btn", ImVec2( 7.0f, std::max( line_h, 2.0f ) ) );
        const bool active = ImGui::IsItemActive();
        const bool hovered = ImGui::IsItemHovered();
        if( active ) {
            const float min_start = 8.0f * fsize;
            const float max_start = std::max( min_start, lay.right_limit - 4.0f * fsize );
            const float wanted = lay.start + ImGui::GetIO().MouseDelta.x;
            const float clamped = std::max( min_start, std::min( wanted, max_start ) );
            name_offset_units += ( clamped - lay.start ) / fsize;
            remember_column_state();
        }
        if( active || hovered ) {
            ImGui::SetMouseCursor( ImGuiMouseCursor_ResizeEW );
        }
        dl->AddLine( ImVec2( x, origin_y ), ImVec2( x, origin_y + line_h ),
                     active ? IM_COL32( 210, 230, 210, 255 ) :
                     hovered ? IM_COL32( 170, 190, 170, 220 ) :
                     IM_COL32( 96, 108, 96, 190 ), 1.0f );
        ImGui::PopID();
        ImGui::PopID();
    }
    // Every column has a right separator, including the last one. The table may
    // now be wider than the pane; the scrollbar moves the visible window instead
    // of shrinking columns, so only separators inside the viewport are created.
    float x = origin_x + lay.start - scroll_x;
    for( size_t i = 0; i < lay.widths.size(); ++i ) {
        x += lay.widths[i];
        if( x < view_left - 3.0f || x > view_right + 3.0f ) {
            continue;
        }
        ImGui::PushID( static_cast<int>( i ) + 500 );
        ImGui::PushID( id_prefix );
        ImGui::SetCursorScreenPos( ImVec2( x - 3.0f, origin_y ) );
        ImGui::InvisibleButton( "##col_sep", ImVec2( 7.0f, std::max( line_h, 2.0f ) ) );
        const bool active = ImGui::IsItemActive();
        const bool hovered = ImGui::IsItemHovered();
        if( active ) {
            const int si = lay.state_index[i];
            const column_def *d = find_column_def( state[si].id );
            const float min_units = d != nullptr ? d->min_units : 1.0f;
            const float wanted = state[si].width_units + ImGui::GetIO().MouseDelta.x / fsize;
            state[si].width_units = std::max( min_units, wanted );
            remember_column_state();
        }
        if( active || hovered ) {
            ImGui::SetMouseCursor( ImGuiMouseCursor_ResizeEW );
        }
        dl->AddLine( ImVec2( x, origin_y ), ImVec2( x, origin_y + line_h ),
                     active ? IM_COL32( 210, 230, 210, 255 ) :
                     hovered ? IM_COL32( 170, 190, 170, 220 ) :
                     IM_COL32( 96, 108, 96, 160 ), 1.0f );
        ImGui::PopID();
        ImGui::PopID();
    }
}


void draw_name_sort_button( float x0, float x1, float y, float h, const char *id,
                              const std::function<void()> &on_sort )
{
    const float button_x0 = x0 + 2.0f;
    const float button_x1 = x1 - 8.0f;
    if( button_x1 <= button_x0 + 4.0f ) {
        return;
    }
    ImGui::PushID( id );
    ImGui::SetCursorScreenPos( ImVec2( button_x0, y ) );
    ImGui::InvisibleButton( "##name_sort_click",
                            ImVec2( button_x1 - button_x0, std::max( h, 2.0f ) ) );
    if( ImGui::IsItemHovered() ) {
        ImGui::SetMouseCursor( ImGuiMouseCursor_Hand );
    }
    if( ImGui::IsItemClicked() ) {
        on_sort();
    }
    ImGui::PopID();
}

struct nearby_slot {
    int row = -1;       // rows[] index of the container itself
    int tile = -1;      // 0..8
    int count = 0;      // items inside, nested ones included
    float used_l = 0.0f;
    float cap_l = 0.0f;
    bool has_capacity = false;
    bool full = false;
    std::string name;
    // Cargo storage on a vehicle part is not an item; `row` points at a synthetic
    // cargo row and this flag says "dropping here means dropping onto that tile,
    // which the vehicle's cargo part then absorbs".
    bool is_cargo = false;
};

std::string row_collapse_key( const row &r )
{
    return "r:" + std::to_string( r.group ) + ":" + std::to_string( r.depth ) + ":" + r.name_plain;
}

std::string group_collapse_key( int group_id, const std::string &name )
{
    return "r:" + std::to_string( group_id ) + ":0:" + name;
}

// A primary container is a top-level worn/carried/held item that has storage:
// actual containers plus clothing with CONTAINER pockets. Nested containers and
// ground items are deliberately excluded from the icon bar.
bool is_primary_container( const item &it )
{
    if( it.is_container() ) {
        return true;
    }
    for( const item_pocket *p : it.get_all_contained_pockets() ) {
        if( p != nullptr && p->is_type( pocket_type::CONTAINER ) ) {
            return true;
        }
    }
    return false;
}

// One flat row of a container tree. Categories are flat by design (docs/20 §3.2):
// everything a container holds goes into its own category, not under a tree node.
struct flat_item {
    const item *it = nullptr;
    item_location loc;
    int depth = 0;
};

// Walk an item and everything inside it. NO_UNLOAD contents stay hidden: battery
// charge and cash-card balance are status of the parent, not items to handle
// (docs/16 §3.2). Kept for the 3B slot work and any future flat consumers.
[[maybe_unused]] void collect_flat( const item &it, const item_location &loc, int depth,
                                    std::vector<flat_item> &out )
{
    out.push_back( flat_item{ &it, loc, depth } );
    if( it.has_flag( flag_NO_UNLOAD ) ) {
        return;
    }
    for( const item *c : it.all_items_top() ) {
        if( c != nullptr ) {
            collect_flat( *c, item_location( loc, const_cast<item *>( c ) ), depth + 1, out );
        }
    }
}

// Stable-ish icon identity for persistence: type plus inventory letter. Exact
// instance ids are not used yet (docs/20 §5.5 keeps that optional).
std::string icon_persist_key( const row &r )
{
    if( r.it == nullptr ) {
        return std::string();
    }
    return r.it->typeId().str() + "#" +
           std::to_string( static_cast<int>( static_cast<unsigned char>( r.it->invlet ) ) );
}


struct inv_group {
    std::string name;
    // ITEM_CATEGORY id for groups that mirror the vanilla classification; empty
    // for the ground group. Used as the collapse key so mods cannot collide.
    std::string cat_id;
    item_location container;
    int tier = 3;
    bool nearby = false;
    float used_l = 0.0f;
    float cap_l = 0.0f;
    float used_kg = 0.0f;
    float cap_kg = 0.0f;
    bool has_weight_limit = false;
    bool has_capacity = false;
    std::vector<int> rows;
};

struct equip_row {
    bool is_group = false;
    std::string label;
    item_location loc;
    const item *it = nullptr;
    int worn_index = -1;
    bodypart_id bp;
    bool has_bp = false;
    std::vector<span> spans;
    std::string name_plain;
    std::string layer_tag;
    bool lifted = false;
};

struct struct_row {
    int row_index = -1;
    std::string name;
    std::string key;
    int depth = 0;
    bool expandable = false;
    bool is_pocket = false;
    float used_l = 0.0f;
    float cap_l = 0.0f;
    float used_kg = 0.0f;
    float cap_kg = 0.0f;
    bool has_weight_limit = false;
    bool has_capacity = false;
};

struct drag_data {
    int src_pane = 0;
    int src_index = 0;
    int dst_pane = 0;
    int dst_index = 0;
    // Ground cell (0..8) when the third pane's strip is the destination. -1 means
    // "whatever the pane is currently pointed at".
    int dst_tile = -1;
    std::string dst_bp_id;
    bool pending = false;
    bool ctrl = false;
    // Set only by drop targets that mean "the floor here", such as the ground row
    // at the top of a tile view or the all-nine switch. A plain 3x3 cell is not a
    // floor target when the tile has a container (docs/20 §5.10).
    bool force_ground = false;
    // True when the row the drag started on is part of the current multi-selection.
    // Dragging an unselected row must move only that row; otherwise a stale box
    // selection would silently move unrelated items (P3.3).
    bool src_selected = false;
};

// Ordered destination for a nearby transfer (docs/20 §5.10). `cargo` targets
// have no item_location: the vehicle part is reached by dropping onto its tile.
struct transfer_target {
    item_location container;
    int tile = -1;
    bool cargo = false;
    float free_l = 0.0f;
};

struct operation {
    enum class kind { none, insert, drop, pickup, wear, takeoff, wield, use, reload, reorder, change_side, transfer } k = kind::none;
    std::vector<item_location> items;
    // Optional per-item quantities, parallel to items. Empty means every item
    // uses quantity; zero means the whole stack for that item.
    std::vector<int> quantities;
    item_location dest;
    // Ordered destinations for kind::transfer. Empty with force_ground means the
    // picked items are dropped on the floor instead.
    std::vector<transfer_target> targets;
    bool pickup_first = false;
    int quantity = 0;
    // Ground cell for a drop. -1 means "at your feet", which is what the plain
    // drop command does; 0..8 aims at one of the nine tiles around the player.
    int drop_tile = -1;
    // Put the item on the ground even if a vehicle cargo part would absorb it
    // (docs/20 P2.3). A grid cell is "the ground", so it sets this; a cargo slot
    // deliberately does not.
    bool force_ground = false;
    int worn_from = -1;
    int worn_to = -1;
    std::string method;
    std::string label;
};

constexpr const char *DRAG_PAYLOAD = "UI_SHELL_ROW";

const char *primary_name( const item &it, bool expandable, bool worn )
{
    if( worn ) {
        return ui_txt( "Take off" );
    }
    if( it.is_armor() ) {
        return ui_txt( "Wear" );
    }
    if( it.type->has_use() || it.has_relic_activation() ) {
        return ui_txt( "Use" );
    }
    if( it.is_gun() || it.is_tool() || it.is_magazine() || it.is_melee() ) {
        return ui_txt( "Wield" );
    }
    if( expandable ) {
        return ui_txt( "Unfold" );
    }
    return ui_txt( "View" );
}

// Settings > Keys: the new settings screen lists
// only the modern UI's own actions. The vanilla keymap is not touched, so the
// original settings screen keeps working when the shell is switched off.
// Shared page keys are rebound in both page contexts; otherwise Tab would move
// only one of the two pages.
struct ui_key_row {
    const char *group;    // English msgid for ui_txt()
    const char *action;   // action id from data/raw/keybindings.json
    const char *contexts; // comma separated input contexts to rebind
};

const ui_key_row ui_key_rows[] = {
    { "Shared", "UI_SHELL_NEXT_PAGE", "UI_SHELL_INV,UI_SHELL_CHAR" },
    { "Shared", "UI_SHELL_PREV_PAGE", "UI_SHELL_INV,UI_SHELL_CHAR" },
    { "Character page", "UI_SHELL_USE_ITEM", "UI_SHELL_CHAR" },
    { "Character page", "UI_SHELL_BODYGRAPH", "UI_SHELL_CHAR" },
    { "Character page", "UI_SHELL_TRAIT_VARIANT", "UI_SHELL_CHAR" },
    { "Character page", "UI_SHELL_CUSTOMIZE", "UI_SHELL_CHAR" },
    { "Character page", "UI_SHELL_STAT_UPGRADE", "UI_SHELL_CHAR" },
    { "Character page", "UI_SHELL_ARMOR_SPRITE", "UI_SHELL_CHAR" },
    { "World", "UI_SHELL_CELL_KEY", "DEFAULTMODE" },
    { "World", "UI_SHELL_CELL_KEY_MENU", "DEFAULTMODE" },
    { "World", "UI_SHELL_SELF_KEY", "DEFAULTMODE" },
    { "Hotbar", "UI_SHELL_HOTBAR_1", "DEFAULTMODE" },
    { "Hotbar", "UI_SHELL_HOTBAR_2", "DEFAULTMODE" },
    { "Hotbar", "UI_SHELL_HOTBAR_3", "DEFAULTMODE" },
    { "Hotbar", "UI_SHELL_HOTBAR_4", "DEFAULTMODE" },
    { "Hotbar", "UI_SHELL_HOTBAR_5", "DEFAULTMODE" },
    { "Hotbar", "UI_SHELL_HOTBAR_6", "DEFAULTMODE" },
    { "Hotbar", "UI_SHELL_HOTBAR_7", "DEFAULTMODE" },
    { "Hotbar", "UI_SHELL_HOTBAR_8", "DEFAULTMODE" },
    { "Hotbar", "UI_SHELL_HOTBAR_9", "DEFAULTMODE" },
    { "Hotbar", "UI_SHELL_HOTBAR_0", "DEFAULTMODE" },
    { "Craft page", "UI_SHELL_CRAFT_CRAFTER", "UI_SHELL_INV" },
    { "Craft page", "UI_SHELL_CRAFT_MARK_READ", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_USE", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_CONTEXT", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_FOCUS_LEFT", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_FOCUS_RIGHT", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_REORDER", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_SORT_LAYER", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_TOGGLE_EQUIP", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_DRAG_MODE", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_POCKET_DETAIL", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_SORT", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_FOCUS_FILTER", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_DROP", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_DROP_ALL", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_QUANTITY", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_COMPARE", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_CHANGE_SIDE", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_HIDE", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_SAVE_DEFAULT", "UI_SHELL_INV" },
    { "Inventory page", "UI_SHELL_ITEMS_DEFAULT", "UI_SHELL_INV" },
};

constexpr int ui_key_row_count =
    static_cast<int>( sizeof( ui_key_rows ) / sizeof( ui_key_rows[0] ) );

std::vector<std::string> ui_key_contexts( const char *contexts )
{
    std::vector<std::string> out;
    std::string current;
    for( const char *p = contexts; *p != '\0'; ++p ) {
        if( *p == ',' ) {
            if( !current.empty() ) {
                out.push_back( current );
            }
            current.clear();
        } else {
            current.push_back( *p );
        }
    }
    if( !current.empty() ) {
        out.push_back( current );
    }
    return out;
}

std::string ui_key_label( const ui_key_row &row )
{
    const std::vector<std::string> contexts = ui_key_contexts( row.contexts );
    if( contexts.empty() ) {
        return row.action;
    }
    input_context ctxt( contexts.front() );
    std::string name = ctxt.get_action_name( row.action );
    if( name.empty() ) {
        return row.action;
    }
    // keybindings.json names carry a page prefix ("新版背包：…"); the Keys tab
    // is already grouped by page, so show only the action part.
    const std::string sep = "：";
    const size_t pos = name.find( sep );
    if( pos != std::string::npos ) {
        name = name.substr( pos + sep.size() );
    }
    return name;
}

std::string ui_key_text( const ui_key_row &row )
{
    std::vector<std::string> names;
    for( const std::string &context : ui_key_contexts( row.contexts ) ) {
        const std::vector<input_event> &events =
            inp_mngr.get_input_for_action( row.action, context );
        for( const input_event &ev : events ) {
            const std::string name =
                inp_mngr.get_keyname( ev.get_first_input(), ev.type, true );
            if( !name.empty() &&
                std::find( names.begin(), names.end(), name ) == names.end() ) {
                names.push_back( name );
            }
        }
    }
    if( names.empty() ) {
        return ui_txt( "unbound" );
    }
    std::string text;
    for( size_t i = 0; i < names.size(); ++i ) {
        if( i > 0 ) {
            text += " / ";
        }
        text += names[i];
    }
    return text;
}

void ui_rebind_key( const ui_key_row &row, const input_event &event )
{
    for( const std::string &context : ui_key_contexts( row.contexts ) ) {
        inp_mngr.ui_hub_rebind( row.action, context, event );
    }
    // Persist as config/keybindings.json. Running contexts read the live map,
    // so the change applies without reloading the shell.
    inp_mngr.save();
}

// ---------------------------------------------------------------------------
// Keys page: current-page action list, multi-key chips and profile controls.
// ---------------------------------------------------------------------------

struct key_chip_view {
    input_event event;
    std::string label;
    std::vector<std::string> conflicts;
};

struct key_row_view {
    std::string section;
    std::string action;
    std::string label;
    std::vector<std::string> contexts;
    std::vector<key_chip_view> chips;
    bool modern = false;
};

struct key_pending_change {
    bool active = false;
    bool add = false;
    std::string action;
    std::vector<std::string> contexts;
    input_event old_event;
    std::string old_token; // physical key + modifiers; covers char/key_code duplicates
};

// A navigation entry in the standalone keybinding screen.  Page groups carry
// both the modern context and the original page context; the remaining original
// contexts are listed one by one so every loaded binding is reachable.
struct key_group {
    std::string label;
    std::string original_context;
    std::string modern_context;
    std::string modern_group;
};

static std::string page_original_context( hub::page p )
{
    switch( p ) {
        case hub::page::inventory:
            return "INVENTORY";
        case hub::page::character:
            return "PLAYER_INFO";
        case hub::page::craft:
            return "CRAFTING";
        case hub::page::construct:
            return "CONSTRUCTION";
        case hub::page::map:
            return "OVERMAP";
        case hub::page::mission:
            return "default";
        case hub::page::faction:
            return "FACTION_MANAGER";
        case hub::page::help:
            return "DISPLAY_HELP";
        case hub::page::keys:
            return std::string();
    }
    return std::string();
}

static std::string page_modern_context( hub::page p )
{
    switch( p ) {
        case hub::page::inventory:
        case hub::page::craft:
            return "UI_SHELL_INV";
        case hub::page::character:
            return "UI_SHELL_CHAR";
        default:
            return std::string();
    }
}

static const char *page_modern_group( hub::page p )
{
    switch( p ) {
        case hub::page::inventory:
            return "Inventory page";
        case hub::page::character:
            return "Character page";
        case hub::page::craft:
            return "Craft page";
        default:
            return nullptr;
    }
}

static std::string key_event_label( const input_event &event )
{
    const std::string name = inp_mngr.get_keyname( event.get_first_input(), event.type, true );
    return name.empty() ? "?" : name;
}

static std::string key_action_label( const std::string &context, const std::string &action )
{
    input_context ctxt( context );
    std::string name = ctxt.get_action_name( action );
    if( name.empty() ) {
        name = action;
    }
    const std::string sep = "：";
    const size_t pos = name.find( sep );
    if( pos != std::string::npos ) {
        name = name.substr( pos + sep.size() );
    }
    return name;
}

static std::string key_chip_token( const input_event &event, const std::string &label )
{
    std::string token = label;
    for( char &c : token ) {
        c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
    }
    // BACKTAB is the character form of shift+TAB; the key_code form says
    // TAB plus a shift modifier.  Treat both as one physical key.
    if( token == "backtab" ) {
        token = "tab|shift";
    } else {
        for( const keymod_t mod : event.modifiers ) {
            switch( mod ) {
                case keymod_t::ctrl:
                    token += "|ctrl";
                    break;
                case keymod_t::alt:
                    token += "|alt";
                    break;
                case keymod_t::shift:
                    token += "|shift";
                    break;
            }
        }
    }
    return token;
}

static void fill_key_chips( key_row_view &row )
{
    row.chips.clear();
    std::vector<input_event> seen;
    std::vector<std::string> seen_tokens;
    for( const std::string &context : row.contexts ) {
        const std::vector<input_event> &events =
            inp_mngr.get_input_for_action( row.action, context );
        for( const input_event &event : events ) {
            if( std::find( seen.begin(), seen.end(), event ) != seen.end() ) {
                continue;
            }
            seen.push_back( event );
            key_chip_view chip;
            chip.event = event;
            chip.label = key_event_label( event );
            // keybindings.json stores keyboard_char and keyboard_code variants
            // of the same physical key; showing both reads as a duplicate.  The
            // token is also what apply_key_pending uses to replace every variant.
            const std::string token = key_chip_token( event, chip.label );
            if( chip.label != "?" &&
                std::find( seen_tokens.begin(), seen_tokens.end(), token ) != seen_tokens.end() ) {
                continue;
            }
            seen_tokens.push_back( token );
            const std::vector<std::string> conflicts =
                inp_mngr.conflicting_actions( event, context, row.action );
            for( const std::string &conflict : conflicts ) {
                if( std::find( chip.conflicts.begin(), chip.conflicts.end(), conflict ) ==
                    chip.conflicts.end() ) {
                    chip.conflicts.push_back( conflict );
                }
            }
            row.chips.push_back( chip );
        }
    }
}

static std::vector<key_row_view> build_key_rows( hub::page page )
{
    std::vector<key_row_view> rows;
    const std::string modern_context = page_modern_context( page );
    const char *modern_group = page_modern_group( page );

    if( !modern_context.empty() ) {
        for( int i = 0; i < ui_key_row_count; ++i ) {
            const ui_key_row &src = ui_key_rows[i];
            if( modern_group != nullptr && std::strcmp( src.group, modern_group ) != 0 &&
                std::strcmp( src.group, "Shared" ) != 0 ) {
                continue;
            }
            bool context_matches = false;
            for( const std::string &context : ui_key_contexts( src.contexts ) ) {
                if( context == modern_context ) {
                    context_matches = true;
                    break;
                }
            }
            if( !context_matches ) {
                continue;
            }
            key_row_view row;
            row.section = src.group;
            row.action = src.action;
            row.contexts.push_back( modern_context );
            row.label = ui_key_label( src );
            row.modern = true;
            fill_key_chips( row );
            rows.push_back( row );
        }
    }

    const std::string vanilla_context = page_original_context( page );
    if( !vanilla_context.empty() ) {
        std::vector<std::string> ids = inp_mngr.get_action_ids( vanilla_context );
        if( vanilla_context == "default" ) {
            static const std::set<std::string> mission_actions = {
                "UP", "DOWN", "LEFT", "RIGHT", "PAGE_UP", "PAGE_DOWN",
                "HOME", "END", "NEXT_TAB", "PREV_TAB", "SELECT", "MOUSE_MOVE",
                "CONFIRM", "HELP_KEYBINDINGS", "QUIT"
            };
            ids.erase( std::remove_if( ids.begin(), ids.end(), []( const std::string &id ) {
                return mission_actions.find( id ) == mission_actions.end();
            } ), ids.end() );
        }
        std::sort( ids.begin(), ids.end(), [&]( const std::string &a, const std::string &b ) {
            return key_action_label( vanilla_context, a ) < key_action_label( vanilla_context, b );
        } );
        for( const std::string &action : ids ) {
            if( action == "ANY_INPUT" || action == "COORDINATE" ) {
                continue;
            }
            key_row_view row;
            row.section = "Vanilla";
            row.action = action;
            row.contexts.push_back( vanilla_context );
            row.label = key_action_label( vanilla_context, action );
            row.modern = false;
            fill_key_chips( row );
            rows.push_back( row );
        }
    }
    return rows;
}

static bool key_context_has_action( const std::string &context, const std::string &action )
{
    const std::vector<std::string> ids = inp_mngr.get_action_ids( context );
    return std::find( ids.begin(), ids.end(), action ) != ids.end();
}

// 键位页左栏显示的是给玩家看的名字，不是上下文 id（docs/58 §7.6）。
// 未列出的上下文退回 id 本身，至少不会显示成空白。
static const char *context_display_name( const std::string &id )
{
    static const std::pair<const char *, const char *> names[] = {
        { "DEFAULTMODE", "World" },
        { "UI_SHELL_INV", "Inventory page" },
        { "UI_SHELL_CHAR", "Character page" },
        { "UI_SHELL_CELL", "World cell menu" },
        { "INVENTORY", "Item picker" },
        { "ITEM_ACTIONS", "Item actions" },
        { "LOOK", "Look around" },
        { "PICKUP", "Pick up" },
        { "TARGET", "Targeting" },
        { "OVERMAP", "Overmap" },
        { "OVERMAP_EDITOR", "Overmap editor" },
        { "OVERMAP_NOTES", "Overmap notes" },
        { "VEHICLE", "Vehicle parts" },
        { "VEH_INTERACT", "Vehicle interaction" },
        { "MEDICAL", "Medical" },
        { "AUTO_PICKUP", "Auto pickup" },
        { "SAFEMODE", "Safe mode" },
        { "ZONES_MANAGER", "Zones" },
        { "DIARY", "Diary" },
        { "FACTIONS", "Faction camp" },
        { "FACTION_MANAGER", "Faction manager" },
        { "NEW_CHAR_DESCRIPTION", "Character description" },
        { "NEW_CHAR_PROFESSIONS", "Professions" },
        { "NEW_CHAR_SCENARIOS", "Scenarios" },
        { "NEW_CHAR_SKILLS", "Skills" },
        { "NEW_CHAR_TRAITS", "Traits" },
        { "OPTIONS", "Options" },
        { "WORLDGEN_CONFIRM_DIALOG", "World settings" },
        { "SPELL_MENU", "Spell menu" },
        { "EXTENDED_DESCRIPTION", "Item info" },
        { "LOAD_DELETE_CANCEL", "Load / delete" },
        { "LIST_ITEMS", "Item list" },
        { "LIST_MONSTERS", "Monster list" },
        { "AUTO_NOTES", "Map notes" },
        { "APP_INTERACT", "Appliance" },
        { "CALENDAR_UI", "Calendar" },
        { "CARAVAN", "Caravan" },
        { "COLORS", "Colors" },
        { "DEFENSE_SETUP", "Defense setup" },
        { "DIALOGUE_CHOOSE_RESPONSE", "Dialogue reply" },
        { "EDITMAP", "Map editor" },
        { "EDITMAP_FEATURE", "Map editor (features)" },
        { "EDITMAP_SHAPE", "Map editor (shapes)" },
        { "FRIENDS_ME_CANCEL", "Friend confirm" },
        { "LIGHTSON", "Light source" },
        { "MAIN_MENU", "Main menu" },
        { "MA_DETAILS_UI", "Martial art details" },
        { "MODMANAGER_DIALOG", "Mod manager" },
        { "PANEL_MGMT", "Panels" },
        { "PICK_WORLD_DIALOG", "World picker" },
        { "PROFICIENCY_WINDOW", "Proficiencies" },
        { "SCORES_UI", "Scores" },
        { "SCROLLABLE_TEXT", "Scrolling text" },
        { "SOKOBAN", "Sokoban" },
        { "STRING_EDITOR", "Text editor" },
        { "STRING_INPUT", "Text input" },
        { "VENDING_MACHINE", "Vending machine" },
        { "WISH_ITEM", "Debug wish" },
        { "DEBUG_SPELLS", "Debug spells" },
        { "MINESWEEPER", "Minesweeper" },
        { "YESNO", "Yes / no" },
        { "YESNOQUIT", "Yes / no (quit)" },
        { "YES_NO_ALWAYS_NEVER", "Yes / no (always)" },
        { "YES_QUERY", "Yes query" },
        { "POPUP_WAIT", "Wait popup" },
        { "CANCEL_ACTIVITY_OR_IGNORE_QUERY", "Activity query" },
        { "default", "Fallback" },
    };
    for( const std::pair<const char *, const char *> &entry : names ) {
        if( id == entry.first ) {
            return ui_txt( entry.second );
        }
    }
    return id.c_str();
}

// 已被新页面整体替代的页面上下文（docs/58 §7.6）：按键没有意义，左栏不再列。
// 注意这些上下文在关掉现代 UI 时仍然有效，所以只影响这一页的显示。
static bool key_context_replaced( const std::string &id )
{
    static const std::set<std::string> replaced = {
        "ADVANCED_INVENTORY", "CRAFTING", "CONSTRUCTION", "PLAYER_INFO",
        "BIONICS", "MUTATIONS", "MELEE_STYLE_PICKER", "SORT_ARMOR",
        "DISPLAY_HELP", "HELP_KEYBINDINGS",
    };
    return replaced.count( id ) != 0;
}

// The modern UI keeps two input contexts.  Shared actions are bound in both;
// a row keeps all contexts so editing it from either page changes both copies.
static std::vector<std::string> key_modern_contexts_for_action(
    const std::string &action, const std::string &primary )
{
    std::vector<std::string> out;
    const auto add = [&out, &action]( const std::string &context ) {
        if( key_context_has_action( context, action ) &&
            std::find( out.begin(), out.end(), context ) == out.end() ) {
            out.push_back( context );
        }
    };
    add( primary );
    for( int i = 0; i < ui_key_row_count; ++i ) {
        const ui_key_row &src = ui_key_rows[i];
        if( src.action != action ) {
            continue;
        }
        for( const std::string &context : ui_key_contexts( src.contexts ) ) {
            add( context );
        }
    }
    add( "UI_SHELL_INV" );
    add( "UI_SHELL_CHAR" );
    return out;
}

static std::vector<key_row_view> build_context_rows( const std::string &context )
{
    std::vector<key_row_view> rows;
    std::vector<std::string> ids = inp_mngr.get_action_ids( context );
    ids.erase( std::remove_if( ids.begin(), ids.end(), []( const std::string &id ) {
        return id == "ANY_INPUT" || id == "COORDINATE";
    } ), ids.end() );
    std::sort( ids.begin(), ids.end(), [&]( const std::string &a, const std::string &b ) {
        return key_action_label( context, a ) < key_action_label( context, b );
    } );
    for( const std::string &action : ids ) {
        key_row_view row;
        row.section = "Original";
        row.action = action;
        row.contexts.push_back( context );
        row.label = key_action_label( context, action );
        row.modern = false;
        fill_key_chips( row );
        rows.push_back( row );
    }
    return rows;
}

static std::vector<key_group> build_key_groups()
{
    std::vector<key_group> groups;
    std::set<std::string> used;
    // 世界层最常用，放第一位（用户 m03396）：默认选中它，开页即可看到行走/拾取/开火等。
    {
        key_group world;
        world.label = ui_txt( "World" );
        world.original_context = "DEFAULTMODE";
        used.insert( "DEFAULTMODE" );
        groups.push_back( std::move( world ) );
    }
    for( const hub::page p : hub::order() ) {
        key_group group;
        group.label = hub::name( p );
        group.original_context = page_original_context( p );
        group.modern_context = page_modern_context( p );
        const char *modern_group = page_modern_group( p );
        if( modern_group != nullptr ) {
            group.modern_group = modern_group;
        }
        if( !group.original_context.empty() ) {
            used.insert( group.original_context );
        }
        if( !group.modern_context.empty() ) {
            used.insert( group.modern_context );
        }
        groups.push_back( std::move( group ) );
    }
    // Every remaining context gets its own entry.  Page groups above only cover
    // the contexts the shell pages own; vehicle, advanced inventory, dialogs and
    // the other native screens must still be reachable here.
    for( const std::string &context : inp_mngr.get_context_ids() ) {
        if( used.find( context ) != used.end() ) {
            continue;
        }
        if( key_context_replaced( context ) ) {
            continue;
        }
        key_group group;
        group.label = context_display_name( context );
        group.original_context = context;
        groups.push_back( std::move( group ) );
    }
    return groups;
}

static std::vector<key_row_view> build_key_rows_for_group( const key_group &group )
{
    std::vector<key_row_view> rows;
    if( !group.modern_context.empty() ) {
        std::set<std::string> added;
        for( int i = 0; i < ui_key_row_count; ++i ) {
            const ui_key_row &src = ui_key_rows[i];
            if( !key_context_has_action( group.modern_context, src.action ) ) {
                continue;
            }
            std::vector<std::string> contexts;
            for( const std::string &context : ui_key_contexts( src.contexts ) ) {
                if( key_context_has_action( context, src.action ) ) {
                    contexts.push_back( context );
                }
            }
            if( contexts.empty() ) {
                contexts = key_modern_contexts_for_action( src.action, group.modern_context );
            }
            key_row_view row;
            row.section = src.group;
            row.action = src.action;
            row.contexts = std::move( contexts );
            row.label = ui_key_label( src );
            row.modern = true;
            fill_key_chips( row );
            rows.push_back( std::move( row ) );
            added.insert( src.action );
        }
        for( const std::string &action : inp_mngr.get_action_ids( group.modern_context ) ) {
            if( added.find( action ) != added.end() || action == "ANY_INPUT" ||
                action == "COORDINATE" ) {
                continue;
            }
            key_row_view row;
            row.section = group.modern_group.empty() ? "Modern UI" : group.modern_group;
            row.action = action;
            row.contexts = key_modern_contexts_for_action( action, group.modern_context );
            row.label = key_action_label( group.modern_context, action );
            row.modern = true;
            fill_key_chips( row );
            rows.push_back( std::move( row ) );
        }
    }
    if( !group.original_context.empty() ) {
        std::vector<key_row_view> original = build_context_rows( group.original_context );
        rows.insert( rows.end(), original.begin(), original.end() );
    }
    return rows;
}

static void apply_key_pending( const key_pending_change &pending, const input_event *event,
                               bool remove )
{
    const auto same_key = [&pending]( const input_event &ev ) {
        if( !pending.old_token.empty() ) {
            return key_chip_token( ev, key_event_label( ev ) ) == pending.old_token;
        }
        return ev == pending.old_event;
    };
    for( const std::string &context : pending.contexts ) {
        std::vector<input_event> events = inp_mngr.get_input_for_action( pending.action, context );
        if( remove ) {
            events.erase( std::remove_if( events.begin(), events.end(), same_key ),
                          events.end() );
        } else if( pending.add ) {
            if( event != nullptr && std::find( events.begin(), events.end(), *event ) == events.end() ) {
                events.push_back( *event );
            }
        } else {
            // A key label can cover two stored events (keyboard_char and
            // keyboard_code).  Replace the whole group so no stale alternate
            // remains and the row does not grow a duplicate.
            std::vector<input_event> next;
            bool placed = false;
            for( const input_event &ev : events ) {
                if( same_key( ev ) ) {
                    if( !placed && event != nullptr ) {
                        next.push_back( *event );
                        placed = true;
                    }
                } else {
                    next.push_back( ev );
                }
            }
            if( !placed && event != nullptr ) {
                next.push_back( *event );
            }
            events = std::move( next );
        }
        inp_mngr.set_input_events( pending.action, context, events );
    }
    // Every edit is written immediately (user m08104 option A).  If the active
    // profile is still the read-only default this creates the user copy first.
    inp_mngr.save();
}

static std::vector<std::string> list_key_presets()
{
    std::vector<std::string> names;
    const cata_path dir = PATH_INFO::keybindings_presets_dir();
    std::error_code ec;
    const std::filesystem::path root = dir.get_unrelative_path();
    if( !std::filesystem::is_directory( root, ec ) ) {
        return names;
    }
    for( const std::filesystem::directory_entry &entry :
         std::filesystem::directory_iterator( root, ec ) ) {
        if( !entry.is_regular_file( ec ) ) {
            continue;
        }
        if( entry.path().extension() == ".json" ) {
            names.push_back( entry.path().stem().u8string() );
        }
    }
    std::sort( names.begin(), names.end() );
    return names;
}

static std::string safe_key_preset_name( std::string name )
{
    for( char &ch : name ) {
        if( ch == '\\' || ch == '/' || ch == ':' || ch == '*' || ch == '?' ||
            ch == '"' || ch == '<' || ch == '>' || ch == '|' ) {
            ch = '_';
        }
    }
    while( !name.empty() && ( name.front() == ' ' || name.front() == '.' ) ) {
        name.erase( name.begin() );
    }
    while( !name.empty() && name.back() == ' ' ) {
        name.pop_back();
    }
    return name.empty() ? "custom" : name;
}

static cata_path key_preset_path( const std::string &name )
{
    return PATH_INFO::keybindings_presets_dir() / ( safe_key_preset_name( name ) + ".json" );
}

static bool apply_key_preset( const std::string &name, bool modern )
{
    const cata_path preset = key_preset_path( name );
    if( !file_exist( preset ) ) {
        return false;
    }
    const cata_path user = modern ? PATH_INFO::user_keybindings_shell() : PATH_INFO::user_keybindings();
    if( preset.generic_u8string() == user.generic_u8string() ) {
        inp_mngr.reload_profile( modern, true );
        return true;
    }
    std::error_code ec;
    std::filesystem::create_directories( user.get_unrelative_path().parent_path(), ec );
    std::filesystem::copy_file( preset.get_unrelative_path(), user.get_unrelative_path(),
                                std::filesystem::copy_options::overwrite_existing, ec );
    if( ec ) {
        return false;
    }
    inp_mngr.reload_profile( modern, true );
    return true;
}

static bool save_key_preset( const std::string &name )
{
    const cata_path dir = PATH_INFO::keybindings_presets_dir();
    std::error_code ec;
    std::filesystem::create_directories( dir.get_unrelative_path(), ec );
    return inp_mngr.save_profile_to( key_preset_path( name ) );
}

} // namespace

class shell_panel : public cataimgui::window
{
    public:
        explicit shell_panel( hub::page initial_page )
            : cataimgui::window( ui_txt( "Modern UI" ),
                                 ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoTitleBar |
                                 ImGuiWindowFlags_NoScrollbar |
                                 ImGuiWindowFlags_NoScrollWithMouse, false, true ),
              page_( initial_page ) {
            // manual_window lets the player move and resize the panel. The rect is
            // remembered per save file (uistate.json); default bounds apply if unset.
            load_manual_bounds();
            load_column_ratios();
            if( initial_page != hub::page::keys && initial_page != hub::page::vehicle ) {
                rebuild();
            }
        }

        cataimgui::bounds get_bounds() override {
            if( page_ == hub::page::keys ) {
                // The standalone keybinding screen is a full-screen editor, not
                // a page inside the inventory window.
                const ImVec2 size = ImGui::GetIO().DisplaySize;
                return { 0.0f, 0.0f, size.x, size.y };
            }
            // A manually dragged rect overrides the page default.
            if( g_manual_bounds_valid ) {
                return g_manual_bounds;
            }
            return page_ == hub::page::vehicle ? default_vehicle_bounds() : default_shell_bounds();
        }

        void draw() override {
            // The construction page keeps the map strip live: the window itself
            // is transparent there while the sheet child stays opaque.
            const bool map_page = page_ == hub::page::construct;
            ImGui::PushStyleColor( ImGuiCol_WindowBg,
                                   ImVec4( 0.035f, 0.033f, 0.030f, map_page ? 0.0f : 1.0f ) );
            ImGui::PushStyleColor( ImGuiCol_ChildBg,  ImVec4( 0.055f, 0.052f, 0.048f, 1.0f ) );
            ImGui::PushStyleColor( ImGuiCol_PopupBg,  ImVec4( 0.060f, 0.055f, 0.050f, 1.0f ) );
            // The shipped imgui_style.json has an empty colour table with
            // inherit_base_colors off, so every ImGuiCol_* falls back to ImGui's
            // StyleColorsDark(). The shell owns its greys: TextDisabled is the 140
            // unavailable tone; helper text that is merely secondary uses text_meta.
            ImGui::PushStyleColor( ImGuiCol_TextDisabled, ImVec4( 0.549f, 0.549f, 0.549f, 1.0f ) );
            if( map_page ) {
                // The live map redraws behind the window.  StyleColorsDark's
                // border and resize grip are partly transparent, so their
                // apparent brightness follows the map and pulses with the blink.
                // Pin opaque frame/grip colours instead.
                ImGui::PushStyleColor( ImGuiCol_Border, ImVec4( 0.30f, 0.29f, 0.27f, 1.0f ) );
                ImGui::PushStyleColor( ImGuiCol_ResizeGrip, ImVec4( 0.34f, 0.33f, 0.31f, 1.0f ) );
                ImGui::PushStyleColor( ImGuiCol_ResizeGripHovered,
                                       ImVec4( 0.42f, 0.41f, 0.38f, 1.0f ) );
                ImGui::PushStyleColor( ImGuiCol_ResizeGripActive,
                                       ImVec4( 0.50f, 0.49f, 0.45f, 1.0f ) );
            }
            cataimgui::window::draw();
            apply_shell_mouse_cursor( ImGui::GetMouseCursor() );
            ImGui::PopStyleColor( map_page ? 8 : 4 );
            // After the shell window ends, so the log is a real top-level
            // window above the page, not a child clipped by it.  It exists because
            // the inventory page's item effects are reported through the vanilla
            // sidebar log; the vehicle page has no such use and the log would sit
            // on top of its info bar, so skip it there.
            if( page_ != hub::page::vehicle ) {
                ui_shell::draw_hud_log();
            }
            // Drawn after the shell window ends so it stays a top-level window.
            draw_hotbar_verb_picker();
        }

        bool should_close() const {
            return done || !get_is_open();
        }

        hub::page page() const {
            return page_;
        }
        void set_page( hub::page p ) {
            if( page_ != p ) {
                if( page_ == hub::page::construct ) {
                    // Leaving the map strip: restore the view offset and let the
                    // next frame capture a clean background for the other pages.
                    ui_shell::construct_page_leave();
                    g_bg_capture_pending = true;
                }
                if( page_ == hub::page::map ) {
                    ui_shell::map_release();
                }
                if( p == hub::page::map ) {
                    ui_shell::map_on_open();
                }
                if( p == hub::page::faction ) {
                    ui_shell::faction_on_open();
                }
                if( p == hub::page::craft ) {
                    // Inventory may have changed on another tab; rebuild craft
                    // availability instead of reusing the old cache.
                    ui_shell::craft_on_open();
                }
                page_ = p;
                settings_key_pending = key_pending_change();
                key_rows_page = -1;
                settings_key_sel_row = 0;
                settings_key_sel_chip = 0;
                footer.clear();
            }
        }

        bool request_primary = false;
        bool show_settings = false;
        int settings_tab = 0;
        bool settings_edit_nearby = false;
        int settings_scale_pct = -1;
        // Keys tab: rows are current-page only.  Selection is a (row, chip)
        // pair; capture stores the action/contexts so it survives a row rebuild.
        std::vector<key_row_view> key_rows_;
        int key_rows_page = -1;
        std::vector<key_group> key_groups_;
        int key_group_sel = 0;
        int key_rows_group = -1;
        int settings_key_sel_row = 0;
        int settings_key_sel_chip = 0;
        key_pending_change settings_key_pending;
        std::vector<std::string> key_presets_;
        int key_preset_sel = -1;
        char key_preset_name[64] = "custom";
        std::string key_profile_message;
        bool key_presets_loaded = false;

        void rebuild_key_rows( bool force = false ) {
            if( page_ == hub::page::keys ) {
                if( key_groups_.empty() ) {
                    key_groups_ = build_key_groups();
                }
                key_group_sel = std::max( 0, std::min( key_group_sel,
                                        static_cast<int>( key_groups_.size() ) - 1 ) );
                if( force || key_rows_group != key_group_sel ) {
                    key_rows_ = build_key_rows_for_group( key_groups_[key_group_sel] );
                    key_rows_group = key_group_sel;
                    settings_key_sel_row = key_rows_.empty() ? 0 : std::min( settings_key_sel_row,
                                          static_cast<int>( key_rows_.size() ) - 1 );
                    settings_key_sel_chip = 0;
                }
            } else if( force || key_rows_page != static_cast<int>( page_ ) ) {
                key_rows_ = build_key_rows( page_ );
                key_rows_page = static_cast<int>( page_ );
                key_rows_group = -1;
                settings_key_sel_row = key_rows_.empty() ? 0 : std::min( settings_key_sel_row,
                                      static_cast<int>( key_rows_.size() ) - 1 );
                settings_key_sel_chip = 0;
            }
            if( !key_rows_.empty() ) {
                settings_key_sel_row = std::max( 0, std::min( settings_key_sel_row,
                                              static_cast<int>( key_rows_.size() ) - 1 ) );
                const int chips = static_cast<int>( key_rows_[settings_key_sel_row].chips.size() );
                settings_key_sel_chip = chips == 0 ? 0 : std::max( 0, std::min( settings_key_sel_chip,
                                        chips - 1 ) );
            }
        }

        void begin_key_capture( int row, int chip, bool add ) {
            if( row < 0 || row >= static_cast<int>( key_rows_.size() ) ) {
                return;
            }
    // Editing while the defaults are active writes the current table to the
    // auto preset through save(); do not silently load an older preset first.
            // The preset-name InputText may still own the keyboard; otherwise
            // WantTextInput suppresses the capture branch in the input loop.
            ImGui::ClearActiveID();
            const key_row_view &r = key_rows_[row];
            settings_key_pending = key_pending_change();
            settings_key_pending.active = true;
            settings_key_pending.add = add;
            settings_key_pending.action = r.action;
            settings_key_pending.contexts = r.contexts;
            if( !add && chip >= 0 && chip < static_cast<int>( r.chips.size() ) ) {
                settings_key_pending.old_event = r.chips[chip].event;
                settings_key_pending.old_token = key_chip_token( r.chips[chip].event, r.chips[chip].label );
            }
        }

        void remove_selected_key() {
            rebuild_key_rows();
            if( key_rows_.empty() ) {
                return;
            }
            const key_row_view &r = key_rows_[settings_key_sel_row];
            if( r.chips.empty() ) {
                return;
            }
            key_pending_change pending;
            pending.action = r.action;
            pending.contexts = r.contexts;
            pending.old_event = r.chips[settings_key_sel_chip].event;
            pending.old_token = key_chip_token( r.chips[settings_key_sel_chip].event,
                                                r.chips[settings_key_sel_chip].label );
            apply_key_pending( pending, nullptr, true );
            key_presets_loaded = false;
            rebuild_key_rows( true );
        }
        // The reload picker is the shell's own "load what" screen: an item row
        // opens it, a click queues the chosen ammo for process_queued_context.
        bool show_reload_picker = false;
        item_location reload_target;
        std::vector<item::reload_option> reload_options;
        int reload_picker_sel = 0;
        bool show_quantity = false;
        bool want_quantity_focus = false;
        int quantity_edit = 1;
        std::string quantity_text = "1";
        // The quantity popup is shared by dropping and picking up. The target is
        // captured when the popup opens because the selection may change later.
        bool quantity_for_pickup = false;
        item_location quantity_loc;
        std::vector<item_location> quantity_items;
        bool quantity_charge = false;
        int quantity_max = 1;
        // Item-menu actions are queued instead of running inside the ImGui frame:
        // dropping a carried item rebuilds rows, and row references from the menu
        // draw must not outlive that rebuild.
        enum class queued_kind { none, action, drop, pickup, reload };
        struct queued_context {
            queued_kind kind = queued_kind::none;
            item_location loc;
            std::vector<item_location> items;
            std::vector<int> quantities;
            std::string action;
            int quantity = 1;          // 0 means the whole stack.
            bool all = false;
            bool pickup_first = false;
            ImVec2 anchor = ImVec2( 0.0f, 0.0f );
        };
        queued_context queued_ctx;
        // Action feedback floats up from the mouse and fades; the native sidebar
        // remains the durable message log until a separate log window exists.
        struct floating_text {
            std::string text;
            ImVec2 origin;
            float age = 0.0f;
        };
        std::vector<floating_text> floating_texts;
        bool show_sort_menu = false;
        bool show_keyboard_context = false;
        // Set during draw_controls(); cannot call the string-id IsPopupOpen()
        // outside an ImGui frame because it needs the current window's ID stack.
        bool keyboard_context_popup_open = false;
        // Set when Esc should close the X-opened keyboard menu on the next draw.
        bool keyboard_context_close = false;
        // Keyboard menu entries rebuilt every draw so input can activate the same
        // action the mouse would. The entries stay in sync with the live hints.
        std::vector<std::string> keyboard_context_labels;
        std::vector<std::function<void()>> keyboard_context_actions;
        int keyboard_context_sel = 0;
        bool keyboard_context_menu_active = false;
        item_location keyboard_context_loc;
        // Verb picker for "Hotbar…": anchor is the screen-space
        // mouse/keyboard position captured when the item menu opened.
        bool hotbar_picker_open = false;
        int hotbar_picker_sel = 0;
        int hotbar_picker_open_frame = -1;
        ImVec2 hotbar_picker_anchor = ImVec2( 0.0f, 0.0f );
        std::string hotbar_picker_type;
        std::string hotbar_picker_name;
        int sort_menu_sel = 0;
        sort_spec pending_sort;
        bool pending_sort_valid = false;
        pane sort_menu_pane = pane::contents;
        std::vector<sort_option> sort_options;
        void apply_pending_sort();
        bool pending_native = false;
        drag_data drop;
        // True while a row-level drop target is hovered; the column-wide target
        // used for blank/ordinary rows must not steal that hover from its row.
        bool drop_row_hovered = false;
        // Keyboard carry. The same drag_data shape feeds build_operation_from_drop,
        // so a keyboard move and a mouse drag construct identical operations
        // instead of drifting into two code paths.
        drag_data carry;
        bool carrying = false;
        std::string footer;
        std::string filter;
        int quantity = 0;
        std::string count_buf;
        bool reorder_mode = false;
        int lifted = -1;                    // worn_index
        bool equip_collapsed = false;
        bool scroll_equip_to_selected = false;
        bool window_manipulating = false;
        bool want_filter_focus = false;
                bool ctx_leave = false;
        // Item action menu: the engine helper returns ids + ratings; modal actions
        // are queued until the shell closes so the original screen is not covered.
        std::string pending_item_action;
        item_location pending_item_action_loc;
        bool show_detail = false;
        bool want_detail_popup = false;
        item_location detail_loc;
        std::string detail_name;
        std::string detail_text;
        bool detail_full = false;
        // Unfrozen liquid leaving its container asks once, outside the draw pass;
        // the drop itself runs after the popup frame, never while rows are drawn.
        bool show_liquid_confirm = false;
        operation liquid_confirm_op;
        bool liquid_confirm_go = false;
        std::vector<std::pair<std::string, int>> liquid_confirm_items;
        std::string liquid_confirm_target;
        std::vector<int> selection;
        // Which list the multi-selection belongs to. Row indices are not unique
        // across panes (they index the shared rows[] array, but the visible lists
        // differ), so highlighting and drag-move must not mix them.
        pane selection_pane = pane::contents;
        int sel_anchor = -1;
        // Mouse box selection started in the left tree gutter. Only one pane can
        // be selecting at a time; the row rectangles are rebuilt every frame and
        // used on release, so the selection follows the visible list.
        struct box_row_rect {
            int row_index = -1;
            int list_pos = -1;
            float x0 = 0.0f;
            float y0 = 0.0f;
            float x1 = 0.0f;
            float y1 = 0.0f;
            bool selectable = false;
        };
        std::vector<box_row_rect> box_rects;
        bool box_active = false;
        bool box_dragging = false;
        int box_pane = -1;
        ImVec2 box_start = ImVec2( 0.0f, 0.0f );

        pane focus() const {
            return vs.focus;
        }
        void set_focus( pane p ) {
            vs.focus = p;
        }
        void step_focus( int dir ) {
            // Left/right inside the strip follow its layout instead of a flat
            // index: the switch's left edge is the only sideways exit, and the
            // switch is reached from the grid's left column because that is where
            // it sits on screen.
            if( vs.focus == pane::nearby && vs.near_top ) {
                if( near_strip_nav( dir, 0 ) == 0 ) {
                    return;
                }
            }
            // Only the visible panes take part: equipment, player items, the icon
            // strip and nearby. The structure pane has no visible list and would
            // make left/right look broken, so it is skipped. The icon strip sits on
            // the right edge of the second pane, so it comes after the item list and
            // before the third pane.
            static const pane order[] = { pane::equip, pane::contents, pane::icon, pane::nearby };
            int cur = 0;
            for( int i = 0; i < 4; ++i ) {
                if( order[i] == vs.focus ) {
                    cur = i;
                }
            }
            cur = ( cur + dir + 4 ) % 4;
            vs.focus = order[cur];
            if( vs.focus == pane::icon && vs.icon_sel < 0 && !icon_rows.empty() ) {
                // Land on the first container instead of the root icon: the root is
                // not a usable drop target for a carried item, so stopping there
                // would only cost an extra keypress. ↑ still reaches it.
                vs.icon_sel = 0;
            }
            if( vs.focus == pane::nearby ) {
                // Enter the column in its list, not in the strip. The strip is the
                // pane's header and ↑ from the first row (or an empty list) enters
                // it at the source the list is showing; landing on the strip made
                // ← from the list walk the strip's index sequence before it could
                // leave the column, which is what "ten presses to reach the icon
                // bar" felt like.
                vs.near_top = false;
            }
        }

        void rebuild();
        void build_equip();
        void build_icon_rows();
        void build_structure();
        void refilter();

        void toggle_structure( int which );
        void toggle_group( int row_index );
        void clamp_selection();
        // True when the row has another visible sibling after list_pos. Used by
        // the tree guides: a last child must not draw a vertical line through the
        // next parent's rows.
        bool row_has_next_visible( int row_index, int list_pos,
                                   const std::vector<int> &list ) const;
        // True when the row has another visible sibling anywhere after it in the
        // current list. Used for ancestor rails: an expanded container in the
        // middle of a sibling list keeps its sibling rail through its children.
        bool row_has_later_visible_sibling( int row_index,
                                            const std::vector<int> &list ) const;
        // Draw the indentation guides for one row. base_x is the first content
        // column, indent one depth step; callers use different metrics for the
        // second and third panes.
        void draw_tree_guides( ImDrawList *dl, int row_index, int list_pos,
                               const std::vector<int> &list, float row_left,
                               float row_top, float row_h, float base_x,
                               float indent, int base_depth, bool selected ) const;
        void start_box_select( pane p, const ImVec2 &mouse );
        void finish_box_select();
        void set_filter( const std::string &s ) {
            filter = s;
            refilter();
        }

        int current_row() const;
        // Vertical move inside the ground strip: the slot lines (north / middle /
        // south) are rows too, so up/down hops a line instead of walking the flat
        // tile list. Returns -1 when there is no line in that direction.
        int slot_vertical( int slot_index, int dir ) const;
        // Two-dimensional navigation inside the strip on top of the third pane.
        // The strip is laid out as [all nine] [3x3 grid] [container slots], so
        // every direction has a spatial answer: ←/→ walk a line and spill into the
        // switch or the slots, ↑/↓ change lines. Returns 0 when the key was
        // consumed, 1 when the cursor should drop back into the list, and -1 when
        // it leaves the pane sideways (the switch's left edge).
        int near_strip_nav( int dx, int dy );
        const equip_row *current_equip() const;
        const equip_row *current_equip_any() const;
        void drop_lifted( bool &leave );
        void start_carry();
        void place_carry( bool &leave );
        void apply_digit( int ch );
        bool focused_item_can_split() const;
        // The representative item_location plus the merged-stack extras, if the
        // location still matches a visible row. Used for quantity/all operations.
        std::vector<item_location> row_item_locations( const item_location &loc ) const;
        void open_quantity_dialog();
        void open_quantity_dialog_at( item_location loc, bool pickup );
        bool process_queued_context( bool &leave );
        // Opening a container is a navigation inside the shell, not a detour to
        // the vanilla inventory. Keep the shell and point both panes at it.
        bool focus_container( const item_location &loc );
        void show_reopened_feedback();
        void spawn_floaters( ImVec2 anchor, size_t messages_before );
        // Anchor for keyboard-triggered feedback: the selected row, not the mouse.
        ImVec2 keyboard_float_anchor() const;
        void draw_floating_texts();
        bool can_drop_item( const item_location &loc, std::string &reason ) const;
        bool execute( const operation &op, bool &leave, bool liquid_confirmed = false );
        bool execute_transfer( const operation &op, bool &leave, bool liquid_confirmed );
        std::vector<transfer_target> nearby_tile_targets( int tile ) const;
        bool process_liquid_drop( bool &leave );
        bool liquid_drop_needs_confirm( const drop_locations &dl ) const;
        bool run_activity_in_frame();
        void queue_reopen();
        bool accessible( const item_location &loc ) const;
        void build_operation_from_drop( const drag_data &d, operation &op ) const;
        void move_selection( int delta, bool extend );
        void do_primary( bool &leave );
        // Enter: fast transfer. From the player column it moves into the nearby
        // target row/container; from the nearby column it picks the row up.
        void do_transfer( bool &leave );
        // Q / d: drop the focused row without opening a menu.
        void drop_focused( bool &leave );
        void open_focused_context_menu();
        void do_context_action( const std::string &id, bool &leave );
        // Per-row context menu and helpers. Kept together so the list rows, nearby
        // rows and (later) container icons all share the same action entries.
        void draw_item_context_menu( int row_index );
        void draw_item_context_menu_at( item_location loc );
        void open_reload_picker( item_location loc );
        void draw_reload_picker();
        void open_item_detail( const item_location &loc, const std::string &name,
                               bool full_detail = false );
        void draw_item_detail();
        void draw_item_tooltip( const row &r );
        void draw_equipment_tooltip( const equip_row &e );
        void save_session();

        item_location row_loc( int idx ) const {
            if( idx < 0 || idx >= static_cast<int>( rows.size() ) ||
                rows[static_cast<size_t>( idx )].it == nullptr ) {
                return item_location::nowhere;
            }
            return rows[static_cast<size_t>( idx )].loc;
        }
        int focused_item_row() const;
        item_location focused_item_loc() const;
        std::string focused_item_name() const;

        int structure_item_row( int struct_index ) const;
        int structure_container_row( int struct_index ) const;
        int selected_icon_row() const;
        void move_icon_to_position( int moved_row, int insert_pos );
        const row *selected_icon() const {
            const int i = selected_icon_row();
            return i >= 0 ? &rows[static_cast<size_t>( i )] : nullptr;
        }
        bool target_valid() const {
            return structure_container_row( vs.target_struct ) >= 0;
        }
        // Whether a drag of `d` can land on this target. Used to suppress the
        // drop highlight on targets that would reject the item (full container,
        // tile that cannot hold items), so the cursor never says "yes" to a drop
        // that would just bounce back (docs/20 P2.3).
        bool drop_target_valid( const drag_data &d, pane dst, int dst_index, int tile ) const;
        item_location target_loc() const {
            const int ri = structure_container_row( vs.target_struct );
            return ri >= 0 ? rows[static_cast<size_t>( ri )].loc : item_location::nowhere;
        }

        bool row_is_descendant( int row_index, int ancestor_row ) const;
        bool row_has_visible_descendant( int row_index, const std::vector<int> &list ) const;
        // Cargo parts have no item_location, so the item-location chain cannot
        // express "inside the cargo part". Their children carry a `parent` index
        // back to the synthetic cargo row; this walks that index chain instead.
        bool row_in_cargo( int row_index, int cargo_row ) const;
        // Vanilla display-stacking test (inventory_ui.cpp:1323 add_entry): same
        // category, same parent container, same link state, and the item-level
        // display_stacked_with() check that exists precisely to avoid misleading
        // stacks such as "3 count-by-charge items (5)".
        bool rows_stack( const row &a, const row &b ) const;
        // Collapse runs of display-identical rows in `list` (indices into rows).
        // The first row of a run keeps the line; the others are dropped from the
        // list and remembered in its agg_extra.
        void merge_stacks( std::vector<int> &list );

        void begin_drag( pane p, int index, const char *preview ) {
            if( ImGui::BeginDragDropSource( ImGuiDragDropFlags_SourceAllowNullID ) ) {
                drag_data d;
                d.src_pane = static_cast<int>( p );
                d.src_index = index;
                d.ctrl = ImGui::GetIO().KeyCtrl;
                d.src_selected = selection_pane == p &&
                                 std::find( selection.begin(), selection.end(), index ) !=
                                 selection.end();
                ImGui::SetDragDropPayload( DRAG_PAYLOAD, &d, sizeof( d ) );
                ImGui::TextUnformatted( preview );
                // Say which gesture is in effect while dragging: one item, or the
                // whole container / whole stack. The modifier is sampled here, so
                // the label cannot disagree with the payload that was captured.
                ImGui::SameLine();
                text_meta( "%s", d.ctrl ? ui_txt( "One" ) : ui_txt( "All" ) );
                ImGui::EndDragDropSource();
            }
        }
        bool accept_drop( pane dst, int dst_index, int tile = -1, bool force_ground = false ) {
            if( !ImGui::BeginDragDropTarget() ) {
                return false;
            }
            drop_row_hovered = true;
            // Peek the in-flight payload and refuse to accept it when the target
            // would reject the item. Skipping AcceptDragDropPayload keeps ImGui's
            // drop highlight off, so an invalid target reads as "not a target" and
            // releasing the mouse leaves the item where it was.
            if( const ImGuiPayload *peek = ImGui::GetDragDropPayload();
                peek != nullptr && peek->IsDataType( DRAG_PAYLOAD ) &&
                peek->DataSize == sizeof( drag_data ) ) {
                const drag_data d = *static_cast<const drag_data *>( peek->Data );
                if( !drop_target_valid( d, dst, dst_index, tile ) ) {
                    ImGui::EndDragDropTarget();
                    return false;
                }
            }
            bool got = false;
            if( const ImGuiPayload *payload = ImGui::AcceptDragDropPayload( DRAG_PAYLOAD ) ) {
                if( payload->DataSize == sizeof( drag_data ) ) {
                    const drag_data d = *static_cast<const drag_data *>( payload->Data );
                    drop = d;
                    drop.dst_pane = static_cast<int>( dst );
                    drop.dst_index = dst_index;
                    drop.dst_tile = tile;
                    drop.force_ground = force_ground;
                    // Ctrl may be pressed after the drag started, so the payload
                    // value (captured at drag start) is only half the answer: take
                    // it if it was held then, otherwise look at the key now.
                    drop.ctrl = d.ctrl || ImGui::GetIO().KeyCtrl;
                    drop.pending = true;
                    got = true;
                }
            }
            ImGui::EndDragDropTarget();
            return got;
        }
        // One target for the whole list. Row-level container targets stay smaller
        // and are therefore preferred by ImGui; plain item rows deliberately have
        // no row target, so they fall back to the pane's blank target instead of
        // silently inserting into the item's parent container.
        bool accept_drop_column( pane dst, int dst_index, int tile = -1, bool force_ground = false ) {
            if( drop_row_hovered || ImGui::GetDragDropPayload() == nullptr ) {
                return false;
            }
            const ImVec2 p = ImGui::GetWindowPos();
            const ImVec2 s = ImGui::GetWindowSize();
            if( !ImGui::BeginDragDropTargetCustom(
                    ImRect( ImVec2( p.x, p.y ), ImVec2( p.x + s.x, p.y + s.y ) ),
                    ImGui::GetID( "##pane_column_drop" ) ) ) {
                return false;
            }
            if( const ImGuiPayload *peek = ImGui::GetDragDropPayload();
                peek != nullptr && peek->IsDataType( DRAG_PAYLOAD ) &&
                peek->DataSize == sizeof( drag_data ) ) {
                const drag_data d = *static_cast<const drag_data *>( peek->Data );
                if( !drop_target_valid( d, dst, dst_index, tile ) ) {
                    ImGui::EndDragDropTarget();
                    return false;
                }
            }
            bool got = false;
            if( const ImGuiPayload *payload = ImGui::AcceptDragDropPayload( DRAG_PAYLOAD ) ) {
                if( payload->DataSize == sizeof( drag_data ) ) {
                    const drag_data d = *static_cast<const drag_data *>( payload->Data );
                    drop = d;
                    drop.dst_pane = static_cast<int>( dst );
                    drop.dst_index = dst_index;
                    drop.dst_tile = tile;
                    drop.force_ground = force_ground;
                    drop.ctrl = d.ctrl || ImGui::GetIO().KeyCtrl;
                    drop.pending = true;
                    got = true;
                }
            }
            ImGui::EndDragDropTarget();
            return got;
        }
        bool accept_drop_bp( const bodypart_id &bp ) {
            if( !ImGui::BeginDragDropTarget() ) {
                return false;
            }
            bool got = false;
            if( const ImGuiPayload *payload = ImGui::AcceptDragDropPayload( DRAG_PAYLOAD ) ) {
                if( payload->DataSize == sizeof( drag_data ) ) {
                    const drag_data d = *static_cast<const drag_data *>( payload->Data );
                    drop = d;
                    drop.dst_pane = static_cast<int>( pane::equip );
                    drop.dst_index = -1;
                    drop.dst_tile = -1;
                    drop.dst_bp_id = bp.id().str();
                    drop.ctrl = d.ctrl || ImGui::GetIO().KeyCtrl;
                    drop.pending = true;
                    got = true;
                }
            }
            ImGui::EndDragDropTarget();
            return got;
        }

        void draw_controls() override;
        void draw_hotbar_verb_picker();

    private:
        bool done = false;
        ImVec2 keyboard_anchor = ImVec2( 0.0f, 0.0f );
        bool keyboard_anchor_valid = false;
        float scroll_equip = 0.0f;
        float scroll_struct = 0.0f;
        float scroll_contents = 0.0f;
        bool scroll_to_selected = false;
        bool scroll_struct_to_selected = false;
        bool nearby_scroll_to_selected = false;
        bool want_input_focus = true;

        hub::page page_ = hub::page::inventory;

        std::vector<row> rows;
        std::vector<int> visible;
        std::vector<int> visible_nearby;
        // Ground containers for the slot strip, in tile order (docs/20 P2.2).
        std::vector<nearby_slot> near_slots;
        // Flat category views insert synthetic headers into the visible lists;
        // negative entries encode "-(title_index + 1)". Trees keep real header rows.
        std::vector<std::string> flat_titles;
    std::vector<std::string> flat_cat_ids;
        std::vector<std::string> near_titles;
        // Items per ground tile, recomputed by refilter(); drives the 3x3 badges.
        int near_tile_count[9] = {};
        // Items on a tile that are not containers -- the ones a slot cannot stand
        // for. Used for the "ground has more here" mark on the slot (docs/20 §4.3).
        int near_tile_loose[9] = {};
        std::vector<inv_group> groups;
        std::vector<equip_row> equip_rows;
        std::vector<struct_row> struct_rows;
        std::vector<int> icon_rows;

        int add_item( const item &it, const item_location &loc, int depth, int parent, int group_id,
                      std::unordered_set<const item *> &seen, bool recurse = true );
        int add_header( const std::string &name, int group_id, int depth, bool is_pocket = false,
                        bool is_aggregate = false );
        void draw_capacity_bar( float used, float cap, float width );
        void pane_title( const char *label, pane p, float max_width = -1.0f );
        void draw_tab_bar();
        void draw_inventory_page();
        void draw_content_list( float content_w );
        void draw_nearby_strip();
        void draw_nearby_slots( float grid_h, float gap, float cell );
        // Reserved space for the player image at the top of the equipment column.
        // Bottom edge drags; double click restores the default height.
        void draw_avatar_box();
        void draw_placeholder();
        void draw_settings();
        void draw_keybindings_page();
        void draw_key_profile_controls();
        void draw_key_rows_list( float list_h );
        void draw_sort_menu();
        void draw_quantity_menu();
        void draw_liquid_confirm();

    public:
        void open_sort_menu();
        void normalize_sort_specs();
        std::vector<sort_option> build_sort_options( pane p ) const;
        sort_spec &sort_for( pane p );
        const sort_spec &sort_for( pane p ) const;
        const sort_spec &current_sort_spec() const;
        void toggle_sort_column( const std::string &column, pane p );
};

int shell_panel::add_header( const std::string &name, int group_id, int depth,
                                 bool is_pocket, bool is_aggregate )
{
    row r;
    r.is_header = true;
    r.is_pocket = is_pocket;
    r.is_aggregate = is_aggregate;
    r.name_plain = name;
    r.name_lower = lower( name );
    r.depth = depth;
    r.group = group_id;
    r.tier = group_id >= 0 ? groups[static_cast<size_t>( group_id )].tier : 3;
    r.owner = name;
    const int idx = static_cast<int>( rows.size() );
    rows.push_back( std::move( r ) );
    return idx;
}

int shell_panel::add_item( const item &it, const item_location &loc, int depth, int parent,
                              int group_id, std::unordered_set<const item *> &seen, bool recurse )
{
    if( !seen.insert( &it ).second ) {
        return -1;
    }
    const int idx = static_cast<int>( rows.size() );
    row r;
    r.it = &it;
    r.loc = loc;
    r.name_markup = it.display_name();
    r.name_plain = remove_color_tags( r.name_markup );
    r.name_lower = lower( r.name_plain );
    r.spans = parse_spans( r.name_markup );
    r.depth = depth;
    r.parent = parent;
    r.top_level = depth == 0;
    r.group = group_id;
    r.tier = group_id >= 0 ? groups[static_cast<size_t>( group_id )].tier : 3;
    r.owner = group_id >= 0 ? groups[static_cast<size_t>( group_id )].name : "";
    r.worn = get_avatar().is_worn( it );
    r.wielded = get_avatar().get_wielded_item() &&
                get_avatar().get_wielded_item().get_item() == &it;
    r.charges = it.charges;
    // Category is stored per row, not per group: the flat category view mixes
    // items from many containers, and each keeps its own category.
    const item_category &cat = it.get_category_shallow();
    r.cat_id = cat.get_id().str();
    r.cat_name = cat.name_header();
    r.cat_rank = cat.sort_rank();
    if( it.is_container() ) {
        const units::volume cap = it.get_total_capacity();
        const units::volume used = it.get_total_contained_volume();
        if( units::to_milliliter( cap ) > 0 ) {
            r.has_capacity = true;
            r.cap_l = units::to_milliliter( cap ) / 1000.0f;
            r.used_l = units::to_milliliter( used ) / 1000.0f;
        }
        const units::mass wcap = it.get_total_weight_capacity();
        if( units::to_gram( wcap ) > 0 ) {
            r.has_weight_limit = true;
            r.cap_kg = units::to_gram( wcap ) / 1000.0f;
            r.used_kg = units::to_gram( it.get_total_contained_weight() ) / 1000.0f;
        }
    }
    // 枪械内部的弹匣/膛内弹药不是玩家可直接操作的物品：列成行会让"投掷"
    // 之类的动作作用在武器内部，位置指针随卸弹失效。分类焦点里不展开。
    const bool no_unload = it.has_flag( flag_NO_UNLOAD ) || it.is_gun();
    std::list<const item *> kids;
    if( !no_unload ) {
        kids = it.all_items_top();
    }
    // Containers first within every layer, ordinary items after (docs/20 §5.8).
    // std::list::sort is stable, so the original order inside both groups stays.
    const auto container_first = []( const item *a, const item *b ) {
        return !is_primary_container( *a ) && is_primary_container( *b );
    };
    kids.sort( container_first );
    r.expandable = !kids.empty();
    rows.push_back( std::move( r ) );
    if( group_id >= 0 ) {
        groups[static_cast<size_t>( group_id )].rows.push_back( idx );
    }
    if( !recurse || no_unload ) {
        return idx;
    }

    // Pocket layer only for the container being viewed. Nested containers keep a
    // single line and are opened on their own, otherwise a bag inside a pocket
    // inside a bag pushes the names off the right edge.
    if( vs.pocket_detail && it.is_container() && depth == 0 ) {
        int pocket_no = 0;
        for( const item_pocket *pocket : it.get_all_contained_pockets() ) {
            if( !pocket->is_type( pocket_type::CONTAINER ) ) {
                continue;
            }
            ++pocket_no;
            std::string pname = string_format( "%s %d", ui_txt( "Pocket" ), pocket_no );
            // Most pockets default to the container's own name, which just repeats
            // "Pocket 1 / Trousers" four times. Keep the suffix only when the pocket
            // actually has a distinct name of its own.
            const std::string pn = pocket->get_name().translated();
            if( !pn.empty() && pn != it.tname() ) {
                pname += " / " + pn;
            }
            const int hdr = add_header( pname, group_id, depth + 1, true, false );
            rows[static_cast<size_t>( hdr )].parent = idx;
            rows[static_cast<size_t>( hdr )].expandable = !pocket->all_items_top().empty();
            rows[static_cast<size_t>( hdr )].used_l = units::to_milliliter(
                        pocket->contains_volume() ) / 1000.0f;
            rows[static_cast<size_t>( hdr )].cap_l = units::to_milliliter(
                        pocket->volume_capacity() ) / 1000.0f;
            rows[static_cast<size_t>( hdr )].has_capacity =
                units::to_milliliter( pocket->volume_capacity() ) > 0;
            // Items sit directly under their pocket. A separate "All" row per
            // pocket only added a level of indentation and repeated the same list.
            std::list<const item *> pocket_kids = pocket->all_items_top();
            pocket_kids.sort( container_first );
            for( const item *c : pocket_kids ) {
                add_item( *c, item_location( loc, const_cast<item *>( c ) ), depth + 2, hdr,
                          group_id, seen );
            }
        }
    } else {
        for( const item *c : kids ) {
            add_item( *c, item_location( loc, const_cast<item *>( c ) ), depth + 1, idx,
                      group_id, seen );
        }
    }
    return idx;
}

void shell_panel::rebuild()
{
    rows.clear();
    groups.clear();
    equip_rows.clear();
    visible.clear();
    visible_nearby.clear();

    avatar &u = get_avatar();
    std::unordered_set<const item *> seen;

    {
        inv_group g;
        g.name = ui_txt( "Nearby (ground)" );
        g.tier = 0;
        g.nearby = true;
        const int gid = static_cast<int>( groups.size() );
        groups.push_back( std::move( g ) );
        add_header( "[" + std::string( ui_txt( "Ground" ) ) + "] " + groups[static_cast<size_t>( gid )].name,
                    gid, 0 );
        map &here = get_map();
        const tripoint_bub_ms center = get_player_character().pos_bub();
        for( const tripoint_bub_ms &p : closest_points_first( center, 0, 1 ) ) {
            // closest_points_first() walks outward in a spiral, so the iteration
            // order is not the 3x3 order; derive the tile from the offset instead.
            const int tile = ( static_cast<int>( p.y() - center.y() ) + 1 ) * 3 +
                             ( static_cast<int>( p.x() - center.x() ) + 1 );
            for( item &it : here.i_at( p ) ) {
                // Keep the container tree here: the ground-tile and slot views need
                // it, while the category view projects the tree flat.
                const size_t before = rows.size();
                add_item( it, item_location( map_cursor( p ), &it ), 0, -1, gid, seen );
                for( size_t k = before; k < rows.size(); ++k ) {
                    row &r = rows[k];
                    r.nearby = true;
                    r.nearby_tile = tile;
                }
            }
            // A vehicle CARGO part at this tile stores items like a container, but
            // the storage is the part, not an item (the part's base item is private).
            // Model it as a synthetic container row so the slot strip, the click-to-
            // view filtering and the descendant counting all reuse the ground path.
            const std::optional<vpart_reference> ovp = here.veh_at( p ).cargo();
            if( ovp ) {
                const vehicle_cursor vcur( ovp->vehicle(), ovp->part_index() );
                row crow;
                crow.is_cargo = true;
                crow.it = nullptr;   // no base item; the part is the container
                crow.name_plain = ovp->info().name();
                crow.name_lower = lower( crow.name_plain );
                crow.depth = 0;
                crow.parent = -1;
                crow.top_level = true;
                crow.group = gid;
                crow.tier = 0;
                crow.nearby = true;
                crow.nearby_tile = tile;
                crow.has_capacity = true;
                crow.cap_l = units::to_milliliter( ovp->info().size ) / 1000.0f;
                const int crow_idx = static_cast<int>( rows.size() );
                rows.push_back( std::move( crow ) );
                vehicle_stack items = ovp->items();
                rows[static_cast<size_t>( crow_idx )].used_l =
                    units::to_milliliter( items.stored_volume() ) / 1000.0f;
                for( item &it : items ) {
                    const int c = add_item( it, item_location( vcur, &it ), 1, crow_idx, gid,
                                            seen );
                    if( c >= 0 ) {
                        rows[static_cast<size_t>( c )].nearby = true;
                        rows[static_cast<size_t>( c )].nearby_tile = tile;
                    }
                }
            }
        }
    }

    {
        // Player-owned items: wielded, worn and carried in one set, then grouped by
        // ITEM_CATEGORY like the vanilla inventory. The old held/worn/carried source
        // groups are gone on purpose: rows carry a worn/wielded marker instead, and
        // the equipment pane already owns the "what is equipped where" question.
        std::vector<flat_item> tops;
        std::unordered_set<const item *> top_seen;
        const auto push_top = [&]( item * it, const item_location & loc ) {
            if( it != nullptr && top_seen.insert( it ).second ) {
                tops.push_back( flat_item{ it, loc, 0 } );
            }
        };
        if( u.get_wielded_item() ) {
            push_top( u.get_wielded_item().get_item(), u.get_wielded_item() );
        }
        std::vector<item *> worn_items;
        u.worn.inv_dump_all( worn_items );
        for( item *it : worn_items ) {
            push_top( it, item_location( u, it ) );
        }
        for( item *it : u.inv_dump() ) {
            push_top( it, item_location( u, it ) );
        }
        // Category order first (sort_rank is what the vanilla inventory uses), then
        // the item name so each group is stable between rebuilds. Contents take part
        // in the same sort: they are ordinary rows in their own category.
        std::stable_sort( tops.begin(), tops.end(), []( const flat_item & a, const flat_item & b ) {
            const item_category &ca = a.it->get_category_shallow();
            const item_category &cb = b.it->get_category_shallow();
            if( ca.sort_rank() != cb.sort_rank() ) {
                return ca.sort_rank() < cb.sort_rank();
            }
            if( ca.name_header() != cb.name_header() ) {
                return ca.name_header() < cb.name_header();
            }
            const bool a_container = is_primary_container( *a.it );
            const bool b_container = is_primary_container( *b.it );
            if( a_container != b_container ) {
                return a_container;
            }
            return lower( remove_color_tags( a.it->display_name() ) ) <
                   lower( remove_color_tags( b.it->display_name() ) );
        } );
        // 手持物置顶（分类视角）：单独一组排在所有分类之前，原分类里不再重复。
        const item_location wield_loc = u.get_wielded_item();
        const auto held = wield_loc ? std::find_if( tops.begin(), tops.end(),
        [&wield_loc]( const flat_item & f ) {
            return f.loc == wield_loc;
        } ) : tops.end();
        if( held != tops.end() ) {
            inv_group g;
            g.name = ui_txt( "Wielded" );
            g.cat_id = "wielded";
            g.tier = 1;
            const int held_gid = static_cast<int>( groups.size() );
            groups.push_back( std::move( g ) );
            add_header( groups[static_cast<size_t>( held_gid )].name, held_gid, 0 );
            const int held_row = add_item( *held->it, held->loc, 0, -1, held_gid, seen );
            if( held_row >= 0 ) {
                row &r = rows[static_cast<size_t>( held_row )];
                r.top_level = true;
                // 分类投影按行的分类字段分组：把这一行伪装成排在最前的分类。
                r.cat_id = "wielded";
                r.cat_name = ui_txt( "Wielded" );
                r.cat_rank = std::numeric_limits<int>::min();
            }
            tops.erase( held );
        }
        std::string cur_cat;
        int gid = -1;
        for( const flat_item &e : tops ) {
            const item_category &cat = e.it->get_category_shallow();
            const std::string cid = cat.get_id().str();
            if( gid < 0 || cid != cur_cat ) {
                cur_cat = cid;
                inv_group g;
                g.name = cat.name_header();
                g.cat_id = cid;
                g.tier = 1;
                gid = static_cast<int>( groups.size() );
                groups.push_back( std::move( g ) );
                add_header( groups[static_cast<size_t>( gid )].name, gid, 0 );
            }
            const int idx = add_item( *e.it, e.loc, 0, -1, gid, seen );
            if( idx >= 0 ) {
                // Tree is the storage form; the flat category view is a projection.
                rows[static_cast<size_t>( idx )].top_level = true;
            }
        }
    }

    build_equip();
    build_icon_rows();
    build_structure();
    refilter();
    clamp_selection();
}

void shell_panel::build_equip()
{
    equip_rows.clear();
    avatar &u = get_avatar();
    std::vector<item *> worn_items;
    u.worn.inv_dump_all( worn_items );
    static const char *const part_order[] = {
        "head", "eyes", "mouth", "torso",
        "arm_l", "arm_r", "hand_l", "hand_r",
        "leg_l", "leg_r", "foot_l", "foot_r",
    };
    const std::vector<bodypart_id> all_parts = u.get_all_body_parts();
    std::vector<bodypart_id> parts;
    for( const char *want : part_order ) {
        for( const bodypart_id &bp : all_parts ) {
            if( bp.id().str() == want ) {
                parts.push_back( bp );
                break;
            }
        }
    }
    std::vector<bool> assigned( worn_items.size(), false );
    const auto add_item_row = [&]( item *it, int worn_index, const bodypart_id &bp ) {
        equip_row e;
        e.it = it;
        e.loc = item_location( u, it );
        e.worn_index = worn_index;
        e.bp = bp;
        e.has_bp = !bp.id().is_empty();
        e.name_plain = remove_color_tags( it->display_name() );
        e.spans = parse_spans( it->display_name() );
        e.layer_tag = layer_label( *it );
        equip_rows.push_back( std::move( e ) );
    };
    for( const bodypart_id &bp : parts ) {
        equip_row h;
        h.is_group = true;
        h.label = part_label( bp.id().str() );
        h.bp = bp;
        h.has_bp = true;
        equip_rows.push_back( std::move( h ) );
        for( size_t i = 0; i < worn_items.size(); ++i ) {
            if( worn_items[i] == nullptr || !worn_items[i]->covers( bp ) ) {
                continue;
            }
            assigned[i] = true;
            add_item_row( worn_items[i], static_cast<int>( i ), bp );
        }
    }
    bool other_added = false;
    for( size_t i = 0; i < worn_items.size(); ++i ) {
        if( !assigned[i] && worn_items[i] != nullptr ) {
            if( !other_added ) {
                equip_row h;
                h.is_group = true;
                h.label = ui_txt( "Other" );
                equip_rows.push_back( std::move( h ) );
                other_added = true;
            }
            add_item_row( worn_items[i], static_cast<int>( i ), bodypart_id() );
        }
    }
}

void shell_panel::build_icon_rows()
{
    icon_rows.clear();
    for( size_t i = 0; i < rows.size(); ++i ) {
        const row &r = rows[i];
        if( r.is_header || r.it == nullptr || !r.top_level || r.tier <= 0 ) {
            continue;
        }
        if( is_primary_container( *r.it ) ) {
            icon_rows.push_back( static_cast<int>( i ) );
        }
    }
    // Apply the saved icon order; icons not in it keep their row order after the known ones.
    if( !uistate.inv_shell_icon_order.empty() ) {
        std::unordered_map<std::string, int> rank;
        for( size_t i = 0; i < uistate.inv_shell_icon_order.size(); ++i ) {
            rank.emplace( uistate.inv_shell_icon_order[i], static_cast<int>( i ) );
        }
        const auto rank_of = [&]( int i ) {
            const auto it = rank.find( icon_persist_key( rows[static_cast<size_t>( i )] ) );
            return it != rank.end() ? it->second : static_cast<int>( rank.size() ) + i;
        };
        std::stable_sort( icon_rows.begin(), icon_rows.end(),
                          [&]( int a, int b ) { return rank_of( a ) < rank_of( b ); } );
    }
    // The selected container may have been consumed/moved since the last rebuild.
    if( !vs.icon_sel_key.empty() && selected_icon_row() < 0 ) {
        vs.icon_sel_key.clear();
    }
}

int shell_panel::selected_icon_row() const
{
    if( vs.icon_sel_key.empty() ) {
        return -1;
    }
    for( int i : icon_rows ) {
        if( icon_persist_key( rows[static_cast<size_t>( i )] ) == vs.icon_sel_key ) {
            return i;
        }
    }
    return -1;
}

void shell_panel::move_icon_to_position( int moved_row, int insert_pos )
{
    const auto moved = std::find( icon_rows.begin(), icon_rows.end(), moved_row );
    if( moved == icon_rows.end() ) {
        return;
    }
    const int from = static_cast<int>( std::distance( icon_rows.begin(), moved ) );
    if( insert_pos < 0 ) {
        insert_pos = 0;
    }
    if( insert_pos > static_cast<int>( icon_rows.size() ) ) {
        insert_pos = static_cast<int>( icon_rows.size() );
    }
    icon_rows.erase( moved );
    if( from < insert_pos ) {
        --insert_pos;
    }
    icon_rows.insert( icon_rows.begin() + insert_pos, moved_row );
    uistate.inv_shell_icon_order.clear();
    for( int i : icon_rows ) {
        uistate.inv_shell_icon_order.push_back( icon_persist_key( rows[static_cast<size_t>( i )] ) );
    }
    footer = ui_txt( "Container icon order updated" );
}

void shell_panel::build_structure()
{
    const std::string old_target_key =
        vs.target_struct >= 0 && vs.target_struct < static_cast<int>( struct_rows.size() ) ?
        struct_rows[static_cast<size_t>( vs.target_struct )].key : std::string();
    const std::string old_sel_key =
        vs.struct_sel >= 0 && vs.struct_sel < static_cast<int>( struct_rows.size() ) ?
        struct_rows[static_cast<size_t>( vs.struct_sel )].key : std::string();

    struct_rows.clear();
    std::unordered_map<std::string, int> key_to_struct;
    std::unordered_map<int, int> row_to_struct;

    for( size_t gi = 0; gi < groups.size(); ++gi ) {
        const inv_group &g = groups[gi];
        if( g.tier == 0 ) {
            continue;
        }
        const std::string group_key = group_collapse_key( static_cast<int>( gi ), g.name );
        bool any_row = false;
        for( const row &r : rows ) {
            // Match by group index, not tier: all category groups share tier 1 now.
            if( r.group == static_cast<int>( gi ) && !r.is_header ) {
                any_row = true;
                break;
            }
        }

        struct_row s;
        s.row_index = -1;
        s.name = g.name;
        s.key = group_key;
        s.depth = 0;
        s.expandable = any_row;
        s.has_capacity = g.has_capacity;
        s.used_l = g.used_l;
        s.cap_l = g.cap_l;
        s.has_weight_limit = g.has_weight_limit;
        s.used_kg = g.used_kg;
        s.cap_kg = g.cap_kg;
        key_to_struct[group_key] = static_cast<int>( struct_rows.size() );
        struct_rows.push_back( std::move( s ) );

        if( vs.struct_collapsed.count( group_key ) > 0 ) {
            continue;
        }

        for( size_t i = 0; i < rows.size(); ++i ) {
            const row &r = rows[static_cast<size_t>( i )];
            if( r.group != static_cast<int>( gi ) || r.is_aggregate ) {
                continue;
            }
            if( r.is_header && !r.is_pocket ) {
                continue;
            }
            bool hidden = false;
            for( int p = r.parent; p >= 0; p = rows[static_cast<size_t>( p )].parent ) {
                if( vs.struct_collapsed.count( row_collapse_key( rows[static_cast<size_t>( p )] ) ) > 0 ) {
                    hidden = true;
                    break;
                }
            }
            if( hidden ) {
                continue;
            }
            int parent_struct = -1;
            for( int p = r.parent; p >= 0; p = rows[static_cast<size_t>( p )].parent ) {
                const auto it = row_to_struct.find( p );
                if( it != row_to_struct.end() ) {
                    parent_struct = it->second;
                    break;
                }
            }

            struct_row c;
            c.row_index = static_cast<int>( i );
            c.name = r.it != nullptr ? structure_name( *r.it ) : r.name_plain;
            c.key = row_collapse_key( r );
            c.depth = parent_struct >= 0 ?
                      struct_rows[static_cast<size_t>( parent_struct )].depth + 1 : 1;
            c.expandable = r.expandable;
            c.is_pocket = r.is_pocket;
            c.has_capacity = r.has_capacity;
            c.used_l = r.used_l;
            c.cap_l = r.cap_l;
            c.has_weight_limit = r.has_weight_limit;
            c.used_kg = r.used_kg;
            c.cap_kg = r.cap_kg;
            row_to_struct[static_cast<int>( i )] = static_cast<int>( struct_rows.size() );
            key_to_struct[c.key] = static_cast<int>( struct_rows.size() );
            struct_rows.push_back( std::move( c ) );
        }
    }

    vs.target_struct = -1;
    if( !old_target_key.empty() ) {
        const auto it = key_to_struct.find( old_target_key );
        if( it != key_to_struct.end() && structure_container_row( it->second ) >= 0 ) {
            vs.target_struct = it->second;
        }
    }
    vs.struct_sel = 0;
    if( !old_sel_key.empty() ) {
        const auto it = key_to_struct.find( old_sel_key );
        if( it != key_to_struct.end() ) {
            vs.struct_sel = it->second;
        }
    }
}

int shell_panel::structure_item_row( int struct_index ) const
{
    if( struct_index < 0 || struct_index >= static_cast<int>( struct_rows.size() ) ) {
        return -1;
    }
    int ri = struct_rows[static_cast<size_t>( struct_index )].row_index;
    while( ri >= 0 && ri < static_cast<int>( rows.size() ) ) {
        const row &r = rows[static_cast<size_t>( ri )];
        if( r.it != nullptr && !r.is_header ) {
            return ri;
        }
        ri = r.parent;
    }
    return -1;
}

int shell_panel::structure_container_row( int struct_index ) const
{
    if( struct_index < 0 || struct_index >= static_cast<int>( struct_rows.size() ) ) {
        return -1;
    }
    int ri = struct_rows[static_cast<size_t>( struct_index )].row_index;
    while( ri >= 0 && ri < static_cast<int>( rows.size() ) ) {
        const row &r = rows[static_cast<size_t>( ri )];
        if( r.it != nullptr && !r.is_header && r.it->is_container() ) {
            return ri;
        }
        ri = r.parent;
    }
    return -1;
}

bool shell_panel::row_is_descendant( int row_index, int ancestor_row ) const
{
    if( row_index < 0 || row_index >= static_cast<int>( rows.size() ) ||
        ancestor_row < 0 || ancestor_row >= static_cast<int>( rows.size() ) ) {
        return false;
    }
    // Categories are flat, so the row tree cannot be walked; follow the item
    // locations instead. A row is inside the ancestor when its location chain
    // passes through the ancestor's location.
    const item_location &anc = rows[static_cast<size_t>( ancestor_row )].loc;
    if( !anc ) {
        return false;
    }
    item_location p = rows[static_cast<size_t>( row_index )].loc;
    while( p ) {
        p = p.parent_item();
        if( !p ) {
            return false;
        }
        if( p == anc ) {
            return true;
        }
    }
    return false;
}

bool shell_panel::row_in_cargo( int row_index, int cargo_row ) const
{
    if( row_index < 0 || row_index >= static_cast<int>( rows.size() ) ) {
        return false;
    }
    for( int p = rows[static_cast<size_t>( row_index )].parent; p >= 0;
         p = rows[static_cast<size_t>( p )].parent ) {
        if( p == cargo_row ) {
            return true;
        }
    }
    return false;
}

bool shell_panel::rows_stack( const row &a, const row &b ) const
{
    if( a.it == nullptr || b.it == nullptr || a.is_header || b.is_header ) {
        return false;
    }
    // Rows with children must not merge: dropping one of them would orphan its
    // subtree in the tree view. Flat category rows have no children.
    if( a.expandable || b.expandable ) {
        return false;
    }
    // Same parent row keeps pockets apart: two identical items in different
    // pockets of one bag are separate lines, as in the vanilla pocket view.
    if( a.parent != b.parent ) {
        return false;
    }
    if( a.cat_id != b.cat_id || a.it->typeId() != b.it->typeId() ) {
        return false;
    }
    // Vanilla also requires the same location kind, the same absolute position and
    // the same parent container. Without the position check two loose items on
    // different ground tiles share an empty parent_item() and would merge.
    if( a.loc.where() != b.loc.where() || a.loc.pos_abs() != b.loc.pos_abs() ||
        a.loc.parent_item() != b.loc.parent_item() ) {
        return false;
    }
    if( a.it->is_collapsed() != b.it->is_collapsed() ||
        a.it->link_length() != b.it->link_length() ||
        a.it->max_link_length() != b.it->max_link_length() ) {
        return false;
    }
    return a.it->display_stacked_with( *b.it, true );
}

void shell_panel::merge_stacks( std::vector<int> &list )
{
    if( list.size() < 2 ) {
        return;
    }
    // Items of one type that can merge are adjacent after sorting, but a second
    // container can interleave them; bucket by category+type so a run broken by
    // another container still merges with its own earlier representative.
    std::unordered_map<std::string, std::vector<size_t>> buckets;
    std::vector<int> out;
    out.reserve( list.size() );
    for( int idx : list ) {
        row &r = rows[static_cast<size_t>( idx )];
        if( r.it == nullptr || r.is_header ) {
            out.push_back( idx );
            continue;
        }
        const std::string key = r.cat_id + "|" + r.it->typeId().str();
        bool merged = false;
        for( size_t pos : buckets[key] ) {
            row &rep = rows[static_cast<size_t>( out[pos] )];
            if( rows_stack( rep, r ) ) {
                rep.agg_count++;
                rep.agg_extra.push_back( r.loc );
                merged = true;
                break;
            }
        }
        if( merged ) {
            continue;
        }
        buckets[key].push_back( out.size() );
        out.push_back( idx );
    }
    list.swap( out );
}

void shell_panel::refilter()
{
    normalize_sort_specs();
    visible.clear();
    visible_nearby.clear();
    // Merged counts are derived state: every refilter recomputes them from scratch
    // so a search or a source switch cannot leave stale stack sizes behind.
    for( row &r : rows ) {
        r.agg_count = 1;
        r.agg_extra.clear();
    }
    const std::string needle = lower( filter );
    const auto match = [&]( const row &r ) {
        if( needle.empty() ) {
            return true;
        }
        // Search runs over the displayed name, the container owner, the item id
        // and pinyin. There is no separate English-name table.
        if( hub::search_match( r.name_plain, filter ) ||
            hub::search_match( r.owner, filter ) ) {
            return true;
        }
        return r.it != nullptr && hub::search_match( r.it->typeId().str(), filter );
    };
    // Icon selection narrows the item list to that container's contents; root keeps all.
    const int icon_row = selected_icon_row();
    const auto in_icon_scope = [&]( int i ) {
        if( icon_row < 0 ) {
            return true;
        }
        // Synthetic rows (pocket / aggregate headers) carry no item location, so
        // row_is_descendant() can never match them; walk the row tree instead.
        if( rows[static_cast<size_t>( i )].is_header ) {
            for( int p = rows[static_cast<size_t>( i )].parent; p >= 0;
                 p = rows[static_cast<size_t>( p )].parent ) {
                if( p == icon_row ) {
                    return true;
                }
            }
            return false;
        }
        return row_is_descendant( i, icon_row );
    };

    // Search needs to know both "this row matches" and "some row below this one
    // matches": the latter keeps the ancestor chain visible and lets the tree be
    // drawn expanded even when the player had collapsed it before typing. Rows are
    // built parent-first, so a reverse pass propagates matches up the tree.
    std::vector<char> self_match( rows.size(), 0 );
    std::vector<char> subtree_match( rows.size(), 0 );
    if( !needle.empty() ) {
        for( size_t i = 0; i < rows.size(); ++i ) {
            self_match[i] = match( rows[i] ) ? 1 : 0;
        }
        for( int i = static_cast<int>( rows.size() ) - 1; i >= 0; --i ) {
            if( self_match[static_cast<size_t>( i )] ) {
                subtree_match[static_cast<size_t>( i )] = 1;
            }
            const int parent = rows[static_cast<size_t>( i )].parent;
            if( subtree_match[static_cast<size_t>( i )] && parent >= 0 ) {
                subtree_match[static_cast<size_t>( parent )] = 1;
            }
        }
    }

    // ---- Third pane ---------------------------------------------------------
    // Category view is a flat projection (every item in its own category); the
    // tile and container views keep the container tree, so contents stay nested.
    std::fill( near_tile_count, near_tile_count + 9, 0 );
    std::fill( near_tile_loose, near_tile_loose + 9, 0 );
    near_titles.clear();
    near_slots.clear();
    std::vector<int> near_rows;
    for( size_t i = 0; i < rows.size(); ++i ) {
        const row &r = rows[i];
        if( r.nearby_tile < 0 ) {
            continue;
        }
        // Pocket headers belong to the container tree: a ground container gets the
        // same "pocket detail" treatment as one in the pack (docs/20 P2.2). Source
        // group headers stay out.
        if( r.is_header ) {
            const bool keep = needle.empty() ? match( r ) :
                              subtree_match[static_cast<size_t>( i )] != 0;
            if( r.is_pocket && keep ) {
                near_rows.push_back( static_cast<int>( i ) );
            }
            continue;
        }
        if( !needle.empty() ) {
            // Category view is a flat list, so only the matching item itself belongs
            // there. Tree views keep the ancestor chain so the hit stays attached to
            // its container instead of appearing at an unexplained indent.
            const bool keep = vs.near_src == view_state::nearby_src::category ?
                              self_match[static_cast<size_t>( i )] != 0 :
                              subtree_match[static_cast<size_t>( i )] != 0;
            if( !keep ) {
                continue;
            }
        } else if( !match( r ) ) {
            continue;
        }
        near_rows.push_back( static_cast<int>( i ) );
    }
    // Merge before counting: a tile shows how many items are on it, not how many
    // lines survived merging, so the badge reads "6" for six identical bandages.
    // Headers pass through untouched; merge_stacks() skips them.
    merge_stacks( near_rows );
    for( int i : near_rows ) {
        const row &r = rows[static_cast<size_t>( i )];
        if( r.is_header || r.is_cargo ) {
            continue;
        }
        near_tile_count[r.nearby_tile] += r.agg_count;
        // Loose = ground items no slot stands for. A container (or a cargo part)
        // is covered by its slot, so it does not count here.
        if( r.depth == 0 && r.it != nullptr && !is_primary_container( *r.it ) && !r.is_cargo ) {
            near_tile_loose[r.nearby_tile] += r.agg_count;
        }
    }
    // Ground containers become slots: one per primary container, ordered by tile and
    // then by name. The container itself stays in the lists as well -- the slot is a
    // shortcut to its contents, not a replacement for the container line.
    for( size_t i = 0; i < rows.size(); ++i ) {
        const row &r = rows[i];
        // Primary containers only, and only the ones lying loose on the ground:
        // a purse inside a dropped shirt is reached by opening the shirt, not by a
        // slot of its own (docs/20 §4.1 "slots keep expanding nested contents"). Vehicle cargo parts
        // are modelled as synthetic container rows (null `it`) and get a slot too.
        if( r.nearby_tile < 0 || r.is_header || r.depth != 0 ||
            ( !r.is_cargo && ( r.it == nullptr || !is_primary_container( *r.it ) ) ) ) {
            continue;
        }
        nearby_slot s;
        s.row = static_cast<int>( i );
        s.tile = r.nearby_tile;
        s.name = r.is_cargo ? ui_txt( "Cargo space" ) : r.name_plain;
        s.used_l = r.used_l;
        s.cap_l = r.cap_l;
        s.has_capacity = r.has_capacity;
        s.is_cargo = r.is_cargo;
        s.full = s.has_capacity && s.cap_l > 0.0f && s.used_l >= s.cap_l * 0.995f;
        for( size_t k = 0; k < rows.size(); ++k ) {
            if( static_cast<int>( k ) != s.row && !rows[k].is_header &&
                rows[k].nearby_tile >= 0 &&
                ( r.is_cargo ? row_in_cargo( static_cast<int>( k ), s.row ) :
                  row_is_descendant( static_cast<int>( k ), s.row ) ) ) {
                ++s.count;
            }
        }
        near_slots.push_back( std::move( s ) );
    }
    std::stable_sort( near_slots.begin(), near_slots.end(),
                      []( const nearby_slot &a, const nearby_slot &b ) {
        if( a.tile != b.tile ) {
            return a.tile < b.tile;
        }
        return a.name < b.name;
    } );

    if( vs.near_src == view_state::nearby_src::tile ) {
        near_rows.erase( std::remove_if( near_rows.begin(), near_rows.end(), [&]( int i ) {
            return rows[static_cast<size_t>( i )].nearby_tile != vs.near_tile;
        } ), near_rows.end() );
        vs.near_base_depth = 0;
    } else if( vs.near_src == view_state::nearby_src::container ) {
        // One slot is one container: show its contents, measured from the container
        // so indentation starts at zero. The container line itself is dropped -- the
        // slot already names it.
        const int slot = vs.near_slot;
        if( slot < 0 || slot >= static_cast<int>( near_slots.size() ) ) {
            near_rows.clear();
            vs.near_base_depth = 0;
        } else {
            const int slot_row = near_slots[static_cast<size_t>( slot )].row;
            vs.near_base_depth = rows[static_cast<size_t>( slot_row )].depth;
            const bool cargo = near_slots[static_cast<size_t>( slot )].is_cargo;
            near_rows.erase( std::remove_if( near_rows.begin(), near_rows.end(),
                                             [&]( int i ) {
                return i == slot_row || ( cargo ? !row_in_cargo( i, slot_row ) :
                                          !row_is_descendant( i, slot_row ) );
            } ), near_rows.end() );
        }
    } else {
        vs.near_base_depth = 0;
    }

    const bool near_sorted = !vs.nearby_sort.column.empty();
    if( vs.near_src == view_state::nearby_src::category ) {
        // The flat projection has no tree; pocket headers are dropped here because
        // their contents already sit in their own categories.
        std::vector<int> items;
        items.reserve( near_rows.size() );
        for( int i : near_rows ) {
            // A cargo part is a container: its contents are projected flat, but the
            // part itself (a synthetic row with no item) has no place in a category.
            if( !rows[static_cast<size_t>( i )].is_header &&
                !rows[static_cast<size_t>( i )].is_cargo ) {
                items.push_back( i );
            }
        }
        if( near_sorted ) {
            sort_rows_by_column( items, vs.nearby_sort, rows );
            visible_nearby = std::move( items );
        } else {
            std::stable_sort( items.begin(), items.end(), [&]( int a, int b ) {
                const row &x = rows[static_cast<size_t>( a )];
                const row &y = rows[static_cast<size_t>( b )];
                if( x.cat_rank != y.cat_rank ) {
                    return x.cat_rank < y.cat_rank;
                }
                if( x.cat_name != y.cat_name ) {
                    return x.cat_name < y.cat_name;
                }
                return x.name_lower < y.name_lower;
            } );
            std::string last_cat;
            for( int i : items ) {
                const row &r = rows[static_cast<size_t>( i )];
                if( r.cat_id != last_cat ) {
                    last_cat = r.cat_id;
                    near_titles.push_back( r.cat_name );
                    visible_nearby.push_back( -static_cast<int>( near_titles.size() ) );
                }
                visible_nearby.push_back( i );
            }
        }
    } else if( near_sorted ) {
        // Sorting flattens the current source into item rows; tree guides and
        // category headers are suppressed by the drawing code in the same state.
        std::vector<int> items;
        items.reserve( near_rows.size() );
        for( int i : near_rows ) {
            if( !rows[static_cast<size_t>( i )].is_header &&
                rows[static_cast<size_t>( i )].it != nullptr ) {
                items.push_back( i );
            }
        }
        sort_rows_by_column( items, vs.nearby_sort, rows );
        visible_nearby = std::move( items );
    } else {
        // Tree order is rows order (parent pushed before its children).
        visible_nearby = std::move( near_rows );
    }

    // ---- Player pane --------------------------------------------------------
    // Root icon = flat category projection; a container icon = container tree.
    flat_titles.clear();
    flat_cat_ids.clear();
    const bool flat_player = vs.icon_sel_key.empty();
    if( flat_player && vs.contents_sort.column.empty() ) {
        std::vector<int> items;
        for( size_t i = 0; i < rows.size(); ++i ) {
            const row &r = rows[i];
            if( r.tier == 0 || r.is_header || r.it == nullptr || !match( r ) ) {
                continue;
            }
            items.push_back( static_cast<int>( i ) );
        }
        std::stable_sort( items.begin(), items.end(), [&]( int a, int b ) {
            const row &x = rows[static_cast<size_t>( a )];
            const row &y = rows[static_cast<size_t>( b )];
            if( x.cat_rank != y.cat_rank ) {
                return x.cat_rank < y.cat_rank;
            }
            if( x.cat_name != y.cat_name ) {
                return x.cat_name < y.cat_name;
            }
            return x.name_lower < y.name_lower;
        } );
        merge_stacks( items );
        std::string last_cat;
        bool hidden_cat = false;
        for( int i : items ) {
            const row &r = rows[static_cast<size_t>( i )];
            if( r.cat_id != last_cat ) {
                last_cat = r.cat_id;
                flat_titles.push_back( r.cat_name );
                flat_cat_ids.push_back( r.cat_id );
                visible.push_back( -static_cast<int>( flat_titles.size() ) );
                hidden_cat = vs.flat_collapsed.count( r.cat_id ) > 0;
            }
            if( hidden_cat ) {
                continue;
            }
            visible.push_back( i );
        }
        return;
    }

    if( !vs.contents_sort.column.empty() ) {
        for( size_t i = 0; i < rows.size(); ++i ) {
            const row &r = rows[i];
            if( r.tier == 0 || r.is_header || r.is_aggregate || r.it == nullptr || !match( r ) ) {
                continue;
            }
            if( !in_icon_scope( static_cast<int>( i ) ) ) {
                continue;
            }
            visible.push_back( static_cast<int>( i ) );
        }
        // Merge first: weight/volume/value sort keys include agg_count, so the
        // displayed total must be the key (the old code sorted unmerged lines).
        merge_stacks( visible );
        sort_rows_by_column( visible, vs.contents_sort, rows );
        return;
    }

    const auto group_key = [&]( const row & r ) {
        return r.group >= 0 && r.group < static_cast<int>( groups.size() ) ?
               group_collapse_key( r.group, groups[static_cast<size_t>( r.group )].name ) :
               std::string();
    };
    const auto hidden_by_ancestor = [&]( const row & r ) {
        if( vs.collapsed.count( group_key( r ) ) > 0 ) {
            return true;
        }
        for( int p = r.parent; p >= 0; p = rows[static_cast<size_t>( p )].parent ) {
            const row &anc = rows[static_cast<size_t>( p )];
            if( ( anc.is_header || anc.expandable ) &&
                vs.collapsed.count( row_collapse_key( anc ) ) > 0 ) {
                return true;
            }
        }
        return false;
    };
    for( size_t i = 0; i < rows.size(); ++i ) {
        const row &r = rows[i];
        if( r.tier == 0 ) {
            continue;
        }
        if( icon_row >= 0 && !in_icon_scope( static_cast<int>( i ) ) ) {
            continue;
        }
        if( r.is_header ) {
            // Container view lists items directly, so group headers stay hidden.
            // Pocket-detail headers (pocket N / All) must survive, otherwise the
            // mode only indents the items and shows no pocket at all.
            if( icon_row >= 0 && !r.is_pocket && !r.is_aggregate ) {
                continue;
            }
            if( !needle.empty() ) {
                // A header stays only when its subtree contains a hit; ancestor
                // collapse state is ignored so the hit is not hidden behind a node
                // the player collapsed before searching.
                if( subtree_match[static_cast<size_t>( i )] == 0 ) {
                    continue;
                }
            } else if( r.parent >= 0 && hidden_by_ancestor( r ) ) {
                continue;
            }
            visible.push_back( static_cast<int>( i ) );
            continue;
        }
        if( !needle.empty() ) {
            // Keep non-matching containers on the path to a match; they are the
            // context lines that make the indented hit readable.
            if( subtree_match[static_cast<size_t>( i )] == 0 ) {
                continue;
            }
            visible.push_back( static_cast<int>( i ) );
            continue;
        }
        if( !match( r ) ) {
            continue;
        }
        if( !hidden_by_ancestor( r ) ) {
            visible.push_back( static_cast<int>( i ) );
        }
    }
    merge_stacks( visible );
}

void shell_panel::clamp_selection()
{
    if( visible.empty() ) {
        vs.sel = 0;
    } else if( vs.sel >= static_cast<int>( visible.size() ) ) {
        vs.sel = static_cast<int>( visible.size() ) - 1;
    }
    if( visible_nearby.empty() ) {
        vs.near_sel = 0;
    } else {
        const int nsize = static_cast<int>( visible_nearby.size() );
        if( vs.near_sel < 0 ) {
            vs.near_sel = 0;
        }
        if( vs.near_sel >= nsize ) {
            vs.near_sel = nsize - 1;
        }
        // Never rest on a synthetic category title.
        while( vs.near_sel < nsize && visible_nearby[static_cast<size_t>( vs.near_sel )] < 0 ) {
            ++vs.near_sel;
        }
        if( vs.near_sel >= nsize ) {
            vs.near_sel = nsize - 1;
            while( vs.near_sel > 0 && visible_nearby[static_cast<size_t>( vs.near_sel )] < 0 ) {
                --vs.near_sel;
            }
        }
    }
    // Icon cursor: -1 (root) .. icon_rows.size() - 1. Rebuilt rows may drop a
    // container, in which case fall back to the root icon.
    if( vs.icon_sel >= static_cast<int>( icon_rows.size() ) ) {
        vs.icon_sel = static_cast<int>( icon_rows.size() ) - 1;
    }
    if( vs.icon_sel < -1 ) {
        vs.icon_sel = -1;
    }
    if( struct_rows.empty() ) {        vs.struct_sel = 0;
    } else if( vs.struct_sel < 0 ) {
        vs.struct_sel = 0;
    } else if( vs.struct_sel >= static_cast<int>( struct_rows.size() ) ) {
        vs.struct_sel = static_cast<int>( struct_rows.size() ) - 1;
    }
    if( vs.target_struct < 0 || vs.target_struct >= static_cast<int>( struct_rows.size() ) ||
        structure_container_row( vs.target_struct ) < 0 ) {
        vs.target_struct = -1;
    }
    if( equip_rows.empty() ) {
        vs.equip_sel = 0;
    } else if( vs.equip_sel >= static_cast<int>( equip_rows.size() ) ) {
        vs.equip_sel = static_cast<int>( equip_rows.size() ) - 1;
    }
}

bool shell_panel::row_has_next_visible( int row_index, int list_pos,
                                                 const std::vector<int> &list ) const
{
    if( row_index < 0 || row_index >= static_cast<int>( rows.size() ) ) {
        return false;
    }
    const row &r = rows[static_cast<size_t>( row_index )];
    for( int j = list_pos + 1; j < static_cast<int>( list.size() ); ++j ) {
        const int e = list[static_cast<size_t>( j )];
        if( e < 0 ) {
            continue;   // synthetic category title, not part of a tree
        }
        const row &q = rows[static_cast<size_t>( e )];
        if( q.depth < r.depth ) {
            break;
        }
        if( q.depth == r.depth ) {
            return q.parent == r.parent;
        }
    }
    return false;
}

bool shell_panel::row_has_later_visible_sibling( int row_index,
        const std::vector<int> &list ) const
{
    if( row_index < 0 || row_index >= static_cast<int>( rows.size() ) ) {
        return false;
    }
    const row &r = rows[static_cast<size_t>( row_index )];
    bool seen = false;
    for( int e : list ) {
        if( e < 0 ) {
            continue;   // synthetic category title, not part of a tree
        }
        if( !seen ) {
            seen = e == row_index;
            continue;
        }
        const row &q = rows[static_cast<size_t>( e )];
        if( q.depth < r.depth ) {
            return false;
        }
        if( q.depth == r.depth ) {
            return q.parent == r.parent;
        }
    }
    return false;
}

bool shell_panel::row_has_visible_descendant( int row_index,
        const std::vector<int> &list ) const
{
    // Search expands a path even if its container was collapsed before typing.
    // The row-tree parent chain works for both item rows and pocket headers.
    for( int e : list ) {
        if( e < 0 ) {
            continue;
        }
        for( int p = rows[static_cast<size_t>( e )].parent; p >= 0;
             p = rows[static_cast<size_t>( p )].parent ) {
            if( p == row_index ) {
                return true;
            }
        }
    }
    return false;
}

void shell_panel::draw_tree_guides( ImDrawList *dl, int row_index, int list_pos,
                                    const std::vector<int> &list, float row_left,
                                    float row_top, float row_h, float base_x,
                                    float indent, int base_depth, bool selected ) const
{
    if( dl == nullptr || row_index < 0 || row_index >= static_cast<int>( rows.size() ) ) {
        return;
    }
    const row &r = rows[static_cast<size_t>( row_index )];
    const int rel = r.depth - base_depth;
    if( rel < 0 ) {
        return;
    }
    const ImU32 col = selected ? IM_COL32( 188, 210, 188, 225 ) :
                      IM_COL32( 122, 145, 122, 165 );
    const float mid = row_top + row_h * 0.5f;
    const float content_x = row_left + base_x + static_cast<float>( rel ) * indent;
    const auto has_visible_child = [&]() {
        for( int j = list_pos + 1; j < static_cast<int>( list.size() ); ++j ) {
            const int e = list[static_cast<size_t>( j )];
            if( e < 0 ) {
                continue;   // synthetic category title, not part of a tree
            }
            const row &c = rows[static_cast<size_t>( e )];
            if( c.depth <= r.depth ) {
                return false;
            }
            return c.parent == row_index && c.depth == r.depth + 1;
        }
        return false;
    };
    // Connect a parent row to its first visible child. The child row itself
    // continues the line; without this the tree starts abruptly below the parent.
    if( has_visible_child() ) {
        const float child_x = content_x + indent * 0.5f;
        dl->AddLine( ImVec2( child_x, mid ), ImVec2( child_x, row_top + row_h ), col, 1.5f );
    }
    if( rel > 0 ) {
        const float elbow_x = content_x - indent * 0.5f;
        // The current row's sibling line also carries the descendants of the row
        // above it; a last child stops at its elbow.
        const bool next = row_has_next_visible( row_index, list_pos, list );
        dl->AddLine( ImVec2( elbow_x, row_top ),
                     ImVec2( elbow_x, next ? row_top + row_h : mid ), col, 1.5f );
        dl->AddLine( ImVec2( elbow_x, mid ), ImVec2( content_x, mid ), col, 1.5f );
    }
    // Ancestor rails: a container that still has a later sibling needs its
    // sibling rail to survive through the rows of its expanded children.
    // Drawing only local elbows leaves a visible gap between sibling containers.
    // Do not walk every ancestor blindly: a last child's subtree ends at its
    // mid, so rails are drawn only while the child on the path has a later
    // visible sibling.
    int path_child = row_index;
    for( int anc = r.parent; anc >= 0; anc = rows[static_cast<size_t>( anc )].parent ) {
        if( anc != r.parent && row_has_later_visible_sibling( path_child, list ) ) {
            const int anc_depth = rows[static_cast<size_t>( anc )].depth;
            const float x = content_x -
                            ( static_cast<float>( r.depth - anc_depth ) - 0.5f ) * indent;
            dl->AddLine( ImVec2( x, row_top ), ImVec2( x, row_top + row_h ), col, 1.5f );
        }
        path_child = anc;
    }
}

void shell_panel::start_box_select( pane p, const ImVec2 &mouse )
{
    box_active = true;
    selection_pane = p;
    box_dragging = false;
    box_pane = static_cast<int>( p );
    box_start = mouse;
    if( !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyShift ) {
        selection.clear();
        sel_anchor = -1;
    }
}

void shell_panel::finish_box_select()
{
    if( !box_active ) {
        return;
    }
    if( ImGui::IsMouseDragging( ImGuiMouseButton_Left, 3.0f ) ) {
        box_dragging = true;
    }
    if( !ImGui::IsMouseReleased( ImGuiMouseButton_Left ) ) {
        return;
    }
    if( box_dragging ) {
        const ImVec2 a = box_start;
        const ImVec2 b = ImGui::GetIO().MousePos;
        const float x0 = std::min( a.x, b.x );
        const float x1 = std::max( a.x, b.x );
        const float y0 = std::min( a.y, b.y );
        const float y1 = std::max( a.y, b.y );
        std::vector<int> picked;
        for( const box_row_rect &br : box_rects ) {
            if( !br.selectable ) {
                continue;
            }
            if( br.x1 < x0 || br.x0 > x1 || br.y1 < y0 || br.y0 > y1 ) {
                continue;
            }
            picked.push_back( br.row_index );
        }
        std::sort( picked.begin(), picked.end() );
        picked.erase( std::unique( picked.begin(), picked.end() ), picked.end() );
        if( !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyShift ) {
            selection.clear();
        }
        for( int idx : picked ) {
            if( std::find( selection.begin(), selection.end(), idx ) == selection.end() ) {
                selection.push_back( idx );
            }
        }
        if( !selection.empty() ) {
            selection_pane = static_cast<pane>( box_pane );
            // Keep the keyboard cursor on the first selected row of the list that
            // finished the rectangle, so arrow keys continue from there. Iterate the
            // list rectangles instead of assuming row-index order matches list order.
            for( const box_row_rect &br : box_rects ) {
                if( br.selectable &&
                    std::find( selection.begin(), selection.end(), br.row_index ) !=
                    selection.end() ) {
                    if( box_pane == static_cast<int>( pane::contents ) ) {
                        vs.sel = br.list_pos;
                    } else if( box_pane == static_cast<int>( pane::nearby ) ) {
                        vs.near_sel = br.list_pos;
                    }
                    break;
                }
            }
            vs.focus = static_cast<pane>( box_pane );
            sel_anchor = -1;
        }
    } else if( !ImGui::GetIO().KeyCtrl ) {
        // A click in the gutter cancels the multi-selection; it must not move the
        // item cursor to the row the gutter belongs to.
        selection.clear();
        sel_anchor = -1;
    }
    box_active = false;
    box_dragging = false;
    box_pane = -1;
}

void shell_panel::toggle_group( int row_index )
{
    if( row_index < 0 || row_index >= static_cast<int>( rows.size() ) ) {
        return;
    }
    const std::string key = row_collapse_key( rows[static_cast<size_t>( row_index )] );
    if( !vs.collapsed.insert( key ).second ) {
        vs.collapsed.erase( key );
    }
    refilter();
    clamp_selection();
}

void shell_panel::toggle_structure( int which )
{
    if( which < 0 || which >= static_cast<int>( struct_rows.size() ) ) {
        return;
    }
    const std::string key = struct_rows[static_cast<size_t>( which )].key;
    if( !vs.struct_collapsed.insert( key ).second ) {
        vs.struct_collapsed.erase( key );
    }
    build_structure();
    clamp_selection();
}

sort_spec &shell_panel::sort_for( pane p )
{
    return p == pane::nearby ? vs.nearby_sort : vs.contents_sort;
}

const sort_spec &shell_panel::sort_for( pane p ) const
{
    return p == pane::nearby ? vs.nearby_sort : vs.contents_sort;
}

const sort_spec &shell_panel::current_sort_spec() const
{
    return vs.focus == pane::nearby ? vs.nearby_sort : vs.contents_sort;
}

void shell_panel::normalize_sort_specs()
{
    ensure_column_state();
    const auto column_visible = []( const std::string &column,
                                    const std::vector<column_state> &state ) {
        if( column.empty() || column == "name" ) {
            return true;
        }
        for( const column_state &c : state ) {
            if( c.visible && c.id == column ) {
                return true;
            }
        }
        return false;
    };
    if( !column_visible( vs.contents_sort.column, g_contents_columns ) ) {
        vs.contents_sort = sort_spec();
    }
    if( !column_visible( vs.nearby_sort.column, g_nearby_columns ) ) {
        vs.nearby_sort = sort_spec();
    }
}

std::vector<sort_option> shell_panel::build_sort_options( pane p ) const
{
    std::vector<sort_option> out;
    out.push_back( sort_option{ "", ui_txt( "Unsorted (by position)" ), false } );
    out.push_back( sort_option{ "name", ui_txt( "Name" ), false } );
    const std::vector<column_state> &state = p == pane::nearby ?
            g_nearby_columns : g_contents_columns;
    for( const column_state &c : state ) {
        if( !c.visible ) {
            continue;
        }
        const column_def *d = find_column_def( c.id );
        if( d == nullptr ) {
            continue;
        }
        out.push_back( sort_option{ c.id, ui_txt( d->label ), d->default_desc } );
    }
    return out;
}

void shell_panel::open_sort_menu()
{
    ensure_column_state();
    sort_menu_pane = vs.focus == pane::nearby ? pane::nearby : pane::contents;
    sort_options = build_sort_options( sort_menu_pane );
    sort_menu_sel = 0;
    const sort_spec &current = sort_for( sort_menu_pane );
    for( size_t i = 0; i < sort_options.size(); ++i ) {
        if( sort_options[i].column == current.column ) {
            sort_menu_sel = static_cast<int>( i );
            break;
        }
    }
    show_sort_menu = true;
}

void shell_panel::toggle_sort_column( const std::string &column, pane p )
{
    if( column.empty() ) {
        return;
    }
    bool default_desc = true;
    if( column == "name" ) {
        default_desc = false;
    } else if( const column_def *d = find_column_def( column ) ) {
        default_desc = d->default_desc;
    }
    sort_spec &spec = sort_for( p );
    if( spec.column != column ) {
        spec.column = column;
        spec.desc = default_desc;
    } else if( spec.desc == default_desc ) {
        spec.desc = !default_desc;
    } else {
        spec = sort_spec();
    }
    vs.focus = p;
    if( p == pane::nearby ) {
        nearby_scroll_to_selected = true;
    } else {
        scroll_to_selected = true;
    }
    refilter();
    clamp_selection();
    footer = sort_footer_text( spec );
}

void shell_panel::apply_pending_sort()
{
    if( !pending_sort_valid ) {
        return;
    }
    pending_sort_valid = false;
    sort_spec &spec = sort_for( sort_menu_pane );
    spec = pending_sort;
    refilter();
    clamp_selection();
    if( sort_menu_pane == pane::nearby ) {
        nearby_scroll_to_selected = true;
    } else {
        scroll_to_selected = true;
    }
    footer = sort_footer_text( spec );
}

int shell_panel::current_row() const
{
    if( vs.focus == pane::nearby ) {
        if( vs.near_sel < 0 || vs.near_sel >= static_cast<int>( visible_nearby.size() ) ) {
            return -1;
        }
        const int idx = visible_nearby[static_cast<size_t>( vs.near_sel )];
        return idx >= 0 ? idx : -1;
    }
    if( vs.sel < 0 || vs.sel >= static_cast<int>( visible.size() ) ) {
        return -1;
    }
    const int idx = visible[static_cast<size_t>( vs.sel )];
    return idx >= 0 ? idx : -1;
}

int shell_panel::slot_vertical( int slot_index, int dir ) const
{
    if( slot_index < 0 || slot_index >= static_cast<int>( near_slots.size() ) ) {
        return -1;
    }
    const int line = near_slots[static_cast<size_t>( slot_index )].tile / 3;
    // Position of the cursor inside its own line, as an ordinal. Lines hold
    // different numbers of containers, so the target on another line is picked by
    // the same relative position rather than the same index — that is what keeps
    // ↑/↓ visually vertical when one line holds three boxes and the next holds one.
    int pos = 0;
    int count = 0;
    for( size_t i = 0; i < near_slots.size(); ++i ) {
        if( near_slots[i].tile / 3 != line ) {
            continue;
        }
        if( static_cast<int>( i ) == slot_index ) {
            pos = count;
        }
        ++count;
    }
    for( int l = line + dir; l >= 0 && l < 3; l += dir ) {
        std::vector<int> ids;
        for( size_t i = 0; i < near_slots.size(); ++i ) {
            if( near_slots[i].tile / 3 == l ) {
                ids.push_back( static_cast<int>( i ) );
            }
        }
        // Empty lines are skipped, not landed on: they take space on screen but
        // have nothing to select.
        if( ids.empty() ) {
            continue;
        }
        if( count <= 1 || ids.size() == 1 ) {
            return ids.front();
        }
        const int span = static_cast<int>( ids.size() ) - 1;
        const int rel = ( pos * span + ( count - 1 ) / 2 ) / ( count - 1 );
        return ids[static_cast<size_t>( rel )];
    }
    return -1;
}

int shell_panel::near_strip_nav( int dx, int dy )
{
    const int slots = static_cast<int>( near_slots.size() );

    if( vs.near_top_sel == 0 ) {
        // The switch is a full-height block left of the grid. → returns to the
        // cell the cursor left from, ← is the strip's only sideways exit, and ↓
        // drops back into the list (the switch stands for the whole neighbourhood,
        // so there is no "line" above or below it to move to).
        if( dx > 0 ) {
            vs.near_top_sel = std::max( 0, std::min( 8, vs.near_top_back ) ) + 1;
            return 0;
        }
        if( dx < 0 ) {
            return -1;
        }
        return dy > 0 ? 1 : 0;
    }

    if( vs.near_top_sel >= 10 ) {
        const int slot = vs.near_top_sel - 10;
        if( slot < 0 || slot >= slots ) {
            vs.near_top_sel = 0;
            return 0;
        }
        const int line = near_slots[static_cast<size_t>( slot )].tile / 3;
        if( dx < 0 ) {
            // One step left inside the line; the first container of a line hands
            // the cursor back to the grid's right column, which is what sits
            // immediately left of it on screen.
            int prev = -1;
            for( int i = slot - 1; i >= 0; --i ) {
                if( near_slots[static_cast<size_t>( i )].tile / 3 == line ) {
                    prev = i;
                    break;
                }
            }
            vs.near_top_sel = prev >= 0 ? 10 + prev : line * 3 + 3;
            return 0;
        }
        if( dx > 0 ) {
            for( int i = slot + 1; i < slots; ++i ) {
                if( near_slots[static_cast<size_t>( i )].tile / 3 == line ) {
                    vs.near_top_sel = 10 + i;
                    return 0;
                }
            }
            return 0;   // right edge: nothing further right on this line
        }
        if( dy != 0 ) {
            const int next = slot_vertical( slot, dy > 0 ? 1 : -1 );
            if( next >= 0 ) {
                vs.near_top_sel = 10 + next;
                return 0;
            }
            return dy > 0 ? 1 : 0;
        }
        return 0;
    }

    // Grid cells, 0..8 in reading order with the player's tile in the middle.
    const int tile = vs.near_top_sel - 1;
    const int line = tile / 3;
    const int col = tile % 3;
    if( dx < 0 ) {
        if( col > 0 ) {
            vs.near_top_sel = tile;          // (tile - 1) + 1
        } else {
            vs.near_top_back = tile;
            vs.near_top_sel = 0;
        }
        return 0;
    }
    if( dx > 0 ) {
        if( col < 2 ) {
            vs.near_top_sel = tile + 2;      // (tile + 1) + 1
            return 0;
        }
        for( int i = 0; i < slots; ++i ) {
            if( near_slots[static_cast<size_t>( i )].tile / 3 == line ) {
                vs.near_top_sel = 10 + i;
                return 0;
            }
        }
        return 0;   // no container on this line: stay put
    }
    if( dy < 0 ) {
        if( line > 0 ) {
            vs.near_top_sel = tile - 3 + 1;
        }
        return 0;
    }
    if( dy > 0 ) {
        if( line < 2 ) {
            vs.near_top_sel = tile + 3 + 1;
            return 0;
        }
        return 1;
    }
    return 0;
}

const equip_row *shell_panel::current_equip() const
{
    if( vs.equip_sel < 0 || vs.equip_sel >= static_cast<int>( equip_rows.size() ) ) {
        return nullptr;
    }
    const equip_row &e = equip_rows[static_cast<size_t>( vs.equip_sel )];
    return e.is_group ? nullptr : &e;
}

const equip_row *shell_panel::current_equip_any() const
{
    if( vs.equip_sel < 0 || vs.equip_sel >= static_cast<int>( equip_rows.size() ) ) {
        return nullptr;
    }
    return &equip_rows[static_cast<size_t>( vs.equip_sel )];
}

void shell_panel::apply_digit( int ch )
{
    if( ch < '0' || ch > '9' ) {
        return;
    }
    if( count_buf.size() >= 6 ) {
        footer = ui_txt( "Maximum quantity: 999999" );
        return;
    }
    count_buf += static_cast<char>( ch );
    quantity = std::atoi( count_buf.c_str() );
    footer = string_format(
                 ui_txt( "Quantity ×%d for the next split action (Ctrl+D for an exact amount)" ), quantity );
}

void shell_panel::drop_lifted( bool &leave )
{
    (void)leave;
    avatar &u = get_avatar();
    if( lifted < 0 ) {
        footer = ui_txt( "Press + on an equipment row to lift an item, then choose a target row and press + to place it" );
        return;
    }
    const equip_row *target = current_equip_any();
    if( target == nullptr ) {
        return;
    }
    const equip_row *src = nullptr;
    for( const equip_row &r : equip_rows ) {
        if( !r.is_group && r.worn_index == lifted ) {
            src = &r;
            break;
        }
    }
    if( src == nullptr || src->it == nullptr ) {
        lifted = -1;
        footer = ui_txt( "The lifted equipment is no longer worn" );
        rebuild();
        return;
    }
    if( !target->is_group && target->worn_index == lifted ) {
        footer = ui_txt( "Cursor is on the lifted item; use ↑↓ to move to the target row, then press +" );
        return;
    }
    const int worn_size = static_cast<int>( u.worn.size() );
    if( worn_size <= 1 ) {
        footer = ui_txt( "Only this item is worn; cannot reorder" );
        return;
    }
    bool side_changed = false;
    if( src->it->is_sided() && src->has_bp && target->has_bp && src->bp != target->bp ) {
        item_location loc = src->loc;
        if( !u.change_side( loc, false ) ) {
            footer = ui_txt( "Cannot move to that body part due to layer order or rigid limits" );
            return;
        }
        u.calc_encumbrance();
        side_changed = true;
    }

    std::vector<int> candidates;
    std::string target_name;
    if( target->is_group ) {
        target_name = target->label;
        int first = -1;
        for( const equip_row &r : equip_rows ) {
            if( !r.is_group && r.has_bp && r.bp == target->bp && r.worn_index >= 0 ) {
                first = first < 0 ? r.worn_index : std::min( first, r.worn_index );
            }
        }
        if( first < 0 ) {
            for( int p = worn_size - 1; p >= 0; --p ) {
                candidates.push_back( p );
            }
        } else {
            for( int p = first; p < worn_size; ++p ) {
                candidates.push_back( p );
            }
        }
    } else {
        target_name = target->name_plain;
        for( int p = target->worn_index + 1; p < worn_size; ++p ) {
            candidates.push_back( p );
        }
    }
    for( int to : candidates ) {
        if( to < 0 || to >= worn_size || to == lifted ) {
            continue;
        }
        if( u.worn.move_worn_item( static_cast<size_t>( lifted ),
                                   static_cast<size_t>( to ) ) ) {
            u.calc_encumbrance();
            footer = string_format( ui_txt( "Placed %s under %s" ), src->name_plain,
                                    target_name );
            lifted = -1;
            rebuild();
            return;
        }
    }
    if( side_changed ) {
        rebuild();
    }
    footer = string_format( ui_txt( "Cannot place under %s: integrated armor or layer order limit" ), target_name );
}

// Keyboard carry, stage 1: pick up the row under the cursor. The source is stored
// in the same drag_data the mouse path uses, so the drop stage cannot invent a
// different operation shape from the one a drag would build.
void shell_panel::start_carry()
{
    const int idx = focused_item_row();
    if( idx < 0 || idx >= static_cast<int>( rows.size() ) ||
        rows[static_cast<size_t>( idx )].it == nullptr ) {
        // The root icon and header rows have nothing to pick up; say so instead of
        // silently doing nothing.
        footer = ui_txt( "Nothing to pick up on this row" );
        return;
    }
    const row &r = rows[static_cast<size_t>( idx )];
    carry = drag_data{};
    carry.src_pane = static_cast<int>( vs.focus );
    carry.src_index = idx;
    // The plus carry is the precision gesture: it moves one item regardless of
    // the sticky [u] mode.
    carry.ctrl = true;
    carrying = true;
    footer = string_format(
                 ui_txt( "Carrying one %s: ←/→ choose a column, ↑↓ choose a target, then + to place" ),
                 r.name_plain );
}

// Keyboard carry, stage 2: build the same operation a mouse drop would build,
// using whatever the cursor is on now as the destination.
void shell_panel::place_carry( bool &leave )
{
    if( !carrying ) {
        return;
    }
    carry.dst_pane = static_cast<int>( vs.focus );
    carry.dst_index = -1;
    carry.dst_tile = -1;
    carry.dst_bp_id.clear();
    switch( vs.focus ) {
        case pane::icon:
            // -1 means the root icon: no container, the drop becomes a pickup or
            // a no-op exactly as it would with the mouse.
            carry.dst_index = focused_item_row();
            break;
        case pane::contents:
        case pane::nearby:
            carry.dst_index = current_row();
            if( vs.focus == pane::nearby && vs.near_top ) {
                // Cursor sits in the strip: the destination is what is under it,
                // not whichever row happens to be selected in the list.
                carry.dst_index = -1;
                carry.dst_tile = -1;
                if( vs.near_top_sel >= 10 ) {
                    const int slot = vs.near_top_sel - 10;
                    if( slot >= 0 && slot < static_cast<int>( near_slots.size() ) ) {
                        carry.dst_index = near_slots[static_cast<size_t>( slot )].row;
                    }
                } else {
                    // The "all nine" switch means "at your feet, default handling"
                    // (dst_tile -1); a grid cell is a specific ground tile (0..8)
                    // and forces the item onto the ground, bypassing cargo.
                    carry.dst_tile = vs.near_top_sel == 0 ? -1 : vs.near_top_sel - 1;
                }
            }
            break;
        case pane::equip: {
            const equip_row *e = current_equip_any();
            if( e != nullptr && e->has_bp ) {
                // bodypart_id is an int_id; the drag payload carries the string id.
                carry.dst_bp_id = e->bp.id().str();
            }
            break;
        }
        default:
            break;
    }
    operation op;
    build_operation_from_drop( carry, op );
    if( op.k == operation::kind::none ) {
        // Keep holding it: an invalid target should cost a correction, not the
        // whole carry.
        footer = ui_txt( "That is not a valid target; still carrying, pick another spot and press +" );
        return;
    }
    if( execute( op, leave ) ) {
        carrying = false;
    } else {
        // A refused move (blocked tile, full container, ...) keeps the item in
        // hand too, so the correction is the same as for a bad target.
        footer = string_format( ui_txt( "%s; still carrying, pick another spot and press +" ),
                                footer );
    }
}

int shell_panel::focused_item_row() const
{
    if( vs.focus == pane::structure ) {
        return structure_item_row( vs.struct_sel );
    }
    if( vs.focus == pane::contents || vs.focus == pane::nearby ) {
        return current_row();
    }
    if( vs.focus == pane::icon ) {
        // The root icon stands for "everything", not a single container, so it has
        // no row to act on.
        if( vs.icon_sel < 0 || vs.icon_sel >= static_cast<int>( icon_rows.size() ) ) {
            return -1;
        }
        return icon_rows[static_cast<size_t>( vs.icon_sel )];
    }
    return -1;
}

item_location shell_panel::focused_item_loc() const
{
    if( vs.focus == pane::equip ) {
        const equip_row *e = current_equip();
        return e != nullptr ? e->loc : item_location::nowhere;
    }
    const int ri = focused_item_row();
    if( ri < 0 || ri >= static_cast<int>( rows.size() ) ||
        rows[static_cast<size_t>( ri )].it == nullptr ) {
        return item_location::nowhere;
    }
    return rows[static_cast<size_t>( ri )].loc;
}

bool shell_panel::focused_item_can_split() const
{
    const item_location loc = focused_item_loc();
    if( !loc || !loc.get_item() ) {
        return false;
    }
    const item &it = *loc.get_item();
    if( it.is_battery() || it.is_money() || it.is_cash_card() ) {
        return false;
    }
    return it.count() > 1;
}

bool shell_panel::can_drop_item( const item_location &loc, std::string &reason ) const
{
    if( !loc || !loc.get_item() ) {
        reason = ui_txt( "The item is no longer there; select again" );
        return false;
    }
    const item &it = *loc.get_item();
    if( it.has_flag( flag_NO_DROP ) ) {
        reason = ui_txt( "This item cannot be dropped (NO_DROP)" );
        return false;
    }
    const avatar &u = get_avatar();
    const ret_val<void> can = u.can_drop( it );
    if( !can.success() ) {
        reason = can.str();
        return false;
    }
    return true;
}

bool shell_panel::drop_target_valid( const drag_data &d, pane dst, int dst_index,
                                     int tile ) const
{
    // Resolve the dragged item. Only rows with a real item can be dragged, so a
    // source that does not resolve means "nothing to check" — accept it and let the
    // normal execute() path report the real error.
    const pane src = static_cast<pane>( d.src_pane );
    item_location dragged = item_location::nowhere;
    if( src == pane::equip ) {
        if( d.src_index >= 0 && d.src_index < static_cast<int>( equip_rows.size() ) ) {
            const equip_row &e = equip_rows[static_cast<size_t>( d.src_index )];
            if( !e.is_group && e.it != nullptr ) {
                dragged = e.loc;
            }
        }
    } else if( d.src_index >= 0 && d.src_index < static_cast<int>( rows.size() ) ) {
        dragged = rows[static_cast<size_t>( d.src_index )].loc;
    }
    if( !dragged || !dragged.get_item() ) {
        return true;
    }
    const item &it = *dragged.get_item();

    // Reload: rounds, a magazine or a speedloader dropped on a gun or on one of
    // its magazines loads it. The row itself is the destination even though a gun
    // is not a container, so this must precede the parent-container fallback; an
    // incompatible pair is refused instead of silently stowing the ammo.
    if( ( dst == pane::contents || dst == pane::nearby ) &&
        dst_index >= 0 && dst_index < static_cast<int>( rows.size() ) ) {
        const row &dest = rows[static_cast<size_t>( dst_index )];
        if( dest.it != nullptr && reload_ammo_like( it ) &&
            dest.loc.where_recursive() == item_location::type::character &&
            reload_by_hand( *dest.it ) ) {
            item_location target;
            return reload_target_for( dest.loc, dragged, target );
        }
    }

    // Destination is a container (an insert): ask its pockets whether it fits.
    if( dst == pane::icon || dst == pane::contents || dst == pane::structure ||
        ( dst == pane::nearby && tile < 0 && dst_index >= 0 ) ) {
        item_location container = item_location::nowhere;
        if( dst == pane::nearby ) {
            // A ground container row under the pointer.
            if( dst_index >= 0 && dst_index < static_cast<int>( rows.size() ) ) {
                const row &r = rows[static_cast<size_t>( dst_index )];
                if( r.it != nullptr && r.it->is_container() ) {
                    container = r.loc;
                }
            }
            if( !container ) {
                // Not a container (cargo slot, blank, or a plain item): a drop there
                // goes to the ground, which is always acceptable unless the tile
                // itself cannot hold items.
                return true;
            }
        } else if( dst == pane::icon || dst == pane::contents ) {
            if( dst_index >= 0 && dst_index < static_cast<int>( rows.size() ) ) {
                const row &r = rows[static_cast<size_t>( dst_index )];
                if( r.it != nullptr && r.it->is_container() ) {
                    container = r.loc;
                }
            }
            if( !container ) {
                return true;   // root icon / blank = pickup or cancel, always valid
            }
        } else {   // structure
            const int cr = structure_container_row( d.dst_index );
            if( cr >= 0 ) {
                container = rows[static_cast<size_t>( cr )].loc;
            }
            if( !container ) {
                return true;
            }
        }
        const item *citem = container.get_item();
        if( citem == nullptr || !citem->is_container() ) {
            return true;
        }
        bool any_pocket = false;
        for( const item_pocket *p : citem->get_all_contained_pockets() ) {
            if( !p->is_type( pocket_type::CONTAINER ) ) {
                continue;
            }
            any_pocket = true;
            if( p->can_contain( it ).success() ) {
                return true;
            }
        }
        // No pocket at all (or none that can take it): treat as not a target.
        return !any_pocket;
    }

    // Destination is the ground (a grid cell or the "all nine" switch): a tile that
    // cannot hold items is not a target. A cell with storage is valid through that
    // storage, even when the floor itself cannot take items (docs/20 §5.10.2).
    if( dst == pane::nearby ) {
        if( tile >= 0 && tile < 9 && !d.force_ground &&
            !nearby_tile_targets( tile ).empty() ) {
            return true;
        }
        if( tile >= 0 && tile < 9 ) {
            const tripoint_bub_ms center = get_player_character().pos_bub();
            const tripoint_bub_ms target = center +
                                            tripoint( tile % 3 - 1, tile / 3 - 1, 0 );
            return get_map().can_put_items( target );
        }
    }
    // Equip / other destinations: leave the real validation to execute().
    return true;
}

void shell_panel::open_quantity_dialog()
{
    const item_location src = focused_item_loc();
    if( !src || !focused_item_can_split() ) {
        footer = ui_txt( "This item cannot be split by quantity (battery charge, currency, etc. do not count as stackable items)" );
        return;
    }
    open_quantity_dialog_at( src, false );
    ui_manager::redraw();
}

std::vector<item_location> shell_panel::row_item_locations( const item_location &loc ) const
{
    std::vector<item_location> out;
    if( !loc ) {
        return out;
    }
    for( const row &r : rows ) {
        if( r.it != nullptr && r.loc == loc ) {
            out.push_back( r.loc );
            out.insert( out.end(), r.agg_extra.begin(), r.agg_extra.end() );
            return out;
        }
    }
    out.push_back( loc );
    return out;
}

void shell_panel::open_quantity_dialog_at( item_location loc, bool pickup )
{
    if( !loc || !loc.get_item() ) {
        footer = ui_txt( "Item no longer there" );
        return;
    }
    quantity_for_pickup = pickup;
    quantity_loc = loc;
    quantity_items = row_item_locations( loc );
    quantity_charge = loc.get_item()->count_by_charges();
    quantity_max = 0;
    if( quantity_charge ) {
        for( const item_location &l : quantity_items ) {
            if( l && l.get_item() != nullptr ) {
                quantity_max += l->count();
            }
        }
    } else {
        quantity_max = static_cast<int>( quantity_items.size() );
    }
    quantity_max = std::max( 1, quantity_max );
    quantity_edit = std::min( 999999, quantity_max );
    quantity_text = std::to_string( quantity_edit );
    show_quantity = true;
    want_quantity_focus = true;
    footer = pickup ?
             ui_txt( "Enter a quantity to pick up; Esc cancels" ) :
             ui_txt( "Enter a quantity to drop; Esc cancels" );
}

std::string shell_panel::focused_item_name() const
{
    if( vs.focus == pane::equip ) {
        const equip_row *e = current_equip();
        return e != nullptr ? e->name_plain : std::string();
    }
    const int ri = focused_item_row();
    return ri >= 0 && ri < static_cast<int>( rows.size() ) ?
           rows[static_cast<size_t>( ri )].name_plain : std::string();
}

bool shell_panel::accessible( const item_location &loc ) const
{
    if( !loc || loc.get_item() == nullptr ) {
        return false;
    }
    return true;
}

// Short item moves can finish without leaving the inventory. Running the
// activity here keeps the panel open when the player has enough moves; if the
// action costs more than the current move pool, the remaining items are left to
// the normal activity turn and the shell closes until it finishes.
bool shell_panel::run_activity_in_frame()
{
    avatar &u = get_avatar();
    if( !u.activity ) {
        return true;
    }
    u.activity.start_or_resume( u, false );
    u.activity.do_turn( u );
    for( int guard = 0; u.activity && guard < 64 && u.get_moves() > 0; ++guard ) {
        u.activity.moves_left = 0;
        u.activity.do_turn( u );
    }
    return !u.activity;
}

// Activities leave the screen; reopen the inventory when they finish.
void shell_panel::queue_reopen()
{
    // This is continuity, not a new session: the reopen must not reset the third
    // pane back to the category switch in the middle of sorting items out.
    g_reopen_after_activity = true;
    uistate.open_menu = []() {
        ui_shell::open_inventory();
    };
    done = true;
}

bool shell_panel::liquid_drop_needs_confirm( const drop_locations &dl ) const
{
    for( const drop_location &d : dl ) {
        const item *it = d.first.get_item();
        if( it == nullptr || !it->made_of_from_type( phase_id::LIQUID ) ||
            it->is_frozen_liquid() ) {
            continue;
        }
        // Anything except liquid already lying on the map is still in some kind
        // of storage (character, container or vehicle cargo) and changes state
        // when it is dropped, so it needs the warning.
        if( d.first.where() != item_location::type::map ) {
            return true;
        }
    }
    return false;
}

bool shell_panel::process_liquid_drop( bool &leave )
{
    if( !liquid_confirm_go ) {
        return false;
    }
    liquid_confirm_go = false;
    const operation op = liquid_confirm_op;
    liquid_confirm_op = operation();
    liquid_confirm_items.clear();
    bool drop_leave = false;
    const bool ok = execute( op, drop_leave, true );
    if( drop_leave ) {
        leave = true;
    }
    return ok;
}

std::vector<transfer_target> shell_panel::nearby_tile_targets( int tile ) const
{
    struct candidate {
        int slot = -1;
        int priority = 2;
        float free_l = 0.0f;
    };
    std::vector<candidate> cand;
    std::vector<bool> seen( near_slots.size(), false );
    const bool focus_here = vs.near_src == view_state::nearby_src::container &&
                            vs.near_slot >= 0 &&
                            vs.near_slot < static_cast<int>( near_slots.size() ) &&
                            near_slots[static_cast<size_t>( vs.near_slot )].tile == tile;
    for( size_t i = 0; i < near_slots.size(); ++i ) {
        const nearby_slot &s = near_slots[i];
        if( s.tile != tile || seen[i] ) {
            continue;
        }
        const float free_l = s.has_capacity ? std::max( 0.0f, s.cap_l - s.used_l ) : 0.0f;
        // Keep full containers in the chain (last) so an all-full tile reports a
        // failed transfer instead of silently falling back to the floor.
        seen[i] = true;
        const int priority = focus_here && static_cast<int>( i ) == vs.near_slot ? 0 :
                             ( s.is_cargo ? 1 : 2 );
        cand.push_back( candidate{ static_cast<int>( i ), priority, free_l } );
    }
    std::stable_sort( cand.begin(), cand.end(), []( const candidate &a, const candidate &b ) {
        if( a.priority != b.priority ) {
            return a.priority < b.priority;
        }
        return a.free_l > b.free_l;
    } );
    std::vector<transfer_target> out;
    out.reserve( cand.size() );
    for( const candidate &c : cand ) {
        const nearby_slot &s = near_slots[static_cast<size_t>( c.slot )];
        transfer_target t;
        t.tile = tile;
        t.cargo = s.is_cargo;
        t.free_l = c.free_l;
        if( !s.is_cargo && s.row >= 0 && s.row < static_cast<int>( rows.size() ) ) {
            t.container = rows[static_cast<size_t>( s.row )].loc;
        }
        out.push_back( std::move( t ) );
    }
    return out;
}

bool shell_panel::execute_transfer( const operation &op, bool &leave, bool liquid_confirmed )
{
    avatar &u = get_avatar();
    // Source quantities are captured before any state changes. Map/vehicle sources
    // are picked up into the player's inventory first; inventory sources are already
    // there and go straight to the ordered targets.
    drop_locations source;
    for( size_t i = 0; i < op.items.size(); ++i ) {
        const item_location &loc = op.items[i];
        if( !accessible( loc ) ) {
            continue;
        }
        const int want = i < op.quantities.size() ? op.quantities[i] : op.quantity;
        const int qty = want <= 0 ? std::max( 1, loc->count() ) : want;
        source.emplace_back( loc, qty );
    }
    if( source.empty() ) {
        footer = ui_txt( "No item selected" );
        return false;
    }
    // Liquid only matters when the final destination lets it leave its container;
    // inserting into another container does not pour it out (docs/20 §5.6).
    if( !liquid_confirmed && ( op.force_ground || op.targets.empty() ) &&
        liquid_drop_needs_confirm( source ) ) {
        liquid_confirm_op = op;
        liquid_confirm_items.clear();
        for( const drop_location &d : source ) {
            const item *it = d.first.get_item();
            if( it == nullptr || !it->made_of_from_type( phase_id::LIQUID ) ||
                it->is_frozen_liquid() ) {
                continue;
            }
            liquid_confirm_items.emplace_back( remove_color_tags( it->tname() ), d.second );
        }
        liquid_confirm_target = op.drop_tile < 0 || op.drop_tile == 4 ?
                                ui_txt( "at your feet" ) :
                                string_format( ui_txt( "nearby ground tile %d" ), op.drop_tile + 1 );
        show_liquid_confirm = true;
        footer = ui_txt( "Confirm pouring out unfrozen liquid" );
        return true;
    }

    drop_locations picked;
    int on_body_total = 0;
    std::string fail_reason;
    if( op.pickup_first ) {
        for( const drop_location &d : source ) {
            item_location src = d.first;
            if( !src || !src.get_item() ) {
                continue;
            }
            // The source may disappear during pickup. Keep a copy so failure
            // messages and the merge lookup never touch a dangling reference.
            const item source_item = *src;
            const int before = source_item.count_by_charges() ? source_item.charges : 1;
            const int request = d.second <= 0 ? before : std::min( d.second, before );
            // The engine pickup path is what enforces weight, volume and pocket
            // capacity. Do not move the item by hand: a failed stow must leave it
            // where it was instead of silently putting it in a pocket.
            std::vector<item_location> one{ src };
            std::vector<int> quantities{ request };
            bool stash_ok = true;
            Pickup::pick_info info;
            Pickup::do_pickup( one, quantities, true, stash_ok, info );
            const int after = src && src.get_item() ?
                              ( src->count_by_charges() ? src->charges : 1 ) : 0;
            const int moved = std::max( 0, before - after );
            if( moved > 0 && !info.dst ) {
                // Charged items may merge into an existing inventory stack and the
                // pickup helper then reports no destination. Recover that stack so
                // the move can still go to the target; only if it cannot be found
                // leave the picked quantity on the player.
                item *merged = nullptr;
                u.visit_items( [&]( item *candidate, item * ) {
                    if( candidate != nullptr &&
                        candidate->typeId() == source_item.typeId() &&
                        candidate->count_by_charges() &&
                        candidate->charges >= moved &&
                        candidate->stacks_with( source_item ) ) {
                        merged = candidate;
                        return VisitResponse::ABORT;
                    }
                    return VisitResponse::NEXT;
                } );
                if( merged != nullptr ) {
                    picked.emplace_back( item_location( u, merged ), moved );
                    continue;
                }
                on_body_total += moved;
                continue;
            }
            if( moved <= 0 || !info.dst ) {
                if( fail_reason.empty() ) {
                    if( !u.can_pickWeight( source_item, false ) ) {
                        fail_reason = ui_txt( "Too heavy to pick up" );
                    } else if( !u.can_pickVolume( source_item, false ) ) {
                        fail_reason = ui_txt( "Too large to pick up" );
                    } else if( !stash_ok ) {
                        fail_reason = ui_txt( "No free pocket can hold it" );
                    } else {
                        fail_reason = ui_txt( "Cannot pick it up" );
                    }
                }
                continue;
            }
            picked.emplace_back( info.dst, moved );
        }
        if( picked.empty() ) {
            if( on_body_total > 0 ) {
                footer = string_format(
                             ui_txt( "Picked up %d items; they remain in your inventory" ),
                             on_body_total );
                rebuild();
                return true;
            }
            footer = fail_reason.empty() ? ui_txt( "Nothing could be picked up" ) : fail_reason;
            return false;
        }
    } else {
        picked = source;
    }

    int picked_total = 0;
    for( const drop_location &d : picked ) {
        picked_total += d.second;
    }
    const auto sync_picked = [&]() {
        for( auto it = picked.begin(); it != picked.end(); ) {
            if( !it->first || !it->first.get_item() ) {
                it = picked.erase( it );
                continue;
            }
            const int left = it->first->count_by_charges() ?
                             std::min( it->second, it->first->charges ) : 1;
            if( left <= 0 ) {
                it = picked.erase( it );
            } else {
                it->second = left;
                ++it;
            }
        }
    };
    const auto picked_volume = [&]() {
        units::volume vol = 0_ml;
        for( const drop_location &d : picked ) {
            const item *it = d.first.get_item();
            if( it != nullptr ) {
                vol += it->volume() * d.second;
            }
        }
        return vol;
    };
    const auto drop_on_ground = [&]() -> bool {
        tripoint_bub_ms target = u.pos_bub();
        if( op.drop_tile >= 0 && op.drop_tile != 4 && op.drop_tile < 9 ) {
            target = target + tripoint( op.drop_tile % 3 - 1, op.drop_tile / 3 - 1, 0 );
        }
        if( op.drop_tile >= 0 && !get_map().can_put_items( target ) ) {
            footer = ui_txt( "That tile cannot hold items; nothing was put down" );
            return false;
        }
        if( op.force_ground ) {
            std::vector<drop_or_stash_item_info> items;
            for( const drop_location &d : picked ) {
                items.emplace_back( d.first, d.second );
            }
            u.assign_activity( drop_activity_actor( items, target - u.pos_bub(), true ) );
        } else {
            u.drop( picked, target );
        }
        int total = 0;
        for( const drop_location &d : picked ) {
            total += d.second;
        }
        footer = string_format( ui_txt( "Dropped %d items (on the ground)" ), total );
        if( !run_activity_in_frame() ) {
            queue_reopen();
            leave = true;
            return true;
        }
        return true;
    };

    // No explicit container chain means the caller wanted the floor. This path is
    // used by the ground row and by a 3x3 cell that has no container at all.
    if( op.targets.empty() ) {
        const bool ok = drop_on_ground();
        if( ok && !leave ) {
            rebuild();
        }
        return ok;
    }

    int moved_total = 0;
    for( const transfer_target &target : op.targets ) {
        sync_picked();
        if( picked.empty() ) {
            break;
        }
        if( target.cargo ) {
            // Cargo is not an item_location. Drop onto its tile and let the vehicle
            // part absorb the stack; only try it when the estimated free volume is
            // enough, otherwise fall through to the next container.
            const float need = static_cast<float>( units::to_milliliter( picked_volume() ) ) / 1000.0f;
            if( target.free_l > 0.001f && need <= target.free_l + 0.01f ) {
                tripoint_bub_ms pos = u.pos_bub();
                if( target.tile >= 0 && target.tile < 9 ) {
                    pos = pos + tripoint( target.tile % 3 - 1, target.tile / 3 - 1, 0 );
                }
                if( get_map().can_put_items( pos ) ) {
                    u.drop( picked, pos );
                    if( !run_activity_in_frame() ) {
                        queue_reopen();
                        leave = true;
                        return true;
                    }
                    sync_picked();
                }
            }
            continue;
        }
        if( !accessible( target.container ) ) {
            continue;
        }
        // Let the insert actor handle pockets, partial charges and failure reasons.
        // The next target is attempted only after this one has stopped accepting.
        u.assign_activity( insert_item_activity_actor( target.container, picked ) );
        if( !run_activity_in_frame() ) {
            queue_reopen();
            leave = true;
            return true;
        }
        sync_picked();
    }

    int remaining = 0;
    for( const drop_location &d : picked ) {
        remaining += d.second;
    }
    moved_total = std::max( 0, picked_total - remaining );
    if( moved_total <= 0 ) {
        footer = fail_reason.empty() ? ui_txt( "The target container did not accept the item" ) : fail_reason;
        if( op.pickup_first && ( picked_total > 0 || on_body_total > 0 ) ) {
            // The item is now in the player's inventory even though no target
            // accepted it; rebuild so the nearby rows do not keep stale locations.
            rebuild();
            return true;
        }
        return false;
    }
    if( on_body_total > 0 ) {
        footer = string_format( ui_txt( "Moved %d items; %d remain in your inventory" ),
                                moved_total, on_body_total );
    } else {
        footer = remaining > 0 ?
                 string_format( ui_txt( "Moved %d items; %d could not fit" ), moved_total, remaining ) :
                 string_format( ui_txt( "Moved %d items" ), moved_total );
    }
    rebuild();
    return true;
}

bool shell_panel::execute( const operation &op, bool &leave, bool liquid_confirmed )
{
    avatar &u = get_avatar();
    // Worn layers and the wielded item are part of the portrait; rebuild it lazily.
    g_player_tex_dirty = true;
    if( op.items.empty() && op.k != operation::kind::reorder ) {
        footer = ui_txt( "No item selected" );
        return false;
    }
    drop_locations dl;
    for( size_t i = 0; i < op.items.size(); ++i ) {
        const item_location &loc = op.items[i];
        if( !accessible( loc ) ) {
            footer = ui_txt( "The item is no longer there; select again" );
            return false;
        }
        const int want = i < op.quantities.size() ? op.quantities[i] : op.quantity;
        const int qty = want <= 0 ? std::max( 1, loc->count() ) : want;
        dl.emplace_back( loc, qty );
    }
    switch( op.k ) {
        case operation::kind::insert: {
            if( !accessible( op.dest ) ) {
                footer = ui_txt( "The target container is no longer available" );
                return false;
            }
            if( op.dest.get_item() != nullptr && op.dest.get_item()->is_container() ) {
                bool any_pocket = false;
                bool any_ok = false;
                std::string last_reason;
                for( const item_pocket *p : op.dest.get_item()->get_all_contained_pockets() ) {
                    if( !p->is_type( pocket_type::CONTAINER ) ) {
                        continue;
                    }
                    any_pocket = true;
                    const ret_val<item_pocket::contain_code> can = p->can_contain( *op.items.front() );
                    if( can.success() ) {
                        any_ok = true;
                        break;
                    }
                    last_reason = can.str();
                }
                if( any_pocket && !any_ok ) {
                    footer = string_format( "%s：%s", op.label, last_reason );
                    return false;
                }
            }
            u.assign_activity( insert_item_activity_actor( op.dest, dl ) );
            footer = string_format( ui_txt( "Inserted %s (%d items)" ), op.label,
                                    static_cast<int>( op.items.size() ) );
            if( run_activity_in_frame() ) {
                rebuild();
                return true;
            }
            queue_reopen();
            leave = true;
            return true;
        }
        case operation::kind::reload: {
            if( op.items.empty() || !op.items.front() ||
                op.items.front().get_item() == nullptr ) {
                footer = ui_txt( "The item is no longer there; select again" );
                return false;
            }
            const item_location ammo = op.items.front();
            const std::string ammo_name = remove_color_tags( ammo->tname() );
            if( !op.dest || op.dest.get_item() == nullptr ||
                !op.dest.can_reload_with( ammo, true ) ) {
                footer = string_format( ui_txt( "%s does not fit %s" ), ammo_name,
                                        op.dest && op.dest.get_item() != nullptr ?
                                        remove_color_tags( op.dest->tname() ) : op.label );
                return false;
            }
            // The quantity comes from the option itself: a charged stack fills the
            // remaining capacity, a magazine moves whole, and a Ctrl drag asks for
            // a single round.
            item::reload_option opt( &u, op.dest, ammo );
            if( op.quantity == 1 ) {
                opt.qty( 1 );
            }
            const int extra_moves = op.dest->get_var( "dirt", 0 ) > 7800 ? 2500 : 0;
            u.assign_activity( reload_activity_actor( std::move( opt ), extra_moves ) );
            footer = string_format( ui_txt( "Reloading %s" ), ammo_name );
            if( run_activity_in_frame() ) {
                rebuild();
                return true;
            }
            queue_reopen();
            leave = true;
            return true;
        }
        case operation::kind::drop: {
            for( const item_location &loc : op.items ) {
                if( !loc || !loc.get_item() ) {
                    footer = ui_txt( "The item is no longer there; select again" );
                    return false;
                }
                std::string reason;
                if( !can_drop_item( loc, reason ) ) {
                    footer = reason;
                    return false;
                }
            }
            tripoint_bub_ms target = get_player_character().pos_bub();
            const bool at_feet = op.drop_tile < 0 || op.drop_tile == 4;
            if( !at_feet && op.drop_tile < 9 ) {
                target = target + tripoint( op.drop_tile % 3 - 1, op.drop_tile / 3 - 1, 0 );
            }
            // Character::drop refuses silently on a tile that cannot hold items
            // (wall, tree, ...) and only prints a message, so a "dropped" footer
            // there would be a lie. Check first and keep the item in hand.
            if( op.drop_tile >= 0 && !get_map().can_put_items( target ) ) {
                footer = ui_txt( "That tile cannot hold items; nothing was put down" );
                return false;
            }
            if( !liquid_confirmed && liquid_drop_needs_confirm( dl ) ) {
                liquid_confirm_op = op;
                liquid_confirm_items.clear();
                for( const drop_location &d : dl ) {
                    const item *it = d.first.get_item();
                    if( it == nullptr || !it->made_of_from_type( phase_id::LIQUID ) ||
                        it->is_frozen_liquid() ) {
                        continue;
                    }
                    liquid_confirm_items.emplace_back( remove_color_tags( it->tname() ), d.second );
                }
                liquid_confirm_target = at_feet ? ui_txt( "at your feet" ) :
                                        string_format( ui_txt( "nearby ground tile %d" ), op.drop_tile + 1 );
                show_liquid_confirm = true;
                footer = ui_txt( "Confirm pouring out unfrozen liquid" );
                return true;
            }
            if( op.force_ground ) {
                // A grid cell is "the ground": put the item there even when a
                // vehicle cargo part sits on the tile and would otherwise absorb it.
                // Character::drop hardcodes force_ground=false, so build the actor
                // the way the advanced inventory does (docs/20 P2.3).
                std::vector<drop_or_stash_item_info> items;
                for( const drop_location &loc : dl ) {
                    items.emplace_back( loc.first, loc.second );
                }
                u.assign_activity( drop_activity_actor( items,
                                  target - get_player_character().pos_bub(), true ) );
            } else {
                u.drop( dl, target );
            }
            int total = 0;
            for( const drop_location &d : dl ) {
                total += d.second;
            }
            footer = at_feet ?
                     string_format( ui_txt( "Dropped %d items (at your feet)" ), total ) :
                     string_format( ui_txt( "Dropped %d items (on the ground)" ), total );
            if( run_activity_in_frame() ) {
                rebuild();
                return true;
            }
            queue_reopen();
            leave = true;
            return true;
        }
        case operation::kind::pickup: {
            u.pick_up( dl );
            int total = 0;
            for( const drop_location &d : dl ) {
                total += d.second;
            }
            footer = string_format( ui_txt( "Picked up %d items" ), total );
            if( run_activity_in_frame() ) {
                rebuild();
                return true;
            }
            queue_reopen();
            leave = true;
            return true;
        }
        case operation::kind::wear: {
            const ret_val<void> can = u.can_wear( *op.items.front() );
            if( !can.success() ) {
                footer = can.str();
                return false;
            }
            u.wear( op.items.front(), false );
            u.calc_encumbrance();
            footer = string_format( ui_txt( "Wore %s" ), op.label );
            rebuild();
            return true;
        }
        case operation::kind::takeoff: {
            const ret_val<void> can = u.can_takeoff( *op.items.front() );
            if( !can.success() ) {
                footer = can.str();
                return false;
            }
            u.takeoff( op.items.front() );
            u.calc_encumbrance();
            footer = string_format( ui_txt( "Took off %s" ), op.label );
            rebuild();
            return true;
        }
        case operation::kind::wield: {
            if( !u.wield( op.items.front() ) ) {
                footer = u.can_wield( *op.items.front() ).str();
                return false;
            }
            footer = string_format( ui_txt( "Wielded %s" ), op.label );
            rebuild();
            return true;
        }
        case operation::kind::use: {
            item_location loc = op.items.front();
            avatar_action::use_item( u, loc, op.method );
            footer = string_format( ui_txt( "Using %s…" ), op.label );
            queue_reopen();
            leave = true;
            return true;
        }
        case operation::kind::reorder: {
            if( !u.worn.move_worn_item( static_cast<size_t>( op.worn_from ),
                                        static_cast<size_t>( op.worn_to ) ) ) {
                footer = ui_txt( "Cannot move: already at the edge, or integrated armor cannot move" );
                return false;
            }
            u.calc_encumbrance();
            footer = ui_txt( "Worn order updated" );
            rebuild();
            return true;
        }
        case operation::kind::transfer: {
            return execute_transfer( op, leave, liquid_confirmed );
        }
        case operation::kind::change_side: {
            item_location loc = op.items.front();
            if( !loc.get_item()->is_sided() ) {
                footer = ui_txt( "This item is not left/right specific" );
                return false;
            }
            if( !u.change_side( loc, false ) ) {
                footer = ui_txt( "Cannot switch sides due to layer order or rigid limits" );
                return false;
            }
            u.calc_encumbrance();
            footer = string_format( ui_txt( "Moved %s to the other side" ), op.label );
            rebuild();
            return true;
        }
        default:
            return false;
    }
}

void shell_panel::build_operation_from_drop( const drag_data &d, operation &op ) const
{
    const pane src = static_cast<pane>( d.src_pane );
    const pane dst = static_cast<pane>( d.dst_pane );
    // Dragging moves the whole row/container by default. Ctrl asks for the single
    // item (one charge of a stack, one member of a merged display line); containers
    // always move as one item regardless of the modifier.
    const bool exact = d.ctrl;

    auto add_row = [&]( int idx, bool whole_stack ) {
        if( idx >= 0 && idx < static_cast<int>( rows.size() ) && rows[static_cast<size_t>( idx )].it ) {
            const row &r = rows[static_cast<size_t>( idx )];
            op.items.push_back( r.loc );
            if( whole_stack ) {
                for( const item_location &l : r.agg_extra ) {
                    op.items.push_back( l );
                }
            }
            if( op.label.empty() ) {
                op.label = r.name_plain;
            }
        }
    };
    const auto container_of_row = [&]( int row_index ) {
        int ri = row_index;
        while( ri >= 0 && ri < static_cast<int>( rows.size() ) ) {
            const row &r = rows[static_cast<size_t>( ri )];
            if( r.it != nullptr && !r.is_header && r.it->is_container() ) {
                return ri;
            }
            ri = r.parent;
        }
        return -1;
    };

    if( src == pane::equip && dst == pane::equip ) {
        if( d.src_index >= 0 && d.src_index < static_cast<int>( equip_rows.size() ) ) {
            op.k = operation::kind::reorder;
            op.worn_from = equip_rows[static_cast<size_t>( d.src_index )].worn_index;
            op.worn_to = d.dst_index;
        }
        return;
    }

    if( src == pane::equip ) {
        const equip_row *e = d.src_index >= 0 &&
                             d.src_index < static_cast<int>( equip_rows.size() ) ?
                             &equip_rows[static_cast<size_t>( d.src_index )] : nullptr;
        if( e == nullptr || !e->loc ) {
            return;
        }
        op.items.push_back( e->loc );
        op.label = e->name_plain;
        if( dst == pane::structure ) {
            const int dest_row = structure_container_row( d.dst_index );
            if( dest_row >= 0 ) {
                op.dest = rows[static_cast<size_t>( dest_row )].loc;
                op.k = operation::kind::insert;
                op.label = rows[static_cast<size_t>( dest_row )].name_plain;
                return;
            }
        }
        if( dst == pane::contents && d.dst_index >= 0 &&
            d.dst_index < static_cast<int>( rows.size() ) ) {
            if( rows[static_cast<size_t>( d.dst_index )].tier == 0 ) {
                op.k = operation::kind::drop;
                return;
            }
            const int dest_row = container_of_row( d.dst_index );
            if( dest_row >= 0 ) {
                op.dest = rows[static_cast<size_t>( dest_row )].loc;
                op.k = operation::kind::insert;
                op.label = rows[static_cast<size_t>( dest_row )].name_plain;
                return;
            }
        }
        op.k = operation::kind::takeoff;
        return;
    }

    if( src == pane::structure ) {
        if( d.src_index < 0 || d.src_index >= static_cast<int>( struct_rows.size() ) ) {
            return;
        }
        const struct_row &s = struct_rows[static_cast<size_t>( d.src_index )];
        if( s.row_index < 0 ) {
            return;
        }
        const row &r = rows[static_cast<size_t>( s.row_index )];
        if( r.is_header || r.it == nullptr ) {
            return;
        }
        add_row( s.row_index, !exact );
    } else {
        const bool multi = selection_pane == src && d.src_selected;
        const auto is_selected = [&]( int row_index ) {
            return selection_pane == src &&
                   std::find( selection.begin(), selection.end(), row_index ) != selection.end();
        };
        // A child row that is dragged together with its parent must not be moved
        // twice: moving the container already carries the child, so only the
        // topmost selected rows contribute to the operation.
        const auto has_selected_ancestor = [&]( int row_index ) {
            for( int p = row_index >= 0 && row_index < static_cast<int>( rows.size() ) ?
                          rows[static_cast<size_t>( row_index )].parent : -1;
                 p >= 0; p = rows[static_cast<size_t>( p )].parent ) {
                if( is_selected( p ) ) {
                    return true;
                }
            }
            return false;
        };
        if( !has_selected_ancestor( d.src_index ) ) {
            add_row( d.src_index, !exact );
        }
        if( multi ) {
            for( int extra : selection ) {
                if( extra != d.src_index && !has_selected_ancestor( extra ) ) {
                    add_row( extra, !exact );
                }
            }
        }
    }
    if( op.items.empty() ) {
        return;
    }
    // 0 = whole stack/row, 1 = one item. Destinations that ignore quantity (wear,
    // wield, takeoff, ...) simply do not read it.
    op.quantity = exact ? 1 : 0;
    // Dropping ammo on a gun or a magazine is a reload, not a stow. The target is
    // the pocket that takes the load (the inserted magazine, when there is one);
    // an empty dest means the pair does not fit, which execute() reports.
    if( ( dst == pane::contents || dst == pane::nearby ) &&
        d.dst_index >= 0 && d.dst_index < static_cast<int>( rows.size() ) ) {
        const row &dest = rows[static_cast<size_t>( d.dst_index )];
        if( dest.it != nullptr && reload_ammo_like( *op.items.front() ) &&
            dest.loc.where_recursive() == item_location::type::character &&
            reload_by_hand( *dest.it ) ) {
            // One reload takes one ammo row: a merged display row hands over its
            // extra stacks, but a single load cannot consume them.
            op.items.resize( 1 );
            item_location target;
            reload_target_for( dest.loc, op.items.front(), target );
            op.dest = target;
            op.k = operation::kind::reload;
            op.label = dest.name_plain;
            return;
        }
    }
    // "From the world" covers both a bare ground tile and a vehicle cargo part:
    // moving either into the player's possession is a pickup, not an insert.
    const auto world_source = []( const item_location &l ) {
        const item_location::type t = l.where();
        return t == item_location::type::map || t == item_location::type::vehicle;
    };
    const bool from_ground = world_source( op.items.front() );
    // Root targets use ownership, not just "map/vehicle": an item inside a ground
    // container is still a non-player source and must be picked up, not cancelled.
    const bool player_owned =
        op.items.front().where_recursive() == item_location::type::character;

    if( dst == pane::icon ) {
        if( d.dst_index < 0 ) {
            // Root icon: non-player items are picked up; player-owned items cancel.
            op.k = player_owned ? operation::kind::none : operation::kind::pickup;
            return;
        }
        if( d.dst_index >= 0 && d.dst_index < static_cast<int>( rows.size() ) &&
            rows[static_cast<size_t>( d.dst_index )].it != nullptr ) {
            op.dest = rows[static_cast<size_t>( d.dst_index )].loc;
            op.label = rows[static_cast<size_t>( d.dst_index )].name_plain;
            op.k = operation::kind::insert;
        }
        return;
    }

    if( dst == pane::equip ) {
        if( !d.dst_bp_id.empty() ) {
            const bodypart_id target_bp( d.dst_bp_id );
            if( src == pane::equip ) {
                const equip_row *se = d.src_index >= 0 &&
                                      d.src_index < static_cast<int>( equip_rows.size() ) ?
                                      &equip_rows[static_cast<size_t>( d.src_index )] : nullptr;
                if( se != nullptr && se->it != nullptr ) {
                    if( se->it->is_sided() && se->has_bp && se->bp != target_bp ) {
                        op.k = operation::kind::change_side;
                        op.label = se->name_plain;
                        return;
                    }
                    int first = -1;
                    bool in_group = false;
                    for( const equip_row &r : equip_rows ) {
                        if( r.is_group ) {
                            if( in_group ) {
                                break;
                            }
                            in_group = r.has_bp && r.bp == target_bp;
                            continue;
                        }
                        if( in_group && r.has_bp && r.bp == target_bp && r.worn_index >= 0 ) {
                            first = r.worn_index;
                            break;
                        }
                    }
                    if( first >= 0 && first != se->worn_index ) {
                        op.k = operation::kind::reorder;
                        op.worn_from = se->worn_index;
                        op.worn_to = first;
                        op.label = se->name_plain;
                        return;
                    }
                }
                op.k = operation::kind::none;
                return;
            }
            op.k = from_ground ? operation::kind::pickup : operation::kind::wear;
            return;
        }
        op.k = from_ground ? operation::kind::pickup : operation::kind::wear;
        return;
    }
    if( dst == pane::structure ) {
        const int dest_row = structure_container_row( d.dst_index );
        if( dest_row >= 0 ) {
            op.dest = rows[static_cast<size_t>( dest_row )].loc;
            op.label = rows[static_cast<size_t>( dest_row )].name_plain;
        }
        op.k = from_ground ? operation::kind::pickup : operation::kind::insert;
        return;
    }
    if( dst == pane::nearby ) {
        int tile = d.dst_tile;
        const bool explicit_row = d.dst_index >= 0 &&
                                  d.dst_index < static_cast<int>( rows.size() );
        const bool explicit_cargo = explicit_row && rows[static_cast<size_t>( d.dst_index )].is_cargo;
        if( tile < 0 && explicit_row ) {
            tile = rows[static_cast<size_t>( d.dst_index )].nearby_tile;
        }
        if( tile < 0 ) {
            // "All nine tiles" means the whole neighbourhood, and the spot inside
            // it that always exists is the one you stand on.
            tile = 4;
        }
        const int dest_row = explicit_cargo ? -1 : container_of_row( d.dst_index );
        if( dest_row >= 0 && rows[static_cast<size_t>( dest_row )].nearby_tile >= 0 ) {
            op.label = rows[static_cast<size_t>( dest_row )].name_plain;
            if( player_owned ) {
                op.dest = rows[static_cast<size_t>( dest_row )].loc;
                op.k = operation::kind::insert;
            } else {
                transfer_target t;
                t.container = rows[static_cast<size_t>( dest_row )].loc;
                t.tile = tile;
                op.targets.push_back( std::move( t ) );
                op.pickup_first = true;
                op.k = operation::kind::transfer;
            }
            return;
        }
        if( explicit_cargo ) {
            transfer_target t;
            t.cargo = true;
            t.tile = tile;
            for( const nearby_slot &s : near_slots ) {
                if( s.row == d.dst_index ) {
                    t.free_l = s.has_capacity ? std::max( 0.0f, s.cap_l - s.used_l ) : 0.0f;
                    break;
                }
            }
            if( player_owned ) {
                // A vehicle cargo slot is "drop on this tile"; the vehicle absorbs it.
                op.drop_tile = tile;
                op.force_ground = false;
                op.k = operation::kind::drop;
            } else {
                op.targets.push_back( std::move( t ) );
                op.pickup_first = true;
                op.k = operation::kind::transfer;
            }
            return;
        }
        if( d.force_ground ) {
            op.drop_tile = tile;
            if( player_owned ) {
                op.force_ground = true;
                op.k = operation::kind::drop;
            } else {
                // The player picks the item up first, then puts it down; the ground
                // row is an explicit floor target, not a container.
                op.pickup_first = true;
                op.force_ground = true;
                op.k = operation::kind::transfer;
            }
            return;
        }
        std::vector<transfer_target> targets = nearby_tile_targets( tile );
        if( !targets.empty() ) {
            op.targets = std::move( targets );
            op.pickup_first = !player_owned;
            op.k = operation::kind::transfer;
            return;
        }
        // No storage on that tile at all: the cell is the floor. A tile that has
        // full storage returned targets above, so it will not silently fall back.
        op.drop_tile = tile;
        op.force_ground = true;
        if( player_owned ) {
            op.k = operation::kind::drop;
        } else {
            op.pickup_first = true;
            op.k = operation::kind::transfer;
        }
        return;
    }
    if( dst == pane::contents && d.dst_index < 0 ) {
        // The category view's column target. Hovering blank space, a category
        // title or an ordinary item row all mean "the root icon": pick up
        // non-player items (including ground-container contents), cancel
        // player-owned ones. Only a container row may insert.
        op.k = player_owned ? operation::kind::none : operation::kind::pickup;
        return;
    }
    if( d.dst_index >= 0 && d.dst_index < static_cast<int>( rows.size() ) &&
        rows[static_cast<size_t>( d.dst_index )].tier == 0 ) {
        op.k = operation::kind::drop;
        return;
    }
    if( from_ground ) {
        op.k = operation::kind::pickup;
        return;
    }
    const int dest_row = container_of_row( d.dst_index );
    if( dest_row >= 0 ) {
        op.dest = rows[static_cast<size_t>( dest_row )].loc;
        op.label = rows[static_cast<size_t>( dest_row )].name_plain;
    }
    op.k = operation::kind::insert;
}

void shell_panel::move_selection( int delta, bool extend )
{
    if( vs.focus == pane::nearby ) {
        // Two layers: the content list, and the header strip above it. ↑ from the
        // first row (or an empty list) enters the strip at the source being shown;
        // ↓ on the bottom line returns to the list.
        if( vs.near_top ) {
            const int r = near_strip_nav( 0, delta > 0 ? 1 : -1 );
            if( r == 0 ) {
                return;
            }
            if( r == 1 ) {
                vs.near_top = false;
                nearby_scroll_to_selected = true;
            }
            return;
        }
        const auto enter_strip = [&]() {
            vs.near_top = true;
            // Land on the module the list currently belongs to: the tile under the
            // player for a tile view, that container's slot for a container view,
            // and the switch for the category view. ↑ therefore returns the cursor
            // to where the contents came from instead of always jumping to the
            // neighbourhood switch.
            if( vs.near_src == view_state::nearby_src::tile ) {
                vs.near_top_sel = vs.near_tile + 1;
                vs.near_top_back = vs.near_tile;
            } else if( vs.near_src == view_state::nearby_src::container &&
                       vs.near_slot >= 0 ) {
                vs.near_top_sel = 10 + vs.near_slot;
            } else {
                vs.near_top_sel = 0;
            }
        };
        const int nsize = static_cast<int>( visible_nearby.size() );
        if( nsize == 0 ) {
            if( delta < 0 ) {
                enter_strip();
            }
            return;
        }
        if( delta < 0 && vs.near_sel <= 0 ) {
            enter_strip();
            return;
        }
        int next = std::max( 0, std::min( nsize - 1, vs.near_sel + delta ) );
        // Skip synthetic category titles: they are not selectable rows.
        while( next >= 0 && next < nsize && visible_nearby[static_cast<size_t>( next )] < 0 ) {
            const int cand = next + delta;
            if( cand < 0 || cand >= nsize ) {
                break;
            }
            next = cand;
        }
        vs.near_sel = next;
        nearby_scroll_to_selected = true;
        return;
    }
    if( vs.focus == pane::icon ) {
        // -1 (root) then one slot per container icon, in strip order.
        const int slots = static_cast<int>( icon_rows.size() ) + 1;
        int cur = vs.icon_sel + 1;
        cur = std::max( 0, std::min( slots - 1, cur + delta ) );
        vs.icon_sel = cur - 1;
        return;
    }
    int &sel = vs.focus == pane::equip ? vs.equip_sel :
               vs.focus == pane::structure ? vs.struct_sel : vs.sel;
    const int size = vs.focus == pane::equip ? static_cast<int>( equip_rows.size() ) :
                     vs.focus == pane::structure ? static_cast<int>( struct_rows.size() ) :
                     static_cast<int>( visible.size() );
    if( size == 0 ) {
        return;
    }
    const int old = sel;
    sel = std::max( 0, std::min( size - 1, sel + delta ) );
    if( vs.focus == pane::contents ) {
        while( sel >= 0 && sel < size && visible[static_cast<size_t>( sel )] < 0 ) {
            const int cand = sel + delta;
            if( cand < 0 || cand >= size ) {
                break;
            }
            sel = cand;
        }
        if( extend ) {
            if( sel_anchor < 0 ) {
                sel_anchor = old;
            }
            selection.clear();
            selection_pane = pane::contents;
            const int lo = std::min( sel_anchor, sel );
            const int hi = std::max( sel_anchor, sel );
            for( int i = lo; i <= hi && i < static_cast<int>( visible.size() ); ++i ) {
                selection.push_back( visible[static_cast<size_t>( i )] );
            }
        } else {
            sel_anchor = -1;
            selection.clear();
        }
        scroll_to_selected = true;
    } else if( vs.focus == pane::structure ) {
        const struct_row &s = struct_rows[static_cast<size_t>( sel )];
        if( s.row_index >= 0 ) {
            for( size_t i = 0; i < visible.size(); ++i ) {
                if( visible[i] == s.row_index ) {
                    vs.sel = static_cast<int>( i );
                    break;
                }
            }
            scroll_to_selected = true;
        }
        scroll_struct_to_selected = true;
    } else {
        scroll_equip_to_selected = true;
    }
}

void shell_panel::do_primary( bool &leave )
{
    if( lifted >= 0 ) {
        drop_lifted( leave );
        return;
    }
    // Enter on the strip applies the switch under the keyboard cursor, the same
    // thing a click does, so the top of the third pane is usable without a mouse.
    if( vs.focus == pane::nearby && vs.near_top ) {
        if( vs.near_top_sel == 0 ) {
            vs.near_src = view_state::nearby_src::category;
        } else if( vs.near_top_sel >= 10 ) {
            const int slot = vs.near_top_sel - 10;
            if( slot < 0 || slot >= static_cast<int>( near_slots.size() ) ) {
                return;
            }
            vs.near_src = view_state::nearby_src::container;
            vs.near_slot = slot;
        } else {
            vs.near_src = view_state::nearby_src::tile;
            vs.near_tile = vs.near_top_sel - 1;
        }
        refilter();
        clamp_selection();
        return;
    }
    if( vs.focus == pane::equip || equip_collapsed ) {
        const equip_row *e = current_equip();
        if( e == nullptr || !e->loc ) {
            return;
        }
        operation op;
        op.k = operation::kind::takeoff;
        op.items.push_back( e->loc );
        op.label = e->name_plain;
        op.quantity = quantity;
        execute( op, leave );
        return;
    }
    if( vs.focus == pane::structure ) {
        if( vs.struct_sel < 0 || vs.struct_sel >= static_cast<int>( struct_rows.size() ) ) {
            return;
        }
        const struct_row &s = struct_rows[static_cast<size_t>( vs.struct_sel )];
        if( s.expandable ) {
            toggle_structure( vs.struct_sel );
        } else if( s.row_index >= 0 ) {
            for( size_t i = 0; i < visible.size(); ++i ) {
                if( visible[static_cast<size_t>( i )] == s.row_index ) {
                    vs.sel = static_cast<int>( i );
                    scroll_to_selected = true;
                    footer = string_format( ui_txt( "Moved selection to %s" ), s.name );
                    break;
                }
            }
        }
        return;
    }
    if( vs.focus == pane::icon ) {
        // Enter on the icon strip changes what the contents column shows; it does
        // not move the cursor into that column. Browsing "which bag is this" is a
        // sequence of icon presses, and jumping to the contents after each one
        // forced an extra → just to come back.
        if( vs.icon_sel < 0 ) {
            // The root icon stands for the flat category projection.
            vs.icon_sel_key.clear();
            refilter();
            clamp_selection();
            scroll_to_selected = true;
            footer = ui_txt( "Showing all carried items" );
            return;
        }
        const int ri = focused_item_row();
        if( ri >= 0 && ri < static_cast<int>( rows.size() ) &&
            rows[static_cast<size_t>( ri )].it != nullptr ) {
            const row &ir = rows[static_cast<size_t>( ri )];
            vs.icon_sel_key = icon_persist_key( ir );
            refilter();
            clamp_selection();
            scroll_to_selected = true;
            footer = string_format( ui_txt( "Showing %s" ), ir.name_plain );
        }
        return;
    }
    const int idx = current_row();
    if( idx < 0 ) {
        return;
    }
    const row &r = rows[static_cast<size_t>( idx )];
    if( r.is_header ) {
        toggle_group( idx );
        return;
    }
    if( !r.it ) {
        return;
    }
    operation op;
    op.items.push_back( r.loc );
    op.label = r.name_plain;
    op.quantity = quantity;
    if( r.tier == 0 ) {
        op.k = operation::kind::pickup;
    } else if( r.worn ) {
        op.k = operation::kind::takeoff;
    } else if( r.it->is_armor() ) {
        op.k = operation::kind::wear;
    } else if( r.it->type->has_use() ) {
        op.k = operation::kind::use;
    } else if( r.it->is_gun() || r.it->is_tool() || r.it->is_magazine() ||
               r.it->is_melee() ) {
        op.k = operation::kind::wield;
    } else if( r.expandable ) {
        toggle_group( idx );
        return;
    } else {
        op.k = operation::kind::wield;
    }
    execute( op, leave );
}

void shell_panel::do_transfer( bool &leave )
{
    if( vs.focus == pane::icon ) {
        // Enter on the icon strip keeps the established "open this container"
        // behavior; moving a container itself is the + carry gesture.
        do_primary( leave );
        return;
    }
    if( vs.focus == pane::nearby ) {
        if( vs.near_top ) {
            // The header strip selects what the list shows; Enter there stays a
            // source switch rather than starting a pickup.
            do_primary( leave );
            return;
        }
        const int idx = current_row();
        if( idx < 0 || idx >= static_cast<int>( rows.size() ) ||
            rows[static_cast<size_t>( idx )].it == nullptr ) {
            footer = ui_txt( "No item selected to pick up" );
            return;
        }
        operation op;
        op.k = operation::kind::pickup;
        op.items = row_item_locations( rows[static_cast<size_t>( idx )].loc );
        op.quantity = 0;
        op.label = rows[static_cast<size_t>( idx )].name_plain;
        execute( op, leave );
        return;
    }
    if( vs.focus == pane::equip ) {
        // Worn items are not part of the fast-transfer target model; double-click
        // still performs the primary equipment action.
        footer = ui_txt( "Move a carried item, or use double-click on equipment" );
        return;
    }
    const int src_row = focused_item_row();
    if( src_row < 0 || src_row >= static_cast<int>( rows.size() ) ||
        rows[static_cast<size_t>( src_row )].it == nullptr ) {
        footer = ui_txt( "No item selected to move" );
        return;
    }
    if( visible_nearby.empty() || vs.near_sel < 0 ||
        vs.near_sel >= static_cast<int>( visible_nearby.size() ) ) {
        footer = ui_txt( "No nearby target; move the cursor in the nearby column first" );
        return;
    }
    const int target_row = visible_nearby[static_cast<size_t>( vs.near_sel )];
    if( target_row < 0 ) {
        footer = ui_txt( "No nearby target under the cursor" );
        return;
    }
    drag_data d;
    d.src_pane = static_cast<int>( vs.focus );
    d.src_index = src_row;
    d.dst_pane = static_cast<int>( pane::nearby );
    d.dst_index = target_row;
    d.dst_tile = -1;   // build_operation_from_drop resolves the row's tile
    // [u] is the sticky whole/single switch for keyboard moves.
    d.ctrl = !vs.whole_mode;
    d.src_selected = selection_pane == vs.focus &&
                     std::find( selection.begin(), selection.end(), src_row ) !=
                     selection.end();
    operation op;
    build_operation_from_drop( d, op );
    if( op.k == operation::kind::none ) {
        footer = ui_txt( "That nearby row is not a valid target" );
        return;
    }
    const bool moved = execute( op, leave );
    if( moved && !leave && d.src_selected ) {
        selection.clear();
        sel_anchor = -1;
    }
}

void shell_panel::drop_focused( bool &leave )
{
    const item_location src = focused_item_loc();
    if( !src || !src.get_item() ) {
        footer = ui_txt( "No item selected" );
        return;
    }
    operation op;
    op.k = operation::kind::drop;
    op.items = row_item_locations( src );
    op.quantity = 0;
    op.label = focused_item_name();
    execute( op, leave );
}

void shell_panel::open_focused_context_menu()
{
    const item_location loc = focused_item_loc();
    if( !loc || !loc.get_item() ) {
        footer = ui_txt( "No item selected" );
        return;
    }
    keyboard_context_loc = loc;
    show_keyboard_context = true;
    footer = ui_txt( "Item actions: Esc closes" );
}

void shell_panel::open_item_detail( const item_location &loc, const std::string &name,
                                   bool full_detail )
{
    if( !loc || loc.get_item() == nullptr ) {
        footer = ui_txt( "Item no longer there" );
        return;
    }
    detail_loc = loc;
    detail_name = name.empty() ? loc->tname() : name;
    detail_full = full_detail;
    detail_text = full_detail ? loc->info( true ) : std::string();
    show_detail = true;
    want_detail_popup = true;
}

namespace
{
// The tooltip has two levels: a compact hover card with only decision-relevant
// facts, and an Alt-held mechanics block. Keeping one field model for items and
// equipped rows prevents the two entry points from drifting apart.

// The original paints every numeric value c_yellow before any comparison applies
// (output.cpp:1190), so wrap digit runs the way colorize() would.
std::string tag_numbers( const std::string &s )
{
    std::string out;
    for( size_t i = 0; i < s.size(); ) {
        const char c = s[i];
        const bool digit = c >= '0' && c <= '9';
        const bool sign = c == '-' && i + 1 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '9';
        if( digit || sign ) {
            const size_t start = i;
            if( sign ) {
                i++;
            }
            while( i < s.size() && ( ( s[i] >= '0' && s[i] <= '9' ) ||
                                    ( ( s[i] == '.' || s[i] == ',' ) && i + 1 < s.size() &&
                                      s[i + 1] >= '0' && s[i + 1] <= '9' ) ) ) {
                i++;
            }
            if( i < s.size() && s[i] == '%' ) {
                i++;
            }
            out += "<color_yellow>" + s.substr( start, i - start ) + "</color>";
        } else {
            out += c;
            i++;
        }
    }
    return out;
}

// A tooltip/sheet row model: blocks are created only if they gain at least one
// non-empty row. This is the "capability exists" rule; the item category is just
// a label and does not drive which blocks appear.
struct tip_field {
    std::string label;
    std::string value;
};
struct tip_block {
    std::string title;
    std::vector<tip_field> fields;
};

void tip_add( tip_block &block, const std::string &label, const std::string &value )
{
    if( !label.empty() && !value.empty() ) {
        block.fields.push_back( { label, value } );
    }
}

void tip_add_raw( tip_block &block, const std::string &label, const std::string &value )
{
    if( !label.empty() ) {
        block.fields.push_back( { label, value } );
    }
}

// 描述比标签再低一档亮度：它是上下文，不是数据。
constexpr ImU32 kTipDescription = IM_COL32( 184, 184, 184, 255 );

// One label column for the whole card: fields from different blocks ("Tool" vs
// "Attack moves") must start their values at the same x, so the width is measured
// once for everything the card draws.
float tip_label_width( const tip_block &block )
{
    float width = 0.0f;
    for( const tip_field &field : block.fields ) {
        width = std::max( width, ImGui::CalcTextSize( field.label.c_str() ).x );
    }
    return width;
}

float tip_label_width( const std::vector<tip_block> &blocks )
{
    float width = 0.0f;
    for( const tip_block &block : blocks ) {
        width = std::max( width, tip_label_width( block ) );
    }
    return std::min( width, ImGui::GetFontSize() * 9.0f );
}

// Draws markup text folded to the given pixel width, one line at a time.
// Continuation lines stay at the current cursor x (the value column of a field)
// instead of drifting back to the card edge; colour tags become colour runs, the
// same way the original screens render their strings.
void draw_markup_wrapped( const std::string &text, float width )
{
    if( text.empty() ) {
        return;
    }
    const ImU32 base = ImGui::GetColorU32( ImGuiCol_Text );
    const float line_x = ImGui::GetCursorPosX();
    const std::vector<ui_shell::markup::span> spans = ui_shell::markup::parse( text, base );

    // Flatten to code points so folding and colour lookup share one index space.
    std::string plain;
    std::vector<ImU32> colors;
    for( const ui_shell::markup::span &sp : spans ) {
        plain += sp.text;
        colors.insert( colors.end(), sp.text.size(), sp.color );
    }
    if( plain.empty() ) {
        return;
    }

    const float max_width = std::max( 1.0f, width );
    std::vector<std::pair<size_t, size_t>> lines;
    size_t line_start = 0;
    size_t last_break = std::string::npos;
    float line_width = 0.0f;
    for( size_t i = 0; i < plain.size(); ) {
        const size_t len = std::min( utf8_codepoint_len( static_cast<unsigned char>( plain[i] ) ),
                                     plain.size() - i );
        const std::string glyph = plain.substr( i, len );
        if( glyph == "\n" ) {
            lines.emplace_back( line_start, i );
            line_start = i = i + len;
            line_width = 0.0f;
            last_break = std::string::npos;
            continue;
        }
        const float glyph_width = ImGui::CalcTextSize( glyph.c_str() ).x;
        if( line_width + glyph_width > max_width && i > line_start ) {
            // Prefer the last space (Latin words); otherwise break before this glyph,
            // which is what CJK wants.
            const size_t cut = last_break != std::string::npos && last_break > line_start ?
                               last_break : i;
            lines.emplace_back( line_start, cut );
            line_start = plain[cut] == ' ' ? cut + 1 : cut;
            i = line_start;
            line_width = 0.0f;
            last_break = std::string::npos;
            continue;
        }
        if( glyph == " " ) {
            last_break = i;
        }
        line_width += glyph_width;
        i += len;
    }
    if( line_start < plain.size() ) {
        lines.emplace_back( line_start, plain.size() );
    }

    for( const std::pair<size_t, size_t> &line : lines ) {
        ImGui::SetCursorPosX( line_x );
        for( size_t p = line.first; p < line.second; ) {
            const ImU32 col = colors[p];
            size_t q = p + 1;
            while( q < line.second && colors[q] == col ) {
                q++;
            }
            ImGui::PushStyleColor( ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4( col ) );
            ImGui::TextUnformatted( plain.substr( p, q - p ).c_str() );
            ImGui::PopStyleColor();
            ImGui::SameLine( 0.0f, 0.0f );
            p = q;
        }
        ImGui::NewLine();
    }
}

void draw_tip_block( const tip_block &block, float label_width )
{
    if( block.fields.empty() ) {
        return;
    }
    if( !block.title.empty() ) {
        text_meta( "%s", block.title.c_str() );
    }
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    for( const tip_field &field : block.fields ) {
        text_meta( "%s", field.label.c_str() );
        if( field.value.empty() ) {
            continue;
        }
        // A label wider than the measured column still pushes its own value instead
        // of overlapping it; everything else shares the column.
        const float x = ImGui::GetCursorPosX() +
                        std::max( label_width, ImGui::CalcTextSize( field.label.c_str() ).x ) +
                        spacing * 2.0f;
        ImGui::SameLine( x );
        draw_markup_wrapped( field.value, ImGui::GetContentRegionAvail().x );
    }
}

void draw_tip_blocks( const std::vector<tip_block> &blocks, float label_width )
{
    for( const tip_block &block : blocks ) {
        draw_tip_block( block, label_width );
    }
}

std::vector<tip_block> extra_capability_blocks( const std::vector<tip_block> &compact,
        const std::vector<tip_block> &detailed )
{
    std::set<std::string> seen;
    for( const tip_block &block : compact ) {
        for( const tip_field &field : block.fields ) {
            seen.insert( block.title + "|" + field.label + "|" + field.value );
        }
    }
    std::vector<tip_block> extras;
    for( const tip_block &block : detailed ) {
        tip_block extra;
        extra.title = block.title;
        for( const tip_field &field : block.fields ) {
            if( seen.insert( block.title + "|" + field.label + "|" + field.value ).second ) {
                extra.fields.push_back( field );
            }
        }
        if( !extra.fields.empty() ) {
            extras.push_back( extra );
        }
    }
    return extras;
}

std::string money_text( int cents )
{
    return "$" + fmt_num( static_cast<float>( cents ) / 100.0f, 2 );
}

std::string item_category_label( const item &it )
{
    return it.get_category_shallow().name_noun( 1 );
}

std::string item_price_label( const item &it )
{
    return money_text( it.price( true ) );
}

std::string item_trade_label( const item &it )
{
    return money_text( it.price( false ) );
}

std::string item_total_value_label( const item &it )
{
    const int count = std::max( 1, it.count() );
    return money_text( it.price( true ) * count );
}

std::string item_damage_label( const item &it )
{
    if( it.max_damage() <= 0 || it.damage() <= 0 ) {
        return std::string();
    }
    const int max_damage = it.max_damage();
    const int percent = std::clamp( 100 - ( it.damage() * 100 ) / max_damage, 0, 100 );
    return string_format( "%d%%", percent );
}

std::string volume_label( const units::volume &volume )
{
    if( volume <= 0_ml ) {
        return std::string();
    }
    // format_volume() only returns the number; the unit is supplied separately
    // (the old tooltip showed "4.00" without the L/ml suffix).
    return string_format( "%s %s", format_volume( volume ).c_str(), volume_units_abbr() );
}

std::string item_capacity_label( const item &it )
{
    if( !it.is_container() ) {
        return std::string();
    }
    const units::volume cap = it.get_total_capacity();
    if( cap <= 0_ml ) {
        return std::string();
    }
    const units::volume used = cap - it.get_remaining_capacity();
    const std::string used_text = used > 0_ml ? volume_label( used ) : std::string( "0" );
    return string_format( "%s / %s", used_text.c_str(), volume_label( cap ).c_str() );
}

std::string item_charge_label( const item &it )
{
    if( it.is_tool() || it.is_gun() || it.is_magazine() ) {
        const int left = it.ammo_remaining();
        // 装弹匣的枪：容量来自弹匣，"left + 剩余空间"才是满装值；直接取
        // ammo_capacity(ammo_type()) 会得到 0，显示成 "17 / 0"。
        const int cap = left + it.remaining_ammo_capacity();
        if( left > 0 || cap > 0 ) {
            return string_format( "%d / %d", left, cap );
        }
    }
    return std::string();
}

std::string item_material_label( const item &it )
{
    std::string out;
    for( const auto &mat : it.made_of() ) {
        if( mat.second <= 0 ) {
            continue;
        }
        const std::string name = mat.first.obj().name();
        if( name.empty() ) {
            continue;
        }
        if( !out.empty() ) {
            out += ", ";
        }
        out += name;
    }
    return out;
}

std::string item_length_label( const item &it )
{
    if( it.length() <= 0_mm ) {
        return std::string();
    }
    return length_to_string( it.length(), true );
}

std::string item_source_label( const item_location &loc )
{
    if( !loc ) {
        return std::string();
    }
    return remove_color_tags( loc.describe( &get_avatar() ) );
}

std::string effect_display_name( const efftype_id &id )
{
    if( !id.is_valid() ) {
        return id.str();
    }
    // effect_type::name is protected; the public effect constructor + disp_name
    // uses the same intensity/name logic as the status panel.
    effect probe( &id.obj() );
    const std::string name = remove_color_tags( probe.disp_name() );
    if( !name.empty() ) {
        return name;
    }
    // Painkillers and antibiotics have no display name at all; their blood test
    // label is the only human-readable name the effect data carries. Effects with
    // neither stay unnamed rather than showing a raw id in a tooltip.
    return remove_color_tags( id->get_blood_analysis_description() );
}

tip_block build_extended_basic_block( const item &it, const item_location &loc )
{
    tip_block block;
    tip_add( block, ui_txt( "Materials" ),
             "<stat>" + item_material_label( it ) + "</stat>" );
    tip_add( block, ui_txt( "Length" ), tag_numbers( item_length_label( it ) ) );
    tip_add( block, ui_txt( "Source" ), item_source_label( loc ) );
    return block;
}

tip_block build_repair_block( const item &it )
{
    tip_block block;
    std::vector<std::string> tools;
    for( const itype_id &tool : it.repaired_with() ) {
        tools.push_back( item::nname( tool ) );
    }
    std::sort( tools.begin(), tools.end() );
    std::string tool_text;
    for( const std::string &name : tools ) {
        if( !tool_text.empty() ) {
            tool_text += ", ";
        }
        tool_text += name;
    }
    tip_add( block, ui_txt( "Repair tools" ), tool_text );

    std::vector<std::string> materials;
    for( const material_id &material : it.type->repairs_with ) {
        materials.push_back( material->name() );
    }
    std::sort( materials.begin(), materials.end() );
    std::string material_text;
    for( const std::string &name : materials ) {
        if( !material_text.empty() ) {
            material_text += ", ";
        }
        material_text += name;
    }
    // Repair materials are <info> in the original (item.cpp:5232).
    tip_add( block, ui_txt( "Repair material" ), "<info>" + material_text + "</info>" );
    return block;
}

tip_block build_properties_block( const item &it )
{
    tip_block block;
    std::vector<iteminfo> properties;
    it.properties_info( properties, &iteminfo_query::all, 1, false );
    if( properties.empty() ) {
        return block;
    }
    // Keep the original tags: the row renders through the markup drawer, which is
    // how the original colours these property lines.
    std::string text = format_item_info( properties, {} );
    while( !text.empty() && ( text.front() == '\n' || text.front() == ' ' ) ) {
        text.erase( text.begin() );
    }
    while( !text.empty() && ( text.back() == '\n' || text.back() == ' ' ) ) {
        text.pop_back();
    }
    tip_add( block, ui_txt( "Properties" ), text );
    return block;
}

std::string food_vitamin_label( const item &it, bool vitamins )
{
    const nutrients nutr = get_avatar().compute_effective_nutrients( it );
    std::vector<std::string> parts;
    for( const auto &entry : nutr.vitamins() ) {
        const vitamin &vit = entry.first.obj();
        const bool is_vitamin = vit.type() == vitamin_type::VITAMIN;
        if( is_vitamin != vitamins || entry.second == 0 ||
            get_avatar().vitamin_rate( entry.first ) == 0_turns ||
            vit.has_flag( "NO_DISPLAY" ) ) {
            continue;
        }
        std::string part = vit.name();
        const std::pair<std::string, std::string> mass =
            entry.first->mass_str_from_units( entry.second );
        if( !mass.first.empty() ) {
            part += " " + mass.first + " " + mass.second;
        }
        if( is_vitamin ) {
            const int rda = get_avatar().vitamin_RDA( entry.first, entry.second );
            if( rda > 0 ) {
                part += string_format( " (%d%%)", rda );
            }
        } else {
            part += string_format( " (%d U)", entry.second );
        }
        parts.push_back( part );
    }
    std::string out;
    for( const std::string &part : parts ) {
        if( !out.empty() ) {
            out += "  ";
        }
        out += part;
    }
    return out;
}

tip_block build_basic_block( const item &it, const item_location &loc, bool detailed )
{
    tip_block block;
    std::string size;
    if( it.weight() > 0_gram ) {
        size = weight_to_string( it.weight() );
    }
    if( it.volume() > 0_ml ) {
        if( !size.empty() ) {
            size += " / ";
        }
        size += volume_label( it.volume() );
    }
    tip_add( block, ui_txt( "Weight / volume" ), tag_numbers( size ) );
    if( detailed ) {
        tip_add( block, ui_txt( "Price" ), tag_numbers( money_text( it.price( false ) ) ) );
        tip_add( block, ui_txt( "Trade value" ), tag_numbers( item_trade_label( it ) ) );
    } else {
        tip_add( block, ui_txt( "Value / trade value" ),
                 tag_numbers( item_price_label( it ) + " / " + item_trade_label( it ) ) );
    }
    if( detailed ) {
        // Material names are <stat> in the original (item.cpp:2391).
        tip_add( block, ui_txt( "Materials" ),
                 "<stat>" + item_material_label( it ) + "</stat>" );
        tip_add( block, ui_txt( "Length" ), tag_numbers( item_length_label( it ) ) );
        tip_add( block, ui_txt( "Source" ), item_source_label( loc ) );
    }
    tip_add( block, ui_txt( "Capacity" ), tag_numbers( item_capacity_label( it ) ) );
    tip_add( block, ( it.is_gun() || it.is_magazine() ) ? ui_txt( "Ammo" ) :
             ui_txt( "Charges" ), tag_numbers( item_charge_label( it ) ) );
    tip_add( block, ui_txt( "Durability" ), tag_numbers( item_damage_label( it ) ) );
    return block;
}

tip_block build_armor_block( const item &it, const bodypart_id &bp, bool has_bp, bool detailed )
{
    tip_block block;
    if( !it.is_armor() ) {
        return block;
    }
    const int coverage = has_bp ? it.get_coverage( bp ) : it.get_avg_coverage();
    const int warmth = has_bp ? it.get_warmth( bp ) : it.get_warmth();
    const int encumber = has_bp ? it.get_encumber( get_avatar(), bp ) :
                          it.get_avg_encumber( get_avatar() );
    // Coverage, warmth and encumbrance are one fit line: separate rows made the
    // armor tooltip taller than its information density justified.
    std::string fit;
    if( coverage > 0 ) {
        fit += string_format( "%d%%", coverage );
    }
    if( warmth > 0 ) {
        if( !fit.empty() ) {
            fit += " / ";
        }
        fit += string_format( "%d", warmth );
    }
    if( encumber > 0 ) {
        if( !fit.empty() ) {
            fit += " / ";
        }
        fit += string_format( "%d", encumber );
    }
    tip_add( block, ui_txt( "Coverage / warmth / encumbrance" ), tag_numbers( fit ) );
    std::string protection;
    int protection_count = 0;
    const std::pair<const char *, const char *> types[] = {
        { "Bash", "bash" }, { "Cut", "cut" }, { "Bullet", "bullet" },
        { "Acid", "acid" }, { "Fire", "heat" }
    };
    for( const auto &type : types ) {
        const float value = it.resist( damage_type_id( type.second ), false,
                                       has_bp ? bp : bodypart_id(), 50 );
        if( value <= 0.0f ) {
            continue;
        }
        // 三项一行：五项防护在窄卡片里会顶到右缘，酸防护的数值因此被截断。
        if( protection_count > 0 ) {
            protection += protection_count % 3 == 0 ? "\n" : "  ";
        }
        protection += string_format( "%s %.1f", ui_txt( type.first ), value );
        ++protection_count;
    }
    tip_add( block, ui_txt( "Protection" ), tag_numbers( protection ) );
    tip_add( block, ui_txt( "Comfort" ),
             it.is_comfortable() ? ui_txt( "Comfortable" ) : ui_txt( "Uncomfortable" ) );
    if( detailed ) {
        tip_add( block, ui_txt( "Breathability" ),
                 tag_numbers( string_format( "%d", static_cast<int>( it.breathability() ) ) ) );
    }
    return block;
}

tip_block build_tool_block( const item &it, bool detailed )
{
    tip_block block;
    // Tool qualities are a compact capability list, not a vertical original-info
    // dump: one wrapped row keeps a tooltip small while still showing every quality.
    std::string qualities;
    for( const auto &entry : it.type->qualities ) {
        const quality &def = entry.first.obj();
        if( entry.second <= 0 || def.name.empty() ) {
            continue;
        }
        if( !qualities.empty() ) {
            qualities += "  ";
        }
        qualities += string_format( "%s %d", def.name.translated(), entry.second );
    }
    for( const auto &entry : it.type->charged_qualities ) {
        const quality &def = entry.first.obj();
        if( entry.second <= 0 || def.name.empty() ) {
            continue;
        }
        if( !qualities.empty() ) {
            qualities += "  ";
        }
        qualities += string_format( "%s %d (%s)", def.name.translated(), entry.second,
                                    ui_txt( "Charged" ) );
    }
    if( !qualities.empty() ) {
        // Quality names and levels are <info> in the original (item.cpp:5315).
        tip_add( block, ui_txt( "Tool" ), "<info>" + qualities + "</info>" );
    }
    ( void )detailed;
    return block;
}

tip_block build_melee_block( const item &it )
{
    tip_block block;
    // A mixed-damage weapon must show every damage type once any type crosses
    // the visibility threshold; listing only the highest value hides, e.g. the
    // electric component of a cut/electric blade.
    std::vector<std::pair<std::string, int>> damages;
    bool above_threshold = false;
    for( const damage_type &type : damage_type::get_all() ) {
        const int value = it.damage_melee( type.id );
        if( value > 0 ) {
            damages.emplace_back( type.name.translated(), value );
        }
        if( value > 4 ) {
            above_threshold = true;
        }
    }
    if( !above_threshold ) {
        return block;
    }
    std::string damage_text;
    for( const auto &entry : damages ) {
        if( !damage_text.empty() ) {
            damage_text += "  ";
        }
        damage_text += string_format( "%s %d", entry.first, entry.second );
    }
    damage_text += string_format( "  %s %+d", ui_txt( "To-hit" ), it.get_to_hit() );
    tip_add( block, ui_txt( "Melee" ), tag_numbers( damage_text ) );
    const int attack_moves = it.attack_time( get_avatar() );
    if( attack_moves > 0 ) {
        tip_add( block, ui_txt( "Attack moves" ),
                 tag_numbers( string_format( "%d", attack_moves ) ) );
    }
    return block;
}

tip_block build_gun_block( const item &it )
{
    tip_block block;
    if( !it.is_gun() ) {
        return block;
    }
    const int damage = static_cast<int>( std::lround( it.gun_damage( true ).total_damage() ) );
    if( damage > 0 ) {
        tip_add( block, ui_txt( "Gun damage" ), tag_numbers( string_format( "%d", damage ) ) );
    }
    const int range = it.gun_range( &get_avatar() );
    if( range > 0 ) {
        tip_add( block, ui_txt( "Range" ), tag_numbers( string_format( "%d", range ) ) );
    }
    const int dispersion = it.gun_dispersion( true, false );
    if( dispersion > 0 ) {
        tip_add( block, ui_txt( "Dispersion" ),
                 tag_numbers( string_format( "%d", dispersion ) ) );
    }
    const std::string mag = ammo_capacity_text( it );
    if( !mag.empty() ) {
        tip_add( block, ui_txt( "Magazine" ), tag_numbers( mag ) );
    }
    const int reload = it.get_reload_time();
    if( reload > 0 ) {
        tip_add( block, ui_txt( "Reload time" ), tag_numbers( string_format( "%d", reload ) ) );
    }
    return block;
}

tip_block build_med_block( const item &it, bool detailed )
{
    tip_block block;
    const bool medical_tool = it.is_medical_tool();
    if( !it.is_medication() && !medical_tool && !it.type->can_use( "consume_drug" ) ) {
        return block;
    }
    std::vector<std::string> effect_parts;
    std::set<std::string> seen;
    std::string healing;
    int use_moves = 0;
    auto add_effect = [&]( const std::string &name, const std::string &duration ) {
        if( name.empty() ) {
            return;   // nothing to name the effect with; a bare duration reads as noise
        }
        const std::string part = duration.empty() ? name : name + " " + duration;
        const std::string plain = remove_color_tags( part );
        if( seen.insert( plain ).second ) {
            effect_parts.push_back( plain );
        }
    };
    for( const auto &method : it.type->use_methods ) {
        const use_function &use = method.second;
        if( const auto *drug = dynamic_cast<const consume_drug_iuse *>( use.get_actor_ptr() ) ) {
            if( use_moves == 0 ) {
                use_moves = drug->moves;
            }
            for( const effect_data &effect : drug->effects ) {
                const std::string name = effect_display_name( effect.id );
                const std::string duration = effect.permanent ? ui_txt( "Permanent" ) :
                                             to_string_clipped( effect.duration );
                add_effect( name, duration );
            }
        }
        if( const auto *heal = dynamic_cast<const heal_actor *>( use.get_actor_ptr() ) ) {
            if( use_moves == 0 ) {
                use_moves = heal->move_cost;
            }
            for( const effect_data &effect : heal->effects ) {
                const std::string name = effect_display_name( effect.id );
                const std::string duration = effect.permanent ? ui_txt( "Permanent" ) :
                                             to_string_clipped( effect.duration );
                add_effect( name, duration );
            }
            // Show the values this character will actually get, including medical
            // skill bonuses; the base heal_actor numbers alone are not intuitive.
            if( heal->head_power > 0.0f ) {
                healing += string_format( "%s +%d", ui_txt( "Head" ),
                                          heal->get_heal_value( get_avatar(), bodypart_id( "head" ) ) );
            }
            if( heal->torso_power > 0.0f ) {
                if( !healing.empty() ) {
                    healing += "  ";
                }
                healing += string_format( "%s +%d", ui_txt( "Torso" ),
                                          heal->get_heal_value( get_avatar(), bodypart_id( "torso" ) ) );
            }
            if( heal->limb_power > 0.0f ) {
                if( !healing.empty() ) {
                    healing += "  ";
                }
                healing += string_format( "%s +%d", ui_txt( "Limbs" ),
                                          heal->get_heal_value( get_avatar(), bodypart_id( "arm_l" ) ) );
            }
            if( heal->bandages_power > 0.0f ) {
                add_effect( ui_txt( "Bandage" ),
                            texitify_healing_power( heal->get_bandaged_level( get_avatar() ) ) );
            }
            if( heal->disinfectant_power > 0.0f ) {
                add_effect( ui_txt( "Disinfect" ),
                            texitify_healing_power( heal->get_disinfected_level( get_avatar() ) ) );
            }
            if( heal->bleed > 0 ) {
                add_effect( ui_txt( "Stop bleeding" ),
                            texitify_healing_power( heal->get_stopbleed_level( get_avatar() ) ) );
            }
            if( heal->bite > 0.0f ) {
                add_effect( ui_txt( "Bite" ), string_format( "%.0f%%", heal->bite * 100.0f ) );
            }
            if( heal->infect > 0.0f ) {
                add_effect( ui_txt( "Infection" ), string_format( "%.0f%%", heal->infect * 100.0f ) );
            }
        }
    }
    tip_add( block, ui_txt( "Healing" ), tag_numbers( healing ) );
    std::string effects;
    for( const std::string &part : effect_parts ) {
        if( !effects.empty() ) {
            effects += "  ";
        }
        effects += part;
    }
    tip_add( block, ui_txt( "Medical effects" ), effects );
    if( use_moves > 0 ) {
        tip_add( block, ui_txt( "Use time" ),
                 tag_numbers( to_string( time_duration::from_moves( use_moves ), true ) ) );
    }
    if( it.get_comestible() ) {
        const islot_comestible &com = *it.get_comestible();
        if( com.stim != 0 ) {
            tip_add( block, ui_txt( "Stimulant" ),
                     tag_numbers( string_format( "%+d", com.stim ) ) );
        }
        if( com.healthy != 0 ) {
            tip_add( block, ui_txt( "Health" ), tag_numbers( string_format( "%+d", com.healthy ) ) );
        }
        const int fun = get_avatar().fun_for( it ).first;
        if( fun != 0 ) {
            tip_add( block, ui_txt( "Enjoyability" ),
             tag_numbers( string_format( "%+d", fun ) ) );
        }
        for( const auto &addiction : com.addictions ) {
            std::string name = addiction.first.str();
            for( const add_type &atype : add_type::get_all() ) {
                if( atype.id == addiction.first ) {
                    const std::string translated = atype.get_name().translated();
                    if( !translated.empty() ) {
                        name = translated;
                    }
                    break;
                }
            }
            tip_add( block, ui_txt( "Addiction" ), name );
        }
    }
    ( void )detailed;
    return block;
}

tip_block build_food_block( const item &it, bool detailed )
{
    tip_block block;
    if( !it.is_food() || it.is_medication() ) {
        return block;
    }
    const int kcal = get_avatar().compute_effective_nutrients( it ).kcal();
    if( kcal != 0 ) {
        tip_add( block, ui_txt( "Calories" ), tag_numbers( string_format( "%d kcal", kcal ) ) );
    }
    if( it.get_comestible() ) {
        const islot_comestible &com = *it.get_comestible();
        if( com.quench != 0 ) {
            tip_add( block, ui_txt( "Quench" ), tag_numbers( string_format( "%d", com.quench ) ) );
        }
        const int fun = get_avatar().fun_for( it ).first;
        if( fun != 0 ) {
            tip_add( block, ui_txt( "Enjoyability" ),
             tag_numbers( string_format( "%+d", fun ) ) );
        }
        if( com.healthy != 0 ) {
            tip_add( block, ui_txt( "Health" ), tag_numbers( string_format( "%+d", com.healthy ) ) );
        }
    }
    if( it.goes_bad() ) {
        tip_add( block, ui_txt( "Spoilage" ),
             tag_numbers( to_string_clipped( it.get_shelf_life() ) ) );
    }
    if( detailed ) {
        tip_add( block, ui_txt( "Vitamins" ), tag_numbers( food_vitamin_label( it, true ) ) );
        tip_add( block, ui_txt( "Other contents" ),
             tag_numbers( food_vitamin_label( it, false ) ) );
        const time_duration consume_time = get_avatar().get_consume_time( it );
        if( consume_time > 0_turns ) {
            tip_add( block, ui_txt( "Consume time" ), tag_numbers( to_string( consume_time, true ) ) );
        }
    }
    return block;
}

tip_block build_book_block( const item &it )
{
    tip_block block;
    if( !it.is_book() || !it.type->book ) {
        return block;
    }
    const std::string skill = it.get_book_skill();
    // The original wraps the skill name in <stat> (item.cpp:4597).
    tip_add( block, ui_txt( "Skill" ), "<stat>" + skill + "</stat>" );
    if( it.type->book->level > 0 ) {
        tip_add( block, ui_txt( "Level" ),
                 tag_numbers( string_format( "%d", it.type->book->level ) ) );
    }
    if( it.type->book->req > 0 ) {
        tip_add( block, ui_txt( "Required" ),
                 tag_numbers( string_format( "%d", it.type->book->req ) ) );
    }
    return block;
}

std::vector<tip_block> build_capability_blocks( const item &it, const bodypart_id &bp,
        bool has_bp, bool detailed )
{
    std::vector<tip_block> blocks;
    blocks.push_back( build_armor_block( it, bp, has_bp, detailed ) );
    blocks.push_back( build_tool_block( it, detailed ) );
    blocks.push_back( build_melee_block( it ) );
    blocks.push_back( build_gun_block( it ) );
    blocks.push_back( build_med_block( it, detailed ) );
    blocks.push_back( build_food_block( it, detailed ) );
    blocks.push_back( build_book_block( it ) );
    if( detailed ) {
        blocks.push_back( build_repair_block( it ) );
        blocks.push_back( build_properties_block( it ) );
    }
    blocks.erase( std::remove_if( blocks.begin(), blocks.end(),
                                  []( const tip_block &block ) {
        return block.fields.empty();
    } ), blocks.end() );
    return blocks;
}

// Compact tooltip/sheet descriptions are one flowing paragraph: the source
// strings sometimes contain hard line breaks from translation, which read as
// "wrap after a few characters" inside a narrow card. The full detail keeps the
// original formatting.
std::string inline_description( const std::string &text )
{
    std::string out;
    out.reserve( text.size() );
    bool previous_space = false;
    for( char c : text ) {
        if( c == '\n' || c == '\r' ) {
            if( !previous_space ) {
                out += ' ';
                previous_space = true;
            }
        } else if( c == ' ' || c == '\t' ) {
            if( !previous_space ) {
                out += ' ';
                previous_space = true;
            }
        } else {
            out += c;
            previous_space = false;
        }
    }
    while( !out.empty() && out.back() == ' ' ) {
        out.pop_back();
    }
    return out;
}

void draw_wrapped_text( const std::string &text, float width )
{
    if( text.empty() ) {
        return;
    }
    // Some translations carry hard line breaks. Replace them with spaces before
    // folding: a forced break near the start of a line is what makes a long
    // description look like it wraps after a few characters inside a tooltip.
    std::string plain = remove_color_tags( text );
    std::string normalized;
    bool previous_space = false;
    for( const char c : plain ) {
        if( c == '\n' || c == '\r' || c == '\t' || c == ' ' ) {
            if( !previous_space ) {
                normalized += ' ';
                previous_space = true;
            }
        } else {
            normalized += c;
            previous_space = false;
        }
    }
    while( !normalized.empty() && normalized.back() == ' ' ) {
        normalized.pop_back();
    }
    if( normalized.empty() ) {
        return;
    }
    // Fold by actual glyph pixels. The old conversion from pixels to a space
    // count was unstable for CJK text in tooltips/children; measuring each glyph
    // directly keeps every line inside the requested width.
    const float max_width = std::max( 1.0f, width );
    std::string line;
    float line_width = 0.0f;
    for( size_t i = 0; i < normalized.size(); ) {
        const unsigned char lead = static_cast<unsigned char>( normalized[i] );
        size_t len = 1;
        if( ( lead & 0xE0 ) == 0xC0 ) {
            len = 2;
        } else if( ( lead & 0xF0 ) == 0xE0 ) {
            len = 3;
        } else if( ( lead & 0xF8 ) == 0xF0 ) {
            len = 4;
        }
        len = std::min( len, normalized.size() - i );
        const std::string glyph = normalized.substr( i, len );
        const float glyph_width = ImGui::CalcTextSize( glyph.c_str() ).x;
        if( !line.empty() && line_width + glyph_width > max_width ) {
            ImGui::TextUnformatted( line.c_str() );
            line.clear();
            line_width = 0.0f;
        }
        line += glyph;
        line_width += glyph_width;
        i += len;
    }
    if( !line.empty() ) {
        ImGui::TextUnformatted( line.c_str() );
    }
}

void draw_filtered_item_info( const item &it, const std::vector<std::string> &categories,
                              float width )
{
    std::vector<iteminfo> all;
    it.info( false, all );
    if( all.empty() ) {
        return;
    }
    std::vector<iteminfo> selected;
    for( const iteminfo &line : all ) {
        if( categories.empty() ||
            std::find( categories.begin(), categories.end(), line.sType ) != categories.end() ) {
            selected.push_back( line );
        }
    }
    if( selected.empty() ) {
        return;
    }
    draw_wrapped_text( format_item_info( selected, {} ), width );
}

void draw_item_sheet_body( const item &it, const item_location &loc,
                           const std::string &display_name, const bodypart_id &bp,
                           bool has_bp, const std::string &layer_tag, bool include_mechanics )
{
    ImGui::TextUnformatted( display_name.c_str() );
    const std::string category = item_category_label( it );
    if( !category.empty() ) {
        ImGui::SameLine();
        text_meta( "(%s)", category.c_str() );
    }
    if( !layer_tag.empty() ) {
        text_meta( "%s %s", ui_txt( "Layer" ), layer_tag.c_str() );
    }
    ImGui::Separator();
    const float total_width = std::max( 1.0f, ImGui::GetContentRegionAvail().x );
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const float column_width = std::max( 1.0f, ( total_width - gap ) * 0.5f );
    const float column_height = std::max( 1.0f, ImGui::GetContentRegionAvail().y );
    ImGui::BeginChild( "##sheet_left", ImVec2( column_width, column_height ), true );
    const tip_block sheet_basic = build_basic_block( it, loc, true );
    draw_tip_block( sheet_basic, tip_label_width( sheet_basic ) );
    const std::string description = inline_description( it.type->description.translated() );
    if( !description.empty() ) {
        text_meta( "%s", ui_txt( "Description" ) );
        draw_wrapped_text( description, ImGui::GetContentRegionAvail().x );
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild( "##sheet_right", ImVec2( 0.0f, column_height ), true );
    const std::vector<tip_block> sheet_caps = build_capability_blocks( it, bp, has_bp, true );
    draw_tip_blocks( sheet_caps, tip_label_width( sheet_caps ) );
    if( include_mechanics && ImGui::CollapsingHeader( ui_txt( "All mechanics" ) ) ) {
        draw_filtered_item_info( it, {}, ImGui::GetContentRegionAvail().x );
    }
    ImGui::EndChild();
}

} // namespace

void shell_panel::draw_item_tooltip( const row &r )
{
    if( r.it == nullptr ) {
        return;
    }
    const item &it = *r.it;
    const bodypart_id bp;
    const bool extended = ImGui::GetIO().KeyAlt;
    const tip_block basic = build_basic_block( it, r.loc, false );
    const std::vector<tip_block> compact = build_capability_blocks( it, bp, false, false );
    const tip_block basic_ext = extended ? build_extended_basic_block( it, r.loc ) : tip_block();
    const std::vector<tip_block> extras = extended ?
            extra_capability_blocks( compact, build_capability_blocks( it, bp, false, true ) ) :
            std::vector<tip_block>();
    // 宽度策略：保底 320、上限 560；名称、重量/体积、价值/交换价值与卡内所有会画出的行
    // 都参与撑宽（含透镜展开的次要属性），超长的行仍在宽度内折行。
    float label_w = std::max( tip_label_width( basic ), tip_label_width( compact ) );
    if( extended ) {
        label_w = std::max( { label_w, tip_label_width( basic_ext ), tip_label_width( extras ) } );
    }
    label_w = std::min( label_w, ImGui::GetFontSize() * 9.0f );
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float window_pad = ImGui::GetStyle().WindowPadding.x * 2.0f;
    float need = ImGui::CalcTextSize( r.name_plain.c_str() ).x + window_pad;
    const auto measure = [&]( const tip_block &block ) {
        for( const tip_field &field : block.fields ) {
            if( field.value.empty() ) {
                continue;
            }
            const float w = label_w + spacing * 2.0f +
                            ImGui::CalcTextSize( remove_color_tags( field.value ).c_str() ).x;
            need = std::max( need, w + window_pad );
        }
    };
    measure( basic );
    for( const tip_block &block : compact ) {
        measure( block );
    }
    if( extended ) {
        measure( basic_ext );
        for( const tip_block &block : extras ) {
            measure( block );
        }
    }
    const float tip_width = std::max( 320.0f, std::min( need + 4.0f, 560.0f ) );
    ImGui::SetNextWindowSize( ImVec2( tip_width, 0.0f ), ImGuiCond_Always );
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos( 0.0f );
    // 名称按物品自身颜色画：持握/穿着的颜色覆盖规则与左列一致。
    ImGui::PushStyleColor( ImGuiCol_Text, name_color( it, r.worn, r.wielded ) );
    ImGui::TextUnformatted( r.name_plain.c_str() );
    ImGui::PopStyleColor();
    // 分类单独成行：物品名常带括号（弹药、装了弹匣的枪），挤在一行会折成竖排。
    const std::string category = r.cat_name.empty() ? item_category_label( it ) : r.cat_name;
    if( !category.empty() ) {
        text_meta( "%s", category.c_str() );
    }
    // Keep the description's own tags: the drawer colours them like the original
    // and paints untagged text in the dim base colour.
    const std::string description = inline_description( it.type->description.translated() );
    if( !description.empty() ) {
        // A fixed card width makes ImGui's own wrapping use exactly the width
        // the card will have; the old manual fold used a wider synthetic width
        // and produced clipped lines / short orphan lines. Color tags must be
        // stripped first because this path no longer goes through draw_colored_text.
        // 描述字体比名称小一档，焦点落在名称与数值上。
        ImGui::SetWindowFontScale( 0.9f );
        ImGui::PushStyleColor( ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4( kTipDescription ) );
        draw_markup_wrapped( description, ImGui::GetContentRegionAvail().x );
        ImGui::PopStyleColor();
        ImGui::SetWindowFontScale( 1.0f );
    }
    draw_tip_block( basic, label_w );
    draw_tip_blocks( compact, label_w );
    if( extended ) {
        // Alt is an extension of the current tooltip, never a replacement or a
        // second window: keep the compact content above and append only what is
        // not already shown at the bottom.
        ImGui::Separator();
        draw_tip_block( basic_ext, label_w );
        draw_tip_blocks( extras, label_w );
    }
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

void shell_panel::draw_equipment_tooltip( const equip_row &e )
{
    if( e.it == nullptr ) {
        return;
    }
    const item &it = *e.it;
    const bool extended = ImGui::GetIO().KeyAlt;
    const tip_block basic = build_basic_block( it, item_location(), false );
    const std::vector<tip_block> compact = build_capability_blocks( it, e.bp, e.has_bp, false );
    const tip_block basic_ext = extended ? build_extended_basic_block( it, item_location() ) :
                                 tip_block();
    const std::vector<tip_block> extras = extended ?
            extra_capability_blocks( compact, build_capability_blocks( it, e.bp, e.has_bp, true ) ) :
            std::vector<tip_block>();
    float label_w = std::max( tip_label_width( basic ), tip_label_width( compact ) );
    if( extended ) {
        label_w = std::max( { label_w, tip_label_width( basic_ext ), tip_label_width( extras ) } );
    }
    label_w = std::min( label_w, ImGui::GetFontSize() * 9.0f );
    const float tip_width = std::min( ImGui::GetFontSize() * 34.0f,
                                      ImGui::GetIO().DisplaySize.x * 0.48f );
    ImGui::SetNextWindowSize( ImVec2( tip_width, 0.0f ), ImGuiCond_Always );
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos( 0.0f );
    ImGui::PushStyleColor( ImGuiCol_Text, name_color( it, true, false ) );
    ImGui::TextUnformatted( e.name_plain.c_str() );
    ImGui::PopStyleColor();
    ImGui::SameLine();
    text_meta( "(%s)", item_category_label( it ).c_str() );
    if( !e.layer_tag.empty() ) {
        text_meta( "%s %s", ui_txt( "Layer" ), e.layer_tag.c_str() );
    }
    // Keep the description's own tags: the drawer colours them like the original
    // and paints untagged text in the dim base colour.
    const std::string description = inline_description( it.type->description.translated() );
    if( !description.empty() ) {
        ImGui::SetWindowFontScale( 0.9f );
        ImGui::PushStyleColor( ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4( kTipDescription ) );
        draw_markup_wrapped( description, ImGui::GetContentRegionAvail().x );
        ImGui::PopStyleColor();
        ImGui::SetWindowFontScale( 1.0f );
    }
    draw_tip_block( basic, label_w );
    draw_tip_blocks( compact, label_w );
    if( extended ) {
        ImGui::Separator();
        draw_tip_block( basic_ext, label_w );
        draw_tip_blocks( extras, label_w );
    }
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

// 快捷栏绑定（docs/58 §7.8）：在物品菜单里选好用法后，等玩家按 1–0 指定槽位。
// 这里只存“待绑”状态；真正的写入走 ui_shell::hotbar_assign_item。
static bool g_hotbar_bind_wait = false;
static std::string g_hotbar_bind_type;
static std::string g_hotbar_bind_verb;
static std::string g_hotbar_bind_name;

static void hotbar_bind_commit( int ch )
{
    g_hotbar_bind_wait = false;
    const int slot = ch == '0' ? 9 : ( ch >= '1' && ch <= '9' ? ch - '1' : -1 );
    if( slot < 0 || g_hotbar_bind_type.empty() ) {
        add_msg( m_info, ui_txt( "Hotbar binding canceled." ) );
        return;
    }
    ui_shell::hotbar_assign_item( slot, g_hotbar_bind_type, g_hotbar_bind_verb );
    add_msg( m_info, ui_txt( "%s bound to hotbar %d." ),
             g_hotbar_bind_name.c_str(), slot == 9 ? 0 : slot + 1 );
}

// The menu keeps two short rows: the type-based default bind, and a picker for
// the other verbs. Labels stay short so the menu no longer widens around the
// five long bind rows.
static const char *const hotbar_bind_verbs[] = {
    "activate", "throw", "eat", "read", "wield"
};
static const char *const hotbar_bind_labels[] = {
    "Use", "Throw", "Eat / drink", "Read", "Wield"
};

// 第一个按钮的“默认用法”按物品类型选：食物/饮料吃、书读、枪械与武器类持握，
// 工具与其余物品保持使用。枪械的 activate 是改枪（装模组），装备/手持才更通用。
static std::string hotbar_default_verb( const item &it )
{
    if( it.is_food() ) {
        return "eat";
    }
    if( it.is_book() ) {
        return "read";
    }
    if( it.is_gun() ) {
        return "wield";
    }
    if( it.is_maybe_melee_weapon() && !it.is_tool() ) {
        return "wield";
    }
    return "activate";
}

static void hotbar_bind_wait_begin( const std::string &type, const std::string &name,
                                    const std::string &verb )
{
    g_hotbar_bind_wait = true;
    g_hotbar_bind_type = type;
    g_hotbar_bind_verb = verb;
    g_hotbar_bind_name = name;
    add_msg( m_info, ui_txt( "Press 1-0 to bind to a hotbar slot." ) );
}

// Out-of-range selection is a cancel.
static void hotbar_picker_choose( shell_panel &panel, int sel )
{
    panel.hotbar_picker_open = false;
    if( sel < 0 || sel >= static_cast<int>( sizeof( hotbar_bind_verbs ) /
                                            sizeof( hotbar_bind_verbs[0] ) ) ) {
        return;
    }
    hotbar_bind_wait_begin( panel.hotbar_picker_type, panel.hotbar_picker_name,
                            hotbar_bind_verbs[sel] );
}

// Accept top-row digits, and keypad digits when the context delivers codes.
static int hotbar_bind_slot( const input_event &raw )
{
    const int ch = raw.get_first_input();
    if( raw.type == input_event_t::keyboard_char ) {
        return ch >= '0' && ch <= '9' ? ch : -1;
    }
    if( raw.type == input_event_t::keyboard_code ) {
        if( ch >= '0' && ch <= '9' ) {
            return ch;
        }
        if( ch == keycode::kp_0 ) {
            return '0';
        }
        if( ch >= keycode::kp_1 && ch <= keycode::kp_9 ) {
            return '1' + ( ch - keycode::kp_1 );
        }
    }
    return -1;
}

void shell_panel::draw_item_context_menu_at( item_location loc )
{
    item *itp = loc.get_item();
    if( itp == nullptr ) {
        text_disabled( "%s", ui_txt( "Item no longer there" ) );
        return;
    }
    const bool carried = loc.where_recursive() == item_location::type::character;
    // The X menu has no pointer origin; reuse the selected row anchor there.
    const ImVec2 anchor = keyboard_context_menu_active ? keyboard_float_anchor() :
                          ImGui::GetIO().MousePos;
    keyboard_context_actions.clear();
    keyboard_context_labels.clear();

    // Both the mouse popup and the X-opened keyboard menu use this list. The
    // mouse path draws normal MenuItem rows; the keyboard path draws Selectable
    // rows so the input loop can highlight and activate one by index.
    const ImU32 normal_col = ImGui::GetColorU32( ImGuiCol_Text );
    auto add_entry = [&]( const std::string &label, ImU32 color,
                          std::function<void()> action ) {
        const int index = static_cast<int>( keyboard_context_actions.size() );
        keyboard_context_actions.push_back( action );
        keyboard_context_labels.push_back( label );
        bool clicked = false;
        ImGui::PushStyleColor( ImGuiCol_Text, color );
        if( keyboard_context_menu_active ) {
            clicked = ImGui::Selectable( label.c_str(),
                                         index == keyboard_context_sel );
        } else {
            clicked = ImGui::MenuItem( label.c_str() );
        }
        ImGui::PopStyleColor();
        if( clicked ) {
            action();
            ImGui::CloseCurrentPopup();
        }
    };
    auto add_separator = []() {
        ImGui::Separator();
    };

    add_entry( ui_txt( "Details…" ), normal_col, [this, loc, itp]() {
        open_item_detail( loc, itp->tname(), true );
    } );
    add_separator();

    bool any = false;
    if( !carried ) {
        any = true;
        // The row is the default unit: "Pick up" takes the whole merged row.
        // "Pick up…" is the deliberate quantity variant.
        add_entry( ui_txt( "Pick up" ), normal_col, [this, loc, anchor]() {
            queued_ctx = queued_context{};
            queued_ctx.kind = queued_kind::pickup;
            queued_ctx.loc = loc;
            queued_ctx.items = row_item_locations( loc );
            queued_ctx.quantity = 0;
            queued_ctx.all = true;
            queued_ctx.anchor = anchor;
        } );
        add_entry( ui_txt( "Pick up…" ), normal_col, [this, loc]() {
            open_quantity_dialog_at( loc, true );
        } );
        add_separator();
    }

    const ImU32 green = ImGui::GetColorU32( ImVec4( 0.55f, 0.90f, 0.55f, 1.0f ) );
    const ImU32 red = ImGui::GetColorU32( ImVec4( 0.95f, 0.55f, 0.45f, 1.0f ) );
    int last_group = -1;
    // 引擎的 inventory_item_actions() 不给"已手持物"提供卸下，这里补一条。
    std::vector<game::item_action_hint> actions = g->inventory_item_actions( loc );
    if( loc && get_avatar().is_wielding( *loc ) ) {
        game::item_action_hint unwield_hint;
        unwield_hint.id = "unwield";
        unwield_hint.rating = 0;
        actions.insert( actions.begin(), unwield_hint );
    }
    for( const game::item_action_hint &hint : actions ) {
        // cant is hidden by design; good/iffy stay visible and are color coded.
        if( hint.rating >= 2 ) {
            continue;
        }
        // The shell's reload picker always asks which ammo to use, so the original
        // "part reload" entry would be "Reload…" under a second name.
        if( hint.id == "part_reload" ) {
            continue;
        }
        const int group_id = item_action_group( hint.id );
        if( last_group >= 0 && group_id != last_group ) {
            add_separator();
        }
        last_group = group_id;
        any = true;
        const ImU32 color = hint.rating == 0 ? green : red;
        if( hint.id == "drop" ) {
            // Whole row by default; the quantity dialog is the deliberate variant.
            add_entry( ui_txt( "Drop" ), color, [this, loc, anchor]() {
                queued_ctx = queued_context{};
                queued_ctx.kind = queued_kind::drop;
                queued_ctx.loc = loc;
                queued_ctx.items = row_item_locations( loc );
                queued_ctx.quantity = 0;
                queued_ctx.all = true;
                queued_ctx.anchor = anchor;
            } );
            add_entry( ui_txt( "Drop…" ), color, [this, loc]() {
                open_quantity_dialog_at( loc, false );
            } );
            continue;
        }
        if( hint.id == "reload" && carried && reload_by_hand( *loc ) ) {
            // The shell has its own reload picker; it opens in place instead of
            // handing the screen to the original ammo selector.  Loose items on
            // the map keep the original path, which picks the target up first.
            add_entry( ui_txt( "Reload…" ), color, [this, loc]() {
                open_reload_picker( loc );
            } );
            continue;
        }
        const char *raw_label = item_action_label( hint.id );
        if( raw_label == nullptr ) {
            continue;
        }
        std::string label = raw_label;
        if( !carried && hint.pickup_required ) {
            label = string_format( "%s+%s", ui_txt( "Pick up" ), raw_label );
        }
        const std::string action_id = hint.id;
        const bool pickup_required = hint.pickup_required;
        add_entry( label, color, [this, loc, action_id, carried, pickup_required,
                                  anchor]() {
            if( action_id == "activate" && item_activates_in_place( loc ) ) {
                queued_ctx = queued_context{};
                queued_ctx.kind = queued_kind::action;
                queued_ctx.loc = loc;
                queued_ctx.action = action_id;
                queued_ctx.pickup_first = !carried && pickup_required;
                queued_ctx.anchor = anchor;
            } else if( action_id == "open" && loc.get_item() != nullptr &&
                       loc.get_item()->is_container() ) {
                // Opening a container is a view change inside this shell, not a
                // native inventory detour; process_queued_context focuses it.
                queued_ctx = queued_context{};
                queued_ctx.kind = queued_kind::action;
                queued_ctx.loc = loc;
                queued_ctx.action = action_id;
                queued_ctx.anchor = anchor;
            } else if( item_action_is_modal( action_id ) ) {
                pending_item_action = action_id;
                pending_item_action_loc = loc;
                done = true;
                // Every modal action is a detour: once its native menu or
                // activity ends, return to the inventory where the player was.
                // Without this only activate/throw came back.
                queue_reopen();
            } else if( !carried && pickup_required ) {
                queued_ctx = queued_context{};
                queued_ctx.kind = queued_kind::action;
                queued_ctx.loc = loc;
                queued_ctx.action = action_id;
                queued_ctx.pickup_first = true;
                queued_ctx.anchor = anchor;
            } else {
                queued_ctx = queued_context{};
                queued_ctx.kind = queued_kind::action;
                queued_ctx.loc = loc;
                queued_ctx.action = action_id;
                queued_ctx.anchor = anchor;
            }
        } );
    }
    if( !any ) {
        text_disabled( "%s", ui_txt( "No available action; details are still available." ) );
    }
    // Hotbar binding (docs/58 §7.8): two compact rows. The first binds use
    // directly; the second opens the verb picker.
    add_separator();
    {
        const ImU32 hotbar_col = ImGui::GetColorU32( ImVec4( 0.55f, 0.78f, 0.95f, 1.0f ) );
        const std::string hot_type = loc->typeId().str();
        const std::string hot_name = itp->tname( 1 );
        const std::string hot_def_verb = hotbar_default_verb( *itp );
        add_entry( ui_txt( "Hotbar" ), hotbar_col, [hot_type, hot_name, hot_def_verb]() {
            hotbar_bind_wait_begin( hot_type, hot_name, hot_def_verb );
        } );
        add_entry( ui_txt( "Hotbar…" ), hotbar_col,
        [this, hot_type, hot_name, anchor]() {
            hotbar_picker_open = true;
            hotbar_picker_sel = 0;
            hotbar_picker_open_frame = ImGui::GetFrameCount();
            hotbar_picker_anchor = anchor;
            hotbar_picker_type = hot_type;
            hotbar_picker_name = hot_name;
        } );
    }
    // Not part of the vanilla action list, but part of the modern page.
    if( itp->is_armor() ) {
        add_separator();
        add_entry( ui_txt( "Hide / show (appearance)" ), normal_col, [this]() {
            bool leave = false;
            do_context_action( "hide", leave );
        } );
    }
    if( keyboard_context_actions.empty() ) {
        keyboard_context_sel = 0;
    } else {
        keyboard_context_sel = std::max( 0, std::min( keyboard_context_sel,
                                                     static_cast<int>( keyboard_context_actions.size() ) - 1 ) );
    }
}

void shell_panel::draw_item_context_menu( int row_index )
{
    if( row_index < 0 || row_index >= static_cast<int>( rows.size() ) ) {
        return;
    }
    const row &r = rows[static_cast<size_t>( row_index )];
    if( !r.it ) {
        return;
    }
    draw_item_context_menu_at( r.loc );
}


// Full item::info is a mix of flowing description and fixed-width ASCII art.
// The generic color renderer word-wraps every line; when the wrap column lands
// below 41 cells it also folds art rows, which breaks their leading spaces and
// makes the picture look shifted. Art rows are never wider than 41 cells
// (ascii_art_width in ascii_art.cpp), so only wrap rows beyond that width.
static void draw_detail_text( const std::string &text, float wrap_width )
{
    constexpr int art_width = 41;
    size_t start = 0;
    while( true ) {
        const size_t end = text.find( '\n', start );
        const std::string line = text.substr( start, end == std::string::npos ?
                                              std::string::npos : end - start );
        const int cells = utf8_width( remove_color_tags( line ) );
        const bool art_row = cells <= art_width;
        // Text items add ItemSpacing.y between lines. Art rows are meant to
        // touch, otherwise a vertical box-drawing border becomes dashed.
        if( art_row ) {
            ImGui::PushStyleVar( ImGuiStyleVar_ItemSpacing,
                                 ImVec2( ImGui::GetStyle().ItemSpacing.x, 0.0f ) );
        }
        cataimgui::draw_colored_text( line, art_row ? 0.0f : wrap_width );
        if( art_row ) {
            ImGui::PopStyleVar();
        }
        if( end == std::string::npos ) {
            break;
        }
        start = end + 1;
    }
}

void shell_panel::draw_item_detail()
{
    const std::string clean_name = remove_color_tags( detail_name.empty() ?
                                   std::string( ui_txt( "Details" ) ) : detail_name );
    const std::string title = clean_name + "###ui_shell_detail";
    const bool popup_open = ImGui::IsPopupOpen( title.c_str() );
    if( !show_detail && !popup_open ) {
        return;
    }
    if( !popup_open ) {
        const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
        ImGui::SetNextWindowPos( center, ImGuiCond_Appearing, ImVec2( 0.5f, 0.5f ) );
        // 详情窗原为 0.72 屏，长条目要滚很多次；放大到 0.86 屏，仍留边距。
        ImGui::SetNextWindowSize( ImVec2( ImGui::GetIO().DisplaySize.x * 0.86f,
                                         ImGui::GetIO().DisplaySize.y * 0.86f ),
                                  ImGuiCond_Appearing );
        ImGui::OpenPopup( title.c_str() );
    }
    const ImVec4 popup_bg( 0.060f, 0.055f, 0.050f, 1.0f );
    ImGui::PushStyleColor( ImGuiCol_PopupBg, popup_bg );
    ImGui::PushStyleColor( ImGuiCol_WindowBg, popup_bg );
    if( ImGui::BeginPopupModal( title.c_str(), &show_detail,
                                ImGuiWindowFlags_NoNav ) ) {
        ImGui::BringWindowToDisplayFront( ImGui::GetCurrentWindow() );
        if( !show_detail ) {
            ImGui::CloseCurrentPopup();
        } else if( !detail_loc || detail_loc.get_item() == nullptr ) {
            text_disabled( "%s", ui_txt( "Item no longer there" ) );
        } else if( detail_full ) {
            ImGui::PushStyleColor( ImGuiCol_Text, name_color( *detail_loc.get_item(), true, false ) );
            ImGui::TextUnformatted( clean_name.c_str() );
            ImGui::PopStyleColor();
            ImGui::Separator();
            ImGui::BeginChild( "##detail_full_scroll", ImVec2( 0.0f, 0.0f ), false,
                               ImGuiWindowFlags_AlwaysVerticalScrollbar );
            const float width = std::max( 1.0f, ImGui::GetContentRegionAvail().x );
            draw_detail_text( detail_text, width );
            ImGui::EndChild();
        } else {
            const item &it = *detail_loc.get_item();
            draw_item_sheet_body( it, detail_loc, clean_name, bodypart_id(), false, "", true );
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor( 2 );
}

void shell_panel::do_context_action( const std::string &id, bool &leave )
{
    avatar &u = get_avatar();
    const item_location loc = focused_item_loc();
    const std::string label = focused_item_name();
    if( id == "wear" || id == "takeoff" || id == "wield" || id == "use" || id == "drop" ) {
        if( !loc ) {
            footer = ui_txt( "No item selected" );
            return;
        }
        operation op;
        op.items.push_back( loc );
        op.label = label;
        op.quantity = quantity;
        op.k = id == "wear" ? operation::kind::wear :
               id == "takeoff" ? operation::kind::takeoff :
               id == "wield" ? operation::kind::wield :
               id == "use" ? operation::kind::use : operation::kind::drop;
        execute( op, leave );
        return;
    }
    if( id == "change_side" ) {
        if( !loc || loc.get_item() == nullptr ) {
            footer = ui_txt( "No item selected" );
        } else if( !loc.get_item()->is_sided() ) {
            footer = ui_txt( "This item is not left/right specific" );
        } else if( item_location side_loc = loc; !u.change_side( side_loc, false ) ) {
            footer = ui_txt( "Cannot switch sides due to layer order or rigid limits" );
        } else {
            footer = ui_txt( "Side switched" );
            rebuild();
        }
        return;
    }
    if( id == "hide" ) {
        if( !loc || loc.get_item() == nullptr ) {
            footer = ui_txt( "No item selected" );
            return;
        }
        item *it = const_cast<item *>( loc.get_item() );
        if( it->has_flag( flag_hidden_cloth ) ) {
            it->unset_flag( flag_hidden_cloth );
            footer = ui_txt( "Shown (appearance)" );
        } else {
            it->set_flag( flag_hidden_cloth );
            footer = ui_txt( "Hidden (appearance only, not taken off)" );
        }
        rebuild();
        return;
    }
    if( id == "sort_layer" ) {
        u.worn.sort_worn_by_layer();
        u.calc_encumbrance();
        footer = ui_txt( "Restored to layer order" );
        rebuild();
        return;
    }
    if( id == "compare" ) {
        if( !loc || loc.get_item() == nullptr ) {
            footer = ui_txt( "No item selected" );
            return;
        }
        // 对比窗是原版的两栏 ImGui 窗口，必须等壳的窗口撤下来才会画在最上面：
        // 走"关壳 → uistate.open_menu 执行 → 再开壳"，与物品动作的模态流程同一条路。
        pending_item_action = "compare";
        pending_item_action_loc = loc;
        queue_reopen();
        leave = true;
        return;
    }
    footer = ui_txt( "This action is not wired to the new page yet; open the original screen" );
}
void shell_panel::save_session()
{
}

void shell_panel::pane_title( const char *label, pane p, float max_width )
{
    // Draw the focus triangle as a shape, not a font glyph: TextDisabled resolves
    // to c_unset (black) in this theme and some fallback fonts render the arrow
    // glyph just as dark, which made the active-pane marker disappear.
    const float fsize = ImGui::GetFontSize();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float h = ImGui::GetTextLineHeight();
    const bool clip = max_width > 0.0f;
    if( clip ) {
        ImGui::PushClipRect( p0, ImVec2( p0.x + max_width, p0.y + h ), true );
    }
    ImGui::Dummy( ImVec2( fsize * 0.9f, h ) );
    if( vs.focus == p ) {
        ImGui::GetWindowDrawList()->AddTriangleFilled(
            ImVec2( p0.x + fsize * 0.2f, p0.y + h * 0.3f ),
            ImVec2( p0.x + fsize * 0.2f, p0.y + h * 0.7f ),
            ImVec2( p0.x + fsize * 0.7f, p0.y + h * 0.5f ),
            IM_COL32( 166, 242, 184, 255 ) );
        ImGui::SameLine( 0.0f, fsize * 0.2f );
        ImGui::TextColored( ImVec4( 0.65f, 0.95f, 0.72f, 1.0f ), "%s", label );
    } else {
        ImGui::SameLine( 0.0f, fsize * 0.2f );
        text_meta( "%s", label );
    }
    if( clip ) {
        ImGui::PopClipRect();
    }
}

void shell_panel::draw_capacity_bar( float used, float cap, float width )
{
    if( cap <= 0.0f ) {
        return;
    }
    const float h = std::max( 2.0f, ImGui::GetFontSize() * 0.25f );
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float ratio = std::max( 0.0f, std::min( 1.0f, used / cap ) );
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled( p, ImVec2( p.x + width, p.y + h ), IM_COL32( 60, 60, 60, 255 ) );
    dl->AddRectFilled( p, ImVec2( p.x + width * ratio, p.y + h ), IM_COL32( 150, 180, 210, 255 ) );
    ImGui::Dummy( ImVec2( width, h ) );
}

void shell_panel::draw_key_profile_controls()
{
    const bool user_profile = inp_mngr.profile_uses_user();
    const bool modern_profile = inp_mngr.profile_is_modern();

    text_meta( "%s", ui_txt( "Current key profile" ) );
    ImGui::SameLine();
    if( user_profile && !inp_mngr.active_profile_path().empty() ) {
        ImGui::TextUnformatted( std::filesystem::path(
                                    inp_mngr.active_profile_path() ).stem().u8string().c_str() );
    } else {
        ImGui::TextUnformatted( ui_txt( "Read-only defaults" ) );
    }
    ImGui::SameLine();
    if( ImGui::Button( ui_txt( "Restore defaults" ) ) ) {
        inp_mngr.reload_profile( modern_profile, false );
        rebuild_key_rows( true );
        key_profile_message = ui_txt( "Defaults restored. Presets were not changed." );
    }

    ImGui::Separator();
    text_meta( "%s", ui_txt( "Key presets" ) );
    if( !key_presets_loaded ) {
        key_presets_ = list_key_presets();
        key_presets_loaded = true;
        if( key_preset_sel >= static_cast<int>( key_presets_.size() ) ) {
            key_preset_sel = key_presets_.empty() ? -1 : 0;
        }
    }
    ImGui::SetNextItemWidth( ImGui::GetFontSize() * 15.0f );
    ImGui::InputText( "##preset_name", key_preset_name, IM_ARRAYSIZE( key_preset_name ) );
    ImGui::SameLine();
    const char *preview = key_preset_sel >= 0 &&
                          key_preset_sel < static_cast<int>( key_presets_.size() )
                          ? key_presets_[key_preset_sel].c_str()
                          : ui_txt( "Select a preset" );
    ImGui::SetNextItemWidth( ImGui::GetFontSize() * 12.0f );
    if( ImGui::BeginCombo( "##preset_list", preview ) ) {
        for( int i = 0; i < static_cast<int>( key_presets_.size() ); ++i ) {
            const bool selected = i == key_preset_sel;
            if( ImGui::Selectable( key_presets_[i].c_str(), selected ) ) {
                key_preset_sel = i;
                std::snprintf( key_preset_name, sizeof( key_preset_name ), "%s",
                               key_presets_[i].c_str() );
            }
            if( selected ) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    if( ImGui::Button( ui_txt( "Save current as preset" ) ) ) {
        if( save_key_preset( key_preset_name ) ) {
            key_profile_message = ui_txt( "Preset saved." );
            key_presets_ = list_key_presets();
            key_preset_sel = -1;
            for( int i = 0; i < static_cast<int>( key_presets_.size() ); ++i ) {
                if( key_presets_[i] == safe_key_preset_name( key_preset_name ) ) {
                    key_preset_sel = i;
                    break;
                }
            }
        } else {
            key_profile_message = ui_txt( "Could not save the preset." );
        }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled( key_preset_sel < 0 );
    if( ImGui::Button( ui_txt( "Apply" ) ) ) {
        if( key_preset_sel >= 0 &&
            apply_key_preset( key_presets_[key_preset_sel], modern_profile ) ) {
            key_profile_message = ui_txt( "Preset applied. Defaults were not changed." );
            rebuild_key_rows( true );
        } else {
            key_profile_message = ui_txt( "Could not apply the preset." );
        }
    }
    ImGui::SameLine();
    if( ImGui::Button( ui_txt( "Delete" ) ) && key_preset_sel >= 0 &&
            key_preset_sel < static_cast<int>( key_presets_.size() ) ) {
        const cata_path preset = key_preset_path( key_presets_[key_preset_sel] );
        const bool active_preset = modern_profile && inp_mngr.profile_uses_user() &&
                                   preset.generic_u8string() ==
                                   PATH_INFO::user_keybindings_shell().generic_u8string();
        std::error_code ec;
        if( std::filesystem::remove( preset.get_unrelative_path(), ec ) ) {
            key_profile_message = ui_txt( "Preset deleted." );
            if( active_preset ) {
                inp_mngr.reload_profile( modern_profile, false );
                rebuild_key_rows( true );
            }
        } else {
            key_profile_message = ui_txt( "Could not delete the preset." );
        }
        key_presets_ = list_key_presets();
        key_preset_sel = key_presets_.empty() ? -1 : 0;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if( ImGui::Button( ui_txt( "Import / refresh" ) ) ) {
        key_presets_ = list_key_presets();
        key_preset_sel = key_presets_.empty() ? -1 : 0;
        key_profile_message = ui_txt( "Preset folder scanned." );
    }
    if( !key_profile_message.empty() ) {
        text_meta( "%s", key_profile_message.c_str() );
    }
    ImGui::TextWrapped( "%s", ui_txt(
                            "Presets are full snapshots in config/keybindings_presets. Apply replaces the auto preset; the read-only defaults are never changed." ) );
    ImGui::Separator();
}

void shell_panel::draw_key_rows_list( float list_h )
{
    const float key_list_height = std::max( ImGui::GetFontSize() * 8.0f, list_h );
    ImGui::BeginChild( "##key_list", ImVec2( 0.0f, key_list_height ),
                       ImGuiChildFlags_Border | ImGuiChildFlags_AlwaysUseWindowPadding );
    if( key_rows_.empty() ) {
        ImGui::TextDisabled( "%s", ui_txt( "No keybindings for this page." ) );
    }
    float label_w = ImGui::GetFontSize() * 17.0f;
    for( const key_row_view &row : key_rows_ ) {
        label_w = std::max( label_w,
                            ImGui::CalcTextSize( row.label.c_str() ).x + ImGui::GetFontSize() );
    }
    label_w = std::min( label_w, ImGui::GetFontSize() * 26.0f );
    label_w = std::min( label_w, ImGui::GetContentRegionAvail().x * 0.45f );
    label_w = std::max( label_w, ImGui::GetFontSize() * 10.0f );
    std::string last_section;
    for( int r = 0; r < static_cast<int>( key_rows_.size() ); ++r ) {
        key_row_view &row = key_rows_[r];
        if( row.section != last_section ) {
            if( !last_section.empty() ) {
                ImGui::Spacing();
            }
            text_meta( "%s", ui_txt( row.section.c_str() ) );
            last_section = row.section;
        }
        ImGui::PushID( r + 900 );
        const bool row_selected = r == settings_key_sel_row;
        if( row_selected ) {
            ImGui::TextColored( ImVec4( 0.95f, 0.78f, 0.40f, 1.0f ), ">" );
        } else {
            ImGui::Dummy( ImVec2( ImGui::GetFontSize(), 0.0f ) );
        }
        ImGui::SameLine( ImGui::GetFontSize() * 1.4f );
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted( row.label.c_str() );
        ImGui::SameLine( label_w );
        if( row.chips.empty() ) {
            ImGui::TextDisabled( "%s", ui_txt( "unbound" ) );
            ImGui::SameLine();
        }
        for( int c = 0; c < static_cast<int>( row.chips.size() ); ++c ) {
            const key_chip_view &chip = row.chips[c];
            ImGui::PushID( c );
            const bool chip_selected = row_selected && c == settings_key_sel_chip;
            if( !chip.conflicts.empty() ) {
                ImGui::PushStyleColor( ImGuiCol_Button, ImVec4( 0.48f, 0.14f, 0.14f, 1.0f ) );
                ImGui::PushStyleColor( ImGuiCol_ButtonHovered, ImVec4( 0.62f, 0.20f, 0.20f, 1.0f ) );
                ImGui::PushStyleColor( ImGuiCol_ButtonActive, ImVec4( 0.40f, 0.10f, 0.10f, 1.0f ) );
            }
            const float chip_w = std::max(
                ImGui::GetFontSize() * 3.2f,
                ImGui::CalcTextSize( chip.label.c_str() ).x + ImGui::GetFontSize() * 1.4f );
            if( ImGui::Button( chip.label.c_str(), ImVec2( chip_w, 0.0f ) ) ) {
                settings_key_sel_row = r;
                settings_key_sel_chip = c;
                begin_key_capture( r, c, false );
            }
            if( !chip.conflicts.empty() ) {
                ImGui::PopStyleColor( 3 );
            }
            if( chip_selected ) {
                ImDrawList *dl = ImGui::GetWindowDrawList();
                dl->AddRect( ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                             IM_COL32( 245, 205, 105, 255 ), 3.0f, 0, 2.0f );
            }
            if( ImGui::IsItemHovered() && !chip.conflicts.empty() ) {
                if( ImGui::BeginTooltip() ) {
                    ImGui::TextUnformatted( ui_txt( "Also bound to:" ) );
                    for( const std::string &other : chip.conflicts ) {
                        ImGui::BulletText( "%s", key_action_label( row.contexts.front(), other ).c_str() );
                    }
                    ImGui::EndTooltip();
                }
            }
            ImGui::SameLine();
            ImGui::PopID();
        }
        if( !row.chips.empty() ) {
            ImGui::Dummy( ImVec2( ImGui::GetFontSize() * 0.35f, 0.0f ) );
            ImGui::SameLine();
        }
        if( ImGui::Button( "+", ImVec2( ImGui::GetFontSize() * 1.8f, 0.0f ) ) ) {
            settings_key_sel_row = r;
            settings_key_sel_chip = static_cast<int>( row.chips.size() );
            begin_key_capture( r, -1, true );
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
}

void shell_panel::draw_keybindings_page()
{
    rebuild_key_rows();
    if( key_groups_.empty() ) {
        return;
    }
    const float fsize = ImGui::GetFontSize();
    const float nav_w = fsize * 17.0f;
    ImGui::BeginChild( "##key_nav", ImVec2( nav_w, 0.0f ),
                       ImGuiChildFlags_Border | ImGuiChildFlags_AlwaysUseWindowPadding );
    text_meta( "%s", ui_txt( "Pages & contexts" ) );
    for( int i = 0; i < static_cast<int>( key_groups_.size() ); ++i ) {
        ImGui::PushID( i );
        const bool selected = i == key_group_sel;
        if( ImGui::Selectable( key_groups_[i].label.c_str(), selected ) ) {
            key_group_sel = i;
            settings_key_sel_row = 0;
            settings_key_sel_chip = 0;
            settings_key_pending = key_pending_change();
            rebuild_key_rows( true );
        }
        ImGui::PopID();
    }
    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild( "##key_editor", ImVec2( 0.0f, 0.0f ),
                       ImGuiChildFlags_Border | ImGuiChildFlags_AlwaysUseWindowPadding );
    const key_group &group = key_groups_[key_group_sel];
    ImGui::TextUnformatted( group.label.c_str() );
    ImGui::SameLine();
    ImGui::TextDisabled( "(%d)", static_cast<int>( key_rows_.size() ) );
    const std::string context_id = !group.original_context.empty() ?
                                 group.original_context : group.modern_context;
    if( !context_id.empty() ) {
        const char *context_name = context_display_name( context_id );
        if( group.label != context_name ) {
            text_meta( ui_txt( "Context: %s" ), context_name );
        }
    }
    draw_key_profile_controls();
    const float hint_h = fsize * 3.2f;
    const float list_h = std::max( fsize * 6.0f, ImGui::GetContentRegionAvail().y - hint_h );
    draw_key_rows_list( list_h );
    ImGui::TextWrapped( "%s", ui_txt(
                            "Click a key box to rebind it. Up/Down selects an action, Left/Right selects a key, Enter replaces it, - removes it, + adds a key." ) );
    if( settings_key_pending.active ) {
        ImGui::TextColored( ImVec4( 0.95f, 0.78f, 0.40f, 1.0f ), "%s", ui_txt( "Press a key (Esc cancels)" ) );
    }
    ImGui::EndChild();
}

void shell_panel::draw_settings()
{
    ensure_column_state();
    const char *popup_id = "ui_shell_settings";
    const bool popup_open = ImGui::IsPopupOpen( popup_id );
    if( !show_settings && !popup_open ) {
        return;
    }
    // The gear calls OpenPopup in the same frame, so IsPopupOpen is already
    // true before this function runs. Set the appearing bounds unconditionally;
    // doing it only when !popup_open left the first frame on ImGui's auto size.
    const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos( center, ImGuiCond_Appearing, ImVec2( 0.5f, 0.5f ) );
    ImGui::SetNextWindowSize( ImVec2( ImGui::GetIO().DisplaySize.x * 0.58f,
                                     ImGui::GetIO().DisplaySize.y * 0.62f ),
                              ImGuiCond_Appearing );
    if( !popup_open ) {
        ImGui::OpenPopup( popup_id );
    }
    const ImVec4 popup_bg( 0.060f, 0.055f, 0.050f, 1.0f );
    ImGui::PushStyleColor( ImGuiCol_PopupBg, popup_bg );
    ImGui::PushStyleColor( ImGuiCol_WindowBg, popup_bg );
    if( ImGui::BeginPopupModal( popup_id, &show_settings,
                                ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoTitleBar ) ) {
        ImGui::BringWindowToDisplayFront( ImGui::GetCurrentWindow() );
        if( !show_settings ) {
            settings_key_pending = key_pending_change();
            ImGui::CloseCurrentPopup();
        } else {
            if( ImGui::IsWindowAppearing() || settings_scale_pct < 0 ) {
                settings_scale_pct = shell_options().content_scale;
            }
            ImGui::TextUnformatted( ui_txt( "UI settings" ) );
            ImGui::Separator();
            if( ImGui::BeginTabBar( "##settings_tabs" ) ) {
                if( ImGui::BeginTabItem( ui_txt( "Columns" ) ) ) {
                    settings_tab = 0;
                    settings_key_pending = key_pending_change();
                    const bool content_tab = !settings_edit_nearby;
                    if( ImGui::RadioButton( ui_txt( "Contents column" ), content_tab ) ) {
                        settings_edit_nearby = false;
                    }
                    ImGui::SameLine();
                    if( ImGui::RadioButton( ui_txt( "Nearby column" ), !content_tab ) ) {
                        settings_edit_nearby = true;
                    }
                    ImGui::Separator();
                    std::vector<column_state> &state = settings_edit_nearby ?
                                                       g_nearby_columns : g_contents_columns;
                    bool columns_changed = false;
                    const float list_height = std::max( ImGui::GetFontSize() * 8.0f,
                                                        ImGui::GetContentRegionAvail().y -
                                                        ImGui::GetFontSize() * 3.0f );
                    ImGui::BeginChild( "##column_list", ImVec2( 0.0f, list_height ), true );
                    const char *last_group = nullptr;
                    for( size_t i = 0; i < state.size(); ++i ) {
                        const column_def *d = find_column_def( state[i].id );
                        if( d == nullptr ) {
                            continue;
                        }
                        if( last_group == nullptr || std::strcmp( last_group, d->group ) != 0 ) {
                            ImGui::SeparatorText( ui_txt( d->group ) );
                            last_group = d->group;
                        }
                        ImGui::PushID( static_cast<int>( i ) + 800 );
                        if( ImGui::Checkbox( "##visible", &state[i].visible ) ) {
                            columns_changed = true;
                        }
                        ImGui::SameLine();
                        ImGui::TextUnformatted( ui_txt( d->label ) );
                        ImGui::SameLine();
                        if( ImGui::SmallButton( "↑" ) && i > 0 ) {
                            std::swap( state[i], state[i - 1] );
                            columns_changed = true;
                        }
                        ImGui::SameLine();
                        if( ImGui::SmallButton( "↓" ) && i + 1 < state.size() ) {
                            std::swap( state[i], state[i + 1] );
                            columns_changed = true;
                        }
                        ImGui::SameLine();
                        if( ImGui::SmallButton( ui_txt( "Reset width" ) ) ) {
                            state[i].width_units = d->default_units;
                            columns_changed = true;
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndChild();
                    if( columns_changed ) {
                        remember_column_state();
                        normalize_sort_specs();
                        refilter();
                        clamp_selection();
                    }
                    ImGui::Separator();
                    if( ImGui::Button( ui_txt( "Reset columns" ) ) ) {
                        reset_column_state( state );
                        g_contents_name_units = 0.0f;
                        g_nearby_name_units = 0.0f;
                        remember_column_state();
                        normalize_sort_specs();
                        refilter();
                        clamp_selection();
                    }
                    ImGui::TextWrapped( "%s", ui_txt( "Drag the separators in the column header to change widths." ) );
                    ImGui::EndTabItem();
                }
                if( ImGui::BeginTabItem( ui_txt( "Interface" ) ) ) {
                    settings_tab = 1;
                    settings_key_pending = key_pending_change();
                    // Keep a local value while the slider is active. Writing the
                    // option (and therefore the font scale) every frame changed
                    // the slider width under the mouse and made the number flicker.
                    ImGui::TextUnformatted( ui_txt( "Content scale" ) );
                    ImGui::SetNextItemWidth( ImGui::GetFontSize() * 12.0f );
                    int slider_scale = settings_scale_pct;
                    if( ImGui::SliderInt( "##content_scale_slider", &slider_scale, 50, 150,
                                          "%d%%" ) ) {
                        settings_scale_pct = slider_scale;
                    }
                    const bool slider_committed = ImGui::IsItemDeactivatedAfterEdit();
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth( ImGui::GetFontSize() * 5.5f );
                    // InputInt rejects EnterReturnsTrue (ImGui asserts on it), so
                    // apply on deactivation or on Enter while the field is active.
                    ImGui::InputInt( "##content_scale_input", &settings_scale_pct, 0, 0 );
                    const bool input_committed = ImGui::IsItemDeactivatedAfterEdit() ||
                                                 ( ImGui::IsItemActive() &&
                                                   ( ImGui::IsKeyPressed( ImGuiKey_Enter ) ||
                                                     ImGui::IsKeyPressed( ImGuiKey_KeypadEnter ) ) );
                    if( settings_scale_pct < 50 ) {
                        settings_scale_pct = 50;
                    } else if( settings_scale_pct > 150 ) {
                        settings_scale_pct = 150;
                    }
                    if( slider_committed || input_committed ) {
                        shell_options().content_scale = settings_scale_pct;
                        save_shell_options();
                    }
                    if( ImGui::Checkbox( ui_txt( "Icon text mode" ), &vs.icon_text ) ) {
                        shell_options().icon_text = vs.icon_text;
                        save_shell_options();
                    }
                    if( ImGui::Checkbox( ui_txt( "Pocket detail" ), &vs.pocket_detail ) ) {
                        shell_options().pocket_detail = vs.pocket_detail;
                        save_shell_options();
                        rebuild();
                        clamp_selection();
                    }
                    ImGui::EndTabItem();
                }
                if( ImGui::BeginTabItem( ui_txt( "Layout" ) ) ) {
                    settings_tab = 3;
                    settings_key_pending = key_pending_change();
                    int wpct = shell_options().window_width;
                    int hpct = shell_options().window_height;
                    ImGui::SetNextItemWidth( ImGui::GetFontSize() * 14.0f );
                    if( ImGui::SliderInt( ui_txt( "Default window width" ), &wpct, 50, 100, "%d%%" ) ) {
                        shell_options().window_width = wpct;
                        save_shell_options();
                    }
                    ImGui::SetNextItemWidth( ImGui::GetFontSize() * 14.0f );
                    if( ImGui::SliderInt( ui_txt( "Default window height" ), &hpct, 50, 100, "%d%%" ) ) {
                        shell_options().window_height = hpct;
                        save_shell_options();
                    }
                    if( ImGui::Button( ui_txt( "Restore default layout" ) ) ) {
                        forget_manual_bounds();
                        forget_column_ratios();
                        forget_icon_layout();
                        forget_avatar_position();
                        reset_column_state( g_contents_columns );
                        reset_column_state( g_nearby_columns );
                        g_contents_name_units = 0.0f;
                        g_nearby_name_units = 0.0f;
                        remember_column_state();
                        normalize_sort_specs();
                        refilter();
                        clamp_selection();
                        ui_shell::character_widths_reset();
                        ui_shell::craft_widths_reset();
                    }
                    if( ImGui::Button( ui_txt( "Reset column widths" ) ) ) {
                        // Same fallback for the character and crafting pages: their
                        // widths are dragged per save and reset independently of the
                        // inventory column catalog above.
                        forget_column_ratios();
                        ui_shell::character_widths_reset();
                        ui_shell::craft_widths_reset();
                    }
                    ImGui::TextWrapped( "%s", ui_txt(
                                            "Drag the separators on the character and crafting pages to change their column widths." ) );
                    ImGui::EndTabItem();
                }
                if( ImGui::BeginTabItem( ui_txt( "Keys" ) ) ) {
                    settings_tab = 2;
                    rebuild_key_rows();
                    if( !key_profile_message.empty() ) {
                        text_meta( "%s", key_profile_message.c_str() );
                    }

                    const float key_list_height = std::max(
                        ImGui::GetFontSize() * 8.0f,
                        ImGui::GetContentRegionAvail().y - ImGui::GetFontSize() * 4.0f );
                    draw_key_rows_list( key_list_height );
                    ImGui::TextWrapped( "%s", ui_txt(
                                            "Click a key box to rebind it. Up/Down selects an action, Left/Right selects a key, Enter replaces it, - removes it, + adds a key." ) );
                    if( settings_key_pending.active ) {
                        ImGui::TextColored( ImVec4( 0.95f, 0.78f, 0.40f, 1.0f ), "%s", ui_txt( "Press a key (Esc cancels)" ) );
                    }
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
            ImGui::Separator();
            if( ImGui::Button( ui_txt( "Close" ), ImVec2( 120, 0 ) ) ) {
                show_settings = false;
                settings_key_pending = key_pending_change();
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor( 2 );
}

void shell_panel::draw_quantity_menu()
{
    const bool popup_open = ImGui::IsPopupOpen( "ui_shell_quantity" );
    if( !show_quantity && !popup_open ) {
        return;
    }
    if( !popup_open ) {
        const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
        ImGui::SetNextWindowPos( center, ImGuiCond_Appearing, ImVec2( 0.5f, 0.5f ) );
        ImGui::OpenPopup( "ui_shell_quantity" );
    }
    const ImVec4 popup_bg( 0.060f, 0.055f, 0.050f, 1.0f );
    ImGui::PushStyleColor( ImGuiCol_PopupBg, popup_bg );
    ImGui::PushStyleColor( ImGuiCol_WindowBg, popup_bg );
    if( ImGui::BeginPopupModal( "ui_shell_quantity", &show_quantity,
                                ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoTitleBar ) ) {
        ImGui::BringWindowToDisplayFront( ImGui::GetCurrentWindow() );
        if( !show_quantity ) {
            ImGui::CloseCurrentPopup();
        } else {
            ImGui::TextUnformatted( ui_txt( "Enter quantity (1–999999)" ) );
            text_meta( "%s", ui_txt( "Only meaningful for splittable stacks; battery charge, currency, etc. do not apply." ) );
            if( want_quantity_focus ) {
                ImGui::SetKeyboardFocusHere();
                want_quantity_focus = false;
            }
            ImGui::SetNextItemWidth( 220.0f );
            char qty_buf[16];
            snprintf( qty_buf, sizeof( qty_buf ), "%s", quantity_text.c_str() );
            const bool enter = ImGui::InputText( "##quantity_edit", qty_buf, sizeof( qty_buf ),
                                                 ImGuiInputTextFlags_CharsDecimal |
                                                 ImGuiInputTextFlags_EnterReturnsTrue );
            if( ImGui::IsItemEdited() ) {
                quantity_text = qty_buf;
                quantity_edit = std::max( 1, std::min( 999999, std::atoi( qty_buf ) ) );
            }
            const auto confirm = [&]( bool all ) {
                if( !quantity_loc || !quantity_loc.get_item() || quantity_items.empty() ) {
                    footer = ui_txt( "Item no longer there" );
                    show_quantity = false;
                    ImGui::CloseCurrentPopup();
                    return;
                }
                queued_ctx = queued_context{};
                queued_ctx.anchor = ImGui::GetIO().MousePos;
                queued_ctx.kind = quantity_for_pickup ? queued_kind::pickup :
                                  queued_kind::drop;
                if( all ) {
                    quantity = 0;
                    queued_ctx.items = quantity_items;
                    queued_ctx.quantity = 0;
                    queued_ctx.all = true;
                } else {
                    quantity = std::max( 1, std::min( quantity_edit, quantity_max ) );
                    count_buf = std::to_string( quantity );
                    int remaining = quantity;
                    for( const item_location &l : quantity_items ) {
                        if( remaining <= 0 ) {
                            break;
                        }
                        if( !l || l.get_item() == nullptr ) {
                            continue;
                        }
                        const int avail = quantity_charge ? l->count() : 1;
                        const int take = std::min( avail, remaining );
                        if( take <= 0 ) {
                            continue;
                        }
                        queued_ctx.items.push_back( l );
                        queued_ctx.quantities.push_back( take );
                        remaining -= take;
                    }
                    if( queued_ctx.items.empty() ) {
                        footer = ui_txt( "Item no longer there" );
                        show_quantity = false;
                        ImGui::CloseCurrentPopup();
                        return;
                    }
                    queued_ctx.quantity = 1;
                }
                queued_ctx.loc = queued_ctx.items.front();
                const int shown = all ? quantity_max : quantity;
                show_quantity = false;
                footer = string_format( quantity_for_pickup ?
                                        ui_txt( "Picking up ×%d…" ) :
                                        ui_txt( "Dropping ×%d…" ), shown );
                ImGui::CloseCurrentPopup();
            };
            if( enter ) {
                confirm( false );
            }
            if( ImGui::Button( ui_txt( "OK" ), ImVec2( 100, 0 ) ) ) {
                confirm( false );
            }
            ImGui::SameLine();
            if( ImGui::Button( ui_txt( "All" ), ImVec2( 100, 0 ) ) ) {
                confirm( true );
            }
            ImGui::SameLine();
            if( ImGui::Button( ui_txt( "Cancel" ), ImVec2( 100, 0 ) ) ) {
                show_quantity = false;
                ImGui::CloseCurrentPopup();
            }
            if( ImGui::IsKeyPressed( ImGuiKey_Escape ) ) {
                show_quantity = false;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    } else if( popup_open ) {
        show_quantity = false;
    }
    ImGui::PopStyleColor( 2 );
}

void shell_panel::open_reload_picker( item_location loc )
{
    if( !loc || loc.get_item() == nullptr ) {
        footer = ui_txt( "Item no longer there" );
        return;
    }
    reload_target = loc;
    reload_options.clear();
    // The same set the original reload picker offers: the gun, the magazine it
    // holds, its gunmods and theirs, kept up to what the character can reach.
    const bool type_match = get_avatar().list_ammo( loc, reload_options, true );
    reload_options.erase( std::remove_if( reload_options.begin(), reload_options.end(),
    []( const item::reload_option & opt ) {
        return !opt.ammo || opt.ammo.get_item() == nullptr;
    } ), reload_options.end() );
    if( reload_options.empty() ) {
        footer = type_match ?
                 string_format( ui_txt( "Cannot load %s right now" ),
                                remove_color_tags( loc->tname() ) ) :
                 string_format( ui_txt( "No ammo for %s" ), remove_color_tags( loc->tname() ) );
        return;
    }
    std::sort( reload_options.begin(), reload_options.end(),
    []( const item::reload_option & a, const item::reload_option & b ) {
        const std::string an = remove_color_tags( a.ammo->tname() );
        const std::string bn = remove_color_tags( b.ammo->tname() );
        if( an != bn ) {
            return an < bn;
        }
        return a.ammo->ammo_remaining() > b.ammo->ammo_remaining();
    } );
    reload_picker_sel = 0;
    show_reload_picker = true;
}

void shell_panel::draw_reload_picker()
{
    const bool popup_open = ImGui::IsPopupOpen( "ui_shell_reload" );
    if( !show_reload_picker && !popup_open ) {
        return;
    }
    if( !popup_open ) {
        const ImVec2 display = ImGui::GetIO().DisplaySize;
        ImGui::SetNextWindowPos( ImVec2( display.x * 0.5f, display.y * 0.35f ),
                                 ImGuiCond_Appearing, ImVec2( 0.5f, 0.0f ) );
        ImGui::OpenPopup( "ui_shell_reload" );
    }
    const ImVec4 popup_bg( 0.060f, 0.055f, 0.050f, 1.0f );
    ImGui::PushStyleColor( ImGuiCol_PopupBg, popup_bg );
    ImGui::PushStyleColor( ImGuiCol_WindowBg, popup_bg );
    if( ImGui::BeginPopupModal( "ui_shell_reload", &show_reload_picker,
                                ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoTitleBar ) ) {
        ImGui::BringWindowToDisplayFront( ImGui::GetCurrentWindow() );
        if( !show_reload_picker ) {
            ImGui::CloseCurrentPopup();
        } else if( !reload_target || reload_target.get_item() == nullptr ) {
            footer = ui_txt( "Item no longer there" );
            show_reload_picker = false;
            ImGui::CloseCurrentPopup();
        } else {
            ImGui::TextUnformatted( string_format( ui_txt( "Reload %s" ),
                                    remove_color_tags( reload_target->tname() ) ).c_str() );
            text_meta( "%s", ui_txt( "Pick what to load (click a row, Esc cancels)" ) );
            const int count = static_cast<int>( reload_options.size() );
            const float line_h = ImGui::GetTextLineHeightWithSpacing();
            const float list_h = std::min( static_cast<float>( count ) * line_h +
                                           ImGui::GetStyle().WindowPadding.y * 2.0f,
                                           ImGui::GetIO().DisplaySize.y * 0.45f );
            ImGui::BeginChild( "##reload_options", ImVec2( ImGui::GetFontSize() * 28.0f, list_h ),
                               true, count > 10 ? ImGuiWindowFlags_AlwaysVerticalScrollbar : 0 );
            for( int i = 0; i < count && show_reload_picker; ++i ) {
                const item::reload_option &opt = reload_options[static_cast<size_t>( i )];
                std::string label = remove_color_tags( opt.ammo->tname() );
                label += opt.ammo->is_ammo() ?
                         string_format( "  ×%d", opt.qty() ) :
                         string_format( "  (%s)", string_format( ui_txt( "%d rounds" ),
                                                                opt.ammo->ammo_remaining() ) );
                label += string_format( "  ·  %d %s", opt.moves(), ui_txt( "AP" ) );
                // Rows are labelled with the ammo name and counts; two stacks of the
                // same kind can read identically, so the id must come from the index.
                ImGui::PushID( i );
                const bool picked = ImGui::Selectable( label.c_str(), i == reload_picker_sel );
                ImGui::PopID();
                if( picked ) {
                    reload_picker_sel = i;
                    queued_ctx = queued_context{};
                    queued_ctx.kind = queued_kind::reload;
                    queued_ctx.loc = opt.target;
                    queued_ctx.items.push_back( opt.ammo );
                    queued_ctx.quantity = 0;
                    queued_ctx.anchor = ImGui::GetIO().MousePos;
                    show_reload_picker = false;
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndChild();
            if( ImGui::Button( ui_txt( "Cancel" ), ImVec2( 100, 0 ) ) ) {
                show_reload_picker = false;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    } else if( popup_open ) {
        show_reload_picker = false;
    }
    ImGui::PopStyleColor( 2 );
}

void shell_panel::draw_liquid_confirm()
{
    // Keep a stable ###id suffix: OpenPopup/BeginPopupModal/IsPopupOpen must hash
    // the same string or the popup opens under one id and is looked up under another.
    const std::string popup_name = std::string( ui_txt( "Pour out liquid?" ) ) +
                                   "###ui_shell_liquid_confirm";
    const char *popup_id = popup_name.c_str();
    const bool popup_open = ImGui::IsPopupOpen( popup_id );
    if( !show_liquid_confirm ) {
        // Esc/keyboard cancel happens outside the draw pass; close the popup on
        // the next frame instead of leaving it open with stale contents.
        if( popup_open && ImGui::BeginPopupModal( popup_id, nullptr,
                ImGuiWindowFlags_NoNav ) ) {
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        return;
    }
    if( !popup_open ) {
        const ImVec2 display = ImGui::GetIO().DisplaySize;
        ImGui::SetNextWindowPos( ImVec2( display.x * 0.5f, display.y * 0.32f ),
                                 ImGuiCond_Always, ImVec2( 0.5f, 0.0f ) );
        ImGui::OpenPopup( popup_id );
    }
    if( ImGui::BeginPopupModal( popup_id, nullptr, ImGuiWindowFlags_NoNav ) ) {
        ImGui::PushTextWrapPos( ImGui::GetFontSize() * 34.0f );
        ImGui::TextWrapped( "%s",
                            ui_txt( "Unfrozen liquid will leave its container and fall on the ground. It may not be possible to pick it back up." ) );
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        const float list_h = ImGui::GetFontSize() * 8.0f;
        ImGui::BeginChild( "##liquid_confirm_list", ImVec2( 0, list_h ), true );
        for( const std::pair<std::string, int> &entry : liquid_confirm_items ) {
            ImGui::Text( "%s x%d", entry.first.c_str(), entry.second );
        }
        ImGui::EndChild();
        text_meta( "%s: %s", ui_txt( "Target" ), liquid_confirm_target.c_str() );
        ImGui::Spacing();
        if( ImGui::Button( ui_txt( "Pour out" ), ImVec2( 120, 0 ) ) ) {
            liquid_confirm_go = true;
            show_liquid_confirm = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if( ImGui::Button( ui_txt( "Cancel" ), ImVec2( 120, 0 ) ) ) {
            show_liquid_confirm = false;
            liquid_confirm_op = operation();
            liquid_confirm_items.clear();
            footer = ui_txt( "Canceled" );
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    } else if( popup_open ) {
        show_liquid_confirm = false;
        liquid_confirm_op = operation();
        liquid_confirm_items.clear();
    }
}

ImVec2 shell_panel::keyboard_float_anchor() const
{
    if( keyboard_anchor_valid ) {
        return keyboard_anchor;
    }
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    return ImVec2( display.x * 0.5f, display.y * 0.35f );
}

void shell_panel::spawn_floaters( ImVec2 anchor, size_t messages_before )
{
    const size_t after = Messages::size();
    if( after <= messages_before ) {
        return;
    }
    const size_t count = std::min<size_t>( after - messages_before, 6 );
    const auto recent = Messages::recent_messages( count );
    const float line_h = ImGui::GetFontSize() * 1.35f;
    float y = anchor.y - line_h;
    for( auto it = recent.rbegin(); it != recent.rend(); ++it ) {
        const std::string text = remove_color_tags( it->second );
        if( text.empty() ) {
            continue;
        }
        floating_texts.push_back( floating_text{ text, ImVec2( anchor.x, y ), 0.0f } );
        y -= line_h;
    }
}

void shell_panel::draw_floating_texts()
{
    if( floating_texts.empty() ) {
        return;
    }
    const ImGuiIO &io = ImGui::GetIO();
    const float life = 3.0f;
    const float fade = 0.55f;
    const float rise = 34.0f;
    const ImVec2 display = io.DisplaySize;
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    for( auto it = floating_texts.begin(); it != floating_texts.end(); ) {
        it->age += io.DeltaTime;
        if( it->age >= life ) {
            it = floating_texts.erase( it );
            continue;
        }
        const float t = it->age / life;
        const float alpha = it->age > life - fade ? ( life - it->age ) / fade : 1.0f;
        const float text_w = ImGui::CalcTextSize( it->text.c_str() ).x;
        const float x = std::max( 4.0f, std::min( it->origin.x, display.x - text_w - 4.0f ) );
        const float y = std::max( 4.0f, it->origin.y - rise * t );
        const ImU32 shadow = IM_COL32( 0, 0, 0, static_cast<int>( alpha * 180.0f ) );
        const ImU32 color = IM_COL32( 238, 238, 226, static_cast<int>( alpha * 255.0f ) );
        dl->AddText( ImVec2( x + 1.0f, y + 1.0f ), shadow, it->text.c_str() );
        dl->AddText( ImVec2( x, y ), color, it->text.c_str() );
        ++it;
    }
}

bool shell_panel::focus_container( const item_location &loc )
{
    const item *target = loc.get_item();
    if( target == nullptr || !target->is_container() ) {
        return false;
    }
    int target_row = -1;
    for( size_t i = 0; i < rows.size(); ++i ) {
        if( !rows[i].is_header && rows[i].it == target ) {
            target_row = static_cast<int>( i );
            break;
        }
    }
    if( target_row < 0 ) {
        rebuild();
        for( size_t i = 0; i < rows.size(); ++i ) {
            if( !rows[i].is_header && rows[i].it == target ) {
                target_row = static_cast<int>( i );
                break;
            }
        }
    }
    if( target_row < 0 ) {
        return false;
    }

    const auto expand_row_path = [this]( int row_index, bool nearby ) {
        for( int p = row_index; p >= 0; p = rows[static_cast<size_t>( p )].parent ) {
            const row &r = rows[static_cast<size_t>( p )];
            if( r.is_header || r.expandable ) {
                if( nearby ) {
                    vs.near_collapsed.erase( row_collapse_key( r ) );
                } else {
                    vs.collapsed.erase( row_collapse_key( r ) );
                }
            }
        }
    };

    const std::string name = remove_color_tags( rows[static_cast<size_t>( target_row )].name_plain );
    if( loc.where_recursive() == item_location::type::character ) {
        int top = target_row;
        while( rows[static_cast<size_t>( top )].parent >= 0 ) {
            top = rows[static_cast<size_t>( top )].parent;
        }
        const bool has_icon = std::find( icon_rows.begin(), icon_rows.end(), top ) !=
                              icon_rows.end();
        if( has_icon ) {
            vs.icon_sel_key = icon_persist_key( rows[static_cast<size_t>( top )] );
        } else {
            vs.icon_sel_key.clear();
        }
        // A sorted flat list hides the container tree; opening a container asks
        // for navigation, so return that pane to its natural tree view.
        vs.contents_sort = sort_spec{};
        expand_row_path( target_row, false );
        vs.focus = pane::contents;
        refilter();
        int visible_index = -1;
        for( size_t i = 0; i < visible.size(); ++i ) {
            const int row_index = visible[i];
            if( row_index >= 0 && rows[static_cast<size_t>( row_index )].it == target ) {
                visible_index = static_cast<int>( i );
                break;
            }
        }
        // Selecting the icon shows the container's contents, not the container
        // line itself; that case legitimately has no matching visible row.
        vs.sel = visible_index >= 0 ? visible_index : 0;
        scroll_to_selected = true;
    } else {
        const int tile = rows[static_cast<size_t>( target_row )].nearby_tile;
        if( tile < 0 ) {
            return false;
        }
        int slot = -1;
        for( size_t i = 0; i < near_slots.size(); ++i ) {
            if( near_slots[i].row == target_row ) {
                slot = static_cast<int>( i );
                break;
            }
        }
        if( slot >= 0 ) {
            vs.near_src = view_state::nearby_src::container;
            vs.near_slot = slot;
            vs.near_tile = near_slots[static_cast<size_t>( slot )].tile;
            vs.near_top_sel = 10 + slot;
        } else {
            vs.near_src = view_state::nearby_src::tile;
            vs.near_slot = -1;
            vs.near_tile = tile;
            vs.near_top_sel = tile + 1;
        }
        vs.nearby_sort = sort_spec{};
        expand_row_path( target_row, true );
        vs.focus = pane::nearby;
        vs.near_top = false;
        refilter();
        int visible_index = -1;
        for( size_t i = 0; i < visible_nearby.size(); ++i ) {
            const int row_index = visible_nearby[i];
            if( row_index >= 0 && rows[static_cast<size_t>( row_index )].it == target ) {
                visible_index = static_cast<int>( i );
                break;
            }
        }
        vs.near_sel = visible_index >= 0 ? visible_index : 0;
        nearby_scroll_to_selected = true;
    }
    footer = string_format( ui_txt( "Opened %s" ), name.c_str() );
    return true;
}

void shell_panel::show_reopened_feedback()
{
    if( g_reopened_feedback.empty() ) {
        return;
    }
    footer = g_reopened_feedback.front();
    const float line_h = ImGui::GetFontSize() * 1.35f;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    float y = display.y * 0.35f;
    for( auto it = g_reopened_feedback.begin(); it != g_reopened_feedback.end(); ++it ) {
        if( it->empty() ) {
            continue;
        }
        floating_texts.push_back( floating_text{ *it, ImVec2( display.x * 0.5f, y ), 0.0f } );
        y -= line_h;
    }
    g_reopened_feedback.clear();
}

bool shell_panel::process_queued_context( bool &leave )
{
    if( queued_ctx.kind == queued_kind::none ) {
        return false;
    }
    queued_context q = queued_ctx;
    queued_ctx = queued_context{};
    if( !q.loc || !q.loc.get_item() ) {
        footer = ui_txt( "Item no longer there" );
        return false;
    }
    const size_t before = Messages::size();
    if( q.kind == queued_kind::reload ) {
        operation op;
        op.k = operation::kind::reload;
        op.items = q.items;
        op.dest = q.loc;
        op.quantity = q.quantity;
        op.label = q.loc.get_item() != nullptr ?
                   remove_color_tags( q.loc->tname() ) : std::string();
        execute( op, leave );
        spawn_floaters( q.anchor, before );
        return true;
    }
    if( q.kind == queued_kind::drop || q.kind == queued_kind::pickup ) {
        operation op;
        op.k = q.kind == queued_kind::drop ? operation::kind::drop :
               operation::kind::pickup;
        op.items = q.items;
        if( op.items.empty() ) {
            op.items.push_back( q.loc );
        }
        op.quantities = q.quantities;
        op.quantity = q.all ? 0 : q.quantity;
        op.label = q.loc.get_item()->tname();
        execute( op, leave );
        spawn_floaters( q.anchor, before );
        return true;
    }

    item_location loc = q.loc;
    if( q.pickup_first ) {
        loc = loc.obtain( get_avatar(), 1 );
        if( !loc || !loc.get_item() ) {
            footer = ui_txt( "Could not pick up the item" );
            return false;
        }
        rebuild();
    }
    // Wielding the item that is already in hand would toggle it off and open the
    // native "Stop wielding?" prompt. Picking up more ammo can merge into a
    // different stack object, so compare both identity and type: the wielded
    // 105mm shell and the newly picked shell are the same weapon choice even when
    // their item_location pointers differ.
    if( q.action == "wield" && loc && loc.get_item() ) {
        const item_location wielded = get_avatar().get_wielded_item();
        const bool same_type = wielded && wielded.get_item() &&
                               wielded->typeId() == loc.get_item()->typeId();
        if( get_avatar().is_wielding( *loc.get_item() ) || same_type ) {
            footer = ui_txt( "Already wielding" );
            rebuild();
            return true;
        }
    }
    if( q.action == "open" && loc.get_item() != nullptr &&
        loc.get_item()->is_container() ) {
        if( !focus_container( loc ) ) {
            footer = ui_txt( "Could not open container" );
        }
        return true;
    }
    if( q.action == "activate" && !item_activates_in_place( loc ) ) {
        pending_item_action = q.action;
        pending_item_action_loc = loc;
        done = true;
        queue_reopen();
        return true;
    }
    if( item_action_is_modal( q.action ) ) {
        pending_item_action = q.action;
        pending_item_action_loc = loc;
        done = true;
        // Every modal action returns to the inventory after its native screen.
        queue_reopen();
        return true;
    }
    // A magazine unload is an activity (character.cpp:11851); the shell keeps the
    // screen, so pump it here instead of waiting for the world to resume. Guns
    // unload synchronously inside Character::unload and need no pump.
    if( q.action == "unload" && loc.get_item() != nullptr && loc->is_magazine() ) {
        if( get_avatar().unload( loc ) ) {
            if( !run_activity_in_frame() ) {
                // Needs more moves than this turn has; hand it back to the world.
                queue_reopen();
                leave = true;
            } else {
                footer = string_format( ui_txt( "%s: done" ), item_action_label( q.action ) );
            }
            spawn_floaters( q.anchor, before );
        } else {
            footer = string_format( ui_txt( "%s: unavailable" ),
                                    item_action_label( q.action ) );
        }
        rebuild();
        return true;
    }
    if( g->inventory_item_action( loc, q.action ) ) {
        footer = string_format( ui_txt( "%s: done" ), item_action_label( q.action ) );
        spawn_floaters( q.anchor, before );
    } else {
        footer = string_format( ui_txt( "%s: unavailable" ), item_action_label( q.action ) );
    }
    rebuild();
    return true;
}

void shell_panel::draw_sort_menu()
{
    const bool popup_open = ImGui::IsPopupOpen( "ui_shell_sort" );
    if( !show_sort_menu && !popup_open ) {
        return;
    }
    if( !popup_open ) {
        if( sort_options.empty() ) {
            open_sort_menu();
        }
        sort_menu_sel = std::max( 0, std::min( sort_menu_sel,
                                               static_cast<int>( sort_options.size() ) - 1 ) );
        const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
        ImGui::SetNextWindowPos( center, ImGuiCond_Appearing, ImVec2( 0.5f, 0.5f ) );
        ImGui::OpenPopup( "ui_shell_sort" );
    }
    const ImVec4 popup_bg( 0.060f, 0.055f, 0.050f, 1.0f );
    ImGui::PushStyleColor( ImGuiCol_PopupBg, popup_bg );
    ImGui::PushStyleColor( ImGuiCol_WindowBg, popup_bg );
    if( ImGui::BeginPopup( "ui_shell_sort", ImGuiWindowFlags_NoNav ) ) {
        ImGui::BringWindowToDisplayFront( ImGui::GetCurrentWindow() );
        if( !show_sort_menu ) {
            ImGui::CloseCurrentPopup();
        } else {
            const int count = static_cast<int>( sort_options.size() );
            const sort_spec &current = sort_for( sort_menu_pane );
            ImGui::TextUnformatted( ui_txt( "Sort by (↑↓ select  Enter confirm  Esc cancel)" ) );
            ImGui::Separator();
            const float line_h = ImGui::GetTextLineHeightWithSpacing();
            const float list_h = std::min( static_cast<float>( count ) * line_h +
                                           ImGui::GetStyle().WindowPadding.y * 2.0f,
                                           ImGui::GetIO().DisplaySize.y * 0.45f );
            ImGui::BeginChild( "##sort_options", ImVec2( ImGui::GetFontSize() * 17.0f, list_h ),
                               false, count > 10 ? ImGuiWindowFlags_AlwaysVerticalScrollbar : 0 );
            for( int i = 0; i < count && show_sort_menu; ++i ) {
                const sort_option &opt = sort_options[static_cast<size_t>( i )];
                std::string label = opt.label;
                if( !current.column.empty() && opt.column == current.column ) {
                    label += sort_arrow( current.desc );
                }
                if( ImGui::Selectable( label.c_str(), i == sort_menu_sel ) ) {
                    sort_menu_sel = i;
                    pending_sort = sort_spec{ opt.column, opt.default_desc };
                    pending_sort_valid = true;
                    show_sort_menu = false;
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndChild();
        }
        ImGui::EndPopup();
    } else if( popup_open ) {
        show_sort_menu = false;
    }
    ImGui::PopStyleColor( 2 );
}


void draw_gear_icon( ImDrawList *dl, const ImVec2 &center, float radius, ImU32 color )
{
    dl->AddCircle( center, radius * 0.62f, color, 0, 1.6f );
    for( int i = 0; i < 8; ++i ) {
        const float a = static_cast<float>( i ) * 3.14159265f / 4.0f;
        const ImVec2 d( std::cos( a ), std::sin( a ) );
        dl->AddLine( ImVec2( center.x + d.x * radius * 0.55f,
                             center.y + d.y * radius * 0.55f ),
                     ImVec2( center.x + d.x * radius * 0.95f,
                             center.y + d.y * radius * 0.95f ), color, 1.8f );
    }
    dl->AddCircleFilled( center, radius * 0.28f, color, 12 );
}

void shell_panel::draw_tab_bar()
{
    const float fsize = ImGui::GetFontSize();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float tab_h = fsize * 1.7f;
    if( page_ == hub::page::keys ) {
        ImGui::SetCursorScreenPos( ImVec2( origin.x + fsize * 0.5f,
                                           origin.y + ( tab_h - fsize ) * 0.5f ) );
        ImGui::TextUnformatted( hub::name( page_ ).c_str() );
        const float close_w = fsize * 2.2f;
        const float right = origin.x + std::max( avail.x, 1.0f );
        ImGui::SetCursorScreenPos( ImVec2( right - close_w, origin.y ) );
        if( ImGui::Button( "X", ImVec2( close_w, tab_h ) ) ) {
            done = true;
        }
        const std::string hint = ui_txt( "Esc closes" );
        const float hint_w = ImGui::CalcTextSize( hint.c_str() ).x;
        dl->AddText( ImGui::GetFont(), fsize,
                     ImVec2( right - close_w - hint_w - fsize, origin.y + ( tab_h - fsize ) * 0.5f ),
                     kTextSecondary, hint.c_str() );
        const float line_y = origin.y + tab_h + fsize * 0.15f;
        dl->AddLine( ImVec2( origin.x, line_y ), ImVec2( right, line_y ),
                     IM_COL32( 76, 140, 88, 160 ), 1.0f );
        ImGui::SetCursorScreenPos( ImVec2( origin.x, line_y + fsize * 0.2f ) );
        return;
    }
    if( page_ == hub::page::vehicle ) {
        // Context page: no global tabs, because switching tabs would leave the
        // vehicle and lose the examined mount.  Only the title, Esc hint and X.
        ImGui::SetCursorScreenPos( ImVec2( origin.x + fsize * 0.5f,
                                           origin.y + ( tab_h - fsize ) * 0.5f ) );
        ImGui::TextUnformatted( hub::name( page_ ).c_str() );
        const float close_w = fsize * 2.2f;
        const float right = origin.x + std::max( avail.x, 1.0f );
        ImGui::SetCursorScreenPos( ImVec2( right - close_w, origin.y ) );
        if( ImGui::Button( "X", ImVec2( close_w, tab_h ) ) ) {
            done = true;
        }
        const std::string hint = ui_txt( "Esc back" );
        const float hint_w = ImGui::CalcTextSize( hint.c_str() ).x;
        dl->AddText( ImGui::GetFont(), fsize,
                     ImVec2( right - close_w - hint_w - fsize, origin.y + ( tab_h - fsize ) * 0.5f ),
                     kTextSecondary, hint.c_str() );
        const float line_y = origin.y + tab_h + fsize * 0.15f;
        dl->AddLine( ImVec2( origin.x, line_y ), ImVec2( right, line_y ),
                     IM_COL32( 76, 140, 88, 160 ), 1.0f );
        ImGui::SetCursorScreenPos( ImVec2( origin.x, line_y + fsize * 0.2f ) );
        return;
    }
    const float pad_x = fsize * 0.7f;
    if( page_ == hub::page::construct ) {
        // The tab bar floats over the live map; keep it on an opaque band so
        // its labels stay legible.
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        dl->AddRectFilled( ImVec2( wp.x, wp.y ),
                           ImVec2( wp.x + ws.x, origin.y + tab_h + fsize * 0.5f ),
                           IM_COL32( 9, 8, 7, 255 ) );
    }
    const ImU32 active_bg = IM_COL32( 46, 104, 58, 255 );
    const ImU32 active_line = IM_COL32( 150, 210, 160, 255 );
    const ImU32 hover_bg = IM_COL32( 58, 58, 62, 255 );
    const ImU32 text_on = IM_COL32( 255, 255, 255, 255 );
    const ImU32 text_off = kTextSecondary;

    float x = origin.x;
    for( const hub::page p : hub::order() ) {
        const std::string label = hub::name( p );
        const float tw = ImGui::CalcTextSize( label.c_str() ).x;
        const float w = tw + pad_x * 2.0f;
        ImGui::PushID( static_cast<int>( p ) );
        ImGui::SetCursorScreenPos( ImVec2( x, origin.y ) );
        ImGui::InvisibleButton( "##tab", ImVec2( w, tab_h ) );
        const bool hovered = ImGui::IsItemHovered();
        const bool on = ( p == page_ );
        if( on ) {
            dl->AddRectFilled( ImVec2( x, origin.y ), ImVec2( x + w, origin.y + tab_h ),
                               active_bg, 3.0f );
            dl->AddRectFilled( ImVec2( x, origin.y + tab_h - 2.0f ),
                               ImVec2( x + w, origin.y + tab_h ), active_line );
        } else if( hovered ) {
            dl->AddRectFilled( ImVec2( x, origin.y ), ImVec2( x + w, origin.y + tab_h ),
                               hover_bg, 3.0f );
        }
        dl->AddText( ImGui::GetFont(), fsize,
                     ImVec2( x + pad_x, origin.y + ( tab_h - fsize ) * 0.5f ),
                     on ? text_on : text_off, label.c_str() );
        if( ImGui::IsItemClicked() && !on ) {
            set_page( p );
        }
        ImGui::PopID();
        x += w + fsize * 0.2f;
    }

    const float close_w = fsize * 2.2f;
    const float gear_w = fsize * 1.7f;
    const float right = origin.x + std::max( avail.x, 1.0f );
    const float gear_x = right - close_w - gear_w - fsize * 0.3f;
    const std::string hint = ui_txt( "Tab switch  Esc back" );
    const float hint_w = ImGui::CalcTextSize( hint.c_str() ).x;
    const float hint_x = gear_x - hint_w - fsize;
    if( hint_x > x + fsize * 0.5f ) {
        dl->AddText( ImGui::GetFont(), fsize,
                     ImVec2( hint_x, origin.y + ( tab_h - fsize ) * 0.5f ), text_off, hint.c_str() );
    }
    const float drag_x1 = gear_x - fsize * 0.25f;
    if( drag_x1 > x + fsize * 2.0f ) {
        ImGui::SetCursorScreenPos( ImVec2( x, origin.y ) );
        ImGui::InvisibleButton( "##window_move", ImVec2( drag_x1 - x, tab_h ) );
        if( ImGui::IsItemHovered() ) {
            ImGui::SetMouseCursor( ImGuiMouseCursor_ResizeAll );
        }
        if( ImGui::IsItemActive() ) {
            window_manipulating = true;
            ImGui::SetWindowPos( ImGui::GetWindowPos() + ImGui::GetIO().MouseDelta );
        }
    }
    ImGui::SetCursorScreenPos( ImVec2( gear_x, origin.y ) );
    ImGui::InvisibleButton( "##settings_gear", ImVec2( gear_w, tab_h ) );
    {
        const bool hovered = ImGui::IsItemHovered();
        if( ImGui::IsItemClicked() ) {
            show_settings = true;
            ImGui::OpenPopup( "ui_shell_settings" );
        }
        draw_gear_icon( dl, ImVec2( gear_x + gear_w * 0.5f, origin.y + tab_h * 0.5f ),
                        fsize * 0.42f, hovered ? IM_COL32( 235, 240, 225, 255 ) :
                        IM_COL32( 195, 202, 190, 255 ) );
        if( hovered ) {
            ImGui::SetTooltip( "%s", ui_txt( "Settings" ) );
        }
    }
    ImGui::SetCursorScreenPos( ImVec2( right - close_w, origin.y ) );
    if( ImGui::Button( "X", ImVec2( close_w, tab_h ) ) ) {
        done = true;
    }

    const float line_y = origin.y + tab_h + fsize * 0.15f;
    dl->AddLine( ImVec2( origin.x, line_y ), ImVec2( right, line_y ),
                 IM_COL32( 76, 140, 88, 160 ), 1.0f );
    ImGui::SetCursorScreenPos( ImVec2( origin.x, line_y + fsize * 0.2f ) );
}

void shell_panel::draw_placeholder()
{
    const float fsize = ImGui::GetFontSize();
    ImGui::Dummy( ImVec2( 0.0f, fsize * 1.2f ) );
    const std::string page_name = hub::name( page_ );
    ImGui::TextUnformatted( page_name.c_str() );
    ImGui::Separator();
    ImGui::TextWrapped( "%s", ui_txt( "This category has not been migrated into the new shell yet; tabs, Tab switching, and the window shell are in place, and content will follow page by page." ) );
    ImGui::TextWrapped( "%s", ui_txt( "You can still use the original keys to open the old screens (@ character, M missions, & craft...), or use the button below to leave the shell." ) );
    ImGui::Dummy( ImVec2( 0.0f, fsize ) );
    if( ImGui::Button( ui_txt( "Open original screen" ), ImVec2( 0.0f, 0.0f ) ) ) {
        pending_native = true;
    }
}

void shell_panel::draw_controls()
{
    int scale_pct = shell_options().content_scale;
    scale_pct = std::max( 50, std::min( 150, scale_pct ) );
    g_content_scale = scale_pct / 100.0f;
    ImGui::SetWindowFontScale( g_content_scale );
    // Filled by the row drawing below; a stale anchor from a previous frame would
    // put keyboard feedback next to the wrong item.
    keyboard_anchor_valid = false;

    const bool map_page = page_ == hub::page::construct;
    if( g_bg_capture_pending && !map_page ) {
        capture_bg_snapshot();
        g_bg_capture_pending = false;
    }
    // Blit the clean frame before drawing the panel; ImGui only draws on top.
    // The construction page skips it: its map strip must show the live map.
    if( g_bg_tex && !map_page ) {
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        if( disp.x > 0.0f && disp.y > 0.0f ) {
            ImGui::GetBackgroundDrawList()->AddImage(
                static_cast<ImTextureID>( reinterpret_cast<intptr_t>( g_bg_tex.get() ) ),
                ImVec2( 0.0f, 0.0f ), disp, ImVec2( 0.0f, 0.0f ), ImVec2( 1.0f, 1.0f ) );
        }
    }

    if( page_ != hub::page::keys ) {
        const ImVec2 pos = ImGui::GetWindowPos();
        const ImVec2 size = ImGui::GetWindowSize();
        const cataimgui::bounds def = page_ == hub::page::vehicle ?
                                      default_vehicle_bounds() : default_shell_bounds();
        constexpr float eps = 1.0f;
        const bool manual = std::fabs( pos.x - def.x ) > eps ||
                            std::fabs( pos.y - def.y ) > eps ||
                            std::fabs( size.x - def.w ) > eps ||
                            std::fabs( size.y - def.h ) > eps;
        // Only a rect that differs from the current default counts as manual.
        g_manual_bounds_valid = manual;
        if( manual ) {
            g_manual_bounds = { pos.x, pos.y, size.x, size.y };
            remember_manual_bounds( g_manual_bounds );
        } else if( uistate.inv_shell_window_valid ) {
            // Dragged back inside the default rect: forget the stale override.
            forget_manual_bounds();
        }
    }

    window_manipulating = false;

    ImGui::PushStyleColor( ImGuiCol_NavHighlight, ImVec4( 0, 0, 0, 0 ) );
    ImGui::PushStyleColor( ImGuiCol_HeaderHovered, ImVec4( 0.30f, 0.40f, 0.55f, 0.12f ) );
    ImGui::PushStyleColor( ImGuiCol_HeaderActive,  ImVec4( 0.30f, 0.40f, 0.55f, 0.20f ) );

    draw_tab_bar();
    if( page_ == hub::page::keys ) {
        draw_keybindings_page();
    } else if( page_ == hub::page::inventory ) {
        draw_inventory_page();
    } else if( page_ == hub::page::character ) {
        ui_shell::draw_character_page();
    } else if( page_ == hub::page::craft ) {
        ui_shell::draw_craft_page();
    } else if( page_ == hub::page::construct ) {
        ui_shell::draw_construct_page();
    } else if( page_ == hub::page::map ) {
        ui_shell::draw_map_page();
    } else if( page_ == hub::page::mission ) {
        ui_shell::draw_mission_page();
    } else if( page_ == hub::page::help ) {
        ui_shell::draw_help_page();
    } else if( page_ == hub::page::faction ) {
        ui_shell::draw_faction_page();
    } else if( page_ == hub::page::vehicle ) {
        ui_shell::draw_vehicle_page();
    } else {
        draw_placeholder();
    }
    if( page_ != hub::page::keys ) {
        const float g = ImGui::GetFontSize() * 2.0f;
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        ImGui::SetCursorScreenPos( ImVec2( wp.x + ws.x - g, wp.y + ws.y - g ) );
        ImGui::InvisibleButton( "##window_resize", ImVec2( g, g ) );
        if( ImGui::IsItemActive() ) {
            window_manipulating = true;
            // Keep a usable minimum; content may clip horizontally, but the window must not collapse.
            const ImVec2 ns = ws + ImGui::GetIO().MouseDelta;
            ImGui::SetWindowSize( ImVec2( std::max( ns.x, 20.0f * ImGui::GetFontSize() ),
                                          std::max( ns.y, 8.0f * ImGui::GetFontSize() ) ) );
        }
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const ImU32 grip_col = IM_COL32( 120, 150, 120, 180 );
        for( int i = 1; i <= 3; ++i ) {
            const float o = g * ( 0.20f + 0.22f * i );
            dl->AddLine( ImVec2( wp.x + ws.x - o, wp.y + ws.y - g * 0.15f ),
                         ImVec2( wp.x + ws.x - g * 0.15f, wp.y + ws.y - o ), grip_col, 1.0f );
        }
    }
    draw_settings();
    draw_sort_menu();
    draw_quantity_menu();
    draw_liquid_confirm();
    draw_reload_picker();
    draw_item_detail();
    draw_floating_texts();

    {
        ImGuiContext &imgui_ctx = *GImGui;
        const ImGuiWindow *win = ImGui::GetCurrentWindow();
        const bool builtin_moving = imgui_ctx.MovingWindow != nullptr &&
                                    imgui_ctx.MovingWindow->RootWindow == win;
        const bool builtin_resizing = win->ResizeBorderHeld != -1;
        const bool manip_now = window_manipulating || builtin_moving || builtin_resizing;
        if( manip_now && !g_bg_tex ) {
            ui_manager::invalidate(
                rectangle<point>( point::zero, point( TERMX, TERMY ) ), true );
        }
    }
    // Popups are separate windows; do not let the base class raise the panel over them.
    force_to_back = show_sort_menu || show_quantity ||
                    ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopupId );
    ImGui::PopStyleColor( 3 );
}

// Third pane header: a 3x3 ground grid (north row first, player's tile in the
// middle) plus the button that returns to the category view. Cells are drawn by
// hand because selection/centre are meaning, and ImGuiCol_* is a player-editable
// palette that must not carry semantics (docs/16 §6.1).
void shell_panel::draw_nearby_strip()
{
    const float fsize = ImGui::GetFontSize();
    // Cells carry terrain later and are the primary target for the mouse, so they
    // are sized generously; the gap between them is only enough to keep two
    // neighbouring tiles from reading as one. A wide gap made the grid look like
    // nine separate buttons instead of one map of the ground around the player.
    const float cell = std::min( std::max( 1.8f * fsize, 38.0f ), 52.0f );
    // Outer spacing only. The cells themselves share edges: the nearby view is
    // one continuous scene, so a sprite crossing a tile boundary (the avatar is
    // taller than one tile) must not be sliced by gaps between cell images.
    const float gap = 0.18f * fsize;
    const float grid_w = cell * 3.0f;
    const float grid_h = grid_w;
    const bool is_cat = vs.near_src == view_state::nearby_src::category;
    // Source highlighting is dimmed while another pane has focus, so the nearby
    // pane and the player pane never look selected at the same time.
    const bool near_focus = vs.focus == pane::nearby;
    // Zero padding: the two switches must line up pixel-exact with the grid cells.
    ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 0.0f, 0.0f ) );

    // Left: "all nine tiles" switch, same footprint as the grid. Drawn as a 3x3 dot
    // map instead of a label: the design name ("category") is internal vocabulary
    // and means nothing to a player, while nine dots read as "the whole area".
    ImGui::BeginChild( "##all_nearby", ImVec2( grid_w, grid_h ), false, ImGuiWindowFlags_NoNav );
    {
        // Own the child's draw list: shapes added to the parent's list get clipped
        // away by this child's background.
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        ImGui::InvisibleButton( "##all", ImVec2( std::max( avail.x, 1.0f ),
                                                 std::max( avail.y, 1.0f ) ) );
        const ImVec2 b0 = ImGui::GetItemRectMin();
        const ImVec2 b1 = ImGui::GetItemRectMax();
        if( ImGui::IsItemClicked() ) {
            vs.near_src = view_state::nearby_src::category;
            vs.focus = pane::nearby;
            // The mouse picked a module in the strip, so the keyboard continues
            // from that module. Leaving the cursor in the list made the next arrow
            // press switch columns, which read as "→ from the switch goes to the
            // equipment pane" instead of "→ enters the grid".
            vs.near_top = true;
            vs.near_top_sel = 0;
            refilter();
            clamp_selection();
        }
        // The switch is a drop target too: "all nine tiles" means the ground under
        // you, which is the one spot a carried item can always be put down on.
        accept_drop( pane::nearby, -1, -1, true );
        const bool hovered = ImGui::IsItemHovered();
        dl->AddRectFilled( b0, b1, is_cat ? IM_COL32( 38, 44, 38, 210 ) :
                           IM_COL32( 26, 28, 26, 180 ) );
        const float side = std::min( b1.x - b0.x, b1.y - b0.y );
        const float dot = side * 0.15f;
        const float dgap = side * 0.07f;
        const float total = dot * 3.0f + dgap * 2.0f;
        const ImVec2 o( b0.x + ( b1.x - b0.x - total ) * 0.5f,
                        b0.y + ( b1.y - b0.y - total ) * 0.5f );
        for( int gy = 0; gy < 3; ++gy ) {
            for( int gx = 0; gx < 3; ++gx ) {
                const ImVec2 p( o.x + static_cast<float>( gx ) * ( dot + dgap ),
                                o.y + static_cast<float>( gy ) * ( dot + dgap ) );
                const bool centre = gx == 1 && gy == 1;
                dl->AddRectFilled( p, ImVec2( p.x + dot, p.y + dot ),
                                   centre ? IM_COL32( 228, 234, 208, 255 ) :
                                   ( is_cat ? IM_COL32( 152, 160, 146, 230 ) :
                                     IM_COL32( 96, 100, 94, 210 ) ) );
            }
        }
        // "What is shown" is a thin mid-tone outline; "where the keyboard is" is
        // the only 2 px white frame in the strip. The two used to be near-identical
        // light outlines, which made a source highlight read as a cursor.
        const ImU32 all_edge = is_cat ? IM_COL32( 170, 178, 158, 235 ) :
                               IM_COL32( 78, 82, 78, 210 );
        const bool kb_sel = near_focus && vs.near_top && vs.near_top_sel == 0;
        dl->AddRect( b0, b1, kb_sel ? IM_COL32( 255, 255, 255, 255 ) : all_edge, 0.0f, 0,
                     kb_sel ? 2.0f : 1.0f );
        if( hovered ) {
            ImGui::SetTooltip( "%s", ui_txt( "All nearby items" ) );
        }
    }
    ImGui::EndChild();

    ImGui::SameLine( 0.0f, gap * 2.0f );
    ImGui::BeginChild( "##grid3", ImVec2( grid_w, grid_h ), false, ImGuiWindowFlags_NoNav );
    {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const ImVec2 c0 = ImGui::GetCursorScreenPos();
        const bool have_tex = g_bg_tex && g_bg_tex_w > 0 && g_bg_tex_h > 0 &&
                              tilecontext && tilecontext->is_valid();
        if( have_tex ) {
            const float tw = std::max( 1, tilecontext->get_tile_width() );
            const float th = std::max( 1, tilecontext->get_tile_height() );
            // The avatar tile is not always at the screen centre (look mode,
            // sidebar, iso). Put that tile in the middle cell instead of
            // assuming the screen centre is the player.
            const point player_scr = tilecontext->player_to_screen( get_avatar().pos_bub().xy() );
            const float x0 = player_scr.x - tw;
            const float y0 = player_scr.y - th;
            const float u0 = x0 / g_bg_tex_w;
            const float v0 = y0 / g_bg_tex_h;
            const float u1 = ( x0 + tw * 3.0f ) / g_bg_tex_w;
            const float v1 = ( y0 + th * 3.0f ) / g_bg_tex_h;
            dl->AddImage( reinterpret_cast<ImTextureID>( g_bg_tex.get() ), c0,
                          ImVec2( c0.x + grid_w, c0.y + grid_h ), ImVec2( u0, v0 ),
                          ImVec2( u1, v1 ) );
        }
        for( int t = 0; t < 9; ++t ) {
            const ImVec2 p0( c0.x + static_cast<float>( t % 3 ) * cell,
                             c0.y + static_cast<float>( t / 3 ) * cell );
            const ImVec2 p1( p0.x + cell, p0.y + cell );
            ImGui::SetCursorScreenPos( p0 );
            ImGui::PushID( t );
            if( ImGui::InvisibleButton( "##tile", ImVec2( cell, cell ) ) ) {
                vs.near_src = view_state::nearby_src::tile;
                vs.near_tile = t;
                vs.focus = pane::nearby;
                // Same as the switch: a click puts the keyboard on the cell that
                // was clicked, so ←/→/↑/↓ explore the grid from there.
                vs.near_top = true;
                vs.near_top_sel = t + 1;
                vs.near_top_back = t;
                refilter();
                clamp_selection();
            }
            // Each cell is a ground drop target of its own, so dragging onto the
            // north cell puts the item north instead of underfoot.
            accept_drop( pane::nearby, -1, t );
            const bool is_sel = vs.near_src == view_state::nearby_src::tile && vs.near_tile == t;
            const bool is_centre = t == 4;
            if( !have_tex ) {
                dl->AddRectFilled( p0, p1, is_centre ? IM_COL32( 40, 46, 40, 200 ) :
                                   IM_COL32( 26, 28, 26, 180 ) );
            }
            const ImU32 edge = is_sel ? IM_COL32( 170, 178, 158, 235 ) :
                               is_centre ? IM_COL32( 118, 148, 118, 220 ) :
                               IM_COL32( 78, 82, 78, 210 );
            const bool kb_sel = near_focus && vs.near_top && vs.near_top_sel == t + 1;
            dl->AddRect( p0, p1, kb_sel ? IM_COL32( 255, 255, 255, 255 ) : edge, 0.0f, 0,
                         kb_sel ? 2.0f : 1.0f );
            const int cnt = near_tile_count[t];
            if( cnt > 0 ) {
                const std::string label = std::to_string( cnt );
                const ImVec2 ts = ImGui::CalcTextSize( label.c_str() );
                const ImVec2 tp( p1.x - ts.x - 3.0f, p1.y - ts.y - 2.0f );
                // A count in the corner keeps the tile recognizable while still
                // telling the player that the cell holds loose items.
                dl->AddText( ImVec2( tp.x + 1.0f, tp.y + 1.0f ), IM_COL32( 0, 0, 0, 200 ),
                             label.c_str() );
                dl->AddText( tp, IM_COL32( 232, 236, 224, 255 ), label.c_str() );
            } else if( !have_tex ) {
                const ImVec2 ts = ImGui::CalcTextSize( "." );
                dl->AddText( ImVec2( p0.x + ( cell - ts.x ) * 0.5f,
                                     p0.y + ( cell - ts.y ) * 0.5f ),
                             IM_COL32( 104, 108, 104, 200 ), "." );
            }
            if( ImGui::IsItemHovered() ) {
                ImGui::SetTooltip( "%s", is_centre ? ui_txt( "Ground tile: under you" ) :
                                   ui_txt( "Ground tile" ) );
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();

    // Ground container slots: three lines beside the grid, one per grid row.
    draw_nearby_slots( grid_h, gap, cell );

    ImGui::PopStyleVar();
}

void shell_panel::draw_nearby_slots( float grid_h, float gap, float cell )
{
    const float row_h = ( grid_h - 2.0f * gap ) / 3.0f;
    // Same footprint as a ground cell. A container lying on a tile is part of that
    // tile, so a smaller icon made it read as an annex of the row instead of a
    // stand-in for the container. row_h equals cell (grid_h = 3*cell + 2*gap), so
    // the slot's top and bottom edges line up with the grid row exactly.
    const float slot_h = std::min( cell, row_h );
    const float slot_w = slot_h;
    const bool near_focus = vs.focus == pane::nearby;
    const float line_gap = 4.0f;
    // 6 px between tiles, so containers on two cells of the same row do not read as
    // one group; inside one tile they sit 4 px apart.
    const float tile_gap = 6.0f;

    // Switching source or slot starts a new shelf; keeping the old offset would
    // show a later row scrolled into the middle with no action by the player.
    const int scroll_src = static_cast<int>( vs.near_src );
    if( scroll_src != vs.near_scroll_src || vs.near_slot != vs.near_scroll_slot ) {
        vs.near_scroll_src = scroll_src;
        vs.near_scroll_slot = vs.near_slot;
        vs.near_slot_scroll[0] = vs.near_slot_scroll[1] = vs.near_slot_scroll[2] = 0.0f;
    }

    ImGui::SameLine( 0.0f, gap * 2.0f );
    ImGui::BeginChild( "##slots", ImVec2( 0.0f, grid_h ), false,
                       ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse );
    {
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const float avail_w = std::max( ImGui::GetContentRegionAvail().x, 1.0f );
        for( int line = 0; line < 3; ++line ) {
            // Empty lines still take their height: collapsing them would shift the
            // lines below and stop them matching the grid rows they stand for.
            const float y0 = origin.y + static_cast<float>( line ) * ( row_h + gap );
            if( line > 0 ) {
                dl->AddLine( ImVec2( origin.x, y0 - gap * 0.5f ),
                             ImVec2( origin.x + avail_w, y0 - gap * 0.5f ),
                             IM_COL32( 56, 60, 56, 110 ) );
            }
            // Layout one row into tile groups first, so the total width and the
            // position of each slot are independent of the current scroll offset.
            std::vector<std::pair<int, float>> layout;
            float cursor_x = 0.0f;
            int last_tile = -1;
            for( size_t i = 0; i < near_slots.size(); ++i ) {
                const nearby_slot &s = near_slots[i];
                if( s.tile / 3 != line ) {
                    continue;
                }
                if( last_tile >= 0 && s.tile != last_tile ) {
                    cursor_x += tile_gap;
                }
                last_tile = s.tile;
                layout.emplace_back( static_cast<int>( i ), cursor_x );
                cursor_x += slot_w + line_gap;
            }
            const float total_w = layout.empty() ? 0.0f : cursor_x - line_gap;
            const float max_scroll = std::max( 0.0f, total_w - avail_w );
            float &scroll = vs.near_slot_scroll[line];

            // Keyboard focus follows a slot only when the focused index changes.
            // Running this every frame would fight a manual wheel scroll: the
            // selected slot would always pull the row back to its start.
            const int focus_slot = ( near_focus && vs.near_top && vs.near_top_sel >= 10 ) ?
                                   vs.near_top_sel - 10 : -1;
            if( focus_slot < 0 ) {
                vs.near_follow_sel = -1;
            }
            const bool follow_focus = focus_slot >= 0 && focus_slot != vs.near_follow_sel;
            if( follow_focus ) {
                vs.near_follow_sel = focus_slot;
            }
            if( follow_focus ) {
                for( const auto &entry : layout ) {
                    if( entry.first != focus_slot ) {
                        continue;
                    }
                    const float sx = origin.x - scroll + entry.second;
                    if( sx < origin.x ) {
                        scroll -= origin.x - sx;
                    } else if( sx + slot_w > origin.x + avail_w ) {
                        scroll += sx + slot_w - ( origin.x + avail_w );
                    }
                    break;
                }
            }
            scroll = std::max( 0.0f, std::min( scroll, max_scroll ) );

            // Wheel over a row pans only that row. The three rows stand for the
            // three grid rows, so panning one must not make the others look empty.
            const ImVec2 row_min( origin.x, y0 );
            const ImVec2 row_max( origin.x + avail_w, y0 + row_h );
            const bool row_hovered = ImGui::IsWindowHovered( ImGuiHoveredFlags_ChildWindows ) &&
                                      ImGui::IsMouseHoveringRect( row_min, row_max );
            const float wheel = ImGui::GetIO().MouseWheel;
            if( row_hovered && wheel != 0.0f && max_scroll > 0.0f ) {
                scroll = std::max( 0.0f, std::min( scroll - wheel * ( slot_w + line_gap ),
                                                    max_scroll ) );
            }

            dl->PushClipRect( row_min, row_max, true );
            for( const auto &entry : layout ) {
                const int this_ix = entry.first;
                const ImVec2 p0( origin.x - scroll + entry.second,
                                 y0 + ( row_h - slot_h ) * 0.5f );
                const ImVec2 p1( p0.x + slot_w, p0.y + slot_h );
                if( p1.x <= origin.x || p0.x >= origin.x + avail_w ) {
                    continue;   // wholly outside this row's viewport
                }
                const nearby_slot &s = near_slots[static_cast<size_t>( this_ix )];
                ImGui::SetCursorScreenPos( p0 );
                ImGui::PushID( 70000 + this_ix );
                if( ImGui::InvisibleButton( "##slot", ImVec2( slot_w, slot_h ) ) ) {
                    vs.near_src = view_state::nearby_src::container;
                    vs.near_slot = this_ix;
                    vs.focus = pane::nearby;
                    // Clicking a container changes what the list shows, it does not
                    // move the cursor out of the strip: the player is still picking
                    // a container, and ←/→ should walk the other slots.
                    vs.near_top = true;
                    vs.near_top_sel = 10 + this_ix;
                    refilter();
                    clamp_selection();
                }
                accept_drop( pane::nearby, s.row );
                const row &cr = rows[static_cast<size_t>( s.row )];
                if( cr.it != nullptr && ImGui::BeginPopupContextItem( "##slot_ctx" ) ) {
                    vs.near_src = view_state::nearby_src::container;
                    vs.near_slot = this_ix;
                    vs.focus = pane::nearby;
                    vs.near_top = true;
                    vs.near_top_sel = 10 + this_ix;
                    draw_item_context_menu_at( cr.loc );
                    ImGui::EndPopup();
                }
                const bool is_src = vs.near_src == view_state::nearby_src::container &&
                                    vs.near_slot == this_ix;
                const bool kb_sel = near_focus && vs.near_top &&
                                    vs.near_top_sel == 10 + this_ix;
                const bool hovered = ImGui::IsItemHovered();
                const int loose = near_tile_loose[s.tile];
                dl->AddRectFilled( p0, p1, hovered ? IM_COL32( 56, 62, 56, 220 ) :
                                   IM_COL32( 34, 38, 34, 200 ) );
                if( cr.it != nullptr ) {
                    draw_icon_graphic( item_icon_for( *cr.it, cr.name_plain, vs.icon_text ),
                                       p0, p1 );
                } else if( s.is_cargo ) {
                    // Cargo storage has no item to draw; a short glyph marks it as a
                    // vehicle compartment rather than an empty box.
                    const char *mark = ui_txt( "[V]" );
                    const ImVec2 ts = ImGui::CalcTextSize( mark );
                    dl->AddText( ImVec2( p0.x + ( slot_w - ts.x ) * 0.5f,
                                         p0.y + ( slot_h - ts.y ) * 0.5f ),
                                 IM_COL32( 150, 170, 150, 255 ), mark );
                }
                // Count badge: how many things are inside, nested ones included.
                // Scaled to the cell (~32 px at 100% UI), so it stays a corner
                // mark rather than a label.
                if( s.count > 1 ) {
                    ImFont *font = ImGui::GetFont();
                    const float bfs = ImGui::GetFontSize() * 0.5f;
                    const std::string cnt = std::to_string( s.count );
                    const ImVec2 ts = font->CalcTextSizeA( bfs, FLT_MAX, 0.0f, cnt.c_str() );
                    const ImVec2 b0( p1.x - ts.x - 2.0f, p1.y - ts.y - 1.0f );
                    dl->AddRectFilled( b0, p1, IM_COL32( 0, 0, 0, 190 ) );
                    dl->AddText( font, bfs, ImVec2( b0.x + 1.0f, b0.y + 0.5f ),
                                 IM_COL32( 240, 240, 228, 255 ), cnt.c_str() );
                }
                // Outline order matters: "keyboard is here" is the only 2 px white
                // frame, "shown here" is a thin mid-tone frame, and "this container
                // is full" is a thin warm frame. None of them relies on a theme
                // colour, and none can be mistaken for the cursor.
                const ImU32 edge = kb_sel ? IM_COL32( 255, 255, 255, 255 ) :
                                   is_src ? IM_COL32( 170, 178, 158, 235 ) :
                                   s.full ? IM_COL32( 206, 148, 88, 230 ) :
                                   IM_COL32( 76, 80, 76, 210 );
                dl->AddRect( p0, p1, edge, 0.0f, 0, kb_sel ? 2.0f : 1.0f );
                // "This tile has more than the slot": a warm corner mark. The slot
                // stands for the container only, so loose items beside it would
                // otherwise be invisible until the cell is opened.
                if( loose > 0 ) {
                    dl->AddTriangleFilled( p0, ImVec2( p0.x + 6.0f, p0.y ),
                                           ImVec2( p0.x, p0.y + 6.0f ),
                                           IM_COL32( 226, 176, 104, 235 ) );
                }
                if( hovered ) {
                    ImGui::BeginTooltip();
                    ImGui::TextUnformatted( cr.name_plain.c_str() );
                    text_meta( "%d %s", s.count, ui_txt( "items" ) );
                    if( loose > 0 ) {
                        text_meta( "%s %d", ui_txt( "Also loose on this tile" ),
                                             loose );
                    }
                    if( s.has_capacity ) {
                        text_meta( "%s %s/%s L%s", ui_txt( "Capacity" ),
                                             fmt_l( s.used_l ).c_str(),
                                             fmt_l( s.cap_l ).c_str(),
                                             s.full ? ( "  " + std::string( ui_txt( "Full" ) ) ).c_str() : "" );
                    }
                    text_meta( "%s", ui_txt( "Click to view this container's contents" ) );
                    ImGui::EndTooltip();
                }
                ImGui::PopID();
            }
            dl->PopClipRect();

            // Quiet edge marks are the only cue that a row continues; no global
            // scrollbar, because each row has its own offset.
            if( max_scroll > 0.0f ) {
                const float cy = y0 + row_h * 0.5f;
                if( scroll > 0.5f ) {
                    dl->AddTriangleFilled( ImVec2( origin.x + 6.0f, cy ),
                                           ImVec2( origin.x + 1.0f, cy - 5.0f ),
                                           ImVec2( origin.x + 1.0f, cy + 5.0f ),
                                           IM_COL32( 220, 220, 200, 210 ) );
                }
                if( scroll < max_scroll - 0.5f ) {
                    dl->AddTriangleFilled( ImVec2( origin.x + avail_w - 6.0f, cy ),
                                           ImVec2( origin.x + avail_w - 1.0f, cy - 5.0f ),
                                           ImVec2( origin.x + avail_w - 1.0f, cy + 5.0f ),
                                           IM_COL32( 220, 220, 200, 210 ) );
                }
            }
        }
    }
    ImGui::EndChild();
}

// Reserved space for the player image at the top of the equipment column. The
// bottom edge drags because tilesets differ in character proportions: a fixed
// height would either crop tall sprites or waste the column on short ones.
void shell_panel::draw_avatar_box()
{
    const float fsize = ImGui::GetFontSize();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float max_h = std::max( avail.y - 5.0f * fsize, 3.0f * fsize );
    const float max_units = std::max( 3.0f, max_h / fsize );
    if( g_avatar_h_units < 0.0f ) {
        g_avatar_h_units = std::min( 8.0f, max_units * 0.45f );
    }
    g_avatar_h_units = std::max( 3.0f, std::min( g_avatar_h_units, max_units ) );
    const float h = g_avatar_h_units * fsize;

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float box_w = std::max( avail.x, 1.0f );
    const ImVec2 p1( p0.x + box_w, p0.y + h );
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled( p0, p1, IM_COL32( 24, 26, 24, 170 ) );
    dl->AddRect( p0, p1, IM_COL32( 68, 72, 68, 200 ) );
    ensure_player_texture();
    if( g_player_tex && g_player_crop_w > 0 && g_player_crop_h > 0 ) {
        const float pad = 2.0f * fsize;
        const float fit_w = std::max( box_w - pad, 1.0f );
        const float fit_h = std::max( h - pad, 1.0f );
        const float scale = std::min( fit_w / g_player_crop_w, fit_h / g_player_crop_h );
        const float dw = g_player_crop_w * scale;
        const float dh = g_player_crop_h * scale;
        const float min_x_frac = std::min( 0.5f, dw * 0.5f / box_w );
        const float max_x_frac = 1.0f - min_x_frac;
        const float min_y_frac = std::min( 0.5f, dh * 0.5f / h );
        const float max_y_frac = 1.0f - min_y_frac;
        g_avatar_x_frac = std::max( min_x_frac, std::min( max_x_frac, g_avatar_x_frac ) );
        g_avatar_y_frac = std::max( min_y_frac, std::min( max_y_frac, g_avatar_y_frac ) );
        const ImVec2 img0( p0.x + box_w * g_avatar_x_frac - dw * 0.5f,
                           p0.y + h * g_avatar_y_frac - dh * 0.5f );
        const ImVec2 img1( img0.x + dw, img0.y + dh );
        const ImVec2 uv0( static_cast<float>( g_player_crop_x ) / g_player_tex_w,
                          static_cast<float>( g_player_crop_y ) / g_player_tex_h );
        const ImVec2 uv1( static_cast<float>( g_player_crop_x + g_player_crop_w ) / g_player_tex_w,
                          static_cast<float>( g_player_crop_y + g_player_crop_h ) / g_player_tex_h );
        dl->PushClipRect( p0, p1, true );
        dl->AddImage( reinterpret_cast<ImTextureID>( g_player_tex.get() ),
                      img0, img1, uv0, uv1 );
        dl->PopClipRect();

        // The image, not the whole frame, is the handle. Position is kept as a
        // fraction of the frame so it survives frame resizes and tileset changes.
        ImGui::SetCursorScreenPos( img0 );
        ImGui::InvisibleButton( "##avatar_image_move", ImVec2( dw, dh ) );
        if( ImGui::IsItemActive() ) {
            const ImVec2 delta = ImGui::GetIO().MouseDelta;
            if( box_w > 1.0f ) {
                g_avatar_x_frac = std::max( min_x_frac, std::min( max_x_frac,
                                    g_avatar_x_frac + delta.x / box_w ) );
                uistate.inv_shell_avatar_x = static_cast<int>( std::lround( g_avatar_x_frac * 1000.0f ) );
            }
            if( h > 1.0f ) {
                g_avatar_y_frac = std::max( min_y_frac, std::min( max_y_frac,
                                    g_avatar_y_frac + delta.y / h ) );
                uistate.inv_shell_avatar_y = static_cast<int>( std::lround( g_avatar_y_frac * 1000.0f ) );
            }
        }
        if( ImGui::IsItemHovered() ) {
            ImGui::SetMouseCursor( ImGuiMouseCursor_ResizeAll );
            if( ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) {
                forget_avatar_position();
            }
        }
    } else {
        // Fallback for tilesets without player sprites or before the renderer is ready.
        const char *hint = ui_txt( "Player image" );
        const ImVec2 ts = ImGui::CalcTextSize( hint );
        dl->AddText( ImVec2( p0.x + ( box_w - ts.x ) * 0.5f,
                             p0.y + ( h - ts.y ) * 0.5f ),
                     kTextSecondary, hint );
    }

    // The handle is the bottom 6 px of the frame, drawn after the frame so the
    // list rows below cannot steal its clicks.
    ImGui::SetCursorScreenPos( ImVec2( p0.x, p1.y - 5.0f ) );
    ImGui::InvisibleButton( "##avatar_grip", ImVec2( box_w, 6.0f ) );
    if( ImGui::IsItemHovered() || ImGui::IsItemActive() ) {
        ImGui::SetMouseCursor( ImGuiMouseCursor_ResizeNS );
    }
    if( ImGui::IsItemActive() ) {
        // Save in font units, not pixels: the value then keeps its meaning across
        // content-scale and resolution changes (P2.5 persistence).
        g_avatar_h_units = std::max( 3.0f, std::min( g_avatar_h_units +
                                  ImGui::GetIO().MouseDelta.y / fsize, max_units ) );
        uistate.inv_shell_avatar_h = static_cast<int>( std::lround( g_avatar_h_units * 100.0f ) );
    }
    if( ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked( 0 ) ) {
        forget_avatar_height();
    }
    // Leave a 2 px gap so the row highlight does not touch the frame edge.
    ImGui::SetCursorScreenPos( ImVec2( p0.x, p1.y + 2.0f ) );
}

void shell_panel::draw_content_list( float content_w )
{
    ensure_column_state();
    const float fsize = ImGui::GetFontSize();
    const float grip = 0.25f * fsize;
    const float indent = 0.7f * fsize;
    // A fixed blank band before the tree itself: it is the dependable box-select
    // target even for top-level rows, where the depth-based indent is zero.
    const float lead_blank = 0.15f * fsize;
    const column_layout columns =
        make_column_layout( content_w, g_contents_columns, g_contents_name_units );
    const float view_width = std::max( 0.0f, columns.right_limit - columns.start );
    const bool need_hscroll = columns.total > view_width + 0.5f;
    const float hscroll_h = need_hscroll ? fsize * 1.2f : 0.0f;
    if( need_hscroll ) {
        g_contents_hscroll = std::max( 0.0f, std::min( g_contents_hscroll,
                                                       columns.total - view_width ) );
    } else {
        g_contents_hscroll = 0.0f;
    }
    ImGui::Separator();
    const ImVec2 header_origin = ImGui::GetCursorScreenPos();
    const float header_h = ImGui::GetTextLineHeight();
    const row *sel_icon = selected_icon();
    std::string contents_title = ui_txt( "Name" );
    if( vs.contents_sort.column == "name" ) {
        contents_title += sort_arrow( vs.contents_sort.desc );
    }
    if( sel_icon != nullptr ) {
        contents_title += "  " + sel_icon->name_plain;
    }
    pane_title( contents_title.c_str(), pane::contents, columns.name_end );
    draw_column_headers( columns, g_contents_columns, header_origin.x, header_origin.y,
                         "contents_cols", g_contents_name_units, g_contents_hscroll,
                         vs.contents_sort,
                         [&]( const std::string &column ) {
        toggle_sort_column( column, pane::contents );
    } );
    draw_name_sort_button( header_origin.x, header_origin.x + columns.name_end,
                           header_origin.y, header_h, "contents_name",
                           [&]() {
        toggle_sort_column( "name", pane::contents );
    } );
    ImGui::SetCursorScreenPos( ImVec2( header_origin.x, header_origin.y + header_h ) );
    ImGui::Separator();
    ImGui::BeginChild( "##rows", ImVec2( 0, need_hscroll ? -hscroll_h : 0 ), false,
                       ImGuiWindowFlags_NoNav );
    ImGui::SetWindowFontScale( g_content_scale );
    box_rects.clear();
    drop_row_hovered = false;
    if( scroll_to_selected && !visible.empty() ) {
        const float line_h = ImGui::GetTextLineHeightWithSpacing();
        const float view_h = ImGui::GetWindowHeight();
        const float target_y = static_cast<float>( vs.sel ) * line_h -
                               ( view_h - line_h ) * 0.5f;
        ImGui::SetScrollY( std::max( 0.0f, target_y ) );
        scroll_to_selected = false;
    }
    int pending_toggle = -1;
    bool cat_toggle_pending = false;
    ImGuiListClipper clipper;
    clipper.Begin( static_cast<int>( visible.size() ), ImGui::GetTextLineHeightWithSpacing() );
    while( clipper.Step() ) {
        for( int n = clipper.DisplayStart; n < clipper.DisplayEnd; ++n ) {
            const int idx = visible[static_cast<size_t>( n )];
            if( idx < 0 ) {
                // Synthetic category header of the flat projection.
                ImGui::PushID( n );
                // Triangle marks it as a group header, not an item row. The flat projection
                // is not collapsible, so the mark is a level cue only. TextDisabled is
                // c_unset in this theme and reads as black on black; group markers need
                // their own visible colour.
                const ImVec2 hdr_pos = ImGui::GetCursorScreenPos();
                const float hdr_w = std::max( 1.0f, ImGui::GetContentRegionAvail().x );
                const float hdr_h = ImGui::GetTextLineHeightWithSpacing();
                ImGui::SetCursorScreenPos( hdr_pos );
                const std::string &cat_id = flat_cat_ids[static_cast<size_t>( -idx - 1 )];
                const bool cat_closed = vs.flat_collapsed.count( cat_id ) > 0;
                ImGui::TextColored( ImVec4( 0.62f, 0.74f, 0.62f, 1.0f ),
                                    "%s %s", cat_closed ? "▶" : "▼",
                                    flat_titles[static_cast<size_t>( -idx - 1 )].c_str() );
                // 三角只负责收起/展开；收起状态在行循环之后统一应用，避免在
                // clipper 迭代中 rebuild 使 visible 失效。
                ImGui::SetCursorScreenPos( hdr_pos );
                if( ImGui::InvisibleButton( "##header_arrow",
                                            ImVec2( ImGui::GetFontSize() * 1.5f, hdr_h ) ) ) {
                    if( !vs.flat_collapsed.insert( cat_id ).second ) {
                        vs.flat_collapsed.erase( cat_id );
                    }
                    cat_toggle_pending = true;
                }
                // The rest of the header is a box-selection start, while a click alone
                // still only cancels the selection and never selects the category.
                ImGui::SetCursorScreenPos( ImVec2( hdr_pos.x + ImGui::GetFontSize() * 1.5f,
                                                   hdr_pos.y ) );
                ImGui::InvisibleButton( "##header_blank",
                                        ImVec2( std::max( 1.0f, hdr_w - ImGui::GetFontSize() * 1.5f ),
                                                hdr_h ) );
                const bool hdr_active = ImGui::IsItemActive();
                if( hdr_active && !box_active ) {
                    start_box_select( pane::contents, ImGui::GetIO().MousePos );
                }
                ImGui::SetCursorScreenPos( ImVec2( hdr_pos.x, hdr_pos.y + hdr_h ) );
                ImGui::PopID();
                continue;
            }
            const row &r = rows[static_cast<size_t>( idx )];
            ImGui::PushID( idx + 30000 );
            // The flat category projection has no tree, so any depth the rows carry
            // (pocket detail inside a container) must not apply here: otherwise every
            // item shifts right with nothing on screen to explain the indent.
            const bool flat_view = !vs.contents_sort.column.empty() || vs.icon_sel_key.empty();
            const int indent_depth = flat_view ? 0 : r.depth;
            const float row_y = ImGui::GetCursorPosY();
            const ImVec2 row_screen = ImGui::GetCursorScreenPos();
            const float row_w = std::max( 1.0f, ImGui::GetContentRegionAvail().x );
            const float row_h = ImGui::GetTextLineHeightWithSpacing();
            const bool is_sel = ( vs.sel == n && vs.focus == pane::contents );
            const bool in_range = selection_pane == pane::contents &&
                                  std::find( selection.begin(), selection.end(), idx ) !=
                                  selection.end();
            const bool sorted_flat = !vs.contents_sort.column.empty();
            const bool collapsible = !sorted_flat && ( r.is_header || r.expandable );
            bool collapsed = vs.collapsed.count( row_collapse_key( r ) ) > 0;
            // During search a collapsed ancestor of a hit is drawn open even if the
            // player had collapsed it before typing; otherwise the visible child row
            // would hang under a closed triangle.
            if( !filter.empty() && collapsed && row_has_visible_descendant( idx, visible ) ) {
                collapsed = false;
            }

            // One row is several hit volumes, not one full-width Selectable:
            //   gutter  = tree indentation, starts box selection / drops on the
            //             pane's focused container;
            //   marker  = expand/collapse only;
            //   body    = the item itself (click, drag, context menu, tooltip).
            // Keeping the gutter inside the row item is what made it highlight and
            // accept drops from the row it visually does not belong to.
            const float gutter_w = grip + lead_blank +
                                   static_cast<float>( indent_depth ) * indent;
            // Only rows that can expand need a marker column, and only items
            // that are actually worn/wielded need the two-glyph equip slot.
            // Reserving both for every row pushed the name several characters
            // away from the tree lines.
            const float marker_w = collapsible ? 0.7f * fsize : 0.0f;
            const float equip_w = ( r.worn || r.wielded ) ? 2.2f * fsize : 0.0f;
            const float content_x = row_screen.x + gutter_w;
            const float body_x = content_x + marker_w;
            const float lead_x = body_x;
            // Item tile sits immediately before the name, inside the body hit zone.
            // Headers keep the historical name position; only real items grow.
            const float icon_w = ( !r.is_header && r.it != nullptr ) ? 1.1f * fsize : 0.0f;
            const float icon_x = lead_x + equip_w;
            const float name_x = icon_x + icon_w;
            const float body_start = r.is_header ? body_x : icon_x;
            if( is_sel ) {
                keyboard_anchor = ImVec2( icon_x, row_screen.y + row_h * 0.5f );
                keyboard_anchor_valid = true;
            }
            const ImVec2 row_max( row_screen.x + row_w, row_screen.y + row_h );
            // The item name and the numeric columns end before the row's right
            // edge; the remainder is blank and must start box selection rather
            // than select/drag the row under a transparent full-width hit box.
            const float last_col_right = row_screen.x + columns.start + columns.total -
                                         g_contents_hscroll;
            const float body_right = std::max( body_start + 1.0f,
                                               std::min( row_max.x, last_col_right ) );
            const float body_w = std::max( 1.0f, std::min( body_right,
                                                            row_max.x ) - body_start );
            const float right_blank_w = std::max( 0.0f, row_max.x - ( body_start + body_w ) );

            ImGui::SetCursorScreenPos( row_screen );
            ImGui::InvisibleButton( "##tree_gutter",
                                    ImVec2( std::max( gutter_w, 1.0f ), row_h ) );
            const bool gutter_hovered = ImGui::IsItemHovered();
            const bool gutter_active = ImGui::IsItemActive();
            if( gutter_active && !box_active ) {
                start_box_select( pane::contents, ImGui::GetIO().MousePos );
            }

            bool marker_clicked = false;
            bool marker_hovered = false;
            if( marker_w > 0.1f ) {
                ImGui::SetCursorScreenPos( ImVec2( content_x, row_screen.y ) );
                marker_clicked = ImGui::InvisibleButton( "##tree_marker",
                                                         ImVec2( marker_w, row_h ) );
                marker_hovered = ImGui::IsItemHovered();
                if( marker_clicked && collapsible && filter.empty() ) {
                    pending_toggle = idx;
                }
            }

            // The worn/wielded glyph column is blank except for its two letters;
            // treating it as gutter makes the large left blank band a reliable
            // box-selection target instead of a row click/drag surface.
            bool lead_hovered = false;
            bool lead_active = false;
            if( !r.is_header && equip_w > 1.0f ) {
                ImGui::SetCursorScreenPos( ImVec2( lead_x, row_screen.y ) );
                ImGui::InvisibleButton( "##row_lead", ImVec2( equip_w, row_h ) );
                lead_hovered = ImGui::IsItemHovered();
                lead_active = ImGui::IsItemActive();
                if( lead_active && !box_active ) {
                    start_box_select( pane::contents, ImGui::GetIO().MousePos );
                }
            }

            const float body_x0 = body_start;
            const float body_w0 = r.is_header ? std::max( 1.0f, row_max.x - body_x0 ) :
                                  body_w;
            ImGui::SetCursorScreenPos( ImVec2( body_x0, row_screen.y ) );
            const bool body_clicked = ImGui::InvisibleButton(
                                          "##row_body", ImVec2( body_w0, row_h ) );
            const bool body_hovered = ImGui::IsItemHovered();
            // The body must stay the "last item" until its drag source and
            // context menu are registered. Creating the right blank button
            // first made both gestures operate on the blank instead of the row.
            if( !r.is_header && r.it ) {
                begin_drag( pane::contents, idx, r.name_plain.c_str() );
                if( r.it->is_container() || reload_drop_row( r ) ) {
                    accept_drop( pane::contents, idx );
                }
                if( ImGui::BeginPopupContextItem( "##ctx" ) ) {
                    vs.focus = pane::contents;
                    vs.sel = n;
                    draw_item_context_menu( idx );
                    ImGui::EndPopup();
                }
            }
            bool right_blank_hovered = false;
            bool right_blank_active = false;
            if( !r.is_header && right_blank_w > 2.0f ) {
                ImGui::SetCursorScreenPos( ImVec2( body_start + body_w, row_screen.y ) );
                ImGui::InvisibleButton( "##row_right_blank",
                                        ImVec2( right_blank_w, row_h ) );
                right_blank_hovered = ImGui::IsItemHovered();
                right_blank_active = ImGui::IsItemActive();
                if( right_blank_active && !box_active ) {
                    start_box_select( pane::contents, ImGui::GetIO().MousePos );
                }
            }
            if( !r.is_header && body_clicked ) {
                if( !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyShift ) {
                    selection.clear();
                    sel_anchor = -1;
                }
                vs.focus = pane::contents;
                vs.sel = n;
                if( ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift ) {
                    if( selection_pane != pane::contents ) {
                        selection.clear();
                    }
                    selection_pane = pane::contents;
                    if( std::find( selection.begin(), selection.end(), idx ) == selection.end() ) {
                        selection.push_back( idx );
                    }
                }
                footer.clear();
                if( ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) {
                    request_primary = true;
                }
            }
            if( !r.is_header && r.it && body_hovered &&
                !ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopupId ) ) {
                draw_item_tooltip( r );
            }

            if( !r.is_header && r.it ) {
                box_rects.push_back( box_row_rect{ idx, n, row_screen.x, row_screen.y,
                                                    row_max.x, row_max.y, true } );
            }

            ImDrawList *dl = ImGui::GetWindowDrawList();
            const bool row_selected = is_sel || in_range;
            if( row_selected ) {
                dl->AddRectFilled( row_screen, row_max, ImGui::GetColorU32( ImGuiCol_Header ) );
            } else if( body_hovered ) {
                dl->AddRectFilled( row_screen, row_max,
                                   ImGui::GetColorU32( ImGuiCol_HeaderHovered ) );
            }
            if( ( gutter_hovered || lead_hovered || right_blank_hovered ) &&
                !row_selected ) {
                // Blank hit zones tint only their own volume, not the item row.
                // That is the visible difference between "selectable item" and
                // "box selection can start here".
                const float blank_right = right_blank_hovered ? row_max.x :
                                         lead_hovered ? icon_x :
                                         row_screen.x + gutter_w;
                const float blank_left = right_blank_hovered ? body_start + body_w :
                                        lead_hovered ? lead_x : row_screen.x;
                dl->AddRectFilled( ImVec2( blank_left, row_screen.y ),
                                   ImVec2( blank_right, row_max.y ),
                                   ImGui::GetColorU32( ImGuiCol_HeaderHovered, 0.16f ) );
            }
            if( marker_hovered && collapsible ) {
                dl->AddRectFilled( ImVec2( content_x, row_screen.y ),
                                   ImVec2( content_x + marker_w, row_max.y ),
                                   ImGui::GetColorU32( ImGuiCol_HeaderHovered, 0.28f ) );
            }
            if( !flat_view ) {
                draw_tree_guides( dl, idx, n, visible, row_screen.x, row_screen.y, row_h,
                                  grip + lead_blank, indent, 0, row_selected );
            }
            if( collapsible ) {
                const ImU32 mark_col = row_selected ? IM_COL32( 235, 245, 235, 255 ) :
                                       marker_hovered ? IM_COL32( 225, 240, 225, 255 ) :
                                       IM_COL32( 185, 205, 185, 255 );
                // Filled shapes, not +/- text: in this theme TextDisabled is
                // c_unset and reads as black on the dark row background.
                const float cx = content_x + marker_w * 0.5f;
                const float cy = row_screen.y + row_h * 0.5f;
                const float s = fsize * 0.24f;
                if( collapsed ) {
                    dl->AddTriangleFilled( ImVec2( cx - s * 0.6f, cy - s ),
                                           ImVec2( cx - s * 0.6f, cy + s ),
                                           ImVec2( cx + s * 0.9f, cy ), mark_col );
                } else {
                    dl->AddTriangleFilled( ImVec2( cx - s, cy - s * 0.6f ),
                                           ImVec2( cx + s, cy - s * 0.6f ),
                                           ImVec2( cx, cy + s * 0.9f ), mark_col );
                }
            }
            if( !r.is_header && r.it ) {
                const item_icon_info icon_info = item_icon_for( *r.it, r.name_plain, false );
                draw_icon_graphic( icon_info, ImVec2( icon_x, row_screen.y ),
                                   ImVec2( icon_x + icon_w, row_screen.y + row_h ) );
            }
            if( !r.is_header && ( r.wielded || r.worn ) ) {
                dl->AddText( ImVec2( body_x, row_screen.y ),
                             IM_COL32( 205, 215, 190, 255 ),
                             r.wielded ? ui_txt( "W" ) : ui_txt( "C" ) );
            }
            if( r.is_header ) {
                ImGui::SetCursorScreenPos( ImVec2( body_x, row_screen.y ) );
                text_primary( "%s", r.name_plain.c_str() );
            } else {
                ImGui::SetCursorScreenPos( ImVec2( name_x, row_screen.y ) );
                const ImVec2 name_screen = ImGui::GetCursorScreenPos();
                const float name_right = row_screen.x + columns.name_end;
                ImGui::PushClipRect( name_screen,
                                     ImVec2( std::max( name_screen.x, name_right ),
                                             row_screen.y + row_h ),
                                     true );
                ImGui::PushStyleColor( ImGuiCol_Text, name_color( *r.it, r.worn, r.wielded ) );
                // Vanilla prints the stack size in front of the name ("6 bandage",
                // inventory_ui.cpp:762). The quantity column repeats it on purpose:
                // the column is aligned, the prefix survives a narrow name cell.
                if( r.agg_count > 1 ) {
                    ImGui::Text( "%d", r.agg_count );
                    ImGui::SameLine( 0.0f, fsize * 0.3f );
                }
                const float name_max_w = std::max( 0.0f, name_right -
                                                   ImGui::GetCursorScreenPos().x );
                draw_spans_ellipsized( r.spans, ImGui::GetStyleColorVec4( ImGuiCol_Text ),
                                       name_max_w );
                ImGui::PopStyleColor();
                if( !vs.contents_sort.column.empty() ) {
                    ImGui::SameLine();
                    text_meta( "‹%s›", r.owner.c_str() );
                }
                if( !r.suffix.empty() ) {
                    ImGui::SameLine();
                    text_meta( "%s", r.suffix.c_str() );
                }
                ImGui::PopClipRect();
            }
            if( !r.is_header && r.it ) {
                // A merged line reports the whole stack: six bandages weigh six
                // bandages, and the quantity column says 6 rather than 1.
                draw_column_cells( r, columns, g_contents_columns, row_screen.x, row_screen.y,
                                   g_contents_hscroll );
                // The row tooltip is drawn above by draw_item_tooltip(); this
                // older debug card duplicated the name and legend and was left
                // behind after the two-level tooltip landed.
            }
            ImGui::SetCursorPos( ImVec2( 0.0f, row_y ) );
            ImGui::NewLine();
            ImGui::PopID();
        }
    }
    if( box_active && box_pane == static_cast<int>( pane::contents ) ) {
        if( ImGui::IsMouseDragging( ImGuiMouseButton_Left, 3.0f ) ) {
            box_dragging = true;
        }
        if( box_dragging ) {
            const ImVec2 a = box_start;
            const ImVec2 b = ImGui::GetIO().MousePos;
            const ImVec2 lo( std::min( a.x, b.x ), std::min( a.y, b.y ) );
            const ImVec2 hi( std::max( a.x, b.x ), std::max( a.y, b.y ) );
            ImGui::GetWindowDrawList()->AddRectFilled(
                lo, hi, IM_COL32( 130, 160, 130, 48 ) );
            ImGui::GetWindowDrawList()->AddRect(
                lo, hi, IM_COL32( 160, 190, 160, 190 ) );
        }
        finish_box_select();
    }
    if( pending_toggle >= 0 ) {
        toggle_group( pending_toggle );
    }
    if( cat_toggle_pending ) {
        rebuild();
    }
    // Blank space under the last row, category titles and ordinary item rows all
    // target the whole column. In the category view that means the root icon
    // (pickup from the ground, cancel for player-owned items); in a container view
    // it means that container. Only an actual container row inserts above it.
    {
        const ImVec2 rest = ImGui::GetContentRegionAvail();
        if( rest.y > 2.0f && rest.x > 2.0f ) {
            ImGui::InvisibleButton( "##blank_drop", rest );
            if( ImGui::IsItemActive() && !box_active ) {
                start_box_select( pane::contents, ImGui::GetIO().MousePos );
            }
        }
    }
    accept_drop_column( pane::contents, selected_icon_row() );
    ImGui::EndChild();
    if( need_hscroll ) {
        draw_column_hscrollbar( content_w, view_width, columns.total, g_contents_hscroll,
                                "##contents_hscroll" );
    }
}

void shell_panel::draw_inventory_page()
{
    const float fsize = ImGui::GetFontSize();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float W = std::max( avail.x, 24.0f * fsize );

    // The icon strip sits on the right edge of the second column now, so the column
    // minimum has to cover it: list minimum plus strip plus gap. Text mode is capped
    // at four characters -- labels are drawn at 0.6x the UI font, so 2.4 * fsize is
    // exactly four of those; that keeps the strip narrower than the old 68 px while
    // still fitting names like "first aid kit".
    // 图标格是正方形：宽高同取 icon_cell，条带宽度按格子加内边距算。
    const float icon_cell = 2.2f * fsize;
    const float icon_w = std::max( icon_cell + 2.0f * ImGui::GetStyle().WindowPadding.x,
                                   vs.icon_text ?
                                   std::max( 2.4f * fsize + 2.0f * ImGui::GetStyle().WindowPadding.x,
                                             56.0f ) : 0.0f );
    const float min_w1 = 12.0f * fsize;
    const float min_w2 = 15.0f * fsize + icon_w;
    const float min_w3 = 8.0f * fsize;
    float w1 = std::max( W * g_col1_ratio, min_w1 );
    float w2 = std::max( W * g_col2_ratio, min_w2 );
    const float split_w = std::max( 3.0f, 0.35f * fsize );
    if( w1 + w2 + 2.0f * split_w + 18.0f * fsize > W && !equip_collapsed ) {
        equip_collapsed = true;
    }
    if( equip_collapsed ) {
        w1 = 2.0f * fsize;
    }
    const float splits = equip_collapsed ? split_w : 2.0f * split_w;
    float w3 = std::max( W - w1 - w2 - splits, min_w3 );

    // Sticky version of Ctrl-drag, for the keyboard-only path. Ctrl held during a
    // mouse drag always means "all" regardless of this switch.
    const std::string mode_txt = vs.whole_mode ? ui_txt( "Move: all" ) : ui_txt( "Move: one" );
    const double carried = units::to_gram( get_avatar().weight_carried() ) / 1000.0;
    const double capkg = units::to_gram( get_avatar().weight_capacity() ) / 1000.0;
    ImGui::TextUnformatted( ui_txt( "Search items (/ or click here)" ) );
    ImGui::SameLine();
    ImGui::PushID( "##filter" );
    ImGui::SetNextItemWidth( std::max( 140.0f, W * 0.28f ) );
    if( want_filter_focus ) {
        ImGui::SetKeyboardFocusHere();
        want_filter_focus = false;
    }
    char buf[256];
    snprintf( buf, sizeof( buf ), "%s", filter.c_str() );
    if( ImGui::InputText( "##filter_input", buf, sizeof( buf ) ) ) {
        filter = buf;
        refilter();
        clamp_selection();
    }
    ImGui::PopID();
    ImGui::SameLine();
    text_meta( "[u] %s", mode_txt.c_str() );
    ImGui::SameLine();
    text_meta( "[>] %s", vs.pocket_detail ? ui_txt( "Pocket detail: on" ) : ui_txt( "Pocket detail: off" ) );
    ImGui::SameLine();
    if( ImGui::SmallButton( "P" ) ) {
        vs.pocket_detail = !vs.pocket_detail;
        shell_options().pocket_detail = vs.pocket_detail;
        save_shell_options();
        rebuild();
        clamp_selection();
        footer = vs.pocket_detail ? ui_txt( "Pocket detail: on" ) : ui_txt( "Pocket detail: off" );
    }
    if( ImGui::IsItemHovered() ) {
        ImGui::SetTooltip( "%s", ui_txt( "Pocket detail: break containers down by pocket" ) );
    }
    ImGui::SameLine();
    text_meta( "[.] %s", sort_label( current_sort_spec() ).c_str() );
    if( quantity > 0 ) {
        ImGui::SameLine();
        text_meta( ui_txt( "Quantity ×%d" ), quantity );
    }
    ImGui::SameLine();
    ImGui::Text( " %s %s / %s kg", ui_txt( "Carried weight" ), fmt_num( carried ).c_str(),
                 fmt_num( capkg ).c_str() );
    ImGui::Separator();

    // Reserve the actual recent-message lines and, when present, one footer
    // line. The bottom key legend is intentionally gone.
    const std::vector<std::pair<std::string, std::string>> recent =
        Messages::recent_messages( 2 );
    const float lower_h = ImGui::GetTextLineHeightWithSpacing() *
                          static_cast<float>( recent.size() + ( footer.empty() ? 0 : 1 ) );
    const float area_h = std::max( ImGui::GetContentRegionAvail().y - lower_h,
                                   10.0f * fsize );
    const float area_y = ImGui::GetCursorPosY();

    const ImVec4 focus_border( 0.35f, 0.80f, 0.45f, 0.95f );
    const ImVec4 dim_border( 0.16f, 0.16f, 0.16f, 0.80f );

    // Drawn between panes; the hit box is wider than the visible line.
    const auto draw_splitter = [&]( const char *id ) -> bool {
        ImGui::SameLine( 0.0f, 0.0f );
        ImGui::SetCursorPosY( area_y );
        ImGui::InvisibleButton( id, ImVec2( split_w, area_h ) );
        const bool active = ImGui::IsItemActive();
        const bool hovered = ImGui::IsItemHovered();
        if( active || hovered ) {
            ImGui::SetMouseCursor( ImGuiMouseCursor_ResizeEW );
        }
        const ImVec2 mn = ImGui::GetItemRectMin();
        const ImVec2 mx = ImGui::GetItemRectMax();
        const float x = ( mn.x + mx.x ) * 0.5f;
        const ImU32 col = active ? ImGui::GetColorU32( ImGuiCol_Text ) :
                          hovered ? ImGui::GetColorU32( ImGuiCol_TextDisabled ) :
                          ImGui::GetColorU32( ImGuiCol_Border );
        ImGui::GetWindowDrawList()->AddLine( ImVec2( x, mn.y ), ImVec2( x, mx.y ), col, 1.0f );
        ImGui::SameLine( 0.0f, 0.0f );
        return active;
    };

    ImGui::PushStyleColor( ImGuiCol_Border, vs.focus == pane::equip ? focus_border : dim_border );
    ImGui::BeginChild( "##equip_pane", ImVec2( w1, area_h ), true, ImGuiWindowFlags_NoNav );
    ImGui::SetWindowFontScale( g_content_scale );
    if( equip_collapsed ) {
        if( ImGui::Button( ">", ImVec2( w1 - 8, area_h ) ) ) {
            equip_collapsed = false;
            shell_options().equip_collapsed = false;
            save_shell_options();
        }
        accept_drop( pane::equip, -1 );
    } else {
        if( ImGui::SmallButton( "<" ) ) {
            equip_collapsed = true;
            shell_options().equip_collapsed = true;
            save_shell_options();
        }
        ImGui::SameLine();
        pane_title( ui_txt( "Equipment" ), pane::equip );
        if( reorder_mode ) {
            ImGui::TextColored( ImVec4( 1.0f, 0.85f, 0.3f, 1.0f ), "%s",
                                ui_txt( "Reorder mode  lifted  + to place under cursor" ) );
        }
        ImGui::Separator();
        draw_avatar_box();
        ImGui::Separator();
        if( scroll_equip_to_selected && !equip_rows.empty() ) {
            const float line_h = ImGui::GetTextLineHeightWithSpacing();
            const float view_h = ImGui::GetWindowHeight();
            ImGui::SetScrollY( std::max( 0.0f, static_cast<float>( vs.equip_sel ) * line_h -
                                         ( view_h - line_h ) * 0.5f ) );
            scroll_equip_to_selected = false;
        }
        for( size_t i = 0; i < equip_rows.size(); ++i ) {
            equip_row &e = equip_rows[i];
            ImGui::PushID( static_cast<int>( i ) + 10000 );
            const float row_y = ImGui::GetCursorPosY();
            const ImVec2 row_screen = ImGui::GetCursorScreenPos();
            const float icon_w = 1.25f * fsize;
            const float row_h = ImGui::GetTextLineHeightWithSpacing();
            if( e.is_group ) {
                const bool is_sel = ( vs.equip_sel == static_cast<int>( i ) &&
                                      vs.focus == pane::equip );
                ImGui::PushStyleColor( ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4( kText ) );
                const bool clicked = ImGui::Selectable( e.label.c_str(), is_sel );
                ImGui::PopStyleColor();
                if( clicked ) {
                    vs.focus = pane::equip;
                    vs.equip_sel = static_cast<int>( i );
                    footer.clear();
                }
                if( e.has_bp ) {
                    accept_drop_bp( e.bp );
                }
                ImGui::PopID();
                continue;
            }
            const bool is_sel = ( vs.equip_sel == static_cast<int>( i ) &&
                                  vs.focus == pane::equip );
            const bool clicked = ImGui::Selectable( "##eq", is_sel,
                                                    ImGuiSelectableFlags_AllowDoubleClick );
            const bool row_hovered = ImGui::IsItemHovered();
            if( clicked ) {
                vs.focus = pane::equip;
                vs.equip_sel = static_cast<int>( i );
                footer.clear();
                if( ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) {
                    request_primary = true;
                }
            }
            // Bind drag/drop to the full-row Selectable, not to the trailing text.
            begin_drag( pane::equip, static_cast<int>( i ), e.name_plain.c_str() );
            accept_drop( pane::equip, e.worn_index );
            if( ImGui::BeginPopupContextItem( "##eq_ctx" ) ) {
                vs.focus = pane::equip;
                vs.equip_sel = static_cast<int>( i );
                draw_item_context_menu_at( e.loc );
                ImGui::EndPopup();
            }
            const item_icon_info icon_info = item_icon_for( *e.it, e.name_plain, false );
            draw_icon_graphic( icon_info, ImVec2( row_screen.x + 2.0f, row_screen.y ),
                               ImVec2( row_screen.x + icon_w, row_screen.y + row_h ) );
            ImGui::SetCursorScreenPos( ImVec2( row_screen.x + icon_w, row_screen.y ) );
            ImGui::PushStyleColor( ImGuiCol_Text, name_color( *e.it, true, false ) );
            ImGui::TextUnformatted( e.name_plain.c_str() );
            ImGui::PopStyleColor();
            if( !e.layer_tag.empty() ) {
                ImGui::SameLine();
                text_meta( "%s", e.layer_tag.c_str() );
            }
            if( lifted == e.worn_index ) {
                ImGui::SameLine();
                ImGui::TextUnformatted( ui_txt( "[Lifted]" ) );
            }
            if( is_sel ) {
                keyboard_anchor = ImVec2( row_screen.x + icon_w,
                                          row_screen.y + row_h * 0.5f );
                keyboard_anchor_valid = true;
            }
            if( row_hovered && !ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopupId ) ) {
                draw_equipment_tooltip( e );
            }
            ImGui::SetCursorPos( ImVec2( 0.0f, row_y ) );
            ImGui::NewLine();
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    if( !equip_collapsed ) {
        if( draw_splitter( "##split12" ) ) {
            float delta = ImGui::GetIO().MouseDelta.x;
            delta = std::max( delta, min_w1 - w1 );
            delta = std::min( delta, w2 - min_w2 );
            if( delta != 0.0f ) {
                w1 += delta;
                w2 -= delta;
                g_col1_ratio = w1 / W;
                g_col2_ratio = w2 / W;
                remember_column_ratios( w1, w2, W, true );
            }
        }
    } else {
        ImGui::SameLine( 0.0f, 0.0f );
    }

    // The icon strip lives inside this column, so focusing it keeps the column
    // border lit; only the cursor outline inside moves.
    ImGui::PushStyleColor( ImGuiCol_Border,
                           ( vs.focus == pane::contents || vs.focus == pane::icon ) ?
                           focus_border : dim_border );
    ImGui::BeginChild( "##struct_col", ImVec2( w2, area_h ), true, ImGuiWindowFlags_NoNav );
    ImGui::SetWindowFontScale( g_content_scale );
    {
        // List first, strip last: the strip becomes the pivot between the two item
        // sources (player items on its left, nearby on its right), so a drag from
        // either side crosses the same short distance (docs/20 §10.2 P2.1).
        const float icon_h = icon_cell;
        const float strip_gap = 2.0f * ImGui::GetStyle().ItemSpacing.x;
        // 条带必须完整留在列内：先留出条带与外边距，列表再取剩余宽度；
        // 宽度不足时收缩间距而不是让条带压到列表上（那会挡住条带的左边框）。
        const float avail_x = ImGui::GetContentRegionAvail().x;
        const float strip_reserve = icon_w + strip_gap;
        const float right_pad = std::max( 0.0f, std::min( 3.0f, avail_x - strip_reserve -
                                          4.0f * fsize ) );
        const float list_w = std::max( avail_x - strip_reserve - right_pad, 4.0f * fsize );
        ImGui::BeginChild( "##content_panel", ImVec2( list_w, 0.0f ), false,
                           ImGuiWindowFlags_NoNav );
        ImGui::SetWindowFontScale( g_content_scale );
        draw_content_list( ImGui::GetContentRegionAvail().x );
        ImGui::EndChild();
        ImGui::SameLine( 0.0f, strip_gap );
        ImGui::BeginChild( "##icon_strip", ImVec2( icon_w, 0.0f ), false,
                           ImGuiWindowFlags_NoNav );
    ImGui::SetWindowFontScale( g_content_scale );
        std::vector<std::pair<int, float>> icon_centers;
        const ImVec2 strip_origin = ImGui::GetCursorScreenPos();
        const float strip_w = icon_cell;
        float icon_y = strip_origin.y;
        if( ImGui::SmallButton( "T" ) ) {
            vs.icon_text = !vs.icon_text;
            shell_options().icon_text = vs.icon_text;
            save_shell_options();
            footer = vs.icon_text ? ui_txt( "Icon bar: text mode" ) : ui_txt( "Icon bar: tile mode" );
        }
        if( ImGui::IsItemHovered() ) {
            ImGui::SetTooltip( "%s", ui_txt( "Toggle icon bar text mode (also works without tiles)" ) );
        }
        ImGui::SameLine();
        if( ImGui::SmallButton( uistate.inv_shell_icon_locked ? "L" : "-" ) ) {
            uistate.inv_shell_icon_locked = !uistate.inv_shell_icon_locked;
            footer = uistate.inv_shell_icon_locked ? ui_txt( "Icon order locked" ) :
                     ui_txt( "Icon order unlocked" );
        }
        if( ImGui::IsItemHovered() ) {
            ImGui::SetTooltip( "%s", uistate.inv_shell_icon_locked ?
                               ui_txt( "Lock icon order (only affects reordering, not dropping)" ) :
                               ui_txt( "Unlock icon order" ) );
        }
        icon_y = ImGui::GetCursorScreenPos().y + ImGui::GetStyle().ItemSpacing.y;
        ImGui::SetCursorScreenPos( ImVec2( strip_origin.x, icon_y ) );
        if( ImGui::Selectable( "≡", vs.icon_sel_key.empty(), 0,
                               ImVec2( strip_w, icon_h ) ) ) {
            vs.icon_sel_key.clear();
            vs.icon_sel = -1;
            vs.focus = pane::icon;
            refilter();
            clamp_selection();
            scroll_to_selected = true;
            footer.clear();
        }
        const float root_bottom = ImGui::GetItemRectMax().y;
        // Keyboard cursor on the root icon. Drawn separately from the selection
        // highlight because "which view is shown" and "where the cursor is" are
        // different questions in every other pane too.
        if( vs.focus == pane::icon && vs.icon_sel == -1 ) {
            ImGui::GetWindowDrawList()->AddRect( ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                                 IM_COL32( 255, 255, 255, 255 ), 0.0f, 0, 2.0f );
        }
        accept_drop( pane::icon, -1 );
        if( ImGui::IsItemHovered() ) {
            ImGui::SetTooltip( "%s", ui_txt( "Category view (root icon)" ) );
        }
        icon_y = root_bottom + ImGui::GetStyle().ItemSpacing.y;
        int icon_slot = 0;
        for( int icon_index : icon_rows ) {
            const row &ir = rows[static_cast<size_t>( icon_index )];
            ImGui::PushID( icon_index + 90000 );
            const bool selected = icon_persist_key( ir ) == vs.icon_sel_key;
            const item_icon_info icon_info = item_icon_for( *ir.it, ir.name_plain, vs.icon_text );
            const char *icon_label = "##icon";
            ImGui::SetCursorScreenPos( ImVec2( strip_origin.x, icon_y ) );
            if( ImGui::Selectable( icon_label, selected, 0, ImVec2( strip_w, icon_h ) ) ) {
                vs.icon_sel_key = icon_persist_key( ir );
                // Clicking picks the container for the contents column, and the
                // keyboard stays on the strip: the next ↑/↓ picks another one.
                vs.icon_sel = icon_slot;
                vs.focus = pane::icon;
                refilter();
                clamp_selection();
                scroll_to_selected = true;
                footer.clear();
            }
            if( ImGui::BeginPopupContextItem( "##icon_ctx" ) ) {
                vs.icon_sel_key = icon_persist_key( ir );
                vs.icon_sel = icon_slot;
                vs.focus = pane::icon;
                draw_item_context_menu_at( ir.loc );
                ImGui::EndPopup();
            }
            const ImVec2 icon_min = ImGui::GetItemRectMin();
            const ImVec2 icon_max = ImGui::GetItemRectMax();
            draw_icon_graphic( icon_info, icon_min, icon_max );
            if( vs.focus == pane::icon && vs.icon_sel == icon_slot ) {
                ImGui::GetWindowDrawList()->AddRect( icon_min, icon_max,
                                                     IM_COL32( 255, 255, 255, 255 ), 0.0f, 0, 2.0f );
            }
            ++icon_slot;
            const float icon_cy = 0.5f * ( icon_min.y + icon_max.y );
            icon_centers.emplace_back( icon_index, icon_cy );
            if( !uistate.inv_shell_icon_locked &&
                ImGui::BeginDragDropSource( ImGuiDragDropFlags_SourceAllowNullID ) ) {
                g_icon_drag_src = icon_index;
                ImGui::SetDragDropPayload( "UI_SHELL_ICON", &icon_index, sizeof( int ) );
                ImGui::TextUnformatted( ir.name_plain.c_str() );
                ImGui::EndDragDropSource();
            }
            accept_drop( pane::icon, icon_index );
            if( ImGui::IsItemHovered() ) {
                ImGui::BeginTooltip();
                ImGui::TextUnformatted( ir.name_plain.c_str() );
                if( ir.has_capacity ) {
                    text_meta( "%s %s/%s L", ui_txt( "Capacity" ), fmt_l( ir.used_l ).c_str(),
                                         fmt_l( ir.cap_l ).c_str() );
                }
                text_meta( "%s", ui_txt( "Click to view this container's contents" ) );
                ImGui::EndTooltip();
            }
            icon_y = icon_min.y + icon_h + ImGui::GetStyle().ItemSpacing.y;
            ImGui::PopID();
        }
        // Icon reorder intentionally bypasses ImGui drop targets; on release, use the
        // mouse y between icon centers to pick the insertion slot.
        if( g_icon_drag_src >= 0 && !ImGui::IsMouseDown( 0 ) ) {
            const ImVec2 strip_min = ImGui::GetWindowPos();
            const ImVec2 strip_max( strip_min.x + ImGui::GetWindowSize().x,
                                    strip_min.y + ImGui::GetWindowSize().y );
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            if( mouse.x >= strip_min.x && mouse.x <= strip_max.x &&
                mouse.y >= strip_min.y && mouse.y <= strip_max.y ) {
                int insert_pos = 0;
                for( const auto &c : icon_centers ) {
                    if( c.second < mouse.y ) {
                        ++insert_pos;
                    }
                }
                move_icon_to_position( g_icon_drag_src, insert_pos );
            }
            g_icon_drag_src = -1;
        }
        ImGui::EndChild();
        ImGui::EndChild();
    }
    ImGui::PopStyleColor();
    if( draw_splitter( "##split23" ) ) {
        // Keep w3 above its minimum; the drag only grows or shrinks w2.
        const float max_w2 = std::max( min_w2, W - w1 - splits - min_w3 );
        float delta = ImGui::GetIO().MouseDelta.x;
        delta = std::max( delta, min_w2 - w2 );
        delta = std::min( delta, max_w2 - w2 );
        if( delta != 0.0f ) {
            w2 += delta;
            w3 = std::max( W - w1 - w2 - splits, min_w3 );
            g_col2_ratio = w2 / W;
            remember_column_ratios( equip_collapsed ? g_col1_ratio * W : w1, w2, W,
                                    !equip_collapsed );
        }
    }

    ImGui::PushStyleColor( ImGuiCol_Border, vs.focus == pane::nearby ? focus_border : dim_border );
    ImGui::BeginChild( "##contents_pane", ImVec2( w3, area_h ), true,
                       ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse );
    ImGui::SetWindowFontScale( g_content_scale );
    draw_nearby_strip();
    ensure_column_state();
    const float near_content_w = ImGui::GetContentRegionAvail().x;
    const column_layout near_columns = make_column_layout( near_content_w,
                                                           g_nearby_columns, g_nearby_name_units );
    const float near_view_width = std::max( 0.0f, near_columns.right_limit - near_columns.start );
    const bool near_need_hscroll = near_columns.total > near_view_width + 0.5f;
    const float near_hscroll_h = near_need_hscroll ? fsize * 1.2f : 0.0f;
    if( near_need_hscroll ) {
        g_nearby_hscroll = std::max( 0.0f, std::min( g_nearby_hscroll,
                                                     near_columns.total - near_view_width ) );
    } else {
        g_nearby_hscroll = 0.0f;
    }
    ImGui::Separator();
    {
        const ImVec2 header_origin = ImGui::GetCursorScreenPos();
        const float header_h = ImGui::GetTextLineHeight();
        std::string name_label = ui_txt( "Name" );
        if( vs.nearby_sort.column == "name" ) {
            name_label += sort_arrow( vs.nearby_sort.desc );
        }
        if( vs.nearby_sort.column == "name" ) {
            ImGui::TextColored( ImVec4( 0.84f, 0.94f, 0.82f, 1.0f ), "%s", name_label.c_str() );
        } else {
            text_meta( "%s", name_label.c_str() );
        }
        draw_column_headers( near_columns, g_nearby_columns, header_origin.x,
                             header_origin.y, "nearby_cols", g_nearby_name_units,
                             g_nearby_hscroll, vs.nearby_sort,
                             [&]( const std::string &column ) {
            toggle_sort_column( column, pane::nearby );
        } );
        draw_name_sort_button( header_origin.x, header_origin.x + near_columns.name_end,
                               header_origin.y, header_h, "nearby_name",
                               [&]() {
            toggle_sort_column( "name", pane::nearby );
        } );
        ImGui::SetCursorScreenPos( ImVec2( header_origin.x, header_origin.y + header_h ) );
    }
    ImGui::Separator();
    ImGui::BeginChild( "##nearby", ImVec2( 0, near_need_hscroll ? -near_hscroll_h : 0 ), false,
                       ImGuiWindowFlags_NoNav );
    ImGui::SetWindowFontScale( g_content_scale );
    box_rects.clear();
    drop_row_hovered = false;
    const auto nearby_blank_target = [&]( int &dst, int &tile ) {
        dst = -1;
        tile = -1;
        if( vs.near_src == view_state::nearby_src::container ) {
            if( vs.near_slot >= 0 &&
                vs.near_slot < static_cast<int>( near_slots.size() ) ) {
                dst = near_slots[static_cast<size_t>( vs.near_slot )].row;
            }
        } else if( vs.near_src == view_state::nearby_src::tile ) {
            tile = vs.near_tile;
        } else {
            tile = 4;
        }
    };
    // The tile view gets an explicit floor line at the top of its list. It is part
    // of the list, not an extra block in the strip above (docs/20 §5.10.3): other
    // drops in this pane go through the tile's container chain.
    if( vs.near_src == view_state::nearby_src::tile ) {
        const ImVec2 g0 = ImGui::GetCursorScreenPos();
        const float gw = std::max( 1.0f, ImGui::GetContentRegionAvail().x );
        const float gh = ImGui::GetTextLineHeightWithSpacing();
        ImGui::PushID( "##ground_row" );
        ImGui::InvisibleButton( "##ground_drop", ImVec2( gw, gh ) );
        const bool g_hover = ImGui::IsItemHovered();
        accept_drop( pane::nearby, -1, vs.near_tile, true );
        ImDrawList *gdl = ImGui::GetWindowDrawList();
        gdl->AddRectFilled( g0, ImVec2( g0.x + gw, g0.y + gh ),
                            g_hover ? IM_COL32( 52, 62, 52, 190 ) :
                            IM_COL32( 30, 34, 30, 150 ) );
        gdl->AddLine( ImVec2( g0.x, g0.y + gh - 1.0f ),
                      ImVec2( g0.x + gw, g0.y + gh - 1.0f ),
                      IM_COL32( 92, 108, 92, 180 ) );
        gdl->AddText( ImVec2( g0.x + fsize * 0.4f, g0.y + 1.0f ),
                      IM_COL32( 216, 226, 208, 240 ), ui_txt( "Ground" ) );
        ImGui::PopID();
    }
    if( visible_nearby.empty() ) {
        text_disabled( "%s", ui_txt( "Nothing within reach" ) );
    }
    // Negative entries are synthetic category titles (flat view); positive entries
    // keep their depth so the tile/container views still read as a tree. A sorted
    // view is always a flat list of items, so depth and tree guides are suppressed.
    const bool nearby_sorted = !vs.nearby_sort.column.empty();
    for( size_t i = 0; i < visible_nearby.size(); ++i ) {
        const int e = visible_nearby[i];
        if( e < 0 ) {
            ImGui::PushID( static_cast<int>( i ) + 60000 );
            const ImVec2 hdr_pos = ImGui::GetCursorScreenPos();
            const float hdr_w = std::max( 1.0f, ImGui::GetContentRegionAvail().x );
            const float hdr_h = ImGui::GetTextLineHeightWithSpacing();
            ImGui::SetCursorScreenPos( hdr_pos );
            ImGui::TextColored( ImVec4( 0.62f, 0.74f, 0.62f, 1.0f ),
                                "▼ %s", near_titles[static_cast<size_t>( -e - 1 )].c_str() );
            ImGui::SetCursorScreenPos( hdr_pos );
            ImGui::InvisibleButton( "##near_header_blank", ImVec2( hdr_w, hdr_h ) );
            const bool hdr_active = ImGui::IsItemActive();
            if( hdr_active && !box_active ) {
                start_box_select( pane::nearby, ImGui::GetIO().MousePos );
            }
            ImGui::SetCursorScreenPos( ImVec2( hdr_pos.x, hdr_pos.y + hdr_h ) );
            ImGui::PopID();
            continue;
        }
        const row &r = rows[static_cast<size_t>( e )];
        // A slot view is rooted at its container, so indentation counts from there;
        // otherwise every line would start one level deeper than it should.
        const int depth = nearby_sorted ? 0 : std::max( 0, r.depth - vs.near_base_depth );
        const bool is_sel = vs.focus == pane::nearby && vs.near_sel == static_cast<int>( i );
        const bool in_range = selection_pane == pane::nearby &&
                              std::find( selection.begin(), selection.end(), e ) !=
                              selection.end();
        ImGui::PushID( e + 40000 );
        if( r.it == nullptr ) {
            ImGui::SetCursorPosX( ImGui::GetCursorPosX() +
                                  ( 0.5f + static_cast<float>( depth ) * 0.9f ) * fsize );
            text_primary( "%s", r.name_plain.c_str() );
        } else {
            const float row_y = ImGui::GetCursorPosY();
            const ImVec2 row_screen0 = ImGui::GetCursorScreenPos();
            const float row_w = std::max( 1.0f, ImGui::GetContentRegionAvail().x );
            const float row_h = ImGui::GetTextLineHeightWithSpacing();
            // Fixed blank band at every depth; the depth indent adds on top.
            const float near_base_x = 1.25f * fsize;
            const float near_indent = 0.9f * fsize;
            const float gutter_w = near_base_x + static_cast<float>( depth ) * near_indent;
            const float body_x = row_screen0.x + gutter_w;
            const float icon_w = 1.25f * fsize;
            const float name_x = body_x + icon_w;
            const ImVec2 row_max( row_screen0.x + row_w, row_screen0.y + row_h );
            const float near_last_col_right = row_screen0.x + near_columns.start +
                                              near_columns.total - g_nearby_hscroll;
            const float body_right = std::max( body_x + 1.0f,
                                               std::min( row_max.x, near_last_col_right ) );
            const float body_w = std::max( 1.0f, body_right - body_x );
            const float right_blank_w = std::max( 0.0f, row_max.x - ( body_x + body_w ) );
            const bool row_selected = is_sel || in_range;
            if( is_sel ) {
                keyboard_anchor = ImVec2( body_x, row_screen0.y + row_h * 0.5f );
                keyboard_anchor_valid = true;
            }

            // Same hit-zone split as the player pane: the left tree strip starts box
            // selection and the body carries the item. A full-row Selectable here made
            // the tree blank highlight and accept drops as if it were the item row.
            ImGui::SetCursorScreenPos( row_screen0 );
            ImGui::InvisibleButton( "##near_gutter",
                                    ImVec2( std::max( gutter_w, 1.0f ), row_h ) );
            const bool gutter_hovered = ImGui::IsItemHovered();
            const bool gutter_active = ImGui::IsItemActive();
            if( gutter_active && !box_active ) {
                start_box_select( pane::nearby, ImGui::GetIO().MousePos );
            }

            ImGui::SetCursorScreenPos( ImVec2( body_x, row_screen0.y ) );
            const bool body_clicked = ImGui::InvisibleButton(
                                          "##nrow_body", ImVec2( body_w, row_h ) );
            const bool body_hovered = ImGui::IsItemHovered();
            // Register the row's drag source and context menu while the body is
            // still the last item. The old order created the right blank button
            // first, so dragging the blank also started dragging the item.
            begin_drag( pane::nearby, e, r.name_plain.c_str() );
            if( r.it->is_container() ) {
                accept_drop( pane::nearby, e );
            }
            if( ImGui::BeginPopupContextItem( "##nrow_ctx" ) ) {
                vs.focus = pane::nearby;
                vs.near_top = false;
                vs.near_sel = static_cast<int>( i );
                draw_item_context_menu_at( r.loc );
                ImGui::EndPopup();
            }
            if( body_hovered && !ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopupId ) ) {
                draw_item_tooltip( r );
            }
            if( body_clicked ) {
                if( !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyShift ) {
                    selection.clear();
                    sel_anchor = -1;
                }
                vs.focus = pane::nearby;
                vs.near_top = false;
                vs.near_sel = static_cast<int>( i );
                if( ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift ) {
                    if( selection_pane != pane::nearby ) {
                        selection.clear();
                    }
                    selection_pane = pane::nearby;
                    if( std::find( selection.begin(), selection.end(), e ) == selection.end() ) {
                        selection.push_back( e );
                    }
                }
            }
            if( is_sel && nearby_scroll_to_selected ) {
                ImGui::SetScrollHereY( 0.5f );
                nearby_scroll_to_selected = false;
            }
            bool right_blank_hovered = false;
            bool right_blank_active = false;
            if( right_blank_w > 2.0f ) {
                ImGui::SetCursorScreenPos( ImVec2( body_x + body_w, row_screen0.y ) );
                ImGui::InvisibleButton( "##near_right_blank",
                                        ImVec2( right_blank_w, row_h ) );
                right_blank_hovered = ImGui::IsItemHovered();
                right_blank_active = ImGui::IsItemActive();
                if( right_blank_active && !box_active ) {
                    start_box_select( pane::nearby, ImGui::GetIO().MousePos );
                }
            }

            box_rects.push_back( box_row_rect{ e, static_cast<int>( i ), row_screen0.x,
                                                row_screen0.y, row_max.x, row_max.y, true } );

            ImDrawList *dl = ImGui::GetWindowDrawList();
            if( row_selected ) {
                dl->AddRectFilled( row_screen0, row_max,
                                   ImGui::GetColorU32( ImGuiCol_Header ) );
            } else if( body_hovered ) {
                dl->AddRectFilled( row_screen0, row_max,
                                   ImGui::GetColorU32( ImGuiCol_HeaderHovered ) );
            }
            if( ( gutter_hovered || right_blank_hovered ) && !row_selected ) {
                const float left = right_blank_hovered ? body_x + body_w : row_screen0.x;
                const float right = right_blank_hovered ? row_max.x :
                                    row_screen0.x + gutter_w;
                dl->AddRectFilled( ImVec2( left, row_screen0.y ),
                                   ImVec2( right, row_max.y ),
                                   ImGui::GetColorU32( ImGuiCol_HeaderHovered, 0.16f ) );
            }
            if( !nearby_sorted && vs.near_src != view_state::nearby_src::category ) {
                draw_tree_guides( dl, e, static_cast<int>( i ), visible_nearby,
                                  row_screen0.x, row_screen0.y, row_h, near_base_x,
                                  near_indent, vs.near_base_depth, row_selected );
            }

            const item_icon_info icon_info = item_icon_for( *r.it, r.name_plain, false );
            draw_icon_graphic( icon_info, ImVec2( body_x, row_screen0.y ),
                               ImVec2( body_x + icon_w, row_screen0.y + row_h ) );
            ImGui::SetCursorScreenPos( ImVec2( name_x, row_screen0.y ) );
            ImGui::PushStyleColor( ImGuiCol_Text, name_color( *r.it, r.worn, r.wielded ) );
            if( r.agg_count > 1 ) {
                ImGui::Text( "%d", r.agg_count );
                ImGui::SameLine( 0.0f, fsize * 0.3f );
            }
            const float name_max_w = std::max( 0.0f, row_screen0.x + near_columns.name_end -
                                               ImGui::GetCursorScreenPos().x );
            draw_spans_ellipsized( r.spans, ImGui::GetStyleColorVec4( ImGuiCol_Text ),
                                   name_max_w );
            ImGui::PopStyleColor();
            draw_column_cells( r, near_columns, g_nearby_columns, row_screen0.x,
                               row_screen0.y, g_nearby_hscroll );
            ImGui::SetCursorPos( ImVec2( 0.0f, row_y ) );
            ImGui::NewLine();
        }
        ImGui::PopID();
    }
    if( box_active && box_pane == static_cast<int>( pane::nearby ) ) {
        if( ImGui::IsMouseDragging( ImGuiMouseButton_Left, 3.0f ) ) {
            box_dragging = true;
        }
        if( box_dragging ) {
            const ImVec2 a = box_start;
            const ImVec2 b = ImGui::GetIO().MousePos;
            const ImVec2 lo( std::min( a.x, b.x ), std::min( a.y, b.y ) );
            const ImVec2 hi( std::max( a.x, b.x ), std::max( a.y, b.y ) );
            ImGui::GetWindowDrawList()->AddRectFilled(
                lo, hi, IM_COL32( 130, 160, 130, 48 ) );
            ImGui::GetWindowDrawList()->AddRect(
                lo, hi, IM_COL32( 160, 190, 160, 190 ) );
        }
        finish_box_select();
    }
    // Blank space in the third pane drops into what the pane is showing: the
    // current slot, the current cell, or underfoot. Treating a blank area as an
    // invalid target would read as a broken drop (docs/20 P2.3).
    {
        const ImVec2 rest = ImGui::GetContentRegionAvail();
        if( rest.y > 2.0f && rest.x > 2.0f ) {
            ImGui::InvisibleButton( "##nearby_blank", rest );
            if( ImGui::IsItemActive() && !box_active ) {
                start_box_select( pane::nearby, ImGui::GetIO().MousePos );
            }
        }
    }
    {
        int dst = -1;
        int tile = -1;
        nearby_blank_target( dst, tile );
        // The category view's blank area keeps its old "drop underfoot" meaning;
        // tile views use the tile's container chain and only the ground row is
        // explicitly the floor (docs/20 §5.10).
        accept_drop_column( pane::nearby, dst, tile,
                            vs.near_src == view_state::nearby_src::category );
    }
    ImGui::EndChild();
    if( near_need_hscroll ) {
        draw_column_hscrollbar( near_content_w, near_view_width,
                                near_columns.total, g_nearby_hscroll,
                                "##nearby_hscroll" );
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    for( auto it = recent.rbegin(); it != recent.rend(); ++it ) {
        ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 0.90f, 0.90f, 0.82f, 1.0f ) );
        ImGui::TextUnformatted( it->first.c_str() );
        ImGui::PopStyleColor();
    }

    if( !footer.empty() ) {
        ImGui::TextUnformatted( footer.c_str() );
    }

    // Keyboard item menu. Right-click opens a context popup directly on the row;
    // X has no pointer position, so the same menu is centered over the panel.
    keyboard_context_popup_open = false;
    if( show_keyboard_context ) {
        show_keyboard_context = false;
        ImGui::SetNextWindowPos( ImGui::GetIO().DisplaySize * 0.5f,
                                 ImGuiCond_Appearing, ImVec2( 0.5f, 0.5f ) );
        ImGui::OpenPopup( "##keyboard_item_ctx" );
    }
    if( ImGui::BeginPopup( "##keyboard_item_ctx" ) ) {
        keyboard_context_popup_open = true;
        if( keyboard_context_close ) {
            keyboard_context_close = false;
            ImGui::CloseCurrentPopup();
        }
        keyboard_context_menu_active = true;
        draw_item_context_menu_at( keyboard_context_loc );
        keyboard_context_menu_active = false;
        ImGui::EndPopup();
    }
}

// Verb picker, drawn after the shell window ends so it is top-level and not
// clipped by the page.
void shell_panel::draw_hotbar_verb_picker()
{
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const ImU32 plain_col = ImGui::GetColorU32( ImGuiCol_Text );
    const ImU32 hotbar_col = ImGui::GetColorU32( ImVec4( 0.55f, 0.78f, 0.95f, 1.0f ) );
    if( hotbar_picker_open ) {
        // Follow the menu anchor and keep the picker inside the screen.
        ImVec2 pos( hotbar_picker_anchor.x + ImGui::GetFontSize() * 0.6f,
                    hotbar_picker_anchor.y + ImGui::GetFontSize() * 0.4f );
        pos.x = std::clamp( pos.x, 8.0f, std::max( 8.0f, disp.x - 240.0f ) );
        pos.y = std::clamp( pos.y, 8.0f, std::max( 8.0f, disp.y - 220.0f ) );
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar |
                                       ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                       ImGuiWindowFlags_NoSavedSettings |
                                       ImGuiWindowFlags_AlwaysAutoResize |
                                       ImGuiWindowFlags_NoFocusOnAppearing |
                                       ImGuiWindowFlags_NoBringToFrontOnFocus;
        ImGui::SetNextWindowPos( pos, ImGuiCond_Always );
        ImGui::SetNextWindowSizeConstraints( ImVec2( 200.0f, 0.0f ),
                                             ImVec2( 360.0f, disp.y * 0.9f ) );
        ImGui::SetNextWindowBgAlpha( 0.97f );
        if( ImGui::Begin( "##hotbar_verb_picker", nullptr, flags ) ) {
            ImGui::BringWindowToDisplayFront( ImGui::GetCurrentWindow() );
            ImGui::SetWindowFontScale( g_content_scale );
            ImGui::PushStyleColor( ImGuiCol_Text, hotbar_col );
            ImGui::TextUnformatted( ui_txt( "Hotbar verb" ) );
            ImGui::PopStyleColor();
            ImGui::Separator();
            const int count = static_cast<int>( sizeof( hotbar_bind_labels ) /
                                                sizeof( hotbar_bind_labels[0] ) );
            for( int i = 0; i < count; ++i ) {
                const bool sel = i == hotbar_picker_sel;
                ImGui::PushStyleColor( ImGuiCol_Text, sel ? plain_col : hotbar_col );
                if( ImGui::Selectable( ui_txt( hotbar_bind_labels[i] ), sel ) ) {
                    ImGui::PopStyleColor();
                    hotbar_picker_choose( *this, i );
                    break;
                }
                ImGui::PopStyleColor();
                if( ImGui::IsItemHovered() ) {
                    hotbar_picker_sel = i;
                }
            }
            ImGui::Separator();
            ImGui::PushStyleColor( ImGuiCol_Text, kTextDisabled );
            if( ImGui::Selectable( ui_txt( "Cancel" ) ) ) {
                hotbar_picker_open = false;
            }
            ImGui::PopStyleColor();
            // The opening click still counts as pressed in this ImGui frame, so skip it;
            // otherwise the picker closes on the click that opened it.
            if( hotbar_picker_open && ImGui::GetFrameCount() != hotbar_picker_open_frame ) {
                const ImVec2 wp = ImGui::GetWindowPos();
                const ImVec2 ws = ImGui::GetWindowSize();
                const ImVec2 mp = ImGui::GetIO().MousePos;
                if( ImGui::IsMouseClicked( 0 ) &&
                    ( mp.x < wp.x || mp.x > wp.x + ws.x ||
                      mp.y < wp.y || mp.y > wp.y + ws.y ) ) {
                    hotbar_picker_open = false;
                }
            }
        }
        ImGui::End();
    }
}

// Native-screen actions that the character page queues until the shell has
// closed: both open original menus (inventory selector / confirmation popups),
// which must not run while the ImGui window still owns input.
static void character_change_armor_sprite( Character &you )
{
    item_location target_loc = game_menus::inv::change_sprite( you );
    if( !target_loc || !target_loc.get_item() ) {
        return;
    }
    item *target_item = target_loc.get_item();
    uilist menu;
    menu.title = _( "Change sprite" );
    menu.addentry( 0, true, MENU_AUTOASSIGN, _( "Select sprite from items" ) );
    menu.addentry( 1, true, MENU_AUTOASSIGN, _( "Restore default sprite" ) );
    menu.addentry( 2, true, MENU_AUTOASSIGN, _( "Cancel" ) );
    menu.query();
    if( menu.ret == 0 ) {
        auto armor_filter = []( const item & i ) {
            return i.is_armor();
        };
        item_location sprite_loc = game_menus::inv::titled_filter_menu( armor_filter, you,
                                    _( "Select appearance of this armor:" ), -1,
                                    _( "You have nothing to wear." ) );
        if( sprite_loc && sprite_loc.get_item() ) {
            const item *sprite_item = sprite_loc.get_item();
            const std::string variant = sprite_item->has_itype_variant()
                                        ? sprite_item->itype_variant().id : "";
            target_item->set_var( "sprite_override", sprite_item->typeId().str() );
            target_item->set_var( "sprite_override_variant", variant );
        }
    } else if( menu.ret == 1 ) {
        target_item->erase_var( "sprite_override" );
        target_item->erase_var( "sprite_override_variant" );
    }
}

bool shell_open()
{
    return g_shell_open;
}

void apply_mouse_cursor( int cursor )
{
    apply_shell_mouse_cursor( static_cast<ImGuiMouseCursor>( cursor ) );
}

namespace
{

// 原版 calc_overview 的组标题用 health_color 给数值上色：正向浅绿、负向浅红。
std::string vehicle_health_color( bool good )
{
    return good ? "<color_light_green>" : "<color_light_red>";
}

// 原版 display_stats 的整体状态用分档文字，不是百分比。
// 阈值与 veh_interact.cpp:3077-3097 一致；返回带颜色标记的译文。
std::string vehicle_status_text( int pct )
{
    if( pct < 5 ) {
        return string_format( "<color_light_green>%s</color>", _( "like new" ) );
    }
    if( pct < 33 ) {
        return string_format( "<color_yellow>%s</color>", _( "dented" ) );
    }
    if( pct < 66 ) {
        return string_format( "<color_magenta>%s</color>", _( "battered" ) );
    }
    if( pct < 100 ) {
        return string_format( "<color_red>%s</color>", _( "wrecked" ) );
    }
    return string_format( "<color_red>%s</color>", _( "beyond repair" ) );
}

// 中列概览某一行右侧的两段：main = 主体（燃料名/容量/乘员名），status = 状态
// （是否启用、百分比、升数、弹药数）。两段分开画：页面按全表最宽的状态串定一条竖线，
// 主体列的右缘跟着这条竖线走——对齐与内容无关，不靠格式串里的空格凑宽度
// （空格与数字在 CJK 字体里不等宽，94% 与 100% 就会错一格，批次 63 实测）。
struct veh_overview_cells {
    std::string main;
    std::string status;
};

veh_overview_cells vehicle_overview_detail( const vehicle &veh, const vehicle_part &p )
{
    if( p.is_engine() ) {
        // 引擎：燃料名 + 是否启用（电池驱动引擎显示电池）
        std::string fuel;
        if( !p.fuel_current().is_null() ) {
            fuel = item::nname( p.fuel_current() );
        } else if( p.is_battery() ) {
            fuel = _( "battery" );
        }
        return { fuel, p.enabled ? _( "Yes" ) : _( "No" ) };
    }
    if( p.is_battery() ) {
        const int cap = p.ammo_capacity( ammotype( "battery" ) );
        const int pct = cap > 0 ? static_cast<int>( p.ammo_remaining() * 100 / cap ) : 0;
        return { string_format( "%d", cap ), string_format( "%d%%", pct ) };
    }
    // 油箱与"非油箱的燃料仓"在原版是两条不同的显示分支（tank_details :1625-1658 与
    // no_tank_details :1659-1679），升数的算法都不一样：油箱读液体 items 的实际体积，
    // 燃料仓按 ammo_remaining() × 250ml ÷ stack_size 折算。泄漏时原版用 leak_marker
    // （<color_red>*</color>）把数字夹住，不是把感叹号画在别的列。
    if( p.is_tank() ) {
        if( p.ammo_current().is_null() ) {
            return { std::string(), p.is_leaking() ?
                     leak_marker + std::string( "      " ) + leak_marker : std::string() };
        }
        const item &tank_item = p.get_base().legacy_front();
        // 原版 tank_details（veh_interact.cpp:1635-1639）在燃料名后补 (frozen)/(rotten)，
        // msgid 自带前导空格；单数形式 nname(1) 与原版一致；升数 round_up 到 0.1。
        std::string specials;
        if( tank_item.has_own_flag( flag_FROZEN ) ) {
            specials += _( " (frozen)" );
        } else if( tank_item.rotten() ) {
            specials += _( " (rotten)" );
        }
        std::string amount = string_format( "%5.1fL",
                                            round_up( units::to_liter( tank_item.volume() ), 1 ) );
        if( p.is_leaking() ) {
            amount = leak_marker + amount + leak_marker;
        }
        return { item::nname( p.ammo_current(), 1 ) + specials, amount };
    }
    if( p.is_fuel_store() && !p.is_turret() && !p.is_battery() && !p.is_reactor() ) {
        if( p.ammo_current().is_null() ) {
            return { std::string(), p.is_leaking() ?
                     leak_marker + std::string( "      " ) + leak_marker : std::string() };
        }
        const itype *store_ammo = item::find_type( p.ammo_current() );
        const double vol_L = units::to_liter( p.ammo_remaining() * 250_ml /
                                              store_ammo->stack_size );
        std::string amount = string_format( "%5.1fL", round_up( vol_L, 1 ) );
        if( p.is_leaking() ) {
            amount = leak_marker + amount + leak_marker;
        }
        return { item::nname( p.ammo_current() ), amount };
    }
    if( p.is_turret() || p.is_reactor() ) {
        if( p.ammo_remaining() <= 0 ) {
            return { std::string(), std::string() };
        }
        return { item::nname( p.ammo_current() ), string_format( "%d", p.ammo_remaining() ) };
    }
    if( p.is_seat() ) {
        const npc *who = p.crew();
        return { who != nullptr ? who->get_name() : std::string(), std::string() };
    }
    ( void )veh;
    return { std::string(), std::string() };
}

const char *vehicle_group_label( const vehicle_part &p )
{
    if( p.is_engine() ) {
        return ui_txt( "Engines" );
    }
    if( p.is_battery() ) {
        return ui_txt( "Batteries" );
    }
    if( p.is_reactor() ) {
        return ui_txt( "Reactors" );
    }
    // 原版把"油箱"与"非油箱燃料仓"都归在 2_TANK 组（veh_interact.cpp:1662-1692），
    // 组头同为"存量"；分组的先后顺序与上面对电池/反应堆的判定保持一致。
    if( p.is_tank() || ( p.is_fuel_store() && !p.is_turret() && !p.is_battery() &&
                         !p.is_reactor() ) ) {
        return ui_txt( "Fuel tanks" );
    }
    if( p.is_turret() ) {
        return ui_txt( "Turrets" );
    }
    if( p.is_seat() ) {
        return ui_txt( "Seats" );
    }
    return ui_txt( "Other parts" );
}

// 中列概览列出的组（与下面 groups[] 同序同集合）。原版 calc_overview 不放"其他部件"，
// 页面同样不放：车架、装甲、车轮之类只在格层/部件层看。左栏点到这类件时，中列没有
// 对应的行，所以也不强行同步（用户 2026-12-09 定案）。安装态另有候选过滤，不在此列。
static bool vehicle_part_in_overview( const vehicle_part &p )
{
    const std::string g = vehicle_group_label( p );
    return g == ui_txt( "Engines" ) || g == ui_txt( "Fuel tanks" ) ||
           g == ui_txt( "Batteries" ) || g == ui_txt( "Reactors" ) ||
           g == ui_txt( "Turrets" ) || g == ui_txt( "Seats" );
}

// 把"左栏现在选了谁"转成中列的同步请求。概览态只对中列真的有的件滚过去；
// 任务态先登记，候选集算完再消费（不在候选里就丢弃，见 g_vehicle_task_sync）。
static void vehicle_request_mid_sync( vehicle_part *sel )
{
    if( sel == nullptr ) {
        return;
    }
    if( g_vehicle_mode == 0 ) {
        if( vehicle_part_in_overview( *sel ) ) {
            g_vehicle_kb_scroll = true;
        }
    } else if( g_vehicle_mode == 2 ) {
        g_vehicle_task_sync = sel;
    }
}

} // namespace

void ensure_vehicle_install_cache( vehicle &veh )
{
    if( g_vehicle_install_cache_valid ) {
        return;
    }
    g_vehicle_install_cache.clear();
    const inventory &craft_inv = get_avatar().crafting_inventory();
    const tripoint_bub_ms vehp = veh.pos_bub( get_map() ) +
                                 veh.coord_translate( -g_vehicle_c );
    const bool has_critter = get_creature_tracker().creature_at( vehp ) != nullptr;
    const bool hammerspace = get_avatar().has_trait( trait_id( "DEBUG_HS" ) );
    int engines = 0;
    for( const vpart_reference &vp : veh.get_avail_parts( "ENGINE" ) ) {
        if( vp.has_feature( "E_HIGHER_SKILL" ) ) {
            ++engines;
        }
    }
    for( const vpart_info &vpi : vehicles::parts::get_all() ) {
        if( vpi.has_flag( "NO_INSTALL_HIDDEN" ) || vpi.has_flag( VPFLAG_APPLIANCE ) ) {
            continue;
        }
        if( has_critter && vpi.has_flag( VPFLAG_OBSTACLE ) ) {
            continue;
        }
        const bool can_make = vpi.install_requirements().can_make_with_inventory(
                              craft_inv, is_crafting_component, 1, craft_flags::none, false );
        bool engine_reqs_met = true;
        if( vpi.has_flag( VPFLAG_ENGINE ) && vpi.has_flag( "E_HIGHER_SKILL" ) ) {
            engine_reqs_met = engines < 2;
        }
        const bool installable = hammerspace || ( can_make && engine_reqs_met );
        const bool mountable = installable &&
                               veh.can_mount( -g_vehicle_c, vpi ).success();
        g_vehicle_install_cache.push_back( { &vpi, installable, mountable } );
    }
    // 排序按"离装得上还有多远"：白（材料够、这一格也能装）→ 暗灰（缺材料/技能）
    // → 红（材料够但这一格装不上）。红色压到最下面，避免它夹在白行里被顺手点中
    // （用户 2026-12-08 反馈：调试模式下红行混在可装件中间）。
    const auto rank = []( const vehicle_install_entry &e ) {
        if( !e.installable ) {
            return 1;
        }
        return e.mountable ? 0 : 2;
    };
    std::sort( g_vehicle_install_cache.begin(), g_vehicle_install_cache.end(),
    [&rank]( const vehicle_install_entry &a, const vehicle_install_entry &b ) {
        const int ra = rank( a );
        const int rb = rank( b );
        if( ra != rb ) {
            return ra < rb;
        }
        return localized_compare( a.vpi->name(), b.vpi->name() );
    } );
    g_vehicle_install_cache_valid = true;
}

// 页内小铅笔按钮：用 draw list 画一支铅笔（笔杆 + 笔尖），不依赖字体是否覆盖
// ✎(U+270E)。命中区是一个小的 InvisibleButton，颜色跟随主题文本色。
static bool vehicle_pencil_button( const char *id, float size )
{
    const float h = size * 0.9f;
    ImGui::PushID( id );
    ImGui::InvisibleButton( "##pencil", ImVec2( h, h ) );
    const bool clicked = ImGui::IsItemClicked();
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImU32 ink = ImGui::GetColorU32( hovered ? ImGuiCol_Text : ImGuiCol_TextDisabled );
    // 45° 斜放的笔杆，笔尖在左下角。
    const ImVec2 tail( p0.x + h * 0.80f, p0.y + h * 0.18f );
    const ImVec2 neck( p0.x + h * 0.30f, p0.y + h * 0.68f );
    const float dx = tail.x - neck.x;
    const float dy = tail.y - neck.y;
    const float len = std::max( 1.0f, std::sqrt( dx * dx + dy * dy ) );
    const float nx = -dy / len * h * 0.10f;
    const float ny = dx / len * h * 0.10f;
    const ImVec2 neck_a( neck.x + nx, neck.y + ny );
    const ImVec2 neck_b( neck.x - nx, neck.y - ny );
    const ImVec2 tail_a( tail.x + nx, tail.y + ny );
    const ImVec2 tail_b( tail.x - nx, tail.y - ny );
    const ImVec2 tip( neck.x - dx / len * h * 0.22f, neck.y - dy / len * h * 0.22f );
    dl->AddQuadFilled( neck_a, tail_a, tail_b, neck_b, ink );
    dl->AddTriangleFilled( tip, neck_a, neck_b, ink );
    ImGui::PopID();
    return clicked;
}

// 原版 veh_interact::cant_do（veh_interact.cpp:863-998）那层前置门槛，页面照抄同一套判定：
//  · 载具在动（|velocity| > 100 或玩家正在驾驶）→ 除"乘员"外全部拒绝（原版 'w' 提前 return）；
//  · 安装/修理/修复/拆除 还要士气 >= 可制作、看得清（fine_detail_vision_mod() <= 4）；
//  · 抽取要软管（原版 's' 的 LACK_TOOLS）。
// 文案一律取原版 do_* 分支里的那句 msgid，不另造。blocked 为真时按钮置灰并把 msg 当提示；
// msg 为空 = 原版也是静默拒绝（乘员/变形），那就只置灰不给字。
struct veh_gate {
    bool blocked = false;
    std::string msg;
};

veh_gate vehicle_task_gate( veh_task task )
{
    veh_gate g;
    vehicle *veh = g_vehicle;
    if( veh == nullptr ) {
        return g;
    }
    avatar &you = get_avatar();
    const bool craft = task == veh_task::install || task == veh_task::remove ||
                       task == veh_task::repair || task == veh_task::mend;
    const bool moving = std::abs( veh->velocity ) > 100 || you.controlling_vehicle;
    // 乘员与变形原版都不查 cant_do（CHANGE_SHAPE 在 do_main_loop:783 直接 sel_cmd='p'），
    // 这里也不挡——变形是改部件形状，与"车在动"无关。
    if( moving && task != veh_task::crew && task != veh_task::shape ) {
        g.blocked = true;
        switch( task ) {
            case veh_task::install: g.msg = _( "You can't install parts while driving." ); break;
            case veh_task::repair:  g.msg = _( "You can't repair stuff while driving." ); break;
            case veh_task::mend:    g.msg = _( "You can't mend stuff while driving." ); break;
            case veh_task::refill:  g.msg = _( "You can't refill a moving vehicle." ); break;
            case veh_task::remove:  g.msg = _( "Better not remove something while driving." ); break;
            case veh_task::siphon:  g.msg = _( "You can't siphon from a moving vehicle." ); break;
            case veh_task::unload:  g.msg = _( "You can't unload from a moving vehicle." ); break;
            default: break;
        }
        return g;
    }
    if( craft && !you.has_morale_to_craft() ) {
        g.blocked = true;
        g.msg = task == veh_task::repair ? _( "Your morale is too low to repair…" ) :
                task == veh_task::mend ? _( "Your morale is too low to mend…" ) :
                _( "Your morale is too low to construct…" );
        return g;
    }
    if( craft && you.fine_detail_vision_mod() > 4 ) {
        g.blocked = true;
        g.msg = _( "It's too dark to see what you are doing…" );
        return g;
    }
    static const quality_id qual_hose( "HOSE" );
    if( task == veh_task::siphon &&
        !you.crafting_inventory( false ).has_quality( qual_hose ) ) {
        g.blocked = true;
        g.msg = _( "You need a <color_red>hose</color> to siphon liquid fuel." );
    }
    return g;
}

// 置灰按钮上的悬停提示：BeginDisabled 之后 IsItemHovered 默认不算数，要 AllowWhenDisabled。
void veh_gate_tooltip( const veh_gate &g )
{
    if( g.blocked && !g.msg.empty() &&
        ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) ) {
        ImGui::SetTooltip( "%s", remove_color_tags( g.msg ).c_str() );
    }
}

// 收集确认前的额外询问（偷窃 / 失去飞行能力）。没有要问的就返回 active=false。
// 询问句一律用原版 query_yn 的 msgid（veh_interact.cpp:1282、1408、2055 与
// vehicle.cpp:5081），不另造句子。
veh_confirm_warn vehicle_confirm_warnings( veh_task task, vehicle_part *part,
                                           const vpart_info *vpi )
{
    veh_confirm_warn w;
    w.task = task;
    w.vpi = vpi;
    vehicle *veh = g_vehicle;
    if( veh == nullptr ) {
        return w;
    }
    w.part_idx = part != nullptr ? static_cast<int>( veh->index_of_part( part ) ) : -1;
    avatar &you = get_avatar();
    if( !veh->handle_potential_theft( you, true, false ) ) {
        w.theft = true;
        w.text += colorize( string_format(
                               _( "This vehicle belongs to: %s, there may be consequences if you are observed interacting with it, continue?" ),
                               _( veh->get_owner_name() ) ), c_light_red ) + "\n";
    }
    if( task == veh_task::install && vpi != nullptr ) {
        w.flyable = veh->would_install_prevent_flyable( *vpi, you );
        if( w.flyable ) {
            w.text += colorize( _( "Installing this part will mean that this vehicle is no longer "
                                   "flightworthy.  Continue?" ), c_light_red ) + "\n";
        }
        // 折叠能力：原版 do_install 在 is_foldable() && !folded_volume 时再问一句
        // （veh_interact.cpp:1290-1294）。msgid 里是两个空格，照抄以便命中词库。
        if( veh->is_foldable() && !vpi->folded_volume ) {
            w.unfoldable = true;
            w.text += colorize( _( "Installing this part will make the vehicle unfoldable.  Continue?" ),
                                c_light_red ) + "\n";
        }
    } else if( task == veh_task::remove && part != nullptr ) {
        w.flyable = veh->would_removal_prevent_flyable( *part, you );
        if( w.flyable ) {
            w.text += colorize( _( "Removing this part will mean that this vehicle is no longer "
                                   "flightworthy.  Continue?" ), c_light_red ) + "\n";
        }
    } else if( task == veh_task::repair && part != nullptr ) {
        // 修理的"会不可飞"来自 do_repair 的 build_repair_msg（与需求文本同源）。
        w.flyable = g_vehicle_repair_check_valid && g_vehicle_repair_check_part == part &&
                    g_vehicle_repair_check.would_prevent_flying;
        if( w.flyable ) {
            w.text += colorize( _( "Repairing this part will mean that this vehicle is no longer "
                                   "flightworthy.  Continue?" ), c_light_red ) + "\n";
        }
    }
    w.active = w.theft || w.flyable || w.unfoldable;
    return w;
}

// 用户点了"继续"之后、派发之前补做原版的副作用。
void vehicle_confirm_side_effects( const veh_confirm_warn &w )
{
    vehicle *veh = g_vehicle;
    if( veh == nullptr ) {
        return;
    }
    if( w.theft ) {
        // prompt=false：询问已在页内完成，这里只补登记（set_old_owner、目击者反应）。
        veh->handle_potential_theft( get_avatar(), false, false );
    }
    if( w.flyable ) {
        veh->set_flyable( false );
    }
}

// 左栏选中的件要把中列/右列一起带走（用户 2026-12-09）：概览态让中列滚到该件并高亮，
// 任务态把"想选谁"交给中列（候选集算完再决定是否切换，见 g_vehicle_task_sync），
// 安装态不动——那边的列表按当前格过滤，换选中件没有意义。
static void vehicle_sync_left_selection( vehicle_part *sel )
{
    if( sel == nullptr ) {
        return;
    }
    g_vehicle_sel = sel;
    g_vehicle_part_focused = true;
    vehicle_request_mid_sync( sel );
}

void draw_vehicle_page()
{
    vehicle *veh = g_vehicle;
    if( veh == nullptr ) {
        ImGui::TextDisabled( "%s", ui_txt( "No vehicle selected." ) );
        return;
    }
    // P0 reads the public part range every frame.  The model extraction in
    // docs/59 §5.1 will replace this once the shell shape is accepted.
    std::vector<vehicle_part *> all;
    for( const vpart_reference &vpr : veh->get_all_parts() ) {
        vehicle_part &p = vpr.part();
        // 原版概览跳过 !is_available()（= 破损 或 carried，vehicle_part.cpp:222-225,
        // veh_interact.cpp:1592）。破损件我们**有意保留**：页面的拆除/修理视角要能点到
        // 它；被驮在货架上的载具则照原版整个不显示，否则等于允许拆别人车架上的车。
        if( p.removed || p.has_flag( vp_flag::carried_flag ) ) {
            continue;
        }
        all.push_back( &p );
    }
    if( g_vehicle_sel != nullptr &&
        std::find( all.begin(), all.end(), g_vehicle_sel ) == all.end() ) {
        g_vehicle_sel = nullptr;
    }
    // `g_vehicle_c` is the same cursor vector `dd` that veh_interact stores; the
// part mount under the cursor is `-dd` (veh_interact.cpp:918, :869).
// Names from vehicle data can carry legacy color tags; ImGui draws them
// literally. Strip them once at this page boundary.
const auto clean = []( const std::string &s ) {
    return remove_color_tags( s );
};
// 长文本（描述、需求行）走页内已有的精确折行 draw_markup_wrapped（按像素量宽，
// 贴右边界断；cataimgui::draw_colored_text 自带折行会把中文行宽算大，长文不折行）。
// The can_mount() reason is the only line that has to stay red: the rest of
// the requirement text uses the same nested color tags as before.
const auto draw_vehicle_check = [&]( const std::string &msg,
                                     const std::string &reason, float width ) {
    std::istringstream iss( msg );
    std::string line;
    while( std::getline( iss, line ) ) {
        if( !reason.empty() && line.find( reason ) != std::string::npos ) {
            ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 0.95f, 0.45f, 0.40f, 1.0f ) );
            ImGui::TextWrapped( "%s", clean( line ).c_str() );
            ImGui::PopStyleColor();
        } else {
            draw_markup_wrapped( line, width );
        }
    }
};
// Vehicles names/descriptions use the game's own markup.  ImGui's Selectable
// would print the tags literally, while stripping them loses coloured upgrade
// markers; draw the row with the shared markup renderer instead.
const auto try_install = [&]( const vpart_info &vpi ) {
    g_vehicle_error.clear();
    if( veh->velocity != 0 ) {
        g_vehicle_error = _( "You can't install parts while driving." );
        return;
    }
    const veh_interact::install_check_result check =
        veh_interact::check_install( get_map(), *veh, g_vehicle_c, vpi );
    if( !check.ok ) {
        g_vehicle_error = clean( check.msg );
        if( !check.reason.empty() ) {
            g_vehicle_error += "\n" + clean( check.reason );
        }
        return;
    }
    player_activity act = veh_interact::install_activity( get_map(), *veh,
                          g_vehicle_c, vpi );
    if( !act ) {
        g_vehicle_error = ui_txt( "The installation activity could not be started." );
        return;
    }
    get_avatar().assign_activity( act );
    get_avatar().set_moves( 0 );
    g_vehicle_leave = true;
};
const auto colored_row = []( const std::string &markup, bool selected, bool dim,
                             int id, bool red = false ) -> bool {
    ImGui::PushID( id );
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float height = ImGui::GetTextLineHeightWithSpacing();
    const float width = std::max( 1.0f, ImGui::GetContentRegionAvail().x );
    ImGui::InvisibleButton( "##veh_row", ImVec2( width, height ) );
    const bool clicked = ImGui::IsItemClicked();
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    if( selected ) {
        dl->AddRectFilled( pos, ImVec2( pos.x + width, pos.y + height ),
                           ImGui::GetColorU32( ImGuiCol_Header ) );
    } else if( hovered ) {
        dl->AddRectFilled( pos, ImVec2( pos.x + width, pos.y + height ),
                           ImGui::GetColorU32( ImGuiCol_HeaderHovered ) );
    }
    const ImVec2 after = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos( pos );
    ImGui::PushClipRect( pos, ImVec2( pos.x + width, pos.y + height ), true );
    if( red || dim ) {
        ImGui::PushStyleColor( ImGuiCol_Text, red ?
                               ImVec4( 0.95f, 0.45f, 0.40f, 1.0f ) :
                               ImGui::GetStyleColorVec4( ImGuiCol_TextDisabled ) );
    }
    cataimgui::draw_colored_text( markup, 0.0f );
    if( red || dim ) {
        ImGui::PopStyleColor();
    }
    ImGui::PopClipRect();
    ImGui::SetCursorScreenPos( after );
    ImGui::PopID();
    return clicked;
};
const float fs = ImGui::GetFontSize();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float gap = fs * 0.6f;
    // 部件行：耐久前缀单独占一个固定宽度的槽，名称从槽后开始；左/右可带原版的分类括号
    // （装甲 () · 结构件/车架 [] · 其它 --），右侧可挂详情。
    // 为什么不能直接拼成一行：name() 的前缀是"2 格指示符 + 降级符号(特殊字形, 1 格) + 空格"，
    // 降级符号在字体里缺字时宽度塌成 0，于是 ++ 行与 || 行名称左缘差一整格（用户实测）。
    // 量出一个统一的前缀槽宽（取各档指示符与降级符号的实测宽度），各行名称才能对齐。
    const float mark_slot_w = std::max( { ImGui::CalcTextSize( "++" ).x,
                                          ImGui::CalcTextSize( "||" ).x,
                                          ImGui::CalcTextSize( "|\\" ).x,
                                          ImGui::CalcTextSize( "|." ).x,
                                          ImGui::CalcTextSize( "\\." ).x,
                                          ImGui::CalcTextSize( "XX" ).x } )
                              + ImGui::CalcTextSize( "\u2588" ).x + fs * 0.35f;
    const auto veh_part_row = [fs, mark_slot_w]( const std::string &prefix, const std::string &name,
                              const char *left_sym, const char *right_sym,
                              const std::string &detail, ImU32 detail_color,
                              const std::string &status, ImU32 status_color, float status_w,
                              bool selected, bool dim, bool red, ImU32 name_color, int id ) -> bool {
        ImGui::PushID( id );
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float height = ImGui::GetTextLineHeightWithSpacing();
        const float width = std::max( 1.0f, ImGui::GetContentRegionAvail().x );
        ImGui::InvisibleButton( "##veh_part_row", ImVec2( width, height ) );
        const bool clicked = ImGui::IsItemClicked();
        const bool hovered = ImGui::IsItemHovered();
        ImDrawList *dl = ImGui::GetWindowDrawList();
        if( selected ) {
            dl->AddRectFilled( pos, ImVec2( pos.x + width, pos.y + height ),
                               ImGui::GetColorU32( ImGuiCol_Header ) );
        } else if( hovered ) {
            dl->AddRectFilled( pos, ImVec2( pos.x + width, pos.y + height ),
                               ImGui::GetColorU32( ImGuiCol_HeaderHovered ) );
        }
        ImGui::PushClipRect( pos, ImVec2( pos.x + width, pos.y + height ), true );
        const float text_y = pos.y + ( height - fs ) * 0.5f;
        // 右侧两列：状态列右贴栏边；主体列右缘 = 状态列左缘 - 间距。状态列宽度由调用方
        // 按"全表最宽的状态串"给出，所以每一行的主体列都落在同一条竖线上，与内容无关。
        const float right_edge = pos.x + width - fs * 0.2f;
        float main_right = right_edge;
        if( !status.empty() ) {
            const float sw = ImGui::CalcTextSize( remove_color_tags( status ).c_str() ).x;
            ImGui::SetCursorScreenPos( ImVec2( right_edge - sw, text_y ) );
            ImGui::PushStyleColor( ImGuiCol_Text, status_color );
            cataimgui::draw_colored_text( status, 0.0f );
            ImGui::PopStyleColor();
            main_right = right_edge - status_w - fs * 0.6f;
        }
        float detail_x = main_right;
        if( !detail.empty() ) {
            const float dw = ImGui::CalcTextSize( remove_color_tags( detail ).c_str() ).x;
            detail_x = main_right - dw;
            ImGui::SetCursorScreenPos( ImVec2( detail_x, text_y ) );
            ImGui::PushStyleColor( ImGuiCol_Text, detail_color );
            cataimgui::draw_colored_text( detail, 0.0f );
            ImGui::PopStyleColor();
        }
        float x = pos.x;
        nc_color sym_col = c_light_gray;   // imvec4_from_color 取的是非 const 引用
        const auto sym_style = [&]() {
            ImGui::PushStyleColor( ImGuiCol_Text, ImGui::ColorConvertFloat4ToU32(
                                       cataimgui::imvec4_from_color( sym_col ) ) );
        };
        if( left_sym != nullptr && left_sym[0] != '\0' ) {
            ImGui::SetCursorScreenPos( ImVec2( x, text_y ) );
            sym_style();
            cataimgui::draw_colored_text( left_sym, 0.0f );
            ImGui::PopStyleColor();
            x += std::max( ImGui::CalcTextSize( left_sym ).x, fs * 0.7f );
        }
        if( !remove_color_tags( prefix ).empty() ) {
            ImGui::SetCursorScreenPos( ImVec2( x, text_y ) );
            cataimgui::draw_colored_text( prefix, 0.0f );
        }
        x += mark_slot_w;
        if( !detail.empty() ) {
            ImGui::PushClipRect( ImVec2( pos.x, pos.y ),
                                 ImVec2( detail_x - fs * 0.3f, pos.y + height ), true );
        }
        // 名称色三种来源：red（错误）/dim（不可用）/name_color（调用方指定，例如
        // 格层按原版给"完好浅绿、破损深灰"）。三者只会生效一个，push 几次就 pop 几次。
        const bool name_tinted = !red && !dim && name_color != 0;
        if( red || dim || name_tinted ) {
            ImGui::PushStyleColor( ImGuiCol_Text, red ?
                                   ImVec4( 0.95f, 0.45f, 0.40f, 1.0f ) :
                                   dim ? ImGui::GetStyleColorVec4( ImGuiCol_TextDisabled ) :
                                   ImGui::ColorConvertU32ToFloat4( name_color ) );
        }
        ImGui::SetCursorScreenPos( ImVec2( x, text_y ) );
        cataimgui::draw_colored_text( name, 0.0f );
        if( right_sym != nullptr && right_sym[0] != '\0' ) {
            const float nw = ImGui::CalcTextSize( remove_color_tags( name ).c_str() ).x;
            ImGui::SetCursorScreenPos( ImVec2( x + nw, text_y ) );
            // 名称的压色只有压过时才能弹，不能无条件弹——否则 PopStyleColor 多弹一次
            // 就撞 imgui.cpp 的 "Calling PopStyleColor() too many times!"（批次 63 实测）。
            if( red || dim || name_tinted ) {
                ImGui::PopStyleColor();
            }
            sym_style();
            cataimgui::draw_colored_text( right_sym, 0.0f );
            ImGui::PopStyleColor();
        } else if( red || dim || name_tinted ) {
            ImGui::PopStyleColor();
        }
        if( !detail.empty() ) {
            ImGui::PopClipRect();
        }
        ImGui::PopClipRect();
        ImGui::SetCursorScreenPos( ImVec2( pos.x, pos.y + height ) );
        ImGui::PopID();
        return clicked;
    };
    // 部件描述比标题暗一档、字号小 1px，好把"标题 + 描述"成组分开（用户 2026-12-09：
    // "多描述的页面比较直观、不容易乱"；又说浅灰太暗、字号要小 1px 或 1 号）。
    // 字号用"当前字号减 1px"再折回缩放系数，而不是写死 0.9：这样不管页面内容缩放多少、
    // 在哪个子窗口里，都只比周围小一点。SetWindowFontScale 只对当前窗口生效，End() 也
    // 不会替你复位，必须手工恢复（docs/24 §2 有记）。
    const auto draw_veh_desc = []( const std::string &text, float width ) {
        const float cur_px = ImGui::GetFontSize();
        const float base_px = ImGui::GetFont()->FontSize;
        ImGui::SetWindowFontScale( std::max( 6.0f, cur_px - 1.0f ) / base_px );
        // 亮度取 85% 白（用户定）：比正文 c_white 暗一档，比原版的浅灰描述亮，深底上仍好读。
        ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 0.85f, 0.85f, 0.85f, 1.0f ) );
        draw_markup_wrapped( text, width );
        ImGui::PopStyleColor();
        ImGui::SetWindowFontScale( cur_px / base_px );
    };
    // 两段式确认的警告条：正文是原版 query_yn 的问句，按钮用原版的是/否（query_yn
    // 在游戏里也是 Yes/No 两个选项，这里沿用同一套词）。
    const auto draw_confirm_warn = [&]( const std::function<void()> &on_continue ) {
        draw_markup_wrapped( g_vehicle_confirm_warn.text, ImGui::GetContentRegionAvail().x );
        const float half = ( ImGui::GetContentRegionAvail().x - fs * 0.5f ) * 0.5f;
        if( ImGui::Button( ( std::string( _( "Yes" ) ) + "##veh_warn_yes" ).c_str(),
                           ImVec2( half, 0.0f ) ) ) {
            vehicle_confirm_side_effects( g_vehicle_confirm_warn );
            g_vehicle_confirm_warn.active = false;
            on_continue();
            return;
        }
        ImGui::SameLine();
        if( ImGui::Button( ( std::string( _( "No" ) ) + "##veh_warn_no" ).c_str(),
                           ImVec2( half, 0.0f ) ) ) {
            g_vehicle_confirm_warn.active = false;
        }
    };
    // 底栏：左侧三列资料（各 6 行），右侧单列 6 个全局按钮。按钮单列后排得比
    // 原来两列高一倍，底栏高度按按钮那一列算：6 × (字高 + 压过的内边距 + 行距)
    // ≈ 9.2fs，加 child 上下内边距约 10.2fs，留一点余量到 10.6fs。
    const float bottom_h = fs * 10.6f;
    const float body_h = std::max( fs * 10.0f,
                                   avail.y - bottom_h - fs * 0.4f );
    // 动作可用性：每帧扫一遍部件（几百个，可忽略），供右列格子按钮与底栏全局按钮置灰。
    // 原版对这些动作也是"灰掉而不是隐藏"。
    bool has_fault = false;
    bool has_refillable = false;
    bool has_siphonable = false;
    bool has_seat = false;
    bool has_unload = false;
    for( vehicle_part *p : all ) {
        if( !p->faults().empty() ) {
            has_fault = true;
        }
        if( p->can_reload() ) {
            has_refillable = true;
        }
        if( p->is_tank() && p->contains_liquid() ) {
            has_siphonable = true;
        }
        if( p->is_seat() ) {
            has_seat = true;
        }
        // （"清空"的可用性不在此循环里判：原版 cant_do('d') 只认 fuels_left() 的固体燃料，
        // 见下方独立循环；液体燃料归抽取，不归清空。）
    }
    // veh_interact.cpp:86 的 fuel_type_battery 是那个 TU 的文件内 static，页面自己留一份。
    static const itype_id fuel_id_battery( "battery" );
    for( const auto &fuel : veh->fuels_left() ) {
        if( fuel.first != fuel_id_battery &&
            item::find_type( fuel.first )->phase == phase_id::SOLID ) {
            has_unload = true;
            break;
        }
    }
    // 原版 cant_do('w')：没有盟友直接 INVALID_TARGET（veh_interact.cpp:950-952），
    // 有盟友再要求至少一个座位。
    const bool can_crew = has_seat && !g->allies().empty() &&
                          veh->handle_potential_theft( get_avatar(), true, false );
    const bool sel_repairable = g_vehicle_sel != nullptr &&
                                ( g_vehicle_sel->is_repairable() || g_vehicle_sel->is_broken() );
    // 拆除按钮的门槛是"当前格有部件"——和原版 cant_do('o') 的 valid_target 一致；
    // 具体哪件能拆、差什么，进拆除视角后由右列需求文本逐条说明。
    const bool tile_has_part = !veh->parts_at_relative( g_vehicle_mount, true ).empty();
    // 动作按钮移到左列后，左列要够宽放下两列按钮；三列按 32/30/38 分配，比原先更平均。
    const float left_w = std::max( fs * 18.0f, avail.x * 0.29f );
    const float mid_w = std::max( fs * 17.0f, avail.x * 0.35f );
    const float right_w = std::max( fs * 14.0f, avail.x - left_w - mid_w - gap * 2.0f );

    const bool focus_left = g_vehicle_focus == 0;
    if( focus_left ) {
        ImGui::PushStyleColor( ImGuiCol_Border, ImVec4( 0.35f, 0.62f, 0.42f, 1.0f ) );
    }
    // 三列都常驻滚动条槽：内容多少决定是否出现滚动条时，槽宽变化会把内容整块左右挪。
    ImGui::BeginChild( "##veh_left", ImVec2( left_w, body_h ), true,
                       ImGuiWindowFlags_AlwaysVerticalScrollbar );
    // 载具名 + 铅笔：重命名只在点铅笔后就地展开，不再常驻输入框。
    // 名字与所有者后缀照原版 display_name（veh_interact.cpp:2810-2814）：整串一起上色，
    // 自己的车（含无主、可拿）浅绿、别人的车浅红，后跟"(所有者)"——偷窃相关的一切都从这里
    // 先给信号。原版是 string_format( "%s (%s)" ) 后整串压一种颜色，后缀不是灰的。
    {
        nc_color owner_col = veh->is_owned_by( get_avatar(), true ) ? c_light_green : c_light_red;
        const ImU32 owner_u32 = ImGui::ColorConvertFloat4ToU32(
                                    cataimgui::imvec4_from_color( owner_col ) );
        ImGui::PushStyleColor( ImGuiCol_Text, owner_u32 );
        ImGui::TextUnformatted( veh->name.c_str() );
        ImGui::SameLine( 0.0f, fs * 0.25f );
        ImGui::Text( "(%s)", veh->get_owner_name().c_str() );
        ImGui::PopStyleColor();
        ImGui::SameLine();
    }
    if( vehicle_pencil_button( "##veh_name_pencil", fs ) ) {
        g_vehicle_rename_editing = true;
        g_vehicle_rename_focus = true;
        std::snprintf( g_vehicle_rename_buf, sizeof( g_vehicle_rename_buf ),
                       "%s", veh->name.c_str() );
    }
    if( g_vehicle_rename_editing ) {
        if( g_vehicle_rename_focus ) {
            ImGui::SetKeyboardFocusHere();
            g_vehicle_rename_focus = false;
        }
        ImGui::SetNextItemWidth( -1.0f );
        const bool entered = ImGui::InputText( "##veh_name_edit", g_vehicle_rename_buf,
                                              IM_ARRAYSIZE( g_vehicle_rename_buf ),
                                              ImGuiInputTextFlags_EnterReturnsTrue );
        if( ImGui::IsKeyPressed( ImGuiKey_Escape ) ) {
            g_vehicle_rename_editing = false;
        } else if( entered || ImGui::IsItemDeactivated() ) {
            if( g_vehicle_rename_buf[0] != 0 ) {
                veh->name = g_vehicle_rename_buf;
                if( veh->tracking_on ) {
                    overmap_buffer.remove_vehicle( veh );
                    overmap_buffer.add_vehicle( veh );
                }
            }
            g_vehicle_rename_editing = false;
        }
    }
    // 表/里层由"玩家是否在车内"决定，与原版 display_veh 取显示部件的口径一致；
    // 这个差别直接体现在网格上（车外看得见太阳能板/炮塔，车内看不见），不再单列一行说明，
    // 部件总数在底栏已有，此处也不再重复。
    ImGui::Separator();

    // 载具空间里 mount 的 +x 是车头（coord_translate 沿 face.dir 前进），所以页面按
    // "车头朝上"显示：(x,y) → (y,-x)，与原版 display_veh 的 rotate(3) 同一口径。
    // 坐标本来就在载具空间里，因此视角朝向自动跟着游戏中的车头方向走。
    const auto to_disp = []( const point_rel_ms &m ) {
        return point( m.y(), -m.x() );
    };
    // 结构件列表：被驮载（挂在货架上）的载具与原版一样不列出，其结构格也不画。
    std::vector<int> structure;
    for( const int idx : veh->all_parts_at_location( "structure" ) ) {
        if( !veh->part( idx ).has_flag( vp_flag::carried_flag ) ) {
            structure.push_back( idx );
        }
    }
    ImDrawList *dl = ImGui::GetWindowDrawList();
    if( !structure.empty() ) {
        point dmin( 0, 0 );
        point dmax( 0, 0 );
        for( size_t i = 0; i < structure.size(); ++i ) {
            const point d = to_disp( veh->part( structure[i] ).mount );
            if( i == 0 ) {
                dmin = d;
                dmax = d;
                continue;
            }
            dmin.x = std::min( dmin.x, d.x );
            dmin.y = std::min( dmin.y, d.y );
            dmax.x = std::max( dmax.x, d.x );
            dmax.y = std::max( dmax.y, d.y );
        }
        // 固定格宽 + 铺满整块区域：车体四周留出空白格，和原版 w_disp 一样。载具是往外
        // 扩建的，空白格就是"把部件装到现有车体之外"时可点的目标格。
        const float area_w = ImGui::GetContentRegionAvail().x;
        const float area_h = body_h * 0.46f;
        const int need_cols = dmax.x - dmin.x + 3;
        const int need_rows = dmax.y - dmin.y + 3;
        float cell = fs * 1.55f;
        cell = std::min( cell, std::min( area_w / need_cols, area_h / need_rows ) );
        cell = std::max( 5.0f, cell );
        const int cols = std::max( need_cols, static_cast<int>( area_w / cell ) );
        const int rows = std::max( need_rows, static_cast<int>( area_h / cell ) );
        const int col0 = ( dmin.x + dmax.x ) / 2 - cols / 2;
        const int row0 = ( dmin.y + dmax.y ) / 2 - rows / 2;
        const float grid_w = cell * cols;
        const ImVec2 grid_origin(
            ImGui::GetCursorScreenPos().x + std::max( 0.0f, ( area_w - grid_w ) * 0.5f ),
            ImGui::GetCursorScreenPos().y );
        ImGui::SetCursorScreenPos( grid_origin );
        ImGui::InvisibleButton( "##veh_grid", ImVec2( grid_w, cell * rows ) );
        const ImVec2 grid_min = ImGui::GetItemRectMin();
        const bool grid_hovered = ImGui::IsItemHovered();
        const bool grid_clicked = ImGui::IsItemClicked();
        int hover_col = -1;
        int hover_row = -1;
        if( grid_hovered ) {
            hover_col = static_cast<int>( ( ImGui::GetIO().MousePos.x - grid_min.x ) / cell );
            hover_row = static_cast<int>( ( ImGui::GetIO().MousePos.y - grid_min.y ) / cell );
            if( hover_col < 0 || hover_col >= cols || hover_row < 0 || hover_row >= rows ) {
                hover_col = -1;
                hover_row = -1;
            }
        }
        // 显示坐标反算回 mount：display (dx,dy) → mount (-dy,dx)。
        const auto to_mount = []( const int dx, const int dy ) {
            return point_rel_ms( -dy, dx );
        };
        const point_rel_ms hover_mount = hover_col < 0 ? point_rel_ms::zero :
                                         to_mount( col0 + hover_col, row0 + hover_row );
        // 该格真正要显示的部件索引，-1 就是空格。
        // 必须用 part_displayed_at：它内部走 parts_at_relative(dp)，dp 是 mount 语义，
        // 与 get_display_of_tile 完全同源。不能用 part_at —— 它比的是 precalc[0]
        // （随车体朝向旋转过的坐标），车体一转向就永远匹配不上，守卫失效会让
        // get_display_of_tile 对空格 debugmsg，弹出 DEBUG 屏打断 ImGui 帧，
        // 连带 BeginChild/EndChild、PushStyleColor 失衡而崩溃。
        const auto displayed_idx = [&]( const point_rel_ms &m ) {
            return veh->part_displayed_at( m, false, true, true );
        };
        vehicle_part *hover_part = nullptr;
        if( hover_col >= 0 ) {
            const int hover_idx = displayed_idx( hover_mount );
            if( hover_idx >= 0 ) {
                hover_part = &veh->part( hover_idx );
            }
        }
        // 坐标已经在载具空间里，符号必须取"北向"版本（rotate=false）、精灵取 rotation 0，
        // 否则朝向会被旋转两次。roof=true 仍按玩家在不在车内决定表里层。
        const bool tiles_ready = tilecontext && tilecontext->is_valid();
        // 贴图绘制：把一个 tileset 贴图按源矩形铺满目标矩形。货物高亮也要用同一条路径。
        const auto blit_tex = [&]( const texture * tex, const ImVec2 &a, const ImVec2 &b ) {
            if( tex == nullptr || tex->get_sdl_texture() == nullptr ) {
                return false;
            }
            int tw = 0;
            int th = 0;
            if( SDL_QueryTexture( tex->get_sdl_texture(), nullptr, nullptr, &tw, &th ) != 0 ||
                tw <= 0 || th <= 0 ) {
                return false;
            }
            const SDL_Rect sr = tex->get_src_rect();
            if( sr.w <= 0 || sr.h <= 0 ) {
                return false;
            }
            dl->AddImage( reinterpret_cast<ImTextureID>( tex->get_sdl_texture() ), a, b,
                          ImVec2( static_cast<float>( sr.x ) / tw,
                                  static_cast<float>( sr.y ) / th ),
                          ImVec2( static_cast<float>( sr.x + sr.w ) / tw,
                                  static_cast<float>( sr.y + sr.h ) / th ) );
            return true;
        };
        for( int row = 0; row < rows; ++row ) {
            for( int col = 0; col < cols; ++col ) {
                const point_rel_ms mount = to_mount( col0 + col, row0 + row );
                const ImVec2 a( grid_min.x + col * cell, grid_min.y + row * cell );
                const ImVec2 b( a.x + cell, a.y + cell );
                dl->AddRectFilled( a, b, IM_COL32( 24, 24, 24, 255 ) );
                // 空格（或该格没有可显示部件）直接跳过 get_display_of_tile（它会 debugmsg）。
                const int disp = displayed_idx( mount );
                const vpart_display vd = ( disp >= 0 ) ?
                                         veh->get_display_of_tile( mount, false, false, true, true ) :
                                         vpart_display();
                bool drawn = false;
                if( !vd.id.is_null() && tiles_ready ) {
                    // 原版地图按 subtile 选子图（cata_tiles.cpp:4065）：开门 → open_、
                    // 破损 → broken，否则 center。左栏原来恒取 center，所以地图上已经
                    // 破成黑窟窿的部件，页里还是完好贴图（用户 2026-12-09 指出）。
                    const int subtile = vd.is_open ? open_ : ( vd.is_broken ? broken : 0 );
                    const texture *tex = tilecontext->get_vpart_tile( vd.get_tileset_id(), 0,
                                          subtile );
                    drawn = blit_tex( tex, a, b );
                }
                // 有货的格再叠一层货物高亮（原版 draw_item_highlight，cata_tiles.cpp:4081-4082；
                // 高亮贴图 id 是基础 tileset 的 "highlight_item"）。原版只在部件贴图画成功后叠，
                // 这里也要求 drawn，与符号回退保持互斥。get_vpart_tile 先做精确 id 查表，
                // 因此借它取非 vpart 的条目；类别参数只影响后续回退，不会误查。
                if( drawn && vd.has_cargo && tiles_ready ) {
                    blit_tex( tilecontext->get_vpart_tile( "highlight_item", 0, 0 ), a, b );
                }
                if( !drawn && !vd.id.is_null() ) {
                    const std::string sym = utf32_to_utf8( static_cast<uint32_t>( vd.symbol ) );
                    if( !sym.empty() ) {
                        nc_color sym_color = vd.color;
                        const ImU32 ink = ImGui::ColorConvertFloat4ToU32(
                                              cataimgui::imvec4_from_color( sym_color ) );
                        const float sym_fs = std::max( 7.0f, cell * 0.72f );
                        const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(
                                              sym_fs, FLT_MAX, 0.0f, sym.c_str() );
                        dl->AddText( ImGui::GetFont(), sym_fs,
                                     ImVec2( a.x + ( cell - ts.x ) * 0.5f,
                                             a.y + ( cell - ts.y ) * 0.5f ),
                                     ink, sym.c_str() );
                    }
                }
                if( g_vehicle_sel != nullptr && g_vehicle_sel->mount == mount ) {
                    dl->AddRect( a, b, IM_COL32( 235, 235, 235, 215 ), 0.0f, 0, 1.5f );
                } else if( g_vehicle_mount == mount ) {
                    dl->AddRect( a, b, IM_COL32( 120, 200, 150, 200 ), 0.0f, 0, 1.0f );
                }
                if( col == hover_col && row == hover_row ) {
                    dl->AddRect( a, b, IM_COL32( 255, 255, 255, 130 ), 0.0f, 0, 1.0f );
                }
            }
        }
        if( hover_part != nullptr ) {
            ImGui::SetTooltip( "%s", clean( hover_part->name() ).c_str() );
        }
        if( grid_clicked && hover_col >= 0 ) {
            g_vehicle_mount = hover_mount;
            g_vehicle_c = -hover_mount;
            g_vehicle_check_valid = false;
            g_vehicle_install_info = nullptr;
            g_vehicle_sel = hover_part;
            g_vehicle_part_focused = false;  // 点格 = 格层
            // 点格仍看"格层"；中列只在该件确实列在概览/候选里时才同步（用户 2026-12-09）。
            vehicle_request_mid_sync( hover_part );
        }
        // 方向键在网格里移光标（原版 move_cursor，veh_interact.cpp:736-737；用户 2026-12-09
        // 批准）。光标是"查看哪一格"，与鼠标点格同一条路径：换 mount、选中该格最上面的
        // 可显示件、右列跟过去；空格也是合法位置（安装要从车体外侧开始）。
        if( g_vehicle_focus == 0 && !ImGui::GetIO().WantTextInput ) {
            int step_x = 0;
            int step_y = 0;
            if( ImGui::IsKeyPressed( ImGuiKey_LeftArrow ) ) {
                step_x = -1;
            } else if( ImGui::IsKeyPressed( ImGuiKey_RightArrow ) ) {
                step_x = 1;
            } else if( ImGui::IsKeyPressed( ImGuiKey_UpArrow ) ) {
                step_y = -1;
            } else if( ImGui::IsKeyPressed( ImGuiKey_DownArrow ) ) {
                step_y = 1;
            }
            if( step_x != 0 || step_y != 0 ) {
                const point disp = to_disp( g_vehicle_mount );
                int dx = disp.x + step_x - col0;
                int dy = disp.y + step_y - row0;
                dx = std::max( 0, std::min( cols - 1, dx ) );
                dy = std::max( 0, std::min( rows - 1, dy ) );
                const point_rel_ms moved = to_mount( col0 + dx, row0 + dy );
                const int moved_idx = displayed_idx( moved );
                g_vehicle_mount = moved;
                g_vehicle_c = -moved;
                g_vehicle_check_valid = false;
                g_vehicle_install_info = nullptr;
                g_vehicle_sel = moved_idx >= 0 ? &veh->part( moved_idx ) : nullptr;
                g_vehicle_part_focused = false;
                vehicle_request_mid_sync( g_vehicle_sel );
            }
        }
    }
    // 当前格的部件列表按原版 parts_at_relative 的顺序（z_order / 安装顺序），
    // 不按 get_all_parts 的原始顺序。名称前带原版符号（++ / - 等）表示大致状态，
    // 耐久数值交给右栏，这里不再重复一行"选中件名称 + 耐久"。
    // 分类括号与"外部/内部"的落位都照 vehicle_display.cpp:197-224：
    // 装甲 ()、结构件（车架）[]、其它 --；Interior/Exterior 右对齐在第一行，
    // 不再单独占两行（"当前格"那行已删）。
    bool any_here = false;
    int row_id = 0;
    std::vector<vehicle_part *> here_parts;
    for( const int idx : veh->parts_at_relative( g_vehicle_mount, true ) ) {
        vehicle_part *p = &veh->part( idx );
        any_here = true;
        here_parts.push_back( p );
        const vpart_info &vpi = p->info();
        const bool is_armor = vpi.has_flag( VPFLAG_ARMOR );
        const bool is_structure = !is_armor && vpi.location == part_location_structure;
        const char *left_sym = is_armor ? "(" : ( is_structure ? "[" : "-" );
        const char *right_sym = is_armor ? ")" : ( is_structure ? "]" : "-" );
        const item &base = p->get_base();
        const std::string prefix = base.damage_indicator() + base.degradation_symbol();
        std::string pname = p->name( false );
        // 原版 print_part_list 给货舱件补"已用/总容量 单位"（vehicle_display.cpp:188-195）。
        // 词库译文为"（容量：%s/%s%s）"，三个 %s、单位前无空格。
        if( vpi.has_flag( VPFLAG_CARGO ) ) {
            const vehicle_stack vs = veh->get_items( *p );
            pname += string_format( _( " (vol: %s/%s %s)" ), format_volume( vs.stored_volume() ),
                                    format_volume( vs.max_volume() ), volume_units_abbr() );
        }
        const std::string side = here_parts.size() != 1 ? std::string() :
                                 std::string( veh->is_external_part( g_vehicle_mount ) ?
                                              ui_txt( "Exterior" ) : ui_txt( "Interior" ) );
        if( veh_part_row( prefix, pname, left_sym, right_sym, side,
                          ImGui::GetColorU32( ImGuiCol_TextDisabled ),
                          std::string(), 0u, 0.0f,
                          p == g_vehicle_sel, false, false, 0u, row_id++ ) ) {
            vehicle_sync_left_selection( p );    // 点部件 = 部件层，中列/右列一起跟过来
            g_vehicle_mount = p->mount;
            g_vehicle_c = -p->mount;
            g_vehicle_check_valid = false;
            g_vehicle_install_info = nullptr;
        }
    }
    if( !any_here ) {
        ImGui::TextDisabled( "%s", ui_txt( "(empty)" ) );
    }
    // 部件行用 W/S 上下走；方向键留给网格光标（原版也是方向键移光标，m02538）。
    if( g_vehicle_focus == 0 && !ImGui::GetIO().WantTextInput && !here_parts.empty() &&
        ( ImGui::IsKeyPressed( ImGuiKey_W ) || ImGui::IsKeyPressed( ImGuiKey_S ) ) ) {
        const bool down = ImGui::IsKeyPressed( ImGuiKey_S );
        int cur = -1;
        for( size_t i = 0; i < here_parts.size(); ++i ) {
            if( here_parts[i] == g_vehicle_sel ) {
                cur = static_cast<int>( i );
                break;
            }
        }
        cur = cur < 0 ? 0 : std::max( 0, std::min(
                  static_cast<int>( here_parts.size() ) - 1, cur + ( down ? 1 : -1 ) ) );
        vehicle_sync_left_selection( here_parts[cur] );
        g_vehicle_install_info = nullptr;
    }
    ImGui::EndChild();
    if( focus_left ) {
        ImGui::PopStyleColor();
    }

    ImGui::SameLine( 0.0f, gap );
    const bool focus_mid = g_vehicle_focus == 1;
    if( focus_mid ) {
        ImGui::PushStyleColor( ImGuiCol_Border, ImVec4( 0.35f, 0.62f, 0.42f, 1.0f ) );
    }
    ImGui::BeginChild( "##veh_mid", ImVec2( mid_w, body_h ), true,
                       ImGuiWindowFlags_AlwaysVerticalScrollbar );
    const bool overview = g_vehicle_mode == 0;
    const bool install_mode = g_vehicle_mode == 1;
    if( overview ) {
        ImGui::PushStyleColor( ImGuiCol_Button, ImVec4( 0.22f, 0.36f, 0.24f, 1.0f ) );
    }
    if( ImGui::Button( ui_txt( "Overview" ) ) ) {
        g_vehicle_focus = 0;
        g_vehicle_mode = 0;
        g_vehicle_task = veh_task::none;
        g_vehicle_install_info = nullptr;
    }
    if( overview ) {
        ImGui::PopStyleColor();
    }
    ImGui::SameLine();
    if( install_mode ) {
        ImGui::PushStyleColor( ImGuiCol_Button, ImVec4( 0.22f, 0.36f, 0.24f, 1.0f ) );
    }
    if( ImGui::Button( ui_txt( "Install" ) ) ) {
        g_vehicle_mode = 1;
        g_vehicle_focus = 1;
        g_vehicle_task = veh_task::none;
        g_vehicle_install_info = nullptr;
        g_vehicle_error.clear();
    }
    if( install_mode ) {
        ImGui::PopStyleColor();
    }
    // 任务页签与概览/安装同级：修理/修复/乘员。无候选时灰且不可点。
    // 这三个动作的目标散在全车，进页签后由中列候选列表承载定位。
    {
        struct task_tab {
            veh_task task;
            const char *label;
            bool usable;
        };
        // 可修件 = is_repairable() || is_broken()，与 do_repair 的 need_repair 同口径
        // （veh_interact.cpp:2428-2430）；破损件走安装需求，也算"可以修"。
        bool any_repair_candidate = false;
        for( vehicle_part *p : all ) {
            if( p->is_repairable() || p->is_broken() ) {
                any_repair_candidate = true;
                break;
            }
        }
        const task_tab tabs[] = {
            { veh_task::repair, ui_txt( "Repair" ), any_repair_candidate },
            { veh_task::mend,   ui_txt( "Mend" ),   has_fault },
            { veh_task::crew,   ui_txt( "Crew" ),   can_crew }
        };
        for( const task_tab &t : tabs ) {
            ImGui::SameLine( 0.0f, gap );
            const bool active = g_vehicle_mode == 2 && g_vehicle_task == t.task;
            ImGui::BeginDisabled( !t.usable );
            if( active ) {
                ImGui::PushStyleColor( ImGuiCol_Button, ImVec4( 0.22f, 0.36f, 0.24f, 1.0f ) );
            }
            if( ImGui::Button( ( std::string( t.label ) + "##task_tab" +
                                 std::to_string( static_cast<int>( t.task ) ) ).c_str() ) ) {
                g_vehicle_mode = 2;
                g_vehicle_task = t.task;
                g_vehicle_task_sel = nullptr;
                g_vehicle_focus = 1;
                g_vehicle_error.clear();
                g_vehicle_install_info = nullptr;
            }
            if( active ) {
                ImGui::PopStyleColor();
            }
            ImGui::EndDisabled();
        }
    }
    ImGui::Separator();

    if( g_vehicle_mode == 0 ) {
        // Fixed group order, same categories as the original overview. "其他部件"不在
        // 概览里列（原版 calc_overview 也没有这一组；车架/装甲/车轮只在格层与部件层看）。
        // 这样中列不会混进几十行"其他"，左栏选中它们时中列也没有对应行可同步。
        const char *groups[] = {
            ui_txt( "Engines" ), ui_txt( "Fuel tanks" ), ui_txt( "Batteries" ),
            ui_txt( "Reactors" ), ui_txt( "Turrets" ), ui_txt( "Seats" )
        };
        std::vector<vehicle_part *> visible_parts;
        const bool scroll_to_sel = g_vehicle_kb_scroll;
        g_vehicle_kb_scroll = false;
        // 各组 header 的统计行，口径同原版 calc_overview：引擎安全/最大功率、
        // 电池净充放电、反应堆输出；其余组是原版右端 right_print 的列头。
        // 数值用 health_color 上色，整句沿用原版 msgid，翻译来自整合包词库。
        // 必须是 std::string 数组：string_format(...).c_str() 的临时对象一出门就销毁。
        map &here = get_map();
        const int net_watt = units::to_watt( veh->net_battery_charge_rate( here, true ) );
        const int reactor_watt = units::to_watt( veh->max_reactor_epower() );
        // 左段：组名，或原版 calc_overview 里带 health 色标记的整句；右段：原版
        // right_print 的列头。三段整句都沿用原版 msgid，中文来自整合包词库。
        const std::string header_left[] = {
            string_format( _( "Engines: %sSafe %4d kW</color> %sMax %4d kW</color>" ),
                           vehicle_health_color( true ),
                           units::to_kilowatt( veh->total_power( here, true, true ) ),
                           vehicle_health_color( false ),
                           units::to_kilowatt( veh->total_power( here ) ) ),
            groups[1],
            string_format( _( "Batteries: %s%+4d W</color>" ),
                           vehicle_health_color( net_watt >= 0 ), net_watt ),
            reactor_watt == 0 ? _( "Reactors" ) :
            string_format( _( "Reactors: Up to %s%+4d W</color>" ),
                           vehicle_health_color( reactor_watt > 0 ), reactor_watt ),
            groups[4],
            groups[5]
        };
        const std::string header_right[] = {
            _( "Fuel     Use" ), _( "Contents     Qty" ), _( "Capacity  Status" ),
            _( "Contents     Qty" ), _( "Ammo     Qty" ), _( "Who" )
        };
        const float row_w = ImGui::GetContentRegionAvail().x;
        // 右侧两列（主体 / 状态）的列宽一次算好：状态列宽取全表最宽的状态串，
        // 主体列的右缘因此是一条固定的竖线。用户明确要求"容量等在某一竖对齐"，
        // 并指出逐字抠空格会随内容再错。这里把对齐从"字符串宽度凑巧相等"改成"列位置固定"。
        float status_col_w = 0.0f;
        for( vehicle_part *p : all ) {
            const veh_overview_cells cells = vehicle_overview_detail( *veh, *p );
            if( !cells.status.empty() ) {
                status_col_w = std::max( status_col_w,
                                         ImGui::CalcTextSize(
                                             remove_color_tags( cells.status ).c_str() ).x );
            }
        }
        const float overview_right = row_w - fs * 0.2f;
        const float overview_main_right = overview_right - status_col_w -
                                          ( status_col_w > 0.0f ? fs * 0.6f : 0.0f );
        nc_color engine_off_color = c_light_gray;
        const ImU32 engine_status_color = ImGui::ColorConvertFloat4ToU32(
                                              cataimgui::imvec4_from_color( engine_off_color ) );
        for( size_t gi = 0; gi < std::size( groups ); ++gi ) {
            const char *group = groups[gi];
            bool header = false;
            for( vehicle_part *p : all ) {
                if( std::string( vehicle_group_label( *p ) ) != group ) {
                    continue;
                }
                visible_parts.push_back( p );
                if( !header ) {
                    // 整句标题（引擎/电池/反应堆）里带 health 色标记，其余组左边就是组名。
                    // 右段列头固定贴右边缘；放不下就不画，宁可少一个列头也不让两段叠字。
                    const bool named = gi == 0 || gi == 2 || gi == 3;
                    const std::string &left = header_left[gi];
                    const std::string &right = header_right[gi];
                    const float right_w = right.empty() ? 0.0f :
                                          ImGui::CalcTextSize( right.c_str() ).x;
                    const float left_w =
                        ImGui::CalcTextSize( remove_color_tags( left ).c_str() ).x;
                    // 列头贴"主体列"的右缘，正好压在容量/燃料名/乘员名上方。
                    const bool right_fits = !right.empty() &&
                                            left_w + right_w + fs * 0.6f <= overview_main_right;
                    ImGui::PushStyleColor( ImGuiCol_Text,
                                           ImGui::GetStyleColorVec4( ImGuiCol_TextDisabled ) );
                    if( right_fits ) {
                        cataimgui::draw_colored_text( left, 0.0f );
                        ImGui::SameLine( std::max( 0.0f, overview_main_right - right_w ) );
                        ImGui::TextUnformatted( right.c_str() );
                    } else if( named ) {
                        draw_markup_wrapped( left, row_w );
                    } else {
                        ImGui::TextUnformatted( left.c_str() );
                    }
                    ImGui::PopStyleColor();
                    header = true;
                }
                if( p == g_vehicle_sel && scroll_to_sel ) {
                    ImGui::SetScrollHereY( 0.5f );
                }
                // 左：部件名（name() 自带 ++/- 耐久符号，原版也用它表示大致状态，不再叠百分比）；
                // 右：该类的运行时详情（燃料/电量/弹药/乘员）。
                // 详情右对齐并照原版上色：引擎和油箱/电池都取燃料物品色，乘员看是否本人。
                const veh_overview_cells cells = vehicle_overview_detail( *veh, *p );
                // 名称与耐久前缀分开交给 veh_part_row：前缀独占一槽，++ / || 各行名称对齐。
                const item &part_base = p->get_base();
                const std::string part_prefix =
                    part_base.damage_indicator() + part_base.degradation_symbol();
                const std::string part_name = p->name( false );
                ImU32 detail_color = ImGui::GetColorU32( ImGuiCol_Text );
                if( p->is_engine() ) {
                    nc_color fuel_color = item::find_type( p->ammo_current() )->color;
                    detail_color = ImGui::ColorConvertFloat4ToU32(
                                       cataimgui::imvec4_from_color( fuel_color ) );
                } else if( !p->ammo_current().is_null() ) {
                    nc_color ammo_color = item::find_type( p->ammo_current() )->color;
                    detail_color = ImGui::ColorConvertFloat4ToU32(
                                       cataimgui::imvec4_from_color( ammo_color ) );
                } else if( p->is_seat() && p->crew() != nullptr ) {
                    detail_color = p->passenger_id == p->crew()->getID() ?
                                   IM_COL32( 160, 220, 160, 255 ) : detail_color;
                }
                // 状态列颜色照原版：引擎的"是/否"压浅灰，其余沿用该行主体色。
                const ImU32 status_color = p->is_engine() ? engine_status_color : detail_color;
                if( veh_part_row( part_prefix, part_name, nullptr, nullptr, cells.main,
                                  detail_color, cells.status, status_color, status_col_w,
                                  p == g_vehicle_sel, false, false, 0u,
                                  static_cast<int>( visible_parts.size() ) - 1 ) ) {
                    g_vehicle_sel = p;
                    g_vehicle_part_focused = true;
                    g_vehicle_mount = p->mount;
                    g_vehicle_c = -p->mount;
                    g_vehicle_check_valid = false;
                    g_vehicle_install_info = nullptr;
                }
            }
        }
        const bool kb_up = g_vehicle_focus == 1 && !ImGui::GetIO().WantTextInput &&
                           ( ImGui::IsKeyPressed( ImGuiKey_UpArrow ) ||
                             ImGui::IsKeyPressed( ImGuiKey_W ) );
        const bool kb_down = g_vehicle_focus == 1 && !ImGui::GetIO().WantTextInput &&
                             ( ImGui::IsKeyPressed( ImGuiKey_DownArrow ) ||
                               ImGui::IsKeyPressed( ImGuiKey_S ) );
        if( kb_up || kb_down ) {
            int cur = -1;
            for( size_t i = 0; i < visible_parts.size(); ++i ) {
                if( visible_parts[i] == g_vehicle_sel ) {
                    cur = static_cast<int>( i );
                    break;
                }
            }
            if( !visible_parts.empty() ) {
                const int delta = kb_down ? 1 : -1;
                if( cur < 0 ) {
                    cur = delta > 0 ? 0 : static_cast<int>( visible_parts.size() ) - 1;
                } else {
                    cur = std::max( 0, std::min( static_cast<int>( visible_parts.size() ) - 1,
                                                cur + delta ) );
                }
                g_vehicle_sel = visible_parts[cur];
                g_vehicle_part_focused = true;
                g_vehicle_mount = visible_parts[cur]->mount;
                g_vehicle_c = -visible_parts[cur]->mount;
                g_vehicle_check_valid = false;
                g_vehicle_install_info = nullptr;
                g_vehicle_kb_scroll = true;
            }
        }
    } else if( g_vehicle_mode == 1 ) {
        // 原版 do_install 的候选不是 veh->can_mount()（几何检查在确认时才做），
        // 而是除 NO_INSTALL_HIDDEN/APPLIANCE/OBSTACLE 外的全部 vpart_info；
        // 可安装的排前、缺料的排后，各自按本地化名称排序。 候选与可用性在
        // 页面打开后不会变化（壳子持有输入权，时间不推进），只建一次。
        ensure_vehicle_install_cache( *veh );
        const std::vector<vehicle_install_entry> &entries = g_vehicle_install_cache;
        struct tab_entry {
            std::string id;
            std::string short_name;
            std::string full_name;
        };
        std::vector<tab_entry> tabs;
        for( const vpart_category &cat : vpart_category::all() ) {
            const std::string id = cat.get_id();
            for( const vehicle_install_entry &entry : entries ) {
                if( g_vehicle_only_installable && !entry.installable ) {
                    continue;
                }
                if( entry.vpi->has_category( id ) ) {
                    const std::string short_name = cat.short_name();
                    tabs.push_back( { id, short_name.empty() ? cat.name() : short_name,
                                      cat.name() } );
                    break;
                }
            }
        }
        if( !g_vehicle_install_cat.empty() &&
            std::none_of( tabs.begin(), tabs.end(), []( const tab_entry &p ) {
        return p.id == g_vehicle_install_cat;
        } ) ) {
            g_vehicle_install_cat.clear();
        }
        if( ImGui::BeginTabBar( "##veh_install_tabs",
                                ImGuiTabBarFlags_FittingPolicyScroll |
                                ImGuiTabBarFlags_NoTooltip ) ) {
            if( ImGui::BeginTabItem( ui_txt( "All" ) ) ) {
                g_vehicle_install_cat.clear();
                ImGui::EndTabItem();
            }
            for( const tab_entry &tab : tabs ) {
                const std::string label = tab.short_name + "##" + tab.id;
                if( ImGui::BeginTabItem( label.c_str() ) ) {
                    if( ImGui::IsItemHovered() ) {
                        ImGui::SetTooltip( "%s", tab.full_name.c_str() );
                    }
                    g_vehicle_install_cat = tab.id;
                    ImGui::EndTabItem();
                }
            }
            ImGui::EndTabBar();
        }
        char filter_buf[64];
        std::snprintf( filter_buf, sizeof( filter_buf ), "%s", g_vehicle_install_filter.c_str() );
        const char *only_label = ui_txt( "Only installable" );
        const float check_w = ImGui::CalcTextSize( only_label ).x +
                              ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x;
        ImGui::SetNextItemWidth( -check_w );
        if( ImGui::InputTextWithHint( "##veh_install_filter",
                                      ui_txt( "Search name / ID / pinyin" ),
                                      filter_buf, sizeof( filter_buf ) ) ) {
            g_vehicle_install_filter = filter_buf;
        }
        ImGui::SameLine();
        ImGui::Checkbox( only_label, &g_vehicle_only_installable );
        // 确认按钮不放在列表上方：那一排按钮紧贴第一行候选，点候选时很容易顺手
        // 触发安装（用户 2026-12-08 反馈）。确认只出现在右列、需求文本的下方。
        if( g_vehicle_install_info == nullptr ) {
            ImGui::TextDisabled( "%s", ui_txt( "Select a part to install." ) );
        }
        if( !g_vehicle_error.empty() ) {
            ImGui::TextColored( ImVec4( 0.95f, 0.45f, 0.40f, 1.0f ), "%s",
                                g_vehicle_error.c_str() );
        }
        std::vector<const vehicle_install_entry *> visible;
        for( const vehicle_install_entry &entry : entries ) {
            const vpart_info &vpi = *entry.vpi;
            if( g_vehicle_only_installable && !entry.installable ) {
                continue;
            }
            if( !g_vehicle_install_cat.empty() &&
                !vpi.has_category( g_vehicle_install_cat ) ) {
                continue;
            }
            // 与背包/制作页同一套匹配：显示名（含全拼与首字母）与部件 id。
            if( !g_vehicle_install_filter.empty() &&
                !hub::search_match( clean( vpi.name() ), g_vehicle_install_filter ) &&
                !hub::search_match( vpi.id.str(), g_vehicle_install_filter ) ) {
                continue;
            }
            visible.push_back( &entry );
        }
        const bool scroll_to_sel = g_vehicle_kb_scroll;
        g_vehicle_kb_scroll = false;
        const float row_h = ImGui::GetTextLineHeightWithSpacing();
        if( scroll_to_sel ) {
            int sel = -1;
            for( size_t i = 0; i < visible.size(); ++i ) {
                if( visible[i]->vpi == g_vehicle_install_info ) {
                    sel = static_cast<int>( i );
                    break;
                }
            }
            if( sel >= 0 ) {
                const float middle = ImGui::GetWindowHeight() * 0.5f;
                ImGui::SetScrollY( std::max( 0.0f, sel * row_h - middle ) );
            }
        }
        ImGuiListClipper clipper;
        clipper.Begin( static_cast<int>( visible.size() ) );
        while( clipper.Step() ) {
            for( int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i ) {
                const vehicle_install_entry *entry = visible[i];
                const vpart_info &vpi = *entry->vpi;
                const bool missing = !entry->installable;
                const bool blocked = entry->installable && !entry->mountable;
                if( colored_row( vpi.name(), g_vehicle_install_info == &vpi,
                                 missing, i, blocked ) ) {
                    g_vehicle_install_info = &vpi;
                    g_vehicle_sel = nullptr;
                    g_vehicle_error.clear();
                }
            }
        }
        const bool kb_up = g_vehicle_focus == 1 && !ImGui::GetIO().WantTextInput &&
                           ( ImGui::IsKeyPressed( ImGuiKey_UpArrow ) ||
                             ImGui::IsKeyPressed( ImGuiKey_W ) );
        const bool kb_down = g_vehicle_focus == 1 && !ImGui::GetIO().WantTextInput &&
                             ( ImGui::IsKeyPressed( ImGuiKey_DownArrow ) ||
                               ImGui::IsKeyPressed( ImGuiKey_S ) );
        if( kb_up || kb_down ) {
            int cur = -1;
            for( size_t i = 0; i < visible.size(); ++i ) {
                if( visible[i]->vpi == g_vehicle_install_info ) {
                    cur = static_cast<int>( i );
                    break;
                }
            }
            if( !visible.empty() ) {
                const int delta = kb_down ? 1 : -1;
                cur = cur < 0 ? 0 : std::max( 0, std::min(
                          static_cast<int>( visible.size() ) - 1, cur + delta ) );
                g_vehicle_install_info = visible[cur]->vpi;
                g_vehicle_sel = nullptr;
                g_vehicle_error.clear();
                g_vehicle_kb_scroll = true;
            }
        }
        if( visible.empty() ) {
            ImGui::TextDisabled( "%s", ui_txt( "(no mountable parts at this tile)" ) );
        }
        if( !ImGui::GetIO().WantTextInput && g_vehicle_install_info != nullptr &&
            ImGui::IsKeyPressed( ImGuiKey_Enter ) ) {
            try_install( *g_vehicle_install_info );
        }
    } else {
        // 任务候选态：原版 do_repair/do_remove/do_mend/do_refill/do_siphon/
        // do_assign_crew 的 overview 子循环，这里落成中列一个不阻塞的列表。
        // 每个任务的候选谓词与原版一致，选中项同步到左列当前格与右列详情。
        const char *title = ui_txt( "Task" );
        switch( g_vehicle_task ) {
            case veh_task::repair: title = ui_txt( "Choose a part here to repair:" ); break;
            case veh_task::remove: title = ui_txt( "Choose a part here to remove:" ); break;
            case veh_task::mend:   title = ui_txt( "Choose a part here to mend:" ); break;
            case veh_task::refill: title = ui_txt( "Select part to refill:" ); break;
            case veh_task::siphon: title = ui_txt( "Select part to siphon:" ); break;
            case veh_task::crew:   title = ui_txt( "Select a seat to assign crew:" ); break;
            default: break;
        }
        if( ImGui::Button( ui_txt( "Return" ) ) ) {
            g_vehicle_mode = 0;
            g_vehicle_task = veh_task::none;
            g_vehicle_task_sel = nullptr;
            g_vehicle_focus = 0;
        }
        ImGui::SameLine();
        text_meta( "%s", title );
        ImGui::Separator();

        // 先算候选集，再按 predicate 过滤。
        std::vector<vehicle_part *> candidates;
        for( vehicle_part *p : all ) {
            bool ok = false;
            switch( g_vehicle_task ) {
                case veh_task::repair:
                    ok = p->is_repairable() || p->is_broken();
                    break;
                case veh_task::remove:
                    // 原版 do_remove 用 parts_here（当前光标格的部件），这里同语义：
                    // 只列本格；can_unmount 在确认时再校验（见 execute_vehicle_task）。
                    ok = p->mount == g_vehicle_mount;
                    break;
                case veh_task::mend:
                    ok = !p->faults().empty() ||
                         ( get_avatar().has_trait( trait_id( "DEBUG_HS" ) ) &&
                           !p->faults_potential().empty() );
                    break;
                case veh_task::refill:
                    ok = p->can_reload();
                    break;
                case veh_task::siphon:
                    ok = p->is_tank() && p->contains_liquid();
                    break;
                case veh_task::crew:
                    ok = p->is_seat();
                    break;
                default:
                    break;
            }
            if( ok ) {
                candidates.push_back( p );
            }
        }
        // 左栏刚点过某件：它若在本任务的候选里，就切到它（并滚到可见）；不在就不动。
        if( g_vehicle_task_sync != nullptr ) {
            vehicle_part *want = g_vehicle_task_sync;
            g_vehicle_task_sync = nullptr;
            if( std::find( candidates.begin(), candidates.end(), want ) != candidates.end() ) {
                g_vehicle_task_sel = want;
                g_vehicle_sel = want;
                g_vehicle_part_focused = true;
                g_vehicle_mount = want->mount;
                g_vehicle_c = -want->mount;
                g_vehicle_check_valid = false;
                g_vehicle_install_info = nullptr;
                g_vehicle_kb_scroll = true;
            }
        }
        if( !candidates.empty() &&
            std::find( candidates.begin(), candidates.end(), g_vehicle_task_sel ) ==
            candidates.end() ) {
            g_vehicle_task_sel = candidates.front();
            // 任务态选中的件同时写回 g_vehicle_sel：右列的需求/警告与左列的高亮都按它取，
            // 否则退回概览时左右两边指向的不是同一个件。
            g_vehicle_sel = g_vehicle_task_sel;
        }
        if( candidates.empty() ) {
            g_vehicle_task_sel = nullptr;
            ImGui::TextDisabled( "%s", ui_txt( "(nothing to do here)" ) );
        }
        const bool scroll_to_sel = g_vehicle_kb_scroll;
        g_vehicle_kb_scroll = false;
        for( size_t i = 0; i < candidates.size(); ++i ) {
            vehicle_part *p = candidates[i];
            if( p == g_vehicle_task_sel && scroll_to_sel ) {
                ImGui::SetScrollHereY( 0.5f );
            }
            // 名称与耐久前缀分开：前缀独占一槽，任务列表的 ++ / || 行名称才对齐。
            const item &task_base = p->get_base();
            const std::string task_prefix =
                task_base.damage_indicator() + task_base.degradation_symbol();
            const std::string task_name = p->name( false );
            // 拆除视角里 can_unmount 不通过的件压暗（原版 overview 也用暗灰表示不可选）。
            const bool dim_row = g_vehicle_task == veh_task::remove &&
                                 !veh->can_unmount( *p ).success();
            if( veh_part_row( task_prefix, task_name, nullptr, nullptr, std::string(),
                              ImGui::GetColorU32( ImGuiCol_Text ), std::string(), 0u, 0.0f,
                              p == g_vehicle_task_sel, dim_row, false, 0u, static_cast<int>( i ) ) ) {
                g_vehicle_task_sel = p;
                g_vehicle_sel = p;
                g_vehicle_part_focused = true;
                g_vehicle_mount = p->mount;
                g_vehicle_c = -p->mount;
                g_vehicle_check_valid = false;
                g_vehicle_install_info = nullptr;
            }
        }
        // 任务态的键盘导航（焦点在中列时）。
        const bool t_up = g_vehicle_focus == 1 && !ImGui::GetIO().WantTextInput &&
                          ( ImGui::IsKeyPressed( ImGuiKey_UpArrow ) ||
                            ImGui::IsKeyPressed( ImGuiKey_W ) );
        const bool t_down = g_vehicle_focus == 1 && !ImGui::GetIO().WantTextInput &&
                            ( ImGui::IsKeyPressed( ImGuiKey_DownArrow ) ||
                              ImGui::IsKeyPressed( ImGuiKey_S ) );
        if( ( t_up || t_down ) && !candidates.empty() ) {
            int cur = -1;
            for( size_t i = 0; i < candidates.size(); ++i ) {
                if( candidates[i] == g_vehicle_task_sel ) {
                    cur = static_cast<int>( i );
                    break;
                }
            }
            const int delta = t_down ? 1 : -1;
            cur = cur < 0 ? 0 : std::max( 0, std::min(
                      static_cast<int>( candidates.size() ) - 1, cur + delta ) );
            g_vehicle_task_sel = candidates[cur];
            g_vehicle_sel = candidates[cur];
            g_vehicle_part_focused = true;
            g_vehicle_mount = candidates[cur]->mount;
            g_vehicle_c = -candidates[cur]->mount;
            g_vehicle_check_valid = false;
            g_vehicle_install_info = nullptr;
            g_vehicle_kb_scroll = true;
        }
    }
    ImGui::EndChild();
    if( focus_mid ) {
        ImGui::PopStyleColor();
    }

    ImGui::SameLine( 0.0f, gap );
    const bool focus_right = g_vehicle_focus == 2;
    if( focus_right ) {
        ImGui::PushStyleColor( ImGuiCol_Border, ImVec4( 0.35f, 0.62f, 0.42f, 1.0f ) );
    }
    ImGui::BeginChild( "##veh_right", ImVec2( right_w, body_h ), true,
                       ImGuiWindowFlags_AlwaysVerticalScrollbar );
    // 对"当前格/当前件"生效的动作放在右列顶部：安装、修理、移除。做不了的置灰，
    // 与原版"灰掉而不是隐藏"一致；标签编辑仍由名称后的小铅笔触发。
    {
        const float cell_btn_w = std::max( fs * 3.6f,
                                           ( ImGui::GetContentRegionAvail().x - fs * 0.8f ) / 3.0f );
        // 原版的动作栏按 cant_do 的结果置灰；这三个视角开关同样跟着门槛走
        // （动着的车、太低落的士气、看不清的夜晚都进不去）。
        const veh_gate gate_install = vehicle_task_gate( veh_task::install );
        const veh_gate gate_repair = vehicle_task_gate( veh_task::repair );
        const veh_gate gate_remove = vehicle_task_gate( veh_task::remove );
        const bool install_active = g_vehicle_mode == 1;
        ImGui::BeginDisabled( gate_install.blocked );
        if( install_active ) {
            ImGui::PushStyleColor( ImGuiCol_Button, ImVec4( 0.22f, 0.36f, 0.24f, 1.0f ) );
        }
        if( ImGui::Button( ( std::string( ui_txt( "Install" ) ) + "##right_install" ).c_str(),
                           ImVec2( cell_btn_w, 0.0f ) ) && !gate_install.blocked ) {
            g_vehicle_mode = 1;
            g_vehicle_focus = 1;
            g_vehicle_task = veh_task::none;
            g_vehicle_install_info = nullptr;
            g_vehicle_error.clear();
        }
        if( install_active ) {
            ImGui::PopStyleColor();
        }
        ImGui::EndDisabled();
        veh_gate_tooltip( gate_install );
        ImGui::SameLine();
        // 修理和安装/拆除一样是"视角"，**不在按钮里直接开工**（用户 2026-12-09：
        // 概览里点「修理」直接就修、看不到需求也没有确认）。原版 do_repair 的两级行为
        // 保留在"进视角时定位"这一步：当前件不可修就跳到全车最需要修的件（只定位，不派发，
        // veh_interact.cpp:1380-1386），派发仍由右列确认按钮完成。
        bool any_repair_candidate = false;
        for( vehicle_part *p : all ) {
            if( p->is_repairable() || p->is_broken() ) {
                any_repair_candidate = true;
                break;
            }
        }
        const bool repair_usable = ( sel_repairable || any_repair_candidate ) &&
                                   !gate_repair.blocked;
        const bool repair_active = g_vehicle_mode == 2 && g_vehicle_task == veh_task::repair;
        ImGui::BeginDisabled( !repair_usable );
        if( repair_active ) {
            ImGui::PushStyleColor( ImGuiCol_Button, ImVec4( 0.22f, 0.36f, 0.24f, 1.0f ) );
        }
        if( ImGui::Button( ( std::string( ui_txt( "Repair" ) ) + "##right_repair" ).c_str(),
                           ImVec2( cell_btn_w, 0.0f ) ) && repair_usable ) {
            g_vehicle_mode = 2;
            g_vehicle_task = veh_task::repair;
            g_vehicle_task_sel = g_vehicle_sel;
            g_vehicle_focus = 1;
            g_vehicle_error.clear();
            g_vehicle_install_info = nullptr;
            g_vehicle_repair_check_valid = false;
            // 当前件不能修时先跳到全车最需要修的件（原版 INVALID_TARGET 分支）；
            // 精确筛选（技能/材料）没有结果就留在原地，由候选列表自己挑。
            if( !sel_repairable ) {
                if( vehicle_part *jump = veh_utils::most_repairable_part( *veh, get_avatar() ) ) {
                    g_vehicle_mount = jump->mount;
                    g_vehicle_c = -jump->mount;
                    g_vehicle_sel = jump;
                    g_vehicle_task_sel = jump;
                    g_vehicle_check_valid = false;
                    g_vehicle_focus = 0;
                }
            }
        }
        if( repair_active ) {
            ImGui::PopStyleColor();
        }
        ImGui::EndDisabled();
        veh_gate_tooltip( gate_repair );
        ImGui::SameLine();
        // 拆除是"视角"而不是立即派发（用户 2026-12-08）：点它先进拆除候选，右列列出
        // 原版 can_remove_part 的需求（可得物品/耗时/技能/工具/额外要求），再点确认
        // 才构造活动。原来这里一点就直接开工、立刻关页，误触没法读条件。
        const bool remove_active = g_vehicle_mode == 2 && g_vehicle_task == veh_task::remove;
        const bool remove_usable = tile_has_part && !gate_remove.blocked;
        ImGui::BeginDisabled( !remove_usable );
        if( remove_active ) {
            ImGui::PushStyleColor( ImGuiCol_Button, ImVec4( 0.22f, 0.36f, 0.24f, 1.0f ) );
        }
        if( ImGui::Button( ( std::string( ui_txt( "Remove" ) ) + "##right_remove" ).c_str(),
                           ImVec2( cell_btn_w, 0.0f ) ) && remove_usable ) {
            g_vehicle_mode = 2;
            g_vehicle_task = veh_task::remove;
            g_vehicle_task_sel = g_vehicle_sel;
            g_vehicle_focus = 1;
            g_vehicle_error.clear();
            g_vehicle_install_info = nullptr;
            g_vehicle_remove_check_valid = false;
        }
        if( remove_active ) {
            ImGui::PopStyleColor();
        }
        ImGui::EndDisabled();
        veh_gate_tooltip( gate_remove );
        if( gate_repair.blocked ) {
            // 修理按钮的置灰有两类原因（没得修 / 门槛不过）。工具条上不猜，直接在
            // 动作行下方写一句原版原因，免得玩家以为"这车没有可修件"。
            ImGui::TextDisabled( "%s", remove_color_tags( gate_repair.msg ).c_str() );
        }
        if( !g_vehicle_error.empty() ) {
            ImGui::TextColored( ImVec4( 0.95f, 0.45f, 0.40f, 1.0f ), "%s",
                                g_vehicle_error.c_str() );
        }
        ImGui::Separator();
    }
    if( g_vehicle_install_info != nullptr ) {
        const vpart_info &vpi = *g_vehicle_install_info;
        // 确认按钮置顶（用户 2026-12-08）：紧贴上方动作行、在名称与需求之上。
        // 需求可能十几行，按钮留在底部就得滚到底才按得到。检查先算，才能按当前条件置灰。
        if( !g_vehicle_check_valid || g_vehicle_check_vpi != &vpi ) {
            g_vehicle_check = veh_interact::check_install( get_map(), *veh, g_vehicle_c, vpi );
            g_vehicle_check_vpi = &vpi;
            g_vehicle_check_valid = true;
        }
        const veh_interact::install_check_result &check = g_vehicle_check;
        // 门槛（动着的车/士气/光照）：不确定就点不了确认，与需求文本分开呈现。
        const veh_gate view_gate = vehicle_task_gate( veh_task::install );
        const bool installable_now = check.ok && check.reason.empty() && !view_gate.blocked;
        const bool warn_here = g_vehicle_confirm_warn.active &&
                               g_vehicle_confirm_warn.task == veh_task::install &&
                               g_vehicle_confirm_warn.vpi == &vpi;
        ImGui::BeginDisabled( !installable_now || warn_here );
        // 文案统一为 Confirm（"确认"），与拆除/修理的确认按钮一致；"安装部件"这种
        // 动词式标签容易和右列顶部的"安装"视角开关混（用户 2026-12-08）。
        if( ImGui::Button( ( std::string( ui_txt( "Confirm" ) ) + "##veh_install_ok" ).c_str(),
                           ImVec2( -1.0f, 0.0f ) ) && installable_now && !warn_here ) {
            const veh_confirm_warn w = vehicle_confirm_warnings( veh_task::install, g_vehicle_sel, &vpi );
            if( w.active ) {
                g_vehicle_confirm_warn = w;
            } else {
                try_install( vpi );
            }
        }
        ImGui::EndDisabled();
        if( warn_here ) {
            draw_confirm_warn( [&] {
                try_install( vpi );
            } );
        }
        if( view_gate.blocked && !view_gate.msg.empty() ) {
            draw_markup_wrapped( colorize( view_gate.msg, c_light_red ),
                                 ImGui::GetContentRegionAvail().x );
        }
        ImGui::Dummy( ImVec2( 0.0f, fs * 0.6f ) );
        cataimgui::draw_colored_text( vpi.name(), ImGui::GetContentRegionAvail().x );
        ImGui::Separator();
        if( !check.msg.empty() ) {
            draw_vehicle_check( check.msg, check.reason, ImGui::GetContentRegionAvail().x );
        } else {
            ImGui::TextDisabled( "%s", ui_txt( "(no description)" ) );
        }
    } else if( g_vehicle_mode == 2 && g_vehicle_task_sel != nullptr ) {
        // 任务态选中项：详情 + 确认。确认在页内即派发（repair/remove 构造活动关页；
        // mend/refill/siphon/crew 置 pending，关壳后跑原生子模态）。
        vehicle_part &p = *g_vehicle_task_sel;
        const float col_w = ImGui::GetContentRegionAvail().x;
        const int part_idx = veh->index_of_part( &p );
        // 换了任务或换了件，挂起的警告就作废（否则它会一直挡着别的件的确认）。
        if( g_vehicle_confirm_warn.active &&
            ( g_vehicle_confirm_warn.task != g_vehicle_task ||
              g_vehicle_confirm_warn.part_idx != part_idx ) ) {
            g_vehicle_confirm_warn.active = false;
        }
        auto start_pending = [&]( veh_pending kind ) {
            g_vehicle_pending = kind;
            g_vehicle_pending_part = part_idx;
            g_vehicle_leave = true;
        };
        // 确认按钮置顶（用户 2026-12-08）：紧贴上方动作行、在名称与需求之上，长需求不用
        // 滚到底才按得到。拆除/修理的需求先算，按钮才能按当前条件置灰。
        if( g_vehicle_task == veh_task::remove &&
            ( !g_vehicle_remove_check_valid || g_vehicle_remove_check_part != &p ) ) {
            g_vehicle_remove_check = veh_interact::check_remove( get_map(), *veh,
                                     g_vehicle_c, p );
            g_vehicle_remove_check_part = &p;
            g_vehicle_remove_check_valid = true;
        }
        if( g_vehicle_task == veh_task::repair &&
            ( !g_vehicle_repair_check_valid || g_vehicle_repair_check_part != &p ) ) {
            g_vehicle_repair_check = veh_interact::check_repair( get_map(), *veh,
                                     g_vehicle_c, p );
            g_vehicle_repair_check_part = &p;
            g_vehicle_repair_check_valid = true;
        }
        // 拆除/修理只在需求全满足时可确认（原版 can_remove / can_repair 才响应 CONFIRM）。
        // 按钮文案统一用 Confirm（"确认"）：用户指出"移除"/"安装部件"这种动词式标签容易
        // 和右列顶部同名的视角开关混，且各任务文案不一致。
        // 门槛（动着的车/士气/光照/软管）也压在这一个按钮上：原版 do_* 在确认那一刻
        // 重新查 cant_do，查不过就只回一句原因、不派发。
        const veh_gate task_gate = vehicle_task_gate( g_vehicle_task );
        const bool task_ok = !task_gate.blocked &&
                             ( g_vehicle_task != veh_task::remove ||
                               ( g_vehicle_remove_check_valid && g_vehicle_remove_check.ok ) ) &&
                             ( g_vehicle_task != veh_task::repair ||
                               ( g_vehicle_repair_check_valid && g_vehicle_repair_check.ok ) );
        const char *confirm_label = ui_txt( "Confirm" );
        // 有帮手时原版先播一句 "%s helps with this task…"（do_repair :1423-1425、
        // do_remove :2061-2063），再开始动作。派发前统一过一遍。
        auto announce_helpers = []() {
            for( Character *helper : get_avatar().get_crafting_helpers() ) {
                add_msg( m_info, _( "%s helps with this task…" ), helper->get_name() );
            }
        };
        // 派发体单独成一段：第一次点确认可能与两段式警告一起用，最后都落到这里。
        auto task_dispatch = [&]() {
            switch( g_vehicle_task ) {
                case veh_task::repair: {
                    announce_helpers();
                    player_activity act = veh_interact::repair_activity( get_map(), *veh, g_vehicle_c, p );
                    get_avatar().assign_activity( act );
                    get_avatar().set_moves( 0 );
                    g_vehicle_leave = true;
                    break;
                }
                case veh_task::remove: {
                    if( veh->can_unmount( p ).success() ) {
                        announce_helpers();
                        player_activity act = veh_interact::remove_activity( get_map(), *veh, g_vehicle_c, p );
                        get_avatar().assign_activity( act );
                        get_avatar().set_moves( 0 );
                        // 原版 do_remove 收尾会重算附魔缓存（:2072），拆除可能带走附魔源。
                        veh->recalculate_enchantment_cache();
                        g_vehicle_leave = true;
                    } else {
                        g_vehicle_error = ui_txt( "That part cannot be removed." );
                    }
                    break;
                }
                case veh_task::mend:
                    start_pending( veh_pending::mend );
                    break;
                case veh_task::refill:
                    start_pending( veh_pending::refill );
                    break;
                case veh_task::siphon:
                    start_pending( veh_pending::siphon );
                    break;
                case veh_task::crew:
                    start_pending( veh_pending::crew );
                    break;
                default:
                    break;
            }
        };
        const bool warn_here = g_vehicle_confirm_warn.active &&
                               g_vehicle_confirm_warn.task == g_vehicle_task &&
                               g_vehicle_confirm_warn.part_idx == part_idx;
        ImGui::BeginDisabled( !task_ok || warn_here );
        if( ImGui::Button( ( std::string( confirm_label ) + "##veh_task_confirm" ).c_str(),
                           ImVec2( -1.0f, 0.0f ) ) && task_ok && !warn_here ) {
            const veh_confirm_warn w = vehicle_confirm_warnings( g_vehicle_task, &p, nullptr );
            if( w.active ) {
                g_vehicle_confirm_warn = w;
            } else {
                task_dispatch();
            }
        }
        ImGui::EndDisabled();
        if( warn_here ) {
            draw_confirm_warn( task_dispatch );
        }
        if( task_gate.blocked && !task_gate.msg.empty() ) {
            draw_markup_wrapped( colorize( task_gate.msg, c_light_red ),
                                 ImGui::GetContentRegionAvail().x );
        }
        if( g_vehicle_task == veh_task::remove || g_vehicle_task == veh_task::repair ) {
            // 拆除/修理视角：名称之下就是原版的需求文本。拆除 = can_remove_part（可得物品、
            // 耗时、技能、工具、额外要求、can_unmount 原因）；修理 = do_repair（破损件走
            // 安装需求、可修件走 repair_requirements × repairable_levels，末尾带描述与
            // 机翼不可飞警告）。句式原样复用，页面只折行，不另造文案。
            ImGui::Dummy( ImVec2( 0.0f, fs * 0.6f ) );
            cataimgui::draw_colored_text( p.name(), col_w );
            ImGui::Separator();
            const std::string &need = g_vehicle_task == veh_task::remove ?
                                      g_vehicle_remove_check.msg : g_vehicle_repair_check.msg;
            if( !need.empty() ) {
                draw_vehicle_check( need, std::string(), col_w );
            }
        } else {
            ImGui::Dummy( ImVec2( 0.0f, fs * 0.6f ) );
            cataimgui::draw_colored_text( p.name(), col_w );
            ImGui::TextDisabled( "%s: %d / %d", ui_txt( "Durability" ), p.hp(),
                                 p.info().durability );
            ImGui::Separator();
            const std::string desc = p.info().description.translated();
            if( !desc.empty() ) {
                draw_veh_desc( desc, col_w );
            }
        }
        if( !g_vehicle_error.empty() ) {
            ImGui::TextColored( ImVec4( 0.95f, 0.45f, 0.40f, 1.0f ), "%s",
                                g_vehicle_error.c_str() );
        }
    } else if( !g_vehicle_part_focused && g_vehicle_sel != nullptr ) {
        // 格层（原版 display_details 的口径）：该格每个部件一段描述，一列写完。
        // 不再复制左列的部件列表——那是左栏的职责；这里只放描述。
        // 点某一段的标题才切到部件层，只显示那一件。
        std::vector<vehicle_part *> tile_parts;
        for( vehicle_part *tp : all ) {
            if( tp->mount == g_vehicle_mount ) {
                tile_parts.push_back( tp );
            }
        }
        for( size_t i = 0; i < tile_parts.size(); ++i ) {
            vehicle_part *tp = tile_parts[i];
            if( i != 0 ) {
                ImGui::Dummy( ImVec2( 0.0f, fs * 0.45f ) );
            }
            const item &tile_base = tp->get_base();
            const std::string tile_prefix =
                tile_base.damage_indicator() + tile_base.degradation_symbol();
            const std::string tile_name = tp->name( false );
            // 原版 display_details 的标题色（vehicle_display.cpp:282-284）：完好浅绿、
            // 破损深灰；描述在原版也随之变灰，页面保留统一的 85% 白描述色（用户定）。
            nc_color tile_name_nc = tp->is_broken() ? c_dark_gray : c_light_green;
            const ImU32 tile_name_color = ImGui::ColorConvertFloat4ToU32(
                                              cataimgui::imvec4_from_color( tile_name_nc ) );
            if( veh_part_row( tile_prefix, tile_name, nullptr, nullptr, std::string(),
                              ImGui::GetColorU32( ImGuiCol_Text ), std::string(), 0u, 0.0f,
                              false, false, false, tile_name_color, static_cast<int>( 9500 + i ) ) ) {
                g_vehicle_sel = tp;
                g_vehicle_part_focused = true;
                g_vehicle_check_valid = false;
                g_vehicle_install_info = nullptr;
            }
            ImGui::Dummy( ImVec2( 0.0f, fs * 0.2f ) );
            const std::string one_desc = tp->info().description.translated();
            if( !one_desc.empty() ) {
                draw_veh_desc( one_desc, ImGui::GetContentRegionAvail().x );
            }
            for( const fault_id &f : tp->faults() ) {
                draw_markup_wrapped( colorize( f->name(), c_red ),
                                     ImGui::GetContentRegionAvail().x );
                draw_veh_desc( std::string( "  " ) + f->description(),
                               ImGui::GetContentRegionAvail().x );
            }
            if( tp->has_flag( vp_flag::carrying_flag ) ) {
                draw_veh_desc( _( "  Carrying a vehicle on a rack.\n" ),
                               ImGui::GetContentRegionAvail().x );
            }
            ImGui::Separator();
        }
    } else if( g_vehicle_part_focused && g_vehicle_sel != nullptr ) {
        vehicle_part &p = *g_vehicle_sel;
        // 名称后面跟一支小铅笔，点它就编辑这一格的标签（vehicle.labels，对应原版
        // relabel）。编辑态只在点击后就地展开，回车/失焦写回、Esc 取消。
        cataimgui::draw_colored_text( p.name(), 0.0f );
        ImGui::SameLine();
        const vpart_position vp( *veh, veh->index_of_part( &p ) );
        const std::string cur_label = vp.get_label().value_or( "" );
        if( vehicle_pencil_button( "##veh_part_label_pencil", fs ) ) {
            g_vehicle_label_edit_for = &p;
            g_vehicle_label_focus = true;
            std::snprintf( g_vehicle_label_buf, sizeof( g_vehicle_label_buf ),
                           "%s", cur_label.c_str() );
        }
        ImGui::TextDisabled( "%s: %d / %d", ui_txt( "Durability" ), p.hp(), p.info().durability );
        ImGui::Separator();
        const std::string desc = p.info().description.translated();
        if( !desc.empty() ) {
            draw_veh_desc( desc, ImGui::GetContentRegionAvail().x );
        }
        // 部件故障：原版在概览里选中该件时把 faults 打到消息栏（veh_interact.cpp:1608-1615，
        // 名字红、描述灰）。页面把这段放在描述下面，选中就能看到，不必再找"修复"页签。
        for( const fault_id &f : p.faults() ) {
            draw_markup_wrapped( colorize( f->name(), c_red ),
                                 ImGui::GetContentRegionAvail().x );
            draw_veh_desc( std::string( "  " ) + f->description(),
                           ImGui::GetContentRegionAvail().x );
        }
        // 货架上驮着别的载具时，原版在部件描述块里补一行（vehicle_display.cpp:287-290）。
        if( p.has_flag( vp_flag::carrying_flag ) ) {
            draw_veh_desc( _( "  Carrying a vehicle on a rack.\n" ),
                           ImGui::GetContentRegionAvail().x );
        }
        ImGui::Dummy( ImVec2( 0.0f, fs * 0.4f ) );
        if( g_vehicle_label_edit_for == &p ) {
            if( g_vehicle_label_focus ) {
                ImGui::SetKeyboardFocusHere();
                g_vehicle_label_focus = false;
            }
            ImGui::SetNextItemWidth( -1.0f );
            const bool entered = ImGui::InputText( "##veh_part_label_edit", g_vehicle_label_buf,
                                                  IM_ARRAYSIZE( g_vehicle_label_buf ),
                                                  ImGuiInputTextFlags_EnterReturnsTrue );
            if( ImGui::IsKeyPressed( ImGuiKey_Escape ) ) {
                g_vehicle_label_edit_for = nullptr;
            } else if( entered || ImGui::IsItemDeactivated() ) {
                vp.set_label( g_vehicle_label_buf );
                g_vehicle_label_edit_for = nullptr;
            }
        } else if( !cur_label.empty() ) {
            ImGui::TextDisabled( "%s: %s", ui_txt( "Label" ), cur_label.c_str() );
        }
    } else {
        ImGui::TextDisabled( "%s", ui_txt( "Select a part or an install candidate." ) );
    }
    ImGui::EndChild();
    if( focus_right ) {
        ImGui::PopStyleColor();
    }

    // 底栏：照原版 display_stats 的三列资料重建（速度/质量/载货/状态、损伤/阻力、
    // 燃料），右侧常驻全局动作按钮。原底栏只有名字+部件数+速度，信息丢得太多。
    ImGui::BeginChild( "##veh_stats", ImVec2( 0.0f, bottom_h ), true );
    {
        const float bar_w = ImGui::GetContentRegionAvail().x;
        // 右侧全局按钮改单列：宽度随底栏自适应，夹在 [3.2fs, 5.4fs]。
        // 面板左边界取 bar_w - btn_panel_w，宽度又小于 btn_panel_w，所以任何窗口
        // 尺寸下都不会越过底栏右边缘。
        const float btn_col_w = std::max( fs * 3.2f, std::min( fs * 5.4f, bar_w * 0.16f ) );
        const float btn_panel_w = btn_col_w + fs * 0.3f;
        const float stat_w = std::max( fs * 8.0f,
                                       ( bar_w - btn_panel_w - fs * 2.0f ) / 3.0f );
        map &here = get_map();
        const auto vel = []( const double v ) {
            return static_cast<int>( convert_velocity( v, VU_VEHICLE ) );
        };
        units::volume total_cargo = 0_ml;
        units::volume free_cargo = 0_ml;
        for( vehicle_part *p : all ) {
            if( !p->info().has_flag( VPFLAG_CARGO ) ) {
                continue;
            }
            const vehicle_stack vs = veh->get_items( *p );
            total_cargo += vs.max_volume();
            free_cargo += vs.free_volume();
        }
        // 原版 count_durability 的 pct 是"损伤百分比"（越小越好）：
        //   100 * Σ max(base.damage, base.degradation) / Σ base.max_damage
        // 之前误用 hp/durability（越大越好）再套同一组阈值，满耐久的车会显示
        // beyond repair 红色——必须按原版口径重算。
        int damage_sum = 0;
        int max_damage_sum = 0;
        vehicle_part *most_damaged = nullptr;
        for( vehicle_part *p : all ) {
            damage_sum += std::max( p->get_base().damage(), p->get_base().degradation() );
            max_damage_sum += p->get_base().max_damage();
            // 原版 get_most_damaged_part 比的是 base.damage() 最大（veh_interact.cpp:1900-1915），
            // 不是损伤百分比；是否显示由下面的 damage_percent() 条件决定。
            if( p->get_base().damage() > 0 &&
                ( most_damaged == nullptr ||
                  p->get_base().damage() > most_damaged->get_base().damage() ) ) {
                most_damaged = p;
            }
        }
        // 可修件走原版同一套筛选：跳过 removed/不可修/修了会失飞行，并要求技能与
        // 材料齐备（veh_utils.cpp:64-99）。页面 13667 的"跳到可修件"也用的这个函数。
        // 缓存 0.2s，避免把这个全车扫描每帧重跑（见缓存变量处注释）。
        if( g_vehicle_repair_cache_veh != veh ||
            ImGui::GetTime() - g_vehicle_repair_cache_time > 0.2 ) {
            g_vehicle_repair_cache_veh = veh;
            g_vehicle_repair_cache_time = ImGui::GetTime();
            const vehicle_part *repairable = veh_utils::most_repairable_part( *veh, get_avatar() );
            g_vehicle_repair_cache_idx = repairable != nullptr ?
                                         static_cast<int>( veh->index_of_part( repairable ) ) : -1;
        }
        vehicle_part *most_repairable =
            g_vehicle_repair_cache_idx >= 0 && g_vehicle_repair_cache_idx < veh->part_count() ?
            &veh->part( g_vehicle_repair_cache_idx ) : nullptr;
        const int damage_pct = max_damage_sum > 0 ? 100 * damage_sum / max_damage_sum : 0;
        // 照原版 display_stats：状态是分档文字（like new/dented/battered/wrecked），
        // 入参是损伤百分比（越小越好），阈值取自 veh_interact.cpp:3077-3097。
        const std::string status = vehicle_status_text( damage_pct );
        // 轮胎状态照抄原版 wheel_state_description（static 函数不可直接调）。
        const bool is_boat = !veh->floating.empty();
        const bool is_land = !veh->wheelcache.empty() || !is_boat;
        const bool suf_land = veh->sufficient_wheel_config();
        const bool bal_land = veh->balanced_wheel_config( here );
        const bool suf_boat = veh->can_float( here );
        const float steer = veh->steering_effectiveness( here );
        std::string wheel_status;
        if( !suf_land && is_boat ) {
            wheel_status = _( "<color_light_red>disabled</color>" );
        } else if( !suf_land ) {
            wheel_status = _( "<color_light_red>lack</color>" );
        } else if( !bal_land ) {
            wheel_status = _( "<color_light_red>unbalanced</color>" );
        } else if( steer < 0 ) {
            wheel_status = _( "<color_light_red>no steering</color>" );
        } else if( steer < 0.033 ) {
            wheel_status = _( "<color_light_red>broken steering</color>" );
        } else if( steer < 0.5 ) {
            wheel_status = _( "<color_light_red>poor steering</color>" );
        } else {
            wheel_status = _( "<color_light_green>enough</color>" );
        }
        const std::string boat_status = suf_boat ? _( "<color_light_blue>floats</color>" ) :
                                        _( "<color_light_red>sinks</color>" );
        std::string wheel_line;
        if( is_boat && is_land ) {
            wheel_line = string_format( _( "Wheels/boat: %s/%s" ), wheel_status, boat_status );
        } else if( is_boat ) {
            wheel_line = string_format( _( "Boat: %s" ), boat_status );
        } else {
            wheel_line = string_format( _( "Wheels: %s" ), wheel_status );
        }

        // 第一列：行驶数据与总体状态。分支照原版 display_stats（veh_interact.cpp:2638-2713）：
        // 飞行器只显示空中数据；纯船不显示地面速度/加速；两栖（船+轮）两套都显示。
        const bool is_aircraft = veh->is_rotorcraft( here ) && veh->is_flying_in_air();
        ImGui::BeginGroup();
        if( is_aircraft ) {
            draw_markup_wrapped( string_format(
                                     _( "Air Safe/Top speed: <color_light_green>%3d</color>/<color_light_red>%3d</color> %s" ),
                                     vel( veh->safe_rotor_velocity( here, false ) ),
                                     vel( veh->max_rotor_velocity( here, false ) ),
                                     velocity_units( VU_VEHICLE ) ), stat_w );
            draw_markup_wrapped( string_format(
                                     _( "Air acceleration: <color_light_blue>%3d</color> %s/s" ),
                                     vel( veh->rotor_acceleration( here, false ) ),
                                     velocity_units( VU_VEHICLE ) ), stat_w );
        } else {
            if( is_land ) {
                draw_markup_wrapped( string_format(
                                         _( "Safe/Top speed: <color_light_green>%3d</color>/<color_light_red>%3d</color> %s" ),
                                         vel( veh->safe_ground_velocity( here, false ) ),
                                         vel( veh->max_ground_velocity( here, false ) ),
                                         velocity_units( VU_VEHICLE ) ), stat_w );
                draw_markup_wrapped( string_format(
                                         //~ /t means per turn
                                         _( "Acceleration: <color_light_blue>%3d</color> %s/s" ),
                                         vel( veh->ground_acceleration( here, false ) ),
                                         velocity_units( VU_VEHICLE ) ), stat_w );
            }
            if( is_boat ) {
                draw_markup_wrapped( string_format(
                                         _( "Water Safe/Top speed: <color_light_green>%3d</color>/<color_light_red>%3d</color> %s" ),
                                         vel( veh->safe_water_velocity( here, false ) ),
                                         vel( veh->max_water_velocity( here, false ) ),
                                         velocity_units( VU_VEHICLE ) ), stat_w );
                draw_markup_wrapped( string_format(
                                         //~ /t means per turn
                                         _( "Water acceleration: <color_light_blue>%3d</color> %s/s" ),
                                         vel( veh->water_acceleration( here, false ) ),
                                         velocity_units( VU_VEHICLE ) ), stat_w );
            }
        }
        draw_markup_wrapped( string_format( _( "Mass: <color_light_blue>%5.0f</color> %s" ),
                                            convert_weight( veh->total_mass( here ) ), weight_units() ),
                             stat_w );
        draw_markup_wrapped( string_format(
                                 _( "Cargo volume: <color_light_blue>%s</color> / <color_light_blue>%s</color> %s" ),
                                 format_volume( total_cargo - free_cargo ), format_volume( total_cargo ),
                                 volume_units_abbr() ), stat_w );
        draw_markup_wrapped( std::string( _( "Status: " ) ) + status, stat_w );
        draw_markup_wrapped( wheel_line, stat_w );
        ImGui::EndGroup();

        // 第二列：损伤与阻力。顺序/条件照原版 :2720-2794：同一件只打"损坏最重"一行，
        // 水阻/滚动阻力按船/陆分支，船再加吃水/干舷（clearance<=0 变红）。
        ImGui::SameLine( 0.0f, fs * 0.8f );
        ImGui::BeginGroup();
        if( most_damaged != nullptr && most_damaged->damage_percent() > 0.0 ) {
            const char *damaged_header = most_damaged == most_repairable ?
                                         _( "Most damaged:" ) : _( "Most damaged (can't repair):" );
            draw_markup_wrapped( std::string( damaged_header ) + " " +
                                 most_damaged->name(), stat_w );
        } else {
            ImGui::TextDisabled( "%s", _( "Most damaged:" ) );
        }
        if( most_repairable != nullptr && most_repairable != most_damaged ) {
            draw_markup_wrapped( std::string( _( "Needs repair:" ) ) + " " +
                                 most_repairable->name(), stat_w );
        } else if( most_repairable != nullptr ) {
            // 原版此处只占一行空白；页面同样留白，避免两列行数错位。
            ImGui::TextDisabled( "%s", "" );
        } else {
            ImGui::TextDisabled( "%s", _( "Needs repair:" ) );
        }
        draw_markup_wrapped( string_format( _( "Air drag:       <color_light_blue>%5.2f</color>" ),
                                            veh->coeff_air_drag() ), stat_w );
        if( is_boat ) {
            draw_markup_wrapped( string_format( _( "Water drag:     <color_light_blue>%5.2f</color>" ),
                                                veh->coeff_water_drag( here ) ), stat_w );
        }
        if( is_land ) {
            draw_markup_wrapped( string_format( _( "Rolling drag:   <color_light_blue>%5.2f</color>" ),
                                                veh->coeff_rolling_drag( here ) ), stat_w );
        }
        draw_markup_wrapped( string_format( _( "Static drag:    <color_light_blue>%5d</color>" ),
                                            units::to_watt( veh->static_drag( false ) ) ), stat_w );
        draw_markup_wrapped( string_format( _( "Offroad:        <color_light_blue>%4d</color>%%" ),
                                            static_cast<int>( veh->k_traction( here, veh->wheel_area() *
                                                    veh->average_offroad_rating() ) * 100 ) ), stat_w );
        if( is_boat ) {
            const double water_clearance = veh->water_hull_height( here ) - veh->water_draft( here );
            const char *draft_string = water_clearance > 0.0 ?
                                       _( "Draft/Clearance:<color_light_blue>%4.2f</color>m/<color_light_blue>%4.2f</color>m" ) :
                                       _( "Draft/Clearance:<color_light_blue>%4.2f</color>m/<color_light_red>%4.2f</color>m" );
            draw_markup_wrapped( string_format( draft_string, veh->water_draft( here ),
                                                water_clearance ), stat_w );
        }
        ImGui::EndGroup();

        // 第三列：燃料条（E...F 百分比），与原版 print_fuel_indicators 同口径
        ImGui::SameLine( 0.0f, fs * 0.8f );
        ImGui::BeginGroup();
        const std::vector<itype_id> fuels = veh->get_printable_fuel_types( here );
        for( const itype_id &fuel : fuels ) {
            const int cap = veh->fuel_capacity( here, fuel );
            const int left = veh->fuel_left( here, fuel );
            const int pct = cap > 0 ? left * 100 / cap : 0;
            const nc_color f_color = item::find_type( fuel )->color;
            draw_markup_wrapped(
                std::string( "<color_light_gray>E...F</color> " ) +
                colorize( string_format( "%3d%%", pct ), f_color ) + " - " +
                item::nname( fuel ), stat_w );
        }
        if( fuels.empty() ) {
            ImGui::TextDisabled( "%s", _( "No fuel." ) );
        }
        ImGui::EndGroup();

        // 右侧：全局动作按钮（对整车生效），不可用置灰。
        // 单列排布。6 个按钮比原来的两列高一倍，所以压一档行内边距，让整列仍能
        // 落在底栏高度之内（否则最后一个按钮会被 child 裁掉）。
        ImGui::SameLine( std::max( 0.0f, bar_w - btn_panel_w ) );
        ImGui::PushStyleVar( ImGuiStyleVar_FramePadding,
                             ImVec2( fs * 0.35f, fs * 0.16f ) );
        ImGui::BeginGroup();
        {
            auto enter_task = [&]( veh_task t ) {
                g_vehicle_mode = 2;
                g_vehicle_task = t;
                g_vehicle_task_sel = nullptr;
                g_vehicle_focus = 1;
                g_vehicle_error.clear();
                g_vehicle_install_info = nullptr;
            };
            // 底栏按钮同样吃原版门槛：动着的车不能加油/抽取/卸下/变形，缺软管不能抽取。
            const veh_gate gate_refill = vehicle_task_gate( veh_task::refill );
            const veh_gate gate_siphon = vehicle_task_gate( veh_task::siphon );
            const veh_gate gate_unload = vehicle_task_gate( veh_task::unload );
            const veh_gate gate_shape = vehicle_task_gate( veh_task::shape );
            auto global_btn = [&]( const char *txt, const char *uid, bool enabled,
                                   const veh_gate &gate, const std::function<void()> &on_click ) {
                const bool usable = enabled && !gate.blocked;
                ImGui::BeginDisabled( !usable );
                if( ImGui::Button( ( std::string( txt ) + "##" + uid ).c_str(),
                                   ImVec2( btn_col_w, 0.0f ) ) && usable ) {
                    on_click();
                }
                ImGui::EndDisabled();
                veh_gate_tooltip( gate );
            };
            // Repair/Mend/Crew 已提到中列页签（与概览/安装同级），底栏只留整车动作。
            global_btn( ui_txt( "Refill" ), "g_refill", has_refillable, gate_refill, [&] {
                enter_task( veh_task::refill );
            } );
            global_btn( ui_txt( "Siphon" ), "g_siphon", has_siphonable, gate_siphon, [&] {
                enter_task( veh_task::siphon );
            } );
            global_btn( ui_txt( "Unload" ), "g_unload", has_unload, gate_unload, [&] {
                g_vehicle_pending = veh_pending::unload;
                g_vehicle_pending_part = -1;
                g_vehicle_leave = true;
            } );
            // 原版 cant_do('p') 的 valid_target 是"当前格有部件"（cpart >= 0，
            // veh_interact.cpp:957-961）；空格上菜单项是灰的，变形没有可改的对象。
            global_btn( ui_txt( "Shape" ), "g_shape", tile_has_part, gate_shape, [&] {
                // 变形不能在帧内做：veh_interact::serialize_activity() 在 sel_cmd=='p'
                // 时会**同步调用** veh_shape(...).start()，那是个全屏阻塞 UI，在
                // ImGui 帧内部开它会把 BeginChild/EndGroup/BeginDisabled 的栈撕开
                // （Missing EndChild / EndGroup / EndDisabled / End / PopStyleColor）。
                // 走与 mend/refill/siphon/crew 同一个"关壳→跑→按原版语义收尾"路径。
                g_vehicle_pending = veh_pending::shape;
                g_vehicle_pending_part = -1;
                g_vehicle_leave = true;
            } );
        }
        ImGui::EndGroup();
        ImGui::PopStyleVar();
    }
    ImGui::EndChild();

    if( !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed( ImGuiKey_Tab ) ) {
        const bool backwards = ImGui::GetIO().KeyShift;
        g_vehicle_focus = ( g_vehicle_focus + ( backwards ? 2 : 1 ) ) % 3;
    }
}

void open_vehicle( vehicle &veh, const point_rel_ms &c )
{
    if( !enabled() ) {
        return;
    }
    g_vehicle = &veh;
    g_vehicle_c = c;
    g_vehicle_mount = -c;
    g_vehicle_abs = veh.pos_abs();
    g_vehicle_pending = veh_pending::none;
    g_vehicle_pending_part = -1;
    g_vehicle_label_edit_for = nullptr;
    g_vehicle_label_focus = false;
    g_vehicle_rename_editing = false;
    g_vehicle_rename_focus = false;
    g_vehicle_sel = nullptr;
    g_vehicle_part_focused = false;
    g_vehicle_mode = 0;
    g_vehicle_task = veh_task::none;
    g_vehicle_task_sel = nullptr;
    g_vehicle_task_sync = nullptr;
    g_vehicle_install_info = nullptr;
    g_vehicle_install_cat.clear();
    g_vehicle_install_filter.clear();
    g_vehicle_only_installable = false;
    g_vehicle_install_cache.clear();
    g_vehicle_install_cache_valid = false;
    g_vehicle_repair_cache_veh = nullptr;
    g_vehicle_repair_cache_idx = -1;
    g_vehicle_repair_cache_time = -1.0;
    g_vehicle_check_vpi = nullptr;
    g_vehicle_check_valid = false;
    g_vehicle_remove_check_part = nullptr;
    g_vehicle_remove_check_valid = false;
    g_vehicle_repair_check_part = nullptr;
    g_vehicle_repair_check_valid = false;
    g_vehicle_confirm_warn = veh_confirm_warn();
    g_vehicle_focus = 0;
    g_vehicle_leave = false;
    g_vehicle_error.clear();
    open_shell( hub::page::vehicle );
    g_vehicle = nullptr;
    g_vehicle_install_info = nullptr;
    g_vehicle_task_sel = nullptr;
}

void open_shell( hub::page initial_page )
{
    if( !ui_shell::enabled() ) {
        return;
    }
    g_shell_open = true;
    // A pending hotbar slot choice must not survive into the next shell open.
    g_hotbar_bind_wait = false;
    init_view_state();
    // 世界层拾取键 / 单元格菜单在关壳状态下请求"按这个格子打开背包"。
    if( g_pending_near_tile >= 0 ) {
        vs.near_src = view_state::nearby_src::tile;
        vs.near_tile = g_pending_near_tile;
        vs.near_scroll_src = static_cast<int>( vs.near_src );
        g_pending_near_tile = -1;
    }

    // ImGui keyboard navigation is enabled globally (cata_imgui.cpp) and consumes
    // arrows and Tab before the game's input layer sees them. The shell handles
    // those keys itself, so turn navigation off while it is open and restore it
    // afterwards.
    const ImGuiConfigFlags saved_nav = ImGui::GetIO().ConfigFlags;
    ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;

    // The third pane has no memory across sessions: every open starts from the
    // category view over all nine tiles (docs/20 §4.1). The one exception is the
    // reopen an activity triggers itself right after a drop/insert: the player did
    // not ask for a new view there, and snapping back to the category switch while
    // they are still working a tile reads as the pane losing its place.
    if( !g_reopen_after_activity ) {
        vs.near_src = view_state::nearby_src::category;
        vs.near_tile = 4;
        vs.near_slot = -1;
        vs.near_collapsed.clear();
        vs.near_slot_scroll[0] = vs.near_slot_scroll[1] = vs.near_slot_scroll[2] = 0.0f;
        vs.near_scroll_src = static_cast<int>( vs.near_src );
        vs.near_scroll_slot = vs.near_slot;
    }
    g_reopen_after_activity = false;
    vs.near_sel = 0;
    vs.near_top = false;
    vs.near_top_sel = 0;
    vs.near_top_back = 3;
    // Icon cursor starts on the root icon, matching the category view above.
    vs.icon_sel = -1;

    // Draw one clean frame before the panel registers with the UI manager.
    clear_bg_snapshot();
    clear_player_texture();
    g_bg_capture_pending = true;
    ui_manager::invalidate( rectangle<point>( point::zero, point( TERMX, TERMY ) ), true );
    ui_manager::redraw();

    shell_panel panel( initial_page );
    if( initial_page == hub::page::map ) {
        ui_shell::map_on_open();
    }
    panel.equip_collapsed = shell_options().equip_collapsed;
    // Actions that had to close the shell carry their messages here; show them
    // once on the reopened screen, where they are actually visible.
    panel.show_reopened_feedback();

    input_context ctxt( "UI_SHELL_INV" );
    ctxt.register_action( "UP" );
    ctxt.register_action( "DOWN" );
    ctxt.register_action( "LEFT" );
    ctxt.register_action( "RIGHT" );
    ctxt.register_action( "CONFIRM" );
    // Shell actions must be registered before QUIT: input_to_action returns the
    // first registered action bound to a key, and the global keymap also binds Q
    // to QUIT. Registering Q's drop action first keeps it from closing the shell.
    ctxt.register_action( "UI_SHELL_DROP" );
    ctxt.register_action( "UI_SHELL_DROP_ALL" );
    ctxt.register_action( "QUIT" );
    ctxt.register_action( "SELECT" );
    ctxt.register_action( "ANY_INPUT" );
    ctxt.register_action( "UI_SHELL_FOCUS_LEFT" );
    ctxt.register_action( "UI_SHELL_FOCUS_RIGHT" );
    ctxt.register_action( "UI_SHELL_NEXT_PAGE" );
    ctxt.register_action( "UI_SHELL_PREV_PAGE" );
    ctxt.register_action( "UI_SHELL_REORDER" );
    ctxt.register_action( "UI_SHELL_SORT_LAYER" );
    ctxt.register_action( "UI_SHELL_TOGGLE_EQUIP" );
    ctxt.register_action( "UI_SHELL_DRAG_MODE" );
    ctxt.register_action( "UI_SHELL_POCKET_DETAIL" );
    ctxt.register_action( "UI_SHELL_SORT" );
    ctxt.register_action( "UI_SHELL_FOCUS_FILTER" );
    // Craft page actions live on the shell context it actually polls (see
    // on_character only true for the character page), not on ctxt_char.
    ctxt.register_action( "UI_SHELL_CRAFT_CRAFTER" );
    ctxt.register_action( "UI_SHELL_CRAFT_MARK_READ" );
    ctxt.register_action( "UI_SHELL_USE" );
    ctxt.register_action( "UI_SHELL_CONTEXT" );
    ctxt.register_action( "UI_SHELL_QUANTITY" );
    ctxt.register_action( "UI_SHELL_CHANGE_SIDE" );
        ctxt.register_action( "UI_SHELL_COMPARE" );
    ctxt.register_action( "UI_SHELL_HIDE" );
    ctxt.register_action( "UI_SHELL_SAVE_DEFAULT" );
    ctxt.register_action( "UI_SHELL_ITEMS_DEFAULT" );
    // The crafting page reuses this context (same keybindings) and needs the
    // page/jump keys the inventory pane never asks for.
    ctxt.register_action( "PAGE_UP" );
    ctxt.register_action( "PAGE_DOWN" );
    ctxt.register_action( "HOME" );
    ctxt.register_action( "END" );

    // The character page has its own context: its keys (m / @ / s) must not be
    // registered on the inventory context, where they would steal item actions.
    input_context ctxt_char( "UI_SHELL_CHAR" );
    ctxt_char.register_action( "UP" );
    ctxt_char.register_action( "DOWN" );
    ctxt_char.register_action( "LEFT" );
    ctxt_char.register_action( "RIGHT" );
    ctxt_char.register_action( "CONFIRM" );
    ctxt_char.register_action( "QUIT" );
    // character_input() already handles paging keys; without these registrations
    // input_context() never returns them, so PgUp/PgDn/Home/End were dead.
    ctxt_char.register_action( "PAGE_UP" );
    ctxt_char.register_action( "PAGE_DOWN" );
    ctxt_char.register_action( "HOME" );
    ctxt_char.register_action( "END" );
    ctxt_char.register_action( "SELECT" );
    ctxt_char.register_action( "ANY_INPUT" );
    ctxt_char.register_action( "UI_SHELL_FOCUS_LEFT" );
    ctxt_char.register_action( "UI_SHELL_FOCUS_RIGHT" );
    ctxt_char.register_action( "UI_SHELL_NEXT_PAGE" );
    ctxt_char.register_action( "UI_SHELL_PREV_PAGE" );
        // Page-local shortcuts from keybindings.json: without registering them the
    // character page never receives the action string (U/G were dead until the
    // user reported it, 2026-11-25 08:29).
    ctxt_char.register_action( "UI_SHELL_USE_ITEM" );
    ctxt_char.register_action( "UI_SHELL_BODYGRAPH" );
    // Page-local actions for the rewritten character page. The vanilla action
    // names (SELECT_TRAIT_VARIANT / SWITCH_GENDER / CHANGE_PROFESSION_NAME) are
    // not registered: the page now owns single-key bindings that can be
    // customised from the modern UI's own Keys tab.
    ctxt_char.register_action( "UI_SHELL_TRAIT_VARIANT" );
    ctxt_char.register_action( "UI_SHELL_CUSTOMIZE" );
    ctxt_char.register_action( "UI_SHELL_STAT_UPGRADE" );
    ctxt_char.register_action( "UI_SHELL_ARMOR_SPRITE" );
    ctxt_char.register_action( "UI_SHELL_SPRITE" );
    ctxt_char.register_action( "UI_SHELL_SAFE_FUEL" );
    // Map entry points reused on the page: pressing p / [ / _ jumps to that
    // category (the map action ids are shared, docs/39 §4.3).
    ctxt_char.register_action( "pick_style" );
    ctxt_char.register_action( "mutations" );
    ctxt_char.register_action( "bionics" );
    ctxt_char.register_action( "PAGE_UP" );
    ctxt_char.register_action( "PAGE_DOWN" );
    ctxt_char.register_action( "HOME" );
    ctxt_char.register_action( "END" );
    ctxt_char.set_timeout( 16 );
    ctxt_char.on_mouse_move = []() {
        ui_manager::redraw();
    };

    // The map page owns the OVERMAP verbs: its keys (search, notes, overlays)
    // must not be registered on the inventory context, where they would steal
    // item actions. Tab/Shift+Tab stay with the shell and are read from ImGui.
    input_context ctxt_map( "OVERMAP" );
    ctxt_map.register_action( "UP" );
    ctxt_map.register_action( "DOWN" );
    ctxt_map.register_action( "LEFT" );
    ctxt_map.register_action( "RIGHT" );
    ctxt_map.register_action( "CONFIRM" );
    ctxt_map.register_action( "QUIT" );
    ctxt_map.register_action( "LEVEL_UP" );
    ctxt_map.register_action( "LEVEL_DOWN" );
    ctxt_map.register_action( "zoom_in" );
    ctxt_map.register_action( "zoom_out" );
    ctxt_map.register_action( "CENTER" );
    // The page's sidebar controls are reached through F + arrow keys + Enter.
    // Do not register the vanilla single-letter verbs here: otherwise e.g. f
    // still toggles fast scroll and collides with the focus-mode key.  Keep only
    // a small set of global map shortcuts: / search, ; look, M missions.
    ctxt_map.register_action( "SEARCH" );
    ctxt_map.register_action( "look" );
    ctxt_map.register_action( "MISSIONS" );
    ctxt_map.register_action( "ANY_INPUT" );
    ctxt_map.set_timeout( 16 );
    ctxt_map.on_mouse_move = []() {
        ui_manager::redraw();
    };

    // The input loop has to keep returning while ImGui owns text input.
    ctxt.set_timeout( 16 );
    // input_context absorbs continuous mouse motion, so repaint on every move;
    // otherwise dragging a window would only advance one frame at a time.
    ctxt.on_mouse_move = []() {
        ui_manager::redraw();
    };

    // Keyboard actions have no pointer origin, so their feedback floats from the
    // selected row. Capture the message count and anchor before the action, then
    // spawn whatever new Messages the action produced.
    auto run_keyboard_action = [&panel]( auto &&fn ) {
        const size_t before = Messages::size();
        const ImVec2 anchor = panel.keyboard_float_anchor();
        bool leave = false;
        fn( leave );
        panel.spawn_floaters( anchor, before );
        return leave;
    };

    // Page switching from ImGui's Tab needs an edge detector: the same press that
    // changed the page must not fire again on the next iteration, and a key held
    // since before the shell opened must not count.  KeyRepeat is not enough when
    // two frames land in the same millisecond (DeltaTime 0 keeps DownDuration 0).
    bool map_tab_prev_down = false;
    hub::page map_tab_prev_page = hub::page::inventory;

    while( !panel.should_close() ) {
        panel.apply_pending_sort();
        const bool popup_was_open =
            ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopupId );
        ui_manager::redraw();
        if( panel.should_close() ) {
            break;
        }
        {
            hub::page requested = hub::page::map;
            if( ui_shell::map_take_page_request( requested ) ) {
                panel.set_page( requested );
                continue;
            }
        }
        if( panel.page() == hub::page::map && ui_shell::map_close_requested() ) {
            break;
        }
        if( panel.page() == hub::page::construct && ui_shell::construct_has_pending() ) {
            break;
        }
        if( panel.page() == hub::page::faction && ui_shell::faction_has_pending() ) {
            break;
        }
        if( panel.page() == hub::page::vehicle && g_vehicle_leave ) {
            break;
        }
        bool queued_leave = false;
        panel.process_queued_context( queued_leave );
        if( queued_leave || panel.should_close() ) {
            break;
        }
        bool liquid_leave = false;
        panel.process_liquid_drop( liquid_leave );
        if( liquid_leave || panel.should_close() ) {
            break;
        }
        if( panel.pending_native ) {
            break;
        }
        const bool keyboard_context_open = panel.keyboard_context_popup_open;
        const bool on_character = panel.page() == hub::page::character;
        const bool on_map = panel.page() == hub::page::map;
        const bool map_tab_page_changed = panel.page() != map_tab_prev_page;
        map_tab_prev_page = panel.page();
        const bool map_tab_down = ImGui::IsKeyDown( ImGuiKey_Tab );
        if( on_map && !ImGui::GetIO().WantTextInput && map_tab_down &&
            !map_tab_prev_down && !map_tab_page_changed ) {
            const bool back = ImGui::GetIO().KeyShift;
            const hub::page from = panel.page();
            const hub::page to = hub::step( from, back ? -1 : 1 );
            panel.set_page( to );
            map_tab_prev_page = to;
            map_tab_prev_down = true;
            continue;
        }
        map_tab_prev_down = map_tab_down;
        std::string action = on_map ? ctxt_map.handle_input() :
                             ( on_character ? ctxt_char.handle_input() : ctxt.handle_input() );
        // 背包 context 把 e 绑给了 UI_SHELL_USE（使用物品）。模态菜单打开时那个动作没有意义，
        // e 应当是确认（docs/58 §4.7「E 的四处身份」）；键位页同理，e 进编辑/等待新键。
        if( action == "UI_SHELL_USE" &&
            ( keyboard_context_open || panel.show_sort_menu ||
              panel.page() != hub::page::inventory ) ) {
            action = "CONFIRM";
        }
        // The craft page starts crafting from its CONFIRM branch. E arrives
        // above through UI_SHELL_USE; F has no other job on that page and must
        // also confirm, so the same key that opens a menu can confirm it.
        if( panel.page() == hub::page::craft && !keyboard_context_open &&
            !panel.show_sort_menu && !ImGui::GetIO().WantTextInput ) {
            const input_event raw = ctxt.get_raw_input();
            if( ( raw.type == input_event_t::keyboard_char ||
                  raw.type == input_event_t::keyboard_code ) &&
                ( raw.get_first_input() == 'f' || raw.get_first_input() == 'F' ) ) {
                action = "CONFIRM";
            }
        }
        // While an ImGui text box (search filter) owns the keyboard, the page
        // must not also react to bound keys: "." would open the sort menu and
        // break the search. ImGui receives the characters on its own.
        if( ImGui::GetIO().WantTextInput &&
            !( panel.page() == hub::page::craft && ui_shell::craft_has_pending() ) ) {
            continue;
        }
        if( panel.hotbar_picker_open ) {
            const int picker_count = static_cast<int>( sizeof( hotbar_bind_labels ) /
                                                       sizeof( hotbar_bind_labels[0] ) );
            const input_event raw = ctxt.get_raw_input();
            const bool esc_key = raw.get_first_input() == 27;
            if( action == "QUIT" || esc_key ) {
                panel.hotbar_picker_open = false;
            } else if( action == "DOWN" ) {
                panel.hotbar_picker_sel = ( panel.hotbar_picker_sel + 1 ) % picker_count;
            } else if( action == "UP" ) {
                panel.hotbar_picker_sel =
                    ( panel.hotbar_picker_sel + picker_count - 1 ) % picker_count;
            } else if( action == "CONFIRM" ) {
                hotbar_picker_choose( panel, panel.hotbar_picker_sel );
            }
            continue;
        }
        if( g_hotbar_bind_wait ) {
            const input_event raw = ctxt.get_raw_input();
            const int ch = hotbar_bind_slot( raw );
            const bool esc_key = raw.type == input_event_t::keyboard_char &&
                                 raw.get_first_input() == 27;
            if( action == "QUIT" || esc_key ) {
                g_hotbar_bind_wait = false;
                add_msg( m_info, ui_txt( "Hotbar binding canceled." ) );
            } else if( ch >= 0 ) {
                hotbar_bind_commit( ch );
            } else if( raw.type == input_event_t::keyboard_char ||
                       raw.type == input_event_t::keyboard_code ) {
                g_hotbar_bind_wait = false;
                add_msg( m_info, ui_txt( "Hotbar binding canceled." ) );
            }
            continue;
        }
        if( panel.page() == hub::page::keys ) {
            if( panel.settings_key_pending.active ) {
                if( action == "QUIT" ) {
                    panel.settings_key_pending = key_pending_change();
                } else {
                    const input_event raw = ctxt.get_raw_input();
                    if( raw.type == input_event_t::keyboard_char ||
                        raw.type == input_event_t::keyboard_code ||
                        raw.type == input_event_t::gamepad ) {
                        key_pending_change pending = panel.settings_key_pending;
                        panel.settings_key_pending = key_pending_change();
                        apply_key_pending( pending, &raw, false );
                        panel.key_presets_loaded = false;
                        panel.rebuild_key_rows( true );
                    }
                }
                continue;
            }
            if( action == "QUIT" ) {
                break;
            } else if( action == "UP" ) {
                if( !panel.key_rows_.empty() ) {
                    panel.settings_key_sel_row = std::max( 0, panel.settings_key_sel_row - 1 );
                    panel.settings_key_sel_chip = 0;
                }
            } else if( action == "DOWN" ) {
                if( !panel.key_rows_.empty() ) {
                    panel.settings_key_sel_row = std::min(
                                                      static_cast<int>( panel.key_rows_.size() ) - 1,
                                                      panel.settings_key_sel_row + 1 );
                    panel.settings_key_sel_chip = 0;
                }
            } else if( action == "LEFT" ) {
                if( !panel.key_rows_.empty() ) {
                    panel.settings_key_sel_chip = std::max( 0, panel.settings_key_sel_chip - 1 );
                }
            } else if( action == "RIGHT" ) {
                if( !panel.key_rows_.empty() ) {
                    const key_row_view &row = panel.key_rows_[panel.settings_key_sel_row];
                    panel.settings_key_sel_chip = std::min(
                                                      std::max( 0, static_cast<int>( row.chips.size() ) - 1 ),
                                                      panel.settings_key_sel_chip + 1 );
                }
            } else if( action == "CONFIRM" ) {
                if( !panel.key_rows_.empty() ) {
                    const key_row_view &row = panel.key_rows_[panel.settings_key_sel_row];
                    if( !row.chips.empty() ) {
                        panel.begin_key_capture( panel.settings_key_sel_row,
                                                 panel.settings_key_sel_chip, false );
                    }
                }
            } else if( action == "ANY_INPUT" ) {
                const int ch = ctxt.get_raw_input().get_first_input();
                if( ch == '+' || ch == keycode::kp_plus ) {
                    if( !panel.key_rows_.empty() ) {
                        panel.begin_key_capture( panel.settings_key_sel_row, -1, true );
                    }
                } else if( ch == '-' || ch == keycode::kp_minus ) {
                    panel.remove_selected_key();
                }
            }
            continue;
        }
        if( keyboard_context_open ) {
            // The X menu is drawn as Selectables with an explicit cursor because
            // ImGui navigation is disabled while the shell is open. Swallow the
            // shell's own arrow handling and drive the menu here instead.
            const int count = static_cast<int>( panel.keyboard_context_actions.size() );
            const bool esc_key = ctxt.get_raw_input().get_first_input() == 27;
            if( action == "QUIT" || esc_key ) {
                panel.keyboard_context_close = true;
            } else if( action == "DOWN" ) {
                if( count > 0 ) {
                    panel.keyboard_context_sel = ( panel.keyboard_context_sel + 1 ) % count;
                }
            } else if( action == "UP" ) {
                if( count > 0 ) {
                    panel.keyboard_context_sel =
                        ( panel.keyboard_context_sel + count - 1 ) % count;
                }
            } else if( action == "CONFIRM" ) {
                if( panel.keyboard_context_sel >= 0 &&
                    panel.keyboard_context_sel < count ) {
                    panel.keyboard_context_actions[static_cast<size_t>(
                                                       panel.keyboard_context_sel )]();
                    panel.keyboard_context_close = true;
                }
            }
            continue;
        }
        if( panel.show_sort_menu ) {
            const int count = std::max( 1, static_cast<int>( panel.sort_options.size() ) );
            if( action == "UP" ) {
                panel.sort_menu_sel = ( panel.sort_menu_sel + count - 1 ) % count;
            } else if( action == "DOWN" ) {
                panel.sort_menu_sel = ( panel.sort_menu_sel + 1 ) % count;
            } else if( action == "CONFIRM" ) {
                if( !panel.sort_options.empty() ) {
                    const sort_option &opt = panel.sort_options[static_cast<size_t>(
                                                  panel.sort_menu_sel )];
                    panel.pending_sort = sort_spec{ opt.column, opt.default_desc };
                    panel.pending_sort_valid = true;
                }
                panel.show_sort_menu = false;
            } else if( action == "QUIT" || action == "UI_SHELL_SORT" ) {
                panel.show_sort_menu = false;
            } else if( action == "ANY_INPUT" ) {
                const int ch = ctxt.get_raw_input().get_first_input();
                if( ch >= '1' && ch <= '9' ) {
                    panel.sort_menu_sel = std::min( ch - '1', count - 1 );
                }
            }
            continue;
        }
        if( panel.show_settings ) {
            // The settings popup is modal: swallow navigation keys and let Esc
            // close only the popup, never the whole shell. The Close button is
            // handled by the popup's own p_open flag.
            if( panel.settings_key_pending.active ) {
                // Keys tab: the next keyboard/gamepad event becomes the new
                // binding. Mouse events are ignored, so clicking around while
                // the hint is up does not bind a mouse button.
                if( action == "QUIT" ) {
                    panel.settings_key_pending = key_pending_change();
                } else {
                    const input_event raw = on_map ? ctxt_map.get_raw_input() :
                                            ( on_character ? ctxt_char.get_raw_input() : ctxt.get_raw_input() );
                    if( raw.type == input_event_t::keyboard_char ||
                        raw.type == input_event_t::keyboard_code ||
                        raw.type == input_event_t::gamepad ) {
                        key_pending_change pending = panel.settings_key_pending;
                        panel.settings_key_pending = key_pending_change();
                        apply_key_pending( pending, &raw, false );
                        panel.key_presets_loaded = false;
                        panel.rebuild_key_rows( true );
                    }
                }
                continue;
            }
            if( panel.settings_tab == 2 ) {
                panel.rebuild_key_rows();
                input_event raw;
                bool have_raw = false;
                if( action != "QUIT" ) {
                    raw = on_map ? ctxt_map.get_raw_input() :
                          ( on_character ? ctxt_char.get_raw_input() : ctxt.get_raw_input() );
                    have_raw = true;
                }
                const int ch = have_raw ? raw.get_first_input() : 0;
                if( action == "QUIT" ) {
                    panel.show_settings = false;
                } else if( action == "UP" ) {
                    if( !panel.key_rows_.empty() ) {
                        panel.settings_key_sel_row = std::max( 0, panel.settings_key_sel_row - 1 );
                        panel.settings_key_sel_chip = 0;
                    }
                } else if( action == "DOWN" ) {
                    if( !panel.key_rows_.empty() ) {
                        panel.settings_key_sel_row = std::min(
                                                          static_cast<int>( panel.key_rows_.size() ) - 1,
                                                          panel.settings_key_sel_row + 1 );
                        panel.settings_key_sel_chip = 0;
                    }
                } else if( action == "LEFT" ) {
                    if( !panel.key_rows_.empty() ) {
                        panel.settings_key_sel_chip = std::max( 0, panel.settings_key_sel_chip - 1 );
                    }
                } else if( action == "RIGHT" ) {
                    if( !panel.key_rows_.empty() ) {
                        const key_row_view &row = panel.key_rows_[panel.settings_key_sel_row];
                        panel.settings_key_sel_chip = std::min(
                                                          std::max( 0, static_cast<int>( row.chips.size() ) - 1 ),
                                                          panel.settings_key_sel_chip + 1 );
                    }
                } else if( action == "CONFIRM" ) {
                    if( !panel.key_rows_.empty() ) {
                        const key_row_view &row = panel.key_rows_[panel.settings_key_sel_row];
                        if( !row.chips.empty() ) {
                            panel.begin_key_capture( panel.settings_key_sel_row,
                                                     panel.settings_key_sel_chip, false );
                        }
                    }
                } else if( ch == '+' || ch == keycode::kp_plus ) {
                    if( !panel.key_rows_.empty() ) {
                        panel.begin_key_capture( panel.settings_key_sel_row, -1, true );
                    }
                } else if( ch == '-' || ch == keycode::kp_minus ) {
                    panel.remove_selected_key();
                }
                continue;
            }
            if( action == "QUIT" ) {
                panel.show_settings = false;
            }
            continue;
        }

        if( panel.show_liquid_confirm ) {
            if( action == "QUIT" ) {
                panel.show_liquid_confirm = false;
                panel.liquid_confirm_op = operation();
                panel.liquid_confirm_items.clear();
                panel.footer = ui_txt( "Canceled" );
            } else if( action == "CONFIRM" ) {
                panel.liquid_confirm_go = true;
                panel.show_liquid_confirm = false;
            }
            continue;
        }
        if( panel.show_reload_picker ) {
            const int count = static_cast<int>( panel.reload_options.size() );
            if( action == "QUIT" ) {
                panel.show_reload_picker = false;
            } else if( action == "DOWN" && count > 0 ) {
                panel.reload_picker_sel = ( panel.reload_picker_sel + 1 ) % count;
            } else if( action == "UP" && count > 0 ) {
                panel.reload_picker_sel = ( panel.reload_picker_sel + count - 1 ) % count;
            } else if( action == "CONFIRM" && count > 0 ) {
                const item::reload_option &opt =
                    panel.reload_options[static_cast<size_t>( panel.reload_picker_sel )];
                panel.queued_ctx = shell_panel::queued_context{};
                panel.queued_ctx.kind = shell_panel::queued_kind::reload;
                panel.queued_ctx.loc = opt.target;
                panel.queued_ctx.items.push_back( opt.ammo );
                panel.queued_ctx.quantity = 0;
                panel.show_reload_picker = false;
            }
            continue;
        }
        if( panel.show_quantity ) {
            continue;
        }
        if( panel.show_detail ) {
            // The details window is modal for the mouse; Esc closes it instead of
            // the whole shell, matching the quantity dialog.
            if( action == "QUIT" ) {
                panel.show_detail = false;
            }
            continue;
        }
        if( panel.show_sort_menu || popup_was_open ||
            ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopupId ) ) {
            continue;
        }

        if( action == "UI_SHELL_NEXT_PAGE" || action == "UI_SHELL_PREV_PAGE" ) {
            const hub::page from = panel.page();
            const hub::page to = hub::step( from,
                                            action == "UI_SHELL_NEXT_PAGE" ? 1 : -1 );
            DebugLog( D_INFO, D_GAME ) << "ui_shell: page switch " << action
                                       << " " << hub::name( from ) << " -> " << hub::name( to );
            panel.set_page( to );
            continue;
        }
        if( panel.page() != hub::page::inventory ) {
            if( panel.page() == hub::page::character ) {
                if( ui_shell::character_input( action, ctxt_char.get_raw_input().get_first_input() ) ==
                        ui_shell::char_input::close_shell ) {
                    break;
                }
                continue;
            }
            if( panel.page() == hub::page::craft ) {
                if( ui_shell::craft_input( action ) == ui_shell::char_input::close_shell ) {
                    break;
                }
                continue;
            }
            if( panel.page() == hub::page::construct ) {
                if( ui_shell::construct_input( action ) ==
                    ui_shell::char_input::close_shell ) {
                    break;
                }
                continue;
            }
            if( panel.page() == hub::page::mission ) {
                if( ui_shell::mission_input( action ) ==
                    ui_shell::char_input::close_shell ) {
                    break;
                }
                continue;
            }
            if( panel.page() == hub::page::help ) {
                if( ui_shell::help_input( action ) ==
                    ui_shell::char_input::close_shell ) {
                    break;
                }
                continue;
            }
            if( panel.page() == hub::page::faction ) {
                if( ui_shell::faction_input( action ) ==
                    ui_shell::char_input::close_shell ) {
                    break;
                }
                continue;
            }
            if( panel.page() == hub::page::map ) {
                if( ui_shell::map_input( action, ctxt_map.get_raw_input().get_first_input() ) ==
                    ui_shell::char_input::close_shell ) {
                    break;
                }
                continue;
            }
            if( action == "QUIT" ) {
                break;
            }
            continue;
        }

        if( panel.request_primary ) {
            panel.request_primary = false;
            bool leave = false;
            panel.do_primary( leave );
            if( leave ) {
                break;
            }
            continue;
        }
        if( panel.drop.pending ) {
            panel.drop.pending = false;
            operation op;
            panel.build_operation_from_drop( panel.drop, op );
            if( op.k != operation::kind::none ) {
                bool leave = false;
                if( panel.execute( op, leave ) && panel.drop.src_selected ) {
                    // Rows were rebuilt after the move; keeping row-index based
                    // highlights would paint unrelated items.
                    panel.selection.clear();
                    panel.sel_anchor = -1;
                }
                if( leave ) {
                    break;
                }
            }
            continue;
        }

        if( action == "QUIT" ) {
            break;
        } else if( action == "CONFIRM" ) {
            if( run_keyboard_action( [&]( bool &leave ) {
                panel.do_transfer( leave );
            } ) ) {
                break;
            }
        } else if( action == "UP" || action == "DOWN" ) {
            const int delta = action == "UP" ? -1 : 1;
            panel.move_selection( delta, ImGui::GetIO().KeyShift );
        } else if( action == "UI_SHELL_FOCUS_LEFT" || action == "UI_SHELL_FOCUS_RIGHT" ||
                   action == "LEFT" || action == "RIGHT" ) {
            // Page navigation is W/A/S/D; LEFT/RIGHT are the A/D actions.  The
            // older UI_SHELL_FOCUS_* names stay as aliases for custom binds.
            const bool right = action == "RIGHT" || action == "UI_SHELL_FOCUS_RIGHT";
            panel.step_focus( right ? 1 : -1 );
        } else if( action == "UI_SHELL_REORDER" ) {
            if( panel.carrying ) {
                // Second press of +: the cursor is now the destination.
                if( run_keyboard_action( [&]( bool &leave ) {
                    panel.place_carry( leave );
                } ) ) {
                    break;
                }
            } else if( panel.lifted >= 0 ) {
                if( run_keyboard_action( [&]( bool &leave ) {
                    panel.drop_lifted( leave );
                } ) ) {
                    break;
                }
                panel.reorder_mode = panel.lifted >= 0;
            } else if( vs.focus == pane::equip ) {
                const equip_row *e = panel.current_equip();
                if( e != nullptr ) {
                    panel.lifted = e->worn_index;
                    panel.reorder_mode = true;
                    panel.set_focus( pane::equip );
                    panel.footer = string_format(
                                       ui_txt( "Lifted %s: use ↑↓ to choose a target, then press + to place it under the target" ),
                                       e->name_plain );
                } else {
                    panel.footer = ui_txt( "Press + on an equipment row to lift an item" );
                }
            } else {
                // Any other column: pick the row up and let the player carry it to
                // another column (←/→) or another row (↑↓) before pressing + again.
                panel.start_carry();
            }
        } else if( action == "UI_SHELL_SORT_LAYER" ) {
            if( run_keyboard_action( [&]( bool &leave ) {
                    panel.do_context_action( "sort_layer", leave );
                } ) ) {
                break;
            }
        } else if( action == "UI_SHELL_TOGGLE_EQUIP" ) {
            panel.equip_collapsed = !panel.equip_collapsed;
            shell_options().equip_collapsed = panel.equip_collapsed;
            save_shell_options();
        } else if( action == "UI_SHELL_DRAG_MODE" ) {
            vs.whole_mode = !vs.whole_mode;
            shell_options().whole_mode = vs.whole_mode;
            save_shell_options();
            panel.footer = vs.whole_mode ? ui_txt( "Move all: rows and containers move whole" ) :
                           ui_txt( "Move one: stacks and containers move a single item" );
        } else if( action == "UI_SHELL_POCKET_DETAIL" ) {
            vs.pocket_detail = !vs.pocket_detail;
            shell_options().pocket_detail = vs.pocket_detail;
            save_shell_options();
            panel.rebuild();
            panel.footer = vs.pocket_detail ? ui_txt( "Pocket detail: on (both columns synced)" ) :
                           ui_txt( "Pocket detail: off" );
        } else if( action == "UI_SHELL_FOCUS_FILTER" ) {
            panel.want_filter_focus = true;
            panel.footer = ui_txt( "Search field focused: type directly; click the list to leave search" );
        } else if( action == "UI_SHELL_SORT" ) {
            panel.open_sort_menu();
            ui_manager::redraw();
        } else if( action == "UI_SHELL_USE" ) {
            if( run_keyboard_action( [&]( bool &leave ) {
                panel.do_primary( leave );
            } ) ) {
                break;
            }
        } else if( action == "UI_SHELL_CONTEXT" ) {
            panel.open_focused_context_menu();
        } else if( action == "UI_SHELL_DROP" || action == "UI_SHELL_DROP_ALL" ) {
            if( run_keyboard_action( [&]( bool &leave ) {
                panel.drop_focused( leave );
            } ) ) {
                break;
            }
        } else if( action == "UI_SHELL_QUANTITY" ) {
            panel.open_quantity_dialog();
        } else if( action == "UI_SHELL_COMPARE" ) {
            if( run_keyboard_action( [&]( bool &leave ) {
                    panel.do_context_action( "compare", leave );
                } ) ) {
                break;
            }
        } else if( action == "UI_SHELL_CHANGE_SIDE" || action == "UI_SHELL_HIDE" ) {
            if( run_keyboard_action( [&]( bool &leave ) {
                    panel.do_context_action(
                        action == "UI_SHELL_CHANGE_SIDE" ? "change_side" : "hide", leave );
                } ) ) {
                break;
            }
        } else if( action == "UI_SHELL_SAVE_DEFAULT" ) {
            shell_options().whole_mode = vs.whole_mode;
            shell_options().pocket_detail = vs.pocket_detail;
            shell_options().equip_collapsed = panel.equip_collapsed;
            save_shell_options();
            panel.footer = ui_txt( "Saved current layout as default" );
        } else if( action == "UI_SHELL_ITEMS_DEFAULT" ) {
            vs.contents_sort = sort_spec();
            vs.nearby_sort = sort_spec();
            vs.pocket_detail = false;
            vs.whole_mode = true;
            shell_options().whole_mode = true;
            shell_options().pocket_detail = false;
            save_shell_options();
            // F10 also restores the default window rect, so a bad drag cannot strand the panel.
            forget_manual_bounds();
            forget_column_ratios();
            forget_icon_layout();
            forget_avatar_height();
            forget_avatar_position();
            reset_column_state( g_contents_columns );
            reset_column_state( g_nearby_columns );
            g_contents_name_units = 0.0f;
            g_nearby_name_units = 0.0f;
            remember_column_state();
            panel.mark_resized();
            panel.rebuild();
            panel.footer = ui_txt( "Restored default layout" );
        } else if( action == "ANY_INPUT" ) {
            const input_event &raw = ctxt.get_raw_input();
            const std::string desc = raw.long_description();
            if( desc == "CTRL+D" || desc == "CTRL+d" ) {
                panel.open_quantity_dialog();
            } else if( desc == "D" ) {
                bool leave = false;
                panel.drop_focused( leave );
                if( leave ) {
                    break;
                }
            } else {
                panel.apply_digit( raw.get_first_input() );
            }
        }
    }

    // The last hovered splitter may have left the resize cursor behind.
    apply_shell_mouse_cursor( ImGuiMouseCursor_Arrow );
    ctxt.on_mouse_move = nullptr;
    ctxt_char.on_mouse_move = nullptr;
    if( panel.page() == hub::page::construct ) {
        ui_shell::construct_page_leave();
    }
    if( panel.page() == hub::page::faction ) {
        ui_shell::faction_run_pending();
    }
    panel.save_session();
    clear_bg_snapshot();
    clear_player_texture();
    ui_shell::map_release();
    g_shell_open = false;
    // Restore whatever ImGui navigation setting we found on entry.
    ImGui::GetIO().ConfigFlags = saved_nav;
    // The shell has closed; it is now safe for an action that owns the original
    // screen (reload prompt, insertion menu, ...) to run underneath the map.
    if( !panel.pending_item_action.empty() && g ) {
        // Do not run the action here: open_shell still owns an ImGui window
        // adaptor, so a native target picker or healing menu would be drawn
        // underneath this panel and the mouse would stay captured by it. Queue
        // the action on uistate.open_menu, which handle_action() runs after the
        // whole UI stack has unwound.
        const std::string action = panel.pending_item_action;
        const item_location loc = panel.pending_item_action_loc;
        const bool reopen = g_reopen_after_activity;
        uistate.open_menu = [action, loc, reopen]() {
            const size_t before = Messages::size();
            if( g && loc && loc.get_item() != nullptr ) {
                g->inventory_item_action( loc, action );
            }
            const size_t after = Messages::size();
            if( after > before ) {
                const auto recent = Messages::recent_messages(
                                        std::min<size_t>( after - before, 3 ) );
                g_reopened_feedback.clear();
                for( auto it = recent.rbegin(); it != recent.rend(); ++it ) {
                    const std::string text = remove_color_tags( it->second );
                    if( !text.empty() ) {
                        g_reopened_feedback.push_back( text );
                    }
                }
            }
            // A native screen opened by the action (target picker, healing menu) may
            // replace uistate.open_menu while it runs. Restore the reopen callback only
            // when the action was explicitly marked as returning to the shell.
            if( reopen ) {
                uistate.open_menu = []() {
                    ui_shell::open_inventory();
                };
            }
        };
    }
    if( panel.page() == hub::page::character ) {
        // Footer entries open an original screen; queue it and reopen the page
        // afterwards so the player lands back where they left.
        const std::string native = ui_shell::character_take_native();
        if( !native.empty() ) {
            uistate.open_menu = [native]() {
                avatar &u = get_avatar();
                if( native == "morale" ) {
                    u.disp_morale();
                } else if( native == "medical" ) {
                    u.disp_medical();
                } else if( native == "bodygraph" ) {
                    display_bodygraph( u );
                } else if( native == "use" ) {
                    ui_shell::character_use_pending();
                } else if( native == "armor_sprite" ) {
                    character_change_armor_sprite( u );
                } else if( native.rfind( "mutate:", 0 ) == 0 ) {
                    // Activation/deactivation EOCs may open a dialogue; they run
                    // here so the window is not covered by the character page.
                    const trait_id mut( native.substr( 7 ) );
                    const auto found = u.cached_mutations.find( mut );
                    if( u.has_trait( mut ) ) {
                        if( found != u.cached_mutations.end() && found->second.powered ) {
                            u.deactivate_mutation( mut );
                        } else {
                            u.activate_mutation( mut );
                        }
                    }
                } else if( native.rfind( "bionic:", 0 ) == 0 ) {
                    const int index = std::atoi( native.c_str() + 7 );
                    if( index >= 0 && index < u.num_bionics() ) {
                        bionic &bio = u.bionic_at_index( index );
                        if( bio.powered ) {
                            u.deactivate_bionic( bio );
                        } else {
                            u.activate_bionic( bio );
                        }
                    }
                } else if( native.rfind( "upgrade:", 0 ) == 0 ) {
                    u.upgrade_stat_prompt(
                        static_cast<character_stat>( std::atoi( native.c_str() + 8 ) ) );
                }
                uistate.open_menu = []() {
                    ui_shell::open_character();
                };
            };
        }
    }
    if( panel.page() == hub::page::construct ) {
        // The variant is a pointer into the finalized construction table, so it
        // stays valid; the build itself must run after this UI stack unwinds.
        const construction *con = nullptr;
        tripoint_bub_ms pos;
        if( ui_shell::construct_take_pending( con, pos ) ) {
            uistate.open_menu = [con, pos]() {
                if( con != nullptr && g->warn_player_maybe_anger_local_faction( true ) ) {
                    place_construction_at( *con, pos );
                }
                uistate.open_menu = []() {
                    ui_shell::open_construct();
                };
            };
        }
    }
    if( panel.page() == hub::page::craft ) {
        // Starting a craft must happen after this ImGui stack unwinds: the
        // component pickers are native screens and ACT_CRAFT needs its own
        // activity UI.  The queued callback also restores the page after the
        // activity ends, with the selection/search/batch state untouched.
        std::string recipe;
        int crafter = -1;
        int batch = 1;
        if( ui_shell::craft_take_pending( recipe, batch, crafter ) ) {
            uistate.open_menu = [recipe, batch, crafter]() {
                avatar &me = get_avatar();
                Character *who = &me;
                if( crafter > 0 && crafter != me.getID().get_value() ) {
                    npc *n = g->find_npc( character_id( crafter ) );
                    if( n != nullptr ) {
                        who = n;
                    }
                }
                who->make_craft( recipe_id( recipe ), batch );
                uistate.open_menu = []() {
                    ui_shell::open_craft();
                };
            };
        }
    }
    if( panel.page() == hub::page::vehicle && g_vehicle_pending != veh_pending::none ) {
        // 载具页的 mend/refill/siphon/crew/unload 是原版阻塞子模态（uilist /
        // inv_map_splice / liquid_handler），不能在 ImGui 帧里跑。按 construct/
        // faction/craft 的同一套做法：关壳后经 uistate.open_menu 跑原生，再重开
        // 载具页。refill 会产生活动，进入活动即离场，不重开。
        const veh_pending kind = g_vehicle_pending;
        const int part_idx = g_vehicle_pending_part;
        const tripoint_abs_ms abs = g_vehicle_abs;
        const point_rel_ms open_c = g_vehicle_c;
        g_vehicle_pending = veh_pending::none;
        g_vehicle_pending_part = -1;
        uistate.open_menu = [kind, part_idx, abs, open_c]() {
            const optional_vpart_position ovp = get_map().veh_at( get_map().get_bub( abs ) );
            if( !ovp ) {
                return;
            }
            vehicle &veh = ovp->vehicle();
            // 原版语义：mend/unload 做完就关闭载具屏（sel_cmd='q' / do_unload 返回 true），
            // siphon/crew 不设 sel_cmd、留在屏内，refill 选到物品后进入活动即离场。
            // 这里只在"原本会留在屏内"时才重开载具页。
            bool reopen = false;
            switch( kind ) {
                case veh_pending::mend:
                    if( part_idx >= 0 && part_idx < veh.part_count() ) {
                        veh_interact::mend_part( get_map(), veh, open_c, veh.part( part_idx ) );
                    }
                    break;
                case veh_pending::refill: {
                    reopen = true;
                    if( part_idx >= 0 && part_idx < veh.part_count() ) {
                        player_activity act = veh_interact::refill_activity( get_map(), veh,
                                              open_c, veh.part( part_idx ) );
                        if( act ) {
                            get_avatar().assign_activity( act );
                            get_avatar().set_moves( 0 );
                            reopen = false;
                        }
                    }
                    break;
                }
                case veh_pending::siphon:
                    reopen = true;
                    if( part_idx >= 0 && part_idx < veh.part_count() ) {
                        veh_interact::siphon_part( get_map(), veh, open_c, veh.part( part_idx ) );
                    }
                    break;
                case veh_pending::crew:
                    reopen = true;
                    if( part_idx >= 0 && part_idx < veh.part_count() ) {
                        veh_interact::assign_crew_part( get_map(), veh, open_c, veh.part( part_idx ) );
                    }
                    break;
                case veh_pending::unload:
                    veh_interact::unload_fuel( get_map(), veh );
                    break;
                case veh_pending::shape: {
                    // 原版 case 'p' 在 do_main_loop 里置 sel_cmd 后就 return，由 run()
                    // 末尾 serialize_activity() 当场弹出 veh_shape；这里等价：关壳之后
                    // 再调，拿到的是变形成功后要执行的活动。变形屏不重开载具页。
                    player_activity act = veh_interact::shape_activity( get_map(), veh, open_c );
                    if( act ) {
                        get_avatar().assign_activity( act );
                        get_avatar().set_moves( 0 );
                    }
                    reopen = false;
                    break;
                }
                default:
                    break;
            }
            if( reopen ) {
                uistate.open_menu = [abs, open_c]() {
                    const optional_vpart_position rvp =
                        get_map().veh_at( get_map().get_bub( abs ) );
                    if( rvp ) {
                        ui_shell::open_vehicle( rvp->vehicle(), open_c );
                    }
                };
            }
        };
    }
    if( panel.pending_native ) {
        hub::go( panel.page() );
    }
}

void open_inventory()
{
    open_shell( hub::page::inventory );
}

void open_inventory_at( const tripoint_bub_ms &cell )
{
    // 附近栏最小单位是 3x3 的相对格，不是世界坐标：先折算成 0..8 的档位。
    const tripoint_rel_ms delta = cell - get_avatar().pos_bub();
    const int idx = ( delta.raw().y + 1 ) * 3 + ( delta.raw().x + 1 );
    g_pending_near_tile = ( idx >= 0 && idx < 9 ) ? idx : -1;
    open_shell( hub::page::inventory );
}

void open_character()
{
    open_shell( hub::page::character );
}

void open_craft()
{
    ui_shell::craft_on_open();
    open_shell( hub::page::craft );
}

void open_key_settings()
{
    if( !ui_shell::enabled() ) {
        return;
    }
    open_shell( hub::page::keys );
}

} // namespace ui_shell

#endif // TILES

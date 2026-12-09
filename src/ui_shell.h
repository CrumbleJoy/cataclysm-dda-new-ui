#ifndef CATA_SRC_UI_SHELL_H
#define CATA_SRC_UI_SHELL_H

#include <optional>

#include "coordinates.h"
#include <string>

#include "coords_fwd.h"
#include "ui_hub.h"

struct construction;
class vehicle;

enum action_id : int;

/** Tiles-only ImGui shell entry points. */
namespace ui_shell
{

bool enabled();
/** True while the shell page loop owns the screen. */
bool shell_open();
/** Set the SDL cursor used by the shell and HUD (ImGuiMouseCursor as int). */
void apply_mouse_cursor( int cursor );
/** Draw the HUD log above the shell page (passive: mouse goes through). */
void draw_hud_log();

/** World cell under the mouse.  Source of the hover tooltip (docs/56); the HUD
 *  pass draws it as an ImGui overlay.  Empty when the mouse is off the map or a
 *  menu/action took over. */
void set_hover_tile( const std::optional<tripoint_bub_ms> &cell );

// 射击页（docs/58 §5）：引擎侧只负责把已经算好的数据交过来，壳侧只渲染。
struct shot_mode_row {
    std::string name;
    std::string hotkey;
    int hit = 0;    // 命中（三档之和）
    int crit = 0;   // 暴击
    int graze = 0;  // 擦伤
    int moves = 0;  // AP
    bool selected = false;
    bool is_default = false;
};

struct shot_target_info {
    bool valid = false;
    tripoint_bub_ms pos;
    std::string name;
    int hp = 0;
    int hp_max = 0;
    int dist = 0;
    std::string attitude;  // 敌对 / 中立 / 友方
    bool sees_you = false;
};

struct shot_page_data {
    std::string weapon_name;
    std::string fire_mode;
    std::string ammo;
    int range = 0;
    int damage = 0;
    // 0 = none, 1 = low, 2 = medium, 3 = high.  Translated on the shell side, since
    // the game text for "High" is a mood word, not a recoil level.
    int recoil_level = 0;
    // 武器有多种射击模式时页面上的「开火模式」是按钮（点击循环）。
    bool multi_mode = false;
    std::vector<shot_mode_row> modes;
    shot_target_info target;
};

// F1 详情窗：引擎按需算好，壳只排版（docs/58 §5）。
struct shot_protect_row {
    std::string part;
    std::vector<int> values;
};

struct shot_detail_data {
    std::string name;
    std::string kind;
    int hp = 0;
    int hp_max = 0;
    int dist = 0;
    std::string attitude;
    bool sees_you = false;
    int speed = 0;
    int dodge = 0;
    int hit = 0;
    bool per_part = false;
    std::vector<std::string> types;
    std::vector<shot_protect_row> protect;
    std::string wielded;
    std::vector<std::string> gear;
};

void set_shot_detail_data( const std::optional<shot_detail_data> &data );
std::optional<shot_detail_data> shot_detail_data_now();

void set_shot_page( const std::optional<shot_page_data> &data );
// 页面关闭时把矩形和悬停状态一起清掉，否则世界层会一直以为鼠标在页面上。
void clear_shot_page();

// 页面上的点击回传给引擎：选中的瞄准档（按 shot_page_data::modes 的下标）。
void set_shot_command( int mode_index );
std::optional<int> take_shot_command();
// 页面上点「开火模式」：让引擎循环一次武器射击模式（等价原版 SELECT_FIRE_MODE）。
// 返回自上次取走后的点击次数，引擎按次数循环。
int take_shot_cycle_mode();
// 这次点击被页面吃掉了，世界层不要再把它当成"点地图"。
void note_shot_click();
// 鼠标此刻是否压在射击页面板上；世界层据此忽略那次点击。
void set_shot_hover( bool on );
bool shot_hover();

// 射击页面板的屏幕矩形（每帧由壳更新）。SDL 泵按事件当时的鼠标坐标查询，
// 不依赖 ImGui 的 WantCaptureMouse（它在 NewFrame 时按上一帧算，天生慢一拍）。
struct shot_rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};
void set_shot_rects( const std::vector<shot_rect> &rects );
bool shot_pointer_on( float x, float y );

// 面板可点区域：id + 矩形。draw_shot_page 每帧登记，SDL 泵按事件坐标命中后直接执行。
struct shot_region {
    int id = 0;
    shot_rect rect;
};
void set_shot_regions( const std::vector<shot_region> &regions );
// 在 SDL 泵里调用：x,y 是窗口坐标。返回 true 表示这次点击属于页面。
bool shot_panel_press( float x, float y );
bool shot_panel_drag( float x, float y );
// 松开左键时结束滑条拖动。
void shot_slider_release();
// 瞄准完成度（0–100），可带一位小数：原版三档要 97.5 才能精确落到 2.5% 散布阈值。
double shot_aim_pct();
// 世界层右键（含 Ctrl 强制）把点中的格子交给下一次进入射击页的初始目标。
void set_pending_aim( const tripoint_bub_ms &cell );
bool take_pending_aim( tripoint_bub_ms &cell );
void toggle_shot_detail();
void toggle_shot_settings();
bool shot_settings();
bool shot_detail();
void set_shot_slider( float x, float y, float w, float h );
extern bool g_shot_left_open;
extern bool g_shot_right_open;
bool take_shot_click();
std::optional<shot_page_data> shot_page();
/** Mark that the world input loop still owns the hover; a modal that runs its own
 *  loop never calls this, which is what hides the tooltip behind menus. */
void touch_hover_live();
/** True only while game::handle_mouseview() is blocked in its input call.  The
 *  idle pump uses this to avoid reviving the tooltip while a menu polls input. */
void set_hover_waiting( bool waiting );
bool hover_waiting();
/** True while the world loop has checked in recently (short lease, not one-shot:
 *  a single input iteration can issue several HUD passes). */
bool hover_live();
/** True while the pointer sits on a HUD module (no tooltip, no redraw for it). */
bool hover_blocked();
/** True when the tooltip was drawn last frame. */
bool tooltip_visible();
std::optional<tripoint_bub_ms> hover_tile();

void open_inventory();

/** Open the inventory page with the nearby pane rooted at one map cell instead
 *  of the category view.  Shared by the world-layer pickup key and the cell
 *  menu (docs/58 §4.2). */
void open_inventory_at( const tripoint_bub_ms &cell );

/** Character page (the "@" screen).  Shares the window chrome and the top tab
 *  bar with the inventory page; the body is drawn by ui_shell_char.cpp. */
void open_character();

/** Crafting page ("&").  Keeps its own selection/search/batch state across
 *  close and reopen, because a finished craft returns to the same page. */
void open_craft();

/** Open the shell with the settings popup on its Keys tab. */
void open_key_settings();

void open_shell( hub::page initial_page );

/** Result of a key press on the character page. */
enum class char_input {
    none,
    close_shell,
};

/** Map page ("m").  The overmap is rendered into a texture and shown under the
 *  page chrome; the right rail carries the cursor details (docs/40). */
void open_map();
/** Open the map page focused on a specific overmap cell (debug hand-off return). */
void open_map_at( const tripoint_abs_omt &focus );
/** Ask the already-open shell to switch to the map at this cell, and return to
 *  the mission page when the map closes with Esc (mission "Show on map"). */
void request_map_at( const tripoint_abs_omt &focus );
/** Initialise the map page state without opening a new shell (page switching). */
void map_on_open();
void draw_map_page();
char_input map_input( const std::string &action, int raw = -1 );
/** True once a page control (travel confirm / debug hand-off) asked to close. */
bool map_close_requested();
/** Take a pending in-shell page switch requested by a map button (mission tab). */
bool map_take_page_request( hub::page &page );
/** Drop the cached overmap texture (page leave / shell close). */
void map_release();

/** Draw the character page into the current ImGui window. */
void draw_character_page();

/** First-open initialisation (focus on the body table).  The state survives
 *  page switches, so this only runs once per session. */
void character_begin_if_needed();

/** Route one action to the character page. */
char_input character_input( const std::string &action, int raw = -1 );

/** Map entry points for the character page (_ / [ / p).  Returns true when the
 *  action was claimed, opening the page on the matching category. */
bool character_route_action( const std::string &action );

/** Crafting page: draw body / route one action / take a queued craft.
 *  The queued recipe is handed back to the game after the shell closes, then
 *  the page is reopened when the activity ends (docs/27 §12). */
void draw_craft_page();
char_input craft_input( const std::string &action );
bool craft_take_pending( std::string &recipe, int &batch, int &crafter_id );
/** Called when the page is (re)opened so inventory/availability is recomputed
 *  — after a craft the inventory has changed but the selection state is kept. */
void craft_on_open();
/** True when the crafting page has a craft queued but the shell is still up;
 *  the input loop must not swallow the close request because a text box may
 *  still own the keyboard. */
bool craft_has_pending();

/** Reset the per-save column ratios of the crafting and character pages.
 *  Called from the settings Layout tab; the adaptive defaults take over. */
void craft_widths_reset();
void character_widths_reset();

/** Run the item chosen in the character page's use menu.  Called after the
 *  shell closes, so native menus and activities never run inside the frame. */
void character_use_pending();

/** Construction page ("*").  The map strip above the panel is the live map;
 *  the sheet below holds the category rail, the group list and the 3x3 cell
 *  box with the requirements of the selected variant. */
void open_construct();
void draw_construct_page();
char_input construct_input( const std::string &action );
void construct_on_open();
void construct_page_leave();
bool construct_has_pending();
/** Hand the queued build (variant + cell) to open_shell after the loop. */
bool construct_take_pending( const construction *&con, tripoint_bub_ms &pos );

/** Mission page ("M").  Tabs over ACTIVE/COMPLETED/FAILED with the selected
 *  mission's full text on the right. */
void open_mission();
void draw_mission_page();
char_input mission_input( const std::string &action );

/** Help page ("?").  Topic list and the selected topic's processed text. */
void open_help();
void draw_help_page();
char_input help_input( const std::string &action );

/** Vehicle page.  A context page rather than a tab: game::exam_vehicle opens
 *  it directly with the vehicle and the examined mount, and Esc/X returns to
 *  the world.  P0 is a read-only shell around the three columns. */
void open_vehicle( vehicle &veh, const point_rel_ms &c );
void draw_vehicle_page();

/** Faction page ("#").  Five tabs on a left rail: camp, followers, known
 *  factions, lore and known creatures.  Talk/camp-mission actions run after
 *  the shell closes, like the mission page. */
void open_faction();
void draw_faction_page();
char_input faction_input( const std::string &action );
void faction_on_open();
bool faction_has_pending();
/** Queue the selected follower action on uistate.open_menu and reopen the page. */
void faction_run_pending();

/** Always-on HUD probe (docs/31 §7.4).  Created after the main UI adaptor and
 *  removed when the game returns to the main menu. */
void hud_enter();
void hud_leave();
/** Called from do_turn so the HUD does not draw over the loading screen. */
void hud_game_started();
/** Called from game::draw_panels, i.e. inside the pass that redraws the terrain.
 *  A semi-transparent HUD must draw in that same pass: drawing it on its own
 *  would paint over the previous frame's pixels and the panel would darken. */
void hud_terrain_drawn();
/** Called from hud_draw() on a pass that just repainted the terrain, before the
 *  HUD is submitted: grabs that terrain-only frame as the edit-mode plate, so
 *  the editor can repaint the HUD without redrawing the map. */
void hud_capture_plate();
/** True while the HUD editor owns the pointer: the game must not receive mouse
 *  events at all, otherwise every motion invalidates the main UI and forces a
 *  full terrain redraw. */
bool hud_wants_mouse();

// 世界层快捷栏（docs/58 §7.8）：10 个物品槽。一个槽绑一件物品（itype + 用法：
// 使用/投掷/吃/读/持握）。空槽什么都不做；世界动作不进快捷栏。
struct hotbar_slot_info {
    std::string item;    // itype id
    std::string verb;    // 执行方式（game::inventory_item_action 的 id）
};
std::vector<hotbar_slot_info> hotbar_slots();
/** 执行一个槽：物品入物品队列。返回 false = 空槽。 */
bool hotbar_use( int slot );
bool take_hotbar_item( std::string &itype, std::string &verb );
void hotbar_assign_item( int slot, const std::string &itype, const std::string &verb );
void hotbar_set_verb( int slot, const std::string &verb );
void hotbar_clear( int slot );
/** 鼠标落在这条快捷栏或它的菜单上：游戏不该收到这次点击，世界 tooltip 也不画。 */
bool hotbar_owns_mouse();
void hotbar_close_editor();
/** Called from the SDL idle loop while the editor is open. Invalidates the HUD
 *  adaptor only (no terrain redraw) and returns true when a redraw is wanted.
 *  The input loop is paced by a 125 ms timeout, so without this the editor
 *  only recomposites about 8 times per second and dragging looks choppy. */
bool hud_request_edit_redraw();
/** True when the hover tooltip has to be rebuilt because the lens key changed state.
 *  Keyboard input does not redraw the HUD, so pressing/holding Tab would otherwise
 *  leave the tooltip at its previous content until the mouse moves. */
bool hud_request_tooltip_redraw();
// 射击页自己的 60 Hz HUD 重绘节拍（页面开着时返回 true）。
bool hud_request_shot_redraw();
/** True while the probe has hidden the classic sidebar; game::draw_panels
 *  skips its draw so the terrain window can use the freed columns. */
bool hud_sidebar_hidden();

/** Which entry the world-layer right-click should run (docs/58 §4): normal
 *  does nothing with no candidate, runs a lone candidate directly and opens the
 *  menu for two or more; force_menu always opens it; primary always runs the
 *  first entry.  Returns true when `act` must be dispatched by handle_action,
 *  false when the click was fully handled here (or had no effect). */
enum class cell_menu_mode : int {
    normal = 0,
    force_menu,
    primary,
};

/** Outcome of a world-layer right-click.  Most entries become an action_id the
 *  caller dispatches; examine_nearby needs the original cell picker, which only
 *  the caller can run. */
enum class cell_result : int {
    nothing = 0,
    consumed,        // the menu was open; the click closed it and must not reach the world     // no entry, the menu was cancelled, or the click was handled here
    run_action,      // `act` is set and must be dispatched
    examine_nearby,
};
cell_result cell_right_click( action_id &act, const tripoint_bub_ms &target,
                              cell_menu_mode mode );

/** Collection key E / Ctrl+E (docs/58 §4.2): enumerate the interactive cells in the
 *  3x3 ring, let the caller pick one (arrow keys / WASD / mouse), then either run
 *  its first entry or open its full menu.  Sets `act` for run_action; returns
 *  examine_nearby when the vanilla cell picker must run instead. */
cell_result cell_scan_key( action_id &act, bool open_menu );

/** Collection key F (docs/58 §7.2): the self / layer menu (up, down, vehicle,
 *  wait, sleep, auto travel).  Entries are filtered by availability; sets `act`
 *  and returns true when one was chosen. */
bool self_key_menu( action_id &act );

/** Cell chosen by the last cell_scan_key() that returned run_action, consumed on
 *  read.  handle_action uses it as the mouse target so open/close/examine/chat run
 *  on that exact cell instead of asking for a direction again (docs/58 §4.2). */
std::optional<tripoint_bub_ms> cell_scan_take_target();

/** Native screen requested from the footer ("morale" / "medical" / "bodygraph").
 *  Empty when nothing is queued.  Consumed by open_shell after the loop. */
std::string character_take_native();

} // namespace ui_shell

#endif // CATA_SRC_UI_SHELL_H

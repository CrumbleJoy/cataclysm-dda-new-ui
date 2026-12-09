#include "ui_shell.h"

#include "coordinates.h"

namespace ui_shell
{
bool g_shot_left_open = true;
bool g_shot_right_open = true;
}

namespace
{
std::optional<tripoint_bub_ms> g_hover_tile;
std::optional<tripoint_bub_ms> g_pending_aim;
bool g_hover_waiting = false;
std::optional<ui_shell::shot_page_data> g_shot_page;
std::optional<ui_shell::shot_detail_data> g_shot_detail_data;
std::optional<int> g_shot_command;
int g_shot_cycle_mode = 0;
bool g_shot_click = false;
bool g_shot_hover = false;
std::vector<ui_shell::shot_rect> g_shot_rects;
std::vector<ui_shell::shot_region> g_shot_regions;
double g_shot_aim_pct = 90.0;
bool g_shot_detail = false;
bool g_shot_settings = false;
bool g_slider_drag = false;
ui_shell::shot_rect g_shot_slider;
} // namespace

namespace ui_shell
{

void set_hover_tile( const std::optional<tripoint_bub_ms> &cell )
{
    g_hover_tile = cell;
}

void set_hover_waiting( bool waiting )
{
    g_hover_waiting = waiting;
}

bool hover_waiting()
{
    return g_hover_waiting;
}

void set_pending_aim( const tripoint_bub_ms &cell )
{
    g_pending_aim = cell;
}

bool take_pending_aim( tripoint_bub_ms &cell )
{
    if( !g_pending_aim.has_value() ) {
        return false;
    }
    cell = *g_pending_aim;
    g_pending_aim.reset();
    return true;
}

std::optional<tripoint_bub_ms> hover_tile()
{
    return g_hover_tile;
}

void set_shot_regions( const std::vector<shot_region> &regions )
{
    g_shot_regions = regions;
}

void set_shot_slider( float x, float y, float w, float h )
{
    g_shot_slider = { x, y, w, h };
}

void toggle_shot_detail()
{
    g_shot_detail = !g_shot_detail;
}

bool shot_detail()
{
    return g_shot_detail;
}

void toggle_shot_settings()
{
    g_shot_settings = !g_shot_settings;
}

bool shot_settings()
{
    return g_shot_settings;
}

double shot_aim_pct()
{
    return g_shot_aim_pct;
}

static void shot_set_pct( float x )
{
    if( g_shot_slider.w <= 0.0f ) {
        return;
    }
    const float t = ( x - g_shot_slider.x ) / g_shot_slider.w;
    // 拖动按整数百分比走；小数精度只用于预设（97.5 = 原版 2.5% 散布档）。
    g_shot_aim_pct = std::clamp( static_cast<double>( static_cast<int>( t * 100.0f + 0.5f ) ),
                                 0.0, 100.0 );
}

void shot_slider_release()
{
    g_slider_drag = false;
}

bool shot_panel_drag( float x, float y )
{
    if( !g_shot_page.has_value() ) {
        return false;
    }
    if( g_slider_drag ) {
        shot_set_pct( x );
        return true;
    }
    if( x >= g_shot_slider.x && x <= g_shot_slider.x + g_shot_slider.w &&
        y >= g_shot_slider.y && y <= g_shot_slider.y + g_shot_slider.h ) {
        shot_set_pct( x );
        return true;
    }
    return false;
}

bool shot_panel_press( float x, float y )
{
    if( !g_shot_page.has_value() || g_shot_settings ) {
        return false;
    }
    for( const shot_region &r : g_shot_regions ) {
        if( x < r.rect.x || x > r.rect.x + r.rect.w || y < r.rect.y || y > r.rect.y + r.rect.h ) {
            continue;
        }
        if( r.id >= 100 && r.id < 200 ) {
            set_shot_command( r.id - 100 );
        } else if( r.id >= 200 && r.id < 300 ) {
            // 原版三档散布阈值 10% / 2.5% / 0%，对应完成度 90 / 97.5 / 100。
            const int preset = r.id - 200;
            g_shot_aim_pct = preset == 0 ? 90.0 : ( preset == 1 ? 97.5 : 100.0 );
        } else if( r.id == 300 ) {
            g_shot_left_open = !g_shot_left_open;
        } else if( r.id == 301 ) {
            g_shot_right_open = !g_shot_right_open;
        } else if( r.id == 500 ) {
            g_shot_settings = !g_shot_settings;
        } else if( r.id == 400 ) {
            g_slider_drag = true;
            shot_set_pct( x );
        } else if( r.id == 600 ) {
            // 右翼「开火模式」按钮：事件层按一次记一次，引擎按次数循环模式。
            g_shot_cycle_mode++;
        }
        return true;
    }
    return false;
}

void clear_shot_page()
{
    g_shot_detail = false;
    g_shot_settings = false;
    g_shot_page.reset();
    g_shot_detail_data.reset();
    g_shot_rects.clear();
    g_shot_hover = false;
    g_shot_cycle_mode = 0;
}

void set_shot_detail_data( const std::optional<shot_detail_data> &data )
{
    g_shot_detail_data = data;
}

std::optional<shot_detail_data> shot_detail_data_now()
{
    return g_shot_detail_data;
}

void set_shot_page( const std::optional<shot_page_data> &data )
{
    g_shot_page = data;
}

std::optional<shot_page_data> shot_page()
{
    return g_shot_page;
}

void set_shot_rects( const std::vector<shot_rect> &rects )
{
    g_shot_rects = rects;
}

bool shot_pointer_on( float x, float y )
{
    if( !g_shot_page.has_value() ) {
        return false;
    }
    for( const shot_rect &r : g_shot_rects ) {
        if( x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h ) {
            return true;
        }
    }
    return false;
}

void set_shot_command( int mode_index )
{
    g_shot_command = mode_index;
}

int take_shot_cycle_mode()
{
    const int n = g_shot_cycle_mode;
    g_shot_cycle_mode = 0;
    return n;
}

std::optional<int> take_shot_command()
{
    const std::optional<int> cmd = g_shot_command;
    g_shot_command.reset();
    return cmd;
}

void note_shot_click()
{
    g_shot_click = true;
}

void set_shot_hover( bool on )
{
    g_shot_hover = on;
}

bool shot_hover()
{
    return g_shot_hover;
}

bool take_shot_click()
{
    const bool clicked = g_shot_click;
    g_shot_click = false;
    return clicked;
}

} // namespace ui_shell

#if defined( TILES )

#include "options.h"

namespace ui_shell
{

bool enabled()
{
    return get_option<bool>( "USE_MODERN_UI_SHELL" );
}

} // namespace ui_shell

#else // !TILES

namespace ui_shell
{

bool enabled()
{
    return false;
}

bool shell_open()
{
    return false;
}

void apply_mouse_cursor( int /*cursor*/ ) {}

void draw_hud_log() {}

void open_inventory() {}

void open_inventory_at( const tripoint_bub_ms &/*cell*/ ) {}

cell_result cell_right_click( action_id &/*act*/, const tripoint_bub_ms &/*target*/,
                              cell_menu_mode /*mode*/ )
{
    return cell_result::nothing;
}

void open_character() {}

void open_craft() {}

void open_key_settings() {}

void open_shell( hub::page /*initial_page*/ ) {}

void draw_character_page() {}

void draw_craft_page() {}

char_input craft_input( const std::string &/*action*/ )
{
    return char_input::none;
}

bool craft_take_pending( std::string &/*recipe*/, int &/*batch*/, int &/*crafter_id*/ )
{
    return false;
}

bool craft_has_pending()
{
    return false;
}

void craft_on_open() {}

void open_map() {}
void open_map_at( const tripoint_abs_omt &/*focus*/ ) {}
void request_map_at( const tripoint_abs_omt &/*focus*/ ) {}
void map_on_open() {}
void draw_map_page() {}
char_input map_input( const std::string &/*action*/, int /*raw*/ ) { return char_input::none; }
bool map_close_requested() { return false; }
bool map_take_page_request( hub::page &/*page*/ ) { return false; }
void map_release() {}

void open_construct() {}
void draw_construct_page() {}
void construct_on_open() {}
void construct_page_leave() {}
bool construct_has_pending() { return false; }
bool construct_take_pending( const construction *&/*con*/, tripoint_bub_ms &/*pos*/ ) { return false; }
char_input construct_input( const std::string &/*action*/ ) { return char_input::none; }

void open_mission() {}
void draw_mission_page() {}
char_input mission_input( const std::string &/*action*/ ) { return char_input::none; }

void open_help() {}
void draw_help_page() {}
char_input help_input( const std::string &/*action*/ ) { return char_input::none; }

void open_vehicle( vehicle &/*veh*/, const point_rel_ms &/*c*/ ) {}
void draw_vehicle_page() {}

void open_faction() {}
void draw_faction_page() {}
char_input faction_input( const std::string &/*action*/ ) { return char_input::none; }
void faction_on_open() {}
bool faction_has_pending() { return false; }
void faction_run_pending() {}

void hud_enter() {}
void hud_leave() {}
void hud_game_started() {}
void hud_terrain_drawn() {}
void hud_capture_plate() {}
bool hud_wants_mouse() { return false; }
bool hud_request_edit_redraw() { return false; }

bool hud_request_tooltip_redraw() { return false; }
bool hud_request_shot_redraw() { return false; }
void touch_hover_live() {}
bool hover_live() { return false; }
bool hover_blocked() { return false; }
bool tooltip_visible() { return false; }
bool hud_sidebar_hidden() { return false; }

void craft_widths_reset() {}

void character_widths_reset() {}

void character_begin_if_needed() {}

char_input character_input( const std::string &/*action*/, int /*raw*/ )
{
    return char_input::none;
}

void character_use_pending() {}

std::string character_take_native()
{
    return std::string();
}

} // namespace ui_shell

#endif // TILES

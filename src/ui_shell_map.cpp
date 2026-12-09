#if defined( TILES )

#include "ui_shell.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "activity_actor_definitions.h"
#include "avatar.h"
#include "catacharset.h"
#include "cata_imgui.h"
#include "cata_tiles.h"
#include "cata_utility.h"
#include "debug.h"
#include "coordinates.h"
#include "game.h"
#include "imgui/imgui.h"
#include "imgui/imgui_internal.h"
#include "mission.h"
#include "npc.h"
#include "options.h"
#include "output.h"
#include "overmap.h"
#include "overmap_ui.h"
#include "overmapbuffer.h"
#include "sdl_wrappers.h"
#include "sdltiles.h"
#include "string_formatter.h"
#include "translations.h"
#include "uistate.h"
#include "weather.h"

namespace ui_shell
{
namespace
{

const char *ui_txt( const char *msgid )
{
    return pgettext( "ui_shell", msgid );
}

static const activity_id ACT_TRAVELLING( "ACT_TRAVELLING" );

constexpr int TEX_POOL_SIZE = 3;
constexpr double ZOOM_SETTLE_SECONDS = 0.14;
constexpr double FADE_SECONDS = 0.12;

// A re-render targets a spare texture and is cross-faded in, so the map never
// blanks or pops while draw_om runs.  The texture keeps the OMT geometry it was
// rendered with; drawing it later maps it through the current camera.
struct tex_view {
    SDL_Texture *tex = nullptr; // owned by map_state::pool
    int w = 0;
    int h = 0;
    int scale = 16;
    int cell = 0;      // pixels per OMT in this texture
    double ox = 0.0;   // OMT at texture pixel (0,0)
    double oy = 0.0;
    // Native overmap cursor baked into this texture.
    int cursor_x = 0;
    int cursor_y = 0;
};

// Right-rail controls are a two-dimensional field for the keyboard, not one
// shortcut per button: arrow keys move a white focus ring between controls in
// the direction pressed, Enter activates the focused control.  The ids are
// stable across frames so a control that appears or disappears does not shift
// the focus to an unrelated neighbour.
enum map_focus_id : int {
    fi_none = 0,
    fi_note = 1,
    fi_notes,
    fi_search,
    fi_danger,
    fi_delete_note,
    fi_explored,
    fi_route_confirm,
    fi_route_cancel,
    fi_route_preview,
    fi_center_sel_top,
    fi_center_player,
    fi_center_sel,
    fi_zoom_out,
    fi_zoom_in,
    fi_fit_city,
    fi_city_labels,
    fi_overlays,
    fi_blink,
    fi_map_notes,
    fi_forest_trails,
    fi_weather,
    fi_hordes,
    fi_map_reveals,
    fi_fast_scroll,
    fi_look,
    fi_missions,
    fi_debug_editor,
    fi_rail_hide,
    fi_mission_base = 1000,
};

struct map_focus_entry {
    int id = fi_none;
    ImVec2 min = ImVec2( 0.0f, 0.0f );
    ImVec2 max = ImVec2( 0.0f, 0.0f );
    std::function<void()> action;
};

// The selected cell is independent of the camera.  cx/cy are continuous so a
// drag or a zoom animation can move the map smoothly, but that never changes
// the selection; only click, keyboard movement, CENTER and future search/note/
// travel results do.
struct map_state {
    bool valid = false;
    bool dirty = true;

    double cx = 0.0;
    double cy = 0.0;
    int z = 0;
    // Selected cell: independent of the camera.  Changed only by click,
    // keyboard movement, CENTER and (later) search/notes/travel results.
    int sel_x = 0;
    int sel_y = 0;
    float scale = 16.0f;
    // Right rail share of the page width; -1 means the adaptive default.
    float rail_pct = -1.0f;
    bool rail_collapsed = false;

    tex_view cur;
    tex_view old;
    double fade_start = -1.0;
    std::vector<SDL_Texture_Ptr> pool;
    int pool_w = 0;
    int pool_h = 0;

    double last_change = 0.0;
    bool dragging = false;
    bool double_click = false;
    ImVec2 drag_start = ImVec2( 0.0f, 0.0f );

    // Right-click context menu.  It is a page-local child, not an ImGui popup,
    // so the shell keeps routing Esc and mouse clicks normally.
    bool context_open = false;
    double context_opened_at = 0.0;
    ImVec2 context_pos = ImVec2( 0.0f, 0.0f );
    tripoint_abs_omt context_cell;

    // Static overlay layer.  The vanilla screen alternates this every 300 ms;
    // the texture cache makes that expensive, so the page exposes it as a
    // switch instead (docs/40 M3a).  Defaults to the vanilla visible state.
    bool overlays = true;
    // Blinking follows uistate.overmap_blinking; the base switch above stays
    // stable while this phase alternates every BLINK_SPEED milliseconds.
    bool overlay_phase = true;
    double last_blink = 0.0;
    bool blink_instant = false;

    // Page-local modal state.  These are drawn as plain windows, not ImGui
    // popups: the shell input loop swallows all keys while a popup is open, so
    // map_input would never see Esc/arrow keys.
    enum class modal_kind {
        none,
        note_editor,
        note_list,
        search,
        danger,
        confirm,
    };
    modal_kind modal = modal_kind::none;
    tripoint_abs_omt modal_target;
    char note_buf[1024] = {};
    std::string note_original;
    bool note_focus = false;
    bool note_from_list = false;
    // A note created from MARK_DANGER continues into the radius prompt.
    bool danger_after_note = false;
    std::vector<std::pair<point_abs_omt, std::string>> notes;
    int note_sel = 0;
    int danger_radius = 0;
    bool danger_from_list = false;
    char search_buf[256] = {};
    bool search_focus = false;
    bool search_done = false;
    // Inline search lives in the right rail so the map stays visible and a
    // result click recenters it without closing the search.
    bool search_inline = false;
    std::vector<std::pair<tripoint_abs_omt, std::string>> search_results;
    int search_sel = 0;

    // Route preview uses the player's omt_path because draw_om highlights it.
    enum class pending_native {
        none,
        debug_editor,
        look,
    };
    pending_native pending = pending_native::none;
    tripoint_abs_omt editor_pos;
    bool route_active = false;
    bool route_driving = false;
    bool close_requested = false;
    tripoint_abs_omt route_dest;
    std::vector<tripoint_abs_omt> route_preview;
    std::vector<tripoint_abs_omt> route_old_path;
    std::string route_message;
    enum class confirm_kind {
        none,
        delete_note,
        remove_danger,
    };
    confirm_kind confirm = confirm_kind::none;
    bool confirm_from_list = false;

    bool hover_valid = false;
    int hover_x = 0;
    int hover_y = 0;

    // Cached "city under selection" lookup, refreshed only when it moves.
    bool city_checked = false;
    bool city_valid = false;
    int city_focus_x = 0;
    int city_focus_y = 0;
    int city_x = 0;
    int city_y = 0;
    int city_size = 0;

    // Keyboard focus on the right rail.  -1 means the arrows move the map
    // cursor as before; a valid id means they move this focus ring instead.
    int focus_id = fi_none;
    bool focus_scroll = false;
    std::vector<map_focus_entry> focus_entries;
};

map_state &ms()
{
    static map_state state;
    return state;
}

bool focus_move( map_state &s, int dx, int dy )
{
    if( s.focus_entries.empty() ) {
        return false;
    }
    const map_focus_entry *current = nullptr;
    for( const map_focus_entry &e : s.focus_entries ) {
        if( e.id == s.focus_id ) {
            current = &e;
            break;
        }
    }
    if( current == nullptr ) {
        s.focus_id = s.focus_entries.front().id;
        s.focus_scroll = true;
        return true;
    }
    const ImVec2 c( ( current->min.x + current->max.x ) * 0.5f,
                    ( current->min.y + current->max.y ) * 0.5f );
    const map_focus_entry *best = nullptr;
    float best_score = 0.0f;
    for( const map_focus_entry &e : s.focus_entries ) {
        if( e.id == current->id ) {
            continue;
        }
        const ImVec2 ec( ( e.min.x + e.max.x ) * 0.5f, ( e.min.y + e.max.y ) * 0.5f );
        const float along = dx != 0 ? ( ec.x - c.x ) * dx : ( ec.y - c.y ) * dy;
        if( along <= 2.0f ) {
            continue;
        }
        // Perpendicular distance is the gap between the two rectangles, not the
        // distance between their centres.  A wide button beside the current one
        // used to lose to a same-width button one row further away.
        const float x_gap = std::max( 0.0f, std::max( current->min.x, e.min.x ) -
                                      std::min( current->max.x, e.max.x ) );
        const float y_gap = std::max( 0.0f, std::max( current->min.y, e.min.y ) -
                                      std::min( current->max.y, e.max.y ) );
        const float across = dx != 0 ? y_gap : x_gap;
        const float score = along + across * 2.0f;
        if( best == nullptr || score < best_score ) {
            best = &e;
            best_score = score;
        }
    }
    if( best != nullptr ) {
        s.focus_id = best->id;
        s.focus_scroll = true;
    }
    return true;
}

void focus_activate( map_state &s )
{
    // Copy before running: an action may collapse the rail and clear the vector
    // that owns this callable.
    std::function<void()> action;
    for( const map_focus_entry &e : s.focus_entries ) {
        if( e.id == s.focus_id && e.action ) {
            action = e.action;
            break;
        }
    }
    if( action ) {
        action();
    }
}


int view_x( const map_state &s )
{
    return static_cast<int>( std::floor( s.cx ) );
}

int view_y( const map_state &s )
{
    return static_cast<int>( std::floor( s.cy ) );
}

// Screen pixels per OMT.  A draw scale is not a pixel size: one OMT is
// tile-width * scale / 16 pixels, and that width depends on the active tileset.
// The cached texture records the cell it was rendered with, so a fractional
// zoom can be expressed as a ratio against that cell.
float px_per_omt( const map_state &s )
{
    if( s.cur.cell > 0 && s.cur.scale > 0 ) {
        return static_cast<float>( s.cur.cell ) * s.scale /
               static_cast<float>( s.cur.scale );
    }
    return s.scale;
}

// Text shown for an overmap note: the note may carry "symbol:color;" syntax,
// and auto notes add "<color_...>" tags.  The map itself draws only the symbol.
std::string note_text_at( const tripoint_abs_omt &p )
{
    const std::string &note = overmap_buffer.note( p );
    if( note.empty() ) {
        return {};
    }
    const size_t pos = std::get<2>( overmap_ui::get_note_display_info( note ) );
    const std::string text = pos == std::string::npos ? note : note.substr( pos );
    return remove_color_tags( text );
}

const char *vision_text( om_vision_level vis )
{
    switch( vis ) {
        case om_vision_level::unseen:
            return ui_txt( "Unknown" );
        case om_vision_level::vague:
            return ui_txt( "Vague" );
        case om_vision_level::outlines:
            return ui_txt( "Outlines" );
        case om_vision_level::details:
            return ui_txt( "Details" );
        case om_vision_level::full:
            return ui_txt( "Full" );
        default:
            return ui_txt( "Unknown" );
    }
}

void set_scale_at( map_state &s, float new_scale, double anchor_x, double anchor_y )
{
    new_scale = std::clamp( new_scale, 4.0f, 64.0f );
    if( new_scale == s.scale ) {
        return;
    }
    // Keep the OMT under the anchor fixed on screen.  The selection is a world
    // cell, so zooming never changes it.
    const float px0 = px_per_omt( s );
    const double omx = s.cx + anchor_x / px0;
    const double omy = s.cy + anchor_y / px0;
    s.scale = new_scale;
    const float px1 = px_per_omt( s );
    s.cx = omx - anchor_x / px1;
    s.cy = omy - anchor_y / px1;
    s.last_change = ImGui::GetTime();
}

void set_scale_at_centre( map_state &s, float new_scale )
{
    set_scale_at( s, new_scale, 0.0, 0.0 );
}

void center_on( map_state &s, int x, int y )
{
    s.cx = x + 0.5;
    s.cy = y + 0.5;
    s.last_change = ImGui::GetTime();
}

void update_city_cache( map_state &s )
{
    const int fx = s.sel_x;
    const int fy = s.sel_y;
    if( s.city_checked && s.city_focus_x == fx && s.city_focus_y == fy ) {
        return;
    }
    s.city_checked = true;
    s.city_valid = false;
    s.city_focus_x = fx;
    s.city_focus_y = fy;
    const tripoint_abs_omt focus( fx, fy, s.z );
    for( const city_reference &element : overmap_buffer.get_cities_near(
             project_to<coords::sm>( focus ), 100 ) ) {
        if( element.get_distance_from_bounds() <= 2 ) {
            const point_abs_omt city_pos = project_to<coords::omt>( element.abs_sm_pos.xy() );
            s.city_valid = true;
            s.city_x = city_pos.x();
            s.city_y = city_pos.y();
            s.city_size = std::max( 1, element.city->size );
            break;
        }
    }
}

// Keyboard movement is the one case where the view follows the selection, so
// the original "cursor at the centre" muscle memory still works.
void move_selection( int dx, int dy )
{
    map_state &s = ms();
    s.sel_x += dx;
    s.sel_y += dy;
    s.city_checked = false;
    s.dirty = true;
    center_on( s, s.sel_x, s.sel_y );
}

void select_cell( map_state &s, int x, int y, bool recenter )
{
    const bool changed = s.sel_x != x || s.sel_y != y;
    s.sel_x = x;
    s.sel_y = y;
    s.city_checked = false;
    if( changed ) {
        // The selection is the engine's overmap cursor and is baked into the
        // texture, so a move needs a re-render.
        s.dirty = true;
    }
    if( recenter ) {
        center_on( s, x, y );
    }
}

void close_modal( map_state &s )
{
    s.modal = map_state::modal_kind::none;
    s.confirm = map_state::confirm_kind::none;
    s.note_from_list = false;
    s.danger_from_list = false;
    s.confirm_from_list = false;
    s.danger_after_note = false;
    s.note_original.clear();
    s.dragging = false;
}

void rebuild_notes( map_state &s )
{
    s.notes = overmap_buffer.get_all_notes( s.z );
    s.note_sel = 0;
    for( int i = 0; i < static_cast<int>( s.notes.size() ); ++i ) {
        if( s.notes[i].first == point_abs_omt( s.sel_x, s.sel_y ) ) {
            s.note_sel = i;
            break;
        }
    }
}

void open_note_editor( map_state &s, const tripoint_abs_omt &target, bool from_list )
{
    s.modal_target = target;
    s.note_original = overmap_buffer.note( target );
    const size_t n = std::min( s.note_original.size(), sizeof( s.note_buf ) - 1 );
    s.note_original.copy( s.note_buf, n );
    s.note_buf[n] = '\0';
    s.note_focus = true;
    s.note_from_list = from_list;
    s.dragging = false;
    s.modal = map_state::modal_kind::note_editor;
}

void open_note_list( map_state &s )
{
    rebuild_notes( s );
    s.note_from_list = false;
    s.dragging = false;
    s.modal = map_state::modal_kind::note_list;
}

bool player_is_driving()
{
    avatar &u = get_avatar();
    return u.in_vehicle && u.controlling_vehicle;
}

void clear_route( map_state &s, bool restore_path )
{
    if( s.route_active && restore_path ) {
        get_avatar().omt_path = s.route_old_path;
        s.dirty = true;
    }
    s.route_active = false;
    s.route_driving = false;
    s.route_preview.clear();
    s.route_old_path.clear();
}

void preview_route( map_state &s, const tripoint_abs_omt &dest )
{
    const bool driving = player_is_driving();
    clear_route( s, true );
    avatar &u = get_avatar();
    std::vector<tripoint_abs_omt> path = ui::omap::path_to( dest, driving );
    s.route_dest = dest;
    if( path.empty() ) {
        s.route_message = ui_txt( "Unable to find a path to this point." );
        return;
    }
    s.route_message.clear();
    s.route_driving = driving;
    s.route_old_path = u.omt_path;
    s.route_preview = path;
    s.route_active = true;
    u.omt_path = path;
    s.dirty = true;
}

bool confirm_route( map_state &s )
{
    if( !s.route_active || s.route_preview.empty() ) {
        return false;
    }
    avatar &u = get_avatar();
    u.omt_path = s.route_preview;
    if( s.route_driving ) {
        u.assign_activity( autodrive_activity_actor() );
    } else {
        u.reset_move_mode();
        u.assign_activity( ACT_TRAVELLING );
    }
    // The activity owns the path now; map_release must not restore the old one.
    s.route_active = false;
    s.route_preview.clear();
    s.route_old_path.clear();
    s.close_requested = true;
    return true;
}

void open_search( map_state &s )
{
    s.search_buf[0] = '\0';
    s.search_results.clear();
    s.search_done = false;
    s.search_sel = 0;
    s.search_focus = true;
    s.dragging = false;
    s.modal = map_state::modal_kind::none;
    s.search_inline = true;
    s.rail_collapsed = false;
}

void open_danger( map_state &s, const tripoint_abs_omt &target, bool from_list = false )
{
    s.modal_target = target;
    s.danger_from_list = from_list;
    s.danger_radius = std::max( 0, overmap_buffer.note_danger_radius( target ) );
    s.note_from_list = false;
    s.dragging = false;
    s.modal = map_state::modal_kind::danger;
}

void open_confirm( map_state &s, map_state::confirm_kind kind, bool from_list )
{
    s.confirm = kind;
    s.confirm_from_list = from_list;
    s.modal = map_state::modal_kind::confirm;
}

void after_note_editor( map_state &s )
{
    const bool from_list = s.note_from_list;
    const bool danger = s.danger_after_note;
    const tripoint_abs_omt target = s.modal_target;
    s.note_from_list = false;
    s.danger_after_note = false;
    s.note_original.clear();
    if( from_list ) {
        s.modal = map_state::modal_kind::note_list;
        rebuild_notes( s );
    } else if( danger ) {
        open_danger( s, target );
    } else {
        s.modal = map_state::modal_kind::none;
    }
}

void save_note( map_state &s )
{
    const std::string value( s.note_buf );
    if( value.empty() && !s.note_original.empty() ) {
        open_confirm( s, map_state::confirm_kind::delete_note, s.note_from_list );
        return;
    }
    if( value.empty() && s.note_original.empty() ) {
        s.danger_after_note = false;
        after_note_editor( s );
        return;
    }
    if( !value.empty() && value != s.note_original ) {
        overmap_buffer.add_note( s.modal_target, value );
        s.dirty = true;
    }
    after_note_editor( s );
}

void delete_note_now( map_state &s, bool from_list )
{
    overmap_buffer.delete_note( s.modal_target );
    s.dirty = true;
    s.confirm = map_state::confirm_kind::none;
    if( from_list ) {
        s.modal = map_state::modal_kind::note_list;
        rebuild_notes( s );
    } else {
        s.modal = map_state::modal_kind::none;
    }
}

void apply_danger( map_state &s, int radius, bool dangerous )
{
    overmap_buffer.mark_note_dangerous( s.modal_target, dangerous ? std::clamp( radius, 0, 20 ) : 0,
                                        dangerous );
    s.dirty = true;
    if( s.danger_from_list ) {
        s.danger_from_list = false;
        s.modal = map_state::modal_kind::note_list;
        rebuild_notes( s );
    } else {
        s.modal = map_state::modal_kind::none;
    }
}

void ensure_pool( map_state &s, int w, int h )
{
    if( !s.pool.empty() && s.pool_w == w && s.pool_h == h ) {
        return;
    }
    s.pool.clear();
    s.pool_w = w;
    s.pool_h = h;
    s.cur = tex_view();
    s.old = tex_view();
    s.fade_start = -1.0;
    const SDL_Renderer_Ptr &renderer = get_sdl_renderer();
    if( !renderer ) {
        return;
    }
    for( int i = 0; i < TEX_POOL_SIZE; ++i ) {
        SDL_Texture_Ptr tex = CreateTexture( renderer, SDL_PIXELFORMAT_ARGB8888,
                                             SDL_TEXTUREACCESS_TARGET, w, h );
        if( tex ) {
            SetTextureBlendMode( tex, SDL_BLENDMODE_BLEND );
            s.pool.push_back( std::move( tex ) );
        }
    }
}

void ensure_texture( int canvas_w, int canvas_h )
{
    map_state &s = ms();
    if( canvas_w <= 0 || canvas_h <= 0 || !tilecontext || !tilecontext->is_valid() ) {
        return;
    }
    // draw_om clips to whole terminal cells; align the texture or a black strip
    // appears along the right/bottom edge.
    const int fb_w = std::max( 1, fontwidth );
    const int fb_h = std::max( 1, fontheight );
    int want_w = std::max( 64, static_cast<int>( canvas_w * 1.5f ) );
    int want_h = std::max( 64, static_cast<int>( canvas_h * 1.5f ) );
    want_w = ( want_w + fb_w - 1 ) / fb_w * fb_w;
    want_h = ( want_h + fb_h - 1 ) / fb_h * fb_h;
    ensure_pool( s, want_w, want_h );
    if( s.pool.empty() ) {
        return;
    }

    const int target_scale = std::clamp( static_cast<int>( std::lround( s.scale ) ), 4, 64 );
    if( !s.dirty && s.cur.cell > 0 &&
        s.cur.cursor_x == s.sel_x && s.cur.cursor_y == s.sel_y ) {
        const double omt_w = static_cast<double>( s.cur.w ) / s.cur.cell;
        const double omt_h = static_cast<double>( s.cur.h ) / s.cur.cell;
        const float px = px_per_omt( s );
        const double half_w = canvas_w / ( 2.0 * px );
        const double half_h = canvas_h / ( 2.0 * px );
        if( s.cur.ox <= s.cx - half_w - 0.5 &&
            s.cur.ox + omt_w >= s.cx + half_w + 0.5 &&
            s.cur.oy <= s.cy - half_h - 0.5 &&
            s.cur.oy + omt_h >= s.cy + half_h + 0.5 ) {
            return;
        }
    }

    // Choose a texture that is neither on screen nor being faded out.
    SDL_Texture *target = nullptr;
    for( const SDL_Texture_Ptr &tex : s.pool ) {
        if( tex && tex.get() != s.cur.tex && tex.get() != s.old.tex ) {
            target = tex.get();
            break;
        }
    }
    if( !target ) {
        // Only one texture available: overwrite in place and skip the fade.
        target = s.cur.tex;
        s.old = tex_view();
        s.fade_start = -1.0;
    }

    // Keep city labels out of the texture; ImGui draws them at a fixed size.
    const bool labels = uistate.overmap_show_city_labels;
    uistate.overmap_show_city_labels = false;
    const int center_x = view_x( s );
    const int center_y = view_y( s );
    // Blink is a phase of the same base overlay switch.  A blink transition is
    // swapped without cross-fade so the two layers actually read as a blink.
    const bool draw_overlays = s.overlays &&
                               ( !uistate.overmap_blinking || s.overlay_phase );
    const point cell_px = tilecontext->render_overmap_view(
                              target, tripoint_abs_omt( center_x, center_y, s.z ),
                              tripoint_abs_omt( s.sel_x, s.sel_y, s.z ), draw_overlays, target_scale );
    uistate.overmap_show_city_labels = labels;
    const int cell = std::max( 1, cell_px.x );
    const int cols = ( want_w + cell - 1 ) / cell;
    const int rows = ( want_h + cell - 1 ) / cell;

    // Fade only when the new texture keeps the same OMT scale (pan or layer
    // change).  During zoom the old image is at a different scale, so blending
    // both would read as a jump; the scaled old image is enough until the new
    // one is drawn.
    const bool same_cursor = s.cur.cursor_x == s.sel_x && s.cur.cursor_y == s.sel_y;
    if( target != s.cur.tex && s.cur.tex && target_scale == s.cur.scale && same_cursor &&
        !s.blink_instant ) {
        s.old = s.cur;
        s.fade_start = ImGui::GetTime();
    } else if( target != s.cur.tex ) {
        s.old = tex_view();
        s.fade_start = -1.0;
    }
    s.cur.tex = target;
    s.cur.w = want_w;
    s.cur.h = want_h;
    s.cur.scale = target_scale;
    s.cur.cell = cell;
    s.cur.ox = center_x - cols / 2;
    s.cur.oy = center_y - rows / 2;
    s.cur.cursor_x = s.sel_x;
    s.cur.cursor_y = s.sel_y;
    s.blink_instant = false;
    s.dirty = false;
}

ImVec2 canvas_origin( const map_state &s, const tex_view &v, const ImVec2 &canvas_pos,
                      const ImVec2 &canvas_size )
{
    const float px = px_per_omt( s );
    return ImVec2( canvas_pos.x + static_cast<float>( ( v.ox - s.cx ) * px + canvas_size.x * 0.5 ),
                   canvas_pos.y + static_cast<float>( ( v.oy - s.cy ) * px + canvas_size.y * 0.5 ) );
}

void draw_texture( ImDrawList *dl, const map_state &s, const tex_view &v, const ImVec2 &canvas_pos,
                   const ImVec2 &canvas_size, ImU32 tint )
{
    if( !v.tex || v.cell <= 0 ) {
        return;
    }
    const double omt_w = static_cast<double>( v.w ) / v.cell;
    const double omt_h = static_cast<double>( v.h ) / v.cell;
    const float px = px_per_omt( s );
    const ImVec2 tl = canvas_origin( s, v, canvas_pos, canvas_size );
    const ImVec2 br = ImVec2( tl.x + static_cast<float>( omt_w * px ),
                              tl.y + static_cast<float>( omt_h * px ) );
    dl->AddImage( static_cast<ImTextureID>( reinterpret_cast<intptr_t>( v.tex ) ), tl, br,
                  ImVec2( 0.0f, 0.0f ), ImVec2( 1.0f, 1.0f ), tint );
}

ImVec2 cell_screen( const map_state &s, const ImVec2 &canvas_pos, const ImVec2 &canvas_size,
                    int x, int y )
{
    const float px = px_per_omt( s );
    return ImVec2( canvas_pos.x + static_cast<float>( ( x - s.cx ) * px + canvas_size.x * 0.5 ),
                   canvas_pos.y + static_cast<float>( ( y - s.cy ) * px + canvas_size.y * 0.5 ) );
}

bool selection_visible( const map_state &s, const ImVec2 &canvas_pos, const ImVec2 &canvas_size )
{
    const ImVec2 p = cell_screen( s, canvas_pos, canvas_size, s.sel_x, s.sel_y );
    const float px = px_per_omt( s );
    return p.x + px > canvas_pos.x && p.x < canvas_pos.x + canvas_size.x &&
           p.y + px > canvas_pos.y && p.y < canvas_pos.y + canvas_size.y;
}

void draw_labels( ImDrawList *dl, const map_state &s, const ImVec2 &canvas_pos,
                  const ImVec2 &canvas_size )
{
    if( s.z != 0 || !uistate.overmap_show_city_labels || s.scale < 4.0f ||
        uistate.overmap_visible_weather || uistate.overmap_debug_weather ) {
        return;
    }
    const float px = px_per_omt( s );
    // Both city and camp labels stay visible at every zoom (user request);
    // the overlap pass keeps the closer label and hides the rest.
    const bool city_only = false;
    struct label {
        ImVec2 screen;
        std::string text;
        ImU32 color;
        bool city;
        int distance;
    };
    std::vector<label> labels;
    // Spatial query follows the camera; "nearest to the selection first" uses
    // the selected cell so the ordering does not change while panning.
    const tripoint_abs_omt center( view_x( s ), view_y( s ), s.z );
    const int radius = static_cast<int>(
                           std::max( canvas_size.x, canvas_size.y ) / ( 2.0f * px ) ) + 2;
    for( const city_reference &element : overmap_buffer.get_cities_near(
             project_to<coords::sm>( center ), radius * 2 ) ) {
        const point_abs_omt city_pos = project_to<coords::omt>( element.abs_sm_pos.xy() );
        if( !overmap_buffer.seen_more_than( tripoint_abs_omt( city_pos, s.z ),
                                            om_vision_level::outlines ) ) {
            continue;
        }
        const ImVec2 p = ImVec2( canvas_pos.x + static_cast<float>(
                                     ( city_pos.x() - s.cx ) * px + canvas_size.x * 0.5 ),
                                 canvas_pos.y + static_cast<float>(
                                     ( city_pos.y() - s.cy ) * px + canvas_size.y * 0.5 ) );
        if( p.x < canvas_pos.x - 100.0f || p.x > canvas_pos.x + canvas_size.x + 100.0f ||
            p.y < canvas_pos.y || p.y > canvas_pos.y + canvas_size.y ) {
            continue;
        }
        labels.push_back( { p, element.city->name, IM_COL32( 240, 220, 110, 235 ), true,
                            std::max( std::abs( city_pos.x() - s.sel_x ),
                                      std::abs( city_pos.y() - s.sel_y ) ) } );
    }
    if( !city_only ) {
        for( const camp_reference &element : overmap_buffer.get_camps_near(
                 project_to<coords::sm>( center ), radius * 2 ) ) {
            const point_abs_omt camp_pos( element.camp->camp_omt_pos().xy() );
            if( !overmap_buffer.seen_more_than( tripoint_abs_omt( camp_pos, s.z ),
                                                om_vision_level::outlines ) ) {
                continue;
            }
            const ImVec2 p = ImVec2( canvas_pos.x + static_cast<float>(
                                         ( camp_pos.x() - s.cx ) * px + canvas_size.x * 0.5 ),
                                     canvas_pos.y + static_cast<float>(
                                         ( camp_pos.y() - s.cy ) * px + canvas_size.y * 0.5 ) );
            if( p.x < canvas_pos.x - 100.0f || p.x > canvas_pos.x + canvas_size.x + 100.0f ||
                p.y < canvas_pos.y || p.y > canvas_pos.y + canvas_size.y ) {
                continue;
            }
            labels.push_back( { p, element.camp->camp_name(), IM_COL32( 235, 235, 235, 235 ), false,
                                std::max( std::abs( camp_pos.x() - s.sel_x ),
                                          std::abs( camp_pos.y() - s.sel_y ) ) } );
        }
    }
    std::sort( labels.begin(), labels.end(), []( const label & a, const label & b ) {
        if( a.distance != b.distance ) {
            return a.distance < b.distance;
        }
        return a.city && !b.city;
    } );
    const ImVec2 sel = cell_screen( s, canvas_pos, canvas_size, s.sel_x, s.sel_y );
    const ImVec2 centre( sel.x + px * 0.5f, sel.y + px * 0.5f );
    std::vector<ImVec4> placed;
    for( const label &l : labels ) {
        const ImVec2 size = ImGui::CalcTextSize( l.text.c_str() );
        const ImVec2 p( l.screen.x - size.x * 0.5f, l.screen.y - size.y - 4.0f );
        const ImVec4 r( p.x, p.y, p.x + size.x, p.y + size.y );
        if( r.x < centre.x + 4.0f && r.z > centre.x - 4.0f &&
            r.y < centre.y + 4.0f && r.w > centre.y - 4.0f ) {
            continue; // under the selected cell
        }
        bool overlaps = false;
        for( const ImVec4 &o : placed ) {
            if( r.x < o.z && r.z > o.x && r.y < o.w && r.w > o.y ) {
                overlaps = true;
                break;
            }
        }
        if( overlaps ) {
            continue;
        }
        placed.push_back( r );
        dl->AddRectFilled( ImVec2( r.x - 2.0f, r.y - 1.0f ), ImVec2( r.z + 2.0f, r.w + 1.0f ),
                           IM_COL32( 0, 0, 0, 150 ), 2.0f );
        dl->AddText( ImGui::GetFont(), ImGui::GetFontSize(), ImVec2( r.x, r.y ), l.color,
                     l.text.c_str() );
    }
}

void draw_mission_markers( ImDrawList *dl, const map_state &s, const ImVec2 &canvas_pos,
                           const ImVec2 &canvas_size )
{
    std::set<tripoint_abs_omt> seen;
    for( mission *m : mission::get_all_active() ) {
        if( m == nullptr || !m->has_target() ) {
            continue;
        }
        const tripoint_abs_omt target = m->get_target();
        if( target.z() != s.z || !seen.insert( target ).second ) {
            continue;
        }
        const ImVec2 p = cell_screen( s, canvas_pos, canvas_size, target.x(), target.y() );
        const float px = px_per_omt( s );
        if( p.x < canvas_pos.x || p.x + px > canvas_pos.x + canvas_size.x ||
            p.y < canvas_pos.y || p.y + px > canvas_pos.y + canvas_size.y ) {
            continue;
        }
        const ImVec2 c( p.x + px * 0.5f, p.y + px * 0.5f );
        dl->AddCircle( c, std::max( 5.0f, px * 0.45f ), IM_COL32( 255, 210, 90, 255 ),
                       12, 2.0f );
        dl->AddText( ImGui::GetFont(), ImGui::GetFontSize() * 0.8f,
                     ImVec2( c.x + px * 0.35f, c.y - px * 0.55f ),
                     IM_COL32( 255, 225, 130, 255 ), "M" );
    }
}

void composition_hint( ImDrawList *dl, const ImVec2 &canvas_pos, const ImVec2 &canvas_size,
                       const char *text )
{
    const ImVec2 size = ImGui::CalcTextSize( text );
    const ImVec2 p( canvas_pos.x + 10.0f, canvas_pos.y + 10.0f );
    dl->AddRectFilled( ImVec2( p.x - 4.0f, p.y - 2.0f ),
                       ImVec2( p.x + size.x + 4.0f, p.y + size.y + 2.0f ),
                       IM_COL32( 0, 0, 0, 160 ), 3.0f );
    dl->AddText( ImGui::GetFont(), ImGui::GetFontSize(), p, IM_COL32( 220, 220, 220, 220 ), text );
}

void cancel_modal( map_state &s )
{
    if( s.modal == map_state::modal_kind::note_editor ) {
        const bool from_list = s.note_from_list;
        s.danger_after_note = false;
        s.note_from_list = false;
        s.note_original.clear();
        if( from_list ) {
            s.modal = map_state::modal_kind::note_list;
            rebuild_notes( s );
        } else {
            s.modal = map_state::modal_kind::none;
        }
    } else if( s.modal == map_state::modal_kind::confirm ) {
        s.modal = s.confirm_from_list ? map_state::modal_kind::note_list
                  : map_state::modal_kind::none;
        s.confirm = map_state::confirm_kind::none;
    } else if( s.modal == map_state::modal_kind::danger ) {
        s.modal = s.danger_from_list ? map_state::modal_kind::note_list
                  : map_state::modal_kind::none;
        s.danger_from_list = false;
    } else {
        s.modal = map_state::modal_kind::none;
    }
}

std::string note_body( const std::string &note )
{
    const size_t pos = std::get<2>( overmap_ui::get_note_display_info( note ) );
    return remove_color_tags( pos == std::string::npos ? note : note.substr( pos ) );
}

bool map_search_match( const std::string &text, const std::string &filter )
{
    if( filter.empty() ) {
        return false;
    }
    bool found = false;
    size_t start = 0;
    while( start <= filter.size() ) {
        const size_t comma = filter.find( ',', start );
        std::string term = comma == std::string::npos
                           ? filter.substr( start ) : filter.substr( start, comma - start );
        start = comma == std::string::npos ? filter.size() + 1 : comma + 1;
        const size_t first = term.find_first_not_of( " \t" );
        const size_t last = term.find_last_not_of( " \t" );
        if( first == std::string::npos ) {
            continue;
        }
        term = term.substr( first, last - first + 1 );
        bool exclude = false;
        if( !term.empty() && term[0] == '-' ) {
            exclude = true;
            term.erase( term.begin() );
        }
        if( term.empty() ) {
            continue;
        }
        if( hub::search_match( text, term ) ) {
            if( exclude ) {
                return false;
            }
            found = true;
        }
    }
    return found;
}

void run_map_search( map_state &s )
{
    const std::string term( s.search_buf );
    s.search_results.clear();
    s.search_sel = 0;
    s.search_done = true;
    if( term.empty() ) {
        return;
    }
    std::set<tripoint_abs_omt> seen;
    const int z = s.z;
    for( const point_abs_om &om_pos : overmap_buffer.get_generated_overmap_positions() ) {
        overmap *om = overmap_buffer.get_existing( om_pos );
        if( om == nullptr ) {
            continue;
        }
        for( int x = 0; x < OMAPX; ++x ) {
            for( int y = 0; y < OMAPY; ++y ) {
                const tripoint_om_omt local( x, y, z );
                const om_vision_level vis = om->seen( local );
                if( vis == om_vision_level::unseen ) {
                    continue;
                }
                const std::string name = remove_color_tags( om->ter( local )->get_name( vis ) );
                if( !map_search_match( name, term ) ) {
                    continue;
                }
                const point_abs_omt global_xy = project_combine( om->pos(), local.xy() );
                const tripoint_abs_omt global( global_xy, z );
                if( seen.insert( global ).second ) {
                    s.search_results.emplace_back( global, name );
                }
            }
        }
    }
    for( const std::pair<point_abs_omt, std::string> &note :
         overmap_buffer.get_all_notes( z ) ) {
        const std::string body = note_body( note.second );
        if( !map_search_match( body.empty() ? note.second : body, term ) &&
            !map_search_match( note.second, term ) ) {
            continue;
        }
        const tripoint_abs_omt pos( note.first, z );
        if( seen.insert( pos ).second ) {
            s.search_results.emplace_back( pos, body.empty() ? ui_txt( "Note" ) : body );
        }
    }
    std::sort( s.search_results.begin(), s.search_results.end(),
    [&]( const std::pair<tripoint_abs_omt, std::string> &a,
         const std::pair<tripoint_abs_omt, std::string> &b ) {
        const int da = std::max( std::abs( a.first.x() - s.sel_x ),
                                 std::abs( a.first.y() - s.sel_y ) );
        const int db = std::max( std::abs( b.first.x() - s.sel_x ),
                                 std::abs( b.first.y() - s.sel_y ) );
        return da < db;
    } );
}

void draw_map_context_menu( map_state &s, const ImVec2 &canvas_pos, const ImVec2 &canvas_size )
{
    if( !s.context_open ) {
        return;
    }
    const float fs = ImGui::GetFontSize();
    const bool has_note = overmap_buffer.has_note( s.context_cell );
    const int danger_radius = overmap_buffer.note_danger_radius( s.context_cell );
    const bool explored = overmap_buffer.is_explored( s.context_cell );
    const tripoint_abs_omt cell = s.context_cell;

    struct menu_entry {
        std::string label;
        bool separator_before = false;
        std::function<void()> action;
    };
    std::vector<menu_entry> entries;
    const auto add = [&entries]( const std::string &label, bool separator_before,
                                 std::function<void()> action ) {
        entries.push_back( menu_entry{ label, separator_before, std::move( action ) } );
    };

    add( ui_txt( "Search" ), false, [&s]() {
        open_search( s );
    } );
    add( has_note ? ui_txt( "Edit note" ) : ui_txt( "Add note" ), true,
         [&s, cell]() {
        open_note_editor( s, cell, false );
    } );
    add( ui_txt( "Notes" ), false, [&s]() {
        open_note_list( s );
    } );
    if( has_note ) {
        add( ui_txt( "Delete note" ), false, [&s, cell]() {
            open_confirm( s, map_state::confirm_kind::delete_note, false );
            s.modal_target = cell;
        } );
    }
    if( danger_radius >= 0 ) {
        add( ui_txt( "Remove danger mark" ), true, [&s, cell]() {
            open_confirm( s, map_state::confirm_kind::remove_danger, false );
            s.modal_target = cell;
        } );
    } else {
        add( ui_txt( "Mark dangerous" ), true, [&s, cell, has_note]() {
            if( has_note ) {
                open_danger( s, cell );
            } else {
                open_note_editor( s, cell, false );
                s.danger_after_note = true;
            }
        } );
    }
    add( explored ? ui_txt( "Mark unexplored" ) : ui_txt( "Mark explored" ), false,
         [&s, cell]() {
        overmap_buffer.toggle_explored( cell );
        s.dirty = true;
    } );
    add( ui_txt( "Preview route" ), true, [&s, cell]() {
        preview_route( s, cell );
    } );
    add( ui_txt( "Center" ), false, [&s, cell]() {
        select_cell( s, cell.x(), cell.y(), true );
    } );
    add( s.rail_collapsed ? ui_txt( "Show panel" ) : ui_txt( "Hide panel" ), true,
         [&s]() {
        s.rail_collapsed = !s.rail_collapsed;
        if( !s.rail_collapsed ) {
            s.focus_id = fi_note;
            s.focus_scroll = true;
        } else {
            s.focus_id = fi_none;
            s.focus_entries.clear();
        }
    } );

    float label_w = 0.0f;
    int separators = 0;
    for( const menu_entry &entry : entries ) {
        label_w = std::max( label_w, ImGui::CalcTextSize( entry.label.c_str() ).x );
        if( entry.separator_before ) {
            ++separators;
        }
    }
    const ImGuiStyle &style = ImGui::GetStyle();
    const float pad_x = fs * 1.05f;
    const float pad_y = fs * 0.70f;
    const float row_h = ImGui::GetFrameHeight();
    const float gap = fs * 0.18f;
    const float sep_h = 1.0f + style.ItemSpacing.y * 2.0f;
    float width = std::clamp( label_w + pad_x * 2.0f, fs * 7.5f, fs * 16.0f );
    width = std::min( width, std::max( fs * 4.0f, canvas_size.x - 8.0f ) );
    float height = pad_y * 2.0f + static_cast<float>( entries.size() ) * row_h +
                   static_cast<float>( separators ) * sep_h +
                   static_cast<float>( std::max( 0, static_cast<int>( entries.size() ) - 1 ) ) * gap;
    // The child's trailing ItemSpacing is easy to undercount; leave a little
    // room so the last row is never clipped by the fixed-height child.
    height += fs * 0.4f;
    height = std::min( height, std::max( fs * 3.0f, canvas_size.y - 8.0f ) );

    ImVec2 pos = s.context_pos;
    pos.x = std::clamp( pos.x, canvas_pos.x + 4.0f,
                        std::max( canvas_pos.x + 4.0f,
                                  canvas_pos.x + canvas_size.x - width - 4.0f ) );
    pos.y = std::clamp( pos.y, canvas_pos.y + 4.0f,
                        std::max( canvas_pos.y + 4.0f,
                                  canvas_pos.y + canvas_size.y - height - 4.0f ) );
    const ImVec2 end( pos.x + width, pos.y + height );
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled( pos, end, IM_COL32( 19, 21, 26, 248 ), 5.0f );
    dl->AddRect( pos, end, IM_COL32( 92, 98, 110, 255 ), 5.0f );
    ImGui::SetCursorScreenPos( pos );
    ImGui::PushStyleColor( ImGuiCol_ChildBg, ImVec4( 0.0f, 0.0f, 0.0f, 0.0f ) );
    ImGui::PushStyleColor( ImGuiCol_HeaderHovered, ImVec4( 0.22f, 0.31f, 0.44f, 0.95f ) );
    ImGui::PushStyleColor( ImGuiCol_HeaderActive, ImVec4( 0.27f, 0.39f, 0.56f, 1.0f ) );
    ImGui::PushStyleColor( ImGuiCol_Separator, ImVec4( 0.36f, 0.39f, 0.46f, 0.55f ) );
    ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( pad_x, pad_y ) );
    ImGui::PushStyleVar( ImGuiStyleVar_ItemSpacing, ImVec2( 0.0f, gap ) );
    ImGui::BeginChild( "##map_context", ImVec2( width, height ),
                       ImGuiChildFlags_AlwaysUseWindowPadding,
                       ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                       ImGuiWindowFlags_NoBackground );
    for( size_t i = 0; i < entries.size(); ++i ) {
        if( entries[i].separator_before ) {
            ImGui::Separator();
        }
        // Selectable does not accept a negative width (unlike Button): it
        // would set the text clip rectangle to zero and render no label.
        // SpanAvailWidth with a zero x-size makes the row fill the child.
        const bool selected = ImGui::Selectable( entries[i].label.c_str(), false,
                                                 ImGuiSelectableFlags_SpanAvailWidth,
                                                 ImVec2( 0.0f, row_h ) );
        if( selected ) {
            s.context_open = false;
            entries[i].action();
            break;
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar( 2 );
    ImGui::PopStyleColor( 4 );
    // A left click outside the menu dismisses it.  Clicks on its rows have
    // already closed it above.
    if( s.context_open && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) &&
        !ImGui::IsMouseHoveringRect( pos, end ) ) {
        s.context_open = false;
    }
}
void draw_map_modal( map_state &s, const ImVec2 &canvas_pos, const ImVec2 &canvas_size )
{
    if( s.modal == map_state::modal_kind::none ) {
        return;
    }
    // Text widgets consume Esc before the shell input loop can see it, so the
    // editor closes itself while ImGui owns the keyboard.  Other modals let
    // map_input handle QUIT, which keeps Esc from closing the whole shell.
    if( ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed( ImGuiKey_Escape ) ) {
        cancel_modal( s );
        return;
    }

    const float fs = ImGui::GetFontSize();
    float width = fs * 34.0f;
    float height = fs * 15.0f;
    if( s.modal == map_state::modal_kind::note_list ) {
        width = fs * 52.0f;
        height = fs * 28.0f;
    } else if( s.modal == map_state::modal_kind::search ) {
        width = fs * 48.0f;
        height = fs * 28.0f;
    } else if( s.modal == map_state::modal_kind::danger ) {
        width = fs * 36.0f;
        height = fs * 12.0f;
    } else if( s.modal == map_state::modal_kind::confirm ) {
        width = fs * 36.0f;
        height = fs * 9.0f;
    }
    width = std::min( width, canvas_size.x - fs * 2.0f );
    height = std::min( height, canvas_size.y - fs * 2.0f );
    // Drawn as a child of the page, after the canvas and rail: a separate ImGui
    // window was not reliably visible above the shell window.  The child also
    // keeps map_input in charge of Esc, unlike a popup (the shell swallows all
    // keys while any popup is open).
    const ImVec2 modal_pos( canvas_pos.x + ( canvas_size.x - width ) * 0.5f,
                            canvas_pos.y + ( canvas_size.y - height ) * 0.5f );
    // Paint an opaque backdrop in the page draw list first: the child body's
    // own background can be clipped by the scroll region, which let the map
    // show through under the controls.
    ImDrawList *modal_dl = ImGui::GetWindowDrawList();
    const ImVec2 modal_br( modal_pos.x + width, modal_pos.y + height );
    modal_dl->AddRectFilled( modal_pos, modal_br, IM_COL32( 18, 18, 20, 255 ), 4.0f );
    modal_dl->AddRect( modal_pos, modal_br, IM_COL32( 90, 90, 100, 255 ), 4.0f );
    ImGui::SetCursorScreenPos( modal_pos );
    ImGui::PushStyleColor( ImGuiCol_ChildBg, ImVec4( 0.07f, 0.07f, 0.08f, 1.0f ) );
    ImGui::PushStyleVar( ImGuiStyleVar_ChildRounding, 4.0f );
    const bool open = ImGui::BeginChild( "##map_modal", ImVec2( width, height ), true,
                                        ImGuiWindowFlags_NoScrollbar |
                                        ImGuiWindowFlags_NoScrollWithMouse );
    if( open ) {
        const tripoint_abs_omt &target = s.modal_target;
        if( s.modal == map_state::modal_kind::note_editor ) {
            ImGui::Text( "%s: %d, %d, %d", ui_txt( "Note" ), target.x(), target.y(), target.z() );
            ImGui::TextDisabled( "%s",
                                 ui_txt( "Type GLYPH:TEXT for a symbol, COLOR;TEXT for a color." ) );
            ImGui::TextDisabled( "%s", ui_txt( "Examples: B:Base | g;Loot | !:R;Minefield" ) );
            if( s.note_focus ) {
                ImGui::SetKeyboardFocusHere();
                s.note_focus = false;
            }
            ImGui::InputTextMultiline( "##note_text", s.note_buf, sizeof( s.note_buf ),
                                       ImVec2( -1.0f, fs * 5.0f ) );
            const std::string current( s.note_buf );
            const std::tuple<char, nc_color, size_t> info =
                overmap_ui::get_note_display_info( current );
            ImGui::TextDisabled( "%s", ui_txt( "Preview" ) );
            nc_color note_color = std::get<1>( info );
            ImGui::PushStyleColor( ImGuiCol_Text, cataimgui::imvec4_from_color( note_color ) );
            ImGui::Text( "%c  %s", std::get<0>( info ), note_body( current ).c_str() );
            ImGui::PopStyleColor();
            ImGui::Separator();
            if( ImGui::Button( ui_txt( "Save" ) ) ) {
                save_note( s );
            }
            ImGui::SameLine();
            if( ImGui::Button( ui_txt( "Cancel" ) ) ) {
                cancel_modal( s );
            }
            if( !s.note_original.empty() ) {
                ImGui::SameLine();
                if( ImGui::Button( ui_txt( "Delete" ) ) ) {
                    open_confirm( s, map_state::confirm_kind::delete_note, s.note_from_list );
                }
            }
        } else if( s.modal == map_state::modal_kind::note_list ) {
            ImGui::Text( "%s (%zu)", ui_txt( "Map notes" ), s.notes.size() );
            ImGui::BeginChild( "##note_list", ImVec2( 0.0f, fs * 19.0f ), true );
            for( int i = 0; i < static_cast<int>( s.notes.size() ); ++i ) {
                const std::tuple<char, nc_color, size_t> info =
                    overmap_ui::get_note_display_info( s.notes[i].second );
                const std::string body = note_body( s.notes[i].second );
                const int distance = std::max( std::abs( s.notes[i].first.x() - s.sel_x ),
                                                std::abs( s.notes[i].first.y() - s.sel_y ) );
                const std::string row = string_format( "[%c] %s  (%d)", std::get<0>( info ),
                                                       body.empty() ? ui_txt( "(no text)" ) : body.c_str(),
                                                       distance );
                nc_color note_color = std::get<1>( info );
                ImGui::PushStyleColor( ImGuiCol_Text,
                                       cataimgui::imvec4_from_color( note_color ) );
                if( ImGui::Selectable( row.c_str(), i == s.note_sel,
                                       ImGuiSelectableFlags_AllowDoubleClick ) ) {
                    s.note_sel = i;
                }
                if( ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) {
                    select_cell( s, s.notes[i].first.x(), s.notes[i].first.y(), true );
                    s.modal = map_state::modal_kind::none;
                }
                ImGui::PopStyleColor();
            }
            ImGui::EndChild();
            const bool has = s.note_sel >= 0 && s.note_sel < static_cast<int>( s.notes.size() );
            ImGui::BeginDisabled( !has );
            if( ImGui::Button( ui_txt( "Center" ) ) ) {
                select_cell( s, s.notes[s.note_sel].first.x(), s.notes[s.note_sel].first.y(), true );
                s.modal = map_state::modal_kind::none;
            }
            ImGui::SameLine();
            if( ImGui::Button( ui_txt( "Edit" ) ) ) {
                open_note_editor( s, tripoint_abs_omt( s.notes[s.note_sel].first, s.z ), true );
            }
            ImGui::SameLine();
            if( ImGui::Button( ui_txt( "Delete" ) ) ) {
                s.modal_target = tripoint_abs_omt( s.notes[s.note_sel].first, s.z );
                open_confirm( s, map_state::confirm_kind::delete_note, true );
            }
            ImGui::SameLine();
            if( ImGui::Button( ui_txt( "Mark dangerous" ) ) ) {
                open_danger( s, tripoint_abs_omt( s.notes[s.note_sel].first, s.z ), true );
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if( ImGui::Button( ui_txt( "Close" ) ) ) {
                s.modal = map_state::modal_kind::none;
            }
        } else if( s.modal == map_state::modal_kind::search ) {
            ImGui::TextUnformatted( ui_txt( "Search known overmaps" ) );
            ImGui::TextDisabled( "%s",
                                 ui_txt( "Only seen terrain and notes; pinyin and initials work; comma "
                                         "separated includes, leading minus excludes." ) );
            if( s.search_focus ) {
                ImGui::SetKeyboardFocusHere();
                s.search_focus = false;
            }
            const bool enter = ImGui::InputText( "##map_search", s.search_buf, sizeof( s.search_buf ),
                                                 ImGuiInputTextFlags_EnterReturnsTrue );
            if( enter || ImGui::Button( ui_txt( "Search" ) ) ) {
                run_map_search( s );
            }
            if( s.search_done ) {
                ImGui::TextDisabled( "%s: %zu", ui_txt( "Results" ), s.search_results.size() );
                ImGui::BeginChild( "##search_results", ImVec2( 0.0f, fs * 18.0f ), true );
                for( int i = 0; i < static_cast<int>( s.search_results.size() ); ++i ) {
                    const tripoint_abs_omt &pos = s.search_results[i].first;
                    const int distance = std::max( std::abs( pos.x() - s.sel_x ),
                                                    std::abs( pos.y() - s.sel_y ) );
                    const std::string row = string_format( "[%d,%d] %s  (%d)", pos.x(), pos.y(),
                                                           s.search_results[i].second.c_str(),
                                                           distance );
                    if( ImGui::Selectable( row.c_str(), i == s.search_sel,
                                           ImGuiSelectableFlags_AllowDoubleClick ) ) {
                        s.search_sel = i;
                    }
                    if( ImGui::IsItemHovered() &&
                        ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) {
                        select_cell( s, pos.x(), pos.y(), true );
                        s.modal = map_state::modal_kind::none;
                    }
                }
                ImGui::EndChild();
                const bool has = s.search_sel >= 0 &&
                                 s.search_sel < static_cast<int>( s.search_results.size() );
                ImGui::BeginDisabled( !has );
                if( ImGui::Button( ui_txt( "Center" ) ) ) {
                    const tripoint_abs_omt pos = s.search_results[s.search_sel].first;
                    select_cell( s, pos.x(), pos.y(), true );
                    s.modal = map_state::modal_kind::none;
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
            } else {
                ImGui::SameLine();
            }
            if( ImGui::Button( ui_txt( "Close" ) ) ) {
                s.modal = map_state::modal_kind::none;
            }
        } else if( s.modal == map_state::modal_kind::danger ) {
            ImGui::Text( "%s: %d, %d, %d", ui_txt( "Dangerous area" ), target.x(), target.y(),
                         target.z() );
            ImGui::TextWrapped( "%s", ui_txt( "Danger radius in overmap squares (0-20)" ) );
            ImGui::InputInt( "##danger_radius", &s.danger_radius, 0, 0 );
            s.danger_radius = std::clamp( s.danger_radius, 0, 20 );
            if( ImGui::Button( ui_txt( "Apply" ) ) ) {
                apply_danger( s, s.danger_radius, true );
            }
            ImGui::SameLine();
            if( ImGui::Button( ui_txt( "Remove mark" ) ) ) {
                apply_danger( s, 0, false );
            }
            ImGui::SameLine();
            if( ImGui::Button( ui_txt( "Cancel" ) ) ) {
                s.modal = map_state::modal_kind::none;
            }
        } else if( s.modal == map_state::modal_kind::confirm ) {
            ImGui::TextWrapped( "%s", s.confirm == map_state::confirm_kind::delete_note
                               ? ui_txt( "Really delete note?" )
                               : ui_txt( "Remove dangerous mark?" ) );
            if( ImGui::Button( ui_txt( "Confirm" ) ) ) {
                if( s.confirm == map_state::confirm_kind::delete_note ) {
                    delete_note_now( s, s.confirm_from_list );
                } else {
                    overmap_buffer.mark_note_dangerous( s.modal_target, 0, false );
                    s.dirty = true;
                    s.modal = s.confirm_from_list ? map_state::modal_kind::note_list
                              : map_state::modal_kind::none;
                }
            }
            ImGui::SameLine();
            if( ImGui::Button( ui_txt( "Cancel" ) ) ) {
                cancel_modal( s );
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

} // namespace

static bool g_map_return_valid = false;
static hub::page g_map_return_page = hub::page::mission;

void map_release()
{
    map_state &s = ms();
    // A native look/debug hand-off reopens this page; keep the mission return
    // destination across that round trip.  Any other leave drops it.
    if( s.pending == map_state::pending_native::none ) {
        g_map_return_valid = false;
    }
    s.cur = tex_view();
    s.old = tex_view();
    s.fade_start = -1.0;
    s.pool.clear();
    s.pool_w = 0;
    s.pool_h = 0;
    s.dirty = true;
    s.dragging = false;
    s.context_open = false;
    s.search_inline = false;
    s.focus_id = fi_none;
    s.focus_entries.clear();
    clear_route( s, true );
    close_modal( s );
    s.overlays = true;
    if( s.pending != map_state::pending_native::none ) {
        const map_state::pending_native kind = s.pending;
        const tripoint_abs_omt pos = s.editor_pos;
        s.pending = map_state::pending_native::none;
        // The shell window is gone by the time this runs; show the native
        // screen here, then return to the same cell when it closes.
        uistate.open_menu = [kind, pos]() {
            if( kind == map_state::pending_native::debug_editor ) {
                ui::omap::display_editor_at( pos );
            } else if( kind == map_state::pending_native::look ) {
                tripoint_abs_ms abs = project_to<coords::ms>( pos );
                tripoint_bub_ms rel = get_map().get_bub( abs );
                tripoint_bub_ms copy = rel;
                g->look_around( true, copy, rel, false, false, false, false, rel );
            }
            uistate.open_menu = [pos]() {
                open_map_at( pos );
            };
        };
    }
}

static bool g_open_at_valid = false;
static tripoint_abs_omt g_open_at;

static bool g_page_request = false;
static hub::page g_requested_page = hub::page::map;

bool map_take_page_request( hub::page &page )
{
    if( !g_page_request ) {
        return false;
    }
    g_page_request = false;
    page = g_requested_page;
    return true;
}

bool map_close_requested()
{
    map_state &s = ms();
    const bool requested = s.close_requested;
    s.close_requested = false;
    return requested;
}

void map_on_open()
{
    map_state &s = ms();
    const tripoint_abs_omt player = get_avatar().pos_abs_omt();
    const tripoint_abs_omt focus = g_open_at_valid ? g_open_at : player;
    g_open_at_valid = false;
    s.focus_id = fi_none;
    s.focus_entries.clear();
    if( !s.valid ) {
        s.scale = 16.0f;
        s.valid = true;
    }
    s.cx = focus.x() + 0.5;
    s.cy = focus.y() + 0.5;
    s.z = focus.z();
    s.sel_x = focus.x();
    s.sel_y = focus.y();
    s.dirty = true;
    s.city_checked = false;
    s.overlay_phase = true;
    s.last_blink = ImGui::GetTime();
    s.blink_instant = false;
    s.last_change = ImGui::GetTime();
    close_modal( s );
}

void open_map()
{
    g_map_return_valid = false;
    open_shell( hub::page::map );
}

void open_map_at( const tripoint_abs_omt &focus )
{
    g_open_at = focus;
    g_open_at_valid = true;
    // Reopening after a native hand-off must keep the page that asked for the
    // map as the Esc destination; open_map() is the fresh entry and clears it.
    open_shell( hub::page::map );
}

void request_map_at( const tripoint_abs_omt &focus )
{
    g_open_at = focus;
    g_open_at_valid = true;
    g_map_return_valid = true;
    g_map_return_page = hub::page::mission;
    g_page_request = true;
    g_requested_page = hub::page::map;
}

void draw_inline_search( map_state &s, float fs )
{
    if( !s.search_inline ) {
        return;
    }
    if( ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed( ImGuiKey_Escape ) ) {
        s.search_inline = false;
        return;
    }
    ImGui::TextUnformatted( ui_txt( "Search known overmaps" ) );
    ImGui::TextDisabled( "%s",
                         ui_txt( "Only seen terrain and notes; pinyin and initials work; comma "
                                 "separated includes, leading minus excludes." ) );
    if( s.search_focus ) {
        ImGui::SetKeyboardFocusHere();
        s.search_focus = false;
    }
    const bool enter = ImGui::InputText( "##inline_map_search", s.search_buf,
                                         sizeof( s.search_buf ),
                                         ImGuiInputTextFlags_EnterReturnsTrue );
    const std::string search_label = std::string( ui_txt( "Search" ) ) + "##inline";
    const std::string close_label = std::string( ui_txt( "Close" ) ) + "##inline";
    if( enter || ImGui::Button( search_label.c_str() ) ) {
        run_map_search( s );
        // Leave the text box so arrow keys can immediately walk the result
        // list; click the field again to refine the query.
        ImGui::ClearActiveID();
    }
    ImGui::SameLine();
    if( ImGui::Button( close_label.c_str() ) ) {
        s.search_inline = false;
        return;
    }
    if( s.search_done ) {
        ImGui::TextDisabled( "%s: %zu", ui_txt( "Results" ), s.search_results.size() );
        ImGui::BeginChild( "##inline_search_results", ImVec2( 0.0f, fs * 12.0f ), true );
        for( int i = 0; i < static_cast<int>( s.search_results.size() ); ++i ) {
            ImGui::PushID( i );
            const tripoint_abs_omt &pos = s.search_results[i].first;
            const int distance = std::max( std::abs( pos.x() - s.sel_x ),
                                            std::abs( pos.y() - s.sel_y ) );
            const std::string row = string_format( "[%d,%d] %s  (%d)", pos.x(), pos.y(),
                                                   s.search_results[i].second.c_str(),
                                                   distance );
            if( ImGui::Selectable( row.c_str(), i == s.search_sel ) ) {
                s.search_sel = i;
                s.z = pos.z();
                select_cell( s, pos.x(), pos.y(), true );
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
    }
    ImGui::Separator();
}

void draw_map_page()
{
    map_state &s = ms();
    if( !s.valid ) {
        map_on_open();
    }
    const float fs = ImGui::GetFontSize();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if( avail.x <= fs * 4.0f || avail.y <= fs * 4.0f ) {
        return;
    }
    const bool rail_visible = !s.rail_collapsed;
    const float divider_w = rail_visible ? fs * 0.8f : 0.0f;
    const float rail_share = s.rail_pct > 0.0f ? s.rail_pct :
                             ( uistate.map_shell_rail_pct > 0
                               ? uistate.map_shell_rail_pct / 100.0f : 0.27f );
    const float rail_min = std::min( fs * 18.0f, avail.x * 0.5f );
    const float rail_max = std::max( rail_min, avail.x * 0.52f );
    const float rail_w = rail_visible ? std::clamp( avail.x * rail_share, rail_min,
                           rail_max ) : 0.0f;
    const float strip_w = rail_visible ? 0.0f : fs * 1.45f;
    const float canvas_w = std::max( fs * 4.0f, avail.x - rail_w - divider_w - strip_w );
    const float canvas_h = std::max( fs * 4.0f, avail.y );
    const ImVec2 canvas_pos = ImGui::GetCursorScreenPos();
    const ImVec2 canvas_size( canvas_w, canvas_h );

    // The vanilla overmap alternates the overlay layer every BLINK_SPEED ms.
    // The page keeps the base Overlays switch stable and only alternates this
    // phase, so the checkbox does not flicker with the timer.
    const double blink_now = ImGui::GetTime();
    const int blink_ms = std::max( 1, get_option<int>( "BLINK_SPEED" ) );
    if( uistate.overmap_blinking && s.overlays ) {
        if( s.last_blink <= 0.0 ) {
            s.last_blink = blink_now;
        }
        if( blink_now - s.last_blink >= blink_ms / 1000.0 ) {
            s.overlay_phase = !s.overlay_phase;
            s.last_blink = blink_now;
            s.dirty = true;
            s.blink_instant = true;
        }
    } else {
        if( !s.overlay_phase ) {
            s.overlay_phase = true;
            s.dirty = true;
        }
        s.last_blink = blink_now;
    }
    ensure_texture( static_cast<int>( canvas_w ), static_cast<int>( canvas_h ) );
    const float px = px_per_omt( s );

    ImGuiIO &io = ImGui::GetIO();
    ImGui::SetCursorScreenPos( canvas_pos );
    ImGui::InvisibleButton( "##map_canvas", canvas_size,
                            ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight );
    const bool hovered = ImGui::IsItemHovered();
    const bool interactive = s.modal == map_state::modal_kind::none;
    const ImVec2 centre( canvas_pos.x + canvas_size.x * 0.5f,
                         canvas_pos.y + canvas_size.y * 0.5f );

    if( interactive && ImGui::IsItemActivated() ) {
        s.focus_id = fi_none;
        s.dragging = true;
        s.drag_start = io.MousePos;
        // IsMouseDoubleClicked is true on the second press, not on release.
        s.double_click = ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left );
    }
    if( s.dragging && ( ImGui::IsMouseDown( ImGuiMouseButton_Left ) ||
                        ImGui::IsMouseDown( ImGuiMouseButton_Right ) ) ) {
        if( io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f ) {
            s.cx -= io.MouseDelta.x / px;
            s.cy -= io.MouseDelta.y / px;
            s.last_change = ImGui::GetTime();
        }
    } else if( s.dragging ) {
        s.dragging = false;
        // Only a left click selects; a right drag is just a pan.  Compare the
        // pointer with the press position instead of accumulating per-frame
        // deltas, which could swallow a quick click made while moving the mouse.
        const bool released = ImGui::IsMouseReleased( ImGuiMouseButton_Left );
        const bool released_right = ImGui::IsMouseReleased( ImGuiMouseButton_Right );
        const float moved = std::abs( io.MousePos.x - s.drag_start.x ) +
                            std::abs( io.MousePos.y - s.drag_start.y );
        const bool over_canvas = ImGui::IsMouseHoveringRect(
                                     canvas_pos, ImVec2( canvas_pos.x + canvas_size.x,
                                                         canvas_pos.y + canvas_size.y ) );
        const double omx = s.cx + ( io.MousePos.x - centre.x ) / px;
        const double omy = s.cy + ( io.MousePos.y - centre.y ) / px;
        const tripoint_abs_omt clicked( static_cast<int>( std::floor( omx ) ),
                                        static_cast<int>( std::floor( omy ) ), s.z );
        if( released && moved < 4.0f && over_canvas ) {
            // A click only selects.  Double-click also brings the cell to the
            // centre, so a plain click never moves the view.
            select_cell( s, clicked.x(), clicked.y(), s.double_click );
        } else if( released_right && moved < 4.0f && over_canvas ) {
            // Right click (not right drag) opens the action menu on this cell.
            select_cell( s, clicked.x(), clicked.y(), false );
            s.context_cell = clicked;
            s.context_pos = io.MousePos;
            s.context_open = true;
            s.context_opened_at = ImGui::GetTime();
        }
        s.double_click = false;
        // A drag only pans the camera; it never changes the selection.
    }

    if( interactive && hovered && io.MouseWheel != 0.0f ) {
        const double ax = io.MousePos.x - centre.x;
        const double ay = io.MousePos.y - centre.y;
        set_scale_at( s, s.scale * std::pow( 1.2f, io.MouseWheel ), ax, ay );
    }

    s.hover_valid = false;
    if( interactive && hovered && !s.dragging ) {
        const double hx = s.cx + ( io.MousePos.x - centre.x ) / px;
        const double hy = s.cy + ( io.MousePos.y - centre.y ) / px;
        s.hover_x = static_cast<int>( std::floor( hx ) );
        s.hover_y = static_cast<int>( std::floor( hy ) );
        s.hover_valid = true;
    }

    const double now = ImGui::GetTime();
    if( now - s.last_change > ZOOM_SETTLE_SECONDS ) {
        const int target = std::clamp( static_cast<int>( std::lround( s.scale ) ), 4, 64 );
        if( target != s.cur.scale ) {
            s.dirty = true;
        }
    }
    if( s.old.tex && now - s.fade_start > FADE_SECONDS ) {
        s.old = tex_view();
        s.fade_start = -1.0;
    }

    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->PushClipRect( canvas_pos, ImVec2( canvas_pos.x + canvas_size.x, canvas_pos.y + canvas_size.y ),
                      true );
    if( s.cur.tex ) {
        if( s.old.tex ) {
            const float t = std::clamp( static_cast<float>( ( now - s.fade_start ) / FADE_SECONDS ),
                                        0.0f, 1.0f );
            draw_texture( dl, s, s.old, canvas_pos, canvas_size, IM_COL32( 255, 255, 255, 255 ) );
            draw_texture( dl, s, s.cur, canvas_pos, canvas_size,
                          IM_COL32( 255, 255, 255, static_cast<int>( t * 255.0f ) ) );
        } else {
            draw_texture( dl, s, s.cur, canvas_pos, canvas_size, IM_COL32( 255, 255, 255, 255 ) );
        }
        draw_labels( dl, s, canvas_pos, canvas_size );
        draw_mission_markers( dl, s, canvas_pos, canvas_size );
        if( s.hover_valid && ( s.hover_x != s.sel_x || s.hover_y != s.sel_y ) ) {
            const ImVec2 hp = cell_screen( s, canvas_pos, canvas_size, s.hover_x, s.hover_y );
            dl->AddRect( hp, ImVec2( hp.x + px, hp.y + px ), IM_COL32( 220, 220, 220, 120 ),
                         0.0f, 0, 1.0f );
        }
        if( s.hover_valid && !s.dragging &&
            ( s.hover_x != s.sel_x || s.hover_y != s.sel_y ) ) {
            const tripoint_abs_omt hover( s.hover_x, s.hover_y, s.z );
            const om_vision_level hvis = overmap_buffer.seen( hover );
            std::string tip = hvis == om_vision_level::unseen
                              ? ui_txt( "Unexplored" )
                              : remove_color_tags( overmap_buffer.ter( hover )->get_name( hvis ) );
            if( uistate.overmap_show_map_notes ) {
                const std::string note = note_text_at( hover );
                if( !note.empty() ) {
                    tip += "\n" + note;
                }
            }
            if( !tip.empty() ) {
                const float wrap_w = std::min( canvas_size.x * 0.55f, fs * 26.0f );
                const ImVec2 tsize = ImGui::CalcTextSize( tip.c_str(), nullptr, false, wrap_w );
                ImVec2 tp( io.MousePos.x + 14.0f, io.MousePos.y + 14.0f );
                tp.x = std::clamp( tp.x, canvas_pos.x + 4.0f,
                                   canvas_pos.x + canvas_size.x - tsize.x - 8.0f );
                tp.y = std::clamp( tp.y, canvas_pos.y + 4.0f,
                                   canvas_pos.y + canvas_size.y - tsize.y - 8.0f );
                dl->AddRectFilled( ImVec2( tp.x - 4.0f, tp.y - 2.0f ),
                                   ImVec2( tp.x + tsize.x + 4.0f, tp.y + tsize.y + 2.0f ),
                                   IM_COL32( 0, 0, 0, 190 ), 3.0f );
                dl->AddText( ImGui::GetFont(), ImGui::GetFontSize(), tp,
                             IM_COL32( 235, 235, 235, 255 ), tip.c_str(), nullptr, wrap_w );
            }
        }
    } else {
        dl->AddRectFilled( canvas_pos, ImVec2( canvas_pos.x + canvas_size.x,
                                               canvas_pos.y + canvas_size.y ), IM_COL32( 0, 0, 0, 255 ) );
        composition_hint( dl, canvas_pos, canvas_size, ui_txt( "Map texture unavailable" ) );
    }
    dl->PopClipRect();

    if( rail_visible ) {
    // Splitter between canvas and rail: drag it to set the rail width.  It is
    // a plain InvisibleButton so the shell keeps owning the mouse.
    ImGui::SetCursorScreenPos( ImVec2( canvas_pos.x + canvas_size.x, canvas_pos.y ) );
    ImGui::InvisibleButton( "##map_split", ImVec2( divider_w, canvas_size.y ) );
    const bool split_active = ImGui::IsItemActive();
    const bool split_hovered = ImGui::IsItemHovered();
    if( split_active || split_hovered ) {
        ImGui::SetMouseCursor( ImGuiMouseCursor_ResizeEW );
    }
    if( split_active ) {
        const float page_right = canvas_pos.x + avail.x;
        const float new_rail = page_right - ( ImGui::GetIO().MousePos.x + divider_w * 0.5f );
        s.rail_pct = std::clamp( new_rail / std::max( 1.0f, avail.x ), 0.18f, 0.52f );
        uistate.map_shell_rail_pct = std::max( 1, std::min( 99,
                                      static_cast<int>( std::lround( s.rail_pct * 100.0f ) ) ) );
    }
    const ImVec2 split_min = ImGui::GetItemRectMin();
    const ImVec2 split_max = ImGui::GetItemRectMax();
    const float split_x = ( split_min.x + split_max.x ) * 0.5f;
    const ImU32 split_col = split_active ? ImGui::GetColorU32( ImGuiCol_Text ) :
                            split_hovered ? ImGui::GetColorU32( ImGuiCol_TextDisabled ) :
                            ImGui::GetColorU32( ImGuiCol_Border );
    ImGui::GetWindowDrawList()->AddLine( ImVec2( split_x, split_min.y ),
                                         ImVec2( split_x, split_max.y ), split_col, 1.0f );

    ImGui::SetCursorScreenPos( ImVec2( canvas_pos.x + canvas_size.x + divider_w, canvas_pos.y ) );
    ImGui::BeginChild( "##map_rail", ImVec2( rail_w, canvas_size.y ), false );
    const tripoint_abs_omt selected( s.sel_x, s.sel_y, s.z );
    const om_vision_level vis = overmap_buffer.seen( selected );
    const avatar &u = get_avatar();
    const tripoint_abs_omt player = u.pos_abs_omt();
    const bool sel_visible = selection_visible( s, canvas_pos, canvas_size );

    // Rebuilt every frame from the controls that are actually visible.  The
    // focus id persists, so hiding a control (Delete note, route buttons) does
    // not move the ring until an arrow key looks for a neighbour.
    s.focus_entries.clear();
    const auto attach_focus = [&]( int id, std::function<void()> action ) {
        const ImVec2 mn = ImGui::GetItemRectMin();
        const ImVec2 mx = ImGui::GetItemRectMax();
        s.focus_entries.push_back( map_focus_entry{ id, mn, mx, std::move( action ) } );
        if( ImGui::IsItemClicked( ImGuiMouseButton_Left ) ) {
            s.focus_id = id;
        }
        if( s.focus_id == id ) {
            if( s.focus_scroll ) {
                ImGui::SetScrollHereY( 0.5f );
                s.focus_scroll = false;
            }
            ImDrawList *fdl = ImGui::GetWindowDrawList();
            fdl->AddRect( ImVec2( mn.x - 1.0f, mn.y - 1.0f ),
                          ImVec2( mx.x + 1.0f, mx.y + 1.0f ),
                          IM_COL32( 0, 0, 0, 220 ), 4.0f, 0, 3.0f );
            fdl->AddRect( mn, mx, IM_COL32( 255, 255, 255, 255 ), 4.0f, 0, 2.0f );
        }
    };
    const auto focus_button = [&]( const char *label, int id,
                                   std::function<void()> action, bool enabled = true ) {
        const bool pressed = ImGui::Button( label );
        if( enabled ) {
            attach_focus( id, std::move( action ) );
        }
        return pressed;
    };
    const auto focus_selectable = [&]( const char *label, bool selected, int id,
                                       std::function<void()> action ) {
        const bool pressed = ImGui::Selectable( label, selected );
        attach_focus( id, std::move( action ) );
        return pressed;
    };
    const auto focus_checkbox = [&]( const char *label, bool *value, bool marks_dirty,
                                     int id ) {
        const bool changed = ImGui::Checkbox( label, value );
        if( changed && marks_dirty ) {
            s.dirty = true;
        }
        attach_focus( id, [&s, value, marks_dirty]() {
            *value = !*value;
            if( marks_dirty ) {
                s.dirty = true;
            }
        } );
        return changed;
    };

    draw_inline_search( s, fs );
    ImGui::TextUnformatted( ui_txt( "Map" ) );
    ImGui::SameLine();
    const auto hide_rail_action = [&s]() {
        s.rail_collapsed = true;
        s.focus_id = fi_none;
    };
    if( focus_button( ui_txt( "Hide panel" ), fi_rail_hide, hide_rail_action ) ) {
        hide_rail_action();
    }
    ImGui::Separator();
    ImGui::Text( "%s: %d, %d, %d", ui_txt( "Selected" ), selected.x(), selected.y(),
                 selected.z() );
    if( !sel_visible ) {
        ImGui::TextColored( ImVec4( 1.0f, 0.86f, 0.47f, 1.0f ), "%s",
                            ui_txt( "Selection is off screen" ) );
        const auto center_top = [&s]() {
            center_on( s, s.sel_x, s.sel_y );
        };
        if( focus_button( ui_txt( "Center on selection" ), fi_center_sel_top, center_top ) ) {
            center_top();
        }
    }
    if( vis != om_vision_level::unseen ) {
        const oter_id ter = overmap_buffer.ter( selected );
        ImGui::TextWrapped( "%s", remove_color_tags( ter->get_name( vis ) ).c_str() );
        const std::string desc = remove_color_tags( overmap_buffer.get_description_at(
                                     project_to<coords::sm>( selected ) ) );
        if( !desc.empty() ) {
            ImGui::TextWrapped( "%s", desc.c_str() );
        }
    } else {
        ImGui::TextDisabled( "%s", ui_txt( "Unexplored" ) );
    }
    const std::string &raw_note = overmap_buffer.note( selected );
    if( uistate.overmap_show_map_notes && !raw_note.empty() ) {
        const std::tuple<char, nc_color, size_t> note_info =
            overmap_ui::get_note_display_info( raw_note );
        nc_color note_color = std::get<1>( note_info );
        const size_t note_pos = std::get<2>( note_info );
        const std::string note_body = remove_color_tags(
                                          note_pos == std::string::npos ? raw_note : raw_note.substr( note_pos ) );
        ImGui::Separator();
        ImGui::TextDisabled( "%s", ui_txt( "Note" ) );
        ImGui::PushStyleColor( ImGuiCol_Text, cataimgui::imvec4_from_color( note_color ) );
        ImGui::TextWrapped( "%s", note_body.c_str() );
        ImGui::PopStyleColor();
        const int danger_radius = overmap_buffer.note_danger_radius( selected );
        if( danger_radius >= 0 ) {
            ImGui::TextColored( ImVec4( 1.0f, 0.4f, 0.35f, 1.0f ), "%s (R=%d)",
                                ui_txt( "Dangerous area" ), danger_radius );
        } else if( overmap_buffer.is_marked_dangerous( selected ) ) {
            ImGui::TextColored( ImVec4( 1.0f, 0.4f, 0.35f, 1.0f ), "%s",
                                ui_txt( "In dangerous area" ) );
        }
    }
    const auto note_action = [&s, selected]() {
        open_note_editor( s, selected, false );
    };
    if( focus_button( overmap_buffer.has_note( selected ) ? ui_txt( "Edit note" )
                      : ui_txt( "Add note" ), fi_note, note_action ) ) {
        note_action();
    }
    ImGui::SameLine();
    const auto notes_action = [&s]() {
        open_note_list( s );
    };
    if( focus_button( ui_txt( "Notes" ), fi_notes, notes_action ) ) {
        notes_action();
    }
    ImGui::SameLine();
    const auto search_action = [&s]() {
        open_search( s );
    };
    if( focus_button( ui_txt( "Search" ), fi_search, search_action ) ) {
        search_action();
    }
    if( overmap_buffer.note_danger_radius( selected ) >= 0 ) {
        const auto remove_danger = [&s, selected]() {
            s.modal_target = selected;
            open_confirm( s, map_state::confirm_kind::remove_danger, false );
        };
        if( focus_button( ui_txt( "Remove danger mark" ), fi_danger, remove_danger ) ) {
            remove_danger();
        }
    } else {
        const auto mark_danger = [&s, selected]() {
            if( overmap_buffer.has_note( selected ) ) {
                open_danger( s, selected );
            } else {
                open_note_editor( s, selected, false );
                s.danger_after_note = true;
            }
        };
        if( focus_button( ui_txt( "Mark dangerous" ), fi_danger, mark_danger ) ) {
            mark_danger();
        }
    }
    if( overmap_buffer.has_note( selected ) ) {
        ImGui::SameLine();
        const auto delete_note = [&s, selected]() {
            s.modal_target = selected;
            open_confirm( s, map_state::confirm_kind::delete_note, false );
        };
        if( focus_button( ui_txt( "Delete note" ), fi_delete_note, delete_note ) ) {
            delete_note();
        }
    }
    ImGui::SameLine();
    const bool explored = overmap_buffer.is_explored( selected );
    const auto explored_action = [&s, selected]() {
        overmap_buffer.toggle_explored( selected );
        s.dirty = true;
    };
    if( focus_button( explored ? ui_txt( "Mark unexplored" ) : ui_txt( "Mark explored" ),
                      fi_explored, explored_action ) ) {
        explored_action();
    }
    if( s.route_active ) {
        ImGui::Separator();
        ImGui::Text( "%s: %d, %d, %d", ui_txt( "Route" ), s.route_dest.x(), s.route_dest.y(),
                     s.route_dest.z() );
        ImGui::Text( "%s: %zu OMT", ui_txt( "Length" ), s.route_preview.size() );
        if( !s.route_driving && u.weight_carried() > u.weight_capacity() ) {
            ImGui::TextColored( ImVec4( 1.0f, 0.7f, 0.3f, 1.0f ), "%s",
                                ui_txt( "Overburdened: travel may hurt." ) );
        }
        if( !s.route_driving && u.in_vehicle ) {
            ImGui::TextColored( ImVec4( 1.0f, 0.7f, 0.3f, 1.0f ), "%s",
                                ui_txt( "In a vehicle but not driving: this will walk." ) );
        }
        const auto confirm_action = [&s]() {
            confirm_route( s );
        };
        if( focus_button( s.route_driving ? ui_txt( "Drive" ) : ui_txt( "Travel" ),
                          fi_route_confirm, confirm_action ) ) {
            confirm_action();
        }
        ImGui::SameLine();
        const auto cancel_action = [&s]() {
            clear_route( s, true );
            s.route_message.clear();
            s.focus_id = fi_route_preview;
        };
        if( focus_button( ui_txt( "Cancel route" ), fi_route_cancel, cancel_action ) ) {
            cancel_action();
        }
    } else {
        const auto preview_action = [&s, selected]() {
            preview_route( s, selected );
            if( s.route_active ) {
                s.focus_id = fi_route_confirm;
            }
        };
        if( focus_button( ui_txt( "Preview route" ), fi_route_preview, preview_action ) ) {
            preview_action();
        }
    }
    if( !s.route_message.empty() ) {
        ImGui::TextColored( ImVec4( 1.0f, 0.45f, 0.4f, 1.0f ), "%s",
                            s.route_message.c_str() );
    }
    {
        std::vector<mission *> targets;
        for( mission *m : mission::get_all_active() ) {
            if( m != nullptr && m->has_target() ) {
                targets.push_back( m );
            }
        }
        if( !targets.empty() ) {
            ImGui::Separator();
            ImGui::TextUnformatted( ui_txt( "Mission targets" ) );
            int mission_index = 0;
            for( mission *m : targets ) {
                const tripoint_abs_omt t = m->get_target();
                const std::string row = string_format( "%s  [%d,%d,%d]", m->name().c_str(),
                                                       t.x(), t.y(), t.z() );
                const auto mission_action = [&s, t]() {
                    s.z = t.z();
                    select_cell( s, t.x(), t.y(), true );
                };
                if( focus_selectable( row.c_str(), t == selected,
                                      fi_mission_base + mission_index, mission_action ) ) {
                    mission_action();
                }
                ++mission_index;
            }
        }
    }
    ImGui::Text( "%s: %s", ui_txt( "Vision" ), vision_text( vis ) );
    ImGui::Text( "%s: %d OMT", ui_txt( "Distance" ),
                 std::max( std::abs( selected.x() - player.x() ),
                           std::abs( selected.y() - player.y() ) ) );
    if( uistate.overmap_visible_weather || uistate.overmap_debug_weather ) {
        const tripoint_abs_omt sky( selected.xy(), OVERMAP_HEIGHT );
        const int sight = std::max( 1, u.overmap_modified_sight_range( g->light_level( u.posz() ) ) );
        if( uistate.overmap_debug_weather || u.overmap_los( sky, sight * 2 ) ) {
            const weather_type_id weather = overmap_ui::get_weather_at_point( sky );
            nc_color weather_color = weather->color;
            ImGui::PushStyleColor( ImGuiCol_Text,
                                   cataimgui::imvec4_from_color( weather_color ) );
            ImGui::Text( "%s: %s", ui_txt( "Weather" ), weather->name.translated().c_str() );
            ImGui::PopStyleColor();
        } else {
            ImGui::TextDisabled( "%s: %s", ui_txt( "Weather" ), ui_txt( "Unknown" ) );
        }
    }
    if( vis >= om_vision_level::details ) {
        for( const shared_ptr_fast<npc> &who : overmap_buffer.get_npcs_near_omt( selected, 0 ) ) {
            if( !who->marked_for_death && who->pos_abs_omt() == selected &&
                !who->guaranteed_hostile() ) {
                nc_color npc_color = who->basic_symbol_color();
                ImGui::PushStyleColor( ImGuiCol_Text,
                                       cataimgui::imvec4_from_color( npc_color ) );
                ImGui::Text( "%s: %s", ui_txt( "NPC" ), who->get_name().c_str() );
                ImGui::PopStyleColor();
            }
        }
    }
    for( const om_vehicle &v : overmap_buffer.get_vehicle( selected ) ) {
        ImGui::Text( "%s: %s", ui_txt( "Vehicle" ), v.name.c_str() );
    }
    if( !s.dragging ) {
        update_city_cache( s );
    }
    if( s.hover_valid && ( s.hover_x != selected.x() || s.hover_y != selected.y() ) ) {
        const tripoint_abs_omt hover( s.hover_x, s.hover_y, s.z );
        if( overmap_buffer.seen( hover ) != om_vision_level::unseen ) {
            ImGui::TextDisabled( "%s: %s", ui_txt( "Hover" ),
                                 remove_color_tags( overmap_buffer.ter( hover )->get_name(
                                         overmap_buffer.seen( hover ) ) ).c_str() );
        }
    }
    ImGui::Text( "%s: %d", ui_txt( "Zoom" ), static_cast<int>( std::lround( s.scale ) ) );
    const auto center_player_action = [&s]() {
        const tripoint_abs_omt p = get_avatar().pos_abs_omt();
        s.z = p.z();
        select_cell( s, p.x(), p.y(), true );
        s.dirty = true;
    };
    if( focus_button( ui_txt( "Center on player" ), fi_center_player,
                      center_player_action ) ) {
        center_player_action();
    }
    ImGui::SameLine();
    const auto center_sel_action = [&s]() {
        center_on( s, s.sel_x, s.sel_y );
    };
    if( focus_button( ui_txt( "Center on selection" ), fi_center_sel,
                      center_sel_action ) ) {
        center_sel_action();
    }
    ImGui::SameLine();
    const auto zoom_out_action = [&s]() {
        set_scale_at_centre( s, s.scale / 1.5f );
        s.dirty = true;
    };
    if( focus_button( "-", fi_zoom_out, zoom_out_action ) ) {
        zoom_out_action();
    }
    ImGui::SameLine();
    const auto zoom_in_action = [&s]() {
        set_scale_at_centre( s, s.scale * 1.5f );
        s.dirty = true;
    };
    if( focus_button( "+", fi_zoom_in, zoom_in_action ) ) {
        zoom_in_action();
    }
    const auto fit_city_action = [&s, canvas_w, canvas_h]() {
        const float fit = std::min( canvas_w, canvas_h ) /
                          ( 2.0f * s.city_size + 4.0f );
        s.scale = std::clamp( fit, 4.0f, 64.0f );
        select_cell( s, s.city_x, s.city_y, true );
        s.dirty = true;
    };
    ImGui::BeginDisabled( !s.city_valid );
    if( focus_button( ui_txt( "Fit city" ), fi_fit_city, fit_city_action, s.city_valid ) ) {
        fit_city_action();
    }
    ImGui::EndDisabled();
    if( !s.city_valid ) {
        ImGui::SameLine();
        ImGui::TextDisabled( "%s", ui_txt( "No city under selection" ) );
    }
    ImGui::Separator();
    if( focus_checkbox( ui_txt( "City labels" ), &uistate.overmap_show_city_labels,
                        false, fi_city_labels ) ) {
        // Labels are drawn by ImGui; no texture rebuild needed.
    }
    if( focus_checkbox( ui_txt( "Overlays" ), &s.overlays, true, fi_overlays ) ) {
    }
    const bool blink_changed = ImGui::Checkbox( ui_txt( "Blink overlays" ),
                              &uistate.overmap_blinking );
    if( blink_changed ) {
        s.overlay_phase = true;
        s.last_blink = ImGui::GetTime();
        s.dirty = true;
        s.blink_instant = true;
    }
    attach_focus( fi_blink, [&s]() {
        uistate.overmap_blinking = !uistate.overmap_blinking;
        s.overlay_phase = true;
        s.last_blink = ImGui::GetTime();
        s.dirty = true;
        s.blink_instant = true;
    } );
    if( focus_checkbox( ui_txt( "Map notes" ), &uistate.overmap_show_map_notes,
                        true, fi_map_notes ) ) {
    }
    if( focus_checkbox( ui_txt( "Forest trails" ), &uistate.overmap_show_forest_trails,
                        true, fi_forest_trails ) ) {
    }
    if( focus_checkbox( ui_txt( "Weather mode" ), &uistate.overmap_visible_weather,
                        true, fi_weather ) ) {
    }
    if( focus_checkbox( ui_txt( "Hordes" ), &uistate.overmap_show_hordes,
                        true, fi_hordes ) ) {
    }
    if( focus_checkbox( ui_txt( "Map reveals" ), &uistate.overmap_show_revealed_omts,
                        true, fi_map_reveals ) ) {
    }
    if( focus_checkbox( ui_txt( "Fast scroll" ), &uistate.overmap_fast_scroll,
                        false, fi_fast_scroll ) ) {
        // Affects the arrow step, not rendering.
    }
    ImGui::Separator();
    ImGui::TextUnformatted( ui_txt( "Legend" ) );
    const float sw = fs * 0.7f;
    ImGui::ColorButton( "##legend_city", ImVec4( 0.94f, 0.86f, 0.43f, 1.0f ),
                        ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoInputs,
                        ImVec2( sw, sw ) );
    ImGui::SameLine();
    ImGui::TextDisabled( "%s", ui_txt( "City name" ) );
    ImGui::ColorButton( "##legend_camp", ImVec4( 0.92f, 0.92f, 0.92f, 1.0f ),
                        ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoInputs,
                        ImVec2( sw, sw ) );
    ImGui::SameLine();
    ImGui::TextDisabled( "%s", ui_txt( "Camp name" ) );
    ImGui::Separator();
    const auto look_action = [&s, selected]() {
        s.editor_pos = selected;
        s.pending = map_state::pending_native::look;
        s.close_requested = true;
    };
    if( focus_button( ui_txt( "Look around" ), fi_look, look_action ) ) {
        look_action();
    }
    ImGui::SameLine();
    const auto missions_action = [&s]() {
        g_page_request = true;
        g_requested_page = hub::page::mission;
    };
    if( focus_button( ui_txt( "Missions" ), fi_missions, missions_action ) ) {
        missions_action();
    }
    if( debug_mode ) {
        ImGui::Separator();
        ImGui::TextColored( ImVec4( 0.95f, 0.6f, 0.35f, 1.0f ), "%s", ui_txt( "Debug mode" ) );
        ImGui::TextDisabled( "abs_omt %d, %d, %d", selected.x(), selected.y(), selected.z() );
        const auto debug_action = [&s, selected]() {
            s.editor_pos = selected;
            s.pending = map_state::pending_native::debug_editor;
            s.close_requested = true;
        };
        if( focus_button( ui_txt( "Open debug editor here" ), fi_debug_editor,
                          debug_action ) ) {
            debug_action();
        }
    }
    ImGui::Separator();
    ImGui::TextDisabled( "%s",
                         ui_txt( "Click moves the cursor, drag pans, wheel zooms." ) );
    ImGui::TextDisabled( "%s",
                         ui_txt( "F focuses the panel; arrows move, Enter activates, Esc returns to the map.  / search." ) );
    ImGui::EndChild();
    }
    if( !rail_visible ) {
        // A full-height, thin strip is easier to discover than a small button at
        // the top.  It is the only interactive item in the collapsed state.
        const ImVec2 strip_pos( canvas_pos.x + canvas_size.x, canvas_pos.y );
        ImGui::SetCursorScreenPos( strip_pos );
        ImGui::PushStyleColor( ImGuiCol_Button, ImVec4( 0.10f, 0.10f, 0.12f, 1.0f ) );
        ImGui::PushStyleColor( ImGuiCol_ButtonHovered, ImVec4( 0.20f, 0.20f, 0.24f, 1.0f ) );
        ImGui::PushStyleColor( ImGuiCol_ButtonActive, ImVec4( 0.28f, 0.28f, 0.33f, 1.0f ) );
        const bool show_rail = ImGui::Button( "##show_rail",
                                              ImVec2( strip_w, canvas_size.y ) );
        ImGui::PopStyleColor( 3 );
        if( show_rail ) {
            s.rail_collapsed = false;
            s.focus_id = fi_note;
            s.focus_scroll = true;
        }
        if( ImGui::IsItemHovered() ) {
            ImGui::SetTooltip( "%s", ui_txt( "Show panel" ) );
        }
        const char *chevron = "«";
        const ImVec2 chevron_size = ImGui::CalcTextSize( chevron );
        ImGui::GetWindowDrawList()->AddText(
            ImVec2( strip_pos.x + ( strip_w - chevron_size.x ) * 0.5f,
                    strip_pos.y + ( canvas_size.y - chevron_size.y ) * 0.5f ),
            ImGui::GetColorU32( ImGuiCol_TextDisabled ), chevron );
    }
    draw_map_context_menu( s, canvas_pos, canvas_size );
    draw_map_modal( s, canvas_pos, canvas_size );
}

char_input map_input( const std::string &action, int raw )
{
    map_state &s = ms();
    if( !s.valid ) {
        return char_input::none;
    }
    // MouseInput::RightButtonReleased == 4 (RightButtonPressed == 3).  The
    // default input context can turn the right button into QUIT.  The page owns
    // right-click for its context menu, so neither the press nor the release may
    // close a freshly opened menu — otherwise it would vanish on the next frame.
    const bool recent_context = s.context_open &&
                                ImGui::GetTime() - s.context_opened_at < 0.35;
    if( recent_context && ( raw == 3 || raw == 4 ||
                            ImGui::IsMouseReleased( ImGuiMouseButton_Right ) ) ) {
        return char_input::none;
    }
    if( action == "QUIT" && ( raw == 3 || raw == 4 ) ) {
        return char_input::none;
    }
    if( s.modal != map_state::modal_kind::none ) {
        if( action == "QUIT" ) {
            cancel_modal( s );
            return char_input::none;
        }
        if( s.modal == map_state::modal_kind::note_list ) {
            const int count = static_cast<int>( s.notes.size() );
            if( action == "UP" && count > 0 ) {
                s.note_sel = ( s.note_sel + count - 1 ) % count;
            } else if( action == "DOWN" && count > 0 ) {
                s.note_sel = ( s.note_sel + 1 ) % count;
            } else if( action == "CONFIRM" && count > 0 ) {
                select_cell( s, s.notes[s.note_sel].first.x(), s.notes[s.note_sel].first.y(), true );
                s.modal = map_state::modal_kind::none;
            }
            return char_input::none;
        }
        if( s.modal == map_state::modal_kind::search ) {
            const int count = static_cast<int>( s.search_results.size() );
            if( action == "UP" && count > 0 ) {
                s.search_sel = ( s.search_sel + count - 1 ) % count;
            } else if( action == "DOWN" && count > 0 ) {
                s.search_sel = ( s.search_sel + 1 ) % count;
            } else if( action == "CONFIRM" && count > 0 ) {
                const tripoint_abs_omt pos = s.search_results[s.search_sel].first;
                select_cell( s, pos.x(), pos.y(), true );
                s.modal = map_state::modal_kind::none;
            }
            return char_input::none;
        }
        if( s.modal == map_state::modal_kind::confirm && action == "CONFIRM" ) {
            if( s.confirm == map_state::confirm_kind::delete_note ) {
                delete_note_now( s, s.confirm_from_list );
            } else {
                overmap_buffer.mark_note_dangerous( s.modal_target, 0, false );
                s.dirty = true;
                s.modal = s.confirm_from_list ? map_state::modal_kind::note_list
                          : map_state::modal_kind::none;
            }
            return char_input::none;
        }
        if( s.modal == map_state::modal_kind::danger && action == "CONFIRM" ) {
            apply_danger( s, s.danger_radius, true );
            return char_input::none;
        }
        return char_input::none;
    }
    if( s.context_open ) {
        // The context menu is mouse-driven.  Do not let an input action close it:
        // the right-button release can surface as QUIT, CONFIRM or ANY_INPUT,
        // with or without a useful raw code, on the frame after it opened.  Once
        // the opening grace has passed, Esc is the only keyboard way out; left
        // clicks inside/outside are handled by draw_map_context_menu.
        if( action == "QUIT" && !recent_context ) {
            s.context_open = false;
        }
        return char_input::none;
    }
    if( s.focus_id != fi_none ) {
        if( action == "UP" ) {
            focus_move( s, 0, -1 );
            return char_input::none;
        }
        if( action == "DOWN" ) {
            focus_move( s, 0, 1 );
            return char_input::none;
        }
        if( action == "LEFT" ) {
            focus_move( s, -1, 0 );
            return char_input::none;
        }
        if( action == "RIGHT" ) {
            focus_move( s, 1, 0 );
            return char_input::none;
        }
        if( action == "CONFIRM" ) {
            focus_activate( s );
            return char_input::none;
        }
        if( action == "QUIT" ) {
            s.focus_id = fi_none;
            return char_input::none;
        }
        if( action == "ANY_INPUT" && ( raw == 'f' || raw == 'F' ) ) {
            if( s.rail_collapsed ) {
                s.rail_collapsed = false;
                s.focus_id = fi_note;
                s.focus_scroll = true;
            } else {
                s.focus_id = fi_none;
            }
            return char_input::none;
        }
    }
    if( s.search_inline && action == "QUIT" ) {
        s.search_inline = false;
        return char_input::none;
    }
    // While the inline search is open, arrows walk the result list and centre
    // the map on each hit.  The text box keeps its own arrows while focused.
    if( s.search_inline && s.search_done && !s.search_results.empty() ) {
        const int count = static_cast<int>( s.search_results.size() );
        if( action == "UP" || action == "DOWN" ) {
            s.search_sel = ( s.search_sel + ( action == "DOWN" ? 1 : count - 1 ) ) % count;
            const tripoint_abs_omt &pos = s.search_results[s.search_sel].first;
            s.z = pos.z();
            select_cell( s, pos.x(), pos.y(), true );
            return char_input::none;
        }
        if( action == "CONFIRM" ) {
            const tripoint_abs_omt &pos = s.search_results[s.search_sel].first;
            s.z = pos.z();
            select_cell( s, pos.x(), pos.y(), true );
            return char_input::none;
        }
    }
    if( action == "ANY_INPUT" ) {
        // Only the focus-mode key is a raw letter.  Everything else is reached
        // through the button focus field, so no map button needs a letter alias.
        switch( raw ) {
            case 'f':
            case 'F':
                if( s.rail_collapsed ) {
                    s.rail_collapsed = false;
                    s.focus_id = fi_note;
                    s.focus_scroll = true;
                } else {
                    s.focus_id = fi_note;
                    s.focus_scroll = true;
                }
                break;
            default:
                break;
        }
        return char_input::none;
    }
    if( action == "QUIT" ) {
        if( g_map_return_valid ) {
            g_map_return_valid = false;
            g_page_request = true;
            g_requested_page = g_map_return_page;
            return char_input::none;
        }
        return char_input::close_shell;
    }
    if( action == "look" || action == "LOOK" ) {
        s.editor_pos = tripoint_abs_omt( s.sel_x, s.sel_y, s.z );
        s.pending = map_state::pending_native::look;
        return char_input::close_shell;
    }
    if( action == "MISSIONS" || action == "missions" ) {
        g_page_request = true;
        g_requested_page = hub::page::mission;
        return char_input::none;
    }
    if( action == "TOGGLE_FAST_SCROLL" ) {
        uistate.overmap_fast_scroll = !uistate.overmap_fast_scroll;
        return char_input::none;
    }
    if( action == "TOGGLE_OVERLAYS" ) {
        s.overlays = !s.overlays;
        s.dirty = true;
        return char_input::none;
    }
    if( action == "TOGGLE_MAP_NOTES" ) {
        uistate.overmap_show_map_notes = !uistate.overmap_show_map_notes;
        s.dirty = true;
        return char_input::none;
    }
    if( action == "TOGGLE_FOREST_TRAILS" ) {
        uistate.overmap_show_forest_trails = !uistate.overmap_show_forest_trails;
        s.dirty = true;
        return char_input::none;
    }
    if( action == "TOGGLE_OVERMAP_WEATHER" ) {
        uistate.overmap_visible_weather = !uistate.overmap_visible_weather;
        s.dirty = true;
        return char_input::none;
    }
    if( action == "TOGGLE_HORDES" ) {
        uistate.overmap_show_hordes = !uistate.overmap_show_hordes;
        s.dirty = true;
        return char_input::none;
    }
    if( action == "TOGGLE_MAP_REVEALS" ) {
        uistate.overmap_show_revealed_omts = !uistate.overmap_show_revealed_omts;
        s.dirty = true;
        return char_input::none;
    }
    if( action == "TOGGLE_CITY_LABELS" ) {
        uistate.overmap_show_city_labels = !uistate.overmap_show_city_labels;
        return char_input::none;
    }
    if( action == "TOGGLE_EXPLORED" ) {
        overmap_buffer.toggle_explored( tripoint_abs_omt( s.sel_x, s.sel_y, s.z ) );
        s.dirty = true;
        return char_input::none;
    }
    if( action == "SEARCH" ) {
        open_search( s );
        return char_input::none;
    }
    if( action == "CHOOSE_DESTINATION" ) {
        preview_route( s, tripoint_abs_omt( s.sel_x, s.sel_y, s.z ) );
        return char_input::none;
    }
    if( action == "GO_TO_DESTINATION" ) {
        const tripoint_abs_omt selected( s.sel_x, s.sel_y, s.z );
        if( s.route_active && s.route_dest == selected && confirm_route( s ) ) {
            return char_input::close_shell;
        }
        preview_route( s, selected );
        return char_input::none;
    }
    if( action == "CENTER_ON_DESTINATION" ) {
        if( s.route_active ) {
            select_cell( s, s.route_dest.x(), s.route_dest.y(), true );
        } else {
            const std::vector<tripoint_abs_omt> &path = get_avatar().omt_path;
            if( !path.empty() ) {
                select_cell( s, path.front().x(), path.front().y(), true );
            }
        }
        return char_input::none;
    }
    if( action == "TOGGLE_FAST_TRAVEL" ) {
        uistate.overmap_fast_travel = !uistate.overmap_fast_travel;
        return char_input::none;
    }
    if( action == "CREATE_NOTE" ) {
        open_note_editor( s, tripoint_abs_omt( s.sel_x, s.sel_y, s.z ), false );
        return char_input::none;
    }
    if( action == "DELETE_NOTE" ) {
        const tripoint_abs_omt selected( s.sel_x, s.sel_y, s.z );
        if( overmap_buffer.has_note( selected ) ) {
            s.modal_target = selected;
            open_confirm( s, map_state::confirm_kind::delete_note, false );
        }
        return char_input::none;
    }
    if( action == "LIST_NOTES" ) {
        open_note_list( s );
        return char_input::none;
    }
    if( action == "MARK_DANGER" ) {
        const tripoint_abs_omt selected( s.sel_x, s.sel_y, s.z );
        if( overmap_buffer.note_danger_radius( selected ) >= 0 ) {
            s.modal_target = selected;
            open_confirm( s, map_state::confirm_kind::remove_danger, false );
        } else if( overmap_buffer.has_note( selected ) ) {
            open_danger( s, selected );
        } else {
            open_note_editor( s, selected, false );
            s.danger_after_note = true;
        }
        return char_input::none;
    }
    const int step = uistate.overmap_fast_scroll
                     ? std::max( 1, get_option<int>( "FAST_SCROLL_OFFSET" ) ) : 1;
    if( action == "UP" ) {
        move_selection( 0, -step );
    } else if( action == "DOWN" ) {
        move_selection( 0, step );
    } else if( action == "LEFT" ) {
        move_selection( -step, 0 );
    } else if( action == "RIGHT" ) {
        move_selection( step, 0 );
    } else if( action == "LEVEL_UP" && s.z < OVERMAP_HEIGHT ) {
        s.z += 1;
        s.city_checked = false;
        s.dirty = true;
        s.last_change = ImGui::GetTime();
    } else if( action == "LEVEL_DOWN" && s.z > -OVERMAP_DEPTH ) {
        s.z -= 1;
        s.city_checked = false;
        s.dirty = true;
        s.last_change = ImGui::GetTime();
    } else if( action == "zoom_in" ) {
        set_scale_at_centre( s, s.scale * 2.0f );
        s.dirty = true;
    } else if( action == "zoom_out" ) {
        set_scale_at_centre( s, s.scale / 2.0f );
        s.dirty = true;
    } else if( action == "CENTER" ) {
        const tripoint_abs_omt p = get_avatar().pos_abs_omt();
        s.z = p.z();
        select_cell( s, p.x(), p.y(), true );
        s.dirty = true;
    }
    return char_input::none;
}

} // namespace ui_shell

#endif // TILES

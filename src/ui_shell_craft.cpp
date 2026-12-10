// Modern crafting page ("&") for the ImGui shell.
//
// Design: docs/27-制作页-设计方案.md.  Research
// references: docs/26-制作页-研究与设计依据.md, including §6.1 on material
// compatibility (explicit itype alternative lists, no property matching).
//
// The page owns four columns: categories/subcategories, recipe list, crafting
// details and the result-item details.  It never re-implements the game rules:
// availability is computed from the same public recipe APIs the vanilla
// crafting GUI uses, and starting a craft is handed back to the game after the
// shell closes (Character::make_craft), so native component/tool pickers and
// the ACT_CRAFT activity keep working unchanged.
//
// State intentionally survives close/reopen: the user asked that after a craft
// ends the page comes back exactly where it was (docs/27 §12).

#if defined( TILES )

#include "ui_shell.h"

#include "ui_shell_markup.h"
#include "ui_hub.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "avatar.h"
#include "calendar.h"
#include "cata_utility.h"
#include "character.h"
#include "color.h"
#include "crafting.h"
#include "crafting_gui.h"
#include "display.h"
#include "flag.h"
#include "imgui/imgui.h"
#include "inventory.h"
#include "item.h"
#include "itype.h"
#include "iteminfo_query.h"
#include "options.h"
#include "output.h"
#include "recipe.h"
#include "recipe_dictionary.h"
#include "requirements.h"
#include "string_formatter.h"
#include "translations.h"
#include "uistate.h"
#include "ui_shell_icon.h"
#include "units.h"

namespace ui_shell
{
namespace
{

const char *ui_txt( const char *msgid )
{
    return pgettext( "ui_shell", msgid );
}

constexpr int kRailAll = 5;

// A rail entry that is not a category: Favorites, Recent, Hidden and the global
// all-recipes view.  Their kind doubles as the special-view selector.
bool rail_is_special( int kind )
{
    return kind == 0 || kind == 1 || kind == 2 || kind == kRailAll;
}

// ------------------------------------------------------------------ colours --
constexpr ImU32 kLineStrong = IM_COL32( 120, 118, 114, 41 );  // 16 %
constexpr ImU32 kLineWeak   = IM_COL32( 120, 118, 114, 20 );  //  8 %
constexpr ImU32 kSelBg     = IM_COL32( 74, 78, 76, 255 );
constexpr ImU32 kHoverBg   = IM_COL32( 58, 58, 62, 255 );
constexpr ImU32 kTextL1    = IM_COL32( 255, 255, 255, 255 );
constexpr ImU32 kTextL3    = IM_COL32( 210, 210, 210, 255 );
constexpr ImU32 kTextL4    = IM_COL32( 230, 230, 230, 255 );
constexpr ImU32 kTextL5    = IM_COL32( 194, 194, 194, 255 );
constexpr ImU32 kTextDim   = IM_COL32( 170, 170, 170, 255 );
constexpr ImU32 kAccent    = IM_COL32( 150, 210, 160, 255 );
constexpr ImU32 kPaneBg    = IM_COL32( 26, 25, 24, 255 );


// --------------------------------------------------------------------- text --
float text_w( const char *s, float size )
{
    return ImGui::CalcTextSize( s ).x * ( size / ImGui::GetFontSize() );
}

void text( ImDrawList *dl, const ImVec2 &p, const std::string &s, ImU32 col, float scale = 1.0f )
{
    if( s.empty() ) {
        return;
    }
    dl->AddText( nullptr, ImGui::GetFontSize() * scale, p, col, s.c_str() );
}

void text_right( ImDrawList *dl, float right, float y, const std::string &s, ImU32 col,
                 float scale = 1.0f )
{
    text( dl, ImVec2( right - text_w( s.c_str(), ImGui::GetFontSize() * scale ), y ), s, col, scale );
}

// Game strings carry <color_x>…</color> markup.  The panes paint with the window
// draw list, so the tags must become colour spans; leaving them literal is what
// once leaked "<color_dark_gray>" into the character page.
using ui_shell::markup::span;

ImU32 nc_u32( nc_color c )
{
    return ui_shell::markup::color_to_u32( c );
}


std::vector<span> parse_markup( const std::string &s, ImU32 base )
{
    return ui_shell::markup::parse( s, base );
}

std::vector<std::vector<span>> wrap_markup( const std::string &s, float max_w, float scale,
        ImU32 base )
{
    std::vector<std::vector<span>> out;
    const float size = ImGui::GetFontSize() * scale;
    size_t line_begin = 0;
    while( line_begin <= s.size() ) {
        size_t line_end = s.find( '\n', line_begin );
        const bool last = line_end == std::string::npos;
        if( last ) {
            line_end = s.size();
        }
        const std::string raw = s.substr( line_begin, line_end - line_begin );
        std::vector<span> row;
        float row_w = 0.0f;
        for( const span &sp : parse_markup( raw, base ) ) {
            std::string glyph;
            for( size_t i = 0; i < sp.text.size(); ) {
                const unsigned char c = static_cast<unsigned char>( sp.text[i] );
                size_t len = 1;
                if( ( c & 0xE0 ) == 0xC0 ) {
                    len = 2;
                } else if( ( c & 0xF0 ) == 0xE0 ) {
                    len = 3;
                } else if( ( c & 0xF8 ) == 0xF0 ) {
                    len = 4;
                }
                glyph = sp.text.substr( i, len );
                const float gw = text_w( glyph.c_str(), size );
                if( row_w > 0.0f && row_w + gw > max_w ) {
                    out.push_back( row );
                    row.clear();
                    row_w = 0.0f;
                }
                if( !row.empty() && row.back().color == sp.color ) {
                    row.back().text += glyph;
                } else {
                    row.push_back( { glyph, sp.color } );
                }
                row_w += gw;
                i += len;
            }
        }
        if( row.empty() ) {
            row.push_back( { "", 0 } );
        }
        out.push_back( row );
        if( last ) {
            break;
        }
        line_begin = line_end + 1;
    }
    return out;
}

// Enlarged item icon shown when hovering an icon in the details column: a
// quick way to identify a material without leaving the page (user request
// 2026-11-26 07:28).
void draw_icon_tip( const item_icon_info &info, const ImVec2 &anchor_mx,
                    float page_x, float page_y, float page_w, float page_h )
{
    if( info.tex == nullptr && info.label.empty() ) {
        return;
    }
    const float S = ImGui::GetFontSize();
    const float box = S * 5.0f;
    ImVec2 p0( anchor_mx.x + 14.0f, anchor_mx.y + 14.0f );
    if( p0.x + box > page_x + page_w - 4.0f ) {
        p0.x = anchor_mx.x - box - 14.0f;
    }
    if( p0.y + box > page_y + page_h - 4.0f ) {
        p0.y = anchor_mx.y - box - 14.0f;
    }
    p0.x = std::max( page_x + 4.0f, p0.x );
    p0.y = std::max( page_y + 4.0f, p0.y );
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled( p0, ImVec2( p0.x + box, p0.y + box ), IM_COL32( 24, 23, 21, 250 ), 3.0f );
    dl->AddRect( p0, ImVec2( p0.x + box, p0.y + box ), kLineStrong, 3.0f, 0, 1.0f );
    draw_icon_graphic( info, ImVec2( p0.x + 4.0f, p0.y + 4.0f ),
                       ImVec2( p0.x + box - 4.0f, p0.y + box - 4.0f ) );
}

// ------------------------------------------------------------- mouse probes --
bool popup_open()
{
    return ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopupId );
}

// Set while a modal (crafter picker) covers the page: panes underneath must not
// react to clicks, and the modal itself clears it before drawing its rows.
bool g_block_clicks = false;

// Hover tooltip shared by the detail column.  Draw-only: it never opens an ImGui
// popup, so it cannot steal clicks from the line underneath (docs/27 §5).
// Anchored to the mouse pointer itself (the first version anchored to the hovered
// row's right edge, which parked the box in the next pane).
void draw_tip( const std::string &tip,
               float page_x, float page_y, float page_w, float page_h )
{
    if( tip.empty() ) {
        return;
    }
    const float S = ImGui::GetFontSize();
    const float scale = 0.9f;
    const float line_h = S * 1.25f;
    const float pad = 8.0f;
    const float max_w = S * 24.0f;
    std::vector<std::vector<std::vector<span>>> wrapped;
    float content_w = 0.0f;
    int total = 0;
    size_t begin = 0;
    while( begin <= tip.size() ) {
        size_t end = tip.find( '\n', begin );
        if( end == std::string::npos ) {
            end = tip.size();
        }
        wrapped.push_back( wrap_markup( tip.substr( begin, end - begin ), max_w - pad * 2.0f,
                                        scale, kTextL4 ) );
        for( const auto &row : wrapped.back() ) {
            float rw = 0.0f;
            for( const span &sp : row ) {
                rw += text_w( sp.text.c_str(), S * scale );
            }
            content_w = std::max( content_w, rw );
            ++total;
        }
        if( end == tip.size() ) {
            break;
        }
        begin = end + 1;
    }
    const float box_w = std::min( max_w, content_w + pad * 2.0f );
    const float box_h = static_cast<float>( total ) * line_h + pad * 2.0f;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    ImVec2 p0( mouse.x + 14.0f, mouse.y + 14.0f );
    if( p0.x + box_w > page_x + page_w - 4.0f ) {
        p0.x = mouse.x - box_w - 14.0f;
    }
    if( p0.y + box_h > page_y + page_h - 4.0f ) {
        p0.y = mouse.y - box_h - 14.0f;
    }
    p0.x = std::max( page_x + 4.0f, p0.x );
    p0.y = std::max( page_y + 4.0f, p0.y );
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled( p0, ImVec2( p0.x + box_w, p0.y + box_h ), IM_COL32( 26, 26, 25, 246 ), 3.0f );
    dl->AddRect( p0, ImVec2( p0.x + box_w, p0.y + box_h ), kLineStrong, 3.0f, 0, 1.0f );
    float y = p0.y + pad;
    for( const auto &lines : wrapped ) {
        for( const auto &row : lines ) {
            float x = p0.x + pad;
            for( const span &sp : row ) {
                if( !sp.text.empty() ) {
                    text( dl, ImVec2( x, y + line_h * 0.1f ), sp.text, sp.color, scale );
                    x += text_w( sp.text.c_str(), S * scale );
                }
            }
            y += line_h;
        }
    }
}

bool rect_hovered( const ImVec2 &mn, const ImVec2 &mx )
{
    return ImGui::IsMouseHoveringRect( mn, mx, false );
}

bool rect_clicked( const ImVec2 &mn, const ImVec2 &mx, bool right = false )
{
    if( g_block_clicks ) {
        return false;
    }
    // 右键菜单在松开时触发，与世界层新规一致（docs/58 §4.7）；左键保持按下。
    return ImGui::IsMouseHoveringRect( mn, mx, false ) &&
           ( right ? ImGui::IsMouseReleased( ImGuiMouseButton_Right )
                   : ImGui::IsMouseClicked( ImGuiMouseButton_Left ) );
}

// ------------------------------------------------------------------- state --
struct craft_cat {
    std::string id;
    std::string name;
    std::string all_label;
    std::vector<std::pair<std::string, std::string>> subs;  // prefixed id, label
    bool practice = false;
};

struct rail_entry {
    int kind = 0;          // 0 favourites, 1 recent, 2 hidden, 3 category, 4 subcategory, 5 all
    std::string cat;
    std::string sub;
    std::string label;
    int count = 0;
    bool unread = false;
};

struct list_entry {
    const recipe *rec = nullptr;
    bool nested = false;
    bool child = false;
    bool practice = false;
    int depth = 0;         // nesting level shown in the list (0 = top row)
    std::string name;
    bool craftable = false;
    nc_color color = c_white;
    bool unread = false;
    bool favorite = false;
};

struct detail_line {
    std::string text;      // markup string
    std::string tip;       // optional hover tooltip (markup lines separated by \n)
    std::string icon;      // itype id drawn before the text (item rows)
    int action = 0;        // 0 none, 1 produce item, 2 consume item, 3 toggle material group, 5 provided quality view
    std::string arg;
    bool rule = false;
    bool title = false;
};

struct craft_view {
    int kind = 0;          // 1 produce, 2 consume, 3 provided tool quality
    std::string label;     // description of the view the crumb jumps to
    std::string itype;     // item id or quality name, depending on kind
    // Snapshot of the page before the jump, restored when the crumb is popped.
    int prev_kind = 0;
    std::string prev_itype;
    std::string prev_cat;
    std::string prev_sub;
    int prev_special = -1;
    std::string prev_filter;
    int prev_list_sel = 0;
    int prev_list_scroll = 0;
    std::string prev_recipe;   // restored by ident: read marks can reorder rows
    int prev_detail_scroll = 0;
    int prev_item_scroll = 0;
};

struct avail_info;

struct craft_state {
    bool started = false;
    bool dirty = true;
    std::string sig;

    int focus = 1;          // 0 rail, 1 list, 2 details, 3 item
    int rail_sel = 0;
    int rail_scroll = 0;
    std::string cat;
    std::string sub;
    int special = -1;       // 0 favourites, 1 recent, 2 hidden, 5 all
    std::vector<craft_cat> cats;
    std::vector<rail_entry> rail;

    int list_sel = 0;
    int list_scroll = 0;
    std::string filter;
    bool filter_focus = false;
    std::vector<list_entry> rows;
    int list_visible = 1;
    bool list_bar_drag = false;

    int batch = 1;
    bool batch_edit = false;

    int detail_scroll = 0;
    int detail_sel = 0;     // source line highlighted while the detail column has focus
    int item_scroll = 0;
    std::string detail_sig;
    std::vector<detail_line> detail;
    int detail_lines_total = 0;
    int detail_visible = 1;
    std::string item_sig;
    std::vector<std::string> item_lines;

    // List controls.  Sort mode and the "only craftable" switch are session
    // state (docs/27 §4): they survive page switches but not saves.
    int sort_mode = 0;              // 0 default, 1 name, 2 difficulty, 3 time, 4 craftable, 5 recent
    bool only_craftable = false;

    // Chosen crafter (avatar or a nearby NPC from get_crafting_group()).
    Character *crafter = nullptr;
    bool crafter_open = false;
    int crafter_sel = 0;

    // Hover state collected while drawing, painted once at the end so panes
    // drawn later can never cover the tooltip (§15.2).
    std::string hover_tip;
    ImVec2 hover_tip_mn;
    ImVec2 hover_tip_mx;
    std::string hover_icon;

    // Availability is cached across list rebuilds; it only depends on the
    // chosen crafter and their inventory, not on the filter/category/sort.
    // Search keystrokes therefore reuse it instead of re-checking every recipe.
    std::map<const recipe *, avail_info> avail_cache;
    bool avail_dirty = true;
    // Tileset icons are resolved lazily for visible rows and cache by itype.
    std::map<itype_id, item_icon_info> icons;

    std::vector<craft_view> chain;   // breadcrumb stack above the list
    std::string restore_recipe;      // re-select this ident after the next rebuild

    std::set<std::string> open_groups;  // "recipe#group" toggles

    std::string pending_recipe;
    int pending_crafter = -1;
    int pending_batch = 1;
    bool pending_craft = false;

    // Resizable columns. Percent of the page's inner width; all three are
    // filled together on the first drag so the adaptive default widths never
    // mix with dragged ratios.
    float rail_pct = 0.0f;
    float list_pct = 0.0f;
    float detail_pct = 0.0f;
    int split_drag = -1;   // 0 rail|list, 1 list|detail, 2 detail|item
    float split_mouse = 0.0f;
    float split_a = 0.0f;
    float split_b = 0.0f;

    float page_x = 0.0f;
    float page_y = 0.0f;
    float page_w = 0.0f;
    float page_h = 0.0f;
};

craft_state &cs()
{
    static craft_state s;
    return s;
}

// Per-save column ratios. 0 means "no override yet"; the adaptive defaults in
// draw_craft_page are used until the player drags a separator.
void load_craft_widths()
{
    craft_state &s = cs();
    const int r = uistate.craft_shell_rail_pct;
    const int l = uistate.craft_shell_list_pct;
    const int d = uistate.craft_shell_detail_pct;
    if( r > 0 && l > 0 && d > 0 ) {
        s.rail_pct = r / 100.0f;
        s.list_pct = l / 100.0f;
        s.detail_pct = d / 100.0f;
    } else {
        s.rail_pct = s.list_pct = s.detail_pct = 0.0f;
    }
}

void store_craft_widths( float rail_w, float list_w, float detail_w, float inner_w )
{
    if( inner_w <= 1.0f ) {
        return;
    }
    craft_state &s = cs();
    s.rail_pct = rail_w / inner_w;
    s.list_pct = list_w / inner_w;
    s.detail_pct = detail_w / inner_w;
    uistate.craft_shell_rail_pct = std::max( 1, std::min( 99, static_cast<int>(
                                         std::lround( s.rail_pct * 100.0f ) ) ) );
    uistate.craft_shell_list_pct = std::max( 1, std::min( 99, static_cast<int>(
                                         std::lround( s.list_pct * 100.0f ) ) ) );
    uistate.craft_shell_detail_pct = std::max( 1, std::min( 99, static_cast<int>(
                                         std::lround( s.detail_pct * 100.0f ) ) ) );
}

// Recipe-chain navigation.  Each crumb stores the complete page state that was
// visible before the jump, so "back" returns to the exact category/subcategory,
// row, filter and scroll offset instead of the category root.
void push_chain_view( int kind, const std::string &itype, const std::string &label,
                       const std::string &filter = std::string() )
{
    craft_state &s = cs();
    craft_view v;
    v.kind = kind;
    v.itype = itype;
    v.label = label;
    if( !s.chain.empty() ) {
        v.prev_kind = s.chain.back().kind;
        v.prev_itype = s.chain.back().itype;
    }
    v.prev_cat = s.cat;
    v.prev_sub = s.sub;
    v.prev_special = s.special;
    v.prev_filter = s.filter;
    v.prev_list_sel = s.list_sel;
    v.prev_list_scroll = s.list_scroll;
    v.prev_recipe = ( s.list_sel >= 0 && s.list_sel < static_cast<int>( s.rows.size() ) ) ?
                    s.rows[static_cast<size_t>( s.list_sel )].rec->ident().str() : std::string();
    v.prev_detail_scroll = s.detail_scroll;
    v.prev_item_scroll = s.item_scroll;
    s.chain.push_back( std::move( v ) );
    // The jumped-to list starts at the top; the previous view keeps its own
    // filter in the snapshot above.  A quality view supplies its own filter.
    s.filter = filter;
    s.list_sel = 0;
    s.list_scroll = 0;
    s.detail_scroll = 0;
    s.item_scroll = 0;
    s.focus = 1;
    s.dirty = true;
    s.detail_sig.clear();
    s.item_sig.clear();
}

void pop_chain_view()
{
    craft_state &s = cs();
    if( s.chain.empty() ) {
        return;
    }
    const craft_view v = s.chain.back();
    s.chain.pop_back();
    s.cat = v.prev_cat;
    s.sub = v.prev_sub;
    s.special = v.prev_special;
    s.filter = v.prev_filter;
    s.list_sel = v.prev_list_sel;
    s.list_scroll = v.prev_list_scroll;
    // The list is rebuilt after the jump; sorting depends on read state, so the
    // saved index can point at another recipe.  Remember the recipe itself and
    // let rebuild() re-select it by id.
    s.restore_recipe = v.prev_recipe;
    s.detail_scroll = v.prev_detail_scroll;
    s.item_scroll = v.prev_item_scroll;
    s.focus = 1;
    s.dirty = true;
    s.detail_sig.clear();
    s.item_sig.clear();
}

// ---------------------------------------------------------------- helpers --
std::string cat_unprefixed( const std::string &id )
{
    return id.size() > 3 ? id.substr( 3 ) : id;
}

std::string sub_label( const std::string &cat, const std::string &sub )
{
    if( sub == "CSC_ALL" ) {
        return _( "ALL" );
    }
    const std::string prefix = "CSC_" + cat_unprefixed( cat ) + "_";
    if( sub.compare( 0, prefix.size(), prefix ) == 0 ) {
        return _( sub.substr( prefix.size() ) );
    }
    return sub;
}

const std::vector<std::string> &base_category_order()
{
    static const std::vector<std::string> order = {
        "CC_WEAPON", "CC_AMMO", "CC_FOOD", "CC_CHEM", "CC_ELECTRONIC",
        "CC_ARMOR", "CC_APPLIANCE", "CC_CAMP", "CC_OTHER", "CC_ANIMALS",
        "CC_MUSIC", "CC_PRACTICE"
    };
    return order;
}

bool is_hidden( const recipe *r )
{
    return uistate.hidden_recipes.find( r->ident() ) != uistate.hidden_recipes.end();
}

bool is_read( const recipe *r )
{
    return uistate.read_recipes.find( r->ident() ) != uistate.read_recipes.end();
}

void mark_read( const recipe *r )
{
    if( r != nullptr && !r->obsolete ) {
        uistate.read_recipes.insert( r->ident() );
    }
}

// The "NEW" dot is cached on the built rows, so marking a recipe read has to
// update those rows as well; otherwise the dot only disappears after the page
// is reopened and the list is rebuilt.
void mark_read_row( const recipe *r )
{
    if( r == nullptr ) {
        return;
    }
    mark_read( r );
    const std::string id = r->ident().str();
    craft_state &s = cs();
    for( list_entry &e : s.rows ) {
        if( e.rec != nullptr && e.rec->ident().str() == id ) {
            e.unread = false;
        }
    }
}

// One-key "mark everything as read" (default V, same key as vanilla's
// MARK_ALL_RECIPES_READ).  New games start with every recipe unread, which
// drowns the craftable rows in NEW dots; nested children are included so the
// marker does not come back when a nested group is expanded.
void mark_recipe_tree_read( const recipe *r )
{
    if( r == nullptr || r->obsolete ) {
        return;
    }
    uistate.read_recipes.insert( r->ident() );
    if( r->is_nested() ) {
        for( const recipe_id &child : r->nested_category_data ) {
            mark_recipe_tree_read( &child.obj() );
        }
    }
}

void mark_all_recipes_read( Character &u )
{
    for( const recipe * const &r : u.get_group_available_recipes() ) {
        mark_recipe_tree_read( r );
    }
    craft_state &s = cs();
    if( s.list_sel >= 0 && s.list_sel < static_cast<int>( s.rows.size() ) ) {
        // Reading every recipe changes the unread-first order; keep the row the
        // player is looking at selected by id across the rebuild.
        s.restore_recipe = s.rows[static_cast<size_t>( s.list_sel )].rec->ident().str();
    }
    s.dirty = true;
    s.detail_sig.clear();
    s.item_sig.clear();
}

bool unread_first()
{
    return get_option<bool>( "HIGHLIGHT_UNREAD_RECIPES" );
}

// Availability mirrors the vanilla crafting_gui.cpp:218 struct, built only from
// public recipe/character APIs so the page cannot drift from the real rules.
struct avail_info {
    bool can_craft = false;
    bool items_ok = false;   // components/tools are present; skill/prof gaps are separate
    bool all_skills = true;
    bool primary_ok = true;
    bool profs = true;
    bool npc_ok = true;
    bool rotten = false;
    bool favorite = false;
    bool nested = false;
};

avail_info availability_of( Character &u, const recipe *r, int batch );
avail_info availability_cached( Character &u, const recipe *r );

bool nested_craftable( Character &u, const recipe *r )
{
    for( const recipe_id &id : r->nested_category_data ) {
        const recipe *child = &id.obj();
        if( availability_cached( u, child ).can_craft ) {
            return true;
        }
    }
    return false;
}

avail_info availability_of( Character &u, const recipe *r, int batch )
{
    avail_info a;
    if( r == nullptr ) {
        return a;
    }
    const inventory &inv = u.crafting_inventory();
    const auto all_filter = r->get_component_filter( recipe_filter_flags::none );
    const auto no_rotten = r->get_component_filter( recipe_filter_flags::no_rotten );
    const auto no_favorite = r->get_component_filter( recipe_filter_flags::no_favorite );
    a.nested = r->is_nested();
    a.all_skills = r->skill_used.is_null() ||
                   u.get_skill_level( r->skill_used ) >= r->get_difficulty( u );
    a.primary_ok = r->skill_used.is_null() ||
                   u.get_knowledge_level( r->skill_used ) >=
                   static_cast<int>( r->get_difficulty( u ) * 0.8f );
    for( const auto &entry : r->required_skills ) {
        if( u.get_skill_level( entry.first ) < entry.second ) {
            a.all_skills = false;
            break;
        }
    }
    a.profs = r->character_has_required_proficiencies( u );
    if( a.nested ) {
        a.can_craft = nested_craftable( u, r );
        return a;
    }
    // Vanilla refuses recipes whose result an NPC cannot craft at all; the
    // chosen-crafter availability must follow, not just the picker's "is NPC" tag.
    if( u.is_npc() ) {
        std::string reason;
        if( !r->npc_can_craft( reason ) ) {
            a.npc_ok = false;
            a.can_craft = false;
            return a;
        }
    }
    const deduped_requirement_data &req = r->deduped_requirements();
    a.items_ok = req.can_make_with_inventory( inv, all_filter, batch, craft_flags::start_only );
    a.can_craft = ( !r->is_practice() || a.all_skills ) && a.profs && a.items_ok;
    a.rotten = !req.can_make_with_inventory( inv, no_rotten, batch, craft_flags::start_only );
    a.favorite = !req.can_make_with_inventory( inv, no_favorite, batch, craft_flags::start_only );
    return a;
}

// List availability is always evaluated at batch 1 and cached until the list is
// rebuilt (inventory changes, filters, favorites/hidden).  Recomputing all 1000
// food recipes per frame was the only heavy part of opening a big category.
avail_info availability_cached( Character &u, const recipe *r )
{
    if( r == nullptr ) {
        return avail_info();
    }
    craft_state &s = cs();
    const auto it = s.avail_cache.find( r );
    if( it != s.avail_cache.end() ) {
        return it->second;
    }
    const avail_info a = availability_of( u, r, 1 );
    s.avail_cache.emplace( r, a );
    return a;
}

// Icon of the recipe result, cached by itype.  Nested/practice recipes have no
// result item and are drawn with a text glyph instead (docs/27 §4).
item_icon_info icon_for_itype( const itype_id &id, const std::string &name_plain )
{
    craft_state &s = cs();
    if( id.is_null() ) {
        return item_icon_info();
    }
    const auto it = s.icons.find( id );
    if( it != s.icons.end() ) {
        return it->second;
    }
    item tmp( id );
    item_icon_info info = item_icon_for( tmp, name_plain, false );
    if( info.tex == nullptr ) {
        // No sprite in the loaded tileset: fall back to the first two name
        // characters instead of the ASCII symbol (§15.1).
        info = item_icon_for( tmp, name_plain, true );
    }
    s.icons.emplace( id, info );
    return info;
}

item_icon_info recipe_icon( const recipe *r )
{
    if( r == nullptr || r->result().is_null() ) {
        return item_icon_info();
    }
    return icon_for_itype( r->result(), r->result_name() );
}

// Crafter used for availability and the craft itself.  The avatar by default;
// after "choose crafter" this is a nearby NPC from get_crafting_group().
Character &active_crafter()
{
    craft_state &s = cs();
    return s.crafter != nullptr ? *s.crafter : get_avatar();
}

// Opens the crafter picker with the current crafter pre-selected (vanilla does
// set_selected( crafter_i + 1 )).  Sleeping characters stay listed but cannot be
// picked, so the initial selection skips them.
void open_crafter_menu()
{
    craft_state &s = cs();
    const std::vector<Character *> group = active_crafter().get_crafting_group();
    s.crafter_sel = 0;
    for( int i = 0; i < static_cast<int>( group.size() ); ++i ) {
        if( group[static_cast<size_t>( i )] == s.crafter ) {
            s.crafter_sel = i;
            break;
        }
    }
    s.crafter_open = true;
}

void choose_crafter_at( int i )
{
    craft_state &s = cs();
    const std::vector<Character *> group = active_crafter().get_crafting_group();
    if( i < 0 || i >= static_cast<int>( group.size() ) ) {
        return;
    }
    Character *chara = group[static_cast<size_t>( i )];
    if( chara == nullptr || chara->in_sleep_state() ) {
        return;
    }
    s.crafter = chara;
    s.crafter_open = false;
    s.avail_dirty = true;
    s.dirty = true;
}

// Row colour is a usability signal, not a copy of vanilla's palette.  In the
// list, grey means "you cannot make this (yet)" whatever the reason; the
// details column is where the missing material is called out in red.  The
// remaining colours only mark states that change how a craftable row behaves.
nc_color color_for( const avail_info &a )
{
    if( !a.can_craft ) {
        return c_light_gray;
    }
    if( a.nested ) {
        return c_light_blue;
    }
    if( a.rotten ) {
        return c_brown;
    }
    if( a.favorite ) {
        return c_pink;
    }
    return c_white;
}

// --------------------------------------------------------- catalog & rows --
void build_categories()
{
    craft_state &s = cs();
    s.cats.clear();
    std::set<std::string> seen;
    const auto add_cat = [&]( const std::string &id ) {
        if( seen.count( id ) ) {
            return;
        }
        crafting_category_id cid( id );
        if( !cid.is_valid() ) {
            return;
        }
        const crafting_category &cat = cid.obj();
        if( cat.is_hidden || cat.is_wildcard ) {
            return;
        }
        seen.insert( id );
        craft_cat out;
        out.id = id;
        out.name = _( cat_unprefixed( id ) );
        out.all_label = _( "ALL" );
        out.practice = cat.is_practice;
        for( const std::string &sub : cat.subcategories ) {
            out.subs.emplace_back( sub, sub_label( id, sub ) );
        }
        if( out.subs.empty() ) {
            out.subs.emplace_back( "CSC_ALL", out.all_label );
        }
        s.cats.push_back( out );
    };
    for( const std::string &id : base_category_order() ) {
        add_cat( id );
    }
    // Mod categories: any category referenced by a loaded recipe but not in the
    // vanilla order list is appended in id order, so it is never unreachable.
    std::set<std::string> extra;
    for( const auto &entry : recipe_dict ) {
        const recipe &r = entry.second;
        if( r.obsolete || r.category.str().empty() ) {
            continue;
        }
        const std::string id = r.category.str();
        if( id.empty() || seen.count( id ) ) {
            continue;
        }
        crafting_category_id cid( id );
        if( !cid.is_valid() || cid.obj().is_hidden || cid.obj().is_wildcard ) {
            continue;
        }
        extra.insert( id );
    }
    for( const std::string &id : extra ) {
        add_cat( id );
    }
}

bool in_all_catalog( const recipe *r )
{
    if( r == nullptr || r->obsolete ) {
        return false;
    }
    const crafting_category_id cid( r->category.str() );
    if( !cid.is_valid() ) {
        return true;
    }
    const crafting_category &cat = cid.obj();
    // Wildcard categories hold nested child rows; those are shown through their
    // parent instead of as separate entries in the all-recipes view.
    return !cat.is_hidden && !cat.is_wildcard;
}

std::vector<const recipe *> category_recipes( Character &u, const std::string &cat,
        const std::string &sub )
{
    recipe_subset &available = u.get_group_available_recipes();
    std::vector<const recipe *> out;
    if( cat.empty() ) {
        return out;
    }
    const crafting_category_id cid( cat );
    if( !cid.is_valid() ) {
        return out;
    }
    out = available.in_category( cid, sub == "CSC_ALL" || sub.empty() ? std::string() : sub );
    return out;
}

// Quality names are few; matching a quality once per query avoids repeating the
// pinyin conversion for every recipe that provides or requires the same quality.
class quality_query
{
    public:
        explicit quality_query( const std::string &query, bool always_pinyin = false ) :
            qry( query ), always_pinyin( always_pinyin ) {}

        bool matches( const quality_id &id ) {
            const auto it = cache.find( id );
            if( it != cache.end() ) {
                return it->second;
            }
            const auto &qobj = id.obj();
            const bool hit = always_pinyin ?
                             ( hub::search_match( qobj.name.translated(), qry ) ||
                               hub::search_match( id.str(), qry ) ) :
                             ( lcmatch( qobj.name, qry ) || lcmatch( id.str(), qry ) );
            cache.emplace( id, hit );
            return hit;
        }

    private:
        std::string qry;
        bool always_pinyin;
        std::map<quality_id, bool> cache;
};

bool result_provides_quality( const recipe *r, quality_query &qq )
{
    if( r == nullptr || r->is_nested() ) {
        return false;
    }
    const itype_id &result = r->result();
    if( result.is_null() ) {
        return false;
    }
    const itype *result_type = item::find_type( result );
    if( result_type == nullptr ) {
        return false;
    }
    for( const auto &q : result_type->qualities ) {
        if( qq.matches( q.first ) ) {
            return true;
        }
    }
    for( const auto &q : result_type->charged_qualities ) {
        if( qq.matches( q.first ) ) {
            return true;
        }
    }
    return false;
}

bool recipe_requires_quality( const recipe *r, quality_query &qq )
{
    if( r == nullptr ) {
        return false;
    }
    for( const auto &group : r->simple_requirements().get_qualities() ) {
        for( const quality_requirement &q : group ) {
            if( qq.matches( q.type ) ) {
                return true;
            }
        }
    }
    return false;
}

bool matches_filter( const recipe *r, const std::string &qry, quality_query &qq )
{
    if( qry.empty() ) {
        return true;
    }
    if( hub::search_match( r->result_name(), qry ) ) {
        return true;
    }
    if( hub::search_match( r->ident().str(), qry ) ) {
        return true;
    }
    const itype_id &result = r->result();
    if( !result.is_null() && hub::search_match( result.str(), qry ) ) {
        return true;
    }
    // Plain text matches the tool qualities the RESULT provides (vanilla
    // q: / quality_result), not the qualities the recipe requires.  Searching
    // "cutting" must find knives and saws, not every recipe that needs cutting.
    return result_provides_quality( r, qq );
}

// Prefix filters follow the vanilla syntax (c:/t:/s:/q:/l: ...).  Plain text is
// matched by name, id and pinyin through hub::search_match.
std::vector<const recipe *> filter_rows( Character &u, const std::vector<const recipe *> &in,
        const std::string &qry )
{
    if( qry.empty() ) {
        return in;
    }
    std::vector<const recipe *> out;
    out.reserve( in.size() );
    std::vector<const recipe *> current = in;
    size_t begin = 0;
    while( begin <= qry.size() ) {
        const size_t end = qry.find( ',', begin );
        const std::string term = trim( qry.substr( begin, end - begin ) );
        std::vector<const recipe *> next;
        if( term.size() > 2 && term[1] == ':' ) {
            const char key = term[0];
            const std::string arg = term.substr( 2 );
            if( key == 'm' ) {
                // Vanilla: "m:yes" keeps memorized recipes, anything else keeps
                // unmemorized ones and hides nested categories (they cannot be
                // learned, so they would otherwise pollute the "not memorized"
                // result).
                std::string q = arg;
                std::for_each( q.begin(), q.end(), []( char &c ) {
                    c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
                } );
                const bool yes = q == "yes" || q == "y" || q == "1" || q == "true" ||
                                 q == "t" || q == "on" || q == _( "yes" );
                const recipe_subset &learned = u.get_learned_recipes();
                for( const recipe *r : current ) {
                    const bool know = learned.contains( r );
                    if( know == yes && ( yes || !r->is_nested() ) ) {
                        next.push_back( r );
                    }
                }
            } else if( key == 'r' ) {
                // Vanilla's result/byproduct name search.
                for( const recipe *r : current ) {
                    bool hit = hub::search_match( r->result_name(), arg );
                    if( !hit && r->has_byproducts() ) {
                        for( const auto &bp : r->get_byproducts() ) {
                            if( hub::search_match( item::find_type( bp.first )->nname( 1 ), arg ) ) {
                                hit = true;
                                break;
                            }
                        }
                    }
                    if( hit ) {
                        next.push_back( r );
                    }
                }
            } else if( key == 'q' ) {
                // Products that provide the quality.  Matching is done here (not
                // through recipe_subset::search) so each quality name is tested
                // once and cached for the rest of the query.
                quality_query qq( arg );
                for( const recipe *r : current ) {
                    if( result_provides_quality( r, qq ) ) {
                        next.push_back( r );
                    }
                }
            } else if( key == 'Q' ) {
                // Recipes that require the quality; the separate consumer search.
                quality_query qq( arg );
                for( const recipe *r : current ) {
                    if( recipe_requires_quality( r, qq ) ) {
                        next.push_back( r );
                    }
                }
            } else {
                recipe_subset::search_type type = recipe_subset::search_type::name;
                bool known = true;
                switch( key ) {
                    case 't': type = recipe_subset::search_type::tool; break;
                    case 'c': type = recipe_subset::search_type::component; break;
                    case 's': type = recipe_subset::search_type::skill; break;
                    case 'p': type = recipe_subset::search_type::primary_skill; break;
                    case 'l': type = recipe_subset::search_type::difficulty; break;
                    case 'P': type = recipe_subset::search_type::proficiency; break;
                    case 'd': type = recipe_subset::search_type::description_result; break;
                    case 'L': type = recipe_subset::search_type::length; break;
                    case 'V': type = recipe_subset::search_type::volume; break;
                    case 'M': type = recipe_subset::search_type::mass; break;
                    case 'v': type = recipe_subset::search_type::covers; break;
                    case 'e': type = recipe_subset::search_type::layer; break;
                    case 'a': type = recipe_subset::search_type::activity_level; break;
                    default: known = false; break;
                }
                if( known ) {
                    // Build a subset from the current vector, then use the engine's
                    // own search so prefix semantics stay identical to vanilla.
                    recipe_subset subset;
                    for( const recipe *r : current ) {
                        subset.include( r );
                    }
                    const recipe_subset reduced = subset.reduce( arg, type );
                    for( const recipe *r : reduced ) {
                        next.push_back( r );
                    }
                } else {
                    next = current;
                }
            }
        } else {
            quality_query qq( term, true );
            for( const recipe *r : current ) {
                if( matches_filter( r, term, qq ) ) {
                    next.push_back( r );
                }
            }
        }
        std::sort( next.begin(), next.end() );
        next.erase( std::unique( next.begin(), next.end() ), next.end() );
        current = next;
        out = next;
        if( end == std::string::npos ) {
            break;
        }
        begin = end + 1;
    }
    return out;
}

// True when a recipe, or any recipe reachable through its nested categories,
// matches the complete filter string.  Used for nested rows so a query can find
// a child without matching its parent's name first.
bool recipe_matches_query( Character &u, const recipe *r, const std::string &qry )
{
    if( qry.empty() || r == nullptr ) {
        return qry.empty();
    }
    if( !filter_rows( u, { r }, qry ).empty() ) {
        return true;
    }
    if( !r->is_nested() ) {
        return false;
    }
    const recipe_subset &available = u.get_group_available_recipes();
    for( const recipe_id &child_id : r->nested_category_data ) {
        const recipe *child = &child_id.obj();
        if( child == nullptr || child->obsolete || is_hidden( child ) ||
            !available.contains( child ) ) {
            continue;
        }
        if( recipe_matches_query( u, child, qry ) ) {
            return true;
        }
    }
    return false;
}

std::vector<list_entry> build_rows( Character &u )
{
    craft_state &s = cs();
    std::vector<const recipe *> base;
    recipe_subset &available = u.get_group_available_recipes();
    if( !s.chain.empty() ) {
        const craft_view &v = s.chain.back();
        const itype_id target( v.itype );
        if( v.kind == 1 ) {
            base = available.recipes_that_produce( target );
        } else if( v.kind == 2 ) {
            for( const recipe *r : available.of_component( target ) ) {
                base.push_back( r );
            }
        } else if( v.kind == 3 ) {
            for( const recipe *r : available ) {
                if( in_all_catalog( r ) ) {
                    base.push_back( r );
                }
            }
        }
    } else if( s.special == kRailAll ) {
        for( const recipe *r : available ) {
            if( in_all_catalog( r ) ) {
                base.push_back( r );
            }
        }
    } else if( s.special == 0 ) {
        base = available.favorite();
    } else if( s.special == 1 ) {
        base = available.recent();
    } else if( s.special == 2 ) {
        base = available.hidden();
    } else {
        base = category_recipes( u, s.cat, s.sub );
    }

    std::vector<const recipe *> visible;
    visible.reserve( base.size() );
    for( const recipe *r : base ) {
        if( r == nullptr || r->obsolete ) {
            continue;
        }
        if( s.special != 2 && is_hidden( r ) ) {
            continue;
        }
        visible.push_back( r );
    }
    std::vector<const recipe *> filtered = s.filter.empty() ? visible :
                                            filter_rows( u, visible, s.filter );
    if( !s.filter.empty() ) {
        // A nested row is a container, not a craftable recipe: include it when
        // one of its descendants matches so the list can show that child.
        std::set<const recipe *> present( filtered.begin(), filtered.end() );
        for( const recipe *r : visible ) {
            if( r->is_nested() && !present.count( r ) &&
                recipe_matches_query( u, r, s.filter ) ) {
                filtered.push_back( r );
            }
        }
    }

    if( s.only_craftable ) {
        std::vector<const recipe *> keep;
        keep.reserve( filtered.size() );
        for( const recipe *r : filtered ) {
            // "Only craftable": rows the selected crafter can actually make.
            if( availability_cached( u, r ).can_craft ) {
                keep.push_back( r );
            }
        }
        filtered = keep;
    }

    const auto craft_rank = [&]( const recipe * r ) {
        return availability_cached( u, r ).can_craft ? 1 : 0;
    };
    if( s.sort_mode == 1 ) {
        std::stable_sort( filtered.begin(), filtered.end(),
        [&]( const recipe * a, const recipe * b ) {
            if( a->result_name() != b->result_name() ) {
                return a->result_name() < b->result_name();
            }
            return a->difficulty < b->difficulty;
        } );
    } else if( s.sort_mode == 2 ) {
        std::stable_sort( filtered.begin(), filtered.end(),
        [&]( const recipe * a, const recipe * b ) {
            if( a->difficulty != b->difficulty ) {
                return a->difficulty < b->difficulty;
            }
            return a->result_name() < b->result_name();
        } );
    } else if( s.sort_mode == 3 ) {
        std::stable_sort( filtered.begin(), filtered.end(),
        [&]( const recipe * a, const recipe * b ) {
            const time_duration ta = a->time_to_craft( u );
            const time_duration tb = b->time_to_craft( u );
            if( ta != tb ) {
                return ta < tb;
            }
            return a->result_name() < b->result_name();
        } );
    } else if( s.sort_mode == 4 ) {
        std::stable_sort( filtered.begin(), filtered.end(),
        [&]( const recipe * a, const recipe * b ) {
            if( craft_rank( a ) != craft_rank( b ) ) {
                return craft_rank( a ) > craft_rank( b );
            }
            return a->result_name() < b->result_name();
        } );
    } else if( s.sort_mode == 5 ) {
        const std::vector<const recipe *> recent = available.recent();
        std::map<std::string, int> order;
        for( int i = 0; i < static_cast<int>( recent.size() ); ++i ) {
            order.emplace( recent[static_cast<size_t>( i )]->ident().str(), i );
        }
        std::stable_sort( filtered.begin(), filtered.end(),
        [&]( const recipe * a, const recipe * b ) {
            const auto ia = order.find( a->ident().str() );
            const auto ib = order.find( b->ident().str() );
            const int va = ia == order.end() ? std::numeric_limits<int>::max() : ia->second;
            const int vb = ib == order.end() ? std::numeric_limits<int>::max() : ib->second;
            if( va != vb ) {
                return va < vb;
            }
            return a->result_name() < b->result_name();
        } );
    } else if( s.special != 1 ) {
        // Vanilla ordering: unread first (option), craftable first, easier first,
        // name, then faster.  Recent keeps its own order unless a sort is chosen.
        const bool unread = unread_first();
        std::stable_sort( filtered.begin(), filtered.end(),
        [&]( const recipe * a, const recipe * b ) {
            if( unread && is_read( a ) != is_read( b ) ) {
                return !is_read( a );
            }
            const bool ca = availability_cached( u, a ).can_craft;
            const bool cb = availability_cached( u, b ).can_craft;
            if( ca != cb ) {
                return ca;
            }
            if( a->difficulty != b->difficulty ) {
                return a->difficulty < b->difficulty;
            }
            if( a->result_name() != b->result_name() ) {
                return a->result_name() < b->result_name();
            }
            return b->time_to_craft( u ) < a->time_to_craft( u );
        } );
    }

    std::vector<list_entry> rows;
    rows.reserve( filtered.size() );
    for( const recipe *r : filtered ) {
        list_entry e;
        e.rec = r;
        e.nested = r->is_nested();
        e.practice = r->is_practice();
        e.name = r->result_name();
        const avail_info a = availability_cached( u, r );
        e.craftable = a.can_craft;
        e.color = color_for( a );
        e.unread = !is_read( r );
        e.favorite = uistate.favorite_recipes.count( r->ident() ) != 0;
        rows.push_back( e );
        if( !e.nested ) {
            continue;
        }
        // A nested category can contain another nested category (bandages are
        // the common case), so children are expanded recursively.  Each row
        // carries its depth for indentation; a nested child keeps its own
        // expand toggle just like a top-level nested row.
        std::function<void( const recipe *, int )> add_children =
        [&]( const recipe *parent, int depth ) {
            if( s.filter.empty() && !s.open_groups.count( parent->ident().str() ) ) {
                return;
            }
            for( const recipe_id &child_id : parent->nested_category_data ) {
                const recipe *child = &child_id.obj();
                if( child == nullptr || child->obsolete || is_hidden( child ) ||
                    !available.contains( child ) ) {
                    continue;
                }
                if( !s.filter.empty() && !recipe_matches_query( u, child, s.filter ) ) {
                    continue;
                }
                list_entry c;
                c.rec = child;
                c.child = true;
                c.depth = depth;
                c.nested = child->is_nested();
                c.practice = child->is_practice();
                c.name = child->result_name();
                const avail_info ca = availability_cached( u, child );
                if( s.only_craftable && !ca.can_craft ) {
                    continue;
                }
                c.craftable = ca.can_craft;
                c.color = color_for( ca );
                c.unread = !is_read( child );
                c.favorite = uistate.favorite_recipes.count( child->ident() ) != 0;
                rows.push_back( c );
                if( c.nested ) {
                    add_children( child, depth + 1 );
                }
            }
        };
        add_children( r, 1 );
    }
    return rows;
}

void build_rail( Character &u )
{
    craft_state &s = cs();
    recipe_subset &available = u.get_group_available_recipes();
    s.rail.clear();
    const auto push_special = [&]( int kind, const std::string &label,
    const std::vector<const recipe *> &list ) {
        rail_entry e;
        e.kind = kind;
        e.label = label;
        e.count = static_cast<int>( list.size() );
        e.unread = false;
        for( const recipe *r : list ) {
            if( !is_read( r ) ) {
                e.unread = true;
                break;
            }
        }
        s.rail.push_back( e );
    };
    std::vector<const recipe *> all_available;
    for( const recipe *r : available ) {
        if( !in_all_catalog( r ) || is_hidden( r ) ) {
            continue;
        }
        all_available.push_back( r );
    }
    push_special( kRailAll, ui_txt( "All" ), all_available );
    push_special( 0, ui_txt( "Favorites" ), available.favorite() );
    push_special( 1, ui_txt( "Recent" ), available.recent() );
    push_special( 2, ui_txt( "Hidden" ), available.hidden() );

    for( const craft_cat &cat : s.cats ) {
        const crafting_category_id cid( cat.id );
        const std::vector<const recipe *> all = available.in_category( cid, std::string() );
        rail_entry e;
        e.kind = 3;
        e.cat = cat.id;
        e.label = cat.name;
        e.count = 0;
        e.unread = false;
        for( const recipe *r : all ) {
            if( r == nullptr || r->obsolete || is_hidden( r ) ) {
                continue;
            }
            ++e.count;
            if( !is_read( r ) ) {
                e.unread = true;
            }
        }
        s.rail.push_back( e );
        if( s.special < 0 && s.cat == cat.id ) {
            for( const auto &sub : cat.subs ) {
                const std::vector<const recipe *> sub_recipes =
                    available.in_category( cid, sub.first == "CSC_ALL" ? std::string() : sub.first );
                rail_entry se;
                se.kind = 4;
                se.cat = cat.id;
                se.sub = sub.first;
                se.label = sub.second;
                se.count = 0;
                se.unread = false;
                for( const recipe *r : sub_recipes ) {
                    if( r == nullptr || r->obsolete || is_hidden( r ) ) {
                        continue;
                    }
                    ++se.count;
                    if( !is_read( r ) ) {
                        se.unread = true;
                    }
                }
                s.rail.push_back( se );
            }
        }
    }
    // Re-anchor the rail cursor on the row that represents the current
    // selection.  Switching category collapses the previously expanded one and
    // expands the new one, so every row index below it moves; keeping the old
    // index made the highlight land on a different category (e.g. 弹药 showed
    // up as 化学 after expanding 武器 first).
    int sel = -1;
    if( s.special >= 0 ) {
        for( int i = 0; i < static_cast<int>( s.rail.size() ); ++i ) {
            if( s.rail[static_cast<size_t>( i )].kind == s.special ) {
                sel = i;
                break;
            }
        }
    } else if( !s.cat.empty() ) {
        for( int i = 0; i < static_cast<int>( s.rail.size() ); ++i ) {
            const rail_entry &e = s.rail[static_cast<size_t>( i )];
            if( e.kind == 4 && e.cat == s.cat && e.sub == s.sub ) {
                sel = i;
                break;
            }
        }
        if( sel < 0 ) {
            for( int i = 0; i < static_cast<int>( s.rail.size() ); ++i ) {
                const rail_entry &e = s.rail[static_cast<size_t>( i )];
                if( e.kind == 3 && e.cat == s.cat ) {
                    sel = i;
                    break;
                }
            }
        }
    }
    if( sel >= 0 ) {
        s.rail_sel = sel;
    } else if( s.rail_sel >= static_cast<int>( s.rail.size() ) ) {
        s.rail_sel = std::max( 0, static_cast<int>( s.rail.size() ) - 1 );
    }
    if( s.rail_sel < s.rail_scroll ) {
        s.rail_scroll = s.rail_sel;
    }
}

void rebuild( Character &u )
{
    craft_state &s = cs();
    if( s.avail_dirty ) {
        s.avail_cache.clear();
        s.avail_dirty = false;
    }
    build_categories();
    build_rail( u );
    s.rows = build_rows( u );
    if( !s.restore_recipe.empty() ) {
        // pop_chain_view() restores by id because the list sort depends on the
        // read state, which the jump itself may have changed.
        for( int i = 0; i < static_cast<int>( s.rows.size() ); ++i ) {
            if( s.rows[static_cast<size_t>( i )].rec->ident().str() == s.restore_recipe ) {
                s.list_sel = i;
                s.list_scroll = std::max( 0, i - s.list_visible / 2 );
                break;
            }
        }
        s.restore_recipe.clear();
    }
    s.list_sel = std::max( 0, std::min( static_cast<int>( s.rows.size() ) - 1, s.list_sel ) );
    s.detail_sig.clear();
    s.item_sig.clear();
    s.dirty = false;
}

std::string state_signature( const Character &u )
{
    ( void )u;
    const craft_state &s = cs();
    std::string sig = s.cat + "|" + s.sub + "|" + std::to_string( s.special ) + "|" +
                      s.filter + "|" + std::to_string( s.sort_mode ) + "|" +
                      std::to_string( s.only_craftable ? 1 : 0 ) + "|" +
                      std::to_string( static_cast<int>( s.chain.size() ) );
    for( const craft_view &v : s.chain ) {
        sig += "|" + std::to_string( v.kind ) + ":" + v.itype;
    }
    sig += "|" + std::to_string( uistate.hidden_recipes.size() );
    sig += "|" + std::to_string( uistate.favorite_recipes.size() );
    return sig;
}

// ---------------------------------------------------------------- details --
std::string color_tag( nc_color c )
{
    // get_tag_from_color() already returns the complete "<color_x>" tag; wrapping
    // it again produced "<color_<color_x>>", which the markup parser read as an
    // unknown colour and left a stray '>' at the start of every coloured line.
    return get_tag_from_color( c );
}

std::string item_name( const itype_id &id, int count )
{
    const itype *type = item::find_type( id );
    return type->nname( std::max( 1, count ) );
}

void add_rule( std::vector<detail_line> &out )
{
    detail_line d;
    d.rule = true;
    out.push_back( d );
}

void add_title( std::vector<detail_line> &out, const std::string &t )
{
    detail_line d;
    d.text = color_tag( c_light_blue ) + t + "</color>";
    d.title = true;
    out.push_back( d );
}

std::string strip_nl( std::string s )
{
    while( !s.empty() && ( s.back() == '\n' || s.back() == '\r' ) ) {
        s.pop_back();
    }
    return s;
}

std::string component_text( Character &u, const component &comp, int batch, bool tool )
{
    const inventory &inv = u.crafting_inventory();
    const int count = std::abs( comp.count ) * batch;
    const bool has = tool ? static_cast<const tool_comp &>( comp ).has( inv, return_true<item>,
                       batch ) :
                     static_cast<const item_comp &>( comp ).has( inv, return_true<item>, batch );
    // Green = available, red = missing.  A missing alternative stays red even
    // when another member of the group is available: the row the player is
    // looking at is still missing, and the list is sorted with satisfied
    // alternatives first so the group reads top-down.
    const nc_color c = has ? c_light_green : c_light_red;
    return color_tag( c ) + item_name( comp.type, count ) + "</color>" +
           " x" + std::to_string( count );
}

std::vector<detail_line> build_detail( Character &u, const recipe *rec, int batch )
{
    std::vector<detail_line> out;
    if( rec == nullptr ) {
        detail_line d;
        d.text = ui_txt( "No recipe selected." );
        out.push_back( d );
        return out;
    }
    if( rec->is_nested() ) {
        detail_line head;
        head.text = color_tag( c_light_blue ) + rec->result_name( true ) + "</color>";
        head.title = true;
        out.push_back( head );
        detail_line hint;
        hint.text = ui_txt( "Nested recipes; expand the row in the list to pick one." );
        out.push_back( hint );
        add_rule( out );
        // Direct children only; a child that is itself a nested category can be
        // expanded in the list, so the detail stays a short index, not a tree.
        for( const recipe_id &cid : rec->nested_category_data ) {
            const recipe *child = &cid.obj();
            if( child == nullptr || child->obsolete || is_hidden( child ) ) {
                continue;
            }
            detail_line d;
            const bool can = availability_of( u, child, batch ).can_craft;
            d.text = color_tag( can ? c_light_green : c_light_gray ) +
                     std::string( child->is_nested() ? "▸ " : "" ) + child->result_name() +
                     "</color>";
            d.action = 4;
            d.arg = child->ident().str();
            if( !child->result().is_null() ) {
                d.icon = child->result().str();
            }
            out.push_back( d );
        }
        return out;
    }
    const avail_info a = availability_of( u, rec, batch );
    const std::string rid = rec->ident().str();

    detail_line head;
    head.text = color_tag( color_for( a ) ) + rec->result_name( true ) + "</color>";
    if( !rec->result().is_null() ) {
        head.icon = rec->result().str();
    }
    if( rec->makes_amount() > 1 ) {
        head.text += string_format( "  x%d", rec->makes_amount() );
    }
    if( batch > 1 ) {
        head.text += string_format( "  (%dx)", batch );
    }
    head.title = true;
    out.push_back( head );

    {
        detail_line d;
        // Vanilla puts the newline inside the msgid (e.g. "Primary skill: %s\n"),
        // so the exact string is reused for the catalogue lookup and only the
        // trailing newline is stripped for this one-line renderer.
        d.text = strip_nl( string_format( _( "Primary skill: %s\n" ),
                                          rec->primary_skill_string( u ) ) );
        out.push_back( d );
    }
    if( rec->is_practice() ) {
        detail_line d;
        d.text = string_format( ui_txt( "Practice recipe - trains %s" ),
                                rec->primary_skill_string( u ) );
        out.push_back( d );
    }
    if( !a.primary_ok ) {
        detail_line d;
        d.text = strip_nl( rec->is_practice() ?
                           _( "<color_red>Crafter cannot practice this because they lack the theoretical knowledge for it.</color>\n" ) :
                           _( "<color_red>Crafter cannot craft this because they lack the theoretical knowledge to understand the recipe.</color>\n" ) );
        out.push_back( d );
    }
    if( !rec->required_skills.empty() ) {
        detail_line d;
        d.text = strip_nl( string_format( _( "Other skills: %s\n" ),
                                          rec->required_skills_string( u ) ) );
        out.push_back( d );
    }

    // Proficiencies: required, used (the bonus side) and missing, the same three
    // lines vanilla prints.
    {
        const std::string required = rec->required_proficiencies_string( &u );
        const std::string used = rec->used_proficiencies_string( &u );
        const std::string missing = rec->missing_proficiencies_string( &u );
        if( !required.empty() ) {
            detail_line d;
            d.text = strip_nl( string_format( _( "Proficiencies Required: %s\n" ), required ) );
            out.push_back( d );
        }
        if( !used.empty() ) {
            detail_line d;
            d.text = strip_nl( string_format( _( "Proficiencies Used: %s\n" ), used ) );
            out.push_back( d );
        }
        if( !missing.empty() ) {
            detail_line d;
            d.text = strip_nl( string_format( _( "Proficiencies Missing: %s\n" ), missing ) );
            out.push_back( d );
        }
    }

    // Success / failure, same wording and colour thresholds as vanilla.
    {
        const float minor = 100.0f * ( 1.0f - u.recipe_success_chance( *rec ) );
        const char *minor_color = minor > 75 ? "yellow" : minor > 50 ? "light_gray" :
        minor > 25 ? "green" : "cyan";
        detail_line d;
        d.text = string_format( _( "Minor Failure Chance: <color_%s>%2.2f%%</color>" ), minor_color,
                                minor );
        const float success = 100.0f * u.recipe_success_chance( *rec );
        d.tip = string_format( ui_txt( "Success chance: %.2f%%" ), success ) +
                "\n" + string_format( ui_txt( "Primary skill: %s %d / difficulty %d" ),
                                      rec->primary_skill_string( u ),
                                      static_cast<int>( u.get_skill_level( rec->skill_used ) ),
                                      rec->get_difficulty( u ) );
        out.push_back( d );
        const float catastrophic = 100.0f * u.item_destruction_chance( *rec );
        const char *cat_color = catastrophic > 50 ? "i_red" : catastrophic > 20 ? "red" :
        catastrophic > 5 ? "yellow" : "light_gray";
        detail_line e;
        e.text = string_format( _( "Catastrophic Failure Chance: <color_%s>%2.2f%%</color>" ),
                                cat_color, catastrophic );
        e.tip = string_format( ui_txt( "Item destruction chance: %.2f%%" ), catastrophic ) +
                "\n" + ui_txt( "Rolled when a craft attempt fails; some recipes never destroy components." );
        out.push_back( e );
    }

    if( !rec->is_nested() ) {
        const int turns = static_cast<int>( u.expected_time_to_craft( *rec, batch ) /
                                            to_moves<int>( 1_turns ) );
        detail_line d;
        d.text = strip_nl( string_format( _( "Time to complete: <color_cyan>%s</color>\n" ),
                                          to_string( time_duration::from_turns( turns ) ) ) );
        // Calculation breakdown, kept out of the body (§15.2).
        const int64_t base_moves = rec->time_to_craft_moves( u, recipe_time_flag::ignore_proficiencies );
        const float prof = rec->proficiency_time_maluses( u );
        const float prof_max = rec->max_proficiency_time_maluses( u );
        const float speed = u.crafting_speed_multiplier( *rec );
        d.tip = string_format( ui_txt( "Base time (no proficiencies): %s" ),
                               to_string( time_duration::from_moves( base_moves ) ) ) +
                "\n" + string_format( ui_txt( "Proficiency time multiplier: %.2f (best %.2f)" ),
                                      prof, prof_max ) +
                "\n" + string_format( ui_txt( "Crafting speed multiplier: %.2f" ), speed ) +
                "\n" + string_format( ui_txt( "Assistants: %d" ), u.available_assistant_count( *rec ) ) +
                "\n" + string_format( ui_txt( "Batch size: %d" ), batch );
        out.push_back( d );
    }
    {
        const std::string savings = rec->batch_savings_string();
        if( !savings.empty() ) {
            detail_line d;
            d.text = strip_nl( string_format( _( "Batch time savings: <color_cyan>%s</color>\n" ),
                                              savings ) );
            out.push_back( d );
        }
    }
    {
        detail_line d;
        d.text = strip_nl( string_format( _( "Activity level: <color_cyan>%s</color>\n" ),
                                          display::activity_level_str( rec->exertion_level() ) ) );
        out.push_back( d );
    }
    if( rec->makes_amount() > 1 ) {
        detail_line d;
        d.text = strip_nl( string_format( _( "Recipe makes: <color_cyan>%d</color>\n" ),
                                          rec->makes_amount() ) );
        out.push_back( d );
    }
    {
        const std::string mode = rec->has_flag( "BLIND_EASY" ) ? _( "Easy" ) :
                                 rec->has_flag( "BLIND_HARD" ) ? _( "Hard" ) :
                                 _( "Impossible" );
        detail_line d;
        d.text = strip_nl( string_format( _( "Craftable in the dark?  <color_cyan>%s</color>\n" ),
                                          mode ) );
        out.push_back( d );
    }
    if( !rec->result().is_null() ) {
        const inventory &inv = u.crafting_inventory();
        const int nearby = inv.count_item( rec->result() );
        std::string nearby_string;
        if( nearby == 0 ) {
            nearby_string = "<color_light_gray>0</color>";
        } else if( nearby > 9000 ) {
            nearby_string = _( "<color_red>It's Over 9000!!!</color>" );
        } else {
            nearby_string = string_format( "<color_yellow>%d</color>", nearby );
        }
        detail_line d;
        d.text = strip_nl( string_format( _( "Nearby: %s\n" ), nearby_string ) );
        out.push_back( d );
    }
    if( a.can_craft && a.rotten ) {
        detail_line d;
        d.text = strip_nl( _( "<color_red>Will use rotten ingredients</color>\n" ) );
        out.push_back( d );
    }
    if( a.can_craft && a.favorite ) {
        detail_line d;
        d.text = strip_nl( _( "<color_red>Will use favorited ingredients</color>\n" ) );
        out.push_back( d );
    }

    // Proficiency bonuses/penalties: vanilla prints the green "faster than
    // normal" line only when the known proficiencies already help, and the red
    // line when the required proficiencies are missing entirely.
    {
        const float tm = rec->proficiency_time_maluses( u );
        const float max_tm = rec->max_proficiency_time_maluses( u );
        const float sm = rec->proficiency_skill_maluses( u );
        const float max_sm = rec->max_proficiency_skill_maluses( u );
        const std::string tip = tm > 0.0f ?
                                string_format( ui_txt( "Time multiplier with proficiencies: %.2f (best %.2f)" ),
                                               tm, max_tm ) :
                                ui_txt( "No proficiency affects the crafting time for this recipe." );
        const std::string skill_tip = string_format(
                                          ui_txt( "Effective skill bonus from proficiencies: +%.2f (max +%.2f)" ),
                                          sm, max_sm );
        if( a.profs && tm > 0.0f && tm < max_tm && sm < max_sm ) {
            detail_line d;
            d.text = strip_nl( string_format(
                                   _( "<color_green>This recipe will be %.2fx faster than normal, and your effective skill will be %.2f levels higher than normal, because of the proficiencies the crafter has.</color>\n" ),
                                   max_tm / tm, max_sm - sm ) );
            d.tip = tip + "\n" + skill_tip;
            out.push_back( d );
        } else if( a.profs && tm > 0.0f && tm < max_tm ) {
            detail_line d;
            d.text = strip_nl( string_format(
                                   _( "<color_green>This recipe will be %.2fx faster than normal, because of the proficiencies the crafter has.</color>\n" ),
                                   max_tm / tm ) );
            d.tip = tip + "\n" + skill_tip;
            out.push_back( d );
        } else if( a.profs && sm < max_sm ) {
            detail_line d;
            d.text = strip_nl( string_format(
                                   _( "<color_green>Your effective skill will be %.2f levels higher than normal, because of the proficiencies the crafter has.</color>\n" ),
                                   max_sm - sm ) );
            d.tip = tip + "\n" + skill_tip;
            out.push_back( d );
        }
        if( !a.can_craft && !a.profs ) {
            detail_line d;
            d.text = strip_nl(
                         _( "<color_red>Cannot be crafted because the crafter lacks the required proficiencies.</color>\n" ) );
            out.push_back( d );
        }
    }

    if( rec->has_byproducts() ) {
        add_rule( out );
        add_title( out, strip_nl( _( "Byproducts:\n" ) ) );
        for( const auto &bp : rec->get_byproducts() ) {
            const itype *type = item::find_type( bp.first );
            const int amount = bp.second * batch;
            detail_line d;
            d.text = type->nname( std::max( 1, amount ) ) +
                     string_format( " %d", amount );
            d.icon = bp.first.str();
            out.push_back( d );
        }
    }

    if( !rec->is_nested() ) {
        const requirement_data &req = rec->simple_requirements();
        const inventory &inv = u.crafting_inventory();
        const auto filter = rec->get_component_filter( recipe_filter_flags::none );

        add_rule( out );
        add_title( out, _( "Tools required:" ) );
        const auto &qualities = req.get_qualities();
        bool any_tool = false;
        for( const auto &group : qualities ) {
            for( const quality_requirement &q : group ) {
                detail_line d;
                const bool has = q.has( inv, return_true<item>, 0 );
                d.text = color_tag( has ? c_light_green : c_light_red ) +
                         q.to_string() + "</color>";
                d.action = 5;
                d.arg = q.type.obj().name.translated();
                out.push_back( d );
                any_tool = true;
            }
        }
        const auto &tools = req.get_tools();
        for( size_t gi = 0; gi < tools.size(); ++gi ) {
            const auto &group = tools[gi];
            if( group.empty() ) {
                continue;
            }
            any_tool = true;
            const std::string key = rid + "#t" + std::to_string( gi );
            const bool open = cs().open_groups.count( key ) != 0;
            std::vector<const tool_comp *> ordered;
            ordered.reserve( group.size() );
            int available_count = 0;
            for( const tool_comp &t : group ) {
                ordered.push_back( &t );
                if( t.has( inv, return_true<item>, batch ) ) {
                    ++available_count;
                }
            }
            // Satisfied alternatives first, so a group reads "what I have" then
            // "what else would do".
            std::stable_sort( ordered.begin(), ordered.end(),
            [&]( const tool_comp * a, const tool_comp * b ) {
                return a->has( inv, return_true<item>, batch ) &&
                       !b->has( inv, return_true<item>, batch );
            } );
            const size_t limit = open ? ordered.size() : std::min<size_t>( 2, ordered.size() );
            for( size_t i = 0; i < limit; ++i ) {
                detail_line d;
                d.text = ( i == 0 ? "" : _( " OR " ) ) +
                         component_text( u, *ordered[i], batch, true );
                d.action = 1;
                d.arg = ordered[i]->type.str();
                d.icon = ordered[i]->type.str();
                out.push_back( d );
            }
            if( !open && ordered.size() > limit ) {
                detail_line d;
                d.text = color_tag( c_light_cyan ) + "▸ " +
                         string_format( ui_txt( "… and %d more" ),
                                        static_cast<int>( ordered.size() - limit ) ) + "</color>";
                d.action = 3;
                d.arg = key;
                out.push_back( d );
            }
            if( open && ordered.size() > 2u ) {
                detail_line d;
                d.text = color_tag( c_light_cyan ) + ui_txt( "▾ collapse" ) + "</color>";
                d.action = 3;
                d.arg = key;
                out.push_back( d );
            }
            if( available_count == 0 ) {
                detail_line d;
                d.text = color_tag( c_light_red ) + ui_txt( "no matching tool in range" ) + "</color>";
                out.push_back( d );
            }
        }
        if( !any_tool ) {
            detail_line d;
            d.text = color_tag( c_light_green ) + _( "NONE" ) + "</color>";
            out.push_back( d );
        }

        add_rule( out );
        add_title( out, _( "Components required:" ) );
        const auto &components = req.get_components();
        for( size_t gi = 0; gi < components.size(); ++gi ) {
            const auto &group = components[gi];
            if( group.empty() ) {
                continue;
            }
            const std::string key = rid + "#c" + std::to_string( gi );
            const bool open = cs().open_groups.count( key ) != 0;
            std::vector<const item_comp *> ordered;
            ordered.reserve( group.size() );
            int available_count = 0;
            for( const item_comp &c : group ) {
                ordered.push_back( &c );
                if( c.has( inv, filter, batch ) ) {
                    ++available_count;
                }
            }
            std::stable_sort( ordered.begin(), ordered.end(),
            [&]( const item_comp * a, const item_comp * b ) {
                return a->has( inv, filter, batch ) && !b->has( inv, filter, batch );
            } );
            const size_t limit = open ? ordered.size() : std::min<size_t>( 3, ordered.size() );
            for( size_t i = 0; i < limit; ++i ) {
                detail_line d;
                d.text = ( i == 0 ? "" : _( " OR " ) ) +
                         component_text( u, *ordered[i], batch, false );
                d.action = 1;
                d.arg = ordered[i]->type.str();
                d.icon = ordered[i]->type.str();
                out.push_back( d );
            }
            if( !open && ordered.size() > limit ) {
                detail_line d;
                d.text = color_tag( c_light_cyan ) + "▸ " +
                         string_format( ui_txt( "… and %d more" ),
                                        static_cast<int>( ordered.size() - limit ) ) + "</color>";
                d.action = 3;
                d.arg = key;
                out.push_back( d );
            }
            if( open && ordered.size() > 3u ) {
                detail_line d;
                d.text = color_tag( c_light_cyan ) + ui_txt( "▾ collapse" ) + "</color>";
                d.action = 3;
                d.arg = key;
                out.push_back( d );
            }
        }
    }

    if( !u.knows_recipe( rec ) ) {
        add_rule( out );
        detail_line d;
        d.text = strip_nl( _( "Recipe not memorized yet\n" ) );
        out.push_back( d );
        const std::set<itype_id> books = u.get_books_for_recipe( u.crafting_inventory(), rec );
        if( !books.empty() ) {
            std::string names;
            for( const itype_id &id : books ) {
                if( !names.empty() ) {
                    names += ", ";
                }
                names += color_tag( c_cyan ) + item_name( id, 1 ) + "</color>";
            }
            detail_line b;
            b.text = strip_nl( string_format( _( "Written in: %s\n" ), names ) );
            out.push_back( b );
        }
    }
    return out;
}

std::vector<std::string> build_item_lines( Character &u, const recipe *rec, int batch )
{
    ( void )u;
    std::vector<std::string> out;
    if( rec == nullptr ) {
        out.push_back( ui_txt( "No result item." ) );
        return out;
    }
    if( rec->is_nested() ) {
        out.push_back( ui_txt( "Nested recipe: no item is produced directly." ) );
        return out;
    }
    if( rec->result().is_null() ) {
        out.push_back( rec->is_practice() ?
                       ui_txt( "Practice recipe: no item is produced." ) :
                       ui_txt( "No result item." ) );
        return out;
    }
    item result( rec->result() );
    std::vector<iteminfo> info;
    result.info( info, &iteminfo_query::all, batch );
    std::vector<iteminfo> none;
    const std::string text = format_item_info( info, none );
    // One string per rendered line so the pane can fold the long tail (§15.10).
    size_t begin = 0;
    while( begin <= text.size() ) {
        size_t end = text.find( '\n', begin );
        if( end == std::string::npos ) {
            end = text.size();
        }
        std::string line = text.substr( begin, end - begin );
        if( !line.empty() ) {
            out.push_back( std::move( line ) );
        }
        if( end == text.size() ) {
            break;
        }
        begin = end + 1;
    }
    return out;
}

// ------------------------------------------------------------------ layout --
struct pane {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    ImVec2 mn() const {
        return ImVec2( x, y );
    }
    ImVec2 mx() const {
        return ImVec2( x + w, y + h );
    }
};

void pane_frame( ImDrawList *dl, const pane &p, const std::string &title, bool focused = false )
{
    dl->AddRectFilled( p.mn(), p.mx(), kPaneBg );
    dl->AddRect( p.mn(), p.mx(), focused ? kAccent : kLineStrong, 0.0f, 0, 1.0f );
    const float S = ImGui::GetFontSize();
    if( focused ) {
        // Focused column gets a 3 px accent strip along its top edge so the
        // keyboard focus is visible at a glance (docs/27 §9).
        dl->AddRectFilled( ImVec2( p.x, p.y ), ImVec2( p.x + p.w, p.y + 3.0f ), kAccent );
    }
    text( dl, ImVec2( p.x + 6.0f, p.y + 4.0f ), title, focused ? kTextL1 : kTextDim, 0.85f );
    dl->AddLine( ImVec2( p.x + 6.0f, p.y + S * 1.2f ),
                 ImVec2( p.x + p.w - 6.0f, p.y + S * 1.2f ), kLineWeak, 1.0f );
}

void draw_rail( Character &u, const pane &p )
{
    craft_state &s = cs();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    const float row_h = S * 1.35f;
    const float pad = 6.0f;
    pane_frame( dl, p, ui_txt( "Categories" ), s.focus == 0 );
    dl->PushClipRect( ImVec2( p.x, p.y + S * 1.3f ), ImVec2( p.x + p.w, p.y + p.h ) );
    const int visible = std::max( 1, static_cast<int>( ( p.h - S * 1.4f ) / row_h ) );
    if( s.rail_sel < s.rail_scroll ) {
        s.rail_scroll = s.rail_sel;
    }
    if( s.rail_sel >= s.rail_scroll + visible ) {
        s.rail_scroll = s.rail_sel - visible + 1;
    }
    float y = p.y + S * 1.35f;
    for( int i = s.rail_scroll; i < static_cast<int>( s.rail.size() ) && i < s.rail_scroll + visible;
         ++i ) {
        const rail_entry &e = s.rail[static_cast<size_t>( i )];
        const bool selected = i == s.rail_sel;
        const ImVec2 mn( p.x + 2.0f, y );
        const ImVec2 mx( p.x + p.w - 2.0f, y + row_h );
        if( rect_hovered( mn, mx ) ) {
            dl->AddRectFilled( mn, mx, selected ? kSelBg : kHoverBg );
        } else if( selected ) {
            dl->AddRectFilled( mn, mx, kSelBg );
        }
        if( selected ) {
            dl->AddRectFilled( ImVec2( p.x, y ), ImVec2( p.x + 2.0f, y + row_h ),
                               IM_COL32( 150, 210, 160, 255 ) );
        }
        const float indent = e.kind == 4 ? S * 0.9f : 0.0f;
        std::string label = e.label;
        if( e.kind == 3 && s.cat == e.cat ) {
            label = "▸ " + label;
        } else if( e.kind == 4 && s.sub == e.sub && s.cat == e.cat ) {
            label = "· " + label;
        }
        text( dl, ImVec2( mn.x + 8.0f + indent, y + row_h * 0.18f ), label,
              rail_is_special( e.kind ) ? kTextL4 : ( selected ? kTextL1 : kTextL3 ), 0.95f );
        const std::string count = string_format( "%d", e.count );
        text_right( dl, mx.x - 8.0f, y + row_h * 0.18f, count, kTextDim, 0.85f );
        if( e.unread ) {
            dl->AddCircleFilled( ImVec2( mx.x - 8.0f - text_w( count.c_str(), S * 0.85f ) - 8.0f,
                                        y + row_h * 0.5f ),
                                 2.5f, IM_COL32( 150, 210, 160, 255 ) );
        }
        if( rect_clicked( mn, mx ) && !popup_open() ) {
            s.rail_sel = i;
            if( rail_is_special( e.kind ) ) {
                s.special = e.kind;
                s.cat.clear();
                s.sub.clear();
                s.chain.clear();
                s.list_sel = 0;
                s.list_scroll = 0;
                s.dirty = true;
            } else if( e.kind == 3 ) {
                s.special = -1;
                s.cat = e.cat;
                s.sub = "CSC_ALL";
                s.chain.clear();
                s.list_sel = 0;
                s.list_scroll = 0;
                s.dirty = true;
            } else {
                s.special = -1;
                s.cat = e.cat;
                s.sub = e.sub;
                s.chain.clear();
                s.list_sel = 0;
                s.list_scroll = 0;
                s.dirty = true;
            }
            // The click target is the rail; keep the focus ring there instead of
            // leaving it on a list row of the previous category (user feedback
            // 2026-11-26 08:21: clicking a collapsed category left the focus
            // visually on a different row).
            s.focus = 0;
        }
        y += row_h;
    }
    dl->PopClipRect();
    ( void )pad;
    ( void )u;
}

void draw_breadcrumb( const pane &p )
{
    craft_state &s = cs();
    if( s.chain.empty() ) {
        return;
    }
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    const float row_h = p.h;
    const ImVec2 mn( p.x + 4.0f, p.y );
    const ImVec2 mx( p.x + p.w - 4.0f, p.y + row_h - 2.0f );
    const bool hover = rect_hovered( mn, mx );
    if( hover ) {
        dl->AddRectFilled( mn, mx, kHoverBg );
    }
    dl->AddRectFilled( ImVec2( p.x, p.y ), ImVec2( p.x + 2.0f, p.y + row_h ),
                       IM_COL32( 150, 210, 160, 255 ) );
    const std::string back = std::string( "◂ " ) + ui_txt( "Back to previous view" );
    text( dl, ImVec2( p.x + 10.0f, p.y + ( row_h - S * 0.9f ) * 0.5f ), back,
          nc_u32( c_light_cyan ), 0.9f );
    const float back_w = text_w( back.c_str(), S * 0.9f );
    text( dl, ImVec2( p.x + 10.0f + back_w + 10.0f, p.y + ( row_h - S * 0.9f ) * 0.5f ),
          s.chain.back().label, kTextDim, 0.85f );
    if( rect_clicked( mn, mx ) && !popup_open() ) {
        pop_chain_view();
    }
}

void draw_list( Character &u, const pane &p )
{
    craft_state &s = cs();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    const float row_h = S * 1.45f;
    pane_frame( dl, p, ui_txt( "Recipes" ), s.focus == 1 );

    // Header controls: "only missing" switch and the sort menu.  Manual rects
    // like every other clickable in the shell (ImGui item hit testing is not
    // reliable inside this window).
    {
        const float ctrl_y = p.y + 3.0f;
        const float ctrl_h = S * 1.25f;
        const std::string sort_label = ui_txt( "Sort" );
        const float sort_w = text_w( sort_label.c_str(), S * 0.82f ) + S * 0.8f;
        const ImVec2 smn( p.x + p.w - 6.0f - sort_w, ctrl_y );
        const ImVec2 smx( p.x + p.w - 6.0f, ctrl_y + ctrl_h );
        dl->AddRectFilled( smn, smx, rect_hovered( smn, smx ) ? kHoverBg :
                           IM_COL32( 50, 49, 47, 255 ), 2.0f );
        text( dl, ImVec2( smn.x + S * 0.4f, ctrl_y + ctrl_h * 0.12f ), sort_label, kTextL1,
              0.82f );
        if( rect_clicked( smn, smx ) && !popup_open() ) {
            ImGui::OpenPopup( "craft_sort" );
        }

        const std::string only_label = ui_txt( "Only craftable" );
        const float only_w = text_w( only_label.c_str(), S * 0.78f );
        const float box_sz = S * 0.85f;
        const float only_x = smn.x - 8.0f - ( box_sz + 4.0f + only_w );
        // Narrow list columns would collide with the pane title; drop the
        // switch rather than paint text over text.
        if( only_x > p.x + S * 3.6f ) {
            const ImVec2 bmn( only_x, p.y + ( ctrl_h - box_sz ) * 0.5f + 6.0f );
            const ImVec2 bmx( bmn.x + box_sz, bmn.y + box_sz );
            dl->AddRect( bmn, bmx, s.only_craftable ? kAccent : kLineStrong, 1.0f, 0, 1.0f );
            if( s.only_craftable ) {
                dl->AddRectFilled( ImVec2( bmn.x + 3.0f, bmn.y + 3.0f ),
                                   ImVec2( bmx.x - 3.0f, bmx.y - 3.0f ), kAccent );
            }
            dl->PushClipRect( ImVec2( p.x, p.y ), ImVec2( p.x + p.w, p.y + S * 1.3f ), true );
            text( dl, ImVec2( bmx.x + 4.0f, bmn.y + box_sz * 0.05f ), only_label,
                  s.only_craftable ? kTextL1 : kTextDim, 0.78f );
            dl->PopClipRect();
            if( rect_clicked( ImVec2( bmn.x, bmn.y - 2.0f ),
                              ImVec2( p.x + p.w - 6.0f - sort_w - 6.0f, bmn.y + box_sz + 2.0f ) ) &&
                !popup_open() ) {
                s.only_craftable = !s.only_craftable;
                s.list_sel = 0;
                s.list_scroll = 0;
                s.dirty = true;
            }
        }
    }

    const float search_h = S * 1.6f;
    const float crumb_h = s.chain.empty() ? 0.0f : S * 1.5f;
    const float header_y = p.y + S * 1.35f;
    const float search_y = header_y + crumb_h;
    const float list_top = search_y + search_h;
    // Hidden page: a bottom bar owns the "clear hidden" button, so the rows
    // stop above it (§15.7).
    const float hidden_bar_h = s.special == 2 ? S * 1.65f : 0.0f;
    const float list_h = p.h - ( list_top - p.y ) - hidden_bar_h;

    if( crumb_h > 0.0f ) {
        // The back crumb owns its own row between the pane title and the
        // search box; the previous layout painted it on top of the input.
        draw_breadcrumb( pane{ p.x, header_y, p.w, crumb_h } );
    }

    // Search box.  ImGui owns the keyboard while it is focused; the shell input
    // loop skips page keys while WantTextInput is set.
    {
        ImGui::SetCursorScreenPos( ImVec2( p.x + 6.0f, search_y ) );
        ImGui::PushID( "craft_search" );
        ImGui::SetNextItemWidth( p.w - 12.0f );
        if( s.filter_focus ) {
            ImGui::SetKeyboardFocusHere();
            s.filter_focus = false;
        }
        char buf[128];
        std::snprintf( buf, sizeof( buf ), "%s", s.filter.c_str() );
        if( ImGui::InputTextWithHint( "##filter", ui_txt( "Search name / ID / pinyin" ), buf,
                                      sizeof( buf ) ) ) {
            s.filter = buf;
            s.list_sel = 0;
            s.list_scroll = 0;
            s.dirty = true;
        }
        ImGui::PopID();
    }

    // Search-box prefix help (docs/27 §4).
    if( rect_hovered( ImVec2( p.x + 6.0f, search_y ),
                      ImVec2( p.x + p.w - 6.0f, search_y + search_h ) ) &&
        !ImGui::GetIO().WantTextInput ) {
        const std::string tip = std::string( ui_txt( "c: component   t: tool   s: any skill   p: primary skill" ) ) +
                                "\n" + ui_txt( "q: product provides quality   Q: recipe requires quality   l: difficulty" ) +
                                "\n" + ui_txt( "m: memorized yes/no   r: product / byproduct   L: length" ) +
                                "\n" + ui_txt( "P: proficiency   V: volume   M: mass   v: covers   e: layer   a: activity" );
        draw_tip( tip, s.page_x, s.page_y, s.page_w, s.page_h );
    }

    dl->PushClipRect( ImVec2( p.x, list_top ), ImVec2( p.x + p.w, p.y + p.h ) );
    s.list_visible = std::max( 1, static_cast<int>( list_h / row_h ) );
    int total = static_cast<int>( s.rows.size() );
    if( s.list_sel < s.list_scroll ) {
        s.list_scroll = s.list_sel;
    }
    if( s.list_sel >= s.list_scroll + s.list_visible ) {
        s.list_scroll = s.list_sel - s.list_visible + 1;
    }
    s.list_scroll = std::max( 0, std::min( std::max( 0, total - s.list_visible ), s.list_scroll ) );

    float y = list_top;
    for( int i = s.list_scroll; i < total && i < s.list_scroll + s.list_visible; ++i ) {
        const list_entry &e = s.rows[static_cast<size_t>( i )];
        const bool selected = i == s.list_sel;
        const ImVec2 mn( p.x + 2.0f, y );
        const ImVec2 mx( p.x + p.w - 2.0f, y + row_h );
        if( rect_hovered( mn, mx ) ) {
            dl->AddRectFilled( mn, mx, kHoverBg );
        } else if( selected ) {
            dl->AddRectFilled( mn, mx, kSelBg );
        }
        const float indent = static_cast<float>( e.depth ) * S * 1.2f;
        if( e.nested ) {
            const std::string key = e.rec->ident().str();
            const bool open = s.open_groups.count( key ) != 0;
            text( dl, ImVec2( mn.x + 6.0f + indent, y + row_h * 0.18f ),
                  open ? "▾ " + e.name : "▸ " + e.name, kAccent, 0.95f );
            const std::string n = string_format( "(%d)",
                                                 static_cast<int>( e.rec->nested_category_data.size() ) );
            text_right( dl, mx.x - 8.0f, y + row_h * 0.18f, n, kTextDim, 0.85f );
        } else {
            // Icon in front of the name: tileset sprite when available, a text
            // glyph for practice recipes (no result item), clipped name.
            const float icon_sz = row_h * 0.74f;
            const ImVec2 imn( mn.x + 6.0f + indent, y + ( row_h - icon_sz ) * 0.5f );
            if( e.practice ) {
                dl->AddRectFilled( imn, ImVec2( imn.x + icon_sz, imn.y + icon_sz ),
                                   IM_COL32( 44, 52, 66, 255 ), 2.0f );
                text( dl, ImVec2( imn.x + icon_sz * 0.18f, imn.y + icon_sz * 0.02f ),
                      "练", kTextL1, 0.7f );
            } else {
                const item_icon_info ic = recipe_icon( e.rec );
                if( ic.tex != nullptr || !ic.label.empty() ) {
                    draw_icon_graphic( ic, imn, ImVec2( imn.x + icon_sz, imn.y + icon_sz ) );
                }
            }
            const float name_x = imn.x + icon_sz + 4.0f;
            // Badges are laid out from the right edge inwards, then the name is
            // clipped to the space that remains.
            float right = mx.x - 6.0f;
            float new_x = -1.0f;
            float star_x = -1.0f;
            float practice_x = -1.0f;
            const std::string new_label = ui_txt( "NEW" );
            const std::string practice_label = ui_txt( "Practice" );
            if( e.unread ) {
                const float w = text_w( new_label.c_str(), S * 0.75f );
                right -= w;
                new_x = right;
                right -= 4.0f;
            }
            if( e.favorite ) {
                const float w = text_w( "*", S * 0.85f );
                right -= w;
                star_x = right;
                right -= 4.0f;
            }
            if( e.practice ) {
                const float w = text_w( practice_label.c_str(), S * 0.7f );
                right -= w;
                practice_x = right;
                right -= 4.0f;
            }
            dl->PushClipRect( ImVec2( name_x, y ),
                              ImVec2( std::max( name_x + 4.0f, right ), y + row_h ), true );
            text( dl, ImVec2( name_x, y + row_h * 0.18f ), e.name, nc_u32( e.color ), 0.95f );
            dl->PopClipRect();
            if( new_x >= 0.0f ) {
                text( dl, ImVec2( new_x, y + row_h * 0.22f ), new_label,
                      IM_COL32( 150, 210, 160, 255 ), 0.75f );
            }
            if( star_x >= 0.0f ) {
                text( dl, ImVec2( star_x, y + row_h * 0.16f ), "*", nc_u32( c_yellow ), 0.85f );
            }
            if( practice_x >= 0.0f ) {
                text( dl, ImVec2( practice_x, y + row_h * 0.22f ), practice_label,
                      nc_u32( c_light_blue ), 0.7f );
            }
        }
        if( rect_clicked( mn, mx ) && !popup_open() ) {
            s.list_sel = i;
            s.focus = 1;
            if( e.nested ) {
                const std::string key = e.rec->ident().str();
                if( s.open_groups.count( key ) ) {
                    s.open_groups.erase( key );
                } else {
                    s.open_groups.insert( key );
                }
                s.dirty = true;
            } else {
                mark_read_row( e.rec );
                s.detail_sig.clear();
                s.item_sig.clear();
                s.detail_scroll = 0;
                s.item_scroll = 0;
            }
        }
        if( !e.nested && rect_clicked( mn, mx, true ) && !popup_open() ) {
            s.list_sel = i;
            ImGui::OpenPopup( "craft_row_menu" );
        }
        y += row_h;
    }
    dl->PopClipRect();

    // Vertical scrollbar on the right edge of the subcategory list: dragging it
    // is the fast way to cover hundreds of recipes; the cursor is pulled into
    // the visible window so Enter/details still refer to a row on screen.
    if( total > s.list_visible ) {
        const float bar_w = 7.0f;
        const ImVec2 t0( p.x + p.w - bar_w - 2.0f, list_top + 2.0f );
        const ImVec2 t1( p.x + p.w - 2.0f, p.y + p.h - 2.0f );
        const float track_h = t1.y - t0.y;
        const float thumb_h = std::max( 28.0f, track_h * s.list_visible /
                                        static_cast<float>( total ) );
        const int max_scroll = std::max( 0, total - s.list_visible );
        const float frac = max_scroll > 0 ?
                           static_cast<float>( s.list_scroll ) / max_scroll : 0.0f;
        const ImVec2 th0( t0.x, t0.y + frac * ( track_h - thumb_h ) );
        const ImVec2 th1( t1.x, th0.y + thumb_h );
        dl->AddRectFilled( t0, t1, IM_COL32( 40, 39, 37, 200 ), 3.0f );
        const bool bar_hover = rect_hovered( t0, t1 );
        dl->AddRectFilled( th0, th1,
                           ( bar_hover || s.list_bar_drag ) ? kTextL5 :
                           IM_COL32( 90, 88, 84, 255 ), 3.0f );
        if( !popup_open() && !g_block_clicks ) {
            if( bar_hover && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) ) {
                s.list_bar_drag = true;
            }
            if( s.list_bar_drag ) {
                const float span = std::max( 1.0f, track_h - thumb_h );
                const float f = std::max( 0.0f, std::min( 1.0f,
                                      ( ImGui::GetIO().MousePos.y - t0.y - thumb_h * 0.5f ) / span ) );
                s.list_scroll = static_cast<int>( f * max_scroll + 0.5f );
                s.list_sel = std::max( s.list_scroll,
                                       std::min( s.list_sel, s.list_scroll + s.list_visible - 1 ) );
                s.detail_sig.clear();
                s.item_sig.clear();
                if( !ImGui::IsMouseDown( ImGuiMouseButton_Left ) ) {
                    s.list_bar_drag = false;
                }
            }
        }
    }

    // Wheel scrolling over the list moves the cursor, like vanilla's SCROLL_UP /
    // SCROLL_DOWN on the recipe list. Moving only the viewport offset made the
    // "keep selection visible" clamp snap it back, so the list looked like it
    // stopped partway through a long subcategory.
    if( rect_hovered( ImVec2( p.x, list_top ), p.mx() ) && !popup_open() ) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if( wheel != 0.0f && !ImGui::GetIO().WantTextInput && total > 0 ) {
            // One row per notch; fast traversal is the scrollbar's job.
            const int dir = wheel > 0.0f ? -1 : 1;
            const int next = std::max( 0, std::min( total - 1, s.list_sel + dir ) );
            if( next != s.list_sel ) {
                s.list_sel = next;
                const list_entry &e = s.rows[static_cast<size_t>( next )];
                if( !e.nested ) {
                    mark_read_row( e.rec );
                }
                s.detail_sig.clear();
                s.item_sig.clear();
                s.detail_scroll = 0;
                s.item_scroll = 0;
            }
        }
    }

    // Row context menu (favorite / hide / recipe chain).
    if( ImGui::BeginPopup( "craft_row_menu" ) ) {
        if( s.list_sel >= 0 && s.list_sel < total ) {
            const list_entry &e = s.rows[static_cast<size_t>( s.list_sel )];
            if( !e.nested ) {
                const bool fav = uistate.favorite_recipes.count( e.rec->ident() ) != 0;
                if( ImGui::MenuItem( ui_txt( "Favorite" ), nullptr, fav ) ) {
                    if( fav ) {
                        uistate.favorite_recipes.erase( e.rec->ident() );
                    } else {
                        uistate.favorite_recipes.insert( e.rec->ident() );
                    }
                    s.dirty = true;
                }
                const bool hid = is_hidden( e.rec );
                if( ImGui::MenuItem( ui_txt( "Hide" ), nullptr, hid ) ) {
                    if( hid ) {
                        uistate.hidden_recipes.erase( e.rec->ident() );
                    } else {
                        uistate.hidden_recipes.insert( e.rec->ident() );
                    }
                    s.dirty = true;
                }
                if( ImGui::MenuItem( ui_txt( "Recipe chain" ) ) ) {
                    const std::string used = string_format( ui_txt( "Used in %d recipes" ),
                                              static_cast<int>( u.get_group_available_recipes()
                                                      .of_component( e.rec->result() ).size() ) );
                    push_chain_view( 2, e.rec->result().str(), used );
                }
            }
        }
        ImGui::EndPopup();
    }

    // Sort menu (§15.9).  Session-only ordering; the list rebuilds immediately.
    if( ImGui::BeginPopup( "craft_sort" ) ) {
        static const char *sort_names[] = {
            "Default (unread, craftable, difficulty, name, time)",
            "Name", "Difficulty", "Time", "Craftable first", "Recently used"
        };
        for( int i = 0; i < 6; ++i ) {
            if( ImGui::MenuItem( ui_txt( sort_names[i] ), nullptr, s.sort_mode == i ) ) {
                s.sort_mode = i;
                s.list_sel = 0;
                s.list_scroll = 0;
                s.dirty = true;
            }
        }
        ImGui::EndPopup();
    }

    // Hidden page: a bar with the "clear hidden" action.  The count is the
    // persisted hidden set, so it stays meaningful with a filter active (§15.7).
    if( s.special == 2 ) {
        const float by = p.y + p.h - hidden_bar_h;
        dl->AddRectFilled( ImVec2( p.x, by ), ImVec2( p.x + p.w, p.y + p.h ),
                           IM_COL32( 34, 33, 31, 255 ) );
        dl->AddLine( ImVec2( p.x, by ), ImVec2( p.x + p.w, by ), kLineStrong, 1.0f );
        const int n_hidden = static_cast<int>( uistate.hidden_recipes.size() );
        const std::string label = string_format( ui_txt( "Clear hidden (%d)" ), n_hidden );
        const float lw = text_w( label.c_str(), S * 0.8f );
        const ImVec2 hmn( p.x + 6.0f, by + 4.0f );
        const ImVec2 hmx( hmn.x + lw + S * 0.8f, p.y + p.h - 4.0f );
        dl->AddRectFilled( hmn, hmx, rect_hovered( hmn, hmx ) ? kHoverBg :
                           IM_COL32( 50, 49, 47, 255 ), 2.0f );
        text( dl, ImVec2( hmn.x + S * 0.4f, by + S * 0.45f ), label,
              n_hidden > 0 ? kTextL1 : kTextDim, 0.8f );
        if( rect_clicked( hmn, hmx ) && !popup_open() && n_hidden > 0 ) {
            ImGui::OpenPopup( "craft_clear_hidden" );
        }
        if( ImGui::BeginPopup( "craft_clear_hidden" ) ) {
            ImGui::TextUnformatted( ui_txt( "Clear all hidden recipes?" ) );
            if( ImGui::MenuItem( ui_txt( "Confirm" ) ) ) {
                uistate.hidden_recipes.clear();
                s.dirty = true;
            }
            if( ImGui::MenuItem( ui_txt( "Cancel" ) ) ) {
            }
            ImGui::EndPopup();
        }
    }
    ( void )u;
}

void draw_scrollable_lines( ImDrawList *dl, const pane &body, const std::vector<std::string> &lines,
                            int &scroll, int &visible_out, float line_h, float scale,
                            const std::function<void( int, int, const ImVec2 &, const ImVec2 & )>
                            &on_line,
                            const std::function<std::string( int )> &icon_of = nullptr,
                            const std::function<void( int, const ImVec2 &, const ImVec2 & )>
                            &on_icon = nullptr, ImU32 base = kTextL4, int sel_line = -1 )
{
    const float pad = 6.0f;
    const float icon_w = line_h * 0.9f;
    const float icon_gap = 4.0f;
    const float max_w = body.w - pad * 2.0f;
    std::vector<std::vector<std::vector<span>>> wrapped;
    std::vector<float> indents;
    indents.reserve( lines.size() );
    int total = 0;
    for( size_t li = 0; li < lines.size(); ++li ) {
        float ind = 0.0f;
        if( icon_of ) {
            const std::string id = icon_of( static_cast<int>( li ) );
            if( !id.empty() ) {
                ind = icon_w + icon_gap;
            }
        }
        indents.push_back( ind );
        wrapped.push_back( wrap_markup( lines[li], std::max( 40.0f, max_w - ind ), scale, base ) );
        total += static_cast<int>( wrapped.back().size() );
    }
    visible_out = std::max( 1, static_cast<int>( body.h / line_h ) );
    scroll = std::max( 0, std::min( scroll, std::max( 0, total - visible_out ) ) );
    dl->PushClipRect( body.mn(), body.mx() );
    float y = body.y + pad - static_cast<float>( scroll ) * line_h;
    int drawn = 0;
    for( size_t li = 0; li < lines.size() && drawn < visible_out; ++li ) {
        const auto &wrapped_line = wrapped[li];
        for( size_t wi = 0; wi < wrapped_line.size() && drawn < visible_out; ++wi ) {
            const float ry = y;
            const ImVec2 mn( body.x, ry );
            const ImVec2 mx( body.x + body.w, ry + line_h );
            if( ry + line_h > body.y && ry < body.y + body.h ) {
                if( sel_line >= 0 && static_cast<int>( li ) == sel_line ) {
                    dl->AddRectFilled( mn, mx, kSelBg );
                    dl->AddRectFilled( ImVec2( mn.x + 2.0f, mn.y ), ImVec2( mn.x + 5.0f, mx.y ),
                                       kAccent );
                }
                if( wi == 0 && on_icon && indents[li] > 0.0f ) {
                    on_icon( static_cast<int>( li ),
                             ImVec2( body.x + pad, ry + ( line_h - icon_w ) * 0.5f ),
                             ImVec2( body.x + pad + icon_w, ry + ( line_h + icon_w ) * 0.5f ) );
                }
                float x = body.x + pad + indents[li];
                for( const span &sp : wrapped_line[wi] ) {
                    if( !sp.text.empty() ) {
                        text( dl, ImVec2( x, ry + line_h * 0.1f ), sp.text, sp.color, scale );
                        x += text_w( sp.text.c_str(), ImGui::GetFontSize() * scale );
                    }
                }
                if( on_line ) {
                    on_line( static_cast<int>( li ), static_cast<int>( wi ), mn, mx );
                }
                ++drawn;
            }
            y += line_h;
        }
    }
    dl->PopClipRect();
    // Wheel over the body.
    if( !g_block_clicks && rect_hovered( body.mn(), body.mx() ) && !popup_open() ) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if( wheel != 0.0f && !ImGui::GetIO().WantTextInput ) {
            scroll -= static_cast<int>( wheel * 3.0f );
        }
    }
}

// Moves the detail-column keyboard cursor to the next line that actually does
// something (jump to a recipe, expand a group, open "how to make").  Non-action
// rows are skipped so arrows never park on a read-only line.
int scan_detail_sel( const std::vector<detail_line> &v, int from, int dir )
{
    if( v.empty() ) {
        return -1;
    }
    int i = std::max( 0, std::min( static_cast<int>( v.size() ) - 1, from ) );
    for( int guard = 0; guard < static_cast<int>( v.size() ); ++guard ) {
        if( v[static_cast<size_t>( i )].action != 0 ) {
            return i;
        }
        i += dir;
        if( i < 0 || i >= static_cast<int>( v.size() ) ) {
            return -1;
        }
    }
    return -1;
}

// Shared activation for mouse clicks and the keyboard Enter on the detail
// column.  Extracted from draw_detail's click callback so both paths agree.
void activate_detail_line( int line )
{
    craft_state &s = cs();
    if( line < 0 || line >= static_cast<int>( s.detail.size() ) ) {
        return;
    }
    const detail_line &d = s.detail[static_cast<size_t>( line )];
    if( d.action == 3 ) {
        if( s.open_groups.count( d.arg ) ) {
            s.open_groups.erase( d.arg );
        } else {
            s.open_groups.insert( d.arg );
        }
        s.detail_sig.clear();
        return;
    }
    if( d.action == 4 && !d.arg.empty() ) {
        for( int i = 0; i < static_cast<int>( s.rows.size() ); ++i ) {
            if( s.rows[static_cast<size_t>( i )].rec->ident().str() == d.arg ) {
                s.list_sel = i;
                s.list_scroll = std::max( 0, i - s.list_visible / 2 );
                if( s.rows[static_cast<size_t>( i )].nested ) {
                    s.open_groups.insert( d.arg );
                    s.dirty = true;
                }
                mark_read_row( s.rows[static_cast<size_t>( i )].rec );
                s.detail_sig.clear();
                s.item_sig.clear();
                break;
            }
        }
        return;
    }
    if( d.action == 5 && !d.arg.empty() ) {
        const std::string label = string_format( ui_txt( "Provides tool quality: %s" ),
                                  d.arg );
        push_chain_view( 3, d.arg, label, "q:" + d.arg );
        return;
    }
    if( d.action == 1 && !d.arg.empty() ) {
        const std::string label = string_format( ui_txt( "How to make: %s" ),
                                  item_name( itype_id( d.arg ), 1 ) );
        push_chain_view( 1, d.arg, label );
    }
}

void draw_detail( Character &u, const pane &p )
{
    craft_state &s = cs();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    pane_frame( dl, p, ui_txt( "Crafting" ), s.focus == 2 );

    const float batch_h = S * 2.2f;
    pane body{ p.x, p.y + S * 1.35f, p.w, p.h - S * 1.35f - batch_h };
    // Crafter selector: button in the pane title row ("Crafter: name").  The
    // list lives in a modal because the vanilla picker is a modal menu too.
    {
        const std::string label = std::string( ui_txt( "Crafter" ) ) + ": " +
                                  active_crafter().name_and_maybe_activity();
        const float lw = std::min( p.w * 0.6f, text_w( label.c_str(), S * 0.85f ) );
        const ImVec2 bmn( p.x + p.w - 6.0f - lw, p.y + 2.0f );
        const ImVec2 bmx( p.x + p.w - 6.0f, p.y + S * 1.2f );
        dl->PushClipRect( ImVec2( bmn.x, p.y ), ImVec2( bmx.x, bmx.y ), true );
        text( dl, ImVec2( bmn.x, p.y + S * 0.28f ), label, kTextL4, 0.85f );
        dl->PopClipRect();
        if( rect_hovered( bmn, bmx ) ) {
            dl->AddRect( bmn, bmx, kLineStrong, 2.0f, 0, 1.0f );
        }
        if( rect_clicked( bmn, bmx ) && !popup_open() ) {
            open_crafter_menu();
        }
    }
    const recipe *sel = ( s.list_sel >= 0 && s.list_sel < static_cast<int>( s.rows.size() ) ) ?
                        s.rows[static_cast<size_t>( s.list_sel )].rec : nullptr;
    if( sel == nullptr ) {
        return;
    }
    const std::string sig = sel->ident().str() + "#" + std::to_string( s.batch );
    if( s.detail_sig != sig ) {
        s.detail_sig = sig;
        s.detail = build_detail( u, sel, s.batch );
        s.detail_scroll = 0;
        const int first = scan_detail_sel( s.detail, 0, 1 );
        s.detail_sel = first < 0 ? 0 : first;
    }
    if( s.detail_sel < 0 || s.detail_sel >= static_cast<int>( s.detail.size() ) ) {
        s.detail_sel = 0;
    }
    std::vector<std::string> texts;
    texts.reserve( s.detail.size() );
    for( const detail_line &d : s.detail ) {
        if( d.rule ) {
            texts.push_back( "" );
        } else {
            texts.push_back( d.text );
        }
    }
    const float line_h = S * 1.28f;
    // draw_scrollable_lines maps wrapped row -> source line; the click callback
    // receives the source line index so actions can be resolved.
    draw_scrollable_lines( dl, body, texts, s.detail_scroll, s.detail_visible, line_h, 0.95f,
    [&]( int line, int, const ImVec2 &mn, const ImVec2 &mx ) {
        const detail_line &d = s.detail[static_cast<size_t>( std::max( 0, std::min( line,
                                static_cast<int>( s.detail.size() ) - 1 ) ) )];
        if( d.rule ) {
            dl->AddLine( ImVec2( mn.x + 4.0f, mn.y + line_h * 0.5f ),
                         ImVec2( mx.x - 4.0f, mn.y + line_h * 0.5f ), kLineWeak, 1.0f );
            return;
        }
        const bool link = d.action != 0;
        if( link && rect_hovered( mn, mx ) ) {
            dl->AddLine( ImVec2( mn.x + 4.0f, mx.y - 1.0f ), ImVec2( mx.x - 4.0f, mx.y - 1.0f ),
                         kAccent, 1.0f );
            if( rect_clicked( mn, mx ) && !popup_open() ) {
                s.detail_sel = line;
                s.focus = 2;
                activate_detail_line( line );
            }
        }
        if( !d.tip.empty() && rect_hovered( mn, mx ) ) {
            s.hover_tip = d.tip;
            s.hover_tip_mn = mn;
            s.hover_tip_mx = mx;
        }
    },
    [&]( int line ) -> std::string {
        if( line < 0 || line >= static_cast<int>( s.detail.size() ) ) {
            return std::string();
        }
        return s.detail[static_cast<size_t>( line )].icon;
    },
    [&]( int line, const ImVec2 &icmn, const ImVec2 &icmx ) {
        if( line < 0 || line >= static_cast<int>( s.detail.size() ) ) {
            return;
        }
        const std::string id = s.detail[static_cast<size_t>( line )].icon;
        if( id.empty() ) {
            return;
        }
        draw_icon_graphic( icon_for_itype( itype_id( id ), item_name( itype_id( id ), 1 ) ),
                           icmn, icmx );
        if( rect_hovered( icmn, icmx ) ) {
            s.hover_icon = id;
        }
    }, kTextL4, s.focus == 2 ? s.detail_sel : -1 );

    // Batch bar.  Mouse buttons are own-probed rects so they work even if ImGui
    // item hit testing is unavailable in the shell window.
    const float by = p.y + p.h - batch_h;
    dl->AddRectFilled( ImVec2( p.x, by ), ImVec2( p.x + p.w, p.y + p.h ), IM_COL32( 34, 33, 31, 255 ) );
    dl->AddLine( ImVec2( p.x, by ), ImVec2( p.x + p.w, by ), kLineStrong, 1.0f );
    const float ty = by + batch_h * 0.35f;
    text( dl, ImVec2( p.x + 8.0f, ty ), ui_txt( "Batch" ), kTextL4, 0.9f );
    const float label_w = text_w( ui_txt( "Batch" ), S * 0.9f );
    float bx = p.x + 8.0f + label_w + 8.0f;

    // - / value / +
    const char *minus = "-";
    const char *plus = "+";
    const float btn_w = S * 1.6f;
    const ImVec2 m1( bx, ty - S * 0.1f );
    const ImVec2 m2( bx + btn_w, ty + S * 1.2f );
    dl->AddRectFilled( m1, m2, rect_hovered( m1, m2 ) ? kHoverBg : IM_COL32( 50, 49, 47, 255 ) );
    text( dl, ImVec2( bx + S * 0.55f, ty ), minus, kTextL1, 0.95f );
    if( rect_clicked( m1, m2 ) && !popup_open() ) {
        s.batch = std::max( 1, s.batch - 1 );
        s.detail_sig.clear();
        s.item_sig.clear();
    }
    bx += btn_w + 4.0f;
    ImGui::SetCursorScreenPos( ImVec2( bx, ty - 2.0f ) );
    ImGui::PushID( "craft_batch" );
    ImGui::SetNextItemWidth( S * 3.2f );
    char bbuf[8];
    std::snprintf( bbuf, sizeof( bbuf ), "%d", s.batch );
    if( ImGui::InputText( "##batch", bbuf, sizeof( bbuf ),
                          ImGuiInputTextFlags_CharsDecimal ) ) {
        const int v = std::max( 1, std::min( 999, std::atoi( bbuf ) ) );
        if( v != s.batch ) {
            s.batch = v;
            s.detail_sig.clear();
            s.item_sig.clear();
        }
    }
    ImGui::PopID();
    bx += S * 3.2f + 4.0f;
    const ImVec2 p1( bx, ty - S * 0.1f );
    const ImVec2 p2( bx + btn_w, ty + S * 1.2f );
    dl->AddRectFilled( p1, p2, rect_hovered( p1, p2 ) ? kHoverBg : IM_COL32( 50, 49, 47, 255 ) );
    text( dl, ImVec2( bx + S * 0.55f, ty ), plus, kTextL1, 0.95f );
    if( rect_clicked( p1, p2 ) && !popup_open() ) {
        s.batch = std::min( 999, s.batch + 1 );
        s.detail_sig.clear();
        s.item_sig.clear();
    }
    bx += btn_w + S * 0.8f;
    const ImVec2 mp1( bx, ty - S * 0.1f );
    const ImVec2 mp2( bx + S * 4.6f, ty + S * 1.2f );
    dl->AddRectFilled( mp1, mp2, rect_hovered( mp1, mp2 ) ? kHoverBg : IM_COL32( 50, 49, 47, 255 ) );
    text( dl, ImVec2( bx + 6.0f, ty ), ui_txt( "Max" ), kTextL4, 0.9f );
    if( rect_clicked( mp1, mp2 ) && !popup_open() ) {
        const inventory &inv = u.crafting_inventory();
        const auto filter = sel->get_component_filter( recipe_filter_flags::none );
        int lo = 1;
        int hi = 1;
        for( int b = 1; b <= 200; ++b ) {
            if( sel->deduped_requirements().can_make_with_inventory(
                    inv, filter, b, craft_flags::start_only ) ) {
                hi = b;
            } else {
                break;
            }
        }
        s.batch = std::max( lo, hi );
        s.detail_sig.clear();
        s.item_sig.clear();
    }
    bx += S * 4.6f + S * 0.8f;
    const float craft_w = std::min( S * 8.0f, p.x + p.w - 8.0f - bx );
    const ImVec2 cp1( bx, ty - S * 0.15f );
    const ImVec2 cp2( bx + craft_w, ty + S * 1.25f );
    dl->AddRectFilled( cp1, cp2, IM_COL32( 60, 96, 66, 255 ) );
    dl->AddRect( cp1, cp2, nc_u32( c_light_green ), 2.0f, 0, 1.0f );
    const std::string cta = ui_txt( "CRAFT" );
    text( dl, ImVec2( bx + ( craft_w - text_w( cta.c_str(), S * 0.95f ) ) * 0.5f, ty ), cta,
          IM_COL32( 235, 245, 235, 255 ), 0.95f );
    if( rect_clicked( cp1, cp2 ) && !popup_open() && !sel->is_nested() ) {
        mark_read_row( sel );
        s.pending_recipe = sel->ident().str();
        s.pending_batch = s.batch;
        s.pending_crafter = active_crafter().getID().get_value();
        s.pending_craft = true;
    }
}

void draw_item_pane( Character &u, const pane &p )
{
    craft_state &s = cs();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    pane_frame( dl, p, ui_txt( "Result item" ), s.focus == 3 );
    const recipe *sel = ( s.list_sel >= 0 && s.list_sel < static_cast<int>( s.rows.size() ) ) ?
                        s.rows[static_cast<size_t>( s.list_sel )].rec : nullptr;
    if( sel == nullptr || sel->result().is_null() ) {
        return;
    }
    const std::string sig = sel->ident().str() + "#" + std::to_string( s.batch );
    if( s.item_sig != sig ) {
        s.item_sig = sig;
        s.item_lines = build_item_lines( u, sel, s.batch );
        s.item_scroll = 0;
    }
    const float top = p.y + S * 1.35f;
    const float link_h = S * 1.5f;
    const std::string used = string_format( ui_txt( "Used in %d recipes" ),
                                            static_cast<int>( u.get_group_available_recipes()
                                                    .of_component( sel->result() ).size() ) );
    text( dl, ImVec2( p.x + 6.0f, top + S * 0.2f ), used, kAccent, 0.9f );
    if( rect_clicked( ImVec2( p.x + 6.0f, top ), ImVec2( p.x + p.w - 6.0f, top + link_h ) ) &&
        !popup_open() ) {
        push_chain_view( 2, sel->result().str(), used );
    }
    // The item details always show the full list; a scrollbar covers the rare
    // long entry, so there is no fold button.
    pane body{ p.x, top + link_h, p.w, p.h - ( top - p.y ) - link_h };
    int item_visible = 1;
    draw_scrollable_lines( dl, body, s.item_lines, s.item_scroll, item_visible, S * 1.25f, 0.9f,
    nullptr );
    ( void )u;
}

// Crafter selection modal, mirroring vanilla choose_crafter(): the header only
// gains the "can craft"/"missing" columns when a usable recipe is selected,
// sleeping characters are listed but cannot be chosen, and the current crafter
// is pre-selected.  Layout is measured from the real text so headers and cells
// line up instead of being laid over each other.
void draw_crafter_menu( Character &u )
{
    craft_state &s = cs();
    if( !s.crafter_open ) {
        return;
    }
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    const std::vector<Character *> group = u.get_crafting_group();
    const recipe *rec = ( s.list_sel >= 0 && s.list_sel < static_cast<int>( s.rows.size() ) ) ?
                        s.rows[static_cast<size_t>( s.list_sel )].rec : nullptr;
    const bool rec_valid = rec != nullptr && !rec->is_nested();
    const float row_h = S * 1.9f;
    const float pad = 14.0f;
    const float col_gap = S * 1.1f;
    const float small = 0.9f;
    const float head_small = 0.8f;

    // Collect the per-row strings first: panel width follows the longest cell.
    struct row_info {
        Character *chara = nullptr;
        std::string name;
        std::string can;
        bool can_yes = false;
        std::string missing;
        std::string status;
        bool asleep = false;
    };
    std::vector<row_info> infos;
    infos.reserve( group.size() );
    float miss_w = rec_valid ? text_w( _( "Missing" ), S * head_small ) : 0.0f;
    float status_w = text_w( _( "Status" ), S * head_small );
    for( Character *chara : group ) {
        row_info ri;
        ri.chara = chara;
        ri.name = ( chara == s.crafter ? "● " : "  " ) + chara->name_and_maybe_activity();
        ri.asleep = chara->in_sleep_state();
        ri.status = ri.asleep ? _( "asleep" ) : _( "awake" );
        status_w = std::max( status_w, text_w( ri.status.c_str(), S * small ) );
        if( rec_valid ) {
            const avail_info a = availability_of( *chara, rec, 1 );
            std::vector<std::string> reasons;
            if( !a.items_ok ) {
                reasons.push_back( _( "stuff" ) );
            }
            if( !a.primary_ok ) {
                reasons.push_back( _( "skill" ) );
            }
            if( !a.profs ) {
                reasons.push_back( _( "proficiency" ) );
            }
            if( chara->lighting_craft_speed_multiplier( *rec ) <= 0.0f ) {
                // The catalog stores "light" as a plural entry, so a plain lookup
                // falls back to the English word; the shell context has its own.
                reasons.push_back( ui_txt( "light" ) );
            }
            if( !a.npc_ok ) {
                reasons.push_back( _( "is NPC" ) );
            }
            ri.missing.clear();
            for( const std::string &r : reasons ) {
                if( !ri.missing.empty() ) {
                    ri.missing += ", ";
                }
                ri.missing += r;
            }
            ri.can_yes = reasons.empty();
            ri.can = ri.can_yes ? _( "yes" ) : _( "no" );
            miss_w = std::max( miss_w, text_w( ri.missing.c_str(), S * small ) );
        }
        infos.push_back( ri );
    }
    const std::string head_can = rec_valid
                                 ? ( rec->is_practice() ? _( "Can practice" ) : _( "Can craft" ) )
                                 : std::string();
    float name_w = text_w( _( "Crafter" ), S * head_small );
    for( const row_info &ri : infos ) {
        name_w = std::max( name_w, text_w( ri.name.c_str(), S * small ) );
    }
    const float can_w = rec_valid ? std::max( { text_w( head_can.c_str(), S * head_small ),
                          text_w( _( "yes" ), S * small ) } ) : 0.0f;
    const float max_w = s.page_w * 0.9f;
    miss_w = std::min( miss_w, S * 16.0f );
    float w = pad * 2.0f + name_w + ( rec_valid ? ( col_gap + can_w + col_gap + miss_w ) : 0.0f ) +
              col_gap + status_w;
    w = std::min( w, max_w );
    const float h = S * 5.4f + row_h * static_cast<float>( std::max<size_t>( 1, infos.size() ) );
    const float x = s.page_x + ( s.page_w - w ) * 0.5f;
    const float y = s.page_y + std::max( 12.0f, ( s.page_h - h ) * 0.35f );
    dl->AddRectFilled( ImVec2( s.page_x, s.page_y ), ImVec2( s.page_x + s.page_w,
                       s.page_y + s.page_h ), IM_COL32( 0, 0, 0, 150 ) );
    dl->AddRectFilled( ImVec2( x, y ), ImVec2( x + w, y + h ), IM_COL32( 30, 29, 27, 252 ), 4.0f );
    dl->AddRect( ImVec2( x, y ), ImVec2( x + w, y + h ), kLineStrong, 4.0f, 0, 1.0f );
    text( dl, ImVec2( x + pad, y + S * 0.35f ), _( "Choose the crafter" ), kTextL1, 1.0f );
    dl->AddLine( ImVec2( x + pad - 4.0f, y + S * 1.75f ),
                 ImVec2( x + w - pad + 4.0f, y + S * 1.75f ), kLineWeak, 1.0f );

    const float c1 = x + pad;
    const float c2 = c1 + name_w + col_gap;
    const float c3 = c2 + can_w + col_gap;
    const float c4 = rec_valid ? c3 + miss_w + col_gap : c2;
    float hy = y + S * 1.95f;
    text( dl, ImVec2( c1, hy ), _( "Crafter" ), kTextDim, head_small );
    if( rec_valid ) {
        text( dl, ImVec2( c2, hy ), head_can, kTextDim, head_small );
        text( dl, ImVec2( c3, hy ), _( "Missing" ), kTextDim, head_small );
    }
    text( dl, ImVec2( c4, hy ), _( "Status" ), kTextDim, head_small );
    dl->AddLine( ImVec2( x + pad - 4.0f, y + S * 3.1f ),
                 ImVec2( x + w - pad + 4.0f, y + S * 3.1f ), kLineWeak, 1.0f );

    // Keyboard selection must land on the current crafter and skip the
    // disabled (asleep) entries, like vanilla's uimenu.
    const int n = static_cast<int>( infos.size() );
    auto selectable = [&]( int i ) {
        return i >= 0 && i < n && !infos[static_cast<size_t>( i )].asleep;
    };
    if( !selectable( s.crafter_sel ) ) {
        s.crafter_sel = 0;
        while( s.crafter_sel < n && !selectable( s.crafter_sel ) ) {
            ++s.crafter_sel;
        }
        if( s.crafter_sel >= n ) {
            s.crafter_sel = -1;
        }
    }
    float ry = y + S * 3.35f;
    for( int i = 0; i < n; ++i ) {
        const row_info &ri = infos[static_cast<size_t>( i )];
        const bool sel = i == s.crafter_sel;
        const ImVec2 rmn( x + 6.0f, ry );
        const ImVec2 rmx( x + w - 6.0f, ry + row_h );
        if( !ri.asleep && rect_hovered( rmn, rmx ) ) {
            dl->AddRectFilled( rmn, rmx, kHoverBg );
        } else if( sel ) {
            dl->AddRectFilled( rmn, rmx, kSelBg );
        }
        if( sel ) {
            dl->AddRectFilled( ImVec2( x + 2.0f, ry ), ImVec2( x + 5.0f, ry + row_h ), kAccent );
        }
        const bool current = ri.chara == s.crafter;
        const ImU32 name_c = ri.asleep ? kTextDim : ( current ? kTextL1 : kTextL3 );
        text( dl, ImVec2( c1, ry + row_h * 0.22f ), ri.name, name_c, small );
        if( rec_valid ) {
            text( dl, ImVec2( c2, ry + row_h * 0.22f ), ri.can,
                  ri.can_yes ? nc_u32( c_green ) : nc_u32( c_red ), small );
            const float avail_w = std::max( 0.0f, ( c4 - col_gap ) - c3 );
            dl->PushClipRect( ImVec2( c3, ry ), ImVec2( c3 + avail_w, ry + row_h ), true );
            text( dl, ImVec2( c3, ry + row_h * 0.22f ), ri.missing, nc_u32( c_red ), small );
            dl->PopClipRect();
        }
        text( dl, ImVec2( c4, ry + row_h * 0.22f ), ri.status,
              ri.asleep ? nc_u32( c_red ) : nc_u32( c_green ), small );
        if( !ri.asleep && rect_clicked( rmn, rmx ) && !popup_open() ) {
            s.crafter = ri.chara;
            s.crafter_open = false;
            s.avail_dirty = true;
            s.dirty = true;
            return;
        }
        ry += row_h;
    }
    text( dl, ImVec2( x + pad, y + h - S * 1.5f ),
          ui_txt( "Up/Down select   Enter choose   Esc cancel" ), kTextDim, 0.8f );
}

void draw_footer( const pane &p )
{
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    dl->AddLine( ImVec2( p.x, p.y ), ImVec2( p.x + p.w, p.y ), kLineStrong, 1.0f );
    text( dl, ImVec2( p.x, p.y + 4.0f ),
          ui_txt( "Up/Down move   Left/Right switch column   Enter craft / expand   / search   C crafter   V read all   Right-click favorite or hide   Esc back / close" ),
          kTextL5, 0.85f );
    ( void )S;
}

} // namespace

// ------------------------------------------------------------- public API --
void craft_begin_if_needed()
{
    craft_state &s = cs();
    if( s.started ) {
        return;
    }
    s.started = true;
    s.focus = 1;
    s.special = -1;
    s.cat = "CC_FOOD";
    s.sub = "CSC_ALL";
    s.list_sel = 0;
    s.batch = 1;
    s.crafter = &get_avatar();
    s.dirty = true;
}

void draw_craft_page()
{
    craft_begin_if_needed();
    craft_state &s = cs();
    s.hover_tip.clear();
    s.hover_icon.clear();
    g_block_clicks = s.crafter_open;
    Character &u = active_crafter();

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float S = ImGui::GetFontSize();
    const float pad = 8.0f;
    const float gap = 8.0f;
    const float content_w = std::max( 480.0f, avail.x );
    const float content_h = std::max( 300.0f, avail.y );
    s.page_x = origin.x;
    s.page_y = origin.y;
    s.page_w = content_w;
    s.page_h = content_h;

    const std::string sig = state_signature( u );
    if( s.dirty || sig != s.sig ) {
        s.sig = sig;
        rebuild( u );
    }

    const float footer_h = S * 1.3f + 6.0f;
    const float top = origin.y + pad;
    const float body_h = content_h - footer_h - pad * 2.0f;
    const float inner_w = content_w - pad * 2.0f;

    // Column budgets: adaptive S-relative defaults; once the player drags a
    // separator the per-save ratios win. Detail defaults to ~20S; the item pane
    // keeps the remainder.
    const float gap_mid = gap * 0.5f;
    const float rail_min = 110.0f, rail_max = 280.0f;
    const float list_min = 240.0f, list_max = 560.0f;
    const float detail_min = 360.0f, detail_max = 720.0f;
    const float item_min = 320.0f;
    float rail_w = std::max( 130.0f, std::min( 180.0f, 5.8f * S ) );
    float list_w = std::max( 300.0f, std::min( 400.0f, 13.0f * S ) );
    float detail_w = std::max( 440.0f, std::min( 560.0f, 20.0f * S ) );
    if( s.rail_pct > 0.0f && s.list_pct > 0.0f && s.detail_pct > 0.0f ) {
        rail_w = std::max( rail_min, std::min( rail_max, inner_w * s.rail_pct ) );
        list_w = std::max( list_min, std::min( list_max, inner_w * s.list_pct ) );
        detail_w = std::max( detail_min, std::min( detail_max, inner_w * s.detail_pct ) );
    }
    float over = rail_w + list_w + detail_w + gap * 3.0f + item_min - inner_w;
    if( over > 0.0f ) {
        // Narrow window: give the item pane its floor and take it out of the
        // detail column first, then the list, then the rail.
        const auto shrink = [&]( float &w, float lo ) {
            const float take = std::min( over, w - lo );
            w -= take;
            over -= take;
        };
        shrink( detail_w, detail_min );
        shrink( list_w, list_min );
        shrink( rail_w, rail_min );
    }
    float item_w = std::max( item_min, inner_w - rail_w - list_w - detail_w - gap * 3.0f );

    float x0 = origin.x + pad;
    float x1 = x0 + rail_w + gap;
    float x2 = x1 + list_w + gap;
    float x3 = x2 + detail_w + gap;

    // Draggable separators between the four panes. Manual hit testing, like the
    // rest of the page, because the shell draws with the window draw list.
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool pop = popup_open();
    const auto in_split = [&]( float bx ) {
        return std::fabs( mouse.x - bx ) <= 6.0f && mouse.y >= top && mouse.y <= top + body_h;
    };
    if( s.split_drag < 0 && pop == false &&
        ImGui::IsMouseClicked( ImGuiMouseButton_Left ) ) {
        if( in_split( x1 - gap_mid ) ) {
            s.split_drag = 0;
            s.split_mouse = mouse.x;
            s.split_a = rail_w;
            s.split_b = list_w;
        } else if( in_split( x2 - gap_mid ) ) {
            s.split_drag = 1;
            s.split_mouse = mouse.x;
            s.split_a = list_w;
            s.split_b = detail_w;
        } else if( in_split( x3 - gap_mid ) ) {
            s.split_drag = 2;
            s.split_mouse = mouse.x;
            s.split_a = detail_w;
            s.split_b = item_w;
        }
    }
    if( s.split_drag >= 0 ) {
        ImGui::SetMouseCursor( ImGuiMouseCursor_ResizeEW );
        const float dx = mouse.x - s.split_mouse;
        if( s.split_drag == 0 ) {
            rail_w = std::max( rail_min, std::min( rail_max, s.split_a + dx ) );
            list_w = s.split_a + s.split_b - rail_w;
            if( list_w < list_min ) {
                list_w = list_min;
                rail_w = s.split_a + s.split_b - list_w;
            }
        } else if( s.split_drag == 1 ) {
            list_w = std::max( list_min, std::min( list_max, s.split_a + dx ) );
            detail_w = s.split_a + s.split_b - list_w;
            if( detail_w < detail_min ) {
                detail_w = detail_min;
                list_w = s.split_a + s.split_b - detail_w;
            }
        } else {
            const float room = inner_w - rail_w - list_w - gap * 3.0f - item_min;
            detail_w = std::max( detail_min, std::min( room, s.split_a + dx ) );
            item_w = std::max( item_min, inner_w - rail_w - list_w - detail_w - gap * 3.0f );
        }
        if( ImGui::IsMouseReleased( ImGuiMouseButton_Left ) ) {
            s.split_drag = -1;
            store_craft_widths( rail_w, list_w, detail_w, inner_w );
        }
    }
    x1 = x0 + rail_w + gap;
    x2 = x1 + list_w + gap;
    x3 = x2 + detail_w + gap;

    {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const auto draw_split = [&]( float bx, int idx ) {
            const bool hot = s.split_drag == idx || ( s.split_drag < 0 && in_split( bx ) );
            if( hot ) {
                ImGui::SetMouseCursor( ImGuiMouseCursor_ResizeEW );
            }
            dl->AddLine( ImVec2( bx, top ), ImVec2( bx, top + body_h ),
                         hot ? kTextL5 : kLineWeak, hot ? 2.0f : 1.0f );
        };
        draw_split( x1 - gap_mid, 0 );
        draw_split( x2 - gap_mid, 1 );
        draw_split( x3 - gap_mid, 2 );
    }

    draw_rail( u, pane{ x0, top, rail_w, body_h } );
    draw_list( u, pane{ x1, top, list_w, body_h } );
    draw_detail( u, pane{ x2, top, detail_w, body_h } );
    draw_item_pane( u, pane{ x3, top, std::min( item_w, origin.x + content_w - pad - x3 ), body_h } );

    const float footer_y = origin.y + content_h - footer_h;
    draw_footer( pane{ origin.x + pad, footer_y, content_w - pad * 2.0f, footer_h } );

    // Hover surfaces are painted last so no pane drawn later can cover them
    // (the first tooltip attempt drew inline and was hidden by later rows).
    if( !s.crafter_open ) {
        if( !s.hover_icon.empty() ) {
            const item_icon_info ic = icon_for_itype( itype_id( s.hover_icon ),
                                      item_name( itype_id( s.hover_icon ), 1 ) );
            draw_icon_tip( ic, ImGui::GetIO().MousePos, s.page_x, s.page_y, s.page_w, s.page_h );
        } else if( !s.hover_tip.empty() ) {
            draw_tip( s.hover_tip, s.page_x, s.page_y, s.page_w, s.page_h );
        }
    }
    // The modal is topmost; it also needs clicks, so the block flag goes off
    // for its own row hit testing.
    g_block_clicks = false;
    draw_crafter_menu( u );

    // Swallow the remainder so clicks never fall through to the map.
    ImGui::SetCursorScreenPos( ImVec2( origin.x + content_w, origin.y + content_h ) );
    ImGui::Dummy( ImVec2( 0.0f, 0.0f ) );
}

char_input craft_input( const std::string &action )
{
    craft_state &s = cs();
    if( s.pending_craft ) {
        s.pending_craft = false;
        return char_input::close_shell;
    }
    if( s.crafter_open ) {
        const std::vector<Character *> group = active_crafter().get_crafting_group();
        const int n = static_cast<int>( group.size() );
        const auto skip = [&]( int from, int dir ) {
            int i = from + dir;
            while( i >= 0 && i < n && group[static_cast<size_t>( i )]->in_sleep_state() ) {
                i += dir;
            }
            return ( i >= 0 && i < n ) ? i : from;
        };
        if( action == "UP" && n > 0 ) {
            s.crafter_sel = skip( s.crafter_sel, -1 );
        } else if( action == "DOWN" && n > 0 ) {
            s.crafter_sel = skip( s.crafter_sel, 1 );
        } else if( action == "CONFIRM" && n > 0 ) {
            choose_crafter_at( s.crafter_sel );
        } else if( action == "QUIT" || action == "UI_SHELL_CRAFT_CRAFTER" ) {
            s.crafter_open = false;
        }
        return char_input::none;
    }
    if( ImGui::GetIO().WantTextInput ) {
        return char_input::none;
    }
    if( action == "UI_SHELL_CRAFT_MARK_READ" ) {
        mark_all_recipes_read( active_crafter() );
        return char_input::none;
    }
    if( action == "UI_SHELL_CRAFT_CRAFTER" ) {
        open_crafter_menu();
        return char_input::none;
    }
    const bool up = action == "UP";
    const bool down = action == "DOWN";
    const bool left = action == "LEFT" || action == "UI_SHELL_FOCUS_LEFT";
    const bool right = action == "RIGHT" || action == "UI_SHELL_FOCUS_RIGHT";
    const int total = static_cast<int>( s.rows.size() );
    const int rail_total = static_cast<int>( s.rail.size() );

    if( action == "UI_SHELL_FOCUS_FILTER" ) {
        s.filter_focus = true;
        s.focus = 1;
        return char_input::none;
    }
    if( action == "QUIT" ) {
        if( !s.chain.empty() ) {
            pop_chain_view();
            return char_input::none;
        }
        return char_input::close_shell;
    }
    if( left || right ) {
        s.focus = ( s.focus + ( right ? 1 : 3 ) ) % 4;
        if( s.focus == 2 ) {
            if( s.detail_sel < 0 || s.detail_sel >= static_cast<int>( s.detail.size() ) ) {
                const int first = scan_detail_sel( s.detail, 0, 1 );
                s.detail_sel = first < 0 ? 0 : first;
            }
            const int visible = std::max( 1, s.detail_visible );
            if( s.detail_sel < s.detail_scroll ) {
                s.detail_scroll = s.detail_sel;
            } else if( s.detail_sel >= s.detail_scroll + visible ) {
                s.detail_scroll = s.detail_sel - visible + 1;
            }
        }
        return char_input::none;
    }
    if( up || down ) {
        const int dir = up ? -1 : 1;
        if( s.focus == 0 ) {
            s.rail_sel = std::max( 0, std::min( rail_total - 1, s.rail_sel + dir ) );
        } else if( s.focus == 1 ) {
            s.list_sel = std::max( 0, std::min( total - 1, s.list_sel + dir ) );
            if( s.list_sel >= 0 && s.list_sel < total ) {
                const list_entry &e = s.rows[static_cast<size_t>( s.list_sel )];
                if( !e.nested ) {
                    mark_read_row( e.rec );
                    s.detail_sig.clear();
                    s.item_sig.clear();
                }
            }
        } else if( s.focus == 2 ) {
            const int dir = up ? -1 : 1;
            const int next = scan_detail_sel( s.detail, s.detail_sel + dir, dir );
            if( next >= 0 ) {
                s.detail_sel = next;
            }
            const int visible = std::max( 1, s.detail_visible );
            if( s.detail_sel < s.detail_scroll ) {
                s.detail_scroll = s.detail_sel;
            } else if( s.detail_sel >= s.detail_scroll + visible ) {
                s.detail_scroll = s.detail_sel - visible + 1;
            }
        } else {
            s.item_scroll = std::max( 0, s.item_scroll + dir );
        }
        return char_input::none;
    }
    if( action == "PAGE_UP" || action == "PAGE_DOWN" ) {
        const int dir = action == "PAGE_UP" ? -1 : 1;
        if( s.focus == 1 && total > 0 ) {
            const int page = std::max( 1, s.list_visible - 1 );
            s.list_sel = std::max( 0, std::min( total - 1, s.list_sel + dir * page ) );
            const list_entry &e = s.rows[static_cast<size_t>( s.list_sel )];
            if( !e.nested ) {
                mark_read_row( e.rec );
            }
            s.detail_sig.clear();
            s.item_sig.clear();
        } else if( s.focus == 2 ) {
            s.detail_scroll = std::max( 0, s.detail_scroll + dir * 8 );
        } else if( s.focus == 3 ) {
            s.item_scroll = std::max( 0, s.item_scroll + dir * 8 );
        } else if( s.focus == 0 && rail_total > 0 ) {
            s.rail_sel = std::max( 0, std::min( rail_total - 1, s.rail_sel + dir * 6 ) );
        }
        return char_input::none;
    }
    if( action == "HOME" || action == "END" ) {
        if( s.focus == 1 && total > 0 ) {
            s.list_sel = action == "HOME" ? 0 : total - 1;
        }
        return char_input::none;
    }
    if( action == "CONFIRM" ) {
        if( s.focus == 0 ) {
            if( s.rail_sel >= 0 && s.rail_sel < rail_total ) {
                const rail_entry &e = s.rail[static_cast<size_t>( s.rail_sel )];
                if( rail_is_special( e.kind ) ) {
                    s.special = e.kind;
                    s.cat.clear();
                    s.sub.clear();
                } else if( e.kind == 3 ) {
                    s.special = -1;
                    s.cat = e.cat;
                    s.sub = "CSC_ALL";
                } else {
                    s.special = -1;
                    s.cat = e.cat;
                    s.sub = e.sub;
                }
                s.chain.clear();
                s.list_sel = 0;
                s.list_scroll = 0;
                s.dirty = true;
                s.focus = 1;
            }
            return char_input::none;
        }
        if( s.focus == 1 && s.list_sel >= 0 && s.list_sel < total ) {
            const list_entry &e = s.rows[static_cast<size_t>( s.list_sel )];
            if( e.nested ) {
                const std::string key = e.rec->ident().str();
                if( s.open_groups.count( key ) ) {
                    s.open_groups.erase( key );
                } else {
                    s.open_groups.insert( key );
                }
                s.dirty = true;
                return char_input::none;
            }
            // Practice recipes have no result item on purpose; they still
            // start a craft (the practice activity), so only nested rows are
            // excluded here.
            if( !e.nested ) {
                mark_read_row( e.rec );
                s.pending_recipe = e.rec->ident().str();
                s.pending_batch = s.batch;
                s.pending_crafter = active_crafter().getID().get_value();
                s.pending_craft = true;
            }
        }
        if( s.focus == 2 ) {
            activate_detail_line( s.detail_sel );
        }
        return char_input::none;
    }
    return char_input::none;
}

bool craft_has_pending()
{
    return cs().pending_craft;
}

void craft_on_open()
{
    craft_begin_if_needed();
    craft_state &s = cs();
    // A previously chosen NPC may have left the group while the page was
    // closed; fall back to the avatar instead of holding a stale pointer.
    const std::vector<Character *> group = get_avatar().get_crafting_group();
    if( s.crafter == nullptr ||
        std::find( group.begin(), group.end(), s.crafter ) == group.end() ) {
        s.crafter = &get_avatar();
    }
    // Availability depends on the inventory, which changes while the page is
    // closed (the craft activity consumes components).  Keep the selection,
    // search text and batch, but rebuild the derived data on every open.
    s.avail_dirty = true;
    s.dirty = true;
    s.icons.clear();
    load_craft_widths();
}

void craft_widths_reset()
{
    uistate.craft_shell_rail_pct = 0;
    uistate.craft_shell_list_pct = 0;
    uistate.craft_shell_detail_pct = 0;
    craft_state &s = cs();
    s.rail_pct = s.list_pct = s.detail_pct = 0.0f;
    s.split_drag = -1;
}

bool craft_take_pending( std::string &recipe, int &batch, int &crafter_id )
{
    craft_state &s = cs();
    if( s.pending_recipe.empty() ) {
        return false;
    }
    recipe = s.pending_recipe;
    batch = s.pending_batch;
    crafter_id = s.pending_crafter > 0 ? s.pending_crafter : get_avatar().getID().get_value();
    s.pending_recipe.clear();
    s.pending_crafter = -1;
    return true;
}

} // namespace ui_shell

#endif // TILES
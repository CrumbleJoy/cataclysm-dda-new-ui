// Modern character page (the "@" screen) for the ImGui shell.
//
// Design: docs/25-人物页-设计规格.md.  This file owns every pixel of the page
// body; the window chrome (title bar, tabs, gear, close button) belongs to
// shell_panel in ui_shell_inv.cpp and is shared with the inventory page.
//
// Rules that the layout depends on (see docs/24 §6):
//  * semantic encodings never rely on ImGuiCol_* (players can swap the palette);
//  * zero-value states must stay visible (empty bar, empty sub-value column);
//  * derived values are computed from their source, never copied as constants.

#if defined( TILES )

#include "ui_shell.h"

#include "ui_shell_markup.h"
#include "ui_hub.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "addiction.h"
#include "avatar.h"
#include "avatar_action.h"
#include "bionics.h"
#include "bodypart.h"
#include "calendar.h"
#include "game.h"
#include "game_constants.h"
#include "game_inventory.h"
#include "character.h"
#include "character_attire.h"
#include "character_martial_arts.h"
#include "character_modifier.h"
#include "bodygraph.h"
#include "damage.h"
#include "debug.h"
#include "subbodypart.h"
#include "color.h"
#include "display.h"
#include "effect.h"
#include "flag.h"
#include "item.h"
#include "item_location.h"
#include "localized_comparator.h"
#include "magic_enchantment.h"
#include "messages.h"
#include "morale.h"
#include "itype.h"
#include "weather.h"
#include "enum_conversions.h"
#include "imgui/imgui.h"
#include "mutation.h"
#include "options.h"
#include "output.h"
#include "proficiency.h"
#include "skill.h"
#include "string_formatter.h"
#include "translations.h"
#include "uistate.h"
#include "units.h"
#include "units_utility.h"

namespace ui_shell
{
namespace
{

const char *ui_txt( const char *msgid )
{
    return pgettext( "ui_shell", msgid );
}

// ---------------------------------------------------------------- palette --
// Semantic layers are hard-coded: bars, ticks, structure lines and the focus
// ring must survive any player-selected ImGui style.
// Wound effects and traits the page has to read are file-static ids, exactly as
// the vanilla screens declare them (medical_ui.cpp / character_morale.cpp).
static const efftype_id effect_bleed( "bleed" );
static const efftype_id effect_bite( "bite" );
static const efftype_id effect_infected( "infected" );
static const trait_id trait_CENOBITE( "CENOBITE" );
static const trait_id trait_TROGLO( "TROGLO" );
static const trait_id trait_TROGLO2( "TROGLO2" );
static const trait_id trait_TROGLO3( "TROGLO3" );
constexpr ImU32 kBarFill   = IM_COL32( 200, 198, 192, 255 );
constexpr ImU32 kBarEmpty  = IM_COL32( 26, 24, 22, 255 );
constexpr ImU32 kTick      = IM_COL32( 200, 198, 192, 51 );   // 20 %
constexpr ImU32 kBaseline  = IM_COL32( 200, 198, 192, 77 );   // 30 %
constexpr ImU32 kCap       = IM_COL32( 200, 198, 192, 51 );   // 20 %
constexpr ImU32 kLineStrong = IM_COL32( 120, 118, 114, 41 );  // 16 %
constexpr ImU32 kLineWeak   = IM_COL32( 120, 118, 114, 20 );  //  8 %
constexpr ImU32 kLineAlert  = IM_COL32( 200, 190, 170, 56 );  // 22 %
constexpr ImU32 kSelBg     = IM_COL32( 74, 78, 76, 255 );
constexpr ImU32 kHoverBg   = IM_COL32( 58, 58, 62, 255 );
constexpr ImU32 kFocusIn   = IM_COL32( 255, 255, 255, 255 );
constexpr ImU32 kFocusOut  = IM_COL32( 0, 0, 0, 153 );
constexpr ImU32 kTextL1    = IM_COL32( 255, 255, 255, 255 );
constexpr ImU32 kTextL4    = IM_COL32( 230, 230, 230, 255 );
constexpr ImU32 kTextSecondary = IM_COL32( 205, 205, 205, 255 );
constexpr ImU32 kTextDisabled  = IM_COL32( 140, 140, 140, 255 );
constexpr ImU32 kAccent    = IM_COL32( 150, 210, 160, 255 );
// Row background = skill practice progress. Kept as a low-alpha overlay so it
// reads on the window fill, on hover, and on the selected row alike.
constexpr ImU32 kProgressIdle = IM_COL32( 200, 198, 192, 40 );
constexpr ImU32 kProgressHot  = IM_COL32( 200, 198, 192, 52 );
constexpr ImU32 kProgressEdge = IM_COL32( 200, 198, 192, 104 );

// Game colours (nc_color) are palette indices, not fixed RGB. Rows that carry a
// game-assigned colour (traits) convert through the same operator ImVec4 the rest
// of cataimgui uses, so a swapped palette still means the same thing.
ImU32 nc_to_u32( nc_color c )
{
    const ImVec4 v = c;
    return ImGui::ColorConvertFloat4ToU32( v );
}

std::string ui_tag( const std::string &text, const char *name )
{
    return "<color_" + std::string( name ) + ">" + text + "</color>";
}

// ------------------------------------------------------------------ sizes --
// Text-relative values follow the font; the "physical" ones (bar heights,
// hairline widths) stay constant so a 1px line never rounds away.
enum focus_area : int {
    focus_vitals = 0,
    focus_body,
    focus_category,
    focus_list,
    focus_sub,        // drilling into the selected part sub-parts
};

enum bar_kind : int {
    bar_none = 0,
    bar_continuous,   // A: fills from the left edge
    bar_bidirectional,// B: fills from the baseline of its range
    bar_segments,     // C: one cell per native tier
};

struct part_row {
    bodypart_id id;
    std::string label;
    int hp = 0;
    int hp_max = 1;
    int enc = 0;
    int layer = 0;
    int warmth = 0;
    int tier = 3;                 // 1..3, T1 = worst
    // Wound state flags, the same six the vanilla medical page prints as
    // [ BROKEN ] / [ SPLINTED ] / [ BLEEDING ] / [ BITTEN ] / [ SEPTIC ] tags.
    int bleed = 0;                // bleed intensity, 0 = not bleeding
    bool bitten = false;
    bool infected = false;
    bool broken = false;
    bool splinted = false;
};

struct vitals_slot {
    std::string label;
    std::string short_label;      // 1-glyph form used when the window is narrow
    std::string value;
    std::string sub;
    int bar = bar_none;
    float ratio = 0.0f;           // 0..1 for A, 0..1 of the full range for B
    float baseline = 0.5f;        // only for B
    int segments = 0;             // only for C
    int filled = 0;               // only for C
    int tier = 3;
    ImU32 color = 0;              // 0 = layer colour; else the game's own colour
    bool present = true;
    bool text_value = false;      // value is a word, not a number: 1.0S + ellipsis
};

struct list_row {
    std::string name;
    std::string right;
    std::string tag;              // secondary trailing text, left of right (slot suffix)
    std::string desc;
    std::string group;            // group label drawn inline on the first row
    std::string detail_sub;       // extra subtitle text used by the detail pane only
    float progress = -1.0f;       // < 0: no fill; 0..1: row background fill ratio
    std::vector<std::pair<std::string, std::string>> kv;   // detail pane key/value block
    std::vector<std::string> extra;   // detail pane lines with their own markup, one per line
    ImU32 color = 0;              // 0: default row text colour; else game-assigned
    std::string id;               // trait / bionic / martial style id for row actions
    int inst = -1;                // bionic instance index; -1 otherwise
    ImU32 right_color = 0;        // 0: secondary; else the state colour
    std::vector<std::string> warnings;  // activation blockers, tooltip only
    bool placeholder = false;     // "no traits" style row: not real content
};

// The detail column shows the selected list entry, or the body dossier when the
// focus is on the body table (docs/25 §4.1). Archive rows describe themselves
// through a non-interactive tooltip: no pin state, no scrolling.
// overlay_target survives only as the array index for the anchor rectangles.
enum overlay_target : int {
    ov_none = 0,
    ov_list,
    ov_body,
    ov_vital,
    ov_identity,
    ov_morale,
    ov_profile,
};

// ------------------------------------------------- body status view ("G") ---
// ImGui reimplementation of the vanilla bodygraph screen (bodygraph.cpp:
// bodygraph_display). Same graph rows / part list / info fields as the original,
// plus mouse mapping: click a part in the list or in the graph, wheel to scroll,
// right-click to go back one graph. No native window is opened.
struct bg_row {
    bodypart_id bp;
    const sub_body_part_type *sbp = nullptr;
    const bodygraph_part *part = nullptr;
    bool present = false;
};

struct bodygraph_view {
    bool open = false;
    bodygraph_id id;
    std::vector<bodygraph_id> history;
    std::vector<bg_row> rows;
    int sel = 0;
    int top = 0;
    int info_top = 0;
    bodygraph_info info;
    std::vector<std::string> info_lines;   // markup strings; "--" is a rule
};

// Category order is fixed (docs/25 §3.2, docs/39 §1): the rail index is used by
// the row builders, the input handler and the "open page at ..." routing, so it
// lives here instead of as scattered literals.
enum char_category : int {
    cc_status = 0,
    cc_skill,
    cc_martial,
    cc_mutation,
    cc_trait,
    cc_bionic,
    cc_prof,
    cc_count,
};

struct char_state {
    bool started = false;
    int focus = focus_body;
    int body_row = 0;
    int sub_sel = -1;    // index into the selected part sub-parts, -1 = parent
    int vital = 0;
    int cat = 0;
    int list_row = 0;
    int last_lower = focus_body;  // where ↓ from the vitals band returns to
    int cat_sel[cc_count] = {};
    int list_scroll[cc_count] = {};   // first visible row per category
    // Per-category search.  Kept per category so switching tabs does not throw
    // away a filter the player just typed.  build_rows() applies it before the
    // list/detail/action code sees the rows, so every index stays consistent.
    std::string list_filter[cc_count];
    bool list_search_focus = false;   // focus the filter box on the next frame
    // Filled while drawing, consumed by the keyboard handler.
    int body_rows_drawn = 0;
    int list_rows_drawn = 0;
    int list_count = 0;
    int list_visible = 1;
    int vital_count = 0;              // slots actually drawn (grid cells used)
    bool vital_shown[16] = {};        // per slot index: does it have contents
    // Overlay (docs/25 §3.1). Shown content is rebuilt every frame from the
    // selection; only the identity of the selection and the scroll survive.
    int ov_target = ov_none;
    int ov_cat = -1;
    int ov_row = -1;
    int ov_scroll = 0;
    int ov_max_scroll = 0;
    int ov_visible = 1;
    float archive_scroll = 0.0f;      // archive column pixel offset
    // Hover probes, written by the draw passes and consumed by draw_tooltip().
    int hover_list = -1;
    int hover_body = -1;
    int hover_vital = -1;
    int hover_arch = -1;
    bool hover_identity = false;
    bool hover_morale = false;
    int hover_profile = -1;
    // Screen rect per overlay target, for placing the overlay next to its source.
    float anchor_x[7] = {};
    float anchor_y[7] = {};
    float anchor_w[7] = {};
    float anchor_h[7] = {};
    // Trait variant picker (SELECT_TRAIT_VARIANT, vanilla @ traits tab).
    bool variant_open = false;
    trait_id variant_trait;
    int variant_sel = 0;
    // Character customization (SWITCH_GENDER / CHANGE_PROFESSION_NAME).
    bool customize_open = false;
    int customize_mode = 0;       // 0 menu, 1 name input, 2 profession input
    int customize_sel = 0;
    bool customize_focus = false; // focus the input box on the next frame
    std::string customize_buf;
    // Stat upgrade (STATS_THROUGH_KILLS): page modal chooses the stat, the
    // native prompt itself runs after the shell closes.
    bool statup_open = false;
    int statup_sel = 0;
    // Page bounds so the overlay can clamp itself and flip sides.
    float page_x = 0.0f;
    float page_y = 0.0f;
    float page_w = 0.0f;
    float page_h = 0.0f;

    // Resizable columns (user request 2026-11-26). Percent of the page's inner
    // width; all four are filled together on the first drag. The body table
    // keeps its S-derived width and absorbs the remainder.
    float arch_pct = 0.0f;
    float cat_pct = 0.0f;
    float list_pct = 0.0f;
    float detail_pct = 0.0f;
    int split_drag = -1;   // 0 arch|cat, 1 cat|list, 2 list|detail, 3 detail|body
    float split_mouse = 0.0f;
    float split_a = 0.0f;
    float split_b = 0.0f;
    // "Use item" secondary menu. The chosen location is handed to the game
    // after the shell closes: use_item can open native menus and start
    // activities, which must not run inside the ImGui frame (docs/25 §5).
    bool use_open = false;
    int use_sel = 0;
    int use_scroll = 0;
    std::string use_filter;           // search text, matches name / id / pinyin
    bool use_search_focus = false;    // focus the search box on the next frame
    std::vector<int> use_shown;       // row indices that pass the filter
    bool pending_close = false;
    std::string pending_native;
    int pending_activate = -1;        // row whose state badge was clicked
    bodygraph_view bg;              // modal body status view (G)
};

char_state &st()
{
    static char_state s;
    return s;
}

// "Open the character page at ..." request set by the map actions p / [ / _
// before the shell is opened; consumed on the next draw (ui_hub route_action).
bool g_focus_pending = false;
int g_focus_cat = cc_status;
std::string g_focus_id;

void character_request_focus( int category, const std::string &row_id )
{
    g_focus_pending = true;
    g_focus_cat = category;
    g_focus_id = row_id;
}

// The use menu and the body status view are drawn with the window draw list, so
// they take no part in ImGui hit testing. Without this guard a click "through"
// them would land on a row, and wheel input would scroll the page behind.
bool page_input_blocked()
{
    return st().use_open || st().bg.open;
}

// ImGui items in the left panes stopped reporting hover/clicks while the panes
// kept drawing (user report 2026-11-25 06:28). The panes own their rects, so
// hover/click are also probed from the mouse position: usable regardless of the
// item hit test, and popups still take precedence over the page.
bool popup_open()
{
    return ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopupId );
}

bool rect_hovered( const ImVec2 &mn, const ImVec2 &mx )
{
    // clip=false: the probe must not depend on the window clip rect either.
    return !popup_open() && ImGui::IsMouseHoveringRect( mn, mx, false );
}

bool rect_clicked( const ImVec2 &mn, const ImVec2 &mx )
{
    return !popup_open() && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) &&
           ImGui::IsMouseHoveringRect( mn, mx, false );
}

// ------------------------------------------------------------- text utils --
float text_width( const char *s, float size )
{
    ImFont *font = ImGui::GetFont();
    if( font == nullptr || s == nullptr ) {
        return 0.0f;
    }
    return font->CalcTextSizeA( size, FLT_MAX, 0.0f, s ).x;
}

void text( ImDrawList *dl, const ImVec2 &p, const std::string &s, ImU32 col,
           float scale = 1.0f )
{
    if( s.empty() ) {
        return;
    }
    ImFont *font = ImGui::GetFont();
    if( font == nullptr ) {
        return;
    }
    dl->AddText( font, ImGui::GetFontSize() * scale, p, col, s.c_str() );
}

void text_right( ImDrawList *dl, float right, float y, const std::string &s,
                 ImU32 col, float scale = 1.0f )
{
    const float w = text_width( s.c_str(), ImGui::GetFontSize() * scale );
    text( dl, ImVec2( right - w, y ), s, col, scale );
}

// Clip a line to a column: long names must not paint over the neighbour.
void text_clipped( ImDrawList *dl, const ImVec2 &p, const std::string &s, ImU32 col,
                   float max_w, float scale = 1.0f )
{
    ImGui::PushClipRect( p, ImVec2( p.x + max_w, p.y + ImGui::GetFontSize() * scale * 1.6f ),
                         true );
    text( dl, p, s, col, scale );
    ImGui::PopClipRect();
}

// CJK-safe single-line truncation: walks whole UTF-8 sequences so a multi-byte
// character is never cut in half, and appends "..." only when something was lost.
// Breaks a paragraph into lines that fit max_w. Whole UTF-8 glyphs only; common
// CJK closing punctuation is not allowed to start a line.
std::vector<std::string> wrap_text( const std::string &s, float max_w, float size )
{
    std::vector<std::string> out;
    std::string line;
    auto flush = [&]() {
        out.push_back( line );
        line.clear();
    };
    for( size_t i = 0; i < s.size(); ) {
        const unsigned char c = static_cast<unsigned char>( s[i] );
        if( c == '\n' ) {
            flush();
            ++i;
            continue;
        }
        size_t len = 1;
        if( ( c & 0xE0 ) == 0xC0 ) {
            len = 2;
        } else if( ( c & 0xF0 ) == 0xE0 ) {
            len = 3;
        } else if( ( c & 0xF8 ) == 0xF0 ) {
            len = 4;
        }
        if( i + len > s.size() ) {
            break;
        }
        const std::string glyph = s.substr( i, len );
        const bool hangs = glyph == "\xef\xbc\x8c" || glyph == "\xef\xbc\x8e" ||   // ， 。
                           glyph == "\xe3\x80\x81" || glyph == "\xef\xbc\x9b" ||   // 、 ；
                           glyph == "\xef\xbc\x9a" || glyph == "\xef\xbc\x9f" ||   // ： ？
                           glyph == "\xef\xbc\x81" || glyph == "\xef\xbc\x89" ||   // ！ ）
                           glyph == "\xe3\x80\x8b" || glyph == "\xe3\x80\x8d";     // 》 」
        if( !line.empty() && text_width( ( line + glyph ).c_str(), size ) > max_w && !hangs ) {
            flush();
        }
        line += glyph;
        i += len;
    }
    if( !line.empty() ) {
        flush();
    }
    return out;
}

std::string ellipsize_to_width( const std::string &s, float max_w, float size )
{
    if( s.empty() || max_w <= 0.0f ) {
        return std::string();
    }
    if( text_width( s.c_str(), size ) <= max_w ) {
        return s;
    }
    const float budget = std::max( 0.0f, max_w - text_width( "...", size ) );
    std::string out;
    for( size_t i = 0; i < s.size(); ) {
        const unsigned char c = static_cast<unsigned char>( s[i] );
        size_t len = 1;
        if( ( c & 0xE0 ) == 0xC0 ) {
            len = 2;
        } else if( ( c & 0xF0 ) == 0xE0 ) {
            len = 3;
        } else if( ( c & 0xF8 ) == 0xF0 ) {
            len = 4;
        }
        if( i + len > s.size() ) {
            break;
        }
        const std::string next = out + s.substr( i, len );
        if( text_width( next.c_str(), size ) > budget ) {
            break;
        }
        out = next;
        i += len;
    }
    return out + "...";
}

void text_ellipsized( ImDrawList *dl, const ImVec2 &p, const std::string &s, ImU32 col,
                      float max_w, float scale = 1.0f )
{
    const float size = ImGui::GetFontSize() * scale;
    const std::string shown = ellipsize_to_width( s, max_w, size );
    if( !shown.empty() ) {
        text( dl, p, shown, col, scale );
    }
}

std::string color_tagless( const std::string &s )
{
    return remove_color_tags( s );
}

// Game strings carry <color_x>…</color> markup. The panes paint with the window
// draw list, so the tags have to become colour spans; printing them literally is
// what leaked "<color_dark_gray>（操控，持枪，举枪）</color>" into 派生值.
using text_span = ui_shell::markup::span;

std::vector<text_span> parse_markup( const std::string &s, ImU32 base )
{
    const std::vector<ui_shell::markup::span> spans = ui_shell::markup::parse( s, base );
    return std::vector<text_span>( spans.begin(), spans.end() );
}

float markup_width( const std::string &s, float size )
{
    float w = 0.0f;
    for( const text_span &sp : parse_markup( s, 0 ) ) {
        w += text_width( sp.text.c_str(), size );
    }
    return w;
}

void text_markup( ImDrawList *dl, const ImVec2 &p, const std::string &s, ImU32 base,
                  float scale = 1.0f )
{
    if( s.empty() ) {
        return;
    }
    const float size = ImGui::GetFontSize() * scale;
    float x = p.x;
    for( const text_span &sp : parse_markup( s, base ) ) {
        text( dl, ImVec2( x, p.y ), sp.text, sp.color, scale );
        x += text_width( sp.text.c_str(), size );
    }
}

void text_markup_right( ImDrawList *dl, float right, float y, const std::string &s, ImU32 base,
                        float scale = 1.0f )
{
    const float w = markup_width( s, ImGui::GetFontSize() * scale );
    text_markup( dl, ImVec2( right - w, y ), s, base, scale );
}

// -------------------------------------------------------------- data pulls --
const std::array<const char *, 12> &core_part_ids()
{
    static const std::array<const char *, 12> ids = {
        "head", "eyes", "mouth", "torso",
        "arm_l", "arm_r", "hand_l", "hand_r",
        "leg_l", "leg_r", "foot_l", "foot_r",
    };
    return ids;
}

int part_tier( int hp, int hp_max )
{
    if( hp_max <= 0 ) {
        return 3;
    }
    if( hp <= 0 || hp * 4 < hp_max ) {
        return 1;
    }
    if( hp * 4 < hp_max * 3 ) {
        return 2;
    }
    return 3;
}

int temperature_display( units::temperature temp )
{
    return ( units::to_legacy_bodypart_temp( temp ) / 100.0 ) * 2 - 100;
}

// The 12 core parts keep the anatomical order; anything a mod adds as a
// top-level limb is folded into one summary row (docs/25 §4.1).
std::vector<part_row> build_parts( Character &u, int *extra_count, int *extra_worst )
{
    // The archive column, the body table and both overlays ask for the same 12
    // rows several times per frame; cache the built rows once per ImGui frame
    // instead of re-reading every part's HP/encumbrance/temperature each time.
    static int cached_frame = -1;
    static std::vector<part_row> cached_rows;
    static int cached_extra = 0;
    static int cached_worst = 0;
    if( cached_frame == ImGui::GetFrameCount() ) {
        if( extra_count != nullptr ) {
            *extra_count = cached_extra;
        }
        if( extra_worst != nullptr ) {
            *extra_worst = cached_worst;
        }
        return cached_rows;
    }
    cached_frame = ImGui::GetFrameCount();
    std::vector<part_row> rows;
    const std::vector<bodypart_id> all = u.get_all_body_parts();
    for( const char *want : core_part_ids() ) {
        for( const bodypart_id &bp : all ) {
            if( bp.id().str() != want ) {
                continue;
            }
            part_row r;
            r.id = bp;
            r.label = color_tagless( body_part_name_as_heading( bp, 1 ) );
            r.hp = u.get_part_hp_cur( bp );
            r.hp_max = std::max( 1, u.get_part_hp_max( bp ) );
            r.enc = u.get_part_encumbrance( bp );
            r.layer = u.get_part_layer_penalty( bp );
            r.warmth = temperature_display( u.get_part_temp_conv( bp ) );
            r.tier = part_tier( r.hp, r.hp_max );
            r.bleed = u.get_effect_int( effect_bleed, bp );
            r.bitten = u.has_effect( effect_bite, bp.id() );
            r.infected = u.has_effect( effect_infected, bp.id() );
            r.broken = u.is_limb_broken( bp );
            r.splinted = u.worn_with_flag( flag_SPLINT, bp );
            rows.push_back( r );
            break;
        }
    }

    int extra = 0;
    int worst = 100;
    for( const bodypart_id &bp : all ) {
        const std::string id = bp.id().str();
        if( std::find_if( rows.begin(), rows.end(), [&]( const part_row & r ) {
        return r.id == bp;
        } ) != rows.end() ) {
            continue;
        }
        // Only top-level limbs count; sub-parts roll up into their parent.
        if( bp->main_part != bp.id() ) {
            continue;
        }
        ++extra;
        const int hp_max = std::max( 1, u.get_part_hp_max( bp ) );
        worst = std::min( worst, u.get_part_hp_cur( bp ) * 100 / hp_max );
    }
    if( extra_count != nullptr ) {
        *extra_count = extra;
    }
    if( extra_worst != nullptr ) {
        *extra_worst = extra == 0 ? 0 : worst;
    }
    cached_rows = rows;
    cached_extra = extra;
    cached_worst = extra == 0 ? 0 : worst;
    return rows;
}

// Original body graph lists sub-parts as their own rows; here they are a drill
// level inside the detail pane (Right from a part, Left to come back).
std::vector<sub_bodypart_id> part_sub_parts( const bodypart_id &bp )
{
    std::vector<sub_bodypart_id> out;
    for( const sub_bodypart_str_id &sbp : bp->sub_parts ) {
        if( !sbp->secondary ) {
            out.push_back( sbp.id() );
        }
    }
    return out;
}

int total_hp_percent( Character &u, const std::vector<part_row> &rows )
{
    int cur = 0;
    int max = 0;
    for( const part_row &r : rows ) {
        cur += r.hp;
        max += r.hp_max;
    }
    ( void )u;
    return max <= 0 ? 100 : cur * 100 / max;
}

std::vector<vitals_slot> build_vitals( Character &u, const std::vector<part_row> &rows,
                                       int extra_count, int extra_worst,
                                       bool show_words, bool full_power )
{
    std::vector<vitals_slot> out;
    // Attribute colour is the original stats page rule (player_display.cpp:437):
    // zero is dead grey, below half red, below base light red, at base white,
    // up to 1.5x base light green, above that green.
    const auto stat_color = []( int cur, int base ) -> ImU32 {
        nc_color c;
        if( cur <= 0 ) {
            c = c_dark_gray;
        } else if( cur < base / 2 ) {
            c = c_red;
        } else if( cur < base ) {
            c = c_light_red;
        } else if( cur == base ) {
            c = c_white;
        } else if( cur < base * 1.5 ) {
            c = c_light_green;
        } else {
            c = c_green;
        }
        return cur <= 0 ? kTextDisabled : nc_to_u32( c );
    };
    const auto add_num = [&]( const char *label, const char *short_label, int value, int base ) {
        vitals_slot s;
        s.label = ui_txt( label );
        s.short_label = ui_txt( short_label );
        s.value = string_format( "%d", value );
        if( value != base ) {
            s.sub = string_format( "%+d", value - base );
        }
        s.color = stat_color( value, base );
        out.push_back( s );
    };
    add_num( "Strength", "STR", u.get_str(), u.get_str_base() );
    add_num( "Dexterity", "DEX", u.get_dex(), u.get_dex_base() );
    add_num( "Intelligence", "INT", u.get_int(), u.get_int_base() );
    add_num( "Perception", "PER", u.get_per(), u.get_per_base() );

    {
        vitals_slot s;
        s.label = ui_txt( "Speed" );
        s.short_label = ui_txt( "SPD" );
        s.value = string_format( "%d", u.get_speed() );
        s.bar = bar_bidirectional;
        s.ratio = std::min( 1.0f, std::max( 0.0f, u.get_speed() / 200.0f ) );
        s.baseline = 0.5f;   // baseline 100 over a 0..200 range
        out.push_back( s );
    }
    {
        vitals_slot s;
        const int pain = u.get_perceived_pain();
        s.label = ui_txt( "Pain" );
        s.short_label = ui_txt( "PAIN" );
        s.value = string_format( "%d", pain );
        s.tier = pain >= 40 ? 1 : ( pain > 0 ? 2 : 3 );
        out.push_back( s );
    }
    {
        vitals_slot s;
        const int pct = total_hp_percent( u, rows );
        s.label = ui_txt( "Vitality" );
        s.short_label = ui_txt( "HP" );
        s.value = string_format( "%d", pct );
        s.bar = bar_continuous;
        s.ratio = pct / 100.0f;
        s.tier = part_tier( pct, 100 );
        int worst = 101;
        std::string worst_label;
        for( const part_row &r : rows ) {
            const int p = r.hp * 100 / r.hp_max;
            if( p < worst ) {
                worst = p;
                worst_label = r.label;
            }
        }
        if( extra_count > 0 && extra_worst < worst ) {
            worst = extra_worst;
            worst_label = ui_txt( "Other parts" );
        }
        // Full health prints nothing here: the sub-value column is reserved width,
        // so leaving it empty keeps the main values aligned instead of naming a part
        // that is not actually hurt.
        s.sub = worst < 100 ? worst_label : std::string();
        out.push_back( s );
    }
    {
        vitals_slot s;
        int worst = 0;
        std::string worst_label;
        int worst_layer = 0;
        for( const part_row &r : rows ) {
            if( r.enc > worst ) {
                worst = r.enc;
                worst_layer = r.layer;
                worst_label = r.label;
            }
        }
        s.label = ui_txt( "Encumbrance" );
        s.short_label = ui_txt( "ENC" );
        s.value = string_format( "%d", worst );
        s.tier = worst >= 30 ? 1 : ( worst >= 10 ? 2 : 3 );
        s.color = nc_to_u32( display::encumb_color( worst ) );
        s.sub = string_format( "+%d", worst_layer );
        out.push_back( s );
    }
    {
        vitals_slot s;
        const int cur = static_cast<int>( u.get_stamina() );
        const int max = std::max( 1, static_cast<int>( u.get_stamina_max() ) );
        const int pct = cur * 100 / max;
        s.label = ui_txt( "Stamina" );
        s.short_label = ui_txt( "STA" );
        s.value = string_format( "%d", pct );
        s.bar = bar_continuous;
        s.ratio = pct / 100.0f;
        s.tier = pct < 20 ? 1 : ( pct < 60 ? 2 : 3 );
        out.push_back( s );
    }
    {
        vitals_slot s;
        s.label = ui_txt( "Hunger" );
        s.short_label = ui_txt( "FOOD" );
        std::string word = color_tagless( display::hunger_text_color( u ).first );
        if( word.empty() ) {
            word = "-";
        }
        // Below the 1470 tier the word is dropped instead of abbreviated: "几乎" for
        // "几乎饿死！" points at nothing. The 9-cell bar still carries severity.
        s.value = show_words ? word : std::string();
        s.text_value = true;
        s.bar = bar_segments;
        s.segments = 9;
        const std::string w = word;
        // Tier word -> cell index.  Cell == native tier, no 9->5 mapping table.
        static const std::array<const char *, 9> hunger_words = {
            "Engorged", "Full", "Satisfied", "", "Peckish", "Hungry",
            "Near starving", "Starving!", "Famished"
        };
        int idx = 0;
        for( int i = 0; i < 9; ++i ) {
            if( !hunger_words[i][0] ) {
                continue;
            }
            if( w == _( hunger_words[i] ) ) {
                idx = i;
                break;
            }
        }
        s.filled = std::max( 1, idx + 1 );
        s.tier = idx >= 7 ? 1 : ( idx >= 5 ? 2 : 3 );
        s.color = nc_to_u32( display::hunger_text_color( u ).second );
        out.push_back( s );
    }
    {
        vitals_slot s;
        s.label = ui_txt( "Thirst" );
        s.short_label = ui_txt( "WATER" );
        std::string word = color_tagless( display::thirst_text_color( u ).first );
        if( word.empty() ) {
            word = "-";
        }
        s.value = show_words ? word : std::string();
        s.text_value = true;
        s.bar = bar_segments;
        s.segments = 8;
        static const std::array<const char *, 8> thirst_words = {
            "", "Hydrated", "Slaked", "Neutral", "Thirsty", "Very thirsty",
            "Dehydrated", "Parched"
        };
        int idx = 0;
        for( int i = 0; i < 8; ++i ) {
            if( !thirst_words[i][0] ) {
                continue;
            }
            if( word == _( thirst_words[i] ) ) {
                idx = i;
                break;
            }
        }
        s.filled = std::max( 1, idx + 1 );
        s.tier = idx >= 6 ? 1 : ( idx >= 4 ? 2 : 3 );
        s.color = nc_to_u32( display::thirst_text_color( u ).second );
        out.push_back( s );
    }
    {
        // Carried load, not body mass. The bar is the fraction of the carry
        // capacity in use: past 100% the game starts applying a speed penalty,
        // so the ratio is what has to be readable at a glance.
        vitals_slot s;
        s.label = ui_txt( "Load" );
        s.short_label = ui_txt( "LOAD" );
        const double carried = convert_weight( u.weight_carried() );
        const double capacity = std::max( 0.1, convert_weight( u.weight_capacity() ) );
        s.value = string_format( "%.0f/%.0f", carried, capacity );
        s.bar = bar_continuous;
        s.ratio = static_cast<float>( std::min( 1.0, carried / capacity ) );
        s.tier = carried > capacity ? 1 : ( carried > capacity * 0.8 ? 2 : 3 );
        out.push_back( s );
    }
    {
        vitals_slot s;
        s.label = ui_txt( "Power" );
        s.short_label = ui_txt( "PWR" );
        if( u.num_bionics() > 0 ) {
            const int cur = static_cast<int>( units::to_kilojoule( u.get_power_level() ) );
            const int max = std::max( 1, static_cast<int>( units::to_kilojoule(
                                          u.get_max_power_level() ) ) );
            s.value = full_power ? string_format( "%d/%d", cur, max )
                                 : string_format( "%d", cur );
            s.tier = cur <= 0 ? 1 : ( cur * 5 <= max ? 2 : 3 );
        } else {
            s.present = false;
        }
        out.push_back( s );
    }
    return out;
}

// -------------------------------------------------------------- list data --
const std::array<const char *, cc_count> &category_ids()
{
    // "Profile" used to be a category; the archive column already carries every
    // profile line, so it has none. Martial arts / Mutations were added later
    // (docs/39): the mutations category is the action list, traits stay the full
    // reference with variant selection.
    static const std::array<const char *, cc_count> ids = {
        "Status", "Skills", "Martial arts", "Mutations", "Traits", "Bionics", "Proficiencies",
    };
    return ids;
}

// Effect rows show how long they still run. The game's own formatter keeps unit
// words translated; a permanent effect says so instead of a huge turn count.
std::string effect_duration_text( const effect &e )
{
    if( e.is_permanent() ) {
        return ui_txt( "Permanent" );
    }
    const time_duration left = e.get_duration();
    if( left <= 0_turns ) {
        return ui_txt( "Expiring" );
    }
    // Unit words have to come from our own catalogue: calendar's to_string_writable
    // returns untranslated abbreviations ("1 m"), which read as English in a
    // Chinese UI. Everything below a minute is one phrase, not "0 minutes".
    const int turns = to_turns<int>( left );
    if( turns >= 24 * 60 && turns % ( 24 * 60 ) == 0 ) {
        return string_format( ui_txt( "%d d" ), turns / ( 24 * 60 ) );
    }
    if( turns >= 60 && turns % 60 == 0 ) {
        return string_format( ui_txt( "%d h" ), turns / 60 );
    }
    if( turns >= 60 ) {
        return string_format( ui_txt( "%d m" ), turns / 60 );
    }
    return ui_txt( "Less than a minute" );
}

std::vector<list_row> build_status_rows( Character &u )
{
    std::vector<list_row> rows;
    list_row pain;
    pain.name = ui_txt( "Pain" );
    pain.right = string_format( "%d", u.get_perceived_pain() );
    pain.desc = ui_txt( "Pain reduces strength, dexterity, intelligence, perception and speed." );
    rows.push_back( pain );

    // Sections keep a fixed order (docs/25 §3.2): effects, malnutrition, sunlight,
// enchantments, addictions.
    // A section renders only when it has content; the first row of a section
    // carries the section name, so the list stays one flat scrollable column.

    // -- status effects ------------------------------------------------------
    // One row per effect, not one row per name: the detail pane reports the
    // source and the remaining time, and a merged row can answer neither.
    // Effects whose severity cannot be read count as T2 (never T3), so a mod's
    // nasty effect cannot sink to the bottom of the list.
    struct eff_row {
        const effect *eff;
        std::string name;
        int tier;
    };
    std::vector<eff_row> effects;
    for( const std::reference_wrapper<const effect> &ref : u.get_effects() ) {
        const effect &e = ref.get();
        const std::string id = e.get_id().str();
        if( id == "hunger" || id == "thirst" ) {
            continue;   // carried by the vitals band
        }
        const std::string name = color_tagless( e.disp_name() );
        if( name.empty() ) {
            continue;
        }
        const game_message_type rating = e.get_id()->get_rating();
        const int tier = ( rating == m_bad || rating == m_mixed || rating == m_warning ) ? 2 : 3;
        effects.push_back( eff_row{ &e, name, tier } );
    }
    std::sort( effects.begin(), effects.end(), []( const eff_row & a, const eff_row & b ) {
        if( a.tier != b.tier ) {
            return a.tier < b.tier;
        }
        if( a.name != b.name ) {
            return a.name < b.name;
        }
        // Same name, several stacks: the one running out first needs attention
        // first. Identifier order stays as the stable tail.
        return a.eff->get_duration() < b.eff->get_duration();
    } );
    bool first_effect = true;
    for( const eff_row &er : effects ) {
        const effect &e = *er.eff;
        list_row r;
        if( first_effect ) {
            r.group = ui_txt( "Status effects" );
            first_effect = false;
        }
        r.name = er.name;
        r.desc = color_tagless( e.disp_desc() );
        const std::string mods = color_tagless( e.disp_mod_source_info() );
        if( !mods.empty() ) {
            if( !r.desc.empty() ) {
                r.desc += "\n";
            }
            r.desc += mods;
        }
        r.kv.emplace_back( ui_txt( "Severity" ), er.tier == 2 ? ui_txt( "Attention" )
                                                              : ui_txt( "Normal" ) );
        if( e.get_intensity() > 1 ) {
            r.kv.emplace_back( ui_txt( "Intensity" ), string_format( "%d", e.get_intensity() ) );
        }
        r.kv.emplace_back( ui_txt( "Remaining" ), effect_duration_text( e ) );
        if( Creature *src = e.get_source().resolve_creature() ) {
            r.kv.emplace_back( ui_txt( "Source" ), src->disp_name() );
        }
        rows.push_back( r );
    }
    if( first_effect ) {
        list_row empty;
        empty.name = ui_txt( "No active effects" );
        empty.placeholder = true;
        rows.push_back( empty );
    }

    // -- malnutrition --------------------------------------------------------
    // Same thresholds and wording as the original character screen (the
    // starvation block in player_display.cpp), so the two screens cannot
    // disagree about whether the character is starving.
    const float bmi = u.get_bmi_fat();
    if( bmi < character_weight_category::underweight ) {
        list_row r;
        r.group = ui_txt( "Malnutrition" );
        const bool severe = bmi < character_weight_category::emaciated;
        r.name = severe ? ui_txt( "Severely Malnourished" ) : ui_txt( "Malnourished" );
        r.desc = severe
                 ? ui_txt( "Your body is severely weakened by starvation. You might die if you don't start eating regular meals!" )
                 : ui_txt( "Your body is weakened by starvation. Only time and regular meals will help you recover." );
        r.kv.emplace_back( ui_txt( "Body fat" ), string_format( "%.1f", bmi ) );
        r.kv.emplace_back( ui_txt( "Stage" ), severe ? ui_txt( "Severe" ) : ui_txt( "Moderate" ) );
        // Vanilla lists the stat penalty numbers under the starvation text
        // (player_display.cpp:1568-1578); the same formulas are repeated here so
        // the detail pane cannot disagree with the original screen.
        if( bmi < character_weight_category::normal ) {
            const int str_penalty = static_cast<int>( std::floor(
                                        ( 1.0f - bmi / character_weight_category::normal ) * u.str_max ) );
            const int dexint_penalty = static_cast<int>( std::floor(
                                           ( character_weight_category::normal - bmi ) * 3.0f ) );
            if( str_penalty > 0 ) {
                r.kv.emplace_back( ui_txt( "Strength" ), string_format( "-%d", str_penalty ) );
            }
            if( dexint_penalty > 0 ) {
                r.kv.emplace_back( ui_txt( "Dexterity" ), string_format( "-%d", dexint_penalty ) );
                r.kv.emplace_back( ui_txt( "Intelligence" ), string_format( "-%d", dexint_penalty ) );
            }
        }
        rows.push_back( r );
    }

    // -- addictions ----------------------------------------------------------
    // Only live addictions are listed, matching the original screen's filter:
    // sated < 0 means the craving is currently unpaid.
    bool first_addiction = true;
    for( const addiction &a : u.addictions ) {
        if( !( a.sated < 0_turns && a.intensity >= MIN_ADDICTION_LEVEL ) ) {
            continue;
        }
        list_row r;
        if( first_addiction ) {
            r.group = ui_txt( "Addictions" );
            first_addiction = false;
        }
        r.name = a.type->get_name().translated();
        r.desc = a.type->get_description().translated();
        r.kv.emplace_back( ui_txt( "Intensity" ), string_format( "%d", a.intensity ) );
        r.kv.emplace_back( ui_txt( "Sated" ), to_string_writable( a.sated ) );
        rows.push_back( r );
    }

    // -- sunlight sensitivity -------------------------------------------------
    // The original character screen adds an "In Sunlight" row for the TROGLO
    // trait family while the character stands in sunlight
    // (player_display.cpp:1583-1605). The row is informational: the penalties are
    // already applied through the trait, so it only reports them.
    if( g != nullptr && g->is_in_sunlight( u.pos_bub() ) ) {
        const auto sun_row = [&]( const char *desc, int penalty_amount ) {
            list_row r;
            r.group = ui_txt( "Sunlight" );
            r.name = ui_txt( "In Sunlight" );
            r.desc = desc;
            if( penalty_amount > 0 ) {
                r.kv.emplace_back( ui_txt( "Strength" ), string_format( "-%d", penalty_amount ) );
                r.kv.emplace_back( ui_txt( "Dexterity" ), string_format( "-%d", penalty_amount ) );
                r.kv.emplace_back( ui_txt( "Intelligence" ), string_format( "-%d", penalty_amount ) );
                r.kv.emplace_back( ui_txt( "Perception" ), string_format( "-%d", penalty_amount ) );
            }
            rows.push_back( r );
        };
        if( u.has_trait( trait_TROGLO3 ) ) {
            sun_row( ui_txt( "The sunlight irritates you terribly." ), 4 );
        } else if( u.has_trait( trait_TROGLO2 ) ) {
            const float irr = incident_sun_irradiance( get_weather().weather_id, calendar::turn );
            if( irr > irradiance::moderate ) {
                sun_row( ui_txt( "The sunlight irritates you badly." ), 2 );
            } else if( irr > irradiance::low ) {
                sun_row( ui_txt( "The sunlight irritates you badly." ), 1 );
            }
        } else if( u.has_trait( trait_TROGLO ) ) {
            const float irr = incident_sun_irradiance( get_weather().weather_id, calendar::turn );
            if( irr > irradiance::moderate ) {
                sun_row( ui_txt( "The sunlight irritates you." ), 1 );
            }
        }
    }

    // -- enchantment details --------------------------------------------------
    // Vanilla appends enchantment_cache->details to the effects list
    // (player_display.cpp:1614-1616); mods such as Magiclysm use it heavily.
    bool first_enchant = true;
    for( const std::pair<std::string, std::string> &detail : u.enchantment_cache->details ) {
        if( detail.first.empty() ) {
            continue;
        }
        list_row r;
        if( first_enchant ) {
            r.group = ui_txt( "Enchantments" );
            first_enchant = false;
        }
        r.name = detail.first;
        r.desc = color_tagless( detail.second );
        rows.push_back( r );
    }

    return rows;
}

std::vector<list_row> build_skill_rows( Character &u )
{
    std::vector<list_row> rows;
    // Group order follows the game's display order (melee, ranged, crafting,
    // interaction); unknown mod categories fall to the end instead of being
    // dropped.
    const auto rank = []( const Skill & sk ) -> int {
        const std::string id = sk.display_category().str();
        if( id == "display_melee" ) {
            return 0;
        }
        if( id == "display_ranged" ) {
            return 1;
        }
        if( id == "display_crafting" ) {
            return 2;
        }
        if( id == "display_interaction" ) {
            return 3;
        }
        return 4;
    };
    const std::vector<const Skill *> skills = Skill::get_skills_sorted_by(
                [&]( const Skill & a, const Skill & b ) {
        if( rank( a ) != rank( b ) ) {
            return rank( a ) < rank( b );
        }
        // Identifier order is stable across languages; translated names are not.
        return a.ident().str() < b.ident().str();
    } );
    std::string last_cat;
    for( const Skill *s : skills ) {
        if( s == nullptr ) {
            continue;
        }
        const std::string cat = s->display_category().str();
        if( cat == "none" ) {
            continue;
        }
        list_row r;
        if( cat != last_cat ) {
            r.group = color_tagless( s->display_category()->display_string() );
            last_cat = cat;
        }
        r.name = color_tagless( s->name() );
        const int level = static_cast<int>( u.get_skill_level( s->ident() ) );
        const int practice = u.get_skill_level_object( s->ident() ).exercise();
        // The row prints the level only; practice lives in the row background and
        // in the detail pane, so the level column stays a clean right-aligned edge.
        r.right = string_format( "%d", level );
        r.progress = static_cast<float>( practice ) / 100.0f;
        r.detail_sub = string_format( "%s %d\xef\xbc\x8c%s %d%%", ui_txt( "Level" ), level,
                                      ui_txt( "Practice" ), practice );
        r.desc = color_tagless( s->description() );
        // Same colours as the vanilla skills tab (player_display.cpp:844-874):
        // light blue = normal, light cyan = theory ahead of practice, white =
        // cannot train, yellow = level pinned by the CQB bionic.
        const SkillLevel &sl = u.get_skill_level_object( s->ident() );
        const bool skill_gap = sl.knowledgeLevel() > sl.level();
        const bool skill_small_gap = sl.knowledgeExperience() > sl.exercise();
        nc_color skill_col = c_light_blue;
        if( skill_gap || skill_small_gap ) {
            skill_col = c_light_cyan;
        } else if( !sl.can_train() ) {
            skill_col = c_white;
        }
        static const std::array<skill_id, 5> cqb_skills = { {
                skill_id( "melee" ), skill_id( "unarmed" ), skill_id( "cutting" ),
                skill_id( "bashing" ), skill_id( "stabbing" )
            }
        };
        if( u.has_active_bionic( bionic_id( "bio_cqb" ) ) &&
            std::find( cqb_skills.begin(), cqb_skills.end(), s->ident() ) != cqb_skills.end() ) {
            skill_col = c_yellow;
        }
        r.color = nc_to_u32( skill_col );
        r.desc += "\n";
        r.desc += color_tagless( s->get_level_description( sl.knowledgeLevel(), false ) );
        r.desc += "\n";
        r.desc += color_tagless( s->get_level_description( sl.level(), true ) );
        if( sl.isRusty() ) {
            float level_gap = 100.0f * std::max( sl.knowledgeLevel(), 1 ) /
                              std::max( sl.level(), 1 );
            if( sl.knowledgeLevel() == 1 && sl.level() == 0 ) {
                level_gap = 150.0f;
            }
            const float learning_bonus = 100.0f * std::max( ( 1.0f + u.get_int() / 40.0f ) -
                                          0.1f * sl.exercise() / std::max( 1, sl.knowledgeExperience() ), 1.0f );
            r.desc += string_format( "\n\n" ) + string_format( ui_txt( "Practical level: %d (%d%%)" ), sl.level(), sl.exercise() );
            r.desc += string_format( "| " ) + string_format( ui_txt( "Learning bonus: %.0f%%" ),
                                     sl.knowledgeLevel() > sl.level() ? level_gap : learning_bonus );
        }
        rows.push_back( r );
    }
    return rows;
}

std::vector<list_row> build_trait_rows( Character &u )
{
    std::vector<list_row> rows;
    // Variants carry their own name and description; using them is what makes the
    // list agree with the vanilla traits tab instead of showing the base mutation.
    std::vector<trait_and_var> traits = u.get_mutations_variants();
    std::sort( traits.begin(), traits.end(), []( const trait_and_var & a, const trait_and_var & b ) {
        return trait_display_sort( a.trait, b.trait );
    } );
    for( const trait_and_var &tv : traits ) {
        const trait_id &t = tv.trait;
        list_row r;
        r.name = color_tagless( tv.name() );
        // The original character screen colours traits from mutation_branch, which
        // also covers attunements, thresholds, profession traits and mixed-effect
        // mutations; polarity alone would paint those as plain positive/negative.
        r.color = nc_to_u32( t->get_display_color() );
        // Polarity is derived from the point cost, the same field the game uses to
        // colour traits; never from the colour itself (palette is player-swappable).
        const char *polarity = t->points > 0 ? "Positive" : ( t->points < 0 ? "Negative" : "Neutral" );
        r.kv.emplace_back( ui_txt( "Polarity" ), ui_txt( polarity ) );
        r.kv.emplace_back( ui_txt( "Purification" ),
                           ui_txt( t->purifiable ? "Purifiable" : "Not purifiable" ) );
        // Vanilla only offers the variant picker when the mutation has variants;
        // show the key only then so H_mod's plain setting mutation stays silent.
        if( !t->variants.empty() ) {
            r.kv.emplace_back( ui_txt( "Variants" ),
                               string_format( ui_txt( "%d (V)" ),
                                              static_cast<int>( t->variants.size() ) ) );
        }
        r.desc = color_tagless( tv.desc() );
        if( !u.purifiable( t ) ) {
            // The game's sentence carries both the line break that separates it from
            // the description above and its colour tags; keep the msgid intact.
            r.desc += color_tagless( _( "\n<color_yellow>This trait is an intrinsic part of you now, purifier won't be able to remove it.</color>" ) );
        }
        rows.push_back( r );
    }
    if( rows.empty() ) {
        list_row r;
        r.name = ui_txt( "No traits" );
        r.placeholder = true;
        rows.push_back( r );
    }
    return rows;
}

std::vector<list_row> build_bionic_rows( Character &u )
{
    // One row per installed instance. Vanilla groups by bionic id (bionics_ui.cpp:129-131),
    // which cannot say which copy a toggle affects; duplicates are told apart by the
    // bodypart slots they occupy (docs/39 §4.2).
    struct entry {
        int index = -1;
        std::string name;
        std::string slots;
        bool activatable = false;
    };
    std::vector<entry> entries;
    std::map<std::string, int> name_count;
    for( int i = 0; i < u.num_bionics(); ++i ) {
        const bionic &bio = u.bionic_at_index( i );
        const bionic_data &d = bio.info();
        entry e;
        e.index = i;
        e.name = color_tagless( d.name.translated() );
        e.activatable = d.activated;
        std::string parts;
        for( const std::pair<const bodypart_str_id, size_t> &occ : d.occupied_bodyparts ) {
            const bodypart_id bp = occ.first.id();
            const std::string one = string_format( "%s %d/%d",
                                                   body_part_name_as_heading( bp, 1 ),
                                                   static_cast<int>( occ.second ),
                                                   u.get_total_bionics_slots( bp ) );
            parts += parts.empty() ? one : ", " + one;
        }
        e.slots = parts;
        ++name_count[e.name];
        entries.push_back( e );
    }
    std::stable_sort( entries.begin(), entries.end(), []( const entry &a, const entry &b ) {
        if( a.name != b.name ) {
            return localized_compare( a.name, b.name );
        }
        return localized_compare( a.slots, b.slots );
    } );
    const bool show_slots = get_option<bool>( "CBM_SLOTS_ENABLED" );
    std::vector<list_row> rows;
    for( const entry &e : entries ) {
        bionic &bio = u.bionic_at_index( e.index );
        const bionic_data &d = bio.info();
        list_row r;
        r.id = bio.id.str();
        r.inst = e.index;
        r.name = e.name;
        if( name_count[e.name] > 1 ) {
            // Same name installed more than once: the slot suffix is the only
            // visible difference, so it goes at the row's trailing edge.
            r.tag = e.slots;
        }
        if( e.activatable ) {
            r.right = bio.powered ? ui_txt( "Activated" ) : ui_txt( "Inactive" );
            if( bio.powered ) {
                r.right_color = nc_to_u32( c_green );
            }
            r.kv.emplace_back( ui_txt( "State" ), r.right );
        }
        if( units::to_kilojoule( d.power_activate ) != 0.0f ) {
            r.kv.emplace_back( ui_txt( "Power to activate" ),
                               string_format( "%.1f kJ", units::to_kilojoule( d.power_activate ) ) );
        }
        if( units::to_kilojoule( d.power_deactivate ) != 0.0f ) {
            r.kv.emplace_back( ui_txt( "Power to deactivate" ),
                               string_format( "%.1f kJ", units::to_kilojoule( d.power_deactivate ) ) );
        }
        if( !e.slots.empty() && show_slots ) {
            r.kv.emplace_back( ui_txt( "Slots" ), e.slots );
        }
        if( !d.fuel_opts.empty() || d.is_remote_fueled ) {
            std::string fuels;
            for( const material_id &f : d.fuel_opts ) {
                fuels += fuels.empty() ? f->name() : ", " + f->name();
            }
            if( !fuels.empty() ) {
                r.kv.emplace_back( ui_txt( "Fuel" ), fuels );
            }
            r.kv.emplace_back( ui_txt( "Safe fuel" ),
                               bio.is_safe_fuel_on() ? ui_txt( "On" ) : ui_txt( "Off" ) );
        }
        r.kv.emplace_back( ui_txt( "Sprite" ),
                           bio.show_sprite ? ui_txt( "Shown" ) : ui_txt( "Hidden" ) );
        if( d.cant_remove_reason ) {
            r.kv.emplace_back( ui_txt( "Can't remove" ), d.cant_remove_reason->translated() );
        }
        r.desc = color_tagless( d.description.translated() );
        if( e.activatable && !bio.powered ) {
            // Preview the same checks the activation would run, so the page can say
            // why it would fail before the player tries (docs/39 §3).
            const ret_val<void> can = u.can_activate_bionic( bio );
            if( !can.success() && !can.str().empty() ) {
                r.warnings.push_back( can.str() );
            }
        }
        rows.push_back( r );
    }
    if( rows.empty() ) {
        list_row r;
        r.name = ui_txt( "No bionics installed" );
        r.placeholder = true;
        rows.push_back( r );
    }
    return rows;
}

std::vector<list_row> build_proficiency_rows( Character &u )
{
    std::vector<list_row> rows;
    for( const display_proficiency &p : u.display_proficiencies() ) {
        list_row r;
        const proficiency_id &pid = p.id;
        r.name = color_tagless( pid->name() );
        // Vanilla proficiency list: known white, in-progress light gray
        // (proficiency.cpp proficiency_set::display()).
        r.color = nc_to_u32( p.color );
        if( p.known ) {
            r.right = ui_txt( "Mastered" );
            r.kv.emplace_back( ui_txt( "Progress" ), ui_txt( "Mastered" ) );
        } else {
            r.right = string_format( "%d%%", static_cast<int>( p.practice * 100 ) );
            r.kv.emplace_back( ui_txt( "Progress" ),
                               string_format( "%d%%", static_cast<int>( p.practice * 100 ) ) );
        }
        r.kv.emplace_back( ui_txt( "Time spent" ), to_string( p.spent ) );
        // The original proficiency page reports these five fields; the tooltip
        // carries all of them so the two screens cannot disagree (proficiency_ui.cpp:191-226).
        r.kv.emplace_back( _( "Time to learn" ),
                           pid->can_learn() ? to_string( pid->time_to_learn() )
                           : ui_tag( _( "Can't learn" ), "ui_disabled" ) );
        r.kv.emplace_back( _( "Category" ), pid->prof_category()->_name.translated() );
        std::string reqs;
        for( const proficiency_id &req : pid->required_proficiencies() ) {
            if( !reqs.empty() ) {
                reqs += "、";
            }
            reqs += colorize( req->name(), c_yellow );
        }
        if( !reqs.empty() ) {
            r.kv.emplace_back( _( "Pre-requisites" ), reqs );
        }
        for( const proficiency &other : proficiency::get_all() ) {
            if( other.required_proficiencies().count( pid ) == 0 ) {
                continue;
            }
            // Vanilla proficiency window paints lead names yellow; the butchering
            // menu additionally reports "already known" (dark gray) and "missing
            // proficiencies" (red) per entry (butchery.cpp:1262-1271). One line per
            // lead keeps those colors through wrapping.
            std::string line;
            const bool known = u.has_proficiency( other.prof_id() );
            const bool ready = u.has_prof_prereqs( other.prof_id() );
            line += known ? ui_tag( other.name(), "ui_disabled" ) :
                    colorize( other.name(), c_yellow );
            if( known ) {
                line += ui_tag( string_format( " (%s)", _( "already known" ) ), "ui_disabled" );
            } else if( !ready ) {
                line += colorize( string_format( " (%s)", _( "missing proficiencies" ) ), c_red );
            }
            r.extra.push_back( line );
        }
        r.desc = color_tagless( pid->description() );
        rows.push_back( r );
    }
    if( rows.empty() ) {
        list_row r;
        r.name = ui_txt( "No proficiencies yet" );
        r.placeholder = true;
        rows.push_back( r );
    }
    return rows;
}

std::vector<list_row> build_profile_rows( Character &u )
{
    std::vector<list_row> rows;
    const auto add = [&]( const char *label, const std::string & value ) {
        list_row r;
        r.name = ui_txt( label );
        r.right = value;
        rows.push_back( r );
    };
    // Body mass is a band word only. The exact number has no in-game source in 0.I
    // (there is no scale item and no weighing action), so printing kilograms would
    // tell the player something the character cannot know. The band word comes from
    // the same helper the original screen uses, so both screens always agree.
    add( "Weight", color_tagless( display::weight_text_color( u ).first ) );
    add( "Lifestyle", color_tagless( display::health_string( u ) ) );
    add( "Height", string_format( "%d cm", static_cast<int>( u.height() ) ) );
    add( "Age", string_format( "%d", u.base_age() ) );
    add( "Blood type", io::enum_to_string( u.my_blood_type ) + ( u.blood_rh_factor ? "+" : "-" ) );
    add( "Focus", string_format( "%d", u.get_focus() ) );
    add( "Morale", string_format( "%d", u.get_morale_level() ) );
    return rows;
}

// Weapons a style accepts, in the same shape pick_style() describes them.
std::string martial_weapons_text( const martialart &style )
{
    if( style.allow_all_weapons ) {
        return ui_txt( "Any weapon" );
    }
    if( style.force_unarmed ) {
        return ui_txt( "Unarmed only" );
    }
    std::vector<std::string> names;
    if( !style.strictly_melee ) {
        names.push_back( ui_txt( "Unarmed" ) );
    }
    for( const itype_id &w : style.weapons ) {
        names.push_back( item::nname( w ) );
    }
    for( const weapon_category_id &cat : style.weapon_category ) {
        names.push_back( cat->name().translated() );
    }
    std::string out;
    for( const std::string &n : names ) {
        if( !out.empty() ) {
            out += ", ";
        }
        out += n;
    }
    return out.empty() ? ui_txt( "Unarmed only" ) : out;
}

std::vector<list_row> build_martial_rows( Character &u )
{
    std::vector<list_row> rows;
    const character_martial_arts &ma = *u.martial_arts_data;

    list_row hands;
    hands.id = "keep_hands_free";
    hands.name = ui_txt( "Keep hands free" );
    hands.right = ma.keep_hands_free ? ui_txt( "On" ) : ui_txt( "Off" );
    hands.right_color = ma.keep_hands_free ? nc_to_u32( c_green ) : 0;
    hands.desc = ui_txt( "When enabled, you will not automatically wield items." );
    rows.push_back( hands );

    // pick_style() replaces the learned list with the styles of active bionics;
    // the page mirrors that or the two entry points would offer different sets.
    std::set<matype_id> bio_styles;
    for( const bionic &bio : *u.my_bionics ) {
        if( !bio.id->ma_styles.empty() && u.has_active_bionic( bio.id ) ) {
            bio_styles.insert( bio.id->ma_styles.begin(), bio.id->ma_styles.end() );
        }
    }
    const bool from_bionics = !bio_styles.empty();
    const matype_id no_style( "style_none" );
    std::vector<matype_id> styles;
    if( from_bionics ) {
        styles.assign( bio_styles.begin(), bio_styles.end() );
    } else {
        styles = u.known_styles( false );
        if( std::find( styles.begin(), styles.end(), no_style ) == styles.end() ) {
            styles.insert( styles.begin(), no_style );
        }
    }
    // Vanilla pins the first entry ("No Style") and sorts the rest by name.
    if( styles.size() > 1 ) {
        std::sort( styles.begin() + 1, styles.end(), []( const matype_id &a, const matype_id &b ) {
            return localized_compare( a->name.translated(), b->name.translated() );
        } );
    }
    const matype_id selected = ma.selected_style_id();
    bool titled = false;
    for( const matype_id &id : styles ) {
        const martialart &style = id.obj();
        list_row r;
        r.id = id.str();
        r.name = color_tagless( id == no_style ? ui_txt( "No style" )
                                : style.name.translated() );
        if( from_bionics && !titled ) {
            r.group = ui_txt( "From bionics" );
            titled = true;
        }
        if( id == selected ) {
            r.color = nc_to_u32( c_pink );
            r.right = ui_txt( "Selected" );
            r.right_color = nc_to_u32( c_pink );
        }
        r.kv.emplace_back( ui_txt( "Weapons" ), martial_weapons_text( style ) );
        if( style.arm_block > 0 || style.leg_block > 0 ) {
            r.kv.emplace_back( ui_txt( "Block" ),
                               string_format( ui_txt( "Arm %1$d%% / leg %2$d%%" ),
                                              style.arm_block, style.leg_block ) );
        }
        std::string passive;
        for( const mabuff_id &buff : style.static_buffs ) {
            if( !passive.empty() ) {
                passive += ", ";
            }
            passive += color_tagless( buff->name.translated() );
        }
        if( !passive.empty() ) {
            r.kv.emplace_back( ui_txt( "Passive" ), passive );
        }
        std::string techniques;
        for( const matec_id &tec : style.techniques ) {
            if( !techniques.empty() ) {
                techniques += "\n";
            }
            techniques += color_tagless( tec->name.translated() );
            const std::string info = color_tagless( tec->get_description() );
            if( !info.empty() ) {
                techniques += "\xef\xbc\x9a";
                techniques += info;
            }
        }
        std::string body = color_tagless( style.description.translated() );
        if( !techniques.empty() ) {
            if( !body.empty() ) {
                body += "\n\n";
            }
            body += ui_txt( "Techniques" );
            body += "\n";
            body += techniques;
        }
        r.desc = body;
        rows.push_back( r );
    }
    return rows;
}

std::vector<list_row> build_mutation_rows( Character &u )
{
    std::vector<list_row> rows;
    std::vector<trait_id> muts;
    for( const std::pair<const trait_id, Character::trait_data> &pair : u.cached_mutations ) {
        // Vanilla filters the mutation menu the same way (mutation_ui.cpp:104-110).
        if( pair.second.corrupted > 0 || !pair.first->player_display ) {
            continue;
        }
        if( !pair.first->activated ) {
            continue;
        }
        muts.push_back( pair.first );
    }
    std::sort( muts.begin(), muts.end(), []( const trait_id &a, const trait_id &b ) {
        return trait_display_sort( a, b );
    } );
    for( const trait_id &t : muts ) {
        const mutation_branch &m = t.obj();
        const auto found = u.cached_mutations.find( t );
        const Character::trait_data td = found == u.cached_mutations.end()
                                         ? Character::trait_data() : found->second;
        list_row r;
        r.id = t.str();
        r.name = u.mutation_name( t );
        r.color = nc_to_u32( m.get_display_color() );
        if( td.powered ) {
            r.right = ui_txt( "Activated" );
            r.right_color = nc_to_u32( c_green );
        } else {
            r.right = ui_txt( "Inactive" );
        }
        if( td.charge > 0_turns ) {
            r.right = string_format( "%s (%s)", td.powered ? ui_txt( "Activated" ) : ui_txt( "Inactive" ),
                                     ui_txt( "Charging" ) );
        }
        if( m.hunger && m.cost > 0 ) {
            r.kv.emplace_back( ui_txt( "Calories" ), string_format( "%d kcal", -m.cost ) );
        }
        if( m.thirst && m.cost > 0 ) {
            r.kv.emplace_back( ui_txt( "Thirst" ), string_format( "+%d", m.cost ) );
        }
        if( m.sleepiness && m.cost > 0 ) {
            r.kv.emplace_back( ui_txt( "Sleepiness" ), string_format( "+%d", m.cost ) );
        }
        if( m.mana && m.cost > 0 ) {
            r.kv.emplace_back( ui_txt( "Mana" ), string_format( "-%d", m.cost ) );
        }
        if( m.cooldown > 0_turns ) {
            r.kv.emplace_back( ui_txt( "Cooldown" ), to_string( m.cooldown ) );
        }
        if( !m.activated_eocs.empty() ) {
            r.kv.emplace_back( ui_txt( "On activation" ), ui_txt( "Opens a window" ) );
        }
        const int blockers = u.mutation_activation_blockers( t );
        if( ( blockers & 1 ) != 0 ) {
            r.warnings.push_back( ui_txt( "Not enough calories (below 50%)" ) );
        }
        if( ( blockers & 2 ) != 0 ) {
            r.warnings.push_back( ui_txt( "Too thirsty" ) );
        }
        if( ( blockers & 4 ) != 0 ) {
            r.warnings.push_back( ui_txt( "Too sleepy" ) );
        }
        if( ( blockers & 8 ) != 0 ) {
            r.warnings.push_back( ui_txt( "Not enough mana" ) );
        }
        r.desc = color_tagless( u.mutation_desc( t ) );
        rows.push_back( r );
    }
    if( rows.empty() ) {
        list_row r;
        r.name = ui_txt( "No activatable mutations" );
        r.placeholder = true;
        rows.push_back( r );
    }
    return rows;
}

static bool row_matches_filter( const list_row &r, const std::string &filter )
{
    if( filter.empty() ) {
        return true;
    }
    if( hub::search_match( r.name, filter ) ) {
        return true;
    }
    if( !r.id.empty() && hub::search_match( r.id, filter ) ) {
        return true;
    }
    if( !r.group.empty() && hub::search_match( r.group, filter ) ) {
        return true;
    }
    return false;
}

std::vector<list_row> build_rows( Character &u, int cat, bool apply_filter = true )
{
    // Category counts (draw_categories), the list, and the middle detail pane all
    // build the same rows within one frame; cache the unfiltered rows per category
    // per frame, then apply the current category filter on the way out.
    static int cached_frame = -1;
    static std::array<std::vector<list_row>, cc_count> cached_rows;
    static std::array<bool, cc_count> cached_valid = {};
    if( cached_frame != ImGui::GetFrameCount() ) {
        cached_frame = ImGui::GetFrameCount();
        cached_valid = {};
    }
    if( cat >= 0 && cat < cc_count && !cached_valid[static_cast<size_t>( cat )] ) {
        std::vector<list_row> rows;
        switch( cat ) {
            case cc_status:
                rows = build_status_rows( u );
                break;
            case cc_skill:
                rows = build_skill_rows( u );
                break;
            case cc_martial:
                rows = build_martial_rows( u );
                break;
            case cc_mutation:
                rows = build_mutation_rows( u );
                break;
            case cc_trait:
                rows = build_trait_rows( u );
                break;
            case cc_bionic:
                rows = build_bionic_rows( u );
                break;
            case cc_prof:
                rows = build_proficiency_rows( u );
                break;
            default:
                break;
        }
        cached_rows[static_cast<size_t>( cat )] = std::move( rows );
        cached_valid[static_cast<size_t>( cat )] = true;
    }
    if( cat < 0 || cat >= cc_count ) {
        return {};
    }
    const std::vector<list_row> &base = cached_rows[static_cast<size_t>( cat )];
    if( !apply_filter || st().list_filter[cat].empty() ) {
        return base;
    }
    std::vector<list_row> filtered;
    for( const list_row &r : base ) {
        if( row_matches_filter( r, st().list_filter[cat] ) ) {
            filtered.push_back( r );
        }
    }
    if( filtered.empty() ) {
        list_row r;
        r.name = ui_txt( "No matches" );
        r.placeholder = true;
        filtered.push_back( std::move( r ) );
    }
    return filtered;
}

// Applies a row's primary action. What that is depends on the category: the
// martial arts list selects a style (or toggles hands-free), mutations and
// bionics activate/deactivate (docs/39 §4.2).
//
// Returns true when the action must run after the shell closes. Activation EOCs
// may open a dialogue (perk-menu mutations do: EOC_open_perk_menu ->
// open_dialogue). A dialogue's curses UI is drawn below the page's ImGui window,
// so running it here leaves the player on a frozen page with an invisible menu
// until Esc cancels it (reported 2026-11-30). The modifier queues the action as
// a native screen instead; ui_shell_inv reopens the page when it finishes.
bool apply_row_action( Character &u, int cat, int row )
{
    const std::vector<list_row> rows = build_rows( u, cat );
    if( row < 0 || row >= static_cast<int>( rows.size() ) ) {
        return false;
    }
    const list_row &r = rows[static_cast<size_t>( row )];
    if( r.placeholder || r.id.empty() ) {
        return false;
    }
    if( cat == cc_martial ) {
        character_martial_arts &ma = *u.martial_arts_data;
        if( r.id == "keep_hands_free" ) {
            ma.keep_hands_free = !ma.keep_hands_free;
        } else {
            ma.select_style( u, matype_id( r.id ) );
        }
        return false;
    }
    if( cat == cc_mutation ) {
        if( !u.has_trait( trait_id( r.id ) ) ) {
            return false;
        }
        // The activate/deactivate decision is made by the native handler, so a
        // state change between click and close cannot apply the wrong direction.
        st().pending_native = "mutate:" + r.id;
        return true;
    }
    if( cat == cc_bionic && r.inst >= 0 && r.inst < u.num_bionics() ) {
        const bionic &bio = u.bionic_at_index( r.inst );
        if( bio.id.str() != r.id ) {
            return false;   // the install list changed since the row was built
        }
        st().pending_native = "bionic:" + std::to_string( r.inst );
        return true;
    }
    return false;
}

// Row actions that are not the primary toggle: sprite visibility and safe fuel.
// Both live on the instance, so they always act on the selected row (docs/39 §4.2).
void apply_row_extra_action( Character &u, int cat, const list_row &r, bool safe_fuel )
{
    if( safe_fuel ) {
        if( cat != cc_bionic || r.inst < 0 || r.inst >= u.num_bionics() ) {
            return;
        }
        bionic &bio = u.bionic_at_index( r.inst );
        if( bio.info().fuel_opts.empty() && !bio.info().is_remote_fueled ) {
            add_msg( m_info, _( "You can't toggle fuel saving mode on a non-fueled CBM." ) );
            return;
        }
        bio.toggle_safe_fuel_mod();
        return;
    }
    if( cat == cc_mutation ) {
        const auto found = u.cached_mutations.find( trait_id( r.id ) );
        if( found != u.cached_mutations.end() ) {
            found->second.show_sprite = !found->second.show_sprite;
        }
    } else if( cat == cc_bionic && r.inst >= 0 && r.inst < u.num_bionics() ) {
        bionic &bio = u.bionic_at_index( r.inst );
        bio.show_sprite = !bio.show_sprite;
    }
}

// -------------------------------------------------------------- drawing ----
void draw_bar( ImDrawList *dl, const ImVec2 &mn, float w, int kind, float ratio,
               float baseline, int segments, int filled, bool ticks )
{
    const float h = 3.0f;
    dl->AddRectFilled( mn, ImVec2( mn.x + w, mn.y + h ), kBarEmpty );
    if( kind == bar_continuous ) {
        const float fill_w = std::max( 0.0f, std::min( 1.0f, ratio ) ) * w;
        if( fill_w > 0.0f ) {
            dl->AddRectFilled( mn, ImVec2( mn.x + fill_w, mn.y + h ), kBarFill );
        }
        if( ticks ) {
            // Tiers at 25 / 75 are structure, not fill: they stay visible at every
            // ratio, otherwise a full bar shows no ticks and an empty one only shows
            // the ones the fill crossed (fixed 2026-11-25).
            const float tx[2] = { w * 0.25f, w * 0.75f };
            for( float t : tx ) {
                dl->AddRectFilled( ImVec2( mn.x + t, mn.y ), ImVec2( mn.x + t + 1.0f, mn.y + h ),
                                   kTick );
            }
        }
    } else if( kind == bar_bidirectional ) {
        const float mid = w * baseline;
        // Static features: baseline plus both end caps.  They must be drawn at
        // every fill length, including zero (speed == 100).
        dl->AddRectFilled( ImVec2( mn.x + mid, mn.y ), ImVec2( mn.x + mid + 1.0f, mn.y + h ),
                           kBaseline );
        dl->AddRectFilled( ImVec2( mn.x, mn.y ), ImVec2( mn.x + 1.0f, mn.y + h ), kCap );
        dl->AddRectFilled( ImVec2( mn.x + w - 1.0f, mn.y ), ImVec2( mn.x + w, mn.y + h ), kCap );
        const float value = std::max( 0.0f, std::min( 1.0f, ratio ) );
        const float pos = w * value;
        if( pos > mid + 1.0f ) {
            dl->AddRectFilled( ImVec2( mn.x + mid + 1.0f, mn.y ), ImVec2( mn.x + pos, mn.y + h ),
                               kBarFill );
        } else if( pos < mid - 1.0f ) {
            dl->AddRectFilled( ImVec2( mn.x + pos, mn.y ), ImVec2( mn.x + mid, mn.y + h ), kBarFill );
        }
    } else if( kind == bar_segments && segments > 0 ) {
        const float gap = 2.0f;
        const float cell = ( w - gap * ( segments - 1 ) ) / segments;
        for( int i = 0; i < segments; ++i ) {
            const float x0 = mn.x + i * ( cell + gap );
            if( i < filled ) {
                dl->AddRectFilled( ImVec2( x0, mn.y ), ImVec2( x0 + cell, mn.y + h ), kBarFill );
            }
        }
    }
}

void draw_focus_ring( ImDrawList *dl, const ImVec2 &mn, const ImVec2 &mx )
{
    dl->AddRect( ImVec2( mn.x - 1.0f, mn.y - 1.0f ), ImVec2( mx.x + 1.0f, mx.y + 1.0f ),
                 kFocusOut, 0.0f, 0, 1.0f );
    dl->AddRect( mn, mx, kFocusIn, 0.0f, 0, 1.0f );
}

// One vitals cell: [symbol][label .... value][sub]
void draw_vital( ImDrawList *dl, const ImVec2 &mn, float w, const vitals_slot &s,
                 bool focused, bool hovered, bool long_label )
{
    const float S = ImGui::GetFontSize();
    const float pad_x = 8.0f;
    const float sub_w = 46.0f;
    const float row_h = S * 1.7f;
    if( hovered ) {
        dl->AddRectFilled( mn, ImVec2( mn.x + w, mn.y + row_h ), kHoverBg );
    }
    const ImU32 sym = s.tier == 1 ? kTextL1 : ( s.tier == 2 ? kTextL4 : kTextSecondary );
    const std::string symbol = s.tier == 1 ? "!!" : ( s.tier == 2 ? "!" : "·" );
    text( dl, ImVec2( mn.x + pad_x, mn.y + 2.0f ), symbol, sym, 0.85f );

    const float label_x = mn.x + pad_x + 12.0f + 4.0f;
    const float value_right = mn.x + w - pad_x - sub_w - 4.0f;
    const float main_scale = ( s.bar == bar_segments || s.text_value ) ? 1.0f : 1.25f;
    // Word values are clipped against the label so a long effect name cannot run
    // under it; numbers never need it because they are at most 3-4 glyphs.
    const std::string shown = ellipsize_to_width( s.value, value_right - label_x - 4.0f,
                                                  S * main_scale );
    const float value_w = text_width( shown.c_str(), S * main_scale );
    const float label_max = std::max( 10.0f, value_right - value_w - label_x - 4.0f );
    const std::string &lab = ( long_label || s.short_label.empty() ) ? s.label : s.short_label;
    text_clipped( dl, ImVec2( label_x, mn.y + 3.0f ), lab, kTextSecondary, label_max, 0.85f );
    text_right( dl, value_right, mn.y + 1.0f, shown, s.color != 0 ? s.color : kTextL4, main_scale );
    if( !s.sub.empty() ) {
        text( dl, ImVec2( value_right + 4.0f, mn.y + 4.0f ), s.sub, kTextSecondary, 0.85f );
    }
    if( s.bar != bar_none ) {
        draw_bar( dl, ImVec2( mn.x + pad_x, mn.y + row_h - 5.0f ), w - pad_x * 2.0f,
                  s.bar, s.ratio, s.baseline, s.segments, s.filled, s.bar == bar_continuous );
    }
    if( focused ) {
        draw_focus_ring( dl, mn, ImVec2( mn.x + w, mn.y + row_h ) );
    }
}

// --------------------------------------------------------------- sections --
[[maybe_unused]] void draw_identity( Character &u, const ImVec2 &mn, float w, float h )
{
    const bool blocked = page_input_blocked();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    const float y = mn.y + ( h - S * 1.25f ) * 0.5f;
    ImGui::SetCursorScreenPos( mn );
    ImGui::PushID( 7050 );
    ImGui::InvisibleButton( "##identity", ImVec2( w, h ) );
    const bool hovered = !blocked && ImGui::IsItemHovered( ImGuiHoveredFlags_DelayShort );
    ImGui::PopID();
    if( hovered ) {
        st().hover_identity = true;
        st().anchor_x[ov_identity] = mn.x;
        st().anchor_y[ov_identity] = mn.y;
        st().anchor_w[ov_identity] = w;
        st().anchor_h[ov_identity] = h;
    }
    std::string left = u.get_name();
    left += "  ";
    left += u.male ? _( "Male" ) : _( "Female" );
    const std::string prof = color_tagless( u.disp_profession() );
    if( !prof.empty() ) {
        left += "  ";
        left += prof;
    }
    text( dl, ImVec2( mn.x, y ), left, kTextL4, 1.0f );
    const std::string morale = string_format( "%s %d", ui_txt( "Morale" ), u.get_morale_level() );
    text_right( dl, mn.x + w, y, morale, kTextSecondary, 1.0f );
}

[[maybe_unused]] void draw_vitals( Character &u, const ImVec2 &mn, float w, float content_w )
{
    const bool blocked = page_input_blocked();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    // Size tiers derive from the window content width, not the strip: the strip is
    // always content minus padding, so using it would shift every threshold.
    const bool show_words = content_w >= 1470.0f;
    const bool full_power = content_w >= 1385.0f;
    const bool long_label = content_w >= 1100.0f;
    const int cols = 7;
    const float gap = 8.0f;
    const float cell_w = ( w - gap * ( cols - 1 ) ) / cols;
    const float row_h = S * 1.7f;
    const std::vector<part_row> rows = build_parts( u, nullptr, nullptr );
    int extra_count = 0;
    int extra_worst = 0;
    build_parts( u, &extra_count, &extra_worst );
    const std::vector<vitals_slot> slots = build_vitals( u, rows, extra_count, extra_worst,
            show_words, full_power );

    int draw_index = 0;
    for( int i = 0; i < static_cast<int>( slots.size() ) && draw_index < 14; ++i ) {
        const vitals_slot &s = slots[static_cast<size_t>( i )];
        if( !s.present ) {
            // A conditional slot (power) keeps its cell reserved so the fixed
            // 7x2 grid never reshuffles; only its contents are absent.
            ++draw_index;
            continue;
        }
        const int col = draw_index % cols;
        const int row = draw_index / cols;
        const ImVec2 cell( mn.x + col * ( cell_w + gap ), mn.y + row * ( row_h + 3.0f ) );
        ImGui::SetCursorScreenPos( cell );
        ImGui::PushID( 7000 + i );
        ImGui::InvisibleButton( "##vital", ImVec2( cell_w, row_h ) );
        const bool hovered = !blocked && ImGui::IsItemHovered( ImGuiHoveredFlags_DelayShort );
        if( !blocked && ImGui::IsItemClicked() ) {
            st().focus = focus_vitals;
            st().vital = i;
        }
        ImGui::PopID();
        const bool sel = st().focus == focus_vitals && st().vital == i;
        if( sel ) {
            st().anchor_x[ov_vital] = cell.x;
            st().anchor_y[ov_vital] = cell.y;
            st().anchor_w[ov_vital] = cell_w;
            st().anchor_h[ov_vital] = row_h;
        }
        if( hovered ) {
            st().hover_vital = i;
            st().anchor_x[ov_vital] = cell.x;
            st().anchor_y[ov_vital] = cell.y;
            st().anchor_w[ov_vital] = cell_w;
            st().anchor_h[ov_vital] = row_h;
        }
        draw_vital( dl, cell, cell_w, s, sel, hovered, long_label );
        st().vital_shown[i] = true;
        ++draw_index;
    }
    st().vital_count = draw_index;
    // Structure: the grid lines keep every cell closed, including the empty one.
    const float line_y = mn.y + 2.0f * row_h + 3.0f;
    dl->AddLine( ImVec2( mn.x, line_y ), ImVec2( mn.x + w, line_y ), kLineStrong, 1.0f );
}

void draw_body_table( Character &u, const ImVec2 &mn, float w,
                      int *rows_out, std::vector<part_row> *parts_out )
{
    const bool blocked = page_input_blocked();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    const float row_h = S * 1.625f;   // 26 px at S=16; the table's own rhythm
    const float head_h = S * 1.5f;
    int extra_count = 0;
    int extra_worst = 0;
    const std::vector<part_row> rows = build_parts( u, &extra_count, &extra_worst );

    // Columns are S-relative (docs/24 §7).
    // S=16, so at S=26 the `100` HP number overlapped the encumbrance column and
    // four-glyph body-part names were clipped at 56px.
    const float sym_w = 2.2f * 0.85f * S;   // "!!" plus its gap
    const float name_w = 4.2f * S;          // four CJK glyphs ("其他部位")
    const float hp_bar = 2.6f * S;
    const float hp_num = 1.9f * S;          // three digits at scale 1.0
    const float hp_w = hp_bar + 4.0f + hp_num;
    const float enc_w = 3.2f * S;           // "15 (2)"
    const float warm_w = 2.1f * S;          // "+22", and the 保暖 header
    const float c_status = mn.x + 6.0f;
    const float c_name = c_status + sym_w + 0.2f * S;
    const float c_hp = c_name + name_w + 0.3f * S;
    const float c_enc = c_hp + hp_w + 0.3f * S;
    const float c_warm = c_enc + enc_w + 0.3f * S;
    text_clipped( dl, ImVec2( c_name, mn.y + 2.0f ), ui_txt( "Body part" ), kTextSecondary,
                  name_w, 0.85f );
    text_clipped( dl, ImVec2( c_hp, mn.y + 2.0f ), ui_txt( "Condition" ), kTextSecondary,
                  hp_w, 0.85f );
    text_clipped( dl, ImVec2( c_enc, mn.y + 2.0f ), ui_txt( "Encumbrance" ), kTextSecondary,
                  enc_w, 0.85f );
    text_clipped( dl, ImVec2( c_warm, mn.y + 2.0f ), ui_txt( "Warmth" ), kTextSecondary,
                  warm_w, 0.85f );
    dl->AddLine( ImVec2( mn.x, mn.y + head_h ), ImVec2( mn.x + w, mn.y + head_h ),
                 kLineStrong, 1.0f );

    int drawn = 0;
    float y = mn.y + head_h + 1.0f;
    for( int i = 0; i < static_cast<int>( rows.size() ); ++i ) {
        const part_row &r = rows[static_cast<size_t>( i )];
        ImGui::SetCursorScreenPos( ImVec2( mn.x, y ) );
        ImGui::PushID( 7100 + i );
        ImGui::InvisibleButton( "##bodyrow", ImVec2( w, row_h ) );
        const bool hovered = !blocked && ImGui::IsItemHovered( ImGuiHoveredFlags_DelayShort );
        if( !blocked && ImGui::IsItemClicked() ) {
            st().focus = focus_body;
            st().body_row = i;
            st().sub_sel = -1;
        }
        ImGui::PopID();
        const bool sel = st().focus == focus_body && st().body_row == i;
        if( sel ) {
            st().anchor_x[ov_body] = mn.x;
            st().anchor_y[ov_body] = y;
            st().anchor_w[ov_body] = w;
            st().anchor_h[ov_body] = row_h;
        }
        if( hovered ) {
            // Hover only highlights: the permanent body pane follows the keyboard
            // selection, otherwise a resting pointer would rewrite it every frame
            // (docs/25 §4.2).
            st().hover_body = i;
            st().anchor_x[ov_body] = mn.x;
            st().anchor_y[ov_body] = y;
            st().anchor_w[ov_body] = w;
            st().anchor_h[ov_body] = row_h;
        }
        if( hovered ) {
            dl->AddRectFilled( ImVec2( mn.x, y ), ImVec2( mn.x + w, y + row_h ), kHoverBg );
        }
        if( sel ) {
            dl->AddRectFilled( ImVec2( mn.x, y ), ImVec2( mn.x + w, y + row_h ), kSelBg );
        }
        // Wound tags replace the plain tier glyph: the vanilla medical page prints
        // them as [ BROKEN ] / [ SPLINTED ] / [ BLEEDING ] / [ BITTEN ] / [ SEPTIC ]
        // after the part name (medical_ui.cpp:375-438). Two fit in the status cell;
        // the full list stays in the part's detail effects block.
        struct wound_tag {
            const char *glyph;
            ImU32 color;
        };
        std::vector<wound_tag> tags;
        if( r.splinted ) {
            tags.push_back( { ui_txt( "Splinted" ), nc_to_u32( c_yellow ) } );
        } else if( r.broken ) {
            tags.push_back( { ui_txt( "Broken" ), nc_to_u32( c_red ) } );
        }
        if( r.bleed > 0 ) {
            tags.push_back( { ui_txt( "Bleeding" ), nc_to_u32( colorize_bleeding_intensity( r.bleed ) ) } );
        }
        if( r.infected ) {
            tags.push_back( { ui_txt( "Septic" ), nc_to_u32( c_pink ) } );
        }
        if( r.bitten ) {
            tags.push_back( { ui_txt( "Bitten" ), nc_to_u32( c_yellow ) } );
        }
        if( tags.empty() ) {
            const std::string symbol = r.tier == 1 ? "!!" : ( r.tier == 2 ? "!" : "·" );
            text( dl, ImVec2( c_status, y + 4.0f ), symbol,
                  r.tier == 1 ? kTextL1 : ( r.tier == 2 ? kTextL4 : kTextSecondary ), 0.85f );
        } else {
            const float tag_scale = 0.72f;
            const float tag_w = ImGui::GetFontSize() * tag_scale * 1.05f;
            for( size_t ti = 0; ti < tags.size() && ti < 2; ++ti ) {
                text( dl, ImVec2( c_status + static_cast<float>( ti ) * tag_w, y + 4.0f ),
                      tags[ti].glyph, tags[ti].color, tag_scale );
            }
        }
        // Original body status page colours the limb name by its state (bleeding
        // red, bitten blue, infected green), the encumbrance number by
        // encumb_color and the temperature by bodytemp_color (player_display.cpp:172-193).
        const ImU32 name_col = r.id == bodypart_str_id::NULL_ID()
                               ? kTextL4 : nc_to_u32( display::limb_color( u, r.id, true, true, true ) );
        const ImU32 enc_col = nc_to_u32( display::encumb_color( r.enc ) );
        const ImU32 warm_col = nc_to_u32( display::bodytemp_color( u, r.id ) );
        text_clipped( dl, ImVec2( c_name, y + 4.0f ), r.label, name_col, name_w - 4.0f, 1.0f );
        // condition: bar + gap 4 + number
        const float ratio = std::min( 1.0f, static_cast<float>( r.hp ) / r.hp_max );
        draw_bar( dl, ImVec2( c_hp, y + row_h * 0.5f - 3.0f ), hp_bar, bar_continuous,
                  ratio, 0.5f, 0, 0, false );
        // Absolute HP, like the vanilla sidebar: a percentage hides how much a
        // stronger character can actually take.
        // Pain-immune characters cannot feel their wounds, so the vanilla medical
        // page prints words instead of numbers (medical_ui.cpp:389-401); the same
        // rule applies here.
        if( u.has_flag( flag_PAIN_IMMUNE ) ) {
            const char *word = "Good";
            ImU32 word_col = nc_to_u32( c_green );
            if( ratio < 0.125f ) {
                word = "Very Bad";
                word_col = nc_to_u32( c_red );
            } else if( ratio < 0.375f ) {
                word = "Bad";
                word_col = nc_to_u32( c_light_red );
            } else if( ratio < 0.625f ) {
                word = "So-so";
                word_col = nc_to_u32( c_yellow );
            } else if( ratio < 0.875f ) {
                word = "Okay";
                word_col = nc_to_u32( c_light_green );
            }
            text_right( dl, c_hp + hp_bar + 4.0f + hp_num, y + 4.0f, ui_txt( word ),
                        word_col, 0.9f );
        } else {
            text_right( dl, c_hp + hp_bar + 4.0f + hp_num, y + 4.0f,
                        string_format( "%d", r.hp ),
                        r.tier == 1 ? kTextL1 : ( r.tier == 2 ? kTextL4 : kTextSecondary ), 1.0f );
        }
        if( r.enc > 0 ) {
            text_right( dl, c_enc + 44.0f, y + 5.0f, string_format( "%d", r.enc ), enc_col, 0.85f );
            if( r.layer > 0 ) {
                text( dl, ImVec2( c_enc + 46.0f, y + 5.0f ),
                      string_format( "(%d)", r.layer ), kTextSecondary, 0.85f );
            }
        } else {
            text( dl, ImVec2( c_enc + 30.0f, y + 5.0f ), "-", kTextSecondary, 0.85f );
        }
        if( r.warmth != 0 ) {
            text( dl, ImVec2( c_warm, y + 5.0f ), string_format( "%+d", r.warmth ), warm_col, 0.85f );
        } else {
            text( dl, ImVec2( c_warm, y + 5.0f ), "-", kTextSecondary, 0.85f );
        }
        if( r.tier == 1 ) {
            dl->AddLine( ImVec2( mn.x, y + row_h - 0.5f ), ImVec2( mn.x + w, y + row_h - 0.5f ),
                         kLineAlert, 1.0f );
        }
        y += row_h;
        ++drawn;
    }

    if( extra_count > 0 ) {
        ImGui::SetCursorScreenPos( ImVec2( mn.x, y ) );
        ImGui::PushID( 7199 );
        ImGui::InvisibleButton( "##bodyextra", ImVec2( w, row_h ) );
        const bool hovered = !blocked && ImGui::IsItemHovered( ImGuiHoveredFlags_DelayShort );
        if( !blocked && ImGui::IsItemClicked() ) {
            st().focus = focus_body;
            st().body_row = drawn;
            st().sub_sel = -1;
        }
        ImGui::PopID();
        const bool sel = st().focus == focus_body && st().body_row == drawn;
        if( sel ) {
            st().anchor_x[ov_body] = mn.x;
            st().anchor_y[ov_body] = y;
            st().anchor_w[ov_body] = w;
            st().anchor_h[ov_body] = row_h;
        }
        if( hovered ) {
            st().hover_body = drawn;
            st().anchor_x[ov_body] = mn.x;
            st().anchor_y[ov_body] = y;
            st().anchor_w[ov_body] = w;
            st().anchor_h[ov_body] = row_h;
        }
        if( hovered ) {
            dl->AddRectFilled( ImVec2( mn.x, y ), ImVec2( mn.x + w, y + row_h ), kHoverBg );
        }
        if( sel ) {
            dl->AddRectFilled( ImVec2( mn.x, y ), ImVec2( mn.x + w, y + row_h ), kSelBg );
        }
        text( dl, ImVec2( c_status, y + 4.0f ), "·", kTextSecondary, 0.85f );
        text_clipped( dl, ImVec2( c_name, y + 4.0f ), ui_txt( "Other parts" ), kTextL4,
                      name_w - 4.0f, 1.0f );
        text_right( dl, c_hp + hp_w, y + 4.0f, string_format( "%d", extra_worst ), kTextL4, 1.0f );
        y += row_h;
        ++drawn;
    }

    // The table closes with a weaker line: it reads as "list ends here", not as
    // an empty container (docs/25 §4.1).
    dl->AddLine( ImVec2( mn.x, y ), ImVec2( mn.x + w, y ), kLineWeak, 1.0f );
    if( rows_out != nullptr ) {
        *rows_out = drawn;
    }
    if( parts_out != nullptr ) {
        *parts_out = rows;
    }
}

// First UTF-8 glyph of a name, for the coverage column.
std::string first_glyph( const std::string &s )
{
    if( s.empty() ) {
        return std::string();
    }
    const unsigned char c = static_cast<unsigned char>( s[0] );
    size_t len = 1;
    if( ( c & 0xE0 ) == 0xC0 ) {
        len = 2;
    } else if( ( c & 0xF0 ) == 0xE0 ) {
        len = 3;
    } else if( ( c & 0xF8 ) == 0xF0 ) {
        len = 4;
    }
    return s.substr( 0, std::min( len, s.size() ) );
}

void draw_categories( Character &u, const ImVec2 &mn, float w, float h )
{
    const bool blocked = page_input_blocked();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    const float row_h = S * 1.4f;
    const float head_h = S * 1.5f;
    // Rows start below the shared header band so the category column can never be
    // read as a continuation of the body table's header row (docs/25 §4.1).
    float y = mn.y + head_h + 1.0f;
    for( int i = 0; i < static_cast<int>( category_ids().size() ); ++i ) {
        const ImVec2 bmin( mn.x, y );
        const ImVec2 bmax( mn.x + w, y + row_h );
        ImGui::SetCursorScreenPos( bmin );
        ImGui::PushID( 7200 + i );
        ImGui::InvisibleButton( "##cat", ImVec2( w, row_h ) );
        const bool hovered = !blocked && ( ImGui::IsItemHovered() || rect_hovered( bmin, bmax ) );
        if( !blocked && ( ImGui::IsItemClicked() || rect_clicked( bmin, bmax ) ) ) {
            st().focus = focus_category;
            if( st().cat != i ) {
                st().cat = i;
                st().list_row = st().cat_sel[i];
            }
        }
        ImGui::PopID();
        const bool on = st().cat == i;
        if( hovered ) {
            dl->AddRectFilled( ImVec2( mn.x, y ), ImVec2( mn.x + w, y + row_h ), kHoverBg );
        }
        if( on ) {
            dl->AddRectFilled( ImVec2( mn.x, y ), ImVec2( mn.x + w, y + row_h ),
                               IM_COL32( 22, 21, 20, 255 ) );
            dl->AddRectFilled( ImVec2( mn.x, y + 1.0f ), ImVec2( mn.x + 2.0f, y + row_h - 1.0f ),
                               kAccent );
        }
        text( dl, ImVec2( mn.x + 8.0f, y + 2.0f ), ui_txt( category_ids()[static_cast<size_t>( i )] ),
              on ? kTextL1 : kTextSecondary, 0.85f );
        // Count on the right edge: the player learns which category has content
        // without opening it. Placeholder rows do not count.
        const std::vector<list_row> rows = build_rows( u, i, false );
        int n = 0;
        for( const list_row &r : rows ) {
            if( !r.placeholder ) {
                ++n;
            }
        }
        if( n > 0 ) {
            text_right( dl, mn.x + w - 6.0f, y + 3.0f, string_format( "%d", n ), kTextSecondary, 0.75f );
        }
        y += row_h + 4.0f;
    }
    dl->AddLine( ImVec2( mn.x + w + 4.0f, mn.y ), ImVec2( mn.x + w + 4.0f, mn.y + h ), kLineWeak,
                 1.0f );
}

void draw_list( Character &u, const ImVec2 &mn, float w, float h, int *rows_out )
{
    const bool blocked = page_input_blocked();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    const float row_h = S * 1.2f;
    float head_h = S * 1.5f;
    const float group_h = S * 1.05f;   // section title row, not part of the row index
    const float gutter = 6.0f;
    const float text_w = w - gutter;
    const std::vector<list_row> rows = build_rows( u, st().cat );
    const int total = static_cast<int>( rows.size() );
    st().list_count = total;
    if( st().list_row >= total ) {
        st().list_row = std::max( 0, total - 1 );
    }
    // Category search.  This is intentionally per category: a player filtering
    // mutations should still see the full bionic list when switching tabs.
    if( !blocked && st().cat != cc_status ) {
        char buf[128];
        std::snprintf( buf, sizeof( buf ), "%s", st().list_filter[st().cat].c_str() );
        ImGui::SetCursorScreenPos( ImVec2( mn.x, mn.y ) );
        ImGui::SetNextItemWidth( std::max( S * 7.0f, w - S * 4.5f ) );
        ImGui::PushID( 7400 + st().cat );
        if( st().list_search_focus ) {
            ImGui::SetKeyboardFocusHere();
            st().list_search_focus = false;
        }
        if( ImGui::InputTextWithHint( "##char_filter",
                                      ui_txt( "Search name / ID / pinyin" ), buf,
                                      sizeof( buf ) ) ) {
            st().list_filter[st().cat] = buf;
            st().list_row = 0;
            st().cat_sel[st().cat] = 0;
            st().list_scroll[st().cat] = 0;
        }
        ImGui::PopID();
        // Keep the list's first row below the real input height; at small font
        // sizes the styled frame is taller than the 1.5S text band.
        head_h = std::max( head_h, ImGui::GetFrameHeight() + 2.0f );
    }
    const auto row_height = [&]( int i ) {
        return row_h + ( rows[static_cast<size_t>( i )].group.empty() ? 0.0f : group_h );
    };
    const auto rows_fit = [&]( int start ) {
        float yy = mn.y + head_h + 1.0f;
        int cnt = 0;
        for( int i = start; i < total; ++i ) {
            if( yy + row_height( i ) > mn.y + h ) {
                break;
            }
            yy += row_height( i );
            ++cnt;
        }
        return std::max( 1, cnt );
    };
    const int max_first = std::max( 0, total - 1 );
    int &scroll = st().list_scroll[st().cat];
    if( !blocked && ImGui::IsMouseHoveringRect( mn, ImVec2( mn.x + w, mn.y + h ), false ) ) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if( wheel != 0.0f ) {
            scroll = std::max( 0, std::min( max_first,
                                            scroll - static_cast<int>( wheel * 2.0f ) ) );
        }
    }
    scroll = std::max( 0, std::min( scroll, max_first ) );
    int first = scroll;
    if( st().list_row < first ) {
        first = st().list_row;
    } else {
        // Keep the selection inside the viewport. Section titles add height, so
        // the window is simulated instead of using a fixed row count.
        while( first < st().list_row ) {
            float yy = mn.y + head_h + 1.0f;
            bool fits = true;
            for( int i = first; i <= st().list_row; ++i ) {
                if( yy + row_height( i ) > mn.y + h ) {
                    fits = false;
                    break;
                }
                yy += row_height( i );
            }
            if( fits ) {
                break;
            }
            ++first;
        }
    }
    first = std::max( 0, std::min( first, max_first ) );
    const int visible = rows_fit( first );
    st().list_visible = visible;
    scroll = first;

    if( total > visible ) {
        text_right( dl, mn.x + w, mn.y + 2.0f,
                    string_format( "%d/%d", st().list_row + 1, total ), kTextSecondary, 0.85f );
    }
    float y = mn.y + head_h + 1.0f;
    int drawn = 0;
    for( int i = first; i < total; ++i ) {
        const list_row &r = rows[static_cast<size_t>( i )];
        if( !r.group.empty() ) {
            // Section title on its own row: the group name does not compete with
            // the level digit at the row tail.
            if( y + group_h + row_h > mn.y + h ) {
                break;
            }
            text( dl, ImVec2( mn.x + 4.0f, y + 2.0f ), r.group, kTextSecondary, 0.8f );
            dl->AddLine( ImVec2( mn.x, y + group_h - 2.0f ),
                         ImVec2( mn.x + text_w, y + group_h - 2.0f ), kLineWeak, 1.0f );
            y += group_h;
        } else if( y + row_h > mn.y + h ) {
            break;
        }
        const ImVec2 bmin( mn.x, y );
        const ImVec2 bmax( mn.x + text_w, y + row_h );
        const float right_w = r.right.empty() ? 0.0f :
                              text_width( r.right.c_str(), S ) + 8.0f;
        ImGui::SetCursorScreenPos( ImVec2( mn.x, y ) );
        ImGui::PushID( 7300 + i );
        ImGui::InvisibleButton( "##listrow", ImVec2( text_w, row_h ) );
        const bool hovered = !blocked &&
                             ( ImGui::IsItemHovered( ImGuiHoveredFlags_DelayShort ) ||
                               rect_hovered( bmin, bmax ) );
        if( !blocked && ( ImGui::IsItemClicked() || rect_clicked( bmin, bmax ) ) ) {
            st().focus = focus_list;
            st().list_row = i;
            st().cat_sel[st().cat] = i;
            // The state badge is its own target: clicking it toggles the mutation
            // or bionic instead of only selecting the row (docs/39 §4.2).
            const bool on_badge = right_w > 0.0f && !r.right.empty() &&
                                  ImGui::GetIO().MousePos.x >= mn.x + text_w - right_w;
            if( on_badge && ( st().cat == cc_mutation || st().cat == cc_bionic ) ) {
                st().pending_activate = i;
            }
        }
        ImGui::PopID();
        if( hovered ) {
            st().hover_list = i;
            st().anchor_x[ov_list] = mn.x;
            st().anchor_y[ov_list] = y;
            st().anchor_w[ov_list] = text_w;
            st().anchor_h[ov_list] = row_h;
            dl->AddRectFilled( bmin, bmax, kHoverBg );
        }
        const bool sel = st().focus == focus_list && st().list_row == i;
        if( sel ) {
            st().anchor_x[ov_list] = mn.x;
            st().anchor_y[ov_list] = y;
            st().anchor_w[ov_list] = text_w;
            st().anchor_h[ov_list] = row_h;
            dl->AddRectFilled( bmin, bmax, kSelBg );
            dl->AddRectFilled( ImVec2( mn.x, y ), ImVec2( mn.x + 2.0f, y + row_h ), kAccent );
        }
        if( r.progress > 0.0f ) {
            // Row background = practice progress. Drawn above hover/selection so the
            // length reads on every row state; a 1px edge marks the boundary.
            const float pw = text_w * std::min( 1.0f, r.progress );
            dl->AddRectFilled( ImVec2( mn.x, y ), ImVec2( mn.x + pw, y + row_h ),
                               sel || hovered ? kProgressHot : kProgressIdle );
            dl->AddRectFilled( ImVec2( mn.x + pw - 1.0f, y ), ImVec2( mn.x + pw, y + row_h ),
                               kProgressEdge );
        }
        const float tag_w = r.tag.empty() ? 0.0f : text_width( r.tag.c_str(), S ) + 8.0f;
        text_ellipsized( dl, ImVec2( mn.x + 4.0f, y + 1.0f ), r.name,
                         r.color != 0 ? r.color : kTextL4,
                         mn.x + text_w - right_w - tag_w - ( mn.x + 4.0f ) - 8.0f, 1.0f );
        if( !r.tag.empty() ) {
            text_right( dl, mn.x + text_w - right_w, y + 1.0f, r.tag, kTextSecondary, 1.0f );
        }
        if( !r.right.empty() ) {
            text_right( dl, mn.x + text_w, y + 1.0f, r.right,
                        r.right_color != 0 ? r.right_color : kTextL4, 1.0f );
        }
        y += row_h;
        ++drawn;
    }

    // Always-reserved gutter: the column never changes width when a list grows
    // past the viewport (docs/25 §4.1).
    const float track_x = mn.x + w - 3.0f;
    const float track_top = mn.y + head_h;
    const float track_h = std::max( 1.0f, h - head_h );
    dl->AddRectFilled( ImVec2( track_x, track_top ), ImVec2( track_x + 3.0f, track_top + track_h ),
                       IM_COL32( 120, 118, 114, 20 ) );
    if( total > visible ) {
        const float thumb_h = std::max( 12.0f, track_h * visible / total );
        const float thumb_max = std::max( 1, total - visible );
        const float thumb_y = track_top + ( track_h - thumb_h ) * first / thumb_max;
        dl->AddRectFilled( ImVec2( track_x, thumb_y ),
                           ImVec2( track_x + 3.0f, thumb_y + thumb_h ),
                           IM_COL32( 120, 118, 114, 72 ) );
    }
    if( rows_out != nullptr ) {
        *rows_out = drawn;
    }
}

// ---------------------------------------------------------------- overlay --
// docs/25 §3.1. The overlay replaces the persistent detail pane: the same
// block describes a list row, a body part, a vitals slot or the identity bar,
// and sizes itself to the content (2 lines for a skill, 24 for a torso).
struct ov_line {
    std::string text;
    std::string value;   // right-aligned value; such a line never wraps
    ImU32 color = 0;     // 0 = default body colour
    float scale = 1.0f;
    float indent = 0.0f;
    bool rule = false;   // a hairline instead of text
};

void ov_text( std::vector<ov_line> &out, const std::string &t, ImU32 c = 0,
              float sc = 1.0f, float ind = 0.0f )
{
    ov_line l;
    l.text = t;
    l.color = c;
    l.scale = sc;
    l.indent = ind;
    out.push_back( l );
}

void ov_kv( std::vector<ov_line> &out, const std::string &k, const std::string &v,
            ImU32 label_color = 0 )
{
    ov_line l;
    l.text = k;
    l.value = v;
    l.color = label_color;
    out.push_back( l );
}

void ov_rule( std::vector<ov_line> &out )
{
    ov_line l;
    l.rule = true;
    out.push_back( l );
}

// Split a multi-paragraph description; the overlay wraps by width, so hard
// breaks have to be explicit or "a\nb" would be measured as one long line.
std::vector<std::string> split_paragraphs( const std::string &s )
{
    std::vector<std::string> out;
    size_t pos = 0;
    while( pos <= s.size() ) {
        const size_t nl = s.find( '\n', pos );
        const std::string seg = nl == std::string::npos ? s.substr( pos )
                                 : s.substr( pos, nl - pos );
        if( !seg.empty() ) {
            out.push_back( seg );
        }
        if( nl == std::string::npos ) {
            break;
        }
        pos = nl + 1;
    }
    return out;
}

std::vector<ov_line> ov_list_lines( Character &u, int cat_in, int row_in )
{
    std::vector<ov_line> out;
    const int cat = std::max( 0, std::min( cc_count - 1, cat_in ) );
    const std::vector<list_row> rows = build_rows( u, cat );
    if( row_in < 0 || row_in >= static_cast<int>( rows.size() ) ) {
        return out;
    }
    const list_row &r = rows[static_cast<size_t>( row_in )];
    ov_text( out, r.name, 0, 1.15f );
    std::string sub = ui_txt( category_ids()[static_cast<size_t>( cat )] );
    if( !r.detail_sub.empty() ) {
        sub += "\xef\xbc\x9a";
        sub += r.detail_sub;
    } else if( !r.right.empty() ) {
        sub += "\xef\xbc\x9a";
        sub += r.right;
    }
    ov_text( out, sub, kTextSecondary, 0.85f );
    if( !r.kv.empty() ) {
        ov_rule( out );
        // Vanilla proficiency window paints its field labels magenta
        // (proficiency_ui.cpp:191-226); the other categories keep the page's
        // neutral labels because their details do not copy a vanilla pane.
        const ImU32 label_c = cat == cc_prof ? nc_to_u32( c_magenta ) : 0;
        for( const std::pair<std::string, std::string> &p : r.kv ) {
            ov_kv( out, p.first, p.second, label_c );
        }
    }
    if( !r.extra.empty() ) {
        // One line per entry so the vanilla yellow/dark-gray/red states survive
        // wrapping; the heading keeps the magenta label used by the field block.
        ov_rule( out );
        ov_text( out, string_format( "%s:", _( "Leads to" ) ),
                 cat == cc_prof ? nc_to_u32( c_magenta ) : kTextSecondary, 0.9f );
        for( const std::string &line : r.extra ) {
            ov_text( out, "  " + line, 0, 0.95f );
        }
    }
    if( !r.warnings.empty() ) {
        // Activation blockers sit with the rest of the row's information, only
        // when something is actually missing (docs/39 §3).
        ov_rule( out );
        for( const std::string &w : r.warnings ) {
            ov_text( out, w, nc_to_u32( c_red ), 0.95f );
        }
    }
    if( !r.desc.empty() ) {
        ov_rule( out );
        for( const std::string &para : split_paragraphs( r.desc ) ) {
            ov_text( out, para );
        }
    }
    return out;
}

// Sub-part drill: the same vanilla bodymap data, but narrowed to one sub-part so
// coverage and protection are the sub-part figures rather than the parent average.
std::vector<ov_line> ov_subpart_lines( Character &u, const part_row &r, int sel )
{
    std::vector<ov_line> out;
    const std::vector<sub_bodypart_id> subs = part_sub_parts( r.id );
    if( subs.empty() ) {
        return out;
    }
    const int idx = std::max( 0, std::min( sel, static_cast<int>( subs.size() ) - 1 ) );
    const sub_bodypart_id &sbp = subs[static_cast<size_t>( idx )];
    bodygraph_info info;
    std::set<sub_bodypart_id> one;
    one.emplace( sbp );
    u.worn.prepare_bodymap_info( info, r.id, one, u );

    ov_text( out, string_format( ui_txt( "Sub part %d/%d" ), idx + 1,
                                 static_cast<int>( subs.size() ) ), kTextSecondary, 0.85f );
    ov_text( out, color_tagless( sbp->name.translated() ), 0, 1.15f );
    ov_rule( out );
    ov_kv( out, ui_txt( "Condition" ),
           string_format( "%d / %d (%d%%)", info.part_hp_cur, info.part_hp_max,
                          info.part_hp_max > 0 ? info.part_hp_cur * 100 / info.part_hp_max : 0 ) );
    ov_kv( out, ui_txt( "Encumbrance" ), string_format( "%d", info.total_encumbrance ) );
    ov_kv( out, ui_txt( "Coverage" ), string_format( "%d%%", info.avg_coverage ) );
    ov_kv( out, ui_txt( "Wetness" ),
           string_format( "%d%%", static_cast<int>( info.wetness * 100.0f ) ) );
    ov_kv( out, ui_txt( "Body temp" ), color_tagless( info.temp_approx ) );

    bool any_prot = false;
    for( const damage_type &dt : damage_type::get_all() ) {
        if( info.best_case.type_resist( dt.id ) > 1.0f ) {
            any_prot = true;
            break;
        }
    }
    if( any_prot ) {
        ov_rule( out );
        ov_text( out, ui_txt( "Protection" ), kTextSecondary, 0.9f );
        ov_kv( out, ui_txt( "Type" ),
               colorize( ui_txt( "Worst" ), c_red ) + "   " +
               colorize( ui_txt( "Median" ), c_yellow ) + "   " +
               colorize( ui_txt( "Best" ), c_light_green ) );
        for( const damage_type &dt : damage_type::get_all() ) {
            const float best = info.best_case.type_resist( dt.id );
            if( best <= 1.0f ) {
                continue;
            }
            const std::string label = uppercase_first_letter( dt.name.translated() );
            if( dt.env ) {
                ov_kv( out, label, colorize( string_format( "%.2f", best ), c_white ) );
            } else {
                ov_kv( out, label,
                       colorize( string_format( "%.1f", info.worst_case.type_resist( dt.id ) ), c_red ) +
                       "   " +
                       colorize( string_format( "%.1f", info.median_case.type_resist( dt.id ) ), c_yellow ) +
                       "   " +
                       colorize( string_format( "%.1f", best ), c_light_green ) );
            }
        }
    }
    ov_rule( out );
    ov_text( out, ui_txt( "Left returns to the body part" ), kTextSecondary, 0.85f );
    return out;
}

// Vanilla @ → encumbrance tab: "Balance score: 1.00 (85%)", colored by the same
// four tiers as player_display.cpp:201-226.  Effects with the global/local
// limb-score flags are folded into the current score first; the percentage is
// relative to the part maximum, so 100% is the uninjured value.
std::string limb_score_value( Character &u, const bodypart &part, const limb_score &sc,
                              float max_score )
{
    if( max_score <= 0.0f ) {
        return std::string();
    }
    float cur = part.get_limb_score( u, sc.getId() );
    for( const effect &eff : u.get_effects_with_flag( flag_EFFECT_LIMB_SCORE_MOD ) ) {
        cur *= eff.get_limb_score_mod( sc.getId(), u.resists_effect( eff ) );
    }
    if( u.has_flag( flag_EFFECT_LIMB_SCORE_MOD_LOCAL ) ) {
        for( const effect &local : u.get_effects_from_bp( part.get_id() ) ) {
            if( local.has_flag( flag_EFFECT_LIMB_SCORE_MOD_LOCAL ) ) {
                cur *= local.get_limb_score_mod( sc.getId(), u.resists_effect( local ) );
            }
        }
    }
    nc_color col = c_white;
    if( cur < max_score * 0.25f ) {
        col = c_brown;
    } else if( cur < max_score * 0.5f ) {
        col = c_light_red;
    } else if( cur < max_score * 0.8f ) {
        col = c_yellow;
    }
    return colorize( string_format( "%.2f (%.0f%%)", cur, 100.0f * cur / max_score ), col );
}

std::vector<ov_line> ov_body_lines( Character &u )
{
    std::vector<ov_line> out;
    int extra_count = 0;
    int extra_worst = 0;
    const std::vector<part_row> rows = build_parts( u, &extra_count, &extra_worst );
    if( st().ov_row < 0 || rows.empty() ) {
        return out;
    }
    if( st().ov_row >= static_cast<int>( rows.size() ) ) {
        // The "Other parts" row has no bodygraph entry of its own; describe what it
        // folds away instead of leaving the pane empty.
        ov_text( out, ui_txt( "Other parts" ), 0, 1.15f );
        ov_rule( out );
        for( const bodypart_id &bp : u.get_all_body_parts() ) {
            if( bp->main_part != bp.id() ) {
                continue;
            }
            const bool core = std::any_of( rows.begin(), rows.end(), [&]( const part_row & pr ) {
                return pr.id == bp;
            } );
            if( core ) {
                continue;
            }
            const int hp_max = std::max( 1, u.get_part_hp_max( bp ) );
            ov_kv( out, color_tagless( body_part_name_as_heading( bp, 1 ) ),
                   string_format( "%d / %d", u.get_part_hp_cur( bp ), hp_max ) );
        }
        return out;
    }
    const part_row &r = rows[static_cast<size_t>( st().ov_row )];
    if( st().focus == focus_sub && !part_sub_parts( r.id ).empty() ) {
        return ov_subpart_lines( u, r, st().sub_sel );
    }
    ov_text( out, r.label, 0, 1.15f );

    // Same source as the vanilla body status page: outfit::prepare_bodymap_info
    // fills health, wetness, temperature, coverage, encumbrance, worn list and
    // the worst/median/best protection table in one pass. Reading it here is what
    // keeps the numbers identical to `@` → body status instead of an approximation.
    bodygraph_info info;
    std::set<sub_bodypart_id> sub_parts;
    for( const sub_bodypart_str_id &sbp : r.id->sub_parts ) {
        if( !sbp->secondary ) {
            sub_parts.emplace( sbp.id() );
        }
    }
    u.worn.prepare_bodymap_info( info, r.id, sub_parts, u );

    ov_rule( out );
    ov_kv( out, ui_txt( "Condition" ),
           string_format( "%d / %d (%d%%)", info.part_hp_cur, info.part_hp_max,
                          info.part_hp_max > 0 ? info.part_hp_cur * 100 / info.part_hp_max : 0 ) );
    ov_kv( out, ui_txt( "Encumbrance" ), string_format( "%d", info.total_encumbrance ) );
    if( r.layer > 0 ) {
        ov_kv( out, ui_txt( "Layer penalty" ), string_format( "%d", r.layer ) );
    }
    ov_kv( out, ui_txt( "Coverage" ), string_format( "%d%%", info.avg_coverage ) );
    ov_kv( out, ui_txt( "Wetness" ),
           string_format( "%d%%", static_cast<int>( info.wetness * 100.0f ) ) );
    ov_kv( out, ui_txt( "Warmth" ), string_format( "%+d", r.warmth ) );
    ov_kv( out, ui_txt( "Body temp" ), color_tagless( info.temp_approx ) );

    // Same first line as the vanilla encumbrance tab: the part's own warning text.
    const std::string enc_text = encumb_text( r.id );
    if( !enc_text.empty() ) {
        ov_rule( out );
        ov_text( out, string_format( ui_txt( "Encumbrance effects: %s" ), enc_text ),
                 nc_to_u32( c_magenta ), 0.9f );
    }

    // Part effects: bite / bleed / infected / mending and anything a mod adds.
    bool any_effect = false;
    for( const effect &eff : info.effects ) {
        if( !eff.get_id()->is_show_in_info() ) {
            continue;
        }
        if( !any_effect ) {
            ov_rule( out );
            ov_text( out, ui_txt( "Effects" ), kTextSecondary, 0.9f );
            any_effect = true;
        }
        ov_text( out, color_tagless( eff.disp_name() ), kTextL4, 0.9f, 10.0f );
    }

    // Layer breakdown: which item contributes how much, in wear order. This used
    // to live in a four-row block under the table, where the first item name was
    // already cut (docs/25 §5); it belongs with the part it describes.
    std::vector<item *> worn;
    u.worn.inv_dump_all( worn );
    std::vector<item *> covering;
    for( item *it : worn ) {
        if( it != nullptr && it->covers( r.id ) ) {
            covering.push_back( it );
        }
    }
    std::sort( covering.begin(), covering.end(), [&]( const item * a, const item * b ) {
        const std::vector<layer_level> la = a->get_layer( r.id );
        const std::vector<layer_level> lb = b->get_layer( r.id );
        const int va = la.empty() ? 0 : static_cast<int>( la.front() );
        const int vb = lb.empty() ? 0 : static_cast<int>( lb.front() );
        return va < vb;
    } );
    ov_rule( out );
    ov_text( out, string_format( "%s (%d)", ui_txt( "Layers" ),
                                 static_cast<int>( covering.size() ) ), kTextSecondary, 0.9f );
    for( item *it : covering ) {
        const std::vector<layer_level> layers = it->get_layer( r.id );
        const std::string layer_name = layers.empty() ? "-" : item::layer_to_string( layers.front() );
        const int enc = it->get_encumber( u, r.id );
        std::string line = color_tagless( layer_name );
        line += "  ";
        line += color_tagless( it->display_name() );
        if( enc != 0 ) {
            line += string_format( "  +%d", enc );
        }
        // Coverage: the other parts this same item also sits on, first glyph each.
        std::string others;
        int cnt = 0;
        for( const bodypart_id &bp : u.get_all_body_parts() ) {
            if( bp == r.id || !it->covers( bp ) ) {
                continue;
            }
            if( cnt >= 3 ) {
                others += "...";
                break;
            }
            others += first_glyph( color_tagless( body_part_name_as_heading( bp, 1 ) ) );
            ++cnt;
        }
        if( !others.empty() ) {
            line += "  ";
            line += others;
        }
        ov_text( out, line, kTextL4, 0.9f, 10.0f );
    }
    const int items_part = std::max( 0, r.enc - r.layer );
    ov_text( out, string_format( "%s %d + %s %d = %d", ui_txt( "Items" ), items_part,
                                 ui_txt( "Layer penalty" ), r.layer, r.enc ), kTextSecondary, 0.85f );

    // Protection table: 11 damage types x worst / median / best, exactly the rows
    // the body status page prints (it hides types whose best case is <= 1).
    bool any_prot = false;
    for( const damage_type &dt : damage_type::get_all() ) {
        if( info.best_case.type_resist( dt.id ) > 1.0f ) {
            any_prot = true;
            break;
        }
    }
    if( any_prot ) {
        ov_rule( out );
        ov_text( out, ui_txt( "Protection" ), kTextSecondary, 0.9f );
        // Same legend colours as the original body status page (bodygraph.cpp:557):
        // worst red, median yellow, best light green. The values are markup so the
        // pane renderer can colour each number separately.
        ov_kv( out, ui_txt( "Type" ),
               colorize( ui_txt( "Worst" ), c_red ) + "   " +
               colorize( ui_txt( "Median" ), c_yellow ) + "   " +
               colorize( ui_txt( "Best" ), c_light_green ) );
        for( const damage_type &dt : damage_type::get_all() ) {
            const float best = info.best_case.type_resist( dt.id );
            if( best <= 1.0f ) {
                continue;
            }
            const std::string label = uppercase_first_letter( dt.name.translated() );
            if( dt.env ) {
                ov_kv( out, label, colorize( string_format( "%.2f", best ), c_white ) );
            } else {
                ov_kv( out, label,
                       colorize( string_format( "%.1f", info.worst_case.type_resist( dt.id ) ), c_red ) +
                       "   " +
                       colorize( string_format( "%.1f", info.median_case.type_resist( dt.id ) ), c_yellow ) +
                       "   " +
                       colorize( string_format( "%.1f", best ), c_light_green ) );
            }
        }
    }

    // Limb scores: the six abilities the medical page reports with injury tiers.
    // A wound below the part maximum is a percentage loss, not a separate stat.
    const bodypart *bp = u.get_part( r.id );
    if( bp != nullptr ) {
        bool any_score = false;
        for( const limb_score &sc : limb_score::get_all() ) {
            if( !r.id->has_limb_score( sc.getId() ) ) {
                continue;
            }
            if( !any_score ) {
                ov_rule( out );
                ov_text( out, ui_txt( "Limb scores" ), kTextSecondary, 0.9f );
                any_score = true;
            }
            const float max_score = r.id->get_limb_score( sc.getId() );
            const std::string val = limb_score_value( u, *bp, sc, max_score );
            ov_line l;
            l.text = sc.name().translated();
            l.value = val;
            out.push_back( l );
        }
        // Derived modifiers (move cost, dodge, block, ...) that use this limb score.
        bool any_mod = false;
        for( const character_modifier &mod : character_modifier::get_all() ) {
            bool uses = false;
            for( const auto &sc : mod.use_limb_scores() ) {
                if( !sc.first.is_null() && r.id->has_limb_score( sc.first ) ) {
                    uses = true;
                    break;
                }
            }
            if( !uses ) {
                continue;
            }
            if( !any_mod ) {
                ov_rule( out );
                ov_text( out, ui_txt( "Derived" ), kTextSecondary, 0.9f );
                any_mod = true;
            }
            ov_kv( out, mod.description().translated(),
                   string_format( "%s%.2f", mod.mod_type_str(), mod.modifier( u ) ) );
        }
    }

    // Sub parts: the vanilla page reaches these through a nested graph. We list
    // them so the player knows what the part is made of; the protection table
    // above is already averaged over them.
    std::string subs;
    for( const sub_bodypart_str_id &sbp : r.id->sub_parts ) {
        if( sbp->secondary ) {
            continue;
        }
        if( !subs.empty() ) {
            subs += "  ";
        }
        subs += sbp->name.translated();
    }
    if( !subs.empty() ) {
        ov_rule( out );
        ov_text( out, ui_txt( "Sub parts" ), kTextSecondary, 0.9f );
        ov_text( out, subs, kTextL4, 0.9f, 10.0f );
    }
    return out;
}

// Vanilla morale screen (morale.cpp:634-690) lists every active source with its
// percentage contribution, positives first; the archive tooltip reuses that list.
std::vector<ov_line> ov_morale_lines( Character &u )
{
    std::vector<ov_line> out;
    ov_text( out, ui_txt( "Morale" ), 0, 1.15f );
    ov_rule( out );
    std::vector<std::pair<std::string, int>> sources;
    sources = u.morale->get_morale_source_lines();
    if( sources.empty() ) {
        ov_text( out, _( "Nothing affects your morale" ), kTextSecondary, 0.9f );
        return out;
    }
    for( const std::pair<std::string, int> &src : sources ) {
        ov_line l;
        l.text = src.first;
        l.value = colorize( string_format( "%+d%%", src.second ),
                            src.second >= 0 ? c_green : c_light_red );
        out.push_back( l );
    }
    ov_rule( out );
    // Same totals and penalties the vanilla morale page prints
    // (morale.cpp:691-744, character_morale.cpp:216-233).
    const int positive = u.morale->get_total_positive_value();
    const int negative = u.morale->get_total_negative_value();
    ov_kv( out, ui_txt( "Total positive morale" ), string_format( "%+d", positive ) );
    ov_kv( out, ui_txt( "Total negative morale" ), string_format( "%+d", -negative ) );
    int equilibrium = u.calc_focus_equilibrium();
    int sleepiness_penalty = 0;
    const int sleepiness_cap = u.focus_equilibrium_sleepiness_cap( equilibrium );
    if( sleepiness_cap < equilibrium ) {
        sleepiness_penalty = equilibrium - sleepiness_cap;
        equilibrium = sleepiness_cap;
    }
    int pain_penalty = 0;
    if( u.get_perceived_pain() && !u.has_trait( trait_CENOBITE ) ) {
        pain_penalty = u.calc_focus_equilibrium( true ) - equilibrium - sleepiness_penalty;
    }
    ov_rule( out );
    ov_kv( out, ui_txt( "Total" ), string_format( "%d", u.get_morale_level() ) );
    if( pain_penalty != 0 ) {
        ov_kv( out, ui_txt( "Pain level" ), string_format( "%+d", -pain_penalty ) );
    }
    if( sleepiness_penalty != 0 ) {
        ov_kv( out, ui_txt( "Sleepiness level" ), string_format( "%+d", -sleepiness_penalty ) );
    }
    ov_kv( out, ui_txt( "Focus trends towards" ), string_format( "%d", equilibrium ) );
    return out;
}

// The five vanilla stats-tab explanation panels (player_display.cpp:535-568),
// shown when the matching archive row is hovered. Values stay whatever the
// original prints: a band word for weight, the health phrase, height/age
// strings, and the blood type with its Rh factor.
std::vector<ov_line> ov_profile_lines( Character &u, int which )
{
    std::vector<ov_line> out;
    switch( which ) {
        case 0:
            ov_text( out, ui_txt( "Your weight is a general indicator of how much fat your body "
                                  "has stored up, which in turn shows how prepared you are to "
                                  "survive for a time without food. Having too much, or too "
                                  "little, can be unhealthy." ) );
            ov_text( out, color_tagless( display::weight_long_description( u ) ), kTextSecondary, 0.92f );
            break;
        case 1:
            ov_text( out, ui_txt( "How healthy you feel. Exercise, vitamins, sleep and not "
                                  "ingesting poison will increase this over time." ) );
            ov_kv( out, ui_txt( "Lifestyle" ), color_tagless( display::health_string( u ) ) );
            break;
        case 2:
            ov_text( out, ui_txt( "Your height. Simply how tall you are." ) );
            ov_kv( out, ui_txt( "Height" ), color_tagless( u.height_string() ) );
            break;
        case 3:
            ov_text( out, ui_txt( "This is how old you are." ) );
            ov_kv( out, ui_txt( "Age" ), color_tagless( u.age_string() ) );
            break;
        case 4:
            ov_text( out, ui_txt( "This is your blood type and Rh factor." ) );
            ov_kv( out, ui_txt( "Blood type" ),
                   color_tagless( io::enum_to_string( u.my_blood_type ) ) );
            ov_kv( out, ui_txt( "Rh factor" ),
                   u.blood_rh_factor ? ui_txt( "positive (+)" ) : ui_txt( "negative (-)" ) );
            break;
        default:
            break;
    }
    return out;
}

std::vector<ov_line> ov_vital_lines( Character &u, int row_in )
{
    std::vector<ov_line> out;
    const std::vector<part_row> rows = build_parts( u, nullptr, nullptr );
    int extra_count = 0;
    int extra_worst = 0;
    build_parts( u, &extra_count, &extra_worst );
    // Built with the widest label form so the tooltip never depends on the strip's
    // current size tier: it is a fixed reading surface, not a responsive cell.
    const std::vector<vitals_slot> slots = build_vitals( u, rows, extra_count, extra_worst,
            true, true );
    if( row_in < 0 || row_in >= static_cast<int>( slots.size() ) ) {
        return out;
    }
    const int idx = row_in;
    const vitals_slot &s = slots[static_cast<size_t>( idx )];
    ov_text( out, s.label, 0, 1.15f );
    ov_rule( out );

    switch( idx ) {
        case 0:
        case 1:
        case 2: {
            // Passed as literals, not through a const char* table: the translation
            // lookup is by exact msgid, and a pointer indirection hides the text
            // from both the extractor and the catalogue (this is why these three
            // used to render in English).
            if( idx == 0 ) {
                ov_text( out, ui_txt( "Strength affects your melee damage, the amount of weight you "
                                      "can carry, your total HP, your resistance to many diseases, and "
                                      "the effectiveness of actions which require brute force." ) );
            } else if( idx == 1 ) {
                ov_text( out, ui_txt( "Dexterity affects your chance to hit in melee combat, helps "
                                      "you steady your gun for ranged combat, and enhances many "
                                      "actions that require finesse." ) );
            } else {
                ov_text( out, ui_txt( "Intelligence is less important in most situations, but it is "
                                      "vital for more complex tasks like electronics crafting. It also "
                                      "affects how much skill you can pick up from reading a book." ) );
            }
            ov_rule( out );
            if( idx == 0 ) {
                ov_kv( out, ui_txt( "Current" ), string_format( "%d", u.get_str() ) );
                ov_kv( out, ui_txt( "Base" ), string_format( "%d", u.get_str_base() ) );
                ov_kv( out, ui_txt( "Base HP" ),
                       string_format( "%d", u.get_part_hp_max( u.get_root_body_part() ) ) );
                ov_kv( out, ui_txt( "Carry weight" ),
                       string_format( "%.1f", convert_weight( u.weight_capacity() ) ) );
                ov_kv( out, ui_txt( "Bash damage" ),
                       string_format( "%.1f", u.bonus_damage( false ) ) );
            } else if( idx == 1 ) {
                ov_kv( out, ui_txt( "Current" ), string_format( "%d", u.get_dex() ) );
                ov_kv( out, ui_txt( "Base" ), string_format( "%d", u.get_dex_base() ) );
                ov_kv( out, ui_txt( "Melee to-hit bonus" ),
                       string_format( "%+.1f", u.get_melee_hit_base() ) );
                ov_kv( out, ui_txt( "Ranged penalty" ),
                       string_format( "%+d", -std::abs( u.ranged_dex_mod() ) ) );
                ov_kv( out, ui_txt( "Throwing penalty per dodge" ),
                       string_format( "%+d", u.throw_dispersion_per_dodge( false ) ) );
            } else {
                ov_kv( out, ui_txt( "Current" ), string_format( "%d", u.get_int() ) );
                ov_kv( out, ui_txt( "Base" ), string_format( "%d", u.get_int_base() ) );
                ov_kv( out, ui_txt( "Read times" ), string_format( "%d%%", u.read_speed() ) );
                ov_kv( out, ui_txt( "Crafting bonus" ), string_format( "%d%%", u.get_int() ) );
            }
            break;
        }
        case 3: {
            ov_text( out, ui_txt( "Perception is the most important stat for ranged combat. It's also "
                                  "used for detecting traps and other things of interest." ) );
            ov_rule( out );
            ov_kv( out, ui_txt( "Current" ), string_format( "%d", u.get_per() ) );
            ov_kv( out, ui_txt( "Base" ), string_format( "%d", u.get_per_base() ) );
            ov_kv( out, ui_txt( "Trap detection level" ), string_format( "%d", u.get_per() ) );
            if( u.ranged_per_mod() > 0 ) {
                ov_kv( out, ui_txt( "Aiming penalty" ),
                       string_format( "%+d", -u.ranged_per_mod() ) );
            }
            break;
        }
        case 4: {
            // Mirror of the vanilla speed page: speed and move cost are separate
            // totals with separate source lists, marked S and M exactly as the
            // game marks them. Base move cost is the *result* of the M list, so
            // showing 600 without its sources is what looked unexplained.
            float movecost = 100.0f;
            const std::vector<run_cost_effect> run_effects = u.run_cost_effects( movecost );
            ov_kv( out, ui_txt( "Current speed" ), string_format( "%d", u.get_speed() ) );
            ov_kv( out, ui_txt( "Base move cost" ),
                   string_format( "%d", static_cast<int>( movecost ) ) );
            ov_rule( out );

            std::map<std::string, int> speed_effects;
            for( const effect &elem : u.get_effects() ) {
                const bool reduced = u.resists_effect( elem );
                const int adjust = elem.get_mod( "SPEED", reduced );
                if( adjust != 0 ) {
                    speed_effects[elem.get_speed_name()] += adjust;
                }
            }
            bool any_speed = false;
            const auto add_speed = [&]( const std::string & name, int val ) {
                if( val == 0 ) {
                    return;
                }
                if( !any_speed ) {
                    ov_text( out, ui_txt( "Speed sources" ), kTextSecondary, 0.9f );
                    any_speed = true;
                }
                ov_kv( out, string_format( "S  %s", color_tagless( name ) ),
                       string_format( "%+d", val ) );
            };
            for( const std::pair<const std::string, int> &eff : speed_effects ) {
                add_speed( eff.first, eff.second );
            }
            for( const speed_bonus_effect &eff : u.get_speed_bonus_effects() ) {
                // The effect list already covers same-named entries; adding both
                // would double-count the same bonus.
                if( speed_effects.find( eff.description ) != speed_effects.end() ) {
                    continue;
                }
                add_speed( eff.description, eff.bonus );
            }

            bool any_move = false;
            for( const run_cost_effect &eff : run_effects ) {
                const int percent = static_cast<int>( std::trunc( eff.times * 100.0f - 100.0f ) );
                const int constant = static_cast<int>( std::trunc( eff.plus ) );
                if( ( eff.times != 1.0f && percent == 0 ) || ( eff.plus != 0.0f && constant == 0 ) ) {
                    continue;   // negligible, same rule as the vanilla page
                }
                if( !any_move ) {
                    ov_text( out, ui_txt( "Move cost sources" ), kTextSecondary, 0.9f );
                    any_move = true;
                }
                if( percent != 0 ) {
                    ov_kv( out, string_format( "M  %s", color_tagless( eff.description ) ),
                           string_format( "%+d%%", percent ) );
                } else {
                    ov_kv( out, string_format( "M  %s", color_tagless( eff.description ) ),
                           string_format( "%+d", constant ) );
                }
            }
            if( !any_speed && !any_move ) {
                ov_text( out, ui_txt( "No modifier" ), kTextSecondary, 0.9f );
            }
            break;
        }
        case 5: {
            ov_kv( out, ui_txt( "Perceived pain" ), string_format( "%d", u.get_perceived_pain() ) );
            ov_kv( out, ui_txt( "Level" ), color_tagless( display::pain_text_color( u ).first ) );
            const stat_mod pen = u.read_pain_penalty();
            ov_rule( out );
            ov_text( out, ui_txt( "Penalties" ), kTextSecondary, 0.9f );
            if( pen.strength > 0 ) {
                ov_kv( out, ui_txt( "Strength" ), string_format( "-%d", pen.strength ) );
            }
            if( pen.dexterity > 0 ) {
                ov_kv( out, ui_txt( "Dexterity" ), string_format( "-%d", pen.dexterity ) );
            }
            if( pen.intelligence > 0 ) {
                ov_kv( out, ui_txt( "Intelligence" ), string_format( "-%d", pen.intelligence ) );
            }
            if( pen.perception > 0 ) {
                ov_kv( out, ui_txt( "Perception" ), string_format( "-%d", pen.perception ) );
            }
            if( pen.speed > 0 ) {
                ov_kv( out, ui_txt( "Speed" ), string_format( "-%d%%", pen.speed ) );
            }
            if( pen.strength + pen.dexterity + pen.intelligence + pen.perception + pen.speed == 0 ) {
                ov_text( out, ui_txt( "No penalty yet" ), kTextSecondary, 0.9f );
            }
            break;
        }
        case 6: {
            // The twelve per-part HP numbers are already the body table's condition
            // column; repeating them here made a 17-line tooltip out of 12 lines of
            // duplicates (docs/25 §4.1).
            ov_kv( out, ui_txt( "Total" ), string_format( "%d / %d", u.get_hp(), u.get_hp_max() ) );
            const part_row *lowest = nullptr;
            for( const part_row &pr : rows ) {
                if( pr.hp >= pr.hp_max ) {
                    continue;
                }
                if( lowest == nullptr || pr.hp * lowest->hp_max < lowest->hp * pr.hp_max ) {
                    lowest = &pr;
                }
            }
            if( lowest != nullptr ) {
                ov_kv( out, ui_txt( "Lowest part" ),
                       string_format( "%s %d/%d", lowest->label, lowest->hp, lowest->hp_max ) );
            }
            break;
        }
        case 7: {
            int total = 0;
            const part_row *worst = nullptr;
            for( const part_row &pr : rows ) {
                total += pr.enc;
                if( pr.enc > 0 && ( worst == nullptr || pr.enc > worst->enc ) ) {
                    worst = &pr;
                }
            }
            ov_kv( out, ui_txt( "Total" ), string_format( "%d", total ) );
            if( worst != nullptr ) {
                ov_kv( out, ui_txt( "Most encumbered" ),
                       string_format( "%s %d", worst->label, worst->enc ) );
            }
            break;
        }
        case 8:
            ov_kv( out, ui_txt( "Current" ), string_format( "%d", u.get_stamina() ) );
            ov_kv( out, ui_txt( "Maximum" ), string_format( "%d", u.get_stamina_max() ) );
            break;
        case 9:
            ov_kv( out, ui_txt( "Level" ), string_format( "%d", u.get_hunger() ) );
            ov_kv( out, ui_txt( "Status" ), color_tagless( display::hunger_text_color( u ).first ) );
            break;
        case 10:
            ov_kv( out, ui_txt( "Level" ), string_format( "%d", u.get_thirst() ) );
            ov_kv( out, ui_txt( "Status" ), color_tagless( display::thirst_text_color( u ).first ) );
            break;
        case 11: {
            const double carried = convert_weight( u.weight_carried() );
            const double capacity = std::max( 0.1, convert_weight( u.weight_capacity() ) );
            ov_kv( out, ui_txt( "Carried" ), string_format( "%.1f", carried ) );
            ov_kv( out, ui_txt( "Capacity" ), string_format( "%.1f", capacity ) );
            ov_kv( out, ui_txt( "Remaining" ),
                   string_format( "%.1f", std::max( 0.0, capacity - carried ) ) );
            if( carried > capacity ) {
                ov_rule( out );
                ov_text( out, ui_txt( "Over capacity: speed is reduced until the load drops." ),
                         kTextL4, 0.9f );
            }
            break;
        }
        case 12: {
            ov_kv( out, ui_txt( "Stored" ),
                   string_format( "%d kJ", static_cast<int>( units::to_kilojoule( u.get_power_level() ) ) ) );
            ov_kv( out, ui_txt( "Capacity" ),
                   string_format( "%d kJ", static_cast<int>( units::to_kilojoule( u.get_max_power_level() ) ) ) );
            break;
        }
        default:
            ov_kv( out, ui_txt( "Current" ), s.value );
            break;
    }
    return out;
}

[[maybe_unused]] std::vector<ov_line> ov_identity_lines( Character &u )
{
    std::vector<ov_line> out;
    ov_text( out, u.get_name(), 0, 1.15f );
    const std::string prof = color_tagless( u.disp_profession() );
    std::string sub = u.male ? _( "Male" ) : _( "Female" );
    if( !prof.empty() ) {
        sub += "\xef\xbc\x8c";   // full-width comma: no middle dot as a separator
        sub += prof;
    }
    ov_text( out, sub, kTextSecondary, 0.85f );
    ov_rule( out );
    ov_kv( out, ui_txt( "Morale" ), string_format( "%d", u.get_morale_level() ) );
    return out;
}

std::vector<ov_line> build_overlay_lines( Character &u )
{
    char_state &s = st();
    if( s.ov_target == ov_list && s.ov_cat >= 0 ) {
        return ov_list_lines( u, s.ov_cat, s.ov_row );
    }
    return ov_body_lines( u );
}

// A laid-out line: wrapped pieces are already split, so drawing is a plain walk.
struct ov_laid {
    std::string text;
    std::string value;
    ImU32 color = 0;
    float scale = 1.0f;
    float indent = 0.0f;
    bool rule = false;
    bool value_cont = false;   // wrapped continuation of a long key/value
};

// Game strings carry <color_x>…</color>; the plain wrapper counted the tags as
// glyphs, so it broke lines inside a tag and the pane printed the tag literally.
std::vector<std::string> wrap_markup( const std::string &s, float width, float size )
{
    std::vector<std::string> lines;
    std::string line;
    std::string open;
    float used = 0.0f;
    const auto flush = [&]() {
        if( !open.empty() ) {
            line += "</color>";
        }
        lines.push_back( line );
        line = open;
        used = 0.0f;
    };
    size_t i = 0;
    while( i < s.size() ) {
        if( s[i] == '<' ) {
            const size_t end = s.find( '>', i );
            if( end == std::string::npos ) {
                line += s.substr( i );
                break;
            }
            const std::string tag = s.substr( i, end - i + 1 );
            line += tag;
            if( tag == "</color>" ) {
                open.clear();
            } else if( tag.compare( 0, 7, "<color_" ) == 0 ) {
                open = tag;
            }
            i = end + 1;
            continue;
        }
        const size_t end = s.find( '<', i );
        const std::string text = s.substr( i, ( end == std::string::npos ? s.size() : end ) - i );
        // CJK has no spaces: break per character, keep ASCII words whole.
        std::vector<std::string> units;
        size_t p = 0;
        while( p < text.size() ) {
            const unsigned char c = static_cast<unsigned char>( text[p] );
            if( c == ' ' ) {
                units.emplace_back( 1, ' ' );
                ++p;
                continue;
            }
            if( c < 0x80 ) {
                size_t q = p;
                while( q < text.size() && text[q] != ' ' &&
                       static_cast<unsigned char>( text[q] ) < 0x80 ) {
                    ++q;
                }
                units.push_back( text.substr( p, q - p ) );
                p = q;
                continue;
            }
            size_t len = 1;
            if( c >= 0xF0 ) {
                len = 4;
            } else if( c >= 0xE0 ) {
                len = 3;
            } else if( c >= 0xC0 ) {
                len = 2;
            }
            units.push_back( text.substr( p, len ) );
            p += len;
        }
        for( const std::string &unit : units ) {
            const float unit_w = text_width( unit.c_str(), size );
            if( used + unit_w > width && used > 0.0f ) {
                flush();
                if( unit == " " ) {
                    continue;
                }
            }
            line += unit;
            used += unit_w;
        }
        i = end == std::string::npos ? s.size() : end;
    }
    if( !line.empty() || lines.empty() ) {
        if( !open.empty() ) {
            line += "</color>";
        }
        lines.push_back( line );
    }
    return lines;
}
std::vector<ov_laid> layout_overlay( const std::vector<ov_line> &src, float text_w )
{
    std::vector<ov_laid> out;
    for( const ov_line &l : src ) {
        if( l.rule ) {
            ov_laid laid;
            laid.rule = true;
            out.push_back( laid );
            continue;
        }
        const float size = ImGui::GetFontSize() * l.scale;
        if( !l.value.empty() ) {
            const float avail = std::max( 40.0f, text_w - l.indent );
            const float label_w = markup_width( l.text, size );
            const float value_w = markup_width( l.value, size );
            if( label_w + 24.0f + value_w <= avail ) {
                ov_laid laid;
                laid.text = l.text;
                laid.value = l.value;
                laid.color = l.color;
                laid.scale = l.scale;
                laid.indent = l.indent;
                out.push_back( laid );
                continue;
            }
            // Long values (proficiency "Leads to" lists, source chains) wrap:
            // the label keeps its own line, the value continues underneath.
            // Markup is dropped here; only plain values grow this long.
            ov_laid head;
            head.text = l.text;
            head.color = l.color;
            head.scale = l.scale;
            head.indent = l.indent;
            out.push_back( head );
            for( const std::string &piece : wrap_text( color_tagless( l.value ),
                    avail - 8.0f, size ) ) {
                ov_laid cont;
                cont.value_cont = true;
                cont.text = piece;
                cont.color = kTextL4;
                cont.scale = l.scale;
                cont.indent = l.indent + 8.0f;
                out.push_back( cont );
            }
            continue;
        }
        for( const std::string &piece : wrap_markup( l.text, std::max( 40.0f, text_w - l.indent ),
                size ) ) {
            ov_laid laid;
            laid.text = piece;
            laid.color = l.color;
            laid.scale = l.scale;
            laid.indent = l.indent;
            out.push_back( laid );
        }
    }
    return out;
}

void update_detail()
{
    char_state &s = st();
    if( s.use_open ) {
        return;
    }
    // The middle pane is flanked by the list and the body table: the list
    // selection writes its detail here instead of
    // opening a tooltip; the body selection switches the pane back to the body
    // dossier. Category focus keeps the last target so moving through the
    // category column does not blank the pane.
    int target = s.ov_target;
    int cat = s.ov_cat;
    int row = s.ov_row;
    if( s.focus == focus_list ) {
        target = ov_list;
        cat = s.cat;
        row = s.list_row;
    } else if( s.focus == focus_body || s.focus == focus_sub ) {
        target = ov_body;
        cat = -1;
        row = s.body_row;
    }
    if( target != s.ov_target || cat != s.ov_cat || row != s.ov_row ) {
        s.ov_scroll = 0;
    }
    s.ov_target = target;
    s.ov_cat = cat;
    s.ov_row = row;
}

void draw_detail_panel( Character &u, const ImVec2 &mn, float w, float h )
{
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    dl->AddLine( ImVec2( mn.x - 4.0f, mn.y ), ImVec2( mn.x - 4.0f, mn.y + h ), kLineStrong,
                 1.0f );
    // The panel describes whatever is selected, so the target is resolved here,
    // after every column has reported its hover state for this frame.
    update_detail();
    const std::vector<ov_line> content = build_overlay_lines( u );
    if( content.empty() ) {
        text( dl, ImVec2( mn.x, mn.y + 4.0f ), ui_txt( "Select an item to view details" ),
              kTextSecondary, 0.85f );
        return;
    }
    const float pad = 4.0f;
    const float band_h = S * 1.5f;   // shared header band, rows start below it
    const float line_h = S * 1.42f;
    const float gutter = 6.0f;   // scrollbar lane, always reserved
    const float text_w = w - pad * 2.0f - gutter;
    const std::vector<ov_laid> laid = layout_overlay( content, text_w );
    const int total = static_cast<int>( laid.size() );
    const int visible = std::max( 1, static_cast<int>( ( h - band_h - pad * 2.0f ) / line_h ) );
    st().ov_visible = visible;
    st().ov_max_scroll = std::max( 0, total - visible );
    if( st().ov_scroll > st().ov_max_scroll ) {
        st().ov_scroll = st().ov_max_scroll;
    }
    // Wheel scrolls the pane from anywhere over it; no modifier, no focus needed.
    // Modal views (use menu, body status) own the wheel while they are open.
    if( !page_input_blocked() &&
        ImGui::IsMouseHoveringRect( mn, ImVec2( mn.x + w, mn.y + h ), false ) ) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if( wheel != 0.0f ) {
            st().ov_scroll = std::max( 0, std::min( st().ov_max_scroll,
                                                st().ov_scroll - static_cast<int>( wheel * 2.0f ) ) );
        }
    }
    float ty = mn.y + band_h + pad;
    const float bottom = mn.y + h - pad;
    int drawn = 0;
    dl->PushClipRect( ImVec2( mn.x, ty ), ImVec2( mn.x + w - gutter, bottom ), true );
    for( int i = st().ov_scroll; i < total && drawn < visible; ++i ) {
        const ov_laid &l = laid[static_cast<size_t>( i )];
        if( l.rule ) {
            dl->AddLine( ImVec2( mn.x, ty + 3.0f ), ImVec2( mn.x + w - gutter, ty + 3.0f ),
                         kLineWeak, 1.0f );
            ty += 7.0f;
            ++drawn;
            continue;
        }
        if( !l.value.empty() ) {
            text_markup( dl, ImVec2( mn.x + l.indent, ty ), l.text,
                         l.color != 0 ? l.color : kTextSecondary, 0.95f );
            text_markup_right( dl, mn.x + w - gutter, ty, l.value, kTextL4, 0.95f );
        } else if( l.value_cont ) {
            text( dl, ImVec2( mn.x + l.indent, ty ), l.text, kTextL4, l.scale );
        } else {
            // Game strings carry <color_x> markup even on single-column lines.
            text_markup( dl, ImVec2( mn.x + l.indent, ty ), l.text,
                         l.color != 0 ? l.color : kTextL4, l.scale );
        }
        ty += line_h * ( l.scale > 1.05f ? 1.25f : 1.0f );
        ++drawn;
        if( ty > bottom ) {
            break;
        }
    }
    dl->PopClipRect();
    if( st().ov_max_scroll > 0 ) {
        const float track_x = mn.x + w - 3.0f;
        const float track_top = mn.y + band_h + pad;
        const float track_h = std::max( 1.0f, h - band_h - pad * 2.0f );
        dl->AddRectFilled( ImVec2( track_x, track_top ), ImVec2( track_x + 3.0f,
                           track_top + track_h ), IM_COL32( 120, 118, 114, 26 ) );
        const float thumb_h = std::max( 12.0f, track_h * visible / std::max( 1, total ) );
        const float thumb_y = track_top + ( track_h - thumb_h ) * st().ov_scroll /
                              std::max( 1, st().ov_max_scroll );
        dl->AddRectFilled( ImVec2( track_x, thumb_y ), ImVec2( track_x + 3.0f, thumb_y + thumb_h ),
                           IM_COL32( 120, 118, 114, 90 ) );
    }
}

// --------------------------------------------------------------- tooltip --
// Non-interactive information panel for the selections the permanent pane does
// not serve: list rows, vitals cells and the identity bar. No pin state and no
// scrolling: it is painted on the window draw list and disappears together with
// the hover or focus that created it (docs/25 §4.1).
float laid_height( const std::vector<ov_laid> &laid, float line_h )
{
    float out = 0.0f;
    for( const ov_laid &l : laid ) {
        out += l.rule ? 7.0f : line_h * ( l.scale > 1.05f ? 1.25f : 1.0f );
    }
    return out;
}

void draw_tooltip( Character &u )
{
    char_state &s = st();
    if( s.use_open ) {
        return;
    }
    int t = ov_none;
    int row = -1;
    std::vector<ov_line> content;
    // Only the archive column still describes itself with a tooltip (user
    // decision 2026-11-25 06:28); list rows write their detail into the middle
    // pane instead. Morale has a source list of its own (vanilla morale screen),
    // every other archive entry reuses the vitals tooltip.
    if( s.hover_vital >= 0 ) {
        t = ov_vital;
        row = s.hover_vital;
        content = ov_vital_lines( u, row );
    } else if( s.hover_morale ) {
        t = ov_morale;
        content = ov_morale_lines( u );
    } else if( s.hover_profile >= 0 ) {
        t = ov_profile;
        content = ov_profile_lines( u, s.hover_profile );
    }
    if( t == ov_none || content.empty() ) {
        return;
    }

    const float S = ImGui::GetFontSize();
    const float pad = 8.0f;
    const float line_h = S * 1.35f;
    const float margin = 10.0f;
    const float footer_h = S * 1.25f + 6.0f;
    const float bottom_limit = s.page_y + s.page_h - footer_h - 6.0f;
    const float max_w = std::min( 900.0f, s.page_w * 0.62f );
    const float max_h = std::min( s.page_h * 0.78f, bottom_limit - s.page_y - margin );
    // Width is driven by the lines that cannot wrap (title, subtitle, key/value);
    // description paragraphs wrap at that width instead of widening the panel.
    float natural = 260.0f;
    for( const ov_line &l : content ) {
        if( l.rule ) {
            continue;
        }
        const float size = S * l.scale;
        if( !l.value.empty() ) {
            natural = std::max( natural, markup_width( l.text, size ) + 16.0f +
                                markup_width( l.value, size ) );
        } else if( l.scale > 1.02f || l.scale < 0.98f ) {
            // Titles and small labels are single-line by design.
            natural = std::max( natural, text_width( l.text.c_str(), size ) );
        }
    }
    float w = std::min( max_w, std::max( 300.0f, natural + pad * 2.0f ) );
    std::vector<ov_laid> laid = layout_overlay( content, w - pad * 2.0f );
    float hgt = laid_height( laid, line_h );
    // Long descriptions: grow the width before accepting a taller panel. Two
    // extra attempts cover the longest mod description we have (869 chars).
    for( int attempt = 0; attempt < 3 && hgt > max_h && w < max_w; ++attempt ) {
        w = std::min( max_w, w + 100.0f );
        laid = layout_overlay( content, w - pad * 2.0f );
        hgt = laid_height( laid, line_h );
    }
    hgt += pad * 2.0f;
    w = std::min( w, s.page_w - margin * 2.0f );
    hgt = std::min( hgt, s.page_h - margin * 2.0f );

    const float ax = s.anchor_x[t];
    const float ay = s.anchor_y[t];
    const float aw = s.anchor_w[t];
    float x;
    float y;
    // Archive column is the leftmost pane: put the panel to its right so the
    // pointer stays on the row it describes, and flip left only if the page edge
    // would clip it.
    x = ax + aw + 8.0f;
    if( x + w > s.page_x + s.page_w - margin ) {
        x = ax - w - 8.0f;
    }
    y = ay;
    x = std::min( std::max( x, s.page_x + margin ), s.page_x + s.page_w - margin - w );
    y = std::min( std::max( y, s.page_y + margin ), bottom_limit - hgt );

    ImDrawList *dl = ImGui::GetWindowDrawList();
    // Solid fill: the panel floats over rows and tables, so a translucent fill
    // would let the content underneath read through the text.
    dl->AddRectFilled( ImVec2( x, y ), ImVec2( x + w, y + hgt ), IM_COL32( 22, 21, 20, 248 ) );
    dl->AddRect( ImVec2( x, y ), ImVec2( x + w, y + hgt ), kLineStrong, 0.0f, 0, 1.0f );
    float ty = y + pad;
    for( const ov_laid &l : laid ) {
        if( l.rule ) {
            dl->AddLine( ImVec2( x + pad, ty + 3.0f ), ImVec2( x + w - pad, ty + 3.0f ),
                         kLineWeak, 1.0f );
            ty += 7.0f;
            continue;
        }
        if( !l.value.empty() ) {
            text_markup( dl, ImVec2( x + pad + l.indent, ty ), l.text,
                         l.color != 0 ? l.color : kTextSecondary, 0.95f );
            text_markup_right( dl, x + w - pad, ty, l.value, kTextL4, 0.95f );
        } else if( l.value_cont ) {
            text( dl, ImVec2( x + pad + l.indent, ty ), l.text, kTextL4, l.scale );
        } else {
            text_markup( dl, ImVec2( x + pad + l.indent, ty ), l.text,
                         l.color != 0 ? l.color : kTextL4, l.scale );
        }
        ty += line_h * ( l.scale > 1.05f ? 1.25f : 1.0f );
    }
}

// ------------------------------------------------------------- use menu --
// docs/25 §5 "使用物品": a secondary menu inside the character page. The
// candidate set has to match the vanilla Use Item menu; u.inv_dump() only
// returns top-level carried items (the user saw a lone messenger bag on
// 2026-11-25), so ask the vanilla selector instead and let it flatten container
// contents and include nearby items. Execution stays with avatar_action::
// use_item, so refusals, tools and activities remain vanilla.
//
// The window carries the vanilla menu's information instead of a flat name
// list: category headers (the selector's own
// order, so this stays the vanilla grouping) and the ACTION cell / denial text
// that vanilla prints on the right of each row.
struct use_row {
    item_location loc;
    std::string name;
    std::string category;
    std::string action;
    std::string denial;
    int count = 0;
};

std::vector<use_row> build_use_rows()
{
    std::vector<use_row> out;
    for( const ui_hub_use_entry &candidate : ui_hub_use_item_rows() ) {
        if( !candidate.loc ) {
            continue;
        }
        use_row r;
        r.loc = candidate.loc;
        r.name = color_tagless( candidate.loc->display_name() );
        r.category = candidate.category;
        r.action = candidate.action;
        r.denial = candidate.denial;
        r.count = candidate.count;
        out.push_back( r );
    }
    return out;
}

// Building the candidate set is relatively expensive (it constructs the vanilla
// inventory selector), and the menu is modal, so build once when it opens.
std::vector<use_row> &use_rows_cache()
{
    static std::vector<use_row> rows;
    return rows;
}

item_location &pending_use_location()
{
    static item_location loc;
    return loc;
}

void draw_use_menu( Character & )
{
    char_state &s = st();
    if( !s.use_open ) {
        return;
    }
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    const std::vector<use_row> &rows = use_rows_cache();
    // Filter: displayed name, category, item id and pinyin. There is no separate
    // English-name table.
    s.use_shown.clear();
    for( size_t i = 0; i < rows.size(); ++i ) {
        const use_row &r = rows[i];
        if( s.use_filter.empty() ||
            hub::search_match( r.name, s.use_filter ) ||
            hub::search_match( r.category, s.use_filter ) ||
            ( r.loc && hub::search_match( r.loc->typeId().str(), s.use_filter ) ) ) {
            s.use_shown.push_back( static_cast<int>( i ) );
        }
    }
    const int total = static_cast<int>( s.use_shown.size() );
    if( s.use_sel >= total ) {
        s.use_sel = std::max( 0, total - 1 );
    }
    const float pad = 12.0f;
    const float row_h = S * 1.5f;
    const float head_h = S * 1.7f;
    const float foot_h = S * 1.55f;
    // Count the category header rows first: the vanilla window grows to the
    // list instead of forcing a scroll for a few rows.
    int groups = 0;
    std::string last_cat;
    for( int i = 0; i < total; ++i ) {
        const std::string &cat =
            rows[static_cast<size_t>( s.use_shown[static_cast<size_t>( i )] )].category;
        if( i == 0 || cat != last_cat ) {
            ++groups;
            last_cat = cat;
        }
    }
    // Wider than the old 560 px strip: the vanilla menu keeps an ACTION column
    // on the right of every row, and denials are printed there too.
    const float w = std::min( 900.0f, std::max( 420.0f, s.page_w * 0.62f ) );
    const float content_h = static_cast<float>( total + groups ) * row_h;
    const float max_h = std::max( 320.0f, s.page_h - 32.0f );
    const float h = std::min( max_h, head_h + foot_h + content_h + 8.0f );
    const float x = s.page_x + ( s.page_w - w ) * 0.5f;
    const float y = s.page_y + ( s.page_h - h ) * 0.5f;

    // Action column: fit the longest ACTION cell, capped so a long denial cannot
    // squeeze the item name out of the row.
    float action_w = 0.0f;
    for( const use_row &r : rows ) {
        const std::string &side = r.denial.empty() ? r.action : r.denial;
        action_w = std::max( action_w, text_width( side.c_str(), S * 0.85f ) );
    }
    action_w = std::min( action_w + S * 0.6f, w * 0.42f );

    // Scrim: the page behind stays visible but is clearly out of play.
    dl->AddRectFilled( ImVec2( s.page_x, s.page_y ),
                       ImVec2( s.page_x + s.page_w, s.page_y + s.page_h ),
                       IM_COL32( 0, 0, 0, 130 ) );
    dl->AddRectFilled( ImVec2( x, y ), ImVec2( x + w, y + h ),
                       IM_COL32( 20, 19, 18, 250 ), 4.0f );
    dl->AddRect( ImVec2( x, y ), ImVec2( x + w, y + h ), kLineStrong, 4.0f, 0, 1.0f );

    const float title_y = y + S * 0.3f;
    text( dl, ImVec2( x + pad, title_y ), ui_txt( "Use item" ), kTextL1, 1.1f );
    // Search box: name / item id / pinyin. ImGui owns text input while it is
    // focused; the key handler below ignores actions in that state.
    {
        const float title_w = text_width( ui_txt( "Use item" ), S * 1.1f );
        ImGui::SetCursorScreenPos( ImVec2( x + pad + title_w + S * 0.8f, y + S * 0.22f ) );
        ImGui::PushID( "use_search" );
        ImGui::SetNextItemWidth( std::min( S * 11.0f, w * 0.34f ) );
        if( s.use_search_focus ) {
            ImGui::SetKeyboardFocusHere();
            s.use_search_focus = false;
        }
        char buf[128];
        snprintf( buf, sizeof( buf ), "%s", s.use_filter.c_str() );
        if( ImGui::InputTextWithHint( "##filter", ui_txt( "Search name / ID / pinyin" ), buf,
                                      sizeof( buf ) ) ) {
            s.use_filter = buf;
            s.use_sel = 0;
            s.use_scroll = 0;
        }
        ImGui::PopID();
    }
    // Vanilla prints the ACTION cell name as a column header; keep that cue,
    // with the row count to its left.
    const float action_head_w = text_width( ui_txt( "ACTION" ), S * 0.8f );
    text_right( dl, x + w - pad, title_y + S * 0.05f, ui_txt( "ACTION" ), kAccent, 0.8f );
    text_right( dl, x + w - pad - action_head_w - S, title_y + S * 0.05f,
                string_format( "%d", total ), kTextSecondary, 0.85f );
    dl->AddLine( ImVec2( x + pad, y + head_h ), ImVec2( x + w - pad, y + head_h ), kLineStrong,
                 1.0f );

    // Display sequence: category headers break the list, so selection and
    // scrolling have to count them as rows of their own.
    struct disp_row {
        bool header;
        int row;
    };
    std::vector<disp_row> disp;
    disp.reserve( static_cast<size_t>( total ) + 8 );
    last_cat.clear();
    for( int i = 0; i < total; ++i ) {
        const std::string &cat =
            rows[static_cast<size_t>( s.use_shown[static_cast<size_t>( i )] )].category;
        if( i == 0 || cat != last_cat ) {
            disp.push_back( { true, i } );
            last_cat = cat;
        }
        disp.push_back( { false, i } );
    }
    const int dtotal = static_cast<int>( disp.size() );
    const int visible = std::max( 1, static_cast<int>( ( h - head_h - foot_h - 4.0f ) / row_h ) );
    int sel_pos = -1;
    for( int i = 0; i < dtotal; ++i ) {
        if( !disp[static_cast<size_t>( i )].header &&
            disp[static_cast<size_t>( i )].row == s.use_sel ) {
            sel_pos = i;
            break;
        }
    }
    if( sel_pos >= 0 ) {
        if( sel_pos < s.use_scroll ) {
            s.use_scroll = sel_pos;
        } else if( sel_pos >= s.use_scroll + visible ) {
            s.use_scroll = sel_pos - visible + 1;
        }
    }
    s.use_scroll = std::max( 0, std::min( s.use_scroll, std::max( 0, dtotal - visible ) ) );

    const float list_top = y + head_h + 2.0f;
    const float list_bottom = y + h - foot_h;
    const float ax = x + w - pad - 6.0f - action_w;
    const ImU32 cat_col = nc_to_u32( c_magenta );
    const ImU32 denial_col = IM_COL32( 224, 96, 96, 255 );
    float ry = list_top;
    for( int di = s.use_scroll; di < dtotal && di < s.use_scroll + visible; ++di ) {
        const disp_row &d = disp[static_cast<size_t>( di )];
        const int i = d.row;
        const use_row &r =
            rows[static_cast<size_t>( s.use_shown[static_cast<size_t>( i )] )];
        if( d.header ) {
            if( ry > list_top ) {
                dl->AddLine( ImVec2( x + pad, ry ), ImVec2( x + w - pad, ry ), kLineWeak, 1.0f );
            }
            if( !r.category.empty() ) {
                text( dl, ImVec2( x + pad + 2.0f, ry + 2.0f ), r.category, cat_col, 0.85f );
            }
            ry += row_h;
            continue;
        }
        ImGui::SetCursorScreenPos( ImVec2( x + pad, ry ) );
        ImGui::PushID( 7600 + i );
        ImGui::InvisibleButton( "##userow", ImVec2( w - pad * 2.0f, row_h ) );
        const bool hovered = ImGui::IsItemHovered();
        if( ImGui::IsItemClicked() ) {
            s.use_sel = i;
        }
        ImGui::PopID();
        const bool sel = s.use_sel == i;
        if( sel ) {
            dl->AddRectFilled( ImVec2( x + pad, ry ), ImVec2( x + w - pad, ry + row_h ), kSelBg );
            dl->AddRectFilled( ImVec2( x + pad, ry ), ImVec2( x + pad + 2.0f, ry + row_h ),
                               kAccent );
        } else if( hovered ) {
            dl->AddRectFilled( ImVec2( x + pad, ry ), ImVec2( x + w - pad, ry + row_h ), kHoverBg );
        }
        // Vanilla prints a stack count in a left gutter for charge items.
        const std::string label = r.count > 1 ? string_format( "%d  %s", r.count, r.name ) : r.name;
        text_ellipsized( dl, ImVec2( x + pad + 6.0f, ry + 2.0f ), label, kTextL4,
                         ax - ( x + pad + 6.0f ) - S * 0.5f, 1.0f );
        if( !r.denial.empty() ) {
            text_ellipsized( dl, ImVec2( ax, ry + 2.0f ), r.denial, denial_col, action_w, 0.85f );
        } else if( !r.action.empty() ) {
            text_right( dl, x + w - pad - 6.0f, ry + 2.0f, r.action, kAccent, 0.85f );
        }
        ry += row_h;
    }
    if( total == 0 ) {
        text( dl, ImVec2( x + pad, y + head_h + 12.0f ), ui_txt( "Nothing to use" ), kTextSecondary,
              0.9f );
    }
    // Wheel scrolls the list like the vanilla menu; the page behind stays put.
    if( ImGui::IsMouseHoveringRect( ImVec2( x, list_top ), ImVec2( x + w, list_bottom ), false ) ) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if( wheel != 0.0f ) {
            s.use_scroll = std::max( 0, std::min( std::max( 0, dtotal - visible ),
                                             s.use_scroll - static_cast<int>( wheel * 2.0f ) ) );
        }
    }
    dl->AddLine( ImVec2( x + pad, y + h - foot_h ), ImVec2( x + w - pad, y + h - foot_h ),
                 kLineWeak, 1.0f );
    text( dl, ImVec2( x + pad, y + h - foot_h + 5.0f ),
          ui_txt( "Enter use   Esc back" ), kTextSecondary, 0.85f );
}

// ------------------------------------------------- body status view ("G") ---
const bodygraph_id &bg_full_body()
{
    static const bodygraph_id id( "full_body" );
    return id;
}

void bg_rebuild( Character &u, bodygraph_view &v )
{
    if( v.id.is_null() ) {
        v.id = bg_full_body();
    }
    v.rows.clear();
    const bodygraph &g = *v.id;
    for( const auto &pair : g.parts ) {
        const bodygraph_part &p = pair.second;
        for( const bodypart_id &bp : p.bodyparts ) {
            bg_row r;
            r.bp = bp;
            r.part = &p;
            r.present = u.has_part( bp, body_part_filter::equivalent );
            v.rows.push_back( r );
        }
        for( const sub_bodypart_id &sp : p.sub_bodyparts ) {
            bg_row r;
            r.bp = sp->parent.id();
            r.sbp = &*sp;
            r.part = &p;
            r.present = u.has_part( r.bp, body_part_filter::equivalent );
            v.rows.push_back( r );
        }
    }
    // Same order as vanilla prepare_partlist(): by translated name, parents
    // before their sub-parts.
    std::sort( v.rows.begin(), v.rows.end(), []( const bg_row & a, const bg_row & b ) {
        if( a.sbp != nullptr && b.sbp != nullptr ) {
            return a.sbp->name.translated_lt( b.sbp->name );
        }
        if( a.bp->name.translated_ne( b.bp->name ) ) {
            return a.bp->name.translated_lt( b.bp->name );
        }
        if( ( a.sbp != nullptr ) != ( b.sbp != nullptr ) ) {
            return a.sbp == nullptr;
        }
        return a.part < b.part;
    } );
    v.sel = std::max( 0, std::min( v.sel, static_cast<int>( v.rows.size() ) - 1 ) );
    v.top = 0;
    v.info_top = 0;
}

void bg_info( Character &u, bodygraph_view &v )
{
    v.info = bodygraph_info();
    v.info_lines.clear();
    if( v.rows.empty() ) {
        return;
    }
    const bg_row &r = v.rows[static_cast<size_t>( v.sel )];
    if( !r.present ) {
        return;
    }
    std::set<sub_bodypart_id> subs;
    if( r.sbp != nullptr ) {
        subs.emplace( r.sbp->id );
    } else {
        for( const sub_bodypart_str_id &sp : r.bp->sub_parts ) {
            if( !sp->secondary ) {
                subs.emplace( sp.id() );
            }
        }
    }
    u.worn.prepare_bodymap_info( v.info, r.bp, subs, u );

    const auto add = [&v]( const std::string & line ) {
        v.info_lines.push_back( line );
    };
    if( v.info.specific_sublimb ) {
        add( string_format( "%s: %s", colorize( _( "Sub part of" ), c_magenta ),
                            v.info.parent_bp_name ) );
    }
    const std::pair<std::string, nc_color> hpbar =
        get_hp_bar( v.info.part_hp_cur, v.info.part_hp_max );
    add( string_format( "%s: %s", colorize( _( "Health" ), c_magenta ),
                        colorize( hpbar.first, hpbar.second ) ) );
    add( string_format( "%s: %d%%", colorize( _( "Wetness" ), c_magenta ),
                        static_cast<int>( v.info.wetness * 100.0f ) ) );
    const bool temp_precise = u.cache_has_item_with( flag_id( "THERMOMETER" ) ) ||
                              u.has_flag( json_character_flag( "THERMOMETER" ) );
    const units::temperature temp = units::from_fahrenheit( v.info.temperature.first / 50.0 );
    add( string_format( "%s: %s", colorize( _( "Body temp" ), c_magenta ),
                        temp_precise ? colorize( print_temperature( temp ),
                                v.info.temperature.second ) : v.info.temp_approx ) );
    add( "--" );
    add( string_format( "%s:", colorize( _( "Effects" ), c_magenta ) ) );
    for( const effect &eff : v.info.effects ) {
        if( eff.get_id()->is_show_in_info() ) {
            const game_message_type rt = eff.get_id()->get_rating( eff.get_intensity() );
            add( string_format( "  %s", colorize( eff.disp_name(),
                    rt == m_good ? c_green : rt == m_bad ? c_red : c_yellow ) ) );
        }
    }
    add( "--" );
    add( string_format( "%s:", colorize( _( "Worn" ), c_magenta ) ) );
    for( const std::string &worn : v.info.worn_names ) {
        add( string_format( "  %s", worn ) );
    }
    add( "--" );
    add( string_format( "%s: %d%%",
                        colorize( v.info.specific_sublimb ? _( "Coverage" ) : _( "Coverage (Avg.)" ),
                                c_magenta ), v.info.avg_coverage ) );
    add( "--" );
    add( string_format( "%s: %d", colorize( _( "Encumbrance" ), c_magenta ),
                        v.info.total_encumbrance ) );
    add( "--" );
    add( string_format( "%s:", colorize( v.info.specific_sublimb ? _( "Protection" ) :
                                        _( "Protection (Avg.)" ), c_magenta ) ) );
    add( string_format( "%s %s %s", colorize( _( "worst" ), c_red ),
                        colorize( _( "median" ), c_yellow ),
                        colorize( _( "best" ), c_light_green ) ) );
    for( const damage_type &dt : damage_type::get_all() ) {
        if( v.info.best_case.type_resist( dt.id ) <= 1.0f ) {
            continue;
        }
        add( string_format( "  %s:", uppercase_first_letter( dt.name.translated() ) ) );
        if( dt.env ) {
            add( string_format( "    %.2f", v.info.best_case.type_resist( dt.id ) ) );
        } else {
            add( string_format( "  %s %s %s",
                                colorize( string_format( "%.1f", v.info.worst_case.type_resist( dt.id ) ), c_red ),
                                colorize( string_format( "%.1f", v.info.median_case.type_resist( dt.id ) ), c_yellow ),
                                colorize( string_format( "%.1f", v.info.best_case.type_resist( dt.id ) ), c_light_green ) ) );
        }
    }
}

void bg_enter( Character &u, bodygraph_view &v, const bodygraph_id &next )
{
    v.history.push_back( v.id );
    v.id = next;
    v.sel = 0;
    v.top = 0;
    v.info_top = 0;
    bg_rebuild( u, v );
}

void bg_back( Character &u, bodygraph_view &v )
{
    if( v.history.empty() ) {
        v.open = false;
        return;
    }
    v.id = v.history.back();
    v.history.pop_back();
    v.sel = 0;
    v.top = 0;
    v.info_top = 0;
    bg_rebuild( u, v );
}

// Cell lookup for the graph pane: which bodygraph part (if any) owns symbol sym.
const bodygraph_part *bg_part_at( const bodygraph_id &id, const std::string &sym )
{
    const bodygraph &g = *id;
    const auto it = g.parts.find( sym );
    return it == g.parts.end() ? nullptr : &it->second;
}

bool bg_part_present( const Character &u, const bodygraph_part &p )
{
    for( const bodypart_id &bp : p.bodyparts ) {
        if( u.has_part( bp, body_part_filter::equivalent ) ) {
            return true;
        }
    }
    for( const sub_bodypart_id &sp : p.sub_bodyparts ) {
        if( u.has_part( sp->parent, body_part_filter::equivalent ) ) {
            return true;
        }
    }
    return false;
}

void draw_bodygraph_view( Character &u )
{
    char_state &s = st();
    if( !s.bg.open ) {
        return;
    }
    bodygraph_view &v = s.bg;
    if( v.rows.empty() ) {
        bg_rebuild( u, v );
    }
    const int keep_info_top = v.info_top;
    bg_info( u, v );
    v.info_top = keep_info_top;

    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    const float pad = 14.0f;
    const float pw = std::min( s.page_w - 40.0f, 1500.0f );
    const float ph = std::min( s.page_h - 40.0f, 900.0f );
    const float px = s.page_x + ( s.page_w - pw ) * 0.5f;
    const float py = s.page_y + ( s.page_h - ph ) * 0.5f;

    dl->AddRectFilled( ImVec2( s.page_x, s.page_y ),
                       ImVec2( s.page_x + s.page_w, s.page_y + s.page_h ),
                       IM_COL32( 0, 0, 0, 150 ) );
    dl->AddRectFilled( ImVec2( px, py ), ImVec2( px + pw, py + ph ),
                       IM_COL32( 20, 19, 18, 252 ), 4.0f );
    dl->AddRect( ImVec2( px, py ), ImVec2( px + pw, py + ph ), kLineStrong, 4.0f, 0, 1.0f );

    const float title_h = S * 1.9f;
    const float foot_h = S * 1.5f;
    const float body_top = py + title_h;
    const float body_h = ph - title_h - foot_h;
    const float list_w = std::max( 210.0f, pw * 0.17f );
    const float info_w = std::min( 440.0f, std::max( 300.0f, pw * 0.30f ) );
    const float col1 = px + pad;
    const float col2 = col1 + list_w + pad;
    float cols = 1.0f;
    {
        bodygraph_id src = v.id;
        while( !!src->mirror ) {
            src = src->mirror.value();
        }
        for( const std::vector<std::string> &row : src->rows ) {
            cols = std::max( cols, static_cast<float>( row.size() ) );
        }
    }
    const float graph_band = ( px + pw - pad - info_w ) - ( col2 + pad );
    const float cell_w = std::min( S * 0.62f, graph_band / cols );
    const float cell_h = std::max( S * 0.9f, cell_w * 1.55f );
    const float col3 = px + pw - pad - info_w;

    const std::string title = string_format( "< %s >",
                              colorize( _( "Body status" ), c_yellow ) );
    text_markup( dl, ImVec2( col2, py + S * 0.35f ), title, kTextL4, 1.0f );
    if( v.id->parent_bp.has_value() ) {
        const std::string sub = string_format( "\\_ %s _/",
                                 colorize( uppercase_first_letter(
                                               v.id->parent_bp.value()->name.translated() ), c_yellow ) );
        text_markup( dl, ImVec2( col2, py + S * 0.35f + S * 1.1f ), sub, kTextL4, 0.9f );
    }

    // ---- part list ----
    const float row_h = S * 1.35f;
    int visible = std::max( 1, static_cast<int>( body_h / row_h ) );
    if( v.sel < v.top ) {
        v.top = v.sel;
    } else if( v.sel >= v.top + visible ) {
        v.top = v.sel - visible + 1;
    }
    for( int i = 0; i < visible && v.top + i < static_cast<int>( v.rows.size() ); ++i ) {
        const bg_row &r = v.rows[static_cast<size_t>( v.top + i )];
        const float ry = body_top + i * row_h;
        const ImVec2 bmin( col1, ry );
        const ImVec2 bmax( col1 + list_w, ry + row_h );
        const bool hovered = rect_hovered( bmin, bmax );
        const bool selected = v.top + i == v.sel;
        if( selected ) {
            dl->AddRectFilled( bmin, bmax, kSelBg );
            dl->AddRectFilled( ImVec2( col1, ry + 1.0f ),
                               ImVec2( col1 + 2.0f, ry + row_h - 1.0f ), kAccent );
        } else if( hovered ) {
            dl->AddRectFilled( bmin, bmax, kHoverBg );
        }
        std::string name = r.sbp != nullptr ? r.sbp->name.translated()
                           : r.bp->name.translated();
        name = uppercase_first_letter( name );
        const ImU32 col = r.present ? ( selected ? kTextL1 : kTextL4 )
                          : nc_to_u32( c_dark_gray );
        text_ellipsized( dl, ImVec2( col1 + 6.0f, ry + 2.0f ), name, col,
                         list_w - 24.0f, 0.9f );
        if( r.part != nullptr && !r.part->nested_graph.is_null() ) {
            text( dl, ImVec2( col1 + list_w - 14.0f, ry + 2.0f ), ">", kTextSecondary, 0.9f );
        }
        if( hovered && rect_clicked( bmin, bmax ) ) {
            v.sel = v.top + i;
            v.info_top = 0;
            if( ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) && r.part != nullptr &&
                !r.part->nested_graph.is_null() ) {
                bg_enter( u, v, r.part->nested_graph );
            }
        }
    }
    if( rect_hovered( ImVec2( col1, body_top ), ImVec2( col1 + list_w, body_top + body_h ) ) ) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if( wheel != 0.0f ) {
            v.top = std::max( 0, v.top - static_cast<int>( wheel * 3.0f ) );
            v.top = std::min( v.top, std::max( 0, static_cast<int>( v.rows.size() ) - visible ) );
        }
    }

    // ---- graph ----
    bodygraph_id src_id = v.id;
    while( !!src_id->mirror ) {
        src_id = src_id->mirror.value();
    }
    const bodygraph &src_g = *src_id;
    const bodygraph &g = *v.id;
    const bool hflip = v.id->mirror.has_value();
    const float graph_h = src_g.rows.size() * cell_h;
    const float gx = col2 + pad + std::max( 0.0f, ( graph_band - cols * cell_w ) * 0.5f );
    const float gy = body_top + std::max( 0.0f, ( body_h - graph_h ) * 0.5f );
    const bg_row *sel_row = v.rows.empty() ? nullptr : &v.rows[static_cast<size_t>( v.sel )];
    for( size_t y = 0; y < src_g.rows.size(); ++y ) {
        for( size_t x = 0; x < src_g.rows[y].size(); ++x ) {
            const std::string &sym = src_g.rows[y][hflip ? src_g.rows[y].size() - 1 - x : x];
            if( sym == " " ) {
                continue;
            }
            const bodygraph_part *part = bg_part_at( v.id, sym );
            std::string glyph;
            ImU32 col = nc_to_u32( g.fill_color );
            if( part != nullptr ) {
                if( !bg_part_present( u, *part ) ) {
                    continue;
                }
                glyph = part->sym.empty() ? g.fill_sym : part->sym;
                if( !part->sym.empty() ) {
                    glyph = part->sym;
                }
                if( glyph.empty() ) {
                    glyph = g.fill_sym.empty() ? sym : g.fill_sym;
                }
                if( sel_row != nullptr && sel_row->part == part ) {
                    col = nc_to_u32( part->sel_color );
                }
            } else {
                glyph = g.fill_sym.empty() ? sym : g.fill_sym;
            }
            text( dl, ImVec2( gx + x * cell_w, gy + y * cell_h ), glyph, col, 0.9f );
        }
    }
    if( rect_hovered( ImVec2( gx, gy ), ImVec2( gx + cols * cell_w, gy + graph_h ) ) ) {
        const ImVec2 m = ImGui::GetIO().MousePos;
        if( rect_clicked( ImVec2( gx, gy ), ImVec2( gx + cols * cell_w, gy + graph_h ) ) ) {
            const int cx = static_cast<int>( ( m.x - gx ) / cell_w );
            const int cy = static_cast<int>( ( m.y - gy ) / cell_h );
            if( cy >= 0 && cy < static_cast<int>( src_g.rows.size() ) && cx >= 0 &&
                cx < static_cast<int>( src_g.rows[static_cast<size_t>( cy )].size() ) ) {
                const std::string &sym = src_g.rows[static_cast<size_t>( cy )][hflip ?
                                           src_g.rows[static_cast<size_t>( cy )].size() - 1 - cx : cx];
                const bodygraph_part *part = bg_part_at( v.id, sym );
                if( part != nullptr && bg_part_present( u, *part ) ) {
                    for( size_t i = 0; i < v.rows.size(); ++i ) {
                        if( v.rows[i].part == part ) {
                            v.sel = static_cast<int>( i );
                            v.info_top = 0;
                            break;
                        }
                    }
                    if( !part->nested_graph.is_null() &&
                        ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) {
                        bg_enter( u, v, part->nested_graph );
                    }
                }
            }
        }
    }
    // 右键在松开时触发，与世界层新规一致（docs/58 §4.7）。
    if( ImGui::IsMouseReleased( ImGuiMouseButton_Right ) &&
        rect_hovered( ImVec2( gx, gy ), ImVec2( gx + cols * cell_w, gy + graph_h ) ) ) {
        bg_back( u, v );
    }

    // ---- info ----
    const float info_line_h = S * 1.3f;
    const int info_visible = std::max( 1, static_cast<int>( body_h / info_line_h ) );
    const int info_total = static_cast<int>( v.info_lines.size() );
    if( info_total <= info_visible ) {
        v.info_top = 0;
    } else {
        v.info_top = std::max( 0, std::min( v.info_top, info_total - info_visible ) );
    }
    if( rect_hovered( ImVec2( col3, body_top ), ImVec2( col3 + info_w, body_top + body_h ) ) ) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if( wheel != 0.0f ) {
            v.info_top = std::max( 0, std::min( v.info_top - static_cast<int>( wheel * 3.0f ),
                                                std::max( 0, info_total - info_visible ) ) );
        }
    }
    dl->PushClipRect( ImVec2( col3, body_top ), ImVec2( col3 + info_w, body_top + body_h ), true );
    for( int i = 0; i < info_visible && v.info_top + i < info_total; ++i ) {
        const std::string &line = v.info_lines[static_cast<size_t>( v.info_top + i )];
        const float ly = body_top + i * info_line_h;
        if( line == "--" ) {
            dl->AddLine( ImVec2( col3, ly + info_line_h * 0.5f ),
                         ImVec2( col3 + info_w, ly + info_line_h * 0.5f ), kLineWeak, 1.0f );
        } else {
            text_markup( dl, ImVec2( col3, ly ), line, kTextL4, 0.85f );
        }
    }
    dl->PopClipRect();
    if( info_total > info_visible ) {
        const float track_h = body_h;
        const float thumb_h = std::max( 12.0f, track_h * info_visible / info_total );
        const float thumb_y = body_top + ( track_h - thumb_h ) * v.info_top /
                              std::max( 1, info_total - info_visible );
        dl->AddRectFilled( ImVec2( col3 + info_w + 4.0f, thumb_y ),
                           ImVec2( col3 + info_w + 7.0f, thumb_y + thumb_h ),
                           IM_COL32( 120, 118, 114, 72 ) );
    }

    dl->AddLine( ImVec2( px + pad, py + ph - foot_h ), ImVec2( px + pw - pad, py + ph - foot_h ),
                 kLineWeak, 1.0f );
    text( dl, ImVec2( px + pad, py + ph - foot_h + 6.0f ),
          ui_txt( "Up/Down select   Enter/Right open   Esc/Left back   G close   Wheel scroll" ),
          kTextSecondary, 0.85f );
}



void draw_footer( const ImVec2 &mn, float w, float h )
{
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    dl->AddLine( ImVec2( mn.x, mn.y ), ImVec2( mn.x + w, mn.y ), kLineStrong, 1.0f );
    text( dl, ImVec2( mn.x, mn.y + 4.0f ),
          ui_txt( "Up/Down move   Left/Right switch column   Right opens sub-parts   U use item   G body status   V variant   Y customize   A armor   H sprite   S safe fuel   P upgrade   PgUp/PgDn scroll   Esc close" ),
          kTextSecondary, 0.85f );
    ( void )S;
    ( void )h;
}

} // namespace

// ------------------------------------------------------------- public API --
bool character_route_action( const std::string &action )
{
    // The map's own action ids double as entry points: p / [ / _ land on the
    // category they name instead of opening the old curses menu (docs/39 §4.3).
    int cat = -1;
    if( action == "pick_style" ) {
        cat = cc_martial;
    } else if( action == "mutations" ) {
        cat = cc_mutation;
    } else if( action == "bionics" ) {
        cat = cc_bionic;
    }
    if( cat < 0 ) {
        return false;
    }
    // A stale filter must not hide the row the caller asked to focus.
    st().list_filter[cat].clear();
    character_request_focus( cat, std::string() );
    open_character();
    return true;
}

void character_widths_reset()
{
    uistate.char_shell_arch_pct = 0;
    uistate.char_shell_cat_pct = 0;
    uistate.char_shell_list_pct = 0;
    uistate.char_shell_detail_pct = 0;
    char_state &s = st();
    s.arch_pct = s.cat_pct = s.list_pct = s.detail_pct = 0.0f;
    s.split_drag = -1;
}

void character_begin_if_needed()
{
    char_state &s = st();
    if( s.started ) {
        return;
    }
    s.started = true;
    s.focus = focus_body;
    s.body_row = 0;
    s.vital = 0;
    s.cat = 0;
    s.list_row = 0;
    s.last_lower = focus_body;
    s.ov_target = ov_none;
    s.ov_row = -1;
    s.ov_cat = -1;
    s.ov_scroll = 0;
    s.use_open = false;
    s.use_sel = 0;
    s.use_scroll = 0;
    const int a = uistate.char_shell_arch_pct;
    const int c = uistate.char_shell_cat_pct;
    const int l = uistate.char_shell_list_pct;
    const int d = uistate.char_shell_detail_pct;
    if( a > 0 && c > 0 && l > 0 && d > 0 ) {
        s.arch_pct = a / 100.0f;
        s.cat_pct = c / 100.0f;
        s.list_pct = l / 100.0f;
        s.detail_pct = d / 100.0f;
    }
}

// --------------------------------------------------------------- archive --
// Layout B: the identity bar and the vitals strip are gone. Everything they
// carried moved into the archive
// column, and every percentage keeps a bar so the state still reads at a glance.
struct archive_entry {
    std::string label;
    std::string value;
    std::string sub;
    ImU32 color = 0;
    int bar = bar_none;
    float ratio = 0.0f;
    float baseline = 0.5f;
    int segments = 0;
    int filled = 0;
    int vital = -1;   // index into build_vitals() slots, for the hover tooltip
    bool morale = false;   // hover shows the morale source list
    int profile = -1;      // index into the vanilla stats info lines (ov_profile)
    bool rule = false;
};

std::vector<archive_entry> build_archive( Character &u )
{
    std::vector<archive_entry> out;
    const auto add_rule = [&out]() {
        archive_entry e;
        e.rule = true;
        out.push_back( e );
    };
    const auto add = [&out]( const std::string & label, const std::string & value,
                             ImU32 color = 0, const std::string & sub = std::string() ) {
        archive_entry e;
        e.label = label;
        e.value = value;
        e.color = color;
        e.sub = sub;
        out.push_back( e );
    };
    const auto add_slot = [&out]( const vitals_slot &s, int vital_index ) {
        archive_entry e;
        e.label = s.label;
        e.value = s.value;
        e.sub = s.sub;
        e.color = s.color;
        e.bar = s.bar;
        e.ratio = s.ratio;
        e.baseline = s.baseline;
        e.segments = s.segments;
        e.filled = s.filled;
        e.vital = vital_index;
        out.push_back( e );
    };

    // Identity lines that used to share the one-line header: the archive column is
// wide enough for one full name, so sex and profession get their own rows here
// instead of being ellipsized after the sex glyph (user report 2026-11-25 07:08).
    // Post-threshold characters show their mutation category instead of a
    // profession, unless the player set a custom profession name; that is the
    // same rule the vanilla header follows (player_display.cpp:1662-1673).
    std::string prof;
    const char *prof_label = "Profession";
    if( u.custom_profession.empty() && u.crossed_threshold() ) {
        for( const trait_and_var &tv : u.get_mutations_variants() ) {
            if( tv.trait->threshold ) {
                prof = color_tagless( tv.name() );
                prof_label = "Race";
                break;
            }
        }
    }
    if( prof.empty() ) {
        prof = color_tagless( u.disp_profession() );
    }
    if( !prof.empty() ) {
        add( ui_txt( prof_label ), prof );
    }
    add( ui_txt( "Sex" ), u.male ? ui_txt( "Male" ) : ui_txt( "Female" ) );
    archive_entry morale_entry;
    morale_entry.label = ui_txt( "Morale" );
    morale_entry.value = string_format( "%d", u.get_morale_level() );
    morale_entry.morale = true;
    out.push_back( morale_entry );
    add_rule();
    const std::vector<part_row> rows = build_parts( u, nullptr, nullptr );
    int extra_count = 0;
    int extra_worst = 0;
    build_parts( u, &extra_count, &extra_worst );
    const std::vector<vitals_slot> slots =
        build_vitals( u, rows, extra_count, extra_worst, true, true );

    // Slot order from build_vitals: 4 attributes, speed, pain, vitality,
    // encumbrance, stamina, hunger, thirst, load, power. Vitality is omitted
    // (the body table carries per-part absolute HP); encumbrance has its own
    // column in the body table.
    for( int i = 0; i < 4 && i < static_cast<int>( slots.size() ); ++i ) {
        add_slot( slots[static_cast<size_t>( i )], i );
    }
    add_rule();
    for( int i = 4; i <= 5 && i < static_cast<int>( slots.size() ); ++i ) {
        add_slot( slots[static_cast<size_t>( i )], i );
    }
    add_rule();
    for( int i = 8; i <= 12 && i < static_cast<int>( slots.size() ); ++i ) {
        if( slots[static_cast<size_t>( i )].present ) {
            add_slot( slots[static_cast<size_t>( i )], i );
        }
    }
    add_rule();
    // Profile lines reuse the builder that the removed "Profile" list category
    // used, so the archive column and the original @ screen cannot disagree.
    // The five vanilla stats-info lines (weight, lifestyle, height, age, blood
    // type) keep their original explanation panels on hover (player_display.cpp
    // :535-568); focus is new-UI only and has no original panel.
    for( const list_row &r : build_profile_rows( u ) ) {
        if( r.name == ui_txt( "Morale" ) ) {
            continue;
        }
        archive_entry e;
        e.label = r.name;
        e.value = r.right;
        if( r.name == ui_txt( "Weight" ) ) {
            e.profile = 0;
        } else if( r.name == ui_txt( "Lifestyle" ) ) {
            e.profile = 1;
        } else if( r.name == ui_txt( "Height" ) ) {
            e.profile = 2;
        } else if( r.name == ui_txt( "Age" ) ) {
            e.profile = 3;
        } else if( r.name == ui_txt( "Blood type" ) ) {
            e.profile = 4;
        }
        out.push_back( e );
    }
    return out;
}

void draw_archive( Character &u, const ImVec2 &mn, float w, float h )
{
    char_state &s = st();
    const bool blocked = page_input_blocked();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    const float pad_x = 4.0f;
    const float row_h = S * 1.45f;
    const float bar_pad = 8.0f;
    dl->PushClipRect( mn, ImVec2( mn.x + w, mn.y + h ), true );

    // One header line inside the shared band: the character name. Sex and
    // profession live in the column's own rows, so the name is never followed by
    // a clipped "男…" (user report 2026-11-25 07:08). The rows below start at the
    // shared header-line level like every other column.
    text_ellipsized( dl, ImVec2( mn.x, mn.y + 2.0f ), u.get_name(), kTextL4,
                     w - pad_x, 1.0f );
    const float band_h = S * 1.5f;
    float y = mn.y + band_h + 1.0f;

    const std::vector<archive_entry> entries = build_archive( u );
    float total = 0.0f;
    for( const archive_entry &e : entries ) {
        total += e.rule ? 7.0f : row_h + ( e.bar == bar_none ? 0.0f : bar_pad );
    }
    const float view_h = std::max( 0.0f, mn.y + h - y );
    const float max_scroll = std::max( 0.0f, total - view_h );
    if( !page_input_blocked() && ImGui::IsMouseHoveringRect( mn, ImVec2( mn.x + w, mn.y + h ), false ) ) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if( wheel != 0.0f ) {
            s.archive_scroll -= wheel * row_h * 2.0f;
        }
    }
    s.archive_scroll = std::min( max_scroll, std::max( 0.0f, s.archive_scroll ) );

    float ey = y - s.archive_scroll;
    for( size_t ei = 0; ei < entries.size(); ++ei ) {
        const archive_entry &e = entries[ei];
        if( e.rule ) {
            dl->AddLine( ImVec2( mn.x, ey + 3.0f ), ImVec2( mn.x + w - pad_x, ey + 3.0f ),
                         kLineWeak, 1.0f );
            ey += 7.0f;
            continue;
        }
        const bool has_bar = e.bar != bar_none;
        if( ey > mn.y + h ) {
            break;
        }
        const ImVec2 bmin( mn.x, ey );
        const ImVec2 bmax( mn.x + w, ey + row_h );
        const bool hovered = !blocked && rect_hovered( bmin, bmax );
        if( hovered ) {
            dl->AddRectFilled( bmin, bmax, kHoverBg );
            s.hover_arch = static_cast<int>( ei );
            if( e.vital >= 0 ) {
                s.hover_vital = e.vital;
                s.anchor_x[ov_vital] = mn.x;
                s.anchor_y[ov_vital] = ey;
                s.anchor_w[ov_vital] = w;
                s.anchor_h[ov_vital] = row_h;
            } else if( e.morale ) {
                s.hover_morale = true;
                s.anchor_x[ov_morale] = mn.x;
                s.anchor_y[ov_morale] = ey;
                s.anchor_w[ov_morale] = w;
                s.anchor_h[ov_morale] = row_h;
            } else if( e.profile >= 0 ) {
                s.hover_profile = e.profile;
                s.anchor_x[ov_profile] = mn.x;
                s.anchor_y[ov_profile] = ey;
                s.anchor_w[ov_profile] = w;
                s.anchor_h[ov_profile] = row_h;
            }
        }
        if( ey + row_h >= y - 2.0f ) {
            text_clipped( dl, ImVec2( mn.x, ey + 1.0f ), e.label, kTextSecondary,
                          w - pad_x - 54.0f, 0.9f );
            const float vw = text_width( e.value.c_str(), S );
            const float sub_w = e.sub.empty() ? 0.0f :
                                text_width( e.sub.c_str(), S * 0.8f ) + 4.0f;
            text( dl, ImVec2( mn.x + w - pad_x - vw - sub_w, ey ), e.value,
                  e.color != 0 ? e.color : kTextL4, 1.0f );
            if( !e.sub.empty() ) {
                text( dl, ImVec2( mn.x + w - pad_x - sub_w + 4.0f, ey + 2.0f ), e.sub,
                      kTextSecondary, 0.8f );
            }
        }
        if( has_bar ) {
            const float bar_y = ey + row_h - 2.0f;
            if( bar_y >= y - 2.0f && bar_y <= mn.y + h ) {
                draw_bar( dl, ImVec2( mn.x, bar_y ), w - pad_x, e.bar, e.ratio, e.baseline,
                          e.segments, e.filled, e.bar == bar_continuous );
            }
        }
        ey += row_h + ( has_bar ? bar_pad : 0.0f );
    }
    if( max_scroll > 0.0f && view_h > 1.0f ) {
        const float thumb_h = std::max( 12.0f, view_h * view_h / std::max( 1.0f, total ) );
        const float thumb_y = y + ( view_h - thumb_h ) * s.archive_scroll / max_scroll;
        dl->AddRectFilled( ImVec2( mn.x + w - 3.0f, y ), ImVec2( mn.x + w, y + view_h ),
                           IM_COL32( 120, 118, 114, 20 ) );
        dl->AddRectFilled( ImVec2( mn.x + w - 3.0f, thumb_y ),
                           ImVec2( mn.x + w, thumb_y + thumb_h ),
                           IM_COL32( 120, 118, 114, 72 ) );
    }
    dl->PopClipRect();
}

// Trait variants of one mutation, in the map order the original picker uses
// (mutation_data.cpp:832). The picker is a page-local modal so no native uilist
// has to be drawn underneath the ImGui window.
std::vector<const mutation_variant *> trait_variants( const trait_id &t )
{
    std::vector<const mutation_variant *> out;
    for( const std::pair<const std::string, mutation_variant> &v : t->variants ) {
        out.push_back( &v.second );
    }
    return out;
}

void apply_variant( Character &u )
{
    char_state &s = st();
    const std::vector<const mutation_variant *> opts = trait_variants( s.variant_trait );
    if( s.variant_sel >= 0 && s.variant_sel < static_cast<int>( opts.size() ) ) {
        u.set_mut_variant( s.variant_trait, opts[static_cast<size_t>( s.variant_sel )] );
    }
    s.variant_open = false;
}

void draw_variant_picker( Character & )
{
    char_state &s = st();
    if( !s.variant_open ) {
        return;
    }
    const std::vector<const mutation_variant *> opts = trait_variants( s.variant_trait );
    if( opts.empty() ) {
        s.variant_open = false;
        return;
    }
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    const float row_h = S * 1.55f;
    const float pad = 12.0f;
    const float foot_h = S * 1.5f;
    const float w = std::min( 640.0f, s.page_w * 0.55f );
    const float h = pad * 2.0f + S * 1.9f + row_h * static_cast<float>( opts.size() ) + foot_h;
    const float x = s.page_x + ( s.page_w - w ) * 0.5f;
    const float y = s.page_y + ( s.page_h - h ) * 0.5f;
    dl->AddRectFilled( ImVec2( s.page_x, s.page_y ),
                       ImVec2( s.page_x + s.page_w, s.page_y + s.page_h ),
                       IM_COL32( 0, 0, 0, 130 ) );
    dl->AddRectFilled( ImVec2( x, y ), ImVec2( x + w, y + h ),
                       IM_COL32( 20, 19, 18, 250 ), 4.0f );
    dl->AddRect( ImVec2( x, y ), ImVec2( x + w, y + h ), kLineStrong, 4.0f, 0, 1.0f );
    text( dl, ImVec2( x + pad, y + S * 0.35f ),
          string_format( ui_txt( "Pick variant for: %s" ),
                         color_tagless( s.variant_trait->name() ) ), kTextL1, 1.05f );

    const bool blocked = page_input_blocked();
    float ry = y + pad + S * 1.9f;
    for( size_t i = 0; i < opts.size(); ++i ) {
        const mutation_variant &v = *opts[i];
        const std::string name = color_tagless( s.variant_trait->name( v.id ) );
        const ImVec2 bmin( x + pad * 0.5f, ry );
        const ImVec2 bmax( x + w - pad * 0.5f, ry + row_h );
        const bool hovered = !blocked && rect_hovered( bmin, bmax );
        if( static_cast<int>( i ) == s.variant_sel ) {
            dl->AddRectFilled( bmin, bmax, kSelBg );
        } else if( hovered ) {
            dl->AddRectFilled( bmin, bmax, kHoverBg );
        }
        if( !blocked && rect_clicked( bmin, bmax ) ) {
            s.variant_sel = static_cast<int>( i );
            apply_variant( get_avatar() );
            return;
        }
        text( dl, ImVec2( bmin.x + 6.0f, ry + 2.0f ), name, kTextL4, 1.0f );
        text_clipped( dl, ImVec2( bmin.x + 6.0f, ry + row_h - S * 0.6f ),
                      color_tagless( s.variant_trait->desc( v.id ) ), kTextSecondary, 0.8f,
                      w - pad - 12.0f );
        ry += row_h;
    }
    text( dl, ImVec2( x + pad, y + h - foot_h + S * 0.2f ),
          ui_txt( "Enter select   Esc cancel" ), kTextSecondary, 0.9f );
}

void apply_customize_text( Character &u )
{
    char_state &s = st();
    if( s.customize_mode == 1 ) {
        if( s.customize_buf.empty() ) {
            u.play_name.reset();
        } else {
            u.play_name = s.customize_buf;
        }
    } else if( s.customize_mode == 2 ) {
        u.custom_profession = s.customize_buf;
    }
    s.customize_open = false;
}

void draw_customize_menu( Character &u )
{
    char_state &s = st();
    if( !s.customize_open ) {
        return;
    }
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    const float row_h = S * 1.6f;
    const float pad = 12.0f;
    const float w = std::min( 560.0f, s.page_w * 0.5f );
    const float head_h = S * 1.9f;
    const float foot_h = S * 1.6f;
    const float body_h = s.customize_mode == 0 ? row_h * 4.0f : row_h * 1.6f;
    const float h = pad * 2.0f + head_h + body_h + foot_h;
    const float x = s.page_x + ( s.page_w - w ) * 0.5f;
    const float y = s.page_y + ( s.page_h - h ) * 0.5f;
    dl->AddRectFilled( ImVec2( s.page_x, s.page_y ),
                       ImVec2( s.page_x + s.page_w, s.page_y + s.page_h ),
                       IM_COL32( 0, 0, 0, 130 ) );
    dl->AddRectFilled( ImVec2( x, y ), ImVec2( x + w, y + h ),
                       IM_COL32( 20, 19, 18, 250 ), 4.0f );
    dl->AddRect( ImVec2( x, y ), ImVec2( x + w, y + h ), kLineStrong, 4.0f, 0, 1.0f );
    text( dl, ImVec2( x + pad, y + S * 0.35f ), ui_txt( "Customize Character" ),
          kTextL1, 1.05f );

    const bool blocked = page_input_blocked();
    if( s.customize_mode == 0 ) {
        static const char *rows[4] = { "Change gender", "Change name", "Change profession name",
                                       "Cancel" };
        float ry = y + pad + head_h;
        for( int i = 0; i < 4; ++i ) {
            const ImVec2 bmin( x + pad * 0.5f, ry );
            const ImVec2 bmax( x + w - pad * 0.5f, ry + row_h );
            const bool hovered = !blocked && rect_hovered( bmin, bmax );
            if( i == s.customize_sel ) {
                dl->AddRectFilled( bmin, bmax, kSelBg );
            } else if( hovered ) {
                dl->AddRectFilled( bmin, bmax, kHoverBg );
            }
            if( !blocked && rect_clicked( bmin, bmax ) ) {
                if( i == 0 ) {
                    u.male = !u.male;
                    s.customize_open = false;
                } else if( i == 1 ) {
                    s.customize_mode = 1;
                    s.customize_buf = u.play_name.value_or( std::string() );
                    s.customize_focus = true;
                } else if( i == 2 ) {
                    s.customize_mode = 2;
                    s.customize_buf = u.custom_profession;
                    s.customize_focus = true;
                } else {
                    s.customize_open = false;
                }
                return;
            }
            text( dl, ImVec2( bmin.x + 6.0f, ry + 2.0f ), ui_txt( rows[i] ), kTextL4, 1.0f );
            ry += row_h;
        }
    } else {
        const char *title = s.customize_mode == 1
                            ? ui_txt( "New name ( leave empty to reset ):" )
                            : ui_txt( "Profession Name: " );
        text( dl, ImVec2( x + pad, y + pad + head_h ), title, kTextSecondary, 0.95f );
        char buf[64];
        std::snprintf( buf, sizeof( buf ), "%s", s.customize_buf.c_str() );
        ImGui::SetCursorScreenPos( ImVec2( x + pad, y + pad + head_h + S * 1.5f ) );
        ImGui::PushID( "customize_input" );
        if( s.customize_focus ) {
            ImGui::SetKeyboardFocusHere();
            s.customize_focus = false;
        }
        const ImGuiInputTextFlags flags = ImGuiInputTextFlags_EnterReturnsTrue;
        // Keep the field inside the panel (the default width used to overflow).
        ImGui::SetNextItemWidth( w - pad * 2.0f );
        const bool submitted = ImGui::InputText( "##text", buf, sizeof( buf ), flags );
        if( submitted ) {
            s.customize_buf = buf;
            apply_customize_text( u );
        } else if( ImGui::IsItemDeactivatedAfterEdit() ) {
            s.customize_buf = buf;
        }
        ImGui::PopID();
        const ImVec2 bmin( x + w - pad - S * 4.0f, y + h - foot_h - S * 0.2f );
        const ImVec2 bmax( bmin.x + S * 3.6f, bmin.y + S * 1.35f );
        dl->AddRectFilled( bmin, bmax, kHoverBg, 3.0f );
        dl->AddRect( bmin, bmax, kLineStrong, 3.0f, 0, 1.0f );
        text( dl, ImVec2( bmin.x + S * 0.7f, bmin.y + S * 0.1f ), ui_txt( "OK" ), kTextL4, 0.9f );
        if( !blocked && rect_clicked( bmin, bmax ) ) {
            apply_customize_text( u );
        }
    }
    text( dl, ImVec2( x + pad, y + h - foot_h + S * 0.15f ),
          ui_txt( "Enter confirm   Esc cancel" ), kTextSecondary, 0.9f );
}

void draw_statup_menu( Character &u )
{
    char_state &s = st();
    if( !s.statup_open ) {
        return;
    }
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float S = ImGui::GetFontSize();
    const float row_h = S * 1.6f;
    const float pad = 12.0f;
    const float w = std::min( 560.0f, s.page_w * 0.5f );
    const float head_h = S * 2.1f;
    const float foot_h = S * 1.6f;
    const float h = pad * 2.0f + head_h + row_h * 4.0f + foot_h;
    const float x = s.page_x + ( s.page_w - w ) * 0.5f;
    const float y = s.page_y + ( s.page_h - h ) * 0.5f;
    dl->AddRectFilled( ImVec2( s.page_x, s.page_y ),
                       ImVec2( s.page_x + s.page_w, s.page_y + s.page_h ),
                       IM_COL32( 0, 0, 0, 130 ) );
    dl->AddRectFilled( ImVec2( x, y ), ImVec2( x + w, y + h ),
                       IM_COL32( 20, 19, 18, 250 ), 4.0f );
    dl->AddRect( ImVec2( x, y ), ImVec2( x + w, y + h ), kLineStrong, 4.0f, 0, 1.0f );
    text( dl, ImVec2( x + pad, y + S * 0.3f ), ui_txt( "Upgrade a stat" ), kTextL1, 1.05f );
    avatar &av = get_avatar();
    text( dl, ImVec2( x + pad, y + S * 1.25f ),
          string_format( ui_txt( "%d points available" ), av.free_upgrade_points() ),
          kTextSecondary, 0.9f );

    const char *names[4] = { "Strength", "Dexterity", "Intelligence", "Perception" };
    const std::array<std::pair<int, int>, 4> values = { {
            { av.get_str(), av.get_str_base() }, { av.get_dex(), av.get_dex_base() },
            { av.get_int(), av.get_int_base() }, { av.get_per(), av.get_per_base() }
        }
    };
    const bool blocked = page_input_blocked();
    float ry = y + pad + head_h;
    for( int i = 0; i < 4; ++i ) {
        const ImVec2 bmin( x + pad * 0.5f, ry );
        const ImVec2 bmax( x + w - pad * 0.5f, ry + row_h );
        const bool hovered = !blocked && rect_hovered( bmin, bmax );
        if( i == s.statup_sel ) {
            dl->AddRectFilled( bmin, bmax, kSelBg );
        } else if( hovered ) {
            dl->AddRectFilled( bmin, bmax, kHoverBg );
        }
        if( !blocked && rect_clicked( bmin, bmax ) ) {
            s.statup_sel = i;
            s.statup_open = false;
            s.pending_native = string_format( "upgrade:%d", i );
            s.pending_close = true;
            return;
        }
        text( dl, ImVec2( bmin.x + 6.0f, ry + 2.0f ), ui_txt( names[i] ), kTextL4, 1.0f );
        text_right( dl, bmax.x - 6.0f, ry + 2.0f,
                    string_format( "%d", values[static_cast<size_t>( i )].first ), kTextL4, 1.0f );
        text_right( dl, bmax.x - S * 3.2f, ry + 4.0f,
                    string_format( "(%d)", values[static_cast<size_t>( i )].second ), kTextSecondary, 0.85f );
        ry += row_h;
    }
    text( dl, ImVec2( x + pad, y + h - foot_h + S * 0.15f ),
          ui_txt( "Enter upgrade   Esc cancel" ), kTextSecondary, 0.9f );
}

void draw_character_page()
{
    character_begin_if_needed();
    char_state &s = st();
    Character &u = get_avatar();
    s.cat = std::max( 0, std::min( cc_count - 1, s.cat ) );
    if( g_focus_pending ) {
        // Opened through the map actions p / [ / _: land on that category and, when
        // an id was given, on that row. The rows are built once more below but
        // build_rows caches within the frame, so this costs nothing extra.
        g_focus_pending = false;
        s.cat = std::max( 0, std::min( cc_count - 1, g_focus_cat ) );
        const std::vector<list_row> focus_rows = build_rows( u, s.cat );
        int row = 0;
        if( !g_focus_id.empty() ) {
            for( int i = 0; i < static_cast<int>( focus_rows.size() ); ++i ) {
                if( !focus_rows[static_cast<size_t>( i )].placeholder &&
                    focus_rows[static_cast<size_t>( i )].id == g_focus_id ) {
                    row = i;
                    break;
                }
            }
        }
        s.focus = focus_list;
        s.list_row = row;
        s.cat_sel[s.cat] = row;
        s.list_scroll[s.cat] = std::max( 0, row - 3 );
        s.ov_scroll = 0;
        g_focus_id.clear();
    }

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float S = ImGui::GetFontSize();
    const float pad = 8.0f;
    const float content_w = std::max( 320.0f, avail.x );
    const float content_h = std::max( 200.0f, avail.y );

    // Fresh probes every frame: hover is a fact about this frame's mouse
    // position, never a leftover from the last one.
    s.hover_list = -1;
    s.hover_body = -1;
    s.hover_vital = -1;
    s.hover_arch = -1;
    s.hover_identity = false;
    s.hover_morale = false;
    s.hover_profile = -1;
    for( bool &shown : s.vital_shown ) {
        shown = false;
    }
    s.page_x = origin.x;
    s.page_y = origin.y;
    s.page_w = content_w;
    s.page_h = content_h;

    const float footer_h = S * 1.25f + 6.0f;
    const float lower_h = content_h - footer_h - pad * 2.0f;
    const float lower_top = origin.y + pad;
    const float gap = 8.0f;
    const float inner_w = content_w - pad * 2.0f;
    // Layout B: archive | category | list | detail | body table. The top identity
    // bar and vitals strip are gone;
    // everything they carried lives in the archive column so no width is spent on
    // a mostly empty top band.
    const float band_h = S * 1.5f;
    const float gap_mid = gap * 0.5f;
    const float body_min = std::max( 280.0f, 17.6f * S );
    const float body_w = body_min;
    const float arch_min = 220.0f, arch_max = 360.0f;
    const float cat_min = 84.0f, cat_max = 180.0f;
    const float list_min = 220.0f, list_max = 560.0f;
    const float detail_min = 240.0f, detail_max = 720.0f;
    float cat_w = std::max( 84.0f, 4.2f * S );
    float arch_w = std::max( 240.0f, std::min( 300.0f, 10.5f * S ) );
    float spare = inner_w - body_w - cat_w - arch_w - gap * 4.0f;
    float list_w = std::min( 13.0f * S, std::max( 220.0f, spare - 340.0f ) );
    float detail_w = std::max( 240.0f, spare - list_w );
    if( s.arch_pct > 0.0f && s.cat_pct > 0.0f && s.list_pct > 0.0f && s.detail_pct > 0.0f ) {
        arch_w = std::max( arch_min, std::min( arch_max, inner_w * s.arch_pct ) );
        cat_w = std::max( cat_min, std::min( cat_max, inner_w * s.cat_pct ) );
        list_w = std::max( list_min, std::min( list_max, inner_w * s.list_pct ) );
        detail_w = std::max( detail_min, std::min( detail_max, inner_w * s.detail_pct ) );
    }
    // The body table keeps its S-derived width; if the four adjustable columns
    // leave it too little room, take the space back from the detail pane first,
    // then the list, the archive and finally the category column.
    float over = arch_w + cat_w + list_w + detail_w + body_min + gap * 4.0f - inner_w;
    if( over > 0.0f ) {
        const auto shrink = [&]( float &w, float lo ) {
            const float take = std::min( over, w - lo );
            w -= take;
            over -= take;
        };
        shrink( detail_w, detail_min );
        shrink( list_w, list_min );
        shrink( arch_w, arch_min );
        shrink( cat_w, cat_min );
    }

    float arch_x = origin.x + pad;
    float cat_x = arch_x + arch_w + gap;
    float list_x = cat_x + cat_w + gap;
    float detail_x = list_x + list_w + gap;
    float body_x = detail_x + detail_w + gap;

    // Drag the four separators to resize the columns (per-save ratios).
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool pop = popup_open();
    const auto in_split = [&]( float bx ) {
        return std::fabs( mouse.x - bx ) <= 6.0f && mouse.y >= lower_top &&
               mouse.y <= lower_top + lower_h;
    };
    if( s.split_drag < 0 && !pop && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) ) {
        if( in_split( cat_x - gap_mid ) ) {
            s.split_drag = 0;
            s.split_mouse = mouse.x;
            s.split_a = arch_w;
            s.split_b = cat_w;
        } else if( in_split( list_x - gap_mid ) ) {
            s.split_drag = 1;
            s.split_mouse = mouse.x;
            s.split_a = cat_w;
            s.split_b = list_w;
        } else if( in_split( detail_x - gap_mid ) ) {
            s.split_drag = 2;
            s.split_mouse = mouse.x;
            s.split_a = list_w;
            s.split_b = detail_w;
        } else if( in_split( body_x - gap_mid ) ) {
            s.split_drag = 3;
            s.split_mouse = mouse.x;
            s.split_a = detail_w;
            s.split_b = body_w;
        }
    }
    if( s.split_drag >= 0 ) {
        ImGui::SetMouseCursor( ImGuiMouseCursor_ResizeEW );
        const float dx = mouse.x - s.split_mouse;
        if( s.split_drag == 0 ) {
            arch_w = std::max( arch_min, std::min( arch_max, s.split_a + dx ) );
            cat_w = s.split_a + s.split_b - arch_w;
            if( cat_w < cat_min ) {
                cat_w = cat_min;
                arch_w = s.split_a + s.split_b - cat_w;
            }
        } else if( s.split_drag == 1 ) {
            cat_w = std::max( cat_min, std::min( cat_max, s.split_a + dx ) );
            list_w = s.split_a + s.split_b - cat_w;
            if( list_w < list_min ) {
                list_w = list_min;
                cat_w = s.split_a + s.split_b - list_w;
            }
        } else if( s.split_drag == 2 ) {
            list_w = std::max( list_min, std::min( list_max, s.split_a + dx ) );
            detail_w = s.split_a + s.split_b - list_w;
            if( detail_w < detail_min ) {
                detail_w = detail_min;
                list_w = s.split_a + s.split_b - detail_w;
            }
        } else {
            // Last separator: the body table keeps its preferred width and the
            // detail pane takes the slack, so this only bounds the detail side.
            const float room = inner_w - arch_w - cat_w - list_w - body_min - gap * 4.0f;
            detail_w = std::max( detail_min, std::min( room, s.split_a + dx ) );
        }
        if( ImGui::IsMouseReleased( ImGuiMouseButton_Left ) ) {
            s.split_drag = -1;
            if( inner_w > 1.0f ) {
                s.arch_pct = arch_w / inner_w;
                s.cat_pct = cat_w / inner_w;
                s.list_pct = list_w / inner_w;
                s.detail_pct = detail_w / inner_w;
                uistate.char_shell_arch_pct = std::max( 1, std::min( 99, static_cast<int>(
                                                    std::lround( s.arch_pct * 100.0f ) ) ) );
                uistate.char_shell_cat_pct = std::max( 1, std::min( 99, static_cast<int>(
                                                   std::lround( s.cat_pct * 100.0f ) ) ) );
                uistate.char_shell_list_pct = std::max( 1, std::min( 99, static_cast<int>(
                                                    std::lround( s.list_pct * 100.0f ) ) ) );
                uistate.char_shell_detail_pct = std::max( 1, std::min( 99, static_cast<int>(
                                                      std::lround( s.detail_pct * 100.0f ) ) ) );
            }
        }
    }
    arch_x = origin.x + pad;
    cat_x = arch_x + arch_w + gap;
    list_x = cat_x + cat_w + gap;
    detail_x = list_x + list_w + gap;
    body_x = detail_x + detail_w + gap;

    {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const auto draw_split = [&]( float bx, int idx ) {
            const bool hot = s.split_drag == idx || ( s.split_drag < 0 && in_split( bx ) );
            if( hot ) {
                ImGui::SetMouseCursor( ImGuiMouseCursor_ResizeEW );
            }
            dl->AddLine( ImVec2( bx, lower_top ), ImVec2( bx, lower_top + lower_h ),
                         hot ? kTextSecondary : kLineWeak, hot ? 2.0f : 1.0f );
        };
        draw_split( cat_x - gap_mid, 0 );
        draw_split( list_x - gap_mid, 1 );
        draw_split( detail_x - gap_mid, 2 );
        draw_split( body_x - gap_mid, 3 );
    }

    draw_archive( u, ImVec2( arch_x, lower_top ), arch_w, lower_h );
    draw_categories( u, ImVec2( cat_x, lower_top ), cat_w, lower_h );
    int list_rows = 0;
    draw_list( u, ImVec2( list_x, lower_top ), list_w, lower_h, &list_rows );
    s.list_rows_drawn = list_rows;

    int body_rows = 0;
    draw_body_table( u, ImVec2( body_x, lower_top ), body_w, &body_rows, nullptr );
    s.body_rows_drawn = body_rows;

    // One header line shared by every column: each pane's first row starts below
    // it, so no column can be read as another column's header continuation.
    ImDrawList *page_dl = ImGui::GetWindowDrawList();
    page_dl->AddLine( ImVec2( origin.x + pad, lower_top + band_h ),
                      ImVec2( origin.x + content_w - pad, lower_top + band_h ),
                      kLineStrong, 1.0f );

    draw_detail_panel( u, ImVec2( detail_x, lower_top ), detail_w, lower_h );

    // Tooltips are painted last so they float over every column.
    draw_tooltip( u );

    draw_footer( ImVec2( origin.x + pad, origin.y + content_h - footer_h ),
                 content_w - pad * 2.0f, footer_h );

    draw_use_menu( u );
    draw_variant_picker( u );
    draw_statup_menu( u );
    draw_customize_menu( u );

    // The body status view is the topmost layer of the page: an ImGui rewrite of
    // the vanilla bodygraph screen, with mouse input.
    draw_bodygraph_view( u );

    // Swallow the rest of the page area so clicks never fall through to the map.
    ImGui::SetCursorScreenPos( ImVec2( origin.x + content_w, origin.y + content_h ) );
    ImGui::Dummy( ImVec2( 0.0f, 0.0f ) );
}

char_input character_input( const std::string &action, int raw )
{
    char_state &s = st();
    // A modal may have queued a native screen from a mouse click while drawing;
    // close the shell on the next input pass so the queue is consumed.
    if( s.pending_close ) {
        s.pending_close = false;
        return char_input::close_shell;
    }
    if( s.pending_activate >= 0 ) {
        // Queued by a state-badge click during the last draw; applying it here
        // keeps engine calls out of the draw pass.
        const int row = s.pending_activate;
        s.pending_activate = -1;
        if( apply_row_action( get_avatar(), s.cat, row ) ) {
            return char_input::close_shell;
        }
        return char_input::none;
    }
    const bool left = action == "LEFT" || action == "UI_SHELL_FOCUS_LEFT";
    const bool right = action == "RIGHT" || action == "UI_SHELL_FOCUS_RIGHT";
    const bool up = action == "UP";
    const bool down = action == "DOWN";

    // Stat upgrade (STATS_THROUGH_KILLS): the page only picks the stat; the
    // vanilla upgrade prompt must run after the shell closes.
    if( s.statup_open ) {
        if( action == "QUIT" ) {
            s.statup_open = false;
            return char_input::none;
        }
        if( up && s.statup_sel > 0 ) {
            --s.statup_sel;
        } else if( down && s.statup_sel < 3 ) {
            ++s.statup_sel;
        } else if( action == "CONFIRM" ) {
            s.statup_open = false;
            s.pending_native = string_format( "upgrade:%d", s.statup_sel );
            return char_input::close_shell;
        }
        return char_input::none;
    }
    // Trait variant picker: modal, same list order as the vanilla menu.
    if( s.variant_open ) {
        const std::vector<const mutation_variant *> opts = trait_variants( s.variant_trait );
        const int total = static_cast<int>( opts.size() );
        if( action == "QUIT" ) {
            s.variant_open = false;
        } else if( action == "UP" && s.variant_sel > 0 ) {
            --s.variant_sel;
        } else if( action == "DOWN" && s.variant_sel + 1 < total ) {
            ++s.variant_sel;
        } else if( action == "HOME" ) {
            s.variant_sel = 0;
        } else if( action == "END" ) {
            s.variant_sel = std::max( 0, total - 1 );
        } else if( action == "CONFIRM" ) {
            apply_variant( get_avatar() );
        }
        return char_input::none;
    }
    // Character customization: modal with an optional text field.
    if( s.customize_open ) {
        if( ImGui::GetIO().WantTextInput ) {
            if( action == "QUIT" ) {
                s.customize_mode = 0;
                s.customize_focus = false;
            }
            return char_input::none;
        }
        if( action == "QUIT" ) {
            s.customize_open = false;
            return char_input::none;
        }
        if( s.customize_mode == 0 ) {
            if( up ) {
                s.customize_sel = std::max( 0, s.customize_sel - 1 );
            } else if( down ) {
                s.customize_sel = std::min( 3, s.customize_sel + 1 );
            } else if( action == "CONFIRM" ) {
                Character &cu = get_avatar();
                if( s.customize_sel == 0 ) {
                    cu.male = !cu.male;
                    s.customize_open = false;
                } else if( s.customize_sel == 1 ) {
                    s.customize_mode = 1;
                    s.customize_buf = cu.play_name.value_or( std::string() );
                    s.customize_focus = true;
                } else if( s.customize_sel == 2 ) {
                    s.customize_mode = 2;
                    s.customize_buf = cu.custom_profession;
                    s.customize_focus = true;
                } else {
                    s.customize_open = false;
                }
            }
        }
        return char_input::none;
    }

    // The body status view ("G") is modal: keys drive its part list/graph until
    // it closes; Esc/Left walks back one graph, and Esc on the full body closes.
    if( s.bg.open ) {
        bodygraph_view &v = s.bg;
        Character &u = get_avatar();
        if( action == "UI_SHELL_BODYGRAPH" ) {
            v.open = false;
            return char_input::none;
        }
        if( action == "QUIT" ) {
            bg_back( u, v );
            return char_input::none;
        }
        if( action == "CONFIRM" || right ) {
            if( !v.rows.empty() ) {
                const bg_row &r = v.rows[static_cast<size_t>( v.sel )];
                if( r.part != nullptr && !r.part->nested_graph.is_null() ) {
                    bg_enter( u, v, r.part->nested_graph );
                }
            }
            return char_input::none;
        }
        if( left ) {
            bg_back( u, v );
            return char_input::none;
        }
        if( up || down ) {
            if( up ) {
                v.sel = std::max( 0, v.sel - 1 );
            } else {
                v.sel = std::min( static_cast<int>( v.rows.size() ) - 1, v.sel + 1 );
            }
            v.info_top = 0;
            return char_input::none;
        }
        if( action == "HOME" ) {
            v.sel = 0;
            v.info_top = 0;
            return char_input::none;
        }
        if( action == "END" ) {
            v.sel = std::max( 0, static_cast<int>( v.rows.size() ) - 1 );
            v.info_top = 0;
            return char_input::none;
        }
        if( action == "PAGE_UP" ) {
            v.info_top = std::max( 0, v.info_top - 8 );
            return char_input::none;
        }
        if( action == "PAGE_DOWN" ) {
            v.info_top += 8;
            return char_input::none;
        }
        return char_input::none;
    }

    // The use menu is modal: it swallows every key until it closes.
    if( s.use_open ) {
        // ImGui owns the keyboard while the search box is being edited; keys
        // must reach it (Esc then just leaves the box, the menu stays open).
        if( ImGui::GetIO().WantTextInput ) {
            return char_input::none;
        }
        const std::vector<use_row> &rows = use_rows_cache();
        const int total = static_cast<int>( s.use_shown.size() );
        if( action == "QUIT" ) {
            s.use_open = false;
            return char_input::none;
        }
        if( action == "CONFIRM" ) {
            if( s.use_sel >= 0 && s.use_sel < total ) {
                pending_use_location() =
                    rows[static_cast<size_t>(
                             s.use_shown[static_cast<size_t>( s.use_sel )] )].loc;
                s.use_open = false;
                s.pending_native = "use";
                return char_input::close_shell;
            }
            return char_input::none;
        }
        if( up && s.use_sel > 0 ) {
            --s.use_sel;
        } else if( down && s.use_sel + 1 < total ) {
            ++s.use_sel;
        } else if( action == "HOME" ) {
            s.use_sel = 0;
        } else if( action == "END" ) {
            s.use_sel = std::max( 0, total - 1 );
        } else if( action == "PAGE_UP" ) {
            s.use_sel = std::max( 0, s.use_sel - 10 );
        } else if( action == "PAGE_DOWN" ) {
            s.use_sel = std::min( std::max( 0, total - 1 ), s.use_sel + 10 );
        }
        return char_input::none;
    }
    // Provisional keyboard entry for the category filter.  The final key layout
    // is still open; '/' matches the other search boxes in the shell for now.
    if( ( action == "UI_SHELL_FOCUS_FILTER" ||
          ( action == "ANY_INPUT" && raw == '/' ) ) &&
        !ImGui::GetIO().WantTextInput ) {
        if( st().cat != cc_status ) {
            st().list_search_focus = true;
        }
        return char_input::none;
    }

    if( action == "UI_SHELL_USE_ITEM" ) {
        use_rows_cache() = build_use_rows();
        s.use_open = true;
        s.use_sel = 0;
        s.use_scroll = 0;
        s.use_filter.clear();
        s.use_search_focus = true;
        return char_input::none;
    }

    if( action == "UI_SHELL_BODYGRAPH" ) {
        // ImGui body status view: reuse the vanilla bodygraph rows and info, add
        // mouse mapping, no native screen.
        s.bg = bodygraph_view();
        s.bg.open = true;
        s.bg.id = bg_full_body();
        bg_rebuild( get_avatar(), s.bg );
        return char_input::none;
    }

    if( action == "UI_SHELL_STAT_UPGRADE" ) {
        // Vanilla only offers this entry when STATS_THROUGH_KILLS is on
        // (player_display.cpp:1399); keep the key inert otherwise.
        if( get_option<bool>( "STATS_THROUGH_KILLS" ) &&
            get_avatar().free_upgrade_points() > 0 ) {
            s.statup_open = true;
            s.statup_sel = 0;
        }
        return char_input::none;
    }

    if( action == "UI_SHELL_ARMOR_SPRITE" ) {
        // Repaint one worn armor with another's sprite: needs the vanilla
        // inventory selector, so queue it as a native screen.
        s.pending_native = "armor_sprite";
        return char_input::close_shell;
    }

    // The map actions p / [ / _ open the page here; pressing them again while
    // the page is open jumps to that category (same action ids, page context).
    const auto jump_to = [&]( int c ) {
        s.cat = c;
        s.focus = focus_list;
        // Jumping to a category is an explicit "show me this list" action; a
        // leftover filter would make the jump land on a different set of rows.
        s.list_filter[c].clear();
        s.list_row = s.cat_sel[c];
        s.ov_scroll = 0;
    };
    if( action == "pick_style" ) {
        jump_to( cc_martial );
        return char_input::none;
    }
    if( action == "mutations" ) {
        jump_to( cc_mutation );
        return char_input::none;
    }
    if( action == "bionics" ) {
        jump_to( cc_bionic );
        return char_input::none;
    }

    if( action == "UI_SHELL_SPRITE" || action == "UI_SHELL_SAFE_FUEL" ) {
        if( s.focus != focus_list ) {
            return char_input::none;
        }
        const std::vector<list_row> rows = build_rows( get_avatar(), s.cat );
        if( s.list_row >= 0 && s.list_row < static_cast<int>( rows.size() ) &&
            !rows[static_cast<size_t>( s.list_row )].placeholder ) {
            apply_row_extra_action( get_avatar(), s.cat,
                                    rows[static_cast<size_t>( s.list_row )],
                                    action == "UI_SHELL_SAFE_FUEL" );
        }
        return char_input::none;
    }

    if( action == "UI_SHELL_TRAIT_VARIANT" ) {
        // Vanilla: only on the traits tab, for the selected mutation, and only
        // when the mutation actually has variants (mutation_data.cpp:832).
        if( s.focus == focus_list && s.cat == cc_trait ) {
            Character &u = get_avatar();
            std::vector<trait_and_var> traits = u.get_mutations_variants();
            std::sort( traits.begin(), traits.end(), []( const trait_and_var & a,
            const trait_and_var & b ) {
                return trait_display_sort( a.trait, b.trait );
            } );
            if( s.list_row >= 0 && s.list_row < static_cast<int>( traits.size() ) ) {
                const trait_id &t = traits[static_cast<size_t>( s.list_row )].trait;
                if( !t->variants.empty() ) {
                    s.variant_trait = t;
                    s.variant_sel = 0;
                    s.variant_open = true;
                }
            }
        }
        return char_input::none;
    }

    if( action == "UI_SHELL_CUSTOMIZE" ) {
        s.customize_open = true;
        s.customize_mode = 0;
        s.customize_sel = 0;
        return char_input::none;
    }

    if( action == "QUIT" ) {
        // The detail column is permanent now; Esc goes straight back to the game.
        return char_input::close_shell;
    }
    if( action == "CONFIRM" ) {
        // The pane already describes the selection; Enter applies the category's
        // primary action (variant pickers have their own action).
        if( s.focus == focus_list &&
            apply_row_action( get_avatar(), s.cat, s.list_row ) ) {
            return char_input::close_shell;
        }
        return char_input::none;
    }

    if( action == "HOME" || action == "END" || action == "PAGE_UP" || action == "PAGE_DOWN" ) {
        // Paging follows the focus: the list when it has it, the detail column
        // otherwise, so a long torso breakdown can be read in place.
        if( s.focus == focus_list ) {
            if( action == "HOME" ) {
                s.list_row = 0;
            } else if( action == "END" ) {
                s.list_row = std::max( 0, s.list_count - 1 );
            } else if( action == "PAGE_DOWN" ) {
                s.list_row = std::min( std::max( 0, s.list_count - 1 ),
                                       s.list_row + std::max( 1, s.list_visible - 1 ) );
            } else {
                s.list_row = std::max( 0, s.list_row - std::max( 1, s.list_visible - 1 ) );
            }
            s.cat_sel[s.cat] = s.list_row;
            return char_input::none;
        }
        if( action == "HOME" ) {
            s.ov_scroll = 0;
        } else if( action == "END" ) {
            s.ov_scroll = s.ov_max_scroll;
        } else if( action == "PAGE_DOWN" ) {
            s.ov_scroll = std::min( s.ov_max_scroll,
                                    s.ov_scroll + std::max( 1, s.ov_visible - 1 ) );
        } else {
            s.ov_scroll = std::max( 0, s.ov_scroll - std::max( 1, s.ov_visible - 1 ) );
        }
        return char_input::none;
    }

    // Vitals cells are a fixed 7x2 grid, but a conditional slot (power without
    // CBM) is empty. Walk past empty cells instead of parking the cursor on a
    // cell that draws nothing.
    const auto move_vital = [&]( int delta ) {
        int v = s.vital + delta;
        while( v >= 0 && v < 14 ) {
            if( s.vital_shown[v] ) {
                s.vital = v;
                return true;
            }
            v += delta;
        }
        return false;
    };

    switch( s.focus ) {
        case focus_vitals:
            if( left ) {
                move_vital( -1 );
            } else if( right ) {
                move_vital( 1 );
            } else if( up ) {
                move_vital( -7 );
            } else if( down && !move_vital( 7 ) ) {
                s.focus = s.last_lower;
            }
            break;
        case focus_body: {
            // Archive | category | list | detail | body. The top band is gone, so
            // Up on the first row stays put; Right opens the part sub-parts.
            if( up && s.body_row > 0 ) {
                --s.body_row;
                s.sub_sel = -1;
            } else if( down && s.body_row + 1 < std::max( 1, s.body_rows_drawn ) ) {
                ++s.body_row;
                s.sub_sel = -1;
            } else if( left ) {
                s.focus = focus_list;
            } else if( right ) {
                const std::vector<part_row> parts = build_parts( get_avatar(), nullptr, nullptr );
                if( s.body_row >= 0 && s.body_row < static_cast<int>( parts.size() ) &&
                    !part_sub_parts( parts[static_cast<size_t>( s.body_row )].id ).empty() ) {
                    s.focus = focus_sub;
                    s.sub_sel = 0;
                    s.ov_scroll = 0;
                }
            }
            break;
        }
        case focus_sub: {
            const std::vector<part_row> parts = build_parts( get_avatar(), nullptr, nullptr );
            const std::vector<sub_bodypart_id> subs =
                s.body_row >= 0 && s.body_row < static_cast<int>( parts.size() )
                ? part_sub_parts( parts[static_cast<size_t>( s.body_row )].id )
                : std::vector<sub_bodypart_id>();
            if( left ) {
                s.focus = focus_body;
                s.sub_sel = -1;
                s.ov_scroll = 0;
            } else if( up && s.sub_sel > 0 && !subs.empty() ) {
                --s.sub_sel;
                s.ov_scroll = 0;
            } else if( down && !subs.empty() &&
                       s.sub_sel + 1 < static_cast<int>( subs.size() ) ) {
                ++s.sub_sel;
                s.ov_scroll = 0;
            }
            break;
        }
        case focus_category:
            if( up && s.cat > 0 ) {
                --s.cat;
                s.list_row = s.cat_sel[s.cat];
            } else if( down && s.cat + 1 < cc_count ) {
                ++s.cat;
                s.list_row = s.cat_sel[s.cat];
            } else if( right ) {
                s.focus = focus_list;
                s.cat_sel[s.cat] = s.list_row;
            }
            break;
        case focus_list: {
            const int count = std::max( 1, s.list_count );
            if( up && s.list_row > 0 ) {
                --s.list_row;
                s.cat_sel[s.cat] = s.list_row;
            } else if( down && s.list_row + 1 < count ) {
                ++s.list_row;
                s.cat_sel[s.cat] = s.list_row;
            } else if( left ) {
                s.focus = focus_category;
            } else if( right ) {
                s.focus = focus_body;
            }
            break;
        }
        default:
            break;
    }
    return char_input::none;
}

void character_use_pending()
{
    // The shell is closed by now, so a native menu or an activity can run.
    item_location loc = pending_use_location();
    pending_use_location() = item_location();
    if( loc ) {
        avatar_action::use_item( get_avatar(), loc );
    }
}

std::string character_take_native()
{
    std::string out = st().pending_native;
    st().pending_native.clear();
    return out;
}

} // namespace ui_shell

#endif // TILES

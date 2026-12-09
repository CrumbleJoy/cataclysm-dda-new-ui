#if defined( TILES )

#include "ui_shell.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "avatar.h"
#include "catacharset.h"
#include "cata_tiles.h"
#include "cata_utility.h"
#include "color.h"
#include "crafting.h"
#include "construction.h"
#include "construction_category.h"
#include "construction_group.h"
#include "coordinates.h"
#include "game.h"
#include "imgui/imgui.h"
#include "inventory.h"
#include "item_group.h"
#include "itype.h"
#include "map.h"
#include "mapdata.h"
#include "options.h"
#include "requirements.h"
#include "sdltiles.h"
#include "skill.h"
#include "string_formatter.h"
#include "translations.h"
#include "uistate.h"

namespace ui_shell
{
namespace
{

const char *ui_txt( const char *msgid )
{
    return pgettext( "ui_shell", msgid );
}

// ------------------------------------------------------------------ colours --
constexpr ImU32 kLine      = IM_COL32( 120, 118, 114, 41 );
constexpr ImU32 kSelBg     = IM_COL32( 74, 78, 76, 255 );
constexpr ImU32 kHoverBg   = IM_COL32( 58, 58, 62, 255 );
constexpr ImU32 kText          = IM_COL32( 230, 230, 230, 255 );
constexpr ImU32 kTextSecondary = IM_COL32( 205, 205, 205, 255 );
constexpr ImU32 kTextDisabled  = IM_COL32( 140, 140, 140, 255 );
constexpr ImU32 kAccent    = IM_COL32( 150, 210, 160, 255 );

ImU32 nc_u32( nc_color c )
{
    const ImVec4 v = c;
    return ImGui::ColorConvertFloat4ToU32( v );
}

// --------------------------------------------------------------------- text --
float text_w( const char *s, float size )
{
    return ImGui::CalcTextSize( s ).x * ( size / ImGui::GetFontSize() );
}

void text( ImDrawList *dl, const ImVec2 &p, const std::string &s, ImU32 col,
           float scale = 1.0f )
{
    if( s.empty() ) {
        return;
    }
    dl->AddText( nullptr, ImGui::GetFontSize() * scale, p, col, s.c_str() );
}

struct span {
    std::string text;
    ImU32 color;
};

ImU32 tag_color( const std::string &name, ImU32 base )
{
    if( name == "info" || name == "stat" ) {
        return nc_u32( c_light_blue );
    }
    if( name == "good" ) {
        return nc_u32( c_light_green );
    }
    if( name == "bad" ) {
        return nc_u32( c_light_red );
    }
    if( name == "mixed" ) {
        return nc_u32( c_yellow );
    }
    if( name == "ui_secondary" ) {
        return kTextSecondary;
    }
    if( name == "ui_disabled" ) {
        return kTextDisabled;
    }
    const std::pair<const char *, const char *> lift[] = {
        { "black", "light_gray" },
        { "dkgray", "light_gray" },
        { "dark_gray", "light_gray" },
        { "green", "light_green" },
        { "dark_green", "light_green" },
        { "blue", "light_blue" },
        { "dark_blue", "light_blue" },
        { "cyan", "light_cyan" },
        { "dark_cyan", "light_cyan" },
        { "magenta", "light_magenta" },
        { "dark_magenta", "light_magenta" },
        { "yellow", "yellow" },
        { "dark_yellow", "yellow" },
        { "brown", "yellow" },
    };
    std::string readable = name;
    for( const auto &m : lift ) {
        if( readable == m.first ) {
            readable = m.second;
            break;
        }
    }
    const nc_color c = color_from_string( readable, report_color_error::no );
    return nc_u32( c );
}

std::string ui_tag( const std::string &text, const char *name )
{
    return "<color_" + std::string( name ) + ">" + text + "</color>";
}

std::vector<span> parse_markup( const std::string &s, ImU32 base )
{
    std::vector<span> out;
    size_t pos = 0;
    ImU32 color = base;
    while( pos < s.size() ) {
        const size_t tag = s.find( '<', pos );
        if( tag == std::string::npos ) {
            out.push_back( { s.substr( pos ), color } );
            break;
        }
        if( tag > pos ) {
            out.push_back( { s.substr( pos, tag - pos ), color } );
        }
        if( s.compare( tag, 8, "</color>" ) == 0 ) {
            color = base;
            pos = tag + 8;
            continue;
        }
        const size_t end = s.find( '>', tag );
        if( end == std::string::npos ) {
            out.push_back( { s.substr( tag ), color } );
            break;
        }
        const std::string name = s.substr( tag + 1, end - tag - 1 );
        if( name.compare( 0, 6, "color_" ) == 0 ) {
            color = tag_color( name.substr( 6 ), base );
        }
        pos = end + 1;
    }
    return out;
}

std::vector<std::vector<span>> wrap_markup( const std::string &s, float max_w,
        float scale, ImU32 base )
{
    std::vector<std::vector<span>> out;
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
                const float gw = text_w( glyph.c_str(), ImGui::GetFontSize() * scale );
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

float draw_lines_at( ImDrawList *dl, float x, float y, float w,
                     const std::vector<std::string> &lines, ImU32 base,
                     float line_h, float scale = 1.0f )
{
    for( const std::string &line : lines ) {
        for( const std::vector<span> &row : wrap_markup( line, w, scale, base ) ) {
            float cx = x;
            for( const span &sp : row ) {
                text( dl, ImVec2( cx, y + line_h * 0.1f ), sp.text, sp.color, scale );
                cx += text_w( sp.text.c_str(), ImGui::GetFontSize() * scale );
            }
            y += line_h;
        }
    }
    return y;
}

// -------------------------------------------------------------------- state --
constexpr int kDirs = 8;
const std::array<point, kDirs> kDirOffset = {
    point( 0, -1 ), point( 1, -1 ), point( 1, 0 ), point( 1, 1 ),
    point( 0, 1 ), point( -1, 1 ), point( -1, 0 ), point( -1, -1 ),
};

struct cgroup {
    construction_group_str_id id;
    std::string name;
    std::vector<const construction *> variants;
    const construction *root = nullptr;
    std::vector<construction_category_id> cats;
};

struct ccat {
    construction_category_id id;
    std::string name;
    std::vector<int> groups;
};

struct avail {
    std::array<bool, kDirs> green{};
    std::array<const construction *, kDirs> con{};
    int count = 0;
    bool light = true;
};

struct cstate {
    bool loaded = false;
    bool active = false;
    bool refresh = true;
    bool blink = true;
    std::vector<cgroup> groups;
    std::vector<ccat> cats;
    std::vector<avail> avail;
    int cat_sel = 0;
    std::vector<int> rows;
    int list_sel = 0;
    int list_scroll = 0;
    int list_visible = 1;
    int rail_scroll = 0;
    int detail_scroll = 0;
    int detail_visible = 1;
    int focus = 0;
    int cell_sel = -1;
    bool filter_focus = false;
    std::string filter;
    bool hide_unbuildable = false;
    bool sort_buildable = true;
    bool fold_open = false;
    int restore_group = -1;
    std::string detail_sig;
    std::vector<std::string> detail_lines;
    std::optional<tripoint_bub_ms> hover_cell;
    tripoint_rel_ms saved_offset;
    shared_ptr_fast<game::draw_callback_t> preview;
    const construction *pending_con = nullptr;
    tripoint_bub_ms pending_pos;
    bool pending = false;
};

cstate &cs()
{
    static cstate s;
    return s;
}

tripoint_bub_ms cell_pos( int d )
{
    const tripoint_bub_ms &base = get_avatar().pos_bub();
    return tripoint_bub_ms( base.x() + kDirOffset[d].x, base.y() + kDirOffset[d].y,
                            base.z() );
}

int dir_of( const tripoint_bub_ms &p )
{
    for( int d = 0; d < kDirs; ++d ) {
        if( cell_pos( d ) == p ) {
            return d;
        }
    }
    return -1;
}

const char *dir_name( int d )
{
    static const char *names[kDirs] = {
        "north", "northeast", "east", "southeast",
        "south", "southwest", "west", "northwest",
    };
    return ui_txt( names[d] );
}

// --------------------------------------------------------------- page data --
std::string variant_key( const std::string &id, bool furniture )
{
    return std::string( furniture ? "f:" : "t:" ) + id;
}

const construction *find_root( const std::vector<const construction *> &vars )
{
    std::set<std::string> posts;
    for( const construction *c : vars ) {
        if( !c->post_terrain.empty() ) {
            posts.insert( variant_key( c->post_terrain, c->post_is_furniture ) );
        }
    }
    for( const construction *c : vars ) {
        if( c->pre_terrain.empty() ) {
            return c;
        }
        bool is_post = false;
        for( const std::string &pre : c->pre_terrain ) {
            if( posts.count( variant_key( pre, c->pre_is_furniture ) ) ) {
                is_post = true;
                break;
            }
        }
        if( !is_post ) {
            return c;
        }
    }
    return vars.empty() ? nullptr : vars.front();
}

void load_data()
{
    cstate &s = cs();
    s.groups.clear();
    s.cats.clear();
    const std::vector<construction> &all = get_constructions();
    std::map<construction_group_str_id, int> index;
    for( const construction &c : all ) {
        if( !c.on_display ) {
            continue;
        }
        auto it = index.find( c.group );
        if( it == index.end() ) {
            cgroup g;
            g.id = c.group;
            g.name = c.group->name();
            index[c.group] = static_cast<int>( s.groups.size() );
            s.groups.push_back( g );
            it = index.find( c.group );
        }
    }
    for( const construction &c : all ) {
        const auto it = index.find( c.group );
        if( it != index.end() ) {
            s.groups[it->second].variants.push_back( &c );
        }
    }
    for( cgroup &g : s.groups ) {
        g.root = find_root( g.variants );
        for( const construction *v : g.variants ) {
            if( std::find( g.cats.begin(), g.cats.end(), v->category ) == g.cats.end() ) {
                g.cats.push_back( v->category );
            }
        }
    }
    const std::vector<construction_category> &cats = construction_categories::get_all();
    for( const construction_category &c : cats ) {
        if( c.id == construction_category_id( "FILTER" ) ) {
            continue;
        }
        ccat x;
        x.id = c.id;
        x.name = c.name();
        if( c.id == construction_category_id( "ALL" ) ) {
            for( int i = 0; i < static_cast<int>( s.groups.size() ); ++i ) {
                x.groups.push_back( i );
            }
        } else {
            for( int i = 0; i < static_cast<int>( s.groups.size() ); ++i ) {
                if( std::find( s.groups[i].cats.begin(), s.groups[i].cats.end(), c.id ) !=
                    s.groups[i].cats.end() ) {
                    x.groups.push_back( i );
                }
            }
        }
        s.cats.push_back( x );
    }
    if( s.cat_sel >= static_cast<int>( s.cats.size() ) ) {
        s.cat_sel = 0;
    }
    if( uistate.last_construction.is_valid() ) {
        const auto it = index.find( uistate.last_construction );
        if( it != index.end() ) {
            const int gi = it->second;
            s.restore_group = gi;
            int cat = -1;
            for( int i = 0; i < static_cast<int>( s.cats.size() ); ++i ) {
                if( s.cats[i].id == uistate.construction_tab &&
                    std::find( s.cats[i].groups.begin(), s.cats[i].groups.end(), gi ) !=
                    s.cats[i].groups.end() ) {
                    cat = i;
                    break;
                }
            }
            if( cat < 0 ) {
                for( int i = 1; i < static_cast<int>( s.cats.size() ); ++i ) {
                    if( std::find( s.cats[i].groups.begin(), s.cats[i].groups.end(), gi ) !=
                        s.cats[i].groups.end() ) {
                        cat = i;
                        break;
                    }
                }
            }
            if( cat >= 0 ) {
                s.cat_sel = cat;
            }
        }
    }
    s.loaded = true;
}

void refresh_avail()
{
    cstate &s = cs();
    avatar &u = get_avatar();
    const inventory &inv = u.crafting_inventory();
    map &here = get_map();
    s.avail.assign( s.groups.size(), avail() );
    for( size_t gi = 0; gi < s.groups.size(); ++gi ) {
        const cgroup &g = s.groups[gi];
        avail &a = s.avail[gi];
        a.light = g.id == construction_group_str_id( "deconstruct_simple_furniture" ) ||
                  player_can_see_to_build( u, g.id );
        const auto pair = valid_constructions_near_player( { g.id }, inv, u );
        for( int d = 0; d < kDirs; ++d ) {
            const tripoint_bub_ms p = cell_pos( d );
            const auto it = pair.first.find( p );
            if( it == pair.first.end() ) {
                continue;
            }
            if( here.partial_con_at( p ) ) {
                continue;
            }
            if( !a.light ) {
                continue;
            }
            a.green[d] = true;
            a.con[d] = it->second;
            ++a.count;
        }
    }
}

const cgroup *sel_group()
{
    cstate &s = cs();
    if( s.list_sel < 0 || s.list_sel >= static_cast<int>( s.rows.size() ) ) {
        return nullptr;
    }
    return &s.groups[s.rows[s.list_sel]];
}

int sel_group_index()
{
    cstate &s = cs();
    if( s.list_sel < 0 || s.list_sel >= static_cast<int>( s.rows.size() ) ) {
        return -1;
    }
    return s.rows[s.list_sel];
}

void ensure_cell()
{
    cstate &s = cs();
    const int gi = sel_group_index();
    if( gi < 0 ) {
        s.cell_sel = -1;
        return;
    }
    const avail &a = s.avail[gi];
    if( s.cell_sel >= 0 && s.cell_sel < kDirs && a.green[s.cell_sel] ) {
        return;
    }
    s.cell_sel = -1;
    for( int d = 0; d < kDirs; ++d ) {
        if( a.green[d] ) {
            s.cell_sel = d;
            return;
        }
    }
}

// Grid slots around the player: rows north to south, columns west to east.
constexpr int kBoxDir[3][3] = { { 7, 0, 1 }, { 6, -1, 2 }, { 5, 4, 3 } };

bool cell_coord( int d, int &col, int &row )
{
    for( int r = 0; r < 3; ++r ) {
        for( int c = 0; c < 3; ++c ) {
            if( kBoxDir[r][c] == d ) {
                col = c;
                row = r;
                return true;
            }
        }
    }
    return false;
}

// Move the selected cell one slot in a direction, skipping the player's own
// slot and cells that cannot be built on.  Two steps cover the jump across
// the centre (E to W, N to S).
void move_cell( int dx, int dy )
{
    cstate &s = cs();
    const int gi = sel_group_index();
    if( gi < 0 || s.cell_sel < 0 ) {
        return;
    }
    int col = 0;
    int row = 0;
    if( !cell_coord( s.cell_sel, col, row ) ) {
        return;
    }
    const avail &a = s.avail[gi];
    for( int step = 1; step <= 2; ++step ) {
        const int c = col + dx * step;
        const int r = row + dy * step;
        if( c < 0 || c >= 3 || r < 0 || r >= 3 ) {
            return;
        }
        const int d = kBoxDir[r][c];
        if( d < 0 || !a.green[d] ) {
            continue;
        }
        if( d != s.cell_sel ) {
            s.cell_sel = d;
            s.detail_sig.clear();
            g->invalidate_main_ui_adaptor();
        }
        return;
    }
}

void rebuild_rows()
{
    cstate &s = cs();
    if( s.cats.empty() ) {
        s.rows.clear();
        s.list_sel = 0;
        return;
    }
    const ccat &c = s.cats[s.cat_sel];
    s.rows.clear();
    for( int gi : c.groups ) {
        const cgroup &g = s.groups[gi];
        if( !s.filter.empty() && !lcmatch( g.name, s.filter ) &&
            !lcmatch( g.id.str(), s.filter ) ) {
            continue;
        }
        if( s.hide_unbuildable && s.avail[gi].count == 0 ) {
            continue;
        }
        s.rows.push_back( gi );
    }
    if( s.sort_buildable ) {
        std::stable_sort( s.rows.begin(), s.rows.end(), [&]( int a, int b ) {
            return s.avail[a].count > 0 && s.avail[b].count == 0;
        } );
    }
    if( s.restore_group >= 0 ) {
        for( size_t i = 0; i < s.rows.size(); ++i ) {
            if( s.rows[i] == s.restore_group ) {
                s.list_sel = static_cast<int>( i );
                break;
            }
        }
        s.restore_group = -1;
    }
    if( s.list_sel >= static_cast<int>( s.rows.size() ) ) {
        s.list_sel = static_cast<int>( s.rows.size() ) - 1;
    }
    if( s.list_sel < 0 ) {
        s.list_sel = s.rows.empty() ? -1 : 0;
    }
    s.list_scroll = std::max( 0, std::min( s.list_scroll,
                                           std::max( 0, static_cast<int>( s.rows.size() ) - 1 ) ) );
    s.detail_sig.clear();
    ensure_cell();
}

std::string result_name( const construction &c )
{
    if( !c.post_terrain.empty() ) {
        if( c.post_is_furniture ) {
            return string_format( "%s (%s)", furn_str_id( c.post_terrain )->name(),
                                  ui_txt( "furniture" ) );
        }
        return string_format( "%s (%s)", ter_str_id( c.post_terrain )->name(),
                              ui_txt( "terrain" ) );
    }
    if( c.vehicle_start ) {
        return ui_txt( "vehicle part" );
    }
    if( !c.requirements->get_components().empty() &&
        !c.requirements->get_components().front().empty() ) {
        const itype_id type = c.requirements->get_components().front().front().type;
        return string_format( "%s (%s)", type->nname( 1 ), ui_txt( "appliance" ) );
    }
    return ui_txt( "decided when finished" );
}

std::string pre_names( const construction &c )
{
    if( c.pre_terrain.empty() ) {
        return ui_txt( "any ground" );
    }
    std::string out;
    for( const std::string &id : c.pre_terrain ) {
        if( !out.empty() ) {
            out += ui_txt( " or " );
        }
        out += c.pre_is_furniture ? furn_str_id( id )->name() : ter_str_id( id )->name();
    }
    return out;
}

bool pre_matches( const construction &c, const tripoint_bub_ms &p )
{
    if( c.pre_terrain.empty() ) {
        return true;
    }
    map &here = get_map();
    for( const std::string &id : c.pre_terrain ) {
        if( c.pre_is_furniture ) {
            if( here.furn( p ) == furn_str_id( id ) ) {
                return true;
            }
        } else if( here.ter( p ) == ter_str_id( id ) ) {
            return true;
        }
    }
    return false;
}

// The requirements scrolls.  Skill and tool lines stay next to the 3x3 box;
// materials and the rest scroll below it.
void build_detail_lines( const construction &con, const avail &a, float width )
{
    cstate &s = cs();
    s.detail_lines.clear();
    avatar &u = get_avatar();
    const inventory &inv = u.crafting_inventory();
    con.requirements->can_make_with_inventory( inv, is_crafting_component, 1,
            craft_flags::none, false );
    const std::vector<std::string> comps = con.requirements->get_folded_components_list(
            width, c_white, inv, is_crafting_component );
    s.detail_lines.insert( s.detail_lines.end(), comps.begin(), comps.end() );
    if( con.byproduct_item_group ) {
        std::string names;
        for( const itype *t : item_group::every_possible_item_from( *con.byproduct_item_group ) ) {
            if( !names.empty() ) {
                names += ui_txt( ", " );
            }
            names += t->nname( 1 );
        }
        if( !names.empty() ) {
            s.detail_lines.push_back( ui_tag( ui_txt( "Byproducts: " ), "ui_secondary" ) +
                                      names );
        }
    }
    if( !con.pre_note.empty() ) {
        s.detail_lines.push_back( ui_tag( ui_txt( "Note: " ), "ui_secondary" ) +
                                  con.pre_note.translated() );
    }
    if( !a.light ) {
        s.detail_lines.push_back( colorize( ui_txt( "Too dark to build here." ),
                                            c_yellow ) );
    }
    if( s.fold_open ) {
        const cgroup *g = sel_group();
        if( g ) {
            for( const construction *v : g->variants ) {
                if( v == &con ) {
                    continue;
                }
                s.detail_lines.push_back( string_format( "%s %s (%s %s)", ui_txt( "Variant:" ),
                                          result_name( *v ), ui_txt( "start:" ),
                                          pre_names( *v ) ) );
            }
        }
    }
    s.detail_sig = string_format( "%s/%d/%d/%.0f/%d", con.str_id.str(), s.cell_sel,
                                  static_cast<int>( s.fold_open ), width,
                                  static_cast<int>( a.light ) );
}

void draw_preview()
{
    cstate &s = cs();
    const cgroup *grp = sel_group();
    const int gi = sel_group_index();
    if( gi < 0 || grp == nullptr ) {
        return;
    }
    const avail &a = s.avail[gi];
    for( int d = 0; d < kDirs; ++d ) {
        if( a.green[d] ) {
            g->draw_highlight( cell_pos( d ) );
        }
    }
    int d = s.cell_sel;
    if( s.hover_cell ) {
        const int h = dir_of( *s.hover_cell );
        if( h >= 0 && a.green[h] ) {
            d = h;
        }
    }
    if( d < 0 || d >= kDirs || !a.green[d] ) {
        return;
    }
    const construction &con = *a.con[d];
    const tripoint_bub_ms p = cell_pos( d );
    if( s.blink && !con.post_terrain.empty() ) {
        if( con.post_is_furniture ) {
            g->draw_furniture_override( p, furn_str_id( con.post_terrain ) );
        } else {
            g->draw_terrain_override( p, ter_str_id( con.post_terrain ) );
        }
    }
    g->draw_highlight( p );
}

void activate()
{
    cstate &s = cs();
    s.active = true;
    s.saved_offset = get_avatar().view_offset;
    s.blink = true;
    tilecontext->set_disable_occlusion( true );
    s.preview = make_shared_fast<game::draw_callback_t>( []() {
        draw_preview();
    } );
    g->add_draw_callback( s.preview );
    g->invalidate_main_ui_adaptor();
}

// --------------------------------------------------------------------- draw --
bool clicks_ok()
{
    return !ImGui::GetIO().WantTextInput;
}

bool rect_hovered( const ImVec2 &mn, const ImVec2 &mx )
{
    return ImGui::IsMouseHoveringRect( mn, mx, false );
}

bool rect_clicked( const ImVec2 &mn, const ImVec2 &mx )
{
    return clicks_ok() && ImGui::IsMouseHoveringRect( mn, mx, false ) &&
           ImGui::IsMouseClicked( ImGuiMouseButton_Left );
}

std::optional<tripoint_bub_ms> mouse_to_map( const ImVec2 &m )
{
    const window_dimensions dim = get_window_dimensions( g->w_terrain );
    const point rel( static_cast<int>( m.x ) - dim.window_pos_pixel.x,
                     static_cast<int>( m.y ) - dim.window_pos_pixel.y );
    if( rel.x < 0 || rel.y < 0 || rel.x >= dim.window_size_pixel.x ||
        rel.y >= dim.window_size_pixel.y ) {
        return std::nullopt;
    }
    // The map is shifted so the player sits in the strip, not at the terrain
// window's centre; screen_to_player must use the shifted view centre.
    const avatar &u = get_avatar();
    const point_bub_ms view_center( point( u.pos_bub().x() + u.view_offset.x(),
                                           u.pos_bub().y() + u.view_offset.y() ) );
    const point_bub_ms p = cata_tiles::screen_to_player( rel, dim.scaled_font_size,
                            dim.window_size_pixel, view_center,
                            g->is_tileset_isometric() );
    const tripoint_bub_ms t( p, u.pos_bub().z() );
    if( dir_of( t ) < 0 ) {
        return std::nullopt;
    }
    return t;
}

void draw_map_strip( const ImVec2 &mn, const ImVec2 &size )
{
    cstate &s = cs();
    avatar &u = get_avatar();
    const window_dimensions dim = get_window_dimensions( g->w_terrain );
    const point center( static_cast<int>( mn.x + size.x * 0.5f ) - dim.window_pos_pixel.x,
                        static_cast<int>( mn.y + size.y * 0.5f ) - dim.window_pos_pixel.y );
    const point_bub_ms target = cata_tiles::screen_to_player( center, dim.scaled_font_size,
                                 dim.window_size_pixel, u.pos_bub().xy(),
                                 g->is_tileset_isometric() );
    const tripoint_rel_ms off( u.pos_bub().xy() - target, 0 );
    if( u.view_offset != off ) {
        u.view_offset = off;
        g->invalidate_main_ui_adaptor();
    }
    const int blink_ms = std::max( 50, get_option<int>( "BLINK_SPEED" ) );
    const bool blink = ( static_cast<int>( ImGui::GetTime() * 1000.0 ) / blink_ms ) % 2 == 0;
    if( blink != s.blink ) {
        s.blink = blink;
        g->invalidate_main_ui_adaptor();
    }

    ImGui::SetCursorScreenPos( mn );
    ImGui::InvisibleButton( "##construct_map", size );
    // Resolve hover and clicks from the rect, not the item state: the shell's
    // game input can reset the item's hover between frames.
    const bool hovered = ImGui::IsMouseHoveringRect(
                             mn, ImVec2( mn.x + size.x, mn.y + size.y ), false );
    std::optional<tripoint_bub_ms> under;
    if( hovered ) {
        under = mouse_to_map( ImGui::GetIO().MousePos );
        if( under ) {
            if( !s.hover_cell || *s.hover_cell != *under ) {
                s.hover_cell = under;
                g->invalidate_main_ui_adaptor();
            }
        } else if( s.hover_cell ) {
            s.hover_cell.reset();
            g->invalidate_main_ui_adaptor();
        }
    } else if( s.hover_cell ) {
        s.hover_cell.reset();
        g->invalidate_main_ui_adaptor();
    }
    // IsItemClicked() can miss clicks that the game's input also sees; resolve
    // the cell from the mouse position and act on the press itself.
    if( clicks_ok() && hovered && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) && under ) {
        const int d = dir_of( *under );
        const int gi = sel_group_index();
        if( d >= 0 && gi >= 0 && s.avail[gi].green[d] ) {
            s.cell_sel = d;
            s.focus = 2;
            s.detail_sig.clear();
            g->invalidate_main_ui_adaptor();
        }
    }
}

void draw_rail( ImDrawList *dl, const ImVec2 &mn, const ImVec2 &mx, float S )
{
    cstate &s = cs();
    const float row_h = S * 1.35f;
    const float pad = S * 0.6f;
    const int count = static_cast<int>( s.cats.size() );
    const int visible = std::max( 1, static_cast<int>( ( mx.y - mn.y - pad * 2.0f ) / row_h ) );
    s.rail_scroll = std::max( 0, std::min( s.rail_scroll, std::max( 0, count - visible ) ) );
    if( rect_hovered( mn, mx ) && !ImGui::GetIO().WantTextInput ) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if( wheel != 0.0f ) {
            s.rail_scroll = std::max( 0, std::min( s.rail_scroll + ( wheel > 0.0f ? -1 : 1 ),
                                                   std::max( 0, count - visible ) ) );
        }
    }
    dl->PushClipRect( mn, mx );
    float y = mn.y + pad;
    for( int i = s.rail_scroll; i < count && i < s.rail_scroll + visible; ++i ) {
        const ccat &c = s.cats[static_cast<size_t>( i )];
        const ImVec2 rmn( mn.x, y );
        const ImVec2 rmx( mx.x, y + row_h );
        const bool on = i == s.cat_sel;
        const bool hov = rect_hovered( rmn, rmx );
        if( on ) {
            dl->AddRectFilled( rmn, rmx, kSelBg );
            dl->AddRectFilled( ImVec2( rmn.x + 2.0f, rmn.y ), ImVec2( rmn.x + 5.0f, rmx.y ),
                               kAccent );
        } else if( hov ) {
            dl->AddRectFilled( rmn, rmx, kHoverBg );
        }
        const float x = mn.x + pad;
        text( dl, ImVec2( x, y + ( row_h - S ) * 0.5f ), c.name, kText );
        int buildable = 0;
        for( int gi : c.groups ) {
            if( s.avail[gi].count > 0 ) {
                ++buildable;
            }
        }
        const std::string cnt = buildable > 0 ?
                                string_format( "%d/%d", buildable, static_cast<int>( c.groups.size() ) ) :
                                string_format( "%d", static_cast<int>( c.groups.size() ) );
        const float cw = text_w( cnt.c_str(), S );
        text( dl, ImVec2( mx.x - pad - cw, y + ( row_h - S ) * 0.5f ), cnt,
              buildable > 0 ? kTextSecondary : kTextDisabled );
        if( rect_clicked( rmn, rmx ) && !on ) {
            s.cat_sel = i;
            s.list_sel = 0;
            s.list_scroll = 0;
            s.focus = 0;
            rebuild_rows();
        }
        y += row_h;
    }
    dl->PopClipRect();
}

void draw_list( ImDrawList *dl, const ImVec2 &mn, const ImVec2 &mx, float S )
{
    cstate &s = cs();
    const float pad = S * 0.6f;
    const float search_h = S * 1.7f;
    const float toggle_h = S * 1.35f;
    const float row_h = S * 1.5f;
    // Search box.
    dl->AddRectFilled( ImVec2( mn.x, mn.y ), ImVec2( mx.x, mn.y + search_h ), IM_COL32( 22, 21, 20, 255 ) );
    ImGui::SetCursorScreenPos( ImVec2( mn.x + pad, mn.y + ( search_h - S ) * 0.5f - S * 0.2f ) );
    ImGui::PushID( "construct_search" );
    ImGui::SetNextItemWidth( mx.x - mn.x - pad * 2.0f );
    if( s.filter_focus ) {
        ImGui::SetKeyboardFocusHere();
        s.filter_focus = false;
    }
    char buf[128];
    std::snprintf( buf, sizeof( buf ), "%s", s.filter.c_str() );
    if( ImGui::InputTextWithHint( "##filter", ui_txt( "Search name / ID" ), buf,
                                  sizeof( buf ) ) ) {
        s.filter = buf;
        s.list_sel = 0;
        s.list_scroll = 0;
        rebuild_rows();
        g->invalidate_main_ui_adaptor();
    }
    ImGui::PopID();

    // Toggles.
    float ty = mn.y + search_h + S * 0.25f;
    const ImVec2 tmn( mn.x + pad, ty );
    const float tw = text_w( ui_txt( "Only buildable here" ), S ) + S * 1.6f;
    const ImVec2 tmx( mn.x + pad + tw, ty + toggle_h );
    if( rect_hovered( tmn, tmx ) ) {
        dl->AddRectFilled( tmn, tmx, kHoverBg );
    }
    const ImVec2 box( tmn.x + S * 0.2f, ty + ( toggle_h - S * 0.8f ) * 0.5f );
    dl->AddRect( box, ImVec2( box.x + S * 0.8f, box.y + S * 0.8f ), kLine, 1.0f );
    if( s.hide_unbuildable ) {
        dl->AddRectFilled( ImVec2( box.x + 2.0f, box.y + 2.0f ),
                           ImVec2( box.x + S * 0.8f - 2.0f, box.y + S * 0.8f - 2.0f ), kAccent );
    }
    text( dl, ImVec2( box.x + S * 1.1f, ty + ( toggle_h - S ) * 0.5f ),
          ui_txt( "Only buildable here" ), kTextSecondary, 0.9f );
    if( rect_clicked( tmn, tmx ) ) {
        s.hide_unbuildable = !s.hide_unbuildable;
        s.list_sel = 0;
        rebuild_rows();
    }
    const ImVec2 smn( mx.x - pad - text_w( ui_txt( "Buildable first" ), S ) -
                      S * 1.6f, ty );
    const ImVec2 smx( mx.x - pad, ty + toggle_h );
    if( rect_hovered( smn, smx ) ) {
        dl->AddRectFilled( smn, smx, kHoverBg );
    }
    const ImVec2 sbox( smn.x + S * 0.2f, ty + ( toggle_h - S * 0.8f ) * 0.5f );
    dl->AddRect( sbox, ImVec2( sbox.x + S * 0.8f, sbox.y + S * 0.8f ), kLine, 1.0f );
    if( s.sort_buildable ) {
        dl->AddRectFilled( ImVec2( sbox.x + 2.0f, sbox.y + 2.0f ),
                           ImVec2( sbox.x + S * 0.8f - 2.0f, sbox.y + S * 0.8f - 2.0f ), kAccent );
    }
    text( dl, ImVec2( sbox.x + S * 1.1f, ty + ( toggle_h - S ) * 0.5f ),
          ui_txt( "Buildable first" ), kTextSecondary, 0.9f );
    if( rect_clicked( smn, smx ) ) {
        s.sort_buildable = !s.sort_buildable;
        rebuild_rows();
    }

    const float rows_top = ty + toggle_h + S * 0.2f;
    const int visible = std::max( 1, static_cast<int>( ( mx.y - S * 0.4f - rows_top ) / row_h ) );
    s.list_visible = visible;
    const int total = static_cast<int>( s.rows.size() );
    if( s.list_sel >= 0 ) {
        s.list_scroll = std::max( 0, std::min( s.list_scroll, s.list_sel ) );
        if( s.list_sel < s.list_scroll ) {
            s.list_scroll = s.list_sel;
        } else if( s.list_sel >= s.list_scroll + visible ) {
            s.list_scroll = s.list_sel - visible + 1;
        }
    }
    if( rect_hovered( ImVec2( mn.x, rows_top ), mx ) && !ImGui::GetIO().WantTextInput ) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if( wheel != 0.0f ) {
            s.list_scroll = std::max( 0, std::min( total - visible,
                                                   s.list_scroll + ( wheel > 0.0f ? -1 : 1 ) ) );
        }
    }
    s.list_scroll = std::max( 0, std::min( s.list_scroll, std::max( 0, total - visible ) ) );
    dl->PushClipRect( ImVec2( mn.x, rows_top ), ImVec2( mx.x, mx.y ) );
    float y = rows_top;
    for( int i = s.list_scroll; i < total && i < s.list_scroll + visible; ++i ) {
        const int gi = s.rows[static_cast<size_t>( i )];
        const cgroup &grp = s.groups[gi];
        const avail &a = s.avail[gi];
        const ImVec2 rmn( mn.x, y );
        const ImVec2 rmx( mx.x, y + row_h );
        const bool on = i == s.list_sel;
        const bool hov = rect_hovered( rmn, rmx );
        if( on ) {
            dl->AddRectFilled( rmn, rmx, kSelBg );
            dl->AddRectFilled( ImVec2( rmn.x + 2.0f, rmn.y ), ImVec2( rmn.x + 5.0f, rmx.y ),
                               kAccent );
        } else if( hov ) {
            dl->AddRectFilled( rmn, rmx, kHoverBg );
        }
        float x = mn.x + pad;
        // Result symbol of the root variant.
        char32_t glyph = 0;
        nc_color gcol = c_light_gray;
        if( grp.root && !grp.root->post_terrain.empty() ) {
            if( grp.root->post_is_furniture ) {
                const furn_t &f = furn_str_id( grp.root->post_terrain ).obj();
                glyph = f.symbol();
                gcol = f.color();
            } else {
                const ter_t &t = ter_str_id( grp.root->post_terrain ).obj();
                glyph = t.symbol();
                gcol = t.color();
            }
        }
        if( glyph ) {
            const std::string gs = utf32_to_utf8( static_cast<uint32_t>( glyph ) );
            text( dl, ImVec2( x, y + ( row_h - S ) * 0.5f ), gs, nc_u32( gcol ) );
            x += S * 1.2f;
        }
        const float right_w = text_w( "8/8", S );
        float name_w = mx.x - pad - right_w - S * 0.6f - x;
        std::string name = grp.name;
        while( name.size() > 1 && text_w( name.c_str(), S ) > name_w ) {
            size_t i = name.size() - 1;
            while( i > 0 && ( static_cast<unsigned char>( name[i] ) & 0xC0 ) == 0x80 ) {
                --i;
            }
            name.erase( i );
        }
        text( dl, ImVec2( x, y + ( row_h - S ) * 0.5f ), name,
              a.count > 0 ? kText : kTextDisabled );
        const std::string cnt = a.count > 0 ? string_format( "%d/8", a.count ) :
                                ui_txt( "\u2014" );
        const float cw = text_w( cnt.c_str(), S );
        text( dl, ImVec2( mx.x - pad - cw, y + ( row_h - S ) * 0.5f ), cnt,
              a.count > 0 ? kText : kTextDisabled );
        if( rect_clicked( rmn, rmx ) ) {
            s.list_sel = i;
            s.focus = 1;
            ensure_cell();
            s.detail_sig.clear();
            g->invalidate_main_ui_adaptor();
        }
        y += row_h;
    }
    if( s.rows.empty() ) {
        text( dl, ImVec2( mn.x + pad, rows_top + S * 0.5f ),
              ui_txt( "Nothing to build here." ), kTextSecondary );
    }
    dl->PopClipRect();
}

void detail_right_lines( const construction &con, std::vector<std::string> &out,
                         float width )
{
    avatar &u = get_avatar();
    const inventory &inv = u.crafting_inventory();
    if( con.required_skills.empty() ) {
        out.push_back( ui_tag( ui_txt( "Skills: none" ), "ui_secondary" ) );
    } else {
        std::string line = ui_tag( ui_txt( "Skills: " ), "ui_secondary" );
        bool first = true;
        for( const auto &pr : con.required_skills ) {
            if( !first ) {
                line += ui_txt( ", " );
            }
            first = false;
            const int lvl = u.get_skill_level( pr.first );
            line += colorize( string_format( "%s %d/%d", pr.first->name(), lvl, pr.second ),
                              lvl >= pr.second ? c_green : c_red );
        }
        out.push_back( line );
    }
    con.requirements->can_make_with_inventory( inv, is_crafting_component, 1,
            craft_flags::none, false );
    const std::vector<std::string> tools = con.requirements->get_folded_tools_list(
            width, c_white, inv );
    out.insert( out.end(), tools.begin(), tools.end() );
}

void draw_detail( ImDrawList *dl, const ImVec2 &mn, const ImVec2 &mx, float S )
{
    cstate &s = cs();
    const float pad = S * 0.6f;
    const float line_h = S * 1.28f;
    const cgroup *grp = sel_group();
    if( !grp ) {
        text( dl, ImVec2( mn.x + pad, mn.y + pad ), ui_txt( "Nothing to build here." ),
              kTextSecondary );
        return;
    }
    const int gi = sel_group_index();
    const avail &a = s.avail[gi];
    const bool has_cell = s.cell_sel >= 0 && s.cell_sel < kDirs && a.green[s.cell_sel];
    const construction *con = has_cell ? a.con[s.cell_sel] : grp->root;
    if( !con ) {
        text( dl, ImVec2( mn.x + pad, mn.y + pad ), ui_txt( "Nothing to build here." ),
              kTextSecondary );
        return;
    }
    const float w = mx.x - mn.x - pad * 2.0f;
    float y = mn.y + pad;
    // Group name.
    for( const std::vector<span> &row : wrap_markup( colorize( grp->name, c_white ),
            w, 1.0f, kText ) ) {
        float cx = mn.x + pad;
        for( const span &sp : row ) {
            const float sz = S * 1.16f;
            dl->AddText( nullptr, sz, ImVec2( cx, y ), sp.color, sp.text.c_str() );
            cx += text_w( sp.text.c_str(), sz );
        }
        y += S * 1.5f;
    }
    // Time.
    const std::vector<std::string> time_lines = con->get_folded_time_string(
                static_cast<int>( w ) );
    std::string time_line = ui_tag( ui_txt( "Time: " ), "ui_secondary" );
    for( const std::string &tl : time_lines ) {
        time_line += tl + " ";
    }
    y = draw_lines_at( dl, mn.x + pad, y, w, { time_line }, kText, line_h );
    // Stage chain.
    if( grp->variants.size() > 1 ) {
        std::string chain = ui_tag( ui_txt( "Stages: " ), "ui_secondary" );
        const auto add = [&]( const construction *v ) {
            chain += ( v == con ? colorize( result_name( *v ), c_white ) : ui_tag( result_name( *v ), "ui_secondary" ) );
        };
        if( grp->variants.size() <= 5 ) {
            for( size_t i = 0; i < grp->variants.size(); ++i ) {
                if( i > 0 ) {
                    chain += ui_tag( ui_txt( " > " ), "ui_secondary" );
                }
                add( grp->variants[i] );
            }
        } else {
            add( grp->variants.front() );
            chain += ui_tag( ui_txt( " \u2026 " ), "ui_secondary" );
            if( con != grp->variants.front() && con != grp->variants.back() ) {
                add( con );
                chain += ui_tag( ui_txt( " \u2026 " ), "ui_secondary" );
            }
            add( grp->variants.back() );
        }
        y = draw_lines_at( dl, mn.x + pad, y, w, { chain }, kText, line_h );
    }
    // Result and starting terrain.
    y = draw_lines_at( dl, mn.x + pad, y, w,
    { ui_tag( ui_txt( "Result: " ), "ui_secondary" ) + colorize( result_name( *con ), c_white ) },
    kText, line_h );
    const bool match = has_cell ? pre_matches( *con, cell_pos( s.cell_sel ) ) : true;
    std::string pre_line = ui_tag( ui_txt( "Start: " ), "ui_secondary" ) +
                           colorize( pre_names( *con ), match ? c_green : c_red );
    if( has_cell ) {
        pre_line += colorize( match ? ui_txt( " (matched)" ) : ui_txt( " (not matched)" ),
                              match ? c_green : c_red );
    }
    y = draw_lines_at( dl, mn.x + pad, y, w, { pre_line }, kText, line_h );

    // 3x3 box of adjacent cells.  Green = buildable right now, gray = not.
    const float cell = S * 1.46f;
    const float gap = 2.0f;
    const float box_w = cell * 3.0f + gap * 2.0f;
    const float box_h = box_w;
    const bool narrow = w < 700.0f * ( S / 26.0f );
    const float box_x = mn.x + pad;
    const float box_y = y;
    for( int r = 0; r < 3; ++r ) {
        for( int c = 0; c < 3; ++c ) {
            const ImVec2 cmn( box_x + c * ( cell + gap ), box_y + r * ( cell + gap ) );
            const ImVec2 cmx( cmn.x + cell, cmn.y + cell );
            const int d = kBoxDir[r][c];
            if( d < 0 ) {
                dl->AddRectFilled( cmn, cmx, IM_COL32( 40, 39, 37, 255 ) );
                dl->AddRect( cmn, cmx, kLine, 1.0f );
                const std::string me = "\u25cf";
                const float mw = text_w( me.c_str(), S );
                text( dl, ImVec2( cmn.x + ( cell - mw ) * 0.5f,
                                  cmn.y + ( cell - S ) * 0.5f ), me, kTextSecondary );
                continue;
            }
            const tripoint_bub_ms p = cell_pos( d );
            const bool green = a.green[d];
            const ImU32 fill = green ? IM_COL32( 40, 62, 44, 255 ) : IM_COL32( 40, 39, 37, 255 );
            dl->AddRectFilled( cmn, cmx, fill );
            dl->AddRect( cmn, cmx, kLine, 1.0f );
            // Current tile glyph.
            const furn_id fid = get_map().furn( p );
            std::string glyph;
            nc_color gcol = c_light_gray;
            if( fid ) {
                glyph = utf32_to_utf8( static_cast<uint32_t>( fid->symbol() ) );
                gcol = fid->color();
            } else {
                const ter_id tid = get_map().ter( p );
                glyph = utf32_to_utf8( static_cast<uint32_t>( tid->symbol() ) );
                gcol = tid->color();
            }
            const float gw = text_w( glyph.c_str(), S );
            text( dl, ImVec2( cmn.x + ( cell - gw ) * 0.5f, cmn.y + ( cell - S ) * 0.5f ),
                  glyph, nc_u32( gcol ) );
            if( green ) {
                dl->AddRect( ImVec2( cmn.x + 1.0f, cmn.y + 1.0f ),
                             ImVec2( cmx.x - 1.0f, cmx.y - 1.0f ), kAccent, 1.0f );
            }
            if( green && rect_hovered( cmn, cmx ) ) {
                dl->AddRect( cmn, cmx, kTextSecondary, 1.0f );
                const tripoint_bub_ms hp = cell_pos( d );
                if( !s.hover_cell || *s.hover_cell != hp ) {
                    s.hover_cell = hp;
                    g->invalidate_main_ui_adaptor();
                }
            }
            if( d == s.cell_sel ) {
                dl->AddRect( ImVec2( cmn.x - 1.0f, cmn.y - 1.0f ),
                             ImVec2( cmx.x + 1.0f, cmx.y + 1.0f ), kText, 2.0f );
            }
            if( rect_clicked( cmn, cmx ) && green ) {
                s.cell_sel = d;
                s.focus = 2;
                s.detail_sig.clear();
                g->invalidate_main_ui_adaptor();
            }
        }
    }
    // Skills and tools to the right of the box, or below it when narrow.
    std::vector<std::string> right;
    detail_right_lines( *con, right, narrow ? w : w - box_w - S * 0.8f );
    const float right_x = narrow ? mn.x + pad : box_x + box_w + S * 0.8f;
    const float right_y = narrow ? box_y + box_h + S * 0.4f : box_y;
    const float right_w = narrow ? w : w - box_w - S * 0.8f;
    const float right_end = draw_lines_at( dl, right_x, right_y, right_w, right,
                                           kText, line_h );
    const float below = narrow ? right_end : std::max( box_y + box_h, right_end );
    const float scroll_top = below + S * 0.3f;
    const float footer_h = S * 3.0f;
    const float scroll_h = std::max( 0.0f, mx.y - pad - footer_h - scroll_top );
    const float sig_w = static_cast<float>( static_cast<int>( w ) );
    if( s.detail_sig.empty() || s.detail_sig.find( string_format( "/%.0f/", sig_w ) ) ==
        std::string::npos ) {
        build_detail_lines( *con, a, w );
    }
    // Scrollable requirements.
    const int visible = std::max( 1, static_cast<int>( scroll_h / line_h ) );
    s.detail_visible = visible;
    std::vector<std::vector<std::vector<span>>> wrapped;
    int total = 0;
    for( const std::string &line : s.detail_lines ) {
        wrapped.push_back( wrap_markup( line, w, 1.0f, kText ) );
        total += static_cast<int>( wrapped.back().size() );
    }
    s.detail_scroll = std::max( 0, std::min( s.detail_scroll, std::max( 0, total - visible ) ) );
    if( rect_hovered( ImVec2( mn.x, scroll_top ), ImVec2( mx.x, scroll_top + scroll_h ) ) &&
        !ImGui::GetIO().WantTextInput ) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if( wheel != 0.0f ) {
            s.detail_scroll = std::max( 0, std::min( total - visible,
                                         s.detail_scroll + ( wheel > 0.0f ? -3 : 3 ) ) );
        }
    }
    dl->PushClipRect( ImVec2( mn.x, scroll_top ),
                      ImVec2( mx.x, scroll_top + scroll_h ) );
    float sy = scroll_top - s.detail_scroll * line_h;
    int drawn = 0;
    for( const auto &row_set : wrapped ) {
        for( const std::vector<span> &row : row_set ) {
            if( drawn >= visible ) {
                break;
            }
            if( sy + line_h > scroll_top && sy < scroll_top + scroll_h ) {
                float cx = mn.x + pad;
                for( const span &sp : row ) {
                    text( dl, ImVec2( cx, sy + line_h * 0.1f ), sp.text, sp.color );
                    cx += text_w( sp.text.c_str(), ImGui::GetFontSize() );
                }
                ++drawn;
            }
            sy += line_h;
        }
        if( drawn >= visible ) {
            break;
        }
    }
    dl->PopClipRect();

    // Fold row.
    const float fold_y = mx.y - pad - footer_h + S * 0.1f;
    const std::string fold_label = string_format( "%s %s (%d)",
                                 s.fold_open ? "\u25be" : "\u25b8",
                                 ui_txt( "Other stages / variants" ),
                                 static_cast<int>( grp->variants.size() ) - 1 );
    if( grp->variants.size() > 1 ) {
        text( dl, ImVec2( mn.x + pad, fold_y ), fold_label, kTextSecondary, 0.92f );
        if( rect_clicked( ImVec2( mn.x + pad, fold_y ),
                          ImVec2( mn.x + pad + text_w( fold_label.c_str(), S * 0.92f ),
                                  fold_y + S * 1.2f ) ) ) {
            s.fold_open = !s.fold_open;
            s.detail_sig.clear();
        }
    }

    // Footer: selected cell and build button.
    const float footer_y = mx.y - pad - S * 2.1f;
    if( a.count == 0 ) {
        text( dl, ImVec2( mn.x + pad, footer_y ),
              ui_txt( "No buildable position here." ), nc_u32( c_yellow ), 0.92f );
    } else if( has_cell ) {
        const tripoint_bub_ms p = cell_pos( s.cell_sel );
        const std::string sel = string_format( "%s %s, %s \u2192 %s",
                                               ui_txt( "Selected: " ), dir_name( s.cell_sel ),
                                               get_map().ter( p )->name(), result_name( *con ) );
        text( dl, ImVec2( mn.x + pad, footer_y ), sel, kTextSecondary, 0.92f );
    } else {
        text( dl, ImVec2( mn.x + pad, footer_y ),
              ui_txt( "Selected: no buildable cell" ), kTextSecondary, 0.92f );
    }
    const std::string hint = ui_txt( "left/right column  up/down select  enter build  esc back" );
    text( dl, ImVec2( mn.x + pad, footer_y + S * 1.1f ), hint, kTextSecondary, 0.82f );

    const float btn_w = S * 7.5f;
    const float btn_h = S * 1.9f;
    const ImVec2 bmn( mx.x - pad - btn_w, footer_y + S * 0.2f );
    const ImVec2 bmx( bmn.x + btn_w, bmn.y + btn_h );
    const bool enabled = has_cell && s.cell_sel >= 0 && a.green[s.cell_sel] && !s.pending;
    dl->AddRectFilled( bmn, bmx, enabled ? IM_COL32( 46, 104, 58, 255 ) :
                       IM_COL32( 48, 46, 44, 255 ) );
    dl->AddRect( bmn, bmx, enabled ? kAccent : kLine, 1.0f );
    const std::string btn = ui_txt( "Start building" );
    const float bw = text_w( btn.c_str(), S );
    text( dl, ImVec2( bmn.x + ( btn_w - bw ) * 0.5f, bmn.y + ( btn_h - S ) * 0.5f ),
          btn, enabled ? kText : kTextDisabled );
    if( rect_clicked( bmn, bmx ) && enabled ) {
        s.pending_con = a.con[s.cell_sel];
        s.pending_pos = cell_pos( s.cell_sel );
        s.pending = true;
        if( grp ) {
            uistate.last_construction = grp->id;
        }
        g->invalidate_main_ui_adaptor();
    }
}

void draw_sheet( const ImVec2 &mn, const ImVec2 &mx, float S )
{
    cstate &s = cs();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float k = S / 26.0f;
    const float body_h = mx.y - mn.y;
    float rail_w = 180.0f * k;
    float list_w = 340.0f * k;
    const float detail_min = 260.0f * k;
    if( rail_w + list_w + detail_min > mx.x - mn.x ) {
        const float scale = ( mx.x - mn.x - detail_min ) / ( rail_w + list_w );
        rail_w *= scale;
        list_w *= scale;
    }
    const float rail_x = mn.x;
    const float list_x = mn.x + rail_w;
    const float detail_x = list_x + list_w;
    const float detail_w = mx.x - detail_x;
    if( detail_w < 120.0f * k ) {
        return;
    }
    dl->AddLine( ImVec2( list_x, mn.y ), ImVec2( list_x, mn.y + body_h ), kLine );
    dl->AddLine( ImVec2( detail_x, mn.y ), ImVec2( detail_x, mn.y + body_h ), kLine );
    // Focus strip under the focused column header.
    const float fw = s.focus == 0 ? rail_w : ( s.focus == 1 ? list_w : detail_w );
    const float fx = s.focus == 0 ? rail_x : ( s.focus == 1 ? list_x : detail_x );
    dl->AddRectFilled( ImVec2( fx, mn.y ), ImVec2( fx + fw, mn.y + 3.0f * k ), kAccent );

    draw_rail( dl, ImVec2( rail_x, mn.y ), ImVec2( list_x, mn.y + body_h ), S );
    draw_list( dl, ImVec2( list_x, mn.y ), ImVec2( detail_x, mn.y + body_h ), S );
    // Detail sits in its own clip so the 3x3 box and footer never cross the list.
    dl->PushClipRect( ImVec2( detail_x, mn.y ), ImVec2( mx.x, mn.y + body_h ) );
    draw_detail( dl, ImVec2( detail_x, mn.y ), ImVec2( mx.x, mn.y + body_h ), S );
    dl->PopClipRect();
}

void draw_page()
{
    cstate &s = cs();
    if( !s.loaded ) {
        load_data();
    }
    if( s.refresh ) {
        s.refresh = false;
        refresh_avail();
        rebuild_rows();
        s.detail_sig.clear();
    }
    if( !s.active ) {
        activate();
    }
    const float S = ImGui::GetFontSize();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if( avail.x < S * 8.0f || avail.y < S * 4.0f ) {
        return;
    }
    int sheet_pct = uistate.construct_shell_sheet_pct;
    if( sheet_pct < 45 || sheet_pct > 88 ) {
        sheet_pct = 75;
    }
    const float sheet_h = avail.y * sheet_pct / 100.0f;
    const float map_h = avail.y - sheet_h;
    draw_map_strip( ImVec2( pos.x, pos.y ), ImVec2( avail.x, map_h ) );
    ImGui::SetCursorScreenPos( ImVec2( pos.x, pos.y + map_h ) );
    ImGui::BeginChild( "##construct_sheet", ImVec2( avail.x, sheet_h ), false,
                       ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    // Splitter: drag the sheet's top edge to trade map height for sheet height.
    constexpr float split_h = 6.0f;
    ImGui::SetCursorScreenPos( ImVec2( pos.x, pos.y + map_h ) );
    ImGui::InvisibleButton( "##construct_split", ImVec2( avail.x, split_h ) );
    if( ImGui::IsItemActive() ) {
        const float dy = ImGui::GetIO().MouseDelta.y;
        int pct = uistate.construct_shell_sheet_pct;
        if( pct < 45 || pct > 88 ) {
            pct = 75;
        }
        pct = std::max( 45, std::min( 88, pct - static_cast<int>( dy * 100.0f / avail.y +
                            ( dy > 0.0f ? 0.5f : -0.5f ) ) ) );
        uistate.construct_shell_sheet_pct = pct;
    }
    if( ImGui::IsItemHovered() ) {
        ImGui::SetMouseCursor( ImGuiMouseCursor_ResizeNS );
    }
    ImGui::GetWindowDrawList()->AddLine( ImVec2( pos.x, pos.y + map_h + split_h - 1.0f ),
                                         ImVec2( pos.x + avail.x, pos.y + map_h + split_h - 1.0f ),
                                         kLine );
    draw_sheet( ImVec2( pos.x, pos.y + map_h + split_h ),
                ImVec2( pos.x + avail.x, pos.y + avail.y ), S );
    ImGui::EndChild();
}

} // namespace

// ------------------------------------------------------------------ public --
void construct_on_open()
{
    cstate &s = cs();
    s.refresh = true;
    s.filter_focus = false;
    s.pending = false;
    s.pending_con = nullptr;
}

void open_construct()
{
    construct_on_open();
    open_shell( hub::page::construct );
}

void construct_page_leave()
{
    cstate &s = cs();
    if( !s.active ) {
        return;
    }
    s.active = false;
    s.preview.reset();
    if( !s.cats.empty() ) {
        uistate.construction_tab = s.cats[static_cast<size_t>( s.cat_sel )].id;
    }
    get_avatar().view_offset = s.saved_offset;
    tilecontext->set_disable_occlusion( false );
    g->invalidate_main_ui_adaptor();
}

bool construct_has_pending()
{
    cstate &s = cs();
    return s.pending && s.pending_con != nullptr;
}

bool construct_take_pending( const construction *&con, tripoint_bub_ms &pos )
{
    cstate &s = cs();
    if( !s.pending || s.pending_con == nullptr ) {
        return false;
    }
    con = s.pending_con;
    pos = s.pending_pos;
    s.pending = false;
    s.pending_con = nullptr;
    return true;
}

void draw_construct_page()
{
    draw_page();
}

char_input construct_input( const std::string &action )
{
    cstate &s = cs();
    if( s.pending ) {
        return char_input::none;
    }
    if( ImGui::GetIO().WantTextInput ) {
        return char_input::none;
    }
    if( action == "QUIT" ) {
        return char_input::close_shell;
    }
    if( action == "UI_SHELL_FOCUS_LEFT" ) {
        // Inside the 3x3 grid the left arrow first walks the grid; only from
        // its west column does it leave for the build-object list.
        if( s.focus == 2 ) {
            int col = 0;
            int row = 0;
            if( s.cell_sel >= 0 && cell_coord( s.cell_sel, col, row ) ) {
                if( col == 0 ) {
                    s.focus = 1;
                } else {
                    move_cell( -1, 0 );
                }
            } else {
                s.focus = 1;
            }
            return char_input::none;
        }
        s.focus = std::max( 0, s.focus - 1 );
        return char_input::none;
    }
    if( action == "UI_SHELL_FOCUS_RIGHT" ) {
        if( s.focus == 2 ) {
            move_cell( 1, 0 );
            return char_input::none;
        }
        s.focus = std::min( 2, s.focus + 1 );
        return char_input::none;
    }
    if( action == "UI_SHELL_FOCUS_FILTER" ) {
        s.focus = 1;
        s.filter_focus = true;
        return char_input::none;
    }
    if( action == "UP" || action == "DOWN" ) {
        const int dir = action == "UP" ? -1 : 1;
        if( s.focus == 0 ) {
            s.cat_sel = std::max( 0, std::min( static_cast<int>( s.cats.size() ) - 1,
                                               s.cat_sel + dir ) );
            s.list_sel = 0;
            s.list_scroll = 0;
            rebuild_rows();
        } else if( s.focus == 1 ) {
            if( !s.rows.empty() ) {
                s.list_sel = std::max( 0, std::min( static_cast<int>( s.rows.size() ) - 1,
                                                    s.list_sel + dir ) );
                ensure_cell();
                s.detail_sig.clear();
                g->invalidate_main_ui_adaptor();
            }
        } else {
            move_cell( 0, dir );
        }
        return char_input::none;
    }
    if( action == "PAGE_UP" || action == "PAGE_DOWN" ) {
        const int dir = action == "PAGE_UP" ? -1 : 1;
        if( s.focus == 1 ) {
            s.list_sel = std::max( 0, std::min( static_cast<int>( s.rows.size() ) - 1,
                                                s.list_sel + dir * s.list_visible ) );
            ensure_cell();
            s.detail_sig.clear();
            g->invalidate_main_ui_adaptor();
        } else if( s.focus == 2 ) {
            s.detail_scroll = std::max( 0, s.detail_scroll + dir * s.detail_visible );
        }
        return char_input::none;
    }
    if( action == "HOME" || action == "END" ) {
        if( s.focus == 1 ) {
            s.list_sel = action == "HOME" ? 0 :
                         std::max( 0, static_cast<int>( s.rows.size() ) - 1 );
            ensure_cell();
            s.detail_sig.clear();
            g->invalidate_main_ui_adaptor();
        } else if( s.focus == 2 ) {
            s.detail_scroll = action == "HOME" ? 0 : 1000000;
        }
        return char_input::none;
    }
    if( action == "CONFIRM" ) {
        if( s.focus == 0 ) {
            s.focus = 1;
        } else if( s.focus == 1 ) {
            s.focus = 2;
            ensure_cell();
        } else {
            const int gi = sel_group_index();
            const cgroup *grp = sel_group();
            if( gi >= 0 && grp && s.cell_sel >= 0 && s.avail[gi].green[s.cell_sel] ) {
                s.pending_con = s.avail[gi].con[s.cell_sel];
                s.pending_pos = cell_pos( s.cell_sel );
                s.pending = true;
                uistate.last_construction = grp->id;
                g->invalidate_main_ui_adaptor();
            }
        }
        return char_input::none;
    }
    return char_input::none;
}

} // namespace ui_shell

#endif // TILES
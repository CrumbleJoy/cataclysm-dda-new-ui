#if defined( TILES )

#include "ui_shell.h"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "avatar.h"
#include "basecamp.h"
#include "calendar.h"
#include "catacharset.h"
#include "cata_imgui.h"
#include "cata_utility.h"
#include "character.h"
#include "color.h"
#include "coordinates.h"
#include "creature.h"
#include "display.h"
#include "faction.h"
#include "faction_camp.h"
#include "game.h"
#include "line.h"
#include "localized_comparator.h"
#include "map.h"
#include "mission_companion.h"
#include "mod_manager.h"
#include "mtype.h"
#include "npc.h"
#include "output.h"
#include "overmapbuffer.h"
#include "skill.h"
#include "string_formatter.h"
#include "talker.h"
#include "text_snippets.h"
#include "translations.h"
#include "uistate.h"
#include "units.h"
#include "vitamin.h"

namespace ui_shell
{
namespace
{

const char *ui_txt( const char *msgid )
{
    return pgettext( "ui_shell", msgid );
}

constexpr ImU32 kLine      = IM_COL32( 120, 118, 114, 41 );
constexpr ImU32 kSelBg     = IM_COL32( 74, 78, 76, 255 );
constexpr ImU32 kHoverBg   = IM_COL32( 58, 58, 62, 255 );
constexpr ImU32 kText          = IM_COL32( 230, 230, 230, 255 );
constexpr ImU32 kTextSecondary = IM_COL32( 205, 205, 205, 255 );
constexpr ImU32 kTextDisabled  = IM_COL32( 140, 140, 140, 255 );
constexpr ImU32 kClear     = IM_COL32( 0, 0, 0, 0 );

ImVec4 col4( ImU32 c )
{
    return ImGui::ColorConvertU32ToFloat4( c );
}

ImU32 nc_u32( nc_color c )
{
    const ImVec4 v = c;
    return ImGui::ColorConvertFloat4ToU32( v );
}

void wrapped_text( ImU32 col, const std::string &text )
{
    ImGui::PushStyleColor( ImGuiCol_Text, col4( col ) );
    ImGui::TextWrapped( "%s", text.c_str() );
    ImGui::PopStyleColor();
}

void field( const std::string &label, const std::string &value, ImU32 color = kText )
{
    ImGui::PushStyleColor( ImGuiCol_Text, col4( kTextSecondary ) );
    ImGui::TextUnformatted( label.c_str() );
    ImGui::PopStyleColor();
    ImGui::SameLine( 0.0f, 0.0f );
    ImGui::PushStyleColor( ImGuiCol_Text, col4( color ) );
    ImGui::TextWrapped( "%s", value.c_str() );
    ImGui::PopStyleColor();
}

void separator()
{
    ImGui::PushStyleColor( ImGuiCol_Separator, col4( kLine ) );
    ImGui::Separator();
    ImGui::PopStyleColor();
}

// ------------------------------------------------------------------- state --

enum class ftab : int {
    camp = 0,
    follower,
    faction,
    lore,
    creature,
    count
};

struct lore_entry {
    snippet_id id;
    std::string name;
};

struct faction_state {
    int tab = 0;
    int sel = 0;
    int focus = 1; // 0 = rail, 1 = list

    bool scroll_to_sel = false;
    bool reset_list = false;
    bool reset_detail = false;
    float scroll_req = 0.0f;
    bool scroll_home = false;
    bool scroll_end = false;

    std::string filter;
    bool filter_focus = false;

    bool renaming = false;
    bool rename_focus = false;
    std::string rename_buf;
    tripoint_abs_omt rename_camp;

    bool loaded = false;
    std::vector<tripoint_abs_omt> camps;
    std::vector<int> followers;
    std::vector<const faction *> factions;
    std::vector<lore_entry> lore;
    std::vector<mtype_id> creatures;
    std::vector<int> visible;

    bool pending = false;
    int pending_npc = -1;
    int pending_action = 0; // 1 talk, 2 radio talk, 3 camp mission
};

faction_state &fs()
{
    static faction_state s;
    return s;
}

int tab_count( int tab )
{
    const faction_state &s = fs();
    switch( static_cast<ftab>( tab ) ) {
        case ftab::camp:
            return static_cast<int>( s.camps.size() );
        case ftab::follower:
            return static_cast<int>( s.followers.size() );
        case ftab::faction:
            return static_cast<int>( s.factions.size() );
        case ftab::lore:
            return static_cast<int>( s.lore.size() );
        case ftab::creature:
            return static_cast<int>( s.creatures.size() );
        default:
            return 0;
    }
}

basecamp *selected_camp()
{
    faction_state &s = fs();
    if( s.tab != static_cast<int>( ftab::camp ) || s.sel < 0 ||
        s.sel >= static_cast<int>( s.visible.size() ) ) {
        return nullptr;
    }
    const int idx = s.visible[s.sel];
    if( idx < 0 || idx >= static_cast<int>( s.camps.size() ) ) {
        return nullptr;
    }
    std::optional<basecamp *> p = overmap_buffer.find_camp( s.camps[idx].xy() );
    return p ? *p : nullptr;
}

npc *selected_follower()
{
    faction_state &s = fs();
    if( s.tab != static_cast<int>( ftab::follower ) || s.sel < 0 ||
        s.sel >= static_cast<int>( s.visible.size() ) ) {
        return nullptr;
    }
    const int idx = s.visible[s.sel];
    if( idx < 0 || idx >= static_cast<int>( s.followers.size() ) ) {
        return nullptr;
    }
    return g->find_npc( character_id( s.followers[idx] ) );
}

const faction *selected_faction()
{
    faction_state &s = fs();
    if( s.tab != static_cast<int>( ftab::faction ) || s.sel < 0 ||
        s.sel >= static_cast<int>( s.visible.size() ) ) {
        return nullptr;
    }
    const int idx = s.visible[s.sel];
    if( idx < 0 || idx >= static_cast<int>( s.factions.size() ) ) {
        return nullptr;
    }
    return s.factions[idx];
}

const lore_entry *selected_lore()
{
    faction_state &s = fs();
    if( s.tab != static_cast<int>( ftab::lore ) || s.sel < 0 ||
        s.sel >= static_cast<int>( s.visible.size() ) ) {
        return nullptr;
    }
    const int idx = s.visible[s.sel];
    if( idx < 0 || idx >= static_cast<int>( s.lore.size() ) ) {
        return nullptr;
    }
    return &s.lore[idx];
}

const mtype *selected_creature()
{
    faction_state &s = fs();
    if( s.tab != static_cast<int>( ftab::creature ) || s.sel < 0 ||
        s.sel >= static_cast<int>( s.visible.size() ) ) {
        return nullptr;
    }
    const int idx = s.visible[s.sel];
    if( idx < 0 || idx >= static_cast<int>( s.creatures.size() ) ||
        s.creatures[idx].is_null() ) {
        return nullptr;
    }
    return &s.creatures[idx].obj();
}

std::string row_label( int idx )
{
    const faction_state &s = fs();
    switch( static_cast<ftab>( s.tab ) ) {
        case ftab::camp:
            if( idx >= 0 && idx < static_cast<int>( s.camps.size() ) ) {
                std::optional<basecamp *> p = overmap_buffer.find_camp( s.camps[idx].xy() );
                return p && *p ? ( *p )->camp_name() : std::string();
            }
            break;
        case ftab::follower:
            if( idx >= 0 && idx < static_cast<int>( s.followers.size() ) ) {
                npc *guy = g->find_npc( character_id( s.followers[idx] ) );
                return guy ? guy->disp_name() : std::string();
            }
            break;
        case ftab::faction:
            if( idx >= 0 && idx < static_cast<int>( s.factions.size() ) ) {
                return _( s.factions[idx]->name );
            }
            break;
        case ftab::lore:
            if( idx >= 0 && idx < static_cast<int>( s.lore.size() ) ) {
                return s.lore[idx].name;
            }
            break;
        default:
            break;
    }
    return std::string();
}

const char *empty_text( int tab )
{
    switch( static_cast<ftab>( tab ) ) {
        case ftab::camp:
            return _( "You have no camps" );
        case ftab::follower:
            return _( "You have no followers" );
        case ftab::faction:
            return _( "You don't know of any factions." );
        case ftab::lore:
            return _( "You haven't learned anything about the world." );
        case ftab::creature:
            return _( "You haven't recorded sightings of any creatures.  Taking photos can be a good way to keep track of them." );
        default:
            return "";
    }
}

bool tab_searchable( int tab )
{
    return tab == static_cast<int>( ftab::faction ) ||
           tab == static_cast<int>( ftab::lore ) ||
           tab == static_cast<int>( ftab::creature );
}

void rebuild_visible()
{
    faction_state &s = fs();
    s.visible.clear();
    const std::string q = s.filter;
    auto match = [&]( const std::string &name, const std::string &id ) {
        return q.empty() || lcmatch( name, q ) || lcmatch( id, q );
    };

    switch( static_cast<ftab>( s.tab ) ) {
        case ftab::camp:
            for( int i = 0; i < static_cast<int>( s.camps.size() ); ++i ) {
                s.visible.push_back( i );
            }
            break;
        case ftab::follower:
            for( int i = 0; i < static_cast<int>( s.followers.size() ); ++i ) {
                s.visible.push_back( i );
            }
            break;
        case ftab::faction:
            for( int i = 0; i < static_cast<int>( s.factions.size() ); ++i ) {
                if( match( _( s.factions[i]->name ), s.factions[i]->id.str() ) ) {
                    s.visible.push_back( i );
                }
            }
            break;
        case ftab::lore:
            for( int i = 0; i < static_cast<int>( s.lore.size() ); ++i ) {
                if( match( s.lore[i].name, s.lore[i].id.str() ) ) {
                    s.visible.push_back( i );
                }
            }
            break;
        case ftab::creature:
            for( int i = 0; i < static_cast<int>( s.creatures.size() ); ++i ) {
                if( s.creatures[i].is_null() ) {
                    continue;
                }
                const mtype &m = s.creatures[i].obj();
                if( match( m.nname(), s.creatures[i].str() ) ) {
                    s.visible.push_back( i );
                }
            }
            break;
        default:
            break;
    }

    const int count = static_cast<int>( s.visible.size() );
    s.sel = count == 0 ? 0 : std::clamp( s.sel, 0, count - 1 );
    s.scroll_to_sel = true;
    s.reset_list = true;
    s.reset_detail = true;
}

void load_data()
{
    faction_state &s = fs();
    avatar &u = get_avatar();
    g->validate_camps();
    g->validate_npc_followers();

    s.camps.clear();
    const faction *yours = u.get_faction();
    for( const tripoint_abs_omt &p : u.camps ) {
        std::optional<basecamp *> c = overmap_buffer.find_camp( p.xy() );
        if( !c || !*c ) {
            continue;
        }
        if( yours != nullptr && ( *c )->get_owner() != yours->id ) {
            continue;
        }
        s.camps.push_back( p );
    }

    s.followers.clear();
    for( const character_id &id : g->get_follower_list() ) {
        shared_ptr_fast<npc> guy = overmap_buffer.find_npc( id );
        if( guy ) {
            s.followers.push_back( id.get_value() );
        }
    }

    s.factions.clear();
    for( const auto &e : g->faction_manager_ptr->all() ) {
        if( e.second.known_by_u && e.second.id != faction_id( "your_followers" ) ) {
            s.factions.push_back( &e.second );
        }
    }

    s.lore.clear();
    for( const snippet_id &id : u.get_snippets() ) {
        std::optional<translation> name = SNIPPET.get_name_by_id( id );
        if( name.has_value() && !name->empty() ) {
            s.lore.push_back( { id, name->translated() } );
        }
    }
    std::sort( s.lore.begin(), s.lore.end(), []( const lore_entry & a, const lore_entry & b ) {
        return localized_compare( a.name, b.name );
    } );

    s.creatures.clear();
    for( const mtype_id &id : u.get_known_monsters() ) {
        if( !id.is_null() ) {
            s.creatures.push_back( id );
        }
    }
    std::sort( s.creatures.begin(), s.creatures.end(),
    []( const mtype_id & a, const mtype_id & b ) {
        return localized_compare( a.obj().nname(), b.obj().nname() );
    } );

    s.renaming = false;
    s.rename_focus = false;
    s.loaded = true;
    rebuild_visible();
}

void set_tab( int tab )
{
    faction_state &s = fs();
    if( tab < 0 || tab >= static_cast<int>( ftab::count ) || tab == s.tab ) {
        return;
    }
    s.tab = tab;
    s.sel = 0;
    s.filter.clear();
    s.filter_focus = false;
    s.renaming = false;
    s.reset_list = true;
    s.reset_detail = true;
    rebuild_visible();
}

// ------------------------------------------------------------------ rename --

void cancel_rename( faction_state &s )
{
    s.renaming = false;
    s.rename_focus = false;
}

void commit_rename( faction_state &s )
{
    std::optional<basecamp *> p = overmap_buffer.find_camp( s.rename_camp.xy() );
    if( p && *p ) {
        if( !s.rename_buf.empty() ) {
            const utf8_wrapper name( s.rename_buf );
            ( *p )->set_name( name.substr( 0, std::min<size_t>( 25, name.size() ) ).str() );
        }
    }
    s.renaming = false;
    s.rename_focus = false;
}

void start_rename( faction_state &s, basecamp *camp )
{
    if( camp == nullptr ) {
        return;
    }
    s.renaming = true;
    s.rename_focus = true;
    s.rename_buf = camp->camp_name();
    s.rename_camp = camp->camp_omt_pos();
}

// ------------------------------------------------------------------- input --

void start_pending( faction_state &s, npc &guy, bool mission, int contact_mode )
{
    s.pending = true;
    s.pending_npc = guy.getID().get_value();
    s.pending_action = mission ? 3 : ( contact_mode == 2 ? 2 : 1 );
}

char_input faction_input_impl( const std::string &action )
{
    faction_state &s = fs();
    if( s.renaming ) {
        if( action == "QUIT" || action == "UI_SHELL_FOCUS_LEFT" ) {
            cancel_rename( s );
        }
        return char_input::none;
    }
    if( action == "QUIT" ) {
        return char_input::close_shell;
    }
    if( action == "UI_SHELL_FOCUS_LEFT" ) {
        s.focus = 0;
        return char_input::none;
    }
    if( action == "UI_SHELL_FOCUS_RIGHT" ) {
        s.focus = 1;
        return char_input::none;
    }
    if( action == "UI_SHELL_FOCUS_FILTER" ) {
        if( tab_searchable( s.tab ) ) {
            s.focus = 1;
            s.filter_focus = true;
        }
        return char_input::none;
    }
    if( action == "UP" || action == "DOWN" ) {
        const int dir = action == "UP" ? -1 : 1;
        if( s.focus == 0 ) {
            set_tab( std::clamp( s.tab + dir, 0, static_cast<int>( ftab::count ) - 1 ) );
        } else {
            const int count = static_cast<int>( s.visible.size() );
            if( count > 0 ) {
                s.sel = std::clamp( s.sel + dir, 0, count - 1 );
                s.scroll_to_sel = true;
                s.reset_detail = true;
            }
        }
        return char_input::none;
    }
    if( action == "CONFIRM" ) {
        if( s.focus == 0 ) {
            s.focus = 1;
            return char_input::none;
        }
        if( s.tab == static_cast<int>( ftab::follower ) ) {
            if( npc *guy = selected_follower() ) {
                const npc_contact contact = guy->follower_contact();
                start_pending( s, *guy, guy->has_companion_mission(), contact.mode );
            }
        } else if( s.tab == static_cast<int>( ftab::camp ) ) {
            start_rename( s, selected_camp() );
        }
        return char_input::none;
    }
    if( action == "PAGE_UP" || action == "PAGE_DOWN" ) {
        s.scroll_req += action == "PAGE_UP" ? -1.0f : 1.0f;
        return char_input::none;
    }
    if( action == "HOME" ) {
        s.scroll_home = true;
        return char_input::none;
    }
    if( action == "END" ) {
        s.scroll_end = true;
        return char_input::none;
    }
    return char_input::none;
}

void apply_scroll( faction_state &s )
{
    if( s.scroll_req != 0.0f ) {
        ImGui::SetScrollY( std::clamp( ImGui::GetScrollY() +
                                       s.scroll_req * ImGui::GetWindowHeight() * 0.8f,
                                       0.0f, ImGui::GetScrollMaxY() ) );
    }
    if( s.scroll_home ) {
        ImGui::SetScrollY( 0.0f );
    } else if( s.scroll_end ) {
        ImGui::SetScrollY( ImGui::GetScrollMaxY() );
    }
    s.scroll_req = 0.0f;
    s.scroll_home = false;
    s.scroll_end = false;
}

// ----------------------------------------------------------------- drawing --

void draw_text_row( const std::string &label, bool selected, bool &clicked )
{
    clicked = false;
    ImGui::PushStyleColor( ImGuiCol_Header, col4( selected ? kSelBg : kClear ) );
    ImGui::PushStyleColor( ImGuiCol_HeaderHovered, col4( kHoverBg ) );
    ImGui::PushStyleColor( ImGuiCol_HeaderActive, col4( kSelBg ) );
    ImGui::PushStyleColor( ImGuiCol_Text, col4( kText ) );
    const ImVec2 row_size( std::max( 1.0f, ImGui::GetContentRegionAvail().x ), 0.0f );
    if( ImGui::Selectable( label.c_str(), selected, ImGuiSelectableFlags_None, row_size ) ) {
        clicked = true;
    }
    ImGui::PopStyleColor( 4 );
}

void draw_creature_row( const mtype &m, bool selected, bool &clicked )
{
    const float S = ImGui::GetFontSize();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = std::max( 1.0f, ImGui::GetContentRegionAvail().x );
    const float h = ImGui::GetTextLineHeightWithSpacing();
    ImGui::InvisibleButton( "##faction_creature", ImVec2( w, h ) );
    clicked = ImGui::IsItemClicked();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    if( selected ) {
        dl->AddRectFilled( p, ImVec2( p.x + w, p.y + h ), kSelBg );
    } else if( ImGui::IsItemHovered() ) {
        dl->AddRectFilled( p, ImVec2( p.x + w, p.y + h ), kHoverBg );
    }
    ImGui::SetCursorScreenPos( ImVec2( p.x + 4.0f, p.y ) );
    ImGui::PushStyleColor( ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4( nc_u32( m.color ) ) );
    ImGui::TextUnformatted( m.sym.c_str() );
    ImGui::PopStyleColor();
    ImGui::SameLine( 0.0f, S * 0.5f );
    ImGui::PushStyleColor( ImGuiCol_Text, col4( kText ) );
    ImGui::TextUnformatted( m.nname().c_str() );
    ImGui::PopStyleColor();
    ImGui::SetCursorScreenPos( ImVec2( p.x, p.y + h ) );
}

void draw_rail()
{
    faction_state &s = fs();
    const float S = ImGui::GetFontSize();
    const char *labels[static_cast<int>( ftab::count )] = {
        ui_txt( "Camp" ), ui_txt( "Followers" ), ui_txt( "Other factions" ),
        ui_txt( "Lore" ), ui_txt( "Creatures" )
    };

    ImGui::BeginChild( "##faction_rail", ImVec2( S * 3.2f, 0.0f ), false,
                       ImGuiWindowFlags_NoScrollbar );
    ImGui::PushStyleVar( ImGuiStyleVar_FrameRounding, 0.0f );
    ImGui::PushStyleColor( ImGuiCol_Border, ImVec4( 0.0f, 0.0f, 0.0f, 0.0f ) );
    for( int i = 0; i < static_cast<int>( ftab::count ); ++i ) {
        const bool on = s.tab == i;
        ImGui::PushStyleColor( ImGuiCol_Button, col4( on ? kSelBg : kClear ) );
        ImGui::PushStyleColor( ImGuiCol_ButtonHovered, col4( kHoverBg ) );
        ImGui::PushStyleColor( ImGuiCol_ButtonActive, col4( kSelBg ) );
        ImGui::PushStyleColor( ImGuiCol_Text, col4( on ? kText : kTextSecondary ) );
        if( ImGui::Button( labels[i], ImVec2( -1.0f, S * 1.9f ) ) && !on ) {
            set_tab( i );
            s.focus = 1;
        }
        ImGui::PopStyleColor( 4 );
        ImGui::Dummy( ImVec2( 0.0f, S * 0.2f ) );
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::EndChild();
}

void draw_list()
{
    faction_state &s = fs();
    const float S = ImGui::GetFontSize();
    const int total = tab_count( s.tab );
    const int shown = static_cast<int>( s.visible.size() );

    ImGui::BeginChild( "##faction_list", ImVec2( 0.0f, 0.0f ), false,
                       ImGuiWindowFlags_NoScrollbar );
    if( tab_searchable( s.tab ) ) {
        char buf[128];
        std::snprintf( buf, sizeof( buf ), "%s", s.filter.c_str() );
        if( s.filter_focus ) {
            ImGui::SetKeyboardFocusHere();
            s.filter_focus = false;
        }
        ImGui::SetNextItemWidth( -1.0f );
        const bool edited = ImGui::InputTextWithHint( "##faction_filter", ui_txt( "Search" ),
                             buf, sizeof( buf ) );
        const bool search_esc = ImGui::IsKeyPressed( ImGuiKey_Escape ) && ImGui::IsItemActive();
        if( edited ) {
            s.filter = buf;
            s.sel = 0;
            rebuild_visible();
        } else if( search_esc ) {
            s.filter.clear();
            s.sel = 0;
            rebuild_visible();
        }
    }
    ImGui::TextColored( col4( kTextSecondary ), "%d / %d", shown, total );

    if( s.reset_list ) {
        ImGui::SetNextWindowScroll( ImVec2( 0.0f, 0.0f ) );
    }
    ImGui::BeginChild( "##faction_rows", ImVec2( 0.0f, 0.0f ), false );
    s.reset_list = false;
    if( s.visible.empty() ) {
        wrapped_text( kTextSecondary, s.filter.empty() ? empty_text( s.tab )
                       : ui_txt( "No matches." ) );
    }
    for( int i = 0; i < shown; ++i ) {
        ImGui::PushID( i );
        bool clicked = false;
        if( s.tab == static_cast<int>( ftab::creature ) ) {
            const mtype_id &id = s.creatures[s.visible[i]];
            if( !id.is_null() ) {
                draw_creature_row( id.obj(), i == s.sel, clicked );
            }
        } else {
            draw_text_row( row_label( s.visible[i] ), i == s.sel, clicked );
        }
        if( clicked ) {
            s.sel = i;
            s.scroll_to_sel = false;
            s.reset_detail = true;
            cancel_rename( s );
        }
        if( i == s.sel && s.scroll_to_sel ) {
            ImGui::SetScrollHereY( 0.5f );
        }
        ImGui::PopID();
    }
    s.scroll_to_sel = false;
    ImGui::EndChild();
    ImGui::EndChild();
}

// The game labels threat levels with colour tags inside the translatable string;
// the catalog only carries those tagged msgids, so the row strips them again.
std::string difficulty_text( int d )
{
    if( d < 3 ) {
        return remove_color_tags( _( "<color_light_gray>Minimal threat.</color>" ) );
    } else if( d < 10 ) {
        return remove_color_tags( _( "<color_light_gray>Mildly dangerous.</color>" ) );
    } else if( d < 20 ) {
        return remove_color_tags( _( "<color_light_red>Dangerous.</color>" ) );
    } else if( d < 30 ) {
        return remove_color_tags( _( "<color_red>Very dangerous.</color>" ) );
    } else if( d < 50 ) {
        return remove_color_tags( _( "<color_red>Extremely dangerous.</color>" ) );
    }
    return remove_color_tags( _( "<color_red>Fatally dangerous!</color>" ) );
}

ImU32 difficulty_color( int d )
{
    if( d < 10 ) {
        return kTextSecondary;
    } else if( d < 20 ) {
        return nc_u32( c_light_red );
    }
    return nc_u32( c_red );
}

std::string size_text( creature_size size )
{
    switch( size ) {
        case creature_size::tiny:
            return _( "Tiny" );
        case creature_size::small:
            return _( "Small" );
        case creature_size::medium:
            return _( "Medium" );
        case creature_size::large:
            return _( "Large" );
        case creature_size::huge:
            return _( "Huge" );
        default:
            return _( "Unknown" );
    }
}

void draw_camp_detail( faction_state &s, basecamp *camp )
{
    if( camp == nullptr ) {
        wrapped_text( kTextSecondary, empty_text( static_cast<int>( ftab::camp ) ) );
        return;
    }
    if( s.renaming ) {
        ImGui::PushStyleColor( ImGuiCol_Text, col4( kTextSecondary ) );
        ImGui::TextUnformatted( ui_txt( "Camp name" ) );
        ImGui::PopStyleColor();
        char buf[128];
        std::snprintf( buf, sizeof( buf ), "%s", s.rename_buf.c_str() );
        if( s.rename_focus ) {
            ImGui::SetKeyboardFocusHere();
            s.rename_focus = false;
        }
        ImGui::SetNextItemWidth( -1.0f );
        const bool commit = ImGui::InputText( "##faction_camp_name", buf, sizeof( buf ),
                                              ImGuiInputTextFlags_EnterReturnsTrue );
        s.rename_buf = buf;
        if( ImGui::IsKeyPressed( ImGuiKey_Escape ) ) {
            cancel_rename( s );
        } else if( commit ) {
            commit_rename( s );
        }
        ImGui::TextColored( col4( kTextSecondary ), "%s",
                            ui_txt( "Enter to save, Esc to cancel" ) );
    } else {
        wrapped_text( kText, camp->camp_name() );
    }
    separator();

    const tripoint_abs_omt camp_pos = camp->camp_omt_pos();
    const tripoint_abs_omt me = get_player_character().pos_abs_omt();
    const std::string dir = direction_name( direction_from( me, camp_pos ) );
    if( dir != "center" ) {
        field( ui_txt( "Direction: to the " ), dir );
    }
    field( ui_txt( "Location: " ), camp_pos.to_string() );

    if( faction *yours = get_avatar().get_faction() ) {
        field( ui_txt( "Food Supply: " ),
               string_format( "%s %d", yours->food_supply_text(), yours->food_supply().kcal() ),
               nc_u32( yours->food_supply_color() ) );
        const std::pair<nc_color, std::string> vit = yours->vitamin_stores( vitamin_type::VITAMIN );
        field( ui_txt( "Worst vitamin: " ), vit.second, nc_u32( vit.first ) );
        const std::pair<nc_color, std::string> tox = yours->vitamin_stores( vitamin_type::TOXIN );
        field( ui_txt( "Worst toxin: " ), tox.second, nc_u32( tox.first ) );
    }
    field( ui_txt( "Next Upgrade: " ), camp->next_upgrade( base_camps::base_dir, 1 ) );
}

void draw_follower_detail( npc *guy )
{
    if( guy == nullptr ) {
        wrapped_text( kTextSecondary, empty_text( static_cast<int>( ftab::follower ) ) );
        return;
    }
    wrapped_text( kText, guy->disp_name() );
    separator();

    if( guy->has_companion_mission() ) {
        const std::optional<tripoint_abs_omt> dest = guy->get_mission_destination();
        std::string mission;
        if( dest.has_value() ) {
            std::optional<basecamp *> c = overmap_buffer.find_camp( dest->xy() );
            const std::string where = c && *c
                                      ? _( "traveling to: " ) + ( *c )->camp_name()
                                      : string_format( _( "traveling to: %s" ), dest->to_string() );
            mission = _( "Current Mission: " ) + where;
        } else {
            mission = _( "Current Mission: " ) +
                      action_of( guy->get_companion_mission().miss_id.id );
        }
        wrapped_text( kText, mission );
        if( guy->companion_mission_time_ret < calendar::turn ) {
            wrapped_text( kText, _( "JOB COMPLETED" ) );
        } else {
            wrapped_text( kText, _( "ETA: " ) + to_string(
                              guy->companion_mission_time_ret - calendar::turn ) );
        }
    }

    const tripoint_abs_omt guy_pos = guy->pos_abs_omt();
    const tripoint_abs_omt me = get_player_character().pos_abs_omt();
    basecamp *assigned = nullptr;
    if( guy->assigned_camp.has_value() ) {
        std::optional<basecamp *> c = overmap_buffer.find_camp( guy->assigned_camp->xy() );
        if( c ) {
            assigned = *c;
        }
    }
    const bool stationed = guy->assigned_camp.has_value() && assigned != nullptr;

    const std::string dir = direction_name( direction_from( me, guy_pos ) );
    if( dir != "center" ) {
        field( ui_txt( "Direction: to the " ), dir );
    } else {
        wrapped_text( kText, _( "Direction: Nearby" ) );
    }
    field( ui_txt( "Location: " ),
           stationed ? string_format( _( "%s, at camp: %s" ), guy_pos.to_string(),
                                      assigned->camp_name() ) : guy_pos.to_string() );

    const npc_contact contact = guy->follower_contact();
    wrapped_text( nc_u32( contact.color ), contact.text );

    const bool fighting = guy->current_target() != nullptr;
    field( ui_txt( "Status: " ), guy->get_current_status(),
           fighting ? nc_u32( c_light_red ) : kText );
    if( stationed && guy->has_job() ) {
        wrapped_text( kText, _( "Working at camp" ) );
    } else if( stationed ) {
        wrapped_text( kText, _( "Idling at camp" ) );
    }

    const std::pair<std::string, nc_color> condition = guy->hp_description();
    field( ui_txt( "Condition: " ), condition.first, nc_u32( condition.second ) );
    const std::pair<std::string, nc_color> hunger =
        display::hunger_text_color( *guy );
    const std::pair<std::string, nc_color> thirst =
        display::thirst_text_color( *guy );
    const std::pair<std::string, nc_color> sleepiness =
        display::sleepiness_text_color( *guy );
    const std::string nominal = pgettext( "needs", "Nominal" );
    field( ui_txt( "Hunger: " ), hunger.first.empty() ? nominal : hunger.first,
           nc_u32( hunger.second ) );
    field( ui_txt( "Thirst: " ), thirst.first.empty() ? nominal : thirst.first,
           nc_u32( thirst.second ) );
    field( ui_txt( "Sleepiness: " ), sleepiness.first.empty() ? nominal : sleepiness.first,
           nc_u32( sleepiness.second ) );
    field( ui_txt( "Wielding: " ), guy->weapname_simple() );

    const auto skills = Skill::get_skills_sorted_by(
    [&]( const Skill & a, const Skill & b ) {
        return localized_compare(
                   std::make_pair( -guy->get_skill_level( a.ident() ), a.name() ),
                   std::make_pair( -guy->get_skill_level( b.ident() ), b.name() ) );
    } );
    const std::pair<skill_id, int> best = guy->best_combat_skill( combat_skills::NO_GENERAL );
    field( ui_txt( "Best combat skill: " ),
           string_format( "%s: %d", best.first.obj().name(), best.second ) );
    std::vector<std::string> others;
    for( const Skill *sk : skills ) {
        if( others.size() >= 3 ) {
            break;
        }
        if( !sk->is_combat_skill() ) {
            others.push_back( string_format( "%s: %d", sk->name(),
                                             guy->get_skill_level( sk->ident() ) ) );
        }
    }
    if( !others.empty() ) {
        field( ui_txt( "Best other skills: " ), enumerate_as_string( others ) );
    }
}

void draw_faction_detail( const faction *fac )
{
    if( fac == nullptr ) {
        wrapped_text( kTextSecondary, empty_text( static_cast<int>( ftab::faction ) ) );
        return;
    }
    wrapped_text( kText, _( fac->name ) );
    separator();
    field( ui_txt( "Attitude to you: " ), fac_ranking_text( fac->likes_u ) );
    ImGui::PushStyleColor( ImGuiCol_Text, col4( kText ) );
    cataimgui::draw_colored_text( fac->desc.translated(),
                                  std::max( 80.0f, ImGui::GetContentRegionAvail().x ) );
    ImGui::PopStyleColor();
}

void draw_lore_detail( const lore_entry *entry )
{
    if( entry == nullptr ) {
        wrapped_text( kTextSecondary, empty_text( static_cast<int>( ftab::lore ) ) );
        return;
    }
    wrapped_text( kText, entry->name );
    separator();
    std::optional<translation> body = SNIPPET.get_snippet_by_id( entry->id );
    if( body.has_value() ) {
        ImGui::PushStyleColor( ImGuiCol_Text, col4( kText ) );
        cataimgui::draw_colored_text( body->translated(),
                                      std::max( 80.0f, ImGui::GetContentRegionAvail().x ) );
        ImGui::PopStyleColor();
    }
}

void draw_creature_detail( const mtype *m )
{
    if( m == nullptr ) {
        wrapped_text( kTextSecondary, empty_text( static_cast<int>( ftab::creature ) ) );
        return;
    }
    ImGui::PushStyleColor( ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4( nc_u32( m->color ) ) );
    ImGui::TextUnformatted( m->sym.c_str() );
    ImGui::PopStyleColor();
    ImGui::SameLine( 0.0f, ImGui::GetFontSize() * 0.5f );
    wrapped_text( kText, m->nname() );
    separator();

    field( ui_txt( "Difficulty: " ), difficulty_text( m->difficulty ),
           difficulty_color( m->difficulty ) );
    const std::string origin = enumerate_as_string( m->src,
    []( const std::pair<mtype_id, mod_id> &source ) {
        return string_format( "'%s'", source.second->name() );
    }, enumeration_conjunction::arrow );
    if( !origin.empty() ) {
        field( ui_txt( "Origin: " ), origin );
    }
    field( ui_txt( "Size: " ), size_text( m->size ) );
    const std::string species = enumerate_as_string( m->species_descriptions() );
    if( !species.empty() ) {
        field( ui_txt( "Species: " ), species );
    }

    std::vector<std::string> senses;
    if( m->has_flag( mon_flag_HEARS ) ) {
        senses.push_back( _( "hearing" ) );
    }
    if( m->has_flag( mon_flag_SEES ) ) {
        senses.push_back( _( "sight" ) );
    }
    if( m->has_flag( mon_flag_SMELLS ) ) {
        senses.push_back( _( "smell" ) );
    }
    if( !senses.empty() ) {
        field( ui_txt( "Senses: " ), enumerate_as_string( senses ) );
    }

    if( m->has_flag( mon_flag_SWIMS ) || m->move_skills.swim.has_value() ) {
        wrapped_text( kText, _( "It can swim." ) );
    }
    if( m->has_flag( mon_flag_FLIES ) ) {
        wrapped_text( kText, _( "It can fly." ) );
    }
    if( m->has_flag( mon_flag_DIGS ) || m->move_skills.dig.has_value() ) {
        wrapped_text( kText, _( "It can burrow underground." ) );
    }
    if( m->has_flag( mon_flag_CLIMBS ) || m->move_skills.climb.has_value() ) {
        wrapped_text( kText, _( "It can climb." ) );
    }
    if( m->has_flag( mon_flag_GRABS ) ) {
        wrapped_text( kText, _( "It can grab." ) );
    }
    if( m->has_flag( mon_flag_VENOM ) ) {
        wrapped_text( kText, _( "It can inflict poison." ) );
    }
    if( m->has_flag( mon_flag_PARALYZEVENOM ) ) {
        wrapped_text( kText, _( "It can inflict paralysis." ) );
    }

    if( !m->get_description().empty() ) {
        separator();
        ImGui::PushStyleColor( ImGuiCol_Text, col4( kText ) );
        cataimgui::draw_colored_text( m->get_description(),
                                      std::max( 80.0f, ImGui::GetContentRegionAvail().x ) );
        ImGui::PopStyleColor();
    }
}

void draw_action_row( faction_state &s, basecamp *camp, npc *guy )
{
    const float S = ImGui::GetFontSize();
    ImGui::Dummy( ImVec2( 0.0f, S * 0.2f ) );
    separator();
    if( camp != nullptr ) {
        if( s.renaming ) {
            if( ImGui::Button( ui_txt( "Save" ), ImVec2( S * 6.0f, 0.0f ) ) ) {
                commit_rename( s );
            }
            ImGui::SameLine( 0.0f, S * 0.5f );
            if( ImGui::Button( ui_txt( "Cancel" ), ImVec2( S * 6.0f, 0.0f ) ) ) {
                cancel_rename( s );
            }
        } else {
            if( ImGui::Button( ui_txt( "Rename" ), ImVec2( S * 8.0f, 0.0f ) ) ) {
                start_rename( s, camp );
            }
        }
        ImGui::TextColored( col4( kTextSecondary ), "%s",
                            ui_txt( "Enter to rename this camp" ) );
    } else if( guy != nullptr ) {
        const npc_contact contact = guy->follower_contact();
        const bool mission = guy->has_companion_mission();
        const bool enabled = mission || contact.mode > 0;
        wrapped_text( nc_u32( contact.color ), contact.text );
        ImGui::BeginDisabled( !enabled );
        if( ImGui::Button( mission ? ui_txt( "Camp mission" ) : ui_txt( "Talk" ),
                           ImVec2( S * 10.0f, 0.0f ) ) ) {
            start_pending( s, *guy, mission, contact.mode );
        }
        ImGui::EndDisabled();
    }
}

void draw_detail()
{
    faction_state &s = fs();
    const float S = ImGui::GetFontSize();
    basecamp *camp = selected_camp();
    npc *guy = selected_follower();
    const bool has_action = camp != nullptr || guy != nullptr;
    const float action_h = has_action ? S * 3.6f : 0.0f;
    const ImVec2 avail = ImGui::GetContentRegionAvail();

    if( s.reset_detail ) {
        ImGui::SetNextWindowScroll( ImVec2( 0.0f, 0.0f ) );
    }
    ImGui::BeginChild( "##faction_detail_body",
                       ImVec2( 0.0f, std::max( 1.0f, avail.y - action_h ) ), false );
    s.reset_detail = false;
    apply_scroll( s );

    switch( static_cast<ftab>( s.tab ) ) {
        case ftab::camp:
            draw_camp_detail( s, camp );
            break;
        case ftab::follower:
            draw_follower_detail( guy );
            break;
        case ftab::faction:
            draw_faction_detail( selected_faction() );
            break;
        case ftab::lore:
            draw_lore_detail( selected_lore() );
            break;
        case ftab::creature:
            draw_creature_detail( selected_creature() );
            break;
        default:
            break;
    }
    ImGui::EndChild();

    if( has_action ) {
        draw_action_row( s, camp, guy );
    }
}

void draw_faction_page_impl()
{
    faction_state &s = fs();
    if( !s.loaded ) {
        load_data();
    }
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float S = ImGui::GetFontSize();
    const float gap = S * 0.6f;
    const float rail_w = S * 3.2f;
    const float list_w = std::min( S * 13.0f,
                                   std::max( 1.0f, ( avail.x - rail_w - gap * 2.0f ) * 0.55f ) );

    draw_rail();
    ImGui::SameLine( 0.0f, gap );
    ImGui::BeginChild( "##faction_list_host", ImVec2( list_w, 0.0f ), false,
                       ImGuiWindowFlags_NoScrollbar );
    draw_list();
    ImGui::EndChild();
    ImGui::SameLine( 0.0f, gap );
    draw_detail();
}

} // namespace

void open_faction()
{
    ui_shell::faction_on_open();
    open_shell( hub::page::faction );
}

void faction_on_open()
{
    fs().loaded = false;
}

void draw_faction_page()
{
    draw_faction_page_impl();
}

char_input faction_input( const std::string &action )
{
    return faction_input_impl( action );
}

bool faction_has_pending()
{
    return fs().pending;
}

void faction_run_pending()
{
    faction_state &s = fs();
    if( !s.pending ) {
        return;
    }
    const int npc_id = s.pending_npc;
    const int pending_action = s.pending_action;
    s.pending = false;
    s.pending_npc = -1;
    s.pending_action = 0;

    uistate.open_menu = [npc_id, pending_action]() {
        npc *guy = g ? g->find_npc( character_id( npc_id ) ) : nullptr;
        if( guy != nullptr ) {
            if( pending_action == 3 ) {
                talk_function::basecamp_mission( *guy );
            } else {
                get_avatar().talk_to( get_talker_for( *guy ), pending_action == 2 );
            }
        }
        uistate.open_menu = []() {
            ui_shell::open_faction();
        };
    };
}

} // namespace ui_shell

#endif // TILES
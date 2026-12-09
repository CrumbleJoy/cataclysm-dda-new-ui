#include "ui_hub.h"

#include <algorithm>
#include <cstddef>
#include <map>

#include "ui_shell.h"

#include "avatar.h"
#include "catacharset.h"
#include "cata_utility.h"
#include "character.h"
#include "construction.h"
#include "debug.h"
#include "faction.h"
#include "game.h"
#include "game_inventory.h"
#include "help.h"
#include "overmap_ui.h"
#include "pinyin.h"
#include "translations.h"
#include "uistate.h"
#include "unicode.h"

namespace hub
{

static const char *ui_txt( const char *msgid )
{
    return pgettext( "ui_shell", msgid );
}

bool search_match( const std::string &text, const std::string &qry )
{
    if( qry.empty() ) {
        return true;
    }
    if( lcmatch( text, qry ) ) {
        return true;
    }
    // The engine option is off by default; the shell lists are short, so pinyin
    // is always available here. pinyin_match takes the whole string's pinyin
    // concatenated (e.g. "yiyongshabu" for 医用纱布).
    std::u32string u32_str = utf8_to_utf32( text );
    std::u32string u32_qry = utf8_to_utf32( qry );
    std::for_each( u32_str.begin(), u32_str.end(), u32_to_lowercase );
    std::for_each( u32_qry.begin(), u32_qry.end(), u32_to_lowercase );
    return pinyin::pinyin_match( u32_str, u32_qry );
}

const std::vector<page> &order()
{
    static const std::vector<page> ret = {
        page::inventory,
        page::character,
        page::craft,
        page::construct,
        page::map,
        page::mission,
        page::faction,
        page::help,
    };
    return ret;
}

std::string name( page p )
{
    switch( p ) {
        case page::inventory:
            return ui_txt( "Inventory" );
        case page::character:
            return ui_txt( "Character" );
        case page::craft:
            return ui_txt( "Craft" );
        case page::construct:
            return ui_txt( "Construct" );
        case page::map:
            return ui_txt( "Map" );
        case page::mission:
            return ui_txt( "Missions" );
        case page::faction:
            return ui_txt( "Factions" );
        case page::help:
            return ui_txt( "Help" );
        case page::vehicle:
            return ui_txt( "Vehicle" );
        case page::keys:
            return ui_txt( "Keybindings" );
    }
    return std::string();
}

page step( page cur, int dir )
{
    // A context page is not part of the tab cycle.  Tab / Shift+Tab must not
    // pull the player out of the vehicle page into the global inventory tabs.
    if( cur == page::vehicle ) {
        return cur;
    }
    const std::vector<page> &o = order();
    const auto it = std::find( o.begin(), o.end(), cur );
    if( it == o.end() ) {
        return o.front();
    }
    const int n = static_cast<int>( o.size() );
    int i = static_cast<int>( std::distance( o.begin(), it ) );
    i = ( i + ( dir >= 0 ? 1 : -1 ) + n ) % n;
    return o[static_cast<size_t>( i )];
}

bool page_ready( page p )
{
    switch( p ) {
        case page::inventory:
        case page::character:
        case page::craft:
        case page::construct:
        case page::mission:
        case page::help:
        case page::faction:
        case page::map:
        case page::vehicle:
        case page::keys:
            return true; // pages wired to the new shell so far
    }
    return false;
}

bool route_action( const std::string &action )
{
    if( !ui_shell::enabled() ) {
        return false;
    }
    // Actions that open the character page on a specific category rather than
    // a whole page (the map's own p / [ / _ ids).
    if( ui_shell::character_route_action( action ) ) {
        return true;
    }
    static const std::map<std::string, page> routes = {
        { "inventory", page::inventory },
        { "player_data", page::character },
        { "craft", page::craft },
        { "construct", page::construct },
        { "map", page::map },
        { "missions", page::mission },
        { "factions", page::faction },
        { "help", page::help },
        // Transitional aliases for old standalone screens that the new pages
        // now cover.  They open the owning page instead of the old window; the
        // key positions themselves are provisional until the gameplay key pass.
        { "advinv", page::inventory },
        { "item_action_menu", page::inventory },
        { "sort_armor", page::inventory },
        { "medical", page::character },
        { "bodystatus", page::character },
    };
    const auto it = routes.find( action );
    if( it == routes.end() || !page_ready( it->second ) ) {
        return false;
    }
    DebugLog( D_INFO, D_GAME ) << "ui_hub: route action=" << action;
    open( it->second );
    return true;
}

void open( page p )
{
    DebugLog( D_INFO, D_GAME ) << "ui_hub: dispatch page=" << name( p );
    avatar &u = get_avatar();
    switch( p ) {
        case page::inventory:
            if( ui_shell::enabled() ) {
                ui_shell::open_inventory();
            } else {
                game_menus::inv::common();
            }
            break;
        case page::character:
            if( ui_shell::enabled() ) {
                ui_shell::open_character();
            } else {
                u.disp_info( true );
            }
            break;
        case page::craft:
            if( ui_shell::enabled() ) {
                ui_shell::open_craft();
            } else {
                u.craft();
            }
            break;
        case page::construct:
            if( ui_shell::enabled() ) {
                ui_shell::open_construct();
            } else {
                construction_menu( false );
            }
            break;
        case page::map:
            if( ui_shell::enabled() ) {
                ui_shell::open_map();
            } else {
                ui::omap::display();
            }
            break;
        case page::mission:
            if( ui_shell::enabled() ) {
                ui_shell::open_mission();
            } else {
                g->list_missions();
            }
            break;
        case page::faction:
            if( ui_shell::enabled() ) {
                ui_shell::open_faction();
            } else {
                g->faction_manager_ptr->display();
            }
            break;
        case page::help:
            if( ui_shell::enabled() ) {
                ui_shell::open_help();
            } else {
                get_help().display_help();
            }
            break;
        case page::vehicle:
            // Context-only: the vehicle pointer and the examined mount are
            // supplied by ui_shell::open_vehicle(), not by a tab action.
            break;
        case page::keys:
            // Only reachable while the shell is enabled; the caller already
            // checks that (the standalone screen has no native fallback).
            ui_shell::open_key_settings();
            break;
    }
}

void go( page p )
{
    DebugLog( D_INFO, D_GAME ) << "ui_hub: queue open page=" << name( p );
    uistate.open_menu = [p]() {
        open( p );
    };
}

} // namespace hub

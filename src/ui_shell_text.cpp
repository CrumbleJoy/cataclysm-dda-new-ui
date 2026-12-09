#if defined( TILES )

#include "ui_shell.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "avatar.h"
#include "calendar.h"
#include "cata_imgui.h"
#include "cata_utility.h"
#include "character.h"
#include "color.h"
#include "coordinates.h"
#include "dialogue.h"
#include "faction.h"
#include "game.h"
#include "help.h"
#include "imgui/imgui.h"
#include "mission.h"
#include "npc.h"
#include "output.h"
#include "string_formatter.h"
#include "talker.h"
#include "translations.h"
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

constexpr ImU32 kLine      = IM_COL32( 120, 118, 114, 41 );
constexpr ImU32 kSelBg     = IM_COL32( 74, 78, 76, 255 );
constexpr ImU32 kHoverBg   = IM_COL32( 58, 58, 62, 255 );
constexpr ImU32 kText      = IM_COL32( 230, 230, 230, 255 );
constexpr ImU32 kTextSecondary = IM_COL32( 205, 205, 205, 255 );
constexpr ImU32 kGreen     = IM_COL32( 110, 200, 120, 255 );
constexpr ImU32 kRed       = IM_COL32( 230, 120, 110, 255 );
constexpr ImU32 kClear     = IM_COL32( 0, 0, 0, 0 );

ImVec4 col4( ImU32 c )
{
    return ImGui::ColorConvertU32ToFloat4( c );
}

// Common row style for both text pages: the selected row is the only one with
// a filled background, so a row never reads as selected just because the mouse
// is over it.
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

void wrapped_text( ImU32 col, const std::string &text )
{
    ImGui::PushStyleColor( ImGuiCol_Text, col4( col ) );
    ImGui::TextWrapped( "%s", text.c_str() );
    ImGui::PopStyleColor();
}

float text_pane_width( float avail_w )
{
    return std::min( std::clamp( ImGui::GetFontSize() * 17.0f, 320.0f, 480.0f ),
                     avail_w * 0.45f );
}

// ------------------------------------------------------------------ missions --

constexpr int kMissionTabActive = 0;
constexpr int kMissionTabCompleted = 1;
constexpr int kMissionTabFailed = 2;
constexpr int kMissionTabCount = 3;

struct mission_state {
    int tab = kMissionTabActive;
    int sel = 0;
    bool scroll_to_sel = false;
    bool reset_list = false;
    bool reset_detail = false;
    float scroll_req = 0.0f;
    bool scroll_home = false;
    bool scroll_end = false;
    std::vector<mission *> rows[kMissionTabCount];
    mission *desc_owner = nullptr;
    std::string desc_raw;
    std::string desc_parsed;
};

mission_state &ms()
{
    static mission_state s;
    return s;
}

const char *mission_empty_text( int tab )
{
    switch( tab ) {
        case kMissionTabCompleted:
            return _( "You haven't completed any missions!" );
        case kMissionTabFailed:
            return _( "You haven't failed any missions!" );
        default:
            return _( "You have no active missions!" );
    }
}

void refresh_missions()
{
    mission_state &s = ms();
    avatar &u = get_avatar();
    s.rows[kMissionTabActive] = u.get_active_missions();
    s.rows[kMissionTabCompleted] = u.get_completed_missions();
    s.rows[kMissionTabFailed] = u.get_failed_missions();
    const int count = static_cast<int>( s.rows[s.tab].size() );
    s.sel = count == 0 ? 0 : std::clamp( s.sel, 0, count - 1 );
}

mission *current_mission()
{
    mission_state &s = ms();
    const std::vector<mission *> &rows = s.rows[s.tab];
    if( s.sel < 0 || s.sel >= static_cast<int>( rows.size() ) ) {
        return nullptr;
    }
    return rows[s.sel];
}

// The description contains <reward_count:item> placeholders that parse_tags
// does not expand; the standalone mission window expands them the same way.
const std::string &mission_description( mission &m )
{
    mission_state &s = ms();
    const std::string raw = m.get_description();
    if( s.desc_owner == &m && s.desc_raw == raw ) {
        return s.desc_parsed;
    }
    s.desc_owner = &m;
    s.desc_raw = raw;
    s.desc_parsed = raw;
    dialogue d( get_talker_for( get_avatar() ), nullptr, {} );
    for( const auto &reward : m.get_likely_rewards() ) {
        std::string token = "<reward_count:" + itype_id( reward.second.evaluate( d ) ).str() + ">";
        s.desc_parsed = string_replace( s.desc_parsed, token, string_format( "%g",
                                        reward.first.evaluate( d ) ) );
    }
    parse_tags( s.desc_parsed, get_player_character(), get_player_character() );
    return s.desc_parsed;
}

void apply_detail_scroll( float req, bool home, bool end )
{
    if( req != 0.0f ) {
        ImGui::SetScrollY( std::clamp( ImGui::GetScrollY() + req * ImGui::GetWindowHeight() * 0.8f,
                                       0.0f, ImGui::GetScrollMaxY() ) );
    }
    if( home ) {
        ImGui::SetScrollY( 0.0f );
    } else if( end ) {
        ImGui::SetScrollY( ImGui::GetScrollMaxY() );
    }
}

void draw_mission_detail()
{
    const float S = ImGui::GetFontSize();
    mission_state &s = ms();
    mission *m = current_mission();
    if( m == nullptr ) {
        return;
    }

    if( const mission *cur = get_avatar().get_active_mission() ) {
        wrapped_text( kTextSecondary, string_format( _( "Current objective: %s" ), cur->name() ) );
        ImGui::Dummy( ImVec2( 0.0f, S * 0.3f ) );
    }

    wrapped_text( kText, string_format( _( "Mission: %s" ), m->name() ) );

    if( m->get_npc_id().is_valid() ) {
        npc *guy = g->find_npc( m->get_npc_id() );
        if( guy != nullptr ) {
            wrapped_text( kTextSecondary, string_format( _( "Given by: %s" ), guy->disp_name() ) );
            if( guy->get_faction() != nullptr ) {
                wrapped_text( kTextSecondary, string_format( _( "Faction: %s" ),
                                                       guy->get_faction()->name ) );
            }
            const tripoint_abs_omt npc_location = guy->pos_abs_omt();
            wrapped_text( kTextSecondary, string_format( _( "Map location: %s" ),
                                                   npc_location.to_string() ) );
        }
    }

    ImGui::PushStyleColor( ImGuiCol_Separator, col4( kLine ) );
    ImGui::Separator();
    ImGui::PopStyleColor();
    ImGui::Dummy( ImVec2( 0.0f, S * 0.2f ) );

    ImGui::PushStyleColor( ImGuiCol_Text, col4( kText ) );
    cataimgui::draw_colored_text( mission_description( *m ),
                                  std::max( 80.0f, ImGui::GetContentRegionAvail().x ) );
    ImGui::PopStyleColor();

    if( m->has_deadline() ) {
        const time_point deadline = m->get_deadline();
        if( s.tab == kMissionTabActive ) {
            wrapped_text( kTextSecondary, string_format( _( "Deadline: %s" ), to_string( deadline ) ) );
            const time_duration remaining = deadline - calendar::turn;
            std::string remaining_time;
            if( remaining <= 0_turns ) {
                remaining_time = _( "None!" );
            } else if( get_player_character().has_watch() ) {
                remaining_time = to_string( remaining );
            } else {
                remaining_time = to_string_approx( remaining );
            }
            wrapped_text( kTextSecondary, string_format( _( "Time remaining: %s" ), remaining_time ) );
        } else {
            const time_duration time_in_past = calendar::turn - deadline;
            std::string time_in_past_string;
            if( get_player_character().has_watch() ) {
                time_in_past_string = to_string( time_in_past );
            } else {
                time_in_past_string = to_string_approx( time_in_past );
            }
            if( deadline != calendar::turn_zero ) {
                if( s.tab == kMissionTabCompleted ) {
                    wrapped_text( kGreen, string_format( _( "Completed: %s" ),
                                                         to_string( deadline ) ) );
                } else {
                    wrapped_text( kRed, string_format( _( "Failed at: %s" ),
                                                       to_string( deadline ) ) );
                }
                wrapped_text( kTextSecondary, string_format( _( "%s ago" ), time_in_past_string ) );
            }
        }
    }

    if( m->has_target() ) {
        const tripoint_abs_omt pos = get_player_character().pos_abs_omt();
        const tripoint_abs_omt target = m->get_target();
        wrapped_text( kTextSecondary, string_format( _( "Target: %s" ),
                                               target.to_string() ) );
        wrapped_text( kTextSecondary, string_format( _( "You:    %s" ), pos.to_string() ) );
        const int omt_distance = rl_dist( pos, target );
        if( omt_distance > 0 ) {
            const units::length actual_distance = omt_distance * 24_meter;
            const std::string line = string_format( _( "Distance: %1$s tiles (%2$s)" ),
                                     omt_distance, length_to_string_approx( actual_distance ) );
            wrapped_text( kTextSecondary, line );
        }
        ImGui::Dummy( ImVec2( 0.0f, S * 0.3f ) );
        if( ImGui::Button( ui_txt( "Show on map" ) ) ) {
            request_map_at( target );
        }
        ImGui::SameLine();
        ImGui::TextDisabled( "%s", ui_txt( "Esc returns to this mission page" ) );
    }

    if( s.tab == kMissionTabActive ) {
        ImGui::Dummy( ImVec2( 0.0f, S * 0.4f ) );
        ImGui::TextColored( col4( kTextSecondary ), "%s",
                            ui_txt( "Enter: set as current objective" ) );
    }
}

void draw_mission_page_impl()
{
    refresh_missions();
    mission_state &s = ms();

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float S = ImGui::GetFontSize();
    const float gap = S * 0.7f;
    const float left_w = text_pane_width( avail.x );
    const float tab_h = S * 1.7f;
    const char *tab_labels[kMissionTabCount] = { _( "ACTIVE" ), _( "COMPLETED" ),
                                                 _( "FAILED" ) };

    ImGui::BeginChild( "##mission_left", ImVec2( left_w, avail.y ), false,
                       ImGuiWindowFlags_NoScrollbar );
    {
        const float inner_w = ImGui::GetContentRegionAvail().x;
        const float tab_w = std::max( ( inner_w - gap * 2.0f ) / kMissionTabCount, 1.0f );
        ImGui::PushStyleVar( ImGuiStyleVar_FrameRounding, 0.0f );
        ImGui::PushStyleColor( ImGuiCol_Border, ImVec4( 0.0f, 0.0f, 0.0f, 0.0f ) );
        for( int i = 0; i < kMissionTabCount; ++i ) {
            if( i > 0 ) {
                ImGui::SameLine( 0.0f, gap );
            }
            const bool on = s.tab == i;
            ImGui::PushStyleColor( ImGuiCol_Button, col4( on ? kSelBg : kClear ) );
            ImGui::PushStyleColor( ImGuiCol_ButtonHovered, col4( kHoverBg ) );
            ImGui::PushStyleColor( ImGuiCol_ButtonActive, col4( kSelBg ) );
            ImGui::PushStyleColor( ImGuiCol_Text, col4( on ? kText : kTextSecondary ) );
            if( ImGui::Button( tab_labels[i], ImVec2( tab_w, tab_h ) ) && s.tab != i ) {
                s.tab = i;
                s.sel = 0;
                s.scroll_to_sel = true;
                s.reset_list = true;
                s.reset_detail = true;
            }
            ImGui::PopStyleColor( 4 );
        }
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        ImGui::Dummy( ImVec2( 0.0f, S * 0.35f ) );

        if( s.reset_list ) {
            ImGui::SetNextWindowScroll( ImVec2( 0.0f, 0.0f ) );
        }
        ImGui::BeginChild( "##mission_list", ImVec2( 0.0f, std::max( 1.0f,
                           ImGui::GetContentRegionAvail().y ) ), false );
        s.reset_list = false;
        const int count = static_cast<int>( s.rows[s.tab].size() );
        if( count == 0 ) {
            ImGui::TextColored( col4( kTextSecondary ), "%s", mission_empty_text( s.tab ) );
        }
        for( int i = 0; i < count; ++i ) {
            ImGui::PushID( i );
            bool clicked = false;
            draw_text_row( s.rows[s.tab][i]->name(), i == s.sel, clicked );
            if( clicked ) {
                s.sel = i;
                s.scroll_to_sel = false;
                s.reset_detail = true;
            }
            if( i == s.sel && s.scroll_to_sel ) {
                ImGui::SetScrollHereY( 0.5f );
            }
            ImGui::PopID();
        }
        s.scroll_to_sel = false;
        ImGui::EndChild();
    }
    ImGui::EndChild();

    ImGui::SameLine( 0.0f, gap );
    if( s.reset_detail ) {
        ImGui::SetNextWindowScroll( ImVec2( 0.0f, 0.0f ) );
    }
    ImGui::BeginChild( "##mission_detail", ImVec2( 0.0f, avail.y ), false );
    s.reset_detail = false;
    apply_detail_scroll( s.scroll_req, s.scroll_home, s.scroll_end );
    s.scroll_req = 0.0f;
    s.scroll_home = false;
    s.scroll_end = false;
    draw_mission_detail();
    ImGui::EndChild();
}

char_input mission_input_impl( const std::string &action )
{
    mission_state &s = ms();
    if( action == "QUIT" ) {
        return char_input::close_shell;
    }
    if( action == "UI_SHELL_FOCUS_LEFT" || action == "UI_SHELL_FOCUS_RIGHT" ) {
        const int dir = action == "UI_SHELL_FOCUS_LEFT" ? -1 : 1;
        s.tab = ( s.tab + dir + kMissionTabCount ) % kMissionTabCount;
        s.sel = 0;
        s.scroll_to_sel = true;
        s.reset_list = true;
        s.reset_detail = true;
        return char_input::none;
    }
    if( action == "UP" || action == "DOWN" ) {
        const int count = static_cast<int>( s.rows[s.tab].size() );
        if( count > 0 ) {
            s.sel = std::clamp( s.sel + ( action == "UP" ? -1 : 1 ), 0, count - 1 );
            s.scroll_to_sel = true;
            s.reset_detail = true;
        }
        return char_input::none;
    }
    if( action == "CONFIRM" ) {
        if( s.tab == kMissionTabActive ) {
            if( mission *m = current_mission() ) {
                get_avatar().set_active_mission( *m );
            }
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

// ---------------------------------------------------------------------- help --

struct help_state {
    int sel = 0;
    bool scroll_to_sel = false;
    bool reset_list = false;
    bool reset_detail = false;
    float scroll_req = 0.0f;
    bool scroll_home = false;
    bool scroll_end = false;
    bool loaded = false;
    std::vector<std::pair<std::string, std::string>> topics;
};

help_state &hs()
{
    static help_state s;
    return s;
}

void load_help_topics()
{
    help_state &s = hs();
    s.topics = get_help().get_topics();
    s.loaded = true;
    s.sel = s.topics.empty() ? 0 :
            std::clamp( s.sel, 0, static_cast<int>( s.topics.size() ) - 1 );
}

void draw_help_page_impl()
{
    help_state &s = hs();
    if( !s.loaded || s.topics.empty() ) {
        load_help_topics();
    }

    const ImGuiStyle &style = ImGui::GetStyle();
    // 用窗口自身的内容宽度，而不是当前光标处的 GetContentRegionAvail()：
    // 左栏是全高子窗，SameLine() 之后该值在截图对应的布局下明显偏小
    // （未逐帧取证），正文于是硬折在窗口中间。窗口内容宽度不受光标历史
    // 影响，右栏可以一直铺到窗口右缘。
    float content_w = ImGui::GetWindowSize().x - style.WindowPadding.x * 2.0f;
    if( ImGui::GetScrollMaxY() > 0.0f ) {
        content_w -= style.ScrollbarSize;
    }
    content_w = std::max( 1.0f, content_w );
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float gap = ImGui::GetFontSize() * 0.7f;
    const float left_w = text_pane_width( content_w );

    ImGui::BeginChild( "##help_left", ImVec2( left_w, avail.y ), false,
                       ImGuiWindowFlags_NoScrollbar );
    {
        if( s.reset_list ) {
            ImGui::SetNextWindowScroll( ImVec2( 0.0f, 0.0f ) );
        }
        ImGui::BeginChild( "##help_list", ImVec2( 0.0f, std::max( 1.0f,
                           ImGui::GetContentRegionAvail().y ) ), false );
        s.reset_list = false;
        if( s.topics.empty() ) {
            ImGui::TextColored( col4( kTextSecondary ), "%s", ui_txt( "No help topics." ) );
        }
        for( int i = 0; i < static_cast<int>( s.topics.size() ); ++i ) {
            ImGui::PushID( i );
            bool clicked = false;
            draw_text_row( s.topics[i].first, i == s.sel, clicked );
            if( clicked ) {
                s.sel = i;
                s.scroll_to_sel = false;
                s.reset_detail = true;
            }
            if( i == s.sel && s.scroll_to_sel ) {
                ImGui::SetScrollHereY( 0.5f );
            }
            ImGui::PopID();
        }
        s.scroll_to_sel = false;
        ImGui::EndChild();
    }
    ImGui::EndChild();

    ImGui::SameLine( 0.0f, gap );
    if( s.reset_detail ) {
        ImGui::SetNextWindowScroll( ImVec2( 0.0f, 0.0f ) );
    }
    // A zero width made the child size itself to its text, which let long
    // Chinese paragraphs escape past the right edge of the window.  Pin the
    // detail pane to the width that is actually left after the topic column,
    // measured from the window content edge rather than the cursor.
    const float detail_w = std::max( 1.0f, content_w - left_w - gap );
    ImGui::BeginChild( "##help_detail", ImVec2( detail_w, avail.y ), false );
    s.reset_detail = false;
    apply_detail_scroll( s.scroll_req, s.scroll_home, s.scroll_end );
    s.scroll_req = 0.0f;
    s.scroll_home = false;
    s.scroll_end = false;

    if( s.sel >= 0 && s.sel < static_cast<int>( s.topics.size() ) ) {
        wrapped_text( kText, s.topics[s.sel].first );
        ImGui::PushStyleColor( ImGuiCol_Separator, col4( kLine ) );
        ImGui::Separator();
        ImGui::PopStyleColor();
        ImGui::Dummy( ImVec2( 0.0f, ImGui::GetFontSize() * 0.2f ) );
        ImGui::PushStyleColor( ImGuiCol_Text, col4( kText ) );
        cataimgui::draw_colored_text( s.topics[s.sel].second,
                                      std::max( 1.0f, ImGui::GetContentRegionAvail().x ) );
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
}

char_input help_input_impl( const std::string &action )
{
    help_state &s = hs();
    if( action == "QUIT" ) {
        return char_input::close_shell;
    }
    if( action == "UP" || action == "DOWN" ) {
        if( !s.topics.empty() ) {
            s.sel = std::clamp( s.sel + ( action == "UP" ? -1 : 1 ), 0,
                                static_cast<int>( s.topics.size() ) - 1 );
            s.scroll_to_sel = true;
            s.reset_detail = true;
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

} // namespace

void open_mission()
{
    open_shell( hub::page::mission );
}

void draw_mission_page()
{
    draw_mission_page_impl();
}

char_input mission_input( const std::string &action )
{
    return mission_input_impl( action );
}

void open_help()
{
    load_help_topics();
    open_shell( hub::page::help );
}

void draw_help_page()
{
    draw_help_page_impl();
}

char_input help_input( const std::string &action )
{
    return help_input_impl( action );
}

} // namespace ui_shell

#endif // TILES
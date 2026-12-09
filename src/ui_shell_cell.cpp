#if defined( TILES )

#include "ui_shell.h"

#include <SDL.h>

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "action.h"
#include "avatar.h"
#include "cata_imgui.h"
#include "creature_tracker.h"
#include "game.h"
#include "imgui/imgui.h"
#include "input.h"
#include "input_context.h"
#include "input_enums.h"
#include "map.h"
#include "mapdata.h"
#include "sdltiles.h"
#include "memory_fast.h"
#include "messages.h"
#include "npc.h"
#include "popup.h"
#include "translations.h"
#include "ui_manager.h"
#include "uistate.h"
#include "vpart_position.h"
#include "vehicle.h"

namespace ui_shell
{

// cell_scan_key 选中的格：调用方（handle_action）拿它填 mouse_target，让
// open/close/examine/chat 按这一格执行，而不是再弹一次原版选格（docs/58 §4.2）。
static std::optional<tripoint_bub_ms> scan_target_storage;

namespace
{

const char *ui_txt( const char *msgid )
{
    return pgettext( "ui_shell", msgid );
}

// 格动作候选：世界层按"这一格能不能做"枚举，菜单只负责展示和选（docs/58 §4.2）。
enum class cell_kind : int {
    door_open,
    door_close,
    talk,
    vehicle,
    examine_self,
    examine_nearby,
    inventory,
};

struct cell_candidate {
    cell_kind kind;
    std::string label;
};

// The cell selector is used with whatever key profile the player has.  Old
// profiles (and a profile created before the selector was added) often have no
// UI_SHELL_CELL direction bindings at all, so a profile-only fix would leave
// WASD dead for exactly the players who need it.  Read the raw event as a
// fallback; the normal input_context match stays the primary path.
// u 曾与 KEYPAD_9 一起作为右上对角线的别名，属于旧选格遗留；方向键
// 仍然是正式入口。旧档若还带着 u 绑定，进入选格时也跳过。
bool retired_cell_key( const input_event &evt )
{
    if( evt.type != input_event_t::keyboard_char &&
        evt.type != input_event_t::keyboard_code ) {
        return false;
    }
    const int key = evt.get_first_input();
    return key == 'u' || key == 'U';
}

std::optional<tripoint_rel_ms> raw_cell_direction( const input_event &evt )
{
    if( evt.type != input_event_t::keyboard_char &&
        evt.type != input_event_t::keyboard_code ) {
        return std::nullopt;
    }
    switch( evt.get_first_input() ) {
        case 'w':
        case 'W':
        case keycode::up:
        case keycode::kp_8:
        case '8':
            return tripoint_rel_ms( 0, -1, 0 );
        case 's':
        case 'S':
        case keycode::down:
        case keycode::kp_2:
        case '2':
            return tripoint_rel_ms( 0, 1, 0 );
        case 'a':
        case 'A':
        case keycode::left:
        case keycode::kp_4:
        case '4':
            return tripoint_rel_ms( -1, 0, 0 );
        case 'd':
        case 'D':
        case keycode::right:
        case keycode::kp_6:
        case '6':
            return tripoint_rel_ms( 1, 0, 0 );
        case '7':
        case keycode::kp_7:
            return tripoint_rel_ms( -1, -1, 0 );
        case '9':
        case keycode::kp_9:
            return tripoint_rel_ms( 1, -1, 0 );
        case '1':
        case keycode::kp_1:
            return tripoint_rel_ms( -1, 1, 0 );
        case '3':
        case keycode::kp_3:
            return tripoint_rel_ms( 1, 1, 0 );
        default:
            return std::nullopt;
    }
}

const char *cell_label( cell_kind kind )
{
    switch( kind ) {
        case cell_kind::door_open:
            return ui_txt( "Open" );
        case cell_kind::door_close:
            return ui_txt( "Close" );
        case cell_kind::talk:
            return ui_txt( "Talk" );
        case cell_kind::vehicle:
            return ui_txt( "Vehicle controls" );
        case cell_kind::examine_self:
        case cell_kind::examine_nearby:
            return ui_txt( "Examine" );
        case cell_kind::inventory:
            return ui_txt( "Open in inventory" );
    }
    return "";
}

// 菜单开在光标处：偏移 (16,16)，贴边翻转，与悬停提示同一条几何规则（docs/58 §4.6.1）。
class chooser_menu : public cataimgui::window
{
    public:
        chooser_menu( const char *id, const std::vector<std::string> &labels, ImVec2 anchor )
            : cataimgui::window( id,
                                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar |
                                 ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_AlwaysAutoResize |
                                 ImGuiWindowFlags_NoNav, true ),
              labels_( labels ), anchor_( anchor ) {}

        int chosen = -1;
        bool cancelled = false;
        int highlight = 0;

    protected:
        cataimgui::bounds get_bounds() override {
            const ImVec2 view = ImGui::GetMainViewport()->Size;
            float w = 0.0f;
            for( const std::string &label : labels_ ) {
                w = std::max( w, ImGui::CalcTextSize( label.c_str() ).x );
            }
            const float line = ImGui::CalcTextSize( "0" ).y;
            // 只用于判断往哪边翻，真实尺寸由 AlwaysAutoResize 决定。
            w += line * 2.0f;
            const float h = line * static_cast<float>( labels_.size() ) + line;
            float x = anchor_.x + 16.0f;
            float y = anchor_.y + 16.0f;
            if( x + w > view.x ) {
                x = anchor_.x - 16.0f - w;
            }
            if( y + h > view.y ) {
                y = anchor_.y - 16.0f - h;
            }
            x = std::max( 0.0f, std::min( x, std::max( 0.0f, view.x - w ) ) );
            y = std::max( 0.0f, std::min( y, std::max( 0.0f, view.y - h ) ) );
            return { x, y, -1.0f, -1.0f };
        }

        void draw_controls() override {
            const ImGuiIO &io = ImGui::GetIO();
            const bool hovered = ImGui::IsWindowHovered( ImGuiHoveredFlags_ChildWindows |
                                 ImGuiHoveredFlags_AllowWhenBlockedByActiveItem );
            // 滚轮上下移动高亮项；菜单本身不滚动（最多六项，docs/58 §4.2）。
            if( io.MouseWheel != 0.0f ) {
                const int step = io.MouseWheel > 0.0f ? -1 : 1;
                highlight = std::max( 0, std::min( highlight + step,
                                                    static_cast<int>( labels_.size() ) - 1 ) );
            }
            for( size_t i = 0; i < labels_.size(); ++i ) {
                ImGui::PushID( static_cast<int>( i ) );
                if( ImGui::Selectable( labels_[i].c_str(), static_cast<int>( i ) == highlight ) ) {
                    chosen = static_cast<int>( i );
                }
                if( ImGui::IsItemHovered() ) {
                    highlight = static_cast<int>( i );
                }
                ImGui::PopID();
            }
            // 菜单内右键关闭：必须是本菜单见过一次按下之后的释放（打开菜单的那次
            // 按下/释放还在队列里，不能算），且带修饰键的右键不响应
            // （docs/58 §4.2、§4.6 #8）。
            if( !first_frame_ ) {
                if( ImGui::IsMouseClicked( ImGuiMouseButton_Right ) ) {
                    right_pressed_ = true;
                }
                if( right_pressed_ && hovered && !io.KeyCtrl && !io.KeyAlt && !io.KeyShift &&
                    ImGui::IsMouseReleased( ImGuiMouseButton_Right ) ) {
                    cancelled = true;
                }
            }
            first_frame_ = false;
        }

    private:
        const std::vector<std::string> &labels_;
        ImVec2 anchor_;
        bool first_frame_ = true;
        bool right_pressed_ = false;
};

int run_menu( const std::vector<std::string> &labels, const char *id = "##cell_menu",
              const char *confirm_action = nullptr )
{
    int chosen = -1;
    {
        chooser_menu win( id, labels, ImGui::GetIO().MousePos );
        input_context ctxt( "UI_SHELL_CELL" );
        ctxt.register_directions();
        ctxt.register_action( "CONFIRM" );
        ctxt.register_action( "QUIT" );
        // F 打开菜单后，再按 F 就是确认：菜单内复用同一个按键，不必换到 E
        // （该键在 UI_SHELL_CELL 上下文里另有一条 f 绑定，见 data/raw/keybindings.json）。
        if( confirm_action != nullptr ) {
            ctxt.register_action( confirm_action );
        }
        // 不注册 COORDINATE 时 input_context 会把没有绑定的鼠标事件直接吞掉
        // （input_context.cpp:497-505），菜单外点击永远到不了这里。
        ctxt.register_action( "COORDINATE" );
        ctxt.register_action( "ANY_INPUT" );
        // 60 Hz：悬停换高亮要跟手；世界层循环的 125 ms 一拍不够。
        ctxt.set_timeout( 16 );
        while( true ) {
            ui_manager::redraw();
            if( win.chosen >= 0 ) {
                chosen = win.chosen;
                break;
            }
            if( win.cancelled ) {
                break;
            }
            const std::string action = ctxt.handle_input();
            if( action == "QUIT" ) {
                break;
            }
            if( action == "CONFIRM" || ( confirm_action != nullptr && action == confirm_action ) ) {
                chosen = win.highlight;
                break;
            }
            // W/S（以及方向键）移高亮：键盘入口与鼠标点选共用同一套菜单（docs/58 §4.2）。
            if( action == "UP" || action == "DOWN" ) {
                const int step = action == "UP" ? -1 : 1;
                win.highlight = std::max( 0, std::min( win.highlight + step,
                                                       static_cast<int>( labels.size() ) - 1 ) );
                continue;
            }
            if( action == "ANY_INPUT" ) {
                const input_event &evt = ctxt.get_raw_input();
                const bool plain = evt.modifiers.empty();
                const int input = evt.get_first_input();
                // 点到菜单外：关闭菜单并吞掉这次点击。
                if( evt.type == input_event_t::mouse &&
                    ( input == static_cast<int>( MouseInput::LeftButtonReleased ) ||
                      ( plain && input == static_cast<int>( MouseInput::RightButtonReleased ) ) ) ) {
                    break;
                }
            }
        }
    }
    // 菜单窗口的 adaptor 已析构并标脏，重画一次把下面的世界层补回来。
    ui_manager::redraw();
    return chosen;
}

std::vector<std::string> labels_of( const std::vector<cell_candidate> &cands )
{
    std::vector<std::string> labels;
    labels.reserve( cands.size() );
    for( const cell_candidate &c : cands ) {
        labels.push_back( c.label );
    }
    return labels;
}

// 这一格能做哪些事（docs/58 §4.1、§4.2）。右键菜单与 E 选格共用。
std::vector<cell_candidate> collect_candidates( const tripoint_bub_ms &target,
        bool with_examine_fallback = true )
{
    map &here = get_map();
    avatar &u = get_avatar();
    const tripoint_bub_ms me = u.pos_bub();

    std::vector<cell_candidate> cands;
    const auto add = [&cands]( cell_kind kind ) {
        cands.push_back( { kind, cell_label( kind ) } );
    };

    const optional_vpart_position vp = here.veh_at( target );
    const bool can_close = can_interact_at( ACTION_CLOSE, here, target );
    bool can_open = can_interact_at( ACTION_OPEN, here, target );
    if( !can_open && vp ) {
        // can_interact_at 只看门窗帘等地形；载具门帘要靠车体自己的判定补齐。
        can_open = vp->vehicle().next_part_to_open( vp->part_index() ) >= 0;
    }
    if( can_close ) {
        add( cell_kind::door_close );
    } else if( can_open ) {
        add( cell_kind::door_open );
    }

    if( const npc *who = get_creature_tracker().creature_at<npc>( target ) ) {
        if( !who->is_enemy() ) {
            add( cell_kind::talk );
        }
    }

    // 载具格与普通格的「查看」是同一个入口：game::examine( p ) 见到载具部件就
    // 直接进 vehicle::interact_with 并 return（game.cpp:6681-6689），所以两个
    // 候选点进去内容完全相同。合并成一项，标签按这一格有没有载具部件选。
    if( vp ) {
        add( cell_kind::vehicle );
    } else if( can_examine_at( here, target, false ) ) {
        add( cell_kind::examine_self );
    } else if( with_examine_fallback ) {
        // 右键专用兜底：点空格子时交给原版 examine 链（它会按方向再选格）。
        // E 的 3×3 选格不能带这一项：否则「有一格能查看」会让周围每格都变成候选，
        // 没有互动的格子也会被列出来（docs/58 §4.2「无互动的不显示」）。
        bool nearby = false;
        for( const tripoint_bub_ms &p : here.points_in_radius( me, 1 ) ) {
            if( can_examine_at( here, p, false ) ) {
                nearby = true;
                break;
            }
        }
        if( nearby ) {
            add( cell_kind::examine_nearby );
        }
    }

    if( here.has_items( target ) ) {
        add( cell_kind::inventory );
    }

    return cands;
}

// 执行一条候选：能派发的设 act 返回 run_action；原版选格页返回 examine_nearby；
// 背包在整条 UI 栈收完后开，返回 consumed（调用方不再派发）。
cell_result apply_candidate( const cell_candidate &cand, const tripoint_bub_ms &target,
                             action_id &act )
{
    switch( cand.kind ) {
        case cell_kind::door_open:
            act = ACTION_OPEN;
            return cell_result::run_action;
        case cell_kind::door_close:
            act = ACTION_CLOSE;
            return cell_result::run_action;
        case cell_kind::talk:
            act = ACTION_CHAT;
            return cell_result::run_action;
        case cell_kind::vehicle:
        case cell_kind::examine_self:
            act = ACTION_EXAMINE;
            return cell_result::run_action;
        case cell_kind::examine_nearby:
            // 原版选格页面自己挑格子，不能把鼠标格交给 examine。
            return cell_result::examine_nearby;
        case cell_kind::inventory: {
            // 背包页在整条 UI 栈收完之后再开，不在菜单循环里嵌壳循环。
            uistate.open_menu = [cell = target]() {
                ui_shell::open_inventory_at( cell );
            };
            return cell_result::nothing;
        }
    }
    return cell_result::nothing;
}

// 3×3 选格：只列出"有互动"的格子，方向键/WASD 或鼠标换焦点，E/回车/左键确认（docs/58 §4.2）。
int run_cell_scan( const std::vector<tripoint_bub_ms> &cells,
                   const std::vector<std::vector<cell_candidate>> &lists )
{
    int focus = 0;
    int chosen = -1;
    {
        // 与原版 choose_direction/choose_adjacent_highlight 同一套显示：顶端提示条 + 世界层
        // 高亮。提示条用 query_popup（不带 disable_uis_below），世界层才会被重画；
        // 候选格交给 draw_highlight（tiles 下即原版 highlight 贴片），焦点格用 draw_cursor。
        static_popup popup;
        popup.on_top( true );
        shared_ptr_fast<game::draw_callback_t> hilite =
            make_shared_fast<game::draw_callback_t>( [&cells, &focus]() {
            for( const tripoint_bub_ms &p : cells ) {
                g->draw_highlight( p );
            }
            g->draw_cursor( cells[focus] );
        } );
        g->add_draw_callback( hilite );

        input_context ctxt( "UI_SHELL_CELL" );
        ctxt.register_directions();
        ctxt.register_action( "CONFIRM" );
        ctxt.register_action( "QUIT" );
        ctxt.register_action( "MOUSE_MOVE" );
        ctxt.register_action( "COORDINATE" );
        ctxt.register_action( "ANY_INPUT" );
        // 悬停跟手：与菜单同一节奏（docs/58 §4.2）。
        ctxt.set_timeout( 16 );
        const tripoint_bub_ms me = get_avatar().pos_bub();
        // 键盘方向不是“移动选框再确认”：3×3 的八个方向各自就是一次选择，
        // 按方向直接执行该方向的互动格。选框只留给鼠标悬停。
        const auto choose_direction = [&]( const tripoint_rel_ms &d ) {
            const tripoint_bub_ms target = me + d;
            for( size_t i = 0; i < cells.size(); ++i ) {
                if( cells[i] == target ) {
                    focus = static_cast<int>( i );
                    chosen = focus;
                    return true;
                }
            }
            return false;
        };
        int last_focus = -1;
        while( true ) {
            // 焦点变了才更新提示条并失效主 UI：世界层重画一次约 8-11 ms，不能每 16 ms 来一次
            // （原版 construction 预览也是成对使用，construction.cpp:1008-1009）。
            if( focus != last_focus ) {
                last_focus = focus;
                popup.message( _( "%s (Direction button or mouse)" ), lists[focus][0].label );
                g->invalidate_main_ui_adaptor();
                // 重画两次：ImGui 窗口第一帧不显示、世界层的高亮也要一帧（同 query_once 的注释）。
                ui_manager::redraw();
            }
            ui_manager::redraw();
            const std::string action = ctxt.handle_input();
            // 旧档里可能仍有 u 选格绑定；u 已经退役，连提示也不刷新。方向键保留。
            if( retired_cell_key( ctxt.get_raw_input() ) ) {
                continue;
            }
            if( action == "QUIT" ) {
                break;
            }
            if( action == "CONFIRM" ) {
                chosen = focus;
                break;
            }
            // 鼠标悬停：焦点跟到指针下的互动格；指针不在互动格上则保持不动。
            if( action == "MOUSE_MOVE" ) {
                if( const std::optional<tripoint_bub_ms> under =
                            ctxt.get_coordinates( g->w_terrain, g->ter_view_p.raw().xy(), true ) ) {
                    for( size_t i = 0; i < cells.size(); ++i ) {
                        if( cells[i] == *under ) {
                            focus = static_cast<int>( i );
                            break;
                        }
                    }
                }
                continue;
            }
            // 方向键/WASD 直接选中该方向的互动格并退出选格；没有互动格的方向不做。
            if( const std::optional<tripoint_rel_ms> d = ctxt.get_direction_rel_ms( action ) ) {
                if( choose_direction( *d ) ) {
                    break;
                }
                continue;
            }
            // 旧键位档可能没有 UI_SHELL_CELL 的方向绑定；用原始事件兜底，
            // 不要求玩家先重建/迁移键位档。
            if( const std::optional<tripoint_rel_ms> d =
                        raw_cell_direction( ctxt.get_raw_input() ) ) {
                if( choose_direction( *d ) ) {
                    break;
                }
                continue;
            }
            if( action == "ANY_INPUT" ) {
                const input_event &evt = ctxt.get_raw_input();
                if( evt.type == input_event_t::keyboard_char ||
                    evt.type == input_event_t::keyboard_code ) {
                    const int key = evt.get_first_input();
                    if( key == keycode::return_ || key == keycode::kp_enter ||
                        key == '\r' || key == '\n' ||
                        key == 'e' || key == 'E' || key == 'f' || key == 'F' ) {
                        chosen = focus;
                        break;
                    }
                    continue;
                }
                if( evt.type != input_event_t::mouse ) {
                    continue;
                }
                const int input = evt.get_first_input();
                if( input == static_cast<int>( MouseInput::LeftButtonReleased ) ) {
                    const std::optional<tripoint_bub_ms> under =
                        ctxt.get_coordinates( g->w_terrain, g->ter_view_p.raw().xy(), true );
                    if( under && *under == cells[focus] ) {
                        chosen = focus;
                    }
                    // 点到别处（含 HUD）等于取消。
                    break;
                }
                if( input == static_cast<int>( MouseInput::RightButtonReleased ) ) {
                    break;
                }
            }
        }
    }
    ui_manager::redraw();
    return chosen;
}

} // namespace

cell_result cell_right_click( action_id &act, const tripoint_bub_ms &target,
                              cell_menu_mode mode )
{
    map &here = get_map();
    avatar &u = get_avatar();
    const tripoint_bub_ms me = u.pos_bub();

    // 3×3 门：同 z、Chebyshev 距离（含斜向八格），自身格单独一档（docs/58 §4.1）。
    const int dx = std::abs( target.x() - me.x() );
    const int dy = std::abs( target.y() - me.y() );
    const int dz = std::abs( target.z() - me.z() );
    if( dz != 0 ) {
        return cell_result::nothing;
    }
    if( dx == 0 && dy == 0 ) {
        return cell_result::nothing;
    }
    // Ctrl：强制瞄准点中的格子，不判有没有生物，也不进格菜单（爆炸物等兜底入口）。
    const bool force_aim = ( SDL_GetModState() & KMOD_CTRL ) != 0;
    if( force_aim ) {
        ui_shell::set_pending_aim( target );
        act = ACTION_FIRE;
        return cell_result::run_action;
    }
    if( dx > 1 || dy > 1 ) {
        // 第二层：远程动词入口，照调原版 fire()（docs/58 §4.3）。
        // 点中的格子有生物时，进射击页就锁它，而不是最近的生物。
        if( get_creature_tracker().creature_at( target ) != nullptr ) {
            ui_shell::set_pending_aim( target );
        }
        act = ACTION_FIRE;
        return cell_result::run_action;
    }

    std::vector<cell_candidate> cands = collect_candidates( target );
    if( cands.empty() ) {
        return cell_result::nothing;
    }

    int pick = -1;
    if( mode == cell_menu_mode::primary ||
        ( mode == cell_menu_mode::normal && cands.size() == 1 ) ) {
        pick = 0;
    } else {
        pick = run_menu( labels_of( cands ) );
    }
    if( pick < 0 || pick >= static_cast<int>( cands.size() ) ) {
        return cell_result::consumed;
    }
    return apply_candidate( cands[pick], target, act );
}

cell_result cell_scan_key( action_id &act, bool open_menu )
{
    scan_target_storage.reset();
    map &here = get_map();
    avatar &u = get_avatar();
    const tripoint_bub_ms me = u.pos_bub();

    std::vector<tripoint_bub_ms> cells;
    std::vector<std::vector<cell_candidate>> lists;
    for( int dy = -1; dy <= 1; ++dy ) {
        for( int dx = -1; dx <= 1; ++dx ) {
            if( dx == 0 && dy == 0 ) {
                continue;
            }
            const tripoint_bub_ms p = me + tripoint_rel_ms( dx, dy, 0 );
            if( !here.inbounds( p ) ) {
                continue;
            }
            std::vector<cell_candidate> cands = collect_candidates( p, false );
            if( cands.empty() ) {
                continue;
            }
            cells.push_back( p );
            lists.push_back( std::move( cands ) );
        }
    }
    if( cells.empty() ) {
        add_msg( m_info, ui_txt( "There is nothing to interact with nearby." ) );
        return cell_result::nothing;
    }

    int pick = 0;
    if( cells.size() > 1 ) {
        pick = run_cell_scan( cells, lists );
        if( pick < 0 ) {
            return cell_result::nothing;
        }
    }

    if( open_menu ) {
        const int entry = run_menu( labels_of( lists[pick] ) );
        if( entry < 0 ) {
            return cell_result::nothing;
        }
        const cell_result res = apply_candidate( lists[pick][entry], cells[pick], act );
        if( res == cell_result::run_action ) {
            scan_target_storage = cells[pick];
        }
        return res;
    }
    const cell_result res = apply_candidate( lists[pick][0], cells[pick], act );
    if( res == cell_result::run_action ) {
        scan_target_storage = cells[pick];
    }
    return res;
}

std::optional<tripoint_bub_ms> cell_scan_take_target()
{
    std::optional<tripoint_bub_ms> out = scan_target_storage;
    scan_target_storage.reset();
    return out;
}

bool self_key_menu( action_id &act )
{
    map &here = get_map();
    avatar &u = get_avatar();
    const tripoint_bub_ms me = u.pos_bub();

    std::vector<action_id> acts;
    std::vector<std::string> labels;

    // 上楼：楼梯/梯子，或能攀爬（vertical_move 的攀爬分支，game.cpp:12793-12840）。
    const bool can_up = here.has_flag( ter_furn_flag::TFLAG_GOES_UP, me ) ||
                        here.has_flag( ter_furn_flag::TFLAG_LADDER, me ) ||
                        u.climbing_cost( me, me + tripoint_rel_ms( 0, 0, 1 ) ) > 0;
    if( can_up ) {
        acts.push_back( ACTION_MOVE_UP );
        labels.push_back( ui_txt( "Go up" ) );
    }
    // 下楼：楼梯，或邻格有地板缺口（ACTION_MOVE_DOWN 会弹方向并 climb_down）。
    bool can_down = here.has_flag( ter_furn_flag::TFLAG_GOES_DOWN, me );
    if( !can_down ) {
        for( const tripoint_bub_ms &p : here.points_in_radius( me, 1 ) ) {
            if( here.has_flag( ter_furn_flag::TFLAG_NO_FLOOR, p ) ) {
                can_down = true;
                break;
            }
        }
    }
    if( can_down ) {
        acts.push_back( ACTION_MOVE_DOWN );
        labels.push_back( ui_txt( "Go down" ) );
    }
    bool veh_near = static_cast<bool>( here.veh_at( me ) );
    if( !veh_near ) {
        for( const tripoint_bub_ms &p : here.points_in_radius( me, 1 ) ) {
            if( here.veh_at( p ) ) {
                veh_near = true;
                break;
            }
        }
    }
    if( veh_near ) {
        acts.push_back( ACTION_CONTROL_VEHICLE );
        labels.push_back( ui_txt( "Control vehicle" ) );
    }
    acts.push_back( ACTION_WAIT );
    labels.push_back( ui_txt( "Wait" ) );
    // 不走 ui_shell 上下文：HUD 的睡意标签也占用了 ui_shell 的 "Sleep"（困倦），
    // 这里借原版的全局词条 "Sleep"（睡觉），与原版睡觉动作同名。
    acts.push_back( ACTION_SLEEP );
    labels.push_back( _( "Sleep" ) );
    acts.push_back( ACTION_TOGGLE_AUTO_TRAVEL_MODE );
    labels.push_back( ui_txt( "Auto travel mode" ) );

    const int pick = run_menu( labels, "##self_menu", "UI_SHELL_SELF_KEY" );
    if( pick < 0 || pick >= static_cast<int>( acts.size() ) ) {
        return false;
    }
    act = acts[pick];
    return true;
}

} // namespace ui_shell

#endif // TILES
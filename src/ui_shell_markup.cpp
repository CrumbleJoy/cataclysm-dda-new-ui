#if defined( TILES )

#include "ui_shell_markup.h"

#include "color.h"

namespace ui_shell
{
namespace markup
{

ImU32 color_to_u32( nc_color color )
{
    const ImVec4 v = color;
    return ImGui::ColorConvertFloat4ToU32( v );
}

namespace
{

ImU32 tag_color( const std::string &name, ImU32 base )
{
    // <info>/<good>/<bad>… are semantic tags used by some game strings; they are
    // not colour names, so map them to the same palette colours the original
    // screens use (output.cpp:1043 replace_colors).
    if( name == "info" ) {
        return color_to_u32( c_info );
    }
    if( name == "stat" ) {
        return color_to_u32( c_stat );
    }
    if( name == "header" ) {
        return color_to_u32( c_header );
    }
    if( name == "bold" || name == "num" || name == "note" ) {
        return color_to_u32( c_bold );
    }
    if( name == "dark" ) {
        // c_dark is dark_gray and vanishes on the shell's near-black panes; lift
        // it one step the way the rest of this page lifts dark colours.
        return color_to_u32( c_light_gray );
    }
    if( name == "good" ) {
        return color_to_u32( c_light_green );
    }
    if( name == "bad" ) {
        return color_to_u32( c_light_red );
    }
    if( name == "neutral" ) {
        return color_to_u32( c_light_gray );
    }
    // Game strings use dark/inverted colours for de-emphasis on the map's grey
    // background.  This page paints on near-black panes, where dark_gray and
    // pure blue vanish; lift them to their readable counterparts.  Inverted
    // ("i_") variants have no meaning here and are flattened.
    std::string readable = name;
    while( readable.rfind( "i_", 0 ) == 0 ) {
        readable = readable.substr( 2 );
    }
    static const std::pair<const char *, const char *> lift[] = {
        { "black", "dark_gray" },
        { "dark_gray", "light_gray" },
        { "dark_red", "light_red" },
        { "dark_green", "light_green" },
        { "dark_blue", "light_blue" },
        { "dark_cyan", "light_cyan" },
        { "dark_magenta", "light_magenta" },
        { "dark_yellow", "yellow" },
        { "blue", "light_blue" },
        { "magenta", "light_magenta" },
        { "brown", "yellow" },
    };
    for( const auto &m : lift ) {
        if( readable == m.first ) {
            readable = m.second;
            break;
        }
    }
    const nc_color c = color_from_string( readable, report_color_error::no );
    return color_to_u32( c );
}


std::vector<span> parse_impl( const std::string &s, ImU32 base )
{
    std::vector<span> out;
    // Colour stack: a closing tag restores the colour it interrupted, the same
    // way replace_colors pairs <info>...</info> into <color_...>...</color>.
    std::vector<ImU32> stack;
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
        const size_t end = s.find( '>', tag );
        if( end == std::string::npos ) {
            out.push_back( { s.substr( tag ), color } );
            break;
        }
        const std::string name = s.substr( tag + 1, end - tag - 1 );
        if( !name.empty() && name.front() == '/' ) {
            // Closing tag: pop the colour it interrupted, base when unbalanced.
            if( !stack.empty() ) {
                color = stack.back();
                stack.pop_back();
            } else {
                color = base;
            }
        } else if( name.compare( 0, 6, "color_" ) == 0 ) {
            stack.push_back( color );
            color = tag_color( name.substr( 6 ), base );
        } else {
            stack.push_back( color );
            color = tag_color( name, base );
        }
        // Unknown tags are dropped; the text they wrapped stays visible.
        pos = end + 1;
    }
    return out;
}


} // namespace

std::vector<span> parse( const std::string &s, ImU32 base )
{
    return parse_impl( s, base );
}

} // namespace markup
} // namespace ui_shell

#endif // TILES

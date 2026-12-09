#ifndef CATA_SRC_UI_SHELL_MARKUP_H
#define CATA_SRC_UI_SHELL_MARKUP_H

#if defined( TILES )

#include <string>
#include <vector>

#include "imgui/imgui.h"

struct nc_color;

namespace ui_shell
{
namespace markup
{

ImU32 color_to_u32( nc_color color );

// One visible run of text.  Colour tags are consumed, never returned.
struct span {
    std::string text;
    ImU32 color;
};

// Parses the game's markup (<color_x>, <info>, <good>, <bad>, <stat>, <bold>).
// Unknown tags are dropped together with their name, so nothing leaks as text.
std::vector<span> parse( const std::string &s, ImU32 base );

} // namespace markup
} // namespace ui_shell

#endif // TILES

#endif // CATA_SRC_UI_SHELL_MARKUP_H

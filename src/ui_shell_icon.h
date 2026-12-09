#ifndef CATA_SRC_UI_SHELL_ICON_H
#define CATA_SRC_UI_SHELL_ICON_H

#if defined( TILES )

#include <string>

#include "imgui/imgui.h"

struct SDL_Texture;
class item;

namespace ui_shell
{

// One item's first tileset sprite, plus the text fallback drawn when the
// tileset has no sprite for it.  Header-safe: the SDL texture stays opaque.
struct item_icon_info {
    SDL_Texture *tex = nullptr;
    ImVec2 uv0 = ImVec2( 0.0f, 0.0f );
    ImVec2 uv1 = ImVec2( 1.0f, 1.0f );
    std::string label;
};

/** Resolve an item's first tileset sprite by type only (no variant/season
 *  selection).  text_mode forces the two-character text fallback. */
item_icon_info item_icon_for( const item &it, const std::string &name_plain, bool text_mode );

/** Draw the sprite or its fallback label scaled into the given box. */
void draw_icon_graphic( const item_icon_info &info, const ImVec2 &mn, const ImVec2 &mx );

} // namespace ui_shell

#endif // TILES

#endif // CATA_SRC_UI_SHELL_ICON_H
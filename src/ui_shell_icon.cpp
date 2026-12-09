#if defined( TILES )

#include "ui_shell_icon.h"

#include <algorithm>
#include <string>

#include "cata_tiles.h"
#include "output.h"
#include "sdltiles.h"
#include "sdl_wrappers.h"

namespace ui_shell
{

// Resolve an item's first tileset sprite for the icon bar. This intentionally
// reads the loaded tileset by item type only (no variant/season selection); the
// text label is the fallback when the tileset or the item sprite is missing.
item_icon_info item_icon_for( const item &it, const std::string &name_plain,
                              bool text_mode )
{
    item_icon_info info;
    if( !text_mode && tilecontext && tilecontext->is_valid() ) {
        const texture *t = tilecontext->get_item_tile( it.typeId() );
        if( t != nullptr && t->get_sdl_texture() != nullptr ) {
            int tw = 0;
            int th = 0;
            if( SDL_QueryTexture( t->get_sdl_texture(), nullptr, nullptr, &tw, &th ) == 0 &&
                tw > 0 && th > 0 ) {
                const SDL_Rect sr = t->get_src_rect();
                if( sr.w > 0 && sr.h > 0 ) {
                    info.tex = t->get_sdl_texture();
                    info.uv0 = ImVec2( static_cast<float>( sr.x ) / tw,
                                       static_cast<float>( sr.y ) / th );
                    info.uv1 = ImVec2( static_cast<float>( sr.x + sr.w ) / tw,
                                       static_cast<float>( sr.y + sr.h ) / th );
                    return info;
                }
            }
        }
    }
    if( text_mode ) {
        // tname(1, false) drops the damage/charge prefix ("++"), so the first two
        // code points are the item name rather than its condition markers.
        std::string full = remove_color_tags( it.tname( 1, false ) );
        size_t start = full.find_first_not_of( " \t\r\n" );
        if( start == std::string::npos ) {
            full = remove_color_tags( it.display_name() );
            start = full.find_first_not_of( " \t\r\n" );
        }
        const std::string visible_name = start == std::string::npos ? full : full.substr( start );
        size_t cut = 0;
        for( int n = 0; n < 2 && cut < visible_name.size(); ++n ) {
            const unsigned char c = static_cast<unsigned char>( visible_name[cut] );
            cut += c < 0x80 ? 1 : ( c < 0xE0 ? 2 : ( c < 0xF0 ? 3 : 4 ) );
        }
        info.label = visible_name.substr( 0, cut );
    } else {
        info.label = remove_color_tags( it.symbol() );
    }
    if( info.label.empty() ) {
        info.label = remove_color_tags( name_plain );
    }
    return info;
}

void draw_icon_graphic( const item_icon_info &info, const ImVec2 &mn, const ImVec2 &mx )
{
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float pad = std::max( 2.0f, ImGui::GetFontSize() * 0.15f );
    const ImVec2 p0( mn.x + pad, mn.y + pad );
    const ImVec2 p1( mx.x - pad, mx.y - pad );
    dl->PushClipRect( mn, mx, true );
    if( info.tex != nullptr && p1.x > p0.x && p1.y > p0.y ) {
        dl->AddImage( reinterpret_cast<ImTextureID>( info.tex ), p0, p1, info.uv0, info.uv1 );
    } else if( !info.label.empty() ) {
        ImFont *font = ImGui::GetFont();
        const float font_size = ImGui::GetFontSize() * 0.6f;
        const ImVec2 ts = font->CalcTextSizeA( font_size, FLT_MAX, 0.0f, info.label.c_str() );
        const ImVec2 pos( mn.x + ( mx.x - mn.x - ts.x ) * 0.5f,
                          mn.y + ( mx.y - mn.y - ts.y ) * 0.5f );
        dl->AddText( font, font_size, pos, ImGui::GetColorU32( ImGuiCol_Text ),
                     info.label.c_str() );
    }
    dl->PopClipRect();
}

} // namespace ui_shell

#endif // TILES
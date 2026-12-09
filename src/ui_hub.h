#ifndef CATA_SRC_UI_HUB_H
#define CATA_SRC_UI_HUB_H

#include <string>
#include <vector>

namespace hub
{

enum class page : int {
    inventory = 0,
    character,
    craft,
    construct,
    map,
    mission,
    faction,
    help,
    // Context page opened from the world (examining a vehicle).  It is not a
    // tab: order() stays the eight global pages; Esc/X returns to the map.
    vehicle,
    // Standalone keybinding screen. Not in order(): it is not a page tab.
    keys,
};

/** Tab order.  Keep in sync with the switch in open(). */
const std::vector<page> &order();

/** Localized tab caption. */
std::string name( page p );

/** Next / previous page with wraparound.  dir > 0 means forward. */
page step( page cur, int dir );

/** True once the page has a real implementation in the modern shell.
 *  Unfinished pages stay false so their key still opens the original screen. */
bool page_ready( page p );

/** Page-key routing used by handle_action: if the page is ready and the modern
 *  shell is enabled, open it and return true; otherwise keep the original behavior. */
bool route_action( const std::string &action );

/** Case-insensitive substring match used by the shell's list filters.  Chinese
 *  text also matches full pinyin and pinyin initials, so "ylbf" finds 医用纱布.
 *  English item ids must be matched by the caller with the same function. */
bool search_match( const std::string &text, const std::string &qry );

/** Actually open the page (may be a modal screen that blocks until closed). */
void open( page p );

/** Queue a page change for the next game loop iteration.  The caller must
 *  return out of its own screen right after this. */
void go( page p );

} // namespace hub

#endif // CATA_SRC_UI_HUB_H

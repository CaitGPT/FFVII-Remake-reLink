// Where the game's code for its Options screen is. Everything is found by byte pattern in the EXE file; no address is kept here.
#pragma once
#include <cstdint>
#include <string>

namespace relink {
struct Sites {
    // The Options screen (EndNewOptionsMenu)
    uintptr_t construct = 0;      // (menu): fills the list of categories, on every opening
    uintptr_t tick = 0;           // (menu, geometry, seconds)
    uintptr_t key_down = 0;       // (menu, reply, geometry, key event) -> reply
    uintptr_t category = 0;       // (menu, row, bool): a category was chosen
    uintptr_t option = 0;         // (menu, row): an option was chosen; opens its list or gauge
    uintptr_t apply = 0;          // (menu, row in the list): a value was chosen
    uintptr_t get = 0;            // (menu, category, option row) -> the value's number
    uintptr_t set = 0;            // (menu, option's kind, value's number)
    uintptr_t reset = 0;          // (menu): "Reset All" was confirmed
    // What it uses
    uintptr_t set_count = 0;      // (box, rows)
    uintptr_t refresh = 0;        // (box)
    uintptr_t select = 0;         // (box, user, row, bool, bool, null)
    uintptr_t find_widget = 0;    // (tree, name*) -> widget
    uintptr_t set_text = 0;       // (text widget, String*): takes the text over
    uintptr_t title_name = 0;     // the name of the widget with the page's title
    uintptr_t popup_name = 0;     // the name of the pop-up list
    uintptr_t place = 0;          // (widget): puts a changed shift (+0x90, +0x94) into effect
    uintptr_t cancel_key = 0;     // the name of the cancel key
    // Names of keys, 0 when they weren't found: then only those shortcuts are missing
    uintptr_t key_g = 0, key_r = 0, key_back = 0, pad_left = 0, pad_top = 0, pad_accept = 0;
    uintptr_t localise = 0;       // (out, id, language): "$id" to its text
    uintptr_t free = 0;           // (memory)
    uintptr_t allocator = 0;      // the engine's allocator object, once it has been made
};
bool FindKeyNames(Sites* sites);                // in the running image; false when one is missing
bool FindSites(Sites* sites, std::string* missing);
}  // namespace relink

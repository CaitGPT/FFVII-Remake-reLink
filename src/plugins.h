// Plugins that reLink starts itself, and what mods can ask it for (sdk\reFramework.h). Everything on the game's own thread.
#pragma once
#include "browser.h"

namespace relink {
void StartPlugins(Library& library, Browser& browser, const wchar_t* game_folder, bool early);   // early: before the game's code runs; later: its first frame
}

// The quick key: from the field straight to the Mods list.
#pragma once
#include "sites.h"
#include <string>

namespace relink {
bool FindField(std::string* missing);
extern void (*first_frame)();                  // called once, on the game's thread, when it runs
bool StartField(uint32_t game_thread, uintptr_t select_row);   // once the menu is hooked
void SetQuickKey(int number);                  // 0 none, 1 to 12 for F1 to F12. Kept in a file
int QuickKey();
// For the menu's hooks, on the game's thread
bool QuickArrived();                           // Options is open: true once, when the quick key brought the player here
}  // namespace relink

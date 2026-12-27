// The Mods list over the running game: the game's own Options screen, made by us while the player is in the field.
#pragma once
#include "sites.h"
#include <string>

namespace relink {
bool FindField(std::string* missing);
bool StartField(uint32_t game_thread);         // once the menu is hooked
void SetQuickKey(int number);                  // 0 none, 1 to 12 for F1 to F12. Kept in a file
int QuickKey();
// For the menu's hooks, on the game's thread
bool FieldMenu(const void* menu);
void FieldTick(void* menu, uint8_t state);     // after the menu's own tick
}  // namespace relink

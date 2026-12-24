// The contract between the starter (d3d9.dll beside the game's EXE) and a mod. Frozen: version 1 never changes.
//
// The starter loads every End\Mods\<folder>\*.mod.dll and calls its RebirthModStart export once, on the game's main thread, before any of
// the game's own code has run (no engine, no objects, no saves read yet). Folders go in alphabetical order.
#pragma once
#include <stdint.h>

struct RebirthStarterInfo {
    uint32_t size;              // sizeof(RebirthStarterInfo) of the starter; later versions only add at the end
    uint32_t version;           // the starter's version
    const wchar_t* mod_folder;  // the folder of this mod's DLL, no trailing backslash. Valid during the call
    const wchar_t* game_folder; // End\Binaries\Win64, no trailing backslash. Valid during the call
};
extern "C" typedef void (*RebirthModStartFn)(const RebirthStarterInfo*);
#define REBIRTH_MOD_START_NAME "RebirthModStart"

// Pictures in the Options screen: the symbols before the mods' names, and a mod's banner or preview.
//
// The game has no function left that reads an image file. So the PNG is read by Windows, cut into rectangles whose colours run evenly, and
// those are drawn once into a texture with the functions the game's own scripts draw with. Image widgets then show it like any other.
#pragma once
#include "sites.h"
#include <string>
#include <vector>

namespace relink {
struct Pixels { int width = 0, height = 0; std::vector<uint8_t> rgba; };
struct Patch { uint16_t x, y, w, h; uint32_t colors[4]; };           // corners: top left, top right, bottom left, bottom right; RGBA
bool ReadPng(const std::wstring& path, Pixels* out);                 // a file, or "*name" for one of our symbols; at most 512 wide and high. Needs COM
std::vector<Patch> Patches(const Pixels& p);
const wchar_t* Symbol(const std::wstring& icon);                     // reLink's icon names -> one of our symbols, null when there is none

bool FindPictures(std::string* missing);
void PicturesFor(void* menu, bool again);                            // the menu was made, or made again
struct Shown {
    std::vector<std::wstring> icons;                                 // of the rows that can be seen, from the top; "" for none
    float up = 0;                                                    // the first row is so far above its place
    bool dim = false;                                                // the list is in the background
    std::wstring picture;                                            // a file
    bool operator==(const Shown&) const = default;
};
void ShowPictures(void* menu, const Shown& now);                     // every frame, on the game's thread
}  // namespace relink

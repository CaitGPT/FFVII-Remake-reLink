#pragma once
#include "sites.h"
#include <vector>

namespace relink {
bool StartMenu(const Sites& found, const std::vector<std::wstring>& places);   // places: folders that hold mod folders
}

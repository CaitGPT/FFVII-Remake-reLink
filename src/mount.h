#pragma once
#include "library.h"
#include <cstdint>
namespace relink {
uintptr_t FindMount();                          // 0 when this version of the game has it elsewhere
bool WatchArchives(Library& library);           // before the game's own code runs. False: the game mounts as it likes, nothing is changed
}

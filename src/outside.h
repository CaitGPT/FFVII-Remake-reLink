// The two things that go beyond the game: asking GitHub for a newer version, when the player wants that, and Windows' window for choosing a folder.
#pragma once
#include <string>

namespace relink {
bool Newer(const std::wstring& there, const std::wstring& here);   // "v1.10.0" is newer than "1.9.2"
std::wstring Latest(const wchar_t* repository);                    // the version of its latest release, "" when it can't be had. Takes a while
int Updates();                                                     // 0 off, 1 on. Kept in a file; off at first
void SetUpdates(int on);                                           // looks at once when it is turned on
void LookForUpdate();                                              // when it is on, on a thread of its own
std::wstring NewVersion();                                         // the newer version there is, or ""
void ChooseFolder();                                               // opens the window, on a thread of its own
std::wstring ChosenFolder();                                       // once, when the player has chosen one
}  // namespace relink

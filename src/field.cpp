// The quick key: from the field straight to the Mods list, in the game's own menu.
#include "field.h"
#include "native.h"
#include "settings.h"
#include "../third_party/modbase/src/internal.h"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <vector>
#include <xinput.h>

namespace relink {
namespace {
template <class T> T& At(void* o, size_t offset) { return *reinterpret_cast<T*>(static_cast<uint8_t*>(o) + offset); }
template <class F, class... A> auto Call(uintptr_t f, A... a) { return reinterpret_cast<F>(f)(a...); }
enum { kName, kCanAct, kPauseClosed };
std::vector<Wanted> code = {
    {"Conv_StringToInt *Conv_StringToName Conv_StringToRotator"},
    {"GetEndTargetPointTransform *IsEnableFieldControler IsEnableFieldFullScreenMainMenu"}, {"IsMessageWindowClosed *IsPauseMenuClosed IsSubtitleClosed"}};

// Script code for a call
struct Script {
    std::vector<uint8_t> bytes;
    Script& False() { bytes.push_back(0x28); return *this; }
};
uint64_t Run(int which, void* self, Script script = {})
{
    script.bytes.insert(script.bytes.end(), 16, uint8_t(0x16));        // the end of the arguments
    alignas(16) uint8_t frame[0x200]{}, result[64]{};
    At<void*>(frame, 0x18) = self;
    At<const uint8_t*>(frame, 0x20) = script.bytes.data();
    code[which].code(self, frame, result);
    return At<uint64_t>(result, 0);
}

uint64_t Name(const char* text) { return MakeName(code[kName].code, text); }
// The left list of a page. Its rows' number is at +0x7F0, as in the Options screen
void* List(void* page)
{
    static const uint64_t list = Name("EndVirtualScrollBox"), left = Name("LeftMenu_ScrollBox");
    void* found = nullptr;
    if (page) EachObject([&](void* o) {
        void* c = At<uint64_t>(o, 0x18) == left ? At<void*>(o, 0x10) : nullptr;
        if (!c || At<uint64_t>(c, 0x18) != list) return false;
        for (void* outer = o; outer && !found; outer = At<void*>(outer, 0x20)) if (outer == page) found = o;
        return found != nullptr;
    });
    return found;
}
uintptr_t select;                              // (list, user, row, bool, bool, null)
bool Select(void* page, bool last)
{
    void* list = List(page);
    const int rows = list ? At<int>(list, 0x7F0) : 0;
    if (rows < 1 || rows > 30) return false;
    Call<void (*)(void*, int32_t, int32_t, uint32_t, uint8_t, void*)>(select, list, 0, last ? rows - 1 : 0, 0u, uint8_t(0), nullptr);
    return true;
}

uint32_t game_thread;
bool usable;                                   // everything for the quick key was found
std::atomic<int> quick_key{8};
// The way there: the keys a player would press. M opens the menu. The last row is System, and its first row is Options; the
// rows are chosen by us, as the game may remember another one.
enum { Nowhere, MainMenu, ToSystem, System, ToOptions, Options } way = Nowhere;
uint64_t step_at;                              // since when we are at this step
int tries;
uint64_t page_class[2];

bool Ours()
{
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}
bool Sticks()                                  // both sticks pressed in
{
    static const auto get = [] {
        HMODULE x = GetModuleHandleW(L"xinput1_3.dll");
        if (!x) x = LoadLibraryExW(L"xinput1_4.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return x ? reinterpret_cast<decltype(&XInputGetState)>(GetProcAddress(x, "XInputGetState")) : nullptr;
    }();
    constexpr WORD both = XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB;
    static uint64_t looked;                    // asking for a controller that isn't there is slow: a free place is asked every 3 seconds
    static bool here[4];
    const bool all = GetTickCount64() - looked > 3000;
    if (all) looked = GetTickCount64();
    bool pressed = false;
    for (DWORD i = 0; get && i < 4; ++i) {
        if (!here[i] && !all) continue;
        XINPUT_STATE s{};
        here[i] = get(i, &s) == ERROR_SUCCESS;
        pressed |= here[i] && (s.Gamepad.wButtons & both) == both;
    }
    return pressed;
}
uint32_t down_key;                             // a press of ours that is still down
uint64_t down_since;
void Key(uint32_t scan, bool up)
{
    INPUT i{};
    i.type = INPUT_KEYBOARD;
    i.ki.wScan = WORD(scan & 0xFF);
    i.ki.dwFlags = KEYEVENTF_SCANCODE | (scan > 0xFF ? KEYEVENTF_EXTENDEDKEY : 0) | (up ? KEYEVENTF_KEYUP : 0);
    SendInput(1, &i, sizeof i);
}
constexpr uint32_t kEnter = 0x1C;
uint32_t MenuKey() { const UINT m = MapVirtualKeyW('M', MAPVK_VK_TO_VSC); return m ? m : 0x32; }   // M is elsewhere on some keyboards
void Press(uint32_t scan) { Key(scan, false); down_key = scan; down_since = GetTickCount64(); }
void Go(decltype(way) next) { way = next; step_at = GetTickCount64(); }
bool Closed() { return Run(kPauseClosed, nullptr) & 1; }
void Start()
{
    if (!(Run(kCanAct, nullptr, Script().False()) & 1) || !Closed()) return rb::Log("quick key: not now");
    page_class[0] = Name("MainMenu_Top_Test_C");
    page_class[1] = Name("MainMenu_System_Test_C");
    tries = 1;
    Press(MenuKey());                          // the game's ShowPauseMenu opens it too, but such a menu doesn't close cleanly
    Go(MainMenu);
}
void Walk(uint64_t now)
{
    if (now - step_at > 5000 || !Ours()) { rb::Log("quick key: stopped at step %d", int(way)); way = Nowhere; return; }
    if (way == MainMenu && Closed()) {         // the player gave the menu another key: nothing is open, nothing more is pressed
        if (now - step_at < 700) return;
        if (++tries > 3) { rb::Log("quick key: M did not open the menu"); way = Nowhere; return; }
        Press(MenuKey());
        Go(MainMenu);
        return;
    }
    // Should a page be late, the row we chose is still System: one confirm more only opens it
    switch (way) {
    case MainMenu: if (now - step_at > 800) { tries = 0; Go(Select(NewestObject(page_class[0]).at, true) ? ToSystem : Nowhere); } break;
    case ToSystem: if (now - step_at > 200) { ++tries; Press(kEnter); Go(System); } break;
    case System:                               // the game misses a confirm now and then: again, until the page is there
        if (now - step_at < 700) break;
        if (Select(NewestObject(page_class[1]).at, false)) { tries = 0; Go(ToOptions); }
        else if (tries < 4) Go(ToSystem);
        else { rb::Log("quick key: System did not open"); way = Nowhere; }
        break;
    case ToOptions: if (now - step_at > 200) { ++tries; Press(kEnter); Go(Options); } break;
    case Options:
        if (now - step_at < 1200) break;
        if (tries < 3 && Select(NewestObject(page_class[1]).at, false)) Go(ToOptions);
        else { rb::Log("quick key: Options did not open"); way = Nowhere; }
        break;
    default: break;
    }
}
void Frame()
{
    static uint64_t looked, since;
    const uint64_t now = GetTickCount64();
    if (now - looked < 30) return;
    looked = now;
    if (down_key) {                            // let go first, also when we are there already: a key left down swallows the player's next press
        if (now - down_since > 90) { Key(down_key, true); down_key = 0; }
        return;
    }
    if (way != Nowhere) return Walk(now);
    const int key = quick_key;
    const bool down = key && ((GetAsyncKeyState(VK_F1 + key - 1) & 0x8000) || Sticks()) && Ours();
    if (down) { if (!since) since = now; return; }
    if (since && now - since >= 400) Start();  // held for a moment, so that a mod's own key can share it; and let go, or the game may miss ours
    since = 0;
}
// The game's own look for Windows messages, once a frame on its thread, outside of everything else it does
decltype(&PeekMessageW) peek;
BOOL WINAPI OnPeek(MSG* message, HWND window, UINT low, UINT high, UINT remove)
{
    static bool inside;
    const BOOL got = peek(message, window, low, high, remove);
    if (!got && !inside && GetCurrentThreadId() == game_thread) {
        inside = true;
        if (const auto first = std::exchange(first_frame, nullptr)) first();
        if (usable) Frame();
        inside = false;
    }
    return got;
}
void** PeekSlot()
{
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(rb::exe + reinterpret_cast<const IMAGE_DOS_HEADER*>(rb::exe)->e_lfanew);
    const auto& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!directory.VirtualAddress) return nullptr;
    for (auto* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(rb::exe + directory.VirtualAddress); d->Name; ++d) {
        if (_stricmp(reinterpret_cast<const char*>(rb::exe + d->Name), "user32.dll")) continue;
        const auto* names = reinterpret_cast<const uint64_t*>(rb::exe + d->OriginalFirstThunk);
        for (int i = 0; names[i]; ++i)
            if (!(names[i] >> 63) && !strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(rb::exe + names[i])->Name, "PeekMessageW")) return reinterpret_cast<void**>(rb::exe + d->FirstThunk) + i;
    }
    return nullptr;
}
}  // namespace

void (*first_frame)();
bool FindField(std::string* missing)
{
    FindNatives({&code}, missing);
    if (!PeekSlot()) *missing += (missing->empty() ? "" : ", ") + std::string("PeekMessageW");
    return missing->empty();
}
void StartField(uintptr_t select_row)
{
    std::string text;
    if (ReadFile(DataFolder() + L"\\quick-key.txt", &text, 16)) quick_key = std::clamp(atoi(text.c_str()), 0, 12);
    select = select_row;
    usable = true;
}
bool HookFrames(uint32_t thread)
{
    game_thread = thread;
    void** slot = PeekSlot();
    DWORD old;
    if (!slot || !VirtualProtect(slot, 8, PAGE_READWRITE, &old)) return false;
    peek = reinterpret_cast<decltype(peek)>(*slot);
    InterlockedExchangePointer(slot, reinterpret_cast<void*>(OnPeek));
    VirtualProtect(slot, 8, old, &old);
    return true;
}
int QuickKey() { return quick_key; }
void SetQuickKey(int n)
{
    quick_key = std::clamp(n, 0, 12);
    MakeFolders(DataFolder());
    WriteFile(DataFolder() + L"\\quick-key.txt", std::to_string(int(quick_key)));
}
bool QuickArrived()
{
    if (way != Options) return false;
    way = Nowhere;
    return true;
}
}  // namespace relink

// The game's script functions are called by name: its tables pair each name with the function that reads the arguments from script
// code, so we hand it a few bytes of that. Nothing here is tied to one version of the EXE.
#include "field.h"
#include "layout.h"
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
using Native = void (*)(void* self, void* frame, void* result);
struct Wanted { const char *name, *before, *after; Native code; };     // the names beside it in the table: they tell the classes apart
enum { kCreate, kShow, kRemove, kFocus, kMenuInput, kGameInput, kPlayer, kName, kCanAct, kPauseClosed };
Wanted code[] = {
    {"Create", "ClearUserFocus", "CreateDragDropOperation"}, {"AddToViewport", "AddToPlayerScreen", "GetAlignmentInViewport"},
    {"RemoveFromParent", "IsVisible", "ResetCursor"}, {"SetKeyboardFocus", "SetIsEnabled", "SetNavigationRule"},
    {"SetInputMode_UIOnlyEx", "SetInputMode_UIOnly", "SetMousePosition"}, {"SetInputMode_GameOnly", "SetInputMode_GameAndUIEx", "SetInputMode_UIOnly"},
    {"GetPlayerController", "GetPlayerCharacter", "GetPlayerControllerID"}, {"Conv_StringToName", "Conv_StringToInt", "Conv_StringToRotator"},
    {"IsEnableFieldControler", "GetEndTargetPointTransform", "IsEnableFieldFullScreenMainMenu"}, {"IsPauseMenuClosed", "IsMessageWindowClosed", "IsSubtitleClosed"}};
uintptr_t objects, object_count;               // the engine's table of objects: 24 bytes each
void (*open_menu)(void*, void*);               // plays the opening and gives the menu its cursor

// Script code for a call
struct Script {
    std::vector<uint8_t> bytes;
    template <class T> Script& Raw(uint8_t op, T value) { bytes.push_back(op); const auto* p = reinterpret_cast<const uint8_t*>(&value); bytes.insert(bytes.end(), p, p + sizeof(T)); return *this; }
    Script& Object(void* o) { return Raw(0x20, o); }
    Script& Int(int32_t v) { return Raw(0x1D, v); }
    Script& Byte(uint8_t v) { return Raw(0x24, v); }
    Script& False() { bytes.push_back(0x28); return *this; }
    Script& Text(const char* s) { bytes.push_back(0x1F); bytes.insert(bytes.end(), s, s + strlen(s) + 1); return *this; }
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

bool ReadsFrame(uintptr_t f)                   // the table with the functions, not the one with what describes them: these read the script code
{
    const auto* p = reinterpret_cast<const uint8_t*>(f);
    for (int i = 0; i < 0x50; ++i) {
        if (p[i] == 0xCC && p[i + 1] == 0xCC) return false;
        if ((p[i] & 0xF8) == 0x48 && (p[i + 1] == 0x8B || p[i + 1] == 0x83 || p[i + 1] == 0x39) && (p[i + 2] & 0xC0) == 0x40 && p[i + 3] == 0x20 && (p[i + 2] & 7) != 4 && (p[i + 2] & 7) != 5) return true;
    }
    return false;
}

void* ObjectNamed(uint64_t name, uint64_t class_name, bool of_class)   // by its own name, or (of_class) the first real one of a class
{
    const auto* table = *reinterpret_cast<uint8_t* const*>(objects);
    const int count = *reinterpret_cast<const int*>(object_count);
    for (int i = 0; table && i < count; ++i) {
        void* o = *reinterpret_cast<void* const*>(table + size_t(i) * 24);
        if (!o || At<uint32_t>(o, 8) & 0x10) continue;                 // a class's default object
        if (!of_class && At<uint64_t>(o, 0x18) != name) continue;
        void* c = At<void*>(o, 0x10);
        if (c && At<uint64_t>(c, 0x18) == class_name) return o;
    }
    return nullptr;
}
uint64_t Name(const char* text) { return Run(kName, nullptr, Script().Text(text)); }

uint32_t game_thread;
std::atomic<int> quick_key{8};
void *menu, *player;                           // ours, while it is open
bool opened;
uint64_t closing, ticked;

void Close()
{
    Run(kRemove, menu);
    Run(kGameInput, nullptr, Script().Object(player));
    rb::Log("field menu closed");
    menu = nullptr;
}
void Open()
{
    if (!(Run(kCanAct, nullptr, Script().False()) & 1) || !(Run(kPauseClosed, nullptr) & 1)) return rb::Log("field menu: not now");
    static const uint64_t screen = Name("MainMenu_OptionsTop2_C"), blueprint = Name("WidgetBlueprintGeneratedClass"), instance = Name("GameInstance");
    void* game = ObjectNamed(0, instance, true);
    void* cls = ObjectNamed(screen, blueprint, false);
    player = game ? reinterpret_cast<void*>(Run(kPlayer, nullptr, Script().Object(game).Int(0))) : nullptr;
    if (!player || !cls) return rb::Log("field menu: %s is not there", !game ? "the game instance" : !player ? "the player" : "the Options screen");
    void* made = reinterpret_cast<void*>(Run(kCreate, nullptr, Script().Object(player).Object(cls).Object(player)));
    if (!made) return rb::Log("field menu: not made");
    menu = made;
    opened = false;
    closing = 0;
    ticked = GetTickCount64();
    At<uint8_t>(menu, 0x1A4) |= 2;             // can have the keyboard
    Run(kShow, menu, Script().Int(500));
    Run(kMenuInput, nullptr, Script().Object(player).Object(menu).Byte(0));
    Run(kFocus, menu);
    rb::Log("field menu opened");
}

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
    XINPUT_STATE s{};
    constexpr WORD both = XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB;
    return get && get(0, &s) == ERROR_SUCCESS && (s.Gamepad.wButtons & both) == both;
}
void Frame()
{
    static uint64_t looked, since;
    static bool done;
    const uint64_t now = GetTickCount64();
    if (now - looked < 30) return;
    looked = now;
    if (menu && now - ticked > 3000) menu = nullptr;                   // the game threw it away, for another map
    const int key = quick_key;
    const bool down = key && ((GetAsyncKeyState(VK_F1 + key - 1) & 0x8000) || Sticks()) && Ours();
    if (!down) { since = 0; done = false; return; }
    if (!since) since = now;
    if (done || menu || now - since < 400) return;                     // held for a moment, so that a mod's own key can share it
    done = true;
    Open();
}
// The game's own look for Windows messages, once a frame on its thread, outside of everything else it does
decltype(&PeekMessageW) peek;
BOOL WINAPI OnPeek(MSG* message, HWND window, UINT low, UINT high, UINT remove)
{
    static bool inside;
    const BOOL got = peek(message, window, low, high, remove);
    if (!got && !inside && GetCurrentThreadId() == game_thread) { inside = true; Frame(); inside = false; }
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

bool FindField(std::string* missing)
{
    const auto no = [&](const std::string& what) { *missing += (missing->empty() ? "" : ", ") + what; };
    // mov byte [menu+360], 1; mov rsi, [menu+198]; lea rax
    static rb::Site site[] = {{"opening", "C6 83 60 03 00 00 01 48 8B B3 98 01 00 00 48 8D 05"}};
    if (rb::FindCode(site)) {
        DWORD64 base = 0;
        if (const auto* f = RtlLookupFunctionEntry(site[0].at, &base, nullptr)) open_menu = reinterpret_cast<void (*)(void*, void*)>(base + f->BeginAddress);
    }
    if (!open_menu) no("opening");
    // A weak pointer is looked up: cmp index, [count]; jge; index * 3; mov rax, [objects]; lea r8, [rax + rcx * 8]; test. Many places do it, with the same table
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(rb::exe + reinterpret_cast<const IMAGE_DOS_HEADER*>(rb::exe)->e_lfanew);
    const IMAGE_SECTION_HEADER* text = IMAGE_FIRST_SECTION(nt);
    const auto* p = reinterpret_cast<const uint8_t*>(rb::exe + text->VirtualAddress);
    static const uint8_t middle[] = {0x48, 0x8D, 0x0C, 0x40, 0x48, 0x8B, 0x05}, after[] = {0x4C, 0x8D, 0x04, 0xC8, 0x4D, 0x85, 0xC0};
    for (size_t i = 0; i + 40 < text->Misc.VirtualSize && !objects; ++i)
        if (p[i] == 0x3B && p[i + 1] == 0x05 && p[i + 6] == 0x7D && !memcmp(p + i + 8, middle, 7) && !memcmp(p + i + 19, after, 7)) {
            object_count = rb::Rel32(uintptr_t(p + i + 2));
            objects = rb::Rel32(uintptr_t(p + i + 15));
        }
    if (!objects || object_count <= objects || object_count - objects > 0x20) no("objects");
    const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    const uintptr_t low = rb::exe + text->VirtualAddress + text->Misc.VirtualSize, high = rb::exe + nt->OptionalHeader.SizeOfImage - 64;
    const auto is = [&](uintptr_t at, const char* name) { return at >= low && at < high && !strcmp(reinterpret_cast<const char*>(at), name); };
    for (Wanted& w : code) w.code = nullptr;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (memcmp(s[i].Name, ".rdata", 6) && memcmp(s[i].Name, ".data", 5)) continue;
        const auto* q = reinterpret_cast<const uintptr_t*>(rb::exe + s[i].VirtualAddress);
        for (size_t k = 2; k + 4 < s[i].Misc.VirtualSize / 8; ++k) {
            if (q[k] < low || q[k] >= high || q[k - 2] < low || q[k - 2] >= high || q[k + 2] < low || q[k + 2] >= high || q[k + 1] >= low || q[k + 1] < rb::exe) continue;
            for (Wanted& w : code)
                if (!w.code && is(q[k], w.name) && is(q[k - 2], w.before) && is(q[k + 2], w.after) && ReadsFrame(q[k + 1])) w.code = reinterpret_cast<Native>(q[k + 1]);
        }
    }
    for (const Wanted& w : code) if (!w.code) no(w.name);
    if (!PeekSlot()) no("PeekMessageW");
    return missing->empty();
}
bool StartField(uint32_t thread)
{
    std::string text;
    if (ReadFile(DataFolder() + L"\\quick-key.txt", &text, 16)) quick_key = std::clamp(atoi(text.c_str()), 0, 12);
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
bool FieldMenu(const void* m) { return m && m == menu; }
void FieldTick(void* m, uint8_t state)
{
    if (!FieldMenu(m)) return;
    ticked = GetTickCount64();
    if (!opened && state == 0) { opened = true; return open_menu(nullptr, m); }
    if (opened && state == 8 && !closing) closing = GetTickCount64();
    if (closing && GetTickCount64() - closing > 250) Close();
}
}  // namespace relink

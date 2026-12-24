// Rebirth mod base: what a FINAL FANTASY VII REBIRTH mod needs from the game, without UE4SS. Compiled into each mod's own DLL.
// The guide is docs/GUIDE.md. Everything here reports failure by its return value; nothing throws out of the library.
//
// Threads: "game" means the game's own thread (inside ready, tick, timers, hooks and callbacks). Everything that touches objects is for
// that thread only, unless it says "any thread".
#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

struct RebirthStarterInfo;

namespace rb {

// ---- 1. A mod ----------------------------------------------------------------------------------------------------------------------

struct Mod {
    const char* id;                            // letters and digits, never changes: "CombatShortcuts". One copy of an id runs per game
    const char* name;                          // for messages: "Combat Shortcuts"
    const char* version;                       // "1.1.0"
    std::vector<const char*> old_folders;      // the UE4SS version's folders in ue4ss\Mods; see OldCopy
    // In this order; each may be left out. Return false to stay off (say why in the log first).
    std::function<bool()> early;               // the main thread, before any of the game's code: files only, no game memory
    std::function<bool()> search;              // a thread of our own, while the game starts: FindCode, Address
    std::function<bool()> ready;               // game, in the first frame: names, objects, hooks
    std::function<void(float seconds)> tick;   // game, once per frame: also in pause, menus and loading screens
};
void Start(Mod mod, const RebirthStarterInfo* info);   // call from RebirthModStart, once
// The export the starter looks for. In one .cpp:   RB_START({ .id = "...", ... })
#define RB_START(...) \
    extern "C" __declspec(dllexport) void RebirthModStart(const RebirthStarterInfo* info) { rb::Start(rb::Mod __VA_ARGS__, info); }

const std::wstring& ModFolder();               // where the DLL is: End\Mods\<folder>. Any thread
const std::wstring& GameFolder();              // End\Binaries\Win64. Any thread
void Log(const char* format, ...);             // <id>.log in the mod's folder, written by its own thread. Any thread
bool CopyOnce(const std::wstring& from, const std::wstring& to);   // copies a file when `to` doesn't exist and `from` does
std::wstring OldFolder(const char* name);      // ue4ss\Mods\<name> when it is there, or ""
void Notice(const std::wstring& text);         // a message box in front of the game, on its own thread. Any thread

// The UE4SS version of this mod, when it is still installed. The library deals with it: at start it renames the old folder's enabled.txt
// to enabled.txt.off, so UE4SS leaves it alone. If the old one runs all the same (this once, or because mods.txt names it), this mod
// stays off and tells the player. early and search have run by then; ready has not.
enum class OldCopy { None, SwitchedOff, Running };
OldCopy OldCopyState();

// Values shared between our mods' DLLs in this game process. Any thread. Keys up to 63 characters, values up to 447 bytes.
bool Share(const char* key, std::string_view value);
bool Shared(const char* key, std::string* value);

// ---- 2. Time and keys --------------------------------------------------------------------------------------------------------------

bool OnGameThread();                                    // any thread
void NextFrame(std::function<void()> work);             // runs once, on the game's thread. Any thread
int Every(int milliseconds, std::function<bool()> work);   // game; return false to stop. Real time, so pause and slow motion don't matter
void StopTimer(int id);
void OnKey(int virtual_key, std::function<void()> work);   // game; each press, also with a menu open, only with the game in front
bool KeyDown(int virtual_key);                          // held now, with the game in front

// ---- 3. The game's code ------------------------------------------------------------------------------------------------------------

// Finds code by byte pattern ("48 8B 05 ?? ?? ?? ??") in the EXE file on disk, so other mods' changes in memory don't matter.
struct Site {
    const char* name;
    const char* pattern;
    uintptr_t at = 0;       // the address in this process; 0 unless the pattern matched exactly once
    int matches = 0;        // 0, 1, or 2 for "more than one"
};
bool FindCode(Site* sites, size_t count);       // all in one pass. True when each matched once; otherwise logs the ones that didn't
template <size_t N> bool FindCode(Site (&sites)[N]) { return FindCode(sites, N); }
uintptr_t Address(const char* name);            // a name of our address map ("game.save.SaveData"), 0 when not found. In search only
inline uintptr_t Rel32(uintptr_t at) { return at + 4 + *reinterpret_cast<const int32_t*>(at); }   // what a rel32 at `at` points to
bool Untouched(uintptr_t at, size_t size);      // memory there still equals the EXE file
bool FileBytes(uintptr_t at, void* out, size_t size);   // the EXE file's bytes for an address in this process
bool WriteCode(uintptr_t at, const void* bytes, size_t size);   // only when Untouched
uint8_t* NearMemory(size_t size);               // executable memory within reach of a 32-bit jump from the game's code

// Puts `mine` in front of a game function. *original calls on: to the game's function, or to another mod's hook that was there first.
// Never taken out again; a mod that wants to stop calls the original and does nothing else.
bool Hook(const char* name, uintptr_t function, const void* mine, void** original);
template <class F> bool Hook(const char* name, uintptr_t function, F* mine, F** original)
{
    return Hook(name, function, reinterpret_cast<const void*>(mine), reinterpret_cast<void**>(original));
}
bool SwapPointer(const char* name, void** slot, const void* mine, void** original);   // a function table entry, in the same way

// ---- 4. Names, memory, text --------------------------------------------------------------------------------------------------------

struct Name {
    uint32_t index = 0, number = 0;
    bool operator==(const Name&) const = default;
    explicit operator bool() const { return index || number; }
};
static_assert(sizeof(Name) == 8);
Name MakeName(std::wstring_view text);          // any thread, from ready on
Name FindName(std::wstring_view text);          // without making it: empty when the game doesn't know the text yet
std::string NameText(Name name);                // any thread; UTF-8

void* Alloc(size_t size);                       // the game's own allocator, for memory the game will free or resize. Any thread
void* Realloc(void* memory, size_t size);
void Free(void* memory);

template <class T> struct List { T* data = nullptr; int32_t num = 0, max = 0; };   // TArray
struct String : List<wchar_t> {};                                                  // FString; num counts the closing 0
std::wstring Text(const String& s);
String MakeString(std::wstring_view text);      // in the game's memory; free `data` unless the game takes it over
std::string Utf8(std::wstring_view text);
std::wstring Wide(std::string_view utf8);

bool Read(const void* from, void* out, size_t size);   // false instead of a crash when the address is bad
template <class T> bool Read(const void* from, T* out) { return Read(from, out, sizeof(T)); }

// ---- 5. Objects -------------------------------------------------------------------------------------------------------------------

using Object = uint8_t*;                        // a UObject
Object Find(std::wstring_view path);            // "/Script/EndGame.Default__EndMenuAPI", "/Script/Engine.Actor:K2_GetActorLocation"
Object FindClass(const char* name);             // by short name, "EndUserWidget" or "Pause_00_C"
std::vector<Object> ObjectsOf(Object cls, bool subclasses = true);   // live and finished ones, in no promised order; no templates or class defaults
Object FirstOf(const char* class_name);
bool Finished(Object o);                        // false while it is still being made or loaded; reading its fields then can crash
int IndexOf(Object o);                          // its place in the engine's object table: what UE4SS's FindAllOf goes by
Object WorldOf(Object o);                       // the UWorld an actor, component, widget or level is in; null for an asset or a class
Object GameWorld();                             // the world being played, or null
bool IsA(Object object, Object cls);
Object ClassOf(Object o);
Object OuterOf(Object o);
Object ParentOf(Object cls);                    // a class's or struct's parent
Object DefaultOf(Object cls);                   // a class's default object
Name NameOf(Object o);
std::string Path(Object o);                     // "/Script/EndGame.EndMenuAPI:GetString". Any thread, on a live object
std::string FullName(Object o);                 // "Function /Script/EndGame.EndMenuAPI:GetString", as UE4SS writes it
void KeepLoaded(Object o, bool keep = true);    // the garbage collector leaves it alone

class Handle {                                  // an object that may be gone by the time it is used again
    Object object = nullptr;
    int32_t index = -1, serial = 0;
public:
    Handle() = default;
    explicit Handle(Object o);
    Object Get() const;                         // null once the object is gone. Asks the game's object table, not the object
    explicit operator bool() const { return Get() != nullptr; }
};

// ---- 6. Properties and functions by name -----------------------------------------------------------------------------------------

enum class Kind : uint8_t {
    Other, Bool, Int8, Int16, Int32, Int64, UInt8, UInt16, UInt32, UInt64, Float, Double, Name, String, Text,
    Object, Class, WeakObject, SoftObject, Interface, Struct, Array, Set, Map, Delegate
};
struct Property {
    Object raw = nullptr;                       // the FProperty
    std::string name, type;                     // "bHidden", "BoolProperty"
    Kind kind = Kind::Other;
    int offset = 0, size = 0, count = 1;        // size of one element; count > 1 for a fixed array
    uint64_t flags = 0;                         // EPropertyFlags
    uint8_t bool_byte = 0, bool_mask = 0xFF;    // Bool: the byte after offset, and its bits
    Object of = nullptr;                        // Struct: the struct. Object, Class: the class. Enum or byte: the enum, if any
    std::vector<Property> inner;                // Array, Set: the element. Map: key, value
    bool IsParam() const { return flags & 0x80; }
    bool IsOut() const { return flags & 0x100; }
    bool IsConst() const { return flags & 0x2; }
    bool IsReturn() const { return flags & 0x400; }
};
struct Layout {                                 // a class, struct or function
    Object raw = nullptr;
    std::string name;
    int size = 0;                               // for a function: of its parameters
    uint32_t flags = 0;                         // for a function: EFunctionFlags
    std::vector<Property> properties;           // its own first, then its parents'; a function's in order, the return value included
    const Property* Find(std::string_view name) const;   // without regard to case, as the game compares names
};
const Layout* Describe(Object struct_or_class_or_function);   // kept after the first time; null when it isn't one
Object FindFunction(Object cls, std::string_view name);       // parents included; kept after the first time

// A place in memory with its description.
struct Field {
    uint8_t* at = nullptr;
    const Property* property = nullptr;
    explicit operator bool() const { return at != nullptr; }
    template <class T> T Get(T otherwise = {}) const
    {
        if constexpr (std::is_same_v<T, bool>) return at ? GetBool() : otherwise;
        else { if (Fits(sizeof(T))) memcpy(&otherwise, at, sizeof(T)); return otherwise; }
    }
    template <class T> bool Set(const T& value) const
    {
        if constexpr (std::is_same_v<T, bool>) return SetBool(value);
        else { if (!Fits(sizeof(T))) return false; memcpy(at, &value, sizeof(T)); return true; }
    }
    std::wstring GetText() const;               // String, Name or Text
    Object AsObject() const;                   // Object, Class or WeakObject; null when it is empty or gone
    bool SetText(std::wstring_view text) const; // String, Name or Text; what was there is freed
    int Num() const;                            // Array
    Field operator[](int i) const;              // Array element, from 0; empty past the end
    Field operator[](std::string_view member) const;   // Struct member, or a property of the object it holds or points to
private:
    bool Fits(size_t size) const;               // the property is that large (and not a Bool)
    bool GetBool() const;
    bool SetBool(bool value) const;
};
Field Get(Object object, std::string_view property);   // "bHidden", or a path: "Font.Size", "RootComponent.RelativeLocation"

// Off the game's thread nothing is run: a Call says so in Error(), and Find, ObjectsOf, Describe and Get come back empty.
// A call by name:   rb::Call c(menu_api, "GetString"); c.Set("Id", L"$key"); if (c.Run()) text = c["ReturnValue"].GetText();
class Call {
public:
    Call(Object target, std::string_view function);    // target: an object; for a library function, its class's default object
    Call(Object target, Object function);
    ~Call();
    Call(const Call&) = delete;
    Call& operator=(const Call&) = delete;
    explicit operator bool() const { return layout && error.empty(); }
    Field operator[](std::string_view parameter);
    template <class T> Call& Set(std::string_view parameter, const T& value)
    {
        if constexpr (std::is_convertible_v<const T&, std::wstring_view>) Check((*this)[parameter].SetText(value), parameter);
        else Check((*this)[parameter].Set(value), parameter);
        return *this;
    }
    Call& SetList(std::string_view parameter, const std::vector<std::wstring>& texts);   // an array of String or Name
    Call& SetList(std::string_view parameter, const std::vector<Object>& objects);
    std::vector<Object> Objects(std::string_view parameter);   // an array of objects that came back
    bool Run();                                 // false when it couldn't be made; Error says why. Out values can be read afterwards
    const std::string& Error() const { return error; }
    // To make the same call again without looking everything up: Reset() empties the parameters and the error, On() also takes another
    // object. Keep such a Call as long as you like; Run refuses when the object or the function is gone.
    Call& Reset();
    Call& On(Object other);
private:
    void Check(bool ok, std::string_view parameter);
    void Open(Object target_, Object function_, std::string_view name);
    Object target = nullptr, function = nullptr;
    Handle target_alive, function_alive;
    const Layout* layout = nullptr;
    std::vector<uint8_t> memory;
    uint8_t* block = nullptr;
    std::string error;
};
Object NewObject(Object cls, Object outer, Object from_template = nullptr, Name name = {});   // game

// ---- 7. Notices -----------------------------------------------------------------------------------------------------------------

struct Event {                                  // one call of a hooked function
    Object self;
    Object function;
    const Layout* layout;
    bool skip = false;                          // set in `before`: the game's function (and any hook under ours) isn't run
    Field operator[](std::string_view parameter) const;   // before: what the function will read, so it can be changed.
                                                // after: out values and ReturnValue too. Empty when a Blueprint called a native function
                                                // directly: then the game hasn't worked the values out yet (has_values is false)
    bool has_values;
    uint8_t* frame; void* result;               // the engine's FFrame and result pointer
};
using EventFn = std::function<void(Event&)>;
// A script function (native or Blueprint), by its own function pointer: ProcessEvent isn't touched, so Final Foliage's, UE4SS's and other
// mods' hooks go on working. What the game starts and what natives are called from is caught; one Blueprint function calling another
// Blueprint function isn't, since that never leaves the Blueprint interpreter. Several callbacks on one function are fine, in one mod or across mods. Game; calls on other threads pass by.
bool HookFunction(Object function, EventFn before, EventFn after = {});
// Every function with this name, in whichever class, also ones loaded later (Blueprint classes that arrive with a fight). Those are taken
// in the frame after they load. For example "OnTakeDamage", "Construct".
void HookEvery(const char* function_name, EventFn before, EventFn after = {});
// Each new object of the class (subclasses too), in the frame after it was made.
void OnNew(Object cls, std::function<void(Object)> made);

}  // namespace rb

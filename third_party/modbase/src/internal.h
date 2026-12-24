#pragma once
#include "../include/rb.h"

namespace rb {

// Everything the library knows about this build of the game. Found once per game process, then shared between our mods (offsets from the
// EXE's base, except the slots). Kept as plain numbers: Share() stores them as they are.
struct Engine {
    uint32_t objects, names, malloc, make_name, find_object, objects_of, construct;
    uint32_t process_event_slot, tick_slot, vtable_game, vtable_end;
};
inline Engine engine{};
inline uintptr_t exe = 0;                       // the EXE's base
inline DWORD game_thread = 0;

// A lock between our mods' DLLs in this game process
struct ProcessLock {
    HANDLE mutex;
    explicit ProcessLock(const wchar_t* name) : mutex(CreateMutexW(nullptr, FALSE, (L"Local\\RebirthModBase1." + std::wstring(name) + L"." + std::to_wstring(GetCurrentProcessId())).c_str())) { WaitForSingleObject(mutex, INFINITE); }
    ~ProcessLock() { ReleaseMutex(mutex); CloseHandle(mutex); }
    ProcessLock(const ProcessLock&) = delete;
};

bool FindEngine();                              // engine.cpp; on the search thread
void ReleaseImage();                            // the clean copy Address and FindEngine work on
void StartEngine();                             // on the game's thread, before ready
void RunQueues();                               // new objects and functions, once per frame
Object FromWeak(int32_t index, int32_t serial); // what a weak pointer in the game's memory points to
bool IsStruct(Object o);
bool IsFunction(Object o);
bool IsClass(Object o);
bool Movable(uintptr_t function);               // its first instructions can be moved (for the tests)
int Guarded(const char* what, const std::function<void()>& work);   // runs a mod's code: C++ exceptions are logged, crashes noted and passed on

// The engine's own layouts (UE 4.26, checked in the EXE: docs/ENGINE.md)
constexpr size_t kFlags = 0x08, kIndex = 0x0C, kClass = 0x10, kName = 0x18, kOuter = 0x20;                    // UObject
constexpr size_t kNext = 0x28, kSuper = 0x40, kChildren = 0x48, kFields = 0x50, kSize = 0x58;                  // UField, UStruct
constexpr size_t kFuncFlags = 0xB0, kParmsSize = 0xB6, kFunc = 0xD8;                                           // UFunction
constexpr size_t kCastFlags = 0xD0, kDefault = 0x118;                                                          // UClass
constexpr size_t kFieldClass = 0x08, kFieldNext = 0x20, kFieldName = 0x28;                                     // FField
constexpr size_t kDim = 0x38, kElement = 0x3C, kPropFlags = 0x40, kOffset = 0x4C, kExtra = 0x78;                // FProperty
constexpr size_t kDestroyValue = 0xF0, kInitializeValue = 0xF8;                                                // FProperty's table
constexpr size_t kCode = 0x20, kLocals = 0x28, kOutParms = 0x78;                                               // FFrame
constexpr size_t kChunks = 0x10, kNum = 0x24, kItem = 0x18, kPerChunk = 0x10000, kListeners = 0xE0, kSerial = 0x128;   // FUObjectArray
constexpr uint32_t kUnreachable = 1u << 28, kPendingKill = 1u << 29, kRootSet = 1u << 30, kAsyncLoading = 1u << 27;   // FUObjectItem flags

template <class T> T& At(const void* base, size_t offset) { return *reinterpret_cast<T*>(const_cast<uint8_t*>(static_cast<const uint8_t*>(base)) + offset); }
template <class F, class... A> auto Virtual(void* object, size_t offset, A... a) { return reinterpret_cast<F>(At<void**>(object, 0)[offset / 8])(object, a...); }

}  // namespace rb

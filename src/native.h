// The game's script functions, called by name. Its tables pair each name with a function that takes its arguments the way script code hands
// them over; nothing here is tied to one version of the EXE.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace relink {
using Native = void (*)(void* self, void* frame, void* result);
// `names`: a run of names as they stand in one table, with a * before the one wanted: they tell the classes apart. A $ at the end: the table ends there
struct Wanted { const char* names; Native code = nullptr; };
bool FindNatives(const std::vector<std::vector<Wanted>*>& wanted, std::string* missing);   // also the engine's table of objects

// The arguments of one call, laid out in memory with a description for each. The game copies them through our own function
class Args {
public:
    template <class T> Args& Add(const T& value) { return Put(&value, sizeof(T), alignof(T) > 8 ? 8 : alignof(T), false); }
    template <class T> Args& List(const T* data, int count) { const Header h{data, count, int(sizeof(T))}; return Put(&h, sizeof h, 8, true); }   // a TArray by value: the game gets a copy it frees
    uint64_t Call(Native code, void* self);
    template <class T> T& Get(size_t index) { return *reinterpret_cast<T*>(memory.data() + places[index]); }   // after the call
private:
    struct Header { const void* data; int count, size; };
    Args& Put(const void* value, size_t size, size_t align, bool list);
    std::vector<uint8_t> memory;
    std::vector<size_t> places, sizes;
    std::vector<bool> lists;
};
void SetNativeMemory(void* (*alloc)(size_t));
bool ArgsFit(Native code);                     // this version of the game reads descriptions laid out as Args makes them

uint64_t MakeName(Native string_to_name, const char* text);
struct Object { void* at = nullptr; int number = -1; };
Native FunctionOf(void* its_class, uint64_t name);   // null when it isn't there
Object NewestObject(uint64_t class_name);      // by the number in its name; a class's default object doesn't count
extern uintptr_t object_table, object_count;   // 24 bytes for each object
template <class F> void EachObject(F f)        // f(object): true to stop
{
    const auto* table = *reinterpret_cast<uint8_t* const*>(object_table);
    const int count = *reinterpret_cast<const int*>(object_count);
    for (int i = 0; table && i < count; ++i) if (void* o = *reinterpret_cast<void* const*>(table + size_t(i) * 24)) if (f(o)) return;
}
}  // namespace relink

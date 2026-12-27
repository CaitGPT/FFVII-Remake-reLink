#include "native.h"
#include "../third_party/modbase/src/internal.h"
#include <windows.h>
#include <algorithm>

namespace relink {
uintptr_t object_table, object_count;
namespace {
template <class T> T& At(void* o, size_t offset) { return *reinterpret_cast<T*>(static_cast<uint8_t*>(o) + offset); }
void* (*alloc)(size_t);

bool ReadsFrame(uintptr_t f)                   // the table with the functions, not the one with what describes them: these read the script code
{
    const auto* p = reinterpret_cast<const uint8_t*>(f);
    for (int i = 0; i < 0x50; ++i) {
        if (p[i] == 0xCC && p[i + 1] == 0xCC) return false;
        if ((p[i] & 0xF8) == 0x48 && (p[i + 1] == 0x8B || p[i + 1] == 0x83 || p[i + 1] == 0x39) && (p[i + 2] & 0xC0) == 0x40 && p[i + 3] == 0x20 && (p[i + 2] & 7) != 4 && (p[i + 2] & 7) != 5) return true;
    }
    return false;
}
struct Run { Wanted* want; std::vector<std::string> names; size_t wanted = 0; bool ends = false; };

// What the game takes for a property of a function
struct Property {
    const void* const* vtable;
    uint8_t a[0x20];
    Property* next;                            // +28
    uint8_t b[8];
    uint64_t flags;                            // +38
    uint8_t c[4];
    int32_t offset;                            // +44
    size_t size;                               // ours
    bool list;
};
static_assert(offsetof(Property, next) == 0x28 && offsetof(Property, flags) == 0x38 && offsetof(Property, offset) == 0x44);
void Copy(const Property* p, void* to, const void* from)
{
    if (!p->list) { std::memcpy(to, from, p->size); return; }
    struct Header { const void* data; int count, size; } h;
    std::memcpy(&h, from, sizeof h);
    struct { void* data; int32_t num, max; } out{nullptr, h.count, h.count};
    if (h.count) { out.data = alloc(size_t(h.count) * size_t(h.size)); std::memcpy(out.data, h.data, size_t(h.count) * size_t(h.size)); }
    std::memcpy(to, &out, sizeof out);
}
}  // namespace

bool FindNatives(const std::vector<std::vector<Wanted>*>& wanted, std::string* missing)
{
    const auto no = [&](const std::string& what) { *missing += (missing->empty() ? "" : ", ") + what; };
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(rb::exe + reinterpret_cast<const IMAGE_DOS_HEADER*>(rb::exe)->e_lfanew);
    const IMAGE_SECTION_HEADER* text = IMAGE_FIRST_SECTION(nt);
    const auto* p = reinterpret_cast<const uint8_t*>(rb::exe + text->VirtualAddress);
    // A weak pointer is looked up: cmp index, [count]; jge; index * 3; mov rax, [objects]; lea r8, [rax + rcx * 8]; test. Many places do it, with the same table
    static const uint8_t middle[] = {0x48, 0x8D, 0x0C, 0x40, 0x48, 0x8B, 0x05}, after[] = {0x4C, 0x8D, 0x04, 0xC8, 0x4D, 0x85, 0xC0};
    for (size_t i = 0; i + 40 < text->Misc.VirtualSize && !object_table; ++i)
        if (p[i] == 0x3B && p[i + 1] == 0x05 && p[i + 6] == 0x7D && !memcmp(p + i + 8, middle, 7) && !memcmp(p + i + 19, after, 7)) {
            object_count = rb::Rel32(uintptr_t(p + i + 2));   // the table last: who has it has both
            object_table = rb::Rel32(uintptr_t(p + i + 15));
        }
    if (!object_table || object_count <= object_table || object_count - object_table > 0x20) no("objects");

    std::vector<Run> runs;
    for (auto* list : wanted) for (Wanted& w : *list) {
        w.code = nullptr;
        Run r{&w};
        for (const char* at = w.names; *at;) {
            const char* end = at + strcspn(at, " ");
            std::string name(at, end);
            if (name == "$") r.ends = true;
            else { if (name[0] == '*') { r.wanted = r.names.size(); name.erase(0, 1); } r.names.push_back(name); }
            at = *end ? end + 1 : end;
        }
        runs.push_back(r);
    }
    const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    const uintptr_t low = rb::exe + text->VirtualAddress + text->Misc.VirtualSize, high = rb::exe + nt->OptionalHeader.SizeOfImage - 64;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (memcmp(s[i].Name, ".rdata", 6) && memcmp(s[i].Name, ".data", 5)) continue;
        const auto* q = reinterpret_cast<const uintptr_t*>(rb::exe + s[i].VirtualAddress);
        const size_t count = s[i].Misc.VirtualSize / 8;
        const auto pair = [&](size_t k) { return k + 1 < count && q[k] >= low && q[k] < high && q[k + 1] >= rb::exe && q[k + 1] < low; };
        for (size_t k = 0; k + 1 < count; ++k) {
            if (!pair(k)) continue;
            const char first = *reinterpret_cast<const char*>(q[k]);
            for (Run& r : runs) {
                if (r.want->code || r.names[0][0] != first) continue;
                bool ok = true;
                for (size_t n = 0; ok && n < r.names.size(); ++n) ok = pair(k + 2 * n) && !strcmp(reinterpret_cast<const char*>(q[k + 2 * n]), r.names[n].c_str());
                if (!ok || !ReadsFrame(q[k + 2 * r.wanted + 1]) || (r.ends && pair(k + 2 * r.names.size()))) continue;
                r.want->code = reinterpret_cast<Native>(q[k + 2 * r.wanted + 1]);
            }
        }
    }
    for (const Run& r : runs) if (!r.want->code) no(r.names[r.wanted]);
    return missing->empty();
}

void SetNativeMemory(void* (*f)(size_t)) { alloc = f; }
Args& Args::Put(const void* value, size_t size, size_t align, bool list)
{
    const size_t at = (memory.size() + align - 1) / align * align;
    memory.resize(at + size);
    std::memcpy(memory.data() + at, value, size);
    places.push_back(at); sizes.push_back(size); lists.push_back(list);
    return *this;
}
uint64_t Args::Call(Native code, void* self)
{
    static const auto vtable = [] { std::vector<const void*> v(0x80); std::fill(v.begin(), v.end(), reinterpret_cast<const void*>(&Copy)); return v; }();
    std::vector<Property> all(places.size() + 2);              // two more, in case a function has an argument we don't know of: they read as 0
    const size_t end = memory.size();
    memory.resize(end + 64);
    for (size_t i = 0; i < all.size(); ++i) {
        const bool known = i < places.size();
        all[i].vtable = vtable.data();
        all[i].next = i + 1 < all.size() ? &all[i + 1] : &all[i];
        all[i].offset = int32_t(known ? places[i] : (end + 15) / 16 * 16);
        all[i].size = known ? sizes[i] : 8;
        all[i].list = known && lists[i];
    }
    alignas(16) uint8_t frame[0x200]{}, result[64]{};
    At<void*>(frame, 0x18) = self;                             // no script code at +20: then the arguments come from here
    At<void*>(frame, 0x28) = memory.data();
    At<void*>(frame, 0x80) = all.data();
    code(self, frame, result);
    return At<uint64_t>(result, 0);
}
bool ArgsFit(Native code)
{
    const auto* p = reinterpret_cast<const uint8_t*>(code);
    const auto has = [&](std::initializer_list<uint8_t> bytes) { return std::search(p, p + 0x180, bytes.begin(), bytes.end()) != p + 0x180; };
    const auto any = [&](uint8_t a, uint8_t b) {               // mov r, [frame + 80h], whichever register holds the frame
        for (int i = 0; i < 0x180; ++i) if (p[i] == a && p[i + 1] == b && (p[i + 2] & 0xF8) == 0x88 && p[i + 3] == 0x80 && !p[i + 4]) return true;
        return false;
    };
    return any(0x48, 0x8B) && has({0x48, 0x8B, 0x41, 0x28}) && has({0x8B, 0x41, 0x38}) && has({0x4C, 0x63, 0x41, 0x44}) && has({0xFF, 0x90, 0xB8, 0x02, 0x00, 0x00});
}

uint64_t MakeName(Native string_to_name, const char* text)
{
    std::vector<uint8_t> script{0x1F};                         // a text as script code has it
    script.insert(script.end(), text, text + strlen(text) + 1);
    script.insert(script.end(), 16, uint8_t(0x16));            // the end of the arguments
    alignas(16) uint8_t frame[0x200]{}, result[64]{};
    At<const uint8_t*>(frame, 0x20) = script.data();
    string_to_name(nullptr, frame, result);
    return At<uint64_t>(result, 0);
}
Native FunctionOf(void* its_class, uint64_t name)
{
    Native found = nullptr;
    EachObject([&](void* o) {
        if (At<uint64_t>(o, 0x18) != name || At<void*>(o, 0x20) != its_class) return false;
        const uintptr_t f = At<uintptr_t>(o, 0xB8);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(rb::exe + reinterpret_cast<const IMAGE_DOS_HEADER*>(rb::exe)->e_lfanew);
        const IMAGE_SECTION_HEADER* text = IMAGE_FIRST_SECTION(nt);
        const uintptr_t start = rb::exe + text->VirtualAddress;
        if (f >= start && f + 0x100 < start + text->Misc.VirtualSize && ReadsFrame(f)) found = reinterpret_cast<Native>(f);
        return true;
    });
    return found;
}
Object NewestObject(uint64_t class_name)
{
    Object f;
    EachObject([&](void* o) {
        void* c = At<uint32_t>(o, 8) & 0x10 ? nullptr : At<void*>(o, 0x10);
        if (c && At<uint64_t>(c, 0x18) == class_name && At<int>(o, 0x1C) > f.number) f = {o, At<int>(o, 0x1C)};
        return false;
    });
    return f;
}
}  // namespace relink

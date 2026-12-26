#include "sites.h"
#include "../third_party/modbase/src/internal.h"
#include <iterator>

namespace relink {
namespace {
// Offsets in the menu object stay in the patterns on purpose: when a build has other ones, nothing matches and the mod stays off.
rb::Site found[] = {
    {"opening",   "8B 96 70 04 00 00 48 8B 8E 68 03 00 00 E8 ?? ?? ?? ?? 48 8B 8E 68 03 00 00 E8 ?? ?? ?? ??"},
    {"tick",      "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 50 0F 29 74 24 40 48 8B F9 0F 29 7C 24 30 0F 28 FA E8 ?? ?? ?? ??"},
    {"key",       "40 55 53 56 57 41 56 41 57 48 8D AC 24 ?? ?? ?? ?? 48 81 EC ?? ?? ?? ?? 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 85 ?? ?? ?? ?? 49 8D 71 20 48 89 54 24 60 4C 8B FA 48 8B F9"},
    {"category",  "44 88 44 24 18 55 53 57 41 55 48 8D 6C 24 ?? 48 81 EC ?? 00 00 00 48 63 FA 4C 8B E9 48 85 C9 74 2E 48 8B 15"},
    {"option",    "40 55 57 48 8D 6C 24 ?? 48 81 EC ?? 01 00 00 48 63 81 A8 03 00 00 48 8B F9 4C 63 CA 85 C0 78 0C 3B 81 70 04 00 00 7D 04"},
    {"apply",     "40 55 53 41 57 48 8B EC 48 83 EC 70 48 8B D9 44 8B FA 48 63 89 A8 03 00 00"},
    {"get",       "48 89 5C 24 18 48 89 74 24 20 55 57 41 56 48 8D AC 24 ?? ?? ?? ?? 48 81 EC ?? ?? ?? ?? 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 85 ?? ?? ?? ?? 4D 63 F0 0F B6 F2 48 8B F9 E8"},
    {"set",       "41 0F B6 56 01 45 8B C7 48 8B CB E8 ?? ?? ?? ?? 48 8D 8B 38 05 00 00"},
    {"reset",     "48 63 81 A8 03 00 00 4C 8B ?? 48 89 4D ?? 85 C0"},
    {"back",      "48 8B 8F 98 01 00 00 48 8D 15 ?? ?? ?? ?? E8 ?? ?? ?? ?? 33 F6 48 8B D8 48 85 C0 74 0C 48 8B C8 E8 ?? ?? ?? ?? 84 C0 75 03 48 8B DE 48 8D 54 24 40 48 89 74 24 40 48 8B CB 48 89 74 24 48 E8 ?? ?? ?? ?? 44 8B 87 A8 03 00 00 45 33 C9 48 8B 8F 68 03 00 00 33 D2 48 89 74 24 28 40 88 74 24 20 E8 ?? ?? ?? ??"},
    {"localise",  "40 55 53 56 57 41 54 48 8D 6C 24 C9 48 81 EC D0 00 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 45 17 49 63 78 08 45 33 E4"},
};
enum { Opening, Tick, Key, Category, Option, Apply, Get, SetCall, ResetInside, Back, Localise };

// The start of the function that holds this address, from the EXE's own table of functions
uintptr_t FunctionStart(uintptr_t at)
{
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(rb::exe);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(rb::exe + dos->e_lfanew);
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    const auto* table = reinterpret_cast<const RUNTIME_FUNCTION*>(rb::exe + dir.VirtualAddress);
    size_t low = 0, high = dir.Size / sizeof(RUNTIME_FUNCTION);
    const uint32_t rva = uint32_t(at - rb::exe);
    while (low < high) { const size_t mid = (low + high) / 2; if (table[mid].BeginAddress <= rva) low = mid + 1; else high = mid; }
    if (!low || table[low - 1].EndAddress <= rva) return 0;
    RUNTIME_FUNCTION f = table[low - 1];
    for (int i = 0; i < 32; ++i) {
        uint8_t head[4];
        if (!rb::Read(reinterpret_cast<const void*>(rb::exe + f.UnwindInfoAddress), head, 4)) return 0;
        if (!(head[0] >> 3 & UNW_FLAG_CHAININFO)) return rb::exe + f.BeginAddress;
        if (!rb::Read(reinterpret_cast<const void*>(rb::exe + f.UnwindInfoAddress + 4 + 2 * ((head[2] + 1) & ~1)), &f, sizeof(f))) return 0;
    }
    return 0;
}
uintptr_t FirstIn(uintptr_t from, size_t size, const uint8_t* bytes, const char* mask)   // mask: x or ?
{
    std::string code(size, 0);
    if (!rb::FileBytes(from, code.data(), size)) return 0;
    const size_t n = strlen(mask);
    for (size_t i = 0; i + n <= size; ++i) {
        size_t k = 0;
        while (k < n && (mask[k] == '?' || uint8_t(code[i + k]) == bytes[k])) ++k;
        if (k == n) return from + i;
    }
    return 0;
}
}  // namespace

bool FindSites(Sites* s, std::string* missing)
{
    if (!rb::FindCode(found)) {
        for (const auto& f : found) if (!f.at) *missing += (missing->empty() ? "" : ", ") + std::string(f.name);
        return false;
    }
    const auto at = [](int i) { return found[i].at; };
    s->construct = FunctionStart(at(Opening));
    s->set_count = rb::Rel32(at(Opening) + 14);
    s->refresh = rb::Rel32(at(Opening) + 26);
    s->tick = at(Tick); s->key_down = at(Key); s->category = at(Category); s->option = at(Option); s->apply = at(Apply); s->get = at(Get);
    s->set = rb::Rel32(at(SetCall) + 12);
    s->reset = FunctionStart(at(ResetInside));
    s->title_name = rb::Rel32(at(Back) + 10);
    s->find_widget = rb::Rel32(at(Back) + 15);
    s->set_text = rb::Rel32(at(Back) + 63);
    s->select = rb::Rel32(at(Back) + 97);
    s->localise = at(Localise);
    // mov rax, [cancel key]; cmp [rsp+40], rax; jne
    static const uint8_t cancel[] = {0x48, 0x8B, 0x05, 0, 0, 0, 0, 0x48, 0x39, 0x44, 0x24, 0x40, 0x75};
    if (const uintptr_t c = FirstIn(s->key_down, 0x100, cancel, "xxx????xxxxxx")) s->cancel_key = rb::Rel32(c + 3);
    // cmp al, 4 (a pop-up is open); jne; mov rcx, [menu+198]; lea rdx, [its name]; call
    static const uint8_t popup[] = {0x3C, 0x04, 0x0F, 0x85, 0, 0, 0, 0, 0x48, 0x8B, 0, 0x98, 0x01, 0x00, 0x00, 0x48, 0x8D, 0x15, 0, 0, 0, 0, 0xE8};
    if (const uintptr_t c = FirstIn(s->key_down, 0x1400, popup, "xxxx????xx?xxxxxxx????x")) s->popup_name = rb::Rel32(c + 18);
    // movss [widget+94], xmm; call
    static const uint8_t place[] = {0xF3, 0x0F, 0x11, 0, 0x94, 0x00, 0x00, 0x00, 0xE8};
    if (const uintptr_t c = FirstIn(s->option, 0xD00, place, "xxx?xxxxx")) s->place = rb::Rel32(c + 9);
    // mov rcx, [rbp-69]; test rcx, rcx; je; call free; mov rax, rbx; mov rcx, [rbp+17]
    static const uint8_t release[] = {0x48, 0x8B, 0x4D, 0x97, 0x48, 0x85, 0xC9, 0x74, 0x05, 0xE8, 0, 0, 0, 0, 0x48, 0x8B, 0xC3, 0x48, 0x8B, 0x4D, 0x17};
    if (const uintptr_t c = FirstIn(s->localise, 0x340, release, "xxxxxxxxxx????xxxxxxx")) s->free = rb::Rel32(c + 10);
    // free itself: mov rcx, [allocator]; test rcx, rcx; jne
    static const uint8_t allocator[] = {0x48, 0x8B, 0x0D, 0, 0, 0, 0, 0x48, 0x85, 0xC9, 0x75};
    if (s->free) if (const uintptr_t c = FirstIn(s->free, 0x40, allocator, "xxx????xxxx")) s->allocator = rb::Rel32(c + 3);
    const std::pair<const char*, uintptr_t> derived[] = {{"construct", s->construct}, {"reset function", s->reset}, {"pop-up", s->popup_name}, {"pop-up's place", s->place}, {"cancel key", s->cancel_key}, {"free", s->free}, {"allocator", s->allocator}};
    for (const auto& d : derived) if (!d.second) *missing += (missing->empty() ? "" : ", ") + std::string(d.first);
    return missing->empty();
}

// The engine makes each key's name once at start, from a text: lea rcx, [text]; mov [rsp+38], length; ... mov [name], rax
bool FindKeyNames(Sites* s)
{
    const std::pair<const char*, uintptr_t*> wanted[] = {{"G", &s->key_g}, {"R", &s->key_r}, {"BackSpace", &s->key_back}, {"Gamepad_FaceButton_Left", &s->pad_left},
        {"Gamepad_FaceButton_Top", &s->pad_top}, {"Gamepad_FaceButton_Bottom", &s->pad_accept}};
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(rb::exe + reinterpret_cast<const IMAGE_DOS_HEADER*>(rb::exe)->e_lfanew);
    const IMAGE_SECTION_HEADER* code = IMAGE_FIRST_SECTION(nt);
    const uint8_t* p = reinterpret_cast<const uint8_t*>(rb::exe + code->VirtualAddress);
    const uint8_t* end = p + code->Misc.VirtualSize - 0x120;
    const uintptr_t low = rb::exe, high = rb::exe + nt->OptionalHeader.SizeOfImage;
    static const uint8_t rest[] = {0x48, 0x89, 0x4C, 0x24, 0x30, 0x48, 0x8D, 0x54, 0x24, 0x28};
    size_t left = std::size(wanted);
    for (p += 7; left && p < end; ++p) {
        p = static_cast<const uint8_t*>(memchr(p, 0xC7, size_t(end - p)));
        if (!p) break;
        if (p[1] != 0x44 || p[2] != 0x24 || p[3] != 0x38 || p[5] || p[6] || p[7] || memcmp(p + 8, rest, sizeof(rest)) || p[-7] != 0x48 || p[-6] != 0x8D || p[-5] != 0x0D) continue;
        const uintptr_t text = rb::Rel32(reinterpret_cast<uintptr_t>(p) - 4);
        if (text < low || text + 32 > high) continue;
        for (const auto& [name, out] : wanted) {
            if (*out || p[4] != strlen(name) || strcmp(reinterpret_cast<const char*>(text), name)) continue;
            for (const uint8_t* q = p; q < p + 0x60; ++q) if (q[0] == 0x48 && q[1] == 0x89 && q[2] == 0x05) {
                const uintptr_t at = rb::Rel32(reinterpret_cast<uintptr_t>(q) + 3);
                if (at >= low && at + 8 <= high) { *out = at; --left; }
                break;
            }
        }
    }
    return !left;
}
}  // namespace relink

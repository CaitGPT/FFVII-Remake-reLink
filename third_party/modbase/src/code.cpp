// The game's code: patterns in the EXE file on disk, hooks that share a function with other mods, memory near the EXE.
#include "internal.h"
#include "x64.h"
#include <algorithm>
#include <memory>
#include <mutex>

namespace rb {
namespace {
// The EXE file, mapped as it is on disk. Its pages are shared with everyone else who reads it, so keeping it costs next to nothing.
struct File {
    const uint8_t* data = nullptr;
    size_t size = 0;
    const IMAGE_SECTION_HEADER* sections = nullptr;
    int count = 0;
    const uint8_t* At(uint32_t rva, size_t n) const
    {
        for (int i = 0; i < count; ++i) {
            const auto& s = sections[i];
            if (rva >= s.VirtualAddress && rva + n <= s.VirtualAddress + std::min(s.SizeOfRawData, s.Misc.VirtualSize) &&
                size_t(s.PointerToRawData) + (rva - s.VirtualAddress) + n <= size)
                return data + s.PointerToRawData + (rva - s.VirtualAddress);
        }
        return nullptr;
    }
};
const File& Exe()
{
    static const File file = [] {
        File f;
        wchar_t path[2048];
        const DWORD n = GetModuleFileNameW(reinterpret_cast<HMODULE>(exe), path, 2048);
        if (!n || n >= 2048) return f;
        HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return f;
        LARGE_INTEGER size{};
        GetFileSizeEx(h, &size);
        HANDLE map = CreateFileMappingW(h, nullptr, PAGE_READONLY, 0, 0, nullptr);
        const auto* data = map ? static_cast<const uint8_t*>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0)) : nullptr;
        if (map) CloseHandle(map);
        CloseHandle(h);
        if (!data) return f;
        // the file must be the EXE that is running
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(data + reinterpret_cast<const IMAGE_DOS_HEADER*>(data)->e_lfanew);
        const auto* live = reinterpret_cast<const IMAGE_NT_HEADERS64*>(exe + reinterpret_cast<const IMAGE_DOS_HEADER*>(exe)->e_lfanew);
        if (nt->FileHeader.TimeDateStamp != live->FileHeader.TimeDateStamp || nt->OptionalHeader.SizeOfImage != live->OptionalHeader.SizeOfImage) return f;
        f = {data, size_t(size.QuadPart), IMAGE_FIRST_SECTION(nt), nt->FileHeader.NumberOfSections};
        return f;
    }();
    return file;
}

struct CodeLock : ProcessLock { CodeLock() : ProcessLock(L"Code") {} };

struct Pattern {
    std::vector<uint8_t> bytes, known;
    size_t anchor = 0;                          // where its two rarest known bytes in a row are
    bool ok = false;
};
int Commonness(uint8_t b)   // in x64 code, roughly
{
    switch (b) {
    case 0x00: return 100; case 0x48: return 90; case 0xFF: case 0x8B: return 60; case 0x24: case 0xCC: case 0x89: return 45;
    case 0x0F: case 0x4C: case 0x8D: case 0xE8: case 0x44: case 0x01: return 40; case 0x20: case 0x41: case 0x05: case 0x08: case 0x10: return 25;
    case 0x40: case 0x83: case 0x85: case 0x49: case 0x5C: case 0x74: case 0xC0: case 0x28: case 0x30: case 0xC3: return 20;
    default: return 8;
    }
}
Pattern Parse(const char* text)
{
    Pattern p;
    for (const char* s = text; *s;) {
        if (*s == ' ') { ++s; continue; }
        if (*s == '?') { p.bytes.push_back(0); p.known.push_back(0); while (*s == '?') ++s; continue; }
        char* end;
        const unsigned long v = strtoul(s, &end, 16);
        if (end == s || end - s > 2) return p;
        p.bytes.push_back(uint8_t(v));
        p.known.push_back(1);
        s = end;
    }
    int best = 1 << 30;
    for (size_t i = 0; i + 1 < p.bytes.size(); ++i) {
        if (!p.known[i] || !p.known[i + 1]) continue;
        const int score = Commonness(p.bytes[i]) * Commonness(p.bytes[i + 1]);
        if (score < best) { best = score; p.anchor = i; p.ok = true; }
    }
    return p;
}

// ---- Memory near the EXE ----
std::mutex near_lock;
uint8_t* near_page = nullptr;
size_t near_used = 0;
constexpr size_t kNearPage = 0x10000;
uint8_t* NewNearPage()
{
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(exe + reinterpret_cast<const IMAGE_DOS_HEADER*>(exe)->e_lfanew);
    const uintptr_t low = exe, high = exe + nt->OptionalHeader.SizeOfImage;
    // both ends of the EXE must be reachable from anywhere in the page
    for (uintptr_t at = low - kNearPage; at > kNearPage && high - at < 0x70000000; at -= kNearPage)
        if (void* p = VirtualAlloc(reinterpret_cast<void*>(at), kNearPage, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)) return static_cast<uint8_t*>(p);
    for (uintptr_t at = (high + kNearPage - 1) & ~(kNearPage - 1); at + kNearPage - low < 0x70000000; at += kNearPage)
        if (void* p = VirtualAlloc(reinterpret_cast<void*>(at), kNearPage, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)) return static_cast<uint8_t*>(p);
    return nullptr;
}

void AbsoluteJump(uint8_t* at, uintptr_t to)
{
    const uint8_t jump[6] = {0xFF, 0x25, 0, 0, 0, 0};   // jmp [rip+0]
    memcpy(at, jump, 6);
    memcpy(at + 6, &to, 8);
}
bool Reach(int64_t distance) { return distance >= INT32_MIN && distance <= INT32_MAX; }

// Where the jump at a function's start goes, or 0 when it doesn't start with one that has room for ours
uintptr_t JumpTarget(uintptr_t at)
{
    uint8_t b[16];
    if (!Read(reinterpret_cast<void*>(at), b, sizeof(b))) return 0;
    uintptr_t to = 0;
    if (b[0] == 0xE9) return Rel32(at + 1);
    if (b[0] == 0xFF && b[1] == 0x25) { Read(reinterpret_cast<void*>(Rel32(at + 2)), &to); return to; }                       // jmp [rip+x]
    if (b[0] == 0x48 && b[1] == 0xFF && b[2] == 0x25) { Read(reinterpret_cast<void*>(Rel32(at + 3)), &to); return to; }
    if ((b[0] == 0x48 || b[0] == 0x49) && b[1] >= 0xB8 && b[1] <= 0xBF) {                                                    // mov reg, imm64; jmp reg
        const int reg = b[1] - 0xB8;
        const bool jump = b[0] == 0x48 ? b[10] == 0xFF && b[11] == 0xE0 + reg : b[10] == 0x41 && b[11] == 0xFF && b[12] == 0xE0 + reg;
        if (jump) memcpy(&to, b + 2, 8);
    }
    return to;
}

// Copies the function's first whole instructions (5 bytes or more) to `out` so that they work there. The bytes taken, or 0.
size_t Relocate(uintptr_t from, uint8_t* out, size_t* written)
{
    size_t taken = 0, put = 0;
    uint8_t code[32];
    if (!Read(reinterpret_cast<void*>(from), code, sizeof(code))) return 0;
    while (taken < 5) {
        Insn i;
        if (!Decode(code + taken, sizeof(code) - taken, &i)) return 0;
        const uintptr_t here = from + taken;
        const bool branch8 = i.map == 0 && !i.vex && ((i.op >= 0x70 && i.op <= 0x7F) || (i.op >= 0xE0 && i.op <= 0xE3) || i.op == 0xEB);
        const bool branch32 = !i.vex && ((i.map == 0 && (i.op == 0xE8 || i.op == 0xE9)) || (i.map == 1 && i.op >= 0x80 && i.op <= 0x8F));
        const bool leaves = !i.vex && i.map == 0 && (i.op == 0xC3 || i.op == 0xC2 || i.op == 0xCC);
        if (branch8 || leaves) return 0;        // a jump back into what we move, or a function that ends here
        memcpy(out + put, code + taken, i.len);
        int64_t distance = 0;
        size_t field = 0;
        if (i.rip) { distance = int64_t(RipTarget(here, i)) - int64_t(uintptr_t(out + put) + i.len); field = i.disp_at; }
        if (branch32) {
            const uint64_t to = BranchTarget(here, i);
            if (to > from && to < from + 16) return 0;
            distance = int64_t(to) - int64_t(uintptr_t(out + put) + i.len);
            field = size_t(i.len) - 4;
        }
        if (field) {
            if (!Reach(distance)) return 0;
            const int32_t d = int32_t(distance);
            memcpy(out + put + field, &d, 4);
        }
        taken += i.len;
        put += i.len;
        if (i.map == 0 && i.op == 0xE9 && taken < 5) return 0;
    }
    *written = put;
    return taken;
}

bool Commit8(uintptr_t at, const uint8_t* bytes)   // in one store, so no thread sees half of it
{
    DWORD old;
    if (!VirtualProtect(reinterpret_cast<void*>(at), 8, PAGE_EXECUTE_READWRITE, &old)) return false;
    LONG64 value;
    memcpy(&value, bytes, 8);
    InterlockedExchange64(reinterpret_cast<volatile LONG64*>(at), value);
    VirtualProtect(reinterpret_cast<void*>(at), 8, old, &old);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), 8);
    return true;
}
}  // namespace

bool Read(const void* from, void* out, size_t size)
{
    __try { memcpy(out, from, size); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool FindCode(Site* sites, size_t count)
{
    const File& f = Exe();
    if (!f.data) { Log("the EXE file can't be read"); return false; }
    std::vector<Pattern> patterns;
    std::vector<std::vector<uint32_t>> by_pair(65536);
    std::vector<uint8_t> wanted(65536);
    for (size_t i = 0; i < count; ++i) {
        sites[i].at = 0;
        sites[i].matches = 0;
        patterns.push_back(Parse(sites[i].pattern));
        const Pattern& p = patterns.back();
        if (!p.ok) { Log("%s: not a usable pattern", sites[i].name); continue; }
        const uint16_t pair = uint16_t(p.bytes[p.anchor] | p.bytes[p.anchor + 1] << 8);
        wanted[pair] = 1;
        by_pair[pair].push_back(uint32_t(i));
    }
    for (int s = 0; s < f.count; ++s) {
        if (memcmp(f.sections[s].Name, ".text", 6) != 0) continue;
        const uint32_t rva = f.sections[s].VirtualAddress;
        const size_t size = std::min(f.sections[s].SizeOfRawData, f.sections[s].Misc.VirtualSize);
        const uint8_t* text = f.At(rva, size);
        if (!text) return false;
        for (size_t at = 0; at + 1 < size; ++at) {
            uint16_t pair;
            memcpy(&pair, text + at, 2);
            if (!wanted[pair]) continue;
            for (const uint32_t i : by_pair[pair]) {
                const Pattern& p = patterns[i];
                if (sites[i].matches > 1 || at < p.anchor || at - p.anchor + p.bytes.size() > size) continue;
                const uint8_t* start = text + at - p.anchor;
                size_t k = 0;
                while (k < p.bytes.size() && (!p.known[k] || start[k] == p.bytes[k])) ++k;
                if (k != p.bytes.size()) continue;
                sites[i].at = ++sites[i].matches == 1 ? exe + rva + size_t(start - text) : 0;
            }
        }
    }
    bool all = true;
    for (size_t i = 0; i < count; ++i)
        if (sites[i].matches != 1) { Log("%s: %s in this build of the game", sites[i].name, sites[i].matches ? "more than one match" : "not found"); all = false; }
    return all;
}

bool FileBytes(uintptr_t at, void* out, size_t size)
{
    const uint8_t* p = at > exe ? Exe().At(uint32_t(at - exe), size) : nullptr;
    if (p) memcpy(out, p, size);
    return p != nullptr;
}
bool Untouched(uintptr_t at, size_t size)
{
    std::vector<uint8_t> file(size), memory(size);
    return FileBytes(at, file.data(), size) && Read(reinterpret_cast<void*>(at), memory.data(), size) && file == memory;
}
bool WriteCode(uintptr_t at, const void* bytes, size_t size)
{
    CodeLock guard;
    if (!Untouched(at, size)) { Log("another mod has changed the code at +0x%llX; left alone", uint64_t(at - exe)); return false; }
    DWORD old;
    if (!VirtualProtect(reinterpret_cast<void*>(at), size, PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy(reinterpret_cast<void*>(at), bytes, size);
    VirtualProtect(reinterpret_cast<void*>(at), size, old, &old);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), size);
    return true;
}

uint8_t* NearMemory(size_t size)
{
    std::lock_guard guard(near_lock);
    size = (size + 15) & ~size_t(15);
    if (size > kNearPage) return nullptr;
    if (!near_page || near_used + size > kNearPage) {
        near_page = NewNearPage();
        near_used = 0;
        if (!near_page) return nullptr;
    }
    uint8_t* p = near_page + near_used;
    near_used += size;
    return p;
}

bool Movable(uintptr_t function)
{
    static uint8_t* scratch = NearMemory(64);
    size_t written;
    return scratch && Relocate(function, scratch, &written) && written <= 50;
}
bool Hook(const char* name, uintptr_t function, const void* mine, void** original)
{
    CodeLock guard;                             // our mods share functions with each other too: one at a time
    uint8_t* code = NearMemory(96);             // 0: the way to the original; 64: the way to `mine`
    if (!code) { Log("%s: no memory near the game", name); return false; }
    uintptr_t before = 0;                       // another mod's function, when it was there first
    if (!Untouched(function, 16)) {
        before = JumpTarget(function);
        if (!before) { Log("%s: another mod has changed it in a way we can't share; left alone", name); return false; }
        AbsoluteJump(code, before);
    } else {
        size_t written = 0;
        const size_t taken = Relocate(function, code, &written);
        if (!taken || written + 14 > 64) { Log("%s: its first instructions can't be moved", name); return false; }
        AbsoluteJump(code + written, function + taken);
    }
    AbsoluteJump(code + 64, reinterpret_cast<uintptr_t>(mine));
    const int64_t distance = int64_t(reinterpret_cast<uintptr_t>(code + 64)) - int64_t(function + 5);
    if (!Reach(distance)) { Log("%s: out of reach", name); return false; }
    FlushInstructionCache(GetCurrentProcess(), code, 96);
    InterlockedExchangePointer(original, code);   // before the jump: the hook may be called at once
    uint8_t bytes[8];
    memcpy(bytes, reinterpret_cast<const void*>(function), 8);
    bytes[0] = 0xE9;
    const int32_t rel = int32_t(distance);
    memcpy(bytes + 1, &rel, 4);
    if (!Commit8(function, bytes)) { Log("%s: can't be written", name); return false; }
    if (before) Log("%s: shared with another mod's hook", name);
    return true;
}

bool SwapPointer(const char* name, void** slot, const void* mine, void** original)
{
    CodeLock guard;
    void* now = nullptr;
    DWORD old;
    if (!Read(slot, &now) || !now || !VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) { Log("%s: can't be written", name); return false; }
    do {                                        // someone else's mod may do this at the same moment
        now = *slot;
        InterlockedExchangePointer(original, now);
    } while (InterlockedCompareExchangePointer(slot, const_cast<void*>(mine), now) != now);
    VirtualProtect(slot, sizeof(void*), old, &old);
    return true;
}
}  // namespace rb

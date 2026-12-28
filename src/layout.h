// The menu's data as it lies in the game's memory (UE 4.18, checked in the EXE: docs/HOW-IT-WORKS.md)
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace relink {
template <class T> struct Array { T* data; int32_t num, max; };
using String = Array<wchar_t>;                 // num counts the closing 0

struct OptionInfo {                            // one row of a page
    uint8_t kind;                              // 0: a list of values, 1: a gauge
    uint8_t option;                            // which of the game's settings; ours is kOurOption
    uint8_t pad[6];
    String text, help;
    Array<String> values, value_helps;
    Array<uint8_t> open_flags;
    int32_t low, high;
    uint64_t open_flag;
};
static_assert(sizeof(OptionInfo) == 0x68);
struct PageData { String help; Array<OptionInfo> infos; };
static_assert(sizeof(PageData) == 0x20);
struct Element { uint8_t key; uint8_t pad[7]; PageData page; int32_t next, bucket; };   // a used one
static_assert(sizeof(Element) == 0x30);
struct PageMap {                               // TMap<uint8, page>
    Element* data; int32_t num, max;
    uint32_t bits[4]; uint32_t* more_bits; int32_t bit_count, bit_max;
    int32_t first_free, free_count;
    int32_t bucket; int32_t pad; int32_t* buckets; int32_t bucket_count; int32_t pad2;
};
static_assert(sizeof(PageMap) == 0x50);

struct Memory { void* (*alloc)(size_t); void (*free)(void*); };

inline String MakeString(const Memory& m, const std::wstring& s)
{
    if (s.empty()) return {};
    String out{static_cast<wchar_t*>(m.alloc((s.size() + 1) * 2)), int32_t(s.size() + 1), int32_t(s.size() + 1)};
    std::memcpy(out.data, s.c_str(), (s.size() + 1) * 2);
    return out;
}
inline void Drop(const Memory& m, String& s) { if (s.data) m.free(s.data); s = {}; }
inline Array<String> MakeStrings(const Memory& m, const std::vector<std::wstring>& all)
{
    if (all.empty()) return {};
    Array<String> out{static_cast<String*>(m.alloc(all.size() * sizeof(String))), int32_t(all.size()), int32_t(all.size())};
    for (size_t i = 0; i < all.size(); ++i) out.data[i] = MakeString(m, all[i]);
    return out;
}
inline void Drop(const Memory& m, Array<String>& a)
{
    for (int32_t i = 0; i < a.num; ++i) Drop(m, a.data[i]);
    if (a.data) m.free(a.data);
    a = {};
}
template <class T> void Append(const Memory& m, Array<T>& a, const std::vector<T>& more)   // the items are moved in as they are
{
    if (more.empty()) return;
    const int32_t num = a.num + int32_t(more.size());
    T* data = static_cast<T*>(m.alloc(size_t(num) * sizeof(T)));
    if (a.num) std::memcpy(static_cast<void*>(data), a.data, size_t(a.num) * sizeof(T));
    std::memcpy(static_cast<void*>(data + a.num), more.data(), more.size() * sizeof(T));
    if (a.data) m.free(a.data);
    a = {data, num, num};
}

inline bool Used(const PageMap& map, int32_t i)
{
    const uint32_t* bits = map.more_bits ? map.more_bits : map.bits;
    return i < map.bit_count && (bits[i / 32] >> (i % 32) & 1);
}
inline Element* FindPage(PageMap& map, uint8_t key)
{
    for (int32_t i = 0; i < map.num; ++i) if (Used(map, i) && map.data[i].key == key) return &map.data[i];
    return nullptr;
}
// Has the game filled its screen? How many categories there are depends on the game's version: 8 now, 7 in Steam versions before the last ones.
// Each row on the left must have its label and its page. A few of each are asked for, so that a screen with nothing in it is left alone.
inline bool Filled(const Array<uint8_t>& ids, const Array<String>& labels, PageMap& pages)
{
    if (!ids.data || ids.num < 3 || !labels.data || labels.num < 4 || !pages.data) return false;
    for (int32_t i = 0; i < ids.num; ++i) if (ids.data[i] >= labels.num || !FindPage(pages, ids.data[i])) return false;
    return true;
}
// Builds the map again with the new pages behind the old ones: everything in one row, no gaps. 128 pages at most.
inline bool AddPages(const Memory& m, PageMap& map, const std::vector<std::pair<uint8_t, PageData>>& more)
{
    std::vector<Element> all;
    for (int32_t i = 0; i < map.num; ++i) if (Used(map, i)) all.push_back(map.data[i]);
    for (const auto& p : more) { Element e{}; e.key = p.first; e.page = p.second; all.push_back(e); }
    if (all.size() > 128) return false;
    int32_t buckets = 1;
    while (buckets < int32_t(all.size() / 2 + 8)) buckets *= 2;
    int32_t* hash = static_cast<int32_t*>(m.alloc(size_t(buckets) * 4));
    std::memset(hash, 0xFF, size_t(buckets) * 4);
    Element* data = static_cast<Element*>(m.alloc(all.size() * sizeof(Element)));
    PageMap out{};
    for (size_t i = 0; i < all.size(); ++i) {
        all[i].bucket = all[i].key & (buckets - 1);
        all[i].next = hash[all[i].bucket];
        hash[all[i].bucket] = int32_t(i);
        out.bits[i / 32] |= 1u << (i % 32);
    }
    std::memcpy(static_cast<void*>(data), all.data(), all.size() * sizeof(Element));
    out.data = data; out.num = out.max = int32_t(all.size());
    out.bit_count = out.num; out.bit_max = 128;
    out.first_free = -1;                       // with no free places nobody reads it
    out.bucket = -1; out.buckets = hash; out.bucket_count = buckets;
    if (map.data) m.free(map.data);
    if (map.more_bits) m.free(map.more_bits);
    if (map.buckets) m.free(map.buckets);
    map = out;
    return true;
}
}  // namespace relink

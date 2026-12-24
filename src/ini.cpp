// Reads and writes one key of an INI file and leaves everything else in it alone.
// Based on reLink's Ini.cpp by SkylerWallace (MIT, third_party/relink/LICENSE).
#include "settings.h"
#include <cwchar>
#include <stdexcept>

namespace relink {
namespace {
std::wstring Trim(const std::wstring& value)
{
    const auto start = value.find_first_not_of(L" \t");
    if (start == std::wstring::npos) return {};
    return value.substr(start, value.find_last_not_of(L" \t") - start + 1);
}
}  // namespace

Ini::Place Ini::Find(const std::wstring& section, const std::wstring& key) const
{
    Place result;
    bool active = false;
    for (size_t pos = 0; pos < text.size();) {
        const size_t start = pos;
        auto end = text.find(L'\n', pos);
        pos = end == std::wstring::npos ? text.size() : end + 1;
        if (end == std::wstring::npos) end = pos;
        if (end > start && text[end - 1] == L'\r') --end;
        const auto line = text.substr(start, end - start);
        const auto clean = Trim(line);
        if (clean.empty() || clean[0] == L';' || clean[0] == L'#') continue;
        if (clean[0] == L'[') {
            const auto close = clean.find(L']');
            if (close == std::wstring::npos) throw std::runtime_error("a [section] line has no ]");
            active = !_wcsicmp(Trim(clean.substr(1, close - 1)).c_str(), section.c_str());
            if (active) {
                if (result.section) throw std::runtime_error("[" + Utf8(section) + "] is there twice");
                result = {pos, 0, true, false};
            }
            continue;
        }
        if (!active) continue;
        const auto eq = line.find(L'=');
        if (eq == std::wstring::npos || _wcsicmp(Trim(line.substr(0, eq)).c_str(), key.c_str())) continue;
        if (result.found) throw std::runtime_error(Utf8(key) + " is there twice");
        const auto value = line.find_first_not_of(L" \t", eq + 1);
        if (value == std::wstring::npos) { result = {start + eq + 1, 0, true, true}; continue; }
        const auto comment = line.find_first_of(L";#", value);
        result = {start + value, Trim(line.substr(value, comment == std::wstring::npos ? comment : comment - value)).size(), true, true};
    }
    return result;
}

bool Ini::Get(const std::wstring& section, const std::wstring& key, std::wstring* value) const
{
    const auto at = Find(section, key);
    if (at.found) *value = text.substr(at.start, at.length);
    return at.found;
}

void Ini::Set(const std::wstring& section, const std::wstring& key, const std::wstring& value)
{
    const auto at = Find(section, key);
    if (at.found) { text.replace(at.start, at.length, value); return; }
    const std::wstring newline = text.find(L'\n') != std::wstring::npos && text.find(L"\r\n") == std::wstring::npos ? L"\n" : L"\r\n";
    const auto pos = at.section ? at.start : text.size();
    std::wstring addition;
    if (pos && text[pos - 1] != L'\n') addition += newline;
    if (!at.section) addition += L"[" + section + L"]" + newline;
    text.insert(pos, addition + key + L"=" + value + newline);
}
}  // namespace relink

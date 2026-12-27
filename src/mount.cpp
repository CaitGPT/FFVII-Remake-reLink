// The game mounts every archive through one function. We refuse the ones that are switched off and give the others their place in the order.
#include "mount.h"
#include "settings.h"
#include "../third_party/modbase/src/internal.h"

namespace relink {
namespace {
Library* library;
bool (*mount)(void*, const wchar_t*, uint32_t, const wchar_t*);
std::wstring Relative(const wchar_t* path)      // "../../../End/Content/Paks/~mods/x_P.pak" -> "~mods/x_P.pak"
{
    std::wstring p = path ? path : L"";
    for (wchar_t& c : p) if (c == L'\\') c = L'/';
    const size_t at = Lower(p).rfind(L"/content/paks/");
    return at == p.npos ? L"" : p.substr(at + 14);
}
bool OnMount(void* self, const wchar_t* path, uint32_t order, const wchar_t* point)
{
    const std::wstring relative = Relative(path);
    static bool said = false;
    if (!said) {
        said = true;
        rb::Log("the game mounts its archives (%p)", self);
        for (const Extra& x : library->Extras()) {      // those outside of Paks. The order decides which archive wins, not who comes first
            const bool ok = mount(self, x.path.c_str(), uint32_t(x.order), nullptr);
            library->Mounted(x.key, ok);
            rb::Log("archive of ours %s: %s, order %d", ok ? "on" : "NOT USABLE", Utf8(x.path.substr(x.path.find_last_of(L'/') + 1) + L" of " + x.key).c_str(), x.order);
        }
    }
    if (relative.empty() || GameArchive(relative)) return mount(self, path, order, point);
    if (library->Refused(relative)) { rb::Log("archive off: %s", Utf8(relative).c_str()); return false; }
    const int ours = library->Order(relative, int(order));
    const bool ok = mount(self, path, uint32_t(ours), point);
    library->Mounted(relative, ok);
    rb::Log("archive %s: %s, order %d%s", ok ? "on" : "NOT USABLE", Utf8(relative).c_str(), ours, ours == int(order) ? "" : " (load order)");
    return ok;
}
}  // namespace

uintptr_t FindMount()
{
    // Its start, up to where it keeps the order
    static rb::Site site[] = {{"mount", "48 8B C4 4C 89 48 20 44 89 40 18 48 89 48 08 55 53 56 48 8B EC 48 81 EC ?? ?? ?? ?? 48 89 78 10 40 32 F6 4C 89 60 E0 45 8B E0"}};
    return rb::FindCode(site) ? site[0].at : 0;
}
bool WatchArchives(Library& l)
{
    library = &l;
    const uintptr_t at = FindMount();
    return at && rb::Hook("Mount", at, OnMount, &mount);
}
}  // namespace relink

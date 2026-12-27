#include "pictures.h"
#include "native.h"
#include "settings.h"
#include "../third_party/modbase/src/internal.h"
#include <windows.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

namespace relink {
// ---- From a file to patches ----
bool ReadPng(const std::wstring& path, Pixels* out)
{
    IWICImagingFactory* factory = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICBitmapScaler* scaler = nullptr;
    IWICFormatConverter* plain = nullptr;
    UINT w = 0, h = 0;
    std::string bytes;
    if (path[0] == L'*') {
        HMODULE me = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&ReadPng), &me);
        HRSRC r = FindResourceW(me, path.c_str() + 1, L"ICONPNG");
        if (r) bytes.assign(static_cast<const char*>(LockResource(LoadResource(me, r))), SizeofResource(me, r));
    } else ReadFile(path, &bytes, 512 * 1024);
    bool ok = bytes.size() > 8 && !memcmp(bytes.data(), "\x89PNG", 4) &&
        SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(bytes.data()), DWORD(bytes.size()))) &&
        SUCCEEDED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) && SUCCEEDED(decoder->GetFrame(0, &frame)) &&
        SUCCEEDED(frame->GetSize(&w, &h)) && w && h && w <= 4096 && h <= 4096;
    if (ok) {
        const double by = std::min({1.0, 512.0 / w, 512.0 / h});
        w = std::max(1u, UINT(std::lround(w * by))); h = std::max(1u, UINT(std::lround(h * by)));
        out->width = int(w); out->height = int(h);
        out->rgba.resize(size_t(w) * h * 4);
        ok = SUCCEEDED(factory->CreateFormatConverter(&plain)) && SUCCEEDED(plain->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) &&
             SUCCEEDED(factory->CreateBitmapScaler(&scaler)) && SUCCEEDED(scaler->Initialize(plain, w, h, WICBitmapInterpolationModeFant)) &&
             SUCCEEDED(scaler->CopyPixels(nullptr, w * 4, UINT(out->rgba.size()), out->rgba.data()));
    }
    for (IUnknown* i : std::initializer_list<IUnknown*>{scaler, plain, frame, decoder, stream, factory}) if (i) i->Release();
    return ok;
}
namespace {
float Linear(int c)
{
    static const auto table = [] { std::vector<float> t(256); for (int i = 0; i < 256; ++i) { const double v = i / 255.0; t[size_t(i)] = float(v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4)); } return t; }();
    return table[size_t(c)];
}
void Split(const Pixels& p, int x, int y, int w, int h, std::vector<Patch>* out)
{
    const auto at = [&](int i, int j) { uint32_t c; memcpy(&c, &p.rgba[(size_t(j) * size_t(p.width) + size_t(i)) * 4], 4); return c; };
    const auto part = [](uint32_t c, int k) { return int(c >> (8 * k) & 0xFF); };
    const uint32_t c[4] = {at(x, y), at(x + w - 1, y), at(x, y + h - 1), at(x + w - 1, y + h - 1)};
    bool fits = true;
    if (w > 1 || h > 1) for (int k = 0; k < 4 && fits; ++k) {
        // As the triangles will be filled: light mixes evenly, and the two meet on the line from top left to bottom right
        const auto value = [&](int n) { return k == 3 ? float(part(c[n], 3)) / 255.0f : Linear(part(c[n], k)); };
        const float a = value(0), b = value(1), d = value(2), e = value(3);
        for (int j = 0; j < h && fits; ++j) for (int i = 0; i < w && fits; ++i) {
            const float u = (float(i) + 0.5f) / float(w), v = (float(j) + 0.5f) / float(h);
            const float got = u >= v ? a + u * (b - a) + v * (e - b) : a + v * (d - a) + u * (e - d);
            const int want = part(at(x + i, y + j), k);
            fits = k == 3 ? std::abs(got * 255.0f - float(want)) <= 4 : got >= Linear(std::max(0, want - 4)) - 1e-5f && got <= Linear(std::min(255, want + 4)) + 1e-5f;
        }
    }
    if (fits) { out->push_back({uint16_t(x), uint16_t(y), uint16_t(w), uint16_t(h), {c[0], c[1], c[2], c[3]}}); return; }
    const int left = w > 1 ? w / 2 : w, top = h > 1 ? h / 2 : h;
    Split(p, x, y, left, top, out);
    if (left < w) Split(p, x + left, y, w - left, top, out);
    if (top < h) Split(p, x, y + top, left, h - top, out);
    if (left < w && top < h) Split(p, x + left, y + top, w - left, h - top, out);
}
}  // namespace
std::vector<Patch> Patches(const Pixels& p)
{
    std::vector<Patch> out;
    for (int y = 0; y < p.height; y += 16) for (int x = 0; x < p.width; x += 16) Split(p, x, y, std::min(16, p.width - x), std::min(16, p.height - y), &out);
    return out;
}
const wchar_t* Symbol(const std::wstring& icon)
{
    static const std::map<std::wstring, const wchar_t*> all = [] {
        std::map<std::wstring, const wchar_t*> m;
        const std::pair<const wchar_t*, const wchar_t*> lists[] = {
            {L"sliders", L"gameplay balance combat difficulty cheats progression materia magic abilities summons"}, {L"arrow", L"travel exploration map world mounts vehicles"},
            {L"check", L"fixes patch qol accessibility"}, {L"list", L"ui hud menus inventory quests"}, {L"gears", L"system tools framework utility performance misc"},
            {L"camera", L"camera photo cutscenes animation video"}, {L"wave", L"audio music sound"}, {L"speech", L"voice dialogue localization subtitles language"},
            {L"pad", L"input controller controls minigames"}, {L"mouse", L"keyboard mouse"}, {L"save", L"save saves"},
            {L"swap", L"appearance outfits costumes clothing skins characters party models hair cosmetics equipment weapons accessories swaps"},
            {L"diamond", L"items crafting economy shops"}, {L"land", L"graphics textures lighting visuals effects reshade environment"},
            {L"archive", L"archive"}, {L"plugin", L"plugin"}, {L"script", L"script"}, {L"search", L"search"}, {L"restart", L"restart"}};
        for (const auto& [symbol, names] : lists) for (const wchar_t* at = names; *at;) { const size_t n = wcscspn(at, L" "); m[std::wstring(at, n)] = symbol; at += n + (at[n] ? 1 : 0); }
        return m;
    }();
    const auto at = all.find(icon);
    return at == all.end() ? nullptr : at->second;
}

// ---- On the screen ----
namespace {
template <class T> T& At(void* o, size_t offset) { return *reinterpret_cast<T*>(static_cast<uint8_t*>(o) + offset); }
enum { kName, kSpawn, kAddToCanvas, kPosition, kSize, kDepth, kImage, kFade, kVisible, kBegin, kClear, kCreate, kEnd, kTriangles, kAnchors };
std::vector<Wanted> code = {
    {"Conv_StringToInt *Conv_StringToName Conv_StringToRotator"}, {"SpawnForceFeedbackAttached *SpawnObject SpawnSound2D"}, {"*AddChildToCanvas SetContentColorAndOpacity"},
    {"*SetPosition SetSize SetXAngle"}, {"SetPosition *SetSize SetXAngle"}, {"SetXAngle SetYAngle *SetZOrder"},
    {"GetDynamicMaterial SetBrush SetBrushFromAsset SetBrushFromMaterial *SetBrushFromTexture SetBrushFromTextureDynamic SetColorAndOpacity SetOpacity"},
    {"GetDynamicMaterial SetBrush SetBrushFromAsset SetBrushFromMaterial SetBrushFromTexture SetBrushFromTextureDynamic SetColorAndOpacity *SetOpacity"},
    {"SetUserFocus *SetVisibility"}, {"*BeginDrawCanvasToRenderTarget BreakSkinWeightInfo"}, {"*ClearRenderTarget2D ConvertRenderTargetToTexture2DEditorOnly"},
    {"*CreateRenderTarget2D DrawMaterialToRenderTarget"}, {"DrawMaterialToRenderTarget *EndDrawCanvasToRenderTarget ExportRenderTarget"}, {"K2_DrawTexture *K2_DrawTriangle K2_Project"},
    {"GetYAngle GetZOrder SetAlignment *SetAnchors SetAutoSize"}};
bool ready = false;

struct Point { float x, y; };
struct Color { float r, g, b, a; };
struct Corner { Point at, uv; Color color; };
struct Triangle { Corner corners[3]; };
static_assert(sizeof(Triangle) == 0x60);

// The screen, 1920 x 1080: a row of the list is 51 high
constexpr float kIconX = 160, kIconY = 92, kIconSize = 22, kRow = 51, kPictureX = 1452, kPictureY = 137, kPictureWidth = 372, kPictureHeight = 220;
constexpr int kRows = 16;                      // 15 fit; half a row above and below when the list stops in between

struct Reading { std::mutex lock; bool done = false; Pixels size; std::vector<Patch> patches; };
struct Texture {
    std::shared_ptr<Reading> file;
    void* target = nullptr;                    // the render target
    void* holder = nullptr;                    // a hidden image that shows it, so that the game keeps it
    int width = 0, height = 0;
    size_t drawn = 0;
    bool good = false;
    uint64_t used = 0;
};
void* menu;
void *canvas, *image_class;
std::map<std::wstring, Texture> textures;
struct Image { void* widget = nullptr; void* slot = nullptr; void* texture = nullptr; int visible = -1; bool dim = false; float y = -1; };
Image icons[kRows], panel;
std::vector<void*> spare;                      // holders whose picture is no longer needed

void* NewImage(int depth, void** slot)
{
    void* image = reinterpret_cast<void*>(Args().Add(image_class).Add(At<void*>(menu, 0x198)).Call(code[kSpawn].code, nullptr));
    if (!image) return nullptr;
    Args().Add(uint8_t(1)).Call(code[kVisible].code, image);                   // gone, until there is something to show
    *slot = reinterpret_cast<void*>(Args().Add(image).Call(code[kAddToCanvas].code, canvas));
    struct Anchors { Point least, most; };
    if (*slot) { Args().Add(int32_t(depth)).Call(code[kDepth].code, *slot); Args().Add(Anchors{{0.5f, 0.5f}, {0.5f, 0.5f}}).Call(code[kAnchors].code, *slot); }
    return *slot ? image : nullptr;
}
void Show(Image& i, bool on)
{
    if (i.widget && i.visible != int(on)) Args().Add(uint8_t(on ? 3 : 1)).Call(code[kVisible].code, i.widget);   // 3: to be seen, but the mouse goes through it
    i.visible = on;
}
void Put(Image& i, void* texture)
{
    if (i.texture != texture) Args().Add(texture).Add(uint32_t(0)).Call(code[kImage].code, i.widget);
    i.texture = texture;
}
void Place(Image& i, float x, float y, float w, float h)
{
    Args().Add(Point{x - 960, y - 540}).Call(code[kPosition].code, i.slot);   // from the middle, as the game's own lists: on a wider screen they stay together
    Args().Add(Point{w, h}).Call(code[kSize].code, i.slot);
}
Texture* Get(const std::wstring& name)         // null while it isn't there yet
{
    if (name.empty()) return nullptr;
    auto [at, fresh] = textures.try_emplace(name);
    Texture& t = at->second;
    t.used = GetTickCount64();
    if (!fresh) return t.good ? &t : nullptr;
    t.file = std::make_shared<Reading>();
    std::thread([name, file = t.file] {
        Pixels p;
        std::vector<Patch> patches;
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        if (ReadPng(name, &p)) patches = Patches(p); else rb::Log("picture %s can't be used: PNG, 512 KiB and 4096 x 4096 at most", Utf8(name.substr(name.find_last_of(L'\\') + 1)).c_str());
        if (com) CoUninitialize();
        std::lock_guard<std::mutex> hold(file->lock);
        file->size = {p.width, p.height, {}};
        file->patches = std::move(patches);
        file->done = true;
    }).detach();
    if (textures.size() > 40) {                // the oldest makes room; its widget is used again
        auto old = textures.end();
        for (auto i = textures.begin(); i != textures.end(); ++i) if (i->first[0] != L'*' && (i->second.good || (i->second.file && i->second.file->done)) && (old == textures.end() || i->second.used < old->second.used)) old = i;
        if (old != textures.end() && old->first != name) { if (old->second.holder) spare.push_back(old->second.holder); textures.erase(old); }
    }
    return nullptr;
}
// Draws a part of one waiting picture
void Draw()
{
    for (auto& [name, t] : textures) {
        if (t.good || !t.file) continue;
        const auto file = t.file;              // stays until the lock is let go
        std::lock_guard<std::mutex> hold(file->lock);
        const auto& patches = file->patches;
        if (!file->done || patches.empty()) continue;
        if (!t.target) {
            t.width = file->size.width; t.height = file->size.height;
            t.target = reinterpret_cast<void*>(Args().Add(menu).Add(int32_t(t.width)).Add(int32_t(t.height)).Add(uint8_t(5)).Call(code[kCreate].code, nullptr));   // 5: RGBA16f, evenly mixed light
            void* slot = nullptr;
            if (!spare.empty()) { t.holder = spare.back(); spare.pop_back(); }
            else if (t.target) t.holder = NewImage(0, &slot);
            if (!t.holder) { t.file.reset(); continue; }
            Args().Add(t.target).Add(uint32_t(0)).Call(code[kImage].code, t.holder);
            Args().Add(menu).Add(t.target).Add(Color{0, 0, 0, 0}).Call(code[kClear].code, nullptr);
        }
        constexpr size_t kPart = 5000;
        const size_t count = std::min(kPart, patches.size() - t.drawn);
        static std::vector<Triangle> triangles;
        triangles.clear();
        for (size_t i = t.drawn; i < t.drawn + count; ++i) {
            const Patch& p = patches[i];
            Corner c[4];                       // the game takes red and blue the other way round here
            for (int k = 0; k < 4; ++k) {
                const uint32_t v = p.colors[k];
                c[k] = {{float(p.x + (k & 1 ? p.w : 0)), float(p.y + (k & 2 ? p.h : 0))}, {0, 0}, {Linear(v >> 16 & 0xFF), Linear(v >> 8 & 0xFF), Linear(v & 0xFF), float(v >> 24) / 255.0f}};
            }
            triangles.push_back({{c[0], c[1], c[3]}});
            triangles.push_back({{c[0], c[3], c[2]}});
        }
        struct Pair { void *a, *b; };
        Args begin;
        begin.Add(menu).Add(t.target).Add(static_cast<void*>(nullptr)).Add(Point{}).Add(Pair{});
        begin.Call(code[kBegin].code, nullptr);
        if (void* paper = begin.Get<void*>(2)) Args().Add(static_cast<void*>(nullptr)).List(triangles.data(), int(triangles.size())).Call(code[kTriangles].code, paper);
        Args().Add(menu).Add(begin.Get<Pair>(4)).Call(code[kEnd].code, nullptr);
        t.drawn += count;
        if (t.drawn == patches.size()) { t.good = true; rb::Log("picture %s: %d x %d, %zu patches", Utf8(name.substr(name.find_last_of(L'\\') + 1)).c_str(), t.width, t.height, patches.size()); }
        if (t.good) t.file.reset();
        return;
    }
}
}  // namespace

bool FindPictures(std::string* missing)
{
    ready = FindNatives({&code}, missing);
    if (ready && !ArgsFit(code[kTriangles].code)) { *missing = "arguments"; ready = false; }
    return ready;
}
void PicturesFor(void* m, bool again)
{
    if (!ready || (again && m == menu && canvas)) return;
    menu = m;
    canvas = nullptr;
    textures.clear(); spare.clear();
    for (Image& i : icons) i = {};
    panel = {};
    const uint64_t class_name = MakeName(code[kName].code, "Class"), image = MakeName(code[kName].code, "EndImage"), panel_name = MakeName(code[kName].code, "EndCanvasPanel");
    const bool fresh = !image_class;
    if (fresh) EachObject([&](void* o) { void* c = At<uint64_t>(o, 0x18) == image ? At<void*>(o, 0x10) : nullptr; if (c && At<uint64_t>(c, 0x18) == class_name) image_class = o; return image_class != nullptr; });
    // The game's image does these its own way, and a second class has functions of the same names: so from the class itself
    if (fresh && image_class) for (const auto& [which, name] : {std::pair{kImage, "SetBrushFromTexture"}, std::pair{kFade, "SetOpacity"}})
        if (Native its = FunctionOf(image_class, MakeName(code[kName].code, name))) code[which].code = its; else { rb::Log("no pictures: %s not found", name); ready = false; return; }
    void* tree = At<void*>(m, 0x198);
    void* root = tree ? At<void*>(tree, 0x28) : nullptr;
    void* its_class = root ? At<void*>(root, 0x10) : nullptr;
    while (its_class && At<uint64_t>(its_class, 0x18) != panel_name) its_class = At<void*>(its_class, 0x30);   // the game's own kind of canvas
    if (!image_class || !its_class) { rb::Log("no pictures: the Options screen is built in another way"); return; }
    canvas = root;
}
void ShowPictures(void* m, const Shown& now)
{
    if (!ready || m != menu || !canvas) return;
    for (int row = 0; row < kRows; ++row) {
        Image& i = icons[row];
        const Texture* t = size_t(row) < now.icons.size() && !now.icons[size_t(row)].empty() ? Get(L"*" + now.icons[size_t(row)]) : nullptr;
        if (t && !i.widget) {
            i.widget = NewImage(20, &i.slot);
        }
        const float y = kIconY + kRow * float(row) - now.up;
        if (t && i.widget) {
            Put(i, t->target);
            if (i.dim != now.dim) Args().Add(now.dim ? 0.3f : 1.0f).Call(code[kFade].code, i.widget);
            i.dim = now.dim;
            if (i.y != y) Place(i, kIconX, y, kIconSize, kIconSize);
            i.y = y;
        }
        Show(i, t && y > kIconY - 15 && y < kIconY + kRow * 15 - 36);
    }
    const Texture* t = Get(now.picture);
    if (t && !panel.widget) panel.widget = NewImage(-1, &panel.slot);
    if (t && panel.widget && panel.texture != t->target) {
        const float by = std::min(kPictureWidth / float(t->width), kPictureHeight / float(t->height)), w = float(t->width) * by, h = float(t->height) * by;
        Put(panel, t->target);
        Place(panel, kPictureX + (kPictureWidth - w) / 2, kPictureY, w, h);
    }
    Show(panel, t != nullptr);
    Draw();
}
}  // namespace relink

// A plugin that reLink starts, switches off and on while the game runs, and tells about changed settings.
// It only writes what happens into LivePlugin.log beside its DLL. Build it as reFrameworkPlugin.dll, 64-bit.
#include "../../sdk/Plugin.h"
#include <windows.h>
#include <cstdio>
#include <initializer_list>

static const wchar_t* kMod = L"example.live-plugin";
static const RF_API* relink;
static uint64_t token;
static wchar_t log_path[MAX_PATH];

static void Log(const wchar_t* what, const RF_Value* v)
{
    FILE* f = nullptr;
    if (_wfopen_s(&f, log_path, L"a, ccs=UTF-8") || !f) return;
    if (!v) fwprintf(f, L"%s\n", what);
    else if (v->type == RF_STRING) fwprintf(f, L"%s = \"%s\"\n", what, v->text);
    else fwprintf(f, L"%s = %d\n", what, v->number);
    fclose(f);
}
static void Changed(const wchar_t* key, const RF_Value* value, void*) { Log(key, value); }

int RF_Start(const RF_API* api)
{
    relink = api;
    token = api->subscribe(kMod, Changed, nullptr);
    if (!token) return 0;
    Log(L"started", nullptr);
    for (const wchar_t* key : {L"Greeting", L"Size", L"Mode"}) { RF_Value v{}; if (api->read(kMod, key, &v)) Log(key, &v); }
    return 1;
}
void RF_Stop(void)
{
    relink->unsubscribe(token);
    Log(L"stopped", nullptr);
}
BOOL WINAPI DllMain(HINSTANCE me, DWORD why, void*)
{
    if (why == DLL_PROCESS_ATTACH) {
        const DWORD n = GetModuleFileNameW(me, log_path, MAX_PATH - 20);
        wchar_t* end = n ? wcsrchr(log_path, L'\\') : nullptr;
        if (end) wcscpy_s(end + 1, size_t(log_path + MAX_PATH - end - 1), L"LivePlugin.log");
    }
    return TRUE;
}

# Shared parts of our mods

`src` and `include` are the hook library this mod is built with. `starter` is the source of `d3d9.dll` in the release zip: it passes every call on to Windows' own `d3d9.dll` and starts `End\Mods\*\*.mod.dll`.

Every mod ships the same `d3d9.dll`, so don't ship one you built or changed yourself. It was built with Visual Studio 2022:

```
ml64 /nologo /c /Fo exports.obj exports.asm
rc /nologo /fo version.res version.rc
cl /nologo /std:c++17 /W4 /WX /O1 /GS /MT /Brepro /LD starter.cpp exports.obj version.res /Fe:d3d9.dll /link /DEF:d3d9.def /Brepro
```

SHA-256 of the released file: `76d0915b8dc57ecea1e4071b4fa43674aacc8301a56791fd5f2b02ee95197572`

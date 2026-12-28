# Builds build\reLink.mod.dll and runs the offline tests. With -Exe: also checks the patterns on those game EXEs.
param([string]$VcVars = '', [string[]]$Exe = @(), [switch]$NoTests)
$ErrorActionPreference = 'Stop'
if (-not $VcVars) {
    $local = Join-Path $PSScriptRoot 'build-config.local.json'   # not in git: { "vcvars": "...vcvars64.bat" }
    if (Test-Path $local) { $VcVars = (Get-Content $local -Raw | ConvertFrom-Json).vcvars }
    else { $VcVars = Join-Path (& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath) 'VC\Auxiliary\Build\vcvars64.bat' }
}
$out = Join-Path $PSScriptRoot 'build'
New-Item -ItemType Directory -Force $out | Out-Null
$bat = Join-Path $out 'build.bat'
Set-Content -LiteralPath $bat -Encoding ascii -Value @"
@echo off
call "$VcVars" >nul 2>nul
cmake -S "$PSScriptRoot" -B "$out" -G Ninja -DCMAKE_BUILD_TYPE=Release >nul || exit /b 1
start /belownormal /b /wait cmake --build "$out"
if errorlevel 1 exit /b 1
"@
& cmd.exe /c $bat
if ($LASTEXITCODE -ne 0) { throw 'build failed' }
if ($NoTests) { exit 0 }
foreach ($n in 8, 7) { & (Join-Path $out 'menu_test.exe') $n; if ($LASTEXITCODE -ne 0) { exit 1 } }      # the game's own categories, by its version
& (Join-Path $out 'offline_test.exe')
if ($LASTEXITCODE -ne 0) { exit 1 }
& (Join-Path $out 'library_test.exe')
if ($LASTEXITCODE -ne 0) { exit 1 }
foreach ($e in $Exe) { & (Join-Path $out 'offline_test.exe') $e; if ($LASTEXITCODE -ne 0) { exit 1 } }
exit 0

# Compila y ejecuta las comprobaciones nativas que no necesitan el juego.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if ([string]::IsNullOrWhiteSpace($vsPath)) { throw 'MSVC C++ x64 toolset not found.' }
$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars64.bat'
# Los scripts y las paginas usan lo de verdad: hacen falta plugins\scarlett_script.dll y plugins\ScarlettNui.exe.
$env:SCARLETT_PLUGINS = (Resolve-Path (Join-Path $root '..\..\plugins')).Path
$demo = Join-Path $root '..\..\..\ScarlettServer\resources\scarlett-demo\client.lua'
$bazaar = Join-Path $root '..\..\..\ScarlettServer\bazaar'
if (Test-Path $bazaar) { $env:SCARLETT_BAZAAR = (Resolve-Path $bazaar).Path } else { Remove-Item Env:SCARLETT_BAZAAR -ErrorAction SilentlyContinue }
$base = Join-Path $PSScriptRoot '..\..\..\ScarlettServer\src\ScarlettServer.Core\BaseResources'
if (Test-Path $base) { $env:SCARLETT_BASE = (Resolve-Path $base).Path } else { Remove-Item Env:SCARLETT_BASE -ErrorAction SilentlyContinue }
$env:SCARLETT_LISTS = Join-Path $root '..\..\docs\compat'
if (Test-Path $demo) { $env:SCARLETT_DEMO = (Resolve-Path $demo).Path } else { Remove-Item Env:SCARLETT_DEMO -ErrorAction SilentlyContinue }
$out = Join-Path $env:TEMP ('scarlett_selfcheck_' + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Path $out -Force | Out-Null
try {
    foreach ($name in 'selfcheck_sync', 'selfcheck_entities', 'selfcheck_world', 'selfcheck_wire', 'selfcheck_scripts', 'selfcheck_live', 'selfcheck_bodies', 'selfcheck_foot', 'selfcheck_menu', 'selfcheck_nui', 'selfcheck_frame', 'selfcheck_desk', 'selfcheck_calls') {
        & cmd.exe /c "`"$vcvars`" >nul && cl.exe /nologo /O2 /EHsc /MT /W4 /WX /std:c++17 /Fo`"$out\\`" /Fe`"$out\$name.exe`" `"$root\$name.cpp`""
        if ($LASTEXITCODE -ne 0) { throw "cl.exe exited with code $LASTEXITCODE" }
        & "$out\$name.exe"
        if ($LASTEXITCODE -ne 0) { throw "Native self-check failed: $name" }
    }
}
finally { Remove-Item $out -Recurse -Force -ErrorAction SilentlyContinue }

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
# En GitHub el registro pide cuenta, y un aviso no: el aviso dice que comprobacion ha fallado.
function Invoke-Check([string]$name) {
    & "$out\$name.exe" | Tee-Object -Variable said | Out-Host
    $code = $LASTEXITCODE
    if ($code -eq 0) { return }
    # Tras un fallo va lo que habia dicho la pagina o el script, con una barra delante.
    $failed = @($said | Where-Object { $_ -match '^\s*(FAIL|\|)' } | Select-Object -First 40 | ForEach-Object { $_.Trim() })
    if ($failed.Count -eq 0) { $failed = @("last line: $(@($said)[-1])") }
    if ($env:GITHUB_ACTIONS) { Write-Host "::error title=$name (exit $code)::$($failed -join ' / ')" }
    throw "Native self-check failed: $name (exit $code)"
}
try {
    foreach ($name in 'selfcheck_sync', 'selfcheck_entities', 'selfcheck_world', 'selfcheck_wire', 'selfcheck_scripts', 'selfcheck_live', 'selfcheck_bodies', 'selfcheck_pose', 'selfcheck_motion', 'selfcheck_body', 'selfcheck_foot', 'selfcheck_menu', 'selfcheck_phone', 'selfcheck_nui', 'selfcheck_frame', 'selfcheck_desk', 'selfcheck_pads', 'selfcheck_wheel', 'selfcheck_panel', 'selfcheck_calls', 'selfcheck_wallet', 'selfcheck_crash', 'selfcheck_voice', 'selfcheck_names', 'selfcheck_guards', 'selfcheck_download', 'selfcheck_places', 'selfcheck_city', 'selfcheck_sound', 'selfcheck_picture', 'selfcheck_model') {
        & cmd.exe /c "`"$vcvars`" >nul && cl.exe /nologo /O2 /EHsc /MT /W4 /WX /std:c++17 /bigobj /Fo`"$out\\`" /Fe`"$out\$name.exe`" `"$root\$name.cpp`""
        if ($LASTEXITCODE -ne 0) { throw "cl.exe exited with code $LASTEXITCODE" }
        Invoke-Check $name
    }
    # La pantalla necesita el Direct3D 12 que lleva el runner: el de Windows 10 no tiene las barreras que usa el juego.
    $core = Join-Path $root '..\..\..\ScarlettPorts\Vodka\D3D12\D3D12Core.dll'
    $sdk = ''
    if (Test-Path $core) {
        New-Item -ItemType Directory -Path "$out\D3D12" -Force | Out-Null
        Copy-Item $core "$out\D3D12\"
        $sdk = '/DSCARLETT_SDK=' + (Get-Item $core).VersionInfo.FileMinorPart
    }
    & cmd.exe /c "`"$vcvars`" >nul && cl.exe /nologo /O2 /EHsc /MT /W4 /WX /std:c++17 $sdk /Fo`"$out\\`" /Fe`"$out\selfcheck_screen.exe`" `"$root\selfcheck_screen.cpp`""
    if ($LASTEXITCODE -ne 0) { throw "cl.exe exited with code $LASTEXITCODE" }
    Invoke-Check 'selfcheck_screen'
}
finally { Remove-Item $out -Recurse -Force -ErrorAction SilentlyContinue }

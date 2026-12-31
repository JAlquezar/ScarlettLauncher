# Arranca recursos de otros con un servidor real y el cliente real del plugin, sobre un juego inventado, y escribe que pasa con cada uno.
# Los recursos solo se leen: se copian a una carpeta temporal que se borra al acabar. La web de los recursos va apagada.
# Necesita el repo ScarlettServer al lado de ScarlettLauncher y plugins\scarlett_script.dll.
#   .\interop_resources.ps1 -Resources 'auto=D:\catalogo', 'gta6=D:\server-data\resources' -Result D:\banco.json
# Delante de cada carpeta va el dialecto de los recursos que no dicen el suyo: auto, fivem o gta6.
# SCARLETT_BENCH_ONLY=uno,otro arranca solo esos. SCARLETT_BENCH_LOG=carpeta guarda todo lo que dicen.
param([Parameter(Mandatory)][string[]]$Resources, [Parameter(Mandatory)][string]$Result)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$server = Join-Path $root '..\..\..\ScarlettServer\tests\InteropHost'
if (-not (Test-Path $server)) { throw "ScarlettServer was not found next to ScarlettLauncher: $server" }
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if ([string]::IsNullOrWhiteSpace($vsPath)) { throw 'MSVC C++ x64 toolset not found.' }
$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars64.bat'
$env:SCARLETT_PLUGINS = (Resolve-Path (Join-Path $root '..\..\plugins')).Path
$out = Join-Path $env:TEMP ('scarlett_bench_' + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Path $out -Force | Out-Null
try {
    & cmd.exe /c "`"$vcvars`" >nul && cl.exe /nologo /O2 /EHsc /MT /W4 /std:c++17 /bigobj /Fo`"$out\\`" /Fe`"$out\client.exe`" `"$root\interop_resources.cpp`" ws2_32.lib bcrypt.lib winmm.lib winhttp.lib user32.lib"
    if ($LASTEXITCODE -ne 0) { throw "cl.exe exited with code $LASTEXITCODE" }
    & dotnet build $server -c Release --nologo -v q -o "$out\host"
    if ($LASTEXITCODE -ne 0) { throw 'The server host did not build.' }
    Copy-Item (Join-Path $env:SCARLETT_PLUGINS 'scarlett_script.dll') "$out\host"
    & dotnet "$out\host\InteropHost.dll" bench "$out\client.exe" $out $Result @Resources
    if ($LASTEXITCODE -ne 0) { throw "The bench exited with code $LASTEXITCODE" }
}
finally { Remove-Item $out -Recurse -Force -ErrorAction SilentlyContinue }

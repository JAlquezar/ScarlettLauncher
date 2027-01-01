$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$repoRoot = Resolve-Path (Join-Path $root "..\..")
$outDir = Join-Path $repoRoot "plugins"
New-Item -ItemType Directory -Path $outDir -Force | Out-Null
$outFile = Join-Path $outDir "ScarlettNet.asi"

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) {
    throw "vswhere.exe not found. Install Visual Studio 2022 Build Tools with C++ x64 tools."
}

$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if ([string]::IsNullOrWhiteSpace($vsPath)) {
    throw "MSVC C++ x64 toolset not found."
}

$vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
if (-not (Test-Path $vcvars)) {
    throw "vcvars64.bat not found at $vcvars"
}

$src = Join-Path $root "ScarlettNet.cpp"
$tmpObjDir = Join-Path $env:TEMP ("scarlett_net_obj_" + [guid]::NewGuid().ToString("N").Substring(0, 8))
New-Item -ItemType Directory -Path $tmpObjDir -Force | Out-Null

try {
    $cmd = "`"$vcvars`" && rc.exe /nologo /fo`"$tmpObjDir\panel.res`" `"$root\panel\panel.rc`" && cl.exe /nologo /LD /O2 /EHsc /MT /W3 /std:c++17 /bigobj /Fo`"$tmpObjDir\\`" `"$src`" `"$tmpObjDir\panel.res`" winhttp.lib ws2_32.lib psapi.lib user32.lib gdi32.lib ole32.lib bcrypt.lib /Fe:`"$outFile`" /link /IMPLIB:`"$tmpObjDir\\ScarlettNet.lib`""
    & cmd.exe /c $cmd
    if ($LASTEXITCODE -ne 0) {
        throw "cl.exe exited with code $LASTEXITCODE"
    }
}
finally {
    if (Test-Path $tmpObjDir) {
        Remove-Item $tmpObjDir -Recurse -Force -ErrorAction SilentlyContinue
    }
}

Write-Output "Built native plugin: $outFile ($([math]::Round((Get-Item $outFile).Length / 1KB, 1)) KB)"

$proxyBuild = Join-Path $repoRoot "native\ScarlettProxy\build_proxy.ps1"
if (Test-Path $proxyBuild) {
    & $proxyBuild
    if ($LASTEXITCODE -ne 0) {
        throw "build_proxy.ps1 exited with code $LASTEXITCODE"
    }
}

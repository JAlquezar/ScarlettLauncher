$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$repoRoot = Resolve-Path (Join-Path $root "..\..")
$outDir = Join-Path $repoRoot "plugins\proxy"
New-Item -ItemType Directory -Path $outDir -Force | Out-Null

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) {
    throw "vswhere.exe not found. Install Visual Studio 2022 Build Tools with C++ x64 tools."
}
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if ([string]::IsNullOrWhiteSpace($vsPath)) {
    throw "MSVC C++ x64 toolset not found."
}
$vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"

$src = Join-Path $root "ScarlettProxy.cpp"
$tmpObjDir = Join-Path $env:TEMP ("scarlett_proxy_obj_" + [guid]::NewGuid().ToString("N").Substring(0, 8))
New-Item -ItemType Directory -Path $tmpObjDir -Force | Out-Null

try {
    $verOut = Join-Path $outDir "version.dll"
    $verDef = Join-Path $root "version.def"
    $cmd1 = "`"$vcvars`" && cl.exe /nologo /LD /O2 /EHsc /MT /W3 /std:c++17 /DSCARLETT_PROXY_VERSION /Fo`"$tmpObjDir\\ver\\`" `"$src`" /Fe:`"$verOut`" /link /DEF:`"$verDef`" /IMPLIB:`"$tmpObjDir\\version.lib`""
    New-Item -ItemType Directory -Path (Join-Path $tmpObjDir "ver") -Force | Out-Null
    & cmd.exe /c $cmd1
    if ($LASTEXITCODE -ne 0) { throw "cl.exe (version.dll) exited with code $LASTEXITCODE" }

    $xiOut = Join-Path $outDir "xinput1_4.dll"
    $xiDef = Join-Path $root "xinput1_4.def"
    $cmd2 = "`"$vcvars`" && cl.exe /nologo /LD /O2 /EHsc /MT /W3 /std:c++17 /DSCARLETT_PROXY_XINPUT /Fo`"$tmpObjDir\\xi\\`" `"$src`" /Fe:`"$xiOut`" /link /DEF:`"$xiDef`" /IMPLIB:`"$tmpObjDir\\xinput1_4.lib`""
    New-Item -ItemType Directory -Path (Join-Path $tmpObjDir "xi") -Force | Out-Null
    & cmd.exe /c $cmd2
    if ($LASTEXITCODE -ne 0) { throw "cl.exe (xinput1_4.dll) exited with code $LASTEXITCODE" }
}
finally {
    if (Test-Path $tmpObjDir) {
        Remove-Item $tmpObjDir -Recurse -Force -ErrorAction SilentlyContinue
    }
}

Write-Output "Built proxy DLLs: $outDir\version.dll, $outDir\xinput1_4.dll"

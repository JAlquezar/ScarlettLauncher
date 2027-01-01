$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$repoRoot = Resolve-Path (Join-Path $root "..\..")
$tpDir = Join-Path $root "third_party"
$opusDir = Join-Path $tpDir "opus"
$cleanDir = Join-Path $tpDir "rnnoise"
$outDir = Join-Path $root "out"
$pluginsDir = Join-Path $repoRoot "plugins"

New-Item -ItemType Directory -Path $tpDir -Force | Out-Null
New-Item -ItemType Directory -Path $outDir -Force | Out-Null
New-Item -ItemType Directory -Path $pluginsDir -Force | Out-Null

if (-not (Test-Path (Join-Path $opusDir "include\opus.h"))) {
    Write-Host "Cloning xiph/opus v1.5.2 (BSD-3-Clause)..."
    if (Test-Path $opusDir) { Remove-Item $opusDir -Recurse -Force }
    git clone --depth 1 --branch v1.5.2 https://github.com/xiph/opus.git $opusDir
    if ($LASTEXITCODE -ne 0) { throw "git clone xiph/opus v1.5.2 failed" }
}

# The exact commit of v0.1.1: a label can be moved.
$cleanCommit = "6cbfd53eb348a8d394e0757b4025c6ded34eb2b6"
if (-not (Test-Path (Join-Path $cleanDir "include\rnnoise.h"))) {
    Write-Host "Cloning xiph/rnnoise v0.1.1 (BSD-3-Clause)..."
    if (Test-Path $cleanDir) { Remove-Item $cleanDir -Recurse -Force }
    git clone --depth 1 --branch v0.1.1 https://github.com/xiph/rnnoise.git $cleanDir
    if ($LASTEXITCODE -ne 0) { throw "git clone xiph/rnnoise v0.1.1 failed" }
}
$cleanHead = (git -C $cleanDir rev-parse HEAD).Trim()
if ($cleanHead -ne $cleanCommit) { throw "xiph/rnnoise v0.1.1 is $cleanHead, and not $cleanCommit" }

function Parse-MkSources([string]$mkPath, [string[]]$varNames) {
    $raw = Get-Content $mkPath -Raw
    $joined = $raw -replace "\\\r?\n", " "
    $files = New-Object System.Collections.Generic.List[string]
    foreach ($line in ($joined -split "\r?\n")) {
        foreach ($v in $varNames) {
            if ($line -match "^\s*$([regex]::Escape($v))\s*[:+?]?=\s*(.+)$") {
                foreach ($tok in ($Matches[1] -split "\s+")) {
                    $clean = $tok.Trim()
                    if ($clean -match "\.c$" -and $clean -notmatch "\$\(") {
                        $full = Join-Path $opusDir $clean.Replace("/", "\")
                        if (Test-Path $full) { [void]$files.Add($full) }
                    }
                }
            }
        }
    }
    return @($files | Select-Object -Unique)
}

$celtSrc = Parse-MkSources (Join-Path $opusDir "celt_sources.mk") @("CELT_SOURCES")
$silkSrc = Parse-MkSources (Join-Path $opusDir "silk_sources.mk") @("SILK_SOURCES", "SILK_SOURCES_FLOAT")
$opusSrc = Parse-MkSources (Join-Path $opusDir "opus_sources.mk") @("OPUS_SOURCES", "OPUS_SOURCES_FLOAT")
$allC = @($celtSrc + $silkSrc + $opusSrc | Select-Object -Unique)
if ($allC.Count -lt 50) {
    throw "Unexpectedly low libopus source count: $($allC.Count)"
}
Write-Host "Compiling libopus portable C float sources: $($allC.Count) C files..."

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if ([string]::IsNullOrWhiteSpace($vsPath)) { throw "MSVC x64 toolset not found." }
$vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"

$tmpObj = Join-Path $env:TEMP ("scarlett_opus_obj_" + [guid]::NewGuid().ToString("N").Substring(0, 8))
New-Item -ItemType Directory -Path $tmpObj -Force | Out-Null

$inc = @(
    "-I`"$opusDir\include`""
    "-I`"$opusDir\celt`""
    "-I`"$opusDir\silk`""
    "-I`"$opusDir\silk\float`""
    "-I`"$opusDir`""
) -join " "

$defs = "/DOPUS_BUILD /DFLOATING_POINT /DUSE_ALLOCA /DWIN32 /D_CRT_SECURE_NO_WARNINGS /DRANDOM_PREFIX=scarlett_opus /DEXPORT= /DOUTSIDE_SPEEX"
$dllOut = Join-Path $outDir "scarlett_opus.dll"
$pluginCopy = Join-Path $pluginsDir "scarlett_opus.dll"
$selfExe = Join-Path $outDir "selfcheck_opus.exe"

try {
    # Compile in response file to stay well under cmd.exe length limits
    $rspPath = Join-Path $tmpObj "compile.rsp"
    $cList = ($allC | ForEach-Object { "`"$_`"" }) -join "`r`n"
    Set-Content -Path $rspPath -Value $cList -Encoding ASCII

    $cmd1 = "`"$vcvars`" && cl.exe /nologo /c /O2 /MT /W0 $defs $inc /Fo`"$tmpObj\\`" @`"$rspPath`""
    & cmd.exe /c $cmd1
    if ($LASTEXITCODE -ne 0) { throw "libopus C compilation failed ($LASTEXITCODE)" }

    # RNNoise goes apart: some of its headers have the names of the ones of Opus. MSVC has no arrays of a size that is only known
    # while it runs, so those few take the same room with _alloca. The copy that is compiled is ours; the one that was cloned stays as it is.
    $cleanSrc = Join-Path $tmpObj "clean"
    New-Item -ItemType Directory -Path $cleanSrc | Out-Null
    $names = "denoise", "rnn", "rnn_data", "rnn_reader", "pitch", "kiss_fft", "celt_lpc"
    Copy-Item (Join-Path $cleanDir "src\*.h") $cleanSrc
    $sized = 0
    foreach ($n in $names) {
        $text = [IO.File]::ReadAllText((Join-Path $cleanDir "src\$n.c"))
        if ($n -in "pitch", "celt_lpc") {
            $pattern = '(?m)^( +)(opus_val16|opus_val32) (\w+)\[((?:n|len>>2|lag>>2|max_pitch>>1|maxperiod\+1))\];'
            $sized += [regex]::Matches($text, $pattern).Count
            $text = "#include <malloc.h>`n" + [regex]::Replace($text, $pattern, '$1$2 *$3 = ($2*)_alloca(sizeof($2) * ($4));')
        }
        [IO.File]::WriteAllText((Join-Path $cleanSrc "$n.c"), $text)
    }
    if ($sized -ne 5) { throw "RNNoise has $sized arrays of a size that is only known while it runs, and they were 5" }
    $cleanList = ($names | ForEach-Object { "`"$cleanSrc\$_.c`"" }) -join " "
    $cleanObj = Join-Path $tmpObj "cleanobj"
    New-Item -ItemType Directory -Path $cleanObj | Out-Null
    & cmd.exe /c "`"$vcvars`" && cl.exe /nologo /c /O2 /MT /W0 /DWIN32 /D_USE_MATH_DEFINES /D_CRT_SECURE_NO_WARNINGS -I`"$cleanDir\include`" -I`"$cleanSrc`" /Fo`"$cleanObj\\`" $cleanList"
    if ($LASTEXITCODE -ne 0) { throw "RNNoise C compilation failed ($LASTEXITCODE)" }

    $cmd2 = "`"$vcvars`" && cl.exe /nologo /LD /O2 /EHsc /MT /W3 /std:c++17 $defs $inc -I`"$cleanDir\include`" /Fo`"$tmpObj\\`" `"$root\scarlett_opus.cpp`" `"$tmpObj\*.obj`" `"$cleanObj\*.obj`" /Fe:`"$dllOut`" /link /IMPLIB:`"$tmpObj\scarlett_opus.lib`""
    & cmd.exe /c $cmd2
    if ($LASTEXITCODE -ne 0) { throw "scarlett_opus.dll link failed ($LASTEXITCODE)" }

    Copy-Item $dllOut $pluginCopy -Force

    $cmd3 = "`"$vcvars`" && cl.exe /nologo /O2 /EHsc /MT /W3 /std:c++17 /Fo`"$tmpObj\\`" `"$root\selfcheck_opus.cpp`" /Fe:`"$selfExe`""
    & cmd.exe /c $cmd3
    if ($LASTEXITCODE -ne 0) { throw "selfcheck_opus.exe build failed ($LASTEXITCODE)" }

    Push-Location $outDir
    try {
        & $selfExe
        if ($LASTEXITCODE -ne 0) { throw "selfcheck_opus.exe failed ($LASTEXITCODE)" }
    }
    finally {
        Pop-Location
    }
}
finally {
    if (Test-Path $tmpObj) { Remove-Item $tmpObj -Recurse -Force -ErrorAction SilentlyContinue }
}

Write-Host "Built & verified: $dllOut -> $pluginCopy ($([math]::Round((Get-Item $dllOut).Length / 1KB, 1)) KB)"

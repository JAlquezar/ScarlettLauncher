# Une el codigo real del plugin (SNET2 y EntitySync) con un servidor real, sobre un mundo inventado. No necesita el juego.
# Necesita el repo ScarlettServer al lado de ScarlettLauncher y plugins\scarlett_script.dll. Tarda unos dos minutos.
#   .\interop.ps1                                    los tres modos con perdida y retardo, y cambios de modo, cifrado, reparto y scripts en caliente
#   .\interop.ps1 -Mode all -Players 4 -Loss 10 -Delay 100
param([string]$Mode = '', [int]$Players = 4, [int]$Loss = 10, [int]$Delay = 100, [int]$Cars = 10, [int]$Peds = 6, [string[]]$Commands = @())
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$server = Join-Path $root '..\..\..\ScarlettServer\tests\InteropHost'
if (-not (Test-Path $server)) { throw "ScarlettServer was not found next to ScarlettLauncher: $server" }
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if ([string]::IsNullOrWhiteSpace($vsPath)) { throw 'MSVC C++ x64 toolset not found.' }
$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars64.bat'
$env:SCARLETT_PLUGINS = (Resolve-Path (Join-Path $root '..\..\plugins')).Path
$out = Join-Path $env:TEMP ('scarlett_interop_' + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Path $out -Force | Out-Null
try {
    & cmd.exe /c "`"$vcvars`" >nul && cl.exe /nologo /O2 /EHsc /MT /W4 /std:c++17 /Fo`"$out\\`" /Fe`"$out\world.exe`" `"$root\interop_world.cpp`" ws2_32.lib bcrypt.lib winmm.lib winhttp.lib"
    if ($LASTEXITCODE -ne 0) { throw "cl.exe exited with code $LASTEXITCODE" }
    & dotnet build $server -c Release --nologo -v q -o "$out\host"
    if ($LASTEXITCODE -ne 0) { throw 'The server host did not build.' }
    Copy-Item (Join-Path $env:SCARLETT_PLUGINS 'scarlett_script.dll') "$out\host"
    # Un elemento por ensayo. Se asigna dentro del if porque PowerShell deshace la lista exterior al devolverla.
    if ($Mode) { $runs = , (@($Mode, $Players, $Loss, $Delay, $Cars, $Peds) + $Commands) }
    else {
        $runs = @('vehicles', 4, 10, 100, 10, 6),
                @('traffic', 4, 10, 100, 10, 6),
                @('all', 4, 10, 100, 10, 6),
                @('all', 3, 3, 50, 14, 10, '@47 /entities off', '@62 /entities all'),
                @('vehicles', 4, 10, 100, 10, 6, '/cipher aes', '/netbatch on'),
                @('all', 4, 10, 100, 10, 6, '/netbatch on', '@50 /cipher aes', '@60 /netbatch off', '@75 /netbatch on'),
                @('vehicles', 4, 10, 100, 10, 6, '/clientscripts on', '/cipher aes', '/netbatch on'),
                @('all', 4, 5, 60, 10, 6, '/clientscripts on', '@50 /clientscripts off', '@62 /clientscripts on')
    }
    $jobs = foreach ($r in $runs) {
        $dir = Join-Path $out ([guid]::NewGuid().ToString('N').Substring(0, 6))
        New-Item -ItemType Directory -Path $dir | Out-Null
        $arguments = @("$out\host\InteropHost.dll", "$out\world.exe", $dir, $r[0], 'world') + $r[1..($r.Count - 1)]
        $line = ($arguments | ForEach-Object { "`"$_`"" }) -join ' '
        $p = Start-Process dotnet -ArgumentList $line -NoNewWindow -PassThru -RedirectStandardOutput "$dir\out.txt" -RedirectStandardError "$dir\err.txt"
        $null = $p.Handle  # sin esto PowerShell 5.1 no conserva el codigo de salida
        @{ Process = $p; Dir = $dir; Name = "$($r[0]): $($r[1]) players, $($r[2])% loss, $($r[3]) ms $($r[6..20] -join ' ')" }
    }
    $failed = 0
    foreach ($j in $jobs) {
        $j.Process.WaitForExit()
        Write-Host "== $($j.Name)"
        Get-Content "$($j.Dir)\out.txt", "$($j.Dir)\err.txt" | Where-Object { $_ -match '^(OK|FAIL|WORLD|SERVER)|^  native\d+: |PROBLEM|xception' } | Write-Host
        if ($j.Process.ExitCode -ne 0) { $failed++ }
    }
    if ($failed -gt 0) { throw "Interop: $failed runs failed" }
    Write-Host "Interop: $(@($jobs).Count) runs OK"
}
finally { Remove-Item $out -Recurse -Force -ErrorAction SilentlyContinue }

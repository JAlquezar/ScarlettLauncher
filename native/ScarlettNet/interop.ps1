# Une el codigo real del plugin (SNET2, EntitySync y LiveSync) con un servidor real, sobre un mundo inventado. No necesita el juego.
# Necesita el repo ScarlettServer al lado de ScarlettLauncher y plugins\scarlett_script.dll. Tarda unos dos minutos.
#   .\interop.ps1                                    el servidor tal como viene (default), los tres modos con perdida y retardo, y cambios de modo, cifrado, reparto y scripts en caliente
#   .\interop.ps1 -Mode all -Players 4 -Loss 10 -Delay 100
#   $env:SCARLETT_LOGS='D:\carpeta'                 guarda ahi el registro del mundo de cada jugador y del servidor, para tools\logs\cruzar.py
#   .\interop.ps1 -AtOnce 2 -Retry                   de dos en dos, y repite una vez lo que no llego a tiempo: asi corre en GitHub
param([string]$Mode = '', [int]$Players = 4, [int]$Loss = 10, [int]$Delay = 100, [int]$Cars = 10, [int]$Peds = 6, [string[]]$Commands = @(), [int]$AtOnce = 0, [switch]$Retry)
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
function Start-Run($r) {
    $dir = Join-Path $out ([guid]::NewGuid().ToString('N').Substring(0, 6))
    New-Item -ItemType Directory -Path $dir | Out-Null
    # 'live' usa su propio programa y el registro completo.
    $live = $r[0] -eq 'live'
    $program = if ($live) { 'live.exe' } else { 'world.exe' }
    $entities = if ($live) { 'all' } else { $r[0] }
    $arguments = @("$out\host\InteropHost.dll", "$out\$program", $dir, $entities, 'world') + $r[1..($r.Count - 1)]
    $line = ($arguments | ForEach-Object { "`"$_`"" }) -join ' '
    $p = Start-Process dotnet -ArgumentList $line -NoNewWindow -PassThru -RedirectStandardOutput "$dir\out.txt" -RedirectStandardError "$dir\err.txt"
    $null = $p.Handle  # sin esto PowerShell 5.1 no conserva el codigo de salida
    @{ Process = $p; Dir = $dir; Run = $r; Name = "$($r[0]): $($r[1]) players, $($r[2])% loss, $($r[3]) ms $($r[6..20] -join ' ')" }
}
function Get-Problems($j) {
    @(Get-Content "$($j.Dir)\out.txt", "$($j.Dir)\err.txt" | Where-Object { $_ -match '^FAIL|PROBLEM|xception' } | Select-Object -First 20 | ForEach-Object { $_.Trim() })
}
function Wait-Run($j) {
    $j.Process.WaitForExit()
    Write-Host "== $($j.Name)"
    Get-Content "$($j.Dir)\out.txt", "$($j.Dir)\err.txt" | Where-Object { $_ -match '^(OK|FAIL|WORLD|SERVER)|^  native\d+: |PROBLEM|xception' } | Write-Host
    $code = $j.Process.ExitCode
    # En GitHub el registro pide cuenta, y un aviso no: el aviso dice que ha fallado.
    if ($code -ne 0 -and $env:GITHUB_ACTIONS) { Write-Host "::notice title=interop (exit $code)::$($j.Name): $((Get-Problems $j) -join ' / ')" }
    return $code
}
try {
    foreach ($name in 'world', 'live') {
        & cmd.exe /c "`"$vcvars`" >nul && cl.exe /nologo /O2 /EHsc /MT /W4 /std:c++17 /bigobj /Fo`"$out\\`" /Fe`"$out\$name.exe`" `"$root\interop_$name.cpp`" ws2_32.lib bcrypt.lib winmm.lib winhttp.lib user32.lib"
        if ($LASTEXITCODE -ne 0) { throw "cl.exe exited with code $LASTEXITCODE" }
    }
    & dotnet build $server -c Release --nologo -v q -o "$out\host"
    if ($LASTEXITCODE -ne 0) { throw 'The server host did not build.' }
    Copy-Item (Join-Path $env:SCARLETT_PLUGINS 'scarlett_script.dll') "$out\host"
    # Un elemento por ensayo. Se asigna dentro del if porque PowerShell deshace la lista exterior al devolverla.
    if ($Mode) { $runs = , (@($Mode, $Players, $Loss, $Delay, $Cars, $Peds) + $Commands) }
    else {
        $runs = @('default', 4, 10, 100, 10, 6),
                @('vehicles', 4, 10, 100, 10, 6),
                @('traffic', 4, 10, 100, 10, 6),
                @('all', 4, 10, 100, 10, 6),
                @('all', 3, 3, 50, 14, 10, '@47 /entities off', '@62 /entities all'),
                @('vehicles', 4, 10, 100, 10, 6, '/cipher aes', '/netbatch on'),
                @('all', 4, 10, 100, 10, 6, '/netbatch on', '@50 /cipher aes', '@60 /netbatch off', '@75 /netbatch on'),
                @('vehicles', 4, 10, 100, 10, 6, '/clientscripts on', '/cipher aes', '/netbatch on'),
                @('all', 4, 5, 60, 10, 6, '/clientscripts on', '@50 /clientscripts off', '@62 /clientscripts on'),
                @('all', 4, 10, 100, 10, 6, '/fullsync on', '/cipher aes', '/netbatch on', '@50 /fullsync off', '@62 /fullsync on'),
                @('live', 3, 10, 100, 0, 0, '/fullsync on', '@40 /fullsync off', '@43 /fullsync on'),
                @('live', 3, 3, 40, 0, 0, '/fullsync on', '/cipher aes', '/netbatch on', '@40 /fullsync off', '@43 /fullsync on')
    }
    if ($AtOnce -le 0) { $AtOnce = $runs.Count }
    $failed = 0
    $again = @()
    for ($i = 0; $i -lt $runs.Count; $i += $AtOnce) {
        $jobs = foreach ($r in $runs[$i..([Math]::Min($i + $AtOnce, $runs.Count) - 1)]) { Start-Run $r }
        foreach ($j in $jobs) {
            $code = Wait-Run $j
            # 4, o una linea FAIL: algo no llego a tiempo o no quedo como debia. Un programa que se cae sin decir nada no se repite.
            if ($code -ne 0 -and $Retry -and ($code -eq 4 -or (Get-Problems $j) -match '^FAIL')) { $again += , $j }
            elseif ($code -ne 0) { $failed++ }
        }
    }
    # Con varios servidores a la vez, a uno le puede faltar maquina. Se repite una sola vez y a solas, y queda dicho aunque salga bien.
    foreach ($j in $again) {
        Write-Host "Once more, alone: $($j.Name)"
        $second = Wait-Run (Start-Run $j.Run)
        if ($second -ne 0) { $failed++ }
        elseif ($env:GITHUB_ACTIONS) { Write-Host "::warning title=interop, only right the second time::$($j.Name): $((Get-Problems $j) -join ' / ')" }
    }
    if ($failed -gt 0) { throw "Interop: $failed runs failed" }
    Write-Host "Interop: $($runs.Count) runs OK"
}
finally { Remove-Item $out -Recurse -Force -ErrorAction SilentlyContinue }

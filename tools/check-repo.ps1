# Reglas del repositorio que se comprueban en CI:
#  - ningun .cs de producto pasa de 400 lineas (tests excluidos)
#  - no hay artefactos de compilacion nativa versionados
#  - el plugin dice la misma version en todos sus textos: el launcher y el hub la leen de ellos
param([int]$MaxLines = 400)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$failures = @()
$tracked = @(git -C $root ls-files)
if ($LASTEXITCODE -ne 0) { throw 'git ls-files failed' }
foreach ($file in $tracked) {
    if ($file -match '\.(obj|pdb|ilk|exp)$') { $failures += "Compiled artifact is versioned: $file"; continue }
    if ($file -notmatch '\.cs$' -or $file -match '(^|/)tests/') { continue }
    $path = Join-Path $root $file
    if (-not (Test-Path -LiteralPath $path)) { continue }
    $count = [System.IO.File]::ReadAllLines($path).Length
    if ($count -gt $MaxLines) { $failures += "$file has $count lines (max $MaxLines)" }
}
$native = Join-Path $root 'native/ScarlettNet'
$said = @(Get-ChildItem -LiteralPath $native -File | Where-Object { $_.Extension -in '.cpp', '.h' -and $_.Name -notlike 'selfcheck*' } |
    Select-String -Pattern '"ScarlettNet(?:\.asi)? v(\d+\.\d+\.\d+)|kClientTag = "v(\d+\.\d+\.\d+)"' -AllMatches |
    ForEach-Object { $_.Matches } | ForEach-Object { $_.Groups[1].Value + $_.Groups[2].Value } | Sort-Object -Unique)
if ($said.Count -ne 1) { $failures += "ScarlettNet names more than one version of itself: $($said -join ', ')" }
if ($failures.Count -gt 0) {
    $failures | ForEach-Object { Write-Host "FAIL $_" }
    exit 1
}
Write-Host "Repository rules OK ($($tracked.Count) tracked files)"

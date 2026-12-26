# Compila ScarlettNui.exe, el proceso que dibuja las paginas de los recursos.
# La cabecera y el cargador de WebView2 (Microsoft, BSD-3-Clause) se descargan una vez, con version y huella fijas.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$outDir = Join-Path (Resolve-Path (Join-Path $root '..\..')) 'plugins'
New-Item -ItemType Directory -Path $outDir -Force | Out-Null
$version = '1.0.4443.33'
$sha = 'a570cb0767db31c525040c4f889aa32cedbd71ff92d5fc2e0e98b85f9530d44b'
$sdk = Join-Path $root "third_party\webview2-$version"
if (-not (Test-Path (Join-Path $sdk 'build\native\include\WebView2.h'))) {
    New-Item -ItemType Directory -Path (Split-Path $sdk) -Force | Out-Null
    $zip = "$sdk.zip"
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    Invoke-WebRequest -UseBasicParsing -Uri "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/$version/microsoft.web.webview2.$version.nupkg" -OutFile $zip
    if ((Get-FileHash $zip -Algorithm SHA256).Hash.ToLowerInvariant() -ne $sha) { Remove-Item $zip -Force; throw 'The WebView2 SDK that arrived is not the expected one.' }
    Expand-Archive -Path $zip -DestinationPath $sdk -Force
    Remove-Item $zip -Force
}
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if ([string]::IsNullOrWhiteSpace($vsPath)) { throw 'MSVC C++ x64 toolset not found.' }
$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars64.bat'
$obj = Join-Path $env:TEMP ('scarlett_nui_' + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Path $obj -Force | Out-Null
# C++20: las cabeceras de Windows usan corrutinas, y Visual Studio 2026 ya no acepta las de antes de esa norma.
try {
    & cmd.exe /c "`"$vcvars`" >nul && cl.exe /nologo /O2 /EHsc /MT /W4 /WX /std:c++20 /DUNICODE /D_UNICODE /external:W0 /external:I `"$sdk\build\native\include`" /Fo`"$obj\\`" /Fe`"$outDir\ScarlettNui.exe`" `"$root\ScarlettNui.cpp`" /link /SUBSYSTEM:WINDOWS `"$sdk\build\native\x64\WebView2LoaderStatic.lib`" windowsapp.lib d3d11.lib dxgi.lib shell32.lib shlwapi.lib user32.lib gdi32.lib advapi32.lib version.lib bcrypt.lib ole32.lib"
    if ($LASTEXITCODE -ne 0) { throw "cl.exe exited with code $LASTEXITCODE" }
}
finally { Remove-Item $obj -Recurse -Force -ErrorAction SilentlyContinue }
Write-Output "Built page host: $outDir\ScarlettNui.exe ($([math]::Round((Get-Item "$outDir\ScarlettNui.exe").Length / 1KB, 1)) KB)"

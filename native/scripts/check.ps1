param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Release')
$ErrorActionPreference = 'Stop'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$cmake = $null
$generator = @()
if (Test-Path -LiteralPath $vswhere) {
    $cmake = & $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' | Select-Object -First 1
    if (!$cmake) {
        $cmake = & $vswhere -latest -products '*' -version '[18.0,19.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' | Select-Object -First 1
        if ($cmake) { $generator = @('-G','Visual Studio 18 2026') }
    }
}
if (!$cmake) { $cmake = (Get-Command cmake.exe -ErrorAction Stop).Source }
$ctest = Join-Path (Split-Path -Parent $cmake) 'ctest.exe'
$preset = $Configuration.ToLowerInvariant()
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    & $cmake --preset win-x64 @generator
    if ($LASTEXITCODE) { throw 'Configuration failed.' }
    & $cmake --build --preset $preset
    if ($LASTEXITCODE) { throw 'Build failed.' }
    & $ctest --preset $preset --output-junit "$PWD/out/$Configuration.xml"
    if ($LASTEXITCODE) { throw 'CTest failed.' }
} finally {
    Pop-Location
}

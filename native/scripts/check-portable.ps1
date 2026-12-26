# No global input, screenshots or changes to the installed program.
param([ValidateSet('Lite','Standard')][string]$Edition='Lite')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/desktop-controls.ps1"
Add-Type -AssemblyName System.IO.Compression.FileSystem
$root = Split-Path -Parent $PSScriptRoot
$prefix = if ($Edition -eq 'Standard') { 'standard-' } else { '' }
$archive = "$root/out/VOFELO-native-$($prefix)preview-win-x64.zip"
& "$PSScriptRoot/check-package.ps1" -Archive $archive -Edition $Edition -VerifyBuild
$work = (New-Item -ItemType Directory -Path "$root/out/smoke-$([guid]::NewGuid())").FullName
$bundle = "$work/app"
[IO.Compression.ZipFile]::ExtractToDirectory($archive,$bundle)

$vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
$dumpbin = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe' | Select-Object -First 1
if (!$dumpbin) { throw 'MSVC dumpbin not found' }
$programs = @("$bundle/VOFELO.exe","$bundle/vofelo-js.exe")
if ($Edition -eq 'Standard') {
    $workers = @(Get-ChildItem -LiteralPath "$bundle/plugins" -Recurse -File -Filter worker.exe)
    if (!$workers.Count) { throw 'Missing native worker' }
    $programs += $workers.FullName
}
foreach ($file in $programs) {
    $table = & $dumpbin /nologo /dependents $file
    if ($LASTEXITCODE) { throw "Cannot inspect $file" }
    $imports = @($table | ForEach-Object { if ($_ -match '^\s+([\w.-]+\.dll)\s*$') { $Matches[1] } })
    if (!$imports.Count) { throw "No DLL imports found for $file" }
    $unexpected = @($imports | Where-Object { $_ -match '^(vcruntime|msvcp\d|msvcr\d|concrt\d|vcomp\d|mscoree|hostfxr|coreclr)' })
    if ($unexpected) { throw "Unexpected runtime imports in $file - $unexpected" }
    Write-Output "PASS $(Split-Path -Leaf $file) direct DLL imports ($($imports.Count))"
}

# Use a private profile and remove development tools from the child process search path.
$profileDir = New-Item -ItemType Directory -Path "$work/VOFELO-Test"
$settings = Get-Content -LiteralPath "$bundle/settings.defaults.json" -Raw -Encoding UTF8 | ConvertFrom-Json
foreach ($key in $settings.ShortcutEnabled.PSObject.Properties) { $key.Value = $false }
$settings | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath "$profileDir/settings.json" -Encoding UTF8
$hostClass = 'VOFELO.Native.Host'
if ([NativeCheck]::FindWindow($hostClass,'VOFELO Native Test') -ne [IntPtr]::Zero) { throw 'Isolated session in use' }
$start = [Diagnostics.ProcessStartInfo]::new("$bundle/VOFELO.exe",'--isolated --settings')
$start.UseShellExecute = $false
$start.WorkingDirectory = $bundle
$start.EnvironmentVariables['LOCALAPPDATA'] = $work
$start.EnvironmentVariables['PATH'] = "$env:SystemRoot\System32;$env:SystemRoot"
$app = [Diagnostics.Process]::Start($start)
$ownerId = 0
$window = [IntPtr]::Zero
try {
    Wait-NativeCondition {
        if ($app.HasExited) { throw "Early exit $($app.ExitCode)" }
        [NativeCheck]::WithControl($app.Id,320) -ne [IntPtr]::Zero
    } 'packaged settings'
    $window = [NativeCheck]::FindWindow($hostClass,'VOFELO Native Test')
    $null = [NativeCheck]::GetWindowThreadProcessId($window,[ref]$ownerId)
    if ($ownerId -ne $app.Id) { throw 'Unexpected isolated host' }
} finally {
    if (!$app.HasExited -and $ownerId -eq $app.Id) { [NativeCheck]::Post($window,16,0) }
    if (!$app.WaitForExit(5000)) { $app.Kill(); throw 'Packaged app did not exit cleanly' }
    $code = $app.ExitCode
    $app.Dispose()
}
if ($code) { throw "Packaged app exited with code $code" }
Write-Output "PASS $Edition extracted startup, settings window and exit"
if ($Edition -eq 'Standard') {
    Push-Location $work
    try {
        & "$root/out/build/win-x64/Release/services_check.exe" $bundle
        if ($LASTEXITCODE) { throw 'Packaged Paddle OCR failed' }
    } finally { Pop-Location }
    Write-Output 'PASS extracted Standard offline OCR'
}
$summary = "$Edition ZIP: $((Get-Item -LiteralPath $archive).Length) bytes, SHA-256 $((Get-FileHash -LiteralPath $archive).Hash)"
Write-Output $summary
if ($env:GITHUB_STEP_SUMMARY) { "- $summary" | Out-File -FilePath $env:GITHUB_STEP_SUMMARY -Encoding utf8 -Append }

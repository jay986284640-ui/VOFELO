# Interactive test. Restrict automation to a disposable Lite instance and restore the pointer.
param(
    [Parameter(ParameterSetName='Build')][ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [Parameter(Mandatory,ParameterSetName='Package')][string]$LiteDirectory
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if ($LiteDirectory) {
    $bin = Join-Path $root 'tools'
    $appDirectory = $LiteDirectory
    $defaults = Join-Path $LiteDirectory 'settings.defaults.json'
} else {
    $bin = Join-Path $root "out/build/win-x64/$Configuration"
    $appDirectory = $bin
    $defaults = Join-Path $root 'assets/settings.defaults.json'
}
if (!(Test-Path -LiteralPath "$bin/monitors_check.exe")) { throw 'Build the selected configuration with scripts/check.ps1 first.' }
$work = New-Item -ItemType Directory -Path (Join-Path $root ("out/dual-" + [guid]::NewGuid()))
$exe = Join-Path $work.FullName 'VOFELO.exe'
Copy-Item -LiteralPath "$appDirectory/VOFELO.exe" -Destination $exe
$settings = Get-Content -LiteralPath $defaults -Raw -Encoding UTF8 | ConvertFrom-Json
foreach ($key in $settings.ShortcutEnabled.PSObject.Properties) { $key.Value = $false }
$settings | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath "$work/settings.defaults.json" -Encoding UTF8
$start = [Diagnostics.ProcessStartInfo]::new($exe,'--isolated')
$start.UseShellExecute = $false
$start.EnvironmentVariables['LOCALAPPDATA'] = $work.FullName
$existing = $null
if ([Threading.Mutex]::TryOpenExisting('Local\VOFELO.Native.Test',[ref]$existing)) {
    $existing.Dispose()
    throw 'Isolated session already open.'
}
$app = [Diagnostics.Process]::Start($start)
try {
    & "$bin/monitors_check.exe" $app.Id
    if ($LASTEXITCODE) { throw "Monitor test failed ($LASTEXITCODE)" }
} finally {
    if (!$app.WaitForExit(5000)) {
        $app.Kill()
        throw 'Isolated test instance failed to exit.'
    }
    $app.Dispose()
}

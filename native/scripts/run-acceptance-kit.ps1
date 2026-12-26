# Extract the kit into a new writable directory and run run.ps1 from Windows PowerShell.
# The network check is read-only. The default mode also permits a local rehearsal.
[CmdletBinding(DefaultParameterSetName='Run')]
param(
    [Parameter(ParameterSetName='Run')][switch]$RequireOffline,
    [Parameter(ParameterSetName='Run')][switch]$DisplayChecks,
    [Parameter(Mandatory,ParameterSetName='Verify')][switch]$VerifyOnly,
    [Parameter(Mandatory,ParameterSetName='Inspect')][switch]$PreflightOnly
)
$ErrorActionPreference = 'Stop'
$kit = $PSScriptRoot
$hashes = Get-Content -LiteralPath "$kit/files.json" -Raw -Encoding UTF8 | ConvertFrom-Json
$required = @('run.ps1','tools/services_check.exe','tools/toolbar_check.exe',
    'tools/appearance_check.exe','tools/monitors_check.exe','scripts/check-monitors.ps1',
    'scripts/check-desktop.ps1','scripts/check-editions.ps1','scripts/desktop-controls.ps1','scripts/check-package.ps1',
    'out/VOFELO-native-preview-win-x64.zip','out/VOFELO-native-standard-preview-win-x64.zip')
foreach ($file in $required) {
    if ((Get-FileHash -LiteralPath (Join-Path $kit $file)).Hash -ne $hashes.$file) {
        throw "Kit integrity check failed for $file"
    }
}
Write-Output 'PASS both packages, helper scripts and verification binaries match the kit manifest'
if ($VerifyOnly) { return }
function Get-DisplayEnvironment {
    $json = & "$kit/tools/monitors_check.exe" --environment
    if ($LASTEXITCODE) { throw 'Display query failed.' }
    $display = $json | ConvertFrom-Json
    if (!$display.screens.Count) { throw 'Missing display information.' }
    $scales = @($display.screens | Select-Object -ExpandProperty dpi -Unique)
    $display | Add-Member -NotePropertyName mixedDpi -NotePropertyValue ($scales.Count -gt 1)
    return $display
}
$display = Get-DisplayEnvironment
if ($PreflightOnly) {
    [ordered]@{
        display=$display
        networkAvailable=[Net.NetworkInformation.NetworkInterface]::GetIsNetworkAvailable()
        applicationRunning=[bool](Get-Process -Name VOFELO -ErrorAction SilentlyContinue)
    } | ConvertTo-Json -Depth 5
    return
}
function Test-OfflineEnvironment {
    $available = [Net.NetworkInformation.NetworkInterface]::GetIsNetworkAvailable()
    if ($RequireOffline -and $available) { throw 'An active network was detected. No system settings were changed.' }
    return $available
}
$run = New-Item -ItemType Directory -Path "$kit/out/run-$([guid]::NewGuid())"
$report = [ordered]@{
    scope = if ($DisplayChecks) { 'display' } else { 'editions' }
    startedUtc=[datetime]::UtcNow.ToString('o')
    windowsBuild=[Environment]::OSVersion.Version.ToString()
    networkAvailable=[Net.NetworkInformation.NetworkInterface]::GetIsNetworkAvailable()
    requiredOffline=[bool]$RequireOffline
    display=$display
    packages=@($hashes.PSObject.Properties | Where-Object Name -like 'out/*.zip' | ForEach-Object { $_.Value })
    completed=@()
    skipped=@()
    currentStep='preconditions'
    status='failed'
}
function Write-CheckResult {
    process {
        if ($_ -like 'SKIP *') { $report.skipped += $_ }
        Write-Output $_
    }
}
function Invoke-KitCheck {
    param([string]$Name, [string]$Command, [string[]]$Options)
    $report.currentStep = $Name
    $null = Test-OfflineEnvironment
    if ($Command.EndsWith('.ps1')) {
        & "$PSHOME/powershell.exe" -NoProfile -ExecutionPolicy Bypass -File $Command @Options | Write-CheckResult
    } else {
        & $Command @Options | Write-CheckResult
    }
    if ($LASTEXITCODE) { throw "Failed $Name ($LASTEXITCODE)" }
    $report.completed += $Name
}
Push-Location $run.FullName
try {
    $null = Test-OfflineEnvironment
    if ($DisplayChecks) {
        # Reuse the Lite JavaScript host for the local translation fixtures.
        $report.currentStep = 'prepare Lite'
        $archive = "$kit/out/VOFELO-native-preview-win-x64.zip"
        & "$kit/scripts/check-package.ps1" -Archive $archive -Edition Lite
        $lite = Join-Path $run.FullName 'Lite'
        [IO.Compression.ZipFile]::ExtractToDirectory($archive, $lite)
        Copy-Item -LiteralPath "$kit/tools/appearance_check.exe" -Destination $lite
        if ($display.highContrast) {
            Invoke-KitCheck 'System high contrast, nine locales' "$lite/appearance_check.exe" @('--high-contrast')
        } else {
            Invoke-KitCheck 'Light and dark, nine locales' "$lite/appearance_check.exe"
            'SKIP system high contrast is not active' | Write-CheckResult
        }
        if ($display.sharedEdge) {
            Invoke-KitCheck 'Extended desktop' "$kit/scripts/check-monitors.ps1" @('-LiteDirectory',$lite)
            if (!$display.mixedDpi) { 'SKIP mixed DPI requires different display scales' | Write-CheckResult }
        } else {
            'SKIP extended desktop requires two displays with a shared edge of at least 300 pixels' | Write-CheckResult
        }
    } else {
        if (Get-Process -Name VOFELO -ErrorAction SilentlyContinue) { throw 'Exit VOFELO before the edition checks.' }
        Invoke-KitCheck 'Default keys and edition switches' "$kit/scripts/check-editions.ps1" @('-CheckDefaults')
        Invoke-KitCheck 'Lite desktop' "$kit/scripts/check-desktop.ps1" @('-PackagedOnly')
        Invoke-KitCheck 'Standard services and OCR' "$kit/scripts/check-desktop.ps1" @('-PackagedOnly','-Standard')
    }
    Invoke-KitCheck 'Toolbar matrix' "$kit/tools/toolbar_check.exe" @('--matrix')
    Invoke-KitCheck 'Toolbar desktop' "$kit/tools/toolbar_check.exe"
    $report.currentStep = 'final environment check'
    $null = Test-OfflineEnvironment
    if ($DisplayChecks) {
        $finalDisplay = Get-DisplayEnvironment
        if (($display | ConvertTo-Json -Depth 5) -cne ($finalDisplay | ConvertTo-Json -Depth 5)) {
            throw 'Display configuration changed during the checks. Repeat with a stable layout.'
        }
    }
    $report.currentStep = $null
    $report.status = if ($report.skipped.Count) { 'completed-with-skips' } else { 'passed' }
} finally {
    Pop-Location
    $report | ConvertTo-Json -Depth 5 | Set-Content -Encoding UTF8 -LiteralPath "$run/report.json"
    Write-Output "Report $run/report.json"
}

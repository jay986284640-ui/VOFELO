
param(
    [ValidateSet('Regression','Desktop')][string]$Suite = 'Regression',
    [string]$Case,
    [string]$CandidateDirectory = 'dist',
    [switch]$NoBuild,
    [ValidateSet('All','Scenarios','Packages','Core')][string]$DesktopGroup = 'All',
    [ValidateSet('L1','L2','L3')][string]$Level,
    [switch]$ListCases
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = Split-Path -Parent $PSScriptRoot
if ($Level) {
    foreach ($option in 'Suite','Case','DesktopGroup') {
        if ($PSBoundParameters.ContainsKey($option)) { throw "Cannot combine -Level with -$option." }
    }
    & $PSCommandPath -Suite Regression -NoBuild:$NoBuild -ListCases:$ListCases
    if ($Level -ne 'L1') {
        # Regression builds the entire solution, including the desktop runner.
        $group = if ($Level -eq 'L2') { 'Core' } else { 'All' }
        & $PSCommandPath -Suite Desktop -DesktopGroup $group -NoBuild -CandidateDirectory $CandidateDirectory -ListCases:$ListCases
    }
    return
}
$report = Join-Path $root "artifacts/test-results/$Suite"
$results = [System.Collections.Generic.List[object]]::new()
$icons = 'tests/IconChecks'
$cases = [ordered]@{}
if ($Suite -eq 'Regression') {
    $cases['storage'] = @('tests/StorageChecks')
    $cases['theme'] = @($icons, '--theme')
    $cases['capture-pixels'] = @('tests/CaptureChecks')
    $cases['scroll-stitch'] = @($icons, '--long-capture')
    $cases['developer'] = @($icons, '--developer')
} else {
    $cases['capture-editor'] = @($icons)
    $cases['capture-hints'] = @($icons, '--capture-hints')
    $cases['selection-escape'] = @($icons, '--selection-escape')
    $cases['delay-picker'] = @($icons, '--delay-picker')
    $cases['delayed-capture'] = @($icons, '--delayed-capture')
    $cases['delayed-scroll'] = @($icons, '--delayed-auto-scroll')
    $cases['delayed-l-scroll'] = @($icons, '--delayed-l-scroll')
    $cases['crop'] = @($icons, '--crop')
    $cases['long-outline'] = @($icons, '--long-outline')
    $cases['auto-scroll'] = @($icons, '--auto-scroll')
    $cases['fullscreen-auto-scroll'] = @($icons, '--fullscreen-auto-scroll')
    $cases['pin-scale'] = @($icons, '--pin-scale')
    $cases['tooltip'] = @($icons, '--tooltip')
    $cases['popup-focus'] = @($icons, '--popup-focus')
    $cases['translation-monitors'] = @($icons, '--translation-monitors')
    $cases['ocr-monitors'] = @($icons, '--ocr-monitors')
    $cases['plugin-drag'] = @($icons, '--plugin-drag')
    $cases['services-page'] = @($icons, '--services-page')
    $cases['ocr-plugins'] = @($icons, '--ocr-plugins')
    $cases['speech-window'] = @($icons, '--speech-window')
    $cases['recording'] = @($icons, '--recording')
    $cases['recording-limits'] = @($icons, '--recording-limits')
    $cases['candidate-standard'] = @($icons, '--candidate', 'standard', 'VOFELO-win-x64.zip')
    $cases['candidate-offline'] = @($icons, '--candidate', 'offline', 'VOFELO-win-x64-ecdict.zip')
    $cases['candidate-lite'] = @($icons, '--candidate', 'lite', 'VOFELO-win-x64-lite.zip')
}
if ($Case -and -not $cases.Contains($Case)) { throw "Unknown case '$Case'. Available: $($cases.Keys -join ', ')" }
if ($DesktopGroup -ne 'All') {
    if ($Suite -ne 'Desktop' -or $Case) { throw 'Use -DesktopGroup only with -Suite Desktop and without -Case.' }
    foreach ($id in @($cases.Keys)) {
        if ($DesktopGroup -eq 'Core') {
            if ($id -notin @('capture-editor','selection-escape','crop','auto-scroll','translation-monitors',
                'ocr-monitors','ocr-plugins','services-page','recording')) { $cases.Remove($id) }
        } elseif (($id -like 'candidate-*') -ne ($DesktopGroup -eq 'Packages')) { $cases.Remove($id) }
    }
    if (!$cases.Count) { throw "Empty desktop group: $DesktopGroup" }
}
if ($ListCases) {
    $cases.Keys | Where-Object { !$Case -or $_ -eq $Case }
    return
}
New-Item -ItemType Directory -Force $report | Out-Null

function Run-Logged([string]$Log, [string[]]$Arguments) {
    & dotnet @Arguments 2>&1 | Tee-Object -FilePath $Log | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "dotnet exited with $LASTEXITCODE. See $Log." }
}

function Invoke-DesktopCase([string]$Id, [string[]]$Arguments, [int]$TimeoutSeconds) {
    $process = [Diagnostics.Process]::new()
    $process.StartInfo.FileName = (Get-Command dotnet.exe).Source
    $process.StartInfo.WorkingDirectory = $root
    $process.StartInfo.UseShellExecute = $false
    $process.StartInfo.CreateNoWindow = $true
    $process.StartInfo.RedirectStandardOutput = $true
    $process.StartInfo.RedirectStandardError = $true
    # Only DLL paths, switches, temporary directories and edition names are passed here.
    $process.StartInfo.Arguments = ($Arguments | ForEach-Object { '"' + $_ + '"' }) -join ' '
    $log = Join-Path $report "$Id.log"
    try {
        [void]$process.Start()
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        $timedOut = !$process.WaitForExit($TimeoutSeconds * 1000)
        if ($timedOut) {
            Save-FailureScreenshot (Join-Path $report "$Id.png")
            if (!$process.HasExited) {
                if ($PSVersionTable.PSVersion.Major -ge 7) { $process.Kill($true) }
                else { & taskkill.exe /PID $process.Id /T /F | Out-Host }
            }
            if (!$process.WaitForExit(5000)) { throw "Could not terminate $Id after timeout" }
        }
        $lines = foreach ($stream in @($stdout,$stderr)) {
            if ($stream.Wait(2000)) { $stream.Result.TrimEnd() }
        }
        $lines | Tee-Object -FilePath $log | Out-Host
        if ($timedOut) { throw "$Id exceeded $TimeoutSeconds seconds. See $log." }
        if ($process.ExitCode -ne 0) { throw "dotnet exited with $($process.ExitCode). See $log." }
    } finally { $process.Dispose() }
}

function Test-Desktop {
    if (-not [Environment]::UserInteractive) { throw 'Desktop unavailable: a signed-in, unlocked Windows session is required.' }
    Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class VofeloInputDesktop {
    [DllImport("user32.dll")] public static extern IntPtr OpenInputDesktop(uint flags, bool inherit, uint access);
    [DllImport("user32.dll")] public static extern bool CloseDesktop(IntPtr desktop);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    public static extern bool GetUserObjectInformation(IntPtr handle, int index, System.Text.StringBuilder value, int length, out int needed);
}
'@
    $handle = [VofeloInputDesktop]::OpenInputDesktop(0, $false, 1)
    if ($handle -eq [IntPtr]::Zero) { throw 'Desktop unavailable: Windows denied access to the input desktop.' }
    try {
        $name = [Text.StringBuilder]::new(256)
        $needed = 0
        $read = [VofeloInputDesktop]::GetUserObjectInformation($handle, 2, $name, 512, [ref]$needed)
        if (-not $read -or $name.ToString() -ne 'Default') { throw 'Desktop unavailable: the default desktop must be unlocked.' }
    } finally { [void][VofeloInputDesktop]::CloseDesktop($handle) }
    if (Get-Process -Name VOFELO -ErrorAction SilentlyContinue) { throw 'Desktop unavailable: exit the running VOFELO instance first.' }
}

function Save-FailureScreenshot([string]$Path) {
    if (Test-Path -LiteralPath $Path) { return }
    try {
        Add-Type -AssemblyName System.Windows.Forms
        $bounds = [Windows.Forms.Screen]::FromPoint([Windows.Forms.Cursor]::Position).Bounds
        $image = [Drawing.Bitmap]::new($bounds.Width, $bounds.Height)
        try {
            $graphics = [Drawing.Graphics]::FromImage($image)
            try {
                $graphics.CopyFromScreen($bounds.Location, [Drawing.Point]::Empty, $bounds.Size)
                $image.Save($Path, [Drawing.Imaging.ImageFormat]::Png)
            } finally { $graphics.Dispose() }
        } finally { $image.Dispose() }
    } catch { Write-Warning "Could not capture the failure desktop: $($_.Exception.Message)" }
}

Push-Location $root
try {
    if ($Suite -eq 'Desktop') {
        try { Test-Desktop }
        catch {
            $_.Exception.Message | Set-Content (Join-Path $report 'environment.txt')
            throw
        }
    }
    $target = if ($Suite -eq 'Desktop') { $icons } else { 'VOFELO.slnx' }
    if (-not $NoBuild) { Run-Logged (Join-Path $report 'build.log') @('build',$target,'-c','Release') }
    if ($Suite -eq 'Desktop') {
        $runner = (Resolve-Path "$icons/bin/Release/net10.0-windows/IconChecks.dll").Path
        Add-Type -AssemblyName System.IO.Compression.FileSystem
    }
    foreach ($id in $cases.Keys) {
        if ($Case -and $Case -ne $id) { continue }
        Write-Host "=== $id ==="
        $repro = "./scripts/test.ps1 -Suite $Suite -Case $id"
        if ($id -like 'candidate-*') { $repro += " -CandidateDirectory '$CandidateDirectory'" }
        $watch = [Diagnostics.Stopwatch]::StartNew()
        $status = 'passed'
        $message = $null
        $unpacked = $null
        try {
            foreach ($old in @("$id.png", "$id-steps.log")) {
                $oldPath = Join-Path $report $old
                if (Test-Path -LiteralPath $oldPath) { Remove-Item -LiteralPath $oldPath }
            }
            $project, $arguments = $cases[$id]
            # Launch the built test directly, retaining process isolation for WPF.
            if ($Suite -eq 'Desktop') { $run = @($runner) }
            else { $run = @('run','--project',$project,'-c','Release','--no-build','--') }
            if ($id -like 'candidate-*') {
                $archive = Join-Path $CandidateDirectory $arguments[2]
                $unpacked = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) "vofelo-candidate-$([guid]::NewGuid())")
                [IO.Compression.ZipFile]::ExtractToDirectory((Resolve-Path -LiteralPath $archive).Path, $unpacked.FullName)
                $env:VOFELO_TEST_SCREENSHOT = Join-Path $report "$id.png"
                $env:VOFELO_TEST_STEP_LOG = Join-Path $report "$id-steps.log"
                $run += @('--candidate',$unpacked.FullName,$arguments[1])
            } elseif ($arguments) {
                $run += @($arguments)
            }
            if ($Suite -eq 'Desktop') {
                # recording-limits verifies a real five-minute MP4 plus finalization.
                $limit = if ($id -eq 'recording-limits') { 360 } elseif ($id -like 'candidate-*') { 300 } else { 120 }
                Invoke-DesktopCase $id $run $limit
            } else { Run-Logged (Join-Path $report "$id.log") $run }
        } catch {
            $status = 'failed'
            $message = $_.Exception.Message
            Write-Host "FAIL $id - $message"
            Write-Host "Reproduce with $repro"
            if ($Suite -eq 'Desktop') { Save-FailureScreenshot (Join-Path $report "$id.png") }
        } finally {
            if ($unpacked) {
                try { $unpacked.Delete($true) }
                catch {
                    $status = 'failed'
                    $message += " Cleanup failed: $($_.Exception.Message)"
                    Write-Warning $message
                }
            }
            Write-Host "$id $status ($($watch.ElapsedMilliseconds) ms)"
            $results.Add([ordered]@{case=$id;status=$status;durationMs=$watch.ElapsedMilliseconds;error=$message;reproduce=$repro})
            ConvertTo-Json -InputObject @($results.ToArray()) -Depth 4 | Set-Content (Join-Path $report 'summary.json')
        }
    }
} finally { Pop-Location }
if ($results | Where-Object status -eq 'failed') { throw "$Suite has failing cases. See $report." }

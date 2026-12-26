# Interactive only. Launch a local test page in a disposable profile, never a personal browser window.
param([ValidateSet('Release','Debug')][string]$Configuration='Release',
      [ValidateSet('Chrome','Edge')][string]$Browser='Chrome')
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$exe=Join-Path $root "out/build/win-x64/$Configuration/pin_scroll_check.exe"
if (!(Test-Path -LiteralPath $exe)) {throw 'Build pin_scroll_check first'}
$relative=if ($Browser -eq 'Chrome') { 'Google/Chrome/Application/chrome.exe' } else { 'Microsoft/Edge/Application/msedge.exe' }
$program=@($env:ProgramFiles,${env:ProgramFiles(x86)}) | ForEach-Object { Join-Path $_ $relative } |
    Where-Object {Test-Path -LiteralPath $_} | Select-Object -First 1
if (!$program) {throw "Browser unavailable: $Browser"}
$token='vofelo-'+[guid]::NewGuid()
$out=(Resolve-Path -LiteralPath "$root/out").ProviderPath
$work=New-Item -ItemType Directory -Path (Join-Path $out $token)
$file=Join-Path $work.FullName 'test.html'
$fixture=Get-Content -Raw -Encoding UTF8 -LiteralPath "$root/tests/scenarios/scroll.html"
$fixture.Replace('TEST_TOKEN',$token) | Set-Content -LiteralPath $file -Encoding UTF8
$url=([uri]$file).AbsoluteUri
$argsLine='--user-data-dir="'+$work.FullName+'\profile" --no-first-run --no-default-browser-check --disable-background-networking --disable-sync --disable-extensions --window-size=780,700 --window-position=60,90 --app="'+$url+'"'
$start=[Diagnostics.ProcessStartInfo]::new($program,$argsLine)
$start.UseShellExecute=$false
$app=[Diagnostics.Process]::Start($start)
try {
    & $exe --browser $app.Id $token
    if ($LASTEXITCODE) { throw "Browser scroll check failed ($LASTEXITCODE)" }
} finally {
    $app.Refresh()
    if (!$app.HasExited) {
        $null=$app.CloseMainWindow()
        if (!$app.WaitForExit(5000)) { $app.Kill(); $app.WaitForExit() }
    }
    $app.Dispose()
    # Remove only this run's disposable profile, after the owning browser has exited.
    $resolved=(Resolve-Path -LiteralPath $work.FullName).ProviderPath
    if ($resolved -ne (Join-Path $out $token) -or
        ((Get-Item -LiteralPath $resolved).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Unexpected browser test directory'
    }
    Remove-Item -LiteralPath $resolved -Recurse -Force
}

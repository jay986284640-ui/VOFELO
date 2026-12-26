param(
    [Parameter(Mandatory=$true)][string]$Archive,
    [Parameter(Mandatory=$true)][ValidateSet('Lite','Standard')][string]$Edition,
    [string]$PluginDirectory,
    [switch]$VerifyBuild
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$file = Get-Item -LiteralPath $Archive
$zip = [IO.Compression.ZipFile]::OpenRead($file.FullName)
try {
    function Get-EntryHash($Entry) {
        if (!$Entry) { throw 'Missing archive entry' }
        $stream = $Entry.Open()
        try { return (Get-FileHash -InputStream $stream -Algorithm SHA256).Hash }
        finally { $stream.Dispose() }
    }
    function Test-PluginContents([string]$Prefix,[string]$Path) {
        $expected = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
        foreach ($member in $zip.Entries) {
            if ($member.FullName.StartsWith($Prefix,[StringComparison]::Ordinal) -and
                !$expected.Add($member.FullName.Substring($Prefix.Length))) { throw "Repeated file in $Prefix" }
        }
        $plugin = [IO.Compression.ZipFile]::OpenRead($Path)
        try {
            foreach ($entry in $plugin.Entries) {
                $name = $entry.FullName
                if (!$expected.Remove($name) -or
                    (Get-EntryHash $entry) -ne (Get-EntryHash $zip.GetEntry($Prefix+$name))) {
                    throw "Different standalone plugin content: $Prefix$name"
                }
            }
            if ($expected.Count) { throw "Incomplete plugin: $Prefix" }
        } finally { $plugin.Dispose() }
    }
    function Read-ArchiveJson([string]$Name) {
        $entry = $zip.GetEntry($Name)
        if (!$entry) { throw "Missing $Name" }
        $reader = [IO.StreamReader]::new($entry.Open(),[Text.Encoding]::UTF8,$true)
        try { return ($reader.ReadToEnd() | ConvertFrom-Json) }
        finally { $reader.Dispose() }
    }
    foreach($name in @('VOFELO.exe','vofelo-js.exe','NOTICE.txt','settings.defaults.json')) {
        if($zip.GetEntry($name).Length -le 0) { throw "Missing $name" }
    }
    if ($VerifyBuild) {
        # Only packaging needs a source tree. Older packages can still be tested on their own.
        $root = Split-Path -Parent $PSScriptRoot
        $build = Join-Path $root 'out/build/win-x64'
        foreach ($name in 'VOFELO.exe','vofelo-js.exe','NOTICE.txt') {
            $path = if ($name -eq 'NOTICE.txt') { "$root/assets/$name" } else { "$build/Release/$name" }
            if ((Get-EntryHash $zip.GetEntry($name)) -ne (Get-FileHash -LiteralPath $path).Hash) {
                throw "Archive differs from build: $name"
            }
        }
        $notice = (Get-Content -LiteralPath "$root/assets/NOTICE.txt" -Raw -Encoding UTF8) -replace '\s+', ' '
        foreach ($path in "$build/_deps/quickjs-src/LICENSE","$build/_deps/miniz-src/LICENSE","$root/assets/fluent/LICENSE.txt") {
            $license = (Get-Content -LiteralPath $path -Raw -Encoding UTF8).Trim() -replace '\s+', ' '
            if (!$license -or !$notice.Contains($license)) { throw "Missing or incomplete notice for $path" }
        }
        Write-Output 'PASS application binaries and full QuickJS-NG, miniz and Fluent notices'
    }
    $defaults = Read-ArchiveJson 'settings.defaults.json'
    $flags = @($defaults.ShortcutEnabled.PSObject.Properties | ForEach-Object { $_.Value })
    $standard = $Edition -eq 'Standard'
    if ($flags.Count -ne 4 -or !$flags[0] -or !$flags[3] -or $flags[1] -ne $standard -or $flags[2] -ne $standard -or
        $defaults.DelayedCaptureSeconds -ne 3) { throw "Incorrect $Edition shortcuts" }
    if (!$standard) {
        if ($file.Length -ge 10000000 -or $zip.Entries.Count -ne 4) { throw 'Lite contents or size invalid' }
    } else {
        $catalog = Read-ArchiveJson 'services.defaults.json'
        $keys = @($catalog.instances | ForEach-Object { $_.key })
        if (($keys -join ',') -ne 'google,deepseek,anki,volcengine,paddle') { throw 'Unexpected services' }
        foreach ($item in $catalog.instances) {
            if (!$item.bundled -or $item.config -ne '{}' -or $item.enabled -ne ($item.key -ne 'anki')) {
                throw 'Unexpected defaults or credentials'
            }
            $prefix = "plugins/$($item.id)/$($item.version)/"
            $manifest = Read-ArchiveJson ($prefix+'plugin.json')
            if ($manifest.id -ne $item.id -or $manifest.version -ne $item.version -or
                !$zip.GetEntry($prefix+$manifest.entry)) { throw 'Invalid plugin entry' }
            foreach ($dependency in $manifest.dependencies.private) {
                if (!$zip.GetEntry($prefix+$dependency)) { throw 'Missing private dependency' }
            }
            if ($zip.GetEntry($prefix+'LICENSE').Length -le 0) { throw "Missing license for $($item.id)" }
            if ($item.key -eq 'paddle') {
                $lock = Read-ArchiveJson ($prefix+'licenses/paddle.json')
                if (!$lock.licenses.Count) { throw 'Missing engine license list' }
                foreach ($license in $lock.licenses) {
                    if ((Get-EntryHash $zip.GetEntry($prefix+'licenses/'+$license.file)) -ne $license.sha256) {
                        throw "Incorrect license: $($license.file)"
                    }
                }
            }
            if ($PluginDirectory) {
                $source = Join-Path $PluginDirectory "$($item.id)-$($item.version).vofplugin"
                $pins = Get-Content -Raw -Encoding UTF8 -LiteralPath "$PSScriptRoot/../packaging/plugins.json" | ConvertFrom-Json
                $expected = @($pins.plugins | Where-Object { $_.id -ceq $item.id -and $_.version -ceq $item.version })
                if ($expected.Count -ne 1 -or (Get-FileHash -LiteralPath $source).Hash -ne $expected[0].sha256) {
                    throw "Plugin does not match release lock: $($item.id)"
                }
                Test-PluginContents $prefix $source
            }
        }
    }
    $total = ($zip.Entries | Measure-Object -Property Length -Sum).Sum
    Write-Output "$Edition validated. ZIP $($file.Length) bytes, expanded $total bytes."
} finally { $zip.Dispose() }

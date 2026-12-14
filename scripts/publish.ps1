param([ValidateSet('win-x64','win-x86')][string]$Runtime = 'win-x64',
      [string]$OutputDirectory,
      [string]$PluginCache,
      [switch]$Offline,
      [switch]$Lite)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if ($Offline -and $Lite) { throw 'Choose either -Lite or -Offline.' }
$packageName = if($Lite){"VOFELO-$Runtime-lite"}elseif($Offline){"VOFELO-$Runtime-ecdict"}else{"VOFELO-$Runtime"}
$destination = if($OutputDirectory){[IO.Path]::GetFullPath($OutputDirectory)}else{Join-Path $root "dist/$packageName"}
$cache = if($PluginCache){[IO.Path]::GetFullPath($PluginCache)}else{Join-Path $root 'artifacts/plugin-cache'}
if (Test-Path $destination) { throw "输出目录已存在，请先移走旧目录：$destination" }
dotnet publish "$root/src/VOFELO/VOFELO.csproj" -c Release -r $Runtime --self-contained true -p:PublishSingleFile=true -p:IncludeNativeLibrariesForSelfExtract=true -p:EnableCompressionInSingleFile=true -p:PublishReadyToRun=false -p:DebugType=None -p:DebugSymbols=false -o $destination
if ($LASTEXITCODE -ne 0) { throw '发布失败' }
$readme = Get-Content -LiteralPath "$root/README.md" -Encoding UTF8
$readme = $readme -replace '<br><a href="docs/demos/[^"]+"><img [^>]+></a>', ''
$readme = $readme -replace '\(docs/development\.md\)', '(https://github.com/jay986284640-ui/VOFELO/blob/main/docs/development.md)'
Set-Content -LiteralPath (Join-Path $destination 'README.md') -Value $readme -Encoding UTF8
$docs=New-Item -ItemType Directory -Force (Join-Path $destination 'docs')
Copy-Item "$root/docs/user-guide.md" $docs.FullName
Copy-Item "$root/docs/anki-setup.md" $docs.FullName
Copy-Item "$root/docs/plugin-development.md" $docs.FullName
Copy-Item "$root/THIRD-PARTY-NOTICES.txt" $destination -Force
if ($Lite) {
    if ((Test-Path -LiteralPath "$destination/plugins") -or
        (Get-ChildItem -LiteralPath $destination -Recurse -File |
            Where-Object { $_.Extension -eq '.potext' -or $_.Name -in 'plugin-services.json','settings.json' })) {
        throw 'Unexpected plugin or user configuration in Lite package.'
    }
    Copy-Item -LiteralPath "$PSScriptRoot/settings-lite.json" -Destination "$destination/settings.json"
} else {
    & "$PSScriptRoot/include-plugins.ps1" -Destination $destination -Runtime $Runtime -Cache $cache -Offline:$Offline
}
Get-ChildItem -LiteralPath $destination -Filter '*.pdb' -File -Recurse | Remove-Item -Force
Compress-Archive -Path "$destination/*" -DestinationPath "$destination.zip"
Get-Item "$destination.zip" | Select-Object FullName,Length

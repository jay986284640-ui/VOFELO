param([ValidateSet('win-x64','win-x86')][string]$Runtime = 'win-x64')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$destination = Join-Path $root "dist/VOFELO-$Runtime"
if (Test-Path $destination) { throw "输出目录已存在，请先移走旧目录：$destination" }
dotnet publish "$root/src/VOFELO/VOFELO.csproj" -c Release -r $Runtime --self-contained true -p:PublishSingleFile=true -p:IncludeNativeLibrariesForSelfExtract=true -p:EnableCompressionInSingleFile=true -p:PublishReadyToRun=false -o $destination
if ($LASTEXITCODE -ne 0) { throw '发布失败' }
Copy-Item "$root/README.md" $destination
$docs=New-Item -ItemType Directory -Force (Join-Path $destination 'docs')
Copy-Item "$root/docs/collection-plugins.md" $docs.FullName
Copy-Item "$root/THIRD-PARTY-NOTICES.txt" $destination -Force
& "$PSScriptRoot/include-plugins.ps1" -Destination $destination -Runtime $Runtime
Compress-Archive -Path "$destination/*" -DestinationPath "$destination.zip"
Get-Item "$destination.zip" | Select-Object FullName,Length

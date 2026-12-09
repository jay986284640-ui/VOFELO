param([Parameter(Mandatory)][string]$Destination,
      [ValidateSet('win-x64','win-x86')][string]$Runtime='win-x64',
      [string]$Cache=(Join-Path (Split-Path -Parent $PSScriptRoot) 'artifacts/plugin-cache'),
      [switch]$Offline)
$ErrorActionPreference='Stop'
$manifest=Get-Content -LiteralPath "$PSScriptRoot/plugin-release.json" -Raw -Encoding UTF8 | ConvertFrom-Json
New-Item -ItemType Directory -Force $Cache | Out-Null
function Get-VerifiedFile($asset) {
    $path=Join-Path $Cache $asset.file
    if (!(Test-Path -LiteralPath $path) -or (Get-FileHash -LiteralPath $path).Hash -ne $asset.sha256) {
        $temp=Join-Path $Cache ([guid]::NewGuid().ToString())
        try {
            Invoke-WebRequest -UseBasicParsing -Uri $asset.url -OutFile $temp
            if ((Get-FileHash -LiteralPath $temp).Hash -ne $asset.sha256) { throw "Unexpected SHA-256 for $($asset.file)" }
            Move-Item -LiteralPath $temp -Destination $path -Force
        } finally { if(Test-Path -LiteralPath $temp){Remove-Item -LiteralPath $temp} }
    }
    return $path
}
$licenses=New-Item -Force -ItemType Directory (Join-Path $Destination 'licenses')
foreach($asset in $manifest.runtimeLicenses){Copy-Item -LiteralPath (Get-VerifiedFile $asset) -Destination $licenses.FullName}
Add-Type -AssemblyName System.IO.Compression.FileSystem
$translationPlugin = if($Offline){$manifest.offlineTranslation}else{$manifest.standardTranslation}
$plugins=@(@($translationPlugin) + @($manifest.common) + @($manifest.$Runtime))
$pluginIds=@($plugins | ForEach-Object { $_.id })
$pluginRoot=New-Item -ItemType Directory -Force (Join-Path $Destination 'plugins')
$orderPath=Join-Path $pluginRoot.FullName 'bundled-order.json'
Set-Content -LiteralPath $orderPath -Value (ConvertTo-Json -InputObject $pluginIds) -Encoding UTF8
foreach($plugin in $plugins){
    $uri=[Uri]$plugin.url
    $releaseAsset=$uri.Host -eq 'github.com' -and $uri.AbsolutePath -match '^/[^/]+/[^/]+/releases/download/[^/]+/[^/]+$'
    $pinnedRepoAsset=$uri.Host -eq 'raw.githubusercontent.com' -and $uri.AbsolutePath -match '^/[^/]+/[^/]+/[0-9a-f]{40}/[^/]+$'
    if($uri.Scheme -ne 'https' -or (!$releaseAsset -and !$pinnedRepoAsset)){
        throw "Plugin $($plugin.id) must use a versioned GitHub Release asset or a commit-pinned raw GitHub asset URL."
    }
}
foreach($plugin in $plugins){
    $package=Get-VerifiedFile $plugin
    $target=Join-Path $Destination "plugins/bundled/$($plugin.id)"
    [IO.Compression.ZipFile]::ExtractToDirectory($package,$target)
    $info=Get-Content -LiteralPath "$target/info.json" -Raw -Encoding UTF8 | ConvertFrom-Json
    if($info.id -ne $plugin.id -or $info.plugin_type -ne $plugin.kind -or !(Test-Path "$target/main.js")){
        throw "Invalid plugin $($plugin.id)"
    }
    foreach($asset in $plugin.licenses){Copy-Item -LiteralPath (Get-VerifiedFile $asset) -Destination $licenses.FullName}
}

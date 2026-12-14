param(
    [Parameter(Mandatory)][ValidatePattern('\Av[0-9]+\.[0-9]+\.[0-9]+(?:-?[A-Za-z][A-Za-z0-9]*(?:[.-][A-Za-z0-9]+)*)?\z')][string]$Tag,
    [Parameter(Mandatory)][ValidatePattern('\A[0-9a-f]{40}\z')][string]$Commit,
    [Parameter(Mandatory)][string]$CandidateDirectory,
    [switch]$Published
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true

$assets = @('VOFELO-win-x64.zip', 'VOFELO-win-x64-ecdict.zip', 'VOFELO-win-x64-lite.zip') | ForEach-Object {
    (Get-Item -LiteralPath (Join-Path $CandidateDirectory $_)).FullName
}

$tagRef = "refs/tags/$Tag"
$remoteRefs = @(git ls-remote origin $tagRef "$tagRef^{}")
if ($remoteRefs.Count -eq 0) {
    if ($Published) { throw "Release tag $Tag no longer exists." }
    git push origin "${Commit}:$tagRef"
    $remoteRefs = @(git ls-remote origin $tagRef)
}
# Annotated tags have a peeled line. The tag object itself is not the commit.
$resolved = $remoteRefs | Where-Object { $_.EndsWith("$tagRef^{}") } | Select-Object -First 1
if (-not $resolved) { $resolved = $remoteRefs | Select-Object -First 1 }
if (-not $resolved -or ($resolved -split '\s+')[0] -cne $Commit) {
    throw "Tag $Tag does not point at tested commit $Commit."
}

if ($Published) {
    # GitHub's release page already created the release. Preserve its metadata and existing uploads.
    $existing = @(gh release view $Tag --json assets --jq '.assets[].name')
    $missing = @($assets | Where-Object { $existing -cnotcontains [IO.Path]::GetFileName($_) })
    if ($missing.Count -gt 0) { gh release upload $Tag @missing }
    else { Write-Host "All packages already exist for $Tag." }
    return
}

# A draft keeps assets private until all uploads have succeeded.
$flags = @('--verify-tag','--draft','--generate-notes','--title',$Tag)
if ($Tag -notmatch '\Av[0-9]+\.[0-9]+\.[0-9]+\z') { $flags += '--prerelease' }
gh release create $Tag @flags @assets
gh release edit $Tag --draft=false

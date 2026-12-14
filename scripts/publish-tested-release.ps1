param(
    [Parameter(Mandatory)][ValidatePattern('\Av[0-9]+\.[0-9]+\.[0-9]+(?:-?[A-Za-z][A-Za-z0-9]*(?:[.-][A-Za-z0-9]+)*)?\z')][string]$Tag,
    [Parameter(Mandatory)][ValidatePattern('\A[0-9a-f]{40}\z')][string]$Commit,
    [Parameter(Mandatory)][string]$CandidateDirectory
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true

$assets = @('VOFELO-win-x64.zip', 'VOFELO-win-x64-ecdict.zip', 'VOFELO-win-x64-lite.zip') | ForEach-Object {
    (Get-Item -LiteralPath (Join-Path $CandidateDirectory $_)).FullName
}

$tagRef = "refs/tags/$Tag"
$remoteRefs = @(git ls-remote origin $tagRef "$tagRef^{}")
if ($remoteRefs.Count -eq 0) {
    git push origin "${Commit}:$tagRef"
    $remoteRefs = @(git ls-remote origin $tagRef)
}
# Annotated tags have a peeled line. The tag object itself is not the commit.
$resolved = $remoteRefs | Where-Object { $_.EndsWith("$tagRef^{}") } | Select-Object -First 1
if (-not $resolved) { $resolved = $remoteRefs | Select-Object -First 1 }
if (-not $resolved -or ($resolved -split '\s+')[0] -cne $Commit) {
    throw "Tag $Tag does not point at tested commit $Commit."
}

# A draft keeps assets private until all uploads have succeeded.
$flags = @('--verify-tag','--draft','--generate-notes','--title',$Tag)
if ($Tag -notmatch '\Av[0-9]+\.[0-9]+\.[0-9]+\z') { $flags += '--prerelease' }
gh release create $Tag @flags @assets
gh release edit $Tag --draft=false

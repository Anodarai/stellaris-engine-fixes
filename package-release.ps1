param([string]$Tag)

$ErrorActionPreference = 'Stop'
$versionHeader = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'src/core/release_version.h')
if ($versionHeader -notmatch '(?m)^#define SEF_RELEASE_VERSION "([0-9]+\.[0-9]+\.[0-9]+(?:-beta\.[1-9][0-9]*)?)"\s*$') {
    throw 'Invalid SEF_RELEASE_VERSION'
}
$expectedTag = "v$($Matches[1])"
if ($Tag -and $Tag -cne $expectedTag) {
    throw "Tag $Tag does not match the build version $expectedTag"
}
$Tag = $expectedTag

$hashes = @(foreach ($line in Get-Content -LiteralPath (Join-Path $PSScriptRoot 'src/core/supported_game_builds.inc')) {
    if ($line -match '^SEF_GAME_BUILD\("[^"]+",\s*"([0-9a-f]{64})"\)$') {
        $Matches[1]
    }
})
if (!$hashes.Count -or ($hashes | Sort-Object -Unique).Count -ne $hashes.Count) {
    throw 'The supported game build list is empty or has duplicate hashes'
}

Push-Location -LiteralPath $PSScriptRoot
try {
    & '.\build.bat' release
    if ($LASTEXITCODE -ne 0) {
        throw 'The release build failed'
    }
}
finally {
    Pop-Location
}
$build = Join-Path $PSScriptRoot 'build'
$updater = Join-Path $build 'winmm/sef-updater.exe'
if ((Start-Process -FilePath $updater -ArgumentList '--self-test' -PassThru -Wait -WindowStyle Hidden).ExitCode -ne 0) {
    throw 'Updater self-test failed'
}
& (Join-Path $PSScriptRoot 'updater/build-crash-reporter.ps1')

$base = Join-Path $build "stellaris-engine-fixes-$Tag"
$files = @(
    (Join-Path $build 'winmm/winmm.dll')
    (Join-Path $build 'winmm/stellaris-engine-fixes.ini')
    $updater
    (Join-Path $build 'winmm/sef-crash-reporter.exe')
    (Join-Path $PSScriptRoot 'mods')
)
Compress-Archive -LiteralPath $files -DestinationPath "$base.zip" -Force
$hashes | Set-Content -LiteralPath "$base-game-sha256.txt" -Encoding ascii
Write-Output "$base.zip", "$base-game-sha256.txt"

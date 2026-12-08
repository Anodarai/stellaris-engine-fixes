# Writes the release build's stellaris-engine-fixes.ini: the source ini without the settings that
# are only for checking or investigating: every *_verify key, each with the comment lines just above
# it, and the whole [diagnostics] section (traces and dev-build probes). The dev build installs the
# source ini whole. The code reads every removed key as off when it is missing.
param([Parameter(Mandatory)][string]$Source, [Parameter(Mandatory)][string]$Destination)

$ErrorActionPreference = 'Stop'
$verifyKey = '^\s*[a-z_]+_verify\s*='
$devSections = @('diagnostics')
$out = [System.Collections.Generic.List[string]]::new()
$comment = [System.Collections.Generic.List[string]]::new()
$inDevSection = $false
$removed = 0
foreach ($line in [System.IO.File]::ReadAllLines($Source)) {
    if ($line -match '^\s*\[([^\]]+)\]') {
        $inDevSection = $devSections -contains $Matches[1].Trim()
        if ($inDevSection) {
            $comment.Clear()
            $removed++
            continue
        }
    }
    if ($inDevSection) {
        continue
    }
    if ($line -match '^\s*;') {
        $comment.Add($line)
        continue
    }
    if ($line -match $verifyKey) {
        $removed++
    } else {
        $out.AddRange($comment)
        $out.Add($line)
    }
    $comment.Clear()
}
$out.AddRange($comment)
if ($removed -eq 0) {
    throw "No dev-only settings found in $Source"
}
[System.IO.File]::WriteAllText($Destination, ($out -join "`r`n") + "`r`n", [System.Text.UTF8Encoding]::new($false))

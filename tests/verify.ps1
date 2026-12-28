# Run after the native build in a Windows desktop session.
[CmdletBinding()]
param([string] $Root = (Split-Path -Parent $PSScriptRoot))
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $Root
try {
    $exe = (Resolve-Path -LiteralPath 'release\Cove.exe').Path
    & .\build\checks.exe --window
    if ($LASTEXITCODE -ne 0) { throw "Native window test exited with $LASTEXITCODE" }
    foreach ($mode in '--verify-window','--verify-shelf') {
        $check = Start-Process -FilePath $exe -WindowStyle Hidden -ArgumentList $mode -PassThru
        if (!$check.WaitForExit(30000)) { throw "Timed out in $mode. Inspect the test process before retrying." }
        if ($check.ExitCode -ne 0) { throw "$mode exited with $($check.ExitCode)" }
        Write-Output "$mode passed"
    }
    $result = & .\tests\measure.ps1 -Exe $exe
    $result
    if ($result.ExitCode -ne 0 -or $null -eq $result.FirstVisibleWindowMs -or $result.VisibleSamples -lt 1) {
        throw 'No visible island or failed verification run'
    }
} finally {
    Pop-Location
}

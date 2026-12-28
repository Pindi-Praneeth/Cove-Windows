# Cove preview optional per-user installation. Run from the extracted binary release.
[CmdletBinding(SupportsShouldProcess)]
param(
    [string] $Destination = (Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'Programs\CovePreview'),
    [string] $PreviousInstall
)
$ErrorActionPreference = 'Stop'
$files = @('Cove.exe', 'README.md', 'STATUS.md', 'PROGRESS.md', 'LICENSE')
$files += Get-ChildItem -File -LiteralPath (Join-Path $PSScriptRoot 'LICENSES') | ForEach-Object { Join-Path 'LICENSES' $_.Name }
foreach ($name in $files) {
    if (!(Test-Path -LiteralPath (Join-Path $PSScriptRoot $name) -PathType Leaf)) {
        throw "Missing $name. Extract the complete Cove binary zip before installing."
    }
}

$target = [IO.Path]::GetFullPath($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Destination))
if ($target -eq [IO.Path]::GetPathRoot($target)) { throw 'Choose a new application folder, not a drive root.' }
$target = $target.TrimEnd([char[]]@('\','/'))
if (Test-Path -LiteralPath $target) {
    throw 'The destination already exists. Choose a new folder; no existing files were replaced.'
}
# An optional side-by-side upgrade carries forward only the old local INI.
# Registry settings and the encrypted Shelf remain in the existing per-user store.
# Never modify the previous directory and never automatically copy logs or other files.
$previousIni = $null
if ($PreviousInstall) {
    $oldDir = Get-Item -LiteralPath $PreviousInstall -Force -ErrorAction Stop
    if (!$oldDir.PSIsContainer -or ($oldDir.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Choose the actual previous Cove application folder.'
    }
    if (!(Test-Path -LiteralPath (Join-Path $oldDir.FullName 'Cove.exe') -PathType Leaf)) {
        throw 'The previous folder must contain Cove.exe.'
    }
    $oldIni = Join-Path $oldDir.FullName 'cove.ini'
    if (Test-Path -LiteralPath $oldIni) {
        $iniItem = Get-Item -LiteralPath $oldIni -Force -ErrorAction Stop
        if ($iniItem.PSIsContainer -or ($iniItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -or $iniItem.Length -gt 2MB) {
            throw 'The previous configuration file is not a regular supported INI.'
        }
        $previousIni = $iniItem.FullName
        $files += 'cove.ini'
    }
}
if (!$PSCmdlet.ShouldProcess($target, 'Install Cove into a new folder without enabling startup')) { return }

# Stage beside the destination so the final directory rename stays on the same volume.
# A failure, cancellation or second installer cannot publish a half-copied application.
$parent = [IO.Directory]::GetParent($target).FullName
[void][IO.Directory]::CreateDirectory($parent)
$stage = Join-Path $parent ('.cove-install-' + [guid]::NewGuid().ToString('N'))
if (Test-Path -LiteralPath $stage) { throw 'Temporary installation folder already exists; try again.' }
[void][IO.Directory]::CreateDirectory($stage)
$published = $false
try {
    [void][IO.Directory]::CreateDirectory((Join-Path $stage 'LICENSES'))
    foreach ($name in $files) {
        $src = if ($name -eq 'cove.ini') { $previousIni } else { Join-Path $PSScriptRoot $name }
        $dst = Join-Path $stage $name
        $inputStream = $null
        $outputStream = $null
        try {
            $inputStream = [IO.File]::Open($src, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
            $outputStream = [IO.File]::Open($dst, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
            $inputStream.CopyTo($outputStream)
            $outputStream.Flush($true)
        } finally {
            if ($null -ne $outputStream) { $outputStream.Dispose() }
            if ($null -ne $inputStream) { $inputStream.Dispose() }
        }
        if ((Get-FileHash -LiteralPath $src -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath $dst -Algorithm SHA256).Hash) {
            throw "Verification failed for $name."
        }
    }
    if (Test-Path -LiteralPath $target) { throw 'The destination already exists. No existing files were replaced.' }
    [IO.Directory]::Move($stage, $target) # does not replace an existing directory; publication is one rename
    $published = $true
} finally {
    if (!$published) {
        # Only clean known files in our own uniquely named staging directory.
        # Never recurse into the user's intended destination or another folder.
        try {
            $stageItem = Get-Item -LiteralPath $stage -Force -ErrorAction Stop
            if ($stageItem.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Unexpected staging link.' }
            $licenses = Join-Path $stage 'LICENSES'
            if (Test-Path -LiteralPath $licenses) {
                $licenseItem = Get-Item -LiteralPath $licenses -Force
                if ($licenseItem.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Unexpected staging link.' }
            }
            foreach ($name in $files) { [IO.File]::Delete((Join-Path $stage $name)) }
            if ([IO.Directory]::Exists($licenses)) { [IO.Directory]::Delete($licenses, $false) }
            [IO.Directory]::Delete($stage, $false)
        } catch {
            Write-Warning 'Installation did not complete; a temporary staging folder may remain. No existing installation was replaced.'
        }
    }
}
Write-Output "Cove is ready. Open $(Join-Path $target 'Cove.exe') to start it."

# Verify the checked-in Crimson & Pearl ICO assets. This deliberately does
# not regenerate app.ico from the historical Cove JPEG artwork.
$ErrorActionPreference = 'Stop'
$expected = @(16,20,24,32,40,48,64,128,256)
foreach ($name in @('app.ico','app-white.ico','tray-dark.ico','tray-light.ico')) {
    $path = Join-Path $PSScriptRoot $name
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($path))
    try {
        if ($reader.ReadUInt16() -ne 0 -or $reader.ReadUInt16() -ne 1) { throw "Invalid icon header: $name" }
        $count = $reader.ReadUInt16()
        if ($count -ne $expected.Count) { throw "Unexpected frame count: $name" }
        $sizes = @()
        for ($i=0; $i -lt $count; $i++) {
            $w = [int]$reader.ReadByte(); if ($w -eq 0) { $w = 256 }
            $h = [int]$reader.ReadByte(); if ($h -eq 0) { $h = 256 }
            $null = $reader.ReadUInt16()
            $null = $reader.ReadUInt16()
            $bits = $reader.ReadUInt16()
            $length = $reader.ReadUInt32()
            $offset = $reader.ReadUInt32()
            if ($w -ne $h -or $bits -ne 32 -or $length -le 8 -or
                $offset -lt (6+16*$count) -or ([uint64]$offset+$length) -gt $reader.BaseStream.Length) {
                throw "Invalid icon frame: $name"
            }
            $sizes += $w
        }
        if ((($sizes | Sort-Object) -join ',') -ne ($expected -join ',')) { throw "Invalid icon sizes: $name" }
        Write-Output "$name verified"
    } finally { $reader.Dispose() }
}

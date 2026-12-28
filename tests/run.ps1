# Run in an x64 Visual Studio developer shell from the project root.
$ErrorActionPreference = 'Stop'
New-Item -Force -ItemType Directory build/tests | Out-Null
$source = Get-Content src/model.cpp -Raw
$start = $source.IndexOf('void Model::StartTimer(')
$end = $source.IndexOf('bool Model::TimerDone()', $start)
$left = $source.IndexOf('double Model::TimerLeft()', $end)
$frac = $source.IndexOf('double Model::TimerFrac()', $left)
# Compile the production methods against a deterministic tick counter.
$fixture = Get-Content tests/timer.cpp -Raw
$fixture.Replace('// METHODS', $source.Substring($start,$end-$start) + $source.Substring($left,$frac-$left)) | Set-Content build/tests/timer.cpp -Encoding utf8
cl /nologo /std:c++20 /W4 /WX /EHsc /Isrc /Fo:build/tests/timer.obj /Fe:build/tests/timer.exe build/tests/timer.cpp
if ($LASTEXITCODE) {throw 'Test compilation failed'}
& ./build/tests/timer.exe
if ($LASTEXITCODE) {throw 'Timer checks failed'}

param(
    [switch]$Coverage,
    [switch]$Test
)

$ErrorActionPreference = 'Stop'
$toolchain = 'C:\msys64\mingw64'
$env:Path = "$(Join-Path $toolchain 'bin');$env:Path"
$ninja = (Get-Command ninja.exe -ErrorAction SilentlyContinue).Source
if (-not $ninja) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere) {
        $ninja = & $vswhere -all -products '*' -find 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe' |
            Select-Object -First 1
    }
}
if (-not $ninja) { throw 'Ninja was not found in PATH or Visual Studio.' }

$build = if ($Coverage) { 'build-app-coverage' } else { 'build-app' }
$coverageOption = if ($Coverage) { 'ON' } else { 'OFF' }
Push-Location $PSScriptRoot
try {
    cmake -S . -B $build -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" "-DCMAKE_CXX_COMPILER=$toolchain/bin/g++.exe" "-DCMAKE_PREFIX_PATH=$toolchain" "-DTASKBOARD_COVERAGE=$coverageOption"
    if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }
    cmake --build $build --parallel
    if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
    if ($Coverage) {
        $oldPrefix = $env:GCOV_PREFIX
        $oldStrip = $env:GCOV_PREFIX_STRIP
        $run = Join-Path $env:TEMP ('taskboard-gcov-' + [guid]::NewGuid().ToString('N'))
        try {
            $env:GCOV_PREFIX = $run
            $env:GCOV_PREFIX_STRIP = '99'
            ctest --test-dir $build --output-on-failure
            if ($LASTEXITCODE -ne 0) { throw 'Tests failed.' }
            $data = Get-ChildItem -LiteralPath $run -Recurse -Filter 'board.cpp.gcda' |
                Select-Object -First 1
            if (-not $data) { throw 'Coverage data is missing.' }
            $notes = Join-Path $data.DirectoryName 'board.cpp.gcno'
            Copy-Item -LiteralPath "$build/CMakeFiles/taskboard_core.dir/src/board.cpp.gcno" -Destination $notes
            $report = gcov -n $notes
            if ($LASTEXITCODE -ne 0) { throw 'gcov failed.' }
            $summary = $report | Select-String 'src[/\\]board\.cpp' -Context 0,1 |
                ForEach-Object { $_.Line; $_.Context.PostContext }
            if (-not $summary) { throw 'Coverage report is empty.' }
            $summary | Tee-Object -FilePath "$build/coverage.txt"
        } finally {
            $env:GCOV_PREFIX = $oldPrefix
            $env:GCOV_PREFIX_STRIP = $oldStrip
        }
    } elseif ($Test) {
        ctest --test-dir $build --output-on-failure
        if ($LASTEXITCODE -ne 0) { throw 'Tests failed.' }
    } else {
        $workspace = Join-Path $PSScriptRoot 'data/workspace.txt'
        $previousWorkspace = Join-Path $PSScriptRoot 'build-ninja/data/workspace.txt'
        if (!(Test-Path -LiteralPath $workspace) -and (Test-Path -LiteralPath $previousWorkspace)) {
            $workspace = $previousWorkspace
        }
        Start-Process -FilePath (Resolve-Path -LiteralPath "$build/taskboard-desktop.exe") -ArgumentList ('"' + $workspace + '"')
    }
} finally {
    Pop-Location
}

param(
    [string]$BuildDir = "build",
    [switch]$SkipBenchmark
)

$ErrorActionPreference = "Stop"
$root = Resolve-Path (Join-Path $PSScriptRoot "..")
Push-Location $root

try {
    cmake -B $BuildDir -G "Visual Studio 17 2022" -A x64
    cmake --build $BuildDir --config Release --parallel

    function Find-BuiltExecutable([string]$Name) {
        $direct = Join-Path $BuildDir "tests/$Name"
        if (Test-Path $direct) { return (Resolve-Path $direct).Path }

        $releasePath = Join-Path $BuildDir "tests/Release/$Name"
        if (Test-Path $releasePath) { return (Resolve-Path $releasePath).Path }

        $found = Get-ChildItem -Path $BuildDir -Recurse -Filter $Name -ErrorAction SilentlyContinue |
            Select-Object -First 1
        if ($null -ne $found) { return $found.FullName }

        throw "built executable not found: $Name"
    }

    $tests = Find-BuiltExecutable "strata-tests.exe"
    $measurements = Find-BuiltExecutable "strata-dsp-measurements.exe"
    $bench = Find-BuiltExecutable "strata-bench.exe"

    & $tests
    if ($LASTEXITCODE -ne 0) { throw "strata-tests failed" }

    & $measurements "--output-dir=$(Join-Path $root 'build/measurements')"
    if ($LASTEXITCODE -ne 0) { throw "strata-dsp-measurements failed" }

    if (-not $SkipBenchmark) {
        & $bench
        if ($LASTEXITCODE -ne 0) { throw "strata-bench failed" }
    }

    $plugin = Join-Path $root (Join-Path $BuildDir "Strata_artefacts/Release/VST3/Strata.vst3")
    if (-not (Test-Path $plugin)) {
        throw "VST3 artefact not found: $plugin"
    }

    if ($env:PLUGINVAL_BIN) {
        $logDir = Join-Path $root "build/pluginval-windows"
        New-Item -ItemType Directory -Force -Path $logDir | Out-Null
        & $env:PLUGINVAL_BIN --strictness-level 10 --validate-in-process --output-dir $logDir --output-filename strata-pluginval $plugin
        if ($LASTEXITCODE -ne 0) { throw "pluginval failed" }
    } else {
        Write-Host "PLUGINVAL_BIN not set; skipping pluginval"
    }

    & powershell -ExecutionPolicy Bypass -File (Join-Path $root "scripts/package-windows.ps1") -BuildDir $BuildDir
    if ($LASTEXITCODE -ne 0) { throw "Windows packaging failed" }
}
finally {
    Pop-Location
}

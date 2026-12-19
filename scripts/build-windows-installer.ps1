param(
    [string]$BuildDir = "build",
    [string]$OutputDir = "artifacts"
)

$ErrorActionPreference = "Stop"

$root = Resolve-Path (Join-Path $PSScriptRoot "..")

$version = "0.0.0"
foreach ($line in Get-Content (Join-Path $root "CMakeLists.txt")) {
    if ($line -match 'project\(Strata\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)') {
        $version = $Matches[1]
        break
    }
}

$iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
if (-not (Test-Path $iscc)) {
    $iscc = (Get-Command iscc -ErrorAction SilentlyContinue).Source
}
if (-not $iscc) {
    throw "Inno Setup 6 compiler (ISCC.exe) not found"
}

Push-Location $root
try {
    & $iscc "/DVersion=$version" "scripts\installer-windows.iss"
    if ($LASTEXITCODE -ne 0) { throw "ISCC failed with exit code $LASTEXITCODE" }

    $exe = Join-Path $root "$OutputDir\Strata-$version-Windows-Setup.exe"
    if (-not (Test-Path $exe)) { throw "Installer output missing: $exe" }

    $hash = (Get-FileHash $exe -Algorithm SHA256).Hash.ToLowerInvariant()
    Set-Content -Path "$exe.sha256" -Value "$hash  $(Split-Path $exe -Leaf)"
    Write-Output "installer written: $exe"
} finally {
    Pop-Location
}

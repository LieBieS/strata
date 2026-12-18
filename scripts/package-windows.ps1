param(
    [string]$BuildDir = "build",
    [string]$OutputDir = "artifacts"
)

$ErrorActionPreference = "Stop"

$root = Resolve-Path (Join-Path $PSScriptRoot "..")
$cmakeLists = Join-Path $root "CMakeLists.txt"
$version = "0.0.0"

foreach ($line in Get-Content $cmakeLists) {
    if ($line -match 'project\(Strata\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)') {
        $version = $Matches[1]
        break
    }
}

$pluginSource = Join-Path $root (Join-Path $BuildDir "Strata_artefacts/Release/VST3/Strata.vst3")

if (-not (Test-Path $pluginSource)) {
    throw "Windows VST3 artefact not found: $pluginSource"
}

$artifactRoot = Join-Path $root $OutputDir
$stageRoot = Join-Path $artifactRoot ("stage-windows-" + [Guid]::NewGuid().ToString("N"))
$packageName = "Strata-$version-Windows-VST3"
$zipPath = Join-Path $artifactRoot "$packageName.zip"
$checksumPath = "$zipPath.sha256"

New-Item -ItemType Directory -Force -Path $artifactRoot | Out-Null

if ((Test-Path $zipPath) -or (Test-Path $checksumPath)) {
    throw "Package output already exists. Move it or choose a new version before packaging: $zipPath"
}

New-Item -ItemType Directory -Force -Path $stageRoot | Out-Null
try {
    Copy-Item -Path $pluginSource -Destination $stageRoot -Recurse

    $installNotes = @"
Strata $version Windows VST3

Installation
1. Copy Strata.vst3 to C:\Program Files\Common Files\VST3\
   or to your host's configured VST3 scan folder.
2. Rescan plug-ins in your host.
3. Report the host name, host version, Windows version, sample rate and
   buffer size with any problem.

This is a prototype build. External sidechain routing is host dependent.
"@
    Set-Content (Join-Path $stageRoot "INSTALL.txt") $installNotes

    Compress-Archive -Path (Join-Path $stageRoot "*") -DestinationPath $zipPath
    $hash = (Get-FileHash $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
    Set-Content $checksumPath "$hash  $(Split-Path $zipPath -Leaf)"
}
finally {
    if (Test-Path $stageRoot) {
        Remove-Item $stageRoot -Recurse -Force
    }
}

Write-Host "created $zipPath"
Write-Host "sha256  $hash"

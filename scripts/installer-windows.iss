; Inno Setup script for the Strata Windows installer.
; Compiled in CI by scripts/build-windows-installer.ps1, which passes
; /DVersion=x.y.z and expects the Release VST3 bundle to exist already.

#ifndef Version
  #define Version "0.0.0"
#endif

[Setup]
AppId={{8F3A2E51-7C4B-4E2A-9D1F-5B6C0A2E8F44}
AppName=Strata
AppVersion={#Version}
AppPublisher=LieBieS
DefaultDirName={commoncf64}\VST3\Strata.vst3
DisableDirPage=yes
OutputDir=artifacts
OutputBaseFilename=Strata-{#Version}-Windows-Setup
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern

[Files]
Source: "build\Strata_artefacts\Release\VST3\Strata.vst3\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Messages]
FinishedLabel=Strata has been installed. Rescan plug-ins in your DAW to pick it up.

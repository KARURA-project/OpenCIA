# Package a Release build with the matching official x64 OpenCV runtime.
param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$OpenCvDll,
    [Parameter(Mandatory)][string]$Licenses,
    [string]$OutputDirectory = "out"
)
$ErrorActionPreference = "Stop"
if (!$IsWindows) { throw "Run with PowerShell 7 on Windows x64" }
if ((Split-Path $OpenCvDll -Leaf) -notmatch '^opencv_world[0-9]+\.dll$') {
    throw "Supply a Release opencv_world DLL"
}
if (!(Test-Path "$Licenses/OpenCV-LICENSE") -or !(Test-Path "$Licenses/third-party" -PathType Container) -or
    !(Get-ChildItem "$Licenses/third-party" -File -Recurse)) {
    throw "Provide OpenCV-LICENSE and third-party license notices for this build"
}
$stage = New-Item -Type Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid()))
try {
    Copy-Item $Executable "$stage/opencia_cli.exe"
    Copy-Item $OpenCvDll $stage
    Copy-Item "$PSScriptRoot/../../LICENSE" $stage
    Copy-Item $Licenses "$stage/licenses" -Recurse
    $version = & "$stage/opencia_cli.exe" version
    if ($LASTEXITCODE -ne 0 -or $version[0] -notmatch '^openCIA (\d+\.\d+\.\d+),') { throw "CLI failed" }
    $name = "opencia-$($Matches[1])-windows-x64.zip"
    & "$stage/opencia_cli.exe" detect "$PSScriptRoot/../../samples/red_markers.jpg" --json
    if ($LASTEXITCODE -ne 0) { throw "Detection failed" }
    New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
    Compress-Archive -Path "$stage/*" -DestinationPath "$OutputDirectory/$name"
} finally {
    Remove-Item -LiteralPath $stage.FullName -Recurse
}

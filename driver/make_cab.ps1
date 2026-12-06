# Packs the driver for Microsoft attestation signing (Partner Center, docs/driver.md "Signing").
#   pwsh driver/make_cab.ps1 -PackageDir <folder with sbaudio.sys, sbaudio.inf> -Out sbaudio-<version>.cab [-PdbDir <folder>]
# The CAB is unsigned; the publisher signs it with the EV certificate before the upload:
#   signtool sign /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 /n "<company>" sbaudio-<version>.cab
param(
  [Parameter(Mandatory = $true)][string]$PackageDir,
  [Parameter(Mandatory = $true)][string]$Out,
  [string]$PdbDir = ''
)
$ErrorActionPreference = 'Stop'
$PackageDir = (Resolve-Path $PackageDir).Path
$outFull = [IO.Path]::GetFullPath($Out)
$ddf = Join-Path ([IO.Path]::GetTempPath()) 'sbaudio.ddf'
$lines = @(
  '.OPTION EXPLICIT',
  ".Set CabinetFileCountThreshold=0",
  ".Set FolderFileCountThreshold=0",
  ".Set FolderSizeThreshold=0",
  ".Set MaxCabinetSize=0",
  ".Set MaxDiskFileCount=0",
  ".Set MaxDiskSize=0",
  '.Set CompressionType=MSZIP',
  '.Set Cabinet=on',
  '.Set Compress=on',
  ".Set CabinetNameTemplate=$([IO.Path]::GetFileName($outFull))",
  ".Set DiskDirectoryTemplate=$([IO.Path]::GetDirectoryName($outFull))",
  '.Set DestinationDir=sbaudio',
  "`"$PackageDir\sbaudio.inf`"",
  "`"$PackageDir\sbaudio.sys`""
)
if ($PdbDir -and (Test-Path "$PdbDir\sbaudio.pdb")) { $lines += "`"$PdbDir\sbaudio.pdb`"" }
$lines | Set-Content -Encoding ascii $ddf
makecab /f $ddf | Out-Host
if ($LASTEXITCODE) { exit $LASTEXITCODE }
Get-Item $outFull | Format-Table Name, Length

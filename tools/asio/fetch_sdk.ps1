# Downloads the Steinberg ASIO SDK for the build (the publisher accepted its licence; the SDK is not
# redistributed and not committed). Prints the SDK folder and, in GitHub Actions, sets SB_ASIO_SDK.
#   pwsh tools/asio/fetch_sdk.ps1 [-Dest <folder>]
param([string]$Dest = (Join-Path ([IO.Path]::GetTempPath()) 'asiosdk'))
$ErrorActionPreference = 'Stop'
$urls = @(
  'https://download.steinberg.net/sdk_downloads/asiosdk_2.3.3_2019-06-14.zip',
  'https://www.steinberg.net/asiosdk'
)
New-Item -ItemType Directory -Force $Dest | Out-Null
$zip = Join-Path $Dest 'asiosdk.zip'
$ok = $false
foreach ($u in $urls) {
  try {
    Invoke-WebRequest -Uri $u -OutFile $zip -UseBasicParsing
    $bytes = [IO.File]::ReadAllBytes($zip)
    if ($bytes.Length -gt 1000 -and $bytes[0] -eq 0x50 -and $bytes[1] -eq 0x4B) { $ok = $true; break }
  } catch { Write-Warning "download failed: $u ($($_.Exception.Message))" }
}
if (-not $ok) { throw 'ASIO SDK download failed' }
Expand-Archive -Force $zip $Dest
$h = Get-ChildItem $Dest -Recurse -Filter iasiodrv.h | Select-Object -First 1
if (-not $h) { throw 'iasiodrv.h not found in the SDK' }
$sdk = $h.Directory.Parent.FullName  # folder that holds common/
Write-Output "ASIO SDK: $sdk"
if ($env:GITHUB_ENV) { "SB_ASIO_SDK=$sdk" >> $env:GITHUB_ENV }

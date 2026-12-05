# Builds and packages sbaudio.sys (Windows, x64). Used by the CI driver job and the release build.
#   pwsh driver/build.ps1 -OutDir dist\app\driver
# Signing: if driver/signed/<driver version>/ holds a package Microsoft signed (attestation signing,
# docs/driver.md), that package is used as it is. Otherwise the fresh build is signed with a test
# certificate made for this build (Windows test mode only); signed.txt in the output says which.
param([Parameter(Mandatory = $true)][string]$OutDir)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$version = (Get-Content "$root\version.json" | ConvertFrom-Json).driver
New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path

$signed = Join-Path $PSScriptRoot "signed\$version"
if (Test-Path "$signed\sbaudio.cat") {
  Copy-Item "$signed\*" $OutDir -Recurse -Force
  "microsoft $version" | Set-Content "$OutDir\signed.txt"
  Write-Output "using the Microsoft-signed driver package $version"
  exit 0
}

# WDK: installed kit or the NuGet package
$kits = 'C:\Program Files (x86)\Windows Kits\10'
$km = Get-ChildItem "$kits\Include\*\km\portcls.h" -ErrorAction SilentlyContinue | Sort-Object FullName | Select-Object -Last 1
$wdkRoot = $kits
if (-not $km) {
  $nugetDir = Join-Path ([IO.Path]::GetTempPath()) 'sb-wdk'
  nuget install Microsoft.Windows.WDK.x64 -OutputDirectory $nugetDir -NonInteractive | Out-Host
  $pkg = Get-ChildItem $nugetDir -Directory -Filter 'Microsoft.Windows.WDK.x64*' | Select-Object -First 1
  $wdkRoot = Join-Path $pkg.FullName 'c'
  $km = Get-ChildItem "$wdkRoot\Include\*\km\portcls.h" | Sort-Object FullName | Select-Object -Last 1
}
if (-not $km) { throw 'no WDK found' }
$wdkVersion = $km.Directory.Parent.Name
Write-Output "WDK $wdkVersion in $wdkRoot"

$build = Join-Path $root 'build-driver'
cmake -S "$root\driver" -B $build -A x64 "-DWDK_KM_ROOT=$wdkRoot" "-DWDK_VERSION=$wdkVersion"
if ($LASTEXITCODE) { exit $LASTEXITCODE }
cmake --build $build --config Release
if ($LASTEXITCODE) { exit $LASTEXITCODE }

Copy-Item "$build\Release\sbaudio.sys", "$root\driver\sbaudio.inf" $OutDir -Force
$bins = @("$wdkRoot\bin", "$kits\bin")
$tool = { param($name, $match) Get-ChildItem $bins -Recurse -Filter $name -ErrorAction SilentlyContinue | Where-Object { $_.FullName -match $match } | Sort-Object FullName | Select-Object -Last 1 }
$infverif = & $tool 'InfVerif.exe' 'x64'
$inf2cat = & $tool 'Inf2Cat.exe' '.'
$signtool = & $tool 'signtool.exe' '\\x64\\'
if ($infverif) {
  & $infverif.FullName /w "$OutDir\sbaudio.inf"
  if ($LASTEXITCODE) { Write-Warning 'InfVerif reported problems' }
}
if ($inf2cat) {
  & $inf2cat.FullName "/driver:$OutDir" /os:10_X64,10_RS5_X64,10_VB_X64,10_CO_X64,10_NI_X64 /uselocaltime
  if ($LASTEXITCODE) { exit $LASTEXITCODE }
} else {
  $makecat = & $tool 'makecat.exe' '\\x64\\'
  $cdf = Join-Path ([IO.Path]::GetTempPath()) 'sbaudio.cdf'
  @('[CatalogHeader]', 'Name=sbaudio.cat', "ResultDir=$OutDir", 'PublicVersion=0x0000001', 'EncodingType=0x00010001',
    'CATATTR1=0x10010001:OSAttr:2:10.0', '[CatalogFiles]', "<hash>sbaudio.sys=$OutDir\sbaudio.sys", "<hash>sbaudio.inf=$OutDir\sbaudio.inf") |
    Set-Content $cdf
  & $makecat.FullName -v $cdf
  if ($LASTEXITCODE) { exit $LASTEXITCODE }
}

# Test certificate for this build only (Windows test mode: bcdedit /set testsigning on)
$cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject 'CN=SoundBar Test Driver' -CertStoreLocation Cert:\CurrentUser\My -NotAfter (Get-Date).AddYears(2)
Export-Certificate -Cert $cert -FilePath "$OutDir\SoundBar-Test.cer" | Out-Null
& $signtool.FullName sign /fd SHA256 /sha1 $cert.Thumbprint /s My /tr http://timestamp.digicert.com /td SHA256 "$OutDir\sbaudio.sys" "$OutDir\sbaudio.cat"
if ($LASTEXITCODE) { & $signtool.FullName sign /fd SHA256 /sha1 $cert.Thumbprint /s My "$OutDir\sbaudio.sys" "$OutDir\sbaudio.cat" }
if ($LASTEXITCODE) { exit $LASTEXITCODE }
Remove-Item "Cert:\CurrentUser\My\$($cert.Thumbprint)"
"test $version" | Set-Content "$OutDir\signed.txt"
Get-ChildItem $OutDir | Format-Table Name, Length

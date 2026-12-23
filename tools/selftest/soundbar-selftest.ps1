# SoundBar self-test - run on the Windows PC (Start menu -> "SoundBar Self-test").
# Checks the installation, the engine, the devices, the virtual driver and ASIO, plays a short test tone
# and listens to the default microphone. Writes SoundBar-Selftest-<date>.txt to the desktop; send that
# file to the developers. Nothing is changed on the system; the engine is started if it is not running.
$ErrorActionPreference = 'Continue'
$report = New-Object System.Collections.Generic.List[string]
function Note([string]$t) { $report.Add($t); Write-Host $t }
function Ask([string]$q) {
  $a = Read-Host "$q [y/n]"
  $ok = $a -match '^(y|j|yes|ja)$'
  Note ("  {0} -> {1}" -f $q, $(if ($ok) { 'yes' } else { 'no' }))
  return $ok
}

function Check([string]$name, [string]$question) {
  $answer = Read-Host "$question [p=pass/f=fail/s=skipped]"
  $result = switch -Regex ($answer) {
    '^p$|^pass$' { 'PASS'; break }
    '^f$|^fail$' { 'FAIL'; break }
    default { 'SKIPPED' }
  }
  $detail = if ($result -eq 'FAIL') { Read-Host 'What happened?' } else { '' }
  Note ("  {0}: {1} {2}" -f $name, $result, $detail)
}

Note "SoundBar self-test $(Get-Date -Format s)"
Note ("Windows: {0} build {1}" -f (Get-CimInstance Win32_OperatingSystem).Caption, [Environment]::OSVersion.Version.Build)
# From the registry: Confirm-SecureBootUEFI and bcdedit need admin rights, the self-test runs without them.
$control = 'HKLM:\SYSTEM\CurrentControlSet\Control'
$secureBoot = (Get-ItemProperty "$control\SecureBoot\State" -ErrorAction SilentlyContinue).UEFISecureBootEnabled
Note ("Secure Boot: {0}  Test mode: {1}" -f $(if ($null -eq $secureBoot) { 'unknown' } else { $secureBoot -eq 1 }),
  ((Get-ItemProperty $control).SystemStartOptions -match '\bTESTSIGNING\b'))

# --- Installation ------------------------------------------------------------
$app = Split-Path -Parent $PSScriptRoot
if (-not (Test-Path "$app\bin\soundbar-engine.exe")) { $app = Join-Path $env:ProgramFiles 'SoundBar' }
$engineExe = "$app\bin\soundbar-engine.exe"
Note "Installed in: $app (engine present: $(Test-Path $engineExe))"
if (Test-Path "$app\version.json") {
  try {
    $installed = Get-Content "$app\version.json" -Raw | ConvertFrom-Json
    Note "Installed version: $($installed.app)"
  } catch { Note 'Installed version: unreadable' }
}
if (Test-Path "$app\driver\signed.txt") { Note "Driver package: $(Get-Content "$app\driver\signed.txt")" }

# --- Driver ------------------------------------------------------------------
if (Test-Path "$app\bin\soundbar-helper.exe") {
  $out = & "$app\bin\soundbar-helper.exe" driver-status 2>&1
  Note "Driver status (exit $LASTEXITCODE): $out"
}
$eps = Get-CimInstance Win32_PnPEntity -Filter "Name LIKE 'SoundBar%'" -ErrorAction SilentlyContinue
Note "SoundBar devices in Windows: $(@($eps).Count)"
foreach ($e in $eps) { Note ("  {0} - status {1}, problem {2}" -f $e.Name, $e.Status, $e.ConfigManagerErrorCode) }

# --- ASIO --------------------------------------------------------------------
$asio = Get-ChildItem 'HKLM:\SOFTWARE\ASIO' -ErrorAction SilentlyContinue
Note "ASIO drivers: $(@($asio).Count)"
foreach ($k in $asio) { Note "  $($k.PSChildName)" }

# --- Engine ------------------------------------------------------------------
$state = Join-Path $env:LOCALAPPDATA 'SoundBar\state'
$info = Join-Path $state 'control.json'
$engineOut = Join-Path ([IO.Path]::GetTempPath()) 'soundbar-selftest-engine.log'
$engineErr = "$engineOut.err"
$started = $false
if (-not (Get-Process soundbar-engine -ErrorAction SilentlyContinue)) {
  Note "Engine not running - starting it."
  if (Test-Path $engineExe) {
    Start-Process $engineExe -WindowStyle Hidden -RedirectStandardOutput $engineOut -RedirectStandardError $engineErr
    $started = $true
    Start-Sleep 4
  }
}
if (-not (Test-Path $info)) { Note "ERROR: $info missing - the engine did not start."; }
else {
  $ctl = Get-Content $info -Raw | ConvertFrom-Json
  try {
    $tcp = New-Object System.Net.Sockets.TcpClient('127.0.0.1', [int]$ctl.port)
    $stream = $tcp.GetStream()
    $reader = New-Object System.IO.StreamReader($stream, [Text.Encoding]::UTF8)
    $writer = New-Object System.IO.StreamWriter($stream, (New-Object Text.UTF8Encoding($false)))
    $writer.NewLine = "`n"; $writer.AutoFlush = $true
    $writer.WriteLine("SBCP/1 $($ctl.token)")
    $null = $reader.ReadLine()
    $script:id = 0
    function Req($obj) {
      $script:id++
      $obj['id'] = $script:id
      $writer.WriteLine(($obj | ConvertTo-Json -Compress -Depth 6))
      while ($true) {
        $line = $reader.ReadLine()
        if ($null -eq $line) { return $null }
        $j = $line | ConvertFrom-Json
        if (-not $j.ev) { return $j }
      }
    }
    $st = Req @{ op = 'status' }
    Note ("Engine: api {0}, {1} Hz, master {2} ({3} samples), strips {4}, buses {5}" -f $st.api, $st.sample_rate, $st.master.device, $st.master.buffer, $st.strips, $st.buses)
    Note ("Own driver endpoints: {0}; VB-CABLE endpoints: {1}; ASIO in this build: {2}" -f $st.driver.endpoints, $st.driver.vb_cable, $st.asio.available)
    foreach ($i in $st.inputs) { Note ("  input strip {0}: {1} {2} Hz, underruns {3}, drift {4} ppm" -f $i.strip, $i.device, $i.sample_rate, $i.underruns, $i.drift_ppm) }
    foreach ($o in $st.outputs) { Note ("  output bus {0}: {1} {2} Hz, underruns {3}" -f $o.bus, $o.device, $o.sample_rate, $o.underruns) }
    $dev = Req @{ op = 'devices' }
    Note "Devices: $(@($dev.devices).Count)"
    foreach ($d in $dev.devices) { Note ("  [{0} {1}] {2}" -f $d.api, $d.dir, $d.name) }
    if ($dev.devices | Where-Object { $_.dir -eq 'out' -and $_.virtual -and $_.name -eq $st.master.device }) {
      Note "WARNING: A1 plays into the virtual device '$($st.master.device)', not directly into speakers. Choose the speakers on A1."
    }
    if ($st.driver.endpoints -eq 0 -and $st.driver.vb_cable -eq 0) {
      Note 'WARNING: no virtual cable found. Other apps cannot record bus B1 (virtual microphone) until one is installed, e.g. VB-CABLE.'
    }

    Write-Host "`nTest tone: 2 seconds, 1 kHz at -20 dB on the default output."
    $r = Req @{ op = 'device_test'; action = 'start'; dir = 'out'; device = ''; tone_hz = 1000; level_db = -20 }
    Note "Tone start: ok=$($r.ok) $($r.device) $($r.error)"
    Start-Sleep 2
    $null = Req @{ op = 'device_test'; action = 'stop' }
    $null = Ask 'Did you hear the test tone?'

    Write-Host "`nMicrophone: please speak for 3 seconds."
    $r = Req @{ op = 'device_test'; action = 'start'; dir = 'in'; device = '' }
    Note "Microphone start: ok=$($r.ok) $($r.device) $($r.error)"
    $peak = -144
    for ($i = 0; $i -lt 15; $i++) {
      Start-Sleep -Milliseconds 200
      $s = Req @{ op = 'device_test'; action = 'status' }
      foreach ($p in $s.peaks) { if ($p -gt $peak) { $peak = $p } }
    }
    $null = Req @{ op = 'device_test'; action = 'stop' }
    Note "Microphone peak: $peak dBFS"

    $m = Req @{ op = 'meters' }
    Note ("Meters now - buses: {0}" -f (($m.buses | ForEach-Object { ($_ -join '/') }) -join ' | '))
    $null = Ask 'Do you hear your normal Windows sound through SoundBar (A1)?'
    $apps = Req @{ op = 'apps' }
    Note "App catalog: signed=$($apps.signed), entries=$(@($apps.apps).Count)"
    foreach ($a in $apps.apps | Where-Object { $_.installed }) {
      Note ("  {0}: {1}; enabled={2}" -f $a.id, $a.installed, $a.enabled)
    }
    $update = Req @{ op = 'update'; action = 'status' }
    Note ("Updater: current={0}; latest={1}; available={2}" -f $update.current, $update.latest, $update.available)
    $tcp.Close()
  } catch { Note "ERROR talking to the engine: $($_.Exception.Message)" }
}
if ($started) {
  Note "`n--- engine output ---"
  Get-Content $engineOut, $engineErr -Tail 40 -ErrorAction SilentlyContinue | ForEach-Object { Note $_ }
}

Note "`n--- Hardware checks already performed ---"
Write-Host 'Choose skipped for anything you have not tried yet.'
Check 'Windows ASIO' 'Did ASIO input, output and channel mapping work with your interface?'
Check 'Virtual cable' 'Did a SoundBar bus reach the recording app via your virtual cable?'
Check 'App capture' 'Was the captured app heard once and audible after SoundBar quit?'
Check 'Add-on lifecycle' 'Could you install, disable, remove and reinstall the same app?'
Check 'Installer update' 'Did the update install a newer version and retain your settings?'

$file = Join-Path ([Environment]::GetFolderPath('Desktop')) ("SoundBar-Selftest-{0}.txt" -f (Get-Date -Format 'yyyy-MM-dd_HH-mm'))
$report | Set-Content -Encoding UTF8 $file
Write-Host "`nReport saved: $file"
Write-Host 'Please send this file to the SoundBar developers.'
Read-Host 'Press Enter to close'

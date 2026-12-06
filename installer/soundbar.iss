; SoundBar installer (Inno Setup 6) – architecture.md E5.
;   iscc /DAppVersion=1.0.0-alpha.6 /DSourceDir=..\dist\app /DOutputDir=..\dist\release /DDriverSigning=test installer\soundbar.iss
; The user picks the console design here (A channel strips, B matrix, C focus); it is written to
; {app}\defaults.json and applied by the engine on its first start (setting ui.console_design).

#ifndef AppVersion
  #define AppVersion "0.0.0-dev"
#endif
#ifndef SourceDir
  #define SourceDir "..\dist\app"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist\release"
#endif
; "microsoft" = attestation-signed driver package, "test" = test-signed (driver/build.ps1 writes signed.txt)
#ifndef DriverSigning
  #define DriverSigning "test"
#endif

[Setup]
AppId={{7B0C7F3E-5A41-4C47-9D0E-50554E444241}
AppName=SoundBar
AppVersion={#AppVersion}
AppPublisher=SoundBar
AppPublisherURL=https://github.com/Kuschel-code/SoundBar
AppSupportURL=https://github.com/Kuschel-code/SoundBar/issues
DefaultDirName={autopf}\SoundBar
DefaultGroupName=SoundBar
DisableProgramGroupPage=yes
OutputDir={#OutputDir}
OutputBaseFilename=SoundBar-Setup-{#AppVersion}
SetupIconFile=..\shell\soundbar.ico
UninstallDisplayIcon={app}\bin\soundbar.exe
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
MinVersion=10.0.19041
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "autostart"; Description: "Start the SoundBar engine when I sign in"; GroupDescription: "Startup:"
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Shortcuts:"; Flags: unchecked
#if DriverSigning == "microsoft"
Name: "driver"; Description: "Install the SoundBar virtual audio devices (inputs, outputs, cables)"; GroupDescription: "Driver:"
#else
Name: "driver"; Description: "Own virtual audio devices (optional, only in Windows test mode). Not needed: app sound works without a driver, and VB-CABLE gives you a virtual microphone"; GroupDescription: "Driver:"; Flags: unchecked
#endif

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{group}\SoundBar"; Filename: "{app}\bin\soundbar.exe"
Name: "{group}\SoundBar Self-test"; Filename: "{sys}\WindowsPowerShell\v1.0\powershell.exe"; \
  Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{app}\bin\soundbar-selftest.ps1"""; WorkingDir: "{app}\bin"
Name: "{autodesktop}\SoundBar"; Filename: "{app}\bin\soundbar.exe"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "SoundBar Engine"; \
  ValueData: """{app}\bin\soundbar-engine.exe"""; Flags: uninsdeletevalue; Tasks: autostart

[Run]
Filename: "{app}\bin\soundbar-helper.exe"; Parameters: "driver-install ""{app}\driver\sbaudio.inf"""; \
  StatusMsg: "Installing the virtual audio devices …"; Flags: runhidden waituntilterminated; Tasks: driver
Filename: "{sys}\regsvr32.exe"; Parameters: "/s ""{app}\bin\soundbar_asio64.dll"""; StatusMsg: "Registering the virtual ASIO driver …"; \
  Flags: runhidden waituntilterminated; Check: FileExists(ExpandConstant('{app}\bin\soundbar_asio64.dll'))
Filename: "https://vb-audio.com/Cable/"; Description: "Get VB-CABLE (free virtual microphone for Discord, OBS …) – opens vb-audio.com"; Flags: shellexec postinstall skipifsilent unchecked
Filename: "{app}\bin\soundbar.exe"; Description: "Start SoundBar"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{sys}\taskkill.exe"; Parameters: "/IM soundbar.exe /F"; Flags: runhidden; RunOnceId: "StopWindow"
Filename: "{sys}\taskkill.exe"; Parameters: "/IM soundbar-engine.exe /F"; Flags: runhidden; RunOnceId: "StopEngine"
Filename: "{sys}\regsvr32.exe"; Parameters: "/u /s ""{app}\bin\soundbar_asio64.dll"""; Flags: runhidden waituntilterminated; RunOnceId: "UnregisterAsio"
Filename: "{app}\bin\soundbar-helper.exe"; Parameters: "driver-remove ""{app}\driver\sbaudio.inf"""; Flags: runhidden waituntilterminated; RunOnceId: "RemoveDriver"

[UninstallDelete]
Type: files; Name: "{app}\defaults.json"

[Code]
var
  DesignPage: TInputOptionWizardPage;

procedure InitializeWizard;
begin
  DesignPage := CreateInputOptionPage(wpSelectTasks,
    'Console design', 'How should the SoundBar console look?',
    'All three designs show the same mixer. You can switch at any time under Settings → Console design.',
    True, False);
  DesignPage.Add('A – Channel strips: a classic console, channels side by side, buses on the right');
  DesignPage.Add('B – Matrix: routing first, inputs × outputs with a level per cell');
  DesignPage.Add('C – Focus: one channel large, for streamers with soundboard and scenes');
  DesignPage.SelectedValueIndex := 0;
end;

function DesignKey: String;
begin
  case DesignPage.SelectedValueIndex of
    1: Result := 'matrix';
    2: Result := 'focus';
  else
    Result := 'strips';
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
    SaveStringToFile(ExpandConstant('{app}\defaults.json'),
      '{"format": 1, "values": {"ui.console_design": "' + DesignKey + '"}}', False);
end;

[Setup]
AppName=Zipsy
AppVersion=26.12.1
AppPublisher=Zipsy
DefaultDirName={localappdata}\Programs\Zipsy
DisableDirPage=yes
DisableProgramGroupPage=yes
CreateAppDir=no
Uninstallable=no
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.19041
SetupIconFile=..\..\CPP\7zip\UI\FileManager\Zipsy.ico
OutputBaseFilename=Zipsy-26.12.1-Windows-x64-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "chinesesimplified"; MessagesFile: "compiler:Languages\ChineseSimplified.isl"

[Files]
Source: "{#PayloadDir}\*"; DestDir: "{tmp}\Zipsy"; Flags: recursesubdirs createallsubdirs deleteafterinstall

[Code]
procedure CurStepChanged(CurStep: TSetupStep);
var
  ExitCode: Integer;
begin
  if CurStep = ssPostInstall then
  begin
    if not Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
      '-NoProfile -NonInteractive -ExecutionPolicy Bypass -File "' +
      ExpandConstant('{tmp}\Zipsy\Install.ps1') + '"', '', SW_HIDE,
      ewWaitUntilTerminated, ExitCode) then
      RaiseException('Could not start the Zipsy installation.');
    if ExitCode <> 0 then
      RaiseException(Format('Zipsy installation failed (exit code %d).', [ExitCode]));
  end;
end;

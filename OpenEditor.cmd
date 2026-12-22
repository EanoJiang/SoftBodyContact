@echo off
setlocal EnableExtensions DisableDelayedExpansion
call "%~dp0Paths.cmd"
call "%~dp0BuildEditor.cmd" ensure
if errorlevel 1 exit /b 1
start "" /D "%~dp0" "%UE59%\Engine\Binaries\Win64\UnrealEditor.exe" "%~dp0SoftBodyContact.uproject" -d3d12 -NoLiveCoding -ini:EditorPerProjectUserSettings:[/Script/ModelContextProtocol.ModelContextProtocolSettings]:bAutoStartServer=False

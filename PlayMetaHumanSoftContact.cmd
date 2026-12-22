@echo off
setlocal EnableExtensions DisableDelayedExpansion
call "%~dp0Paths.cmd"
call "%~dp0BuildEditor.cmd" ensure
if errorlevel 1 exit /b 1
start "" /D "%~dp0" "%UE59%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%~dp0SoftBodyContact.uproject" /Game/MetaHumanTest/Maps/MetaHumanSoftContactSandbox -SoftMetaHuman -game -d3d12 -windowed -ResX=1440 -ResY=810 -NoSplash -NoLiveCoding -NoScreenMessages %*

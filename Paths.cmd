@echo off
rem Optional override for a custom UE 5.9 installation. Remove "rem " and set your engine root.
rem set "UE59=C:\Program Files\Epic Games\UE_5.9"
if not defined UE59 if exist "%ProgramFiles%\Epic Games\UE_5.9\Engine\Build\BatchFiles\Build.bat" set "UE59=%ProgramFiles%\Epic Games\UE_5.9"
if not defined UE59 if exist "D:\EpicGame\UE_5.9\Engine\Build\BatchFiles\Build.bat" set "UE59=D:\EpicGame\UE_5.9"
if not defined UE59 if exist "D:\Epic Games\UE_5.9\Engine\Build\BatchFiles\Build.bat" set "UE59=D:\Epic Games\UE_5.9"
if not defined UE59 if exist "C:\Epic Games\UE_5.9\Engine\Build\BatchFiles\Build.bat" set "UE59=C:\Epic Games\UE_5.9"
exit /b 0

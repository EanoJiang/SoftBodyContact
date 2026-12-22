@echo off
setlocal EnableExtensions DisableDelayedExpansion
call "%~dp0Paths.cmd"
if not defined UE59 goto :noengine
if not exist "%UE59%\Engine\Build\BatchFiles\Build.bat" goto :noengine
pushd "%~dp0" || exit /b 1
if /I "%~1"=="ensure" if exist "Binaries\Win64\UnrealEditor-SoftBodyContact.dll" if exist "Plugins\SoftBodyContactDeformer\Binaries\Win64\UnrealEditor-SoftBodyContactDeformer.dll" goto :done
echo Building SoftBodyContactEditor for Unreal Engine 5.9...
call "%UE59%\Engine\Build\BatchFiles\Build.bat" SoftBodyContactEditor Win64 Development -Project="%~dp0SoftBodyContact.uproject" -WaitMutex -NoHotReloadFromIDE -NoXGE -MaxParallelActions=3
if errorlevel 1 goto :fail
if not exist "Binaries\Win64\UnrealEditor-SoftBodyContact.dll" goto :fail
if not exist "Plugins\SoftBodyContactDeformer\Binaries\Win64\UnrealEditor-SoftBodyContactDeformer.dll" goto :fail
echo Ready. Run PlayMetaHumanSoftContact.cmd, PlaySoftContact.cmd, or OpenEditor.cmd.
:done
popd
exit /b 0
:noengine
echo Unreal Engine 5.9 not found. Set UE59 in Paths.cmd.
goto :stop
:fail
popd
:stop
echo SoftBodyContact build failed. See messages above.
if /I not "%~1"=="unattended" pause
exit /b 1

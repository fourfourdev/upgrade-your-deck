@echo off
rem Records everything a controller sends, step by step. It only listens. Optional: part of the MIDI name, for example  Diagnose.cmd FLX10
set "EXE=%~dp0player.exe"
if not exist "%EXE%" set "EXE=%~dp0build\Release\player.exe"
if not exist "%EXE%" (echo   player.exe is missing. Unpack the whole ZIP first. In the source folder, run build.ps1. & pause & exit /b 1)
"%EXE%" --diagnose %* --data "%~dp0data"
echo.
pause

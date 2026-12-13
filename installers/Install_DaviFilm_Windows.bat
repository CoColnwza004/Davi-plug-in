@echo off
setlocal
title DaviFilm installer
rem ===========================================================================
rem  DaviFilm installer for Windows - double-click to install
rem  Installs: OFX plug-in  -> C:\Program Files\Common Files\OFX\Plugins
rem            DCTL + LUTs  -> C:\ProgramData\Blackmagic Design\DaVinci Resolve\Support\LUT\DaviFilm
rem  Option /silent : no prompts (used by the automated test)
rem ===========================================================================
set "SILENT="
if /I "%~1"=="/silent" set "SILENT=1"

rem --- ask for administrator rights ---------------------------------------
net session >nul 2>&1
if errorlevel 1 (
  echo Requesting administrator permission...
  powershell -NoProfile -Command "Start-Process -FilePath \"%~f0\" -Verb RunAs"
  exit /b
)

set "SRC=%~dp0"
if not exist "%SRC%OFX\DaviFilm.ofx.bundle" (
  echo.
  echo  ERROR: cannot find OFX\DaviFilm.ofx.bundle next to this file.
  echo  Please EXTRACT the zip first ^(right-click the zip - Extract All^),
  echo  then double-click Install_DaviFilm_Windows.bat inside the extracted folder.
  echo.
  if not defined SILENT pause
  exit /b 1
)

tasklist /FI "IMAGENAME eq Resolve.exe" 2>nul | find /I "Resolve.exe" >nul
if not errorlevel 1 (
  echo  DaVinci Resolve is running. Please close it, then press any key.
  if not defined SILENT pause >nul
)

set "OFXDIR=%CommonProgramFiles%\OFX\Plugins"
set "LUTDIR=%ProgramData%\Blackmagic Design\DaVinci Resolve\Support\LUT\DaviFilm"

echo.
echo  [1/2] OFX plug-in  -^>  %OFXDIR%
if exist "%OFXDIR%\DaviFilm.ofx.bundle" rmdir /S /Q "%OFXDIR%\DaviFilm.ofx.bundle"
xcopy "%SRC%OFX\DaviFilm.ofx.bundle" "%OFXDIR%\DaviFilm.ofx.bundle\" /E /I /Y /Q >nul
if errorlevel 1 goto :fail

echo  [2/2] DCTL + LUTs  -^>  %LUTDIR%
if exist "%LUTDIR%" rmdir /S /Q "%LUTDIR%"
xcopy "%SRC%DCTL_DaviFilm" "%LUTDIR%\" /E /I /Y /Q >nul
if errorlevel 1 goto :fail
if exist "%SRC%LUTs" xcopy "%SRC%LUTs" "%LUTDIR%\LUTs\" /E /I /Y /Q >nul
if errorlevel 1 goto :fail

echo.
echo  DONE!  Open DaVinci Resolve - Color page - Effects - "DaviFilm".
echo  DCTL / LUTs: right-click a node - LUT - DaviFilm  (or ResolveFX DCTL effect).
echo.
if not defined SILENT pause
exit /b 0

:fail
echo.
echo  Installation FAILED. Make sure DaVinci Resolve is closed and try again.
if not defined SILENT pause
exit /b 1

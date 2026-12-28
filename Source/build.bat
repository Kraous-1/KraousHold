@echo off
setlocal EnableExtensions
rem ===================================================================================================
rem  Kraous Hold SKSE plugin - one-click build (v0.4.0+: the GPL CommonLibSSE-NG, one DLL for Skyrim 1.5.97 / 1.6.x / 1.7.x).
rem  The old build on the MIT library (v0.3.2) is build_mit.bat.
rem  First run with the GPL library: copies it from Lightbringer's folder (read only; or downloads the same pinned commit),
rem  and builds it (about 10-30 min; needs the internet once for two small parts the library fetches). Later runs take a
rem  minute or two. Run it ONCE (one window).
rem  Logs: build_log.txt (steps) + logs\*.log (compiler output). Result: dist\SKSE\Plugins\KraousHold.dll
rem ===================================================================================================
cd /d "%~dp0"
set "ROOT=%~dp0"
if not exist logs mkdir logs
set "LOG=%ROOT%build_log.txt"
rem the pinned CommonLibSSE-NG commit (release 20.1.0, 2026-12-13) - the same one as Lightbringer v0.25
set "CLIB_SHA=ea5d53a6422ac604d8dbfaf245c09775ea8a9445"
set VSCMD_SKIP_SENDTELEMETRY=1
set VCPKG_DISABLE_METRICS=1
echo ==== KraousHold SKSE build  %date% %time% ==== > "%LOG%"

echo [1/5] Looking for Visual Studio...
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSDIR="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR goto :novs
echo VS: %VSDIR% >> "%LOG%"
where git >nul 2>&1 || set "PATH=%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\TeamFoundation\Team Explorer\Git\cmd;%PATH%"
where git >nul 2>&1 || goto :nogit

echo [2/5] vcpkg (package manager)...
rem Same vcpkg as Lightbringer (commit c424a39c3297a88fd83c6c797fcc3be932afed2a), so the libraries are the same versions.
rem 1) copy Lightbringer's vcpkg (robocopy only READS the source; buildtrees and packages are left out - vcpkg remakes them)
set "LBV=%ROOT%..\..\..\..\Lightbringer\_work\skse\Lightbringer\vcpkg"
if not exist "vcpkg\vcpkg.exe" if exist "%LBV%\vcpkg.exe" (
  echo       copying vcpkg from the Lightbringer folder ^(a few minutes^)...
  robocopy "%LBV%" "%ROOT%vcpkg" /E /XD buildtrees packages /R:1 /W:1 /NFL /NDL /NP > "logs\vcpkg_copy.log" 2>&1
  echo vcpkg copied from Lightbringer >> "%LOG%"
)
rem 2) no Lightbringer folder: download the same vcpkg commit
if not exist "vcpkg\vcpkg.exe" (
  if not exist "vcpkg\.git" (
    git init vcpkg > "logs\vcpkg_clone.log" 2>&1
    git -C vcpkg remote add origin https://github.com/microsoft/vcpkg.git >> "logs\vcpkg_clone.log" 2>&1
    git -C vcpkg fetch --depth 1 origin c424a39c3297a88fd83c6c797fcc3be932afed2a >> "logs\vcpkg_clone.log" 2>&1
    git -C vcpkg checkout FETCH_HEAD >> "logs\vcpkg_clone.log" 2>&1
  )
  call "vcpkg\bootstrap-vcpkg.bat" -disableMetrics > "logs\vcpkg_bootstrap.log" 2>&1
)
if not exist "vcpkg\vcpkg.exe" goto :novcpkg
set "KH_VCPKG=%ROOT%vcpkg"
for /f "usebackq delims=" %%h in (`git -C vcpkg rev-parse HEAD`) do set "VCPKG_SHA=%%h"
> vcpkg-configuration.json echo {"default-registry": {"kind": "builtin", "baseline": "%VCPKG_SHA%"}}
echo vcpkg OK, baseline %VCPKG_SHA% >> "%LOG%"

echo [3/5] CommonLibSSE-NG (GPL, pinned: release 20.1.0 = commit %CLIB_SHA%)...
rem v0.4.0 (2026-12-13, Kraous: support Skyrim 1.7): the DLL is built on the GPL CommonLibSSE-NG (alandtse). ONE DLL then runs on
rem SE 1.5.97, AE 1.6.x (GOG 1.6.1179, Steam 1.6.1170) and AE 1.7.x. The library changes every week: it is PINNED to one commit.
rem To move to a newer release: read tools\gpl_port\README.txt first (the checks to repeat), then change CLIB_SHA above and
rem delete extern\CommonLibSSE-NG-GPL. The DLL source is GPL-3.0-or-later from v0.4.0 on.
rem 1) copy Lightbringer's copy of the library (robocopy only READS the source), with its .git folder (the commit check needs it)
set "LBC=%ROOT%..\..\..\..\Lightbringer\_work\skse\Lightbringer\extern\CommonLibSSE-NG-GPL"
if not exist "extern\CommonLibSSE-NG-GPL\CMakeLists.txt" if exist "%LBC%\CMakeLists.txt" (
  echo       copying CommonLibSSE-NG from the Lightbringer folder...
  robocopy "%LBC%" "%ROOT%extern\CommonLibSSE-NG-GPL" /E /R:1 /W:1 /NFL /NDL /NP > "logs\clib_gpl_copy.log" 2>&1
  echo CommonLibSSE-NG GPL copied from Lightbringer >> "%LOG%"
)
if exist "extern\CommonLibSSE-NG-GPL\CMakeLists.txt" goto :haveclib
rem 2) no Lightbringer folder: download the same commit
if not exist extern mkdir extern
git init "extern\CommonLibSSE-NG-GPL" > "logs\clib_gpl.log" 2>&1
git -C "extern\CommonLibSSE-NG-GPL" remote add origin https://github.com/alandtse/CommonLibVR.git >> "logs\clib_gpl.log" 2>&1
git -C "extern\CommonLibSSE-NG-GPL" fetch --depth 1 origin %CLIB_SHA% >> "logs\clib_gpl.log" 2>&1
git -C "extern\CommonLibSSE-NG-GPL" checkout FETCH_HEAD >> "logs\clib_gpl.log" 2>&1
git -C "extern\CommonLibSSE-NG-GPL" submodule update --init --depth 1 >> "logs\clib_gpl.log" 2>&1
:haveclib
if not exist "extern\CommonLibSSE-NG-GPL\CMakeLists.txt" goto :noclib
rem the folder must hold exactly the pinned commit (the engine-call checks were made against it)
set "CLIB_HEAD="
for /f "usebackq delims=" %%h in (`git -C "extern\CommonLibSSE-NG-GPL" rev-parse HEAD`) do set "CLIB_HEAD=%%h"
if /i not "%CLIB_HEAD%"=="%CLIB_SHA%" goto :wrongclib
rem and it must not have the line that broke 4.39.3 (tools\clib_patch\README.txt)
findstr /C:"Unk_8C(void);" "extern\CommonLibSSE-NG-GPL\include\RE\T\TESObjectREFR.h" >nul 2>&1
if not errorlevel 1 goto :wrongclib
echo CommonLibSSE-NG GPL OK, commit %CLIB_HEAD% >> "%LOG%"
rem the source must be the ported one (v0.4.0+): v0.3.2 and older only belong to the MIT library (build_mit.bat)
findstr /C:"SPDX-License-Identifier: GPL-3.0-or-later" "src\main.cpp" >nul 2>&1
if errorlevel 1 goto :oldsrc

echo [4/5] Building (leave this window open)...
if exist "dist\SKSE\Plugins\KraousHold.dll" del /q "dist\SKSE\Plugins\KraousHold.dll"
call :build latest "" build_gpl
if exist "%ROOT%dist\SKSE\Plugins\KraousHold.dll" goto :ok
echo       newest compiler failed - trying the VS 2022 compiler (v143 14.44)...
call :build v143 "-vcvars_ver=14.44" build143_gpl
if exist "%ROOT%dist\SKSE\Plugins\KraousHold.dll" goto :ok
goto :fail

rem ---------------------------------------------------------------------------------------------------
:build
setlocal
echo ==== toolset %~1  %time% ==== >> "%LOG%"
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" %~2 > "%ROOT%logs\%~3_vcvars.log" 2>&1
cd /d "%ROOT%"
where cl >nul 2>&1 || goto :buildfail
rem vcvars points VCPKG_ROOT at Visual Studio's own vcpkg - use ours
set "VCPKG_ROOT=%KH_VCPKG%"
if exist "%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe" set "PATH=%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
set "OUTDIR=%~3"
where ninja >nul 2>&1 && goto :ninja
set "OUTDIR=%~3\Release"
echo   configuring (Visual Studio generator)... >> "%LOG%"
if "%~1"=="v143" (set "TS=-T v143") else (set "TS=")
cmake -S . -B %~3 -G "Visual Studio 18 2026" -A x64 %TS% "-DCMAKE_TOOLCHAIN_FILE=%KH_VCPKG%\scripts\buildsystems\vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows-static-md > "logs\%~3_configure.log" 2>&1
if errorlevel 1 goto :buildfail
goto :compile
:ninja
echo   configuring (Ninja)... >> "%LOG%"
cmake -S . -B %~3 -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_TOOLCHAIN_FILE=%KH_VCPKG%\scripts\buildsystems\vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows-static-md > "logs\%~3_configure.log" 2>&1
if errorlevel 1 goto :buildfail
:compile
echo   compiling... (logs\%~3_build.log) >> "%LOG%"
cmake --build %~3 --config Release > "logs\%~3_build.log" 2>&1
if errorlevel 1 goto :buildfail
if not exist "%OUTDIR%\KraousHold.dll" goto :buildfail
if not exist "dist\SKSE\Plugins" mkdir "dist\SKSE\Plugins"
copy /y "%OUTDIR%\KraousHold.dll" "dist\SKSE\Plugins\KraousHold.dll" >nul
if exist "%OUTDIR%\KraousHold.pdb" copy /y "%OUTDIR%\KraousHold.pdb" "dist\SKSE\Plugins\KraousHold.pdb" >nul
echo   built with toolset %~1 >> "%LOG%"
endlocal
exit /b 0
:buildfail
echo   toolset %~1 FAILED - see logs\%~3_*.log >> "%LOG%"
endlocal
exit /b 1

rem ---------------------------------------------------------------------------------------------------
:ok
echo [5/5] Done: dist\SKSE\Plugins\KraousHold.dll
echo ==== BUILD OK  %date% %time% ==== >> "%LOG%"
rem a bat that calls this sets KH_NOPAUSE=1 so it does not sit at "press any key"
if not defined KH_NOPAUSE pause
exit /b 0

:novs
echo Visual Studio with C++ was not found. >> "%LOG%"
goto :fail
:nogit
echo git was not found. >> "%LOG%"
goto :fail
:novcpkg
echo vcpkg setup failed - see logs\vcpkg_*.log >> "%LOG%"
goto :fail
:noclib
echo CommonLibSSE-NG was not copied or downloaded - see logs\clib_gpl_copy.log and logs\clib_gpl.log >> "%LOG%"
goto :fail
:oldsrc
echo src\main.cpp is not the v0.4.0+ source (it has no GPL license line) - not building it against the GPL library. >> "%LOG%"
goto :fail
:wrongclib
echo extern\CommonLibSSE-NG-GPL is not the pinned commit %CLIB_SHA% (it is %CLIB_HEAD%) - not building. >> "%LOG%"
echo extern\CommonLibSSE-NG-GPL is not the pinned library version: delete that folder and run again (it is copied or downloaded again).
goto :fail

:fail
echo BUILD FAILED - see build_log.txt and the logs folder (Claude will read them).
echo ==== BUILD FAILED  %date% %time% ==== >> "%LOG%"
if not defined KH_NOPAUSE pause
exit /b 1

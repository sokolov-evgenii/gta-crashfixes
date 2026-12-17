@echo off
rem Builds every fix (.asi, x86) and the gtadetect tool (x86 and x64) into .\build\
rem Needs Visual Studio 2019 or newer (or the Build Tools) with the "Desktop development with C++" workload.
setlocal
cd /d "%~dp0"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (echo vswhere.exe not found - install Visual Studio or the Build Tools & exit /b 1)
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo no Visual Studio with the C++ tools found & exit /b 1)
set "VCVARS=%VSDIR%\VC\Auxiliary\Build\vcvarsall.bat"

if not exist build mkdir build
if not exist build\obj mkdir build\obj
set FAIL=0
del /q build\*.asi build\*.exe build\*.log build\obj\*.exe 2>nul
set CFLAGS=/nologo /O2 /W4 /MT /GS /DNDEBUG /D_CRT_SECURE_NO_WARNINGS /Fo:build\obj\

rem ---- x86: the fixes and gtadetect.exe ----
setlocal
call "%VCVARS%" x86 >nul 2>&1 || (echo vcvarsall x86 failed & exit /b 1)
for %%F in (VCExitCameraFix SAScriptCommandFix SAVorbisStubFix SAFrameUnlinkFix) do (
    cl %CFLAGS% /LD fixes\%%F\%%F.c gamedetect\gamedetect.c /Fe:build\%%F.asi /link /DLL /NOIMPLIB /NOEXP >build\obj\%%F.txt 2>&1
    if exist build\%%F.asi (echo built   build\%%F.asi) else (echo FAILED  %%F & type build\obj\%%F.txt & set FAIL=1)
)
cl %CFLAGS% gamedetect\gtadetect.c gamedetect\gamedetect.c /Fe:build\gtadetect.exe >build\obj\gtadetect.txt 2>&1
if exist build\gtadetect.exe (echo built   build\gtadetect.exe) else (echo FAILED  gtadetect & type build\obj\gtadetect.txt & set FAIL=1)
rem unit tests of the exception-handler fixes (no game needed)
for %%T in (test_script_command test_vorbis_stub test_frame_unlink) do (
    cl %CFLAGS% tests\%%T.c gamedetect\gamedetect.c /Fe:build\obj\%%T.exe >build\obj\%%T.txt 2>&1
    if exist build\obj\%%T.exe (build\obj\%%T.exe || set FAIL=1) else (echo FAILED  %%T & type build\obj\%%T.txt & set FAIL=1)
)
endlocal & set FAIL=%FAIL%

rem ---- x64: gtadetect64.exe (the library itself is architecture-neutral) ----
setlocal
call "%VCVARS%" x64 >nul 2>&1 || (echo vcvarsall x64 failed & exit /b 1)
cl %CFLAGS% gamedetect\gtadetect.c gamedetect\gamedetect.c /Fe:build\gtadetect64.exe >build\obj\gtadetect64.txt 2>&1
if exist build\gtadetect64.exe (echo built   build\gtadetect64.exe) else (echo FAILED  gtadetect64 & type build\obj\gtadetect64.txt & set FAIL=1)
endlocal & set FAIL=%FAIL%

if "%FAIL%"=="1" (echo. & echo Some targets failed. & exit /b 1)
echo. & echo All targets built.
exit /b 0

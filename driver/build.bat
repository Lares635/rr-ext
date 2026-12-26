@echo off
setlocal enabledelayedexpansion
set "WDK=C:\Program Files (x86)\Windows Kits\10"
set "SRC=%~dp0"
set "VER="
for /f "delims=" %%d in ('dir /b /ad /o-n "%WDK%\Include" 2^>nul ^| findstr /r "^10\."') do if not defined VER set "VER=%%d"
if not defined VER (echo [ERROR] Keine WDK-Version gefunden & exit /b 1)

set "VSPATH="
for /f "delims=" %%i in ('"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath 2^>nul') do set "VSPATH=%%i"
if not defined VSPATH (echo [ERROR] Visual Studio nicht gefunden & exit /b 1)

set "MSVC="
for /f "delims=" %%d in ('dir /b /ad /o-n "%VSPATH%\VC\Tools\MSVC" 2^>nul') do if not defined MSVC set "MSVC=%VSPATH%\VC\Tools\MSVC\%%d"

set "INCLUDE=%WDK%\Include\%VER%\km;%WDK%\Include\%VER%\shared;%WDK%\Include\%VER%\ucrt;%MSVC%\include"
set "KLIB=%WDK%\Lib\%VER%\km\x64"
set "CLX=%MSVC%\bin\Hostx64\x64\cl.exe"
set "LNKX=%MSVC%\bin\Hostx64\x64\link.exe"

if not exist "%CLX%" (echo [ERROR] cl.exe fehlt: %CLX% & exit /b 1)
if not exist "%WDK%\Include\%VER%\km\ntddk.h" (echo [ERROR] km-Header fehlen in %VER% & exit /b 1)

del /q "%SRC%*.obj" "%SRC%rrkm.sys" 2>nul
"%CLX%" /c /nologo /W3 /O2 /GS- /Zl /std:c17 /D_AMD64_ /DAMD64 /D_WIN64 /DWIN32=100 /D_WIN32_WINNT=0x0A00 /DNT /Fo"%SRC%rrkm.obj" "%SRC%rrkm.c" || goto fail
"%LNKX%" /nologo /DRIVER /SUBSYSTEM:NATIVE /MACHINE:X64 /ENTRY:GsDriverEntry /NODEFAULTLIB /OPT:REF /OPT:ICF /OUT:"%SRC%rrkm.sys" "%SRC%rrkm.obj" "%KLIB%\ntoskrnl.lib" "%KLIB%\BufferOverflowK.lib" "%KLIB%\hal.lib" || goto fail
echo [OK] rrkm.sys
exit /b 0

:fail
echo BUILD_FAIL
exit /b 1

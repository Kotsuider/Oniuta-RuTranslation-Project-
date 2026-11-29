@echo off
setlocal
cd /d "%~dp0"
if defined MINGW32_BIN set "PATH=%MINGW32_BIN%;%PATH%"
if not defined MINGW32_BIN if exist "C:\msys64\mingw32\bin\gcc.exe" set "PATH=C:\msys64\mingw32\bin;%PATH%"
where gcc.exe >nul 2>nul
if errorlevel 1 goto missing
where windres.exe >nul 2>nul
if errorlevel 1 goto missing
for /f %%T in ('gcc.exe -dumpmachine') do set "TARGET=%%T"
if /i not "%TARGET:~0,4%"=="i686" (
    echo [ERROR] A 32-bit i686 MinGW compiler is required; found %TARGET%.
    exit /b 1
)
if not exist .build mkdir .build
windres.exe --codepage=65001 -i dialogs_ru.rc -o .build\dialogs_ru.o
if errorlevel 1 exit /b 1
set "DLL_OUTPUT=..\version.dll"
if not "%~1"=="" set "DLL_OUTPUT=%~1"
gcc.exe -O2 -shared -s -o "%DLL_OUTPUT%" version.c version.def .build\dialogs_ru.o -lversion -lgdi32 -luser32 -Wl,--enable-stdcall-fixup
if errorlevel 1 exit /b 1
echo [OK] Built %DLL_OUTPUT%.
exit /b 0
:missing
echo [ERROR] Install MinGW32 and set MINGW32_BIN to its bin directory.
exit /b 1

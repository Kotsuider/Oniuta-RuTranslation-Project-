@echo off
setlocal
cd /d "%~dp0"
if defined MINGW32_BIN set "PATH=%MINGW32_BIN%;%PATH%"
if not defined MINGW32_BIN if exist "C:\msys64\mingw32\bin\gcc.exe" set "PATH=C:\msys64\mingw32\bin;%PATH%"
if not exist .build mkdir .build
windres.exe --codepage=65001 -i dialogs_ru.rc -o .build\dialogs_ru.o
if errorlevel 1 exit /b 1
gcc.exe -O2 -o .build\test_native_cyrillic.exe test_native_cyrillic.c .build\dialogs_ru.o -lversion -lgdi32 -luser32 -Wl,--image-base,0x30000000,--disable-dynamicbase
if errorlevel 1 exit /b 1
.build\test_native_cyrillic.exe %*
if errorlevel 1 exit /b 1
gcc.exe -O2 -o .build\test_system_dialogs.exe test_system_dialogs.c .build\dialogs_ru.o -lversion -lgdi32 -luser32 -lcomctl32
if errorlevel 1 exit /b 1
.build\test_system_dialogs.exe
if errorlevel 1 exit /b 1
echo [OK] All native and dialog tests passed.

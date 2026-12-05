@echo off
rem Launches the compiled Character Sprite SDK.
setlocal
cd /d "%~dp0"

if exist "Build\CharacterSDK.exe" (
    start "" "Build\CharacterSDK.exe"
    exit /b 0
)

echo CharacterSDK.exe was not found.
echo.
echo Build it once with:
echo   cmake -S ObjectKartSDK -B ObjectKartSDK\Build -G "MinGW Makefiles"
echo   cmake --build ObjectKartSDK\Build -j 4
echo.
pause

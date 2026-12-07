@echo off
setlocal
cmake -S "%~dp0." -B "%~dp0build-windows" -A x64 %*
if errorlevel 1 exit /b %errorlevel%
cmake --build "%~dp0build-windows" --config Release
if errorlevel 1 exit /b %errorlevel%
if not exist "C:\ntbin\" (
    mkdir "C:\ntbin" || exit /b 1
)
copy /y "%~dp0build-windows\Release\brie.exe" "C:\ntbin\b.exe" >nul || exit /b 1
echo Installed C:\ntbin\b.exe
exit /b %errorlevel%

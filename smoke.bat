@echo off
rem Build Brie and run its regression tests on Windows.
rem Extra arguments are passed to ctest, for example: smoke.bat -R editor
rem Uses its own build directory and does not install b.exe.
setlocal
set "build=%~dp0build-smoke-windows"
cmake -S "%~dp0." -B "%build%" -A x64 -DBRIE_COPY_TO_BIN=OFF
if errorlevel 1 exit /b 1
cmake --build "%build%" --config Release --parallel
if errorlevel 1 exit /b 1
pushd "%build%" || exit /b 1
ctest -C Release --output-on-failure --no-tests=error %*
set "result=%errorlevel%"
popd
exit /b %result%

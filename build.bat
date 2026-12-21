@echo off
setlocal disabledelayedexpansion

if not exist "%~dp0build\" mkdir "%~dp0build" || exit /b 1
pushd "%~dp0build" || exit /b 1

set "flags=-std=c++23 -O0 -g -gcodeview -fuse-ld=radlink -Wl,/DEBUG:NONE,/RAD_DEBUG"
clang++ %flags% -Wl,/RAD_DEBUG_NAME:koacc.exe.rdi ..\src\koacc.cc ..\src\diagnostic.cc ..\src\lexer.cc ..\src\parser.cc ..\src\codegen.cc -o koacc.exe || goto fail

.\koacc.exe ..\test\main.cc > main.s || goto fail
clang++ %flags% -Wl,/RAD_DEBUG_NAME:main.exe.rdi main.s -o main.exe || goto fail
.\main.exe
if not "%errorlevel%"=="42" (
    echo FAIL: main returned %errorlevel%, expected 42
    goto fail
)
echo Passed main test.

powershell.exe -NoProfile -File ..\test\expressions.ps1 || goto fail
clang++ %flags% -Wl,/RAD_DEBUG_NAME:check.exe.rdi check.cc check.s -o check.exe || goto fail
.\check.exe || goto fail

popd
exit /b 0

:fail
popd
exit /b 1

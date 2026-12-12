@echo off
setlocal
where cl >nul 2>&1
if errorlevel 1 (
    echo Run this from the x86 Native Tools Command Prompt for Visual Studio.
    exit /b 1
)
pushd "%~dp0"
if not exist build mkdir build
cl /nologo /std:c++17 /utf-8 /W4 /O2 /MT /EHsc /DUNICODE /D_UNICODE /Fo:build\rq_trainer.obj /LD src\rq_trainer.cpp /link /OUT:runtime\rq_trainer.asi user32.lib gdi32.lib bcrypt.lib
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /W4 /O2 /MT /EHsc /DUNICODE /D_UNICODE /Fo:build\verify_writes.obj src\verify_writes.cpp /link /OUT:build\verify-writes.exe user32.lib gdi32.lib bcrypt.lib
if errorlevel 1 exit /b %errorlevel%
build\verify-writes.exe
if errorlevel 1 exit /b %errorlevel%
dumpbin /headers runtime\rq_trainer.asi | findstr /C:"14C machine"
exit /b %errorlevel%

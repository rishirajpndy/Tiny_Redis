@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsall.bat" x64
if errorlevel 1 (
    echo Failed to load MSVC environment
    exit /b 1
)
cl.exe tinyredis.cpp /EHsc /link ws2_32.lib /Fe:tinyredis.exe

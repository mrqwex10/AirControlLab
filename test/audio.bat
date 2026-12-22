@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
cd /d "%~dp0.."
if not exist build\aud mkdir build\aud
cl /nologo /std:c++17 /EHsc /DNOMINMAX test\audio_check.cpp /Fo:build\aud\ /Fe:build\audio_check.exe || exit /b 1
build\audio_check.exe
build\audio_check.exe apartment
dumpbin /nologo /exports "%APPDATA%\bakkesmod\bakkesmod\dll\pluginsdk.dll" > build\sdk_exports.txt

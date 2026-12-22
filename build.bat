@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
cd /d "%~dp0"
if not exist build\plug mkdir build\plug
set SDK=%APPDATA%\bakkesmod\bakkesmod\bakkesmodsdk
cl /nologo /MP /std:c++17 /EHsc /O2 /MD /W3 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /LD src\plugin.cpp third_party\imgui\imgui.cpp third_party\imgui\imgui_draw.cpp third_party\imgui\imgui_widgets.cpp /I"%SDK%\include" /Ithird_party /Ithird_party\imgui /Fo:build\plug\ /Fe:build\AirControlLab.dll /link /LIBPATH:"%SDK%\lib" || exit /b 1
dumpbin /nologo /exports build\AirControlLab.dll > build\exports.txt
dumpbin /nologo /imports build\AirControlLab.dll > build\imports.txt

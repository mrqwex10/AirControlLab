@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
cd /d "%~dp0"
if not exist build\prev mkdir build\prev
set I=third_party\imgui
cl /nologo /MP /std:c++17 /EHsc /O2 /W3 /wd4244 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /Ithird_party /I%I% test\preview.cpp %I%\imgui.cpp %I%\imgui_draw.cpp %I%\imgui_widgets.cpp %I%\imgui_impl_dx11.cpp /Fo:build\prev\ /Fe:build\preview.exe || exit /b 1
build\preview.exe
powershell -NoProfile -Command "Add-Type -A System.Drawing; gci build\preview_*.bmp | %%{ $b=[Drawing.Image]::FromFile($_.FullName); $b.Save($_.FullName.Replace('.bmp','.png')); $b.Dispose(); ri $_.FullName }"

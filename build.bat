@echo off
chcp 65001 >nul
rem 用 Visual Studio 2022 + Windows SDK 重新編譯（一般使用直接跑附的 EXE 即可）
setlocal
cd /d %~dp0
cmake -S . -B build -A x64
if errorlevel 1 goto :fail
cmake --build build --config Release
if errorlevel 1 goto :fail
copy /y build\Release\SurvivorsRO-Cpp-WGC.exe SurvivorsRO-Cpp-WGC.exe >nul
echo.
echo 完成：SurvivorsRO-Cpp-WGC.exe
goto :eof
:fail
echo.
echo 編譯失敗，請確認已安裝 Visual Studio 2022「使用 C++ 的桌面開發」與 Windows 10/11 SDK。
exit /b 1

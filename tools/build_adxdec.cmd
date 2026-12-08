@echo off
rem Builds tools\adxdec.exe with Visual Studio's cl (any VS 2022+ with the C++ tools).
setlocal
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do set VS=%%i
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cl /nologo /O2 /D_USE_MATH_DEFINES /Fe:"%~dp0adxdec.exe" /Fo:"%TEMP%\adxdec.obj" "%~dp0adxdec.c" || exit /b 1

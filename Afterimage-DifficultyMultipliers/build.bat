@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0"
if not exist build mkdir build
cl /nologo /O2 /MT /EHsc /W3 /GS /DNDEBUG /D_CRT_SECURE_NO_WARNINGS /LD native\mod.cpp native\proxy_xinput.cpp /Fobuild\ /Febuild\xinput1_3.dll /link /DEF:native\xinput1_3.def /NOLOGO /INCREMENTAL:NO kernel32.lib user32.lib
exit /b %errorlevel%

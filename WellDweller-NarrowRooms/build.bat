@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0"
if not exist build mkdir build
cl /nologo /O2 /W4 /EHsc /MT /LD src\narrowrooms.cpp /Fobuild\ /Fdbuild\ /link /DLL /OUT:build\WellDwellerNarrowRooms.asi /PDBALTPATH:%%_PDB%% user32.lib
exit /b %errorlevel%

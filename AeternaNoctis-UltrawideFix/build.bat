@echo off
setlocal
rem Builds build\version.dll (native loader, x64) and build\AeternaNoctisUltrawide.dll (managed part).
set VCVARS="C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
set CSC="C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\Roslyn\csc.exe"
if "%GAME%"=="" set GAME=C:\Program Files (x86)\Steam\steamapps\common\Aeterna Noctis
set M=%GAME%\Aeterna Noctis_Data\Managed
cd /d "%~dp0"
if not exist build mkdir build

call %VCVARS% >nul || exit /b 1
ml64 /nologo /c /Fobuild\proxy_asm.obj native\proxy.asm || exit /b 1
cl /nologo /std:c++17 /O2 /MT /EHsc /W3 /GS- /D_CRT_SECURE_NO_WARNINGS /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
   /Fobuild\ /Fdbuild\ native\main.cpp native\proxy.cpp build\proxy_asm.obj ^
   /LD /Febuild\version.dll /link /DEF:native\version.def kernel32.lib user32.lib || exit /b 1

%CSC% -nologo -noconfig -nostdlib -target:library -optimize -langversion:7.3 -warn:4 -nowarn:1701,1702 ^
   -out:build\AeternaNoctisUltrawide.dll ^
   -r:"%M%\mscorlib.dll" -r:"%M%\netstandard.dll" -r:"%M%\System.dll" -r:"%M%\System.Core.dll" ^
   -r:"%M%\UnityEngine.CoreModule.dll" -r:"%M%\UnityEngine.UI.dll" -r:"%M%\UnityEngine.UIModule.dll" ^
   -r:"%M%\UnityEngine.IMGUIModule.dll" -r:"%M%\UnityEngine.InputLegacyModule.dll" ^
   -r:"%M%\UnityEngine.TextRenderingModule.dll" -r:"%M%\UnityEngine.VideoModule.dll" -r:"%M%\Unity.TextMeshPro.dll" ^
   -r:"%M%\Unity.RenderPipelines.Universal.Runtime.dll" -r:"%M%\Unity.RenderPipelines.Core.Runtime.dll" ^
   -r:"%M%\Assembly-CSharp.dll" -r:"%M%\Assembly-CSharp-firstpass.dll" ^
   src\*.cs || exit /b 1
exit /b 0

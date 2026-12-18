@echo off
rem MasterMix (NINE HANDS | DSP) : compilation locale Windows (CMake + Visual Studio 2022)
rem   build_windows.bat            compile, resultat dans dist\MasterMix.vst3
rem   build_windows.bat install    compile puis copie dans C:\Program Files\Common Files\VST3 (lancer en administrateur)
setlocal
cd /d "%~dp0"
set "HERE=%CD%"
if not "%HERE:~200,1%"=="" echo ATTENTION : chemin tres long, Windows limite les chemins a 260 caracteres. Rapprochez le dossier de la racine du disque.
if exist "build\_deps\juce-subbuild" if not exist "build\_deps\juce-src\CMakeLists.txt" rmdir /s /q "build\_deps"
cmake -B build -G "Visual Studio 17 2022" -A x64 || goto :err
cmake --build build --config Release || goto :err
if exist "dist\MasterMix.vst3" rmdir /s /q "dist\MasterMix.vst3"
xcopy /e /i /y /q "build\MasterMix_artefacts\Release\VST3\MasterMix.vst3" "dist\MasterMix.vst3" >nul || goto :err
echo.
echo OK : dist\MasterMix.vst3
if /i "%1"=="install" (
  xcopy /e /i /y /q "dist\MasterMix.vst3" "C:\Program Files\Common Files\VST3\MasterMix.vst3" >nul || goto :err
  echo Installe dans C:\Program Files\Common Files\VST3
)
exit /b 0
:err
echo.
echo ECHEC de la compilation.
exit /b 1

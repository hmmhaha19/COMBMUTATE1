@echo off
rem Voraussetzung: Visual Studio 2022 (Workload "Desktopentwicklung mit C++") und CMake
cmake -B build -G "Visual Studio 17 2022" -A x64 -DCOMBMUTATE_BUILD_TESTS=ON || goto :error
cmake --build build --config Release --parallel || goto :error
build\Release\dsp_test.exe || goto :error
echo.
echo Fertig. Plugin: build\CombMutate_artefacts\Release\VST3\Comb Mutate.vst3
echo Zum Installieren den Ordner "Comb Mutate.vst3" nach C:\Program Files\Common Files\VST3 kopieren.
goto :eof
:error
echo Fehler beim Bauen.
exit /b 1

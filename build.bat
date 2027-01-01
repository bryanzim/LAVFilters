@ECHO OFF

cmake -S . -B build\all -DLAV_BUILD_ALL=ON
IF ERRORLEVEL 1 EXIT /B 1

cmake --build build\all --config Release
IF ERRORLEVEL 1 EXIT /B 1

PAUSE

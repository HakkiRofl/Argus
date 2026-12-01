@echo off
rem === Argus: фоновая сборка (clang-cl + Ninja, Release) ===
rem Лог: cmake-build.log; маркеры в конце: BUILD_OK / CONFIGURE_FAILED / BUILD_FAILED
setlocal enabledelayedexpansion
cd /d "%~dp0"

set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" set "VCVARS=C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
call "%VCVARS%" >nul 2>&1

echo [%date% %time%] configure start > cmake-build.log
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release ^
      -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl ^
      -DCMAKE_POLICY_VERSION_MINIMUM=3.5 >> cmake-build.log 2>&1
if errorlevel 1 (
    echo CONFIGURE_FAILED >> cmake-build.log
    exit /b 1
)

echo [%date% %time%] build start >> cmake-build.log
cmake --build build -j >> cmake-build.log 2>&1
if errorlevel 1 (
    echo BUILD_FAILED >> cmake-build.log
    exit /b 1
)
echo BUILD_OK >> cmake-build.log
exit /b 0
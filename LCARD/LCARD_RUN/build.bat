@echo off
setlocal

cd /d "%~dp0"

set "GCC=gcc"
where gcc >nul 2>&1
if errorlevel 1 (
    if exist "C:\msys64\ucrt64\bin\gcc.exe" (
        set "GCC=C:\msys64\ucrt64\bin\gcc.exe"
        set "PATH=C:\msys64\ucrt64\bin;%PATH%"
    ) else if exist "C:\msys64\mingw64\bin\gcc.exe" (
        set "GCC=C:\msys64\mingw64\bin\gcc.exe"
        set "PATH=C:\msys64\mingw64\bin;%PATH%"
    ) else if exist "C:\mingw64\bin\gcc.exe" (
        set "GCC=C:\mingw64\bin\gcc.exe"
        set "PATH=C:\mingw64\bin;%PATH%"
    ) else (
        echo [ERROR] gcc not found! Please install MSYS2 UCRT64 or MinGW-w64.
        exit /b 1
    )
)

if not exist "bin" mkdir "bin"

set "CFLAGS=-Wall -Wextra -Werror -O2 -Ilibs"
set "CORE=libs\e502_ctrl.c libs\e502_sim.c"
set "LAB=libs\e502_ctrl.c libs\e502_sim.c libs\lab_electrode.c"
set "SIMPLE=libs\lcard_simple.c libs\e502_ctrl.c libs\e502_sim.c libs\lab_electrode.c"
set "UI_LIBS=libs\lab_ui.c -lgdi32 -lcomctl32 -lcomdlg32 -lshell32 -lm -mwindows"

echo ============================================================================
echo  Building LCARD_RUN (stand + 2 simple examples + 6 lab CLI + 2 GUI apps)
echo  Compiler: %GCC%
echo ============================================================================

echo [1/13] Building bin\stand_cli.exe ...
"%GCC%" %CFLAGS% src\main_cli.c %CORE% -lm -o bin\stand_cli.exe
if errorlevel 1 exit /b 1

echo [2/13] Building bin\stand_gui.exe ...
"%GCC%" %CFLAGS% src\main_gui.c %CORE% -lgdi32 -lcomctl32 -lshell32 -lm -mwindows -o bin\stand_gui.exe
if errorlevel 1 exit /b 1

echo [3/13] Building bin\test_stand.exe ...
"%GCC%" %CFLAGS% src\test_stand.c %CORE% -lm -o bin\test_stand.exe
if errorlevel 1 exit /b 1

echo [4/13] Building bin\ex00_simple_start.exe ...
"%GCC%" %CFLAGS% example\ex00_simple_start.c %SIMPLE% -lm -o bin\ex00_simple_start.exe
if errorlevel 1 exit /b 1

echo [5/13] Building bin\ex00_simple_electrodes.exe ...
"%GCC%" %CFLAGS% example\ex00_simple_electrodes.c %SIMPLE% -lm -o bin\ex00_simple_electrodes.exe
if errorlevel 1 exit /b 1

echo [6/13] Building bin\ex01_quickstart_channels.exe ...
"%GCC%" %CFLAGS% example\ex01_quickstart_channels.c %LAB% -lm -o bin\ex01_quickstart_channels.exe
if errorlevel 1 exit /b 1

echo [7/13] Building bin\ex02_lab_noise_and_drift.exe ...
"%GCC%" %CFLAGS% example\ex02_lab_noise_and_drift.c %LAB% -lm -o bin\ex02_lab_noise_and_drift.exe
if errorlevel 1 exit /b 1

echo [8/13] Building bin\ex03_lab_noise_spectrum.exe ...
"%GCC%" %CFLAGS% example\ex03_lab_noise_spectrum.c %LAB% -lm -o bin\ex03_lab_noise_spectrum.exe
if errorlevel 1 exit /b 1

echo [9/13] Building bin\ex04_lab_re_ce_two_freq.exe ...
"%GCC%" %CFLAGS% example\ex04_lab_re_ce_two_freq.c %LAB% -lm -o bin\ex04_lab_re_ce_two_freq.exe
if errorlevel 1 exit /b 1

echo [10/13] Building bin\ex05_lab_afc_pfc_sweep.exe ...
"%GCC%" %CFLAGS% example\ex05_lab_afc_pfc_sweep.c %LAB% -lm -o bin\ex05_lab_afc_pfc_sweep.exe
if errorlevel 1 exit /b 1

echo [11/13] Building bin\ex06_lab_electrode_series.exe ...
"%GCC%" %CFLAGS% example\ex06_lab_electrode_series.c %LAB% -lm -o bin\ex06_lab_electrode_series.exe
if errorlevel 1 exit /b 1

echo [12/13] Building bin\ex07_lab_ui_electrodes.exe ...
"%GCC%" %CFLAGS% example\ex07_lab_ui_electrodes.c %LAB% %UI_LIBS% -o bin\ex07_lab_ui_electrodes.exe
if errorlevel 1 exit /b 1

echo [13/13] Building bin\ex08_ui_template.exe ...
"%GCC%" %CFLAGS% example\ex08_ui_template.c %CORE% %UI_LIBS% -o bin\ex08_ui_template.exe
if errorlevel 1 exit /b 1

echo.
echo [OK] All 13 executables built successfully in bin\
exit /b 0

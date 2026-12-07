@echo off
setlocal
rem Compila o projeto a partir da pasta onde este arquivo esta.
pushd "%~dp0" || exit /b 1
set "project_dir=%CD%"
set "short_drive="

rem Os caminhos do Pico SDK podem ultrapassar o limite do Windows.
for %%D in (Q R S T U W X Y Z) do (
    if not defined short_drive if not exist %%D:\nul (
        subst %%D: "%project_dir%" >nul 2>&1 && set "short_drive=%%D:"
    )
)
if not defined short_drive (
    echo Nenhuma letra de unidade temporaria disponivel.
    set "result=1"
    goto done
)
pushd "%short_drive%\" || goto short_drive_failed
call :build
set "result=%errorlevel%"
popd
subst %short_drive% /D
goto done

:short_drive_failed
subst %short_drive% /D
set "result=1"
:done
popd
exit /b %result%

:build
set "packages=%USERPROFILE%\.platformio\packages"
if exist "%packages%\tool-cmake\bin\cmake.exe" set "PATH=%packages%\tool-cmake\bin;%PATH%"
if exist "%packages%\tool-ninja\ninja.exe" set "PATH=%packages%\tool-ninja;%PATH%"
if exist "%packages%\tool-rp2040tools\elf2uf2.exe" set "PATH=%packages%\tool-rp2040tools;%PATH%"
if not defined PICO_TOOLCHAIN_PATH if exist "%packages%\toolchain-gccarmnoneeabi\bin\arm-none-eabi-gcc.exe" set "PICO_TOOLCHAIN_PATH=%packages%\toolchain-gccarmnoneeabi"

where cmake.exe >nul 2>&1 || (echo CMake nao encontrado. Consulte o README. & exit /b 1)
where ninja.exe >nul 2>&1 || (echo Ninja nao encontrado. Consulte o README. & exit /b 1)
where elf2uf2.exe >nul 2>&1 || (echo elf2uf2 nao encontrado. Consulte o README. & exit /b 1)

where cl.exe >nul 2>&1
if errorlevel 1 (
    set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
    call :find_visual_studio
    if errorlevel 1 exit /b 1
)

if not defined PICO_SDK_PATH (
    if not exist ".deps\pico-sdk\pico_sdk_init.cmake" (
        echo Baixando Pico SDK 2.1.0...
        git clone --depth 1 --branch 2.1.0 https://github.com/raspberrypi/pico-sdk.git .deps/pico-sdk
        if errorlevel 1 exit /b 1
    )
    set "PICO_SDK_PATH=%CD%\.deps\pico-sdk"
)
set "PICO_EXTRAS_PATH=%CD%\vendor\pico-extras"

if not defined BUILD_TYPE set "BUILD_TYPE=Release"
set "build_suffix=%short_drive:~0,1%"
set "uf2_name=Orbs-Pico.uf2"
if /I "%BUILD_TYPE%"=="Debug" (
    set "build_suffix=%build_suffix%-Debug"
    set "uf2_name=Orbs-Pico-Debug.uf2"
)
set "build_dir=build\%build_suffix%"
cmake -S vendor/pico-playground -B "%build_dir%" -G Ninja -DPICO_BOARD=pico -DPICO_NO_PICOTOOL=1 -DCMAKE_BUILD_TYPE=%BUILD_TYPE% || exit /b 1
if defined CLEAN_BUILD cmake --build "%build_dir%" --target clean --parallel || exit /b 1
cmake --build "%build_dir%" --target usb_sound_card_fm_transmitter --parallel || exit /b 1
if not exist dist mkdir dist
elf2uf2.exe "%build_dir%\apps\usb_sound_card\usb_sound_card_fm_transmitter.elf" "dist\%uf2_name%" || exit /b 1
echo Firmware salvo em "%project_dir%\dist\%uf2_name%"
exit /b 0

:find_visual_studio
if not exist "%vswhere%" (
    echo Visual Studio Build Tools com ferramentas C++ nao encontrado.
    exit /b 1
)
for /f "usebackq delims=" %%I in (`"%vswhere%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vs_dir=%%I"
if not defined vs_dir (
    echo Instale a carga de trabalho Desenvolvimento para desktop com C++.
    exit /b 1
)
call "%vs_dir%\Common7\Tools\VsDevCmd.bat" -arch=x64 >nul
exit /b %errorlevel%

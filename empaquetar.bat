@echo off
setlocal EnableExtensions EnableDelayedExpansion
rem ------------------------------------------------------------------
rem  Empaqueta BolicheIA para llevarlo a otra PC.
rem  1) Compila en RELEASE desde el IDE (CLion: perfil Release).
rem  2) Doble clic a este archivo (o: empaquetar.bat [carpeta_del_build] [/sincuda]).
rem  Resultado: dist\BolicheIA\  y  dist\BolicheIA.zip
rem ------------------------------------------------------------------
cd /d "%~dp0"

set "BUILD=%~1"
set "SINCUDA=0"
if /i "%~1"=="/sincuda" (set "BUILD=" & set "SINCUDA=1")
if /i "%~2"=="/sincuda" set "SINCUDA=1"

if "%BUILD%"=="" (
    for %%D in ("cmake-build-release" "cmake-build-release-visual-studio" "build\Release" "out\build\x64-Release" "build") do (
        if "!BUILD!"=="" if exist "%%~D\Boliche_inteligente.exe" set "BUILD=%%~D"
    )
)
if "%BUILD%"=="" (
    echo No encontre Boliche_inteligente.exe. Compila en Release o pasa la carpeta del build:
    echo     empaquetar.bat cmake-build-release
    pause & exit /b 1
)
if not exist "%BUILD%\Boliche_inteligente.exe" (
    echo No existe "%BUILD%\Boliche_inteligente.exe"
    pause & exit /b 1
)
if exist "%BUILD%\opencv_world*d.dll" (
    echo AVISO: "%BUILD%" parece un build DEBUG ^(opencv_world...d.dll^). Para entregar usa RELEASE.
)
echo Build: %BUILD%

set "DEST=dist\BolicheIA"
if exist "%DEST%" rmdir /s /q "%DEST%"
mkdir "%DEST%" || (pause & exit /b 1)

echo Copiando programa, DLL, modelo y logo...
copy /y "%BUILD%\Boliche_inteligente.exe" "%DEST%\" >nul
copy /y "%BUILD%\*.dll" "%DEST%\" >nul
copy /y "bolos.onnx" "%DEST%\" >nul || (echo Falta bolos.onnx & pause & exit /b 1)
if exist "pinos.onnx" copy /y "pinos.onnx" "%DEST%\" >nul
if exist "logo.png" copy /y "logo.png" "%DEST%\" >nul

rem Runtime de Visual C++ junto al .exe (la otra PC no necesita instalarlo)
for %%F in (msvcp140.dll msvcp140_1.dll msvcp140_2.dll vcruntime140.dll vcruntime140_1.dll concrt140.dll) do (
    if exist "%SystemRoot%\System32\%%F" copy /y "%SystemRoot%\System32\%%F" "%DEST%\" >nul
)

rem DLL de CUDA (cuBLAS / cuDNN, ~1.6 GB) en la subcarpeta cuda: el programa las busca ahi
if "%SINCUDA%"=="0" (
    set "CUDA_SRC=C:\ort\cuda\bin"
    if exist "!CUDA_SRC!\*.dll" (
        echo Copiando DLL de CUDA desde !CUDA_SRC! ^(tarda un poco^)...
        mkdir "%DEST%\cuda"
        copy /y "!CUDA_SRC!\*.dll" "%DEST%\cuda\" >nul
    ) else (
        echo AVISO: no encontre C:\ort\cuda\bin. Sin esas DLL la otra PC usara la CPU ^(mas lento^).
    )
)

> "%DEST%\Iniciar BolicheIA.bat" (
    echo @echo off
    echo cd /d "%%~dp0"
    echo Boliche_inteligente.exe
    echo pause
)

> "%DEST%\LEEME.txt" (
    echo BolicheIA - version para desplegar
    echo.
    echo Requisitos de la PC: Windows 10/11 de 64 bits, tarjeta NVIDIA con driver
    echo actualizado ^(CUDA 12^) y la camara del foso conectada. Sin GPU NVIDIA
    echo funciona con la CPU, pero mas lento.
    echo.
    echo Iniciar: doble clic a "Iniciar BolicheIA.bat" ^(deja la consola abierta
    echo para ver el registro^). No muevas el .exe fuera de esta carpeta.
    echo.
    echo Teclas: 0-9 y T = tiro manual, C = corregir ultimo tiro, Z = repetir tiro
    echo ^(borra el ultimo^), Enter/Espacio = confirmar cambio de tiro, R R = reiniciar,
    echo ESC ESC = salir.
)

echo Creando dist\BolicheIA.zip...
if exist "dist\BolicheIA.zip" del /q "dist\BolicheIA.zip"
pushd dist
tar -a -c -f BolicheIA.zip BolicheIA 2>nul || powershell -NoProfile -Command "Compress-Archive -Path 'BolicheIA' -DestinationPath 'BolicheIA.zip' -Force"
popd

echo.
echo Listo:
echo   Carpeta: %CD%\dist\BolicheIA
echo   ZIP:     %CD%\dist\BolicheIA.zip
echo Copia el ZIP a la otra PC, descomprimelo y abre "Iniciar BolicheIA.bat".
pause

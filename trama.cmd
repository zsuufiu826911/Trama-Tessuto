@echo off
rem Trama 开源版统一入口（Windows）
rem   Trama 命令   -> C99 独立解释器（无需 Python）
rem   Tessuto 命令 -> Tessuto 编译器（需要 Python 3.11+）
setlocal
set "DIR=%~dp0"
set "C=%DIR%Trama-后端语言\解释器\可执行程序\trama.exe"
if not exist "%C%" set "C=%DIR%Trama-后端语言\解释器\C语言版\trama.exe"
set "FE=%DIR%Tessuto-前端语言\解释器\python版\运行.py"

if "%~1"=="compila" goto tessuto
if "%~1"=="controlla" goto tessuto
if "%~1"=="sviluppa" goto tessuto
if "%~1"=="crea" goto tessuto
if "%~1"=="versione" goto versione
if "%~1"=="aiuto" goto aiuto
goto trama

:tessuto
where python >nul 2>nul
if errorlevel 1 (
    echo Tessuto 编译器需要 Python 3.11 或更高版本。
    echo Trama 解释器本身不需要 Python。
    exit /b 127
)
python "%FE%" %*
exit /b %errorlevel%

:versione
"%C%" versione
if exist "%FE%" python "%FE%" versione
exit /b 0

:aiuto
"%C%" aiuto
echo.
echo Tessuto 前端命令（需要 Python 3.11+）：
if exist "%FE%" (python "%FE%" aiuto) else (echo   未找到 Python 3，Tessuto 命令不可用)
exit /b 0

:trama
"%C%" %*
exit /b %errorlevel%

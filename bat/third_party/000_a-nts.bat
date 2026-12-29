@echo off
rem ============================================================================
rem  A-NTS (криптография) для оснастки Microsoft Visual Studio
rem
rem  Зовётся из build_third_party.bat. Общая часть сборки живёт в _common.bat,
rem  здесь остаётся лишь то, чем эта зависимость отличается от прочих.
rem
rem  Двойник sh/third_party/000_a-nts.sh: консольная утилита ставится в bin
rem  префикса (нужна она и генерации, и тестам), а архив из экосистемного
rem  каталога lib\anyks поднимается в корень библиотек - слияние видит только его.
rem ============================================================================

setlocal enabledelayedexpansion

set "NAME=a-nts"
rem ----------------------------------------------------------------------------
rem  Версия зависимости
rem
rem  Задаётся она Requirements.txt в корне дерева, а записанное здесь берётся лишь
rem  тогда, когда записи в нём нет: сборка обязана работать и с деревом, взятым
rem  архивом без этого файла. Ветка здесь - не метка: --branch main уводит именно
rem  на ветку, как в сборке под MinGW
rem ----------------------------------------------------------------------------
set "VPREFIX="
set "VSUFFIX="
set "VDEFAULT=main"

call "%~dp0_common.bat" :version "%~2" "%VPREFIX%" "%VSUFFIX%" "%VDEFAULT%"
if errorlevel 1 exit /b 1

set "VERSION=%AWH_REF%"

rem Снос собранного
if /i "%~1"=="--clean" (
	call "%~dp0_common.bat" :clean "%NAME%"
	if exist "%PREFIX%\include\anyks\nts" rmdir /s /q "%PREFIX%\include\anyks\nts" > nul 2>&1
	if exist "%PREFIX%\include\nts" rmdir /s /q "%PREFIX%\include\nts" > nul 2>&1
	if exist "%PREFIX%\lib\anyks" rmdir /s /q "%PREFIX%\lib\anyks" > nul 2>&1
	if exist "%PREFIX%\lib\nts.lib" del /f /q "%PREFIX%\lib\nts.lib" > nul 2>&1
	exit /b 0
)

rem Пересборка снимает отметку о сделанном, исходники не трогая
if /i "%~1"=="--rebuild" (
	if exist "%SUBMODULES%\%NAME%\.stamp_done_msvc%AWH_KIND_SUFFIX%" del /f /q "%SUBMODULES%\%NAME%\.stamp_done_msvc%AWH_KIND_SUFFIX%" > nul 2>&1
)

rem Выполняем сборку
call "%~dp0_common.bat" :build "%NAME%" "%VERSION%" "-DCMAKE_BUILD_APP=ON -DCMAKE_BUILD_TESTS=OFF -DCMAKE_BUILD_SANITIZE=OFF -DCMAKE_BUILD_BENCHMARKS=OFF -DCMAKE_BUILD_SAMPLES=OFF -DCMAKE_BUILD_LIBFUZZER=OFF"
if errorlevel 1 exit /b 1

rem ----------------------------------------------------------------------------
rem  Архив поднимается в корень библиотек, заголовки зеркалятся в include\nts
rem
rem  A-NTS ставит архив экосистемным подкаталогом (lib\anyks), а слияние
rem  зависимостей видит только корень каталога библиотек. Утилита при этом
rem  остаётся в bin префикса - она нужна и сборочным сценариям, и тестам.
rem  Заголовки остаются по адресации include\nts: потребители подключают их
rem  с префиксом nts/, голые каталоги заголовков наружу не выставляются,
rem  иначе их префиксы (sys\, codec\, client\) коллидируют с собственными
rem  каталогами AWH
rem ----------------------------------------------------------------------------
if not exist "%PREFIX%\include\nts" mkdir "%PREFIX%\include\nts"
xcopy /E /Y /Q "%PREFIX%\include\anyks\nts\*" "%PREFIX%\include\nts\" > nul || (
	echo [AWH] %NAME%: could not mirror headers to include\nts
	exit /b 1
)
for %%A in ("%PREFIX%\lib\anyks\libnts.lib" "%PREFIX%\lib\anyks\nts.lib" "%PREFIX%\lib\anyks\libnts.a" "%PREFIX%\lib\anyks\nts.a") do (
	if exist "%%~A" move /y "%%~A" "%PREFIX%\lib\" > nul || (
		echo [AWH] %NAME%: could not raise %%~A to the library root
		exit /b 1
	)
)

exit /b 0

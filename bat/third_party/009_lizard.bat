@echo off
rem ============================================================================
rem  Lizard для оснастки Microsoft Visual Studio
rem
rem  Собирается напрямую, а не через CMake: описания сборки для него у зависимости
rem  нет вовсе - есть лишь Makefile для GNU make, которого на машине с Visual
rem  Studio может не быть. Библиотека невелика и укладывается в один перевод всех
rem  своих исходников с последующим сбором в архив.
rem ============================================================================

setlocal enabledelayedexpansion

set "NAME=lizard"
set "SRC=%SUBMODULES%\%NAME%"
set "STAMP=%SRC%\.stamp_done_msvc%AWH_KIND_SUFFIX%"
set "WORK=%SRC%\build-msvc%AWH_KIND_SUFFIX%"

rem ----------------------------------------------------------------------------
rem  Версия зависимости
rem
rem  Задаётся она Requirements.txt в корне дерева, а записанное здесь берётся лишь
rem  тогда, когда записи в нём нет: сборка обязана работать и с деревом, взятым
rem  архивом без этого файла.
rem
rem  Вид метки у этой зависимости свой, потому приставка и хвост названы здесь, а не
rem  в общей части: из версии 1.0 выходит метка v1.0
rem ----------------------------------------------------------------------------
set "VPREFIX=v"
set "VSUFFIX="
set "VDEFAULT=1.0"

call "%~dp0_common.bat" :version "%~2" "%VPREFIX%" "%VSUFFIX%" "%VDEFAULT%"
if errorlevel 1 exit /b 1

set "VERSION=%AWH_REF%"

rem Снос собранного
if /i "%~1"=="--clean" (
	if exist "%STAMP%" del /f /q "%STAMP%" > nul 2>&1
	if exist "%WORK%" rmdir /s /q "%WORK%" > nul 2>&1
	if exist "%PREFIX%\lib\lizard.lib" del /f /q "%PREFIX%\lib\lizard.lib" > nul 2>&1
	if exist "%PREFIX%\include\%NAME%" rmdir /s /q "%PREFIX%\include\%NAME%" > nul 2>&1
	exit /b 0
)

rem Пересборка снимает отметку о сделанном
if /i "%~1"=="--rebuild" (
	if exist "%STAMP%" del /f /q "%STAMP%" > nul 2>&1
)

rem ----------------------------------------------------------------------------
rem  Отметка о сделанном
rem
rem  В ней записана та версия, какой зависимость собрана. Сличение с нею, а не одно
rem  лишь наличие отметки, нужно ради Requirements.txt: смена версии там иначе не
rem  привела бы ни к чему - собранное прежде считалось бы годным
rem ----------------------------------------------------------------------------
set "STAMPED="
if exist "%STAMP%" for /f "usebackq delims=" %%V in ("%STAMP%") do set "STAMPED=%%V"

if exist "%STAMP%" (
	if "!STAMPED!"=="%VERSION%" (
		echo [AWH] %NAME%: already built
		exit /b 0
	)
	echo [AWH] %NAME%: rebuilding, version changed "!STAMPED!" -^> "%VERSION%"
	if exist "%WORK%" rmdir /s /q "%WORK%" > nul 2>&1
)

if not exist "%SRC%\lib" (
	echo [AWH] %NAME%: sources are missing in %SRC%
	echo [AWH] Run: git submodule update --init --recursive
	exit /b 1
)

rem Переводим исходники на нужную версию
call "%~dp0_common.bat" :checkout "%NAME%"

if not exist "%WORK%" mkdir "%WORK%" > nul 2>&1
pushd "%WORK%" > nul

rem ----------------------------------------------------------------------------
rem  Перевод исходников
rem
rem  Правила выдачи предупреждений у чужой библиотеки свои, и ужесточать их мы не
rem  вправе: сборка зависимости не должна валиться от того, что НАШИ мерки строже
rem  её собственных
rem
rem  Библиотека CRT задаётся явно (%AWH_MD%): cl.exe без ключа берёт статическую
rem  (/MT), а прочие зависимости и сама библиотека собираются CMake с
rem  динамической. Смешение даёт при связывании LNK4098 и два набора CRT в
rem  одном процессе - память, выделенная одним, освобождается другим
rem
rem  lizard_frame.c переводится без оптимизации (/Od): оптимизатор SSA у cl.exe
rem  14.51 (Visual Studio 2026) переводит LizardF_decompress неверно - признак
rem  несжатого блока (старший бит его размера) после «размер & 0x7FFFFFFF» теряется,
rem  несжатый блок раскрывается как сжатый, и кадр с несжимаемыми данными отвергается
rem  (ERROR_GENERIC). Исходник верен: GCC, Clang и cl.exe с /Od либо /d2SSAOptimizer-
rem  раскрывают его правильно. Цены у обхода нет - в файле лишь разбор кадра, а
rem  раскрытие блоков в lizard_decompress.c остаётся с /O2: 16 МиБ текста 1944 МБ/с с
rem  /O2 и 1943 МБ/с с /Od (замер 29.09.2026)
rem ----------------------------------------------------------------------------
set "OBJECTS="
set "COUNT=0"

rem ----------------------------------------------------------------------------
rem  Символы entropy переименовываются префиксом LZ_
rem
rem  Каталог entropy - обрезанная копия huf_*.c и fse_*.c от zstd: нужны ОБЕ копии
rem  (у этой свой HUF_compress с особенностями вызова), а имена у них одни и те же.
rem  При сборке под POSIX GNU-архиватор при слиянии берёт первый одноимённый модуль,
rem  и конфликт не виден вовсе; lib.exe кладёт оба - линкер MSVC отвечает LNK2005 на
rem  каждую метку HUF_*/FSE_*. Потому публичные символы этой копии переименовываются
rem  макросом при переводе: определения в entropy_* и вызовы в lizard_*.c
rem  переименовываются в такт, а с копией zstd коллизии не остаётся. Пропуск файлов
rem  entropy не годится: HUF_compress и HUF_decompress из zstd под этими именами
rem  не экспортируются вовсе - вызовы отсюда остались бы неразрешёнными
rem ----------------------------------------------------------------------------
set "LZREN=-DHUF_compress=LZ_HUF_compress -DHUF_decompress=LZ_HUF_decompress -DHUF_compressBound=LZ_HUF_compressBound -DHUF_compressBound2=LZ_HUF_compressBound2 -DHUF_compressWeights=LZ_HUF_compressWeights -DHUF_readCTable=LZ_HUF_readCTable -DHUF_readCTable2=LZ_HUF_readCTable2 -DHUF_writeCTable=LZ_HUF_writeCTable -DHUF_readDTableX1=LZ_HUF_readDTableX1 -DHUF_readDTableX2=LZ_HUF_readDTableX2 -DHUF_readDTableX4=LZ_HUF_readDTableX4 -DHUF_buildCTable=LZ_HUF_buildCTable -DHUF_buildCTable_wksp=LZ_HUF_buildCTable_wksp -DHUF_optimalTableLog=LZ_HUF_optimalTableLog -DHUF_optimalTableLog2=LZ_HUF_optimalTableLog2 -DHUF_isError=LZ_HUF_isError -DHUF_isError2=LZ_HUF_isError2 -DHUF_getErrorName=LZ_HUF_getErrorName -DHUF_getErrorCode=LZ_HUF_getErrorCode -DHUF_readStats=LZ_HUF_readStats -DHUF_readStats2=LZ_HUF_readStats2 -DHUF_selectDecoder=LZ_HUF_selectDecoder -DHUF_selectDecoder2=LZ_HUF_selectDecoder2 -DHUF_compress1X=LZ_HUF_compress1X -DHUF_compress4X=LZ_HUF_compress4X -DHUF_compress2=LZ_HUF_compress2 -DHUF_compress1X_usingCTable=LZ_HUF_compress1X_usingCTable -DHUF_compress4X_usingCTable=LZ_HUF_compress4X_usingCTable -DHUF_compress1X_usingCTable2=LZ_HUF_compress1X_usingCTable2 -DHUF_compress4X_usingCTable2=LZ_HUF_compress4X_usingCTable2 -DHUF_compress1X_wksp=LZ_HUF_compress1X_wksp -DHUF_compress4X_wksp=LZ_HUF_compress4X_wksp -DHUF_decompress1X=LZ_HUF_decompress1X -DHUF_decompress4X=LZ_HUF_decompress4X -DHUF_decompress1X_usingDTable=LZ_HUF_decompress1X_usingDTable -DHUF_decompress4X_usingDTable=LZ_HUF_decompress4X_usingDTable -DHUF_decompress1X_usingDTable2=LZ_HUF_decompress1X_usingDTable2 -DHUF_decompress4X_usingDTable2=LZ_HUF_decompress4X_usingDTable2 -DHUF_decompress1X2=LZ_HUF_decompress1X2 -DHUF_decompress4X2=LZ_HUF_decompress4X2 -DHUF_decompress1X4=LZ_HUF_decompress1X4 -DHUF_decompress4X4=LZ_HUF_decompress4X4 -DHUF_decompress1X_DCtx=LZ_HUF_decompress1X_DCtx -DHUF_decompress4X_DCtx=LZ_HUF_decompress4X_DCtx -DHUF_decompress1X2_usingDTable=LZ_HUF_decompress1X2_usingDTable -DHUF_decompress4X2_usingDTable=LZ_HUF_decompress4X2_usingDTable -DHUF_decompress1X4_usingDTable=LZ_HUF_decompress1X4_usingDTable -DHUF_decompress4X4_usingDTable=LZ_HUF_decompress4X4_usingDTable -DFSE_compress=LZ_FSE_compress -DFSE_decompress=LZ_FSE_decompress -DFSE_buildCTable=LZ_FSE_buildCTable -DFSE_readDTable=LZ_FSE_readDTable -DFSE_isError=LZ_FSE_isError -DFSE_isError2=LZ_FSE_isError2 -DFSE_NCountWriteBound=LZ_FSE_NCountWriteBound -DFSE_NCountWriteBound2=LZ_FSE_NCountWriteBound2 -DFSE_buildCTable_raw=LZ_FSE_buildCTable_raw -DFSE_buildCTable_rle=LZ_FSE_buildCTable_rle -DFSE_buildCTable_wksp=LZ_FSE_buildCTable_wksp -DFSE_buildCTable_wksp2=LZ_FSE_buildCTable_wksp2 -DFSE_buildDTable=LZ_FSE_buildDTable -DFSE_buildDTable_raw=LZ_FSE_buildDTable_raw -DFSE_buildDTable_rle=LZ_FSE_buildDTable_rle -DFSE_compress2=LZ_FSE_compress2 -DFSE_compressBound=LZ_FSE_compressBound -DFSE_compressBound2=LZ_FSE_compressBound2 -DFSE_compress_usingCTable=LZ_FSE_compress_usingCTable -DFSE_compress_usingCTable2=LZ_FSE_compress_usingCTable2 -DFSE_compress_wksp=LZ_FSE_compress_wksp -DFSE_count=LZ_FSE_count -DFSE_countFast=LZ_FSE_countFast -DFSE_countFast_wksp=LZ_FSE_countFast_wksp -DFSE_count_simple=LZ_FSE_count_simple -DFSE_count_wksp=LZ_FSE_count_wksp -DFSE_createCTable=LZ_FSE_createCTable -DFSE_createDTable=LZ_FSE_createDTable -DFSE_decompress_usingDTable=LZ_FSE_decompress_usingDTable -DFSE_decompress_wksp=LZ_FSE_decompress_wksp -DFSE_freeCTable=LZ_FSE_freeCTable -DFSE_freeDTable=LZ_FSE_freeDTable -DFSE_normalizeCount=LZ_FSE_normalizeCount -DFSE_normalizeCount2=LZ_FSE_normalizeCount2 -DFSE_optimalTableLog=LZ_FSE_optimalTableLog -DFSE_optimalTableLog_internal=LZ_FSE_optimalTableLog_internal -DFSE_readNCount=LZ_FSE_readNCount -DFSE_readNCount2=LZ_FSE_readNCount2 -DFSE_sizeof_CTable=LZ_FSE_sizeof_CTable -DFSE_writeNCount=LZ_FSE_writeNCount -DFSE_writeNCount2=LZ_FSE_writeNCount2 -DFSE_versionNumber=LZ_FSE_versionNumber -DFSE_versionNumber2=LZ_FSE_versionNumber2 -DFSE_getErrorName=LZ_FSE_getErrorName"

for /r "%SRC%\lib" %%C in (*.c) do (
	set "OPT=/O2"
	if /i "%%~nC"=="lizard_frame" set "OPT=/Od"
	cl.exe /nologo /c !OPT! %AWH_MD% /DNDEBUG /W0 %LZREN% /I "%SRC%\lib" /I "%SRC%\lib\entropy" /I "%SRC%\lib\xxhash" /Fo:"%WORK%\!COUNT!_%%~nC.obj" "%%~fC" > nul || (
		echo [AWH] %NAME%: failed to compile %%~nxC
		popd > nul
		exit /b 1
	)
	set "OBJECTS=!OBJECTS! "%WORK%\!COUNT!_%%~nC.obj""
	set /a COUNT+=1
)

if "%COUNT%"=="0" (
	echo [AWH] %NAME%: no sources were found
	popd > nul
	exit /b 1
)

rem Собираем переведённое в архив
lib.exe /nologo /out:"%PREFIX%\lib\lizard.lib" %OBJECTS% || (
	echo [AWH] %NAME%: archiving failed
	popd > nul
	exit /b 1
)

popd > nul

rem ----------------------------------------------------------------------------
rem  Раскладка заголовков
rem
rem  Кладутся с сохранением вложенности: заголовки зависимости ссылаются друг на
rem  друга относительными путями, и уложенные россыпью они друг друга не найдут
rem ----------------------------------------------------------------------------
if not exist "%PREFIX%\include\%NAME%" mkdir "%PREFIX%\include\%NAME%" > nul 2>&1
xcopy /s /y /q "%SRC%\lib\*.h" "%PREFIX%\include\%NAME%\" > nul

rem Помечаем сборку выполненной
rem Отметка пишется без перевода строки: с нею сличают, а лишний знак сличение ломает
<nul set /p ="%VERSION%" > "%STAMP%"
echo [AWH] %NAME%: done
exit /b 0

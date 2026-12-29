@echo off
rem ============================================================================
rem  Сборка AWH оснасткой Visual Studio из любого окна командной строки
rem
rem  vcvarsall.bat выставляется внутри этого же процесса: из обычного
rem  PowerShell/cmd окружение оснастки в процесс не подмешивается, и
rem  `cmake` там находит чужой компилятор первым на PATH (на этой машине шел
rem  Strawberry GCC), а `cl` при пинах компиляторов не находится вовсе.
rem
rem  Употребление:
rem    bat\build_msvc.bat                    Release + статическая
rem    bat\build_msvc.bat --debug            Debug + статическая
rem    bat\build_msvc.bat --release --shared Release + DLL
rem    bat\build_msvc.bat --debug --shared   Debug + DLL
rem    bat\build_msvc.bat --static           статическая (явно)
rem    bat\build_msvc.bat --clean            снести каталог сборки и выйти
rem    bat\build_msvc.bat --tests            + юнит-тесты (нужен googletest)
rem    bat\build_msvc.bat --samples          + сэмплы
rem
rem  Флаги вида, линковки, тестов и сэмплов независимы и берутся в любом порядке:
rem  тип сборки --debug/--release (или первым доводом Debug/Release), линковка
rem  --static/--shared, тесты/сэмплы --tests/--samples. По умолчанию Release +
rem  статическая, без тестов и сэмплов
rem
rem  Тесты требуют googletest: без него настройка CMake отказывает с подсказкой,
rem  где его взять (MSYS2: pacman -S mingw-w64-x86_64-gtest; либо собрать в
rem  third_party-msvc тем же средством зависимостей). Сэмплы внешнего ничего не требуют
rem
rem  Зависимости нужного вида сборки средство достраивает само, если их ещё нет:
rem  Release лежит в third_party-msvc, Debug - в third_party-msvc-debug, и
rem  смешивать их нельзя - у них разная библиотека времени выполнения
rem ============================================================================

setlocal enabledelayedexpansion

rem Вид сборки и линковка по умолчанию: Release + статическая, без тестов/сэмплов
set "BUILD_TYPE=Release"
set "SHARED="
set "SHARED_ARG=-DCMAKE_SHARED_BUILD_LIB=NO"
set "CLEAN="
set "TESTS="
set "SAMPLES="
set "TESTS_ARG="
set "SAMPLES_ARG="

rem Разбор доводов в любом порядке
for %%A in (%*) do (
	if /i "%%~A"=="--clean" set "CLEAN=1"
	if /i "%%~A"=="--debug" set "BUILD_TYPE=Debug"
	if /i "%%~A"=="--release" set "BUILD_TYPE=Release"
	if /i "%%~A"=="Debug" set "BUILD_TYPE=Debug"
	if /i "%%~A"=="Release" set "BUILD_TYPE=Release"
	if /i "%%~A"=="--shared" set "SHARED=YES"
	if /i "%%~A"=="--static" set "SHARED="
	if /i "%%~A"=="--tests" set "TESTS=YES"
	if /i "%%~A"=="--samples" set "SAMPLES=YES"
)
if defined SHARED set "SHARED_ARG=-DCMAKE_SHARED_BUILD_LIB=YES"
if defined TESTS set "TESTS_ARG=-DCMAKE_BUILD_TESTS=YES"
if defined SAMPLES set "SAMPLES_ARG=-DCMAKE_BUILD_SAMPLES=YES"

rem Каталог, где лежит это средство, и дерево проекта
set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
for %%I in ("%ROOT%\..") do set "TREE=%%~fI"

rem Набор команд определяется машиной, а не окружением оболочки: под
rem подражанием x86-64 переменные отвечают про подражание. Заданный вручную
rem AWH_ARCH приоритетнее - им пользуются на машинах нескольких наборов
if not defined AWH_ARCH (
	set "AWH_MACHINE="
	for /f "tokens=2*" %%I in ('reg query "HKLM\SYSTEM\CurrentControlSet\Control\Session Manager\Environment" /v PROCESSOR_ARCHITECTURE 2^>nul ^| find "REG_SZ"') do set "AWH_MACHINE=%%J"
	if /i "!AWH_MACHINE!"=="ARM64" ( set "AWH_ARCH=arm64" ) else (
	if /i "!AWH_MACHINE!"=="AMD64" ( set "AWH_ARCH=x64" ) else (
	if /i "%PROCESSOR_ARCHITECTURE%"=="ARM64" ( set "AWH_ARCH=arm64" ) else (
		set "AWH_ARCH=x64"
	)))
)

rem ----------------------------------------------------------------------------
rem  Поиск Visual Studio тем же средством, каким её ищет сборка зависимостей
rem ----------------------------------------------------------------------------
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" set "VSWHERE=%ProgramFiles%\Microsoft Visual Studio\Installer\vswhere.exe"

if not exist "%VSWHERE%" (
	echo [AWH] Visual Studio not found: vswhere.exe is missing
	exit /b 1
)

set "VSPATH="
for /f "usebackq tokens=*" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2^>nul`) do set "VSPATH=%%I"
if not defined VSPATH (
	for /f "usebackq tokens=*" %%I in (`"%VSWHERE%" -latest -products * -property installationPath 2^>nul`) do set "VSPATH=%%I"
)

if not defined VSPATH (
	echo [AWH] Visual Studio with the C++ toolset not found
	exit /b 1
)

rem Заводим окружение оснастки в этом процессе: клон cmake/компиляторов сюда
call "%VSPATH%\VC\Auxiliary\Build\vcvarsall.bat" %AWH_ARCH% > nul
if errorlevel 1 (
	echo [AWH] Failed to initialize the MSVC environment for %AWH_ARCH%
	exit /b 1
)

rem Ninja оснастки ставится первым на путь: MSYS2 ninja ломает проверку
rem компилятора CMake искажёнными путями (code=127)
set "NINJA=%VSPATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
if exist "%NINJA%" set "PATH=%VSPATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"

rem CMake оснастки предпочитается PATH: он ведёт себя одинаково с любой оболочки
set "CMAKE=%VSPATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if not exist "%CMAKE%" set "CMAKE=cmake"

echo [AWH] Visual Studio: %VSPATH%
echo [AWH] Architecture:  %AWH_ARCH%
echo [AWH] CMake:         %CMAKE%
echo [AWH] Build type:    %BUILD_TYPE%
if defined SHARED (
	echo [AWH] Linkage:       shared (DLL)
) else (
	echo [AWH] Linkage:       static
)
if defined TESTS echo [AWH] Tests:         YES
if defined SAMPLES echo [AWH] Samples:     YES

rem ----------------------------------------------------------------------------
rem  Зависимости нужного вида сборки
rem
rem  У Release и Debug они разные: библиотека времени выполнения разная (/MD против
rem  /MDd), и линкер архив одного вида в проект другого не примет - LNK2038. Потому
rem  Release лежит в third_party-msvc, Debug - в third_party-msvc-debug, и средство
rem  достраивает недостающее само: руками про «собери сначала зависимости того же
rem  вида» помнить не нужно. Готовое сличается по тому же признаку, каким пользуется
rem  FindDependence.cmake, - наличием libdependence.lib
rem ----------------------------------------------------------------------------
if /i "%BUILD_TYPE%"=="Debug" (
	set "KIND_ARG=--debug"
	set "THIRD_PARTY=%TREE%\third_party-msvc-debug"
) else (
	set "KIND_ARG=--release"
	set "THIRD_PARTY=%TREE%\third_party-msvc"
)

if not exist "%THIRD_PARTY%\lib\libdependence.lib" (
	echo [AWH] Dependencies of kind %BUILD_TYPE% are missing in %THIRD_PARTY%: building them first
	call "%ROOT%\build_third_party.bat" %KIND_ARG%
	if errorlevel 1 (
		echo [AWH] building dependencies of kind %BUILD_TYPE% failed
		exit /b 1
	)
)

echo [AWH] Third party:   %THIRD_PARTY%

rem ----------------------------------------------------------------------------
rem  Каталог сборки
rem ----------------------------------------------------------------------------
set "BUILD_DIR=%TREE%\build"

if defined CLEAN (
	if exist "%BUILD_DIR%" rmdir /s /q "%BUILD_DIR%"
	echo [AWH] build directory removed
	exit /b 0
)

if exist "%BUILD_DIR%" rmdir /s /q "%BUILD_DIR%"
mkdir "%BUILD_DIR%" > nul
pushd "%BUILD_DIR%" > nul

rem Компилятор C здесь не задаётся: проект заявляет только CXX
rem (project(awh LANGUAGES CXX) в CMakeLists.txt), и переменная CMAKE_C_COMPILER
rem оставалась бы неиспользованной - CMake предупреждал бы об этом при каждой настройке
"%CMAKE%" -G Ninja ^
 -DCMAKE_BUILD_TYPE=%BUILD_TYPE% ^
 -DCMAKE_CXX_COMPILER=cl.exe ^
 "-DAWH_THIRD_PARTY=%THIRD_PARTY%" ^
 "!SHARED_ARG!" ^
 "!TESTS_ARG!" ^
 "!SAMPLES_ARG!" ^
 .. || (
	echo [AWH] configure failed
	popd > nul
	exit /b 1
)

"%CMAKE%" --build . -j8 || (
	echo [AWH] build failed
	popd > nul
	exit /b 1
)

popd > nul
echo [AWH] Done
exit /b 0

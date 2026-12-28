/**
 * @file win32.hpp
 * @date 2026-08-05
 *
 * @license{LicenseRef-AWH-1.0}
 *
 * @author Yuriy Lobarev
 *
 * @telegram{forman}
 * @phone{+7 (910) 983-95-90}
 *
 * @email forman@anyks.com
 * @site https://anyks.com
 *
 * \~russian
 * @brief Заголовочный файл единой точки подключения системных заголовков MS Windows —
 *        закрепляет обязательный порядок подключения и урезает состав заголовков
 *
 * @note Снятия макросов MS Windows здесь нет намеренно, хотя оно напрашивается: системные
 *       заголовки заводят макросами обычные английские слова — DELETE, ERROR, STRICT,
 *       NO_ERROR, TEXT и прочие, — и те сталкиваются с именами членов перечислений AWH.
 *       Снимать их здесь и не нужно, и вредно: заголовок этот подключается лишь из файлов
 *       реализации, а заголовки AWH защищают свои объявления сами — парой
 *       sys/macro/suppress.hpp и sys/macro/restore.hpp; файлы же реализации макросами
 *       этими пользуются по делу: модуль procre сличает итог вызовов MS Windows с NO_ERROR.
 *       Проверено опытом: сборка с постоянным снятием отвечала отказом
 *       «'NO_ERROR' was not declared in this scope» в четырёх местах src/sys/procre.cpp
 *
 * \~english
 * @brief Header file of the single point of inclusion of the MS Windows system headers —
 *        it fixes the mandatory order of inclusion and trims the composition of the headers
 *
 * @note There is no removal of the MS Windows macros here deliberately, although it suggests itself:
 *       the system headers introduce ordinary English words as macros — DELETE, ERROR, STRICT,
 *       NO_ERROR, TEXT and others — and those collide with the names of the members of the AWH
 *       enumerations. Removing them here is both unnecessary and harmful: this header is included
 *       only from the implementation files, while the AWH headers protect their declarations
 *       themselves by the pair sys/macro/suppress.hpp and sys/macro/restore.hpp; the implementation
 *       files, on the other hand, use those macros for a reason — the procre module compares the
 *       outcome of the MS Windows calls against NO_ERROR. Checked by experience: a build with a
 *       permanent removal answered with the failure «'NO_ERROR' was not declared in this scope»
 *       in four places of src/sys/procre.cpp
 *
 * \~
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Экранируем повторную инициализацию модуля
 */
#pragma once

/**
 * Для операционной системы MS Windows
 */
#if defined(_WIN32) || defined(_WIN64)

	/**
	 * \~russian
	 * @brief Задание версии, только если её не задала сама сборка
	 *
	 * \~english
	 * @brief Setting of the version, only if the build has not set its own
	 *
	 * \~
	 */
	#if !defined(_WIN32_WINNT)
		/**
		 * \~russian
		 * @brief Наименьшая поддерживаемая версия операционной системы — Windows 10
		 *
		 * @details Версия задаётся до подключения системных заголовков: от неё зависит состав
		 *          объявлений. Windows 10 выбрана затем, что кластеру нужны объекты задания
		 *          с завершением по закрытию, ожидание объектов из системного пула потоков и
		 *          именованные каналы с отказом удалённым клиентам.
		 *
		 * \~english
		 * @brief Lowest supported version of the operating system — Windows 10
		 *
		 * @details The version is set before the inclusion of the system headers: the composition of the
		 *          declarations depends on it. Windows 10 is chosen because the cluster needs job objects
		 *          with termination on close, the waiting for objects from the system thread pool and
		 *          named pipes with a refusal to remote clients.
		 *
		 * \~
		 */
		#define _WIN32_WINNT 0x0A00
	#endif

	/**
	 * \~russian
	 * @brief Урезание состава, только если его не урезала сама сборка
	 *
	 * \~english
	 * @brief Trimming of the composition, only if the build has not trimmed it on its own
	 *
	 * \~
	 */
	#if !defined(WIN32_LEAN_AND_MEAN)
		/**
		 * \~russian
		 * @brief Урезание состава заголовка windows.h
		 *
		 * @details Снимает подключение подсистем, каких библиотеке не требуется — графики,
		 *          звука, буфера обмена, оболочки. Заодно убирает часть засорения
		 *          пространства имён макросами.
		 *
		 * \~english
		 * @brief Trimming of the composition of the windows.h header
		 *
		 * @details It removes the inclusion of the subsystems the library does not need — graphics,
		 *          sound, clipboard, shell. At the same time it removes part of the pollution
		 *          of the namespace by macros.
		 *
		 * \~
		 */
		#define WIN32_LEAN_AND_MEAN
	#endif

	/**
	 * \~russian
	 * @brief Запрет минимума и максимума макросами, только если его не запретила сама сборка
	 *
	 * \~english
	 * @brief Prohibition of the minimum and the maximum as macros, only if the build has not forbidden it
	 *
	 * \~
	 */
	#if !defined(NOMINMAX)
		/**
		 * \~russian
		 * @brief Запрет макросов min и max
		 *
		 * @details Без него заголовки MS Windows заводят min и max макросами, и обращения
		 *          вида std::min<T>(a, b) перестают разбираться.
		 *
		 * \~english
		 * @brief Prohibition of the min and max macros
		 *
		 * @details Without it the MS Windows headers introduce min and max as macros, and references
		 *          of the std::min<T>(a, b) form stop being parsed.
		 *
		 * \~
		 */
		#define NOMINMAX
	#endif

	/**
	 * \~russian
	 * @brief Подсистема графики GDI не отключается
	 *
	 * @details Выключатель NOGDI напрашивается: заголовок wingdi.h заводит макросы ERROR,
	 *          ALTERNATE и TRANSPARENT, и все три сталкиваются с именами членов
	 *          перечислений AWH. Пользоваться им, однако, нельзя - проверено опытом:
	 *          модуль fmk обращается к шрифту консоли через CONSOLE_FONT_INFOEX,
	 *          SetCurrentConsoleFontEx и FF_DONTCARE, а последняя есть постоянная GDI,
	 *          и с выключателем сборка отвечает отказом.
	 *
	 *          Столкновения снимает не выключатель, а пара sys/macro/suppress.hpp и
	 *          sys/macro/restore.hpp в самих заголовках AWH: она срабатывает при любом
	 *          порядке подключения, тогда как выключатель действует лишь когда
	 *          windows.h подключается впервые.
	 *
	 * @note Выключателем NO_STRICT, отменяющим макрос STRICT, пользоваться тоже не
	 *       следует: он превращает раздельные типы дескрипторов в общий void *, то есть
	 *       ослабляет проверку типов
	 *
	 * \~english
	 * @brief The GDI graphics subsystem is not switched off
	 *
	 * @details The NOGDI switch suggests itself: the wingdi.h header introduces the macros ERROR,
	 *          ALTERNATE and TRANSPARENT, and all three collide with the names of the members
	 *          of the AWH enumerations. Using it, however, is impossible — checked by experience:
	 *          the fmk module refers to the console font through CONSOLE_FONT_INFOEX,
	 *          SetCurrentConsoleFontEx and FF_DONTCARE, and the last one is a GDI constant,
	 *          and with the switch the build answers with a failure.
	 *
	 *          The collisions are removed not by the switch but by the pair sys/macro/suppress.hpp and
	 *          sys/macro/restore.hpp in the AWH headers themselves: it works at any
	 *          order of inclusion, whereas the switch takes effect only when
	 *          windows.h is included for the first time.
	 *
	 * @note The NO_STRICT switch, which cancels the STRICT macro, should not be used
	 *       either: it turns the separate handle types into a common void *, that is,
	 *       it weakens the type checking
	 *
	 * \~
	 */

	/**
	 * \~russian
	 * @brief Системные заголовочные файлы
	 *
	 * @note Порядок обязателен: winsock2.h подключается строго до windows.h, иначе
	 *       windows.h втянет устаревший winsock.h и объявления сокетов столкнутся.
	 *       Заголовок ws2def.h самостоятельным не является и требует, чтобы базовые
	 *       типы (ULONG и прочие) были объявлены прежде него
	 *
	 * \~english
	 * @brief System header files
	 *
	 * @note The order is mandatory: winsock2.h is included strictly before windows.h, otherwise
	 *       windows.h will drag in the outdated winsock.h and the socket declarations will collide.
	 *       The ws2def.h header is not self-sufficient and requires the basic
	 *       types (ULONG and others) to be declared before it
	 *
	 * \~
	 */
	#if !defined(_WINSOCK2API_) && !defined(_WINSOCKAPI_) && !defined(_WINSOCK2_H_) && !defined(_WINSOCK_H_)
		#include <winsock2.h>
		#include <ws2tcpip.h>
		#include <ws2def.h>
		#include <mswsock.h>
	#endif

	/**
	 * \~russian
	 * @brief Системный заголовочный файл
	 *
	 * \~english
	 * @brief System header file
	 *
	 * \~
	 */
	#include <windows.h>
#endif

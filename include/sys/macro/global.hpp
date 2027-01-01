/**
 * @file global.hpp
 * @date 2025-10-25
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
 * @brief Заголовочный файл глобальных макросов сборки — определение атрибутов экспорта и импорта символов
 *        динамической библиотеки для MS Windows и остальных операционных систем, а также режима статической сборки
 *
 * \~english
 * @brief Header file of the global build macros — the definition of the export and import attributes of the symbols
 *        of a dynamic library for MS Windows and for the other operating systems, as well as of the static build mode
 *
 * \~
 *
 * @copyright Copyright © 2025
 *
 */

/**
 * Экранируем повторную инициализацию модуля
 */
#pragma once

/**
 * \~russian
 * @brief Совместимость с нативным MSVC
 *
 * @details Фреймворк везде полагает, что «Windows» - это MinGW: у того есть слой POSIX
 *          (unistd.h, ssize_t, pid_t) и синтаксис упаковки GCC. У нативного MSVC их нет
 *          вовсе, и слой этот вводится здесь, в базовом заголовке, единожды - вместо
 *          россыпи проверок `_MSC_VER` по десяткам мест. У MinGW и POSIX условие ложно,
 *          и ничего не меняется.
 *
 *          `ssize_t` берётся из `SSIZE_T` (BaseTsd.h), `pid_t` - `int` (его отдаёт
 *          `_getpid`), `getpid` приводится к `_getpid`.
 *
 * \~english
 * @brief Compatibility with the native MSVC
 *
 * @details Throughout the framework, "Windows" is treated as MinGW: it provides a POSIX-like layer
 *          (including `unistd.h`, `ssize_t`, and `pid_t`) along with GCC-style syntax. Native MSVC
 *          lacks these entirely; therefore, this layer is introduced here—in a single base
 *          header—rather than scattering `_MSC_VER` checks throughout dozens of different locations.
 *          For MinGW and POSIX-compliant environments, the condition evaluates to false,
 *          leaving everything unchanged.
 *
 *          Here, `ssize_t` is derived from `SSIZE_T` (defined in `BaseTsd.h`), `pid_t` is mapped to
 *          `int` (as returned by `_getpid`), and `getpid` is aliased to `_getpid`.
 *
 * \~
 */
#if defined(_MSC_VER)
	/**
	 * \~russian
	 * @brief Системные заголовочные файлы: размеры типов и работа с процессами
	 *
	 * \~english
	 * @brief System header files: the type sizes and the work with processes
	 *
	 * \~
	 */
	#include <BaseTsd.h>
	#include <process.h>

	/**
	 * \~russian
	 * @brief Своего ssize_t у MSVC нет, потому тип заводим один раз под охраной признака
	 *
	 * \~english
	 * @brief MSVC has no ssize_t of its own, hence the type is created once under the guard of an indication
	 *
	 * \~
	 */
	#if !defined(__AWH_MSVC_SSIZE_T__)
		/**
		 * \~russian
		 * @brief Признак не даёт объявить тип повторно: заголовок подключают многие
		 *
		 * \~english
		 * @brief The indication does not let the type be declared twice: many include this header
		 *
		 * \~
		 */
		#define __AWH_MSVC_SSIZE_T__
		/**
		 * \~russian
		 * @brief ssize_t берётся из SSIZE_T: так его отдаёт BaseTsd.h
		 *
		 * \~english
		 * @brief ssize_t is taken from SSIZE_T: that is what BaseTsd.h gives
		 *
		 * \~
		 */
		typedef SSIZE_T ssize_t;
	#endif
	/**
	 * \~russian
	 * @brief Своего pid_t у MSVC тоже нет, потому тип заводим тем же порядком
	 *
	 * \~english
	 * @brief MSVC has no pid_t either, hence the type is created in the same way
	 *
	 * \~
	 */
	#if !defined(__AWH_MSVC_PID_T__)
		/**
		 * \~russian
		 * @brief Признак не даёт объявить тип повторно: заголовок подключают многие
		 *
		 * \~english
		 * @brief The indication does not let the type be declared twice: many include this header
		 *
		 * \~
		 */
		#define __AWH_MSVC_PID_T__
		/**
		 * \~russian
		 * @brief pid_t сводится к int: `_getpid` отдаёт именно его
		 *
		 * \~english
		 * @brief pid_t comes down to int: `_getpid` gives exactly that
		 *
		 * \~
		 */
		using pid_t = int;
	#endif
	/**
	 * \~russian
	 * @brief getpid подменяем на _getpid: иного имени MSVC не даёт
	 *
	 * \~english
	 * @brief getpid is substituted by _getpid: MSVC gives no other name
	 *
	 * \~
	 */
	#if !defined(getpid)
		/**
		 * \~russian
		 * @brief Имя getpid остаётся прежним для кода, а уходит к _getpid
		 *
		 * \~english
		 * @brief The getpid name stays the same for the code, yet goes to _getpid
		 *
		 * \~
		 */
		#define getpid _getpid
	#endif
#endif

/**
 * \~russian
 * @brief Приведение типов, проверяемое в отладочной сборке
 *
 * @details Отладочная сборка приводит тип с проверкой, выпускная - без неё. Так
 *          и задумано, и заменять приведение на проверяемое в обеих сборках не
 *          следует: отлаживаться нужно в отладочной сборке, а выпускная - это
 *          уже отлаженное, и от неё требуется наибольшая скорость. Приведение,
 *          уехавшее в выпуск неверным, есть ошибка разработчика, не поймавшего
 *          его в отладке, и проверка в выпуске её не исправит - лишь скроет.
 *
 * \~english
 * @brief Type cast checked in a debug build
 *
 * @details A debug build casts the type with a check, a release one without it. That is
 *          how it is meant, and the cast should not be replaced by a checked one in both builds:
 *          debugging is to be done in a debug build, while a release one is
 *          already debugged, and the greatest speed is required of it. A cast
 *          that went into the release wrong is a mistake of the developer who did not catch
 *          it in debugging, and a check in the release will not correct it — it will only hide it.
 *
 * \~
 */
#if defined(DEBUG_MODE)
	/**
	 * \~russian
	 * @brief Приведение идёт с проверкой: ошибка видна в отладке
	 *
	 * \~english
	 * @brief The cast goes with a check: the mistake shows up in debugging
	 *
	 * \~
	 */
	#define awh_cast dynamic_cast
/**
 * \~russian
 * @brief Если режим отладки не включён
 *
 * \~english
 * @brief If the debug mode has not been enabled
 *
 * \~
 */
#else
	/**
	 * \~russian
	 * @brief Приведение идёт без проверки: выпускная сборка отлажена и требует скорости
	 *
	 * \~english
	 * @brief The cast goes without a check: the release build has been debugged and requires speed
	 *
	 * \~
	 */
	#define awh_cast static_cast
#endif

/**
 * \~russian
 * @brief Для операционной системы MS Windows
 *
 * @note Проверка ведётся через defined, а не значением: заголовок <windows.h> у mingw-w64
 *       определяет WIN32 пустым макросом, отчего условие вида «|| WIN32 ||» теряет операнд
 *       и сборка отвечает отказом «operator '||' has no right operand»
 *
 * \~english
 * @brief For the MS Windows operating system
 *
 * @note The check is driven by defined rather than by the value: the <windows.h> header of mingw-w64
 *       defines WIN32 as an empty macro, which is why a condition of the «|| WIN32 ||» form loses an operand
 *       and the build answers with the failure «operator '||' has no right operand»
 *
 * \~
 */
#if defined(_MSC_VER) || defined(WIN64) || defined(_WIN64) || defined(__WIN64__) || defined(WIN32) || defined(_WIN32) || defined(__WIN32__) || defined(__NT__)
	/**
	 * \~russian
	 * @brief Отдача символов через __declspec(dllexport)
	 *
	 * @details Автоматический экспорт всех символов (CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS)
	 *          на этом дереве даёт 66869 экспортов и переполняет таблицу PE (предел 65535),
	 *          поэтому символы отдаются указанием при объявлении. Явные инстанцирования
	 *          шаблонов MSVC не наследуют указание с объявления и помечаются отдельно
	 *          макросом __AWH_SHARED_TEMPLATE_EXPORT__ в файлах реализации.
	 *
	 * \~english
	 * @brief Export of symbols through __declspec(dllexport)
	 *
	 * @details Automatic export of all symbols (CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS)
	 *          yields 66869 exports on this tree and overflows the PE export table (limit 65535),
	 *          so the symbols are exported by a declaration directive. MSVC does not carry
	 *          the directive from a template declaration to its explicit instantiation, hence
	 *          they are marked separately by __AWH_SHARED_TEMPLATE_EXPORT__ in the implementation files.
	 *
	 * \~
	 */
	#define __AWH_DECL_EXPORT__ __declspec(dllexport)
	/**
	 * \~russian
	 * @brief Взятие символов через __declspec(dllimport): берущая сторона о перечне не знает
	 *
	 * \~english
	 * @brief Taking the symbols through __declspec(dllimport): the taking side knows nothing of the list
	 *
	 * \~
	 */
	#define __AWH_DECL_IMPORT__ __declspec(dllimport)
/**
 * \~russian
 * @brief Для операционной системы не являющейся MS Windows
 *
 * \~english
 * @brief For the operating system that is not MS Windows
 *
 * \~
 */
#else
	/**
	 * \~russian
	 * @brief Отдача символов сводится к видимости по умолчанию
	 *
	 * \~english
	 * @brief The export of the symbols comes down to the default visibility
	 *
	 * \~
	 */
	#define __AWH_DECL_EXPORT__ __attribute__((visibility("default")))
	/**
	 * \~russian
	 * @brief Взятие символов сводится к той же видимости по умолчанию
	 *
	 * \~english
	 * @brief Taking the symbols comes down to the same default visibility
	 *
	 * \~
	 */
	#define __AWH_DECL_IMPORT__ __attribute__((visibility("default")))
#endif

/**
 * \~russian
 * @brief Если активирован экспорт динамической библиотеки
 *
 * @details Признак ставится сборкой САМОЙ библиотеки, а признак импорта — сборкой
 *          приложения, которое к ней присоединяется. Порознь они нужны оттого, что
 *          у MS Windows это разные указания компоновщику: библиотека символ ОТДАЁТ,
 *          приложение его БЕРЁТ, и `__declspec` у них несовпадающий.
 *
 * @warning Проверка ведётся через defined, а не значением. Значением она молча
 *          обращается в ложь при всяком несовпадении ИМЕНИ признака: макрос, о
 *          котором препроцессор не слышал, считается нулём без единого слова. Так
 *          и вышло — сборка задавала `AWH_SHARED_LIBRARY_EXPORT`, а спрашивалось
 *          здесь `__AWH_SHARED_LIBRARY_EXPORT__`, отчего `__AWH_SHARED_EXPORT__`
 *          разворачивался в пустоту у всех объявлений открытого договора разом.
 *
 * \~english
 * @brief If the export of the dynamic library has been enabled
 *
 * @details The indication is set by the build of the LIBRARY itself, while the indication of the import
 *          — by the build of the application that attaches to it. They are needed separately because
 *          under MS Windows these are different directives to the linker: the library GIVES the symbol
 *          away, the application TAKES it, and their `__declspec` does not coincide.
 *
 * @warning The check is driven by defined rather than by the value. By the value it silently turns
 *          false upon every mismatch of the NAME of the indication: a macro the preprocessor has
 *          never heard of is taken as zero without a single word. That is exactly what happened —
 *          the build set `AWH_SHARED_LIBRARY_EXPORT`, while `__AWH_SHARED_LIBRARY_EXPORT__` was
 *          asked for here, which is why `__AWH_SHARED_EXPORT__` expanded into nothing for all
 *          the declarations of the open contract at once.
 *
 * \~
 */
#if defined(__AWH_SHARED_LIBRARY_EXPORT__)
	/**
	 * \~russian
	 * @brief Отдача символов берётся от оснастки: у MS Windows это __declspec(dllexport)
	 *
	 * \~english
	 * @brief The export of the symbols is taken from the toolchain: under MS Windows it is __declspec(dllexport)
	 *
	 * \~
	 */
	#define __AWH_SHARED_EXPORT__ __AWH_DECL_EXPORT__
/**
 * \~russian
 * @brief Сборка приложения берёт символы
 *
 * \~english
 * @brief The build of the application takes the symbols
 *
 * \~
 */
#elif defined(__AWH_SHARED_LIBRARY_IMPORT__)
	/**
	 * \~russian
	 * @brief Взятие символов берётся от оснастки: у MS Windows это __declspec(dllimport)
	 *
	 * \~english
	 * @brief Taking the symbols is taken from the toolchain: under MS Windows it is __declspec(dllimport)
	 *
	 * \~
	 */
	#define __AWH_SHARED_EXPORT__ __AWH_DECL_IMPORT__
/**
 * \~russian
 * @brief Если мы работаем со статической библиотекой
 *
 * \~english
 * @brief If we work with a static library
 *
 * \~
 */
#else
	/**
	 * \~russian
	 * @brief Статическая сборка: отдавать и брать символы не требуется
	 *
	 * \~english
	 * @brief A static build: there is no need to export or take the symbols
	 *
	 * \~
	 */
	#define __AWH_SHARED_EXPORT__
#endif

/**
 * \~russian
 * @brief Отдача явных инстанцирований шаблонов при сборке динамической библиотеки MSVC
 *
 * @details MSVC не переносит указание отдачи с объявления шаблона на его явное
 *          инстанцирование, поэтому шаблонные методы отдаются отдельной пометкой.
 *
 * \~english
 * @brief Export of explicit template instantiations when building an MSVC dynamic library
 *
 * @details MSVC does not carry the export directive from a template declaration to its
 *          explicit instantiation, so template methods are exported by a separate mark.
 *
 * \~
 */
#if defined(_MSC_VER) && defined(__AWH_SHARED_LIBRARY_EXPORT__)
	/**
	 * \~russian
	 * @brief Пометка отдачи явного инстанцирования шаблона у MSVC
	 *
	 * \~english
	 * @brief Export mark of an explicit template instantiation for MSVC
	 *
	 * \~
	 */
	#define __AWH_SHARED_TEMPLATE_EXPORT__ __declspec(dllexport)
/**
 * \~russian
 * @brief Прочие оснастки и статическая сборка
 *
 * \~english
 * @brief Other toolchains and static builds
 *
 * \~
 */
#else
	/**
	 * \~russian
	 * @brief Пометка отдачи явного инстанцирования не требуется
	 *
	 * \~english
	 * @brief Export mark of an explicit instantiation is not required
	 *
	 * \~
	 */
	#define __AWH_SHARED_TEMPLATE_EXPORT__
#endif

/**
 * \~russian
 * @brief Полное имя текущей функции
 *
 * @details Имя это уходит в журнал отладки при всяком сообщении об отказе и служит
 *          опознавателем места. Оснастки зовут его по-разному, но смысл один -
 *          подпись функции со всеми доводами и пространствами имён.
 *
 * @note У MSVC имя своё, `__FUNCSIG__`, и объявляется оно здесь именем GCC: мест
 *       обращения свыше шести тысяч, и подстановка в каждом означала бы правку,
 *       какую нечем проверить, ради написания одного и того же
 *
 * \~english
 * @brief The full name of the current function
 *
 * @details That name goes into the debug log with every failure report and serves as the
 *          identifier of the place. The toolchains call it differently, but the meaning is one -
 *          the signature of the function with all its arguments and namespaces.
 *
 * @note MSVC has its own name, `__FUNCSIG__`, and it is declared here under the GCC name: there
 *       are over six thousand places of use, and substituting in each would mean an edit with
 *       nothing to verify it by, for the sake of spelling one and the same thing
 *
 * \~
 */
#if defined(_MSC_VER) && !defined(__PRETTY_FUNCTION__)
	/**
	 * \~russian
	 * @brief Имя GCC объявляется через имя MSVC, а не наоборот: править шесть тысяч обращений
	 *        незачем, да и нечем проверить такую правку
	 *
	 * \~english
	 * @brief The GCC name is declared through the MSVC name rather than the other way round: there is
	 *        no point in editing six thousand references, and such an edit cannot be verified anyway
	 *
	 * \~
	 */
	#define __PRETTY_FUNCTION__ __FUNCSIG__
#endif

/**
 * \~russian
 * @brief Если компилятор принадлежит к Visual Studio
 *
 * \~english
 * @brief If the compiler belongs to Visual Studio
 *
 * \~
 */
#if defined(_MSC_VER)
	/**
	 * \~russian
	 * @brief Принудительная подстановка средствами Visual Studio
	 *
	 * \~english
	 * @brief Forced substitution using Visual Studio tools
	 *
	 * \~
	 */
	#define __AWH_INLINE__ inline
	/**
	 * \~russian
	 * @brief Принудительное встраивание для точечно отобранных функций
	 *
	 * @details Под MSVC обычное встраивание оставлено оптимизатору: принудительное
	 *          на тяжёлых шаблонных помощниках раздувало сборку до часов. Этот
	 *          макрос возвращает его только там, где замер показал потерю скорости.
	 *
	 * \~english
	 * @brief Forced inlining for individually selected functions
	 *
	 * @details Under MSVC ordinary inlining is left to the optimizer: forcing it on
	 *          heavy template helpers inflated builds to hours. This macro restores
	 *          it only where measurement showed a speed loss.
	 *
	 * \~
	 */
	#define __AWH_FORCE_INLINE__ __forceinline
	/**
	 * \~russian
	 * @brief Обозначение вызова, встраивание которого запрещено
	 *
	 * \~english
	 * @brief Designation of a call that is prohibited from being embedded
	 *
	 * \~
	 */
	#define __AWH_NO_INLINE__ __declspec(noinline)
/**
 * \~russian
 * @brief Если компилятор принадлежит к семейству GCC или Clang
 *
 * \~english
 * @brief If the compiler belongs to the GCC or Clang family
 *
 * \~
 */
#else
	/**
	 * \~russian
	 * @brief Принудительная подстановка средствами GCC и Clang
	 *
	 * \~english
	 * @brief Forced inlining via GCC and Clang
	 *
	 * \~
	 */
	#define __AWH_INLINE__ inline __attribute__((always_inline))
	/**
	 * \~russian
	 * @brief Принудительное встраивание для точечно отобранных функций
	 *
	 * @details На GCC и Clang совпадает с обычным макросом встраивания: поведение
	 *          этих собирателей не менялось.
	 *
	 * \~english
	 * @brief Forced inlining for individually selected functions
	 *
	 * @details On GCC and Clang it matches the ordinary inlining macro: the behavior
	 *          of these compilers is unchanged.
	 *
	 * \~
	 */
	#define __AWH_FORCE_INLINE__ __AWH_INLINE__
	/**
	 * \~russian
	 * @brief Обозначение вызова, встраивание которого запрещено
	 *
	 * \~english
	 * @brief Designation of a call that is prohibited from being embedded
	 *
	 * \~
	 */
	#define __AWH_NO_INLINE__ __attribute__((noinline))
#endif

/**
 * \~russian
 * @brief Подсчёт взведённых разрядов машинного слова
 *
 * @details Оснастки GCC и clang несут для этого встроенный приём, переводимый в одну
 *          команду вычислителя. У MSVC приёма с тем же именем нет, а имеющиеся зависят
 *          от набора команд: у x86-64 это `__popcnt64`, требующий поддержки POPCNT, у
 *          ARM64 - свои. Оттого здесь берётся счёт без обращения к набору команд:
 *          место это не горячее, а верность важнее одной команды.
 *
 * \~english
 * @brief Counting the set bits of a machine word
 *
 * @details GCC and clang carry a built-in for this, translated into a single instruction of the
 *          processor. MSVC has no built-in of the same name, and the ones it has depend on the
 *          instruction set. Hence a count that does not address the instruction set is used here:
 *          this place is not hot, and correctness matters more than a single instruction.
 *
 * \~
 */
#if defined(_MSC_VER)
	/**
	 * \~russian
	 * @brief Счёт сводится к сложению разрядов блоками и последнему умножению
	 *
	 * \~english
	 * @brief The count comes down to summing the bits in blocks and to a final multiplication
	 *
	 * \~
	 */
	[[maybe_unused]] static __AWH_NO_INLINE__ int __awh_popcount64__(const unsigned long long value) noexcept {
		// Счётчик взведённых разрядов
		unsigned long long count = value;
		// Складываем разряды попарами
		count = (count - ((count >> 1) & 0x5555555555555555ull));
		// Складываем разряды четвёрками
		count = ((count & 0x3333333333333333ull) + ((count >> 2) & 0x3333333333333333ull));
		// Складываем разряды восьмёрками
		count = ((count + (count >> 4)) & 0x0F0F0F0F0F0F0F0Full);
		// Собираем итог старшим байтом произведения
		return static_cast <int> ((count * 0x0101010101010101ull) >> 56);
	}
/**
 * \~russian
 * @brief У GCC и clang есть встроенный приём, переводимый в одну команду вычислителя
 *
 * \~english
 * @brief GCC and clang carry a built-in translated into a single instruction of the processor
 *
 * \~
 */
#else
	/**
	 * \~russian
	 * @brief Счёт ведёт встроенный приём оснастки
	 *
	 * \~english
	 * @brief The count is driven by the built-in of the toolchain
	 *
	 * \~
	 */
	[[maybe_unused]] static __AWH_NO_INLINE__ int __awh_popcount64__(const unsigned long long value) noexcept {
		// Счёт ведёт встроенный приём оснастки
		return __builtin_popcountll(value);
	}
#endif

/**
 * \~russian
 * @brief Плотная укладка полей структуры
 *
 * @details Оснастки расходятся не написанием, а УСТРОЙСТВОМ указания: у GCC и clang
 *          плотность задаётся признаком, стоящим ПОСЛЕ объявления, а у MSVC — парой
 *          указаний препроцессору, обнимающих объявление целиком. Одним именем это не
 *          покрыть, оттого имён три, и ставятся они все:
 *
 *          `__AWH_PACK_BEGIN__ typedef struct { ... } __AWH_PACKED__ record_t; __AWH_PACK_END__`
 *
 *          Там, где указания не нужны, они разворачиваются в пустоту, и обратно.
 *
 * @warning Плотная укладка — не украшение: ею описываются заголовки протоколов и записи
 *          обмена, чьё расположение задано не нами. Потеря её оснасткой не даёт ни отказа,
 *          ни предупреждения — выравнивание молча раздвигает поля, и разъезжается разбор
 *          уже в сети, а не при сборке.
 *
 * \~english
 * @brief Tight packing of structure fields
 *
 * @details The toolchains differ not in spelling but in the STRUCTURE of the directive: GCC and clang
 *          express packing by an attribute placed AFTER the declaration, while MSVC uses a pair of
 *          preprocessor directives embracing the whole declaration. One name cannot cover that,
 *          hence three names, and all of them are placed:
 *
 *          `__AWH_PACK_BEGIN__ typedef struct { ... } __AWH_PACKED__ record_t; __AWH_PACK_END__`
 *
 *          Where the directives are not needed they expand into nothing, and back.
 *
 * @warning Tight packing is not an ornament: it describes protocol headers and exchange records whose
 *          layout is not set by us. Losing it produces neither failure nor warning — alignment silently
 *          spreads the fields apart, and the parsing falls apart in the network, not at build time.
 *
 * \~
 */
#if defined(_MSC_VER)
	/**
	 * \~russian
	 * @brief Начало области плотной укладки: кладём единицу в pack
	 *
	 * \~english
	 * @brief The beginning of the tight packing area: we put the one into pack
	 *
	 * \~
	 */
	#define __AWH_PACK_BEGIN__ __pragma(pack(push, 1))
	/**
	 * \~russian
	 * @brief Конец области плотной укладки: снимаем прежнюю настройку pack
	 *
	 * \~english
	 * @brief The end of the tight packing area: we take the former pack setting off
	 *
	 * \~
	 */
	#define __AWH_PACK_END__ __pragma(pack(pop))
	/**
	 * \~russian
	 * @brief Признак плотной укладки у объявления пуст: у MSVC её несёт область вокруг
	 *
	 * \~english
	 * @brief The tight packing mark at the declaration is empty: under MSVC the area around carries it
	 *
	 * \~
	 */
	#define __AWH_PACKED__
/**
 * \~russian
 * @brief Плотность задаётся признаком у самого объявления
 *
 * \~english
 * @brief The packing is set by an attribute at the very declaration
 *
 * \~
 */
#else
	/**
	 * \~russian
	 * @brief Начало области плотной укладки пусто: у GCC и clang её несёт признак объявления
	 *
	 * \~english
	 * @brief The beginning of the tight packing area is empty: for GCC and clang the attribute of the declaration carries it
	 *
	 * \~
	 */
	#define __AWH_PACK_BEGIN__
	/**
	 * \~russian
	 * @brief Конец области плотной укладки пуст по той же причине
	 *
	 * \~english
	 * @brief The end of the tight packing area is empty for the same reason
	 *
	 * \~
	 */
	#define __AWH_PACK_END__
	/**
	 * \~russian
	 * @brief Признак плотной укладки у объявления — атрибут packed
	 *
	 * \~english
	 * @brief The tight packing mark at the declaration is the packed attribute
	 *
	 * \~
	 */
	#define __AWH_PACKED__ __attribute__((packed))
#endif

/**
 * \~russian
 * @brief Признак того, что size_t и ssize_t являются самостоятельными типами
 *
 * @details Шаблоны создаются явно, для каждого типа порознь. Обыкновенно size_t совпадает
 *          с uint64_t, а ssize_t с int64_t, и создание их отдельно оказалось бы повторным
 *          - сборка на это отвечает отказом. Но есть системы, где типы эти самостоятельны,
 *          и там создание их необходимо, иначе не найдётся тела.
 *
 *          Проверено опытом на девяти системах через std::is_same:
 *
 *          - самостоятельны: macOS, OpenBSD
 *          - совпадают: FreeBSD, NetBSD, Solaris, OpenIndiana, Linux, Windows
 *
 * @note Перечень выделен в отдельный признак затем, что прежде он переписывался в каждом
 *       условии порознь - тридцать три места в пяти файлах - и довод его не был записан
 *       нигде
 *
 * @warning В прежнем перечне стоял Linux, записанный как `__Linux__`. Признака такого не
 *          объявляет ни один компилятор - они дают `__linux__`, - оттого условие там было
 *          всегда ложно, и лишь этим сборка Linux и держалась: типы там совпадают, и
 *          создание их отдельно её бы сломало. Написание это исправлять **нельзя**,
 *          Linux следует убрать из перечня вовсе, что здесь и сделано
 *
 * \~english
 * @brief Indication that size_t and ssize_t are types of their own
 *
 * @details The templates are instantiated explicitly, for every type separately. Ordinarily size_t coincides
 *          with uint64_t, and ssize_t with int64_t, and instantiating them separately would turn out to be a repetition
 *          — the build answers to that with a failure. But there are systems where those types are of their own,
 *          and there instantiating them is necessary, otherwise no body will be found.
 *
 *          Checked by experience on nine systems through std::is_same:
 *          - of their own: macOS, OpenBSD
 *          - coincide: FreeBSD, NetBSD, Solaris, OpenIndiana, Linux, Windows
 *
 * @note The list is set apart as a separate indication because before it was rewritten in every
 *       condition separately — thirty-three places in five files — and its ground was written down
 *       nowhere
 *
 * @warning The former list held Linux, written as `__Linux__`. No compiler declares such an
 *          indication — they give `__linux__` — which is why the condition there was
 *          always false, and it is by that alone that the Linux build held: the types coincide there, and
 *          instantiating them separately would have broken it. That spelling **must not** be corrected,
 *          Linux should be removed from the list altogether, which is what is done here
 *
 * \~
 */
#if defined(__APPLE__) || defined(__MACH__) || defined(__OpenBSD__)
	/**
	 * \~russian
	 * @brief Признак ставится лишь на macOS и OpenBSD — там типы самостоятельны
	 *
	 * \~english
	 * @brief The indication is set only on macOS and OpenBSD — there the types are of their own
	 *
	 * \~
	 */
	#define __AWH_DISTINCT_SIZE_TYPES__ 1
#endif

/**
 * \~russian
 * @brief Признак того, что long long и unsigned long long являются самостоятельными типами
 *
 * @details Шаблоны создаются явно, для каждого типа порознь. Обыкновенно long long
 *          совпадает с int64_t, а unsigned long long с uint64_t, и создание их отдельно
 *          оказалось бы повторным - сборка на это отвечает отказом. Но есть системы, где
 *          типы эти самостоятельны, и там создание их необходимо, иначе не найдётся тела.
 *
 *          Проверено опытом через std::is_same:
 *
 *          - самостоятельны: Linux LP64, FreeBSD, DragonFly, NetBSD, Solaris,
 *            OpenIndiana - там int64_t есть long, а long long шире его по имени вида
 *          - совпадают: macOS, OpenBSD, Windows - там int64_t есть long long
 *
 * @note Признак выделен отдельно от DISTINCT_SIZE_TYPES затем, что составы систем у
 *       них разные: macOS и OpenBSD держат size_t самостоятельным, а long long там
 *       совпадает с разрядным видом, тогда как на Linux и BSD наоборот
 *
 * \~english
 * @brief Indication that long long and unsigned long long are types of their own
 *
 * @details The templates are instantiated explicitly, for every type separately. Ordinarily
 *          long long coincides with int64_t, and unsigned long long with uint64_t, and
 *          instantiating them separately would turn out to be a repetition — the build answers
 *          to that with a failure. But there are systems where those types are of their own,
 *          and there instantiating them is necessary, otherwise no body will be found.
 *
 *          Checked by experience through std::is_same:
 *
 *          - of their own: Linux LP64, FreeBSD, DragonFly, NetBSD, Solaris,
 *            OpenIndiana - there int64_t is long, and long long is wider by type name
 *          - coincide: macOS, OpenBSD, Windows - there int64_t is long long
 *
 * @note The indication is set apart from DISTINCT_SIZE_TYPES because the system sets
 *       differ: macOS and OpenBSD keep size_t of its own, while long long there
 *       coincides with the bit-wide type, whereas on Linux and BSD it is the other way round
 *
 * \~
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__DragonFly__) || defined(__NetBSD__) || defined(__sun__)
	/**
	 * \~russian
	 * @brief Признак ставится лишь там, где long long самостоятелен
	 *
	 * \~english
	 * @brief The indication is set only where long long is of its own
	 *
	 * \~
	 */
	#define __AWH_DISTINCT_LONG_LONG_TYPES__ 1
#endif

/**
 * \~russian
 * @brief Признак того, что ядро само разводит подключения между процессами кластера
 *
 * @details Кластер держит по слушающему сокету на процесс, все они встают на один и тот
 *          же порт, а ядро раздаёт им входящие подключения. Так поступают лишь три
 *          системы, и признак этот выделен в отдельный макрос, чтобы перечень их лежал в
 *          одном месте, а не переписывался в каждом условии порознь.
 *
 *          Проверено опытом на стендах: три сокета встают на один порт, следом идут
 *          тридцать подключений, и считается, скольким сокетам они достались.
 *
 *          - Linux - разводит с версии 3.9
 *          - FreeBSD - разводит **лишь** через `SO_REUSEPORT_LB`, заведённую в 12.0;
 *            обычная `SO_REUSEPORT` там отдаёт все подключения последнему сокету
 *          - Solaris - разводит обычной `SO_REUSEPORT`, как и Linux
 *
 * @note Прочие системы кластера такого не несут, и включать его им во вред: подключения
 *       достанутся одному процессу, а прочие простоят впустую. macOS, NetBSD и OpenBSD
 *       настройку **объявляют**, привязку нескольких сокетов допускают, но не разводят
 *       ничего - все подключения идут последнему привязавшемуся. OpenIndiana же не
 *       объявляет её вовсе
 *
 * @warning Solaris и OpenIndiana здесь **расходятся**, хотя обе объявляют `__sun`, и
 *          различать их приходится по `__illumos__` - его объявляет лишь вторая. Это
 *          первое расхождение между ними, встреченное в работе: по SCTP они шли вместе
 *
 * @note MS Windows в перечень не входит намеренно и войти не может, но причина здесь
 *       не та, что у macOS, NetBSD и OpenBSD. Тем разводящей настройки тоже недостаёт,
 *       однако у них есть второй путь - слушающий сокет заводится единожды и достаётся
 *       дочерним процессам наследованием через `fork`, а ядро разводит подключения
 *       между теми, кто принимает на **одном и том же** сокете. У MS Windows нет ни
 *       того, ни другого: `SO_REUSEPORT` не объявлена Winsock вовсе, а прямого
 *       соответствия `fork` не существует
 *
 *       Проверено опытом на стенде Windows 10 x86-64, MinGW64: два слушателя с
 *       `SO_REUSEADDR` привязываются к одному порту без отказа, но все десять пробных
 *       подключений принял один из них, второй не получил ни одного. Иначе говоря,
 *       привязка проходит, а разведения не происходит, и опереться на неё нельзя
 *
 *       Путь для MS Windows - тот же по сути, что у macOS и OpenBSD: воркеры принимают
 *       на одном сокете. Достаётся он им не наследованием, а передачей через
 *       `WSADuplicateSocket` служебным сообщением по каналу кластера. Работа эта
 *       относится к `unit::Server` и ждёт готовности движка ввода-вывода, см.
 *       src/net/backend/win/README.md
 *
 * \~english
 * @brief Indication that the kernel itself distributes the connections between the processes of the cluster
 *
 * @details The cluster keeps one listening socket per process, all of them stand on one and the same
 *          port, and the kernel hands the incoming connections out to them. Only three systems
 *          behave that way, and this indication is set apart as a separate macro so that their list lies in
 *          one place rather than being rewritten in every condition separately.
 *
 *          Checked by experience on the stands: three sockets stand on one port, then go
 *          thirty connections, and it is counted how many sockets got them.
 *
 *          - Linux — distributes since version 3.9
 *          - FreeBSD — distributes **only** through `SO_REUSEPORT_LB`, introduced in 12.0;
 *            the ordinary `SO_REUSEPORT` there gives all the connections to the last socket
 *          - Solaris — distributes by the ordinary `SO_REUSEPORT`, like Linux
 *
 * @note The other systems carry no such cluster, and enabling it for them is to their harm: the connections
 *       will go to one process, while the others will stand idle in vain. macOS, NetBSD and OpenBSD
 *       **declare** the setting, admit the binding of several sockets, but distribute
 *       nothing — all the connections go to the last one that bound. OpenIndiana, on the other hand, does not
 *       declare it at all
 *
 * @warning Solaris and OpenIndiana here **diverge**, although both declare `__sun`, and
 *          they have to be told apart by `__illumos__` — only the second one declares it. This is
 *          the first divergence between them met in the work: on SCTP they went together
 *
 * @note MS Windows is not in the list deliberately and cannot enter it, but the reason here
 *       is not the one of macOS, NetBSD and OpenBSD. Those also lack the distributing setting,
 *       however they have a second way — the listening socket is created once and is passed to
 *       the child processes by inheritance through `fork`, while the kernel distributes the connections
 *       between those accepting on **one and the same** socket. MS Windows has neither
 *       of the two: `SO_REUSEPORT` is not declared by Winsock at all, and a direct
 *       counterpart of `fork` does not exist
 *
 *       Checked by experience on the Windows 10 x86-64 stand, MinGW64: two listeners with
 *       `SO_REUSEADDR` bind to one port without a failure, but all ten trial
 *       connections were accepted by one of them, the second got not a single one. In other words,
 *       the binding goes through, while no distribution happens, and it cannot be relied upon
 *
 *       The way for MS Windows is in essence the same as for macOS and OpenBSD: the workers accept
 *       on one socket. They get it not by inheritance but by a hand-over through
 *       `WSADuplicateSocket` as a service message over the cluster channel. That work
 *       belongs to `unit::Server` and awaits the readiness of the input-output engine, see
 *       src/net/backend/win/README.md
 *
 * \~
 */
#if defined(__linux__) || (defined(__sun) && !defined(__illumos__))
	/**
	 * \~russian
	 * @brief Разводящая настройка заведена в Linux 3.9 и Solaris 11.4
	 *
	 * \~english
	 * @brief The distributing setting was introduced in Linux 3.9 and Solaris 11.4
	 *
	 * \~
	 */
	#define __AWH_CLUSTER_BALANCE__ 1
/**
 * \~russian
 * @brief Число версии FreeBSD объявляет не компилятор, а заголовок: без его подключения
 *        проверка версии молча не срабатывает, и разводящая настройка теряется
 *
 * \~english
 * @brief The version number of FreeBSD is declared not by the compiler but by the header: without its inclusion
 *        the version check silently fails, and the distributing setting is lost
 *
 * \~
 */
#elif defined(__FreeBSD__)
	/**
	 * \~russian
	 * @brief Подключаем заголовок, несущий число версии FreeBSD
	 *
	 * \~english
	 * @brief We include the header that carries the version number of FreeBSD
	 *
	 * \~
	 */
	#include <sys/param.h>
	/**
	 * \~russian
	 * @brief Проверка версии по числу, какого компилятор не даёт
	 *
	 * \~english
	 * @brief The version check by the number the compiler does not give
	 *
	 * \~
	 */
	#if defined(__FreeBSD_version) && (__FreeBSD_version >= 1200000)
		/**
		 * \~russian
		 * @brief Разводящая настройка заведена в FreeBSD 12.0 и выше
		 *
		 * \~english
		 * @brief The distributing setting was introduced in FreeBSD 12.0 and above
		 *
		 * \~
		 */
		#define __AWH_CLUSTER_BALANCE__ 1
	#endif
#endif

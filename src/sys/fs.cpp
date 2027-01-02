/**
 * @file fs.cpp
 * @date 2026-01-23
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
 * @brief Реализация модуля работы с файловой системой — чтение и запись файлов, обход каталогов, получение атрибутов,
 *        создание и удаление объектов ФС с нативной поддержкой macOS, Windows, Linux, FreeBSD, NetBSD, OpenBSD,
 *        Solaris и OpenIndiana
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Для операционной системы MS Windows
 */
#if defined(_WIN32) || defined(_WIN64)
	/**
	 * Подключаем единую точку подключения системных заголовков MS Windows
	 *
	 * @note Подключается она прежде прочих заголовков MS Windows: те самостоятельными
	 *       не являются и требуют, чтобы базовые типы были объявлены до них
	 *
	 * @warning Порядок этот обязателен, а не опрятен: `shlobj.h` тянет за собой ветхий
	 *          `winsock.h`, и подключённый следом `winsock2.h` объявляет `sockaddr`
	 *          вторично. Оснастка MinGW такое сносила молча, MSVC отвечает отказом
	 *          «переопределение типа struct» - и указывает при этом на заголовок
	 *          системы, а не на место, где порядок нарушен
	 *
	 */
	#include "../../include/sys/macro/win32.hpp"

	/**
	 * Системные заголовочные файлы
	 */
	#include <tchar.h>
	#include <shlobj.h>
	#include <objbase.h>
	#include <strsafe.h>
#endif

/**
 * Стандартные заголовочные файлы
 */
#include <vector>
#include <atomic>
#include <climits>
#include <cstring>
#include <fstream>
#include <sstream>
#include <cstdlib>
#include <fcntl.h>

/**
 * Заголовок замков файлов принадлежит наречиям POSIX: у оснастки MSVC его нет вовсе,
 * а приёмов его библиотека здесь не зовёт - подключение остаётся лишь для тех систем,
 * где он есть
 */
#if !defined(_MSC_VER)
	/**
	 * Подключаем системные заголовочные файлы
	 */
	#include <setjmp.h>
	#include <sys/file.h>
#endif

/**
 * Системные заголовочные файлы
 */
#include <sys/stat.h>
#include <sys/types.h>

/**
 * Для операционной системы MS Windows
 */
#if defined(_WIN32) || defined(_WIN64)
	/**
	 * Системные заголовочные файлы
	 */
	#include <sddl.h>
	#include <conio.h>
	#include <aclapi.h>
	#include <direct.h>
/**
 * Для операционной системы не являющейся MS Windows
 */
#else
	/**
	 * Системные заголовочные файлы
	 */
	#include <pwd.h>
	#include <unistd.h>
	#include <sys/mman.h>

	/**
	 * Расширенные атрибуты: macOS и Linux - xattr, FreeBSD и NetBSD - extattr. У OpenBSD их нет,
	 * у Solaris они устроены иначе (каталог атрибутов через attropen), а libc DragonFly даёт лишь
	 * extattr_get_file и extattr_set_file - без списка атрибутов и без работы с самой ссылкой
	 * (extattr_list_link объявлен в заголовке, но при связывании не находится)
	 */
	#if defined(__APPLE__) || defined(__MACH__) || defined(__linux__)
		/**
		 * Подключаем системный заголовочный файл
		 */
		#include <sys/xattr.h>
	/**
	 * Для операционной системы FreeBSD или NetBSD
	 */
	#elif defined(__FreeBSD__) || defined(__NetBSD__)
		/**
		 * Подключаем системный заголовочный файл
		 */
		#include <sys/extattr.h>
	#endif
#endif

/**
 * Если операционной системой является macOS
 */
#if defined(__APPLE__) || defined(__MACH__)
	/**
	 * Системный заголовочный файл
	 */
	#include <TargetConditionals.h>

	/**
	 * Если целевая платформа является настольной macOS и разбор alias-файлов не отключён
	 *
	 * @note Признак TARGET_OS_MAC равен единице на всех платформах Apple, а не на
	 *       одной macOS, поэтому настольную систему отличает нулевой TARGET_OS_IPHONE:
	 *       он покрывает iOS, tvOS, watchOS и visionOS. Alias есть только в настольной
	 *       файловой системе, и разбирать его больше негде. Проверяются значения, а не
	 *       определённость: TargetConditionals.h определяет все признаки на каждой
	 *       платформе (нулём либо единицей), и проверка defined() выключала разбор на
	 *       самой macOS - псевдоним упаковывался обычным файлом
	 *
	 * @note Разбор отключается параметром сборки CMAKE_NO_MACOS_ALIAS. Отключать
	 *       его есть смысл там, где процесс не работает с Foundation больше ни для
	 *       чего: только этот разбор и тянет в процесс связку libobjc,
	 *       CoreFoundation и Foundation, а с ней 4.2 МБ резидентных страниц. Для
	 *       настольного приложения экономия мнимая - Foundation там загружен и без
	 *       нас, - а для служб и утилит настоящая
	 *
	 */
	#if (TARGET_OS_MAC && !TARGET_OS_IPHONE) && !defined(AWH_NO_MACOS_ALIAS)
		/**
		 * Включаем поддержку Objective-C автоматического управления памятью
		 */
		#define __AWH_USE_MACOS_ALIAS_RESOLUTION__ 1

		/**
		 * ← #import допустим в .cpp при -x objective-c++
		 */
		#import <Foundation/Foundation.h>
	#endif
#endif

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/fs.hpp"
#include "../../include/sys/fmk.hpp"
#include "../../include/sys/log.hpp"
#include "../../include/sys/dirent.hpp"
#include "../../include/sys/signals.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Инкапсулируем статические типы данных в основное пространство имён
 *
 */
namespace awh {
	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		/**
		 * @brief Класс для автоматического управления каталогом Windows (RAII)
		 *
		 */
		class HandleDir {
			private:
				/**
				 * @brief Место обхода каталога
				 *
				 */
				typedef struct Place {
					// Адрес вложенного каталога
					string address;
					// Объект дескриптора вложенного каталога
					dir::_WDIR * handle;
					/**
					 * @brief Конструктор структуры для автоматического управления каталогом Windows (RAII)
					 *
					 * @param handle  объект дескриптора вложенного каталога
					 * @param address адрес вложенного каталога
					 *
					 */
					explicit Place(dir::_WDIR * handle, string_view address) noexcept :
					 address{address}, handle(handle) {}
				} place_t;
			private:
				// Признак того, что незавершённую запись надлежит отдать повторно
				bool _repeat;
				// Признак незавершённого обхода
				bool _active;
			private:
				// Число долей незавершённой записи, отданных прежде
				size_t _delivered;
			private:
				// Вид незавершённой записи обхода
				uint8_t _pendingType;
			private:
				/**
				 * @brief Незавершённая запись обхода
				 *
				 * @note Отклик у видов `walkdir`, отдающих СОДЕРЖИМОЕ файла, вправе остановить
				 *       обход посреди файла. Запись эта тогда прочитана не до конца, а место её
				 *       в каталоге уже пройдено, - и без памяти о ней остаток файла был бы утерян
				 *       молча. Здесь и хранится адрес такой записи, вид её и число уже отданных
				 *       долей: продолжение отдаёт её повторно, а доли, отданные прежде, пропускает
				 *
				 */
				string _pending;
				// Адрес каталога, которому объект служит
				string _address;
			private:
				// Объект дескриптора
				dir::_WDIR * _handle;
			private:
				/**
				 * @brief Места обхода вложенных каталогов
				 *
				 * @note Корень обхода здесь НЕ лежит: он живёт в `_handle` и по исчерпании не
				 *       закрывается, а перематывается. Тем и окупается внешний объект каталога -
				 *       повторный обзор того же каталога идёт мимо повторного открытия
				 *
				 */
				vector <place_t> _places;
			public:
				/**
				 * @brief Функция забвения незавершённой записи обхода
				 *
				 */
				void done() noexcept;
				/**
				 * @brief Функция перемотки каталога к началу
				 *
				 */
				void rewind() noexcept;
				/**
				 * @brief Функция сброса состояния обхода
				 *
				 * @note Закрываются и вложенные каталоги, и сам корень: объект после сброса
				 *       чист и готов служить иному адресу
				 *
				 */
				void reset() noexcept;
			public:
				/**
				 * @brief Функция проверки пустоты стопки мест обхода
				 *
				 * @return признак того, что обход идёт по самому корню
				 *
				 */
				bool empty() const noexcept;
				/**
				 * @brief Функция проверки валидности
				 *
				 * @return валидность каталога
				 *
				 */
				bool valid() const noexcept;
				/**
				 * @brief Функция проверки необходимости повторной выдачи записи
				 *
				 * @return признак того, что незавершённую запись надлежит отдать повторно
				 *
				 */
				bool repeat() const noexcept;
			public:
				/**
				 * @brief Функция извлечения числа отданных прежде долей
				 *
				 * @return число долей незавершённой записи, отданных прежде
				 *
				 */
				size_t delivered() const noexcept;
				/**
				 * @brief Функция извлечения вида незавершённой записи обхода
				 *
				 * @return вид незавершённой записи
				 *
				 */
				uint8_t pendingType() const noexcept;
			public:
				/**
				 * @brief Функция установки объекта дескриптора
				 *
				 * @param handle объект дескриптора
				 *
				 */
				void set(dir::_WDIR * handle) noexcept;
			public:
				/**
				 * @brief Функция проверки незавершённости обхода
				 *
				 * @return признак того, что обход начат и до конца не доведён
				 *
				 */
				bool active() const noexcept;
				/**
				 * @brief Функция установки признака незавершённости обхода
				 *
				 * @param active признак незавершённости обхода
				 *
				 */
				void active(const bool active) noexcept;
			public:
				/**
				 * @brief Функция извлечения адреса каталога, которому объект служит
				 *
				 * @return адрес каталога
				 *
				 */
				const string & address() const noexcept;
				/**
				 * @brief Функция установки адреса каталога, которому объект служит
				 *
				 * @param address адрес каталога
				 *
				 */
				void address(string_view address) noexcept;
			public:
				/**
				 * @brief Функция извлечения дескриптора верхнего места обхода
				 *
				 * @return объект дескриптора вложенного каталога
				 *
				 */
				dir::_WDIR * top() const noexcept;
				/**
				 * @brief Функция извлечения адреса верхнего места обхода
				 *
				 * @return адрес вложенного каталога
				 *
				 */
				const string & topAddress() const noexcept;
			public:
				/**
				 * @brief Функция снятия верхнего места обхода
				 *
				 */
				void pop() noexcept;
				/**
				 * @brief Функция добавления места обхода
				 *
				 * @param handle  объект дескриптора вложенного каталога
				 * @param address адрес вложенного каталога
				 *
				 */
				void push(dir::_WDIR * handle, string_view address) noexcept;
			public:
				/**
				 * @brief Функция извлечения адреса незавершённой записи обхода
				 *
				 * @return адрес незавершённой записи
				 *
				 */
				const string & pending() const noexcept;
				/**
				 * @brief Функция запоминания незавершённой записи обхода
				 *
				 * @param address   адрес незавершённой записи
				 * @param type      вид незавершённой записи
				 * @param delivered число долей записи, отданных прежде
				 *
				 */
				void pending(string_view address, const uint8_t type, const size_t delivered) noexcept;
			public:
				/**
				 * @brief Оператор приведения к типу
				 *
				 * @return объект дескриптора
				 *
				 */
				operator dir::_WDIR * () const noexcept;
			public:
				/**
				 * @brief Конструктор класса Инкапсулируем статические типы данных в основное пространство имён
				 *
				 */
				explicit HandleDir() noexcept;
				/**
				 * @brief Конструктор класса Инкапсулируем статические типы данных в основное пространство имён
				 *
				 * @param handle объект дескриптора
				 *
				 */
				explicit HandleDir(dir::_WDIR * handle) noexcept;
				/**
				 * @brief Деструктор класса Инкапсулируем статические типы данных в основное пространство имён
				 *
				 */
				~HandleDir() noexcept;
		};
		/**
		 * @brief Функция забвения незавершённой записи обхода
		 *
		 */
		void HandleDir::done() noexcept {
			// Сбрасываем число отданных прежде долей
			this->_delivered = 0;
			// Сбрасываем вид незавершённой записи
			this->_pendingType = 0;
			// Снимаем признак повторной выдачи записи
			this->_repeat = false;
			// Выполняем очистку адреса незавершённой записи
			_pending.clear();
		}
		/**
		 * @brief Функция перемотки каталога к началу
		 *
		 */
		void HandleDir::rewind() noexcept {
			// Если каталог валиден
			if(valid())
				// Выполняем перемотку каталога к началу
				dir::_wrewinddir(_handle);
		}
		/**
		 * @brief Функция сброса состояния обхода
		 *
		 * @note Закрываются и вложенные каталоги, и сам корень:
		 *       объект после сброса чист и готов служить иному адресу
		 *
		 */
		void HandleDir::reset() noexcept {
			/**
			 * Выполняем закрытие всех вложенных каталогов
			 */
			for(auto & place : _places){
				// Если вложенный каталог валиден
				if(place.handle != nullptr)
					// Закрываем вложенный каталог
					dir::_wclosedir(place.handle);
			}
			// Выполняем очистку стопки мест обхода
			_places.clear();
			// Если каталог валиден
			if(valid()){
				// Закрываем каталог
				dir::_wclosedir(_handle);
				// Сбрасываем объект дескриптора
				this->_handle = nullptr;
			}
			// Сбрасываем признак незавершённости обхода
			this->_active = false;
			// Выполняем очистку адреса каталога
			_address.clear();
			// Выполняем забвение незавершённой записи обхода
			done();
		}
		/**
		 * @brief Функция проверки пустоты стопки мест обхода
		 *
		 * @return признак того, что обход идёт по самому корню
		 *
		 */
		bool HandleDir::empty() const noexcept {
			// Возвращаем признак пустоты стопки мест обхода
			return _places.empty();
		}
		/**
		 * @brief Функция проверки валидности
		 *
		 * @return валидность каталога
		 *
		 */
		bool HandleDir::valid() const noexcept {
			// Возвращаем результат проверки валидности каталога
			return (this->_handle != nullptr);
		}
		/**
		 * @brief Функция проверки необходимости повторной выдачи записи
		 *
		 * @return признак того, что незавершённую запись надлежит отдать повторно
		 *
		 */
		bool HandleDir::repeat() const noexcept {
			// Возвращаем признак повторной выдачи записи
			return _repeat;
		}
		/**
		 * @brief Функция извлечения числа отданных прежде долей
		 *
		 * @return число долей незавершённой записи, отданных прежде
		 *
		 */
		size_t HandleDir::delivered() const noexcept {
			// Возвращаем число отданных прежде долей
			return _delivered;
		}
		/**
		 * @brief Функция извлечения вида незавершённой записи обхода
		 *
		 * @return вид незавершённой записи
		 *
		 */
		uint8_t HandleDir::pendingType() const noexcept {
			// Возвращаем вид незавершённой записи
			return _pendingType;
		}
		/**
		 * @brief Функция установки объекта дескриптора
		 *
		 * @param handle объект дескриптора
		 *
		 */
		void HandleDir::set(dir::_WDIR * handle) noexcept {
			// Если установка ещё не выполнена
			if(!valid())
				// Выполняем установку
				this->_handle = handle;
		}
		/**
		 * @brief Функция проверки незавершённости обхода
		 *
		 * @return признак того, что обход начат и до конца не доведён
		 *
		 */
		bool HandleDir::active() const noexcept {
			// Возвращаем признак незавершённости обхода
			return _active;
		}
		/**
		 * @brief Функция установки признака незавершённости обхода
		 *
		 * @param active признак незавершённости обхода
		 *
		 */
		void HandleDir::active(const bool active) noexcept {
			// Выполняем установку признака незавершённости обхода
			this->_active = active;
		}
		/**
		 * @brief Функция извлечения адреса каталога, которому объект служит
		 *
		 * @return адрес каталога
		 *
		 */
		const string & HandleDir::address() const noexcept {
			// Возвращаем адрес каталога
			return _address;
		}
		/**
		 * @brief Функция установки адреса каталога, которому объект служит
		 *
		 * @param address адрес каталога
		 *
		 */
		void HandleDir::address(string_view address) noexcept {
			// Выполняем установку адреса каталога
			this->_address = address;
		}
		/**
		 * @brief Функция извлечения дескриптора верхнего места обхода
		 *
		 * @return объект дескриптора вложенного каталога
		 *
		 */
		dir::_WDIR * HandleDir::top() const noexcept {
			// Возвращаем дескриптор верхнего места обхода
			return (!_places.empty() ? _places.back().handle : nullptr);
		}
		/**
		 * @brief Функция извлечения адреса верхнего места обхода
		 *
		 * @return адрес вложенного каталога
		 *
		 */
		const string & HandleDir::topAddress() const noexcept {
			// Возвращаем адрес верхнего места обхода
			return (!_places.empty() ? _places.back().address : _address);
		}
		/**
		 * @brief Функция снятия верхнего места обхода
		 *
		 */
		void HandleDir::pop() noexcept {
			// Если стопка мест обхода не пуста
			if(!_places.empty()){
				// Если вложенный каталог валиден
				if(_places.back().handle != nullptr)
					// Закрываем вложенный каталог
					dir::_wclosedir(_places.back().handle);
				// Выполняем снятие верхнего места обхода
				_places.pop_back();
			}
		}
		/**
		 * @brief Функция добавления места обхода
		 *
		 * @param handle  объект дескриптора вложенного каталога
		 * @param address адрес вложенного каталога
		 *
		 */
		void HandleDir::push(dir::_WDIR * handle, string_view address) noexcept {
			// Если вложенный каталог валиден
			if(handle != nullptr)
				// Выполняем добавление места обхода
				_places.emplace_back(handle, address);
		}
		/**
		 * @brief Функция извлечения адреса незавершённой записи обхода
		 *
		 * @return адрес незавершённой записи
		 *
		 */
		const string & HandleDir::pending() const noexcept {
			// Возвращаем адрес незавершённой записи
			return _pending;
		}
		/**
		 * @brief Функция запоминания незавершённой записи обхода
		 *
		 * @param address   адрес незавершённой записи
		 * @param type      вид незавершённой записи
		 * @param delivered число долей записи, отданных прежде
		 *
		 */
		void HandleDir::pending(string_view address, const uint8_t type, const size_t delivered) noexcept {
			// Отмечаем запись подлежащей повторной выдаче
			this->_repeat = true;
			// Запоминаем адрес незавершённой записи
			this->_pending = address;
			// Запоминаем вид незавершённой записи
			this->_pendingType = type;
			// Запоминаем число отданных прежде долей
			this->_delivered = delivered;
		}
		/**
		 * @brief Оператор приведения к типу
		 *
		 * @return объект дескриптора
		 *
		 */
		HandleDir::operator dir::_WDIR * () const noexcept {
			// Возвращаем объект дескриптора
			return _handle;
		}
		/**
		 * @brief Конструктор класса Инкапсулируем статические типы данных в основное пространство имён
		 *
		 */
		HandleDir::HandleDir() noexcept :
		 _repeat(false), _active(false),
		 _delivered(0), _pendingType(0),
		 _pending{""}, _address{""},
		 _handle(nullptr) {}
		/**
		 * @brief Конструктор класса Инкапсулируем статические типы данных в основное пространство имён
		 *
		 * @param handle объект дескриптора
		 *
		 */
		HandleDir::HandleDir(dir::_WDIR * handle) noexcept :
		 _repeat(false), _active(false),
		 _delivered(0), _pendingType(0),
		 _pending{""}, _address{""},
		 _handle(handle) {}
		/**
		 * @brief Деструктор класса Инкапсулируем статические типы данных в основное пространство имён
		 *
		 */
		HandleDir::~HandleDir() noexcept {
			// Выполняем сброс состояния обхода вместе с закрытием каталогов
			reset();
		}

		/**
		 * @brief Класс для автоматического управления файлом Windows (RAII)
		 *
		 */
		class HandleFile {
			private:
				// Объект дескриптора
				HANDLE _handle;
			public:
				/**
				 * @brief Функция проверки валидности
				 *
				 * @return валидность дескриптора
				 *
				 */
				bool valid() const noexcept;
			public:
				/**
				 * @brief Функция установки объекта дескриптора
				 *
				 * @param handle объект дескриптора
				 *
				 */
				void set(HANDLE handle) noexcept;
			public:
				/**
				 * @brief Оператор приведения к типу
				 *
				 * @return объект дескриптора
				 *
				 */
				operator HANDLE() const noexcept;
			public:
				/**
				 * @brief Конструктор класса для автоматического управления файлом Windows (RAII)
				 *
				 */
				explicit HandleFile() noexcept;
				/**
				 * @brief Конструктор класса для автоматического управления файлом Windows (RAII)
				 *
				 * @param handle объект дескриптора
				 *
				 */
				explicit HandleFile(HANDLE handle) noexcept;
				/**
				 * @brief Деструктор класса для автоматического управления файлом Windows (RAII)
				 *
				 */
				~HandleFile() noexcept;
		};
		/**
		 * @brief Функция проверки валидности
		 *
		 * @return валидность дескриптора
		 *
		 */
		bool HandleFile::valid() const noexcept {
			// Возвращаем результат проверки валидности дескриптора
			return (
				(this->_handle != nullptr) &&
				(this->_handle != INVALID_HANDLE_VALUE)
			);
		}
		/**
		 * @brief Функция установки объекта дескриптора
		 *
		 * @param handle объект дескриптора
		 *
		 */
		void HandleFile::set(HANDLE handle) noexcept {
			// Если установка ещё не выполнена
			if(!valid())
				// Выполняем установку
				this->_handle = handle;
		}
		/**
		 * @brief Оператор приведения к типу
		 *
		 * @return объект дескриптора
		 *
		 */
		HandleFile::operator HANDLE() const noexcept {
			// Возвращаем объект дескриптора
			return _handle;
		}
		/**
		 * @brief Конструктор класса для автоматического управления файлом Windows (RAII)
		 *
		 */
		HandleFile::HandleFile() noexcept : _handle(INVALID_HANDLE_VALUE) {}
		/**
		 * @brief Конструктор класса для автоматического управления файлом Windows (RAII)
		 *
		 * @param handle объект дескриптора
		 *
		 */
		HandleFile::HandleFile(HANDLE handle) noexcept : _handle(handle) {}
		/**
		 * @brief Деструктор: закрываем дескриптор
		 *
		 */
		HandleFile::~HandleFile() noexcept {
			// Если дескриптор валиден
			if(valid())
				// Закрываем дескриптор
				::CloseHandle(_handle);
		}
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#else
		/**
		 * @brief Класс для автоматического управления каталогом POSIX (RAII)
		 *
		 */
		class HandleDir {
			private:
				/**
				 * @brief Место обхода каталога
				 *
				 */
				typedef struct Place {
					// Адрес вложенного каталога
					string address;
					// Объект дескриптора вложенного каталога
					dir::DIR * handle;
					/**
					 * @brief Конструктор структуры для автоматического управления каталогом Windows (RAII)
					 *
					 * @param handle  объект дескриптора вложенного каталога
					 * @param address адрес вложенного каталога
					 *
					 */
					explicit Place(dir::DIR * handle, string_view address) noexcept :
					 address{address}, handle(handle) {}
				} place_t;
			private:
				// Признак того, что незавершённую запись надлежит отдать повторно
				bool _repeat;
				// Признак незавершённого обхода
				bool _active;
			private:
				// Число долей незавершённой записи, отданных прежде
				size_t _delivered;
			private:
				// Вид незавершённой записи обхода
				uint8_t _pendingType;
			private:
				/**
				 * @brief Незавершённая запись обхода
				 *
				 * @note Отклик у видов `walkdir`, отдающих СОДЕРЖИМОЕ файла, вправе остановить
				 *       обход посреди файла. Запись эта тогда прочитана не до конца, а место её
				 *       в каталоге уже пройдено, - и без памяти о ней остаток файла был бы утерян
				 *       молча. Здесь и хранится адрес такой записи, вид её и число уже отданных
				 *       долей: продолжение отдаёт её повторно, а доли, отданные прежде, пропускает
				 *
				 */
				string _pending;
				// Адрес каталога, которому объект служит
				string _address;
			private:
				// Объект дескриптора
				dir::DIR * _handle;
			private:
				/**
				 * @brief Места обхода вложенных каталогов
				 *
				 * @note Корень обхода здесь НЕ лежит: он живёт в `_handle` и по исчерпании не
				 *       закрывается, а перематывается. Тем и окупается внешний объект каталога -
				 *       повторный обзор того же каталога идёт мимо повторного открытия
				 *
				 */
				vector <place_t> _places;
			public:
				/**
				 * @brief Функция забвения незавершённой записи обхода
				 *
				 */
				void done() noexcept;
				/**
				 * @brief Функция перемотки каталога к началу
				 *
				 */
				void rewind() noexcept;
				/**
				 * @brief Функция сброса состояния обхода
				 *
				 * @note Закрываются и вложенные каталоги, и сам корень: объект после сброса
				 *       чист и готов служить иному адресу
				 *
				 */
				void reset() noexcept;
			public:
				/**
				 * @brief Функция проверки пустоты стопки мест обхода
				 *
				 * @return признак того, что обход идёт по самому корню
				 *
				 */
				bool empty() const noexcept;
				/**
				 * @brief Функция проверки валидности
				 *
				 * @return валидность каталога
				 *
				 */
				bool valid() const noexcept;
				/**
				 * @brief Функция проверки необходимости повторной выдачи записи
				 *
				 * @return признак того, что незавершённую запись надлежит отдать повторно
				 *
				 */
				bool repeat() const noexcept;
			public:
				/**
				 * @brief Функция извлечения числа отданных прежде долей
				 *
				 * @return число долей незавершённой записи, отданных прежде
				 *
				 */
				size_t delivered() const noexcept;
				/**
				 * @brief Функция извлечения вида незавершённой записи обхода
				 *
				 * @return вид незавершённой записи
				 *
				 */
				uint8_t pendingType() const noexcept;
			public:
				/**
				 * @brief Функция установки объекта дескриптора
				 *
				 * @param handle объект дескриптора
				 *
				 */
				void set(dir::DIR * handle) noexcept;
			public:
				/**
				 * @brief Функция проверки незавершённости обхода
				 *
				 * @return признак того, что обход начат и до конца не доведён
				 *
				 */
				bool active() const noexcept;
				/**
				 * @brief Функция установки признака незавершённости обхода
				 *
				 * @param active признак незавершённости обхода
				 *
				 */
				void active(const bool active) noexcept;
			public:
				/**
				 * @brief Функция извлечения адреса каталога, которому объект служит
				 *
				 * @return адрес каталога
				 *
				 */
				const string & address() const noexcept;
				/**
				 * @brief Функция установки адреса каталога, которому объект служит
				 *
				 * @param address адрес каталога
				 *
				 */
				void address(string_view address) noexcept;
			public:
				/**
				 * @brief Функция извлечения дескриптора верхнего места обхода
				 *
				 * @return объект дескриптора вложенного каталога
				 *
				 */
				dir::DIR * top() const noexcept;
				/**
				 * @brief Функция извлечения адреса верхнего места обхода
				 *
				 * @return адрес вложенного каталога
				 *
				 */
				const string & topAddress() const noexcept;
			public:
				/**
				 * @brief Функция снятия верхнего места обхода
				 *
				 */
				void pop() noexcept;
				/**
				 * @brief Функция добавления места обхода
				 *
				 * @param handle  объект дескриптора вложенного каталога
				 * @param address адрес вложенного каталога
				 *
				 */
				void push(dir::DIR * handle, string_view address) noexcept;
			public:
				/**
				 * @brief Функция извлечения адреса незавершённой записи обхода
				 *
				 * @return адрес незавершённой записи
				 *
				 */
				const string & pending() const noexcept;
				/**
				 * @brief Функция запоминания незавершённой записи обхода
				 *
				 * @param address   адрес незавершённой записи
				 * @param type      вид незавершённой записи
				 * @param delivered число долей записи, отданных прежде
				 *
				 */
				void pending(string_view address, const uint8_t type, const size_t delivered) noexcept;
			public:
				/**
				 * @brief Оператор приведения к типу
				 *
				 * @return объект дескриптора
				 *
				 */
				operator dir::DIR * () const noexcept;
			public:
				/**
				 * @brief Конструктор класса Инкапсулируем статические типы данных в основное пространство имён
				 *
				 */
				explicit HandleDir() noexcept;
				/**
				 * @brief Конструктор класса Инкапсулируем статические типы данных в основное пространство имён
				 *
				 * @param dir объект каталога
				 *
				 */
				explicit HandleDir(dir::DIR * dir) noexcept;
				/**
				 * @brief Деструктор класса Инкапсулируем статические типы данных в основное пространство имён
				 *
				 */
				~HandleDir() noexcept;
		};
		/**
		 * @brief Функция забвения незавершённой записи обхода
		 *
		 */
		void HandleDir::done() noexcept {
			// Сбрасываем число отданных прежде долей
			this->_delivered = 0;
			// Сбрасываем вид незавершённой записи
			this->_pendingType = 0;
			// Снимаем признак повторной выдачи записи
			this->_repeat = false;
			// Выполняем очистку адреса незавершённой записи
			_pending.clear();
		}
		/**
		 * @brief Функция перемотки каталога к началу
		 *
		 */
		void HandleDir::rewind() noexcept {
			// Если каталог валиден
			if(valid())
				// Выполняем перемотку каталога к началу
				dir::rewinddir(_handle);
		}
		/**
		 * @brief Функция сброса состояния обхода
		 *
		 * @note Закрываются и вложенные каталоги, и сам корень:
		 *       объект после сброса чист и готов служить иному адресу
		 *
		 */
		void HandleDir::reset() noexcept {
			/**
			 * Выполняем закрытие всех вложенных каталогов
			 */
			for(auto & place : _places){
				// Если вложенный каталог валиден
				if(place.handle != nullptr)
					// Закрываем вложенный каталог
					dir::closedir(place.handle);
			}
			// Выполняем очистку стопки мест обхода
			_places.clear();
			// Если каталог валиден
			if(valid()){
				// Закрываем каталог
				dir::closedir(_handle);
				// Сбрасываем объект дескриптора
				this->_handle = nullptr;
			}
			// Сбрасываем признак незавершённости обхода
			this->_active = false;
			// Выполняем очистку адреса каталога
			_address.clear();
			// Выполняем забвение незавершённой записи обхода
			done();
		}
		/**
		 * @brief Функция проверки пустоты стопки мест обхода
		 *
		 * @return признак того, что обход идёт по самому корню
		 *
		 */
		bool HandleDir::empty() const noexcept {
			// Возвращаем признак пустоты стопки мест обхода
			return _places.empty();
		}
		/**
		 * @brief Функция проверки валидности
		 *
		 * @return валидность каталога
		 *
		 */
		bool HandleDir::valid() const noexcept {
			// Возвращаем результат проверки валидности каталога
			return (this->_handle != nullptr);
		}
		/**
		 * @brief Функция проверки необходимости повторной выдачи записи
		 *
		 * @return признак того, что незавершённую запись надлежит отдать повторно
		 *
		 */
		bool HandleDir::repeat() const noexcept {
			// Возвращаем признак повторной выдачи записи
			return _repeat;
		}
		/**
		 * @brief Функция извлечения числа отданных прежде долей
		 *
		 * @return число долей незавершённой записи, отданных прежде
		 *
		 */
		size_t HandleDir::delivered() const noexcept {
			// Возвращаем число отданных прежде долей
			return _delivered;
		}
		/**
		 * @brief Функция извлечения вида незавершённой записи обхода
		 *
		 * @return вид незавершённой записи
		 *
		 */
		uint8_t HandleDir::pendingType() const noexcept {
			// Возвращаем вид незавершённой записи
			return _pendingType;
		}
		/**
		 * @brief Функция установки объекта дескриптора
		 *
		 * @param handle объект дескриптора
		 *
		 */
		void HandleDir::set(dir::DIR * handle) noexcept {
			// Если установка ещё не выполнена
			if(!valid())
				// Выполняем установку
				this->_handle = handle;
		}
		/**
		 * @brief Функция проверки незавершённости обхода
		 *
		 * @return признак того, что обход начат и до конца не доведён
		 *
		 */
		bool HandleDir::active() const noexcept {
			// Возвращаем признак незавершённости обхода
			return _active;
		}
		/**
		 * @brief Функция установки признака незавершённости обхода
		 *
		 * @param active признак незавершённости обхода
		 *
		 */
		void HandleDir::active(const bool active) noexcept {
			// Выполняем установку признака незавершённости обхода
			this->_active = active;
		}
		/**
		 * @brief Функция извлечения адреса каталога, которому объект служит
		 *
		 * @return адрес каталога
		 *
		 */
		const string & HandleDir::address() const noexcept {
			// Возвращаем адрес каталога
			return _address;
		}
		/**
		 * @brief Функция установки адреса каталога, которому объект служит
		 *
		 * @param address адрес каталога
		 *
		 */
		void HandleDir::address(string_view address) noexcept {
			// Выполняем установку адреса каталога
			this->_address = address;
		}
		/**
		 * @brief Функция извлечения дескриптора верхнего места обхода
		 *
		 * @return объект дескриптора вложенного каталога
		 *
		 */
		dir::DIR * HandleDir::top() const noexcept {
			// Возвращаем дескриптор верхнего места обхода
			return (!_places.empty() ? _places.back().handle : nullptr);
		}
		/**
		 * @brief Функция извлечения адреса верхнего места обхода
		 *
		 * @return адрес вложенного каталога
		 *
		 */
		const string & HandleDir::topAddress() const noexcept {
			// Возвращаем адрес верхнего места обхода
			return (!_places.empty() ? _places.back().address : _address);
		}
		/**
		 * @brief Функция снятия верхнего места обхода
		 *
		 */
		void HandleDir::pop() noexcept {
			// Если стопка мест обхода не пуста
			if(!_places.empty()){
				// Если вложенный каталог валиден
				if(_places.back().handle != nullptr)
					// Закрываем вложенный каталог
					dir::closedir(_places.back().handle);
				// Выполняем снятие верхнего места обхода
				_places.pop_back();
			}
		}
		/**
		 * @brief Функция добавления места обхода
		 *
		 * @param handle  объект дескриптора вложенного каталога
		 * @param address адрес вложенного каталога
		 *
		 */
		void HandleDir::push(dir::DIR * handle, string_view address) noexcept {
			// Если вложенный каталог валиден
			if(handle != nullptr)
				// Выполняем добавление места обхода
				_places.emplace_back(handle, address);
		}
		/**
		 * @brief Функция извлечения адреса незавершённой записи обхода
		 *
		 * @return адрес незавершённой записи
		 *
		 */
		const string & HandleDir::pending() const noexcept {
			// Возвращаем адрес незавершённой записи
			return _pending;
		}
		/**
		 * @brief Функция запоминания незавершённой записи обхода
		 *
		 * @param address   адрес незавершённой записи
		 * @param type      вид незавершённой записи
		 * @param delivered число долей записи, отданных прежде
		 *
		 */
		void HandleDir::pending(string_view address, const uint8_t type, const size_t delivered) noexcept {
			// Отмечаем запись подлежащей повторной выдаче
			this->_repeat = true;
			// Запоминаем адрес незавершённой записи
			this->_pending = address;
			// Запоминаем вид незавершённой записи
			this->_pendingType = type;
			// Запоминаем число отданных прежде долей
			this->_delivered = delivered;
		}
		/**
		 * @brief Оператор приведения к типу
		 *
		 * @return объект дескриптора
		 *
		 */
		HandleDir::operator dir::DIR * () const noexcept {
			// Возвращаем объект дескриптора
			return _handle;
		}
		/**
		 * @brief Конструктор класса Инкапсулируем статические типы данных в основное пространство имён
		 *
		 */
		HandleDir::HandleDir() noexcept :
		 _repeat(false), _active(false),
		 _delivered(0), _pendingType(0),
		 _pending{""}, _address{""},
		 _handle(nullptr) {}
		/**
		 * @brief Конструктор класса Инкапсулируем статические типы данных в основное пространство имён
		 *
		 * @param handle объект дескриптора
		 *
		 */
		HandleDir::HandleDir(dir::DIR * handle) noexcept :
		 _repeat(false), _active(false),
		 _delivered(0), _pendingType(0),
		 _pending{""}, _address{""},
		 _handle(handle) {}
		/**
		 * @brief Деструктор класса Инкапсулируем статические типы данных в основное пространство имён
		 *
		 */
		HandleDir::~HandleDir() noexcept {
			// Выполняем сброс состояния обхода вместе с закрытием каталогов
			reset();
		}

		/**
		 * @brief Класс для автоматического управления файлом POSIX (RAII)
		 *
		 */
		class HandleFile {
			private:
				// Файловый дескриптор
				int32_t _fd;
			public:
				/**
				 * @brief Функция проверки валидности
				 *
				 * @return валидность файлового дескриптора
				 *
				 */
				bool valid() const noexcept;
			public:
				/**
				 * @brief Функция установки файлового дескриптора
				 *
				 * @param fd файловый дескриптор
				 *
				 */
				void set(const int32_t fd) noexcept;
			public:
				/**
				 * @brief Оператор приведения к типу
				 *
				 * @return файловый дескриптор
				 *
				 */
				operator int32_t () const noexcept;
			public:
				/**
				 * @brief Конструктор класса для автоматического управления файлом Windows (RAII)
				 *
				 */
				explicit HandleFile() noexcept;
				/**
				 * @brief Конструктор класса для автоматического управления файлом Windows (RAII)
				 *
				 * @param fd файловый дескриптор
				 *
				 */
				explicit HandleFile(const int32_t fd) noexcept;
				/**
				 * @brief Деструктор класса для автоматического управления файлом Windows (RAII)
				 *
				 */
				~HandleFile() noexcept;
		};
		/**
		 * @brief Функция проверки валидности
		 *
		 * @return валидность файлового дескриптора
		 *
		 */
		bool HandleFile::valid() const noexcept {
			// Возвращаем результат проверки валидности файлового дескриптора
			return (this->_fd > -1);
		}
		/**
		 * @brief Функция установки файлового дескриптора
		 *
		 * @param fd файловый дескриптор
		 *
		 */
		void HandleFile::set(const int32_t fd) noexcept {
			// Если установка ещё не выполнена
			if(!valid())
				// Выполняем установку
				this->_fd = fd;
		}
		/**
		 * @brief Оператор приведения к типу
		 *
		 * @return файловый дескриптор
		 *
		 */
		HandleFile::operator int32_t () const noexcept {
			// Возвращаем файловый дескриптор
			return _fd;
		}
		/**
		 * @brief Конструктор класса для автоматического управления файлом Windows (RAII)
		 *
		 */
		HandleFile::HandleFile() noexcept : _fd(-1) {}
		/**
		 * @brief Конструктор класса для автоматического управления файлом Windows (RAII)
		 *
		 * @param fd файловый дескриптор
		 *
		 */
		HandleFile::HandleFile(const int32_t fd) noexcept : _fd(fd) {}
		/**
		 * @brief Деструктор: закрываем файловый дескриптор
		 *
		 */
		HandleFile::~HandleFile() noexcept {
			// Если файловый дескриптор валиден
			if(valid())
				// Закрываем файловый дескриптор
				::close(_fd);
		}
	#endif

	/**
	 * @brief Оператор сноса объекта каталога
	 *
	 * @note Тело живёт здесь, а не в заголовке, намеренно: сноситель по умолчанию требует
	 *       полного вида в том месте, где объект гибнет, - то есть у потребителя. Здесь вид
	 *       полон, а наружу выходит лишь объявление, и системное API платформы остаётся скрыто
	 *
	 * @param handle объект каталога для сноса
	 *
	 */
	void HandleDirDeleter::operator () (HandleDir * handle) const noexcept {
		// Выполняем снос объекта каталога
		delete handle;
	}
	/**
	 * @brief Оператор сноса объекта файла
	 *
	 * @note Тело живёт здесь, а не в заголовке, намеренно: сноситель по умолчанию требует
	 *       полного вида в том месте, где объект гибнет, - то есть у потребителя. Здесь вид
	 *       полон, а наружу выходит лишь объявление, и системное API платформы остаётся скрыто
	 *
	 * @param handle объект файла для сноса
	 *
	 */
	void HandleFileDeleter::operator () (HandleFile * handle) const noexcept {
		// Выполняем снос объекта файла
		delete handle;
	}
};

/**
 * @brief Инкапсулируем статические типы данных в пространство имён
 *
 */
namespace {
	/**
	 * Используем пространство имён AWH
	 */
	using namespace awh;

	/**
	 * @brief Функция получения размера страницы памяти
	 *
	 * @details Заводится своя затем, что getpagesize принадлежит POSIX и у MS Windows
	 *          отсутствует. Там же величина эта берётся из сведений о системе полем
	 *          dwPageSize, а сами сведения запрашиваются единожды - меняться при работе
	 *          они не могут.
	 *
	 * @return размер страницы памяти в байтах
	 *
	 */
	static size_t __awh_pagesize__() noexcept {
		/**
		 * Для операционной системы MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			// Сведения о системе, запрашиваемые единожды
			static SYSTEM_INFO info = [](){
				// Создаём объект сведений о системе
				SYSTEM_INFO result;
				// Выполняем получение сведений о системе
				::GetSystemInfo(&result);
				// Возвращаем полученные сведения
				return result;
			}();
			// Возвращаем размер страницы памяти
			return static_cast <size_t> (info.dwPageSize);
		/**
		 * Для операционной системы не являющейся MS Windows
		 */
		#else
			// Возвращаем размер страницы памяти
			return static_cast <size_t> (::getpagesize());
		#endif
	}

	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		/**
		 * @brief Функция перевода адреса в форму без предела длины MAX_PATH
		 *
		 * @details Функции Windows отказывают на адресе длиннее MAX_PATH (260 знаков), пока
		 *          адрес не записан с приставкой «\\?\»: она снимает предел (около 32 767
		 *          знаков) и не требует ни записи LongPathsEnabled в реестре, ни манифеста
		 *          приложения. Приставка выключает разбор адреса системой, поэтому адрес
		 *          прежде приводится к полному виду GetFullPathNameW (у неё предела нет):
		 *          снимаются «.», «..» и прямые косые. Короткий адрес не трогается и ведёт
		 *          себя как прежде. Порог 248 знаков - столько допускает создание каталога
		 *          (MAX_PATH за вычетом имени 8.3).
		 *
		 * @param path адрес в кодировке wide
		 * @return адрес, пригодный для функций Windows при любой длине
		 *
		 */
		static wstring __awh_longpath__(const wstring & path) noexcept {
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				// Если адрес короткий либо уже записан с приставкой - оставляем как есть
				if((path.length() < 248) || (path.compare(0, 4, L"\\\\?\\") == 0) || (path.compare(0, 4, L"\\\\.\\") == 0))
					// Выводим адрес без изменений
					return path;
				// Запрашиваем размер буфера полного адреса
				const DWORD need = ::GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
				// Если размер не получен
				if(need == 0)
					// Выводим адрес без изменений
					return path;
				// Буфер полного адреса
				wstring full(static_cast <size_t> (need), L'\0');
				// Получаем полный адрес
				const DWORD size = ::GetFullPathNameW(path.c_str(), need, &full[0], nullptr);
				// Если полный адрес не получен
				if((size == 0) || (size >= need))
					// Выводим адрес без изменений
					return path;
				// Убираем завершающий ноль
				full.resize(static_cast <size_t> (size));
				// Если адрес сетевой (\\server\share)
				if(full.compare(0, 2, L"\\\\") == 0)
					// Выводим сетевой адрес с приставкой
					return (L"\\\\?\\UNC\\" + full.substr(2));
				// Выводим адрес с приставкой
				return (L"\\\\?\\" + full);
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception &) {
				// Выводим адрес без изменений
				return path;
			}
		}
		/**
		 * @brief Функция получения сведений о файле при любой длине адреса
		 *
		 * @details _wstat64 из msvcrt (MinGW) адрес с приставкой «\\?\» не принимает, поэтому
		 *          для такого адреса сведения берутся у GetFileAttributesExW. Заполняются тип,
		 *          права по признаку «только чтение», размер и времена - то, что читает этот модуль.
		 *
		 * @param path адрес в кодировке wide
		 * @param info сведения о файле
		 * @return 0 при успехе, -1 при ошибке (как у _wstat64)
		 *
		 */
		static int32_t __awh_stat__(const wstring & path, struct _stat64 & info) noexcept {
			// Получаем адрес без предела длины
			const wstring & address = __awh_longpath__(path);
			// Если сведения получены штатно
			if(::_wstat64(address.c_str(), &info) == 0)
				// Выводим успех
				return 0;
			// Если адрес без приставки - ошибка настоящая
			if(address.compare(0, 4, L"\\\\?\\") != 0)
				// Выводим ошибку
				return -1;
			// Сведения о файле
			WIN32_FILE_ATTRIBUTE_DATA data{};
			// Если сведения не получены
			if(!::GetFileAttributesExW(address.c_str(), GetFileExInfoStandard, &data))
				// Выводим ошибку
				return -1;
			// Функция перевода времени Windows во время UNIX
			auto seconds = [](const FILETIME & time) noexcept -> __time64_t {
				// Выводим число секунд от 1970 года
				return static_cast <__time64_t> (((static_cast <uint64_t> (time.dwHighDateTime) << 32) | time.dwLowDateTime) / 10000000ULL) - 11644473600LL;
			};
			// Сбрасываем сведения
			info = {};
			// Устанавливаем тип и права
			info.st_mode = static_cast <unsigned short> (((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? _S_IFDIR : _S_IFREG) | _S_IREAD | ((data.dwFileAttributes & FILE_ATTRIBUTE_READONLY) ? 0 : _S_IWRITE));
			// Устанавливаем число ссылок
			info.st_nlink = 1;
			// Устанавливаем размер
			info.st_size = static_cast <__int64> ((static_cast <uint64_t> (data.nFileSizeHigh) << 32) | data.nFileSizeLow);
			// Устанавливаем время последнего доступа
			info.st_atime = seconds(data.ftLastAccessTime);
			// Устанавливаем время последней записи
			info.st_mtime = seconds(data.ftLastWriteTime);
			// Устанавливаем время создания
			info.st_ctime = seconds(data.ftCreationTime);
			// Выводим успех
			return 0;
		}
	#endif
	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		/**
		 * @brief Шаблон класса для автоматического управления COM-интерфейсами (RAII)
		 *
		 * @tparam T тип интерфейса
		 *
		 */
		template <typename T>
		/**
		 * @brief Класс для автоматического управления COM-интерфейсами (RAII)
		 *
		 */
		class ComGuard {
			private:
				// Указатель на COM-интерфейс
				T * _ptr;
			public:
				/**
				 * @brief Функция получения указателя на интерфейс
				 *
				 * @return указатель на интерфейс
				 *
				 */
				T * get() const noexcept {
					// Возвращаем указатель на интерфейс
					return _ptr;
				}
			public:
				/**
				 * @brief Функция сброса указателя на интерфейс
				 *
				 * @param ptr новый указатель на интерфейс
				 *
				 */
				void reset(T * ptr = nullptr) noexcept {
					// Если указатель на интерфейс установлен
					if(this->_ptr != nullptr)
						// Выполняем освобождение интерфейса
						_ptr->Release();
					// Устанавливаем новый указатель на интерфейс
					this->_ptr = ptr;
				}
			public:
				/**
				 * @brief Опретор получение адреса указателя (для CoCreateInstance и т.п.)
				 *
				 * @return адрес указателя
				 *
				 */
				T ** operator & () noexcept {
					// Возвращаем адрес указателя
					return &_ptr;
				}
				/**
				 * @brief Оператор доступа к членам интерфейса
				 *
				 * @return указатель на интерфейс
				 *
				 */
				T * operator -> () const noexcept {
					// Возвращаем указатель на интерфейс
					return _ptr;
				}
			public:
				/**
				 * @brief Оператор приведения к типу bool
				 *
				 * @return валидность указателя
				 *
				 */
				explicit operator bool() const noexcept {
					// Возвращаем результат проверки валидности указателя
					return (this->_ptr != nullptr);
				}
			public:
				/**
				 * @brief Конструктор класса Шаблон класса для автоматического управления COM-интерфейсами (RAII)
				 *
				 */
				ComGuard() noexcept : _ptr(nullptr) {}
				/**
				 * @brief Конструктор класса Шаблон класса для автоматического управления COM-интерфейсами (RAII)
				 *
				 * @param ptr указатель на COM-интерфейс
				 *
				 */
				ComGuard(T * ptr) noexcept : _ptr(ptr) {}
				/**
				 * @brief Деструктор класса Шаблон класса для автоматического управления COM-интерфейсами (RAII)
				 *
				 */
				~ComGuard() noexcept {
					// Выполняем сброс указателя
					reset();
				}
		};
		/**
		 * @brief Псевдоним класса управления COM-интерфейсами
		 *
		 * @details Заводится псевдонимом шаблона, а не через typedef: объявить шаблон
		 *          через typedef язык не позволяет вовсе, и прежняя запись
		 *          "template <typename T> typedef class ComGuard { ... } com_guard_t;"
		 *          сборкой не разбиралась. Обнаружилось это первой сборкой под MinGW64 —
		 *          прежде блок этот компилятором не читался ни разу.
		 *
		 * @tparam T тип интерфейса
		 *
		 */
		template <typename T>
		/**
		 * @brief Создаём тип данных COM-интефрейса
		 *
		 */
		using com_guard_t = ComGuard <T>;
		/**
		 * @brief Класс инициализации библиотеки COM в пределах области видимости (RAII)
		 *
		 * @details Освобождение CoUninitialize обязано парой успешной CoInitialize и
		 *          только ей: вызов, ответивший отказом (в том числе RPC_E_CHANGED_MODE,
		 *          когда поток уже выставлен вызывающей стороной в иной режим), счётчика
		 *          инициализаций не поднимает, и прежнее безусловное освобождение снимало
		 *          чужую инициализацию потока.
		 *
		 * @warning Объект заводится ПРЕЖДЕ объектов com_guard_t: те уничтожаются раньше
		 *          и освобождают свои интерфейсы, пока библиотека ещё действует. Прежде
		 *          освобождение библиотеки звалось в той же области видимости до выхода
		 *          из неё, и Release интерфейсов исполнялся уже после CoUninitialize
		 *
		 */
		class ComScope {
			private:
				// Результат инициализации библиотеки COM
				const HRESULT _init;
			public:
				/**
				 * @brief Функция проверки успешности инициализации
				 *
				 * @return результат проверки
				 *
				 */
				bool valid() const noexcept {
					// Выводим результат проверки
					return SUCCEEDED(_init);
				}
			public:
				/**
				 * @brief Оператор копирования (запрещён)
				 *
				 */
				ComScope & operator = (const ComScope &) = delete;
			public:
				/**
				 * @brief Конструктор класса инициализации библиотеки COM в пределах области видимости (RAII)
				 *
				 */
				ComScope() noexcept : _init(::CoInitialize(nullptr)) {}
				/**
				 * @brief Конструктор копирования (запрещён)
				 *
				 */
				ComScope(const ComScope &) = delete;
				/**
				 * @brief Деструктор класса инициализации библиотеки COM в пределах области видимости (RAII)
				 *
				 */
				~ComScope() noexcept {
					// Если библиотека COM инициализирована этим объектом
					if(SUCCEEDED(_init))
						// Выполняем освобождение библиотеки COM
						::CoUninitialize();
				}
		};
	/**
	 * Помощник этот заведён для систем POSIX и только для них
	 *
	 * @warning Ограждения у определения НЕ БЫЛО, тогда как единственный его зов лежит
	 *          в ветви `#else` от `#if _WIN32 || _WIN64` (обращение `fullpath` класса).
	 *          Под MS Windows помощник оттого транслировался и не звался ни разу, а
	 *          собиратель показывал `unused function` на строке ОПРЕДЕЛЕНИЯ - то есть
	 *          на месте, где стало видно, а не на месте, где чего-то не хватает
	 *
	 * @note Мёртвым кодом он не является и переносу не подлежит: полный путь - предмет
	 *       модуля файловой системы, и здесь ему и место. Не хватало лишь ограждения,
	 *       отвечающего ограждению его зова
	 *
	 */
	#else
		/**
		 * @brief Функция получения полного пути файла или каталога
		 *
		 * @param input входная строка пути
		 * @return      полная строка пути
		 *
		 */
		static string fullpath(const string_view input) noexcept {
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				// Если входная строка пуста, возвращаем текущий рабочий каталог
				if(input.empty()){
					// Временный буфер для текущего рабочего каталога
					char cwd[PATH_MAX];
					// Получаем текущий рабочий каталог
					return (::getcwd(cwd, sizeof(cwd)) ? cwd : AWH_FS_SEPARATOR);
				}
				// 1. Обрабатываем вход: превращаем в абсолютный путь как строку
				string path = "";
				// Если путь уже абсолютный
				if(input.front() == AWH_FS_SEPARATOR[0])
					// Уже абсолютный
					path = input;
				// Если путь начинается с '~'
				else if(input.front() == '~') {
					// Выполняем поиск следующего слэша ~/ или ~
					const size_t pos = input.find(AWH_FS_SEPARATOR[0], 1);
					// Получаем домашний каталог пользователя
					const char * home = ::getenv("HOME");
					// Если переменная окружения не установлена
					if(home == nullptr){
						/**
						 * Для операционной системы MS Windows
						 *
						 * @note Учётных записей в смысле POSIX там нет, как нет и getpwuid
						 *       с getuid. Домашний каталог задаётся переменной окружения
						 *       USERPROFILE, а при её отсутствии складывается из HOMEDRIVE
						 *       и HOMEPATH - так поступают и сами средства MS Windows
						 *
						 */
						#if defined(_WIN32) || defined(_WIN64)
							// Буфер для сборки домашнего каталога из двух переменных окружения
							static string profile = "";
							// Получаем домашний каталог пользователя
							home = ::getenv("USERPROFILE");
							// Если переменная окружения не установлена
							if(home == nullptr){
								// Получаем букву диска домашнего каталога
								const char * drive = ::getenv("HOMEDRIVE");
								// Получаем путь домашнего каталога
								const char * tail = ::getenv("HOMEPATH");
								// Если обе переменные окружения установлены
								if((drive != nullptr) && (tail != nullptr)){
									// Выполняем сборку домашнего каталога
									profile.assign(drive).append(tail);
									// Устанавливаем домашний каталог пользователя
									home = profile.c_str();
								}
							}
						/**
						 * Для операционной системы не являющейся MS Windows
						 */
						#else
							// Получаем информацию о пользователе из системы
							struct passwd * pw = ::getpwuid(::getuid());
							// Если информация о пользователе получена
							if(pw != nullptr)
								// Устанавливаем домашний каталог пользователя
								home = pw->pw_dir;
						#endif
					}
					// Добавляем домашний каталог пользователя в путь
					path.append(home != nullptr ? home : AWH_FS_SEPARATOR);
					// Если найден слэш после тильды
					if(pos != string::npos)
						// Добавляем оставшуюся часть пути
						path.append(input.substr(pos));
				// Если путь относительный
				} else {
					// Временный буфер для текущего рабочего каталога
					char cwd[PATH_MAX];
					// Получаем текущий рабочий каталог
					if(!::getcwd(cwd, sizeof(cwd))){
						// Устанавливаем корневой каталог как текущий
						cwd[0] = '/';
						// Завершаем строку
						cwd[1] = '\0';
					}
					// Добавляем текущий рабочий каталог в путь
					path.append(cwd);
					// Добавляем слэш разделителя файловой системы
					path.append(AWH_FS_SEPARATOR);
					// Добавляем оставшуюся часть пути
					path.append(input);
				}
				// Компонент пути
				string part = "";
				// Составные части пути
				vector <string> parts;
				/**
				 * 2. Теперь у нас есть строка, начинающаяся с '/', — нормализуем её
				 */
				for(char letter : path){
					// Если встретили слэш разделителя файловой системы
					if(letter == AWH_FS_SEPARATOR[0]){
						// Если компонент не пустой
						if(!part.empty()){
							// Обрабатываем компонент пути
							if(part == ".."){
								// Если есть из чего удалять, удаляем последний компонент
								if(!parts.empty())
									// Удаляем последний компонент пути
									parts.pop_back();
							// Если компонент не текущий каталог
							} else if(part != ".")
								// Добавляем компонент в составные части пути
								parts.push_back(part);
							// Очищаем компонент пути
							part.clear();
						}
					// Иначе накапливаем символ в компонент пути
					} else part.append(1, letter);
				}
				// Последний компонент
				if(!part.empty()){
					// Обрабатываем компонент пути
					if(part == ".."){
						// Если есть из чего удалять, удаляем последний компонент
						if(!parts.empty())
							// Удаляем последний компонент пути
							parts.pop_back();
					// Если компонент не текущий каталог
					} else if(part != ".")
						// Добавляем компонент в составные части пути
						parts.push_back(part);
				}
				// 3. Собираем результат — строго один слэш в начале
				string result = AWH_FS_SEPARATOR;
				/**
				 * Проходим по всем частям пути
				 */
				for(size_t i = 0; i < parts.size(); ++i){
					// Если это не первая часть пути
					if(i > 0)
						// Добавляем слэш разделителя файловой системы
						result.append(AWH_FS_SEPARATOR);
					// Добавляем часть пути
					result.append(parts[i]);
				}
				// 4. Возвращаем результат
				return result;
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("%s", __PRETTY_FUNCTION__, {input}, log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("%s", log::flag_t::CRITICAL, error.what());
				#endif
			}
			// Возвращаем результат
			return AWH_FS_SEPARATOR;
		}
	#endif
};

/**
 * \~russian
 * @brief Конструктор структуры владельца файла или каталога
 *
 * \~english
 * @brief Constructor of the structure of the owner of a file or directory
 *
 * \~
 */
awh::fs::Owner::Owner() noexcept :
 uid(static_cast <uint32_t> (-1)),
 gid(static_cast <uint32_t> (-1)),
 user{""}, group{""} {}

/**
 * \~russian
 * @brief Конструктор структуры сведений о записи файловой системы: устройство, номер и число имён
 *
 * \~english
 * @brief Constructor of the structure of filesystem entry data: device, number and link count
 *
 * \~
 */
awh::fs::Inode::Inode() noexcept :
 dev(0), ino(0), nlink(0) {}

/**
 * @brief Функция получения сведений о записи файловой системы самого объекта (ссылка не разыменовывается)
 *
 * @param addr путь к файлу, каталогу либо ссылке
 * @return     сведения о записи (нули, если получить не удалось)
 *
 */
awh::fs::inode_t awh::fs::inode(string_view addr) noexcept {
	// Результат работы функции
	inode_t result;
	// Если путь передан
	if(!addr.empty()){
		/**
		 * Для операционной системы MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			// Открываем объект без прав доступа к данным (каталогу нужен флаг резервного копирования, ссылке - открытие её самой)
			HANDLE handle = ::CreateFileW(__awh_longpath__(fmk::convert(addr)).c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
			// Если объект открыт
			if(handle != INVALID_HANDLE_VALUE){
				// Сведения о файле
				BY_HANDLE_FILE_INFORMATION info{};
				// Если сведения получены
				if(::GetFileInformationByHandle(handle, &info)){
					// Устанавливаем серийный номер тома
					result.dev = static_cast <uint64_t> (info.dwVolumeSerialNumber);
					// Устанавливаем номер записи
					result.ino = ((static_cast <uint64_t> (info.nFileIndexHigh) << 32) | static_cast <uint64_t> (info.nFileIndexLow));
					// Устанавливаем количество имён
					result.nlink = static_cast <uint64_t> (info.nNumberOfLinks);
				}
				// Закрываем объект
				::CloseHandle(handle);
			}
		/**
		 * Для операционной системы не являющейся MS Windows
		 */
		#else
			// Создаём объект информационных данных
			struct stat info{};
			// Если сведения получены (ссылка не разыменовывается)
			if(::lstat(string(addr).c_str(), &info) == 0){
				// Устанавливаем идентификатор устройства
				result.dev = static_cast <uint64_t> (info.st_dev);
				// Устанавливаем номер записи
				result.ino = static_cast <uint64_t> (info.st_ino);
				// Устанавливаем количество имён
				result.nlink = static_cast <uint64_t> (info.st_nlink);
			}
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Функция создания символьной ссылки
 *
 * @param first  адрес на который нужно сделать ссылку
 * @param second адрес где должна быть создана ссылка
 * @return       результат работы функции
 *
 */
bool awh::fs::symlink(string_view first, string_view second) noexcept {
	// Результат работы функции
	bool result = false;
	// Если адреса переданы
	if(!first.empty() && !second.empty()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			/**
			 * Для операционной системы не являющейся MS Windows
			 */
			#if !defined(_WIN32) && !defined(_WIN64)
				/**
				 * Относительная цель сохраняется дословно: система раскрывает её от каталога, в котором
				 * лежит ссылка. Полный адрес привязал бы ссылку к месту её создания, и перенос дерева
				 * вместе со ссылкой оставил бы её указывающей на прежнее место
				 */
				const string & target = ((first.front() == AWH_FS_SEPARATOR[0]) ? fullpath(first, true) : string(first));
				// Выполняем создание символьной ссылки
				result = (::symlink(target.c_str(), fullpath(second, true).c_str()) == 0);
			/**
			 * Для операционной системы MS Windows
			 */
			#else
				// Получаем полный адрес пути
				const string & filename = fullpath(first, true);
				// Если файл передан
				if(!filename.empty()){
					// Выполняем инициализацию библиотеки COM (заводится прежде интерфейсов, освобождается после них)
					const ComScope com;
					// Создаём объект проверки наличия ярлыка
					com_guard_t <IShellLinkW> psl;
					// Выполняем инициализацию объекта для проверки ярлыков
					HRESULT hres = ::CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast <LPVOID *> (&psl));
					// Если инициализация выполнена
					if(SUCCEEDED(hres) && psl){
						// Позиция разделителя каталога
						size_t pos = 0;
						// Создаём объект проверки файла
						com_guard_t <IPersistFile> ppf;
						// Выполняем инициализацию объекта для проверки файла
						hres = psl->QueryInterface(IID_IPersistFile, reinterpret_cast <void **> (&ppf));
						// Если объект для проверки файла инициализирован
						if(SUCCEEDED(hres) && ppf){
							// Определяем флаг обратного смещения
							const uint8_t offset = (filename.back() == '\\' ? 2 : 1);
							// Выполняем поиск разделителя каталога
							if((pos = filename.rfind("\\", filename.length() - static_cast <size_t> (offset))) != string::npos){
								// Создаём адрес ярлыка
								string symlink = "";
								// Описание создаваемого ярлыка
								string description = "";
								// Получаем адрес каталога где хранится файл
								const string & working = filename.substr(0, pos + 1);
								// Извлекаем имя файла
								string name = filename.substr(pos + 1, filename.length() - (pos + static_cast <size_t> (offset)));
								// Ищем расширение файла
								if((pos = name.find('.')) != string::npos)
									// Устанавливаем имя файла
									description = name.substr(0, pos);
								// Устанавливаем только имя файла
								else description = ::move(name);
								// Выполняем установку адреса ярлыка как он есть
								psl->SetPath(fmk::convert(filename).c_str());
								// Если рабочий каталог найден
								if(!working.empty())
									// Выполняем установку рабочего каталога
									psl->SetWorkingDirectory(fmk::convert(working).c_str());
								// Если название файла получено
								if(!description.empty())
									// Выполняем установку описания ярлыка
									psl->SetDescription(fmk::convert(description).c_str());
								// Если расширение ярлыка уже установлено
								if((second.size() > 4) && fmk::compare(".lnk", second.substr(second.size() - 4)))
									// Выполняем установку адреса ярлыка как он есть
									symlink = fullpath(second, true);
								// Выполняем установку полного пути адреса файла
								else symlink = fmk::format("%s.lnk", fullpath(second, true).c_str());
								// Выполняем создание ярлыка в файловой системе
								hres = ppf->Save(fmk::convert(symlink).c_str(), TRUE);
								// Если ярлык создан
								if(SUCCEEDED(hres))
									// Устанавливаем результат
									result = true;
							}
						}
					}
				}
			#endif
		/**
		 * Если возникает ошибка
		 */
		} catch(const ios_base::failure & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {first, second}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {first, second}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Функция создания жёсткой ссылки с отчётом о результате
 *
 * @param first  существующий файл
 * @param second адрес создаваемой ссылки
 * @return       результат работы функции
 *
 */
bool awh::fs::hardlink(string_view first, string_view second) noexcept {
	// Результат работы функции
	bool result = false;
	// Если адреса переданы
	if(!first.empty() && !second.empty()){
		/**
		 * Для операционной системы MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			// Выполняем создание жёсткой ссылки
			result = (::CreateHardLinkW(__awh_longpath__(fmk::convert(second)).c_str(), __awh_longpath__(fmk::convert(first)).c_str(), nullptr) != 0);
		/**
		 * Для операционной системы не являющейся MS Windows
		 */
		#else
			// Выполняем создание жёсткой ссылки
			if(!(result = (::link(string(first).c_str(), string(second).c_str()) == 0)) && (errno != 0)){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("%s", __PRETTY_FUNCTION__, {first, second}, log::flag_t::WARNING, ::strerror(errno));
				#endif
			}
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Функция удаления адреса файловой системы
 *
 * @param addr    полный адрес для удаления
 * @param resolve флаг резолвинга символьных ссылок
 * @return        результат удаления
 *
 */
bool awh::fs::unlink(string_view addr, const bool resolve) noexcept {
	// Переменная результата
	bool result = false;
	// Если адрес передан
	if(!addr.empty()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Выполняем извлечение актуального значения адреса
			const string & address = fullpath(addr, resolve);
			// Если адрес получен правильный
			if(!address.empty()){
				/**
				 * Определяем тип пути
				 */
				switch(static_cast <uint8_t> (type(address))){
					// Если переданный путь является каталогом
					case static_cast <uint8_t> (type_t::DIR): {
						/**
						 * Для операционной системы MS Windows
						 */
						#if defined(_WIN32) || defined(_WIN64)
							// Открываем указанный каталог
							HandleDir dir(dir::_wopendir(__awh_longpath__(fmk::convert(address)).c_str()));
						/**
						 * Для операционной системы не являющейся MS Windows
						 */
						#else
							// Открываем указанный каталог
							HandleDir dir(dir::opendir(address.c_str()));
						#endif
						// Если каталог открыт
						if((result = dir.valid())){
							/**
							 * Для операционной системы MS Windows
							 */
							#if defined(_WIN32) || defined(_WIN64)
								// Структура проверка статистики
								struct _stat64 info{};
								// Создаем указатель на содержимое каталога
								dir::_wdirent * ptr = nullptr;
								/**
								 * Выполняем чтение содержимого каталога
								 */
								while((ptr = dir::_wreaddir(dir))){
							/**
							 * Для операционной системы не являющейся MS Windows
							 */
							#else
								// Структура проверка статистики
								struct stat info{};
								// Создаем указатель на содержимое каталога
								dir::dirent * ptr = nullptr;
								/**
								 * Выполняем чтение содержимого каталога
								 */
								while((ptr = dir::readdir(dir))){
							#endif
									/**
									 * Для операционной системы MS Windows
									 */
									#if defined(_WIN32) || defined(_WIN64)
										// Пропускаем названия текущие "." и внешние "..", так как идет рекурсия
										if(!::wcscmp(ptr->d_name, L".") || !::wcscmp(ptr->d_name, L".."))
											// Выполняем пропуск каталога
											continue;
										// Получаем полный путь дочернего элемента из разрешённого адреса каталога
										const string & child = fmk::format("%s%s%s", address.c_str(), AWH_FS_SEPARATOR, fmk::convert(ptr->d_name).c_str());
									/**
									 * Для операционной системы не являющейся MS Windows
									 */
									#else
										// Пропускаем названия текущие "." и внешние "..", так как идет рекурсия
										if(!::strcmp(ptr->d_name, ".") || !::strcmp(ptr->d_name, ".."))
											// Выполняем пропуск каталога
											continue;
										// Получаем полный путь дочернего элемента из разрешённого адреса каталога
										const string & child = fmk::format("%s%s%s", address.c_str(), AWH_FS_SEPARATOR, ptr->d_name);
									#endif
									/**
									 * Для операционной системы MS Windows
									 */
									#if defined(_WIN32) || defined(_WIN64)
										// Конвертируем адрес в формат wstring
										const wstring & path = fmk::convert(child);
										// Если статистика извлечена
										if(!__awh_stat__(path, info)){
											// Если дочерний элемент является директорией
											if(S_ISDIR(info.st_mode))
												// Выполняем удаление подкаталогов
												result = unlink(child, resolve);
											// Если дочерний элемент является файлом то удаляем его
											else result = (::_wunlink(__awh_longpath__(path).c_str()) == 0);
										// Если путь является символьной ссылкой
										} else if(type(child) == type_t::LINK)
											// Выполняем удаление символьной ссылки
											result = (::_wunlink(__awh_longpath__(path).c_str()) == 0);
									/**
									 * Для операционной системы не являющейся MS Windows
									 */
									#else
										// Если статистика извлечена
										if(!::stat(child.c_str(), &info)){
											// Если дочерний элемент является директорией
											if(S_ISDIR(info.st_mode))
												// Выполняем удаление подкаталогов
												result = unlink(child, resolve);
											// Если дочерний элемент является файлом то удаляем его
											else result = (::unlink(child.c_str()) == 0);
										// Если путь является символьной ссылкой
										} else if(type(child) == type_t::LINK)
											// Выполняем удаление символьной ссылки
											result = (::unlink(child.c_str()) == 0);
									#endif
									// Если удаление не выполнено
									if(!result)
										// Прекращаем выполнение удаления
										break;
							}
						}
						// Удаляем последний каталог
						if(result){
							/**
							 * Для операционной системы MS Windows
							 */
							#if defined(_WIN32) || defined(_WIN64)
								// Получаем количество дочерних элементов
								result = (::_wrmdir(__awh_longpath__(fmk::convert(address)).c_str()) == 0);
							/**
							 * Для операционной системы не являющейся MS Windows
							 */
							#else
								// Получаем количество дочерних элементов
								result = (::rmdir(address.c_str()) == 0);
							#endif
						}
					} break;
					// Если переданный путь является файлом
					case static_cast <uint8_t> (type_t::FILE):
					// Если переданный путь является ссылкой
					case static_cast <uint8_t> (type_t::LINK): {
						/**
						 * Для операционной системы MS Windows
						 */
						#if defined(_WIN32) || defined(_WIN64)
							// Выполняем удаление переданного пути
							result = (::_wunlink(__awh_longpath__(fmk::convert(address)).c_str()) == 0);
						/**
						 * Для операционной системы не являющейся MS Windows
						 */
						#else
							// Выполняем удаление переданного пути
							result = (::unlink(address.c_str()) == 0);
						#endif
					} break;
				}
				// Если путь является символьной ссылкой
				if(resolve && (type(addr) == type_t::LINK)){
					/**
					 * Для операционной системы MS Windows
					 */
					#if defined(_WIN32) || defined(_WIN64)
						// Выполняем извлечение актуального значения адреса
						const string & address = fullpath(addr);
						// Если адрес получен правильный
						if(!address.empty())
							// Выполняем удаление переданного пути
							result = (::_wunlink(__awh_longpath__(fmk::convert(address)).c_str()) == 0);
					/**
					 * Для операционной системы не являющейся MS Windows
					 */
					#else
						// Выполняем удаление переданного пути
						result = (::unlink(string(addr).c_str()) == 0);
					#endif
				}
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const ios_base::failure & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {addr, resolve}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {addr, resolve}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Функция, определяющая тип файловой системы по адресу
 *
 * @param addr        адрес директории или файла
 * @param detectLinks флаг детектирования символьных ссылок (на горячих путях можно отключить)
 * @return            тип файловой системы
 *
 */
awh::fs::type_t awh::fs::type(string_view addr, const bool detectLinks) noexcept {
	// Переменная результата
	type_t result = type_t::NONE;
	// Если адрес директории или файла передан
	if(!addr.empty()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			/**
			 * Для операционной системы MS Windows
			 */
			#if defined(_WIN32) || defined(_WIN64)
				// Структура проверка статистики
				struct _stat64 info{};
				// Выполняем извлечение актуального значения адреса
				const wstring & address = fmk::convert(fullpath(addr));
				// Выполняем извлечение данных статистики
				const int32_t status = (!address.empty() ? __awh_stat__(address, info) : -1);
			/**
			 * Для операционной системы не являющейся MS Windows
			 */
			#else
				// Структура проверка статистики
				struct stat info{};
				// Адрес с завершающим нулём: представление строки его не гарантирует
				const string address(addr);
				// Выполняем извлечение данных статистики
				const int32_t status = ::stat(address.c_str(), &info);
			#endif
			// Если тип определён
			if(status == 0){
				// Если это каталог
				if(S_ISDIR(info.st_mode))
					// Получаем тип файловой системы
					result = type_t::DIR;
				// Если это устройство
				else if(S_ISCHR(info.st_mode))
					// Получаем тип файловой системы
					result = type_t::CHR;
				// Если это блок устройства
				else if(S_ISBLK(info.st_mode))
					// Получаем тип файловой системы
					result = type_t::BLK;
				// Если это файл
				else if(S_ISREG(info.st_mode))
					// Получаем тип файловой системы
					result = type_t::FILE;
				// Если это устройство ввода-вывода
				else if(S_ISFIFO(info.st_mode))
					// Получаем тип файловой системы
					result = type_t::FIFO;
				/**
				 * Для операционной системы не являющейся MS Windows
				 */
				#if !defined(_WIN32) && !defined(_WIN64)
					// Если это сокет
					else if(S_ISSOCK(info.st_mode))
						// Получаем тип файловой системы
						result = type_t::SOCK;
				/**
				 * Для операционной системы MS Windows
				 */
				#else
					// Создаём объект работы с файлом
					/**
					 * @note Дозволяется и запись, и удаление, а не одно лишь чтение: файл вправе
					 *       держать открытым кто-то ещё - движок наблюдения за файловой системой
					 *       держит его именно так, - и обращение с одним лишь дозволением чтения
					 *       отвечало бы отказом ERROR_SHARING_VIOLATION. Отказ этот молчаливый:
					 *       дозапись уходила бы мимо файла, а размер выдавался бы нулевым
					 *
					 */
					HANDLE file = ::CreateFileW(__awh_longpath__(address).c_str(), GENERIC_READ, (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE), nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
					// Если файл открыт нормально
					if(file != INVALID_HANDLE_VALUE){
						// Если файл является сокетом
						if(::GetFileType(file) == FILE_TYPE_PIPE)
							// Получаем тип файловой системы
							result = type_t::SOCK;
						// Выполняем закрытие файла
						::CloseHandle(file);
					}
				#endif
				/**
				 * Если операционной системой является macOS
				 */
				#if defined(__APPLE__) || defined(__MACH__)
					/**
					 * Если целевая платформа является macOS
					 */
					#if defined(__AWH_USE_MACOS_ALIAS_RESOLUTION__)
						// Alias-файлы всегда являются обычными файлами — проверяем только их и только если детект включён
						if(detectLinks && (result == type_t::FILE)){
							/**
							 * Выполняем проверку является ли файл alias-файлом
							 */
							@autoreleasepool {
								// Преобразуем путь в NSString
								NSString * path = [NSString stringWithUTF8String:address.c_str()];
								// Если путь не существует
								if(!path || ![[NSFileManager defaultManager] fileExistsAtPath:path])
									// Возвращаем значение по умолчанию
									return result;
								// Создаём объект URL из пути
								NSURL * url = [NSURL fileURLWithPath:path];
								// Если объект URL не создан
								if(!url)
									// Возвращаем значение по умолчанию
									return result;
								// Объект для хранения информации о ресурсе
								NSNumber * isAliasNumber = nil;
								// Ошибки получения ресурса
								NSError * error = nil;
								// Проверяем, является ли файл alias-файлом
								BOOL success = [url getResourceValue:&isAliasNumber forKey:NSURLIsAliasFileKey error:&error];
								// Если файл является alias-файлом
								if(success && isAliasNumber && [isAliasNumber boolValue])
									// Получаем тип файловой системы
									result = type_t::LINK;
							}
						}
					#endif
				#endif
			}
			// Если детектирование ссылок включено и адрес ещё не детектирован как ссылка
			if(detectLinks && (result != type_t::LINK)){
				/**
				 * Для операционной системы не являющейся MS Windows
				 */
				#if !defined(_WIN32) && !defined(_WIN64)
					// Если тип определён
					if(::lstat(address.c_str(), &info) == 0){
						// Если это символьная ссылка
						if(S_ISLNK(info.st_mode))
							// Получаем тип файловой системы
							result = type_t::LINK;
					}
				/**
				 * Для операционной системы MS Windows
				 */
				#else
					// Ярлыки Windows всегда имеют расширение .lnk — иначе дорогой COM-вызов не требуется
					if((address.size() > 4) && (::_wcsicmp(address.c_str() + (address.size() - 4), L".lnk") == 0)){
						// Выполняем инициализацию библиотеки COM (заводится прежде интерфейсов, освобождается после них)
						const ComScope com;
						// Создаём объект проверки наличия ярлыка
						com_guard_t <IShellLinkW> psl;
						// Выполняем инициализацию объекта для проверки ярлыков
						HRESULT hres = ::CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast <LPVOID *> (&psl));
						// Если инициализация выполнена
						if(SUCCEEDED(hres) && psl){
							// Создаём объект проверки файла
							com_guard_t <IPersistFile> ppf;
							// Выполняем инициализацию объекта для проверки файла
							hres = psl->QueryInterface(IID_IPersistFile, reinterpret_cast <void **> (&ppf));
							// Если объект для проверки файла инициализирован
							if(SUCCEEDED(hres) && ppf){
								// Выполняем загрузку переданного адреса
								hres = ppf->Load(address.c_str(), STGM_READ);
								// Если переданный адрес является ярлыком
								if(SUCCEEDED(hres))
									// Получаем тип файловой системы
									result = type_t::LINK;
							}
						}
					}
				#endif
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const ios_base::failure & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {addr, detectLinks}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {addr, detectLinks}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Функция извлечения реального адреса
 *
 * @param addr    адрес который нужно определить
 * @param resolve флаг резолвинга символьных ссылок
 * @return        полный путь
 *
 */
string awh::fs::fullpath(string_view addr, const bool resolve) noexcept {
	// Переменная результата
	string result = "";
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * Для операционной системы MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			// Исходный адрес
			const wstring source = fmk::convert(addr);
			/**
			 * Выполняем извлечение адресов из переменных окружений
			 *
			 * @note Размер буфера берётся из первого вызова: в буфер постоянного размера (_MAX_PATH)
			 *       длинный адрес не помещался, вызов отказывал, и адрес сводился к пустому, а пустой
			 *       адрес _wfullpath превращал в текущий каталог - работа уходила по чужому адресу
			 *
			 */
			const DWORD need = ::ExpandEnvironmentStringsW(source.c_str(), nullptr, 0);
			// Адрес с раскрытыми переменными окружения
			wstring expanded = source;
			// Если размер буфера получен
			if(need > 0){
				// Буфер раскрытого адреса
				wstring buffer(static_cast <size_t> (need), L'\0');
				// Выполняем раскрытие переменных окружения
				const DWORD size = ::ExpandEnvironmentStringsW(source.c_str(), buffer.data(), need);
				// Если адрес раскрыт полностью
				if((size > 0) && (size <= need)){
					// Удаляем завершающий ноль
					buffer.resize(static_cast <size_t> (size - 1));
					// Устанавливаем раскрытый адрес
					expanded = ::move(buffer);
				}
			}
			// Устанавливаем результат
			result = fmk::convert(expanded);
			// Получаем полный адрес (буфер нужной длины выделяется самой функцией)
			wchar_t * full = (!expanded.empty() ? ::_wfullpath(nullptr, expanded.c_str(), 0) : nullptr);
			// Если адрес существует
			if(full != nullptr){
				// Получаем полный адрес пути
				result = fmk::convert(wstring(full));
				// Освобождаем буфер полного адреса
				::free(full);
				/**
				 * Ярлыком разбирается лишь файл с расширением .lnk, как то делает и метод type
				 *
				 * @warning Прежде ярлыком пробовался ЛЮБОЙ адрес, а IPersistFile::Load принимает
				 *          файл нулевой длины за пустой ярлык: адрес пустого файла сводился к пустой
				 *          строке, и запись, чтение и усечение существующего пустого файла отказывали
				 *
				 */
				if(resolve && (result.size() > 4) && fmk::compare(".lnk", string_view(result).substr(result.size() - 4))){
					// Выполняем инициализацию библиотеки COM (заводится прежде интерфейсов, освобождается после них)
					const ComScope com;
					// Создаём объект проверки наличия ярлыка
					com_guard_t <IShellLinkW> psl;
					// Выполняем инициализацию объекта для проверки ярлыков
					HRESULT hres = ::CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast <LPVOID *> (&psl));
					// Если инициализация выполнена
					if(SUCCEEDED(hres)){
						// Создаём объект проверки файла
						com_guard_t <IPersistFile> ppf;
						// Выполняем инициализацию объекта для проверки файла
						hres = psl->QueryInterface(IID_IPersistFile, reinterpret_cast <void **> (&ppf));
						// Если объект для проверки файла инициализирован
						if(SUCCEEDED(hres)){
							// Выполняем загрузку переданного адреса
							hres = ppf->Load(fmk::convert(result).c_str(), STGM_READ);
							// Если переданный адрес является ярлыком
							if(SUCCEEDED(hres)){
								// Выполняем резолвинг ярлыка
								hres = psl->Resolve(nullptr, 0);
								// Если резолвинг ярлыка удачно выполнен
								if(SUCCEEDED(hres)){
									// Создаём буфер символов для получения каталога ярлыка
									WCHAR szGotPath[MAX_PATH] = {0};
									// Выполняем получение каталога где находится ярлыка
									hres = psl->GetPath(szGotPath, _countof(szGotPath), nullptr, SLGP_RAWPATH);
									// Если каталог где находится ярлык получен
									if(SUCCEEDED(hres)){
										// Создаём буфер для извлечения полного адреса ярлыка
										WCHAR achPath[MAX_PATH] = {0};
										// Выполняем извлечение полного адреса ярлыка
										hres = ::StringCbCopyW(achPath, sizeof(achPath), szGotPath);
										// Если полный адрес ярлыка извлечён
										if(SUCCEEDED(hres)){
											// Определяем размер полученных данных
											const int32_t size = ::WideCharToMultiByte(CP_UTF8, 0, achPath, -1, 0, 0, 0, 0);
											/**
											 * Размер при длине -1 включает завершающий ноль: прежде он оставался
											 * внутри строки, и сравнение, склейка и поиск по адресу расходились
											 */
											// Если адрес ярлыка не пустой
											if(size > 1){
												// Буфер адреса, на который указывает ярлык
												string target(static_cast <size_t> (size), '\0');
												// Выполняем извлечение полного адреса ярлыка
												::WideCharToMultiByte(CP_UTF8, 0, achPath, -1, target.data(), size, 0, 0);
												// Удаляем завершающий ноль
												target.resize(static_cast <size_t> (size - 1));
												// Устанавливаем адрес, на который указывает ярлык
												result = ::move(target);
											}
										}
									}
								}
							}
						}
					}
				}
			/**
			 * Если полный адрес получить не удалось. Оснастка отказывает на адресе длиннее своего
			 * предела (замер на Windows: 12 000 знаков проходит, 40 000 даёт nullptr с errno==2),
			 * и тогда остаётся адрес вызывающего - в его же разделителях и без единой строки в
			 * журнале. На этом рубеже отказ перестает молчать, а разделители становятся родными:
			 * обещание полного адреса в родной записи держится и при отказе. Не путать с POSIX:
			 * там realpath отказывает и на несуществующем адресе, что норма, поэтому журнал
			 * ведётся только здесь, где отказ случаен.
			 */
			} else {
				// Если адрес непустой: пустой довод отказом не считается, для него результат и так остаётся текущим каталогом
				if(!result.empty()){
					// Хвост адреса для журнала: печатать отказавший адрес целиком значит залить журнал
					const string tail = result.substr(result.size() > 64 ? (result.size() - 64) : 0);
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Failed to get the canonical path of the address with %llu symbols, the tail is \"%s\"", __PRETTY_FUNCTION__, {addr, resolve}, log::flag_t::WARNING, static_cast <uint64_t> (result.size()), tail.c_str());
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Failed to get the canonical path of the address with %llu symbols, the tail is \"%s\"", log::flag_t::WARNING, static_cast <uint64_t> (result.size()), tail.c_str());
					#endif
					/**
					 * Переходим по символам адреса, заменяя чужой разделитель на родной
					 */
					for(size_t i = 0; i < result.length(); ++i){
						// Если встретился слэш
						if(result[i] == '/')
							// Устанавливаем родной разделитель
							result[i] = AWH_FS_SEPARATOR[0];
					}
				}
			}
			// Выполняем перекодирование адреса
			return result;
		/**
		 * Для операционной системы не являющейся MS Windows
		 */
		#else
			// Если нужно выполнять резолвинг символьных ссылок
			if(resolve && !addr.empty()){
				// Устанавливаем переданный путь адреса
				result.assign(addr);
				// Создаём буфер данных для получения адреса
				char buffer[PATH_MAX];
				// Если адрес существует
				if(::realpath(result.c_str(), buffer) != nullptr){
					// Получаем полный адрес пути
					result = buffer;
					/**
					 * Если целевая платформа является macOS
					 */
					#if defined(__AWH_USE_MACOS_ALIAS_RESOLUTION__)
						/**
						 * Выполняем проверку является ли файл alias-файлом
						 */
						@autoreleasepool {
							// Преобразуем путь в NSString
							NSString * nsPath = [NSString stringWithUTF8String:buffer];
							// Если путь не существует
							if(!nsPath || ![[NSFileManager defaultManager] fileExistsAtPath:nsPath])
								// Файл не существует — не трогаем
								return result;
							// Создаём объект URL из пути
							NSURL * url = [NSURL fileURLWithPath:nsPath];
							// Если объект URL не создан
							if(!url)
								// Возвращаем результат как он есть
								return result;
							// Переменная для хранения ошибок
							NSError * error = nil;
							// Объект для хранения информации о ресурсе
							NSNumber * isAliasNumber = nil;
							// Проверяем, является ли файл alias-файлом
							BOOL success = [url getResourceValue:&isAliasNumber forKey:NSURLIsAliasFileKey error:&error];
							// Если возникла ошибка при проверке
							if(error)
								// Ошибка — возвращаем как есть
								return result;
							// Если файл является alias-файлом
							if(success && isAliasNumber && [isAliasNumber boolValue]){
								// Получаем bookmark-данные из alias-файла
								NSData * bookmarkData = [NSURL bookmarkDataWithContentsOfURL:url error:&error];
								// Если bookmark-данные получены
								if(bookmarkData){
									// Выполняем резолвинг alias-файла
									NSURL * resolvedURL = [NSURL URLByResolvingBookmarkData:bookmarkData options:0 relativeToURL:nil bookmarkDataIsStale:nil error:&error];
									// Если резолвинг выполнен
									if(resolvedURL){
										// Флаг определения каталога
										BOOL isDir = NO;
										// Проверяем является ли разрешённый путь каталогом
										[[NSFileManager defaultManager] fileExistsAtPath:[resolvedURL path] isDirectory:&isDir];
										// Получаем результат резолвинга
										result = [[resolvedURL path] UTF8String];
										// Если это каталог — добавляем завершающий слеш
										if(isDir && !result.empty() && (result.back() != '/'))
											// Добавляем завершающий слеш
											result.append(1, '/');
										// Возвращаем результат
										return result;
									}
								}
							}
						}
					#endif
					// Возвращаем результат
					return result;
				// Если ссылка ведёт к ещё не созданной цели
				} else if((errno == ENOENT) && (type(result) == type_t::LINK)) {
					// Цель до повторного использования буфера ссылки
					string target = "";
					// Длина адреса цели ссылки
					ssize_t length = -1;
					/**
					 * Разрешаем цепочку ссылок с ограничением числа переходов
					 *
					 * @note Относительная цель отсчитывается от каталога ссылки, а не от
					 *       рабочего каталога процесса. Иначе запись подменяет посторонний файл.
					 *
					 */
					for(uint32_t attempt = 0; attempt < 40; attempt++){
						// Получаем цель ссылки без молчаливого усечения адреса
						length = ::readlink(result.c_str(), buffer, sizeof(buffer));
						// Если адрес не получен целиком
						if((length <= 0) || (static_cast <size_t> (length) >= sizeof(buffer)))
							// Оставляем исходный адрес для обработки ошибки вызывающей стороной
							break;
						// Сохраняем цель до повторного использования буфера
						target.assign(buffer, static_cast <size_t> (length));
						// Если цель задана абсолютным адресом
						if(target.front() == '/')
							// Переходим непосредственно к цели
							result = target;
						// Если цель задана относительным адресом
						else {
							// Выделяем каталог ссылки, сохраняя корневой разделитель
							const size_t offset = result.rfind('/');
							// Если каталог ссылки не найден, то используем текущий каталог процесса
							const string directory = (offset != string::npos ? result.substr(0, offset + 1) : ".");
							// Разрешаем каталог до присоединения относительной цели
							if(::realpath(directory.c_str(), buffer) == nullptr)
								// Не подменяем недоступный каталог рабочим каталогом процесса
								break;
							// Сохраняем компоненты цели: ссылки перед '..' должен разрешать системный вызов
							result.assign(buffer).append("/").append(target);
						}
						// Если очередная цель уже существует
						if(::realpath(result.c_str(), buffer) != nullptr)
							// Возвращаем её полный адрес
							return buffer;
						// Если причина отказа отличается от отсутствия цели
						if(errno != ENOENT)
							// Не продолжаем разрешение циклических и недоступных путей
							break;
						// Если цепочка завершилась отсутствующим файлом
						if(type(result) != type_t::LINK){
							// Получаем смещение позиции последнего разделителя в адресе
							const size_t offset = result.rfind('/');
							// Получаем имя цели, которая ещё не создана
							const string filename = result.substr(offset + 1);
							// Получаем каталог, в котором должна находиться цель
							const string directory = result.substr(0, offset + 1);
							// Разрешаем ссылки и '..' в каталоге до дальнейших операций с адресом
							if(::realpath(directory.c_str(), buffer) != nullptr)
								// Возвращаем канонический каталог с именем ещё не созданной цели
								return string(buffer).append(buffer[1] != '\0' ? "/" : "").append(filename);
							// Недоступный каталог остаётся в адресе для отказа при создании файла
							return result;
						}
					}
				}
			}
			// Формируем полный путь как он есть
			return ::fullpath(addr);
		#endif
	/**
	 * Если возникает ошибка
	 */
	} catch(const ios_base::failure & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {addr, resolve}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {addr, resolve}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Функция установки защиты файла «только владелец»
 *
 * @details В POSIX-системах права ставятся 0600 обращением к сеттеру chmod, в MS Windows файл получает
 *          защищённый список доступа «только владелец и SYSTEM» без наследования прав родителя.
 *
 * @param addr    путь к файлу, каталогу либо ссылке
 * @param resolve ложь - защита ставится самому объекту (у символьной ссылки - ссылке, цель не
 *                трогается), истина - цели ссылки
 * @return        результат работы функции
 *
 */
bool awh::fs::protect(string_view addr, const bool resolve) noexcept {
	// Результат работы функции
	bool result = false;
	// Если путь к файлу или каталогу передан
	if(!addr.empty() && (type(addr) != type_t::NONE)){
		/**
		 * Для операционной системы MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			/**
			 * Извлекаем актуальное значение адреса: с флагом разрешения это адрес цели ссылки,
			 * без флага - адрес самой ссылки
			 */
			const string address = fullpath(addr, resolve);
			// Если адрес получен правильный
			if(!address.empty()){
				// Дескриптор списка безопасности
				PSECURITY_DESCRIPTOR sd = nullptr;
				/**
				 * Собираем защищённый список доступа по строке SDDL: полный доступ владельцу (OW) и
				 * SYSTEM (SY), наследование прав родителя снято признаком P - чужой каталог не должен
				 * выдавать доступ к секрету через свои списки
				 */
				const BOOL built = ::ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;FA;;;SY)(A;;FA;;;OW)", SDDL_REVISION_1, &sd, nullptr);
				// Если список собран, ставим его на файл
				if(built){
					// Устанавливаем список доступа
					result = (::SetFileSecurityW(__awh_longpath__(fmk::convert(address)).c_str(), DACL_SECURITY_INFORMATION, sd) != FALSE);
					// Освобождаем собранный список
					::LocalFree(sd);
				}
			}
		/**
		 * Для операционной системы не являющейся MS Windows
		 */
		#else
			/**
			 * Защита «только владелец» в POSIX - это права 0600: чтение и запись одному владельцу.
			 * Ставит их сеттер chmod, он же держит работу со ссылкой, терпимость к файловым системам
			 * без lchmod и запись отказа в лог
			 */
			result = chmod(addr, (S_IRUSR | S_IWUSR), resolve);
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Функция получения прав доступа к файлу или каталогу
 *
 * @param addr    путь к файлу или каталогу
 * @param resolve ложь - права снимаются с самого объекта (у символьной ссылки с неё, а не с
 *                её цели), истина - с цели ссылки
 * @return        запрашиваемые метаданные
 *
 */
uint32_t awh::fs::chmod(string_view addr, const bool resolve) noexcept {
	// Переменная результата
	uint32_t result = 0;
	// Если путь к файлу или каталогу передан
	if(!addr.empty() && (type(addr) != type_t::NONE)){
		/**
		 * Для операционной системы MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			/**
			 * Выполняем извлечение актуального значения адреса: с флагом разрешения доходит до
			 * цели ссылки, без флага остаётся адресом самой ссылки
			 */
			const string & address = fullpath(addr, resolve);
			// Если адрес получен правильный
			if(!address.empty())
				// Извлекаем все атрибуты файла
				return static_cast <uint32_t> (::GetFileAttributesW(__awh_longpath__(fmk::convert(address)).c_str()));
		/**
		 * Для операционной системы не являющейся MS Windows
		 */
		#else
			// Создаём объект информационных данных файла или каталога
			struct stat info{};
			/**
			 * Выполняем чтение информационных данных: без флага разрешения прав смотрим у самой
			 * ссылки, иначе висячая ссылка (цели нет) давала бы отказ, а права цели легли бы вместо
			 * прав ссылки; с флагом нужны права того, на что ссылка указывает
			 */
			if(!(result = ((resolve ? ::stat(string(addr).c_str(), &info) : ::lstat(string(addr).c_str(), &info)) == 0)) && (errno != 0)){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("%s", __PRETTY_FUNCTION__, {addr, resolve}, log::flag_t::CRITICAL, ::strerror(errno));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем в лог сообщение с адресом: голый текст ошибки системы не говорит, на какой ноде она случилась
					log::print("Failed to get the access rights of \"%s\": %s", log::flag_t::CRITICAL, string(addr).c_str(), ::strerror(errno));
				#endif
			// Если информационные данные считаны удачно
			} else result = static_cast <uint32_t> (info.st_mode & (S_IRWXU | S_IRWXG | S_IRWXO));
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Функция изменения прав доступа к файлу или каталогу
 *
 * @param addr    путь к файлу или каталогу
 * @param mode    метаданные для установки
 * @param resolve ложь - права ставятся самому объекту (у ссылки - её собственные, цель не
 *                трогается), истина - цели ссылки
 * @return        результат работы функции
 *
 */
bool awh::fs::chmod(string_view addr, const uint32_t mode, const bool resolve) noexcept {
	// Переменная результата
	bool result = false;
	// Если путь к файлу или каталогу передан
	if(!addr.empty() && (type(addr) != type_t::NONE)){
		/**
		 * Для операционной системы MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			/**
			 * Выполняем извлечение актуального значения адреса: с флагом разрешения это адрес
			 * цели ссылки, без флага - адрес самой ссылки
			 */
			const string & address = fullpath(addr, resolve);
			// Если адрес получен правильный
			if(!address.empty())
				// Выполняем установку атрибутов файла
				return ::SetFileAttributesW(__awh_longpath__(fmk::convert(address)).c_str(), static_cast <DWORD> (mode));
		/**
		 * Для операционной системы не являющейся MS Windows
		 */
		#else
			/**
			 * Установка прав без флага разрешения относится к самому объекту: у символьной ссылки - к
			 * ссылке, а не к её цели. lchmod для этого есть в macOS, FreeBSD, NetBSD и DragonFly; в Linux,
			 * Solaris и OpenBSD система прав у ссылки не хранит и lchmod отсутствует, поэтому там ссылка
			 * пропускается как выполненная - обычный chmod пошёл бы по цели и менял бы её права молча
			 */
			#if defined(__APPLE__) || defined(__MACH__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__DragonFly__)
				// Выполняем установку метаданных файла либо самой ссылки
				const bool done = (resolve ? (::chmod(string(addr).c_str(), static_cast <mode_t> (mode)) == 0) : ::lchmod(string(addr).c_str(), static_cast <mode_t> (mode)) == 0);
			/**
			 * Для систем, где права ссылки не хранятся
			 */
			#else
				// Если разрешения цели не просят и объект является ссылкой, менять права негде
				const bool skip = ((!resolve) && (type(addr) == type_t::LINK));
				// Выполняем установку метаданных файла либо пропускаем ссылку
				const bool done = (skip ? true : (::chmod(string(addr).c_str(), static_cast <mode_t> (mode)) == 0));
			#endif
			/**
			 * Отказ из-за отсутствия поддержки самой операционной системой (на отдельных файловых
			 * системах lchmod не реализован) ошибкой не считается
			 */
			if(!(result = done) && (errno != 0)
				/**
				 * Имена этих ошибок различаются по системам: OpenBSD знает только EOPNOTSUPP, Linux -
				 * обе, поэтому сравнивается лишь то, что объявлено
				 */
				#if defined(ENOTSUP)
					&& (errno != ENOTSUP)
				#endif
				/**
				 * Если поддерживается код ошибки:
				 * операция не поддерживается на транспортной конечной точке
				 */
				#if defined(EOPNOTSUPP)
					&& (errno != EOPNOTSUPP)
				#endif
				/**
				 * Если поддерживается код ошибки:
				 * Функция не реализована
				 */
				#if defined(ENOSYS)
					&& (errno != ENOSYS)
				#endif
			){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("%s", __PRETTY_FUNCTION__, {addr, mode, resolve}, log::flag_t::CRITICAL, ::strerror(errno));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем в лог сообщение с адресом: голый текст ошибки системы не говорит, на какой ноде она случилась
					log::print("Failed to set the access rights of \"%s\": %s", log::flag_t::CRITICAL, string(addr).c_str(), ::strerror(errno));
				#endif
			}
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Функция установки владельца на файл или каталог
 *
 * @param addr    путь к файлу или каталогу для установки владельца
 * @param user    имя пользователя
 * @param group   название группы пользователя
 * @param resolve ложь - владелец ставится самому объекту (у символьной ссылки - ссылке, цель не
 *                трогается), истина - цели ссылки
 * @return        результат работы функции
 *
 */
bool awh::fs::chown(string_view addr, string_view user, [[maybe_unused]] string_view group, const bool resolve) noexcept {
	// Переменная результата
	bool result = false;
	// Если путь передан
	if(!addr.empty() && !user.empty() && (type(addr) != type_t::NONE)){
		/**
		 * Для операционной системы не являющейся MS Windows
		 */
		#if !defined(_WIN32) && !defined(_WIN64)
			// Если группа пользователя передана
			if(!group.empty()){
				// Идентификатор пользователя
				const uid_t uid = os::uid(user);
				// Идентификатор группы
				const gid_t gid = os::group(group);
				// Если пользователь либо группа не найдены (нуль - это root и wheel, а не отказ)
				if(!(result = ((uid != static_cast <uid_t> (-1)) && (gid != static_cast <gid_t> (-1)))))
					// Выводим сообщение об ошибке
					log::print("Owner \"%s:%s\" of \"%s\" cannot be set: %s is not found", log::flag_t::CRITICAL, string(user).c_str(), string(group).c_str(), string(addr).c_str(), ((uid == static_cast <uid_t> (-1)) ? "user" : "group"));
				// Устанавливаем владельца
				else {
					// Выполняем установку владельца: без флага разрешения - самой ссылке, иначе её цели
					if(!(result = ((resolve ? ::chown(string(addr).c_str(), uid, gid) : ::lchown(string(addr).c_str(), uid, gid)) == 0)) && (errno != 0)){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("%s", __PRETTY_FUNCTION__, {addr, user, group, resolve}, log::flag_t::CRITICAL, ::strerror(errno));
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем в лог сообщение с адресом: голый текст ошибки системы не говорит, на какой ноде она случилась
							log::print("Failed to set the owner of \"%s\": %s", log::flag_t::CRITICAL, string(addr).c_str(), ::strerror(errno));
						#endif
					}
				}
			}
		/**
		 * Для операционной системы MS Windows
		 */
		#else
			// Тип SID-а
			SID_NAME_USE sidType;
			// Размер SID-а пользователя/группы и домена пользователя
			DWORD sidSize = 0, domainSize = 0;
			// Адрес объекта: без флага разрешения это сам переданный адрес, с флагом - цель ярлыка
			const string address = (resolve ? fullpath(addr, true) : string(addr));
			// Получаем путь к файлу
			wstring fileName = __awh_longpath__(fmk::convert(address));
			// Получаем имя пользователя
			wstring userName = fmk::convert(user);
			// Первый вызов — получаем размеры буферов
			::LookupAccountNameW(nullptr, userName.c_str(), nullptr, &sidSize, nullptr, &domainSize, &sidType);
			// Если мы получиши ошибку извлечения размеров буфера
			if(::GetLastError() != ERROR_INSUFFICIENT_BUFFER){
				// Создаём буфер сообщения ошибки
				wchar_t message[0xFF] = {0};
				// Выполняем формирование текста ошибки
				::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug(L"%ls", __PRETTY_FUNCTION__, {addr, user, resolve}, log::flag_t::CRITICAL, message);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print(L"%ls", log::flag_t::CRITICAL, message);
				#endif
				// Возвращаем результат
				return result;
			}
			// Инициализируем доменное имя пользователя
			wstring domain(domainSize, L'\0');
			// Выделяем память под SID и домен
			PSID pSid = (PSID) ::LocalAlloc(LPTR, sidSize);
			// Извлекаем SID пользователя и его доменное имя
			if(!::LookupAccountNameW(nullptr, userName.c_str(), pSid, &sidSize, &domain[0], &domainSize, &sidType)){
				// Освобождаем ресурсы
				::LocalFree(pSid);
				// Возвращаем пустой результат
				return result;
			}
			// Объект параметров доступа
			EXPLICIT_ACCESSW ea = {};
			// Зануляем объект параметров доступа
			::ZeroMemory(&ea, sizeof(EXPLICIT_ACCESS));
			// Устанавливаем новые права
			ea.grfAccessMode = SET_ACCESS;
			// Устанавливаем идентификатор пользователя
			ea.Trustee.ptstrName = (LPWSTR) pSid;
			// Устанавливаем права доступа для SID-пользователя
			ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
			// Устанавливаем тип инициатора пользователя
			ea.Trustee.TrusteeType = TRUSTEE_IS_USER;
			// Наследование для подпапок и файлов
			ea.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
			// Права: чтение + запись + выполнение (если файл исполняемый)
			ea.grfAccessPermissions = (GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE);
			// Дескриптор системы безопасности
			PSECURITY_DESCRIPTOR sd = nullptr;
			// Старые и новые параметры безопасности
			PACL pOldDACL = nullptr, pNewDACL = nullptr;
			// Получаем текущий DACL файла
			if(::GetNamedSecurityInfoW(fileName.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &pOldDACL, nullptr, &sd) != ERROR_SUCCESS){
				// Создаём буфер сообщения ошибки
				wchar_t message[0xFF] = {0};
				// Выполняем формирование текста ошибки
				::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug(L"%ls", __PRETTY_FUNCTION__, {addr, user, resolve}, log::flag_t::CRITICAL, message);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print(L"%ls", log::flag_t::CRITICAL, message);
				#endif
				// Освобождаем ресурсы
				::LocalFree(pSid);
				// Возвращаем пустой результат
				return result;
			}
			// Создаем новый DACL с добавленной записью
			if(::SetEntriesInAclW(1, &ea, pOldDACL, &pNewDACL) != ERROR_SUCCESS){
				// Создаём буфер сообщения ошибки
				wchar_t message[0xFF] = {0};
				// Выполняем формирование текста ошибки
				::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug(L"%ls", __PRETTY_FUNCTION__, {addr, user, resolve}, log::flag_t::CRITICAL, message);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print(L"%ls", log::flag_t::CRITICAL, message);
				#endif
				// Освобождаем дескриптор системы безопасности
				::LocalFree(sd);
				// Освобождаем ресурсы
				::LocalFree(pSid);
				// Возвращаем пустой результат
				return result;
			}
			// Применяем новый DACL к файлу
			if(!(result = (::SetNamedSecurityInfoW(reinterpret_cast <LPWSTR> (fileName.data()), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, pNewDACL, nullptr) == ERROR_SUCCESS))){
				// Создаём буфер сообщения ошибки
				wchar_t message[0xFF] = {0};
				// Выполняем формирование текста ошибки
				::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug(L"%ls", __PRETTY_FUNCTION__, {addr, user, resolve}, log::flag_t::CRITICAL, message);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print(L"%ls", log::flag_t::CRITICAL, message);
				#endif
			}
			// Освобождаем дескриптор системы безопасности
			::LocalFree(sd);
			// Освобождаем ресурсы
			::LocalFree(pSid);
			// Очищаем новый объект параметров безопасности
			::LocalFree(pNewDACL);
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Функция получения владельца файла, каталога либо самой символьной ссылки
 *
 * @param addr    путь к файлу, каталогу либо ссылке
 * @param resolve ложь - владелец снимается с самого объекта (у символьной ссылки с неё, а не с её
 *                цели), истина - с цели ссылки
 * @return        владелец (номера -1 и пустые имена, если получить не удалось либо на MS Windows)
 *
 */
awh::fs::owner_t awh::fs::owner([[maybe_unused]] string_view addr, [[maybe_unused]] const bool resolve) noexcept {
	// Результат работы функции
	owner_t result;
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Создаём объект информационных данных
		struct stat info{};
		// Если путь передан и сведения о нём получены: без флага разрешения смотрим саму ссылку
		if(!addr.empty() && ((resolve ? ::stat(string(addr).c_str(), &info) : ::lstat(string(addr).c_str(), &info)) == 0)){
			// Устанавливаем идентификатор пользователя
			result.uid = static_cast <uint32_t> (info.st_uid);
			// Устанавливаем идентификатор группы
			result.gid = static_cast <uint32_t> (info.st_gid);
			// Устанавливаем имя пользователя
			result.user = os::user(info.st_uid);
			// Устанавливаем название группы
			result.group = os::group(info.st_gid);
		}
	#endif
	// Возвращаем результат
	return result;
}
/**
 * @brief Функция установки владельца файла, каталога либо самой символьной ссылки
 *
 * @param addr    путь к файлу, каталогу либо ссылке
 * @param owner   владелец для установки
 * @param resolve ложь - владелец ставится самому объекту (у символьной ссылки - ссылке, цель не
 *                трогается), истина - цели ссылки
 * @return        результат работы функции
 *
 */
bool awh::fs::owner([[maybe_unused]] string_view addr, [[maybe_unused]] const owner_t & owner, [[maybe_unused]] const bool resolve) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Если путь передан
		if(!addr.empty()){
			// Идентификатор пользователя: по имени, а при отсутствии имени на машине - номер
			uid_t uid = (!owner.user.empty() ? os::uid(owner.user) : static_cast <uid_t> (-1));
			// Идентификатор группы: по названию, а при отсутствии названия на машине - номер
			gid_t gid = (!owner.group.empty() ? os::group(owner.group) : static_cast <gid_t> (-1));
			// Если пользователь по имени не найден
			if(uid == static_cast <uid_t> (-1))
				// Берём номер пользователя
				uid = static_cast <uid_t> (owner.uid);
			// Если группа по названию не найдена
			if(gid == static_cast <gid_t> (-1))
				// Берём номер группы
				gid = static_cast <gid_t> (owner.gid);
			// Если есть что устанавливать (-1 оставляет значение как есть)
			if((uid != static_cast <uid_t> (-1)) || (gid != static_cast <gid_t> (-1))){
				// Выполняем установку владельца: без флага разрешения - самой ссылке, иначе её цели
				if(!(result = ((resolve ? ::chown(string(addr).c_str(), uid, gid) : ::lchown(string(addr).c_str(), uid, gid)) == 0)) && (errno != 0)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("%s", __PRETTY_FUNCTION__, {addr, owner.user, owner.group, resolve}, log::flag_t::WARNING, ::strerror(errno));
					#endif
				}
			}
		}
	#endif
	// Возвращаем результат
	return result;
}
/**
 * @brief Функция получения времени изменения файла, каталога либо самой символьной ссылки
 *
 * @param addr    путь к файлу, каталогу либо ссылке
 * @param resolve ложь - время снимается с самого объекта (у символьной ссылки с неё, а не с её
 *                цели), истина - с цели ссылки
 * @return        время изменения в миллисекундах от начала эпохи Unix (0, если получить не удалось)
 *
 */
uint64_t awh::fs::mtime(string_view addr, const bool resolve) noexcept {
	// Результат работы функции
	uint64_t result = 0;
	// Если путь передан
	if(!addr.empty()){
		/**
		 * Для операционной системы MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			// Сведения о файле
			WIN32_FILE_ATTRIBUTE_DATA info{};
			// Адрес объекта: без флага разрешения это сам переданный адрес, с флагом - цель ярлыка
			const string address = (resolve ? fullpath(addr, true) : string(addr));
			// Если сведения о файле получены
			if(::GetFileAttributesExW(__awh_longpath__(fmk::convert(address)).c_str(), GetFileExInfoStandard, &info)){
				// Время в сотнях наносекунд от 1601 года
				const uint64_t ticks = ((static_cast <uint64_t> (info.ftLastWriteTime.dwHighDateTime) << 32) | static_cast <uint64_t> (info.ftLastWriteTime.dwLowDateTime));
				// Смещение эпохи Unix от 1601 года в сотнях наносекунд
				static constexpr const uint64_t EPOCH = 116444736000000000ULL;
				// Переводим время в миллисекунды от эпохи Unix
				if(ticks > EPOCH)
					// Устанавливаем результат
					result = ((ticks - EPOCH) / 10000ULL);
			}
		/**
		 * Для операционной системы не являющейся MS Windows
		 */
		#else
			// Создаём объект информационных данных
			struct stat info{};
			// Если сведения получены: без флага разрешения смотрим саму ссылку, иначе её цель
			if((resolve ? ::stat(string(addr).c_str(), &info) : ::lstat(string(addr).c_str(), &info)) == 0){
				/**
				 * У macOS поле времени названо по-своему
				 */
				#if defined(__APPLE__) || defined(__MACH__)
					// Время изменения
					const struct timespec & ts = info.st_mtimespec;
				/**
				 * Для остальных систем
				 */
				#else
					// Время изменения
					const struct timespec & ts = info.st_mtim;
				#endif
				// Если время лежит после начала эпохи
				if(ts.tv_sec > 0)
					// Переводим время в миллисекунды
					result = ((static_cast <uint64_t> (ts.tv_sec) * 1000ULL) + (static_cast <uint64_t> (ts.tv_nsec) / 1000000ULL));
			}
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Функция установки времени изменения файла, каталога либо самой символьной ссылки
 *
 * @param addr    путь к файлу, каталогу либо ссылке
 * @param date    время изменения в миллисекундах от начала эпохи Unix
 * @param resolve ложь - время ставится самому объекту (у символьной ссылки - ссылке, цель не
 *                трогается), истина - цели ссылки
 * @return        результат работы функции
 *
 */
bool awh::fs::mtime(string_view addr, const uint64_t date, const bool resolve) noexcept {
	// Результат работы функции
	bool result = false;
	// Если путь и время переданы
	if(!addr.empty() && (date > 0)){
		/**
		 * Для операционной системы MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			// Адрес объекта: без флага разрешения это сам переданный адрес, с флагом - цель ярлыка
			const string address = (resolve ? fullpath(addr, true) : string(addr));
			// Флаг открытия точки переработки оставляет объект самой ссылкой, поэтому он нужен только без разрешения
			const DWORD flags = (FILE_FLAG_BACKUP_SEMANTICS | (resolve ? 0 : FILE_FLAG_OPEN_REPARSE_POINT));
			// Открываем объект только для смены атрибутов (каталогу нужен флаг резервного копирования)
			HANDLE handle = ::CreateFileW(__awh_longpath__(fmk::convert(address)).c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, flags, nullptr);
			// Если объект открыт
			if(handle != INVALID_HANDLE_VALUE){
				// Переводим миллисекунды от эпохи Unix в сотни наносекунд от 1601 года
				const uint64_t ticks = ((date * 10000ULL) + 116444736000000000ULL);
				// Время изменения
				FILETIME ft{};
				// Устанавливаем младшую часть
				ft.dwLowDateTime = static_cast <DWORD> (ticks & 0xFFFFFFFFULL);
				// Устанавливаем старшую часть
				ft.dwHighDateTime = static_cast <DWORD> (ticks >> 32);
				// Выполняем установку времени изменения
				result = (::SetFileTime(handle, nullptr, nullptr, &ft) != 0);
				// Закрываем объект
				::CloseHandle(handle);
			}
		/**
		 * Для операционной системы не являющейся MS Windows
		 */
		#else
			// Время доступа не трогается, время изменения устанавливается
			struct timespec ts[2]{};
			// Время доступа оставляем как есть
			ts[0].tv_nsec = UTIME_OMIT;
			// Устанавливаем секунды
			ts[1].tv_sec = static_cast <time_t> (date / 1000ULL);
			// Устанавливаем наносекунды
			ts[1].tv_nsec = static_cast <long> ((date % 1000ULL) * 1000000ULL);
			// Выполняем установку времени: без флага разрешения - самой ссылке, иначе её цели
			if(!(result = (::utimensat(AT_FDCWD, string(addr).c_str(), ts, (resolve ? 0 : AT_SYMLINK_NOFOLLOW)) == 0)) && (errno != 0)){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("%s", __PRETTY_FUNCTION__, {addr, date, resolve}, log::flag_t::WARNING, ::strerror(errno));
				#endif
			}
		#endif
	}
	// Выводим результат
	return result;
}
/**
 * @brief Функция получения расширенных атрибутов файла, каталога либо самой символьной ссылки
 *
 * @param addr    путь к файлу, каталогу либо ссылке
 * @param resolve ложь - атрибуты снимаются с самого объекта (у символьной ссылки с неё, а не с её
 *                цели), истина - с цели ссылки
 * @return        список расширенных атрибутов
 *
 */
awh::fs::xattrs_t awh::fs::xattr([[maybe_unused]] string_view addr, [[maybe_unused]] const bool resolve) noexcept {
	// Результат работы функции
	xattrs_t result;
	/**
	 * Для macOS и Linux
	 */
	#if defined(__APPLE__) || defined(__MACH__) || defined(__linux__)
		// Если путь передан
		if(!addr.empty()){
			// Путь к объекту
			const string path(addr);
			/**
			 * Для macOS
			 */
			#if defined(__APPLE__) || defined(__MACH__)
				/**
				 * Функция получения списка имён и значение атрибута читаются в два захода: размер, затем данные.
				 * Между заходами атрибут может вырасти - тогда чтение повторяется
				 */
				auto list = [&path, resolve](char * buffer, const size_t size) noexcept -> ssize_t {
					// Выводим результат: без флага разрешения список смотрим у самой ссылки
					return ::listxattr(path.c_str(), buffer, size, (resolve ? 0 : XATTR_NOFOLLOW));
				};
				// Функция получения значения
				auto get = [&path, resolve](const char * name, void * buffer, const size_t size) noexcept -> ssize_t {
					// Выводим результат: без флага разрешения значение смотрим у самой ссылки
					return ::getxattr(path.c_str(), name, buffer, size, 0, (resolve ? 0 : XATTR_NOFOLLOW));
				};
			/**
			 * Для Linux
			 */
			#else
				/**
				 * Функция получения списка имён и значение атрибута читаются в два захода: размер, затем данные.
				 * Между заходами атрибут может вырасти - тогда чтение повторяется
				 */
				auto list = [&path, resolve](char * buffer, const size_t size) noexcept -> ssize_t {
					// Выводим результат: без флага разрешения список смотрим у самой ссылки
					return (resolve ? ::listxattr(path.c_str(), buffer, size) : ::llistxattr(path.c_str(), buffer, size));
				};
				// Функция получения значения
				auto get = [&path, resolve](const char * name, void * buffer, const size_t size) noexcept -> ssize_t {
					// Выводим результат: без флага разрешения значение смотрим у самой ссылки
					return (resolve ? ::getxattr(path.c_str(), name, buffer, size) : ::lgetxattr(path.c_str(), name, buffer, size));
				};
			#endif
			// Буфер списка имён
			vector <char> names;
			/**
			 * Выполняем чтение списка имён
			 */
			for(uint8_t attempt = 0; attempt < 3; attempt++){
				// Получаем размер списка имён
				const ssize_t size = list(nullptr, 0);
				// Если атрибутов нет либо система их не поддерживает
				if(size <= 0)
					// Выводим пустой результат
					return result;
				// Выделяем память под список
				names.resize(static_cast <size_t> (size));
				// Читаем список имён
				const ssize_t bytes = list(names.data(), names.size());
				// Если список прочитан
				if(bytes >= 0){
					// Устанавливаем фактический размер списка
					names.resize(static_cast <size_t> (bytes));
					// Выходим из цикла
					break;
				}
				// Если ошибка не связана с ростом списка
				if(errno != ERANGE)
					// Выводим пустой результат
					return result;
				// Очищаем список
				names.clear();
			}
			// Позиция в списке имён
			size_t offset = 0;
			/**
			 * Имена в списке разделены нулевым байтом
			 */
			while(offset < names.size()){
				// Имя атрибута
				const string name(names.data() + offset);
				// Переходим к следующему имени
				offset += (name.size() + 1);
				// Если имя пустое
				if(name.empty())
					// Пропускаем
					continue;
				// Значение атрибута
				string value;
				/**
				 * Выполняем чтение значения
				 */
				for(uint8_t attempt = 0; attempt < 3; attempt++){
					// Получаем размер значения
					const ssize_t size = get(name.c_str(), nullptr, 0);
					// Если атрибут исчез между заходами
					if(size < 0)
						// Выходим из цикла
						break;
					// Выделяем память под значение
					value.resize(static_cast <size_t> (size));
					// Читаем значение
					const ssize_t bytes = get(name.c_str(), value.data(), value.size());
					// Если значение прочитано
					if(bytes >= 0){
						// Устанавливаем фактический размер значения
						value.resize(static_cast <size_t> (bytes));
						// Добавляем атрибут в список
						result.emplace_back(name, ::move(value));
						// Выходим из цикла
						break;
					}
					// Если ошибка не связана с ростом значения
					if(errno != ERANGE)
						// Выходим из цикла
						break;
				}
			}
		}
	/**
	 * Для FreeBSD и NetBSD
	 */
	#elif defined(__FreeBSD__) || defined(__NetBSD__)
		// Если путь передан
		if(!addr.empty()){
			// Путь к объекту
			const string path(addr);
			/**
			 * Функция получения списка имён и значение атрибута читаются в два захода: размер, затем данные.
			 * Между заходами атрибут может вырасти - тогда чтение повторяется
			 */
			auto list = [&path, resolve](void * buffer, const size_t size) noexcept -> ssize_t {
				// Выводим результат: без флага разрешения список смотрим у самой ссылки
				return (resolve ? ::extattr_list_file(path.c_str(), EXTATTR_NAMESPACE_USER, buffer, size) : ::extattr_list_link(path.c_str(), EXTATTR_NAMESPACE_USER, buffer, size));
			};
			// Функция получения значения
			auto get = [&path, resolve](const char * name, void * buffer, const size_t size) noexcept -> ssize_t {
				// Выводим результат: без флага разрешения значение смотрим у самой ссылки
				return (resolve ? ::extattr_get_file(path.c_str(), EXTATTR_NAMESPACE_USER, name, buffer, size) : ::extattr_get_link(path.c_str(), EXTATTR_NAMESPACE_USER, name, buffer, size));
			};
			// Получаем размер списка имён пространства пользователя
			const ssize_t size = list(nullptr, 0);
			// Если атрибуты есть
			if(size > 0){
				// Буфер списка имён
				vector <unsigned char> names(static_cast <size_t> (size), 0);
				// Читаем список имён
				const ssize_t bytes = list(names.data(), names.size());
				// Позиция в списке имён
				size_t offset = 0;
				/**
				 * Каждое имя в списке предварено байтом своей длины и нулём не завершается
				 */
				while((bytes > 0) && (offset < static_cast <size_t> (bytes))){
					// Длина имени
					const size_t length = static_cast <size_t> (names[offset++]);
					// Если имя выходит за пределы списка
					if((offset + length) > static_cast <size_t> (bytes))
						// Выходим из цикла
						break;
					// Имя атрибута
					const string name(reinterpret_cast <const char *> (names.data() + offset), length);
					// Переходим к следующему имени
					offset += length;
					// Получаем размер значения
					const ssize_t length2 = get(name.c_str(), nullptr, 0);
					// Если значение доступно
					if(length2 >= 0){
						// Значение атрибута
						string value(static_cast <size_t> (length2), '\0');
						// Читаем значение
						const ssize_t read = get(name.c_str(), value.data(), value.size());
						// Если значение прочитано
						if(read >= 0){
							// Устанавливаем фактический размер значения
							value.resize(static_cast <size_t> (read));
							// Добавляем атрибут в список под именем вида Linux
							result.emplace_back("user." + name, ::move(value));
						}
					}
				}
			}
		}
	#endif
	// Выводим результат
	return result;
}
/**
 * @brief Функция установки расширенных атрибутов файла, каталога либо самой символьной ссылки
 *
 * @param addr    путь к файлу, каталогу либо ссылке
 * @param attrs   список расширенных атрибутов
 * @param resolve ложь - атрибуты ставятся самому объекту (у символьной ссылки - ссылке, цель не
 *                трогается), истина - цели ссылки
 * @return        количество атрибутов, которые установить не удалось
 *
 */
size_t awh::fs::xattr([[maybe_unused]] string_view addr, const xattrs_t & attrs, [[maybe_unused]] const bool resolve) noexcept {
	// Количество атрибутов, которые установить не удалось
	size_t result = 0;
	// Если путь не передан
	if(addr.empty())
		// Не удалось установить ничего
		return attrs.size();
	/**
	 * Для macOS, Linux, FreeBSD и NetBSD
	 */
	#if defined(__APPLE__) || defined(__MACH__) || defined(__linux__) || defined(__FreeBSD__) || defined(__NetBSD__)
		// Путь к объекту
		const string path(addr);
		/**
		 * Выполняем перебор атрибутов
		 */
		for(auto & attr : attrs){
			/**
			 * Для macOS
			 */
			#if defined(__APPLE__) || defined(__MACH__)
				// Устанавливаем атрибут: без флага разрешения - самой ссылке, иначе её цели
				const bool status = (::setxattr(path.c_str(), attr.first.c_str(), attr.second.data(), attr.second.size(), 0, (resolve ? 0 : XATTR_NOFOLLOW)) == 0);
			/**
			 * Для Linux
			 */
			#elif defined(__linux__)
				// Устанавливаем атрибут: без флага разрешения - самой ссылке, иначе её цели
				const bool status = ((resolve ? ::setxattr(path.c_str(), attr.first.c_str(), attr.second.data(), attr.second.size(), 0)
					: ::lsetxattr(path.c_str(), attr.first.c_str(), attr.second.data(), attr.second.size(), 0)) == 0);
			/**
			 * Для FreeBSD и NetBSD
			 */
			#else
				// Приставка пространства пользователя
				static const string prefix = "user.";
				// Устанавливается только атрибут пространства пользователя: без флага разрешения - самой ссылке, иначе её цели
				const bool status = (
					(attr.first.size() > prefix.size()) && (attr.first.compare(0, prefix.size(), prefix) == 0) &&
					((resolve ? ::extattr_set_file(path.c_str(), EXTATTR_NAMESPACE_USER, attr.first.c_str() + prefix.size(), attr.second.data(), attr.second.size())
						: ::extattr_set_link(path.c_str(), EXTATTR_NAMESPACE_USER, attr.first.c_str() + prefix.size(), attr.second.data(), attr.second.size())) >= 0)
				);
			#endif
			// Если атрибут не установлен
			if(!status){
				// Увеличиваем количество неустановленных атрибутов
				result++;
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("%s", __PRETTY_FUNCTION__, {addr, attr.first, resolve}, log::flag_t::WARNING, ::strerror(errno));
				#endif
			}
		}
	/**
	 * Для остальных систем расширенных атрибутов в этом виде нет
	 */
	#else
		// Не удалось установить ничего
		result = attrs.size();
	#endif
	// Выводим результат
	return result;
}
/**
 * @brief Функция рекурсивного создания пути
 *
 * @param addr адрес для создания каталога
 * @return     результат создания каталога
 *
 */
bool awh::fs::mkdir(string_view addr) noexcept {
	// Переменная результата
	bool result = false;
	// Если путь передан
	if(!addr.empty()){
		// Проверяем существует ли нужный нам каталог
		if((result = (type(addr) == type_t::NONE))){
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				// Выполняем извлечение актуального значения адреса
				const string & address = fullpath(addr);
				// Если адрес получен правильный
				if((result = !address.empty())){
					// Мутабельная копия полного адреса (без фиксированного буфера и snprintf для портируемости)
					string buffer(address);
					// Если последний символ является сепаратором тогда удаляем его
					if(!buffer.empty() && (buffer.back() == AWH_FS_SEPARATOR[0]))
						// Удаляем завершающий сепаратор
						buffer.pop_back();
					// Позиция, с которой создаются каталоги
					size_t start = 1;
					/**
					 * Для операционной системы MS Windows
					 */
					#if defined(_WIN32) || defined(_WIN64)
						// Сетевой адрес \\сервер\ресурс\...: сервер и общий ресурс создать нельзя, каталоги создаются после них
						if((buffer.size() > 2) && (buffer[0] == '\\') && (buffer[1] == '\\')){
							// Позиция разделителя после имени сервера
							const size_t server = buffer.find('\\', 2);
							// Позиция разделителя после имени общего ресурса
							const size_t share = ((server != string::npos) ? buffer.find('\\', server + 1) : string::npos);
							// Устанавливаем позицию начала создания каталогов
							start = ((share != string::npos) ? (share + 1) : buffer.length());
						}
					#endif
					/**
					 * Переходим по всем символам адреса, создавая каталоги по мере прохождения
					 */
					for(size_t i = start; i < buffer.length(); ++i){
						// Если найден сепаратор
						if(buffer[i] == AWH_FS_SEPARATOR[0]){
							// Временно обрываем строку нулём, чтобы получить промежуточный путь
							buffer[i] = '\0';
							/**
							 * Для операционной системы не являющейся MS Windows
							 */
							#if !defined(_WIN32) && !defined(_WIN64)
								// Создаем каталог
								result = (::mkdir(buffer.c_str(), S_IRWXU) == 0);
							/**
							 * Для операционной системы MS Windows
							 */
							#else
								// Если это дисковой сепаратор
								if((i == 2) && (buffer[1] == ':')){
									// Запоминаем сепаратор
									buffer[i] = AWH_FS_SEPARATOR[0];
									// Продолжаем перебор адреса
									continue;
								}
								// Создаем каталог
								result = (::_wmkdir(__awh_longpath__(fmk::convert(buffer.c_str())).c_str()) == 0);
							#endif
							// Если каталог уже существует
							if(!result && (errno == EEXIST))
								// Восстанавливаем флаг
								result = true;
							// Запоминаем сепаратор
							buffer[i] = AWH_FS_SEPARATOR[0];
						// Если это последний символ в строке
						} else if((i + 1) == buffer.length()) {
							/**
							 * Для операционной системы не являющейся MS Windows
							 */
							#if !defined(_WIN32) && !defined(_WIN64)
								// Создаем каталог
								result = (::mkdir(buffer.c_str(), S_IRWXU) == 0);
							/**
							 * Для операционной системы MS Windows
							 */
							#else
								// Если это дисковой сепаратор
								if((buffer.length() == 2) && (buffer[1] == ':'))
									// Выходим из цикла
									break;
								// Создаем каталог
								result = (::_wmkdir(__awh_longpath__(fmk::convert(buffer.c_str())).c_str()) == 0);
							#endif
							// Если каталог уже существует
							if(!result && (errno == EEXIST))
								// Восстанавливаем флаг
								result = true;
						}
						// Если создание каталога не удалось
						if(!result)
							// Прекращаем выполнение цикла
							break;
					}
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const bad_alloc &) {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Memory allocation error", __PRETTY_FUNCTION__, {addr}, log::flag_t::CRITICAL);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Memory allocation error", log::flag_t::CRITICAL);
				#endif
				// Выходим из приложения
				::_exit(EXIT_FAILURE);
			/**
			 * Если возникает ошибка
			 */
			} catch(const ios_base::failure & error) {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("%s", __PRETTY_FUNCTION__, {addr}, log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("%s", log::flag_t::CRITICAL, error.what());
				#endif
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("%s", __PRETTY_FUNCTION__, {addr}, log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("%s", log::flag_t::CRITICAL, error.what());
				#endif
			}
		}
	}
	// Сообщаем что каталог и так существует
	return result;
}
/**
 * @brief Функция создания каталога с указанием владельца
 *
 * @param addr  адрес для создания каталога
 * @param user  имя пользователя
 * @param group название группы пользователя
 * @return      результат создания каталога
 *
 */
bool awh::fs::mkdir(string_view addr, string_view user, string_view group) noexcept {
	// Переменная результата
	bool result = false;
	// Проверяем существует ли нужный нам каталог
	if((result = (type(addr) == type_t::NONE))){
		// Создаем каталог
		if((result = mkdir(addr)))
			/**
			 * Устанавливаем права на каталог
			 *
			 * @warning Охват «не MS Windows» здесь стоял с той поры, когда у метода
			 *          chown тела под MS Windows ещё не было. Тело появилось - оно
			 *          ставит владельца через LookupAccountNameW и SetNamedSecurityInfoW,
			 *          - а охват остался, и каталог создавался там БЕЗ владельца,
			 *          причём молча: метод отвечал истиной, будто права поставлены.
			 *          Название группы под MS Windows не применяется, о чём сказано
			 *          у самого chown, но владелец обязан ставиться на всех системах
			 *
			 */
			result = chown(addr, user, group);
	}
	// Сообщаем что каталог и так существует
	return result;
}
/**
 * @brief Функция подмены целевого файла временным
 *
 * @param temporary адрес временного файла записи
 * @param filename  адрес целевого файла записи
 * @return          признак успешной подмены
 *
 */
bool awh::fs::replaceAddress(string_view temporary, string_view filename) noexcept {
	/**
	 * Для операционной системы, MS Windows не являющейся
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Выполняем подмену целевого файла временным
		return (::rename(string(temporary).c_str(), string(filename).c_str()) == 0);
	/**
	 * Для операционной системы MS Windows
	 */
	#else
		/**
		 * Выполняем подмену целевого файла временным с заменою на месте
		 *
		 * @note Зовётся широкий вид: узкий читает пути в кодовой странице ANSI, а не в UTF-8
		 *
		 */
		return (::MoveFileExW(__awh_longpath__(fmk::convert(temporary)).c_str(), __awh_longpath__(fmk::convert(filename)).c_str(), (MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) != 0);
	#endif
}
/**
 * @brief Функция извлечения названия и расширения файла
 *
 * @param addr    путь к файлу для извлечения его параметров
 * @param resolve флаг резолвинга символьных ссылок
 * @param before  флаг определения первой точки расширения слева
 *
 */
awh::fs::components_t awh::fs::components(string_view addr, const bool resolve, const bool before) noexcept {
	// Переменная результата
	components_t result;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Получаем полный адрес пути
		const string & filename = fullpath(addr, resolve);
		// Если файл передан
		if(!filename.empty()){
			// Позиция разделителя каталога
			size_t pos = 0;
			// Определяем флаг обратного смещения
			const uint8_t offset = (filename.back() == AWH_FS_SEPARATOR[0] ? 2 : 1);
			// Выполняем поиск разделителя каталога
			if((pos = filename.rfind(AWH_FS_SEPARATOR, filename.length() - static_cast <size_t> (offset))) != string::npos){
				// Если переданный адрес является каталогом
				if(type(filename) == type_t::DIR)
					// Выполняем вывод названия каталога
					result.first = filename.substr(pos + 1, filename.length() - (pos + static_cast <size_t> (offset)));
				// Если переданный адрес не является каталогом
				else {
					// Извлекаем имя файла
					string name = filename.substr(pos + 1);
					// Ищем расширение файла
					if((pos = (before ? name.find('.') : name.rfind('.'))) != string::npos){
						// Устанавливаем имя файла
						result.first = name.substr(0, pos);
						// Устанавливаем расширение файла
						result.second = name.substr(pos + 1);
					// Устанавливаем только имя файла
					} else result.first = ::move(name);
				}
			}
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const ios_base::failure & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {addr, resolve, before}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {addr, resolve, before}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Функция подсчёта размера файла/каталога
 *
 * @param addr    адрес для подсчёта размера
 * @param ext     расширение файла если требуется фильтрация
 * @param recurse флаг рекурсивного перебора каталогов
 * @return        общий размер файла/каталога
 *
 */
uintmax_t awh::fs::size(string_view addr, string_view ext, const bool recurse) noexcept {
	// Переменная результата
	uintmax_t result = 0;
	// Если путь для подсчёта передан
	if(!addr.empty()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Выполняем извлечение актуального значения адреса
			const string & address = fullpath(addr, true);
			// Если адрес получен правильный
			if(!address.empty()){
				// Получаем обёртку полученного пути
				string_view path = address;
				/**
				 * Определяем тип переданного пути
				 */
				switch(static_cast <uint8_t> (type(path, false))){
					// Если полный путь является файлом
					case static_cast <uint8_t> (type_t::FILE): {
						/**
						 * Для операционной системы MS Windows
						 */
						#if defined(_WIN32) || defined(_WIN64)
							/**
							 * Создаём объект работы с файлом
							 *
							 * @note Дозволяется и запись, и удаление, а не одно лишь чтение: файл вправе
							 *       держать открытым кто-то ещё - движок наблюдения за файловой системой
							 *       держит его именно так, - и обращение с одним лишь дозволением чтения
							 *       отвечало бы отказом ERROR_SHARING_VIOLATION. Отказ этот молчаливый:
							 *       дозапись уходила бы мимо файла, а размер выдавался бы нулевым
							 *
							 */
							HANDLE file = ::CreateFileW(__awh_longpath__(fmk::convert(path.data())).c_str(), GENERIC_READ, (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE), nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
							// Если файл открыт нормально
							if(file != INVALID_HANDLE_VALUE){
								// Объект для хранения размера файла
								LARGE_INTEGER size;
								// Получаем размер файла
								if(!::GetFileSizeEx(file, &size)){
									// Создаём буфер сообщения ошибки
									wchar_t message[0xFF] = {0};
									// Выполняем формирование текста ошибки
									::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
									/**
									 * Если включён режим отладки
									 */
									#if defined(DEBUG_MODE)
										// Записываем ошибку в лог
										log::debug(L"%ls", __PRETTY_FUNCTION__, {addr, ext, recurse}, log::flag_t::CRITICAL, message);
									/**
									 * Если режим отладки не включён
									 */
									#else
										// Записываем ошибку в лог
										log::print(L"%ls", log::flag_t::CRITICAL, message);
									#endif
									// Выполняем закрытие файла
									::CloseHandle(file);
									// Возвращаем нулевой размер файла
									return result;
								}
								// Выполняем закрытие файла
								::CloseHandle(file);
								// Формируем полный размер файла
								result = static_cast <uintmax_t> (size.QuadPart);
							}
						/**
						 * Для операционной системы не являющейся MS Windows
						 */
						#else
							// Структура проверка статистики
							struct stat info{};
							// Если статистика извлечена
							if(::stat(path.data(), &info) == 0)
								// Выполняем извлечение данных статистики
								result = static_cast <uintmax_t> (info.st_size);
						#endif
					} break;
					// Если полный путь является каталогом
					case static_cast <uint8_t> (type_t::DIR): {
						/**
						 * Для операционной системы MS Windows
						 */
						#if defined(_WIN32) || defined(_WIN64)
							// Открываем указанный каталог
							HandleDir dir(dir::_wopendir(__awh_longpath__(fmk::convert(path.data())).c_str()));
						/**
						 * Для операционной системы не являющейся MS Windows
						 */
						#else
							// Открываем указанный каталог
							HandleDir dir(dir::opendir(path.data()));
						#endif
						// Если каталог открыт
						if(dir.valid()){
							/**
							 * Для операционной системы MS Windows
							 */
							#if defined(_WIN32) || defined(_WIN64)
								// Создаем указатель на содержимое каталога
								dir::_wdirent * ptr = nullptr;
								/**
								 * Выполняем чтение содержимого каталога
								 */
								while((ptr = dir::_wreaddir(dir))){
							/**
							 * Для операционной системы не являющейся MS Windows
							 */
							#else
								// Создаем указатель на содержимое каталога
								dir::dirent * ptr = nullptr;
								/**
								 * Выполняем чтение содержимого каталога
								 */
								while((ptr = dir::readdir(dir))){
							#endif
									/**
									 * Для операционной системы MS Windows
									 */
									#if defined(_WIN32) || defined(_WIN64)
										// Пропускаем названия текущие "." и внешние "..", так как идет рекурсия
										if(!::wcscmp(ptr->d_name, L".") || !::wcscmp(ptr->d_name, L".."))
											// Выполняем пропуск каталога
											continue;
										// Получаем полный путь в виде строки
										const string & address = fmk::format("%s%s%s", path.data(), AWH_FS_SEPARATOR, fmk::convert(ptr->d_name).c_str());
									/**
									 * Для операционной системы не являющейся MS Windows
									 */
									#else
										// Пропускаем названия текущие "." и внешние "..", так как идет рекурсия
										if(!::strcmp(ptr->d_name, ".") || !::strcmp(ptr->d_name, ".."))
											// Выполняем пропуск каталога
											continue;
										// Получаем полный путь в виде строки
										const string & address = fmk::format("%s%s%s", path.data(), AWH_FS_SEPARATOR, ptr->d_name);
									#endif
									/**
									 * Определяем тип переданного пути
									 */
									switch(static_cast <uint8_t> (type(address))){
										// Если полный путь является каталогом
										case static_cast <uint8_t> (type_t::DIR):
											// Выполняем подсчёт размера каталога
											result += (recurse ? size(address, ext, recurse) : 0);
										break;
										// Если полный путь является файлом
										case static_cast <uint8_t> (type_t::FILE): {
											// Флаг необходимости учёта файла
											bool allowed = true;
											// Если расширение файла передано
											if(!ext.empty()){
												// Получаем обёртку полученного пути
												string_view path = address;
												// Получаем расширение файла
												const string & extension = fmk::format(".%s", string(ext).c_str());
												// Файл учитывается только если его расширение совпадает с фильтром
												allowed = ((path.size() > extension.size()) && fmk::compare(path.substr(path.size() - extension.size()).data(), extension));
											}
											// Если файл нужно учесть — получаем его размер напрямую, без повторного резолвинга
											if(allowed){
												/**
												 * Для операционной системы MS Windows
												 */
												#if defined(_WIN32) || defined(_WIN64)
													// Структура проверка статистики
													struct _stat64 info{};
													// Если статистика извлечена
													if(!__awh_stat__(fmk::convert(address), info))
												/**
												 * Для операционной системы не являющейся MS Windows
												 */
												#else
													// Структура проверка статистики
													struct stat info{};
													// Если статистика извлечена
													if(!::stat(address.c_str(), &info))
												#endif
														// Выполняем извлечение данных статистики
														result += static_cast <uintmax_t> (info.st_size);
											}
										} break;
										// Если путь принадлежит к другому типу
										default: {
											/**
											 * Для операционной системы MS Windows
											 */
											#if defined(_WIN32) || defined(_WIN64)
												// Структура проверка статистики
												struct _stat64 info{};
												// Если статистика извлечена
												if(!__awh_stat__(fmk::convert(address), info))
											/**
											 * Для операционной системы не являющейся MS Windows
											 */
											#else
												// Структура проверка статистики
												struct stat info{};
												// Если статистика извлечена
												if(!::stat(address.c_str(), &info))
											#endif
													// Выполняем извлечение данных статистики
													result += static_cast <uintmax_t> (info.st_size);
										}
									}
								}
						}
					} break;
				}
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const ios_base::failure & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {addr, ext, recurse}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {addr, ext, recurse}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Функция подсчёта количества файлов в каталоге
 *
 * @param addr    адрес для подсчёта количества файлов
 * @param ext     расширение файла если требуется фильтрация
 * @param recurse флаг рекурсивного перебора каталогов
 * @return        количество файлов в каталоге
 *
 */
uintmax_t awh::fs::count(string_view addr, string_view ext, const bool recurse) noexcept {
	// Переменная результата
	uintmax_t result = 0;
	// Если адрес каталога и расширение файлов переданы
	if(!addr.empty()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Выполняем извлечение актуального значения адреса
			const string & address = fullpath(addr, true);
			// Если адрес получен правильный
			if(!address.empty() && (type(address, false) == type_t::DIR)){
				// Получаем обёртку полученного пути
				string_view path = address;
				/**
				 * Для операционной системы MS Windows
				 */
				#if defined(_WIN32) || defined(_WIN64)
					// Открываем указанный каталог
					HandleDir dir(dir::_wopendir(__awh_longpath__(fmk::convert(path.data())).c_str()));
				/**
				 * Для операционной системы не являющейся MS Windows
				 */
				#else
					// Открываем указанный каталог
					HandleDir dir(dir::opendir(path.data()));
				#endif
					// Если каталог открыт
					if(dir.valid()){
						/**
						 * Для операционной системы MS Windows
						 */
						#if defined(_WIN32) || defined(_WIN64)
							// Создаем указатель на содержимое каталога
							dir::_wdirent * ptr = nullptr;
							/**
							 * Выполняем чтение содержимого каталога
							 */
							while((ptr = dir::_wreaddir(dir))){
						/**
						 * Для операционной системы не являющейся MS Windows
						 */
						#else
							// Создаем указатель на содержимое каталога
							dir::dirent * ptr = nullptr;
							/**
							 * Выполняем чтение содержимого каталога
							 */
							while((ptr = dir::readdir(dir))){
						#endif
								/**
								 * Для операционной системы MS Windows
								 */
								#if defined(_WIN32) || defined(_WIN64)
									// Пропускаем названия текущие "." и внешние "..", так как идет рекурсия
									if(!::wcscmp(ptr->d_name, L".") || !::wcscmp(ptr->d_name, L".."))
										// Выполняем пропуск каталога
										continue;
									// Получаем адрес в виде строки
									const string & address = fmk::format("%s%s%s", path.data(), AWH_FS_SEPARATOR, fmk::convert(ptr->d_name).c_str());
								/**
								 * Для операционной системы не являющейся MS Windows
								 */
								#else
									// Пропускаем названия текущие "." и внешние "..", так как идет рекурсия
									if(!::strcmp(ptr->d_name, ".") || !::strcmp(ptr->d_name, ".."))
										// Выполняем пропуск каталога
										continue;
									// Получаем адрес в виде строки
									const string & address = fmk::format("%s%s%s", path.data(), AWH_FS_SEPARATOR, ptr->d_name);
								#endif
								/**
								 * Определяем тип переданного пути
								 */
								switch(static_cast <uint8_t> (type(address))){
									// Если полный путь является каталогом
									case static_cast <uint8_t> (type_t::DIR):
										// Подсчитываем количество файлов в каталоге
										result += (recurse ? count(address, ext, recurse) : 0);
									break;
									// Если путь принадлежит к другому типу
									default: {
										// Если расширение файла передано
										if(!ext.empty()){
											// Получаем обёртку полученного пути
											string_view path = address;
											// Получаем расширение файла
											const string & extension = fmk::format(".%s", string(ext).c_str());
											// Если расширение не выше полного адреса
											if(path.size() > extension.size()){
												// Если расширение файла найдено
												if(fmk::compare(path.substr(path.size() - extension.size()).data(), extension))
													// Получаем количество файлов в каталоге
													result++;
											}
										// Если расширение файла не передано, то просто получаем количество файлов в каталоге
										} else result++;
									}
								}
							}
					}
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const ios_base::failure & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {addr, ext, recurse}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {addr, ext, recurse}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	// Если переданный адрес не является каталогом
	} else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Address name: \"%s\" is not dir", __PRETTY_FUNCTION__, {addr, ext, recurse}, log::flag_t::WARNING, string(addr).c_str());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Address name: \"%s\" is not dir", log::flag_t::WARNING, string(addr).c_str());
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Функция создания объекта каталога
 *
 * @return умный указатель на объект каталога
 *
 */
awh::fs::handle_dir_t awh::fs::handleDir() noexcept {
	// Выводим созданный объект каталога
	return handle_dir_t(new HandleDir());
}
/**
 * @brief Функция создания объекта файла
 *
 * @return умный указатель на объект файла
 *
 */
awh::fs::handle_file_t awh::fs::handleFile() noexcept {
	// Выводим созданный объект файла
	return handle_file_t(new HandleFile());
}
/**
 * @brief Функция исключительного создания временного файла рядом с целью
 *
 * @param filename адрес целевого файла
 * @param address  адрес созданного временного файла, при отказе пустой
 * @return         открытый объект либо пустой указатель при отказе
 *
 */
awh::fs::handle_file_t awh::fs::temporary(string_view filename, string & address) noexcept {
	/**
	 * Выполняем перехват ошибок формирования имени и создания объекта
	 */
	try {
		// Сохраняем цель до очистки выходного адреса, который может служить входом
		const string target(filename);
		// Сбрасываем адрес результата
		address.clear();
		// Если адрес цели не передан
		if(target.empty())
			// Выводим отсутствие открытого файла
			return nullptr;
		// Создаём объект до открытия системного дескриптора
		handle_file_t result = handleFile();
		/**
		 * Для операционной системы MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			// Выделяем каталог, сохраняя также адрес относительно текущего каталога диска
			const size_t offset = target.find_last_of("/\\");
			// Получаем адрес каталога для сохранения временного файла
			const string directory = target.substr(0, (
				offset != string::npos ? offset + 1 :
				((target.size() > 1) && (target[1] == ':') ? 2 : 0))
			);
			// Счётчик разводит имена параллельных вызовов внутри процесса
			static atomic_uint64_t sequence{0};
			/**
			 * Повторяем создание при занятом имени, не затрагивая существующий файл
			 */
			for(uint32_t attempt = 0; attempt < 128; attempt++){
				// Формируем имя рядом с целевым файлом
				string candidate = fmk::format("%s.awh-tmp.%u.%llu", directory.c_str(), ::GetCurrentProcessId(), sequence.fetch_add(1, memory_order_relaxed));
				// Удерживаем широкий адрес до чтения кода отказа: освобождение строки может сменить его
				const wstring converted = __awh_longpath__(fmk::convert(candidate));
				// Открываем только новый файл с возможностью последующего переименования
				const HANDLE handle = ::CreateFileW(
					converted.c_str(),
					(GENERIC_READ | GENERIC_WRITE), (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE),
					nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr
				);
				// Передаём дескриптор объекту файла
				result->set(handle);
				// Если исключительное создание выполнено
				if(result->valid()){
					// Передаём имя без выделения памяти после открытия файла
					address.swap(candidate);
					// Выводим открытый объект
					return result;
				}
				// Получаем причину отказа создания
				const DWORD error = ::GetLastError();
				// Если отказ не связан с занятым именем
				if((error != ERROR_FILE_EXISTS) && (error != ERROR_ALREADY_EXISTS))
					// Прекращаем попытки создания
					break;
			}
		/**
		 * Для операционной системы не являющейся MS Windows
		 */
		#else
			// Выделяем каталог без повторения имени цели, которое может достигать NAME_MAX
			const size_t offset = target.rfind('/');
			// Получаем адрес каталога для сохранения временного файла
			const string directory = target.substr(0, (offset != string::npos ? offset + 1 : 0));
			// Структура проверка статистики
			struct stat info{};
			// Получаем права существующей цели до создания временного файла
			const int32_t status = ::stat(target.c_str(), &info);
			// Если цель недоступна по причине, отличной от её отсутствия
			if((status != 0) && (errno != ENOENT)){
				// Сообщаем об отказе проверки прав цели
				log::print("Target file \"%s\" could not be inspected", log::flag_t::CRITICAL, target.c_str());
				// Выводим отсутствие открытого файла
				return nullptr;
			}
			// Счётчик разводит имена параллельных вызовов внутри процесса
			static atomic_uint64_t sequence{0};
			/**
			 * Повторяем создание при занятом имени, не открывая существующие файлы и ссылки
			 */
			for(uint32_t attempt = 0; attempt < 128; attempt++){
				// Формируем имя рядом с целевым файлом
				string candidate = fmk::format("%s.awh-tmp.%u.%llu", directory.c_str(), ::getpid(), sequence.fetch_add(1, memory_order_relaxed));
				// Существующую цель сначала защищаем правами 0600, новой оставляем прежний режим
				result->set(::open(candidate.c_str(), (O_RDWR | O_CREAT | O_EXCL), (status == 0 ? 0600 : 0644)));
				// Если исключительное создание выполнено
				if(result->valid()){
					// Если необходимо перенести права существующего обычного файла
					if((status == 0) && S_ISREG(info.st_mode) && (::fchmod(* result, (info.st_mode & 0777)) != 0)){
						// Закрываем дескриптор перед удалением созданного файла
						result.reset();
						// Удаляем только файл, созданный этим вызовом
						static_cast <void> (::unlink(candidate.c_str()));
						// Сообщаем об отказе переноса прав
						log::print("Temporary file for \"%s\" could not retain access bits", log::flag_t::CRITICAL, target.c_str());
						// Выводим отсутствие открытого файла
						return nullptr;
					}
					// Передаём имя без выделения памяти после открытия файла
					address.swap(candidate);
					// Выводим открытый объект
					return result;
				}
				// Если отказ не связан с занятым именем
				if(errno != EEXIST)
					// Прекращаем попытки создания
					break;
			}
		#endif
		// Сообщаем об отказе исключительного создания
		log::print("Temporary file for \"%s\" could not be created", log::flag_t::CRITICAL, target.c_str());
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		// Сбрасываем адрес результата
		address.clear();
		// Выводим описание ошибки
		log::print("%s", log::flag_t::CRITICAL, error.what());
	}
	// Выводим отсутствие открытого файла
	return nullptr;
}
/**
 * @brief Функция усечения файла до заданной длины
 *
 * @param filename путь к файлу который необходимо усечь
 * @param length   длина, до какой усекается файл
 * @param handle   внешний объект файла, если необходима поддержка пакетной обработки
 * @return         признак того, что усечение выполнено
 *
 */
bool awh::fs::truncate(string_view filename, const uint64_t length, const handle_file_t & handle) noexcept {
	// Результат работы функции
	bool result = false;
	// Если адрес файла передан
	if(!filename.empty()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			/**
			 * @brief Свой объект файла
			 *
			 * @note Заводится он всегда, но в дело идёт ЛИШЬ когда внешний объект не передан.
			 *       Так путь работы выходит один на оба случая, а закрытие описателя остаётся
			 *       делом самого объекта
			 *
			 */
			HandleFile local;
			// Объект файла, которым идёт работа
			HandleFile & file = (handle != nullptr ? (* handle) : local);
			/**
			 * Выполняем извлечение актуального значения адреса
			 *
			 * @note Извлекается он ЛИШЬ когда объект файла ещё не заведён: адрес идёт только
			 *       в открытие, а при уже открытом описателе не нужен вовсе
			 *
			 */
			const string address = (!file.valid() ? fullpath(filename, true) : string());
			// Если объект файла заведён либо адрес получен правильный
			if(file.valid() || !address.empty()){
				/**
				 * Для операционной системы MS Windows
				 */
				#if defined(_WIN32) || defined(_WIN64)
					// Если объект файла ещё не заведён
					if(!file.valid())
						/**
						 * @brief Открываем файл на чтение и запись, заводя отсутствующий
						 *
						 * @note Признак `OPEN_ALWAYS` заводит отсутствующий файл и оставляет
						 *       существующий как есть: усечение до нуля обязано и заводить
						 *       пустой файл, а `CREATE_ALWAYS` усекал бы и то, что усекать
						 *       не велено
						 *
						 */
						file.set(::CreateFileW(__awh_longpath__(fmk::convert(address)).c_str(), (GENERIC_READ | GENERIC_WRITE), (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE), nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
					// Если файл открыт нормально
					if(file.valid()){
						// Создаём объект большого числа
						LARGE_INTEGER li;
						// Устанавливаем длину, до какой усекается файл
						li.QuadPart = static_cast <LONGLONG> (length);
						/**
						 * Выполняем установку позиции и усечение файла по ней
						 *
						 * @note Разделения на усечение и наращивание у MS Windows нет:
						 *       `SetEndOfFile` кладёт конец файла туда, где стоит позиция,
						 *       в обе стороны
						 *
						 */
						result = ((::SetFilePointerEx(file, li, nullptr, FILE_BEGIN) != FALSE) && (::SetEndOfFile(file) != FALSE));
						// Если усечение отвечено отказом
						if(!result){
							// Создаём буфер сообщения ошибки
							wchar_t message[0xFF] = {0};
							// Выполняем формирование текста ошибки
							::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug(L"%ls", __PRETTY_FUNCTION__, {filename, length}, log::flag_t::CRITICAL, message);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print(L"%ls", log::flag_t::CRITICAL, message);
							#endif
						}
					/**
					 * Если открыть файл не удалось
					 */
					} else {
						// Создаём буфер сообщения ошибки
						wchar_t message[0xFF] = {0};
						// Выполняем формирование текста ошибки
						::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug(L"%ls", __PRETTY_FUNCTION__, {filename, length}, log::flag_t::CRITICAL, message);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print(L"%ls", log::flag_t::CRITICAL, message);
						#endif
					}
				/**
				 * Для операционной системы не являющейся MS Windows
				 */
				#else
					// Если объект файла ещё не заведён
					if(!file.valid())
						/**
						 * @brief Открываем файл на запись, заводя отсутствующий
						 *
						 * @note Ход этот равен `OPEN_ALWAYS` у ветви MS Windows: отсутствующий
						 *       файл заводится, существующий открывается КАК ЕСТЬ. Признак
						 *       `O_TRUNC` здесь негоден - он усекал бы и тогда, когда велено
						 *       усечь до длины ненулевой
						 *
						 */
						file.set(::open(address.c_str(), O_WRONLY | O_CREAT, 0644));
					// Если файл открыт нормально
					if(file.valid()){
						// Выполняем усечение файла до заданной длины
						result = (::ftruncate(file, static_cast <off_t> (length)) == 0);
						// Если усечение отвечено отказом
						if(!result){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("%s", __PRETTY_FUNCTION__, {filename, length}, log::flag_t::CRITICAL, ::strerror(errno));
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
							#endif
						}
					/**
					 * Если открыть файл не удалось
					 */
					} else {
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("%s", __PRETTY_FUNCTION__, {filename, length}, log::flag_t::CRITICAL, ::strerror(errno));
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
						#endif
					}
				#endif
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {filename, length}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
	// Выводим результат
	return result;
}
/**
 * @brief Функция сброса записанного из ядра на носитель
 *
 * @param filename путь к файлу который необходимо сбросить на носитель
 * @param durable  признак доведения записанного до носителя, а не до накопителя
 * @param handle   внешний объект файла, если необходима поддержка пакетной обработки
 * @return         признак того, что сброс выполнен
 *
 */
bool awh::fs::flush(string_view filename, [[maybe_unused]] const bool durable, const handle_file_t & handle) noexcept {
	// Результат работы функции
	bool result = false;
	// Если адрес файла передан
	if(!filename.empty()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			/**
			 * @brief Свой объект файла
			 *
			 * @note Заводится он всегда, но в дело идёт ЛИШЬ когда внешний объект не передан.
			 *       Сброс своего объекта смысла почти не имеет - записанное чужим описателем
			 *       он не доведёт, - но отказом это не считается: файл открывается заново и
			 *       сбрасывается как есть
			 *
			 */
			HandleFile local;
			// Объект файла, которым идёт работа
			HandleFile & file = (handle != nullptr ? (* handle) : local);
			/**
			 * Выполняем извлечение актуального значения адреса
			 *
			 * @note Извлекается он ЛИШЬ когда объект файла ещё не заведён: адрес идёт только
			 *       в открытие, а при уже открытом описателе не нужен вовсе
			 *
			 */
			const string address = (!file.valid() ? fullpath(filename, true) : "");
			// Если объект файла заведён либо адрес получен правильный
			if(file.valid() || !address.empty()){
				/**
				 * Для операционной системы MS Windows
				 */
				#if defined(_WIN32) || defined(_WIN64)
					// Если объект файла ещё не заведён
					if(!file.valid())
						/**
						 * @brief Открываем файл на запись
						 *
						 * @note Сброс требует права записи: описатель, открытый на одно лишь
						 *       чтение, `FlushFileBuffers` отвергает отказом ERROR_ACCESS_DENIED
						 *
						 */
						file.set(::CreateFileW(__awh_longpath__(fmk::convert(address)).c_str(), GENERIC_WRITE, (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE), nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
					// Если файл открыт нормально
					if(file.valid()){
						/**
						 * Выполняем сброс записанного из ядра на носитель
						 *
						 * @note Разделения на данные и сведения о файле у MS Windows нет:
						 *       `FlushFileBuffers` сбрасывает и то, и другое, оттого признак
						 *       `durable` здесь ничего не меняет
						 *
						 */
						result = (::FlushFileBuffers(file) != FALSE);
						// Если сброс отвечен отказом
						if(!result){
							/**
							 * Если отказ настоящий
							 *
							 * @note Так отвечают канал и устройство посимвольное: сбрасывать
							 *       у них нечего, и запись от того мимо файла не ушла
							 *
							 */
							if(!(result = (::GetLastError() == ERROR_INVALID_FUNCTION))){
								// Создаём буфер сообщения ошибки
								wchar_t message[0xFF] = {0};
								// Выполняем формирование текста ошибки
								::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug(L"%ls", __PRETTY_FUNCTION__, {filename, durable}, log::flag_t::CRITICAL, message);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print(L"%ls", log::flag_t::CRITICAL, message);
								#endif
							}
						}
					/**
					 * Если открыть файл не удалось
					 */
					} else {
						// Создаём буфер сообщения ошибки
						wchar_t message[0xFF] = {0};
						// Выполняем формирование текста ошибки
						::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug(L"%ls", __PRETTY_FUNCTION__, {filename, durable}, log::flag_t::CRITICAL, message);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print(L"%ls", log::flag_t::CRITICAL, message);
						#endif
					}
				/**
				 * Для операционной системы не являющейся MS Windows
				 */
				#else
					// Если объект файла ещё не заведён
					if(!file.valid())
						/**
						 * @brief Открываем файл на запись
						 *
						 * @note Сброс требует права записи: описатель, открытый на одно лишь
						 *       чтение, отвечает отказом `EBADF` у ряда систем
						 *
						 */
						file.set(::open(address.c_str(), O_WRONLY));
					// Если файл открыт нормально
					if(file.valid()){
						/**
						 * Если целевая платформа является macOS
						 *
						 * @details `fsync` там выносит записанное из ядра в НАКОПИТЕЛЬ, но опустошить
						 *          вместилище самого накопителя не велит, и обрыв питания записанное
						 *          теряет. Доводит до пластины лишь `F_FULLFSYNC`, и заведён он ровно для этого.
						 *
						 * @note Отказ `F_FULLFSYNC` откатывается к `fsync`, а не объявляется отказом:
						 *       управление им держит не всякая файловая система
						 *
						 */
						#if defined(__APPLE__)
							// Выполняем сброс записанного из ядра на носитель
							const int32_t flushed = (durable ?
								((::fcntl(file, F_FULLFSYNC, 0) == -1) ? ::fsync(file) : 0) :
								::fsync(file)
							);
						/**
						 * Если целевая платформа держит сброс одних лишь данных
						 *
						 * @note `fdatasync` не сбрасывает сведений о файле, если размер его не менялся,
						 *       и тем обходится дешевле. Долговечности он не обещает, оттого стоит
						 *       ЛИШЬ под снятым признаком `durable`
						 *
						 */
						#elif defined(_POSIX_SYNCHRONIZED_IO) && (_POSIX_SYNCHRONIZED_IO > 0)
							// Выполняем сброс записанного из ядра на носитель
							const int32_t flushed = (durable ? ::fsync(file) : ::fdatasync(file));
						/**
						 * Для прочих операционных систем
						 */
						#else
							// Выполняем сброс записанного из ядра на носитель
							const int32_t flushed = ::fsync(file);
						#endif
						// Выполняем проверку исхода сброса
						result = (flushed == 0);
						// Если сброс отвечен отказом
						if(!result){
							/**
							 * Если отказ настоящий
							 *
							 * @note Так отвечают канал и устройство посимвольное: сбрасывать
							 *       у них нечего, и запись от того мимо файла не ушла
							 *
							 */
							if(!(result = (errno == EINVAL))){
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("%s", __PRETTY_FUNCTION__, {filename, durable}, log::flag_t::CRITICAL, ::strerror(errno));
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
								#endif
							}
						}
					/**
					 * Если открыть файл не удалось
					 */
					} else {
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("%s", __PRETTY_FUNCTION__, {filename, durable}, log::flag_t::CRITICAL, ::strerror(errno));
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
						#endif
					}
				#endif
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {filename, durable}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
	// Выводим результат
	return result;
}
/**
 * @brief Шаблон функции добавления в файл бинарных данных
 *
 * @tparam T тип буфера данных
 *
 */
template <typename T>
/**
 * @brief Функция добавления в файл бинарных данных
 *
 * @param filename путь к файлу в который необходимо выполнить запись
 * @param buffer   бинарный буфер который необходимо записать в файл
 * @param handle   внешний объект файла, если необходима поддержка пакетной обработки
 * @return         признак того, легли ли данные в файл
 *
 */
bool awh::fs::append(string_view filename, const T & buffer, const handle_file_t & handle) noexcept {
	// Если буфер данных передан
	if(!filename.empty()){
		// Если тип буфера является строкой
		if constexpr (is_same_v <T, string>)
			// Выводим признак того, легли ли данные в файл
			return append(filename, buffer.data(), buffer.size(), handle);
		// Если тип буфера является строкой символов
		else if constexpr (is_same_v <T, wstring>) {
			// Выполняем конвертацию строки
			const string & data = fmk::convert(buffer);
			// Выводим признак того, легли ли данные в файл
			return append(filename, data.c_str(), data.size(), handle);
		// Если тип буфера является вектором символов
		} else if constexpr (is_same_v <T, vector <char>>)
			// Выводим признак того, легли ли данные в файл
			return append(filename, buffer.data(), buffer.size(), handle);
		// Если тип буфера является вектором байтов
		else if constexpr (is_same_v <T, vector <uint8_t>>)
			// Выводим признак того, легли ли данные в файл
			return append(filename, buffer.data(), buffer.size(), handle);
	}
	/**
	 * Выводим отказ
	 *
	 * @note Сюда управление доходит ЛИШЬ когда доводы работу не прошли: адрес пуст
	 *       либо буфер пуст. Записи не было вовсе, и отвечать успехом здесь нельзя
	 *
	 */
	return false;
}
/**
 * @brief Явный специализированный шаблон метода добавления строки в текстовый файл
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::fs::append(string_view, const string &, const handle_file_t &) noexcept;
/**
 * @brief Явный специализированный шаблон метода добавления строки wide символов в текстовый файл
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::fs::append(string_view, const wstring &, const handle_file_t &) noexcept;
/**
 * @brief Явный специализированный шаблон метода добавления буфера символов в текстовый файл
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::fs::append(string_view, const vector <char> &, const handle_file_t &) noexcept;
/**
 * @brief Явный специализированный шаблон метода добавления буфера байтов в файл бинарных данных
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::fs::append(string_view, const vector <uint8_t> &, const handle_file_t &) noexcept;
/**
 * @brief Функция добавления в файл бинарных данных
 *
 * @param filename путь к файлу в который необходимо выполнить запись
 * @param buffer   бинарный буфер который необходимо записать в файл
 * @param handle   внешний объект файла, если необходима поддержка пакетной обработки
 * @return         признак того, легли ли данные в файл
 *
 */
bool awh::fs::append(string_view filename, const char * buffer, const handle_file_t & handle) noexcept {
	// Если буфер данных передан
	if(!filename.empty() && (buffer != nullptr) && ((* buffer) != '\0'))
		// Выводим признак того, легли ли данные в файл
		return append(filename, buffer, ::strlen(buffer), handle);
	/**
	 * Выводим отказ
	 *
	 * @note Сюда управление доходит ЛИШЬ когда доводы работу не прошли: адрес пуст
	 *       либо буфер пуст. Записи не было вовсе, и отвечать успехом здесь нельзя
	 *
	 */
	return false;
}
/**
 * @brief Функция добавления в файл бинарных данных
 *
 * @param filename путь к файлу в который необходимо выполнить запись
 * @param buffer   бинарный буфер который необходимо записать в файл
 * @param handle   внешний объект файла, если необходима поддержка пакетной обработки
 * @return         признак того, легли ли данные в файл
 *
 */
bool awh::fs::append(string_view filename, const wchar_t * buffer, const handle_file_t & handle) noexcept {
	// Если буфер данных передан
	if(!filename.empty() && (buffer != nullptr) && ((* buffer) != L'\0')){
		// Выполняем конвертацию строки
		const string & data = fmk::convert(buffer);
		// Выводим признак того, легли ли данные в файл
		return append(filename, data.c_str(), data.size(), handle);
	}
	/**
	 * Выводим отказ
	 *
	 * @note Сюда управление доходит ЛИШЬ когда доводы работу не прошли: адрес пуст
	 *       либо буфер пуст. Записи не было вовсе, и отвечать успехом здесь нельзя
	 *
	 */
	return false;
}
/**
 * @brief Функция добавления в файл бинарных данных
 *
 * @param filename путь к файлу в который необходимо выполнить запись
 * @param buffer   бинарный буфер который необходимо записать в файл
 * @param size     размер бинарного буфера для записи в файл
 * @param handle   внешний объект файла, если необходима поддержка пакетной обработки
 * @return         признак того, легли ли данные в файл
 *
 */
bool awh::fs::append(string_view filename, const void * buffer, const size_t size, const handle_file_t & handle) noexcept {
	// Результат работы функции
	bool result = false;
	// Если параметры для записи переданы
	if(!filename.empty() && (buffer != nullptr) && (size > 0)){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			/**
			 * @brief Свой объект файла
			 *
			 * @note Заводится он всегда, но в дело идёт ЛИШЬ когда внешний объект не передан.
			 *       Так путь работы выходит один на оба случая, а закрытие описателя остаётся
			 *       делом самого объекта: свой гибнет с концом области видимости, внешний -
			 *       вместе с умным указателем у того, кто его завёл
			 *
			 */
			HandleFile local;
			// Объект файла, которым идёт работа
			HandleFile & file = (handle != nullptr ? (* handle) : local);
			/**
			 * Выполняем извлечение актуального значения адреса
			 *
			 * @note Извлекается он ЛИШЬ когда объект файла ещё не заведён: адрес идёт только
			 *       в открытие, а при уже открытом описателе не нужен вовсе. Разбор пути стоит
			 *       перехода в ядро (`realpath` под POSIX, `GetFullPathName` под MS Windows),
			 *       и при потоковой работе мелкими долями плата эта ложилась бы на всякую долю
			 *
			 */
			const string address = (!file.valid() ? fullpath(filename, true) : "");
			// Если объект файла заведён либо адрес получен правильный
			if(file.valid() || (!address.empty())){
				/**
				 * Для операционной системы MS Windows
				 */
				#if defined(_WIN32) || defined(_WIN64)
					// Если объект файла ещё не заведён
					if(!file.valid())
						/**
						 * @brief Инициализируем новый объект файла
						 *
						 * @note Дозволяется и запись, и удаление, а не одно лишь чтение: файл вправе
						 *       держать открытым кто-то ещё - движок наблюдения за файловой системой
						 *       держит его именно так, - и обращение с одним лишь дозволением чтения
						 *       отвечало бы отказом ERROR_SHARING_VIOLATION. Отказ этот молчаливый:
						 *       дозапись уходила бы мимо файла, а размер выдавался бы нулевым
						 *
						 */
						file.set(::CreateFileW(__awh_longpath__(fmk::convert(address)).c_str(), FILE_APPEND_DATA, (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE), nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
					// Если файл открыт нормально
					if(file.valid()){
						// Число октетов, легших в файл
						DWORD written = 0;
						/**
						 * Выполняем добавление данных в файл
						 *
						 * @note Успехом считается ЛИШЬ запись всего буфера: `WriteFile` вправе
						 *       лечь частью, и частичная запись это тот же отказ - хвост буфера
						 *       до файла не дошёл
						 *
						 */
						result = ((::WriteFile(file, static_cast <LPCVOID> (buffer), static_cast <DWORD> (size), &written, nullptr) != FALSE) && (static_cast <size_t> (written) == size));
					}
					/**
					 * Если открыть файл не удалось
					 *
					 * @note Отказ этот обязан быть слышен: дозапись, ушедшая мимо файла,
					 *       ничем себя иначе не выдаёт - вызывающий об отказе не узнаёт
					 *       вовсе, а файл остаётся прежним
					 *
					 */
					else {
						// Создаём буфер сообщения ошибки
						wchar_t message[0xFF] = {0};
						// Выполняем формирование текста ошибки
						::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug(L"%ls", __PRETTY_FUNCTION__, {filename, buffer, size}, log::flag_t::CRITICAL, message);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print(L"%ls", log::flag_t::CRITICAL, message);
						#endif
					}
				/**
				 * Для операционной системы не являющейся MS Windows
				 */
				#else
					// Если объект файла ещё не заведён
					if(!file.valid())
						/**
						 * Выполняем открытие файла на дозапись
						 *
						 * @note Ход этот равен `FILE_APPEND_DATA` с `OPEN_ALWAYS` у ветви Windows: отсутствующий
						 *       файл заводится, существующий открывается как есть, а всякая запись ложится в конец
						 *       файла ядром, минуя текущую позицию. Свойство это принадлежит самому описателю,
						 *       оттого при пакетной обработке внешним объектом файла дозапись остаётся дозаписью
						 *       и после любого стороннего смещения позиции
						 *
						 */
						file.set(::open(address.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644));
					/**
					 * Если файл открыть не удалось
					 *
					 * @note Отказ этот обязан быть слышен: дозапись, ушедшая мимо файла,
					 *       ничем себя иначе не выдаёт - вызывающий об отказе не узнаёт
					 *       вовсе, а файл остаётся прежним
					 *
					 */
					if(!file.valid()){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("%s", __PRETTY_FUNCTION__, {filename, buffer, size}, log::flag_t::CRITICAL, ::strerror(errno));
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
						#endif
					// Если файл открыт нормально
					} else {
						// Количество записанных байт и результат очередной подачи
						ssize_t written = 0, part = 0;
						/**
						 * Выполняем добавление данных в файл по частям
						 *
						 * @note Системный вызов вправе прерваться сигналом до записи чего-либо
						 *       (EINTR) либо записать лишь часть данных: обе подачи повторяются до
						 *       полного размещения буфера либо подлинного отказа. Успехом считается
						 *       запись всего буфера - хвост обязан дойти до файла
						 *
						 */
						while(written < static_cast <ssize_t> (size)){
							// Выполняем запись остатка буфера
							part = ::write(file, static_cast <const char *> (buffer) + written, static_cast <size_t> (static_cast <ssize_t> (size) - written));
							// Если подача прервана сигналом до записи чего-либо, повторяем её
							if((part < 0) && (errno == EINTR))
								// Переходим к повторной подаче
								continue;
							// Если подача не выполнена либо ничего не записала
							if(part <= 0)
								// Выходим из цикла: подлинный отказ
								break;
							// Учитываем записанную часть
							written += part;
						}
						// Успехом считается запись всего буфера
						result = (written == static_cast <ssize_t> (size));
						// Если добавление данных в файл отвечена отказом
						if(!result){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("%s", __PRETTY_FUNCTION__, {filename, buffer, size}, log::flag_t::CRITICAL, ::strerror(errno));
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
							#endif
						}
					}
				#endif
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const ios_base::failure & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {filename, buffer, size}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {filename, buffer, size}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
	// Выводим результат
	return result;
}
/**
 * @brief Шаблон функции чтения данных из файла
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Функция чтения данных из файла
 *
 * @param filename путь к файлу для чтения
 * @param seek     тип смещения в файле
 * @param offset   смещение в файле
 * @param handle   внешний объект файла, если необходима поддержка пакетной обработки
 * @return         бинарный буфер с прочитанными данными
 *
 */
auto awh::fs::read(string_view filename, const seek_t seek, const size_t offset, const handle_file_t & handle) noexcept -> T {
	// Переменная результата
	T result;
	// Если буфер данных передан
	if(!filename.empty())
		// Выполняем чтение данных из файла
		awh::fs::read(filename, result, seek, offset, handle);
	// Возвращаем результат
	return result;
}
/**
 * @brief Явный специализированный шаблон метода чтения данных из файла в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::fs::read(string_view, const seek_t, const size_t, const handle_file_t &) noexcept;
/**
 * @brief Явный специализированный шаблон метода чтения данных из файла в буфер символов
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::fs::read(string_view, const seek_t, const size_t, const handle_file_t &) noexcept;
/**
 * @brief Явный специализированный шаблон метода чтения данных из файла в буфер бинарных данных
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::fs::read(string_view, const seek_t, const size_t, const handle_file_t &) noexcept;
/**
 * @brief Шаблон функции чтения данных из файла
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Функция чтения данных из файла
 *
 * @param filename путь к файлу для чтения
 * @param result   контейнер куда следует положить результат
 * @param seek     тип смещения в файле
 * @param offset   смещение в файле
 * @param handle   внешний объект файла, если необходима поддержка пакетной обработки
 *
 */
void awh::fs::read(string_view filename, T & result, const seek_t seek, const size_t offset, const handle_file_t & handle) noexcept {
	// Если путь к файлу указан и он существует
	if(!filename.empty()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			/**
			 * @brief Свой объект файла
			 *
			 * @note Заводится он всегда, но в дело идёт ЛИШЬ когда внешний объект не передан.
			 *       Так путь работы выходит один на оба случая, а закрытие описателя остаётся
			 *       делом самого объекта: свой гибнет с концом области видимости, внешний -
			 *       вместе с умным указателем у того, кто его завёл
			 *
			 */
			HandleFile local;
			// Объект файла, которым идёт работа
			HandleFile & file = (handle != nullptr ? (* handle) : local);
			/**
			 * Выполняем извлечение актуального значения адреса
			 *
			 * @note Извлекается он ЛИШЬ когда объект файла ещё не заведён: адрес идёт только
			 *       в открытие, а при уже открытом описателе не нужен вовсе. Разбор пути стоит
			 *       перехода в ядро (`realpath` под POSIX, `GetFullPathName` под MS Windows),
			 *       и при потоковой работе мелкими долями плата эта ложилась бы на всякую долю
			 *
			 */
			const string address = (!file.valid() ? fullpath(filename, true) : "");
			// Если объект файла заведён либо адрес получен правильный
			if(file.valid() || (!address.empty() && (type(address) == type_t::FILE))){
				/**
				 * Для операционной системы MS Windows
				 */
				#if defined(_WIN32) || defined(_WIN64)
					// Если объект файла ещё не заведён
					if(!file.valid())
						/**
						 * @brief Инициализируем новый объект файла
						 *
						 * @note Дозволяется и запись, и удаление, а не одно лишь чтение: файл вправе
						 *       держать открытым кто-то ещё - движок наблюдения за файловой системой
						 *       держит его именно так, - и обращение с одним лишь дозволением чтения
						 *       отвечало бы отказом ERROR_SHARING_VIOLATION. Отказ этот молчаливый:
						 *       дозапись уходила бы мимо файла, а размер выдавался бы нулевым
						 *
						 */
						file.set(::CreateFileW(__awh_longpath__(fmk::convert(address)).c_str(), GENERIC_READ, (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE), nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
					// Если файл открыт нормально
					if(file.valid()){
						// Создаём объект большого числа
						LARGE_INTEGER li;
						// Устанавливаем начальное значение позиции
						li.QuadPart = static_cast <LONGLONG> (offset);
						/**
						 * Определяем тип смещения в файле события
						 */
						switch(static_cast <uint8_t> (seek)){
							// Если смещение от начала файла
							case static_cast <uint8_t> (seek_t::BEGIN):
								// Выполняем установку позиции в файле
								li.LowPart = ::SetFilePointer(file, li.LowPart, &li.HighPart, FILE_BEGIN);
							break;
							// Если смещение от текущей позиции в файле
							case static_cast <uint8_t> (seek_t::CURRENT):
								// Выполняем установку позиции в файле
								li.LowPart = ::SetFilePointer(file, li.LowPart, &li.HighPart, FILE_CURRENT);
							break;
							// Если смещение от конца файла
							case static_cast <uint8_t> (seek_t::END): {
								// Полный размер файла
								LARGE_INTEGER total;
								// Смещение от конца отсчитывается назад, как у POSIX: читаются последние offset байт
								if(::GetFileSizeEx(file, &total)){
									// Вычисляем позицию от начала файла
									li.QuadPart = ((static_cast <LONGLONG> (offset) < total.QuadPart) ? (total.QuadPart - static_cast <LONGLONG> (offset)) : 0);
									// Выполняем установку позиции в файле
									li.LowPart = ::SetFilePointer(file, li.LowPart, &li.HighPart, FILE_BEGIN);
								// Размер файла получить не удалось
								} else li.QuadPart = -1;
							} break;
							// Если тип смещения не определён
							default: li.LowPart = 0;
						}
						// Если мы получили ошибку установки позиции
						if((li.LowPart == INVALID_SET_FILE_POINTER) && (::GetLastError() != NO_ERROR))
							// Сбрасываем значение установленной позиции
							li.QuadPart = -1;
						// Если позиция установлена успешно
						if(li.QuadPart > -1){
							// Объект для хранения полного размера файла
							LARGE_INTEGER fileSize;
							// Если размер файла получить не удалось либо смещение находится за пределами файла
							if(!::GetFileSizeEx(file, &fileSize) || (li.QuadPart >= fileSize.QuadPart))
								// Выходим из метода (дескриптор будет закрыт автоматически)
								return;
							// Определяем размер читаемых данных (от установленной позиции до конца файла)
							size_t size = static_cast <size_t> (fileSize.QuadPart - li.QuadPart);
							// Если объект результата пустой
							if(result.empty())
								// Устанавливаем размер буфера
								result.resize(size);
							// Если объект результата уже задан — читаем min(размер буфера, size)
							else size = ::min(size, result.size());
							// Выполняем чтение из файла в буфер данные
							// Количество прочитанных байт
							size_t done = 0;
							// Результат чтения
							bool ok = true;
							/**
							 * Выполняем чтение из файла в буфер частями: ReadFile читает не более DWORD байт за вызов
							 * и вправе вернуть меньше запрошенного
							 */
							while(done < size){
								// Количество байт прочитанных за вызов
								DWORD bytes = 0;
								// Размер читаемой части
								const DWORD part = static_cast <DWORD> (::min <size_t> ((size - done), static_cast <size_t> (0x7FFFFFFF)));
								// Если часть не прочитана либо достигнут конец файла
								if(!(ok = (::ReadFile(file, static_cast <LPVOID> (&result[done]), part, &bytes, nullptr) != FALSE)) || (bytes == 0))
									// Выходим из цикла
									break;
								// Увеличиваем количество прочитанных байт
								done += static_cast <size_t> (bytes);
							}
							// Если файл прочитан не полностью
							if(!ok || (done < size)){
								/**
								 * Выполняем очистку буфера результата
								 *
								 * @note Отказ чтения обязан оставлять ПУСТО, а не размеченный нулями
								 *       буфер: вид возврата у работы пуст, и отличить прочитанное от
								 *       неудавшегося вызывающий может лишь по пустоте результата
								 *
								 */
								result.clear();
								// Создаём буфер сообщения ошибки
								wchar_t message[0xFF] = {0};
								// Выполняем формирование текста ошибки
								::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug(L"%ls", __PRETTY_FUNCTION__, {filename, static_cast <uint16_t> (seek), result.size(), offset}, log::flag_t::CRITICAL, message);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print(L"%ls", log::flag_t::CRITICAL, message);
								#endif
							}
						}
					}
				/**
				 * Для операционной системы не являющейся MS Windows
				 */
				#else
					// Структура статистики файла
					struct stat info{};
					// Если объект файла ещё не заведён
					if(!file.valid())
						// Создаём объект файлового дескриптора
						file.set(::open(address.c_str(), O_RDONLY));
					// Если файл не открыт
					if(!file.valid()){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("%s", __PRETTY_FUNCTION__, {filename, static_cast <uint16_t> (seek), result.size(), offset}, log::flag_t::CRITICAL, ::strerror(errno));
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
						#endif
					// Если файл открыт удачно
					} else if(::fstat(file, &info) < 0) {
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("%s", __PRETTY_FUNCTION__, {filename, static_cast <uint16_t> (seek), result.size(), offset}, log::flag_t::CRITICAL, ::strerror(errno));
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
						#endif
					// Если размер файла изменился
					} else if(static_cast <size_t> (info.st_size) > offset) {
						// Позиция в файле
						off_t position = 0;
						/**
						 * Определяем тип смещения в файле события
						 */
						switch(static_cast <uint8_t> (seek)){
							// Если смещение от начала файла
							case static_cast <uint8_t> (seek_t::BEGIN):
								// Выполняем расчёт смещения в файле
								position = static_cast <off_t> (offset);
							break;
							// Если смещение от конца файла
							case static_cast <uint8_t> (seek_t::END):
								// Выполняем расчёт смещения в файле
								position = (static_cast <off_t> (info.st_size) - static_cast <off_t> (offset));
							break;
						}
						// Проверяем границы
						if(position < 0)
							// Устанавливаем позицию в начало файла
							position = 0;
						// Если позиция выше размера файла
						if(position >= static_cast <off_t> (info.st_size))
							// Выходим из метода
							return;
						// Определяем размер читаемых данных
						size_t size = (static_cast <size_t> (info.st_size) - static_cast <size_t> (position));
						// Если объект результата пустой
						if(result.empty())
							// Устанавливаем размер буфера
							result.resize(size);
						// Если объект результата уже задан — читаем min(размер буфера, size)
						else size = ::min(size, result.size());
						// Результат чтения
						ssize_t bytes = 0;
						/**
						 * Повторяем чтение при прерывании сигналом: прерывание до чтения чего-либо не отказывает операцию
						 */
						do {
							// Читаем данные из файла в буфер
							bytes = ::pread(file, &result[0], size, position);
						/**
						 * Если чтение прервано сигналом, повторяем попытку
						 */
						} while((bytes < 0) && (errno == EINTR));
						// Если данные прочитаны не целиком (короткое чтение означает усечение файла)
						if(bytes != static_cast <ssize_t> (size)){
							/**
							 * Выполняем очистку буфера результата
							 *
							 * @note Отказ чтения обязан оставлять ПУСТО, а не размеченный нулями
							 *       буфер: вид возврата у работы пуст, и отличить прочитанное от
							 *       неудавшегося вызывающий может лишь по пустоте результата
							 *
							 */
							result.clear();
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("%s", __PRETTY_FUNCTION__, {filename, static_cast <uint16_t> (seek), result.size(), offset}, log::flag_t::CRITICAL, ::strerror(errno));
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем в лог сообщение что прочитать файл не удалось
								log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
							#endif
						}
					}
				#endif
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const ios_base::failure & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {filename, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {filename, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
}
/**
 * @brief Явный специализированный шаблон метода чтения данных из файла в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ void awh::fs::read(string_view, string &, const seek_t, const size_t, const handle_file_t &) noexcept;
/**
 * @brief Явный специализированный шаблон метода чтения данных из файла в буфер символов
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ void awh::fs::read(string_view, vector <char> &, const seek_t, const size_t, const handle_file_t &) noexcept;
/**
 * @brief Явный специализированный шаблон метода чтения данных из файла в буфер бинарных данных
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ void awh::fs::read(string_view, vector <uint8_t> &, const seek_t, const size_t, const handle_file_t &) noexcept;
/**
 * @brief Функция рекурсивного чтения больших файлов блоками с обратным вызовом
 *
 * @param filename путь к файлу для чтения
 * @param size     размер блока для чтения
 * @param callback функция обратного вызова для обработки прочитанных данных (возвращает true для продолжения чтения и false для остановки)
 * @param offset   смещение в файле с которого следует начать чтение
 * @param handle   внешний объект файла, если необходима поддержка пакетной обработки
 *
 */
void awh::fs::read(string_view filename, const size_t size, const function <bool (const void * buffer, const size_t size, const size_t offset, const size_t left)> & callback, const size_t offset, const handle_file_t & handle) noexcept {
	// Если буфер данных передан
	if(!filename.empty() && (size > 0) && (callback != nullptr)){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			/**
			 * @brief Свой объект файла
			 *
			 * @note Заводится он всегда, но в дело идёт ЛИШЬ когда внешний объект не передан.
			 *       Так путь работы выходит один на оба случая, а закрытие описателя остаётся
			 *       делом самого объекта: свой гибнет с концом области видимости, внешний -
			 *       вместе с умным указателем у того, кто его завёл
			 *
			 */
			HandleFile local;
			// Объект файла, которым идёт работа
			HandleFile & file = (handle != nullptr ? (* handle) : local);
			/**
			 * Выполняем извлечение актуального значения адреса
			 *
			 * @note Извлекается он ЛИШЬ когда объект файла ещё не заведён: адрес идёт только
			 *       в открытие, а при уже открытом описателе не нужен вовсе. Разбор пути стоит
			 *       перехода в ядро (`realpath` под POSIX, `GetFullPathName` под MS Windows),
			 *       и при потоковой работе мелкими долями плата эта ложилась бы на всякую долю
			 *
			 */
			const string address = (!file.valid() ? fullpath(filename, true) : "");
			// Если объект файла заведён либо адрес получен правильный
			if(file.valid() || (!address.empty() && (type(address) == type_t::FILE))){
				/**
				 * Для операционной системы MS Windows
				 */
				#if defined(_WIN32) || defined(_WIN64)
					// Если объект файла ещё не заведён
					if(!file.valid())
						/**
						 * @brief Инициализируем новый объект файла
						 *
						 * @note Дозволяется и запись, и удаление, а не одно лишь чтение: файл вправе
						 *       держать открытым кто-то ещё - движок наблюдения за файловой системой
						 *       держит его именно так, - и обращение с одним лишь дозволением чтения
						 *       отвечало бы отказом ERROR_SHARING_VIOLATION. Отказ этот молчаливый:
						 *       дозапись уходила бы мимо файла, а размер выдавался бы нулевым
						 *
						 */
						file.set(::CreateFileW(__awh_longpath__(fmk::convert(address)).c_str(), GENERIC_READ, (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE), nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
					// Если файл открыт нормально
					if(file.valid()){
						// Объект для хранения полного размера файла
						LARGE_INTEGER fileSize;
						// Если размер файла получить не удалось
						if(!::GetFileSizeEx(file, &fileSize)){
							// Создаём буфер сообщения ошибки
							wchar_t message[0xFF] = {0};
							// Выполняем формирование текста ошибки
							::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug(L"%ls", __PRETTY_FUNCTION__, {filename, size, offset}, log::flag_t::CRITICAL, message);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print(L"%ls", log::flag_t::CRITICAL, message);
							#endif
							// Выходим из метода (дескриптор будет закрыт автоматически)
							return;
						}
						// Если файл не пустой (для пустого файла проекция создать невозможно)
						if(fileSize.QuadPart > 0){
							// Создаём объект проекции файла в память в режиме только для чтения
							HandleFile mapping(::CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr));
							// Если создать проекцию файла не удалось
							if(!mapping.valid()){
								// Создаём буфер сообщения ошибки
								wchar_t message[0xFF] = {0};
								// Выполняем формирование текста ошибки
								::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug(L"%ls", __PRETTY_FUNCTION__, {filename, size, offset}, log::flag_t::CRITICAL, message);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print(L"%ls", log::flag_t::CRITICAL, message);
								#endif
								// Выходим из метода (дескрипторы будут закрыты автоматически)
								return;
							}
							// Отображаем весь файл в адресное пространство процесса (zero-copy)
							const void * addr = ::MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
							// Если отобразить проекцию файла не удалось
							if(addr == nullptr){
								// Создаём буфер сообщения ошибки
								wchar_t message[0xFF] = {0};
								// Выполняем формирование текста ошибки
								::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug(L"%ls", __PRETTY_FUNCTION__, {filename, size, offset}, log::flag_t::CRITICAL, message);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print(L"%ls", log::flag_t::CRITICAL, message);
								#endif
								// Выходим из метода (дескрипторы будут закрыты автоматически)
								return;
							}
							// Общий размер файла
							const size_t total = static_cast <size_t> (fileSize.QuadPart);
							/**
							 * Перебираем файл блоками, передавая указатели напрямую из проекции
							 */
							for(size_t position = offset; position < total; position += size){
								// Определяем размер текущего блока
								const size_t bytes = ::min(size, (total - position));
								// Определяем размер оставшихся данных после текущего блока
								const size_t left = (total - position - bytes);
								// Передаём указатель прямо из проекции файла без копирования данных
								if(!callback(static_cast <const uint8_t *> (addr) + position, bytes, position, left))
									// Прерываем чтение файла по запросу вызывающей стороны
									break;
							}
							// Освобождаем проекцию файла из адресного пространства процесса
							::UnmapViewOfFile(addr);
						}
					}
				/**
				 * Для операционной системы не являющейся MS Windows
				 */
				#else
					// Структура статистики файла
					struct stat info{};
					// Если объект файла ещё не заведён
					if(!file.valid())
						// Создаём объект файлового дескриптора
						file.set(::open(address.c_str(), O_RDONLY));
					// Если файл не открыт
					if(!file.valid()){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("%s", __PRETTY_FUNCTION__, {filename, size, offset}, log::flag_t::CRITICAL, ::strerror(errno));
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
						#endif
					// Если получить статистику файла не удалось
					} else if(::fstat(file, &info) < 0) {
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("%s", __PRETTY_FUNCTION__, {filename, size, offset}, log::flag_t::CRITICAL, ::strerror(errno));
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
						#endif
					// Если файл не пустой (пустой файл проецировать в память нельзя)
					} else if(info.st_size > 0) {
						// Общий размер файла
						const size_t total = static_cast <size_t> (info.st_size);
						// Отображаем весь файл в адресное пространство процесса (zero-copy)
						void * addr = ::mmap(nullptr, total, PROT_READ, MAP_PRIVATE, file, 0);
						// Если отобразить проекцию файла не удалось
						if(addr == MAP_FAILED){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("%s", __PRETTY_FUNCTION__, {filename, size, offset}, log::flag_t::CRITICAL, ::strerror(errno));
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
							#endif
						// Если проекция файла создана удачно
						} else {
							/**
							 * Подсказываем ядру о последовательном характере чтения данных
							 */
							#if defined(MADV_SEQUENTIAL)
								// Активируем упреждающее чтение страниц проекции файла
								::madvise(addr, total, MADV_SEQUENTIAL);
							#endif
							/**
							 * Точка восстановления: файл, усечённый за проекцией, либо отказ носителя
							 * дают сигнал SIGBUS, и чтение обязано отказать честно, не приостанавливая поток.
							 * Буфер точки живёт в кадре чтения, и прыжок из обработчика возвращается
							 * в живой кадр; возврат sigsetjmp хранится в volatile: значение обычной
							 * локальной переменной после прыжка не определено
							 */
							sigjmp_buf point;
							// Переменная, в которую возвращается значение после прыжка из обработчика сигнала SIGBUS
							volatile const int32_t landed = ::sigsetjmp(point, 1);
							/**
							 * Регистрируем точку возврата: после прыжка конструктор выполнится повторно,
							 * регистрация идемпотентна и безвредна
							 */
							signals_t::bus_t bus(point);
							// Если чтение из проекции прервано сигналом SIGBUS
							if(landed != 0){
								// Освобождаем проекцию файла из адресного пространства процесса
								::munmap(addr, total);
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("%s", __PRETTY_FUNCTION__, {filename, size, offset}, log::flag_t::CRITICAL, "File was truncated or the medium failed behind the mapped area");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("%s", log::flag_t::CRITICAL, "File was truncated or the medium failed behind the mapped area");
								#endif
								// Выходим из метода (дескриптор будет закрыт автоматически)
								return;
							}
							/**
							 * Перебираем файл блоками, передавая указатели напрямую из проекции
							 */
							for(size_t position = offset; position < total; position += size){
								// Определяем размер текущего блока
								const size_t bytes = ::min(size, (total - position));
								// Определяем размер оставшихся данных после текущего блока
								const size_t left = (total - position - bytes);
								// Передаём указатель прямо из проекции файла без копирования данных
								if(!callback(static_cast <const uint8_t *> (addr) + position, bytes, position, left))
									// Прерываем чтение файла по запросу вызывающей стороны
									break;
							}
							// Освобождаем проекцию файла из адресного пространства процесса
							::munmap(addr, total);
						}
					}
				#endif
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const ios_base::failure & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {filename, size, offset}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {filename, size, offset}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
}
/**
 * @brief Шаблон функции записи в файл бинарных данных
 *
 * @tparam T тип буфера данных
 *
 */
template <typename T>
/**
 * @brief Функция записи в файл бинарных данных
 *
 * @param filename путь к файлу в который необходимо выполнить запись
 * @param buffer   бинарный буфер который необходимо записать в файл
 * @param seek     тип смещения в файле
 * @param offset   смещение в файле
 * @param handle   внешний объект файла, если необходима поддержка пакетной обработки
 * @return         признак того, легли ли данные в файл
 *
 */
bool awh::fs::write(string_view filename, const T & buffer, const seek_t seek, const size_t offset, const handle_file_t & handle) noexcept {
	// Если буфер данных передан
	if(!filename.empty()){
		// Если тип буфера является строкой
		if constexpr (is_same_v <T, string>)
			// Выводим признак того, легли ли данные в файл
			return awh::fs::write(filename, buffer.data(), buffer.size(), seek, offset, handle);
		// Если тип буфера является строкой символов
		else if constexpr (is_same_v <T, wstring>) {
			// Выполняем конвертацию строки
			const string & data = fmk::convert(buffer);
			// Выводим признак того, легли ли данные в файл
			return awh::fs::write(filename, data.c_str(), data.size(), seek, offset, handle);
		// Если тип буфера является вектором символов
		} else if constexpr (is_same_v <T, vector <char>>)
			// Выводим признак того, легли ли данные в файл
			return awh::fs::write(filename, buffer.data(), buffer.size(), seek, offset, handle);
		// Если тип буфера является вектором байтов
		else if constexpr (is_same_v <T, vector <uint8_t>>)
			// Выводим признак того, легли ли данные в файл
			return awh::fs::write(filename, buffer.data(), buffer.size(), seek, offset, handle);
	}
	/**
	 * Выводим отказ
	 *
	 * @note Сюда управление доходит ЛИШЬ когда доводы работу не прошли: адрес пуст
	 *       либо буфер пуст. Записи не было вовсе, и отвечать успехом здесь нельзя
	 *
	 */
	return false;
}
/**
 * @brief Явный специализированный шаблон метода записи в файл бинарных данных из строки
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::fs::write(string_view, const string &, const seek_t, const size_t, const handle_file_t &) noexcept;
/**
 * @brief Явный специализированный шаблон метода записи в файл бинарных данных из строки wide символов
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::fs::write(string_view, const wstring &, const seek_t, const size_t, const handle_file_t &) noexcept;
/**
 * @brief Явный специализированный шаблон метода записи в файл бинарных данных из буфера символов
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::fs::write(string_view, const vector <char> &, const seek_t, const size_t, const handle_file_t &) noexcept;
/**
 * @brief Явный специализированный шаблон метода записи в файл бинарных данных из буфера бинарных данных
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::fs::write(string_view, const vector <uint8_t> &, const seek_t, const size_t, const handle_file_t &) noexcept;
/**
 * @brief Функция записи в файл бинарных данных
 *
 * @param filename путь к файлу в который необходимо выполнить запись
 * @param buffer   бинарный буфер который необходимо записать в файл
 * @param seek     тип смещения в файле
 * @param offset   смещение в файле
 * @param handle   внешний объект файла, если необходима поддержка пакетной обработки
 * @return         признак того, легли ли данные в файл
 *
 */
bool awh::fs::write(string_view filename, const char * buffer, const seek_t seek, const size_t offset, const handle_file_t & handle) noexcept {
	// Если буфер данных передан
	if(!filename.empty() && (buffer != nullptr) && ((* buffer) != '\0'))
		// Выводим признак того, легли ли данные в файл
		return awh::fs::write(filename, buffer, ::strlen(buffer), seek, offset, handle);
	/**
	 * Выводим отказ
	 *
	 * @note Сюда управление доходит ЛИШЬ когда доводы работу не прошли: адрес пуст
	 *       либо буфер пуст. Записи не было вовсе, и отвечать успехом здесь нельзя
	 *
	 */
	return false;
}
/**
 * @brief Функция записи в файл бинарных данных
 *
 * @param filename путь к файлу в который необходимо выполнить запись
 * @param buffer   бинарный буфер который необходимо записать в файл
 * @param seek     тип смещения в файле
 * @param offset   смещение в файле
 * @param handle   внешний объект файла, если необходима поддержка пакетной обработки
 * @return         признак того, легли ли данные в файл
 *
 */
bool awh::fs::write(string_view filename, const wchar_t * buffer, const seek_t seek, const size_t offset, const handle_file_t & handle) noexcept {
	// Если буфер данных передан
	if(!filename.empty() && (buffer != nullptr) && ((* buffer) != L'\0')){
		// Выполняем конвертацию строки
		const string & data = fmk::convert(buffer);
		// Выводим признак того, легли ли данные в файл
		return awh::fs::write(filename, data.c_str(), data.size(), seek, offset, handle);
	}
	/**
	 * Выводим отказ
	 *
	 * @note Сюда управление доходит ЛИШЬ когда доводы работу не прошли: адрес пуст
	 *       либо буфер пуст. Записи не было вовсе, и отвечать успехом здесь нельзя
	 *
	 */
	return false;
}
/**
 * @brief Функция записи в файл бинарных данных
 *
 * @param filename путь к файлу в который необходимо выполнить запись
 * @param buffer   бинарный буфер который необходимо записать в файл
 * @param size     размер бинарного буфера для записи в файл
 * @param seek     тип смещения в файле
 * @param offset   смещение в файле
 * @param handle   внешний объект файла, если необходима поддержка пакетной обработки
 * @return         признак того, легли ли данные в файл
 *
 */
bool awh::fs::write(string_view filename, const void * buffer, const size_t size, const seek_t seek, const size_t offset, const handle_file_t & handle) noexcept {
	// Результат работы функции
	bool result = false;
	// Если параметры для записи переданы
	if(!filename.empty() && (buffer != nullptr) && (size > 0)){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			/**
			 * @brief Свой объект файла
			 *
			 * @note Заводится он всегда, но в дело идёт ЛИШЬ когда внешний объект не передан.
			 *       Так путь работы выходит один на оба случая, а закрытие описателя остаётся
			 *       делом самого объекта: свой гибнет с концом области видимости, внешний -
			 *       вместе с умным указателем у того, кто его завёл
			 *
			 */
			HandleFile local;
			// Объект файла, которым идёт работа
			HandleFile & file = (handle != nullptr ? (* handle) : local);
			/**
			 * Выполняем извлечение актуального значения адреса
			 *
			 * @note Извлекается он ЛИШЬ когда объект файла ещё не заведён: адрес идёт только
			 *       в открытие, а при уже открытом описателе не нужен вовсе. Разбор пути стоит
			 *       перехода в ядро (`realpath` под POSIX, `GetFullPathName` под MS Windows),
			 *       и при потоковой работе мелкими долями плата эта ложилась бы на всякую долю
			 *
			 */
			const string address = (!file.valid() ? fullpath(filename, true) : "");
			// Если объект файла заведён либо адрес получен правильный
			if(file.valid() || (!address.empty())){
				/**
				 * Для операционной системы MS Windows
				 */
				#if defined(_WIN32) || defined(_WIN64)
					// Если объект файла ещё не заведён
					if(!file.valid())
						/**
						 * @brief Открываем файл на чтение и запись
						 *
						 * @note Право чтения испрашивается ВМЕСТЕ с правом записи, хотя запись
						 *       сама по себе им не пользуется. Ход этот равен `O_RDWR` у ветви
						 *       POSIX и заведён ради одинаковости поведения: объект файла, заведённый
						 *       записью, обязан годиться и чтению на всякой системе. Испроси мы одно
						 *       лишь `GENERIC_WRITE`, чтение тем же объектом отвечало бы отказом
						 *       ERROR_ACCESS_DENIED под MS Windows и проходило бы под POSIX
						 *
						 */
						file.set(::CreateFileW(__awh_longpath__(fmk::convert(address)).c_str(), (GENERIC_READ | GENERIC_WRITE), (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE), nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
					// Если файл открыт нормально
					if(file.valid()){
						// Создаём объект большого числа
						LARGE_INTEGER li;
						// Устанавливаем начальное значение позиции
						li.QuadPart = static_cast <LONGLONG> (offset);
						/**
						 * Определяем тип смещения в файле события
						 */
						switch(static_cast <uint8_t> (seek)){
							// Если смещение от начала файла
							case static_cast <uint8_t> (seek_t::BEGIN):
								// Выполняем установку позиции в файле
								li.LowPart = ::SetFilePointer(file, li.LowPart, &li.HighPart, FILE_BEGIN);
							break;
							// Если смещение от текущей позиции в файле
							case static_cast <uint8_t> (seek_t::CURRENT):
								// Выполняем установку позиции в файле
								li.LowPart = ::SetFilePointer(file, li.LowPart, &li.HighPart, FILE_CURRENT);
							break;
							// Если смещение от конца файла
							case static_cast <uint8_t> (seek_t::END):
								// Выполняем установку позиции в файле
								li.LowPart = ::SetFilePointer(file, li.LowPart, &li.HighPart, FILE_END);
							break;
							// Если тип смещения не определён
							default: li.LowPart = 0;
						}
						// Если мы получили ошибку установки позиции
						if((li.LowPart == INVALID_SET_FILE_POINTER) && (::GetLastError() != NO_ERROR))
							// Сбрасываем значение установленной позиции
							li.QuadPart = -1;
						// Если позиция установлена успешно
						if(li.QuadPart > -1){
							// Число октетов, легших в файл
							DWORD written = 0;
							/**
							 * Выполняем запись данных в файл
							 *
							 * @note Успехом считается ЛИШЬ запись всего буфера: `WriteFile` вправе
							 *       лечь частью, и частичная запись это тот же отказ - хвост буфера
							 *       до файла не дошёл
							 *
							 */
							result = ((::WriteFile(file, static_cast <LPCVOID> (buffer), static_cast <DWORD> (size), &written, nullptr) != FALSE) && (static_cast <size_t> (written) == size));
						}
					/**
					 * Если открыть файл не удалось
					 *
					 * @note Отказ этот обязан быть слышен: запись, ушедшая мимо файла,
					 *       ничем себя иначе не выдаёт - вызывающий об отказе не узнаёт
					 *       вовсе, а файл остаётся прежним
					 *
					 */
					} else {
						// Создаём буфер сообщения ошибки
						wchar_t message[0xFF] = {0};
						// Выполняем формирование текста ошибки
						::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug(L"%ls", __PRETTY_FUNCTION__, {filename, buffer, size, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, message);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print(L"%ls", log::flag_t::CRITICAL, message);
						#endif
					}
				/**
				 * Для операционной системы не являющейся MS Windows
				 */
				#else
					// Если объект файла ещё не заведён
					if(!file.valid())
						/**
						 * Выполняем открытие файла на запись, существующий НЕ усекая
						 *
						 * @note Ход этот равен `OPEN_ALWAYS` у ветви Windows: отсутствующий файл заводится,
						 *       существующий открывается как есть. Поток `ofstream` здесь не годится - вид
						 *       `out` усекает файл, а вид `in | out` отсутствующего не заводит вовсе
						 *
						 */
						file.set(::open(address.c_str(), O_RDWR | O_CREAT, 0644));
					// Если файл не открыт
					if(!file.valid()){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("%s", __PRETTY_FUNCTION__, {filename, buffer, size, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, ::strerror(errno));
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
						#endif
					// Если файл открыт нормально
					} else {
						/**
						 * Определяем тип смещения в файле события
						 */
						switch(static_cast <uint8_t> (seek)){
							// Если смещение от начала файла
							case static_cast <uint8_t> (seek_t::BEGIN):
								// Выполняем установку позиции записи
								::lseek(file, static_cast <off_t> (offset), SEEK_SET);
							break;
							// Если смещение от текущей позиции в файле
							case static_cast <uint8_t> (seek_t::CURRENT):
								// Выполняем установку позиции записи
								::lseek(file, static_cast <off_t> (offset), SEEK_CUR);
							break;
							// Если смещение от конца файла
							case static_cast <uint8_t> (seek_t::END):
								// Выполняем установку позиции записи
								::lseek(file, static_cast <off_t> (offset), SEEK_END);
							break;
						}
						// Количество записанных байт и результат очередной подачи
						ssize_t written = 0, part = 0;
						/**
						 * Выполняем запись данных в файл по частям
						 *
						 * @note Системный вызов вправе прерваться сигналом до записи чего-либо
						 *       (EINTR) либо записать лишь часть данных: обе подачи повторяются до
						 *       полного размещения буфера либо подлинного отказа. Успехом считается
						 *       запись всего буфера - хвост обязан дойти до файла
						 *
						 */
						while(written < static_cast <ssize_t> (size)){
							// Выполняем запись остатка буфера
							part = ::write(file, static_cast <const char *> (buffer) + written, static_cast <size_t> (static_cast <ssize_t> (size) - written));
							// Если подача прервана сигналом до записи чего-либо, повторяем её
							if((part < 0) && (errno == EINTR))
								// Переходим к повторной подаче
								continue;
							// Если подача не выполнена либо ничего не записала
							if(part <= 0)
								// Выходим из цикла: подлинный отказ
								break;
							// Учитываем записанную часть
							written += part;
						}
						// Успехом считается запись всего буфера
						result = (written == static_cast <ssize_t> (size));
						// Если запись данных в файл отвечена отказом
						if(!result){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("%s", __PRETTY_FUNCTION__, {filename, buffer, size, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, ::strerror(errno));
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
							#endif
						}
					}
				#endif
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const ios_base::failure & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {filename, buffer, size, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {filename, buffer, size, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
	// Выводим результат
	return result;
}
/**
 * @brief Функция рекурсивного получения всех строк файла
 *
 * @param filename путь к файлу для чтения
 * @param callback функция обратного вызова
 * @param seek     тип смещения в файле
 * @param offset   смещение в файле
 * @param handle   внешний объект файла, если необходима поддержка пакетной обработки
 *
 */
void awh::fs::readfile(string_view filename, const function <void (string_view)> & callback, const seek_t seek, const size_t offset, const handle_file_t & handle) noexcept {
	// Если параметры для записи переданы
	if(!filename.empty() && (callback != nullptr)){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			/**
			 * @brief Свой объект файла
			 *
			 * @note Заводится он всегда, но в дело идёт ЛИШЬ когда внешний объект не передан.
			 *       Так путь работы выходит один на оба случая, а закрытие описателя остаётся
			 *       делом самого объекта: свой гибнет с концом области видимости, внешний -
			 *       вместе с умным указателем у того, кто его завёл
			 *
			 */
			HandleFile local;
			// Объект файла, которым идёт работа
			HandleFile & file = (handle != nullptr ? (* handle) : local);
			/**
			 * Выполняем извлечение актуального значения адреса
			 *
			 * @note Извлекается он ЛИШЬ когда объект файла ещё не заведён: адрес идёт только
			 *       в открытие, а при уже открытом описателе не нужен вовсе. Разбор пути стоит
			 *       перехода в ядро (`realpath` под POSIX, `GetFullPathName` под MS Windows),
			 *       и при потоковой работе мелкими долями плата эта ложилась бы на всякую долю
			 *
			 */
			const string address = (!file.valid() ? fullpath(filename, true) : "");
			// Если объект файла заведён либо адрес получен правильный
			if(file.valid() || (!address.empty())){
				// Локальный буфер для хранения незавершённой строки
				string remainder = "";
				/**
				 * @brief Функция обработки прочитанных данных
				 *
				 * @param data указатель на данные
				 * @param size размер данных
				 *
				 */
				auto processFn = [&](const char * data, size_t size) noexcept -> void {
					// Если размер данных равен нулю
					if(size == 0)
						// Выходим из функции обработки
						return;
					// Добавляем прочитанные данные к остатку
					remainder.append(data, size);
					// Индекс начала текущей необработанной строки
					size_t start = 0;
					// Длина накопленного буфера
					const size_t length = remainder.length();
					/**
					 * Выполняем обработку остатка на наличие полных строк за один проход
					 */
					for(size_t pos = 0; pos < length; ++pos){
						// Если символ является символом новой строки
						if(remainder[pos] == '\n'){
							// Определяем конец строки без завершающего перевода
							size_t end = pos;
							// Если перед символом новой строки стоит возврат каретки — отбрасываем его
							if((end > start) && (remainder[end - 1] == '\r'))
								// Уменьшаем границу строки
								--end;
							// Вызываем функцию обратного вызова с найденной строкой
							callback(string_view(remainder.c_str() + start, end - start));
							// Сдвигаем начало следующей необработанной строки
							start = pos + 1;
						}
					}
					// Удаляем обработанный префикс, оставляя незавершённый хвост (один сдвиг вместо копий в цикле)
					if(start > 0)
						// Удаляем обработанную часть буфера
						remainder.erase(0, start);
				};
				/**
				 * Для операционной системы MS Windows
				 */
				#if defined(_WIN32) || defined(_WIN64)
					// Если объект файла ещё не заведён
					if(!file.valid())
						/**
						 * @brief Инициализируем новый объект файла
						 *
						 * @note Дозволяется и запись, и удаление, а не одно лишь чтение: файл вправе
						 *       держать открытым кто-то ещё - движок наблюдения за файловой системой
						 *       держит его именно так, - и обращение с одним лишь дозволением чтения
						 *       отвечало бы отказом ERROR_SHARING_VIOLATION. Отказ этот молчаливый:
						 *       дозапись уходила бы мимо файла, а размер выдавался бы нулевым
						 *
						 */
						file.set(::CreateFileW(__awh_longpath__(fmk::convert(address)).c_str(), GENERIC_READ, (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE), nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
					// Если файл открыт нормально
					if(file.valid()){
						// Создаём объект большого числа
						LARGE_INTEGER li;
						// Устанавливаем начальное значение позиции
						li.QuadPart = static_cast <LONGLONG> (offset);
						/**
						 * Определяем тип смещения в файле события
						 */
						switch(static_cast <uint8_t> (seek)){
							// Если смещение от начала файла
							case static_cast <uint8_t> (seek_t::BEGIN):
								// Выполняем установку позиции в файле
								li.LowPart = ::SetFilePointer(file, li.LowPart, &li.HighPart, FILE_BEGIN);
							break;
							// Если смещение от текущей позиции в файле
							case static_cast <uint8_t> (seek_t::CURRENT):
								// Выполняем установку позиции в файле
								li.LowPart = ::SetFilePointer(file, li.LowPart, &li.HighPart, FILE_CURRENT);
							break;
							// Если смещение от конца файла
							case static_cast <uint8_t> (seek_t::END):
								// Выполняем установку позиции в файле
								li.LowPart = ::SetFilePointer(file, li.LowPart, &li.HighPart, FILE_END);
							break;
							// Если тип смещения не определён
							default: li.LowPart = 0;
						}
						// Если мы получили ошибку установки позиции
						if((li.LowPart == INVALID_SET_FILE_POINTER) && (::GetLastError() != NO_ERROR))
							// Сбрасываем значение установленной позиции
							li.QuadPart = -1;
						// Если позиция установлена успешно
						if(li.QuadPart > -1){
							// Размер файла
							LARGE_INTEGER length;
							// Получаем размер файла
							if(!::GetFileSizeEx(file, &length)){
								// Создаём буфер сообщения ошибки
								wchar_t message[0xFF] = {0};
								// Выполняем формирование текста ошибки
								::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug(L"%ls", __PRETTY_FUNCTION__, {filename, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, message);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print(L"%ls", log::flag_t::CRITICAL, message);
								#endif
								// Выходим из метода
								return;
							}
							// Количество прочитанных байт
							DWORD bytes = 0;
							// Выполняем создание буфера для чтения файла
							vector <char> buffer(::min(static_cast <size_t> (length.QuadPart), ::__awh_pagesize__()), 0);
							/**
							 * Читаем файл по частям до тех пор, пока не достигнем конца файла
							 */
							while(li.QuadPart < length.QuadPart){
								// Создаём объект перекрытого ввода-вывода
								OVERLAPPED overlapped = {};
								// Устанавливаем смещение для чтения
								overlapped.Offset = li.LowPart;
								// Устанавливаем старшее смещение для чтения
								overlapped.OffsetHigh = li.HighPart;
								// Выполняем чтение части файла в буфер
								if(!::ReadFile(file, &buffer[0], static_cast <DWORD> (::min <ULONGLONG> (static_cast <ULONGLONG> (buffer.size()),  static_cast <ULONGLONG> (length.QuadPart - li.QuadPart))), &bytes, &overlapped)){
									// Создаём буфер сообщения ошибки
									wchar_t message[0xFF] = {0};
									// Выполняем формирование текста ошибки
									::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
									/**
									 * Если включён режим отладки
									 */
									#if defined(DEBUG_MODE)
										// Записываем ошибку в лог
										log::debug(L"%ls", __PRETTY_FUNCTION__, {filename, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, message);
									/**
									 * Если режим отладки не включён
									 */
									#else
										// Записываем ошибку в лог
										log::print(L"%ls", log::flag_t::CRITICAL, message);
									#endif
									// Выходим из метода
									return;
								}
								// Если прочитано 0 байт — выходим из цикла
								if(bytes == 0)
									// Замыкаем цикл чтения файла
									break;
								// Выполняем обработку прочитанного буфера
								processFn(&buffer[0], static_cast <size_t> (bytes));
								// Обновляем позицию в файле
								li.QuadPart += static_cast <LONGLONG> (bytes);
							}
						}
					}
				/**
				 * Для операционной системы не являющейся MS Windows
				 */
				#else
					// Структура статистики файла
					struct stat info{};
					// Если объект файла ещё не заведён
					if(!file.valid())
						// Выполняем открытие файла на чтение
						file.set(::open(address.c_str(), O_RDONLY));
					// Если файл не открыт
					if(!file.valid()){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("%s", __PRETTY_FUNCTION__, {filename, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, ::strerror(errno));
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
						#endif
					// Если файл открыт удачно
					} else if(::fstat(file, &info) < 0) {
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("%s", __PRETTY_FUNCTION__, {filename, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, ::strerror(errno));
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
						#endif
					// Если размер файла изменился
					} else if(static_cast <size_t> (info.st_size) > offset) {
						// Позиция в файле
						off_t position = 0;
						/**
						 * Определяем тип смещения в файле события
						 */
						switch(static_cast <uint8_t> (seek)){
							// Если смещение от начала файла
							case static_cast <uint8_t> (seek_t::BEGIN):
								// Выполняем расчёт смещения в файле
								position = static_cast <off_t> (offset);
							break;
							// Если смещение от конца файла
							case static_cast <uint8_t> (seek_t::END):
								// Выполняем расчёт смещения в файле
								position = (static_cast <off_t> (info.st_size) - static_cast <off_t> (offset));
							break;
						}
						// Проверяем границы
						if(position < 0)
							// Устанавливаем позицию в начало файла
							position = 0;
						// Если позиция выше размера файла
						if(position >= static_cast <off_t> (info.st_size))
							// Выходим из метода
							return;
						// Определяем размер читаемых данных
						const off_t length = (static_cast <off_t> (info.st_size) - static_cast <off_t> (position));
						// Выполняем создание буфера для чтения файла
						vector <char> buffer(static_cast <size_t> (::min <off_t> (length, static_cast <off_t> (::__awh_pagesize__()))), 0);
						// Количество прочитанных байт
						ssize_t bytes = 0;
						/**
						 * Читаем файл по частям до тех пор, пока не достигнем конца файла
						 */
						while(position < static_cast <off_t> (info.st_size)){
							/**
							 * Повторяем чтение при прерывании сигналом: прерывание до чтения чего-либо не обрывает обход
							 */
							do {
								// Читаем часть файла в буфер (позиция абсолютная, остаток считается от конца файла)
								bytes = ::pread(file, &buffer[0], static_cast <size_t> (::min <off_t> (static_cast <off_t> (buffer.size()), static_cast <off_t> (info.st_size) - position)), position);
							/**
							 * Если чтение прервано сигналом, повторяем попытку
							 */
							} while((bytes < 0) && (errno == EINTR));
							// Если прочитать часть файла не удалось
							if(bytes <= 0)
								// Выходим из цикла чтения файла
								break;
							// Выполняем обработку прочитанного буфера
							processFn(&buffer[0], static_cast <size_t> (bytes));
							// Обновляем позицию в файле
							position += static_cast <off_t> (bytes);
						}
					}
				#endif
				// Обработка последней строки (если нет \n в конце)
				if(!remainder.empty()){
					// Создаём представление строки
					string_view str(remainder.c_str(), remainder.size());
					// Если строка заканчивается символом возврата каретки
					if(!str.empty() && (str.back() == '\r'))
						// Удаляем символ возврата каретки из строки
						str = str.substr(0, str.size() - 1);
					// Вызываем функцию обратного вызова с найденной строкой
					callback(str);
				}
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const ios_base::failure & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {filename, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {filename, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
}
/**
 * @brief Функция рекурсивного получения буфера данных из больших файлов
 *
 * @param filename путь к файлу для чтения
 * @param size     размер буфера для чтения файла
 * @param callback функция обратного вызова
 * @param seek     тип смещения в файле
 * @param offset   смещение в файле
 * @param handle   внешний объект файла, если необходима поддержка пакетной обработки
 *
 */
void awh::fs::readfile(string_view filename, const size_t size, const function <void (const void *, const size_t)> & callback, const seek_t seek, const size_t offset, const handle_file_t & handle) noexcept {
	// Если параметры для записи переданы
	if(!filename.empty() && (callback != nullptr)){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			/**
			 * @brief Свой объект файла
			 *
			 * @note Заводится он всегда, но в дело идёт ЛИШЬ когда внешний объект не передан.
			 *       Так путь работы выходит один на оба случая, а закрытие описателя остаётся
			 *       делом самого объекта: свой гибнет с концом области видимости, внешний -
			 *       вместе с умным указателем у того, кто его завёл
			 *
			 */
			HandleFile local;
			// Объект файла, которым идёт работа
			HandleFile & file = (handle != nullptr ? (* handle) : local);
			/**
			 * Выполняем извлечение актуального значения адреса
			 *
			 * @note Извлекается он ЛИШЬ когда объект файла ещё не заведён: адрес идёт только
			 *       в открытие, а при уже открытом описателе не нужен вовсе. Разбор пути стоит
			 *       перехода в ядро (`realpath` под POSIX, `GetFullPathName` под MS Windows),
			 *       и при потоковой работе мелкими долями плата эта ложилась бы на всякую долю
			 *
			 */
			const string address = (!file.valid() ? fullpath(filename, true) : "");
			// Если объект файла заведён либо адрес получен правильный
			if(file.valid() || (!address.empty())){
				// Определяем размер блока чтения (без модификации const-параметра)
				const size_t chunk = ((size == 0) ? ::__awh_pagesize__() : size);
				/**
				 * Для операционной системы MS Windows
				 */
				#if defined(_WIN32) || defined(_WIN64)
					// Если объект файла ещё не заведён
					if(!file.valid())
						/**
						 * @brief Инициализируем новый объект файла
						 *
						 * @note Дозволяется и запись, и удаление, а не одно лишь чтение: файл вправе
						 *       держать открытым кто-то ещё - движок наблюдения за файловой системой
						 *       держит его именно так, - и обращение с одним лишь дозволением чтения
						 *       отвечало бы отказом ERROR_SHARING_VIOLATION. Отказ этот молчаливый:
						 *       дозапись уходила бы мимо файла, а размер выдавался бы нулевым
						 *
						 */
						file.set(::CreateFileW(__awh_longpath__(fmk::convert(address)).c_str(), GENERIC_READ, (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE), nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
					// Если файл открыт нормально
					if(file.valid()){
						// Создаём объект большого числа
						LARGE_INTEGER li;
						// Устанавливаем начальное значение позиции
						li.QuadPart = static_cast <LONGLONG> (offset);
						/**
						 * Определяем тип смещения в файле события
						 */
						switch(static_cast <uint8_t> (seek)){
							// Если смещение от начала файла
							case static_cast <uint8_t> (seek_t::BEGIN):
								// Выполняем установку позиции в файле
								li.LowPart = ::SetFilePointer(file, li.LowPart, &li.HighPart, FILE_BEGIN);
							break;
							// Если смещение от текущей позиции в файле
							case static_cast <uint8_t> (seek_t::CURRENT):
								// Выполняем установку позиции в файле
								li.LowPart = ::SetFilePointer(file, li.LowPart, &li.HighPart, FILE_CURRENT);
							break;
							// Если смещение от конца файла
							case static_cast <uint8_t> (seek_t::END):
								// Выполняем установку позиции в файле
								li.LowPart = ::SetFilePointer(file, li.LowPart, &li.HighPart, FILE_END);
							break;
							// Если тип смещения не определён
							default: li.LowPart = 0;
						}
						// Если мы получили ошибку установки позиции
						if((li.LowPart == INVALID_SET_FILE_POINTER) && (::GetLastError() != NO_ERROR))
							// Сбрасываем значение установленной позиции
							li.QuadPart = -1;
						// Если позиция установлена успешно
						if(li.QuadPart > -1){
							// Размер файла
							LARGE_INTEGER length;
							// Получаем размер файла
							if(!::GetFileSizeEx(file, &length)){
								// Создаём буфер сообщения ошибки
								wchar_t message[0xFF] = {0};
								// Выполняем формирование текста ошибки
								::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug(L"%ls", __PRETTY_FUNCTION__, {filename, size, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, message);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print(L"%ls", log::flag_t::CRITICAL, message);
								#endif
								// Выходим из метода
								return;
							}
							// Выполняем создание буфера для чтения файла
							vector <char> buffer(static_cast <size_t> (::min(length.QuadPart, static_cast <LONGLONG> (chunk))), 0);
							// Количество прочитанных байт
							DWORD bytes = 0;
							/**
							 * Читаем файл по частям до тех пор, пока не достигнем конца файла
							 */
							while(li.QuadPart < length.QuadPart){
								// Создаём объект перекрытого ввода-вывода
								OVERLAPPED overlapped = {};
								// Устанавливаем смещение для чтения
								overlapped.Offset = li.LowPart;
								// Устанавливаем старшее смещение для чтения
								overlapped.OffsetHigh = li.HighPart;
								// Выполняем чтение части файла в буфер
								if(!::ReadFile(file, &buffer[0], static_cast <DWORD> (::min <ULONGLONG> (static_cast <ULONGLONG> (buffer.size()),  static_cast <ULONGLONG> (length.QuadPart - li.QuadPart))), &bytes, &overlapped)){
									// Создаём буфер сообщения ошибки
									wchar_t message[0xFF] = {0};
									// Выполняем формирование текста ошибки
									::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, ::GetLastError(), 0, message, 0xFF, 0);
									/**
									 * Если включён режим отладки
									 */
									#if defined(DEBUG_MODE)
										// Записываем ошибку в лог
										log::debug(L"%ls", __PRETTY_FUNCTION__, {filename, size, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, message);
									/**
									 * Если режим отладки не включён
									 */
									#else
										// Записываем ошибку в лог
										log::print(L"%ls", log::flag_t::CRITICAL, message);
									#endif
									// Выходим из метода
									return;
								}
								// Если прочитано 0 байт — выходим из цикла
								if(bytes == 0)
									// Замыкаем цикл чтения файла
									break;
								// Возвращаем функцию обратного вызова
								callback(&buffer[0], static_cast <size_t> (bytes));
								// Обновляем позицию в файле
								li.QuadPart += static_cast <LONGLONG> (bytes);
							}
						}
					}
				/**
				 * Для операционной системы не являющейся MS Windows
				 */
				#else
					// Структура статистики файла
					struct stat info{};
					// Если объект файла ещё не заведён
					if(!file.valid())
						// Выполняем открытие файла на чтение
						file.set(::open(address.c_str(), O_RDONLY));
					// Если файл не открыт
					if(!file.valid()){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("%s", __PRETTY_FUNCTION__, {filename, size, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, ::strerror(errno));
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
						#endif
					// Если файл открыт удачно
					} else if(::fstat(file, &info) < 0) {
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("%s", __PRETTY_FUNCTION__, {filename, size, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, ::strerror(errno));
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("%s", log::flag_t::CRITICAL, ::strerror(errno));
						#endif
					// Если размер файла изменился
					} else if(static_cast <size_t> (info.st_size) > offset) {
						// Позиция в файле
						off_t position = 0;
						/**
						 * Определяем тип смещения в файле события
						 */
						switch(static_cast <uint8_t> (seek)){
							// Если смещение от начала файла
							case static_cast <uint8_t> (seek_t::BEGIN):
								// Выполняем расчёт смещения в файле
								position = static_cast <off_t> (offset);
							break;
							// Если смещение от конца файла
							case static_cast <uint8_t> (seek_t::END):
								// Выполняем расчёт смещения в файле
								position = (static_cast <off_t> (info.st_size) - static_cast <off_t> (offset));
							break;
						}
						// Проверяем границы
						if(position < 0)
							// Устанавливаем позицию в начало файла
							position = 0;
						// Если позиция выше размера файла
						if(position >= static_cast <off_t> (info.st_size))
							// Выходим из метода
							return;
						// Определяем размер читаемых данных
						const off_t length = (static_cast <off_t> (info.st_size) - static_cast <off_t> (position));
						// Выполняем создание буфера для чтения файла
						vector <char> buffer(static_cast <size_t> (::min <off_t> (length, static_cast <off_t> (chunk))), 0);
						// Количество прочитанных байт
						ssize_t bytes = 0;
						/**
						 * Читаем файл по частям до тех пор, пока не достигнем конца файла
						 */
						while(position < static_cast <off_t> (info.st_size)){
							/**
							 * Повторяем чтение при прерывании сигналом: прерывание до чтения чего-либо не обрывает обход
							 */
							do {
								// Читаем часть файла в буфер (позиция абсолютная, остаток считается от конца файла)
								bytes = ::pread(file, &buffer[0], static_cast <size_t> (::min <off_t> (static_cast <off_t> (buffer.size()), static_cast <off_t> (info.st_size) - position)), position);
							/**
							 * Если чтение прервано сигналом, повторяем попытку
							 */
							} while((bytes < 0) && (errno == EINTR));
							// Если прочитать часть файла не удалось
							if(bytes <= 0)
								// Выходим из цикла чтения файла
								break;
							// Возвращаем функцию обратного вызова
							callback(&buffer[0], static_cast <size_t> (bytes));
							// Обновляем позицию в файле
							position += static_cast <off_t> (bytes);
						}
					}
				#endif
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const ios_base::failure & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {filename, size, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {filename, size, static_cast <uint16_t> (seek), offset}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
}
/**
 * @brief Функция обхода файлов во всех подкаталогах с остановкой и продолжением
 *
 * @param path     путь до каталога
 * @param ext      расширение файла по которому идет фильтрация
 * @param recurse  флаг рекурсивного перебора каталогов
 * @param callback функция обратного вызова, ложь останавливает обход
 * @param resolve  флаг резолвинга символьных ссылок
 * @param handle   внешний объект каталога, если необходима поддержка пакетной обработки
 * @return         признак того, что обход довершён до конца
 *
 */
bool awh::fs::walkdir(string_view path, string_view ext, const bool recurse, const function <bool (const type_t, string_view)> & callback, const bool resolve, const handle_dir_t & handle) noexcept {
	// Результат работы функции
	bool result = false;
	// Если адрес каталога и функция обратного вызова переданы
	if(!path.empty() && (callback != nullptr)){
		// Выполняем извлечение актуального значения адреса
		const string & root = fullpath(path, resolve);
		// Если адрес получен правильный
		if(!root.empty() && (type(root) == type_t::DIR)){
			/**
			 * @brief Свой объект каталога
			 *
			 * @note Заводится он всегда, но в дело идёт ЛИШЬ когда внешний объект не передан.
			 *       Так путь обхода выходит один на оба случая: разница между пакетной работой
			 *       и разовой сводится к тому, кто переживёт вызов, а не к тому, как идёт обход
			 *
			 */
			HandleDir local;
			// Объект каталога, которым идёт обход
			HandleDir & dir = (handle != nullptr ? (* handle) : local);
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				/**
				 * Если объект каталога нашему адресу ещё не служит
				 *
				 * @note Сюда же попадает и объект, служивший ИНОМУ адресу: прежний обход
				 *       ему уже не продолжить, и состояние его сбрасывается вместе с
				 *       закрытием всех открытых им каталогов
				 *
				 */
				if(!dir.valid() || (dir.address() != root)){
					// Выполняем сброс состояния прежнего обхода
					dir.reset();
					/**
					 * Для операционной системы MS Windows
					 */
					#if defined(_WIN32) || defined(_WIN64)
						// Открываем корень обхода
						dir.set(dir::_wopendir(__awh_longpath__(fmk::convert(root)).c_str()));
					/**
					 * Для операционной системы не являющейся MS Windows
					 */
					#else
						// Открываем корень обхода
						dir.set(dir::opendir(root.c_str()));
					#endif
					// Запоминаем адрес, которому объект служит
					dir.address(root);
					// Отмечаем обход начатым
					dir.active(true);
				/**
				 * Если прежний обход был доведён до конца
				 *
				 * @note Вот ради чего внешний объект каталога и заводится: повторный обзор
				 *       того же каталога идёт перемоткой, мимо повторного открытия. Открытие
				 *       каталога стоит столько же, сколько открытие файла, - под MS Windows
				 *       это около 0.37 мс на вызов
				 *
				 */
				} else if(!dir.active()) {
					// Выполняем перемотку каталога к началу
					dir.rewind();
					// Отмечаем обход начатым
					dir.active(true);
				}
				// Если корень обхода открыть не удалось
				if(!dir.valid()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Directory name: \"%s\" cannot be opened", __PRETTY_FUNCTION__, {path, ext, recurse, resolve}, log::flag_t::WARNING, root.c_str());
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Directory name: \"%s\" cannot be opened", log::flag_t::WARNING, root.c_str());
					#endif
					// Выполняем сброс состояния обхода
					dir.reset();
					// Выходим из функции
					return result;
				}
				// Отмечаем обход доведённым до конца
				result = true;
				/**
				 * Выполняем обход до исчерпания содержимого либо до остановки откликом
				 */
				while(result){
					/**
					 * Если прежний обход остановился, не довершив записи, отдаём её повторно
					 *
					 * @note Место записи в каталоге уже пройдено, и без повторной выдачи остаток
					 *       её был бы утерян молча. Ставится признак этот теми видами `walkdir`,
					 *       что отдают СОДЕРЖИМОЕ файла: они же и пропустят доли, отданные прежде.
					 *       Обход по одним именам его не ставит никогда - там запись отдана целиком
					 *
					 */
					if(dir.repeat()){
						// Получаем адрес незавершённой записи
						const string address = dir.pending();
						// Получаем вид незавершённой записи
						const type_t type = static_cast <type_t> (dir.pendingType());
						// Запоминаем число долей, отданных прежде
						const size_t delivered = dir.delivered();
						/**
						 * Отдаём незавершённую запись повторно
						 *
						 * @note Признак повторной выдачи здесь НЕ снимается: отклик тех видов
						 *       `walkdir`, что отдают содержимое, читает его сам, чтобы узнать,
						 *       сколько долей пропустить. Снимет его либо он же по довершении
						 *       файла, либо мы следом, если он того не сделал
						 *
						 */
						result = callback(type, address);
						/**
						 * Если отклик места остановки не подвинул, забываем запись сами
						 *
						 * @note Без этого обход по одним именам, коему подан объект каталога с
						 *       незавершённой записью от иного вида `walkdir`, отдавал бы её
						 *       вечно: снимать признак ему нечем, он содержимого не читает
						 *
						 */
						if(dir.repeat() && (dir.delivered() == delivered) && (dir.pending() == address))
							// Выполняем забвение незавершённой записи обхода
							dir.done();
						// Продолжаем обход
						continue;
					}
					// Получаем адрес каталога, по которому идёт обход
					const string base = (dir.empty() ? dir.address() : dir.topAddress());
					/**
					 * Для операционной системы MS Windows
					 */
					#if defined(_WIN32) || defined(_WIN64)
						// Выполняем чтение содержимого каталога
						dir::_wdirent * ptr = dir::_wreaddir(dir.empty() ? static_cast <dir::_WDIR *> (dir) : dir.top());
					/**
					 * Для операционной системы не являющейся MS Windows
					 */
					#else
						// Выполняем чтение содержимого каталога
						dir::dirent * ptr = dir::readdir(dir.empty() ? static_cast <dir::DIR *> (dir) : dir.top());
					#endif
					// Если содержимое каталога исчерпано
					if(ptr == nullptr){
						// Если исчерпан сам корень обхода
						if(dir.empty()){
							// Отмечаем обход доведённым до конца
							dir.active(false);
							// Выходим из обхода
							break;
						}
						// Получаем адрес исчерпанного каталога
						const string address = dir.topAddress();
						/**
						 * Снимаем исчерпанный каталог со стопки мест обхода
						 *
						 * @note Снятие идёт ПРЕЖДЕ отклика намеренно: откажись отклик продолжать,
						 *       обход возобновится с родителя, а не с уже отданного каталога
						 *
						 */
						dir.pop();
						// Отдаём сам каталог ПОСЛЕ его содержимого
						result = callback(type_t::DIR, address);
						// Продолжаем обход
						continue;
					}
					/**
					 * Для операционной системы MS Windows
					 */
					#if defined(_WIN32) || defined(_WIN64)
						// Пропускаем названия текущие "." и внешние "..", так как идет рекурсия
						if(!::wcscmp(ptr->d_name, L".") || !::wcscmp(ptr->d_name, L".."))
							// Выполняем пропуск каталога
							continue;
						// Получаем адрес в виде строки
						const string & address = fmk::format("%s%s%s", base.c_str(), AWH_FS_SEPARATOR, fmk::convert(ptr->d_name).c_str());
					/**
					 * Для операционной системы не являющейся MS Windows
					 */
					#else
						// Пропускаем названия текущие "." и внешние "..", так как идет рекурсия
						if(!::strcmp(ptr->d_name, ".") || !::strcmp(ptr->d_name, ".."))
							// Выполняем пропуск каталога
							continue;
						// Получаем адрес в виде строки
						const string & address = fmk::format("%s%s%s", base.c_str(), AWH_FS_SEPARATOR, ptr->d_name);
					#endif
					// Получаем тип переданного пути
					const type_t type = awh::fs::type(address);
					/**
					 * Определяем тип переданного пути
					 */
					switch(static_cast <uint8_t> (type)){
						// Если полный путь является каталогом
						case static_cast <uint8_t> (type_t::DIR): {
							// Если требуется рекурсивный перебор каталогов
							if(recurse){
								/**
								 * Для операционной системы MS Windows
								 */
								#if defined(_WIN32) || defined(_WIN64)
									// Открываем вложенный каталог
									dir::_WDIR * nested = dir::_wopendir(__awh_longpath__(fmk::convert(address)).c_str());
								/**
								 * Для операционной системы не являющейся MS Windows
								 */
								#else
									// Открываем вложенный каталог
									dir::DIR * nested = dir::opendir(address.c_str());
								#endif
								// Если вложенный каталог открыт
								if(nested != nullptr){
									// Выполняем спуск во вложенный каталог
									dir.push(nested, address);
									// Продолжаем обход
									continue;
								}
							}
							// Возвращаем данные каталога как он есть
							result = callback(type, address);
						} break;
						// Если полный путь является ссылкой
						case static_cast <uint8_t> (type_t::LINK):
						// Если полный путь является файлом
						case static_cast <uint8_t> (type_t::FILE): {
							// Если расширение файла передано
							if(!ext.empty()){
								// Получаем расширение файла
								const string & extension = fmk::format(".%s", string(ext).c_str());
								// Если расширение не выше полного адреса
								if(address.size() > extension.length()){
									// Получаем хвост адреса длиною в расширение
									const string & part = address.substr(address.size() - extension.length(), extension.length());
									// Если расширение файла найдено
									if(fmk::compare(part, extension))
										// Возвращаем полный путь файла
										result = callback(type, address);
								}
							// Если расширение файла не передано, то просто выводим полный путь файла
							} else result = callback(type, address);
						} break;
						// Если путь принадлежит к другому типу
						default:
							// Возвращаем полный путь файла
							result = callback(type, address);
					}
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const ios_base::failure & error) {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("%s", __PRETTY_FUNCTION__, {path, ext, recurse, resolve}, log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("%s", log::flag_t::CRITICAL, error.what());
				#endif
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("%s", __PRETTY_FUNCTION__, {path, ext, recurse, resolve}, log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("%s", log::flag_t::CRITICAL, error.what());
				#endif
			}
		}
	// Если переданный адрес не является каталогом
	} else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Path name: \"%s\" is not found", __PRETTY_FUNCTION__, {path, ext, recurse, resolve}, log::flag_t::WARNING, string(path).c_str());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Path name: \"%s\" is not found", log::flag_t::WARNING, string(path).c_str());
		#endif
	}
	// Выводим результат
	return result;
}
/**
 * @brief Функция обхода файлов во всех подкаталогах построчно с остановкой и продолжением
 *
 * @param path     путь до каталога
 * @param ext      расширение файла по которому идет фильтрация
 * @param recurse  флаг рекурсивного перебора каталогов
 * @param callback функция обратного вызова, ложь останавливает обход
 * @param resolve  флаг резолвинга символьных ссылок
 * @param handle   внешний объект каталога, если необходима поддержка пакетной обработки
 * @return         признак того, что обход довершён до конца
 *
 */
bool awh::fs::walkdir(string_view path, string_view ext, const bool recurse, const function <bool (const type_t, string_view, string_view)> & callback, const bool resolve, const handle_dir_t & handle) noexcept {
	// Результат работы функции
	bool result = false;
	// Если адрес каталога и функция обратного вызова переданы
	if(!path.empty() && (callback != nullptr)){
		// Выполняем извлечение актуального значения адреса
		const string & address = fullpath(path, resolve);
		// Если адрес получен правильный
		if(!address.empty() && (type(address) == type_t::DIR)){
			// Переходим по всему списку файлов в каталоге
			result = walkdir(address, ext, recurse, [&](const type_t type, string_view filename) noexcept -> bool {
				/**
				 * @brief Признак того, что обход велено продолжать
				 *
				 * @note Отклик чтения строк остановить чтение не может - вид его возврата пуст.
				 *       Оттого признак этот выдачу строк прекращает немедленно, а чтение самого
				 *       файла довершается вхолостую
				 *
				 */
				bool proceed = true;
				/**
				 * @brief Число долей этого файла, отданных прежде
				 *
				 * @details Обход, остановленный посреди файла, запоминает место остановки во внешнем
				 *          объекте каталога. Продолжение получает файл ПОВТОРНО и пропускает доли,
				 *          отданные прежде, - так остаток файла не теряется и не отдаётся дважды.
				 *
				 * @warning Без внешнего объекта каталога хранить место остановки негде: продолжения
				 *          не будет вовсе, и остановка посреди файла отбросит его остаток
				 *
				 * @note Пропуск идёт по СЧЁТУ долей, а не по смещению в файле: измени файл между
				 *       долями обхода, и счёт указал бы уже на иное место. Продолжение здесь, как
				 *       и продолжение по дереву, идёт по возможности
				 *
				 */
				const size_t skip = (((handle != nullptr) && handle->repeat() && (handle->pending() == filename)) ? handle->delivered() : 0);
				// Число долей этого файла, отданных к этому мигу
				size_t index = 0;
				/**
				 * Определяем тип переданного пути
				 */
				switch(static_cast <uint8_t> (type)){
					// Если полный путь является ссылкой
					case static_cast <uint8_t> (type_t::LINK): {
						// Получаем полный путь файла
						const string & address = fullpath(filename, true);
						// Если полный путь является файлом
						if(awh::fs::type(address) == type_t::FILE){
							// Если расширение файла передано
							if(!ext.empty()){
								// Получаем расширение файла
								const string & extension = fmk::format(".%s", string(ext).c_str());
								// Если расширение не выше полного адреса
								if(address.size() > extension.length()){
									// Получаем хвост адреса длиною в расширение
									const string_view part = filename.substr(filename.size() - extension.length(), extension.length());
									// Если расширение файла найдено
									if(fmk::compare(part, extension)){
										// Выполняем считывание всех строк текста
										readfile(address, [&](string_view text) noexcept -> void {
											// Если текст получен и обход велено продолжать
											if(proceed && !text.empty() && (index++ >= skip))
												// Возвращаем функцию обратного вызова
												proceed = callback(type, filename, text);
										}, seek_t::BEGIN);
									}
								}
							// Если расширение файла не передано
							} else {
								// Выполняем считывание всех строк текста
								readfile(address, [&](string_view text) noexcept -> void {
									// Если текст получен и обход велено продолжать
									if(proceed && !text.empty() && (index++ >= skip))
										// Возвращаем функцию обратного вызова
										proceed = callback(type, filename, text);
								}, seek_t::BEGIN);
							}
						}
					} break;
					// Если полный путь является файлом
					case static_cast <uint8_t> (type_t::FILE): {
						// Выполняем считывание всех строк текста
						readfile(filename, [&](string_view text) noexcept -> void {
							// Если текст получен и обход велено продолжать
							if(proceed && !text.empty() && (index++ >= skip))
								// Возвращаем функцию обратного вызова
								proceed = callback(type, filename, text);
						}, seek_t::BEGIN);
					} break;
				}
				/**
				 * Запоминаем место остановки внутри файла либо забываем прежнее
				 *
				 * @note Забвение обязательно и при успехе: файл, довершённый до конца, повторной
				 *       выдачи не требует, а признак, оставленный стоять, отдал бы его снова
				 *
				 */
				if(handle != nullptr){
					// Если обход остановлен посреди файла
					if(!proceed)
						// Запоминаем место остановки внутри файла
						handle->pending(filename, static_cast <uint8_t> (type), index);
					// Если файл довершён до конца
					else handle->done();
				}
				// Выводим признак того, что обход велено продолжать
				return proceed;
			}, resolve, handle);
		}
	// Если переданный адрес не является каталогом
	} else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Address: \"%s\" is not found", __PRETTY_FUNCTION__, {path, ext, recurse, resolve}, log::flag_t::WARNING, string(path).c_str());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Address: \"%s\" is not found", log::flag_t::WARNING, string(path).c_str());
		#endif
	}
	// Выводим результат
	return result;
}
/**
 * @brief Функция обхода файлов во всех подкаталогах бинарными блоками с остановкой и продолжением
 *
 * @param path     путь до каталога
 * @param ext      расширение файла по которому идет фильтрация
 * @param size     размер буфера для чтения файла
 * @param recurse  флаг рекурсивного перебора каталогов
 * @param callback функция обратного вызова, ложь останавливает обход
 * @param resolve  флаг резолвинга символьных ссылок
 * @param handle   внешний объект каталога, если необходима поддержка пакетной обработки
 * @return         признак того, что обход довершён до конца
 *
 */
bool awh::fs::walkdir(string_view path, string_view ext, const size_t size, const bool recurse, const function <bool (const type_t, string_view, const void *, const size_t)> & callback, const bool resolve, const handle_dir_t & handle) noexcept {
	// Результат работы функции
	bool result = false;
	// Если адрес каталога и функция обратного вызова переданы
	if(!path.empty() && (callback != nullptr)){
		// Выполняем извлечение актуального значения адреса
		const string & address = fullpath(path, resolve);
		// Если адрес получен правильный
		if(!address.empty() && (type(address) == type_t::DIR)){
			// Переходим по всему списку файлов в каталоге (нулевой размер блока скорректирует readfile)
			result = walkdir(address, ext, recurse, [&](const type_t type, string_view filename) noexcept -> bool {
				/**
				 * @brief Признак того, что обход велено продолжать
				 *
				 * @note Отклик чтения блоков остановить чтение не может - вид его возврата пуст.
				 *       Оттого признак этот выдачу блоков прекращает немедленно, а чтение самого
				 *       файла довершается вхолостую
				 *
				 */
				bool proceed = true;
				/**
				 * @brief Число долей этого файла, отданных прежде
				 *
				 * @details Обход, остановленный посреди файла, запоминает место остановки во внешнем
				 *          объекте каталога. Продолжение получает файл ПОВТОРНО и пропускает доли,
				 *          отданные прежде, - так остаток файла не теряется и не отдаётся дважды.
				 *
				 * @warning Без внешнего объекта каталога хранить место остановки негде: продолжения
				 *          не будет вовсе, и остановка посреди файла отбросит его остаток
				 *
				 * @note Пропуск идёт по СЧЁТУ долей, а не по смещению в файле: измени файл между
				 *       долями обхода, и счёт указал бы уже на иное место. Продолжение здесь, как
				 *       и продолжение по дереву, идёт по возможности
				 *
				 */
				const size_t skip = (((handle != nullptr) && handle->repeat() && (handle->pending() == filename)) ? handle->delivered() : 0);
				// Число долей этого файла, отданных к этому мигу
				size_t index = 0;
				/**
				 * Определяем тип переданного пути
				 */
				switch(static_cast <uint8_t> (type)){
					// Если полный путь является ссылкой
					case static_cast <uint8_t> (type_t::LINK): {
						// Получаем полный путь файла
						const string & address = fullpath(filename, true);
						// Если полный путь является файлом
						if(awh::fs::type(address) == type_t::FILE){
							// Если расширение файла передано
							if(!ext.empty()){
								// Получаем расширение файла
								const string & extension = fmk::format(".%s", string(ext).c_str());
								// Если расширение не выше полного адреса
								if(address.size() > extension.length()){
									// Получаем хвост адреса длиною в расширение
									const string_view part = filename.substr(filename.size() - extension.length(), extension.length());
									// Если расширение файла найдено
									if(fmk::compare(part, extension)){
										// Выполняем считывание всех блоков данных
										readfile(address, size, [&](const void * buffer, const size_t size) noexcept -> void {
											// Если буфер данных получен и обход велено продолжать
											if(proceed && (buffer != nullptr) && (size > 0) && (index++ >= skip))
												// Возвращаем функцию обратного вызова
												proceed = callback(type, filename, buffer, size);
										}, seek_t::BEGIN);
									}
								}
							// Если расширение файла не передано
							} else {
								// Выполняем считывание всех блоков данных
								readfile(address, size, [&](const void * buffer, const size_t size) noexcept -> void {
									// Если буфер данных получен и обход велено продолжать
									if(proceed && (buffer != nullptr) && (size > 0) && (index++ >= skip))
										// Возвращаем функцию обратного вызова
										proceed = callback(type, filename, buffer, size);
								}, seek_t::BEGIN);
							}
						}
					} break;
					// Если полный путь является файлом
					case static_cast <uint8_t> (type_t::FILE): {
						// Выполняем считывание всех блоков данных
						readfile(filename, size, [&](const void * buffer, const size_t size) noexcept -> void {
							// Если буфер данных получен и обход велено продолжать
							if(proceed && (buffer != nullptr) && (size > 0) && (index++ >= skip))
								// Возвращаем функцию обратного вызова
								proceed = callback(type, filename, buffer, size);
						}, seek_t::BEGIN);
					} break;
				}
				/**
				 * Запоминаем место остановки внутри файла либо забываем прежнее
				 *
				 * @note Забвение обязательно и при успехе: файл, довершённый до конца, повторной
				 *       выдачи не требует, а признак, оставленный стоять, отдал бы его снова
				 *
				 */
				if(handle != nullptr){
					// Если обход остановлен посреди файла
					if(!proceed)
						// Запоминаем место остановки внутри файла
						handle->pending(filename, static_cast <uint8_t> (type), index);
					// Если файл довершён до конца
					else handle->done();
				}
				// Выводим признак того, что обход велено продолжать
				return proceed;
			}, resolve, handle);
		}
	// Если переданный адрес не является каталогом
	} else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Address: \"%s\" is not found", __PRETTY_FUNCTION__, {path, ext, size, recurse, resolve}, log::flag_t::WARNING, string(path).c_str());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Address: \"%s\" is not found", log::flag_t::WARNING, string(path).c_str());
		#endif
	}
	// Выводим результат
	return result;
}
/**
 * @brief Функция рекурсивного получения файлов во всех подкаталогах
 *
 * @param path     путь до каталога
 * @param ext      расширение файла по которому идет фильтрация
 * @param recurse  флаг рекурсивного перебора каталогов
 * @param callback функция обратного вызова
 * @param resolve  флаг резолвинга символьных ссылок
 * @param handle   внешний объект каталога, если необходима поддержка пакетной обработки
 *
 */
void awh::fs::readdir(string_view path, string_view ext, const bool recurse, const function <void (const type_t, string_view)> & callback, const bool resolve, const handle_dir_t & handle) noexcept {
	/**
	 * Выполняем обход, который остановить нельзя
	 *
	 * @note Работа эта есть тот же обход, у которого отклик всегда велит продолжать.
	 *       Держать для неё своё устройство незачем - разошлись бы они не видом, а
	 *       поведением, и всякая находка чинилась бы дважды
	 *
	 */
	walkdir(path, ext, recurse, [&callback](const type_t type, string_view address) noexcept -> bool {
		// Выполняем функцию обратного вызова
		callback(type, address);
		// Велим продолжать обход
		return true;
	}, resolve, handle);
}
/**
 * @brief Функция рекурсивного чтения файлов во всех подкаталогах построчно
 *
 * @param path     путь до каталога
 * @param ext      расширение файла по которому идет фильтрация
 * @param recurse  флаг рекурсивного перебора каталогов
 * @param callback функция обратного вызова
 * @param resolve  флаг резолвинга символьных ссылок
 * @param handle   внешний объект каталога, если необходима поддержка пакетной обработки
 *
 */
void awh::fs::readdir(string_view path, string_view ext, const bool recurse, const function <void (const type_t, string_view, string_view)> & callback, const bool resolve, const handle_dir_t & handle) noexcept {
	// Если адрес каталога и расширение файлов переданы
	if(!path.empty() && (callback != nullptr)){
		// Выполняем извлечение актуального значения адреса
		const string & address = fullpath(path, resolve);
		// Если адрес получен правильный
		if(!address.empty() && (type(address) == type_t::DIR)){
			// Переходим по всему списку файлов в каталоге
			awh::fs::readdir(address, ext, recurse, [&](const type_t type, string_view filename) noexcept -> void {
				/**
				 * Определяем тип переданного пути
				 */
				switch(static_cast <uint8_t> (type)){
					// Если полный путь является ссылкой
					case static_cast <uint8_t> (type_t::LINK): {
						// Получаем полный путь файла
						const string & address = fullpath(filename, true);
						// Если полный путь является файлом
						if(awh::fs::type(address) == type_t::FILE){
							// Если расширение файла передано
							if(!ext.empty()){
								// Получаем путь до файла в нижнем регистре
								string_view path = address;
								// Получаем расширение файла
								const string & extension = fmk::format(".%s", string(ext).c_str());
								// Если расширение не выше полного адреса
								if(path.size() > extension.length()){
									// Если расширение файла найдено
									if(fmk::compare(filename.substr(filename.size() - extension.length(), extension.length()).data(), extension)){
										// Выполняем считывание всех строк текста
										readfile(path, [&](string_view text) noexcept -> void {
											// Если текст получен
											if(!text.empty())
												// Возвращаем функцию обратного вызова
												callback(type, filename, text);
										}, seek_t::BEGIN);
									}
								}
							// Если расширение файла не передано
							} else {
								// Выполняем считывание всех строк текста
								readfile(address, [&](string_view text) noexcept -> void {
									// Если текст получен
									if(!text.empty())
										// Возвращаем функцию обратного вызова
										callback(type, filename, text);
								}, seek_t::BEGIN);
							}
						}
					} break;
					// Если полный путь является файлом
					case static_cast <uint8_t> (type_t::FILE): {
						// Выполняем считывание всех строк текста
						readfile(filename, [&](string_view text) noexcept -> void {
							// Если текст получен
							if(!text.empty())
								// Возвращаем функцию обратного вызова
								callback(type, filename, text);
						}, seek_t::BEGIN);
					} break;
				}
			}, resolve, handle);
		}
	// Если переданный адрес не является каталогом
	} else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Address: \"%s\" is not found", __PRETTY_FUNCTION__, {path, ext, recurse, resolve}, log::flag_t::WARNING, string(path).c_str());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Address: \"%s\" is not found", log::flag_t::WARNING, string(path).c_str());
		#endif
	}
}
/**
 * @brief Функция рекурсивного чтения файлов во всех подкаталогах бинарными блоками
 *
 * @param path     путь до каталога
 * @param ext      расширение файла по которому идет фильтрация
 * @param size     размер буфера для чтения файла
 * @param recurse  флаг рекурсивного перебора каталогов
 * @param callback функция обратного вызова
 * @param resolve  флаг резолвинга символьных ссылок
 * @param handle   внешний объект каталога, если необходима поддержка пакетной обработки
 *
 */
void awh::fs::readdir(string_view path, string_view ext, const size_t size, const bool recurse, const function <void (const type_t, string_view, const void *, const size_t)> & callback, const bool resolve, const handle_dir_t & handle) noexcept {
	// Если адрес каталога и расширение файлов переданы
	if(!path.empty() && (callback != nullptr)){
		// Выполняем извлечение актуального значения адреса
		const string & address = fullpath(path, resolve);
		// Если адрес получен правильный
		if(!address.empty() && (type(address) == type_t::DIR)){
			// Переходим по всему списку файлов в каталоге (нулевой размер блока скорректирует readfile)
			awh::fs::readdir(address, ext, recurse, [&](const type_t type, string_view filename) noexcept -> void {
				/**
				 * Определяем тип переданного пути
				 */
				switch(static_cast <uint8_t> (type)){
					// Если полный путь является ссылкой
					case static_cast <uint8_t> (type_t::LINK): {
						// Получаем полный путь файла
						const string & address = fullpath(filename, true);
						// Если полный путь является файлом
						if(awh::fs::type(address) == type_t::FILE){
							// Если расширение файла передано
							if(!ext.empty()){
								// Получаем путь до файла в нижнем регистре
								string_view path = address;
								// Получаем расширение файла
								const string & extension = fmk::format(".%s", string(ext).c_str());
								// Если расширение не выше полного адреса
								if(path.size() > extension.length()){
									// Если расширение файла найдено
									if(fmk::compare(filename.substr(filename.size() - extension.length(), extension.length()).data(), extension)){
										// Выполняем считывание всех строк текста
										readfile(path, size, [&](const void * buffer, const size_t size) noexcept -> void {
											// Буфер данных получен успешно
											if((buffer != nullptr) && (size > 0))
												// Возвращаем функцию обратного вызова
												callback(type, filename, buffer, size);
										}, seek_t::BEGIN);
									}
								}
							// Если расширение файла не передано
							} else {
								// Выполняем считывание всех строк текста
								readfile(address, size, [&](const void * buffer, const size_t size) noexcept -> void {
									// Буфер данных получен успешно
									if((buffer != nullptr) && (size > 0))
										// Возвращаем функцию обратного вызова
										callback(type, filename, buffer, size);
								}, seek_t::BEGIN);
							}
						}
					} break;
					// Если полный путь является файлом
					case static_cast <uint8_t> (type_t::FILE): {
						// Выполняем считывание всех строк текста
						readfile(filename, size, [&](const void * buffer, const size_t size) noexcept -> void {
							// Буфер данных получен успешно
							if((buffer != nullptr) && (size > 0))
								// Возвращаем функцию обратного вызова
								callback(type, filename, buffer, size);
						}, seek_t::BEGIN);
					} break;
				}
			}, resolve, handle);
		}
	// Если переданный адрес не является каталогом
	} else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Address: \"%s\" is not found", __PRETTY_FUNCTION__, {path, ext, size, recurse, resolve}, log::flag_t::WARNING, string(path).c_str());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Address: \"%s\" is not found", log::flag_t::WARNING, string(path).c_str());
		#endif
	}
}

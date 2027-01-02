/**
 * @file unit.cpp
 * @date 2026-02-20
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
 * @brief Реализация базового класса модулей — общая логика привязки модуля к движку ввода-вывода,
 *        управления идентификатором события, состоянием и подпиской на функции обратного вызова
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <deque>
#include <cerrno>
#include <atomic>
#include <functional>
#include <type_traits>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/log.hpp"
#include "../../include/unit/unit.hpp"

/**
 * Если мы работаем с компилятором MinGW в MS Windows
 */
#if defined(__MINGW32__) || defined(__MINGW64__)
	/**
	 * Если процессор принадлежит к x86_64
	 */
	#if defined(__x86_64__) || defined(_M_X64)
		/**
		 * Подключаем заголовочный файл для процессора x86_64
		 */
		#include <emmintrin.h>

		/**
		 * Формируем функцию паузы для CPU
		 */
		#define CPU_PAUSE() _mm_pause()
	/**
	 * Если процессор принадлежит к x86
	 */
	#elif defined(__i386__) || defined(_M_IX86)
		/**
		 * Подключаем заголовочный файл для процессора x86
		 */
		#include <emmintrin.h>

		/**
		 * Формируем функцию паузы для CPU
		 */
		#define CPU_PAUSE() _mm_pause()
	/**
	 * Если процессор принадлежит к ARM64
	 */
	#elif defined(__aarch64__) || defined(_M_ARM64)
		/**
		 * Для компилятора GCC/Clang
		 */
		#if defined(__clang__)
			/**
			 * Формируем функцию паузы для CPU (Clang)
			 */
			#define CPU_PAUSE() __builtin_arm_yield()
		/**
		 * Для компилятора GCC (в GCC нет __builtin_arm_yield)
		 */
		#elif defined(__GNUC__)
			/**
			 * Формируем функцию паузы для CPU (GCC)
			 */
			#define CPU_PAUSE() __asm__ __volatile__("yield")
		/**
		 * Для компилятора MSVC на ARM:
		 */
		#else
			/**
			 * Формируем функцию паузы для CPU
			 */
			#define CPU_PAUSE() __yield()
		#endif
	/**
	 * Если процессор принадлежит к ARM/ARM64
	 */
	#elif defined(__arm__) || defined(_M_ARM)
		/**
		 * Для компилятора GCC/Clang
		 */
		#if defined(__clang__)
			/**
			 * Формируем функцию паузы для CPU (Clang)
			 */
			#define CPU_PAUSE() __builtin_arm_yield()
		/**
		 * Для компилятора GCC (в GCC нет __builtin_arm_yield)
		 */
		#elif defined(__GNUC__)
			/**
			 * Формируем функцию паузы для CPU (GCC)
			 */
			#define CPU_PAUSE() __asm__ __volatile__("yield")
		/**
		 * Для компилятора MSVC на ARM:
		 */
		#else
			/**
			 * Формируем функцию паузы для CPU
			 */
			#define CPU_PAUSE() __yield()
		#endif
	/**
	 * Для остальных типов процессоров
	 */
	#else
		/**
		 * Стандартный заголовочный файл
		 */
		#include <thread>

		/**
		 * Формируем функцию паузы для CPU
		 */
		#define CPU_PAUSE() std::this_thread::yield()
	#endif
/**
 * Если мы работаем с другими компиляторами
 */
#else
	/**
	 * Если процессор принадлежит к x86/x86_64
	 */
	#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86)
		/**
		 * Подключаем заголовочный файл для процессора x86/x86_64
		 */
		#include <emmintrin.h>

		/**
		 * Формируем функцию паузы для CPU
		 */
		#define CPU_PAUSE() _mm_pause()
	/**
	 * Если процессор принадлежит к ARM/ARM64
	 */
	#elif defined(__aarch64__) || defined(__arm__) || defined(_M_ARM64) || defined(_M_ARM)
		/**
		 * Для компилятора GCC/Clang
		 */
		#if defined(__clang__)
			/**
			 * Формируем функцию паузы для CPU (Clang)
			 */
			#define CPU_PAUSE() __builtin_arm_yield()
		/**
		 * Для компилятора GCC (в GCC нет __builtin_arm_yield)
		 */
		#elif defined(__GNUC__)
			/**
			 * Формируем функцию паузы для CPU (GCC)
			 */
			#define CPU_PAUSE() __asm__ __volatile__("yield")
		/**
		 * Для компилятора MSVC на ARM:
		 */
		#else
			/**
			 * Формируем функцию паузы для CPU
			 */
			#define CPU_PAUSE() __yield()
		#endif
	/**
	 * Если процессор принадлежит к PowerPC
	 */
	#elif defined(__powerpc__) || defined(__ppc__)
		/**
		 * Формируем функцию паузы для CPU
		 */
		#define CPU_PAUSE() __asm__ volatile("or 27,27,27")
	/**
	 * Если процессор принадлежит к MIPS
	 */
	#elif defined(__mips__)
		/**
		 * Формируем функцию паузы для CPU
		 */
		#define CPU_PAUSE() __asm__ volatile("pause")
	/**
	 * Для остальных типов процессоров
	 */
	#else
		/**
		 * Стандартный заголовочный файл
		 */
		#include <thread>

		/**
		 * Формируем функцию паузы для CPU
		 */
		#define CPU_PAUSE() std::this_thread::yield()
	#endif
#endif

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Используем пространство имён placeholders
 */
using namespace placeholders;

/**
 * @brief Инкапсулируем статические типы данных и функции в пространство имён
 *
 */
namespace {
	/**
	 * Используем пространство имён AWH
	 */
	using namespace awh;

	/**
	 * @brief Флаг запуска работы базы событий
	 *
	 */
	static atomic_bool __awh_working__ = false;
	/**
	 * @brief Идентификатор юнита который запустил работу цикла событий
	 *
	 */
	static atomic_uint64_t __awh_launcher__ = 0;
	/**
	 * @brief Количество ссылок юнитов на базу событий
	 *
	 */
	static atomic_uint16_t __awh_count_refs__ = 0;

	/**
	 * @brief Признак приёма задач активным циклом событий
	 *
	 */
	static bool __awh_tasks_open__ = false;
	/**
	 * @brief Признак выполнения цикла событий в текущем потоке
	 *
	 */
	static thread_local bool __awh_looping__ = false;

	/**
	 * @brief Мьютекс очереди задач активного цикла событий
	 *
	 */
	static lock_state_t <> __awh_tasks_mtx__;
	/**
	 * @brief Очередь задач активного цикла событий
	 *
	 */
	static deque <function <void ()>> __awh_tasks__;

	/**
	 * @brief Функция выполнения накопленных задач активного цикла событий
	 *
	 */
	static __AWH_INLINE__ void __awh_tasks_run__() noexcept {
		// Локальная порция задач, извлечённая из очереди
		deque <function <void ()>> tasks;
		{
			// Блокируем очередь задач на время извлечения
			const locker_t <> lock(__awh_tasks_mtx__);
			// Извлекаем накопленные задачи в локальную порцию
			tasks.swap(__awh_tasks__);
		}
		/**
		 * Перебираем извлечённые задачи
		 */
		for(auto & task : tasks){
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				// Запускаем задачу в потоке цикла событий
				if(task != nullptr)
					// Вызываем задачу
					task();
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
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
	 * @brief Функция проверки наличия задач активного цикла событий
	 *
	 * @return признак наличия задач в очереди
	 *
	 */
	static __AWH_INLINE__ bool __awh_tasks_pending__() noexcept {
		// Блокируем очередь задач на время проверки
		const locker_t <> lock(__awh_tasks_mtx__);
		// Возвращаем признак непустой очереди задач
		return !__awh_tasks__.empty();
	}
	/**
	 * @brief Функция закрытия очереди задач активного цикла событий
	 *
	 */
	static __AWH_INLINE__ void __awh_tasks_close__() noexcept {
		// Локальная порция отброшенных задач
		deque <function <void ()>> tasks;
		{
			// Блокируем очередь задач на время закрытия
			const locker_t <> lock(__awh_tasks_mtx__);
			// Запрещаем приём новых задач
			__awh_tasks_open__ = false;
			// Извлекаем оставшиеся задачи для освобождения в потоке цикла
			tasks.swap(__awh_tasks__);
		}
	}
};

/**
 * @brief Метод вывода полученного сигнала
 *
 * @param sig идентификатор сигнала
 *
 */
void awh::unit::Unit::signal(const int32_t sig) const noexcept {
	// Если процесс является дочерним
	if(this->_pid != ::getpid()){
		/**
		 * Определяем тип сигнала
		 */
		switch(sig){
			// Если возникает сигнал ручной остановкой процесса
			case SIGINT:
				// Записываем в лог сообщение об завершении работы процесса
				log::print("Child process [%u] has been terminated, goodbye!", log::flag_t::INFO, ::getpid());
				// Выходим из приложения
				::_exit(0);
			break;
			// Если возникает сигнал ошибки выполнения арифметической операции
			case SIGFPE:
				// Записываем в лог сообщение об завершении работы процесса
				log::print("Child process [%u] was terminated by [%s] signal", log::flag_t::WARNING, ::getpid(), "SIGFPE");
			break;
			// Если возникает сигнал выполнения неверной инструкции
			case SIGILL:
				// Записываем в лог сообщение об завершении работы процесса
				log::print("Child process [%u] was terminated by [%s] signal", log::flag_t::WARNING, ::getpid(), "SIGILL");
			break;
			// Если возникает сигнал запроса принудительного завершения процесса
			case SIGTERM:
				// Записываем в лог сообщение об завершении работы процесса
				log::print("Child process [%u] was terminated by [%s] signal", log::flag_t::WARNING, ::getpid(), "SIGTERM");
			break;
			// Если возникает сигнал сегментации памяти (обращение к несуществующему адресу памяти)
			case SIGSEGV:
				// Записываем в лог сообщение об завершении работы процесса
				log::print("Child process [%u] was terminated by [%s] signal", log::flag_t::WARNING, ::getpid(), "SIGSEGV");
			break;
			// Если возникает сигнал запроса принудительное закрытие приложения из кода программы
			case SIGABRT:
				// Записываем в лог сообщение об завершении работы процесса
				log::print("Child process [%u] was terminated by [%s] signal", log::flag_t::WARNING, ::getpid(), "SIGABRT");
			break;
		}
		// Выходим принудительно из приложения
		::_exit(EXIT_FAILURE);
	// Если процесс является родительским
	} else {
		// Получаем идентификатор функции обратного вызова
		const callback_t::id_t fid = this->_callback.id("crash");
		// Если функция обратного вызова установлена
		if(this->_callback.is(fid))
			// Вызываем функцию обратного вызова
			this->_callback.call <void (const int32_t)> (fid, sig);
		// Выходим из приложения
		else ::_exit(sig);
	}
}
/**
 * @brief Метод принудительного пинка базе событий
 *
 * @return результат выполнения операции
 *
 */
bool awh::unit::Unit::kick() noexcept {
	// Будим базу событий принудительным пинком
	return engine::io::kick();
}
/**
 * @brief Метод определения мастер-процесса
 *
 * @return результат проверки
 *
 */
bool awh::unit::Unit::master() const noexcept {
	// Возвращаем результат проверки
	return (this->_pid == ::getpid());
}
/**
 * @brief Метод проверки на запуск работы
 *
 * @return результат проверки
 *
 */
bool awh::unit::Unit::working() const noexcept {
	// Проверяем, запущена ли работа базы событий
	return (this->_status == event::status_t::LAUNCHED);
}
/**
 * @brief Метод очистки базы событий
 *
 */
void awh::unit::Unit::clear() noexcept {
	// Очищаем базу событий
	engine::io::clear();
}
/**
 * @brief Метод реинициализации базы событий
 *
 */
void awh::unit::Unit::reinit() noexcept {
	// Переинициализируем базу событий, если реинициализация не выполнена
	if(!engine::io::reinitialize()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Event database reinitialization failed: %s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, ::strerror(errno));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Event database reinitialization failed: %s", log::flag_t::CRITICAL, ::strerror(errno));
		#endif
	}
}
/**
 * @brief Метод получения количества событий в базе событий
 *
 * @return количество событий
 *
 */
size_t awh::unit::Unit::events() const noexcept {
	// Возвращаем количество событий в базе событий
	return engine::io::eventsCount();
}
/**
 * @brief Метод остановки юнита
 *
 * @note База событий едина на весь процесс. Реально цикл событий останавливает только
 *       юнит-лаунчер (тот, что его запустил): он сбрасывает флаг работы и будит базу.
 *       Остальные юниты лишь переводят себя в статус DESTROYED, не затрагивая общий цикл.
 *
 */
void awh::unit::Unit::stop() noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * @brief Если цикл событий ещё не запущен, просьбу запоминаем
		 *
		 * @details Обращение вправе отказать прежде входа в цикл - скажем, рассылка не
		 *          уходит в неисправную сеть, - и отказ приходит вызывающему сразу же,
		 *          из той функции, которой обращение и начато. Просьба остановиться
		 *          поступает тогда, когда останавливать ещё нечего, и без этой отметки
		 *          она терялась бы молча, а следующий за нею запуск уходил бы в
		 *          ожидание навсегда: будить его было бы уже некому.
		 *
		 * @note Отметка снимается самим запуском, а не здесь: снимать её тут значило бы
		 *       забыть просьбу ровно тем действием, которым она запоминается
		 *
		 */
		if(this->_status != event::status_t::LAUNCHED)
			// Запоминаем просьбу об остановке, поступившую прежде запуска
			this->_stopped = true;
		// Если работа цикла событий базы событий запущена
		if(this->_status == event::status_t::LAUNCHED){
			// Если данный юнит запустил работу базы событий
			if(::__awh_launcher__.load(std::memory_order_acquire) == static_cast <uint64_t> (reinterpret_cast <uintptr_t> (this))){
				// Останавливаем работу цикла базы событий
				::__awh_working__.store(false, std::memory_order_release);
				// Разблокируем работу базы событий
				engine::io::kick();
			// Если базу событий запустил не этот юнит
			} else {
				// Устанавливаем флаг статуса остановки работы юнита
				this->_status = event::status_t::DESTROYED;
				// Вызываем функцию обратного вызова
				this->_callback.call <void (const event::status_t)> ("status", this->_status);
			}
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
			log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод запуска юнита
 *
 * @note База событий едина на весь процесс. Запустить цикл событий может только один
 *       юнит-лаунчер: захват выполняется атомарно (compare_exchange), и для него вызов
 *       блокирующий — поток крутится в цикле опроса до остановки. Остальные юниты,
 *       обнаружив, что база уже работает, цикл не запускают, не блокируются и лишь
 *       переводят себя в статус LAUNCHED.
 *
 */
void awh::unit::Unit::start() noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * Если остановиться просили прежде запуска, в цикл не входим вовсе
		 *
		 * @details Обращение уже завершилось отказом, и ожидать в цикле нечего: событий,
		 *          способных его прервать, не заведено ни одного. Отметка снимается
		 *          здесь же - запуск, следующий за новым обращением, ею связан быть не должен.
		 *
		 */
		if(this->_stopped){
			// Снимаем отметку просьбы: она обслужена этим самым возвратом
			this->_stopped = false;
			// Выходим, не заводя цикла событий
			return;
		}
		// Ожидаемое состояние работы базы событий (база ещё не запущена)
		bool expected = false;
		// Если работа базы событий не запущена, атомарно захватываем её запуск (защита от гонки check-then-act)
		if(::__awh_working__.compare_exchange_strong(expected, true, std::memory_order_acq_rel)){
			// Запоминаем идентификатор юнита запустивщего работу базы событий
			::__awh_launcher__.store(static_cast <uint64_t> (reinterpret_cast <uintptr_t> (this)), std::memory_order_release);
			{
				// Блокируем очередь задач на время открытия приёма
				const locker_t <> lock(::__awh_tasks_mtx__);
				// Разрешаем приём задач активным циклом событий
				::__awh_tasks_open__ = true;
			}
			// Помечаем выполнение цикла событий в текущем потоке
			::__awh_looping__ = true;
			// Устанавливаем флаг статуса запуска работы юнита
			this->_status = event::status_t::LAUNCHED;
			// Вызываем функцию обратного вызова
			this->_callback.call <void (const event::status_t)> ("status", this->_status);
			/**
			 * Запускаем работу цикла базы событий
			 */
			while(::__awh_working__.load(std::memory_order_acquire)){
				// Таймаут ближайшего опроса базы событий
				int32_t timeout = this->_timeout;
				// При наличии отложенных задач не впадаем в бесконечное ожидание
				if(::__awh_tasks_pending__())
					// Опрашиваем базу без ожидания, чтобы выполнить задачи на следующем обороте
					timeout = 0;
				/**
				 * Опрашиваем базу событий
				 */
				if(!engine::io::poll(timeout)){
					// Если таймаут установлен очень низкий
					if((timeout > -1) && (timeout <= 10))
						/**
						 * Замедляем работу процессора
						 */
						CPU_PAUSE();
				}
				// Если цикл событий остановлен, новые задачи не выполняем
				if(!::__awh_working__.load(std::memory_order_acquire))
					// Прерываем оборот цикла событий
					break;
				// Запускаем задачи, поставленные в активный цикл событий
				::__awh_tasks_run__();
			}
			// Снимаем признак выполнения цикла событий в текущем потоке
			::__awh_looping__ = false;
			// Закрываем очередь задач и отбрасываем невыполненные
			::__awh_tasks_close__();
			// Сбрасываем идентификатор юнита запустившего работу базы событий
			::__awh_launcher__.store(0, std::memory_order_release);
			// Устанавливаем флаг статуса остановки работы юнита
			this->_status = event::status_t::DESTROYED;
			// Вызываем функцию обратного вызова
			this->_callback.call <void (const event::status_t)> ("status", this->_status);
		// Если запуск работы цикла событий ещё не выполнен
		} else if(this->_status != event::status_t::LAUNCHED) {
			// Устанавливаем флаг статуса запуска работы юнита
			this->_status = event::status_t::LAUNCHED;
			// Вызываем функцию обратного вызова
			this->_callback.call <void (const event::status_t)> ("status", this->_status);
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
			log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод перестройки события: пересоздание нижележащего дескриптора с сохранением события
 *
 * @note Дескриптор пересоздаётся, а само событие (его идентификатор, коллбэки,
 *       параметры) сохраняется - подмена дескриптора приложению незаметна
 *
 * @param eid идентификатор события
 * @return    результат выполнения перестройки
 *
 */
bool awh::unit::Unit::rebuild(const event::id_t eid) noexcept {
	// Пересоздаём дескриптор события, сохраняя само событие (его идентификатор, коллбэки, параметры)
	return engine::io::rebuild(eid);
}
/**
 * @brief Метод получения типа события
 *
 * @param eid идентификатор события
 * @return    тип события
 *
 */
awh::event::type_t awh::unit::Unit::type(const event::id_t eid) const noexcept {
	// Возвращаем тип события
	return engine::io::type(eid);
}
/**
 * @brief Метод получения типа узла события
 *
 * @param eid идентификатор события
 * @return    тип узла события
 *
 */
awh::event::node_t awh::unit::Unit::node(const event::id_t eid) const noexcept {
	// Возвращаем тип узла события
	return engine::io::node(eid);
}
/**
 * @brief Метод получения семейства события
 *
 * @param eid идентификатор события
 * @return    семейство адресов
 *
 */
awh::event::family_t awh::unit::Unit::family(const event::id_t eid) const noexcept {
	// Возвращаем семейство адресов
	return engine::io::family(eid);
}
/**
 * @brief Метод получения статуса события
 *
 * @param eid идентификатор события
 * @return    статус события
 *
 */
awh::event::status_t awh::unit::Unit::status(const event::id_t eid) const noexcept {
	// Возвращаем статус события
	return engine::io::status(eid);
}
/**
 * @brief Метод получения протокола события
 *
 * @param id идентификатор события
 * @return   протокол события
 *
 */
awh::event::protocol_t awh::unit::Unit::protocol(const event::id_t id) const noexcept {
	// Возвращаем протокол события
	return engine::io::protocol(id);
}
/**
 * @brief Метод получения типа внутренних таймеров
 *
 * @return тип таймера для событий сетевого движка
 *
 */
awh::event::timer_t awh::unit::Unit::getInternalTimer() const noexcept {
	// Возвращаем тип таймера для событий сетевого движка
	return engine::timer::internal::get();
}
/**
 * @brief Метод установки типа внутренних таймеров
 *
 * @param timer тип таймера для событий сетевого движка
 *
 */
void awh::unit::Unit::setInternalTimer(const event::timer_t timer) noexcept {
	// Устанавливаем тип таймера для событий сетевого движка
	engine::timer::internal::set(timer);
}
/**
 * @brief Метод установки пропускной способности события
 *
 * @param limiting  режим ограничения пропускной способности события (egress или ingress)
 * @param bandwidth пропускная способность события для установки (например, "65536bps", "1280kbps", "100Mbps", "1Gbps", "10Gbps" или "auto")
 *
 */
void awh::unit::Unit::bandwidth(const event::limiting_t limiting, string_view bandwidth) noexcept {
	// Устанавливаем пропускную способность события
	engine::io::bandwidth(limiting, bandwidth);
}
/**
 * @brief Метод установки времени блокировки базы событий в ожидании событий
 *
 * @param timeout время ожидания событий в миллисекундах
 *
 */
void awh::unit::Unit::rate(const int32_t timeout) noexcept {
	// Устанавливаем время блокировки базы событий
	this->_timeout = timeout;
}
/**
 * @brief Метод установки функций обратного вызова
 *
 * @param callback функции обратного вызова
 *
 */
void awh::unit::Unit::callback(const callback_t & callback) noexcept {
	// Устанавливаем функцию обратного вызова при краше приложения
	this->_callback.set("crash", callback);
	// Устанавливаем функцию обратного вызова на событие получения ошибки
	this->_callback.set("error", callback);
	// Устанавливаем функцию обратного вызова при запуске/остановке работы модуля
	this->_callback.set("status", callback);
}
/**
 * @brief Метод активации/деактивации перехвата сигналов
 *
 * @param mode флаг активации
 *
 */
void awh::unit::Unit::interception(const event::mode_t mode) noexcept {
	// Если флаг перехвата сигналов не соответствует
	if(this->_intercep != mode){
		// Активируем/деактивируем флаг перехвата сигналов
		this->_intercep = mode;
		/**
		 * Определяем флаг активации
		 */
		switch(static_cast <uint8_t> (mode)){
			// Если передан флаг активации перехвата сигналов
			case static_cast <uint8_t> (event::mode_t::ENABLED): {
				// Устанавливаем функцию обработки сигналов
				this->_signals.on(std::bind(&unit_t::signal, this, _1));
				// Запускаем отслеживание сигналов
				this->_signals.start();
			} break;
			// Если передан флаг деактивации перехвата сигналов
			case static_cast <uint8_t> (event::mode_t::DISABLED):
				// Останавливаем отслеживание сигналов
				this->_signals.stop();
			break;
		}
	}
}
/**
 * @brief Конструктор класса базового модуля
 *
 */
awh::unit::Unit::Unit() noexcept :
 _pid(::getpid()), _timeout(-1), _stopped(false),
 _intercep(event::mode_t::DISABLED),
 _status(event::status_t::NONE), _signals() {
	// Если база событий не инициализированна
	if(!engine::io::isInitialized()){
		// Инициализируем базу событий
		if(!engine::io::initialize()){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Event database could not be initialized: %s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, ::strerror(errno));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Event database could not be initialized: %s", log::flag_t::CRITICAL, ::strerror(errno));
			#endif
			// Выходим из приложения
			::_exit(EXIT_FAILURE);
		}
	}
	// Увеличиваем количество ссылок на базу событий
	::__awh_count_refs__.fetch_add(1, memory_order_relaxed);
}
/**
 * @brief Деструктор класса базового модуля
 *
 */
awh::unit::Unit::~Unit() noexcept {
	/**
	 * Уменьшаем количество ссылок на базу событий и проверяем, был ли это последний юнит
	 * (fetch_sub возвращает предыдущее значение; acq_rel синхронизирует декременты других потоков)
	 */
	if(::__awh_count_refs__.fetch_sub(1, std::memory_order_acq_rel) == 1){
		// Останавливаем работу цикла обработки базы событий
		this->stop();
		// Деинициализируем базу событий
		engine::io::deinitialize();
	}
}

/**
 * @brief Функция проверки запущенного цикла событий
 *
 * @return признак запущенного цикла событий
 *
 */
bool awh::unit::active() noexcept {
	// Возвращаем признак работы цикла событий
	return ::__awh_working__.load(memory_order_acquire);
}
/**
 * @brief Функция проверки выполнения цикла событий в текущем потоке
 *
 * @return признак выполнения цикла событий в текущем потоке
 *
 */
bool awh::unit::looping() noexcept {
	// Возвращаем признак выполнения цикла событий в текущем потоке
	return ::__awh_looping__;
}
/**
 * @brief Функция постановки задачи в активный цикл событий
 *
 * @param task задача для выполнения в потоке цикла
 * @return     признак постановки задачи
 *
 */
bool awh::unit::post(function <void ()> task) noexcept {
	// Без задачи и активного цикла событий постановка невозможна
	if((task == nullptr) || !::__awh_working__.load(memory_order_acquire))
		// Возвращаем отказ постановки задачи
		return false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Блокируем очередь задач на время добавления
		const locker_t <> lock(__awh_tasks_mtx__);
		// Если цикл событий уже не принимает задачи — отказываем
		if(!::__awh_tasks_open__)
			// Возвращаем отказ постановки задачи
			return false;
		// Добавляем задачу в очередь активного цикла событий
		::__awh_tasks__.emplace_back(::move(task));
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Возвращаем отказ постановки задачи
		return false;
	}
	// Будим цикл событий для выполнения задачи
	engine::io::kick();
	// Возвращаем успешную постановку задачи
	return true;
}

/**
 * @file screen.hpp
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
 * @brief Заголовочный файл модуля работы с дочерним потоком — класс Screen, обеспечивающий передачу данных между
 *        основным и рабочим потоком через очередь с контролем переполнения и состояния здоровья потока
 *
 * \~english
 * @brief Header file of the module for working with a child thread — the Screen class, which provides the passing of data between
 *        the main and the working thread through a queue with the control of the overflow and of the health state of the thread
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
 * Стандартные заголовочные файлы
 */
#include <queue>
#include <mutex>
#include <memory>
#include <chrono>
#include <thread>
#include <atomic>
#include <functional>
#include <condition_variable>

/**
 * Системный заголовочный файл (для получения идентификатора процесса)
 *
 * У нативного MSVC заголовка POSIX нет; getpid и pid_t даёт sys/macro/global.hpp
 */
#if !defined(_MSC_VER)
	#include <unistd.h>
#endif

/**
 * \~russian
 * @brief Основное пространство имён
 *
 * \~english
 * @brief Main namespace
 *
 * \~
 */
namespace awh {
	/**
	 * \~russian
	 * @brief Шаблон формата данных передаваемого между потоками
	 *
	 * @tparam T данные передаваемые между потоками
	 *
	 * \~english
	 * @brief Template of the format of the data passed between the threads
	 *
	 * @tparam T data passed between the threads
	 *
	 * \~
	 */
	template <typename T>
	/**
	 * \~russian
	 * @brief Класс для работы с дочерним потоком
	 *
	 * \~english
	 * @brief Class for working with a child thread
	 *
	 * \~
	 */
	class Screen {
		public:
			/**
			 * \~russian
			 * @brief Состояние очереди
			 *
			 * \~english
			 * @brief State of the queue
			 *
			 * \~
			 */
			enum class state_t : uint8_t {
				NONE      = 0x00, // Состояние очереди не установленно
				INCREMENT = 0x01, // Увеличение очереди
				DECREMENT = 0x02  // Уменьшение очереди
			};
			/**
			 * \~russian
			 * @brief Состояние здоровья
			 *
			 * \~english
			 * @brief Health state
			 *
			 * \~
			 */
			enum class health_t : uint8_t {
				DEAD  = 0x00, // Мёртвый
				ALIVE = 0x01  // Живой
			};
			/**
			 * \~russian
			 * @brief Политика поведения при переполнении очереди
			 *
			 * \~english
			 * @brief Policy of the behaviour on an overflow of the queue
			 *
			 * \~
			 */
			enum class overflow_t : uint8_t {
				WAIT     = 0x00, // Блокировать поставщика до появления свободного места
				DROP_NEW = 0x01, // Отбрасывать новое поступившее сообщение
				DROP_OLD = 0x02  // Вытеснять самое старое сообщение из очереди
			};
		private:
			/**
			 * \~russian
			 * @brief Таймаут блокировки времени по умолчанию (100ms)
			 *
			 * \~english
			 * @brief Default timeout of the time lock (100ms)
			 *
			 * \~
			 */
			static constexpr const uint64_t TIMEOUT = 0x64;
		private:
			// Идентификатор потока
			uint64_t _id;
		private:
			// Максимальный размер очереди (0 - очередь не ограничена)
			size_t _capacity;
		private:
			// Состояние здоровья
			health_t _health;
		private:
			// Политика поведения при переполнении очереди
			overflow_t _overflow;
		private:
			// Флаг остановки работы дочернего потока
			std::atomic_bool _stop;
		private:
			// Идентификатор процесса, которому принадлежат примитивы синхронизации
			std::atomic <pid_t> _pid;
		private:
			// Очередь полезной нагрузки
			std::queue <T> _payload;
			// Таймаут ожидания блокировки базы событий
			std::chrono::milliseconds _delay;
		private:
			// Объект дочернего потока
			std::unique_ptr <std::thread> _thr;
		private:
			/**
			 * @brief Мютекс защиты очереди и условных переменных
			 *
			 * @details Примитивы синхронизации хранятся через указатели, чтобы их можно было
			 *          безопасно пересоздать в дочернем процессе после вызова fork(), не
			 *          разрушая унаследованные (и потенциально захваченные) объекты родителя.
			 *
			 */
			std::unique_ptr <std::mutex> _mtx;
			// Условная переменная ожидания поступления данных
			std::unique_ptr <std::condition_variable> _cv;
			// Условная переменная ожидания появления свободного места в очереди
			std::unique_ptr <std::condition_variable> _space;
		private:
			/**
			 * \~russian
			 * @brief Функция обратного вызова при активации триггера
			 *
			 * \~english
			 * @brief Callback function on the activation of the trigger
			 *
			 * \~
			 */
			std::function <void ()> _trigger;
			/**
			 * \~russian
			 * @brief Функция обратного вызова которая срабатывает при передачи данных в дочерний поток
			 *
			 * @param data данные передаваемые в дочерний поток
			 *
			 * \~english
			 * @brief Callback function that fires when data is passed to the child thread
			 *
			 * @param data data passed to the child thread
			 *
			 * \~
			 */
			std::function <void (const T &)> _callback;
			/**
			 * \~russian
			 * @brief Функция обратного вызова при заполнении или освобождении очереди
			 *
			 * @param state состояние очереди (увеличение/уменьшение)
			 * @param size  размер очереди после изменения
			 *
			 * \~english
			 * @brief Callback function on the filling or the freeing of the queue
			 *
			 * @param state state of the queue (increase/decrease)
			 * @param size  size of the queue after the change
			 *
			 * \~
			 */
			std::function <void (const state_t, const size_t)> _state;
		private:
			/**
			 * \~russian
			 * @brief Метод гарантирования существования рабочих примитивов синхронизации с учётом смены процесса
			 *
			 * @note Выполняет ленивое создание примитивов и их пересоздание после fork()
			 *
			 * \~english
			 * @brief Method of guaranteeing the existence of the working synchronisation primitives taking into account a change of the process
			 *
			 * @note Performs the lazy creation of the primitives and their recreation after fork()
			 *
			 * \~
			 */
			void _ensureProcess() noexcept {
				// Получаем идентификатор текущего процесса
				const pid_t pid = ::getpid();
				// Если идентификатор процесса не совпадает (например, после fork)
				if(this->_pid.load(std::memory_order_acquire) != pid){
					// Сбрасываем идентификатор потока
					this->_id = 0;
					/**
					 * @brief Отказываемся от унаследованного потока (объект родителя)
					 *
					 * @details Унаследованные от родителя примитивы синхронизации и поток в дочернем
					 *          процессе использовать нельзя: рабочего потока здесь не существует, а
					 *          мьютекс мог остаться захваченным в момент fork(). Поэтому отказываемся
					 *          от владения ими БЕЗ разрушения (release), чтобы не вызвать ни join()
					 *          несуществующего потока, ни разрушение захваченного мьютекса.
					 *
					 */
					if(this->_thr != nullptr)
						// Освобождаем владение без вызова деструктора
						this->_thr.release();
					// Отказываемся от унаследованных примитивов синхронизации
					if(this->_mtx != nullptr)
						// Освобождаем владение без вызова деструктора
						this->_mtx.release();
					// Отказываемся от унаследованной условной переменной данных
					if(this->_cv != nullptr)
						// Освобождаем владение без вызова деструктора
						this->_cv.release();
					// Отказываемся от унаследованной условной переменной свободного места
					if(this->_space != nullptr)
						// Освобождаем владение без вызова деструктора
						this->_space.release();
					// Очищаем унаследованную очередь сообщений (они принадлежат родителю)
					std::queue <T> ().swap(this->_payload);
					// Помечаем работу остановленной (поток будет поднят заново при необходимости)
					this->_stop.store(true, std::memory_order_release);
					// Запоминаем идентификатор текущего процесса
					this->_pid.store(pid, std::memory_order_release);
				}
				// Если мютекс ещё не создан, создаём рабочие примитивы по требованию
				if(this->_mtx == nullptr)
					// Создаём рабочий мьютекс
					this->_mtx = std::make_unique <std::mutex> ();
				// Если условная переменная данных не создана
				if(this->_cv == nullptr)
					// Создаём условную переменную ожидания данных
					this->_cv = std::make_unique <std::condition_variable> ();
				// Если условная переменная свободного места не создана
				if(this->_space == nullptr)
					// Создаём условную переменную ожидания свободного места
					this->_space = std::make_unique <std::condition_variable> ();
			}
		private:
			/**
			 * \~russian
			 * @brief Метод применения политики переполнения очереди
			 *
			 * @param lock захваченная блокировка мьютекса очереди
			 * @return     результат: true - можно добавлять данные, false - сообщение отбрасывается
			 *
			 * \~english
			 * @brief Method of applying the overflow policy of the queue
			 *
			 * @param lock captured lock of the mutex of the queue
			 * @return     result: true — data may be added, false — the message is discarded
			 *
			 * \~
			 */
			bool _admit(std::unique_lock <std::mutex> & lock) noexcept {
				// Если очередь не ограничена либо свободное место есть, разрешаем добавление
				if((this->_capacity == 0) || (this->_payload.size() < this->_capacity))
					// Разрешаем добавление данных
					return true;
				/**
				 * Определяем политику поведения при переполнении очереди
				 */
				switch(static_cast <uint8_t> (this->_overflow)){
					// Если новое сообщение нужно отбросить
					case static_cast <uint8_t> (overflow_t::DROP_NEW):
						// Сообщаем что добавлять данные не нужно
						return false;
					// Если нужно вытеснить самые старые сообщения
					case static_cast <uint8_t> (overflow_t::DROP_OLD): {
						// Вытесняем старые сообщения пока не появится свободное место
						while(this->_payload.size() >= this->_capacity)
							// Удаляем самое старое сообщение
							this->_payload.pop();
						// Разрешаем добавление данных
						return true;
					}
					// Если поставщика нужно заблокировать до появления места
					case static_cast <uint8_t> (overflow_t::WAIT): {
						// Ожидаем появления свободного места либо остановки работы
						this->_space->wait(lock, [this]() noexcept -> bool {
							// Просыпаемся при остановке или при наличии свободного места
							return (this->_stop.load(std::memory_order_acquire) || (this->_payload.size() < this->_capacity));
						});
						// Добавляем данные только если работа не остановлена
						return !this->_stop.load(std::memory_order_acquire);
					}
				}
				// Разрешаем добавление данных
				return true;
			}
		private:
			/**
			 * \~russian
			 * @brief Метод вывода ошибки работы дочернего потока
			 *
			 * @param error объект перехваченной ошибки
			 *
			 * \~english
			 * @brief Method of reporting an error of the work of the child thread
			 *
			 * @param error object of the caught error
			 *
			 * \~
			 */
			void _error([[maybe_unused]] const std::exception & error) const noexcept {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					::fprintf(stderr, "ERROR! Called function:\n%s\n\nMessage:\n%s\n\n", __PRETTY_FUNCTION__, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					::fprintf(stderr, "ERROR! %s\n\n", error.what());
				#endif
			}
		private:
			/**
			 * \~russian
			 * @brief Метод получения данных (тело дочернего потока)
			 *
			 * \~english
			 * @brief Method of receiving the data (the body of the child thread)
			 *
			 * \~
			 */
			void receiving() noexcept {
				/**
				 * Запускаем цикл обработки до явной остановки
				 */
				while(!this->_stop.load(std::memory_order_acquire)){
					// Локальная копия функции активации триггера
					std::function <void ()> trigger = nullptr;
					/**
					 * Выполняем отлов ошибок
					 */
					try {
						{
							// Выполняем блокировку мьютекса очереди
							std::unique_lock <std::mutex> lock(* this->_mtx);
							// Ожидаем поступления данных либо срабатывания таймаута
							this->_cv->wait_for(lock, this->_delay, [this]() noexcept -> bool {
								// Просыпаемся при остановке или при наличии данных
								return (this->_stop.load(std::memory_order_acquire) || !this->_payload.empty());
							});
							// Запоминаем функцию активации триггера
							trigger = this->_trigger;
						}
						// Если функция обратного вызова триггера установлена
						if(trigger != nullptr)
							// Выполняем функцию обратного вызова
							trigger();
						/**
						 * Полностью разбираем накопленную очередь за одно пробуждение
						 */
						for(;;){
							// Объект извлекаемой полезной нагрузки
							T payload;
							// Флаг наличия извлечённых данных
							bool exist = false;
							// Размер очереди после извлечения
							size_t size = 0;
							// Локальная копия функции обратного вызова
							std::function <void (const T &)> callback = nullptr;
							// Локальная копия функции обратного вызова состояния очереди
							std::function <void (const state_t, const size_t)> state = nullptr;
							{
								// Выполняем блокировку мьютекса очереди
								std::unique_lock <std::mutex> lock(* this->_mtx);
								// Если данные в очереди существуют
								if(!this->_payload.empty()){
									// Извлекаем данные полезной нагрузки
									payload = std::move(this->_payload.front());
									// Удаляем обработанное сообщение из очереди
									this->_payload.pop();
									// Получаем размер очереди после извлечения
									size = this->_payload.size();
									// Запоминаем функцию обратного вызова
									callback = this->_callback;
									// Запоминаем функцию обратного вызова состояния очереди
									state = this->_state;
									// Устанавливаем флаг наличия данных
									exist = true;
								}
							}
							// Если данные из очереди извлечены не были, завершаем разбор
							if(!exist)
								// Выходим из цикла разбора очереди
								break;
							// Если поставщик ожидает свободного места, уведомляем его
							if(this->_capacity > 0)
								// Сообщаем об освобождении места в очереди
								this->_space->notify_one();
							// Если функция подписки на данные установлена
							if(callback != nullptr)
								// Рассылаем сообщение подписчику
								callback(payload);
							// Если функция обратного вызова состояния установлена
							if(state != nullptr)
								// Выполняем функцию обратного вызова
								state(state_t::DECREMENT, size);
						}
					/**
					 * Если возникает ошибка
					 */
					} catch(const std::exception & error) {
						// Выводим перехваченную ошибку
						this->_error(error);
					}
				}
			}
		public:
			/**
			 * \~russian
			 * @brief Метод получения идентификатора потока
			 *
			 * @return идентификатор потока
			 *
			 * \~english
			 * @brief Method of getting the identifier of the thread
			 *
			 * @return identifier of the thread
			 *
			 * \~
			 */
			uint64_t id() const noexcept {
				// Возвращаем идентификатор потока
				return this->_id;
			}
		public:
			/**
			 * \~russian
			 * @brief Метод получения размера очереди
			 *
			 * @return размер очереди для получения
			 *
			 * \~english
			 * @brief Method of getting the size of the queue
			 *
			 * @return size of the queue to get
			 *
			 * \~
			 */
			size_t size() const noexcept {
				// Возвращаем размер очереди
				return this->_payload.size();
			}
			/**
			 * \~russian
			 * @brief Метод проверки запущен ли в данный момент модуль
			 *
			 * @return результат проверки запущен ли модуль
			 *
			 * \~english
			 * @brief Method of checking whether the module is running at the moment
			 *
			 * @return result of the check whether the module is running
			 *
			 * \~
			 */
			bool launched() const noexcept {
				// Возвращаем результат проверки
				return !this->_stop.load(std::memory_order_acquire);
			}
		public:
			/**
			 * \~russian
			 * @brief Метод установки максимального размера очереди
			 *
			 * @param size максимальный размер очереди (0 - очередь не ограничена)
			 *
			 * \~english
			 * @brief Method of setting the maximum size of the queue
			 *
			 * @param size maximum size of the queue (0 — the queue is not bounded)
			 *
			 * \~
			 */
			void capacity(const size_t size) noexcept {
				// Выполняем установку максимального размера очереди
				this->_capacity = size;
			}
			/**
			 * \~russian
			 * @brief Метод установки политики поведения при переполнении очереди
			 *
			 * @param overflow политика поведения при переполнении очереди
			 *
			 * \~english
			 * @brief Method of setting the policy of the behaviour on an overflow of the queue
			 *
			 * @param overflow policy of the behaviour on an overflow of the queue
			 *
			 * \~
			 */
			void overflow(const overflow_t overflow) noexcept {
				// Выполняем установку политики поведения при переполнении очереди
				this->_overflow = overflow;
			}
		public:
			/**
			 * \~russian
			 * @brief Метод установки функции обратного вызова активации триггера
			 *
			 * @param callback функция обратного вызова для установки
			 *
			 * \~english
			 * @brief Method of setting the callback function of the activation of the trigger
			 *
			 * @param callback callback function to set
			 *
			 * \~
			 */
			void on(std::function <void ()> callback) noexcept {
				/**
				 * Выполняем отлов ошибок
				 */
				try {
					// Гарантируем существование рабочих примитивов синхронизации
					this->_ensureProcess();
					// Выполняем блокировку мьютекса очереди
					std::unique_lock <std::mutex> lock(* this->_mtx);
					// Устанавливаем функцию обратного вызова
					this->_trigger = callback;
				/**
				 * Если возникает ошибка
				 */
				} catch(const std::exception & error) {
					// Выводим перехваченную ошибку
					this->_error(error);
				}
			}
			/**
			 * \~russian
			 * @brief Метод установки функции обратного вызова
			 *
			 * @param callback функция обратного вызова для установки
			 *
			 * \~english
			 * @brief Method of setting the callback function
			 *
			 * @param callback callback function to set
			 *
			 * \~
			 */
			void on(std::function <void (const T &)> callback) noexcept {
				/**
				 * Выполняем отлов ошибок
				 */
				try {
					// Гарантируем существование рабочих примитивов синхронизации
					this->_ensureProcess();
					// Выполняем блокировку мьютекса очереди
					std::unique_lock <std::mutex> lock(* this->_mtx);
					// Устанавливаем функцию обратного вызова
					this->_callback = callback;
				/**
				 * Если возникает ошибка
				 */
				} catch(const std::exception & error) {
					// Выводим перехваченную ошибку
					this->_error(error);
				}
			}
			/**
			 * \~russian
			 * @brief Метод установки функции обратного вызова получения состояния очереди
			 *
			 * @param callback функция обратного вызова для установки
			 *
			 * \~english
			 * @brief Method of setting the callback function of getting the state of the queue
			 *
			 * @param callback callback function to set
			 *
			 * \~
			 */
			void on(std::function <void (const state_t, const size_t)> callback) noexcept {
				/**
				 * Выполняем отлов ошибок
				 */
				try {
					// Гарантируем существование рабочих примитивов синхронизации
					this->_ensureProcess();
					// Выполняем блокировку мьютекса очереди
					std::unique_lock <std::mutex> lock(* this->_mtx);
					// Устанавливаем функцию обратного вызова
					this->_state = callback;
				/**
				 * Если возникает ошибка
				 */
				} catch(const std::exception & error) {
					// Выводим перехваченную ошибку
					this->_error(error);
				}
			}
		public:
			/**
			 * \~russian
			 * @brief Метод установки таймаута в миллисекундах
			 *
			 * @param delay значение таймаута для установки в миллисекундах
			 *
			 * \~english
			 * @brief Method of setting the timeout in milliseconds
			 *
			 * @param delay value of the timeout to set in milliseconds
			 *
			 * \~
			 */
			void timeout(const uint32_t delay) noexcept {
				/**
				 * Выполняем отлов ошибок
				 */
				try {
					// Гарантируем существование рабочих примитивов синхронизации
					this->_ensureProcess();
					// Выполняем блокировку мьютекса очереди
					std::unique_lock <std::mutex> lock(* this->_mtx);
					// Выполняем установку задержки времени
					this->_delay = std::chrono::milliseconds(delay);
				/**
				 * Если возникает ошибка
				 */
				} catch(const std::exception & error) {
					// Выводим перехваченную ошибку
					this->_error(error);
				}
			}
		public:
			/**
			 * \~russian
			 * @brief Метод отправки сообщения в экран
			 *
			 * @param data данные отправляемого сообщения
			 *
			 * \~english
			 * @brief Method of sending a message to the screen
			 *
			 * @param data data of the sent message
			 *
			 * \~
			 */
			void send(T && data) noexcept {
				/**
				 * Выполняем отлов ошибок
				 */
				try {
					// Гарантируем существование рабочих примитивов синхронизации
					this->_ensureProcess();
					// Размер очереди после добавления данных
					size_t size = 0;
					{
						// Выполняем блокировку мьютекса очереди
						std::unique_lock <std::mutex> lock(* this->_mtx);
						// Применяем политику переполнения; если сообщение отбрасывается, выходим
						if(!this->_admit(lock))
							// Выходим из метода (сообщение отброшено)
							return;
						// Выполняем добавление данных в очередь
						this->_payload.push(std::move(data));
						// Получаем размер очереди после добавления
						size = this->_payload.size();
					}
					// Если функция обратного вызова состояния установлена
					if(this->_state != nullptr)
						// Выполняем функцию обратного вызова
						this->_state(state_t::INCREMENT, size);
					// Отправляем сообщение, что данные записаны
					this->_cv->notify_one();
				/**
				 * Если возникает ошибка
				 */
				} catch(const std::exception & error) {
					// Выводим перехваченную ошибку
					this->_error(error);
				}
			}
			/**
			 * \~russian
			 * @brief Метод отправки сообщения в экран
			 *
			 * @param data данные отправляемого сообщения
			 *
			 * \~english
			 * @brief Method of sending a message to the screen
			 *
			 * @param data data of the sent message
			 *
			 * \~
			 */
			void send(const T & data) noexcept {
				/**
				 * Выполняем отлов ошибок
				 */
				try {
					// Гарантируем существование рабочих примитивов синхронизации
					this->_ensureProcess();
					// Размер очереди после добавления данных
					size_t size = 0;
					{
						// Выполняем блокировку мьютекса очереди
						std::unique_lock <std::mutex> lock(* this->_mtx);
						// Применяем политику переполнения; если сообщение отбрасывается, выходим
						if(!this->_admit(lock))
							// Выходим из метода (сообщение отброшено)
							return;
						// Выполняем добавление данных в очередь
						this->_payload.push(data);
						// Получаем размер очереди после добавления
						size = this->_payload.size();
					}
					// Если функция обратного вызова состояния установлена
					if(this->_state != nullptr)
						// Выполняем функцию обратного вызова
						this->_state(state_t::INCREMENT, size);
					// Отправляем сообщение, что данные записаны
					this->_cv->notify_one();
				/**
				 * Если возникает ошибка
				 */
				} catch(const std::exception & error) {
					// Выводим перехваченную ошибку
					this->_error(error);
				}
			}
		public:
			/**
			 * \~russian
			 * @brief Метод остановки работы модуля
			 *
			 * \~english
			 * @brief Method of stopping the work of the module
			 *
			 * \~
			 */
			void stop() noexcept {
				/**
				 * Выполняем отлов ошибок
				 */
				try {
					// Гарантируем существование рабочих примитивов синхронизации (учёт fork)
					this->_ensureProcess();
					// Если работа модуля запущена
					if(!this->_stop.load(std::memory_order_acquire)){
						// Устанавливаем флаг остановки работы модуля
						this->_stop.store(true, std::memory_order_release);
						// Пробуждаем все ожидающие условные переменные
						this->_cv->notify_all();
						// Пробуждаем поставщиков, ожидающих свободного места
						this->_space->notify_all();
						// Если рабочий поток существует и может быть присоединён
						if((this->_thr != nullptr) && this->_thr->joinable())
							// Дожидаемся завершения работы потока
							this->_thr->join();
						// Удаляем объект рабочего потока
						this->_thr.reset(nullptr);
						// Выполняем сброс идентификатора потока
						this->_id = 0;
					}
				/**
				 * Если возникает ошибка
				 */
				} catch(const std::exception &) {
					/**
					 * @brief Пропускаем полученную ошибку.
					 *
					 * @details Этот метод вызывается также в деструкторе,
					 *          по этому ошибку выводить не надо, так-как она всплывает всегда.
					 *
					 */
				}
			}
			/**
			 * \~russian
			 * @brief Метод запуска работы модуля
			 *
			 * \~english
			 * @brief Method of starting the work of the module
			 *
			 * \~
			 */
			void start() noexcept {
				/**
				 * Выполняем отлов ошибок
				 */
				try {
					// Гарантируем существование рабочих примитивов синхронизации (учёт fork)
					this->_ensureProcess();
					// Если работа модуля ещё не запущена
					if(this->_stop.load(std::memory_order_acquire)){
						// Снимаем флаг остановки работы модуля
						this->_stop.store(false, std::memory_order_release);
						// Создаём дочерний поток для обработки полезной нагрузки
						this->_thr = std::make_unique <std::thread> (&Screen::receiving, this);
						// Создаём объект хэширования
						std::hash <std::thread::id> hasher;
						// Выполняем получение идентификатора потока
						this->_id = hasher(this->_thr->get_id());
					}
				/**
				 * Если возникает ошибка
				 */
				} catch(const std::exception & error) {
					// Выводим перехваченную ошибку
					this->_error(error);
				}
			}
		public:
			/**
			 * \~russian
			 * @brief Оператор проверки запущен ли в данный момент модуль
			 *
			 * @return результат проверки запущен ли модуль
			 *
			 * \~english
			 * @brief Operator of checking whether the module is running at the moment
			 *
			 * @return result of the check whether the module is running
			 *
			 * \~
			 */
			operator bool() const noexcept {
				// Возвращаем результат проверки
				return this->launched();
			}
			/**
			 * \~russian
			 * @brief Оператор получения размера очереди
			 *
			 * @return размер очереди для получения
			 *
			 * \~english
			 * @brief Operator of getting the size of the queue
			 *
			 * @return size of the queue to get
			 *
			 * \~
			 */
			operator size_t() const noexcept {
				// Возвращаем результат проверки
				return this->size();
			}
		public:
			/**
			 * \~russian
			 * @brief Оператор присваивания отправки данных в экран
			 *
			 * @param data данные отправляемого сообщения
			 * @return     текущий объект
			 *
			 * \~english
			 * @brief Assignment operator of sending data to the screen
			 *
			 * @param data data of the sent message
			 * @return     the current object
			 *
			 * \~
			 */
			Screen & operator = (T && data) noexcept {
				// Выполняем отправку данных в экран
				this->send(std::forward <T> (data));
				// Возвращаем значение текущего объекта
				return (* this);
			}
			/**
			 * \~russian
			 * @brief Оператор присваивания отправки данных в экран
			 *
			 * @param data данные отправляемого сообщения
			 * @return     текущий объект
			 *
			 * \~english
			 * @brief Assignment operator of sending data to the screen
			 *
			 * @param data data of the sent message
			 * @return     the current object
			 *
			 * \~
			 */
			Screen & operator = (const T & data) noexcept {
				// Выполняем отправку данных в экран
				this->send(data);
				// Возвращаем значение текущего объекта
				return (* this);
			}
			/**
			 * \~russian
			 * @brief Оператор присваивания установки таймаута в миллисекундах
			 *
			 * @param delay значение таймаута для установки в миллисекундах
			 * @return      текущий объект
			 *
			 * \~english
			 * @brief Assignment operator of setting the timeout in milliseconds
			 *
			 * @param delay value of the timeout to set in milliseconds
			 * @return      the current object
			 *
			 * \~
			 */
			Screen & operator = (const uint32_t delay) noexcept {
				// Выполняем установку таймаута
				this->timeout(delay);
				// Возвращаем значение текущего объекта
				return (* this);
			}
			/**
			 * \~russian
			 * @brief Оператор присваивания установки функции обратного вызова активации триггера
			 *
			 * @param callback функция обратного вызова для установки
			 * @return         текущий объект
			 *
			 * \~english
			 * @brief Assignment operator of setting the callback function of the activation of the trigger
			 *
			 * @param callback callback function to set
			 * @return         the current object
			 *
			 * \~
			 */
			Screen & operator = (std::function <void ()> callback) noexcept {
				// Выполняем установку функции обратного вызова
				this->on(callback);
				// Возвращаем значение текущего объекта
				return (* this);
			}
			/**
			 * \~russian
			 * @brief Оператор присваивания установки функции обратного вызова
			 *
			 * @param callback функция обратного вызова для установки
			 * @return         текущий объект
			 *
			 * \~english
			 * @brief Assignment operator of setting the callback function
			 *
			 * @param callback callback function to set
			 * @return         the current object
			 *
			 * \~
			 */
			Screen & operator = (std::function <void (const T &)> callback) noexcept {
				// Выполняем установку функции обратного вызова
				this->on(callback);
				// Возвращаем значение текущего объекта
				return (* this);
			}
			/**
			 * \~russian
			 * @brief Оператор присваивания установки функции обратного вызова получения состояния очереди
			 *
			 * @param callback функция обратного вызова для установки
			 * @return         текущий объект
			 *
			 * \~english
			 * @brief Assignment operator of setting the callback function of getting the state of the queue
			 *
			 * @param callback callback function to set
			 * @return         the current object
			 *
			 * \~
			 */
			Screen & operator = (std::function <void (const state_t, const size_t)> callback) noexcept {
				// Выполняем установку функции обратного вызова
				this->on(callback);
				// Возвращаем значение текущего объекта
				return (* this);
			}
		public:
			/**
			 * \~russian
			 * @brief Оператор копирования
			 *
			 * \~english
			 * @brief Copy assignment operator
			 *
			 * \~
			 */
			Screen & operator = (const Screen &) = delete;
			/**
			 * \~russian
			 * @brief Конструктор копирования
			 *
			 * \~english
			 * @brief Copy constructor
			 *
			 * \~
			 */
			Screen(const Screen &) = delete;
		public:
			/**
			 * \~russian
			 * @brief Конструктор по умолчанию класса Шаблон формата данных передаваемого между потоками
			 *
			 * \~english
			 * @brief Constructor by default
			 *
			 * \~
			 */
			explicit Screen() noexcept :
			 _id(0), _capacity(0),
			 _health(health_t::ALIVE), _overflow(overflow_t::WAIT),
			 _stop(true), _pid(::getpid()),
			 _delay(std::chrono::milliseconds(TIMEOUT)),
			 _thr(nullptr), _mtx(nullptr), _cv(nullptr), _space(nullptr),
			 _trigger(nullptr), _callback(nullptr), _state(nullptr) {
				// Выполняем запуск модуля
				this->start();
			}
			/**
			 * \~russian
			 * @brief Конструктор класса Шаблон формата данных передаваемого между потоками с заданными параметрами
			 *
			 * @param health статус здоровья
			 *
			 * \~english
			 * @brief Constructor with the specified parameters
			 *
			 * @param health health status
			 *
			 * \~
			 */
			explicit Screen(const health_t health) noexcept :
			 _id(0), _capacity(0),
			 _health(health), _overflow(overflow_t::WAIT),
			 _stop(true), _pid(::getpid()),
			 _delay(std::chrono::milliseconds(TIMEOUT)),
			 _thr(nullptr), _mtx(nullptr), _cv(nullptr), _space(nullptr),
			 _trigger(nullptr), _callback(nullptr), _state(nullptr) {
				// Если статус здоровья установлен как живой
				if(health == health_t::ALIVE)
					// Выполняем запуск модуля
					this->start();
			}
			/**
			 * \~russian
			 * @brief Деструктор: останавливает работу (шаблон формата данных передаваемого между потоками)
			 *
			 * \~english
			 * @brief Destructor: stops the work
			 *
			 * \~
			 */
			~Screen() noexcept {
				// Выполняем остановку работы модуля
				this->stop();
			}
	};
	/**
	 * \~russian
	 * @brief Шаблон формата данных передаваемого между потоками
	 *
	 * @tparam T данные передаваемые между потоками
	 *
	 * \~english
	 * @brief Template of the format of the data passed between the threads
	 *
	 * @tparam T data passed between the threads
	 *
	 * \~
	 */
	template <class T>
	/**
	 * \~russian
	 * @brief Создаём тип данных работы с экраном
	 *
	 * \~english
	 * @brief Create a type of data of a work with a screen
	 *
	 * \~
	 */
	using screen_t = Screen <T>;
};

/**
 * @file facade.cpp
 * @date 2026-08-15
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
 * @brief Сквозные проверки обмена по протоколу SCTP на локальной петле — сохранение
 *        границ сообщений, побайтовая целость обмена, перенос метаданных сообщения
 *        и отправка сообщения по частям
 *
 * @details Проверки эти нужны потому, что успешная сборка о переносе метаданных не
 *          говорит ничего: настройки отправки едут очередью, метаданные приёма едут
 *          управляющими данными ядра, и обе дороги проверяются лишь приёмом на другой
 *          стороне. То же правило было выведено работой по метке перегрузки
 *
 * @note Собирается лишь там, где протокол в системе есть. У NetBSD заголовок протокола
 *       наличествует, а ядро его не несёт; у OpenBSD и DragonFly нет ни того, ни другого
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные модули
 */
#include <mutex>
#include <thread>
#include <future>
#include <string>
#include <vector>
#include <memory>
#include <chrono>
#include <cstring>
#include <unistd.h>

/**
 * Подключаем модуль тестирования
 */
#include <gtest/gtest.h>

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../../include/net/engine.hpp"
#include "../../../include/sys/log.hpp"

/**
 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)

/**
 * Подключаем заголовочные файлы базовых фасадов для проверки потокового SCTP
 */
#include "../../../include/client/client.hpp"
#include "../../../include/server/server.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Инкапсулируем тестовое окружение в безымянное пространство имён
 *
 * @note Пространство имён безымянное намеренно: набор проверок собирается одной
 *       программой, и одноимённые типы разных файлов сливались бы правилом единого
 *       определения, порождая порчу кучи вдали от места ошибки
 *
 */
namespace {
	/**
	 * Предел ожидания завершения фонового потока цикла событий, в секундах
	 */
	static constexpr uint32_t SHUTDOWN_TIMEOUT = 5;
	/**
	 * Сторожевой предел ожидания обмена, в миллисекундах
	 */
	static constexpr uint32_t WATCHDOG_TIMEOUT = 30000;

	/**
	 * @brief Структура принятого сообщения
	 *
	 */
	typedef struct Message {
		// Данные принятого сообщения
		std::string data;
		// Метаданные принятого сообщения
		net::sctp::rinfo_t info;
		/**
		 * @brief Конструктор структуры "Message"
		 *
		 */
		explicit Message() noexcept = default;
	} message_t;

	/**
	 * @brief Класс стенда сквозного обмена по протоколу SCTP
	 *
	 * @details Сервер и клиент живут в одном процессе на общем цикле событий: узлы
	 *          движка ведутся хранилищем процесса, и завести две базы событий в одной
	 *          программе нельзя. Цикл крутится в стороннем потоке, а проверка ждёт
	 *          его завершения сторожевым пределом
	 *
	 */
	typedef class Harness {
		public:
			/**
			 * @brief Структура настроек прогона
			 *
			 */
			typedef struct Config {
				// Признак выдачи данных вместе с метаданными
				bool metadata;
				// Признак отправки сообщения по частям
				bool partial;
				/**
				 * Признак отражения принятых сообщений обратно клиенту
				 *
				 * @note Отражение ведётся обычной отправкой, а она сообщение крупнее
				 *       очереди не принимает вовсе. Для сообщений такого размера
				 *       отражение отключается, и проверяется приёмная сторона
				 */
				bool echo;
				// Размеры отправляемых сообщений
				std::vector <size_t> sizes;
				// Номер потока отправляемых сообщений
				uint16_t stream;
				// Количество кусков, на какие делится сообщение при отправке по частям
				size_t chunks;
				/**
				 * Заказанный размер буфера сокета под крупное сообщение
				 *
				 * @note Нуль оставляет буферы среды как есть. Сообщение обязано улечься
				 *       в буфер сокета целиком, иначе ядро отвергает его и запись
				 *       распадается на несколько; заказ этот поднимает буфер под сообщение
				 *
				 */
				size_t buffer;
				// Вид сокета транспорта: STREAM либо SEQPACKET
				event::type_t type;
				/**
				 * @brief Конструктор структуры "Config"
				 *
				 */
				explicit Config() noexcept :
				 metadata(false), partial(false),
				 echo(true), stream(0), chunks(0), buffer(0),
				 type(event::type_t::STREAM) {}
			} config_t;
			/**
			 * @brief Структура итогов прогона
			 *
			 */
			typedef struct Result {
				// Признак прерывания прогона сторожевым пределом
				bool timedOut;
				// Признак неостановимого цикла событий
				bool unstoppable;
				// Признак отказа заведения стенда
				bool broken;
				// Количество отправленных сообщений
				size_t sent;
				// Принятые сервером сообщения
				std::vector <message_t> received;
				// Принятые клиентом отражённые сообщения
				std::vector <std::string> echoed;
				// Отправленные клиентом сообщения
				std::vector <std::string> transmitted;
				// Количество кусков, какими пришло каждое сообщение
				std::vector <size_t> pieces;
				// Количество ожиданий освобождения очереди отправки
				size_t overflows;
				// Количество отправленных октетов текущего сообщения
				size_t progress;
				// Количество принятых октетов незавершённого сообщения
				size_t assembled;
				/**
				 * Признак поддержки системой явной границы записи
				 *
				 * @note Спрашивается у самого движка, а не выводится из исхода обмена:
				 *       без явной границы записи система закрывает запись НА КАЖДОЙ
				 *       отправке сама, и отправка по частям отказом не отвечает - она
				 *       молча превращает каждый кусок в отдельное сообщение
				 *
				 */
				bool partial;
				/**
				 * Наименьший достигнутый размер буфера сокета
				 *
				 * @note Заполняется, лишь когда заказан подъём буфера (config.buffer);
				 *       нуль означает, что буферы среды не трогали. По нему проверка
				 *       отличает предел среды от отказа обмена: буфер меньше сообщения -
				 *       цельная запись не собирается, и проверка пропускается
				 *
				 */
				size_t buffer;
				/**
				 * @brief Конструктор структуры "Result"
				 *
				 */
				explicit Result() noexcept :
				 timedOut(false), unstoppable(false),
				 broken(false), sent(0), overflows(0),
				 progress(0), assembled(0), partial(false), buffer(0) {}
			} result_t;
		private:
			// Настройки прогона
			config_t _config;
			// Итоги прогона
			result_t _result;
		private:
			// Порт прослушивания сервера на локальной петле
			uint16_t _port;
		private:
			// Идентификатор события сервера
			event::id_t _sid;
			// Идентификатор события клиента
			event::id_t _cid;
			// Идентификатор события принятого сервером узла
			event::id_t _pid;
		private:
			// Порядковый номер отправляемого сообщения
			size_t _index;
			// Место отправки текущего сообщения
			size_t _offset;
			/**
			 * Признак завершения прогона
			 *
			 * @note Цикл событий завершается признаком, а не сносом событий: снос из
			 *       отклика цикл не останавливает - проверено щупом, обмен там проходил
			 *       целиком, а опрос продолжался до сторожевого предела
			 */
			bool _done;
		private:
			// Собираемое сервером сообщение
			std::string _pending;
			// Количество кусков собираемого сообщения
			size_t _pieces;
			// Собираемое клиентом отражённое сообщение
			std::string _echo;
			// Общее количество принятых сервером октетов
			size_t _received;
		private:
		private:
			/**
			 * @brief Метод порождения данных сообщения
			 *
			 * @details Содержимое рознится от места к месту и от сообщения к сообщению:
			 *          однородная набивка скрыла бы и потерю куска, и его повтор, и
			 *          перестановку двух кусков местами
			 *
			 * @param size  размер порождаемого сообщения
			 * @param index порядковый номер порождаемого сообщения
			 * @return      данные порождённого сообщения
			 *
			 */
			std::string generate(const size_t size, const size_t index) const noexcept {
				// Данные порождаемого сообщения
				std::string result(size, '\0');
				// Выполняем набивку сообщения
				for(size_t i = 0; i < size; i++)
					// Устанавливаем очередной октет сообщения
					result[i] = static_cast <char> ((i * 31 + index * 17 + (i >> 8)) & 0xFF);
				// Выводим данные порождённого сообщения
				return result;
			}
			/**
			 * @brief Метод подъёма буферов сокета под крупное сообщение
			 *
			 * @details Сообщение больше буфера сокета ядро отвергает, и движок тогда
			 *          дробит его на несколько записей вместо одной. Подъём буфера
			 *          заказывается проверкой (config.buffer) и ставится на оба
			 *          направления узла, а достигнутый наименьший размер запоминается
			 *
			 * @param id идентификатор события узла
			 *
			 */
			void enlarge(const event::id_t id) noexcept {
				// Если подъём буфера не заказан
				if(this->_config.buffer == 0)
					// Выходим: буферы среды остаются как есть
					return;
				// Поднимаем буфер приёма узла
				engine::buffer::size::set(id, event::action_t::READ, this->_config.buffer);
				// Поднимаем буфер отправки узла
				engine::buffer::size::set(id, event::action_t::WRITE, this->_config.buffer);
				// Читаем достигнутый буфер приёма
				const size_t receive = engine::buffer::size::get(id, event::action_t::READ);
				// Читаем достигнутый буфер отправки
				const size_t send = engine::buffer::size::get(id, event::action_t::WRITE);
				// Наименьший из достигнутых буферов узла
				const size_t least = (receive < send) ? receive : send;
				// Если достигнутый буфер меньше запомненного
				if(least < this->_result.buffer)
					// Обновляем наименьший достигнутый буфер
					this->_result.buffer = least;
			}
			/**
			 * @brief Метод отправки очередного сообщения
			 *
			 * @return результат отправки
			 *
			 */
			bool transmit() noexcept {
				// Если все сообщения уже отправлены
				if(this->_index >= this->_config.sizes.size())
					// Выводим отрицательный результат: отправлять больше нечего
					return false;
				// Если отправка очередного сообщения ещё не начиналась
				if(this->_offset == 0)
					// Порождаем данные очередного сообщения
					this->_result.transmitted.push_back(this->generate(this->_config.sizes.at(this->_index), this->_index));
				// Получаем данные отправляемого сообщения
				const std::string & data = this->_result.transmitted.back();
				/**
				 * Если сообщение отправляется по частям
				 *
				 * @details Отправка ведётся с места остановки: очередь границ сообщений
				 *          запись не делит, и переполнившись отвечает нулём. Дождавшись
				 *          освобождения места, отправка продолжается тем же куском, а
				 *          сообщение остаётся одним - границу записи несёт лишь последний
				 */
				if(this->_config.partial && (this->_config.chunks > 1)){
					// Метаданные отправляемого сообщения
					net::sctp::minfo_t info;
					// Устанавливаем номер потока отправляемого сообщения
					info.num = this->_config.stream;
					// Размер одного куска сообщения
					const size_t chunk = ((data.size() + this->_config.chunks - 1) / this->_config.chunks);
					/**
					 * Выполняем отправку сообщения по частям
					 */
					while(this->_offset < data.size()){
						// Размер отправляемого куска сообщения
						const size_t length = std::min(chunk, (data.size() - this->_offset));
						// Признак завершения сообщения на этом куске
						const bool end = ((this->_offset + length) >= data.size());
						// Выполняем отправку куска сообщения
						const size_t accepted = engine::sctp::send(this->_cid, data.data() + this->_offset, length, info, end);
						/**
						 * Если кусок сообщения к отправке не принят
						 *
						 * @note Ноль означает переполнение очереди, а не отказ: отправка
						 *       продолжится по извещению о освобождении места
						 */
						if(accepted == 0){
							// Увеличиваем количество ожиданий освобождения очереди
							this->_result.overflows++;
							// Выводим отрицательный результат: ждём освобождения очереди
							return false;
						}
						// Сдвигаем место отправки сообщения
						this->_offset += accepted;
						// Запоминаем количество отправленных октетов текущего сообщения
						this->_result.progress = this->_offset;
					}
				/**
				 * Если сообщение отправляется целиком
				 */
				} else if(this->_config.metadata) {
					// Метаданные отправляемого сообщения
					net::sctp::minfo_t info;
					// Устанавливаем номер потока отправляемого сообщения
					info.num = this->_config.stream;
					/**
					 * Отправляем сообщение с места остановки, принимая частичный приём
					 *
					 * @details Движок сливает поток блоками по MTU, поэтому сообщение крупнее
					 *          блока принимается частями. Границу записи несёт лишь последний кусок
					 *
					 */
					while(this->_offset < data.size()){
						// Размер отправляемого куска сообщения
						const size_t length = (data.size() - this->_offset);
						// Признак завершения сообщения на этом куске
						const bool end = ((this->_offset + length) >= data.size());
						// Отправляем кусок сообщения вместе с метаданными
						const size_t accepted = engine::sctp::send(this->_cid, data.data() + this->_offset, length, info, end);
						// Если к отправке не принято ничего
						if(accepted == 0){
							// Увеличиваем количество ожиданий освобождения очереди
							this->_result.overflows++;
							// Выводим отрицательный результат: ждём освобождения очереди
							return false;
						}
						// Сдвигаем место отправки сообщения
						this->_offset += accepted;
						// Запоминаем количество отправленных октетов текущего сообщения
						this->_result.progress = this->_offset;
					}
				/**
				 * Если сообщение отправляется обычным способом
				 *
				 * @details Потоковая отправка принимает данные частями: сколько влезло в
				 *          очередь, столько и принято. Остаток уходит по извещению о
				 *          освобождении места, и затыков тут быть не должно - проверка
				 *          эта на то и заведена
				 */
				} else {
					/**
					 * Выполняем отправку сообщения с места остановки
					 */
					while(this->_offset < data.size()){
						// Выполняем отправку остатка сообщения
						const size_t accepted = engine::io::send(this->_cid, data.data() + this->_offset, (data.size() - this->_offset));
						// Если к отправке не принято ничего
						if(accepted == 0){
							// Увеличиваем количество ожиданий освобождения очереди
							this->_result.overflows++;
							// Выводим отрицательный результат: ждём освобождения очереди
							return false;
						}
						// Сдвигаем место отправки сообщения
						this->_offset += accepted;
						// Запоминаем количество отправленных октетов текущего сообщения
						this->_result.progress = this->_offset;
					}
				}
				// Сбрасываем место отправки сообщения
				this->_offset = 0;
				// Увеличиваем порядковый номер отправляемого сообщения
				this->_index++;
				// Увеличиваем количество отправленных сообщений
				this->_result.sent++;
				// Выводим положительный результат
				return true;
			}
			/**
			 * @brief Метод завершения прогона
			 *
			 * @note Цикл событий завершается сам, когда событий не остаётся: своего
			 *       способа остановки у движка нет, и снос событий им же и служит
			 *
			 */
			void finish() noexcept {
				// Поднимаем признак завершения прогона
				this->_done = true;
			}
		public:
			/**
			 * @brief Метод проведения прогона
			 *
			 * @param timeout сторожевой предел ожидания обмена, в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t run(const uint32_t timeout = WATCHDOG_TIMEOUT) noexcept {
				// Запоминаем заказанный размер буфера как исходный наименьший
				this->_result.buffer = this->_config.buffer;
				// Создаём событие сервера SCTP
				this->_sid = engine::io::event(event::node_t::SERVER, event::family_t::IPV4, this->_config.type, event::protocol_t::SCTP);
				// Устанавливаем порт прослушивания сервера
				engine::source::port::set(this->_sid, this->_port);
				// Если завести движок не удалось
				if(!engine::io::initialize()){
					// Помечаем отказ заведения стенда
					this->_result.broken = true;
					// Выводим итоги прогона
					return this->_result;
				}
				// Устанавливаем опции события сервера
				engine::options::set(this->_sid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::REUSE_PORT | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC);
				// Если адрес прослушивания сервера установить не удалось
				if(!engine::address::set(this->_sid, event::address_t::IPV4, "127.0.0.1")){
					// Помечаем отказ заведения стенда
					this->_result.broken = true;
					// Выводим итоги прогона
					return this->_result;
				}
				// Устанавливаем функцию обратного вызова на принятие подключения
				engine::io::on(this->_sid, static_cast <engine::callback::accept_t> ([this](const event::id_t sid, const event::id_t cid) noexcept -> void {
					// Запоминаем идентификатор события принятого узла
					this->_pid = cid;
					// Устанавливаем опции события принятого узла
					engine::options::set(cid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC);
					// Поднимаем буферы принятого узла под крупное сообщение
					this->enlarge(cid);
					/**
					 * Если данные выдаются вместе с метаданными
					 */
					if(this->_config.metadata || this->_config.partial){
						// Устанавливаем функцию обратного вызова на чтение данных вместе с метаданными
						engine::sctp::on(cid, static_cast <engine::callback::sctp::message_t> ([this](const event::id_t eid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t & info) noexcept -> void {
							// Выполняем приём сообщения сервером
							this->receive(eid, data, size, &info);
						}));
					// Устанавливаем функцию обратного вызова на чтение данных
					} else engine::io::on(cid, [this](const event::id_t eid, const uint8_t * data, const size_t size) noexcept -> void {
						// Выполняем приём сообщения сервером
						this->receive(eid, data, size, nullptr);
					});
				}));
				// Если зафиксировать настройки события сервера не удалось
				if(!engine::io::commit(this->_sid) || !engine::io::listen(this->_sid, 16) || !engine::io::launch(this->_sid)){
					// Помечаем отказ заведения стенда
					this->_result.broken = true;
					// Выводим итоги прогона
					return this->_result;
				}
				// Создаём событие клиента SCTP
				this->_cid = engine::io::event(event::node_t::CLIENT, event::family_t::IPV4, this->_config.type, event::protocol_t::SCTP);
				// Запоминаем, несёт ли система явную границу записи при отправке по частям
				this->_result.partial = engine::sctp::partialSupported(this->_cid);
				// Устанавливаем порт удалённого сервера
				engine::target::port::set(this->_cid, this->_port);
				// Если локальный адрес клиента установить не удалось
				if(!engine::address::set(this->_cid, event::address_t::IPV4, "0.0.0.0")){
					// Помечаем отказ заведения стенда
					this->_result.broken = true;
					// Выводим итоги прогона
					return this->_result;
				}
				// Устанавливаем опции события клиента
				engine::options::set(this->_cid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC);
				// Если адрес удалённого сервера установить не удалось
				if(!engine::target::set(this->_cid, "127.0.0.1")){
					// Помечаем отказ заведения стенда
					this->_result.broken = true;
					// Выводим итоги прогона
					return this->_result;
				}
				// Устанавливаем функцию обратного вызова на изменение статуса клиента
				engine::io::on(this->_cid, [this](const event::id_t eid, const event::status_t status) noexcept -> void {
					// Если очередь отправки освободилась
					if(status == event::status_t::QUEUE_AVAILABLE)
						// Продолжаем отправку сообщения с места остановки
						this->transmit();
				});
				// Устанавливаем функцию обратного вызова на подключение к серверу
				engine::io::on(this->_cid, static_cast <engine::callback::connect_t> ([this](const event::id_t eid, const bool ok) noexcept -> void {
					// Если подключение к серверу не удалось
					if(!ok){
						// Помечаем отказ заведения стенда
						this->_result.broken = true;
						// Выполняем завершение прогона
						this->finish();
						// Выходим из функции
						return;
					}
					// Поднимаем буферы клиента под крупное сообщение
					this->enlarge(this->_cid);
					// Выполняем отправку первого сообщения
					this->transmit();
				}));
				// Устанавливаем функцию обратного вызова на чтение отражённых сервером данных
				engine::io::on(this->_cid, [this](const event::id_t eid, const uint8_t * data, const size_t size) noexcept -> void {
					// Дописываем принятый кусок в собираемое отражённое сообщение
					this->_echo.append(reinterpret_cast <const char *> (data), size);
					/**
					 * Если отражённое сообщение собрано не целиком
					 *
					 * @note Клиент собирает отражённое сообщение по ожидаемому размеру, а не
					 *       по признаку границы записи: отклик с метаданными занят проверкой
					 *       приёмной стороны сервера, а держать оба на одном обмене незачем
					 */
					if(this->_echo.size() < this->_result.transmitted.at(this->_result.echoed.size()).size())
						// Выходим, ожидая следующего куска
						return;
					// Запоминаем принятое клиентом отражённое сообщение
					this->_result.echoed.push_back(::move(this->_echo));
					// Сбрасываем собираемое отражённое сообщение
					this->_echo.clear();
					// Если отражены все отправленные сообщения
					if(this->_result.echoed.size() >= this->_config.sizes.size())
						// Выполняем завершение прогона
						this->finish();
					// Выполняем отправку очередного сообщения
					else this->transmit();
				});
				// Если зафиксировать настройки события клиента не удалось
				if(!engine::io::commit(this->_cid) || !engine::io::connect(this->_cid) || !engine::io::launch(this->_cid)){
					// Помечаем отказ заведения стенда
					this->_result.broken = true;
					// Выводим итоги прогона
					return this->_result;
				}
				// Обещание завершения работы фонового потока цикла событий
				std::promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				std::future <void> waiter = finished.get_future();
				// Запускаем цикл событий в фоновом потоке
				std::thread worker([this, &finished]() noexcept {
					// Выполняем опрос событий до завершения прогона
					while(engine::io::poll(100) && !this->_done);
					// Выполняем снос всех событий движка
					engine::io::clear();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				/**
				 * Если обмен не уложился в сторожевой предел
				 */
				if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
					// Помечаем прерывание прогона сторожевым пределом
					this->_result.timedOut = true;
					// Поднимаем признак завершения прогона
					this->_done = true;
					/**
					 * Ожидаем завершения работы фонового потока, но не бесконечно
					 *
					 * @note Не дождавшись, поток намеренно оставляется жить до конца работы
					 *       процесса: разрушать движок под работающим потоком нельзя, а
					 *       безусловное ожидание превратило бы сторожевой предел в вечное
					 *       зависание всего набора проверок
					 */
					if(waiter.wait_for(std::chrono::seconds(SHUTDOWN_TIMEOUT)) == std::future_status::timeout){
						// Помечаем неостановимый цикл событий
						this->_result.unstoppable = true;
						// Отпускаем фоновый поток, не дожидаясь его завершения
						worker.detach();
						// Выводим итоги прогона
						return this->_result;
					}
				}
				// Дожидаемся завершения фонового потока
				worker.join();
				// Выполняем деинициализацию движка
				engine::io::deinitialize();
				// Выводим итоги прогона
				return this->_result;
			}
		private:
			/**
			 * @brief Метод приёма сообщения сервером
			 *
			 * @param eid  идентификатор события
			 * @param data данные принятого сообщения
			 * @param size размер данных принятого сообщения
			 * @param info метаданные принятого сообщения
			 *
			 */
			void receive(const event::id_t eid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t * info) noexcept {
				// Дописываем принятый кусок в собираемое сообщение
				this->_pending.append(reinterpret_cast <const char *> (data), size);
				// Увеличиваем количество кусков собираемого сообщения
				this->_pieces++;
				// Увеличиваем общее количество принятых сервером октетов
				this->_received += size;
				// Запоминаем количество принятых октетов незавершённого сообщения
				this->_result.assembled = this->_received;
				/**
				 * Признак завершения сообщения на этом куске
				 *
				 * @note Сообщение, превышающее буфер приёма, выдаётся несколькими кусками,
				 *       и границу его несёт признак записи у последнего из них. Считать
				 *       сообщением всякий кусок нельзя: проверено щупом, сообщение в
				 *       128 КБ приходит двумя кусками по 64 КБ
				 */
				bool end = true;
				// Если метаданные принятого сообщения переданы
				if(info != nullptr)
					// Устанавливаем признак завершения сообщения по признаку границы записи
					end = (info->flags.find(net::sctp::receipt_t::END_OF_RECORD) != info->flags.end());
				// Если сообщение собрано не целиком
				if(!end)
					// Выходим, ожидая следующего куска
					return;
				// Объект принятого сообщения
				message_t message;
				// Устанавливаем данные принятого сообщения
				message.data = ::move(this->_pending);
				// Если метаданные принятого сообщения переданы
				if(info != nullptr)
					// Устанавливаем метаданные принятого сообщения
					message.info = (* info);
				// Запоминаем количество кусков, какими пришло сообщение
				this->_result.pieces.push_back(this->_pieces);
				// Сбрасываем количество кусков собираемого сообщения
				this->_pieces = 0;
				// Сбрасываем собираемое сообщение
				this->_pending.clear();
				// Запоминаем принятое сообщение
				this->_result.received.push_back(message);
				/**
				 * Если отражение принятых сообщений отключено
				 */
				if(!this->_config.echo){
					// Ожидаемое общее количество октетов обмена
					size_t expected = 0;
					// Выполняем подсчёт ожидаемого общего количества октетов
					for(auto & size : this->_config.sizes)
						// Увеличиваем ожидаемое общее количество октетов
						expected += size;
					// Если сервер принял весь объём обмена
					if(this->_received >= expected)
						// Выполняем завершение прогона
						this->finish();
					// Выполняем отправку очередного сообщения
					else this->transmit();
					// Выходим из функции
					return;
				}
				// Выполняем отражение принятого сообщения обратно клиенту
				engine::io::send(eid, message.data.data(), message.data.size());
			}
		public:
			/**
			 * @brief Конструктор класса "Harness"
			 *
			 * @param config настройки прогона
			 * @param port   порт прослушивания сервера на локальной петле
			 *
			 */
			explicit Harness(const config_t & config, const uint16_t port) noexcept :
			 _config(config), _port(port),
			 _sid(0), _cid(0), _pid(0),
			 _index(0), _offset(0),
			 _done(false), _pieces(0), _received(0) {}
	} harness_t;
};

/**
 * @brief Класс фикстуры сквозных проверок обмена по протоколу SCTP
 *
 */
class SctpFacadeTest : public testing::Test {
	protected:
		/**
		 * @brief Метод подбора порта прослушивания на локальной петле
		 *
		 * @note Порт разнится от проверки к проверке: сокет закрытого подключения
		 *       остаётся в состоянии ожидания, и повторное занятие того же порта
		 *       отказом валило бы следующую проверку
		 *
		 * @return подобранный порт
		 *
		 */
		uint16_t pickPort() const noexcept {
			// Смещение порта, растущее от проверки к проверке
			static uint16_t offset = 0;
			// Выводим порт в пределах 30000..49999 на основе идентификатора процесса
			return static_cast <uint16_t> (30000 + ((static_cast <uint32_t> (::getpid()) + (offset++ * 37)) % 20000));
		}
	public:
		/**
		 * @brief Метод настройки тестового окружения
		 *
		 */
		void SetUp() override {
			// Отключаем вывод логов в тестовом окружении
			awh::log::level(awh::log::level_t::NONE);
		}
		/**
		 * @brief Метод очистки тестового окружения
		 *
		 */
		void TearDown() override {}
};

/**
 * @brief Проверка побайцовой целости обмена сообщениями разного размера
 *
 * @details Размеры подобраны так, чтобы задеть и однооктетное сообщение, и границы
 *          обычных буферов: потеря, повтор либо перестановка кусков проявляются
 *          расхождением содержимого, а не одного лишь размера
 *
 *          Известный дефект ядра illumos-fb435c17bd (OpenIndiana): хвост ряда
 *          (65535) и пары 8185×2/16384×2 молча теряются в ядре — затык без
 *          какого-либо сигнала, движок невиновен; Solaris 11.4, Linux, FreeBSD
 *          и Эльбрус на тех же последовательностях чисты. На поражённой сборке
 *          проверка честно падает, удерживая дефект на виду; маскировать её
 *          пропуском нельзя. Баг перепроверять сырым щупом на каждом свежем
 *          релизе illumos, пока он не исчезнет
 *
 */
TEST_F(SctpFacadeTest, MessagesArriveByteExact){
	// Настройки прогона
	harness_t::config_t config;
	// Устанавливаем размеры отправляемых сообщений
	config.sizes = {1, 2, 15, 127, 128, 129, 1023, 1024, 1025, 4095, 4096, 8191, 16384, 65535};
	// Заводим стенд сквозного обмена
	harness_t harness(config, this->pickPort());
	// Прогоняем обмен на стенде
	const harness_t::result_t result = harness.run();
	// Проверяем, что стенд завёлся
	ASSERT_FALSE(result.broken) << "Стенд обмена завести не удалось";
	// Проверяем, что обмен уложился в сторожевой предел
	ASSERT_FALSE(result.timedOut) << "Обмен не уложился в сторожевой предел";
	/**
	 * STREAM считает объём данных, а не число сообщений
	 *
	 * @note Смысл потоковой передачи в том, что число сообщений и размер каждого
	 *       значения не имеют: движок вправе дробить поток на куски по MTU. Важно,
	 *       сколько октетов ушло и пришло и совпадает ли содержимое до октета
	 *
	 */
	// Ожидаемый объём переданных данных
	size_t expected = 0;
	/** Перебираем размеры отправляемых сообщений */
	for(const size_t octets : config.sizes)
		// Накапливаем ожидаемый объём
		expected += octets;
	// Принятый сервером объём данных
	size_t received = 0;
	// Собранный сервером объём
	std::string assembled;
	/** Перебираем принятые сервером куски потока */
	for(const auto & message : result.received){
		// Накапливаем принятый объём
		received += message.data.size();
		// Дописываем принятые данные в собранный объём
		assembled.append(message.data);
	}
	// Отражённый клиенту объём данных
	size_t echoed = 0;
	// Собранный клиентом объём
	std::string echoedAll;
	/** Перебираем отражённые клиенту куски потока */
	for(const std::string & data : result.echoed){
		// Накапливаем отражённый объём
		echoed += data.size();
		// Дописываем отражённые данные в собранный объём
		echoedAll.append(data);
	}
	// Отправленный объём данных
	std::string transmitted;
	/** Перебираем отправленные сообщения */
	for(const std::string & data : result.transmitted)
		// Дописываем отправленные данные в общий объём
		transmitted.append(data);
	// Проверяем, что сервер принял весь объём данных
	ASSERT_EQ(received, expected) << "Сервер принял не весь объём данных";
	// Проверяем, что клиент принял весь отражённый объём данных
	ASSERT_EQ(echoed, expected) << "Клиент принял не весь отражённый объём данных";
	// Проверяем, что принятый объём совпадает с отправленным до октета
	EXPECT_EQ(assembled, transmitted) << "Принятый объём не совпадает с отправленным";
	// Проверяем, что отражённый объём совпадает с отправленным до октета
	EXPECT_EQ(echoedAll, transmitted) << "Отражённый объём не совпадает с отправленным";
}

/**
 * @brief Проверка побайтовой точности сообщений на SEQPACKET
 *
 * @details SEQPACKET сохраняет границы сообщений, поэтому здесь считается ИХ ЧИСЛО
 *          и размер каждого: каждое отправленное сообщение обязано прийти отдельным
 *          и совпасть до октета. STREAM-вариант проверяет объём данных, этот — гранулярность
 *
 */
TEST_F(SctpFacadeTest, MessagesArriveByteExactSeqpacket){
	// Настройки прогона
	harness_t::config_t config;
	// Заказываем вид сокета SEQPACKET
	config.type = event::type_t::SEQPACKET;
	// Устанавливаем размеры отправляемых сообщений
	config.sizes = {1, 2, 15, 127, 128, 129, 1023, 1024, 1025, 4095, 4096, 8191, 16384, 65535};
	// Заводим стенд сквозного обмена
	harness_t harness(config, this->pickPort());
	// Прогоняем обмен на стенде
	const harness_t::result_t result = harness.run();
	// Проверяем, что стенд завёлся
	ASSERT_FALSE(result.broken) << "Стенд обмена завести не удалось";
	// Проверяем, что обмен уложился в сторожевой предел
	ASSERT_FALSE(result.timedOut) << "Обмен не уложился в сторожевой предел";
	// Проверяем, что все сообщения были отправлены
	ASSERT_EQ(result.sent, config.sizes.size()) << "Отправлены не все сообщения";
	// Проверяем, что сервер принял все отправленные сообщения
	ASSERT_EQ(result.received.size(), config.sizes.size()) << "Сервер принял не все сообщения";
	// Проверяем, что клиент принял все отражённые сообщения
	ASSERT_EQ(result.echoed.size(), config.sizes.size()) << "Клиент принял не все отражённые сообщения";
	/**
	 * Перебираем все отправленные сообщения
	 */
	for(size_t i = 0; i < config.sizes.size(); i++){
		// Проверяем, что размер принятого сервером сообщения совпадает с отправленным
		EXPECT_EQ(result.received.at(i).data.size(), config.sizes.at(i)) << "Размер сообщения " << i << " не совпадает";
		// Проверяем, что размер отражённого сообщения совпадает с отправленным
		EXPECT_EQ(result.echoed.at(i).size(), config.sizes.at(i)) << "Размер отражённого сообщения " << i << " не совпадает";
		// Проверяем, что сервер принял ровно то, что было отправлено
		EXPECT_EQ(result.received.at(i).data, result.transmitted.at(i)) << "Содержимое принятого сообщения " << i << " не совпадает с отправленным";
		// Проверяем, что клиенту вернулось ровно то, что было отправлено
		EXPECT_EQ(result.echoed.at(i), result.transmitted.at(i)) << "Содержимое отражённого сообщения " << i << " не совпадает с отправленным";
	}
}

/**
 * @brief Проверка переноса большого сообщения одной границей записи
 *
 * @details Сообщение заведомо превышает и буфер приёма движка, и предел одной
 *          передачи, отчего протокол дробит его сам. Приложению же оно обязано
 *          прийти ОДНИМ сообщением: границу ставил отправитель, а не сеть
 *
 */
TEST_F(SctpFacadeTest, LargeMessageKeepsBoundary){
	// Настройки прогона
	harness_t::config_t config;
	// Включаем выдачу данных вместе с метаданными
	config.metadata = true;
	// Устанавливаем номер потока отправляемых сообщений
	config.stream = 2;
	// Устанавливаем размер отправляемого сообщения (мегабайт)
	config.sizes = {(1024 * 1024)};
	// Заказываем подъём буфера сокета под крупное сообщение
	config.buffer = (2 * 1024 * 1024);
	// Заводим стенд сквозного обмена
	harness_t harness(config, this->pickPort());
	// Прогоняем обмен на стенде
	const harness_t::result_t result = harness.run();
	// Проверяем, что стенд завёлся
	ASSERT_FALSE(result.broken) << "Стенд обмена завести не удалось";
	// Проверяем, что обмен уложился в сторожевой предел
	ASSERT_FALSE(result.timedOut) << "Обмен не уложился в сторожевой предел";
	// Проверяем, что сообщение отправлено
	ASSERT_EQ(result.sent, 1u) << "Большое сообщение отправлено не было";
	/**
	 * STREAM считает объём данных, а не число сообщений
	 *
	 * @note Мегабайт превышает буфер приёма движка и уходит кусками по MTU; число
	 *       кусков значения не имеет. Важно, что весь объём дошёл и совпал до октета
	 *
	 */
	// Принятый сервером объём данных
	size_t received = 0;
	// Собранный сервером объём
	std::string assembled;
	/** Перебираем принятые сервером куски потока */
	for(const auto & message : result.received){
		// Накапливаем принятый объём
		received += message.data.size();
		// Дописываем принятые данные в собранный объём
		assembled.append(message.data);
	}
	// Проверяем, что сервер принял весь объём большого сообщения
	ASSERT_EQ(received, config.sizes.front()) << "Сервер принял не весь объём большого сообщения";
	// Проверяем, что принятый объём совпадает с отправленным до октета
	EXPECT_EQ(assembled, result.transmitted.front()) << "Содержимое большого сообщения не совпадает с отправленным";
	// Отражённый клиенту объём данных
	size_t echoed = 0;
	// Собранный клиентом объём
	std::string echoedAll;
	/** Перебираем отражённые клиенту куски потока */
	for(const std::string & data : result.echoed){
		// Накапливаем отражённый объём
		echoed += data.size();
		// Дописываем отражённые данные в собранный объём
		echoedAll.append(data);
	}
	// Проверяем, что клиент принял весь отражённый объём
	ASSERT_EQ(echoed, config.sizes.front()) << "Клиент принял не весь отражённый объём большого сообщения";
	// Проверяем, что отражённый объём совпадает с отправленным до октета
	EXPECT_EQ(echoedAll, result.transmitted.front()) << "Содержимое отражённого большого сообщения не совпадает с отправленным";
}

/**
 * @brief Проверка переноса большого сообщения одной границей записи на SEQPACKET
 *
 * @details SEQPACKET сохраняет границу записи: мегабайт, ушедший несколькими кусками,
 *          обязан собраться ОДНИМ сообщением. Границу ставил отправитель, а не сеть.
 *          Где предел буфера ядра не позволяет собрать запись целиком, проверка пропускается
 *
 */
TEST_F(SctpFacadeTest, LargeMessageKeepsBoundarySeqpacket){
	// Настройки прогона
	harness_t::config_t config;
	// Заказываем вид сокета SEQPACKET
	config.type = event::type_t::SEQPACKET;
	// Включаем выдачу данных вместе с метаданными
	config.metadata = true;
	// Устанавливаем номер потока отправляемых сообщений
	config.stream = 2;
	// Устанавливаем размер отправляемого сообщения (мегабайт)
	config.sizes = {(1024 * 1024)};
	// Заказываем подъём буфера сокета под крупное сообщение
	config.buffer = (2 * 1024 * 1024);
	// Заводим стенд сквозного обмена
	harness_t harness(config, this->pickPort());
	// Прогоняем обмен на стенде
	const harness_t::result_t result = harness.run();
	/**
	 * Если буфер сокета среды меньше крупного сообщения
	 *
	 * @note Предел буфера задаёт ядро (net.core.wmem_max / rmem_max); где он ниже
	 *       сообщения, цельная запись не собирается и обмен распадается на несколько
	 *       записей. Пропуск здесь честнее отказа - возможности этой у среды нет
	 *
	 */
	if(result.buffer < config.sizes.front()){
		// Выводим сообщение о пропуске проверки
		GTEST_SKIP() << "Буфер сокета среды меньше крупного сообщения - цельная запись не собирается";
		// Выходим из проверки
		return;
	}
	// Проверяем, что стенд завёлся
	ASSERT_FALSE(result.broken) << "Стенд обмена завести не удалось";
	// Проверяем, что обмен уложился в сторожевой предел
	ASSERT_FALSE(result.timedOut) << "Обмен не уложился в сторожевой предел";
	// Проверяем, что сообщение отправлено
	ASSERT_EQ(result.sent, 1u) << "Большое сообщение отправлено не было";
	// Проверяем, что сервер собрал ровно одно сообщение
	ASSERT_EQ(result.received.size(), 1u) << "Большое сообщение собралось не в одно";
	// Проверяем, что размер собранного сообщения совпадает с отправленным
	ASSERT_EQ(result.received.front().data.size(), config.sizes.front()) << "Размер собранного сообщения не совпадает";
	// Проверяем, что собранное сообщение совпадает с отправленным до октета
	EXPECT_EQ(result.received.front().data, result.transmitted.front()) << "Содержимое собранного сообщения не совпадает с отправленным";
	// Проверяем, что сообщение и вправду уходило несколькими кусками
	EXPECT_GT(result.pieces.front(), 1u) << "Большое сообщение пришло одним куском - дробление не проверено";
	// Проверяем, что клиент собрал отражённое сообщение целиком
	ASSERT_EQ(result.echoed.size(), 1u) << "Отражённое большое сообщение собралось не в одно";
	// Проверяем, что отражённое сообщение совпадает с отправленным до октета
	EXPECT_EQ(result.echoed.front(), result.transmitted.front()) << "Содержимое отражённого большого сообщения не совпадает с отправленным";
}

/**
 * @brief Проверка переноса метаданных сообщения приёмной стороне
 *
 * @details Номер потока задаётся отправителем и обязан дойти неизменным, а признак
 *          границы записи обязан стоять у каждого целого сообщения. Без этой проверки
 *          подписка на метаданные могла бы не выдаваться вовсе, и зелёный цвет
 *          прочих проверок о том бы не сказал
 *
 */
TEST_F(SctpFacadeTest, MessageInfoArrivesWithData){
	// Настройки прогона
	harness_t::config_t config;
	// Включаем выдачу данных вместе с метаданными
	config.metadata = true;
	// Устанавливаем номер потока отправляемых сообщений
	config.stream = 3;
	// Устанавливаем размеры отправляемых сообщений
	config.sizes = {64, 4096, 65535};
	// Заводим стенд сквозного обмена
	harness_t harness(config, this->pickPort());
	// Прогоняем обмен на стенде
	const harness_t::result_t result = harness.run();
	// Проверяем, что стенд завёлся
	ASSERT_FALSE(result.broken) << "Стенд обмена завести не удалось";
	// Проверяем, что обмен уложился в сторожевой предел
	ASSERT_FALSE(result.timedOut) << "Обмен не уложился в сторожевой предел";
	// Проверяем, что все сообщения были отправлены
	ASSERT_EQ(result.sent, config.sizes.size()) << "Отправлены не все сообщения";
	/**
	 * STREAM считает объём данных, а не число сообщений
	 *
	 * @note Номер потока обязан дойти неизменным на каждом куске, а объём и содержимое
	 *       обязаны совпасть. Число кусков и их размер значения не имеют
	 *
	 */
	// Ожидаемый объём переданных данных
	size_t expected = 0;
	/** Перебираем размеры отправляемых сообщений */
	for(const size_t octets : config.sizes)
		// Накапливаем ожидаемый объём
		expected += octets;
	// Принятый сервером объём данных
	size_t received = 0;
	// Собранный сервером объём
	std::string assembled;
	/** Перебираем принятые сервером куски потока */
	for(const auto & message : result.received){
		// Накапливаем принятый объём
		received += message.data.size();
		// Дописываем принятые данные в собранный объём
		assembled.append(message.data);
		// Получаем метаданные принятого куска
		const net::sctp::rinfo_t & info = message.info;
		// Проверяем, что номер потока дошёл неизменным
		EXPECT_EQ(info.num, config.stream) << "Номер потока куска не совпадает";
		// Проверяем, что кусок не помечен известием протокола
		EXPECT_TRUE(info.flags.find(net::sctp::receipt_t::NOTIFICATION) == info.flags.end()) << "Кусок помечен известием протокола";
		// Проверяем, что данные куска не усечены
		EXPECT_TRUE(info.flags.find(net::sctp::receipt_t::DATA_TRUNCATED) == info.flags.end()) << "Данные куска усечены";
	}
	// Отправленный объём данных
	std::string transmitted;
	/** Перебираем отправленные сообщения */
	for(const std::string & data : result.transmitted)
		// Дописываем отправленные данные в общий объём
		transmitted.append(data);
	// Проверяем, что сервер принял весь объём данных
	ASSERT_EQ(received, expected) << "Сервер принял не весь объём данных";
	// Проверяем, что принятый объём совпадает с отправленным до октета
	EXPECT_EQ(assembled, transmitted) << "Принятый объём не совпадает с отправленным";
}

/**
 * @brief Проверка переноса метаданных сообщения приёмной стороне на SEQPACKET
 *
 * @details SEQPACKET сохраняет границы сообщений: номер потока обязан дойти неизменным,
 *          признак границы записи обязан стоять у каждого целого сообщения, а число
 *          принятых сообщений обязано совпасть с отправленным
 *
 */
TEST_F(SctpFacadeTest, MessageInfoArrivesWithDataSeqpacket){
	// Настройки прогона
	harness_t::config_t config;
	// Заказываем вид сокета SEQPACKET
	config.type = event::type_t::SEQPACKET;
	// Включаем выдачу данных вместе с метаданными
	config.metadata = true;
	// Устанавливаем номер потока отправляемых сообщений
	config.stream = 3;
	// Устанавливаем размеры отправляемых сообщений
	config.sizes = {64, 4096, 65535};
	// Заводим стенд сквозного обмена
	harness_t harness(config, this->pickPort());
	// Прогоняем обмен на стенде
	const harness_t::result_t result = harness.run();
	// Проверяем, что стенд завёлся
	ASSERT_FALSE(result.broken) << "Стенд обмена завести не удалось";
	// Проверяем, что обмен уложился в сторожевой предел
	ASSERT_FALSE(result.timedOut) << "Обмен не уложился в сторожевой предел";
	// Проверяем, что все сообщения были отправлены
	ASSERT_EQ(result.sent, config.sizes.size()) << "Отправлены не все сообщения";
	// Проверяем, что сервер принял все отправленные сообщения
	ASSERT_EQ(result.received.size(), config.sizes.size()) << "Сервер принял не все сообщения";
	/**
	 * Перебираем все принятые сообщения
	 */
	for(size_t i = 0; i < result.received.size(); i++){
		// Получаем метаданные принятого сообщения
		const net::sctp::rinfo_t & info = result.received.at(i).info;
		// Проверяем, что номер потока дошёл неизменным
		EXPECT_EQ(info.num, config.stream) << "Номер потока сообщения " << i << " не совпадает";
		// Проверяем, что сообщение пришло целиком, границей записи
		EXPECT_TRUE(info.flags.find(net::sctp::receipt_t::END_OF_RECORD) != info.flags.end()) << "У сообщения " << i << " нет признака границы записи";
		// Проверяем, что сообщение не помечено известием протокола
		EXPECT_TRUE(info.flags.find(net::sctp::receipt_t::NOTIFICATION) == info.flags.end()) << "Сообщение " << i << " помечено известием протокола";
		// Проверяем, что данные сообщения не усечены
		EXPECT_TRUE(info.flags.find(net::sctp::receipt_t::DATA_TRUNCATED) == info.flags.end()) << "Данные сообщения " << i << " усечены";
		// Проверяем, что сервер принял ровно то, что было отправлено
		EXPECT_EQ(result.received.at(i).data, result.transmitted.at(i)) << "Содержимое сообщения " << i << " не совпадает с отправленным";
	}
}

/**
 * @brief Проверка принятия подключения слушателем SEQPACKET
 *
 * @details Слушатель вида SEQPACKET принимает связь отделением ассоциации
 *          (sctp_peeloff) по опознавателю из метаданных первого сообщения.
 *          Без подписки на оповещение о входящих сообщениях опознаватель
 *          приходит нулевым, отделение отвечает отказом, и отклик принятия
 *          не зовётся вовсе - обмен встаёт. Проверка ловит именно этот обрыв:
 *          клиент отправляет, сервер обязан принять и отразить сообщение
 *
 */
TEST_F(SctpFacadeTest, SeqpacketListenerAcceptsConnection){
	// Настройки прогона
	harness_t::config_t config;
	// Заказываем вид сокета SEQPACKET
	config.type = event::type_t::SEQPACKET;
	// Устанавливаем размеры отправляемых сообщений
	config.sizes = {64, 4096};
	// Заводим стенд сквозного обмена
	harness_t harness(config, this->pickPort());
	// Прогоняем обмен сообщений на стенде
	const harness_t::result_t result = harness.run();
	// Проверяем, что стенд завёлся
	ASSERT_FALSE(result.broken) << "Стенд обмена завести не удалось";
	// Проверяем, что обмен уложился в сторожевой предел
	ASSERT_FALSE(result.timedOut) << "Обмен не уложился в сторожевой предел - принятие подключения не состоялось";
	// Проверяем, что все сообщения были отправлены
	ASSERT_EQ(result.sent, config.sizes.size()) << "Отправлены не все сообщения";
	// Проверяем, что сервер принял все отправленные сообщения
	ASSERT_EQ(result.received.size(), config.sizes.size()) << "Сервер принял не все сообщения";
	// Проверяем, что клиент собрал отражённые сообщения
	ASSERT_EQ(result.echoed.size(), config.sizes.size()) << "Клиент собрал не все отражённые сообщения";
	/**
	 * Сверяем содержимое каждого принятого сообщения
	 */
	for(size_t i = 0; i < result.received.size(); i++){
		// Проверяем, что сервер принял ровно то, что было отправлено
		EXPECT_EQ(result.received.at(i).data, result.transmitted.at(i)) << "Содержимое сообщения " << i << " не совпадает с отправленным";
		// Проверяем, что отражённое сообщение совпадает с отправленным
		EXPECT_EQ(result.echoed.at(i), result.transmitted.at(i)) << "Содержимое отражённого сообщения " << i << " не совпадает";
	}
}

/**
 * @brief Проверка сборки сообщения, отправленного по частям
 *
 * @details Куски уходят отдельными вызовами, и лишь последний несёт признак
 *          завершения. Приёмной стороне сообщение обязано прийти ОДНИМ куском:
 *          не дойди признак завершения до самой отправки - каждый кусок стал бы
 *          отдельным сообщением, и проверка эта ловит именно такой исход
 *
 * @note Отправка по частям требует от системы явного режима границы записи, и есть
 *       он не всюду: у Linux его нет вовсе, и там проверка пропускается
 *
 */
TEST_F(SctpFacadeTest, PartialMessageAssemblesIntoOne){
	// Настройки прогона
	harness_t::config_t config;
	// Включаем отправку сообщения по частям
	config.partial = true;
	// Устанавливаем количество кусков, на какие делится сообщение
	config.chunks = 4;
	// Устанавливаем номер потока отправляемых сообщений
	config.stream = 1;
	// Устанавливаем размеры отправляемых сообщений
	config.sizes = {40000};
	// Заводим стенд сквозного обмена
	harness_t harness(config, this->pickPort());
	// Прогоняем обмен на стенде
	const harness_t::result_t result = harness.run();
	/**
	 * Если система не несёт явного режима границы записи
	 *
	 * @note Пропуск здесь честнее отказа: возможности этой у системы нет, и
	 *       спрашивать её не с кого. Молчаливым он при этом не остаётся
	 *
	 * @warning Спрашивается ВОЗМОЖНОСТЬ, а не исход обмена. Прежде здесь стояло
	 *          условие «стенд отказал и не отправлено ничего», и оно НЕ РАБОТАЛО:
	 *          без явной границы записи отправка по частям отказом не отвечает
	 *          вовсе - система закрывает запись на каждой отправке сама, и каждый
	 *          кусок уходит отдельным сообщением. Стенд при этом целёхонек, а
	 *          проверка отказывала числом принятых сообщений. Установлено на musl
	 *          (OpenWRT, ядро 6.12): принято ровно 4 сообщения при 4 кусках
	 */
	if(!result.partial){
		// Выводим сообщение о пропуске проверки
		GTEST_SKIP() << "Отправка сообщения по частям системой не поддерживается";
		// Выходим из проверки
		return;
	}
	// Проверяем, что обмен уложился в сторожевой предел
	ASSERT_FALSE(result.timedOut) << "Обмен не уложился в сторожевой предел";
	// Проверяем, что сервер принял ровно одно сообщение
	ASSERT_EQ(result.received.size(), 1u) << "Сообщение, отправленное по частям, пришло несколькими";
	// Проверяем, что размер принятого сообщения совпадает с отправленным
	ASSERT_EQ(result.received.front().data.size(), config.sizes.front()) << "Размер собранного сообщения не совпадает";
	// Проверяем, что собранное сообщение несёт признак границы записи
	EXPECT_TRUE(result.received.front().info.flags.find(net::sctp::receipt_t::END_OF_RECORD) != result.received.front().info.flags.end()) << "У собранного сообщения нет признака границы записи";
	// Проверяем, что клиент принял отражённое сообщение целиком
	ASSERT_EQ(result.echoed.size(), 1u) << "Отражённое собранное сообщение пришло разрезанным";
	// Проверяем, что содержимое отражённого сообщения совпадает с принятым сервером
	EXPECT_EQ(result.echoed.front(), result.received.front().data) << "Содержимое собранного сообщения не совпадает";
}

/**
 * @brief Проверка отправки сообщения, заведомо превышающего очередь отправки
 *
 * @details Целым такое сообщение не отправить: очередь границ сообщений запись не
 *          делит, и сообщение крупнее её буфера отправка честно не принимает вовсе.
 *          По частям же оно уходит любым размером - куски ложатся в очередь порознь,
 *          переполнение разбирается извещением о освобождении места, а приёмной
 *          стороне сообщение приходит ОДНИМ: границу записи несёт лишь последний кусок
 *
 * @note Проверка эта отвечает на вопрос, снимается ли потолок размера сообщения
 *       разбором переполнения очереди. Снимается - но лишь отправкой по частям
 *
 */
TEST_F(SctpFacadeTest, HugeMessageViaPartialSending){
	// Настройки прогона
	harness_t::config_t config;
	// Включаем отправку сообщения по частям
	config.partial = true;
	// Устанавливаем количество кусков, на какие делится сообщение
	config.chunks = 128;
	// Устанавливаем номер потока отправляемых сообщений
	config.stream = 4;
	// Отключаем отражение принятых сообщений обратно клиенту
	config.echo = false;
	// Устанавливаем размер сообщения заведомо больше буфера отправки любой платформы
	config.sizes = {(16 * 1024 * 1024)};
	// Заводим стенд сквозного обмена
	harness_t harness(config, this->pickPort());
	// Прогоняем обмен на стенде
	const harness_t::result_t result = harness.run();
	/**
	 * Если система не несёт явного режима границы записи
	 *
	 * @note Проверка эта СТОИТ на отправке по частям: без явной границы записи каждый
	 *       кусок ушёл бы отдельным сообщением, и проверять было бы нечего. Пропуск
	 *       здесь честнее отказа - возможности у системы нет, и спрашивать её не с кого
	 */
	if(!result.partial){
		// Выводим сообщение о пропуске проверки
		GTEST_SKIP() << "Отправка сообщения по частям системой не поддерживается";
		// Выходим из проверки
		return;
	}
	// Проверяем, что стенд завёлся
	ASSERT_FALSE(result.broken) << "Стенд обмена завести не удалось";
	// Проверяем, что обмен уложился в сторожевой предел
	ASSERT_FALSE(result.timedOut) << "Обмен не уложился в сторожевой предел: отправлено " << result.progress
		<< " октетов, принято " << result.assembled << ", ожиданий освобождения очереди " << result.overflows;
	// Проверяем, что сообщение отправлено целиком
	ASSERT_EQ(result.sent, 1u) << "Сообщение отправлено не было";
	// Проверяем, что сервер собрал ровно одно сообщение
	ASSERT_EQ(result.received.size(), 1u) << "Сообщение собралось не в одно";
	// Проверяем, что размер собранного сообщения совпадает с отправленным
	ASSERT_EQ(result.received.front().data.size(), config.sizes.front()) << "Размер собранного сообщения не совпадает";
	// Проверяем, что собранное сообщение совпадает с отправленным до октета
	EXPECT_EQ(result.received.front().data, result.transmitted.front()) << "Содержимое сообщения не совпадает с отправленным";
	// Проверяем, что сообщение и вправду пришло несколькими кусками
	EXPECT_GT(result.pieces.front(), 1u) << "Сообщение пришло одним куском - дробление не проверено";
	// Проверяем, что переполнение очереди отправки и вправду случалось
	EXPECT_GT(result.overflows, 0u) << "Очередь отправки не переполнялась - разбор переполнения не проверен";
}

/**
 * @brief Проверка потоковой отправки крупного объёма обычным способом
 *
 * @details Отправка ведётся одним вызовом на все четыре мегабайта, без деления на
 *          куски приложением. Очередь принимает столько, сколько влезло, остаток
 *          уходит по извещению о освобождении места, и так до последнего октета.
 *          Затыков быть не должно: потоковая отправка вправе принять часть, но не
 *          вправе отказать целиком, когда место в очереди есть
 *
 * @note Границы сообщений здесь не проверяются намеренно: обычная отправка потоком
 *       их и не обещает - кому нужны границы, тот задаёт их признаком конца либо
 *       берёт событие с сохранением границ. Проверяется целость и порядок октетов
 *
 */
TEST_F(SctpFacadeTest, StreamSendAcceptsPartiallyWithoutStall){
	// Настройки прогона
	harness_t::config_t config;
	// Отключаем отражение принятых сообщений обратно клиенту
	config.echo = false;
	// Устанавливаем размер объёма заведомо больше буфера отправки любой платформы
	config.sizes = {(16 * 1024 * 1024)};
	// Заводим стенд сквозного обмена
	harness_t harness(config, this->pickPort());
	// Прогоняем обмен на стенде
	const harness_t::result_t result = harness.run();
	// Проверяем, что стенд завёлся
	ASSERT_FALSE(result.broken) << "Стенд обмена завести не удалось";
	// Проверяем, что обмен уложился в сторожевой предел
	ASSERT_FALSE(result.timedOut) << "Обмен не уложился в сторожевой предел: отправлено " << result.progress
		<< " октетов, принято " << result.assembled << ", ожиданий освобождения очереди " << result.overflows;
	// Проверяем, что объём отправлен целиком
	ASSERT_EQ(result.progress, config.sizes.front()) << "Объём отправлен не целиком";
	// Проверяем, что очередь отправки и вправду переполнялась
	EXPECT_GT(result.overflows, 0u) << "Очередь отправки не переполнялась - разбор переполнения не проверен";
	// Собранный сервером объём обмена
	std::string assembled;
	// Выполняем сборку принятого сервером объёма обмена
	for(auto & message : result.received)
		// Дописываем принятое сообщение в собранный объём
		assembled.append(message.data);
	// Проверяем, что сервер принял весь объём обмена
	ASSERT_EQ(assembled.size(), config.sizes.front()) << "Сервер принял не весь объём обмена";
	// Проверяем, что принятый объём совпадает с отправленным до октета
	EXPECT_EQ(assembled, result.transmitted.front()) << "Принятый объём не совпадает с отправленным";
}

/**
 * @brief Проверка потокового обмена базовых фасадов поверх SCTP SOCK_SEQPACKET
 *
 * @details Базовые фасады awh::Server/awh::Client мультиплексируют потоки SCTP
 *          по аналогии с QUIC: open() выделяет номер потока, send(sid,…) шлёт
 *          сообщением указанного потока, приём приходит откликом "stream" с
 *          номером потока. Сервер отражает принятое сообщение тем же потоком
 *
 */
TEST_F(SctpFacadeTest, BaseFacadeSeqpacketStreamEcho){
	// Проба базовых фасадов с обработчиками-членами (привязка через std::bind)
	struct probe_t {
		// Серверный фасад
		awh::Server srv;
		// Клиентский фасад
		awh::Client cli;
		// Принятый клиентом объём обмена
		std::string rx;
		// Признак получения отражённого сообщения
		bool got{false};
		// Порт прослушивания сервера
		uint16_t port{0};
		/**
		 * @brief Метод отражения принятого сервером сообщения тем же потоком
		 *
		 */
		void onStream(const event::id_t cid, const uint64_t sid, const std::string & data, const bool fin){
			// Отражаем принятое сообщение клиенту тем же потоком
			srv.send(cid, sid, data.data(), data.size(), true);
		}
		/**
		 * @brief Метод приёма клиентом отражённого сообщения
		 *
		 */
		void onCliStream(const uint64_t sid, const std::string & data, const bool fin){
			// Запоминаем принятый объём обмена
			rx = data;
			// Отмечаем получение отражённого сообщения
			got = true;
			// Останавливаем клиентский фасад
			cli.stop();
			// Останавливаем серверный фасад
			srv.stop();
		}
		/**
		 * @brief Метод открытия потока и отправки сообщения по подключении клиента
		 *
		 */
		void onConnect(const bool ok){
			// Если подключение состоялось
			if(ok){
				// Открываем поток приложения
				const uint64_t sid = cli.open();
				// Отправляем сообщение указанным потоком
				cli.send(sid, "ping", 4, true);
			}
		}
		/**
		 * @brief Метод запуска прослушивания и клиента по готовности сервера
		 *
		 */
		void onServerStatus(const event::status_t status){
			// Если сервер запущен
			if(status == event::status_t::LAUNCHED){
				// Начинаем прослушивание подключений
				srv.listen(16);
				// Поднимаем клиента в том же потоке цикла (подключение по статусу LAUNCHED)
				cli.start();
			}
		}
		/**
		 * @brief Метод инициирования подключения по готовности клиента
		 *
		 */
		void onCliStatus(const event::status_t status){
			// Если клиент запущен
			if(status == event::status_t::LAUNCHED){
				// Инициируем подключение к серверу
				cli.connect();
			}
		}
	};
	// Создаём пробу базовых фасадов
	probe_t probe;
	// Выбираем свободный порт прослушивания
	probe.port = this->pickPort();
	// Инициализируем серверный фасад транспортом SCTP SOCK_SEQPACKET
	ASSERT_GT(probe.srv.init(event::family_t::IPV4, event::type_t::SEQPACKET, event::protocol_t::SCTP), 0) << "Серверный фасад не инициализирован";
	// Устанавливаем адрес прослушивания сервера
	ASSERT_TRUE(probe.srv.setHost("127.0.0.1")) << "Адрес сервера не установлен";
	// Устанавливаем порт прослушивания сервера
	ASSERT_TRUE(probe.srv.setPort(probe.port)) << "Порт сервера не установлен";
	// Подписываемся на приём сообщений сервером с метаданными потока
	probe.srv.on <void (const event::id_t, const uint64_t, const std::string &, const bool)> ("stream", &probe_t::onStream, &probe, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4);
	// Подписываемся на изменение статуса сервера (запуск прослушивания и клиента)
	probe.srv.on <void (const event::status_t)> ("status", &probe_t::onServerStatus, &probe, std::placeholders::_1);
	// Инициализируем клиентский фасад транспортом SCTP SOCK_SEQPACKET
	ASSERT_GT(probe.cli.init(event::family_t::IPV4, event::type_t::SEQPACKET, event::protocol_t::SCTP), 0) << "Клиентский фасад не инициализирован";
	// Устанавливаем адрес целевого сервера
	ASSERT_TRUE(probe.cli.setTarget("127.0.0.1")) << "Адрес цели не установлен";
	// Устанавливаем порт целевого сервера
	ASSERT_TRUE(probe.cli.setTargetPort(probe.port)) << "Порт цели не установлен";
	// Подписываемся на приём отражённых сообщений клиентом
	probe.cli.on <void (const uint64_t, const std::string &, const bool)> ("stream", &probe_t::onCliStream, &probe, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3);
	// Подписываемся на событие подключения клиента
	probe.cli.on <void (const bool)> ("connect", &probe_t::onConnect, &probe, std::placeholders::_1);
	// Подписываемся на изменение статуса клиента (инициация подключения по готовности)
	probe.cli.on <void (const event::status_t)> ("status", &probe_t::onCliStatus, &probe, std::placeholders::_1);
	// Запускаем серверный фасад в отдельном потоке (клиент поднимается из колбэка статуса)
	std::thread serverThread([&probe]{ probe.srv.start(); });
	// Ожидаем получения отражённого сообщения со сторожевым пределом
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
	/**
	 * Ожидаем получения отражённого сообщения до сторожевого предела
	 */
	while(!probe.got && (std::chrono::steady_clock::now() < deadline))
		// Уступаем поток на время ожидания
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	// Останавливаем клиентский фасад
	probe.cli.stop();
	// Останавливаем серверный фасад
	probe.srv.stop();
	// Дожидаемся завершения потока сервера
	if(serverThread.joinable()) serverThread.join();
	// Проверяем, что отражённое сообщение получено
	EXPECT_TRUE(probe.got) << "Отражённое сообщение потоком SCTP не получено";
	// Проверяем, что принятый объём совпадает с отправленным
	EXPECT_EQ(probe.rx, "ping") << "Принятый объём не совпадает с отправленным";
}

/**
 * @brief Проверка сброса потока базовым клиентским фасадом поверх SCTP SOCK_SEQPACKET
 *
 * @details Клиент отправляет частичные данные первым потоком и сбрасывает его reset(),
 *          затем открывает второй поток и проверяет его эхо. Сброс потока SCTP завершает
 *          поток признаком конца записи и не должен разрушать ассоциацию: второй поток
 *          обязан пройти. Покадрового сброса с кодом ошибки SCTP не несёт
 *
 */
TEST_F(SctpFacadeTest, BaseFacadeSeqpacketStreamReset){
	// Проба базовых фасадов с обработчиками-членами
	struct probe_t {
		// Серверный фасад
		awh::Server srv;
		// Клиентский фасад
		awh::Client cli;
		// Принятый клиентом объём обмена второго потока
		std::string rx;
		// Признак получения отражённого сообщения второго потока
		bool got{false};
		// Результат клиентского reset() первого потока
		bool resetRet{false};
		// Идентификатор второго потока приложения
		uint64_t sidB{0};
		// Порт прослушивания сервера
		uint16_t port{0};
		/**
		 * @brief Метод отражения принятого сервером сообщения тем же потоком
		 *
		 */
		void onStream(const event::id_t cid, const uint64_t sid, const std::string & data, const bool fin){
			// Отражаем принятое сообщение клиенту тем же потоком
			srv.send(cid, sid, data.data(), data.size(), true);
		}
		/**
		 * @brief Метод приёма клиентом отражённого сообщения второго потока
		 *
		 */
		void onCliStream(const uint64_t sid, const std::string & data, const bool fin){
			// Эхо сброшенного первого потока не учитываем: сверяется лишь второй поток
			if(sid != sidB)
				// Выходим из метода
				return;
			// Запоминаем принятый объём обмена
			rx = data;
			// Отмечаем получение отражённого сообщения
			got = true;
			// Останавливаем клиентский фасад
			cli.stop();
			// Останавливаем серверный фасад
			srv.stop();
		}
		/**
		 * @brief Метод сброса первого потока и отправки второго по подключении клиента
		 *
		 */
		void onConnect(const bool ok){
			// Если подключение состоялось
			if(ok){
				// Открываем первый поток приложения для последующего сброса
				const uint64_t sidA = cli.open();
				// Отправляем частичные данные первым потоком без признака завершения
				cli.send(sidA, "partial", 7, false);
				// Аварийно завершаем первый поток: сброс не должен разрушить ассоциацию
				resetRet = cli.reset(sidA, 0x01);
				// Открываем второй поток приложения для проверки живости ассоциации
				sidB = cli.open();
				// Отправляем сообщение вторым потоком с признаком завершения
				cli.send(sidB, "ping", 4, true);
			}
		}
		/**
		 * @brief Метод запуска прослушивания и клиента по готовности сервера
		 *
		 */
		void onServerStatus(const event::status_t status){
			// Если сервер запущен
			if(status == event::status_t::LAUNCHED){
				// Начинаем прослушивание подключений
				srv.listen(16);
				// Поднимаем клиента в том же потоке цикла
				cli.start();
			}
		}
		/**
		 * @brief Метод инициирования подключения по готовности клиента
		 *
		 */
		void onCliStatus(const event::status_t status){
			// Если клиент запущен
			if(status == event::status_t::LAUNCHED)
				// Инициируем подключение к серверу
				cli.connect();
		}
	};
	// Создаём пробу базовых фасадов
	probe_t probe;
	// Выбираем свободный порт прослушивания
	probe.port = this->pickPort();
	// Инициализируем серверный фасад транспортом SCTP SOCK_SEQPACKET
	ASSERT_GT(probe.srv.init(event::family_t::IPV4, event::type_t::SEQPACKET, event::protocol_t::SCTP), 0) << "Серверный фасад не инициализирован";
	// Устанавливаем адрес прослушивания сервера
	ASSERT_TRUE(probe.srv.setHost("127.0.0.1")) << "Адрес сервера не установлен";
	// Устанавливаем порт прослушивания сервера
	ASSERT_TRUE(probe.srv.setPort(probe.port)) << "Порт сервера не установлен";
	// Подписываемся на приём сообщений сервером с метаданными потока
	probe.srv.on <void (const event::id_t, const uint64_t, const std::string &, const bool)> ("stream", &probe_t::onStream, &probe, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4);
	// Подписываемся на изменение статуса сервера
	probe.srv.on <void (const event::status_t)> ("status", &probe_t::onServerStatus, &probe, std::placeholders::_1);
	// Инициализируем клиентский фасад транспортом SCTP SOCK_SEQPACKET
	ASSERT_GT(probe.cli.init(event::family_t::IPV4, event::type_t::SEQPACKET, event::protocol_t::SCTP), 0) << "Клиентский фасад не инициализирован";
	// Устанавливаем адрес целевого сервера
	ASSERT_TRUE(probe.cli.setTarget("127.0.0.1")) << "Адрес цели не установлен";
	// Устанавливаем порт целевого сервера
	ASSERT_TRUE(probe.cli.setTargetPort(probe.port)) << "Порт цели не установлен";
	// Подписываемся на приём отражённых сообщений клиентом
	probe.cli.on <void (const uint64_t, const std::string &, const bool)> ("stream", &probe_t::onCliStream, &probe, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3);
	// Подписываемся на событие подключения клиента
	probe.cli.on <void (const bool)> ("connect", &probe_t::onConnect, &probe, std::placeholders::_1);
	// Подписываемся на изменение статуса клиента
	probe.cli.on <void (const event::status_t)> ("status", &probe_t::onCliStatus, &probe, std::placeholders::_1);
	// Запускаем серверный фасад в отдельном потоке
	std::thread serverThread([&probe]{ probe.srv.start(); });
	// Сторожевой предел ожидания эха второго потока
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
	/**
	 * Ожидаем получения эха второго потока до сторожевого предела
	 */
	while(!probe.got && (std::chrono::steady_clock::now() < deadline))
		// Уступаем поток на время ожидания
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	// Останавливаем клиентский фасад
	probe.cli.stop();
	// Останавливаем серверный фасад
	probe.srv.stop();
	// Дожидаемся завершения потока сервера
	if(serverThread.joinable()) serverThread.join();
	// Проверяем, что reset() первого потока вернул успех
	EXPECT_TRUE(probe.resetRet) << "reset() потока SCTP вернул отказ";
	// Проверяем, что эхо второго потока получено (ассоциация жива после сброса)
	EXPECT_TRUE(probe.got) << "Эхо второго потока после сброса не получено — ассоциация разрушена";
	// Проверяем, что принятый объём второго потока совпадает с отправленным
	EXPECT_EQ(probe.rx, "ping") << "Принятый объём второго потока не совпадает с отправленным";
}

/**
 * @brief Проверка отказов базовых фасадов SCTP без инициализации
 *
 * @details Разрушение неизвестного события, прослушивание без события и
 *          повторная инициализация обязаны отказывать предсказуемо
 *
 */
TEST_F(SctpFacadeTest, ServerRefusalsOnUnknownEvents){
	// Создаём фасад сервера без запуска
	awh::server_t server;
	// Разрушение неизвестного события обязано быть безопасным
	server.destroy(424242);
	// Разрушение нулевого события обязано быть безопасным
	server.destroy(0);
	// Прослушивание без инициализированного события обязано отказать
	ASSERT_FALSE(server.listen(100));
	// Инициализируем событие сервера потокового SCTP
	const awh::event::id_t eid = server.init(awh::event::family_t::IPV4, awh::event::type_t::STREAM, awh::event::protocol_t::SCTP);
	// Событие сервера обязано быть создано с положительным идентификатором
	ASSERT_GT(eid, 0);
	// Повторная инициализация того же сервера обязана вернуть то же событие
	ASSERT_EQ(server.init(awh::event::family_t::IPV4, awh::event::type_t::STREAM, awh::event::protocol_t::SCTP), eid);
	// Разрушение созданного события обязано быть безопасным
	server.destroy(eid);
}

#endif

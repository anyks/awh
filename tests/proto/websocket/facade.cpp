/**
 * @file facade.cpp
 * @date 2026-12-08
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
 * @brief Интеграционный тест серверного фасада WebSocket поверх HTTP/1.1 — проверка переключения
 *        протокола Upgrade и сквозного обмена кадрами по реальным TCP-сокетам в одном процессе (loopback)
 *
 * @details База событий едина на весь процесс: цикл событий запускает и блокирует ровно один
 *          юнит-лаунчер. Сервер WebSocket поднимается лаунчером в фоновом потоке, клиент стартует
 *          из статус-коллбэка сервера. Клиент шлёт запрос Upgrade, получает ответ 101, отправляет
 *          маскированный кадр текста и принимает немаскированный кадр эха от сервера
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <atomic>

/**
 * Подключаем заголовочные файлы тестового фреймворка
 */
#include <gtest/gtest.h>

/**
 * Подключаем заголовочный файл выбора свободного порта тестового узла
 */
#include "../http/proxy/port.hpp"

/**
 * Подключаем заголовочные файлы фасадов сервера WebSocket и клиента
 */
#include "../../../include/server/websocket.hpp"
#include "../../../include/client/websocket.hpp"
#include "../../../include/client/client.hpp"
#include "../../../include/server/http/proxy.hpp"
#include "../../../include/server/socks5.hpp"
#include "../../../include/unit/notifier.hpp"
#include "../../../include/unit/timer.hpp"
#include "../../../include/cryptography/tls/coder.hpp"
#include "../../../include/proto/quic/params.hpp"
#include "../../../include/proto/websocket/client.hpp"
#include "../../../include/proto/http/parser/http2/http.hpp"
#include "../../../include/proto/http/parser/http3/http.hpp"
#include "../quic/quic.hpp"

/**
 * Системные заголовочные файлы ожидания готовности гнезда
 */
#if !defined(_WIN32) && !defined(_WIN64)
	/**
	 * Заголовок ожидания готовности гнезда
	 */
	#include <sys/select.h>

/**
 * Снимаем макросы MS Windows, сталкивающиеся с именами членов перечислений AWH
 *
 * @details Проверка называет члены STRICT, TEXT и FAILED в своём коде, а заголовки
 *          AWH возвращают эти имена потребителю следом за своими объявлениями.
 *          Потому файл защищает себя той же парой, как в tests/net/io/static.cpp:
 *          снятие после всех подключений и возврат в самом конце файла
 *
 */
#include "../../../include/sys/macro/suppress.hpp"
#endif

/**
 * Используем пространство имён AWH
 */
using namespace awh;
/**
 * Используем пространство имён заполнителей связывания функций
 */
using namespace std::placeholders;

/**
 * @brief Внутренние средства интеграционного окружения фасада WebSocket
 *
 */
namespace {
	/**
	 * @brief Структура итогов прогона
	 *
	 */
	typedef struct Result {
		// Признак принятого эха сообщения
		bool echoed;
		// Признак прерывания сторожевым таймаутом
		bool timedOut;
		// Признак полученного ответа 101
		bool upgraded;
		// Признак полученного клиентом ответа на пинг
		bool ponged;
		// Признак полученного сервером пинга клиента
		bool pinged;
		// Признак полученного сервером ответа на пинг
		bool serverPonged;
		// Признак полученного клиентом пинга сервера
		bool clientPinged;
		// Признак полученного сервером допустимого заголовка запроса клиента
		bool requestCustom;
		// Признак фильтрации недопустимых и служебных заголовков запроса
		bool requestFiltered;
		// Признак полученного допустимого заголовка ответа сервера
		bool responseCustom;
		// Признак фильтрации недопустимых и служебных заголовков ответа
		bool responseFiltered;
		// Код закрытия сессии по событию фасада
		uint16_t closeCode;
		/**
		 * @brief Конструктор структуры "Result"
		 *
		 */
		explicit Result() noexcept :
		 echoed(false), timedOut(false), upgraded(false),
		 ponged(false), pinged(false), serverPonged(false), clientPinged(false),
		 requestCustom(false), requestFiltered(false), responseCustom(false), responseFiltered(false), closeCode(0) {}
	} result_t;
	/**
	 * @brief Класс тестового клиента, инициирующего подключение на запуске
	 *
	 * @details Базовый фасад клиента не подключается сам: подкласс повторяет образец
	 *          client::Socks5, выполняя connect и launch события на статусе LAUNCHED
	 *
	 */
	class ProbeClient : public client_t {
		private:
			// Признак выполненного подключения
			bool _connected;
		public:
			/**
			 * @brief Метод обработки изменения статуса запуска события клиента
			 *
			 * @param index  индекс очереди запускаемого события
			 * @param status новый статус клиента
			 *
			 */
			void status(const uint8_t index, const event::status_t status) noexcept override {
				// Если запущено событие клиента и подключение ещё не выполнялось
				if((index == 0) && (status == event::status_t::LAUNCHED) && !this->_connected){
					// Инициируем подключение к серверу по идентификатору события клиента
					if(this->_unit->client.connect(static_cast <event::id_t> (this->_id.eid))){
						// Запоминаем признак выполненного подключения
						this->_connected = true;
						// Запускаем событие клиента после подключения
						this->_unit->client.launch(this->_id.eid);
					}
				}
			}
			/**
			 * @brief Конструктор класса "ProbeClient"
			 *
			 */
			explicit ProbeClient() noexcept : client_t(), _connected(false) {}
	};
	/**
	 * @brief Класс интеграционного окружения фасада WebSocket (loopback клиент ↔ сервер)
	 *
	 */
	class Harness {
		private:
			// Уведомитель сторожевого таймаута
			unit::notifier_t _notifier;
			// Идентификатор события уведомителя сторожевого таймаута
			event::id_t _watchdog;
			// Серверный фасад WebSocket
			server::websocket_t _server;
			// Клиентский фасад raw-обмена по TCP
			ProbeClient _client;
			// Кодек кадров WebSocket клиентской стороны
			proto::websocket::client_t _codec;
			// Контекст разбора кадров клиента
			proto::websocket_t::ctx_t _ctx;
			// Накопитель принятых клиентом октетов
			std::string _rx;
			// Стадия обмена: 0 — ответ Upgrade, 1 — кадр эха
			uint8_t _stage;
			// Порт прослушивания сервера
			uint16_t _port;
			// Итоги прогона
			result_t _result;
		private:
			/**
			 * @brief Метод обработки изменения статуса сервера
			 *
			 * @param status статус состояния
			 *
			 */
			void serverStatus(const event::status_t status) noexcept {
				// Если сервер запущен
				if(status == event::status_t::LAUNCHED){
					// Начинаем прослушивание подключений
					this->_server.listen(100);
					// Поднимаем клиента в том же потоке цикла
					this->_client.start();
				}
			}
			/**
			 * @brief Метод обработки принятого сервером сообщения
			 *
			 * @param cid  идентификатор события соединения
			 * @param data буфер данных сообщения
			 * @param size размер буфера данных сообщения
			 * @param text признак текстового сообщения
			 *
			 */
			void serverMessage(const event::id_t cid, [[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
				// Отправляем сообщение обратно соединению как эхо
				this->_server.sendMessage(cid, data, size, text);
			}
			/**
			 * @brief Метод обработки подключения клиента
			 *
			 * @param ok результат подключения
			 *
			 */
			void clientConnect(const bool ok) noexcept {
				// Если подключение установлено
				if(ok){
					// Формируем запрос переключения протокола Upgrade
					const std::string request =
						"GET /chat HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
						"Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n";
					// Отправляем запрос переключения протокола серверу
					this->_client.send(request.data(), request.size());
				}
			}
			/**
			 * @brief Метод обработки принятых клиентом данных
			 *
			 * @param buffer буфер входящих данных
			 * @param size   размер буфера входящих данных
			 *
			 */
			void clientRead(const uint8_t * buffer, const size_t size) noexcept {
				// Добавляем принятые октеты к накопителю
				this->_rx.append(reinterpret_cast <const char *> (buffer), size);
				// Если ожидается ответ переключения протокола
				if(this->_stage == 0){
					// Ищем конец шапки HTTP-ответа
					const size_t end = this->_rx.find("\r\n\r\n");
					// Если шапка ответа получена целиком
					if(end != std::string::npos){
						// Проверяем стартовую строку ответа переключения протокола
						this->_result.upgraded = (this->_rx.compare(0, 12, "HTTP/1.1 101") == 0);
						// Удаляем шапку ответа из накопителя
						this->_rx.erase(0, end + 4);
						// Переходим к ожиданию кадра эха
						this->_stage = 1;
						// Устанавливаем потоковое кадрирование транспорта
						this->_ctx.framing = proto::websocket_t::framing_t::STREAM;
						// Устанавливаем текстовый код операции кадра
						this->_ctx.frame.opcode = proto::websocket_t::opcode_t::TEXT;
						// Устанавливаем завершающий кадр
						this->_ctx.frame.fin = true;
						// Задаём полезную нагрузку сообщения
						this->_ctx.frame.payload = {'H', 'e', 'l', 'l', 'o'};
						// Буфер собранного кадра
						uint8_t * data = nullptr;
						// Размер собранного кадра
						size_t frameSize = 0;
						// Собираем маскированный кадр клиента
						if(this->_codec.buffer(&data, frameSize, this->_ctx))
							// Отправляем кадр сообщения серверу
							this->_client.send(data, frameSize);
					}
				}
				// Если ожидается кадр эха и накопитель не пуст
				if((this->_stage == 1) && !this->_rx.empty()){
					// Разбираем кадр эха кодеком клиента
					if(this->_codec.parse(this->_rx.data(), this->_rx.size(), this->_ctx) && (this->_ctx.state == proto::websocket_t::state_t::COMPLETE)){
						// Собираем текст сообщения из накопителя кодека
						const std::string message(this->_ctx.message.begin(), this->_ctx.message.end());
						// Проверяем доставленное эхо сообщения
						this->_result.echoed = (message == "Hello");
						// Сигнализируем завершение обмена
						this->finish();
					}
				}
			}
			/**
			 * @brief Метод сигнализации завершения обмена
			 *
			 */
			void finish() noexcept {
				// Останавливаем событие клиента
				this->_client.stop();
				// Будим цикл событий сервера для возврата из start
				this->_server.stop();
			}
		private:
			/**
			 * @brief Метод обработки триггера сторожевого таймаута
			 *
			 * @param eid  идентификатор события уведомителя
			 * @param size размер принятого сигнала
			 *
			 */
			void watchdog([[maybe_unused]] const event::id_t eid, [[maybe_unused]] const size_t size) noexcept {
				// Помечаем прерывание прогона сторожевым таймаутом
				this->_result.timedOut = true;
				// Останавливаем событие клиента
				this->_client.stop();
				// Будим цикл событий сервера для завершения фонового потока
				this->_server.stop();
			}
		public:
			/**
			 * @brief Метод выполнения прогона
			 *
			 * @param timeout сторожевой таймаут в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t execute(const uint32_t timeout) noexcept {
				// Выбираем свободный порт прослушивания
				this->_port = pickTestPort(24000);
				// Создаём событие сервера потокового транспорта TCP
				this->_server.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем хост сервера на локальной петле
				this->_server.setHost("127.0.0.1");
				// Устанавливаем порт прослушивания сервера
				this->_server.setPort(this->_port);
				// Регистрируем коллбэк изменения статуса сервера
				this->_server.on <void (const event::status_t)> ("status", &Harness::serverStatus, this, _1);
				// Регистрируем коллбэк принятого сервером сообщения
				this->_server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &Harness::serverMessage, this, _1, _2, _3, _4, _5);
				// Создаём событие клиента потокового транспорта TCP
				this->_client.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем опции клиента для неблокирующего обмена в одном потоке цикла
				this->_client.setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес сервера на локальной петле
				this->_client.setTarget("127.0.0.1");
				// Устанавливаем порт сервера
				this->_client.setTargetPort(this->_port);
				// Регистрируем коллбэк подключения клиента
				this->_client.on <void (const bool)> ("connect", &Harness::clientConnect, this, _1);
				// Регистрируем коллбэк принятых клиентом данных
				this->_client.on <void (const uint8_t *, const size_t)> ("read", &Harness::clientRead, this, _1, _2);
					// Создаём событие уведомителя сторожевого таймаута
					this->_watchdog = this->_notifier.create();
					// Регистрируем отклик триггера уведомителя
					this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &Harness::watchdog, this, _1, _2);
				// Обещание завершения работы фонового потока цикла событий
				std::promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				std::future <void> waiter = finished.get_future();
				// Запускаем сервер-лаунчер в фоновом потоке (start блокирует до остановки цикла)
				std::thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий сервера (блокирует поток до вызова stop)
					this->_server.start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
					// Октет сигнала сторожевого таймаута
					const uint8_t signal = 1;
					// Передаём остановку в поток цикла через уведомитель
					this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
					// Ожидаем завершения фонового потока
					waiter.wait_for(std::chrono::seconds(5));
				}
				// Дожидаемся завершения фонового потока
				if(worker.joinable())
					// Соединяем фоновый поток
					worker.join();
				// Выводим итоги прогона
				return this->_result;
			}
			/**
			 * @brief Конструктор класса "Harness"
			 *
			 */
			explicit Harness() noexcept : _notifier(), _watchdog(0), _server(), _client(), _codec(), _ctx(), _rx(), _stage(0), _port(0), _result() {}
	};
};

/**
 * @brief Класс фикстуры интеграционных тестов фасада WebSocket
 *
 */
class WebsocketFacadeTest : public testing::Test {};

/**
 * @brief Метод проверки сквозного обмена WebSocket поверх Upgrade
 *
 */
TEST_F(WebsocketFacadeTest, EchoOverUpgrade){
	// Создаём интеграционное окружение фасада WebSocket
	Harness harness;
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер ответил переключением протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиент принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Класс интеграционного окружения фасада WebSocket поверх HTTP/2 (loopback клиент ↔ сервер)
 *
 * @details Клиент говорит на HTTP/2 собственным парсером в роли RESPONSE: шлёт преамбулу,
 *          расширенный CONNECT с протоколом websocket, затем кадр WebSocket полезной нагрузкой
 *          DATA; сервер отвечает эхом в DATA того же потока
 *
 */
class H2Harness {
	private:
		// Уведомитель сторожевого таймаута
		unit::notifier_t _notifier;
		// Идентификатор события уведомителя сторожевого таймаута
		event::id_t _watchdog;
		// Серверный фасад WebSocket
		server::websocket_t _server;
		// Демонстрационный клиент
		ProbeClient _client;
		// Клиентский парсер HTTP/2 в роли RESPONSE
		std::unique_ptr <awh::proto::http::parser_http2_t> _parser;
		// Кодек кадров WebSocket клиентской стороны
		proto::websocket::client_t _codec;
		// Контекст разбора кадров эха
		proto::websocket_t::ctx_t _ctx;
		// Идентификатор клиентского потока
		uint32_t _streamId;
		// Признак отправленного запроса CONNECT
		bool _requestSent;
		// Признак отправленного кадра WebSocket
		bool _frameSent;
		// Накопитель принятых октетов эха
		std::string _rx;
		// Итоги прогона
		result_t _result;
	private:
		/**
		 * @brief Метод обработки изменения статуса сервера
		 *
		 * @param status статус состояния
		 *
		 */
		void serverStatus(const event::status_t status) noexcept {
			// Если сервер запущен
			if(status == event::status_t::LAUNCHED){
				// Начинаем прослушивание подключений
				this->_server.listen(100);
				// Поднимаем клиента в том же потоке цикла
				this->_client.start();
			}
		}
		/**
		 * @brief Метод обработки принятого сервером сообщения
		 *
		 * @param cid  идентификатор события соединения
		 * @param sid  идентификатор потока
		 * @param data буфер данных сообщения
		 * @param size размер буфера данных сообщения
		 * @param text признак текстового сообщения
		 *
		 */
		void serverMessage(const event::id_t cid, [[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
			// Отправляем сообщение обратно потоку как эхо
			this->_server.sendMessage(cid, sid, data, size, text);
		}
		/**
		 * @brief Метод отправки запроса расширенного CONNECT
		 *
		 */
		void sendRequest() noexcept {
			// Выделяем идентификатор клиентского потока
			this->_streamId = this->_parser->nextStreamId();
			// Поля заголовков запроса расширенного CONNECT
			std::vector <awh::proto::http::h2::hpack::field_t> fields;
			// Дописываем псевдо-заголовок метода CONNECT
			fields.emplace_back(":method", "CONNECT");
			// Дописываем псевдо-заголовок полномочий
			fields.emplace_back(":authority", "127.0.0.1");
			// Дописываем псевдо-заголовок протокола туннеля
			fields.emplace_back(":protocol", "websocket");
			// Дописываем псевдо-заголовок схемы
			fields.emplace_back(":scheme", "http");
			// Дописываем псевдо-заголовок пути
			fields.emplace_back(":path", "/chat");
			// Дописываем ключ рукопожатия WebSocket
			fields.emplace_back("sec-websocket-key", "dGhlIHNhbXBsZSBub25jZQ==");
			// Дописываем версию протокола WebSocket
			fields.emplace_back("sec-websocket-version", "13");
			// Отправляем HEADERS расширенного CONNECT без завершения потока
			this->_parser->sendHeaders(this->_streamId, fields, false);
			// Помечаем запрос отправленным
			this->_requestSent = true;
		}
		/**
		 * @brief Метод создания клиентского парсера HTTP/2
		 *
		 */
		void setupParser() noexcept {
			// Создаём парсер HTTP/2 в роли клиента
			this->_parser = std::make_unique <awh::proto::http::parser_http2_t> (awh::proto::http::direct_t::RESPONSE);
			// Регистрируем отправку исходящих кадров в TCP-соединение
			this->_parser->on(awh::proto::http::parser_http2_t::write_callback_t([this](const void * frame, const size_t frameSize) noexcept {
				// Отправляем кадр HTTP/2 серверу
				this->_client.send(frame, frameSize);
			}));
			// Регистрируем применение серверного SETTINGS
			this->_parser->on(awh::proto::http::parser_http2_t::settings_callback_t([this]() noexcept {
				// Если запрос ещё не отправлен
				if(!this->_requestSent)
					// Отправляем расширенный CONNECT
					this->sendRequest();
			}));
			// Регистрируем получение провайдера ответа
			this->_parser->on(awh::proto::http::parser_http2_t::provider_callback_t([this]([[maybe_unused]] const uint32_t sid, const awh::proto::http::provider_t * provider, const bool) noexcept -> bool {
				// Если провайдер ответа получен
				if((provider != nullptr) && (provider->direct == awh::proto::http::direct_t::RESPONSE)){
					// Запоминаем код состояния ответа
					this->_result.upgraded = (static_cast <const awh::proto::http::response_t *> (provider)->code == 200);
					// Если CONNECT установлен и кадр ещё не отправлен
					if(this->_result.upgraded && !this->_frameSent){
						// Помечаем кадр отправленным
						this->_frameSent = true;
						// Контекст сборки кадра клиента
						proto::websocket_t::ctx_t out;
						// Устанавливаем текстовый код операции
						out.frame.opcode = proto::websocket_t::opcode_t::TEXT;
						// Устанавливаем завершающий кадр
						out.frame.fin = true;
						// Задаём полезную нагрузку сообщения
						out.frame.payload = {'H', 'e', 'l', 'l', 'o'};
						// Буфер собранного кадра
						uint8_t * data = nullptr;
						// Размер собранного кадра
						size_t size = 0;
						// Собираем маскированный кадр клиента
						if(this->_codec.buffer(&data, size, out))
							// Отправляем кадр полезной нагрузкой DATA потока
							this->_parser->sendData(this->_streamId, data, size, false);
					}
				}
				// Продолжаем разбор
				return true;
			}));
			// Регистрируем получение DATA-кадров эха
			this->_parser->on(awh::proto::http::parser_http2_t::data_callback_t([this]([[maybe_unused]] const uint32_t sid, const void * data, const size_t size, const bool) noexcept -> bool {
				// Добавляем принятые октеты к накопителю эха
				this->_rx.append(reinterpret_cast <const char *> (data), size);
				// Если накопитель не пуст
				if(!this->_rx.empty()){
					// Разбираем кадр эха кодеком клиента
					if(this->_codec.parse(this->_rx.data(), this->_rx.size(), this->_ctx) && (this->_ctx.state == proto::websocket_t::state_t::COMPLETE)){
						// Собираем текст сообщения из накопителя кодека
						const std::string message(this->_ctx.message.begin(), this->_ctx.message.end());
						// Проверяем доставленное эхо сообщения
						this->_result.echoed = (message == "Hello");
						// Завершаем обмен
						this->finish();
					}
				}
				// Продолжаем разбор
				return true;
			}));
			// Отправляем клиентскую преамбулу и SETTINGS
			this->_parser->sendPreface();
		}
		/**
		 * @brief Метод обработки подключения клиента
		 *
		 * @param ok результат подключения
		 *
		 */
		void clientConnect(const bool ok) noexcept {
			// Если подключение установлено
			if(ok)
				// Создаём клиентский парсер HTTP/2 и шлём преамбулу
				this->setupParser();
		}
		/**
		 * @brief Метод обработки принятых клиентом данных
		 *
		 * @param buffer буфер входящих данных
		 * @param size   размер буфера входящих данных
		 *
		 */
		void clientRead(const uint8_t * buffer, const size_t size) noexcept {
			// Разбираем принятые кадры клиентским парсером HTTP/2
			this->_parser->parse(buffer, size);
		}
		/**
		 * @brief Метод завершения обмена
		 *
		 */
		void finish() noexcept {
			// Останавливаем событие клиента
			this->_client.stop();
			// Будим цикл событий сервера для возврата из start
			this->_server.stop();
		}
	private:
		/**
		 * @brief Метод обработки триггера сторожевого таймаута
		 *
		 * @param eid  идентификатор события уведомителя
		 * @param size размер принятого сигнала
		 *
		 */
		void watchdog([[maybe_unused]] const event::id_t eid, [[maybe_unused]] const size_t size) noexcept {
			// Помечаем прерывание прогона сторожевым таймаутом
			this->_result.timedOut = true;
			// Останавливаем событие клиента
			this->_client.stop();
			// Будим цикл событий сервера
			this->_server.stop();
		}
	public:
		/**
		 * @brief Метод выполнения прогона поверх HTTP/2
		 *
		 * @param timeout сторожевой таймаут в миллисекундах
		 * @return        итоги прогона
		 *
		 */
		result_t execute(const uint32_t timeout) noexcept {
			// Устанавливаем версию HTTP транспорта фасада
			this->_server.version(awh::proto::http::version_t::HTTP2);
			// Устанавливаем потоковое кадрирование разбора эха
			this->_ctx.framing = proto::websocket_t::framing_t::STREAM;
			// Выбираем свободный порт прослушивания
			const uint16_t port = pickTestPort(24200);
			// Создаём событие сервера потокового транспорта TCP
			this->_server.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
			// Устанавливаем хост сервера на локальной петле
			this->_server.setHost("127.0.0.1");
			// Устанавливаем порт прослушивания сервера
			this->_server.setPort(port);
			// Регистрируем коллбэк изменения статуса сервера
			this->_server.on <void (const event::status_t)> ("status", &H2Harness::serverStatus, this, _1);
			// Регистрируем коллбэк принятого сервером сообщения
			this->_server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &H2Harness::serverMessage, this, _1, _2, _3, _4, _5);
			// Создаём событие клиента потокового транспорта TCP
			this->_client.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
			// Устанавливаем опции клиента для неблокирующего обмена
			this->_client.setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
			// Устанавливаем адрес сервера на локальной петле
			this->_client.setTarget("127.0.0.1");
			// Устанавливаем порт сервера
			this->_client.setTargetPort(port);
			// Регистрируем коллбэк подключения клиента
			this->_client.on <void (const bool)> ("connect", &H2Harness::clientConnect, this, _1);
			// Регистрируем коллбэк принятых клиентом данных
			this->_client.on <void (const uint8_t *, const size_t)> ("read", &H2Harness::clientRead, this, _1, _2);
				// Создаём событие уведомителя сторожевого таймаута
				this->_watchdog = this->_notifier.create();
				// Регистрируем отклик триггера уведомителя
				this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &H2Harness::watchdog, this, _1, _2);
			// Обещание завершения работы фонового потока цикла событий
			std::promise <void> finished;
			// Ожидание завершения работы фонового потока цикла событий
			std::future <void> waiter = finished.get_future();
			// Запускаем сервер-лаунчер в фоновом потоке
			std::thread worker([this, &finished]() noexcept {
				// Запускаем цикл событий сервера
				this->_server.start();
				// Сигнализируем завершение работы фонового потока
				finished.set_value();
			});
			// Ожидаем завершения обмена в пределах сторожевого таймаута
			if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
				// Октет сигнала сторожевого таймаута
				const uint8_t signal = 1;
				// Передаём остановку в поток цикла через уведомитель
				this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
				// Ожидаем завершения фонового потока
				waiter.wait_for(std::chrono::seconds(5));
			}
			// Дожидаемся завершения фонового потока
			if(worker.joinable())
				// Соединяем фоновый поток
				worker.join();
			// Выводим итоги прогона
			return this->_result;
		}
		/**
		 * @brief Конструктор класса "H2Harness"
		 *
		 */
		explicit H2Harness() noexcept : _notifier(), _watchdog(0), _server(), _client(), _parser(), _codec(), _ctx(), _streamId(0), _requestSent(false), _frameSent(false), _rx(), _result() {}
};

/**
 * @brief Метод проверки сквозного обмена WebSocket поверх HTTP/2 extended CONNECT
 *
 */
TEST_F(WebsocketFacadeTest, EchoOverH2){
	// Создаём интеграционное окружение фасада WebSocket поверх HTTP/2
	H2Harness harness;
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер ответил успехом расширенного CONNECT
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиент принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Класс интеграционного окружения фасада WebSocket поверх HTTP/3 (loopback клиент ↔ сервер)
 *
 * @details Клиент говорит на HTTP/3 поверх QUIC собственным парсером в роли RESPONSE: шлёт
 *          SETTINGS, расширенный CONNECT с протоколом websocket, затем кадр WebSocket полезной
 *          нагрузкой DATA; сервер отвечает эхом в DATA того же потока
 *
 */
class H3WsHarness {
	private:
		// Уведомитель сторожевого таймаута
		unit::notifier_t _notifier;
		// Идентификатор события уведомителя сторожевого таймаута
		event::id_t _watchdog;
		// Серверный фасад WebSocket
		std::unique_ptr <server::websocket_t> _server;
		// Клиентский фасад QUIC
		std::unique_ptr <client_t> _client;
		// Клиентский парсер HTTP/3 в роли RESPONSE
		std::unique_ptr <awh::proto::http::parser_http3_t> _parser;
		// Кодек кадров WebSocket клиентской стороны
		proto::websocket::client_t _codec;
		// Контекст разбора кадров эха
		proto::websocket_t::ctx_t _ctx;
		// Идентификатор клиентского потока QUIC
		uint64_t _stream;
		// Признак отправленного кадра WebSocket
		bool _frameSent;
		// Признак режима принудительной досылки: сервер отдаёт большое сообщение
		bool _push;
		// Большое сообщение, ожидаемое клиентом в режиме принудительной досылки
		std::string _expect;
		// Накопитель принятых октетов эха
		std::string _rx;
		// Итоги прогона
		result_t _result;
		// Тестовое окружение транспортной безопасности
		QuicSecurity * _security;
		// Порт прослушивания сервера
		uint16_t _port;
	private:
		/**
		 * @brief Метод формирования транспортных параметров QUIC
		 *
		 * @return транспортные параметры соединения
		 *
		 */
		awh::proto::quic::params::params_t makeParams() const noexcept {
			// Локальные транспортные параметры соединения
			awh::proto::quic::params::params_t params;
			// Устанавливаем таймаут простоя соединения
			params.maxIdleTimeout = 30000;
			// Устанавливаем лимит данных соединения
			params.initialMaxData = (this->_push ? 16777216 : 1048576);
			// Устанавливаем лимит данных локальных двунаправленных потоков
			params.initialMaxStreamDataBidiLocal = (this->_push ? 4096 : 262144);
			// Устанавливаем лимит данных удалённых двунаправленных потоков
			params.initialMaxStreamDataBidiRemote = (this->_push ? 4096 : 262144);
			// Устанавливаем лимит данных однонаправленных потоков
			params.initialMaxStreamDataUni = (this->_push ? 4096 : 262144);
			// Устанавливаем лимит числа двунаправленных потоков
			params.initialMaxStreamsBidi = 100;
			// Устанавливаем лимит числа однонаправленных потоков
			params.initialMaxStreamsUni = 100;
			// Устанавливаем предельный размер датаграммы приложения
			params.maxDatagramFrameSize = 1200;
			// Выводим сформированные параметры
			return params;
		}
		/**
		 * @brief Метод обработки изменения статуса клиента
		 *
		 * @param status статус состояния
		 *
		 */
		void clientStatus(const event::status_t status) noexcept {
			// Если клиент поднят — подключаемся к серверу
			if(status == event::status_t::LAUNCHED)
				// Подключаем клиента к серверу
				this->_client->connect();
		}
		/**
		 * @brief Метод обработки изменения статуса сервера
		 *
		 * @param status статус состояния
		 *
		 */
		void serverStatus(const event::status_t status) noexcept {
			// Если сервер запущен
			if(status == event::status_t::LAUNCHED){
				// Начинаем прослушивание подключений
				this->_server->listen(100);
				// Поднимаем клиента в том же потоке цикла
				this->_client->start();
			}
		}
		/**
		 * @brief Метод обработки принятого сервером сообщения
		 *
		 * @param cid  идентификатор события соединения
		 * @param sid  идентификатор потока QUIC
		 * @param data буфер данных сообщения
		 * @param size размер буфера данных сообщения
		 * @param text признак текстового сообщения
		 *
		 */
		void serverMessage(const event::id_t cid, [[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
			// В режиме принудительной досылки сервер отдаёт большое сообщение
			if(this->_push){
				// Занижаем метки буфера отправки: транспорт примет кадр частично
				this->_server->sendWaterMarks(cid, 8192, 4096);
				// Отправляем большое сообщение потоку поверх малого окна QUIC
				this->_server->sendMessage(cid, sid, this->_expect.data(), this->_expect.size(), true);
				// Завершаем обработку
				return;
			}
			// Отправляем сообщение обратно потоку как эхо
			this->_server->sendMessage(cid, sid, data, size, text);
		}
		/**
		 * @brief Метод обработки подключения клиента
		 *
		 * @param ok результат подключения
		 *
		 */
		void clientConnect(const bool ok) noexcept {
			// Если подключение не выполнено
			if(!ok){
				// Завершаем обмен
				this->finish();
				// Выходим из метода
				return;
			}
			// Отправляем клиентские SETTINGS
			this->_parser->sendSettings();
			// Открываем двунаправленный поток запроса
			this->_stream = this->_client->open(false);
			// Если поток открыть не удалось
			if(this->_stream == awh::proto::quic::connection_t::INVALID_STREAM){
				// Завершаем обмен
				this->finish();
				// Выходим из метода
				return;
			}
			// Поля заголовков расширенного CONNECT
			std::vector <awh::proto::http::h3::qpack::field_t> fields;
			// Дописываем псевдо-заголовок метода CONNECT
			fields.emplace_back(":method", "CONNECT");
			// Дописываем псевдо-заголовок полномочий
			fields.emplace_back(":authority", "127.0.0.1");
			// Дописываем псевдо-заголовок протокола туннеля
			fields.emplace_back(":protocol", "websocket");
			// Дописываем псевдо-заголовок схемы
			fields.emplace_back(":scheme", "http");
			// Дописываем псевдо-заголовок пути
			fields.emplace_back(":path", "/chat");
			// Дописываем ключ рукопожатия WebSocket
			fields.emplace_back("sec-websocket-key", "dGhlIHNhbXBsZSBub25jZQ==");
			// Дописываем версию протокола WebSocket
			fields.emplace_back("sec-websocket-version", "13");
			// Отправляем HEADERS расширенного CONNECT без завершения потока
			this->_parser->sendHeaders(this->_stream, fields, false);
		}
		/**
		 * @brief Метод обработки данных потока QUIC клиента
		 *
		 * @param sid  идентификатор потока QUIC
		 * @param data данные потока
		 * @param fin  признак завершения потока
		 *
		 */
		void clientStream(const uint64_t sid, const std::string & data, const bool fin) noexcept {
			// Передаём данные потока клиентскому парсеру HTTP/3
			this->_parser->parse(sid, reinterpret_cast <const uint8_t *> (data.data()), data.size(), fin);
		}
		/**
		 * @brief Метод создания клиентского парсера HTTP/3
		 *
		 */
		void setupParser() noexcept {
			// Создаём парсер HTTP/3 в роли клиента
			this->_parser = std::make_unique <awh::proto::http::parser_http3_t> (awh::proto::http::direct_t::RESPONSE);
			// Регистрируем открытие служебного потока QUIC
			this->_parser->on(awh::proto::http::parser_http3_t::open_callback_t([this]() noexcept -> int64_t {
				// Открываем однонаправленный поток приложения
				const uint64_t sid = this->_client->open(true);
				// Возвращаем идентификатор потока либо отказ
				return ((sid == awh::proto::quic::connection_t::INVALID_STREAM) ? -1 : static_cast <int64_t> (sid));
			}));
			// Регистрируем запись исходящих кадров клиента в поток QUIC
			this->_parser->on(awh::proto::http::parser_http3_t::write_callback_t([this](const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
				// Отправляем кадр в поток QUIC
				this->_client->send(sid, buffer, size, fin);
			}));
			// Регистрируем провайдер ответа
			this->_parser->on(awh::proto::http::parser_http3_t::provider_callback_t([this](const uint64_t, const awh::proto::http::provider_t * provider, const bool) noexcept -> bool {
				// Если провайдер ответа получен
				if((provider != nullptr) && (provider->direct == awh::proto::http::direct_t::RESPONSE)){
					// Запоминаем код состояния ответа
					this->_result.upgraded = (static_cast <const awh::proto::http::response_t *> (provider)->code == 200);
					// Если CONNECT установлен и кадр ещё не отправлен
					if(this->_result.upgraded && !this->_frameSent){
						// Помечаем кадр отправленным
						this->_frameSent = true;
						// Контекст сборки кадра клиента
						proto::websocket_t::ctx_t out;
						// Устанавливаем текстовый код операции
						out.frame.opcode = proto::websocket_t::opcode_t::TEXT;
						// Устанавливаем завершающий кадр
						out.frame.fin = true;
						// Задаём полезную нагрузку сообщения
						out.frame.payload = {'H', 'e', 'l', 'l', 'o'};
						// Буфер собранного кадра
						uint8_t * data = nullptr;
						// Размер собранного кадра
						size_t size = 0;
						// Собираем маскированный кадр клиента
						if(this->_codec.buffer(&data, size, out))
							// Отправляем кадр полезной нагрузкой DATA потока
							this->_parser->sendData(this->_stream, data, size, false);
					}
				}
				// Продолжаем разбор
				return true;
			}));
			// Регистрируем приём DATA-кадров эха
			this->_parser->on(awh::proto::http::parser_http3_t::data_callback_t([this]([[maybe_unused]] const uint64_t sid, const void * data, const size_t size, const bool) noexcept -> bool {
				// Добавляем принятые октеты к накопителю для разбора полётов
				this->_rx.append(reinterpret_cast <const char *> (data), size);
				// Указатель на разбираемые октеты принятой порции
				const uint8_t * cursor = static_cast <const uint8_t *> (data);
				// Размер разбираемых октетов принятой порции
				size_t left = size;
				/**
				 * Разбираем кадры WebSocket только из принятой порции DATA
				 */
				while(left > 0){
					// Сбрасываем размер поглощённых октетов
					this->_ctx.consumed = 0;
					// Разбираем очередной кадр кодеком клиента
					if(!this->_codec.parse(cursor, left, this->_ctx))
						// Прерываем разбор за некорректным кадром
						break;
					// Если кадр неполный
					if(this->_ctx.state == proto::websocket_t::state_t::INCOMPLETE)
						// Прерываем разбор до получения остальных октетов
						break;
					// Размер поглощённых кадром октетов
					const size_t used = this->_ctx.consumed;
					// Если кадр не поглотил октетов
					if(used == 0)
						// Прерываем разбор во избежание вечного цикла
						break;
					// Смещаем указатель за разобранный кадр
					cursor += used;
					// Уменьшаем остаток на размер кадра
					left -= used;
					// Если сообщение собрано целиком
					if(this->_ctx.state == proto::websocket_t::state_t::COMPLETE){
						// Собираем текст сообщения из накопителя кодека
						const std::string message(this->_ctx.message.begin(), this->_ctx.message.end());
						// Проверяем доставленное сообщение
						this->_result.echoed = (message == (this->_push ? this->_expect : std::string("Hello")));
						// Завершаем обмен
						this->finish();
						// Прерываем разбор за завершением обмена
						break;
					}
				}
				// Продолжаем разбор
				return true;
			}));
		}
		/**
		 * @brief Метод завершения обмена
		 *
		 */
		void finish() noexcept {
			// Останавливаем событие клиента
			this->_client->stop();
			// Будим цикл событий сервера для возврата из start
			this->_server->stop();
		}
	private:
		/**
		 * @brief Метод обработки триггера сторожевого таймаута
		 *
		 * @param eid  идентификатор события уведомителя
		 * @param size размер принятого сигнала
		 *
		 */
		void watchdog([[maybe_unused]] const event::id_t eid, [[maybe_unused]] const size_t size) noexcept {
			// Помечаем прерывание прогона сторожевым таймаутом
			this->_result.timedOut = true;
			// Останавливаем событие клиента
			this->_client->stop();
			// Будим цикл событий сервера
			this->_server->stop();
		}
	public:
		/**
		 * @brief Метод выполнения прогона поверх HTTP/3
		 *
		 * @param timeout сторожевой таймаут в миллисекундах
		 * @return        итоги прогона
		 *
		 */
		result_t execute(const uint32_t timeout) noexcept {
			// Транспортные параметры QUIC
			const awh::proto::quic::params::params_t params = this->makeParams();
			// Устанавливаем потоковое кадрирование разбора эха
			this->_ctx.framing = proto::websocket_t::framing_t::STREAM;
			// Создаём серверный фасад WebSocket на серверном контексте безопасности
			this->_server = std::make_unique <server::websocket_t> (this->_security->context(awh::proto::quic::endpoint_t::SERVER));
			// Устанавливаем версию HTTP транспорта фасада
			this->_server->version(awh::proto::http::version_t::HTTP3);
			// Создаём событие сервера транспорта QUIC
			this->_server->init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::QUIC);
			// Устанавливаем транспортные параметры соединений
			this->_server->params(params);
			// Устанавливаем хост сервера на локальной петле
			this->_server->setHost("127.0.0.1");
			// Устанавливаем порт прослушивания сервера
			this->_server->setPort(this->_port);
			// Регистрируем коллбэк изменения статуса сервера
			this->_server->on <void (const event::status_t)> ("status", &H3WsHarness::serverStatus, this, _1);
			// Регистрируем коллбэк принятого сервером сообщения
			this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &H3WsHarness::serverMessage, this, _1, _2, _3, _4, _5);
			// Создаём клиента на клиентском контексте безопасности
			this->_client = std::make_unique <client_t> (awh::tls::coder::io::transport(this->_security->context(awh::proto::quic::endpoint_t::CLIENT)));
			// Создаём событие клиента транспорта QUIC
			this->_client->init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::QUIC);
			// Устанавливаем транспортные параметры соединения клиента
			this->_client->params(params);
			// Устанавливаем адрес сервера на локальной петле
			this->_client->setTarget("127.0.0.1");
			// Устанавливаем порт сервера
			this->_client->setTargetPort(this->_port);
			// Регистрируем коллбэк изменения статуса клиента
			// Регистрируем коллбэк изменения статуса клиента
			this->_client->on <void (const event::status_t)> ("status", &H3WsHarness::clientStatus, this, _1);
			// Регистрируем коллбэк подключения клиента
			this->_client->on <void (const bool)> ("connect", &H3WsHarness::clientConnect, this, _1);
			// Регистрируем коллбэк данных потока QUIC клиента
			this->_client->on <void (const uint64_t, const std::string &, const bool)> ("stream", &H3WsHarness::clientStream, this, _1, _2, _3);
			// Создаём клиентский парсер HTTP/3
			this->setupParser();
				// Создаём событие уведомителя сторожевого таймаута
				this->_watchdog = this->_notifier.create();
				// Регистрируем отклик триггера уведомителя
				this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &H3WsHarness::watchdog, this, _1, _2);
			// Обещание завершения работы фонового потока цикла событий
			std::promise <void> finished;
			// Ожидание завершения работы фонового потока цикла событий
			std::future <void> waiter = finished.get_future();
			// Запускаем сервер-лаунчер в фоновом потоке
			std::thread worker([this, &finished]() noexcept {
				// Запускаем цикл событий сервера
				this->_server->start();
				// Сигнализируем завершение работы фонового потока
				finished.set_value();
			});
			// Ожидаем завершения обмена в пределах сторожевого таймаута
			if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
				// Октет сигнала сторожевого таймаута
				const uint8_t signal = 1;
				// Передаём остановку в поток цикла через уведомитель
				this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
				// Ожидаем завершения фонового потока
				waiter.wait_for(std::chrono::seconds(5));
			}
			// Дожидаемся завершения фонового потока
			if(worker.joinable())
				// Соединяем фоновый поток
				worker.join();
			// Выводим итоги прогона
			return this->_result;
		}
		/**
		 * @brief Конструктор класса "H3WsHarness"
		 *
		 * @param security тестовое окружение транспортной безопасности
		 * @param port     порт прослушивания сервера
		 *
		 */
		explicit H3WsHarness(QuicSecurity * security, const uint16_t port, const bool push = false) noexcept : _notifier(), _watchdog(0), _server(), _client(), _parser(), _codec(), _ctx(), _stream(0), _frameSent(false), _push(push), _expect(push ? std::string(1048576, 'A') : std::string()), _rx(), _result(), _security(security), _port(port) {}
};

/**
 * @brief Класс фикстуры интеграционных тестов фасада WebSocket поверх HTTP/3
 *
 */
class WebsocketH3Fixture : public QuicFixture {
	protected:
		/**
		 * @brief Метод выбора свободного порта прослушивания
		 *
		 * @return свободный порт прослушивания
		 *
		 */
		uint16_t pickPort() const noexcept {
			// Выбираем свободный порт из диапазона HTTP/3
			return pickTestPort(24300);
		}
};

/**
 * @brief Метод проверки сквозного обмена WebSocket поверх HTTP/3 extended CONNECT
 *
 */
TEST_F(WebsocketH3Fixture, EchoOverH3){
	// Создаём интеграционное окружение фасада WebSocket поверх HTTP/3
	H3WsHarness harness(this->_security.get(), this->pickPort());
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер ответил успехом расширенного CONNECT
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиент принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки досылки большого сообщения WebSocket поверх HTTP/3 при малом окне QUIC
 *
 */
TEST_F(WebsocketH3Fixture, PushOverH3Backpressure){
	// Создаём окружение с малым окном потока: сообщение сервера больше окна
	H3WsHarness harness(this->_security.get(), this->pickPort(), true);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(15000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер ответил успехом расширенного CONNECT
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиент принял большое сообщение целиком и без искажений
	ASSERT_TRUE(result.echoed);
}


/**
 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
/**
 * @brief Внутренние средства интеграционного окружения фасада WebSocket поверх SCTP
 *
 */
namespace {
	/**
	 * @brief Класс интеграционного окружения фасада WebSocket поверх SCTP (loopback клиент ↔ сервер)
	 *
	 * @details Поверх SCTP рукопожатие HTTP не выполняется: клиент шлёт маскированный кадр
	 *          сразу после подключения, сервер принимает кадры напрямую и отвечает эхом
	 *
	 */
	class SctpHarness {
		private:
			// Уведомитель сторожевого таймаута
			unit::notifier_t _notifier;
			// Идентификатор события уведомителя сторожевого таймаута
			event::id_t _watchdog;
			// Серверный фасад WebSocket
			server::websocket_t _server;
			// Демонстрационный клиент
			ProbeClient _client;
			// Кодек кадров WebSocket клиентской стороны
			proto::websocket::client_t _codec;
			// Контекст разбора кадров клиента
			proto::websocket_t::ctx_t _ctx;
			// Накопитель принятых клиентом октетов
			std::string _rx;
			// Признак принятого эха сообщения
			bool _echoed;
			// Признак прерывания прогона сторожевым таймаутом
			bool _timedOut;
		private:
			/**
			 * @brief Метод обработки изменения статуса сервера
			 *
			 * @param status статус состояния
			 *
			 */
			void serverStatus(const event::status_t status) noexcept {
				// Если сервер запущен
				if(status == event::status_t::LAUNCHED){
					// Начинаем прослушивание подключений
					this->_server.listen(100);
					// Поднимаем клиента в том же потоке цикла
					this->_client.start();
				}
			}
			/**
			 * @brief Метод обработки принятого сервером сообщения
			 *
			 * @param cid  идентификатор события соединения
			 * @param data буфер данных сообщения
			 * @param size размер буфера данных сообщения
			 * @param text признак текстового сообщения
			 *
			 */
			void serverMessage(const event::id_t cid, [[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
				// Отправляем сообщение обратно соединению как эхо
				this->_server.sendMessage(cid, data, size, text);
			}
			/**
			 * @brief Метод обработки подключения клиента
			 *
			 * @param ok результат подключения
			 *
			 */
			void clientConnect(const bool ok) noexcept {
				// Если подключение установлено
				if(ok){
					// Устанавливаем текстовый код операции кадра
					this->_ctx.frame.opcode = proto::websocket_t::opcode_t::TEXT;
					// Устанавливаем завершающий кадр
					this->_ctx.frame.fin = true;
					// Задаём полезную нагрузку сообщения
					this->_ctx.frame.payload = {'H', 'e', 'l', 'l', 'o'};
					// Буфер собранного кадра
					uint8_t * data = nullptr;
					// Размер собранного кадра
					size_t size = 0;
					// Собираем маскированный кадр клиента
					if(this->_codec.buffer(&data, size, this->_ctx)){
						// Отправляем кадр сообщения серверу напрямую без рукопожатия
						this->_client.send(data, size);
					}
				}
			}
			/**
			 * @brief Метод обработки принятых клиентом данных
			 *
			 * @param buffer буфер входящих данных
			 * @param size   размер буфера входящих данных
			 *
			 */
			void clientRead(const uint8_t * buffer, const size_t size) noexcept {
				// Добавляем принятые октеты к накопителю
				this->_rx.append(reinterpret_cast <const char *> (buffer), size);
				// Если накопитель не пуст
				if(!this->_rx.empty()){
					// Разбираем кадр эха кодеком клиента
					if(this->_codec.parse(this->_rx.data(), this->_rx.size(), this->_ctx) && (this->_ctx.state == proto::websocket_t::state_t::COMPLETE)){
						// Собираем текст сообщения из накопителя кодека
						const std::string message(this->_ctx.message.begin(), this->_ctx.message.end());
						// Проверяем доставленное эхо сообщения
						this->_echoed = (message == "Hello");
						// Останавливаем событие клиента
						this->_client.stop();
						// Будим цикл событий сервера для возврата из start
						this->_server.stop();
					}
				}
			}
		private:
			/**
			 * @brief Метод обработки триггера сторожевого таймаута
			 *
			 * @param eid  идентификатор события уведомителя
			 * @param size размер принятого сигнала
			 *
			 */
			void watchdog([[maybe_unused]] const event::id_t eid, [[maybe_unused]] const size_t size) noexcept {
				// Помечаем прерывание прогона сторожевым таймаутом
				this->_timedOut = true;
				// Останавливаем событие клиента
				this->_client.stop();
				// Будим цикл событий сервера
				this->_server.stop();
			}
		public:
			/**
			 * @brief Метод выполнения прогона поверх SCTP
			 *
			 * @param type    тип сокета транспорта (STREAM либо SEQPACKET)
			 * @param timeout сторожевой таймаут в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t execute(const event::type_t type, const uint32_t timeout) noexcept {
				// Итоги прогона
				result_t result;
				// Выбираем свободный порт прослушивания
				const uint16_t port = pickTestPort(24100);
				// Устанавливаем кадрирование по типу сокета транспорта
				this->_ctx.framing = (type == event::type_t::SEQPACKET) ? proto::websocket_t::framing_t::MESSAGE : proto::websocket_t::framing_t::STREAM;
				// Создаём событие сервера транспорта SCTP
				this->_server.init(event::family_t::IPV4, type, event::protocol_t::SCTP);
				// Устанавливаем хост сервера на локальной петле
				this->_server.setHost("127.0.0.1");
				// Устанавливаем порт прослушивания сервера
				this->_server.setPort(port);
				// Регистрируем коллбэк изменения статуса сервера
				this->_server.on <void (const event::status_t)> ("status", &SctpHarness::serverStatus, this, _1);
				// Регистрируем коллбэк принятого сервером сообщения
				this->_server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &SctpHarness::serverMessage, this, _1, _2, _3, _4, _5);
				// Создаём событие клиента транспорта SCTP
				this->_client.init(event::family_t::IPV4, type, event::protocol_t::SCTP);
				// Устанавливаем опции клиента для неблокирующего обмена
				this->_client.setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK);
				// Устанавливаем адрес сервера на локальной петле
				this->_client.setTarget("127.0.0.1");
				// Устанавливаем порт сервера
				this->_client.setTargetPort(port);
				// Регистрируем коллбэк подключения клиента
				this->_client.on <void (const bool)> ("connect", &SctpHarness::clientConnect, this, _1);
				// Регистрируем коллбэк принятых клиентом данных
				this->_client.on <void (const uint8_t *, const size_t)> ("read", &SctpHarness::clientRead, this, _1, _2);
					// Создаём событие уведомителя сторожевого таймаута
					this->_watchdog = this->_notifier.create();
					// Регистрируем отклик триггера уведомителя
					this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &SctpHarness::watchdog, this, _1, _2);
				// Обещание завершения работы фонового потока цикла событий
				std::promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				std::future <void> waiter = finished.get_future();
				// Запускаем сервер-лаунчер в фоновом потоке
				std::thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий сервера
					this->_server.start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
					// Октет сигнала сторожевого таймаута
					const uint8_t signal = 1;
					// Передаём остановку в поток цикла через уведомитель
					this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
					// Ожидаем завершения фонового потока
					waiter.wait_for(std::chrono::seconds(5));
				}
				// Дожидаемся завершения фонового потока
				if(worker.joinable())
					// Соединяем фоновый поток
					worker.join();
				// Признак переключения протокола для SCTP не применяется
				result.upgraded = true;
				// Передаём признак прерывания сторожевым таймаутом
				result.timedOut = this->_timedOut;
				// Передаём признак принятого эха
				result.echoed = this->_echoed;
				// Выводим итоги прогона
				return result;
			}
			/**
			 * @brief Конструктор класса "SctpHarness"
			 *
			 */
			explicit SctpHarness() noexcept : _notifier(), _watchdog(0), _server(), _client(), _codec(), _ctx(), _rx(), _echoed(false), _timedOut(false) {}
	};
};

/**
 * @brief Метод проверки сквозного обмена WebSocket поверх SCTP STREAM
 *
 */
TEST_F(WebsocketFacadeTest, EchoOverSctpStream){
	// Создаём интеграционное окружение фасада WebSocket поверх SCTP STREAM
	SctpHarness harness;
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(event::type_t::STREAM, 8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиент принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки сквозного обмена WebSocket поверх SCTP SEQPACKET
 *
 */
TEST_F(WebsocketFacadeTest, EchoOverSctpSeqpacket){
	// Создаём интеграционное окружение фасада WebSocket поверх SCTP SEQPACKET
	SctpHarness harness;
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(event::type_t::SEQPACKET, 8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиент принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}
#endif

/**
 * @brief Внутренние средства интеграционного окружения клиентского фасада WebSocket
 *
 */
namespace {
	/**
	 * @brief Класс интеграционного окружения клиентского фасада WebSocket (клиент ↔ сервер)
	 *
	 * @details Оба конца обмена — фасады модуля: клиентский сам выполняет рукопожатие,
	 *          серверный отвечает эхом. Потребитель видит только события open/message.
	 *
	 */
	class ClientFacadeHarness {
		private:
			// Уведомитель сторожевого таймаута
			unit::notifier_t _notifier;
			// Идентификатор события уведомителя сторожевого таймаута
			event::id_t _watchdog;
			// Серверный фасад WebSocket
			std::unique_ptr <server::websocket_t> _server;
			// Клиентский фасад WebSocket
			std::unique_ptr <client::websocket_t> _client;
			// Тестовое окружение транспортной безопасности QUIC
			QuicSecurity * _security;
			// Порт прослушивания сервера
			uint16_t _port;
			// Итоги прогона
			result_t _result;
			// Тип сокета транспорта прогона
			event::type_t _type;
			// Протокол транспорта прогона
			event::protocol_t _protocol;
			// Версия HTTP транспорта прогона
			proto::http::version_t _version;
			// Схема HTTP-авторизации прогона
			proto::http::auth_t::type_t _scheme;
			// Алгоритм хэширования HTTP-авторизации прогона
			proto::http::auth_t::hash_t _hash;
			// Признак мультипротокольного режима серверного фасада прогона
			bool _multi;
			// Признак включения permessage-deflate прогона
			bool _permessage;
			// Источник запроса клиентского фасада прогона
			std::string _origin;
			// Список разрешённых источников запроса серверного фасада прогона
			std::vector <std::string> _origins;
			// Количество повторов запроса после вызова авторизации прогона
			uint8_t _attempts;
			// Признак ручной проверки доступности сервера клиентом прогона
			bool _clientPing;
			// Признак ручной проверки доступности клиента сервером прогона
			bool _serverPing;
			// Интервал автоматических пингов клиента в секундах
			uint16_t _pingInterval;
			// Время ожидания ответа на автоматический пинг клиента в секундах
			uint16_t _waitPong;
			// Полезная нагрузка ручного пинга клиента
			std::vector <uint8_t> _clientPayload;
			// Полезная нагрузка ручного пинга сервера
			std::vector <uint8_t> _serverPayload;
			// Дополнительные заголовки запроса клиентского фасада прогона
			proto::http::headers_t _clientHeaders;
			// Дополнительные заголовки ответа серверного фасада прогона
			proto::http::headers_t _serverHeaders;
		private:
			/**
			 * @brief Метод формирования транспортных параметров QUIC
			 *
			 * @return транспортные параметры соединения
			 *
			 */
			awh::proto::quic::params::params_t makeParams() const noexcept {
				// Локальные транспортные параметры соединения
				awh::proto::quic::params::params_t params;
				// Устанавливаем таймаут простоя соединения
				params.maxIdleTimeout = 30000;
				// Устанавливаем лимит данных соединения
				params.initialMaxData = 1048576;
				// Устанавливаем лимит данных локальных двунаправленных потоков
				params.initialMaxStreamDataBidiLocal = 262144;
				// Устанавливаем лимит данных удалённых двунаправленных потоков
				params.initialMaxStreamDataBidiRemote = 262144;
				// Устанавливаем лимит данных однонаправленных потоков
				params.initialMaxStreamDataUni = 262144;
				// Устанавливаем лимит числа двунаправленных потоков
				params.initialMaxStreamsBidi = 100;
				// Устанавливаем лимит числа однонаправленных потоков
				params.initialMaxStreamsUni = 100;
				// Устанавливаем предельный размер датаграммы приложения
				params.maxDatagramFrameSize = 1200;
				// Выводим сформированные параметры
				return params;
			}
			/**
			 * @brief Метод обработки изменения статуса сервера
			 *
			 * @param status статус состояния
			 *
			 */
			void serverStatus(const event::status_t status) noexcept {
				// Если сервер запущен
				if(status == event::status_t::LAUNCHED){
					// Начинаем прослушивание подключений
					this->_server->listen(100);
					// Поднимаем клиента в том же потоке цикла
					this->_client->start();
				}
			}
			/**
			 * @brief Метод обработки принятого сервером сообщения
			 *
			 * @param cid  идентификатор события соединения
			 * @param sid  идентификатор потока
			 * @param data буфер данных сообщения
			 * @param size размер буфера данных сообщения
			 * @param text признак текстового сообщения
			 *
			 */
			void serverMessage(const event::id_t cid, [[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
				// Если запрошен ручной пинг клиента - отправляем кадр PING до эха
				if(this->_serverPing)
					// Отправляем кадр PING всем сессиям соединения
					this->_server->ping(cid, this->_serverPayload.data(), this->_serverPayload.size());
				// Если транспорт HTTP/2 — эхо отправляется потоку
				if((this->_version == proto::http::version_t::HTTP2) || (this->_version == proto::http::version_t::HTTP3))
					// Отправляем сообщение обратно потоку как эхо
					this->_server->sendMessage(cid, sid, data, size, text);
				// Иначе эхо отправляется соединению
				else
					// Отправляем сообщение обратно соединению как эхо
					this->_server->sendMessage(cid, data, size, text);
			}
			/**
			 * @brief Метод обработки заголовков рукопожатия серверным фасадом
			 *
			 * @param request  заголовки полученного запроса переключения протокола
			 * @param response заголовки ответа переключения протокола
			 *
			 */
			void serverHeaders([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const uint64_t sid, [[maybe_unused]] const uint16_t code, const proto::http::headers_t & request, const proto::http::headers_t & response) noexcept {
				// Запоминаем получение сервером допустимого заголовка запроса клиента
				this->_result.requestCustom = (request.has("X-Client-Custom") && (request.at("X-Client-Custom") == "client-value"));
				// Запоминаем фильтрацию недопустимых и служебных заголовков запроса
				this->_result.requestFiltered = (!request.has("X-Bad Name") && !request.has("X-Bad-Value") && !request.has("Sec-WebSocket-Protocol"));
				// Запоминаем получение допустимого заголовка ответа сервера
				this->_result.responseCustom = (response.has("X-Server-Custom") && (response.at("X-Server-Custom") == "server-value"));
				// Запоминаем фильтрацию недопустимых и служебных заголовков ответа
				this->_result.responseFiltered = (!response.has("X-Bad Name") && !response.has("X-Bad-Value") && !response.has("Sec-WebSocket-Protocol"));
			}
			/**
			 * @brief Метод обработки отказа рукопожатия клиентским фасадом
			 *
			 * @param code код статуса ответа сервера
			 *
			 */
			void clientError([[maybe_unused]] const uint16_t code) noexcept {
				// Останавливаем событие клиента
				this->_client->stop();
				// Останавливаем цикл событий сервера
				this->_server->stop();
			}
			/**
			 * @brief Метод обработки открытия сессии клиентским фасадом
			 *
			 * @param sid идентификатор потока
			 *
			 */
			void clientOpen(const uint64_t sid) noexcept {
				// Помечаем переключение протокола выполненным
				this->_result.upgraded = true;
				// Если запрошен ручной пинг сервера - отправляем кадр PING до сообщения
				if(this->_clientPing)
					// Отправляем кадр PING активной сессии соединения
					this->_client->ping(this->_clientPayload.data(), this->_clientPayload.size());
				// Если транспорт HTTP/2 — сообщение отправляется потоку
				if((this->_version == proto::http::version_t::HTTP2) || (this->_version == proto::http::version_t::HTTP3))
					// Отправляем сообщение серверу потоком
					this->_client->sendMessage(sid, "Hello", 5, true);
				// Иначе сообщение отправляется соединению
				else
					// Отправляем сообщение серверу через клиентский фасад
					this->_client->sendMessage("Hello", 5, true);
			}
			/**
			 * @brief Метод обработки принятого клиентским фасадом сообщения
			 *
			 * @param sid  идентификатор потока
			 * @param data буфер данных сообщения
			 * @param size размер буфера данных сообщения
			 * @param text признак текстового сообщения
			 *
			 */
			void clientMessage([[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size, [[maybe_unused]] const bool text) noexcept {
				// Собираем текст принятого сообщения
				const std::string message(reinterpret_cast <const char *> (data), size);
				// Проверяем доставленное эхо сообщения
				this->_result.echoed = (message == "Hello");
				// Проверяем полноту выполнения прогона
				this->check();
			}
			/**
			 * @brief Метод проверки совпадения полезной нагрузки кадра
			 *
			 * @param data    буфер полезной нагрузки кадра
			 * @param size    размер полезной нагрузки кадра
			 * @param payload ожидаемая полезная нагрузка кадра
			 * @return        признак совпадения полезной нагрузки
			 *
			 */
			static bool matches(const uint8_t * data, const size_t size, const std::vector <uint8_t> & payload) noexcept {
				// Сверяем размер и содержимое полезной нагрузки кадра
				return ((size == payload.size()) && ((size == 0) || (::memcmp(data, payload.data(), size) == 0)));
			}
			/**
			 * @brief Метод обработки принятого сервером пинга клиента
			 *
			 * @param cid  идентификатор события соединения
			 * @param sid  идентификатор потока
			 * @param data буфер полезной нагрузки пинга
			 * @param size размер полезной нагрузки пинга
			 *
			 */
			void serverPing([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size) noexcept {
				// Проверяем совпадение полезной нагрузки пинга клиента
				this->_result.pinged = matches(data, size, this->_clientPayload);
				// Проверяем полноту выполнения прогона
				this->check();
			}
			/**
			 * @brief Метод обработки принятого сервером ответа на пинг
			 *
			 * @param cid  идентификатор события соединения
			 * @param sid  идентификатор потока
			 * @param data буфер полезной нагрузки ответа
			 * @param size размер полезной нагрузки ответа
			 *
			 */
			void serverPong([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size) noexcept {
				// Проверяем совпадение полезной нагрузки ответа на пинг сервера
				this->_result.serverPonged = matches(data, size, this->_serverPayload);
				// Проверяем полноту выполнения прогона
				this->check();
			}
			/**
			 * @brief Метод обработки принятого клиентом пинга сервера
			 *
			 * @param sid  идентификатор потока
			 * @param data буфер полезной нагрузки пинга
			 * @param size размер полезной нагрузки пинга
			 *
			 */
			void clientPing([[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size) noexcept {
				// Проверяем совпадение полезной нагрузки пинга сервера
				this->_result.clientPinged = matches(data, size, this->_serverPayload);
				// Проверяем полноту выполнения прогона
				this->check();
			}
			/**
			 * @brief Метод обработки принятого клиентом ответа на пинг
			 *
			 * @param sid  идентификатор потока
			 * @param data буфер полезной нагрузки ответа
			 * @param size размер полезной нагрузки ответа
			 *
			 */
			void clientPong([[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size) noexcept {
				// Если проверка запущена ручным пингом - сверяем полезную нагрузку ответа
				if(this->_clientPing)
					// Проверяем совпадение полезной нагрузки ответа на ручной пинг
					this->_result.ponged = matches(data, size, this->_clientPayload);
				// Если проверка запущена таймером пингов - ответ несёт токен проверки
				else if(this->_pingInterval > 0)
					// Отмечаем получение ответа на автоматический пинг
					this->_result.ponged = (data != nullptr) && (size == sizeof(uint64_t));
				// Проверяем полноту выполнения прогона
				this->check();
			}
			/**
			 * @brief Метод проверки полноты выполнения прогона
			 *
			 */
			void check() noexcept {
				// Обмен завершён после получения эха и всех запрошенных проверок доступности
				const bool complete = (
					this->_result.echoed &&
					(!this->_clientPing || (this->_result.pinged && this->_result.ponged)) &&
					(!this->_serverPing || (this->_result.serverPonged && this->_result.clientPinged)) &&
					((this->_pingInterval == 0) || this->_result.ponged)
				);
				// Если все условия прогона выполнены
				if(complete)
					// Завершаем обмен
					this->finish();
			}
			/**
			 * @brief Метод завершения обмена
			 *
			 */
			void finish() noexcept {
				// Останавливаем событие клиента
				this->_client->stop();
				// Будим цикл событий сервера для возврата из start
				this->_server->stop();
			}
		private:
			/**
			 * @brief Метод обработки триггера сторожевого таймаута
			 *
			 * @param eid  идентификатор события уведомителя
			 * @param size размер принятого сигнала
			 *
			 */
			void watchdog([[maybe_unused]] const event::id_t eid, [[maybe_unused]] const size_t size) noexcept {
				// Помечаем прерывание прогона сторожевым таймаутом
				this->_result.timedOut = true;
				// Останавливаем событие клиента
				this->_client->stop();
				// Будим цикл событий сервера
				this->_server->stop();
			}
		public:
			/**
			 * @brief Метод выполнения прогона
			 *
			 * @param timeout сторожевой таймаут в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t execute(const uint32_t timeout) noexcept {
				// Выбираем свободный порт прослушивания
				this->_port = pickTestPort((this->_protocol == event::protocol_t::SCTP) ? 24500 : ((this->_protocol == event::protocol_t::QUIC) ? 24600 : 24400));
				// Если транспорт QUIC — фасады создаются на контекстах безопасности TLS
				if(this->_protocol == event::protocol_t::QUIC){
					// Создаём серверный фасад на серверном контексте безопасности
					this->_server = std::make_unique <server::websocket_t> (this->_security->context(awh::proto::quic::endpoint_t::SERVER));
					// Создаём клиентский фасад на клиентском контексте безопасности
					this->_client = std::make_unique <client::websocket_t> (awh::tls::coder::io::transport(this->_security->context(awh::proto::quic::endpoint_t::CLIENT)));
					// Устанавливаем транспортные параметры соединений QUIC серверу
					this->_server->params(this->makeParams());
					// Устанавливаем транспортные параметры соединения QUIC клиенту
					this->_client->params(this->makeParams());
				// Иначе фасады создаются без контекста безопасности
				} else {
					// Создаём серверный фасад поверх потокового транспорта
					this->_server = std::make_unique <server::websocket_t> ();
					// Создаём клиентский фасад поверх потока
					this->_client = std::make_unique <client::websocket_t> ();
				}
				// Устанавливаем схему HTTP-авторизации серверного фасада
				this->_server->scheme(this->_scheme, this->_hash);
				// Устанавливаем название сервера вызова Digest-авторизации
				this->_server->realm("websocket.local");
				// Регистрируем проверку пары логин/пароль BASIC тестового окружения
				this->_server->callbackCheckUser([](const string & user, const string & pass) noexcept -> bool { return ((user == "login") && (pass == "secret")); });
				// Регистрируем извлечение пароля DIGEST тестового окружения
				this->_server->callbackExtractPass([](const string & user) noexcept -> string { return (user == "login" ? string("secret") : string("")); });
				// Регистрируем проверку токена BEARER тестового окружения
				this->_server->callbackCheckToken([](const string & token) noexcept -> bool { return (token == "token"); });
				// Регистрируем извлечение ключа HMAC тестового окружения
				this->_server->callbackExtractKey([](const string & keyId) noexcept -> string { return (keyId == "test-key" ? string("shared-secret-key") : string("")); });
				// Устанавливаем версию HTTP транспорта серверного фасада
				this->_server->version(this->_version);
				// Включаем мультипротокольный выбор фронта серверного фасада при необходимости
				this->_server->multi(this->_multi);
				// Включаем permessage-deflate серверного фасада при необходимости
				this->_server->permessageDeflate(this->_permessage);
				// Устанавливаем список разрешённых источников запроса серверного фасада
				this->_server->origins(this->_origins);
				// Устанавливаем схему HTTP-авторизации клиентского фасада
				this->_client->scheme(this->_scheme, this->_hash);
				// Устанавливаем источник запроса клиентского фасада
				this->_client->origin(this->_origin);
				// Устанавливаем количество повторов запроса после вызова авторизации
				this->_client->authAttempts(this->_attempts);
				// Устанавливаем логин пользователя авторизации
				this->_client->user("login");
				// Устанавливаем пароль пользователя авторизации
				this->_client->pass("secret");
				// Устанавливаем токен доступа авторизации
				this->_client->token("token");
				// Устанавливаем секретный ключ подписи HMAC авторизации
				this->_client->key("shared-secret-key");
				// Устанавливаем идентификатор ключа подписи HMAC авторизации
				this->_client->keyId("test-key");
				// Устанавливаем метку подписи HMAC авторизации
				this->_client->label("sig1");
				// Устанавливаем версию HTTP транспорта клиентского фасада
				this->_client->version(this->_version);
				// Включаем permessage-deflate клиентского фасада при необходимости
				this->_client->permessageDeflate(this->_permessage);
				// Устанавливаем дополнительные заголовки запроса клиентского фасада
				this->_client->headers(this->_clientHeaders);
				// Устанавливаем дополнительные заголовки ответа серверного фасада
				this->_server->headers(this->_serverHeaders);
				// Настраиваем интервал автоматических пингов клиентского фасада при необходимости
				if(this->_pingInterval > 0){
					// Устанавливаем интервал отправки пингов клиентского фасада
					this->_client->pingInterval(this->_pingInterval);
					// Устанавливаем время ожидания ответа на пинг клиентского фасада
					this->_client->waitPong(this->_waitPong);
				}
				// Создаём событие сервера транспорта прогона
				this->_server->init(event::family_t::IPV4, this->_type, this->_protocol);
				// Устанавливаем хост сервера на локальной петле
				this->_server->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания сервера
				this->_server->setPort(this->_port);
				// Регистрируем коллбэк изменения статуса сервера
				this->_server->on <void (const event::status_t)> ("status", &ClientFacadeHarness::serverStatus, this, _1);
				// Регистрируем коллбэк принятого сервером сообщения
				this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &ClientFacadeHarness::serverMessage, this, _1, _2, _3, _4, _5);
				// Регистрируем коллбэк полученного сервером пинга клиента
				this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t)> ("ping", &ClientFacadeHarness::serverPing, this, _1, _2, _3, _4);
				// Регистрируем коллбэк полученного сервером ответа на пинг
				this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t)> ("pong", &ClientFacadeHarness::serverPong, this, _1, _2, _3, _4);
				// Регистрируем коллбэк заголовков рукопожатия серверным фасадом
				this->_server->on <void (const event::id_t, const uint64_t, const uint16_t, const proto::http::headers_t &, proto::http::headers_t &)> ("headers", &ClientFacadeHarness::serverHeaders, this, _1, _2, _3, _4, _5);
				// Создаём событие клиента потокового транспорта TCP
				this->_client->init(event::family_t::IPV4, this->_type, this->_protocol);
				// Устанавливаем опции клиента для неблокирующего обмена в одном потоке цикла
				this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес сервера на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт сервера
				this->_client->setTargetPort(this->_port);
				// Устанавливаем путь цели запроса переключения протокола
				this->_client->path("/chat");
				// Регистрируем коллбэк открытия сессии клиентским фасадом
				this->_client->on <void (const uint64_t)> ("open", &ClientFacadeHarness::clientOpen, this, _1);
				// Регистрируем коллбэк отказа рукопожатия клиентским фасадом
				this->_client->on <void (const uint16_t)> ("error", &ClientFacadeHarness::clientError, this, _1);
				// Регистрируем коллбэк принятого клиентским фасадом сообщения
				this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &ClientFacadeHarness::clientMessage, this, _1, _2, _3, _4);
				// Регистрируем коллбэк полученного клиентским фасадом пинга сервера
				this->_client->on <void (const uint64_t, const uint8_t *, const size_t)> ("ping", &ClientFacadeHarness::clientPing, this, _1, _2, _3);
				// Регистрируем коллбэк полученного клиентским фасадом ответа на пинг
				this->_client->on <void (const uint64_t, const uint8_t *, const size_t)> ("pong", &ClientFacadeHarness::clientPong, this, _1, _2, _3);
					// Создаём событие уведомителя сторожевого таймаута
					this->_watchdog = this->_notifier.create();
					// Регистрируем отклик триггера уведомителя
					this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &ClientFacadeHarness::watchdog, this, _1, _2);
				// Обещание завершения работы фонового потока цикла событий
				std::promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				std::future <void> waiter = finished.get_future();
				// Запускаем сервер-лаунчер в фоновом потоке
				std::thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий сервера
					this->_server->start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
					// Октет сигнала сторожевого таймаута
					const uint8_t signal = 1;
					// Передаём остановку в поток цикла через уведомитель
					this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
					// Ожидаем завершения фонового потока
					waiter.wait_for(std::chrono::seconds(5));
				}
				// Дожидаемся завершения фонового потока
				if(worker.joinable())
					// Соединяем фоновый поток
					worker.join();
				// Выводим итоги прогона
				return this->_result;
			}
			/**
			 * @brief Метод установки источника запроса клиентского фасада
			 *
			 * @param origin значение заголовка Origin клиентского фасада
			 *
			 */
			void origin(const std::string & origin) noexcept {
				// Запоминаем источник запроса клиентского фасада
				this->_origin = origin;
			}
			/**
			 * @brief Метод установки списка разрешённых источников серверного фасада
			 *
			 * @param origins список разрешённых значений заголовка Origin
			 *
			 */
			void origins(const std::vector <std::string> & origins) noexcept {
				// Запоминаем список разрешённых источников серверного фасада
				this->_origins = origins;
			}
			/**
			 * @brief Метод установки количества повторов запроса после вызова авторизации
			 *
			 * @param attempts количество повторов запроса после вызова авторизации
			 *
			 */
			void attempts(const uint8_t attempts) noexcept {
				// Запоминаем количество повторов запроса после вызова авторизации
				this->_attempts = attempts;
			}
			/**
			 * @brief Метод включения ручного пинга сервера клиентским фасадом
			 *
			 * @param payload полезная нагрузка кадра PING
			 *
			 */
			void pingClient(const std::vector <uint8_t> & payload) noexcept {
				// Включаем ручной пинг сервера клиентским фасадом
				this->_clientPing = true;
				// Запоминаем полезную нагрузку кадра PING
				this->_clientPayload = payload;
			}
			/**
			 * @brief Метод включения ручного пинга клиента серверным фасадом
			 *
			 * @param payload полезная нагрузка кадра PING
			 *
			 */
			void pingServer(const std::vector <uint8_t> & payload) noexcept {
				// Включаем ручной пинг клиента серверным фасадом
				this->_serverPing = true;
				// Запоминаем полезную нагрузку кадра PING
				this->_serverPayload = payload;
			}
			/**
			 * @brief Метод настройки автоматических пингов клиентского фасада
			 *
			 * @param interval интервал отправки пингов в секундах
			 * @param waitPong время ожидания ответа на пинг в секундах
			 *
			 */
			void autoping(const uint16_t interval, const uint16_t waitPong) noexcept {
				// Запоминаем интервал отправки пингов клиентского фасада
				this->_pingInterval = interval;
				// Запоминаем время ожидания ответа на пинг клиентского фасада
				this->_waitPong = waitPong;
			}
			/**
			 * @brief Метод установки дополнительных заголовков запроса клиентского фасада
			 *
			 * @param headers дополнительные заголовки запроса
			 *
			 */
			void requestHeaders(const proto::http::headers_t & headers) noexcept {
				// Запоминаем дополнительные заголовки запроса клиентского фасада
				this->_clientHeaders = headers;
			}
			/**
			 * @brief Метод установки дополнительных заголовков ответа серверного фасада
			 *
			 * @param headers дополнительные заголовки ответа
			 *
			 */
			void responseHeaders(const proto::http::headers_t & headers) noexcept {
				// Запоминаем дополнительные заголовки ответа серверного фасада
				this->_serverHeaders = headers;
			}
			/**
			 * @brief Конструктор класса "ClientFacadeHarness"
			 *
			 */
			explicit ClientFacadeHarness(const event::type_t type = event::type_t::STREAM, const event::protocol_t protocol = event::protocol_t::TCP, const proto::http::version_t version = proto::http::version_t::HTTP1_1, QuicSecurity * security = nullptr, const proto::http::auth_t::type_t scheme = proto::http::auth_t::type_t::NONE, const proto::http::auth_t::hash_t hash = proto::http::auth_t::hash_t::SHA256, const bool multi = false, const bool permessage = false) noexcept : _notifier(), _watchdog(0), _server(), _client(), _security(security), _port(0), _result(), _type(type), _protocol(protocol), _version(version), _scheme(scheme), _hash(hash), _multi(multi), _permessage(permessage), _origin(), _origins(), _attempts(1), _clientPing(false), _serverPing(false), _pingInterval(0), _waitPong(0), _clientPayload(), _serverPayload(), _clientHeaders(), _serverHeaders() {}

	};
};

/**
 * @brief Метод проверки сквозного обмена двух фасадов WebSocket поверх HTTP/1.1 Upgrade
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeOverUpgrade){
	// Создаём интеграционное окружение двух фасадов WebSocket
	ClientFacadeHarness harness;
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки фильтрации пользовательских заголовков рукопожатия WebSocket
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeUserHeadersFiltered){
	// Создаём интеграционное окружение двух фасадов WebSocket
	ClientFacadeHarness harness;
	// Дополнительные заголовки запроса клиентского фасада
	proto::http::headers_t clientHeaders;
	// Добавляем допустимый заголовок запроса клиента
	clientHeaders.emplace("X-Client-Custom", "client-value");
	// Добавляем заголовок запроса с недопустимым именем
	clientHeaders.emplace("X-Bad Name", "bad");
	// Добавляем заголовок запроса с недопустимым значением
	clientHeaders.emplace("X-Bad-Value", "bad\nvalue");
	// Добавляем служебный заголовок запроса под видом пользователя
	clientHeaders.emplace("Sec-WebSocket-Protocol", "forged");
	// Передаём дополнительные заголовки запроса клиентскому фасаду
	harness.requestHeaders(clientHeaders);
	// Дополнительные заголовки ответа серверного фасада
	proto::http::headers_t serverHeaders;
	// Добавляем допустимый заголовок ответа сервера
	serverHeaders.emplace("X-Server-Custom", "server-value");
	// Добавляем заголовок ответа с недопустимым именем
	serverHeaders.emplace("X-Bad Name", "bad");
	// Добавляем заголовок ответа с недопустимым значением
	serverHeaders.emplace("X-Bad-Value", "bad\nvalue");
	// Добавляем служебный заголовок ответа под видом пользователя
	serverHeaders.emplace("Sec-WebSocket-Protocol", "forged");
	// Передаём дополнительные заголовки ответа серверному фасаду
	harness.responseHeaders(serverHeaders);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что сервер получил допустимый заголовок запроса клиента
	ASSERT_TRUE(result.requestCustom);
	// Проверяем фильтрацию недопустимых и служебных заголовков запроса
	ASSERT_TRUE(result.requestFiltered);
	// Проверяем получение допустимого заголовка ответа сервера
	ASSERT_TRUE(result.responseCustom);
	// Проверяем фильтрацию недопустимых и служебных заголовков ответа
	ASSERT_TRUE(result.responseFiltered);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки сквозного обмена двух фасадов WebSocket поверх HTTP/2 extended CONNECT
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeOverH2){
	// Создаём окружение двух фасадов поверх HTTP/2
	ClientFacadeHarness harness(event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки сквозного обмена двух фасадов WebSocket поверх HTTP/3 extended CONNECT
 *
 */
TEST_F(WebsocketH3Fixture, ClientFacadeOverH3){
	// Создаём окружение двух фасадов поверх HTTP/3 с контекстом безопасности
	ClientFacadeHarness harness(event::type_t::DATAGRAM, event::protocol_t::QUIC, proto::http::version_t::HTTP3, this->_security.get());
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки BASIC-авторизации двух фасадов WebSocket поверх HTTP/1.1
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeAuthBasic){
	// Создаём окружение двух фасадов со схемой BASIC
	ClientFacadeHarness harness(event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1, nullptr, proto::http::auth_t::type_t::BASIC);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки BEARER-авторизации двух фасадов WebSocket поверх HTTP/1.1
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeAuthBearer){
	// Создаём окружение двух фасадов со схемой BEARER
	ClientFacadeHarness harness(event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1, nullptr, proto::http::auth_t::type_t::BEARER);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки DIGEST-авторизации двух фасадов WebSocket поверх HTTP/1.1
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeAuthDigest){
	// Создаём окружение двух фасадов со схемой DIGEST
	ClientFacadeHarness harness(event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1, nullptr, proto::http::auth_t::type_t::DIGEST);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола после вызова
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки HMAC-авторизации двух фасадов WebSocket поверх HTTP/1.1
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeAuthHmac){
	// Создаём окружение двух фасадов со схемой HMAC
	ClientFacadeHarness harness(event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1, nullptr, proto::http::auth_t::type_t::HMAC);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки DIGEST-авторизации двух фасадов WebSocket поверх HTTP/2
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeAuthDigestH2){
	// Создаём окружение двух фасадов со схемой DIGEST поверх HTTP/2
	ClientFacadeHarness harness(event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2, nullptr, proto::http::auth_t::type_t::DIGEST);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола после вызова
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки DIGEST-авторизации двух фасадов WebSocket поверх HTTP/3
 *
 */
TEST_F(WebsocketH3Fixture, ClientFacadeAuthDigestH3){
	// Создаём окружение двух фасадов со схемой DIGEST поверх HTTP/3
	ClientFacadeHarness harness(event::type_t::DATAGRAM, event::protocol_t::QUIC, proto::http::version_t::HTTP3, this->_security.get(), proto::http::auth_t::type_t::DIGEST);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола после вызова
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}


/**
 * @brief Метод проверки мультипротокольного выбора фронта HTTP/2 по преамбуле plain TCP
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeMultiPrefaceH2){
	// Создаём окружение двух фасадов в мультипротокольном режиме сервера поверх HTTP/2
	ClientFacadeHarness harness(event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2, nullptr, proto::http::auth_t::type_t::NONE, proto::http::auth_t::hash_t::SHA256, true);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки мультипротокольного выбора фронта HTTP/1.1 по отказу преамбулы plain TCP
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeMultiFallbackH1){
	// Создаём окружение двух фасадов в мультипротокольном режиме сервера поверх HTTP/1.1
	ClientFacadeHarness harness(event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1, nullptr, proto::http::auth_t::type_t::NONE, proto::http::auth_t::hash_t::SHA256, true);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки permessage-deflate кодека с переиспользование контекста
 *
 */
TEST_F(WebsocketFacadeTest, CodecPermessageDeflateTakeover){
	// Клиентский кодек с включенным расширением и переиспользованием
	proto::websocket::client_t client;
	// Включаем расширение permessage-deflate клиентского кодека
	client.permessageDeflate(true);
	// Включаем переиспользование контекста кодирования клиентского кодека
	client.takeover(compressor::event_t::ENCODE, true);
	// Включаем переиспользование контекста декодирования клиентского кодека
	client.takeover(compressor::event_t::DECODE, true);
	// Серверный кодек с включенным расширением и переиспользование
	proto::websocket::server_t server;
	// Включаем расширение permessage-deflate серверного кодека
	server.permessageDeflate(true);
	// Включаем переиспользование контекста кодирования серверного кодека
	server.takeover(compressor::event_t::ENCODE, true);
	// Включаем переиспользование контекста декодирования серверного кодека
	server.takeover(compressor::event_t::DECODE, true);
	// Контекст клиента многократного сообщения
	proto::websocket_t::ctx_t ctxClient;
	// Устанавливаем клиентскую роль контекста многократного сообщения
	ctxClient.role = proto::websocket_t::role_t::CLIENT;
	// Включаем сжатие исходящих сообщений контекста клиента
	ctxClient.encode.enabled = true;
	// Помечаем контекст клиента согласованным расширением
	ctxClient.negotiated = true;
	// Включаем переиспользование контекста кодирования в контексте клиента
	ctxClient.encode.takeover = true;
	// Контекст сервера многократного сообщения
	proto::websocket_t::ctx_t ctxServer;
	// Устанавливаем серверную роль контекста многократного сообщения
	ctxServer.role = proto::websocket_t::role_t::SERVER;
	// Помечаем контекст сервера согласованным расширением
	ctxServer.negotiated = true;
	// Включаем декодирование сжатых сообщений контекста сервера
	ctxServer.decode.enabled = true;
	/**
	 * Перебираем сообщения многократного обмена для проверки сжатия
	 */
	for(uint16_t round = 0; round < 3; round++){
		// Устанавливаем текстовый код операции сообщения
		ctxClient.frame.opcode = proto::websocket_t::opcode_t::TEXT;
		// Устанавливаем завершающий кадр сообщения
		ctxClient.frame.fin = true;
		// Задаём повторяющуюся полезную нагрузку сообщения
		ctxClient.frame.payload.assign(200, static_cast <uint8_t> ('A' + round));
		// Буфер собранного сжатого кадра
		uint8_t * wire = nullptr;
		// Размер собранного сжатого кадра
		size_t wireSize = 0;
		// Собираем маскированный сжатый кадр клиента
		ASSERT_TRUE(client.buffer(&wire, wireSize, ctxClient));
		// Проверяем бит RSV1 первого октета сжатого кадра
		ASSERT_NE(wire[0] & 0x40, 0);
		// Разбираем сжатый кадр серверным кодеком
		ASSERT_TRUE(server.parse(wire, wireSize, ctxServer));
		// Проверяем завершённость разбора сжатого сообщения
		ASSERT_EQ(ctxServer.state, proto::websocket_t::state_t::COMPLETE);
		// Проверяем распакованную полезную нагрузку сообщения
		ASSERT_EQ(ctxServer.message.size(), 200u);
		ASSERT_EQ(ctxServer.message.front(), static_cast <uint8_t> ('A' + round));
	}
}

/**
 * @brief Метод проверки permessage-deflate кодека без переиспользования контекста
 *
 */
TEST_F(WebsocketFacadeTest, CodecPermessageDeflateNoTakeover){
	// Клиентский кодек с включенным расширением без переиспользования
	proto::websocket::client_t client;
	// Включаем расширение permessage-deflate клиентского кодека
	client.permessageDeflate(true);
	// Отключаем переиспользование контекста кодирования клиентского кодека
	client.takeover(compressor::event_t::ENCODE, false);
	// Отключаем переиспользование контекста декодирования клиентского кодека
	client.takeover(compressor::event_t::DECODE, false);
	// Серверный кодек с включенным расширением без переиспользования
	proto::websocket::server_t server;
	// Включаем расширение permessage-deflate серверного кодека
	server.permessageDeflate(true);
	// Отключаем переиспользование контекста кодирования серверного кодека
	server.takeover(compressor::event_t::ENCODE, false);
	// Отключаем переиспользование контекста декодирования серверного кодека
	server.takeover(compressor::event_t::DECODE, false);
	// Контекст клиента однократного сообщения
	proto::websocket_t::ctx_t ctxClient;
	// Устанавливаем клиентскую роль контекста однократного сообщения
	ctxClient.role = proto::websocket_t::role_t::CLIENT;
	// Включаем сжатие исходящих сообщений контекста клиента
	ctxClient.encode.enabled = true;
	// Помечаем контекст клиента согласованным расширением
	ctxClient.negotiated = true;
	// Контекст сервера однократного сообщения
	proto::websocket_t::ctx_t ctxServer;
	// Устанавливаем серверную роль контекста однократного сообщения
	ctxServer.role = proto::websocket_t::role_t::SERVER;
	// Помечаем контекст сервера согласованным расширением
	ctxServer.negotiated = true;
	// Включаем декодирование сжатых сообщений контекста сервера
	ctxServer.decode.enabled = true;
	// Устанавливаем текстовый код операции сообщения
	ctxClient.frame.opcode = proto::websocket_t::opcode_t::TEXT;
	// Устанавливаем завершающий кадр сообщения
	ctxClient.frame.fin = true;
	// Задаём полезную нагрузку сообщения
	ctxClient.frame.payload = {'H', 'e', 'l', 'l', 'o'};
	// Буфер собранного сжатого кадра
	uint8_t * wire = nullptr;
	// Размер собранного сжатого кадра
	size_t wireSize = 0;
	// Собираем маскированный сжатый кадр клиента
	ASSERT_TRUE(client.buffer(&wire, wireSize, ctxClient));
	// Проверяем бит RSV1 первого октета сжатого кадра
	ASSERT_NE(wire[0] & 0x40, 0);
	// Разбираем сжатый кадр серверным кодеком
	ASSERT_TRUE(server.parse(wire, wireSize, ctxServer));
	// Проверяем завершённость разбора сжатого сообщения
	ASSERT_EQ(ctxServer.state, proto::websocket_t::state_t::COMPLETE);
	// Проверяем распакованное сообщение
	ASSERT_EQ(std::string(ctxServer.message.begin(), ctxServer.message.end()), "Hello");
}

/**
 * @brief Метод проверки permessage-deflate двух фасадов поверх HTTP/1.1
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadePermessageDeflate){
	// Создаём окружение двух фасадов с permessage-deflate поверх HTTP/1.1
	ClientFacadeHarness harness(event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1, nullptr, proto::http::auth_t::type_t::NONE, proto::http::auth_t::hash_t::SHA256, false, true);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки permessage-deflate двух фасадов поверх HTTP/2
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadePermessageDeflateH2){
	// Создаём окружение двух фасадов с permessage-deflate поверх HTTP/2
	ClientFacadeHarness harness(event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2, nullptr, proto::http::auth_t::type_t::NONE, proto::http::auth_t::hash_t::SHA256, false, true);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}


/**
 * @brief Метод проверки раздельных направлений takeover permessage-deflate кодека
 *
 * @details Клиентское кодирование с takeover против серверного декодирования без takeover
 *          и обратно: направления сжатия независимы (RFC 7692 п. 7.1.1, 7.2.1, 7.2.2).
 *
 */
TEST_F(WebsocketFacadeTest, CodecPermessageDeflateDirectionalTakeover){
	// Клиентский кодек: кодирование с takeover, декодирование без takeover
	proto::websocket::client_t client;
	// Включаем расширение клиентского кодека
	client.permessageDeflate(true);
	// Включаем переиспользование контекста кодирования клиента
	client.takeover(compressor::event_t::ENCODE, true);
	// Отключаем переиспользование контекста декодирования клиента
	client.takeover(compressor::event_t::DECODE, false);
	// Серверный кодек: кодирование без takeover, декодирование с takeover
	proto::websocket::server_t server;
	// Включаем расширение серверного кодека
	server.permessageDeflate(true);
	// Отключаем переиспользование контекста кодирования сервера
	server.takeover(compressor::event_t::ENCODE, false);
	// Включаем переиспользование контекста декодирования сервера
	server.takeover(compressor::event_t::DECODE, true);
	// Контекст клиента многократного сообщения
	proto::websocket_t::ctx_t ctxClient;
	// Устанавливаем клиентскую роль контекста
	ctxClient.role = proto::websocket_t::role_t::CLIENT;
	// Включаем сжатие исходящих сообщений контекста клиента
	ctxClient.encode.enabled = true;
	// Помечаем контекст клиента согласованным расширением
	ctxClient.negotiated = true;
	// Включаем переиспользование контекста кодирования в контексте клиента
	ctxClient.encode.takeover = true;
	// Контекст сервера многократного сообщения
	proto::websocket_t::ctx_t ctxServer;
	// Устанавливаем серверную роль контекста
	ctxServer.role = proto::websocket_t::role_t::SERVER;
	// Помечаем контекст сервера согласованным расширением
	ctxServer.negotiated = true;
	// Включаем декодирование сжатых сообщений контекста сервера
	ctxServer.decode.enabled = true;
	/**
	 * Перебираем сообщения многократного обмена для проверки направлений
	 */
	for(uint16_t round = 0; round < 3; round++){
		// Устанавливаем текстовый код операции сообщения
		ctxClient.frame.opcode = proto::websocket_t::opcode_t::TEXT;
		// Устанавливаем завершающий кадр сообщения
		ctxClient.frame.fin = true;
		// Задаём повторяющуюся полезную нагрузку сообщения
		ctxClient.frame.payload.assign(200, static_cast <uint8_t> ('a' + round));
		// Буфер собранного сжатого кадра
		uint8_t * wire = nullptr;
		// Размер собранного сжатого кадра
		size_t wireSize = 0;
		// Собираем маскированный сжатый кадр клиента
		ASSERT_TRUE(client.buffer(&wire, wireSize, ctxClient));
		// Проверяем бит RSV1 первого октета сжатого кадра
		ASSERT_NE(wire[0] & 0x40, 0);
		// Разбираем сжатый кадр серверным кодеком
		ASSERT_TRUE(server.parse(wire, wireSize, ctxServer));
		// Проверяем завершённость разбора сжатого сообщения
		ASSERT_EQ(ctxServer.state, proto::websocket_t::state_t::COMPLETE);
		// Проверяем распакованную полезную нагрузку сообщения
		ASSERT_EQ(ctxServer.message.size(), 200u);
		ASSERT_EQ(ctxServer.message.front(), static_cast <uint8_t> ('a' + round));
	}
}

/**
 * @brief Метод проверки раздельного включения направлений permessage-deflate
 *
 * @details Клиент без исходящего сжатия формирует кадр без RSV1, а сервер без
 *          декодирования отклоняет сжатый кадр как нарушение протокола.
 *
 */
TEST_F(WebsocketFacadeTest, CodecPermessageDeflateDirectionalEnable){
	// Клиентский кодек
	proto::websocket::client_t client;
	// Включаем расширение клиентского кодека
	client.permessageDeflate(true);
	// Серверный кодек
	proto::websocket::server_t server;
	// Включаем расширение серверного кодека
	server.permessageDeflate(true);
	// Контекст клиента без исходящего сжатия, но с приёмом сжатых сообщений
	proto::websocket_t::ctx_t ctxClient;
	// Устанавливаем клиентскую роль контекста
	ctxClient.role = proto::websocket_t::role_t::CLIENT;
	// Помечаем контекст клиента согласованным расширением
	ctxClient.negotiated = true;
	// Отключаем исходящее сжатие клиента
	ctxClient.encode.enabled = false;
	// Включаем декодирование входящих сообщений клиента
	ctxClient.decode.enabled = true;
	// Контекст сервера без исходящего сжатия, но с декодированием входящих
	proto::websocket_t::ctx_t ctxServer;
	// Устанавливаем серверную роль контекста
	ctxServer.role = proto::websocket_t::role_t::SERVER;
	// Помечаем контекст сервера согласованным расширением
	ctxServer.negotiated = true;
	// Отключаем исходящее сжатие сервера
	ctxServer.encode.enabled = false;
	// Включаем декодирование входящих сообщений сервера
	ctxServer.decode.enabled = true;
	// Формируем несжатый кадр клиента
	ctxClient.frame.opcode = proto::websocket_t::opcode_t::TEXT;
	// Устанавливаем завершающий кадр сообщения
	ctxClient.frame.fin = true;
	// Задаём полезную нагрузку сообщения
	ctxClient.frame.payload = {'H', 'e', 'l', 'l', 'o'};
	// Буфер собранного кадра
	uint8_t * wire = nullptr;
	// Размер собранного кадра
	size_t wireSize = 0;
	// Собираем кадр клиента без сжатия
	ASSERT_TRUE(client.buffer(&wire, wireSize, ctxClient));
	// Бит RSV1 не выставлен
	EXPECT_EQ(wire[0] & 0x40, 0);
	// Сервер принимает несжатый кадр
	ASSERT_TRUE(server.parse(wire, wireSize, ctxServer));
	// Сообщение разобрано полностью
	ASSERT_EQ(ctxServer.state, proto::websocket_t::state_t::COMPLETE);
	// Полезная нагрузка совпадает с исходной
	ASSERT_EQ(string(ctxServer.message.begin(), ctxServer.message.end()), "Hello");
	// Включаем исходящее сжатие клиента
	ctxClient.encode.enabled = true;
	// Собираем сжатый кадр клиента
	ASSERT_TRUE(client.buffer(&wire, wireSize, ctxClient));
	// Бит RSV1 выставлен
	ASSERT_NE(wire[0] & 0x40, 0);
	// Контекст сервера с запрещённым декодированием
	proto::websocket_t::ctx_t ctxReject;
	// Устанавливаем серверную роль контекста
	ctxReject.role = proto::websocket_t::role_t::SERVER;
	// Помечаем контекст согласованным расширением
	ctxReject.negotiated = true;
	// Отключаем декодирование входящих сообщений
	ctxReject.decode.enabled = false;
	// Сжатый кадр при выключенном декодировании отклоняется
	EXPECT_FALSE(server.parse(wire, wireSize, ctxReject));
	// Состояние разбора указывает на нарушение протокола
	EXPECT_EQ(ctxReject.state, proto::websocket_t::state_t::BAD);
	// Сервер без исходящего сжатия собирает несжатый кадр
	ctxServer.frame.opcode = proto::websocket_t::opcode_t::TEXT;
	// Устанавливаем завершающий кадр серверного сообщения
	ctxServer.frame.fin = true;
	// Задаём полезную нагрузку серверного сообщения
	ctxServer.frame.payload = {'W', 'o', 'r', 'l', 'd'};
	// Буфер собранного серверного кадра
	uint8_t * output = nullptr;
	// Размер собранного серверного кадра
	size_t outputSize = 0;
	// Собираем кадр сервера
	ASSERT_TRUE(server.buffer(&output, outputSize, ctxServer));
	// Бит RSV1 серверного кадра не выставлен
	EXPECT_EQ(output[0] & 0x40, 0);
}

/**
 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
/**
 * @brief Метод проверки сквозного обмена двух фасадов WebSocket поверх SCTP STREAM
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeOverSctpStream){
	// Создаём окружение двух фасадов поверх SCTP STREAM
	ClientFacadeHarness harness(event::type_t::STREAM, event::protocol_t::SCTP);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию без рукопожатия HTTP
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки сквозного обмена двух фасадов поверх HTTP/2 на SCTP SOCK_STREAM
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeOverSctpH2){
	// Создаём окружение двух фасадов поверх HTTP/2 на SCTP SOCK_STREAM
	ClientFacadeHarness harness(event::type_t::STREAM, event::protocol_t::SCTP, proto::http::version_t::HTTP2);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию расширенным CONNECT
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки сквозного обмена двух фасадов поверх HTTP/3 на SCTP SOCK_SEQPACKET
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeOverSctpH3){
	// Создаём окружение двух фасадов поверх HTTP/3 на SCTP SOCK_SEQPACKET
	ClientFacadeHarness harness(event::type_t::SEQPACKET, event::protocol_t::SCTP, proto::http::version_t::HTTP3);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию расширенным CONNECT
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}
#endif

/**
 * @brief Метод проверки отказа разбора текстового сообщения с некорректным UTF-8
 *
 */
TEST_F(WebsocketFacadeTest, CodecInvalidUtf8Text){
	// Клиентский кодек для сборки кадра сообщения
	proto::websocket::client_t client;
	// Серверный кодек для разбора кадра сообщения
	proto::websocket::server_t server;
	// Контекст клиента сообщения
	proto::websocket_t::ctx_t ctxClient;
	// Устанавливаем клиентскую роль контекста
	ctxClient.role = proto::websocket_t::role_t::CLIENT;
	// Контекст сервера сообщения
	proto::websocket_t::ctx_t ctxServer;
	// Устанавливаем серверную роль контекста
	ctxServer.role = proto::websocket_t::role_t::SERVER;
	// Устанавливаем текстовый код операции сообщения
	ctxClient.frame.opcode = proto::websocket_t::opcode_t::TEXT;
	// Устанавливаем завершающий кадр сообщения
	ctxClient.frame.fin = true;
	// Задаём некорректную последовательность UTF-8
	ctxClient.frame.payload = {0xC3, 0x28};
	// Буфер собранного кадра
	uint8_t * wire = nullptr;
	// Размер собранного кадра
	size_t wireSize = 0;
	// Собираем маскированный кадр клиента
	ASSERT_TRUE(client.buffer(&wire, wireSize, ctxClient));
	// Проверяем отказ разбора некорректного текста
	ASSERT_FALSE(server.parse(wire, wireSize, ctxServer));
	// Проверяем состояние бракованных данных
	ASSERT_EQ(ctxServer.state, proto::websocket_t::state_t::BAD);
	// Проверяем код завершения по некорректной полезной нагрузке
	ASSERT_EQ(ctxServer.failCode, proto::websocket_t::close_t::INVALID_PAYLOAD);
}

/**
 * @brief Метод проверки отказа разбора сообщения сверх предельного размера
 *
 */
TEST_F(WebsocketFacadeTest, CodecMessageTooBig){
	// Клиентский кодек для сборки кадра сообщения
	proto::websocket::client_t client;
	// Серверный кодек для разбора кадра сообщения
	proto::websocket::server_t server;
	// Устанавливаем предельный размер сообщения серверного кодека
	server.maxMessage(8);
	// Контекст клиента сообщения
	proto::websocket_t::ctx_t ctxClient;
	// Устанавливаем клиентскую роль контекста
	ctxClient.role = proto::websocket_t::role_t::CLIENT;
	// Контекст сервера сообщения
	proto::websocket_t::ctx_t ctxServer;
	// Устанавливаем серверную роль контекста
	ctxServer.role = proto::websocket_t::role_t::SERVER;
	// Устанавливаем текстовый код операции сообщения
	ctxClient.frame.opcode = proto::websocket_t::opcode_t::TEXT;
	// Устанавливаем завершающий кадр сообщения
	ctxClient.frame.fin = true;
	// Задаём полезную нагрузку сверх предельного размера
	ctxClient.frame.payload.assign(16, static_cast <uint8_t> ('A'));
	// Буфер собранного кадра
	uint8_t * wire = nullptr;
	// Размер собранного кадра
	size_t wireSize = 0;
	// Собираем маскированный кадр клиента
	ASSERT_TRUE(client.buffer(&wire, wireSize, ctxClient));
	// Проверяем отказ разбора сообщения сверх предела
	ASSERT_FALSE(server.parse(wire, wireSize, ctxServer));
	// Проверяем код завершения по превышению размера сообщения
	ASSERT_EQ(ctxServer.failCode, proto::websocket_t::close_t::MESSAGE_TOO_BIG);
}

/**
 * @brief Метод проверки отказа разбора кадра закрытия с недопустимым кодом
 *
 */
TEST_F(WebsocketFacadeTest, CodecInvalidCloseCode){
	// Клиентский кодек для сборки кадра закрытия
	proto::websocket::client_t client;
	// Серверный кодек для разбора кадра закрытия
	proto::websocket::server_t server;
	// Контекст клиента кадра закрытия
	proto::websocket_t::ctx_t ctxClient;
	// Устанавливаем клиентскую роль контекста
	ctxClient.role = proto::websocket_t::role_t::CLIENT;
	// Контекст сервера кадра закрытия
	proto::websocket_t::ctx_t ctxServer;
	// Устанавливаем серверную роль контекста
	ctxServer.role = proto::websocket_t::role_t::SERVER;
	// Устанавливаем код операции кадра закрытия
	ctxClient.frame.opcode = proto::websocket_t::opcode_t::CLOSE;
	// Устанавливаем завершающий кадр закрытия
	ctxClient.frame.fin = true;
	// Задаём код закрытия, запрещённый к отправке на провод
	ctxClient.frame.payload = {0x03, 0xED};
	// Буфер собранного кадра
	uint8_t * wire = nullptr;
	// Размер собранного кадра
	size_t wireSize = 0;
	// Собираем маскированный кадр закрытия клиента
	ASSERT_TRUE(client.buffer(&wire, wireSize, ctxClient));
	// Проверяем отказ разбора недопустимого кода закрытия
	ASSERT_FALSE(server.parse(wire, wireSize, ctxServer));
	// Проверяем состояние бракованных данных
	ASSERT_EQ(ctxServer.state, proto::websocket_t::state_t::BAD);
}

/**
 * @brief Метод проверки формата ключа рукопожатия серверным кодеком
 *
 */
TEST_F(WebsocketFacadeTest, CodecHandshakeKeyFormat){
	// Серверный кодек проверки рукопожатия
	proto::websocket::server_t server;
	// Параметры рукопожатия с некорректным ключом
	proto::websocket_t::handshake_t bad;
	// Устанавливаем версию протокола рукопожатия
	bad.version = proto::websocket_t::WS_VERSION;
	// Устанавливаем ключ рукопожатия неверного размера
	bad.key = "short";
	// Проверяем отказ проверки некорректного ключа
	ASSERT_FALSE(server.validate(bad));
	// Параметры рукопожатия с корректным ключом
	proto::websocket_t::handshake_t good;
	// Устанавливаем версию протокола рукопожатия
	good.version = proto::websocket_t::WS_VERSION;
	// Устанавливаем ключ рукопожатия из шестнадцати октетов
	good.key = "AAAAAAAAAAAAAAAAAAAAAA==";
	// Проверяем успех проверки корректного ключа
	ASSERT_TRUE(server.validate(good));
}

/**
 * @brief Метод проверки рукопожатия с разрешённым источником запроса
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeOriginAllowed){
	// Создаём окружение двух фасадов поверх HTTP/1.1
	ClientFacadeHarness harness;
	// Разрешаем серверу единственный источник запроса
	harness.origins({"http://allowed.local"});
	// Устанавливаем клиенту разрешённый источник запроса
	harness.origin("http://allowed.local");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиентский фасад принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки отказа рукопожатия с неразрешённым источником запроса
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeOriginDenied){
	// Создаём окружение двух фасадов поверх HTTP/1.1
	ClientFacadeHarness harness;
	// Разрешаем серверу единственный источник запроса
	harness.origins({"http://allowed.local"});
	// Устанавливаем клиенту неразрешённый источник запроса
	harness.origin("http://denied.local");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад не получил переключения протокола
	ASSERT_FALSE(result.upgraded);
}

/**
 * @brief Метод проверки отказа рукопожатия без повторов после вызова авторизации
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeAuthAttemptsZero){
	// Создаём окружение двух фасадов со схемой DIGEST поверх HTTP/1.1
	ClientFacadeHarness harness(event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1, nullptr, proto::http::auth_t::type_t::DIGEST);
	// Запрещаем клиенту повтор запроса после вызова авторизации
	harness.attempts(0);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад не получил переключения протокола
	ASSERT_FALSE(result.upgraded);
}

/**
 * @brief Внутренние средства интеграционного окружения клиентского фасада WebSocket через прокси
 *
 */
namespace {
	/**
	 * @brief Описание ноги обмена клиентского фасада через прокси-сервер
	 *
	 */
	typedef struct ProxyLeg {
		// Признак ведения обмена с TLS к целевому хосту поверх туннеля
		bool tls;
		// Тип сокета транспорта целевого хоста туннеля
		event::type_t targetSocket;
		// Протокол транспорта целевого хоста туннеля
		event::protocol_t targetProtocol;
		// Тип сокета обмена с прокси-сервером
		event::type_t exchangeSocket;
		// Протокол обмена с прокси-сервером
		event::protocol_t exchangeProtocol;
		// Версия HTTP обмена с прокси-сервером
		proto::http::version_t version;
	} proxyleg_t;
	/**
	 * @brief Класс интеграционного окружения клиентского фасада WebSocket через прокси-сервер
	 *
	 * @details Цепочка обмена: клиентский фасад, прокси-сервер и целевой сервер WebSocket в одном
	 *          процессе. Фасад сам создаёт прокси-клиента и ведёт обмен через его туннель
	 *
	 */
	class ClientFacadeProxyHarness {
		private:
			// Уведомитель сторожевого таймаута
			unit::notifier_t _notifier;
			// Идентификатор события уведомителя сторожевого таймаута
			event::id_t _watchdog;
			// Итоги прогона
			result_t _result;
			// Признак полученного отказа клиентского фасада
			bool _refused;
			// Признак использования SOCKS5-прокси вместо HTTP-прокси
			bool _socks5;
			// Признак закрытия соединения клиентским фасадом после эха
			bool _closing;
			// Признак передачи неверных учётных данных авторизации на прокси
			bool _wrongAuth;
			// Порт прослушивания целевого сервера WebSocket
			uint16_t _originPort;
			// Порт прослушивания прокси-сервера
			uint16_t _proxyPort;
			// Схема HTTP-авторизации на прокси-сервере
			proto::http::auth_t::type_t _scheme;
			// Алгоритм хэширования HTTP-авторизации на прокси-сервере
			proto::http::auth_t::hash_t _hash;
			// Резолвер доменных имён прокси-сервера
			unit::dns_t _dns;
			// Целевой серверный фасад WebSocket
			std::unique_ptr <server::websocket_t> _origin;
			// Серверный фасад HTTP-прокси
			std::unique_ptr <server::http_proxy_t> _proxy;
			// Серверный фасад SOCKS5-прокси
			std::unique_ptr <server::socks5_t> _socks;
			// Клиентский фасад WebSocket
			std::unique_ptr <client::websocket_t> _client;
		private:
			/**
			 * @brief Метод остановки всех сторон обмена
			 *
			 */
			void finish() noexcept {
				// Останавливаем событие клиентского фасада
				this->_client->stop();
				// Если задан SOCKS5-прокси — останавливаем его событие
				if(this->_socks != nullptr)
					// Останавливаем событие прокси-сервера SOCKS5
					this->_socks->stop();
				// Иначе останавливаем событие HTTP-прокси
				else
					// Останавливаем событие прокси-сервера HTTP
					this->_proxy->stop();
				// Останавливаем событие целевого сервера
				this->_origin->stop();
			}
			/**
			 * @brief Метод обработки изменения статуса целевого сервера
			 *
			 * @param status статус состояния
			 *
			 */
			void originStatus(const event::status_t status) noexcept {
				// Если целевой сервер запущен
				if(status == event::status_t::LAUNCHED){
					// Начинаем прослушивание подключений целевого сервера
					this->_origin->listen(100);
					// Если задан SOCKS5-прокси — поднимаем его в том же потоке цикла
					if(this->_socks != nullptr)
						// Запускаем событие прокси-сервера SOCKS5
						this->_socks->start();
					// Иначе поднимаем HTTP-прокси
					else
						// Запускаем событие прокси-сервера HTTP
						this->_proxy->start();
				}
			}
			/**
			 * @brief Метод обработки изменения статуса прокси-сервера
			 *
			 * @param status статус состояния
			 *
			 */
			void proxyStatus(const event::status_t status) noexcept {
				// Если прокси-сервер запущен
				if(status == event::status_t::LAUNCHED){
					// Если задан SOCKS5-прокси — начинаем прослушивание его подключений
					if(this->_socks != nullptr)
						// Начинаем прослушивание подключений прокси-сервера SOCKS5
						this->_socks->listen(100);
					// Иначе начинаем прослушивание подключений HTTP-прокси
					else
						// Начинаем прослушивание подключений прокси-сервера HTTP
						this->_proxy->listen(100);
					// Поднимаем клиентский фасад в том же потоке цикла
					this->_client->start();
				}
			}
			/**
			 * @brief Метод обработки принятого целевым сервером сообщения
			 *
			 * @param cid  идентификатор события соединения
			 * @param sid  идентификатор потока
			 * @param data буфер данных сообщения
			 * @param size размер буфера данных сообщения
			 * @param text признак текстового сообщения
			 *
			 */
			void originMessage(const event::id_t cid, [[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
				// Возвращаем принятое сообщение эхом отправителю
				this->_origin->sendMessage(cid, data, size, text);
			}
			/**
			 * @brief Метод обработки открытия сессии клиентским фасадом
			 *
			 * @param sid идентификатор потока
			 *
			 */
			void clientOpen(const uint64_t sid) noexcept {
				// Помечаем открытие сессии через туннель прокси выполненным
				this->_result.upgraded = true;
				// Отправляем сообщение целевому серверу через туннель прокси
				this->_client->sendMessage(sid, "Hello", 5, true);
			}
			/**
			 * @brief Метод обработки принятого клиентским фасадом сообщения
			 *
			 * @param sid  идентификатор потока
			 * @param data буфер данных сообщения
			 * @param size размер буфера данных сообщения
			 * @param text признак текстового сообщения
			 *
			 */
			void clientMessage([[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size, [[maybe_unused]] const bool text) noexcept {
				// Собираем текст принятого сообщения
				const std::string message(reinterpret_cast <const char *> (data), size);
				// Проверяем доставленное эхо сообщения
				this->_result.echoed = (message == "Hello");
				// Если включено закрытие соединения клиентским фасадом
				if(this->_closing)
					// Закрываем соединение кадром закрытия через прокси
					this->_client->close(1000, "done");
				// Завершаем обмен
				this->finish();
			}
			/**
			 * @brief Метод обработки отказа клиентского фасада
			 *
			 * @param code код отказа
			 *
			 */
			void clientError([[maybe_unused]] const uint16_t code) noexcept {
				// Помечаем получение отказа клиентского фасада
				this->_refused = true;
				// Завершаем обмен
				this->finish();
			}
			/**
			 * @brief Метод обработки отказа запуска клиентского фасада
			 *
			 * @param code код отказа
			 *
			 */
			void clientRefused([[maybe_unused]] const uint16_t code) noexcept {
				// Помечаем получение отказа клиентского фасада
				this->_refused = true;
			}
		private:
			/**
			 * @brief Метод обработки триггера сторожевого таймаута
			 *
			 * @param eid  идентификатор события уведомителя
			 * @param size размер принятого сигнала
			 *
			 */
			void watchdog([[maybe_unused]] const event::id_t eid, [[maybe_unused]] const size_t size) noexcept {
				// Помечаем прерывание прогона сторожевым таймаутом
				this->_result.timedOut = true;
				// Останавливаем все стороны обмена
				this->finish();
			}
		public:
			/**
			 * @brief Метод выполнения прогона
			 *
			 * @param leg     описание ноги обмена через прокси-сервер
			 * @param timeout сторожевой таймаут в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t execute(const proxyleg_t & leg, const uint32_t timeout) noexcept {
				// Признак потокового туннеля к целевому хосту по SCTP SOCK_SEQPACKET
				const bool streamTunnel = ((leg.targetProtocol == event::protocol_t::SCTP) && (leg.targetSocket == event::type_t::SEQPACKET));
				// Если обмен ведётся с TLS к целевому хосту — целевой сервер работает на контексте безопасности
				if(leg.tls){
					// Контекст безопасности целевого сервера
					const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
					// Устанавливаем приватный ключ целевого сервера из каталога образцов
					tls::coder::certificate::privateKey(cts, "../sh/certificates/server/key.pem");
					// Устанавливаем сертификат целевого сервера из каталога образцов
					tls::coder::certificate::set(cts, "../sh/certificates/server/cert.pem");
					// Отключаем проверку имени сервера в сертификате
					tls::coder::sni::validate(cts, false);
					// Устанавливаем ALPN протоколов целевому серверу
					tls::coder::alpn::set(cts, {{0, "h2"}, {1, "http/1.1"}});
					// Создаём целевой серверный фасад WebSocket на контексте безопасности
					this->_origin = std::make_unique <server::websocket_t> (cts);
					// Включаем мультипротокольный режим выбора фронта по ALPN
					this->_origin->multi(true);
				// Иначе целевой сервер работает без TLS
				} else
					// Создаём целевой серверный фасад WebSocket
					this->_origin = std::make_unique <server::websocket_t> ();
				// Создаём событие целевого сервера на транспорте целевого хоста
				this->_origin->init(event::family_t::IPV4, leg.targetSocket, leg.targetProtocol);
				// Устанавливаем версию HTTP транспорта целевого сервера
				this->_origin->version((streamTunnel ? proto::http::version_t::HTTP3 : proto::http::version_t::HTTP1_1));
				// Устанавливаем хост целевого сервера на локальной петле
				this->_origin->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания целевого сервера
				this->_origin->setPort(this->_originPort);
				// Регистрируем коллбэк изменения статуса целевого сервера
				this->_origin->on <void (const event::status_t)> ("status", &ClientFacadeProxyHarness::originStatus, this, _1);
				// Регистрируем коллбэк принятого целевым сервером сообщения
				this->_origin->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &ClientFacadeProxyHarness::originMessage, this, _1, _2, _3, _4, _5);
				// Если обмен с прокси-сервером идёт по QUIC — прокси-сервер работает на контексте безопасности
				if((leg.exchangeProtocol == event::protocol_t::QUIC) && !this->_socks5){
					// Контекст безопасности прокси-сервера QUIC
					const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::QUIC);
					// Устанавливаем ALPN протокола HTTP/3 прокси-серверу
					tls::coder::alpn::set(cts, {tls::coder::alpn_t{0, "h3"}});
					// Устанавливаем приватный ключ прокси-сервера из каталога образцов
					tls::coder::certificate::privateKey(cts, "../sh/certificates/server/key.pem");
					// Устанавливаем сертификат прокси-сервера из каталога образцов
					tls::coder::certificate::set(cts, "../sh/certificates/server/cert.pem");
					// Отключаем проверку имени сервера в сертификате
					tls::coder::sni::validate(cts, false);
					// Создаём серверный фасад HTTP-прокси на контексте безопасности
					this->_proxy = std::make_unique <server::http_proxy_t> (cts);
					// Транспортные параметры соединений QUIC прокси-сервера
					awh::proto::quic::params::params_t params;
					// Устанавливаем таймаут простоя соединения
					params.maxIdleTimeout = 30000;
					// Устанавливаем лимит данных соединения
					params.initialMaxData = 1048576;
					// Устанавливаем лимит числа однонаправленных потоков
					params.initialMaxStreamsUni = 100;
					// Устанавливаем предельный размер датаграммы приложения
					params.maxDatagramFrameSize = 1200;
					// Устанавливаем лимит числа двунаправленных потоков
					params.initialMaxStreamsBidi = 100;
					// Устанавливаем лимит данных однонаправленных потоков
					params.initialMaxStreamDataUni = 262144;
					// Устанавливаем лимит данных локальных двунаправленных потоков
					params.initialMaxStreamDataBidiLocal = 262144;
					// Устанавливаем лимит данных удалённых двунаправленных потоков
					params.initialMaxStreamDataBidiRemote = 262144;
					// Применяем транспортные параметры соединений прокси-сервера
					this->_proxy->params(params);
				// Если задан SOCKS5-прокси — создаём серверный фасад SOCKS5
				} else if(this->_socks5)
					// Создаём серверный фасад SOCKS5
					this->_socks = std::make_unique <server::socks5_t> (&this->_dns);
				// Иначе прокси-сервер работает без TLS
				else
					// Создаём серверный фасад HTTP-прокси
					this->_proxy = std::make_unique <server::http_proxy_t> (&this->_dns);
				// Активный серверный фасад прокси
				server_t * proxy = ((this->_socks != nullptr) ? static_cast <server_t *> (this->_socks.get()) : static_cast <server_t *> (this->_proxy.get()));
				// Создаём событие прокси-сервера на выбранном транспорте обмена
				proxy->init(event::family_t::IPV4, leg.exchangeSocket, leg.exchangeProtocol);
				// Если задан SOCKS5-прокси — устанавливаем транспорт его исходящих соединений
				if(this->_socks != nullptr)
					// Устанавливаем транспорт исходящих соединений прокси-сервера SOCKS5
					this->_socks->targetTransport(leg.targetSocket, leg.targetProtocol);
				// Иначе устанавливаем транспорт исходящих соединений HTTP-прокси
				else
					// Устанавливаем транспорт исходящих соединений прокси-сервера HTTP
					this->_proxy->targetTransport(leg.targetSocket, leg.targetProtocol);
				// Устанавливаем хост прокси-сервера на локальной петле
				proxy->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания прокси-сервера
				proxy->setPort(this->_proxyPort);
				// Если задана авторизация на HTTP-прокси — настраиваем её на прокси-сервере
				if((this->_proxy != nullptr) && (this->_scheme != proto::http::auth_t::type_t::NONE)){
					// Устанавливаем схему HTTP-авторизации прокси-сервера
					this->_proxy->scheme(this->_scheme, this->_hash);
					// Устанавливаем название сервера вызова Digest-авторизации
					this->_proxy->realm("proxy.local");
					// Регистрируем проверку пары логин/пароль тестового окружения
					this->_proxy->callbackCheckUser([](const string & user, const string & pass) noexcept -> bool { return ((user == "login") && (pass == "secret")); });
					// Регистрируем извлечение пароля DIGEST тестового окружения
					this->_proxy->callbackExtractPass([](const string & user) noexcept -> string { return (user == "login" ? string("secret") : string("")); });
					// Регистрируем проверку токена BEARER тестового окружения
					this->_proxy->callbackCheckToken([](const string & token) noexcept -> bool { return (token == "token"); });
				}
				// Регистрируем коллбэк изменения статуса прокси-сервера
				proxy->on <void (const event::status_t)> ("status", &ClientFacadeProxyHarness::proxyStatus, this, _1);
				// Если обмен ведётся с TLS к целевому хосту — клиент работает на контексте безопасности
				if(leg.tls){
					// Контекст безопасности клиента к целевому хосту
					const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
					// Отключаем проверку имени сервера в сертификате
					tls::coder::sni::validate(ctl, false);
					// Устанавливаем ALPN протокола клиенту
					tls::coder::alpn::set(ctl, {tls::coder::alpn_t{9, "http/1.1"}});
					// Создаём клиентский фасад WebSocket на контексте безопасности
					this->_client = std::make_unique <client::websocket_t> (tls::coder::io::transport(ctl));
				// Иначе клиент работает без TLS
				} else
					// Создаём клиентский фасад WebSocket
					this->_client = std::make_unique <client::websocket_t> ();
				// Создаём событие клиентского фасада
				this->_client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем версию HTTP транспорта клиентского фасада
				this->_client->version((streamTunnel ? proto::http::version_t::HTTP3 : proto::http::version_t::HTTP1_1));
				// Устанавливаем адрес целевого сервера на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт целевого сервера
				this->_client->setTargetPort(this->_originPort);
				// Устанавливаем путь цели запроса переключения протокола
				this->_client->path("/chat");
				// Формируем настройки прокси-клиента, создаваемого фасадом динамически
				client::websocket_t::proxy_t settings;
				// Указываем вид создаваемого прокси-клиента
				settings.type = (this->_socks5 ? client::websocket_t::proxy_t::type_t::SOCKS5 : client::websocket_t::proxy_t::type_t::HTTP);
				// Указываем адрес прокси-сервера
				settings.host = "127.0.0.1";
				// Указываем порт прокси-сервера
				settings.port = this->_proxyPort;
				// Указываем версию HTTP обмена с прокси-сервером
				settings.version = leg.version;
				// Указываем тип сокета обмена с прокси-сервером
				settings.exchange.socket = leg.exchangeSocket;
				// Указываем протокол обмена с прокси-сервером
				settings.exchange.protocol = leg.exchangeProtocol;
				// Указываем тип сокета транспорта целевого хоста туннеля
				settings.target.socket = leg.targetSocket;
				// Указываем протокол транспорта целевого хоста туннеля
				settings.target.protocol = leg.targetProtocol;
				// Если задана авторизация на прокси-сервере — передаём учётные данные прокси-клиенту
				if(this->_scheme != proto::http::auth_t::type_t::NONE){
					// Указываем схему авторизации на прокси-сервере
					settings.scheme = this->_scheme;
					// Указываем алгоритм хэширования схемы авторизации
					settings.hash = this->_hash;
					// Указываем логин авторизации на прокси-сервере
					settings.user = "login";
					// Указываем пароль авторизации на прокси-сервере
					settings.pass = (this->_wrongAuth ? string("wrong") : string("secret"));
					// Указываем токен доступа BEARER авторизации на прокси-сервере
					settings.token = (this->_wrongAuth ? string("wrong") : string("token"));
				}
				// Если обмен с прокси-сервером идёт по QUIC — прокси-клиенту нужен контекст безопасности
				if(leg.exchangeProtocol == event::protocol_t::QUIC){
					// Контекст безопасности клиента обмена с прокси-сервером
					const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::QUIC);
					// Устанавливаем ALPN протокола HTTP/3 клиенту обмена с прокси-сервером
					tls::coder::alpn::set(ctl, {tls::coder::alpn_t{0, "h3"}});
					// Отключаем проверку имени сервера в сертификате
					tls::coder::sni::validate(ctl, false);
					// Передаём транспортный контекст безопасности прокси-клиенту
					settings.ctl = tls::coder::io::transport(ctl);
				}
				// Подключаем клиентский фасад через прокси-сервер
				this->_client->proxy(settings);
				// Регистрируем коллбэк открытия сессии клиентским фасадом
				this->_client->on <void (const uint64_t)> ("open", &ClientFacadeProxyHarness::clientOpen, this, _1);
				// Регистрируем коллбэк отказа клиентского фасада
				this->_client->on <void (const uint16_t)> ("error", &ClientFacadeProxyHarness::clientError, this, _1);
				// Регистрируем коллбэк принятого клиентским фасадом сообщения
				this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &ClientFacadeProxyHarness::clientMessage, this, _1, _2, _3, _4);
					// Создаём событие уведомителя сторожевого таймаута
					this->_watchdog = this->_notifier.create();
					// Регистрируем отклик триггера уведомителя
					this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &ClientFacadeProxyHarness::watchdog, this, _1, _2);
				// Обещание завершения работы фонового потока цикла событий
				std::promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				std::future <void> waiter = finished.get_future();
				// Запускаем целевой сервер в фоновом потоке
				std::thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий целевого сервера
					this->_origin->start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
					// Октет сигнала сторожевого таймаута
					const uint8_t signal = 1;
					// Передаём остановку в поток цикла через уведомитель
					this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
					// Ожидаем завершения фонового потока
					waiter.wait_for(std::chrono::seconds(5));
				}
				// Дожидаемся завершения фонового потока
				if(worker.joinable())
					// Соединяем фоновый поток
					worker.join();
				// Выводим итоги прогона
				return this->_result;
			}
			/**
			 * @brief Метод выбора вида прокси-сервера
			 *
			 * @param socks5 признак использования SOCKS5-прокси вместо HTTP-прокси
			 *
			 */
			void socks5(const bool socks5) noexcept {
				// Запоминаем признак использования SOCKS5-прокси
				this->_socks5 = socks5;
			}
			/**
			 * @brief Метод включения закрытия соединения клиентским фасадом после эха
			 *
			 * @param closing признак закрытия соединения клиентским фасадом
			 *
			 */
			void closing(const bool closing) noexcept {
				// Запоминаем признак закрытия соединения клиентским фасадом
				this->_closing = closing;
			}
			/**
			 * @brief Метод установки авторизации на прокси-сервере
			 *
			 * @param scheme схема HTTP-авторизации на прокси-сервере
			 * @param hash   алгоритм хэширования HTTP-авторизации на прокси-сервере
			 * @param wrong  признак передачи неверных учётных данных авторизации
			 *
			 */
			void auth(const proto::http::auth_t::type_t scheme, const proto::http::auth_t::hash_t hash, const bool wrong) noexcept {
				// Запоминаем схему HTTP-авторизации на прокси-сервере
				this->_scheme = scheme;
				// Запоминаем алгоритм хэширования HTTP-авторизации на прокси-сервере
				this->_hash = hash;
				// Запоминаем признак передачи неверных учётных данных авторизации
				this->_wrongAuth = wrong;
			}
			/**
			 * @brief Метод получения признака полученного отказа клиентского фасада
			 *
			 * @return признак полученного отказа клиентского фасада
			 *
			 */
			bool refused() const noexcept {
				// Выводим признак полученного отказа клиентского фасада
				return this->_refused;
			}
			/**
			 * @brief Метод проверки отказа запуска обмена через прокси-сервер
			 *
			 * @details Обмен не запускается: фасад отказывает в создании прокси-клиента до всякой
			 *          работы с сетью, поэтому цепочка серверов не поднимается
			 *
			 * @param leg описание ноги обмена через прокси-сервер
			 * @return    признак полученного отказа клиентского фасада
			 *
			 */
			bool refuse(const proxyleg_t & leg) noexcept {
				// Сбрасываем признак полученного отказа клиентского фасада
				this->_refused = false;
				// Контекст безопасности клиента к целевому хосту
				const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
				// Отключаем проверку имени сервера в сертификате
				tls::coder::sni::validate(ctl, false);
				// Создаём клиентский фасад WebSocket на контексте безопасности
				this->_client = std::make_unique <client::websocket_t> (tls::coder::io::transport(ctl));
				// Создаём событие клиентского фасада
				this->_client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем адрес целевого сервера на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт целевого сервера
				this->_client->setTargetPort(this->_originPort);
				// Формируем настройки прокси-клиента, создаваемого фасадом динамически
				client::websocket_t::proxy_t settings;
				// Указываем вид создаваемого прокси-клиента
				settings.type = client::websocket_t::proxy_t::type_t::HTTP;
				// Указываем адрес прокси-сервера
				settings.host = "127.0.0.1";
				// Указываем порт прокси-сервера
				settings.port = this->_proxyPort;
				// Указываем версию HTTP обмена с прокси-сервером
				settings.version = leg.version;
				// Указываем тип сокета обмена с прокси-сервером
				settings.exchange.socket = leg.exchangeSocket;
				// Указываем протокол обмена с прокси-сервером
				settings.exchange.protocol = leg.exchangeProtocol;
				// Указываем тип сокета транспорта целевого хоста туннеля
				settings.target.socket = leg.targetSocket;
				// Указываем протокол транспорта целевого хоста туннеля
				settings.target.protocol = leg.targetProtocol;
				// Подключаем клиентский фасад через прокси-сервер
				this->_client->proxy(settings);
				// Регистрируем коллбэк отказа клиентского фасада
				this->_client->on <void (const uint16_t)> ("error", &ClientFacadeProxyHarness::clientRefused, this, _1);
				// Запускаем клиентский фасад
				this->_client->start();
				// Останавливаем событие клиентского фасада
				this->_client->stop();
				// Выводим признак полученного отказа клиентского фасада
				return this->_refused;
			}
			/**
			 * @brief Конструктор класса "ClientFacadeProxyHarness"
			 *
			 */
			explicit ClientFacadeProxyHarness() noexcept : _notifier(), _watchdog(0), _result(), _refused(false), _socks5(false), _closing(false), _wrongAuth(false), _originPort(pickTestPort(24700)), _proxyPort(pickTestPort(24800)), _scheme(proto::http::auth_t::type_t::NONE), _hash(proto::http::auth_t::hash_t::MD5), _dns(event::family_t::IPV4), _origin(), _proxy(), _socks(), _client() {}
	};
};

/**
 * @brief Метод проверки сквозного обмена клиентского фасада через прокси-сервер по TCP
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeProxyOverTcp){
	// Создаём интеграционное окружение клиентского фасада через прокси-сервер
	ClientFacadeProxyHarness harness;
	// Описание ноги обмена HTTP/1.1 к прокси-серверу по TCP
	const proxyleg_t leg = {false, event::type_t::STREAM, event::protocol_t::TCP, event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1};
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(leg, 8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию через туннель прокси
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиент принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки сквозного обмена клиентского фасада через прокси-сервер с TLS к целевому хосту
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeProxyTlsToTarget){
	// Создаём интеграционное окружение клиентского фасада через прокси-сервер
	ClientFacadeProxyHarness harness;
	// Описание ноги обмена HTTP/1.1 к прокси-серверу по TCP с TLS к целевому хосту
	const proxyleg_t leg = {true, event::type_t::STREAM, event::protocol_t::TCP, event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1};
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(leg, 8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию через туннель прокси
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиент принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки сквозного обмена клиентского фасада через прокси-сервер по HTTP/2
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeProxyOverH2){
	// Создаём интеграционное окружение клиентского фасада через прокси-сервер
	ClientFacadeProxyHarness harness;
	// Описание ноги обмена HTTP/2 к прокси-серверу по TCP
	const proxyleg_t leg = {false, event::type_t::STREAM, event::protocol_t::TCP, event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2};
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(leg, 8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию через туннель прокси
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиент принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки сквозного обмена клиентского фасада через прокси-сервер по QUIC
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeProxyOverQuic){
	// Создаём интеграционное окружение клиентского фасада через прокси-сервер
	ClientFacadeProxyHarness harness;
	// Описание ноги обмена HTTP/3 к прокси-серверу по QUIC
	const proxyleg_t leg = {false, event::type_t::STREAM, event::protocol_t::TCP, event::type_t::DATAGRAM, event::protocol_t::QUIC, proto::http::version_t::HTTP3};
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(leg, 8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию через туннель прокси
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиент принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
/**
 * @brief Метод проверки сквозного обмена клиентского фасада через прокси-сервер по SCTP
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeProxyOverSctp){
	// Создаём интеграционное окружение клиентского фасада через прокси-сервер
	ClientFacadeProxyHarness harness;
	// Описание ноги обмена HTTP/1.1 к прокси-серверу по SCTP SOCK_STREAM
	const proxyleg_t leg = {false, event::type_t::STREAM, event::protocol_t::TCP, event::type_t::STREAM, event::protocol_t::SCTP, proto::http::version_t::HTTP1_1};
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(leg, 8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию через туннель прокси
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиент принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки сквозного обмена клиентского фасада к целевому хосту через потоковый туннель
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeProxyStreamTunnel){
	// Создаём интеграционное окружение клиентского фасада через прокси-сервер
	ClientFacadeProxyHarness harness;
	// Описание ноги обмена HTTP/3 к целевому хосту через потоковый туннель прокси-сервера
	const proxyleg_t leg = {false, event::type_t::SEQPACKET, event::protocol_t::SCTP, event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1};
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(leg, 8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию через туннель прокси
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиент принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}
#endif

/**
 * @brief Метод проверки сквозного обмена клиентского фасада через прокси-сервер SOCKS5
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeProxyOverSocks5){
	// Создаём интеграционное окружение клиентского фасада через прокси-сервер
	ClientFacadeProxyHarness harness;
	// Включаем прокси-сервер SOCKS5 вместо HTTP-прокси
	harness.socks5(true);
	// Описание ноги обмена через прокси-сервер SOCKS5 по TCP
	const proxyleg_t leg = {false, event::type_t::STREAM, event::protocol_t::TCP, event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1};
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(leg, 8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию через туннель прокси
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиент принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки сквозного обмена клиентского фасада через прокси-сервер с авторизацией BASIC
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeProxyAuthBasic){
	// Создаём интеграционное окружение клиентского фасада через прокси-сервер
	ClientFacadeProxyHarness harness;
	// Включаем авторизацию BASIC на прокси-сервере с верными учётными данными
	harness.auth(proto::http::auth_t::type_t::BASIC, proto::http::auth_t::hash_t::MD5, false);
	// Описание ноги обмена HTTP/1.1 к прокси-серверу по TCP
	const proxyleg_t leg = {false, event::type_t::STREAM, event::protocol_t::TCP, event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1};
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(leg, 8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию через туннель прокси
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиент принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки отказа клиентского фасада при неверных учётных данных авторизации BASIC
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeProxyAuthBasicWrong){
	// Создаём интеграционное окружение клиентского фасада через прокси-сервер
	ClientFacadeProxyHarness harness;
	// Включаем авторизацию BASIC на прокси-сервере с неверными учётными данными
	harness.auth(proto::http::auth_t::type_t::BASIC, proto::http::auth_t::hash_t::MD5, true);
	// Описание ноги обмена HTTP/1.1 к прокси-серверу по TCP
	const proxyleg_t leg = {false, event::type_t::STREAM, event::protocol_t::TCP, event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1};
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(leg, 8000);
	// Проверяем что клиентский фасад не открыл сессию через туннель прокси
	ASSERT_FALSE(result.upgraded);
	// Проверяем что клиент не принял эхо сообщения
	ASSERT_FALSE(result.echoed);
}

/**
 * @brief Метод проверки сквозного обмена клиентского фасада через прокси-сервер с авторизацией DIGEST
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeProxyAuthDigest){
	// Создаём интеграционное окружение клиентского фасада через прокси-сервер
	ClientFacadeProxyHarness harness;
	// Включаем авторизацию DIGEST на прокси-сервере с верными учётными данными
	harness.auth(proto::http::auth_t::type_t::DIGEST, proto::http::auth_t::hash_t::SHA256, false);
	// Описание ноги обмена HTTP/1.1 к прокси-серверу по TCP
	const proxyleg_t leg = {false, event::type_t::STREAM, event::protocol_t::TCP, event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1};
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(leg, 8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию через туннель прокси
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиент принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки сквозного обмена клиентского фасада через прокси-сервер с авторизацией BEARER
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeProxyAuthBearer){
	// Создаём интеграционное окружение клиентского фасада через прокси-сервер
	ClientFacadeProxyHarness harness;
	// Включаем авторизацию BEARER на прокси-сервере с верным токеном доступа
	harness.auth(proto::http::auth_t::type_t::BEARER, proto::http::auth_t::hash_t::MD5, false);
	// Описание ноги обмена HTTP/1.1 к прокси-серверу по TCP
	const proxyleg_t leg = {false, event::type_t::STREAM, event::protocol_t::TCP, event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1};
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(leg, 8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию через туннель прокси
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиент принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки закрытия соединения клиентским фасадом через прокси-сервер
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeProxyClose){
	// Создаём интеграционное окружение клиентского фасада через прокси-сервер
	ClientFacadeProxyHarness harness;
	// Включаем закрытие соединения клиентским фасадом после принятого эха
	harness.closing(true);
	// Описание ноги обмена HTTP/1.1 к прокси-серверу по TCP
	const proxyleg_t leg = {false, event::type_t::STREAM, event::protocol_t::TCP, event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1};
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(leg, 8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию через туннель прокси
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиент принял эхо сообщения
	ASSERT_TRUE(result.echoed);
}

/**
 * @brief Метод проверки отказа клиентского фасада от TLS к целевому хосту в потоковом туннеле
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeProxyRefusesTlsStreamTunnel){
	// Создаём интеграционное окружение клиентского фасада через прокси-сервер
	ClientFacadeProxyHarness harness;
	// Описание ноги обмена с TLS к целевому хосту через потоковый туннель цели QUIC
	const proxyleg_t leg = {true, event::type_t::DATAGRAM, event::protocol_t::QUIC, event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1};
	// Проверяем что клиентский фасад отказал в запуске обмена
	ASSERT_TRUE(harness.refuse(leg));
}

/**
 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
/**
 * @brief Метод проверки отказа клиентского фасада от TLS к целевому хосту в туннеле SCTP SEQPACKET
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeProxyRefusesTlsSctpTunnel){
	// Создаём интеграционное окружение клиентского фасада через прокси-сервер
	ClientFacadeProxyHarness harness;
	// Описание ноги обмена с TLS к целевому хосту через потоковый туннель цели SCTP SOCK_SEQPACKET
	const proxyleg_t leg = {true, event::type_t::SEQPACKET, event::protocol_t::SCTP, event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1};
	// Проверяем что клиентский фасад отказал в запуске обмена
	ASSERT_TRUE(harness.refuse(leg));
}
#endif

/**
 * @brief Внутренние средства интеграционного окружения сборки кадров WebSocket на границе чтения
 *
 */
namespace {
	/**
	 * @brief Класс интеграционного окружения сборки кадров на границе чтения
	 *
	 * @details Сервер отвечает на рукопожатие, а затем сырыми октетами отправляет кадры
	 *          отдельными порциями с паузой между ними: первый кадр пересекает границу чтения,
	 *          второй и третий приходят одним чтением, четвёртый — отдельным
	 *
	 */
	class ClientFacadeFragmentHarness {
		private:
			// Признак нарушения размера, содержимого или порядка принятых сообщений
			bool _broken;
			// Признак запущенной отправки октетов сервером
			bool _started;
		private:
			// Стадия отправки октетов сервером
			uint8_t _stage;
			// Порт прослушивания сервера
			uint16_t _port;
		private:
			// Идентификатор события подключения сервера
			event::id_t _cid;
			// Идентификатор события уведомителя сторожевого таймаута
			event::id_t _watchdog;
		private:
			// Итоги прогона
			result_t _result;
		private:
			// Таймер паузы между порциями октетов
			unit::timer_t _timer;
			// Уведомитель сторожевого таймаута
			unit::notifier_t _notifier;
		private:
			// Список принятых клиентом сообщений
			std::vector <std::string> _received;
		private:
			// Серверный фасад WebSocket
			std::unique_ptr <server::websocket_t> _server;
			// Клиентский фасад WebSocket
			std::unique_ptr <client::websocket_t> _client;
		private:
			/**
			 * @brief Метод завершения обмена
			 *
			 */
			void finish() noexcept {
				// Снимаем таймер паузы между порциями
				this->_timer.clear();
				// Останавливаем событие клиента
				this->_client->stop();
				// Будим цикл событий сервера для возврата из start
				this->_server->stop();
			}
			/**
			 * @brief Метод обработки изменения статуса сервера
			 *
			 * @param status статус состояния
			 *
			 */
			void serverStatus(const event::status_t status) noexcept {
				// Если сервер запущен
				if(status == event::status_t::LAUNCHED){
					// Начинаем прослушивание подключений
					this->_server->listen(100);
					// Поднимаем клиента в том же потоке цикла
					this->_client->start();
				}
			}
			/**
			 * @brief Метод отправки очередной порции сырых октетов клиенту
			 *
			 */
			void sendPiece() noexcept {
				// Полезная нагрузка первого кадра
				const std::string big(1000, 'A');
				// Заголовок первого кадра: текстовый кадр с длиной 1000
				const uint8_t head[4] = {0x81, 0x7E, 0x03, 0xE8};
				// Второй кадр: текстовое сообщение
				const uint8_t tail[6] = {0x81, 0x04, 't', 'a', 'i', 'l'};
				// Третий кадр: текстовое сообщение
				const uint8_t end[5] = {0x81, 0x03, 'e', 'n', 'd'};
				// Четвёртый кадр: текстовое сообщение
				const uint8_t done[6] = {0x81, 0x04, 'd', 'o', 'n', 'e'};
				// Отправляемая порция октетов
				std::string piece;
				// Если отправляется заголовок первого кадра
				if(this->_stage == 0)
					// Заполняем порцию заголовком первого кадра
					piece.assign(reinterpret_cast <const char *> (head), sizeof(head));
				// Если отправляется остаток первого кадра с двумя следующими кадрами
				else if(this->_stage == 1) {
					// Дописываем полезную нагрузку первого кадра
					piece.assign(big);
					// Дописываем второй кадр
					piece.append(reinterpret_cast <const char *> (tail), sizeof(tail));
					// Дописываем третий кадр
					piece.append(reinterpret_cast <const char *> (end), sizeof(end));
				// Если отправляется четвёртый кадр
				} else
					// Заполняем порцию четвёртым кадром
					piece.assign(reinterpret_cast <const char *> (done), sizeof(done));
				// Отправляем порцию октетов сырым транспортом сервера
				this->_server->send(this->_cid, piece.data(), piece.size());
				// Сдвигаем стадию отправки октетов
				this->_stage++;
				// Если остались неотправленные порции - заводим паузу перед следующей
				if(this->_stage < 3){
					// Создаём таймер паузы между порциями
					const event::id_t tid = this->_timer.timeout(100);
					// Если таймер создан - назначаем обработчик
					if(tid > 0)
						// Назначаем обработчик срабатывания таймера
						this->_timer.on <void (const event::id_t)> (tid, &ClientFacadeFragmentHarness::timerFired, this, _1);
				}
			}
			/**
			 * @brief Метод обработки срабатывания таймера паузы между порциями
			 *
			 * @param tid идентификатор таймера
			 *
			 */
			void timerFired([[maybe_unused]] const event::id_t tid) noexcept {
				// Отправляем очередную порцию октетов
				this->sendPiece();
			}
			/**
			 * @brief Метод обработки открытия сессии клиентским фасадом
			 *
			 * @param sid идентификатор потока
			 *
			 */
			void clientOpen([[maybe_unused]] const uint64_t sid) noexcept {
				// Помечаем переключение протокола выполненным
				this->_result.upgraded = true;
				// Отправляем серверу сообщение запуска раздачи кадров
				this->_client->sendMessage("start", 5, true);
			}
			/**
			 * @brief Метод обработки принятого сервером сообщения
			 *
			 * @param cid  идентификатор события соединения
			 * @param sid  идентификатор потока
			 * @param data буфер данных сообщения
			 * @param size размер буфера данных сообщения
			 * @param text признак текстового сообщения
			 *
			 */
			void serverMessage(const event::id_t cid, [[maybe_unused]] const uint64_t sid, [[maybe_unused]] const uint8_t * data, [[maybe_unused]] const size_t size, [[maybe_unused]] const bool text) noexcept {
				// Если раздача кадров уже запущена - повторно её не запускаем
				if(this->_started)
					// Завершаем обработку без повторного запуска
					return;
				// Помечаем запуск раздачи кадров
				this->_started = true;
				// Запоминаем идентификатор события подключения
				this->_cid = cid;
				// Отправляем первую порцию октетов
				this->sendPiece();
			}
			/**
			 * @brief Метод обработки принятого клиентским фасадом сообщения
			 *
			 * @param sid  идентификатор потока
			 * @param data буфер данных сообщения
			 * @param size размер буфера данных сообщения
			 * @param text признак текстового сообщения
			 *
			 */
			void clientMessage([[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size, [[maybe_unused]] const bool text) noexcept {
				// Собираем текст принятого сообщения
				const std::string message(reinterpret_cast <const char *> (data), size);
				// Запоминаем принятое сообщение
				this->_received.push_back(message);
				// Если приняты не все сообщения — обмен продолжаем
				if(this->_received.size() < 4)
					// Завершаем обработку до приёма остальных сообщений
					return;
				// Ожидаемое первое сообщение
				const std::string big(1000, 'A');
				// Сверяем первое принятое сообщение
				if(this->_received[0] != big)
					// Помечаем нарушение содержимого принятого сообщения
					this->_broken = true;
				// Сверяем второе принятое сообщение
				if(this->_received[1] != "tail")
					// Помечаем нарушение содержимого принятого сообщения
					this->_broken = true;
				// Сверяем третье принятое сообщение
				if(this->_received[2] != "end")
					// Помечаем нарушение содержимого принятого сообщения
					this->_broken = true;
				// Сверяем четвёртое принятое сообщение
				if(this->_received[3] != "done")
					// Помечаем нарушение содержимого принятого сообщения
					this->_broken = true;
				// Помечаем приём всех сообщений без потерь и дублей
				this->_result.echoed = !this->_broken;
				// Завершаем обмен
				this->finish();
			}
			/**
			 * @brief Метод обработки отказа клиентского фасада
			 *
			 * @param code код отказа
			 *
			 */
			void clientError([[maybe_unused]] const uint16_t code) noexcept {
				// Завершаем обмен
				this->finish();
			}
		private:
			/**
			 * @brief Метод обработки триггера сторожевого таймаута
			 *
			 * @param eid  идентификатор события уведомителя
			 * @param size размер принятого сигнала
			 *
			 */
			void watchdog([[maybe_unused]] const event::id_t eid, [[maybe_unused]] const size_t size) noexcept {
				// Помечаем прерывание прогона сторожевым таймаутом
				this->_result.timedOut = true;
				// Останавливаем событие клиента
				this->_client->stop();
				// Будим цикл событий сервера
				this->_server->stop();
			}
		public:
			/**
			 * @brief Метод выполнения прогона
			 *
			 * @param timeout сторожевой таймаут в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t execute(const uint32_t timeout) noexcept {
				// Выбираем свободный порт прослушивания
				this->_port = pickTestPort(24900);
				// Создаём серверный фасад поверх потокового транспорта
				this->_server = std::make_unique <server::websocket_t> ();
				// Создаём клиентский фасад поверх потокового транспорта
				this->_client = std::make_unique <client::websocket_t> ();
				// Создаём событие сервера потокового транспорта TCP
				this->_server->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем хост сервера на локальной петле
				this->_server->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания сервера
				this->_server->setPort(this->_port);
				// Регистрируем коллбэк изменения статуса сервера
				this->_server->on <void (const event::status_t)> ("status", &ClientFacadeFragmentHarness::serverStatus, this, _1);
				// Регистрируем коллбэк принятого сервером сообщения
				this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &ClientFacadeFragmentHarness::serverMessage, this, _1, _2, _3, _4, _5);
				// Создаём событие клиента потокового транспорта TCP
				this->_client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем опции клиента для неблокирующего обмена в одном потоке цикла
				this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес сервера на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт сервера
				this->_client->setTargetPort(this->_port);
				// Устанавливаем путь цели запроса переключения протокола
				this->_client->path("/chat");
				// Регистрируем коллбэк открытия сессии клиентским фасадом
				this->_client->on <void (const uint64_t)> ("open", &ClientFacadeFragmentHarness::clientOpen, this, _1);
				// Регистрируем коллбэк отказа клиентского фасада
				this->_client->on <void (const uint16_t)> ("error", &ClientFacadeFragmentHarness::clientError, this, _1);
				// Регистрируем коллбэк принятого клиентским фасадом сообщения
				this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &ClientFacadeFragmentHarness::clientMessage, this, _1, _2, _3, _4);
					// Создаём событие уведомителя сторожевого таймаута
					this->_watchdog = this->_notifier.create();
					// Регистрируем отклик триггера уведомителя
					this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &ClientFacadeFragmentHarness::watchdog, this, _1, _2);
				// Обещание завершения работы фонового потока цикла событий
				std::promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				std::future <void> waiter = finished.get_future();
				// Запускаем сервер-лаунчер в фоновом потоке
				std::thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий сервера
					this->_server->start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
					// Октет сигнала сторожевого таймаута
					const uint8_t signal = 1;
					// Передаём остановку в поток цикла через уведомитель
					this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
					// Ожидаем завершения фонового потока
					waiter.wait_for(std::chrono::seconds(5));
				}
				// Дожидаемся завершения фонового потока
				if(worker.joinable())
					// Соединяем фоновый поток
					worker.join();
				// Выводим итоги прогона
				return this->_result;
			}
			/**
			 * @brief Метод получения признака нарушения принятых сообщений
			 *
			 * @return признак нарушения размера, содержимого или порядка принятых сообщений
			 *
			 */
			bool broken() const noexcept {
				// Выводим признак нарушения принятых сообщений
				return this->_broken;
			}
			/**
			 * @brief Конструктор класса "ClientFacadeFragmentHarness"
			 *
			 */
			explicit ClientFacadeFragmentHarness() noexcept :
			 _broken(false), _started(false),
			 _stage(0), _port(0), _cid(0), _watchdog(0) {}
	};
};

/**
 * @brief Метод проверки сборки кадра WebSocket, пересекающего границу чтения
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeFrameSplitAcrossReads){
	// Создаём интеграционное окружение сборки кадров на границе чтения
	ClientFacadeFragmentHarness harness;
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что оба сообщения приняты без потерь и дублей
	ASSERT_TRUE(result.echoed);
	// Проверяем что нарушений содержимого принятых сообщений нет
	ASSERT_FALSE(harness.broken());
}

/**
 * @brief Внутренние средства интеграционного окружения permessage-deflate с переиспользованием контекста
 *
 */
namespace {
	/**
	 * @brief Класс интеграционного окружения permessage-deflate с переиспользованием контекста
	 *
	 * @details Сервер отправляет первое несжимаемое двоичное сообщение и серию похожих текстовых
	 *          сообщений потока сделок: при переиспользовании контекста кадры несут только изменения
	 *
	 */
	class ClientFacadeDeflateHarness {
		private:
			// Уведомитель сторожевого таймаута
			unit::notifier_t _notifier;
			// Идентификатор события уведомителя сторожевого таймаута
			event::id_t _watchdog;
			// Серверный фасад WebSocket
			std::unique_ptr <server::websocket_t> _server;
			// Клиентский фасад WebSocket
			std::unique_ptr <client::websocket_t> _client;
			// Порт прослушивания сервера
			uint16_t _port;
			// Итоги прогона
			result_t _result;
			// Признак нарушения содержимого или порядка принятых сообщений
			bool _broken;
			// Признак отправленной сервером серии сообщений
			bool _burst;
			// Число принятых клиентом сообщений
			size_t _received;
			// Ожидаемые сообщения обмена
			std::vector <std::string> _expected;
		private:
			/**
			 * @brief Метод завершения обмена
			 *
			 */
			void finish() noexcept {
				// Останавливаем событие клиента
				this->_client->stop();
				// Будим цикл событий сервера для возврата из start
				this->_server->stop();
			}
			/**
			 * @brief Метод обработки изменения статуса сервера
			 *
			 * @param status статус состояния
			 *
			 */
			void serverStatus(const event::status_t status) noexcept {
				// Если сервер запущен
				if(status == event::status_t::LAUNCHED){
					// Начинаем прослушивание подключений
					this->_server->listen(100);
					// Поднимаем клиента в том же потоке цикла
					this->_client->start();
				}
			}
			/**
			 * @brief Метод обработки принятого сервером сообщения
			 *
			 * @param cid  идентификатор события соединения
			 * @param sid  идентификатор потока
			 * @param data буфер данных сообщения
			 * @param size размер буфера данных сообщения
			 * @param text признак текстового сообщения
			 *
			 */
			void serverMessage(const event::id_t cid, [[maybe_unused]] const uint64_t sid, [[maybe_unused]] const uint8_t * data, [[maybe_unused]] const size_t size, [[maybe_unused]] const bool text) noexcept {
				// Если серия уже отправлена — повторно её не отправляем
				if(this->_burst)
					// Завершаем обработку без повторной отправки серии
					return;
				// Помечаем серию отправленной
				this->_burst = true;
				/**
				 * Отправляем серию сообщений с переиспользованием контекста сжатия
				 */
				for(size_t index = 0; index < this->_expected.size(); index++)
					// Отправляем очередное сообщение серии: крупное двоичное, остальные текстовые
					this->_server->sendMessage(cid, reinterpret_cast <const uint8_t *> (this->_expected[index].data()), this->_expected[index].size(), (index > 0));
			}
			/**
			 * @brief Метод обработки открытия сессии клиентским фасадом
			 *
			 * @param sid идентификатор потока
			 *
			 */
			void clientOpen([[maybe_unused]] const uint64_t sid) noexcept {
				// Помечаем переключение протокола выполненным
				this->_result.upgraded = true;
				// Отправляем серверу сообщение запуска серии
				this->_client->sendMessage("start", 5, true);
			}
			/**
			 * @brief Метод обработки принятого клиентским фасадом сообщения
			 *
			 * @param sid  идентификатор потока
			 * @param data буфер данных сообщения
			 * @param size размер буфера данных сообщения
			 * @param text признак текстового сообщения
			 *
			 */
			void clientMessage([[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size, [[maybe_unused]] const bool text) noexcept {
				// Собираем принятое сообщение
				const std::string message(reinterpret_cast <const char *> (data), size);
				// Порядковый номер принятого сообщения
				const size_t index = this->_received++;
				// Если принято сообщение сверх серии — помечаем нарушение порядка
				if(index >= this->_expected.size())
					// Помечаем нарушение порядка принятых сообщений
					this->_broken = true;
				// Иначе сверяем содержимое принятого сообщения
				else if(message != this->_expected[index])
					// Помечаем нарушение содержимого принятого сообщения
					this->_broken = true;
				// Если серия принята не полностью — обмен продолжаем
				if(this->_received < this->_expected.size())
					// Завершаем обработку до приёма остальных сообщений
					return;
				// Помечаем приём всей серии без потерь и нарушений порядка
				this->_result.echoed = !this->_broken;
				// Завершаем обмен
				this->finish();
			}
			/**
			 * @brief Метод обработки отказа клиентского фасада
			 *
			 * @param code код отказа
			 *
			 */
			void clientError([[maybe_unused]] const uint16_t code) noexcept {
				// Завершаем обмен
				this->finish();
			}
		private:
			/**
			 * @brief Метод обработки триггера сторожевого таймаута
			 *
			 * @param eid  идентификатор события уведомителя
			 * @param size размер принятого сигнала
			 *
			 */
			void watchdog([[maybe_unused]] const event::id_t eid, [[maybe_unused]] const size_t size) noexcept {
				// Помечаем прерывание прогона сторожевым таймаутом
				this->_result.timedOut = true;
				// Останавливаем событие клиента
				this->_client->stop();
				// Будим цикл событий сервера
				this->_server->stop();
			}
		public:
			/**
			 * @brief Метод выполнения прогона
			 *
			 * @param timeout сторожевой таймаут в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t execute(const uint32_t timeout) noexcept {
				// Выбираем свободный порт прослушивания
				this->_port = pickTestPort(24950);
				// Создаём серверный фасад поверх потокового транспорта
				this->_server = std::make_unique <server::websocket_t> ();
				// Создаём клиентский фасад поверх потока
				this->_client = std::make_unique <client::websocket_t> ();
				// Включаем расширение permessage-deflate серверного фасада
				this->_server->permessageDeflate(true);
				// Включаем переиспользование контекста кодирования серверного фасада
				this->_server->takeover(compressor::event_t::ENCODE, true);
				// Включаем переиспользование контекста декодирования серверного фасада
				this->_server->takeover(compressor::event_t::DECODE, true);
				// Включаем расширение permessage-deflate клиентского фасада
				this->_client->permessageDeflate(true);
				// Включаем переиспользование контекста кодирования клиентского фасада
				this->_client->takeover(compressor::event_t::ENCODE, true);
				// Включаем переиспользование контекста декодирования клиентского фасада
				this->_client->takeover(compressor::event_t::DECODE, true);
				// Создаём событие сервера потокового транспорта TCP
				this->_server->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем хост сервера на локальной петле
				this->_server->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания сервера
				this->_server->setPort(this->_port);
				// Регистрируем коллбэк изменения статуса сервера
				this->_server->on <void (const event::status_t)> ("status", &ClientFacadeDeflateHarness::serverStatus, this, _1);
				// Регистрируем коллбэк принятого сервером сообщения
				this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &ClientFacadeDeflateHarness::serverMessage, this, _1, _2, _3, _4, _5);
				// Создаём событие клиента потокового транспорта TCP
				this->_client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем опции клиента для неблокирующего обмена в одном потоке цикла
				this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес сервера на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт сервера
				this->_client->setTargetPort(this->_port);
				// Устанавливаем путь цели запроса переключения протокола
				this->_client->path("/chat");
				// Регистрируем коллбэк открытия сессии клиентским фасадом
				this->_client->on <void (const uint64_t)> ("open", &ClientFacadeDeflateHarness::clientOpen, this, _1);
				// Регистрируем коллбэк отказа клиентского фасада
				this->_client->on <void (const uint16_t)> ("error", &ClientFacadeDeflateHarness::clientError, this, _1);
				// Регистрируем коллбэк принятого клиентским фасадом сообщения
				this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &ClientFacadeDeflateHarness::clientMessage, this, _1, _2, _3, _4);
					// Создаём событие уведомителя сторожевого таймаута
					this->_watchdog = this->_notifier.create();
					// Регистрируем отклик триггера уведомителя
					this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &ClientFacadeDeflateHarness::watchdog, this, _1, _2);
				// Обещание завершения работы фонового потока цикла событий
				std::promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				std::future <void> waiter = finished.get_future();
				// Запускаем сервер-лаунчер в фоновом потоке
				std::thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий сервера
					this->_server->start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
					// Октет сигнала сторожевого таймаута
					const uint8_t signal = 1;
					// Передаём остановку в поток цикла через уведомитель
					this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
					// Ожидаем завершения фонового потока
					waiter.wait_for(std::chrono::seconds(5));
				}
				// Дожидаемся завершения фонового потока
				if(worker.joinable())
					// Соединяем фоновый поток
					worker.join();
				// Выводим итоги прогона
				return this->_result;
			}
			/**
			 * @brief Метод получения признака нарушения принятых сообщений
			 *
			 * @return признак нарушения содержимого или порядка принятых сообщений
			 *
			 */
			bool broken() const noexcept {
				// Выводим признак нарушения принятых сообщений
				return this->_broken;
			}
			/**
			 * @brief Конструктор класса "ClientFacadeDeflateHarness"
			 *
			 */
			explicit ClientFacadeDeflateHarness() noexcept : _notifier(), _watchdog(0), _server(), _client(), _port(0), _result(), _broken(false), _burst(false), _received(0), _expected() {
				// Первое сообщение: крупная несжимаемая двоичная нагрузка
				std::string big(262144, 'A');
				// Состояние генератора псевдослучайных октетов
				uint32_t seed = 20261215;
				/**
				 * Заполняем нагрузку псевдослучайными октетами
				 */
				for(size_t index = 0; index < big.size(); index++){
					// Обновляем состояние генератора псевдослучайных чисел
					seed = (seed * 1103515245u + 12345u);
					// Записываем очередной октет нагрузки
					big[index] = static_cast <char> ((seed >> 16) & 0xFF);
				}
				// Добавляем первое сообщение в ожидаемые
				this->_expected.push_back(big);
				/**
				 * Формируем серию похожих сообщений потока сделок
				 */
				for(size_t index = 0; index < 20; index++){
					// Формируем очередное сообщение потока сделок
					const std::string message = (
						"{\"stream\":\"btcusdt@aggTrade\",\"data\":{\"e\":\"aggTrade\",\"E\":" +
						std::to_string(1797338909166 + index) + ",\"s\":\"BTCUSDT\",\"a\":" +
						std::to_string(4168302855 + index) + ",\"p\":\"45846.56000000\",\"q\":\"0.00072000\"}}"
					);
					// Добавляем очередное сообщение в ожидаемые
					this->_expected.push_back(message);
				}
			}
	};
};

/**
 * @brief Метод проверки permessage-deflate с переиспользованием контекста на потоке сообщений
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeDeflateTakeoverStream){
	// Создаём интеграционное окружение permessage-deflate с переиспользованием контекста
	ClientFacadeDeflateHarness harness;
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(20000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что вся серия принята без потерь и нарушений порядка
	ASSERT_TRUE(result.echoed);
	// Проверяем что нарушений содержимого принятых сообщений нет
	ASSERT_FALSE(harness.broken());
}

/**
 * @brief Внутренние средства интеграционного окружения крупных сообщений WebSocket
 *
 */
namespace {
	/**
	 * @brief Класс интеграционного окружения крупных сообщений WebSocket (клиент ↔ сервер)
	 *
	 * @details Крупное сообщение заведомо больше октетов, которые транспорт принимает за одну
	 *          отправку, поэтому фронты обязаны досылать остаток по готовности соединения
	 *
	 */
	class ClientFacadeLargeHarness {
		private:
			// Уведомитель сторожевого таймаута
			unit::notifier_t _notifier;
			// Идентификатор события уведомителя сторожевого таймаута
			event::id_t _watchdog;
			// Серверный фасад WebSocket
			std::unique_ptr <server::websocket_t> _server;
			// Клиентский фасад WebSocket
			std::unique_ptr <client::websocket_t> _client;
			// Порт прослушивания сервера
			uint16_t _port;
			// Итоги прогона
			result_t _result;
			// Признак нарушения содержимого принятого сообщения
			bool _broken;
			// Признак отправленного сервером ответа
			bool _answered;
			// Тип сокета транспорта прогона
			event::type_t _type;
			// Протокол транспорта прогона
			event::protocol_t _protocol;
			// Версия HTTP транспорта прогона
			proto::http::version_t _version;
			// Полезная нагрузка крупного сообщения
			std::string _big;
			// Тестовое окружение транспортной безопасности QUIC
			QuicSecurity * _security;
		private:
			/**
			 * @brief Метод формирования транспортных параметров QUIC
			 *
			 * @return транспортные параметры соединения
			 *
			 */
			awh::proto::quic::params::params_t makeParams() const noexcept {
				// Локальные транспортные параметры соединения
				awh::proto::quic::params::params_t params;
				// Устанавливаем таймаут простоя соединения
				params.maxIdleTimeout = 30000;
				// Устанавливаем лимит данных соединения
				params.initialMaxData = 1048576;
				// Устанавливаем лимит данных локальных двунаправленных потоков
				params.initialMaxStreamDataBidiLocal = 262144;
				// Устанавливаем лимит данных удалённых двунаправленных потоков
				params.initialMaxStreamDataBidiRemote = 262144;
				// Устанавливаем лимит данных однонаправленных потоков
				params.initialMaxStreamDataUni = 262144;
				// Устанавливаем лимит числа двунаправленных потоков
				params.initialMaxStreamsBidi = 100;
				// Устанавливаем лимит числа однонаправленных потоков
				params.initialMaxStreamsUni = 100;
				// Устанавливаем предельный размер датаграммы приложения
				params.maxDatagramFrameSize = 1200;
				// Выводим сформированные параметры
				return params;
			}
			/**
			 * @brief Метод завершения обмена
			 *
			 */
			void finish() noexcept {
				// Останавливаем событие клиента
				this->_client->stop();
				// Будим цикл событий сервера для возврата из start
				this->_server->stop();
			}
			/**
			 * @brief Метод обработки изменения статуса сервера
			 *
			 * @param status статус состояния
			 *
			 */
			void serverStatus(const event::status_t status) noexcept {
				// Если сервер запущен
				if(status == event::status_t::LAUNCHED){
					// Начинаем прослушивание подключений
					this->_server->listen(100);
					// Поднимаем клиента в том же потоке цикла
					this->_client->start();
				}
			}
			/**
			 * @brief Метод обработки принятого сервером сообщения
			 *
			 * @param cid  идентификатор события соединения
			 * @param sid  идентификатор потока
			 * @param data буфер данных сообщения
			 * @param size размер буфера данных сообщения
			 * @param text признак текстового сообщения
			 *
			 */
			void serverMessage(const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, [[maybe_unused]] const bool text) noexcept {
				// Собираем принятое сообщение
				const std::string message(reinterpret_cast <const char *> (data), size);
				// Сверяем размер и содержимое крупного сообщения клиента
				if((message.size() != this->_big.size()) || (message != this->_big))
					// Помечаем нарушение содержимого принятого сообщения
					this->_broken = true;
				// Если ответ уже отправлен — повторно его не отправляем
				if(this->_answered)
					// Завершаем обработку без повторной отправки ответа
					return;
				// Помечаем ответ отправленным
				this->_answered = true;
				// Если транспорт мультиплексированный — ответ отправляется потоку
				if((this->_version == proto::http::version_t::HTTP2) || (this->_version == proto::http::version_t::HTTP3))
					// Отправляем крупное сообщение потоку сессии
					this->_server->sendMessage(cid, sid, reinterpret_cast <const uint8_t *> (this->_big.data()), this->_big.size(), false);
				// Иначе ответ отправляется соединению
				else
					// Отправляем крупное сообщение соединению
					this->_server->sendMessage(cid, reinterpret_cast <const uint8_t *> (this->_big.data()), this->_big.size(), false);
			}
			/**
			 * @brief Метод обработки открытия сессии клиентским фасадом
			 *
			 * @param sid идентификатор потока
			 *
			 */
			void clientOpen(const uint64_t sid) noexcept {
				// Помечаем переключение протокола выполненным
				this->_result.upgraded = true;
				// Если транспорт мультиплексированный — сообщение отправляется потоку
				if((this->_version == proto::http::version_t::HTTP2) || (this->_version == proto::http::version_t::HTTP3))
					// Отправляем крупное сообщение потоку сессии
					this->_client->sendMessage(sid, reinterpret_cast <const uint8_t *> (this->_big.data()), this->_big.size(), false);
				// Иначе сообщение отправляется соединению
				else
					// Отправляем крупное сообщение соединению
					this->_client->sendMessage(reinterpret_cast <const uint8_t *> (this->_big.data()), this->_big.size(), false);
			}
			/**
			 * @brief Метод обработки принятого клиентским фасадом сообщения
			 *
			 * @param sid  идентификатор потока
			 * @param data буфер данных сообщения
			 * @param size размер буфера данных сообщения
			 * @param text признак текстового сообщения
			 *
			 */
			void clientMessage([[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size, [[maybe_unused]] const bool text) noexcept {
				// Собираем принятое сообщение
				const std::string message(reinterpret_cast <const char *> (data), size);
				// Сверяем размер и содержимое крупного сообщения сервера
				if((message.size() != this->_big.size()) || (message != this->_big))
					// Помечаем нарушение содержимого принятого сообщения
					this->_broken = true;
				// Помечаем приём крупного сообщения без потерь
				this->_result.echoed = !this->_broken;
				// Завершаем обмен
				this->finish();
			}
			/**
			 * @brief Метод обработки отказа клиентского фасада
			 *
			 * @param code код отказа
			 *
			 */
			void clientError([[maybe_unused]] const uint16_t code) noexcept {
				// Завершаем обмен
				this->finish();
			}
		private:
			/**
			 * @brief Метод обработки триггера сторожевого таймаута
			 *
			 * @param eid  идентификатор события уведомителя
			 * @param size размер принятого сигнала
			 *
			 */
			void watchdog([[maybe_unused]] const event::id_t eid, [[maybe_unused]] const size_t size) noexcept {
				// Помечаем прерывание прогона сторожевым таймаутом
				this->_result.timedOut = true;
				// Останавливаем событие клиента
				this->_client->stop();
				// Будим цикл событий сервера
				this->_server->stop();
			}
		public:
			/**
			 * @brief Метод выполнения прогона
			 *
			 * @param timeout сторожевой таймаут в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t execute(const uint32_t timeout) noexcept {
				// Выбираем свободный порт прослушивания
				this->_port = pickTestPort((this->_protocol == event::protocol_t::SCTP) ? 24970 : 24960);
				// Если транспорт QUIC — фасады создаются на контекстах безопасности TLS
				if((this->_protocol == event::protocol_t::QUIC) && (this->_security != nullptr)){
					// Создаём серверный фасад на серверном контексте безопасности
					this->_server = std::make_unique <server::websocket_t> (this->_security->context(awh::proto::quic::endpoint_t::SERVER));
					// Создаём клиентский фасад на клиентском контексте безопасности
					this->_client = std::make_unique <client::websocket_t> (awh::tls::coder::io::transport(this->_security->context(awh::proto::quic::endpoint_t::CLIENT)));
					// Устанавливаем транспортные параметры соединений QUIC серверу
					this->_server->params(this->makeParams());
					// Устанавливаем транспортные параметры соединения QUIC клиенту
					this->_client->params(this->makeParams());
				// Иначе фасады создаются без контекста безопасности
				} else {
					// Создаём серверный фасад поверх потокового транспорта
					this->_server = std::make_unique <server::websocket_t> ();
					// Создаём клиентский фасад поверх потока
					this->_client = std::make_unique <client::websocket_t> ();
				}
				// Устанавливаем версию HTTP транспорта серверного фасада
				this->_server->version(this->_version);
				// Устанавливаем версию HTTP транспорта клиентского фасада
				this->_client->version(this->_version);
				// Создаём событие сервера транспорта прогона
				this->_server->init(event::family_t::IPV4, this->_type, this->_protocol);
				// Устанавливаем хост сервера на локальной петле
				this->_server->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания сервера
				this->_server->setPort(this->_port);
				// Регистрируем коллбэк изменения статуса сервера
				this->_server->on <void (const event::status_t)> ("status", &ClientFacadeLargeHarness::serverStatus, this, _1);
				// Регистрируем коллбэк принятого сервером сообщения
				this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &ClientFacadeLargeHarness::serverMessage, this, _1, _2, _3, _4, _5);
				// Создаём событие клиента транспорта прогона
				this->_client->init(event::family_t::IPV4, this->_type, this->_protocol);
				// Устанавливаем опции клиента для неблокирующего обмена в одном потоке цикла
				this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес сервера на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт сервера
				this->_client->setTargetPort(this->_port);
				// Устанавливаем путь цели запроса переключения протокола
				this->_client->path("/chat");
				// Регистрируем коллбэк открытия сессии клиентским фасадом
				this->_client->on <void (const uint64_t)> ("open", &ClientFacadeLargeHarness::clientOpen, this, _1);
				// Регистрируем коллбэк отказа клиентского фасада
				this->_client->on <void (const uint16_t)> ("error", &ClientFacadeLargeHarness::clientError, this, _1);
				// Регистрируем коллбэк принятого клиентским фасадом сообщения
				this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &ClientFacadeLargeHarness::clientMessage, this, _1, _2, _3, _4);
					// Создаём событие уведомителя сторожевого таймаута
					this->_watchdog = this->_notifier.create();
					// Регистрируем отклик триггера уведомителя
					this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &ClientFacadeLargeHarness::watchdog, this, _1, _2);
				// Обещание завершения работы фонового потока цикла событий
				std::promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				std::future <void> waiter = finished.get_future();
				// Запускаем сервер-лаунчер в фоновом потоке
				std::thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий сервера
					this->_server->start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
					// Октет сигнала сторожевого таймаута
					const uint8_t signal = 1;
					// Передаём остановку в поток цикла через уведомитель
					this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
					// Ожидаем завершения фонового потока
					waiter.wait_for(std::chrono::seconds(5));
				}
				// Дожидаемся завершения фонового потока
				if(worker.joinable())
					// Соединяем фоновый поток
					worker.join();
				// Выводим итоги прогона
				return this->_result;
			}
			/**
			 * @brief Метод получения признака нарушения принятого сообщения
			 *
			 * @return признак нарушения содержимого принятого сообщения
			 *
			 */
			bool broken() const noexcept {
				// Выводим признак нарушения принятого сообщения
				return this->_broken;
			}
			/**
			 * @brief Конструктор класса "ClientFacadeLargeHarness"
			 *
			 * @param type     тип сокета транспорта прогона
			 * @param protocol протокол транспорта прогона
			 * @param version  версия HTTP транспорта прогона
			 *
			 */
			explicit ClientFacadeLargeHarness(const event::type_t type = event::type_t::STREAM, const event::protocol_t protocol = event::protocol_t::TCP, const proto::http::version_t version = proto::http::version_t::HTTP1_1, QuicSecurity * security = nullptr) noexcept : _notifier(), _watchdog(0), _server(), _client(), _port(0), _result(), _broken(false), _answered(false), _type(type), _protocol(protocol), _version(version), _big(524288, 'B'), _security(security) {}
	};
};

/**
 * @brief Метод проверки доставки крупных сообщений WebSocket поверх HTTP/1.1
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeLargeMessage){
	// Создаём интеграционное окружение крупных сообщений поверх HTTP/1.1
	ClientFacadeLargeHarness harness;
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(20000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что крупное сообщение доставлено в обе стороны
	ASSERT_TRUE(result.echoed);
	// Проверяем что нарушений содержимого принятых сообщений нет
	ASSERT_FALSE(harness.broken());
}

/**
 * @brief Метод проверки доставки крупных сообщений WebSocket поверх HTTP/2
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeLargeMessageH2){
	// Создаём интеграционное окружение крупных сообщений поверх HTTP/2
	ClientFacadeLargeHarness harness(event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(20000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию расширенным CONNECT
	ASSERT_TRUE(result.upgraded);
	// Проверяем что крупное сообщение доставлено в обе стороны
	ASSERT_TRUE(result.echoed);
	// Проверяем что нарушений содержимого принятых сообщений нет
	ASSERT_FALSE(harness.broken());
}

/**
 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
/**
 * @brief Метод проверки доставки крупных сообщений WebSocket поверх HTTP/2 на SCTP SOCK_STREAM
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeLargeMessageSctpH2){
	// Создаём интеграционное окружение крупных сообщений поверх HTTP/2 на SCTP SOCK_STREAM
	ClientFacadeLargeHarness harness(event::type_t::STREAM, event::protocol_t::SCTP, proto::http::version_t::HTTP2);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(20000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию расширенным CONNECT
	ASSERT_TRUE(result.upgraded);
	// Проверяем что крупное сообщение доставлено в обе стороны
	ASSERT_TRUE(result.echoed);
	// Проверяем что нарушений содержимого принятых сообщений нет
	ASSERT_FALSE(harness.broken());
}

#endif

/**
 * @brief Метод проверки доставки крупных сообщений WebSocket поверх HTTP/3 на QUIC
 *
 */
TEST_F(WebsocketH3Fixture, ClientFacadeLargeMessageQuic){
	// Создаём интеграционное окружение крупных сообщений поверх HTTP/3 на QUIC
	ClientFacadeLargeHarness harness(event::type_t::DATAGRAM, event::protocol_t::QUIC, proto::http::version_t::HTTP3, this->_security.get());
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(20000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию расширенным CONNECT
	ASSERT_TRUE(result.upgraded);
	// Проверяем что крупное сообщение доставлено в обе стороны
	ASSERT_TRUE(result.echoed);
	// Проверяем что нарушений содержимого принятых сообщений нет
	ASSERT_FALSE(harness.broken());
}

/**
 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
/**
 * @brief Метод проверки доставки крупных сообщений WebSocket поверх HTTP/3 на SCTP SOCK_SEQPACKET
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeLargeMessageSctpH3){
	// Создаём интеграционное окружение крупных сообщений поверх HTTP/3 на SCTP SOCK_SEQPACKET
	ClientFacadeLargeHarness harness(event::type_t::SEQPACKET, event::protocol_t::SCTP, proto::http::version_t::HTTP3);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(20000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад открыл сессию расширенным CONNECT
	ASSERT_TRUE(result.upgraded);
	// Проверяем что крупное сообщение доставлено в обе стороны
	ASSERT_TRUE(result.echoed);
	// Проверяем что нарушений содержимого принятых сообщений нет
	ASSERT_FALSE(harness.broken());
}
#endif

/**
 * @brief Внутренние средства интеграционного окружения проверки живости серверного фасада WebSocket
 *
 */
namespace {
	/**
	 * @brief Класс интеграционного окружения обнаружения недоступного клиента сервером WebSocket
	 *
	 * @details Серверный фасад шлёт автоматические пинги сырому клиенту, прошедшему рукопожатие
	 *          Upgrade, но не отвечающему на PING; по истечении ожидания сервер обязан закрыть
	 *          сессию с кодом 1001 и уведомить потребителя коллбэком close
	 *
	 */
	class ServerPingTimeoutHarness {
		private:
			// Уведомитель сторожевого таймаута
			unit::notifier_t _notifier;
			// Идентификатор события уведомителя сторожевого таймаута
			event::id_t _watchdog;
			// Серверный фасад WebSocket
			server::websocket_t _server;
			// Клиентский фасад raw-обмена по TCP
			ProbeClient _client;
			// Накопитель принятых клиентом октетов
			std::string _rx;
			// Стадия обмена: 0 — ответ Upgrade, 1 — ожидание кадров сервера
			uint8_t _stage;
			// Порт прослушивания сервера
			uint16_t _port;
			// Итоги прогона
			result_t _result;
			// Признак принятого клиентом кадра PING сервера
			bool _pingSeen;
		private:
			/**
			 * @brief Метод обработки изменения статуса сервера
			 *
			 * @param status статус состояния
			 *
			 */
			void serverStatus(const event::status_t status) noexcept {
				// Если сервер запущен
				if(status == event::status_t::LAUNCHED){
					// Начинаем прослушивание подключений
					this->_server.listen(100);
					// Поднимаем клиента в том же потоке цикла
					this->_client.start();
				}
			}
			/**
			 * @brief Метод обработки закрытия сессии серверным фасадом
			 *
			 * @param cid  идентификатор события соединения
			 * @param sid  идентификатор потока
			 * @param code код закрытия сессии
			 *
			 */
			void serverClose([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const uint64_t sid, const uint16_t code) noexcept {
				// Запоминаем код закрытия сессии по отсутствию ответа на пинг
				this->_result.closeCode = code;
				// Сигнализируем завершение обмена
				this->finish();
			}
			/**
			 * @brief Метод обработки подключения клиента
			 *
			 * @param ok результат подключения
			 *
			 */
			void clientConnect(const bool ok) noexcept {
				// Если подключение установлено
				if(ok){
					// Формируем запрос переключения протокола Upgrade
					const std::string request =
						"GET /chat HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
						"Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n";
					// Отправляем запрос переключения протокола серверу
					this->_client.send(request.data(), request.size());
				}
			}
			/**
			 * @brief Метод обработки принятых клиентом данных
			 *
			 * @param buffer буфер входящих данных
			 * @param size   размер буфера входящих данных
			 *
			 */
			void clientRead(const uint8_t * buffer, const size_t size) noexcept {
				// Добавляем принятые октеты к накопителю
				this->_rx.append(reinterpret_cast <const char *> (buffer), size);
				// Если ожидается ответ переключения протокола
				if(this->_stage == 0){
					// Ищем конец шапки HTTP-ответа
					const size_t end = this->_rx.find("\r\n\r\n");
					// Если шапка ответа получена целиком
					if(end != std::string::npos){
						// Проверяем стартовую строку ответа переключения протокола
						this->_result.upgraded = (this->_rx.compare(0, 12, "HTTP/1.1 101") == 0);
						// Удаляем шапку ответа из накопителя
						this->_rx.erase(0, end + 4);
						// Переходим к наблюдению за кадрами сервера
						this->_stage = 1;
					}
				}
				// Сервер шлёт немаскированный кадр PING: первый октет 0x89, длина токена 8
				if((this->_stage == 1) && (this->_rx.size() >= 2) && (static_cast <uint8_t> (this->_rx[0]) == 0x89) && (static_cast <uint8_t> (this->_rx[1]) == 8))
					// Запоминаем получение кадра проверки доступности от сервера
					this->_pingSeen = true;
			}
			/**
			 * @brief Метод сигнализации завершения обмена
			 *
			 */
			void finish() noexcept {
				// Останавливаем событие клиента
				this->_client.stop();
				// Будим цикл событий сервера для возврата из start
				this->_server.stop();
			}
		private:
			/**
			 * @brief Метод обработки триггера сторожевого таймаута
			 *
			 * @param eid  идентификатор события уведомителя
			 * @param size размер принятого сигнала
			 *
			 */
			void watchdog([[maybe_unused]] const event::id_t eid, [[maybe_unused]] const size_t size) noexcept {
				// Помечаем прерывание прогона сторожевым таймаутом
				this->_result.timedOut = true;
				// Останавливаем событие клиента
				this->_client.stop();
				// Будим цикл событий сервера для завершения фонового потока
				this->_server.stop();
			}
		public:
			/**
			 * @brief Метод проверки получения кадра PING сервера
			 *
			 * @return признак принятого кадра PING
			 *
			 */
			bool pingSeen() const noexcept {
				// Выводим признак принятого кадра PING
				return this->_pingSeen;
			}
			/**
			 * @brief Метод выполнения прогона
			 *
			 * @param timeout сторожевой таймаут в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t execute(const uint32_t timeout) noexcept {
				// Выбираем свободный порт прослушивания
				this->_port = pickTestPort(24400);
				// Создаём событие сервера потокового транспорта TCP
				this->_server.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем хост сервера на локальной петле
				this->_server.setHost("127.0.0.1");
				// Устанавливаем порт прослушивания сервера
				this->_server.setPort(this->_port);
				// Устанавливаем интервал автоматических пингов сервера
				this->_server.pingInterval(1);
				// Устанавливаем время ожидания ответа на пинг сервера
				this->_server.waitPong(2);
				// Регистрируем коллбэк изменения статуса сервера
				this->_server.on <void (const event::status_t)> ("status", &ServerPingTimeoutHarness::serverStatus, this, _1);
				// Регистрируем коллбэк закрытия сессии серверным фасадом
				this->_server.on <void (const event::id_t, const uint64_t, const uint16_t)> ("close", &ServerPingTimeoutHarness::serverClose, this, _1, _2, _3);
				// Создаём событие клиента потокового транспорта TCP
				this->_client.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем опции клиента для неблокирующего обмена в одном потоке цикла
				this->_client.setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес сервера на локальной петле
				this->_client.setTarget("127.0.0.1");
				// Устанавливаем порт сервера
				this->_client.setTargetPort(this->_port);
				// Регистрируем коллбэк подключения клиента
				this->_client.on <void (const bool)> ("connect", &ServerPingTimeoutHarness::clientConnect, this, _1);
				// Регистрируем коллбэк принятых клиентом данных
				this->_client.on <void (const uint8_t *, const size_t)> ("read", &ServerPingTimeoutHarness::clientRead, this, _1, _2);
				// Создаём событие уведомителя сторожевого таймаута
				this->_watchdog = this->_notifier.create();
				// Регистрируем отклик триггера уведомителя
				this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &ServerPingTimeoutHarness::watchdog, this, _1, _2);
				// Обещание завершения работы фонового потока цикла событий
				std::promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				std::future <void> waiter = finished.get_future();
				// Запускаем сервер-лаунчер в фоновом потоке
				std::thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий сервера
					this->_server.start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
					// Октет сигнала сторожевого таймаута
					const uint8_t signal = 1;
					// Передаём остановку в поток цикла через уведомитель
					this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
					// Ожидаем завершения фонового потока
					waiter.wait_for(std::chrono::seconds(5));
				}
				// Дожидаемся завершения фонового потока
				if(worker.joinable())
					// Соединяем фоновый поток
					worker.join();
				// Выводим итоги прогона
				return this->_result;
			}
			/**
			 * @brief Конструктор класса "ServerPingTimeoutHarness"
			 *
			 */
			explicit ServerPingTimeoutHarness() noexcept : _notifier(), _watchdog(0), _server(), _client(), _rx(), _stage(0), _port(0), _result(), _pingSeen(false) {}
	};
}

/**
 * @brief Метод проверки ручного пинга и ответа на него двумя фасадами поверх HTTP/1.1
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeManualPingPong){
	// Создаём интеграционное окружение двух фасадов WebSocket поверх HTTP/1.1
	ClientFacadeHarness harness;
	// Включаем ручной пинг сервера клиентским фасадом
	harness.pingClient({'p', 'i', 'n', 'g'});
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что эхо сообщения доставлено
	ASSERT_TRUE(result.echoed);
	// Проверяем что сервер получил пинг с исходной полезной нагрузкой
	ASSERT_TRUE(result.pinged);
	// Проверяем что клиент получил ответ PONG с исходной полезной нагрузкой
	ASSERT_TRUE(result.ponged);
}

/**
 * @brief Метод проверки ручного пинга и ответа на него двумя фасадами поверх HTTP/2
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeManualPingPongH2){
	// Создаём интеграционное окружение двух фасадов WebSocket поверх HTTP/2
	ClientFacadeHarness harness(event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2);
	// Включаем ручной пинг сервера клиентским фасадом
	harness.pingClient({'p', 'i', 'n', 'g'});
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад выполнил переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что эхо сообщения доставлено
	ASSERT_TRUE(result.echoed);
	// Проверяем что сервер получил пинг с исходной полезной нагрузкой
	ASSERT_TRUE(result.pinged);
	// Проверяем что клиент получил ответ PONG с исходной полезной нагрузкой
	ASSERT_TRUE(result.ponged);
}

/**
 * @brief Метод проверки ручного пинга клиента серверным фасадом и ответа на него
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeServerPingPong){
	// Создаём интеграционное окружение двух фасадов WebSocket поверх HTTP/1.1
	ClientFacadeHarness harness;
	// Включаем ручной пинг клиента серверным фасадом
	harness.pingServer({'s', 'r', 'v', '!'});
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что эхо сообщения доставлено
	ASSERT_TRUE(result.echoed);
	// Проверяем что клиент получил пинг с исходной полезной нагрузкой
	ASSERT_TRUE(result.clientPinged);
	// Проверяем что сервер получил ответ PONG с исходной полезной нагрузкой
	ASSERT_TRUE(result.serverPonged);
}

/**
 * @brief Метод проверки автоматических пингов клиентского фасада по таймеру
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeAutoPingTimer){
	// Создаём интеграционное окружение двух фасадов WebSocket поверх HTTP/1.1
	ClientFacadeHarness harness;
	// Включаем автоматические пинги клиентского фасада каждую секунду с ожиданием ответа три секунды
	harness.autoping(1, 3);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что эхо сообщения доставлено
	ASSERT_TRUE(result.echoed);
	// Проверяем что клиент получил ответ на автоматический пинг
	ASSERT_TRUE(result.ponged);
}

/**
 * @brief Метод проверки закрытия серверным фасадом сессии при отсутствии ответа на пинг
 *
 */
TEST_F(WebsocketFacadeTest, ServerFacadePingTimeout){
	// Создаём интеграционное окружение проверки живости серверного фасада
	ServerPingTimeoutHarness harness;
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиент прошёл переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что сервер отправил кадр проверки доступности
	ASSERT_TRUE(harness.pingSeen());
	// Проверяем что сервер закрыл сессию с кодом выхода
	ASSERT_EQ(result.closeCode, 1001);
}

/**
 * Для операционных систем с поддержкой POSIX-гнезд
 */
#if !defined(_WIN32) && !defined(_WIN64)
/**
 * @brief Внутренние средства интеграционного окружения проверки живости клиентского фасада WebSocket
 *
 */
namespace {
	/**
	 * @brief Класс интеграционного окружения обнаружения недоступного сервера клиентским фасадом
	 *
	 * @details Сырой TCP-сервер подтверждает переключение протокола Upgrade и игнорирует
	 *          кадры PING клиентского фасада; по истечении ожидания клиент обязан закрыть
	 *          соединение и уведомить потребителя коллбэком close с кодом 1001
	 *
	 */
	class ClientPingTimeoutHarness {
		private:
			// Уведомитель сторожевого таймаута
			unit::notifier_t _notifier;
			// Идентификатор события уведомителя сторожевого таймаута
			event::id_t _watchdog;
			// Клиентский фасад WebSocket
			std::unique_ptr <client::websocket_t> _client;
			// Слушающее гнездо сырого TCP-сервера
			int32_t _server;
			// Порт прослушивания сырого TCP-сервера
			uint16_t _port;
			// Итоги прогона
			result_t _result;
			// Признак получения сырым сервером кадра PING
			std::atomic <bool> _pingSeen;
			// Признак завершения прогона для сторожа
			std::atomic <bool> _done;
			// Признак остановки фонового сырого сервера
			std::atomic <bool> _stopped;
			// Криптография выработки ключа подтверждения Upgrade
			crypto_t _crypto;
			// Кодек серверной стороны для выработки ключа ответа
			proto::websocket::server_t _codec;
		private:
			/**
			 * @brief Метод обработки открытия сессии клиентским фасадом
			 *
			 * @param sid идентификатор потока
			 *
			 */
			void clientOpen([[maybe_unused]] const uint64_t sid) noexcept {
				// Помечаем переключение протокола выполненным
				this->_result.upgraded = true;
			}
			/**
			 * @brief Метод обработки закрытия сессии клиентским фасадом
			 *
			 * @param sid  идентификатор потока
			 * @param code код закрытия сессии
			 *
			 */
			void clientClose([[maybe_unused]] const uint64_t sid, const uint16_t code) noexcept {
				// Запоминаем код закрытия сессии по отсутствию ответа на пинг
				this->_result.closeCode = code;
				// Сигнализируем завершение обмена
				this->finish();
			}
			/**
			 * @brief Метод обработки отказа клиентского фасада
			 *
			 * @param code код статуса ответа сервера
			 *
			 */
			void clientError([[maybe_unused]] const uint16_t code) noexcept {
				// Сигнализируем завершение обмена
				this->finish();
			}
			/**
			 * @brief Метод сигнализации завершения обмена
			 *
			 */
			void finish() noexcept {
				// Отмечаем завершение прогона для сторожа
				this->_done.store(true);
				// Останавливаем цикл событий клиентского фасада
				this->_client->stop();
			}
			/**
			 * @brief Метод обработки триггера сторожевого таймаута
			 *
			 * @param eid  идентификатор события уведомителя
			 * @param size размер принятого сигнала
			 *
			 */
			void watchdog([[maybe_unused]] const event::id_t eid, [[maybe_unused]] const size_t size) noexcept {
				// Помечаем прерывание прогона сторожевым таймаутом
				this->_result.timedOut = true;
				// Сигнализируем завершение обмена
				this->finish();
			}
			/**
			 * @brief Метод отправки октетов гнезду целиком
			 *
			 * @param conn гнездо получателя
			 * @param data буфер отправляемых октетов
			 * @param size размер буфера отправляемых октетов
			 * @return     признак успешной отправки
			 *
			 */
			static bool sendAll(const int32_t conn, const char * data, size_t size) noexcept {
				/**
				 * Отправляем октеты до исчерпания буфера
				 */
				while(size > 0){
					// Отправляем очередную порцию октетов
					const ssize_t bytes = ::send(conn, data, size, 0);
					// Прерываем отправку при отказе гнезда
					if(bytes <= 0)
						// Выводим отказ отправки
						return false;
					// Смещаем указатель за отправленной порцией
					data += bytes;
					// Уменьшаем остаток на размер отправленной порции
					size -= static_cast <size_t> (bytes);
				}
				// Выводим успешную отправку
				return true;
			}
			/**
			 * @brief Метод обслуживания сырым TCP-сервером единственного подключения
			 *
			 */
			void serve() noexcept {
				// Гнездо принятого подключения
				int32_t conn = -1;
				/**
				 * Ожидаем подключение клиента с периодической проверкой остановки
				 */
				while(!this->_stopped.load()){
					// Набор гнезд для ожидания подключения
					fd_set reads;
					// Очищаем набор гнезд
					FD_ZERO(&reads);
					// Добавляем слушающее гнездо в набор ожидания
					FD_SET(this->_server, &reads);
					// Предел ожидания готовности гнезда
					timeval timeout;
					// Задаём предел ожидания в сто миллисекунд
					timeout.tv_sec = 0;
					// Задаём микросекундную часть предела ожидания
					timeout.tv_usec = 100000;
					// Ожидаем готовность слушающего гнезда
					if(::select(this->_server + 1, &reads, nullptr, nullptr, &timeout) > 0)
						// Принимаем подключение клиента
						conn = ::accept(this->_server, nullptr, nullptr);
					// Прерываем ожидание при принятом подключении
					if(conn >= 0)
						// Выходим из ожидания подключения
						break;
				}
				// Без подключения обслуживать нечего
				if(conn < 0)
					// Выходим из обслуживания
					return;
				// Накопитель октетов запроса Upgrade
				std::string request;
				// Буфер приёма октетов запроса
				char chunk[1024];
				/**
				 * Читаем запрос Upgrade до конца шапки
				 */
				while(request.find("\r\n\r\n") == std::string::npos){
					// Принимаем очередную порцию октетов запроса
					const ssize_t bytes = ::recv(conn, chunk, sizeof(chunk), 0);
					// Прерываем чтение при закрытии гнезда
					if(bytes <= 0)
						// Выходим из чтения запроса
						break;
					// Дополняем накопитель принятыми октетами
					request.append(chunk, static_cast <size_t> (bytes));
				}
				// Поиск ключа рукопожатия клиента в запросе
				const std::string header = "Sec-WebSocket-Key: ";
				// Позиция ключа рукопожатия в запросе
				const size_t start = request.find(header);
				// Ключ рукопожатия клиента
				std::string key;
				// Если ключ рукопожатия найден
				if(start != std::string::npos){
					// Начало значения ключа рукопожатия
					const size_t begin = start + header.size();
					// Конец значения ключа рукопожатия
					const size_t end = request.find("\r\n", begin);
					// Извлекаем значение ключа рукопожатия
					key = request.substr(begin, (end == std::string::npos) ? std::string::npos : (end - begin));
				}
				// Вырабатываем ключ ответа сервера
				const std::string accept = this->_codec.accept(key);
				// Собираем ответ переключения протокола Upgrade
				const std::string response = (
					"HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
					"Sec-WebSocket-Accept: " + accept + "\r\n\r\n"
				);
				// Отправляем ответ переключения протокола Upgrade
				if(!sendAll(conn, response.data(), response.size())){
					// Закрываем гнездо подключения
					::closesocket(conn);
					// Выходим из обслуживания
					return;
				}
				// Накопитель принятых кадров клиента
				std::string frames;
				/**
				 * Читаем кадры клиента и не отвечаем на них
				 */
				while(!this->_stopped.load()){
					// Набор гнезд для ожидания данных клиента
					fd_set reads;
					// Очищаем набор гнезд
					FD_ZERO(&reads);
					// Добавляем гнездо подключения в набор ожидания
					FD_SET(conn, &reads);
					// Предел ожидания готовности гнезда
					timeval timeout;
					// Задаём предел ожидания в сто миллисекунд
					timeout.tv_sec = 0;
					// Задаём микросекундную часть предела ожидания
					timeout.tv_usec = 100000;
					// Ожидаем данные клиента
					if(::select(conn + 1, &reads, nullptr, nullptr, &timeout) <= 0)
						// Продолжаем ожидание данных клиента
						continue;
					// Принимаем очередную порцию кадров клиента
					const ssize_t bytes = ::recv(conn, chunk, sizeof(chunk), 0);
					// Прерываем чтение при закрытии гнезда
					if(bytes <= 0)
						// Выходим из чтения кадров
						break;
					// Дополняем накопитель принятыми октетами кадров
					frames.append(chunk, static_cast <size_t> (bytes));
					// Клиент шлёт маскированный кадр PING: первый октет 0x89, второй 0x88
					if(!this->_pingSeen.load() && (frames.size() >= 2) && (static_cast <uint8_t> (frames[0]) == 0x89) && (static_cast <uint8_t> (frames[1]) == 0x88))
						// Запоминаем получение кадра проверки доступности от клиента
						this->_pingSeen.store(true);
				}
				// Закрываем гнездо подключения
				::closesocket(conn);
			}
		public:
			/**
			 * @brief Метод проверки получения сырым сервером кадра PING
			 *
			 * @return признак принятого кадра PING
			 *
			 */
			bool pingSeen() const noexcept {
				// Выводим признак принятого кадра PING
				return this->_pingSeen.load();
			}
			/**
			 * @brief Метод выполнения прогона
			 *
			 * @param timeout сторожевой таймаут в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t execute(const uint32_t timeout) noexcept {
				// Создаём слушающее гнездо сырого TCP-сервера
				this->_server = ::socket(AF_INET, SOCK_STREAM, 0);
				// Без слушающего гнезда прогон невозможен
				if(this->_server < 0)
					// Выводим итоги прогона
					return this->_result;
				// Разрешаем повторное использование адреса гнезда
				int32_t optVal = 1;
				// Устанавливаем опцию повторного использования адреса
				::setsockopt(this->_server, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast <const char *> (&optVal), sizeof(optVal));
				// Адрес привязки слушающего гнезда
				sockaddr_in addr;
				// Очищаем структуру адреса
				::memset(&addr, 0, sizeof(addr));
				// Устанавливаем семейство адресов IPv4
				addr.sin_family = AF_INET;
				// Устанавливаем адрес локальной петли
				addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
				// Устанавливаем эфемерный порт
				addr.sin_port = 0;
				// Привязываем слушающее гнездо к локальной петле
				if(::bind(this->_server, reinterpret_cast <const sockaddr *> (&addr), sizeof(addr)) != 0){
					// Закрываем слушающее гнездо
					::closesocket(this->_server);
					// Обнуляем гнездо сырого TCP-сервера
					this->_server = -1;
					// Выводим итоги прогона
					return this->_result;
				}
				// Переводим гнездо в режим прослушивания
				::listen(this->_server, 1);
				// Длина структуры адреса привязанного гнезда
				socklen_t length = sizeof(addr);
				// Получаем выданный системой порт прослушивания
				::getsockname(this->_server, reinterpret_cast <sockaddr *> (&addr), &length);
				// Запоминаем порт прослушивания сырого TCP-сервера
				this->_port = ntohs(addr.sin_port);
				// Устанавливаем объект криптографии кодеку серверной стороны
				this->_codec.crypto(&this->_crypto);
				// Создаём клиентский фасад WebSocket
				this->_client = std::make_unique <client::websocket_t> ();
				// Создаём событие клиента потокового транспорта TCP
				this->_client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем опции клиента для неблокирующего обмена в одном потоке цикла
				this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес сервера на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт сырого TCP-сервера
				this->_client->setTargetPort(this->_port);
				// Устанавливаем путь цели запроса переключения протокола
				this->_client->path("/chat");
				// Устанавливаем интервал автоматических пингов клиентского фасада
				this->_client->pingInterval(1);
				// Устанавливаем время ожидания ответа на пинг клиентского фасада
				this->_client->waitPong(2);
				// Регистрируем коллбэк открытия сессии клиентским фасадом
				this->_client->on <void (const uint64_t)> ("open", &ClientPingTimeoutHarness::clientOpen, this, _1);
				// Регистрируем коллбэк закрытия сессии клиентским фасадом
				this->_client->on <void (const uint64_t, const uint16_t)> ("close", &ClientPingTimeoutHarness::clientClose, this, _1, _2);
				// Регистрируем коллбэк отказа клиентского фасада
				this->_client->on <void (const uint16_t)> ("error", &ClientPingTimeoutHarness::clientError, this, _1);
				// Создаём событие уведомителя сторожевого таймаута
				this->_watchdog = this->_notifier.create();
				// Регистрируем отклик триггера уведомителя
				this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &ClientPingTimeoutHarness::watchdog, this, _1, _2);
				// Запускаем обслуживание сырого TCP-сервера в фоновом потоке
				std::thread worker([this]() noexcept {
					// Обслуживаем единственное подключение клиента
					this->serve();
				});
				// Поток сторожа времени прогона
				std::thread guard([this, timeout]() noexcept {
					// Счётчик прошедшего времени прогона
					uint32_t elapsed = 0;
					/**
					 * Отсчитываем время прогона до завершения или таймаута
					 */
					while(!this->_done.load() && (elapsed < timeout)){
						// Выдерживаем шаг отсчёта времени
						std::this_thread::sleep_for(std::chrono::milliseconds(50));
						// Увеличиваем прошедшее время прогона
						elapsed += 50;
					}
					// Если прогон не завершён в срок
					if(!this->_done.load()){
						// Октет сигнала сторожевого таймаута
						const uint8_t signal = 1;
						// Передаём остановку в поток цикла через уведомитель
						this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
					}
				});
				// Запускаем цикл событий клиентского фасада до остановки
				this->_client->start();
				// Отмечаем завершение прогона для сторожа
				this->_done.store(true);
				// Останавливаем фоновый сырой сервер
				this->_stopped.store(true);
				// Дожидаемся завершения фонового потока сырого сервера
				if(worker.joinable())
					// Соединяем фоновый поток сырого сервера
					worker.join();
				// Дожидаемся завершения потока сторожа
				if(guard.joinable())
					// Соединяем поток сторожа
					guard.join();
				// Закрываем слушающее гнездо сырого сервера
				::closesocket(this->_server);
				// Обнуляем гнездо сырого TCP-сервера
				this->_server = -1;
				// Выводим итоги прогона
				return this->_result;
			}
			/**
			 * @brief Конструктор класса "ClientPingTimeoutHarness"
			 *
			 */
			explicit ClientPingTimeoutHarness() noexcept :
			 _notifier(), _watchdog(0), _client(), _server(-1), _port(0), _result(),
			 _pingSeen(false), _done(false), _stopped(false), _crypto(), _codec() {}
	};
}

/**
 * @brief Метод проверки закрытия клиентским фасадом сессии при отсутствии ответа на пинг
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadePingTimeout){
	// Создаём интеграционное окружение проверки живости клиентского фасада
	ClientPingTimeoutHarness harness;
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиент прошёл переключение протокола
	ASSERT_TRUE(result.upgraded);
	// Проверяем что клиент отправил кадр проверки доступности
	ASSERT_TRUE(harness.pingSeen());
	// Проверяем что клиент закрыл сессию с кодом выхода
	ASSERT_EQ(result.closeCode, 1001);
}
#endif

/**
 * @brief Проверка отказов фасада websocket-сервера на недействительных вызовах
 *
 * @details Разрушение неизвестного события, прослушивание без события и
 *          повторная инициализация обязаны отказывать предсказуемо
 *
 */
TEST_F(WebsocketFacadeTest, ServerRefusalsOnUnknownEvents){
	// Создаём фасад websocket-сервера без запуска
	awh::server::websocket_t server;
	// Разрушение неизвестного события обязано быть безопасным
	server.destroy(424242);
	// Разрушение нулевого события обязано быть безопасным
	server.destroy(0);
	// Прослушивание без инициализированного события обязано отказать
	ASSERT_FALSE(server.listen(100));
	// Инициализируем событие сервера четвёртой версии адресации
	const awh::event::id_t eid = server.init(awh::event::family_t::IPV4, awh::event::type_t::STREAM, awh::event::protocol_t::TCP);
	// Событие сервера обязано быть создано с положительным идентификатором
	ASSERT_GT(eid, 0);
	// Повторная инициализация того же сервера обязана вернуть то же событие
	ASSERT_EQ(server.init(awh::event::family_t::IPV4, awh::event::type_t::STREAM, awh::event::protocol_t::TCP), eid);
	// Разрушение созданного события обязано быть безопасным
	server.destroy(eid);
	// Повторное разрушение снятого события обязано быть безопасным
	server.destroy(eid);
}

/**
 * @brief Проверка отказов фасада websocket-клиента без соединения
 *
 * @details PING, закрытие и отправка на клиенте без открытого соединения
 *          обязаны отказывать предсказуемо и не висеть
 *
 */
TEST_F(WebsocketFacadeTest, ClientRefusalsWithoutConnection){
	// Создаём фасад websocket-клиента без соединения
	awh::client::websocket_t client;
	// Ручной PING без соединения обязан отказать
	ASSERT_FALSE(client.ping("data", 4));
	// PING с пустым буфером без соединения обязан отказать
	ASSERT_FALSE(client.ping());
	// Отправка без соединения обязана вернуть нуль
	ASSERT_EQ(client.send("data", 4), 0U);
	// Закрытие без соединения обязано быть безопасным
	client.close(1000, "bye");
	// Закрытие потока без соединения обязано быть безопасным
	client.close(424242, 1000, "bye");
	// Отправка по неизвестному потоку обязана вернуть нуль
	ASSERT_EQ(client.send(424242, "data", 4), 0U);
}

/**
 * @brief Проверка повторного закрытия websocket-клиента без соединения
 *
 * @details Повторное закрытие без соединения обязано оставаться безопасным,
 *          а ping и отправка после закрытия обязаны отказывать
 *
 */
TEST_F(WebsocketFacadeTest, ClientRepeatedCloseWithoutConnection){
	// Создаём фасад websocket-клиента без соединения
	awh::client::websocket_t client;
	// Первое закрытие без соединения обязано быть безопасным
	client.close(1000, "bye");
	// Повторное закрытие без соединения обязано быть безопасным
	client.close(1000, "bye");
	// PING после повторного закрытия обязан отказать
	ASSERT_FALSE(client.ping("data", 4));
	// Отправка после повторного закрытия обязана вернуть нуль
	ASSERT_EQ(client.send("data", 4), 0U);
	// Третье закрытие без соединения обязано быть безопасным
	client.close();
}

/**
 * @brief Проверка отказов отправки websocket-сервера без соединения
 *
 * @details PING, сообщение соединению и сообщение потоку на сервере
 *          без открытого соединения обязаны отказывать предсказуемо,
 *          а закрытие неизвестного соединения обязано быть безопасным
 *
 */
TEST_F(WebsocketFacadeTest, ServerSendRefusalsWithoutConnection){
	// Создаём фасад websocket-сервера без запуска
	awh::server::websocket_t server;
	// PING неизвестного соединения обязан отказать
	ASSERT_FALSE(server.ping(424242, "data", 4));
	// Повторный PING неизвестного соединения обязан отказать так же
	ASSERT_FALSE(server.ping(424242, "data", 4));
	// Пустой PING неизвестного соединения обязан отказать
	ASSERT_FALSE(server.ping(424242));
	// Сообщение неизвестному соединению обязано отказать
	ASSERT_FALSE(server.sendMessage(424242, "data", 4));
	// Сообщение неизвестному потоку обязано отказать
	ASSERT_FALSE(server.sendMessage(424242, 7, "data", 4));
	// Пустое сообщение неизвестному соединению обязано отказать
	ASSERT_FALSE(server.sendMessage(424242, "data", 0));
	// Закрытие неизвестного соединения обязано быть безопасным
	server.close(424242, 1000, "bye");
	// Закрытие неизвестного потока обязано быть безопасным
	server.close(424242, 7, 1000, "bye");
	// Повторный PING после закрытий обязан отказать
	ASSERT_FALSE(server.ping(424242, "data", 4));
}

/**
 * @brief Проверка повторного PING websocket-клиента без соединения
 *
 * @details Повторные ручные PING без соединения обязаны отказывать,
 *          а отправка после них обязана остаться нулевой
 *
 */
TEST_F(WebsocketFacadeTest, ClientRepeatedPingWithoutConnection){
	// Создаём фасад websocket-клиента без соединения
	awh::client::websocket_t client;
	// Первый ручной PING без соединения обязан отказать
	ASSERT_FALSE(client.ping("data", 4));
	// Повторный ручной PING без соединения обязан отказать
	ASSERT_FALSE(client.ping("data", 4));
	// Пустой PING без соединения обязан отказать
	ASSERT_FALSE(client.ping());
	// Отправка после повторных PING обязана вернуть нуль
	ASSERT_EQ(client.send("data", 4), 0U);
}

/**
 * @brief Метод проверки отказа рукопожатия WebSocket с неразрешённым источником поверх HTTP/2
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeOriginDeniedH2){
	// Создаём окружение двух фасадов поверх HTTP/2
	ClientFacadeHarness harness(event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2);
	// Разрешаем серверу единственный источник запроса
	harness.origins({"http://allowed.local"});
	// Устанавливаем клиенту неразрешённый источник запроса
	harness.origin("http://denied.local");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад не получил переключения протокола
	ASSERT_FALSE(result.upgraded);
}

/**
 * @brief Метод проверки отказа рукопожатия WebSocket без заголовка источника при заданном списке
 *
 */
TEST_F(WebsocketFacadeTest, ClientFacadeOriginMissingDenied){
	// Создаём окружение двух фасадов поверх HTTP/1.1
	ClientFacadeHarness harness;
	// Разрешаем серверу единственный источник запроса
	harness.origins({"http://allowed.local"});
	// Источник запроса клиенту не устанавливаем: заголовок отсутствует
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиентский фасад не получил переключения протокола
	ASSERT_FALSE(result.upgraded);
}

/**
 * @brief Метод проверки настройки websocket-сервера без запущенного соединения
 *
 * @details Режим авторизации, расширение permessage-deflate по направлениям,
 *          окно и подпротоколы обязаны приниматься на свежем объекте и не
 *          требовать открытого соединения
 *
 */
TEST_F(WebsocketFacadeTest, ServerSettingsWithoutConnection){
	// Создаём фасад websocket-сервера без запуска
	awh::server::websocket_t server;
	// Устанавливаем строгий режим проверки учётных данных
	server.mode(proto::http::auth_t::mode_t::STRICT);
	// Повторно устанавливаем совместимый режим проверки учётных данных
	server.mode(proto::http::auth_t::mode_t::SIMPLE);
	// Включаем расширение permessage-deflate целиком
	server.permessageDeflate(true);
	// Отключаем направление кодирования расширения
	server.permessageDeflate(compressor::event_t::ENCODE, false);
	// Отключаем направление декодирования расширения
	server.permessageDeflate(compressor::event_t::DECODE, false);
	// Включаем направление кодирования расширения обратно
	server.permessageDeflate(compressor::event_t::ENCODE, true);
	// Устанавливаем переиспользование контекста кодирования
	server.takeover(compressor::event_t::ENCODE, true);
	// Устанавливаем переиспользование контекста декодирования
	server.takeover(compressor::event_t::DECODE, false);
	// Предлагаем окно направления кодирования в соглашении расширения
	server.offerWindow(compressor::event_t::ENCODE, true);
	// Предлагаем окно направления декодирования в соглашении расширения
	server.offerWindow(compressor::event_t::DECODE, false);
	// Задаём размер окна направления кодирования
	server.windowBits(compressor::event_t::ENCODE, 12);
	// Задаём размер окна направления декодирования
	server.windowBits(compressor::event_t::DECODE, 0);
	// Задаём предельный размер принимаемого сообщения
	server.maxMessage(1048576);
	// Снимаем предельный размер сообщения
	server.maxMessage(0);
	// Устанавливаем порядок выбора подпротокола по предложению клиента
	server.subprotocolClientFirst(true);
	// Возвращаем порядок выбора подпротокола по списку сервера
	server.subprotocolClientFirst(false);
	// Устанавливаем поддерживаемые подпротоколы одним списком
	server.subprotocols({"chat", "superchat"});
	// Устанавливаем дополнительный заголовок ответа переключения протокола
	server.header("X-Server-Probe", "one");
	// Заменяем значение дополнительного заголовка ответа
	server.header("X-Server-Probe", "two");
	// Задаём разрешённые источники запроса
	server.origins({"http://allowed.local"});
	// Устанавливаем схему авторизации переключения протокола
	server.scheme(proto::http::auth_t::type_t::BASIC, proto::http::auth_t::hash_t::NONE);
	// Снимаем схему авторизации переключения протокола
	server.scheme(proto::http::auth_t::type_t::NONE, proto::http::auth_t::hash_t::NONE);
	// Устанавливаем пустой набор функций обратного вызова
	server.callback(callback_t());
	// Повторно устанавливаем пустой набор функций обратного вызова
	server.callback(callback_t());
	// PING после настройки без соединения обязан отказать
	ASSERT_FALSE(server.ping(424242, "data", 4));
	// Отправка после настройки без соединения обязана отказать
	ASSERT_FALSE(server.sendMessage(424242, "data", 4));
}

/**
 * @brief Метод проверки настройки websocket-клиента без открытого соединения
 *
 * @details Направления расширения permessage-deflate, окно, подпротоколы и
 *          заголовки запроса обязаны приниматься на свежем объекте, а PING
 *          и отправка без соединения обязаны продолжать отказывать
 *
 */
TEST_F(WebsocketFacadeTest, ClientSettingsWithoutConnection){
	// Создаём фасад websocket-клиента без соединения
	awh::client::websocket_t client;
	// Включаем расширение permessage-deflate целиком
	client.permessageDeflate(true);
	// Отключаем направление кодирования расширения
	client.permessageDeflate(compressor::event_t::ENCODE, false);
	// Отключаем направление декодирования расширения
	client.permessageDeflate(compressor::event_t::DECODE, false);
	// Включаем направление декодирования расширения обратно
	client.permessageDeflate(compressor::event_t::DECODE, true);
	// Устанавливаем переиспользование контекста кодирования
	client.takeover(compressor::event_t::ENCODE, false);
	// Устанавливаем переиспользование контекста декодирования
	client.takeover(compressor::event_t::DECODE, true);
	// Предлагаем окно направления кодирования в предложении расширения
	client.offerWindow(compressor::event_t::ENCODE, false);
	// Предлагаем окно направления декодирования в предложении расширения
	client.offerWindow(compressor::event_t::DECODE, true);
	// Задаём размер окна направления кодирования
	client.windowBits(compressor::event_t::ENCODE, 0);
	// Задаём размер окна направления декодирования
	client.windowBits(compressor::event_t::DECODE, 14);
	// Задаём предельный размер принимаемого сообщения
	client.maxMessage(65536);
	// Снимаем предельный размер сообщения
	client.maxMessage(0);
	// Устанавливаем порядок выбора подпротокола по предложению клиента
	client.subprotocolClientFirst(false);
	// Возвращаем порядок выбора подпротокола по списку сервера
	client.subprotocolClientFirst(true);
	// Устанавливаем предлагаемые подпротоколы одним списком
	client.subprotocols({"chat"});
	// Устанавливаем дополнительный заголовок запроса переключения протокола
	client.header("X-Client-Probe", "one");
	// Заменяем значение дополнительного заголовка запроса
	client.header("X-Client-Probe", "two");
	// Устанавливаем схему авторизации переключения протокола
	client.scheme(proto::http::auth_t::type_t::BEARER, proto::http::auth_t::hash_t::NONE);
	// Снимаем схему авторизации переключения протокола
	client.scheme(proto::http::auth_t::type_t::NONE, proto::http::auth_t::hash_t::NONE);
	// Устанавливаем пустой набор функций обратного вызова
	client.callback(callback_t());
	// Повторно устанавливаем пустой набор функций обратного вызова
	client.callback(callback_t());
	// PING после настройки без соединения обязан отказать
	ASSERT_FALSE(client.ping("data", 4));
	// Отправка после настройки без соединения обязана вернуть нуль
	ASSERT_EQ(client.send("data", 4), 0U);
}

/**
 * @brief Метод проверки добавления дополнительного слушателя websocket-сервера
 *
 * @details Дополнительный слушатель на локальной петле обязан заводиться с
 *          положительным идентификатором, повторный слушатель обязан дать
 *          ещё один идентификатор, а разрушение слушателей обязано быть
 *          безопасным многократно
 *
 */
TEST_F(WebsocketFacadeTest, ServerAddListenerCreatesEvents){
	// Создаём фасад websocket-сервера без запуска цикла
	awh::server::websocket_t server;
	// Порт дополнительного слушателя первого
	const uint16_t firstPort = pickTestPort(24500);
	// Порт дополнительного слушателя второго
	const uint16_t secondPort = pickTestPort(24510);
	// Добавляем первый дополнительный слушатель на локальной петле
	const awh::event::id_t first = server.addListener(awh::event::family_t::IPV4, awh::event::type_t::STREAM, awh::event::protocol_t::TCP, "127.0.0.1", firstPort, 10);
	// Первый слушатель обязан быть заведён с положительным идентификатором
	ASSERT_GT(first, 0);
	// Добавляем второй дополнительный слушатель на ином порту
	const awh::event::id_t second = server.addListener(awh::event::family_t::IPV4, awh::event::type_t::STREAM, awh::event::protocol_t::TCP, "127.0.0.1", secondPort, 10);
	// Второй слушатель обязан быть заведён с положительным идентификатором
	ASSERT_GT(second, 0);
	// Слушатели обязаны различаться идентификаторами
	ASSERT_NE(first, second);
	// Разрушение первого слушателя обязано быть безопасным
	server.destroy(first);
	// Повторное разрушение первого слушателя обязано быть безопасным
	server.destroy(first);
	// Разрушение второго слушателя обязано быть безопасным
	server.destroy(second);
	// Повторное разрушение второго слушателя обязано быть безопасным
	server.destroy(second);
}

/**
 * @brief Проверка конструкторов websocket-клиента без соединения
 *
 * @details Клиент, заведённый без доводов, только с шаблоном контекста
 *          и с обоими доводами, обязан создаваться и разрушаться без запущенного
 *          цикла событий, а приём и отправка без соединения обязаны отказывать
 *
 */
TEST_F(WebsocketFacadeTest, ClientWebsocketCtorFormsSafe){
	// Создаём DNS-резолвер клиента (обязан переживать фасад клиента)
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Создаём websocket-клиента без доводов
	awh::client::websocket_t plain;
	// Создаём websocket-клиента только с шаблоном контекста
	awh::client::websocket_t withTls(4242);
	// Создаём websocket-клиента с обоими доводами
	awh::client::websocket_t withBoth(4242, &dns);
	// Отказ приёма клиента без доводов без соединения обязан быть предсказуемым
	ASSERT_FALSE(plain.recv());
	// Отказ приёма клиента с шаблоном без соединения обязан быть предсказуемым
	ASSERT_FALSE(withTls.recv());
	// Отказ приёма клиента с обоими доводами без соединения обязан быть предсказуемым
	ASSERT_FALSE(withBoth.recv());
	// Нулевая отправка клиента без доводов без соединения обязана вернуться пустотой
	ASSERT_EQ(plain.send("data", 4), 0U);
	// Нулевая отправка клиента с шаблоном без соединения обязана вернуться пустотой
	ASSERT_EQ(withTls.send("data", 4), 0U);
	// Нулевая отправка клиента с обоими доводами без соединения обязана вернуться пустотой
	ASSERT_EQ(withBoth.send("data", 4), 0U);
}

/**
 * Возвращаем макросы, снятые перед проверками выше
 */
#include "../../../include/sys/macro/restore.hpp"

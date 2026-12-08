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
#include "../../../include/client/client.hpp"
#include "../../../include/proto/websocket/client.hpp"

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
		/**
		 * @brief Конструктор
		 *
		 */
		explicit Result() noexcept :
		 echoed(false), timedOut(false), upgraded(false) {}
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
			void status(const uint8_t index, const event::status_t status) noexcept {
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
			 * @brief Конструктор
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
			void serverMessage(const event::id_t cid, const uint8_t * data, const size_t size, const bool text) noexcept {
				// Отправляем сообщение обратно соединению как эхо
				this->_server.send(cid, data, size, text);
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
				this->_server.on <void (const event::id_t, const uint8_t *, const size_t, const bool)> ("message", &Harness::serverMessage, this, _1, _2, _3, _4);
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
					// Помечаем прерывание прогона сторожевым таймаутом
					this->_result.timedOut = true;
					// Останавливаем событие клиента
					this->_client.stop();
					// Будим цикл событий сервера для завершения фонового потока
					this->_server.stop();
					// Ожидаем фактического завершения фонового потока
					waiter.wait_for(std::chrono::seconds(2));
				}
				// Дожидаемся завершения фонового потока
				if(worker.joinable())
					// Соединяем фоновый поток
					worker.join();
				// Выводим итоги прогона
				return this->_result;
			}
			/**
			 * @brief Конструктор
			 *
			 */
			explicit Harness() noexcept : _server(), _client(), _codec(), _ctx(), _rx(), _stage(0), _port(0), _result() {}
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

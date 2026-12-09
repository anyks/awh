/**
 * @file websocket.cpp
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
 * @brief Пример работы с серверным фасадом WebSocket поверх HTTP/1.1 — демонстрация переключения
 *        протокола Upgrade и сквозного обмена кадрами RFC 6455 по реальным TCP-сокетам (loopback)
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные модули
 */
#include <chrono>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>
#include <future>
#include <cstdint>
#include <iostream>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <client/client.hpp>
#include <server/websocket.hpp>
#include <proto/websocket/client.hpp>

/**
 * Используем пространство имён AWH
 */
using namespace awh;
/**
 * Используем пространство имён заполнителей связывания функций
 */
using namespace std::placeholders;

/**
 * @brief Класс демонстрационного клиента, инициирующего подключение на запуске
 *
 * @details Базовый фасад клиента не подключается сам: подкласс повторяет образец
 *          client::Socks5, выполняя connect и launch события на статусе LAUNCHED.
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
 * @brief Класс демонстрационного окружения серверного фасада WebSocket
 *
 */
class Demo {
	private:
		// Признак принятого эха сообщения
		bool _echoed;
	private:
		// Стадия обмена: 0 — ответ Upgrade, 1 — кадр эха
		uint8_t _stage;
	private:
		// Демонстрационный клиент
		ProbeClient _client;
	private:
		// Серверный фасад WebSocket
		server::websocket_t _server;
	private:
		// Контекст разбора кадров клиента
		proto::websocket_t::ctx_t _ctx;
		// Кодек кадров WebSocket клиентской стороны
		proto::websocket::client_t _codec;
	private:
		// Накопитель принятых клиентом октетов
		string _rx;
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
		void serverMessage(const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
			// Выводим принятое сервером сообщение
			cout << "Server received: " << string(reinterpret_cast <const char *> (data), size) << endl;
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
				const string request =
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
				if(end != string::npos){
					// Выводим стартовую строку ответа сервера
					cout << "Upgrade response: " << this->_rx.substr(0, this->_rx.find("\r\n")) << endl;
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
					// Размер собранного кадра
					size_t frameSize = 0;
					// Буфер собранного кадра
					uint8_t * data = nullptr;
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
					const string message(this->_ctx.message.begin(), this->_ctx.message.end());
					// Выводим принятое клиентом эхо
					cout << "Client received echo: " << message << endl;
					// Проверяем доставленное эхо сообщения
					this->_echoed = (message == "Hello");
					// Останавливаем событие клиента
					this->_client.stop();
					// Будим цикл событий сервера для возврата из start
					this->_server.stop();
				}
			}
		}
	public:
		/**
		 * @brief Метод выполнения демонстрации
		 *
		 * @return признак успешного обмена
		 *
		 */
		bool execute() noexcept {
			// Создаём событие сервера потокового транспорта TCP
			this->_server.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
			// Устанавливаем хост сервера на локальной петле
			this->_server.setHost("127.0.0.1");
			// Устанавливаем порт прослушивания сервера
			this->_server.setPort(24800);
			// Регистрируем коллбэк изменения статуса сервера
			this->_server.on <void (const event::status_t)> ("status", &Demo::serverStatus, this, _1);
			// Регистрируем коллбэк принятого сервером сообщения
			this->_server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &Demo::serverMessage, this, _1, _2, _3, _4, _5);
			// Создаём событие клиента потокового транспорта TCP
			this->_client.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
			// Устанавливаем опции клиента для неблокирующего обмена
			this->_client.setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
			// Устанавливаем адрес сервера на локальной петле
			this->_client.setTarget("127.0.0.1");
			// Устанавливаем порт сервера
			this->_client.setTargetPort(24800);
			// Регистрируем коллбэк подключения клиента
			this->_client.on <void (const bool)> ("connect", &Demo::clientConnect, this, _1);
			// Регистрируем коллбэк принятых клиентом данных
			this->_client.on <void (const uint8_t *, const size_t)> ("read", &Demo::clientRead, this, _1, _2);
			// Обещание завершения работы фонового потока цикла событий
			promise <void> finished;
			// Ожидание завершения работы фонового потока цикла событий
			future <void> waiter = finished.get_future();
			// Запускаем сервер-лаунчер в фоновом потоке
			thread worker([this, &finished]() noexcept {
				// Запускаем цикл событий сервера
				this->_server.start();
				// Сигнализируем завершение работы фонового потока
				finished.set_value();
			});
			// Ожидаем завершения обмена в пределах сторожевого таймаута
			if(waiter.wait_for(chrono::milliseconds(8000)) == future_status::timeout){
				// Останавливаем событие клиента
				this->_client.stop();
				// Будим цикл событий сервера
				this->_server.stop();
				// Ожидаем завершения фонового потока
				waiter.wait_for(chrono::seconds(2));
			}
			// Дожидаемся завершения фонового потока
			if(worker.joinable())
				// Соединяем фоновый поток
				worker.join();
			// Выводим итог демонстрации
			cout << "WebSocket echo: " << (this->_echoed ? "OK" : "FAIL") << endl;
			// Возвращаем признак успешного обмена
			return this->_echoed;
		}
		/**
		 * @brief Конструктор
		 *
		 */
		explicit Demo() noexcept : _echoed(false), _stage(0), _rx{""} {}
};

/**
 * @brief Точка входа набора демонстраций серверного фасада WebSocket
 *
 * @return код завершения работы
 *
 */
int32_t main(){
	// Создаём демонстрационное окружение
	Demo demo;
	// Запускаем демонстрацию и возвращаем код завершения по итогу обмена
	return (demo.execute() ? EXIT_SUCCESS : EXIT_FAILURE);
}

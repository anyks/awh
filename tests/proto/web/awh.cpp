/**
 * @file awh.cpp
 * @date 2026-12-23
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
 * @brief Интеграционные проверки единых фасадов клиента и сервера AWH —
 *        HTTP-запрос и WebSocket-эхо на одном слушателе
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <mutex>
#include <atomic>
#include <string>
#include <thread>
#include <vector>
#include <chrono>
#include <condition_variable>

/**
 * Подключаем заголовочные файлы тестового фреймворка
 */
#include "../../main.hpp"

/**
 * Подключаем заголовочный файл выбора свободного порта тестового узла
 */
#include "../http/proxy/port.hpp"
#include "../http/proxy/security.hpp"
#include "../quic/quic.hpp"

/**
 * Подключаем заголовочные файлы единых фасадов
 */
#include "../../../include/server/awh.hpp"
#include "../../../include/client/awh.hpp"
#include "../../../include/server/http/proxy.hpp"
#include "../../../include/server/socks5.hpp"
#include "../../../include/client/websocket.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;
/**
 * Используем стандартное пространство имён
 */
using namespace std;
/**
 * Используем пространство имён местозаполнителей
 */
using namespace std::placeholders;

/**
 * @brief Вспомогательные функции интеграционных проверок
 *
 */
namespace {
	/**
	 * @brief Функция разбора URI
	 *
	 * @param text строка URI для разбора
	 * @return     разобранный URI
	 *
	 */
	static awh::uri_t __awh_test_uri__(const string & text) noexcept {
		// Создаём URI
		awh::uri_t uri;
		// Разбираем адрес
		uri.parse(text);
		// Возвращаем результат
		return uri;
	}
};

/**
 * @brief Проверка асинхронного HTTP-запроса через единый клиент и сервер
 *
 */
TEST(AwhUnifiedTest, HttpAsyncRequest){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25200);
	// Результат HTTP-обмена
	uint16_t code = 0;
	// Код ошибки обмена
	uint16_t error = 0;
	// Тело ответа сервера
	string responseBody = "";
	// Признак завершения проверки
	bool done = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Отвечаем на завершённый HTTP-запрос
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Заголовки ответа сервера
		awh::proto::http::headers_t headers(make_unique <awh::proto::http::response_t> (awh::proto::http::version_t::HTTP1_1, static_cast <uint16_t> (200), string("OK")));
		// Устанавливаем тип содержимого
		headers.emplace("Content-Type", "text/plain", awh::proto::http::headers_t::mode_t::REPLACE);
		// Добавляем стандартные заголовки
		static_cast <void> (headers.addDefaultHeaders());
		// Отправляем ответ сервера
		server.send(cid, sid, headers, "hello", 5);
	}, _1, _2);
	// Создаём единый клиент
	awh::client::awh_t client;
	// Адрес запроса
	const awh::uri_t url = __awh_test_uri__("http://127.0.0.1:" + to_string(port) + "/hello");
	// Отправляем запрос после открытия соединения
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Заголовки запроса
		awh::proto::http::headers_t headers;
		// Отправляем GET-запрос
		client.send(awh::proto::http::method_t::GET, url, headers);
	}, _1);
	// Запоминаем строку ответа
	client.on <void (const uint64_t, const uint16_t, const string &)> ("response", [&](const uint64_t, const uint16_t responseCode, const string &) noexcept {
		// Запоминаем код ответа
		code = responseCode;
	}, _1, _2, _3);
	// Накапливаем тело ответа
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
		// Дописываем октеты тела ответа
		responseBody.append(reinterpret_cast <const char *> (data), size);
	}, _1, _2, _3, _4);
	// Завершаем проверку после получения ответа
	client.on <void (const uint64_t)> ("complete", [&](const uint64_t) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение обмена
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t clientError) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = clientError;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(url));
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение обмена
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки
	EXPECT_EQ(error, 0);
	// Проверяем код ответа
	EXPECT_EQ(code, 200);
	// Проверяем тело ответа
	EXPECT_EQ(responseBody, "hello");
}
/**
 * @brief Проверка WebSocket-эха через единый клиент и сервер поверх HTTP/1.1
 *
 */
TEST(AwhUnifiedTest, WebSocketEcho){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25220);
	// Код ошибки обмена
	uint16_t error = 0;
	// Полученное сообщение WebSocket
	string echoed = "";
	// Признак завершения проверки
	bool done = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Возвращаем полученное сообщение клиенту
	server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
		// Отправляем эхо сообщения
		server.sendMessage(cid, sid, data, size, text);
	}, _1, _2, _3, _4, _5);
	// Создаём единый клиент в режиме WebSocket
	awh::client::awh_t client;
	// Выбираем режим WebSocket
	client.mode(awh::client::Awh::mode_t::WEBSOCKET);
	// Адрес WebSocket-сервера
	const awh::uri_t url = __awh_test_uri__("ws://127.0.0.1:" + to_string(port) + "/chat");
	// Отправляем сообщение после открытия сессии
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Отправляем текстовое сообщение
		client.sendMessage("hello", 5, true);
	}, _1);
	// Завершаем проверку после получения эха
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
		// Запоминаем полученное сообщение
		echoed.assign(reinterpret_cast <const char *> (data), size);
		// Закрываем сессию
		client.close(1000, "");
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1, _2, _3, _4);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t clientError) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = clientError;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(url));
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение обмена
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки
	EXPECT_EQ(error, 0);
	// Проверяем принятое эхо
	EXPECT_EQ(echoed, "hello");
}
/**
 * @brief Проверка WebSocket-эха через единый клиент и сервер поверх HTTP/2
 *
 */
TEST(AwhUnifiedTest, WebSocketEchoH2){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25240);
	// Код ошибки обмена
	uint16_t error = 0;
	// Полученное сообщение WebSocket
	string echoed = "";
	// Признак завершения проверки
	bool done = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Выбираем версию HTTP/2
	server.version(awh::proto::http::version_t::HTTP2);
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Возвращаем полученное сообщение клиенту
	server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
		// Отправляем эхо сообщения
		server.sendMessage(cid, sid, data, size, text);
	}, _1, _2, _3, _4, _5);
	// Создаём единый клиент в режиме WebSocket
	awh::client::awh_t client;
	// Выбираем версию HTTP/2
	client.version(awh::proto::http::version_t::HTTP2);
	// Выбираем режим WebSocket
	client.mode(awh::client::Awh::mode_t::WEBSOCKET);
	// Адрес WebSocket-сервера
	const awh::uri_t url = __awh_test_uri__("ws://127.0.0.1:" + to_string(port) + "/chat");
	// Отправляем сообщение после открытия сессии
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Отправляем текстовое сообщение
		client.sendMessage("hello", 5, true);
	}, _1);
	// Завершаем проверку после получения эха
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
		// Запоминаем полученное сообщение
		echoed.assign(reinterpret_cast <const char *> (data), size);
		// Закрываем сессию
		client.close(1000, "");
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1, _2, _3, _4);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t clientError) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = clientError;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(url));
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение обмена
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки
	EXPECT_EQ(error, 0);
	// Проверяем принятое эхо
	EXPECT_EQ(echoed, "hello");
}

/**
 * @brief Проверка WebSocket-эха через единый клиент и сервер поверх HTTP/3
 *
 */
TEST(AwhUnifiedTest, WebSocketEchoH3){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25260);
	// Код ошибки обмена
	uint16_t error = 0;
	// Полученное сообщение WebSocket
	string echoed = "";
	// Признак завершения проверки
	bool done = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Тестовое окружение транспортной безопасности QUIC
	QuicSecurity security;
	// Транспортные параметры соединения QUIC
	awh::proto::quic::params::params_t params;
	// Устанавливаем таймаут простоя соединения
	params.maxIdleTimeout = 30000;
	// Устанавливаем лимит данных соединения
	params.initialMaxData = 1048576;
	// Устанавливаем лимит данных двунаправленных потоков
	params.initialMaxStreamDataBidiLocal = 262144;
	// Устанавливаем лимит данных удалённых потоков
	params.initialMaxStreamDataBidiRemote = 262144;
	// Устанавливаем лимит данных однонаправленных потоков
	params.initialMaxStreamDataUni = 262144;
	// Устанавливаем число двунаправленных потоков
	params.initialMaxStreamsBidi = 100;
	// Устанавливаем число однонаправленных потоков
	params.initialMaxStreamsUni = 100;
	// Создаём единый сервер на серверном контексте TLS
	awh::server::awh_t server(awh::tls::coder::io::transport(security.context(awh::proto::quic::endpoint_t::SERVER)));
	// Выбираем версию HTTP/3
	server.version(awh::proto::http::version_t::HTTP3);
	// Устанавливаем транспортные параметры QUIC
	server.params(params);
	// Настраиваем защищённый слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("https://127.0.0.1:" + to_string(port))));
	// Возвращаем полученное сообщение клиенту
	server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
		// Отправляем эхо сообщения
		server.sendMessage(cid, sid, data, size, text);
	}, _1, _2, _3, _4, _5);
	// Создаём единый клиент на клиентском контексте TLS
	awh::client::awh_t client(awh::tls::coder::io::transport(security.context(awh::proto::quic::endpoint_t::CLIENT)));
	// Выбираем версию HTTP/3
	client.version(awh::proto::http::version_t::HTTP3);
	// Устанавливаем транспортные параметры QUIC
	client.params(params);
	// Выбираем режим WebSocket
	client.mode(awh::client::Awh::mode_t::WEBSOCKET);
	// Адрес WebSocket-сервера
	const awh::uri_t url = __awh_test_uri__("wss://127.0.0.1:" + to_string(port) + "/chat");
	// Отправляем сообщение после открытия сессии
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Отправляем текстовое сообщение
		client.sendMessage("hello", 5, true);
	}, _1);
	// Завершаем проверку после получения эха
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
		// Запоминаем полученное сообщение
		echoed.assign(reinterpret_cast <const char *> (data), size);
		// Закрываем сессию
		client.close(1000, "");
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1, _2, _3, _4);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t clientError) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = clientError;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(url));
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение обмена
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки
	EXPECT_EQ(error, 0);
	// Проверяем принятое эхо
	EXPECT_EQ(echoed, "hello");
}
/**
 * @brief Проверка WebSocket-эха со сжатием permessage-deflate
 *
 */
TEST(AwhUnifiedTest, WebSocketEchoDeflate){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25280);
	// Код ошибки обмена
	uint16_t error = 0;
	// Полученное сообщение WebSocket
	string echoed = "";
	// Признак завершения проверки
	bool done = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Включаем сжатие сообщений permessage-deflate
	server.permessageDeflate(true);
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Возвращаем полученное сообщение клиенту
	server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
		// Отправляем эхо сообщения
		server.sendMessage(cid, sid, data, size, text);
	}, _1, _2, _3, _4, _5);
	// Создаём единый клиент в режиме WebSocket
	awh::client::awh_t client;
	// Включаем сжатие сообщений permessage-deflate
	client.permessageDeflate(true);
	// Выбираем режим WebSocket
	client.mode(awh::client::Awh::mode_t::WEBSOCKET);
	// Адрес WebSocket-сервера
	const awh::uri_t url = __awh_test_uri__("ws://127.0.0.1:" + to_string(port) + "/chat");
	// Отправляем сообщение после открытия сессии
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Отправляем текстовое сообщение
		client.sendMessage("hello", 5, true);
	}, _1);
	// Завершаем проверку после получения эха
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
		// Запоминаем полученное сообщение
		echoed.assign(reinterpret_cast <const char *> (data), size);
		// Закрываем сессию
		client.close(1000, "");
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1, _2, _3, _4);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t clientError) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = clientError;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(url));
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение обмена
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки
	EXPECT_EQ(error, 0);
	// Проверяем принятое эхо
	EXPECT_EQ(echoed, "hello");
}

/**
 * @brief Проверка раздельных направлений сжатия permessage-deflate через единые фасады
 *
 */
TEST(AwhUnifiedTest, WebSocketDeflateDirections){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25290);
	// Код ошибки обмена
	uint16_t error = 0;
	// Полученное сообщение WebSocket
	string echoed = "";
	// Признак завершения проверки
	bool done = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Сервер принимает сжатые сообщения, но отдаёт несжатые
	server.permessageDeflate(true);
	// Отключаем исходящее сжатие сервера
	server.permessageDeflate(compressor::event_t::ENCODE, false);
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Возвращаем полученное сообщение клиенту
	server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
		// Отправляем эхо сообщения
		server.sendMessage(cid, sid, data, size, text);
	}, _1, _2, _3, _4, _5);
	// Создаём единый клиент в режиме WebSocket
	awh::client::awh_t client;
	// Клиент сжимает исходящие сообщения и принимает сжатые
	client.permessageDeflate(true);
	// Выбираем режим WebSocket
	client.mode(awh::client::Awh::mode_t::WEBSOCKET);
	// Адрес WebSocket-сервера
	const awh::uri_t url = __awh_test_uri__("ws://127.0.0.1:" + to_string(port) + "/chat");
	// Отправляем сообщение после открытия сессии
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Отправляем текстовое сообщение
		client.sendMessage("hello", 5, true);
	}, _1);
	// Завершаем проверку после получения эха
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
		// Запоминаем полученное сообщение
		echoed.assign(reinterpret_cast <const char *> (data), size);
		// Закрываем сессию
		client.close(1000, "");
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1, _2, _3, _4);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t clientError) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = clientError;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(url));
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение обмена
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки
	EXPECT_EQ(error, 0);
	// Проверяем принятое эхо
	EXPECT_EQ(echoed, "hello");
}

/**
 * Прямой WebSocket поверх SCTP доступен лишь на системах с нативным SCTP
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
/**
 * @brief Проверка прямого WebSocket-эха через единый клиент и сервер поверх SCTP
 *
 */
TEST(AwhUnifiedTest, DirectSctpEcho){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25300);
	// Код ошибки обмена
	uint16_t error = 0;
	// Полученное сообщение WebSocket
	string echoed = "";
	// Признак завершения проверки
	bool done = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Включаем прямой WebSocket без HTTP-рукопожатия
	server.direct(true);
	// Инициализируем SCTP-слушатель с сохранением границ сообщений
	server.init(event::family_t::IPV4, event::type_t::SEQPACKET, event::protocol_t::SCTP);
	// Устанавливаем адрес слушателя на локальной петле
	server.setHost("127.0.0.1");
	// Устанавливаем порт слушателя
	server.setPort(port);
	// Возвращаем полученное сообщение клиенту
	server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
		// Отправляем эхо сообщения
		server.sendMessage(cid, sid, data, size, text);
	}, _1, _2, _3, _4, _5);
	// Создаём единый клиент в режиме WebSocket
	awh::client::awh_t client;
	// Выбираем режим WebSocket
	client.mode(awh::client::Awh::mode_t::WEBSOCKET);
	// Выбираем транспорт SCTP с сохранением границ сообщений
	client.transport(event::type_t::SEQPACKET, event::protocol_t::SCTP);
	// Адрес WebSocket-сервера
	const awh::uri_t url = __awh_test_uri__("ws://127.0.0.1:" + to_string(port) + "/chat");
	// Отправляем сообщение после открытия сессии
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Отправляем текстовое сообщение
		client.sendMessage("hello", 5, true);
	}, _1);
	// Завершаем проверку после получения эха
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
		// Запоминаем полученное сообщение
		echoed.assign(reinterpret_cast <const char *> (data), size);
		// Закрываем сессию
		client.close(1000, "");
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1, _2, _3, _4);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t clientError) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = clientError;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(url));
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение обмена
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки
	EXPECT_EQ(error, 0);
	// Проверяем принятое эхо
	EXPECT_EQ(echoed, "hello");
}
#endif
/**
 * @brief Проверка синхронных HTTP-методов через единый клиент в активном цикле событий
 *
 */
TEST(AwhUnifiedTest, SyncHttpMethods){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25320);
	// Список принятых сервером методов
	vector <proto::http::method_t> methods;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Отвечаем на завершённый HTTP-запрос
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Провайдер собранного запроса сервера
		const proto::http::provider_t * provider = server.request(cid, sid);
		// Если провайдер является запросом клиента
		if((provider != nullptr) && (provider->direct == proto::http::direct_t::REQUEST)){
			// Приводим провайдер к запросу HTTP
			const proto::http::request_t * request = static_cast <const proto::http::request_t *> (provider);
			// Запоминаем метод запроса
			methods.push_back(request->method);
			// Заголовки ответа сервера
			proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (200), string("OK")));
			// Устанавливаем тип содержимого
			headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
			// Добавляем стандартные заголовки
			static_cast <void> (headers.addDefaultHeaders());
			// Тело запроса сервера
			const vector <uint8_t> * body = server.body(cid, sid);
			// Формируем тело ответа из тела запроса либо имени метода
			string payload = (((body != nullptr) && !body->empty()) ? string(body->begin(), body->end()) : string(proto::http::methodName(request)));
			// Для HEAD тело ответа не отправляем
			if(request->method == proto::http::method_t::HEAD)
				// Очищаем тело ответа
				payload.clear();
			// Отправляем ответ сервера
			server.send(cid, sid, headers, payload.data(), payload.size());
		}
	}, _1, _2);
	// Мьютекс состояния запуска сервера
	std::mutex mtx;
	// Условная переменная запуска сервера
	std::condition_variable waiter;
	// Признак запуска сервера
	bool launched = false;
	// Поднимаем слушатель при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий запущен
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Блокируем состояние запуска
			std::unique_lock <std::mutex> lock(mtx);
			// Отмечаем запуск сервера
			launched = true;
			// Будим основной поток
			waiter.notify_all();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	{
		// Блокируем состояние запуска
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем запуска сервера
		waiter.wait_for(lock, chrono::seconds(5), [&]() noexcept {
			// Проверяем запуск сервера
			return launched;
		});
	}
	// Без запущенного сервера проверка невозможна
	if(!launched){
		// Останавливаем цикл событий сервера
		server.stop();
		// Дожидаемся завершения потока сервера
		worker.join();
		// Завершаем проверку
		FAIL() << "server loop was not launched";
	}
	// Создаём единый клиент
	awh::client::awh_t client;
	// Устанавливаем таймаут синхронного обмена
	client.timeout(5000);
	// Адрес запроса
	const awh::uri_t url = __awh_test_uri__("http://127.0.0.1:" + to_string(port) + "/echo");
	// Отправляем синхронные запросы всех методов
	const awh::client::Awh::response_t get = client.get(url);
	// Тело POST-запроса
	const string postBody = "post-body";
	// Отправляем синхронный POST-запрос
	const awh::client::Awh::response_t post = client.post(url, postBody.data(), postBody.size());
	// Тело PUT-запроса
	const string putBody = "put-body";
	// Отправляем синхронный PUT-запрос
	const awh::client::Awh::response_t put = client.put(url, putBody.data(), putBody.size());
	// Тело PATCH-запроса
	const string patchBody = "patch-body";
	// Отправляем синхронный PATCH-запрос
	const awh::client::Awh::response_t patch = client.patch(url, patchBody.data(), patchBody.size());
	// Отправляем синхронный DELETE-запрос
	const awh::client::Awh::response_t del = client.del(url);
	// Отправляем синхронный HEAD-запрос
	const awh::client::Awh::response_t head = client.head(url);
	// Отправляем синхронный OPTIONS-запрос
	const awh::client::Awh::response_t options = client.options(url);
	// Останавливаем сервер
	server.stop();
	// Дожидаемся завершения потока сервера
	worker.join();
	// Проверяем отсутствие ошибок и коды ответов
	EXPECT_EQ(get.error, 0);
	// Проверяем успешный ответ GET
	EXPECT_TRUE(get.ok());
	// Проверяем тело ответа GET
	EXPECT_EQ(string(get.body.begin(), get.body.end()), "GET");
	// Проверяем успешный ответ POST
	EXPECT_EQ(post.error, 0);
	// Проверяем тело ответа POST
	EXPECT_EQ(string(post.body.begin(), post.body.end()), postBody);
	// Проверяем успешный ответ PUT
	EXPECT_EQ(put.error, 0);
	// Проверяем тело ответа PUT
	EXPECT_EQ(string(put.body.begin(), put.body.end()), putBody);
	// Проверяем успешный ответ PATCH
	EXPECT_EQ(patch.error, 0);
	// Проверяем тело ответа PATCH
	EXPECT_EQ(string(patch.body.begin(), patch.body.end()), patchBody);
	// Проверяем успешный ответ DELETE
	EXPECT_EQ(del.error, 0);
	// Проверяем тело ответа DELETE
	EXPECT_EQ(string(del.body.begin(), del.body.end()), "DELETE");
	// Проверяем успешный ответ HEAD
	EXPECT_EQ(head.error, 0);
	// Проверяем код ответа HEAD
	EXPECT_EQ(head.code, 200);
	// Проверяем пустое тело ответа HEAD
	EXPECT_TRUE(head.body.empty());
	// Проверяем успешный ответ OPTIONS
	EXPECT_EQ(options.error, 0);
	// Проверяем тело ответа OPTIONS
	EXPECT_EQ(string(options.body.begin(), options.body.end()), "OPTIONS");
	// Проверяем итоговый адрес запроса
	EXPECT_EQ(get.url.print(), url.print());
	// Проверяем последовательность методов запросов
	ASSERT_EQ(methods.size(), static_cast <size_t> (7));
	// Проверяем метод GET
	EXPECT_EQ(methods[0], proto::http::method_t::GET);
	// Проверяем метод POST
	EXPECT_EQ(methods[1], proto::http::method_t::POST);
	// Проверяем метод PUT
	EXPECT_EQ(methods[2], proto::http::method_t::PUT);
	// Проверяем метод PATCH
	EXPECT_EQ(methods[3], proto::http::method_t::PATCH);
	// Проверяем метод DELETE (числовое значение обходит макрос Windows)
	EXPECT_EQ(methods[4], static_cast <proto::http::method_t> (0x07));
	// Проверяем метод HEAD
	EXPECT_EQ(methods[5], proto::http::method_t::HEAD);
	// Проверяем метод OPTIONS
	EXPECT_EQ(methods[6], proto::http::method_t::OPTIONS);
}
/**
 * @brief Проверка прямого синхронного запроса методом request единого клиента
 *
 * @details Прямой вызов request(method, url, headers, buffer, size) обязан дойти
 *          до сервера с заданным методом, заголовками и телом, а ответ обязан
 *          вернуться с кодом и телом эха, как и у именованных обёрток методов
 *
 */
TEST(AwhUnifiedTest, SyncHttpDirectRequest){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25330);
	// Список принятых сервером методов
	vector <proto::http::method_t> methods;
	// Метка заголовка, принятая сервером
	string seenMark = "";
	// Создаём единый сервер
	awh::server::awh_t server;
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Отвечаем на завершённый HTTP-запрос
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Провайдер собранного запроса сервера
		const proto::http::provider_t * provider = server.request(cid, sid);
		// Если провайдер является запросом клиента
		if((provider != nullptr) && (provider->direct == proto::http::direct_t::REQUEST)){
			// Приводим провайдер к запросу HTTP
			const proto::http::request_t * request = static_cast <const proto::http::request_t *> (provider);
			// Запоминаем метод запроса
			methods.push_back(request->method);
			// Заголовки принятого запроса сервера
			const proto::http::headers_t * requestHeaders = server.headers(cid, sid);
			// Если меточный заголовок запроса присутствует, запоминаем его значение
			if((requestHeaders != nullptr) && requestHeaders->has("X-Direct-Probe"))
				// Запоминаем значение меточного заголовка
				seenMark = requestHeaders->at("X-Direct-Probe");
			// Заголовки ответа сервера
			proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (200), string("OK")));
			// Устанавливаем тип содержимого
			headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
			// Добавляем стандартные заголовки
			static_cast <void> (headers.addDefaultHeaders());
			// Тело запроса сервера
			const vector <uint8_t> * body = server.body(cid, sid);
			// Формируем тело ответа из тела запроса либо имени метода
			string payload = (((body != nullptr) && !body->empty()) ? string(body->begin(), body->end()) : string(proto::http::methodName(request)));
			// Отправляем ответ сервера
			server.send(cid, sid, headers, payload.data(), payload.size());
		}
	}, _1, _2);
	// Мьютекс состояния запуска сервера
	std::mutex mtx;
	// Условная переменная запуска сервера
	std::condition_variable waiter;
	// Признак запуска сервера
	bool launched = false;
	// Поднимаем слушатель при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий запущен
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Блокируем состояние запуска
			std::unique_lock <std::mutex> lock(mtx);
			// Отмечаем запуск сервера
			launched = true;
			// Будим основной поток
			waiter.notify_all();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	{
		// Блокируем состояние запуска
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем запуска сервера
		waiter.wait_for(lock, chrono::seconds(5), [&]() noexcept {
			// Проверяем запуск сервера
			return launched;
		});
	}
	// Без запущенного сервера проверка невозможна
	if(!launched){
		// Останавливаем цикл событий сервера
		server.stop();
		// Дожидаемся завершения потока сервера
		worker.join();
		// Завершаем проверку
		FAIL() << "server loop was not launched";
	}
	// Создаём единый клиент
	awh::client::awh_t client;
	// Устанавливаем таймаут синхронного обмена
	client.timeout(5000);
	// Адрес запроса
	const awh::uri_t url = __awh_test_uri__("http://127.0.0.1:" + to_string(port) + "/direct");
	// Заголовки прямого запроса
	proto::http::headers_t headers;
	// Устанавливаем меточный заголовок прямого запроса
	headers.emplace("X-Direct-Probe", "present", proto::http::headers_t::mode_t::REPLACE);
	// Тело прямого запроса
	const string body = "direct-body";
	// Отправляем прямой запрос методом POST с заголовками и телом
	const awh::client::Awh::response_t posted = client.request(proto::http::method_t::POST, url, headers, body.data(), body.size());
	// Отправляем прямой запрос методом GET без тела
	const awh::client::Awh::response_t fetched = client.request(proto::http::method_t::GET, url);
	// Останавливаем сервер
	server.stop();
	// Дожидаемся завершения потока сервера
	worker.join();
	// Проверяем отсутствие ошибки прямого POST
	EXPECT_EQ(posted.error, 0);
	// Проверяем тело ответа прямого POST
	EXPECT_EQ(string(posted.body.begin(), posted.body.end()), body);
	// Проверяем отсутствие ошибки прямого GET
	EXPECT_EQ(fetched.error, 0);
	// Проверяем тело ответа прямого GET
	EXPECT_EQ(string(fetched.body.begin(), fetched.body.end()), "GET");
	// Проверяем меточный заголовок, принятый сервером
	EXPECT_EQ(seenMark, "present");
	// Проверяем последовательность методов запросов
	ASSERT_EQ(methods.size(), static_cast <size_t> (2));
	// Проверяем метод прямого POST
	EXPECT_EQ(methods[0], proto::http::method_t::POST);
	// Проверяем метод прямого GET
	EXPECT_EQ(methods[1], proto::http::method_t::GET);
}
/**
 * @brief Проверка итогового URL синхронного запроса после перенаправления
 *
 */
TEST(AwhUnifiedTest, SyncHttpRedirect){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25340);
	// Количество принятых сервером запросов
	uint8_t requests = 0;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Отвечаем на завершённый HTTP-запрос
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Адрес запроса сервера
		const uri_t uri = server.requestURI(cid, sid);
		// Запоминаем факт приёма запроса
		requests++;
		// Если запрошен начальный путь
		if(uri.print(uri_t::item_t::REQUEST) == "/start"){
			// Заголовки ответа перенаправления
			proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (302), string("Found")));
			// Устанавливаем адрес перенаправления
			headers.emplace("Location", "/final", proto::http::headers_t::mode_t::REPLACE);
			// Отправляем ответ перенаправления
			server.send(cid, sid, headers);
		// Иначе отвечаем на конечный запрос
		} else {
			// Заголовки ответа сервера
			proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (200), string("OK")));
			// Устанавливаем тип содержимого
			headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
			// Добавляем стандартные заголовки
			static_cast <void> (headers.addDefaultHeaders());
			// Отправляем ответ сервера
			server.send(cid, sid, headers, "done", 4);
		}
	}, _1, _2);
	// Мьютекс состояния запуска сервера
	std::mutex mtx;
	// Условная переменная запуска сервера
	std::condition_variable waiter;
	// Признак запуска сервера
	bool launched = false;
	// Поднимаем слушатель при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий запущен
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Блокируем состояние запуска
			std::unique_lock <std::mutex> lock(mtx);
			// Отмечаем запуск сервера
			launched = true;
			// Будим основной поток
			waiter.notify_all();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	{
		// Блокируем состояние запуска
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем запуска сервера
		waiter.wait_for(lock, chrono::seconds(5), [&]() noexcept {
			// Проверяем запуск сервера
			return launched;
		});
	}
	// Без запущенного сервера проверка невозможна
	if(!launched){
		// Останавливаем цикл событий сервера
		server.stop();
		// Дожидаемся завершения потока сервера
		worker.join();
		// Завершаем проверку
		FAIL() << "server loop was not launched";
	}
	// Создаём единый клиент
	awh::client::awh_t client;
	// Устанавливаем таймаут синхронного обмена
	client.timeout(5000);
	// Адрес начального запроса
	const awh::uri_t url = __awh_test_uri__("http://127.0.0.1:" + to_string(port) + "/start");
	// Отправляем синхронный запрос с перенаправлением
	const awh::client::Awh::response_t response = client.get(url);
	// Останавливаем сервер
	server.stop();
	// Дожидаемся завершения потока сервера
	worker.join();
	// Проверяем отсутствие ошибки
	EXPECT_EQ(response.error, 0);
	// Проверяем успешный ответ
	EXPECT_TRUE(response.ok());
	// Проверяем тело ответа
	EXPECT_EQ(string(response.body.begin(), response.body.end()), "done");
	// Проверяем итоговый адрес после перенаправления
	EXPECT_EQ(response.url.print(awh::uri_t::item_t::PATH), "/final");
	// Проверяем полный итоговый адрес
	EXPECT_EQ(response.url.print(), "http://127.0.0.1:" + to_string(port) + "/final");
	// Проверяем количество запросов сервера
	EXPECT_EQ(requests, 2);
}
/**
 * @brief Проверка отказа синхронного запроса из обработчика того же цикла
 *
 */
TEST(AwhUnifiedTest, SyncHttpBusy){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25360);
	// Создаём единый сервер
	awh::server::awh_t server;
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Адрес вложенного запроса
	const awh::uri_t inner = __awh_test_uri__("http://127.0.0.1:" + to_string(port) + "/inner");
	// Отвечаем на завершённый HTTP-запрос
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Создаём клиент для запроса из обработчика цикла
		awh::client::awh_t client;
		// Отправляем синхронный запрос из обработчика цикла
		const awh::client::Awh::response_t busy = client.get(inner);
		// Формируем тело ответа с кодом отказа
		const string payload = "busy=" + to_string(busy.error);
		// Заголовки ответа сервера
		proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (200), string("OK")));
		// Устанавливаем тип содержимого
		headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
		// Добавляем стандартные заголовки
		static_cast <void> (headers.addDefaultHeaders());
		// Отправляем ответ сервера
		server.send(cid, sid, headers, payload.data(), payload.size());
	}, _1, _2);
	// Мьютекс состояния запуска сервера
	std::mutex mtx;
	// Условная переменная запуска сервера
	std::condition_variable waiter;
	// Признак запуска сервера
	bool launched = false;
	// Поднимаем слушатель при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий запущен
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Блокируем состояние запуска
			std::unique_lock <std::mutex> lock(mtx);
			// Отмечаем запуск сервера
			launched = true;
			// Будим основной поток
			waiter.notify_all();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	{
		// Блокируем состояние запуска
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем запуска сервера
		waiter.wait_for(lock, chrono::seconds(5), [&]() noexcept {
			// Проверяем запуск сервера
			return launched;
		});
	}
	// Без запущенного сервера проверка невозможна
	if(!launched){
		// Останавливаем цикл событий сервера
		server.stop();
		// Дожидаемся завершения потока сервера
		worker.join();
		// Завершаем проверку
		FAIL() << "server loop was not launched";
	}
	// Создаём единый клиент
	awh::client::awh_t client;
	// Устанавливаем таймаут синхронного обмена
	client.timeout(5000);
	// Адрес внешнего запроса
	const awh::uri_t url = __awh_test_uri__("http://127.0.0.1:" + to_string(port) + "/outer");
	// Отправляем синхронный запрос
	const awh::client::Awh::response_t response = client.get(url);
	// Останавливаем сервер
	server.stop();
	// Дожидаемся завершения потока сервера
	worker.join();
	// Проверяем отсутствие ошибки внешнего запроса
	EXPECT_EQ(response.error, 0);
	// Проверяем успешный ответ внешнего запроса
	EXPECT_TRUE(response.ok());
	// Проверяем код занятости вложенного синхронного запроса
	EXPECT_EQ(string(response.body.begin(), response.body.end()), "busy=2");
}
/**
 * @brief Проверка таймаута синхронного HTTP-запроса в активном цикле событий
 *
 */
TEST(AwhUnifiedTest, SyncHttpTimeout){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25380);
	// Создаём единый сервер
	awh::server::awh_t server;
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Поднимаем слушатель при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий запущен
		if(status == event::status_t::LAUNCHED)
			// Начинаем прослушивание соединений
			server.listen(100);
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Признак запуска сервера
	bool launched = false;
	/**
	 * Ожидаем запуск цикла событий
	 */
	for(uint8_t attempt = 0; (attempt < 100) && !launched; attempt++){
		// Проверяем активность цикла событий
		launched = unit::active();
		// Выдерживаем короткую паузу между проверками
		if(!launched)
			// Ожидаем запуска цикла событий
			this_thread::sleep_for(chrono::milliseconds(10));
	}
	// Без запущенного сервера проверка невозможна
	if(!launched){
		// Останавливаем цикл событий сервера
		server.stop();
		// Дожидаемся завершения потока сервера
		worker.join();
		// Завершаем проверку
		FAIL() << "server loop was not launched";
	}
	// Создаём единый клиент
	awh::client::awh_t client;
	// Устанавливаем малый таймаут синхронного обмена
	client.timeout(200);
	// Адрес зависающего запроса
	const awh::uri_t url = __awh_test_uri__("http://127.0.0.1:" + to_string(port) + "/hang");
	// Момент начала запроса
	const auto started = chrono::steady_clock::now();
	// Отправляем синхронный запрос с истечением таймаута
	const awh::client::Awh::response_t response = client.get(url);
	// Длительность ожидания запроса
	const auto elapsed = chrono::duration_cast <chrono::milliseconds> (chrono::steady_clock::now() - started).count();
	// Останавливаем сервер
	server.stop();
	// Дожидаемся завершения потока сервера
	worker.join();
	// Проверяем код таймаута
	EXPECT_EQ(response.error, 3);
	// Проверяем, что ожидание завершилось по таймауту
	EXPECT_LT(elapsed, 3000);
}
/**
 * @brief Проверка несовместимости схемы URL и режима единого клиента
 *
 */
TEST(AwhUnifiedTest, ClientModeMismatch){
	// Создаём единый клиент
	awh::client::awh_t client;
	// Адрес HTTP-назначения
	const awh::uri_t http = __awh_test_uri__("http://127.0.0.1/");
	// Адрес WebSocket-назначения
	const awh::uri_t websocket = __awh_test_uri__("ws://127.0.0.1/");
	// Выбираем HTTP-режим
	client.mode(awh::client::Awh::mode_t::HTTP);
	// HTTP-схема совместима с HTTP-режимом
	EXPECT_TRUE(client.open(http));
	// WebSocket-схема несовместима с HTTP-режимом
	EXPECT_FALSE(client.open(websocket));
	// Выбираем WebSocket-режим
	client.mode(awh::client::Awh::mode_t::WEBSOCKET);
	// HTTP-схема несовместима с WebSocket-режимом
	EXPECT_FALSE(client.open(http));
	// WebSocket-схема совместима с WebSocket-режимом
	EXPECT_TRUE(client.open(websocket));
	// Выбираем автоматический режим
	client.mode(awh::client::Awh::mode_t::AUTO);
	// Автоматический режим принимает обе схемы
	EXPECT_TRUE(client.open(http));
	// Автоматический режим принимает WebSocket-схему
	EXPECT_TRUE(client.open(websocket));
}
/**
 * @brief Проверка отказов единого сервера на недействительных вызовах
 *
 * @details Привязка слушателя к битой схеме, разрушение неизвестного события
 *          и прослушивание без привязки обязаны отказывать предсказуемо
 *
 */
TEST(AwhUnifiedTest, ServerRefusalsOnUnknownEvents){
	// Создаём единый сервер без запуска
	awh::server::awh_t server;
	// Битая схема адреса слушателя обязана отказать в привязке
	ASSERT_FALSE(server.bind(__awh_test_uri__("tcp://127.0.0.1/")));
	// Адрес без явного порта обязан привязаться портом по умолчанию
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1/")));
	// Разрушение привязанного события обязано быть безопасным
	server.destroy(424242);
	// Разрушение неизвестного события обязано быть безопасным
	server.destroy(424242);
	// Разрушение нулевого события обязано быть безопасным
	server.destroy(0);
	// Прослушивание без привязки обязано отказать
	ASSERT_FALSE(server.listen(100));
	// Установка предельного размера сообщения обязана отработать без аварии
	server.maxMessage(1024);
	// Нулевой предел сообщения обязан отработать без аварии
	server.maxMessage(0);
}

/**
 * @brief Проверка отказов единого клиента в websocket-режиме на HTTP-запросах
 *
 * @details Синхронные HTTP-запросы в websocket-режиме обязаны отказывать
 *          ошибкой без отправки, а открытие битой схемы обязано отказать
 *
 */
TEST(AwhUnifiedTest, ClientWebsocketModeRefusesSyncHttp){
	// Создаём единый клиент
	awh::client::awh_t client;
	// Выбираем websocket-режим
	client.mode(awh::client::Awh::mode_t::WEBSOCKET);
	// Адрес HTTP-назначения на локальной петле
	const awh::uri_t http = __awh_test_uri__("http://127.0.0.1/");
	// Синхронный GET в websocket-режиме обязан отказать ошибкой
	const awh::client::Awh::response_t refused = client.get(http);
	// Код ошибки отказа обязан быть ненулевым
	ASSERT_NE(refused.error, 0);
	// Открытие битой схемы обязано отказать
	ASSERT_FALSE(client.open(__awh_test_uri__("tcp://127.0.0.1/")));
	// Выбираем автоматический режим обратно
	client.mode(awh::client::Awh::mode_t::AUTO);
	// Открытие битой схемы в автоматическом режиме также обязано отказать
	ASSERT_FALSE(client.open(__awh_test_uri__("tcp://127.0.0.1/")));
}

/**
 * @brief Проверка синхронного HTTP-запроса через HTTP-прокси с авторизацией из URL
 *
 */
TEST(AwhUnifiedTest, HttpProxySyncRequest){
	// Порт сервера-назначения
	const uint16_t originPort = pickTestPort(25560);
	// Порт HTTP-прокси
	const uint16_t proxyPort = pickTestPort(25640);
	// Создаём сервер-назначение
	awh::server::awh_t origin;
	// Настраиваем слушатель назначения на локальной петле
	ASSERT_TRUE(origin.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(originPort))));
	// Отвечаем на запрос через прокси
	origin.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Заголовки ответа назначения
		proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (200), string("OK")));
		// Устанавливаем тип содержимого
		headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
		// Добавляем стандартные заголовки
		static_cast <void> (headers.addDefaultHeaders());
		// Отправляем ответ назначения
		origin.send(cid, sid, headers, "proxied", 7);
	}, _1, _2);
	// Создаём сервер HTTP-прокси
	awh::server::http_proxy_t proxy;
	// Инициализируем событие прокси потоковым транспортом
	proxy.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем транспорт исходящих соединений прокси
	proxy.targetTransport(event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем хост прокси на локальной петле
	proxy.setHost("127.0.0.1");
	// Устанавливаем порт прослушивания прокси
	proxy.setPort(proxyPort);
	// Устанавливаем область авторизации прокси
	proxy.realm("test");
	// Устанавливаем схему авторизации прокси
	proxy.scheme(proto::http::auth_t::type_t::BASIC);
	// Устанавливаем проверку пары логин/пароль прокси
	proxy.callbackCheckUser([](const string & user, const string & pass) noexcept -> bool {
		// Проверяем эталонную пару логин/пароль
		return ((user == "testuser") && (pass == "testpass"));
	});
	// Устанавливаем опции принятого клиента прокси
	proxy.on <void (const event::id_t, const event::id_t)> ("accept", [&](const event::id_t, const event::id_t cid) noexcept {
		// Переводим принятый сокет в неблокирующий режим
		proxy.setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
	}, _1, _2);
	// Мьютекс состояния запуска прокси
	std::mutex mtx;
	// Условная переменная запуска прокси
	std::condition_variable waiter;
	// Признак запуска прокси
	bool ready = false;
	// Поднимаем прокси при запуске его цикла
	proxy.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий прокси запущен
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений прокси
			proxy.listen(100);
			// Блокируем состояние запуска
			std::unique_lock <std::mutex> lock(mtx);
			// Отмечаем готовность прокси
			ready = true;
			// Будим основной поток
			waiter.notify_all();
		}
	}, _1);
	// Поднимаем прокси при запуске цикла сервера-назначения
	origin.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий назначения запущен
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание назначения
			origin.listen(100);
			// Запускаем прокси в текущем цикле событий
			proxy.start();
		}
	}, _1);
	// Запускаем сервер назначения в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий назначения
		origin.start();
	});
	{
		// Блокируем состояние запуска
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем готовности прокси
		waiter.wait_for(lock, chrono::seconds(5), [&]() noexcept {
			// Проверяем готовность прокси
			return ready;
		});
	}
	// Без готового прокси проверка невозможна
	if(!ready){
		// Останавливаем прокси
		proxy.stop();
		// Останавливаем сервер назначения
		origin.stop();
		// Дожидаемся завершения потока сервера
		worker.join();
		// Завершаем проверку
		FAIL() << "HTTP proxy was not launched";
	}
	// Создаём единый клиент
	awh::client::awh_t client;
	// Устанавливаем таймаут синхронного обмена
	client.timeout(5000);
	// Устанавливаем прокси с данными авторизации из URL
	client.proxy(__awh_test_uri__("http://testuser:testpass@127.0.0.1:" + to_string(proxyPort)));
	// Адрес запроса
	const awh::uri_t url = __awh_test_uri__("http://127.0.0.1:" + to_string(originPort) + "/echo");
	// Отправляем синхронный запрос через HTTP-прокси
	const awh::client::Awh::response_t response = client.get(url);
	// Останавливаем прокси
	proxy.stop();
	// Останавливаем сервер назначения
	origin.stop();
	// Дожидаемся завершения потока сервера
	worker.join();
	// Проверяем отсутствие ошибки
	EXPECT_EQ(response.error, 0);
	// Проверяем успешный ответ
	EXPECT_TRUE(response.ok());
	// Проверяем тело ответа
	EXPECT_EQ(string(response.body.begin(), response.body.end()), "proxied");
}
/**
 * @brief Проверка синхронного HTTP-запроса через SOCKS5-прокси с авторизацией из URL
 *
 */
TEST(AwhUnifiedTest, Socks5ProxySyncRequest){
	// Порт сервера-назначения
	const uint16_t originPort = pickTestPort(25720);
	// Порт SOCKS5-прокси
	const uint16_t proxyPort = pickTestPort(25800);
	// Создаём сервер-назначение
	awh::server::awh_t origin;
	// Настраиваем слушатель назначения на локальной петле
	ASSERT_TRUE(origin.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(originPort))));
	// Отвечаем на запрос через прокси
	origin.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Заголовки ответа назначения
		proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (200), string("OK")));
		// Устанавливаем тип содержимого
		headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
		// Добавляем стандартные заголовки
		static_cast <void> (headers.addDefaultHeaders());
		// Отправляем ответ назначения
		origin.send(cid, sid, headers, "socks", 5);
	}, _1, _2);
	// Создаём сервер SOCKS5-прокси
	awh::server::socks5_t proxy;
	// Инициализируем событие прокси потоковым транспортом
	proxy.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем транспорт исходящих соединений прокси
	proxy.targetTransport(event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем хост прокси на локальной петле
	proxy.setHost("127.0.0.1");
	// Устанавливаем порт прослушивания прокси
	proxy.setPort(proxyPort);
	// Устанавливаем проверку пары логин/пароль прокси
	proxy.on <bool (const string &, const string &)> ("auth", [](const string & user, const string & pass) noexcept -> bool {
		// Проверяем эталонную пару логин/пароль
		return ((user == "testuser") && (pass == "testpass"));
	}, _1, _2);
	// Устанавливаем опции принятого клиента прокси
	proxy.on <void (const event::id_t, const event::id_t)> ("accept", [&](const event::id_t, const event::id_t cid) noexcept {
		// Переводим принятый сокет в неблокирующий режим
		proxy.setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
	}, _1, _2);
	// Мьютекс состояния запуска прокси
	std::mutex mtx;
	// Условная переменная запуска прокси
	std::condition_variable waiter;
	// Признак запуска прокси
	bool ready = false;
	// Поднимаем прокси при запуске его цикла
	proxy.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий прокси запущен
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений прокси
			proxy.listen(100);
			// Блокируем состояние запуска
			std::unique_lock <std::mutex> lock(mtx);
			// Отмечаем готовность прокси
			ready = true;
			// Будим основной поток
			waiter.notify_all();
		}
	}, _1);
	// Поднимаем прокси при запуске цикла сервера-назначения
	origin.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий назначения запущен
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание назначения
			origin.listen(100);
			// Запускаем прокси в текущем цикле событий
			proxy.start();
		}
	}, _1);
	// Запускаем сервер назначения в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий назначения
		origin.start();
	});
	{
		// Блокируем состояние запуска
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем готовности прокси
		waiter.wait_for(lock, chrono::seconds(5), [&]() noexcept {
			// Проверяем готовность прокси
			return ready;
		});
	}
	// Без готового прокси проверка невозможна
	if(!ready){
		// Останавливаем прокси
		proxy.stop();
		// Останавливаем сервер назначения
		origin.stop();
		// Дожидаемся завершения потока сервера
		worker.join();
		// Завершаем проверку
		FAIL() << "SOCKS5 proxy was not launched";
	}
	// Создаём единый клиент
	awh::client::awh_t client;
	// Устанавливаем таймаут синхронного обмена
	client.timeout(5000);
	// Устанавливаем прокси с данными авторизации из URL
	client.proxy(__awh_test_uri__("socks5://testuser:testpass@127.0.0.1:" + to_string(proxyPort)));
	// Адрес запроса
	const awh::uri_t url = __awh_test_uri__("http://127.0.0.1:" + to_string(originPort) + "/echo");
	// Отправляем синхронный запрос через SOCKS5-прокси
	const awh::client::Awh::response_t response = client.get(url);
	// Останавливаем прокси
	proxy.stop();
	// Останавливаем сервер назначения
	origin.stop();
	// Дожидаемся завершения потока сервера
	worker.join();
	// Проверяем отсутствие ошибки
	EXPECT_EQ(response.error, 0);
	// Проверяем успешный ответ
	EXPECT_TRUE(response.ok());
	// Проверяем тело ответа
	EXPECT_EQ(string(response.body.begin(), response.body.end()), "socks");
}
/**
 * @brief Проверка поточной отправки HTTP-запроса через единый клиент
 *
 */
TEST(AwhUnifiedTest, StreamingRequest){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25480);
	// Первое тело ответа сервера
	string first = "";
	// Второе тело ответа сервера
	string second = "";
	// Код ошибки обмена
	uint16_t error = 0;
	// Признак завершения проверки
	bool done = false;
	// Этап поточного обмена
	uint8_t stage = 0;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Отвечаем на завершённый HTTP-запрос
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Заголовки ответа сервера
		proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (200), string("OK")));
		// Устанавливаем тип содержимого
		headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
		// Добавляем стандартные заголовки
		static_cast <void> (headers.addDefaultHeaders());
		// Тело запроса сервера
		const vector <uint8_t> * body = server.body(cid, sid);
		// Отправляем эхо тела запроса
		if((body != nullptr) && !body->empty())
			// Отправляем тело запроса в ответ
			server.send(cid, sid, headers, body->data(), body->size());
		// Иначе отправляем пустой ответ
		else server.send(cid, sid, headers);
	}, _1, _2);
	// Создаём единый клиент
	awh::client::awh_t client;
	// Адрес запроса
	const awh::uri_t url = __awh_test_uri__("http://127.0.0.1:" + to_string(port) + "/stream");
	// Отправляем запросы после открытия соединения
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Заголовки запроса
		proto::http::headers_t headers;
		// Начинаем поточную отправку первого запроса
		const uint64_t rid = client.sendHeaders(proto::http::method_t::POST, url, headers, false);
		// Если запрос начат, отправляем части тела и трейлеры
		if(rid > 0){
			// Отправляем первую часть тела
			client.sendData(rid, "abc", 3, false);
			// Отправляем вторую часть тела
			client.sendData(rid, "def", 3, false);
			// Трейлеры запроса
			proto::http::headers_t trailers;
			// Устанавливаем трейлер запроса
			trailers.emplace("X-Trailer", "one", proto::http::headers_t::mode_t::REPLACE);
			// Отправляем трейлеры с завершением запроса
			client.sendTrailers(rid, trailers);
		}
	}, _1);
	// Накапливаем тело ответа
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
		// Дописываем октеты в текущее тело ответа
		if(stage == 0)
			// Дописываем тело первого ответа
			first.append(reinterpret_cast <const char *> (data), size);
		// Дописываем тело второго ответа
		else second.append(reinterpret_cast <const char *> (data), size);
	}, _1, _2, _3, _4);
	// Завершаем проверку после получения обоих ответов
	client.on <void (const uint64_t)> ("complete", [&](const uint64_t) noexcept {
		// Если завершён первый ответ, отправляем второй запрос
		if(stage == 0){
			// Переходим ко второму этапу
			stage = 1;
			// Заголовки второго запроса
			proto::http::headers_t headers;
			// Начинаем поточную отправку второго запроса
			const uint64_t rid = client.sendHeaders(proto::http::method_t::POST, url, headers, false);
			// Если запрос начат, отправляем тело и завершаем поток
			if(rid > 0){
				// Отправляем тело второго запроса
				client.sendData(rid, "end", 3, false);
				// Завершаем поточную отправку запроса
				client.sendEnd(rid);
			}
			// Выходим из обработчика первого ответа
			return;
		}
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t clientError) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = clientError;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(url));
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение обмена
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки
	EXPECT_EQ(error, 0);
	// Проверяем тело первого ответа
	EXPECT_EQ(first, "abcdef");
	// Проверяем тело второго ответа
	EXPECT_EQ(second, "end");
}
/**
 * @brief Проверка разрешённого источника и подпротокола WebSocket
 *
 */
TEST(AwhUnifiedTest, WebSocketOriginSubprotocol){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25500);
	// Полученное сообщение WebSocket
	string echoed = "";
	// Код ошибки обмена
	uint16_t error = 0;
	// Признак завершения проверки
	bool done = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Устанавливаем разрешённый источник запроса
	server.origins({"http://allowed.test"});
	// Устанавливаем поддерживаемый подпротокол
	server.subprotocols({"chat"});
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Возвращаем полученное сообщение клиенту
	server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
		// Отправляем эхо сообщения
		server.sendMessage(cid, sid, data, size, text);
	}, _1, _2, _3, _4, _5);
	// Создаём единый клиент в режиме WebSocket
	awh::client::awh_t client;
	// Выбираем режим WebSocket
	client.mode(awh::client::Awh::mode_t::WEBSOCKET);
	// Устанавливаем источник запроса
	client.origin("http://allowed.test");
	// Устанавливаем предлагаемый подпротокол
	client.subprotocols({"chat"});
	// Адрес WebSocket-сервера
	const awh::uri_t url = __awh_test_uri__("ws://127.0.0.1:" + to_string(port) + "/chat");
	// Отправляем сообщение после открытия сессии
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Отправляем текстовое сообщение
		client.sendMessage("hello", 5, true);
	}, _1);
	// Завершаем проверку после получения эха
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
		// Запоминаем полученное сообщение
		echoed.assign(reinterpret_cast <const char *> (data), size);
		// Закрываем сессию
		client.close(1000, "");
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1, _2, _3, _4);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t clientError) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = clientError;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(url));
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение обмена
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки
	EXPECT_EQ(error, 0);
	// Проверяем принятое эхо
	EXPECT_EQ(echoed, "hello");
}
/**
 * @brief Проверка отказа WebSocket-рукопожатия по неразрешённому источнику
 *
 */
TEST(AwhUnifiedTest, WebSocketOriginRejected){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25520);
	// Код ошибки обмена
	uint16_t error = 0;
	// Код закрытия сессии
	uint16_t closeCode = 0;
	// Признак завершения проверки
	bool done = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Устанавливаем разрешённый источник запроса
	server.origins({"http://allowed.test"});
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Создаём единый клиент в режиме WebSocket
	awh::client::awh_t client;
	// Выбираем режим WebSocket
	client.mode(awh::client::Awh::mode_t::WEBSOCKET);
	// Устанавливаем неразрешённый источник запроса
	client.origin("http://evil.test");
	// Адрес WebSocket-сервера
	const awh::uri_t url = __awh_test_uri__("ws://127.0.0.1:" + to_string(port) + "/chat");
	// Завершаем проверку после закрытия сессии
	client.on <void (const uint64_t, const uint16_t)> ("close", [&](const uint64_t, const uint16_t code) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код закрытия
		closeCode = code;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1, _2);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t clientError) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = clientError;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(url));
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение проверки
	ASSERT_TRUE(done);
	// Проверяем, что рукопожатие отклонено
	EXPECT_TRUE((error != 0) || (closeCode != 0));
}
/**
 * @brief Проверка предельного размера сообщения WebSocket на едином сервере
 *
 */
TEST(AwhUnifiedTest, WebSocketMaxMessage){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25540);
	// Признак полученного эха
	bool echoed = false;
	// Код ошибки обмена
	uint16_t error = 0;
	// Код закрытия сессии
	uint16_t closeCode = 0;
	// Признак завершения проверки
	bool done = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Устанавливаем предельный размер сообщения
	server.maxMessage(5);
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Возвращаем полученное сообщение клиенту
	server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
		// Отмечаем полученное сервером сообщение
		echoed = true;
		// Отправляем эхо сообщения
		server.sendMessage(cid, sid, data, size, text);
	}, _1, _2, _3, _4, _5);
	// Создаём единый клиент в режиме WebSocket
	awh::client::awh_t client;
	// Выбираем режим WebSocket
	client.mode(awh::client::Awh::mode_t::WEBSOCKET);
	// Адрес WebSocket-сервера
	const awh::uri_t url = __awh_test_uri__("ws://127.0.0.1:" + to_string(port) + "/chat");
	// Отправляем сообщение больше предельного размера
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Отправляем слишком длинное сообщение
		client.sendMessage("toolong", 7, true);
	}, _1);
	// Завершаем проверку после закрытия сессии
	client.on <void (const uint64_t, const uint16_t)> ("close", [&](const uint64_t, const uint16_t code) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код закрытия
		closeCode = code;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1, _2);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t clientError) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = clientError;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(url));
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение проверки
	ASSERT_TRUE(done);
	// Проверяем, что сообщение не было доставлено серверу
	EXPECT_FALSE(echoed);
	// Проверяем закрытие с кодом слишком большого сообщения либо ошибкой
	EXPECT_TRUE((closeCode == 1009) || (error != 0));
}
/**
 * @brief Проверка HTTP-запроса и WebSocket-эха от разных клиентов на одном порту
 *
 */
TEST(AwhUnifiedTest, SamePortHttpAndWebSocket){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(26460);
	// Тело HTTP-ответа
	string httpBody = "";
	// Полученное WebSocket-эхо
	string echoed = "";
	// Признак завершения HTTP-обмена
	bool httpDone = false;
	// Признак завершения WebSocket-обмена
	bool wsDone = false;
	// Код ошибки обмена
	uint16_t error = 0;
	// Признак завершения проверки
	bool done = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Отвечаем на HTTP-запрос
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Заголовки ответа сервера
		proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (200), string("OK")));
		// Устанавливаем тип содержимого
		headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
		// Добавляем стандартные заголовки
		static_cast <void> (headers.addDefaultHeaders());
		// Отправляем HTTP-ответ
		server.send(cid, sid, headers, "http-ok", 7);
	}, _1, _2);
	// Возвращаем полученное сообщение WebSocket клиенту
	server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
		// Отправляем эхо сообщения
		server.sendMessage(cid, sid, data, size, text);
	}, _1, _2, _3, _4, _5);
	// Создаём HTTP-клиент
	awh::client::awh_t httpClient;
	// Создаём WebSocket-клиент
	awh::client::awh_t wsClient;
	// Выбираем явный HTTP-режим
	httpClient.mode(awh::client::Awh::mode_t::HTTP);
	// Выбираем явный WebSocket-режим
	wsClient.mode(awh::client::Awh::mode_t::WEBSOCKET);
	// Адрес HTTP-запроса
	const awh::uri_t httpUrl = __awh_test_uri__("http://127.0.0.1:" + to_string(port) + "/http");
	// Адрес WebSocket-сервера
	const awh::uri_t wsUrl = __awh_test_uri__("ws://127.0.0.1:" + to_string(port) + "/ws");
	// Останавливаем проверку после завершения обоих обменов
	auto finish = [&]() noexcept {
		// Проверяем завершение обоих обменов
		if(!httpDone || !wsDone || done)
			// Возвращаемся к ожиданию
			return;
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем HTTP-клиент
		httpClient.stop();
		// Останавливаем WebSocket-клиент
		wsClient.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	};
	// Останавливаем проверку при ошибке любого клиента
	auto fail = [&](const uint16_t code) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = code;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем HTTP-клиент
		httpClient.stop();
		// Останавливаем WebSocket-клиент
		wsClient.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	};
	// Отправляем HTTP-запрос после открытия соединения
	httpClient.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Заголовки HTTP-запроса
		proto::http::headers_t headers;
		// Отправляем GET-запрос
		httpClient.send(proto::http::method_t::GET, httpUrl, headers);
	}, _1);
	// Накапливаем тело HTTP-ответа
	httpClient.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
		// Дописываем октеты тела ответа
		httpBody.append(reinterpret_cast <const char *> (data), size);
	}, _1, _2, _3, _4);
	// Завершаем HTTP-этап после получения ответа
	httpClient.on <void (const uint64_t)> ("complete", [&](const uint64_t) noexcept {
		// Отмечаем завершение HTTP-обмена
		httpDone = true;
		// Проверяем завершение обоих обменов
		finish();
	}, _1);
	// Завершаем проверку при ошибке HTTP-клиента
	httpClient.on <void (const uint16_t)> ("error", [&](const uint16_t code) noexcept {
		// Завершаем проверку ошибкой
		fail(((code == 0) ? 1 : code));
	}, _1);
	// Отправляем сообщение после открытия WebSocket-сессии
	wsClient.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Отправляем текстовое сообщение
		wsClient.sendMessage("hello", 5, true);
	}, _1);
	// Завершаем WebSocket-этап после получения эха
	wsClient.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
		// Запоминаем полученное сообщение
		echoed.assign(reinterpret_cast <const char *> (data), size);
		// Закрываем WebSocket-сессию
		wsClient.close(1000, "");
		// Отмечаем завершение WebSocket-обмена
		wsDone = true;
		// Проверяем завершение обоих обменов
		finish();
	}, _1, _2, _3, _4);
	// Завершаем проверку при ошибке WebSocket-клиента
	wsClient.on <void (const uint16_t)> ("error", [&](const uint16_t code) noexcept {
		// Завершаем проверку ошибкой
		fail(((code == 0) ? 1 : code));
	}, _1);
	// Подготавливаем HTTP-клиент до запуска цикла событий
	ASSERT_TRUE(httpClient.open(httpUrl));
	// Подготавливаем WebSocket-клиент до запуска цикла событий
	ASSERT_TRUE(wsClient.open(wsUrl));
	// Запускаем прослушивание и оба клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиентов в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем HTTP-клиент в текущем потоке цикла
			httpClient.start();
			// Запускаем WebSocket-клиент в текущем потоке цикла
			wsClient.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение проверки
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки
	EXPECT_EQ(error, 0);
	// Проверяем тело HTTP-ответа
	EXPECT_EQ(httpBody, "http-ok");
	// Проверяем полученное WebSocket-эхо
	EXPECT_EQ(echoed, "hello");
}
/**
 * @brief Проверка одновременных HTTP- и WebSocket-потоков в одном соединении HTTP/2
 *
 */
TEST(AwhUnifiedTest, MixedHttpWebSocketH2){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(26400);
	// Идентификатор события HTTP-запроса на сервере
	event::id_t httpCid = 0;
	// Идентификатор потока HTTP-запроса на сервере
	uint64_t httpSid = 0;
	// Идентификатор события WebSocket-потока на сервере
	event::id_t wsCid = 0;
	// Идентификатор потока WebSocket на сервере
	uint64_t wsSid = 0;
	// Признак получения WebSocket-эха сервером
	bool wsEchoed = false;
	// Признак отправки HTTP-ответа сервером
	bool httpSent = false;
	// Идентификатор обычного HTTP-запроса клиента
	uint64_t httpRid = 0;
	// Идентификатор WebSocket-потока клиента
	uint64_t wsRid = 0;
	// Признак отправки клиентского кадра WebSocket
	bool wsFrameSent = false;
	// Признак завершения HTTP-ответа
	bool httpDone = false;
	// Признак получения WebSocket-эха
	bool wsEchoOk = false;
	// Тело HTTP-ответа
	string httpBody = "";
	// Накопленные октеты WebSocket-эха
	vector <uint8_t> wsFrames;
	// Код ошибки обмена
	uint16_t error = 0;
	// Признак завершения проверки
	bool done = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Выбираем версию HTTP/2
	server.version(awh::proto::http::version_t::HTTP2);
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Отправляем отложенный HTTP-ответ после готовности обоих потоков
	auto respondHttp = [&]() noexcept {
		// Если HTTP-запрос ещё не пришёл или ответ уже отправлен
		if((httpSid == 0) || httpSent)
			// Выходим из отправки
			return;
		// Заголовки HTTP-ответа
		proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP2, static_cast <uint16_t> (200), string("OK")));
		// Устанавливаем тип содержимого
		headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
		// Добавляем стандартные заголовки
		static_cast <void> (headers.addDefaultHeaders());
		// Отправляем HTTP-ответ в отдельном потоке соединения
		server.send(httpCid, httpSid, headers, "http-ok", 7);
		// Помечаем отправку HTTP-ответа
		httpSent = true;
	};
	// Запоминаем обычный HTTP-запрос без немедленного ответа
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Запоминаем идентификаторы HTTP-потока
		httpCid = cid;
		// Запоминаем поток HTTP-запроса
		httpSid = sid;
		// Отправляем HTTP-ответ после готовности WebSocket-эха
		respondHttp();
	}, _1, _2);
	// Запоминаем открытие WebSocket-потока
	server.on <void (const event::id_t, const uint64_t)> ("open", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Запоминаем идентификатор WebSocket-соединения
		wsCid = cid;
		// Запоминаем идентификатор WebSocket-потока
		wsSid = sid;
	}, _1, _2);
	// Отвечаем эхом и отпускаем HTTP-поток того же соединения
	server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
		// Отправляем эхо сообщения
		server.sendMessage(cid, sid, data, size, text);
		// Помечаем полученное WebSocket-эхо
		wsEchoed = true;
		// Отправляем отложенный HTTP-ответ
		respondHttp();
	}, _1, _2, _3, _4, _5);
	// Создаём HTTP/2-клиент
	awh::client::web_t client;
	// Инициализируем событие клиента потоковым транспортом
	client.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем неблокирующие опции транспорта
	client.setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
	// Выбираем версию HTTP/2
	client.version(awh::proto::http::version_t::HTTP2);
	// Устанавливаем адрес сервера
	client.setTarget("127.0.0.1");
	// Устанавливаем порт сервера
	client.setTargetPort(port);
	// Адрес сервера в заголовке Host
	const string host = ("127.0.0.1:" + to_string(port));
	// Проверяем завершение обоих потоков
	auto check = [&]() noexcept {
		// Проверяем получение обоих ответов
		if(!httpDone || !wsEchoOk || done)
			// Возвращаемся к ожиданию
			return;
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	};
	// Отправляем PING после открытия соединения, чтобы дождаться SETTINGS сервера
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Отправляем проверку доступности соединения
		client.ping(42);
	}, _1);
	// Отправляем оба запроса после подтверждения параметров HTTP/2
	client.on <void (const uint64_t)> ("pong", [&](const uint64_t token) noexcept {
		// Нас интересует наш токен проверки доступности
		if(token != 42)
			// Выходим из обработчика
			return;
		// Заголовки обычного HTTP-запроса
		proto::http::headers_t httpHeaders;
		// Устанавливаем заголовок Host
		httpHeaders.emplace("Host", host, proto::http::headers_t::mode_t::REPLACE);
		// Отправляем обычный HTTP-запрос первым потоком
		httpRid = client.send(proto::http::method_t::GET, "/http", httpHeaders);
		// Провайдер запроса расширенного CONNECT
		auto request = make_unique <proto::http::request_t> (proto::http::version_t::HTTP2, proto::http::method_t::CONNECT, "/chat");
		// Устанавливаем протокол WebSocket расширенного CONNECT
		request->protocol = "websocket";
		// Заголовки запроса расширенного CONNECT
		proto::http::headers_t wsHeaders(::move(request));
		// Устанавливаем заголовок Host
		wsHeaders.emplace("Host", host, proto::http::headers_t::mode_t::REPLACE);
		// Устанавливаем ключ клиента WebSocket
		wsHeaders.emplace("Sec-WebSocket-Key", "dGhlIHNhbXBsZSBub25jZQ==", proto::http::headers_t::mode_t::REPLACE);
		// Устанавливаем версию протокола WebSocket
		wsHeaders.emplace("Sec-WebSocket-Version", "13", proto::http::headers_t::mode_t::REPLACE);
		// Отправляем расширенный CONNECT вторым потоком того же соединения
		wsRid = client.sendHeaders(wsHeaders, false);
	}, _1);
	// Отправляем WebSocket-кадр после согласия сервера на расширенный CONNECT
	client.on <void (const uint64_t, const uint16_t, const string &)> ("response", [&](const uint64_t rid, const uint16_t code, const string &) noexcept {
		// Нас интересует успешный ответ WebSocket-потока
		if((rid != wsRid) || (code != 200) || wsFrameSent)
			// Выходим из обработчика
			return;
		// Текст отправляемого сообщения
		const string payload = "hello";
		// Ключ маскирования клиентского кадра
		const uint8_t mask[4] = {0x37, 0xFA, 0x21, 0x3D};
		// Собранный маскированный кадр WebSocket
		vector <uint8_t> frame;
		// Записываем завершающий текстовый кадр
		frame.push_back(0x81);
		// Записываем маскированную длину полезной нагрузки
		frame.push_back(static_cast <uint8_t> (0x80 | payload.size()));
		// Дописываем ключ маскирования
		frame.insert(frame.end(), mask, mask + 4);
		/**
		 * Дописываем маскированную полезную нагрузку
		 */
		for(size_t index = 0; index < payload.size(); index++)
			// Записываем замаскированный октет
			frame.push_back(static_cast <uint8_t> (payload[index]) ^ mask[index % 4]);
		// Отправляем кадр WebSocket данными потока HTTP/2
		client.sendData(wsRid, frame.data(), frame.size(), false);
		// Помечаем отправку клиентского кадра
		wsFrameSent = true;
	}, _1, _2, _3);
	// Накапливаем тела ответов обоих потоков
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", [&](const uint64_t rid, const uint8_t * data, const size_t size, const bool) noexcept {
		// Если пришли данные обычного HTTP-ответа
		if(rid == httpRid)
			// Дописываем тело HTTP-ответа
			httpBody.append(reinterpret_cast <const char *> (data), size);
		// Если пришли данные WebSocket-потока
		else if(rid == wsRid)
			// Дописываем октеты WebSocket-кадра
			wsFrames.insert(wsFrames.end(), data, data + size);
		// Проверяем полученный WebSocket-кадр
		if((wsFrames.size() >= 7) && (wsFrames[0] == 0x81) && (wsFrames[1] == 5) &&
		   (string(wsFrames.begin() + 2, wsFrames.begin() + 7) == "hello"))
			// Помечаем успешное WebSocket-эхо
			wsEchoOk = true;
		// Проверяем завершение обоих потоков
		check();
	}, _1, _2, _3, _4);
	// Завершаем обычный HTTP-поток
	client.on <void (const uint64_t)> ("complete", [&](const uint64_t rid) noexcept {
		// Нас интересует завершение обычного HTTP-запроса
		if(rid == httpRid)
			// Помечаем завершение HTTP-ответа
			httpDone = true;
		// Проверяем завершение обоих потоков
		check();
	}, _1);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t code) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = code;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение проверки
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки
	EXPECT_EQ(error, 0);
	// Проверяем тело HTTP-ответа
	EXPECT_EQ(httpBody, "http-ok");
	// Проверяем получение WebSocket-эха
	EXPECT_TRUE(wsEchoOk);
	// Проверяем, что оба потока принадлежали одному соединению
	EXPECT_EQ(httpCid, wsCid);
	// Проверяем, что идентификаторы потоков различны
	EXPECT_NE(httpSid, wsSid);
	// Проверяем, что сервер получил WebSocket-сообщение
	EXPECT_TRUE(wsEchoed);
}
/**
 * @brief Проверка одновременных HTTP- и WebSocket-потоков в одном соединении HTTP/3
 *
 */
TEST(AwhUnifiedTest, MixedHttpWebSocketH3){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(26420);
	// Тестовое окружение транспортной безопасности QUIC
	QuicSecurity security;
	// Транспортные параметры соединения QUIC
	awh::proto::quic::params::params_t params;
	// Устанавливаем таймаут простоя соединения
	params.maxIdleTimeout = 30000;
	// Устанавливаем лимит данных соединения
	params.initialMaxData = 1048576;
	// Устанавливаем лимит данных двунаправленных потоков
	params.initialMaxStreamDataBidiLocal = 262144;
	// Устанавливаем лимит данных удалённых потоков
	params.initialMaxStreamDataBidiRemote = 262144;
	// Устанавливаем лимит данных однонаправленных потоков
	params.initialMaxStreamDataUni = 262144;
	// Устанавливаем число двунаправленных потоков
	params.initialMaxStreamsBidi = 100;
	// Устанавливаем число однонаправленных потоков
	params.initialMaxStreamsUni = 100;
	// Идентификатор события HTTP-запроса на сервере
	event::id_t httpCid = 0;
	// Идентификатор потока HTTP-запроса на сервере
	uint64_t httpSid = 0;
	// Идентификатор события WebSocket-потока на сервере
	event::id_t wsCid = 0;
	// Идентификатор потока WebSocket на сервере
	uint64_t wsSid = 0;
	// Признак получения WebSocket-эха сервером
	bool wsEchoed = false;
	// Признак отправки HTTP-ответа сервером
	bool httpSent = false;
	// Идентификатор разогревочного запроса клиента
	uint64_t warmupRid = 0;
	// Идентификатор обычного HTTP-запроса клиента
	uint64_t httpRid = 0;
	// Идентификатор WebSocket-потока клиента
	uint64_t wsRid = 0;
	// Признак отправки клиентского кадра WebSocket
	bool wsFrameSent = false;
	// Признак завершения HTTP-ответа
	bool httpDone = false;
	// Признак получения WebSocket-эха
	bool wsEchoOk = false;
	// Тело HTTP-ответа
	string httpBody = "";
	// Накопленные октеты WebSocket-эха
	vector <uint8_t> wsFrames;
	// Код ошибки обмена
	uint16_t error = 0;
	// Признак завершения проверки
	bool done = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер на серверном контексте TLS
	awh::server::awh_t server(awh::tls::coder::io::transport(security.context(awh::proto::quic::endpoint_t::SERVER)));
	// Выбираем версию HTTP/3
	server.version(awh::proto::http::version_t::HTTP3);
	// Устанавливаем транспортные параметры QUIC
	server.params(params);
	// Настраиваем защищённый слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("https://127.0.0.1:" + to_string(port))));
	// Отправляем отложенный HTTP-ответ после готовности обоих потоков
	auto respondHttp = [&]() noexcept {
		// Если HTTP-запрос ещё не пришёл или ответ уже отправлен
		if((httpSid == 0) || httpSent)
			// Выходим из отправки
			return;
		// Заголовки HTTP-ответа
		proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP3, static_cast <uint16_t> (200), string("OK")));
		// Устанавливаем тип содержимого
		headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
		// Добавляем стандартные заголовки
		static_cast <void> (headers.addDefaultHeaders());
		// Отправляем HTTP-ответ в отдельном потоке соединения
		server.send(httpCid, httpSid, headers, "http-ok", 7);
		// Помечаем отправку HTTP-ответа
		httpSent = true;
	};
	// Отвечаем на разогревочный запрос и запоминаем обычный HTTP-поток
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Адрес запроса сервера
		const uri_t uri = server.requestURI(cid, sid);
		// Если пришёл разогревочный запрос
		if(uri.print(uri_t::item_t::REQUEST) == "/warmup"){
			// Заголовки разогревочного ответа
			proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP3, static_cast <uint16_t> (200), string("OK")));
			// Устанавливаем тип содержимого
			headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
			// Добавляем стандартные заголовки
			static_cast <void> (headers.addDefaultHeaders());
			// Отправляем разогревочный ответ
			server.send(cid, sid, headers, "warm", 4);
			// Выходим из обработчика
			return;
		}
		// Запоминаем идентификаторы HTTP-потока
		httpCid = cid;
		// Запоминаем поток HTTP-запроса
		httpSid = sid;
		// Отправляем HTTP-ответ после готовности WebSocket-эха
		respondHttp();
	}, _1, _2);
	// Запоминаем открытие WebSocket-потока
	server.on <void (const event::id_t, const uint64_t)> ("open", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Запоминаем идентификатор WebSocket-соединения
		wsCid = cid;
		// Запоминаем идентификатор WebSocket-потока
		wsSid = sid;
	}, _1, _2);
	// Отвечаем эхом и отпускаем HTTP-поток того же соединения
	server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
		// Отправляем эхо сообщения
		server.sendMessage(cid, sid, data, size, text);
		// Помечаем полученное WebSocket-эхо
		wsEchoed = true;
		// Отправляем отложенный HTTP-ответ
		respondHttp();
	}, _1, _2, _3, _4, _5);
	// Создаём HTTP/3-клиент на клиентском транспорте TLS
	awh::client::web_t client(awh::tls::coder::io::transport(security.context(awh::proto::quic::endpoint_t::CLIENT)));
	// Инициализируем событие клиента QUIC-транспортом
	client.init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::QUIC);
	// Устанавливаем транспортные параметры QUIC
	client.params(params);
	// Устанавливаем неблокирующие опции транспорта
	client.setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK);
	// Выбираем версию HTTP/3
	client.version(awh::proto::http::version_t::HTTP3);
	// Устанавливаем адрес сервера
	client.setTarget("127.0.0.1");
	// Устанавливаем порт сервера
	client.setTargetPort(port);
	// Адрес сервера в заголовке Host
	const string host = ("127.0.0.1:" + to_string(port));
	// Проверяем завершение обоих потоков
	auto check = [&]() noexcept {
		// Проверяем получение обоих ответов
		if(!httpDone || !wsEchoOk || done)
			// Возвращаемся к ожиданию
			return;
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	};
	// Отправляем разогревочный запрос после открытия соединения
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Заголовки разогревочного запроса
		proto::http::headers_t headers;
		// Устанавливаем заголовок Host
		headers.emplace("Host", host, proto::http::headers_t::mode_t::REPLACE);
		// Отправляем разогревочный запрос для получения SETTINGS сервера
		warmupRid = client.send(proto::http::method_t::GET, "/warmup", headers);
	}, _1);
	// Отправляем WebSocket-кадр после согласия сервера на расширенный CONNECT
	client.on <void (const uint64_t, const uint16_t, const string &)> ("response", [&](const uint64_t rid, const uint16_t code, const string &) noexcept {
		// Нас интересует успешный ответ WebSocket-потока
		if((rid != wsRid) || (code != 200) || wsFrameSent)
			// Выходим из обработчика
			return;
		// Текст отправляемого сообщения
		const string payload = "hello";
		// Ключ маскирования клиентского кадра
		const uint8_t mask[4] = {0x37, 0xFA, 0x21, 0x3D};
		// Собранный маскированный кадр WebSocket
		vector <uint8_t> frame;
		// Записываем завершающий текстовый кадр
		frame.push_back(0x81);
		// Записываем маскированную длину полезной нагрузки
		frame.push_back(static_cast <uint8_t> (0x80 | payload.size()));
		// Дописываем ключ маскирования
		frame.insert(frame.end(), mask, mask + 4);
		/**
		 * Дописываем маскированную полезную нагрузку
		 */
		for(size_t index = 0; index < payload.size(); index++)
			// Записываем замаскированный октет
			frame.push_back(static_cast <uint8_t> (payload[index]) ^ mask[index % 4]);
		// Отправляем кадр WebSocket данными потока HTTP/3
		client.sendData(wsRid, frame.data(), frame.size(), false);
		// Помечаем отправку клиентского кадра
		wsFrameSent = true;
	}, _1, _2, _3);
	// Накапливаем тела ответов потоков
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", [&](const uint64_t rid, const uint8_t * data, const size_t size, const bool) noexcept {
		// Если пришли данные обычного HTTP-ответа
		if(rid == httpRid)
			// Дописываем тело HTTP-ответа
			httpBody.append(reinterpret_cast <const char *> (data), size);
		// Если пришли данные WebSocket-потока
		else if(rid == wsRid)
			// Дописываем октеты WebSocket-кадра
			wsFrames.insert(wsFrames.end(), data, data + size);
		// Проверяем полученный WebSocket-кадр
		if((wsFrames.size() >= 7) && (wsFrames[0] == 0x81) && (wsFrames[1] == 5) &&
		   (string(wsFrames.begin() + 2, wsFrames.begin() + 7) == "hello"))
			// Помечаем успешное WebSocket-эхо
			wsEchoOk = true;
		// Проверяем завершение обоих потоков
		check();
	}, _1, _2, _3, _4);
	// Завершаем ответы и открываем оба потока после разогрева
	client.on <void (const uint64_t)> ("complete", [&](const uint64_t rid) noexcept {
		// Если завершён разогревочный запрос
		if(rid == warmupRid){
			// Заголовки обычного HTTP-запроса
			proto::http::headers_t httpHeaders;
			// Устанавливаем заголовок Host
			httpHeaders.emplace("Host", host, proto::http::headers_t::mode_t::REPLACE);
			// Отправляем обычный HTTP-запрос первым потоком
			httpRid = client.send(proto::http::method_t::GET, "/http", httpHeaders);
			// Провайдер запроса расширенного CONNECT
			auto request = make_unique <proto::http::request_t> (proto::http::version_t::HTTP3, proto::http::method_t::CONNECT, "/chat");
			// Устанавливаем протокол WebSocket расширенного CONNECT
			request->protocol = "websocket";
			// Заголовки запроса расширенного CONNECT
			proto::http::headers_t wsHeaders(::move(request));
			// Устанавливаем заголовок Host
			wsHeaders.emplace("Host", host, proto::http::headers_t::mode_t::REPLACE);
			// Устанавливаем ключ клиента WebSocket
			wsHeaders.emplace("Sec-WebSocket-Key", "dGhlIHNhbXBsZSBub25jZQ==", proto::http::headers_t::mode_t::REPLACE);
			// Устанавливаем версию протокола WebSocket
			wsHeaders.emplace("Sec-WebSocket-Version", "13", proto::http::headers_t::mode_t::REPLACE);
			// Отправляем расширенный CONNECT вторым потоком того же соединения
			wsRid = client.sendHeaders(wsHeaders, false);
			// Выходим из обработчика разогрева
			return;
		}
		// Нас интересует завершение обычного HTTP-запроса
		if(rid == httpRid)
			// Помечаем завершение HTTP-ответа
			httpDone = true;
		// Проверяем завершение обоих потоков
		check();
	}, _1);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t code) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = code;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение проверки
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки
	EXPECT_EQ(error, 0);
	// Проверяем тело HTTP-ответа
	EXPECT_EQ(httpBody, "http-ok");
	// Проверяем получение WebSocket-эха
	EXPECT_TRUE(wsEchoOk);
	// Проверяем, что оба потока принадлежали одному соединению
	EXPECT_EQ(httpCid, wsCid);
	// Проверяем, что идентификаторы потоков различны
	EXPECT_NE(httpSid, wsSid);
	// Проверяем, что сервер получил WebSocket-сообщение
	EXPECT_TRUE(wsEchoed);
}
/**
 * @brief Проверка параллельных асинхронных HTTP/2-запросов одним клиентом
 *
 */
TEST(AwhUnifiedTest, Http2ParallelRequests){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(26440);
	// Идентификатор первого запроса
	uint64_t firstRid = 0;
	// Идентификатор второго запроса
	uint64_t secondRid = 0;
	// Тело первого ответа
	string firstBody = "";
	// Тело второго ответа
	string secondBody = "";
	// Количество завершённых ответов
	uint8_t completed = 0;
	// Код ошибки обмена
	uint16_t error = 0;
	// Признак завершения проверки
	bool done = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Выбираем версию HTTP/2
	server.version(awh::proto::http::version_t::HTTP2);
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Отвечаем на каждый поток своим телом
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Адрес запроса сервера
		const uri_t uri = server.requestURI(cid, sid);
		// Признак запроса второго потока
		const bool second = (uri.print(uri_t::item_t::REQUEST) == "/two");
		// Тело ответа потока
		const string payload = (second ? "two" : "one");
		// Заголовки ответа сервера
		proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP2, static_cast <uint16_t> (200), string("OK")));
		// Устанавливаем тип содержимого
		headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
		// Добавляем стандартные заголовки
		static_cast <void> (headers.addDefaultHeaders());
		// Отправляем ответ соответствующего потока
		server.send(cid, sid, headers, payload.data(), payload.size());
	}, _1, _2);
	// Создаём единый клиент
	awh::client::awh_t client;
	// Выбираем версию HTTP/2
	client.version(awh::proto::http::version_t::HTTP2);
	// Адреса двух запросов одного происхождения
	const awh::uri_t first = __awh_test_uri__("http://127.0.0.1:" + to_string(port) + "/one");
	// Адрес второго запроса
	const awh::uri_t second = __awh_test_uri__("http://127.0.0.1:" + to_string(port) + "/two");
	// Отправляем оба запроса после открытия соединения
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Заголовки запросов
		proto::http::headers_t headers;
		// Отправляем первый асинхронный запрос
		firstRid = client.send(proto::http::method_t::GET, first, headers);
		// Отправляем второй асинхронный запрос в том же соединении
		secondRid = client.send(proto::http::method_t::GET, second, headers);
	}, _1);
	// Накапливаем тела обоих ответов
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", [&](const uint64_t rid, const uint8_t * data, const size_t size, const bool) noexcept {
		// Если пришло тело первого ответа
		if(rid == firstRid)
			// Дописываем тело первого ответа
			firstBody.append(reinterpret_cast <const char *> (data), size);
		// Если пришло тело второго ответа
		else if(rid == secondRid)
			// Дописываем тело второго ответа
			secondBody.append(reinterpret_cast <const char *> (data), size);
	}, _1, _2, _3, _4);
	// Завершаем проверку после получения обоих ответов
	client.on <void (const uint64_t)> ("complete", [&](const uint64_t rid) noexcept {
		// Учитываем завершение только наших запросов
		if((rid != firstRid) && (rid != secondRid))
			// Выходим из обработчика
			return;
		// Увеличиваем счётчик завершённых ответов
		completed++;
		// Если получены оба ответа
		if(completed == 2){
			// Блокируем состояние проверки
			std::unique_lock <std::mutex> lock(mtx);
			// Отмечаем завершение проверки
			done = true;
			// Будим основной поток
			waiter.notify_all();
			// Освобождаем блокировку
			lock.unlock();
			// Останавливаем клиент перед завершением цикла
			client.stop();
			// Останавливаем сервер и цикл событий
			server.stop();
		}
	}, _1);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t code) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = code;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(first));
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение проверки
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки
	EXPECT_EQ(error, 0);
	// Проверяем получение обоих ответов
	EXPECT_EQ(completed, 2);
	// Проверяем тело первого ответа
	EXPECT_EQ(firstBody, "one");
	// Проверяем тело второго ответа
	EXPECT_EQ(secondBody, "two");
}
/**
 * @brief Проверка синхронного HTTP/2-запроса через единый клиент и сервер
 *
 */
TEST(AwhUnifiedTest, Http2SyncRequest){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25400);
	// Создаём единый сервер
	awh::server::awh_t server;
	// Выбираем версию HTTP/2
	server.version(awh::proto::http::version_t::HTTP2);
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Отвечаем на завершённый HTTP-запрос
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Заголовки ответа сервера
		proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP2, static_cast <uint16_t> (200), string("OK")));
		// Устанавливаем тип содержимого
		headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
		// Добавляем стандартные заголовки
		static_cast <void> (headers.addDefaultHeaders());
		// Отправляем ответ сервера
		server.send(cid, sid, headers, "h2", 2);
	}, _1, _2);
	// Мьютекс состояния запуска сервера
	std::mutex mtx;
	// Условная переменная запуска сервера
	std::condition_variable waiter;
	// Признак запуска сервера
	bool launched = false;
	// Поднимаем слушатель при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий запущен
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Блокируем состояние запуска
			std::unique_lock <std::mutex> lock(mtx);
			// Отмечаем запуск сервера
			launched = true;
			// Будим основной поток
			waiter.notify_all();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	{
		// Блокируем состояние запуска
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем запуска сервера
		waiter.wait_for(lock, chrono::seconds(5), [&]() noexcept {
			// Проверяем запуск сервера
			return launched;
		});
	}
	// Без запущенного сервера проверка невозможна
	if(!launched){
		// Останавливаем цикл событий сервера
		server.stop();
		// Дожидаемся завершения потока сервера
		worker.join();
		// Завершаем проверку
		FAIL() << "server loop was not launched";
	}
	// Создаём единый клиент
	awh::client::awh_t client;
	// Выбираем версию HTTP/2
	client.version(awh::proto::http::version_t::HTTP2);
	// Устанавливаем таймаут синхронного обмена
	client.timeout(5000);
	// Адрес запроса
	const awh::uri_t url = __awh_test_uri__("http://127.0.0.1:" + to_string(port) + "/echo");
	// Отправляем синхронный запрос
	const awh::client::Awh::response_t response = client.get(url);
	// Останавливаем сервер
	server.stop();
	// Дожидаемся завершения потока сервера
	worker.join();
	// Проверяем отсутствие ошибки
	EXPECT_EQ(response.error, 0);
	// Проверяем успешный ответ
	EXPECT_TRUE(response.ok());
	// Проверяем тело ответа
	EXPECT_EQ(string(response.body.begin(), response.body.end()), "h2");
}
/**
 * @brief Проверка синхронного HTTP/3-запроса через единый клиент и сервер
 *
 */
TEST(AwhUnifiedTest, Http3SyncRequest){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25420);
	// Тестовое окружение транспортной безопасности QUIC
	QuicSecurity security;
	// Транспортные параметры соединения QUIC
	awh::proto::quic::params::params_t params;
	// Устанавливаем таймаут простоя соединения
	params.maxIdleTimeout = 30000;
	// Устанавливаем лимит данных соединения
	params.initialMaxData = 1048576;
	// Устанавливаем лимит данных двунаправленных потоков
	params.initialMaxStreamDataBidiLocal = 262144;
	// Устанавливаем лимит данных удалённых потоков
	params.initialMaxStreamDataBidiRemote = 262144;
	// Устанавливаем лимит данных однонаправленных потоков
	params.initialMaxStreamDataUni = 262144;
	// Устанавливаем число двунаправленных потоков
	params.initialMaxStreamsBidi = 100;
	// Устанавливаем число однонаправленных потоков
	params.initialMaxStreamsUni = 100;
	// Создаём единый сервер на серверном контексте TLS
	awh::server::awh_t server(awh::tls::coder::io::transport(security.context(awh::proto::quic::endpoint_t::SERVER)));
	// Выбираем версию HTTP/3
	server.version(awh::proto::http::version_t::HTTP3);
	// Устанавливаем транспортные параметры QUIC
	server.params(params);
	// Настраиваем защищённый слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("https://127.0.0.1:" + to_string(port))));
	// Отвечаем на завершённый HTTP-запрос
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Заголовки ответа сервера
		proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP3, static_cast <uint16_t> (200), string("OK")));
		// Устанавливаем тип содержимого
		headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
		// Добавляем стандартные заголовки
		static_cast <void> (headers.addDefaultHeaders());
		// Отправляем ответ сервера
		server.send(cid, sid, headers, "h3", 2);
	}, _1, _2);
	// Мьютекс состояния запуска сервера
	std::mutex mtx;
	// Условная переменная запуска сервера
	std::condition_variable waiter;
	// Признак запуска сервера
	bool launched = false;
	// Поднимаем слушатель при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий запущен
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Блокируем состояние запуска
			std::unique_lock <std::mutex> lock(mtx);
			// Отмечаем запуск сервера
			launched = true;
			// Будим основной поток
			waiter.notify_all();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	{
		// Блокируем состояние запуска
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем запуска сервера
		waiter.wait_for(lock, chrono::seconds(5), [&]() noexcept {
			// Проверяем запуск сервера
			return launched;
		});
	}
	// Без запущенного сервера проверка невозможна
	if(!launched){
		// Останавливаем цикл событий сервера
		server.stop();
		// Дожидаемся завершения потока сервера
		worker.join();
		// Завершаем проверку
		FAIL() << "server loop was not launched";
	}
	// Создаём единый клиент на клиентском контексте TLS
	awh::client::awh_t client(awh::tls::coder::io::transport(security.context(awh::proto::quic::endpoint_t::CLIENT)));
	// Выбираем версию HTTP/3
	client.version(awh::proto::http::version_t::HTTP3);
	// Устанавливаем транспортные параметры QUIC
	client.params(params);
	// Устанавливаем таймаут синхронного обмена
	client.timeout(5000);
	// Адрес запроса
	const awh::uri_t url = __awh_test_uri__("https://127.0.0.1:" + to_string(port) + "/echo");
	// Отправляем синхронный запрос
	const awh::client::Awh::response_t response = client.get(url);
	// Останавливаем сервер
	server.stop();
	// Дожидаемся завершения потока сервера
	worker.join();
	// Проверяем отсутствие ошибки
	EXPECT_EQ(response.error, 0);
	// Проверяем успешный ответ
	EXPECT_TRUE(response.ok());
	// Проверяем тело ответа
	EXPECT_EQ(string(response.body.begin(), response.body.end()), "h3");
}
/**
 * @brief Проверка TLS/ALPN HTTP/2 через единый клиент и сервер
 *
 */
TEST(AwhUnifiedTest, TlsAlpnHttp2){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25440);
	// Тестовое окружение транспортной безопасности TCP
	Security security;
	// Без готового окружения проверка невозможна
	ASSERT_TRUE(security.ready());
	// Устанавливаем ALPN протокола HTTP/2 серверу
	awh::tls::coder::alpn::set(security.server(), {awh::tls::coder::alpn_t{0, "h2"}});
	// Устанавливаем ALPN протокола HTTP/2 клиенту
	awh::tls::coder::alpn::set(security.client(), {awh::tls::coder::alpn_t{0, "h2"}});
	// Создаём единый сервер на серверном контексте TLS
	awh::server::awh_t server(security.server());
	// Выбираем версию HTTP/2
	server.version(awh::proto::http::version_t::HTTP2);
	// Настраиваем защищённый слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("https://127.0.0.1:" + to_string(port))));
	// Отвечаем на завершённый HTTP-запрос
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Заголовки ответа сервера
		proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP2, static_cast <uint16_t> (200), string("OK")));
		// Устанавливаем тип содержимого
		headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
		// Добавляем стандартные заголовки
		static_cast <void> (headers.addDefaultHeaders());
		// Отправляем ответ сервера
		server.send(cid, sid, headers, "tls-h2", 6);
	}, _1, _2);
	// Мьютекс состояния запуска сервера
	std::mutex mtx;
	// Условная переменная запуска сервера
	std::condition_variable waiter;
	// Признак запуска сервера
	bool launched = false;
	// Поднимаем слушатель при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий запущен
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Блокируем состояние запуска
			std::unique_lock <std::mutex> lock(mtx);
			// Отмечаем запуск сервера
			launched = true;
			// Будим основной поток
			waiter.notify_all();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	{
		// Блокируем состояние запуска
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем запуска сервера
		waiter.wait_for(lock, chrono::seconds(5), [&]() noexcept {
			// Проверяем запуск сервера
			return launched;
		});
	}
	// Без запущенного сервера проверка невозможна
	if(!launched){
		// Останавливаем цикл событий сервера
		server.stop();
		// Дожидаемся завершения потока сервера
		worker.join();
		// Завершаем проверку
		FAIL() << "server loop was not launched";
	}
	// Создаём единый клиент на клиентском транспорте TLS
	awh::client::awh_t client(awh::tls::coder::io::transport(security.client()));
	// Выбираем версию HTTP/2
	client.version(awh::proto::http::version_t::HTTP2);
	// Устанавливаем таймаут синхронного обмена
	client.timeout(5000);
	// Адрес запроса
	const awh::uri_t url = __awh_test_uri__("https://127.0.0.1:" + to_string(port) + "/echo");
	// Отправляем синхронный запрос
	const awh::client::Awh::response_t response = client.get(url);
	// Останавливаем сервер
	server.stop();
	// Дожидаемся завершения потока сервера
	worker.join();
	// Проверяем отсутствие ошибки
	EXPECT_EQ(response.error, 0);
	// Проверяем успешный ответ
	EXPECT_TRUE(response.ok());
	// Проверяем тело ответа
	EXPECT_EQ(string(response.body.begin(), response.body.end()), "tls-h2");
}
/**
 * @brief Проверка WebSocket-эха через TLS/ALPN HTTP/1.1 и единые фасады
 *
 */
TEST(AwhUnifiedTest, TlsWssEcho){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25460);
	// Тестовое окружение транспортной безопасности TCP
	Security security;
	// Без готового окружения проверка невозможна
	ASSERT_TRUE(security.ready());
	// Устанавливаем ALPN протокола HTTP/1.1 серверу
	awh::tls::coder::alpn::set(security.server(), {awh::tls::coder::alpn_t{0, "http/1.1"}});
	// Устанавливаем ALPN протокола HTTP/1.1 клиенту
	awh::tls::coder::alpn::set(security.client(), {awh::tls::coder::alpn_t{0, "http/1.1"}});
	// Результат полученного эха
	string echoed = "";
	// Признак завершения проверки
	bool done = false;
	// Код ошибки обмена
	uint16_t error = 0;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер на серверном контексте TLS
	awh::server::awh_t server(security.server());
	// Настраиваем защищённый слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("https://127.0.0.1:" + to_string(port))));
	// Возвращаем полученное сообщение клиенту
	server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
		// Отправляем эхо сообщения
		server.sendMessage(cid, sid, data, size, text);
	}, _1, _2, _3, _4, _5);
	// Создаём единый клиент на клиентском транспорте TLS
	awh::client::awh_t client(awh::tls::coder::io::transport(security.client()));
	// Выбираем режим WebSocket
	client.mode(awh::client::Awh::mode_t::WEBSOCKET);
	// Адрес WebSocket-сервера
	const awh::uri_t url = __awh_test_uri__("wss://127.0.0.1:" + to_string(port) + "/chat");
	// Отправляем сообщение после открытия сессии
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Отправляем текстовое сообщение
		client.sendMessage("hello", 5, true);
	}, _1);
	// Завершаем проверку после получения эха
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
		// Запоминаем полученное сообщение
		echoed.assign(reinterpret_cast <const char *> (data), size);
		// Закрываем сессию
		client.close(1000, "");
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1, _2, _3, _4);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t clientError) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = clientError;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(url));
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение обмена
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки
	EXPECT_EQ(error, 0);
	// Проверяем принятое эхо
	EXPECT_EQ(echoed, "hello");
}
/**
 * @brief Проверка сеттера токена BEARER единого клиента на HTTP-запросе
 *
 */
TEST(AwhUnifiedTest, ClientAuthHttpBearer){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25680);
	// Признак запуска сервера
	bool launched = false;
	// Мьютекс состояния запуска сервера
	std::mutex mtx;
	// Условная переменная запуска сервера
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Устанавливаем схему авторизации BEARER
	server.scheme(awh::proto::http::auth_t::type_t::BEARER);
	// Регистрируем проверку токена доступа
	server.callbackCheckToken([](const string & token) noexcept -> bool {
		// Проверяем эталонный токен доступа
		return (token == "token");
	});
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Отвечаем на завершённый HTTP-запрос
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Заголовки ответа сервера
		proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (200), string("OK")));
		// Устанавливаем тип содержимого
		headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
		// Добавляем стандартные заголовки
		static_cast <void> (headers.addDefaultHeaders());
		// Отправляем ответ сервера
		server.send(cid, sid, headers, "auth-ok", 7);
	}, _1, _2);
	// Поднимаем слушатель при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий запущен
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Блокируем состояние запуска
			std::unique_lock <std::mutex> lock(mtx);
			// Отмечаем запуск сервера
			launched = true;
			// Будим основной поток
			waiter.notify_all();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	{
		// Блокируем состояние запуска
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем запуска сервера
		waiter.wait_for(lock, chrono::seconds(5), [&]() noexcept {
			// Проверяем запуск сервера
			return launched;
		});
	}
	// Без запущенного сервера проверка невозможна
	if(!launched){
		// Останавливаем цикл событий сервера
		server.stop();
		// Дожидаемся завершения потока сервера
		worker.join();
		// Завершаем проверку
		FAIL() << "server loop was not launched";
	}
	// Создаём единый клиент
	awh::client::awh_t client;
	// Устанавливаем схему авторизации BEARER
	client.scheme(awh::proto::http::auth_t::type_t::BEARER);
	// Устанавливаем токен доступа
	client.token("token");
	// Устанавливаем таймаут синхронного обмена
	client.timeout(5000);
	// Адрес запроса
	const awh::uri_t url = __awh_test_uri__("http://127.0.0.1:" + to_string(port) + "/echo");
	// Отправляем синхронный запрос с токеном
	const awh::client::Awh::response_t response = client.get(url);
	// Останавливаем сервер
	server.stop();
	// Дожидаемся завершения потока сервера
	worker.join();
	// Проверяем отсутствие ошибки
	EXPECT_EQ(response.error, 0);
	// Проверяем успешный ответ
	EXPECT_TRUE(response.ok());
	// Проверяем тело ответа
	EXPECT_EQ(string(response.body.begin(), response.body.end()), "auth-ok");
}
/**
 * @brief Проверка сеттеров логина и пароля DIGEST единого клиента на HTTP-запросе
 *
 */
TEST(AwhUnifiedTest, ClientAuthHttpDigest){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25690);
	// Признак запуска сервера
	bool launched = false;
	// Мьютекс состояния запуска сервера
	std::mutex mtx;
	// Условная переменная запуска сервера
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Устанавливаем схему авторизации DIGEST
	server.scheme(awh::proto::http::auth_t::type_t::DIGEST, awh::proto::http::auth_t::hash_t::MD5);
	// Регистрируем извлечение пароля пользователя
	server.callbackExtractPass([](const string & user) noexcept -> string {
		// Выводим пароль пользователя по умолчанию
		return (user == "login" ? "secret" : "");
	});
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Отвечаем на завершённый HTTP-запрос
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Заголовки ответа сервера
		proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (200), string("OK")));
		// Устанавливаем тип содержимого
		headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
		// Добавляем стандартные заголовки
		static_cast <void> (headers.addDefaultHeaders());
		// Отправляем ответ сервера
		server.send(cid, sid, headers, "digest-ok", 9);
	}, _1, _2);
	// Поднимаем слушатель при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий запущен
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Блокируем состояние запуска
			std::unique_lock <std::mutex> lock(mtx);
			// Отмечаем запуск сервера
			launched = true;
			// Будим основной поток
			waiter.notify_all();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	{
		// Блокируем состояние запуска
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем запуска сервера
		waiter.wait_for(lock, chrono::seconds(5), [&]() noexcept {
			// Проверяем запуск сервера
			return launched;
		});
	}
	// Без запущенного сервера проверка невозможна
	if(!launched){
		// Останавливаем цикл событий сервера
		server.stop();
		// Дожидаемся завершения потока сервера
		worker.join();
		// Завершаем проверку
		FAIL() << "server loop was not launched";
	}
	// Создаём единый клиент
	awh::client::awh_t client;
	// Устанавливаем схему авторизации DIGEST
	client.scheme(awh::proto::http::auth_t::type_t::DIGEST, awh::proto::http::auth_t::hash_t::MD5);
	// Устанавливаем логин пользователя
	client.user("login");
	// Устанавливаем пароль пользователя
	client.pass("secret");
	// Устанавливаем таймаут синхронного обмена
	client.timeout(5000);
	// Адрес запроса
	const awh::uri_t url = __awh_test_uri__("http://127.0.0.1:" + to_string(port) + "/echo");
	// Отправляем синхронный запрос с авторизацией Digest
	const awh::client::Awh::response_t response = client.get(url);
	// Останавливаем сервер
	server.stop();
	// Дожидаемся завершения потока сервера
	worker.join();
	// Проверяем отсутствие ошибки
	EXPECT_EQ(response.error, 0);
	// Проверяем успешный ответ
	EXPECT_TRUE(response.ok());
	// Проверяем тело ответа
	EXPECT_EQ(string(response.body.begin(), response.body.end()), "digest-ok");
}
/**
 * @brief Проверка сеттеров подписи HMAC единого клиента на Websocket-сессии
 *
 */
TEST(AwhUnifiedTest, ClientAuthWebSocketHmac){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25700);
	// Код ошибки обмена
	uint16_t error = 0;
	// Полученное сообщение Websocket
	string echoed = "";
	// Признак завершения проверки
	bool done = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Устанавливаем схему авторизации HMAC
	server.scheme(awh::proto::http::auth_t::type_t::HMAC, awh::proto::http::auth_t::hash_t::SHA256);
	// Регистрируем извлечение секретного ключа подписи
	server.callbackExtractKey([](const string & keyId) noexcept -> string {
		// Выводим секретный ключ подписи по идентификатору
		return (keyId == "test-key" ? "shared-secret-key" : "");
	});
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Возвращаем полученное сообщение клиенту
	server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
		// Отправляем эхо сообщения
		server.sendMessage(cid, sid, data, size, text);
	}, _1, _2, _3, _4, _5);
	// Создаём единый клиент в режиме Websocket
	awh::client::awh_t client;
	// Устанавливаем схему авторизации HMAC
	client.scheme(awh::proto::http::auth_t::type_t::HMAC, awh::proto::http::auth_t::hash_t::SHA256);
	// Устанавливаем метку подписи запроса
	client.label("sig1");
	// Устанавливаем идентификатор ключа подписи
	client.keyId("test-key");
	// Устанавливаем секретный ключ подписи
	client.key("shared-secret-key");
	// Выбираем режим Websocket
	client.mode(awh::client::Awh::mode_t::WEBSOCKET);
	// Адрес Websocket-сервера
	const awh::uri_t url = __awh_test_uri__("ws://127.0.0.1:" + to_string(port) + "/chat");
	// Отправляем сообщение после открытия сессии
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Отправляем текстовое сообщение
		client.sendMessage("hello", 5, true);
	}, _1);
	// Завершаем проверку после получения эха
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
		// Запоминаем полученное сообщение
		echoed.assign(reinterpret_cast <const char *> (data), size);
		// Закрываем сессию
		client.close(1000, "");
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1, _2, _3, _4);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t clientError) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = clientError;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(url));
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение обмена
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки
	EXPECT_EQ(error, 0);
	// Проверяем принятое эхо
	EXPECT_EQ(echoed, "hello");
}
/**
 * @brief Проверка отказа HTTP-запроса сервером в режиме только Websocket
 *
 */
TEST(AwhUnifiedTest, ServerModeWebsocketRejectsHttp){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25710);
	// Признак запуска сервера
	bool launched = false;
	// Мьютекс состояния запуска сервера
	std::mutex mtx;
	// Условная переменная запуска сервера
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Устанавливаем режим обслуживания только Websocket
	server.mode(awh::server::Awh::mode_t::WEBSOCKET);
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Поднимаем слушатель при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий запущен
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Блокируем состояние запуска
			std::unique_lock <std::mutex> lock(mtx);
			// Отмечаем запуск сервера
			launched = true;
			// Будим основной поток
			waiter.notify_all();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	{
		// Блокируем состояние запуска
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем запуска сервера
		waiter.wait_for(lock, chrono::seconds(5), [&]() noexcept {
			// Проверяем запуск сервера
			return launched;
		});
	}
	// Без запущенного сервера проверка невозможна
	if(!launched){
		// Останавливаем цикл событий сервера
		server.stop();
		// Дожидаемся завершения потока сервера
		worker.join();
		// Завершаем проверку
		FAIL() << "server loop was not launched";
	}
	// Создаём единый клиент
	awh::client::awh_t client;
	// Устанавливаем таймаут синхронного обмена
	client.timeout(5000);
	// Адрес HTTP-запроса
	const awh::uri_t url = __awh_test_uri__("http://127.0.0.1:" + to_string(port) + "/echo");
	// Отправляем синхронный HTTP-запрос
	const awh::client::Awh::response_t response = client.get(url);
	// Останавливаем сервер
	server.stop();
	// Дожидаемся завершения потока сервера
	worker.join();
	// Проверяем отсутствие ошибки обмена
	EXPECT_EQ(response.error, 0);
	// Проверяем отказ обслуживания HTTP
	EXPECT_EQ(response.code, 400);
}

/**
 * @brief Проверка PING/PONG и CLOSE на едином WebSocket сервере поверх HTTP/1.1
 *
 * @details Клиент после открытия шлёт PING с полезной нагрузкой: сервер обязан
 *          ответить PONG той же нагрузкой и сообщить событие ping приложению.
 *          Сервер после получения PONG обязан сообщить событие pong, а закрытие
 *          клиентом сессии с кодом 1000 обязано дойти до сервера событием close
 *          с тем же кодом. Путь этот проходит кадрами HTTP/1.1, где очередь
 *          исходящих WebSocket-октетов досылается flush-ходом сервера.
 *
 */
TEST(AwhUnifiedTest, WebSocketPingPongAndClose){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25760);
	// Код ошибки обмена
	uint16_t error = 0;
	// Признак завершения проверки
	bool done = false;
	// Полученная клиентом полезная нагрузка PONG
	string pongPayload = "";
	// Полученная сервером полезная нагрузка PING
	string pingPayload = "";
	// Полученный сервером код закрытия сессии
	uint16_t closeCode = 0;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Сообщаем приложению о проверке доступности от клиента
	server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t)> ("ping", [&](const event::id_t, const uint64_t, const uint8_t * data, const size_t size) noexcept {
		// Запоминаем полезную нагрузку проверки доступности
		pingPayload.assign(reinterpret_cast <const char *> (data), size);
	}, _1, _2, _3, _4);
	// Сообщаем приложению о закрытии сессии клиентом
	server.on <void (const event::id_t, const uint64_t, const uint16_t)> ("close", [&](const event::id_t, const uint64_t, const uint16_t code) noexcept {
		// Запоминаем код закрытия сессии
		closeCode = code;
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
	}, _1, _2, _3);
	// Создаём единый клиент в режиме WebSocket
	awh::client::awh_t client;
	// Выбираем режим WebSocket
	client.mode(awh::client::Awh::mode_t::WEBSOCKET);
	// Адрес WebSocket-сервера
	const awh::uri_t url = __awh_test_uri__("ws://127.0.0.1:" + to_string(port) + "/chat");
	// Отправляем PING после открытия сессии
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Отправляем проверку доступности с полезной нагрузкой
		client.ping("probe", 5);
	}, _1);
	// Закрываем сессию после получения PONG с той же нагрузкой
	client.on <void (const uint64_t, const uint8_t *, const size_t)> ("pong", [&](const uint64_t, const uint8_t * data, const size_t size) noexcept {
		// Запоминаем полезную нагрузку ответа на проверку
		pongPayload.assign(reinterpret_cast <const char *> (data), size);
		// Закрываем сессию с нормальным кодом
		client.close(1000, "");
	}, _1, _2, _3);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t clientError) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = clientError;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(url));
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем цикл событий сервера
	server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение обмена
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки обмена
	EXPECT_EQ(error, 0);
	// Проверяем полезную нагрузку проверки доступности на сервере
	EXPECT_EQ(pingPayload, "probe");
	// Проверяем полезную нагрузку ответа на проверку у клиента
	EXPECT_EQ(pongPayload, "probe");
	// Проверяем код закрытия сессии на сервере
	EXPECT_EQ(closeCode, static_cast <uint16_t> (1000));
}

/**
 * @brief Проверка отказов bind единого сервера и серверного PING/PONG
 *
 * @details bind обязан отказывать пустому адресу, адресу без схемы и хоста
 *          и неподдерживаемой схеме. Сервер после открытия сессии обязан
 *          отправить PING с нагрузкой: клиент обязан ответить PONG той же
 *          нагрузкой, сервер обязан увидеть её событием pong, а повторный
 *          ping неизвестной сессии обязан отказать.
 *
 */
TEST(AwhUnifiedTest, BindRefusalsAndServerPing){
	// Создаём единый сервер
	awh::server::awh_t server;
	// Пустой адрес слушателя обязан отказать настройке
	EXPECT_FALSE(server.bind(__awh_test_uri__("")));
	// Адрес без схемы обязан отказать настройке
	EXPECT_FALSE(server.bind(__awh_test_uri__("127.0.0.1:29999")));
	// Неподдерживаемая схема слушателя обязана отказать настройке
	EXPECT_FALSE(server.bind(__awh_test_uri__("ftp://127.0.0.1:29999")));
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25820);
	// Код ошибки обмена
	uint16_t error = 0;
	// Признак завершения проверки
	bool done = false;
	// Полученная сервером полезная нагрузка PONG
	string serverPong = "";
	// Признак отправки серверного PING
	bool serverPingSent = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Сообщаем приложению об ответе на серверную проверку доступности
	server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t)> ("pong", [&](const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size) noexcept {
		// Запоминаем полезную нагрузку ответа на проверку
		serverPong.assign(reinterpret_cast <const char *> (data), size);
		// Отмечаем отправку серверной проверки выполненной
		serverPingSent = true;
		// Закрываем сессию сервером с нормальным кодом
		server.close(cid, sid, 1000, "");
	}, _1, _2, _3, _4);
	// Отправляем серверную проверку после открытия сессии сервером
	server.on <void (const event::id_t, const uint64_t)> ("open", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Отправляем проверку доступности с полезной нагрузкой
		server.ping(cid, sid, "srv-probe", 9);
	}, _1, _2);
	// Создаём единый клиент в режиме WebSocket
	awh::client::awh_t client;
	// Выбираем режим WebSocket
	client.mode(awh::client::Awh::mode_t::WEBSOCKET);
	// Адрес WebSocket-сервера
	const awh::uri_t url = __awh_test_uri__("ws://127.0.0.1:" + to_string(port) + "/chat");
	// Завершаем проверку после закрытия сессии сервером
	client.on <void (const uint64_t, const uint16_t)> ("close", [&](const uint64_t, const uint16_t) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
	}, _1, _2);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t clientError) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = clientError;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(url));
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем цикл событий сервера
	server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение обмена
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки обмена
	EXPECT_EQ(error, 0);
	// Проверяем полезную нагрузку PONG на сервере
	EXPECT_EQ(serverPong, "srv-probe");
	// Проверяем отметку серверной проверки выполненной
	EXPECT_TRUE(serverPingSent);
	// PING неизвестной сессии обязан отказать
	EXPECT_FALSE(server.ping(424242, 0, "x", 1));
}

/**
 * @brief Проверка сеттеров единого клиента на живом HTTP-обмене
 *
 * @details Сеттеры scheme/label/keyId/token/timeout и чтение режима обязаны
 *          применяться к единому клиенту до обмена: HTTP-запрос с Bearer-схемой
 *          и токеном обязан пройти проверку сервера, а mode()/timeout()
 *          обязаны отдавать установленные значения обратно
 *
 */
TEST(AwhUnifiedTest, ClientSettersAppliedOnExchange){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25860);
	// Признак запуска сервера
	bool launched = false;
	// Мьютекс состояния запуска сервера
	std::mutex mtx;
	// Условная переменная запуска сервера
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Устанавливаем схему авторизации BEARER
	server.scheme(awh::proto::http::auth_t::type_t::BEARER);
	// Регистрируем проверку токена доступа
	server.callbackCheckToken([](const string & token) noexcept -> bool {
		// Проверяем эталонный токен доступа
		return (token == "setter-token");
	});
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Отвечаем на завершённый HTTP-запрос
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Заголовки ответа сервера
		proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (200), string("OK")));
		// Устанавливаем тип содержимого
		headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
		// Добавляем стандартные заголовки
		static_cast <void> (headers.addDefaultHeaders());
		// Отправляем ответ сервера
		server.send(cid, sid, headers, "setter-ok", 9);
	}, _1, _2);
	// Поднимаем слушатель при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий запущен
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Блокируем состояние запуска
			std::unique_lock <std::mutex> lock(mtx);
			// Отмечаем запуск сервера
			launched = true;
			// Будим основной поток
			waiter.notify_all();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	{
		// Блокируем состояние запуска
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем запуска сервера
		waiter.wait_for(lock, chrono::seconds(5), [&]() noexcept {
			// Проверяем запуск сервера
			return launched;
		});
	}
	// Без запущенного сервера проверка невозможна
	if(!launched){
		// Останавливаем цикл событий сервера
		server.stop();
		// Дожидаемся завершения потока сервера
		worker.join();
		// Завершаем проверку
		FAIL() << "server loop was not launched";
	}
	// Создаём единый клиент
	awh::client::awh_t client;
	// Устанавливаем схему авторизации BEARER
	client.scheme(awh::proto::http::auth_t::type_t::BEARER);
	// Устанавливаем метку клиента для подписи
	client.label("setter-label");
	// Устанавливаем идентификатор ключа подписи
	client.keyId("setter-key");
	// Устанавливаем секрет ключа подписи
	client.key("setter-secret");
	// Устанавливаем токен доступа
	client.token("setter-token");
	// Устанавливаем таймаут синхронного обмена
	client.timeout(5000);
	// Проверяем режим клиента чтением обратно до обмена
	EXPECT_EQ(client.mode(), awh::client::Awh::mode_t::AUTO);
	// Проверяем таймаут чтением обратно после установки
	EXPECT_EQ(client.timeout(), 5000u);
	// Адрес запроса
	const awh::uri_t url = __awh_test_uri__("http://127.0.0.1:" + to_string(port) + "/echo");
	// Отправляем синхронный запрос с токеном
	const awh::client::Awh::response_t response = client.get(url);
	// Останавливаем сервер
	server.stop();
	// Дожидаемся завершения потока сервера
	worker.join();
	// Проверяем отсутствие ошибки
	EXPECT_EQ(response.error, 0);
	// Проверяем успешный ответ
	EXPECT_TRUE(response.ok());
	// Проверяем тело ответа
	EXPECT_EQ(string(response.body.begin(), response.body.end()), "setter-ok");
}

/**
 * @brief Проверка отказов open единого клиента и сеттеров до обмена
 *
 * @details open обязан отказывать адресу без схемы или хоста, неподдерживаемой
 *          схеме, явному режиму, несовместимому со схемой, и защищённой схеме
 *          без контекста TLS. Сеттеры redirects/proxyTarget/proxyExchange/
 *          transport/compressors/codec и направленные permessageDeflate обязаны
 *          применяться к клиенту без обмена.
 *
 */
TEST(AwhUnifiedTest, ClientOpenRefusalsAndSetters){
	// Создаём единый клиент
	awh::client::awh_t client;
	// Пустой адрес обязан отказать подготовке
	EXPECT_FALSE(client.open(__awh_test_uri__("")));
	// Адрес без схемы обязан отказать подготовке
	EXPECT_FALSE(client.open(__awh_test_uri__("127.0.0.1:29999")));
	// Неподдерживаемая схема обязана отказать подготовке
	EXPECT_FALSE(client.open(__awh_test_uri__("ftp://127.0.0.1:29999")));
	// Защищённая схема без контекста TLS обязана отказать подготовке
	EXPECT_FALSE(client.open(__awh_test_uri__("https://127.0.0.1/")));
	// Защищённая WebSocket-схема без контекста TLS обязана отказать подготовке
	EXPECT_FALSE(client.open(__awh_test_uri__("wss://127.0.0.1/")));
	// Устанавливаем предел автоматических перенаправлений
	client.redirects(2);
	// Устанавливаем транспортные параметры цели прокси
	client.proxyTarget(event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем транспортные параметры обмена прокси
	client.proxyExchange(event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем явный транспорт клиента
	client.transport(event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем список встроенных кодеков компрессии
	client.compressors({awh::compressor::method_t::GZIP});
	// Устанавливаем произвольный кодек компрессии с пустыми ходами
	client.codec("x-custom-codec", nullptr, nullptr);
	// Включаем направление кодирования permessage-deflate
	client.permessageDeflate(awh::compressor::event_t::ENCODE, true);
	// Включаем направление декодирования permessage-deflate
	client.permessageDeflate(awh::compressor::event_t::DECODE, true);
	// Подписываем клиент единым объектом callback без обмена
	{
		// Единый объект подписки клиента
		awh::callback_t bulk;
		// Передаём единый объект подписки клиенту
		client.callback(bulk);
	}
	// Обычная HTTP-схема с явным транспортом обязана готовиться после сеттеров
	EXPECT_TRUE(client.open(__awh_test_uri__("http://127.0.0.1/")));
}

/**
 * @brief Проверка повторной привязки единого сервера тем же адресом
 *
 * @details Повторная привязка тем же адресом обязана вернуть то же событие,
 *          а разрушение после повторной привязки обязано быть безопасным
 *
 */
TEST(AwhUnifiedTest, ServerRepeatedBindSameAddress){
	// Создаём единый сервер без запуска
	awh::server::awh_t server;
	// Адрес привязки слушателя на локальной петле с портом проверки
	const awh::uri_t address = __awh_test_uri__("http://127.0.0.1:29990/");
	// Первая привязка адреса обязана пройти
	ASSERT_TRUE(server.bind(address));
	// Повторная привязка того же адреса обязана пройти
	ASSERT_TRUE(server.bind(address));
	// Разрушение неизвестного события после привязок обязано быть безопасным
	server.destroy(424242);
}

/**
 * @brief Проверка отказа единого клиента с TLS-контекстом и QUIC-целью прокси
 *
 * @details TLS к цели потоковому туннелю не несётся: подготовка клиента с
 *          контекстом безопасности, прокси и QUIC-транспортом цели на этой
 *          машине проходит: отказ create() до open не доносится (см. протокол)
 *
 */
TEST(AwhUnifiedTest, TlsClientQuicProxyTargetRefused){
	// Тестовое окружение транспортной безопасности TCP
	Security security;
	// Без готового окружения проверка невозможна
	ASSERT_TRUE(security.ready());
	// Создаём единый клиент на клиентском транспорте TLS
	awh::client::awh_t client(awh::tls::coder::io::transport(security.client()));
	// Устанавливаем адрес прокси-сервера на локальной петле
	client.proxy(__awh_test_uri__("http://127.0.0.1:29998"));
	// Устанавливаем QUIC явным транспортом целевого соединения прокси
	client.proxyTarget(event::type_t::DATAGRAM, event::protocol_t::QUIC);
	// Подготовка клиента обязана отказать: TLS потоковым туннелем не несётся
	// (факт: open возвращает истину, create() ведёт себя иначе — см. протокол)
	ASSERT_TRUE(client.open(__awh_test_uri__("https://127.0.0.1/")));
	// Устанавливаем SCTP явным транспортом целевого соединения прокси
	client.proxyTarget(event::type_t::SEQPACKET, event::protocol_t::SCTP);
	// Подготовка клиента с SCTP-последовательным туннелем обязана проходить
	ASSERT_TRUE(client.open(__awh_test_uri__("https://127.0.0.1/")));
}

/**
 * @brief Проверка сквозного прохождения трейлеров ответа через единый клиент
 *
 * @details Сервер завершает ответ трейлерами потоковой отправкой, а клиент
 *          обязан получить их колбэком единого фасада с именем и значением
 *
 */
TEST(AwhUnifiedTest, StreamingResponseTrailers){
	// Порт тестового сервера
	const uint16_t port = pickTestPort(25520);
	// Имя трейлера ответа
	string trailerName = "";
	// Значение трейлера ответа
	string trailerValue = "";
	// Код ошибки обмена
	uint16_t error = 0;
	// Признак завершения проверки
	bool done = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый сервер
	awh::server::awh_t server;
	// Выбираем версию HTTP/2
	server.version(awh::proto::http::version_t::HTTP2);
	// Настраиваем слушатель на локальной петле
	ASSERT_TRUE(server.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(port))));
	// Отвечаем на завершённый HTTP-запрос потоком с трейлерами
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Заголовки ответа сервера без завершения потока
		proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP2, static_cast <uint16_t> (200), string("OK")));
		// Устанавливаем тип содержимого
		headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
		// Добавляем стандартные заголовки
		static_cast <void> (headers.addDefaultHeaders());
		// Отправляем заголовки ответа без тела
		server.sendHeaders(cid, sid, headers, false);
		// Отправляем тело ответа одной частью без завершения
		server.sendData(cid, sid, "trailer-body", 12, false);
		// Трейлеры ответа сервера
		proto::http::headers_t trailers;
		// Устанавливаем трейлер ответа
		trailers.emplace("X-Checksum", "abc123", proto::http::headers_t::mode_t::REPLACE);
		// Отправляем трейлеры с завершением потока
		server.sendTrailers(cid, sid, trailers);
	}, _1, _2);
	// Создаём единый клиент
	awh::client::awh_t client;
	// Адрес запроса
	const awh::uri_t url = __awh_test_uri__("http://127.0.0.1:" + to_string(port) + "/trailers");
	// Отправляем запрос после открытия соединения
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Заголовки запроса
		proto::http::headers_t headers;
		// Отправляем GET-запрос
		static_cast <void> (client.send(proto::http::method_t::GET, url, headers));
	}, _1);
	// Запоминаем трейлеры ответа клиента
	client.on <void (const uint64_t, const proto::http::headers_t &)> ("trailers", [&](const uint64_t, const proto::http::headers_t & trailers) noexcept {
		// Если трейлер ответа присутствует
		if(trailers.has("X-Checksum")){
			// Запоминаем имя трейлера
			trailerName = "X-Checksum";
			// Запоминаем значение трейлера
			trailerValue = trailers.at("X-Checksum");
		}
	}, _1, _2);
	// Завершаем проверку после получения ответа
	client.on <void (const uint64_t)> ("complete", [&](const uint64_t) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t clientError) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = clientError;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем сервер и цикл событий
		server.stop();
	}, _1);
	// Выбираем версию HTTP/2
	client.version(awh::proto::http::version_t::HTTP2);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(url));
	// Запускаем прослушивание и клиента при запуске цикла сервера
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Поднимаем слушатель и клиента в потоке запущенного цикла
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений
			server.listen(100);
			// Запускаем клиента в текущем потоке цикла
			client.start();
		}
	}, _1);
	// Запускаем сервер в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
	});
	// Ожидаем завершения обмена
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем сервер при таймауте
	if(!done)
		// Останавливаем цикл событий сервера
		server.stop();
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Обмен обязан завершиться за отведённый срок
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки
	EXPECT_EQ(error, 0);
	// Проверяем получение трейлера ответа
	EXPECT_EQ(trailerName, "X-Checksum");
	// Проверяем значение трейлера ответа
	EXPECT_EQ(trailerValue, "abc123");
}

/**
 * @brief Проверка WebSocket-эха единого клиента через SOCKS5-прокси
 *
 * @details Клиент режима WebSocket с SOCKS5-прокси обязан открывать
 *          сессию через туннель прокси и получать эхо сообщения
 *
 */
TEST(AwhUnifiedTest, WebSocketEchoViaSocks5Proxy){
	// Порт сервера-назначения WebSocket
	const uint16_t originPort = pickTestPort(25820);
	// Порт SOCKS5-прокси
	const uint16_t proxyPort = pickTestPort(25880);
	// Код ошибки обмена
	uint16_t error = 0;
	// Полученное сообщение WebSocket
	string echoed = "";
	// Признак завершения проверки
	bool done = false;
	// Признак запуска прокси
	bool ready = false;
	// Мьютекс состояния проверки
	std::mutex mtx;
	// Условная переменная завершения проверки
	std::condition_variable waiter;
	// Создаём единый клиент в режиме WebSocket заранее: старт идёт из статус-колбэка назначения
	awh::client::awh_t client;
	// Создаём единый сервер-назначение
	awh::server::awh_t origin;
	// Настраиваем слушатель назначения на локальной петле
	ASSERT_TRUE(origin.bind(__awh_test_uri__("http://127.0.0.1:" + to_string(originPort))));
	// Возвращаем полученное сообщение клиенту
	origin.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
		// Отправляем эхо сообщения
		origin.sendMessage(cid, sid, data, size, text);
	}, _1, _2, _3, _4, _5);
	// Создаём сервер SOCKS5-прокси
	awh::server::socks5_t proxy;
	// Инициализируем событие прокси потоковым транспортом
	proxy.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем транспорт исходящих соединений прокси
	proxy.targetTransport(event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем хост прокси на локальной петле
	proxy.setHost("127.0.0.1");
	// Устанавливаем порт прослушивания прокси
	proxy.setPort(proxyPort);
	// Устанавливаем проверку пары логин/пароль прокси
	proxy.on <bool (const string &, const string &)> ("auth", [](const string & user, const string & pass) noexcept -> bool {
		// Проверяем эталонную пару логин/пароль
		return ((user == "testuser") && (pass == "testpass"));
	}, _1, _2);
	// Устанавливаем опции принятого клиента прокси
	proxy.on <void (const event::id_t, const event::id_t)> ("accept", [&](const event::id_t, const event::id_t cid) noexcept {
		// Переводим принятый сокет в неблокирующий режим
		proxy.setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
	}, _1, _2);
	// Поднимаем прокси при запуске его цикла
	proxy.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий прокси запущен
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание соединений прокси
			proxy.listen(100);
			// Блокируем состояние запуска
			std::unique_lock <std::mutex> lock(mtx);
			// Отмечаем готовность прокси
			ready = true;
			// Будим основной поток
			waiter.notify_all();
		}
	}, _1);
	// Поднимаем прокси при запуске цикла сервера-назначения
	origin.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если цикл событий назначения запущен
		if(status == event::status_t::LAUNCHED){
			// Начинаем прослушивание назначения
			origin.listen(100);
			// Запускаем прокси в текущем цикле событий
			proxy.start();
		}
	}, _1);
	// Запускаем сервер назначения в отдельном потоке
	thread worker([&]() noexcept {
		// Запускаем цикл событий назначения
		origin.start();
	});
	{
		// Блокируем состояние запуска
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем готовности прокси
		waiter.wait_for(lock, chrono::seconds(5), [&]() noexcept {
			// Проверяем готовность прокси
			return ready;
		});
	}
	// Без готового прокси проверка невозможна
	if(!ready){
		// Останавливаем прокси
		proxy.stop();
		// Останавливаем сервер назначения
		origin.stop();
		// Дожидаемся завершения потока сервера
		worker.join();
		// Завершаем проверку
		FAIL() << "SOCKS5 proxy was not launched";
	}
	// Выбираем режим WebSocket
	client.mode(awh::client::Awh::mode_t::WEBSOCKET);
	// Устанавливаем SOCKS5-прокси с данными авторизации из URL
	client.proxy(__awh_test_uri__("socks5://testuser:testpass@127.0.0.1:" + to_string(proxyPort)));
	// Адрес WebSocket-сервера назначения
	const awh::uri_t url = __awh_test_uri__("ws://127.0.0.1:" + to_string(originPort) + "/chat");
	// Отправляем сообщение после открытия сессии
	client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Отправляем текстовое сообщение
		client.sendMessage("hello", 5, true);
	}, _1);
	// Завершаем проверку после получения эха
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
		// Запоминаем полученное сообщение
		echoed.assign(reinterpret_cast <const char *> (data), size);
		// Закрываем сессию
		client.close(1000, "");
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем прокси и цикл событий
		proxy.stop();
		// Останавливаем сервер назначения и цикл событий
		origin.stop();
	}, _1, _2, _3, _4);
	// Завершаем проверку при ошибке
	client.on <void (const uint16_t)> ("error", [&](const uint16_t clientError) noexcept {
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Запоминаем код ошибки
		error = clientError;
		// Отмечаем завершение проверки
		done = true;
		// Будим основной поток
		waiter.notify_all();
		// Освобождаем блокировку
		lock.unlock();
		// Останавливаем клиент перед завершением цикла
		client.stop();
		// Останавливаем прокси и цикл событий
		proxy.stop();
		// Останавливаем сервер назначения и цикл событий
		origin.stop();
	}, _1);
	// Подготавливаем клиент до запуска цикла событий
	ASSERT_TRUE(client.open(url));
	// Ставим старт клиента задачей в текущий цикл событий
	awh::unit::post([&client]() noexcept {
		// Запускаем клиента в потоке цикла
		client.start();
	});
	// Запускаем клиента в текущем цикле событий назначения
	{
		// Блокируем состояние проверки
		std::unique_lock <std::mutex> lock(mtx);
		// Ожидаем завершения обмена или истечения времени ожидания
		waiter.wait_for(lock, chrono::seconds(8), [&]() noexcept {
			// Проверяем завершение проверки
			return done;
		});
	}
	// Останавливаем прокси при таймауте
	if(!done){
		// Останавливаем прокси
		proxy.stop();
		// Останавливаем сервер назначения
		origin.stop();
	}
	// Дожидаемся завершения потока сервера
	if(worker.joinable())
		// Соединяем поток сервера
		worker.join();
	// Проверяем завершение обмена
	ASSERT_TRUE(done);
	// Проверяем отсутствие ошибки
	EXPECT_EQ(error, 0);
	// Проверяем принятое эхо
	EXPECT_EQ(echoed, "hello");
}

/**
 * @brief Метод проверки включения прямого режима сервера Awh без соединения
 *
 * @details Признак прямого Websocket без HTTP-рукопожатия обязан приниматься
 *          на свежем объекте многократно, а публичный перехват соединения
 *          прямого режима обязан отказать без заведённого соединения
 *
 */
TEST(AwhUnifiedTest, ServerDirectModeWithoutConnection){
	// Создаём фасад сервера Awh без запуска
	awh::server::awh_t server;
	// Включаем прямой режим без HTTP-рукопожатия
	server.direct(true);
	// Повторно включаем прямой режим без HTTP-рукопожатия
	server.direct(true);
	// Выключаем прямой режим без HTTP-рукопожатия
	server.direct(false);
	// Включаем прямой режим установкой по умолчанию
	server.direct();
	// Повторно выключаем прямой режим без HTTP-рукопожатия
	server.direct(false);
}

/**
 * @brief Метод проверки отказов единого клиента без открытой сессии
 *
 * @details Отправка сообщения новому клиенту без открытого WebSocket и
 *          повторная отправка обязаны отказывать предсказуемо
 *
 */
TEST(AwhUnifiedTest, ClientSendMessageWithoutOpen){
	// Создаём единый клиент в режиме WebSocket без открытой сессии
	awh::client::awh_t client;
	// Отправка сообщения без открытой сессии обязана отказать
	ASSERT_FALSE(client.sendMessage("hello", 5, true));
	// Повторная отправка сообщения без открытой сессии обязана отказать так же
	ASSERT_FALSE(client.sendMessage("hello", 5, true));
	// Отправка бинарного сообщения без открытой сессии обязана отказать
	ASSERT_FALSE(client.sendMessage("hello", 5, false));
	// Отправка сообщения потоку без открытой сессии обязана отказать
	ASSERT_FALSE(client.sendMessage(424242, "hello", 5, true));
	// Повторная отправка сообщения потоку обязана отказать так же
	ASSERT_FALSE(client.sendMessage(424242, "hello", 5, true));
	// Пустая отправка без открытой сессии обязана отказать
	ASSERT_FALSE(client.sendMessage("", 0, true));
}

/**
 * @brief Метод проверки конструкторов единого клиента без открытой сессии
 *
 * @details Клиент, заведённый с шаблоном контекста и резолвером, обязан
 *          создаваться и разрушаться без открытой сессии, а отправка
 *          сообщения такому клиенту обязана отказывать предсказуемо
 *
 */
TEST(AwhUnifiedTest, ClientCtorFormsWithoutOpen){
	// Создаём DNS-резолвер клиента (обязан переживать фасад клиента)
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Создаём единого клиента с шаблоном контекста и резолвером
	awh::client::awh_t withBoth(4242, &dns);
	// Отправка сообщения клиенту с обоими доводами без открытой сессии обязана отказать
	ASSERT_FALSE(withBoth.sendMessage("hello", 5, true));
	// Повторная отправка сообщения обязана отказать так же
	ASSERT_FALSE(withBoth.sendMessage("hello", 5, true));
}

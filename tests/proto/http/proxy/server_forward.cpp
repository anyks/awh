/**
 * @file server_forward.cpp
 * @date 2026-11-28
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
 * @brief Статические тесты пересылки сервера HTTP-прокси (режим FORWARD) — проверка сборки
 *        запроса к целевому узлу в origin-form, разбора ответа целевого узла и сборки
 *        пересылаемого ответа клиенту, конвейера и кадрирования тела
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <string>
#include <memory>
#include <vector>
#include <utility>
#include <cstdint>

/**
 * Подключаем заголовочный файл проекта
 */
#include "server.hpp"

/**
 * Подписываемся на пространство имён HTTP-протокола
 */
using namespace awh::proto::http;

/**
 * Псевдонимы вложенных типов сервера HTTP-прокси
 */
using srv_t   = proxy::server_t;
// Псевдоним контекста обмена
using ctx_t   = proxy::server_t::ctx_t;
// Псевдоним состояния обмена
using state_t = proxy::server_t::state_t;
// Псевдоним режима обслуживания
using srv_mode_t = proxy::server_t::mode_t;

/**
 * @brief Метод проверки сборки запроса к целевому узлу в origin-form
 *
 */
TEST_F(HttpProxyServerFixture, ForwardRequestOriginFormTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос GET в absolute-form с заголовками клиента
	const std::string wire = "GET http://example.com/path?q=1 HTTP/1.1\r\nHost: example.com\r\nConnection: keep-alive\r\nProxy-Connection: keep-alive\r\nX-Custom: value\r\n\r\n";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Проверяем что режим обслуживания — пересылка
	ASSERT_EQ(ctx.mode, srv_mode_t::FORWARD);
	// Собираем запрос к целевому узлу
	std::string request;
	// Проверяем что запрос к целевому узлу собран
	ASSERT_TRUE(server->forwardRequest(ctx, request));
	// Проверяем что цель переписана в origin-form
	ASSERT_EQ(request.rfind("GET /path?q=1 HTTP/1.1\r\n", 0), 0u);
	// Проверяем наличие заголовка Host по адресату
	ASSERT_NE(request.find("Host: example.com\r\n"), std::string::npos);
	// Проверяем наличие заголовка Via
	ASSERT_NE(request.find("Via: 1.1 awh\r\n"), std::string::npos);
	// Проверяем что соединение с целевым узлом закрывается после ответа
	ASSERT_NE(request.find("Connection: close\r\n"), std::string::npos);
	// Проверяем что прикладной заголовок клиента переслан
	ASSERT_NE(request.find("X-Custom: value\r\n"), std::string::npos);
	// Проверяем что заголовок Proxy-Connection не переслан
	ASSERT_EQ(request.find("Proxy-Connection"), std::string::npos);
}

/**
 * @brief Метод проверки сборки запроса с нестандартным портом адресата
 *
 */
TEST_F(HttpProxyServerFixture, ForwardRequestHostPortTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос GET в absolute-form с нестандартным портом без заголовка Host
	const std::string wire = "GET http://example.com:8080/ HTTP/1.1\r\n\r\n";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Собираем запрос к целевому узлу
	std::string request;
	// Проверяем что запрос к целевому узлу собран
	ASSERT_TRUE(server->forwardRequest(ctx, request));
	// Проверяем что заголовок Host синтезирован с портом адресата
	ASSERT_NE(request.find("Host: example.com:8080\r\n"), std::string::npos);
}

/**
 * @brief Метод проверки сборки запроса с телом и Content-Length
 *
 */
TEST_F(HttpProxyServerFixture, ForwardRequestBodyTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос POST в absolute-form с телом
	const std::string wire = "POST http://example.com/submit HTTP/1.1\r\nHost: example.com\r\nContent-Length: 5\r\n\r\nhello";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Собираем запрос к целевому узлу
	std::string request;
	// Проверяем что запрос к целевому узлу собран
	ASSERT_TRUE(server->forwardRequest(ctx, request));
	// Проверяем что тело запроса переслано
	ASSERT_NE(request.find("\r\n\r\nhello"), std::string::npos);
	// Проверяем что размер тела объявлен
	ASSERT_NE(request.find("Content-Length: 5\r\n"), std::string::npos);
}

/**
 * @brief Метод проверки разбора ответа целевого узла с Content-Length
 *
 */
TEST_F(HttpProxyServerFixture, ParseResponseContentLengthTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем ответ целевого узла с телом, кадрируемым Content-Length
	const std::string wire = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 5\r\n\r\nhello";
	// Разбираем ответ целевого узла
	const size_t consumed = server->parseResponse(wire.data(), wire.size(), ctx);
	// Проверяем что ответ потреблён полностью
	ASSERT_EQ(consumed, wire.size());
	// Проверяем что код состояния ответа перенесён в контекст
	ASSERT_EQ(ctx.code, 200);
	// Проверяем что тело ответа перенесено в контекст
	ASSERT_EQ(ctx.body, "hello");
	// Проверяем что контекст перешёл в состояние завершённого обмена
	ASSERT_EQ(ctx.state, state_t::COMPLETED);
}

/**
 * @brief Метод проверки разбора ответа целевого узла с chunked и трейлерами
 *
 */
TEST_F(HttpProxyServerFixture, ParseResponseChunkedTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем ответ целевого узла с телом chunked и трейлером
	const std::string wire = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n6\r\n world\r\n0\r\nX-Check: sum\r\n\r\n";
	// Разбираем ответ целевого узла
	server->parseResponse(wire.data(), wire.size(), ctx);
	// Проверяем что тело ответа собрано из chunked блоков
	ASSERT_EQ(ctx.body, "hello world");
	// Проверяем что трейлер ответа перенесён в контекст
	ASSERT_EQ(ctx.trailers.size(), 1u);
	// Проверяем что контекст перешёл в состояние завершённого обмена
	ASSERT_EQ(ctx.state, state_t::COMPLETED);
}

/**
 * @brief Метод проверки разбора ответа целевого узла, кадрируемого закрытием
 *
 */
TEST_F(HttpProxyServerFixture, ParseResponseCloseFramedTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем ответ целевого узла без Content-Length и chunked
	const std::string wire = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n\r\nhello";
	// Разбираем ответ целевого узла
	server->parseResponse(wire.data(), wire.size(), ctx);
	// Проверяем что обмен ещё не завершён (тело кадрируется закрытием)
	ASSERT_NE(ctx.state, state_t::COMPLETED);
	// Уведомляем о закрытии соединения целевым узлом
	server->eofResponse(ctx);
	// Проверяем что тело ответа дочитано полностью
	ASSERT_EQ(ctx.body, "hello");
	// Проверяем что контекст перешёл в состояние завершённого обмена
	ASSERT_EQ(ctx.state, state_t::COMPLETED);
}

/**
 * @brief Метод проверки разбора последовательных ответов целевого узла одним модулем
 *
 */
TEST_F(HttpProxyServerFixture, ParseResponseSequentialTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем первый ответ целевого узла с телом
	const std::string first = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello";
	// Разбираем первый ответ целевого узла
	server->parseResponse(first.data(), first.size(), ctx);
	// Проверяем что тело первого ответа перенесено в контекст
	ASSERT_EQ(ctx.body, "hello");
	// Формируем второй ответ целевого узла с иным кодом и телом (конвейер)
	const std::string second = "HTTP/1.1 201 Created\r\nContent-Length: 5\r\n\r\nworld";
	// Разбираем второй ответ целевого узла тем же модулем
	server->parseResponse(second.data(), second.size(), ctx);
	// Проверяем что код второго ответа перенесён в контекст
	ASSERT_EQ(ctx.code, 201);
	// Проверяем что тело второго ответа перенесено в контекст (парсер сброшен)
	ASSERT_EQ(ctx.body, "world");
	// Проверяем что контекст перешёл в состояние завершённого обмена
	ASSERT_EQ(ctx.state, state_t::COMPLETED);
}

/**
 * @brief Метод проверки полного цикла пересылки запроса и ответа
 *
 */
TEST_F(HttpProxyServerFixture, ForwardFullCycleTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос GET в absolute-form
	this->feed(* server, ctx, "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\n\r\n");
	// Собираем запрос к целевому узлу
	std::string request;
	// Проверяем что запрос к целевому узлу собран
	ASSERT_TRUE(server->forwardRequest(ctx, request));
	// Формируем ответ целевого узла с заголовком hop-by-hop
	const std::string wire = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: keep-alive\r\nKeep-Alive: timeout=5\r\n\r\nok";
	// Разбираем ответ целевого узла
	server->parseResponse(wire.data(), wire.size(), ctx);
	// Проверяем что обмен с целевым узлом завершён
	ASSERT_EQ(ctx.state, state_t::COMPLETED);
	// Собираем пересылаемый ответ клиенту
	ASSERT_TRUE(server->response(ctx, ctx.code, ctx.headers, ctx.body, ctx.trailers));
	// Извлекаем собранный ответ клиенту
	const std::string answer = this->answer(* server, ctx);
	// Проверяем стартовую строку ответа клиенту
	ASSERT_EQ(answer.rfind("HTTP/1.1 200 OK", 0), 0u);
	// Проверяем что тело ответа переслано клиенту
	ASSERT_NE(answer.find("\r\n\r\nok"), std::string::npos);
	// Проверяем что заголовок hop-by-hop Keep-Alive не переслан клиенту
	ASSERT_EQ(answer.find("Keep-Alive"), std::string::npos);
}

/**
 * @brief Метод проверки конвейера запросов в режиме пересылки
 *
 */
TEST_F(HttpProxyServerFixture, ForwardPipelineTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем два запроса GET в одном буфере (конвейер)
	const std::string wire = "GET http://example.com/first HTTP/1.1\r\nHost: example.com\r\n\r\nGET http://example.com/second HTTP/1.1\r\nHost: example.com\r\n\r\n";
	// Разбираем конвейер запросов клиента
	this->feed(* server, ctx, wire);
	// Проверяем что выдан первый запрос конвейера
	ASSERT_EQ(ctx.uri, "http://example.com/first");
	// Собираем запрос к целевому узлу для первого запроса
	std::string request;
	// Проверяем что запрос к целевому узлу собран
	ASSERT_TRUE(server->forwardRequest(ctx, request));
	// Формируем ответ целевого узла на первый запрос
	const std::string reply = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok";
	// Разбираем ответ целевого узла
	server->parseResponse(reply.data(), reply.size(), ctx);
	// Собираем пересылаемый ответ клиенту (keep-alive выдаёт следующий запрос)
	ASSERT_TRUE(server->response(ctx, ctx.code, ctx.headers, ctx.body, ctx.trailers));
	// Извлекаем собранный ответ клиенту
	this->answer(* server, ctx);
	// Проверяем что контекст выдал второй запрос конвейера
	ASSERT_EQ(ctx.uri, "http://example.com/second");
	// Проверяем что контекст снова ожидает решения
	ASSERT_EQ(ctx.state, state_t::REQUEST);
}

/**
 * @brief Метод проверки обслуживания ожидания 100 Continue
 *
 */
TEST_F(HttpProxyServerFixture, ForwardExpectContinueTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем заголовки запроса POST с ожиданием 100 Continue без тела
	const std::string head = "POST http://example.com/submit HTTP/1.1\r\nHost: example.com\r\nExpect: 100-continue\r\nContent-Length: 5\r\n\r\n";
	// Разбираем заголовки запроса клиента
	this->feed(* server, ctx, head);
	// Проверяем что запрос ещё не завершён (тело не получено)
	ASSERT_EQ(ctx.state, state_t::NONE);
	// Проверяем что модуль сигнализирует о необходимости выдачи 100 Continue
	ASSERT_TRUE(ctx.expectContinue);
	// Собираем промежуточный ответ 100 Continue
	ASSERT_TRUE(server->continueResponse(ctx));
	// Извлекаем собранный промежуточный ответ клиенту
	const std::string interim = this->answer(* server, ctx);
	// Проверяем что выдан информационный ответ 100 Continue
	ASSERT_EQ(interim.rfind("HTTP/1.1 100 ", 0), 0u);
	// Проверяем что промежуточный ответ завершён пустой строкой без тела
	ASSERT_NE(interim.find("\r\n\r\n"), std::string::npos);
	// Разбираем тело запроса клиента
	this->feed(* server, ctx, "hello");
	// Проверяем что запрос разобран и ожидает решения
	ASSERT_EQ(ctx.state, state_t::REQUEST);
	// Проверяем что тело запроса получено
	ASSERT_EQ(ctx.body, "hello");
	// Собираем запрос к целевому узлу
	std::string request;
	// Проверяем что запрос к целевому узлу собран
	ASSERT_TRUE(server->forwardRequest(ctx, request));
	// Проверяем что заголовок Expect не переслан (прокси обслужил его самостоятельно)
	ASSERT_EQ(request.find("Expect:"), std::string::npos);
	// Проверяем что тело запроса переслано
	ASSERT_NE(request.find("\r\n\r\nhello"), std::string::npos);
}

/**
 * @brief Метод проверки переключения протокола по запросу Upgrade
 *
 */
TEST_F(HttpProxyServerFixture, ForwardUpgradeTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос GET с переключением протокола на websocket
	const std::string wire = "GET http://example.com/chat HTTP/1.1\r\nHost: example.com\r\nConnection: upgrade\r\nUpgrade: websocket\r\n\r\n";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Проверяем что запрос разобран и ожидает решения
	ASSERT_EQ(ctx.state, state_t::REQUEST);
	// Проверяем что отмечен запрос переключения протокола
	ASSERT_TRUE(ctx.upgrade);
	// Собираем запрос к целевому узлу
	std::string request;
	// Проверяем что запрос к целевому узлу собран
	ASSERT_TRUE(server->forwardRequest(ctx, request));
	// Проверяем что заголовок Upgrade переслан
	ASSERT_NE(request.find("Upgrade: websocket\r\n"), std::string::npos);
	// Проверяем что заголовок Connection: upgrade переслан
	ASSERT_NE(request.find("Connection: upgrade\r\n"), std::string::npos);
	// Проверяем что принудительного закрытия соединения с целью нет
	ASSERT_EQ(request.find("Connection: close\r\n"), std::string::npos);
	// Формируем ответ целевого узла 101 Switching Protocols
	const std::string reply = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: upgrade\r\n\r\n";
	// Разбираем ответ целевого узла
	server->parseResponse(reply.data(), reply.size(), ctx);
	// Проверяем что обмен с целевым узлом завершён
	ASSERT_EQ(ctx.state, state_t::COMPLETED);
	// Проверяем код ответа переключения протокола
	ASSERT_EQ(ctx.code, 101);
	// Проверяем что контекст перешёл в режим туннеля
	ASSERT_EQ(ctx.mode, srv_mode_t::TUNNEL);
	// Собираем ответ 101 Switching Protocols клиенту
	ASSERT_TRUE(server->switchProtocol(ctx));
	// Извлекаем собранный ответ клиенту
	const std::string answer = this->answer(* server, ctx);
	// Проверяем что выдан ответ 101 Switching Protocols
	ASSERT_EQ(answer.rfind("HTTP/1.1 101 ", 0), 0u);
	// Проверяем что заголовок Upgrade сохранён в ответе клиенту
	ASSERT_NE(answer.find("Upgrade: websocket\r\n"), std::string::npos);
}

/**
 * @brief Метод проверки потоковой передачи фрагментов тела запроса
 *
 */
TEST_F(HttpProxyServerFixture, ForwardRequestBodyStreamingTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Накопитель потоковых фрагментов тела запроса
	std::string chunks = "";
	// Признак завершения потокового тела запроса
	bool completed = false;
	// Включаем потоковый режим и запоминаем фрагменты тела запроса
	server->streaming(true, [&chunks, &completed](const void * buffer, const size_t size, const bool end) noexcept {
		// Дописываем фрагмент тела запроса
		chunks.append(static_cast <const char *> (buffer), size);
		// Запоминаем признак завершения тела
		completed = end;
		// Продолжаем разбор
		return true;
	});
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос POST в absolute-form с телом
	const std::string wire = "POST http://example.com/submit HTTP/1.1\r\nHost: example.com\r\nContent-Length: 5\r\n\r\nhello";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Проверяем что фрагмент тела выдан потоково
	ASSERT_EQ(chunks, "hello");
	// Проверяем что тело запроса не буферизовано в контексте
	ASSERT_TRUE(ctx.body.empty());
	// Проверяем что завершение тела передано потребителю
	ASSERT_TRUE(completed);
}

/**
 * @brief Метод проверки потоковой передачи фрагментов тела ответа
 *
 */
TEST_F(HttpProxyServerFixture, ParseResponseBodyStreamingTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Накопитель потоковых фрагментов тела ответа
	std::string chunks = "";
	// Признак завершения потокового тела ответа
	bool completed = false;
	// Включаем потоковый режим и запоминаем фрагменты тела ответа
	server->streaming(true, nullptr, [&chunks, &completed](const void * buffer, const size_t size, const bool end) noexcept {
		// Дописываем фрагмент тела ответа
		chunks.append(static_cast <const char *> (buffer), size);
		// Запоминаем признак завершения тела
		completed = end;
		// Продолжаем разбор
		return true;
	});
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем ответ целевого узла с телом, кадрируемым Content-Length
	const std::string wire = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello";
	// Разбираем ответ целевого узла
	server->parseResponse(wire.data(), wire.size(), ctx);
	// Проверяем что фрагмент тела выдан потоково
	ASSERT_EQ(chunks, "hello");
	// Проверяем что тело ответа не буферизовано в контексте
	ASSERT_TRUE(ctx.body.empty());
	// Проверяем что завершение тела передано потребителю
	ASSERT_TRUE(completed);
}

/**
 * @brief Метод проверки возврата к буферизации после выключения потокового режима
 *
 */
TEST_F(HttpProxyServerFixture, ForwardRequestBodyStreamingDisabledTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Счётчик вызовов функции выдачи фрагментов тела
	size_t calls = 0;
	// Включаем потоковый режим
	server->streaming(true, [&calls](const void *, const size_t, const bool) noexcept {
		// Учитываем вызов функции выдачи фрагмента
		++calls;
		// Продолжаем разбор
		return true;
	});
	// Выключаем потоковый режим
	server->streaming(false);
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос POST в absolute-form с телом
	const std::string wire = "POST http://example.com/submit HTTP/1.1\r\nHost: example.com\r\nContent-Length: 5\r\n\r\nhello";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Проверяем что потоковый колбэк не вызывался
	ASSERT_EQ(calls, 0u);
	// Проверяем что тело запроса буферизовано обычным путём
	ASSERT_EQ(ctx.body, "hello");
}

/**
 * @brief Метод проверки завершения потокового тела запроса при кадрировании chunked
 *
 */
TEST_F(HttpProxyServerFixture, ForwardRequestChunkedBodyStreamingTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Накопитель потоковых фрагментов тела запроса
	std::string chunks = "";
	// Число сигналов завершения потокового тела запроса
	size_t completions = 0;
	// Включаем потоковый режим и запоминаем фрагменты тела запроса
	server->streaming(true, [&chunks, &completions](const void * buffer, const size_t size, const bool end) noexcept {
		// Дописываем фрагмент тела запроса
		chunks.append(static_cast <const char *> (buffer), size);
		// Учитываем сигнал завершения тела
		completions += (end ? 1u : 0u);
		// Продолжаем разбор
		return true;
	});
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос POST в absolute-form с телом chunked
	const std::string wire = "POST http://example.com/submit HTTP/1.1\r\nHost: example.com\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n\r\n";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Проверяем что фрагменты тела выданы потоково
	ASSERT_EQ(chunks, "hello");
	// Проверяем что тело запроса не буферизовано в контексте
	ASSERT_TRUE(ctx.body.empty());
	// Проверяем что завершение тела передано потребителю один раз
	ASSERT_EQ(completions, 1u);
}

/**
 * @brief Метод проверки завершения потокового тела ответа при кадрировании chunked
 *
 */
TEST_F(HttpProxyServerFixture, ParseResponseChunkedBodyStreamingTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Накопитель потоковых фрагментов тела ответа
	std::string chunks = "";
	// Число сигналов завершения потокового тела ответа
	size_t completions = 0;
	// Включаем потоковый режим и запоминаем фрагменты тела ответа
	server->streaming(true, nullptr, [&chunks, &completions](const void * buffer, const size_t size, const bool end) noexcept {
		// Дописываем фрагмент тела ответа
		chunks.append(static_cast <const char *> (buffer), size);
		// Учитываем сигнал завершения тела
		completions += (end ? 1u : 0u);
		// Продолжаем разбор
		return true;
	});
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем ответ целевого узла с телом chunked
	const std::string wire = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n\r\n";
	// Разбираем ответ целевого узла
	server->parseResponse(wire.data(), wire.size(), ctx);
	// Проверяем что фрагменты тела выданы потоково
	ASSERT_EQ(chunks, "hello");
	// Проверяем что тело ответа не буферизовано в контексте
	ASSERT_TRUE(ctx.body.empty());
	// Проверяем что завершение тела передано потребителю один раз
	ASSERT_EQ(completions, 1u);
}
/**
 * @brief Метод проверки ранней сборки заголовков и фрагментов тела запроса
 *
 */
TEST_F(HttpProxyServerFixture, ForwardStreamingHeadAndChunksTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Включаем потоковый режим тела запроса
	server->streaming(true, [](const void *, const size_t, const bool) noexcept {
		// Продолжаем разбор
		return true;
	});
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем блок заголовков запроса с телом Content-Length
	const std::string head = "POST http://example.com/submit HTTP/1.1\r\nHost: example.com\r\nContent-Length: 5\r\n\r\n";
	// Разбираем блок заголовков запроса клиента
	this->feed(* server, ctx, head);
	// Накопитель собранных октетов запроса к целевому узлу
	std::string wire = "";
	// Собираем заголовки пересылаемого запроса до получения тела
	ASSERT_TRUE(server->forwardHead(ctx, wire));
	// Проверяем что длина тела объявлена по заголовкам клиента
	ASSERT_NE(wire.find("Content-Length: 5\r\n"), std::string::npos) << wire;
	// Очищаем накопитель октетов
	wire.clear();
	// Собираем первый фрагмент тела запроса
	ASSERT_TRUE(server->forwardChunk("he", 2, wire));
	// Проверяем что фрагмент тела выдан без кадрирования
	ASSERT_EQ(wire, "he");
	// Очищаем накопитель октетов
	wire.clear();
	// Собираем второй фрагмент тела запроса
	ASSERT_TRUE(server->forwardChunk("llo", 3, wire));
	// Проверяем что фрагмент тела выдан без кадрирования
	ASSERT_EQ(wire, "llo");
	// Очищаем накопитель октетов
	wire.clear();
	// Завершаем тело запроса без трейлеров
	ASSERT_TRUE(server->forwardTail(ctx.trailers, wire));
	// Проверяем что для Content-Length завершение не добавляет октетов
	ASSERT_TRUE(wire.empty());
}
/**
 * @brief Метод проверки ранней сборки заголовков и chunked-фрагментов тела запроса
 *
 */
TEST_F(HttpProxyServerFixture, ForwardStreamingChunkedHeadTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Включаем потоковый режим тела запроса
	server->streaming(true, [](const void *, const size_t, const bool) noexcept {
		// Продолжаем разбор
		return true;
	});
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем блок заголовков запроса с chunked-телом
	const std::string head = "POST http://example.com/submit HTTP/1.1\r\nHost: example.com\r\nTransfer-Encoding: chunked\r\n\r\n";
	// Разбираем блок заголовков запроса клиента
	this->feed(* server, ctx, head);
	// Накопитель собранных октетов запроса к целевому узлу
	std::string wire = "";
	// Собираем заголовки пересылаемого запроса до получения тела
	ASSERT_TRUE(server->forwardHead(ctx, wire));
	// Проверяем что chunked-кадрирование перенесено в запрос к целевому узлу
	ASSERT_NE(wire.find("Transfer-Encoding: chunked\r\n"), std::string::npos);
	// Очищаем накопитель октетов
	wire.clear();
	// Собираем фрагмент тела запроса
	ASSERT_TRUE(server->forwardChunk("hello", 5, wire));
	// Проверяем что фрагмент тела выдан chunked-кадром
	ASSERT_EQ(wire, "5\r\nhello\r\n");
	// Очищаем накопитель октетов
	wire.clear();
	// Завершаем тело запроса без трейлеров
	ASSERT_TRUE(server->forwardTail(ctx.trailers, wire));
	// Проверяем что тело закрыто завершающим chunked-кадром
	ASSERT_EQ(wire, "0\r\n\r\n");
}
/**
 * @brief Метод проверки ранней сборки заголовков и фрагментов тела ответа
 *
 */
TEST_F(HttpProxyServerFixture, ParseResponseStreamingHeadAndChunksTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Включаем потоковый режим тела ответа
	server->streaming(true, nullptr, [](const void *, const size_t, const bool) noexcept {
		// Продолжаем разбор
		return true;
	});
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос клиента для определения версии обмена
	const std::string request = "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\n\r\n";
	// Разбираем запрос клиента
	this->feed(* server, ctx, request);
	// Формируем блок заголовков ответа с телом Content-Length
	const std::string head = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\n";
	// Разбираем блок заголовков ответа целевого узла
	server->parseResponse(head.data(), head.size(), ctx);
	// Проверяем что потоковая передача тела ответа активна
	ASSERT_TRUE(server->streamingResponse());
	// Накопитель собранных октетов ответа клиенту
	std::string wire = "";
	// Собираем заголовки пересылаемого ответа до получения тела
	ASSERT_TRUE(server->responseHead(ctx, wire));
	// Проверяем что ответ начинается со строки состояния
	ASSERT_EQ(wire.rfind("HTTP/1.1 200 OK\r\n", 0), 0u);
	// Проверяем что известная длина тела ответа сохранена
	ASSERT_NE(wire.find("Content-Length: 5\r\n"), std::string::npos);
	// Проверяем что кадрирование chunked не добавлено при известной длине
	ASSERT_EQ(wire.find("Transfer-Encoding"), std::string::npos);
	// Очищаем накопитель октетов
	wire.clear();
	// Собираем фрагмент тела ответа
	ASSERT_TRUE(server->responseChunk("hello", 5, wire));
	// Проверяем что фрагмент тела выдан без кадрирования
	ASSERT_EQ(wire, "hello");
	// Очищаем накопитель октетов
	wire.clear();
	// Завершаем тело ответа без трейлеров
	ASSERT_TRUE(server->responseTail(ctx.trailers, wire));
	// Проверяем что для известной длины завершение не добавляет октетов
	ASSERT_TRUE(wire.empty());
}
/**
 * @brief Метод проверки ранней сборки chunked-ответа целевого узла
 *
 */
TEST_F(HttpProxyServerFixture, ParseResponseStreamingChunkedHeadTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Включаем потоковый режим тела ответа
	server->streaming(true, nullptr, [](const void *, const size_t, const bool) noexcept {
		// Продолжаем разбор
		return true;
	});
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос клиента для определения версии обмена
	const std::string request = "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\n\r\n";
	// Разбираем запрос клиента
	this->feed(* server, ctx, request);
	// Формируем блок заголовков ответа с chunked-телом
	const std::string head = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n";
	// Разбираем блок заголовков ответа целевого узла
	server->parseResponse(head.data(), head.size(), ctx);
	// Проверяем что потоковая передача тела ответа активна
	ASSERT_TRUE(server->streamingResponse());
	// Накопитель собранных октетов ответа клиенту
	std::string wire = "";
	// Собираем заголовки пересылаемого ответа до получения тела
	ASSERT_TRUE(server->responseHead(ctx, wire));
	// Проверяем что тело ответа объявлено chunked-кадрированием
	ASSERT_NE(wire.find("Transfer-Encoding: chunked\r\n"), std::string::npos);
	// Очищаем накопитель октетов
	wire.clear();
	// Собираем фрагмент тела ответа
	ASSERT_TRUE(server->responseChunk("hello", 5, wire));
	// Проверяем что фрагмент тела выдан chunked-кадром
	ASSERT_EQ(wire, "5\r\nhello\r\n");
	// Очищаем накопитель октетов
	wire.clear();
	// Завершаем тело ответа без трейлеров
	ASSERT_TRUE(server->responseTail(ctx.trailers, wire));
	// Проверяем что тело закрыто завершающим chunked-кадром
	ASSERT_EQ(wire, "0\r\n\r\n");
}

/**
 * @file server_static.cpp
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
 * @brief Статические тесты сервера HTTP-прокси — проверка разбора запросов CONNECT и absolute-form,
 *        сборки ответов прокси (200/407/ошибки/пересылка), авторизации Basic/Bearer/Digest,
 *        конвейера запросов и отвержения бракованных целей и smuggling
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
 * @brief Метод проверки разбора запроса CONNECT для FQDN-адреса
 *
 */
TEST_F(HttpProxyServerFixture, ConnectParseFqdnTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос CONNECT к прокси
	const std::string wire = "CONNECT example.com:443 HTTP/1.1\r\nHost: example.com:443\r\n\r\n";
	// Разбираем запрос клиента
	const size_t consumed = this->feed(* server, ctx, wire);
	// Проверяем что запрос потреблён полностью
	ASSERT_EQ(consumed, wire.size());
	// Проверяем что режим обслуживания — туннель
	ASSERT_EQ(ctx.mode, srv_mode_t::TUNNEL);
	// Проверяем что метод запроса распознан как CONNECT
	ASSERT_EQ(ctx.method, method_t::CONNECT);
	// Проверяем что имя узла адресата разобрано
	ASSERT_EQ(ctx.host, "example.com");
	// Проверяем что порт адресата разобран
	ASSERT_EQ(ctx.port, 443);
	// Проверяем что контекст перешёл в состояние ожидания решения
	ASSERT_EQ(ctx.state, state_t::REQUEST);
}

/**
 * @brief Метод проверки разбора запроса CONNECT для IPv4-адреса
 *
 */
TEST_F(HttpProxyServerFixture, ConnectParseIpv4Test){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос CONNECT к IPv4-адресу
	const std::string wire = "CONNECT 192.0.2.1:8080 HTTP/1.1\r\nHost: 192.0.2.1:8080\r\n\r\n";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Проверяем что имя узла адресата разобрано
	ASSERT_EQ(ctx.host, "192.0.2.1");
	// Проверяем что порт адресата разобран
	ASSERT_EQ(ctx.port, 8080);
}

/**
 * @brief Метод проверки разбора запроса CONNECT для IPv6-адреса в скобках
 *
 */
TEST_F(HttpProxyServerFixture, ConnectParseIpv6Test){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос CONNECT к IPv6-адресу в скобках
	const std::string wire = "CONNECT [2001:db8::1]:443 HTTP/1.1\r\nHost: [2001:db8::1]:443\r\n\r\n";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Проверяем что имя узла адресата разобрано без скобок
	ASSERT_EQ(ctx.host, "2001:db8::1");
	// Проверяем что порт адресата разобран
	ASSERT_EQ(ctx.port, 443);
}

/**
 * @brief Метод проверки разбора запроса FORWARD в absolute-form
 *
 */
TEST_F(HttpProxyServerFixture, ForwardParseAbsoluteTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос GET в absolute-form
	const std::string wire = "GET http://example.com/path HTTP/1.1\r\nHost: example.com\r\n\r\n";
	// Разбираем запрос клиента
	const size_t consumed = this->feed(* server, ctx, wire);
	// Проверяем что запрос потреблён полностью
	ASSERT_EQ(consumed, wire.size());
	// Проверяем что режим обслуживания — пересылка
	ASSERT_EQ(ctx.mode, srv_mode_t::FORWARD);
	// Проверяем что метод запроса распознан как GET
	ASSERT_EQ(ctx.method, method_t::GET);
	// Проверяем что цель запроса сохранена в принятом виде
	ASSERT_EQ(ctx.uri, "http://example.com/path");
	// Проверяем что имя узла адресата разобрано
	ASSERT_EQ(ctx.host, "example.com");
	// Проверяем что порт не указан
	ASSERT_EQ(ctx.port, 0);
	// Проверяем что контекст перешёл в состояние ожидания решения
	ASSERT_EQ(ctx.state, state_t::REQUEST);
}

/**
 * @brief Метод проверки разбора запроса FORWARD с явным портом
 *
 */
TEST_F(HttpProxyServerFixture, ForwardParsePortTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос GET с явным портом адресата
	const std::string wire = "GET http://example.com:8080/ HTTP/1.1\r\nHost: example.com:8080\r\n\r\n";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Проверяем что имя узла адресата разобрано
	ASSERT_EQ(ctx.host, "example.com");
	// Проверяем что порт адресата разобран
	ASSERT_EQ(ctx.port, 8080);
}

/**
 * @brief Метод проверки разбора тела запроса FORWARD
 *
 */
TEST_F(HttpProxyServerFixture, ForwardParseBodyTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос POST с телом
	const std::string wire = "POST http://example.com/submit HTTP/1.1\r\nHost: example.com\r\nContent-Length: 5\r\n\r\nhello";
	// Разбираем запрос клиента
	const size_t consumed = this->feed(* server, ctx, wire);
	// Проверяем что запрос потреблён полностью
	ASSERT_EQ(consumed, wire.size());
	// Проверяем что метод запроса распознан как POST
	ASSERT_EQ(ctx.method, method_t::POST);
	// Проверяем что тело запроса собрано
	ASSERT_EQ(ctx.body, "hello");
}

/**
 * @brief Метод проверки сборки успешного ответа на запрос CONNECT
 *
 */
TEST_F(HttpProxyServerFixture, EstablishedTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Разбираем запрос CONNECT клиента
	this->feed(* server, ctx, "CONNECT example.com:443 HTTP/1.1\r\nHost: example.com:443\r\n\r\n");
	// Собираем успешный ответ на запрос CONNECT
	ASSERT_TRUE(server->established(ctx));
	// Извлекаем собранный ответ клиенту
	const std::string wire = this->answer(* server, ctx);
	// Проверяем стартовую строку успешного ответа
	ASSERT_EQ(wire.rfind("HTTP/1.1 200 Connection established", 0), 0u);
	// Проверяем наличие обязательного заголовка даты
	ASSERT_NE(wire.find("Date: "), std::string::npos);
	// Проверяем что ответ завершается пустой строкой без тела
	ASSERT_EQ(wire.compare(wire.size() - 4, 4, "\r\n\r\n"), 0);
	// Проверяем что код состояния ответа сохранён
	ASSERT_EQ(ctx.code, 200);
	// Проверяем что туннель установлен
	ASSERT_EQ(ctx.state, state_t::COMPLETED);
}

/**
 * @brief Метод проверки сохранности early data за запросом CONNECT
 *
 */
TEST_F(HttpProxyServerFixture, ConnectEarlyDataTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос CONNECT
	const std::string request = "CONNECT example.com:443 HTTP/1.1\r\nHost: example.com:443\r\n\r\n";
	// Формируем буфер с early data за запросом CONNECT
	const std::string wire = (request + "\x16\x03\x01 early");
	// Разбираем запрос клиента
	const size_t consumed = this->feed(* server, ctx, wire);
	// Проверяем что потреблён только запрос CONNECT без early data
	ASSERT_EQ(consumed, request.size());
	// Проверяем что контекст перешёл в состояние ожидания решения
	ASSERT_EQ(ctx.state, state_t::REQUEST);
}

/**
 * @brief Метод проверки сборки ответа 407 с вызовом Basic
 *
 */
TEST_F(HttpProxyServerFixture, ChallengeBasicTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Устанавливаем область авторизации
	server->realm("test");
	// Устанавливаем схему авторизации Basic
	server->scheme(auth_t::type_t::BASIC);
	// Создаём контекст обмена
	ctx_t ctx;
	// Разбираем запрос CONNECT клиента
	this->feed(* server, ctx, "CONNECT example.com:443 HTTP/1.1\r\nHost: example.com:443\r\n\r\n");
	// Собираем ответ 407 с вызовом авторизации
	ASSERT_TRUE(server->challenge(ctx));
	// Извлекаем собранный ответ клиенту
	const std::string wire = this->answer(* server, ctx);
	// Проверяем стартовую строку ответа 407
	ASSERT_EQ(wire.rfind("HTTP/1.1 407 Proxy Authentication Required", 0), 0u);
	// Проверяем наличие заголовка вызова авторизации Basic
	ASSERT_NE(wire.find("Proxy-Authenticate: Basic"), std::string::npos);
	// Проверяем наличие области авторизации в вызове
	ASSERT_NE(wire.find("realm=\"test\""), std::string::npos);
	// Проверяем что соединение сохраняется для повторного запроса
	ASSERT_NE(wire.find("Connection: keep-alive"), std::string::npos);
	// Проверяем наличие тела ответа 407
	ASSERT_NE(wire.find("\r\n\r\n407 Proxy Authentication Required"), std::string::npos);
	// Проверяем что код состояния ответа сохранён
	ASSERT_EQ(ctx.code, 407);
	// Проверяем что счётчик вызовов увеличен
	ASSERT_EQ(ctx.retries, 1);
	// Проверяем что контекст перешёл в состояние ожидания учётных данных
	ASSERT_EQ(ctx.state, state_t::AUTH);
}

/**
 * @brief Метод проверки сборки вызова Digest
 *
 */
TEST_F(HttpProxyServerFixture, ChallengeDigestTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Устанавливаем область авторизации
	server->realm("test");
	// Устанавливаем схему авторизации Digest
	server->scheme(auth_t::type_t::DIGEST);
	// Создаём контекст обмена
	ctx_t ctx;
	// Разбираем запрос GET клиента
	this->feed(* server, ctx, "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\n\r\n");
	// Собираем ответ 407 с вызовом авторизации
	ASSERT_TRUE(server->challenge(ctx));
	// Извлекаем собранный ответ клиенту
	const std::string wire = this->answer(* server, ctx);
	// Проверяем наличие заголовка вызова авторизации Digest
	ASSERT_NE(wire.find("Proxy-Authenticate: Digest"), std::string::npos);
	// Проверяем наличие области авторизации в вызове
	ASSERT_NE(wire.find("realm=\"test\""), std::string::npos);
	// Проверяем наличие одноразового числа в вызове
	ASSERT_NE(wire.find("nonce="), std::string::npos);
	// Проверяем что контекст перешёл в состояние ожидания учётных данных
	ASSERT_EQ(ctx.state, state_t::AUTH);
}

/**
 * @brief Метод проверки сборки ответа ошибки прокси
 *
 */
TEST_F(HttpProxyServerFixture, FailureTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Разбираем запрос GET клиента
	this->feed(* server, ctx, "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\n\r\n");
	// Собираем ответ ошибки 502
	ASSERT_TRUE(server->failure(ctx, 502));
	// Извлекаем собранный ответ клиенту
	const std::string wire = this->answer(* server, ctx);
	// Проверяем стартовую строку ответа ошибки
	ASSERT_EQ(wire.rfind("HTTP/1.1 502 Bad Gateway", 0), 0u);
	// Проверяем что соединение закрывается после ответа ошибки
	ASSERT_NE(wire.find("Connection: close"), std::string::npos);
	// Проверяем наличие тела ответа ошибки
	ASSERT_NE(wire.find("\r\n\r\n502 Bad Gateway"), std::string::npos);
	// Проверяем что код состояния ответа сохранён
	ASSERT_EQ(ctx.code, 502);
	// Проверяем что контекст перешёл в состояние ошибки обмена
	ASSERT_EQ(ctx.state, state_t::BROKEN);
}

/**
 * @brief Метод проверки сборки ответов ошибок с различными кодами
 *
 */
TEST_F(HttpProxyServerFixture, FailureCodesTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Таблица кодов ошибок и их стандартных пояснений
	const std::vector <std::pair <uint16_t, std::string>> codes = {
		{400, "Bad Request"}, {403, "Forbidden"}, {504, "Gateway Timeout"}, {505, "HTTP Version Not Supported"}
	};
	/**
	 * Проверяем сборку ответа для каждого кода ошибки
	 */
	for(const auto & item : codes){
		// Создаём контекст обмена
		ctx_t ctx;
		// Разбираем запрос GET клиента
		this->feed(* server, ctx, "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\n\r\n");
		// Собираем ответ ошибки с очередным кодом
		ASSERT_TRUE(server->failure(ctx, item.first));
		// Извлекаем собранный ответ клиенту
		const std::string wire = this->answer(* server, ctx);
		// Проверяем наличие пояснения к коду ошибки в ответе
		ASSERT_NE(wire.find(item.second), std::string::npos);
		// Проверяем что код состояния ответа сохранён
		ASSERT_EQ(ctx.code, item.first);
		// Подготавливаем сервер к следующему обмену
		server->reset(ctx);
	}
}

/**
 * @brief Метод проверки сборки пересылаемого ответа целевого узла
 *
 */
TEST_F(HttpProxyServerFixture, ResponseForwardTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Разбираем запрос GET клиента
	this->feed(* server, ctx, "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\n\r\n");
	// Заголовки ответа целевого узла
	const std::vector <std::pair <std::string, std::string>> headers = {{"Content-Type", "text/plain"}};
	// Собираем пересылаемый ответ целевого узла
	ASSERT_TRUE(server->response(ctx, 200, headers, "hello", {}));
	// Извлекаем собранный ответ клиенту
	const std::string wire = this->answer(* server, ctx);
	// Проверяем стартовую строку успешного ответа
	ASSERT_EQ(wire.compare(0, 15, "HTTP/1.1 200 OK"), 0);
	// Проверяем наличие заголовка типа тела
	ASSERT_NE(wire.find("Content-Type: text/plain"), std::string::npos);
	// Проверяем наличие заголовка размера тела
	ASSERT_NE(wire.find("Content-Length: 5"), std::string::npos);
	// Проверяем что тело ответа переслано
	ASSERT_NE(wire.find("\r\n\r\nhello"), std::string::npos);
	// Проверяем что код состояния ответа сохранён
	ASSERT_EQ(ctx.code, 200);
	// Проверяем что контекст перешёл в ожидание нового запроса (keep-alive)
	ASSERT_EQ(ctx.state, state_t::NONE);
}

/**
 * @brief Метод проверки исключения не пересылаемых заголовков ответа
 *
 */
TEST_F(HttpProxyServerFixture, ResponseHopByHopTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Разбираем запрос GET клиента
	this->feed(* server, ctx, "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\n\r\n");
	// Заголовки ответа узла с hop-by-hop и названными токенами Connection
	const std::vector <std::pair <std::string, std::string>> headers = {
		{"Connection", "keep-alive, X-Custom"}, {"Keep-Alive", "timeout=5"},
		{"X-Custom", "secret"}, {"Content-Type", "text/plain"}
	};
	// Собираем пересылаемый ответ целевого узла
	ASSERT_TRUE(server->response(ctx, 200, headers, "hello", {}));
	// Извлекаем собранный ответ клиенту
	const std::string wire = this->answer(* server, ctx);
	// Проверяем что пересылаемый заголовок сохранён
	ASSERT_NE(wire.find("Content-Type: text/plain"), std::string::npos);
	// Проверяем что заголовок Connection исключён
	ASSERT_EQ(wire.find("Connection:"), std::string::npos);
	// Проверяем что заголовок Keep-Alive исключён
	ASSERT_EQ(wire.find("Keep-Alive:"), std::string::npos);
	// Проверяем что названный токеном Connection заголовок исключён
	ASSERT_EQ(wire.find("X-Custom:"), std::string::npos);
}

/**
 * @brief Метод проверки отсутствия тела в ответе на HEAD
 *
 */
TEST_F(HttpProxyServerFixture, ResponseHeadTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Разбираем запрос HEAD клиента
	this->feed(* server, ctx, "HEAD http://example.com/ HTTP/1.1\r\nHost: example.com\r\n\r\n");
	// Заголовки ответа целевого узла
	const std::vector <std::pair <std::string, std::string>> headers = {{"Content-Type", "text/plain"}};
	// Собираем пересылаемый ответ целевого узла на HEAD
	ASSERT_TRUE(server->response(ctx, 200, headers, "hello", {}));
	// Извлекаем собранный ответ клиенту
	const std::string wire = this->answer(* server, ctx);
	// Проверяем что тело ответа не переслано
	ASSERT_EQ(wire.find("hello"), std::string::npos);
	// Проверяем что ответ завершается пустой строкой
	ASSERT_EQ(wire.compare(wire.size() - 4, 4, "\r\n\r\n"), 0);
}

/**
 * @brief Метод проверки пересылки трейлеров ответа целевого узла
 *
 */
TEST_F(HttpProxyServerFixture, ResponseTrailersTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Разбираем запрос GET клиента
	this->feed(* server, ctx, "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\n\r\n");
	// Трейлеры ответа целевого узла
	const std::vector <std::pair <std::string, std::string>> trailers = {{"X-Check", "sum"}};
	// Собираем пересылаемый ответ с трейлерами
	ASSERT_TRUE(server->response(ctx, 200, {}, "hello", trailers));
	// Извлекаем собранный ответ клиенту
	const std::string wire = this->answer(* server, ctx);
	// Проверяем что тело кадрируется chunked
	ASSERT_NE(wire.find("Transfer-Encoding: chunked"), std::string::npos);
	// Проверяем что трейлер переслан
	ASSERT_NE(wire.find("X-Check: sum"), std::string::npos);
	// Проверяем наличие завершающего chunked блока
	ASSERT_NE(wire.find("0\r\n"), std::string::npos);
}

/**
 * @brief Метод проверки успешной авторизации Basic
 *
 */
TEST_F(HttpProxyServerFixture, AuthorizeBasicOkTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Устанавливаем схему авторизации Basic
	server->scheme(auth_t::type_t::BASIC);
	// Устанавливаем проверку пары логин/пароль
	server->callbackCheckUser([](const std::string & user, const std::string & pass) noexcept -> bool {
		// Проверяем совпадение тестовой пары логин/пароль
		return ((user == "alice") && (pass == "secret"));
	});
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос с учётными данными Basic (alice:secret)
	const std::string wire = "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\nProxy-Authorization: Basic YWxpY2U6c2VjcmV0\r\n\r\n";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Проверяем что учётные данные приняты
	ASSERT_TRUE(server->authorize(ctx));
}

/**
 * @brief Метод проверки отвержения неверной пары Basic
 *
 */
TEST_F(HttpProxyServerFixture, AuthorizeBasicBadTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Устанавливаем схему авторизации Basic
	server->scheme(auth_t::type_t::BASIC);
	// Устанавливаем проверку пары логин/пароль
	server->callbackCheckUser([](const std::string & user, const std::string & pass) noexcept -> bool {
		// Проверяем совпадение тестовой пары логин/пароль
		return ((user == "alice") && (pass == "secret"));
	});
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос с неверной парой Basic (alice:wrong)
	const std::string wire = "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\nProxy-Authorization: Basic YWxpY2U6d3Jvbmc=\r\n\r\n";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Проверяем что учётные данные отвергнуты
	ASSERT_FALSE(server->authorize(ctx));
}

/**
 * @brief Метод проверки успешной авторизации Bearer
 *
 */
TEST_F(HttpProxyServerFixture, AuthorizeBearerOkTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Устанавливаем схему авторизации Bearer
	server->scheme(auth_t::type_t::BEARER);
	// Устанавливаем проверку токена доступа
	server->callbackCheckToken([](const std::string & token) noexcept -> bool {
		// Проверяем совпадение тестового токена доступа
		return (token == "good-token");
	});
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос с токеном Bearer
	const std::string wire = "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\nProxy-Authorization: Bearer good-token\r\n\r\n";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Проверяем что токен доступа принят
	ASSERT_TRUE(server->authorize(ctx));
}

/**
 * @brief Метод проверки отвержения неверного токена Bearer
 *
 */
TEST_F(HttpProxyServerFixture, AuthorizeBearerBadTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Устанавливаем схему авторизации Bearer
	server->scheme(auth_t::type_t::BEARER);
	// Устанавливаем проверку токена доступа
	server->callbackCheckToken([](const std::string & token) noexcept -> bool {
		// Проверяем совпадение тестового токена доступа
		return (token == "good-token");
	});
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос с неверным токеном Bearer
	const std::string wire = "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\nProxy-Authorization: Bearer bad-token\r\n\r\n";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Проверяем что токен доступа отвергнут
	ASSERT_FALSE(server->authorize(ctx));
}

/**
 * @brief Метод проверки отвержения учётных данных чужой схемы
 *
 */
TEST_F(HttpProxyServerFixture, AuthorizeSchemeMismatchTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Устанавливаем схему авторизации Basic
	server->scheme(auth_t::type_t::BASIC);
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос с учётными данными схемы Bearer
	const std::string wire = "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\nProxy-Authorization: Bearer good-token\r\n\r\n";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Проверяем что учётные данные чужой схемы отвергнуты
	ASSERT_FALSE(server->authorize(ctx));
}

/**
 * @brief Метод проверки отвержения запроса в origin-form
 *
 */
TEST_F(HttpProxyServerFixture, RejectOriginFormTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос GET в origin-form
	const std::string wire = "GET /path HTTP/1.1\r\nHost: example.com\r\n\r\n";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Проверяем что код ошибки формы цели установлен
	ASSERT_EQ(ctx.code, 400);
	// Проверяем что контекст перешёл в состояние ошибки обмена
	ASSERT_EQ(ctx.state, state_t::BROKEN);
}

/**
 * @brief Метод проверки отвержения пересылки цели со схемой https
 *
 */
TEST_F(HttpProxyServerFixture, RejectHttpsForwardTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос GET со схемой https
	const std::string wire = "GET https://example.com/ HTTP/1.1\r\nHost: example.com\r\n\r\n";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Проверяем что код ошибки формы цели установлен
	ASSERT_EQ(ctx.code, 400);
	// Проверяем что контекст перешёл в состояние ошибки обмена
	ASSERT_EQ(ctx.state, state_t::BROKEN);
}

/**
 * @brief Метод проверки отвержения запроса CONNECT без порта
 *
 */
TEST_F(HttpProxyServerFixture, RejectConnectNoPortTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос CONNECT без порта адресата
	const std::string wire = "CONNECT example.com HTTP/1.1\r\nHost: example.com\r\n\r\n";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Проверяем что код ошибки формы цели установлен
	ASSERT_EQ(ctx.code, 400);
	// Проверяем что контекст перешёл в состояние ошибки обмена
	ASSERT_EQ(ctx.state, state_t::BROKEN);
}

/**
 * @brief Метод проверки отвержения smuggling (Content-Length и Transfer-Encoding)
 *
 */
TEST_F(HttpProxyServerFixture, RejectSmugglingTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем запрос с противоречащими заголовками кадрирования тела
	const std::string wire = "POST http://example.com/ HTTP/1.1\r\nHost: example.com\r\nContent-Length: 5\r\nTransfer-Encoding: chunked\r\n\r\nhello";
	// Разбираем запрос клиента
	this->feed(* server, ctx, wire);
	// Проверяем что код ошибки разбора установлен
	ASSERT_EQ(ctx.code, 400);
	// Проверяем что контекст перешёл в состояние ошибки обмена
	ASSERT_EQ(ctx.state, state_t::BROKEN);
}

/**
 * @brief Метод проверки конвейера запросов FORWARD
 *
 */
TEST_F(HttpProxyServerFixture, PipelineTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Формируем конвейер из двух запросов GET
	const std::string wire = "GET http://example.com/first HTTP/1.1\r\nHost: example.com\r\n\r\nGET http://example.com/second HTTP/1.1\r\nHost: example.com\r\n\r\n";
	// Разбираем конвейер запросов клиента
	const size_t consumed = this->feed(* server, ctx, wire);
	// Проверяем что конвейер потреблён полностью
	ASSERT_EQ(consumed, wire.size());
	// Проверяем что выдан первый запрос конвейера
	ASSERT_EQ(ctx.uri, "http://example.com/first");
	// Собираем ответ на первый запрос конвейера
	ASSERT_TRUE(server->response(ctx, 200, {}, "one", {}));
	// Проверяем что после ответа выдан второй запрос конвейера
	ASSERT_EQ(ctx.uri, "http://example.com/second");
	// Проверяем что контекст снова ожидает решения
	ASSERT_EQ(ctx.state, state_t::REQUEST);
}

/**
 * @brief Метод проверки повторного запроса с учётными данными после вызова 407
 *
 */
TEST_F(HttpProxyServerFixture, ReconnectAfterChallengeTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Устанавливаем область авторизации
	server->realm("test");
	// Устанавливаем схему авторизации Basic
	server->scheme(auth_t::type_t::BASIC);
	// Устанавливаем проверку пары логин/пароль
	server->callbackCheckUser([](const std::string & user, const std::string & pass) noexcept -> bool {
		// Проверяем совпадение тестовой пары логин/пароль
		return ((user == "alice") && (pass == "secret"));
	});
	// Создаём контекст обмена
	ctx_t ctx;
	// Разбираем первый запрос клиента без учётных данных
	this->feed(* server, ctx, "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\n\r\n");
	// Выдаём вызов авторизации 407
	ASSERT_TRUE(server->challenge(ctx));
	// Извлекаем ответ 407 клиенту
	this->answer(* server, ctx);
	// Разбираем повторный запрос клиента с учётными данными
	this->feed(* server, ctx, "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\nProxy-Authorization: Basic YWxpY2U6c2VjcmV0\r\n\r\n");
	// Проверяем что контекст перешёл в состояние ожидания решения
	ASSERT_EQ(ctx.state, state_t::REQUEST);
	// Проверяем что учётные данные повторного запроса приняты
	ASSERT_TRUE(server->authorize(ctx));
}

/**
 * @brief Метод проверки полной очистки для нового соединения
 *
 */
TEST_F(HttpProxyServerFixture, ClearResetsTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Устанавливаем область авторизации
	server->realm("test");
	// Создаём контекст обмена
	ctx_t ctx;
	// Разбираем запрос клиента
	this->feed(* server, ctx, "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\n\r\n");
	// Выдаём вызов авторизации 407
	server->challenge(ctx);
	// Извлекаем ответ 407 клиенту
	this->answer(* server, ctx);
	// Очищаем состояние сервера для нового соединения
	server->clear(ctx);
	// Проверяем что счётчик вызовов сброшен
	ASSERT_EQ(ctx.retries, 0);
	// Проверяем что состояние обмена сброшено
	ASSERT_EQ(ctx.state, state_t::NONE);
	// Проверяем что код состояния сброшен
	ASSERT_EQ(ctx.code, 0);
}
/**
 * @brief Метод проверки сборки ответов без тела с кодами 204 и 304
 *
 */
TEST_F(HttpProxyServerFixture, ResponseNoContentCodes){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Таблица кодов без тела и их стандартных пояснений
	const std::vector <std::pair <uint16_t, std::string>> codes = {
		{204, "No Content"}, {304, "Not Modified"}
	};
	/**
	 * Проверяем сборку ответа для каждого кода без тела
	 */
	for(const auto & item : codes){
		// Создаём контекст обмена
		ctx_t ctx;
		// Разбираем запрос GET клиента
		this->feed(* server, ctx, "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\n\r\n");
		// Собираем пересылаемый ответ без тела
		ASSERT_TRUE(server->response(ctx, item.first, {}, "", {}));
		// Извлекаем собранный ответ клиенту
		const std::string wire = this->answer(* server, ctx);
		// Проверяем наличие пояснения к коду в ответе
		ASSERT_NE(wire.find(item.second), std::string::npos) << wire;
		// Проверяем отсутствие тела после заголовков
		ASSERT_EQ(wire.compare(wire.size() - 4, 4, "\r\n\r\n"), 0) << wire;
		// Проверяем что код состояния ответа сохранён
		ASSERT_EQ(ctx.code, item.first);
		// Подготавливаем сервер к следующему обмену
		server->reset(ctx);
	}
}

/**
 * @brief Метод проверки сборки пустого тела успешного ответа
 *
 */
TEST_F(HttpProxyServerFixture, ResponseEmptyBodyTest){
	// Создаём объект сервера HTTP-прокси
	std::unique_ptr <srv_t> server = this->make();
	// Создаём контекст обмена
	ctx_t ctx;
	// Разбираем запрос GET клиента
	this->feed(* server, ctx, "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\n\r\n");
	// Собираем успешный ответ с пустым телом
	ASSERT_TRUE(server->response(ctx, 200, {}, "", {}));
	// Извлекаем собранный ответ клиенту
	const std::string wire = this->answer(* server, ctx);
	// Проверяем стартовую строку успешного ответа
	ASSERT_EQ(wire.compare(0, 15, "HTTP/1.1 200 OK"), 0);
	// Пустое тело длины не объявляет: заголовок длины отсутствует
	ASSERT_EQ(wire.find("Content-Length:"), std::string::npos) << wire;
	// Проверяем отсутствие тела после заголовков
	ASSERT_EQ(wire.compare(wire.size() - 4, 4, "\r\n\r\n"), 0);
}

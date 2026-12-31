/**
 * @file static.cpp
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
 * @brief Статические тесты протокола WebSocket — проверка размера кадра, разбора и сборки кадров
 *        по векторам RFC 6455, маскирования по роли, фрагментации, управляющих кадров, кодов закрытия,
 *        выработки ключей рукопожатия и кадрирования STREAM/MESSAGE
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <string>
#include <vector>
#include <memory>
#include <cstdint>

/**
 * Подключаем заголовочный файлы проекта
 */
#include "websocket.hpp"

/**
 * Подписываемся на пространство имён протоколов
 */
using namespace awh::proto;

/**
 * Псевдонимы вложенных типов протокола WebSocket
 */
// Псевдоним роли стороны
using role_t = websocket_t::role_t;
// Псевдоним состояния разбора
using state_t = websocket_t::state_t;
// Псевдоним кода закрытия
using close_t = websocket_t::close_t;
// Псевдоним кода операции кадра
using opcode_t = websocket_t::opcode_t;
// Псевдоним способа кадрирования
using framing_t = websocket_t::framing_t;

/**
 * @brief Метод проверки определения размера кадра
 *
 */
TEST_F(WebsocketFixture, FrameSizeTest){
	// Немаскированный текстовый кадр «Hello» из RFC 6455 §5.7
	const std::vector <uint8_t> unmasked = {0x81, 0x05, 0x48, 0x65, 0x6c, 0x6c, 0x6f};
	// Проверяем полный размер немаскированного кадра
	ASSERT_EQ(websocket_t::frameSize(unmasked.data(), unmasked.size()), 7u);
	// Проверяем признак неполного кадра при нехватке октетов
	ASSERT_EQ(websocket_t::frameSize(unmasked.data(), 3), 0u);
	// Маскированный текстовый кадр «Hello» из RFC 6455 §5.7
	const std::vector <uint8_t> masked = {0x81, 0x85, 0x37, 0xfa, 0x21, 0x3d, 0x7f, 0x9f, 0x4d, 0x51, 0x58};
	// Проверяем полный размер маскированного кадра с ключом
	ASSERT_EQ(websocket_t::frameSize(masked.data(), masked.size()), 11u);
	// Кадр с зарезервированным кодом операции
	const std::vector <uint8_t> reserved = {0x83, 0x00};
	// Проверяем признак некорректного кадра при зарезервированном коде
	ASSERT_EQ(websocket_t::frameSize(reserved.data(), reserved.size()), SIZE_MAX);
	// Кадр с установленным битом RSV1 без переговоров расширения
	const std::vector <uint8_t> rsv = {0xC1, 0x00};
	// Проверяем признак некорректного кадра при установленном RSV
	ASSERT_EQ(websocket_t::frameSize(rsv.data(), rsv.size()), SIZE_MAX);
}

/**
 * @brief Метод проверки разбора маскированного кадра сервером
 *
 */
TEST_F(WebsocketFixture, ServerParsesMaskedHelloTest){
	// Создаём объект сервера WebSocket
	std::unique_ptr <websocket::server_t> server = this->makeServer();
	// Маскированный текстовый кадр «Hello» из RFC 6455 §5.7
	const std::vector <uint8_t> masked = {0x81, 0x85, 0x37, 0xfa, 0x21, 0x3d, 0x7f, 0x9f, 0x4d, 0x51, 0x58};
	// Создаём контекст разбора сервера
	websocket_t::ctx_t ctx;
	// Разбираем маскированный кадр клиента на сервере
	ASSERT_TRUE(server->parse(masked.data(), masked.size(), ctx));
	// Проверяем завершённое состояние разбора
	ASSERT_EQ(ctx.state, state_t::COMPLETE);
	// Проверяем код операции текстового кадра
	ASSERT_EQ(ctx.frame.opcode, opcode_t::TEXT);
	// Собираем текст сообщения из накопителя
	const std::string message(ctx.message.begin(), ctx.message.end());
	// Проверяем снятое маскирование и текст сообщения
	ASSERT_EQ(message, "Hello");
}

/**
 * @brief Метод проверки разбора немаскированного кадра клиентом
 *
 */
TEST_F(WebsocketFixture, ClientParsesUnmaskedHelloTest){
	// Создаём объект клиента WebSocket
	std::unique_ptr <websocket::client_t> client = this->makeClient();
	// Немаскированный текстовый кадр «Hello» из RFC 6455 §5.7
	const std::vector <uint8_t> unmasked = {0x81, 0x05, 0x48, 0x65, 0x6c, 0x6c, 0x6f};
	// Создаём контекст разбора клиента
	websocket_t::ctx_t ctx;
	// Разбираем немаскированный кадр сервера на клиенте
	ASSERT_TRUE(client->parse(unmasked.data(), unmasked.size(), ctx));
	// Проверяем завершённое состояние разбора
	ASSERT_EQ(ctx.state, state_t::COMPLETE);
	// Собираем текст сообщения из накопителя
	const std::string message(ctx.message.begin(), ctx.message.end());
	// Проверяем текст сообщения
	ASSERT_EQ(message, "Hello");
}

/**
 * @brief Метод проверки сквозного обмена кадром между клиентом и сервером
 *
 */
TEST_F(WebsocketFixture, RoundTripTest){
	// Создаём объект клиента WebSocket
	std::unique_ptr <websocket::client_t> client = this->makeClient();
	// Создаём объект сервера WebSocket
	std::unique_ptr <websocket::server_t> server = this->makeServer();
	// Создаём контекст сборки клиента
	websocket_t::ctx_t out;
	// Устанавливаем текстовый код операции
	out.frame.opcode = opcode_t::TEXT;
	// Устанавливаем завершающий кадр
	out.frame.fin = true;
	// Задаём полезную нагрузку сообщения
	out.frame.payload = {'H', 'e', 'l', 'l', 'o'};
	// Буфер собранного кадра
	uint8_t * data = nullptr;
	// Размер собранного кадра
	size_t size = 0;
	// Собираем маскированный кадр клиента
	ASSERT_TRUE(client->buffer(&data, size, out));
	// Проверяем признак маскирования в собранном кадре
	ASSERT_EQ(data[1] & 0x80, 0x80);
	// Создаём контекст разбора сервера
	websocket_t::ctx_t in;
	// Разбираем собранный кадр на сервере
	ASSERT_TRUE(server->parse(data, size, in));
	// Собираем текст сообщения из накопителя сервера
	const std::string message(in.message.begin(), in.message.end());
	// Проверяем доставленный текст сообщения
	ASSERT_EQ(message, "Hello");
}

/**
 * @brief Метод проверки сборки немаскированного кадра сервером
 *
 */
TEST_F(WebsocketFixture, ServerEncodesUnmaskedTest){
	// Создаём объект сервера WebSocket
	std::unique_ptr <websocket::server_t> server = this->makeServer();
	// Создаём контекст сборки сервера
	websocket_t::ctx_t out;
	// Устанавливаем текстовый код операции
	out.frame.opcode = opcode_t::TEXT;
	// Устанавливаем завершающий кадр
	out.frame.fin = true;
	// Задаём полезную нагрузку сообщения
	out.frame.payload = {'H', 'i'};
	// Буфер собранного кадра
	uint8_t * data = nullptr;
	// Размер собранного кадра
	size_t size = 0;
	// Собираем кадр сервера
	ASSERT_TRUE(server->buffer(&data, size, out));
	// Проверяем отсутствие маскирования в кадре сервера
	ASSERT_EQ(data[1] & 0x80, 0x00);
	// Проверяем размер немаскированного кадра
	ASSERT_EQ(size, 4u);
}

/**
 * @brief Метод проверки сборки фрагментированного сообщения
 *
 */
TEST_F(WebsocketFixture, FragmentationTest){
	// Создаём объект клиента WebSocket
	std::unique_ptr <websocket::client_t> client = this->makeClient();
	// Создаём контекст разбора клиента
	websocket_t::ctx_t in;
	// Первый фрагмент «Hel» без признака завершения
	const std::vector <uint8_t> first = {0x01, 0x03, 0x48, 0x65, 0x6c};
	// Разбираем первый фрагмент на клиенте
	ASSERT_TRUE(client->parse(first.data(), first.size(), in));
	// Проверяем что сообщение ещё не завершено
	ASSERT_FALSE(in.frame.fin);
	// Второй фрагмент «lo» с признаком завершения
	const std::vector <uint8_t> second = {0x80, 0x02, 0x6c, 0x6f};
	// Разбираем второй фрагмент на клиенте
	ASSERT_TRUE(client->parse(second.data(), second.size(), in));
	// Проверяем завершающий кадр
	ASSERT_TRUE(in.frame.fin);
	// Собираем текст сообщения из накопителя
	const std::string message(in.message.begin(), in.message.end());
	// Проверяем собранное из фрагментов сообщение
	ASSERT_EQ(message, "Hello");
}

/**
 * @brief Метод проверки выработки ключа ответа по вектору RFC 6455
 *
 */
TEST_F(WebsocketFixture, HandshakeAcceptTest){
	// Создаём объект сервера WebSocket
	std::unique_ptr <websocket::server_t> server = this->makeServer();
	// Создаём объект криптографии для выработки ключа
	awh::crypto_t crypto;
	// Устанавливаем объект криптографии серверу
	server->crypto(&crypto);
	// Ключ клиента из примера RFC 6455 §4.2.2
	const std::string key = "dGhlIHNhbXBsZSBub25jZQ==";
	// Вырабатываем ключ ответа сервера
	const std::string accept = server->accept(key);
	// Проверяем ключ ответа из примера RFC 6455
	ASSERT_EQ(accept, "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");
}

/**
 * @brief Метод проверки полного цикла рукопожатия между клиентом и сервером
 *
 */
TEST_F(WebsocketFixture, HandshakeRoundTripTest){
	// Создаём объект клиента WebSocket
	std::unique_ptr <websocket::client_t> client = this->makeClient();
	// Создаём объект сервера WebSocket
	std::unique_ptr <websocket::server_t> server = this->makeServer();
	// Создаём объект криптографии для выработки ключей
	awh::crypto_t crypto;
	// Устанавливаем объект криптографии клиенту
	client->crypto(&crypto);
	// Устанавливаем объект криптографии серверу
	server->crypto(&crypto);
	// Формируем параметры запроса рукопожатия клиента
	websocket_t::handshake_t request = client->request({"chat"}, {});
	// Проверяем что ключ запроса выработан
	ASSERT_FALSE(request.key.empty());
	// Проверяем версию протокола в запросе
	ASSERT_EQ(request.version, websocket_t::WS_VERSION);
	// Проверяем запрос клиента на сервере
	ASSERT_TRUE(server->validate(request));
	// Устанавливаем поддерживаемый подпротокол сервера
	server->subprotocols({"chat"});
	// Формируем параметры ответа сервера
	websocket_t::handshake_t answer = server->response(request);
	// Проверяем что ключ ответа выработан
	ASSERT_FALSE(answer.accept.empty());
	// Проверяем выбранный подпротокол
	ASSERT_EQ(answer.protocol, "chat");
	// Проверяем ответ сервера на клиенте
	ASSERT_TRUE(client->validate(answer));
}

/**
 * @brief Метод проверки досборки частичного кадра в потоковом режиме
 *
 */
TEST_F(WebsocketFixture, StreamReassemblyTest){
	// Создаём объект клиента WebSocket
	std::unique_ptr <websocket::client_t> client = this->makeClient();
	// Создаём контекст разбора клиента
	websocket_t::ctx_t ctx;
	// Устанавливаем потоковое кадрирование
	ctx.framing = framing_t::STREAM;
	// Немаскированный кадр «Hello», разбитый на две части
	const std::vector <uint8_t> whole = {0x81, 0x05, 0x48, 0x65, 0x6c, 0x6c, 0x6f};
	// Передаём первые три октета кадра
	ASSERT_TRUE(client->parse(whole.data(), 3, ctx));
	// Проверяем состояние ожидания остальных данных
	ASSERT_EQ(ctx.state, state_t::INCOMPLETE);
	// Передаём оставшиеся октеты кадра
	ASSERT_TRUE(client->parse(whole.data() + 3, whole.size() - 3, ctx));
	// Проверяем завершённое состояние разбора
	ASSERT_EQ(ctx.state, state_t::COMPLETE);
	// Собираем текст сообщения из накопителя
	const std::string message(ctx.message.begin(), ctx.message.end());
	// Проверяем досбранное сообщение
	ASSERT_EQ(message, "Hello");
}

/**
 * @brief Метод проверки кадрирования по границе сообщения
 *
 */
TEST_F(WebsocketFixture, MessageFramingTest){
	// Создаём объект клиента WebSocket
	std::unique_ptr <websocket::client_t> client = this->makeClient();
	// Создаём контекст разбора клиента
	websocket_t::ctx_t ctx;
	// Устанавливаем кадрирование по границе сообщения
	ctx.framing = framing_t::MESSAGE;
	// Немаскированный кадр «Hi» целиком в одном сообщении
	const std::vector <uint8_t> whole = {0x81, 0x02, 0x48, 0x69};
	// Разбираем сообщение, равное кадру
	ASSERT_TRUE(client->parse(whole.data(), whole.size(), ctx));
	// Проверяем завершённое состояние разбора
	ASSERT_EQ(ctx.state, state_t::COMPLETE);
	// Собираем текст сообщения
	const std::string message(ctx.message.begin(), ctx.message.end());
	// Проверяем текст сообщения
	ASSERT_EQ(message, "Hi");
	// Создаём контекст для сообщения с лишними октетами
	websocket_t::ctx_t bad;
	// Устанавливаем кадрирование по границе сообщения
	bad.framing = framing_t::MESSAGE;
	// Сообщение с лишним октетом за пределами кадра
	const std::vector <uint8_t> extra = {0x81, 0x02, 0x48, 0x69, 0x00};
	// Разбираем сообщение, превышающее кадр
	ASSERT_FALSE(client->parse(extra.data(), extra.size(), bad));
	// Проверяем состояние бракованных данных
	ASSERT_EQ(bad.state, state_t::BAD);
}

/**
 * @brief Метод проверки разбора кода закрытия
 *
 */
TEST_F(WebsocketFixture, CloseCodeTest){
	// Создаём объект клиента WebSocket
	std::unique_ptr <websocket::client_t> client = this->makeClient();
	// Создаём контекст разбора клиента
	websocket_t::ctx_t ctx;
	// Немаскированный кадр закрытия с кодом 1000
	const std::vector <uint8_t> close = {0x88, 0x02, 0x03, 0xe8};
	// Разбираем кадр закрытия на клиенте
	ASSERT_TRUE(client->parse(close.data(), close.size(), ctx));
	// Проверяем признак полученного закрытия
	ASSERT_TRUE(ctx.closed);
	// Проверяем код обычного завершения
	ASSERT_EQ(ctx.closeCode, close_t::NORMAL);
}

/**
 * @brief Метод проверки отказа на нарушение маскирования
 *
 */
TEST_F(WebsocketFixture, MaskViolationTest){
	// Создаём объект сервера WebSocket
	std::unique_ptr <websocket::server_t> server = this->makeServer();
	// Создаём контекст разбора сервера
	websocket_t::ctx_t sctx;
	// Немаскированный кадр, недопустимый от клиента
	const std::vector <uint8_t> unmasked = {0x81, 0x02, 0x48, 0x69};
	// Разбираем немаскированный кадр на сервере
	ASSERT_FALSE(server->parse(unmasked.data(), unmasked.size(), sctx));
	// Проверяем состояние бракованных данных
	ASSERT_EQ(sctx.state, state_t::BAD);
	// Создаём объект клиента WebSocket
	std::unique_ptr <websocket::client_t> client = this->makeClient();
	// Создаём контекст разбора клиента
	websocket_t::ctx_t cctx;
	// Маскированный кадр, недопустимый от сервера
	const std::vector <uint8_t> masked = {0x81, 0x82, 0x00, 0x00, 0x00, 0x00, 0x48, 0x69};
	// Разбираем маскированный кадр на клиенте
	ASSERT_FALSE(client->parse(masked.data(), masked.size(), cctx));
	// Проверяем состояние бракованных данных
	ASSERT_EQ(cctx.state, state_t::BAD);
}

/**
 * @brief Метод проверки отказа на фрагментированный управляющий кадр
 *
 */
TEST_F(WebsocketFixture, ControlFragmentTest){
	// Создаём объект сервера WebSocket
	std::unique_ptr <websocket::server_t> server = this->makeServer();
	// Создаём контекст разбора сервера
	websocket_t::ctx_t ctx;
	// Маскированный кадр PING без признака завершения
	const std::vector <uint8_t> ping = {0x09, 0x80, 0x00, 0x00, 0x00, 0x00};
	// Разбираем фрагментированный управляющий кадр
	ASSERT_FALSE(server->parse(ping.data(), ping.size(), ctx));
	// Проверяем состояние бракованных данных
	ASSERT_EQ(ctx.state, state_t::BAD);
}

/**
 * @brief Метод проверки выбора неподдерживаемого подпротокола
 *
 */
TEST_F(WebsocketFixture, SubprotocolMismatchTest){
	// Создаём объект сервера WebSocket
	std::unique_ptr <websocket::server_t> server = this->makeServer();
	// Создаём объект криптографии для выработки ключа
	awh::crypto_t crypto;
	// Устанавливаем объект криптографии серверу
	server->crypto(&crypto);
	// Устанавливаем поддерживаемый подпротокол сервера
	server->subprotocols({"chat"});
	// Формируем параметры запроса с неподдерживаемым подпротоколом
	websocket_t::handshake_t request;
	// Задаём ключ запроса
	request.key = "dGhlIHNhbXBsZSBub25jZQ==";
	// Задаём версию протокола
	request.version = websocket_t::WS_VERSION;
	// Предлагаем неподдерживаемый подпротокол
	request.subprotocols = {"superchat"};
	// Формируем параметры ответа сервера
	websocket_t::handshake_t answer = server->response(request);
	// Проверяем что подпротокол не выбран
	ASSERT_TRUE(answer.protocol.empty());
}

/**
 * @brief Метод проверки выбора подпротокола по порядку сервера
 *
 */
TEST_F(WebsocketFixture, SubprotocolServerFirstOrderTest){
	// Создаём объект сервера WebSocket
	std::unique_ptr <websocket::server_t> server = this->makeServer();
	// Создаём объект криптографии для выработки ключа
	awh::crypto_t crypto;
	// Устанавливаем объект криптографии серверу
	server->crypto(&crypto);
	// Устанавливаем порядок выбора подпротокола по серверному перечню
	server->subprotocolClientFirst(false);
	// Устанавливаем поддерживаемые сервером подпротоколы
	server->subprotocols({"chat", "superchat"});
	// Формируем параметры запроса с ключом и версией протокола
	websocket_t::handshake_t request;
	// Задаём ключ запроса
	request.key = "dGhlIHNhbXBsZSBub25jZQ==";
	// Задаём версию протокола
	request.version = websocket_t::WS_VERSION;
	// Предлагаем подпротоколы в клиентском порядке, обратном серверному
	request.subprotocols = {"superchat", "chat"};
	// Формируем параметры ответа сервера
	websocket_t::handshake_t answer = server->response(request);
	// Проверяем что сервер выбрал подпротокол по своему порядку
	ASSERT_EQ(answer.protocol, "chat");
	// Устанавливаем порядок выбора подпротокола по предложению клиента
	server->subprotocolClientFirst(true);
	// Формируем параметры ответа сервера заново
	answer = server->response(request);
	// Проверяем что клиентский порядок выбрал первый предложенный клиентом
	ASSERT_EQ(answer.protocol, "superchat");
}

/**
 * @brief Метод проверки кадра закрытия без кода тела
 *
 * @details Кадр закрытия с пустой нагрузкой обязан разбираться как
 *          обычное завершение без кода
 *
 */
TEST_F(WebsocketFixture, CloseWithoutCodeTest){
	// Создаём объект клиента WebSocket
	std::unique_ptr <websocket::client_t> client = this->makeClient();
	// Создаём контекст разбора клиента
	websocket_t::ctx_t ctx;
	// Немаскированный кадр закрытия без тела
	const std::vector <uint8_t> close = {0x88, 0x00};
	// Разбираем кадр закрытия без кода на клиенте
	ASSERT_TRUE(client->parse(close.data(), close.size(), ctx));
	// Проверяем признак полученного закрытия
	ASSERT_TRUE(ctx.closed);
	// Проверяем код отсутствия статуса без кода тела
	ASSERT_EQ(ctx.closeCode, close_t::NO_STATUS);
}

/**
 * @brief Метод проверки разбора пустого ввода кодеком WebSocket
 *
 * @details Пустой ввод обязан разбираться без сообщения и без ошибки,
 *          а однобайтный обрезанный заголовок обязан ждать продолжения
 *
 */
TEST_F(WebsocketFixture, EmptyInputParseTest){
	// Создаём объект клиента WebSocket
	std::unique_ptr <websocket::client_t> client = this->makeClient();
	// Создаём контекст разбора клиента
	websocket_t::ctx_t ctx;
	// Пустой ввод обязан разбираться без сообщения
	ASSERT_TRUE(client->parse("", 0, ctx));
	// Состояние после пустого ввода обязано остаться незавершённым разбором
	ASSERT_NE(ctx.state, state_t::BAD);
	// Однобайтный заголовок обязан приниматься как ожидание продолжения
	const std::vector <uint8_t> shortFrame = {0x81};
	// Разбор обрезанного заголовка обязан пройти без сообщения
	ASSERT_TRUE(client->parse(shortFrame.data(), shortFrame.size(), ctx));
	// Состояние после обрезанного заголовка обязано остаться незавершённым
	ASSERT_NE(ctx.state, state_t::BAD);
}

/**
 * @brief Проверка текстовых описаний кодов закрытия WebSocket
 *
 * @details Каждый именованный код закрытия обязан давать своё описание,
 *          а неизвестный код обязан давать описание неизвестного статуса
 *
 */
TEST_F(WebsocketFixture, CloseMessagesTest){
	// Обычное завершение обязано описываться нормальным закрытием
	ASSERT_EQ(websocket_t::closeMessage(websocket_t::close_t::NORMAL), "Normal closure");
	// Уход узла обязан описываться уходом соединения
	ASSERT_EQ(websocket_t::closeMessage(websocket_t::close_t::GOING_AWAY), "Going away");
	// Ошибка протокола обязана описываться ошибкой протокола
	ASSERT_EQ(websocket_t::closeMessage(websocket_t::close_t::PROTOCOL_ERROR), "Protocol error");
	// Неподдерживаемые данные обязаны описываться неподдерживаемостью данных
	ASSERT_EQ(websocket_t::closeMessage(websocket_t::close_t::UNSUPPORTED_DATA), "Unsupported data");
	// Отсутствие кода обязано описываться отсутствием кода
	ASSERT_EQ(websocket_t::closeMessage(websocket_t::close_t::NO_STATUS), "No status received");
	// Аварийное закрытие обязано описываться аварийным закрытием
	ASSERT_EQ(websocket_t::closeMessage(websocket_t::close_t::ABNORMAL), "Abnormal closure");
	// Некорректная нагрузка обязана описываться некорректностью нагрузки
	ASSERT_EQ(websocket_t::closeMessage(websocket_t::close_t::INVALID_PAYLOAD), "Invalid payload data");
	// Нарушение политики обязано описываться нарушением политики
	ASSERT_EQ(websocket_t::closeMessage(websocket_t::close_t::POLICY_VIOLATION), "Policy violation");
	// Слишком большое сообщение обязано описываться превышением размера
	ASSERT_EQ(websocket_t::closeMessage(websocket_t::close_t::MESSAGE_TOO_BIG), "Message too big");
	// Требуемое расширение обязано описываться требованием расширения
	ASSERT_EQ(websocket_t::closeMessage(websocket_t::close_t::EXTENSION_REQUIRED), "Extension required");
	// Внутренняя ошибка обязана описываться внутренней ошибкой
	ASSERT_EQ(websocket_t::closeMessage(websocket_t::close_t::INTERNAL_ERROR), "Internal error");
	// Неизвестный код обязан описываться неизвестным статусом
	ASSERT_EQ(websocket_t::closeMessage(static_cast <websocket_t::close_t> (4999)), "Unknown status");
}

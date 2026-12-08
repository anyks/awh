/**
 * @file sender.cpp
 * @date 2026-07-20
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
 * @brief Тесты сборки исходящих сообщений HTTP/1.x — проверка формирования стартовой строки,
 *        заголовков и тела с кадрированием chunked и Content-Length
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
#include <cstring>
#include <algorithm>

/**
 * Подключаем заголовочный файлы проекта
 */
#include "http1.hpp"

/**
 * Подписываемся на пространство имён HTTP-протокола
 */
using namespace awh::proto::http;

/**
 * @brief Внутренние вспомогательные функции
 *
 */
namespace {
	/**
	 * @brief Функция перекачки исходящих байтов отправителя в принимающий парсер (pull-модель)
	 *
	 * @param sender   объект парсера-отправителя
	 * @param receiver объект парсера-приёмника
	 *
	 */
	void drain(parser_http_t & sender, parser_http_t & receiver) noexcept {
		/**
		 * Выкачиваем исходящие байты, пока они есть: consumePending может
		 * дозагрузить буфер из pull-источника данных отправителя
		 */
		while(!sender.pending().empty()){
			// Получаем ещё не отправленные исходящие байты
			const std::string_view out = sender.pending();
			// Передаём исходящие байты принимающему парсеру
			receiver.parse(out.data(), out.size());
			// Освобождаем отданные байты из исходящего буфера
			sender.consumePending(out.size());
		}
	}
}

/**
 * @brief Метод проверки отправки запроса без тела (endStream на заголовках)
 *
 */
TEST_F(ParserFixture, SendRequestHeadersOnlyTest){
	// Создаём объект парсера-отправителя запроса
	auto sender = this->make(direct_t::REQUEST);
	// Создаём объект парсера-приёмника запроса
	auto receiver = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Формируем контейнер заголовков запроса с провайдером
	headers_t request(std::make_unique <request_t> (version_t::HTTP1_1, method_t::GET, std::string("/index.html")));
	// Дописываем заголовок Host
	request.emplace("Host", "anyks.com");
	// Дописываем заголовок User-Agent
	request.emplace("User-Agent", "awh");
	// Отправляем заголовки запроса с завершением сообщения (тела не будет)
	sender->sendHeaders(request, true);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что сообщение полностью разобрано
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Получаем объект провайдера заголовков запроса клиента
	const request_t * provider = static_cast <const request_t *> (receiver->message().provider.get());
	// Проверяем что метод запроса передан корректно
	ASSERT_EQ(provider->method, method_t::GET);
	// Проверяем что URI-адрес запроса передан корректно
	ASSERT_EQ(provider->uri, "/index.html");
	// Проверяем что версия протокола передана корректно
	ASSERT_EQ(provider->version, version_t::HTTP1_1);
	// Проверяем что переданы ровно два заголовка (Transfer-Encoding не дописан)
	ASSERT_EQ(events.headers.size(), 2u);
	// Проверяем название первого заголовка
	ASSERT_EQ(events.headers[0].first, "Host");
	// Проверяем значение первого заголовка
	ASSERT_EQ(events.headers[0].second, "anyks.com");
	// Проверяем что тело сообщения отсутствует
	ASSERT_TRUE(events.body.empty());
}

/**
 * @brief Метод проверки отправки тела фиксированного размера (Content-Length)
 *
 */
TEST_F(ParserFixture, SendIdentityBodyTest){
	// Создаём объект парсера-отправителя запроса
	auto sender = this->make(direct_t::REQUEST);
	// Создаём объект парсера-приёмника запроса
	auto receiver = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Формируем контейнер заголовков запроса с провайдером
	headers_t request(std::make_unique <request_t> (version_t::HTTP1_1, method_t::POST, std::string("/api")));
	// Дописываем заголовок Host
	request.emplace("Host", "anyks.com");
	// Дописываем заголовок фиксированного размера тела
	request.emplace("Content-Length", "11");
	// Отправляем заголовки запроса (тело последует)
	sender->sendHeaders(request, false);
	// Отправляем тело запроса с завершением сообщения
	ASSERT_EQ(sender->sendData("hello world", 11, true), 11u);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что сообщение полностью разобрано
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело сообщения передано корректно
	ASSERT_EQ(events.body, "hello world");
	// Проверяем что тело не кадрировалось chunked
	ASSERT_FALSE(receiver->message().flags.chunked);
	// Проверяем что размер тела передан через Content-Length
	ASSERT_EQ(receiver->message().bodySize, 11);
}

/**
 * @brief Метод проверки автоматического кадрирования chunked (без Content-Length)
 *
 */
TEST_F(ParserFixture, SendChunkedBodyTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Создаём объект парсера-приёмника ответа
	auto receiver = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
	receiver->method(method_t::GET);
	// Формируем контейнер заголовков ответа с провайдером
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Дописываем заголовок типа контента
	response.emplace("Content-Type", "text/plain");
	// Отправляем заголовки ответа (тело последует, Transfer-Encoding: chunked дописывается автоматически)
	sender->sendHeaders(response, false);
	// Отправляем первую порцию тела ответа
	ASSERT_EQ(sender->sendData("hello ", 6, false), 6u);
	// Отправляем вторую порцию тела ответа с завершением сообщения
	ASSERT_EQ(sender->sendData("world", 5, true), 5u);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что сообщение полностью разобрано
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело кадрировалось chunked
	ASSERT_TRUE(receiver->message().flags.chunked);
	// Проверяем что тело сообщения передано корректно
	ASSERT_EQ(events.body, "hello world");
	// Проверяем что переданы два чанка данных и последний (нулевой) чанк
	ASSERT_EQ(events.chunks.size(), 5u);
}

/**
 * @brief Метод проверки отправки трейлеров (контейнер без провайдера в режиме chunked)
 *
 */
TEST_F(ParserFixture, SendTrailersTest){
	// Создаём объект парсера-отправителя запроса
	auto sender = this->make(direct_t::REQUEST);
	// Создаём объект парсера-приёмника запроса
	auto receiver = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Формируем контейнер заголовков запроса с провайдером
	headers_t request(std::make_unique <request_t> (version_t::HTTP1_1, method_t::POST, std::string("/upload")));
	// Дописываем заголовок Host
	request.emplace("Host", "anyks.com");
	// Отправляем заголовки запроса (тело и трейлеры последуют)
	sender->sendHeaders(request, false);
	// Отправляем тело запроса (сообщение остаётся открытым для трейлеров)
	ASSERT_EQ(sender->sendData("hello", 5, false), 5u);
	// Формируем контейнер трейлеров (без провайдера - стартовая строка не формируется)
	headers_t trailers;
	// Дописываем трейлер контрольной суммы
	trailers.emplace("X-Checksum", "5d41402a");
	// Отправляем трейлеры с завершением сообщения
	sender->sendHeaders(trailers, true);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что сообщение полностью разобрано
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело сообщения передано корректно
	ASSERT_EQ(events.body, "hello");
	// Проверяем что передан ровно один трейлер
	ASSERT_EQ(events.trailers.size(), 1u);
	// Проверяем название трейлера
	ASSERT_EQ(events.trailers[0].first, "X-Checksum");
	// Проверяем значение трейлера
	ASSERT_EQ(events.trailers[0].second, "5d41402a");
}

/**
 * @brief Метод проверки pull-источника данных тела с кадрированием chunked
 *
 */
TEST_F(ParserFixture, SendDataSourceChunkedTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Создаём объект парсера-приёмника ответа
	auto receiver = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
	receiver->method(method_t::GET);
	// Уменьшаем пороги выходного буфера для многократной дозагрузки источника
	sender->sendWaterMarks(16 * 1024, 4 * 1024);
	// Формируем эталонное тело большого размера
	std::string expected(100000, '\0');
	/**
	 * Заполняем эталонное тело псевдослучайными данными
	 */
	for(size_t i = 0; i < expected.size(); ++i)
		// Формируем байт эталонного тела
		expected[i] = static_cast <char> ('A' + (i % 26));
	// Формируем контейнер заголовков ответа с провайдером
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Отправляем заголовки ответа (тело последует из pull-источника данных)
	sender->sendHeaders(response, false);
	// Позиция чтения эталонного тела источником данных
	size_t position = 0;
	// Назначаем pull-источник данных тела сообщения
	sender->dataSource(parser_http_t::data_source_callback_t([&expected, &position](const uint32_t sid, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
		// Проверяем что идентификатор потока соответствует константе HTTP/1.x
		EXPECT_EQ(sid, parser_http_t::STREAM_ID);
		// Вычисляем размер выдаваемой порции данных
		const size_t size = std::min(cap, expected.size() - position);
		// Копируем порцию эталонного тела в буфер парсера
		std::memcpy(buffer, expected.data() + position, size);
		// Сдвигаем позицию чтения эталонного тела
		position += size;
		// Выставляем флаг достижения конца тела
		eof = (position == expected.size());
		// Возвращаем число записанных байт
		return static_cast <int64_t> (size);
	}));
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что источник данных выдал всё эталонное тело
	ASSERT_EQ(position, expected.size());
	// Проверяем что сообщение полностью разобрано
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело кадрировалось chunked
	ASSERT_TRUE(receiver->message().flags.chunked);
	// Проверяем что тело сообщения передано без искажений
	ASSERT_EQ(events.body, expected);
}

/**
 * @brief Метод проверки pull-источника данных тела с кадрированием Content-Length
 *
 */
TEST_F(ParserFixture, SendDataSourceIdentityTest){
	// Создаём объект парсера-отправителя запроса
	auto sender = this->make(direct_t::REQUEST);
	// Создаём объект парсера-приёмника запроса
	auto receiver = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Формируем эталонное тело сообщения
	const std::string expected(50000, 'x');
	// Формируем контейнер заголовков запроса с провайдером
	headers_t request(std::make_unique <request_t> (version_t::HTTP1_1, method_t::PUT, std::string("/file")));
	// Дописываем заголовок Host
	request.emplace("Host", "anyks.com");
	// Дописываем заголовок фиксированного размера тела
	request.emplace("Content-Length", std::to_string(expected.size()));
	// Отправляем заголовки запроса (тело последует из pull-источника данных)
	sender->sendHeaders(request, false);
	// Позиция чтения эталонного тела источником данных
	size_t position = 0;
	// Назначаем pull-источник данных тела сообщения (eof не выставляется - конец определяется Content-Length)
	sender->dataSource(parser_http_t::data_source_callback_t([&expected, &position](const uint32_t, uint8_t * buffer, const size_t cap, bool &) noexcept -> int64_t {
		// Вычисляем размер выдаваемой порции данных
		const size_t size = std::min(cap, expected.size() - position);
		// Копируем порцию эталонного тела в буфер парсера
		std::memcpy(buffer, expected.data() + position, size);
		// Сдвигаем позицию чтения эталонного тела
		position += size;
		// Возвращаем число записанных байт
		return static_cast <int64_t> (size);
	}));
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что сообщение полностью разобрано
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело не кадрировалось chunked
	ASSERT_FALSE(receiver->message().flags.chunked);
	// Проверяем что тело сообщения передано без искажений
	ASSERT_EQ(events.body, expected);
}

/**
 * @brief Метод проверки push-режима записи (write callback) с pull-источником данных
 *
 */
TEST_F(ParserFixture, SendPushModeWriterTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Создаём объект парсера-приёмника ответа
	auto receiver = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
	receiver->method(method_t::GET);
	// Устанавливаем функцию обратного вызова записи исходящих байтов (push-режим)
	sender->on(parser_http_t::write_callback_t([&receiver](const void * buffer, const size_t size) noexcept {
		// Передаём исходящие байты принимающему парсеру напрямую
		receiver->parse(buffer, size);
	}));
	// Формируем эталонное тело сообщения
	const std::string expected(30000, 'z');
	// Формируем контейнер заголовков ответа с провайдером
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Отправляем заголовки ответа (тело последует из pull-источника данных)
	sender->sendHeaders(response, false);
	// Позиция чтения эталонного тела источником данных
	size_t position = 0;
	// Назначаем pull-источник данных тела сообщения (в push-режиме тело качается до конца сразу)
	sender->dataSource(parser_http_t::data_source_callback_t([&expected, &position](const uint32_t, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
		// Вычисляем размер выдаваемой порции данных
		const size_t size = std::min(cap, expected.size() - position);
		// Копируем порцию эталонного тела в буфер парсера
		std::memcpy(buffer, expected.data() + position, size);
		// Сдвигаем позицию чтения эталонного тела
		position += size;
		// Выставляем флаг достижения конца тела
		eof = (position == expected.size());
		// Возвращаем число записанных байт
		return static_cast <int64_t> (size);
	}));
	// Проверяем что в push-режиме исходящий буфер полностью опустошён
	ASSERT_TRUE(sender->pending().empty());
	// Проверяем что сообщение полностью разобрано
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело сообщения передано без искажений
	ASSERT_EQ(events.body, expected);
}

/**
 * @brief Метод проверки частичного приёма sendData и сигнала writable (bounded buffer)
 *
 */
TEST_F(ParserFixture, SendWritableSignalTest){
	// Создаём объект парсера-отправителя запроса
	auto sender = this->make(direct_t::REQUEST);
	// Создаём объект парсера-приёмника запроса
	auto receiver = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Счётчик срабатываний сигнала writable
	size_t writables = 0;
	// Устанавливаем функцию обратного вызова о готовности принимать данные тела
	sender->on(parser_http_t::writable_callback_t([&writables](const uint32_t sid) noexcept {
		// Проверяем что идентификатор потока соответствует константе HTTP/1.x
		EXPECT_EQ(sid, parser_http_t::STREAM_ID);
		// Учитываем срабатывание сигнала writable
		++writables;
	}));
	// Уменьшаем пороги выходного буфера для проверки частичного приёма
	sender->sendWaterMarks(256, 64);
	// Формируем эталонное тело сообщения (больше ёмкости выходного буфера)
	const std::string expected(2000, 'q');
	// Формируем контейнер заголовков запроса с провайдером
	headers_t request(std::make_unique <request_t> (version_t::HTTP1_1, method_t::POST, std::string("/api")));
	// Дописываем обязательный для запроса HTTP/1.1 заголовок Host
	request.emplace("Host", "example.com");
	// Дописываем заголовок фиксированного размера тела
	request.emplace("Content-Length", std::to_string(expected.size()));
	// Отправляем заголовки запроса (тело последует)
	sender->sendHeaders(request, false);
	// Позиция отправки эталонного тела
	size_t position = 0;
	/**
	 * Отправляем тело порциями: буфер ограничен, поэтому приём частичный,
	 * а продолжение отправки происходит по мере выкачивания байтов
	 */
	while(position < expected.size()){
		// Передаём остаток тела для отправки
		const size_t accepted = sender->sendData(expected.data() + position, expected.size() - position, true);
		// Сдвигаем позицию отправки на число принятых байт
		position += accepted;
		// Если буфер заполнен - выкачиваем накопленные исходящие байты
		if(accepted == 0){
			// Получаем ещё не отправленные исходящие байты
			const std::string_view out = sender->pending();
			// Проверяем что исходящие байты действительно накоплены
			ASSERT_FALSE(out.empty());
			// Передаём исходящие байты принимающему парсеру
			receiver->parse(out.data(), out.size());
			// Освобождаем отданные байты из исходящего буфера (сработает сигнал writable)
			sender->consumePending(out.size());
		}
	}
	// Выкачиваем остаток исходящих байтов
	::drain(* sender, * receiver);
	// Проверяем что сигнал writable срабатывал
	ASSERT_GT(writables, 0u);
	// Проверяем что сообщение полностью разобрано
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело сообщения передано без искажений
	ASSERT_EQ(events.body, expected);
}

/**
 * @brief Метод проверки сырого тела до закрытия соединения (HTTP/1.0 без Content-Length)
 *
 */
TEST_F(ParserFixture, SendHttp10RawBodyTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Создаём объект парсера-приёмника ответа
	auto receiver = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
	receiver->method(method_t::GET);
	// Формируем контейнер заголовков ответа HTTP/1.0 без Content-Length
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_0, static_cast <uint16_t> (200)));
	// Отправляем заголовки ответа (тело кадрируется закрытием соединения, chunked в HTTP/1.0 не существует)
	sender->sendHeaders(response, false);
	// Отправляем тело ответа с завершением сообщения
	ASSERT_EQ(sender->sendData("raw body", 8, true), 8u);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Уведомляем принимающий парсер о закрытии соединения (конец тела "до закрытия")
	receiver->eof();
	// Проверяем что сообщение полностью разобрано
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело не кадрировалось chunked
	ASSERT_FALSE(receiver->message().flags.chunked);
	// Проверяем что тело сообщения передано корректно
	ASSERT_EQ(events.body, "raw body");
}

/**
 * @brief Метод проверки отправки двух сообщений подряд в одном соединении (keep-alive)
 *
 */
TEST_F(ParserFixture, SendKeepAliveSequenceTest){
	// Создаём объект парсера-отправителя запроса
	auto sender = this->make(direct_t::REQUEST);
	// Создаём объект парсера-приёмника запроса
	auto receiver = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Формируем контейнер заголовков первого запроса с провайдером
	headers_t first(std::make_unique <request_t> (version_t::HTTP1_1, method_t::GET, std::string("/first")));
	// Дописываем заголовок Host
	first.emplace("Host", "anyks.com");
	// Отправляем заголовки первого запроса с завершением сообщения
	sender->sendHeaders(first, true);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что первое сообщение полностью разобрано
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что URI-адрес первого запроса передан корректно
	ASSERT_EQ(static_cast <const request_t *> (receiver->message().provider.get())->uri, "/first");
	// Сбрасываем принимающий парсер для разбора следующего сообщения
	receiver->reset();
	// Формируем контейнер заголовков второго запроса с провайдером
	headers_t second(std::make_unique <request_t> (version_t::HTTP1_1, method_t::POST, std::string("/second")));
	// Дописываем заголовок Host
	second.emplace("Host", "anyks.com");
	// Дописываем заголовок фиксированного размера тела
	second.emplace("Content-Length", "3");
	// Отправляем заголовки второго запроса (отправитель сбрасывается автоматически - первое сообщение завершено)
	sender->sendHeaders(second, false);
	// Отправляем тело второго запроса с завершением сообщения
	ASSERT_EQ(sender->sendData("abc", 3, true), 3u);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что второе сообщение полностью разобрано
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что URI-адрес второго запроса передан корректно
	ASSERT_EQ(static_cast <const request_t *> (receiver->message().provider.get())->uri, "/second");
	// Проверяем что тело второго запроса передано корректно
	ASSERT_EQ(events.body, "abc");
}

/**
 * @brief Метод проверки сигнала writable в push-модели (установлена функция обратного вызова записи)
 *
 */
TEST_F(ParserFixture, SendPushModeWritableSignalTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Собранный сетевым слоем поток исходящих байтов
	std::string wire;
	// Счётчик срабатываний сигнала writable
	size_t writables = 0;
	// Устанавливаем функцию обратного вызова записи исходящих байтов в сеть
	sender->on(parser_http_t::write_callback_t([&wire](const void * buffer, const size_t size) noexcept {
		// Накапливаем исходящие байты сетевого слоя
		wire.append(static_cast <const char *> (buffer), size);
	}));
	// Устанавливаем функцию обратного вызова о готовности принимать данные тела
	sender->on(parser_http_t::writable_callback_t([&writables](const uint32_t sid) noexcept {
		// Проверяем что идентификатор потока соответствует константе HTTP/1.x
		EXPECT_EQ(sid, parser_http_t::STREAM_ID);
		// Учитываем срабатывание сигнала writable
		++writables;
	}));
	// Уменьшаем пороги выходного буфера, чтобы приём тела оказался частичным
	sender->sendWaterMarks(1024, 512);
	// Формируем контейнер заголовков ответа с провайдером
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Отправляем заголовки ответа (тело последует)
	sender->sendHeaders(response, false);
	// Формируем тело заведомо большего размера, чем ёмкость выходного буфера
	const std::string body(4096, 'x');
	// Передаём тело для отправки (приём заведомо частичный)
	const size_t accepted = sender->sendData(body.data(), body.size(), true);
	// Проверяем что приём оказался частичным
	ASSERT_LT(accepted, body.size());
	/**
	 * Проверяем что сигнал готовности принимать данные подан: в push-модели выборка
	 * consumePending не выполняется, и без сигнала отправка встала бы навсегда
	 */
	ASSERT_GT(writables, 0u);
	// Объём тела, принятый отправителем
	size_t sent = accepted;
	/**
	 * Досылаем остаток тела порциями: приём за один вызов ограничен ёмкостью
	 * выходного буфера, а продолжение выдачи разрешает именно сигнал writable
	 */
	while(sent < body.size()){
		// Передаём очередную порцию остатка тела
		const size_t portion = sender->sendData((body.data() + sent), (body.size() - sent), true);
		// Проверяем что выдача продвигается
		ASSERT_GT(portion, 0u);
		// Наращиваем объём принятого тела
		sent += portion;
	}
	// Проверяем что сигнал готовности подавался на каждый провал выходного буфера
	ASSERT_GT(writables, 1u);
	// Создаём объект парсера-приёмника ответа
	auto receiver = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
	receiver->method(method_t::GET);
	// Разбираем собранный сетевым слоем поток исходящих байтов
	receiver->parse(wire.data(), wire.size());
	// Проверяем что сообщение полностью разобрано
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело целиком ушло в сетевой слой без искажений
	ASSERT_EQ(events.body, body);
}

/**
 * @brief Метод проверки запрета досрочного завершения тела фиксированного размера
 *
 */
TEST_F(ParserFixture, SendIdentityShortBodyTest){
	// Создаём объект парсера-отправителя запроса
	auto sender = this->make(direct_t::REQUEST);
	// Формируем контейнер заголовков запроса с провайдером
	headers_t request(std::make_unique <request_t> (version_t::HTTP1_1, method_t::POST, std::string("/api")));
	// Дописываем заголовок Host
	request.emplace("Host", "anyks.com");
	// Дописываем заголовок фиксированного размера тела
	request.emplace("Content-Length", "10");
	// Отправляем заголовки запроса (тело последует)
	sender->sendHeaders(request, false);
	// Отправляем часть тела с преждевременным признаком завершения сообщения
	ASSERT_EQ(sender->sendData("abcde", 5, true), 5u);
	/**
	 * Проверяем что отправитель не считает сообщение завершённым: анонсировано
	 * десять байт, а выдано пять - досрочное завершение отправило бы усечённое тело
	 */
	ASSERT_EQ(sender->sendData("fghij", 5, true), 5u);
	// Получаем сформированный отправителем поток исходящих байтов
	const std::string wire(sender->pending());
	// Проверяем что тело ушло целиком
	ASSERT_NE(wire.find("abcdefghij"), std::string::npos);
	// Проверяем что дальнейшая выдача тела уже не принимается
	ASSERT_EQ(sender->sendData("xyz", 3, true), 0u);
}

/**
 * @brief Метод проверки преждевременного конца тела у pull-источника с кадрированием Content-Length
 *
 * @details Тело фиксированного размера завершается строго по исчерпании анонсированного
 *          Content-Length. Источник, объявивший конец тела раньше, выдал бы в сеть
 *          усечённое тело: получатель дочитывал бы недостающие байты до таймаута, а в
 *          конвейере принял бы за них начало следующего сообщения. Политика обязана
 *          совпадать с путём sendData, где досрочный endStream уже игнорируется
 *
 */
TEST_F(ParserFixture, SendDataSourceShortIdentityBodyTest){
	// Создаём объект парсера-отправителя запроса
	auto sender = this->make(direct_t::REQUEST);
	// Создаём объект парсера-приёмника запроса
	auto receiver = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Формируем контейнер заголовков запроса с провайдером
	headers_t request(std::make_unique <request_t> (version_t::HTTP1_1, method_t::POST, std::string("/api")));
	// Дописываем заголовок Host
	request.emplace("Host", "anyks.com");
	// Дописываем заголовок фиксированного размера тела
	request.emplace("Content-Length", "10");
	// Отправляем заголовки запроса (тело последует из pull-источника данных)
	sender->sendHeaders(request, false);
	// Признак того, что источник уже выдал свою единственную порцию
	bool given = false;
	// Назначаем pull-источник данных, объявляющий конец тела раньше анонсированного размера
	sender->dataSource(parser_http_t::data_source_callback_t([&given](const uint32_t, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
		// Объявляем конец тела вместе с единственной порцией
		eof = true;
		// Если порция уже выдана - данных больше нет
		if(given)
			// Возвращаем отсутствие данных
			return 0;
		// Помечаем что порция выдана
		given = true;
		// Вычисляем размер выдаваемой порции данных
		const size_t size = std::min(cap, static_cast <size_t> (5));
		// Копируем порцию тела в буфер парсера
		std::memcpy(buffer, "abcde", size);
		// Возвращаем число записанных байт
		return static_cast <int64_t> (size);
	}));
	/**
	 * Проверяем что усечённое тело не завершило сообщение: остаток анонсированного
	 * объёма обязан приниматься методом выдачи тела
	 */
	ASSERT_EQ(sender->sendData("fghij", 5, true), 5u);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что сообщение полностью разобрано получателем
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело собралось целиком из обеих частей
	ASSERT_EQ(events.body, "abcdefghij");
	// Проверяем что дальнейшая выдача тела уже не принимается
	ASSERT_EQ(sender->sendData("xyz", 3, true), 0u);
}

/**
 * @brief Метод проверки отказа выдачи тела поверх активного pull-источника
 *
 * @details Источник и прямая выдача - взаимоисключающие способы подачи одного и того же
 *          тела. Вклинившаяся выдача встала бы чужим чанком посреди порций источника,
 *          а вызванная из самого источника - внутрь зарезервированного под порцию
 *          участка выходного буфера, разорвав кадрирование
 *
 */
TEST_F(ParserFixture, SendDataOverActiveSourceTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Создаём объект парсера-приёмника ответа
	auto receiver = this->make(direct_t::RESPONSE);
	// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
	receiver->method(method_t::GET);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Понижаем пороги выходного буфера, чтобы прокачка останавливалась посреди тела
	sender->sendWaterMarks(64, 32);
	// Формируем эталонное тело сообщения
	const std::string expected(200, 'S');
	// Формируем контейнер заголовков ответа с провайдером
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Отправляем заголовки ответа (тело последует из pull-источника данных)
	sender->sendHeaders(response, false);
	// Позиция чтения эталонного тела источником данных
	size_t position = 0;
	// Назначаем pull-источник данных тела сообщения, вклинивающийся в собственную выдачу
	sender->dataSource(parser_http_t::data_source_callback_t([&sender, &expected, &position](const uint32_t, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
		/**
		 * Вклиниваемся выдачей тела прямо из источника: выходной буфер находится
		 * между резервированием участка под порцию и его фиксацией
		 */
		EXPECT_EQ(sender->sendData("DDDD", 4, false), 0u);
		// Вычисляем размер выдаваемой порции данных
		const size_t size = std::min(std::min(cap, static_cast <size_t> (4)), (expected.size() - position));
		// Копируем порцию эталонного тела в буфер парсера
		std::memcpy(buffer, expected.data() + position, size);
		// Сдвигаем позицию чтения эталонного тела
		position += size;
		// Выставляем флаг достижения конца тела
		eof = (position == expected.size());
		// Возвращаем число записанных байт
		return static_cast <int64_t> (size);
	}));
	// Проверяем что источник ещё не исчерпан
	ASSERT_TRUE(sender->sourcePending());
	// Проверяем что выдача тела поверх активного источника не принимается
	ASSERT_EQ(sender->sendData("DDDD", 4, false), 0u);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что сообщение полностью разобрано получателем
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело дошло ровно тем, что выдал источник
	ASSERT_EQ(events.body, expected);
}

/**
 * @brief Метод проверки отказа блока трейлеров поверх активного pull-источника
 *
 * @details Блок трейлеров завершает тело нулевым чанком, а источник свою выдачу ещё не
 *          закончил: недочитанный остаток тела оказался бы отрезан, и получатель принял
 *          бы усечённое сообщение за полное
 *
 */
TEST_F(ParserFixture, SendTrailersOverActiveSourceTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Создаём объект парсера-приёмника ответа
	auto receiver = this->make(direct_t::RESPONSE);
	// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
	receiver->method(method_t::GET);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Понижаем пороги выходного буфера, чтобы прокачка останавливалась посреди тела
	sender->sendWaterMarks(64, 32);
	// Формируем эталонное тело сообщения
	const std::string expected(200, 'S');
	// Формируем контейнер заголовков ответа с провайдером
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Отправляем заголовки ответа (тело последует из pull-источника данных)
	sender->sendHeaders(response, false);
	// Позиция чтения эталонного тела источником данных
	size_t position = 0;
	// Назначаем pull-источник данных тела сообщения
	sender->dataSource(parser_http_t::data_source_callback_t([&expected, &position](const uint32_t, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
		// Вычисляем размер выдаваемой порции данных
		const size_t size = std::min(std::min(cap, static_cast <size_t> (4)), (expected.size() - position));
		// Копируем порцию эталонного тела в буфер парсера
		std::memcpy(buffer, expected.data() + position, size);
		// Сдвигаем позицию чтения эталонного тела
		position += size;
		// Выставляем флаг достижения конца тела
		eof = (position == expected.size());
		// Возвращаем число записанных байт
		return static_cast <int64_t> (size);
	}));
	// Проверяем что источник ещё не исчерпан
	ASSERT_TRUE(sender->sourcePending());
	// Формируем блок трейлеров сообщения
	headers_t trailers;
	// Дописываем трейлер сообщения
	trailers.emplace("X-Check", "done");
	// Отправляем блок трейлеров поверх активного источника
	sender->sendHeaders(trailers, false);
	// Проверяем что блок трейлеров сообщение не завершил
	ASSERT_TRUE(sender->sourcePending());
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что сообщение полностью разобрано получателем
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело дошло целиком, а не оборвалось на нулевом чанке трейлеров
	ASSERT_EQ(events.body, expected);
	// Проверяем что отброшенный блок трейлеров на провод не ушёл
	ASSERT_TRUE(events.trailers.empty());
}

/**
 * @brief Метод проверки отказа подготовить отправитель при незавершённом сообщении
 *
 * @details Подготовка к следующему сообщению снимает признак завершённости, и следующий
 *          sendHeaders прошёл бы мимо проверки незавершённого сообщения: его блок
 *          заголовков лёг бы строкой размера чанка прямо в чужое тело, и получатель
 *          прочитал бы границу сообщений не там, где её видит отправитель. Полный
 *          сброс объекта для повторного использования выполняется методом clear
 *
 */
TEST_F(ParserFixture, ResetSenderOnUnfinishedMessageTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Создаём объект парсера-приёмника ответа
	auto receiver = this->make(direct_t::RESPONSE);
	// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
	receiver->method(method_t::GET);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Понижаем пороги выходного буфера, чтобы прокачка останавливалась посреди тела
	sender->sendWaterMarks(64, 32);
	// Формируем эталонное тело сообщения
	const std::string expected(200, 'S');
	// Формируем контейнер заголовков ответа с провайдером
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Отправляем заголовки ответа (тело последует из pull-источника данных)
	sender->sendHeaders(response, false);
	// Позиция чтения эталонного тела источником данных
	size_t position = 0;
	// Назначаем pull-источник данных тела сообщения
	sender->dataSource(parser_http_t::data_source_callback_t([&expected, &position](const uint32_t, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
		// Вычисляем размер выдаваемой порции данных
		const size_t size = std::min(std::min(cap, static_cast <size_t> (4)), (expected.size() - position));
		// Копируем порцию эталонного тела в буфер парсера
		std::memcpy(buffer, expected.data() + position, size);
		// Сдвигаем позицию чтения эталонного тела
		position += size;
		// Выставляем флаг достижения конца тела
		eof = (position == expected.size());
		// Возвращаем число записанных байт
		return static_cast <int64_t> (size);
	}));
	// Проверяем что сообщение ещё не завершено
	ASSERT_TRUE(sender->sourcePending());
	// Выполняем подготовку отправителя к следующему сообщению посреди незавершённого
	sender->resetSender();
	// Проверяем что подготовка отвергнута и сообщение осталось прежним
	ASSERT_TRUE(sender->sourcePending());
	/**
	 * Проверяем что блок заголовков следующего сообщения на провод не уходит:
	 * предыдущее сообщение не завершено, и проверка обязана сработать
	 */
	{
		// Формируем контейнер заголовков следующего ответа с провайдером
		headers_t next(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (404)));
		// Дописываем заголовок нулевого размера тела
		next.emplace("Content-Length", "0");
		// Отправляем заголовки следующего ответа
		sender->sendHeaders(next, false);
	}
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что получатель разобрал ровно одно сообщение без ошибок кадрирования
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что ошибок разбора нет
	ASSERT_EQ(receiver->error(), parser_http_t::error_t::NONE);
	// Проверяем что тело дошло целиком
	ASSERT_EQ(events.body, expected);
	/**
	 * Проверяем что после завершения сообщения подготовка к следующему выполняется
	 */
	{
		// Выполняем подготовку отправителя к следующему сообщению
		sender->resetSender();
		// Формируем контейнер заголовков следующего ответа с провайдером
		headers_t next(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (404)));
		// Дописываем заголовок нулевого размера тела
		next.emplace("Content-Length", "0");
		// Отправляем заголовки следующего ответа
		sender->sendHeaders(next, true);
		// Проверяем что следующее сообщение ушло на провод
		ASSERT_NE(std::string(sender->pending()).find("404"), std::string::npos);
	}
}

/**
 * @brief Метод проверки запрета уничтожения pull-источника из его собственного вызова
 *
 * @details Пока источник исполняется, объект функции принадлежит своему же вызову:
 *          назначение нового источника, подготовка отправителя и полная очистка объекта
 *          уничтожили бы его прямо под ногами исполняющегося кода. Все три пути обязаны
 *          быть закрыты, а выдача тела - продолжиться прежним источником
 *
 */
TEST_F(ParserFixture, DataSourceSelfDestructionTest){
	/**
	 * @brief Функция разбора сообщения с источником, уничтожающим сам себя
	 *
	 * @param variant способ уничтожения источника из его собственного вызова
	 * @param events  сборщик событий парсера-приёмника
	 *
	 */
	auto probe = [this](const int32_t variant, events_t & events) noexcept -> void {
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Создаём объект парсера-приёмника ответа
		auto receiver = this->make(direct_t::RESPONSE);
		// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
		receiver->method(method_t::GET);
		// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
		this->attach(* receiver, events);
		// Понижаем пороги выходного буфера, чтобы источник вызывался многократно
		sender->sendWaterMarks(64, 32);
		// Формируем эталонное тело сообщения
		const std::string expected(200, 'S');
		// Формируем контейнер заголовков ответа с провайдером
		headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
		// Отправляем заголовки ответа (тело последует из pull-источника данных)
		sender->sendHeaders(response, false);
		// Позиция чтения эталонного тела источником данных
		size_t position = 0;
		// Признак того, что попытка уничтожения уже выполнена
		bool once = false;
		// Назначаем pull-источник данных, уничтожающий сам себя из собственного вызова
		sender->dataSource(parser_http_t::data_source_callback_t([&sender, &expected, &position, &once, variant](const uint32_t, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
			// Если попытка уничтожения ещё не выполнялась
			if(!once && (position > 0)){
				// Помечаем что попытка уничтожения выполнена
				once = true;
				/**
				 * Выполняем попытку уничтожить исполняющийся источник
				 */
				switch(variant){
					// Назначение нового источника поверх исполняющегося
					case 0: sender->dataSource(parser_http_t::data_source_callback_t(
						[](const uint32_t, uint8_t *, const size_t, bool & end) noexcept -> int64_t {
							// Объявляем конец тела, ничего не выдавая
							end = true;
							// Возвращаем отсутствие данных
							return 0;
						})); break;
					// Подготовка отправителя к следующему сообщению
					case 1: sender->resetSender(); break;
					// Полная очистка объекта парсера
					case 2: sender->clear(); break;
				}
			}
			// Вычисляем размер выдаваемой порции данных
			const size_t size = std::min(std::min(cap, static_cast <size_t> (4)), (expected.size() - position));
			// Копируем порцию эталонного тела в буфер парсера
			std::memcpy(buffer, expected.data() + position, size);
			// Сдвигаем позицию чтения эталонного тела
			position += size;
			// Выставляем флаг достижения конца тела
			eof = (position == expected.size());
			// Возвращаем число записанных байт
			return static_cast <int64_t> (size);
		}));
		// Перекачиваем исходящие байты отправителя в принимающий парсер
		::drain(* sender, * receiver);
		// Проверяем что источник выдал всё эталонное тело
		ASSERT_EQ(position, expected.size()) << variant;
		// Проверяем что сообщение полностью разобрано получателем
		ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE) << variant;
		// Проверяем что тело дошло целиком
		ASSERT_EQ(events.body, expected) << variant;
	};
	/**
	 * Выполняем перебор способов уничтожения источника из его собственного вызова
	 */
	for(int32_t variant = 0; variant < 3; ++variant){
		// Создаём объект сборщика событий парсера-приёмника
		events_t events;
		// Выполняем проверку очередного способа уничтожения источника
		probe(variant, events);
	}
}

/**
 * @brief Метод проверки исключения одновременной отправки Content-Length и Transfer-Encoding
 *
 */
TEST_F(ParserFixture, SendFramingConflictTest){
	// Создаём объект парсера-отправителя запроса
	auto sender = this->make(direct_t::REQUEST);
	// Создаём объект парсера-приёмника запроса
	auto receiver = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Формируем контейнер заголовков запроса с провайдером
	headers_t request(std::make_unique <request_t> (version_t::HTTP1_1, method_t::POST, std::string("/api")));
	// Дописываем заголовок Host
	request.emplace("Host", "anyks.com");
	// Дописываем заголовок фиксированного размера тела
	request.emplace("Content-Length", "5");
	// Дописываем конфликтующий заголовок транспортного кодирования
	request.emplace("Transfer-Encoding", "chunked");
	// Отправляем заголовки запроса (тело последует)
	sender->sendHeaders(request, false);
	// Отправляем тело запроса с завершением сообщения
	ASSERT_EQ(sender->sendData("hello", 5, true), 5u);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	/**
	 * Проверяем что принимающая сторона не отвергла сообщение: конфликтующий
	 * заголовок вычищен, а кадрирование соответствует объявленному
	 */
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело передано корректно
	ASSERT_EQ(events.body, "hello");
	// Проверяем что тело кадрировано фиксированным размером
	ASSERT_EQ(receiver->message().bodySize, 5);
}

/**
 * @brief Метод проверки дополнения Transfer-Encoding токеном chunked
 *
 */
TEST_F(ParserFixture, SendEncodingWithoutChunkedTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Создаём объект парсера-приёмника ответа
	auto receiver = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
	receiver->method(method_t::GET);
	// Формируем контейнер заголовков ответа с провайдером
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Дописываем транспортное кодирование без завершающего токена chunked
	response.emplace("Transfer-Encoding", "gzip");
	// Отправляем заголовки ответа (тело последует)
	sender->sendHeaders(response, false);
	// Отправляем тело ответа с завершением сообщения
	ASSERT_EQ(sender->sendData("hello", 5, true), 5u);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	/**
	 * Проверяем что принимающая сторона разобрала сообщение: тело кадрировано
	 * chunked, и объявление транспортного кодирования этому соответствует
	 */
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело кадрировалось chunked
	ASSERT_TRUE(receiver->message().flags.chunked);
	// Проверяем что тело передано корректно
	ASSERT_EQ(events.body, "hello");
}

/**
 * @brief Метод проверки назначения pull-источника данных до отправки заголовков
 *
 */
TEST_F(ParserFixture, SendDataSourceBeforeHeadersTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Создаём объект парсера-приёмника ответа
	auto receiver = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
	receiver->method(method_t::GET);
	// Формируем эталонное тело сообщения
	const std::string expected = "AWH is awesome!";
	// Позиция чтения эталонного тела источником данных
	size_t position = 0;
	// Назначаем pull-источник данных тела ДО отправки заголовков
	sender->dataSource(parser_http_t::data_source_callback_t([&expected, &position]([[maybe_unused]] const uint32_t sid, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
		// Вычисляем размер выдаваемой порции данных
		const size_t size = std::min(cap, (expected.size() - position));
		// Копируем порцию эталонного тела в буфер парсера
		std::memcpy(buffer, (expected.data() + position), size);
		// Сдвигаем позицию чтения эталонного тела
		position += size;
		// Выставляем флаг достижения конца тела
		eof = (position == expected.size());
		// Возвращаем число записанных байт
		return static_cast <int64_t> (size);
	}));
	/**
	 * До отправки заголовков прокачка продвинуться не может, и признак незавершённой
	 * отправки обязан быть ложным: иначе документированный цикл дозагрузки, запущенный
	 * сетевым слоем до отправки заголовков, крутился бы вхолостую
	 */
	ASSERT_FALSE(sender->sourcePending());
	// Проверяем что возобновление прокачки тоже сообщает о невозможности продвинуться
	ASSERT_FALSE(sender->resumeSource());
	// Формируем контейнер заголовков ответа с провайдером
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Отправляем заголовки ответа (тело последует из ранее назначенного источника)
	sender->sendHeaders(response, false);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что источник данных не был потерян при отправке заголовков
	ASSERT_EQ(position, expected.size());
	// Проверяем что сообщение полностью разобрано
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело сообщения передано без искажений
	ASSERT_EQ(events.body, expected);
}

/**
 * @brief Метод проверки устойчивости отправителя к некорректному Content-Length
 *
 */
TEST_F(ParserFixture, SendInvalidContentLengthTest){
	// Создаём объект парсера-отправителя запроса
	auto sender = this->make(direct_t::REQUEST);
	// Создаём объект парсера-приёмника запроса
	auto receiver = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Формируем контейнер заголовков запроса с провайдером
	headers_t request(std::make_unique <request_t> (version_t::HTTP1_1, method_t::POST, std::string("/api")));
	// Дописываем заголовок Host
	request.emplace("Host", "anyks.com");
	// Дописываем некорректный заголовок фиксированного размера тела
	request.emplace("Content-Length", "abc");
	// Отправляем заголовки запроса (тело последует)
	sender->sendHeaders(request, false);
	// Отправляем тело запроса с завершением сообщения
	ASSERT_EQ(sender->sendData("hello", 5, true), 5u);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	/**
	 * Проверяем что принимающая сторона разобрала сообщение: некорректный заголовок
	 * вычищен, а тело кадрировано способом, не требующим заранее известной длины
	 */
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело кадрировалось chunked
	ASSERT_TRUE(receiver->message().flags.chunked);
	// Проверяем что тело передано корректно
	ASSERT_EQ(events.body, "hello");
	/**
	 * Выполняем перебор всех разобранных заголовков сообщения
	 */
	for(const auto & header : events.headers)
		// Проверяем что некорректный заголовок на провод не ушёл
		ASSERT_STRNE(header.first.c_str(), "Content-Length");
}

/**
 * @brief Метод проверки определения кадрирования по последнему заголовку Transfer-Encoding
 *
 */
TEST_F(ParserFixture, SendMultipleEncodingHeadersTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Создаём объект парсера-приёмника ответа
	auto receiver = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
	receiver->method(method_t::GET);
	// Формируем контейнер заголовков ответа с провайдером
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Дописываем первое транспортное кодирование
	response.emplace("Transfer-Encoding", "gzip");
	// Дописываем завершающее транспортное кодирование
	response.emplace("Transfer-Encoding", "chunked");
	// Отправляем заголовки ответа (тело последует)
	sender->sendHeaders(response, false);
	// Отправляем тело ответа с завершением сообщения
	ASSERT_EQ(sender->sendData("hello", 5, true), 5u);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	/**
	 * Проверяем что дублирующий токен chunked не дописан: он сделал бы кадрирование
	 * некорректным, и принимающая сторона отвергла бы сообщение
	 */
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело передано корректно
	ASSERT_EQ(events.body, "hello");
}

/**
 * @brief Метод проверки возобновляемой прокачки pull-источника данных в push-модели
 *
 */
TEST_F(ParserFixture, SendDataSourceResumeTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Собранный сетевым слоем поток исходящих байтов
	std::string wire;
	// Устанавливаем функцию обратного вызова записи исходящих байтов в сеть
	sender->on(parser_http_t::write_callback_t([&wire](const void * buffer, const size_t size) noexcept {
		// Накапливаем исходящие байты сетевого слоя
		wire.append(static_cast <const char *> (buffer), size);
	}));
	// Уменьшаем пороги выходного буфера отправки
	sender->sendWaterMarks(8 * 1024, 4 * 1024);
	// Уменьшаем объём одной прокачки pull-источника данных
	sender->pumpLimit(4 * 1024);
	// Формируем эталонное тело заведомо большего размера, чем объём одной прокачки
	std::string expected(100000, '\0');
	/**
	 * Заполняем эталонное тело псевдослучайными данными
	 */
	for(size_t i = 0; i < expected.size(); ++i)
		// Формируем байт эталонного тела
		expected[i] = static_cast <char> ('A' + (i % 26));
	// Позиция чтения эталонного тела источником данных
	size_t position = 0;
	// Формируем контейнер заголовков ответа с провайдером
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Отправляем заголовки ответа (тело последует из pull-источника данных)
	sender->sendHeaders(response, false);
	// Назначаем pull-источник данных тела сообщения
	sender->dataSource(parser_http_t::data_source_callback_t([&expected, &position]([[maybe_unused]] const uint32_t sid, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
		// Вычисляем размер выдаваемой порции данных
		const size_t size = std::min(cap, (expected.size() - position));
		// Копируем порцию эталонного тела в буфер парсера
		std::memcpy(buffer, (expected.data() + position), size);
		// Сдвигаем позицию чтения эталонного тела
		position += size;
		// Выставляем флаг достижения конца тела
		eof = (position == expected.size());
		// Возвращаем число записанных байт
		return static_cast <int64_t> (size);
	}));
	/**
	 * Проверяем что первая прокачка ограничена лимитом: тело целиком не выкачано
	 * и управление возвращено сетевому слою
	 */
	ASSERT_LT(position, expected.size());
	// Проверяем что отправка тела помечена незавершённой
	ASSERT_TRUE(sender->sourcePending());
	// Счётчик прокачек тела из источника данных
	size_t rounds = 0;
	/**
	 * Продолжаем отправку тела по готовности сокета к записи
	 */
	while(sender->resumeSource()){
		// Учитываем очередную прокачку тела
		++rounds;
		// Проверяем что прокачка не зациклилась
		ASSERT_LT(rounds, 1000u);
	}
	// Проверяем что потребовалось несколько прокачек
	ASSERT_GT(rounds, 1u);
	// Проверяем что отправка тела завершена
	ASSERT_FALSE(sender->sourcePending());
	// Проверяем что источник данных выдал всё эталонное тело
	ASSERT_EQ(position, expected.size());
	// Создаём объект парсера-приёмника ответа
	auto receiver = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
	receiver->method(method_t::GET);
	// Разбираем собранный сетевым слоем поток исходящих байтов
	receiver->parse(wire.data(), wire.size());
	// Проверяем что сообщение полностью разобрано
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело сообщения передано без искажений
	ASSERT_EQ(events.body, expected);
}

/**
 * @brief Метод проверки вычистки Content-Length у запроса без тела
 *
 */
TEST_F(ParserFixture, SendBodylessContentLengthTest){
	// Создаём объект парсера-отправителя запроса
	auto sender = this->make(direct_t::REQUEST);
	// Создаём объект парсера-приёмника запроса
	auto receiver = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Формируем контейнер заголовков запроса с провайдером
	headers_t request(std::make_unique <request_t> (version_t::HTTP1_1, method_t::POST, std::string("/api")));
	// Дописываем заголовок Host
	request.emplace("Host", "anyks.com");
	// Дописываем заголовок размера тела, которого не будет
	request.emplace("Content-Length", "5");
	// Отправляем заголовки запроса с завершением сообщения (тела не будет)
	sender->sendHeaders(request, true);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	/**
	 * Проверяем что принимающая сторона считает сообщение завершённым: объявленный
	 * размер тела остался бы на проводе и получатель ждал бы недостающие байты
	 */
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что размер тела не объявлен
	ASSERT_EQ(receiver->message().bodySize, -1);
	/**
	 * Выполняем перебор всех разобранных заголовков сообщения
	 */
	for(const auto & header : events.headers)
		// Проверяем что заголовок размера тела на провод не ушёл
		ASSERT_STRNE(header.first.c_str(), "Content-Length");
}

/**
 * @brief Метод проверки сборки ответов, не несущих кадрированного тела
 *
 * @details Ответ на CONNECT с кодом 2xx открывает туннель, а ответы 1xx, [204 No Content]
 *          и [304 Not Modified] заканчиваются первой пустой строкой независимо от полей
 *          блока (RFC 9112 §6.3). Кадрировать тело в таком ответе означает рассинхронизировать
 *          соединение: получатель прочитает выданные следом байты как начало следующего
 *          ответа. Проверяется собственным приёмником - он трактует эти ответы так же,
 *          и расхождение сборки с разбором вылезло бы сразу
 *
 */
TEST_F(ParserFixture, SendBodilessResponsesTest){
	/**
	 * @brief Структура проверяемого ответа, не несущего кадрированного тела
	 *
	 */
	struct probe_t {
		// Название проверяемого ответа
		const char * name;
		// Код ответа сервера
		uint32_t code;
		// Текст состояния ответа сервера
		const char * status;
		// Метод запроса, на который отправляется ответ
		method_t method;
		// Признак переключения протокола у принимающей стороны
		bool upgrade;
		// Признак вычистки заголовка кадрирования из блока
		bool dropEncoding;
	};
	/**
	 * Формируем перечень проверяемых ответов
	 *
	 * Заголовок кадрирования вычищается не из всякого ответа без тела: RFC 9112 §6.1
	 * запрещает его лишь в ответах 1xx, [204 No Content] и в ответах 2xx на CONNECT.
	 * Ответ [304 Not Modified] описывает полями гипотетическое тело, которое было бы
	 * отправлено в ответе 200, поэтому кадрирование в нём законно - и обязано
	 * доехать до получателя, не заставив его ждать тело
	 */
	const std::vector <probe_t> probes = {
		// Успешный ответ на CONNECT открывает туннель
		{"200 на CONNECT", 200, "Connection Established", method_t::CONNECT, true, true},
		// Ответ на CONNECT кодом из середины диапазона 2xx
		{"299 на CONNECT", 299, "Tunnel", method_t::CONNECT, true, true},
		// Промежуточный ответ тела не несёт
		{"103 Early Hints", 103, "Early Hints", method_t::GET, false, true},
		// Ответ об отсутствии содержимого тела не несёт
		{"204 No Content", 204, "No Content", method_t::GET, false, true},
		// Ответ о неизменности содержимого сохраняет объявление гипотетического тела
		{"304 Not Modified", 304, "Not Modified", method_t::GET, false, false}
	};
	/**
	 * Выполняем перебор всех проверяемых ответов
	 */
	for(auto & probe : probes){
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Создаём объект парсера-приёмника ответа
		auto receiver = this->make(direct_t::RESPONSE);
		// Создаём объект сборщика событий парсера-приёмника
		events_t events;
		// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
		this->attach(* receiver, events);
		// Сообщаем отправителю метод запроса, на который отправляется ответ
		sender->method(probe.method);
		// Сообщаем приёмнику метод запроса, на который получен ответ
		receiver->method(probe.method);
		// Формируем контейнер заголовков ответа с провайдером
		headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, probe.code, std::string(probe.status)));
		// Дописываем заголовок кадрирования тела, недопустимый в таком ответе
		response.emplace("Transfer-Encoding", "chunked");
		// Отправляем заголовки ответа без завершения сообщения
		sender->sendHeaders(response, false);
		// Формируем описание проверяемого ответа для диагностики
		const std::string details = (std::string("ответ: ") + probe.name);
		// Перекачиваем исходящие байты отправителя в принимающий парсер
		::drain(* sender, * receiver);
		// Проверяем что принимающая сторона считает сообщение завершённым
		ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE) << details;
		// Проверяем что разбор ответа прошёл без ошибок
		ASSERT_EQ(receiver->error(), parser_http_t::error_t::NONE) << details;
		// Проверяем что тело сообщения отсутствует
		ASSERT_TRUE(events.body.empty()) << details;
		// Проверяем совпадение признака переключения протокола со сборкой
		ASSERT_EQ(receiver->message().flags.upgrade, probe.upgrade) << details;
		// Признак присутствия заголовка кадрирования тела на проводе
		bool encoding = false;
		/**
		 * Выполняем перебор всех разобранных заголовков сообщения
		 */
		for(const auto & header : events.headers){
			// Если получен заголовок кадрирования тела
			if(header.first == "Transfer-Encoding")
				// Помечаем что заголовок кадрирования тела дошёл до получателя
				encoding = true;
		}
		// Проверяем что заголовок кадрирования тела вычищен ровно там, где это требуется
		ASSERT_EQ(encoding, !probe.dropEncoding) << details;
	}
}

/**
 * @brief Метод проверки сборки при непригодном к разбору заголовке Content-Length
 *
 * @details Значение заголовка вызывающая сторона формирует сама, и нечисловое значение
 *          при завершении сообщения заголовками обязано вычищаться так же, как ненулевое:
 *          на проводе оно осталось бы объявлением тела, которого не будет
 *
 */
TEST_F(ParserFixture, SendUnparsableContentLengthTest){
	// Создаём объект парсера-отправителя запроса
	auto sender = this->make(direct_t::REQUEST);
	// Создаём объект парсера-приёмника запроса
	auto receiver = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Формируем контейнер заголовков запроса с провайдером
	headers_t request(std::make_unique <request_t> (version_t::HTTP1_1, method_t::POST, std::string("/api")));
	// Дописываем заголовок Host
	request.emplace("Host", "anyks.com");
	// Дописываем непригодный к разбору размер тела
	request.emplace("Content-Length", "abc");
	// Отправляем заголовки запроса с завершением сообщения (тела не будет)
	sender->sendHeaders(request, true);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что принимающая сторона считает сообщение завершённым
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что разбор запроса прошёл без ошибок
	ASSERT_EQ(receiver->error(), parser_http_t::error_t::NONE);
	/**
	 * Выполняем перебор всех разобранных заголовков сообщения
	 */
	for(const auto & header : events.headers)
		// Проверяем что непригодный заголовок размера тела на провод не ушёл
		ASSERT_STRNE(header.first.c_str(), "Content-Length");
}

/**
 * @brief Метод проверки вычистки запрещённых полей из исходящих трейлеров
 *
 */
TEST_F(ParserFixture, SendForbiddenTrailersTest){
	// Создаём объект парсера-отправителя запроса
	auto sender = this->make(direct_t::REQUEST);
	// Создаём объект парсера-приёмника запроса
	auto receiver = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Формируем контейнер заголовков запроса с провайдером
	headers_t request(std::make_unique <request_t> (version_t::HTTP1_1, method_t::POST, std::string("/upload")));
	// Дописываем заголовок Host
	request.emplace("Host", "anyks.com");
	// Отправляем заголовки запроса (тело последует в кодировке chunked)
	sender->sendHeaders(request, false);
	// Отправляем тело запроса без завершения сообщения
	ASSERT_EQ(sender->sendData("hello", 5, false), 5u);
	// Формируем контейнер трейлеров без провайдера
	headers_t trailers;
	// Дописываем запрещённое в трейлерах поле кадрирования
	trailers.emplace("Content-Length", "100");
	// Дописываем запрещённое в трейлерах поле управления соединением
	trailers.emplace("Keep-Alive", "timeout=5");
	// Дописываем разрешённое поле трейлера
	trailers.emplace("X-Check", "done");
	// Отправляем блок трейлеров (завершает тело последним чанком)
	sender->sendHeaders(trailers, false);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что сообщение полностью разобрано
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело передано корректно
	ASSERT_EQ(events.body, "hello");
	// Проверяем что до потребителя дошёл единственный разрешённый трейлер
	ASSERT_EQ(events.trailers.size(), 1u);
	// Проверяем что разрешённый трейлер передан без искажений
	ASSERT_EQ(events.trailers.front().first, "X-Check");
}

/**
 * @brief Метод проверки вычистки всех категорий непригодных полей из исходящих трейлеров
 *
 * @details RFC 9110 §6.5.1 запрещает отправителю формировать трейлер, если определение
 *          соответствующего заголовка не разрешает его передачу в трейлерах. Проверить
 *          такое разрешение по определению поля библиотека не может, поэтому применяется
 *          отбраковка по категориям, названным стандартом непригодными. Проверяется, что
 *          на провод не уходит ни одно поле из этих категорий и что пригодные поля
 *          доходят до получателя без искажений
 *
 */
TEST_F(ParserFixture, SendForbiddenTrailerCategoriesTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Создаём объект парсера-приёмника ответа
	auto receiver = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Формируем контейнер заголовков ответа с провайдером
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Отправляем заголовки ответа (тело последует в кодировке chunked)
	sender->sendHeaders(response, false);
	// Отправляем тело ответа без завершения сообщения
	ASSERT_EQ(sender->sendData("hello", 5, false), 5u);
	// Формируем перечень непригодных для трейлеров полей по одному представителю каждой категории RFC
	const std::vector <std::string> forbidden = {
		// Поля кадрирования сообщения
		"Content-Length", "Transfer-Encoding",
		// Поля маршрутизации и управления соединением
		"Host", "Connection", "Keep-Alive", "Proxy-Connection", "Upgrade", "TE", "Trailer",
		// Модификаторы запроса: управляющие поля и условные
		"Cache-Control", "Expect", "Max-Forwards", "Pragma", "Range",
		"If-Match", "If-None-Match", "If-Modified-Since", "If-Unmodified-Since", "If-Range",
		// Поля аутентификации
		"Authorization", "Proxy-Authorization", "WWW-Authenticate", "Proxy-Authenticate",
		"Authentication-Info", "Proxy-Authentication-Info", "Cookie", "Set-Cookie",
		// Управляющие данные ответа
		"Age", "Date", "Expires", "Location", "Retry-After", "Vary", "Warning",
		// Поля, определяющие способ обработки содержимого
		"Content-Type", "Content-Encoding", "Content-Range"
	};
	// Формируем контейнер трейлеров без провайдера
	headers_t trailers;
	/**
	 * Выполняем перебор всех непригодных для трейлеров полей
	 */
	for(auto & name : forbidden)
		// Дописываем непригодное для трейлеров поле в контейнер
		trailers.emplace(name, "value");
	// Дописываем пригодное для трейлеров поле контрольной суммы
	trailers.emplace("X-Checksum", "abc");
	// Дописываем пригодное для трейлеров поле статуса постобработки
	trailers.emplace("X-Status", "ok");
	// Отправляем блок трейлеров (завершает тело последним чанком)
	sender->sendHeaders(trailers, false);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что сообщение полностью разобрано
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело передано корректно
	ASSERT_EQ(events.body, "hello");
	// Проверяем что до получателя дошли оба пригодных трейлера и только они
	ASSERT_EQ(events.trailers.size(), 2u);
	// Проверяем что первый пригодный трейлер передан без искажений
	ASSERT_EQ(events.trailers[0].first, "X-Checksum");
	// Проверяем что второй пригодный трейлер передан без искажений
	ASSERT_EQ(events.trailers[1].first, "X-Status");
}

/**
 * @brief Метод проверки согласованности лимита памяти буферов при клонировании
 *
 */
TEST_F(ParserFixture, CloneWaterMarksTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Устанавливаем пороги выходного буфера заведомо выше лимита памяти по умолчанию
	sender->sendWaterMarks(32 * 1024 * 1024, 16 * 1024 * 1024);
	// Выполняем клонирование объекта парсера
	auto clone = sender->clone();
	// Проверяем что клон создан
	ASSERT_NE(clone, nullptr);
	// Получаем объект клонированного парсера-отправителя
	auto * parser = static_cast <parser_http_t *> (clone.get());
	// Формируем контейнер заголовков ответа с провайдером
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Отправляем заголовки ответа (тело последует)
	parser->sendHeaders(response, false);
	// Формируем тело заведомо большего размера, чем лимит памяти буфера по умолчанию
	const std::string body(12 * 1024 * 1024, 'x');
	/**
	 * Проверяем что клон принимает тело целиком: без согласования лимита памяти
	 * с порогами буфер клона упёрся бы в значение по умолчанию
	 */
	ASSERT_EQ(parser->sendData(body.data(), body.size(), true), body.size());
}

/**
 * @brief Метод проверки отбрасывания трейлеров после завершения сообщения
 *
 * @details Контейнер без провайдера является блоком трейлеров, и стартовую строку
 *          формировать из него не из чего. Если сообщение уже завершено - флагом
 *          endStream, исчерпанием Content-Length либо концом тела pull-источника -
 *          такой блок обязан отбрасываться. Иначе он уходит на провод голыми
 *          полями, а получатель читает их как начало следующего сообщения и
 *          рассинхронизирует кадрирование
 *
 */
TEST_F(ParserFixture, SendTrailersAfterMessageEndTest){
	/**
	 * @brief Функция сборки сообщения с попыткой дослать трейлеры после его завершения
	 *
	 * @param sender объект парсера-отправителя
	 * @param wire   собранные байты исходящего сообщения
	 * @param source признак подачи тела pull-источником вместо sendData
	 * @return       количество октетов, дописанных после завершения сообщения
	 *
	 */
	auto attempt = [](parser_http_t & sender, std::string & wire, const bool source) noexcept -> size_t {
		// Формируем контейнер заголовков ответа с провайдером
		headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
		// Дописываем заголовок кодирования тела сообщения
		response.emplace("Transfer-Encoding", "chunked");
		// Отправляем заголовки ответа (тело последует)
		sender.sendHeaders(response, false);
		// Тело отправляемого сообщения
		static const std::string body = "hello";
		// Если тело подаётся pull-источником
		if(source){
			// Позиция чтения тела сообщения источником
			static size_t position = 0;
			// Сбрасываем позицию чтения тела сообщения
			position = 0;
			// Устанавливаем pull-источник данных тела сообщения
			sender.dataSource(parser_http_t::data_source_callback_t([](const uint32_t, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
				// Определяем размер выдаваемой источником порции тела
				const size_t size = std::min(cap, (body.size() - position));
				// Копируем очередную порцию тела сообщения
				std::memcpy(buffer, (body.data() + position), size);
				// Смещаем позицию чтения тела сообщения
				position += size;
				// Устанавливаем признак достижения конца тела сообщения
				eof = (position >= body.size());
				// Выводим размер выданной порции тела
				return static_cast <int64_t> (size);
			}));
			/**
			 * Прокачиваем pull-источник до исчерпания тела сообщения
			 */
			while(sender.sourcePending()){
				// Если прокачка источника не возобновилась
				if(!sender.resumeSource())
					// Прекращаем прокачку источника
					break;
			}
		// Если тело подаётся напрямую с завершением сообщения
		} else sender.sendData(body.data(), body.size(), true);
		// Запоминаем объём провода до попытки дослать трейлеры
		const size_t before = wire.size();
		// Формируем контейнер трейлеров сообщения
		headers_t trailers;
		// Дописываем трейлер контрольной суммы
		trailers.emplace("X-Checksum", "abc123");
		// Пытаемся отправить трейлеры уже завершённому сообщению
		sender.sendHeaders(trailers, true);
		// Выводим количество октетов, дописанных после завершения сообщения
		return (wire.size() - before);
	};
	/**
	 * Проверяем оба способа завершения тела сообщения
	 */
	for(const bool source : {false, true}){
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Собранные байты исходящего сообщения
		std::string wire;
		// Устанавливаем функцию обратного вызова записи исходящих байтов в сеть
		sender->on(parser_http_t::write_callback_t([&wire](const void * buffer, const size_t size) noexcept {
			// Собираем отданные сетевому слою байты
			wire.append(static_cast <const char *> (buffer), size);
		}));
		// Выполняем сборку сообщения с попыткой дослать трейлеры
		const size_t appended = attempt(* sender, wire, source);
		// Проверяем что после завершения сообщения на провод не ушло ни одного октета
		ASSERT_EQ(appended, 0u) << (source ? "pull-источник" : "sendData");
		// Создаём объект парсера-приёмника собранного сообщения
		auto receiver = this->make(direct_t::RESPONSE);
		// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
		receiver->method(method_t::GET);
		// Выполняем разбор собранного сообщения
		receiver->parse(wire.data(), wire.size());
		// Проверяем что собранное сообщение разбирается целиком и без остатка
		ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE) << (source ? "pull-источник" : "sendData");
	}
}

/**
 * @brief Метод проверки завершения объявленного кадрирования chunked при пустом теле
 *
 * @details Если вызывающая сторона объявила Transfer-Encoding: chunked и сразу
 *          завершила сообщение флагом endStream, тело обязано быть завершено нулевым
 *          чанком. Блок заголовков сам по себе конца сообщения не обозначает, и без
 *          нулевого чанка получатель ждал бы тело до закрытия соединения
 *
 */
TEST_F(ParserFixture, SendChunkedWithoutBodyTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Создаём объект парсера-приёмника ответа
	auto receiver = this->make(direct_t::RESPONSE);
	// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
	receiver->method(method_t::GET);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Формируем контейнер заголовков ответа с провайдером
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Дописываем заголовок кодирования тела сообщения
	response.emplace("Transfer-Encoding", "chunked");
	// Отправляем заголовки ответа с завершением сообщения (тела не будет)
	sender->sendHeaders(response, true);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что сообщение полностью разобрано, а не осталось в ожидании тела
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело сообщения пустое
	ASSERT_TRUE(events.body.empty());
	// Проверяем что кадрирование тела определено получателем как chunked
	ASSERT_TRUE(receiver->message().flags.chunked);
}

/**
 * @brief Метод проверки разрешения конфликта кадрирования при завершении заголовками
 *
 * @details Одновременная отправка Content-Length и Transfer-Encoding запрещена
 *          (RFC 9112 §6.1) независимо от наличия тела: получатель обязан отвергнуть
 *          такой кадр как попытку request smuggling. Путь с телом конфликт разрешал,
 *          путь с завершением заголовками - нет, и на провод уходили оба заголовка
 *
 */
TEST_F(ParserFixture, SendConflictingFramingWithoutBodyTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Собранные байты исходящего сообщения
	std::string wire;
	// Устанавливаем функцию обратного вызова записи исходящих байтов в сеть
	sender->on(parser_http_t::write_callback_t([&wire](const void * buffer, const size_t size) noexcept {
		// Собираем отданные сетевому слою байты
		wire.append(static_cast <const char *> (buffer), size);
	}));
	// Формируем контейнер заголовков ответа с провайдером
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Дописываем заголовок размера тела сообщения
	response.emplace("Content-Length", "10");
	// Дописываем конфликтующий заголовок кодирования тела сообщения
	response.emplace("Transfer-Encoding", "chunked");
	// Отправляем заголовки ответа с завершением сообщения
	sender->sendHeaders(response, true);
	// Проверяем что конфликтующий заголовок кадрирования вычищен из блока
	ASSERT_EQ(wire.find("Transfer-Encoding"), std::string::npos);
	// Проверяем что заголовок размера тела на проводе сохранён
	ASSERT_NE(wire.find("Content-Length: 10"), std::string::npos);
	// Определяем позицию конца блока заголовков
	const size_t block = wire.find("\r\n\r\n");
	// Проверяем что блок заголовков на проводе завершён
	ASSERT_NE(block, std::string::npos);
	/**
	 * Проверяем что за блоком заголовков на проводе нет ничего: искать подстроку
	 * нулевого чанка бессмысленно - она совпадает с хвостом "Content-Length: 10"
	 * вместе с завершающей блок пустой строкой
	 */
	ASSERT_EQ((block + 4), wire.size());
	// Создаём объект парсера-приёмника собранного сообщения
	auto receiver = this->make(direct_t::RESPONSE);
	// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
	receiver->method(method_t::GET);
	// Выполняем разбор собранного сообщения
	receiver->parse(wire.data(), wire.size());
	// Проверяем что собранный кадр не отвергается как конфликт кадрирования
	ASSERT_NE(receiver->error(), parser_http_t::error_t::CONTENT_LENGTH_CONFLICT);
}

/**
 * @brief Метод проверки отсутствия нулевого чанка в HTTP/1.0
 *
 * @details Кодирования chunked в HTTP/1.0 не существует, и нулевой чанк оказался бы
 *          для получателя частью тела, а не признаком его конца
 *
 */
TEST_F(ParserFixture, SendChunkedWithoutBodyLegacyTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Собранные байты исходящего сообщения
	std::string wire;
	// Устанавливаем функцию обратного вызова записи исходящих байтов в сеть
	sender->on(parser_http_t::write_callback_t([&wire](const void * buffer, const size_t size) noexcept {
		// Собираем отданные сетевому слою байты
		wire.append(static_cast <const char *> (buffer), size);
	}));
	// Формируем контейнер заголовков ответа версии HTTP/1.0
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_0, static_cast <uint16_t> (200)));
	// Дописываем заголовок кодирования тела сообщения
	response.emplace("Transfer-Encoding", "chunked");
	// Отправляем заголовки ответа с завершением сообщения
	sender->sendHeaders(response, true);
	// Определяем позицию конца блока заголовков
	const size_t block = wire.find("\r\n\r\n");
	// Проверяем что блок заголовков на проводе завершён
	ASSERT_NE(block, std::string::npos);
	// Проверяем что за блоком заголовков на проводе нет нулевого чанка
	ASSERT_EQ((block + 4), wire.size());
}

/**
 * @brief Метод проверки вычистки заголовка Transfer-Encoding из исходящего HTTP/1.0
 *
 * @details Заголовок Transfer-Encoding появился в HTTP/1.1, и сообщение HTTP/1.0 с этим
 *          заголовком получатель обязан считать сообщением с неисправным кадрированием
 *          даже при наличии Content-Length (RFC 9112 §6.1). Тело такого сообщения
 *          кадрируется закрытием соединения, поэтому объявление кодирования обязано
 *          сниматься с провода - иначе оно противоречит тому, чем тело кадрировано,
 *          и собственный приёмник уходит разбирать сырые байты как размеры чанков
 *
 */
TEST_F(ParserFixture, SendTransferEncodingLegacyTest){
	/**
	 * @brief Функция сборки исходящего сообщения HTTP/1.0 с объявленным кодированием
	 *
	 * @param sender    объект парсера-отправителя
	 * @param wire      собранные байты исходящего сообщения
	 * @param endStream флаг завершения сообщения блоком заголовков
	 *
	 */
	auto build = [](parser_http_t & sender, std::string & wire, const bool endStream) noexcept -> void {
		// Устанавливаем функцию обратного вызова записи исходящих байтов в сеть
		sender.on(parser_http_t::write_callback_t([&wire](const void * buffer, const size_t size) noexcept {
			// Собираем отданные сетевому слою байты
			wire.append(static_cast <const char *> (buffer), size);
		}));
		// Формируем контейнер заголовков ответа версии HTTP/1.0
		headers_t response(std::make_unique <response_t> (version_t::HTTP1_0, static_cast <uint16_t> (200)));
		// Дописываем заголовок кодирования тела сообщения
		response.emplace("Transfer-Encoding", "chunked");
		// Отправляем заголовки ответа
		sender.sendHeaders(response, endStream);
		// Если сообщение телом не завершается
		if(!endStream)
			// Отправляем тело ответа с завершением сообщения
			sender.sendData("hello", 5, true);
	};
	/**
	 * Проверяем сообщение, завершаемое блоком заголовков
	 */
	{
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Собранные байты исходящего сообщения
		std::string wire;
		// Собираем исходящее сообщение без тела
		build(* sender, wire, true);
		// Проверяем что объявление кодирования на провод не ушло
		ASSERT_EQ(wire.find("Transfer-Encoding"), std::string::npos) << wire;
		// Определяем позицию конца блока заголовков
		const size_t block = wire.find("\r\n\r\n");
		// Проверяем что блок заголовков на проводе завершён
		ASSERT_NE(block, std::string::npos) << wire;
		// Проверяем что за блоком заголовков на проводе нет нулевого чанка
		ASSERT_EQ((block + 4), wire.size()) << wire;
	}
	/**
	 * Проверяем сообщение с телом: тело HTTP/1.0 кадрируется закрытием соединения
	 */
	{
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Собранные байты исходящего сообщения
		std::string wire;
		// Собираем исходящее сообщение с телом
		build(* sender, wire, false);
		// Проверяем что объявление кодирования на провод не ушло
		ASSERT_EQ(wire.find("Transfer-Encoding"), std::string::npos) << wire;
		// Определяем позицию конца блока заголовков
		const size_t block = wire.find("\r\n\r\n");
		// Проверяем что блок заголовков на проводе завершён
		ASSERT_NE(block, std::string::npos) << wire;
		// Проверяем что тело ушло сырыми байтами, без разметки чанков
		ASSERT_EQ(wire.substr(block + 4), "hello") << wire;
	}
}

/**
 * @brief Метод проверки отказа кадрировать тело запроса HTTP/1.0 без Content-Length
 *
 * @details Кодирования chunked в HTTP/1.0 не существует, а тело запроса, в отличие от
 *          тела ответа, закрытием соединения не ограничивается: запрос без Content-Length
 *          и без Transfer-Encoding получатель обязан считать запросом без тела
 *          (RFC 9112 §6.3). Отданные следом байты он прочитает как начало следующего
 *          запроса - классическая рассинхронизация кадрирования. Кадрировать такое тело
 *          нечем, поэтому оно не принимается вовсе, а вызывающая сторона узнаёт об отказе
 *          по нулю, возвращённому методом отправки тела. Тело ответа сервера при тех же
 *          условиях кадрируется закрытием соединения и отправляется штатно
 *
 */
TEST_F(ParserFixture, SendLegacyRequestWithoutLengthTest){
	/**
	 * Проверяем запрос: кадрировать тело нечем
	 */
	{
		// Создаём объект парсера-отправителя запроса
		auto sender = this->make(direct_t::REQUEST);
		// Собранные байты исходящего сообщения
		std::string wire;
		// Устанавливаем функцию обратного вызова записи исходящих байтов в сеть
		sender->on(parser_http_t::write_callback_t([&wire](const void * buffer, const size_t size) noexcept {
			// Собираем отданные сетевому слою байты
			wire.append(static_cast <const char *> (buffer), size);
		}));
		// Формируем контейнер заголовков запроса версии HTTP/1.0 без объявления размера тела
		headers_t request(std::make_unique <request_t> (version_t::HTTP1_0, method_t::POST, std::string("/upload")));
		// Дописываем заголовок Host
		request.emplace("Host", "anyks.com");
		// Отправляем заголовки запроса (тело последует)
		sender->sendHeaders(request, false);
		// Проверяем что тело запроса к отправке не принято
		ASSERT_EQ(sender->sendData("hello", 5, true), 0u);
		// Определяем позицию конца блока заголовков
		const size_t block = wire.find("\r\n\r\n");
		// Проверяем что блок заголовков на проводе завершён
		ASSERT_NE(block, std::string::npos) << wire;
		// Проверяем что за блоком заголовков на проводе нет некадрированных байт тела
		ASSERT_EQ((block + 4), wire.size()) << wire;
		/**
		 * Проверяем что отправитель не залип: на проводе уже лежит законченный запрос
		 * без тела, поэтому сообщение считается завершённым и следующее обязано уходить.
		 * Иначе отправитель ждал бы тела, которое принять не может, а вызывающая сторона
		 * не получала бы об этом никакого признака
		 */
		headers_t next(std::make_unique <request_t> (version_t::HTTP1_0, method_t::POST, std::string("/second")));
		// Дописываем заголовок Host следующего запроса
		next.emplace("Host", "anyks.com");
		// Объявляем размер тела следующего запроса
		next.emplace("Content-Length", "5");
		// Отправляем заголовки следующего запроса
		sender->sendHeaders(next, false);
		// Проверяем что тело следующего запроса принято к отправке целиком
		ASSERT_EQ(sender->sendData("hello", 5, true), 5u);
		// Проверяем что следующий запрос ушёл на провод вместе с телом
		ASSERT_NE(wire.find("POST /second HTTP/1.0\r\n"), std::string::npos) << wire;
		// Проверяем что тело следующего запроса ушло на провод
		ASSERT_EQ(wire.compare((wire.size() - 5), 5, "hello"), 0) << wire;
	}
	/**
	 * Проверяем запрос с pull-источником: источник обязан отвергаться так же,
	 * как отвергается тело, поданное методом отправки - иначе он остаётся
	 * обходом запрета, выдающим на провод некадрированные байты
	 */
	{
		// Создаём объект парсера-отправителя запроса
		auto sender = this->make(direct_t::REQUEST);
		// Собранные байты исходящего сообщения
		std::string wire;
		// Устанавливаем функцию обратного вызова записи исходящих байтов в сеть
		sender->on(parser_http_t::write_callback_t([&wire](const void * buffer, const size_t size) noexcept {
			// Собираем отданные сетевому слою байты
			wire.append(static_cast <const char *> (buffer), size);
		}));
		// Формируем контейнер заголовков запроса версии HTTP/1.0 без объявления размера тела
		headers_t request(std::make_unique <request_t> (version_t::HTTP1_0, method_t::POST, std::string("/upload")));
		// Дописываем заголовок Host
		request.emplace("Host", "anyks.com");
		// Отправляем заголовки запроса (тело последует)
		sender->sendHeaders(request, false);
		// Отдаваемое источником тело сообщения
		const std::string expected = "hello";
		// Позиция чтения тела сообщения источником
		size_t position = 0;
		// Устанавливаем pull-источник данных тела сообщения
		sender->dataSource(parser_http_t::data_source_callback_t([&expected, &position](const uint32_t, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
			// Определяем размер отдаваемой порции тела
			const size_t size = std::min(cap, (expected.size() - position));
			// Копируем порцию тела в буфер источника
			std::memcpy(buffer, expected.data() + position, size);
			// Смещаем позицию чтения тела
			position += size;
			// Определяем достижение конца тела
			eof = (position >= expected.size());
			// Выводим размер отданной порции тела
			return static_cast <int64_t> (size);
		}));
		/**
		 * Источник на провод ничего не выдаёт: сообщение завершено отказом, и прокачка
		 * продвинуться не может. Признак незавершённой отправки обязан быть ложным -
		 * иначе документированный цикл дозагрузки крутился бы вхолостую, а это хуже
		 * тихого отказа: сетевой слой занимал бы процессор без всякого продвижения
		 */
		ASSERT_FALSE(sender->sourcePending());
		// Проверяем что возобновление прокачки тоже сообщает о невозможности продвинуться
		ASSERT_FALSE(sender->resumeSource());
		// Определяем позицию конца блока заголовков
		const size_t block = wire.find("\r\n\r\n");
		// Проверяем что блок заголовков на проводе завершён
		ASSERT_NE(block, std::string::npos) << wire;
		// Проверяем что за блоком заголовков на проводе нет некадрированных байт тела
		ASSERT_EQ((block + 4), wire.size()) << wire;
	}
	/**
	 * Проверяем ответ: тело кадрируется закрытием соединения
	 */
	{
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Собранные байты исходящего сообщения
		std::string wire;
		// Устанавливаем функцию обратного вызова записи исходящих байтов в сеть
		sender->on(parser_http_t::write_callback_t([&wire](const void * buffer, const size_t size) noexcept {
			// Собираем отданные сетевому слою байты
			wire.append(static_cast <const char *> (buffer), size);
		}));
		// Формируем контейнер заголовков ответа версии HTTP/1.0 без объявления размера тела
		headers_t response(std::make_unique <response_t> (version_t::HTTP1_0, static_cast <uint16_t> (200)));
		// Отправляем заголовки ответа (тело последует)
		sender->sendHeaders(response, false);
		// Проверяем что тело ответа принято к отправке целиком
		ASSERT_EQ(sender->sendData("hello", 5, true), 5u);
		// Определяем позицию конца блока заголовков
		const size_t block = wire.find("\r\n\r\n");
		// Проверяем что блок заголовков на проводе завершён
		ASSERT_NE(block, std::string::npos) << wire;
		// Проверяем что тело ушло сырыми байтами до закрытия соединения
		ASSERT_EQ(wire.substr(block + 4), "hello") << wire;
	}
}

/**
 * @brief Метод проверки границы превышения верхнего порога выходного буфера
 *
 * @details Верхний порог управляет обратным давлением, а не является жёсткой ёмкостью:
 *          до порога отмеряются байты тела, а разметка кадрирования chunked дописывается
 *          поверх отмеренного. Превышение обязано оставаться размером этой разметки -
 *          заголовок чанка и два CRLF - и не зависеть от размера тела, а также не
 *          накапливаться от вызова к вызову
 *
 */
TEST_F(ParserFixture, SendWaterMarkChunkedOvershootTest){
	// Устанавливаем верхний порог выходного буфера
	const size_t high = 4096;
	// Устанавливаем предел превышения порога: заголовок чанка и два CRLF
	const size_t tolerance = 16;
	/**
	 * Проверяем push-модель: тело подаётся методом отправки
	 */
	{
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Устанавливаем пороги выходного буфера
		sender->sendWaterMarks(high, (high / 4));
		// Формируем контейнер заголовков ответа с кадрированием chunked
		headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
		// Дописываем заголовок кодирования тела сообщения
		response.emplace("Transfer-Encoding", "chunked");
		// Отправляем заголовки ответа (тело последует)
		sender->sendHeaders(response, false);
		// Формируем тело заведомо большего размера, чем верхний порог
		const std::string body((16 * high), 'x');
		// Позиция выдачи тела сообщения
		size_t offset = 0;
		/**
		 * Подаём тело до отказа выходного буфера
		 */
		while(offset < body.size()){
			// Передаём очередную часть тела сообщения
			const size_t taken = sender->sendData((body.data() + offset), (body.size() - offset), false);
			// Если буфер заполнен - прекращаем подачу
			if(taken == 0)
				// Прекращаем подачу тела
				break;
			// Смещаем позицию выдачи тела
			offset += taken;
			// Проверяем что заполнение буфера не ушло за порог дальше размера разметки
			ASSERT_LE(sender->pending().size(), (high + tolerance)) << "принято байт тела: " << offset;
		}
		// Проверяем что буфер действительно наполнился до порога
		ASSERT_GT(sender->pending().size(), (high / 2));
	}
	/**
	 * Проверяем pull-модель: тело подаётся источником данных
	 */
	{
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Устанавливаем пороги выходного буфера
		sender->sendWaterMarks(high, (high / 4));
		// Формируем контейнер заголовков ответа с кадрированием chunked
		headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
		// Дописываем заголовок кодирования тела сообщения
		response.emplace("Transfer-Encoding", "chunked");
		// Отправляем заголовки ответа (тело последует)
		sender->sendHeaders(response, false);
		// Формируем тело заведомо большего размера, чем верхний порог
		const std::string body((16 * high), 'y');
		// Позиция чтения тела сообщения источником
		size_t position = 0;
		// Устанавливаем pull-источник данных тела сообщения
		sender->dataSource(parser_http_t::data_source_callback_t([&body, &position](const uint32_t, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
			// Определяем размер отдаваемой порции тела
			const size_t size = std::min(cap, (body.size() - position));
			// Копируем порцию тела в буфер источника
			std::memcpy(buffer, (body.data() + position), size);
			// Смещаем позицию чтения тела
			position += size;
			// Определяем достижение конца тела
			eof = (position >= body.size());
			// Выводим размер отданной порции тела
			return static_cast <int64_t> (size);
		}));
		// Проверяем что заполнение буфера не ушло за порог дальше размера разметки
		ASSERT_LE(sender->pending().size(), (high + tolerance));
		// Проверяем что буфер действительно наполнился до порога
		ASSERT_GT(sender->pending().size(), (high / 2));
		/**
		 * Гоняем цикл выборки и дозагрузки: в pull-модели буфер досыпается по мере
		 * выборки, и превышение обязано оставаться в тех же пределах на каждом круге.
		 * Однократного наполнения для этого мало - именно повторные круги показывают,
		 * накапливается превышение от порции к порции или нет
		 */
		size_t rounds = 0;
		/**
		 * Выбираем накопленные байты, пока источник их досыпает
		 */
		while(!sender->pending().empty()){
			// Выбираем часть накопленных байт, освобождая место под дозагрузку
			sender->consumePending(std::min(sender->pending().size(), (high / 4)));
			// Проверяем что заполнение буфера не ушло за порог дальше размера разметки
			ASSERT_LE(sender->pending().size(), (high + tolerance)) << "круг выборки: " << rounds;
			// Учитываем выполненный круг выборки
			++rounds;
			// Если тело источника исчерпано и буфер опустошён - прекращаем выборку
			if((position >= body.size()) && (sender->pending().size() <= (high / 4)))
				// Прекращаем выборку накопленных байт
				break;
		}
		// Проверяем что кругов выборки было достаточно для проверки накопления
		ASSERT_GT(rounds, 4u);
		// Проверяем что тело источника действительно было выдано целиком
		ASSERT_EQ(position, body.size());
	}
}

/**
 * @brief Метод проверки завершения исходящего сообщения объявленным нулевым размером тела
 *
 * @details Блок заголовков с Content-Length: 0 на проводе уже является законченным
 *          сообщением без тела, и состояние отправителя обязано этому соответствовать
 *          независимо от флага завершения. Иначе отправитель ждёт тела, которого по
 *          объявленному размеру быть не может, а следующее сообщение отбрасывается
 *          как поданное поверх незавершённого - соединение залипает
 *
 */
TEST_F(ParserFixture, SendZeroContentLengthFinishesTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Создаём объект парсера-приёмника ответа
	auto receiver = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
	receiver->method(method_t::GET);
	// Формируем контейнер заголовков ответа с объявленным нулевым размером тела
	headers_t first(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Объявляем нулевой размер тела ответа
	first.emplace("Content-Length", "0");
	// Отправляем заголовки ответа без флага завершения сообщения
	sender->sendHeaders(first, false);
	/**
	 * Отправляем следующее сообщение по тому же соединению: предыдущее завершено
	 * объявленным нулевым размером тела, и отправитель обязан его принять
	 */
	headers_t second(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Объявляем размер тела следующего ответа
	second.emplace("Content-Length", "5");
	// Отправляем заголовки следующего ответа
	sender->sendHeaders(second, false);
	// Проверяем что тело следующего ответа принято к отправке целиком
	ASSERT_EQ(sender->sendData("hello", 5, true), 5u);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что первое сообщение разобрано полностью
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело первого сообщения пустое
	ASSERT_TRUE(events.body.empty());
}

/**
 * @brief Метод проверки отказа собрать сообщение с неисправимым объявлением кодирования
 *
 * @details Если объявление транспортного кодирования уже содержит chunked, но не
 *          последним, дописать его нельзя: к телу оно применялось бы дважды, что
 *          запрещено RFC 9112 §6.1, а получатель отвергнет такой кадр. Изменить порядок
 *          кодирований библиотека тоже не вправе - ей неизвестно, какие из них вызывающая
 *          сторона к телу действительно применила. Сообщение не собирается вовсе
 *
 */
TEST_F(ParserFixture, SendUnfixableTransferEncodingTest){
	/**
	 * Проверяем отказ при неисправимом объявлении кодирования
	 */
	{
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Собранные байты исходящего сообщения
		std::string wire;
		// Устанавливаем функцию обратного вызова записи исходящих байтов в сеть
		sender->on(parser_http_t::write_callback_t([&wire](const void * buffer, const size_t size) noexcept {
			// Собираем отданные сетевому слою байты
			wire.append(static_cast <const char *> (buffer), size);
		}));
		// Формируем контейнер заголовков ответа с кодированием, где chunked не последний
		headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
		// Дописываем заголовок кодирования тела сообщения
		response.emplace("Transfer-Encoding", "chunked, gzip");
		// Отправляем заголовки ответа (тело последует)
		sender->sendHeaders(response, false);
		// Проверяем что на провод не ушло ничего
		ASSERT_TRUE(wire.empty()) << wire;
		// Проверяем что тело к отправке не принято - заголовки не отправлялись
		ASSERT_EQ(sender->sendData("hello", 5, true), 0u);
	}
	/**
	 * Проверяем отказ и при завершении сообщения заголовками
	 *
	 * Кадрирование тела в этом случае не выбирается вовсе, но заголовок уходит
	 * на провод так же - и получатель отвергнет его так же
	 */
	{
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Собранные байты исходящего сообщения
		std::string wire;
		// Устанавливаем функцию обратного вызова записи исходящих байтов в сеть
		sender->on(parser_http_t::write_callback_t([&wire](const void * buffer, const size_t size) noexcept {
			// Собираем отданные сетевому слою байты
			wire.append(static_cast <const char *> (buffer), size);
		}));
		// Формируем контейнер заголовков ответа с кодированием, где chunked не последний
		headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
		// Дописываем заголовок кодирования тела сообщения
		response.emplace("Transfer-Encoding", "chunked, gzip");
		// Отправляем заголовки ответа с завершением сообщения
		sender->sendHeaders(response, true);
		// Проверяем что на провод не ушло ничего
		ASSERT_TRUE(wire.empty()) << wire;
	}
	/**
	 * Проверяем что вычищенный из блока заголовок отказа не вызывает
	 *
	 * При конфликте с Content-Length объявление кодирования снимается с провода,
	 * и его неисправимость получателю уже не видна - отказывать не в чем
	 */
	{
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Собранные байты исходящего сообщения
		std::string wire;
		// Устанавливаем функцию обратного вызова записи исходящих байтов в сеть
		sender->on(parser_http_t::write_callback_t([&wire](const void * buffer, const size_t size) noexcept {
			// Собираем отданные сетевому слою байты
			wire.append(static_cast <const char *> (buffer), size);
		}));
		// Формируем контейнер заголовков ответа с конфликтующим кадрированием
		headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
		// Объявляем размер тела ответа
		response.emplace("Content-Length", "5");
		// Дописываем конфликтующий заголовок кодирования тела сообщения
		response.emplace("Transfer-Encoding", "chunked, gzip");
		// Отправляем заголовки ответа (тело последует)
		sender->sendHeaders(response, false);
		// Проверяем что тело принято к отправке целиком
		ASSERT_EQ(sender->sendData("hello", 5, true), 5u);
		// Проверяем что объявление кодирования на провод не ушло
		ASSERT_EQ(wire.find("Transfer-Encoding"), std::string::npos) << wire;
		// Проверяем что сообщение собрано с кадрированием по объявленному размеру тела
		ASSERT_NE(wire.find("Content-Length: 5"), std::string::npos) << wire;
	}
	/**
	 * Проверяем что исправимое объявление по-прежнему дополняется
	 *
	 * Кодирование без chunked дополняется отдельным заголовком: значения нескольких
	 * заголовков склеиваются по порядку следования, и chunked оказывается последним
	 */
	{
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Создаём объект парсера-приёмника ответа
		auto receiver = this->make(direct_t::RESPONSE);
		// Создаём объект сборщика событий парсера-приёмника
		events_t events;
		// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
		this->attach(* receiver, events);
		// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
		receiver->method(method_t::GET);
		// Формируем контейнер заголовков ответа с кодированием без chunked
		headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
		// Дописываем заголовок кодирования тела сообщения
		response.emplace("Transfer-Encoding", "gzip");
		// Отправляем заголовки ответа (тело последует)
		sender->sendHeaders(response, false);
		// Отправляем тело ответа с завершением сообщения
		ASSERT_EQ(sender->sendData("hello", 5, true), 5u);
		// Перекачиваем исходящие байты отправителя в принимающий парсер
		::drain(* sender, * receiver);
		// Проверяем что собранное сообщение разбирается собственным приёмником
		ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
		// Проверяем что тело передано без искажений
		ASSERT_EQ(events.body, "hello");
	}
}
/**
 * @brief Метод проверки отказа собрать сообщение с непригодными полями
 *
 * @details Название поля обязано быть токеном, значение - состоять только из
 *          HTAB / SP / VCHAR / obs-text (RFC 9110 §5.1, §5.5). Управляющий символ
 *          внутри значения расщепляет собираемое сообщение: получатель прочитал бы
 *          дописанное вызывающей стороной как отдельное поле либо как отдельное
 *          сообщение. Непригодное поле отвергает сообщение целиком - вычистить его
 *          означало бы молча изменить смысл того, что просили отправить
 *
 */
TEST_F(ParserFixture, SendInjectedFieldTest){
	/**
	 * @brief Функция сборки запроса с заданным полем
	 *
	 * @param name  название поля
	 * @param value значение поля
	 * @return      собранные байты исходящего сообщения
	 *
	 */
	auto build = [this](const std::string & name, const std::string & value) noexcept -> std::string {
		// Создаём объект парсера-отправителя запроса
		auto sender = this->make(direct_t::REQUEST);
		// Формируем контейнер заголовков запроса с провайдером
		headers_t request(std::make_unique <request_t> (version_t::HTTP1_1, method_t::GET, std::string("/")));
		// Дописываем обязательный для запроса HTTP/1.1 заголовок Host
		request.emplace("Host", "example.com");
		// Дописываем проверяемое поле
		request.emplace(name, value);
		// Отправляем заголовки запроса с завершением сообщения
		sender->sendHeaders(request, true);
		// Выводим собранные байты исходящего сообщения
		return std::string(sender->pending());
	};
	// Проверяем что перевод строки внутри значения отвергает сообщение
	EXPECT_TRUE(build("X-Bad", "va\r\nX-Injected: yes").empty());
	// Проверяем что одиночный возврат каретки внутри значения отвергает сообщение
	EXPECT_TRUE(build("X-Bad", "va\rlue").empty());
	// Проверяем что одиночный перевод строки внутри значения отвергает сообщение
	EXPECT_TRUE(build("X-Bad", "va\nlue").empty());
	// Проверяем что нулевой символ внутри значения отвергает сообщение
	EXPECT_TRUE(build("X-Bad", std::string("va\0lue", 6)).empty());
	// Проверяем что управляющий символ внутри значения отвергает сообщение
	EXPECT_TRUE(build("X-Bad", "va\x01lue").empty());
	// Проверяем что пробел внутри названия отвергает сообщение
	EXPECT_TRUE(build("X Bad", "value").empty());
	// Проверяем что перевод строки внутри названия отвергает сообщение
	EXPECT_TRUE(build("X-Bad\r\nY", "value").empty());
	// Проверяем что двоеточие внутри названия отвергает сообщение
	EXPECT_TRUE(build("X:Bad", "value").empty());
	/**
	 * Проверяем что законное поле по-прежнему уходит на провод
	 *
	 * Грамматика поля допускает пробельные символы по краям значения
	 * (field-line = field-name ":" OWS field-value OWS), и отвергать их означало бы
	 * ломать законный трафик
	 */
	EXPECT_NE(build("X-Pad", "  value  ").find("X-Pad:"), std::string::npos);
	// Проверяем что символ obs-text внутри значения сообщение не отвергает
	EXPECT_NE(build("X-Obs", "va\xC3\xA9lue").find("X-Obs:"), std::string::npos);
}
/**
 * @brief Метод проверки отказа собрать сообщение с непригодной стартовой строкой
 *
 * @details Цель запроса не содержит пробелов и управляющих символов (RFC 9112 §3.2),
 *          код состояния записывается тремя цифрами, а пояснение к нему собирается
 *          из того же набора символов, что и значение поля (RFC 9112 §4). Непригодная
 *          стартовая строка отвергает сообщение: заменить её нечем, а отправленное
 *          получатель прочитал бы как два разных сообщения
 *
 */
TEST_F(ParserFixture, SendInjectedStartLineTest){
	/**
	 * @brief Функция сборки запроса с заданной целью
	 *
	 * @param target цель запроса
	 * @return       собранные байты исходящего сообщения
	 *
	 */
	auto request = [this](const std::string & target) noexcept -> std::string {
		// Создаём объект парсера-отправителя запроса
		auto sender = this->make(direct_t::REQUEST);
		// Формируем контейнер заголовков запроса с провайдером
		headers_t block(std::make_unique <request_t> (version_t::HTTP1_1, method_t::GET, target));
		// Дописываем обязательный для запроса HTTP/1.1 заголовок Host
		block.emplace("Host", "example.com");
		// Отправляем заголовки запроса с завершением сообщения
		sender->sendHeaders(block, true);
		// Выводим собранные байты исходящего сообщения
		return std::string(sender->pending());
	};
	/**
	 * @brief Функция сборки ответа с заданным кодом состояния и пояснением к нему
	 *
	 * @param code    код состояния ответа
	 * @param message пояснение к коду состояния
	 * @return        собранные байты исходящего сообщения
	 *
	 */
	auto response = [this](const uint16_t code, const std::string & message) noexcept -> std::string {
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Формируем объект провайдера ответа сервера
		auto provider = std::make_unique <response_t> (version_t::HTTP1_1, code);
		// Устанавливаем пояснение к коду состояния
		provider->message = message;
		// Формируем контейнер заголовков ответа с провайдером
		headers_t block(std::move(provider));
		// Объявляем нулевой размер тела ответа
		block.emplace("Content-Length", "0");
		// Отправляем заголовки ответа с завершением сообщения
		sender->sendHeaders(block, true);
		// Выводим собранные байты исходящего сообщения
		return std::string(sender->pending());
	};
	// Проверяем что пробел внутри цели запроса отвергает сообщение
	EXPECT_TRUE(request("/a b").empty());
	// Проверяем что перевод строки внутри цели запроса отвергает сообщение
	EXPECT_TRUE(request("/a HTTP/1.1\r\nX-Injected: yes\r\n\r\nGET /b").empty());
	// Проверяем что горизонтальная табуляция внутри цели запроса отвергает сообщение
	EXPECT_TRUE(request("/a\tb").empty());
	// Проверяем что пустая цель запроса отвергает сообщение
	EXPECT_TRUE(request("").empty());
	// Проверяем что законная цель запроса по-прежнему уходит на провод
	EXPECT_NE(request("/a?b=c&d=e").find("GET /a?b=c&d=e HTTP/1.1\r\n"), std::string::npos);
	/**
	 * @brief Функция сборки запроса с заданным методом
	 *
	 * @param method   метод запроса
	 * @param spelling оригинальное написание метода (только для method_t::UNKNOWN)
	 * @return         собранные байты исходящего сообщения
	 *
	 */
	auto method = [this](const method_t method, const std::string & spelling) noexcept -> std::string {
		// Создаём объект парсера-отправителя запроса
		auto sender = this->make(direct_t::REQUEST);
		// Формируем объект провайдера запроса клиента
		auto provider = std::make_unique <request_t> (version_t::HTTP1_1, method, std::string("/"));
		// Устанавливаем оригинальное написание метода запроса
		provider->methodName = spelling;
		// Формируем контейнер заголовков запроса с провайдером
		headers_t block(std::move(provider));
		// Дописываем обязательный для запроса HTTP/1.1 заголовок Host
		block.emplace("Host", "example.com");
		// Отправляем заголовки запроса с завершением сообщения
		sender->sendHeaders(block, true);
		// Выводим собранные байты исходящего сообщения
		return std::string(sender->pending());
	};
	// Проверяем что неустановленный метод запроса отвергает сообщение
	EXPECT_TRUE(method(method_t::NONE, "").empty());
	// Проверяем что пробел внутри написания метода отвергает сообщение
	EXPECT_TRUE(method(method_t::UNKNOWN, "BAD METHOD").empty());
	// Проверяем что перевод строки внутри написания метода отвергает сообщение
	EXPECT_TRUE(method(method_t::UNKNOWN, "A\r\nX-Injected: yes").empty());
	// Проверяем что пустое написание нераспознанного метода отвергает сообщение
	EXPECT_TRUE(method(method_t::UNKNOWN, "").empty());
	/**
	 * Проверяем что нераспознанный метод с законным написанием уходит на провод
	 *
	 * Оригинальное написание существует ради прозрачного проксирования экзотических
	 * методов, и стартовая строка обязана его нести
	 */
	EXPECT_EQ(method(method_t::UNKNOWN, "PROPFIND").substr(0, 21), "PROPFIND / HTTP/1.1\r\n");
	// Проверяем что метод WebDAV из перечисления также уходит на провод
	EXPECT_EQ(method(method_t::LOCK, "").substr(0, 17), "LOCK / HTTP/1.1\r\n");
	// Проверяем что перевод строки внутри пояснения отвергает сообщение
	EXPECT_TRUE(response(200, "OK\r\nX-Injected: yes").empty());
	// Проверяем что одиночный возврат каретки внутри пояснения отвергает сообщение
	EXPECT_TRUE(response(200, "O\rK").empty());
	// Проверяем что код состояния короче трёх цифр отвергает сообщение
	EXPECT_TRUE(response(7, "Weird").empty());
	// Проверяем что код состояния длиннее трёх цифр отвергает сообщение
	EXPECT_TRUE(response(1000, "Weird").empty());
	// Проверяем что нестандартный трёхзначный код состояния по-прежнему уходит на провод
	EXPECT_NE(response(599, "").find("HTTP/1.1 599 "), std::string::npos);
	// Проверяем что законное пояснение по-прежнему уходит на провод
	EXPECT_NE(response(200, "All Good").find("HTTP/1.1 200 All Good\r\n"), std::string::npos);
}
/**
 * @brief Метод проверки обязательного заголовка Host в исходящем запросе
 *
 * @details Запрос HTTP/1.1 обязан нести заголовок Host (RFC 9110 §7.2), а сервер
 *          обязан отвергнуть запрос без него кодом [400 Bad Request]. Собирать
 *          сообщение, которое любой соответствующий стандарту получатель отвергнет,
 *          незачем - в отличие от симметричной проверки на приёме, здесь послабления
 *          не предусмотрено. В HTTP/1.0 заголовка Host не существовало, и его
 *          отсутствие ошибкой не является
 *
 */
TEST_F(ParserFixture, SendRequestHostRequirementTest){
	/**
	 * @brief Функция сборки запроса заданной версии с заданным заголовком Host
	 *
	 * @param version версия протокола запроса
	 * @param host    значение заголовка Host (пустое - заголовок не дописывается)
	 * @return        собранные байты исходящего сообщения
	 *
	 */
	auto build = [this](const version_t version, const std::string & host) noexcept -> std::string {
		// Создаём объект парсера-отправителя запроса
		auto sender = this->make(direct_t::REQUEST);
		// Формируем контейнер заголовков запроса с провайдером
		headers_t request(std::make_unique <request_t> (version, method_t::GET, std::string("/")));
		// Если заголовок Host задан - дописываем его в контейнер
		if(!host.empty())
			// Дописываем заголовок Host
			request.emplace("Host", host);
		// Отправляем заголовки запроса с завершением сообщения
		sender->sendHeaders(request, true);
		// Выводим собранные байты исходящего сообщения
		return std::string(sender->pending());
	};
	// Проверяем что запрос HTTP/1.1 без заголовка Host не собирается
	EXPECT_TRUE(build(version_t::HTTP1_1, "").empty());
	// Проверяем что запрос HTTP/1.1 с заголовком Host уходит на провод
	EXPECT_NE(build(version_t::HTTP1_1, "example.com").find("Host: example.com"), std::string::npos);
	// Проверяем что запрос HTTP/1.1 с портом в заголовке Host уходит на провод
	EXPECT_NE(build(version_t::HTTP1_1, "example.com:8080").find("Host: example.com:8080"), std::string::npos);
	/**
	 * Проверяем что пробел внутри значения заголовка Host отвергает сообщение
	 *
	 * Проверка повторяет ту, что выполняется на приёме: собранное сообщение обязано
	 * быть разбираемым собственным приёмником
	 */
	EXPECT_TRUE(build(version_t::HTTP1_1, "example.com foo").empty());
	// Проверяем что запрос HTTP/1.0 без заголовка Host уходит на провод
	EXPECT_NE(build(version_t::HTTP1_0, "").find("GET / HTTP/1.0\r\n"), std::string::npos);
	/**
	 * Проверяем что повторный заголовок Host отвергает сообщение
	 *
	 * Приёмник отвергает повтор безусловно: звенья цепочки, разошедшиеся в выборе
	 * действующего значения, - классический вектор подмены адресата
	 */
	{
		// Создаём объект парсера-отправителя запроса
		auto sender = this->make(direct_t::REQUEST);
		// Формируем контейнер заголовков запроса с провайдером
		headers_t request(std::make_unique <request_t> (version_t::HTTP1_1, method_t::GET, std::string("/")));
		// Дописываем первый заголовок Host, сохраняя одноимённые
		request.emplace("Host", "example.com", headers_t::mode_t::APPEND);
		// Дописываем второй заголовок Host, сохраняя одноимённые
		request.emplace("Host", "evil.example", headers_t::mode_t::APPEND);
		// Отправляем заголовки запроса с завершением сообщения
		sender->sendHeaders(request, true);
		// Проверяем что сообщение с повторным заголовком Host не собирается
		EXPECT_TRUE(sender->pending().empty());
	}
}
/**
 * @brief Метод проверки ответа, который не может нести тела
 *
 * @details Ответ на запрос HEAD и любой ответ с кодом 1xx, [204 No Content] либо
 *          [304 Not Modified] заканчивается первой пустой строкой после блока
 *          заголовков независимо от присутствующих в нём полей (RFC 9112 §6.3 п.1):
 *          выданные следом байты получатель прочитает как начало следующего ответа.
 *          Ответы 1xx и 204 не несут и объявлений кадрирования (§6.1, §6.2), а
 *          ответу на HEAD и ответу 304 оба заголовка разрешены - они описывают тело,
 *          которое было бы отправлено в ответ на такой же запрос GET
 *
 */
TEST_F(ParserFixture, SendBodilessResponseTest){
	/**
	 * @brief Функция сборки ответа на заданный метод с заданным кадрированием и телом
	 *
	 * @param method   метод запроса, которому соответствует ответ
	 * @param code     код состояния ответа
	 * @param name     название заголовка кадрирования
	 * @param value    значение заголовка кадрирования
	 * @param accepted ожидаемое число принятых к отправке байт тела
	 * @return         собранные байты исходящего сообщения
	 *
	 */
	auto build = [this](const method_t method, const uint16_t code, const std::string & name, const std::string & value, const size_t accepted) noexcept -> std::string {
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Устанавливаем метод запроса, которому соответствует собираемый ответ
		sender->method(method);
		// Формируем контейнер заголовков ответа с провайдером
		headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, code));
		// Дописываем заголовок кадрирования тела
		response.emplace(name, value);
		// Отправляем заголовки ответа (тело последует)
		sender->sendHeaders(response, false);
		// Проверяем что тело принимается к отправке в ожидаемом объёме
		EXPECT_EQ(sender->sendData("hello", 5, true), accepted);
		// Выводим собранные байты исходящего сообщения
		return std::string(sender->pending());
	};
	// Проверяем что ответ 1xx собирается без объявления размера тела и без самого тела
	EXPECT_EQ(build(method_t::GET, 100, "Content-Length", "5", 0u), "HTTP/1.1 100 Continue\r\n\r\n");
	// Проверяем что промежуточный ответ 102 также собирается без тела
	EXPECT_EQ(build(method_t::GET, 102, "Content-Length", "5", 0u), "HTTP/1.1 102 Processing\r\n\r\n");
	// Проверяем что ответ 1xx собирается без объявления кодирования тела
	EXPECT_EQ(build(method_t::GET, 100, "Transfer-Encoding", "chunked", 0u), "HTTP/1.1 100 Continue\r\n\r\n");
	// Проверяем что нулевой размер тела в ответе 204 также снимается с провода
	EXPECT_EQ(build(method_t::GET, 204, "Content-Length", "0", 0u), "HTTP/1.1 204 No Content\r\n\r\n");
	// Проверяем что ответ 204 собирается без объявления кодирования тела
	EXPECT_EQ(build(method_t::GET, 204, "Transfer-Encoding", "chunked", 0u), "HTTP/1.1 204 No Content\r\n\r\n");
	/**
	 * Проверяем что ответ 304 сохраняет объявление размера тела, но тела не несёт
	 *
	 * Заголовок описывает размер тела, которое было бы отправлено в ответ на такой же
	 * запрос GET, и отправлять его разрешено - запрещено отправлять само тело
	 */
	EXPECT_EQ(build(method_t::GET, 304, "Content-Length", "5", 0u), "HTTP/1.1 304 Not Modified\r\nContent-Length: 5\r\n\r\n");
	// Проверяем что ответ 304 сохраняет объявление кодирования тела, но тела не несёт
	EXPECT_EQ(build(method_t::GET, 304, "Transfer-Encoding", "chunked", 0u), "HTTP/1.1 304 Not Modified\r\nTransfer-Encoding: chunked\r\n\r\n");
	// Проверяем что ответ на запрос HEAD сохраняет объявление размера тела, но тела не несёт
	EXPECT_EQ(build(method_t::HEAD, 200, "Content-Length", "5", 0u), "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\n");
	// Проверяем что ответ на запрос HEAD сохраняет объявление кодирования тела, но тела не несёт
	EXPECT_EQ(build(method_t::HEAD, 200, "Transfer-Encoding", "chunked", 0u), "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n");
	// Проверяем что обычный ответ на запрос GET тело по-прежнему несёт
	EXPECT_EQ(build(method_t::GET, 200, "Content-Length", "5", 5u), "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello");
}
/**
 * @brief Метод проверки ответа, передающего соединение другому протоколу
 *
 * @details Ответ [101 Switching Protocols] переключает протокол, а успешный ответ на
 *          запрос CONNECT открывает туннель - и то и другое вступает в силу сразу за
 *          пустой строкой, завершающей блок заголовков (RFC 9110 §15.2.2,
 *          RFC 9112 §6.3 п.2). Заголовки Content-Length и Transfer-Encoding в таком
 *          ответе отправлять запрещено (RFC 9112 §6.1, §6.2), а байты за блоком
 *          заголовков принадлежат уже новому протоколу и кадрированию не подлежат.
 *          Приёмник трактует оба ответа одинаково, и сборка обязана этому
 *          соответствовать. Неуспешный ответ на CONNECT остаётся обычным ответом
 *
 */
TEST_F(ParserFixture, SendProtocolSwitchResponseTest){
	/**
	 * @brief Функция сборки ответа на запрос CONNECT
	 *
	 * @param code  код состояния ответа
	 * @param name  название заголовка кадрирования
	 * @param value значение заголовка кадрирования
	 * @return      собранные байты исходящего сообщения
	 *
	 */
	auto build = [this](const method_t method, const uint16_t code, const std::string & name, const std::string & value) noexcept -> std::string {
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Устанавливаем метод запроса, которому соответствует собираемый ответ
		sender->method(method);
		// Формируем контейнер заголовков ответа с провайдером
		headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, code));
		// Дописываем заголовок кадрирования тела
		response.emplace(name, value);
		// Отправляем заголовки ответа (содержимое туннеля последует)
		sender->sendHeaders(response, false);
		// Передаём содержимое туннеля
		sender->sendData("hello", 5, false);
		// Выводим собранные байты исходящего сообщения
		return std::string(sender->pending());
	};
	// Проверяем что успешный ответ на CONNECT снимает объявление размера тела, а содержимое туннеля идёт без кадрирования
	EXPECT_EQ(build(method_t::CONNECT, 200, "Content-Length", "5"), "HTTP/1.1 200 OK\r\n\r\nhello");
	// Проверяем что успешный ответ на CONNECT снимает и объявление кодирования тела
	EXPECT_EQ(build(method_t::CONNECT, 200, "Transfer-Encoding", "chunked"), "HTTP/1.1 200 OK\r\n\r\nhello");
	// Проверяем что неуспешный ответ на CONNECT остаётся обычным ответом с кадрированным телом
	EXPECT_EQ(build(method_t::CONNECT, 407, "Content-Length", "5"), "HTTP/1.1 407 Proxy Authentication Required\r\nContent-Length: 5\r\n\r\nhello");
	/**
	 * Проверяем что ответ 101 пропускает поток переключённого протокола без кадрирования
	 *
	 * Приёмник оставляет байты за блоком заголовков переключённому протоколу, и
	 * отбрасывать их на сборке означало бы терять каждый кадр нового протокола
	 */
	EXPECT_EQ(build(method_t::GET, 101, "Upgrade", "websocket"), "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n\r\nhello");
	// Проверяем что ответ 101 снимает объявление размера тела, запрещённое в ответах 1xx
	EXPECT_EQ(build(method_t::GET, 101, "Content-Length", "5"), "HTTP/1.1 101 Switching Protocols\r\n\r\nhello");
	// Проверяем что ответ 101 снимает и объявление кодирования тела
	EXPECT_EQ(build(method_t::GET, 101, "Transfer-Encoding", "chunked"), "HTTP/1.1 101 Switching Protocols\r\n\r\nhello");
}
/**
 * @brief Метод проверки отказа собрать сообщение с параметрами у кодирования chunked
 *
 * @details Кодирование chunked параметров не определяет, и RFC 9112 §7.1 предписывает
 *          считать их присутствие ошибкой. Собственный приёмник такое объявление
 *          отвергает, поэтому выдать его на провод означало бы собрать кадр,
 *          отвергаемый обеими сторонами. Параметры у прочих кодирований, напротив,
 *          законны и объявление не портят
 *
 */
TEST_F(ParserFixture, SendChunkedWithParametersTest){
	/**
	 * @brief Функция сборки ответа с заданным объявлением кодирования
	 *
	 * @param value значение заголовка транспортного кодирования
	 * @return      собранные байты исходящего сообщения
	 *
	 */
	auto build = [this](const std::string & value) noexcept -> std::string {
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Формируем контейнер заголовков ответа с провайдером
		headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
		// Дописываем заголовок кодирования тела сообщения
		response.emplace("Transfer-Encoding", value);
		// Отправляем заголовки ответа (тело последует)
		sender->sendHeaders(response, false);
		// Передаём тело ответа с завершением сообщения
		sender->sendData("hello", 5, true);
		// Выводим собранные байты исходящего сообщения
		return std::string(sender->pending());
	};
	// Проверяем что параметры у кадрирующего кодирования отвергают сообщение
	EXPECT_TRUE(build("chunked;foo=bar").empty());
	// Проверяем что параметры у кадрирующего кодирования отвергают сообщение и в списке
	EXPECT_TRUE(build("gzip, chunked;foo=bar").empty());
	// Проверяем что параметры у прочих кодирований объявление не портят
	EXPECT_FALSE(build("gzip;q=1, chunked").empty());
	// Проверяем что голое кадрирующее кодирование по-прежнему принимается
	EXPECT_FALSE(build("chunked").empty());
	/**
	 * Проверяем что собранное объявление разбирается собственным приёмником
	 *
	 * Именно это свойство проверка и защищает: выданное на провод обязано быть
	 * принято тем же кодом, что его разбирает
	 */
	{
		// Создаём объект парсера-приёмника ответа
		auto receiver = this->make(direct_t::RESPONSE);
		// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
		receiver->method(method_t::GET);
		// Получаем собранные байты исходящего сообщения
		const std::string wire = build("gzip;q=1, chunked");
		// Разбираем собранное сообщение собственным приёмником
		receiver->parse(wire.data(), wire.size());
		// Проверяем что собранное сообщение разобрано полностью
		EXPECT_EQ(receiver->status(), parser_t::status_t::COMPLETE) << receiver->errorName();
	}
}
/**
 * @brief Метод проверки автоматически формируемых заголовков
 *
 * @details Контейнер умеет дописывать недостающие заголовки сам: Date, Server и
 *          X-Powered-By ответу сервера, User-Agent запросу клиента. Их значения
 *          обязаны проходить проверку пригодности наравне с заголовками вызывающей
 *          стороны - Server, X-Powered-By и User-Agent собираются из задаваемой
 *          пользователем идентификации сервиса, и управляющий символ в её названии
 *          дописал бы получателю произвольное поле в каждом собранном сообщении
 *
 */
TEST_F(ParserFixture, SendDefaultHeadersTest){
	/**
	 * Проверяем что автоматически сформированные заголовки ответа уходят на провод
	 */
	{
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Формируем контейнер заголовков ответа с провайдером
		headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
		// Объявляем нулевой размер тела ответа
		response.emplace("Content-Length", "0");
		// Проверяем что недостающие заголовки ответа дописаны
		ASSERT_TRUE(response.addDefaultHeaders());
		// Отправляем заголовки ответа с завершением сообщения
		sender->sendHeaders(response, true);
		// Получаем собранные байты исходящего сообщения
		const std::string wire{sender->pending()};
		// Проверяем что заголовок даты ушёл на провод
		ASSERT_NE(wire.find("\r\nDate: "), std::string::npos) << wire;
		// Проверяем что заголовок идентификации сервера ушёл на провод
		ASSERT_NE(wire.find("\r\nServer: "), std::string::npos) << wire;
	}
	/**
	 * Проверяем что автоматически сформированные заголовки запроса уходят на провод
	 */
	{
		// Создаём объект парсера-отправителя запроса
		auto sender = this->make(direct_t::REQUEST);
		// Формируем контейнер заголовков запроса с провайдером
		headers_t request(std::make_unique <request_t> (version_t::HTTP1_1, method_t::GET, std::string("/")));
		// Дописываем обязательный для запроса HTTP/1.1 заголовок Host
		request.emplace("Host", "example.com");
		// Проверяем что недостающие заголовки запроса дописаны
		ASSERT_TRUE(request.addDefaultHeaders());
		// Отправляем заголовки запроса с завершением сообщения
		sender->sendHeaders(request, true);
		// Проверяем что заголовок идентификации клиента ушёл на провод
		ASSERT_NE(std::string(sender->pending()).find("\r\nUser-Agent: "), std::string::npos);
	}
	/**
	 * Проверяем что перевод строки внутри идентификации сервиса на провод не попадает
	 *
	 * Идентификация задаётся пользователем и попадает сразу в три автоматически
	 * формируемых заголовка: без проверки она дописывала бы получателю произвольное
	 * поле в каждом собранном сообщении. Непригодная составляющая отвергается в точке
	 * входа данных в контейнер, поэтому сообщение собирается - но с прежней
	 * идентификацией, а не с подставленной
	 */
	{
		// Создаём объект парсера-отправителя ответа
		auto sender = this->make(direct_t::RESPONSE);
		// Формируем контейнер заголовков ответа с провайдером
		headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
		// Устанавливаем идентификацию сервиса с переводом строки внутри названия
		response.ident("AWH\r\nX-Injected: yes", "1.0", "https://anyks.com");
		// Объявляем нулевой размер тела ответа
		response.emplace("Content-Length", "0");
		// Дописываем недостающие заголовки ответа
		response.addDefaultHeaders();
		// Отправляем заголовки ответа с завершением сообщения
		sender->sendHeaders(response, true);
		// Получаем собранные байты исходящего сообщения
		const std::string wire{sender->pending()};
		// Проверяем что сообщение собрано
		ASSERT_FALSE(wire.empty());
		// Проверяем что подставленное поле на провод не попало
		ASSERT_EQ(wire.find("X-Injected"), std::string::npos) << wire;
	}
}
/**
 * @brief Метод проверки отказа отправить непригодные трейлеры
 *
 * @details Блок трейлеров с непригодным полем отбрасывается целиком, но тело всё
 *          равно завершается нулевым чанком: тело уже ушло на провод, и без него
 *          получатель ждал бы продолжения до закрытия соединения. Трейлеры же
 *          необязательны - получатель вправе не понимать их вовсе (RFC 9110 §6.5),
 *          и сообщение без них остаётся полноценным
 *
 */
TEST_F(ParserFixture, SendInjectedTrailersTest){
	// Создаём объект парсера-отправителя ответа
	auto sender = this->make(direct_t::RESPONSE);
	// Создаём объект парсера-приёмника ответа
	auto receiver = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера-приёмника
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера-приёмника
	this->attach(* receiver, events);
	// Устанавливаем метод запроса, которому соответствует ожидаемый ответ
	receiver->method(method_t::GET);
	// Формируем контейнер заголовков ответа с провайдером
	headers_t response(std::make_unique <response_t> (version_t::HTTP1_1, static_cast <uint16_t> (200)));
	// Дописываем заголовок кодирования тела сообщения
	response.emplace("Transfer-Encoding", "chunked");
	// Отправляем заголовки ответа (тело последует)
	sender->sendHeaders(response, false);
	// Отправляем тело ответа без завершения сообщения
	ASSERT_EQ(sender->sendData("hello", 5, false), 5u);
	// Формируем блок трейлеров с непригодным значением поля
	headers_t trailers;
	// Дописываем поле с переводом строки внутри значения
	trailers.emplace("X-Checksum", "abc\r\nX-Injected: yes");
	// Отправляем блок трейлеров
	sender->sendHeaders(trailers, true);
	// Перекачиваем исходящие байты отправителя в принимающий парсер
	::drain(* sender, * receiver);
	// Проверяем что собранное сообщение разбирается собственным приёмником
	ASSERT_EQ(receiver->status(), parser_t::status_t::COMPLETE);
	// Проверяем что тело передано без искажений
	ASSERT_EQ(events.body, "hello");
	// Проверяем что блок трейлеров на провод не ушёл вовсе
	ASSERT_TRUE(events.trailers.empty());
	/**
	 * Выполняем перебор всех разобранных приёмником трейлеров
	 */
	for(const auto & trailer : events.trailers){
		// Проверяем что дописанное вызывающей стороной поле на провод не ушло
		ASSERT_NE(trailer.first, "X-Injected");
		// Проверяем что и само непригодное поле на провод не ушло
		ASSERT_NE(trailer.first, "X-Checksum");
	}
}

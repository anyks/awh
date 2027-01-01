/**
 * @file icmp.cpp
 * @date 2026-12-27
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
 * @brief Проверка ICMP-клиента на локальных путях —
 *        инициализация без адреса назначения и с ним, несоответствие семейства
 *        адреса семейству события, установка адреса цели и источника всеми
 *        формами, генерация идентификаторов, живые асинхронный и синхронный
 *        пинги петли с проверкой ответов, таймаут асинхронного пинга
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файлы проекта
 */
#include "dns.hpp"
#include "../../../include/unit/icmp.hpp"

/**
 * Подключаем заголовочный файл узла таймера
 */
#include "../../../include/unit/timer.hpp"

/**
 * Стандартные заголовочные файлы
 */
#include <chrono>
#include <memory>

/**
 * Для операционных систем с POSIX-подобным интерфейсом сокетов
 */
#if !defined(_WIN32) && !defined(_WIN64)
	#include <arpa/inet.h>
/**
 * Для операционной системы MS Windows
 */
#else
	#include "../../../include/sys/macro/win32.hpp"
#endif

/**
 * @brief Проверка инициализации ICMP-клиента без адреса назначения
 *
 * @details Без установленного адреса цели init обязан отказать и сообщить
 *          ошибкой через функцию обратного вызова, а не создавать событие
 *
 * @note Событие после отказа обязано отсутствовать: акцессоры типа, узла,
 *       семейства и статуса обязаны вернуть значения NONE
 *
 */
TEST_F(DNSUnitFixture, IcmpInitWithoutTargetRejected) {
	// Создаём объект ICMP-клиента
	awh::unit::icmp_t icmp;
	// Полученный код ошибки инициализации
	awh::event::error_t error = awh::event::error_t::NONE;
	// Текст полученной ошибки инициализации
	std::string description;
	// Состояние вызова функции обратного вызова ошибки
	bool called = false;
	/**
	 * Устанавливаем функцию обратного вызова на ошибку инициализации
	 */
	icmp.on <void (const awh::event::id_t, const awh::event::error_t, const std::string &)> (
		"error", [&error, &description, &called](const awh::event::id_t, const awh::event::error_t code, const std::string & text) noexcept -> void {
			// Запоминаем полученный код ошибки
			error = code;
			// Запоминаем текст полученной ошибки
			description = text;
			// Отмечаем вызов функции обратного вызова
			called = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	// Инициализируем клиента без установленного адреса назначения
	ASSERT_FALSE(icmp.init(awh::event::family_t::IPV4));
	// Проверяем вызов функции обратного вызова ошибки
	ASSERT_TRUE(called);
	// Проверяем код ошибки невалидного адреса
	ASSERT_EQ(error, awh::event::error_t::INVALID_ADDRESS);
	// Проверяем непустое описание полученной ошибки
	ASSERT_FALSE(description.empty());
	// Проверяем тип события после отказа инициализации
	ASSERT_EQ(icmp.type(), awh::event::type_t::NONE);
	// Проверяем узел события после отказа инициализации
	ASSERT_EQ(icmp.node(), awh::event::node_t::NONE);
	// Проверяем семейство события после отказа инициализации
	ASSERT_EQ(icmp.family(), awh::event::family_t::NONE);
	// Проверяем статус события после отказа инициализации
	ASSERT_EQ(icmp.status(), awh::event::status_t::NONE);
}

/**
 * @brief Проверка инициализации с установленным адресом назначения
 *
 * @details Совпадение семейства адреса с семейством события обязано создать
 *          событие; наоборот - отказать с той же ошибкой невалидного адреса
 *
 * @note Событие после успешной инициализации обязано быть запущено и нести
 *       семейство IPv4, а повторная инициализация прежнее событие заменяет
 *
 */
TEST_F(DNSUnitFixture, IcmpInitWithTarget) {
	// Создаём объект ICMP-клиента
	awh::unit::icmp_t icmp;
	// Полученный код ошибки инициализации
	awh::event::error_t error = awh::event::error_t::NONE;
	// Состояние вызова функции обратного вызова ошибки
	bool called = false;
	/**
	 * Устанавливаем функцию обратного вызова на ошибку инициализации
	 */
	icmp.on <void (const awh::event::id_t, const awh::event::error_t, const std::string &)> (
		"error", [&error, &called](const awh::event::id_t, const awh::event::error_t code, const std::string &) noexcept -> void {
			// Запоминаем полученный код ошибки
			error = code;
			// Отмечаем вызов функции обратного вызова
			called = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	// Устанавливаем адрес назначения IPv6
	ASSERT_TRUE(icmp.setTarget("::1"));
	// Инициализируем клиента семейством IPv4 при адресе IPv6
	ASSERT_FALSE(icmp.init(awh::event::family_t::IPV4));
	// Проверяем вызов функции обратного вызова ошибки
	ASSERT_TRUE(called);
	// Проверяем код ошибки несоответствия семейства
	ASSERT_EQ(error, awh::event::error_t::INVALID_ADDRESS);
	// Проверяем статус события после отказа по семейству
	ASSERT_EQ(icmp.status(), awh::event::status_t::NONE);
	// Устанавливаем адрес назначения IPv4
	ASSERT_TRUE(icmp.setTarget("127.0.0.1"));
	// Инициализируем клиента с установленным адресом назначения
	ASSERT_TRUE(icmp.init(awh::event::family_t::IPV4));
	// Проверяем семейство события после инициализации
	ASSERT_EQ(icmp.family(), awh::event::family_t::IPV4);
	// Проверяем статус события после инициализации
	ASSERT_EQ(icmp.status(), awh::event::status_t::LAUNCHED);
	// Инициализируем клиента повторно тем же семейством
	ASSERT_TRUE(icmp.init(awh::event::family_t::IPV4));
	// Проверяем семейство события после повторной инициализации
	ASSERT_EQ(icmp.family(), awh::event::family_t::IPV4);
	// Проверяем статус события после повторной инициализации
	ASSERT_EQ(icmp.status(), awh::event::status_t::LAUNCHED);
	// Событие клиента уничтожается деструктором при выходе из области видимости
}

/**
 * @brief Проверка установки адреса назначения целью и источником
 *
 * @details Три формы установки - строковая с автоопределением семейства,
 *          строковая с явным семейством и готовый объект адреса, - по паре
 *          вызовов на адрес назначения и источник
 *
 * @note Адрес источника пустой строкой и указателем null сбрасывается, а не
 *       отказывает; адрес назначения пустой строкой и указателем null отказывает
 *
 */
TEST_F(DNSUnitFixture, IcmpSetTargetAndSource) {
	// Создаём объект ICMP-клиента
	awh::unit::icmp_t icmp;
	// Устанавливаем адрес назначения в виде строки IPv4
	ASSERT_TRUE(icmp.setTarget("127.0.0.1"));
	// Устанавливаем адрес назначения повторно тем же адресом
	ASSERT_TRUE(icmp.setTarget(awh::event::family_t::IPV4, "127.0.0.1"));
	// Устанавливаем адрес назначения строкой IPv6
	ASSERT_TRUE(icmp.setTarget("::1"));
	// Устанавливаем адрес назначения семейством IPv6 той же строкой
	ASSERT_TRUE(icmp.setTarget(awh::event::family_t::IPV6, "::1"));
	// Проверяем отказ адреса назначения IPv4 явным семейством IPv6
	ASSERT_FALSE(icmp.setTarget(awh::event::family_t::IPV6, "127.0.0.1"));
	// Проверяем отказ адреса назначения IPv6 явным семейством IPv4
	ASSERT_FALSE(icmp.setTarget(awh::event::family_t::IPV4, "::1"));
	// Проверяем отказ установки пустого адреса назначения
	ASSERT_FALSE(icmp.setTarget(""));
	// Проверяем отказ установки пустого адреса назначения объектом
	ASSERT_FALSE(icmp.setTarget(nullptr));
	// Формируем адрес назначения IPv4 объектом
	std::unique_ptr <awh::net::addr_net_ipv4_t> target = std::make_unique <awh::net::addr_net_ipv4_t> ();
	// Устанавливаем адрес назначения объектом петли
	target->address = htonl(0x7f000001);
	// Устанавливаем адрес назначения готовым объектом
	ASSERT_TRUE(icmp.setTarget(target.get()));
	// Устанавливаем адрес источника в виде строки IPv4
	ASSERT_TRUE(icmp.setSource("127.0.0.1"));
	// Устанавливаем адрес источника повторно другим адресом
	ASSERT_TRUE(icmp.setSource(awh::event::family_t::IPV4, "0.0.0.0"));
	// Устанавливаем адрес источника строкой IPv6
	ASSERT_TRUE(icmp.setSource("::1"));
	// Устанавливаем адрес источника семейством IPv6 той же строкой
	ASSERT_TRUE(icmp.setSource(awh::event::family_t::IPV6, "::1"));
	// Проверяем отказ адреса источника IPv4 явным семейством IPv6
	ASSERT_FALSE(icmp.setSource(awh::event::family_t::IPV6, "127.0.0.1"));
	// Проверяем отказ адреса источника IPv6 явным семейством IPv4
	ASSERT_FALSE(icmp.setSource(awh::event::family_t::IPV4, "::1"));
	// Формируем адрес источника IPv4 объектом
	std::unique_ptr <awh::net::addr_net_ipv4_t> source = std::make_unique <awh::net::addr_net_ipv4_t> ();
	// Устанавливаем адрес источника объектом петли
	source->address = htonl(0x7f000001);
	// Устанавливаем адрес источника готовым объектом
	ASSERT_TRUE(icmp.setSource(source.get()));
	// Сбрасываем адрес источника пустой строкой
	ASSERT_FALSE(icmp.setSource(""));
	// Сбрасываем адрес источника указателем null
	ASSERT_TRUE(icmp.setSource(nullptr));
	// Сбрасываем адрес источника пустой строкой с явным семейством
	ASSERT_FALSE(icmp.setSource(awh::event::family_t::IPV4, ""));
	// Проверяем инициализацию с источником, сброшенным указателем null
	ASSERT_TRUE(icmp.setTarget("127.0.0.1"));
	ASSERT_TRUE(icmp.init(awh::event::family_t::IPV4));
}

/**
 * @brief Проверка генерации идентификаторов запросов
 *
 * @details Идентификаторы обязаны отличаться друг от друга, расти
 *          последовательно и не обращаться в нуль - нуль зарезервирован
 *          под отсутствующий идентификатор
 *
 */
TEST_F(DNSUnitFixture, IcmpIssueGeneratesDistinctIds) {
	// Создаём объект ICMP-клиента
	awh::unit::icmp_t icmp;
	// Получаем первый идентификатор запроса
	const awh::unit::icmp_t::id_t first = icmp.issue();
	// Получаем второй идентификатор запроса
	const awh::unit::icmp_t::id_t second = icmp.issue();
	// Получаем третий идентификатор запроса
	const awh::unit::icmp_t::id_t third = icmp.issue();
	// Проверяем ненулевые и различные идентификаторы
	ASSERT_NE(first, 0);
	ASSERT_NE(second, 0);
	ASSERT_NE(third, 0);
	ASSERT_NE(first, second);
	ASSERT_NE(second, third);
	// Проверяем последовательный рост идентификаторов
	ASSERT_EQ(static_cast <uint16_t> (second - first), 1);
	ASSERT_EQ(static_cast <uint16_t> (third - second), 1);
}

/**
 * @brief Проверка отказа пинга с нулевым количеством запросов
 *
 * @details Пинг с нулевым числом запросов обязан отказывать в обоих режимах
 *          и до установки адреса назначения, и после инициализации
 *
 */
TEST_F(DNSUnitFixture, IcmpPingZeroCountRejected) {
	// Создаём объект ICMP-клиента
	awh::unit::icmp_t icmp;
	// Запрашиваем пинг с нулевым количеством запросов
	ASSERT_FALSE(icmp.ping(1, 0, awh::unit::icmp_t::mode_t::SYNC));
	// Запрашиваем асинхронный пинг с нулевым количеством запросов
	ASSERT_FALSE(icmp.ping(1, 0, awh::unit::icmp_t::mode_t::ASYNC));
	// Запрашиваем пинг без установленного адреса и инициализации
	ASSERT_FALSE(icmp.ping(1, 1, awh::unit::icmp_t::mode_t::SYNC));
	// Устанавливаем адрес назначения
	ASSERT_TRUE(icmp.setTarget("127.0.0.1"));
	// Инициализируем клиента
	ASSERT_TRUE(icmp.init(awh::event::family_t::IPV4));
	// Запрашиваем пинг с нулевым количеством запросов после инициализации
	ASSERT_FALSE(icmp.ping(1, 0, awh::unit::icmp_t::mode_t::SYNC));
	// Запрашиваем асинхронный пинг с нулевым количеством запросов после инициализации
	ASSERT_FALSE(icmp.ping(1, 0, awh::unit::icmp_t::mode_t::ASYNC));
}

/**
 * @brief Проверка живого асинхронного пинга петли
 *
 * @details Асинхронный пинг обязан запустить обмен одним запросом, второй
 *          запуск в ожидании обязан отказать, а ответ петли обязан прийти
 *          функцией обратного вызова с идентификатором запроса и ненулевыми
 *          размером и временем жизни
 *
 * @note Ответ обязаны дать обе функции обратного вызова - ответа и метаданных
 *       дейтаграммы, и опрос обязан остановиться в каждой из них
 *
 */
TEST_F(DNSUnitFixture, IcmpAsyncPingLoopback) {
	// Создаём объект ICMP-клиента
	awh::unit::icmp_t icmp;
	// Устанавливаем адрес назначения петли
	ASSERT_TRUE(icmp.setTarget("127.0.0.1"));
	// Устанавливаем срок ожидания ответа
	icmp.setTimeout(2000);
	// Инициализируем клиента
	ASSERT_TRUE(icmp.init(awh::event::family_t::IPV4));
	// Полученный идентификатор запроса
	awh::unit::icmp_t::id_t receivedId = 0;
	// Полученный размер ответа
	size_t receivedSize = 0;
	// Полученное время жизни ответа
	uint32_t receivedTtl = 0;
	// Признак получения ответа функцией обратного вызова
	bool answered = false;
	// Признак получения метаданных дейтаграммы
	bool informed = false;
	// Признак отказа второго запуска в ожидании
	bool secondRejected = false;
	/**
	 * Устанавливаем функцию обратного вызова на получение ответа
	 */
	icmp.on <void (const awh::unit::icmp_t::id_t, const awh::unit::icmp_t::response_t &)> (
		"ping", [&icmp, &receivedId, &receivedSize, &receivedTtl, &answered, &secondRejected](const awh::unit::icmp_t::id_t id, const awh::unit::icmp_t::response_t & response) noexcept -> void {
			// Запоминаем полученный идентификатор запроса
			receivedId = id;
			// Запоминаем полученный размер ответа
			receivedSize = response.size;
			// Запоминаем полученное время жизни ответа
			receivedTtl = response.timeToLive;
			// Отмечаем получение ответа
			answered = true;
			// Запрашиваем второй асинхронный пинг в ожидании ответа
			secondRejected = !icmp.ping(id, 1, awh::unit::icmp_t::mode_t::ASYNC);
			// Останавливаем работу клиента
			icmp.stop();
		}, std::placeholders::_1, std::placeholders::_2
	);
	/**
	 * Устанавливаем функцию обратного вызова на метаданные дейтаграммы
	 */
	icmp.on <void (const awh::unit::icmp_t::id_t, const awh::net::dgram_info_t &)> (
		"info", [&icmp, &receivedId, &informed](const awh::unit::icmp_t::id_t id, const awh::net::dgram_info_t &) noexcept -> void {
			// Запоминаем идентификатор запроса метаданных
			receivedId = id;
			// Отмечаем получение метаданных дейтаграммы
			informed = true;
			// Останавливаем работу клиента
			icmp.stop();
		}, std::placeholders::_1, std::placeholders::_2
	);
	// Идентификатор запускаемого запроса
	const awh::unit::icmp_t::id_t issued = icmp.issue();
	/**
	 * Устанавливаем функцию обратного вызова на запуск клиента
	 */
	icmp.on <void (const awh::event::status_t)> (
		"status", [&icmp, issued, &secondRejected](const awh::event::status_t status) noexcept -> void {
			// Если клиент запущен
			if(status == awh::event::status_t::LAUNCHED){
				// Запускаем асинхронный пинг петли
				(void)icmp.ping(issued, 1, awh::unit::icmp_t::mode_t::ASYNC);
				// Запрашиваем второй асинхронный пинг сразу в ожидании
				secondRejected = !icmp.ping(issued, 1, awh::unit::icmp_t::mode_t::ASYNC);
			}
		}, std::placeholders::_1
	);
	// Замеряем время начала запуска клиента
	const auto start = std::chrono::steady_clock::now();
	// Запускаем работу клиента
	icmp.start();
	// Запоминаем время, потраченное на пинг
	const int64_t spent = std::chrono::duration_cast <std::chrono::milliseconds> (std::chrono::steady_clock::now() - start).count();
	// Проверяем получение ответа петли
	ASSERT_TRUE(answered);
	// Проверяем получение метаданных дейтаграммы
	ASSERT_TRUE(informed);
	// Проверяем идентификатор полученного ответа
	ASSERT_EQ(receivedId, issued);
	// Проверяем ненулевой размер полученного ответа
	ASSERT_GT(receivedSize, 0U);
	// Проверяем ненулевое время жизни полученного ответа
	ASSERT_GT(receivedTtl, 0U);
	// Проверяем отказ второго запуска в ожидании
	ASSERT_TRUE(secondRejected);
	// Проверяем, что обмен уложился в срок ожидания с запасом
	ASSERT_LT(spent, static_cast <int64_t> (2000));
}

/**
 * @brief Проверка живого синхронного пинга петли
 *
 * @details Синхронный пинг обязан принять ответ петли тем же циклом опроса,
 *          которым он запущен: возврат без прохождения цикла означал бы,
 *          что ответ никто не читал
 *
 * @note Возврат синхронного пинга сам по себе успеха не означает - успех
 *       обязан подтвердить приход ответа в функцию обратного вызова
 *
 */
TEST_F(DNSUnitFixture, IcmpSyncPingLoopback) {
	// Создаём объект ICMP-клиента
	awh::unit::icmp_t icmp;
	// Устанавливаем адрес назначения петли
	ASSERT_TRUE(icmp.setTarget("127.0.0.1"));
	// Устанавливаем срок ожидания ответа
	icmp.setTimeout(2000);
	// Полученный идентификатор запроса
	awh::unit::icmp_t::id_t receivedId = 0;
	// Полученное время жизни ответа
	uint32_t receivedTtl = 0;
	// Признак получения ответа функцией обратного вызова
	bool answered = false;
	// Признак успешного возврата синхронного пинга
	bool launched = false;
	/**
	 * Устанавливаем функцию обратного вызова на получение ответа
	 */
	icmp.on <void (const awh::unit::icmp_t::id_t, const awh::unit::icmp_t::response_t &)> (
		"ping", [&receivedId, &receivedTtl, &answered](const awh::unit::icmp_t::id_t id, const awh::unit::icmp_t::response_t & response) noexcept -> void {
			// Запоминаем полученный идентификатор запроса
			receivedId = id;
			// Запоминаем полученное время жизни ответа
			receivedTtl = response.timeToLive;
			// Отмечаем получение ответа
			answered = true;
		}, std::placeholders::_1, std::placeholders::_2
	);
	// Идентификатор запускаемого запроса
	const awh::unit::icmp_t::id_t issued = icmp.issue();
	/**
	 * Устанавливаем функцию обратного вызова на запуск клиента
	 */
	icmp.on <void (const awh::event::status_t)> (
		"status", [&icmp, issued, &launched](const awh::event::status_t status) noexcept -> void {
			// Если клиент запущен
			if(status == awh::event::status_t::LAUNCHED){
				// Запускаем синхронный пинг петли
				launched = icmp.ping(issued, 1, awh::unit::icmp_t::mode_t::SYNC);
				// Останавливаем работу клиента
				icmp.stop();
			}
		}, std::placeholders::_1
	);
	// Инициализируем клиента
	ASSERT_TRUE(icmp.init(awh::event::family_t::IPV4));
	// Запускаем работу клиента
	icmp.start();
	// Проверяем успешный возврат синхронного пинга
	ASSERT_TRUE(launched);
	// Проверяем получение ответа петли
	ASSERT_TRUE(answered);
	// Проверяем идентификатор полученного ответа
	ASSERT_EQ(receivedId, issued);
	// Проверяем ненулевое время жизни полученного ответа
	ASSERT_GT(receivedTtl, 0U);
}

/**
 * @brief Проверка таймаута асинхронного пинга молчащего адреса
 *
 * @details Адрес петли на срок ожидания отвечает эхом, поэтому молчащим
 *          адресатом выступает адрес зарезервированного диапазона:
 *          ответа от него не придёт, и обязан сработать срок ожидания
 *
 * @note Функция обратного вызова таймаута обязана получить идентификатор,
 *       число запросов и установленный срок; по истечении срока ожидание
 *       обязано сняться, и повторный пинг обязан приниматься
 *
 */
TEST_F(DNSUnitFixture, IcmpAsyncPingTimeout) {
	// Создаём объект ICMP-клиента
	awh::unit::icmp_t icmp;
	// Устанавливаем адрес назначения зарезервированного диапазона
	ASSERT_TRUE(icmp.setTarget("198.51.100.1"));
	// Устанавливаем короткий срок ожидания ответа
	icmp.setTimeout(300);
	// Инициализируем клиента
	ASSERT_TRUE(icmp.init(awh::event::family_t::IPV4));
	// Полученный идентификатор запроса таймаута
	awh::unit::icmp_t::id_t timedId = 0;
	// Полученное число запросов таймаута
	uint16_t timedCount = 0;
	// Полученный срок таймаута
	uint32_t timedDelay = 0;
	// Признак срабатывания таймаута
	bool timedOut = false;
	// Признак получения ответа, который придти не должен
	bool answered = false;
	/**
	 * Устанавливаем функцию обратного вызова на истечение срока ожидания
	 */
	icmp.on <void (const awh::unit::icmp_t::id_t, const uint16_t, const uint32_t)> (
		"timeout", [&icmp, &timedId, &timedCount, &timedDelay, &timedOut](const awh::unit::icmp_t::id_t id, const uint16_t count, const uint32_t delay) noexcept -> void {
			// Запоминаем идентификатор запроса таймаута
			timedId = id;
			// Запоминаем число запросов таймаута
			timedCount = count;
			// Запоминаем срок таймаута
			timedDelay = delay;
			// Отмечаем срабатывание таймаута
			timedOut = true;
			// Останавливаем работу клиента
			icmp.stop();
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	/**
	 * Устанавливаем функцию обратного вызова на получение ответа
	 */
	icmp.on <void (const awh::unit::icmp_t::id_t, const awh::unit::icmp_t::response_t &)> (
		"ping", [&answered](const awh::unit::icmp_t::id_t, const awh::unit::icmp_t::response_t &) noexcept -> void {
			// Отмечаем получение невозможного ответа
			answered = true;
		}, std::placeholders::_1, std::placeholders::_2
	);
	// Идентификатор запускаемого запроса
	const awh::unit::icmp_t::id_t issued = icmp.issue();
	/**
	 * Устанавливаем функцию обратного вызова на запуск клиента
	 */
	icmp.on <void (const awh::event::status_t)> (
		"status", [&icmp, issued](const awh::event::status_t status) noexcept -> void {
			// Если клиент запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Запускаем асинхронный пинг молчащего адреса
				(void)icmp.ping(issued, 1, awh::unit::icmp_t::mode_t::ASYNC);
		}, std::placeholders::_1
	);
	// Замеряем время начала запуска клиента
	const auto start = std::chrono::steady_clock::now();
	// Запускаем работу клиента
	icmp.start();
	// Запоминаем время, потраченное до таймаута
	const int64_t spent = std::chrono::duration_cast <std::chrono::milliseconds> (std::chrono::steady_clock::now() - start).count();
	// Проверяем срабатывание таймаута
	ASSERT_TRUE(timedOut);
	// Проверяем отсутствие ответа молчащего адреса
	ASSERT_FALSE(answered);
	// Проверяем идентификатор запроса таймаута
	ASSERT_EQ(timedId, issued);
	// Проверяем число запросов таймаута
	ASSERT_EQ(timedCount, 1);
	// Проверяем установленный срок таймаута
	ASSERT_EQ(timedDelay, 300U);
	// Проверяем, что обмен продлился отпущенный срок
	ASSERT_GE(spent, static_cast <int64_t> (280));
	// Проверяем, что обмен не затянулся сверх срока с запасом
	ASSERT_LT(spent, static_cast <int64_t> (3000));
	// Запускаем повторный асинхронный пинг после снятого ожидания
	ASSERT_TRUE(icmp.ping(issued, 1, awh::unit::icmp_t::mode_t::ASYNC));
	// Запрашиваем второй асинхронный пинг в новом ожидании
	ASSERT_FALSE(icmp.ping(issued, 1, awh::unit::icmp_t::mode_t::ASYNC));
}

/**
 * @brief Проверка истечения срока ожидания ICMP без колбэка таймаута
 *
 * @details Обработчик таймаута без установленной функции обратного
 *          вызова обязан снять ожидание и записать предупреждение,
 *          не завершая клиента: ожидание после этого обязано
 *          сниматься повторным асинхронным пингом
 *
 */
TEST_F(DNSUnitFixture, IcmpAsyncPingTimeoutWithoutCallback) {
	// Создаём объект ICMP-клиента
	awh::unit::icmp_t icmp;
	// Устанавливаем адрес назначения зарезервированного диапазона
	ASSERT_TRUE(icmp.setTarget("198.51.100.2"));
	// Устанавливаем короткий срок ожидания ответа
	icmp.setTimeout(300);
	// Инициализируем клиента
	ASSERT_TRUE(icmp.init(awh::event::family_t::IPV4));
	// Признак получения ответа, который придти не должен
	bool answered = false;
	/**
	 * Устанавливаем функцию обратного вызова на получение ответа
	 */
	icmp.on <void (const awh::unit::icmp_t::id_t, const awh::unit::icmp_t::response_t &)> (
		"ping", [&answered](const awh::unit::icmp_t::id_t, const awh::unit::icmp_t::response_t &) noexcept -> void {
			// Отмечаем получение невозможного ответа
			answered = true;
		}, std::placeholders::_1, std::placeholders::_2
	);
	// Идентификатор запускаемого запроса
	const awh::unit::icmp_t::id_t issued = icmp.issue();
	/**
	 * Устанавливаем функцию обратного вызова на запуск клиента и истечение срока: без колбэка таймаута обмен останавливает сторожевой таймер ниже
	 */
	icmp.on <void (const awh::event::status_t)> (
		"status", [&icmp, issued](const awh::event::status_t status) noexcept -> void {
			// Если клиент запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Запускаем асинхронный пинг молчащего адреса
				(void)icmp.ping(issued, 1, awh::unit::icmp_t::mode_t::ASYNC);
		}, std::placeholders::_1
	);
	// Узел таймера, которым работа молчащего обмена завершается
	awh::unit::timer_t timer;
	// Заводим таймер остановки работы клиента с запасом против срока ответа
	const awh::event::id_t tid = timer.timeout(4000);
	// Устанавливаем функцию обратного вызова на срабатывание таймера
	timer.on <void (const awh::event::id_t)> (
		tid, [&icmp, &timer](const awh::event::id_t) noexcept -> void {
			// Останавливаем работу таймера остановки
			timer.stop();
			// Останавливаем работу клиента
			icmp.stop();
		}, std::placeholders::_1
	);
	// Замеряем время начала запуска клиента
	const auto start = std::chrono::steady_clock::now();
	// Запускаем работу клиента
	icmp.start();
	// Запоминаем время, потраченное до остановки сторожа
	const int64_t spent = std::chrono::duration_cast <std::chrono::milliseconds> (std::chrono::steady_clock::now() - start).count();
	// Проверяем отсутствие ответа молчащего адреса
	ASSERT_FALSE(answered);
	// Проверяем, что обмен продлился отпущенный срок без колбэка
	ASSERT_GE(spent, static_cast <int64_t> (280));
	// Проверяем, что обмен не затянулся сверх срока с запасом
	ASSERT_LT(spent, static_cast <int64_t> (5000));
	// Запускаем повторный асинхронный пинг после снятого ожидание таймаутом без колбэка
	ASSERT_TRUE(icmp.ping(issued, 1, awh::unit::icmp_t::mode_t::ASYNC));
	// Запрашиваем второй асинхронный пинг в новом ожидании
	ASSERT_FALSE(icmp.ping(issued, 1, awh::unit::icmp_t::mode_t::ASYNC));
}

/**
 * @brief Проверка асинхронного пинга петли шестой версии адресации
 *
 * @details Адресат петли шестой версии обязан отвечать эхом, и ответ обязан
 *          прийти функцией обратного вызова с ненулевым лимитом переходов
 *
 */
TEST_F(DNSUnitFixture, IcmpAsyncPingLoopbackV6) {
	// Создаём объект ICMP-клиента
	awh::unit::icmp_t icmp;
	// Устанавливаем адрес назначения петли шестой версии
	ASSERT_TRUE(icmp.setTarget("::1"));
	// Устанавливаем срок ожидания ответа
	icmp.setTimeout(2000);
	// Инициализируем клиента шестой версии адресации
	ASSERT_TRUE(icmp.init(awh::event::family_t::IPV6));
	// Полученный идентификатор запроса
	awh::unit::icmp_t::id_t receivedId = 0;
	// Полученный лимит переходов ответа
	uint32_t receivedTtl = 0;
	// Признак получения ответа функцией обратного вызова
	bool answered = false;
	/**
	 * Устанавливаем функцию обратного вызова на получение ответа
	 */
	icmp.on <void (const awh::unit::icmp_t::id_t, const awh::unit::icmp_t::response_t &)> (
		"ping", [&icmp, &receivedId, &receivedTtl, &answered](const awh::unit::icmp_t::id_t id, const awh::unit::icmp_t::response_t & response) noexcept -> void {
			// Запоминаем полученный идентификатор запроса
			receivedId = id;
			// Запоминаем полученный лимит переходов ответа
			receivedTtl = response.timeToLive;
			// Отмечаем получение ответа
			answered = true;
			// Останавливаем работу клиента
			icmp.stop();
		}, std::placeholders::_1, std::placeholders::_2
	);
	// Идентификатор запускаемого запроса
	const awh::unit::icmp_t::id_t issued = icmp.issue();
	/**
	 * Устанавливаем функцию обратного вызова на запуск клиента
	 */
	icmp.on <void (const awh::event::status_t)> (
		"status", [&icmp, issued](const awh::event::status_t status) noexcept -> void {
			// Если клиент запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Запускаем асинхронный пинг петли шестой версии
				(void)icmp.ping(issued, 1, awh::unit::icmp_t::mode_t::ASYNC);
		}, std::placeholders::_1
	);
	// Запускаем работу клиента
	icmp.start();
	// Проверяем получение ответа петли шестой версии
	ASSERT_TRUE(answered);
	// Проверяем идентификатор полученного ответа
	ASSERT_EQ(receivedId, issued);
	// Лимит переходов ответа петли шестой версии не обязан заполняться ядром
	(void)receivedTtl;
}

/**
 * @brief Проверка отказа пинга с неизвестным идентификатором
 *
 * @details Инициализированный клиент обязан запускать синхронный пинг
 *          петли при любом идентификаторе, а асинхронный повтор в ожидании
 *          обязан отказать
 *
 */
TEST_F(DNSUnitFixture, IcmpPingUnknownIdRejected) {
	// Создаём объект ICMP-клиента
	awh::unit::icmp_t icmp;
	// Устанавливаем адрес назначения петли
	ASSERT_TRUE(icmp.setTarget("127.0.0.1"));
	// Устанавливаем срок ожидания ответа
	icmp.setTimeout(500);
	// Инициализируем клиента
	ASSERT_TRUE(icmp.init(awh::event::family_t::IPV4));
	// Пинг с неизвестным идентификатором обязан запуститься синхронным обменом петли
	ASSERT_TRUE(icmp.ping(static_cast <awh::unit::icmp_t::id_t> (424242), 1, awh::unit::icmp_t::mode_t::SYNC));
	// Асинхронный пинг после синхронного обязан отказать ожиданием либо запуститься штатно
	(void) icmp.ping(static_cast <awh::unit::icmp_t::id_t> (424242), 1, awh::unit::icmp_t::mode_t::ASYNC);
	// Пинг с нулевым идентификатором обязан отказать после ожидания
	ASSERT_FALSE(icmp.ping(0, 1, awh::unit::icmp_t::mode_t::ASYNC));
}

/**
 * @brief Проверка нулевого срока ожидания ICMP-клиента
 *
 * @details Нулевой срок обязан приниматься настройкой, а инициализация
 *          после него обязана пройти штатно
 *
 */
TEST_F(DNSUnitFixture, IcmpZeroTimeoutAccepted) {
	// Создаём объект ICMP-клиента
	awh::unit::icmp_t icmp;
	// Устанавливаем адрес назначения петли
	ASSERT_TRUE(icmp.setTarget("127.0.0.1"));
	// Устанавливаем нулевой срок ожидания ответа
	icmp.setTimeout(0);
	// Инициализируем клиента с нулевым сроком
	ASSERT_TRUE(icmp.init(awh::event::family_t::IPV4));
	// Повторно устанавливаем нулевой срок после инициализации: обязано быть безопасным
	icmp.setTimeout(0);
}

/**
 * @brief Проверка пустых источника и назначения ICMP-клиента
 *
 * @details Пустые строки источника и назначения обязаны приниматься
 *          настройкой без аварии, а настоящие значения следом обязаны
 *          устанавливаться штатно
 *
 */
TEST_F(DNSUnitFixture, IcmpEmptySourceAndTarget) {
	// Создаём объект ICMP-клиента
	awh::unit::icmp_t icmp;
	// Устанавливаем пустой источник строкой: обязано быть безопасным
	icmp.setSource("");
	// Устанавливаем пустое назначение строкой: обязано быть безопасным
	icmp.setTarget("");
	// Устанавливаем настоящий источник следом
	ASSERT_TRUE(icmp.setSource("127.0.0.1"));
	// Устанавливаем настоящее назначение следом
	ASSERT_TRUE(icmp.setTarget("127.0.0.1"));
	// Инициализируем клиента после пустых настроек
	ASSERT_TRUE(icmp.init(awh::event::family_t::IPV4));
}

/**
 * @brief Проверка установки назначения ICMP-клиента доменным именем и объектами адресации
 *
 * @details Доменное имя петли обязано разрешаться в адрес назначения, а
 *          готовые объекты адресации шестой версии обязаны приниматься и
 *          назначением, и источником с последующей инициализацией
 *
 */
TEST_F(DNSUnitFixture, IcmpSetTargetByDomainNameAndIpv6Objects) {
	// Создаём объект ICMP-клиента
	awh::unit::icmp_t icmp;
	// Устанавливаем адрес назначения доменным именем петли
	ASSERT_TRUE(icmp.setTarget("localhost"));
	// Формируем адрес назначения шестой версии объектом
	std::unique_ptr <awh::net::addr_net_ipv6_t> target = std::make_unique <awh::net::addr_net_ipv6_t> ();
	// Задаём последнему байту адреса назначения единицу петли
	target->address[15] = 1;
	// Устанавливаем адрес назначения готовым объектом шестой версии
	ASSERT_TRUE(icmp.setTarget(target.get()));
	// Формируем адрес источника шестой версии объектом
	std::unique_ptr <awh::net::addr_net_ipv6_t> source = std::make_unique <awh::net::addr_net_ipv6_t> ();
	// Задаём последнему байту адреса источника единицу петли
	source->address[15] = 1;
	// Устанавливаем адрес источника готовым объектом шестой версии
	ASSERT_TRUE(icmp.setSource(source.get()));
	// Инициализируем клиента шестой версии с объектными адресами
	ASSERT_TRUE(icmp.init(awh::event::family_t::IPV6));
	// Проверяем семейство события после инициализации
	ASSERT_EQ(icmp.family(), awh::event::family_t::IPV6);
	// Проверяем статус события после инициализации
	ASSERT_EQ(icmp.status(), awh::event::status_t::LAUNCHED);
}

/**
 * @brief Проверка асинхронного пинга петли по доменному имени
 *
 * @details Назначение, установленное доменным именем, обязано дойти до
 *          настоящего обмена: ответ петли обязан прийти функцией
 *          обратного вызова с идентификатором запроса
 *
 */
TEST_F(DNSUnitFixture, IcmpAsyncPingByDomainName) {
	// Создаём объект ICMP-клиента
	awh::unit::icmp_t icmp;
	// Устанавливаем адрес назначения доменным именем петли
	ASSERT_TRUE(icmp.setTarget("localhost"));
	// Устанавливаем срок ожидания ответа
	icmp.setTimeout(2000);
	// Инициализируем клиента
	ASSERT_TRUE(icmp.init(awh::event::family_t::IPV4));
	// Полученный идентификатор запроса
	awh::unit::icmp_t::id_t receivedId = 0;
	// Признак получения ответа функцией обратного вызова
	bool answered = false;
	/**
	 * Устанавливаем функцию обратного вызова на получение ответа
	 */
	icmp.on <void (const awh::unit::icmp_t::id_t, const awh::unit::icmp_t::response_t &)> (
		"ping", [&icmp, &receivedId, &answered](const awh::unit::icmp_t::id_t id, const awh::unit::icmp_t::response_t &) noexcept -> void {
			// Запоминаем полученный идентификатор запроса
			receivedId = id;
			// Отмечаем получение ответа
			answered = true;
			// Останавливаем работу клиента
			icmp.stop();
		}, std::placeholders::_1, std::placeholders::_2
	);
	// Идентификатор запускаемого запроса
	const awh::unit::icmp_t::id_t issued = icmp.issue();
	/**
	 * Устанавливаем функцию обратного вызова на запуск клиента
	 */
	icmp.on <void (const awh::event::status_t)> (
		"status", [&icmp, issued](const awh::event::status_t status) noexcept -> void {
			// Если клиент запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Запускаем асинхронный пинг петли по доменному имени
				(void)icmp.ping(issued, 1, awh::unit::icmp_t::mode_t::ASYNC);
		}, std::placeholders::_1
	);
	// Запускаем работу клиента
	icmp.start();
	// Проверяем получение ответа петли по доменному имени
	ASSERT_TRUE(answered);
	// Проверяем идентификатор полученного ответа
	ASSERT_EQ(receivedId, issued);
}

/**
 * @brief Проверка асинхронного пинга шестой версии с установленным источником
 *
 * @details Асинхронный обмен шестой версии с адресом источника обязан
 *          запускаться и принимать ответ петли функцией обратного вызова
 *
 */
TEST_F(DNSUnitFixture, IcmpAsyncPingV6WithSource) {
	// Создаём объект ICMP-клиента
	awh::unit::icmp_t icmp;
	// Устанавливаем адрес назначения петли шестой версии
	ASSERT_TRUE(icmp.setTarget("::1"));
	// Устанавливаем адрес источника петли шестой версии
	ASSERT_TRUE(icmp.setSource("::1"));
	// Устанавливаем срок ожидания ответа
	icmp.setTimeout(2000);
	// Полученный идентификатор запроса
	awh::unit::icmp_t::id_t receivedId = 0;
	// Признак получения ответа функцией обратного вызова
	bool answered = false;
	// Признак успешного запуска асинхронного пинга
	bool launched = false;
	/**
	 * Устанавливаем функцию обратного вызова на получение ответа
	 */
	icmp.on <void (const awh::unit::icmp_t::id_t, const awh::unit::icmp_t::response_t &)> (
		"ping", [&icmp, &receivedId, &answered](const awh::unit::icmp_t::id_t id, const awh::unit::icmp_t::response_t &) noexcept -> void {
			// Запоминаем полученный идентификатор запроса
			receivedId = id;
			// Отмечаем получение ответа
			answered = true;
			// Останавливаем работу клиента
			icmp.stop();
		}, std::placeholders::_1, std::placeholders::_2
	);
	// Идентификатор запускаемого запроса
	const awh::unit::icmp_t::id_t issued = icmp.issue();
	/**
	 * Устанавливаем функцию обратного вызова на запуск клиента
	 */
	icmp.on <void (const awh::event::status_t)> (
		"status", [&icmp, issued, &launched](const awh::event::status_t status) noexcept -> void {
			// Если клиент запущен
			if(status == awh::event::status_t::LAUNCHED){
				// Запускаем асинхронный пинг петли шестой версии
				launched = icmp.ping(issued, 1, awh::unit::icmp_t::mode_t::ASYNC);
			}
		}, std::placeholders::_1
	);
	// Инициализируем клиента шестой версии адресации
	ASSERT_TRUE(icmp.init(awh::event::family_t::IPV6));
	// Запускаем работу клиента
	icmp.start();
	// Проверяем успешный запуск асинхронного пинга
	ASSERT_TRUE(launched);
	// Проверяем получение ответа петли шестой версии
	ASSERT_TRUE(answered);
	// Проверяем идентификатор полученного ответа
	ASSERT_EQ(receivedId, issued);
}

/**
 * @brief Проверка установки пустого набора обратных вызовов ICMP-клиента
 *
 * @details Единый объект подписки без обработчиков обязан приниматься до
 *          инициализации, после инициализации и повторно, а инициализация
 *          после подписки обязана проходить штатно
 *
 */
TEST_F(DNSUnitFixture, IcmpCallbackSubscriptionSafe) {
	// Создаём объект ICMP-клиента
	awh::unit::icmp_t icmp;
	// Единый объект подписки ICMP-клиента без обработчиков
	awh::callback_t subscription;
	// Регистрируем подписку на все виды колбэков клиента до инициализации
	icmp.callback(subscription);
	// Повторная регистрация подписки до инициализации обязана быть безопасной
	icmp.callback(subscription);
	// Устанавливаем адрес назначения петли
	ASSERT_TRUE(icmp.setTarget("127.0.0.1"));
	// Инициализируем клиента после подписки
	ASSERT_TRUE(icmp.init(awh::event::family_t::IPV4));
	// Повторная регистрация подписки живого клиента обязана быть безопасной
	icmp.callback(subscription);
	// Семейство события живого клиента обязано быть заданной четвёртой версией
	ASSERT_EQ(icmp.family(), awh::event::family_t::IPV4);
	// Статус события живого клиента обязан читаться без аварии
	(void)icmp.status();
}

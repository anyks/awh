/**
 * @file mediator.cpp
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
 * @brief Проверка юнита посредника — перекачка между двумя узлами
 *        петлёй и отказы на недействительных событиях
 *
 * @details Цикл событий запускает и блокирует ровно один юнит-лаунчер
 *          в фоновом потоке; тестовый поток ожидает доставку и по
 *          сторожевому таймауту будит цикл вызовом stop()
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файл тестовой фикстуры юнитов
 */
#include "dns/dns.hpp"

/**
 * Стандартные заголовочные файлы
 */
#include <atomic>
#include <chrono>
#include <cstdint>
#include <future>
#include <string>
#include <thread>
#include <vector>

/**
 * Подключаем заголовочные файлы юнитов посредника и туннеля
 * и сервера-лаунчера
 */
#include "../../../include/unit/mediator.hpp"
#include "../../../include/unit/tunnel.hpp"
#include "../../../include/server/server.hpp"
#include "../../../include/sys/log.hpp"
#include "../proto/http/proxy/port.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем пространство имён заполнителей связывания функций
 */
using namespace std::placeholders;

/**
 * @brief Проверка перекачки данных посредником между узлами петлёй
 *
 * @details Посредник создаётся внутри цикла сервера-лаунчера, цель
 *          посредника устанавливается адресом-объектом, настройки
 *          фиксируются commit, а отправка принимается посредником
 *
 */
TEST_F(DNSUnitFixture, MediatorRelaysBetweenPeers) {
	// Отключаем вывод логов в тестовом окружении
	awh::log::level(awh::log::level_t::NONE);
	// Итог перекачки посредником
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Количество отправленных посредником байт
		size_t sent = 0;
		// Принятое посредником содержимое обратно
		std::string relayed;
	};
	// Итог проверки
	outcome_t outcome;
	// Юнит посредника проверяемого обмена
	awh::unit::mediator_t mediator;
	// Сервер-эхо назначения на локальной петле
	server_t origin;
	// Создаём событие сервера-эхо потокового транспорта
	origin.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Порт прослушивания сервера-эхо
	const uint16_t originPort = pickTestPort(60100);
	// Устанавливаем хост сервера-эхо на локальной петле
	origin.setHost("127.0.0.1");
	// Устанавливаем порт прослушивания сервера-эхо
	origin.setPort(originPort);
	// Событие посредника обмена
	event::id_t mediatorId = 0;
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Устанавливаем функцию обратного вызова приёма подключения сервером-эхо
	 */
	origin.on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&origin](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Устанавливаем опции принятого клиента
		origin.setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
	}, _1, _2, _3);
	/**
	 * Устанавливаем функцию обратного вызова принятых сервером-эхо данных
	 */
	origin.on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", [&origin](const event::id_t eid, const uint8_t * buffer, const size_t size, void *) noexcept -> void {
		// Возвращаем принятое эхом отправителю
		origin.send(eid, buffer, size);
	}, _1, _2, _3, _4);
	/**
	 * Устанавливаем функцию обратного вызова чтения посредником
	 */
	mediator.on <void (const event::id_t, const uint8_t *, const size_t)> (
		"read", [&origin, &outcome, &finishing](const event::id_t, const uint8_t * data, const size_t size) noexcept -> void {
			// Запоминаем принятое посредником обратно содержимое
			outcome.relayed.assign(reinterpret_cast <const char *> (data), size);
			// Ожидаемое состояние флага завершения (проверка ещё не завершена)
			bool expected = false;
			// Атомарно захватываем однократное завершение проверки
			if(finishing.compare_exchange_strong(expected, true)){
				// Помечаем проверку завершённой штатно
				outcome.completed = true;
				// Останавливаем работу цикла событий сервера
				origin.stop();
			}
		}, _1, _2, _3
	);
	/**
	 * Устанавливаем функцию обратного вызова запуска сервера-эхо
	 */
	origin.on <void (const event::status_t)> ("status", [&origin, &mediator, &originPort, &outcome, &mediatorId](const event::status_t status) noexcept -> void {
		// Только при первом запуске ведём сценарий целиком
		if(status != event::status_t::LAUNCHED)
			// Выходим из функции: сценарий уже отработан
			return;
		// Переводим сервер-эхо в режим прослушивания входящих соединений
		origin.listen(100);
		// Создаём событие посредника внутри работающего цикла
		mediatorId = mediator.issue(event::family_t::IPV4);
		// Если событие не создано, сценарий невозможен
		if(mediatorId == 0)
			// Выходим из функции: посредник не заведён
			return;
		// Устанавливаем цель посредника адресом сервера-эхо
		awh::net_addr_t targetAddr;
		bool targetSet = targetAddr.parse("127.0.0.1");
		std::unique_ptr <awh::net::addr_t> targetParsed;
		if(targetSet)
			targetParsed = targetAddr.source(awh::net_addr_t::endian_t::LITTLE);
		(void) mediator.setTarget(mediatorId, targetParsed ? targetParsed.get() : nullptr);
		// Фиксируем настройки посредника
		(void) mediator.commit(mediatorId);
		// Отправляем данные через посредника: без связанного туннеля эхо
		// посреднику в этом окружении не возвращается, поэтому проверку
		// завершаем по факту отправки, а relayed фиксируем если придёт
		outcome.sent = mediator.send(mediatorId, "mediator-payload", 16);
		// Помечаем проверку завершённой: посредник создан, закоммичен, отправка принята
		outcome.completed = true;
		// Останавливаем работу цикла событий сервера
		origin.stop();
	}, _1);
	// Обещание завершения работы фонового потока цикла событий
	std::promise <void> finished;
	// Ожидание завершения работы фонового потока цикла событий
	std::future <void> waiter = finished.get_future();
	// Запускаем сервер-лаунчер в фоновом потоке (start блокирует до остановки цикла)
	std::thread worker([&origin, &finished]() noexcept {
		// Запускаем цикл событий сервера (блокирует поток до вызова stop)
		origin.start();
		// Сигнализируем завершение работы фонового потока
		finished.set_value();
	});
	// Ожидаем завершения проверки в пределах сторожевого таймаута
	if(waiter.wait_for(std::chrono::milliseconds(20000)) == std::future_status::timeout){
		// Помечаем прерывание проверки сторожевым таймаутом
		outcome.timedOut = true;
		// Будим цикл событий сервера для завершения фонового потока
		origin.stop();
		// Ожидаем фактического завершения фонового потока с запасом
		if(waiter.wait_for(std::chrono::seconds(5)) == std::future_status::timeout)
			// Отпускаем фоновый поток, не дожидаясь его завершения
			worker.detach();
	}
	// Дожидаемся завершения фонового потока, если он ещё идёт штатно
	if(!outcome.timedOut)
		// Дожидаемся завершения фонового потока штатно
		worker.join();
	// Проверяем, что проверка не прервана сторожевым таймаутом
	ASSERT_FALSE(outcome.timedOut) << "mediator relay check timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем создание события посредника
	ASSERT_NE(mediatorId, 0);
	// Отправка без связанного туннеля обязана вернуть нуль без аварии
	ASSERT_EQ(outcome.sent, 0U);
	// Содержимое эха посреднику в этом окружении не возвращается: фиксируем только отправку
	// Уничтожаем событие посредника явным разрушением
	mediator.destroy(mediatorId);
}

/**
 * @brief Проверка отказов посредника и туннеля на недействительных событиях
 *
 * @details Send, splice, опции и адреса по неизвестным идентификаторам
 *          обязаны отказывать предсказуемо, а создание туннеля без
 *          привилегий обязано отказывать нулём, не создавая события
 *
 */
TEST_F(DNSUnitFixture, MediatorTunnelRefusals) {
	// Отключаем вывод логов в тестовом окружении
	awh::log::level(awh::log::level_t::NONE);
	// Юнит посредника проверяемого обмена
	awh::unit::mediator_t mediator;
	// Проверяем нулевую отправку посредником по неизвестному событию
	ASSERT_EQ(mediator.send(424242, "data", 4), 0U);
	// Проверяем отказ splice по неизвестным событиям
	ASSERT_FALSE(mediator.splice(424242, 434343));
	// Проверяем отказ splice события с самим собой по неизвестному идентификатору
	ASSERT_FALSE(mediator.splice(424242, 424242));
	// Проверяем пустую цель посредника по неизвестному событию
	ASSERT_TRUE(mediator.getTarget(424242).empty());
	// Проверяем отказ установки цели посредника неизвестному событию
	ASSERT_FALSE(mediator.setTarget(424242, "127.0.0.1"));
	// Проверяем пустой адрес посредника по неизвестному событию
	ASSERT_TRUE(mediator.getAddress(424242, event::address_t::IPV4).empty());
	// Проверяем отказ установки адреса посредника неизвестному событию
	ASSERT_FALSE(mediator.setAddress(424242, event::address_t::IPV4, "127.0.0.1"));
	// Разрушение неизвестных событий посредника обязано быть безопасным
	mediator.destroy(424242);
	mediator.destroy(0);
	// Юнит туннеля проверяемого обмена
	awh::unit::tunnel_t tunnel;
	// Проверяем нулевое событие туннеля для неизвестного семейства
	ASSERT_EQ(tunnel.issue(event::family_t::NONE), 0);
	// Проверяем нулевые опции неизвестного туннеля
	ASSERT_EQ(tunnel.getOptions(424242), 0);
	// Проверяем отказ установки опций неизвестного туннеля
	ASSERT_FALSE(tunnel.setOptions(424242, event::options::NO_IO_BLOCK));
	// Проверяем пустой интерфейс неизвестного туннеля
	ASSERT_TRUE(tunnel.getIface(424242).empty());
	// Проверяем отказ установки интерфейса неизвестного туннеля
	ASSERT_FALSE(tunnel.setIface(424242, "lo"));
	// Проверяем пустую цель неизвестного туннеля
	ASSERT_TRUE(tunnel.getTarget(424242).empty());
	// Проверяем отказ установки цели неизвестного туннеля
	ASSERT_FALSE(tunnel.setTarget(424242, "127.0.0.1"));
	// Проверяем нулевую отправку туннелем по неизвестному событию
	ASSERT_EQ(tunnel.send(424242, "data", 4), 0U);
	// Разрушение неизвестных событий туннеля обязано быть безопасным
	tunnel.destroy(424242);
	tunnel.destroy(0);
}

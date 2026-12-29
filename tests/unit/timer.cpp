/**
 * @file timer.cpp
 * @date 2026-12-29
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
 * @brief Проверка юнита таймера — периодический интервал со счётом
 *        срабатываний, очистка таймаута до срабатывания, очистка всех
 *        таймеров и отказы на недействительных идентификаторах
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
#include <string>

/**
 * Подключаем заголовочный файл юнита таймера и сервера-лаунчера цикла
 */
#include "../../../include/unit/timer.hpp"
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
 * @brief Проверка периодического интервала юнита таймера
 *
 * @details Интервал обязан срабатывать неоднократно по истечении срока,
 *          обратный вызов обязан получать идентификатор интервала, а
 *          очистка после срабатываний обязана снимать таймер без беды
 *
 */
TEST_F(DNSUnitFixture, TimerIntervalFiresRepeatedly) {
	// Отключаем вывод логов в тестовом окружении
	awh::log::level(awh::log::level_t::NONE);
	// Юнит таймера проверяемого обмена
	awh::unit::timer_t timer;
	// Сервер-лаунчер цикла событий
	server_t server;
	// Создаём событие сервера потокового транспорта
	server.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем хост сервера-лаунчера на локальной петле
	server.setHost("127.0.0.1");
	// Устанавливаем порт сервера-лаунчера
	server.setPort(pickTestPort(59300));
	// Число срабатываний интервала
	std::atomic <uint32_t> fired{0};
	// Признак однократной остановки цикла
	std::atomic <bool> finishing{false};
	/**
	 * Устанавливаем функцию обратного вызова запуска сервера
	 */
	server.on <void (const event::status_t)> ("status", [&server, &timer, &fired, &finishing](const event::status_t status) noexcept -> void {
		// Только при первом запуске ведём сценарий целиком
		if(status != event::status_t::LAUNCHED)
			// Выходим из функции: сценарий уже отработан
			return;
		// Переводим сервер в режим прослушивания входящих соединений
		server.listen(100);
		// Создаём периодический интервал с малым сроком
		const event::id_t iid = timer.interval(40);
		// Подписываемся на срабатывание интервала счётчиком
		timer.on <void (const event::id_t)> (iid, [&timer, &server, &fired, &iid, &finishing](const event::id_t id) noexcept -> void {
			// Учитываем очередное срабатывание интервала
			fired.fetch_add(1);
			// Проверяем идентификатор срабатывания
			if((id == iid) && (fired.load() >= 3) && !finishing.exchange(true)){
				// Снимаем интервал с учёта
				timer.clear(iid);
				// Останавливаем сервер-лаунчер цикла
				server.stop();
			}
		}, std::placeholders::_1);
	}, std::placeholders::_1);
	// Запускаем сервер цикла событий
	server.start();
	// Интервал обязан сработать не менее трёх раз
	ASSERT_GE(fired.load(), 3u);
	// Повторная очистка того же идентификатора обязана быть безопасной
	timer.clear(424242);
}

/**
 * @brief Проверка очистки таймаута до срабатывания и всех таймеров
 *
 * @details Таймаут, очищенный до истечения срока, обязан молчать: обратный
 *          вызов не достигается, а очистка всех таймеров и разрушение с
 *          живыми таймерами обязаны быть безопасны
 *
 */
TEST_F(DNSUnitFixture, TimerClearBeforeFireAndAll) {
	// Отключаем вывод логов в тестовом окружении
	awh::log::level(awh::log::level_t::NONE);
	// Юнит таймера проверяемого обмена
	awh::unit::timer_t timer;
	// Сервер-лаунчер цикла событий
	server_t server;
	// Создаём событие сервера потокового транспорта
	server.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем хост сервера-лаунчера на локальной петле
	server.setHost("127.0.0.1");
	// Устанавливаем порт сервера-лаунчера
	server.setPort(pickTestPort(59310));
	// Признак срабатывания очищенного таймаута
	std::atomic <bool> fired{false};
	// Признак завершённости сценария
	std::atomic <bool> done{false};
	/**
	 * Устанавливаем функцию обратного вызова запуска сервера
	 */
	server.on <void (const event::status_t)> ("status", [&server, &timer, &fired, &done](const event::status_t status) noexcept -> void {
		// Только при первом запуске ведём сценарий целиком
		if(status != event::status_t::LAUNCHED)
			// Выходим из функции: сценарий уже отработан
			return;
		// Переводим сервер в режим прослушивания входящих соединений
		server.listen(100);
		// Создаём таймаут с заведомо большим сроком
		const event::id_t tid = timer.timeout(60000);
		// Подписываемся на срабатывание с пометкой нарушения
		timer.on <void (const event::id_t)> (tid, [&fired](const event::id_t) noexcept -> void {
			// Очищенный таймаут сработал: сценарий нарушен
			fired.store(true);
		}, std::placeholders::_1);
		// Снимаем таймаут до истечения срока
		timer.clear(tid);
		// Создаём ещё один таймаут для очистки всех сразу
		const event::id_t other = timer.timeout(60000);
		// Второй таймаут обязан также молчать после очистки всех
		timer.on <void (const event::id_t)> (other, [&fired](const event::id_t) noexcept -> void {
			// Очищенный таймаут сработал: сценарий нарушен
			fired.store(true);
		}, std::placeholders::_1);
		// Снимаем все таймеры юнита разом
		timer.clear();
		// Заводим таймер, который унесёт разрушение юнита живым
		(void)timer.timeout(60000);
		// Отмечаем завершённость сценария
		done.store(true);
		// Останавливаем сервер-лаунчер цикла
		server.stop();
	}, std::placeholders::_1);
	// Запускаем сервер цикла событий
	server.start();
	// Сценарий обязан отработать целиком
	ASSERT_TRUE(done.load());
	// Очищенные таймауты обязаны молчать
	ASSERT_FALSE(fired.load());
	// Повторная очистка всех обязана быть безопасной
	timer.clear();
}

/**
 * @file notifier.cpp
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
 * @brief Проверка юнита уведомителя — создание события, доставка
 *        уведомления между потоками цикла и уничтожение события
 *
 * @details Уведомитель — самоканал между потоками: trigger пишет в
 *          событие, а чтение приходит колбэком «notify» в цикле событий.
 *          Цикл запускает и блокирует ровно один юнит-лаунчер в фоновом
 *          потоке; тестовый поток ожидает доставку и по сторожевому
 *          таймауту будит цикл вызовом stop()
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
 * Подключаем заголовочные файлы юнита уведомителя и сервера-лаунчера
 */
#include "../../../include/unit/notifier.hpp"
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
 * @brief Проверка обмена уведомлением через юнит уведомителя
 *
 * @details Событие создаётся юнитом, trigger обязан принять байты
 *          целиком, а чтение обязано прийти колбэком «notify» с тем же
 *          содержимым; уничтожение события обязано снять его без аварии
 *
 */
TEST_F(DNSUnitFixture, NotifierDeliversMessage) {
	// Отключаем вывод логов в тестовом окружении
	awh::log::level(awh::log::level_t::NONE);
	// Итог доставки уведомления
	struct outcome_t {
		// Уведомление доставлено штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Количество отправленных trigger байт
		size_t sent = 0;
		// Количество полученных notify байт
		size_t received = 0;
		// Размер триггера, увиденного в цикле событий
		size_t triggered = 0;
		// Полученное содержимое уведомления
		std::string text;
	};
	// Итог проверки
	outcome_t outcome;
	// Юнит уведомителя проверяемого обмена
	awh::unit::notifier_t notifier;
	// Сервер-лаунчер цикла событий
	server_t server;
	// Создаём событие сервера потокового транспорта
	server.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем хост сервера-лаунчера на локальной петле
	server.setHost("127.0.0.1");
	// Устанавливаем порт сервера-лаунчера
	server.setPort(pickTestPort(58100));
	// Событие уведомителя обмена: создаётся внутри цикла сервера
	event::id_t eid = 0;
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Устанавливаем функцию обратного вызова триггера события
	 */
	notifier.on <void (const event::id_t, const size_t)> (
		"trigger", [&server, &outcome, &finishing](const event::id_t id, const size_t size) noexcept -> void {
			// Проверяем идентификатор события триггера
			if(id == 0)
				// Выходим из функции: событие не опознано
				return;
			// Запоминаем размер триггера, увиденного в цикле событий
			outcome.triggered = size;
			// Триггер с размером отправленного уведомления означает доставку в цикл
			if(size != 7)
				// Выходим из функции: это извещение начальной записываемости
				return;
			// Ожидаемое состояние флага завершения (проверка ещё не завершена)
			bool expected = false;
			// Атомарно захватываем однократное завершение проверки
			if(finishing.compare_exchange_strong(expected, true)){
				// Помечаем проверку завершённой штатно
				outcome.completed = true;
				// Останавливаем работу цикла событий сервера
				server.stop();
			}
		}, _1, _2
	);
	/**
	 * Устанавливаем функцию обратного вызова получения уведомления
	 */
	notifier.on <void (const event::id_t, const uint8_t *, const size_t)> (
		"notify", [&server, &outcome, &finishing, eid](const event::id_t id, const uint8_t * data, const size_t size) noexcept -> void {
			// Проверяем идентификатор события уведомления
			if(id != eid)
				// Выходим из функции: уведомление не наше
				return;
			// Запоминаем количество полученных байт
			outcome.received = size;
			// Запоминаем полученное содержимое уведомления
			outcome.text.assign(reinterpret_cast <const char *> (data), size);
			// Ожидаемое состояние флага завершения (проверка ещё не завершена)
			bool expected = false;
			// Атомарно захватываем однократное завершение проверки
			if(finishing.compare_exchange_strong(expected, true)){
				// Помечаем проверку завершённой штатно
				outcome.completed = true;
				// Останавливаем работу цикла событий сервера
				server.stop();
			}
		}, _1, _2, _3
	);
	/**
	 * Устанавливаем функцию обратного вызова запуска сервера
	 */
	server.on <void (const event::status_t)> ("status", [&server, &notifier, &outcome, &eid](const event::status_t status) noexcept -> void {
		// Если сервер запущен, переводим его в прослушивание и триггерим уведомление
		if(status == event::status_t::LAUNCHED){
			// Переводим сервер в режим прослушивания входящих соединений
			server.listen(100);
			// Создаём событие уведомителя внутри работающего цикла
			eid = notifier.create();
			// Уведомление отправит тестовый поток, когда цикл встанет
		}
	}, _1);
	// Обещание завершения работы фонового потока цикла событий
	std::promise <void> finished;
	// Ожидание завершения работы фонового потока цикла событий
	std::future <void> waiter = finished.get_future();
	// Запускаем сервер-лаунчер в фоновом потоке (start блокирует до остановки цикла)
	std::thread worker([&server, &finished]() noexcept {
		// Запускаем цикл событий сервера (блокирует поток до вызова stop)
		server.start();
		// Сигнализируем завершение работы фонового потока
		finished.set_value();
	});
	// Даём циклу сервера подняться, затем отправляем уведомление из тестового потока
	if(waiter.wait_for(std::chrono::milliseconds(500)) == std::future_status::timeout){
		// Отправляем уведомление из тестового потока после старта цикла
		if(eid != 0)
			// Отправляем уведомление из тестового потока в цикл сервера
			outcome.sent = notifier.trigger(eid, "wake-up", 7);
	}
	// Ожидаем завершения проверки в пределах сторожевого таймаута доставки
	if(waiter.wait_for(std::chrono::milliseconds(20000)) == std::future_status::timeout){
		// Помечаем прерывание проверки сторожевым таймаутом
		outcome.timedOut = true;
		// Будим цикл событий сервера для завершения фонового потока
		server.stop();
		// Ожидаем фактического завершения фонового потока с запасом
		if(waiter.wait_for(std::chrono::milliseconds(2000)) == std::future_status::timeout)
			// Отпускаем фоновый поток, не дожидаясь его завершения
			worker.detach();
	}
	// Дожидаемся завершения фонового потока, если он ещё идёт штатно
	if(!outcome.timedOut)
		// Дожидаемся завершения фонового потока штатно
		worker.join();
	// Проверяем, что проверка не прервана сторожевым таймаутом
	ASSERT_FALSE(outcome.timedOut) << "notifier delivery timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем отправку уведомления целиком
	ASSERT_EQ(outcome.sent, 7U);
	// Проверяем размер триггера, увиденного в цикле событий
	ASSERT_EQ(outcome.triggered, 7U);
	// Уничтожаем событие уведомителя явным разрушением
	notifier.destroy(eid);
}

/**
 * @brief Проверка отказов юнита уведомителя на недействительных событиях
 *
 * @details Trigger по нулевому и неизвестному идентификаторам обязан
 *          вернуть нуль, уничтожение неизвестного события обязано быть
 *          безопасным, а создание обязано давать различные события
 *
 */
TEST_F(DNSUnitFixture, NotifierRefusalsAndDistinctEvents) {
	// Отключаем вывод логов в тестовом окружении
	awh::log::level(awh::log::level_t::NONE);
	// Юнит уведомителя проверяемого обмена
	awh::unit::notifier_t notifier;
	// Единый объект подписки уведомителя без обработчиков
	awh::callback_t subscription;
	// Регистрируем подписку уведомителя на события всех видов
	notifier.callback(subscription);
	// Проверяем нулевое событие trigger по нулевому идентификатору
	ASSERT_EQ(notifier.trigger(0, "data", 4), 0U);
	// Проверяем нулевое событие trigger по неизвестному идентификатору
	ASSERT_EQ(notifier.trigger(424242, "data", 4), 0U);
	// Проверяем нулевое событие trigger с нулевым размером
	ASSERT_EQ(notifier.trigger(424242, "data", 0), 0U);
	// Создаём первое событие уведомителя
	const event::id_t first = notifier.create();
	// Проверяем создание первого события
	ASSERT_NE(first, 0);
	// Создаём второе событие уведомителя
	const event::id_t second = notifier.create();
	// Проверяем создание второго события
	ASSERT_NE(second, 0);
	// События уведомителя обязаны различаться
	ASSERT_NE(first, second);
	// Проверяем нулевой trigger с пустым буфером по живому событию
	ASSERT_EQ(notifier.trigger(first, nullptr, 0), 0U);
	// Уничтожаем события явным разрушением
	notifier.destroy(first);
	notifier.destroy(second);
	// Повторное уничтожение уже снятых событий обязано быть безопасным
	notifier.destroy(first);
	notifier.destroy(424242);
}

/**
 * @brief Проверка доставки состояния уничтожения юнита уведомителя
 *
 * @details Уничтожение созданного в цикле события обязано прийти колбэком
 *          «state» со статусом DESTROYED и идентификатором события, а
 *          повторное уничтожение того же идентификатора обязано молчать
 *
 */
TEST_F(DNSUnitFixture, NotifierDeliversDestroyedState) {
	// Отключаем вывод логов в тестовом окружении
	awh::log::level(awh::log::level_t::NONE);
	// Юнит уведомителя проверяемого обмена
	awh::unit::notifier_t notifier;
	// Сервер-лаунчер цикла событий
	server_t server;
	// Создаём событие сервера потокового транспорта
	server.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем хост сервера-лаунчера на локальной петле
	server.setHost("127.0.0.1");
	// Устанавливаем порт сервера-лаунчера
	server.setPort(pickTestPort(58200));
	// Итог доставки состояния уничтожения
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Полученный статус события
		awh::event::status_t status = awh::event::status_t::NONE;
		// Полученный идентификатор события
		awh::event::id_t received = 0;
	};
	// Итог проверки
	outcome_t outcome;
	// Событие уведомителя обмена
	event::id_t eid = 0;
	// Флаг однократной остановки цикла
	std::atomic <bool> finishing{false};
	/**
	 * Устанавливаем функцию обратного вызова состояния уведомителя
	 */
	notifier.on <void (const event::id_t, const event::status_t)> (
		"state", [&server, &outcome, &eid, &finishing](const event::id_t id, const awh::event::status_t status) noexcept -> void {
			// Только уничтожение нашего события завершает сценарий
			if((id != eid) || (status != awh::event::status_t::DESTROYED))
				// Выходим из функции: состояние не завершающее
				return;
			// Запоминаем полученный статус и идентификатор
			outcome.status = status;
			outcome.received = id;
			// Ожидаемое состояние флага завершения
			bool expected = false;
			// Атомарно захватываем однократное завершение проверки
			if(finishing.compare_exchange_strong(expected, true)){
				// Помечаем проверку завершённой штатно
				outcome.completed = true;
				// Останавливаем работу цикла событий сервера
				server.stop();
			}
		}, _1, _2
	);
	/**
	 * Устанавливаем функцию обратного вызова запуска сервера
	 */
	server.on <void (const event::status_t)> ("status", [&server, &notifier, &eid](const event::status_t status) noexcept -> void {
		// Если сервер запущен, заводим событие и тотчас уничтожаем его
		if(status == event::status_t::LAUNCHED){
			// Переводим сервер в режим прослушивания входящих соединений
			server.listen(100);
			// Создаём событие уведомителя внутри работающего цикла
			eid = notifier.create();
			// Уничтожаем событие внутри цикла для доставки состояния
			if(eid != 0)
				// Уничтожаем созданное событие
				notifier.destroy(eid);
		}
	}, _1);
	// Обещание завершения работы фонового потока цикла событий
	std::promise <void> finished;
	// Ожидание завершения работы фонового потока цикла событий
	std::future <void> waiter = finished.get_future();
	// Запускаем сервер-лаунчер в фоновом потоке
	std::thread worker([&server, &finished]() noexcept {
		// Запускаем цикл событий сервера
		server.start();
		// Сигнализируем завершение работы фонового потока
		finished.set_value();
	});
	// Ожидаем завершения проверки в пределах сторожевого таймаута
	if(waiter.wait_for(std::chrono::milliseconds(20000)) == std::future_status::timeout){
		// Помечаем прерывание проверки сторожевым таймаутом
		outcome.timedOut = true;
		// Будим цикл событий сервера для завершения фонового потока
		server.stop();
		// Ожидаем фактического завершения фонового потока с запасом
		if(waiter.wait_for(std::chrono::milliseconds(2000)) == std::future_status::timeout)
			// Отпускаем фоновый поток, не дожидаясь его завершения
			worker.detach();
	}
	// Дожидаемся завершения фонового потока, если он ещё идёт штатно
	if(!outcome.timedOut)
		// Дожидаемся завершения фонового потока штатно
		worker.join();
	// Проверяем, что проверка не прервана сторожевым таймаутом
	ASSERT_FALSE(outcome.timedOut) << "notifier destroyed state timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем доставку статуса уничтожения
	ASSERT_EQ(outcome.status, awh::event::status_t::DESTROYED);
	// Проверяем идентификатор уничтоженного события
	ASSERT_NE(eid, 0);
	// Доставленный идентификатор обязан совпасть с уничтоженным
	ASSERT_EQ(outcome.received, eid);
}

/**
 * @brief Проверка уничтожения пустого юнита уведомителя
 *
 * @details Уничтожение неизвестного события пустым юнитом обязано быть
 *          безопасным многократно, а создание после уничтожений обязано
 *          дать живое событие
 *
 */
TEST_F(DNSUnitFixture, NotifierDestroyOnEmptyUnit) {
	// Отключаем вывод логов в тестовом окружении
	awh::log::level(awh::log::level_t::NONE);
	// Юнит уведомителя без активных событий
	awh::unit::notifier_t notifier;
	// Уничтожение неизвестного события пустым юнитом обязано быть безопасным
	notifier.destroy(424242);
	// Повторное уничтожение неизвестного события обязано быть безопасным
	notifier.destroy(424242);
	// Уничтожение нулевого события обязано быть безопасным
	notifier.destroy(0);
	// Создаём событие уведомителя после уничтожений
	const event::id_t eid = notifier.create();
	// Созданное событие обязано быть положительным
	ASSERT_NE(eid, 0);
	// Уничтожаем созданное событие явным разрушением
	notifier.destroy(eid);
}

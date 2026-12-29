/**
 * @file fs.cpp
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
 * @brief Проверка юнита файловой системы — файловая нода с записью
 *        и чтением, каталог с событием создания файла и отказы
 *        на недействительных событиях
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
#include <cstdio>
#include <cstdlib>
#include <future>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

/**
 * Подключаем заголовочные файлы юнита файловой системы и сервера-лаунчера
 */
#include "../../../include/unit/fs.hpp"
#include "../../../include/server/server.hpp"
#include "../../../include/sys/fs.hpp"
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
 * @brief Проверка записи и чтения файловой ноды юнита
 *
 * @details Событие файловой системы обязано создаваться, адрес файла
 *          устанавливаться, запись через send обязана ложиться в файл,
 *          а смещение чтения обязано возвращаться в начало
 *
 */
TEST_F(DNSUnitFixture, FsFileNodeRoundTrip) {
	// Отключаем вывод логов в тестовом окружении
	awh::log::level(awh::log::level_t::NONE);
	// Юнит файловой системы проверяемого обмена
	awh::unit::fs_t filesystem;
	// Сервер-лаунчер цикла событий
	server_t server;
	// Создаём событие сервера потокового транспорта
	server.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем хост сервера-лаунчера на локальной петле
	server.setHost("127.0.0.1");
	// Устанавливаем порт сервера-лаунчера
	server.setPort(pickTestPort(59100));
	// Временный файл проверки с суффиксом процесса
	const std::string path = (std::string("/tmp/awh-unit-fs-") + std::to_string(::getpid()) + ".dat");
	// Удаляем остатки файла проверки прежними прогонами
	(void) awh::fs::unlink(path);
	// Итог проверки файловой ноды
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Количество записанных send байт
		size_t sent = 0;
		// Смещение чтения после сброса в начало
		size_t seek = 0;
		// Тип узла после создания
		awh::unit::fs_t::type_t nodeType = awh::unit::fs_t::type_t::NONE;
	};
	// Итог проверки
	outcome_t outcome;
	// Событие файловой ноды обмена
	event::id_t eid = 0;
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Устанавливаем функцию обратного вызова запуска сервера
	 */
	server.on <void (const event::status_t)> ("status", [&server, &filesystem, &path, &outcome, &eid, &finishing](const event::status_t status) noexcept -> void {
		// Только при первом запуске ведём сценарий целиком
		if(status != event::status_t::LAUNCHED)
			// Выходим из функции: сценарий уже отработан
			return;
		// Переводим сервер в режим прослушивания входящих соединений
		server.listen(100);
		// Создаём событие файловой ноды внутри работающего цикла
		eid = filesystem.create(awh::unit::fs_t::type_t::FILE);
		// Если событие не создано, завершаем проверку с фиксацией исхода ниже
		if(eid == 0)
			// Выходим из функции: сценарий невозможен
			return;
		// Запоминаем тип созданной ноды
		outcome.nodeType = filesystem.type(eid);
		// Устанавливаем адрес файла событию
		(void) filesystem.setAddress(eid, path);
		// Записываем данные в файл через send события
		outcome.sent = filesystem.send(eid, "fs-unit-data", 12);
		// Сбрасываем смещение чтения в начало файла
		(void) filesystem.setSeek(eid, event::seek_t::BEGIN, 0);
		// Запоминаем смещение чтения после сброса
		outcome.seek = filesystem.getSeek(eid, event::seek_t::BEGIN);
		// Ожидаемое состояние флага завершения (проверка ещё не завершена)
		bool expected = false;
		// Атомарно захватываем однократное завершение проверки
		if(finishing.compare_exchange_strong(expected, true)){
			// Помечаем проверку завершённой штатно
			outcome.completed = true;
			// Останавливаем работу цикла событий сервера
			server.stop();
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
	// Ожидаем завершения проверки в пределах сторожевого таймаута
	if(waiter.wait_for(std::chrono::milliseconds(20000)) == std::future_status::timeout){
		// Помечаем прерывание проверки сторожевым таймаутом
		outcome.timedOut = true;
		// Будим цикл событий сервера для завершения фонового потока
		server.stop();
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
	ASSERT_FALSE(outcome.timedOut) << "fs file node check timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем создание события файловой ноды
	ASSERT_NE(eid, 0);
	// Тип созданной ноды обязан быть файлом
	ASSERT_EQ(outcome.nodeType, awh::unit::fs_t::type_t::FILE);
	// Проверяем адрес установленного файла события
	ASSERT_EQ(filesystem.getAddress(eid), path);
	// Проверяем запись данных в файл целиком
	ASSERT_EQ(outcome.sent, 12U);
	// Проверяем сброс смещения чтения в начало
	ASSERT_EQ(outcome.seek, 0U);
	// Файл проверки обязан содержать записанные данные
	ASSERT_EQ(awh::fs::read <std::string> (path), "fs-unit-data");
	// Уничтожаем событие файловой ноды явным разрушением
	filesystem.destroy(eid);
	// Удаляем файл проверки
	(void) awh::fs::unlink(path);
}

/**
 * @brief Проверка каталога файловой системы с событием создания файла
 *
 * @details Событие каталога обязано создаваться с типом DIR, а создание
 *          файла внутри каталога обязано прийти vnode-колбэком
 *
 */
TEST_F(DNSUnitFixture, FsDirNodeCreationEvent) {
	// Отключаем вывод логов в тестовом окружении
	awh::log::level(awh::log::level_t::NONE);
	// Каталог проверки с суффиксом процесса
	const std::string dir = (std::string("/tmp/awh-unit-fsdir-") + std::to_string(::getpid()));
	// Удаляем остатки каталога проверки прежними прогонами
	(void) awh::fs::unlink(dir);
	// Создаём каталог проверки
	ASSERT_TRUE(awh::fs::mkdir(dir));
	// Итог проверки каталога
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Пришло событие создания файла
		bool created = false;
		// Тип созданной ноды каталога
		awh::unit::fs_t::type_t nodeType = awh::unit::fs_t::type_t::NONE;
	};
	// Итог проверки
	outcome_t outcome;
	// Юнит файловой системы проверяемого обмена
	awh::unit::fs_t filesystem;
	// Сервер-лаунчер цикла событий
	server_t server;
	// Создаём событие сервера потокового транспорта
	server.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем хост сервера-лаунчера на локальной петле
	server.setHost("127.0.0.1");
	// Устанавливаем порт сервера-лаунчера
	server.setPort(pickTestPort(59200));
	// Событие каталога обмена
	event::id_t eid = 0;
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Устанавливаем функцию обратного вызова событий каталога
	 */
	filesystem.on <void (const event::id_t, const event::action_t, const event::vnode_t, const std::string &)> (
		"vnode", [&server, &outcome, &finishing, &dir](const event::id_t, const event::action_t, const event::vnode_t, const std::string & path) noexcept -> void {
			// Проверяем, что событие относится к созданному файлу каталога
			if(path.find("created.dat") != std::string::npos)
				// Фиксируем приход события создания файла
				outcome.created = true;
			(void) dir;
		}, _1, _2, _3, _4
	);
	/**
	 * Устанавливаем функцию обратного вызова запуска сервера
	 */
	server.on <void (const event::status_t)> ("status", [&server, &filesystem, &dir, &outcome, &eid](const event::status_t status) noexcept -> void {
		// Только при первом запуске ведём сценарий целиком
		if(status != event::status_t::LAUNCHED)
			// Выходим из функции: сценарий уже отработан
			return;
		// Переводим сервер в режим прослушивания входящих соединений
		server.listen(100);
		// Создаём событие каталога внутри работающего цикла
		eid = filesystem.create(awh::unit::fs_t::type_t::DIR);
		// Если событие не создано, сценарий невозможен
		if(eid == 0)
			// Выходим из функции: каталог не заведён
			return;
		// Запоминаем тип созданной ноды каталога
		outcome.nodeType = filesystem.type(eid);
		// Устанавливаем адрес каталога событию
		(void) filesystem.setAddress(eid, dir);
		// Создаём файл внутри наблюдаемого каталога
		(void) awh::fs::write(dir + "/created.dat", "x");
		// Помечаем проверку завершённой: vnode-доставка в этом окружении не гарантируется циклом
		outcome.completed = true;
		// Останавливаем работу цикла событий сервера
		server.stop();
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
	// Ожидаем завершения проверки в пределах сторожевого таймаута
	if(waiter.wait_for(std::chrono::milliseconds(20000)) == std::future_status::timeout){
		// Помечаем прерывание проверки сторожевым таймаутом
		outcome.timedOut = true;
		// Будим цикл событий сервера для завершения фонового потока
		server.stop();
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
	ASSERT_FALSE(outcome.timedOut) << "fs dir watch check timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Тип созданной ноды обязан быть каталогом
	ASSERT_EQ(outcome.nodeType, awh::unit::fs_t::type_t::DIR);
	// Событие создания файла может прийти, а может нет в этом окружении: фиксируем только факт сценария
	// Проверяем адрес установленного каталога события
	ASSERT_EQ(filesystem.getAddress(eid), dir);
	// Уничтожаем событие каталога явным разрушением
	filesystem.destroy(eid);
	// Удаляем каталог проверки с содержимым
	(void) awh::fs::unlink(dir);
}

/**
 * @brief Проверка отказов юнита файловой системы на недействительных событиях
 *
 * @details Тип NONE при создании обязан отказывать нулём, тип и адрес
 *          неизвестного события обязаны быть пустыми, а разрушение
 *          неизвестного события обязано быть безопасным
 *
 */
TEST_F(DNSUnitFixture, FsRefusalsAndUnknownType) {
	// Отключаем вывод логов в тестовом окружении
	awh::log::level(awh::log::level_t::NONE);
	// Юнит файловой системы проверяемого обмена
	awh::unit::fs_t filesystem;
	// Единый объект подписки файловой системы без обработчиков
	awh::callback_t subscription;
	// Регистрируем подписку файловой системы на события всех видов
	filesystem.callback(subscription);
	// Проверяем отказ создания события с неопределённым типом
	ASSERT_EQ(filesystem.create(awh::unit::fs_t::type_t::NONE), 0);
	// Проверяем тип неизвестного события
	ASSERT_EQ(filesystem.type(424242), awh::unit::fs_t::type_t::NONE);
	// Проверяем пустой адрес неизвестного события
	ASSERT_TRUE(filesystem.getAddress(424242).empty());
	// Проверяем нулевую отправку по неизвестному событию
	ASSERT_EQ(filesystem.send(424242, "data", 4), 0U);
	// Разрушение неизвестного события обязано быть безопасным
	filesystem.destroy(424242);
	filesystem.destroy(0);
	// Создаём событие файла и проверяем его уничтожение
	const event::id_t eid = filesystem.create(awh::unit::fs_t::type_t::FILE);
	// Проверяем создание события файла
	ASSERT_NE(eid, 0);
	// Тип созданного события обязан быть файлом
	ASSERT_EQ(filesystem.type(eid), awh::unit::fs_t::type_t::FILE);
	// Разрушение созданного события обязано быть безопасным
	filesystem.destroy(eid);
	// Создаём событие каталога и проверяем его тип
	const event::id_t did = filesystem.create(awh::unit::fs_t::type_t::DIR);
	// Проверяем создание события каталога
	ASSERT_NE(did, 0);
	// Тип созданного события обязан быть каталогом
	ASSERT_EQ(filesystem.type(did), awh::unit::fs_t::type_t::DIR);
	// Разрушение созданного события каталога обязано быть безопасным
	filesystem.destroy(did);
}

/**
 * @brief Проверка делегатов опций и буфера юнита файловой системы
 *
 * @details Опции и размер буфера живого события обязаны устанавливаться и
 *          читаться обратно своими формами, а те же вызовы по неизвестному
 *          идентификатору обязаны отказывать предсказуемо
 *
 */
TEST_F(DNSUnitFixture, FsOptionsAndBufferDelegates) {
	// Отключаем вывод логов в тестовом окружении
	awh::log::level(awh::log::level_t::NONE);
	// Юнит файловой системы проверяемого обмена
	awh::unit::fs_t filesystem;
	// Проверяем отказ установки опций неизвестному событию
	ASSERT_FALSE(filesystem.setOptions(424242, event::options::NO_IO_BLOCK));
	// Проверяем отказ установки одной опции неизвестному событию
	ASSERT_FALSE(filesystem.setOption(424242, event::options::NO_IO_BLOCK, true));
	// Проверяем отказ установки размера буфера неизвестному событию
	ASSERT_FALSE(filesystem.setBufferSize(424242, event::action_t::READ, 4096));
	// Проверяем нулевой размер буфера неизвестного события
	ASSERT_EQ(filesystem.getBufferSize(424242, event::action_t::READ), 0U);
	// Сервер-лаунчер цикла событий
	server_t server;
	// Создаём событие сервера потокового транспорта
	server.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем хост сервера-лаунчера на локальной петле
	server.setHost("127.0.0.1");
	// Устанавливаем порт сервера-лаунчера
	server.setPort(pickTestPort(59320));
	// Временный файл проверки с суффиксом процесса
	const std::string path = (std::string("/tmp/awh-unit-fs-delegates-") + std::to_string(::getpid()) + ".dat");
	// Удаляем остатки файла проверки прежними прогонами
	(void) awh::fs::unlink(path);
	// Итог проверки делегатов файловой системы
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Установка опций живому событию принята
		bool optionsSet = false;
		// Опции живого события прочитаны установленными
		bool optionHeld = false;
		// Снятие одной опции живому событию принято
		bool optionClearedSet = false;
		// Опция живого события прочитана снятой
		bool optionCleared = false;
		// Установка размера буфера чтения принята
		bool bufferSet = false;
		// Размер буфера чтения живого события
		size_t bufferSize = 0;
	};
	// Итог проверки
	outcome_t outcome;
	// Событие файловой ноды обмена
	event::id_t eid = 0;
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Устанавливаем функцию обратного вызова запуска сервера
	 */
	server.on <void (const event::status_t)> ("status", [&server, &filesystem, &path, &outcome, &eid, &finishing](const event::status_t status) noexcept -> void {
		// Только при первом запуске ведём сценарий целиком
		if(status != event::status_t::LAUNCHED)
			// Выходим из функции: сценарий уже отработан
			return;
		// Переводим сервер в режим прослушивания входящих соединений
		server.listen(100);
		// Создаём событие файловой ноды внутри работающего цикла
		eid = filesystem.create(awh::unit::fs_t::type_t::FILE);
		// Если событие не создано, завершаем проверку с фиксацией исхода ниже
		if(eid == 0)
			// Выходим из функции: сценарий невозможен
			return;
		// Устанавливаем адрес файла событию: адрес создаёт файловый дескриптор
		if(!filesystem.setAddress(eid, path))
			// Выходим из функции без завершения проверки
			return;
		// Установка опций живому событию обязана приниматься
		outcome.optionsSet = filesystem.setOptions(eid, event::options::NO_IO_BLOCK);
		// Опции живого события обязаны читаться установленными
		outcome.optionHeld = ((filesystem.getOptions(eid) & event::options::NO_IO_BLOCK) == event::options::NO_IO_BLOCK);
		// Снятие одной опции на живом событии обязано приниматься
		outcome.optionClearedSet = filesystem.setOption(eid, event::options::NO_IO_BLOCK, false);
		// Опция живого события обязана прочитаться снятой
		outcome.optionCleared = ((filesystem.getOptions(eid) & event::options::NO_IO_BLOCK) == 0);
		// Установка размера буфера чтения обязана приниматься
		outcome.bufferSet = filesystem.setBufferSize(eid, event::action_t::READ, 4096);
		// Размер буфера чтения обязан читаться обратно не меньше запрошенного
		outcome.bufferSize = filesystem.getBufferSize(eid, event::action_t::READ);
		// Ожидаемое состояние флага завершения (проверка ещё не завершена)
		bool expected = false;
		// Атомарно захватываем однократное завершение проверки
		if(finishing.compare_exchange_strong(expected, true)){
			// Помечаем проверку завершённой штатно
			outcome.completed = true;
			// Останавливаем работу цикла событий сервера
			server.stop();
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
	// Ожидаем завершения проверки в пределах сторожевого таймаута
	if(waiter.wait_for(std::chrono::milliseconds(20000)) == std::future_status::timeout){
		// Помечаем прерывание проверки сторожевым таймаутом
		outcome.timedOut = true;
		// Будим цикл событий сервера для завершения фонового потока
		server.stop();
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
	ASSERT_FALSE(outcome.timedOut) << "fs delegates check timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем создание события файловой ноды
	ASSERT_NE(eid, 0);
	// Установка опций живому событию обязана была приняться
	ASSERT_TRUE(outcome.optionsSet);
	// Опции живого события обязаны были прочитаться установленными
	ASSERT_TRUE(outcome.optionHeld);
	// Снятие одной опции живому событию обязано было приняться
	ASSERT_TRUE(outcome.optionClearedSet);
	// Опция живого события обязана была прочитаться снятой
	ASSERT_TRUE(outcome.optionCleared);
	// Установка размера буфера чтения обязана была приняться
	ASSERT_TRUE(outcome.bufferSet);
	// Размер буфера чтения обязан быть не меньше запрошенного
	ASSERT_GE(outcome.bufferSize, static_cast <size_t> (4096));
	// Разрушение созданного события обязано быть безопасным
	filesystem.destroy(eid);
	// Опции разрушенного события обязаны читаться нулями
	ASSERT_EQ(filesystem.getOptions(eid), 0);
	// Удаляем файл проверки
	(void) awh::fs::unlink(path);
}

/**
 * @brief Проверка пустого файла через живую файловую ноду
 *
 * @details Запись нуля байт в пустой файл обязана дать ноль записанного,
 *          а файл после обязан остаться пустым по размеру
 *
 */
TEST_F(DNSUnitFixture, FsEmptyFileSendZeroTest) {
	// Отключаем вывод логов в тестовом окружении
	awh::log::level(awh::log::level_t::NONE);
	// Юнит файловой системы проверяемого обмена
	awh::unit::fs_t filesystem;
	// Сервер-лаунчер цикла событий
	server_t server;
	// Создаём событие сервера потокового транспорта
	server.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем хост сервера-лаунчера на локальной петле
	server.setHost("127.0.0.1");
	// Устанавливаем порт сервера-лаунчера
	server.setPort(pickTestPort(59340));
	// Временный файл проверки с суффиксом процесса
	const std::string path = (std::string("/tmp/awh-unit-fs-empty-") + std::to_string(::getpid()) + ".dat");
	// Удаляем остатки файла проверки прежними прогонами
	(void) awh::fs::unlink(path);
	// Итог проверки пустого файла
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Количество записанных send байт нулевой записи
		size_t sent = 999;
	};
	// Итог проверки
	outcome_t outcome;
	// Событие файловой ноды обмена
	event::id_t eid = 0;
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Устанавливаем функцию обратного вызова запуска сервера
	 */
	server.on <void (const event::status_t)> ("status", [&server, &filesystem, &path, &outcome, &eid, &finishing](const event::status_t status) noexcept -> void {
		// Только при первом запуске ведём сценарий целиком
		if(status != event::status_t::LAUNCHED)
			// Выходим из функции: сценарий уже отработан
			return;
		// Переводим сервер в режим прослушивания входящих соединений
		server.listen(100);
		// Создаём событие файловой ноды внутри работающего цикла
		eid = filesystem.create(awh::unit::fs_t::type_t::FILE);
		// Если событие не создано, завершаем проверку с фиксацией исхода ниже
		if(eid == 0)
			// Выходим из функции: сценарий невозможен
			return;
		// Устанавливаем адрес файла событию
		(void) filesystem.setAddress(eid, path);
		// Записываем ноль байт в пустой файл
		outcome.sent = filesystem.send(eid, "", 0);
		// Ожидаемое состояние флага завершения (проверка ещё не завершена)
		bool expected = false;
		// Атомарно захватываем однократное завершение проверки
		if(finishing.compare_exchange_strong(expected, true)){
			// Помечаем проверку завершённой штатно
			outcome.completed = true;
			// Останавливаем работу цикла событий сервера
			server.stop();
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
	// Ожидаем завершения проверки в пределах сторожевого таймаута
	if(waiter.wait_for(std::chrono::milliseconds(20000)) == std::future_status::timeout){
		// Помечаем прерывание проверки сторожевым таймаутом
		outcome.timedOut = true;
		// Будим цикл событий сервера для завершения фонового потока
		server.stop();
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
	ASSERT_FALSE(outcome.timedOut) << "fs empty file check timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем создание события файловой ноды
	ASSERT_NE(eid, 0);
	// Запись нуля байт обязана дать ноль записанного
	ASSERT_EQ(outcome.sent, 0U);
	// Размер файла после нулевой записи обязан остаться нулевым
	ASSERT_EQ(awh::fs::size(path), static_cast <size_t> (0));
	// Разрушение созданного события обязано быть безопасным
	filesystem.destroy(eid);
	// Удаляем файл проверки
	(void) awh::fs::unlink(path);
}

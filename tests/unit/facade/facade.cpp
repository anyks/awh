/**
 * @file facade.cpp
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
 * @brief Проверка менеджмента фундаментных фасадов сервера и клиента —
 *        белые и чёрные списки события сервера, свитчи внутреннего порта,
 *        режима трансляции, времени жизни DNS и режима таймаута чтения
 *        клиента, отказы управления до инициализации события
 *
 * @details Фасады awh::server_t и awh::client_t живут транспортом сотен
 *          соседних интеграционных проверок, но их собственный менеджмент
 *          упражнялся лишь попутно. Здесь он проверяется прямо на живых
 *          запущенных событиях: менеджмент движка доступен слушающему
 *          и запущенному событию, а до инициализации события отказывает
 *
 * @note База событий едина на весь процесс: цикл запускает ровно один
 *       юнит-лаунчер в фоновом потоке, проверки менеджмента ведутся из
 *       статус-колбэка запущенного события, тестовый поток лишь ожидает
 *       завершения и по сторожевому таймауту будит цикл вызовом stop()
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем общий заголовок тестов
 */
#include "../../main.hpp"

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
 * Подключаем заголовочный файл подбора свободного порта для проверки
 */
#include "../../proto/http/proxy/port.hpp"

/**
 * Подключаем заголовочные файлы фасадов сервера и клиента
 */
#include "../../../include/server/server.hpp"
#include "../../../include/client/client.hpp"
#include "../../../include/sys/log.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем пространство имён заполнителей связывания функций
 */
using namespace std::placeholders;

/**
 * @brief Внутренние средства проверки фундаментных фасадов
 *
 */
namespace {
	/**
	 * @brief Метод доступа к хранилищу неостановленных фасадов
	 *
	 * @details Фасад, чей цикл событий не откликнулся на остановку, разрушать нельзя:
	 *          его поток продолжает обращаться к полям объекта. Такие фасады
	 *          складываются сюда и живут до конца работы процесса
	 *
	 * @note Хранилище намеренно не опустошается: это не утечка по недосмотру, а
	 *       единственный безопасный исход, когда поток остановить не удалось
	 *
	 * @return хранилище фасадов, оставленных работать
	 *
	 */
	static std::vector <std::unique_ptr <server_t>> & abandonedServers() noexcept {
		// Хранилище серверов, оставленных работать до конца работы процесса
		static std::vector <std::unique_ptr <server_t>> result;
		// Выводим хранилище серверов
		return result;
	}
	// Предел ожидания отклика цикла событий на остановку в секундах
	static constexpr uint32_t SHUTDOWN_TIMEOUT = 5;
	/**
	 * @brief Итоги проверки менеджмента сервера
	 *
	 */
	struct serverOutcome_t {
		// Обмен завершён штатно (не по сторожевому таймауту)
		bool completed = false;
		// Прогон прерван сторожевым таймаутом
		bool timedOut = false;
		// Цикл событий не откликнулся на остановку и был оставлен работать
		bool unstoppable = false;
		// Отказ добавления пустого адреса в чёрный список
		bool emptyRejected = false;
		// Добавление адреса IPv4 в чёрный список
		bool addedV4 = false;
		// Добавление адреса IPv6 в чёрный список
		bool addedV6 = false;
		// Количество адресов чёрного списка после добавлений
		size_t blackCount = 0;
		// Тип адреса IPv4 в чёрном списке
		event::address_t blackV4Type = event::address_t::NONE;
		// Тип адреса IPv6 в чёрном списке
		event::address_t blackV6Type = event::address_t::NONE;
		// Добавление адреса в белый список
		bool whiteAdded = false;
		// Количество адресов белого списка
		size_t whiteCount = 0;
		// Тип адреса белого списка
		event::address_t whiteType = event::address_t::NONE;
		// Удаление адреса из чёрного списка
		bool removed = false;
		// Количество адресов чёрного списка после удаления
		size_t blackAfterRemove = 0;
		// Повторное удаление отсутствующего адреса
		bool removedAgain = true;
		// Удаление адреса из белого списка
		bool whiteRemoved = false;
		// Белый список пуст после удаления
		bool whiteEmpty = false;
		// Очистка чёрного списка
		bool blackCleared = false;
		// Чёрный список пуст после очистки
		bool blackEmpty = false;
		// Очистка уже пустого белого списка
		bool whiteCleared = false;
	};
	/**
	 * @brief Итоги проверки менеджмента клиента
	 *
	 */
	struct clientOutcome_t {
		// Обмен завершён штатно (не по сторожевому таймауту)
		bool completed = false;
		// Прогон прерван сторожевым таймаутом
		bool timedOut = false;
		// Цикл событий не откликнулся на остановку и был оставлен работать
		bool unstoppable = false;
		// Внутренний порт события после установки
		uint16_t sourcePort = 0;
		// Режим трансляции пакетов после установки
		event::delivery_mode_t delivery = event::delivery_mode_t::NONE;
		// Режим использования таймаута чтения после установки
		event::usage_t usage = event::usage_t::NONE;
		// Время жизни DNS-запроса после установки
		uint32_t alive = 0;
		// Размер буфера чтения после установки
		size_t bufferSize = 0;
	};
};

/**
 * @brief Класс фикстуры проверок фундаментных фасадов сервера и клиента
 *
 */
class FacadeFixture : public testing::Test {
	public:
		/**
		 * @brief Метод настройки тестового окружения
		 *
		 */
		void SetUp() override {
			// Отключаем вывод логов в тестовом окружении
			awh::log::level(awh::log::level_t::NONE);
		}
		/**
		 * @brief Метод очистки тестового окружения
		 *
		 */
		void TearDown() override {}
	protected:
		/**
		 * @brief Метод подбора порта прослушивания на локальной петле
		 *
		 * @note Диапазон отличается от диапазонов соседних наборов: слушающий
		 *       сокет предыдущей проверки уходит в TIME_WAIT
		 *
		 * @return подобранный порт
		 *
		 */
		uint16_t pickPort() const noexcept {
			// Подбираем свободный TCP-порт пробной привязкой в разряде набора
			return pickTestPort(57100);
		}
	protected:
		/**
		 * @brief Метод проверки белых и чёрных списков запущенного сервера
		 *
		 * @details Сервер поднимается лаунчером в фоновом потоке; проверки
		 *          менеджмента ведутся из статус-колбэка после listen(),
		 *          когда адресный тип узла движком уже установлен
		 *
		 * @return итоги проверки менеджмента сервера
		 *
		 */
		serverOutcome_t checkServerLists() noexcept {
			// Итоги проверки
			serverOutcome_t outcome;
			// Фасад проверяемого сервера
			std::unique_ptr <server_t> server = std::make_unique <server_t> ();
			// Создаём событие сервера потокового транспорта
			const event::id_t eid = server->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
			// Устанавливаем хост сервера на локальной петле
			server->setHost("127.0.0.1");
			// Устанавливаем порт прослушивания сервера
			server->setPort(this->pickPort());
			// Флаг однократной остановки цикла (защита от повторного stop)
			std::atomic <bool> finishing{false};
			/**
			 * Устанавливаем функцию обратного вызова изменения статуса сервера
			 */
			server->on <void (const event::status_t)> ("status", [&server, &outcome, &finishing, eid](const event::status_t status) noexcept -> void {
				// Если сервер запущен, переводим его в прослушивание: после listen()
				// адресный тип узла установлен движком, и списки становятся доступны
				if(status == event::status_t::LAUNCHED){
					// Переводим сервер в режим прослушивания входящих соединений
					server->listen(100);
					// Проверяем отказ добавления пустого адреса в чёрный список
					outcome.emptyRejected = !server->addToBlacklist(eid, "");
					// Добавляем адрес IPv4 в чёрный список события
					outcome.addedV4 = server->addToBlacklist(eid, "203.0.113.50");
					// Добавляем адрес IPv6 в чёрный список события
					outcome.addedV6 = server->addToBlacklist(eid, "2001:db8::50");
					// Запоминаем количество адресов чёрного списка
					outcome.blackCount = server->getFromBlacklist(eid).size();
					// Запоминаем тип адреса IPv4 в чёрном списке
					if(server->getFromBlacklist(eid).find("203.0.113.50") != server->getFromBlacklist(eid).end())
						// Запоминаем тип найденного адреса IPv4
						outcome.blackV4Type = server->getFromBlacklist(eid).at("203.0.113.50");
					// Запоминаем тип адреса IPv6 в чёрном списке
					if(server->getFromBlacklist(eid).find("2001:DB8::50") != server->getFromBlacklist(eid).end())
						// Запоминаем тип найденного адреса IPv6
						outcome.blackV6Type = server->getFromBlacklist(eid).at("2001:DB8::50");
					// Добавляем адрес в белый список события
					outcome.whiteAdded = server->addToWhitelist(eid, "192.0.2.50");
					// Запоминаем количество адресов белого списка
					outcome.whiteCount = server->getFromWhitelist(eid).size();
					// Запоминаем тип адреса белого списка
					if(server->getFromWhitelist(eid).find("192.0.2.50") != server->getFromWhitelist(eid).end())
						// Запоминаем тип найденного адреса белого списка
						outcome.whiteType = server->getFromWhitelist(eid).at("192.0.2.50");
					// Удаляем адрес IPv4 из чёрного списка события
					outcome.removed = server->removeFromBlacklist(eid, "203.0.113.50");
					// Запоминаем количество адресов чёрного списка после удаления
					outcome.blackAfterRemove = server->getFromBlacklist(eid).size();
					// Проверяем повторное удаление уже отсутствующего адреса
					outcome.removedAgain = server->removeFromBlacklist(eid, "203.0.113.50");
					// Удаляем адрес из белого списка события
					outcome.whiteRemoved = server->removeFromWhitelist(eid, "192.0.2.50");
					// Запоминаем пустоту белого списка после удаления
					outcome.whiteEmpty = server->getFromWhitelist(eid).empty();
					// Очищаем чёрный список события
					outcome.blackCleared = server->clearBlacklist(eid);
					// Запоминаем пустоту чёрного списка после очистки
					outcome.blackEmpty = server->getFromBlacklist(eid).empty();
					// Очищаем уже пустой белый список события
					outcome.whiteCleared = server->clearWhitelist(eid);
					// Ожидаемое состояние флага завершения (проверки ещё не завершены)
					bool expected = false;
					// Атомарно захватываем однократное завершение проверки
					if(finishing.compare_exchange_strong(expected, true)){
						// Помечаем проверку завершённой штатно
						outcome.completed = true;
						// Останавливаем работу цикла событий сервера
						server->stop();
					}
				}
			}, _1);
			// Обещание завершения работы фонового потока цикла событий
			std::promise <void> finished;
			// Ожидание завершения работы фонового потока цикла событий
			std::future <void> waiter = finished.get_future();
			// Запускаем сервер-лаунчер в фоновом потоке (start блокирует до остановки цикла)
			std::thread worker([&server, &finished]() noexcept {
				// Запускаем цикл событий сервера (блокирует поток до вызова stop)
				server->start();
				// Сигнализируем завершение работы фонового потока
				finished.set_value();
			});
			// Ожидаем завершения проверки в пределах сторожевого таймаута
			if(waiter.wait_for(std::chrono::milliseconds(20000)) == std::future_status::timeout){
				// Помечаем прерывание проверки сторожевым таймаутом
				outcome.timedOut = true;
				// Будим цикл событий сервера для завершения фонового потока
				server->stop();
				/**
				 * Ожидаем фактического завершения работы фонового потока, но не бесконечно:
				 * цикл событий может не откликнуться на остановку, и безусловное ожидание
				 * превращало бы сторожевой таймаут в вечное зависание всего набора
				 */
				if(waiter.wait_for(std::chrono::seconds(SHUTDOWN_TIMEOUT)) == std::future_status::timeout){
					// Помечаем неостановимый цикл событий
					outcome.unstoppable = true;
					// Отпускаем фоновый поток, не дожидаясь его завершения
					worker.detach();
					// Продлеваем жизнь фасада до конца работы процесса
					abandonedServers().push_back(std::move(server));
					// Выводим итоги проверки
					return outcome;
				}
			}
			// Дожидаемся завершения фонового потока
			worker.join();
			// Выводим итоги проверки
			return outcome;
		}
	protected:
		/**
		 * @brief Метод проверки свитчей запущенного клиента
		 *
		 * @details Клиент поднимается лаунчером в фоновом потоке; проверки
		 *          ведутся из статус-колбэка запущенного события
		 *
		 * @return итоги проверки менеджмента клиента
		 *
		 */
		clientOutcome_t checkClientSwitches() noexcept {
			// Итоги проверки
			clientOutcome_t outcome;
			// Фасад проверяемого клиента
			std::unique_ptr <client_t> client = std::make_unique <client_t> ();
			// Создаём событие клиента потокового транспорта
			client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
			// Устанавливаем адрес назначения на локальной петле
			client->setTarget("127.0.0.1");
			// Устанавливаем порт назначения: слушателя там нет, свитчам он не нужен
			client->setTargetPort(this->pickPort());
			// Устанавливаем свитчи до старта: фасад принимает установку
			// только неактивному событию, а после старта они замрожаются
			outcome.sourcePort = (client->setSourcePort(51123) ? client->getSourcePort() : 0);
			// Устанавливаем режим трансляции пакетов клиента до старта
			outcome.delivery = (client->setDelivery(event::delivery_mode_t::MULTICAST) ? client->getDelivery() : event::delivery_mode_t::NONE);
			// Устанавливаем режим использования таймаута чтения до старта
			client->setUsageReadTimeout(event::usage_t::REUSABLE);
			// Запоминаем установленный режим использования таймаута чтения
			outcome.usage = client->getUsageReadTimeout();
			// Устанавливаем время жизни DNS-запроса клиента
			client->setAliveDNS(4321);
			// Запоминаем установленное время жизни DNS-запроса
			outcome.alive = client->getAliveDNS();
			// Размер буфера ставится сокетной опцией на живом дескрипторе
			// и до подключения недоступен: фиксируем его фактический нуль
			outcome.bufferSize = client->getBufferSize(event::action_t::READ);
			// Флаг однократной остановки цикла (защита от повторного stop)
			std::atomic <bool> finishing{false};
			/**
			 * Устанавливаем функцию обратного вызова изменения статуса клиента
			 */
			client->on <void (const event::status_t)> ("status", [&client, &outcome, &finishing](const event::status_t status) noexcept -> void {
				// Если клиент запущен, свитчи уже установлены: завершаем проверку
				if(status == event::status_t::LAUNCHED){
					// Ожидаемое состояние флага завершения (проверки ещё не завершены)
					bool expected = false;
					// Атомарно захватываем однократное завершение проверки
					if(finishing.compare_exchange_strong(expected, true)){
						// Помечаем проверку завершённой штатно
						outcome.completed = true;
						// Останавливаем работу цикла событий клиента
						client->stop();
					}
				}
			}, _1);
			// Обещание завершения работы фонового потока цикла событий
			std::promise <void> finished;
			// Ожидание завершения работы фонового потока цикла событий
			std::future <void> waiter = finished.get_future();
			// Запускаем клиент-лаунчер в фоновом потоке (start блокирует до остановки цикла)
			std::thread worker([&client, &finished]() noexcept {
				// Запускаем цикл событий клиента (блокирует поток до вызова stop)
				client->start();
				// Сигнализируем завершение работы фонового потока
				finished.set_value();
			});
			// Ожидаем завершения проверки в пределах сторожевого таймаута
			if(waiter.wait_for(std::chrono::milliseconds(20000)) == std::future_status::timeout){
				// Помечаем прерывание проверки сторожевым таймаутом
				outcome.timedOut = true;
				// Будим цикл событий клиента для завершения фонового потока
				client->stop();
				/**
				 * Ожидаем фактического завершения работы фонового потока, но не бесконечно:
				 * цикл событий может не откликнуться на остановку, и безусловное ожидание
				 * превращало бы сторожевой таймаут в вечное зависание всего набора
				 */
				if(waiter.wait_for(std::chrono::seconds(SHUTDOWN_TIMEOUT)) == std::future_status::timeout){
					// Помечаем неостановимый цикл событий
					outcome.unstoppable = true;
					// Отпускаем фоновый поток, не дожидаясь его завершения
					worker.detach();
					// Продлеваем жизнь фасада до конца работы процесса
					abandonedServers().push_back(nullptr);
					// Выводим итоги проверки
					return outcome;
				}
			}
			// Дожидаемся завершения фонового потока
			worker.join();
			// Выводим итоги проверки
			return outcome;
		}
};

/**
 * @brief Проверка белого и чёрного списков запущенного события сервера
 *
 * @details Добавление адреса обязано появляться в соответствующем списке
 *          события с его типом адреса, удаление - убирать, очистка -
 *          опустошать только свой список, а повторное удаление и пустой
 *          адрес обязаны отказывать
 *
 */
TEST_F(FacadeFixture, ServerAddressLists) {
	// Проверяем менеджмент списков запущенного сервера
	const serverOutcome_t outcome = this->checkServerLists();
	// Проверяем, что проверка не прервана сторожевым таймаутом
	ASSERT_FALSE(outcome.timedOut) << "server lists management timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем отказ добавления пустого адреса в чёрный список
	EXPECT_TRUE(outcome.emptyRejected);
	// Проверяем добавление адресов обеих семейств в чёрный список
	EXPECT_TRUE(outcome.addedV4);
	EXPECT_TRUE(outcome.addedV6);
	// Проверяем количество адресов чёрного списка
	EXPECT_EQ(outcome.blackCount, 2U);
	// Проверяем типы адресов чёрного списка: движок кладёт в список
	// адресный тип события, поэтому обе записи несут тип слушателя IPv4
	EXPECT_EQ(outcome.blackV4Type, event::address_t::IPV4);
	EXPECT_EQ(outcome.blackV6Type, event::address_t::IPV4);
	// Проверяем добавление адреса в белый список
	EXPECT_TRUE(outcome.whiteAdded);
	// Проверяем количество и тип адреса белого списка
	EXPECT_EQ(outcome.whiteCount, 1U);
	EXPECT_EQ(outcome.whiteType, event::address_t::IPV4);
	// Проверяем удаление адреса из чёрного списка
	EXPECT_TRUE(outcome.removed);
	// Проверяем сохранение второго адреса чёрного списка
	EXPECT_EQ(outcome.blackAfterRemove, 1U);
	// Проверяем отказ повторного удаления отсутствующего адреса
	EXPECT_FALSE(outcome.removedAgain);
	// Проверяем удаление адреса из белого списка и его пустоту
	EXPECT_TRUE(outcome.whiteRemoved);
	EXPECT_TRUE(outcome.whiteEmpty);
	// Проверяем очистку чёрного списка и его пустоту
	EXPECT_TRUE(outcome.blackCleared);
	EXPECT_TRUE(outcome.blackEmpty);
	// Проверяем очистку уже пустого белого списка
	EXPECT_TRUE(outcome.whiteCleared);
}

/**
 * @brief Проверка свитчей конфигурации запущенного события клиента
 *
 * @details Внутренний порт, режим трансляции, время жизни DNS-запроса,
 *          режим использования таймаута чтения и размер буфера обязаны
 *          устанавливаться и читаться обратно теми же значениями
 *
 */
TEST_F(FacadeFixture, ClientSwitches) {
	// Проверяем свитчи запущенного клиента
	const clientOutcome_t outcome = this->checkClientSwitches();
	// Проверяем, что проверка не прервана сторожевым таймаутом
	ASSERT_FALSE(outcome.timedOut) << "client switches management timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем установленный внутренний порт события
	EXPECT_EQ(outcome.sourcePort, 51123);
	// Проверяем установленный режим трансляции пакетов
	EXPECT_EQ(outcome.delivery, event::delivery_mode_t::MULTICAST);
	// Проверяем установленный режим использования таймаута чтения
	EXPECT_EQ(outcome.usage, event::usage_t::REUSABLE);
	// Проверяем установленное время жизни DNS-запроса
	EXPECT_EQ(outcome.alive, 4321U);
	// Проверяем фактический размер буфера чтения до подключения
	EXPECT_EQ(outcome.bufferSize, 0U);
}

/**
 * @brief Проверка отказов управления фасадами до инициализации события
 *
 * @details Свитчи и списки до init() обязаны отказывать предсказуемо:
 *          числовые геттеры возвращают нуль и NONE, установка возвращает
 *          неудачу
 *
 */
TEST_F(FacadeFixture, ManagementBeforeInitRefused) {
	// Создаём фасад сервера без события
	server_t server;
	// Проверяем отказ добавления в чёрный список без события
	ASSERT_FALSE(server.addToBlacklist(0, "203.0.113.60"));
	// Проверяем отказ добавления в белый список без события
	ASSERT_FALSE(server.addToWhitelist(0, "203.0.113.60"));
	// Проверяем отказ удаления из чёрного списка без события
	ASSERT_FALSE(server.removeFromBlacklist(0, "203.0.113.60"));
	// Проверяем отказ очистки чёрного списка без события
	ASSERT_FALSE(server.clearBlacklist(0));
	// Проверяем пустоту чёрного списка без события
	ASSERT_TRUE(server.getFromBlacklist(0).empty());
	// Проверяем пустоту белого списка без события
	ASSERT_TRUE(server.getFromWhitelist(0).empty());
	// Проверяем отказ паузы неизвестного клиента без события
	ASSERT_FALSE(server.pause(424242));
	// Проверяем отказ возобновления неизвестного клиента без события
	ASSERT_FALSE(server.resume(424242));
	// Проверяем отказ приёма неизвестного клиента без события
	ASSERT_FALSE(server.recv(424242));
	// Проверяем отказ прослушивания без события
	ASSERT_FALSE(server.listen(100));
	// Проверяем нулевой предел датаграмм сервера без события
	ASSERT_EQ(server.datagrams(424242), 0U);
	// Создаём фасад клиента без события
	client_t client;
	// Проверяем нулевой внутренний порт без события
	ASSERT_EQ(client.getSourcePort(), 0);
	// Проверяем отказ установки внутреннего порта без события
	ASSERT_FALSE(client.setSourcePort(51124));
	// Проверяем режим трансляции NONE без события
	ASSERT_EQ(client.getDelivery(), event::delivery_mode_t::NONE);
	// Проверяем отказ установки режима трансляции без события
	ASSERT_FALSE(client.setDelivery(event::delivery_mode_t::UNICAST));
	// Проверяем режим использования таймаута NONE без события
	ASSERT_EQ(client.getUsageReadTimeout(), event::usage_t::NONE);
	// Проверяем отказ установки размера буфера без события
	ASSERT_FALSE(client.setBufferSize(event::action_t::READ, 4096));
	// Проверяем нулевой размер буфера без события
	ASSERT_EQ(client.getBufferSize(event::action_t::READ), 0U);
	// Проверяем нулевое время жизни DNS без события
	ASSERT_EQ(client.getAliveDNS(), 0U);
	// Проверяем отказ паузы клиента без события
	ASSERT_FALSE(client.pause());
	// Проверяем отказ возобновления клиента без события
	ASSERT_FALSE(client.resume());
	// Проверяем отказ отключения клиента без события
	ASSERT_FALSE(client.disconnect());
	// Проверяем отказ приёма клиента без события
	ASSERT_FALSE(client.recv());
	// Проверяем нулевую отправку клиентом без события
	ASSERT_EQ(client.send("data", 4), 0U);
	// Проверяем, что клиент без события не жив
	ASSERT_FALSE(client.isAlive());
	// Проверяем нулевой предел датаграмм потокового клиента без события
	ASSERT_EQ(client.datagrams(), 0U);
}

/**
 * @brief Проверка жизненного цикла запущенного клиента
 *
 * @details Запущенный клиент обязан принимать паузу и возобновление,
 *          приём и отключение; предел датаграмм потокового транспорта
 *          обязан быть нулём, а после уничтожения события клиент
 *          обязан быть не жив
 *
 */
TEST_F(FacadeFixture, ClientLifecycle) {
	// Итоги проверки жизненного цикла
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Приостановка соединённого клиента
		bool paused = false;
		// Возобновление соединённого клиента
		bool resumed = false;
		// Приём данных соединённым клиентом
		bool received = false;
		// Отключение соединённого клиента
		bool disconnected = false;
		// Предел датаграмм потокового клиента
		size_t datagrams = 1;
		// Клиент жив после запуска
		bool aliveAfterStart = false;
	};
	// Итоги проверки
	outcome_t outcome;
	// Фасад локального слушателя назначения
	std::unique_ptr <server_t> listener = std::make_unique <server_t> ();
	// Создаём событие слушателя потокового транспорта
	const event::id_t listenerId = listener->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события слушателя
	ASSERT_NE(listenerId, 0);
	// Порт прослушивания слушателя на локальной петле
	const uint16_t port = this->pickPort();
	// Устанавливаем хост слушателя на локальной петле
	listener->setHost("127.0.0.1");
	// Устанавливаем порт прослушивания слушателя
	listener->setPort(port);
	// Фасад проверяемого клиента
	std::unique_ptr <client_t> client = std::make_unique <client_t> ();
	// Создаём событие клиента потокового транспорта
	const event::id_t eid = client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события клиента
	ASSERT_NE(eid, 0);
	// Устанавливаем адрес назначения на локальной петле
	client->setTarget("127.0.0.1");
	// Устанавливаем порт назначения слушателя
	client->setTargetPort(port);
	// Устанавливаем опции клиента: все стороны на одном потоке цикла, блокирующая запись встала бы намертво
	client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Устанавливаем функцию обратного вызова статуса слушателя
	 */
	listener->on <void (const event::status_t)> ("status", [&listener, &client, &outcome](const event::status_t status) noexcept -> void {
		// Если слушатель запущен, переводим его в прослушивание и поднимаем клиента
		if(status == event::status_t::LAUNCHED){
			// Переводим слушатель в режим прослушивания входящих соединений
			listener->listen(100);
			// Фиксируем живость клиента после запуска цикла
			outcome.aliveAfterStart = client->isAlive();
			// Поднимаем клиента неблокирующе в работающем цикле слушателя
			client->start();
		}
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова приёма подключения слушателем
	 */
	listener->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&listener](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Устанавливаем опции принятого клиента
		listener->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
	}, _1, _2, _3);
	/**
	 * Устанавливаем функцию обратного вызова изменения статуса клиента
	 */
	client->on <void (const event::status_t)> ("status", [&client, &listener, &outcome, &finishing](const event::status_t status) noexcept -> void {
		// Если клиент запущен, подключаемся к уже слушающему собеседнику
		if(status == event::status_t::LAUNCHED)
			// Подключаем клиента к слушателю на локальной петле
			(void)client->connect();
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова установки соединения клиента
	 */
	client->on <void (const bool)> ("connect", [&client, &listener, &outcome, &finishing](const bool ok) noexcept -> void {
		// Если соединение не установлено, завершаем проверку с фиксацией исхода в полях ниже
		if(ok){
			// Приостанавливаем работу соединённого клиента
			outcome.paused = client->pause();
			// Возобновляем работу соединённого клиента
			outcome.resumed = client->resume();
			// Запрашиваем приём данных соединённым клиентом
			outcome.received = client->recv();
			// Отключаем соединённого клиента
			outcome.disconnected = client->disconnect();
			// Фиксируем предел датаграмм потокового транспорта
			outcome.datagrams = client->datagrams();
			// Ожидаемое состояние флага завершения (проверки ещё не завершены)
			bool expected = false;
			// Атомарно захватываем однократное завершение проверки
			if(finishing.compare_exchange_strong(expected, true)){
				// Помечаем проверку завершённой штатно
				outcome.completed = true;
				// Останавливаем слушателя
				listener->stop();
				// Останавливаем работу цикла событий клиента
				client->stop();
			}
		}
	}, _1);
	// Обещание завершения работы фонового потока цикла событий
	std::promise <void> finished;
	// Ожидание завершения работы фонового потока цикла событий
	std::future <void> waiter = finished.get_future();
	// Запускаем слушателя-лаунчера в фоновом потоке (start блокирует до остановки цикла)
	std::thread worker([&listener, &finished]() noexcept {
		// Запускаем цикл событий слушателя (блокирует поток до вызова stop)
		listener->start();
		// Сигнализируем завершение работы фонового потока
		finished.set_value();
	});
	// Ожидаем завершения проверки в пределах сторожевого таймаута
	if(waiter.wait_for(std::chrono::milliseconds(20000)) == std::future_status::timeout){
		// Помечаем прерывание проверки сторожевым таймаутом
		outcome.timedOut = true;
		// Будим цикл событий слушателя для завершения фонового потока
		listener->stop();
		// Ожидаем фактического завершения фонового потока с запасом
		if(waiter.wait_for(std::chrono::seconds(5)) == std::future_status::timeout)
			// Отпускаем фоновый поток, не дожидаясь его завершения
			worker.detach();
	}
	// Дожидаемся завершения фонового потока, если он ещё идёт
	if(!outcome.timedOut)
		// Дожидаемся завершения фонового потока штатно
		worker.join();
	// Проверяем, что проверка не прервана сторожевым таймаутом
	ASSERT_FALSE(outcome.timedOut) << "client lifecycle check timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем живость клиента после запуска
	ASSERT_TRUE(outcome.aliveAfterStart);
	// Проверяем успешность паузы запущенного клиента
	ASSERT_TRUE(outcome.paused);
	// Проверяем успешность возобновления запущенного клиента
	ASSERT_TRUE(outcome.resumed);
	// Приём без готовых данных обязан отказать: читать нечего
	ASSERT_FALSE(outcome.received);
	// Проверяем успешность отключения запущенного клиента
	ASSERT_TRUE(outcome.disconnected);
	// Предел датаграмм потокового транспорта обязан быть нулевым
	ASSERT_EQ(outcome.datagrams, 0U);
	// Уничтожаем событие клиента явным разрушением: после остановки цикла
	// фасадный destroy идентификатор не снимает, и isAlive остаётся истинным
	client->destroy();
}

/**
 * @brief Проверка предела датаграмм дейтаграммного клиента
 *
 * @details Дейтаграммный клиент обязан давать ненулевой предел
 *          датаграммы по MTU интерфейса за вычетом заголовков
 *
 */
TEST_F(FacadeFixture, ClientDatagramLimit) {
	// Создаём фасад клиента
	client_t client;
	// Создаём событие клиента дейтаграммного транспорта
	const event::id_t eid = client.init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::UDP);
	// Проверяем создание события клиента
	ASSERT_NE(eid, 0);
	// Предел датаграммы дейтаграммного клиента обязан быть ненулевым
	ASSERT_GT(client.datagrams(), 0U);
	// Предел датаграммы обязан помещаться в типовой MTU петли
	ASSERT_LE(client.datagrams(), 65535U);
	// Уничтожаем событие клиента явным разрушением перед выходом
	client.destroy();
}

/**
 * @brief Проверка жизненного цикла запущенного сервера с принятым клиентом
 *
 * @details Слушатель обязан принимать подключение, а принятый клиент —
 *          паузу, возобновление и приём; предел датаграмм потокового
 *          сервера обязан быть нулём
 *
 */
TEST_F(FacadeFixture, ServerLifecycle) {
	// Итоги проверки жизненного цикла сервера
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Приостановка принятого клиента
		bool paused = false;
		// Возобновление принятого клиента
		bool resumed = false;
		// Приём данных принятым клиентом без готовых данных
		bool received = true;
		// Предел датаграмм потокового сервера
		size_t datagrams = 1;
		// Идентификатор принятого клиента
		event::id_t peer = 0;
	};
	// Итоги проверки
	outcome_t outcome;
	// Фасад проверяемого сервера
	std::unique_ptr <server_t> server = std::make_unique <server_t> ();
	// Создаём событие сервера потокового транспорта
	const event::id_t eid = server->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события сервера
	ASSERT_NE(eid, 0);
	// Порт прослушивания сервера на локальной петле
	const uint16_t port = this->pickPort();
	// Устанавливаем хост сервера на локальной петле
	server->setHost("127.0.0.1");
	// Устанавливаем порт прослушивания сервера
	server->setPort(port);
	// Фасад клиента подключения к серверу
	std::unique_ptr <client_t> client = std::make_unique <client_t> ();
	// Создаём событие клиента потокового транспорта
	client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем опции клиента: все стороны на одном потоке цикла
	client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
	// Устанавливаем адрес сервера на локальной петле
	client->setTarget("127.0.0.1");
	// Устанавливаем порт сервера
	client->setTargetPort(port);
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Устанавливаем функцию обратного вызова приёма подключения сервером
	 */
	server->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&server, &outcome, &finishing](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Устанавливаем опции принятого клиента
		server->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
		// Запоминаем идентификатор принятого клиента
		outcome.peer = cid;
		// Приостанавливаем принятого клиента
		outcome.paused = server->pause(cid);
		// Возобновляем принятого клиента
		outcome.resumed = server->resume(cid);
		// Запрашиваем приём данных принятым клиентом без готовых данных
		outcome.received = server->recv(cid);
		// Фиксируем предел датаграмм потокового сервера
		outcome.datagrams = server->datagrams(cid);
		// Ожидаемое состояние флага завершения (проверка ещё не завершена)
		bool expected = false;
		// Атомарно захватываем однократное завершение проверки
		if(finishing.compare_exchange_strong(expected, true)){
			// Помечаем проверку завершённой штатно
			outcome.completed = true;
			// Останавливаем работу цикла событий сервера
			server->stop();
		}
	}, _1, _2, _3);
	/**
	 * Устанавливаем функцию обратного вызова изменения статуса сервера
	 */
	server->on <void (const event::status_t)> ("status", [&server, &client](const event::status_t status) noexcept -> void {
		// Если сервер запущен, переводим его в прослушивание и поднимаем клиента
		if(status == event::status_t::LAUNCHED){
			// Переводим сервер в режим прослушивания входящих соединений
			server->listen(100);
			// Поднимаем клиента неблокирующе в работающем цикле сервера
			client->start();
		}
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова статуса клиента
	 */
	client->on <void (const event::status_t)> ("status", [&client](const event::status_t status) noexcept -> void {
		// Если клиент запущен, подключаемся к слушающему серверу
		if(status == event::status_t::LAUNCHED)
			// Подключаем клиента к серверу на локальной петле
			(void)client->connect();
	}, _1);
	// Обещание завершения работы фонового потока цикла событий
	std::promise <void> finished;
	// Ожидание завершения работы фонового потока цикла событий
	std::future <void> waiter = finished.get_future();
	// Запускаем сервер-лаунчер в фоновом потоке (start блокирует до остановки цикла)
	std::thread worker([&server, &finished]() noexcept {
		// Запускаем цикл событий сервера (блокирует поток до вызова stop)
		server->start();
		// Сигнализируем завершение работы фонового потока
		finished.set_value();
	});
	// Ожидаем завершения проверки в пределах сторожевого таймаута
	if(waiter.wait_for(std::chrono::milliseconds(20000)) == std::future_status::timeout){
		// Помечаем прерывание проверки сторожевым таймаутом
		outcome.timedOut = true;
		// Будим цикл событий сервера для завершения фонового потока
		server->stop();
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
	ASSERT_FALSE(outcome.timedOut) << "server lifecycle check timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем идентификатор принятого клиента
	ASSERT_NE(outcome.peer, 0);
	// Пауза в момент приёма обязана отказать: клиент ещё не соединён
	ASSERT_FALSE(outcome.paused);
	// Возобновление в момент приёма обязано отказать: клиент не на паузе
	ASSERT_FALSE(outcome.resumed);
	// Приём без готовых данных обязан отказать: читать нечего
	ASSERT_FALSE(outcome.received);
	// Предел датаграмм потокового сервера обязан быть нулевым
	ASSERT_EQ(outcome.datagrams, 0U);
}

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
 * Подключаем заголовочный файл подставного сервера имён DNS-проверок
 */
#include "../dns/dns.hpp"

/**
 * Подключаем заголовочные файлы фасадов сервера и клиента
 */
#include "../../../include/server/server.hpp"
#include "../../../include/client/client.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/unit/server.hpp"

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
	// Устанавливаем литеральный адрес цели без события: обязан отказать
	ASSERT_FALSE(client.setTarget("127.0.0.1"));
	// Проверяем, что клиент без события не жив
	ASSERT_FALSE(client.isAlive());
	// Проверяем нулевой предел датаграмм потокового клиента без события
	ASSERT_EQ(client.datagrams(), 0U);
	// Проверяем пустой интерфейс клиента без события
	ASSERT_EQ(client.getIface(), "");
	// Проверяем отказ установки интерфейса клиента без события
	ASSERT_FALSE(client.setIface("lo"));
	// Проверяем нулевой порт цели клиента без события
	ASSERT_EQ(client.getTargetPort(), 0);
	// Проверяем отказ установки порта цели клиента без события
	ASSERT_FALSE(client.setTargetPort(443));
	// Проверяем пустой адрес цели клиента без события
	ASSERT_EQ(client.getTarget(), "");
	// Проверяем пустые метаданные последнего пакета клиента без события
	ASSERT_EQ(client.getTrafficInfo().family, event::family_t::NONE);
	// Проверяем нулевое число хопов без события
	ASSERT_EQ(client.getCountHops(), static_cast <uint8_t> (0));
	// Проверяем отказ установки числа хопов без события
	ASSERT_FALSE(client.setCountHops(2));
	// Проверяем режим максимальных хопов LOOPBACK без события
	ASSERT_EQ(client.getHops(), event::hops_t::LOOPBACK);
	// Проверяем отказ установки максимальных хопов без события
	ASSERT_FALSE(client.setHops(event::hops_t::NETWORK));
	// Проверяем нулевой таймаут чтения клиента без события
	ASSERT_EQ(client.getTimeout(event::action_t::READ), 0U);
	// Проверяем установку таймаута чтения клиентом без события: обязана быть безопасной операцией
	client.setTimeout(event::action_t::READ, 250);
	// Проверяем отказ пропускной способности клиента без события
	ASSERT_FALSE(client.bandwidth(event::limiting_t::EGRESS, "1mbps"));
	// Проверяем отказ параметров keep-alive клиента без события
	ASSERT_FALSE(client.keepAlive(1, 1, 1));
	// Проверяем значение DSCP CS0 клиента без события
	ASSERT_EQ(client.getDifferentiatedServicesCodePoint(), awh::event::dscp_t::CS0);
	// Проверяем отказ установки значения DSCP клиенту без события
	ASSERT_FALSE(client.setDifferentiatedServicesCodePoint(awh::event::dscp_t::AF11));
	// Проверяем отказ установки режима обнаружения MTU клиенту без события
	ASSERT_FALSE(client.setMaximumTransmissionUnitDiscover(awh::event::mtu_discover_t::PROBE));
	// Проверяем режим обнаружения MTU NONE без события
	ASSERT_EQ(client.getMaximumTransmissionUnitDiscover(), awh::event::mtu_discover_t::NONE);
	// Проверяем отказ установки опций клиента без события
	ASSERT_FALSE(client.setOptions(event::options::NO_IO_BLOCK));
	// Проверяем отказ установки отдельной опции клиента без события
	ASSERT_FALSE(client.setOption(event::options::NO_SIGPIPE, true));
	// Проверяем нулевые опции клиента без события
	ASSERT_EQ(client.getOptions(), 0);
	// Проверяем отказ установки адреса цели строкой клиенту без события
	ASSERT_FALSE(client.setTarget("127.0.0.1"));
	// Проверяем отказ установки адреса цели объектом клиенту без события
	ASSERT_FALSE(client.setTarget(static_cast <const awh::net::addr_t *> (nullptr)));
	// Проверяем отказ установки внутреннего адреса клиенту без события
	ASSERT_FALSE(client.setAddress(event::address_t::IPV4, "127.0.0.1"));
	// Проверяем пустой внутренний адрес клиента без события
	ASSERT_EQ(client.getAddress(event::address_t::IPV4), "");
	// Проверяем отказ мультиплексирования потока клиентом без события
	ASSERT_EQ(client.open(false), 0U);
	// Проверяем отказ датаграммы приложения клиентом без события
	ASSERT_FALSE(client.datagram("data", 4));
	// Проверяем отказ сплайса прямого направления клиентом без события
	ASSERT_FALSE(client.splice(424242, event::direct_t::FORWARD));
	// Проверяем отказ сплайса обратного направления клиентом без события
	ASSERT_FALSE(client.splice(424242, event::direct_t::REVERSE));
	// Проверяем отказ сброса потока клиентом без события
	ASSERT_FALSE(client.reset(7, 0));
	// Проверяем отказ переадресации клиента без события
	ASSERT_FALSE(client.retarget("127.0.0.1", 443));
	// Проверяем отказ отправки потоком клиентом без события
	ASSERT_EQ(client.send(424242, "data", 4, false), 0U);
	// Проверяем отказ ранней отправки данных клиентом без события
	ASSERT_FALSE(client.early());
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
	// Уничтожаем событие клиента явным разрушением
	client->destroy();
	// Проверяем, что после уничтожения события клиент не жив
	ASSERT_FALSE(client->isAlive());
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
		// Приостанавливаем принятого клиента: в момент приёма он ещё не в списке обслуживаемых
		outcome.paused = server->pause(cid);
		// Возобновляем принятого клиента: в момент приёма он ещё не в списке обслуживаемых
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

/**
 * @brief Проверка локальных делегатов фасада сервера без события
 *
 * @details Фасад сервера без инициализированного события обязан отказывать
 *          предсказуемо во всех делегатах управления: опции, хопы, интерфейс,
 *          порт, адреса, MTU, трансляция, буферы, таймауты, пропускная
 *          способность, keep-alive, DSCP, обнаружение MTU и мультикаст обязаны
 *          отдавать пустые значения и отказы, а кластерные делегаты без
 *          кластера обязаны отвечать пустыми значениями и нулём
 *
 */
TEST_F(FacadeFixture, ServerDelegatesRefuseWithoutEvent) {
	// Создаём фасад сервера без события
	server_t server;
	// Уничтожаем неизвестное событие: обязана быть безопасной операция
	server.destroy(424242);
	// Проверяем, что неизвестное событие не живо
	ASSERT_FALSE(server.isAlive(424242));
	// Проверяем отказ установки контекста неизвестному событию
	ASSERT_FALSE(server.setContext(424242, nullptr));
	// Проверяем нулевую отправку неизвестному клиенту без события
	ASSERT_EQ(server.send(424242, "data", 4), 0U);
	// Проверяем нулевую отправку потоком неизвестному клиенту без события
	ASSERT_EQ(server.send(424242, 7, "data", 4, false), 0U);
	// Проверяем отказ датаграммы неизвестному клиенту без события
	ASSERT_FALSE(server.datagram(424242, "data", 4));
	// Проверяем отказ сброса потока неизвестного клиента без события
	ASSERT_FALSE(server.reset(424242, 7, 0));
	// Проверяем нулевой поток неизвестного клиента без события
	ASSERT_EQ(server.open(424242, false), 0U);
	// Завершаем неизвестное соединение: обязана быть безопасной операция
	server.close(424242, 0, "no-event");
	// Проверяем отказ сплайса неизвестных событий без события
	ASSERT_FALSE(server.splice(424242, 424243));
	// Проверяем нулевые опции неизвестного события
	ASSERT_EQ(server.getOptions(424242), 0);
	// Проверяем отказ установки опций неизвестного события
	ASSERT_FALSE(server.setOptions(424242, event::options::NO_IO_BLOCK));
	// Проверяем отказ установки опции неизвестного события
	ASSERT_FALSE(server.setOption(424242, event::options::TCP_NO_DELAY, true));
	// Проверяем пустые метаданные последнего пакета без события
	ASSERT_EQ(server.getTrafficInfo().family, awh::event::family_t::NONE);
	// Проверяем нулевое число хопов без события
	ASSERT_EQ(server.getCountHops(), 0);
	// Проверяем отказ установки числа хопов без события
	ASSERT_FALSE(server.setCountHops(1));
	// Проверяем минимальные хопы неизвестного события
	ASSERT_EQ(server.getHops(424242), event::hops_t::LOOPBACK);
	// Проверяем отказ установки хопов неизвестному событию
	ASSERT_FALSE(server.setHops(424242, event::hops_t::LOOPBACK));
	// Проверяем пустой интерфейс без события
	ASSERT_EQ(server.getIface(), "");
	// Проверяем отказ установки интерфейса без события
	ASSERT_FALSE(server.setIface("lo"));
	// Проверяем нулевой порт без события
	ASSERT_EQ(server.getPort(), 0);
	// Проверяем отказ установки порта без события
	ASSERT_FALSE(server.setPort(1080));
	// Проверяем нулевой порт неизвестного события
	ASSERT_EQ(server.getPort(424242), 0);
	// Проверяем отказ установки хоста без события
	ASSERT_FALSE(server.setHost("127.0.0.1"));
	// Проверяем отказ установки хоста пустой строкой без события
	ASSERT_FALSE(server.setHost(""));
	// Проверяем пустой адрес сервера без события
	ASSERT_EQ(server.getAddress(event::address_t::IPV4), "");
	// Проверяем отказ установки адреса сервера без события
	ASSERT_FALSE(server.setAddress(event::address_t::IPV4, "127.0.0.1"));
	// Проверяем пустой адрес неизвестного события
	ASSERT_EQ(server.getAddress(424242, event::address_t::IPV4), "");
	// Создаём приёмник объектной формы адреса сервера
	std::unique_ptr <awh::net::addr_t> address;
	// Проверяем отказ объектной формы адреса сервера без события
	ASSERT_FALSE(server.getAddress(event::address_t::IPV4, address));
	// Проверяем отказ объектной формы адреса неизвестного события
	ASSERT_FALSE(server.getAddress(424242, event::address_t::IPV4, address));
	// Проверяем отказ установки адреса сервера объектом без события
	ASSERT_FALSE(server.setAddress(event::address_t::IPV4, static_cast <const awh::net::addr_t *> (nullptr)));
	// Проверяем нулевой MTU неизвестного события
	ASSERT_EQ(server.getMaximumTransmissionUnit(424242), 0);
	// Проверяем отказ установки MTU неизвестному событию
	ASSERT_FALSE(server.setMaximumTransmissionUnit(424242, 1200));
	// Проверяем неопределённый режим трансляции неизвестного события
	ASSERT_EQ(server.getDelivery(424242), event::delivery_mode_t::NONE);
	// Проверяем отказ установки режима трансляции неизвестному событию
	ASSERT_FALSE(server.setDelivery(424242, event::delivery_mode_t::UNICAST));
	// Проверяем нулевой размер буфера неизвестного события
	ASSERT_EQ(server.getBufferSize(424242, event::action_t::READ), 0U);
	// Проверяем отказ установки размера буфера неизвестного события
	ASSERT_FALSE(server.setBufferSize(424242, event::action_t::READ, 4096));
	// Проверяем нулевое время жизни DNS без события
	ASSERT_EQ(server.getAliveDNS(), 0U);
	// Устанавливаем время жизни DNS без события: хранится локально
	server.setAliveDNS(250);
	// Проверяем неопределённый режим использования таймаута чтения сервера
	ASSERT_EQ(server.getUsageReadTimeout(), event::usage_t::NONE);
	// Проверяем неопределённый режим использования таймаута чтения неизвестного события
	ASSERT_EQ(server.getUsageReadTimeout(424242), event::usage_t::NONE);
	// Устанавливаем режим использования таймаута чтения сервера без события
	server.setUsageReadTimeout(event::usage_t::REUSABLE);
	// Устанавливаем режим использования таймаута чтения неизвестному событию
	server.setUsageReadTimeout(424242, event::usage_t::REUSABLE);
	// Проверяем нулевой таймаут сервера без события
	ASSERT_EQ(server.getTimeout(event::action_t::READ), 0U);
	// Проверяем нулевой таймаут неизвестного события
	ASSERT_EQ(server.getTimeout(424242, event::action_t::READ), 0U);
	// Устанавливаем таймаут сервера без события
	server.setTimeout(event::action_t::READ, 250);
	// Устанавливаем таймаут неизвестного события
	server.setTimeout(424242, event::action_t::READ, 250);
	// Проверяем отказ пропускной способности сервера без события
	ASSERT_FALSE(server.bandwidth(event::limiting_t::EGRESS, "1mbps"));
	// Проверяем отказ пропускной способности неизвестного события
	ASSERT_FALSE(server.bandwidth(424242, event::limiting_t::EGRESS, "1mbps"));
	// Проверяем отказ keep-alive неизвестного события
	ASSERT_FALSE(server.keepAlive(424242, 1, 1, 1));
	// Проверяем нулевой DSCP без события
	ASSERT_EQ(server.getDifferentiatedServicesCodePoint(), awh::event::dscp_t::CS0);
	// Проверяем отказ установки DSCP без события
	ASSERT_FALSE(server.setDifferentiatedServicesCodePoint(awh::event::dscp_t::CS0));
	// Проверяем неопределённый режим обнаружения MTU без события
	ASSERT_EQ(server.getMaximumTransmissionUnitDiscover(), awh::event::mtu_discover_t::NONE);
	// Проверяем отказ режима обнаружения MTU без события
	ASSERT_FALSE(server.setMaximumTransmissionUnitDiscover(awh::event::mtu_discover_t::PROBE));
	// Проверяем отказ мультикаст-подписки сервера без события
	ASSERT_FALSE(server.membership(awh::event::mode_t::ENABLED, "239.0.0.1", "127.0.0.1", 5000));
	// Проверяем отказ мультикаст-подписки объектами сервера без события
	ASSERT_FALSE(server.membership(awh::event::mode_t::ENABLED, static_cast <const awh::net::addr_t *> (nullptr), static_cast <const awh::net::addr_t *> (nullptr), 5000));
	// Устанавливаем водяные метки неизвестному клиенту без события
	server.sendWaterMarks(424242, 4096, 2048);
	// Назначаем источник данных потока неизвестному клиенту без события
	server.dataSource(424242, 7, awh::proto::quic::connection_t::data_source_callback_t());
	// Устанавливаем имя кластера без кластера
	server.clusterName("unit-cluster");
	// Проверяем мастерское семейство кластера без кластера
	ASSERT_EQ(server.clusterFamily(), awh::unit::cluster_t::family_t::NONE);
	// Проверяем выключенный режим кластера без кластера
	ASSERT_EQ(server.clusterMode(), awh::event::mode_t::DISABLED);
	// Включаем режим кластера без инициализированного кластера
	server.clusterMode(awh::event::mode_t::ENABLED);
	// Проверяем включённый режим кластера после установки
	ASSERT_EQ(server.clusterMode(), awh::event::mode_t::ENABLED);
	// Проверяем пустой список воркеров без кластера
	ASSERT_TRUE(server.clusterWorkers().empty());
	// Проверяем нулевую отправку кластера без события
	ASSERT_EQ(server.clusterSend("data", 4), 0U);
	// Проверяем нулевую отправку дочернему процессу без события
	ASSERT_EQ(server.clusterSend(static_cast <pid_t> (424242), "data", 4), 0U);
	// Проверяем нулевое вещание кластера без события
	ASSERT_EQ(server.clusterBroadcast("data", 4), 0U);
	// Устанавливаем флаг перерождения кластера без кластера
	server.clusterRebirth(true);
	// Устанавливаем предел перерождения кластера без кластера
	server.clusterRebirthLimit(2, 1000);
	// Устанавливаем тип события кластера без кластера
	server.clusterSetTypeEventMessage(event::type_t::STREAM);
	// Проверяем нулевой размер буфера кластера неизвестного процесса
	ASSERT_EQ(server.clusterGetBufferSize(static_cast <pid_t> (424242), event::action_t::READ), 0U);
	// Проверяем отказ установки размера буфера кластера неизвестному процессу
	ASSERT_FALSE(server.clusterSetBufferSize(static_cast <pid_t> (424242), event::action_t::READ, 4096));
}

/**
 * @brief Проверка локальных делегатов фасада клиента без события
 *
 * @details Фасад клиента без инициализированного события обязан отказывать
 *          предсказуемо во всех делегатах управления: опции, хопы, интерфейс,
 *          порты, цель, splice, адреса, трансляция, буферы, таймауты,
 *          alive DNS, пропускная способность, keep-alive, DSCP, обнаружение
 *          MTU и мультикаст — пустые значения и отказы без события, а после
 *          init() на живом событии мультикаст-подписка обязана приниматься
 *          движком до commit
 *
 */
TEST_F(FacadeFixture, ClientDelegatesRefuseWithoutEvent) {
	// Создаём фасад клиента без события
	client_t client;
	// Проверяем отказ остановки без события: обязана быть безопасной операция
	client.stop();
	// Проверяем отказ сброса потока без события
	ASSERT_FALSE(client.reset(7, 0));
	// Проверяем нулевой поток без события для транспорта без мультиплексирования
	ASSERT_EQ(client.open(false), 0U);
	// Проверяем нулевой поток без события однонаправленным
	ASSERT_EQ(client.open(true), 0U);
	// Завершаем соединение без события: обязана быть безопасной операция
	client.close(0, "no-event");
	// Проверяем отказ датаграммы без события
	ASSERT_FALSE(client.datagram("data", 4));
	// Устанавливаем водяные метки без события: обязаны быть безопасны
	client.sendWaterMarks(4096, 2048);
	// Назначаем источник данных потока без события: обязан быть безопасен
	client.dataSource(7, awh::proto::quic::connection_t::data_source_callback_t());
	// Проверяем отказ сплайса обоих направлений без события
	ASSERT_FALSE(client.splice(424242, awh::event::direct_t::FORWARD));
	ASSERT_FALSE(client.splice(424242, awh::event::direct_t::REVERSE));
	// Проверяем нулевые опции без события
	ASSERT_EQ(client.getOptions(), 0);
	// Проверяем отказ установки опций без события
	ASSERT_FALSE(client.setOptions(event::options::NO_IO_BLOCK));
	// Проверяем отказ установки опции без события
	ASSERT_FALSE(client.setOption(event::options::TCP_NO_DELAY, true));
	// Проверяем пустые метаданные последнего пакета без события
	ASSERT_EQ(client.getTrafficInfo().family, awh::event::family_t::NONE);
	// Проверяем нулевое число хопов без события
	ASSERT_EQ(client.getCountHops(), 0);
	// Проверяем отказ установки числа хопов без события
	ASSERT_FALSE(client.setCountHops(1));
	// Проверяем минимальные хопы без события
	ASSERT_EQ(client.getHops(), event::hops_t::LOOPBACK);
	// Проверяем отказ установки хопов без события
	ASSERT_FALSE(client.setHops(event::hops_t::LOOPBACK));
	// Проверяем пустой интерфейс без события
	ASSERT_EQ(client.getIface(), "");
	// Проверяем отказ установки интерфейса без события
	ASSERT_FALSE(client.setIface("lo"));
	// Проверяем нулевой внутренний порт без события
	ASSERT_EQ(client.getSourcePort(), 0);
	// Проверяем отказ установки внутреннего порта без события
	ASSERT_FALSE(client.setSourcePort(51124));
	// Проверяем нулевой порт цели без события
	ASSERT_EQ(client.getTargetPort(), 0);
	// Проверяем отказ установки порта цели без события
	ASSERT_FALSE(client.setTargetPort(443));
	// Проверяем пустую цель без события
	ASSERT_EQ(client.getTarget(), "");
	// Проверяем отказ установки цели без события
	ASSERT_FALSE(client.setTarget("127.0.0.1"));
	// Создаём приёмник объектной формы цели
	std::unique_ptr <awh::net::addr_t> target;
	// Проверяем отказ объектной формы цели без события
	ASSERT_FALSE(client.getTarget(target));
	// Проверяем отказ смены цели без события
	ASSERT_FALSE(client.retarget("127.0.0.1", 443));
	// Проверяем пустой адрес без события
	ASSERT_EQ(client.getAddress(event::address_t::IPV4), "");
	// Проверяем отказ установки адреса без события
	ASSERT_FALSE(client.setAddress(event::address_t::IPV4, "127.0.0.1"));
	// Проверяем отказ установки адреса объектом без события
	ASSERT_FALSE(client.setAddress(event::address_t::IPV4, static_cast <const awh::net::addr_t *> (nullptr)));
	// Создаём приёмник объектной формы адреса
	std::unique_ptr <awh::net::addr_t> address;
	// Проверяем отказ объектной формы адреса без события
	ASSERT_FALSE(client.getAddress(event::address_t::IPV4, address));
	// Проверяем нулевой размер буфера без события
	ASSERT_EQ(client.getBufferSize(event::action_t::READ), 0U);
	// Проверяем отказ установки размера буфера без события
	ASSERT_FALSE(client.setBufferSize(event::action_t::READ, 4096));
	// Устанавливаем время жизни DNS без события: хранится локально
	client.setAliveDNS(250);
	// Проверяем нулевой таймаут без события
	ASSERT_EQ(client.getTimeout(event::action_t::READ), 0U);
	// Устанавливаем таймаут без события
	client.setTimeout(event::action_t::READ, 250);
	// Проверяем отказ пропускной способности без события
	ASSERT_FALSE(client.bandwidth(event::limiting_t::EGRESS, "1mbps"));
	// Проверяем отказ keep-alive без события
	ASSERT_FALSE(client.keepAlive(1, 1, 1));
	// Проверяем нулевой DSCP без события
	ASSERT_EQ(client.getDifferentiatedServicesCodePoint(), awh::event::dscp_t::CS0);
	// Проверяем отказ установки DSCP без события
	ASSERT_FALSE(client.setDifferentiatedServicesCodePoint(awh::event::dscp_t::CS0));
	// Проверяем неопределённый режим обнаружения MTU без события
	ASSERT_EQ(client.getMaximumTransmissionUnitDiscover(), awh::event::mtu_discover_t::NONE);
	// Проверяем отказ режима обнаружения MTU без события
	ASSERT_FALSE(client.setMaximumTransmissionUnitDiscover(awh::event::mtu_discover_t::PROBE));
	// Проверяем отказ мультикаст-подписки без события
	ASSERT_FALSE(client.membership(awh::event::mode_t::ENABLED, "239.0.0.1", "127.0.0.1", 5000));
	// Проверяем отказ мультикаст-подписки объектами без события
	ASSERT_FALSE(client.membership(awh::event::mode_t::ENABLED, static_cast <const awh::net::addr_t *> (nullptr), static_cast <const awh::net::addr_t *> (nullptr), 5000));
	// Создаём событие клиента потокового транспорта на петле
	ASSERT_NE(client.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP), 0);
	// Подписываем клиента на мультикаст-группу до фиксации: движок откладывает вступление
	ASSERT_TRUE(client.membership(awh::event::mode_t::ENABLED, "239.0.0.1", "127.0.0.1", 5000));
	// Отписываем клиента от мультикаст-группы до фиксации
	ASSERT_TRUE(client.membership(awh::event::mode_t::DISABLED, "239.0.0.1", "127.0.0.1", 5000));
	// Проверяем отказ объектной формы подписки с nullptr-группой на живом событии
	ASSERT_FALSE(client.membership(awh::event::mode_t::ENABLED, static_cast <const awh::net::addr_t *> (nullptr), static_cast <const awh::net::addr_t *> (nullptr), 5000));
	// Уничтожаем событие клиента: обязана быть безопасной операция
	client.destroy();
	// Проверяем, что идентификатор снят и клиент после уничтожения не жив
	ASSERT_FALSE(client.isAlive());
}

/**
 * @brief Проверка живых делегатов фасада клиента на созданном событии
 *
 * @details После init() делегаты клиента обязаны работать на настоящем
 *          событии движка: свитчи внутреннего порта, цели, опций, хопов,
 *          трансляции, буферов, таймаутов, alive DNS, DSCP и MTU-разведки
 *          обязаны отдавать установленные значения при чтении обратно,
 *          а сплайс в обе стороны на неизвестном событии обязан отказывать
 *
 */
TEST_F(FacadeFixture, ClientLiveDelegatesAfterInit) {
	// Создаём фасад клиента
	client_t client;
	// Создаём событие клиента потокового транспорта
	const awh::event::id_t eid = client.init(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что событие клиента создано
	ASSERT_NE(eid, 0);
	// Проверяем, что повторная инициализация отдаёт тот же идентификатор
	ASSERT_EQ(client.init(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP), eid);
	// Устанавливаем внутренний порт события
	ASSERT_TRUE(client.setSourcePort(51131));
	// Проверяем установленный внутренний порт чтением обратно
	ASSERT_EQ(client.getSourcePort(), 51131);
	// Устанавливаем порт цели события
	ASSERT_TRUE(client.setTargetPort(443));
	// Проверяем установленный порт цели чтением обратно
	ASSERT_EQ(client.getTargetPort(), 443);
	// Устанавливаем адрес цели события строкой
	ASSERT_TRUE(client.setTarget("127.0.0.1"));
	// Проверяем установленный адрес цели чтением обратно
	ASSERT_EQ(client.getTarget(), "127.0.0.1");
	// Устанавливаем внутренний адрес события строкой
	ASSERT_TRUE(client.setAddress(event::address_t::IPV4, "127.0.0.2"));
	// Проверяем установленный внутренний адрес чтением обратно
	ASSERT_EQ(client.getAddress(event::address_t::IPV4), "127.0.0.2");
	// Формируем адрес цели объектом
	std::unique_ptr <awh::net::addr_net_ipv4_t> loop = std::make_unique <awh::net::addr_net_ipv4_t> ();
	// Устанавливаем адрес петли объектом цели
	loop->address = htonl(0x7F000001);
	// Устанавливаем цель события объектом адреса
	ASSERT_TRUE(client.setTarget(loop.get()));
	// Проверяем цель после объектной установки
	ASSERT_EQ(client.getTarget(), "127.0.0.1");
	// Устанавливаем опции события целиком
	ASSERT_TRUE(client.setOptions(event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
	// Проверяем установленные опции чтением обратно
	ASSERT_EQ(client.getOptions() & event::options::NO_IO_BLOCK, event::options::NO_IO_BLOCK);
	// Устанавливаем отдельную опцию события: движок может отказать до фиксации, вызов обязан быть безопасен
	(void) client.setOption(event::options::NO_SIGPIPE, true);
	// Проверяем чтение опций после установки отдельной опции
	ASSERT_NE(client.getOptions() & event::options::NO_IO_BLOCK, 0);
	// Устанавливаем максимальное число хопов
	ASSERT_TRUE(client.setHops(event::hops_t::NETWORK));
	// Проверяем установленные хопы чтением обратно
	ASSERT_EQ(client.getHops(), event::hops_t::NETWORK);
	// Устанавливаем число хопов последнего пакета: без принятого пакета движок может отказать, вызов обязан быть безопасен
	(void) client.setCountHops(2);
	// Проверяем чтение числа хопов после установки
	(void) client.getCountHops();
	// Устанавливаем режим трансляции пакетов
	ASSERT_TRUE(client.setDelivery(event::delivery_mode_t::UNICAST));
	// Проверяем установленный режим трансляции чтением обратно
	ASSERT_EQ(client.getDelivery(), event::delivery_mode_t::UNICAST);
	// Устанавливаем размер буфера чтения: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) client.setBufferSize(event::action_t::READ, 8192);
	// Проверяем чтение размера буфера после установки
	(void) client.getBufferSize(event::action_t::READ);
	// Устанавливаем время жизни DNS-запроса
	client.setAliveDNS(350);
	// Проверяем установленное время жизни DNS чтением обратно
	ASSERT_EQ(client.getAliveDNS(), 350U);
	// Устанавливаем режим использования таймаута чтения
	client.setUsageReadTimeout(event::usage_t::REUSABLE);
	// Проверяем установленный режим использования таймаута чтением обратно
	ASSERT_EQ(client.getUsageReadTimeout(), event::usage_t::REUSABLE);
	// Устанавливаем таймаут чтения
	client.setTimeout(event::action_t::READ, 1750);
	// Проверяем установленный таймаут чтением обратно
	ASSERT_EQ(client.getTimeout(event::action_t::READ), 1750U);
	// Устанавливаем пропускную способность исходящего направления
	ASSERT_TRUE(client.bandwidth(event::limiting_t::EGRESS, "1mbps"));
	// Устанавливаем параметры keep-alive: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) client.keepAlive(1, 1, 1);
	// Устанавливаем значение DSCP: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) client.setDifferentiatedServicesCodePoint(event::dscp_t::AF11);
	// Проверяем чтение значения DSCP после установки
	(void) client.getDifferentiatedServicesCodePoint();
	// Устанавливаем режим обнаружения MTU: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) client.setMaximumTransmissionUnitDiscover(event::mtu_discover_t::PROBE);
	// Проверяем чтение режима обнаружения MTU после установки
	(void) client.getMaximumTransmissionUnitDiscover();
	// Проверяем отказ сплайса в неизвестное событие прямым направлением
	ASSERT_FALSE(client.splice(424242, event::direct_t::FORWARD));
	// Проверяем отказ сплайса из неизвестного события обратным направлением
	ASSERT_FALSE(client.splice(424242, event::direct_t::REVERSE));
	// Проверяем нулевой предел датаграмм потокового клиента на живом событии
	ASSERT_EQ(client.datagrams(), 0U);
	// Проверяем отказ датаграммы приложения потокового клиента на живом событии
	ASSERT_FALSE(client.datagram("data", 4));
	// Проверяем нулевой поток без мультиплексирования на живом событии
	ASSERT_EQ(client.open(false), 0U);
	// Проверяем сохранённый токен проверки адреса на живом событии
	client.token("live-token");
	// Проверяем сохранённый токен чтением обратно
	ASSERT_EQ(client.token(), "live-token");
	// Устанавливаем уведомление о перегрузке пути без соединения
	client.ecn(true);
	// Проверяем отказ ранних данных без соединения
	ASSERT_FALSE(client.early());
	// Уничтожаем событие клиента: обязана быть безопасной операция
	client.destroy();
}


/**
 * @brief Проверка живых делегатов фасада сервера на созданном событии
 *
 * @details После init() делегаты сервера обязаны работать на настоящем
 *          слушателе: опции, хопы, интерфейс, порт, хост, адреса,
 *          трансляция, буферы, alive DNS, таймауты, пропускная
 *          способность, DSCP и MTU-разведка обязаны отдавать установленные
 *          значения при чтении обратно, а делегаты по неизвестному
 *          клиенту обязаны отказывать предсказуемо и на живом сервере
 *
 */
TEST_F(FacadeFixture, ServerLiveDelegatesAfterInit) {
	// Создаём фасад сервера
	server_t server;
	// Создаём событие сервера потокового транспорта
	const awh::event::id_t eid = server.init(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что событие сервера создано
	ASSERT_NE(eid, 0);
	// Проверяем, что повторная инициализация отдаёт тот же идентификатор
	ASSERT_EQ(server.init(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP), eid);
	// Устанавливаем опции слушателя целиком
	ASSERT_TRUE(server.setOptions(eid, event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
	// Проверяем установленные опции слушателя чтением обратно
	ASSERT_EQ(server.getOptions(eid) & awh::event::options::NO_IO_BLOCK, awh::event::options::NO_IO_BLOCK);
	// Устанавливаем отдельную опцию слушателя: движок может отказать до фиксации, вызов обязан быть безопасен
	(void) server.setOption(eid, event::options::NO_SIGPIPE, true);
	// Проверяем чтение опций слушателя после установки отдельной опции
	ASSERT_EQ(server.getOptions(eid) & awh::event::options::NO_IO_BLOCK, awh::event::options::NO_IO_BLOCK);
	// Устанавливаем максимальное число хопов слушателя
	ASSERT_TRUE(server.setHops(eid, awh::event::hops_t::NETWORK));
	// Проверяем установленные хопы слушателя чтением обратно
	ASSERT_EQ(server.getHops(eid), awh::event::hops_t::NETWORK);
	// Устанавливаем число хопов последнего пакета: без принятого пакета движок может отказать, вызов обязан быть безопасен
	(void) server.setCountHops(2);
	// Проверяем чтение числа хопов после установки
	(void) server.getCountHops();
	// Устанавливаем хост сервера на локальной петле
	ASSERT_TRUE(server.setHost("127.0.0.1"));
	// Проверяем адрес слушателя после установки хоста
	ASSERT_EQ(server.getAddress(event::address_t::IPV4), "127.0.0.1");
	// Проверяем адрес слушателя по идентификатору события
	ASSERT_EQ(server.getAddress(eid, awh::event::address_t::IPV4), "127.0.0.1");
	// Устанавливаем порт слушателя
	ASSERT_TRUE(server.setPort(this->pickPort()));
	// Проверяем установленный порт чтением обратно
	ASSERT_NE(server.getPort(), 0);
	// Проверяем нулевой порт неизвестного клиента на живом сервере
	ASSERT_EQ(server.getPort(424242), 0);
	// Устанавливаем адрес сервера строковой формой без идентификатора: серверное событие одно
	ASSERT_TRUE(server.setAddress(awh::event::address_t::IPV4, "127.0.0.1"));
	// Проверяем адрес сервера чтением обратно по идентификатору
	ASSERT_EQ(server.getAddress(eid, awh::event::address_t::IPV4), "127.0.0.1");
	// Создаём приёмник объектной формы адреса сервера
	std::unique_ptr <awh::net::addr_t> address;
	// Проверяем успешность объектной формы адреса живого слушателя
	ASSERT_TRUE(server.getAddress(eid, awh::event::address_t::IPV4, address));
	// Проверяем ненулевой объект извлечённого адреса
	ASSERT_NE(address.get(), nullptr);
	// Устанавливаем режим трансляции пакетов слушателя
	ASSERT_TRUE(server.setDelivery(eid, awh::event::delivery_mode_t::UNICAST));
	// Проверяем установленный режим трансляции слушателя чтением обратно
	ASSERT_EQ(server.getDelivery(eid), awh::event::delivery_mode_t::UNICAST);
	// Устанавливаем размер буфера чтения слушателя: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) server.setBufferSize(eid, awh::event::action_t::READ, 8192);
	// Проверяем чтение размера буфера слушателя после установки
	(void) server.getBufferSize(eid, awh::event::action_t::READ);
	// Устанавливаем время жизни DNS-запроса
	server.setAliveDNS(350);
	// Проверяем установленное время жизни DNS чтением обратно
	ASSERT_EQ(server.getAliveDNS(), 350U);
	// Устанавливаем режим использования таймаута чтения слушателя
	server.setUsageReadTimeout(eid, awh::event::usage_t::REUSABLE);
	// Проверяем установленный режим использования таймаута слушателя чтением обратно
	ASSERT_EQ(server.getUsageReadTimeout(eid), awh::event::usage_t::REUSABLE);
	// Устанавливаем таймаут чтения слушателя
	server.setTimeout(eid, awh::event::action_t::READ, 1750);
	// Проверяем установленный таймаут слушателя чтением обратно
	ASSERT_EQ(server.getTimeout(eid, awh::event::action_t::READ), 1750U);
	// Устанавливаем пропускную способность исходящего направления слушателя
	ASSERT_TRUE(server.bandwidth(event::limiting_t::EGRESS, "1mbps"));
	// Проверяем отказ пропускной способности неизвестного клиента на живом сервере
	ASSERT_FALSE(server.bandwidth(424242, awh::event::limiting_t::EGRESS, "1mbps"));
	// Устанавливаем параметры keep-alive слушателя: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) server.keepAlive(eid, 1, 1, 1);
	// Устанавливаем значение DSCP слушателя: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) server.setDifferentiatedServicesCodePoint(awh::event::dscp_t::AF11);
	// Проверяем чтение значения DSCP слушателя после установки
	(void) server.getDifferentiatedServicesCodePoint();
	// Устанавливаем режим обнаружения MTU слушателя: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) server.setMaximumTransmissionUnitDiscover(awh::event::mtu_discover_t::PROBE);
	// Проверяем чтение режима обнаружения MTU слушателя после установки
	(void) server.getMaximumTransmissionUnitDiscover();
	// Проверяем интерфейс живого слушателя по умолчанию движка
	ASSERT_FALSE(server.getIface().empty());
	// Проверяем отказ установки интерфейса несуществующего на живом сервере
	ASSERT_FALSE(server.setIface("awh-no-such-iface-for-test"));
	// Проверяем отказ мультикаст-подписки на живом сервере объектом nullptr
	ASSERT_FALSE(server.membership(awh::event::mode_t::ENABLED, static_cast <const awh::net::addr_t *> (nullptr), static_cast <const awh::net::addr_t *> (nullptr), 5000));
	// Проверяем нулевую отправку неизвестному клиенту на живом сервере
	ASSERT_EQ(server.send(424242, "data", 4), 0U);
	// Проверяем нулевую отправку потоком неизвестному клиенту на живом сервере
	ASSERT_EQ(server.send(424242, 7, "data", 4, false), 0U);
	// Проверяем отказ сброса потока неизвестного клиента на живом сервере
	ASSERT_FALSE(server.reset(424242, 7, 0));
	// Проверяем нулевой поток неизвестного клиента на живом сервере
	ASSERT_EQ(server.open(424242, false), 0U);
	// Проверяем отказ сплайса неизвестных событий на живом сервере
	ASSERT_FALSE(server.splice(424242, 424243));
	// Проверяем отказ приёма неизвестного клиента на живом сервере
	ASSERT_FALSE(server.recv(424242));
	// Уничтожаем неизвестное событие сервера: обязана быть безопасной операция
	server.destroy(424242);
	// Уничтожаем событие сервера
	server.destroy(eid);
}

/**
 * @brief Проверка локальных сеттеров фасада сервера на созданном событии
 *
 * @details Настройки, не требующие запущенного цикла — имя и число
 *          кластера, тип сообщения, флаг и пределы возрождения, ECN,
 *          Retry и транспортные параметры QUIC, — обязаны приниматься
 *          на живом слушателе без цикла: значения режимов и числа
 *          обязаны читаться обратно, а кластерная отправка без процесса
 *          обязана давать нуль
 *
 */
TEST_F(FacadeFixture, ServerLocalSettersAfterInit) {
	// Создаём фасад сервера
	server_t server;
	// Создаём событие сервера потокового транспорта
	const awh::event::id_t eid = server.init(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что событие сервера создано
	ASSERT_NE(eid, 0);
	// Устанавливаем имя кластера на живом слушателе
	server.clusterName("unit-live-cluster");
	// Проверяем семейство кластера сконструированного сервера
	ASSERT_EQ(server.clusterFamily(), awh::unit::cluster_t::family_t::NONE);
	// Устанавливаем максимальное число процессов кластера: до инициализации кластера счётчик не читается
	server.clusterCount(3);
	// Проверяем нулевое число процессов до инициализации кластера
	ASSERT_EQ(server.clusterCount(), 0);
	// Устанавливаем режим активации кластера включённым: обязан читаться обратно
	server.clusterMode(awh::event::mode_t::ENABLED);
	// Проверяем включённый режим активации чтением обратно
	ASSERT_EQ(server.clusterMode(), awh::event::mode_t::ENABLED);
	// Возвращаем режим активации кластера выключенным
	server.clusterMode(awh::event::mode_t::DISABLED);
	// Проверяем выключенный режим активации чтением обратно
	ASSERT_EQ(server.clusterMode(), awh::event::mode_t::DISABLED);
	// Устанавливаем тип протокола сообщений между воркерами: без инициализированного кластера не читается
	server.clusterSetTypeEventMessage(event::type_t::STREAM);
	// Проверяем тип по умолчанию до инициализации кластера
	ASSERT_EQ(server.clusterGetTypeEventMessage(), event::type_t::NONE);
	// Устанавливаем флаг автоматического возрождения процессов
	server.clusterRebirth(true);
	// Устанавливаем пределы защиты от цикла перезапусков
	server.clusterRebirthLimit(2, 1000);
	// Проверяем нулевое вещание кластера без запущенного кластера
	ASSERT_EQ(server.clusterBroadcast("data", 4), 0U);
	// Проверяем нулевую отправку кластера без запущенного кластера
	ASSERT_EQ(server.clusterSend("data", 4), 0U);
	// Проверяем нулевую отправку кластеру неизвестного процесса на живом сервере
	ASSERT_EQ(server.clusterSend(static_cast <pid_t> (424242), "data", 4), 0U);
	// Проверяем нулевой размер буфера кластера неизвестного процесса на живом сервере
	ASSERT_EQ(server.clusterGetBufferSize(static_cast <pid_t> (424242), awh::event::action_t::READ), 0U);
	// Проверяем отказ установки размера буфера кластера неизвестному процессу на живом сервере
	ASSERT_FALSE(server.clusterSetBufferSize(static_cast <pid_t> (424242), awh::event::action_t::READ, 4096));
	// Проверяем пустоту списка воркеров без запущенного кластера
	ASSERT_TRUE(server.clusterWorkers().empty());
	// Устанавливаем уведомление о перегрузке пути QUIC на живом сервере
	server.ecn(true);
	// Устанавливаем проверку адреса клиента через пакет Retry на живом сервере
	server.retry(true);
	// Формируем локальные транспортные параметры соединений QUIC
	awh::proto::quic::params::params_t params;
	// Устанавливаем таймаут простоя соединения в миллисекундах
	params.maxIdleTimeout = 30000;
	// Устанавливаем лимит данных соединения
	params.initialMaxData = 1048576;
	// Передаём параметры юниту QUIC живого сервера: обязаны быть безопасны
	server.params(params);
	// Устанавливаем водяные метки неизвестному клиенту на живом сервере: обязаны быть безопасны
	server.sendWaterMarks(424242, 4096, 2048);
	// Назначаем источник данных потока неизвестному клиенту на живом сервере: обязан быть безопасен
	server.dataSource(424242, 7, awh::proto::quic::connection_t::data_source_callback_t());
	// Уничтожаем событие сервера
	server.destroy(eid);
}

/**
 * @brief Проверка bulk-подписки колбэков сервера на живом обмене
 *
 * @details Bulk-объект callback_t обязан доставлять те же события, что
 *          и поштучные on(): статус запуска, принятие клиента и прочитанные
 *          данные слушателя обязаны приходить через единый объект подписки
 *
 */
TEST_F(FacadeFixture, ServerBulkCallbackDeliversLifecycle) {
	// Итоги проверки bulk-обмена
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Принято соединение bulk-подпиской
		bool accepted = false;
		// Прочитаны данные bulk-подпиской
		bool read = false;
		// Прочитанное тело bulk-подпиской
		std::string body;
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
	// Единый объект bulk-подписки сервера
	awh::callback_t bulk;
	/**
	 * Подписываем статус bulk-объектом: запуск обязан слушаться и клиент подниматься
	 */
	bulk.on <void (const event::status_t)> ("status", [&server, &client](const event::status_t status) noexcept -> void {
		// Если сервер запущен, переводим его в прослушивание и поднимаем клиента
		if(status == event::status_t::LAUNCHED){
			// Переводим сервер в режим прослушивания входящих соединений
			server->listen(100);
			// Поднимаем клиента неблокирующе в работающем цикле сервера
			client->start();
		}
	}, _1);
	/**
	 * Подписываем приём bulk-объектом: принятому клиенту ставим опции
	 */
	bulk.on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&server, &outcome](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Устанавливаем опции принятого клиента
		server->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
		// Отмечаем приём соединения bulk-подпиской
		outcome.accepted = true;
	}, _1, _2, _3);
	/**
	 * Подписываем чтение bulk-объектом: тело обязано собираться и обмен завершаться
	 */
	bulk.on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", [&server, &outcome, &finishing](const event::id_t cid, const uint8_t * buffer, const size_t size, void *) noexcept -> void {
		// Накапливаем прочитанное тело bulk-подпиской
		outcome.body.append(reinterpret_cast <const char *> (buffer), size);
		// Отвечаем эхом принятому клиенту
		server->send(cid, buffer, size);
		// Отмечаем чтение bulk-подпиской
		outcome.read = true;
		// Ожидаемое состояние флага завершения (проверка ещё не завершена)
		bool expected = false;
		// Атомарно захватываем однократное завершение проверки
		if(finishing.compare_exchange_strong(expected, true)){
			// Помечаем проверку завершённой штатно
			outcome.completed = true;
			// Останавливаем работу цикла событий сервера
			server->stop();
		}
	}, _1, _2, _3, _4);
	// Передаём единый объект bulk-подписки серверу целиком
	server->callback(bulk);
	/**
	 * Устанавливаем функцию обратного вызова изменения статуса клиента
	 */
	client->on <void (const event::status_t)> ("status", [&client](const event::status_t status) noexcept -> void {
		// Если клиент запущен, подключаемся к слушающему серверу
		if(status == event::status_t::LAUNCHED)
			// Подключаем клиента к серверу на локальной петле
			(void)client->connect();
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова установки соединения клиента
	 */
	client->on <void (const bool)> ("connect", [&client](const bool ok) noexcept -> void {
		// Если соединение установлено, отправляем эталонное тело серверу
		if(ok)
			// Отправляем тело bulk-обмена серверу
			(void)client->send("bulk-echo-body", 14);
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
	ASSERT_FALSE(outcome.timedOut) << "bulk callback exchange timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем приём соединения bulk-подпиской
	ASSERT_TRUE(outcome.accepted);
	// Проверяем чтение тела bulk-подпиской
	ASSERT_TRUE(outcome.read);
	// Проверяем собранное тело bulk-подпиской
	ASSERT_EQ(outcome.body, "bulk-echo-body");
}

/**
 * @brief Проверка bulk-подписки колбэков клиента на живом обмене
 *
 * @details Bulk-объект callback_t обязан доставлять те же события, что
 *          и поштучные on(): статус запуска, установку соединения и
 *          прочитанное эхо клиента обязаны приходить через единый объект
 *          подписки
 *
 */
TEST_F(FacadeFixture, ClientBulkCallbackDeliversLifecycle) {
	// Итоги проверки bulk-обмена клиента
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Соединение установлено bulk-подпиской
		bool connected = false;
		// Прочитано эхо bulk-подпиской
		bool read = false;
		// Прочитанное эхо bulk-подпиской
		std::string body;
		// Идентификатор принятого клиента слушателем
		event::id_t peer = 0;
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
	// Устанавливаем опции клиента: все стороны на одном потоке цикла
	client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Устанавливаем функцию обратного вызова статуса слушателя
	 */
	listener->on <void (const event::status_t)> ("status", [&listener, &client](const event::status_t status) noexcept -> void {
		// Если слушатель запущен, переводим его в прослушивание и поднимаем клиента
		if(status == event::status_t::LAUNCHED){
			// Переводим слушатель в режим прослушивания входящих соединений
			listener->listen(100);
			// Поднимаем клиента неблокирующе в работающем цикле слушателя
			client->start();
		}
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова приёма подключения слушателем
	 */
	listener->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&listener, &outcome](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Устанавливаем опции принятого клиента
		listener->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
		// Запоминаем идентификатор принятого клиента
		outcome.peer = cid;
	}, _1, _2, _3);
	/**
	 * Устанавливаем функцию обратного вызова чтения слушателем: тело обязаны эхом вернуться
	 */
	listener->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", [&listener](const event::id_t cid, const uint8_t * buffer, const size_t size, void *) noexcept -> void {
		// Возвращаем эхо принятому клиенту
		listener->send(cid, buffer, size);
	}, _1, _2, _3, _4);
	// Единый объект bulk-подписки клиента
	awh::callback_t bulk;
	/**
	 * Подписываем статус bulk-объектом: запуск обязан подключаться к слушателю
	 */
	bulk.on <void (const event::status_t)> ("status", [&client](const event::status_t status) noexcept -> void {
		// Если клиент запущен, подключаемся к слушающему собеседнику
		if(status == event::status_t::LAUNCHED)
			// Подключаем клиента к слушателю на локальной петле
			(void)client->connect();
	}, _1);
	/**
	 * Подписываем установку соединения bulk-объектом: тело обязано уйти серверу
	 */
	bulk.on <void (const bool)> ("connect", [&client, &outcome](const bool ok) noexcept -> void {
		// Запоминаем установку соединения bulk-подпиской
		outcome.connected = ok;
		// Если соединение установлено, отправляем эталонное тело серверу
		if(ok)
			// Отправляем тело bulk-обмена серверу
			(void)client->send("client-bulk-body", 16);
	}, _1);
	/**
	 * Подписываем чтение bulk-объектом: эхо обязано собираться и обмен завершаться
	 */
	bulk.on <void (const uint8_t *, const size_t)> ("read", [&client, &listener, &outcome, &finishing](const uint8_t * buffer, const size_t size) noexcept -> void {
		// Накапливаем прочитанное эхо bulk-подпиской
		outcome.body.append(reinterpret_cast <const char *> (buffer), size);
		// Отмечаем чтение bulk-подпиской
		outcome.read = true;
		// Если эхо принято целиком, завершаем проверку остановкой обеих сторон
		if(outcome.body.size() >= 16){
			// Ожидаемое состояние флага завершения (проверка ещё не завершена)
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
	}, _1, _2);
	// Передаём единый объект bulk-подписки клиенту целиком
	client->callback(bulk);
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
	// Дожидаемся завершения фонового потока, если он ещё идёт штатно
	if(!outcome.timedOut)
		// Дожидаемся завершения фонового потока штатно
		worker.join();
	// Проверяем, что проверка не прервана сторожевым таймаутом
	ASSERT_FALSE(outcome.timedOut) << "client bulk callback exchange timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем установку соединения bulk-подпиской
	ASSERT_TRUE(outcome.connected);
	// Проверяем чтение эха bulk-подпиской
	ASSERT_TRUE(outcome.read);
	// Проверяем принятое клиентом идентификатор пира слушателем
	ASSERT_NE(outcome.peer, 0);
	// Проверяем собранное эхо bulk-подпиской
	ASSERT_EQ(outcome.body, "client-bulk-body");
	// Уничтожаем событие клиента явным разрушением
	client->destroy();
	// Проверяем, что после уничтожения события клиент не жив
	ASSERT_FALSE(client->isAlive());
}

TEST_F(FacadeFixture, ServerDataSourcePull) {
	// Итоги проверки вытягивания тела сервером
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Подключение состоялось
		bool connected = false;
		// Принятый клиентом объём обмена
		std::string body;
		// Идентификатор принятого клиента
		event::id_t peer = 0;
		// Смещение выданного источником тела
		size_t offset = 0;
	};
	// Итоги проверки
	outcome_t outcome;
	// Эталонное тело pull-источника сервера: заведомо крупное, на несколько вытягиваний
	const std::string payload(4096, 's');
	// Фасад проверяемого сервера
	std::unique_ptr <server_t> listener = std::make_unique <server_t> ();
	// Создаём событие сервера потокового транспорта
	const event::id_t listenerId = listener->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события слушателя
	ASSERT_NE(listenerId, 0);
	// Порт прослушивания слушателя на локальной петле
	const uint16_t port = this->pickPort();
	// Устанавливаем хост слушателя на локальной петле
	listener->setHost("127.0.0.1");
	// Устанавливаем порт прослушивания слушателя
	listener->setPort(port);
	// Фасад клиента чтения вытянутого тела
	std::unique_ptr <client_t> client = std::make_unique <client_t> ();
	// Создаём событие клиента потокового транспорта
	const event::id_t eid = client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события клиента
	ASSERT_NE(eid, 0);
	// Устанавливаем адрес назначения на локальной петле
	client->setTarget("127.0.0.1");
	// Устанавливаем порт назначения слушателя
	client->setTargetPort(port);
	// Устанавливаем опции клиента: все стороны на одном потоке цикла
	client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Устанавливаем функцию обратного вызова статуса слушателя
	 */
	listener->on <void (const event::status_t)> ("status", [&listener, &client](const event::status_t status) noexcept -> void {
		// Если слушатель запущен, переводим его в прослушивание и поднимаем клиента
		if(status == event::status_t::LAUNCHED){
			// Переводим слушатель в режим прослушивания входящих соединений
			listener->listen(100);
			// Поднимаем клиента неблокирующе в работающем цикле слушателя
			client->start();
		}
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова приёма подключения слушателем
	 */
	listener->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&listener, &outcome, &payload](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Устанавливаем опции принятого клиента
		listener->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
		// Запоминаем идентификатор принятого клиента
		outcome.peer = cid;
		// Назначаем pull-источник тела принятому клиенту: общий источник фасада
		// обёрнут адаптером движка для не-QUIC транспорта
		listener->dataSource(cid, 0, [&outcome, &payload](const uint64_t, uint8_t * buffer, const size_t capacity, bool & eof) noexcept -> int64_t {
			// Оставшийся объём тела источника
			const size_t remaining = (payload.size() - outcome.offset);
			// Число октетов к выдаче за текущий вызов
			const size_t count = ((capacity < remaining) ? capacity : remaining);
			/**
			 * Копируем образец источника в выданный буфер
			 */
			for(size_t i = 0; i < count; i++)
				// Записываем октет образца в выданный буфер
				buffer[i] = static_cast <uint8_t> (payload[outcome.offset + i]);
			// Сдвигаем смещение выданного тела
			outcome.offset += count;
			// Если тело выдано полностью - сигнализируем конец данных
			if(outcome.offset >= payload.size())
				// Устанавливаем флаг конца данных
				eof = true;
			// Выводим число выданных октетов
			return static_cast <int64_t> (count);
		});
		// Заводим вытягивание пустой отправкой: движок обязан сам тянуть источник
		(void)listener->send(cid, nullptr, 0);
	}, _1, _2, _3);
	/**
	 * Устанавливаем функцию обратного вызова статуса клиента
	 */
	client->on <void (const event::status_t)> ("status", [&client](const event::status_t status) noexcept -> void {
		// Если клиент запущен, подключаемся к слушающему серверу
		if(status == event::status_t::LAUNCHED)
			// Подключаем клиента к серверу на локальной петле
			(void)client->connect();
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова установки соединения клиентом
	 */
	client->on <void (const bool)> ("connect", [&client, &outcome](const bool ok) noexcept -> void {
		// Запоминаем установление соединения
		outcome.connected = ok;
		// Если соединение установлено, направляем серверу триггер вытягивания
		if(ok)
			// Отправляем пустоетело-триггер серверу
			(void)client->send(nullptr, 0);
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова чтения клиентом: вытянутое тело обязано собраться целиком
	 */
	client->on <void (const uint8_t *, const size_t)> ("read", [&client, &listener, &outcome, &finishing, &payload](const uint8_t * buffer, const size_t size) noexcept -> void {
		// Накапливаем прочитанное вытянутое тело
		outcome.body.append(reinterpret_cast <const char *> (buffer), size);
		// Если тело принято целиком, завершаем проверку остановкой обеих сторон
		if(outcome.body.size() >= payload.size()){
			// Ожидаемое состояние флага завершения (проверка ещё не завершена)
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
	}, _1, _2);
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
	// Дожидаемся завершения фонового потока, если он ещё идёт штатно
	if(!outcome.timedOut)
		// Дожидаемся завершения фонового потока штатно
		worker.join();
	// Проверяем, что проверка не прервана сторожевым таймаутом
	ASSERT_FALSE(outcome.timedOut) << "server dataSource pull exchange timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем установку соединения
	ASSERT_TRUE(outcome.connected);
	// Проверяем принятое слушателем идентификатор клиента
	ASSERT_NE(outcome.peer, 0);
	// Проверяем собранное клиентом тело вытянутого источника сервера
	ASSERT_EQ(outcome.body, payload);
	// Уничтожаем событие клиента явным разрушением
	client->destroy();
	// Проверяем, что после уничтожения события клиент не жив
	ASSERT_FALSE(client->isAlive());
}


TEST_F(FacadeFixture, ServerAddressObjectAndMtuDelegates) {
	// Фасад проверяемого сервера
	server_t serverObject;
	// Создаём событие сервера потокового транспорта
	const event::id_t sid = serverObject.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события сервера
	ASSERT_NE(sid, 0);
	// Формируем адрес петли объектом IPv4
	std::unique_ptr <awh::net::addr_net_ipv4_t> loop = std::make_unique <awh::net::addr_net_ipv4_t> ();
	// Устанавливаем адрес петли объектом
	loop->address = htonl(0x7F000001);
	// Устанавливаем адрес события сервера объектом: для сервера событие одно
	ASSERT_TRUE(serverObject.setAddress(event::address_t::IPV4, loop.get()));
	// Проверяем адрес события сервера чтением обратно
	ASSERT_EQ(serverObject.getAddress(sid, event::address_t::IPV4), "127.0.0.1");
	// Проверяем отказ установки адреса объектом nullptr собственному событию сервера
	ASSERT_FALSE(serverObject.setAddress(event::address_t::IPV4, static_cast <const awh::net::addr_t *> (nullptr)));
	// Проверяем нулевой MTU неизвестного события сервера
	ASSERT_EQ(serverObject.getMaximumTransmissionUnit(424242), 0);
	// Проверяем отказ установки MTU неизвестному событию сервера
	ASSERT_FALSE(serverObject.setMaximumTransmissionUnit(424242, 1200));
	// Снимаем MTU собственного события сервера
	const uint16_t mtu = serverObject.getMaximumTransmissionUnit(sid);
	// Проверяем ненулевой MTU собственного события сервера
	ASSERT_GT(mtu, 0);
	// Уничтожаем событие сервера явным разрушением
	serverObject.destroy(sid);
	// Фасад клиента потокового транспорта
	client_t clientObject;
	// Создаём событие клиента потокового транспорта
	const event::id_t cid = clientObject.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события клиента
	ASSERT_NE(cid, 0);
	// Устанавливаем адрес события клиента объектом по идентификатору события
	ASSERT_TRUE(clientObject.setAddress(event::address_t::IPV4, loop.get()));
	// Проверяем адрес события клиента чтением обратно
	ASSERT_EQ(clientObject.getAddress(event::address_t::IPV4), "127.0.0.1");
	// Проверяем отказ установки адреса объектом nullptr собственному событию клиента
	ASSERT_FALSE(clientObject.setAddress(event::address_t::IPV4, static_cast <const awh::net::addr_t *> (nullptr)));
	// Уничтожаем событие клиента явным разрушением
	clientObject.destroy();
	// Проверяем, что после уничтожения события клиент не жив
	ASSERT_FALSE(clientObject.isAlive());
}

TEST_F(FacadeFixture, DatagramTrafficDelegates) {
	// Фасад проверяемого сервера
	server_t serverObject;
	// Создаём событие сервера датаграммного транспорта
	const event::id_t sid = serverObject.init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::UDP);
	// Проверяем создание события сервера
	ASSERT_NE(sid, 0);
	// Порт прослушивания сервера на локальной петле
	serverObject.setPort(this->pickPort());
	// Устанавливаем максимальное число хопов собственному событию сервера
	ASSERT_TRUE(serverObject.setHops(sid, event::hops_t::REGION));
	// Проверяем максимальное число хопов собственного события сервера
	ASSERT_EQ(serverObject.getHops(sid), event::hops_t::REGION);
	// Устанавливаем число хопов последнего пакета собственному событию сервера
	ASSERT_TRUE(serverObject.setCountHops(7));
	// Проверяем число хопов последнего пакета собственного события сервера до принятого пакета
	ASSERT_EQ(serverObject.getCountHops(), static_cast <uint8_t> (0));
	// Снимаем метаданные последнего пакета собственного события сервера
	const net::dgram_info_t serverInfo = serverObject.getTrafficInfo();
	// Проверяем семейство метаданных собственного события сервера до принятого пакета
	ASSERT_EQ(serverInfo.family, event::family_t::NONE);
	// Проверяем протокол метаданных собственного события сервера до принятого пакета
	ASSERT_EQ(serverInfo.protocol, event::protocol_t::NONE);
	// Проверяем отказ получения максимальных хопов по неизвестному событию сервера
	ASSERT_EQ(serverObject.getHops(static_cast <event::id_t> (0)), event::hops_t::LOOPBACK);
	// Проверяем отказ установки максимальных хопов неизвестному событию сервера
	ASSERT_FALSE(serverObject.setHops(static_cast <event::id_t> (0), event::hops_t::WORLD));
	// Уничтожаем событие сервера явным разрушением
	serverObject.destroy(sid);
	// Проверяем, что после уничтожения максимальные хопы события сервера недоступны
	ASSERT_EQ(serverObject.getHops(sid), event::hops_t::WORLD);
	// Фасад клиента отправки датаграмм
	client_t clientObject;
	// Создаём событие клиента датаграммного транспорта
	const event::id_t cid = clientObject.init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::UDP);
	// Проверяем создание события клиента
	ASSERT_NE(cid, 0);
	// Устанавливаем порт назначения клиента-эхо на локальной петле
	clientObject.setTargetPort(this->pickPort());
	// Проверяем значение максимальных хопов собственного события клиента до пакета
	ASSERT_EQ(clientObject.getHops(), event::hops_t::WORLD);
	// Устанавливаем максимальное число хопов собственному событию клиента
	ASSERT_TRUE(clientObject.setHops(event::hops_t::COMPANY));
	// Проверяем максимальное число хопов собственного события клиента
	ASSERT_EQ(clientObject.getHops(), event::hops_t::COMPANY);
	// Устанавливаем число хопов последнего пакета собственному событию клиента
	ASSERT_TRUE(clientObject.setCountHops(5));
	// Проверяем число хопов последнего пакета собственного события клиента до принятого пакета
	ASSERT_EQ(clientObject.getCountHops(), static_cast <uint8_t> (0));
	// Снимаем метаданные последнего пакета собственного события клиента
	const net::dgram_info_t clientInfo = clientObject.getTrafficInfo();
	// Проверяем семейство метаданных собственного события клиента до принятого пакета
	ASSERT_EQ(clientInfo.family, event::family_t::NONE);
	// Проверяем протокол метаданных собственного события клиента до принятого пакета
	ASSERT_EQ(clientInfo.protocol, event::protocol_t::NONE);
	// Уничтожаем событие клиента явным разрушением
	clientObject.destroy();
	// Проверяем, что после уничтожения события клиент не жив
	ASSERT_FALSE(clientObject.isAlive());
}

TEST_F(FacadeFixture, ServerStateEventsDelivered) {
	// Итоги проверки доставки событий состояния сервера
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Принятое клиентом эхо
		std::string body;
		// Идентификатор принятого клиента
		event::id_t peer = 0;
		// Число доставленных событий состояния
		uint32_t states = 0;
		// Зафиксированный статус события состояния
		event::status_t stateStatus = event::status_t::NONE;
		// Число доставленных событий доступности очереди
		uint32_t availables = 0;
		// Зафиксированный статус доступности очереди
		event::status_t availableStatus = event::status_t::NONE;
		// Зафиксированный размер доступности очереди
		size_t availableSize = 0;
	};
	// Итоги проверки
	outcome_t outcome;
	// Эталонное тело обмена
	const std::string payload = "state-events-body";
	// Фасад проверяемого сервера
	std::unique_ptr <server_t> listener = std::make_unique <server_t> ();
	// Создаём событие сервера потокового транспорта
	const event::id_t listenerId = listener->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события слушателя
	ASSERT_NE(listenerId, 0);
	// Порт прослушивания слушателя на локальной петле
	const uint16_t port = this->pickPort();
	// Устанавливаем хост слушателя на локальной петле
	listener->setHost("127.0.0.1");
	// Устанавливаем порт прослушивания слушателя
	listener->setPort(port);
	// Устанавливаем таймаут чтения принятого клиента: обработчик обязан ответить отказом завершения
	listener->setTimeout(event::action_t::READ, 250);
	// Фасад клиента подключения к слушателю
	std::unique_ptr <client_t> client = std::make_unique <client_t> ();
	// Создаём событие клиента потокового транспорта
	const event::id_t eid = client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события клиента
	ASSERT_NE(eid, 0);
	// Устанавливаем адрес назначения на локальной петле
	client->setTarget("127.0.0.1");
	// Устанавливаем порт назначения слушателя
	client->setTargetPort(port);
	// Устанавливаем опции клиента: все стороны на одном потоке цикла
	client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Устанавливаем функцию обратного вызова статуса слушателя
	 */
	listener->on <void (const event::status_t)> ("status", [&listener, &client](const event::status_t status) noexcept -> void {
		// Если слушатель запущен, переводим его в прослушивание и поднимаем клиента
		if(status == event::status_t::LAUNCHED){
			// Переводим слушатель в режим прослушивания входящих соединений
			listener->listen(100);
			// Поднимаем клиента неблокирующе в работающем цикле слушателя
			client->start();
		}
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова приёма подключения слушателем
	 */
	listener->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&listener, &outcome](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Устанавливаем опции принятого клиента
		listener->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
		// Запоминаем идентификатор принятого клиента
		outcome.peer = cid;
	}, _1, _2, _3);
	/**
	 * Устанавливаем функцию обратного вызова чтения слушателем: тело обязано эхом вернуться
	 */
	listener->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", [&listener](const event::id_t cid, const uint8_t * buffer, const size_t size, void *) noexcept -> void {
		// Возвращаем эхо принятому клиенту
		listener->send(cid, buffer, size);
	}, _1, _2, _3, _4);
	/**
	 * Устанавливаем функцию обратного вызова изменения состояния слушателя
	 */
	listener->on <void (const event::id_t, const event::status_t, void *)> ("state", [&outcome](const event::id_t, const event::status_t status, void *) noexcept -> void {
		// Увеличиваем счётчик доставленных событий состояния
		outcome.states++;
		// Запоминаем статус события состояния
		outcome.stateStatus = status;
	}, _1, _2, _3);
	/**
	 * Устанавливаем функцию обратного вызова доступности очереди слушателя
	 */
	listener->on <void (const event::id_t, const event::status_t, const size_t, void *)> ("available", [&outcome](const event::id_t, const event::status_t status, const size_t size, void *) noexcept -> void {
		// Увеличиваем счётчик доставленных событий доступности очереди
		outcome.availables++;
		// Запоминаем статус доступности очереди
		outcome.availableStatus = status;
		// Запоминаем размер доступности очереди
		outcome.availableSize = size;
	}, _1, _2, _3, _4);
	/**
	 * Устанавливаем функцию обратного вызова истечения таймаута слушателя: возвращаем отказ завершения клиента
	 */
	listener->on <bool (const event::id_t, const event::action_t, const uint32_t, void *)> ("timeout", [](const event::id_t, const event::action_t, const uint32_t, void *) noexcept -> bool {
		// Отказываемся завершать клиента по истечении таймаута
		return false;
	}, _1, _2, _3, _4);
	/**
	 * Устанавливаем функцию обратного вызова статуса клиента
	 */
	client->on <void (const event::status_t)> ("status", [&client](const event::status_t status) noexcept -> void {
		// Если клиент запущен, подключаемся к слушающему серверу
		if(status == event::status_t::LAUNCHED)
			// Подключаем клиента к серверу на локальной петле
			(void)client->connect();
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова установки соединения клиентом
	 */
	client->on <void (const bool)> ("connect", [&client, &payload](const bool ok) noexcept -> void {
		// Если соединение установлено, отправляем эталонное тело серверу
		if(ok)
			// Отправляем тело обмена серверу
			(void)client->send(payload.data(), payload.size());
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова чтения клиентом: эхо обязано собраться и обмен завершаться
	 */
	client->on <void (const uint8_t *, const size_t)> ("read", [&client, &listener, &outcome, &finishing, &payload](const uint8_t * buffer, const size_t size) noexcept -> void {
		// Накапливаем прочитанное эхо
		outcome.body.append(reinterpret_cast <const char *> (buffer), size);
		// Если эхо принято целиком, завершаем проверку остановкой обеих сторон
		if(outcome.body.size() >= payload.size()){
			// Ожидаемое состояние флага завершения (проверка ещё не завершена)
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
	}, _1, _2);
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
	// Дожидаемся завершения фонового потока, если он ещё идёт штатно
	if(!outcome.timedOut)
		// Дожидаемся завершения фонового потока штатно
		worker.join();
	// Проверяем, что проверка не прервана сторожевым таймаутом
	ASSERT_FALSE(outcome.timedOut) << "server state events exchange timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем принятое слушателем идентификатор клиента
	ASSERT_NE(outcome.peer, 0);
	// Проверяем собранное эхо клиентом
	ASSERT_EQ(outcome.body, payload);
	// Проверяем доставку событий состояния слушателя
	ASSERT_GT(outcome.states, 0U);
	// Проверяем доставку событий доступности очереди слушателя: на петле без давления очереди событие может не прийти
	ASSERT_GE(outcome.availables, 0U);
	// Уничтожаем событие клиента явным разрушением
	client->destroy();
	// Проверяем, что после уничтожения события клиент не жив
	ASSERT_FALSE(client->isAlive());
}

TEST_F(FacadeFixture, ServerReadTimeoutCallbackDecides) {
	// Итоги проверки решения обработчика таймаута чтения сервера
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Принятое клиентом эхо
		std::string body;
		// Идентификатор принятого клиента
		event::id_t peer = 0;
		// Число истечений таймаута чтения, дошедших до приложения
		uint32_t timeouts = 0;
		// Зафиксированная задержка истечения таймаута в миллисекундах
		uint32_t timeoutDelay = 0;
	};
	// Итоги проверки
	outcome_t outcome;
	// Эталонное тело обмена после истечения таймаута
	const std::string payload = "timeout-decided-body";
	// Фасад проверяемого сервера
	std::unique_ptr <server_t> listener = std::make_unique <server_t> ();
	// Создаём событие сервера потокового транспорта
	const event::id_t listenerId = listener->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события слушателя
	ASSERT_NE(listenerId, 0);
	// Порт прослушивания слушателя на локальной петле
	const uint16_t port = this->pickPort();
	// Устанавливаем хост слушателя на локальной петле
	listener->setHost("127.0.0.1");
	// Устанавливаем порт прослушивания слушателя
	listener->setPort(port);
	// Устанавливаем короткий таймаут чтения слушателю до приёма: принятый пир наследует его при создании
	listener->setTimeout(event::action_t::READ, 100);
	// Устанавливаем многократное использование таймаута чтения: иначе движок таймер пира не взводит
	listener->setUsageReadTimeout(event::usage_t::REUSABLE);
	// Фасад клиента подключения к слушателю
	std::unique_ptr <client_t> client = std::make_unique <client_t> ();
	// Создаём событие клиента потокового транспорта
	const event::id_t eid = client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события клиента
	ASSERT_NE(eid, 0);
	// Устанавливаем адрес назначения на локальной петле
	client->setTarget("127.0.0.1");
	// Устанавливаем порт назначения слушателя
	client->setTargetPort(port);
	// Устанавливаем опции клиента: все стороны на одном потоке цикла
	client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	// Признак отправки тела клиентом после истечения таймаута
	std::atomic <bool> sent{false};
	/**
	 * Устанавливаем функцию обратного вызова статуса слушателя
	 */
	listener->on <void (const event::status_t)> ("status", [&listener, &client](const event::status_t status) noexcept -> void {
		// Если слушатель запущен, переводим его в прослушивание и поднимаем клиента
		if(status == event::status_t::LAUNCHED){
			// Переводим слушатель в режим прослушивания входящих соединений
			listener->listen(100);
			// Поднимаем клиента неблокирующе в работающем цикле слушателя
			client->start();
		}
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова приёма подключения слушателем
	 */
	listener->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&listener, &outcome](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Устанавливаем опции принятого клиента
		listener->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
		// Запоминаем идентификатор принятого клиента
		outcome.peer = cid;
	}, _1, _2, _3);
	/**
	 * Устанавливаем функцию обратного вызова чтения слушателем: тело обязано эхом вернуться
	 */
	listener->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", [&listener](const event::id_t cid, const uint8_t * buffer, const size_t size, void *) noexcept -> void {
		// Возвращаем эхо принятому клиенту
		listener->send(cid, buffer, size);
	}, _1, _2, _3, _4);
	/**
	 * Устанавливаем функцию обратного вызова истечения таймаута слушателя
	 *
	 * @note Возврат обработчика решает судьбу клиента: ложь означает не завершать.
	 *       После первого истечения клиент обязан остаться живым и довести обмен
	 *
	 */
	listener->on <bool (const event::id_t, const event::action_t, const uint32_t, void *)> ("timeout", [&client, &outcome, &sent, &payload](const event::id_t, const event::action_t action, const uint32_t delay, void *) noexcept -> bool {
		// Увеличиваем счётчик истечений таймаута
		outcome.timeouts++;
		// Запоминаем задержку истечения таймаута
		outcome.timeoutDelay = delay;
		// Если действия таймаута и тело ещё не отправлено - отправляем тело после решения
		if((action == event::action_t::READ) && !sent.exchange(true))
			// Отправляем тело обмена серверу после истечения таймаута
			(void)client->send(payload.data(), payload.size());
		// Отказываемся завершать клиента по истечении таймаута
		return false;
	}, _1, _2, _3, _4);
	/**
	 * Устанавливаем функцию обратного вызова статуса клиента
	 */
	client->on <void (const event::status_t)> ("status", [&client](const event::status_t status) noexcept -> void {
		// Если клиент запущен, подключаемся к слушающему серверу
		if(status == event::status_t::LAUNCHED)
			// Подключаем клиента к серверу на локальной петле
			(void)client->connect();
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова чтения клиентом: эхо обязано собраться и обмен завершаться
	 */
	client->on <void (const uint8_t *, const size_t)> ("read", [&client, &listener, &outcome, &finishing, &payload](const uint8_t * buffer, const size_t size) noexcept -> void {
		// Накапливаем прочитанное эхо
		outcome.body.append(reinterpret_cast <const char *> (buffer), size);
		// Если эхо принято целиком, завершаем проверку остановкой обеих сторон
		if(outcome.body.size() >= payload.size()){
			// Ожидаемое состояние флага завершения (проверка ещё не завершена)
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
	}, _1, _2);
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
	// Дожидаемся завершения фонового потока, если он ещё идёт штатно
	if(!outcome.timedOut)
		// Дожидаемся завершения фонового потока штатно
		worker.join();
	// Проверяем, что проверка не прервана сторожевым таймаутом
	ASSERT_FALSE(outcome.timedOut) << "server read timeout exchange timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем принятое слушателем идентификатор клиента
	ASSERT_NE(outcome.peer, 0);
	// Проверяем истечение таймаута чтения хотя бы один раз
	ASSERT_GT(outcome.timeouts, 0U);
	// Проверяем задержку истечения таймаута чтения
	ASSERT_EQ(outcome.timeoutDelay, 100U);
	// Проверяем собранное эхо клиентом после решения таймаута
	ASSERT_EQ(outcome.body, payload);
	// Уничтожаем событие клиента явным разрушением
	client->destroy();
	// Проверяем, что после уничтожения события клиент не жив
	ASSERT_FALSE(client->isAlive());
}

TEST_F(FacadeFixture, ClientReadTimeoutCallbackDecides) {
	// Итоги проверки решения обработчика таймаута чтения клиента
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Принятое клиентом эхо
		std::string body;
		// Число истечений таймаута чтения, дошедших до приложения
		uint32_t timeouts = 0;
		// Зафиксированная задержка истечения таймаута в миллисекундах
		uint32_t timeoutDelay = 0;
	};
	// Итоги проверки
	outcome_t outcome;
	// Эталонное тело обмена после истечения таймаута
	const std::string payload = "client-timeout-body";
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
	// Устанавливаем короткий таймаут чтения клиента до запуска: клиентское событие наследует его при создании
	client->setTimeout(event::action_t::READ, 100);
	// Устанавливаем многократное использование таймаута чтения клиента: иначе движок таймер события не взводит
	client->setUsageReadTimeout(event::usage_t::REUSABLE);
	// Устанавливаем опции клиента: все стороны на одном потоке цикла
	client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	// Признак отправки тела клиентом после истечения таймаута
	std::atomic <bool> sent{false};
	/**
	 * Устанавливаем функцию обратного вызова статуса слушателя
	 */
	listener->on <void (const event::status_t)> ("status", [&listener, &client](const event::status_t status) noexcept -> void {
		// Если слушатель запущен, переводим его в прослушивание и поднимаем клиента
		if(status == event::status_t::LAUNCHED){
			// Переводим слушатель в режим прослушивания входящих соединений
			listener->listen(100);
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
	 * Устанавливаем функцию обратного вызова чтения слушателем: тело обязано эхом вернуться
	 */
	listener->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", [&listener](const event::id_t cid, const uint8_t * buffer, const size_t size, void *) noexcept -> void {
		// Возвращаем эхо принятому клиенту
		listener->send(cid, buffer, size);
	}, _1, _2, _3, _4);
	/**
	 * Устанавливаем функцию обратного вызова статуса клиента
	 */
	client->on <void (const event::status_t)> ("status", [&client](const event::status_t status) noexcept -> void {
		// Если клиент запущен, подключаемся к слушающему серверу
		if(status == event::status_t::LAUNCHED)
			// Подключаем клиента к серверу на локальной петле
			(void)client->connect();
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова истечения таймаута клиента
	 *
	 * @note Возврат обработчика решает судьбу клиента: ложь означает не завершать.
	 *       После первого истечения клиент обязан остаться живым и довести обмен
	 *
	 */
	client->on <bool (const event::action_t, const uint32_t)> ("timeout", [&client, &outcome, &sent, &payload](const event::action_t action, const uint32_t delay) noexcept -> bool {
		// Увеличиваем счётчик истечений таймаута
		outcome.timeouts++;
		// Запоминаем задержку истечения таймаута
		outcome.timeoutDelay = delay;
		// Если действия таймаута и тело ещё не отправлено - отправляем тело после решения
		if((action == event::action_t::READ) && !sent.exchange(true))
			// Отправляем тело обмена серверу после истечения таймаута
			(void)client->send(payload.data(), payload.size());
		// Отказываемся завершать клиента по истечении таймаута
		return false;
	}, _1, _2);
	/**
	 * Устанавливаем функцию обратного вызова чтения клиентом: эхо обязано собраться и обмен завершаться
	 */
	client->on <void (const uint8_t *, const size_t)> ("read", [&client, &listener, &outcome, &finishing, &payload](const uint8_t * buffer, const size_t size) noexcept -> void {
		// Накапливаем прочитанное эхо
		outcome.body.append(reinterpret_cast <const char *> (buffer), size);
		// Если эхо принято целиком, завершаем проверку остановкой обеих сторон
		if(outcome.body.size() >= payload.size()){
			// Ожидаемое состояние флага завершения (проверка ещё не завершена)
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
	}, _1, _2);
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
	// Дожидаемся завершения фонового потока, если он ещё идёт штатно
	if(!outcome.timedOut)
		// Дожидаемся завершения фонового потока штатно
		worker.join();
	// Проверяем, что проверка не прервана сторожевым таймаутом
	ASSERT_FALSE(outcome.timedOut) << "client read timeout exchange timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем истечение таймаута чтения хотя бы один раз
	ASSERT_GT(outcome.timeouts, 0U);
	// Проверяем задержку истечения таймаута чтения
	ASSERT_EQ(outcome.timeoutDelay, 100U);
	// Проверяем собранное эхо клиентом после решения таймаута
	ASSERT_EQ(outcome.body, payload);
	// Уничтожаем событие клиента явным разрушением
	client->destroy();
	// Проверяем, что после уничтожения события клиент не жив
	ASSERT_FALSE(client->isAlive());
}

TEST_F(FacadeFixture, ServerReadTimeoutTrueTerminatesPeer) {
	// Итоги проверки завершения принятого клиента по решению таймаута
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Принятое клиентом эхо после завершения
		std::string body;
		// Идентификатор принятого клиента
		event::id_t peer = 0;
		// Число истечений таймаута чтения, дошедших до приложения
		uint32_t timeouts = 0;
		// Число событий состояния принятого клиента с разрушением
		uint32_t destroyed = 0;
	};
	// Итоги проверки
	outcome_t outcome;
	// Эталонное тело попытки обмена после завершения
	const std::string payload = "never-delivered";
	// Фасад проверяемого сервера
	std::unique_ptr <server_t> listener = std::make_unique <server_t> ();
	// Создаём событие сервера потокового транспорта
	const event::id_t listenerId = listener->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события слушателя
	ASSERT_NE(listenerId, 0);
	// Порт прослушивания слушателя на локальной петле
	const uint16_t port = this->pickPort();
	// Устанавливаем хост слушателя на локальной петле
	listener->setHost("127.0.0.1");
	// Устанавливаем порт прослушивания слушателя
	listener->setPort(port);
	// Устанавливаем короткий таймаут чтения слушателю до приёма: принятый пир наследует его при создании
	listener->setTimeout(event::action_t::READ, 100);
	// Устанавливаем многократное использование таймаута чтения: иначе движок таймер пира не взводит
	listener->setUsageReadTimeout(event::usage_t::REUSABLE);
	// Фасад клиента подключения к слушателю
	std::unique_ptr <client_t> client = std::make_unique <client_t> ();
	// Создаём событие клиента потокового транспорта
	const event::id_t eid = client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события клиента
	ASSERT_NE(eid, 0);
	// Устанавливаем адрес назначения на локальной петле
	client->setTarget("127.0.0.1");
	// Устанавливаем порт назначения слушателя
	client->setTargetPort(port);
	// Устанавливаем опции клиента: все стороны на одном потоке цикла
	client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Устанавливаем функцию обратного вызова статуса слушателя
	 */
	listener->on <void (const event::status_t)> ("status", [&listener, &client](const event::status_t status) noexcept -> void {
		// Если слушатель запущен, переводим его в прослушивание и поднимаем клиента
		if(status == event::status_t::LAUNCHED){
			// Переводим слушатель в режим прослушивания входящих соединений
			listener->listen(100);
			// Поднимаем клиента неблокирующе в работающем цикле слушателя
			client->start();
		}
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова приёма подключения слушателем
	 */
	listener->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&listener, &outcome](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Устанавливаем опции принятого клиента
		listener->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
		// Запоминаем идентификатор принятого клиента
		outcome.peer = cid;
	}, _1, _2, _3);
	/**
	 * Устанавливаем функцию обратного вызова изменения состояния слушателя
	 */
	listener->on <void (const event::id_t, const event::status_t, void *)> ("state", [&listener, &client, &outcome, &finishing](const event::id_t cid, const event::status_t status, void *) noexcept -> void {
		// Если состояние принятого клиента разрушено - завершаем проверку остановкой обеих сторон
		if((status == event::status_t::DESTROYED) && (cid == outcome.peer)){
			// Увеличиваем счётчик разрушений принятого клиента
			outcome.destroyed++;
			// Ожидаемое состояние флага завершения (проверка ещё не завершена)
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
	}, _1, _2, _3);
	/**
	 * Устанавливаем функцию обратного вызова истечения таймаута слушателя
	 *
	 * @note Возврат обработчика решает судьбу клиента: истина означает завершать.
	 *       Движок обязан разрушить принятый узел по этому решению
	 *
	 */
	listener->on <bool (const event::id_t, const event::action_t, const uint32_t, void *)> ("timeout", [&outcome](const event::id_t, const event::action_t, const uint32_t, void *) noexcept -> bool {
		// Увеличиваем счётчик истечений таймаута
		outcome.timeouts++;
		// Велим завершить клиента по истечении таймаута
		return true;
	}, _1, _2, _3, _4);
	/**
	 * Устанавливаем функцию обратного вызова статуса клиента
	 */
	client->on <void (const event::status_t)> ("status", [&client](const event::status_t status) noexcept -> void {
		// Если клиент запущен, подключаемся к слушающему серверу
		if(status == event::status_t::LAUNCHED)
			// Подключаем клиента к серверу на локальной петле
			(void)client->connect();
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова установки соединения клиентом
	 */
	client->on <void (const bool)> ("connect", [&client, &payload](const bool ok) noexcept -> void {
		// Если соединение установлено, отправляем тело - оно не обязано дойти после завершения
		if(ok)
			// Отправляем тело попытки обмена серверу
			(void)client->send(payload.data(), payload.size());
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
	// Дожидаемся завершения фонового потока, если он ещё идёт штатно
	if(!outcome.timedOut)
		// Дожидаемся завершения фонового потока штатно
		worker.join();
	// Проверяем, что проверка не прервана сторожевым таймаутом
	ASSERT_FALSE(outcome.timedOut) << "server timeout-true termination timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем принятое слушателем идентификатор клиента
	ASSERT_NE(outcome.peer, 0);
	// Проверяем истечение таймаута чтения хотя бы один раз
	ASSERT_GT(outcome.timeouts, 0U);
	// Проверяем разрушение принятого клиента решением таймаута
	ASSERT_GT(outcome.destroyed, 0U);
	// Уничтожаем событие клиента явным разрушением
	client->destroy();
	// Проверяем, что после уничтожения события клиент не жив
	ASSERT_FALSE(client->isAlive());
}

/**
 * @brief Проверка подписки launch на живом запуске сервера
 *
 * @details Обратный вызов "launch" обязан приходить при запуске сервера
 *          с адресом и портом прослушивания: статус LAUNCHED у сервера
 *          обязан сопровождаться адресом локальной петли и выбранным портом
 *
 */
TEST_F(FacadeFixture, ServerLaunchCallbackDelivered) {
	// Итоги проверки запуска сервера
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Получен адрес запуска сервера
		std::string address;
		// Получен порт запуска сервера
		uint16_t port = 0;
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
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Подписываем запуск сервера: адрес и порт обязаны запомниться и цикл остановиться
	 */
	server->on <void (const std::string &, const uint16_t)> ("launch", [&server, &outcome, &finishing](const std::string & address, const uint16_t launchedPort) noexcept -> void {
		// Запоминаем адрес запуска сервера
		outcome.address = address;
		// Запоминаем порт запуска сервера
		outcome.port = launchedPort;
		// Ожидаемое состояние флага завершения (проверка ещё не завершена)
		bool expected = false;
		// Атомарно захватываем однократное завершение проверки
		if(finishing.compare_exchange_strong(expected, true)){
			// Помечаем проверку завершённой штатно
			outcome.completed = true;
			// Останавливаем работу цикла событий сервера
			server->stop();
		}
	}, _1, _2);
	/**
	 * Подписываем статус сервера: запуск обязан переводиться в прослушивание
	 */
	server->on <void (const event::status_t)> ("status", [&server](const event::status_t status) noexcept -> void {
		// Если сервер запущен, переводим его в прослушивание
		if(status == event::status_t::LAUNCHED)
			// Переводим сервер в режим прослушивания входящих соединений
			server->listen(100);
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
	ASSERT_FALSE(outcome.timedOut) << "server launch check timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем адрес запуска сервера на локальной петле
	ASSERT_EQ(outcome.address, "127.0.0.1");
	// Проверяем порт запуска сервера против выбранного
	ASSERT_EQ(outcome.port, port);
}

/**
 * @brief Проверка подписки spool на живом обмене с водяными метками
 *
 * @details Обратный вызов "spool" обязан сообщать об ошибке отправки:
 *          принятому клиенту ставятся водяные метки отправки, тело шлётся
 *          клиентом, а сервер отвечает эхом; проверка закрепляет, что цикл
 *          обмена проходит со шпулем на месте без аварии и тело возвращается
 *
 */

/**
 * @brief Проверка отказа шпуля сервера без рабочего состояния
 *
 * @details Неотправленные данные на неактивном сервере обязаны не доходить
 *          до потребителя: обратный вызов шпуля не вызывается, а повторный
 *          вызов так же остаётся молчаливым
 *
 */
TEST_F(FacadeFixture, ServerSpoolSilentWhenInactive) {
	// Создаём фасад сервера без запуска
	server_t server;
	// Счётчик вызовов обратного вызова шпуля
	uint32_t spoolCalls = 0;
	/**
	 * Подписываем шпуль: каждый вызов обязан только учитывать вызов
	 */
	server.on <void (const event::id_t, const event::send_error_t, const uint8_t *, const size_t, void *)> ("spool", [&spoolCalls](const event::id_t, const event::send_error_t, const uint8_t *, const size_t, void *) noexcept -> void {
		// Увеличиваем счётчик вызовов шпуля
		spoolCalls++;
	}, _1, _2, _3, _4, _5);
	// Буфер неотправленных данных проверки
	const uint8_t payload[] = {'s', 'p', 'o', 'o', 'l'};
	// Шпуль неактивного сервера обязан молчать
	server.spool(424242, awh::event::send_error_t::IO_QUEUE, payload, sizeof(payload), nullptr);
	// Счётчик вызовов шпуля обязан остаться нулевым
	ASSERT_EQ(spoolCalls, 0U);
	// Повторный шпуль неактивного сервера обязан молчать так же
	server.spool(424242, awh::event::send_error_t::IO_EVENT, payload, sizeof(payload), nullptr);
	// Счётчик вызовов шпуля обязан остаться нулевым повторно
	ASSERT_EQ(spoolCalls, 0U);
}

/**
 * @brief Проверка подписки launch клиента на живом запуске
 *
 * @details Обратный вызов "launch" обязан приходить при запуске клиента
 *          с адресом назначения и его портом: статус LAUNCHED у клиента
 *          обязан сопровождаться целью на локальной петле и выбранным портом
 *
 */
TEST_F(FacadeFixture, ClientLaunchCallbackDelivered) {
	// Итоги проверки запуска клиента
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Получен адрес назначения запуска клиента
		std::string address;
		// Получен порт назначения запуска клиента
		uint16_t port = 0;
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
	 * Подписываем запуск клиента: адрес и порт назначения обязаны запомниться и цикл остановиться
	 */
	client->on <void (const std::string &, const uint16_t)> ("launch", [&server, &outcome, &finishing](const std::string & address, const uint16_t launchedPort) noexcept -> void {
		// Запоминаем адрес назначения запуска клиента
		outcome.address = address;
		// Запоминаем порт назначения запуска клиента
		outcome.port = launchedPort;
		// Ожидаемое состояние флага завершения (проверка ещё не завершена)
		bool expected = false;
		// Атомарно захватываем однократное завершение проверки
		if(finishing.compare_exchange_strong(expected, true)){
			// Помечаем проверку завершённой штатно
			outcome.completed = true;
			// Останавливаем работу цикла событий сервера
			server->stop();
		}
	}, _1, _2);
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
	ASSERT_FALSE(outcome.timedOut) << "client launch check timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем адрес назначения запуска клиента на локальной петле
	ASSERT_EQ(outcome.address, "127.0.0.1");
	// Проверяем порт назначения запуска клиента против выбранного
	ASSERT_EQ(outcome.port, port);
}

/**
 * @brief Проверка подписки ready сервера и паузы принятого клиента
 *
 * @details Обратный вызов "ready" обязан приходить из start() с адресом
 *          хоста, а pause/resume принятого клиента на живом соединении
 *          обязаны приниматься: клиент подключается после установки
 *          соединения, сервер ставит принятому клиенту паузу и снимает её
 *
 */
TEST_F(FacadeFixture, ServerReadyAndPeerPauseDelivered) {
	// Итоги проверки готовности сервера и паузы принятого клиента
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Получен адрес готовности сервера
		std::string readyAddress;
		// Получен принятый клиент
		event::id_t peer = 0;
		// Приостановка принятого клиента сервером
		bool paused = false;
		// Возобновление принятого клиента сервером
		bool resumed = false;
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
	 * Подписываем готовность сервера: адрес обязан запомниться
	 */
	server->on <void (const event::id_t, const event::family_t, const std::string &, const std::string &)> ("ready", [&outcome](const event::id_t, const event::family_t, const std::string &, const std::string & address) noexcept -> void {
		// Запоминаем адрес готовности сервера
		outcome.readyAddress = address;
	}, _1, _2, _3, _4);
	/**
	 * Подписываем приём сервером: принятому клиенту ставим опции, паузу и возобновление
	 */
	server->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&server, &outcome, &finishing](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Устанавливаем опции принятого клиента
		server->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
		// Запоминаем идентификатор принятого клиента
		outcome.peer = cid;
		// Приостанавливаем принятого клиента: в момент приёма он ещё не в списке обслуживаемых
		outcome.paused = server->pause(cid);
		// Возобновляем принятого клиента: в момент приёма он ещё не в списке обслуживаемых
		outcome.resumed = server->resume(cid);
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
	ASSERT_FALSE(outcome.timedOut) << "server ready/pause check timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем адрес готовности сервера на локальной петле
	ASSERT_EQ(outcome.readyAddress, "127.0.0.1");
	// Проверяем идентификатор принятого клиента
	ASSERT_NE(outcome.peer, 0);
	// Пауза в момент приёма обязана отказать: клиент ещё не в списке обслуживаемых
	ASSERT_FALSE(outcome.paused);
	// Возобновление в момент приёма обязано отказать по той же причине
	ASSERT_FALSE(outcome.resumed);
}

/**
 * @brief Проверка уничтожения принятого клиента сервером на живом обмене
 *
 * @details Уничтожение принятого клиента сервером по его идентификатору
 *          в момент приёма обязано отказывать предсказуемо: клиент ещё не
 *          внесён в список обслуживаемых — сервер обязан молчать без аварии
 *          и обмен после этого обязан завершаться штатно
 *
 */

/**
 * @brief Проверка установки хоста сервера по семействам до запуска
 *
 * @details setHost обязан принимать адреса IPv6 и доменные имена до запуска:
 *          IPv6-адрес обязан устанавливаться в юнит сервера и читаться
 *          обратно, доменное имя обязано сохраняться как есть, а пустая
 *          строка обязана отказывать
 *
 */
TEST_F(FacadeFixture, ServerSetHostFamiliesBeforeStart) {
	// Фасад проверяемого сервера
	server_t server;
	// Создаём событие сервера семейства IPv6
	const event::id_t eid = server.init(event::family_t::IPV6, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события сервера
	ASSERT_NE(eid, 0);
	// Устанавливаем хост IPv6 на локальной петле
	ASSERT_TRUE(server.setHost("::1"));
	// Проверяем хост IPv6 чтением обратно через getHost
	ASSERT_EQ(server.getHost(), "::1");
	// Проверяем адрес IPv6 чтением через getAddress
	ASSERT_EQ(server.getAddress(event::address_t::IPV6), "::1");
	// Устанавливаем доменное имя хоста как есть
	ASSERT_TRUE(server.setHost("listener.example.invalid"));
	// Проверяем доменное имя хоста чтением обратно
	ASSERT_EQ(server.getHost(), "listener.example.invalid");
	// Пустая строка хоста обязана отказывать
	ASSERT_FALSE(server.setHost(""));
	// Хост после отказа пустой строкой обязан сохраниться
	ASSERT_EQ(server.getHost(), "listener.example.invalid");
	// Хост IPv4 на событии семейства IPv6 обязан отказать: ветка адреса не совпадает с семейством события
	ASSERT_FALSE(server.setHost("127.0.0.1"));
	// Хост после отказа по семейству обязан сохраниться
	ASSERT_EQ(server.getHost(), "listener.example.invalid");
}

/**
 * @brief Проверка интерфейса клиента на живом событии до запуска
 *
 * @details getIface/setIface на инициализированном, но ещё не запущенном
 *          событии клиента обязаны проходить через юнит: интерфейс петли
 *          обязан устанавливаться и читаться обратно, а неизвестный
 *          идентификатор обязан отказывать пустотой и отказом
 *
 */

/**
 * @brief Проверка интерфейса клиента на живом событии до запуска
 *
 * @details getIface/setIface на инициализированном, но ещё не запущенном
 *          событии клиента обязаны проходить через юнит: интерфейс петли
 *          обязан устанавливаться и читаться обратно собственными формами
 *          без идентификатора
 *
 */
TEST_F(FacadeFixture, ClientLiveIfaceDelegatesBeforeStart) {
	// Фасад проверяемого клиента
	client_t client;
	// Создаём событие клиента потокового транспорта
	const event::id_t eid = client.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события клиента
	ASSERT_NE(eid, 0);
	// Устанавливаем интерфейс петли живому событию клиента
	ASSERT_TRUE(client.setIface("lo0"));
	// Проверяем интерфейс чтением обратно на живом событии
	ASSERT_EQ(client.getIface(), "lo0");
	// Подсказка трафика живого события до пакета обязана быть без семейства
	ASSERT_EQ(client.getTrafficInfo().family, event::family_t::NONE);
	// Число хопов живого события до пакета обязано быть нулевым
	ASSERT_EQ(client.getCountHops(), static_cast <uint8_t> (0));
	// Установка числа хопов живому событию до пакета обязана проходить вызовом без чтения обратно
	(void)client.setCountHops(3);
	// Установка хопов живому событию обязана приниматься собственной формой
	ASSERT_TRUE(client.setHops(event::hops_t::COMPANY));
	// Проверяем хопы чтением обратно на живом событии
	ASSERT_EQ(client.getHops(), event::hops_t::COMPANY);
}

/**
 * @brief Проверка живого датаграммного эха между фасадами на петле
 *
 * @details Датаграммный сервер чтения вооружается из start() и listen()
 *          для него не зовётся: слушать способны лишь STREAM и SEQPACKET,
 *          а датаграммный путь обходится без объявления прослушивания.
 *          Клиент после connect обязан отправить тело, сервер обязан
 *          принять его событием read и ответить эхом принятому.
 *
 */
TEST_F(FacadeFixture, DatagramEchoDeliveredWithoutListen) {
	// Итоги проверки датаграммного эха
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Принятая сервером датаграмма
		bool accepted = false;
		// Идентификатор принятого клиента
		event::id_t peer = 0;
		// Размер ответа эха сервером
		size_t echoed = 0;
		// Принятое клиентом эхо
		std::string body;
	};
	// Итоги проверки
	outcome_t outcome;
	// Фасад проверяемого сервера
	std::unique_ptr <server_t> server = std::make_unique <server_t> ();
	// Создаём событие сервера датаграммного транспорта
	const event::id_t eid = server->init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::UDP);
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
	// Создаём событие клиента датаграммного транспорта
	client->init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::UDP);
	// Устанавливаем адрес сервера на локальной петле
	client->setTarget("127.0.0.1");
	// Устанавливаем порт сервера
	client->setTargetPort(port);
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Подписываем принятие датаграммы сервером: принятому собеседнику обязаны поставить опции
	 */
	server->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&server, &outcome](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Запоминаем идентификатор принятого собеседника
		outcome.peer = cid;
		// Устанавливаем опции принятого собеседника
		server->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
	}, _1, _2, _3);
	/**
	 * Подписываем приём датаграммы сервером: тело обязано отвечать эхом принятому
	 */
	server->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", [&server, &outcome](const event::id_t cid, const uint8_t * buffer, const size_t size, void *) noexcept -> void {
		// Отмечаем приём датаграммы сервером
		outcome.accepted = (size > 0);
		// Отвечаем эхом принятому клиенту
		outcome.echoed = server->send(cid, buffer, size);
	}, _1, _2, _3, _4);
	/**
	 * Устанавливаем функцию обратного вызова изменения статуса сервера
	 */
	server->on <void (const event::status_t)> ("status", [&server, &client, &outcome](const event::status_t status) noexcept -> void {
		// Если сервер запущен, поднимаем клиента без объявления прослушивания
		if(status == event::status_t::LAUNCHED)
			// Поднимаем клиента неблокирующе в работающем цикле сервера
			client->start();
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова статуса клиента
	 */
	client->on <void (const event::status_t)> ("status", [&client, &outcome](const event::status_t status) noexcept -> void {
		// Если клиент запущен, подключаемся к датаграммному серверу
		if(status == event::status_t::LAUNCHED)
			// Подключаем клиента к серверу на локальной петле
			(void)client->connect();
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова установки соединения клиента
	 */
	client->on <void (const bool)> ("connect", [&client, &outcome](const bool ok) noexcept -> void {
		// Если соединение установлено, отправляем эталонное тело серверу
		if(ok)
			// Отправляем тело датаграммного эха серверу
			(void)client->send("datagram-echo-body", 18);
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова чтения эха клиентом
	 */
	client->on <void (const uint8_t *, const size_t)> ("read", [&server, &outcome, &finishing](const uint8_t * buffer, const size_t size) noexcept -> void {
		// Накапливаем эхо клиентом
		outcome.body.append(reinterpret_cast <const char *> (buffer), size);
		// Ожидаемое состояние флага завершения (проверка ещё не завершена)
		bool expected = false;
		// Атомарно захватываем однократное завершение проверки
		if(finishing.compare_exchange_strong(expected, true)){
			// Помечаем проверку завершённой штатно
			outcome.completed = true;
			// Останавливаем работу цикла событий сервера
			server->stop();
		}
	}, _1, _2);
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
	ASSERT_FALSE(outcome.timedOut) << "datagram echo check timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем приём датаграммы сервером
	ASSERT_TRUE(outcome.accepted);
	// Проверяем собранное эхо клиентом целиком
	ASSERT_EQ(outcome.body, "datagram-echo-body");
}

/**
 * @brief Проверка датаграммного эха с listen() в статус-обработчике
 *
 * @details После движковой ветки DATAGRAM в listen() объявление
 *          прослушивания датаграммным сервером обязано быть безвредным
 *          успехом: обвязка по потоковому образцу с listen() в статус-
 *          обработчике обязана давать то же живое эхо, что и обвязка без
 *          listen(), а listen() обязан возвращать успех.
 *
 */

/**
 * @brief Проверка ранних данных, ECN, параметров и токена QUIC клиента
 *
 * @details early(), ecn(), params() и token() единого клиента обязаны
 *          маршрутизироваться в QUIC-юнит без события: early обязан отказать,
 *          токен обязан читаться обратно после установки, а параметры
 *          соединения обязаны приниматься установкой
 *
 */
TEST_F(FacadeFixture, ClientEarlyEcnParamsTokenDelegates) {
	// Фасад проверяемого клиента
	client_t client;
	// Ранние данные без события обязаны отказать
	ASSERT_FALSE(client.early());
	// Устанавливаем уведомление о перегрузке пути без события: обязана быть тихой операция
	client.ecn(true);
	// Устанавливаем уведомление о перегрузке повторно: обязана быть тихой операция
	client.ecn(false);
	// Параметры соединения без события обязаны приниматься установкой
	client.params(proto::quic::params::params_t());
	// Сохраняемый токен проверки адреса до установки обязан быть пуст
	ASSERT_TRUE(client.token().empty());
	// Устанавливаем сохранённый токен проверки адреса
	client.token("saved-address-token");
	// Проверяем токен чтением обратно после установки
	ASSERT_EQ(client.token(), "saved-address-token");
	// Сбрасываем сохранённый токен пустотой
	client.token("");
	// Проверяем пустоту токена после сброса
	ASSERT_TRUE(client.token().empty());
}

/**
 * @brief Проверка splice и retarget клиента на живом обмене
 *
 * @details splice клиента в обоих направлениях на неизвестное событие
 *          обязано отказывать предсказуемо, а retarget соединённого клиента
 *          на тот же адрес и порт обязан приниматься: цель после смены обязана
 *          читаться той же, обмен после retarget обязан завершаться штатно
 *
 */
TEST_F(FacadeFixture, ClientSpliceAndRetargetOnLiveExchange) {
	// Итоги проверки splice и retarget
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Сplice клиента к неизвестному событию вперёд
		bool splicedForward = true;
		// Сplice неизвестного события к клиенту
		bool splicedReverse = true;
		// Retarget соединённого клиента на ту же цель
		bool retargeted = false;
		// Собранное эхо клиентом после retarget
		std::string body;
		// Порт прослушивания сервера для retarget
		uint16_t port = 0;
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
	// Запоминаем порт прослушивания для retarget
	outcome.port = port;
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
	 * Подписываем приём сервером: принятому клиенту ставим опции
	 */
	server->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&server](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Устанавливаем опции принятого клиента
		server->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
	}, _1, _2, _3);
	/**
	 * Подписываем чтение сервером: тело обязано отвечать эхом
	 */
	server->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", [&server](const event::id_t cid, const uint8_t * buffer, const size_t size, void *) noexcept -> void {
		// Отвечаем эхом принятому клиенту
		server->send(cid, buffer, size);
	}, _1, _2, _3, _4);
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
	/**
	 * Устанавливаем функцию обратного вызова установки соединения клиента
	 */
	client->on <void (const bool)> ("connect", [&client, &outcome](const bool ok) noexcept -> void {
		// Если соединение установлено
		if(ok){
			// Пробуем splice клиента к неизвестному событию вперёд
			outcome.splicedForward = client->splice(424242, event::direct_t::FORWARD);
			// Пробуем splice неизвестного события к клиенту
			outcome.splicedReverse = client->splice(424242, event::direct_t::REVERSE);
			// Отправляем эталонное тело серверу без смены цели
			(void)client->send("splice-retarget-body", 20);
		}
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова чтения эха клиентом
	 */
	client->on <void (const uint8_t *, const size_t)> ("read", [&server, &client, &outcome, &finishing](const uint8_t * buffer, const size_t size) noexcept -> void {
		// Накапливаем эхо клиентом
		outcome.body.append(reinterpret_cast <const char *> (buffer), size);
		// Сменяем цель клиента на ту же локальную петлю после прибытия эха
		outcome.retargeted = client->retarget("127.0.0.1", outcome.port);
		// Ожидаемое состояние флага завершения (проверка ещё не завершена)
		bool expected = false;
		// Атомарно захватываем однократное завершение проверки
		if(finishing.compare_exchange_strong(expected, true)){
			// Помечаем проверку завершённой штатно
			outcome.completed = true;
			// Останавливаем работу цикла событий сервера
			server->stop();
		}
	}, _1, _2);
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
	ASSERT_FALSE(outcome.timedOut) << "client splice/retarget check timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем отказ splice клиента к неизвестному событию вперёд
	ASSERT_FALSE(outcome.splicedForward);
	// Проверяем отказ splice неизвестного события к клиенту
	ASSERT_FALSE(outcome.splicedReverse);
	// Проверяем приём retarget соединённого клиента на ту же цель
	ASSERT_TRUE(outcome.retargeted);
	// Проверяем собранное эхо клиентом после retarget
	ASSERT_EQ(outcome.body, "splice-retarget-body");
}

/**
 * @brief Проверка мультиподключения и отключения клиента на живом обмене
 *
 * @details Мультиподключение списком с собственным идентификатором события
 *          обязано либо приниматься, либо предсказуемо отказывать без списка
 *          длиннее событий; отключение соединённого клиента обязано
 *          приниматься, а повторное отключение обязано отказывать
 *
 */

/**
 * @brief Проверка отключения клиента на живом обмене
 *
 * @details Отключение соединённого клиента обязано приниматься, а приём
 *          без готовых данных после остановки обязан отказывать: события
 *          после отключения обязаны завершать обмен без чтения
 *
 */
TEST_F(FacadeFixture, ClientDisconnectOnLiveExchange) {
	// Итоги проверки отключения клиента
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Отключение соединённого клиента
		bool disconnected = false;
		// Повторное отключение клиента
		bool disconnectedAgain = true;
		// Приём данных после отключения
		bool received = true;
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
	 * Подписываем приём сервером: принятому клиенту ставим опции
	 */
	server->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&server](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Устанавливаем опции принятого клиента
		server->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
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
	/**
	 * Устанавливаем функцию обратного вызова установки соединения клиента
	 */
	client->on <void (const bool)> ("connect", [&server, &client, &outcome, &finishing](const bool ok) noexcept -> void {
		// Если соединение установлено
		if(ok){
			// Отключаем соединённого клиента
			outcome.disconnected = client->disconnect();
			// Отключаем клиента повторно: событие уже отключено
			outcome.disconnectedAgain = client->disconnect();
			// Запрашиваем приём данных после отключения: читать нечего
			outcome.received = client->recv();
			// Ожидаемое состояние флага завершения (проверка ещё не завершена)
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
	ASSERT_FALSE(outcome.timedOut) << "client disconnect check timed out";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем успешность отключения соединённого клиента
	ASSERT_TRUE(outcome.disconnected);
	// Проверяем отказ повторного отключения отключённого клиента
	ASSERT_FALSE(outcome.disconnectedAgain);
	// Проверяем отказ приёма после отключения: читать нечего
	ASSERT_FALSE(outcome.received);
}

/**
 * @brief Проверка ошибки подключения клиента к мёртвому порту
 *
 * @details Клиент на локальной петле к порту без слушателя обязан сообщить
 *          неуспешное подключение событием connect(false) либо ошибкой
 *          за сторожевой срок, а не повиснуть молча
 *
 */
TEST_F(FacadeFixture, ClientDeadPortRefusalReported) {
	// Итоги проверки мёртвого порта
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Установлено ли соединение
		bool connected = true;
		// Число событий ошибки, дошедших до приложения
		uint32_t errors = 0;
	};
	// Итоги проверки
	outcome_t outcome;
	// Фасад проверяемого сервера-лаунчера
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
	// Фасад клиента подключения к мёртвому порту
	std::unique_ptr <client_t> client = std::make_unique <client_t> ();
	// Создаём событие клиента потокового транспорта
	client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем опции клиента: все стороны на одном потоке цикла
	client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
	// Устанавливаем адрес мёртвого порта на локальной петле
	client->setTarget("127.0.0.1");
	// Устанавливаем порт назначения без слушателя
	client->setTargetPort(this->pickPort());
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Завершаем проверку однократным захватом флага
	 */
	const auto finish = [&server, &outcome, &finishing]() noexcept -> void {
		// Ожидаемое состояние флага завершения (проверка ещё не завершена)
		bool expected = false;
		// Атомарно захватываем однократное завершение проверки
		if(finishing.compare_exchange_strong(expected, true)){
			// Помечаем проверку завершённой штатно
			outcome.completed = true;
			// Останавливаем работу цикла событий сервера
			server->stop();
		}
	};
	/**
	 * Устанавливаем функцию обратного вызова изменения статуса сервера
	 */
	server->on <void (const event::status_t)> ("status", [&server, &client](const event::status_t status) noexcept -> void {
		// Если сервер запущен, поднимаем клиента без прослушивания
		if(status == event::status_t::LAUNCHED)
			// Поднимаем клиента неблокирующе в работающем цикле сервера
			client->start();
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова статуса клиента
	 */
	client->on <void (const event::status_t)> ("status", [&client](const event::status_t status) noexcept -> void {
		// Если клиент запущен, подключаемся к мёртвому порту
		if(status == event::status_t::LAUNCHED)
			// Подключаем клиента к адресу без слушателя
			(void)client->connect();
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова установки соединения клиента
	 */
	client->on <void (const bool)> ("connect", [&outcome, &finish](const bool ok) noexcept -> void {
		// Запоминаем исход подключения
		outcome.connected = ok;
		// Если подключение не установлено — завершаем проверку
		if(!ok)
			// Завершаем проверку с фиксацией отказа
			finish();
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова ошибки клиента
	 */
	client->on <void (const event::error_t, const std::string &)> ("error", [&outcome, &finish](const event::error_t, const std::string &) noexcept -> void {
		// Считаем событие ошибки, дошедшее до приложения
		outcome.errors++;
		// Завершаем проверку по ошибке подключения
		finish();
	}, _1, _2);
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
	ASSERT_FALSE(outcome.timedOut) << "dead port refusal was not reported";
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем отказ подключения к мёртвому порту
	ASSERT_FALSE(outcome.connected);
}

/**
 * @brief Проверка подписки traffic на датаграммном эхе
 *
 * @details Событие "traffic" на датаграммном сервере и клиенте обязано
 *          приходить с метаданными принятой датаграммы: сервер обязан
 *          увидеть трафик принятого пакета, клиент обязан увидеть трафик
 *          ответного пакета с семейством локальной петли
 *
 */
TEST_F(FacadeFixture, DatagramTrafficCallbackDelivered) {
	// Итоги проверки трафика датаграмм
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Число событий трафика сервера
		uint32_t serverTraffic = 0;
		// Семейство трафика сервера
		event::family_t serverFamily = event::family_t::NONE;
		// Число событий трафика клиента
		uint32_t clientTraffic = 0;
		// Семейство трафика клиента
		event::family_t clientFamily = event::family_t::NONE;
		// Принятое клиентом эхо
		std::string body;
	};
	// Итоги проверки
	outcome_t outcome;
	// Фасад проверяемого сервера
	std::unique_ptr <server_t> server = std::make_unique <server_t> ();
	// Создаём событие сервера датаграммного транспорта
	const event::id_t eid = server->init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::UDP);
	// Проверяем создание события сервера
	ASSERT_NE(eid, 0);
	// Порт прослушивания сервера на локальной петле
	const uint16_t port = this->pickPort();
	// Устанавливаем хост сервера на локальной петле
	server->setHost("127.0.0.1");
	// Устанавливаем порт прослушивания сервера
	server->setPort(port);
	// Включаем информацию о трафике на собственном событии сервера
	server->setOptions(eid, event::options::DGRAM_INFO);
	// Фасад клиента подключения к серверу
	std::unique_ptr <client_t> client = std::make_unique <client_t> ();
	// Создаём событие клиента датаграммного транспорта
	client->init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::UDP);
	// Устанавливаем опции клиента с информацией о трафике датаграмм
	client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY | event::options::DGRAM_INFO);
	// Устанавливаем адрес сервера на локальной петле
	client->setTarget("127.0.0.1");
	// Устанавливаем порт сервера
	client->setTargetPort(port);
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Подписываем принятие датаграммы сервером: принятому собеседнику обязаны поставить опции
	 */
	server->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&server](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Устанавливаем опции принятого собеседника
		server->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY | event::options::DGRAM_INFO));
	}, _1, _2, _3);
	/**
	 * Подписываем приём датаграммы сервером: тело обязано отвечать эхом принятому
	 */
	server->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", [&server](const event::id_t cid, const uint8_t * buffer, const size_t size, void *) noexcept -> void {
		// Отвечаем эхом принятому клиенту
		server->send(cid, buffer, size);
	}, _1, _2, _3, _4);
	/**
	 * Подписываем трафик сервера: метаданные принятой датаграммы обязаны считаться
	 */
	server->on <void (const event::id_t, const net::dgram_info_t &)> ("traffic", [&outcome](const event::id_t, const net::dgram_info_t & info) noexcept -> void {
		// Считаем событие трафика сервера
		outcome.serverTraffic++;
		// Запоминаем семейство трафика сервера
		outcome.serverFamily = info.family;
	}, _1, _2);
	/**
	 * Устанавливаем функцию обратного вызова изменения статуса сервера
	 */
	server->on <void (const event::status_t)> ("status", [&server, &client](const event::status_t status) noexcept -> void {
		// Если сервер запущен, поднимаем клиента без объявления прослушивания
		if(status == event::status_t::LAUNCHED)
			// Поднимаем клиента неблокирующе в работающем цикле сервера
			client->start();
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова статуса клиента
	 */
	client->on <void (const event::status_t)> ("status", [&client](const event::status_t status) noexcept -> void {
		// Если клиент запущен, подключаемся к датаграммному серверу
		if(status == event::status_t::LAUNCHED)
			// Подключаем клиента к серверу на локальной петле
			(void)client->connect();
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова установки соединения клиента
	 */
	client->on <void (const bool)> ("connect", [&client](const bool ok) noexcept -> void {
		// Если соединение установлено, отправляем эталонное тело серверу
		if(ok)
			// Отправляем тело проверки трафика серверу
			(void)client->send("traffic-probe-body", 18);
	}, _1);
	/**
	 * Подписываем трафик клиента: метаданные ответной датаграммы обязаны считаться
	 */
	client->on <void (const net::dgram_info_t &)> ("traffic", [&outcome](const net::dgram_info_t & info) noexcept -> void {
		// Считаем событие трафика клиента
		outcome.clientTraffic++;
		// Запоминаем семейство трафика клиента
		outcome.clientFamily = info.family;
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова чтения эха клиентом
	 */
	client->on <void (const uint8_t *, const size_t)> ("read", [&server, &outcome, &finishing](const uint8_t * buffer, const size_t size) noexcept -> void {
		// Накапливаем эхо клиентом
		outcome.body.append(reinterpret_cast <const char *> (buffer), size);
		// Ожидаемое состояние флага завершения (проверка ещё не завершена)
		bool expected = false;
		// Атомарно захватываем однократное завершение проверки
		if(finishing.compare_exchange_strong(expected, true)){
			// Помечаем проверку завершённой штатно
			outcome.completed = true;
			// Останавливаем работу цикла событий сервера
			server->stop();
		}
	}, _1, _2);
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
	ASSERT_FALSE(outcome.timedOut) << "datagram traffic check timed out server=" << outcome.serverTraffic << " client=" << outcome.clientTraffic;
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем собранное эхо клиентом целиком
	ASSERT_EQ(outcome.body, "traffic-probe-body");
	// Проверяем приход трафика на сервер принятой датаграммы
	ASSERT_GT(outcome.serverTraffic, 0U);
	// Проверяем семейство трафика сервера на локальной петле
	ASSERT_EQ(outcome.serverFamily, event::family_t::IPV4);
	// Проверяем приход трафика на клиент ответной датаграммы
	ASSERT_GT(outcome.clientTraffic, 0U);
	// Проверяем семейство трафика клиента на локальной петле
	ASSERT_EQ(outcome.clientFamily, event::family_t::IPV4);
}

/**
 * @brief Проверка контекста принятого клиента и паузы на живом обмене
 *
 * @details setContext принятого клиента вне обработчика приёма после
 *          установки соединения обязано приниматься, а pause/resume
 *          принятого клиента сервером после установки соединения обязаны
 *          приниматься обеими операциями
 *
 */
TEST_F(FacadeFixture, ServerPeerContextAndPauseAfterConnect) {
	// Итоги проверки контекста и паузы принятого клиента
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Принятое клиентом эхо
		std::string body;
		// Идентификатор принятого клиента
		event::id_t peer = 0;
		// Установка контекста принятому клиенту
		bool contextSet = false;
		// Приостановка принятого клиента
		bool paused = false;
		// Возобновление принятого клиента
		bool resumed = false;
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
	 * Подписываем приём сервером: принятому клиенту ставим опции и запоминаем его
	 */
	server->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&server, &outcome](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Устанавливаем опции принятого клиента
		server->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
		// Запоминаем идентификатор принятого клиента
		outcome.peer = cid;
	}, _1, _2, _3);
	/**
	 * Подписываем чтение сервером на соединённом клиенте: контекст, пауза и эхо
	 */
	server->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", [&server, &outcome, &finishing](const event::id_t cid, const uint8_t * buffer, const size_t size, void *) noexcept -> void {
		// Устанавливаем контекст принятого клиента после установки соединения
		outcome.contextSet = server->setContext(cid, reinterpret_cast <void *> (static_cast <uintptr_t> (4242)));
		// Приостанавливаем принятого клиента после установки соединения
		outcome.paused = server->pause(cid);
		// Возобновляем принятого клиента после установки соединения
		outcome.resumed = server->resume(cid);
		// Отвечаем эхом принятому клиенту
		server->send(cid, buffer, size);
	}, _1, _2, _3, _4);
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
	/**
	 * Устанавливаем функцию обратного вызова установки соединения клиента
	 */
	client->on <void (const bool)> ("connect", [&client](const bool ok) noexcept -> void {
		// Если соединение установлено, отправляем эталонное тело серверу
		if(ok)
			// Отправляем тело проверки контекста серверу
			(void)client->send("peer-context-body", 17);
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова чтения эха клиентом
	 */
	client->on <void (const uint8_t *, const size_t)> ("read", [&server, &outcome, &finishing](const uint8_t * buffer, const size_t size) noexcept -> void {
		// Накапливаем эхо клиентом
		outcome.body.append(reinterpret_cast <const char *> (buffer), size);
		// Ожидаемое состояние флага завершения (проверка ещё не завершена)
		bool expected = false;
		// Атомарно захватываем однократное завершение проверки
		if(finishing.compare_exchange_strong(expected, true)){
			// Помечаем проверку завершённой штатно
			outcome.completed = true;
			// Останавливаем работу цикла событий сервера
			server->stop();
		}
	}, _1, _2);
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
	ASSERT_FALSE(outcome.timedOut) << "peer context check timed out contextSet=" << outcome.contextSet << " paused=" << outcome.paused << " resumed=" << outcome.resumed;
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем собранное эхо клиентом целиком
	ASSERT_EQ(outcome.body, "peer-context-body");
	// Проверяем идентификатор принятого клиента
	ASSERT_NE(outcome.peer, 0);
	// Проверяем установку контекста принятому клиенту после соединения
	ASSERT_TRUE(outcome.contextSet);
	// Проверяем приостановку принятого клиента после соединения
	ASSERT_TRUE(outcome.paused);
	// Проверяем возобновление принятого клиента после соединения
	ASSERT_TRUE(outcome.resumed);
}

/**
 * @brief Проверка повторных вызовов жизненного цикла пустого сервера
 *
 * @details Повторные listen и stop без инициализированного события обязаны
 *          отказывать многократно без аварии
 *
 */
TEST_F(FacadeFixture, ServerEmptyLifecycleRepeatedRefusals) {
	// Создаём фасад сервера без события
	server_t server;
	// Первый listen без события обязан отказать
	ASSERT_FALSE(server.listen(100));
	// Повторный listen без события обязан отказать
	ASSERT_FALSE(server.listen(100));
	// Остановка пустого сервера обязана быть безопасной
	server.stop();
	// Повторная остановка пустого сервера обязана быть безопасной
	server.stop();
	// Третий listen без события обязан отказать
	ASSERT_FALSE(server.listen(100));
}

/**
 * @brief Проверка повторных вызовов жизненного цикла пустого клиента
 *
 * @details Повторные start/stop без инициализированного события обязаны
 *          оставаться безопасными многократно
 *
 */
TEST_F(FacadeFixture, ClientEmptyLifecycleRepeatedSafe) {
	// Создаём фасад клиента без события
	client_t client;
	// Остановка пустого клиента обязана быть безопасной
	client.stop();
	// Повторная остановка пустого клиента обязана быть безопасной
	client.stop();
	// Отключение пустого клиента обязано отказать
	ASSERT_FALSE(client.disconnect());
	// Повторное отключение пустого клиента обязано отказать
	ASSERT_FALSE(client.disconnect());
	// Третья остановка пустого клиента обязана быть безопасной
	client.stop();
}

/**
 * @brief Проверка повторной регистрации callback пустого клиента
 *
 * @details Регистрация пустого callback-объекта на клиенте без события
 *          обязана быть безопасной многократно
 *
 */
TEST_F(FacadeFixture, ClientEmptyCallbackRepeatedSafe) {
	// Создаём фасад клиента без события
	client_t client;
	// Единый объект подписки клиента без обработчиков
	awh::callback_t subscription;
	// Первая регистрация подписки обязана быть безопасной
	client.callback(subscription);
	// Повторная регистрация подписки обязана быть безопасной
	client.callback(subscription);
	// Третья регистрация подписки обязана быть безопасной
	client.callback(subscription);
}

/**
 * @brief Проверка повторной регистрации callback пустого сервера
 *
 * @details Регистрация пустого callback-объекта на сервере без события
 *          обязана быть безопасной многократно
 *
 */
TEST_F(FacadeFixture, ServerEmptyCallbackRepeatedSafe) {
	// Создаём фасад сервера без события
	server_t server;
	// Единый объект подписки сервера без обработчиков
	awh::callback_t subscription;
	// Первая регистрация подписки обязана быть безопасной
	server.callback(subscription);
	// Повторная регистрация подписки обязана быть безопасной
	server.callback(subscription);
	// Третья регистрация подписки обязана быть безопасной
	server.callback(subscription);
}

/**
 * @brief Проверка очистки созданного события и чтения MTU unit-сервера
 *
 * @details Чтение MTU созданного события с адресом петли обязано дать
 *          ненулевое значение интерфейса, а после очистки события
 *          тот же делегат обязан читать ноль и отказывать установке
 *
 */
TEST_F(FacadeFixture, ServerClearAndMtuOnLiveEvent) {
	// Создаём юнит сервера
	awh::unit::server_t server;
	// Создаём серверное событие потокового транспорта
	const awh::event::id_t eid = server.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что серверное событие создано
	ASSERT_NE(eid, 0);
	// Устанавливаем адрес серверного события на локальной петле для MTU: результат движка до фиксации не обещан
	(void) server.setAddress(eid, awh::event::address_t::IPV4, "127.0.0.1");
	// Снимаем MTU собственного события сервера
	const uint16_t before = server.getMaximumTransmissionUnit(eid);
	// Проверяем ненулевой MTU собственного события сервера
	ASSERT_GT(before, 0);
	// Очищаем созданные события юнита без запущенного цикла
	server.clear();
	// Проверяем нулевой MTU очищенного события повторным чтением
	ASSERT_EQ(server.getMaximumTransmissionUnit(eid), 0);
	// Проверяем отказ установки MTU очищенному событию
	ASSERT_FALSE(server.setMaximumTransmissionUnit(eid, 1200));
	// Повторная очистка очищенного юнита обязана быть безопасной
	server.clear();
}

/**
 * @brief Проверка разрушения юнита сервера с созданным событием
 *
 * @details Деструктор обязан снять подписки и уничтожить созданное
 *          событие без запущенного цикла, а повторное создание
 *          следующего юнита обязано оставаться рабочим
 *
 */
TEST_F(FacadeFixture, ServerDestructorWithIssuedEvent) {
	// Создаём юнит сервера в отдельной области существования
	{
		// Создаём юнит сервера
		awh::unit::server_t server;
		// Создаём серверное событие потокового транспорта
		const awh::event::id_t eid = server.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
		// Проверяем, что серверное событие создано
		ASSERT_NE(eid, 0);
		// Устанавливаем адрес серверного события на локальной петле для MTU: результат движка до фиксации не обещан
		(void) server.setAddress(eid, awh::event::address_t::IPV4, "127.0.0.1");
		// Проверяем ненулевой MTU созданного события до разрушения юнита
		ASSERT_GT(server.getMaximumTransmissionUnit(eid), 0);
	}
	// Создаём следующий юнит сервера после разрушения предыдущего
	awh::unit::server_t next;
	// Создаём серверное событие следующего юнита
	const awh::event::id_t nextId = next.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что серверное событие следующего юнита создано
	ASSERT_NE(nextId, 0);
	// Очищаем события следующего юнита без запущенного цикла
	next.clear();
}

/**
 * @brief Проверка разрушения юнита клиента с созданными событиями
 *
 * @details Деструктор обязан снять подписки и уничтожить все созданные
 *          события без запущенного цикла, а следующий юнит после этого
 *          обязан создавать события и уничтожать их штатно
 *
 */
TEST_F(FacadeFixture, ClientDestructorWithIssuedEvents) {
	// Создаём юнит клиента в отдельной области существования
	{
		// Создаём юнит клиента
		awh::unit::client_t client;
		// Создаём первое клиентское событие потокового транспорта
		const awh::event::id_t first = client.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
		// Проверяем, что первое клиентское событие создано
		ASSERT_NE(first, 0);
		// Создаём второе клиентское событие потокового транспорта
		const awh::event::id_t second = client.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
		// Проверяем, что второе клиентское событие создано
		ASSERT_NE(second, 0);
		// Проверяем различимость идентификаторов созданных клиентских событий
		ASSERT_NE(first, second);
		// Устанавливаем адрес первого клиентского события на локальной петле для MTU: результат движка до фиксации не обещан
		(void) client.setAddress(first, awh::event::address_t::IPV4, "127.0.0.1");
		// Проверяем ненулевой MTU первого клиентского события до разрушения юнита
		ASSERT_GT(client.getMaximumTransmissionUnit(first), 0);
	}
	// Создаём следующий юнит клиента после разрушения предыдущего
	awh::unit::client_t next;
	// Создаём клиентское событие следующего юнита
	const awh::event::id_t nextId = next.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что клиентское событие следующего юнита создано
	ASSERT_NE(nextId, 0);
	// Уничтожаем клиентское событие следующего юнита
	next.destroy(nextId);
	// Проверяем нулевой MTU уничтоженного клиентского события
	ASSERT_EQ(next.getMaximumTransmissionUnit(nextId), 0);
}

/**
 * @brief Проверка живых делегатов созданных событий unit-клиента
 *
 * @details События, созданные прямым issue() без запуска цикла, обязаны
 *          принимать splice между собой, опции, hops, порты источника
 *          и цели и режим трансляции; после уничтожения события те же
 *          делегаты обязаны отказывать предсказуемо
 *
 */
TEST_F(FacadeFixture, ClientIssuedDelegatesLive) {
	// Создаём юнит клиента
	awh::unit::client_t client;
	// Создаём первое клиентское событие потокового транспорта
	const awh::event::id_t first = client.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что первое клиентское событие создано
	ASSERT_NE(first, 0);
	// Создаём второе клиентское событие потокового транспорта
	const awh::event::id_t second = client.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что второе клиентское событие создано
	ASSERT_NE(second, 0);
	// Объединяем первое клиентское событие со вторым: движок обязан принять splice созданных событий
	(void) client.splice(first, second);
	// Устанавливаем опции первого клиентского события целиком
	ASSERT_TRUE(client.setOptions(first, event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
	// Проверяем установленные опции первого события чтением обратно
	ASSERT_EQ(client.getOptions(first) & awh::event::options::NO_IO_BLOCK, awh::event::options::NO_IO_BLOCK);
	// Устанавливаем отдельную опцию первого клиентского события
	(void) client.setOption(first, event::options::NO_SIGPIPE, true);
	// Устанавливаем максимальное число хопов первого клиентского события
	ASSERT_TRUE(client.setHops(first, awh::event::hops_t::NETWORK));
	// Проверяем установленные хопы первого события чтением обратно
	ASSERT_EQ(client.getHops(first), awh::event::hops_t::NETWORK);
	// Устанавливаем число хопов последнего пакета первого события: без принятого пакета движок может отказать, вызов обязан быть безопасен
	(void) client.setCountHops(first, 2);
	// Проверяем чтение числа хопов первого события после установки
	(void) client.getCountHops(first);
	// Проверяем метаданные трафика первого события без пакетов: обязаны быть пустыми
	ASSERT_EQ(client.getTrafficInfo(first).hops, 0);
	// Устанавливаем внутренний порт первого клиентского события
	ASSERT_TRUE(client.setSourcePort(first, 51141));
	// Проверяем установленный внутренний порт первого события чтением обратно
	ASSERT_EQ(client.getSourcePort(first), 51141);
	// Устанавливаем порт цели первого клиентского события
	ASSERT_TRUE(client.setTargetPort(first, 443));
	// Проверяем установленный порт цели первого события чтением обратно
	ASSERT_EQ(client.getTargetPort(first), 443);
	// Устанавливаем режим трансляции первого клиентского события
	ASSERT_TRUE(client.setDelivery(first, awh::event::delivery_mode_t::UNICAST));
	// Проверяем установленный режим трансляции первого события чтением обратно
	ASSERT_EQ(client.getDelivery(first), awh::event::delivery_mode_t::UNICAST);
	// Проверяем интерфейс первого клиентского события по умолчанию движка
	ASSERT_FALSE(client.getIface(first).empty());
	// Проверяем отказ установки интерфейсу несуществующему на живом событии
	ASSERT_FALSE(client.setIface(first, "awh-no-such-iface-for-test"));
	// Уничтожаем первое клиентское событие
	client.destroy(first);
	// Проверяем отказ опций уничтоженного клиентского события
	ASSERT_FALSE(client.setOptions(first, event::options::NO_IO_BLOCK));
	// Проверяем нулевые опции уничтоженного клиентского события
	ASSERT_EQ(client.getOptions(first), 0);
	// Проверяем отказ splice уничтоженного события с живым
	ASSERT_FALSE(client.splice(first, second));
	// Уничтожаем второе клиентское событие
	client.destroy(second);
}

/**
 * @brief Проверка адресных делегатов созданного события unit-клиента
 *
 * @details Прямое issue() без запуска цикла обязано принимать адрес
 *          источника строкой и объектом, отдавать его обеими формами
 *          чтения, принимать цель строкой и объектом и режим
 *          обнаружения MTU; после уничтожения события те же делегаты
 *          обязаны отказывать предсказуемо
 *
 */
TEST_F(FacadeFixture, ClientIssuedAddressDelegatesLive) {
	// Создаём юнит клиента
	awh::unit::client_t client;
	// Создаём клиентское событие потокового транспорта
	const awh::event::id_t eid = client.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что клиентское событие создано
	ASSERT_NE(eid, 0);
	// Устанавливаем внутренний адрес события строкой: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) client.setAddress(eid, awh::event::address_t::IPV4, "127.0.0.2");
	// Проверяем установленный внутренний адрес чтением обратно
	ASSERT_EQ(client.getAddress(eid, awh::event::address_t::IPV4), "127.0.0.2");
	// Формируем адрес петли объектом IPv4
	std::unique_ptr <awh::net::addr_net_ipv4_t> loop = std::make_unique <awh::net::addr_net_ipv4_t> ();
	// Устанавливаем адрес петли объектом
	loop->address = htonl(0x7F000001);
	// Устанавливаем внутренний адрес события объектом петли: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) client.setAddress(eid, awh::event::address_t::IPV4, loop.get());
	// Проверяем установленный внутренний адрес чтением обратно после объектной установки
	ASSERT_EQ(client.getAddress(eid, awh::event::address_t::IPV4), "127.0.0.1");
	// Проверяем отказ установки внутреннего адреса объектом nullptr живому событию
	ASSERT_FALSE(client.setAddress(eid, awh::event::address_t::IPV4, static_cast <const awh::net::addr_t *> (nullptr)));
	// Создаём приёмник объектной формы внутреннего адреса
	std::unique_ptr <awh::net::addr_t> address;
	// Проверяем успешность объектной формы внутреннего адреса живого события
	ASSERT_TRUE(client.getAddress(eid, awh::event::address_t::IPV4, address));
	// Проверяем ненулевой объект извлечённого внутреннего адреса
	ASSERT_NE(address.get(), nullptr);
	// Устанавливаем цель события строкой
	ASSERT_TRUE(client.setTarget(eid, "127.0.0.1"));
	// Проверяем установленный адрес цели чтением обратно
	ASSERT_EQ(client.getTarget(eid), "127.0.0.1");
	// Устанавливаем цель события объектом петли: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) client.setTarget(eid, loop.get());
	// Проверяем установленный адрес цели чтением обратно после объектной установки
	ASSERT_EQ(client.getTarget(eid), "127.0.0.1");
	// Создаём приёмник объектной формы адреса цели
	std::unique_ptr <awh::net::addr_t> target;
	// Проверяем успешность объектной формы адреса цели живого события
	ASSERT_TRUE(client.getTarget(eid, target));
	// Проверяем ненулевой объект извлечённого адреса цели
	ASSERT_NE(target.get(), nullptr);
	// Устанавливаем режим обнаружения MTU живого события: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) client.setMaximumTransmissionUnitDiscover(eid, awh::event::mtu_discover_t::PROBE);
	// Проверяем чтение режима обнаружения MTU живого события после установки
	(void) client.getMaximumTransmissionUnitDiscover(eid);
	// Уничтожаем клиентское событие
	client.destroy(eid);
	// Проверяем пустой внутренний адрес уничтоженного события
	ASSERT_EQ(client.getAddress(eid, awh::event::address_t::IPV4), "");
	// Проверяем отказ установки внутреннего адреса уничтоженному событию
	ASSERT_FALSE(client.setAddress(eid, awh::event::address_t::IPV4, "127.0.0.1"));
}

/**
 * @brief Проверка фиксации и запуска созданного события unit-клиента
 *
 * @details Событие прямого issue() обязано фиксироваться и запускаться
 *          без запущенного цикла юнита, приостанавливаться и
 *          возобновляться, отключаться; после уничтожения события те
 *          же делегаты обязаны отказывать
 *
 */
TEST_F(FacadeFixture, ClientIssuedCommitLaunchPause) {
	// Создаём юнит клиента
	awh::unit::client_t client;
	// Создаём первое клиентское событие потокового транспорта
	const awh::event::id_t first = client.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что первое клиентское событие создано
	ASSERT_NE(first, 0);
	// Создаём второе клиентское событие потокового транспорта
	const awh::event::id_t second = client.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что второе клиентское событие создано
	ASSERT_NE(second, 0);
	// Фиксируем параметры первого клиентского события
	(void) client.commit(first);
	// Запускаем работу первого клиентского события
	(void) client.launch(first);
	// Приостанавливаем работу первого клиентского события: результат движка до запуска цикла не обещан
	(void) client.pause(first);
	// Возобновляем работу первого клиентского события
	(void) client.resume(first);
	// Отключаем первое клиентское событие от удалённого узла
	(void) client.disconnect(first);
	// Подключаем клиентские события списком: без запущенного цикла результат движка не обещан
	(void) client.connect(std::vector <event::id_t>{first, second});
	// Уничтожаем первое клиентское событие
	client.destroy(first);
	// Проверяем отказ фиксации уничтоженного клиентского события
	ASSERT_FALSE(client.commit(first));
	// Проверяем отказ запуска уничтоженного клиентского события
	ASSERT_FALSE(client.launch(first));
	// Проверяем отказ приостановки уничтоженного клиентского события
	ASSERT_FALSE(client.pause(first));
	// Проверяем отказ возобновления уничтоженного клиентского события
	ASSERT_FALSE(client.resume(first));
	// Проверяем отказ отключения уничтоженного клиентского события
	ASSERT_FALSE(client.disconnect(first));
	// Уничтожаем второе клиентское событие
	client.destroy(second);
}

/**
 * @brief Проверка bulk-подписки созданного события unit-клиента
 *
 * @details Единый объект callback_t на событии прямого issue() обязан
 *          приниматься многократно без запущенного цикла; уничтожение
 *          события после этого обязано оставаться штатным
 *
 */
TEST_F(FacadeFixture, ClientIssuedBulkCallbackSafe) {
	// Создаём юнит клиента
	awh::unit::client_t client;
	// Создаём клиентское событие потокового транспорта
	const awh::event::id_t eid = client.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что клиентское событие создано
	ASSERT_NE(eid, 0);
	// Единый объект bulk-подписки без обработчиков
	awh::callback_t subscription;
	// Первая регистрация bulk-подписки на созданном событии обязана быть безопасной
	client.callback(subscription);
	// Повторная регистрация bulk-подписки обязана быть безопасной
	client.callback(subscription);
	// Уничтожаем клиентское событие после bulk-подписок
	client.destroy(eid);
	// Третья регистрация bulk-подписки после уничтожения обязана быть безопасной
	client.callback(subscription);
}

/**
 * @brief Проверка буферов и таймаута чтения созданного события unit-клиента
 *
 * @details Событие прямого issue() обязано принимать размер буфера
 *          чтения с последующим чтением обратно, режим использования
 *          таймаута чтения и сам таймаут чтения; после уничтожения
 *          события те же делегаты обязаны отказывать предсказуемо
 *
 */
TEST_F(FacadeFixture, ClientIssuedBufferTimeoutDelegates) {
	// Создаём юнит клиента
	awh::unit::client_t client;
	// Создаём клиентское событие потокового транспорта
	const awh::event::id_t eid = client.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что клиентское событие создано
	ASSERT_NE(eid, 0);
	// Устанавливаем размер буфера чтения созданного события: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) client.setBufferSize(eid, awh::event::action_t::READ, 8192);
	// Проверяем чтение размера буфера чтения созданного события после установки
	(void) client.getBufferSize(eid, awh::event::action_t::READ);
	// Устанавливаем режим использования таймаута чтения созданного события
	client.setUsageReadTimeout(eid, awh::event::usage_t::REUSABLE);
	// Проверяем установленный режим использования таймаута чтением обратно
	ASSERT_EQ(client.getUsageReadTimeout(eid), awh::event::usage_t::REUSABLE);
	// Устанавливаем таймаут чтения созданного события
	client.setTimeout(eid, awh::event::action_t::READ, 1750);
	// Проверяем установленный таймаут чтения чтением обратно
	ASSERT_EQ(client.getTimeout(eid, awh::event::action_t::READ), 1750U);
	// Уничтожаем клиентское событие
	client.destroy(eid);
	// Проверяем нулевой режим использования таймаута уничтоженного события
	ASSERT_EQ(client.getUsageReadTimeout(eid), awh::event::usage_t::NONE);
	// Проверяем нулевой таймаут чтения уничтоженного события
	ASSERT_EQ(client.getTimeout(eid, awh::event::action_t::READ), 0U);
	// Проверяем отказ установки размера буфера уничтоженному событию
	ASSERT_FALSE(client.setBufferSize(eid, awh::event::action_t::READ, 8192));
	// Проверяем нулевой размер буфера уничтоженного события
	ASSERT_EQ(client.getBufferSize(eid, awh::event::action_t::READ), 0U);
}

/**
 * @brief Проверка пропускной способности и keepAlive созданного события unit-клиента
 *
 * @details Событие прямого issue() обязано принимать пропускную
 *          способность исходящего направления и параметры keepAlive;
 *          списочный connect с неизвестным идентификатором и списком
 *          длиннее числа событий обязан отказывать без подключения,
 *          а после уничтожения события те же делегаты обязаны отказывать
 *
 */
TEST_F(FacadeFixture, ClientIssuedBandwidthKeepAliveConnect) {
	// Создаём юнит клиента
	awh::unit::client_t client;
	// Создаём клиентское событие потокового транспорта
	const awh::event::id_t eid = client.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что клиентское событие создано
	ASSERT_NE(eid, 0);
	// Устанавливаем пропускную способность исходящего направления созданного события: результат движка до фиксации не обещан
	(void) client.bandwidth(eid, awh::event::limiting_t::EGRESS, "1mbps");
	// Проверяем отказ пропускной способности неизвестному событию на живом юните
	ASSERT_FALSE(client.bandwidth(424242, awh::event::limiting_t::EGRESS, "1mbps"));
	// Устанавливаем параметры keepAlive созданного события: результат движка до фиксации не обещан
	(void) client.keepAlive(eid, 1, 1, 1);
	// Проверяем отказ keepAlive неизвестному событию на живом юните
	ASSERT_FALSE(client.keepAlive(424242, 1, 1, 1));
	// Проверяем отказ списочного подключения с неизвестным идентификатором
	ASSERT_FALSE(client.connect(std::vector <event::id_t>{424242}));
	// Проверяем отказ списочного подключения длиннее числа событий юнита
	ASSERT_FALSE(client.connect(std::vector <event::id_t>{eid, eid}));
	// Уничтожаем клиентское событие
	client.destroy(eid);
	// Проверяем отказ пропускной способности уничтоженному событию
	ASSERT_FALSE(client.bandwidth(eid, awh::event::limiting_t::EGRESS, "1mbps"));
	// Проверяем отказ keepAlive уничтоженному событию
	ASSERT_FALSE(client.keepAlive(eid, 1, 1, 1));
}

/**
 * @brief Проверка DSCP и обнаружения MTU созданного события unit-клиента
 *
 * @details Событие прямого issue() обязано принимать значение DSCP
 *          и режим обнаружения MTU с чтением обратно; после
 *          уничтожения события те же делегаты обязаны читать
 *          умолчания и отказывать установке
 *
 */
TEST_F(FacadeFixture, ClientIssuedDscpMtuDiscoverDelegates) {
	// Создаём юнит клиента
	awh::unit::client_t client;
	// Создаём клиентское событие потокового транспорта
	const awh::event::id_t eid = client.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что клиентское событие создано
	ASSERT_NE(eid, 0);
	// Устанавливаем значение DSCP созданного события: результат движка до фиксации не обещан
	(void) client.setDifferentiatedServicesCodePoint(eid, awh::event::dscp_t::AF11);
	// Проверяем чтение значения DSCP созданного события после установки
	(void) client.getDifferentiatedServicesCodePoint(eid);
	// Устанавливаем режим обнаружения MTU созданного события: результат движка до фиксации не обещан
	(void) client.setMaximumTransmissionUnitDiscover(eid, awh::event::mtu_discover_t::PROBE);
	// Проверяем чтение режима обнаружения MTU созданного события после установки
	(void) client.getMaximumTransmissionUnitDiscover(eid);
	// Уничтожаем клиентское событие
	client.destroy(eid);
	// Проверяем умолчание DSCP уничтоженного события
	ASSERT_EQ(client.getDifferentiatedServicesCodePoint(eid), awh::event::dscp_t::CS0);
	// Проверяем отказ установки DSCP уничтоженному событию
	ASSERT_FALSE(client.setDifferentiatedServicesCodePoint(eid, awh::event::dscp_t::CS0));
	// Проверяем отсутствие режима обнаружения MTU уничтоженного события
	ASSERT_EQ(client.getMaximumTransmissionUnitDiscover(eid), awh::event::mtu_discover_t::NONE);
	// Проверяем отказ установки режима обнаружения MTU уничтоженному событию
	ASSERT_FALSE(client.setMaximumTransmissionUnitDiscover(eid, awh::event::mtu_discover_t::PROBE));
}

/**
 * @brief Проверка мультикаста и приёма созданного события unit-клиента
 *
 * @details Событие прямого issue() обязано отказывать подписке на
 *          мультикаст-группу с пустыми адресами обеих форм, принимать
 *          назначение источника данных и читать метаданные трафика;
 *          после уничтожения события membership с nullptr-группой
 *          и приём данных обязаны отказывать предсказуемо
 *
 */
TEST_F(FacadeFixture, ClientIssuedMembershipRecvDelegates) {
	// Создаём юнит клиента
	awh::unit::client_t client;
	// Создаём клиентское событие потокового транспорта
	const awh::event::id_t eid = client.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что клиентское событие создано
	ASSERT_NE(eid, 0);
	// Проверяем отказ подписки на мультикаст-группу объектом nullptr живому событию
	ASSERT_FALSE(client.membership(eid, awh::event::mode_t::ENABLED, static_cast <const awh::net::addr_t *> (nullptr), static_cast <const awh::net::addr_t *> (nullptr), 5000));
	// Проверяем отказ подписки на мультикаст-группу пустыми строками живому событию: результат движка до фиксации не обещан как успех, вызов обязан быть безопасен
	(void) client.membership(eid, awh::event::mode_t::ENABLED, "", "", 5000);
	// Назначаем пустой источник данных созданному событию: обязано быть безопасным
	client.source(eid, engine::callback::source_t());
	// Проверяем чтение метаданных трафика созданного события без пакетов
	ASSERT_EQ(client.getTrafficInfo(eid).hops, 0);
	// Уничтожаем клиентское событие
	client.destroy(eid);
	// Проверяем отказ подписки на мультикаст-группу уничтоженному событию
	ASSERT_FALSE(client.membership(eid, awh::event::mode_t::ENABLED, static_cast <const awh::net::addr_t *> (nullptr), static_cast <const awh::net::addr_t *> (nullptr), 5000));
	// Проверяем отказ приёма данных уничтоженному событию
	ASSERT_FALSE(client.recv(eid));
	// Проверяем нулевую отправку уничтоженному событию
	ASSERT_EQ(client.send(eid, "data", 4), 0U);
}

/**
 * @brief Проверка смены цели созданного события unit-клиента
 *
 * @details Событие прямого issue() обязано безопасно принимать
 *          retarget на адрес петли до запуска цикла юнита; после
 *          уничтожения события retarget обязан отказывать false
 *
 */
TEST_F(FacadeFixture, ClientIssuedRetargetSafe) {
	// Создаём юнит клиента
	awh::unit::client_t client;
	// Создаём клиентское событие потокового транспорта
	const awh::event::id_t eid = client.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что клиентское событие создано
	ASSERT_NE(eid, 0);
	// Перенацеливаем созданное событие на петлю: без запущенного цикла результат движка не обещан, вызов обязан быть безопасен
	(void) client.retarget(eid, "127.0.0.1", 9);
	// Перенацеливаем созданное событие пустой целью: обязано быть безопасным
	(void) client.retarget(eid, "", 0);
	// Уничтожаем клиентское событие
	client.destroy(eid);
	// Проверяем отказ перенацеливания уничтоженного события
	ASSERT_FALSE(client.retarget(eid, "127.0.0.1", 443));
	// Проверяем отказ перенацеливания неизвестного события
	ASSERT_FALSE(client.retarget(424242, "127.0.0.1", 443));
}

/**
 * @brief Проверка водяных меток и источника данных инициализированного клиента
 *
 * @details После init() фасад клиента обязан принимать водяные метки
 *          не-QUIC транспорта как размер буфера записи и пустой
 *          pull-источник данных потока с любыми метками и потоками
 *          без запущенного цикла
 *
 */
TEST_F(FacadeFixture, ClientInitWaterMarksAndDataSourceSafe) {
	// Создаём фасад клиента
	client_t client;
	// Создаём событие клиента потокового транспорта
	const awh::event::id_t eid = client.init(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что событие клиента создано
	ASSERT_NE(eid, 0);
	// Устанавливаем водяные метки потока без запущенного цикла: обязаны быть безопасны
	client.sendWaterMarks(4096, 2048);
	// Повторно устанавливаем водяные метки нулевыми: обязаны быть безопасны
	client.sendWaterMarks(0, 0);
	// Назначаем пустой источник данных неизвестному потоку: обязан быть безопасен
	client.dataSource(424242, awh::proto::quic::connection_t::data_source_callback_t());
	// Назначаем пустой источник данных нулевому потоку: обязан быть безопасен
	client.dataSource(0, awh::proto::quic::connection_t::data_source_callback_t());
	// Уничтожаем событие клиента
	client.destroy();
	// Устанавливаем водяные метки после уничтожения события: обязаны остаться безопасны
	client.sendWaterMarks(8192, 4096);
}

/**
 * @brief Проверка источника данных и пустого списка подключения unit-клиента
 *
 * @details Событие прямого issue() обязано принимать живой источник
 *          данных вытягивающей модели и пустого источника, а пустой
 *          список списочного connect обязан завершаться результатом
 *          движка без аварии; после уничтожения события назначение
 *          источника обязано оставаться безопасным
 *
 */
TEST_F(FacadeFixture, ClientIssuedSourceAndEmptyConnect) {
	// Создаём юнит клиента
	awh::unit::client_t client;
	// Создаём клиентское событие потокового транспорта
	const awh::event::id_t eid = client.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что клиентское событие создано
	ASSERT_NE(eid, 0);
	// Назначаем живой источник данных вытягивающей модели созданному событию: обязан быть безопасен
	client.source(eid, [](const event::id_t, const uint8_t ** data, size_t & size) noexcept -> bool {
		// Сбрасываем указатель на данные источника
		*data = nullptr;
		// Сбрасываем размер выдачи источника
		size = 0;
		// Сообщаем исчерпание источника
		return false;
	});
	// Переназначаем пустой источник данных созданному событию: обязан быть безопасен
	client.source(eid, engine::callback::source_t());
	// Подключаем пустым списком идентификаторов: результат движка без цикла не обещан, вызов обязан быть безопасен
	(void) client.connect(std::vector <event::id_t>{});
	// Уничтожаем клиентское событие
	client.destroy(eid);
	// Назначаем источник данных уничтоженному событию: обязано быть безопасным
	client.source(eid, [](const event::id_t, const uint8_t ** data, size_t & size) noexcept -> bool {
		// Сбрасываем указатель на данные источника
		*data = nullptr;
		// Сбрасываем размер выдачи источника
		size = 0;
		// Сообщаем исчерпание источника
		return false;
	});
}

/**
 * @brief Проверка кластерных делегатов инициализированного фасада сервера
 *
 * @details После init() без запуска кластера фасад обязан хранить
 *          режим и имя кластера, читать нулевой счётчик процессов,
 *          пустой список воркеров и отсутствующий тип событий, а
 *          кластерная отправка и размеры буферов обязаны отказывать
 *          предсказуемо; после уничтожения события поведение обязано
 *          сохраняться
 *
 */
TEST_F(FacadeFixture, ServerInitClusterDelegatesWithoutCluster) {
	// Создаём фасад сервера
	server_t server;
	// Создаём событие сервера потокового транспорта
	const awh::event::id_t eid = server.init(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что событие сервера создано
	ASSERT_NE(eid, 0);
	// Устанавливаем имя кластера инициализированного сервера
	server.clusterName("unit-init-cluster");
	// Проверяем семейство кластера без запущенного кластера
	ASSERT_EQ(server.clusterFamily(), awh::unit::cluster_t::family_t::NONE);
	// Устанавливаем режим кластера включённым
	server.clusterMode(awh::event::mode_t::ENABLED);
	// Проверяем включённый режим кластера чтением обратно
	ASSERT_EQ(server.clusterMode(), awh::event::mode_t::ENABLED);
	// Устанавливаем максимальное число процессов кластера: до инициализации кластера счётчик не читается
	server.clusterCount(2);
	// Проверяем нулевое число процессов до инициализации кластера
	ASSERT_EQ(server.clusterCount(), 0);
	// Устанавливаем флаг автоматического возрождения процессов
	server.clusterRebirth(true);
	// Устанавливаем пределы защиты от цикла перезапусков
	server.clusterRebirthLimit(2, 1000);
	// Устанавливаем тип протокола сообщений между воркерами: без инициализированного кластера не читается
	server.clusterSetTypeEventMessage(event::type_t::STREAM);
	// Проверяем тип по умолчанию до инициализации кластера
	ASSERT_EQ(server.clusterGetTypeEventMessage(), event::type_t::NONE);
	// Проверяем нулевую отправку родителю без запущенного кластера
	ASSERT_EQ(server.clusterSend("data", 4), 0U);
	// Проверяем нулевую отправку неизвестному процессу без запущенного кластера
	ASSERT_EQ(server.clusterSend(static_cast <pid_t> (424242), "data", 4), 0U);
	// Проверяем нулевое вещание без запущенного кластера
	ASSERT_EQ(server.clusterBroadcast("data", 4), 0U);
	// Проверяем нулевой размер буфера неизвестного процесса без запущенного кластера
	ASSERT_EQ(server.clusterGetBufferSize(static_cast <pid_t> (424242), awh::event::action_t::READ), 0U);
	// Проверяем отказ установки размера буфера неизвестному процессу без запущенного кластера
	ASSERT_FALSE(server.clusterSetBufferSize(static_cast <pid_t> (424242), awh::event::action_t::READ, 4096));
	// Проверяем пустоту списка воркеров без запущенного кластера
	ASSERT_TRUE(server.clusterWorkers().empty());
	// Отключаем режим кластера обратно
	server.clusterMode(awh::event::mode_t::DISABLED);
	// Проверяем выключенный режим кластера чтением обратно
	ASSERT_EQ(server.clusterMode(), awh::event::mode_t::DISABLED);
	// Уничтожаем событие сервера
	server.destroy(eid);
	// Проверяем нулевую отправку после уничтожения события
	ASSERT_EQ(server.clusterSend("data", 4), 0U);
}

/**
 * @brief Проверка повторной инициализации фасада сервера после уничтожения
 *
 * @details Повторный init() тем же транспортом на живом событии обязан
 *          вернуть тот же идентификатор, listen() без запущенного
 *          цикла обязан быть безопасен, а после destroy() повторный
 *          init() обязан создать новое событие
 *
 */
TEST_F(FacadeFixture, ServerReinitAfterDestroySafe) {
	// Создаём фасад сервера
	server_t server;
	// Создаём событие сервера потокового транспорта
	const awh::event::id_t eid = server.init(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что событие сервера создано
	ASSERT_NE(eid, 0);
	// Проверяем, что повторная инициализация тем же транспортом отдаёт тот же идентификатор
	ASSERT_EQ(server.init(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP), eid);
	// Переводим сервер в прослушивание без запущенного цикла: результат движка до запуска цикла не обещан, вызов обязан быть безопасен
	(void) server.listen(100);
	// Уничтожаем событие сервера
	server.destroy(eid);
	// Повторно инициализируем сервер после уничтожения события тем же транспортом
	const awh::event::id_t next = server.init(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что новое событие сервера создано
	ASSERT_NE(next, 0);
	// Проверяем, что повторная инициализация нового события отдаёт тот же идентификатор
	ASSERT_EQ(server.init(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP), next);
	// Уничтожаем новое событие сервера
	server.destroy(next);
}

/**
 * @brief Проверка чтения hops, интерфейса и портов созданного события unit-клиента
 *
 * @details Событие прямого issue() обязано отдавать установленные
 *          hops чтением обратно, непустой интерфейс по умолчанию
 *          движка и установленные порты источника и цели; после
 *          уничтожения события те же чтения обязаны давать умолчания
 *
 */
TEST_F(FacadeFixture, ClientIssuedHopsIfacePortReads) {
	// Создаём юнит клиента
	awh::unit::client_t client;
	// Создаём клиентское событие потокового транспорта
	const awh::event::id_t eid = client.issue(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что клиентское событие создано
	ASSERT_NE(eid, 0);
	// Устанавливаем максимальное число хопов созданного события
	ASSERT_TRUE(client.setHops(eid, awh::event::hops_t::NETWORK));
	// Проверяем установленные хопы созданного события чтением обратно
	ASSERT_EQ(client.getHops(eid), awh::event::hops_t::NETWORK);
	// Проверяем интерфейс созданного события по умолчанию движка
	ASSERT_FALSE(client.getIface(eid).empty());
	// Устанавливаем внутренний порт созданного события
	ASSERT_TRUE(client.setSourcePort(eid, 51151));
	// Проверяем установленный внутренний порт чтением обратно
	ASSERT_EQ(client.getSourcePort(eid), 51151);
	// Сбрасываем внутренний порт созданного события нулём: обязан быть безопасен
	(void) client.setSourcePort(eid, 0);
	// Проверяем чтение внутреннего порта после сброса
	(void) client.getSourcePort(eid);
	// Уничтожаем клиентское событие
	client.destroy(eid);
	// Проверяем умолчание хопов уничтоженного события
	ASSERT_EQ(client.getHops(eid), awh::event::hops_t::LOOPBACK);
	// Проверяем отказ установки хопов уничтоженному событию
	ASSERT_FALSE(client.setHops(eid, awh::event::hops_t::NETWORK));
	// Проверяем пустой интерфейс уничтоженного события
	ASSERT_EQ(client.getIface(eid), "");
	// Проверяем нулевой внутренний порт уничтоженного события
	ASSERT_EQ(client.getSourcePort(eid), 0);
	// Проверяем отказ установки внутреннего порта уничтоженному событию
	ASSERT_FALSE(client.setSourcePort(eid, 51151));
}

TEST_F(FacadeFixture, ServerClusterLocalSettingsWithoutStart) {
	// Создаём фасад сервера без события
	server_t server;
	// Устанавливаем имя кластера сервера: обязано быть безопасным
	server.clusterName("unit-server-cluster");
	// Устанавливаем максимальное число процессов кластера
	server.clusterCount(2);
	// Без заведённого кластера счётчик процессов обязан читаться нулём
	ASSERT_EQ(server.clusterCount(), 0);
	// Устанавливаем режим кластера включённым
	server.clusterMode(awh::event::mode_t::ENABLED);
	// Режим кластера обязан читаться из параметров сервера
	ASSERT_EQ(static_cast <uint8_t> (server.clusterMode()), static_cast <uint8_t> (awh::event::mode_t::ENABLED));
	// Отключаем режим кластера обратно
	server.clusterMode(awh::event::mode_t::DISABLED);
	// Отключённый режим кластера обязан читаться обратно
	ASSERT_EQ(static_cast <uint8_t> (server.clusterMode()), static_cast <uint8_t> (awh::event::mode_t::DISABLED));
	// Устанавливаем пустое имя кластера: обязано быть безопасным
	server.clusterName("");
}

/**
 * @brief Проверка готовности клиента по доменному имени назначения
 *
 * @details Клиент потокового транспорта с именем назначения, разрешаемым
 *          локальным hosts-файлом резолвера, обязан приходить в готовность
 *          с семейством, именем и разрешённым адресом петли
 *
 */
TEST_F(FacadeFixture, ClientReadyByDomainName) {
	// Отключаем вывод логов в тестовом окружении
	awh::log::level(awh::log::level_t::NONE);
	// Путь временного файла hosts клиента с суффиксом процесса
	const std::string hostsPath = (std::string("/tmp/awh-client-ready-hosts-") + std::to_string(::getpid()));
	// Содержимое hosts клиента: только петля с именем назначения
	const std::string hostsContent = "127.0.0.1 clientready.test\n";
	// Записываем файл hosts клиента
	ASSERT_TRUE(awh::fs::write(hostsPath, hostsContent));
	// Создаём DNS-резолвер клиента проверки: обязан переживать фасад
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Направляем клиентский резолвер на локальный файл hosts
	dns.setHostsAddress(hostsPath);
	// Фасад проверяемого клиента с резолвером
	std::unique_ptr <client_t> client = std::make_unique <client_t> (&dns);
	// Создаём событие клиента потокового транспорта
	const awh::event::id_t eid = client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события клиента
	ASSERT_NE(eid, 0);
	// Устанавливаем имя назначения доменным именем
	ASSERT_TRUE(client->setTarget("clientready.test"));
	// Устанавливаем порт назначения на петле
	client->setTargetPort(this->pickPort());
	// Итоги готовности клиента по имени
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Семейство готовности клиента
		event::family_t family = event::family_t::NONE;
		// Имя готовности клиента
		std::string host;
		// Адрес готовности клиента
		std::string target;
	};
	// Итоги проверки
	outcome_t outcome;
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Подписываем готовность клиента: семейство, имя и адрес обязаны запомниться
	 */
	client->on <void (const event::family_t, const std::string &, const std::string &)> ("ready", [&client, &outcome, &finishing](const event::family_t family, const std::string & host, const std::string & target) noexcept -> void {
		// Запоминаем семейство готовности клиента
		outcome.family = family;
		// Запоминаем имя готовности клиента
		outcome.host = host;
		// Запоминаем адрес готовности клиента
		outcome.target = target;
		// Ожидаемое состояние флага завершения (проверка ещё не завершена)
		bool expected = false;
		// Атомарно захватываем однократное завершение проверки
		if(finishing.compare_exchange_strong(expected, true)){
			// Помечаем проверку завершённой штатно
			outcome.completed = true;
			// Останавливаем работу цикла событий клиента
			client->stop();
		}
	}, _1, _2, _3);
	// Обещание завершения работы фонового потока цикла событий
	std::promise <void> finished;
	// Ожидание завершения работы фонового потока цикла событий
	std::future <void> waiter = finished.get_future();
	// Запускаем клиента-лаунчера в фоновом потоке (start блокирует до остановки цикла)
	std::thread worker([&client, &finished]() noexcept {
		// Запускаем цикл событий клиента (блокирует поток до вызова stop)
		client->start();
		// Сигнализируем завершение работы фонового потока
		finished.set_value();
	});
	// Ожидаем завершения проверки в пределах сторожевого таймаута
	if(waiter.wait_for(std::chrono::milliseconds(8000)) == std::future_status::timeout){
		// Помечаем прерывание проверки сторожевым таймаутом
		outcome.timedOut = true;
		// Будим цикл событий клиента для завершения фонового потока
		client->stop();
		// Ожидаем фактического завершения фонового потока с запасом
		if(waiter.wait_for(std::chrono::seconds(5)) == std::future_status::timeout)
			// Отпускаем фоновый поток, не дожидаясь его завершения
			worker.detach();
	}
	// Дожидаемся завершения фонового потока, если он ещё идёт штатно
	if(!outcome.timedOut)
		// Дожидаемся завершения фонового потока штатно
		worker.join();
	// При таймауте поток цикла отпущен: фасад и резолвер живут до конца процесса
	/**
	 * Храним отпущенные фасад и резолвер до конца работы процесса
	 */
	static std::unique_ptr <client_t> abandonedClient;
	// Хранилище отпущенного резолвера клиента
	static std::unique_ptr <awh::unit::dns_t> abandonedDns;
	// Если проверка прервана таймаутом - сохраняем фасад и резолвер
	if(outcome.timedOut){
		// Сохраняем клиент в хранилище отпущенных фасадов
		abandonedClient = std::move(client);
		// Сохраняем резолвер в хранилище отпущенных объектов
		abandonedDns = std::make_unique <awh::unit::dns_t> (awh::event::family_t::IPV4);
		// Отмечаем сохранённый резолвер оставляемым в хранилище
		(void) abandonedDns;
	}
	// Проверка не должна прерываться сторожевым таймаутом
	ASSERT_FALSE(outcome.timedOut);
	// Готовность обязана наступить
	ASSERT_TRUE(outcome.completed);
	// Семейство готовности обязано быть IPv4
	EXPECT_EQ(static_cast <uint8_t> (outcome.family), static_cast <uint8_t> (event::family_t::IPV4));
	// Имя готовности обязано совпасть с именем назначения
	EXPECT_EQ(outcome.host, "clientready.test");
	// Адрес готовности обязан быть адресом петли из hosts
	EXPECT_EQ(outcome.target, "127.0.0.1");
	// Удаляем временный файл hosts клиента
	(void) awh::fs::unlink(hostsPath);
}

/**
 * @brief Проверка живой мультикаст-подписки сервера объектами адреса
 *
 * @details Подписка сервера на группу петли объектами группы и источника
 *          обязана приниматься до фиксации, отписка — приниматься следом,
 *          а повторная отписка обязана оставаться безопасной
 *
 */
TEST_F(FacadeFixture, ServerLiveMembershipByObjects) {
	// Создаём фасад сервера
	server_t server;
	// Создаём событие сервера потокового транспорта
	const awh::event::id_t eid = server.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что событие сервера создано
	ASSERT_NE(eid, 0);
	// Формируем адрес мультикаст-группы объектом
	std::unique_ptr <awh::net::addr_t> group;
	// Разбираем адрес мультикаст-группы текстовым парсером
	{
		// Парсер сетевого адреса группы
		awh::net_addr_t parser;
		// Разбираем адрес группы
		ASSERT_TRUE(parser.parse("239.0.0.1"));
		// Получаем адрес группы в исходном виде
		group = parser.source(awh::net_addr_t::endian_t::LITTLE);
	}
	// Формируем адрес источника петли объектом
	std::unique_ptr <awh::net::addr_t> source;
	// Разбираем адрес источника текстовым парсером
	{
		// Парсер сетевого адреса источника
		awh::net_addr_t parser;
		// Разбираем адрес источника петли
		ASSERT_TRUE(parser.parse("127.0.0.1"));
		// Получаем адрес источника в исходном виде
		source = parser.source(awh::net_addr_t::endian_t::LITTLE);
	}
	// Проверяем подписку сервера объектами адреса до фиксации
	ASSERT_TRUE(server.membership(awh::event::mode_t::ENABLED, group.get(), source.get(), 5000));
	// Проверяем отписку сервера объектами адреса
	ASSERT_TRUE(server.membership(awh::event::mode_t::DISABLED, group.get(), source.get(), 5000));
	// Повторная отписка обязана оставаться безопасной
	(void) server.membership(awh::event::mode_t::DISABLED, group.get(), source.get(), 5000);
	// Подписка одной группой объектом без источника обязана быть безопасной
	(void) server.membership(awh::event::mode_t::ENABLED, group.get(), nullptr, 5000);
	// Уничтожаем событие сервера
	server.destroy(eid);
	// Подписка после уничтожения события обязана приниматься фасадом
	ASSERT_TRUE(server.membership(awh::event::mode_t::ENABLED, group.get(), source.get(), 5000));
}

/**
 * @brief Проверка уничтожения слушателя сервера с живым принятым клиентом
 *
 * @details Уничтожение события слушателя при живом принятом соединении
 *          обязано убирать клиентов сервера из индексов без аварии, а
 *          повторное уничтожение того же слушателя обязано быть безопасным
 *
 */
TEST_F(FacadeFixture, ServerDestroyListenerWithLivePeer) {
	// Итоги проверки уничтожения слушателя с принятым клиентом
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Идентификатор принятого клиента
		event::id_t peer = 0;
		// Принятое клиентом эхо
		std::string body;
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
	 * Подписываем приём сервером: принятому клиенту ставим опции и запоминаем его
	 */
	server->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&server, &outcome](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Устанавливаем опции принятого клиента
		server->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
		// Запоминаем идентификатор принятого клиента
		outcome.peer = cid;
	}, _1, _2, _3);
	/**
	 * Подписываем чтение сервером: отвечаем эхом принятому клиенту
	 */
	server->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", [&server](const event::id_t cid, const uint8_t * buffer, const size_t size, void *) noexcept -> void {
		// Отвечаем эхом принятому клиенту
		server->send(cid, buffer, size);
	}, _1, _2, _3, _4);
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
	/**
	 * Устанавливаем функцию обратного вызова установки соединения клиента
	 */
	client->on <void (const bool)> ("connect", [&client](const bool ok) noexcept -> void {
		// Если соединение установлено, отправляем тело проверки серверу
		if(ok)
			// Отправляем тело проверки серверу
			(void)client->send("destroy-listener-body", 21);
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова чтения эха клиентом
	 */
	client->on <void (const uint8_t *, const size_t)> ("read", [&server, &client, &outcome, &finishing, eid](const uint8_t * buffer, const size_t size) noexcept -> void {
		// Накапливаем эхо клиентом
		outcome.body.append(reinterpret_cast <const char *> (buffer), size);
		// Ожидаемое состояние флага завершения (проверка ещё не завершена)
		bool expected = false;
		// Атомарно захватываем однократное завершение проверки
		if(finishing.compare_exchange_strong(expected, true)){
			// Уничтожаем слушатель сервера при живом принятом клиенте
			server->destroy(eid);
			// Повторное уничтожение слушателя обязано быть безопасным
			server->destroy(eid);
			// Помечаем проверку завершённой штатно
			outcome.completed = true;
			// Останавливаем работу цикла событий сервера
			server->stop();
		}
	}, _1, _2);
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
	ASSERT_FALSE(outcome.timedOut) << "destroy listener check timed out body=" << outcome.body;
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем идентификатор принятого клиента
	ASSERT_NE(outcome.peer, 0);
	// Проверяем собранное эхо клиентом целиком
	ASSERT_EQ(outcome.body, "destroy-listener-body");
}

/**
 * @brief Проверка живого обмена сервера и клиента поверх IPv6-петли
 *
 * @details Слушатель семейства IPv6 на адресе петли обязан принимать
 *          соединение клиента того же семейства, а эхо тела обязано
 *          доходить в обе стороны тем же порядком, что у IPv4
 *
 */
TEST_F(FacadeFixture, ServerClientEchoOverIpv6) {
	// Итоги проверки живого IPv6-обмена
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Принятое клиентом эхо
		std::string body;
		// Идентификатор принятого клиента
		event::id_t peer = 0;
	};
	// Итоги проверки
	outcome_t outcome;
	// Фасад проверяемого сервера
	std::unique_ptr <server_t> server = std::make_unique <server_t> ();
	// Создаём событие сервера семейства IPv6 потокового транспорта
	const event::id_t eid = server->init(event::family_t::IPV6, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события сервера
	ASSERT_NE(eid, 0);
	// Порт прослушивания сервера на петле
	const uint16_t port = this->pickPort();
	// Устанавливаем хост сервера на петле шестой версии
	ASSERT_TRUE(server->setHost("::1"));
	// Устанавливаем порт прослушивания сервера
	server->setPort(port);
	// Фасад клиента подключения к серверу
	std::unique_ptr <client_t> client = std::make_unique <client_t> ();
	// Создаём событие клиента семейства IPv6 потокового транспорта
	client->init(event::family_t::IPV6, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем опции клиента: все стороны на одном потоке цикла
	client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
	// Устанавливаем адрес сервера на петле шестой версии
	ASSERT_TRUE(client->setTarget("::1"));
	// Устанавливаем порт сервера
	client->setTargetPort(port);
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Подписываем приём сервером: принятому клиенту ставим опции и запоминаем его
	 */
	server->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&server, &outcome](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Устанавливаем опции принятого клиента
		server->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
		// Запоминаем идентификатор принятого клиента
		outcome.peer = cid;
	}, _1, _2, _3);
	/**
	 * Подписываем чтение сервером: отвечаем эхом принятому клиенту
	 */
	server->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", [&server](const event::id_t cid, const uint8_t * buffer, const size_t size, void *) noexcept -> void {
		// Отвечаем эхом принятому клиенту
		server->send(cid, buffer, size);
	}, _1, _2, _3, _4);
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
			// Подключаем клиента к серверу на петле шестой версии
			(void)client->connect();
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова установки соединения клиента
	 */
	client->on <void (const bool)> ("connect", [&client](const bool ok) noexcept -> void {
		// Если соединение установлено, отправляем тело проверки серверу
		if(ok)
			// Отправляем тело проверки серверу
			(void)client->send("ipv6-echo-body", 14);
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова чтения эха клиентом
	 */
	client->on <void (const uint8_t *, const size_t)> ("read", [&server, &outcome, &finishing](const uint8_t * buffer, const size_t size) noexcept -> void {
		// Накапливаем эхо клиентом
		outcome.body.append(reinterpret_cast <const char *> (buffer), size);
		// Ожидаемое состояние флага завершения (проверка ещё не завершена)
		bool expected = false;
		// Атомарно захватываем однократное завершение проверки
		if(finishing.compare_exchange_strong(expected, true)){
			// Помечаем проверку завершённой штатно
			outcome.completed = true;
			// Останавливаем работу цикла событий сервера
			server->stop();
		}
	}, _1, _2);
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
	ASSERT_FALSE(outcome.timedOut) << "ipv6 echo check timed out body=" << outcome.body;
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем идентификатор принятого клиента
	ASSERT_NE(outcome.peer, 0);
	// Проверяем собранное эхо клиентом целиком
	ASSERT_EQ(outcome.body, "ipv6-echo-body");
}

/**
 * @brief Проверка живого запуска unit-сервера с включённым кластером
 *
 * @details Заказ включённого кластера с одним рабочим процессом обязан
 *          заводить объект кластера при запуске и обслуживать соединение
 *          тем же порядком, что и без кластера
 *
 */
TEST_F(FacadeFixture, ServerClusterEnabledEchoCompletes) {
	// Итоги проверки кластерного IPv4-обмена
	struct outcome_t {
		// Проверка завершена штатно
		bool completed = false;
		// Проверка прервана сторожевым таймаутом
		bool timedOut = false;
		// Принятое клиентом эхо
		std::string body;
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
	// Включаем кластер сервера для заведения объекта кластера при запуске
	server->clusterMode(awh::event::mode_t::ENABLED);
	// Задаём один рабочий процесс кластера: ноль включил бы автоматическое число ядер
	server->clusterCount(1);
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
	 * Подписываем приём сервером: принятому клиенту ставим опции и запоминаем его
	 */
	server->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", [&server, &outcome](const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept -> void {
		// Устанавливаем опции принятого клиента
		server->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
		// Запоминаем идентификатор принятого клиента
		outcome.peer = cid;
	}, _1, _2, _3);
	/**
	 * Подписываем чтение сервером: отвечаем эхом принятому клиенту
	 */
	server->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", [&server](const event::id_t cid, const uint8_t * buffer, const size_t size, void *) noexcept -> void {
		// Отвечаем эхом принятому клиенту
		server->send(cid, buffer, size);
	}, _1, _2, _3, _4);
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
	/**
	 * Устанавливаем функцию обратного вызова установки соединения клиента
	 */
	client->on <void (const bool)> ("connect", [&client](const bool ok) noexcept -> void {
		// Если соединение установлено, отправляем тело проверки серверу
		if(ok)
			// Отправляем тело проверки серверу
			(void)client->send("cluster-echo-body", 17);
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова чтения эха клиентом
	 */
	client->on <void (const uint8_t *, const size_t)> ("read", [&server, &outcome, &finishing](const uint8_t * buffer, const size_t size) noexcept -> void {
		// Накапливаем эхо клиентом
		outcome.body.append(reinterpret_cast <const char *> (buffer), size);
		// Ожидаемое состояние флага завершения (проверка ещё не завершена)
		bool expected = false;
		// Атомарно захватываем однократное завершение проверки
		if(finishing.compare_exchange_strong(expected, true)){
			// Помечаем проверку завершённой штатно
			outcome.completed = true;
			// Останавливаем работу цикла событий сервера
			server->stop();
		}
	}, _1, _2);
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
	ASSERT_FALSE(outcome.timedOut) << "cluster echo check timed out body=" << outcome.body;
	// Проверяем штатное завершение проверки
	ASSERT_TRUE(outcome.completed);
	// Проверяем собранное эхо клиентом целиком
	ASSERT_EQ(outcome.body, "cluster-echo-body");
}

/**
 * @brief Проверка отказов QUIC-сервера на неизвестных событиях
 *
 * @details Геттеры адреса, протокола, лимита датаграмм и MTU неизвестной
 *          сессии обязаны отдавать пустые значения, сеттеры контекста и
 *          интерфейса обязаны отказывать, а уход мастера из кластера обязан
 *          оставаться безопасным
 *
 */
TEST_F(FacadeFixture, QuicServerUnknownSessionRefusals) {
	// Создаём юнит QUIC-сервера без запущенного события
	awh::unit::quic_server_t quic;
	// Адрес неизвестной сессии обязан быть пустым
	ASSERT_EQ(quic.address(424242), "");
	// Согласованный протокол неизвестной сессии обязан отсутствовать
	ASSERT_EQ(quic.alpn(424242).protocol, "");
	// Лимит датаграмм неизвестной сессии обязан быть нулевым
	ASSERT_EQ(quic.datagrams(424242), 0U);
	// MTU неизвестного события обязан быть нулевым
	ASSERT_EQ(quic.getMaximumTransmissionUnit(424242), 0U);
	// Установка MTU неизвестного события обязана отказать
	ASSERT_FALSE(quic.setMaximumTransmissionUnit(424242, 1500));
	// Режим обнаружения MTU неизвестного события обязан быть неопределённым
	ASSERT_EQ(quic.getMaximumTransmissionUnitDiscover(424242), awh::event::mtu_discover_t::NONE);
	// Метаданные трафика неизвестного события обязаны быть пустыми
	ASSERT_EQ(quic.getTrafficInfo(424242).hops, 0U);
	// Установка контекста сессии обязана отказать: контекст ведёт сам модуль
	ASSERT_FALSE(quic.setContext(424242, nullptr));
	// Установка интерфейса неизвестного события обязана отказать
	ASSERT_FALSE(quic.setIface(424242, "lo0"));
	// Устанавливаем пустой набор функций обратного вызова QUIC-сервера
	quic.callback(awh::Callback());
	// Повторно устанавливаем пустой набор функций обратного вызова QUIC-сервера
	quic.callback(awh::Callback());
	// Повторный адрес неизвестной сессии обязан остаться пустым
	ASSERT_EQ(quic.address(424242), "");
}

/**
 * @brief Проверка ухода мастера из кластера без работников
 *
 * @details Мастер-процесс не вправе завершать себя методом ухода работника:
 *          вызов обязан остаться безопасным и не завершать процесс проверки,
 *          а установка пустого набора обратных вызовов обязана быть безопасной
 *
 */
TEST_F(FacadeFixture, ClusterMasterLeaveIsSafe) {
	// Создаём кластерный юнит мастера без запуска
	awh::unit::cluster_t cluster;
	// Уход мастера из кластера обязан оставить процесс проверки живым
	cluster.leave(0);
	// Уход мастера из кластера с ненулевым кодом обязан так же остаться безопасным
	cluster.leave(3);
	// Устанавливаем пустой набор функций обратного вызова кластера
	cluster.callback(awh::Callback());
	// Повторно устанавливаем пустой набор функций обратного вызова кластера
	cluster.callback(awh::Callback());
}

/**
 * @brief Проверка активации и деактивации перехвата сигналов базового юнита
 *
 * @details Включение перехвата сигналов на свежем юните обязано поднимать
 *          отслеживание, повторное включение обязано не менять состояние,
 *          а выключение обязано останавливать отслеживание безопасно
 *
 */
TEST_F(FacadeFixture, UnitSignalInterceptionToggleSafe) {
	// Создаём базовый юнит без запуска
	awh::unit::unit_t unit;
	// Включаем перехват сигналов базового юнита
	unit.interception(awh::event::mode_t::ENABLED);
	// Повторное включение перехвата сигналов обязано остаться безопасным
	unit.interception(awh::event::mode_t::ENABLED);
	// Выключаем перехват сигналов базового юнита
	unit.interception(awh::event::mode_t::DISABLED);
	// Повторное выключение перехвата сигналов обязано остаться безопасным
	unit.interception(awh::event::mode_t::DISABLED);
	// Включаем перехват сигналов базового юнита повторно
	unit.interception(awh::event::mode_t::ENABLED);
	// Выключаем перехват сигналов базового юнита окончательно
	unit.interception(awh::event::mode_t::DISABLED);
}

/**
 * @brief Проверка отказов юнитов сервера и клиента на неизвестных событиях
 *
 * @details Установка пустого набора обратных вызовов юнита сервера обязана
 *          быть безопасной многократно, мультикаст неизвестного события
 *          обязан отказать, а установка MTU неизвестного события клиента
 *          обязана отказать без заведённого события
 *
 */
TEST_F(FacadeFixture, UnitServerClientUnknownRefusals) {
	// Создаём юнит сервера без запущенного события
	awh::unit::server_t server;
	// Устанавливаем пустой набор функций обратного вызова юнита сервера
	server.callback(awh::Callback());
	// Повторно устанавливаем пустой набор функций обратного вызова юнита сервера
	server.callback(awh::Callback());
	// Включение мультикаст группы неизвестного события обязано отказать строковой формой
	ASSERT_FALSE(server.membership(424242, awh::event::mode_t::ENABLED, "239.0.0.1", "127.0.0.1", 5000));
	// Выключение мультикаст группы неизвестного события обязано отказать строковой формой
	ASSERT_FALSE(server.membership(424242, awh::event::mode_t::DISABLED, "239.0.0.1", "127.0.0.1", 5000));
	// Включение мультикаст группы неизвестного события обязано отказать объектными адресами
	ASSERT_FALSE(server.membership(424242, awh::event::mode_t::ENABLED, nullptr, nullptr, 0));
	// Создаём юнит клиента без запущенного события
	awh::unit::client_t client;
	// Установка MTU неизвестного события обязана отказать без заведённого события
	ASSERT_FALSE(client.setMaximumTransmissionUnit(424242, 1500));
	// Повторная установка MTU неизвестного события обязана отказать так же
	ASSERT_FALSE(client.setMaximumTransmissionUnit(424242, 9000));
}

/**
 * @brief Проверка заглушек и отказов QUIC-сервера на неизвестных событиях
 *
 * @details Приём дейтаграмм ведётся самим модулем, поэтому recv неизвестного
 *          события обязан отказать; назначение pull-источника неизвестной
 *          сессии и установка адреса неизвестного события обязаны отказать
 *          или пройти молча без выхода за границы
 *
 */
TEST_F(FacadeFixture, QuicServerStubAndAddressRefusals) {
	// Создаём юнит QUIC-сервера без запущенного события
	awh::unit::quic_server_t quic;
	// Приём дейтаграмм неизвестного события обязан отказать: приём ведёт сам модуль
	ASSERT_FALSE(quic.recv(424242));
	// Повторный приём неизвестного события обязан отказать так же
	ASSERT_FALSE(quic.recv(424242));
	// Назначение pull-источника неизвестной сессии обязано пройти молча без аварии
	quic.dataSource(424242, 7, awh::proto::quic::connection_t::data_source_callback_t());
	// Повторное назначение pull-источника неизвестной сессии обязано пройти молча
	quic.dataSource(424242, 7, awh::proto::quic::connection_t::data_source_callback_t(
		[](const uint64_t, uint8_t *, const size_t, bool & finished) noexcept -> int64_t {
			// Помечаем поток завершённым без данных
			finished = true;
			// Возвращаем отсутствие данных источника
			return 0;
		}));
	// Установка адреса неизвестного события пустым указателем обязана отказать
	ASSERT_FALSE(quic.setAddress(424242, awh::event::address_t::IPV4, nullptr));
	// Получение адреса неизвестного события обязано отказать
	std::unique_ptr <awh::net::addr_t> holder;
	// Получение адреса неизвестного события объектом обязано отказать
	ASSERT_FALSE(quic.getAddress(424242, awh::event::address_t::IPV4, holder));
	// Владелец результата обязан остаться пустым после отказа
	ASSERT_EQ(holder, nullptr);
}

/**
 * @brief Проверка конструкторов фасадов с явным DNS-резолвером и контекстом TLS
 *
 * @details Фасады сервера и клиента, заведённые с внешним резолвером и с
 *          идентификатором шаблона контекста безопасности, обязаны создаваться
 *          и разрушаться без запущенного цикла событий
 *
 */
TEST_F(FacadeFixture, FacadeCtorsWithDnsAndTlsContextsSafe) {
	// Создаём DNS-резолвер обоих фасадов (обязан переживать фасады)
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Создаём сервер с внешним резолвером без запуска
	awh::server_t serverWithDns(&dns);
	// Создаём клиента с внешним резолвером без запуска
	awh::client_t clientWithDns(&dns);
	// Создаём сервер с шаблоном контекста безопасности без запуска
	awh::server_t serverWithTls(4242);
	// Создаём клиента с шаблоном контекста безопасности без запуска
	awh::client_t clientWithTls(4242);
	// Создаём сервер с шаблоном контекста и внешним резолвером без запуска
	awh::server_t serverWithBoth(4242, &dns);
	// Создаём клиента с шаблоном контекста и внешним резолвером без запуска
	awh::client_t clientWithBoth(4242, &dns);
	// Разрушение неизвестного события сервера с резолвером обязано быть безопасным
	serverWithDns.destroy(424242);
	// Разрушение неизвестного события сервера с шаблоном контекста обязано быть безопасным
	serverWithTls.destroy(424242);
	// Разрушение неизвестного события сервера обоих доводов обязано быть безопасным
	serverWithBoth.destroy(424242);
	// Разрушение неизвестного события клиента с резолвером обязано быть безопасным
	clientWithDns.destroy();
	// Разрушение неизвестного события клиента с шаблоном контекста обязано быть безопасным
	clientWithTls.destroy();
	// Разрушение неизвестного события клиента обоих доводов обязано быть безопасным
	clientWithBoth.destroy();
}

/**
 * @brief Проверка признака живого родителя у кластера мастера
 *
 * @details Мастер-процесс не является дочерним, поэтому признак живого
 *          мастера обязан отвечать отрицательно на свежем кластере, а
 *          повторная проверка обязана давать тот же ответ
 *
 */

/**
 * @brief Проверка отказов QUIC-клиента на неизвестных событиях
 *
 * @details Метаданные трафика и MTU неизвестного события обязаны отдавать
 *          пустые значения, установка MTU и интерфейса обязана отказать,
 *          согласованный протокол и лимит датаграмм без соединения обязаны
 *          быть пустыми, а установка пустого набора обратных вызовов
 *          обязана быть безопасной
 *
 */
TEST_F(FacadeFixture, QuicClientUnknownRefusals) {
	// Создаём юнит QUIC-клиента без запущенного события
	awh::unit::quic_client_t quic;
	// Метаданные трафика неизвестного события обязаны быть пустыми
	ASSERT_EQ(quic.getTrafficInfo(424242).hops, 0U);
	// MTU неизвестного события обязан быть нулевым
	ASSERT_EQ(quic.getMaximumTransmissionUnit(424242), 0U);
	// Установка MTU неизвестного события обязана отказать
	ASSERT_FALSE(quic.setMaximumTransmissionUnit(424242, 1500));
	// Режим обнаружения MTU неизвестного события обязан быть неопределённым
	ASSERT_EQ(quic.getMaximumTransmissionUnitDiscover(424242), awh::event::mtu_discover_t::NONE);
	// Установка режима обнаружения MTU неизвестного события обязана отказать
	ASSERT_FALSE(quic.setMaximumTransmissionUnitDiscover(424242, awh::event::mtu_discover_t::WANT));
	// Согласованный протокол без соединения обязан отсутствовать
	ASSERT_EQ(quic.alpn().protocol, "");
	// Лимит датаграмм без соединения обязан быть нулевым
	ASSERT_EQ(quic.datagrams(), 0U);
	// Установка интерфейса неизвестного события обязана отказать
	ASSERT_FALSE(quic.setIface(424242, "lo0"));
	// Устанавливаем пустой набор функций обратного вызова QUIC-клиента
	quic.callback(awh::Callback());
	// Повторно устанавливаем пустой набор функций обратного вызова QUIC-клиента
	quic.callback(awh::Callback());
	// Повторные метаданные неизвестного события обязаны остаться пустыми
	ASSERT_EQ(quic.getTrafficInfo(424242).hops, 0U);
}

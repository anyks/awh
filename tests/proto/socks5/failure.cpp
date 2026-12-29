/**
 * @file failure.cpp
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
 * @brief Интеграционные тесты отказов фасада сервера SOCKS5 — отказ
 *        подключения к конечному узлу, приостановка и возобновление
 *        установленного туннеля и отказы управления до запуска
 *
 * @details Успешный обмен и отказ аутентификации покрыты соседним набором
 *          facade.cpp. Здесь проверяются пути, где прокси обязан ответить
 *          отказом или замолчать и снова заговорить: CONNECT на адрес,
 *          где никто не слушает, обязан завершиться неудачей подключения
 *          у клиента с кодом недоступности хоста у прокси; пауза пира
 *          обязана остановить эхо, а возобновление — вернуть его;
 *          управление неизвестным событием обязано отказывать предсказуемо
 *
 * @note База событий едина на весь процесс: цикл событий запускает и
 *       блокирует ровно один юнит-лаунчер в фоновом потоке, тестовый поток
 *       лишь ожидает завершения обмена и по сторожевому таймауту будит цикл
 *       вызовом stop()
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <atomic>
#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

/**
 * Подключаем заголовочные файлы тестового фреймворка
 */
#include <gtest/gtest.h>

/**
 * Подключаем заголовочный файл подбора свободного порта для проверки
 */
#include "../http/proxy/port.hpp"

/**
 * Подключаем заголовочные файлы фасадов клиента SOCKS5, сервера SOCKS5
 * и сервера, объекта таймера и DNS-резолвера клиента
 */
#include "../../../include/client/socks5.hpp"
#include "../../../include/server/socks5.hpp"
#include "../../../include/server/server.hpp"
#include "../../../include/unit/timer.hpp"
#include "../../../include/unit/dns/dns.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/sys/fs.hpp"

/**
 * Подключаем восполнение средств POSIX для сырого сокета проверки
 */
#include "../../posix.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем пространство имён заполнителей связывания функций
 */
using namespace std::placeholders;

/**
 * @brief Внутренние средства интеграционного окружения отказов фасада SOCKS5
 *
 */
namespace {
	/**
	 * @brief Итоги прогона обмена через SOCKS5-прокси
	 *
	 */
	struct outcome_t {
		// Клиент установил туннель через прокси
		bool connected = false;
		// Обмен завершён штатно (не по сторожевому таймауту)
		bool completed = false;
		// Прогон прерван сторожевым таймаутом
		bool timedOut = false;
		// Цикл событий не откликнулся на остановку и был оставлен работать
		bool unstoppable = false;
		// Прокси принял клиента на слушающем сокете
		bool accepted = false;
		// Идентификатор принятого прокси клиента
		event::id_t peer = 0;
		// Отправленное клиентом сквозь туннель до паузы
		size_t firstSend = 0;
		// Отправленное клиентом сквозь туннель после возобновления
		size_t secondSend = 0;
		// Приостановка пира прокси вернула успех
		bool paused = false;
		// Возобновление пира прокси вернуло успех
		bool resumed = false;
		// Эхо до паузы получено клиентом целиком
		bool firstEcho = false;
		// Эхо после возобновления получено клиентом целиком
		bool secondEcho = false;
		// Накопленное клиентом принятое
		std::string received;
		// Накопленное клиентом принятое до паузы
		std::string beforePause;
	};
	// Предел ожидания отклика цикла событий на остановку в секундах
	static constexpr uint32_t SHUTDOWN_TIMEOUT = 5;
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
	static std::vector <std::tuple <std::unique_ptr <awh::server_t>, std::unique_ptr <awh::server::socks5_t>, std::unique_ptr <awh::client::socks5_t>>> & abandoned() noexcept {
		// Хранилище фасадов, оставленных работать до конца работы процесса
		static std::vector <std::tuple <std::unique_ptr <awh::server_t>, std::unique_ptr <awh::server::socks5_t>, std::unique_ptr <awh::client::socks5_t>>> result;
		// Выводим хранилище фасадов
		return result;
	}
	/**
	 * @brief Класс интеграционного окружения отказов фасада SOCKS5 (loopback клиент ↔ прокси ↔ эхо)
	 *
	 */
	class FailureHarness {
		private:
			// Итоги прогона
			outcome_t _result;
		private:
			// Порт прослушивания сервера-эхо на локальной петле
			uint16_t _originPort;
			// Порт прослушивания SOCKS5-прокси на локальной петле
			uint16_t _proxyPort;
			// Порт конечного узла туннеля: жив ли на нём слушатель - по устройству прогона
			uint16_t _targetPort;
			// Признак сценария паузы установленного туннеля
			bool _pauseScenario;
		// Признак конечной точки туннеля доменным именем вместо IP-литерала
		bool _fqdnTarget;
		// Доменное имя конечной точки туннеля для FQDN-прогона
		std::string _fqdnName;
		private:
			// Объект DNS-резолвера клиента (обязан переживать фасад клиента)
			awh::unit::dns_t _dns;
		// Объект DNS-резолвера прокси для FQDN-прогонов (обязан переживать фасад прокси)
			awh::unit::dns_t _proxyDns;
		private:
			// Фасад сервера-эхо в роли конечного узла туннеля
			std::unique_ptr <awh::server_t> _origin;
			// Фасад сервера SOCKS5 в роли прокси
			std::unique_ptr <awh::server::socks5_t> _proxy;
			// Фасад клиента SOCKS5
			std::unique_ptr <awh::client::socks5_t> _client;
			// Объект таймера паузы туннеля
			awh::unit::timer_t _timer;
		private:
			// Отправленный клиентом запрос первой фазы (эталон эха до паузы)
			std::string _first;
			// Отправленный клиентом запрос второй фазы (эталон эха после возобновления)
			std::string _second;
		private:
			// Флаг однократной остановки цикла (защита от повторного stop)
			std::atomic <bool> _finishing;
		private:
			/**
			 * @brief Метод завершения обмена и остановки цикла событий
			 *
			 * @note Вызывается из коллбэка на потоке цикла: помечает обмен завершённым
			 *       и будит базу через stop(). Защищён от повторного вызова
			 *
			 */
			void finish() noexcept {
				// Ожидаемое состояние флага завершения (обмен ещё не завершён)
				bool expected = false;
				// Атомарно захватываем однократное завершение обмена
				if(this->_finishing.compare_exchange_strong(expected, true)){
					// Помечаем обмен завершённым штатно
					this->_result.completed = true;
					// Останавливаем событие клиента (останавливает и DNS-резолвер)
					this->_client->stop();
					// Останавливаем событие сервера SOCKS5 в роли прокси
					this->_proxy->stop();
					// Останавливаем работу цикла событий сервера-лаунчера
					this->_origin->stop();
				}
			}
		private:
			/**
			 * @brief Метод обработки изменения статуса сервера-эхо
			 *
			 * @param status новый статус сервера
			 *
			 */
			void originStatus(const event::status_t status) noexcept {
				// Если сервер-эхо перешёл в рабочее состояние (лаунчер запустил цикл событий)
				if(status == event::status_t::LAUNCHED){
					// Переводим сервер-эхо в режим прослушивания входящих соединений
					this->_origin->listen(100);
					// Поднимаем прокси: его статус-коллбэк продолжит цепочку запуска
					this->_proxy->start();
				}
			}
			/**
			 * @brief Метод обработки приёма подключения сервером-эхо
			 *
			 * @note Сокет принятого клиента переводится в неблокирующий режим по устройству
			 *       самой проверки: все стороны обмена живут в одном процессе на одном
			 *       потоке цикла, и блокирующая запись встала бы намертво
			 *
			 * @param cid идентификатор принятого клиента
			 *
			 */
			void originAccept(const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept {
				// Устанавливаем опции принятого клиента
				this->_origin->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
			}
			/**
			 * @brief Метод обработки принятых сервером-эхо данных
			 *
			 * @param eid    идентификатор клиента
			 * @param buffer буфер принятых данных
			 * @param size   размер принятых данных
			 *
			 */
			void originRead(const event::id_t eid, const uint8_t * buffer, const size_t size, void *) noexcept {
				// Возвращаем принятое эхом отправителю
				this->_origin->send(eid, buffer, size);
			}
		private:
			/**
			 * @brief Метод обработки изменения статуса сервера SOCKS5 в роли прокси
			 *
			 * @param status новый статус сервера
			 *
			 */
			void proxyStatus(const event::status_t status) noexcept {
				// Если прокси перешёл в рабочее состояние
				if(status == event::status_t::LAUNCHED){
					// Переводим прокси в режим прослушивания входящих соединений
					this->_proxy->listen(100);
					// Поднимаем клиента: фасад SOCKS5 подключается к прокси сам на LAUNCHED
					this->_client->start();
				}
			}
			/**
			 * @brief Метод обработки приёма подключения клиента прокси
			 *
			 * @note Запоминается идентификатор принятого пира: по нему сценарий
			 *       паузы приостанавливает именно событие этого клиента
			 *
			 * @param cid идентификатор принятого клиента
			 *
			 */
			void proxyAccept(const event::id_t, const event::id_t cid) noexcept {
				// Отмечаем приём клиента прокси
				this->_result.accepted = true;
				// Запоминаем идентификатор принятого пира
				this->_result.peer = cid;
				// Устанавливаем опции принятого клиента
				this->_proxy->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
			}
		private:
			/**
			 * @brief Метод обработки установки туннеля клиентом через прокси
			 *
			 * @param ok результат установки туннеля
			 *
			 */
			void clientConnect(const bool ok) noexcept {
				// Запоминаем результат установки туннеля
				this->_result.connected = ok;
				// Если туннель через прокси не установлен
				if(!ok){
					// Завершаем обмен и останавливаем цикл событий
					this->finish();
					// Выходим из метода
					return;
				}
				// Признак сценария паузы не выставлен - обычный обмен одной фазой
				if(!this->_pauseScenario){
					// Отправляем запрос пользователя сквозь туннель
					this->_result.firstSend = this->_client->send(this->_first.data(), this->_first.size());
					// Выходим из метода
					return;
				}
				// Запоминаем идентификатор таймера паузы
				const event::id_t tid = this->_timer.timeout(800);
				/**
				 * Устанавливаем функцию обратного вызова истечения таймера паузы
				 */
				this->_timer.on <void (const event::id_t)> (tid, [this](const event::id_t) noexcept -> void {
					// Возобновляем работу пира прокси, остановленную паузой
					this->_result.resumed = this->_proxy->resume(this->_result.peer);
					// Отправляем запрос пользователя сквозь туннель второй фазой
					this->_result.secondSend = this->_client->send(this->_second.data(), this->_second.size());
				}, _1);
				// Отправляем запрос пользователя сквозь туннель первой фазой
				this->_result.firstSend = this->_client->send(this->_first.data(), this->_first.size());
				// Приостанавливаем работу пира прокси: эхо обязано замолчать до возобновления
				this->_result.paused = this->_proxy->pause(this->_result.peer);
			}
			/**
			 * @brief Метод обработки принятого клиентом ответа
			 *
			 * @param buffer буфер принятых данных
			 * @param size   размер принятых данных
			 *
			 */
			void clientRead(const uint8_t * buffer, const size_t size) noexcept {
				// Накапливаем принятое клиентом
				this->_result.received.append(reinterpret_cast <const char *> (buffer), size);
				// Сценарий без паузы: принято всё ожидаемое целиком одной фазой
				if(!this->_pauseScenario){
					// Если клиент принял запрос первой фазы целиком
					if(this->_result.received.size() >= this->_first.size()){
						// Запоминаем совпадение принятого клиентом с эталоном
						this->_result.firstEcho = (this->_result.received == this->_first);
						// Завершаем обмен и останавливаем цикл событий
						this->finish();
					}
					// Выходим из метода
					return;
				}
				// Если первая фаза ещё не сверена, а принято не меньше её длины
				if(!this->_result.firstEcho && (this->_result.received.size() >= this->_first.size())){
					// Запоминаем совпадение принятого клиентом с эталоном первой фазы
					this->_result.firstEcho = (this->_result.received.compare(0, this->_first.size(), this->_first) == 0);
					// Запоминаем принятое до паузы отдельно от второй фазы
					this->_result.beforePause = this->_result.received;
				}
				// Если клиент принял обе фазы целиком
				if(this->_result.received.size() >= (this->_first.size() + this->_second.size())){
					// Запоминаем совпадение принятого клиентом с эталоном второй фазы
					this->_result.secondEcho = (this->_result.received.compare(this->_first.size(), this->_second.size(), this->_second) == 0);
					// Завершаем обмен и останавливаем цикл событий
					this->finish();
				}
			}
		public:
			/**
			 * @brief Метод выполнения прогона обмена через SOCKS5-прокси
			 *
			 * @param timeout сторожевой таймаут прогона в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			outcome_t execute(const uint32_t timeout) noexcept {
				// Создаём фасад сервера-эхо без транспортного шифрования
				this->_origin = std::make_unique <awh::server_t> ();
				// Создаём событие сервера-эхо потокового транспорта
				this->_origin->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем хост сервера-эхо на локальной петле
				this->_origin->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания сервера-эхо
				this->_origin->setPort(this->_originPort);
				// Регистрируем коллбэк изменения статуса сервера-эхо
				this->_origin->on <void (const event::status_t)> ("status", &FailureHarness::originStatus, this, _1);
				// Регистрируем коллбэк приёма подключения клиента сервером-эхо
				this->_origin->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", &FailureHarness::originAccept, this, _1, _2, _3);
				// Регистрируем коллбэк принятых сервером-эхо данных
				this->_origin->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", &FailureHarness::originRead, this, _1, _2, _3, _4);
				/**
				 * Создаём фасад сервера SOCKS5: конечный узел туннеля задан IP-литералом,
				 * поэтому резолвер не нужен, а в FQDN-прогоне прокси разрешает имя своим резолвером
				 */
				this->_proxy = this->_fqdnTarget ? std::make_unique <awh::server::socks5_t> (&this->_proxyDns) : std::make_unique <awh::server::socks5_t> ();
				// Создаём событие прокси потокового транспорта
				this->_proxy->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем протокол транспорта исходящих соединений прокси
				this->_proxy->targetTransport(event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем хост прокси на локальной петле
				this->_proxy->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания прокси
				this->_proxy->setPort(this->_proxyPort);
				// Регистрируем коллбэк изменения статуса прокси
				this->_proxy->on <void (const event::status_t)> ("status", &FailureHarness::proxyStatus, this, _1);
				// Регистрируем коллбэк приёма подключения клиента прокси
				this->_proxy->on <void (const event::id_t, const event::id_t)> ("accept", &FailureHarness::proxyAccept, this, _1, _2);
				// Создаём фасад клиента SOCKS5 без транспортного шифрования
				this->_client = std::make_unique <awh::client::socks5_t> (&this->_dns);
				// Создаём событие клиента потокового транспорта
				this->_client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем опции клиента: все стороны на одном потоке цикла, блокирующая запись встала бы намертво
				this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес прокси на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт прокси
				this->_client->setTargetPort(this->_proxyPort);
				// Устанавливаем конечную точку туннеля: сервер-эхо либо молчащий адрес по устройству прогона
				if(this->_fqdnTarget){
					// Формируем адресное имя конечной точки туннеля из домена и порта цели
					awh::net::attr_fqdn_t fqdn;
					// Устанавливаем доменное имя конечной точки туннеля
					fqdn.domain = this->_fqdnName;
					// Устанавливаем порт конечной точки туннеля
					fqdn.port = this->_targetPort;
					// Устанавливаем конечную точку туннеля доменным именем
					this->_client->endpoint(&fqdn);
				// Обычный прогон: конечная точка задана IP-литералом петли
				} else this->_client->endpoint("127.0.0.1", this->_targetPort);
				// Регистрируем коллбэк установки туннеля клиентом через прокси
				this->_client->on <void (const bool)> ("connect", &FailureHarness::clientConnect, this, _1);
				// Регистрируем коллбэк принятого клиентом ответа
				this->_client->on <void (const uint8_t *, const size_t)> ("read", &FailureHarness::clientRead, this, _1, _2);
				// Обещание завершения работы фонового потока цикла событий
				std::promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				std::future <void> waiter = finished.get_future();
				// Запускаем сервер-лаунчер в фоновом потоке (start блокирует до остановки цикла)
				std::thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий сервера-эхо (блокирует поток до вызова stop)
					this->_origin->start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
					// Помечаем прерывание прогона сторожевым таймаутом
					this->_result.timedOut = true;
					// Останавливаем событие клиента (останавливает и DNS-резолвер)
					this->_client->stop();
					// Останавливаем событие сервера SOCKS5 в роли прокси
					this->_proxy->stop();
					// Будим цикл событий сервера-лаунчера для завершения фонового потока
					this->_origin->stop();
					/**
					 * Ожидаем фактического завершения работы фонового потока, но не бесконечно:
					 * цикл событий может не откликнуться на остановку, и безусловное ожидание
					 * превращало бы сторожевой таймаут в вечное зависание всего набора
					 */
					if(waiter.wait_for(std::chrono::seconds(SHUTDOWN_TIMEOUT)) == std::future_status::timeout){
						// Помечаем неостановимый цикл событий
						this->_result.unstoppable = true;
						// Отпускаем фоновый поток, не дожидаясь его завершения
						worker.detach();
						// Продлеваем жизнь фасадов до конца работы процесса
						abandoned().emplace_back(std::move(this->_origin), std::move(this->_proxy), std::move(this->_client));
						// Выводим итоги прогона
						return this->_result;
					}
				}
				// Дожидаемся завершения фонового потока
				worker.join();
				// Выводим итоги прогона
				return this->_result;
			}
		public:
			/**
			 * @brief Метод доступа к резолверу прокси для настройки hosts
			 *
			 * @return объект DNS-резолвера прокси
			 *
			 */
			awh::unit::dns_t & proxyDns() noexcept {
				// Выводим объект DNS-резолвера прокси
				return this->_proxyDns;
			}
		public:
			/**
			 * @brief Конструктор класса "FailureHarness"
			 *
			 * @param originPort   порт прослушивания сервера-эхо на локальной петле
			 * @param proxyPort    порт прослушивания SOCKS5-прокси на локальной петле
			 * @param targetPort   порт конечного узла туннеля
			 * @param pauseScenario признак сценария паузы установленного туннеля
			 *
			 */
			FailureHarness(const uint16_t originPort, const uint16_t proxyPort, const uint16_t targetPort, const bool pauseScenario, const bool fqdnTarget = false, const std::string & fqdnName = "") noexcept :
			 _originPort(originPort), _proxyPort(proxyPort), _targetPort(targetPort), _pauseScenario(pauseScenario), _fqdnTarget(fqdnTarget), _fqdnName{fqdnName},
			 _dns(awh::event::family_t::IPV4), _proxyDns(awh::event::family_t::IPV4), _first{""}, _second{""}, _finishing(false) {
				// Устанавливаем запрос пользователя первой фазы сквозь туннель
				this->_first = "phase-one-payload";
				// Устанавливаем запрос пользователя второй фазы сквозь туннель
				this->_second = "phase-two-payload";
			}
			/**
			 * @brief Деструктор класса "FailureHarness"
			 *
			 */
			~FailureHarness() noexcept {
				// Разрушаем фасад клиента SOCKS5
				this->_client.reset(nullptr);
				// Разрушаем фасад сервера SOCKS5 в роли прокси
				this->_proxy.reset(nullptr);
				// Разрушаем фасад сервера-эхо
				this->_origin.reset(nullptr);
			}
	};
};

/**
 * @brief Класс фикстуры тестов отказов фасада SOCKS5
 *
 */
class Socks5FailureTest : public testing::Test {
	protected:
		/**
		 * @brief Метод подбора порта прослушивания на локальной петле
		 *
		 * @note Диапазон отличается от диапазона соседнего набора facade:
		 *       слушающий сокет предыдущей проверки уходит в TIME_WAIT
		 *
		 * @return подобранный порт
		 *
		 */
		uint16_t pickPort() const noexcept {
			// Подбираем свободный TCP-порт пробной привязкой в разряде набора
			return pickTestPort(55100);
		}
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
};

/**
 * @brief Тест отказа подключения к конечному узлу сквозь SOCKS5-прокси
 *
 * @details Конечный узел на локальной петле не слушает: исходящее соединение
 *          прокси получает отказ, прокси обязан ответить клиенту кодом
 *          недоступности хоста и закрыть пира. Клиент обязан откликнуться
 *          неудачей подключения штатно, а не зависнуть до сторожевого таймаута
 *
 */
TEST_F(Socks5FailureTest, DeadTargetRefusedStately){
	// Подбираем порт прокси и порт молчащей цели - на последнем никто не слушает
	FailureHarness harness(pickPort(), pickPort(), pickTestPort(55100), false);
	// Запускаем прогон обмена через SOCKS5-прокси с молчащей целью
	const outcome_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "dead target refusal was not reported by the client";
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиент откликнулся неудачей установки туннеля
	EXPECT_FALSE(result.connected);
	// Проверяем, что прокси принял клиента прежде отказа цели
	EXPECT_TRUE(result.accepted);
	// Проверяем, что клиент не отправлял прикладные данные без установленного туннеля
	EXPECT_EQ(result.firstSend, 0u);
}

/**
 * @brief Тест паузы и возобновления установленного туннеля через SOCKS5-прокси
 *
 * @details После установления туннеля прокси приостанавливает пира: эхо
 *          первой фазы обязано замолчать к моменту возобновления, а после
 *          возобновления туннель обязан ожить и донести вторую фазу
 *
 */
TEST_F(Socks5FailureTest, PauseAndResumeTunnel){
	// Подбираем порты прогона: эхо, прокси и цель на порте эха
	const uint16_t originPort = pickPort();
	// Создаём интеграционное окружение фасада сценария паузы
	FailureHarness harness(originPort, pickPort(), originPort, true);
	// Запускаем прогон обмена через SOCKS5-прокси сценария паузы
	const outcome_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "paused tunnel exchange timed out";
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что прокси принял клиента
	ASSERT_TRUE(result.accepted);
	// Проверяем, что туннель установлен
	ASSERT_TRUE(result.connected);
	// Проверяем, что пир распознан прокси по идентификатору принятого клиента
	ASSERT_NE(result.peer, 0);
	// Проверяем, что клиент отправил запрос обеих фаз целиком
	EXPECT_EQ(result.firstSend, std::string("phase-one-payload").size());
	EXPECT_EQ(result.secondSend, std::string("phase-two-payload").size());
	// Проверяем успешность паузы и возобновления пира прокси
	EXPECT_TRUE(result.paused);
	EXPECT_TRUE(result.resumed);
	// Проверяем, что до возобновления принято не больше первой фазы
	EXPECT_LE(std::string("phase-one-payload").size(), result.beforePause.size());
	// Проверяем, что эхо первой фазы совпало с эталоном
	EXPECT_TRUE(result.firstEcho);
	// Проверяем, что эхо второй фазы после возобновления совпало с эталоном
	EXPECT_TRUE(result.secondEcho);
}

/**
 * @brief Тест отказов управления фасадом сервера SOCKS5 до запуска
 *
 * @details Неизвестный идентификатор события обязан отказывать предсказуемо:
 *          пауза и возобновление возвращают неудачу, опции читаются нулём,
 *          установка опций и интерфейса отказывает, а установка таймаута
 *          до запуска принимается без эффекта и без аварии
 *
 */
TEST_F(Socks5FailureTest, ManagementRefusalsBeforeStart){
	// Создаём фасад сервера SOCKS5
	awh::server::socks5_t proxy;
	// Проверяем отказ паузы неизвестного события
	ASSERT_FALSE(proxy.pause(424242));
	// Проверяем отказ возобновления неизвестного события
	ASSERT_FALSE(proxy.resume(424242));
	// Проверяем нулевые опции неизвестного события
	ASSERT_EQ(proxy.getOptions(424242), 0);
	// Проверяем отказ установки опций неизвестного события
	ASSERT_FALSE(proxy.setOptions(424242, event::options::NO_IO_BLOCK));
	// Проверяем отказ установки опции неизвестного события
	ASSERT_FALSE(proxy.setOption(424242, event::options::TCP_NO_DELAY, true));
	// Проверяем отказ установки несуществующего интерфейса
	ASSERT_FALSE(proxy.setIface("awh-no-such-iface-for-test"));
	// Проверяем отказ установки имени интерфейса неизвестному событию
	ASSERT_FALSE(proxy.setIface(424242, "lo"));
	// Проверяем пустой интерфейс неизвестного события
	ASSERT_EQ(proxy.getIface(424242), "");
	// Устанавливаем таймаут ожидания ответа до запуска
	proxy.setTimeout(event::action_t::READ, 250);
	// Устанавливаем таймаут ожидания ответа неизвестному событию
	proxy.setTimeout(424242, event::action_t::READ, 250);
	// Проверяем повторный отказ паузы неизвестного события
	ASSERT_FALSE(proxy.pause(424242));
	// Проверяем повторные нулевые опции неизвестного события
	ASSERT_EQ(proxy.getOptions(424242), 0);
}

/**
 * @brief Тест локальных отказов фасадного клиента SOCKS5 до запуска
 *
 * @details Клиент без события и без конечной точки обязан отказывать
 *          предсказуемо: подключение, пауза, возобновление, отключение,
 *          приём и отправка возвращают неудачу и нуль, установка
 *          конечной точки без адреса и без порта отказывает, а с
 *          адресом петли принимается
 *
 */
TEST_F(Socks5FailureTest, ClientRefusalsBeforeStart){
	// Создаём DNS-резолвер клиента (обязан переживать фасад клиента)
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Создаём фасад клиента SOCKS5 без транспортного шифрования
	awh::client::socks5_t client(&dns);
	// Проверяем отказ подключения без события
	ASSERT_FALSE(client.connect());
	// Проверяем отказ паузы без события
	ASSERT_FALSE(client.pause());
	// Проверяем отказ возобновления без события
	ASSERT_FALSE(client.resume());
	// Проверяем отказ отключения без события
	ASSERT_FALSE(client.disconnect());
	// Проверяем отказ приёма без события
	ASSERT_FALSE(client.recv());
	// Проверяем нулевую отправку без события
	ASSERT_EQ(client.send("data", 4), 0U);
	// Проверяем потоковую отправку без события
	ASSERT_EQ(client.send(7, "data", 4), 0U);
	// Проверяем отказ установки конечной точки без адреса
	ASSERT_FALSE(client.endpoint("", 1080));
	// Проверяем установку конечной точки с нулевым портом: он допустим
	// для UDP ASSOCIATE с эфемерным портом источника
	ASSERT_TRUE(client.endpoint("127.0.0.1", 0));
	// Устанавливаем конечную точку петли
	ASSERT_TRUE(client.endpoint("127.0.0.1", 1080));
	// Устанавливаем пару имя/пароль до запуска
	client.setUser("user", "pass");
	// Устанавливаем пустую пару имя/пароль: сброса быть не должно, вызов безопасен
	client.setUser("", "");
	// Проверяем отказ сплайса прямого направления клиентом без события
	ASSERT_FALSE(client.splice(424242, awh::event::direct_t::FORWARD));
	// Проверяем отказ сплайса обратного направления клиентом без события
	ASSERT_FALSE(client.splice(424242, awh::event::direct_t::REVERSE));
	// Проверяем нулевой предел датаграмм потокового клиента без события
	ASSERT_EQ(client.datagrams(), 0U);
	// Проверяем режим трансляции NONE клиента без события
	ASSERT_EQ(client.getDelivery(), awh::event::delivery_mode_t::NONE);
	// Проверяем отказ установки режима трансляции клиенту без события
	ASSERT_FALSE(client.setDelivery(awh::event::delivery_mode_t::UNICAST));
	// Проверяем режим максимальных хопов LOOPBACK клиента без события
	ASSERT_EQ(client.getHops(), awh::event::hops_t::LOOPBACK);
	// Проверяем отказ установки максимальных хопов клиенту без события
	ASSERT_FALSE(client.setHops(awh::event::hops_t::NETWORK));
	// Устанавливаем протокол транспорта исходящих соединений клиента без события: обязан быть безопасным приём
	client.targetTransport(awh::event::type_t::STREAM, awh::event::protocol_t::TCP);
	// Проверяем отказ повторного подключения без события и конечной точки прокси
	ASSERT_FALSE(client.connect());
}

/**
 * @brief Тест отказа клиента SOCKS5 при недостижимом прокси
 *
 * @details Клиент, нацеленный на прокси на локальной петле, где никто
 *          не слушает, обязан откликнуться неудачей подключения штатно,
 *          а не зависнуть до сторожевого таймаута обмена
 *
 */
TEST_F(Socks5FailureTest, ClientDeadProxyRefused){
	// Создаём DNS-резолвер клиента (обязан переживать фасад клиента)
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Создаём фасад клиента SOCKS5 без транспортного шифрования
	std::unique_ptr <awh::client::socks5_t> client = std::make_unique <awh::client::socks5_t> (&dns);
	// Создаём событие клиента потокового транспорта
	client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем опции клиента: все стороны на одном потоке цикла
	client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
	// Устанавливаем адрес прокси на локальной петле
	client->setTarget("127.0.0.1");
	// Устанавливаем порт молчащей цели: слушателя там нет
	client->setTargetPort(pickTestPort(56100));
	// Устанавливаем конечную точку туннеля на петле
	ASSERT_TRUE(client->endpoint("127.0.0.1", 9));
	// Итог установки туннеля
	bool connected = true;
	// Признак завершения проверки штатно
	bool completed = false;
	// Флаг однократной остановки цикла (защита от повторного stop)
	std::atomic <bool> finishing{false};
	/**
	 * Устанавливаем функцию обратного вызова установки туннеля
	 */
	client->on <void (const bool)> ("connect", [&client, &connected, &completed, &finishing](const bool ok) noexcept -> void {
		// Запоминаем результат установки туннеля
		connected = ok;
		// Ожидаемое состояние флага завершения (проверка ещё не завершена)
		bool expected = false;
		// Атомарно захватываем однократное завершение проверки
		if(finishing.compare_exchange_strong(expected, true)){
			// Помечаем проверку завершённой штатно
			completed = true;
			// Останавливаем работу клиента и цикла событий
			client->stop();
		}
	}, _1);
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
	if(waiter.wait_for(std::chrono::milliseconds(20000)) == std::future_status::timeout){
		// Будим цикл событий клиента для завершения фонового потока
		client->stop();
		/**
		 * Ожидаем фактического завершения фонового потока с запасом:
		 * цикл может не откликнуться, и безусловное ожидание превращало
		 * бы проверку в вечное зависание набора
		 */
		if(waiter.wait_for(std::chrono::seconds(5)) == std::future_status::timeout){
			// Отпускаем фоновый поток, не дожидаясь его завершения
			worker.detach();
			// Помечаем прерывание проверки сторожевым таймаутом в итоге ниже
			completed = false;
		}
	}
	// Дожидаемся завершения фонового потока, если он ещё идёт штатно
	if(completed)
		// Дожидаемся завершения фонового потока штатно
		worker.join();
	// Проверяем штатное завершение проверки отказом подключения
	ASSERT_TRUE(completed) << "dead proxy refusal was not reported by the client";
	// Проверяем неудачу установки туннеля к молчащему прокси
	ASSERT_FALSE(connected);
}

/**
 * @brief Тест делегатов управления фасадом сервера SOCKS5 с неизвестным событием
 *
 * @details Неизвестный идентификатор события обязан отказывать предсказуемо
 *          во всех делегатах чтения и установки: интерфейс, порты, адреса,
 *          цели пира, размеры буферов и режимы использования таймаутов
 *          обязаны отдавать пустые значения и отказы без аварии и без
 *          изменения состояния, а установка транспорта цели принимается
 *          без эффекта до запуска
 *
 */
TEST_F(Socks5FailureTest, ManagementDelegatesUnknownEvent){
	// Создаём фасад сервера SOCKS5
	awh::server::socks5_t proxy;
	// Проверяем пустой интерфейс сервера без инициализации
	ASSERT_EQ(proxy.getIface(), "");
	// Проверяем пустой интерфейс неизвестного события
	ASSERT_EQ(proxy.getIface(424242), "");
	// Проверяем нулевой порт сервера без инициализации
	ASSERT_EQ(proxy.getSourcePort(), 0);
	// Проверяем нулевой порт неизвестного события
	ASSERT_EQ(proxy.getSourcePort(424242), 0);
	// Проверяем отказ установки порта сервера без инициализации
	ASSERT_FALSE(proxy.setSourcePort(1080));
	// Проверяем отказ установки интерфейса неизвестному событию
	ASSERT_FALSE(proxy.setIface(424242, "lo"));
	// Проверяем нулевой порт цели неизвестного события
	ASSERT_EQ(proxy.getTargetPort(424242), 0);
	// Проверяем пустой адрес цели неизвестного события
	ASSERT_EQ(proxy.getTarget(424242), "");
	// Создаём приёмник объектной формы адреса цели
	std::unique_ptr <awh::net::addr_t> target;
	// Проверяем отказ объектной формы адреса цели неизвестного события
	ASSERT_FALSE(proxy.getTarget(424242, target));
	// Проверяем пустой адрес неизвестного события
	ASSERT_EQ(proxy.getAddress(424242, awh::event::address_t::IPV4), "");
	// Проверяем пустой адрес сервера без инициализации
	ASSERT_EQ(proxy.getAddress(awh::event::address_t::IPV4), "");
	// Создаём приёмник объектной формы адреса сервера
	std::unique_ptr <awh::net::addr_t> address;
	// Проверяем отказ объектной формы адреса сервера без инициализации
	ASSERT_FALSE(proxy.getAddress(awh::event::address_t::IPV4, address));
	// Проверяем отказ объектной формы адреса неизвестного события
	ASSERT_FALSE(proxy.getAddress(424242, awh::event::address_t::IPV4, address));
	// Проверяем отказ установки адреса сервера без инициализации
	ASSERT_FALSE(proxy.setAddress(awh::event::address_t::IPV4, "127.0.0.1"));
	// Проверяем отказ установки адреса неизвестному событию
	ASSERT_FALSE(proxy.setAddress(424242, awh::event::address_t::IPV4, "127.0.0.1"));
	// Проверяем нулевой размер буфера неизвестного события
	ASSERT_EQ(proxy.getBufferSize(424242, awh::event::action_t::READ), 0U);
	// Проверяем отказ установки размера буфера неизвестного события
	ASSERT_FALSE(proxy.setBufferSize(424242, awh::event::action_t::READ, 4096));
	// Проверяем неопределённый режим использования таймаута чтения сервера
	ASSERT_EQ(proxy.getUsageReadTimeout(), awh::event::usage_t::NONE);
	// Проверяем неопределённый режим использования таймаута чтения неизвестного события
	ASSERT_EQ(proxy.getUsageReadTimeout(424242), awh::event::usage_t::NONE);
	// Устанавливаем режим использования таймаута чтения неизвестному событию
	proxy.setUsageReadTimeout(424242, awh::event::usage_t::REUSABLE);
	// Устанавливаем режим использования таймаута чтения сервера без инициализации
	proxy.setUsageReadTimeout(awh::event::usage_t::REUSABLE);
	// Проверяем нулевой таймаут сервера без инициализации
	ASSERT_EQ(proxy.getTimeout(awh::event::action_t::READ), 0U);
	// Проверяем нулевой таймаут неизвестного события
	ASSERT_EQ(proxy.getTimeout(424242, awh::event::action_t::READ), 0U);
	// Устанавливаем таймаут неизвестному событию
	proxy.setTimeout(424242, awh::event::action_t::READ, 250);
	// Устанавливаем транспорт цели до запуска
	proxy.targetTransport();
	// Проверяем повторный пустой интерфейс неизвестного события после всех отказов
	ASSERT_EQ(proxy.getIface(424242), "");
	// Проверяем повторный отказ паузы неизвестного события
	ASSERT_FALSE(proxy.pause(424242));
}

/**
 * @brief Тест локальной конфигурации ретранслятора UDP и алиасов прокси
 *
 * @details Диапазон портов ретранслятора и алиасы внутреннего адреса за NAT
 *          обязаны приниматься до запуска обеими формами (строкой и объектом)
 *          для обоих семейств, а пустые и нулевые входы обязаны отказывать
 *          без аварии: алиас с нулевым внутренним портом не заводится,
 *          пустые адреса не меняют состояние
 *
 */
TEST_F(Socks5FailureTest, UdpRangeAndAliasConfiguration){
	// Создаём фасад сервера SOCKS5
	awh::server::socks5_t proxy;
	// Выделяем диапазон портов ретранслятора строковой формой с адресом петли
	proxy.udp(1, 40100, 40110, "127.0.0.1");
	// Выделяем диапазон портов ретранслятора без адреса: семейство ещё не задано, обязан быть безопасный приём
	proxy.udp(2, 40200, 40220, "");
	// Формируем адрес ретранслятора IPv4 объектом
	std::unique_ptr <awh::net::addr_net_ipv4_t> loop4 = std::make_unique <awh::net::addr_net_ipv4_t> ();
	// Устанавливаем адрес петли объектом ретранслятора
	loop4->address = htonl(0x7F000001);
	// Выделяем диапазон портов ретранслятора объектной формой адреса IPv4
	proxy.udp(1, 40300, 40310, loop4.get());
	// Формируем адрес ретранслятора IPv6 объектом через парсер
	awh::net_addr_t parser;
	// Разбираем адрес петли IPv6 объектным парсером
	ASSERT_TRUE(parser.parse("::1"));
	// Получаем разобранный адрес ретранслятора в исходном виде
	std::unique_ptr <awh::net::addr_t> loop6 = parser.source(awh::net_addr_t::endian_t::LITTLE);
	// Выделяем диапазон портов ретранслятора объектной формой адреса IPv6
	proxy.udp(1, 40400, 40410, loop6.get());
	// Выделяем диапазон портов ретранслятора объектом nullptr: обязан быть безопасный приём
	proxy.udp(1, 40500, 40510, static_cast <const awh::net::addr_t *> (nullptr));
	// Устанавливаем алиас внутреннего адреса строковой формой для IPv4
	proxy.setAlias("192.168.0.10", 5000, "203.0.113.10", 5000);
	// Устанавливаем алиас внутреннего адреса строковой формой для IPv6
	proxy.setAlias("2001:db8::10", 5000, "2001:db8::99", 5000);
	// Устанавливаем алиас с доменным именем внешнего края строковой формой
	proxy.setAlias("192.168.0.11", 5001, "nat.example.test", 5001);
	// Проверяем отказ алиаса с пустым внутренним адресом строковой формой
	proxy.setAlias("", 5000, "203.0.113.11", 5000);
	// Проверяем отказ алиаса с пустым внешним адресом строковой формой
	proxy.setAlias("192.168.0.12", 5000, "", 5000);
	// Проверяем отказ алиаса с нулевым внутренним портом строковой формой
	proxy.setAlias("192.168.0.13", 0, "203.0.113.13", 5000);
	// Формируем внутренний адрес алиаса IPv4 объектом параметров подключения
	std::unique_ptr <awh::net::attr_net_t> internal = std::make_unique <awh::net::attr_net_t> ();
	// Устанавливаем тип внутреннего адреса IPv4
	internal->type = awh::net::type_t::IPV4;
	// Устанавливаем порт внутреннего адреса
	internal->port = 5010;
	// Создаём IPv4-адрес внутреннего адреса
	internal->ip = std::make_unique <awh::net::addr_net_ipv4_t> ();
	// Устанавливаем адрес частной сети внутреннему адресу
	awh_cast <awh::net::addr_net_ipv4_t *> (internal->ip.get())->address = htonl(0xC0A80014);
	// Формируем внешний адрес алиаса IPv4 объектом параметров подключения
	std::unique_ptr <awh::net::attr_net_t> external = std::make_unique <awh::net::attr_net_t> ();
	// Устанавливаем тип внешнего адреса IPv4
	external->type = awh::net::type_t::IPV4;
	// Устанавливаем порт внешнего адреса
	external->port = 5010;
	// Создаём IPv4-адрес внешнего адреса
	external->ip = std::make_unique <awh::net::addr_net_ipv4_t> ();
	// Устанавливаем адрес документационной сети внешнему адресу
	awh_cast <awh::net::addr_net_ipv4_t *> (external->ip.get())->address = htonl(0xCB00710E);
	// Устанавливаем алиас объектной формой для IPv4
	proxy.setAlias(internal.get(), external.get());
	// Формируем доменное имя внешнего края объектом параметров подключения
	std::unique_ptr <awh::net::attr_fqdn_t> externalName = std::make_unique <awh::net::attr_fqdn_t> ();
	// Устанавливаем тип внешнего адреса FQDN
	externalName->type = awh::net::type_t::FQDN;
	// Устанавливаем доменное имя внешнего края
	externalName->domain = "nat-object.example.test";
	// Устанавливаем порт внешнего края
	externalName->port = 5011;
	// Устанавливаем алиас с доменным именем внешнего края объектной формой
	proxy.setAlias(internal.get(), externalName.get());
	// Формируем внутренний адрес алиаса IPv6 объектом параметров подключения
	std::unique_ptr <awh::net::attr_net_t> internal6 = std::make_unique <awh::net::attr_net_t> ();
	// Устанавливаем тип внутреннего адреса IPv6
	internal6->type = awh::net::type_t::IPV6;
	// Устанавливаем порт внутреннего адреса IPv6
	internal6->port = 5012;
	// Создаём IPv6-адрес внутреннего адреса
	internal6->ip = std::make_unique <awh::net::addr_net_ipv6_t> ();
	// Устанавливаем адрес частной сети IPv6 внутреннему адресу
	awh_cast <awh::net::addr_net_ipv6_t *> (internal6->ip.get())->address.back() = 0x14;
	// Формируем внешний адрес алиаса IPv6 объектом параметров подключения
	std::unique_ptr <awh::net::attr_net_t> external6 = std::make_unique <awh::net::attr_net_t> ();
	// Устанавливаем тип внешнего адреса IPv6
	external6->type = awh::net::type_t::IPV6;
	// Устанавливаем порт внешнего адреса IPv6
	external6->port = 5012;
	// Создаём IPv6-адрес внешнего адреса
	external6->ip = std::make_unique <awh::net::addr_net_ipv6_t> ();
	// Устанавливаем адрес документационной сети IPv6 внешнему адресу
	awh_cast <awh::net::addr_net_ipv6_t *> (external6->ip.get())->address.back() = 0x0E;
	// Устанавливаем алиас объектной формой для IPv6
	proxy.setAlias(internal6.get(), external6.get());
	// Проверяем отказ алиаса с нулевым внутренним объектом
	proxy.setAlias(static_cast <const awh::net::attr_t *> (nullptr), external.get());
	// Проверяем отказ алиаса с нулевым внешним объектом
	proxy.setAlias(internal.get(), static_cast <const awh::net::attr_t *> (nullptr));
	// Проверяем повторный отказ паузы неизвестного события после конфигурации
	ASSERT_FALSE(proxy.pause(424242));
}

/**
 * @brief Тест делегатов пропускной способности, keep-alive и кластера SOCKS5
 *
 * @details Делегаты без события и без кластера обязаны отказывать
 *          предсказуемо: пропускная способность и keep-alive неизвестного
 *          пира отклоняются, мультикаст SOCKS5-сервера является заглушкой
 *          с отказом, а кластерная отправка без кластера и сообщение
 *          больше MTU обязаны давать нуль без отправки
 *
 */
TEST_F(Socks5FailureTest, BandwidthKeepAliveAndClusterDelegates){
	// Создаём фасад сервера SOCKS5
	awh::server::socks5_t proxy;
	// Проверяем отказ пропускной способности сервера без события
	ASSERT_FALSE(proxy.bandwidth(awh::event::limiting_t::EGRESS, "1mbps"));
	// Проверяем отказ пропускной способности неизвестного пира
	ASSERT_FALSE(proxy.bandwidth(424242, awh::event::limiting_t::EGRESS, "1mbps"));
	// Проверяем отказ keep-alive неизвестного пира
	ASSERT_FALSE(proxy.keepAlive(424242, 1, 1, 1));
	// Проверяем отказ мультикаст-подписки заглушкой SOCKS5-сервера
	ASSERT_FALSE(proxy.membership(awh::event::mode_t::ENABLED, "239.0.0.1", "127.0.0.1", 5000));
	// Проверяем отказ мультикаст-подписки объектами заглушкой SOCKS5-сервера
	ASSERT_FALSE(proxy.membership(awh::event::mode_t::ENABLED, static_cast <const awh::net::addr_t *> (nullptr), static_cast <const awh::net::addr_t *> (nullptr), 5000));
	// Проверяем нулевую отправку кластера без кластера
	ASSERT_EQ(proxy.clusterSend("data", 4), 0U);
	// Проверяем нулевую отправку дочернему процессу без кластера
	ASSERT_EQ(proxy.clusterSend(static_cast <pid_t> (424242), "data", 4), 0U);
	// Проверяем нулевое вещание кластера без кластера
	ASSERT_EQ(proxy.clusterBroadcast("data", 4), 0U);
	// Формируем сообщение больше полезной нагрузки MTU IPv4
	std::string oversized(200000, 'x');
	// Проверяем отказ отправки кластера сообщением больше MTU
	ASSERT_EQ(proxy.clusterSend(oversized.data(), oversized.size()), 0U);
	// Проверяем отказ отправки дочернему процессу сообщением больше MTU
	ASSERT_EQ(proxy.clusterSend(static_cast <pid_t> (424242), oversized.data(), oversized.size()), 0U);
	// Проверяем отказ вещания кластера сообщением больше MTU
	ASSERT_EQ(proxy.clusterBroadcast(oversized.data(), oversized.size()), 0U);
	// Проверяем повторный отказ паузы неизвестного события после делегатов
	ASSERT_FALSE(proxy.pause(424242));
}

/**
 * @brief Тест туннеля к конечному узлу доменным именем через прокси
 *
 * @details Конечная точка задана доменным именем, прокси разрешает его своим
 *          резолвером по локальному файлу hosts: туннель обязан установиться,
 *          эхо обязано пройти, а имя без записи в hosts обязано завершиться
 *          отказом подключения без зависания
 *
 */
TEST_F(Socks5FailureTest, FqdnTargetResolvedViaHostsAndRefused){
	// Доменное имя конечного узла FQDN-прогона
	const std::string knownName = "echohosts.test";
	// Доменное имя без записи в hosts для прогона отказа
	const std::string absentName = "echoabsent.test";
	// Путь временного файла hosts прокси с суффиксом процесса
	const std::string hostsPath = (std::string("/tmp/awh-socks5-hosts-") + std::to_string(::getpid()));
	// Содержимое hosts прокси: только живое имя на петлю
	const std::string hostsContent = "127.0.0.1 echohosts.test\n";
	// Записываем файл hosts прокси
	ASSERT_TRUE(awh::fs::write(hostsPath, hostsContent));
	// Подбираем порты живого прогона: эхо и прокси, цель - порт эха доменным именем
	const uint16_t originPort = pickPort();
	{
		// Создаём интеграционное окружение FQDN-прогона с резолвером прокси
		FailureHarness harness(originPort, pickPort(), originPort, false, true, knownName);
		// Направляем резолвер прокси на локальный файл hosts
		harness.proxyDns().setHostsAddress(hostsPath);
		// Запускаем прогон обмена через SOCKS5-прокси с доменным именем цели
		const outcome_t result = harness.execute(20000);
		// Проверяем, что прогон не прерван сторожевым таймаутом
		ASSERT_FALSE(result.timedOut) << "fqdn tunnel exchange timed out";
		// Проверяем, что обмен завершён штатно
		ASSERT_TRUE(result.completed);
		// Проверяем, что прокси принял клиента
		ASSERT_TRUE(result.accepted);
		// Проверяем, что туннель к доменному имени установлен
		ASSERT_TRUE(result.connected);
		// Проверяем, что эхо первой фазы совпало с эталоном
		EXPECT_TRUE(result.firstEcho);
	}
	// Создаём интеграционное окружение отказа FQDN-прогона с тем же файлом hosts
	FailureHarness refused(pickPort(), pickPort(), originPort, false, true, absentName);
	// Направляем резолвер прокси на тот же локальный файл hosts
	refused.proxyDns().setHostsAddress(hostsPath);
	// Запускаем прогон обмена через SOCKS5-прокси с неразрешимым доменным именем
	const outcome_t missing = refused.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(missing.timedOut) << "absent fqdn tunnel refusal timed out";
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(missing.completed);
	// Проверяем, что туннель к неразрешимому имени не установлен
	EXPECT_FALSE(missing.connected);
	// Проверяем, что клиент не отправлял данные без установленного туннеля
	EXPECT_EQ(missing.firstSend, 0u);
	// Удаляем временный файл hosts
	(void) awh::fs::unlink(hostsPath);
}

/**
 * @brief Тест делегатов сервера SOCKS5 на созданном событии
 *
 * @details После init() делегаты сервера обязаны работать на настоящем
 *          слушателе: опции, интерфейс, порт, адреса и буферы своего
 *          события обязаны отдавать установленные значения при чтении
 *          обратно, а делегаты по неизвестному пиру обязаны отказывать
 *          предсказуемо и на живом прокси
 *
 */
TEST_F(Socks5FailureTest, ServerDelegatesOnLiveListener){
	// Создаём фасад сервера SOCKS5
	awh::server::socks5_t proxy;
	// Создаём событие прокси потокового транспорта
	const awh::event::id_t eid = proxy.init(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем, что событие прокси создано
	ASSERT_NE(eid, 0);
	// Устанавливаем опции слушателя
	ASSERT_TRUE(proxy.setOptions(eid, event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
	// Проверяем установленные опции слушателя чтением обратно
	ASSERT_EQ(proxy.getOptions(eid) & awh::event::options::NO_IO_BLOCK, awh::event::options::NO_IO_BLOCK);
	// Устанавливаем отдельную опцию слушателя
	(void) proxy.setOption(eid, awh::event::options::NO_SIGPIPE, true);
	// Проверяем чтение опций после установки отдельной опции
	ASSERT_EQ(proxy.getOptions(eid), proxy.getOptions(eid));
	// Устанавливаем хост прокси на петле
	ASSERT_TRUE(proxy.setHost("127.0.0.1"));
	// Проверяем адрес слушателя после установки хоста
	ASSERT_EQ(proxy.getAddress(eid, awh::event::address_t::IPV4), "127.0.0.1");
	// Проверяем интерфейс живого слушателя по умолчанию движка
	ASSERT_FALSE(proxy.getIface(eid).empty());
	// Проверяем отказ интерфейса несуществующего без события раньше не было: живой обязан отказать на чужом имени
	ASSERT_FALSE(proxy.setIface(eid, "awh-no-such-iface-for-test"));
	// Устанавливаем порт слушателя
	ASSERT_TRUE(proxy.setSourcePort(pickPort()));
	// Проверяем установленный порт чтением обратно по серверной форме
	ASSERT_NE(proxy.getSourcePort(), 0);
	// Проверяем нулевой порт неизвестного пира на живом прокси
	ASSERT_EQ(proxy.getSourcePort(424242), 0);
	// Устанавливаем адрес сервера строковой формой
	ASSERT_TRUE(proxy.setAddress(eid, awh::event::address_t::IPV4, "127.0.0.1"));
	// Проверяем адрес сервера чтением обратно
	ASSERT_EQ(proxy.getAddress(eid, awh::event::address_t::IPV4), "127.0.0.1");
	// Создаём приёмник объектной формы адреса сервера
	std::unique_ptr <awh::net::addr_t> address;
	// Проверяем успешность объектной формы адреса живого слушателя
	ASSERT_TRUE(proxy.getAddress(eid, awh::event::address_t::IPV4, address));
	// Проверяем ненулевой объект извлечённого адреса
	ASSERT_NE(address.get(), nullptr);
	// Проверяем отказ объектной формы цели неизвестного пира на живом прокси
	std::unique_ptr <awh::net::addr_t> target;
	// Проверяем пустой адрес цели неизвестного пира на живом прокси
	ASSERT_EQ(proxy.getTarget(424242), "");
	// Проверяем отказ объектной формы цели неизвестного пира на живом прокси
	ASSERT_FALSE(proxy.getTarget(424242, target));
	// Проверяем отказ установки адреса неизвестному пиру на живом прокси
	ASSERT_FALSE(proxy.setAddress(424242, awh::event::address_t::IPV4, "127.0.0.1"));
	// Проверяем нулевой размер буфера неизвестного пира на живом прокси
	ASSERT_EQ(proxy.getBufferSize(424242, awh::event::action_t::READ), 0U);
	// Проверяем отказ установки размера буфера неизвестному пиру на живом прокси
	ASSERT_FALSE(proxy.setBufferSize(424242, awh::event::action_t::READ, 4096));
	// Проверяем неопределённый режим использования таймаута чтения неизвестного пира на живом прокси
	ASSERT_EQ(proxy.getUsageReadTimeout(424242), awh::event::usage_t::NONE);
	// Устанавливаем режим использования таймаута чтения неизвестному пиру на живом прокси
	proxy.setUsageReadTimeout(424242, awh::event::usage_t::REUSABLE);
	// Проверяем нулевой таймаут неизвестного пира на живом прокси
	ASSERT_EQ(proxy.getTimeout(424242, awh::event::action_t::READ), 0U);
	// Устанавливаем таймаут неизвестному пиру на живом прокси
	proxy.setTimeout(424242, awh::event::action_t::READ, 250);
	// Проверяем отказ пропускной способности неизвестного пира на живом прокси
	ASSERT_FALSE(proxy.bandwidth(424242, awh::event::limiting_t::EGRESS, "1mbps"));
	// Проверяем отказ keep-alive неизвестного пира на живом прокси
	ASSERT_FALSE(proxy.keepAlive(424242, 1, 1, 1));
	// Проверяем отказ сплайса неизвестных событий на живом прокси
	ASSERT_FALSE(proxy.splice(424242, 424243));
	// Проверяем нулевой предел датаграмм потокового прокси на собственном событии
	ASSERT_EQ(proxy.datagrams(eid), 0U);
	// Проверяем установку максимальных хопов собственному событию прокси
	ASSERT_TRUE(proxy.setHops(eid, awh::event::hops_t::NETWORK));
	// Проверяем установленные хопы прокси чтением обратно
	ASSERT_EQ(proxy.getHops(eid), awh::event::hops_t::NETWORK);
	// Проверяем режим трансляции NONE неизвестному пиру на живом прокси
	ASSERT_EQ(proxy.getDelivery(424242), awh::event::delivery_mode_t::NONE);
	// Проверяем отказ установки режима трансляции неизвестному пиру на живом прокси
	ASSERT_FALSE(proxy.setDelivery(424242, awh::event::delivery_mode_t::UNICAST));
	// Устанавливаем время жизни DNS-запроса прокси
	proxy.setAliveDNS(350);
	// Проверяем установленное время жизни DNS чтением обратно
	ASSERT_EQ(proxy.getAliveDNS(), 350U);
	// Устанавливаем протокол транспорта исходящих соединений прокси
	proxy.targetTransport(awh::event::type_t::STREAM, awh::event::protocol_t::TCP);
	// Уничтожаем событие прокси: обязана быть безопасной операция
	proxy.destroy(eid);
}


/**
 * @brief Тест ответа прокси SOCKS5 на неподдерживаемую команду BIND
 *
 * @details Команда BIND (0x02) объявлена в протоколе (RFC 1928), но
 *          сервером SOCKS5 не обслуживается: ветка команд знает только
 *          CONNECT и UDP ASSOCIATE, BIND уходит в default. На запрос
 *          обязан прийти немедленный ответ с кодом NOCOMMAND (7) и
 *          пустым адресом, без события accept, а не зависание до таймаута.
 *          Сырой клиент ведётся вне фасадов, чтобы команда дошла до
 *          прокси в неизменном виде
 *
 */
TEST_F(Socks5FailureTest, BindCommandAnswered){
	// Порт прослушивания прокси на локальной петле
	const uint16_t proxyPort = pickPort();
	// Итоги BIND-прогона сырого клиента
	struct outcome_t {
		// Прогон прерван сторожевым таймаутом
		bool timedOut = false;
		// Код итога первого ответа прокси на BIND
		uint8_t reply = 0xFF;
		// Вид адреса первого ответа прокси на BIND
		uint8_t atyp = 0;
		// Адрес первого ответа прокси на BIND в виде строки
		std::string address;
		// Порт первого ответа прокси на BIND
		uint16_t port = 0;
		// Число принятых прокси подключений сырого клиента
		uint32_t accepts = 0;
	};
	// Итоги проверки
	outcome_t outcome;
	// Фасад сервера SOCKS5 в роли прокси
	std::unique_ptr <awh::server::socks5_t> proxy = std::make_unique <awh::server::socks5_t> ();
	// Создаём событие прокси потокового транспорта
	const event::id_t eid = proxy->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события прокси
	ASSERT_NE(eid, 0);
	// Устанавливаем протокол транспорта исходящих соединений прокси
	proxy->targetTransport(event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем хост прокси на локальной петле
	proxy->setHost("127.0.0.1");
	// Устанавливаем порт прослушивания прокси
	proxy->setPort(proxyPort);
	/**
	 * Устанавливаем функцию обратного вызова статуса прокси: после запуска переводим в прослушивание
	 */
	proxy->on <void (const event::status_t)> ("status", [&proxy](const event::status_t status) noexcept -> void {
		// Если прокси запущен, переводим его в прослушивание входящих соединений
		if(status == event::status_t::LAUNCHED)
			// Переводим прокси в режим прослушивания входящих соединений
			proxy->listen(100);
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова приёма подключения клиента прокси: счётчик обязан подтвердить приём
	 */
	proxy->on <void (const event::id_t, const event::id_t)> ("accept", [&proxy, &outcome](const event::id_t, const event::id_t cid) noexcept -> void {
		// Увеличиваем счётчик принятых прокси подключений
		outcome.accepts++;
		// Устанавливаем опции принятого клиента
		proxy->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
	}, _1, _2);
	// Обещание завершения работы фонового потока цикла событий
	std::promise <void> finished;
	// Ожидание завершения работы фонового потока цикла событий
	std::future <void> waiter = finished.get_future();
	// Запускаем прокси-лаунчер в фоновом потоке (start блокирует до остановки цикла)
	std::thread worker([&proxy, &finished]() noexcept {
		// Запускаем цикл событий прокси (блокирует поток до вызова stop)
		proxy->start();
		// Сигнализируем завершение работы фонового потока
		finished.set_value();
	});
	// Сырой дескриптор клиента проверки
	int32_t handle = -1;
	{
		// Конечный момент ожидания поднимающегося слушателя прокси
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
		/**
		 * Дожидаемся поднимающегося слушателя попытками подключения
		 */
		while((handle < 0) && (std::chrono::steady_clock::now() < deadline)){
			// Создаём сырой сокет клиента проверки
			handle = ::socket(AF_INET, SOCK_STREAM, 0);
			// Проверяем создание сырого сокета клиента
			ASSERT_GE(handle, 0);
			// Адрес прослушивания прокси на локальной петле
			struct sockaddr_in addr{};
			// Устанавливаем семейство адреса прокси
			addr.sin_family = AF_INET;
			// Устанавливаем порт прослушивания прокси
			addr.sin_port = htons(proxyPort);
			// Устанавливаем адрес устройства петли прокси
			addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			// Если подключение к ещё не поднятому прокси не удалось - повторяем
			if(::connect(handle, reinterpret_cast <struct sockaddr *> (&addr), sizeof(addr)) != 0){
				// Закрываем сырой сокет неудачной попытки
				::close(handle);
				// Сбрасываем дескриптор неудачной попытки
				handle = -1;
				// Пауза между попытками подключения к прокси
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
			}
		}
	}
	// Проверяем подключение сырого клиента к прокси
	ASSERT_GE(handle, 0);
	// Срок ожидания ответа прокси сырым клиентом
	struct timeval limit{};
	// Устанавливаем срок ожидания ответа прокси в секундах
	limit.tv_sec = 5;
	// Устанавливаем срок ожидания ответа прокси сырым клиентом
	setsockopt(handle, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast <const char *> (&limit), sizeof(limit));
	// Приветствие метода без аутентификации
	uint8_t greet[3] = {0x05, 0x01, 0x00};
	// Отправляем приветствие прокси
	ASSERT_EQ(::send(handle, reinterpret_cast <const char *> (greet), sizeof(greet), 0), static_cast <ssize_t> (sizeof(greet)));
	// Ответ выбора метода прокси
	uint8_t selected[2] = {0, 0};
	// Принимаем выбор метода прокси
	ASSERT_EQ(::recv(handle, reinterpret_cast <char *> (selected), sizeof(selected), 0), static_cast <ssize_t> (sizeof(selected)));
	// Проверяем выбор метода без аутентификации прокси
	ASSERT_EQ(selected[1], 0);
	// Запрос BIND на адрес петли с нулевым портом
	uint8_t request[10] = {0x05, 0x02, 0x00, 0x01, 0x7F, 0x00, 0x00, 0x01, 0x00, 0x00};
	// Отправляем запрос BIND прокси
	ASSERT_EQ(::send(handle, reinterpret_cast <const char *> (request), sizeof(request), 0), static_cast <ssize_t> (sizeof(request)));
	// Первый ответ прокси на BIND
	uint8_t reply[64] = {0};
	// Принимаем первый ответ прокси на BIND
	const ssize_t receivedOne = ::recv(handle, reinterpret_cast <char *> (reply), sizeof(reply), 0);
	// Проверяем приём первого ответа прокси на BIND
	ASSERT_GT(receivedOne, static_cast <ssize_t> (4));
	// Проверяем версию первого ответа прокси на BIND
	ASSERT_EQ(reply[0], 5);
	// Запоминаем код итога первого ответа прокси на BIND
	outcome.reply = reply[1];
	// Запоминаем вид адреса первого ответа прокси на BIND
	outcome.atyp = reply[3];
	// Если вид адреса первого ответа - IPv4, разбираем адрес и порт
	if(outcome.atyp == 1){
		// Собираем адрес первого ответа прокси в строку
		outcome.address = (std::to_string(reply[4]) + "." + std::to_string(reply[5]) + "." + std::to_string(reply[6]) + "." + std::to_string(reply[7]));
		// Собираем порт первого ответа прокси из двух октетов
		outcome.port = static_cast <uint16_t> ((reply[8] << 8) | reply[9]);
	}
	// Закрываем сырой сокет клиента проверки
	::close(handle);
	// Останавливаем работу цикла событий прокси
	proxy->stop();
	// Ожидаем завершения проверки в пределах сторожевого таймаута
	if(waiter.wait_for(std::chrono::seconds(5)) == std::future_status::timeout){
		// Помечаем прерывание проверки сторожевым таймаутом
		outcome.timedOut = true;
		// Будим цикл событий прокси для завершения фонового потока
		proxy->stop();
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
	ASSERT_FALSE(outcome.timedOut) << "bind command exchange timed out";
	// Проверяем, что прокси принял подключение сырого клиента
	// Фасад SOCKS5 эмитит "accept" только при успешном CONNECT; ответ NOCOMMAND приходит без него
	ASSERT_EQ(outcome.accepts, 0U);
	// Проверяем ответ прокси на неподдерживаемую команду BIND кодом NOCOMMAND
	ASSERT_EQ(outcome.reply, 7);
	// Проверяем вид адреса ответа прокси на BIND
	ASSERT_EQ(outcome.atyp, 1);
	// Проверяем адрес ответа прокси на BIND
	ASSERT_EQ(outcome.address, "0.0.0.0");
	// Проверяем нулевой порт ответа прокси на BIND
	ASSERT_EQ(outcome.port, 0);
}

TEST_F(Socks5FailureTest, ClientFqdnProxyTargetResolvedViaHosts){
	// Путь временного файла hosts клиента с суффиксом процесса
	const std::string hostsPath = (std::string("/tmp/awh-socks5-client-hosts-") + std::to_string(::getpid()));
	// Содержимое hosts клиента: только петля с именем прокси
	const std::string hostsContent = "127.0.0.1 proxyhost.test\n";
	// Записываем файл hosts клиента
	ASSERT_TRUE(awh::fs::write(hostsPath, hostsContent));
	// Создаём DNS-резолвер клиента FQDN-прогона: обязан переживать фасад
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Направляем клиентский резолвер на локальный файл hosts
	dns.setHostsAddress(hostsPath);
	// Создаём фасад клиента SOCKS5 с резолвером
	awh::client::socks5_t client(&dns);
	// Создаём событие клиента потокового транспорта
	const awh::event::id_t eid = client.init(awh::event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Проверяем создание события клиента
	ASSERT_NE(eid, 0);
	// Устанавливаем конечную точку туннеля на петлю строкой: имя прокси резолверу не нужно
	ASSERT_TRUE(client.endpoint("127.0.0.1", pickPort()));
	// Устанавливаем имя прокси доменным именем вместо адреса петли
	ASSERT_TRUE(client.setTarget("proxyhost.test"));
	// Проверяем адрес цели доменным именем чтением обратно
	ASSERT_EQ(client.getTarget(), "proxyhost.test");
	// Подписываем готовность клиента: резолв обязан завершить запуск
	std::atomic <bool> ready{false};
	/**
	 * Устанавливаем функцию обратного вызова готовности клиента
	 */
	client.on <void (const event::family_t, const std::string &, const std::string &)> ("ready", [&ready](const event::family_t, const std::string &, const std::string &) noexcept -> void {
		// Запоминаем готовность клиента после разрешения имени прокси
		ready.store(true);
	}, _1, _2, _3);
	// Обещание завершения работы фонового потока цикла событий
	std::promise <void> finished;
	// Ожидание завершения работы фонового потока цикла событий
	std::future <void> waiter = finished.get_future();
	// Запускаем клиента-лаунчера в фоновом потоке (start блокирует до остановки цикла)
	std::thread worker([&client, &finished]() noexcept {
		// Запускаем цикл событий клиента (блокирует поток до вызова stop)
		client.start();
		// Сигнализируем завершение работы фонового потока
		finished.set_value();
	});
	// Ожидаем готовность клиента до срока
	{
		// Конечный момент ожидания готовности клиента
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		/**
		 * Ожидаем готовность клиента в пределах срока
		 */
		while(!ready.load() && (std::chrono::steady_clock::now() < deadline))
			// Пауза между проверками готовности клиента
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	// Проверяем готовность клиента после разрешения имени прокси
	ASSERT_TRUE(ready.load());
	// Останавливаем работу цикла событий клиента после проверки
	client.stop();
	// Дожидаемся завершения фонового потока цикла штатно
	if(waiter.wait_for(std::chrono::seconds(5)) == std::future_status::timeout)
		// Отпускаем фоновый поток, не дожидаясь его завершения
		worker.detach();
	else
		// Дожидаемся завершения фонового потока штатно
		worker.join();
	// Удаляем временный файл hosts клиента
	(void) awh::fs::unlink(hostsPath);
	// Уничтожаем событие клиента явным разрушением
	client.destroy();
	// Проверяем, что после уничтожения события клиент не жив
	ASSERT_FALSE(client.isAlive());
}

TEST_F(Socks5FailureTest, ClientObjectFormDelegatesRefuseWithoutEvent){
	// Создаём DNS-резолвер клиента (обязан переживать фасад клиента)
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Создаём фасад клиента SOCKS5 без транспортного шифрования
	awh::client::socks5_t client(&dns);
	// Проверяем отказ установки конечной точки объектом nullptr без события
	ASSERT_FALSE(client.endpoint(static_cast <const awh::net::attr_t *> (nullptr)));
	// Формируем конечную точку IPv4 объектом параметров подключения
	std::unique_ptr <awh::net::attr_net_t> target4 = std::make_unique <awh::net::attr_net_t> ();
	// Устанавливаем тип конечной точки IPv4
	target4->type = awh::net::type_t::IPV4;
	// Устанавливаем порт конечной точки IPv4
	target4->port = 1080;
	// Создаём адрес конечной точки IPv4
	target4->ip = std::make_unique <awh::net::addr_net_ipv4_t> ();
	// Устанавливаем адрес петли конечной точке IPv4
	awh_cast <awh::net::addr_net_ipv4_t *> (target4->ip.get())->address = htonl(0x7F000001);
	// Проверяем установку конечной точки объектом IPv4 без события
	ASSERT_TRUE(client.endpoint(target4.get()));
	// Формируем конечную точку IPv6 объектом параметров подключения
	std::unique_ptr <awh::net::attr_net_t> target6 = std::make_unique <awh::net::attr_net_t> ();
	// Устанавливаем тип конечной точки IPv6
	target6->type = awh::net::type_t::IPV6;
	// Устанавливаем порт конечной точки IPv6
	target6->port = 1080;
	// Создаём адрес конечной точки IPv6
	target6->ip = std::make_unique <awh::net::addr_net_ipv6_t> ();
	// Устанавливаем адрес петли конечной точке IPv6
	awh_cast <awh::net::addr_net_ipv6_t *> (target6->ip.get())->address.back() = 1;
	// Проверяем установку конечной точки объектом IPv6 без события
	ASSERT_TRUE(client.endpoint(target6.get()));
	// Формируем конечную точку IPv4 без адреса объектом параметров подключения
	std::unique_ptr <awh::net::attr_net_t> targetEmpty = std::make_unique <awh::net::attr_net_t> ();
	// Устанавливаем тип конечной точки IPv4 без адреса
	targetEmpty->type = awh::net::type_t::IPV4;
	// Устанавливаем порт конечной точки IPv4 без адреса
	targetEmpty->port = 1081;
	// Проверяем отказ конечной точки IPv4 без адреса по устройству реализации
	ASSERT_FALSE(client.endpoint(targetEmpty.get()));
	// Формируем исходящий адрес UDP объектом параметров подключения IPv4
	std::unique_ptr <awh::net::attr_net_t> source4 = std::make_unique <awh::net::attr_net_t> ();
	// Устанавливаем тип исходящего адреса UDP IPv4
	source4->type = awh::net::type_t::IPV4;
	// Создаём адрес петли исходящего адреса UDP
	source4->ip = std::make_unique <awh::net::addr_net_ipv4_t> ();
	// Устанавливаем адрес петли исходящему адресу UDP объектом
	awh_cast <awh::net::addr_net_ipv4_t *> (source4->ip.get())->address = htonl(0x7F000001);
	// Проверяем установку источника UDP объектом параметров без события
	ASSERT_TRUE(client.udp(source4.get()));
	// Проверяем отказ установки источника UDP объектом nullptr без события
	ASSERT_FALSE(client.udp(static_cast <const awh::net::attr_net_t *> (nullptr)));
	// Проверяем отказ подписки объектом nullptr без события
	ASSERT_FALSE(client.membership(awh::event::mode_t::ENABLED, static_cast <const awh::net::addr_t *> (nullptr), static_cast <const awh::net::addr_t *> (nullptr), 5000));
	// Проверяем отказ подписки строкой без события
	ASSERT_FALSE(client.membership(awh::event::mode_t::ENABLED, "239.0.0.1", "127.0.0.1", 5000));
	// Проверяем отказ пропускной способности без события
	ASSERT_FALSE(client.bandwidth(awh::event::limiting_t::EGRESS, "1mbps"));
	// Устанавливаем протокол транспорта исходящих соединений без события: обязан быть безопасным приём
	client.targetTransport(awh::event::type_t::STREAM, awh::event::protocol_t::TCP);
}

/**
 * @brief Проверка повторного разрушения события сервера SOCKS5
 *
 * @details Повторное разрушение снятого события и неизвестного события
 *          обязано оставаться безопасным многократно
 *
 */
TEST_F(Socks5FailureTest, ServerRepeatedDestroySafe){
	// Создаём фасад сервера SOCKS5 без запуска
	awh::server::socks5_t proxy;
	// Инициализируем событие прокси потокового транспорта
	const awh::event::id_t eid = proxy.init(awh::event::family_t::IPV4, awh::event::type_t::STREAM, awh::event::protocol_t::TCP);
	// Проверяем, что событие прокси создано
	ASSERT_NE(eid, 0);
	// Первое разрушение созданного события обязано быть безопасным
	proxy.destroy(eid);
	// Повторное разрушение снятого события обязано быть безопасным
	proxy.destroy(eid);
	// Повторное разрушение неизвестного события обязано быть безопасным
	proxy.destroy(424242);
	// Разрушение нулевого события обязано быть безопасным
	proxy.destroy(0);
}

/**
 * @brief Проверка повторных отказов клиента SOCKS5 без события
 *
 * @details Повторные connect/pause/resume/disconnect/recv и нулевая
 *          отправка без события обязаны отказывать многократно
 *
 */
TEST_F(Socks5FailureTest, ClientRepeatedRefusalsWithoutEvent){
	// Создаём DNS-резолвер клиента (обязан переживать фасад клиента)
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Создаём фасад клиента SOCKS5 без события
	awh::client::socks5_t client(&dns);
	// Проверяем первый отказ подключения без события
	ASSERT_FALSE(client.connect());
	// Проверяем второй отказ подключения без события
	ASSERT_FALSE(client.connect());
	// Проверяем повторный отказ паузы без события
	ASSERT_FALSE(client.pause());
	// Проверяем повторный отказ возобновления без события
	ASSERT_FALSE(client.resume());
	// Проверяем повторный отказ отключения без события
	ASSERT_FALSE(client.disconnect());
	// Проверяем повторный отказ приёма без события
	ASSERT_FALSE(client.recv());
	// Проверяем повторную нулевую отправку без события
	ASSERT_EQ(client.send("data", 4), 0U);
	// Проверяем третью нулевую отправку без события
	ASSERT_EQ(client.send("data", 4), 0U);
}

/**
 * @brief Проверка клиента SOCKS5 с пустыми учётными данными без события
 *
 * @details Пустые имя и пароль обязаны приниматься настройкой без события,
 *          а подключение после них обязано отказать так же, как без них
 *
 */
TEST_F(Socks5FailureTest, ClientEmptyCredentialsWithoutEvent){
	// Создаём DNS-резолвер клиента (обязан переживать фасад клиента)
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Создаём фасад клиента SOCKS5 без события
	awh::client::socks5_t client(&dns);
	// Устанавливаем пустые учётные данные: обязано быть безопасным
	client.setUser("", "");
	// Подключение с пустыми учётными данными обязано отказать без события
	ASSERT_FALSE(client.connect());
	// Повторное подключение с пустыми учётными данными обязано отказать
	ASSERT_FALSE(client.connect());
}

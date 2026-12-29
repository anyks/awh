/**
 * @file server_tunnel_tls.cpp
 * @date 2026-11-28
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
 * @brief Интеграционный тест фасада сервера HTTP-прокси — проверка сквозного TLS
 *        к конечному узлу сквозь туннель CONNECT по реальным TCP-сокетам в одном
 *        процессе (loopback): клиент HTTP-прокси подключается через открытый
 *        серверный фасад HTTP-прокси к тестовому серверу-эхо поверх TLS
 *
 * @details Проверяется классический обмен HTTPS через прокси: запрос CONNECT
 *          открытым текстом, установка туннеля, рукопожатие TLS клиента к
 *          конечному узлу сквозь туннель и побайтовое эхо прикладных данных.
 *          Сам прокси TLS не терминирует и лишь пересылает байты туннеля —
 *          топология повторяет проверку TunnelOverSocks5Tls фасада SOCKS5.
 *          Транспортный уровень к цели ставится методом targetTLS() клиента
 *
 * @note База событий едина на весь процесс: цикл событий запускает и блокирует
 *       ровно один юнит-лаунчер. Поэтому сервер-эхо поднимается лаунчером в
 *       фоновом потоке, прокси стартует из статус-коллбэка сервера-эхо, а клиент
 *       стартует из статус-коллбэка прокси (всё тот же поток цикла). Тестовый
 *       поток лишь ожидает завершения обмена и по сторожевому таймауту будит
 *       цикл вызовом stop()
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
#include <cstdio>
#include <cstdlib>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

/**
 * Подключаем заголовочные файлы тестового фреймворка
 */
#include <gtest/gtest.h>

/**
 * Подключаем заголовочный файл подбора свободного порта прослушивания
 */
#include "port.hpp"

/**
 * Подключаем заголовочный файл самоподписанного сертификата тестового узла
 */
#include "../../../cert.hpp"

/**
 * Подключаем общие средства тестового окружения транспортной безопасности TLS
 */
#include "security.hpp"

/**
 * Подключаем заголовочные файлы фасадов клиента HTTP-прокси, сервера HTTP-прокси и сервера
 */
#include "../../../../include/client/http/proxy.hpp"
#include "../../../../include/server/http/proxy.hpp"
#include "../../../../include/server/server.hpp"
#include "../../../../include/unit/dns/dns.hpp"
#include "../../../../include/sys/log.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем пространство имён заполнителей связывания функций
 */
using namespace std::placeholders;

/**
 * @brief Внутренние средства интеграционного окружения сквозного TLS через HTTP-прокси
 *
 */
namespace {
	/**
	 * @brief Структура итогов прогона обмена сквозь туннель HTTP-прокси
	 *
	 */
	struct result_t {
		// Клиент установил туннель через прокси и рукопожатие TLS к цели
		bool connected = false;
		// Обмен завершён штатно (не по сторожевому таймауту)
		bool completed = false;
		// Прогон прерван сторожевым таймаутом
		bool timedOut = false;
		// Цикл событий не откликнулся на остановку и был оставлен работать
		bool unstoppable = false;
		// Транспортный уровень TLS к цели принят клиентом
		bool targetSet = false;
		// Принятое клиентом побайтово совпало с эталоном
		bool matched = false;
		// Возвращённое клиентским send() число октетов
		size_t sendReturn = 0;
		// Накопленное клиентом принятое
		std::string received;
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
	static std::vector <std::tuple <std::unique_ptr <awh::server_t>, std::unique_ptr <awh::server::http_proxy_t>, std::unique_ptr <awh::client::http_proxy_t>>> & abandoned() noexcept {
		// Хранилище фасадов, оставленных работать до конца работы процесса
		static std::vector <std::tuple <std::unique_ptr <awh::server_t>, std::unique_ptr <awh::server::http_proxy_t>, std::unique_ptr <awh::client::http_proxy_t>>> result;
		// Выводим хранилище фасадов
		return result;
	}
	/**
	 * @brief Класс интеграционного окружения сквозного TLS через HTTP-прокси (loopback клиент ↔ прокси ↔ эхо)
	 *
	 */
	class Harness {
		private:
			// Тестовое окружение транспортной безопасности
			Security * _security;
		private:
			// Итоги прогона
			result_t _result;
		private:
			// Порт прослушивания сервера-эхо на локальной петле
			uint16_t _originPort;
			// Порт прослушивания HTTP-прокси на локальной петле
			uint16_t _proxyPort;
		private:
			// Объект DNS-резолвера клиента (обязан переживать фасад клиента)
			awh::unit::dns_t _dns;
		private:
			// Фасад сервера-эхо в роли конечного узла туннеля (терминирует TLS)
			std::unique_ptr <awh::server_t> _origin;
			// Фасад сервера HTTP-прокси в роли прокси (открытый, без терминации TLS)
			std::unique_ptr <awh::server::http_proxy_t> _proxy;
			// Фасад клиента HTTP-прокси
			std::unique_ptr <awh::client::http_proxy_t> _client;
		private:
			// Опознаватель транспортного уровня TLS к цели, заведённого прогоном
			tls::coder::id_t _ctl;
		private:
			// Отправленный клиентом запрос (эталон эха сквозь туннель)
			std::string _payload;
			// Ожидаемое принятое клиентом (эхо запроса)
			std::string _expected;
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
					// Останавливаем событие сервера HTTP-прокси в роли прокси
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
			 * @brief Метод обработки принятых сервером-эхо расшифрованных данных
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
			 * @brief Метод обработки изменения статуса сервера HTTP-прокси в роли прокси
			 *
			 * @param status новый статус сервера
			 *
			 */
			void proxyStatus(const event::status_t status) noexcept {
				// Если прокси перешёл в рабочее состояние
				if(status == event::status_t::LAUNCHED){
					// Переводим прокси в режим прослушивания входящих соединений
					this->_proxy->listen(100);
					// Поднимаем клиента: его статус-коллбэк инициирует подключение
					this->_client->start();
				}
			}
			/**
			 * @brief Метод обработки приёма подключения клиента прокси
			 *
			 * @param cid идентификатор принятого клиента
			 *
			 */
			void proxyAccept(const event::id_t, const event::id_t cid) noexcept {
				// Устанавливаем опции принятого клиента
				this->_proxy->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
			}
		private:
			/**
			 * @brief Метод обработки изменения статуса клиента
			 *
			 * @param status новый статус клиента
			 *
			 */
			void clientStatus(const event::status_t status) noexcept {
				// Если клиент перешёл в рабочее состояние - подключаемся к прокси
				if(status == event::status_t::LAUNCHED)
					// Подключаем клиента к прокси на локальной петле
					this->_client->connect();
			}
			/**
			 * @brief Метод обработки установки туннеля клиентом через прокси
			 *
			 * @param ok результат установки туннеля и рукопожатия TLS к цели
			 *
			 */
			void clientConnect(const bool ok) noexcept {
				// Запоминаем результат установки туннеля и рукопожатия TLS к цели
				this->_result.connected = ok;
				// Если туннель через прокси не установлен
				if(!ok){
					// Завершаем обмен и останавливаем цикл событий
					this->finish();
					// Выходим из метода
					return;
				}
				// Отправляем запрос пользователя сквозь туннель
				this->_result.sendReturn = this->_client->send(this->_payload.data(), this->_payload.size());
			}
			/**
			 * @brief Метод обработки принятого клиентом расшифрованного ответа
			 *
			 * @param buffer буфер принятых данных
			 * @param size   размер принятых данных
			 *
			 */
			void clientRead(const uint8_t * buffer, const size_t size) noexcept {
				// Накапливаем принятое клиентом
				this->_result.received.append(reinterpret_cast <const char *> (buffer), size);
				// Если клиент принял всё ожидаемое целиком
				if(this->_result.received.size() >= this->_expected.size()){
					// Запоминаем совпадение принятого клиентом с эталоном
					this->_result.matched = (this->_result.received == this->_expected);
					// Завершаем обмен и останавливаем цикл событий
					this->finish();
				}
			}
		public:
			/**
			 * @brief Метод выполнения прогона обмена сквозь туннель HTTP-прокси
			 *
			 * @param timeout сторожевой таймаут прогона в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t execute(const uint32_t timeout) noexcept {
				// Создаём фасад сервера-эхо на серверном шаблоне контекста безопасности
				this->_origin = std::make_unique <awh::server_t> (this->_security->server());
				// Создаём событие сервера-эхо потокового транспорта поверх TCP
				this->_origin->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем хост сервера-эхо на локальной петле
				this->_origin->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания сервера-эхо
				this->_origin->setPort(this->_originPort);
				// Регистрируем коллбэк изменения статуса сервера-эхо
				this->_origin->on <void (const event::status_t)> ("status", &Harness::originStatus, this, _1);
				// Регистрируем коллбэк приёма подключения клиента сервером-эхо
				this->_origin->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", &Harness::originAccept, this, _1, _2, _3);
				// Регистрируем коллбэк принятых сервером-эхо расшифрованных данных
				this->_origin->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", &Harness::originRead, this, _1, _2, _3, _4);
				/**
				 * Создаём фасад сервера HTTP-прокси без TLS-контекста и без DNS-резолвера:
				 * прокси лишь пересылает байты туннеля, а конечный узел задан IP-литералом
				 * локальной петли, и разрешение имён прокси не нужно
				 */
				this->_proxy = std::make_unique <awh::server::http_proxy_t> ();
				// Создаём событие прокси потокового транспорта поверх TCP
				this->_proxy->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем хост прокси на локальной петле
				this->_proxy->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания прокси
				this->_proxy->setPort(this->_proxyPort);
				// Регистрируем коллбэк изменения статуса прокси
				this->_proxy->on <void (const event::status_t)> ("status", &Harness::proxyStatus, this, _1);
				// Регистрируем коллбэк приёма подключения клиента прокси
				this->_proxy->on <void (const event::id_t, const event::id_t)> ("accept", &Harness::proxyAccept, this, _1, _2);
				/**
				 * Опознаватель транспортного уровня запоминается: реестр участников
				 * живёт весь процесс, и заведённый прогоном уровень обязан быть снят
				 * этим же прогоном - иначе он копится от проверки к проверке вместе с
				 * откликами, привязанными к фасаду клиента, который прогон разрушит
				 */
				// Заводим транспортный уровень TLS к цели по клиентскому шаблону
				this->_ctl = awh::tls::coder::io::transport(this->_security->client());
				/**
				 * Создаём фасад клиента HTTP-прокси без TLS к самому прокси: соединение
				 * с прокси открытое, а TLS поднимается к конечному узлу сквозь туннель
				 */
				this->_client = std::make_unique <awh::client::http_proxy_t> (&this->_dns);
				// Создаём событие клиента потокового транспорта поверх TCP
				this->_client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем опции клиента: все стороны на одном потоке цикла, блокирующая запись встала бы намертво
				this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес прокси на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт прокси
				this->_client->setTargetPort(this->_proxyPort);
				// Устанавливаем конечную точку туннеля: сервер-эхо на локальной петле
				this->_client->endpoint("127.0.0.1", this->_originPort);
				// Ставим транспортный уровень TLS к цели до запуска клиента (метод требует нерабочего состояния)
				this->_result.targetSet = this->_client->targetTLS(this->_ctl);
				// Регистрируем коллбэк изменения статуса клиента
				this->_client->on <void (const event::status_t)> ("status", &Harness::clientStatus, this, _1);
				// Регистрируем коллбэк установки туннеля клиентом через прокси
				this->_client->on <void (const bool)> ("connect", &Harness::clientConnect, this, _1);
				// Регистрируем коллбэк принятого клиентом расшифрованного ответа
				this->_client->on <void (const uint8_t *, const size_t)> ("read", &Harness::clientRead, this, _1, _2);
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
					// Останавливаем событие сервера HTTP-прокси в роли прокси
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
						/**
						 * Транспортный уровень снимать нельзя: фасады оставлены работать,
						 * и снятие отдало бы память участника, которым они ещё пользуются
						 */
						// Забываем опознаватель транспортного уровня, не снимая его
						this->_ctl = 0;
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
			 * @brief Конструктор класса "Harness"
			 *
			 * @param originPort порт прослушивания сервера-эхо на локальной петле
			 * @param proxyPort  порт прослушивания прокси на локальной петле
			 * @param security   тестовое окружение транспортной безопасности
			 *
			 */
			Harness(const uint16_t originPort, const uint16_t proxyPort, Security * security) noexcept :
			 _security(security), _originPort(originPort), _proxyPort(proxyPort),
			 _dns(awh::event::family_t::IPV4), _ctl(0),
			 _payload{""}, _expected{""}, _finishing(false) {
				// Устанавливаем запрос пользователя сквозь туннель
				this->_payload = "GET / HTTP/1.1\r\nHost: tunnel.target\r\nConnection: close\r\n\r\n";
				// Устанавливаем эталон принятого: эхо запроса сквозь туннель
				this->_expected = this->_payload;
			}
			/**
			 * @brief Деструктор класса "Harness"
			 *
			 * @details Снимает транспортный уровень, заведённый прогоном. Порядок обязателен и
			 *          именно таков: сперва снимается участник, и лишь затем разрушаются
			 *          фасады. Снятие зовёт отклик состояния, а отклик этот привязан к фасаду
			 *          клиента - разрушь мы фасад первым, снятие ушло бы в освобождённую
			 *          память
			 *
			 */
			~Harness() noexcept {
				// Если транспортный уровень заводился прогоном
				if(this->_ctl > 0)
					// Снимаем транспортный уровень TLS к цели
					awh::tls::coder::io::destroy(this->_ctl);
				// Разрушаем фасад клиента HTTP-прокси
				this->_client.reset(nullptr);
				// Разрушаем фасад сервера HTTP-прокси в роли прокси
				this->_proxy.reset(nullptr);
				// Разрушаем фасад сервера-эхо
				this->_origin.reset(nullptr);
			}
	};
	/**
	 * @brief Класс интеграционного окружения входящего TLS на HTTP-прокси (loopback клиент ↔ TLS ↔ прокси ↔ эхо)
	 *
	 * @details Прокси терминирует входящий TLS клиента и пересылает прикладной
	 *          обмен туннеля конечному узлу открытым текстом; перекачка ведётся
	 *          в пространстве пользователя, потому что объединение событий ядром
	 *          для зашифрованного соединения неприменимо
	 *
	 */
	class InboundHarness {
		private:
			// Тестовое окружение транспортной безопасности
			Security * _security;
		private:
			// Итоги прогона
			result_t _result;
		private:
			// Порт прослушивания сервера-эхо на локальной петле
			uint16_t _originPort;
			// Порт прослушивания HTTP-прокси на локальной петле
			uint16_t _proxyPort;
		private:
			// Объект DNS-резолвера клиента (обязан переживать фасад клиента)
			awh::unit::dns_t _dns;
		private:
			// Фасад сервера-эхо в роли конечного узла туннеля (без TLS)
			std::unique_ptr <awh::server_t> _origin;
			// Фасад сервера HTTP-прокси, терминирующего входящий TLS клиента
			std::unique_ptr <awh::server::http_proxy_t> _proxy;
			// Фасад клиента с TLS к самому прокси (сырой TCP-клиент с транспортом TLS)
			std::unique_ptr <awh::client_t> _client;
		private:
			// Опознаватель транспортного уровня TLS клиента к прокси, заведённого прогоном
			tls::coder::id_t _ctl;
		private:
			// Отправленный клиентом запрос (эталон эха сквозь туннель)
			std::string _payload;
			// Ожидаемое принятое клиентом (эхо запроса)
			std::string _expected;
			// Запрос установки туннеля CONNECT
			std::string _connect;
			// Накопление входящих запросов целевого узла по идентификаторам клиентов
			std::unordered_map <event::id_t, std::string> _originRx;
			// Признак установленного туннеля
			bool _tunnelOpen;
			// Признак пересылки FORWARD (иначе — туннель CONNECT)
			bool _forward;
			// Признак рукопожатия h2c поверх входящего TLS
			bool _h2;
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
					// Останавливаем событие сервера HTTP-прокси в роли прокси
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
			 * @param cid идентификатор принятого клиента
			 *
			 */
			void originAccept(const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept {
				// Устанавливаем опции принятого клиента
				this->_origin->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
			}
			/**
			 * @brief Метод обработки принятых сервером-эхо данных туннеля
			 *
			 * @param eid    идентификатор клиента
			 * @param buffer буфер принятых данных
			 * @param size   размер принятых данных
			 *
			 */
			void originRead(const event::id_t eid, const uint8_t * buffer, const size_t size, void *) noexcept {
				// Если проверяется пересылка FORWARD — отвечаем телом фиксированной длины один раз
				if(this->_forward){
					// Накапливаем принятый запрос целевого узла
					std::string & request = this->_originRx[eid];
					// Добавляем принятые байты к накопленному запросу
					request.append(reinterpret_cast <const char *> (buffer), size);
					// Если запрос целевого узла принят целиком (завершён пустой строкой)
					if(request.find("\r\n\r\n") != std::string::npos){
						// Формируем ответ целевого узла с телом, кадрируемым Content-Length
						const std::string reply = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 10\r\nConnection: close\r\n\r\nforward-ok";
						// Отправляем ответ целевого узла через прокси
						this->_origin->send(eid, reply.data(), reply.size());
						// Удаляем накопление запроса принятого клиента
						this->_originRx.erase(eid);
					}
					// Выходим из метода
					return;
				}
				// Возвращаем принятое эхом отправителю
				this->_origin->send(eid, buffer, size);
			}
		private:
			/**
			 * @brief Метод обработки изменения статуса сервера HTTP-прокси в роли прокси
			 *
			 * @param status новый статус сервера
			 *
			 */
			void proxyStatus(const event::status_t status) noexcept {
				// Если прокси перешёл в рабочее состояние
				if(status == event::status_t::LAUNCHED){
					// Переводим прокси в режим прослушивания входящих соединений
					this->_proxy->listen(100);
					// Поднимаем клиента: его статус-коллбэк инициирует подключение
					this->_client->start();
				}
			}
			/**
			 * @brief Метод обработки приёма подключения клиента прокси
			 *
			 * @param cid идентификатор принятого клиента
			 *
			 */
			void proxyAccept(const event::id_t, const event::id_t cid) noexcept {
				// Устанавливаем опции принятого клиента
				this->_proxy->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
			}
		private:
			/**
			 * @brief Метод обработки изменения статуса клиента
			 *
			 * @param status новый статус клиента
			 *
			 */
			void clientStatus(const event::status_t status) noexcept {
				// Если клиент перешёл в рабочее состояние - подключаемся к прокси
				if(status == event::status_t::LAUNCHED)
					// Подключаем клиента к прокси на локальной петле
					this->_client->connect();
			}
			/**
			 * @brief Метод обработки установки туннеля клиентом через прокси
			 *
			 * @param ok результат установки туннеля
			 *
			 */
			void clientConnect(const bool ok) noexcept {
				// Если соединение с прокси не установлено
				if(!ok){
					// Завершаем обмен и останавливаем цикл событий
					this->finish();
					// Выходим из метода
					return;
				}
				// Если проверяется рукопожатие h2c — отправляем преамбулу и SETTINGS зашифрованными
				if(this->_h2){
					// Отправляем преамбулу и первый кадр SETTINGS
					this->_result.sendReturn = this->_client->send(this->_payload.data(), this->_payload.size());
					// Выходим из метода
					return;
				}
				// Если проверяется пересылка FORWARD — отправляем запрос пользователя сразу
				if(this->_forward){
					// Отправляем запрос в absolute-form зашифрованным
					this->_result.sendReturn = this->_client->send(this->_payload.data(), this->_payload.size());
					// Выходим из метода
					return;
				}
				// Отправляем запрос установки туннеля CONNECT зашифрованным
				this->_result.sendReturn = this->_client->send(this->_connect.data(), this->_connect.size());
			}
			/**
			 * @brief Метод обработки принятого клиентом расшифрованного ответа
			 *
			 * @param buffer буфер принятых данных
			 * @param size   размер принятых данных
			 *
			 */
			void clientRead(const uint8_t * buffer, const size_t size) noexcept {
				// Если проверяется рукопожатие h2c — разбираем кадры прокси
				if(this->_h2){
					// Накапливаем принятые клиентом кадры
					this->_result.received.append(reinterpret_cast <const char *> (buffer), size);
					// Признаки принятого SETTINGS и подтверждения SETTINGS ACK
					bool settings = false, ack = false;
					/**
					 * Разбираем накопленные кадры прокси по заголовкам
					 */
					for(size_t i = 0; (i + 9) <= this->_result.received.size();){
						// Длина полезной нагрузки кадра в сетевом порядке байт
						const size_t length = ((static_cast <uint8_t> (this->_result.received[i]) << 16) |
						                      (static_cast <uint8_t> (this->_result.received[i + 1]) << 8) |
						                       static_cast <uint8_t> (this->_result.received[i + 2]));
						// Тип кадра прокси
						const uint8_t type = static_cast <uint8_t> (this->_result.received[i + 3]);
						// Флаги кадра прокси
						const uint8_t flags = static_cast <uint8_t> (this->_result.received[i + 4]);
						// Кадр SETTINGS без подтверждения
						if((type == 0x04) && (flags == 0x00))
							// Отмечаем принятый SETTINGS прокси
							settings = true;
						// Кадр SETTINGS с подтверждением
						if((type == 0x04) && (flags == 0x01))
							// Отмечаем принятое подтверждение SETTINGS клиента
							ack = true;
						// Переходим к следующему кадру
						i += 9 + length;
					}
					// Если приняты и SETTINGS прокси, и подтверждение SETTINGS клиента
					if(settings && ack){
						// Помечаем соединение и совпадение рукопожатия с эталоном
						this->_result.connected = this->_result.matched = true;
						// Завершаем обмен и останавливаем цикл событий
						this->finish();
					}
					// Выходим из метода
					return;
				}
				// Если проверяется пересылка FORWARD — накапливаем ответ прокси
				if(this->_forward){
					// Накапливаем принятое клиентом
					this->_result.received.append(reinterpret_cast <const char *> (buffer), size);
					// Если ответ прокси принят целиком
					if((this->_result.received.find("200 OK") != std::string::npos) &&
					   (this->_result.received.find("forward-ok") != std::string::npos)){
						// Помечаем соединение и совпадение ответа с эталоном
						this->_result.connected = this->_result.matched = true;
						// Завершаем обмен и останавливаем цикл событий
						this->finish();
					}
					// Выходим из метода
					return;
				}
				// Если туннель ещё не установлен
				if(!this->_tunnelOpen){
					// Накапливаем принятое клиентом
					this->_result.received.append(reinterpret_cast <const char *> (buffer), size);
					// Если блок заголовков ответа прокси принят целиком
					if(this->_result.received.find("\r\n\r\n") != std::string::npos){
						// Запоминаем установку туннеля по коду 200
						this->_result.connected = (this->_result.received.rfind("HTTP/1.1 200", 0) == 0);
						// Очищаем накопитель принятой головы ответа
						this->_result.received.clear();
						// Помечаем туннель установленным
						this->_tunnelOpen = true;
						// Отправляем запрос пользователя сквозь туннель зашифрованным
						this->_result.sendReturn = this->_client->send(this->_payload.data(), this->_payload.size());
					}
					// Выходим из метода
					return;
				}
				// Накапливаем принятое клиентом эхо туннеля
				this->_result.received.append(reinterpret_cast <const char *> (buffer), size);
				// Если клиент принял всё ожидаемое целиком
				if(this->_result.received.size() >= this->_expected.size()){
					// Запоминаем совпадение принятого клиентом с эталоном
					this->_result.matched = (this->_result.received == this->_expected);
					// Завершаем обмен и останавливаем цикл событий
					this->finish();
				}
			}
		public:
			/**
			 * @brief Метод выполнения прогона обмена через прокси с входящим TLS
			 *
			 * @param timeout сторожевой таймаут прогона в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t execute(const uint32_t timeout) noexcept {
				// Создаём фасад сервера-эхо без транспортного шифрования
				this->_origin = std::make_unique <awh::server_t> ();
				// Создаём событие сервера-эхо потокового транспорта поверх TCP
				this->_origin->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем хост сервера-эхо на локальной петле
				this->_origin->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания сервера-эхо
				this->_origin->setPort(this->_originPort);
				// Регистрируем коллбэк изменения статуса сервера-эхо
				this->_origin->on <void (const event::status_t)> ("status", &InboundHarness::originStatus, this, _1);
				// Регистрируем коллбэк приёма подключения клиента сервером-эхо
				this->_origin->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", &InboundHarness::originAccept, this, _1, _2, _3);
				// Регистрируем коллбэк принятых сервером-эхо данных туннеля
				this->_origin->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", &InboundHarness::originRead, this, _1, _2, _3, _4);
				/**
				 * Создаём фасад сервера HTTP-прокси на серверном шаблоне контекста
				 * безопасности: прокси терминирует входящий TLS клиента
				 */
				this->_proxy = std::make_unique <awh::server::http_proxy_t> (this->_security->server());
				// Создаём событие прокси потокового транспорта поверх TCP
				this->_proxy->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем хост прокси на локальной петле
				this->_proxy->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания прокси
				this->_proxy->setPort(this->_proxyPort);
				// Регистрируем коллбэк изменения статуса прокси
				this->_proxy->on <void (const event::status_t)> ("status", &InboundHarness::proxyStatus, this, _1);
				// Регистрируем коллбэк приёма подключения клиента прокси
				this->_proxy->on <void (const event::id_t, const event::id_t)> ("accept", &InboundHarness::proxyAccept, this, _1, _2);
				// Заводим транспортный уровень TLS клиента к прокси по клиентскому шаблону
				this->_ctl = awh::tls::coder::io::transport(this->_security->client());
				// Создаём сырой TCP-клиент с транспортом TLS к самому прокси
				this->_client = std::make_unique <awh::client_t> (this->_ctl);
				// Создаём событие клиента потокового транспорта поверх TCP
				this->_client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем опции клиента: все стороны на одном потоке цикла, блокирующая запись встала бы намертво
				this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес прокси на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт прокси
				this->_client->setTargetPort(this->_proxyPort);
				// Регистрируем коллбэк изменения статуса клиента
				this->_client->on <void (const event::status_t)> ("status", &InboundHarness::clientStatus, this, _1);
				// Регистрируем коллбэк установки соединения и рукопожатия TLS с прокси
				this->_client->on <void (const bool)> ("connect", &InboundHarness::clientConnect, this, _1);
				// Регистрируем коллбэк принятого клиентом расшифрованного ответа
				this->_client->on <void (const uint8_t *, const size_t)> ("read", &InboundHarness::clientRead, this, _1, _2);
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
					// Останавливаем событие сервера HTTP-прокси в роли прокси
					this->_proxy->stop();
					// Будим цикл событий сервера-лаунчера для завершения фонового потока
					this->_origin->stop();
					// Дожидаемся завершения фонового потока
					worker.join();
					// Выводим итоги прогона
					return this->_result;
				}
				// Дожидаемся завершения фонового потока
				worker.join();
				// Выводим итоги прогона
				return this->_result;
			}
		public:
			/**
			 * @brief Конструктор класса "InboundHarness"
			 *
			 * @param originPort порт прослушивания сервера-эхо на локальной петле
			 * @param proxyPort  порт прослушивания прокси на локальной петле
			 * @param security   тестовое окружение транспортной безопасности
			 * @param forward    признак пересылки FORWARD (иначе — туннель CONNECT)
			 * @param h2         признак рукопожатия h2c поверх входящего TLS
			 *
			 */
			InboundHarness(const uint16_t originPort, const uint16_t proxyPort, Security * security, const bool forward = false, const bool h2 = false) noexcept :
			 _security(security), _originPort(originPort), _proxyPort(proxyPort),
			 _dns(awh::event::family_t::IPV4), _origin(nullptr), _proxy(nullptr), _client(nullptr), _ctl(0),
			 _payload{""}, _expected{""}, _connect{""}, _originRx(), _tunnelOpen(false), _forward(forward), _h2(h2), _finishing(false) {
				// Если проверяется рукопожатие h2c поверх TLS
				if(this->_h2){
					// Формируем преамбулу клиента HTTP/2
					this->_payload = "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n";
					// Дописываем пустой кадр SETTINGS клиента
					this->_payload.append("\x00\x00\x00\x04\x00\x00\x00\x00\x00", 9);
				// Если проверяется пересылка FORWARD
				} else if(this->_forward){
					// Формируем цель запроса в absolute-form на целевой узел локальной петли
					const std::string target = "http://127.0.0.1:" + std::to_string(originPort) + "/path";
					// Заголовок Host обязан совпадать с авторитетом цели absolute-form (RFC 7230 §5.4)
					const std::string host = "127.0.0.1:" + std::to_string(originPort);
					// Устанавливаем запрос GET в absolute-form с закрытием соединения
					this->_payload = "GET " + target + " HTTP/1.1\r\nHost: " + host + "\r\nConnection: close\r\n\r\n";
					// Устанавливаем эталон ответа целевого узла
					this->_expected = "forward-ok";
				// Если проверяется туннель CONNECT
				} else {
					// Устанавливаем запрос установки туннеля CONNECT
					this->_connect = ("CONNECT 127.0.0.1:" + std::to_string(originPort) + " HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
					// Устанавливаем запрос пользователя через туннель
					this->_payload = "GET / HTTP/1.1\r\nHost: tunnel.target\r\nConnection: close\r\n\r\n";
					// Устанавливаем эталон принятого: эхо запроса через туннель
					this->_expected = this->_payload;
				}
			}
			/**
			 * @brief Деструктор класса "InboundHarness"
			 *
			 * @details Снимает транспортный уровень, заведённый прогоном. Порядок обязателен: снятие
			 *          зовёт отклик состояния, привязанный к фасаду клиента, поэтому фасады
			 *          разрушаются после снятия участника
			 *
			 */
			~InboundHarness() noexcept {
				// Если транспортный уровень заводился прогоном
				if(this->_ctl > 0)
					// Снимаем транспортный уровень клиента
					awh::tls::coder::io::destroy(this->_ctl);
				// Разрушаем фасад клиента HTTP-прокси
				this->_client.reset(nullptr);
				// Разрушаем фасад сервера HTTP-прокси в роли прокси
				this->_proxy.reset(nullptr);
				// Разрушаем фасад сервера-эхо
				this->_origin.reset(nullptr);
			}
	};
};

/**
 * @brief Класс фикстуры интеграционного теста сквозного TLS через фасад сервера HTTP-прокси
 *
 */
class HttpProxyTunnelTlsTest : public testing::Test {
	protected:
		// Тестовое окружение транспортной безопасности
		std::unique_ptr <Security> _security;
	protected:
		/**
		 * @brief Метод подбора порта прослушивания на локальной петле
		 *
		 * @note Порт выводится из идентификатора процесса, чтобы снизить вероятность
		 *       коллизии при параллельных прогонах на одной машине. Диапазон отличается
		 *       от диапазонов прочих тестов фасадов HTTP-прокси: наборы идут в одном
		 *       процессе, а слушающий сокет предыдущей проверки уходит в TIME_WAIT
		 *
		 * @return подобранный порт
		 *
		 */
		uint16_t pickPort() const noexcept {
			// Выводим свободный порт в разряде 57100..57899, отличном от прочих наборов
			return pickTestPort(57100);
		}
	public:
		/**
		 * @brief Метод настройки тестового окружения
		 *
		 */
		void SetUp() override {
			// Отключаем вывод логов в тестовом окружении
			awh::log::level(awh::log::level_t::ALL);
			// Инициализируем тестовое окружение транспортной безопасности
			this->_security = std::make_unique <Security> ();
		}
		/**
		 * @brief Метод очистки тестового окружения
		 *
		 */
		void TearDown() override {}
};

/**
 * @brief Тест сквозного TLS к конечному узлу сквозь туннель CONNECT HTTP-прокси
 *
 * @details Проверяет классический обмен HTTPS через прокси: запрос CONNECT открытым
 *          текстом, установка туннеля, рукопожатие TLS клиента к конечному узлу
 *          сквозь туннель и побайтовое эхо прикладных данных. Прокси TLS не
 *          терминирует и лишь пересылает байты — топология повторяет проверку
 *          TunnelOverSocks5Tls фасада SOCKS5
 *
 */
TEST_F(HttpProxyTunnelTlsTest, TunnelOverConnectTls){
	// Проверяем готовность тестового окружения транспортной безопасности
	ASSERT_TRUE(this->_security->ready()) << "security environment is not ready";
	// Создаём интеграционное окружение сквозного TLS через туннель CONNECT
	Harness harness(this->pickPort(), this->pickPort(), this->_security.get());
	// Запускаем прогон обмена сквозь туннель HTTP-прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "handshake or tunnel exchange timed out";
	// Проверяем, что транспортный уровень TLS к цели принят клиентом
	ASSERT_TRUE(result.targetSet);
	// Проверяем, что туннель через прокси установлен и рукопожатие TLS к цели выполнено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиентский send() принял запрос целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принятое клиентом эхо туннеля побайтово совпало с запросом
	EXPECT_TRUE(result.matched);
}
/**
 * @brief Тест туннеля CONNECT через прокси с входящим TLS
 *
 * @details Клиент поднимает TLS к самому прокси и уже зашифрованным выдаёт
 *          CONNECT, получает 200 и побайтовое эхо цели. Прокси терминирует
 *          входящий TLS и перекачивает туннель в пространстве пользователя:
 *          объединение событий ядром для зашифрованного соединения неприменимо
 *
 */
TEST_F(HttpProxyTunnelTlsTest, TunnelOverInboundTls){
	// Проверяем готовность тестового окружения транспортной безопасности
	ASSERT_TRUE(this->_security->ready()) << "security environment is not ready";
	// Создаём интеграционное окружение входящего TLS на прокси
	InboundHarness harness(this->pickPort(), this->pickPort(), this->_security.get());
	// Запускаем прогон обмена через прокси с входящим TLS
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "inbound TLS handshake or tunnel exchange timed out";
	// Проверяем, что туннель через прокси установлен
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиентский send() принял запрос целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принятое клиентом эхо туннеля побайтово совпало с запросом
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест пересылки FORWARD через прокси с входящим TLS
 *
 * @details Клиент поднимает TLS к прокси и уже зашифрованным выдаёт запрос
 *          в absolute-form; прокси пересылает его обычному целевому узлу,
 *          а ответ возвращает клиенту по зашифрованному соединению
 *
 */
TEST_F(HttpProxyTunnelTlsTest, TunnelOverInboundTlsForward){
	// Проверяем готовность тестового окружения транспортной безопасности
	ASSERT_TRUE(this->_security->ready()) << "security environment is not ready";
	// Создаём интеграционное окружение пересылки через прокси с входящим TLS
	InboundHarness harness(this->pickPort(), this->pickPort(), this->_security.get(), true);
	// Запускаем прогон обмена через прокси с входящим TLS
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "inbound TLS forward exchange timed out";
	// Проверяем, что обмен с прокси установлен
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиентский send() принял запрос целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что ответ целевого узла совпал с эталоном пересылки
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест рукопожатия h2c поверх входящего TLS
 *
 * @details Клиент поднимает TLS к прокси и уже зашифрованными выдаёт преамбулу
 *          HTTP/2 и пустой SETTINGS; прокси обязан распознать преамбулу после
 *          расшифрования, ответить собственным SETTINGS и подтвердить SETTINGS
 *          клиента кадром ACK — все кадры уходят по зашифрованному соединению
 *
 */
TEST_F(HttpProxyTunnelTlsTest, TunnelOverInboundTlsH2Handshake){
	// Проверяем готовность тестового окружения транспортной безопасности
	ASSERT_TRUE(this->_security->ready()) << "security environment is not ready";
	// Создаём интеграционное окружение рукопожатия h2c поверх входящего TLS
	InboundHarness harness(this->pickPort(), this->pickPort(), this->_security.get(), false, true);
	// Запускаем прогон рукопожатия поверх входящего TLS
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "inbound TLS h2c handshake timed out";
	// Проверяем, что обмен с прокси установлен
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиентский send() принял преамбулу и SETTINGS
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что приняты SETTINGS прокси и подтверждение SETTINGS клиента
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Проверка отказов фасада сервера HTTP-прокси в TLS-наборе на недействительных вызовах
 *
 * @details Разрушение неизвестного события, прослушивание без события и
 *          повторная инициализация обязаны отказывать предсказуемо
 *
 */
TEST_F(HttpProxyTunnelTlsTest, ServerRefusalsOnUnknownEvents){
	// Создаём фасад сервера HTTP-прокси без запуска
	awh::server::http_proxy_t server;
	// Разрушение неизвестного события обязано быть безопасным
	server.destroy(424242);
	// Разрушение нулевого события обязано быть безопасным
	server.destroy(0);
	// Прослушивание без инициализированного события обязано отказать
	ASSERT_FALSE(server.listen(100));
	// Инициализируем событие сервера четвёртой версии адресации
	const awh::event::id_t eid = server.init(awh::event::family_t::IPV4, awh::event::type_t::STREAM, awh::event::protocol_t::TCP);
	// Событие сервера обязано быть создано с положительным идентификатором
	ASSERT_GT(eid, 0);
	// Повторная инициализация того же сервера обязана вернуть то же событие
	ASSERT_EQ(server.init(awh::event::family_t::IPV4, awh::event::type_t::STREAM, awh::event::protocol_t::TCP), eid);
	// Разрушение созданного события обязано быть безопасным
	server.destroy(eid);
	// Повторное разрушение снятого события обязано быть безопасным
	server.destroy(eid);
}

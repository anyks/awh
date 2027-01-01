/**
 * @file server_facade.cpp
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
 * @brief Интеграционные тесты фасада сервера HTTP-прокси — проверка туннеля CONNECT
 *        по реальным TCP-сокетам в одном процессе (loopback): клиент HTTP-прокси
 *        подключается через серверный фасад HTTP-прокси к тестовому серверу-эхо
 *
 * @details Проверяется полный обмен открытым текстом: запрос CONNECT, вызов
 *          авторизации 407 и повторный запрос с учётными данными (Basic и Digest),
 *          установка туннеля и побайтовое эхо прикладных данных сквозь него.
 *          Отдельной проверкой идёт отказ авторизации: прокси отклоняет пару
 *          имя/пароль, и клиент обязан откликнуться неудачей подключения, а не
 *          зависнуть. Режим без авторизации (открытый прокси) проверяется отдельно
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
 * Подключаем заголовочные файлы фасадов клиента HTTP-прокси, сервера HTTP-прокси и сервера
 */
#include "../../../../include/client/http/proxy.hpp"
#include "../../../../include/server/http/proxy.hpp"
#include "../../../../include/server/socks5.hpp"
#include "../../../../include/server/server.hpp"
#include "../../../../include/unit/dns/dns.hpp"
#include "../../../../include/sys/log.hpp"

/**
 * Снимаем макросы MS Windows, сталкивающиеся с именами членов перечислений AWH
 *
 * @details Проверка называет члены STRICT, TEXT и FAILED в своём коде, а заголовки
 *          AWH возвращают эти имена потребителю следом за своими объявлениями.
 *          Потому файл защищает себя той же парой, как в tests/net/io/static.cpp:
 *          снятие после всех подключений и возврат в самом конце файла
 *
 */
#include "../../../../include/sys/macro/suppress.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем пространство имён заполнителей связывания функций
 */
using namespace std::placeholders;

/**
 * @brief Внутренние средства интеграционного окружения фасада сервера HTTP-прокси
 *
 */
namespace {
	/**
	 * @brief Структура итогов прогона обмена через HTTP-прокси
	 *
	 */
	struct result_t {
		// Клиент установил туннель через прокси
		bool connected = false;
		// Обмен завершён штатно (не по сторожевому таймауту)
		bool completed = false;
		// Прогон прерван сторожевым таймаутом
		bool timedOut = false;
		// Цикл событий не откликнулся на остановку и был оставлен работать
		bool unstoppable = false;
		// Прокси вызвал коллбэк авторизации клиента
		bool authSeen = false;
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
	 * @brief Класс интеграционного окружения фасада сервера HTTP-прокси (loopback клиент ↔ прокси ↔ эхо)
	 *
	 */
	class Harness {
		private:
			// Итоги прогона
			result_t _result;
		private:
			// Порт прослушивания сервера-эхо на локальной петле
			uint16_t _originPort;
			// Порт прослушивания HTTP-прокси на локальной петле
			uint16_t _proxyPort;
			// Схема авторизации прокси (NONE — открытый прокси)
			awh::proto::http::auth_t::type_t _scheme;
			// Признак предъявления клиентом верной пары имя/пароль
			bool _authOk;
			// Протокол транспорта прогона (TCP либо SCTP)
			event::protocol_t _transport;
		private:
			// Объект DNS-резолвера клиента (обязан переживать фасад клиента)
			awh::unit::dns_t _dns;
		private:
			// Фасад сервера-эхо в роли конечного узла туннеля
			std::unique_ptr <awh::server_t> _origin;
			// Фасад сервера HTTP-прокси в роли прокси
			std::unique_ptr <awh::server::http_proxy_t> _proxy;
			// Фасад клиента HTTP-прокси
			std::unique_ptr <awh::client::http_proxy_t> _client;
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
					// Поднимаем клиента: фасад HTTP-прокси подключается к прокси сам на LAUNCHED
					this->_client->start();
				}
			}
			/**
			 * @brief Метод обработки коллбэка авторизации клиента прокси
			 *
			 */
			void proxyAuth(const event::id_t, const bool) noexcept {
				// Запоминаем факт вызова коллбэка авторизации
				this->_result.authSeen = true;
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
				// Отправляем запрос пользователя сквозь туннель
				this->_result.sendReturn = this->_client->send(this->_payload.data(), this->_payload.size());
			}
			/**
			 * @brief Метод обработки принятого клиентом ответа сквозь туннель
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
			 * @brief Метод выполнения прогона обмена через HTTP-прокси
			 *
			 * @param timeout сторожевой таймаут прогона в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t execute(const uint32_t timeout) noexcept {
				// Создаём фасад сервера-эхо без транспортного шифрования
				this->_origin = std::make_unique <awh::server_t> ();
				// Создаём событие сервера-эхо потокового транспорта
				this->_origin->init(event::family_t::IPV4, event::type_t::STREAM, this->_transport);
				// Устанавливаем хост сервера-эхо на локальной петле
				this->_origin->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания сервера-эхо
				this->_origin->setPort(this->_originPort);
				// Регистрируем коллбэк изменения статуса сервера-эхо
				this->_origin->on <void (const event::status_t)> ("status", &Harness::originStatus, this, _1);
				// Регистрируем коллбэк приёма подключения клиента сервером-эхо
				this->_origin->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", &Harness::originAccept, this, _1, _2, _3);
				// Регистрируем коллбэк принятых сервером-эхо данных
				this->_origin->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", &Harness::originRead, this, _1, _2, _3, _4);
				/**
				 * Создаём фасад сервера HTTP-прокси без DNS-резолвера: конечный узел туннеля
				 * задан IP-литералом локальной петли, и разрешение имён прокси не нужно
				 */
				this->_proxy = std::make_unique <awh::server::http_proxy_t> ();
				// Создаём событие прокси потокового транспорта
				this->_proxy->init(event::family_t::IPV4, event::type_t::STREAM, this->_transport);
				// Устанавливаем протокол транспорта исходящих соединений прокси
				this->_proxy->targetTransport(event::type_t::STREAM, this->_transport);
				// Устанавливаем хост прокси на локальной петле
				this->_proxy->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания прокси
				this->_proxy->setPort(this->_proxyPort);
				// Регистрируем коллбэк изменения статуса прокси
				this->_proxy->on <void (const event::status_t)> ("status", &Harness::proxyStatus, this, _1);
				// Регистрируем коллбэк авторизации клиента прокси
				this->_proxy->on <void (const event::id_t, const bool)> ("auth", &Harness::proxyAuth, this, _1, _2);
				// Регистрируем коллбэк приёма подключения клиента прокси
				this->_proxy->on <void (const event::id_t, const event::id_t)> ("accept", &Harness::proxyAccept, this, _1, _2);
				/**
				 * Настраиваем авторизацию прокси по схеме прогона: открытый прокси не
				 * требует учётных данных, Basic сверяет пару имя/пароль, Digest извлекает
				 * пароль пользователя для сверки дайджеста
				 */
				switch(static_cast <uint8_t> (this->_scheme)){
					// Если схема авторизации Basic
					case static_cast <uint8_t> (awh::proto::http::auth_t::type_t::BASIC): {
						// Устанавливаем область авторизации
						this->_proxy->realm("test");
						// Устанавливаем схему авторизации Basic
						this->_proxy->scheme(awh::proto::http::auth_t::type_t::BASIC);
						// Устанавливаем проверку пары логин/пароль
						this->_proxy->callbackCheckUser([](const std::string & user, const std::string & pass) noexcept -> bool {
							// Выводим результат сверки предъявленной пары с эталонной
							return ((user == "testuser") && (pass == "testpass"));
						});
					} break;
					// Если схема авторизации Digest
					case static_cast <uint8_t> (awh::proto::http::auth_t::type_t::DIGEST): {
						// Устанавливаем область авторизации
						this->_proxy->realm("test");
						// Устанавливаем схему авторизации Digest
						this->_proxy->scheme(awh::proto::http::auth_t::type_t::DIGEST);
						// Устанавливаем извлечение пароля пользователя для сверки дайджеста
						this->_proxy->callbackExtractPass([](const std::string & user) noexcept -> std::string {
							// Выводим пароль эталонного пользователя либо пустую строку
							return ((user == "testuser") ? std::string("testpass") : std::string(""));
						});
					} break;
					// Если схема авторизации Bearer
					case static_cast <uint8_t> (awh::proto::http::auth_t::type_t::BEARER): {
						// Устанавливаем область авторизации
						this->_proxy->realm("test");
						// Устанавливаем схему авторизации Bearer
						this->_proxy->scheme(awh::proto::http::auth_t::type_t::BEARER);
						// Устанавливаем проверку токена доступа
						this->_proxy->callbackCheckToken([](const std::string & token) noexcept -> bool {
							// Выводим результат сверки предъявленного токена с эталонным
							return (token == "good-token");
						});
					} break;
					// Прочие схемы (открытый прокси) не требуют настройки
					default: break;
				}
				// Создаём фасад клиента HTTP-прокси без транспортного шифрования
				this->_client = std::make_unique <awh::client::http_proxy_t> (&this->_dns);
				// Создаём событие клиента потокового транспорта
				this->_client->init(event::family_t::IPV4, event::type_t::STREAM, this->_transport);
				// Устанавливаем опции клиента: все стороны на одном потоке цикла, блокирующая запись встала бы намертво
				this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес прокси на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт прокси
				this->_client->setTargetPort(this->_proxyPort);
				// Если схема авторизации Bearer — предъявляем токен доступа
				if(this->_scheme == awh::proto::http::auth_t::type_t::BEARER)
					// Устанавливаем токен доступа Bearer (верный либо заведомо неверный)
					this->_client->setToken((this->_authOk ? "good-token" : "bad-token"));
				// Прочие схемы авторизации — предъявляем пару имя/пароль
				else
					// Устанавливаем пару имя/пароль для авторизации на прокси (верную либо заведомо неверную)
					this->_client->setUser("testuser", (this->_authOk ? "testpass" : "wrongpass"));
				// Устанавливаем конечную точку туннеля: сервер-эхо на локальной петле
				this->_client->endpoint("127.0.0.1", this->_originPort);
				// Регистрируем коллбэк установки туннеля клиентом через прокси
				this->_client->on <void (const bool)> ("connect", &Harness::clientConnect, this, _1);
				// Регистрируем коллбэк принятого клиентом ответа сквозь туннель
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
			 * @param scheme     схема авторизации прокси (NONE — открытый прокси)
			 * @param authOk     признак предъявления клиентом верной пары имя/пароль
			 * @param originPort порт прослушивания сервера-эхо на локальной петле
			 * @param proxyPort  порт прослушивания прокси на локальной петле
			 * @param transport  протокол транспорта прогона (TCP либо SCTP)
			 *
			 */
			Harness(const awh::proto::http::auth_t::type_t scheme, const bool authOk, const uint16_t originPort, const uint16_t proxyPort, const event::protocol_t transport = event::protocol_t::TCP) noexcept :
			 _originPort(originPort), _proxyPort(proxyPort), _scheme(scheme), _authOk(authOk), _transport(transport),
			 _dns(awh::event::family_t::IPV4), _payload{""}, _expected{""}, _finishing(false) {
				// Устанавливаем запрос пользователя сквозь туннель
				this->_payload = "GET / HTTP/1.1\r\nHost: tunnel.target\r\nConnection: close\r\n\r\n";
				// Устанавливаем эталон принятого: эхо запроса сквозь туннель
				this->_expected = this->_payload;
			}
			/**
			 * @brief Деструктор класса "Harness"
			 *
			 * @details Разрушает фасады в порядке, обратном цепочке запуска: сперва клиент,
			 *          затем прокси и лишь потом сервер-эхо, чей цикл событий блокировал
			 *          фоновый поток
			 *
			 */
			~Harness() noexcept {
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
 * @brief Класс фикстуры интеграционных тестов фасада сервера HTTP-прокси
 *
 */
class HttpProxyServerFacadeTest : public testing::Test {
	protected:
		/**
		 * @brief Метод подбора порта прослушивания на локальной петле
		 *
		 * @note Порт выводится из идентификатора процесса, чтобы снизить вероятность
		 *       коллизии при параллельных прогонах на одной машине. Диапазон отличается
		 *       от диапазонов тестов фасадов клиента HTTP-прокси и SOCKS5: наборы идут
		 *       в одном процессе, а слушающий сокет предыдущей проверки уходит в TIME_WAIT
		 *
		 * @return подобранный порт
		 *
		 */
		uint16_t pickPort() const noexcept {
			// Выводим свободный порт в разряде 55100..55899, отличном от прочих наборов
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
 * @brief Тест туннеля CONNECT через открытый HTTP-прокси без авторизации
 *
 * @details Проверяет полный обмен без требования учётных данных: запрос CONNECT,
 *          установку туннеля и побайтовое эхо прикладных данных открытым текстом.
 *          Прокси не выдаёт вызов 407 и сразу открывает туннель к конечному узлу
 *
 */
TEST_F(HttpProxyServerFacadeTest, TunnelOpen){
	// Создаём интеграционное окружение фасада с открытым прокси без авторизации
	Harness harness(awh::proto::http::auth_t::type_t::NONE, true, this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через HTTP-прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "connect tunnel exchange timed out";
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
 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
/**
 * @brief Тест туннеля CONNECT через открытый HTTP-прокси поверх SCTP
 *
 * @details Тот же обмен, что и в TunnelOpen, но сервер-эхо, прокси и клиент работают
 *          потоковым транспортом SCTP
 *
 */
TEST_F(HttpProxyServerFacadeTest, TunnelOpenSctp){
	// Создаём интеграционное окружение фасада с открытым прокси без авторизации поверх SCTP
	Harness harness(awh::proto::http::auth_t::type_t::NONE, true, this->pickPort(), this->pickPort(), event::protocol_t::SCTP);
	// Запускаем прогон обмена через HTTP-прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "connect tunnel exchange timed out";
	// Проверяем, что туннель через прокси установлен
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиентский send() принял запрос целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принятое клиентом эхо туннеля побайтово совпало с запросом
	EXPECT_TRUE(result.matched);
}
#endif

/**
 * @brief Тест туннеля CONNECT через HTTP-прокси с авторизацией Basic
 *
 * @details Проверяет полный цикл авторизации: первый запрос CONNECT без учётных
 *          данных, вызов 407, повторный запрос с верной парой имя/пароль Basic,
 *          установку туннеля и побайтовое эхо прикладных данных сквозь него
 *
 */
TEST_F(HttpProxyServerFacadeTest, TunnelBasic){
	// Создаём интеграционное окружение фасада с авторизацией Basic и верной парой
	Harness harness(awh::proto::http::auth_t::type_t::BASIC, true, this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через HTTP-прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "basic auth or tunnel exchange timed out";
	// Проверяем, что туннель через прокси установлен
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что прокси вызвал коллбэк авторизации клиента
	EXPECT_TRUE(result.authSeen);
	// Проверяем, что клиентский send() принял запрос целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принятое клиентом эхо туннеля побайтово совпало с запросом
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест туннеля CONNECT через HTTP-прокси с авторизацией Digest
 *
 * @details Проверяет полный цикл авторизации Digest: первый запрос CONNECT без
 *          учётных данных, вызов 407 с одноразовым числом, повторный запрос с
 *          дайджестом верной пары имя/пароль, установку туннеля и побайтовое эхо
 *          прикладных данных сквозь него
 *
 */
TEST_F(HttpProxyServerFacadeTest, TunnelDigest){
	// Создаём интеграционное окружение фасада с авторизацией Digest и верной парой
	Harness harness(awh::proto::http::auth_t::type_t::DIGEST, true, this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через HTTP-прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "digest auth or tunnel exchange timed out";
	// Проверяем, что туннель через прокси установлен
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что прокси вызвал коллбэк авторизации клиента
	EXPECT_TRUE(result.authSeen);
	// Проверяем, что клиентский send() принял запрос целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принятое клиентом эхо туннеля побайтово совпало с запросом
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест туннеля CONNECT через HTTP-прокси с авторизацией Bearer
 *
 * @details Проверяет полный цикл авторизации Bearer: первый запрос CONNECT без
 *          учётных данных, вызов 407, повторный запрос с верным токеном доступа
 *          Bearer, установку туннеля и побайтовое эхо прикладных данных сквозь него
 *
 */
TEST_F(HttpProxyServerFacadeTest, TunnelBearer){
	// Создаём интеграционное окружение фасада с авторизацией Bearer и верным токеном
	Harness harness(awh::proto::http::auth_t::type_t::BEARER, true, this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через HTTP-прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "bearer auth or tunnel exchange timed out";
	// Проверяем, что туннель через прокси установлен
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что прокси вызвал коллбэк авторизации клиента
	EXPECT_TRUE(result.authSeen);
	// Проверяем, что клиентский send() принял запрос целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принятое клиентом эхо туннеля побайтово совпало с запросом
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест отказа авторизации на HTTP-прокси
 *
 * @details Клиент предъявляет заведомо неверный пароль, прокси отклоняет пару
 *          имя/пароль вызовом 407. После исчерпания числа повторных попыток
 *          клиент обязан откликнуться неудачей подключения, а не зависнуть в
 *          ожидании ответа CONNECT
 *
 */
TEST_F(HttpProxyServerFacadeTest, AuthFailure){
	// Создаём интеграционное окружение фасада с заведомо неверным паролем
	Harness harness(awh::proto::http::auth_t::type_t::BASIC, false, this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через HTTP-прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "auth failure was not reported by the client";
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что прокси вызвал коллбэк авторизации клиента
	EXPECT_TRUE(result.authSeen);
	// Проверяем, что клиент откликнулся неудачей установки туннеля
	EXPECT_FALSE(result.connected);
	// Проверяем, что клиент не отправлял прикладные данные без установленного туннеля
	EXPECT_EQ(result.sendReturn, 0u);
}
/**
 * @brief Проверка отказов фасада сервера HTTP-прокси на недействительных вызовах
 *
 * @details Разрушение неизвестного события, прослушивание без события и
 *          повторная инициализация обязаны отказывать предсказуемо
 *
 */
TEST_F(HttpProxyServerFacadeTest, ServerRefusalsOnUnknownEvents){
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

/**
 * @brief Проверка отказа туннеля HTTP-прокси на мёртвый целевой порт
 *
 * @details Прокси слушает без конечного узла: CONNECT на порт локальной
 *          петли, где никто не слушает, обязан завершиться отказом
 *          установки туннеля штатно, а не зависанием до сторожевого таймаута
 *
 */
TEST_F(HttpProxyServerFacadeTest, TunnelDeadTargetRefused){
	// Порт прослушивания прокси на локальной петле
	const uint16_t proxyPort = this->pickPort();
	// Мёртвый порт назначения: никто на нём не слушает
	const uint16_t deadPort = this->pickPort();
	// Фасад сервера HTTP-прокси в роли прокси
	awh::server::http_proxy_t proxy;
	// Создаём событие прокси потокового транспорта
	const awh::event::id_t eid = proxy.init(awh::event::family_t::IPV4, awh::event::type_t::STREAM, awh::event::protocol_t::TCP);
	// Проверяем создание события прокси
	ASSERT_NE(eid, 0);
	// Устанавливаем протокол транспорта исходящих соединений прокси
	proxy.targetTransport(awh::event::type_t::STREAM, awh::event::protocol_t::TCP);
	// Устанавливаем хост прокси на локальной петле
	proxy.setHost("127.0.0.1");
	// Устанавливаем порт прослушивания прокси
	proxy.setPort(proxyPort);
	// Итог отказа туннеля на мёртвую цель
	struct outcome_t {
		// Прогон прерван сторожевым таймаутом
		bool timedOut = false;
		// Сырой ответ прокси на CONNECT
		std::string wire;
	};
	// Итог проверки
	outcome_t outcome;
	// Флаг однократной остановки цикла
	std::atomic <bool> finishing{false};
	/**
	 * Устанавливаем функцию обратного вызова статуса прокси
	 */
	proxy.on <void (const awh::event::status_t)> ("status", [&proxy](const awh::event::status_t status) noexcept -> void {
		// Если прокси запущен, переводим его в прослушивание входящих соединений
		if(status == awh::event::status_t::LAUNCHED)
			// Переводим прокси в режим прослушивания входящих соединений
			proxy.listen(100);
	}, _1);
	/**
	 * Устанавливаем функцию обратного вызова приёма подключения клиента прокси
	 */
	proxy.on <void (const awh::event::id_t, const awh::event::id_t)> ("accept", [&proxy](const awh::event::id_t, const awh::event::id_t cid) noexcept -> void {
		// Устанавливаем опции принятого клиента
		proxy.setOptions(cid, (awh::event::options::NO_SIGPIPE | awh::event::options::NO_IO_BLOCK | awh::event::options::TCP_NO_DELAY));
	}, _1, _2);
	// Обещание завершения работы фонового потока цикла событий
	std::promise <void> finished;
	// Ожидание завершения работы фонового потока цикла событий
	std::future <void> waiter = finished.get_future();
	// Запускаем прокси-лаунчер в фоновом потоке (start блокирует до остановки цикла)
	std::thread worker([&proxy, &finished]() noexcept {
		// Запускаем цикл событий прокси (блокирует поток до вызова stop)
		proxy.start();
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
	limit.tv_sec = 10;
	// Устанавливаем срок ожидания ответа прокси сырым клиентом
	::setsockopt(handle, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast <const char *> (&limit), sizeof(limit));
	// Формируем запрос CONNECT на мёртвый порт назначения
	const std::string request = "CONNECT 127.0.0.1:" + std::to_string(deadPort) + " HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(deadPort) + "\r\n\r\n";
	// Отправляем запрос CONNECT прокси
	ASSERT_EQ(::send(handle, request.data(), request.size(), 0), static_cast <ssize_t> (request.size()));
	// Буфер чтения ответа прокси
	char buffer[512];
	// Читаем ответ прокси на CONNECT
	const ssize_t received = ::recv(handle, buffer, sizeof(buffer), 0);
	// Если ответ прочитан, запоминаем его проводную форму
	if(received > 0)
		// Запоминаем проводной ответ прокси
		outcome.wire.assign(buffer, static_cast <size_t> (received));
	// Закрываем сырой дескриптор клиента проверки
	::close(handle);
	// Ожидаемое состояние флага завершения
	bool expected = false;
	// Атомарно захватываем однократное завершение проверки
	if(finishing.compare_exchange_strong(expected, true))
		// Останавливаем работу цикла событий прокси
		proxy.stop();
	// Ожидаем завершения проверки в пределах сторожевого таймаута
	if(waiter.wait_for(std::chrono::milliseconds(20000)) == std::future_status::timeout){
		// Помечаем прерывание проверки сторожевым таймаутом
		outcome.timedOut = true;
		// Будим цикл событий прокси для завершения фонового потока
		proxy.stop();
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
	ASSERT_FALSE(outcome.timedOut) << "dead target tunnel check timed out";
	// Проводной ответ прокси обязан быть ошибкой, а не успешным туннелем
	ASSERT_EQ(outcome.wire.find("HTTP/1.1 200"), std::string::npos);
}

/**
 * @brief Проверка повторного разрушения события сервера HTTP-прокси
 *
 * @details Повторное разрушение снятого события и неизвестного события
 *          обязано оставаться безопасным многократно
 *
 */
TEST_F(HttpProxyServerFacadeTest, ServerRepeatedDestroySafe){
	// Создаём фасад сервера HTTP-прокси без запуска
	awh::server::http_proxy_t server;
	// Инициализируем событие сервера четвёртой версии адресации
	const awh::event::id_t eid = server.init(awh::event::family_t::IPV4, awh::event::type_t::STREAM, awh::event::protocol_t::TCP);
	// Событие сервера обязано быть создано с положительным идентификатором
	ASSERT_GT(eid, 0);
	// Первое разрушение созданного события обязано быть безопасным
	server.destroy(eid);
	// Повторное разрушение снятого события обязано быть безопасным
	server.destroy(eid);
	// Третье разрушение снятого события обязано быть безопасным
	server.destroy(eid);
	// Повторное разрушение неизвестного события обязано быть безопасным
	server.destroy(424242);
}

/**
 * @brief Проверка заглушек прямого обмена сервера HTTP-прокси
 *
 * @details Приём, отправка и перемешивание байтов на фасаде прокси ведутся
 *          протокольными фронтами, поэтому прямые методы обязаны честно
 *          отказывать, а пауза и возобновление неизвестного пира — пустовать
 *
 */
TEST_F(HttpProxyServerFacadeTest, ServerDirectStubRefusals){
	// Создаём фасад сервера HTTP-прокси без запуска
	awh::server::http_proxy_t server;
	// Прямой приём байтов обязан отказать предсказуемо
	ASSERT_FALSE(server.recv(424242));
	// Повторный прямой приём обязан отказать так же
	ASSERT_FALSE(server.recv(424242));
	// Прямая отправка байтов обязана вернуть нуль
	ASSERT_EQ(server.send(424242, "data", 4), 0U);
	// Повторная прямая отправка обязана вернуть нуль
	ASSERT_EQ(server.send(424242, "data", 4), 0U);
	// Перемешивание неизвестных событий обязано отказать
	ASSERT_FALSE(server.splice(424242, 424243));
	// Пауза неизвестного пира обязана отказать
	ASSERT_FALSE(server.pause(424242));
	// Возобновление неизвестного пира обязано отказать
	ASSERT_FALSE(server.resume(424242));
	// Устанавливаем строгий режим проверки учётных данных
	server.mode(awh::proto::http::auth_t::mode_t::STRICT);
	// Повторно устанавливаем совместимый режим проверки учётных данных
	server.mode(awh::proto::http::auth_t::mode_t::SIMPLE);
	// Устанавливаем пустой набор функций обратного вызова
	server.callback(awh::Callback());
	// Повторно устанавливаем пустой набор функций обратного вызова
	server.callback(awh::Callback());
	// Устанавливаем извлечение ключа авторизации из строки учётных данных
	server.callbackExtractKey([](const std::string & credentials) noexcept -> std::string {
		// Выводим извлечённый из учётных данных ключ
		return credentials;
	});
	// Снимаем извлечение ключа авторизации пустой функцией
	server.callbackExtractKey({});
	// Прямой приём после настройки обязан продолжать отказывать
	ASSERT_FALSE(server.recv(424242));
}

/**
 * @brief Проверка заглушек прямого обмена сервера SOCKS5
 *
 * @details Приём, отправка и перемешивание байтов на фасаде SOCKS5 ведутся
 *          протоколами пиров, поэтому прямые методы обязаны честно отказывать
 *
 */
TEST_F(HttpProxyServerFacadeTest, Socks5DirectStubRefusals){
	// Создаём фасад сервера SOCKS5 без запуска
	awh::server::socks5_t server;
	// Прямой приём байтов обязан отказать предсказуемо
	ASSERT_FALSE(server.recv(424242));
	// Повторный прямой приём обязан отказать так же
	ASSERT_FALSE(server.recv(424242));
	// Прямая отправка байтов обязана вернуть нуль
	ASSERT_EQ(server.send(424242, "data", 4), 0U);
	// Перемешивание неизвестных событий обязано отказать
	ASSERT_FALSE(server.splice(424242, 424243));
	// Установка адреса незаведённого события обязана отказать
	ASSERT_FALSE(server.setAddress(awh::event::address_t::IPV4, nullptr));
	// Установка адреса неизвестного события обязана отказать
	ASSERT_FALSE(server.setAddress(424242, awh::event::address_t::IPV4, nullptr));
	// Повторная установка адреса неизвестного события обязана отказать
	ASSERT_FALSE(server.setAddress(424242, awh::event::address_t::IPV4, "127.0.0.1"));
	// Устанавливаем пустой набор функций обратного вызова
	server.callback(awh::Callback());
	// Повторно устанавливаем пустой набор функций обратного вызова
	server.callback(awh::Callback());
	// Прямой приём после настройки обязан продолжать отказывать
	ASSERT_FALSE(server.recv(424242));
}

/**
 * @brief Проверка конструкторов сервера HTTP-прокси без запуска
 *
 * @details Сервер, заведённый только с шаблоном контекста и с обоими
 *          доводами, обязан создаваться и разрушать неизвестные события
 *          без запущенного цикла событий
 *
 */
TEST_F(HttpProxyServerFacadeTest, ServerProxyCtorFormsSafe){
	// Создаём DNS-резолвер сервера (обязан переживать фасад сервера)
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Создаём сервер HTTP-прокси только с шаблоном контекста
	awh::server::http_proxy_t withTls(4242);
	// Создаём сервер HTTP-прокси с обоими доводами
	awh::server::http_proxy_t withBoth(4242, &dns);
	// Разрушение неизвестного события сервера с шаблоном обязано быть безопасным
	withTls.destroy(424242);
	// Разрушение неизвестного события сервера с обоими доводами обязано быть безопасным
	withBoth.destroy(424242);
	// Прослушивание сервера с шаблоном без события обязано отказать
	ASSERT_FALSE(withTls.listen(100));
	// Прослушивание сервера с обоими доводами без события обязано отказать
	ASSERT_FALSE(withBoth.listen(100));
}

/**
 * Возвращаем макросы, снятые перед проверками выше
 */
#include "../../../../include/sys/macro/restore.hpp"

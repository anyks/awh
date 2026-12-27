/**
 * @file common.cpp
 * @date 2026-12-02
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
 * @brief Общие средства примеров сервера HTTP-прокси — запуск HTTP/1.1,
 *        HTTP/2 и HTTP/3 в режимах CONNECT и FORWARD
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файлы модуля
 */
#include "common.hpp"

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../../../include/proto/quic/params.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем пространство имён placeholders
 */
using namespace placeholders;

/**
 * @brief Пространство имён примеров
 *
 */
namespace sample {
	/**
	 * @brief Пространство имён примеров сервера
	 *
	 */
	namespace server {
		/**
		 * @brief Пространство имён примеров сервера HTTP-прокси
		 *
		 */
		namespace proxy {
			/**
			 * @brief Класс объекта исполнителя
			 *
			 */
			typedef class Executor {
				private:
					// Режим демонстрации прокси
					mode_t _mode;
				private:
					/**
					 * @brief Метод вывода подсказки по проверке прокси
					 *
					 * @param port порт прослушивания прокси
					 *
					 */
					void hint(const uint16_t port) const noexcept {
						// Если демонстрируется туннель CONNECT
						if(this->_mode == mode_t::CONNECT)
							// Выводим команду проверки туннеля через curl
							log::print("Check CONNECT: curl -x http://user:pass@127.0.0.1:%u https://example.com/", log::flag_t::INFO, port);
						// Если демонстрируется пересылка запросов
						else
							// Выводим команду проверки пересылки через curl
							log::print("Check FORWARD: curl -x http://user:pass@127.0.0.1:%u http://example.com/", log::flag_t::INFO, port);
					}
				public:
					/**
					 * @brief Метод обработки события подключения клиента
					 *
					 * @param eid   идентификатор сервера
					 * @param cid   идентификатор клиента
					 * @param proxy объект прокси-сервера
					 *
					 */
					void accept([[maybe_unused]] const event::id_t eid, const event::id_t cid, awh::server::http_proxy_t * proxy) noexcept {
						// Записываем в лог адрес подключившегося клиента
						log::print("Client connected: %s:%d", log::flag_t::INFO, proxy->getAddress(cid, event::address_t::IPV4).c_str(), proxy->getPort(cid));
					}
					/**
					 * @brief Метод обработки события установки соединения с целевым узлом
					 *
					 * @param eid идентификатор сервера
					 * @param cid идентификатор клиента
					 * @param ok  признак успешного соединения
					 *
					 */
					void connect([[maybe_unused]] const event::id_t eid, const event::id_t cid, const bool ok) noexcept {
						// Записываем в лог результат установки туннеля
						log::print("Tunnel for client %u: %s", log::flag_t::INFO, cid, (ok ? "established" : "failed"));
					}
					/**
					 * @brief Метод обработки события готовности сервера к работе
					 *
					 * @param eid    идентификатор сервера
					 * @param family семейство адресов сервера
					 * @param domain доменное имя сервера
					 * @param ip     IP-адрес сервера
					 * @param proxy  объект прокси-сервера
					 *
					 */
					void ready([[maybe_unused]] const event::id_t eid, [[maybe_unused]] const event::family_t family, const string & domain, const string & ip, awh::server::http_proxy_t * proxy) noexcept {
						// Записываем в лог готовность прокси к приёму соединений
						log::print("HTTP proxy is ready: %s (%s:%d)", log::flag_t::INFO, domain.c_str(), ip.c_str(), proxy->getPort());
						// Выводим подсказку по проверке режима
						this->hint(proxy->getPort());
					}
					/**
					 * @brief Метод обработки событий изменения статуса сервера
					 *
					 * @param status новый статус сервера
					 * @param proxy  объект прокси-сервера
					 *
					 */
					void status(const event::status_t status, awh::server::http_proxy_t * proxy) noexcept {
						/**
						 * Определяем состояние сервера
						 */
						switch(static_cast <uint8_t> (status)){
							// Если сервер запущен
							case static_cast <uint8_t> (event::status_t::LAUNCHED): {
								// Запускаем прослушивание сервера на порту
								if(!proxy->listen(100))
									// Записываем ошибку в лог
									log::print("Failed to listen on port %d", log::flag_t::WARNING, proxy->getPort());
								// Если прослушивание запущено, выводим сообщение об успехе
								else log::print("Listening on port %d", log::flag_t::INFO, proxy->getPort());
							} break;
							// Если сервер остановлен
							case static_cast <uint8_t> (event::status_t::DESTROYED):
								// Записываем в лог сообщение об остановке сервера
								log::print("HTTP proxy destroyed", log::flag_t::INFO);
							break;
						}
					}
					/**
					 * @brief Метод обработки ошибок сервера
					 *
					 * @param eid     идентификатор сервера
					 * @param error   код ошибки
					 * @param message сообщение об ошибке
					 *
					 */
					void error([[maybe_unused]] const event::id_t eid, [[maybe_unused]] const event::error_t error, const string & message, [[maybe_unused]] void * ctx) noexcept {
						// Записываем ошибку в лог
						log::print("HTTP proxy error: %s", log::flag_t::CRITICAL, message.c_str());
					}
				public:
					/**
					 * @brief Конструктор класса "Executor"
					 *
					 * @param mode режим демонстрации
					 *
					 */
					explicit Executor(const mode_t mode) noexcept : _mode(mode) {}
			} executor_t;

			/**
			 * @brief Функция настройки общих параметров фасада прокси
			 *
			 * @param proxy объект прокси-сервера
			 * @param mode  режим демонстрации
			 *
			 */
			static __AWH_INLINE__ void configure(awh::server::http_proxy_t & proxy, const mode_t mode) noexcept {
				// Устанавливаем схему авторизации Basic для клиентов прокси
				proxy.scheme(proto::http::auth_t::type_t::BASIC);
				// Регистрируем проверку пары имя/пароль клиентов прокси
				proxy.callbackCheckUser([](const string & user, const string & pass) noexcept -> bool {
					// Возвращаем результат сверки предъявленной пары с эталонной
					return ((user == "user") && (pass == "pass"));
				});
				/*
				// Устанавливаем выход через вышестоящий HTTP-прокси
				proxy.upstream(awh::server::http_proxy_t::upstream_type_t::HTTP, "127.0.0.1", 8080);
				// Устанавливаем учётные данные вышестоящего прокси
				proxy.upstreamUser("user", "pass");
				*/
				// Если демонстрируется пересылка — описываем её в логе
				if(mode == mode_t::FORWARD)
					// Записываем подсказку режима пересылки
					log::print("FORWARD mode: the proxy accepts absolute-form requests", log::flag_t::INFO);
				// Иначе описываем туннель CONNECT
				else
					// Записываем подсказку режима туннеля
					log::print("CONNECT mode: the proxy builds tunnels to target nodes", log::flag_t::INFO);
			}

			/**
			 * @brief Функция запуска примера HTTP/1.1 без транспортного шифрования
			 *
			 * @param mode   режим демонстрации
			 * @param port   порт прослушивания прокси
			 * @param listen протокол транспорта приёма клиентов (TCP либо SCTP)
			 * @param target протокол транспорта исходящих соединений к целевым узлам (TCP либо SCTP)
			 * @return       код выхода из приложения
			 *
			 */
			int32_t http(const mode_t mode, const uint16_t port, const event::protocol_t listen, const event::protocol_t target) noexcept {
				// Создаём объект исполнителя для обработки событий сервера
				executor_t executor(mode);
				// Создаём объект DNS-резолвера
				unit::dns_t dns(event::family_t::IPV4);
				// Создаём объект HTTP-прокси-сервера с резолвером имён целевых узлов
				awh::server::http_proxy_t proxy(&dns);
				// Устанавливаем список поддерживаемых DNS-серверов
				dns.setServers(vector <string> {"77.88.8.8", "77.88.8.1"});
				// Устанавливаем имя кластера для сервера
				proxy.clusterName("ANYKS");
				// Устанавливаем количество вокеров кластера для сервера
				proxy.clusterCount(4);
				// Включаем режим кластера для сервера
				proxy.clusterMode(event::mode_t::ENABLED);
				// Устанавливаем транспорт исходящих соединений к целевым узлам
				proxy.targetTransport(event::type_t::STREAM, target);
				// Создаём событие сервера и сохраняем его идентификатор
				const event::id_t eid = proxy.init(event::family_t::IPV4, event::type_t::STREAM, listen);
				// Устананавливаем опции события
				if(proxy.setOptions(eid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::REUSE_PORT | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY))
					// Записываем в лог сообщение об успешной установке опций события
					cout << " Successfully set event options!" << endl;
				// Записываем ошибку в лог установки опций события
				else cout << " Failed to set event options!" << endl;
				// Настраиваем общие параметры фасада
				configure(proxy, mode);
				// Устанавливаем порт и хост сервера
				if(proxy.setPort(port) && proxy.setHost("0.0.0.0")){
					// Устанавливаем таймаут сервера на чтение данных 6 секунд
					proxy.setTimeout(eid, event::action_t::READ, 6000);
					// Регистрируем функцию обратного вызова на событие изменения статуса сервера
					proxy.on <void (const event::status_t)> ("status", &executor_t::status, &executor, _1, &proxy);
					// Регистрируем функцию обратного вызова на событие подключения клиента к серверу
					proxy.on <void (const event::id_t, const event::id_t)> ("accept", &executor_t::accept, &executor, _1, _2, &proxy);
					// Регистрируем функцию обратного вызова на событие установки туннеля к целевому узлу
					proxy.on <void (const event::id_t, const event::id_t, const bool)> ("connect", &executor_t::connect, &executor, _1, _2, _3);
					// Регистрируем функцию обратного вызова на событие готовности сервера к работе
					proxy.on <void (const event::id_t, const event::family_t, const string &, const string &)> ("ready", &executor_t::ready, &executor, _1, _2, _3, _4, &proxy);
					// Регистрируем функцию обратного вызова на событие ошибок сервера
					proxy.on <void (const event::id_t, const event::error_t, const string &, void *)> ("error", &executor_t::error, &executor, _1, _2, _3, _4);
					// Запускаем событие сервера
					proxy.start();
				}
				// Возвращаем результат
				return EXIT_SUCCESS;
			}
			/**
			 * @brief Функция запуска примера HTTP/2 поверх TLS
			 *
			 * @param mode   режим демонстрации
			 * @param port   порт прослушивания прокси
			 * @param cert   путь к сертификату сервера
			 * @param key    путь к приватному ключу сервера
			 * @param listen протокол транспорта приёма клиентов (TCP либо SCTP)
			 * @param target протокол транспорта исходящих соединений к целевым узлам (TCP либо SCTP)
			 * @return       код выхода из приложения
			 *
			 */
			int32_t http2(const mode_t mode, const uint16_t port, const string & cert, const string & key, const event::protocol_t listen, const event::protocol_t target) noexcept {
				// Создаём объект исполнителя для обработки событий сервера
				executor_t executor(mode);
				// Создаём объект DNS-резолвера
				unit::dns_t dns(event::family_t::IPV4);
				// Регистрируем шаблон контекста безопасности для транспорта приёма
				const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, listen);
				// Если шаблон контекста безопасности не создан
				if(cts == 0){
					// Записываем в лог сообщение об ошибке
					log::print("TLS security context is not created", log::flag_t::CRITICAL);
					// Выходим из приложения с ошибкой
					return EXIT_FAILURE;
				}
				// Устанавливаем список поддерживаемых ALPN-протоколов
				tls::coder::alpn::set(cts, {{0, "h2"}, {1, "http/1.1"}});
				// Устанавливаем сертификат сервера
				tls::coder::certificate::set(cts, cert);
				// Устанавливаем приватный ключ сервера
				tls::coder::certificate::privateKey(cts, key);
				// Снимаем требование клиентского сертификата
				tls::coder::sni::validate(cts, false);
				// Создаём объект HTTP-прокси-сервера на шаблоне контекста безопасности
				awh::server::http_proxy_t proxy(cts, &dns);
				// Устанавливаем список поддерживаемых DNS-серверов
				dns.setServers(vector <string> {"77.88.8.8", "77.88.8.1"});
				// Устанавливаем имя кластера для сервера
				proxy.clusterName("ANYKS");
				// Устанавливаем количество вокеров кластера для сервера
				proxy.clusterCount(4);
				// Включаем режим кластера для сервера
				proxy.clusterMode(event::mode_t::ENABLED);
				// Устанавливаем транспорт исходящих соединений к целевым узлам
				proxy.targetTransport(event::type_t::STREAM, target);
				// Создаём событие сервера и сохраняем его идентификатор
				const event::id_t eid = proxy.init(event::family_t::IPV4, event::type_t::STREAM, listen);
				// Устананавливаем опции события
				if(proxy.setOptions(eid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::REUSE_PORT | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY))
					// Записываем в лог сообщение об успешной установке опций события
					cout << " Successfully set event options!" << endl;
				// Записываем ошибку в лог установки опций события
				else cout << " Failed to set event options!" << endl;
				// Настраиваем общие параметры фасада
				configure(proxy, mode);
				// Устанавливаем порт и хост сервера
				if(proxy.setPort(port) && proxy.setHost("0.0.0.0")){
					// Устанавливаем таймаут сервера на чтение данных 6 секунд
					proxy.setTimeout(eid, event::action_t::READ, 6000);
					// Регистрируем функцию обратного вызова на событие изменения статуса сервера
					proxy.on <void (const event::status_t)> ("status", &executor_t::status, &executor, _1, &proxy);
					// Регистрируем функцию обратного вызова на событие подключения клиента к серверу
					proxy.on <void (const event::id_t, const event::id_t)> ("accept", &executor_t::accept, &executor, _1, _2, &proxy);
					// Регистрируем функцию обратного вызова на событие установки туннеля к целевому узлу
					proxy.on <void (const event::id_t, const event::id_t, const bool)> ("connect", &executor_t::connect, &executor, _1, _2, _3);
					// Регистрируем функцию обратного вызова на событие готовности сервера к работе
					proxy.on <void (const event::id_t, const event::family_t, const string &, const string &)> ("ready", &executor_t::ready, &executor, _1, _2, _3, _4, &proxy);
					// Регистрируем функцию обратного вызова на событие ошибок сервера
					proxy.on <void (const event::id_t, const event::error_t, const string &, void *)> ("error", &executor_t::error, &executor, _1, _2, _3, _4);
					// Запускаем событие сервера
					proxy.start();
				}
				// Возвращаем результат
				return EXIT_SUCCESS;
			}
			/**
			 * @brief Функция запуска примера HTTP/3 поверх QUIC
			 *
			 * @param mode режим демонстрации
			 * @param port порт прослушивания прокси
			 * @param cert путь к сертификату сервера
			 * @param key  путь к приватному ключу сервера
			 * @return     код выхода из приложения
			 *
			 */
			int32_t http3(const mode_t mode, const uint16_t port, const string & cert, const string & key) noexcept {
				// Создаём объект исполнителя для обработки событий сервера
				executor_t executor(mode);
				// Создаём объект DNS-резолвера
				unit::dns_t dns(event::family_t::IPV4);
				// Регистрируем шаблон контекста безопасности для транспорта QUIC
				const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::QUIC);
				// Если шаблон контекста безопасности не создан
				if(cts == 0){
					// Записываем в лог сообщение об ошибке
					log::print("QUIC security context is not created", log::flag_t::CRITICAL);
					// Выходим из приложения с ошибкой
					return EXIT_FAILURE;
				}
				// Устанавливаем список поддерживаемых ALPN-протоколов (RFC 9001 §8.1)
				tls::coder::alpn::set(cts, {tls::coder::alpn_t{0, "h3"}});
				// Устанавливаем сертификат сервера
				tls::coder::certificate::set(cts, cert);
				// Устанавливаем приватный ключ сервера
				tls::coder::certificate::privateKey(cts, key);
				// Снимаем требование клиентского сертификата
				tls::coder::sni::validate(cts, false);
				// Создаём объект HTTP-прокси-сервера на шаблоне контекста безопасности
				awh::server::http_proxy_t proxy(cts, &dns);
				// Устанавливаем список поддерживаемых DNS-серверов
				dns.setServers(vector <string> {"77.88.8.8", "77.88.8.1"});
				// Создаём событие сервера транспорта QUIC поверх UDP
				proxy.init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::QUIC);
				// Локальные транспортные параметры соединений QUIC (RFC 9000 §7.4)
				proto::quic::params::params_t params;
				// Устанавливаем таймаут простоя соединения в миллисекундах
				params.maxIdleTimeout = 30000;
				// Устанавливаем лимит данных соединения
				params.initialMaxData = 1048576;
				// Устанавливаем лимит числа однонаправленных потоков
				params.initialMaxStreamsUni = 100;
				// Устанавливаем лимит числа двунаправленных потоков
				params.initialMaxStreamsBidi = 100;
				// Устанавливаем предельный размер принимаемой датаграммы приложения (RFC 9221 §3)
				params.maxDatagramFrameSize = 1200;
				// Устанавливаем лимит данных однонаправленных потоков
				params.initialMaxStreamDataUni = 262144;
				// Устанавливаем лимит данных локально инициируемых двунаправленных потоков
				params.initialMaxStreamDataBidiLocal = 262144;
				// Устанавливаем лимит данных удалённо инициируемых двунаправленных потоков
				params.initialMaxStreamDataBidiRemote = 262144;
				// Устанавливаем локальные транспортные параметры соединений QUIC
				proxy.params(params);
				/**
				* Настройки кластера задаются ПОСЛЕ init(): фасад маршрутизирует вызовы на
				* юнит QUIC только когда протокол транспорта уже установлен методом init()
				*/
				// Устанавливаем имя кластера для сервера
				proxy.clusterName("ANYKS");
				// Устанавливаем количество вокеров кластера для сервера
				proxy.clusterCount(4);
				// Включаем режим кластера для сервера
				proxy.clusterMode(event::mode_t::ENABLED);
				// Настраиваем общие параметры фасада
				configure(proxy, mode);
				// Устанавливаем порт и хост сервера: порт один на весь кластер
				if(proxy.setPort(port) && proxy.setHost("127.0.0.1")){
					// Регистрируем функцию обратного вызова на событие изменения статуса сервера
					proxy.on <void (const event::status_t)> ("status", &executor_t::status, &executor, _1, &proxy);
					// Регистрируем функцию обратного вызова на событие подключения клиента к серверу
					proxy.on <void (const event::id_t, const event::id_t)> ("accept", &executor_t::accept, &executor, _1, _2, &proxy);
					// Регистрируем функцию обратного вызова на событие установки туннеля к целевому узлу
					proxy.on <void (const event::id_t, const event::id_t, const bool)> ("connect", &executor_t::connect, &executor, _1, _2, _3);
					// Регистрируем функцию обратного вызова на событие готовности сервера к работе
					proxy.on <void (const event::id_t, const event::family_t, const string &, const string &)> ("ready", &executor_t::ready, &executor, _1, _2, _3, _4, &proxy);
					// Регистрируем функцию обратного вызова на событие ошибок сервера
					proxy.on <void (const event::id_t, const event::error_t, const string &, void *)> ("error", &executor_t::error, &executor, _1, _2, _3, _4);
					// Запускаем событие сервера
					proxy.start();
				}
				// Возвращаем результат
				return EXIT_SUCCESS;
			}
			/**
			 * @brief Функция запуска примера HTTP/3 поверх SCTP SOCK_SEQPACKET
			 *
			 * @param mode   режим демонстрации
			 * @param port   порт прослушивания прокси
			 * @param target протокол транспорта исходящих соединений к целевым узлам (TCP либо SCTP)
			 * @return       код выхода из приложения
			 *
			 */
			int32_t http3sctp(const mode_t mode, const uint16_t port, const event::protocol_t target) noexcept {
				// Создаём объект исполнителя для обработки событий сервера
				executor_t executor(mode);
				// Создаём объект DNS-резолвера
				unit::dns_t dns(event::family_t::IPV4);
				// Создаём объект HTTP-прокси-сервера с резолвером имён целевых узлов
				awh::server::http_proxy_t proxy(&dns);
				// Устанавливаем список поддерживаемых DNS-серверов
				dns.setServers(vector <string> {"77.88.8.8", "77.88.8.1"});
				// Устанавливаем транспорт исходящих соединений к целевым узлам
				proxy.targetTransport(event::type_t::STREAM, target);
				// Создаём событие сервера ассоциации SCTP SOCK_SEQPACKET
				const event::id_t eid = proxy.init(event::family_t::IPV4, event::type_t::SEQPACKET, event::protocol_t::SCTP);
				// Если событие не создано — завершаем работу с ошибкой
				if(eid == 0){
					// Записываем в лог сообщение об ошибке создания события
					log::print("SCTP server event is not created", log::flag_t::CRITICAL);
					// Выходим из приложения с ошибкой
					return EXIT_FAILURE;
				}
				// Устанавливаем опции события
				if(proxy.setOptions(eid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::REUSE_PORT | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY))
					// Записываем в лог сообщение об успешной установке опций события
					cout << " Successfully set event options!" << endl;
				// Записываем ошибку в лог установки опций события
				else cout << " Failed to set event options!" << endl;
				// Настраиваем общие параметры фасада
				configure(proxy, mode);
				// Устанавливаем порт и хост сервера
				if(proxy.setPort(port) && proxy.setHost("0.0.0.0")){
					// Устанавливаем таймаут сервера на чтение данных 6 секунд
					proxy.setTimeout(eid, event::action_t::READ, 6000);
					// Регистрируем функцию обратного вызова на событие изменения статуса сервера
					proxy.on <void (const event::status_t)> ("status", &executor_t::status, &executor, _1, &proxy);
					// Регистрируем функцию обратного вызова на событие подключения клиента к серверу
					proxy.on <void (const event::id_t, const event::id_t)> ("accept", &executor_t::accept, &executor, _1, _2, &proxy);
					// Регистрируем функцию обратного вызова на событие установки туннеля к целевому узлу
					proxy.on <void (const event::id_t, const event::id_t, const bool)> ("connect", &executor_t::connect, &executor, _1, _2, _3);
					// Регистрируем функцию обратного вызова на событие готовности сервера к работе
					proxy.on <void (const event::id_t, const event::family_t, const string &, const string &)> ("ready", &executor_t::ready, &executor, _1, _2, _3, _4, &proxy);
					// Регистрируем функцию обратного вызова на событие ошибок сервера
					proxy.on <void (const event::id_t, const event::error_t, const string &, void *)> ("error", &executor_t::error, &executor, _1, _2, _3, _4);
					// Запускаем событие сервера
					proxy.start();
				}
				// Возвращаем результат
				return EXIT_SUCCESS;
			}
		};
	};
};

/**
 * @file common.cpp
 * @date 2026-12-03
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
 * @brief Общие средства примеров клиента HTTP-прокси — HTTP/1.1, HTTP/2 и HTTP/3
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файл модуля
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
	 * @brief Пространство имён примеров клиента
	 *
	 */
	namespace client {
		/**
		 * @brief Пространство имён примеров клиента HTTP-прокси
		 *
		 */
		namespace proxy {
			/**
			 * @brief Класс объекта исполнителя
			 *
			 */
			typedef class Executor {
				private:
					// Целевой хост прикладного запроса
					string _target;
					// Полученный ответ прикладного запроса
					string _response;
				private:
					// Режим работы прокси
					proto::http::proxy::client_t::mode_t _mode;
				public:
					/**
					 * @brief Метод обработки событий изменения статуса клиента
					 *
					 * @param status новый статус клиента
					 * @param client объект клиента
					 *
					 */
					void status(const event::status_t status, [[maybe_unused]] awh::client::http_proxy_t * client) noexcept {
						/**
						 * Определяем состояние клиента
						 */
						switch(static_cast <uint8_t> (status)){
							// Клиент запущен
							case static_cast <uint8_t> (event::status_t::LAUNCHED):
								// Выводим сообщение о запуске клиента
								log::print("HTTP proxy client launched", log::flag_t::INFO);
							break;
							// Клиент остановлен
							case static_cast <uint8_t> (event::status_t::DESTROYED):
								// Выводим сообщение об остановке клиента
								log::print("HTTP proxy client destroyed", log::flag_t::INFO);
							break;
						}
					}
					/**
					 * @brief Метод обработки события готовности клиента к работе
					 *
					 * @param family семейство адресов клиента
					 * @param domain доменное имя клиента
					 * @param ip     IP-адрес клиента
					 *
					 */
					void ready([[maybe_unused]] const event::family_t family, const string & domain, const string & ip) noexcept {
						// Выводим результат разрешения адреса прокси
						log::print("Proxy resolved: %s (%s), family=%u", log::flag_t::INFO, domain.c_str(), ip.c_str(), static_cast <uint16_t> (family));
					}
				public:
					/**
					 * @brief Метод обработки события подключения к прокси
					 *
					 * @param ok     результат подключения
					 * @param client объект клиента
					 *
					 */
					void connect(const bool ok, awh::client::http_proxy_t * client) noexcept {
						// Если подключение не выполнено, завершаем работу
						if(!ok){
							// Выводим сообщение об ошибке подключения
							log::print("Proxy connection failed", log::flag_t::CRITICAL);
							// Останавливаем событие клиента
							client->stop();
							// Завершаем работу метода
							return;
						}
						// Формируем прикладной запрос к целевому хосту
						const string request = string("GET / HTTP/1.1\r\nHost: ") + this->_target +
							"\r\nConnection: close\r\nUser-Agent: awh-httpproxy-sample/1.0\r\n\r\n";
						// Если отправка запроса не выполнена, выводим сообщение об ошибке
						if(client->send(request.data(), request.size()) == 0)
							// Выводим сообщение об ошибке отправки запроса
							log::print("Failed to send request", log::flag_t::CRITICAL);
						// Если отправка запроса выполнена, выводим сообщение об успехе
						else log::print("Request sent through proxy", log::flag_t::INFO);
					}
					/**
					 * @brief Метод обработки чтения данных клиентом
					 *
					 * @param data   бинарный буфер данных
					 * @param size   размер данных
					 * @param client объект клиента
					 *
					 */
					void read(const uint8_t * data, const size_t size, awh::client::http_proxy_t * client) noexcept {
						// Если данные не получены, завершаем работу метода
						if(size == 0)
							// Завершаем работу метода
							return;
						// Выводим полученные данные в стандартный поток
						cout.write(reinterpret_cast <const char *> (data), static_cast <streamsize> (size));
						// Сбрасываем стандартный поток
						cout.flush();
						// Сохраняем полученные данные для определения завершения туннеля
						this->_response.append(reinterpret_cast <const char *> (data), size);
						// Если в туннеле получен заголовок ответа, останавливаем клиент
						if((this->_mode == proto::http::proxy::client_t::mode_t::TUNNEL) && (this->_response.find("\r\n\r\n") != string::npos))
							// Останавливаем событие клиента
							client->stop();
					}
					/**
					 * @brief Метод обработки ответа прокси
					 *
					 * @param code    код ответа
					 * @param headers заголовки ответа
					 *
					 */
					void response(const uint16_t code, const vector <pair <string, string>> & headers) noexcept {
						// Выводим код ответа прокси
						log::print("Proxy response: %u", log::flag_t::INFO, code);
						/**
						 * Перебираем заголовки ответа
						 */
						for(const auto & header : headers)
							// Выводим заголовок ответа в лог
							log::print("%s: %s", log::flag_t::INFO, header.first.c_str(), header.second.c_str());
					}
				public:
					/**
					 * @brief Метод обработки завершения запроса
					 *
					 * @param client объект клиента
					 *
					 */
					void completed(awh::client::http_proxy_t * client) noexcept {
						// Останавливаем событие клиента
						client->stop();
					}
					/**
					 * @brief Метод обработки события записи данных клиентом
					 *
					 * @param size размер данных для записи
					 *
					 */
					void write(const size_t size) noexcept {
						// Выводим размер записанных данных в лог
						log::print("Proxy write: %zu bytes", log::flag_t::INFO, size);
					}
					/**
					 * @brief Метод обработки трейлеров ответа
					 *
					 * @param trailers трейлеры ответа
					 *
					 */
					void trailer(const vector <pair <string, string>> & trailers) noexcept {
						/**
						 * Перебираем трейлеры ответа
						 */
						for(const auto & trailer : trailers)
							// Выводим трейлер в лог
							log::print("Trailer %s: %s", log::flag_t::INFO, trailer.first.c_str(), trailer.second.c_str());
					}
					/**
					 * @brief Метод обработки ошибок клиента
					 *
					 * @param error   код ошибки
					 * @param message сообщение об ошибке
					 * @param client  объект клиента
					 *
					 */
					void error([[maybe_unused]] const event::error_t error, const string & message, awh::client::http_proxy_t * client) noexcept {
						// Выводим ошибку в лог
						log::print("Proxy error %u: %s", log::flag_t::CRITICAL, static_cast <uint16_t> (error), message.c_str());
						// Останавливаем событие клиента
						client->stop();
					}
					/**
					 * @brief Метод обработки ошибок TLS
					 *
					 * @param error   код ошибки TLS
					 * @param message сообщение об ошибке TLS
					 * @param client  объект клиента
					 *
					 */
					void errorTLS([[maybe_unused]] const tls::coder::error_t error, const string & message, awh::client::http_proxy_t * client) noexcept {
						// Выводим ошибку TLS в лог
						log::print("Proxy TLS error %u: %s", log::flag_t::CRITICAL, static_cast <uint16_t> (error), message.c_str());
						// Останавливаем событие клиента
						client->stop();
					}
				public:
					/**
					 * @brief Конструктор объекта исполнителя
					 *
					 * @param target     целевой хост прикладного запроса
					 * @param targetPort целевой порт прикладного запроса
					 * @param mode       режим работы прокси
					 *
					 */
					Executor(const string & target, const uint16_t targetPort, const proto::http::proxy::client_t::mode_t mode) noexcept :
					 _target(target + ":" + std::to_string(targetPort)), _response{""}, _mode(mode) {}
			} executor_t;

			/**
			 * @brief Функция запуска примера клиента HTTP-прокси
			 *
			 * @param version   версия HTTP
			 * @param mode      режим работы прокси
			 * @param targetTLS признак защиты TLS к целевому хосту поверх туннеля
			 * @param argc      количество аргументов командной строки
			 * @param argv      аргументы командной строки
			 * @param transport протокол транспорта до прокси (TCP либо SCTP)
			 * @return          код выхода из приложения
			 *
			 */
			int32_t run(const proto::http::version_t version, const proto::http::proxy::client_t::mode_t mode, const bool targetTLS, const int32_t argc, char ** argv, const event::protocol_t transport) noexcept {
				// Если аргументов недостаточно, выводим подсказку
				if(argc < 7){
					// Выводим формат командной строки
					log::print("Usage: proxy-host proxy-port target-host target-port user password [ca-file]", log::flag_t::WARNING);
					// Завершаем работу с ошибкой
					return EXIT_FAILURE;
				}
				// Устанавливаем хост прокси
				const string host(argv[1]);
				// Устанавливаем порт прокси
				const uint16_t port = static_cast <uint16_t> (strtoul(argv[2], nullptr, 10));
				// Устанавливаем целевой хост
				const string target(argv[3]);
				// Устанавливаем целевой порт
				const uint16_t targetPort = static_cast <uint16_t> (strtoul(argv[4], nullptr, 10));
				// Устанавливаем имя пользователя прокси
				const string user(argv[5]);
				// Устанавливаем пароль пользователя прокси
				const string password(argv[6]);
				// Устанавливаем путь к файлу центра сертификации
				const string caFile = (argc > 7 ? string(argv[7]) : "../sh/certificates/ca.pem");
				// Создаём объект исполнителя
				Executor executor(target, targetPort, mode);
				// Создаём объект DNS-резолвера
				unit::dns_t dns(event::family_t::IPV4);
				// Устанавливаем список поддерживаемых DNS-серверов
				dns.setServers(vector <string> {"77.88.8.8", "77.88.8.1"});
				// Определяем транспортный протокол по версии HTTP и заданному транспорту
				const event::protocol_t protocol = (version == proto::http::version_t::HTTP3 ? (transport == event::protocol_t::SCTP ? event::protocol_t::SCTP : event::protocol_t::QUIC) : transport);
				// Признак потоков HTTP/3 поверх ассоциации SCTP SOCK_SEQPACKET
				const bool seqpacket = ((version == proto::http::version_t::HTTP3) && (protocol == event::protocol_t::SCTP));
				// Тип сокета транспорта до прокси
				const event::type_t type = ((protocol == event::protocol_t::QUIC) ? event::type_t::DATAGRAM : (seqpacket ? event::type_t::SEQPACKET : event::type_t::STREAM));
				// Создаём контекст безопасности для HTTP/2 и HTTP/3 поверх QUIC
				const tls::coder::id_t cts = (((version == proto::http::version_t::HTTP1_1) || seqpacket) ? 0 : tls::coder::context(event::node_t::CLIENT, protocol));
				// Если контекст безопасности не создан, завершаем работу с ошибкой
				if((version != proto::http::version_t::HTTP1_1) && !seqpacket && (cts == 0)){
					// Выводим сообщение об ошибке создания контекста
					log::print("TLS context is not created", log::flag_t::CRITICAL);
					// Завершаем работу с ошибкой
					return EXIT_FAILURE;
				}
				// Если контекст безопасности создан, устанавливаем его параметры
				if(cts > 0){
					// Устанавливаем ALPN протоколы TLS
					tls::coder::alpn(cts, {{0, (version == proto::http::version_t::HTTP3 ? "h3" : "h2")}});
					// Устанавливаем доверенный центр сертификации
					tls::coder::ca(cts, caFile);
					// Устанавливаем имя хоста TLS
					tls::coder::serverNameIndication(cts, host);
					// Включаем проверку имени хоста TLS
					tls::coder::validateServerNameIndication(cts, true);
				}
				// Создаём объект клиента HTTP-прокси
				awh::client::http_proxy_t client(((cts == 0) ? 0 : tls::coder::transport(cts)), &dns);
				// Создаём контекст безопасности TLS к целевому хосту поверх туннеля
				const tls::coder::id_t ctt = (targetTLS ? tls::coder::context(event::node_t::CLIENT, event::protocol_t::TCP) : 0);
				// Если контекст безопасности к цели запрошен, но не создан — завершаем работу с ошибкой
				if(targetTLS && (ctt == 0)){
					// Выводим сообщение об ошибке создания контекста
					log::print("Target TLS context is not created", log::flag_t::CRITICAL);
					// Завершаем работу с ошибкой
					return EXIT_FAILURE;
				}
				// Если контекст безопасности к цели создан, устанавливаем его параметры
				if(ctt > 0){
					// Устанавливаем ALPN протоколы TLS к цели
					tls::coder::alpn(ctt, {{0, "http/1.1"}});
					// Устанавливаем доверенный центр сертификации цели
					tls::coder::ca(ctt, caFile);
					// Устанавливаем имя целевого хоста TLS
					tls::coder::serverNameIndication(ctt, target);
					// Включаем проверку имени целевого хоста TLS
					tls::coder::validateServerNameIndication(ctt, true);
					// Устанавливаем контекст безопасности TLS к целевому хосту поверх туннеля
					if(!client.targetTLS(tls::coder::transport(ctt))){
						// Выводим сообщение об ошибке установки контекста
						log::print("Failed to set target TLS context", log::flag_t::CRITICAL);
						// Завершаем работу с ошибкой
						return EXIT_FAILURE;
					}
				}
				// Устанавливаем версию HTTP и режим работы прокси
				client.version(version);
				// Устанавливаем режим работы прокси
				client.mode(mode);
				// Устанавливаем учётные данные прокси
				client.setUser(user, password);
				// Создаём событие клиента
				const event::id_t eid = client.init(event::family_t::IPV4, type, protocol);
				// Если событие не создано, завершаем работу с ошибкой
				if(eid == 0){
					// Выводим сообщение об ошибке создания события
					log::print("Client event is not created", log::flag_t::CRITICAL);
					// Завершаем работу с ошибкой
					return EXIT_FAILURE;
				}
				// Устанавливаем опции события
				const auto options = (
					event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR |
					event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC |
					(protocol == event::protocol_t::QUIC ? event::options::NONE : event::options::TCP_NO_DELAY)
				);
				// Применяем опции к событию клиента
				if(!client.setOptions(options)){
					// Выводим сообщение об ошибке установки опций
					log::print("Failed to set client options", log::flag_t::CRITICAL);
					// Завершаем работу с ошибкой
					return EXIT_FAILURE;
				}
				// Если используется QUIC, устанавливаем его параметры
				if(protocol == event::protocol_t::QUIC){
					// Создаём объект параметров QUIC
					proto::quic::params::params_t params;
					// Устанавливаем таймаут простоя QUIC
					params.maxIdleTimeout = 30000;
					// Устанавливаем начальный лимит данных соединения
					params.initialMaxData = 1048576;
					// Устанавливаем лимит однонаправленных потоков
					params.initialMaxStreamsUni = 100;
					// Устанавливаем лимит двунаправленных потоков
					params.initialMaxStreamsBidi = 100;
					// Устанавливаем максимальный размер дейтаграммы
					params.maxDatagramFrameSize = 1200;
					// Устанавливаем начальный лимит данных однонаправленных потоков
					params.initialMaxStreamDataUni = 262144;
					// Устанавливаем начальный лимит данных двунаправленных потоков клиента
					params.initialMaxStreamDataBidiLocal = 262144;
					// Устанавливаем начальный лимит данных двунаправленных потоков сервера
					params.initialMaxStreamDataBidiRemote = 262144;
					// Устанавливаем параметры QUIC клиента
					client.params(params);
				}
				// Устанавливаем адрес прокси и конечную точку туннеля
				if(!client.setTarget(host) || !client.setTargetPort(port) || ((mode == proto::http::proxy::client_t::mode_t::TUNNEL) && !client.endpoint(target, targetPort))){
					// Выводим сообщение об ошибке настройки цели
					log::print("Failed to configure proxy target", log::flag_t::CRITICAL);
					// Завершаем работу с ошибкой
					return EXIT_FAILURE;
				}
				// Устанавливаем таймаут клиента на чтение данных
				client.setTimeout(event::action_t::READ, 10000);
				// Регистрируем функцию обратного вызова статуса клиента
				client.on <void (const event::status_t)> ("status", &executor_t::status, &executor, _1, &client);
				// Регистрируем функцию обратного вызова готовности клиента
				client.on <void (const event::family_t, const string &, const string &)> ("ready", &executor_t::ready, &executor, _1, _2, _3);
				// Регистрируем функцию обратного вызова подключения к прокси
				client.on <void (const bool)> ("connect", &executor_t::connect, &executor, _1, &client);
				// Регистрируем функцию обратного вызова чтения данных
				client.on <void (const uint8_t *, const size_t)> ("read", &executor_t::read, &executor, _1, _2, &client);
				// Регистрируем функцию обратного вызова завершения запроса
				client.on <void ()> ("completed", &executor_t::completed, &executor, &client);
				// Регистрируем функцию обратного вызова ответа прокси
				client.on <void (const uint16_t, const vector <pair <string, string>> &)> ("response", &executor_t::response, &executor, _1, _2);
				// Регистрируем функцию обратного вызова трейлеров
				client.on <void (const vector <pair <string, string>> &)> ("trailer", &executor_t::trailer, &executor, _1);
				// Регистрируем функцию обратного вызова ошибок клиента
				client.on <void (const event::error_t, const string &)> ("error", &executor_t::error, &executor, _1, _2, &client);
				// Регистрируем функцию обратного вызова ошибок TLS
				client.on <void (const tls::coder::error_t, const string &)> ("error_tls", &executor_t::errorTLS, &executor, _1, _2, &client);
				// Регистрируем функцию обратного вызова записи данных
				client.on <void (const size_t)> ("write", &executor_t::write, &executor, _1);
				// Запускаем событие клиента
				client.start();
				// Возвращаем результат
				return EXIT_SUCCESS;
			}
		};
	};
};

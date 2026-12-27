/**
 * @file common.hpp
 * @date 2026-12-17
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
 * @brief Общие средства примеров WEB-клиента и WEB-сервера — сквозной обмен HTTP
 *        по локальной петле через оба фасада с авторизацией, сжатием и потоковой отправкой
 *
 * @copyright Copyright © 2026
 *
 */

#pragma once

/**
 * Стандартные модули
 */
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <iostream>
#include <algorithm>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fmk.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/args/args.hpp"
#include "../../../include/client/web.hpp"
#include "../../../include/server/web.hpp"
#include "../../../include/unit/notifier.hpp"
#include "../../../include/compressor/types.hpp"
#include "../../../include/proto/quic/params.hpp"
#include "../../../include/cryptography/tls/coder.hpp"
#include "../../../tests/proto/http/proxy/port.hpp"

/**
 * Подавляем системный макрос OPTIONAL заголовков MS Windows, занявший имя члена
 * перечисления Schema::value_t: обращение к нему в этом файле называет это имя
 */
#include "../../../include/sys/macro/suppress.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;
/**
 * Используем пространство имён параметров запуска
 */
using namespace awh::args;
/**
 * Используем пространство имён заполнителей связывания функций
 */
using namespace std::placeholders;

/**
 * @brief Пространство имён общих средств примеров WEB
 *
 */
namespace webdemo {
	/**
	 * @brief Режим сжатия тела ответа
	 *
	 */
	enum class codec_t : uint8_t {
		NONE   = 0x00, // Без сжатия
		GZIP   = 0x01, // Встроенный кодек GZip
		CUSTOM = 0x02  // Произвольный кодек x-rev
	};

	/**
	 * @brief Класс демонстрационного окружения фасадов WEB
	 *
	 * @details Поднимает серверный и клиентский фасады в одном процессе на локальной петле:
	 *          сервер эхом возвращает тело запроса, клиент проверяет заголовки, тело,
	 *          трейлеры и печатает итог обмена
	 *
	 */
	typedef class Demo {
		private:
			// Признак завершения обмена
			bool _done;
			// Признак отказа рукопожатия или обмена
			bool _failed;
			// Признак потоковой отправки запроса и ответа
			bool _stream;
			// Признак получения трейлеров ответа
			bool _trailers;
		private:
			// Код состояния ответа сервера
			uint16_t _code;
			// Порт прослушивания сервера
			uint16_t _port;
		private:
			// Режим сжатия тела ответа
			codec_t _codec;
		private:
			// Идентификатор события уведомителя сторожевого таймаута
			event::id_t _watchdog;
			// Уведомитель сторожевого таймаута
			unit::notifier_t _notifier;
		private:
			// Тип сокета транспорта демонстрации
			event::type_t _type;
			// Протокол транспорта демонстрации
			event::protocol_t _protocol;
		private:
			// Версия HTTP транспорта демонстрации
			proto::http::version_t _version;
			// Алгоритм хэширования HTTP-авторизации демонстрации
			proto::http::auth_t::hash_t _hash;
			// Схема HTTP-авторизации демонстрации
			proto::http::auth_t::type_t _scheme;
		private:
			// Собранное сервером тело запроса
			string _request;
			// Собранное клиентом тело ответа
			string _response;
		private:
			// Серверный фасад WEB
			unique_ptr <server::web_t> _server;
			// Клиентский фасад WEB
			unique_ptr <client::web_t> _client;
		private:
			/**
			 * @brief Метод формирования параметров соединения QUIC
			 *
			 * @return параметры соединения QUIC
			 *
			 */
			proto::quic::params::params_t makeParams() const noexcept {
				// Параметры соединения QUIC
				proto::quic::params::params_t params;
				// Устанавливаем таймаут простоя соединения
				params.maxIdleTimeout = 30000;
				// Устанавливаем лимит данных соединения
				params.initialMaxData = 1048576;
				// Устанавливаем лимит данных локальных двунаправленных потоков
				params.initialMaxStreamDataBidiLocal = 262144;
				// Устанавливаем лимит данных удалённых двунаправленных потоков
				params.initialMaxStreamDataBidiRemote = 262144;
				// Устанавливаем лимит данных однонаправленных потоков
				params.initialMaxStreamDataUni = 262144;
				// Устанавливаем лимит числа двунаправленных потоков
				params.initialMaxStreamsBidi = 100;
				// Устанавливаем лимит числа однонаправленных потоков
				params.initialMaxStreamsUni = 100;
				// Устанавливаем предельный размер датаграммы приложения
				params.maxDatagramFrameSize = 1200;
				// Выводим параметры соединения QUIC
				return params;
			}
		private:
			/**
			 * @brief Метод обработки триггера сторожевого таймаута
			 *
			 */
			void watchdog(const event::id_t, const size_t) noexcept {
				// Помечаем отказ обмена по таймауту
				this->_failed = true;
				// Останавливаем клиента
				if(this->_client != nullptr)
					// Останавливаем событие клиента
					this->_client->stop();
				// Останавливаем сервер
				if(this->_server != nullptr)
					// Будим цикл событий сервера
					this->_server->stop();
			}
		private:
			/**
			 * @brief Метод обработки изменения статуса сервера
			 *
			 * @param status статус состояния
			 *
			 */
			void serverStatus(const event::status_t status) noexcept {
				// Если сервер запущен
				if(status == event::status_t::LAUNCHED){
					// Начинаем прослушивание подключений
					this->_server->listen(100);
					// Поднимаем клиента в том же потоке цикла
					this->_client->start();
				}
			}
		private:
			/**
			 * @brief Метод обработки отказа клиентского фасада
			 *
			 */
			void clientError(const uint16_t) noexcept {
				// Помечаем отказ обмена
				this->_failed = true;
				// Останавливаем клиента
				this->_client->stop();
				// Будим цикл событий сервера
				this->_server->stop();
			}
			/**
			 * @brief Метод обработки завершения ответа сервера клиентом
			 *
			 */
			void clientComplete(const uint64_t) noexcept {
				// Отмечаем завершение обмена
				this->_done = true;
				// Останавливаем клиента
				this->_client->stop();
				// Будим цикл событий сервера
				this->_server->stop();
			}
			/**
			 * @brief Метод обработки открытия соединения клиентом
			 *
			 */
			void clientOpen(const uint64_t) noexcept {
				// Версия HTTP провайдера запроса
				const proto::http::version_t version = this->_version;
				// Заголовки запроса
				proto::http::headers_t headers(make_unique <proto::http::request_t> (version, proto::http::method_t::POST, "/echo"));
				// Дописываем заголовок адресата
				headers.emplace("Host", fmk::format("127.0.0.1:%u", this->_port), proto::http::headers_t::mode_t::REPLACE);
				// Добавляем стандартные заголовки запроса (User-Agent)
				static_cast <void> (headers.addDefaultHeaders());
				// Если запрос отправляется потоково
				if(this->_stream){
					// Отправляем заголовки запроса
					const uint64_t rid = this->_client->sendHeaders(headers, false);
					// Если заголовки отправлены
					if(rid > 0){
						// Отправляем первую часть тела запроса
						this->_client->sendData(rid, "Hello", 5, false);
						// Отправляем вторую часть тела запроса с завершением
						this->_client->sendData(rid, " WEB", 4, true);
					}
				// Иначе отправляем фиксированный запрос
				} else
					// Отправляем запрос с телом
					this->_client->send(headers, "Hello WEB", 9);
			}
			/**
			 * @brief Метод обработки строки ответа сервера клиентом
			 *
			 * @param code код состояния ответа
			 *
			 */
			void clientResponse(const uint64_t, const uint16_t code, const string &) noexcept {
				// Запоминаем код состояния ответа
				this->_code = code;
			}
			/**
			 * @brief Метод обработки трейлеров ответа сервера клиентом
			 *
			 * @param trailers трейлеры ответа
			 *
			 */
			void clientTrailers(const uint64_t, const proto::http::headers_t & trailers) noexcept {
				// Отмечаем получение трейлеров
				this->_trailers = trailers.has("X-Checksum");
			}
			/**
			 * @brief Метод обработки фрагмента тела ответа сервера клиентом
			 *
			 * @param data буфер данных тела
			 * @param size размер буфера данных тела
			 *
			 */
			void clientBody(const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
				// Дописываем принятые данные тела ответа
				if((data != nullptr) && (size > 0))
					// Дописываем данные в накопитель
					this->_response.append(reinterpret_cast <const char *> (data), size);
			}
		private:
			/**
			 * @brief Метод обработки принятого сервером тела запроса
			 *
			 * @param data буфер данных тела
			 * @param size размер буфера данных тела
			 *
			 */
			void serverBody(const event::id_t, const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
				// Дописываем принятые данные тела запроса
				if((data != nullptr) && (size > 0))
					// Дописываем данные в накопитель
					this->_request.append(reinterpret_cast <const char *> (data), size);
			}
			/**
			 * @brief Метод обработки завершения запроса сервером
			 *
			 * @param cid идентификатор события соединения
			 * @param sid идентификатор потока
			 *
			 */
			void serverComplete(const event::id_t cid, const uint64_t sid) noexcept {
				// Заголовки ответа с провайдером
				proto::http::headers_t response(make_unique <proto::http::response_t> (this->_version, static_cast <uint16_t> (200), "OK"));
				// Устанавливаем заголовок типа содержимого
				response.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
				// Добавляем стандартные заголовки ответа (Server, X-Powered-By, Date)
				static_cast <void> (response.addDefaultHeaders());
				// Если включён режим сжатия при фиксированном ответе - заголовок выставит сервер
				if(this->_stream){
					// Отправляем заголовки потокового ответа
					this->_server->sendHeaders(cid, sid, response, false);
					// Отправляем первую часть тела ответа
					this->_server->sendData(cid, sid, this->_request.data(), (this->_request.size() / 2), false);
					// Отправляем вторую часть тела ответа
					this->_server->sendData(cid, sid, this->_request.data() + (this->_request.size() / 2), (this->_request.size() - (this->_request.size() / 2)), false);
					// Трейлеры ответа
					proto::http::headers_t trailers;
					// Устанавливаем трейлер контрольной суммы
					trailers.emplace("X-Checksum", "5d41402a", proto::http::headers_t::mode_t::REPLACE);
					// Отправляем трейлеры ответа с завершением
					this->_server->sendTrailers(cid, sid, trailers);
				// Иначе отправляем фиксированный ответ
				} else
					// Отправляем эхо тела запроса ответом сервера
					this->_server->send(cid, sid, response, this->_request.data(), this->_request.size());
			}
		private:
			/**
			 * @brief Метод настройки встроенных и произвольных кодеков сторон
			 *
			 */
			void codecs() noexcept {
				// Если включён встроенный кодек GZip
				if(this->_codec == codec_t::GZIP){
					// Устанавливаем встроенный кодек GZip сеpверу
					this->_server->compressors({compressor::method_t::GZIP});
					// Устанавливаем встроенный кодек GZip клиенту
					this->_client->compressors({compressor::method_t::GZIP});
				// Если включён произвольный кодек переворота октетов
				} else if(this->_codec == codec_t::CUSTOM) {
					// Произвольный кодек сервера
					this->_server->codec("x-rev", [](const string_view, const void * buffer, const size_t size, vector <uint8_t> & result) noexcept -> bool {
						// Копируем октеты тела в обратном порядке
						result.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
						// Разворачиваем порядок октетов тела
						::reverse(result.begin(), result.end());
						// Выводим успешный результат
						return true;
					}, [](const string_view, const void * buffer, const size_t size, vector <uint8_t> & result) noexcept -> bool {
						// Копируем октеты тела в обратном порядке
						result.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
						// Разворачиваем порядок октетов тела
						::reverse(result.begin(), result.end());
						// Выводим успешный результат
						return true;
					});
					// Произвольный кодек клиента
					this->_client->codec("x-rev", [](const string_view, const void * buffer, const size_t size, vector <uint8_t> & result) noexcept -> bool {
						// Копируем октеты тела в обратном порядке
						result.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
						// Разворачиваем порядок октетов тела
						::reverse(result.begin(), result.end());
						// Выводим успешный результат
						return true;
					}, [](const string_view, const void * buffer, const size_t size, vector <uint8_t> & result) noexcept -> bool {
						// Копируем октеты тела в обратном порядке
						result.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
						// Разворачиваем порядок октетов тела
						::reverse(result.begin(), result.end());
						// Выводим успешный результат
						return true;
					});
				}
			}
		public:
			/**
			 * @brief Метод выполнения демонстрационного обмена
			 *
			 * @param name     название демонстрации
			 * @param type     тип сокета транспорта
			 * @param protocol протокол транспорта
			 * @param version  версия HTTP
			 * @param port     порт прослушивания сервера
			 * @return         признак успешного обмена
			 *
			 */
			bool execute(const string & name, const event::type_t type, const event::protocol_t protocol, const proto::http::version_t version, const uint16_t port) noexcept {
				// Выводим название запускаемой демонстрации
				cout << "== " << name << " ==" << endl;
				// Запоминаем параметры транспорта прогона
				this->_port = port;
				// Запоминаем тип сокета транспорта
				this->_type = type;
				// Запоминаем протокол транспорта
				this->_protocol = protocol;
				// Запоминаем версию HTTP транспорта
				this->_version = version;
				// Если транспорт QUIC — фасады создаются на контекстах безопасности TLS
				if(protocol == event::protocol_t::QUIC){
					// Контекст безопасности сервера QUIC
					const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::QUIC);
					// Устанавливаем ALPN протокола HTTP/3 серверу
					tls::coder::alpn::set(cts, {tls::coder::alpn_t{0, "h3"}});
					// Устанавливаем приватный ключ сервера
					tls::coder::certificate::privateKey(cts, "../sh/certificates/server/key.pem");
					// Устанавливаем сертификат сервера
					tls::coder::certificate::set(cts, "../sh/certificates/server/cert.pem");
					// Отключаем проверку имени сервера в сертификате
					tls::coder::sni::validate(cts, false);
					// Создаём серверный фасад на серверном контексте безопасности
					this->_server = make_unique <server::web_t> (cts);
					// Контекст безопасности клиента QUIC
					const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::QUIC);
					// Устанавливаем ALPN протокола HTTP/3 клиенту
					tls::coder::alpn::set(ctl, {tls::coder::alpn_t{0, "h3"}});
					// Отключаем проверку имени сервера в сертификате
					tls::coder::sni::validate(ctl, false);
					// Создаём клиентский фасад на транспортном контексте безопасности
					this->_client = make_unique <client::web_t> (tls::coder::io::transport(ctl));
					// Устанавливаем транспортные параметры серверу
					this->_server->params(this->makeParams());
					// Устанавливаем транспортные параметры клиенту
					this->_client->params(this->makeParams());
				// Иначе фасады создаются без контекста безопасности
				} else {
					// Создаём серверный фасад поверх потокового транспорта
					this->_server = make_unique <server::web_t> ();
					// Создаём клиентский фасад поверх потока
					this->_client = make_unique <client::web_t> ();
				}
				// Создаём событие сервера транспорта прогона
				this->_server->init(event::family_t::IPV4, this->_type, this->_protocol);
				// Устанавливаем хост сервера на локальной петле
				this->_server->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания сервера
				this->_server->setPort(this->_port);
				// Устанавливаем версию HTTP серверного фасада
				this->_server->version(this->_version);
				// Устанавливаем схему HTTP-авторизации серверного фасада
				this->_server->scheme(this->_scheme, this->_hash);
				// Устанавливаем название сервера вызова Digest-авторизации
				this->_server->realm("web.local");
				// Регистрируем проверку пары логин/пароль BASIC
				this->_server->callbackCheckUser([](const string & user, const string & pass) noexcept -> bool {
					// Сравниваем логин и пароль пользователя
					return ((user == "login") && (pass == "secret"));
				});
				// Регистрируем извлечение пароля DIGEST
				this->_server->callbackExtractPass([](const string & user) noexcept -> string {
					// Если логин соответствует то подменяем по умолчанию пароль на "secret" (так-как это пример)
					return (user == "login" ? "secret" : "");
				});
				// Регистрируем проверку токена BEARER
				this->_server->callbackCheckToken([](const string & token) noexcept -> bool {
					// Проверяем токен доступа
					return (token == "token");
				});
				// Регистрируем извлечение ключа HMAC
				this->_server->callbackExtractKey([](const string & keyId) noexcept -> string {
					// Выводим ключ HMAC по умолчанию как "shared-secret-key" (так-как это пример)
					return (keyId == "test-key" ? "shared-secret-key" : "");
				});
				// Регистрируем коллбэк изменения статуса сервера
				this->_server->on <void (const event::status_t)> ("status", &Demo::serverStatus, this, _1);
				// Регистрируем коллбэк завершения запроса сервером
				this->_server->on <void (const event::id_t, const uint64_t)> ("complete", &Demo::serverComplete, this, _1, _2);
				// Регистрируем коллбэк принятого сервером тела запроса
				this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &Demo::serverBody, this, _1, _2, _3, _4, _5);
				// Создаём событие клиента транспорта прогона
				this->_client->init(event::family_t::IPV4, this->_type, this->_protocol);
				// Устанавливаем опции клиента для неблокирующего обмена в одном потоке цикла
				this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес сервера на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт сервера
				this->_client->setTargetPort(this->_port);
				// Устанавливаем версию HTTP клиентского фасада
				this->_client->version(this->_version);
				// Устанавливаем схему HTTP-авторизации клиентского фасада
				this->_client->scheme(this->_scheme, this->_hash);
				// Устанавливаем логин пользователя авторизации
				this->_client->user("login");
				// Устанавливаем пароль пользователя авторизации
				this->_client->pass("secret");
				// Устанавливаем метку подписи HMAC
				this->_client->label("sig1");
				// Устанавливаем токен доступа авторизации
				this->_client->token("token");
				// Устанавливаем идентификатор ключа подписи HMAC
				this->_client->keyId("test-key");
				// Устанавливаем секретный ключ подписи HMAC
				this->_client->key("shared-secret-key");
				// Настраиваем кодеки компрессии сторон
				this->codecs();
				// Регистрируем коллбэк открытия соединения клиентом
				this->_client->on <void (const uint64_t)> ("open", &Demo::clientOpen, this, _1);
				// Регистрируем коллбэк отказа клиентского фасада
				this->_client->on <void (const uint16_t)> ("error", &Demo::clientError, this, _1);
				// Регистрируем коллбэк завершения ответа сервера
				this->_client->on <void (const uint64_t)> ("complete", &Demo::clientComplete, this, _1);
				// Регистрируем коллбэк трейлеров ответа сервера
				this->_client->on <void (const uint64_t, const proto::http::headers_t &)> ("trailers", &Demo::clientTrailers, this, _1, _2);
				// Регистрируем коллбэк строки ответа сервера
				this->_client->on <void (const uint64_t, const uint16_t, const string &)> ("response", &Demo::clientResponse, this, _1, _2, _3);
				// Регистрируем коллбэк тела ответа сервера
				this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &Demo::clientBody, this, _1, _2, _3, _4);
				// Создаём событие уведомителя сторожевого таймаута
				this->_watchdog = this->_notifier.create();
				// Регистрируем отклик триггера уведомителя
				this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &Demo::watchdog, this, _1, _2);
				// Обещание завершения работы фонового потока цикла событий
				promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				future <void> waiter = finished.get_future();
				// Запускаем сервер-лаунчер в фоновом потоке
				thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий сервера
					this->_server->start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(chrono::milliseconds(10000)) == future_status::timeout){
					// Октет сигнала сторожевого таймаута
					const uint8_t signal = 1;
					// Передаём остановку в поток цикла через уведомитель
					this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
					// Ожидаем завершения фонового потока
					waiter.wait_for(chrono::seconds(5));
				}
				// Дожидаемся завершения фонового потока
				if(worker.joinable())
					// Соединяем фоновый поток
					worker.join();
				// Ожидаемое тело запроса
				const string expected = (this->_stream ? "Hello WEB" : "Hello WEB");
				// Проверяем корректность обмена
				const bool success = (!this->_failed && this->_done && (this->_code == 200) && (this->_response == expected) && (!this->_stream || this->_trailers));
				// Выводим итог демонстрации
				cout << "WEB echo: " << (success ? "OK" : "FAIL") << ", code=" << this->_code << ", body=\"" << this->_response << "\"" << endl;
				// Возвращаем признак успешного обмена
				return success;
			}
			/**
			 * @brief Конструктор класса "Demo"
			 *
			 * @param scheme схема HTTP-авторизации демонстрации
			 * @param hash   алгоритм хэширования HTTP-авторизации
			 * @param codec  режим сжатия тела ответа
			 * @param stream признак потоковой отправки запроса и ответа
			 *
			 */
			explicit Demo(const proto::http::auth_t::type_t scheme = proto::http::auth_t::type_t::NONE, const proto::http::auth_t::hash_t hash = proto::http::auth_t::hash_t::MD5, const codec_t codec = codec_t::NONE, const bool stream = false) noexcept :
			 _done(false), _failed(false), _stream(stream), _trailers(false), _code(0), _port(0),
			 _codec(codec), _watchdog(0), _type(event::type_t::STREAM), _protocol(event::protocol_t::TCP),
			 _version(proto::http::version_t::HTTP1_1), _hash(hash), _scheme(scheme) {}
	} demo_t;

	/**
	 * @brief Точка входа демонстрации WEB с разбором транспорта
	 *
	 * @param argc   число аргументов командной строки
	 * @param argv   аргументы запуска
	 * @param scheme схема HTTP-авторизации демонстрации
	 * @param hash   алгоритм хэширования HTTP-авторизации
	 * @param codec  режим сжатия тела ответа
	 * @param stream признак потоковой отправки запроса и ответа
	 * @param base   базовый порт прослушивания
	 * @return       код завершения работы
	 *
	 */
	static __AWH_INLINE__ int32_t main(const int32_t argc, char * argv[], const proto::http::auth_t::type_t scheme = proto::http::auth_t::type_t::NONE, const proto::http::auth_t::hash_t hash = proto::http::auth_t::hash_t::MD5, const codec_t codec = codec_t::NONE, const bool stream = false, const uint16_t base = 24800) noexcept {
		// Инициализируем среду выполнения до всякой выдачи памяти
		fmk::initialize();
		// Создаём объект сбора параметров запуска приложения
		args_t args;
		// Описываем ожидаемый параметр выбора транспорта демонстрации
		static_cast <void> (args.schema().add("transport", 't', Schema::value_t::OPTIONAL, "transport: http1, http2, http3, sctp, sctpseq or sctph3 (default http1)"));
		// Разбираем набор аргументов запуска
		if(!args.parse(argc, const_cast <const char **> (argv))){
			/**
			 * Перебираем отказы разбора для вывода в журнал
			 */
			for(auto & error : args.errors())
				// Выводим сообщение об отказе разбора
				log::print("%s", log::flag_t::WARNING, message(error.first));
			// Выводим подсказку по запуску приложения
			cout << args.usage() << endl;
			// Выходим из приложения с кодом отказа
			return EXIT_FAILURE;
		}
		// Транспорт демонстрации из именованного параметра либо значение по умолчанию
		const string transport = (args.has("transport") ? args.get <string> ("transport") : "http1");
		// Если запрошен транспорт HTTP/2 — демонстрация поверх TCP
		if(transport == "http2")
			// Запускаем демонстрацию HTTP/2 поверх TCP
			return (demo_t(scheme, hash, codec, stream).execute("WEB over HTTP/2 TCP", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2, pickTestPort(base)) ? EXIT_SUCCESS : EXIT_FAILURE);
		// Если запрошен транспорт HTTP/3 — демонстрация поверх QUIC
		if(transport == "http3")
			// Запускаем демонстрацию HTTP/3 поверх QUIC
			return (demo_t(scheme, hash, codec, stream).execute("WEB over HTTP/3 QUIC", event::type_t::DATAGRAM, event::protocol_t::QUIC, proto::http::version_t::HTTP3, pickTestPort((base + 100))) ? EXIT_SUCCESS : EXIT_FAILURE);
		/**
		 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
		 */
		#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
			// Если запрошен транспорт HTTP/3 поверх SCTP SEQPACKET
			if(transport == "sctph3")
				// Запускаем демонстрацию HTTP/3 поверх SCTP SEQPACKET
				return (demo_t(scheme, hash, codec, stream).execute("WEB over HTTP/3 SCTP SEQPACKET", event::type_t::SEQPACKET, event::protocol_t::SCTP, proto::http::version_t::HTTP3, pickTestPort((base + 200))) ? EXIT_SUCCESS : EXIT_FAILURE);
			// Если запрошен транспорт HTTP/1.1 поверх SCTP STREAM
			if(transport == "sctp")
				// Запускаем демонстрацию HTTP/1.1 поверх SCTP STREAM
				return (demo_t(scheme, hash, codec, stream).execute("WEB over HTTP/1.1 SCTP STREAM", event::type_t::STREAM, event::protocol_t::SCTP, proto::http::version_t::HTTP1_1, pickTestPort((base + 300))) ? EXIT_SUCCESS : EXIT_FAILURE);
			// Если запрошен транспорт HTTP/3 поверх SCTP SEQPACKET
			if(transport == "sctpseq")
				// Запускаем демонстрацию HTTP/3 поверх SCTP SEQPACKET
				return (demo_t(scheme, hash, codec, stream).execute("WEB over HTTP/3 SCTP SEQPACKET", event::type_t::SEQPACKET, event::protocol_t::SCTP, proto::http::version_t::HTTP3, pickTestPort((base + 400))) ? EXIT_SUCCESS : EXIT_FAILURE);
		#endif
		// Если транспорт задан явно и не HTTP/1.1 — подсказка вместо молчаливого переключения
		if(transport != "http1"){
			// Выводим подсказку по запуску приложения
			cout << args.usage() << endl;
			// Выходим из приложения с кодом отказа
			return EXIT_FAILURE;
		}
		// По умолчанию — демонстрация поверх HTTP/1.1 TCP
		return (demo_t(scheme, hash, codec, stream).execute("WEB over HTTP/1.1 TCP", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1, pickTestPort(base)) ? EXIT_SUCCESS : EXIT_FAILURE);
	}
};

/**
 * Возвращаем системный макрос OPTIONAL потребителю библиотеки
 */
#include "../../../include/sys/macro/restore.hpp"

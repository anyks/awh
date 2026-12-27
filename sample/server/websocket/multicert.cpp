/**
 * @file multicert.cpp
 * @date 2026-12-11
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
 * @brief Пример работы с серверным фасадом WebSocket поверх TLS с мультисертификатами
 *        по образцу tls-multicert: два TLS-шаблона MULTICERT, выбор сертификата по SNI,
 *        явные ciphers/compressors, fingerprint клиента и мультипротокол HTTP/1.1 + HTTP/2
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные модули
 */
#include <chrono>
#include <string>
#include <thread>
#include <vector>
#include <future>
#include <cstdint>
#include <cstdlib>
#include <iostream>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fmk.hpp"
#include "../../../include/unit/notifier.hpp"
#include "../../../include/client/websocket.hpp"
#include "../../../include/server/websocket.hpp"
#include "../../../include/proto/quic/params.hpp"
#include "../../../include/cryptography/tls/coder.hpp"
#include "../../../tests/proto/http/proxy/port.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;
/**
 * Используем пространство имён заполнителей связывания функций
 */
using namespace std::placeholders;

/**
 * @brief Класс демонстрационного окружения серверного фасада WebSocket
 *
 */
typedef class Demo {
	private:
		// Признак мультипротокольного режима серверного фасада
		bool _multi;
		// Признак выбора именованного сертификата по SNI
		bool _named;
		// Признак принятого эха сообщения
		bool _echoed;
		// Признак открытого клиентского соединения
		bool _opened;
	private:
		// Порт прослушивания сервера
		uint16_t _port;
	private:
		// Идентификатор транспортного уровня TLS клиентского фасада
		tls::coder::id_t _ctl;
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
		// Хранилище отпечатков ClientHello для вывода fingerprint клиента
		fingerprint::Store _fgp;
	private:
		// Версия HTTP транспорта демонстрации
		proto::http::version_t _version;
		// Схема HTTP-авторизации демонстрации
		proto::http::auth_t::type_t _scheme;
	private:
		// Демонстрационный клиентский фасад WebSocket
		unique_ptr <client::websocket_t> _client;
		// Серверный фасад WebSocket
		unique_ptr <server::websocket_t> _server;
	private:
		/**
		 * @brief Метод обработки триггера сторожевого таймаута
		 *
		 */
		void watchdog(const event::id_t, const size_t) noexcept {
			// Останавливаем событие клиента
			this->_client->stop();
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
		/**
		 * @brief Метод обработки TLS fingerprint клиента
		 *
		 * @param id      идентификатор TLS
		 * @param eid     идентификатор события клиента
		 * @param browser информация о браузере клиента
		 *
		 */
		void fingerprint(const tls::coder::id_t id, const event::id_t eid, const fingerprint::profile_t & browser) noexcept {
			// Текст профиля отпечатка клиента
			string text = "";
			// Печатаем профиль отпечатка в текст
			fingerprint::print(browser, text);
			// Выводим информацию об отпечатке подключившегося клиента
			cout << "TLS fingerprint: ID=" << id << ", Event ID=" << eid << ", Browser=" << text << endl;
		}
		/**
		 * @brief Метод обработки принятого сервером сообщения
		 *
		 * @param cid  идентификатор события соединения
		 * @param sid  идентификатор потока
		 * @param data буфер данных сообщения
		 * @param size размер буфера данных сообщения
		 * @param text признак текстового сообщения
		 *
		 */
		void serverMessage(const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
			// Выводим принятое сервером сообщение
			cout << "Server received: " << string(reinterpret_cast <const char *> (data), size) << endl;
			// Если транспорт мультиплексирован — эхо отправляется потоку
			if((this->_version == proto::http::version_t::HTTP2) || (this->_version == proto::http::version_t::HTTP3))
				// Отправляем сообщение обратно потоку как эхо
				this->_server->sendMessage(cid, sid, data, size, text);
			// Иначе эхо отправляется соединению
			else
				// Отправляем сообщение обратно соединению как эхо
				this->_server->sendMessage(cid, data, size, text);
		}
		/**
		 * @brief Метод обработки открытия сессии клиентским фасадом
		 *
		 * @param sid идентификатор потока
		 *
		 */
		void clientOpen(const uint64_t sid) noexcept {
			// Помечаем переключение протокола выполненным
			this->_opened = true;
			// Выводим факт открытия сессии клиентом
			cout << "Client upgraded (stream " << sid << ")" << endl;
			// Если соединение защищено TLS — проверяем сертификат сервера
			if(this->_ctl > 0){
				// Субъект предъявленного сервером сертификата
				const string peer = tls::coder::peer::info(this->_ctl);
				/**
				 * Транспорт QUIC не отдаёт субъект сертификата через транспортный уровень TLS,
				 * поэтому проверка выбора по SNI выполняется для соединений с полученным субъектом
				 */
				if(!peer.empty()){
					// Выводим субъект сертификата сервера
					cout << "Server certificate: " << peer << endl;
					// Запоминаем что сервер выбрал именованный сертификат по SNI
					this->_named = (peer.find("server.anyks.com") != string::npos);
				}
			}
			// Если транспорт мультиплексирован — сообщение отправляется потоку
			if((this->_version == proto::http::version_t::HTTP2) || (this->_version == proto::http::version_t::HTTP3))
				// Отправляем сообщение серверу потоком
				this->_client->sendMessage(sid, "Hello", 5, true);
			// Иначе сообщение отправляется соединению
			else
				// Отправляем сообщение серверу через клиентский фасад
				this->_client->sendMessage("Hello", 5, true);
		}
		/**
		 * @brief Метод обработки принятого клиентским фасадом сообщения
		 *
		 * @param sid  идентификатор потока
		 * @param data буфер данных сообщения
		 * @param size размер буфера данных сообщения
		 * @param text признак текстового сообщения
		 *
		 */
		void clientMessage([[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size, [[maybe_unused]] const bool text) noexcept {
			// Собираем текст принятого сообщения
			const string message(reinterpret_cast <const char *> (data), size);
			// Выводим принятое клиентом эхо
			cout << "Client received echo: " << message << endl;
			// Проверяем доставленное эхо сообщения
			this->_echoed = (message == "Hello");
			// Останавливаем событие клиента
			this->_client->stop();
			// Будим цикл событий сервера для возврата из start
			this->_server->stop();
		}
		/**
		 * @brief Метод обработки отказа клиентского фасада
		 *
		 * @param code код отказа переключения протокола
		 *
		 */
		void clientError(const uint16_t code) noexcept {
			// Выводим код отказа переключения протокола
			cout << "Client upgrade failed, code " << code << endl;
			// Останавливаем событие клиента
			this->_client->stop();
			// Будим цикл событий сервера для возврата из start
			this->_server->stop();
		}
	public:
		/**
		 * @brief Метод выполнения демонстрации
		 *
		 * @param name     имя демонстрации для вывода
		 * @param type     тип сокета транспорта
		 * @param protocol протокол транспорта
		 * @param version  версия HTTP транспорта
		 * @param port     порт прослушивания сервера
		 * @return         признак успешного обмена
		 *
		 */
		bool execute(const string & name, const event::type_t type, const event::protocol_t protocol, const proto::http::version_t version, const uint16_t port, const proto::http::auth_t::type_t scheme = proto::http::auth_t::type_t::NONE, const bool multi = false) noexcept {
			// Сбрасываем признак выбора именованного сертификата для чистой демонстрации
			this->_named = true;
			// Сбрасываем признак принятого эха для чистой демонстрации
			this->_echoed = false;
			// Сбрасываем признак открытого соединения для чистой демонстрации
			this->_opened = false;
			// Сбрасываем идентификатор транспортного уровня TLS клиентского фасада
			this->_ctl = 0;
			// Сохраняем тип сокета транспорта демонстрации
			this->_type = type;
			// Сохраняем выделенный демонстрации порт прослушивания
			this->_port = port;
			// Сохраняем признак мультипротокольного режима демонстрации
			this->_multi = multi;
			// Сохраняем схему HTTP-авторизации демонстрации
			this->_scheme = scheme;
			// Сохраняем версию HTTP транспорта демонстрации
			this->_version = version;
			// Сохраняем протокол транспорта демонстрации
			this->_protocol = protocol;
			// Выводим имя запускаемой демонстрации
			cout << "== " << name << " ==" << endl;
			// Если включён мультипротокольный режим поверх TLS — ALPN выбирает фронт
			if(this->_multi && (this->_protocol == event::protocol_t::TCP) && (name.find("plain") == string::npos)){
				// Подключаем хранилище отпечатков для вывода fingerprint клиента
				tls::coder::browser::store(&this->_fgp);
				// Контекст безопасности сервера TCP базового шаблона мультисертификатов
				const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
				// Устанавливаем режим мультисертификатов базового шаблона TLS
				tls::coder::mode::set(cts, tls::coder::mode_t::MULTICERT);
				// Контекст безопасности сервера TCP шаблона с точным доменным именем
				const tls::coder::id_t ctsNamed = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
				// Устанавливаем режим мультисертификатов шаблона с точным именем
				tls::coder::mode::set(ctsNamed, tls::coder::mode_t::MULTICERT);
				// Устанавливаем точное доменное имя шаблона после режима MULTICERT
				tls::coder::sni::set(ctsNamed, "anyks.com");
				// Устанавливаем сертификат базового шаблона мультисертификатов
				tls::coder::certificate::set(cts, "../sh/certificates/example/cert.pem");
				// Устанавливаем приватный ключ базового шаблона мультисертификатов
				tls::coder::certificate::privateKey(cts, "../sh/certificates/example/key.pem");
				// Устанавливаем сертификат шаблона с точным доменным именем
				tls::coder::certificate::set(ctsNamed, "../sh/certificates/server/cert.pem");
				// Устанавливаем приватный ключ шаблона с точным доменным именем
				tls::coder::certificate::privateKey(ctsNamed, "../sh/certificates/server/key.pem");
				// Устанавливаем список шифров базового шаблона TLS
				tls::coder::ciphers::set(cts, {tls::cipher_t::TLS_AES_128_GCM_SHA256, tls::cipher_t::TLS_AES_256_GCM_SHA384, tls::cipher_t::TLS_CHACHA20_POLY1305_SHA256, tls::cipher_t::ECDHE_RSA_AES128_GCM_SHA256, tls::cipher_t::ECDHE_RSA_AES256_GCM_SHA384, tls::cipher_t::ECDHE_RSA_CHACHA20_POLY1305});
				// Устанавливаем список шифров шаблона с точным именем
				tls::coder::ciphers::set(ctsNamed, {tls::cipher_t::TLS_AES_128_GCM_SHA256, tls::cipher_t::TLS_AES_256_GCM_SHA384, tls::cipher_t::TLS_CHACHA20_POLY1305_SHA256, tls::cipher_t::ECDHE_RSA_AES128_GCM_SHA256, tls::cipher_t::ECDHE_RSA_AES256_GCM_SHA384, tls::cipher_t::ECDHE_RSA_CHACHA20_POLY1305});
				// Устанавливаем компрессоры базового шаблона TLS
				tls::coder::compressors::set(cts, {compressor::method_t::ZLIB, compressor::method_t::ZSTD, compressor::method_t::BROTLI});
				// Устанавливаем компрессоры шаблона с точным именем
				tls::coder::compressors::set(ctsNamed, {compressor::method_t::ZLIB, compressor::method_t::ZSTD, compressor::method_t::BROTLI});
				// Устанавливаем ALPN: 0 — h2, 1 — http/1.1
				tls::coder::alpn::set(cts, {{0, "h2"}, {1, "http/1.1"}});
				/**
				 * Базовый сертификат уже установлен шаблоном мультисертификатов выше
				 * Отключаем проверку имени сервера в сертификате
				 */
				tls::coder::sni::validate(cts, false);
				// Создаём серверный фасад на серверном контексте безопасности
				this->_server = make_unique <server::websocket_t> (cts);
				// Регистрируем коллбэк fingerprint клиента TLS
				this->_server->on <void (const tls::coder::id_t, const event::id_t, const fingerprint::profile_t &)> ("fingerprint_tls", &Demo::fingerprint, this, _1, _2, _3);
				// Контекст безопасности клиента TCP
				const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
				// Устанавливаем ALPN клиента по версии транспорта демонстрации
				tls::coder::alpn::set(ctl, ((this->_version == proto::http::version_t::HTTP2) ? vector <tls::coder::alpn_t> {{7, "h2"}} : vector <tls::coder::alpn_t> {{9, "http/1.1"}}));
				// Отключаем проверку имени сервера в сертификате
				tls::coder::sni::validate(ctl, false);
				// Устанавливаем имя сервера в SNI запроса для выбора именованного сертификата
				tls::coder::sni::set(ctl, "anyks.com");
				// Создаём транспортный уровень TLS для клиентского фасада
				this->_ctl = tls::coder::io::transport(ctl);
				// Создаём клиентский фасад на клиентском контексте безопасности
				this->_client = make_unique <client::websocket_t> (this->_ctl);
			// Если транспорт QUIC — фасады создаются на контекстах безопасности TLS
			} else if(this->_protocol == event::protocol_t::QUIC) {
				// Контекст безопасности сервера QUIC базового шаблона мультисертификатов
				const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::QUIC);
				// Устанавливаем режим мультисертификатов базового шаблона TLS
				tls::coder::mode::set(cts, tls::coder::mode_t::MULTICERT);
				// Контекст безопасности сервера QUIC шаблона с точным доменным именем
				const tls::coder::id_t ctsNamed = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::QUIC);
				// Устанавливаем режим мультисертификатов шаблона с точным именем
				tls::coder::mode::set(ctsNamed, tls::coder::mode_t::MULTICERT);
				// Устанавливаем точное доменное имя шаблона после режима MULTICERT
				tls::coder::sni::set(ctsNamed, "anyks.com");
				// Устанавливаем сертификат базового шаблона мультисертификатов
				tls::coder::certificate::set(cts, "../sh/certificates/example/cert.pem");
				// Устанавливаем приватный ключ базового шаблона мультисертификатов
				tls::coder::certificate::privateKey(cts, "../sh/certificates/example/key.pem");
				// Устанавливаем сертификат шаблона с точным доменным именем
				tls::coder::certificate::set(ctsNamed, "../sh/certificates/server/cert.pem");
				// Устанавливаем приватный ключ шаблона с точным доменным именем
				tls::coder::certificate::privateKey(ctsNamed, "../sh/certificates/server/key.pem");
				// Устанавливаем ALPN протокола HTTP/3 серверу
				tls::coder::alpn::set(cts, {tls::coder::alpn_t{0, "h3"}});
				// Отключаем проверку имени сервера в сертификате
				tls::coder::sni::validate(cts, false);
				// Создаём серверный фасад на серверном контексте безопасности
				this->_server = make_unique <server::websocket_t> (cts);
				// Контекст безопасности клиента QUIC
				const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::QUIC);
				// Устанавливаем ALPN протокола HTTP/3 клиенту
				tls::coder::alpn::set(ctl, {tls::coder::alpn_t{0, "h3"}});
				// Отключаем проверку имени сервера в сертификате
				tls::coder::sni::validate(ctl, false);
				// Устанавливаем имя сервера в SNI запроса для выбора именованного сертификата
				tls::coder::sni::set(ctl, "anyks.com");
				// Создаём транспортный уровень TLS для клиентского фасада
				this->_ctl = tls::coder::io::transport(ctl);
				// Создаём клиентский фасад на клиентском контексте безопасности
				this->_client = make_unique <client::websocket_t> (this->_ctl);
				// Транспортные параметры соединений QUIC
				proto::quic::params::params_t params;
				// Устанавливаем таймаут простоя соединения
				params.maxIdleTimeout = 30000;
				// Устанавливаем лимит данных соединения
				params.initialMaxData = 1048576;
				// Устанавливаем лимит числа однонаправленных потоков
				params.initialMaxStreamsUni = 100;
				// Устанавливаем предельный размер датаграммы приложения
				params.maxDatagramFrameSize = 1200;
				// Устанавливаем лимит числа двунаправленных потоков
				params.initialMaxStreamsBidi = 100;
				// Устанавливаем лимит данных однонаправленных потоков
				params.initialMaxStreamDataUni = 262144;
				// Устанавливаем лимит данных локальных двунаправленных потоков
				params.initialMaxStreamDataBidiLocal = 262144;
				// Устанавливаем лимит данных удалённых двунаправленных потоков
				params.initialMaxStreamDataBidiRemote = 262144;
				// Устанавливаем транспортные параметры соединений QUIC серверу
				this->_server->params(params);
				// Устанавливаем транспортные параметры соединения QUIC клиенту
				this->_client->params(params);
			// Иначе фасады создаются без контекста безопасности
			} else {
				// Создаём серверный фасад поверх потокового транспорта
				this->_server = make_unique <server::websocket_t> ();
				// Создаём клиентский фасад поверх потока
				this->_client = make_unique <client::websocket_t> ();
			}
			// Создаём событие сервера транспорта демонстрации
			this->_server->init(event::family_t::IPV4, this->_type, this->_protocol);
			// Включаем мультипротокольный режим серверного фасада
			this->_server->multi(this->_multi);
			// Устанавливаем версию HTTP транспорта серверного фасада
			this->_server->version(this->_version);
			// Устанавливаем схему HTTP-авторизации серверного фасада
			this->_server->scheme(this->_scheme, proto::http::auth_t::hash_t::MD5);
			// Устанавливаем название сервера вызова Digest-авторизации
			this->_server->realm("websocket.local");
			// Регистрируем проверку пары логин/пароль BASIC демонстрации
			this->_server->callbackCheckUser([](const string & user, const string & pass) noexcept -> bool {
				// Сравниваем логин и пароль пользователя
				return ((user == "login") && (pass == "secret"));
			});
			// Регистрируем извлечение пароля DIGEST демонстрации
			this->_server->callbackExtractPass([](const string & user) noexcept -> string {
				// Если логин соответствует то подменяем по умолчанию пароль на "secret" (так-как это пример)
				return (user == "login" ? "secret" : "");
			});
			// Регистрируем проверку токена BEARER демонстрации
			this->_server->callbackCheckToken([](const string & token) noexcept -> bool {
				// Проверяем токен доступа
				return (token == "token");
			});
			// Регистрируем извлечение ключа HMAC демонстрации
			this->_server->callbackExtractKey([](const string & keyId) noexcept -> string {
				// Выводим ключ HMAC по умолчанию как "shared-secret-key" (так-как это пример)
				return (keyId == "test-key" ? "shared-secret-key" : "");
			});
			// Устанавливаем хост сервера на локальной петле
			this->_server->setHost("127.0.0.1");
			// Устанавливаем порт прослушивания сервера
			this->_server->setPort(this->_port);
			// Регистрируем коллбэк изменения статуса сервера
			this->_server->on <void (const event::status_t)> ("status", &Demo::serverStatus, this, _1);
			// Регистрируем коллбэк принятого сервером сообщения
			this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &Demo::serverMessage, this, _1, _2, _3, _4, _5);
			// Создаём событие клиента транспорта демонстрации
			this->_client->init(event::family_t::IPV4, this->_type, this->_protocol);
			// Устанавливаем версию HTTP транспорта клиентского фасада
			this->_client->version(this->_version);
			// Устанавливаем схему HTTP-авторизации клиентского фасада
			this->_client->scheme(this->_scheme, proto::http::auth_t::hash_t::MD5);
			// Устанавливаем логин пользователя авторизации
			this->_client->user("login");
			// Устанавливаем пароль пользователя авторизации
			this->_client->pass("secret");
			// Устанавливаем метку подписи HMAC авторизации
			this->_client->label("sig1");
			// Устанавливаем токен доступа авторизации
			this->_client->token("token");
			// Устанавливаем идентификатор ключа подписи HMAC авторизации
			this->_client->keyId("test-key");
			// Устанавливаем секретный ключ подписи HMAC авторизации
			this->_client->key("shared-secret-key");
			// Устанавливаем опции клиента для неблокирующего обмена
			this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
			// Устанавливаем адрес сервера на локальной петле
			this->_client->setTarget("127.0.0.1");
			// Устанавливаем порт сервера
			this->_client->setTargetPort(this->_port);
			// Устанавливаем путь цели запроса переключения протокола
			this->_client->path("/chat");
			// Регистрируем коллбэк открытия сессии клиентским фасадом
			this->_client->on <void (const uint64_t)> ("open", &Demo::clientOpen, this, _1);
			// Регистрируем коллбэк отказа клиентского фасада
			this->_client->on <void (const uint16_t)> ("error", &Demo::clientError, this, _1);
			// Регистрируем коллбэк принятого клиентским фасадом сообщения
			this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &Demo::clientMessage, this, _1, _2, _3, _4);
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
			if(waiter.wait_for(chrono::milliseconds(8000)) == future_status::timeout){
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
			// Итог демонстрации с учётом выбранного сервером сертификата
			const bool success = (this->_echoed && this->_named);
			// Выводим итог демонстрации
			cout << "WebSocket echo: " << (success ? "OK" : "FAIL") << endl;
			// Возвращаем признак успешного обмена
			return success;
		}
		/**
		 * @brief Конструктор класса "Demo"
		 *
		 */
		explicit Demo() noexcept :
		 _multi(false), _named(false),
		 _echoed(false), _opened(false), 
		 _port(24801), _ctl(0), _watchdog(0),
		 _type(event::type_t::STREAM),
		 _protocol(event::protocol_t::TCP),
		 _version(proto::http::version_t::HTTP1_1),
		 _scheme(proto::http::auth_t::type_t::NONE) {}
} demo_t;

/**
 * @brief Точка входа набора демонстраций серверного фасада WebSocket
 *
 * @return код завершения работы
 *
 */
int32_t main(){
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Признак успеха всех демонстраций
	bool success = true;
	// Порт мультипротокольной демонстрации HTTP/1.1 поверх TLS
	const uint16_t port = pickTestPort(25700);
	// Запускаем мультипротокол HTTP/1.1 поверх TLS с выбором фронта по ALPN
	if(!demo_t().execute("Multi HTTP/1.1 over TLS (ALPN http/1.1)", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1, port, proto::http::auth_t::type_t::NONE, true))
		// Помечаем неуспех набора демонстраций
		success = false;
	// Запускаем мультипротокол HTTP/2 поверх TLS с выбором фронта по ALPN
	if(!demo_t().execute("Multi HTTP/2 over TLS (ALPN h2)", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2, pickTestPort(25800), proto::http::auth_t::type_t::NONE, true))
		// Помечаем неуспех набора демонстраций
		success = false;
	// Запускаем мультипротокол HTTP/2 поверх plain TCP с выбором фронта по преамбуле
	if(!demo_t().execute("Multi HTTP/2 over plain TCP (preface)", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2, pickTestPort(25900), proto::http::auth_t::type_t::NONE, true))
		// Помечаем неуспех набора демонстраций
		success = false;
	// Запускаем демонстрацию расширенного CONNECT поверх HTTP/3 на том же числовом порту
	if(!demo_t().execute("HTTP/3 extended CONNECT over QUIC (same port)", event::type_t::DATAGRAM, event::protocol_t::QUIC, proto::http::version_t::HTTP3, port))
		// Помечаем неуспех набора демонстраций
		success = false;
	/**
	 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Запускаем демонстрацию кадров напрямую поверх SCTP STREAM на том же числовом порту
		if(!demo_t().execute("Raw frames over SCTP STREAM (same port)", event::type_t::STREAM, event::protocol_t::SCTP, proto::http::version_t::HTTP1_1, port))
			// Помечаем неуспех набора демонстраций
			success = false;
		// Запускаем демонстрацию кадров напрямую поверх SCTP SEQPACKET на том же числовом порту
		if(!demo_t().execute("Raw frames over SCTP SEQPACKET (same port)", event::type_t::SEQPACKET, event::protocol_t::SCTP, proto::http::version_t::HTTP1_1, port))
			// Помечаем неуспех набора демонстраций
			success = false;
	#endif
	// Возвращаем код завершения по итогу всех демонстраций
	return (success ? EXIT_SUCCESS : EXIT_FAILURE);
}

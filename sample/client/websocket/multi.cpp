/**
 * @file multi.cpp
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
 * @brief Пример работы с клиентским фасадом WebSocket на всех транспортах — демонстрация
 *        рукопожатия RFC 6455 и обмена кадрами с локальным серверным эхом (loopback)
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
#include <cstdlib>
#include <cstdint>
#include <iostream>


/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fmk.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/args/args.hpp"
#include "../../../include/unit/notifier.hpp"
#include "../../../include/client/websocket.hpp"
#include "../../../include/server/websocket.hpp"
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
 * @brief Класс демонстрационного окружения клиентского фасада WebSocket
 *
 */
typedef class Demo {
	private:
		// Признак мультипротокольного режима серверного фасада
		bool _multi;
		// Признак принятого эха сообщения
		bool _echoed;
		// Признак открытого клиентского соединения
		bool _opened;
	private:
		// Порт прослушивания сервера
		uint16_t _port;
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
			// Сбрасываем признак принятого эха для чистой демонстрации
			this->_echoed = false;
			// Сбрасываем признак открытого соединения для чистой демонстрации
			this->_opened = false;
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
				// Контекст безопасности сервера TCP
				const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
				// Устанавливаем ALPN: 0 — h2, 1 — http/1.1
				tls::coder::alpn::set(cts, {{0, "h2"}, {1, "http/1.1"}});
				// Устанавливаем приватный ключ сервера из каталога образцов
				tls::coder::certificate::privateKey(cts, "../sh/certificates/server/key.pem");
				// Устанавливаем сертификат сервера из каталога образцов
				tls::coder::certificate::set(cts, "../sh/certificates/server/cert.pem");
				// Отключаем проверку имени сервера в сертификате
				tls::coder::sni::validate(cts, false);
				// Создаём серверный фасад на серверном контексте безопасности
				this->_server = make_unique <server::websocket_t> (cts);
				// Контекст безопасности клиента TCP
				const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
				// Устанавливаем ALPN клиента по версии транспорта демонстрации
				tls::coder::alpn::set(ctl, ((this->_version == proto::http::version_t::HTTP2) ? vector <tls::coder::alpn_t> {{7, "h2"}} : vector <tls::coder::alpn_t>{{9, "http/1.1"}}));
				// Отключаем проверку имени сервера в сертификате
				tls::coder::sni::validate(ctl, false);
				// Создаём клиентский фасад на клиентском контексте безопасности
				this->_client = make_unique <client::websocket_t> (tls::coder::io::transport(ctl));
			// Если транспорт QUIC — фасады создаются на контекстах безопасности TLS
			} else if(this->_protocol == event::protocol_t::QUIC) {
				// Контекст безопасности сервера QUIC
				const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::QUIC);
				// Устанавливаем ALPN протокола HTTP/3 серверу
				tls::coder::alpn::set(cts, {tls::coder::alpn_t{0, "h3"}});
				// Устанавливаем приватный ключ сервера из каталога образцов
				tls::coder::certificate::privateKey(cts, "../sh/certificates/server/key.pem");
				// Устанавливаем сертификат сервера из каталога образцов
				tls::coder::certificate::set(cts, "../sh/certificates/server/cert.pem");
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
				// Создаём клиентский фасад на клиентском контексте безопасности
				this->_client = make_unique <client::websocket_t> (tls::coder::io::transport(ctl));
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
			this->_server->scheme(this->_scheme, proto::http::auth_t::hash_t::SHA1);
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
			this->_client->scheme(this->_scheme, proto::http::auth_t::hash_t::SHA1);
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
			// Выводим итог демонстрации
			cout << "WebSocket echo: " << (this->_echoed ? "OK" : "FAIL") << endl;
			// Возвращаем признак успешного обмена
			return this->_echoed;
		}
		/**
		 * @brief Конструктор класса "Demo"
		 *
		 */
		explicit Demo() noexcept :
		 _multi(false), _echoed(false), _opened(false),
		 _port(24801), _watchdog(0),
		 _type(event::type_t::STREAM),
		 _protocol(event::protocol_t::TCP),
		 _version(proto::http::version_t::HTTP1_1),
		 _scheme(proto::http::auth_t::type_t::NONE) {}
} demo_t;

/**
 * @brief Точка входа демонстрации клиентского фасада WebSocket
 *
 * @param argc число аргументов командной строки
 * @param argv аргументы запуска; транспорт задаётся параметром --transport
 * @return     код завершения работы
 *
 */
int32_t main(const int32_t argc, char * argv[]) noexcept {
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Создаём объект сбора параметров запуска приложения
	args_t args;
	// Описываем необязательный параметр схемы HTTP-авторизации
	static_cast <void> (args.schema().add("auth", 'a', Schema::value_t::OPTIONAL, "authorization scheme: basic, bearer, digest or hmac"));
	// Описываем ожидаемый параметр выбора транспорта демонстрации
	static_cast <void> (args.schema().add("transport", 't', Schema::value_t::OPTIONAL, "transport: http1, http2, http3, sctp or sctpseq (default http1)"));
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
	// Позиционные доводы с именованным параметром не сочетаются
	if(!args.operands().empty()){
		// Выводим подсказку по запуску приложения
		cout << args.usage() << endl;
		// Выходим из приложения с кодом отказа
		return EXIT_FAILURE;
	}
	// Транспорт демонстрации из именованного параметра либо значение по умолчанию
	const string transport = (args.has("transport") ? args.get <string> ("transport") : "http1");
	// Схема авторизации из именованного параметра либо без авторизации
	proto::http::auth_t::type_t scheme = proto::http::auth_t::type_t::NONE;
	// Если схема авторизации задана параметром --auth
	if(args.has("auth")){
		// Значение параметра схемы авторизации
		const string auth = args.get <string> ("auth");
		// Если схема авторизации соответствует BASIC
		if(auth == "basic")
			// Устанавливаем схему авторизации BASIC
			scheme = proto::http::auth_t::type_t::BASIC;
		// Если схема авторизации соответствует BEARER
		else if(auth == "bearer")
			// Устанавливаем схему авторизации BEARER
			scheme = proto::http::auth_t::type_t::BEARER;
		// Если схема авторизации соответствует DIGEST
		else if(auth == "digest")
			// Устанавливаем схему авторизации DIGEST
			scheme = proto::http::auth_t::type_t::DIGEST;
		// Если схема авторизации соответствует HMAC
		else if(auth == "hmac")
			// Устанавливаем схему авторизации HMAC
			scheme = proto::http::auth_t::type_t::HMAC;
		// Если схема авторизации не соответствует поддерживаемым методам
		else {
			// Выводим подсказку по запуску приложения
			cout << args.usage() << endl;
			// Выходим из приложения с кодом отказа
			return EXIT_FAILURE;
		}
	}
	// Если запрошен мультипротокол поверх TLS — демонстрация выбора фронта по ALPN
	if(transport == "multi"){
		// Общий числовой порт мультипротокольной демонстрации
		const uint16_t port = pickTestPort(25700);
		// Порт мультипротокольной демонстрации HTTP/2 поверх TLS
		const uint16_t portH2Tls = pickTestPort(25800);
		// Порт мультипротокольной демонстрации HTTP/2 поверх plain TCP
		const uint16_t portPlain = pickTestPort(25900);
		// Запускаем мультипротокол HTTP/2 поверх TLS
		if(!demo_t().execute("Multi HTTP/2 over TLS (ALPN h2)", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2, portH2Tls, scheme, true))
			// Выходим из приложения с кодом отказа
			return EXIT_FAILURE;
		// Запускаем мультипротокол HTTP/1.1 поверх TLS
		if(!demo_t().execute("Multi HTTP/1.1 over TLS (ALPN http/1.1)", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1, port, scheme, true))
			// Выходим из приложения с кодом отказа
			return EXIT_FAILURE;
		// Запускаем мультипротокол HTTP/2 поверх plain TCP по преамбуле
		if(!demo_t().execute("Multi HTTP/2 over plain TCP (preface)", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2, portPlain, scheme, true))
			// Выходим из приложения с кодом отказа
			return EXIT_FAILURE;
		// Завершаем демонстрацию успехом после всех ног
		return EXIT_SUCCESS;
	}
	// Если запрошен транспорт HTTP/2 — демонстрация поверх TCP
	if(transport == "http2")
		// Запускаем демонстрацию расширенного CONNECT поверх HTTP/2
		return (demo_t().execute("HTTP/2 extended CONNECT over TCP", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2, pickTestPort(25400), scheme) ? EXIT_SUCCESS : EXIT_FAILURE);
	// Если запрошен транспорт HTTP/3 — демонстрация поверх QUIC
	if(transport == "http3")
		// Запускаем демонстрацию расширенного CONNECT поверх HTTP/3
		return (demo_t().execute("HTTP/3 extended CONNECT over QUIC", event::type_t::DATAGRAM, event::protocol_t::QUIC, proto::http::version_t::HTTP3, pickTestPort(25300), scheme) ? EXIT_SUCCESS : EXIT_FAILURE);
	// Если запрошена пара SCTP SEQPACKET — демонстрация кадров напрямую
	if(transport == "sctpseq"){
		/**
		 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
		 */
		#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
			// Запускаем демонстрацию кадров поверх SCTP SEQPACKET
			return (demo_t().execute("Raw frames over SCTP SEQPACKET", event::type_t::SEQPACKET, event::protocol_t::SCTP, proto::http::version_t::HTTP1_1, pickTestPort(25600)) ? EXIT_SUCCESS : EXIT_FAILURE);
		/**
		 * Для прочих операционных систем SCTP недоступен
		 */
		#else
			// Выводим сообщение о недоступности транспорта на платформе
			cout << "SCTP is not available on this platform" << endl;
			// Возвращаем код отказа
			return EXIT_FAILURE;
		#endif
	}
	// Если запрошен транспорт SCTP STREAM — демонстрация кадров напрямую
	if(transport == "sctp"){
		/**
		 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
		 */
		#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
			// Запускаем демонстрацию кадров поверх SCTP STREAM
			return (demo_t().execute("Raw frames over SCTP STREAM", event::type_t::STREAM, event::protocol_t::SCTP, proto::http::version_t::HTTP1_1, pickTestPort(25500)) ? EXIT_SUCCESS : EXIT_FAILURE);
		/**
		 * Для прочих операционных систем SCTP недоступен
		 */
		#else
			// Выводим сообщение о недоступности транспорта на платформе
			cout << "SCTP is not available on this platform" << endl;
			// Возвращаем код отказа
			return EXIT_FAILURE;
		#endif
	}
	// Если транспорт задан явно и не HTTP/1.1 — подсказка вместо молчаливого переключения
	if(transport != "http1"){
		// Выводим подсказку по запуску приложения
		cout << args.usage() << endl;
		// Выходим из приложения с кодом отказа
		return EXIT_FAILURE;
	}
	// По умолчанию — демонстрация переключения протокола HTTP/1.1 поверх TCP
	return (demo_t().execute("HTTP/1.1 Upgrade over TCP", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1, pickTestPort(24800), scheme) ? EXIT_SUCCESS : EXIT_FAILURE);
}

/**
 * Возвращаем системный макрос OPTIONAL потребителю библиотеки
 */
#include "../../../include/sys/macro/restore.hpp"

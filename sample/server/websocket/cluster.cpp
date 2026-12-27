/**
 * @file cluster.cpp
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
 * @brief Пример работы с серверным фасадом WebSocket с активированным кластером
 *        в 4 процесса: clusterName/clusterCount(4)/clusterMode(ENABLED) базового сервера,
 *        мультипротокол HTTP/1.1 + HTTP/2 поверх TCP и HTTP/3 поверх QUIC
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
		// Признак принятого эха сообщения
		bool _echoed;
		// Признак открытого клиентского соединения
		bool _opened;
		// Признак отказа демонстрации по сторожевому таймауту
		bool _failed;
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
			// Если эхо ещё не доставлено — помечаем демонстрацию прерванной сторожевым таймаутом
			if(!this->_echoed)
				// Помечаем демонстрацию прерванной сторожевым таймаутом
				this->_failed = true;
			// Отправляем воркерам кластера команду завершения
			this->_server->clusterBroadcast("close", 5);
			// Останавливаем событие клиента
			this->_client->stop();
			// Будим цикл событий сервера
			this->_server->stop();
		}
		/**
		 * @brief Метод обработки сообщения воркера кластера
		 *
		 * @param pid  идентификатор процесса воркера
		 * @param data буфер данных сообщения
		 * @param size размер буфера данных сообщения
		 *
		 */
		void clusterMessage(const pid_t, const uint8_t * data, const size_t size) noexcept {
			// Если пришла команда завершения работы воркера
			if((data != nullptr) && (string(reinterpret_cast <const char *> (data), size) == "close"))
				// Останавливаем цикл событий воркера
				this->_server->stop();
			// Если пришло подтверждение обмена и демонстрация не прервана сторожевым таймаутом
			else if(!this->_failed && (size > 0) && !this->_echoed) {
				// Помечаем эхо доставленным
				this->_echoed = true;
				// Октет сигнала остановки кластера
				const uint8_t signal = 1;
				// Останавливаем кластер через обработчик уведомителя вне обработки сообщения
				this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
			}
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
			// Если соединение обслуживает воркер кластера
			if(this->_server->clusterFamily() == unit::cluster_t::family_t::CHILDREN){
				// Если эхо доставлено — подтверждаем мастеру обмен
				if(this->_echoed)
					// Отправляем мастеру подтверждение доставленного эха
					this->_server->clusterSend("echo", 4);
			// Иначе останавливаем клиента и будим цикл событий сервера
			} else {
				// Останавливаем событие клиента
				this->_client->stop();
				// Будим цикл событий сервера для возврата из start
				this->_server->stop();
			}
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
			// Воркер кластера не останавливает свои события — даём отработать сторожевому таймауту
			if(this->_server->clusterFamily() != unit::cluster_t::family_t::CHILDREN){
				// Останавливаем событие клиента
				this->_client->stop();
				// Будим цикл событий сервера для возврата из start
				this->_server->stop();
			}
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
			// Сбрасываем признак отказа по сторожевому таймауту для чистой демонстрации
			this->_failed = false;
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
				tls::coder::alpn::set(ctl, ((this->_version == proto::http::version_t::HTTP2) ? vector <tls::coder::alpn_t>{{7, "h2"}} : vector <tls::coder::alpn_t>{{9, "http/1.1"}}));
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
			// Устанавливаем имя кластера для сервера
			this->_server->clusterName("ANYKS");
			// Устанавливаем количество воркеров кластера для сервера
			this->_server->clusterCount(4);
			// Включаем режим кластера для сервера
			this->_server->clusterMode(event::mode_t::ENABLED);
			// Создаём событие сервера транспорта демонстрации
			this->_server->init(event::family_t::IPV4, this->_type, this->_protocol);
			// Устанавливаем схему HTTP-авторизации серверного фасада
			this->_server->scheme(this->_scheme);
			// Включаем мультипротокольный режим серверного фасада
			this->_server->multi(this->_multi);
			// Устанавливаем версию HTTP транспорта серверного фасада
			this->_server->version(this->_version);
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
			// Регистрируем коллбэк сообщения воркера кластера
			this->_server->on <void (const pid_t, const uint8_t *, const size_t)> ("cluster_message", &Demo::clusterMessage, this, _1, _2, _3);
			// Регистрируем коллбэк принятого сервером сообщения
			this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &Demo::serverMessage, this, _1, _2, _3, _4, _5);
			// Создаём событие клиента транспорта демонстрации
			this->_client->init(event::family_t::IPV4, this->_type, this->_protocol);
			// Устанавливаем схему HTTP-авторизации клиентского фасада
			this->_client->scheme(this->_scheme);
			// Устанавливаем версию HTTP транспорта клиентского фасада
			this->_client->version(this->_version);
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
			// Если включён режим кластера — дожидаемся завершения всех воркеров кластера
			if(this->_server->clusterMode() == event::mode_t::ENABLED){
				// Предельное время ожидания завершения воркеров кластера
				const auto deadline = chrono::steady_clock::now() + chrono::seconds(3);
				/**
				 * Ожидаем завершения всех воркеров кластера
				 */
				while(!this->_server->clusterWorkers().empty() && (chrono::steady_clock::now() < deadline))
					// Передаём управление планировщику до следующего опроса воркеров
					this_thread::sleep_for(chrono::milliseconds(10));
			}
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
		 _multi(false), _echoed(false),
		 _opened(false), _failed(false),
		 _port(24801), _watchdog(0),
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

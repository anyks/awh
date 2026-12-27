/**
 * @file proxy.cpp
 * @date 2026-12-25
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
 * @brief Пример работы единого клиента AWH через прокси-сервер — HTTP-прокси
 *        и SOCKS5, цели HTTP и Websocket, обычные и защищённые TLS, в том числе
 *        поверх SCTP (loopback)
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/unit/dns/dns.hpp"
#include "../../../include/server/socks5.hpp"
#include "../../../include/server/http/proxy.hpp"

/**
 * Подключаем общие средства примеров единого AWH
 */
#include "../../awh/common.hpp"

/**
 * @brief Класс демонстрационного окружения единого клиента AWH через прокси
 *
 */
typedef class ProxyDemo {
	public:
		/**
		 * @brief Описание ноги демонстрации обмена через прокси
		 *
		 */
		typedef struct Leg {
			// Признак защищённого TLS соединения с целью
			bool tls;
			// Признак использования SOCKS5-прокси вместо HTTP-прокси
			bool socks5;
			// Признак Websocket-цели вместо HTTP-цели
			bool websocket;
			// Тип сокета транспорта обмена с прокси-сервером
			event::type_t exchangeSocket;
			// Протокол транспорта обмена с прокси-сервером
			event::protocol_t exchangeProtocol;
			// Название ноги демонстрации
			string name;
			/**
			 * @brief Конструктор структуры "Leg"
			 *
			 */
			explicit Leg() noexcept :
			 tls(false), socks5(false), websocket(false),
			 exchangeSocket(event::type_t::STREAM),
			 exchangeProtocol(event::protocol_t::TCP), name{""} {}
		} leg_t;
	private:
		// Признак завершения обмена
		bool _done;
		// Признак отказа обмена
		bool _failed;
		// Признак получения Websocket-эха
		bool _echoed;
	private:
		// Код состояния HTTP-ответа
		uint16_t _code;
		// Порт прослушивания прокси-сервера
		uint16_t _proxyPort;
		// Порт прослушивания цели
		uint16_t _originPort;
	private:
		// Идентификатор события уведомителя сторожевого таймаута
		event::id_t _watchdog;
	private:
		// Резолвер доменных имён прокси-сервера
		unit::dns_t _dns;
		// Уведомитель сторожевого таймаута
		unit::notifier_t _notifier;
	private:
		// Адрес запроса клиента
		uri_t _url;
		// Собранное целью тело HTTP-запроса
		string _request;
		// Собранное клиентом тело HTTP-ответа
		string _response;
	private:
		// Клиентский фасад единого AWH
		unique_ptr <client::awh_t> _client;
		// Целевой серверный фасад единого AWH
		unique_ptr <server::awh_t> _origin;
		// Серверный фасад SOCKS5-прокси
		unique_ptr <server::socks5_t> _socks;
		// Серверный фасад HTTP-прокси
		unique_ptr <server::http_proxy_t> _proxy;
	private:
		/**
		 * @brief Метод остановки всех сторон обмена
		 *
		 */
		void finish() noexcept {
			// Останавливаем работу клиента
			if(this->_client != nullptr)
				// Останавливаем событие клиента
				this->_client->stop();
			// Если задан SOCKS5-прокси — останавливаем его работу
			if(this->_socks != nullptr)
				// Останавливаем работу прокси-сервера SOCKS5
				this->_socks->stop();
			// Иначе останавливаем работу HTTP-прокси
			else if(this->_proxy != nullptr)
				// Останавливаем работу прокси-сервера HTTP
				this->_proxy->stop();
			// Останавливаем работу целевого сервера
			if(this->_origin != nullptr)
				// Останавливаем работу целевого сервера
				this->_origin->stop();
		}
		/**
		 * @brief Метод обработки завершения ответа сервера клиентом
		 *
		 */
		void clientComplete(const uint64_t) noexcept {
			// Отмечаем завершение обмена
			this->_done = true;
			// Останавливаем все стороны обмена
			this->finish();
		}
		/**
		 * @brief Метод обработки отказа клиентского фасада
		 *
		 * @param code код отказа
		 *
		 */
		void clientError(const uint16_t code) noexcept {
			// Помечаем отказ обмена при ненулевом коде
			this->_failed = (code != 0);
			// Останавливаем все стороны обмена
			this->finish();
		}
		/**
		 * @brief Метод обработки триггера сторожевого таймаута
		 *
		 */
		void watchdog(const event::id_t, const size_t) noexcept {
			// Помечаем отказ обмена по таймауту
			this->_failed = true;
			// Останавливаем все стороны обмена
			this->finish();
		}
		/**
		 * @brief Метод обработки изменения статуса целевого сервера
		 *
		 * @param status статус состояния
		 *
		 */
		void originStatus(const event::status_t status) noexcept {
			// Если целевой сервер запущен
			if(status == event::status_t::LAUNCHED){
				// Начинаем прослушивание подключений целевого сервера
				this->_origin->listen(100);
				// Поднимаем прокси-сервер SOCKS5
				if(this->_socks != nullptr)
					// Запускаем прокси-сервер SOCKS5 в текущем цикле
					this->_socks->start();
				// Иначе поднимаем HTTP-прокси
				else
					// Запускаем прокси-сервер HTTP в текущем цикле
					this->_proxy->start();
			}
		}
		/**
		 * @brief Метод обработки изменения статуса прокси-сервера
		 *
		 * @param status статус состояния
		 *
		 */
		void proxyStatus(const event::status_t status) noexcept {
			// Если прокси-сервер запущен
			if(status == event::status_t::LAUNCHED){
				// Начинаем прослушивание подключений SOCKS5-прокси
				if(this->_socks != nullptr)
					// Начинаем прослушивание SOCKS5-прокси
					this->_socks->listen(100);
				// Иначе начинаем прослушивание HTTP-прокси
				else
					// Начинаем прослушивание HTTP-прокси
					this->_proxy->listen(100);
				// Запускаем клиента в текущем потоке цикла
				this->_client->start();
			}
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
		/**
		 * @brief Метод обработки сообщения Websocket клиентом
		 *
		 * @param data буфер данных сообщения
		 * @param size размер буфера данных сообщения
		 *
		 */
		void clientMessage(const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
			// Собираем принятое сообщение
			const string message((data != nullptr) ? reinterpret_cast <const char *> (data) : "", ((data != nullptr) ? size : 0));
			// Проверяем доставленное эхо сообщения
			this->_echoed = (message == "Hello AWH");
			// Закрываем Websocket-сессию
			this->_client->close(1000, "");
			// Отмечаем завершение обмена
			this->_done = true;
			// Останавливаем все стороны обмена
			this->finish();
		}
		/**
		 * @brief Метод обработки принятого целью тела HTTP-запроса
		 *
		 * @param data буфер данных тела
		 * @param size размер буфера данных тела
		 *
		 */
		void originBody(const event::id_t, const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
			// Дописываем принятые данные тела запроса
			if((data != nullptr) && (size > 0))
				// Дописываем данные в накопитель
				this->_request.append(reinterpret_cast <const char *> (data), size);
		}
		/**
		 * @brief Метод обработки сообщения Websocket целью
		 *
		 * @param cid  идентификатор события соединения
		 * @param sid  идентификатор потока
		 * @param data буфер данных сообщения
		 * @param size размер буфера данных сообщения
		 * @param text признак текстового сообщения
		 *
		 */
		void originMessage(const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
			// Отправляем эхо полученного сообщения
			this->_origin->sendMessage(cid, sid, data, size, text);
		}
		/**
		 * @brief Метод обработки завершения HTTP-запроса целью
		 *
		 * @param cid идентификатор события соединения
		 * @param sid идентификатор потока
		 *
		 */
		void originComplete(const event::id_t cid, const uint64_t sid) noexcept {
			// Заголовки ответа цели
			proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (200), "OK"));
			// Устанавливаем тип содержимого
			headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
			// Добавляем стандартные заголовки ответа
			static_cast <void> (headers.addDefaultHeaders());
			// Тело ответа цели
			const string payload(this->_request);
			// Очищаем собранное тело запроса
			this->_request.clear();
			// Отправляем эхо тела запроса клиенту
			this->_origin->send(cid, sid, headers, payload.data(), payload.size());
		}
		/**
		 * @brief Метод обработки открытия соединения клиентом
		 *
		 * @param sid идентификатор потока Websocket
		 *
		 */
		void clientOpen(const uint64_t sid) noexcept {
			// Если целью является Websocket
			if(this->_url.scheme() == "ws" || this->_url.scheme() == "wss")
				// Отправляем сообщение серверу
				this->_client->sendMessage(sid, "Hello AWH", 9, true);
			// Иначе отправляем HTTP-запрос
			else {
				// Заголовки HTTP-запроса
				proto::http::headers_t headers(make_unique <proto::http::request_t> (proto::http::version_t::HTTP1_1, proto::http::method_t::POST, "/echo"));
				// Дописываем заголовок адресата
				headers.emplace("Host", fmk::format("127.0.0.1:%u", this->_originPort), proto::http::headers_t::mode_t::REPLACE);
				// Добавляем стандартные заголовки запроса
				static_cast <void> (headers.addDefaultHeaders());
				// Отправляем запрос с телом
				this->_client->send(proto::http::method_t::POST, this->_url, headers, "Hello AWH", 9);
			}
		}
	public:
		/**
		 * @brief Метод выполнения демонстрации обмена через прокси
		 *
		 * @param leg описание ноги демонстрации
		 * @return    признак успешного обмена
		 *
		 */
		bool execute(const leg_t & leg) noexcept {
			// Сбрасываем признаки прошлой демонстрации
			this->_done = (this->_failed = this->_echoed = false);
			// Сбрасываем код ответа прошлой демонстрации
			this->_code = 0;
			// Очищаем собранное целью тело запроса
			this->_request.clear();
			// Очищаем собранное клиентом тело ответа
			this->_response.clear();
			// Подбираем свободный порт цели
			this->_originPort = pickTestPort(29100);
			// Подбираем свободный порт прокси-сервера
			this->_proxyPort = pickTestPort(29300);
			// Выводим название запускаемой демонстрации
			cout << "== " << leg.name << " ==" << endl;
			// Создаём цель и клиент с контекстами TLS либо без них
			if(leg.tls){
				// Контекст безопасности цели
				const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
				// Устанавливаем ALPN протокола HTTP/1.1 цели
				tls::coder::alpn::set(cts, {{0, "http/1.1"}});
				// Устанавливаем сертификат цели
				tls::coder::certificate::set(cts, "../sh/certificates/server/cert.pem");
				// Устанавливаем приватный ключ цели
				tls::coder::certificate::privateKey(cts, "../sh/certificates/server/key.pem");
				// Отключаем проверку имени сервера в сертификате цели
				tls::coder::sni::validate(cts, false);
				// Создаём целевой серверный фасад на контексте безопасности
				this->_origin = make_unique <server::awh_t> (cts);
				// Контекст безопасности клиента к цели
				const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
				// Устанавливаем ALPN протокола HTTP/1.1 клиенту
				tls::coder::alpn::set(ctl, {{0, "http/1.1"}});
				// Отключаем проверку имени сервера в сертификате клиента
				tls::coder::sni::validate(ctl, false);
				// Создаём клиентский фасад на транспорте безопасности
				this->_client = make_unique <client::awh_t> (tls::coder::io::transport(ctl));
			// Иначе стороны создаются без контекста безопасности
			} else {
				// Создаём целевой серверный фасад без TLS
				this->_origin = make_unique <server::awh_t> ();
				// Создаём клиентский фасад без TLS
				this->_client = make_unique <client::awh_t> ();
			}
			// Устанавливаем версию HTTP целевого сервера
			this->_origin->version(proto::http::version_t::HTTP1_1);
			// Адрес слушателя цели на локальной петле
			uri_t originAddress;
			// Разбираем адрес цели с учётом TLS
			originAddress.parse(string((leg.tls ? "https" : "http")) + "://127.0.0.1:" + to_string(this->_originPort));
			// Настраиваем слушатель цели по адресу
			if(!this->_origin->bind(originAddress))
				// Возвращаем отказ настройки цели
				return false;
			// Регистрируем отклик статуса цели
			this->_origin->on <void (const event::status_t)> ("status", &ProxyDemo::originStatus, this, _1);
			// Регистрируем отклик принятого целью тела запроса
			this->_origin->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &ProxyDemo::originBody, this, _1, _2, _3, _4, _5);
			// Регистрируем отклик завершения HTTP-запроса целью
			this->_origin->on <void (const event::id_t, const uint64_t)> ("complete", &ProxyDemo::originComplete, this, _1, _2);
			// Регистрируем отклик сообщения Websocket целью
			this->_origin->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &ProxyDemo::originMessage, this, _1, _2, _3, _4, _5);
			// Создаём выбранный вид прокси-сервера
			if(leg.socks5)
				// Создаём серверный фасад SOCKS5-прокси
				this->_socks = make_unique <server::socks5_t> (& this->_dns);
			// Иначе создаём HTTP-прокси
			else
				// Создаём серверный фасад HTTP-прокси
				this->_proxy = make_unique <server::http_proxy_t> (& this->_dns);
			// Активный серверный фасад прокси
			server_t * proxy = ((this->_socks != nullptr) ? static_cast <server_t *> (this->_socks.get()) : static_cast <server_t *> (this->_proxy.get()));
			// Инициализируем событие прокси-сервера транспортом обмена
			proxy->init(event::family_t::IPV4, leg.exchangeSocket, leg.exchangeProtocol);
			// Если задан SOCKS5-прокси — устанавливаем транспорт его исходящих соединений
			if(this->_socks != nullptr)
				// Устанавливаем транспорт исходящих соединений SOCKS5-прокси
				this->_socks->targetTransport(event::type_t::STREAM, event::protocol_t::TCP);
			// Иначе устанавливаем транспорт исходящих соединений HTTP-прокси
			else
				// Устанавливаем транспорт исходящих соединений HTTP-прокси
				this->_proxy->targetTransport(event::type_t::STREAM, event::protocol_t::TCP);
			// Устанавливаем хост прокси-сервера на локальной петле
			proxy->setHost("127.0.0.1");
			// Устанавливаем порт прослушивания прокси-сервера
			proxy->setPort(this->_proxyPort);
			// Регистрируем отклик статуса прокси-сервера
			proxy->on <void (const event::status_t)> ("status", &ProxyDemo::proxyStatus, this, _1);
			// Регистрируем перевод принятых сокетов прокси в неблокирующий режим
			proxy->on <void (const event::id_t, const event::id_t)> ("accept", [proxy](const event::id_t, const event::id_t cid) noexcept {
				// Переводим принятый сокет в неблокирующий режим
				proxy->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
			}, _1, _2);
			// Если используется HTTP-прокси, настраиваем авторизацию Basic
			if(this->_proxy != nullptr){
				// Устанавливаем область авторизации HTTP-прокси
				this->_proxy->realm("proxy.local");
				// Устанавливаем схему авторизации HTTP-прокси
				this->_proxy->scheme(proto::http::auth_t::type_t::BASIC);
				// Регистрируем проверку пары логин/пароль HTTP-прокси
				this->_proxy->callbackCheckUser([](const string & user, const string & pass) noexcept -> bool {
					// Проверяем эталонную пару логин/пароль прокси
					return ((user == "testuser") && (pass == "testpass"));
				});
			// Иначе настраиваем авторизацию SOCKS5-прокси
			} else
				// Регистрируем проверку пары логин/пароль SOCKS5-прокси
				this->_socks->on <bool (const string &, const string &)> ("auth", [](const string & user, const string & pass) noexcept -> bool {
					// Проверяем эталонную пару логин/пароль прокси
					return ((user == "testuser") && (pass == "testpass"));
				}, _1, _2);
			// Устанавливаем режим прикладного протокола клиента
			this->_client->mode((leg.websocket ? client::awh_t::mode_t::WEBSOCKET : client::awh_t::mode_t::HTTP));
			// Устанавливаем версию HTTP клиента
			this->_client->version(proto::http::version_t::HTTP1_1);
			// Адрес прокси-сервера с учётными данными авторизации
			uri_t proxyAddress;
			// Разбираем адрес прокси-сервера с учётными данными
			proxyAddress.parse(string((leg.socks5 ? "socks5" : "http")) + "://testuser:testpass@127.0.0.1:" + to_string(this->_proxyPort));
			// Устанавливаем прокси-сервер с учётными данными
			this->_client->proxy(proxyAddress);
			// Устанавливаем транспорт целевого соединения прокси
			this->_client->proxyTarget(event::type_t::STREAM, event::protocol_t::TCP);
			// Устанавливаем транспорт обмена с прокси-сервером
			this->_client->proxyExchange(leg.exchangeSocket, leg.exchangeProtocol);
			// Схема адреса цели запроса
			const string scheme = (leg.websocket ? (leg.tls ? "wss" : "ws") : (leg.tls ? "https" : "http"));
			// Путь цели запроса
			const string path = (leg.websocket ? "/chat" : "/echo");
			// Разбираем адрес цели запроса клиента
			this->_url.parse(scheme + "://127.0.0.1:" + to_string(this->_originPort) + path);
			// Подготавливаем подключение клиента по адресу цели
			if(!this->_client->open(this->_url))
				// Возвращаем отказ подготовки подключения
				return false;
			// Регистрируем отклик открытия соединения клиентом
			this->_client->on <void (const uint64_t)> ("open", &ProxyDemo::clientOpen, this, _1);
			// Регистрируем отклик отказа клиентского фасада
			this->_client->on <void (const uint16_t)> ("error", &ProxyDemo::clientError, this, _1);
			// Регистрируем отклик завершения ответа сервера
			this->_client->on <void (const uint64_t)> ("complete", &ProxyDemo::clientComplete, this, _1);
			// Регистрируем отклик строки ответа сервера
			this->_client->on <void (const uint64_t, const uint16_t, const string &)> ("response", &ProxyDemo::clientResponse, this, _1, _2, _3);
			// Регистрируем отклик тела ответа сервера
			this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &ProxyDemo::clientBody, this, _1, _2, _3, _4);
			// Регистрируем отклик сообщения Websocket клиентом
			this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &ProxyDemo::clientMessage, this, _1, _2, _3, _4);
			// Создаём событие уведомителя сторожевого таймаута
			this->_watchdog = this->_notifier.create();
			// Регистрируем отклик триггера уведомителя
			this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &ProxyDemo::watchdog, this, _1, _2);
			// Обещание завершения работы фонового потока цикла событий
			promise <void> finished;
			// Ожидание завершения работы фонового потока цикла событий
			future <void> waiter = finished.get_future();
			// Запускаем целевой сервер в фоновом потоке
			thread worker([this, &finished]() noexcept {
				// Запускаем цикл событий целевого сервера
				this->_origin->start();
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
			// Признак успешного выполнения обмена
			const bool success = (leg.websocket ? (!this->_failed && this->_echoed) : (!this->_failed && this->_done && (this->_code == 200) && (this->_response == "Hello AWH")));
			// Выводим итог обмена через прокси
			cout << "Proxy " << (leg.websocket ? "Websocket" : "HTTP") << " echo: " << (success ? "OK" : "FAIL") << ", code=" << this->_code << ", body=\"" << this->_response << "\"" << endl;
			// Возвращаем признак успешного обмена
			return success;
		}
		/**
		 * @brief Конструктор класса "ProxyDemo"
		 *
		 */
		explicit ProxyDemo() noexcept :
		 _done(false), _failed(false), _echoed(false),
		 _code(0), _proxyPort(0), _originPort(0), _watchdog(0),
		 _request{""}, _response{""}, _client(nullptr),
		 _origin(nullptr), _socks(nullptr), _proxy(nullptr) {}
} proxy_demo_t;

/**
 * @brief Точка входа демонстрации единого клиента AWH через прокси-сервер
 *
 * @return код завершения работы
 *
 */
int32_t main() noexcept {
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Список ног демонстрации обмена через прокси
	vector <proxy_demo_t::leg_t> legs;
	// Создаём ногу HTTP-цели через HTTP-прокси
	proxy_demo_t::leg_t httpProxy;
	// Устанавливаем название ноги
	httpProxy.name = "HTTP target via HTTP proxy over TCP";
	// Добавляем ногу в список
	legs.push_back(httpProxy);
	// Создаём ногу HTTP-цели через SOCKS5-прокси
	proxy_demo_t::leg_t socksProxy;
	// Устанавливаем название ноги
	socksProxy.name = "HTTP target via SOCKS5 proxy over TCP";
	// Включаем SOCKS5-прокси
	socksProxy.socks5 = true;
	// Добавляем ногу в список
	legs.push_back(socksProxy);
	// Создаём ногу Websocket-цели через HTTP-прокси
	proxy_demo_t::leg_t wsProxy;
	// Устанавливаем название ноги
	wsProxy.name = "Websocket target via HTTP proxy over TCP";
	// Выбираем Websocket-цель
	wsProxy.websocket = true;
	// Добавляем ногу в список
	legs.push_back(wsProxy);
	// Создаём ногу Websocket-цели через SOCKS5-прокси
	proxy_demo_t::leg_t wsSocks;
	// Устанавливаем название ноги
	wsSocks.name = "Websocket target via SOCKS5 proxy over TCP";
	// Включаем SOCKS5-прокси
	wsSocks.socks5 = true;
	// Выбираем Websocket-цель
	wsSocks.websocket = true;
	// Добавляем ногу в список
	legs.push_back(wsSocks);
	// Создаём ногу защищённой HTTP-цели через HTTP-прокси
	proxy_demo_t::leg_t httpsProxy;
	// Устанавливаем название ноги
	httpsProxy.name = "HTTPS target via HTTP proxy over TCP";
	// Включаем TLS к цели
	httpsProxy.tls = true;
	// Добавляем ногу в список
	legs.push_back(httpsProxy);
	// Создаём ногу защищённой Websocket-цели через HTTP-прокси
	proxy_demo_t::leg_t wssProxy;
	// Устанавливаем название ноги
	wssProxy.name = "WSS target via HTTP proxy over TCP";
	// Включаем TLS к цели
	wssProxy.tls = true;
	// Выбираем Websocket-цель
	wssProxy.websocket = true;
	// Добавляем ногу в список
	legs.push_back(wssProxy);
	/**
	 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Создаём ногу HTTP-цели через HTTP-прокси поверх SCTP STREAM
		proxy_demo_t::leg_t sctpHttp;
		// Устанавливаем название ноги
		sctpHttp.name = "HTTP target via HTTP proxy over SCTP STREAM";
		// Устанавливаем транспорт SCTP обмена с прокси-сервером
		sctpHttp.exchangeProtocol = event::protocol_t::SCTP;
		// Добавляем ногу в список
		legs.push_back(sctpHttp);
		// Создаём ногу Websocket-цели через HTTP-прокси поверх SCTP STREAM
		proxy_demo_t::leg_t sctpWs;
		// Устанавливаем название ноги
		sctpWs.name = "Websocket target via HTTP proxy over SCTP STREAM";
		// Выбираем Websocket-цель
		sctpWs.websocket = true;
		// Устанавливаем транспорт SCTP обмена с прокси-сервером
		sctpWs.exchangeProtocol = event::protocol_t::SCTP;
		// Добавляем ногу в список
		legs.push_back(sctpWs);
	#endif
	// Признак успеха всех демонстраций
	bool success = true;
	/**
	 * Перебираем ноги демонстрации
	 */
	for(const auto & leg : legs){
		// Запускаем демонстрацию обмена через прокси
		if(!proxy_demo_t().execute(leg))
			// Помечаем неуспех набора демонстраций
			success = false;
	}
	// Возвращаем итог выполнения всех демонстраций
	return (success ? EXIT_SUCCESS : EXIT_FAILURE);
}

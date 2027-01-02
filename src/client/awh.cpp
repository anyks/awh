/**
 * @file awh.cpp
 * @date 2026-12-23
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
 * @brief Реализация единого клиентского фасада AWH — выбор протокола по URL,
 *        настройка HTTP- и Websocket-клиентов, синхронный HTTP-обмен
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <atomic>
#include <thread>
#include <chrono>
#include <optional>
#include <condition_variable>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/fmk.hpp"
#include "../../include/sys/log.hpp"
#include "../../include/client/awh.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;
/**
 * Используем пространство имён местозаполнителей
 */
using namespace std::placeholders;

/**
 * @brief Вспомогательные типы синхронного обмена
 *
 */
namespace {
	/**
	 * Используем пространство имён AWH
	 */
	using namespace awh;

	/**
	 * @brief Блокировка ожидания на условной переменной
	 *
	 */
	typedef class WaitGuard {
		private:
			// Состояние блокировки
			lock_state_t <> & _mtx;
			// Захваченный локер
			optional <locker_t <>> _locker;
		public:
			/**
			 * @brief Метод захвата блокировки
			 *
			 */
			void lock() noexcept {
				// Если блокировка уже захвачена
				if(this->_locker.has_value())
					// Выходим без повторного захвата
					return;
				// Захватываем блокировку
				this->_locker.emplace(this->_mtx);
			}
			/**
			 * @brief Метод разблокировки
			 *
			 */
			void unlock() noexcept {
				// Освобождаем захваченную блокировку
				this->_locker.reset();
			}
			/**
			 * @brief Конструктор класса Вспомогательные типы синхронного обмена
			 *
			 * @param mtx состояние блокировки
			 *
			 */
			explicit WaitGuard(lock_state_t <> & mtx) noexcept : _mtx(mtx) {
				// Захватываем блокировку
				this->lock();
			}
			/**
			 * @brief Деструктор: освобождаем блокировку
			 *
			 */
			~WaitGuard() noexcept {
				// Освобождаем блокировку
				this->unlock();
			}
	} wait_guard_t;

	/**
	 * @brief Функция проверки пригодности URI для подключения
	 *
	 * @param uri разбираемый адрес
	 * @return    результат проверки
	 *
	 */
	static __AWH_INLINE__ bool __awh_uri_ready__(const uri_t & uri) noexcept {
		// Адрес пригоден при наличии схемы и хоста
		return ((uri.type() != uri_t::type_t::NONE) && !uri.scheme().empty() && !uri.host().empty());
	}
};

/**
 * @brief Состояние синхронного HTTP-обмена
 *
 */
struct awh::client::Awh::Sync {
	// Признак завершения обмена
	bool done;
	// Признак выполненной остановки локального клиента
	bool stopped;
	// Признак отмены обмена таймаутом
	bool cancelled;
	// Код состояния ответа
	uint16_t code;
	// Код ошибки обмена
	uint16_t error;
	// Идентификатор запроса
	uint64_t rid;
	// Итоговый адрес запроса после перенаправлений
	uri_t url;
	// Состояние блокировки
	lock_state_t <> mtx;
	// Условная переменная завершения
	condition_variable_any waiter;
	// Метод запроса
	proto::http::method_t method;
	// Заголовки ответа
	proto::http::headers_t headers;
	// Подготовленные заголовки запроса
	proto::http::headers_t requestHeaders;
	// Цель запроса
	string target;
	// Сообщение кода состояния ответа
	string message;
	// Тело ответа
	vector <uint8_t> body;
	// Тело запроса
	vector <uint8_t> requestBody;
	// Владелец локального клиента активного цикла
	unique_ptr <web_t> client;
	// Указатель на выполняющий обмен клиент
	web_t * handle;
	/**
	 * @brief Конструктор структуры единого клиента AWH
	 *
	 * @param method         метод запроса
	 * @param target         цель запроса
	 * @param requestHeaders заголовки запроса
	 * @param requestBody    тело запроса
	 * @param client         объект HTTP-клиента
	 *
	 */
	explicit Sync(const proto::http::method_t method, const string & target, const proto::http::headers_t & requestHeaders, const vector <uint8_t> & requestBody, web_t * client) noexcept :
	 done(false), stopped(false), cancelled(false), code(0), error(0), rid(0),
	 method(method), requestHeaders(requestHeaders), target(target), message{""},
	 requestBody(requestBody), client(nullptr), handle(client) {}
};

/**
 * @brief Конструктор структуры активации компрессии/декомпрессии Websocket
 *
 */
awh::client::Awh::Permessage::Permessage() noexcept : encode(false), decode(false) {}

/**
 * @brief Метод проверки успешного ответа
 *
 * @return результат проверки
 *
 */
bool awh::client::Awh::Response::ok() const noexcept {
	// Проверяем отсутствие ошибки и успешный код состояния
	return ((this->error == 0) && (this->code >= 200) && (this->code < 300));
}
/**
 * @brief Конструктор структуры ответа от удалённого сервера на запрос ICMP-клиента
 *
 */
awh::client::Awh::Response::Response() noexcept :
 code(0), error(0), message{""} {}

/**
 * @brief Метод передачи общих откликов HTTP-клиенту
 *
 * @param client объект HTTP-клиента
 *
 */
void awh::client::Awh::subscribe(web_t & client) noexcept {
	// Передаём отклик открытия соединения
	client.on <void (const uint64_t)> ("open", [this](const uint64_t id) noexcept {
		// Выводим событие открытия соединения
		this->_callback.call <void (const uint64_t)> ("open", id);
	}, _1);
	// Передаём отклик ошибки
	client.on <void (const uint16_t)> ("error", [this](const uint16_t code) noexcept {
		// Выводим событие ошибки
		this->_callback.call <void (const uint16_t)> ("error", code);
	}, _1);
	// Передаём отклик завершения ответа
	client.on <void (const uint64_t)> ("complete", [this](const uint64_t rid) noexcept {
		// Выводим событие завершения ответа
		this->_callback.call <void (const uint64_t)> ("complete", rid);
	}, _1);
	// Передаём отклик готовности отправки
	client.on <void (const uint64_t)> ("writable", [this](const uint64_t rid) noexcept {
		// Выводим событие готовности отправки
		this->_callback.call <void (const uint64_t)> ("writable", rid);
	}, _1);
	// Передаём отклик заголовков ответа
	client.on <void (const uint64_t, const proto::http::headers_t &)> ("headers", [this](const uint64_t rid, const proto::http::headers_t & headers) noexcept {
		// Выводим событие заголовков ответа
		this->_callback.call <void (const uint64_t, const proto::http::headers_t &)> ("headers", rid, headers);
	}, _1, _2);
	// Передаём отклик трейлеров ответа
	client.on <void (const uint64_t, const proto::http::headers_t &)> ("trailers", [this](const uint64_t rid, const proto::http::headers_t & trailers) noexcept {
		// Выводим событие трейлеров ответа
		this->_callback.call <void (const uint64_t, const proto::http::headers_t &)> ("trailers", rid, trailers);
	}, _1, _2);
	// Передаём отклик строки ответа
	client.on <void (const uint64_t, const uint16_t, const string &)> ("response", [this](const uint64_t rid, const uint16_t code, const string & message) noexcept {
		// Выводим событие строки ответа
		this->_callback.call <void (const uint64_t, const uint16_t, const string &)> ("response", rid, code, message);
	}, _1, _2, _3);
	// Передаём отклик перенаправления
	client.on <void (const uint64_t, const uint32_t, const string &)> ("redirect", [this](const uint64_t rid, const uint32_t code, const string & location) noexcept {
		// Выводим событие перенаправления
		this->_callback.call <void (const uint64_t, const uint32_t, const string &)> ("redirect", rid, code, location);
	}, _1, _2, _3);
	// Передаём отклик тела ответа
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", [this](const uint64_t rid, const uint8_t * data, const size_t size, const bool end) noexcept {
		// Выводим событие тела ответа
		this->_callback.call <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", rid, data, size, end);
	}, _1, _2, _3, _4);
}
/**
 * @brief Метод передачи общих откликов Websocket-клиенту
 *
 * @param client объект Websocket-клиента
 *
 */
void awh::client::Awh::subscribe(websocket_t & client) noexcept {
	// Передаём отклик открытия сессии
	client.on <void (const uint64_t)> ("open", [this](const uint64_t sid) noexcept {
		// Запоминаем идентификатор открытой сессии
		this->_wid = sid;
		// Выводим событие открытия сессии
		this->_callback.call <void (const uint64_t)> ("open", sid);
	}, _1);
	// Передаём отклик ошибки
	client.on <void (const uint16_t)> ("error", [this](const uint16_t code) noexcept {
		// Выводим событие ошибки
		this->_callback.call <void (const uint16_t)> ("error", code);
	}, _1);
	// Передаём отклик закрытия сессии
	client.on <void (const uint64_t, const uint16_t)> ("close", [this](const uint64_t sid, const uint16_t code) noexcept {
		// Сбрасываем идентификатор закрытой сессии
		if(this->_wid == sid)
			// Сбрасываем активную сессию
			this->_wid = 0;
		// Выводим событие закрытия сессии
		this->_callback.call <void (const uint64_t, const uint16_t)> ("close", sid, code);
	}, _1, _2);
	// Передаём отклик проверки доступности
	client.on <void (const uint64_t, const uint8_t *, const size_t)> ("ping", [this](const uint64_t sid, const uint8_t * data, const size_t size) noexcept {
		// Выводим событие проверки доступности
		this->_callback.call <void (const uint64_t, const uint8_t *, const size_t)> ("ping", sid, data, size);
	}, _1, _2, _3);
	// Передаём отклик ответа на проверку доступности
	client.on <void (const uint64_t, const uint8_t *, const size_t)> ("pong", [this](const uint64_t sid, const uint8_t * data, const size_t size) noexcept {
		// Выводим событие ответа на проверку доступности
		this->_callback.call <void (const uint64_t, const uint8_t *, const size_t)> ("pong", sid, data, size);
	}, _1, _2, _3);
	// Передаём отклик сообщения
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [this](const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
		// Выводим событие сообщения
		this->_callback.call <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", sid, data, size, text);
	}, _1, _2, _3, _4);
}
/**
 * @brief Метод проверки применимости режима к схеме URL
 *
 * @param url адрес назначения
 * @return    выбранный прикладной протокол либо NONE при отказе
 *
 */
awh::client::Awh::mode_t awh::client::Awh::select(const uri_t & url) const noexcept {
	// Признак HTTP-схемы адреса
	const bool http = ((url.scheme() == "http") || (url.scheme() == "https"));
	// Признак Websocket-схемы адреса
	const bool websocket = ((url.scheme() == "ws") || (url.scheme() == "wss"));
	// Если схема не относится к поддерживаемым, отказываем
	if(!http && !websocket)
		// Возвращаем признак отказа
		return mode_t::AUTO;
	// Если режим задан явно
	if(this->_mode != mode_t::AUTO){
		// Проверяем совместимость явного режима со схемой
		if(((this->_mode == mode_t::HTTP) && http) || ((this->_mode == mode_t::WEBSOCKET) && websocket))
			// Возвращаем выбранный режим
			return this->_mode;
		// Возвращаем признак отказа
		return mode_t::AUTO;
	}
	// Возвращаем протокол, соответствующий схеме адреса
	return (http ? mode_t::HTTP : mode_t::WEBSOCKET);
}
/**
 * @brief Метод настройки HTTP-клиента по адресу
 *
 * @param client объект HTTP-клиента
 * @param url    адрес назначения
 * @return       результат настройки
 *
 */
bool awh::client::Awh::setup(web_t & client, const uri_t & url) noexcept {
	// Тип сокета транспорта
	event::type_t type = this->_type;
	// Протокол транспорта
	event::protocol_t protocol = this->_protocol;
	// Если транспорт не задан явно, выбираем его по версии HTTP
	if(protocol == event::protocol_t::NONE){
		// Для HTTP/3 используется QUIC, для остальных версий — TCP
		if(this->_version == proto::http::version_t::HTTP3){
			// Устанавливаем датаграммный транспорт QUIC
			type = event::type_t::DATAGRAM;
			// Устанавливаем протокол QUIC
			protocol = event::protocol_t::QUIC;
		// Для остальных версий используется потоковый TCP
		} else {
			// Устанавливаем потоковый транспорт
			type = event::type_t::STREAM;
			// Устанавливаем протокол TCP
			protocol = event::protocol_t::TCP;
		}
	// Если тип сокета не задан, используем потоковый
	} else if(type == event::type_t::NONE)
		// Устанавливаем потоковый тип сокета
		type = event::type_t::STREAM;
	// Инициализируем событие клиента
	client.init(this->_family, type, protocol);
	// Для QUIC применяем транспортные параметры соединения
	if(protocol == event::protocol_t::QUIC)
		// Устанавливаем транспортные параметры QUIC
		client.params(this->_quic);
	// Устанавливаем неблокирующие опции транспорта
	client.setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK);
	// Устанавливаем версию протокола HTTP
	client.version(this->_version);
	// Устанавливаем предел автоматических перенаправлений
	client.redirects(this->_redirects);
	// Если заданы встроенные кодеки компрессии, передаём их клиенту
	if(!this->_compressors.empty())
		// Устанавливаем список встроенных кодеков компрессии
		client.compressors(this->_compressors);
	/**
	 * Перебираем произвольные кодеки компрессии
	 */
	for(const auto & codec : this->_codecs)
		// Передаём произвольный кодек компрессии клиенту
		client.codec(codec.first, codec.second.first, codec.second.second);
	// Устанавливаем адрес назначения
	if(!client.setTarget(url.host()) || !client.setTargetPort(url.port()))
		// Возвращаем отказ настройки
		return false;
	// Логин пользователя из настроек либо из userinfo адреса
	const string username = (!this->_user.empty() ? this->_user : url.user().username);
	// Пароль пользователя из настроек либо из userinfo адреса
	const string password = (!this->_pass.empty() ? this->_pass : url.user().password);
	// Устанавливаем схему авторизации из настроек либо BASIC при наличии логина
	if(this->_scheme != proto::http::auth_t::type_t::NONE)
		// Устанавливаем заданную схему авторизации
		client.scheme(this->_scheme, this->_hash);
	// Если схема не задана, но передан логин
	else if(!username.empty())
		// Устанавливаем базовую авторизацию
		client.scheme(proto::http::auth_t::type_t::BASIC);
	// Если передан логин, устанавливаем логин пользователя
	if(!username.empty())
		// Устанавливаем логин пользователя
		client.user(username);
	// Если передан пароль, устанавливаем пароль пользователя
	if(!password.empty())
		// Устанавливаем пароль пользователя
		client.pass(password);
	// Если задана метка подписи запроса, устанавливаем её
	if(!this->_label.empty())
		// Устанавливаем метку подписи запроса
		client.label(this->_label);
	// Если задан токен доступа, устанавливаем его
	if(!this->_token.empty())
		// Устанавливаем токен доступа
		client.token(this->_token);
	// Если задан идентификатор ключа подписи, устанавливаем его
	if(!this->_keyId.empty())
		// Устанавливаем идентификатор ключа подписи
		client.keyId(this->_keyId);
	// Если задан секретный ключ подписи, устанавливаем его
	if(!this->_key.empty())
		// Устанавливаем секретный ключ подписи
		client.key(this->_key);
	// Если задан прокси-сервер, настраиваем его
	if(::__awh_uri_ready__(this->_proxy)){
		// Создаём параметры прокси-сервера
		web_t::proxy_t settings;
		// Устанавливаем адрес прокси-сервера
		settings.host = this->_proxy.host();
		// Устанавливаем порт прокси-сервера
		settings.port = this->_proxy.port();
		// Устанавливаем логин прокси-сервера
		settings.user = this->_proxy.user().username;
		// Устанавливаем пароль прокси-сервера
		settings.pass = this->_proxy.user().password;
		// Устанавливаем транспорт целевого соединения
		settings.target.socket = this->_proxyTargetType;
		// Устанавливаем транспорт обмена с прокси-сервером
		settings.exchange.socket = this->_proxyExchangeType;
		// Устанавливаем протокол целевого соединения
		settings.target.protocol = this->_proxyTargetProtocol;
		// Устанавливаем протокол обмена с прокси-сервером
		settings.exchange.protocol = this->_proxyExchangeProtocol;
		// Устанавливаем алгоритм хэширования авторизации на прокси-сервере
		settings.hash = proto::http::auth_t::hash_t::NONE;
		// Устанавливаем версию HTTP обмена с прокси-сервером
		settings.version = proto::http::version_t::HTTP1_1;
		// Устанавливаем схему авторизации на прокси-сервере
		settings.scheme = (!this->_proxy.user().username.empty() ? proto::http::auth_t::type_t::BASIC : proto::http::auth_t::type_t::NONE);
		// Устанавливаем контекст TLS для защищённого прокси-сервера
		settings.ctl = (((this->_proxy.scheme() == "https") && (this->_ctl > 0)) ? this->_ctl : 0);
		// Определяем тип прокси-клиента по схеме адреса
		settings.type = (((this->_proxy.scheme() == "socks5") || (this->_proxy.scheme() == "socks5h")) ? web_t::proxy_t::type_t::SOCKS5 : web_t::proxy_t::type_t::HTTP);
		// Устанавливаем параметры прокси-сервера
		client.proxy(settings);
	}
	// Возвращаем успешную настройку
	return true;
}
/**
 * @brief Метод настройки Websocket-клиента по адресу
 *
 * @param client объект Websocket-клиента
 * @param url    адрес назначения
 * @return       результат настройки
 *
 */
bool awh::client::Awh::setup(websocket_t & client, const uri_t & url) noexcept {
	// Тип сокета транспорта
	event::type_t type = this->_type;
	// Протокол транспорта
	event::protocol_t protocol = this->_protocol;
	// Если транспорт не задан явно, выбираем его по версии HTTP
	if(protocol == event::protocol_t::NONE){
		// Для HTTP/3 используется QUIC, для остальных версий — TCP
		if(this->_version == proto::http::version_t::HTTP3){
			// Устанавливаем датаграммный транспорт QUIC
			type = event::type_t::DATAGRAM;
			// Устанавливаем протокол QUIC
			protocol = event::protocol_t::QUIC;
		// Для остальных версий используется потоковый TCP
		} else {
			// Устанавливаем потоковый транспорт
			type = event::type_t::STREAM;
			// Устанавливаем протокол TCP
			protocol = event::protocol_t::TCP;
		}
	// Если тип сокета не задан, используем потоковый
	} else if(type == event::type_t::NONE)
		// Устанавливаем потоковый тип сокета
		type = event::type_t::STREAM;
	// Инициализируем событие клиента
	client.init(this->_family, type, protocol);
	// Для QUIC применяем транспортные параметры соединения
	if(protocol == event::protocol_t::QUIC)
		// Устанавливаем транспортные параметры QUIC
		client.params(this->_quic);
	// Устанавливаем неблокирующие опции транспорта
	client.setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK);
	// Устанавливаем версию протокола HTTP
	client.version(this->_version);
	// Включаем поддержку permessage-deflate при необходимости
	client.permessageDeflate((this->_permessage.encode || this->_permessage.decode));
	// Запрещаем кодирование, если направление не включено
	if(!this->_permessage.encode)
		// Отключаем сжатие исходящих сообщений
		client.permessageDeflate(compressor::event_t::ENCODE, false);
	// Запрещаем декодирование, если направление не включено
	if(!this->_permessage.decode)
		// Отключаем приём сжатых сообщений
		client.permessageDeflate(compressor::event_t::DECODE, false);
	// Если задан источник запроса, передаём его клиенту
	if(!this->_origin.empty())
		// Устанавливаем заголовок Origin запроса
		client.origin(this->_origin);
	// Если заданы предлагаемые подпротоколы, передаём их клиенту
	if(!this->_subprotocols.empty())
		// Устанавливаем список предлагаемых подпротоколов
		client.subprotocols(this->_subprotocols);
	// Устанавливаем путь запроса переключения протокола
	client.path(url.print(uri_t::item_t::REQUEST));
	// Устанавливаем адрес назначения
	if(!client.setTarget(url.host()) || !client.setTargetPort(url.port()))
		// Возвращаем отказ настройки
		return false;
	// Логин пользователя из настроек либо из userinfo адреса
	const string username = (!this->_user.empty() ? this->_user : url.user().username);
	// Пароль пользователя из настроек либо из userinfo адреса
	const string password = (!this->_pass.empty() ? this->_pass : url.user().password);
	// Устанавливаем схему авторизации из настроек либо BASIC при наличии логина
	if(this->_scheme != proto::http::auth_t::type_t::NONE)
		// Устанавливаем заданную схему авторизации
		client.scheme(this->_scheme, this->_hash);
	// Если схема не задана, но передан логин
	else if(!username.empty())
		// Устанавливаем базовую авторизацию
		client.scheme(proto::http::auth_t::type_t::BASIC);
	// Если передан логин, устанавливаем логин пользователя
	if(!username.empty())
		// Устанавливаем логин пользователя
		client.user(username);
	// Если передан пароль, устанавливаем пароль пользователя
	if(!password.empty())
		// Устанавливаем пароль пользователя
		client.pass(password);
	// Если задана метка подписи запроса, устанавливаем её
	if(!this->_label.empty())
		// Устанавливаем метку подписи запроса
		client.label(this->_label);
	// Если задан токен доступа, устанавливаем его
	if(!this->_token.empty())
		// Устанавливаем токен доступа
		client.token(this->_token);
	// Если задан идентификатор ключа подписи, устанавливаем его
	if(!this->_keyId.empty())
		// Устанавливаем идентификатор ключа подписи
		client.keyId(this->_keyId);
	// Если задан секретный ключ подписи, устанавливаем его
	if(!this->_key.empty())
		// Устанавливаем секретный ключ подписи
		client.key(this->_key);
	// Если задан прокси-сервер, настраиваем его
	if(::__awh_uri_ready__(this->_proxy)){
		// Создаём параметры прокси-сервера
		websocket_t::proxy_t settings;
		// Устанавливаем адрес прокси-сервера
		settings.host = this->_proxy.host();
		// Устанавливаем порт прокси-сервера
		settings.port = this->_proxy.port();
		// Устанавливаем логин прокси-сервера
		settings.user = this->_proxy.user().username;
		// Устанавливаем пароль прокси-сервера
		settings.pass = this->_proxy.user().password;
		// Устанавливаем транспорт целевого соединения
		settings.target.socket = this->_proxyTargetType;
		// Устанавливаем транспорт обмена с прокси-сервером
		settings.exchange.socket = this->_proxyExchangeType;
		// Устанавливаем протокол целевого соединения
		settings.target.protocol = this->_proxyTargetProtocol;
		// Устанавливаем протокол обмена с прокси-сервером
		settings.exchange.protocol = this->_proxyExchangeProtocol;
		// Устанавливаем алгоритм хэширования авторизации на прокси-сервере
		settings.hash = proto::http::auth_t::hash_t::NONE;
		// Устанавливаем версию HTTP обмена с прокси-сервером
		settings.version = proto::http::version_t::HTTP1_1;
		// Устанавливаем схему авторизации на прокси-сервере
		settings.scheme = (!this->_proxy.user().username.empty() ? proto::http::auth_t::type_t::BASIC : proto::http::auth_t::type_t::NONE);
		// Устанавливаем контекст TLS для защищённого прокси-сервера
		settings.ctl = (((this->_proxy.scheme() == "https") && (this->_ctl > 0)) ? this->_ctl : 0);
		// Определяем тип прокси-клиента по схеме адреса
		settings.type = (((this->_proxy.scheme() == "socks5") || (this->_proxy.scheme() == "socks5h")) ? websocket_t::proxy_t::type_t::SOCKS5 : websocket_t::proxy_t::type_t::HTTP);
		// Устанавливаем параметры прокси-сервера
		client.proxy(settings);
	}
	// Возвращаем успешную настройку
	return true;
}
/**
 * @brief Метод подготовки заголовков HTTP-запроса
 *
 * @param headers исходные заголовки
 * @param url     адрес запроса
 * @return        подготовленные заголовки
 *
 */
awh::proto::http::headers_t awh::client::Awh::headers(const proto::http::headers_t & headers, const uri_t & url) const noexcept {
	// Копируем исходные заголовки
	proto::http::headers_t result(headers);
	// Параметры авторити адреса для заголовка Host
	const string authority = url.print(uri_t::item_t::HOST, uri_t::format_t::SMART);
	// Если заголовок Host не задан, добавляем его из адреса
	if(!result.has("Host") && !authority.empty())
		// Устанавливаем заголовок Host
		result.emplace("Host", authority, proto::http::headers_t::mode_t::REPLACE);
	// Добавляем стандартные заголовки запроса
	static_cast <void> (result.addDefaultHeaders());
	// Возвращаем подготовленные заголовки
	return result;
}
/**
 * @brief Метод отложенного освобождения клиента синхронного обмена
 *
 * @param state состояние синхронного обмена
 * @param turns число оставшихся оборотов цикла
 *
 */
void awh::client::Awh::reap(const shared_ptr <Sync> & state, const uint8_t turns) noexcept {
	// Без владения клиентом и активного цикла освобождать нечего
	if((state->client == nullptr) || !unit::active())
		// Выходим из метода
		return;
	// Если остались обороты ожидания сборки мусора цикла
	if(turns > 0){
		// Повторяем освобождение на следующем обороте цикла
		unit::post([state, turns]() noexcept {
			// Продолжаем отложенное освобождение клиента
			awh_t::reap(state, static_cast <uint8_t> (turns - 1));
		});
		// Выходим из метода
		return;
	}
	// Освобождаем локальный клиент активного цикла
	state->client.reset();
	// Сбрасываем указатель на клиент
	state->handle = nullptr;
}
/**
 * @brief Метод остановки активного клиента
 *
 */
void awh::client::Awh::stop() noexcept {
	// Если подготовлен HTTP-клиент, останавливаем его
	if(this->_web != nullptr)
		// Останавливаем HTTP-клиент
		this->_web->stop();
	// Если подготовлен Websocket-клиент, останавливаем его
	else if(this->_websocket != nullptr)
		// Останавливаем Websocket-клиент
		this->_websocket->stop();
}
/**
 * @brief Метод запуска активного клиента
 *
 */
void awh::client::Awh::start() noexcept {
	// Если подготовлен HTTP-клиент, запускаем его
	if(this->_web != nullptr)
		// Запускаем HTTP-клиент
		this->_web->start();
	// Если подготовлен Websocket-клиент, запускаем его
	else if(this->_websocket != nullptr)
		// Запускаем Websocket-клиент
		this->_websocket->start();
}
/**
 * @brief Метод подготовки подключения по адресу
 *
 * @param url адрес назначения
 * @return    результат подготовки
 *
 */
bool awh::client::Awh::open(const uri_t & url) noexcept {
	// Если адрес не разобран, подготовка невозможна
	if(!::__awh_uri_ready__(url))
		// Возвращаем отказ
		return false;
	// Выбираем прикладной протокол по адресу и режиму
	const mode_t protocol = this->select(url);
	// Если протокол не выбран, отказываем
	if(protocol == mode_t::AUTO)
		// Возвращаем отказ
		return false;
	// Признак датаграммного транспорта QUIC, требующего TLS
	const bool quic = ((this->_protocol == event::protocol_t::QUIC) || ((this->_protocol == event::protocol_t::NONE) && (this->_version == proto::http::version_t::HTTP3)));
	// Проверяем необходимость контекста безопасности TLS
	const bool secure = ((url.scheme() == "https") || (url.scheme() == "wss") || quic);
	// Защищённое соединение невозможно без контекста безопасности TLS
	if(secure && (this->_ctl == 0))
		// Возвращаем отказ
		return false;
	// Освобождаем прежний HTTP-клиент
	this->_web.reset();
	// Освобождаем прежний Websocket-клиент
	this->_websocket.reset();
	// Запоминаем адрес активного назначения
	this->_url = url;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если выбран HTTP
		if(protocol == mode_t::HTTP){
			// Создаём HTTP-клиент с учётом контекста безопасности и DNS-резолвера
			if(this->_ctl > 0){
				// Если передан DNS-резолвер, создаём клиент с ним
				if(this->_dns != nullptr)
					// Создаём HTTP-клиент с контекстом и резолвером
					this->_web = make_unique <web_t> (this->_ctl, this->_dns);
				// Иначе создаём клиент только с контекстом
				else this->_web = make_unique <web_t> (this->_ctl);
			// Без контекста безопасности создаём обычный HTTP-клиент
			} else this->_web = make_unique <web_t> ();
			// Подписываем единый фасад на отклики HTTP-клиента
			this->subscribe(* this->_web);
			// Настраиваем HTTP-клиент по адресу
			if(!this->setup(* this->_web, url)){
				// Освобождаем неготовый HTTP-клиент
				this->_web.reset();
				// Возвращаем отказ
				return false;
			}
		// Если выбран Websocket
		} else {
			// Создаём Websocket-клиент с учётом контекста безопасности и DNS-резолвера
			if(this->_ctl > 0){
				// Если передан DNS-резолвер, создаём клиент с ним
				if(this->_dns != nullptr)
					// Создаём Websocket-клиент с контекстом и резолвером
					this->_websocket = make_unique <websocket_t> (this->_ctl, this->_dns);
				// Иначе создаём клиент только с контекстом
				else this->_websocket = make_unique <websocket_t> (this->_ctl);
			// Без контекста безопасности создаём обычный Websocket-клиент
			} else this->_websocket = make_unique <websocket_t> ();
			// Подписываем единый фасад на отклики Websocket-клиента
			this->subscribe(* this->_websocket);
			// Настраиваем Websocket-клиент по адресу
			if(!this->setup(* this->_websocket, url)){
				// Освобождаем неготовый Websocket-клиент
				this->_websocket.reset();
				// Возвращаем отказ
				return false;
			}
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {url.print()}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Освобождаем неготовый HTTP-клиент
		this->_web.reset();
		// Освобождаем неготовый Websocket-клиент
		this->_websocket.reset();
		// Возвращаем отказ
		return false;
	}
	// Возвращаем успешную подготовку
	return true;
}
/**
 * @brief Метод получения режима прикладного протокола
 *
 * @return режим прикладного протокола
 *
 */
awh::client::Awh::mode_t awh::client::Awh::mode() const noexcept {
	// Возвращаем режим прикладного протокола
	return this->_mode;
}
/**
 * @brief Метод установки режима прикладного протокола
 *
 * @param mode режим прикладного протокола
 *
 */
void awh::client::Awh::mode(const mode_t mode) noexcept {
	// Запоминаем режим прикладного протокола
	this->_mode = mode;
}
/**
 * @brief Метод получения таймаута синхронного HTTP-обмена
 *
 * @return таймаут в миллисекундах
 *
 */
uint32_t awh::client::Awh::timeout() const noexcept {
	// Возвращаем таймаут синхронного HTTP-обмена
	return this->_timeout;
}
/**
 * @brief Метод установки таймаута синхронного HTTP-обмена
 *
 * @param msec таймаут в миллисекундах (ноль отключает ограничение)
 *
 */
void awh::client::Awh::timeout(const uint32_t msec) noexcept {
	// Запоминаем таймаут синхронного HTTP-обмена
	this->_timeout = msec;
}
/**
 * @brief Метод установки значения заголовка Origin запроса Websocket
 *
 * @param origin значение заголовка Origin запроса переключения протокола
 *
 */
void awh::client::Awh::origin(string_view origin) noexcept {
	// Запоминаем значение заголовка Origin
	this->_origin = string(origin);
}
/**
 * @brief Метод установки предела автоматических перенаправлений
 *
 * @param limit предел перенаправлений на цепочку запроса (ноль отключает)
 *
 */
void awh::client::Awh::redirects(const uint8_t limit) noexcept {
	// Запоминаем предел автоматических перенаправлений
	this->_redirects = limit;
}
/**
 * @brief Метод установки функций обратного вызова
 *
 * @param callback функции обратного вызова
 *
 */
void awh::client::Awh::callback(const callback_t & callback) noexcept {
	// Устанавливаем функцию обратного вызова на событие тела ответа
	this->_callback.set("body", callback);
	// Устанавливаем функцию обратного вызова на событие проверки доступности
	this->_callback.set("ping", callback);
	// Устанавливаем функцию обратного вызова на событие ответа на проверку доступности
	this->_callback.set("pong", callback);
	// Устанавливаем функцию обратного вызова на событие открытия соединения
	this->_callback.set("open", callback);
	// Устанавливаем функцию обратного вызова на событие получения ошибки
	this->_callback.set("error", callback);
	// Устанавливаем функцию обратного вызова на событие закрытия сессии
	this->_callback.set("close", callback);
	// Устанавливаем функцию обратного вызова на событие входящего сообщения
	this->_callback.set("message", callback);
	// Устанавливаем функцию обратного вызова на событие заголовков ответа
	this->_callback.set("headers", callback);
	// Устанавливаем функцию обратного вызова на событие готовности отправки
	this->_callback.set("writable", callback);
	// Устанавливаем функцию обратного вызова на событие завершения ответа
	this->_callback.set("complete", callback);
	// Устанавливаем функцию обратного вызова на событие трейлеров ответа
	this->_callback.set("trailers", callback);
	// Устанавливаем функцию обратного вызова на событие строки ответа
	this->_callback.set("response", callback);
	// Устанавливаем функцию обратного вызова на событие перенаправления
	this->_callback.set("redirect", callback);
}
/**
 * @brief Метод установки адреса прокси-сервера
 *
 * @param proxy адрес прокси-сервера
 *
 */
void awh::client::Awh::proxy(const uri_t & proxy) noexcept {
	// Запоминаем адрес прокси-сервера
	this->_proxy = proxy;
}
/**
 * @brief Метод установки целевого транспорта прокси-сервера
 *
 * @param type     тип сокета целевого транспорта прокси-сервера
 * @param protocol протокол целевого транспорта прокси-сервера
 *
 */
void awh::client::Awh::proxyTarget(const event::type_t type, const event::protocol_t protocol) noexcept {
	// Запоминаем тип сокета целевого транспорта прокси-сервера
	this->_proxyTargetType = type;
	// Запоминаем протокол целевого транспорта прокси-сервера
	this->_proxyTargetProtocol = protocol;
}
/**
 * @brief Метод установки транспорта обмена с прокси-сервером
 *
 * @param type     тип сокета транспорта обмена с прокси-сервером
 * @param protocol протокол транспорта обмена с прокси-сервером
 *
 */
void awh::client::Awh::proxyExchange(const event::type_t type, const event::protocol_t protocol) noexcept {
	// Запоминаем тип сокета транспорта обмена с прокси-сервером
	this->_proxyExchangeType = type;
	// Запоминаем протокол транспорта обмена с прокси-сервером
	this->_proxyExchangeProtocol = protocol;
}
/**
 * @brief Метод включения permessage-deflate
 *
 * @param enabled признак включения сжатия сообщений
 *
 */
void awh::client::Awh::permessageDeflate(const bool enabled) noexcept {
	// Запоминаем признак сжатия исходящих сообщений
	this->_permessage.encode = enabled;
	// Запоминаем признак приёма сжатых сообщений
	this->_permessage.decode = enabled;
}
/**
 * @brief Метод включения направления permessage-deflate
 *
 * @param event   направление обработки данных
 * @param enabled признак включения сжатия направления
 *
 */
void awh::client::Awh::permessageDeflate(const compressor::event_t event, const bool enabled) noexcept {
	// Если направление кодирования — запоминаем признак сжатия исходящих сообщений
	if(event == compressor::event_t::ENCODE)
		// Запоминаем признак сжатия исходящих сообщений
		this->_permessage.encode = enabled;
	// Если направление декодирования — запоминаем признак приёма сжатых сообщений
	else if(event == compressor::event_t::DECODE)
		// Запоминаем признак приёма сжатых сообщений
		this->_permessage.decode = enabled;
}
/**
 * @brief Метод установки списка предлагаемых подпротоколов Websocket
 *
 * @param subprotocols список предлагаемых подпротоколов
 *
 */
void awh::client::Awh::subprotocols(const vector <string> & subprotocols) noexcept {
	// Запоминаем список предлагаемых подпротоколов
	this->_subprotocols = subprotocols;
}
/**
 * @brief Метод установки версии протокола HTTP
 *
 * @param version версия протокола HTTP
 *
 */
void awh::client::Awh::version(const proto::http::version_t version) noexcept {
	// Запоминаем версию протокола HTTP
	this->_version = version;
}
/**
 * @brief Метод установки транспортных параметров QUIC
 *
 * @param params транспортные параметры соединения QUIC
 *
 */
void awh::client::Awh::params(const proto::quic::params::params_t & params) noexcept {
	// Запоминаем транспортные параметры QUIC
	this->_quic = params;
}
/**
 * @brief Метод установки транспорта
 *
 * @param type     тип сокета транспорта
 * @param protocol протокол транспорта
 *
 */
void awh::client::Awh::transport(const event::type_t type, const event::protocol_t protocol) noexcept {
	// Запоминаем тип сокета транспорта
	this->_type = type;
	// Запоминаем протокол транспорта
	this->_protocol = protocol;
}
/**
 * @brief Метод установки списка встроенных кодеков компрессии
 *
 * @param compressors список методов компрессии
 *
 */
void awh::client::Awh::compressors(const vector <compressor::method_t> & compressors) noexcept {
	// Запоминаем список встроенных кодеков компрессии
	this->_compressors = compressors;
}
/**
 * @brief Метод установки произвольного кодека компрессии и декомпрессии
 *
 * @param encoding   имя кодирования (content-coding)
 * @param compress   функция компрессии
 * @param decompress функция декомпрессии
 *
 */
void awh::client::Awh::codec(const string_view encoding, compress_callback_t compress, decompress_callback_t decompress) noexcept {
	// Запоминаем произвольный кодек по имени кодирования
	this->_codecs[string(encoding)] = make_pair(::move(compress), ::move(decompress));
}
/**
 * @brief Метод установки схемы HTTP-авторизации
 *
 * @param type схема HTTP-авторизации
 * @param hash алгоритм хэширования
 *
 */
void awh::client::Awh::scheme(const proto::http::auth_t::type_t type, const proto::http::auth_t::hash_t hash) noexcept {
	// Запоминаем алгоритм хэширования
	this->_hash = hash;
	// Запоминаем схему HTTP-авторизации
	this->_scheme = type;
}
/**
 * @brief Метод установки логина пользователя
 *
 * @param user логин пользователя
 *
 */
void awh::client::Awh::user(string_view user) noexcept {
	// Запоминаем логин пользователя
	this->_user = string(user);
}
/**
 * @brief Метод установки пароля пользователя
 *
 * @param pass пароль пользователя
 *
 */
void awh::client::Awh::pass(string_view pass) noexcept {
	// Запоминаем пароль пользователя
	this->_pass = string(pass);
}
/**
 * @brief Метод установки метки подписи запроса
 *
 * @param label метка подписи запроса
 *
 */
void awh::client::Awh::label(string_view label) noexcept {
	// Запоминаем метку подписи запроса
	this->_label = string(label);
}
/**
 * @brief Метод установки токена доступа
 *
 * @param token токен доступа
 *
 */
void awh::client::Awh::token(string_view token) noexcept {
	// Запоминаем токен доступа
	this->_token = string(token);
}
/**
 * @brief Метод установки секретного ключа подписи HMAC
 *
 * @param key секретный ключ подписи HMAC
 *
 */
void awh::client::Awh::key(string_view key) noexcept {
	// Запоминаем секретный ключ подписи HMAC
	this->_key = string(key);
}
/**
 * @brief Метод установки идентификатора ключа подписи HMAC
 *
 * @param keyId идентификатор ключа подписи HMAC
 *
 */
void awh::client::Awh::keyId(string_view keyId) noexcept {
	// Запоминаем идентификатор ключа подписи HMAC
	this->_keyId = string(keyId);
}
/**
 * @brief Метод завершения поточной отправки HTTP-запроса
 *
 * @param rid идентификатор запроса
 * @return    результат завершения
 *
 */
bool awh::client::Awh::sendEnd(const uint64_t rid) noexcept {
	// Завершаем поточную отправку через активный HTTP-клиент
	return ((this->_web != nullptr) ? this->_web->sendEnd(rid) : false);
}
/**
 * @brief Метод отправки трейлеров HTTP-запроса
 *
 * @param rid      идентификатор запроса
 * @param trailers трейлеры запроса
 * @return         результат отправки
 *
 */
bool awh::client::Awh::sendTrailers(const uint64_t rid, const proto::http::headers_t & trailers) noexcept {
	// Отправляем трейлеры через активный HTTP-клиент
	return ((this->_web != nullptr) ? this->_web->sendTrailers(rid, trailers) : false);
}
/**
 * @brief Метод отправки части тела HTTP-запроса
 *
 * @param rid       идентификатор запроса
 * @param buffer    буфер части тела запроса
 * @param size      размер буфера части тела запроса
 * @param endStream признак завершения запроса
 * @return          результат отправки
 *
 */
bool awh::client::Awh::sendData(const uint64_t rid, const void * buffer, const size_t size, const bool endStream) noexcept {
	// Отправляем часть тела через активный HTTP-клиент
	return ((this->_web != nullptr) ? this->_web->sendData(rid, buffer, size, endStream) : false);
}
/**
 * @brief Метод начала поточной отправки HTTP-запроса заголовками
 *
 * @param method    метод запроса
 * @param url       адрес запроса
 * @param headers   заголовки запроса
 * @param endStream признак завершения запроса заголовками
 * @return          идентификатор запроса (ноль при отказе)
 *
 */
uint64_t awh::client::Awh::sendHeaders(const proto::http::method_t method, const uri_t & url, const proto::http::headers_t & headers, const bool endStream) noexcept {
	// Если HTTP-клиент не подготовлен, отправка невозможна
	if(this->_web == nullptr)
		// Возвращаем отказ
		return 0;
	// Если адрес запроса относится к другому происхождению, отказываем
	if(!::__awh_uri_ready__(url) || !url.sameOrigin(this->_url))
		// Возвращаем отказ
		return 0;
	// Формируем подготовленные заголовки запроса
	const proto::http::headers_t prepared = this->headers(headers, url);
	// Отправляем заголовки запроса через HTTP-клиент
	return this->_web->sendHeaders(method, url.print(uri_t::item_t::REQUEST), prepared, endStream);
}
/**
 * @brief Метод асинхронной отправки HTTP-запроса
 *
 * @param method  метод запроса
 * @param url     адрес запроса
 * @param headers заголовки запроса
 * @param buffer  буфер тела запроса
 * @param size    размер буфера тела запроса
 * @return        идентификатор запроса (ноль при отказе)
 *
 */
uint64_t awh::client::Awh::send(const proto::http::method_t method, const uri_t & url, const proto::http::headers_t & headers, const void * buffer, const size_t size) noexcept {
	// Если HTTP-клиент не подготовлен, отправка невозможна
	if(this->_web == nullptr)
		// Возвращаем отказ
		return 0;
	// Если адрес запроса относится к другому происхождению, отказываем
	if(!::__awh_uri_ready__(url) || !url.sameOrigin(this->_url))
		// Возвращаем отказ
		return 0;
	// Формируем подготовленные заголовки запроса
	const proto::http::headers_t prepared = this->headers(headers, url);
	// Отправляем запрос через HTTP-клиент
	return this->_web->send(method, url.print(uri_t::item_t::REQUEST), prepared, buffer, size);
}
/**
 * @brief Метод выполнения синхронного GET-запроса
 *
 * @param url     адрес запроса
 * @param headers заголовки запроса
 * @return        результат запроса
 *
 */
awh::client::Awh::response_t awh::client::Awh::get(const uri_t & url, const proto::http::headers_t & headers) noexcept {
	// Отправляем GET-запрос по заданному адресу
	return this->request(proto::http::method_t::GET, url, headers);
}
/**
 * @brief Метод выполнения синхронного DELETE-запроса
 *
 * @param url     адрес запроса
 * @param headers заголовки запроса
 * @return        результат запроса
 *
 */
awh::client::Awh::response_t awh::client::Awh::del(const uri_t & url, const proto::http::headers_t & headers) noexcept {
	// Отправляем DELETE-запрос по заданному адресу
	return this->request(proto::http::method_t::DELETE, url, headers);
}
/**
 * @brief Метод выполнения синхронного HEAD-запроса
 *
 * @param url     адрес запроса
 * @param headers заголовки запроса
 * @return        результат запроса
 *
 */
awh::client::Awh::response_t awh::client::Awh::head(const uri_t & url, const proto::http::headers_t & headers) noexcept {
	// Отправляем HEAD-запрос по заданному адресу
	return this->request(proto::http::method_t::HEAD, url, headers);
}
/**
 * @brief Метод выполнения синхронного OPTIONS-запроса
 *
 * @param url     адрес запроса
 * @param headers заголовки запроса
 * @return        результат запроса
 *
 */
awh::client::Awh::response_t awh::client::Awh::options(const uri_t & url, const proto::http::headers_t & headers) noexcept {
	// Отправляем OPTIONS-запрос по заданному адресу
	return this->request(proto::http::method_t::OPTIONS, url, headers);
}
/**
 * @brief Метод выполнения синхронного PUT-запроса
 *
 * @param url     адрес запроса
 * @param buffer  буфер тела запроса
 * @param size    размер буфера тела запроса
 * @param headers заголовки запроса
 * @return        результат запроса
 *
 */
awh::client::Awh::response_t awh::client::Awh::put(const uri_t & url, const void * buffer, const size_t size, const proto::http::headers_t & headers) noexcept {
	// Отправляем PUT-запрос по заданному адресу
	return this->request(proto::http::method_t::PUT, url, headers, buffer, size);
}
/**
 * @brief Метод выполнения синхронного POST-запроса
 *
 * @param url     адрес запроса
 * @param buffer  буфер тела запроса
 * @param size    размер буфера тела запроса
 * @param headers заголовки запроса
 * @return        результат запроса
 *
 */
awh::client::Awh::response_t awh::client::Awh::post(const uri_t & url, const void * buffer, const size_t size, const proto::http::headers_t & headers) noexcept {
	// Отправляем POST-запрос по заданному адресу
	return this->request(proto::http::method_t::POST, url, headers, buffer, size);
}
/**
 * @brief Метод выполнения синхронного PATCH-запроса
 *
 * @param url     адрес запроса
 * @param buffer  буфер тела запроса
 * @param size    размер буфера тела запроса
 * @param headers заголовки запроса
 * @return        результат запроса
 *
 */
awh::client::Awh::response_t awh::client::Awh::patch(const uri_t & url, const void * buffer, const size_t size, const proto::http::headers_t & headers) noexcept {
	// Отправляем PATCH-запрос по заданному адресу
	return this->request(proto::http::method_t::PATCH, url, headers, buffer, size);
}
/**
 * @brief Метод выполнения синхронного HTTP-запроса
 *
 * @param method  метод запроса
 * @param url     адрес запроса
 * @param headers заголовки запроса
 * @param buffer  буфер тела запроса
 * @param size    размер буфера тела запроса
 * @return        результат запроса
 *
 */
awh::client::Awh::response_t awh::client::Awh::request(const proto::http::method_t method, const uri_t & url, const proto::http::headers_t & headers, const void * buffer, const size_t size) noexcept {
	// Результат запроса
	response_t response;
	// Проверяем, что адрес является HTTP-адресом
	if(!::__awh_uri_ready__(url) || ((url.scheme() != "http") && (url.scheme() != "https"))){
		// Устанавливаем код ошибки
		response.error = 1;
		// Возвращаем результат с ошибкой
		return response;
	}
	// В режиме Websocket синхронный HTTP недоступен
	if(this->_mode == mode_t::WEBSOCKET){
		// Устанавливаем код ошибки
		response.error = 1;
		// Возвращаем результат с ошибкой
		return response;
	}
	// Синхронный обмен из обработчика цикла не блокирует его, а отказывает
	if(unit::looping()){
		// Устанавливаем код занятости
		response.error = 2;
		// Возвращаем результат с ошибкой
		return response;
	}
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Копируем тело запроса в состояние обмена
		vector <uint8_t> body;
		// Если тело передано, копируем его
		if((buffer != nullptr) && (size > 0))
			// Копируем октеты тела запроса
			body.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
		// Подготовленные заголовки запроса
		const proto::http::headers_t requestHeaders = this->headers(headers, url);
		// Создаём локальный HTTP-клиент по настройкам фасада
		auto create = [this]() noexcept -> unique_ptr <web_t> {
			// Создаём клиент с учётом контекста безопасности и DNS-резолвера
			if(this->_ctl > 0){
				// Если передан DNS-резолвер, создаём клиент с ним
				if(this->_dns != nullptr)
					// Создаём клиент с контекстом и резолвером
					return make_unique <web_t> (this->_ctl, this->_dns);
				// Иначе создаём клиент только с контекстом
				return make_unique <web_t> (this->_ctl);
			}
			// Без контекста безопасности создаём обычный клиент
			return make_unique <web_t> ();
		};
		// Завершаем синхронный обмен и будим ожидающий поток
		auto finish = [](const shared_ptr <Sync> & state, const uint16_t code) noexcept {
			// Признак владения клиентом состоянием обмена
			bool owned = false;
			// Указатель на останавливаемый клиент
			web_t * client = nullptr;
			{
				// Блокируем состояние обмена
				const locker_t <> lock(state->mtx);
				// Повторное завершение обмена не требуется
				if(state->done)
					// Выходим из обработчика
					return;
				// Запоминаем код ошибки при его наличии
				if(code != 0)
					// Устанавливаем код ошибки обмена
					state->error = code;
				// Сохраняем итоговый адрес запроса после перенаправлений
				if((state->handle != nullptr) && (state->rid > 0)){
					// Получаем итоговый адрес запроса
					uri_t uri = state->handle->requestURI(state->rid);
					// Если адрес пригоден, запоминаем его в результате
					if(::__awh_uri_ready__(uri))
						// Запоминаем итоговый адрес запроса
						state->url = ::move(uri);
				}
				// Отмечаем завершение обмена
				state->done = true;
				// Останавливаем клиент только один раз
				if(!state->stopped && (state->handle != nullptr)){
					// Помечаем выполненную остановку клиента
					state->stopped = true;
					// Запоминаем останавливаемый клиент
					client = state->handle;
				}
				// Проверяем владение клиентом состоянием обмена
				owned = (state->client != nullptr);
			}
			// Останавливаем локальный HTTP-клиент
			if(client != nullptr)
				// Останавливаем локальный клиент
				client->stop();
			// Освобождаем клиента активного цикла в потоке цикла
			if(owned)
				// Откладываем освобождение клиента до сборки его событий
				awh_t::reap(state, 4);
			// Будим ожидающий поток завершения обмена
			state->waiter.notify_all();
		};
		// Подписываем локальный клиент на отклики синхронного обмена
		auto attach = [finish](const shared_ptr <Sync> & state, web_t & client) noexcept {
			// Слабая ссылка на состояние обмена обрывает цикл владения клиентом
			const weak_ptr <Sync> weak = state;
			// Отправляем запрос после открытия соединения
			client.on <void (const uint64_t)> ("open", [weak, finish](const uint64_t) noexcept {
				// Получаем состояние обмена из слабой ссылки
				const shared_ptr <Sync> state = weak.lock();
				// Без состояния обмен не обслуживается
				if(state == nullptr)
					// Выходим из обработчика
					return;
				{
					// Блокируем состояние обмена
					const locker_t <> lock(state->mtx);
					// Отменённый обмен запрос не отправляет
					if(state->done || state->cancelled)
						// Выходим из обработчика
						return;
				}
				// Отправляем подготовленный запрос
				const uint64_t rid = state->handle->send(state->method, state->target, state->requestHeaders, state->requestBody.data(), state->requestBody.size());
				// Если запрос не отправлен, завершаем обмен ошибкой
				if(rid == 0){
					// Завершаем обмен ошибкой
					finish(state, 1);
					// Выходим из обработчика
					return;
				}
				{
					// Блокируем состояние обмена
					const locker_t <> lock(state->mtx);
					// Запоминаем идентификатор запроса при активном обмене
					if(!state->done && !state->cancelled)
						// Запоминаем идентификатор отправленного запроса
						state->rid = rid;
				}
			}, _1);
			// Завершаем обмен после получения полного ответа
			client.on <void (const uint64_t)> ("complete", [weak, finish](const uint64_t) noexcept {
				// Получаем состояние обмена из слабой ссылки
				const shared_ptr <Sync> state = weak.lock();
				// Без состояния обмен не завершается
				if(state == nullptr)
					// Выходим из обработчика
					return;
				// Завершаем обмен без ошибки
				finish(state, 0);
			}, _1);
			// Завершаем обмен при ошибке
			client.on <void (const uint16_t)> ("error", [weak, finish](const uint16_t code) noexcept {
				// Получаем состояние обмена из слабой ссылки
				const shared_ptr <Sync> state = weak.lock();
				// Без состояния обмен не завершается
				if(state == nullptr)
					// Выходим из обработчика
					return;
				// Завершаем обмен с кодом ошибки
				finish(state, ((code == 0) ? 1 : code));
			}, _1);
			// Запоминаем заголовки ответа
			client.on <void (const uint64_t, const proto::http::headers_t &)> ("headers", [weak](const uint64_t, const proto::http::headers_t & headers) noexcept {
				// Получаем состояние обмена из слабой ссылки
				const shared_ptr <Sync> state = weak.lock();
				// Без состояния обмен не обслуживается
				if(state == nullptr)
					// Выходим из обработчика
					return;
				// Блокируем состояние обмена
				const locker_t <> lock(state->mtx);
				// Завершённый или отменённый обмен не изменяем
				if(state->done || state->cancelled)
					// Выходим из обработчика
					return;
				// Запоминаем заголовки ответа
				state->headers = headers;
			}, _1, _2);
			// Запоминаем строку ответа и сбрасываем прежний ответ перенаправления
			client.on <void (const uint64_t, const uint16_t, const string &)> ("response", [weak](const uint64_t, const uint16_t code, const string & message) noexcept {
				// Получаем состояние обмена из слабой ссылки
				const shared_ptr <Sync> state = weak.lock();
				// Без состояния обмен не обслуживается
				if(state == nullptr)
					// Выходим из обработчика
					return;
				// Блокируем состояние обмена
				const locker_t <> lock(state->mtx);
				// Завершённый или отменённый обмен не изменяем
				if(state->done || state->cancelled)
					// Выходим из обработчика
					return;
				// Запоминаем код ответа
				state->code = code;
				// Запоминаем сообщение ответа
				state->message = message;
				// Сбрасываем заголовки прежнего ответа
				state->headers = proto::http::headers_t();
				// Сбрасываем тело прежнего ответа
				state->body.clear();
			}, _1, _2, _3);
			// Накапливаем тело ответа
			client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", [weak](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
				// Получаем состояние обмена из слабой ссылки
				const shared_ptr <Sync> state = weak.lock();
				// Без состояния обмен не обслуживается
				if(state == nullptr)
					// Выходим из обработчика
					return;
				// Блокируем состояние обмена
				const locker_t <> lock(state->mtx);
				// Завершённый или отменённый обмен не изменяем
				if(state->done || state->cancelled)
					// Выходим из обработчика
					return;
				// Если данные тела переданы, добавляем их
				if((data != nullptr) && (size > 0))
					// Добавляем октеты тела ответа
					state->body.insert(state->body.end(), data, data + size);
			}, _1, _2, _3, _4);
		};
		// Синхронный обмен в уже работающем цикле событий
		if(unit::active()){
			// Создаём состояние синхронного обмена
			auto state = make_shared <Sync> (method, url.print(uri_t::item_t::REQUEST), requestHeaders, body, nullptr);
			// Запоминаем исходный адрес запроса
			state->url = url;
			// Ставим подготовку и запуск обмена в очередь активного цикла
			const bool posted = unit::post([this, state, url, create, attach, finish]() noexcept {
				{
					// Блокируем состояние обмена
					const locker_t <> lock(state->mtx);
					// Отменённый обмен не запускаем
					if(state->done || state->cancelled)
						// Выходим из задачи
						return;
				}
				/**
				 * Выполняем перехват ошибок
				 */
				try {
					// Создаём локальный HTTP-клиент в потоке цикла
					unique_ptr <web_t> client = create();
					// Настраиваем локальный клиент по адресу запроса
					if((client == nullptr) || !this->setup(*client, url)){
						// Завершаем обмен ошибкой настройки
						finish(state, 1);
						// Выходим из задачи
						return;
					}{
						// Блокируем состояние обмена
						const locker_t <> lock(state->mtx);
						// Отменённый обмен клиент не запускает
						if(state->done || state->cancelled)
							// Выходим из задачи
							return;
						// Передаём владение клиентом состоянию обмена
						state->client = ::move(client);
						// Запоминаем указатель на локальный клиент
						state->handle = state->client.get();
					}
					// Подписываем локальный клиент на отклики обмена
					attach(state, *state->client);
					{
						// Блокируем состояние обмена
						const locker_t <> lock(state->mtx);
						// Отменённый обмен клиент не запускает
						if(state->done || state->cancelled)
							// Выходим из задачи
							return;
					}
					// Запускаем локальный клиент в текущем цикле событий
					state->client->start();
				/**
				 * Если возникает ошибка
				 */
				} catch(const exception & error) {
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("%s", __PRETTY_FUNCTION__, {
							static_cast <uint16_t> (state->method),
							state->requestHeaders.size(),
							state->requestBody.data(),
							state->requestBody.size()
						}, log::flag_t::CRITICAL, error.what());
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("%s", log::flag_t::CRITICAL, error.what());
					#endif
					// Завершаем обмен ошибкой
					finish(state, 1);
				}
			});
			// Если задача не поставлена в активный цикл, отказываем
			if(!posted){
				// Устанавливаем код занятости
				response.error = 2;
				// Возвращаем результат с ошибкой
				return response;
			}
			// Признак истечения таймаута ожидания
			bool timedOut = false;
			{
				// Блокируем состояние обмена
				wait_guard_t lock(state->mtx);
				// Момент истечения таймаута ожидания
				const uint64_t deadline = (fmk::milliseconds() + this->_timeout);
				/**
				 * Ожидаем завершения обмена
				 */
				while(!state->done){
					// Если цикл событий остановлен, завершаем ожидание ошибкой
					if(!unit::active()){
						// Устанавливаем код ошибки
						state->error = 1;
						// Отмечаем завершение ожидания
						state->done = true;
						// Помечаем обмен отменённым
						state->cancelled = true;
						// Прерываем ожидание
						break;
					}
					// Если таймаут истёк, завершаем ожидание ошибкой
					if((this->_timeout > 0) && (fmk::milliseconds() >= deadline)){
						// Устанавливаем код таймаута
						state->error = 3;
						// Запоминаем истечение таймаута
						timedOut = true;
						// Отмечаем завершение ожидания
						state->done = true;
						// Помечаем обмен отменённым
						state->cancelled = true;
						// Прерываем ожидание
						break;
					}
					// Ожидаем завершения обмена или очередной проверки цикла
					state->waiter.wait_for(lock, chrono::milliseconds(50));
				}
			}
			// При отмене обмена останавливаем и освобождаем клиент в потоке цикла
			if(state->cancelled){
				// Планируем остановку и освобождение клиента в потоке цикла
				const bool cancelled = unit::post([state]() noexcept {
					// Останавливаемый локальный клиент
					web_t * client = nullptr;
					{
						// Блокируем состояние обмена
						const locker_t <> lock(state->mtx);
						// Останавливаем клиент только один раз
						if(!state->stopped && (state->handle != nullptr)){
							// Помечаем выполненную остановку клиента
							state->stopped = true;
							// Запоминаем останавливаемый клиент
							client = state->handle;
						}
					}
					// Останавливаем локальный клиент
					if(client != nullptr)
						// Останавливаем локальный клиент
						client->stop();
					// Освобождаем локальный клиент после сборки его событий
					if(state->client != nullptr)
						// Откладываем освобождение клиента до сборки его событий
						awh_t::reap(state, 4);
					// Иначе освобождать нечего
					else state->handle = nullptr;
				});
				// Если цикл уже остановлен, освобождаем клиент без очереди
				if(!cancelled)
					// Освобождаем локальный клиент активного цикла
					state->client.reset();
				// Сбрасываем указатель на клиент
				if(!cancelled)
					// Очищаем указатель на локальный клиент
					state->handle = nullptr;
			}
			// Блокируем состояние обмена
			const locker_t <> lock(state->mtx);
			// Переносим итоговый адрес запроса
			response.url = state->url;
			// Переносим код ответа
			response.code = state->code;
			// Переносим код ошибки
			response.error = state->error;
			// Переносим сообщение ответа
			response.message = state->message;
			// Переносим заголовки ответа
			response.headers = state->headers;
			// Переносим тело ответа
			response.body = ::move(state->body);
			// Если истёк таймаут, фиксируем код таймаута
			if(timedOut && (response.error == 0))
				// Устанавливаем код таймаута
				response.error = 3;
			// Возвращаем результат запроса
			return response;
		}
		// Создаём локальный HTTP-клиент для автономного синхронного обмена
		unique_ptr <web_t> client = create();
		// Настраиваем локальный клиент по адресу запроса
		if((client == nullptr) || !this->setup(*client, url)){
			// Устанавливаем код ошибки
			response.error = 1;
			// Возвращаем результат с ошибкой
			return response;
		}
		// Создаём состояние синхронного обмена
		auto state = make_shared <Sync> (method, url.print(uri_t::item_t::REQUEST), requestHeaders, body, client.get());
		// Запоминаем исходный адрес запроса
		state->url = url;
		// Подписываем локальный клиент на отклики обмена
		attach(state, *client);
		// Признак завершения потока цикла локального клиента
		atomic_bool finished(false);
		// Запускаем цикл локального клиента в отдельном потоке
		thread worker([state, &finished]() noexcept {
			// Запускаем цикл локального клиента
			state->handle->start();
			// Отмечаем завершение потока цикла
			finished.store(true, memory_order_release);
		});
		// Признак истечения таймаута ожидания
		bool timedOut = false;
		{
			// Блокируем состояние обмена
			wait_guard_t lock(state->mtx);
			// Момент истечения таймаута ожидания
			const uint64_t deadline = (fmk::milliseconds() + this->_timeout);
			/**
			 * Ожидаем завершения обмена
			 */
			while(!state->done){
				// Если цикл локального клиента завершился без ответа, отказываем
				if(finished.load(memory_order_acquire)){
					// Устанавливаем код ошибки
					state->error = 1;
					// Отмечаем завершение ожидания
					state->done = true;
					// Прерываем ожидание
					break;
				}
				// Если таймаут истёк, завершаем ожидание ошибкой
				if((this->_timeout > 0) && (fmk::milliseconds() >= deadline)){
					// Устанавливаем код таймаута
					state->error = 3;
					// Запоминаем истечение таймаута
					timedOut = true;
					// Отмечаем завершение ожидания
					state->done = true;
					// Помечаем обмен отменённым
					state->cancelled = true;
					// Прерываем ожидание
					break;
				}
				// Ожидаем завершения обмена или очередной проверки цикла
				state->waiter.wait_for(lock, chrono::milliseconds(50));
			}
		}
		// При таймауте останавливаем цикл локального клиента
		if(timedOut){
			// Останавливаемый локальный клиент
			web_t * stop = nullptr;
			{
				// Блокируем состояние обмена
				const locker_t <> lock(state->mtx);
				// Останавливаем клиент только один раз
				if(!state->stopped && (state->handle != nullptr)){
					// Помечаем выполненную остановку клиента
					state->stopped = true;
					// Запоминаем останавливаемый клиент
					stop = state->handle;
				}
			}
			// Останавливаем локальный клиент
			if(stop != nullptr)
				// Останавливаем локальный клиент
				stop->stop();
		}
		// Дожидаемся завершения потока цикла
		if(worker.joinable())
			// Соединяем поток цикла
			worker.join();
		// Блокируем состояние обмена
		const locker_t <> lock(state->mtx);
		// Переносим итоговый адрес запроса
		response.url = state->url;
		// Переносим код ответа
		response.code = state->code;
		// Переносим код ошибки
		response.error = state->error;
		// Переносим сообщение ответа
		response.message = state->message;
		// Переносим заголовки ответа
		response.headers = state->headers;
		// Переносим тело ответа
		response.body = ::move(state->body);
		// Если истёк таймаут, фиксируем код таймаута
		if(timedOut && (response.error == 0))
			// Устанавливаем код таймаута
			response.error = 3;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (method), headers.size(), buffer, size}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Устанавливаем код ошибки
		response.error = 1;
	}
	// Возвращаем результат запроса
	return response;
}
/**
 * @brief Метод отправки PING Websocket
 *
 * @param buffer буфер полезной нагрузки
 * @param size   размер полезной нагрузки
 * @return       результат отправки
 *
 */
bool awh::client::Awh::ping(const void * buffer, const size_t size) noexcept {
	// Отправляем PING через активный Websocket-клиент
	return ((this->_websocket != nullptr) ? this->_websocket->ping(buffer, size) : false);
}
/**
 * @brief Метод закрытия соединения
 *
 * @param code   код закрытия
 * @param reason причина закрытия
 *
 */
void awh::client::Awh::close(const uint64_t code, string_view reason) noexcept {
	// Если активен Websocket-клиент, закрываем его сессию
	if(this->_websocket != nullptr)
		// Закрываем активную сессию Websocket
		this->_websocket->close(this->_wid, code, reason);
	// Если активен HTTP-клиент, закрываем его соединение
	else if(this->_web != nullptr)
		// Закрываем соединение HTTP
		this->_web->close(code, reason);
}
/**
 * @brief Метод отправки сообщения Websocket
 *
 * @param buffer буфер полезной нагрузки
 * @param size   размер полезной нагрузки
 * @param text   признак текстового сообщения
 * @return       результат отправки
 *
 */
bool awh::client::Awh::sendMessage(const void * buffer, const size_t size, const bool text) noexcept {
	// Отправляем сообщение через активный Websocket-клиент
	return ((this->_websocket != nullptr) ? this->_websocket->sendMessage(this->_wid, buffer, size, text) : false);
}
/**
 * @brief Метод отправки сообщения Websocket в поток
 *
 * @param sid    идентификатор потока
 * @param buffer буфер полезной нагрузки
 * @param size   размер полезной нагрузки
 * @param text   признак текстового сообщения
 * @return       результат отправки
 *
 */
bool awh::client::Awh::sendMessage(const uint64_t sid, const void * buffer, const size_t size, const bool text) noexcept {
	// Отправляем сообщение в поток через активный Websocket-клиент
	return ((this->_websocket != nullptr) ? this->_websocket->sendMessage(sid, buffer, size, text) : false);
}
/**
 * @brief Конструктор класса единого сервера AWH
 *
 */
awh::client::Awh::Awh() noexcept :
 _redirects(15), _timeout(30000), _wid(0),
 _mode(mode_t::AUTO), _ctl(0), _type(event::type_t::NONE),
 _family(event::family_t::IPV4), _protocol(event::protocol_t::NONE),
 _proxyTargetType(event::type_t::STREAM), _proxyExchangeType(event::type_t::STREAM),
 _proxyTargetProtocol(event::protocol_t::TCP), _proxyExchangeProtocol(event::protocol_t::TCP),
 _hash(proto::http::auth_t::hash_t::NONE), _scheme(proto::http::auth_t::type_t::NONE),
 _version(proto::http::version_t::HTTP1_1), _user{""}, _pass{""}, _label{""}, _token{""},
 _origin{""}, _key{""}, _keyId{""}, _web(nullptr), _websocket(nullptr), _dns(nullptr) {}
/**
 * @brief Конструктор с контекстом безопасности TLS
 *
 * @param ctl идентификатор шаблона контекста безопасности TLS
 *
 */
awh::client::Awh::Awh(const tls::coder::id_t ctl) noexcept : awh_t() {
	// Запоминаем контекст безопасности TLS
	this->_ctl = ctl;
}
/**
 * @brief Конструктор с контекстом безопасности TLS и DNS-резолвером
 *
 * @param ctl идентификатор шаблона контекста безопасности TLS
 * @param dns объект DNS-резолвера
 *
 */
awh::client::Awh::Awh(const tls::coder::id_t ctl, unit::dns_t * dns) noexcept : awh_t(ctl) {
	// Запоминаем объект DNS-резолвера
	this->_dns = dns;
}
/**
 * @brief Деструктор класса единого сервера AWH
 *
 */
awh::client::Awh::~Awh() noexcept = default;

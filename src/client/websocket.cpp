/**
 * @file websocket.cpp
 * @date 2026-12-09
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
 * @brief Реализация клиентского фасада протокола WebSocket — класс Websocket, выполняющий рукопожатие
 *        и обмен кадрами RFC 6455 поверх HTTP/1.1 и SCTP
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/log.hpp"
#include "../../include/sys/macro/lib.hpp"
#include "../../include/client/socks5.hpp"
#include "../../include/client/http/proxy.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "websocket/internal/front.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Используем пространство имён placeholders
 */
using namespace placeholders;

/**
 * @brief Конструктор структуры транспорта
 *
 */
awh::client::Websocket::Proxy::Transport::Transport() noexcept :
 socket(event::type_t::STREAM), protocol(event::protocol_t::TCP) {}

/**
 * @brief Конструктор класса настроек прокси-клиента, создаваемого фасадом динамически
 *
 */
awh::client::Websocket::Proxy::Proxy() noexcept :
 port(0), type(type_t::NONE),
 host{""}, user{""},
 pass{""}, token{""}, ctl(0),
 version(proto::http::version_t::HTTP1_1),
 hash(proto::http::auth_t::hash_t::NONE),
 scheme(proto::http::auth_t::type_t::NONE) {}

/**
 * @brief Конструктор структуры состояния сессии WebSocket
 *
 */
awh::client::Websocket::Peer::Peer() noexcept :
 wirefin(false), upgraded(false), challenged(0),
 sendPing(0), respPong(0), pingToken(0),
 authorization(proto::http::auth_t::owner_t::CLIENT) {}

/**
 * @brief Метод настройки таймера пингов
 *
 */
void awh::client::Websocket::timers() noexcept {
	// Снимаем прежний таймер пингов
	if(this->_pingTimer){
		// Останавливаем ранее созданный таймер
		this->_timer.clear();
		// Сбрасываем признак активного таймера пингов
		this->_pingTimer = false;
	}
	// Если интервал отправки пингов задан
	if(this->_pingInterval > 0){
		// Создаём интервальный таймер проверки живости
		const event::id_t tid = this->_timer.interval(this->_pingInterval);
		// Если таймер создан
		if(tid > 0){
			// Устанавливаем функцию обратного вызова на срабатывание таймера
			this->_timer.on <void (const event::id_t)> (tid, [this](const event::id_t) noexcept -> void {
				// Проверяем живость сессий соединения по таймеру
				this->pinging();
			}, placeholders::_1);
			// Запоминаем признак активного таймера пингов
			this->_pingTimer = true;
		}
	}
}
/**
 * @brief Метод обработки срабатывания таймера пингов
 *
 */
void awh::client::Websocket::pinging() noexcept {
	// Без активного протокольного фронта проверять нечего
	if(this->_front == nullptr)
		// Выходим из метода
		return;
	// Идентификатор потерявшей живость сессии
	uint64_t sid = 0;
	// Проверяем сессии и рассылаем очередные пинги
	if(this->_front->pinging(this->_pingInterval, this->_waitPong, sid)){
		// Отсоединяем фронт от фасада, чтобы закрытие не освободило его до конца обработки
		auto front = ::move(this->_front);
		// Уведомляем потребителя о закрытии сессии по отсутствию ответа на пинг
		if(this->_callback.is("close"))
			// Передаём код закрытия по истечении ожидания ответа
			this->_callback.call <void (const uint64_t, const uint16_t)> ("close", sid, 1001);
		// Отправляем кадр закрытия с причиной отсутствия ответа
		front->close(sid, 1001, "PING response not received");
		// Разрываем соединение с потерявшим живость сервером
		front->drop(sid, 1001);
	}
}
/**
 * @brief Метод динамического создания прокси-клиента
 *
 * @return результат создания прокси-клиента
 *
 */
bool awh::client::Websocket::create() noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Адрес целевого хоста туннеля
		const string target = this->_unit->client.getTarget(this->_id.eid);
		// Порт целевого хоста туннеля
		const uint16_t port = this->_unit->client.getTargetPort(this->_id.eid);
		// Семейство адресов собственного события клиента
		const event::family_t family = this->_unit->client.family(this->_id.eid);
		// Резолвер доменных имён прокси-клиента
		unit::dns_t * dns = this->_dns.client;
		// Если собственного резолвера у фасада нет — создаём его для прокси-клиента
		if(dns == nullptr){
			// Создаём резолвер доменных имён прокси-клиента
			this->_proxyDns = make_unique <unit::dns_t> (family);
			// Используем созданный резолвер доменных имён
			dns = this->_proxyDns.get();
		}
		// Если туннель потоковый и задан контекст безопасности TLS — режим записей TLS к цели не несёт
		if((this->_id.ctl > 0) && (
			(this->_settings.target.protocol == event::protocol_t::QUIC) ||
			((this->_settings.target.protocol == event::protocol_t::SCTP) &&
			(this->_settings.target.socket == event::type_t::SEQPACKET))
		)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("TLS to the target host cannot be carried by a stream tunnel", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("TLS to the target host cannot be carried by a stream tunnel", log::flag_t::CRITICAL);
			#endif
			// Выводим результат
			return result;
		}
		// Если задан HTTP-прокси — создаём клиента HTTP-прокси
		if(this->_settings.type == proxy_t::type_t::HTTP){
			// Создаём клиента HTTP-прокси
			auto client = (
				(this->_settings.ctl > 0) ?
				make_unique <http_proxy_t> (this->_settings.ctl, dns) :
				make_unique <http_proxy_t> (dns)
			);
			// Если задан токен доступа — передаём его прокси-клиенту
			if(!this->_settings.token.empty())
				// Устанавливаем токен доступа BEARER авторизации на прокси
				client->setToken(this->_settings.token);
			// Если задана схема авторизации — передаём её прокси-клиенту
			if(this->_settings.scheme != proto::http::auth_t::type_t::NONE)
				// Устанавливаем схему авторизации на прокси
				client->scheme(this->_settings.scheme, this->_settings.hash);
			// Если заданы учётные данные — передаём их прокси-клиенту
			if(!this->_settings.user.empty())
				// Устанавливаем учётные данные авторизации на прокси
				client->setUser(this->_settings.user, this->_settings.pass);
			// Устанавливаем версию HTTP обмена с прокси-сервером
			client->version(this->_settings.version);
			// Указываем целевой хост туннеля
			client->endpoint(target, port);
			// Устанавливаем транспорт целевого хоста туннеля
			client->targetTransport(this->_settings.target.socket, this->_settings.target.protocol);
			// Запоминаем созданного прокси-клиента
			this->_proxy = ::move(client);
		// Если задан SOCKS5-прокси — создаём клиента SOCKS5
		} else if(this->_settings.type == proxy_t::type_t::SOCKS5) {
			// Создаём клиента SOCKS5
			auto client = (
				(this->_settings.ctl > 0) ?
				make_unique <socks5_t> (this->_settings.ctl, dns) :
				make_unique <socks5_t> (dns)
			);
			// Если заданы учётные данные — передаём их прокси-клиенту
			if(!this->_settings.user.empty())
				// Устанавливаем учётные данные авторизации на прокси
				client->setUser(this->_settings.user, this->_settings.pass);
			// Указываем целевой хост туннеля
			client->endpoint(target, port);
			// Устанавливаем транспорт целевого хоста туннеля
			client->targetTransport(this->_settings.target.socket, this->_settings.target.protocol);
			// Запоминаем созданного прокси-клиента
			this->_proxy = ::move(client);
		}
		// Если прокси-клиент создан — настраиваем его событие
		if(this->_proxy != nullptr){
			// Создаём событие прокси-клиента на транспорте обмена с прокси-сервером
			this->_proxy->init(family, this->_settings.exchange.socket, this->_settings.exchange.protocol);
			// Если обмен с прокси-сервером идёт по QUIC — задаём транспортные параметры соединения
			if(this->_settings.exchange.protocol == event::protocol_t::QUIC){
				// Транспортные параметры соединения QUIC прокси-клиента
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
				// Применяем транспортные параметры соединения прокси-клиента
				this->_proxy->params(params);
			}
			// Устанавливаем опции события прокси-клиента
			this->_proxy->setOptions(this->getOptions());
			// Устанавливаем адрес прокси-сервера
			this->_proxy->setTarget(this->_settings.host);
			// Устанавливаем порт прокси-сервера
			this->_proxy->setTargetPort(this->_settings.port);
			// Подставляем прокси-клиент вместо собственного транспорта фасада
			this->_transport = this->_proxy.get();
			// Сообщаем об успешном создании прокси-клиента
			result = true;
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
			log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод проверки подстановки прокси-клиента вместо собственного транспорта
 *
 * @return признак ведения обмена через прокси-клиент
 *
 */
bool awh::client::Websocket::proxied() const noexcept {
	// Сообщаем о подстановке прокси-клиента вместо собственного транспорта фасада
	return (this->_transport != this);
}
/**
 * @brief Метод проверки потокового режима туннеля прокси-клиента
 *
 * @return признак потокового режима туннеля
 *
 */
bool awh::client::Websocket::tunnelStreams() const noexcept {
	// Потоковый режим включается мультиплексирующим транспортом целевого хоста туннеля
	return (
		this->proxied() && (
			((this->_settings.target.protocol == event::protocol_t::SCTP) &&
			(this->_settings.target.socket == event::type_t::SEQPACKET)) ||
			(this->_settings.target.protocol == event::protocol_t::QUIC)
		)
	);
}
/**
 * @brief Метод подписки на отклики прокси-клиента
 *
 */
void awh::client::Websocket::subscribe() noexcept {
	// Подписываемся на результат установки туннеля прокси-клиента
	this->_proxy->on <void (const bool)> ("connect", &websocket_t::proxyConnected, this, _1);
	// Подписываемся на готовность потока прокси-клиента
	this->_proxy->on <void (const uint64_t)> ("writable", &websocket_t::writable, this, 0, _1);
	// Подписываемся на изменение состояния прокси-клиента
	this->_proxy->on <void (const event::status_t)> ("state", &websocket_t::state, this, 0, _1);
	// Подписываемся на статус прокси-клиента
	this->_proxy->on <void (const event::status_t)> ("status", &websocket_t::status, this, 0, _1);
	// Подписываемся на октеты туннеля прокси-клиента
	this->_proxy->on <void (const uint8_t *, const size_t)> ("read", &websocket_t::proxyOctets, this, _1, _2);
	// Подписываемся на закрытие соединения прокси-клиента
	this->_proxy->on <void (const proto::quic::error_t)> ("disconnect", &websocket_t::closed, this, 0, _1);
	// Подписываемся на ошибки прокси-клиента
	this->_proxy->on <void (const event::error_t, const string &)> ("error", &websocket_t::error, this, 0, _1, _2);
	// Подписываемся на данные потока прокси-клиента
	this->_proxy->on <void (const uint64_t, const string &, const bool)> ("stream", &websocket_t::stream, this, 0, _1, _2, _3);
}
/**
 * @brief Метод обработки результата установки туннеля прокси-клиента
 *
 * @param ok результат установки туннеля
 *
 */
void awh::client::Websocket::proxyConnected(const bool ok) noexcept {
	// Если туннель не установлен — сообщаем потребителю об отказе
	if(!ok){
		// Если функция обратного вызова установлена
		if(this->_callback.is("error"))
			// Уведомляем потребителя об отказе подключения
			this->_callback.call <void (const uint16_t)> ("error", 0);
		// Завершаем обработку
		return;
	}
	// Если задан контекст безопасности TLS — рукопожатие с целевым хостом ведём поверх туннеля
	if((this->_id.ctl > 0) && !this->tunnelStreams()){
		// Начинаем рукопожатие TLS с целевым хостом
		if(!tls::coder::io::handshake(this->_id.ctl)){
			// Если функция обратного вызова установлена
			if(this->_callback.is("error"))
				// Уведомляем потребителя об отказе рукопожатия TLS
				this->_callback.call <void (const uint16_t)> ("error", 0);
		}
	// Иначе обмен начинается сразу по готовому туннелю
	} else
		// Начинаем обмен по протоколу фронта
		this->connect(static_cast <event::id_t> (this->_id.eid), true);
}
/**
 * @brief Метод обработки октетов туннеля прокси-клиента
 *
 * @param buffer буфер октетов туннеля
 * @param size   размер буфера октетов туннеля
 *
 */
void awh::client::Websocket::proxyOctets(const uint8_t * buffer, const size_t size) noexcept {
	// Если задан контекст безопасности TLS — октеты туннеля расшифровываем
	if((this->_id.ctl > 0) && !this->tunnelStreams())
		// Расшифровываем октеты контекстом безопасности TLS к целевому хосту
		tls::coder::io::decrypt(this->_id.ctl, buffer, size);
	// Иначе октеты туннеля принадлежат протоколу обмена
	else
		// Передаём октеты туннеля обработчику получения данных
		this->read(static_cast <event::id_t> (this->_id.eid), buffer, size);
}
/**
 * @brief Метод получения типа сокета транспортного клиента
 *
 * @return тип сокета транспортного клиента
 *
 */
awh::event::type_t awh::client::Websocket::transportType() const noexcept {
	// Если обмен ведёт прокси-клиент — туннель CONNECT несёт поток байтов
	return (this->proxied() ? event::type_t::STREAM : this->_params.type);
}
/**
 * @brief Метод получения протокола транспортного клиента
 *
 * @return протокол транспортного клиента
 *
 */
awh::event::protocol_t awh::client::Websocket::transportProtocol() const noexcept {
	// Если обмен ведёт прокси-клиент — туннель CONNECT несёт поток байтов
	return (this->proxied() ? event::protocol_t::TCP : this->_params.protocol);
}
/**
 * @brief Метод отправки октетов транспортному клиенту
 *
 * @param buffer буфер отправляемых октетов
 * @param size   размер буфера отправляемых октетов
 * @return       количество октетов, принятых транспортным клиентом
 *
 */
size_t awh::client::Websocket::transportSend(const void * buffer, const size_t size) noexcept {
	// Результат работы функции
	size_t result = 0;
	// Если транспортный клиент определён — отправляем октеты ему
	if(this->_transport != nullptr){
		// Если обмен идёт через туннель прокси-клиента и задан контекст безопасности — шифруем октеты
		if(this->proxied() && !this->tunnelStreams() && (this->_id.ctl > 0)){
			// Шифруем октеты контекстом безопасности TLS к целевому хосту
			if(!tls::coder::io::encrypt(this->_id.ctl, buffer, size))
				// Выводим результат отказа шифрования
				return result;
			// Шифротекст уходит в туннель обработчиком события шифрования
			return size;
		}
		// Отправляем октеты транспортному клиенту
		result = this->_transport->send(buffer, size);
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод отправки октетов потока транспортному клиенту
 *
 * @param sid    идентификатор потока
 * @param buffer буфер отправляемых октетов
 * @param size   размер буфера отправляемых октетов
 * @param fin    признак завершения потока
 * @return       количество октетов, принятых транспортным клиентом
 *
 */
size_t awh::client::Websocket::transportSend(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
	// Результат работы функции
	size_t result = 0;
	// Если транспортный клиент определён — отправляем октеты потока ему
	if(this->_transport != nullptr)
		// Отправляем октеты потока транспортному клиенту
		result = this->_transport->send(sid, buffer, size, fin);
	// Выводим результат
	return result;
}
/**
 * @brief Метод обработки изменения статуса события клиента
 *
 * @param index  индекс события клиента
 * @param status статус состояния
 *
 */
void awh::client::Websocket::status(const uint8_t index, const event::status_t status) noexcept {
	// Для транспорта QUIC используем штатную обработку базового клиента
	if((this->_params.protocol == event::protocol_t::QUIC) || (index != 0)){
		// До запуска события инициируем подключение к серверу
		if((this->_params.protocol == event::protocol_t::QUIC) && (status == event::status_t::LAUNCHED) && !client_t::connect()){
			// Если функция обратного вызова установлена
			if(this->_callback.is("error"))
				// Уведомляем потребителя об отказе подключения
				this->_callback.call <void (const uint16_t)> ("error", 0);
			// Прекращаем обработку статуса
			return;
		}
		// Передаём статус события базовому клиенту
		client_t::status(index, status);
		// Выходим из метода
		return;
	}
	/**
	 * Определяем индекс события клиента
	 */
	switch(index){
		// Если получен статус собственного события клиента
		case 0: {
			// Если событие клиента запущено
			if(status == event::status_t::LAUNCHED){
				/**
				 * Число потоков SCTP задаётся лишь на системах с нативным SCTP
				 */
				#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
					// Если транспорт несёт потоки HTTP/3 — задаём число потоков SCTP под них
					if(!this->proxied() &&
					   (this->transportProtocol() == event::protocol_t::SCTP) &&
					   (this->transportType() == event::type_t::SEQPACKET) &&
					   (this->_version == proto::http::version_t::HTTP3)){
						// Параметры инициализации SCTP клиента
						net::sctp::initmsg_t initmsg;
						// Задаём число исходящих потоков клиента
						initmsg.ostreams = 64;
						// Задаём число входящих потоков клиента
						initmsg.istreams = 64;
						// Устанавливаем параметры инициализации клиента
						this->_unit->client.initMessages(this->_id.eid, initmsg);
					}
				#endif
				// Подключаем клиента к серверу
				if(client_t::connect())
					// Поднимаем событие соединения в работу
					this->_unit->client.launch(this->_id.eid);
			}
		} break;
	}
}
/**
 * @brief Метод обработки подключения к серверу
 *
 * @param cid идентификатор события соединения
 * @param ok  результат подключения
 *
 */
void awh::client::Websocket::connect(const event::id_t cid, const bool ok) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если подключение не выполнено
		if(!ok){
			// Если функция обратного вызова установлена
			if(this->_callback.is("error"))
				// Уведомляем потребителя об отказе подключения
				this->_callback.call <void (const uint16_t)> ("error", 0);
			// Завершаем обработку
			return;
		}
		// Если задан контекст безопасности TLS и рукопожатие ещё не завершено — ведём его базовой обработкой
		if(!this->proxied() && (this->_id.ctl > 0) && (this->_params.protocol != event::protocol_t::QUIC) && (this->_front == nullptr) && !this->_handshaked){
			// Передаём подключение базовому клиенту для запуска рукопожатия TLS
			client_t::connect(cid, ok);
			// Завершаем обработку до завершения рукопожатия
			return;
		}
		// Если транспорт SCTP — кадры идут напрямую без рукопожатия HTTP
		if(this->transportProtocol() == event::protocol_t::SCTP){
			// Если выбран транспорт HTTP/2 — потоковый сокет SCTP несёт мультиплексированные потоки
			if((this->_version == proto::http::version_t::HTTP2) && (this->transportType() == event::type_t::STREAM))
				// Создаём протокольный фронт соединения HTTP/2 поверх SCTP
				this->_front = make_unique <http2_t> (* this);
			// Если выбран транспорт HTTP/3 — сокет SEQPACKET несёт потоки HTTP/3
			else if((this->_version == proto::http::version_t::HTTP3) && (this->transportType() == event::type_t::SEQPACKET))
				// Создаём протокольный фронт соединения HTTP/3 поверх SCTP
				this->_front = make_unique <http3_t> (* this);
			// Иначе кадры идут напрямую без рукопожатия HTTP
			else {
				// SEQPACKET сохраняет границы сообщений, STREAM разбирает поток байтов
				const proto::websocket_t::framing_t framing = (this->transportType() == event::type_t::SEQPACKET) ? proto::websocket_t::framing_t::MESSAGE : proto::websocket_t::framing_t::STREAM;
				// Создаём базовый протокольный фронт соединения SCTP
				this->_front = make_unique <front_t> (* this, framing);
			}
		// Если транспорт HTTP/2 — соединение несёт мультиплексированные потоки
		} else if(this->_version == proto::http::version_t::HTTP2)
			// Создаём протокольный фронт соединения HTTP/2
			this->_front = make_unique <http2_t> (* this);
		// Если транспорт HTTP/3 — соединение несёт мультиплексированные потоки QUIC
		else if(this->_version == proto::http::version_t::HTTP3)
			// Создаём протокольный фронт соединения HTTP/3
			this->_front = make_unique <http3_t> (* this);
		// Если транспорт TCP — требуется переключение протокола Upgrade
		else
			// Создаём протокольный фронт соединения HTTP/1.1
			this->_front = make_unique <http1_t> (* this);
		// Начинаем обмен по протоколу фронта
		if(!this->_front->start()){
			// Если функция обратного вызова установлена
			if(this->_callback.is("error"))
				// Уведомляем потребителя об отказе начала обмена
				this->_callback.call <void (const uint16_t)> ("error", cid);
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
			log::debug("%s", __PRETTY_FUNCTION__, {cid, ok}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод обработки готовности потока QUIC к отправке
 *
 * @param cid идентификатор события соединения
 * @param sid идентификатор потока QUIC
 *
 */
void awh::client::Websocket::writable([[maybe_unused]] const event::id_t cid, const uint64_t sid) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если протокольный фронт создан
		if(this->_front != nullptr)
			// Досылаем очередь недосланных октетов потока
			this->_front->writable(sid, 0);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {cid, sid}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод обработки изменения состояния соединения
 *
 * @param cid    идентификатор события соединения
 * @param status статус состояния
 *
 */
void awh::client::Websocket::state([[maybe_unused]] const event::id_t cid, const event::status_t status) noexcept {
	// Если соединение удалено
	if(status == event::status_t::DESTROYED)
		// Освобождаем протокольный фронт соединения
		this->_front.reset();
}
/**
 * @brief Метод обработки закрытия соединения QUIC
 *
 * @param cid   идентификатор события соединения
 * @param error код ошибки закрытия
 *
 */
void awh::client::Websocket::closed(const event::id_t cid, const proto::quic::error_t error) noexcept {
	// Если соединение закрыто с ошибкой - сообщаем об ошибке
	if(error != proto::quic::error_t::NO_ERROR){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("WebSocket client connection %u closed with error %llu", __PRETTY_FUNCTION__, {cid, static_cast <uint16_t> (error)}, log::flag_t::WARNING, static_cast <uint32_t> (cid), static_cast <unsigned long long> (error));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем предупреждение в лог
			log::print("WebSocket client connection %u closed with error %llu", log::flag_t::WARNING, static_cast <uint32_t> (cid), static_cast <unsigned long long> (error));
		#endif
		// Если функция обратного вызова установлена
		if(this->_callback.is("error"))
			// Уведомляем потребителя об ошибке закрытия соединения
			this->_callback.call <void (const uint16_t)> ("error", 0);
	}
	// Освобождаем протокольный фронт закрытого соединения
	this->_front.reset();
}
/**
 * @brief Метод обработки ошибки транспортного клиента
 *
 * @param cid     идентификатор события соединения
 * @param error   код ошибки
 * @param message текст ошибки
 *
 */
void awh::client::Websocket::error([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const event::error_t error, [[maybe_unused]] const string & message) noexcept {
	// Если функция обратного вызова установлена
	if(this->_callback.is("error"))
		// Уведомляем потребителя об отказе транспортного клиента
		this->_callback.call <void (const uint16_t)> ("error", 0);
}
/**
 * @brief Метод обработки получения данных
 *
 * @param cid    идентификатор события соединения
 * @param buffer буфер входящих данных
 * @param size   размер буфера входящих данных
 *
 */
void awh::client::Websocket::read([[maybe_unused]] const event::id_t cid, const uint8_t * buffer, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если задан контекст безопасности TLS — октеты принадлежат транспорту, расшифрование ведёт база
		if(!this->proxied() && (this->_id.ctl > 0) && (this->_params.protocol != event::protocol_t::QUIC))
			// Расшифровываем октеты средствами базового клиента
			client_t::read(cid, buffer, size);
		// Если протокольный фронт создан
		else if(this->_front != nullptr) {
			/**
			 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
			 */
			#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
				// Если соединение несёт HTTP/3 поверх SCTP — октеты приходят откликом сообщения с метаданными
				if(dynamic_cast <http3_t *> (this->_front.get()) != nullptr)
					// Завершаем обработку — октеты уже переданы откликом сообщения
					return;
			#endif
			// Передаём входящие октеты протокольному фронту
			this->_front->read(buffer, size);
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
			log::debug("%s", __PRETTY_FUNCTION__, {cid, buffer, size}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод обработки освобождения очереди отправки соединения
 *
 * @param cid    идентификатор события соединения
 * @param status статус события соединения
 * @param size   объём освободившейся очереди отправки
 *
 */
void awh::client::Websocket::available([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const event::status_t status, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если протокольный фронт создан — досылаем очередь отправки сессии
		if(this->_front != nullptr)
			// Досылаем накопленные октеты сессии
			this->_front->available(size);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {cid, static_cast <uint16_t> (status), size}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод обработки данных потока QUIC
 *
 * @param cid  идентификатор события соединения
 * @param sid  идентификатор потока QUIC
 * @param data данные потока
 * @param fin  признак завершения потока
 *
 */
void awh::client::Websocket::stream([[maybe_unused]] const event::id_t cid, const uint64_t sid, const string & data, const bool fin) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если протокольный фронт создан
		if(this->_front != nullptr){
			// Признак конца потока туннеля несёт пустая запись, граница записи им не является
			const bool end = (this->tunnelStreams() ? data.empty() : fin);
			// Передаём данные потока протокольному фронту
			this->_front->stream(sid, data, end);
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
			log::debug("%s", __PRETTY_FUNCTION__, {cid, sid, data, fin}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
	/**
	 * @brief Метод обработки сообщения SCTP вместе с метаданными потока
	 *
	 * @param cid  идентификатор события соединения
	 * @param data данные принятого сообщения SCTP
	 * @param size размер данных принятого сообщения SCTP
	 * @param info метаданные принятого сообщения SCTP
	 *
	 */
	void awh::client::Websocket::message([[maybe_unused]] const event::id_t cid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t & info) noexcept {
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Если протокольный фронт создан и несёт HTTP/3 поверх SCTP
			if((this->_front != nullptr) && (dynamic_cast <http3_t *> (this->_front.get()) != nullptr)){
				// Собираем октеты принятого сообщения потока
				const string message = (((data != nullptr) && (size > 0)) ? string(reinterpret_cast <const char *> (data), size) : "");
				// Передаём сообщение потока протокольному фронту
				this->_front->stream(static_cast <uint64_t> (info.num), message, (size == 0));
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
				log::debug("%s", __PRETTY_FUNCTION__, {cid, data, size}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
#endif
/**
 * @brief Метод обработки изменения состояния TLS
 *
 * @details Базовый клиент при TLS не зовёт потребительский connect до рукопожатия,
 *          а по его завершении транслирует connect(true). Здесь фасад сам создаёт
 *          фронт соединения и начинает обмен по протоколу.
 *
 * @param id    идентификатор TLS
 * @param state состояние TLS
 *
 */
void awh::client::Websocket::stateTLS([[maybe_unused]] const tls::coder::id_t id, const tls::coder::state_t state) noexcept {
	// Если рукопожатие TLS успешно завершено
	if(state == tls::coder::state_t::HANDSHAKED){
		// Запоминаем завершение рукопожатия TLS
		this->_handshaked = true;
		// Подключаемся к серверу штатным путём поверх готового TLS
		this->connect(static_cast <event::id_t> (this->_id.eid), true);
	}
	// Иначе передаём состояние TLS базовому клиенту
	else
		// Обрабатываем состояние TLS средствами базового фасада
		client_t::stateTLS(id, state);
}
/**
 * @brief Метод обработки события шифрования и дешифрования TLS
 *
 * @details События шифрования обрабатывает базовый клиент (его residue-очередь),
 *          а расшифрованные октеты после завершения рукопожатия уходят напрямую
 *          протокольному фронту минуя потребительский read.
 *
 * @param id     идентификатор TLS
 * @param event  тип события TLS
 * @param buffer буфер данных события TLS
 * @param size   размер данных события TLS
 *
 */
void awh::client::Websocket::processTLS(const tls::coder::id_t id, const tls::coder::event_t event, const uint8_t * buffer, const size_t size) noexcept {
	// Если обмен идёт через туннель прокси-клиента — шифротекст уходит в туннель
	if(this->proxied() && !this->tunnelStreams() && (event == tls::coder::event_t::ENCRYPTION)){
		// Отправляем шифротекст транспортному клиенту
		this->_transport->send(buffer, size);
		// Завершаем обработку — шифротекст уже в туннеле
		return;
	}
	// Если пришло расшифрование после завершения рукопожатия и фронт создан
	if((event == tls::coder::event_t::DECRYPTION) && this->_handshaked && (this->_front != nullptr)){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Передаём расшифрованные октеты протокольному фронту
			this->_front->read(buffer, size);
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {id, static_cast <uint16_t> (event), buffer, size}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
		// Дальше событие не обрабатываем — октеты уже у фронта
		return;
	}
	// Иначе обрабатываем событие средствами базового фасада
	client_t::processTLS(id, event, buffer, size);
}
/**
 * @brief Метод остановки работы клиента
 *
 */
void awh::client::Websocket::stop() noexcept {
	// Останавливаем таймер пингов
	this->_timer.clear();
	// Сбрасываем признак активного таймера пингов
	this->_pingTimer = false;
	// Если создан прокси-клиент — останавливаем его работу
	if(this->_proxy != nullptr)
		// Останавливаем работу прокси-клиента
		this->_proxy->stop();
	// Останавливаем работу собственного события клиента
	client_t::stop();
}
/**
 * @brief Метод запуска работы клиента
 *
 */
void awh::client::Websocket::start() noexcept {
	// Если задан прокси — обмен ведёт динамически созданный прокси-клиент
	if(this->_settings.type != proxy_t::type_t::NONE){
		// Создаём прокси-клиент
		if(!this->create()){
			// Если функция обратного вызова установлена
			if(this->_callback.is("error"))
				// Уведомляем потребителя об отказе создания прокси-клиента
				this->_callback.call <void (const uint16_t)> ("error", 0);
			// Завершаем обработку
			return;
		}
		// Подписываемся на отклики прокси-клиента
		this->subscribe();
		// Настраиваем таймер пингов до входа в цикл событий
		this->timers();
		// Запускаем прокси-клиент
		this->_proxy->start();
	// Иначе обмен ведёт собственный транспорт фасада
	} else {
		// Транспортным клиентом является сам фасад
		this->_transport = this;
		// Настраиваем таймер пингов до входа в цикл событий
		this->timers();
		// Запускаем собственный транспорт фасада
		client_t::start();
	}
}
/**
 * @brief Метод установки секретного ключа подписи HMAC
 *
 * @param key секретный ключ подписи
 *
 */
void awh::client::Websocket::key(string_view key) noexcept {
	// Запоминаем секретный ключ подписи HMAC
	this->_key = string(key);
}
/**
 * @brief Метод установки идентификатора ключа подписи HMAC
 *
 * @param keyId идентификатор ключа подписи
 *
 */
void awh::client::Websocket::keyId(string_view keyId) noexcept {
	// Запоминаем идентификатор ключа подписи HMAC
	this->_keyId = string(keyId);
}
/**
 * @brief Метод установки логина пользователя для BASIC и DIGEST
 *
 * @param user логин пользователя
 *
 */
void awh::client::Websocket::user(string_view user) noexcept {
	// Запоминаем логин пользователя для BASIC и DIGEST
	this->_user = string(user);
}
/**
 * @brief Метод установки пароля пользователя для BASIC и DIGEST
 *
 * @param pass пароль пользователя
 *
 */
void awh::client::Websocket::pass(string_view pass) noexcept {
	// Запоминаем пароль пользователя для BASIC и DIGEST
	this->_pass = string(pass);
}
/**
 * @brief Метод установки метки подписи HMAC
 *
 * @param label метка подписи
 *
 */
void awh::client::Websocket::label(string_view label) noexcept {
	// Запоминаем метку подписи HMAC
	this->_label = string(label);
}
/**
 * @brief Метод установки токена доступа для BEARER
 *
 * @param token токен доступа
 *
 */
void awh::client::Websocket::token(string_view token) noexcept {
	// Запоминаем токен доступа для BEARER
	this->_token = string(token);
}
/**
 * @brief Метод подключения клиента через прокси-сервер
 *
 * @param settings настройки создаваемого прокси-клиента
 *
 */
void awh::client::Websocket::proxy(const proxy_t & settings) noexcept {
	// Запоминаем настройки создаваемого прокси-клиента
	this->_settings = settings;
}
/**
 * @brief Метод установки пути цели запроса
 *
 * @param path путь цели запроса переключения протокола
 *
 */
void awh::client::Websocket::path(string_view path) noexcept {
	// Запоминаем путь цели запроса
	this->_path = string(path);
}
/**
 * @brief Метод установки пути цели запроса
 *
 * @param path путь цели запроса переключения протокола
 *
 */
void awh::client::Websocket::origin(string_view origin) noexcept {
	// Запоминаем источник запроса переключения протокола
	this->_origin = string(origin);
}
/**
 * @brief Метод установки версии HTTP транспорта
 *
 * @param version версия HTTP (HTTP1_1, HTTP2 либо HTTP3)
 *
 */
void awh::client::Websocket::version(const proto::http::version_t version) noexcept {
	// Запоминаем версию HTTP транспорта фасада
	this->_version = version;
}
/**
 * @brief Метод установки функций обратного вызова
 *
 * @param callback функции обратного вызова
 *
 */
void awh::client::Websocket::callback(const callback_t & callback) noexcept {
	// Запоминаем функции обратного вызова потребителя
	this->_callback = callback;
}
/**
 * @brief Метод установки предлагаемых подпротоколов
 *
 * @param subprotocols список предлагаемых подпротоколов
 *
 */
void awh::client::Websocket::subprotocols(const vector <string> & subprotocols) noexcept {
	// Запоминаем список предлагаемых подпротоколов
	this->_subprotocols = subprotocols;
}
/**
 * @brief Метод установки дополнительного заголовка запроса переключения протокола
 *
 * @param name  название заголовка
 * @param value значение заголовка
 *
 */
void awh::client::Websocket::header(string_view name, string_view value) noexcept {
	// Устанавливаем дополнительный заголовок запроса с заменой прежнего значения
	this->_headers.emplace(name, value, proto::http::headers_t::mode_t::REPLACE);
}
/**
 * @brief Метод установки дополнительных заголовков запроса переключения протокола
 *
 * @param headers дополнительные заголовки запроса
 *
 */
void awh::client::Websocket::headers(const proto::http::headers_t & headers) noexcept {
	// Запоминаем дополнительные заголовки запроса переключения протокола
	this->_headers = headers;
}
/**
 * @brief Метод включения расширения permessage-deflate (RFC 7692)
 *
 * @param enabled признак включения расширения
 *
 */
void awh::client::Websocket::permessageDeflate(const bool enabled) noexcept {
	// Запоминаем признак готовности к расширению permessage-deflate
	this->_permessage = enabled;
	// Включаем кодирование permessage-deflate
	this->_encode.enabled = enabled;
	// Включаем декодирование permessage-deflate
	this->_decode.enabled = enabled;
}
/**
 * @brief Метод включения направления permessage-deflate (RFC 7692)
 *
 * @param event   направление обработки данных
 * @param enabled признак включения сжатия направления
 *
 */
void awh::client::Websocket::permessageDeflate(const compressor::event_t event, const bool enabled) noexcept {
	// Если направление кодирования — запоминаем признак сжатия исходящих сообщений
	if(event == compressor::event_t::ENCODE)
		// Запоминаем признак кодирования permessage-deflate
		this->_encode.enabled = enabled;
	// Если направление декодирования — запоминаем признак приёма сжатых сообщений
	else if(event == compressor::event_t::DECODE)
		// Запоминаем признак декодирования permessage-deflate
		this->_decode.enabled = enabled;
	// Расширение согласуется, пока включено хотя бы одно направление
	this->_permessage = (this->_encode.enabled || this->_decode.enabled);
}
/**
 * @brief Метод установки переиспользования контекста направления (RFC 7692)
 *
 * @param event    направление обработки данных
 * @param takeover признак переиспользования контекста направления
 *
 */
void awh::client::Websocket::takeover(const compressor::event_t event, const bool takeover) noexcept {
	// Если направление кодирования — запоминаем признак переиспользования контекста
	if(event == compressor::event_t::ENCODE)
		// Запоминаем переиспользование контекста кодирования фасада
		this->_encode.takeover = takeover;
	// Если направление декодирования — запоминаем признак переиспользования контекста
	else if(event == compressor::event_t::DECODE)
		// Запоминаем переиспользование контекста декодирования фасада
		this->_decode.takeover = takeover;
}
/**
 * @brief Метод установки поддержки окна направления в предложении (RFC 7692)
 *
 * @param event   направление обработки данных
 * @param offered признак поддержки параметра max_window_bits направления в предложении
 *
 */
void awh::client::Websocket::offerWindow(const compressor::event_t event, const bool offered) noexcept {
	// Если направление кодирования — запоминаем поддержку окна кодирования в предложении
	if(event == compressor::event_t::ENCODE)
		// Запоминаем поддержку окна кодирования в предложении фасада
		this->_encode.offerWindow = offered;
	// Если направление декодирования — запоминаем поддержку окна декодирования в предложении
	else if(event == compressor::event_t::DECODE)
		// Запоминаем поддержку окна декодирования в предложении фасада
		this->_decode.offerWindow = offered;
}
/**
 * @brief Метод установки окна направления permessage-deflate (RFC 7692)
 *
 * @param event      направление обработки данных
 * @param windowBits размер окна направления (0 — умолчание)
 *
 */
void awh::client::Websocket::windowBits(const compressor::event_t event, const uint16_t windowBits) noexcept {
	// Если направление кодирования — запоминаем размер окна кодирования
	if(event == compressor::event_t::ENCODE)
		// Запоминаем размер окна кодирования permessage-deflate
		this->_encode.windowBits = windowBits;
	// Если направление декодирования — запоминаем размер окна декодирования
	else if(event == compressor::event_t::DECODE)
		// Запоминаем размер окна декодирования permessage-deflate
		this->_decode.windowBits = windowBits;
}
/**
 * @brief Метод установки предельного размера сообщения
 *
 * @param size предельный размер сообщения в октетах (0 — предел не задан)
 *
 */
void awh::client::Websocket::maxMessage(const size_t size) noexcept {
	// Запоминаем предельный размер сообщения
	this->_maxMessage = size;
}
/**
 * @brief Метод установки количества повторов запроса после вызова авторизации
 *
 * @param attempts количество повторов запроса после вызова авторизации
 *
 */
void awh::client::Websocket::authAttempts(const uint8_t attempts) noexcept {
	// Запоминаем количество повторов запроса после вызова авторизации
	this->_authAttempts = attempts;
}
/**
 * @brief Метод установки порядка выбора подпротокола
 *
 * @param enabled признак выбора по порядку предложения клиента
 *
 */
void awh::client::Websocket::subprotocolClientFirst(const bool enabled) noexcept {
	// Запоминаем порядок выбора подпротокола
	this->_clientFirst = enabled;
}
/**
 * @brief Метод установки схемы HTTP-авторизации переключения протокола
 *
 * @param type схема авторизации (NONE отключает отправку учётных данных)
 * @param hash алгоритм хэширования для DIGEST и HMAC
 *
 */
void awh::client::Websocket::scheme(const proto::http::auth_t::type_t type, const proto::http::auth_t::hash_t hash) noexcept {
	// Запоминаем алгоритм хэширования HTTP-авторизации
	this->_hash = hash;
	// Запоминаем схему HTTP-авторизации переключения протокола
	this->_scheme = type;
}
/**
 * @brief Метод установки времени ожидания ответа на пинг
 *
 * @param sec время ожидания ответа в секундах (ноль отключает проверку)
 *
 */
void awh::client::Websocket::waitPong(const uint16_t sec) noexcept {
	// Устанавливаем время ожидания ответа на пинг в миллисекундах
	this->_waitPong = (static_cast <uint32_t> (sec) * 1000);
}
/**
 * @brief Метод установки интервала отправки пингов
 *
 * @param sec интервал времени выполнения пингов в секундах (ноль отключает)
 *
 */
void awh::client::Websocket::pingInterval(const uint16_t sec) noexcept {
	// Устанавливаем интервал отправки пингов в миллисекундах
	this->_pingInterval = (static_cast <uint32_t> (sec) * 1000);
	// Если таймер пингов активен - пересоздаём его с новым интервалом
	if(this->_pingTimer)
		// Перенастраиваем таймер пингов
		this->timers();
}
/**
 * @brief Метод отправки кадра PING проверки доступности сервера
 *
 * @param buffer буфер полезной нагрузки кадра
 * @param size   размер буфера полезной нагрузки кадра
 * @return       результат отправки кадра
 *
 */
bool awh::client::Websocket::ping(const void * buffer, const size_t size) noexcept {
	// Без активного протокольного фронта проводить проверку нечем
	if(this->_front == nullptr)
		// Выводим отказ
		return false;
	// Отправляем кадр PING единственной сессии соединения
	return this->_front->ping(0, buffer, size);
}
/**
 * @brief Метод закрытия соединения кадром закрытия
 *
 * @param code   код закрытия соединения
 * @param reason причина закрытия соединения
 *
 */
void awh::client::Websocket::close(const uint64_t code, string_view reason) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если протокольный фронт создан
		if(this->_front != nullptr)
			// Закрываем единственную сессию соединения кадром закрытия
			this->_front->close(0, code, reason);
		// Если создан прокси-клиент — закрываем его соединение
		if(this->_proxy != nullptr)
			// Закрываем соединение прокси-клиента
			this->_proxy->close(code, reason);
		// Закрываем соединение средствами базового фасада
		client_t::close(code, reason);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {code, reason}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод закрытия потока HTTP/2 и HTTP/3 кадром закрытия
 *
 * @param sid    идентификатор потока
 * @param code   код закрытия соединения
 * @param reason причина закрытия соединения
 *
 */
void awh::client::Websocket::close(const uint64_t sid, const uint64_t code, string_view reason) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если протокольный фронт создан
		if(this->_front != nullptr)
			// Закрываем сессию потока кадром закрытия
			this->_front->close(sid, code, reason);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {sid, code, reason}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод отправки сообщения серверу
 *
 * @param buffer буфер данных сообщения
 * @param size   размер буфера данных сообщения
 * @param text   признак текстового сообщения
 * @return       результат отправки сообщения
 *
 */
bool awh::client::Websocket::sendMessage(const void * buffer, const size_t size, const bool text) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если протокольный фронт создан
		if(this->_front != nullptr)
			// Отправляем сообщение единственной сессии соединения
			result = this->_front->send(0, buffer, size, text);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {buffer, size, text}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод отправки сообщения потоку HTTP/2 и HTTP/3
 *
 * @param sid    идентификатор потока
 * @param buffer буфер данных сообщения
 * @param size   размер буфера данных сообщения
 * @param text   признак текстового сообщения
 * @return       результат отправки сообщения
 *
 */
bool awh::client::Websocket::sendMessage(const uint64_t sid, const void * buffer, const size_t size, const bool text) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если протокольный фронт создан
		if(this->_front != nullptr)
			// Отправляем сообщение сессии потока
			result = this->_front->send(sid, buffer, size, text);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {sid, buffer, size, text}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим результат
	return result;
}
/**
 * @brief Конструктор класса Пространство имён протоколов
 *
 */
awh::client::Websocket::Websocket() noexcept :
 _pingTimer(false), _handshaked(false),
 _permessage(false), _clientFirst(true), 
 _waitPong(AWH_PING_INTERVAL * 2),
 _pingInterval(AWH_PING_INTERVAL),
 _maxMessage(0), _authAttempts(3),
 _version(proto::http::version_t::HTTP1_1),
 _hash(proto::http::auth_t::hash_t::NONE),
 _scheme(proto::http::auth_t::type_t::NONE),
 _key{""}, _keyId{""}, _path{"/"}, _user{""},
 _pass{""}, _token{""}, _label{""}, _origin{""},
 _transport(this) {
	/**
	 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Подписываемся на приём сообщений SCTP вместе с метаданными потока
		this->_unit->client.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> ("message", static_cast <void (websocket_t::*)(const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> (&websocket_t::message), this, _1, _2, _3, _4);
	#endif
}
/**
 * @brief Конструктор с контекстом безопасности TLS
 *
 * @param ctl идентификатор шаблона контекста безопасности TLS
 *
 */
awh::client::Websocket::Websocket(const tls::coder::id_t ctl) noexcept :
 client_t(ctl),
 _pingTimer(false), _handshaked(false),
 _permessage(false), _clientFirst(true), 
 _waitPong(AWH_PING_INTERVAL * 2),
 _pingInterval(AWH_PING_INTERVAL),
 _maxMessage(0), _authAttempts(3),
 _version(proto::http::version_t::HTTP1_1),
 _hash(proto::http::auth_t::hash_t::NONE),
 _scheme(proto::http::auth_t::type_t::NONE),
 _key{""}, _keyId{""}, _path{"/"}, _user{""},
 _pass{""}, _token{""}, _label{""}, _origin{""},
 _transport(this) {
	/**
	 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Подписываемся на приём сообщений SCTP вместе с метаданными потока
		this->_unit->client.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> ("message", static_cast <void (websocket_t::*)(const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> (&websocket_t::message), this, _1, _2, _3, _4);
	#endif
}
/**
 * @brief Конструктор с контекстом безопасности TLS и DNS-резолвером
 *
 * @param ctl идентификатор шаблона контекста безопасности TLS
 * @param dns объект DNS-резолвера
 *
 */
awh::client::Websocket::Websocket(const tls::coder::id_t ctl, unit::dns_t * dns) noexcept :
 client_t(ctl, dns),
 _pingTimer(false), _handshaked(false),
 _permessage(false), _clientFirst(true), 
 _waitPong(AWH_PING_INTERVAL * 2),
 _pingInterval(AWH_PING_INTERVAL),
 _maxMessage(0), _authAttempts(3),
 _version(proto::http::version_t::HTTP1_1),
 _hash(proto::http::auth_t::hash_t::NONE),
 _scheme(proto::http::auth_t::type_t::NONE),
 _key{""}, _keyId{""}, _path{"/"}, _user{""},
 _pass{""}, _token{""}, _label{""}, _origin{""},
 _transport(this) {
	/**
	 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Подписываемся на приём сообщений SCTP вместе с метаданными потока
		this->_unit->client.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> ("message", static_cast <void (websocket_t::*)(const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> (&websocket_t::message), this, _1, _2, _3, _4);
	#endif
}
/**
 * @brief Деструктор класса Пространство имён протоколов
 *
 */
awh::client::Websocket::~Websocket() noexcept {
	// Останавливаем таймер пингов
	this->_timer.clear();
}

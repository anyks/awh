/**
 * @file web.cpp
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
 * @brief Реализация клиентского фасада WEB (HTTP) — класс Web, выполняющий обмен
 *        HTTP/1.1, HTTP/2 и HTTP/3 поверх TCP, TLS, QUIC и SCTP, поддерживающий сжатие,
 *        перенаправления, пинги и произвольные источники тела
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/log.hpp"
#include "../../include/sys/fmk.hpp"
#include "../../include/client/socks5.hpp"
#include "../../include/client/http/proxy.hpp"
#include "../../include/cryptography/tls/coder.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "web/internal/front.hpp"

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
awh::client::Web::Proxy::Transport::Transport() noexcept :
 socket(event::type_t::STREAM), protocol(event::protocol_t::TCP) {}

/**
 * @brief Конструктор класса настроек прокси-клиента, создаваемого фасадом динамически
 *
 */
awh::client::Web::Proxy::Proxy() noexcept :
 port(0), type(type_t::NONE),
 host{""}, user{""},
 pass{""}, token{""}, ctl(0),
 version(proto::http::version_t::HTTP1_1),
 hash(proto::http::auth_t::hash_t::NONE),
 scheme(proto::http::auth_t::type_t::NONE) {}

/**
 * @brief Метод подготовки соединения
 *
 * @return результат подготовки соединения
 *
 */
bool awh::client::Web::create() noexcept {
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
	// Если прокси-клиент не создан - сообщаем об ошибке
	if(!result && (this->_settings.type != proxy_t::type_t::NONE)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to create proxy client for HTTP exchange (proxy type %u)", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, static_cast <uint8_t> (this->_settings.type));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to create proxy client for HTTP exchange (proxy type %u)", log::flag_t::WARNING, static_cast <uint8_t> (this->_settings.type));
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
bool awh::client::Web::proxied() const noexcept {
	// Сообщаем о подстановке прокси-клиента вместо собственного транспорта фасада
	return (this->_transport != this);
}
/**
 * @brief Метод проверки потокового режима туннеля прокси-клиента
 *
 * @return признак потокового режима туннеля
 *
 */
bool awh::client::Web::tunnelStreams() const noexcept {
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
void awh::client::Web::subscribe() noexcept {
	// Подписываемся на результат установки туннеля прокси-клиента
	this->_proxy->on <void (const bool)> ("connect", &web_t::proxyConnected, this, _1);
	// Подписываемся на готовность потока прокси-клиента
	this->_proxy->on <void (const uint64_t)> ("writable", &web_t::writable, this, 0, _1);
	// Подписываемся на изменение состояния прокси-клиента
	this->_proxy->on <void (const event::status_t)> ("state", &web_t::state, this, 0, _1);
	// Подписываемся на статус прокси-клиента
	this->_proxy->on <void (const event::status_t)> ("status", &web_t::status, this, 0, _1);
	// Подписываемся на октеты туннеля прокси-клиента
	this->_proxy->on <void (const uint8_t *, const size_t)> ("read", &web_t::proxyOctets, this, _1, _2);
	// Подписываемся на закрытие соединения прокси-клиента
	this->_proxy->on <void (const proto::quic::error_t)> ("disconnect", &web_t::closed, this, 0, _1);
	// Подписываемся на ошибки прокси-клиента
	this->_proxy->on <void (const event::error_t, const string &)> ("error", &web_t::error, this, 0, _1, _2);
	// Подписываемся на данные потока прокси-клиента
	this->_proxy->on <void (const uint64_t, const string &, const bool)> ("stream", &web_t::stream, this, 0, _1, _2, _3);
}
/**
 * @brief Метод обработки результата установки туннеля прокси-клиента
 *
 * @param ok результат установки туннеля
 *
 */
void awh::client::Web::proxyConnected(const bool ok) noexcept {
	// Если туннель не установлен — сообщаем потребителю об отказе
	if(!ok){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to establish proxy tunnel for HTTP client", __PRETTY_FUNCTION__, {ok}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to establish proxy tunnel for HTTP client", log::flag_t::WARNING);
		#endif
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
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("TLS handshake with target host failed for HTTP client", __PRETTY_FUNCTION__, {ok}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("TLS handshake with target host failed for HTTP client", log::flag_t::WARNING);
			#endif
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
void awh::client::Web::proxyOctets(const uint8_t * buffer, const size_t size) noexcept {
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
 * @brief Метод переподключения клиента к новому origin при перенаправлении
 *
 * @param host адрес хоста нового origin
 * @param port порт нового origin
 * @return     результат запуска переподключения
 *
 */
bool awh::client::Web::retargetOrigin(const string & host, const uint16_t port) noexcept {
	// Через прокси-туннель переподключение к другому origin пока не поддерживается
	if(this->proxied()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cross-origin redirect through a proxy tunnel is not supported for \"%s:%u\"", __PRETTY_FUNCTION__, {host, port}, log::flag_t::WARNING, host.c_str(), static_cast <uint32_t> (port));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем предупреждение о неподдерживаемом переподключении через прокси
			log::print("Cross-origin redirect through a proxy tunnel is not supported for \"%s:%u\"", log::flag_t::WARNING, host.c_str(), static_cast <uint32_t> (port));
		#endif
		// Выводим отказ переподключения
		return false;
	}
	// Без корректного адреса и порта нового origin переподключение невозможно
	if(host.empty() || (port == 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot retarget HTTP client: invalid redirect origin \"%s:%u\"", __PRETTY_FUNCTION__, {host, port}, log::flag_t::WARNING, host.c_str(), static_cast <uint32_t> (port));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем предупреждение о некорректном адресе нового origin
			log::print("Cannot retarget HTTP client: invalid redirect origin \"%s:%u\"", log::flag_t::WARNING, host.c_str(), static_cast <uint32_t> (port));
		#endif
		// Выводим отказ переподключения
		return false;
	}
	// Если задан контекст безопасности TLS
	if(this->_id.ctl > 0){
		// Устанавливаем имя сервера нового origin для SNI
		tls::coder::sni::set(this->_id.ctl, host);
		// Для потокового транспорта сбрасываем TLS-сессию под новое рукопожатие
		if((this->_params.protocol != event::protocol_t::QUIC) && !tls::coder::io::reset(this->_id.ctl)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Failed to reset TLS session for cross-origin redirect to \"%s:%u\"", __PRETTY_FUNCTION__, {host, port}, log::flag_t::WARNING, host.c_str(), static_cast <uint32_t> (port));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем предупреждение об отказе сброса TLS-сессии
				log::print("Failed to reset TLS session for cross-origin redirect to \"%s:%u\"", log::flag_t::WARNING, host.c_str(), static_cast <uint32_t> (port));
			#endif
		}
		// Снимаем признак завершённого рукопожатия TLS
		this->_handshaked = false;
	}
	// Помечаем ожидание переподключения
	this->_retargeting = true;
	// Меняем цель активного клиента и запускаем переподключение
	const bool result = client_t::retarget(host, port);
	// Если переподключение не запущено - снимаем ожидание
	if(!result){
		// Снимаем признак ожидания переподключения
		this->_retargeting = false;
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to retarget HTTP client to \"%s:%u\"", __PRETTY_FUNCTION__, {host, port}, log::flag_t::WARNING, host.c_str(), static_cast <uint32_t> (port));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку запуска переподключения
			log::print("Failed to retarget HTTP client to \"%s:%u\"", log::flag_t::WARNING, host.c_str(), static_cast <uint32_t> (port));
		#endif
	}
	// Выводим результат запуска переподключения
	return result;
}
/**
 * @brief Метод определения согласованной версии HTTP
 *
 * @return версия HTTP для текущего соединения
 *
 */
awh::proto::http::version_t awh::client::Web::negotiatedVersion() const noexcept {
	// Явно заданная версия протокола не переопределяется
	if(this->_version != proto::http::version_t::NONE)
		// Выводим заданную версию протокола
		return this->_version;
	// Для транспорта QUIC используется HTTP/3
	if(this->_params.protocol == event::protocol_t::QUIC)
		// Выводим версию HTTP/3
		return proto::http::version_t::HTTP3;
	// Для TLS выбираем версию по согласованному ALPN
	if((this->_id.ctl > 0) && (this->_params.protocol != event::protocol_t::QUIC)){
		// Идентификатор согласованного протокола ALPN
		const uint8_t selected = tls::coder::alpn::get(this->_id.ctl);
		// Список настроенных протоколов ALPN
		const vector <tls::coder::alpn_t> protocols = tls::coder::alpn::protocols(this->_id.ctl);
		/**
		 * Ищем согласованный протокол в списке настроенных
		 */
		for(const auto & item : protocols){
			// Пропускаем несогласованные протоколы
			if(item.id != selected)
				// Переходим к следующему протоколу
				continue;
			// Согласован HTTP/2
			if(item.protocol == "h2")
				// Выводим версию HTTP/2
				return proto::http::version_t::HTTP2;
			// Согласован HTTP/1.1
			if(item.protocol == "http/1.1")
				// Выводим версию HTTP/1.1
				return proto::http::version_t::HTTP1_1;
			// Прерываем перебор после найденного согласованного протокола
			break;
		}
	}
	// По умолчанию используется HTTP/1.1
	return proto::http::version_t::HTTP1_1;
}
/**
 * @brief Метод создания протокольного фронта для версии HTTP
 *
 * @param version версия HTTP
 * @return        протокольный фронт соединения
 *
 */
unique_ptr <awh::client::Web::Front> awh::client::Web::buildFront(const proto::http::version_t version) noexcept {
	// Для транспорта SCTP фронт выбирается по типу сокета и версии протокола
	if(this->transportProtocol() == event::protocol_t::SCTP){
		// Потоковый сокет SCTP с HTTP/2 несёт мультиплексированные потоки
		if((version == proto::http::version_t::HTTP2) && (this->transportType() == event::type_t::STREAM))
			// Создаём протокольный фронт соединения HTTP/2 поверх SCTP
			return make_unique <http2_t> (* this);
		// Сокет SEQPACKET с HTTP/3 несёт потоки HTTP/3
		if((version == proto::http::version_t::HTTP3) && (this->transportType() == event::type_t::SEQPACKET))
			// Создаём протокольный фронт соединения HTTP/3 поверх SCTP
			return make_unique <http3_t> (* this);
	}
	// Транспорт HTTP/2 несёт мультиплексированные потоки
	if(version == proto::http::version_t::HTTP2)
		// Создаём протокольный фронт соединения HTTP/2
		return make_unique <http2_t> (* this);
	// Транспорт HTTP/3 несёт мультиплексированные потоки QUIC
	if(version == proto::http::version_t::HTTP3)
		// Создаём протокольный фронт соединения HTTP/3
		return make_unique <http3_t> (* this);
	// Иначе создаём протокольный фронт соединения HTTP/1.1
	return make_unique <http1_t> (* this);
}
/**
 * @brief Метод получения типа сокета транспортного клиента
 *
 * @return тип сокета транспортного клиента
 *
 */
awh::event::type_t awh::client::Web::transportType() const noexcept {
	// Если обмен ведёт прокси-клиент — туннель CONNECT несёт поток байтов
	return (this->proxied() ? event::type_t::STREAM : this->_params.type);
}
/**
 * @brief Метод получения протокола транспортного клиента
 *
 * @return протокол транспортного клиента
 *
 */
awh::event::protocol_t awh::client::Web::transportProtocol() const noexcept {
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
size_t awh::client::Web::transportSend(const void * buffer, const size_t size) noexcept {
	// Результат работы функции
	size_t result = 0;
	// Если транспортный клиент определён — отправляем октеты ему
	if(this->_transport != nullptr){
		// Если обмен идёт через туннель прокси-клиента и задан контекст безопасности — шифруем октеты
		if(this->proxied() && !this->tunnelStreams() && (this->_id.ctl > 0)){
			// Шифруем октеты контекстом безопасности TLS к целевому хосту
			if(!tls::coder::io::encrypt(this->_id.ctl, buffer, size)){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("TLS encryption failed for tunneled HTTP data", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("TLS encryption failed for tunneled HTTP data", log::flag_t::WARNING);
				#endif
				// Выводим результат отказа шифрования
				return result;
			}
			// Шифротекст уходит в туннель обработчиком события шифрования
			return size;
		}
		// Отправляем октеты транспортному клиенту
		result = this->_transport->send(buffer, size);
	// Иначе транспортный клиент не инициализирован - сообщаем об ошибке
	} else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Transport client is not initialized for HTTP data sending", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::CRITICAL);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Transport client is not initialized for HTTP data sending", log::flag_t::CRITICAL);
		#endif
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
size_t awh::client::Web::transportSend(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
	// Результат работы функции
	size_t result = 0;
	// Если транспортный клиент определён — отправляем октеты потока ему
	if(this->_transport != nullptr)
		// Отправляем октеты потока транспортному клиенту
		result = this->_transport->send(sid, buffer, size, fin);
	// Иначе транспортный клиент не инициализирован - сообщаем об ошибке
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Transport client is not initialized for HTTP stream data sending", __PRETTY_FUNCTION__, {sid, buffer, size, fin}, log::flag_t::CRITICAL);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Transport client is not initialized for HTTP stream data sending", log::flag_t::CRITICAL);
		#endif
	}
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
void awh::client::Web::status(const uint8_t index, const event::status_t status) noexcept {
	// Для транспорта QUIC используем штатную обработку базового клиента
	if((this->_params.protocol == event::protocol_t::QUIC) || (index != 0)){
		// Подключение инициируем только для собственного события клиента, а не для DNS-резолвера
		if((index == 0) && (this->_params.protocol == event::protocol_t::QUIC) && (status == event::status_t::LAUNCHED) && !client_t::connect()){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Failed to connect QUIC transport for HTTP client", __PRETTY_FUNCTION__, {
					static_cast <uint16_t> (index),
					static_cast <uint16_t> (status)
				}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Failed to connect QUIC transport for HTTP client", log::flag_t::WARNING);
			#endif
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
			// Если событие клиента запущено и обмен ведёт собственный транспорт
			if((status == event::status_t::LAUNCHED) && !this->proxied()){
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
				// Иначе подключиться не удалось - сообщаем об ошибке
				else {
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Failed to connect HTTP client event %u", __PRETTY_FUNCTION__, {
							static_cast <uint16_t> (index),
							static_cast <uint16_t> (status)
						}, log::flag_t::WARNING, static_cast <uint32_t> (this->_id.eid));
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Failed to connect HTTP client event %u", log::flag_t::WARNING, static_cast <uint32_t> (this->_id.eid));
					#endif
				}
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
void awh::client::Web::connect(const event::id_t cid, const bool ok) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если подключение не выполнено
		if(!ok){
			// Если ожидалось переподключение при перенаправлении - отдаём исходный ответ
			if(this->_retargeting){
				// Снимаем признак ожидания переподключения
				this->_retargeting = false;
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Failed to reconnect HTTP client for cross-origin redirect (event %u)", __PRETTY_FUNCTION__, {cid, ok}, log::flag_t::WARNING, static_cast <uint32_t> (cid));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем предупреждение об отказе переподключения
					log::print("Failed to reconnect HTTP client for cross-origin redirect (event %u)", log::flag_t::WARNING, static_cast <uint32_t> (cid));
				#endif
				// Завершаем отложенное перенаправление исходным ответом
				if(this->_front != nullptr)
					// Отдаём потребителю исходный ответ перенаправления
					this->_front->retargetFailed();
				// Завершаем обработку
				return;
			}
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Connection to HTTP server failed (event %u)", __PRETTY_FUNCTION__, {cid, ok}, log::flag_t::WARNING, static_cast <uint32_t> (cid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Connection to HTTP server failed (event %u)", log::flag_t::WARNING, static_cast <uint32_t> (cid));
			#endif
			// Если функция обратного вызова установлена
			if(this->_callback.is("error"))
				// Уведомляем потребителя об отказе подключения
				this->_callback.call <void (const uint16_t)> ("error", 0);
			// Завершаем обработку
			return;
		}
		// Если задан контекст безопасности TLS и рукопожатие ещё не завершено — ведём его базовой обработкой
		if(!this->proxied() && (this->_id.ctl > 0) && (this->_params.protocol != event::protocol_t::QUIC) &&
		   !this->_handshaked && ((this->_front == nullptr) || this->_retargeting)){
			// Передаём подключение базовому клиенту для запуска рукопожатия TLS
			client_t::connect(cid, ok);
			// Завершаем обработку до завершения рукопожатия
			return;
		}
		// Если выполняется переподключение к новому origin — сохраняем состояние запроса
		if(this->_retargeting && (this->_front != nullptr)){
			// Снимаем признак ожидания переподключения
			this->_retargeting = false;
			// Определяем согласованную версию HTTP нового соединения
			const proto::http::version_t version = this->negotiatedVersion();
			// Определяем версию HTTP текущего протокольного фронта
			const proto::http::version_t active = (
				(dynamic_cast <http2_t *> (this->_front.get()) != nullptr) ? proto::http::version_t::HTTP2 :
				((dynamic_cast <http3_t *> (this->_front.get()) != nullptr) ? proto::http::version_t::HTTP3 : proto::http::version_t::HTTP1_1)
			);
			// Если версия протокола не изменилась — переиспользуем текущий фронт
			if(active == version)
				// Готовим протокольный фронт к работе поверх нового соединения
				this->_front->reconnect();
			// Если протокол сменился — создаём новый фронт и переносим в него состояние запроса
			else {
				// Создаём протокольный фронт для согласованной версии HTTP
				unique_ptr <Front> front = this->buildFront(version);
				// Переносим состояния запросов прежнего фронта в новый
				front->adopt(*this->_front);
				// Заменяем протокольный фронт соединения
				this->_front = ::move(front);
			}
			// Начинаем обмен по протоколу фронта
			if(this->_front->start())
				// Возобновляем отложенное перенаправление
				this->_front->resume();
			// Если начать обмен не удалось
			else {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Failed to restart HTTP protocol front after reconnect (event %u)", __PRETTY_FUNCTION__, {cid, ok}, log::flag_t::WARNING, static_cast <uint32_t> (cid));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Failed to restart HTTP protocol front after reconnect (event %u)", log::flag_t::WARNING, static_cast <uint32_t> (cid));
				#endif
				// Завершаем отложенное перенаправление исходным ответом
				this->_front->retargetFailed();
			}
			// Завершаем обработку
			return;
		}
		// Создаём протокольный фронт для согласованной версии HTTP
		this->_front = this->buildFront(this->negotiatedVersion());
		// Начинаем обмен по протоколу фронта
		if(this->_front->start()){
			// Если функция обратного вызова установлена
			if(this->_callback.is("open"))
				// Уведомляем потребителя об открытии соединения
				this->_callback.call <void (const uint64_t)> ("open", 0);
		// Если начать обмен не удалось
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Failed to start HTTP protocol front for event %u", __PRETTY_FUNCTION__, {cid, ok}, log::flag_t::WARNING, static_cast <uint32_t> (cid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Failed to start HTTP protocol front for event %u", log::flag_t::WARNING, static_cast <uint32_t> (cid));
			#endif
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
void awh::client::Web::writable([[maybe_unused]] const event::id_t cid, const uint64_t sid) noexcept {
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
void awh::client::Web::state([[maybe_unused]] const event::id_t cid, const event::status_t status) noexcept {
	// Если соединение удалено
	if(status == event::status_t::DESTROYED){
		// При переподключении сохраняем фронт до завершения смены события
		if(this->_retargeting)
			// Выходим из обработки без сброса фронта
			return;
		// При обрыве соединения с незавершёнными запросами сообщаем потребителю об ошибке
		if((this->_front != nullptr) && this->_front->pending() && this->_callback.is("error"))
			// Уведомляем потребителя об обрыве соединения
			this->_callback.call <void (const uint16_t)> ("error", static_cast <uint16_t> (0));
		// Освобождаем протокольный фронт соединения
		this->_front.reset();
		// Сбрасываем признак завершённого рукопожатия TLS
		this->_handshaked = false;
	}
}
/**
 * @brief Метод обработки закрытия соединения QUIC
 *
 * @param cid   идентификатор события соединения
 * @param error код ошибки закрытия
 *
 */
void awh::client::Web::closed(const event::id_t cid, const proto::quic::error_t error) noexcept {
	// Если соединение закрыто с ошибкой - сообщаем об ошибке
	if(error != proto::quic::error_t::NO_ERROR){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("HTTP client connection %u closed with error %llu", __PRETTY_FUNCTION__, {cid, static_cast <uint16_t> (error)}, log::flag_t::WARNING, static_cast <uint32_t> (cid), static_cast <unsigned long long> (error));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем предупреждение в лог
			log::print("HTTP client connection %u closed with error %llu", log::flag_t::WARNING, static_cast <uint32_t> (cid), static_cast <unsigned long long> (error));
		#endif
		// Если обновление адреса назначения не выполняется и функция обратного вызова установлена
		if(!this->_retargeting && this->_callback.is("error"))
			// Уведомляем потребителя об ошибке закрытия соединения
			this->_callback.call <void (const uint16_t)> ("error", 0);
	}
	// Освобождаем протокольный фронт закрытого соединения
	this->_front.reset();
	// Сбрасываем признак завершённого рукопожатия TLS
	this->_handshaked = false;
}
/**
 * @brief Метод обработки ошибки транспортного клиента
 *
 * @param cid     идентификатор события соединения
 * @param error   код ошибки
 * @param message текст ошибки
 *
 */
void awh::client::Web::error(const event::id_t cid, const event::error_t error, const string & message) noexcept {
	/**
	 * Если включён режим отладки
	 */
	#if defined(DEBUG_MODE)
		// Записываем ошибку в лог
		log::debug("HTTP client transport error %u on event %u: %s", __PRETTY_FUNCTION__, {cid, static_cast <uint16_t> (error), message}, log::flag_t::WARNING, static_cast <uint16_t> (error), static_cast <uint32_t> (cid), message.c_str());
	/**
	 * Если режим отладки не включён
	 */
	#else
		// Записываем ошибку транспорта в лог
		log::print("HTTP client transport error %u on event %u: %s", log::flag_t::WARNING, static_cast <uint16_t> (error), static_cast <uint32_t> (cid), message.c_str());
	#endif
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
void awh::client::Web::read([[maybe_unused]] const event::id_t cid, const uint8_t * buffer, const size_t size) noexcept {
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
		// Иначе протокольный фронт не создан - сообщаем об ошибке
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("HTTP data received for event %u without protocol front (%llu bytes)", __PRETTY_FUNCTION__, {cid, buffer, size}, log::flag_t::WARNING, static_cast <uint32_t> (cid), static_cast <unsigned long long> (size));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем предупреждение в лог
				log::print("HTTP data received for event %u without protocol front (%llu bytes)", log::flag_t::WARNING, static_cast <uint32_t> (cid), static_cast <unsigned long long> (size));
			#endif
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
void awh::client::Web::available([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const event::status_t status, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если протокольный фронт создан — досылаем очередь отправки соединения
		if(this->_front != nullptr)
			// Досылаем накопленные октеты соединения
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
void awh::client::Web::stream([[maybe_unused]] const event::id_t cid, const uint64_t sid, const string & data, const bool fin) noexcept {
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
		// Иначе протокольный фронт не создан - сообщаем об ошибке
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("HTTP stream %llu data received for event %u without protocol front", __PRETTY_FUNCTION__, {cid, sid, data, fin}, log::flag_t::WARNING, static_cast <unsigned long long> (sid), static_cast <uint32_t> (cid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем предупреждение в лог
				log::print("HTTP stream %llu data received for event %u without protocol front", log::flag_t::WARNING, static_cast <unsigned long long> (sid), static_cast <uint32_t> (cid));
			#endif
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
	void awh::client::Web::message([[maybe_unused]] const event::id_t cid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t & info) noexcept {
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Если протокольный фронт создан и несёт HTTP/3 поверх SCTP
			if((this->_front != nullptr) && (dynamic_cast <http3_t *> (this->_front.get()) != nullptr)){
				// Если пришёл маркер завершения потока HTTP/3
				if(info.ppid == static_cast <uint32_t> (net::sctp::ppid_t::WEBRTC_BIN))
					// Завершаем поток протокольному фронту
					this->_front->stream(static_cast <uint64_t> (info.num), "", true);
				// Иначе передаём данные сообщения потока
				else {
					// Собираем октеты принятого сообщения потока
					const string message = (((data != nullptr) && (size > 0)) ? string(reinterpret_cast <const char *> (data), size) : "");
					// Передаём сообщение потока протокольному фронту
					this->_front->stream(static_cast <uint64_t> (info.num), message, (size == 0));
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
 * @param id    идентификатор TLS
 * @param state состояние TLS
 *
 */
void awh::client::Web::stateTLS(const tls::coder::id_t id, const tls::coder::state_t state) noexcept {
	// Если рукопожатие TLS завершилось ошибкой - сообщаем об ошибке
	if((state == tls::coder::state_t::FAILED) || (state == tls::coder::state_t::HANDSHAKE_FAILED)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("TLS state of HTTP client failed (state %u, context %llu)", __PRETTY_FUNCTION__, {id, static_cast <uint16_t> (state)}, log::flag_t::WARNING, static_cast <uint8_t> (state), static_cast <unsigned long long> (id));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("TLS state of HTTP client failed (state %u, context %llu)", log::flag_t::WARNING, static_cast <uint8_t> (state), static_cast <unsigned long long> (id));
		#endif
	}
	// Если рукопожатие TLS успешно завершено
	if(state == tls::coder::state_t::HANDSHAKED){
		// Запоминаем завершение рукопожатия TLS
		this->_handshaked = true;
		// Подключаемся к серверу штатным путём поверх готового TLS
		this->connect(static_cast <event::id_t> (this->_id.eid), true);
	// Иначе передаём состояние TLS базовому клиенту
	} else
		// Обрабатываем состояние TLS средствами базового фасада
		client_t::stateTLS(id, state);
}
/**
 * @brief Метод обработки события шифрования и дешифрования TLS
 *
 * @param id     идентификатор TLS
 * @param event  тип события TLS
 * @param buffer буфер данных события TLS
 * @param size   размер данных события TLS
 *
 */
void awh::client::Web::processTLS(const tls::coder::id_t id, const tls::coder::event_t event, const uint8_t * buffer, const size_t size) noexcept {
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
void awh::client::Web::stop() noexcept {
	// Если создан прокси-клиент — останавливаем его работу
	if(this->_proxy != nullptr)
		// Останавливаем работу прокси-клиента
		this->_proxy->stop();
	// Сбрасываем признак завершённого рукопожатия TLS
	this->_handshaked = false;
	// Сбрасываем признак ожидания переподключения
	this->_retargeting = false;
	// Останавливаем работу собственного события клиента
	client_t::stop();
}
/**
 * @brief Метод запуска работы клиента
 *
 */
void awh::client::Web::start() noexcept {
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
		// Запускаем прокси-клиент
		this->_proxy->start();
	// Иначе обмен ведёт собственный транспорт фасада
	} else {
		// Транспортным клиентом является сам фасад
		this->_transport = this;
		// Запускаем собственный транспорт фасада
		client_t::start();
	}
}
/**
 * @brief Метод установки логина пользователя для BASIC и DIGEST
 *
 * @param user логин пользователя
 *
 */
void awh::client::Web::user(string_view user) noexcept {
	// Запоминаем логин пользователя для BASIC и DIGEST
	this->_user = string(user);
}
/**
 * @brief Метод установки пароля пользователя для BASIC и DIGEST
 *
 * @param pass пароль пользователя
 *
 */
void awh::client::Web::pass(string_view pass) noexcept {
	// Запоминаем пароль пользователя для BASIC и DIGEST
	this->_pass = string(pass);
}
/**
 * @brief Метод установки метки подписи HMAC
 *
 * @param label метка подписи
 *
 */
void awh::client::Web::label(string_view label) noexcept {
	// Запоминаем метку подписи HMAC
	this->_label = string(label);
}
/**
 * @brief Метод установки токена доступа для BEARER
 *
 * @param token токен доступа
 *
 */
void awh::client::Web::token(string_view token) noexcept {
	// Запоминаем токен доступа для BEARER
	this->_token = string(token);
}
/**
 * @brief Метод установки секретного ключа подписи HMAC
 *
 * @param key секретный ключ подписи HMAC
 *
 */
void awh::client::Web::key(string_view key) noexcept {
	// Запоминаем секретный ключ подписи HMAC
	this->_key = string(key);
}
/**
 * @brief Метод установки идентификатора ключа подписи HMAC
 *
 * @param keyId идентификатор ключа подписи
 *
 */
void awh::client::Web::keyId(string_view keyId) noexcept {
	// Запоминаем идентификатор ключа подписи HMAC
	this->_keyId = string(keyId);
}
/**
 * @brief Метод подключения клиента через прокси-сервер
 *
 * @param settings настройки создаваемого прокси-клиента
 *
 */
void awh::client::Web::proxy(const proxy_t & settings) noexcept {
	// Запоминаем настройки создаваемого прокси-клиента
	this->_settings = settings;
}
/**
 * @brief Метод установки версии HTTP транспорта
 *
 * @param version версия HTTP (HTTP1_1, HTTP2 либо HTTP3)
 *
 */
void awh::client::Web::version(const proto::http::version_t version) noexcept {
	// Запоминаем версию HTTP транспорта фасада
	this->_version = version;
}
/**
 * @brief Метод установки функций обратного вызова
 *
 * @param callback функции обратного вызова
 *
 */
void awh::client::Web::callback(const callback_t & callback) noexcept {
	// Запоминаем функции обратного вызова потребителя
	this->_callback = callback;
}
/**
 * @brief Метод установки схемы HTTP-авторизации
 *
 * @param type схема авторизации (NONE отключает отправку учётных данных)
 * @param hash алгоритм хэширования для DIGEST и HMAC, задаётся обязательно
 *
 */
void awh::client::Web::scheme(const proto::http::auth_t::type_t type, const proto::http::auth_t::hash_t hash) noexcept {
	// Запоминаем алгоритм хэширования HTTP-авторизации
	this->_hash = hash;
	// Запоминаем схему HTTP-авторизации
	this->_scheme = type;
}
/**
 * @brief Метод установки предела автоматических перенаправлений
 *
 * @param limit предел перенаправлений на цепочку запроса (ноль отключает)
 *
 */
void awh::client::Web::redirects(const uint8_t limit) noexcept {
	// Запоминаем предел автоматических перенаправлений
	this->_redirects = limit;
}
/**
 * @brief Метод установки списка встроенных кодеков компрессии
 *
 * @param compressors список методов компрессии
 *
 */
void awh::client::Web::compressors(const vector <compressor::method_t> & compressors) noexcept {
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
void awh::client::Web::codec(const string_view encoding, compress_callback_t compress, decompress_callback_t decompress) noexcept {
	// Запоминаем произвольный кодек по имени кодирования
	this->_codecs[string(encoding)] = make_pair(::move(compress), ::move(decompress));
}
/**
 * @brief Метод наложения браузерного отпечатка TLS на соединение
 *
 * @param fid идентификатор шаблона отпечатка из склада
 * @return    признак применения шаблона
 *
 */
bool awh::client::Web::browser(const uint8_t fid) noexcept {
	// Без контекста безопасности TLS шаблон отпечатка применить нельзя
	if(this->_id.ctl <= 0){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Browser TLS fingerprint cannot be applied without TLS context", __PRETTY_FUNCTION__, {static_cast <uint16_t> (fid)}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Browser TLS fingerprint cannot be applied without TLS context", log::flag_t::WARNING);
		#endif
		// Выводим отказ применения шаблона
		return false;
	}
	// Налагаем браузерный отпечаток TLS на контекст клиента
	tls::coder::browser::set(this->_id.ctl, fid);
	// Выводим успешный результат применения шаблона
	return true;
}
/**
 * @brief Метод отправки PING
 *
 * @param token токен для сопоставления с ответом
 * @return      признак постановки PING к отправке
 *
 */
bool awh::client::Web::ping(const uint64_t token) noexcept {
	// Без активного протокольного фронта отправка PING невозможна
	if(this->_front == nullptr){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot send PING: no active HTTP connection", __PRETTY_FUNCTION__, {token}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot send PING: no active HTTP connection", log::flag_t::WARNING);
		#endif
		// Выводим отказ отправки
		return false;
	}
	// Отправляем PING активного протокольного фронта
	return this->_front->ping(token);
}
/**
 * @brief Метод завершения поточной отправки запроса
 *
 * @param rid идентификатор запроса
 * @return    результат завершения
 *
 */
bool awh::client::Web::sendEnd(const uint64_t rid) noexcept {
	// Без активного протокольного фронта завершение невозможно
	if(this->_front == nullptr){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot complete sending request ID=%llu: no active HTTP connection", __PRETTY_FUNCTION__, {rid}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot complete sending request ID=%llu: no active HTTP connection", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
		#endif
		// Выводим отказ завершения
		return false;
	}
	// Завершаем отправку запроса
	return this->_front->sendEnd(rid);
}
/**
 * @brief Метод назначения вытягивающего источника тела запроса
 *
 * @param rid    идентификатор запроса
 * @param source источник тела запроса
 * @return       результат назначения
 *
 */
bool awh::client::Web::dataSource(const uint64_t rid, const body_source_t & source) noexcept {
	// Без активного протокольного фронта назначение источника невозможно
	if(this->_front == nullptr){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot assign request body source: no active HTTP connection", __PRETTY_FUNCTION__, {rid}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot assign request body source: no active HTTP connection", log::flag_t::WARNING);
		#endif
		// Выводим отказ назначения
		return false;
	}
	// Назначаем вытягивающий источник тела запроса
	return this->_front->dataSource(rid, source);
}
/**
 * @brief Метод отправки трейлеров запроса
 *
 * @param rid      идентификатор запроса
 * @param trailers трейлеры запроса
 * @return         результат отправки
 *
 */
bool awh::client::Web::sendTrailers(const uint64_t rid, const proto::http::headers_t & trailers) noexcept {
	// Без активного протокольного фронта отправка трейлеров невозможна
	if(this->_front == nullptr){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot send request trailers: no active HTTP connection", __PRETTY_FUNCTION__, {rid}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot send request trailers: no active HTTP connection", log::flag_t::WARNING);
		#endif
		// Выводим отказ отправки
		return false;
	}
	// Отправляем трейлеры запроса
	return this->_front->sendTrailers(rid, trailers);
}
/**
 * @brief Метод отправки части тела запроса
 *
 * @param rid       идентификатор запроса
 * @param buffer    буфер части тела
 * @param size      размер части тела
 * @param endStream признак завершения запроса
 * @return          результат отправки
 *
 */
bool awh::client::Web::sendData(const uint64_t rid, const void * buffer, const size_t size, const bool endStream) noexcept {
	// Без активного протокольного фронта отправка данных невозможна
	if(this->_front == nullptr){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot send request body: no active HTTP connection", __PRETTY_FUNCTION__, {rid, buffer, size, endStream}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot send request body: no active HTTP connection", log::flag_t::WARNING);
		#endif
		// Выводим отказ отправки
		return false;
	}
	// Отправляем части тела запроса
	return this->_front->sendData(rid, buffer, size, endStream);
}
/**
 * @brief Метод начала поточной отправки запроса заголовками
 *
 * @param headers   заголовки запроса с провайдером request_t
 * @param endStream признак завершения запроса
 * @return          идентификатор запроса (ноль при отказе)
 *
 */
uint64_t awh::client::Web::sendHeaders(const proto::http::headers_t & headers, const bool endStream) noexcept {
	// Без активного протокольного фронта отправка запроса невозможна
	if(this->_front == nullptr){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot send HTTP request: no active connection", __PRETTY_FUNCTION__, {endStream}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot send HTTP request: no active connection", log::flag_t::WARNING);
		#endif
		// Выводим отказ отправки
		return 0;
	}
	// Отправляем заголовки запроса
	return this->_front->sendHeaders(headers, endStream);
}
/**
 * @brief Метод начала поточной отправки запроса заголовками по методу и адресу
 *
 * @param method    метод запроса
 * @param uri       адрес запроса
 * @param headers   заголовки запроса
 * @param endStream признак завершения запроса
 * @return          идентификатор запроса (ноль при отказе)
 *
 */
uint64_t awh::client::Web::sendHeaders(const proto::http::method_t method, const string & uri, const proto::http::headers_t & headers, const bool endStream) noexcept {
	// Копия заголовков для привязки провайдера запроса
	proto::http::headers_t copy(headers);
	// Версия HTTP провайдера запроса
	const proto::http::version_t version = this->negotiatedVersion();
	// Устанавливаем провайдер запроса из метода и адреса
	copy.provider(make_unique <proto::http::request_t> (version, method, uri));
	// Отправляем заголовки запроса с привязанным провайдером
	return this->sendHeaders(copy, endStream);
}
/**
 * @brief Метод отправки запроса фиксированным буфером
 *
 * @param headers заголовки запроса с провайдером request_t
 * @param buffer  буфер тела запроса
 * @param size    размер буфера тела запроса
 * @return        идентификатор запроса (ноль при отказе)
 *
 */
uint64_t awh::client::Web::send(const proto::http::headers_t & headers, const void * buffer, const size_t size) noexcept {
	// Без активного протокольного фронта отправка запроса невозможна
	if(this->_front == nullptr){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot send HTTP request: no active connection", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot send HTTP request: no active connection", log::flag_t::WARNING);
		#endif
		// Выводим отказ отправки
		return 0;
	}
	// Отправляем запрос фиксированным буфером
	return this->_front->send(headers, buffer, size);
}
/**
 * @brief Метод отправки запроса фиксированным буфером по методу и адресу
 *
 * @param method  метод запроса
 * @param uri     адрес запроса
 * @param headers заголовки запроса
 * @param buffer  буфер тела запроса
 * @param size    размер буфера тела запроса
 * @return        идентификатор запроса (ноль при отказе)
 *
 */
uint64_t awh::client::Web::send(const proto::http::method_t method, const string & uri, const proto::http::headers_t & headers, const void * buffer, const size_t size) noexcept {
	// Копия заголовков для привязки провайдера запроса
	proto::http::headers_t copy(headers);
	// Версия HTTP провайдера запроса
	const proto::http::version_t version = this->negotiatedVersion();
	// Устанавливаем провайдер запроса из метода и адреса
	copy.provider(make_unique <proto::http::request_t> (version, method, uri));
	// Отправляем запрос фиксированным буфером
	return this->send(copy, buffer, size);
}
/**
 * @brief Метод получения разобранного адреса запроса
 *
 * @param rid идентификатор запроса
 * @return    разобранный адрес запроса
 *
 */
awh::uri_t awh::client::Web::requestURI(const uint64_t rid) const noexcept {
	// Выводим адрес запроса активного фронта либо пустой адрес
	return ((this->_front != nullptr) ? this->_front->requestURI(rid) : uri_t());
}
/**
 * @brief Метод получения собранного тела ответа
 *
 * @param rid идентификатор запроса
 * @return    тело ответа либо nullptr
 *
 */
const vector <uint8_t> * awh::client::Web::body(const uint64_t rid) const noexcept {
	// Выводим тело ответа активного фронта либо nullptr
	return ((this->_front != nullptr) ? this->_front->body(rid) : nullptr);
}
/**
 * @brief Метод получения собранных заголовков ответа
 *
 * @param rid идентификатор запроса
 * @return    заголовки ответа либо nullptr
 *
 */
const awh::proto::http::headers_t * awh::client::Web::headers(const uint64_t rid) const noexcept {
	// Выводим заголовки ответа активного фронта либо nullptr
	return ((this->_front != nullptr) ? this->_front->headers(rid) : nullptr);
}
/**
 * @brief Метод получения собранных трейлеров ответа
 *
 * @param rid идентификатор запроса
 * @return    трейлеры ответа либо nullptr
 *
 */
const awh::proto::http::headers_t * awh::client::Web::trailers(const uint64_t rid) const noexcept {
	// Выводим трейлеры ответа активного фронта либо nullptr
	return ((this->_front != nullptr) ? this->_front->trailers(rid) : nullptr);
}
/**
 * @brief Метод получения провайдера ответа
 *
 * @param rid идентификатор запроса
 * @return    провайдер ответа либо nullptr
 *
 */
const awh::proto::http::provider_t * awh::client::Web::response(const uint64_t rid) const noexcept {
	// Выводим провайдер ответа активного фронта либо nullptr
	return ((this->_front != nullptr) ? this->_front->response(rid) : nullptr);
}
/**
 * @brief Метод закрытия соединения
 *
 * @param code   код закрытия
 * @param reason причина закрытия
 *
 */
void awh::client::Web::close(const uint64_t code, string_view reason) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если протокольный фронт создан — закрываем его соединение
		if(this->_front != nullptr)
			// Закрываем соединение протокольного фронта
			this->_front->close(code, reason);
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
 * @brief Конструктор класса сервера для работы с WEB (HTTP)
 *
 */
awh::client::Web::Web() noexcept :
 _handshaked(false), _retargeting(false), _redirects(15),
 _version(proto::http::version_t::HTTP1_1),
 _hash(proto::http::auth_t::hash_t::NONE),
 _scheme(proto::http::auth_t::type_t::NONE),
 _user{""}, _pass{""}, _token{""},
 _label{""}, _key{""}, _keyId{""}, _transport(this) {
	// Подписываемся на события PING соединения QUIC
	this->_unit->quic.on <void (const event::id_t, const uint64_t, const bool)> ("ping", [this](const event::id_t, const uint64_t token, const bool acked) noexcept {
		// Имя события проверки доступности
		const char * event = (acked ? "pong" : "ping");
		// Если функция обратного вызова установлена
		if(this->_callback.is(event))
			// Уведомляем потребителя о фрейме PING или PONG
			this->_callback.call <void (const uint64_t)> (event, token);
	}, _1, _2, _3);
	/**
	 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Подписываемся на приём сообщений SCTP вместе с метаданными потока
		this->_unit->client.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> ("message", static_cast <void (web_t::*)(const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> (&web_t::message), this, _1, _2, _3, _4);
	#endif
}
/**
 * @brief Конструктор с контекстом безопасности TLS
 *
 * @param ctl идентификатор шаблона контекста безопасности TLS
 *
 */
awh::client::Web::Web(const tls::coder::id_t ctl) noexcept :
 client_t(ctl),
 _handshaked(false), _retargeting(false), _redirects(15),
 _version(proto::http::version_t::HTTP1_1),
 _hash(proto::http::auth_t::hash_t::NONE),
 _scheme(proto::http::auth_t::type_t::NONE),
 _user{""}, _pass{""}, _token{""},
 _label{""}, _key{""}, _keyId{""}, _transport(this) {
	// Подписываемся на события PING соединения QUIC
	this->_unit->quic.on <void (const event::id_t, const uint64_t, const bool)> ("ping", [this](const event::id_t, const uint64_t token, const bool acked) noexcept {
		// Имя события проверки доступности
		const char * event = (acked ? "pong" : "ping");
		// Если функция обратного вызова установлена
		if(this->_callback.is(event))
			// Уведомляем потребителя о фрейме PING или PONG
			this->_callback.call <void (const uint64_t)> (event, token);
	}, _1, _2, _3);
	/**
	 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Подписываемся на приём сообщений SCTP вместе с метаданными потока
		this->_unit->client.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> ("message", static_cast <void (web_t::*)(const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> (&web_t::message), this, _1, _2, _3, _4);
	#endif
}
/**
 * @brief Конструктор с контекстом безопасности TLS и DNS-резолвером
 *
 * @param ctl идентификатор шаблона контекста безопасности TLS
 * @param dns объект DNS-резолвера
 *
 */
awh::client::Web::Web(const tls::coder::id_t ctl, unit::dns_t * dns) noexcept :
 client_t(ctl, dns),
 _handshaked(false), _retargeting(false), _redirects(15),
 _version(proto::http::version_t::HTTP1_1),
 _hash(proto::http::auth_t::hash_t::NONE),
 _scheme(proto::http::auth_t::type_t::NONE),
 _user{""}, _pass{""}, _token{""},
 _label{""}, _key{""}, _keyId{""}, _transport(this) {
	// Подписываемся на события PING соединения QUIC
	this->_unit->quic.on <void (const event::id_t, const uint64_t, const bool)> ("ping", [this](const event::id_t, const uint64_t token, const bool acked) noexcept {
		// Имя события проверки доступности
		const char * event = (acked ? "pong" : "ping");
		// Если функция обратного вызова установлена
		if(this->_callback.is(event))
			// Уведомляем потребителя о фрейме PING или PONG
			this->_callback.call <void (const uint64_t)> (event, token);
	}, _1, _2, _3);
	/**
	 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Подписываемся на приём сообщений SCTP вместе с метаданными потока
		this->_unit->client.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> ("message", static_cast <void (web_t::*)(const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> (&web_t::message), this, _1, _2, _3, _4);
	#endif
}
/**
 * @brief Деструктор класса сервера для работы с WEB (HTTP)
 *
 */
awh::client::Web::~Web() noexcept = default;

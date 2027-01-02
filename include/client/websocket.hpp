/**
 * @file websocket.hpp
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
 * \~russian
 * @brief Заголовочный файл клиентского фасада протокола WebSocket — класс Websocket, выполняющий
 *        рукопожатие и обмен кадрами RFC 6455 поверх HTTP/1.1, HTTP/2, HTTP/3 и SCTP
 *
 * \~english
 * @brief Header file of the client facade of the WebSocket protocol — the Websocket class, which performs
 *        the handshake and the exchange of the frames of RFC 6455 over HTTP/1.1, HTTP/2, HTTP/3 and SCTP
 *
 * \~
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Защита от повторного включения заголовка
 */
#pragma once

/**
 * Стандартные заголовочные файлы
 */
#include <string>
#include <vector>
#include <memory>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "client.hpp"
#include "../unit/timer.hpp"
#include "../proto/http/http.hpp"
#include "../proto/http/headers.hpp"

/**
 * Подключаем заголовочный файл модуля
 */
#include "../proto/websocket/client.hpp"
#include "../proto/http/auth/auth.hpp"

/**
 * \~russian
 * @brief Основное пространство имён
 *
 * \~english
 * @brief Main namespace
 *
 * \~
 */
namespace awh {
	/**
	 * Используем стандартное пространство имён
	 */
	using namespace std;

	/**
	 * \~russian
	 * @brief Пространство имён клиентских фасадов
	 *
	 * \~english
	 * @brief Namespace of the client facades
	 *
	 * \~
	 */
	namespace client {
		/**
		 * \~russian
		 * @brief Класс клиента для работы с протоколом WebSocket
		 *
		 * @details Транспорт задаётся версией HTTP: HTTP/1.1 поверх TCP с переключением Upgrade,
		 *          HTTP/2 и HTTP/3 расширенным CONNECT поверх мультиплексированных потоков,
		 *          а также SCTP, где кадры RFC 6455 идут напрямую без рукопожатия HTTP.
		 *          Протокольные фронты скрыты в приватных вложенных классах модуля.
		 *
		 * \~english
		 * @brief Client class for working with the WebSocket protocol
		 *
		 * @details The transport is set by the HTTP version: HTTP/1.1 over TCP with the Upgrade
		 *          switching, HTTP/2 and HTTP/3 by the extended CONNECT over multiplexed streams,
		 *          and also SCTP, where the frames of RFC 6455 go directly without the HTTP handshake.
		 *          The protocol fronts are hidden in the private nested classes of the module.
		 *
		 * \~
		 */
		typedef class __AWH_SHARED_EXPORT__ Websocket : public client_t {
			private:
				/**
				 * \~russian
				 * @brief Базовый протокольный фронт клиента
				 *
				 * \~english
				 * @brief Base protocol front of the client
				 *
				 * \~
				 */
				class Front;
				/**
				 * \~russian
				 * @brief Протокольный фронт клиента HTTP/1.1
				 *
				 * \~english
				 * @brief Protocol front of the HTTP/1.1 client
				 *
				 * \~
				 */
				class Http1;
				/**
				 * \~russian
				 * @brief Протокольный фронт клиента HTTP/2
				 *
				 * \~english
				 * @brief Protocol front of the HTTP/2 client
				 *
				 * \~
				 */
				class Http2;
				/**
				 * \~russian
				 * @brief Протокольный фронт клиента HTTP/3
				 *
				 * \~english
				 * @brief Protocol front of the HTTP/3 client
				 *
				 * \~
				 */
				class Http3;
			public:
				/**
				 * \~russian
				 * @brief Класс настроек прокси-клиента, создаваемого фасадом динамически
				 *
				 * @details Прокси-клиент создаётся при запуске только когда прокси задан потребителем,
				 *          и подставляется вместо собственного транспорта фасада: обмен ведётся через него.
				 *
				 * \~english
				 * @brief A proxy client settings class, created dynamically by the facade
				 *
				 * @details The proxy client is created at the start only when the proxy is set by the consumer,
				 *          and is substituted for the own transport of the facade: the exchange goes through it.
				 *
				 * \~
				 */
				typedef class __AWH_SHARED_EXPORT__ Proxy {
					public:
						/**
						 * \~russian
						 * @brief Структура транспорта
						 *
						 * \~english
						 * @brief Transport structure
						 *
						 * \~
						 */
						typedef struct __AWH_SHARED_EXPORT__ Transport {
							// Тип сокета транспорта
							event::type_t socket;
							// Протокол транспорта
							event::protocol_t protocol;
							/**
							 * \~russian
							 * @brief Конструктор структуры транспорта
							 *
							 * \~english
							 * @brief Constructor of the structure
							 *
							 * \~
							 */
							explicit Transport() noexcept;
						} transport_t;
					public:
						/**
						 * \~russian
						 * @brief Вид создаваемого прокси-клиента
						 *
						 * \~english
						 * @brief Type of proxy client being created
						 *
						 * \~
						 */
						enum class type_t : uint8_t {
							NONE   = 0x00, // Тип прокси-клиента не задан
							HTTP   = 0x01, // Тип прокси-клиента соответствует HTTP
							SOCKS5 = 0x02  // Тип прокси-клиента соответствует Socks5
						};
					public:
						// Порт прокси-сервера
						uint16_t port;
					public:
						// Вид создаваемого прокси-клиента
						type_t type;
					public:
						// Адрес прокси-сервера
						string host;
						// Логин авторизации на прокси-сервере
						string user;
						// Пароль авторизации на прокси-сервере
						string pass;
						// Токен доступа BEARER авторизации на прокси-сервере
						string token;
					public:
						// Транспорт целевого хоста туннеля
						transport_t target;
						// Транспорт обмена с прокси-сервером
						transport_t exchange;
					public:
						// Контекст безопасности TLS обмена с прокси-сервером
						tls::coder::id_t ctl;
					public:
						// Версия HTTP обмена с прокси-сервером
						proto::http::version_t version;
						// Алгоритм хэширования авторизации на HTTP-прокси
						proto::http::auth_t::hash_t hash;
						// Схема авторизации на HTTP-прокси
						proto::http::auth_t::type_t scheme;
					public:
						/**
						 * \~russian
						 * @brief Конструктор класса настроек прокси-клиента, создаваемого фасадом динамически
						 *
						 * \~english
						 * @brief Constructor of the class
						 *
						 * \~
						 */
						explicit Proxy() noexcept;
				} proxy_t;
			private:
				/**
				 * \~russian
				 * @brief Структура состояния сессии WebSocket клиента
				 *
				 * @details Соединение HTTP/1.1 и SCTP несёт одну сессию, мультиплексированный
				 *          поток HTTP/2 и HTTP/3 — отдельную сессию со своим контекстом кодека.
				 *
				 * \~english
				 * @brief Structure of the state of a client WebSocket session
				 *
				 * @details An HTTP/1.1 and SCTP connection carries one session, a multiplexed
				 *          HTTP/2 and HTTP/3 stream carries a separate session with its own
				 *          context of the codec.
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Peer {
					// Признак отложенного завершения потока HTTP/3 до опустошения проводного буфера
					bool wirefin;
					// Признак выполненного переключения протокола
					bool upgraded;
					// Счётчик повторных отправок запроса после вызова авторизации
					uint8_t challenged;
					// Время последнего отправленного пинга в миллисекундах
					uint64_t sendPing;
					// Время последнего подтверждённого ответа на пинг в миллисекундах
					uint64_t respPong;
					// Токен последнего отправленного пинга
					uint64_t pingToken;
					// Проводный буфер потока HTTP/3: кадры DATA, не принятые транспортом QUIC
					vector <uint8_t> wire;
					// Очередь кадров WebSocket, не принятых парсером HTTP/2 и HTTP/3
					vector <uint8_t> outbox;
					// Очередь октетов кадров, не принятых транспортом соединения
					vector <uint8_t> outgoing;
					// Заголовки ответа сервера на запрос переключения протокола
					proto::http::headers_t fields;
					// Авторизация HTTP-переключения протокола
					proto::http::auth_t authorization;
					// Контекст разбора кадров кодека
					proto::websocket_t::ctx_t ctx;
					// Кодек кадров WebSocket клиентской стороны
					proto::websocket::client_t codec;
					// Параметры рукопожатия запроса и ответа
					proto::websocket_t::handshake_t handshake;
					/**
					 * \~russian
					 * @brief Конструктор структуры состояния сессии WebSocket клиента
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit Peer() noexcept;
				} peer_t;
			private:
				// Признак активного таймера пингов
				bool _pingTimer;
				// Признак завершённого рукопожатия TLS
				bool _handshaked;
				// Признак готовности к расширению permessage-deflate (RFC 7692)
				bool _permessage;
				// Признак выбора подпротокола по порядку предложения клиента
				bool _clientFirst;
			private:
				// Объект таймера пингов
				unit::timer_t _timer;
			private:
				// Время ожидания ответа на пинг в миллисекундах (ноль отключает проверку)
				uint32_t _waitPong;
				// Интервал отправки пингов в миллисекундах (ноль отключает)
				uint32_t _pingInterval;
			private:
				// Предельный размер сообщения (0 — предел не задан)
				size_t _maxMessage;
				// Количество повторов запроса после вызова авторизации
				uint8_t _authAttempts;
			private:
				// Объект криптографии для выработки ключа запроса
				crypto_t _crypto;
				// Настройки прокси-клиента, создаваемого фасадом динамически
				proxy_t _settings;
			private:
				// Версия HTTP транспорта фасада
				proto::http::version_t _version;
				// Дополнительные заголовки запроса переключения протокола
				proto::http::headers_t _headers;
			private:
				// Алгоритм хэширования HTTP-авторизации
				proto::http::auth_t::hash_t _hash;
				// Схема HTTP-авторизации переключения протокола
				proto::http::auth_t::type_t _scheme;
			private:
				// Параметры направления кодирования permessage-deflate (RFC 7692)
				proto::websocket_t::direction_t _encode;
				// Параметры направления декодирования permessage-deflate (RFC 7692)
				proto::websocket_t::direction_t _decode;
			private:
				// Секретный ключ подписи для HMAC
				string _key;
				// Идентификатор ключа подписи для HMAC
				string _keyId;
			private:
				// Путь цели запроса переключения протокола
				string _path;
				// Логин пользователя для BASIC и DIGEST
				string _user;
				// Пароль пользователя для BASIC и DIGEST
				string _pass;
				// Токен доступа для BEARER
				string _token;
				// Метка подписи HMAC
				string _label;
				// Источник запроса переключения протокола
				string _origin;
			private:
				// Список предлагаемых серверу подпротоколов
				vector <string> _subprotocols;
			private:
				// Протокольный фронт активного соединения
				unique_ptr <Front> _front;
				// Динамически созданный прокси-клиент
				unique_ptr <client_t> _proxy;
				// Резолвер доменных имён, созданный фасадом для прокси-клиента
				unique_ptr <unit::dns_t> _proxyDns;
			private:
				// Транспортный клиент, через который ведётся обмен
				client_t * _transport;
			private:
				/**
				 * \~russian
				 * @brief Метод настройки таймера пингов
				 *
				 * \~english
				 * @brief Method of the configuring of the ping timer
				 *
				 * \~
				 */
				void timers() noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки срабатывания таймера пингов
				 *
				 * \~english
				 * @brief Method of the processing of the firing of the ping timer
				 *
				 * \~
				 */
				void pinging() noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод динамического создания прокси-клиента
				 *
				 * @return результат создания прокси-клиента
				 *
				 * \~english
				 * @brief Method of the dynamic creation of the proxy client
				 *
				 * @return result of the creation of the proxy client
				 *
				 * \~
				 */
				bool create() noexcept;
				/**
				 * \~russian
				 * @brief Метод проверки подстановки прокси-клиента вместо собственного транспорта
				 *
				 * @return признак ведения обмена через прокси-клиент
				 *
				 * \~english
				 * @brief Method of checking the substitution of the proxy client for the own transport
				 *
				 * @return sign of driving the exchange through the proxy client
				 *
				 * \~
				 */
				bool proxied() const noexcept;
				/**
				 * \~russian
				 * @brief Метод проверки потокового режима туннеля прокси-клиента
				 *
				 * @details Потоковый режим сохраняет границы сообщений и номера потоков целевого
				 *          хоста: туннель переносит записи, а не поток байтов.
				 *
				 * @return признак потокового режима туннеля
				 *
				 * \~english
				 * @brief Method of checking the stream mode of the tunnel of the proxy client
				 *
				 * @details The stream mode preserves the message boundaries and the stream numbers of
				 *          the target host: the tunnel carries records, not a byte stream.
				 *
				 * @return sign of the stream mode of the tunnel
				 *
				 * \~
				 */
				bool tunnelStreams() const noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод подписки на отклики прокси-клиента
				 *
				 * \~english
				 * @brief Method of subscribing to the callbacks of the proxy client
				 *
				 * \~
				 */
				void subscribe() noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки результата установки туннеля прокси-клиента
				 *
				 * @param ok результат установки туннеля
				 *
				 * \~english
				 * @brief Method of the processing of the result of the tunnel establishment of the proxy client
				 *
				 * @param ok result of the tunnel establishment
				 *
				 * \~
				 */
				void proxyConnected(const bool ok) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки октетов туннеля прокси-клиента
				 *
				 * @param buffer буфер октетов туннеля
				 * @param size   размер буфера октетов туннеля
				 *
				 * \~english
				 * @brief Method of the processing of the octets of the tunnel of the proxy client
				 *
				 * @param buffer buffer of the octets of the tunnel
				 * @param size   size of the buffer of the octets of the tunnel
				 *
				 * \~
				 */
				void proxyOctets(const uint8_t * buffer, const size_t size) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод получения типа сокета транспортного клиента
				 *
				 * @return тип сокета транспортного клиента
				 *
				 * \~english
				 * @brief Method of getting the socket type of the transport client
				 *
				 * @return socket type of the transport client
				 *
				 * \~
				 */
				event::type_t transportType() const noexcept;
				/**
				 * \~russian
				 * @brief Метод получения протокола транспортного клиента
				 *
				 * @return протокол транспортного клиента
				 *
				 * \~english
				 * @brief Method of getting the protocol of the transport client
				 *
				 * @return protocol of the transport client
				 *
				 * \~
				 */
				event::protocol_t transportProtocol() const noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод отправки октетов транспортному клиенту
				 *
				 * @param buffer буфер отправляемых октетов
				 * @param size   размер буфера отправляемых октетов
				 * @return       количество октетов, принятых транспортным клиентом
				 *
				 * \~english
				 * @brief Method of sending the octets to the transport client
				 *
				 * @param buffer buffer of the sent octets
				 * @param size   size of the buffer of the sent octets
				 * @return       number of the octets accepted by the transport client
				 *
				 * \~
				 */
				size_t transportSend(const void * buffer, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки октетов потока транспортному клиенту
				 *
				 * @param sid    идентификатор потока
				 * @param buffer буфер отправляемых октетов
				 * @param size   размер буфера отправляемых октетов
				 * @param fin    признак завершения потока
				 * @return       количество октетов, принятых транспортным клиентом
				 *
				 * \~english
				 * @brief Method of sending the octets of a stream to the transport client
				 *
				 * @param sid    identifier of the stream
				 * @param buffer buffer of the sent octets
				 * @param size   size of the buffer of the sent octets
				 * @param fin    sign of the completion of the stream
				 * @return       number of the octets accepted by the transport client
				 *
				 * \~
				 */
				size_t transportSend(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки изменения статуса события клиента
				 *
				 * @param index  индекс события клиента
				 * @param status статус состояния
				 *
				 * \~english
				 * @brief Method of the processing of the changing of the status of the client event
				 *
				 * @param index  index of the event of the client
				 * @param status status of the state
				 *
				 * \~
				 */
				void status(const uint8_t index, const event::status_t status) noexcept override;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки подключения к серверу
				 *
				 * @param cid идентификатор события соединения
				 * @param ok  результат подключения
				 *
				 * \~english
				 * @brief Method of the processing of the connecting to the server
				 *
				 * @param cid identifier of the event of the connection
				 * @param ok  result of the connecting
				 *
				 * \~
				 */
				void connect(const event::id_t cid, const bool ok) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки готовности потока QUIC к отправке
				 *
				 * @param cid идентификатор события соединения
				 * @param sid идентификатор потока QUIC
				 *
				 * \~english
				 * @brief Method of the processing of the readiness of a QUIC stream for sending
				 *
				 * @param cid identifier of the event of the connection
				 * @param sid identifier of the QUIC stream
				 *
				 * \~
				 */
				void writable(const event::id_t cid, const uint64_t sid) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки изменения состояния соединения
				 *
				 * @param cid    идентификатор события соединения
				 * @param status статус состояния
				 *
				 * \~english
				 * @brief Method of the processing of the changing of the state of a connection
				 *
				 * @param cid    identifier of the event of the connection
				 * @param status status of the state
				 *
				 * \~
				 */
				void state(const event::id_t cid, const event::status_t status) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки закрытия соединения QUIC
				 *
				 * @param cid   идентификатор события соединения
				 * @param error код ошибки закрытия
				 *
				 * \~english
				 * @brief Method of the processing of the closing of a QUIC connection
				 *
				 * @param cid   identifier of the event of the connection
				 * @param error code of the error of the closing
				 *
				 * \~
				 */
				void closed(const event::id_t cid, const proto::quic::error_t error) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки ошибки транспортного клиента
				 *
				 * @param cid     идентификатор события соединения
				 * @param error   код ошибки
				 * @param message текст ошибки
				 *
				 * \~english
				 * @brief Method of the processing of the error of the transport client
				 *
				 * @param cid     identifier of the event of the connection
				 * @param error   code of the error
				 * @param message text of the error
				 *
				 * \~
				 */
				void error(const event::id_t cid, const event::error_t error, const string & message) noexcept override;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки получения данных
				 *
				 * @param cid    идентификатор события соединения
				 * @param buffer буфер входящих данных
				 * @param size   размер буфера входящих данных
				 *
				 * \~english
				 * @brief Method of the processing of the receiving of data
				 *
				 * @param cid    identifier of the event of the connection
				 * @param buffer buffer of the incoming data
				 * @param size   size of the buffer of the incoming data
				 *
				 * \~
				 */
				void read(const event::id_t cid, const uint8_t * buffer, const size_t size) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки освобождения очереди отправки соединения
				 *
				 * @param cid    идентификатор события соединения
				 * @param status статус события соединения
				 * @param size   объём освободившейся очереди отправки
				 *
				 * \~english
				 * @brief Method of the processing of the freeing of the connection send queue
				 *
				 * @param cid    identifier of the event of the connection
				 * @param status status of the event of the connection
				 * @param size   size of the freed send queue
				 *
				 * \~
				 */
				void available(const event::id_t cid, const event::status_t status, const size_t size) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки данных потока QUIC
				 *
				 * @param cid  идентификатор события соединения
				 * @param sid  идентификатор потока QUIC
				 * @param data данные потока
				 * @param fin  признак завершения потока
				 *
				 * \~english
				 * @brief Method of the processing of the data of a QUIC stream
				 *
				 * @param cid  identifier of the event of the connection
				 * @param sid  identifier of the QUIC stream
				 * @param data data of the stream
				 * @param fin  sign of the completion of the stream
				 *
				 * \~
				 */
				void stream(const event::id_t cid, const uint64_t sid, const string & data, const bool fin) noexcept override;
				/**
				 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
				 */
				#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun) || defined(DOXYGEN)
					/**
					 * \~russian
					 * @brief Открываем базовую перегрузку сообщения, чтобы своя её не прятала
					 *
					 * \~english
					 * @brief Expose the base message overload so that a custom one doesn't hide it
					 *
					 * \~
					 */
					using client_t::message;
					/**
					 * \~russian
					 * @brief Метод обработки сообщения SCTP вместе с метаданными потока
					 *
					 * @param cid  идентификатор события соединения
					 * @param data данные принятого сообщения SCTP
					 * @param size размер данных принятого сообщения SCTP
					 * @param info метаданные принятого сообщения SCTP
					 *
					 * \~english
					 * @brief Method of the processing of an SCTP message together with the stream metadata
					 *
					 * @param cid  identifier of the event of the connection
					 * @param data data of the received SCTP message
					 * @param size size of the data of the received SCTP message
					 * @param info metadata of the received SCTP message
					 *
					 * \~
					 */
					void message(const event::id_t cid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t & info) noexcept;
				#endif
			private:
				/**
				 * \~russian
				 * @brief Метод обработки изменения состояния TLS
				 *
				 * @details По завершении рукопожатия создаёт протокольный фронт
				 *          соединения и начинает обмен, как обычный connect без TLS.
				 *
				 * @param id    идентификатор TLS
				 * @param state состояние TLS
				 *
				 * \~english
				 * @brief Method of the processing of the TLS state change
				 *
				 * @details After the handshake completion it creates the protocol front
				 *          of the connection and starts the exchange, like a plain connect without TLS.
				 *
				 * @param id    TLS identifier
				 * @param state TLS state
				 *
				 * \~
				 */
				void stateTLS(const tls::coder::id_t id, const tls::coder::state_t state) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки события шифрования и дешифрования TLS
				 *
				 * \~english
				 * @brief Method of the processing of the TLS encryption and decryption event
				 *
				 * \~
				 */
				void processTLS(const tls::coder::id_t id, const tls::coder::event_t event, const uint8_t * buffer, const size_t size) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод остановки работы клиента
				 *
				 * \~english
				 * @brief Method of stopping the client operation
				 *
				 * \~
				 */
				void stop() noexcept override;
				/**
				 * \~russian
				 * @brief Метод запуска работы клиента
				 *
				 * \~english
				 * @brief Method of starting the client operation
				 *
				 * \~
				 */
				void start() noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод установки секретного ключа подписи HMAC
				 *
				 * @param key секретный ключ подписи
				 *
				 * \~english
				 * @brief Method of setting the HMAC signing secret key
				 *
				 * @param key signing secret key
				 *
				 * \~
				 */
				void key(string_view key) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки идентификатора ключа подписи HMAC
				 *
				 * @param keyId идентификатор ключа подписи
				 *
				 * \~english
				 * @brief Method of setting the HMAC signing key identifier
				 *
				 * @param keyId signing key identifier
				 *
				 * \~
				 */
				void keyId(string_view keyId) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки логина пользователя для BASIC и DIGEST
				 *
				 * @param user логин пользователя
				 *
				 * \~english
				 * @brief Method of setting the user login for BASIC and DIGEST
				 *
				 * @param user user login
				 *
				 * \~
				 */
				void user(string_view user) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки пароля пользователя для BASIC и DIGEST
				 *
				 * @param pass пароль пользователя
				 *
				 * \~english
				 * @brief Method of setting the user password for BASIC and DIGEST
				 *
				 * @param pass user password
				 *
				 * \~
				 */
				void pass(string_view pass) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки метки подписи HMAC
				 *
				 * @param label метка подписи
				 *
				 * \~english
				 * @brief Method of setting the HMAC signature label
				 *
				 * @param label signature label
				 *
				 * \~
				 */
				void label(string_view label) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки токена доступа для BEARER
				 *
				 * @param token токен доступа
				 *
				 * \~english
				 * @brief Method of setting the access token for BEARER
				 *
				 * @param token access token
				 *
				 * \~
				 */
				void token(string_view token) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод подключения клиента через прокси-сервер
				 *
				 * @details Прокси-клиент создаётся фасадом динамически при запуске и подставляется
				 *          вместо собственного транспорта фасада: рукопожатие и кадры WebSocket идут
				 *          через его туннель, шифрование к целевому хосту ведёт он сам.
				 *
				 * @param settings настройки создаваемого прокси-клиента
				 *
				 * \~english
				 * @brief Method of connecting the client through a proxy server
				 *
				 * @details The proxy client is created by the facade dynamically at the start and is
				 *          substituted for the own transport of the facade: the handshake and the WebSocket
				 *          frames go through its tunnel, the encryption to the target host is driven by it.
				 *
				 * @param settings settings of the created proxy client
				 *
				 * \~
				 */
				void proxy(const proxy_t & settings) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки пути цели запроса
				 *
				 * @param path путь цели запроса переключения протокола
				 *
				 * \~english
				 * @brief Method of setting the path of the target of the request
				 *
				 * @param path path of the target of the request of the switching of the protocol
				 *
				 * \~
				 */
				void path(string_view path) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки источника запроса
				 *
				 * @param origin значение заголовка Origin запроса переключения протокола
				 *
				 * \~english
				 * @brief Method of setting the origin of the request
				 *
				 * @param origin value of the Origin header of the request of the switching of the protocol
				 *
				 * \~
				 */
				void origin(string_view origin) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки версии HTTP транспорта
				 *
				 * @param version версия HTTP (HTTP1_1, HTTP2 либо HTTP3)
				 *
				 * \~english
				 * @brief Method of setting the version of the HTTP transport
				 *
				 * @param version version of HTTP (HTTP1_1, HTTP2 or HTTP3)
				 *
				 * \~
				 */
				void version(const proto::http::version_t version) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки функций обратного вызова
				 *
				 * @param callback функции обратного вызова
				 *
				 * \~english
				 * @brief Method of setting the callback functions
				 *
				 * @param callback callback functions
				 *
				 * \~
				 */
				void callback(const callback_t & callback) noexcept override;
				/**
				 * \~russian
				 * @brief Метод установки предлагаемых подпротоколов
				 *
				 * @param subprotocols список предлагаемых подпротоколов
				 *
				 * \~english
				 * @brief Method of setting the offered subprotocols
				 *
				 * @param subprotocols list of the offered subprotocols
				 *
				 * \~
				 */
				void subprotocols(const vector <string> & subprotocols) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки дополнительного заголовка запроса переключения протокола
				 *
				 * @param name  название заголовка
				 * @param value значение заголовка
				 *
				 * \~english
				 * @brief Method of setting an additional header of the protocol switching request
				 *
				 * @param name  name of the header
				 * @param value value of the header
				 *
				 * \~
				 */
				void header(string_view name, string_view value) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки дополнительных заголовков запроса переключения протокола
				 *
				 * @details Заголовки добавляются в запрос рукопожатия всех HTTP-транспортов.
				 *          Заданные приложением значения перекрывают стандартные (User-Agent),
				 *          а служебные поля рукопожатия (Host, Upgrade, Connection, Sec-WebSocket-*)
				 *          и псевдозаголовки HTTP/2 и HTTP/3 остаются под управлением фасада.
				 *
				 * @param headers дополнительные заголовки запроса
				 *
				 * \~english
				 * @brief Method of setting the additional headers of the protocol switching request
				 *
				 * @details The headers are added to the handshake request of all HTTP transports.
				 *          The values set by the application override the standard ones (User-Agent),
				 *          while the service fields of the handshake (Host, Upgrade, Connection,
				 *          Sec-WebSocket-*) and the pseudo headers of HTTP/2 and HTTP/3 remain
				 *          under the control of the facade.
				 *
				 * @param headers additional request headers
				 *
				 * \~
				 */
				void headers(const proto::http::headers_t & headers) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод включения расширения permessage-deflate (RFC 7692)
				 *
				 * @param enabled признак включения расширения
				 *
				 * \~english
				 * @brief Method of enabling the permessage-deflate extension (RFC 7692)
				 *
				 * @param enabled sign of enabling the extension
				 *
				 * \~
				 */
				void permessageDeflate(const bool enabled = true) noexcept;
				/**
				 * \~russian
				 * @brief Метод включения направления permessage-deflate (RFC 7692)
				 *
				 * @param event   направление обработки данных
				 * @param enabled признак включения сжатия направления
				 *
				 * \~english
				 * @brief Method of enabling a direction of permessage-deflate (RFC 7692)
				 *
				 * @param event   direction of the data processing
				 * @param enabled sign of enabling the compression of the direction
				 *
				 * \~
				 */
				void permessageDeflate(const compressor::event_t event, const bool enabled) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки переиспользования контекста направления (RFC 7692)
				 *
				 * @param event    направление обработки данных
				 * @param takeover признак переиспользования контекста направления
				 *
				 * \~english
				 * @brief Method of setting the context reuse of the direction (RFC 7692)
				 *
				 * @param event    direction of the data processing
				 * @param takeover sign of the context reuse of the direction
				 *
				 * \~
				 */
				void takeover(const compressor::event_t event, const bool takeover) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки поддержки окна направления в предложении (RFC 7692)
				 *
				 * @param event   направление обработки данных
				 * @param offered признак поддержки параметра max_window_bits направления в предложении
				 *
				 * \~english
				 * @brief Method of setting the window support of the direction in the offer (RFC 7692)
				 *
				 * @param event   direction of the data processing
				 * @param offered sign of supporting max_window_bits of the direction in the offer
				 *
				 * \~
				 */
				void offerWindow(const compressor::event_t event, const bool offered) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки окна направления permessage-deflate (RFC 7692)
				 *
				 * @param event      направление обработки данных
				 * @param windowBits размер окна направления (0 — умолчание)
				 *
				 * \~english
				 * @brief Method of setting the window of the direction of permessage-deflate (RFC 7692)
				 *
				 * @param event      direction of the data processing
				 * @param windowBits size of the window of the direction (0 — default)
				 *
				 * \~
				 */
				void windowBits(const compressor::event_t event, const uint16_t windowBits) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки предельного размера сообщения
				 *
				 * @param size предельный размер сообщения в октетах (0 — предел не задан)
				 *
				 * \~english
				 * @brief Method of setting the limit of the size of a message
				 *
				 * @param size limit of the size of a message in octets (0 — the limit is not set)
				 *
				 * \~
				 */
				void maxMessage(const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки количества повторов запроса после вызова авторизации
				 *
				 * @param attempts количество повторов запроса после вызова авторизации
				 *
				 * \~english
				 * @brief Method of setting the count of the retries of the request after the authorization challenge
				 *
				 * @param attempts count of the retries of the request after the authorization challenge
				 *
				 * \~
				 */
				void authAttempts(const uint8_t attempts) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки порядка выбора подпротокола
				 *
				 * @param enabled признак выбора по порядку предложения клиента
				 *
				 * \~english
				 * @brief Method of setting the order of the subprotocol selection
				 *
				 * @param enabled sign of the selection by the order of the client offer
				 *
				 * \~
				 */
				void subprotocolClientFirst(const bool enabled) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки схемы HTTP-авторизации переключения протокола
				 *
				 * @param type схема авторизации (NONE отключает отправку учётных данных)
				 * @param hash алгоритм хэширования для DIGEST и HMAC, задаётся обязательно
				 *
				 * \~english
				 * @brief Method of setting the HTTP authorization scheme of the protocol switching
				 *
				 * @param type authorization scheme (NONE disables sending the credentials)
				 * @param hash hashing algorithm for DIGEST and HMAC, set obligatorily
				 *
				 * \~
				 */
				void scheme(const proto::http::auth_t::type_t type, const proto::http::auth_t::hash_t hash = proto::http::auth_t::hash_t::NONE) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки времени ожидания ответа на пинг
				 *
				 * @param sec время ожидания ответа в секундах (ноль отключает проверку)
				 *
				 * \~english
				 * @brief Method of setting the time of waiting for a response to a ping
				 *
				 * @param sec time of waiting for a response in seconds (zero disables the check)
				 *
				 * \~
				 */
				void waitPong(const uint16_t sec) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки интервала отправки пингов
				 *
				 * @param sec интервал времени выполнения пингов в секундах (ноль отключает)
				 *
				 * \~english
				 * @brief Method of setting the interval of the sending of pings
				 *
				 * @param sec interval of the performance of pings in seconds (zero disables)
				 *
				 * \~
				 */
				void pingInterval(const uint16_t sec) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки кадра PING проверки доступности сервера
				 *
				 * @param buffer буфер полезной нагрузки кадра
				 * @param size   размер буфера полезной нагрузки кадра
				 * @return       результат отправки кадра
				 *
				 * \~english
				 * @brief Method of sending a PING frame of the checking of the availability of the server
				 *
				 * @param buffer buffer of the payload of the frame
				 * @param size   size of the buffer of the payload of the frame
				 * @return       result of the sending of the frame
				 *
				 * \~
				 */
				bool ping(const void * buffer = nullptr, const size_t size = 0) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод закрытия соединения кадром закрытия
				 *
				 * @param code   код закрытия соединения
				 * @param reason причина закрытия соединения
				 *
				 * \~english
				 * @brief Method of the closing of a connection by a frame of the closing
				 *
				 * @param code   code of the closing of the connection
				 * @param reason reason of the closing of the connection
				 *
				 * \~
				 */
				void close(const uint64_t code = 1000, string_view reason = "") noexcept override;
				/**
				 * \~russian
				 * @brief Метод закрытия потока HTTP/2 и HTTP/3 кадром закрытия
				 *
				 * @param sid    идентификатор потока
				 * @param code   код закрытия соединения
				 * @param reason причина закрытия соединения
				 *
				 * \~english
				 * @brief Method of the closing of an HTTP/2 and HTTP/3 stream by a frame of the closing
				 *
				 * @param sid    identifier of the stream
				 * @param code   code of the closing of the connection
				 * @param reason reason of the closing of the connection
				 *
				 * \~
				 */
				void close(const uint64_t sid, const uint64_t code = 1000, string_view reason = "") noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод отправки сообщения серверу
				 *
				 * @param buffer буфер данных сообщения
				 * @param size   размер буфера данных сообщения
				 * @param text   признак текстового сообщения
				 * @return       результат отправки сообщения
				 *
				 * \~english
				 * @brief Method of the sending of a message to the server
				 *
				 * @param buffer buffer of the data of the message
				 * @param size   size of the buffer of the data of the message
				 * @param text   sign of a text message
				 * @return       result of the sending of the message
				 *
				 * \~
				 */
				bool sendMessage(const void * buffer, const size_t size, const bool text = true) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки сообщения потоку HTTP/2 и HTTP/3
				 *
				 * @param sid    идентификатор потока
				 * @param buffer буфер данных сообщения
				 * @param size   размер буфера данных сообщения
				 * @param text   признак текстового сообщения
				 * @return       результат отправки сообщения
				 *
				 * \~english
				 * @brief Method of the sending of a message to an HTTP/2 and HTTP/3 stream
				 *
				 * @param sid    identifier of the stream
				 * @param buffer buffer of the data of the message
				 * @param size   size of the buffer of the data of the message
				 * @param text   sign of a text message
				 * @return       result of the sending of the message
				 *
				 * \~
				 */
				bool sendMessage(const uint64_t sid, const void * buffer, const size_t size, const bool text = true) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Конструктор класса клиента для работы с протоколом WebSocket
				 *
				 * \~english
				 * @brief Constructor of the class
				 *
				 * \~
				 */
				explicit Websocket() noexcept;
				/**
				 * \~russian
				 * @brief Конструктор с контекстом безопасности TLS
				 *
				 * @param ctl идентификатор шаблона контекста безопасности TLS
				 *
				 * \~english
				 * @brief Constructor with a TLS security context
				 *
				 * @param ctl identifier of the template of the TLS security context
				 *
				 * \~
				 */
				explicit Websocket(const tls::coder::id_t ctl) noexcept;
				/**
				 * \~russian
				 * @brief Конструктор с контекстом безопасности TLS и DNS-резолвером
				 *
				 * @details Требуется для подключения по доменному имени: базовый клиент
				 *          разрешает имя своим DNS-резолвером только при его наличии.
				 *
				 * @param ctl идентификатор шаблона контекста безопасности TLS
				 * @param dns объект DNS-резолвера
				 *
				 * \~english
				 * @brief Constructor with a TLS security context and a DNS resolver
				 *
				 * @details Required for connecting by a domain name: the base client
				 *          resolves the name with its DNS resolver only when it is present.
				 *
				 * @param ctl identifier of the template of the TLS security context
				 * @param dns DNS resolver object
				 *
				 * \~
				 */
				explicit Websocket(const tls::coder::id_t ctl, unit::dns_t * dns) noexcept;
				/**
				 * \~russian
				 * @brief Деструктор класса клиента для работы с протоколом WebSocket
				 *
				 * \~english
				 * @brief Destructor of the class
				 *
				 * \~
				 */
				virtual ~Websocket() noexcept override;
		} websocket_t;
	};
};

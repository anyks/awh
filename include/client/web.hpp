/**
 * @file web.hpp
 * @date 2026-12-16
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
 * @brief Заголовочный файл клиентского фасада WEB (HTTP) — класс Web, выполняющий обмен
 *        HTTP-запросами и ответами поверх HTTP/1.1, HTTP/2, HTTP/3 и SCTP
 *
 * \~english
 * @brief Header file of the WEB (HTTP) client facade — the Web class performing the exchange
 *        of HTTP requests and responses over HTTP/1.1, HTTP/2, HTTP/3 and SCTP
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
#include <utility>
#include <functional>
#include <string_view>
#include <unordered_map>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "client.hpp"
#include "../net/uri.hpp"
#include "../proto/http/http.hpp"
#include "../proto/http/headers.hpp"
#include "../proto/http/auth/auth.hpp"
#include "../compressor/types.hpp"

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
		 * @brief Класс клиента для работы с WEB (HTTP)
		 *
		 * @details Транспорт задаётся версией HTTP: HTTP/1.1 поверх TCP, HTTP/2 и HTTP/3 поверх
		 *          мультиплексированных потоков, а также SCTP. Протокольные фронты скрыты
		 *          в приватных вложенных классах модуля.
		 *
		 * \~english
		 * @brief Client class for working with WEB (HTTP)
		 *
		 * @details The transport is set by the HTTP version: HTTP/1.1 over TCP, HTTP/2 and HTTP/3 over
		 *          multiplexed streams, and also SCTP. The protocol fronts are hidden
		 *          in the private nested classes of the module.
		 *
		 * \~
		 */
		typedef class __AWH_SHARED_EXPORT__ Web : public client_t {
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
				 * @brief Источник тела сообщения для вытягивающей отправки (pull-модель)
				 *
				 * @details Источник заполняет буфер не более переданного объёма, выставляет eof
				 *          на конце тела и возвращает число записанных октетов либо -1 при ошибке.
				 *
				 * \~english
				 * @brief Source of the body of a message for the pulling sending (the pull model)
				 *
				 * @details The source fills the buffer with no more than the passed volume, sets eof
				 *          at the end of the body and returns the number of the written octets or -1 at an error.
				 *
				 * \~
				 */
				using body_source_t = function <int64_t (uint8_t *, const size_t, bool &)>;
				/**
				 * \~russian
				 * @brief Функция произвольного кодека компрессии
				 *
				 * \~english
				 * @brief Function of an arbitrary compression codec
				 *
				 * \~
				 */
				using compress_callback_t = function <bool (const string_view, const void *, const size_t, vector <uint8_t> &)>;
				/**
				 * \~russian
				 * @brief Функция произвольного кодека декомпрессии
				 *
				 * \~english
				 * @brief Function of an arbitrary decompression codec
				 *
				 * \~
				 */
				using decompress_callback_t = function <bool (const string_view, const void *, const size_t, vector <uint8_t> &)>;
			public:
				/**
				 * \~russian
				 * @brief Параметры работы клиента через прокси-сервер
				 *
				 * \~english
				 * @brief Parameters of the work of the client through a proxy server
				 *
				 * \~
				 */
				typedef class __AWH_SHARED_EXPORT__ Proxy {
					public:
						/**
						 * \~russian
						 * @brief Транспорт прокси-соединения
						 *
						 * \~english
						 * @brief Transport of the proxy connection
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
							 * @brief Конструктор структуры Транспорт прокси-соединения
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
						 * @brief Тип прокси-клиента
						 *
						 * \~english
						 * @brief Type of the proxy client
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
						// Тип прокси-клиента
						type_t type;
					public:
						// Адрес прокси-сервера
						string host;
						// Логин прокси-сервера
						string user;
						// Пароль прокси-сервера
						string pass;
						// Токен прокси-сервера
						string token;
					public:
						// Транспорт целевого соединения
						transport_t target;
						// Транспорт обмена с прокси
						transport_t exchange;
					public:
						// Идентификатор шаблона контекста безопасности TLS
						tls::coder::id_t ctl;
					public:
						// Версия HTTP прокси-сервера
						proto::http::version_t version;
						// Алгоритм хэширования прокси-авторизации
						proto::http::auth_t::hash_t hash;
						// Схема прокси-авторизации
						proto::http::auth_t::type_t scheme;
					public:
						/**
						 * \~russian
						 * @brief Конструктор класса Параметры работы клиента через прокси-сервер
						 *
						 * \~english
						 * @brief Constructor of the class
						 *
						 * \~
						 */
						explicit Proxy() noexcept;
				} proxy_t;
			private:
				// Признак завершённого рукопожатия TLS
				bool _handshaked;
				// Признак ожидания переподключения при перенаправлении на другой origin
				bool _retargeting;
			private:
				// Лимит автоматических перенаправлений (ноль отключает)
				uint8_t _redirects;
			private:
				// Версия протокола HTTP
				proto::http::version_t _version;
				// Алгоритм хэширования HTTP-авторизации
				proto::http::auth_t::hash_t _hash;
				// Схема HTTP-авторизации
				proto::http::auth_t::type_t _scheme;
			private:
				// Параметры работы через прокси-сервер
				proxy_t _settings;
			private:
				// Логин пользователя
				string _user;
				// Пароль пользователя
				string _pass;
				// Токен доступа
				string _token;
				// Метка подписи запроса
				string _label;
			private:
				// Секретный ключ подписи HMAC
				string _key;
				// Идентификатор ключа подписи HMAC
				string _keyId;
			private:
				// Список поддерживаемых встроенных кодеков компрессии
				vector <compressor::method_t> _compressors;
				// Карта произвольных кодеков компрессии и декомпрессии по имени кодирования
				unordered_map <string, pair <compress_callback_t, decompress_callback_t>> _codecs;
			private:
				// Объект активного протокольного фронта
				unique_ptr <Front> _front;
				// Объект прокси-клиента
				unique_ptr <client_t> _proxy;
				// Объект DNS-резолвера прокси-сервера
				unique_ptr <unit::dns_t> _proxyDns;
			private:
				// Указатель на транспорт для отправки данных
				client_t * _transport;
			private:
				/**
				 * \~russian
				 * @brief Метод подготовки соединения
				 *
				 * @return результат подготовки соединения
				 *
				 * \~english
				 * @brief Method of the preparation of the connection
				 *
				 * @return result of the preparation of the connection
				 *
				 * \~
				 */
				bool create() noexcept;
				/**
				 * \~russian
				 * @brief Метод проверки работы через прокси-сервер
				 *
				 * @return признак работы через прокси-сервер
				 *
				 * \~english
				 * @brief Method of checking the work through a proxy server
				 *
				 * @return sign of the work through a proxy server
				 *
				 * \~
				 */
				bool proxied() const noexcept;
				/**
				 * \~russian
				 * @brief Метод проверки работы транспорта потоками (SCTP)
				 *
				 * @return признак потокового транспорта
				 *
				 * \~english
				 * @brief Method of checking the work of the transport by streams (SCTP)
				 *
				 * @return sign of the stream transport
				 *
				 * \~
				 */
				bool tunnelStreams() const noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод подписки на события прокси-клиента
				 *
				 * \~english
				 * @brief Method of subscribing to the events of the proxy client
				 *
				 * \~
				 */
				void subscribe() noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки подключения прокси-сервера
				 *
				 * @param ok признак успешного подключения
				 *
				 * \~english
				 * @brief Method of the processing of the connection of the proxy server
				 *
				 * @param ok sign of the successful connection
				 *
				 * \~
				 */
				void proxyConnected(const bool ok) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки данных прокси-сервера
				 *
				 * @param buffer буфер входящих данных
				 * @param size   размер буфера входящих данных
				 *
				 * \~english
				 * @brief Method of the processing of the data of the proxy server
				 *
				 * @param buffer buffer of the incoming data
				 * @param size   size of the buffer of the incoming data
				 *
				 * \~
				 */
				void proxyOctets(const uint8_t * buffer, const size_t size) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод переподключения клиента к новому origin при перенаправлении
				 *
				 * @param host адрес хоста нового origin
				 * @param port порт нового origin
				 * @return     результат запуска переподключения
				 *
				 * \~english
				 * @brief Method of reconnecting the client to a new origin on redirect
				 *
				 * @param host address of the host of the new origin
				 * @param port port of the new origin
				 * @return     result of starting the reconnection
				 *
				 * \~
				 */
				bool retargetOrigin(const string & host, const uint16_t port) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод определения согласованной версии HTTP
				 *
				 * @return версия HTTP для текущего соединения
				 *
				 * \~english
				 * @brief Method of determining the negotiated HTTP version
				 *
				 * @return HTTP version for the current connection
				 *
				 * \~
				 */
				proto::http::version_t negotiatedVersion() const noexcept;
				/**
				 * \~russian
				 * @brief Метод создания протокольного фронта для версии HTTP
				 *
				 * @param version версия HTTP
				 * @return        протокольный фронт соединения
				 *
				 * \~english
				 * @brief Method of creating the protocol front for the HTTP version
				 *
				 * @param version HTTP version
				 * @return        protocol front of the connection
				 *
				 * \~
				 */
				unique_ptr <Front> buildFront(const proto::http::version_t version) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод получения типа сокета транспорта
				 *
				 * @return тип сокета транспорта
				 *
				 * \~english
				 * @brief Method of obtaining the socket type of the transport
				 *
				 * @return socket type of the transport
				 *
				 * \~
				 */
				event::type_t transportType() const noexcept;
				/**
				 * \~russian
				 * @brief Метод получения протокола транспорта
				 *
				 * @return протокол транспорта
				 *
				 * \~english
				 * @brief Method of obtaining the protocol of the transport
				 *
				 * @return protocol of the transport
				 *
				 * \~
				 */
				event::protocol_t transportProtocol() const noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод отправки данных через транспорт
				 *
				 * @param buffer буфер данных
				 * @param size   размер буфера данных
				 * @return       результат отправки данных
				 *
				 * \~english
				 * @brief Method of the sending of data through the transport
				 *
				 * @param buffer buffer of the data
				 * @param size   size of the buffer of the data
				 * @return       result of the sending of the data
				 *
				 * \~
				 */
				size_t transportSend(const void * buffer, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки данных потока через транспорт
				 *
				 * @param sid    идентификатор потока
				 * @param buffer буфер данных
				 * @param size   размер буфера данных
				 * @param fin    признак завершения потока
				 * @return       результат отправки данных
				 *
				 * \~english
				 * @brief Method of the sending of the stream data through the transport
				 *
				 * @param sid    identifier of the stream
				 * @param buffer buffer of the data
				 * @param size   size of the buffer of the data
				 * @param fin    sign of the completion of the stream
				 * @return       result of the sending of the data
				 *
				 * \~
				 */
				size_t transportSend(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки статуса события
				 *
				 * @param index  индекс события
				 * @param status статус события
				 *
				 * \~english
				 * @brief Method of the processing of the status of an event
				 *
				 * @param index  index of the event
				 * @param status status of the event
				 *
				 * \~
				 */
				void status(const uint8_t index, const event::status_t status) noexcept override;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки подключения
				 *
				 * @param cid идентификатор события соединения
				 * @param ok  признак успешного подключения
				 *
				 * \~english
				 * @brief Method of the processing of the connection
				 *
				 * @param cid identifier of the event of the connection
				 * @param ok  sign of the successful connection
				 *
				 * \~
				 */
				void connect(const event::id_t cid, const bool ok) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки готовности к записи
				 *
				 * @param cid идентификатор события соединения
				 * @param sid идентификатор потока
				 *
				 * \~english
				 * @brief Method of the processing of the readiness for writing
				 *
				 * @param cid identifier of the event of the connection
				 * @param sid identifier of the stream
				 *
				 * \~
				 */
				void writable(const event::id_t cid, const uint64_t sid) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки состояния соединения
				 *
				 * @param cid    идентификатор события соединения
				 * @param status статус состояния соединения
				 *
				 * \~english
				 * @brief Method of the processing of the state of the connection
				 *
				 * @param cid    identifier of the event of the connection
				 * @param status status of the state of the connection
				 *
				 * \~
				 */
				void state(const event::id_t cid, const event::status_t status) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки закрытия соединения QUIC
				 *
				 * @param cid   идентификатор события соединения
				 * @param error код ошибки QUIC
				 *
				 * \~english
				 * @brief Method of the processing of the closing of the QUIC connection
				 *
				 * @param cid   identifier of the event of the connection
				 * @param error error code of QUIC
				 *
				 * \~
				 */
				void closed(const event::id_t cid, const proto::quic::error_t error) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки ошибки соединения
				 *
				 * @param cid     идентификатор события соединения
				 * @param error   код ошибки
				 * @param message текст ошибки
				 *
				 * \~english
				 * @brief Method of the processing of the connection error
				 *
				 * @param cid     identifier of the event of the connection
				 * @param error   error code
				 * @param message text of the error
				 *
				 * \~
				 */
				void error(const event::id_t cid, const event::error_t error, const string & message) noexcept override;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки получения данных соединения
				 *
				 * @param cid    идентификатор события соединения
				 * @param buffer буфер входящих данных
				 * @param size   размер буфера входящих данных
				 *
				 * \~english
				 * @brief Method of the processing of the receipt of the data of the connection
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
				 * @brief Метод обработки освобождения буфера отправки
				 *
				 * @param cid    идентификатор события соединения
				 * @param status статус освобождения
				 * @param size   объём освободившегося буфера
				 *
				 * \~english
				 * @brief Method of the processing of the release of the sending buffer
				 *
				 * @param cid    identifier of the event of the connection
				 * @param status status of the release
				 * @param size   volume of the released buffer
				 *
				 * \~
				 */
				void available(const event::id_t cid, const event::status_t status, const size_t size) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки данных потока QUIC
				 *
				 * @param cid  идентификатор события соединения
				 * @param sid  идентификатор потока
				 * @param data данные потока
				 * @param fin  признак завершения потока
				 *
				 * \~english
				 * @brief Method of the processing of the data of a QUIC stream
				 *
				 * @param cid  identifier of the event of the connection
				 * @param sid  identifier of the stream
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
			private:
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
				 * @brief Метод обработки данных потока SCTP
				 *
				 * @param cid  идентификатор события соединения
				 * @param data буфер данных
				 * @param size размер буфера данных
				 * @param info сведения о потоке SCTP
				 *
				 * \~english
				 * @brief Method of the processing of the data of an SCTP stream
				 *
				 * @param cid  identifier of the event of the connection
				 * @param data buffer of the data
				 * @param size size of the buffer of the data
				 * @param info information about the SCTP stream
				 *
				 * \~
				 */
				void message(const event::id_t cid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t & info) noexcept;
			#endif
			private:
				/**
				 * \~russian
				 * @brief Метод обработки состояния TLS
				 *
				 * @param id    идентификатор события TLS
				 * @param state состояние TLS
				 *
				 * \~english
				 * @brief Method of the processing of the state of TLS
				 *
				 * @param id    identifier of the event of TLS
				 * @param state state of TLS
				 *
				 * \~
				 */
				void stateTLS(const tls::coder::id_t id, const tls::coder::state_t state) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки событий TLS
				 *
				 * @param id     идентификатор события TLS
				 * @param event  тип события TLS
				 * @param buffer буфер данных
				 * @param size   размер буфера данных
				 *
				 * \~english
				 * @brief Method of the processing of the events of TLS
				 *
				 * @param id     identifier of the event of TLS
				 * @param event  type of the event of TLS
				 * @param buffer buffer of the data
				 * @param size   size of the buffer of the data
				 *
				 * \~
				 */
				void processTLS(const tls::coder::id_t id, const tls::coder::event_t event, const uint8_t * buffer, const size_t size) noexcept override;
			public:
				/**
				 * Открываем базовую перегрузку отправки, чтобы своя её не прятала
				 */
				using client_t::send;
				/**
				 * Открываем базовую перегрузку источника данных, чтобы своя её не прятала
				 */
				using client_t::dataSource;
			public:
				/**
				 * \~russian
				 * @brief Метод остановки работы клиента
				 *
				 * \~english
				 * @brief Method of the stopping of the work of the client
				 *
				 * \~
				 */
				void stop() noexcept override;
				/**
				 * \~russian
				 * @brief Метод запуска работы клиента
				 *
				 * \~english
				 * @brief Method of the starting of the work of the client
				 *
				 * \~
				 */
				void start() noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод установки логина пользователя
				 *
				 * @param user логин пользователя
				 *
				 * \~english
				 * @brief Method of setting the user login
				 *
				 * @param user user login
				 *
				 * \~
				 */
				void user(string_view user) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки пароля пользователя
				 *
				 * @param pass пароль пользователя
				 *
				 * \~english
				 * @brief Method of setting the user password
				 *
				 * @param pass user password
				 *
				 * \~
				 */
				void pass(string_view pass) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки метки подписи запроса
				 *
				 * @param label метка подписи запроса
				 *
				 * \~english
				 * @brief Method of setting the label of the signing of the request
				 *
				 * @param label label of the signing of the request
				 *
				 * \~
				 */
				void label(string_view label) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки токена доступа
				 *
				 * @param token токен доступа
				 *
				 * \~english
				 * @brief Method of setting the access token
				 *
				 * @param token access token
				 *
				 * \~
				 */
				void token(string_view token) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод установки секретного ключа подписи HMAC
				 *
				 * @param key секретный ключ подписи HMAC
				 *
				 * \~english
				 * @brief Method of setting the secret key of the HMAC signature
				 *
				 * @param key secret key of the HMAC signature
				 *
				 * \~
				 */
				void key(string_view key) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки идентификатора ключа подписи HMAC
				 *
				 * @param keyId идентификатор ключа подписи HMAC
				 *
				 * \~english
				 * @brief Method of setting the identifier of the HMAC signature key
				 *
				 * @param keyId identifier of the HMAC signature key
				 *
				 * \~
				 */
				void keyId(string_view keyId) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки параметров прокси-сервера
				 *
				 * @param settings параметры прокси-сервера
				 *
				 * \~english
				 * @brief Method of setting the parameters of the proxy server
				 *
				 * @param settings parameters of the proxy server
				 *
				 * \~
				 */
				void proxy(const proxy_t & settings) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки версии протокола HTTP
				 *
				 * @param version версия протокола HTTP
				 *
				 * \~english
				 * @brief Method of setting the version of the HTTP protocol
				 *
				 * @param version version of the HTTP protocol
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
				 * @brief Метод установки схемы HTTP-авторизации
				 *
				 * @param type схема авторизации (NONE отключает отправку учётных данных)
				 * @param hash алгоритм хэширования для DIGEST и HMAC, задаётся обязательно
				 *
				 * \~english
				 * @brief Method of setting the HTTP authorization scheme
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
				 * @brief Метод установки предела автоматических перенаправлений
				 *
				 * @param limit предел перенаправлений на цепочку запроса (ноль отключает)
				 *
				 * \~english
				 * @brief Method of setting the limit of automatic redirects
				 *
				 * @param limit limit of the redirects per request chain (zero disables)
				 *
				 * \~
				 */
				void redirects(const uint8_t limit = 15) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки списка встроенных кодеков компрессии
				 *
				 * @param compressors список методов компрессии
				 *
				 * \~english
				 * @brief Method of setting the list of the built-in compression codecs
				 *
				 * @param compressors list of the compression methods
				 *
				 * \~
				 */
				void compressors(const vector <compressor::method_t> & compressors) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки произвольного кодека компрессии и декомпрессии
				 *
				 * @param encoding   имя кодирования (content-coding)
				 * @param compress   функция компрессии
				 * @param decompress функция декомпрессии
				 *
				 * \~english
				 * @brief Method of setting an arbitrary compression and decompression codec
				 *
				 * @param encoding   name of the encoding (content-coding)
				 * @param compress   compression function
				 * @param decompress decompression function
				 *
				 * \~
				 */
				void codec(const string_view encoding, compress_callback_t compress, decompress_callback_t decompress) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод наложения браузерного отпечатка TLS на соединение
				 *
				 * @param fid идентификатор шаблона отпечатка из склада
				 * @return    признак применения шаблона
				 *
				 * \~english
				 * @brief Method of imposing a browser TLS fingerprint upon the connection
				 *
				 * @param fid identifier of the fingerprint template from the store
				 * @return    sign of the application of the template
				 *
				 * \~
				 */
				bool browser(const uint8_t fid) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод отправки PING (проверка живости соединения)
				 *
				 * @param token токен для сопоставления с ответом
				 * @return      признак постановки PING к отправке
				 *
				 * \~english
				 * @brief Method of sending a PING (the liveness check of the connection)
				 *
				 * @param token token for matching with the answer
				 * @return      sign of the putting of the PING into the sending queue
				 *
				 * \~
				 */
				bool ping(const uint64_t token = 0) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод завершения поточной отправки запроса
				 *
				 * @param rid идентификатор запроса
				 * @return    результат завершения
				 *
				 * \~english
				 * @brief Method of the completion of the streaming sending of a request
				 *
				 * @param rid identifier of the request
				 * @return    result of the completion
				 *
				 * \~
				 */
				bool sendEnd(const uint64_t rid) noexcept;
				/**
				 * \~russian
				 * @brief Метод назначения вытягивающего источника тела запроса
				 *
				 * @param rid    идентификатор запроса
				 * @param source источник тела запроса
				 * @return       результат назначения
				 *
				 * \~english
				 * @brief Method of assigning a pulling source of the body of a request
				 *
				 * @param rid    identifier of the request
				 * @param source source of the body of the request
				 * @return       result of the assignment
				 *
				 * \~
				 */
				bool dataSource(const uint64_t rid, const body_source_t & source) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод отправки трейлеров запроса
				 *
				 * @param rid      идентификатор запроса
				 * @param trailers трейлеры запроса
				 * @return         результат отправки
				 *
				 * \~english
				 * @brief Method of sending the trailers of a request
				 *
				 * @param rid      identifier of the request
				 * @param trailers trailers of the request
				 * @return         result of the sending
				 *
				 * \~
				 */
				bool sendTrailers(const uint64_t rid, const proto::http::headers_t & trailers) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки части тела запроса
				 *
				 * @param rid       идентификатор запроса
				 * @param buffer    буфер части тела
				 * @param size      размер буфера части тела
				 * @param endStream признак завершения запроса
				 * @return          результат отправки
				 *
				 * \~english
				 * @brief Method of sending a part of the body of a request
				 *
				 * @param rid       identifier of the request
				 * @param buffer    buffer of the part of the body
				 * @param size      size of the buffer of the part of the body
				 * @param endStream sign of the completion of the request
				 * @return          result of the sending
				 *
				 * \~
				 */
				bool sendData(const uint64_t rid, const void * buffer, const size_t size, const bool endStream = false) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод начала поточной отправки запроса заголовками
				 *
				 * @param headers   заголовки запроса с провайдером request_t
				 * @param endStream признак завершения запроса
				 * @return          идентификатор запроса (ноль при отказе)
				 *
				 * \~english
				 * @brief Method of the beginning of the streaming sending of a request by headers
				 *
				 * @param headers   headers of the request with the request_t provider
				 * @param endStream sign of the completion of the request
				 * @return          identifier of the request (zero at a refusal)
				 *
				 * \~
				 */
				uint64_t sendHeaders(const proto::http::headers_t & headers, const bool endStream = false) noexcept;
				/**
				 * \~russian
				 * @brief Метод начала поточной отправки запроса заголовками по методу и адресу
				 *
				 * @param method    метод запроса
				 * @param uri       адрес запроса
				 * @param headers   заголовки запроса
				 * @param endStream признак завершения запроса
				 * @return          идентификатор запроса (ноль при отказе)
				 *
				 * \~english
				 * @brief Method of the beginning of the streaming sending of a request by headers by a method and an address
				 *
				 * @param method    method of the request
				 * @param uri       address of the request
				 * @param headers   headers of the request
				 * @param endStream sign of the completion of the request
				 * @return          identifier of the request (zero at a refusal)
				 *
				 * \~
				 */
				uint64_t sendHeaders(const proto::http::method_t method, const string & uri, const proto::http::headers_t & headers, const bool endStream = false) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод отправки запроса фиксированным буфером
				 *
				 * @param headers заголовки запроса с провайдером request_t
				 * @param buffer  буфер тела запроса
				 * @param size    размер буфера тела запроса
				 * @return        идентификатор запроса (ноль при отказе)
				 *
				 * \~english
				 * @brief Method of sending a request by a fixed buffer
				 *
				 * @param headers headers of the request with the request_t provider
				 * @param buffer  buffer of the body of the request
				 * @param size    size of the buffer of the body of the request
				 * @return        identifier of the request (zero at a refusal)
				 *
				 * \~
				 */
				uint64_t send(const proto::http::headers_t & headers, const void * buffer = nullptr, const size_t size = 0) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки запроса фиксированным буфером по методу и адресу
				 *
				 * @param method  метод запроса
				 * @param uri     адрес запроса
				 * @param headers заголовки запроса
				 * @param buffer  буфер тела запроса
				 * @param size    размер буфера тела запроса
				 * @return        идентификатор запроса (ноль при отказе)
				 *
				 * \~english
				 * @brief Method of sending a request by a fixed buffer by a method and an address
				 *
				 * @param method  method of the request
				 * @param uri     address of the request
				 * @param headers headers of the request
				 * @param buffer  buffer of the body of the request
				 * @param size    size of the buffer of the body of the request
				 * @return        identifier of the request (zero at a refusal)
				 *
				 * \~
				 */
				uint64_t send(const proto::http::method_t method, const string & uri, const proto::http::headers_t & headers, const void * buffer = nullptr, const size_t size = 0) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения разобранного адреса запроса
				 *
				 * @param rid идентификатор запроса
				 * @return    разобранный адрес запроса
				 *
				 * \~english
				 * @brief Method of obtaining the parsed address of the request
				 *
				 * @param rid identifier of the request
				 * @return    parsed address of the request
				 *
				 * \~
				 */
				uri_t requestURI(const uint64_t rid) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения собранного тела ответа
				 *
				 * @param rid идентификатор запроса
				 * @return    тело ответа либо nullptr
				 *
				 * \~english
				 * @brief Method of obtaining the assembled body of the response
				 *
				 * @param rid identifier of the request
				 * @return    body of the response or nullptr
				 *
				 * \~
				 */
				const vector <uint8_t> * body(const uint64_t rid) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения собранных заголовков ответа
				 *
				 * @param rid идентификатор запроса
				 * @return    заголовки ответа либо nullptr
				 *
				 * \~english
				 * @brief Method of obtaining the assembled headers of the response
				 *
				 * @param rid identifier of the request
				 * @return    headers of the response or nullptr
				 *
				 * \~
				 */
				const proto::http::headers_t * headers(const uint64_t rid) const noexcept;
				/**
				 * \~russian
				 * @brief Метод получения собранных трейлеров ответа
				 *
				 * @param rid идентификатор запроса
				 * @return    трейлеры ответа либо nullptr
				 *
				 * \~english
				 * @brief Method of obtaining the assembled trailers of the response
				 *
				 * @param rid identifier of the request
				 * @return    trailers of the response or nullptr
				 *
				 * \~
				 */
				const proto::http::headers_t * trailers(const uint64_t rid) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения провайдера ответа
				 *
				 * @param rid идентификатор запроса
				 * @return    провайдер ответа либо nullptr
				 *
				 * \~english
				 * @brief Method of obtaining the provider of the response
				 *
				 * @param rid identifier of the request
				 * @return    provider of the response or nullptr
				 *
				 * \~
				 */
				const proto::http::provider_t * response(const uint64_t rid) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод закрытия соединения
				 *
				 * @param code   код закрытия
				 * @param reason причина закрытия
				 *
				 * \~english
				 * @brief Method of closing the connection
				 *
				 * @param code   code of the closing
				 * @param reason reason of the closing
				 *
				 * \~
				 */
				void close(const uint64_t code = 0, string_view reason = "") noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Конструктор класса клиента для работы с WEB (HTTP)
				 *
				 * \~english
				 * @brief Constructor of the class
				 *
				 * \~
				 */
				explicit Web() noexcept;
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
				explicit Web(const tls::coder::id_t ctl) noexcept;
				/**
				 * \~russian
				 * @brief Конструктор с контекстом безопасности TLS и DNS-резолвером
				 *
				 * @param ctl идентификатор шаблона контекста безопасности TLS
				 * @param dns объект DNS-резолвера
				 *
				 * \~english
				 * @brief Constructor with a TLS security context and a DNS resolver
				 *
				 * @param ctl identifier of the template of the TLS security context
				 * @param dns DNS resolver object
				 *
				 * \~
				 */
				explicit Web(const tls::coder::id_t ctl, unit::dns_t * dns) noexcept;
				/**
				 * \~russian
				 * @brief Деструктор класса клиента для работы с WEB (HTTP)
				 *
				 * \~english
				 * @brief Destructor of the class
				 *
				 * \~
				 */
				virtual ~Web() noexcept override;
		} web_t;
	};
};

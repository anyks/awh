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
					// Проводный буфер потока HTTP/3: кадры DATA, не принятые транспортом QUIC
					vector <uint8_t> wire;
					// Очередь кадров WebSocket, не принятых парсером HTTP/2 и HTTP/3
					vector <uint8_t> outbox;
					// Заголовки ответа сервера на запрос переключения протокола
					proto::http::headers_t fields;
					// Контекст разбора кадров кодека
					proto::websocket_t::ctx_t ctx;
					// Кодек кадров WebSocket клиентской стороны
					proto::websocket::client_t codec;
					// Параметры рукопожатия запроса и ответа
					proto::websocket_t::handshake_t handshake;
					// Авторизация HTTP-переключения протокола
					proto::http::auth_t authorization;
					/**
					 * \~russian
					 * @brief Конструктор
					 *
					 * \~english
					 * @brief Constructor
					 *
					 * \~
					 */
					explicit Peer() noexcept;
				} peer_t;
			private:
				// Признак завершённого рукопожатия TLS
				bool _handshaked;
				// Признак готовности к расширению permessage-deflate (RFC 7692)
				bool _permessage;
				// Признак выбора подпротокола по порядку предложения клиента
				bool _clientFirst;
			private:
				// Предельный размер сообщения (0 — предел не задан)
				size_t _maxMessage;
				// Количество повторов запроса после вызова авторизации
				uint8_t _authAttempts;
			private:
				// Объект криптографии для выработки ключа запроса
				crypto_t _crypto;
			private:
				// Версия HTTP транспорта фасада
				proto::http::version_t _version;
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
			private:
				// Список предлагаемых серверу подпротоколов
				vector <string> _subprotocols;
			private:
				// Протокольный фронт активного соединения
				unique_ptr <Front> _front;
			protected:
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
			protected:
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
				void closed(const event::id_t cid, const awh::proto::quic::error_t error) noexcept override;
			protected:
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
			protected:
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
				void version(const awh::proto::http::version_t version) noexcept;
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
				 * @brief Конструктор
				 *
				 * \~english
				 * @brief Constructor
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
				 * @brief Деструктор
				 *
				 * \~english
				 * @brief Destructor
				 *
				 * \~
				 */
				virtual ~Websocket() noexcept override;
		} websocket_t;
	};
};

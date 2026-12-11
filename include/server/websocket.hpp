/**
 * @file websocket.hpp
 * @date 2026-12-08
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
 * @brief Заголовочный файл серверного фасада протокола WebSocket поверх HTTP/1.1 — класс Websocket,
 *        принимающий соединения, выполняющий переключение протокола Upgrade и обмен кадрами RFC 6455
 *
 * \~english
 * @brief Header file of the server facade of the WebSocket protocol over HTTP/1.1 — the Websocket class,
 *        which accepts connections, performs the switching of the Upgrade protocol and the exchange of the frames of RFC 6455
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
#include <unordered_map>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "server.hpp"
#include "../proto/http/http.hpp"
#include "../proto/http/headers.hpp"
#include "../proto/websocket/server.hpp"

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
	 * @brief Пространство имён серверных фасадов
	 *
	 * \~english
	 * @brief Namespace of the server facades
	 *
	 * \~
	 */
	namespace server {
		/**
		 * \~russian
		 * @brief Класс сервера для работы с протоколом WebSocket
		 *
		 * @details Транспорт задаётся версией HTTP: HTTP/1.1 поверх TCP, HTTP/2 и HTTP/3
		 *          поверх мультиплексированных потоков, а также SCTP, где кадры RFC 6455
		 *          идут напрямую без рукопожатия HTTP. Протокольные фронты соединений
		 *          скрыты в приватных вложенных классах модуля.
		 *
		 * \~english
		 * @brief Server class for working with the WebSocket protocol
		 *
		 * @details The transport is set by the HTTP version: HTTP/1.1 over TCP, HTTP/2 and HTTP/3
		 *          over multiplexed streams, and also SCTP, where the frames of RFC 6455 go
		 *          directly without the HTTP handshake. The protocol fronts of the connections
		 *          are hidden in the private nested classes of the module.
		 *
		 * \~
		 */
		typedef class __AWH_SHARED_EXPORT__ Websocket : public server_t {
			private:
				/**
				 * \~russian
				 * @brief Базовый протокольный фронт соединения
				 *
				 * \~english
				 * @brief Base protocol front of a connection
				 *
				 * \~
				 */
				class Front;
				/**
				 * \~russian
				 * @brief Протокольный фронт соединения HTTP/1.1
				 *
				 * \~english
				 * @brief Protocol front of the HTTP/1.1 connection
				 *
				 * \~
				 */
				class Http1;
				/**
				 * \~russian
				 * @brief Протокольный фронт соединения HTTP/2
				 *
				 * \~english
				 * @brief Protocol front of the HTTP/2 connection
				 *
				 * \~
				 */
				class Http2;
				/**
				 * \~russian
				 * @brief Протокольный фронт соединения HTTP/3
				 *
				 * \~english
				 * @brief Protocol front of the HTTP/3 connection
				 *
				 * \~
				 */
				class Http3;
			private:
				/**
				 * \~russian
				 * @brief Структура состояния сессии WebSocket
				 *
				 * @details Соединение HTTP/1.1 и SCTP несёт одну сессию, мультиплексированный
				 *          поток HTTP/2 и HTTP/3 — отдельную сессию со своим контекстом кодека.
				 *
				 * \~english
				 * @brief Structure of the state of a WebSocket session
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
					// Проводный буфер потока HTTP/3: кадры DATA, не принятые транспортом QUIC
					vector <uint8_t> wire;
					// Очередь кадров WebSocket, не принятых парсером HTTP/2 и HTTP/3
					vector <uint8_t> outbox;
					// Заголовки запроса переключения протокола
					proto::http::headers_t fields;
					// Контекст разбора кадров кодека
					proto::websocket_t::ctx_t ctx;
					// Кодек кадров WebSocket серверной стороны
					proto::websocket::server_t codec;
					// Параметры рукопожатия запроса
					proto::websocket_t::handshake_t handshake;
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
				// Объект криптографии для выработки ключа ответа
				crypto_t _crypto;
			private:
				// Версия HTTP транспорта фасада
				proto::http::version_t _version;
			private:
				// Список поддерживаемых сервером подпротоколов
				vector <string> _subprotocols;
			private:
				// Протокольные фронты активных соединений по идентификаторам событий
				unordered_map <event::id_t, unique_ptr <Front>> _fronts;
			protected:
				/**
				 * \~russian
				 * @brief Метод обработки открытия соединения QUIC
				 *
				 * @param cid идентификатор события соединения
				 *
				 * \~english
				 * @brief Method of the processing of the opening of a QUIC connection
				 *
				 * @param cid identifier of the event of the connection
				 *
				 * \~
				 */
				void opened(const event::id_t cid) noexcept;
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
				void writable(const event::id_t cid, const uint64_t sid) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки принятия соединения
				 *
				 * @param eid идентификатор события слушателя
				 * @param cid идентификатор события соединения
				 *
				 * \~english
				 * @brief Method of the processing of the accepting of a connection
				 *
				 * @param eid identifier of the event of the listener
				 * @param cid identifier of the event of the connection
				 *
				 * \~
				 */
				void accept(const event::id_t eid, const event::id_t cid) noexcept;
			protected:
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
				void closed(const event::id_t cid, const awh::proto::quic::error_t error) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки изменения состояния соединения
				 *
				 * @param eid    идентификатор события соединения
				 * @param status статус состояния
				 * @param ctx    контекст события
				 *
				 * \~english
				 * @brief Method of the processing of the changing of the state of a connection
				 *
				 * @param eid    identifier of the event of the connection
				 * @param status status of the state
				 * @param ctx    context of the event
				 *
				 * \~
				 */
				void state(const event::id_t eid, const event::status_t status, void * ctx) noexcept;
			protected:
				/**
				 * \~russian
				 * @brief Метод обработки получения данных
				 *
				 * @param eid    идентификатор события соединения
				 * @param buffer буфер входящих данных
				 * @param size   размер буфера входящих данных
				 * @param ctx    контекст события
				 *
				 * \~english
				 * @brief Method of the processing of the receiving of data
				 *
				 * @param eid    identifier of the event of the connection
				 * @param buffer buffer of the incoming data
				 * @param size   size of the buffer of the incoming data
				 * @param ctx    context of the event
				 *
				 * \~
				 */
				void read(const event::id_t eid, const uint8_t * buffer, const size_t size, void * ctx) noexcept;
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
				void stream(const event::id_t cid, const uint64_t sid, const string & data, const bool fin) noexcept;
			public:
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
				void callback(const callback_t & callback) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки поддерживаемых подпротоколов
				 *
				 * @param subprotocols список поддерживаемых подпротоколов
				 *
				 * \~english
				 * @brief Method of setting the supported subprotocols
				 *
				 * @param subprotocols list of the supported subprotocols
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
				 * @brief Метод закрытия соединения кадром закрытия
				 *
				 * @param cid    идентификатор события соединения
				 * @param code   код закрытия соединения
				 * @param reason причина закрытия соединения
				 *
				 * \~english
				 * @brief Method of the closing of a connection by a frame of the closing
				 *
				 * @param cid    identifier of the event of the connection
				 * @param code   code of the closing of the connection
				 * @param reason reason of the closing of the connection
				 *
				 * \~
				 */
				void close(const event::id_t cid, const uint64_t code = 1000, string_view reason = "") noexcept;
				/**
				 * \~russian
				 * @brief Метод закрытия потока HTTP/2 и HTTP/3 кадром закрытия
				 *
				 * @param cid    идентификатор события соединения
				 * @param sid    идентификатор потока
				 * @param code   код закрытия соединения
				 * @param reason причина закрытия соединения
				 *
				 * \~english
				 * @brief Method of the closing of an HTTP/2 and HTTP/3 stream by a frame of the closing
				 *
				 * @param cid    identifier of the event of the connection
				 * @param sid    identifier of the stream
				 * @param code   code of the closing of the connection
				 * @param reason reason of the closing of the connection
				 *
				 * \~
				 */
				void close(const event::id_t cid, const uint64_t sid, const uint64_t code = 1000, string_view reason = "") noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод отправки сообщения соединению
				 *
				 * @param cid    идентификатор события соединения
				 * @param buffer буфер данных сообщения
				 * @param size   размер буфера данных сообщения
				 * @param text   признак текстового сообщения
				 * @return       результат отправки сообщения
				 *
				 * \~english
				 * @brief Method of the sending of a message to a connection
				 *
				 * @param cid    identifier of the event of the connection
				 * @param buffer buffer of the data of the message
				 * @param size   size of the buffer of the data of the message
				 * @param text   sign of a text message
				 * @return       result of the sending of the message
				 *
				 * \~
				 */
				bool send(const event::id_t cid, const void * buffer, const size_t size, const bool text = true) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки сообщения потоку HTTP/2 и HTTP/3
				 *
				 * @param cid    идентификатор события соединения
				 * @param sid    идентификатор потока
				 * @param buffer буфер данных сообщения
				 * @param size   размер буфера данных сообщения
				 * @param text   признак текстового сообщения
				 * @return       результат отправки сообщения
				 *
				 * \~english
				 * @brief Method of the sending of a message to an HTTP/2 and HTTP/3 stream
				 *
				 * @param cid    identifier of the event of the connection
				 * @param sid    identifier of the stream
				 * @param buffer buffer of the data of the message
				 * @param size   size of the buffer of the data of the message
				 * @param text   sign of a text message
				 * @return       result of the sending of the message
				 *
				 * \~
				 */
				bool sendMessage(const event::id_t cid, const uint64_t sid, const void * buffer, const size_t size, const bool text = true) noexcept;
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
				 * @param cts идентификатор шаблона контекста безопасности TLS
				 *
				 * \~english
				 * @brief Constructor with a TLS security context
				 *
				 * @param cts identifier of the template of the TLS security context
				 *
				 * \~
				 */
				explicit Websocket(const tls::coder::id_t cts) noexcept;
				/**
				 * \~russian
				 * @brief Деструктор
				 *
				 * \~english
				 * @brief Destructor
				 *
				 * \~
				 */
				virtual ~Websocket() noexcept;
		} websocket_t;
	};
};

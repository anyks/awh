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
#include <unordered_map>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "server.hpp"
#include "../proto/websocket/server.hpp"
#include "../proto/http/parser/http1/http.hpp"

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
		 * @brief Класс сервера для работы с протоколом WebSocket поверх HTTP/1.1
		 *
		 * \~english
		 * @brief Server class for working with the WebSocket protocol over HTTP/1.1
		 *
		 * \~
		 */
		typedef class __AWH_SHARED_EXPORT__ Websocket : public server_t {
			private:
				/**
				 * \~russian
				 * @brief Структура состояния принятого соединения
				 *
				 * \~english
				 * @brief Structure of the state of an accepted connection
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Peer {
					// Признак выполненного переключения протокола
					bool upgraded;
					// Заголовки запроса переключения протокола
					awh::proto::http::headers_t fields;
					// Парсер HTTP/1.1 запроса переключения протокола
					awh::proto::http::parser_http_t parser;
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
				// Список поддерживаемых сервером подпротоколов
				vector <string> _subprotocols;
			private:
				// Список активных соединений по идентификаторам событий
				unordered_map <event::id_t, peer_t> _peers;
			private:
				/**
				 * \~russian
				 * @brief Метод выполнения переключения протокола на WebSocket
				 *
				 * @param cid  идентификатор события соединения
				 * @param peer состояние соединения
				 *
				 * \~english
				 * @brief Method of the performing of the switching of the protocol to WebSocket
				 *
				 * @param cid  identifier of the event of the connection
				 * @param peer state of the connection
				 *
				 * \~
				 */
				void upgrade(const event::id_t cid, peer_t & peer) noexcept;
				/**
				 * \~russian
				 * @brief Метод диспетчеризации разобранного кадра WebSocket
				 *
				 * @param cid  идентификатор события соединения
				 * @param peer состояние соединения
				 *
				 * \~english
				 * @brief Method of the dispatching of a parsed WebSocket frame
				 *
				 * @param cid  identifier of the event of the connection
				 * @param peer state of the connection
				 *
				 * \~
				 */
				void dispatch(const event::id_t cid, peer_t & peer) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод отправки кадра WebSocket соединению
				 *
				 * @param cid     идентификатор события соединения
				 * @param opcode  код операции кадра
				 * @param payload полезная нагрузка кадра
				 * @param fin     признак завершающего кадра
				 * @return        результат отправки кадра
				 *
				 * \~english
				 * @brief Method of the sending of a WebSocket frame to a connection
				 *
				 * @param cid     identifier of the event of the connection
				 * @param opcode  code of the operation of the frame
				 * @param payload payload of the frame
				 * @param fin     sign of the final frame
				 * @return        result of the sending of the frame
				 *
				 * \~
				 */
				bool sendFrame(const event::id_t cid, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки фазы разбора запроса переключения протокола
				 *
				 * @param cid   идентификатор события соединения
				 * @param sid   идентификатор сообщения парсера
				 * @param phase фаза разбора
				 * @param part  часть сообщения
				 * @return      результат обработки фазы
				 *
				 * \~english
				 * @brief Method of the processing of a phase of the parsing of the request of the switching of the protocol
				 *
				 * @param cid   identifier of the event of the connection
				 * @param sid   identifier of the message of the parser
				 * @param phase phase of the parsing
				 * @param part  part of the message
				 * @return      result of the processing of the phase
				 *
				 * \~
				 */
				bool requestPhase(const event::id_t cid, const uint32_t sid, const awh::proto::http::parser_t::phase_t phase, const awh::proto::http::parser_t::part_t part) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки заголовка запроса переключения протокола
				 *
				 * @param cid   идентификатор события соединения
				 * @param sid   идентификатор сообщения парсера
				 * @param name  имя заголовка
				 * @param value значение заголовка
				 * @param part  часть сообщения
				 * @return      результат обработки заголовка
				 *
				 * \~english
				 * @brief Method of the processing of a header of the request of the switching of the protocol
				 *
				 * @param cid   identifier of the event of the connection
				 * @param sid   identifier of the message of the parser
				 * @param name  name of the header
				 * @param value value of the header
				 * @param part  part of the message
				 * @return      result of the processing of the header
				 *
				 * \~
				 */
				bool requestHeader(const event::id_t cid, const uint32_t sid, const string_view name, const string_view value, const awh::proto::http::parser_t::part_t part) noexcept;
			protected:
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

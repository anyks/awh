/**
 * @file awh.hpp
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
 * \~russian
 * @brief Заголовочный файл единого серверного фасада AWH — приём HTTP и Websocket
 *        на одном слушателе с выбором протокола по первому запросу
 *
 * \~english
 * @brief Header file of the unified AWH server facade — serving HTTP and Websocket
 *        on one listener with protocol selection by the first request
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
#include <map>
#include <memory>
#include <utility>
#include <cstdint>
#include <string_view>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "web.hpp"
#include "../net/uri.hpp"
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
		 * @brief Класс единого сервера AWH
		 *
		 * @details Принимает HTTP и Websocket на одном слушателе. Обычные HTTP-запросы
		 *          обслуживаются HTTP-фронтами WEB, а запросы с переключением протокола
		 *          передаются встроенной Websocket-сессии. В HTTP/2 и HTTP/3
		 *          переключается отдельный поток, поэтому HTTP и Websocket могут
		 *          сосуществовать на одном соединении.
		 *
		 * \~english
		 * @brief Class of the unified AWH server
		 *
		 * @details Serves HTTP and Websocket on one listener. Regular HTTP requests
		 *          are served by the HTTP fronts of WEB, while protocol switch requests
		 *          are passed to the built-in Websocket session. In HTTP/2 and HTTP/3
		 *          a separate stream is switched, so HTTP and Websocket can coexist
		 *          on one connection.
		 *
		 * \~
		 */
		typedef class __AWH_SHARED_EXPORT__ Awh : public web_t {
			public:
				/**
				 * \~russian
				 * @brief Режим обслуживаемых прикладных протоколов
				 *
				 * \~english
				 * @brief Mode of the served application protocols
				 *
				 * \~
				 */
				enum class mode_t : uint8_t {
					BOTH      = 0x00, // Обслуживаются HTTP и Websocket
					HTTP      = 0x01, // Обслуживается только HTTP
					WEBSOCKET = 0x02  // Обслуживается только Websocket
				};
			private:
				/**
				 * \~russian
				 * @brief Состояние Websocket-сессии потока
				 *
				 * \~english
				 * @brief Websocket session state of the stream
				 *
				 * \~
				 */
				struct Socket;
			private:
				/**
				 * \~russian
				 * @brief Открываем базовую перегрузку закрытия, чтобы своя её не прятала
				 *
				 * \~english
				 * @brief Expose the base-class overload of the closure so that our own version doesn't hide it
				 *
				 * \~
				 */
				using web_t::close;
			private:
				/**
				 * \~russian
				 * @brief Структура активации компрессии/декомпрессии Websocket
				 *
				 * \~english
				 * @brief Websocket Compression/Decompression Activation Structure
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Permessage {
					// Признак сжатия исходящих сообщений permessage-deflate
					bool encode;
					// Признак приёма сжатых сообщений permessage-deflate
					bool decode;
					/**
					 * \~russian
					 * @brief Конструктор структуры активации компрессии/декомпрессии Websocket
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit Permessage() noexcept;
				} permessage_t;
			private:
				// Признак прямого Websocket без HTTP-рукопожатия
				bool _direct;
			private:
				// Предельный размер сообщения Websocket (0 — предел не задан)
				size_t _maxMessage;
			private:
				// Режим обслуживаемых прикладных протоколов
				mode_t _mode;
				// Объект криптографии для выработки ключей Websocket
				crypto_t _crypto;
			private:
				// Параметры компрессии Websocket-сессии
				permessage_t _permessage;
			private:
				// Версия протокола HTTP активного фасада
				proto::http::version_t _version;
			private:
				// Список разрешённых источников запроса Websocket
				vector <string> _origins;
				// Список поддерживаемых подпротоколов Websocket
				vector <string> _subprotocols;
			private:
				// Websocket-сессии по паре идентификаторов соединения и потока
				map <pair <event::id_t, uint64_t>, unique_ptr <Socket>> _sockets;
			private:
				/**
				 * \~russian
				 * @brief Метод досылки очереди Websocket-сессии
				 *
				 * @param session состояние сессии
				 *
				 * \~english
				 * @brief Method of flushing the queue of a Websocket session
				 *
				 * @param session session state
				 *
				 * \~
				 */
				void flush(Socket & session) noexcept;
				/**
				 * \~russian
				 * @brief Метод диспетчеризации разобранного кадра
				 *
				 * @param session состояние сессии
				 * @return        признак продолжения разбора
				 *
				 * \~english
				 * @brief Method of dispatching a parsed frame
				 *
				 * @param session session state
				 * @return        sign of the parsing continuation
				 *
				 * \~
				 */
				bool dispatch(Socket & session) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод поиска Websocket-сессии потока
				 *
				 * @param cid идентификатор события соединения
				 * @param sid идентификатор потока
				 * @return    состояние сессии либо nullptr
				 *
				 * \~english
				 * @brief Method of finding the Websocket session of a stream
				 *
				 * @param cid identifier of the connection event
				 * @param sid identifier of the stream
				 * @return    session state or nullptr
				 *
				 * \~
				 */
				Socket * socket(const event::id_t cid, const uint64_t sid) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод разбора и диспетчеризации кадров Websocket
				 *
				 * @param session состояние сессии
				 * @param data    буфер входящих октетов
				 * @param size    размер буфера входящих октетов
				 * @return        признак продолжения разбора
				 *
				 * \~english
				 * @brief Method of parsing and dispatching Websocket frames
				 *
				 * @param session session state
				 * @param data    buffer of incoming octets
				 * @param size    size of the incoming octet buffer
				 * @return        sign of the parsing continuation
				 *
				 * \~
				 */
				bool parse(Socket & session, const uint8_t * data, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки октетов Websocket-сессии
				 *
				 * @param session состояние сессии
				 * @param buffer  буфер октетов
				 * @param size    размер буфера октетов
				 * @return        результат отправки
				 *
				 * \~english
				 * @brief Method of sending octets of a Websocket session
				 *
				 * @param session session state
				 * @param buffer  buffer of octets
				 * @param size    size of the octet buffer
				 * @return        result of the sending
				 *
				 * \~
				 */
				bool sendOctets(Socket & session, const uint8_t * buffer, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки кадра Websocket
				 *
				 * @param session состояние сессии
				 * @param opcode  код операции кадра
				 * @param payload полезная нагрузка кадра
				 * @param fin     признак завершающего кадра
				 * @return        результат отправки
				 *
				 * \~english
				 * @brief Method of sending a Websocket frame
				 *
				 * @param session session state
				 * @param opcode  opcode of the frame
				 * @param payload payload of the frame
				 * @param fin     sign of the final frame
				 * @return        result of the sending
				 *
				 * \~
				 */
				bool frame(Socket & session, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки прямых данных соединения
				 *
				 * @param cid    идентификатор события соединения
				 * @param buffer буфер данных
				 * @param size   размер буфера данных
				 * @return       признак обработки данных
				 *
				 * \~english
				 * @brief Method of processing direct connection data
				 *
				 * @param cid    identifier of the connection event
				 * @param buffer buffer of data
				 * @param size   size of the data buffer
				 * @return       sign of the data processing
				 *
				 * \~
				 */
				bool directRead(const event::id_t cid, const uint8_t * buffer, const size_t size) noexcept override;
				/**
				 * \~russian
				 * @brief Метод проверки прямого протокола соединения
				 *
				 * @param cid      идентификатор события соединения
				 * @param type     тип сокета соединения
				 * @param protocol протокол транспорта соединения
				 * @return         признак перехвата соединения
				 *
				 * \~english
				 * @brief Method of checking a direct protocol of a connection
				 *
				 * @param cid      identifier of the connection event
				 * @param type     socket type of the connection
				 * @param protocol transport protocol of the connection
				 * @return         sign of the connection interception
				 *
				 * \~
				 */
				bool directProtocol(const event::id_t cid, const event::type_t type, const event::protocol_t protocol) noexcept override;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки закрытия соединения с переключёнными потоками
				 *
				 * @param cid идентификатор события соединения
				 *
				 * \~english
				 * @brief Method of processing the closure of a connection with switched streams
				 *
				 * @param cid identifier of the connection event
				 *
				 * \~
				 */
				void upgradeClosed(const event::id_t cid) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки готовности переключённого потока к записи
				 *
				 * @param cid идентификатор события соединения
				 * @param sid идентификатор потока
				 *
				 * \~english
				 * @brief Method of processing the readiness of a switched stream for writing
				 *
				 * @param cid identifier of the connection event
				 * @param sid identifier of the stream
				 *
				 * \~
				 */
				void upgradeWritable(const event::id_t cid, const uint64_t sid) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки данных переключённого потока
				 *
				 * @param cid  идентификатор события соединения
				 * @param sid  идентификатор потока
				 * @param data буфер данных
				 * @param size размер буфера данных
				 * @param fin  признак завершения потока
				 *
				 * \~english
				 * @brief Method of processing data of a switched stream
				 *
				 * @param cid  identifier of the connection event
				 * @param sid  identifier of the stream
				 * @param data buffer of data
				 * @param size size of the data buffer
				 * @param fin  sign of the stream completion
				 *
				 * \~
				 */
				void upgradeData(const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool fin) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки запроса переключения протокола
				 *
				 * @param cid     идентификатор события соединения
				 * @param sid     идентификатор потока
				 * @param request разобранный запрос клиента
				 * @param headers заголовки запроса клиента
				 * @return        признак перехвата запроса
				 *
				 * \~english
				 * @brief Method of processing a protocol switch request
				 *
				 * @param cid     identifier of the connection event
				 * @param sid     identifier of the stream
				 * @param request parsed client request
				 * @param headers headers of the client request
				 * @return        sign of the request interception
				 *
				 * \~
				 */
				bool upgradeRequest(const event::id_t cid, const uint64_t sid, const proto::http::request_t & request, const proto::http::headers_t & headers) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод установки режима обслуживаемых протоколов
				 *
				 * @param mode режим обслуживаемых протоколов
				 *
				 * \~english
				 * @brief Method of setting the mode of the served protocols
				 *
				 * @param mode mode of the served protocols
				 *
				 * \~
				 */
				void mode(const mode_t mode) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод настройки слушателя по адресу
				 *
				 * @param url адрес слушателя
				 * @return    результат настройки
				 *
				 * \~english
				 * @brief Method of configuring the listener by the address
				 *
				 * @param url listener address
				 * @return    result of the configuration
				 *
				 * \~
				 */
				bool bind(const uri_t & url) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки предельного размера сообщения Websocket
				 *
				 * @param size предельный размер сообщения в октетах (0 — предел не задан)
				 *
				 * \~english
				 * @brief Method of setting the limit of the size of a Websocket message
				 *
				 * @param size limit of the size of a message in octets (0 — the limit is not set)
				 *
				 * \~
				 */
				void maxMessage(const size_t size) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод включения прямого Websocket без HTTP-рукопожатия
				 *
				 * @param enabled признак включения прямого режима
				 *
				 * \~english
				 * @brief Method of enabling direct Websocket without an HTTP handshake
				 *
				 * @param enabled sign of enabling the direct mode
				 *
				 * \~
				 */
				void direct(const bool enabled = true) noexcept;
				/**
				 * \~russian
				 * @brief Метод включения permessage-deflate
				 *
				 * @param enabled признак включения сжатия сообщений
				 *
				 * \~english
				 * @brief Method of enabling permessage-deflate
				 *
				 * @param enabled sign of enabling message compression
				 *
				 * \~
				 */
				void permessageDeflate(const bool enabled = true) noexcept;
				/**
				 * \~russian
				 * @brief Метод включения направления permessage-deflate
				 *
				 * @param event   направление обработки данных
				 * @param enabled признак включения сжатия направления
				 *
				 * \~english
				 * @brief Method of enabling a direction of permessage-deflate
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
				 * @brief Метод установки версии протокола HTTP
				 *
				 * @param version версия протокола HTTP
				 *
				 * \~english
				 * @brief Method of setting the HTTP protocol version
				 *
				 * @param version HTTP protocol version
				 *
				 * \~
				 */
				void version(const proto::http::version_t version) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки списка разрешённых источников запроса Websocket
				 *
				 * @param origins список разрешённых значений заголовка Origin (пустой — проверка не ведётся)
				 *
				 * \~english
				 * @brief Method of setting the list of the allowed origins of a Websocket request
				 *
				 * @param origins list of the allowed values of the Origin header (empty — the check is not kept)
				 *
				 * \~
				 */
				void origins(const vector <string> & origins) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки списка поддерживаемых подпротоколов Websocket
				 *
				 * @param subprotocols список поддерживаемых подпротоколов
				 *
				 * \~english
				 * @brief Method of setting the list of the supported Websocket subprotocols
				 *
				 * @param subprotocols list of the supported subprotocols
				 *
				 * \~
				 */
				void subprotocols(const vector <string> & subprotocols) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод закрытия Websocket-сессии потока
				 *
				 * @param cid    идентификатор события соединения
				 * @param sid    идентификатор потока
				 * @param code   код закрытия
				 * @param reason причина закрытия
				 *
				 * \~english
				 * @brief Method of closing the Websocket session of a stream
				 *
				 * @param cid    identifier of the connection event
				 * @param sid    identifier of the stream
				 * @param code   close code
				 * @param reason close reason
				 *
				 * \~
				 */
				void close(const event::id_t cid, const uint64_t sid, const uint64_t code = 1000, string_view reason = "") noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод отправки PING Websocket
				 *
				 * @param cid    идентификатор события соединения
				 * @param sid    идентификатор потока
				 * @param buffer буфер полезной нагрузки
				 * @param size   размер полезной нагрузки
				 * @return       результат отправки
				 *
				 * \~english
				 * @brief Method of sending a Websocket PING
				 *
				 * @param cid    identifier of the connection event
				 * @param sid    identifier of the stream
				 * @param buffer payload buffer
				 * @param size   payload size
				 * @return       result of the sending
				 *
				 * \~
				 */
				bool ping(const event::id_t cid, const uint64_t sid, const void * buffer = nullptr, const size_t size = 0) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки сообщения Websocket
				 *
				 * @param cid    идентификатор события соединения
				 * @param sid    идентификатор потока
				 * @param buffer буфер полезной нагрузки
				 * @param size   размер полезной нагрузки
				 * @param text   признак текстового сообщения
				 * @return       результат отправки
				 *
				 * \~english
				 * @brief Method of sending a Websocket message
				 *
				 * @param cid    identifier of the connection event
				 * @param sid    identifier of the stream
				 * @param buffer payload buffer
				 * @param size   payload size
				 * @param text   sign of a text message
				 * @return       result of the sending
				 *
				 * \~
				 */
				bool sendMessage(const event::id_t cid, const uint64_t sid, const void * buffer, const size_t size, const bool text = true) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Конструктор класса единого сервера AWH
				 *
				 * \~english
				 * @brief Constructor of the class
				 *
				 * \~
				 */
				explicit Awh() noexcept;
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
				explicit Awh(const tls::coder::id_t cts) noexcept;
				/**
				 * \~russian
				 * @brief Деструктор класса единого сервера AWH
				 *
				 * \~english
				 * @brief Destructor of the class
				 *
				 * \~
				 */
				virtual ~Awh() noexcept override;
		} awh_t;
	};
};

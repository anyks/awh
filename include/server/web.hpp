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
 * @brief Заголовочный файл серверного фасада WEB (HTTP) — класс Web, обслуживающий
 *        HTTP-запросы и ответы поверх HTTP/1.1, HTTP/2, HTTP/3 и SCTP
 *
 * \~english
 * @brief Header file of the WEB (HTTP) server facade — the Web class serving
 *        HTTP requests and responses over HTTP/1.1, HTTP/2, HTTP/3 and SCTP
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
#include "server.hpp"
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
		 * @brief Класс сервера для работы с WEB (HTTP)
		 *
		 * @details Транспорт задаётся версией HTTP: HTTP/1.1 поверх TCP, HTTP/2 и HTTP/3 поверх
		 *          мультиплексированных потоков, а также SCTP. Протокольные фронты скрыты
		 *          в приватных вложенных классах модуля.
		 *
		 * \~english
		 * @brief Server class for working with WEB (HTTP)
		 *
		 * @details The transport is set by the HTTP version: HTTP/1.1 over TCP, HTTP/2 and HTTP/3 over
		 *          multiplexed streams, and also SCTP. The protocol fronts are hidden
		 *          in the private nested classes of the module.
		 *
		 * \~
		 */
		typedef class __AWH_SHARED_EXPORT__ Web : public server_t {
			private:
				/**
				 * \~russian
				 * @brief Базовый протокольный фронт сервера
				 *
				 * \~english
				 * @brief Base protocol front of the server
				 *
				 * \~
				 */
				class Front;
				/**
				 * \~russian
				 * @brief Протокольный фронт сервера HTTP/1.1
				 *
				 * \~english
				 * @brief Protocol front of the HTTP/1.1 server
				 *
				 * \~
				 */
				class Http1;
				/**
				 * \~russian
				 * @brief Протокольный фронт сервера HTTP/2
				 *
				 * \~english
				 * @brief Protocol front of the HTTP/2 server
				 *
				 * \~
				 */
				class Http2;
				/**
				 * \~russian
				 * @brief Протокольный фронт сервера HTTP/3
				 *
				 * \~english
				 * @brief Protocol front of the HTTP/3 server
				 *
				 * \~
				 */
				class Http3;
			private:
				/**
				 * \~russian
				 * @brief Параметры слушателя сервера
				 *
				 * \~english
				 * @brief Parameters of a listener of the server
				 *
				 * \~
				 */
				typedef struct Listener {
					// Тип сокета слушателя
					event::type_t type;
					// Протокол слушателя
					event::protocol_t protocol;
					/**
					 * \~russian
					 * @brief Конструктор структуры Параметры слушателя сервера
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit Listener() noexcept;
				} listener_t;
			private:
				/**
				 * \~russian
				 * @brief Открываем базовую перегрузку отправки, чтобы своя её не прятала
				 *
				 * \~english
				 * @brief Expose the base overload of the send method so that a custom implementation doesn't hide it
				 *
				 * \~
				 */
				using server_t::send;
				/**
				 * \~russian
				 * @brief Открываем базовую перегрузку источника данных, чтобы своя её не прятала
				 *
				 * \~english
				 * @brief We expose the base overload of the data source so that our own implementation doesn't hide it
				 *
				 * \~
				 */
				using server_t::dataSource;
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
			private:
				// Флаг мультипротокольного режима
				bool _multi;
			private:
				// Версия протокола HTTP
				proto::http::version_t _version;
			private:
				// Общий модуль HTTP-авторизации сервера, хранящий состояние nonce между запросами
				proto::http::auth_t _auth;
				// Алгоритм хэширования HTTP-авторизации
				proto::http::auth_t::hash_t _hash;
				// Режим HTTP-авторизации
				proto::http::auth_t::mode_t _mode;
				// Схема HTTP-авторизации
				proto::http::auth_t::type_t _scheme;
				// Алгоритм хэширования, установленный в общем модуле HTTP-авторизации
				proto::http::auth_t::hash_t _authHash;
				// Функции обратного вызова HTTP-авторизации
				proto::http::auth_t::callback_t _callbacks;
			private:
				// Название сервера для Digest-авторизации
				string _realm;
			private:
				// Список поддерживаемых встроенных кодеков компрессии
				vector <compressor::method_t> _compressors;
			private:
				// Параметры зарегистрированных слушателей
				unordered_map <event::id_t, listener_t> _listeners;
				// Буферы преамбулы HTTP/2 по слушателям
				unordered_map <event::id_t, vector <uint8_t>> _preface;
				// Протокольные фронты соединений по идентификаторам
				unordered_map <event::id_t, unique_ptr <Front>> _fronts;
				// Карта произвольных кодеков компрессии и декомпрессии по имени кодирования
				unordered_map <string, pair <compress_callback_t, decompress_callback_t>> _codecs;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки открытия соединения
				 *
				 * @param cid идентификатор события соединения
				 *
				 * \~english
				 * @brief Method of the processing of the opening of a connection
				 *
				 * @param cid identifier of the event of the connection
				 *
				 * \~
				 */
				void opened(const event::id_t cid) noexcept override;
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
				 * @brief Метод обработки принятия соединения
				 *
				 * @param eid идентификатор события слушателя
				 * @param cid идентификатор события соединения
				 *
				 * \~english
				 * @brief Method of the processing of the acceptance of a connection
				 *
				 * @param eid identifier of the event of the listener
				 * @param cid identifier of the event of the connection
				 *
				 * \~
				 */
				void accept(const event::id_t eid, const event::id_t cid) noexcept override;
				/**
				 * \~russian
				 * @brief Метод создания протокольного фронта соединения
				 *
				 * @param cid     идентификатор события соединения
				 * @param version версия протокола HTTP
				 *
				 * \~english
				 * @brief Method of the creation of the protocol front of a connection
				 *
				 * @param cid     identifier of the event of the connection
				 * @param version version of the HTTP protocol
				 *
				 * \~
				 */
				void front(const event::id_t cid, const proto::http::version_t version) noexcept;
				/**
				 * \~russian
				 * @brief Метод распознавания преамбулы HTTP/2 на открытом соединении
				 *
				 * @param eid    идентификатор события слушателя
				 * @param buffer буфер входящих данных
				 * @param size   размер буфера входящих данных
				 * @return       признак распознанного протокола
				 *
				 * \~english
				 * @brief Method of the recognition of the HTTP/2 preface on an open connection
				 *
				 * @param eid    identifier of the event of the listener
				 * @param buffer buffer of the incoming data
				 * @param size   size of the buffer of the incoming data
				 * @return       sign of the recognized protocol
				 *
				 * \~
				 */
				bool sniff(const event::id_t eid, const uint8_t * buffer, const size_t size) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки состояния TLS
				 *
				 * @param id    идентификатор события TLS
				 * @param eid   идентификатор события слушателя
				 * @param state состояние TLS
				 *
				 * \~english
				 * @brief Method of the processing of the state of TLS
				 *
				 * @param id    identifier of the event of TLS
				 * @param eid   identifier of the event of the listener
				 * @param state state of TLS
				 *
				 * \~
				 */
				void stateTLS(const tls::coder::id_t id, const event::id_t eid, const tls::coder::state_t state) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки событий TLS
				 *
				 * @param id     идентификатор события TLS
				 * @param eid    идентификатор события слушателя
				 * @param event  тип события TLS
				 * @param buffer буфер данных
				 * @param size   размер буфера данных
				 * @param ctx    контекст события
				 *
				 * \~english
				 * @brief Method of the processing of the events of TLS
				 *
				 * @param id     identifier of the event of TLS
				 * @param eid    identifier of the event of the listener
				 * @param event  type of the event of TLS
				 * @param buffer buffer of the data
				 * @param size   size of the buffer of the data
				 * @param ctx    context of the event
				 *
				 * \~
				 */
				void processTLS(const tls::coder::id_t id, const event::id_t eid, const tls::coder::event_t event, const uint8_t * buffer, const size_t size, void * ctx) noexcept override;
			private:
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
				 * @brief Метод обработки статуса события
				 *
				 * @param eid    идентификатор события
				 * @param status статус события
				 * @param ctx    контекст события
				 *
				 * \~english
				 * @brief Method of the processing of the status of an event
				 *
				 * @param eid    identifier of the event
				 * @param status status of the event
				 * @param ctx    context of the event
				 *
				 * \~
				 */
				void state(const event::id_t eid, const event::status_t status, void * ctx) noexcept override;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки получения данных соединения
				 *
				 * @param eid    идентификатор события соединения
				 * @param buffer буфер входящих данных
				 * @param size   размер буфера входящих данных
				 * @param ctx    контекст события
				 *
				 * \~english
				 * @brief Method of the processing of the receipt of the data of a connection
				 *
				 * @param eid    identifier of the event of the connection
				 * @param buffer buffer of the incoming data
				 * @param size   size of the buffer of the incoming data
				 * @param ctx    context of the event
				 *
				 * \~
				 */
				void read(const event::id_t eid, const uint8_t * buffer, const size_t size, void * ctx) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки освобождения буфера отправки
				 *
				 * @param eid    идентификатор события соединения
				 * @param status статус освобождения
				 * @param size   объём освободившегося буфера
				 * @param ctx    контекст события
				 *
				 * \~english
				 * @brief Method of the processing of the release of the sending buffer
				 *
				 * @param eid    identifier of the event of the connection
				 * @param status status of the release
				 * @param size   volume of the released buffer
				 * @param ctx    context of the event
				 *
				 * \~
				 */
				void available(const event::id_t eid, const event::status_t status, const size_t size, void * ctx) noexcept override;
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
				using server_t::message;
				/**
				 * \~russian
				 * @brief Метод обработки сообщения SCTP вместе с метаданными потока
				 *
				 * @param eid  идентификатор события соединения
				 * @param data буфер данных
				 * @param size размер буфера данных
				 * @param info сведения о потоке SCTP
				 * @param ctx  контекст события
				 *
				 * \~english
				 * @brief Method of the processing of an SCTP message together with the metadata of the stream
				 *
				 * @param eid  identifier of the event of the connection
				 * @param data buffer of the data
				 * @param size size of the buffer of the data
				 * @param info information about the SCTP stream
				 * @param ctx  context of the event
				 *
				 * \~
				 */
				void message(const event::id_t eid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t & info, void * ctx) noexcept;
			#endif
			protected:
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
				virtual bool directRead(const event::id_t cid, const uint8_t * buffer, const size_t size) noexcept;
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
				virtual bool directProtocol(const event::id_t cid, const event::type_t type, const event::protocol_t protocol) noexcept;
			protected:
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
				virtual void upgradeClosed(const event::id_t cid) noexcept;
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
				virtual void upgradeWritable(const event::id_t cid, const uint64_t sid) noexcept;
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
				virtual void upgradeData(const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool fin) noexcept;
			protected:
				/**
				 * \~russian
				 * @brief Метод отправки заголовков ответа переключения протокола
				 *
				 * @param cid     идентификатор события соединения
				 * @param sid     идентификатор потока
				 * @param headers заголовки ответа
				 * @return        результат отправки
				 *
				 * \~english
				 * @brief Method of sending the headers of a protocol switch response
				 *
				 * @param cid     identifier of the connection event
				 * @param sid     identifier of the stream
				 * @param headers response headers
				 * @return        result of the sending
				 *
				 * \~
				 */
				virtual bool upgradeHeaders(const event::id_t cid, const uint64_t sid, const proto::http::headers_t & headers) noexcept;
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
				virtual bool upgradeRequest(const event::id_t cid, const uint64_t sid, const proto::http::request_t & request, const proto::http::headers_t & headers) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод остановки работы сервера
				 *
				 * \~english
				 * @brief Method of stopping the server
				 *
				 * \~
				 */
				void stop() noexcept override;
				/**
				 * \~russian
				 * @brief Метод запуска работы сервера
				 *
				 * \~english
				 * @brief Method of starting the server
				 *
				 * \~
				 */
				void start() noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод запуска прослушивания соединений
				 *
				 * @param max максимальное число соединений
				 * @return    результат запуска прослушивания
				 *
				 * \~english
				 * @brief Method of starting the listening of connections
				 *
				 * @param max maximum number of connections
				 * @return    result of the starting of the listening
				 *
				 * \~
				 */
				bool listen(const uint16_t max) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод установки названия сервера для Digest-авторизации
				 *
				 * @param realm название сервера
				 *
				 * \~english
				 * @brief Method of setting the server name for the Digest authorization
				 *
				 * @param realm server name
				 *
				 * \~
				 */
				void realm(string_view realm) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки мультипротокольного режима работы
				 *
				 * @param enabled признак мультипротокольного режима
				 *
				 * \~english
				 * @brief Method of setting the multiprotocol mode of the work
				 *
				 * @param enabled sign of the multiprotocol mode
				 *
				 * \~
				 */
				void multi(const bool enabled = true) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки режима HTTP-авторизации
				 *
				 * @param mode режим HTTP-авторизации
				 *
				 * \~english
				 * @brief Method of setting the mode of the HTTP authorization
				 *
				 * @param mode mode of the HTTP authorization
				 *
				 * \~
				 */
				void mode(const proto::http::auth_t::mode_t mode) noexcept;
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
				void callback(const callback_t & callback) noexcept override;
				/**
				 * \~russian
				 * @brief Метод установки схемы HTTP-авторизации
				 *
				 * @param type схема авторизации (NONE отключает проверку)
				 * @param hash алгоритм хэширования для DIGEST и HMAC
				 *
				 * \~english
				 * @brief Method of setting the HTTP authorization scheme
				 *
				 * @param type authorization scheme (NONE disables the checking)
				 * @param hash hashing algorithm for DIGEST and HMAC
				 *
				 * \~
				 */
				void scheme(const proto::http::auth_t::type_t type, const proto::http::auth_t::hash_t hash = proto::http::auth_t::hash_t::MD5) noexcept;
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
				 * @brief Метод установки функции проверки токена доступа
				 *
				 * @param callback функция проверки токена доступа
				 *
				 * \~english
				 * @brief Method of setting the access token checking function
				 *
				 * @param callback access token checking function
				 *
				 * \~
				 */
				void callbackCheckToken(function <bool (const string &)> callback) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки функции извлечения секретного ключа по идентификатору ключа
				 *
				 * @param callback функция извлечения секретного ключа
				 *
				 * \~english
				 * @brief Method of setting the secret key extraction function by the key identifier
				 *
				 * @param callback secret key extraction function
				 *
				 * \~
				 */
				void callbackExtractKey(function <string (const string &)> callback) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки функции извлечения пароля по логину
				 *
				 * @param callback функция извлечения пароля
				 *
				 * \~english
				 * @brief Method of setting the password extraction function by login
				 *
				 * @param callback password extraction function
				 *
				 * \~
				 */
				void callbackExtractPass(function <string (const string &)> callback) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки функции проверки пары логин/пароль
				 *
				 * @param callback функция проверки пары логин/пароль
				 *
				 * \~english
				 * @brief Method of setting the login/password checking function
				 *
				 * @param callback login/password checking function
				 *
				 * \~
				 */
				void callbackCheckUser(function <bool (const string &, const string &)> callback) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод добавления дополнительного слушателя сервера
				 *
				 * @param family   семейство адресов
				 * @param type     тип сокета
				 * @param protocol протокол транспорта
				 * @param host     адрес хоста
				 * @param port     порт сервера
				 * @param max      максимальное число соединений
				 * @return         идентификатор события слушателя
				 *
				 * \~english
				 * @brief Method of adding an additional listener of the server
				 *
				 * @param family   family of the addresses
				 * @param type     type of the socket
				 * @param protocol protocol of the transport
				 * @param host     host address
				 * @param port     port of the server
				 * @param max      maximum number of connections
				 * @return         identifier of the event of the listener
				 *
				 * \~
				 */
				event::id_t addListener(const event::family_t family, const event::type_t type, const event::protocol_t protocol, string_view host, const uint16_t port, const uint16_t max = 100) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод отправки PING (проверка живости соединения)
				 *
				 * @param cid   идентификатор события соединения
				 * @param token токен для сопоставления с ответом
				 * @return      признак постановки PING к отправке
				 *
				 * \~english
				 * @brief Method of sending a PING (the liveness check of the connection)
				 *
				 * @param cid   identifier of the event of the connection
				 * @param token token for matching with the answer
				 * @return      sign of the putting of the PING into the sending queue
				 *
				 * \~
				 */
				bool ping(const event::id_t cid, const uint64_t token = 0) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод отправки ответа фиксированным буфером
				 *
				 * @param cid     идентификатор события соединения
				 * @param sid     идентификатор потока
				 * @param headers заголовки ответа с провайдером response_t
				 * @param buffer  буфер тела ответа
				 * @param size    размер буфера тела ответа
				 * @return        результат отправки
				 *
				 * \~english
				 * @brief Method of sending a response by a fixed buffer
				 *
				 * @param cid     identifier of the event of the connection
				 * @param sid     identifier of the stream
				 * @param headers headers of the response with the response_t provider
				 * @param buffer  buffer of the body of the response
				 * @param size    size of the buffer of the body of the response
				 * @return        result of the sending
				 *
				 * \~
				 */
				bool send(const event::id_t cid, const uint64_t sid, const proto::http::headers_t & headers, const void * buffer = nullptr, const size_t size = 0) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки ответа фиксированным буфером по коду и сообщению
				 *
				 * @param cid     идентификатор события соединения
				 * @param sid     идентификатор потока
				 * @param code    код ответа сервера
				 * @param message сообщение ответа сервера
				 * @param headers заголовки ответа
				 * @param buffer  буфер тела ответа
				 * @param size    размер буфера тела ответа
				 * @return        результат отправки
				 *
				 * \~english
				 * @brief Method of sending a response by a fixed buffer by a code and a message
				 *
				 * @param cid     identifier of the event of the connection
				 * @param sid     identifier of the stream
				 * @param code    code of the response of the server
				 * @param message message of the response of the server
				 * @param headers headers of the response
				 * @param buffer  buffer of the body of the response
				 * @param size    size of the buffer of the body of the response
				 * @return        result of the sending
				 *
				 * \~
				 */
				bool send(const event::id_t cid, const uint64_t sid, const uint16_t code, const string & message, const proto::http::headers_t & headers, const void * buffer = nullptr, const size_t size = 0) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод завершения поточной отправки ответа
				 *
				 * @param cid идентификатор события соединения
				 * @param sid идентификатор потока
				 * @return    результат завершения
				 *
				 * \~english
				 * @brief Method of the completion of the streaming sending of a response
				 *
				 * @param cid identifier of the event of the connection
				 * @param sid identifier of the stream
				 * @return    result of the completion
				 *
				 * \~
				 */
				bool sendEnd(const event::id_t cid, const uint64_t sid) noexcept;
				/**
				 * \~russian
				 * @brief Метод назначения вытягивающего источника тела ответа
				 *
				 * @param cid    идентификатор события соединения
				 * @param sid    идентификатор потока
				 * @param source источник тела ответа
				 * @return       результат назначения
				 *
				 * \~english
				 * @brief Method of assigning a pulling source of the body of a response
				 *
				 * @param cid    identifier of the event of the connection
				 * @param sid    identifier of the stream
				 * @param source source of the body of the response
				 * @return       result of the assignment
				 *
				 * \~
				 */
				bool dataSource(const event::id_t cid, const uint64_t sid, const body_source_t & source) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки трейлеров ответа
				 *
				 * @param cid      идентификатор события соединения
				 * @param sid      идентификатор потока
				 * @param trailers трейлеры ответа
				 * @return         результат отправки
				 *
				 * \~english
				 * @brief Method of sending the trailers of a response
				 *
				 * @param cid      identifier of the event of the connection
				 * @param sid      identifier of the stream
				 * @param trailers trailers of the response
				 * @return         result of the sending
				 *
				 * \~
				 */
				bool sendTrailers(const event::id_t cid, const uint64_t sid, const proto::http::headers_t & trailers) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки части тела ответа
				 *
				 * @param cid       идентификатор события соединения
				 * @param sid       идентификатор потока
				 * @param buffer    буфер части тела
				 * @param size      размер буфера части тела
				 * @param endStream признак завершения ответа
				 * @return          результат отправки
				 *
				 * \~english
				 * @brief Method of sending a part of the body of a response
				 *
				 * @param cid       identifier of the event of the connection
				 * @param sid       identifier of the stream
				 * @param buffer    buffer of the part of the body
				 * @param size      size of the buffer of the part of the body
				 * @param endStream sign of the completion of the response
				 * @return          result of the sending
				 *
				 * \~
				 */
				bool sendData(const event::id_t cid, const uint64_t sid, const void * buffer, const size_t size, const bool endStream = false) noexcept;
				/**
				 * \~russian
				 * @brief Метод начала поточной отправки ответа заголовками
				 *
				 * @param cid       идентификатор события соединения
				 * @param sid       идентификатор потока
				 * @param headers   заголовки ответа с провайдером response_t
				 * @param endStream признак завершения ответа
				 * @return          результат отправки
				 *
				 * \~english
				 * @brief Method of the beginning of the streaming sending of a response by headers
				 *
				 * @param cid       identifier of the event of the connection
				 * @param sid       identifier of the stream
				 * @param headers   headers of the response with the response_t provider
				 * @param endStream sign of the completion of the response
				 * @return          result of the sending
				 *
				 * \~
				 */
				bool sendHeaders(const event::id_t cid, const uint64_t sid, const proto::http::headers_t & headers, const bool endStream = false) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения разобранного адреса запроса
				 *
				 * @param cid идентификатор события соединения
				 * @param sid идентификатор потока
				 * @return    разобранный адрес запроса
				 *
				 * \~english
				 * @brief Method of obtaining the parsed address of the request
				 *
				 * @param cid identifier of the event of the connection
				 * @param sid identifier of the stream
				 * @return    parsed address of the request
				 *
				 * \~
				 */
				uri_t requestURI(const event::id_t cid, const uint64_t sid) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения собранного тела запроса
				 *
				 * @param cid идентификатор события соединения
				 * @param sid идентификатор потока
				 * @return    тело запроса либо nullptr
				 *
				 * \~english
				 * @brief Method of obtaining the assembled body of the request
				 *
				 * @param cid identifier of the event of the connection
				 * @param sid identifier of the stream
				 * @return    body of the request or nullptr
				 *
				 * \~
				 */
				const vector <uint8_t> * body(const event::id_t cid, const uint64_t sid) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения собранных заголовков запроса
				 *
				 * @param cid идентификатор события соединения
				 * @param sid идентификатор потока
				 * @return    заголовки запроса либо nullptr
				 *
				 * \~english
				 * @brief Method of obtaining the assembled headers of the request
				 *
				 * @param cid identifier of the event of the connection
				 * @param sid identifier of the stream
				 * @return    headers of the request or nullptr
				 *
				 * \~
				 */
				const proto::http::headers_t * headers(const event::id_t cid, const uint64_t sid) const noexcept;
				/**
				 * \~russian
				 * @brief Метод получения собранных трейлеров запроса
				 *
				 * @param cid идентификатор события соединения
				 * @param sid идентификатор потока
				 * @return    трейлеры запроса либо nullptr
				 *
				 * \~english
				 * @brief Method of obtaining the assembled trailers of the request
				 *
				 * @param cid identifier of the event of the connection
				 * @param sid identifier of the stream
				 * @return    trailers of the request or nullptr
				 *
				 * \~
				 */
				const proto::http::headers_t * trailers(const event::id_t cid, const uint64_t sid) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения провайдера запроса
				 *
				 * @param cid идентификатор события соединения
				 * @param sid идентификатор потока
				 * @return    провайдер запроса либо nullptr
				 *
				 * \~english
				 * @brief Method of obtaining the provider of the request
				 *
				 * @param cid identifier of the event of the connection
				 * @param sid identifier of the stream
				 * @return    provider of the request or nullptr
				 *
				 * \~
				 */
				const proto::http::provider_t * request(const event::id_t cid, const uint64_t sid) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод закрытия соединения
				 *
				 * @param cid    идентификатор события соединения
				 * @param code   код закрытия
				 * @param reason причина закрытия
				 *
				 * \~english
				 * @brief Method of closing the connection
				 *
				 * @param cid    identifier of the event of the connection
				 * @param code   code of the closing
				 * @param reason reason of the closing
				 *
				 * \~
				 */
				void close(const event::id_t cid, const uint64_t code = 0, string_view reason = "") noexcept override;
				/**
				 * \~russian
				 * @brief Метод закрытия потока соединения
				 *
				 * @param cid    идентификатор события соединения
				 * @param sid    идентификатор потока
				 * @param code   код закрытия
				 * @param reason причина закрытия
				 *
				 * \~english
				 * @brief Method of closing a stream of the connection
				 *
				 * @param cid    identifier of the event of the connection
				 * @param sid    identifier of the stream
				 * @param code   code of the closing
				 * @param reason reason of the closing
				 *
				 * \~
				 */
				void close(const event::id_t cid, const uint64_t sid, const uint64_t code = 0, string_view reason = "") noexcept;
			public:
				/**
				 * \~russian
				 * @brief Конструктор класса сервера для работы с WEB (HTTP)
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
				 * @param cts идентификатор шаблона контекста безопасности TLS
				 *
				 * \~english
				 * @brief Constructor with a TLS security context
				 *
				 * @param cts identifier of the template of the TLS security context
				 *
				 * \~
				 */
				explicit Web(const tls::coder::id_t cts) noexcept;
				/**
				 * \~russian
				 * @brief Деструктор класса сервера для работы с WEB (HTTP)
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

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
 * @brief Заголовочный файл серверного фасада протокола WebSocket — класс Websocket, принимающий
 *        соединения, выполняющий рукопожатие и обмен кадрами RFC 6455 поверх HTTP/1.1, HTTP/2, HTTP/3 и SCTP
 *
 * \~english
 * @brief Header file of the server facade of the WebSocket protocol — the Websocket class, which accepts
 *        connections, performs the handshake and the exchange of the frames of RFC 6455 over HTTP/1.1, HTTP/2, HTTP/3 and SCTP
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
#include "../unit/timer.hpp"
#include "../proto/http/http.hpp"
#include "../proto/http/headers.hpp"
#include "../proto/http/auth/auth.hpp"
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
				 * @brief Структура вида транспорта дополнительного слушателя
				 *
				 * \~english
				 * @brief Structure of the transport kind of an additional listener
				 *
				 * \~
				 */
				typedef struct Listener {
					// Тип сокета транспорта слушателя
					event::type_t type;
					// Протокол транспорта слушателя
					event::protocol_t protocol;
					/**
					 * \~russian
					 * @brief Конструктор структуры вида транспорта дополнительного слушателя
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit Listener() noexcept;
				} listener_t;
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
					// Признак отказа по неразрешённому источнику запроса
					bool forbidden;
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
					// Заголовки запроса переключения протокола
					proto::http::headers_t fields;
					// Авторизация HTTP-переключения протокола
					proto::http::auth_t authorization;
					// Контекст разбора кадров кодека
					proto::websocket_t::ctx_t ctx;
					// Кодек кадров WebSocket серверной стороны
					proto::websocket::server_t codec;
					// Параметры рукопожатия запроса
					proto::websocket_t::handshake_t handshake;
					/**
					 * \~russian
					 * @brief Конструктор структуры состояния сессии WebSocket
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit Peer() noexcept;
				} peer_t;
			private:
				// Признак мультипротокольного режима: фронт выбирается по ALPN либо преамбуле HTTP/2
				bool _multi;
				// Признак активного таймера пингов
				bool _pingTimer;
				// Признак готовности к расширению permessage-deflate (RFC 7692)
				bool _permessage;
				// Признак выбора подпротокола по порядку предложения клиента
				bool _clientFirst;
			private:
				// Время ожидания ответа на пинг в миллисекундах (ноль отключает проверку)
				uint32_t _waitPong;
				// Интервал отправки пингов в миллисекундах (ноль отключает)
				uint32_t _pingInterval;
			private:
				// Предельный размер сообщения (0 — предел не задан)
				size_t _maxMessage;
			private:
				// Объект криптографии для выработки ключа ответа
				crypto_t _crypto;
			private:
				// Объект таймера пингов
				unit::timer_t _timer;
			private:
				// Версия HTTP транспорта фасада
				proto::http::version_t _version;
				// Дополнительные заголовки ответа переключения протокола
				proto::http::headers_t _headers;
			private:
				// Алгоритм хэширования HTTP-авторизации
				proto::http::auth_t::hash_t _hash;
				// Режим строгости проверки учётных данных
				proto::http::auth_t::mode_t _mode;
				// Схема HTTP-авторизации переключения протокола
				proto::http::auth_t::type_t _scheme;
				// Функции проверки учётных данных на стороне сервера
				proto::http::auth_t::callback_t _callbacks;
			private:
				// Параметры направления кодирования permessage-deflate (RFC 7692)
				proto::websocket_t::direction_t _encode;
				// Параметры направления декодирования permessage-deflate (RFC 7692)
				proto::websocket_t::direction_t _decode;
			private:
				// Название сервера для Digest-вызова авторизации
				string _realm;
			private:
				// Список разрешённых источников запроса (RFC 6455 §4.2.1)
				vector <string> _origins;
				// Список поддерживаемых сервером подпротоколов
				vector <string> _subprotocols;
			private:
				// Виды транспорта дополнительных слушателей по идентификаторам событий
				unordered_map <event::id_t, listener_t> _listeners;
				// Накопленные октеты преамбулы HTTP/2 до выбора фронта в мультипротокольном режиме
				unordered_map <event::id_t, vector <uint8_t>> _preface;
				// Протокольные фронты активных соединений по идентификаторам событий
				unordered_map <event::id_t, unique_ptr <Front>> _fronts;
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
				void opened(const event::id_t cid) noexcept override;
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
				void accept(const event::id_t eid, const event::id_t cid) noexcept override;
				/**
				 * \~russian
				 * @brief Метод создания протокольного фронта соединения по версии транспорта
				 *
				 * @param cid     идентификатор события соединения
				 * @param version версия HTTP выбранного фронта
				 *
				 * \~english
				 * @brief Method of creating the protocol front of a connection by transport version
				 *
				 * @param cid     identifier of the event of the connection
				 * @param version HTTP version of the selected front
				 *
				 * \~
				 */
				void front(const event::id_t cid, const proto::http::version_t version) noexcept;
				/**
				 * \~russian
				 * @brief Метод выбора фронта мультипротокольного соединения по октетам преамбулы
				 *
				 * @param eid    идентификатор события соединения
				 * @param buffer буфер входящих октетов
				 * @param size   размер буфера входящих октетов
				 * @return       признак выбора фронта и передачи октетов фронту
				 *
				 * \~english
				 * @brief Method of selecting the multi-protocol connection front by preface octets
				 *
				 * @param eid    identifier of the event of the connection
				 * @param buffer buffer of the incoming octets
				 * @param size   size of the buffer of the incoming octets
				 * @return       sign of the front selection and the transfer of the octets to the front
				 *
				 * \~
				 */
				bool sniff(const event::id_t eid, const uint8_t * buffer, const size_t size) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки изменения состояния TLS
				 *
				 * @details В мультипротокольном режиме по завершении рукопожатия выбирает
				 *          фронт HTTP/1.1 или HTTP/2 по согласованному ALPN.
				 *
				 * @param id    идентификатор TLS
				 * @param eid   идентификатор клиента
				 * @param state состояние TLS
				 *
				 * \~english
				 * @brief Method of the processing of the TLS state change
				 *
				 * @details In the multi-protocol mode, after the handshake completion it selects
				 *          the HTTP/1.1 or HTTP/2 front by the negotiated ALPN.
				 *
				 * @param id    TLS identifier
				 * @param eid   client identifier
				 * @param state TLS state
				 *
				 * \~
				 */
				void stateTLS(const tls::coder::id_t id, const event::id_t eid, const tls::coder::state_t state) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки события шифрования и дешифрования TLS
				 *
				 * \~english
				 * @brief Method of the processing of the TLS encryption and decryption event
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
				void state(const event::id_t eid, const event::status_t status, void * ctx) noexcept override;
			private:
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
				void read(const event::id_t eid, const uint8_t * buffer, const size_t size, void * ctx) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки освобождения очереди отправки соединения
				 *
				 * @param eid    идентификатор события соединения
				 * @param status статус события соединения
				 * @param size   объём освободившейся очереди отправки
				 * @param ctx    контекст события
				 *
				 * \~english
				 * @brief Method of the processing of the freeing of the connection send queue
				 *
				 * @param eid    identifier of the event of the connection
				 * @param status status of the event of the connection
				 * @param size   size of the freed send queue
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
				 * @param data данные принятого сообщения SCTP
				 * @param size размер данных принятого сообщения SCTP
				 * @param info метаданные принятого сообщения SCTP
				 * @param ctx  контекст события
				 *
				 * \~english
				 * @brief Method of the processing of an SCTP message together with the stream metadata
				 *
				 * @param eid  identifier of the event of the connection
				 * @param data data of the received SCTP message
				 * @param size size of the data of the received SCTP message
				 * @param info metadata of the received SCTP message
				 * @param ctx  context of the event
				 *
				 * \~
				 */
				void message(const event::id_t eid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t & info, void * ctx) noexcept;
			#endif
			public:
				/**
				 * \~russian
				 * @brief Метод остановки работы сервера
				 *
				 * \~english
				 * @brief Method of the stopping of the work of the server
				 *
				 * \~
				 */
				void stop() noexcept override;
				/**
				 * \~russian
				 * @brief Метод запуска работы сервера
				 *
				 * \~english
				 * @brief Method of the starting of the work of the server
				 *
				 * \~
				 */
				void start() noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод запуска прослушивания основного слушателя фасада
				 *
				 * @param max максимальное количество ожидающих подключений
				 * @return    результат запуска прослушивания
				 *
				 * \~english
				 * @brief Method of launching the listening of the main listener of the facade
				 *
				 * @param max maximum number of the pending connections
				 * @return    result of the launching of the listening
				 *
				 * \~
				 */
				bool listen(const uint16_t max) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод установки названия сервера для Digest-вызова авторизации
				 *
				 * @param realm название сервера
				 *
				 * \~english
				 * @brief Method of setting the server name for the Digest authorization challenge
				 *
				 * @param realm server name
				 *
				 * \~
				 */
				void realm(string_view realm) noexcept;
				/**
				 * \~russian
				 * @brief Метод включения мультипротокольного режима выбора фронта
				 *
				 * @details Одно TCP-соединение обслуживает HTTP/1.1 и HTTP/2: при TLS
				 *          фронт выбирается по имени согласованного ALPN-протокола именно
				 *          этого соединения, без TLS — по клиентской преамбуле HTTP/2.
				 *          Отдельные слушатели QUIC и SCTP остаются отдельными фасадами
				 *          в одном процессе.
				 *
				 * \~english
				 * @brief Method of enabling the multi-protocol front selection mode
				 *
				 * @details One TCP connection serves HTTP/1.1 and HTTP/2: with TLS the front is
				 *          selected by the name of the negotiated ALPN protocol of this very
				 *          connection, without TLS by the HTTP/2 client preface. Separate QUIC
				 *          and SCTP listeners remain separate facades in one process.
				 *
				 * \~
				 */
				void multi(const bool enabled = true) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки режима строгости проверки учётных данных
				 *
				 * @param mode режим проверки (SIMPLE либо STRICT)
				 *
				 * \~english
				 * @brief Method of setting the strictness mode of the credentials checking
				 *
				 * @param mode checking mode (SIMPLE or STRICT)
				 *
				 * \~
				 */
				void mode(const proto::http::auth_t::mode_t mode) noexcept;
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
				 * @brief Метод установки дополнительного заголовка ответа переключения протокола
				 *
				 * @param name  название заголовка
				 * @param value значение заголовка
				 *
				 * \~english
				 * @brief Method of setting an additional header of the protocol switching response
				 *
				 * @param name  name of the header
				 * @param value value of the header
				 *
				 * \~
				 */
				void header(string_view name, string_view value) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки дополнительных заголовков ответа переключения протокола
				 *
				 * @details Заголовки добавляются во все ответы рукопожатия всех HTTP-транспортов.
				 *          Заданные приложением значения перекрывают стандартные (Server,
				 *          X-Powered-By, Date), а служебные поля рукопожатия (Upgrade, Connection,
				 *          Sec-WebSocket-*, Content-Length, WWW-Authenticate) остаются под управлением
				 *          фасада. Для изменения заголовков ответа по отдельному соединению служит
				 *          обработчик события [headers].
				 *
				 * @param headers дополнительные заголовки ответа
				 *
				 * \~english
				 * @brief Method of setting the additional headers of the protocol switching response
				 *
				 * @details The headers are added to all handshake responses of all HTTP transports.
				 *          The values set by the application override the standard ones (Server,
				 *          X-Powered-By, Date), while the service fields of the handshake (Upgrade,
				 *          Connection, Sec-WebSocket-*, Content-Length, WWW-Authenticate) remain under
				 *          the control of the facade. To change the response headers of a particular
				 *          connection, use the [headers] event handler.
				 *
				 * @param headers additional response headers
				 *
				 * \~
				 */
				void headers(const proto::http::headers_t & headers) noexcept;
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
				 * @brief Метод установки списка разрешённых источников запроса
				 *
				 * @param origins список разрешённых значений заголовка Origin (пустой — проверка не ведётся)
				 *
				 * \~english
				 * @brief Method of setting the list of the allowed origins of the request
				 *
				 * @param origins list of the allowed values of the Origin header (empty — the check is not kept)
				 *
				 * \~
				 */
				void origins(const vector <string> & origins) noexcept;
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
				 * @param type схема авторизации (NONE отключает проверку)
				 * @param hash алгоритм хэширования для DIGEST и HMAC, задаётся обязательно
				 *
				 * \~english
				 * @brief Method of setting the HTTP authorization scheme of the protocol switching
				 *
				 * @param type authorization scheme (NONE disables the checking)
				 * @param hash hashing algorithm for DIGEST and HMAC, set obligatorily
				 *
				 * \~
				 */
				void scheme(const proto::http::auth_t::type_t type, const proto::http::auth_t::hash_t hash = proto::http::auth_t::hash_t::MD5) noexcept;
				/**
				 * \~russian
				 * @brief Метод добавления дополнительного слушателя
				 *
				 * @details Событие слушателя заводится на общем юните транспорта и запускается
				 *          прослушиванием: общий цикл событий опрашивает все слушатели фасада.
				 *
				 * @param family   семейство адресов слушателя
				 * @param type     тип сокета транспорта слушателя
				 * @param protocol протокол транспорта слушателя
				 * @param host     адрес хоста слушателя
				 * @param port     порт прослушивания
				 * @param max      максимальное количество ожидающих подключений
				 * @return         идентификатор события слушателя (0 — слушатель не создан)
				 *
				 * \~english
				 * @brief Method of adding an additional listener
				 *
				 * @details The event of the listener is created on the shared unit of the transport
				 *          and is launched by the listening: the shared event loop polls all listeners of the facade.
				 *
				 * @param family   family of the addresses of the listener
				 * @param type     type of the socket of the transport of the listener
				 * @param protocol protocol of the transport of the listener
				 * @param host     address of the host of the listener
				 * @param port     port of the listening
				 * @param max      maximum count of the pending connections
				 * @return         identifier of the event of the listener (0 — the listener is not created)
				 *
				 * \~
				 */
				event::id_t addListener(const event::family_t family, const event::type_t type, const event::protocol_t protocol, string_view host, const uint16_t port, const uint16_t max = 100) noexcept;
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
				 * @brief Метод отправки кадра PING проверки доступности клиента
				 *
				 * @param cid    идентификатор события соединения
				 * @param buffer буфер полезной нагрузки кадра
				 * @param size   размер буфера полезной нагрузки кадра
				 * @return       результат отправки кадра
				 *
				 * \~english
				 * @brief Method of sending a PING frame of the checking of the availability of the client
				 *
				 * @param cid    identifier of the event of the connection
				 * @param buffer buffer of the payload of the frame
				 * @param size   size of the buffer of the payload of the frame
				 * @return       result of the sending of the frame
				 *
				 * \~
				 */
				bool ping(const event::id_t cid, const void * buffer = nullptr, const size_t size = 0) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки функции проверки токена доступа BEARER
				 *
				 * @param callback функция проверки токена доступа
				 *
				 * \~english
				 * @brief Method of setting the access token checking function of BEARER
				 *
				 * @param callback access token checking function
				 *
				 * \~
				 */
				void callbackCheckToken(function <bool (const string &)> callback) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки функции извлечения секретного ключа HMAC
				 *
				 * @param callback функция извлечения секретного ключа по идентификатору ключа
				 *
				 * \~english
				 * @brief Method of setting the HMAC secret key extraction function
				 *
				 * @param callback secret key extraction function by the key identifier
				 *
				 * \~
				 */
				void callbackExtractKey(function <string (const string &)> callback) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки функции извлечения пароля DIGEST по логину
				 *
				 * @param callback функция извлечения пароля по логину
				 *
				 * \~english
				 * @brief Method of setting the DIGEST password extraction function by login
				 *
				 * @param callback password extraction function by login
				 *
				 * \~
				 */
				void callbackExtractPass(function <string (const string &)> callback) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки функции проверки пары логин/пароль BASIC
				 *
				 * @param callback функция проверки пары логин/пароль
				 *
				 * \~english
				 * @brief Method of setting the BASIC login/password checking function
				 *
				 * @param callback login/password checking function
				 *
				 * \~
				 */
				void callbackCheckUser(function <bool (const string &, const string &)> callback) noexcept;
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
				void close(const event::id_t cid, const uint64_t code = 1000, string_view reason = "") noexcept override;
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
				bool sendMessage(const event::id_t cid, const void * buffer, const size_t size, const bool text = true) noexcept;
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
				 * @brief Конструктор класса сервера для работы с протоколом WebSocket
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
				 * @brief Деструктор класса сервера для работы с протоколом WebSocket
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

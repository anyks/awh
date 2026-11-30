/**
 * @file proxy.hpp
 * @date 2026-11-28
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
 * @brief Заголовочный файл сервера HTTP-прокси — публичный API класса server::HttpProxy,
 *        выполняющего авторизацию клиентов, установку исходящих соединений методом CONNECT
 *        и двунаправленную перекачку данных туннеля между клиентом и целевым узлом
 *
 * \~english
 * @brief Header file of the HTTP proxy server — the public API of the server::HttpProxy class
 *        performing the authorization of clients, the establishment of outgoing connections by the CONNECT method
 *        and the bidirectional relaying of the tunnel data between the client and the target node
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
#include <functional>
#include <unordered_map>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../server.hpp"
#include "../../unit/client.hpp"
#include "../../client/client.hpp"
#include "../../proto/http/proxy/server.hpp"
#include "../../proto/http/parser/http2/http.hpp"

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
	 * @brief Пространство имён сервера
	 *
	 * \~english
	 * @brief Server namespace
	 *
	 * \~
	 */
	namespace server {
		/**
		 * \~russian
		 * @brief Класс сервера HTTP-прокси
		 *
		 * \~english
		 * @brief HTTP proxy server class
		 *
		 * \~
		 */
		typedef class __AWH_SHARED_EXPORT__ HttpProxy : public server_t {
			public:
				/**
				 * \~russian
				 * @brief Тип вышестоящего прокси для исходящих соединений
				 *
				 * @details NONE — прямое соединение с целевым узлом; SOCKS5 и HTTP —
				 *          цепочка через вышестоящий прокси соответствующего протокола.
				 *
				 * \~english
				 * @brief Type of the upstream proxy for outgoing connections
				 *
				 * @details NONE — direct connection to the target node; SOCKS5 and HTTP —
				 *          a chain through an upstream proxy of the corresponding protocol.
				 *
				 * \~
				 */
				enum class upstream_t : uint8_t {
					NONE   = 0x00, // Прямое соединение с целевым узлом
					SOCKS5 = 0x01, // Цепочка через вышестоящий прокси SOCKS5
					HTTP   = 0x02  // Цепочка через вышестоящий HTTP-прокси
				};
			private:
				/**
				 * \~russian
				 * @brief Структура функция обратного вызова
				 *
				 * \~english
				 * @brief Callback function structure
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Callbacks {
					// Функция проверки токена доступа (Bearer)
					function <bool (const string &)> checkToken;
					// Функция извлечения ключа пользователя (HMAC)
					function <string (const string &)> extractKey;
					// Функция извлечения пароля пользователя (Digest)
					function <string (const string &)> extractPass;
					// Функция проверки пары имя пользователя/пароль (Basic)
					function <bool (const string &, const string &)> checkUser;
					/**
					 * \~russian
					 * @brief Конструктор
					 *
					 * \~english
					 * @brief Constructor
					 *
					 * \~
					 */
					explicit Callbacks() noexcept;
				} callbacks_t;
				/**
				 * \~russian
				 * @brief Структура состояния одного запроса прокси-сервера
				 *
				 * @details Объединяет состояние протокольного модуля HTTP/1.x и исходящего
				 *          соединения. HTTP/1.x использует экземпляр в пире, HTTP/2 — отдельный
				 *          экземпляр на каждый поток.
				 *
				 * \~english
				 * @brief Structure of the state of a single proxy server request
				 *
				 * @details Joins the HTTP/1.x protocol module state and the outgoing connection.
				 *          HTTP/1.x uses an instance in the peer, HTTP/2 uses a separate instance
				 *          for each stream.
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Request {
					// Признак пересылки запроса через вышестоящий HTTP-прокси
					bool upForward;
					// Признак кадрирования тела ответа вышестоящего прокси механизмом chunked
					bool upChunked;
					// Признак выдачи ответа через вышестоящий прокси клиенту пира
					bool upResponse;
					// Порт адресата
					uint16_t port;
					// Идентификатор события исходящего клиента к целевому узлу
					event::id_t eid;
					// Идентификатор DNS-резолвера
					unit::dns_t::id_t did;
					// Контекст обмена текущего запроса
					http::proxy::server_t::ctx_t ctx;
					// Имя узла адресата
					string host;
					// Трейлеры ответа вышестоящего прокси в проводном представлении
					string upTrailers;
					// Буфер ранних данных туннеля
					vector <uint8_t> rx;
					// Фасад клиента вышестоящего прокси
					unique_ptr <client_t> upstream;
					// Объект DNS-резолвера соединения через вышестоящий прокси
					unique_ptr <unit::dns_t> resolver;
					// Протокольный модуль обслуживания запроса
					unique_ptr <http::proxy::server_t> module;
					/**
					 * \~russian
					 * @brief Конструктор
					 *
					 * \~english
					 * @brief Constructor
					 *
					 * \~
					 */
					explicit Request() noexcept;
				} request_t;
				/**
				 * \~russian
				 * @brief Структура для хранения информации о пирах
				 *
				 * @details Пир — это удалённый клиент, подключившийся к прокси-серверу. Каждый пир
				 *          владеет состоянием HTTP/1.x и адаптером HTTP/2; разбор запросов и
				 *          сборка ответов ведутся независимо по каждому соединению.
				 *
				 * \~english
				 * @brief Structure for storing the information about peers
				 *
				 * @details A peer is a remote client connected to the proxy server. Each peer
				 *          owns the HTTP/1.x state and the HTTP/2 adapter; request parsing and
				 *          answer assembly are conducted independently per each connection.
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Peer : request_t {
					/**
					 * \~russian
					 * @brief Структура состояния буфера DATA
					 *
					 * \~english
					 * @brief Structure of the DATA buffer state
					 *
					 * \~
					 */
					typedef struct __AWH_SHARED_EXPORT__ TX {
						// Признак завершения потока после выдачи буфера DATA
						bool end;
						// Признак сброса потока после выдачи буфера DATA
						bool reset;
						// Признак повторной передачи после реентерабельного сигнала writable
						bool wakeup;
						// Признак активной передачи буфера DATA
						bool sending;
						/**
						 * \~russian
						 * @brief Конструктор
						 *
						 * \~english
						 * @brief Constructor
						 *
						 * \~
						 */
						explicit TX() noexcept;
					} tx_t;
					/**
					 * \~russian
					 * @brief Структура состояния отдельного потока HTTP/2
					 *
					 * \~english
					 * @brief Structure of the state of a separate HTTP/2 stream
					 *
					 * \~
					 */
					typedef struct __AWH_SHARED_EXPORT__ H2_Stream : request_t {
						// Объект состояния буфера DATA
						tx_t tx;
						// Поток переключён в туннельный обмен
						bool tunnel;
						// Признак приостановки исходящего соединения из-за backpressure
						bool paused;
						// Поток получил событие begin
						bool started;
						// Поток ожидает безопасного разрушения
						bool retired;
						// Ответ HEADERS уже выдан
						bool answered;
						// Запрос передан протокольному модулю HTTP/1.x
						bool submitted;
						// Клиент завершил поток
						bool endStream;
						// Идентификатор потока HTTP/2
						uint32_t sid;
						// Путь запроса HTTP/2
						string path;
						// Тело запроса, собранное из DATA-кадров
						string body;
						// Метод запроса в проводном представлении
						string method;
						// Схема запроса HTTP/2
						string scheme;
						// Протокол расширенного CONNECT RFC 8441
						string protocol;
						// Полномочия запроса HTTP/2
						string authority;
						// Буфер данных, ожидающих отправки кадром DATA
						string dataQueue;
						// Ранние данные туннеля до выдачи ответа
						string earlyTunnel;
						// Заголовки запроса в проводном представлении
						vector <http::h2::hpack::field_t> headers;
						/**
						 * \~russian
						 * @brief Конструктор
						 *
						 * \~english
						 * @brief Constructor
						 *
						 * \~
						 */
						explicit H2_Stream() noexcept;
					} h2_stream_t;
					// Признак обмена с клиентом по протоколу HTTP/2
					bool active;
					// Признак ошибки отправки исходящих кадров HTTP/2
					bool failed;
					// Признак определения протокола подключившегося клиента
					bool checked;
					// Идентификатор активного потока HTTP/2
					uint32_t sid;
					// Буфер накопления преамбулы соединения HTTP/2
					string preface;
					// Парсер сессии HTTP/2 для пира
					unique_ptr <http::parser_http2_t> parser;
					// Состояния потоков HTTP/2 по идентификаторам
					unordered_map <uint32_t, h2_stream_t> streams;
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
				// Порт вышестоящего прокси
				uint16_t _upstreamPort;
			private:
				// Объект функций обратного вызова
				callbacks_t _callbacks;
			private:
				// Тип вышестоящего прокси для исходящих соединений (NONE — прямое соединение)
				upstream_t _upstream;
				// Объект юнита клиента для исходящих соединений к целевым узлам
				unit::client_t _client;
			private:
				// Хеш-функция схем Digest/HMAC
				http::auth_t::hash_t _hash;
				// Режим строгости проверки учётных данных
				http::auth_t::mode_t _mode;
				// Схема авторизации клиентов на прокси (NONE — открытый прокси)
				http::auth_t::type_t _scheme;
			private:
				// Область авторизации (realm) вызова 407
				string _realm;
				// Имя узла вышестоящего прокси (FQDN либо литерал IP)
				string _upstreamHost;
				// Имя пользователя для авторизации на вышестоящем прокси
				string _upstreamUser;
				// Пароль для авторизации на вышестоящем прокси
				string _upstreamPass;
			private:
				// Список выведенных из работы клиентов вышестоящих прокси, ожидающих безопасного разрушения
				vector <request_t> _retired;
			private:
				// Состояния потоков HTTP/2, ожидающие безопасного разрушения
				vector <peer_t::h2_stream_t> _retiredStreams;
			private:
				// Список для сопоставления идентификаторов пиров с их параметрами
				unordered_map <event::id_t, peer_t> _peers;
				// Список для сопоставления идентификаторов исходящих клиентов с пирами
				unordered_map <event::id_t, event::id_t> _clients;
				// Список для сопоставления идентификаторов исходящих клиентов с потоками HTTP/2
				unordered_map <event::id_t, uint32_t> _clientStreams;
				// Список для сопоставления идентификаторов DNS-запросов с пирами
				unordered_map <unit::dns_t::id_t, event::id_t> _resolves;
				// Список для сопоставления идентификаторов DNS-запросов с потоками HTTP/2
				unordered_map <unit::dns_t::id_t, uint32_t> _resolveStreams;
			private:
				/**
				 * \~russian
				 * @brief Метод завершения клиента вышестоящего прокси запроса
				 *
				 * @param request состояние запроса с фасадом клиента вышестоящего прокси
				 *
				 * \~english
				 * @brief Method terminating the upstream proxy client of a request
				 *
				 * @param request request state with the client facade of the upstream proxy
				 *
				 * \~
				 */
				void dropUpstream(request_t & request) noexcept;
				/**
				 * \~russian
				 * @brief Метод удаления связи DNS-запроса с пиром
				 *
				 * @param did идентификатор DNS-запроса
				 *
				 * \~english
				 * @brief Method removing the association of a DNS request with a peer
				 *
				 * @param did DNS request identifier
				 *
				 * \~
				 */
				void dropResolve(const unit::dns_t::id_t did) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод настройки протокольного модуля состояния запроса
				 *
				 * @param request состояние запроса
				 *
				 * \~english
				 * @brief Method configuring the protocol module of a request state
				 *
				 * @param request request state
				 *
				 * \~
				 */
				void setupRequest(request_t & request) noexcept;
				/**
				 * \~russian
				 * @brief Метод выбора состояния запроса пира или потока HTTP/2
				 *
				 * @param peer параметры пира
				 * @param sid  идентификатор потока HTTP/2, ноль для HTTP/1.x
				 * @return     состояние выбранного запроса
				 *
				 * \~english
				 * @brief Method selecting the request state of a peer or HTTP/2 stream
				 *
				 * @param peer peer parameters
				 * @param sid  HTTP/2 stream identifier, zero for HTTP/1.x
				 * @return     selected request state
				 *
				 * \~
				 */
				request_t & requestState(peer_t & peer, const uint32_t sid = 0) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обслуживания отложенных состояний потоков HTTP/2
				 *
				 * @details Разрушает состояния предыдущего прохода и переносит помеченные потоки
				 *          из карты пиров в хранилище отложенного разрушения.
				 *
				 * \~english
				 * @brief Method servicing deferred HTTP/2 stream states
				 *
				 * @details Destroys states from the previous pass and moves retired streams from
				 *          the peer map into the deferred destruction storage.
				 *
				 * \~
				 */
				void sweepHTTP2Streams() noexcept;
				/**
				 * \~russian
				 * @brief Метод отложенного закрытия потока HTTP/2
				 *
				 * @details Помечает состояние потока выведенным из работы; разрушение выполняется
				 *          в безопасной точке вне функций обратного вызова парсера.
				 *
				 * @param peer параметры пира
				 * @param sid  идентификатор потока HTTP/2
				 *
				 * \~english
				 * @brief Method deferring the closure of an HTTP/2 stream
				 *
				 * @details Marks the stream state as retired; destruction is performed at a safe
				 *          point outside the parser callbacks.
				 *
				 * @param peer peer parameters
				 * @param sid  HTTP/2 stream identifier
				 *
				 * \~
				 */
				void retireHTTP2Stream(peer_t & peer, const uint32_t sid) noexcept;
				/**
				 * \~russian
				 * @brief Метод проверки признака отложенного закрытия потока HTTP/2
				 *
				 * @param peer параметры пира
				 * @param sid  идентификатор потока HTTP/2, ноль для активного потока
				 * @return     признак отложенного закрытия потока
				 *
				 * \~english
				 * @brief Method checking the deferred closure flag of an HTTP/2 stream
				 *
				 * @param peer peer parameters
				 * @param sid  HTTP/2 stream identifier, zero for the active stream
				 * @return     deferred closure flag of the stream
				 *
				 * \~
				 */
				bool http2StreamRetired(const peer_t & peer, const uint32_t sid) const noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обслуживания разобранного запроса пира
				 *
				 * @details Проверяет учётные данные (если авторизация настроена), выдаёт вызов 407
				 *          либо открывает исходящее соединение к целевому узлу. Для метода CONNECT
				 *          порт адресата по умолчанию — 443, для пересылки FORWARD — 80.
				 *
				 * @param eid  идентификатор пира
				 * @param peer параметры пира с разобранным запросом
				 *
				 * \~english
				 * @brief Method serving the parsed request of a peer
				 *
				 * @details Checks the credentials (if the authorization is configured), issues a challenge 407
				 *          or opens an outgoing connection to the target node. For the method CONNECT
				 *          the default target port is 443, for the forwarding FORWARD it is 80.
				 *
				 * @param eid  peer identifier
				 * @param peer peer parameters with the parsed request
				 *
				 * \~
				 */
				void serveRequest(const event::id_t eid, peer_t & peer, const uint32_t sid = 0) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод выдачи пересылаемого ответа клиенту в режиме FORWARD
				 *
				 * @details Собирает ответ клиенту из разобранного ответа целевого узла (либо ответ
				 *          об ошибке 502, если ответ не собран), отправляет его и завершает одноразовое
				 *          соединение с целевым узлом. При сохранении соединения выдаёт следующий
				 *          запрос конвейера, при закрытии — удаляет пира.
				 *
				 * @param eid  идентификатор пира
				 * @param peer параметры пира с разобранным ответом целевого узла
				 *
				 * \~english
				 * @brief Method delivering the forwarded answer to the client in the mode FORWARD
				 *
				 * @details Assembles the answer to the client from the parsed answer of the target node
				 *          (or an error answer 502 if the answer is not assembled), sends it and closes
				 *          the single-use connection to the target node. On keep-alive it surfaces the
				 *          next pipelined request, on close it removes the peer.
				 *
				 * @param eid  peer identifier
				 * @param peer peer parameters with the parsed answer of the target node
				 *
				 * \~
				 */
				void forwardResponse(const event::id_t eid, peer_t & peer, const uint32_t sid = 0) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки собранного ответа прокси-клиенту
				 *
				 * @param eid      идентификатор пира
				 * @param peer     параметры пира с собранным ответом модуля
				 * @param dropPeer закрыть пира после отправки ответа об ошибке
				 * @return         результат отправки ответа
				 *
				 * \~english
				 * @brief Method sending the assembled answer to the proxy client
				 *
				 * @param eid      peer identifier
				 * @param peer     peer parameters with the assembled answer of the module
				 * @param dropPeer close the peer after the sending of an error answer
				 * @return         answer sending result
				 *
				 * \~
				 */
				bool sendResponse(const event::id_t eid, peer_t & peer, const bool dropPeer = false, const uint32_t sid = 0) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод выдачи накопленных данных потока кадрами DATA HTTP/2
				 *
				 * @details Передаёт парсеру очередную часть буфера с учётом короткого приёма,
				 *          окон flow control и сигналов готовности writable.
				 *
				 * @param peer параметры пира
				 * @param sid  идентификатор потока HTTP/2
				 * @return     результат выдачи данных
				 *
				 * \~english
				 * @brief Method sending queued stream data by HTTP/2 DATA frames
				 *
				 * @details Passes the next part of the buffer to the parser with short acceptance,
				 *          flow-control windows and writable readiness signals taken into account.
				 *
				 * @param peer peer parameters
				 * @param sid  HTTP/2 stream identifier
				 * @return     data sending result
				 *
				 * \~
				 */
				bool flushHTTP2Stream(peer_t & peer, const uint32_t sid) noexcept;
				/**
				 * \~russian
				 * @brief Метод передачи разобранного запроса HTTP/2 в модуль HTTP/1.x
				 *
				 * @param eid  идентификатор пира
				 * @param peer параметры пира
				 * @param sid  идентификатор потока HTTP/2
				 * @return     результат постановки запроса на обслуживание
				 *
				 * \~english
				 * @brief Method passing a parsed HTTP/2 request into the HTTP/1.x module
				 *
				 * @param eid  peer identifier
				 * @param peer peer parameters
				 * @param sid  HTTP/2 stream identifier
				 * @return     request submission result
				 *
				 * \~
				 */
				bool submitHTTP2Request(const event::id_t eid, peer_t & peer, const uint32_t sid) noexcept;
				/**
				 * \~russian
				 * @brief Метод выдачи собранного ответа кадрами HTTP/2
				 *
				 * @param peer     параметры пира с собранным ответом модуля
				 * @param dropPeer закрыть пира после отправки ответа об ошибке
				 * @return         результат отправки ответа
				 *
				 * \~english
				 * @brief Method sending the assembled answer by HTTP/2 frames
				 *
				 * @param peer     peer parameters with the assembled answer of the module
				 * @param dropPeer close the peer after the sending of an error answer
				 * @return         answer sending result
				 *
				 * \~
				 */
				bool sendHTTP2Response(peer_t & peer, const bool dropPeer, const uint32_t sid = 0) noexcept;
				/**
				 * \~russian
				 * @brief Метод постановки данных потока в очередь кадров DATA HTTP/2
				 *
				 * @details Буферизует данные, не принятые парсером из-за ограничений окон или
				 *          выходного буфера, и продолжает выдачу по сигналу writable.
				 *
				 * @param peer      параметры пира
				 * @param buffer    буфер данных потока
				 * @param size      размер данных потока
				 * @param endStream признак завершения потока
				 * @param sid       идентификатор потока HTTP/2, ноль для активного потока
				 * @return          результат постановки данных в очередь
				 *
				 * \~english
				 * @brief Method queuing stream data for HTTP/2 DATA frames
				 *
				 * @details Buffers data not accepted by the parser because of flow-control windows or
				 *          output-buffer limits and resumes delivery on the writable signal.
				 *
				 * @param peer      peer parameters
				 * @param buffer    stream data buffer
				 * @param size      stream data size
				 * @param endStream stream completion flag
				 * @param sid       HTTP/2 stream identifier, zero for the active stream
				 * @return          data queueing result
				 *
				 * \~
				 */
				bool queueHTTP2Data(peer_t & peer, const uint8_t * buffer, const size_t size, const bool endStream, const uint32_t sid = 0) noexcept;
				/**
				 * \~russian
				 * @brief Метод выдачи данных туннеля кадром DATA HTTP/2
				 *
				 * @param eid       идентификатор пира
				 * @param peer      параметры пира
				 * @param buffer    буфер данных туннеля
				 * @param size      размер данных туннеля
				 * @param endStream признак завершения потока
				 * @return          результат отправки данных
				 *
				 * \~english
				 * @brief Method sending tunnel data by an HTTP/2 DATA frame
				 *
				 * @param eid       peer identifier
				 * @param peer      peer parameters
				 * @param buffer    tunnel data buffer
				 * @param size      tunnel data size
				 * @param endStream stream completion flag
				 * @return          data sending result
				 *
				 * \~
				 */
				bool sendHTTP2Data(const event::id_t eid, peer_t & peer, const uint8_t * buffer, const size_t size, const bool endStream, const uint32_t sid = 0) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки истечения таймаута события сервера
				 *
				 * @param eid    идентификатор клиента
				 * @param action тип действия истёкшего таймаута
				 * @param delay  задержка таймаута в миллисекундах
				 * @param ctx    промежуточный контекст для передачи в функцию обратного вызова
				 * @return       нужно ли завершить клиента после истечения таймаута
				 *
				 * \~english
				 * @brief Method processing the expiration of a server event timeout
				 *
				 * @param eid    client identifier
				 * @param action expired timeout action type
				 * @param delay  timeout delay in milliseconds
				 * @param ctx    intermediate context for passing into the callback function
				 * @return       whether the client should be terminated after the timeout expires
				 *
				 * \~
				 */
				bool timeout(const event::id_t eid, const event::action_t action, const uint32_t delay, void * ctx) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод открытия исходящего соединения к целевому узлу
				 *
				 * @param eid    идентификатор пира
				 * @param peer   параметры пира
				 * @param family семейство адресов исходящего соединения
				 * @param addr   адрес целевого узла (nullptr — использовать литерал host)
				 *
				 * \~english
				 * @brief Method opening an outgoing connection to the target node
				 *
				 * @param eid    peer identifier
				 * @param peer   peer parameters
				 * @param family address family of the outgoing connection
				 * @param addr   address of the target node (nullptr — to use the literal host)
				 *
				 * \~
				 */
				void openTarget(const event::id_t eid, peer_t & peer, const event::family_t family, const net::addr_t * addr, const uint32_t sid = 0) noexcept;
				/**
				 * \~russian
				 * @brief Метод открытия соединения через вышестоящий прокси
				 *
				 * @details Создаёт фасад клиента вышестоящего прокси (SOCKS5 либо HTTP),
				 *          ставит ему адрес прокси и конечную точку туннеля к целевому узлу
				 *
				 * @param eid    идентификатор пира
				 * @param peer   параметры пира
				 * @param family семейство адресов исходящего соединения
				 * @param addr   адрес целевого узла (nullptr — использовать литерал host)
				 *
				 * \~english
				 * @brief Method opening a connection through an upstream proxy
				 *
				 * @details Creates the client facade of the upstream proxy (SOCKS5 or HTTP),
				 *          sets the proxy address and the tunnel endpoint to the target node
				 *
				 * @param eid    peer identifier
				 * @param peer   peer parameters
				 * @param family address family of the outgoing connection
				 * @param addr   address of the target node (nullptr — to use the literal host)
				 *
				 * \~
				 */
				void openUpstream(const event::id_t eid, peer_t & peer, const event::family_t family, const net::addr_t * addr, const uint32_t sid = 0) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки событий подключения клиента к удалённому серверу
				 *
				 * @param eid идентификатор исходящего клиента
				 * @param ok  результат подключения
				 *
				 * \~english
				 * @brief Method processing the events of the client connecting to a remote server
				 *
				 * @param eid outgoing client identifier
				 * @param ok  connection result
				 *
				 * \~
				 */
				void connectClient(const event::id_t eid, const bool ok) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки событий изменения состояния клиента
				 *
				 * @param eid    идентификатор события клиента
				 * @param status новый статус события
				 *
				 * \~english
				 * @brief Method processing the events of the client state changing
				 *
				 * @param eid    client event identifier
				 * @param status new event status
				 *
				 * \~
				 */
				void statusClient(const event::id_t eid, const event::status_t status) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки событий получения данных клиентом
				 *
				 * @param eid    идентификатор клиента
				 * @param buffer буфер данных клиента
				 * @param size   размер данных клиента
				 *
				 * \~english
				 * @brief Method processing the events of data being received by the client
				 *
				 * @param eid    client identifier
				 * @param buffer client data buffer
				 * @param size   client data size
				 *
				 * \~
				 */
				void readClient(const event::id_t eid, const uint8_t * buffer, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод получения события ошибок клиента
				 *
				 * @param eid     идентификатор события
				 * @param error   код ошибки
				 * @param message сообщение об ошибке
				 *
				 * \~english
				 * @brief Method obtaining the error event of the client
				 *
				 * @param eid     event identifier
				 * @param error   error code
				 * @param message error message
				 *
				 * \~
				 */
				void errorClient(const event::id_t eid, const event::error_t error, const string & message) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки событий истечения таймаута клиента
				 *
				 * @param eid    идентификатор клиента
				 * @param action тип действия для истекшего таймаута
				 * @param delay  задержка таймаута в миллисекундах
				 * @return       нужно ли завершить клиента после истечения таймаута
				 *
				 * \~english
				 * @brief Method processing the events of the client timeout expiring
				 *
				 * @param eid    client identifier
				 * @param action action type for the expired timeout
				 * @param delay  timeout delay in milliseconds
				 * @return       whether the client should be terminated after the timeout expires
				 *
				 * \~
				 */
				bool timeoutClient(const event::id_t eid, const event::action_t action, const uint32_t delay) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки событий завершения ответа вышестоящего HTTP-прокси
				 *
				 * @details Завершает сборку ответа пира: для кадрирования chunked передаёт модулю
				 *          завершающий чанк с накопленными трейлерами, для кадрирования закрытием
				 *          уведомляет модуль о конце потока, затем выдаёт ответ клиенту пира.
				 *
				 * @param eid    идентификатор пира
				 * @param source указатель на фасад клиента вышестоящего прокси, выдавший событие
				 * @param sid    идентификатор потока HTTP/2, ноль для HTTP/1.x
				 *
				 * \~english
				 * @brief Method processing the events of the completion of an answer of the upstream HTTP proxy
				 *
				 * @details Completes the assembly of the answer of the peer: for the framing chunked passes
				 *          the terminating chunk with the accumulated trailers to the module, for the framing
				 *          by the close notifies the module about the end of the stream, then issues the answer to the client of the peer.
				 *
				 * @param eid    peer identifier
				 * @param source pointer to the client facade of the upstream proxy that issued the event
				 * @param sid    HTTP/2 stream identifier, zero for HTTP/1.x
				 *
				 * \~
				 */
				void completedUpstream(const event::id_t eid, client_t * source, const uint32_t sid) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки событий подключения через вышестоящий прокси
				 *
				 * @param eid    идентификатор пира
				 * @param source указатель на фасад клиента вышестоящего прокси, выдавший событие
				 * @param sid    идентификатор потока HTTP/2, ноль для HTTP/1.x
				 * @param ok     результат установки туннеля через вышестоящий прокси
				 *
				 * \~english
				 * @brief Method processing the events of connecting through an upstream proxy
				 *
				 * @param eid    peer identifier
				 * @param source pointer to the client facade of the upstream proxy that issued the event
				 * @param sid    HTTP/2 stream identifier, zero for HTTP/1.x
				 * @param ok     result of the tunnel establishing through the upstream proxy
				 *
				 * \~
				 */
				void connectUpstream(const event::id_t eid, client_t * source, const uint32_t sid, const bool ok) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки событий изменения состояния клиента вышестоящего прокси
				 *
				 * @param eid    идентификатор пира
				 * @param source указатель на фасад клиента вышестоящего прокси, выдавший событие
				 * @param sid    идентификатор потока HTTP/2, ноль для HTTP/1.x
				 * @param status новый статус события
				 *
				 * \~english
				 * @brief Method processing the events of the upstream proxy client state changing
				 *
				 * @param eid    peer identifier
				 * @param source pointer to the client facade of the upstream proxy that issued the event
				 * @param sid    HTTP/2 stream identifier, zero for HTTP/1.x
				 * @param status new event status
				 *
				 * \~
				 */
				void statusUpstream(const event::id_t eid, client_t * source, const uint32_t sid, const event::status_t status) noexcept;
				/**
				 * \~russian
				 * @brief Метод получения события ошибок клиента вышестоящего прокси
				 *
				 * @param eid     идентификатор пира
				 * @param sid     идентификатор потока HTTP/2, ноль для HTTP/1.x
				 * @param error   код ошибки
				 * @param message сообщение об ошибке
				 *
				 * \~english
				 * @brief Method obtaining the error event of the upstream proxy client
				 *
				 * @param eid     peer identifier
				 * @param sid     HTTP/2 stream identifier, zero for HTTP/1.x
				 * @param error   error code
				 * @param message error message
				 *
				 * \~
				 */
				void errorUpstream(const event::id_t eid, const uint32_t sid, const event::error_t error, const string & message) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки событий истечения таймаута клиента вышестоящего прокси
				 *
				 * @param eid    идентификатор пира
				 * @param sid    идентификатор потока HTTP/2, ноль для HTTP/1.x
				 * @param action тип действия для истекшего таймаута
				 * @param delay  задержка таймаута в миллисекундах
				 * @return       нужно ли завершить клиента после истечения таймаута
				 *
				 * \~english
				 * @brief Method processing the events of the upstream proxy client timeout expiring
				 *
				 * @param eid    peer identifier
				 * @param sid    HTTP/2 stream identifier, zero for HTTP/1.x
				 * @param action action type for the expired timeout
				 * @param delay  timeout delay in milliseconds
				 * @return       whether the client should be terminated after the timeout expires
				 *
				 * \~
				 */
				bool timeoutUpstream(const event::id_t eid, const uint32_t sid, const event::action_t action, const uint32_t delay) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки событий получения данных от вышестоящего прокси
				 *
				 * @param eid    идентификатор пира
				 * @param source указатель на фасад клиента вышестоящего прокси, выдавший событие
				 * @param sid    идентификатор потока HTTP/2, ноль для HTTP/1.x
				 * @param buffer буфер данных клиента
				 * @param size   размер данных клиента
				 *
				 * \~english
				 * @brief Method processing the events of data being received from the upstream proxy
				 *
				 * @param eid    peer identifier
				 * @param source pointer to the client facade of the upstream proxy that issued the event
				 * @param sid    HTTP/2 stream identifier, zero for HTTP/1.x
				 * @param buffer client data buffer
				 * @param size   client data size
				 *
				 * \~
				 */
				void readUpstream(const event::id_t eid, client_t * source, const uint32_t sid, const uint8_t * buffer, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки событий готовности трейлеров ответа вышестоящего HTTP-прокси
				 *
				 * @details Накапливает трейлеры ответа в проводном представлении для выдачи
				 *          вместе с завершающим чанком при сборке пересылаемого ответа.
				 *
				 * @param eid      идентификатор пира
				 * @param source   указатель на фасад клиента вышестоящего прокси, выдавший событие
				 * @param sid      идентификатор потока HTTP/2, ноль для HTTP/1.x
				 * @param trailers трейлеры ответа
				 *
				 * \~english
				 * @brief Method processing the events of the readiness of the trailers of an answer of the upstream HTTP proxy
				 *
				 * @details Accumulates the trailers of the answer in the wire representation for the issuing
				 *          together with the terminating chunk on the assembly of the forwarded answer.
				 *
				 * @param eid      peer identifier
				 * @param source   pointer to the client facade of the upstream proxy that issued the event
				 * @param sid      HTTP/2 stream identifier, zero for HTTP/1.x
				 * @param trailers trailers of the answer
				 *
				 * \~
				 */
				void trailerUpstream(const event::id_t eid, client_t * source, const uint32_t sid, const vector <pair <string, string>> & trailers) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки событий готовности головы ответа вышестоящего HTTP-прокси
				 *
				 * @details Восстанавливает проводное представление головы ответа (стартовая строка
				 *          и заголовки) и передаёт его протокольному модулю пира на разбор.
				 *
				 * @param eid     идентификатор пира
				 * @param source  указатель на фасад клиента вышестоящего прокси, выдавший событие
				 * @param sid     идентификатор потока HTTP/2, ноль для HTTP/1.x
				 * @param code    код состояния ответа
				 * @param headers заголовки ответа
				 *
				 * \~english
				 * @brief Method processing the events of the readiness of the head of an answer of the upstream HTTP proxy
				 *
				 * @details Restores the wire representation of the head of the answer (the start line
				 *          and the headers) and passes it to the protocol module of the peer for the parsing.
				 *
				 * @param eid     peer identifier
				 * @param source  pointer to the client facade of the upstream proxy that issued the event
				 * @param sid     HTTP/2 stream identifier, zero for HTTP/1.x
				 * @param code    status code of the answer
				 * @param headers headers of the answer
				 *
				 * \~
				 */
				void responseUpstream(const event::id_t eid, client_t * source, const uint32_t sid, const uint16_t code, const vector <pair <string, string>> & headers) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки события разрешения подключения
				 *
				 * @param eid идентификатор сервера
				 * @param cid идентификатор клиента
				 *
				 * \~english
				 * @brief Method processing the event of permitting a connection
				 *
				 * @param eid server identifier
				 * @param cid client identifier
				 *
				 * \~
				 */
				void accept(const event::id_t eid, const event::id_t cid) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки событий изменения состояния сервера
				 *
				 * @param eid    идентификатор клиента
				 * @param status новый статус сервера
				 * @param ctx    промежуточный контекст для передачи в функцию обратного вызова
				 *
				 * \~english
				 * @brief Method processing the events of the server state changing
				 *
				 * @param eid    client identifier
				 * @param status new server status
				 * @param ctx    intermediate context for passing into the callback function
				 *
				 * \~
				 */
				void state(const event::id_t eid, const event::status_t status, void * ctx) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки событий получения данных сервером
				 *
				 * @param eid    идентификатор клиента
				 * @param buffer буфер данных сервера
				 * @param size   размер данных сервера
				 * @param ctx    промежуточный контекст для передачи в функцию обратного вызова
				 *
				 * \~english
				 * @brief Method processing the events of data being received by the server
				 *
				 * @param eid    client identifier
				 * @param buffer server data buffer
				 * @param size   server data size
				 * @param ctx    intermediate context for passing into the callback function
				 *
				 * \~
				 */
				void read(const event::id_t eid, const uint8_t * buffer, const size_t size, void * ctx) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки неудачного резолвинга доменного имени
				 *
				 * @param id     идентификатор DNS-запроса
				 * @param record тип записи DNS
				 * @param domain доменное имя
				 *
				 * \~english
				 * @brief Method processing an unsuccessful domain name resolving
				 *
				 * @param id     DNS request identifier
				 * @param record DNS record type
				 * @param domain domain name
				 *
				 * \~
				 */
				void failure(const unit::dns_t::id_t id, const unit::dns_t::record_t record, const string & domain) noexcept;
				/**
				 * \~russian
				 * @brief Метод резолвинга доменного имени удалённого хоста в сетевой адрес
				 *
				 * @param id     идентификатор DNS-запроса
				 * @param family семейство адресов (IPv4/IPv6)
				 * @param domain доменное имя для резолвинга
				 * @param addr   указатель на структуру для хранения результата резолвинга
				 *
				 * \~english
				 * @brief Method resolving the domain name of a remote host into a network address
				 *
				 * @param id     DNS request identifier
				 * @param family address family (IPv4/IPv6)
				 * @param domain domain name to resolve
				 * @param addr   pointer to the structure for storing the resolving result
				 *
				 * \~
				 */
				void resolve(const unit::dns_t::id_t id, const event::family_t family, const string & domain, const net::addr_t * addr) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод распознавания и обслуживания соединения HTTP/2 пира
				 *
				 * @param eid    идентификатор пира
				 * @param peer   параметры пира
				 * @param buffer буфер входящих данных
				 * @param size   размер входящих данных
				 * @return       признак обработки данных адаптером HTTP/2
				 *
				 * \~english
				 * @brief Method detecting and serving the HTTP/2 connection of a peer
				 *
				 * @param eid    peer identifier
				 * @param peer   peer parameters
				 * @param buffer incoming data buffer
				 * @param size   incoming data size
				 * @return       flag of data processing by the HTTP/2 adapter
				 *
				 * \~
				 */
				bool readHTTP2(const event::id_t eid, peer_t & peer, const uint8_t * buffer, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод разбора входящих данных HTTP/1.x пира
				 *
				 * @param eid    идентификатор пира
				 * @param peer   параметры пира
				 * @param buffer буфер входящих данных
				 * @param size   размер входящих данных
				 *
				 * \~english
				 * @brief Method parsing the incoming HTTP/1.x data of a peer
				 *
				 * @param eid    peer identifier
				 * @param peer   peer parameters
				 * @param buffer incoming data buffer
				 * @param size   incoming data size
				 *
				 * \~
				 */
				void readHTTP1(const event::id_t eid, peer_t & peer, const uint8_t * buffer, const size_t size, const uint32_t sid = 0) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки функций обратного вызова
				 *
				 * @param callback функции обратного вызова
				 *
				 * \~english
				 * @brief Method of the setting of the callback functions
				 *
				 * @param callback callback functions
				 *
				 * \~
				 */
				void callback(const awh::callback_t & callback) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения данных от клиента (заглушка для сервера HTTP-прокси)
				 *
				 * @return результат получения данных
				 *
				 * \~english
				 * @brief Method of receiving data from the client (a stub for the HTTP proxy server)
				 *
				 * @return data receiving result
				 *
				 * \~
				 */
				bool recv(const event::id_t) noexcept;
				/**
				 * \~russian
				 * @brief Метод перемещения данных между сервером и другим событием (заглушка для сервера HTTP-прокси)
				 *
				 * @return результат выполнения перемещения
				 *
				 * \~english
				 * @brief Method of moving data between the server and another event (a stub for the HTTP proxy server)
				 *
				 * @return result of performing the moving
				 *
				 * \~
				 */
				bool splice(const event::id_t, const event::id_t) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки данных клиенту (заглушка для сервера HTTP-прокси)
				 *
				 * @return количество байт данных, отправленных клиенту
				 *
				 * \~english
				 * @brief Method of sending data to the client (a stub for the HTTP proxy server)
				 *
				 * @return number of data bytes sent to the client
				 *
				 * \~
				 */
				size_t send(const event::id_t, const void *, const size_t) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод приостановки работы пира
				 *
				 * @param eid идентификатор события пира
				 * @return    результат выполнения приостановки работы
				 *
				 * \~english
				 * @brief Method of the suspension of the operation of a peer
				 *
				 * @param eid peer event identifier
				 * @return    result of performing the operation suspension
				 *
				 * \~
				 */
				bool pause(const event::id_t eid) noexcept;
				/**
				 * \~russian
				 * @brief Метод возобновления работы пира
				 *
				 * @param eid идентификатор события пира
				 * @return    результат выполнения возобновления работы
				 *
				 * \~english
				 * @brief Method of the resumption of the operation of a peer
				 *
				 * @param eid peer event identifier
				 * @return    result of performing the operation resumption
				 *
				 * \~
				 */
				bool resume(const event::id_t eid) noexcept;
				/**
				 * \~russian
				 * @brief Метод уничтожения события пира
				 *
				 * @param eid идентификатор события пира для уничтожения
				 *
				 * \~english
				 * @brief Method of the destruction of a peer event
				 *
				 * @param eid identifier of the peer event to destroy
				 *
				 * \~
				 */
				void destroy(const event::id_t eid) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения опций события
				 *
				 * @param eid идентификатор события
				 * @return    опции события
				 *
				 * \~english
				 * @brief Method of the obtaining of the event options
				 *
				 * @param eid event identifier
				 * @return    event options
				 *
				 * \~
				 */
				uint16_t getOptions(const event::id_t eid) const noexcept;
				/**
				 * \~russian
				 * @brief Метод установки опций события
				 *
				 * @param eid     идентификатор события
				 * @param options опции события для установки
				 * @return        результат выполнения установки
				 *
				 * \~english
				 * @brief Method of the setting of the event options
				 *
				 * @param eid     event identifier
				 * @param options event options to set
				 * @return        result of performing the setting
				 *
				 * \~
				 */
				bool setOptions(const event::id_t eid, const uint16_t options) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки опции события
				 *
				 * @param eid    идентификатор события
				 * @param option опция события для установки
				 * @param mode   режим установки опции события
				 * @return       результат выполнения установки
				 *
				 * \~english
				 * @brief Method of the setting of the event option
				 *
				 * @param eid    event identifier
				 * @param option event option to set
				 * @param mode   event option setting mode
				 * @return       result of performing the setting
				 *
				 * \~
				 */
				bool setOption(const event::id_t eid, const uint16_t option, const bool mode) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения адреса хоста целевой машины пира
				 *
				 * @param eid идентификатор события пира
				 * @return    адрес хоста целевой машины
				 *
				 * \~english
				 * @brief Method obtaining the host address of the target machine of a peer
				 *
				 * @param eid peer event identifier
				 * @return    host address of the target machine
				 *
				 * \~
				 */
				string getTarget(const event::id_t eid) const noexcept;
				/**
				 * \~russian
				 * @brief Метод получения порта удалённого узла пира
				 *
				 * @param eid идентификатор события пира
				 * @return    порт удалённого узла
				 *
				 * \~english
				 * @brief Method obtaining the port of the remote node of a peer
				 *
				 * @param eid peer event identifier
				 * @return    remote node port
				 *
				 * \~
				 */
				uint16_t getTargetPort(const event::id_t eid) const noexcept;
				/**
				 * \~russian
				 * @brief Метод получения адреса хоста целевой машины пира
				 *
				 * @param eid    идентификатор события пира
				 * @param target объект для извлечения адреса хоста целевой машины
				 * @return       результат выполнения извлечения адреса хоста целевой машины
				 *
				 * \~english
				 * @brief Method obtaining the host address of the target machine of a peer
				 *
				 * @param eid    peer event identifier
				 * @param target object for extracting the host address of the target machine
				 * @return       result of performing the extraction of the host address of the target machine
				 *
				 * \~
				 */
				bool getTarget(const event::id_t eid, unique_ptr <net::addr_t> & target) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки области авторизации вызова 407
				 *
				 * @param realm область авторизации (realm)
				 *
				 * \~english
				 * @brief Method setting the authorization realm of the challenge 407
				 *
				 * @param realm authorization realm
				 *
				 * \~
				 */
				void realm(const string & realm) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки режима строгости проверки учётных данных
				 *
				 * @param mode режим строгости проверки
				 *
				 * \~english
				 * @brief Method setting the mode of the strictness of the checking of credentials
				 *
				 * @param mode strictness checking mode
				 *
				 * \~
				 */
				void mode(const http::auth_t::mode_t mode) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки учётных данных для авторизации на вышестоящем прокси
				 *
				 * @param user имя пользователя
				 * @param pass пароль
				 *
				 * \~english
				 * @brief Method setting the credentials for the authorization on the upstream proxy
				 *
				 * @param user user name
				 * @param pass password
				 *
				 * \~
				 */
				void upstreamUser(string_view user, string_view pass) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки вышестоящего прокси для исходящих соединений
				 *
				 * @details При типе SOCKS5 либо HTTP исходящие соединения к целевым узлам
				 *          открываются через вышестоящий прокси соответствующего протокола;
				 *          тип NONE возвращает прямые соединения.
				 *
				 * @param type тип вышестоящего прокси
				 * @param host имя узла вышестоящего прокси (FQDN либо литерал IP)
				 * @param port порт вышестоящего прокси
				 * @return     результат установки
				 *
				 * \~english
				 * @brief Method setting the upstream proxy for outgoing connections
				 *
				 * @details With the type SOCKS5 or HTTP the outgoing connections to the target nodes
				 *          are opened through an upstream proxy of the corresponding protocol;
				 *          the type NONE restores the direct connections.
				 *
				 * @param type upstream proxy type
				 * @param host upstream proxy host name (FQDN or IP literal)
				 * @param port upstream proxy port
				 * @return     setting result
				 *
				 * \~
				 */
				bool upstream(const upstream_t type, string_view host, const uint16_t port) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки схемы авторизации клиентов на прокси
				 *
				 * @param type схема авторизации (NONE — открытый прокси)
				 * @param hash хеш-функция схем Digest/HMAC
				 *
				 * \~english
				 * @brief Method setting the scheme of the authorization of clients on the proxy
				 *
				 * @param type authorization scheme (NONE — open proxy)
				 * @param hash hash function of the schemes Digest/HMAC
				 *
				 * \~
				 */
				void scheme(const http::auth_t::type_t type, const http::auth_t::hash_t hash = http::auth_t::hash_t::MD5) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки функции проверки токена доступа
				 *
				 * @param callback функция проверки токена для схемы Bearer
				 *
				 * \~english
				 * @brief Method setting the function of the checking of the access token
				 *
				 * @param callback function of the checking of the token for the scheme Bearer
				 *
				 * \~
				 */
				void callbackCheckToken(function <bool (const string &)> callback) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки функции извлечения ключа пользователя
				 *
				 * @param callback функция извлечения ключа для схемы HMAC
				 *
				 * \~english
				 * @brief Method setting the function of the extracting of the key of a user
				 *
				 * @param callback function of the extracting of the key for the scheme HMAC
				 *
				 * \~
				 */
				void callbackExtractKey(function <string (const string &)> callback) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки функции извлечения пароля пользователя
				 *
				 * @param callback функция извлечения пароля для схемы Digest
				 *
				 * \~english
				 * @brief Method setting the function of the extracting of the password of a user
				 *
				 * @param callback function of the extracting of the password for the scheme Digest
				 *
				 * \~
				 */
				void callbackExtractPass(function <string (const string &)> callback) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки функции проверки пары имя пользователя/пароль
				 *
				 * @param callback функция проверки учётных данных Basic
				 *
				 * \~english
				 * @brief Method setting the function of the checking of the pair user name/password
				 *
				 * @param callback function of the checking of the credentials Basic
				 *
				 * \~
				 */
				void callbackCheckUser(function <bool (const string &, const string &)> callback) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Конструктор копирования (запрещаем)
				 *
				 * \~english
				 * @brief Copy constructor (forbidden)
				 *
				 * \~
				 */
				HttpProxy(const HttpProxy &) = delete;
				/**
				 * \~russian
				 * @brief Оператор копирования (запрещаем)
				 *
				 * @return текущее значение объекта
				 *
				 * \~english
				 * @brief Copy assignment operator (forbidden)
				 *
				 * @return current value of the object
				 *
				 * \~
				 */
				HttpProxy & operator = (const HttpProxy &) = delete;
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
				explicit HttpProxy() noexcept;
				/**
				 * \~russian
				 * @brief Конструктор
				 *
				 * @param dns объект DNS-резолвера
				 *
				 * \~english
				 * @brief Constructor
				 *
				 * @param dns DNS resolver object
				 *
				 * \~
				 */
				explicit HttpProxy(unit::dns_t * dns) noexcept;
				/**
				 * \~russian
				 * @brief Конструктор
				 *
				 * @param cts идентификатор шаблона контекста безопасности
				 *
				 * \~english
				 * @brief Constructor
				 *
				 * @param cts security context template identifier
				 *
				 * \~
				 */
				explicit HttpProxy(const tls::coder::id_t cts) noexcept;
				/**
				 * \~russian
				 * @brief Конструктор
				 *
				 * @param cts идентификатор шаблона контекста безопасности
				 * @param dns объект DNS-резолвера
				 *
				 * \~english
				 * @brief Constructor
				 *
				 * @param cts security context template identifier
				 * @param dns DNS resolver object
				 *
				 * \~
				 */
				explicit HttpProxy(const tls::coder::id_t cts, unit::dns_t * dns) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Деструктор
				 *
				 * \~english
				 * @brief Destructor
				 *
				 * \~
				 */
				~HttpProxy() noexcept;
		} http_proxy_t;
	};
};

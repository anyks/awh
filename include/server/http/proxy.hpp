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
			private:
				/**
				 * \~russian
				 * @brief Протокольный фронт мультиплексированного соединения
				 *
				 * \~english
				 * @brief Protocol front of a multiplexed connection
				 *
				 * \~
				 */
				class Front;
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
				/**
				 * \~russian
				 * @brief Исполнитель переговоров со звеньями цепочки вышестоящих прокси
				 *
				 * \~english
				 * @brief Executor of the negotiations with the hops of the upstream proxy chain
				 *
				 * \~
				 */
				class Chain;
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
				enum class upstream_type_t : uint8_t {
					NONE   = 0x00, // Прямое соединение с целевым узлом
					SOCKS5 = 0x01, // Цепочка через вышестоящий прокси SOCKS5
					HTTP   = 0x02  // Цепочка через вышестоящий HTTP-прокси
				};
			public:
				/**
				 * \~russian
				 * @brief Звено цепочки вышестоящих прокси
				 *
				 * @details Каждое звено несёт собственные тип, адрес и учётные данные;
				 *          порядок звеньев в цепочке соответствует порядку прохождения.
				 *
				 * \~english
				 * @brief Hop of the upstream proxy chain
				 *
				 * @details Each hop carries its own type, address and credentials;
				 *          the order of the hops matches the order of traversal.
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Upstream {
					// Тип вышестоящего прокси звена
					upstream_type_t type;
					// Порт вышестоящего прокси
					uint16_t port;
					// Имя узла вышестоящего прокси (FQDN либо литерал IP)
					string host;
					// Имя пользователя для авторизации на звене
					string user;
					// Пароль для авторизации на звене
					string pass;
					/**
					 * \~russian
					 * @brief Конструктор структуры Звено цепочки вышестоящих прокси
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit Upstream() noexcept;
					/**
					 * \~russian
					 * @brief Конструктор звена цепочки
					 *
					 * @param type тип вышестоящего прокси звена
					 * @param host имя узла вышестоящего прокси
					 * @param port порт вышестоящего прокси
					 * @param user имя пользователя для авторизации
					 * @param pass пароль для авторизации
					 *
					 * \~english
					 * @brief Constructor of a chain hop
					 *
					 * @param type upstream proxy type of the hop
					 * @param host upstream proxy host name
					 * @param port upstream proxy port
					 * @param user user name for the authorization
					 * @param pass password for the authorization
					 *
					 * \~
					 */
					explicit Upstream(const upstream_type_t type, string_view host, const uint16_t port, string_view user = "", string_view pass = "") noexcept;
				} upstream_t;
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
					// Функция структурированного журнала событий
					function <void (const string &, const event::id_t, const string &)> journal;
					// Функция проверки доступа к целевому узлу и методу запроса
					function <bool (const event::id_t, const string &, const uint16_t, const string &)> acl;
					/**
					 * \~russian
					 * @brief Конструктор структуры функция обратного вызова
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit Callbacks() noexcept;
				} callbacks_t;
				/**
				 * \~russian
				 * @brief Структура точки назначения исходящего соединения
				 *
				 * \~english
				 * @brief Structure of the destination point of an outgoing connection
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Endpoint {
					// Порт адресата
					uint16_t port;
					// Имя узла адресата
					string host;
					/**
					 * \~russian
					 * @brief Конструктор структуры точки назначения исходящего соединения
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit Endpoint() noexcept;
				} endpoint_t;
				/**
				 * \~russian
				 * @brief Нейтральное поле заголовка или трейлера сообщения
				 *
				 * \~english
				 * @brief Neutral field of a message header or trailer
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Field {
					// Имя поля
					string name;
					// Значение поля
					string value;
					/**
					 * \~russian
					 * @brief Конструктор по умолчанию структуры Нейтральное поле заголовка или трейлера сообщения
					 *
					 * \~english
					 * @brief Constructor by default
					 *
					 * \~
					 */
					explicit Field() noexcept;
					/**
					 * \~russian
					 * @brief Конструктор структуры Нейтральное поле заголовка или трейлера сообщения с заданными параметрами
					 *
					 * @param name  имя поля
					 * @param value значение поля
					 *
					 * \~english
					 * @brief Constructor with the specified parameters
					 *
					 * @param name  field name
					 * @param value field value
					 *
					 * \~
					 */
					explicit Field(const string & name, const string & value) noexcept;
				} field_t;
				/**
				 * \~russian
				 * @brief Структура контекста обмена текущего запроса
				 *
				 * \~english
				 * @brief Structure of the context of the exchange of the current request
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ TX {
					// Признак завершения потокового тела запроса
					bool end;
					// Признак отправки заголовков потокового запроса целевому узлу
					bool head;
					// Накопитель тела потокового запроса до готовности исходящего соединения
					string body;
					/**
					 * \~russian
					 * @brief Конструктор структуры контекста обмена текущего запроса
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit TX() noexcept;
				} tx_t;
				/**
				 * \~russian
				 * @brief Структура контекста обмена текущего запроса
				 *
				 * \~english
				 * @brief Structure of the context of the exchange of the current request
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ RX {
					// Признак завершения потокового тела ответа
					bool end;
					// Признак отправки заголовков потокового ответа клиенту
					bool head;
					// Признак отправки завершения потокового ответа
					bool tail;
					// Накопитель тела потокового ответа до отправки заголовков клиенту
					string body;
					// Буфер ранних данных туннеля
					vector <uint8_t> buffer;
					/**
					 * \~russian
					 * @brief Конструктор структуры контекста обмена текущего запроса
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit RX() noexcept;
				} rx_t;
				/**
				 * \~russian
				 * @brief Структура состояния одного запроса прокси-сервера
				 *
				 * @details Объединяет состояние протокольного модуля HTTP/1.x и исходящего
				 *          соединения. HTTP/1.x использует экземпляр в пире, мультиплексированный
				 *          протокол — отдельный экземпляр на каждый поток.
				 *
				 * \~english
				 * @brief Structure of the state of a single proxy server request
				 *
				 * @details Joins the HTTP/1.x protocol module state and the outgoing connection.
				 *          HTTP/1.x uses an instance in the peer, a multiplexed protocol uses
				 *          a separate instance for each stream.
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Request {
					// Контекст исходящего запроса
					tx_t tx;
					// Контекст входящего ответа
					rx_t rx;
					// Признак запуска обслуживания запроса
					bool served;
					// Признак пересылки запроса через вышестоящий HTTP-прокси
					bool forward;
					// Признак кадрирования тела ответа вышестоящего прокси механизмом chunked
					bool chunked;
					// Признак выдачи ответа через вышестоящий прокси клиенту пира
					bool response;
					// Параметры цели исходящего соединения
					endpoint_t target;
					// Параметры UDP-цели RFC 9298
					endpoint_t udpTarget;
					// Идентификатор события исходящего клиента к целевому узлу
					event::id_t eid;
					// Идентификатор DNS-резолвера
					unit::dns_t::id_t did;
					// Контекст обмена текущего запроса
					proto::http::proxy::server_t::ctx_t ctx;
					// Накопитель записей потоков туннеля
					string frames;
					// Трейлеры ответа вышестоящего прокси в проводном представлении
					string trailers;
					// Исполнитель переговоров со звеньями цепочки вышестоящих прокси
					unique_ptr <Chain> chain;
					// Фасад клиента вышестоящего прокси
					unique_ptr <client_t> upstream;
					// Объект DNS-резолвера соединения через вышестоящий прокси
					unique_ptr <unit::dns_t> resolver;
					// Протокольный модуль обслуживания запроса
					unique_ptr <proto::http::proxy::server_t> module;
					/**
					 * \~russian
					 * @brief Конструктор структуры состояния одного запроса прокси-сервера
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit Request() noexcept;
				} request_t;
				/**
				 * \~russian
				 * @brief Класс для хранения информации о пирах
				 *
				 * @details Пир — это удалённый клиент, подключившийся к прокси-серверу. Каждый пир
				 *          владеет состоянием HTTP/1.x и указателем на протокольный фронт; разбор запросов и
				 *          сборка ответов ведутся независимо по каждому соединению.
				 *
				 * \~english
				 * @brief Class for storing the information about peers
				 *
				 * @details A peer is a remote client connected to the proxy server. Each peer
				 *          owns the HTTP/1.x state and the protocol front pointer; request parsing and
				 *          answer assembly are conducted independently per each connection.
				 *
				 * \~
				 */
				typedef class __AWH_SHARED_EXPORT__ Peer : public request_t {
					public:
						/**
						 * \~russian
						 * @brief Структура состояния буфера DATA
						 *
						 * \~english
						 * @brief Structure of the DATA buffer state
						 *
						 * \~
						 */
						typedef struct __AWH_SHARED_EXPORT__ State {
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
							 * @brief Конструктор структуры состояния буфера DATA
							 *
							 * \~english
							 * @brief Constructor of the structure
							 *
							 * \~
							 */
							explicit State() noexcept;
						} state_t;
						/**
						 * \~russian
						 * @brief Структура состояния отдельного потока мультиплексированного соединения
						 *
						 * \~english
						 * @brief Structure of the state of a separate multiplexed stream
						 *
						 * \~
						 */
						typedef struct __AWH_SHARED_EXPORT__ Stream : request_t {
							// Объект состояния буфера DATA
							state_t state;
							// Поток переключён в туннельный обмен
							bool tunnel;
							// Признак приостановки исходящего соединения из-за backpressure
							bool paused;
							// Признак chunked-кадрирования тела потокового запроса
							bool chunked;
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
							// Внутренний идентификатор потока HTTP/2 и HTTP/3
							uint32_t sid;
							// Идентификатор потока QUIC для HTTP/3
							uint64_t qsid;
							// Путь запроса
							string path;
							// Тело запроса, собранное из DATA-кадров
							string body;
							// Метод запроса в проводном представлении
							string method;
							// Схема запроса
							string scheme;
							// Накопитель капсул RFC 9297 в потоке данных
							string capsule;
							// Протокол расширенного CONNECT RFC 8441
							string protocol;
							// Полномочия запроса
							string authority;
							// Буфер данных, ожидающих отправки кадром DATA
							string dataQueue;
							// Ранние данные туннеля до выдачи ответа
							string earlyTunnel;
							// Заголовки запроса в нейтральном представлении
							vector <field_t> headers;
							// Трейлеры запроса в нейтральном представлении
							vector <field_t> trailers;
							/**
							 * \~russian
							 * @brief Конструктор структуры состояния отдельного потока мультиплексированного соединения
							 *
							 * \~english
							 * @brief Constructor of the structure
							 *
							 * \~
							 */
							explicit Stream() noexcept;
						} stream_t;
					public:
						// Признак приостановки исходящего соединения из-за переполнения очереди отправки
						bool paused;
						// Признак закрытия пира после опустошения очереди отправки
						bool closing;
						// Признак незавершённой выдачи данных источником TLS
						bool pulling;
					public:
						// Буфер проводных данных, ожидающих отправки клиенту
						string pending;
					public:
						// Протокольный фронт соединения HTTP/2 либо HTTP/3
						unique_ptr <Front> front;
					public:
						/**
						 * \~russian
						 * @brief Оператор перемещения
						 *
						 * @param other перемещаемые параметры пира
						 * @return      перемещённые параметры пира
						 *
						 * \~english
						 * @brief Move assignment operator
						 *
						 * @param other moved peer parameters
						 * @return      moved peer parameters
						 *
						 * \~
						 */
						Peer & operator = (Peer && other) noexcept;
					public:
						/**
						 * \~russian
						 * @brief Конструктор перемещения
						 *
						 * @param other перемещаемые параметры пира
						 *
						 * \~english
						 * @brief Constructor of the class moved peer parameters (move)
						 *
						 * @param other moved peer parameters
						 *
						 * \~
						 */
						explicit Peer(Peer && other) noexcept;
					public:
						/**
						 * \~russian
						 * @brief Конструктор класса для хранения информации о пирах
						 *
						 * \~english
						 * @brief Constructor of the class
						 *
						 * \~
						 */
						explicit Peer() noexcept;
						/**
						 * \~russian
						 * @brief Деструктор класса для хранения информации о пирах
						 *
						 * \~english
						 * @brief Destructor of the class
						 *
						 * \~
						 */
						~Peer() noexcept;
				} peer_t;
			private:
				// Порт вышестоящего прокси
				uint16_t _upstreamPort;
			private:
				// Объект функций обратного вызова
				callbacks_t _callbacks;
			private:
				// Объект юнита клиента для исходящих соединений к целевым узлам
				unit::client_t _client;
				// Тип вышестоящего прокси для исходящих соединений (NONE — прямое соединение)
				upstream_type_t _upstream;
			private:
				// Тип сокета транспорта исходящих соединений к целевым узлам
				event::type_t _targetType;
				// Протокол транспорта исходящих соединений к целевым узлам
				event::protocol_t _targetProtocol;
			private:
				// Хеш-функция схем Digest/HMAC
				proto::http::auth_t::hash_t _hash;
				// Режим строгости проверки учётных данных
				proto::http::auth_t::mode_t _mode;
				// Схема авторизации клиентов на прокси (NONE — открытый прокси)
				proto::http::auth_t::type_t _scheme;
			private:
				// Лимиты безопасности парсеров протокольных модулей
				proto::http::parser_http_t::limits_t _limits;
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
				// Звенья цепочки вышестоящих прокси после первого
				vector <upstream_t> _chain;
				// Список выведенных из работы клиентов вышестоящих прокси, ожидающих безопасного разрушения
				vector <request_t> _retired;
			private:
				// Список для сопоставления идентификаторов пиров с их параметрами
				unordered_map <event::id_t, peer_t> _peers;
				// Пользовательские страницы ошибок по кодам состояния
				unordered_map <uint16_t, string> _errorPages;
				// Список для сопоставления идентификаторов исходящих клиентов с пирами
				unordered_map <event::id_t, event::id_t> _clients;
				// Список для сопоставления идентификаторов исходящих клиентов с потоками
				unordered_map <event::id_t, uint32_t> _clientStreams;
				// Список для сопоставления идентификаторов DNS-запросов с пирами
				unordered_map <unit::dns_t::id_t, event::id_t> _resolves;
				// Список для сопоставления идентификаторов DNS-запросов с потоками
				unordered_map <unit::dns_t::id_t, uint32_t> _resolveStreams;
			private:
				/**
				 * \~russian
				 * @brief Метод проверки транспорта цели, несущего потоки
				 *
				 * @details Транспорт цели несёт потоки, когда соединение с целевым узлом
				 *          мультиплексирует их: это ассоциация SCTP SOCK_SEQPACKET.
				 *
				 * @return признак транспорта цели, несущего потоки
				 *
				 * \~english
				 * @brief Method checking the target transport carrying the streams
				 *
				 * @details The target transport carries the streams when the connection with the target node
				 *          multiplexes them: it is an SCTP SOCK_SEQPACKET association.
				 *
				 * @return flag of the target transport carrying the streams
				 *
				 * \~
				 */
				bool streamTarget() const noexcept;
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
				 * @brief Метод выбора состояния запроса пира или потока
				 *
				 * @param peer параметры пира
				 * @param sid  идентификатор потока, ноль для HTTP/1.x
				 * @return     состояние выбранного запроса
				 *
				 * \~english
				 * @brief Method selecting the request state of a peer or stream
				 *
				 * @param peer peer parameters
				 * @param sid  stream identifier, zero for HTTP/1.x
				 * @return     selected request state
				 *
				 * \~
				 */
				request_t & requestState(peer_t & peer, const uint32_t sid = 0) noexcept;
				/**
				 * \~russian
				 * @brief Метод постановки потокового фрагмента тела запроса
				 *
				 * @param peer   параметры пира
				 * @param buffer буфер фрагмента тела
				 * @param size   размер фрагмента тела
				 * @param end    признак завершения тела
				 * @return       результат обработки фрагмента
				 *
				 * \~english
				 * @brief Method of the queuing of a streaming request body fragment
				 *
				 * @param peer   peer parameters
				 * @param buffer body fragment buffer
				 * @param size   body fragment size
				 * @param end    body completion flag
				 * @return       fragment processing result
				 *
				 * \~
				 */
				bool streamRequest(peer_t & peer, const uint32_t sid, const void * buffer, const size_t size, const bool end) noexcept;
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
				void setupRequest(request_t & request, const event::id_t eid = 0, const uint32_t sid = 0, const bool stream = false) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод отправки октетов запроса целевому узлу
				 *
				 * @param state состояние запроса
				 * @param data  октеты запроса
				 *
				 * \~english
				 * @brief Method sending request octets to the target node
				 *
				 * @param state request state
				 * @param data  request octets
				 *
				 * \~
				 */
				void sendOrigin(request_t & state, const string & data) noexcept;
				/**
				 * \~russian
				 * @brief Метод пересылки данных туннеля целевому узлу
				 *
				 * @details Если транспорт цели несёт потоки — октеты туннеля разбираются
				 *          на записи потоков и перекладываются к цели один в один, с сохранением
				 *          номера потока и границ записи. Иначе октеты уходят как есть
				 *
				 * @param state  состояние обслуживаемого запроса
				 * @param buffer буфер данных туннеля
				 * @param size   размер данных туннеля
				 *
				 * \~english
				 * @brief Method of forwarding the tunnel data to the target node
				 *
				 * @details If the target transport carries the streams — the octets of the tunnel are parsed
				 *          into the stream records and are laid over to the target one to one, preserving
				 *          the stream number and the record boundaries. Otherwise the octets go as they are
				 *
				 * @param state  state of the request being served
				 * @param buffer data buffer of the tunnel
				 * @param size   size of the data of the tunnel
				 *
				 * \~
				 */
				void sendTunnel(request_t & state, const void * buffer, const size_t size) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод завершения потокового обмена ответа
				 *
				 * @param eid  идентификатор пира
				 * @param peer параметры пира
				 * @param sid  идентификатор потока, ноль для HTTP/1.x
				 *
				 * \~english
				 * @brief Method of the completion of the streaming answer exchange
				 *
				 * @param eid  peer identifier
				 * @param peer peer parameters
				 * @param sid  stream identifier, zero for HTTP/1.x
				 *
				 * \~
				 */
				void forwardStream(const event::id_t eid, peer_t & peer, const uint32_t sid) noexcept;
				/**
				 * \~russian
				 * @brief Метод выдачи накопленного потокового ответа клиенту
				 *
				 * @param eid  идентификатор пира
				 * @param peer параметры пира
				 * @return     результат выдачи ответа
				 *
				 * \~english
				 * @brief Method of the sending of the queued streaming answer to the client
				 *
				 * @param eid  peer identifier
				 * @param peer peer parameters
				 * @return     answer sending result
				 *
				 * \~
				 */
				bool flushResponse(const event::id_t eid, peer_t & peer, const uint32_t sid = 0) noexcept;
				/**
				 * \~russian
				 * @brief Метод постановки потокового фрагмента тела ответа
				 *
				 * @param eid    идентификатор пира
				 * @param peer   параметры пира
				 * @param buffer буфер фрагмента тела
				 * @param size   размер фрагмента тела
				 * @param end    признак завершения тела
				 * @return       результат обработки фрагмента
				 *
				 * \~english
				 * @brief Method of the queuing of a streaming answer body fragment
				 *
				 * @param eid    peer identifier
				 * @param peer   peer parameters
				 * @param buffer body fragment buffer
				 * @param size   body fragment size
				 * @param end    body completion flag
				 * @return       fragment processing result
				 *
				 * \~
				 */
				bool streamResponse(const event::id_t eid, peer_t & peer, const uint32_t sid, const void * buffer, const size_t size, const bool end) noexcept;
			/**
			 * \~russian
			 * @brief Приём сообщения SCTP от целевого узла доступен лишь на системах с нативным SCTP
			 *
			 * \~english
			 * @brief The reception of an SCTP message from the target node is available only on the systems with native SCTP
			 *
			 * \~
			 */
			#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun) || defined(DOXYGEN)
			private:
				/**
				 * \~russian
				 * @brief Метод обработки сообщения SCTP от целевого узла
				 *
				 * @details Сообщение целевого узла перекладывается в туннель записью потока
				 *          с номером потока ассоциации; конец потока несёт пустая запись,
				 *          граница записи ассоциации концом потока не является.
				 *
				 * @param eid  идентификатор события исходящего клиента
				 * @param data данные принятого сообщения SCTP
				 * @param size размер данных принятого сообщения SCTP
				 * @param info метаданные принятого сообщения SCTP
				 *
				 * \~english
				 * @brief Method processing an SCTP message from the target node
				 *
				 * @details The message of the target node is laid over into the tunnel by a stream record
				 *          with the number of the association stream; the end of the stream is carried by
				 *          an empty record, the boundary of the association record is not the end of the stream.
				 *
				 * @param eid  event identifier of the outgoing client
				 * @param data data of the received SCTP message
				 * @param size size of the data of the received SCTP message
				 * @param info metadata of the received SCTP message
				 *
				 * \~
				 */
				void messageClient(const event::id_t eid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t & info) noexcept;
			#endif
			private:
				/**
				 * \~russian
				 * @brief Метод проверки готовности сетевого сервиса фасада
				 *
				 * @return признак рабочего состояния сервиса
				 *
				 * \~english
				 * @brief Method checking the readiness of the network service of the facade
				 *
				 * @return working state flag of the service
				 *
				 * \~
				 */
				bool serving() const noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки установленного соединения QUIC
				 *
				 * \~english
				 * @brief Method processing an established QUIC connection
				 *
				 * \~
				 */
				void opened(const event::id_t cid) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки готовности потока QUIC принимать данные
				 *
				 * \~english
				 * @brief Method processing QUIC stream readiness to accept data
				 *
				 * \~
				 */
				void writable(const event::id_t cid, const uint64_t sid) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки датаграммы приложения QUIC
				 *
				 * \~english
				 * @brief Method processing a QUIC application datagram
				 *
				 * \~
				 */
				void message(const event::id_t cid, const string & data) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки завершения соединения QUIC
				 *
				 * @param cid   идентификатор соединения
				 * @param error код ошибки транспорта
				 *
				 * \~english
				 * @brief Method processing QUIC connection termination
				 *
				 * @param cid   connection identifier
				 * @param error transport error code
				 *
				 * \~
				 */
				void closed(const event::id_t cid, const proto::quic::error_t error) noexcept;
				/**
				 * \~russian
				 * @brief Метод завершения соединения приложением
				 *
				 * @details Соединение QUIC завершается кадром завершения, а ассоциация SCTP
				 *          SOCK_SEQPACKET — уничтожением события клиента.
				 *
				 * @param cid    идентификатор соединения
				 * @param code   код завершения соединения
				 * @param reason причина завершения соединения
				 *
				 * \~english
				 * @brief Method terminating a connection by the application
				 *
				 * @details A QUIC connection is terminated by the closing frame, and an SCTP
				 *          SOCK_SEQPACKET association — by the destruction of the client event.
				 *
				 * @param cid    connection identifier
				 * @param code   connection termination code
				 * @param reason connection termination reason
				 *
				 * \~
				 */
				void close(const event::id_t cid, const uint64_t code = 0, string_view reason = "") noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки собранных данных потока QUIC
				 *
				 * @param cid  идентификатор соединения
				 * @param sid  идентификатор потока
				 * @param data данные потока
				 * @param fin  признак завершения потока
				 *
				 * \~english
				 * @brief Method processing assembled QUIC stream data
				 *
				 * @param cid  connection identifier
				 * @param sid  stream identifier
				 * @param data stream data
				 * @param fin  stream completion flag
				 *
				 * \~
				 */
				void stream(const event::id_t cid, const uint64_t sid, const string & data, const bool fin) noexcept;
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
				 * @brief Метод продвижения переговоров со звеньями цепочки вышестоящих прокси
				 *
				 * @details Стартует переговоры со следующим звеном (buffer = nullptr)
				 *          либо скармливает им данные ответа текущего звена; по завершении
				 *          цепочки продолжает обслуживание запроса, при отказе — выдаёт 502.
				 *
				 * @param eid    идентификатор пира
				 * @param peer   параметры пира
				 * @param sid    идентификатор потока HTTP/2, ноль для HTTP/1.x
				 * @param buffer буфер данных ответа звена (nullptr — старт переговоров)
				 * @param size   размер данных ответа звена
				 *
				 * \~english
				 * @brief Method advancing the negotiations with the upstream proxy chain hops
				 *
				 * @details Starts the negotiations with the next hop (buffer = nullptr)
				 *          or feeds them with the answer data of the current hop; after
				 *          the chain completes it resumes the request servicing, on
				 *          a failure it answers 502.
				 *
				 * @param eid    peer identifier
				 * @param peer   peer parameters
				 * @param sid    HTTP/2 stream identifier, zero for HTTP/1.x
				 * @param buffer answer data buffer of the hop (nullptr — to start the negotiations)
				 * @param size   size of the answer data of the hop
				 *
				 * \~
				 */
				void runChain(const event::id_t eid, peer_t & peer, const uint32_t sid, const uint8_t * buffer, const size_t size) noexcept;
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
				 * @brief Метод приёма клиента без транспортного шифрования либо после рукопожатия TLS
				 *
				 * @details Регистрирует пира, настраивает протокольный модуль и выдаёт
				 *          потребителю событие разрешения подключения
				 *
				 * @param eid идентификатор сервера
				 * @param cid идентификатор клиента
				 *
				 * \~english
				 * @brief Method of accepting a client without transport encryption or after the TLS handshake
				 *
				 * @details Registers the peer, sets up the protocol module and issues
				 *          the connection acceptance event to the consumer
				 *
				 * @param eid server identifier
				 * @param cid client identifier
				 *
				 * \~
				 */
				void acceptClient(const event::id_t eid, const event::id_t cid) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод приостановки исходящего соединения пира
				 *
				 * @details Приостановка выполняется один раз: повторная приостановка уже
				 *          приостановленного соединения не нужна
				 *
				 * @param peer параметры пира
				 *
				 * \~english
				 * @brief Method of pausing the outgoing connection of a peer
				 *
				 * @details The pausing is performed once: the repeated pausing of the already
				 *          paused connection is not needed
				 *
				 * @param peer peer parameters
				 *
				 * \~
				 */
				void holdOrigin(peer_t & peer) noexcept;
				/**
				 * \~russian
				 * @brief Метод возобновления исходящего соединения пира
				 *
				 * @details Возобновление выполняется только для приостановленного соединения
				 *
				 * @param peer параметры пира
				 *
				 * \~english
				 * @brief Method of resuming the outgoing connection of a peer
				 *
				 * @details The resuming is performed only for the paused connection
				 *
				 * @param peer peer parameters
				 *
				 * \~
				 */
				void releaseOrigin(peer_t & peer) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод закрытия HTTP/1 после досылки ответа
				 *
				 * @details Закрывает пира только после исчерпания очереди отправки движка
				 *          и остатка шифротекста TLS
				 *
				 * @param eid идентификатор клиента
				 *
				 * \~english
				 * @brief Method of closing HTTP/1 after draining the response
				 *
				 * @details Closes the peer only after the engine send queue and
				 *          the remaining TLS ciphertext are exhausted
				 *
				 * @param eid client identifier
				 *
				 * \~
				 */
				void drainResponse(const event::id_t eid) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод досылки накопленного хвоста проводных данных пира
				 *
				 * @details Досылка выполняется по событию освобождения очереди отправки
				 *          сетевого движка: принятая им часть хвоста из накопителя удаляется,
				 *          а по опустошении накопителя исходящее соединение пира возобновляется
				 *
				 * @param eid  идентификатор клиента
				 * @param peer параметры пира
				 *
				 * \~english
				 * @brief Method of sending the accumulated tail of the wire data of a peer
				 *
				 * @details The sending is performed on the event of the network engine send
				 *          queue freeing up: the part of the tail accepted by the engine is
				 *          removed from the accumulator, and when the accumulator is emptied
				 *          the outgoing connection of the peer is resumed
				 *
				 * @param eid  client identifier
				 * @param peer peer parameters
				 *
				 * \~
				 */
				void flushWire(const event::id_t eid, peer_t & peer) noexcept;
				/**
				 * \~russian
				 * @brief Метод накопления неотправленного хвоста проводных данных пира
				 *
				 * @details Непринятые сетевым движком октеты не теряются: они накапливаются
				 *          в буфере пира и досылаются движку по мере освобождения его очереди,
				 *          а исходящее соединение пира приостанавливается до полной досылки
				 *
				 * @param peer   параметры пира
				 * @param buffer буфер данных для отправки
				 * @param size   размер данных для отправки
				 * @return       количество принятых приложением данных
				 *
				 * \~english
				 * @brief Method of accumulating the unsent tail of the wire data of a peer
				 *
				 * @details The octets not accepted by the network engine are not lost: they
				 *          are accumulated in the buffer of the peer and are sent to the engine
				 *          as its queue frees up, and the outgoing connection of the peer is
				 *          paused until the tail is sent completely
				 *
				 * @param peer   peer parameters
				 * @param buffer data buffer for the sending
				 * @param size   size of the data for the sending
				 * @return       amount of the data accepted by the application
				 *
				 * \~
				 */
				size_t queueWire(peer_t & peer, const void * buffer, const size_t size) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод выдачи шифротекста TLS клиента
				 *
				 * @details Вызывает базовый источник и обновляет признак незавершённой
				 *          выдачи данных пира перед возможным закрытием соединения
				 *
				 * @param eid    идентификатор клиента
				 * @param buffer адрес указателя на буфер выдаваемых данных
				 * @param size   ёмкость запроса на входе и размер выданных данных на выходе
				 * @return       признак продолжения вытягивания данных
				 *
				 * \~english
				 * @brief Method of supplying the client TLS ciphertext
				 *
				 * @details Calls the base source and updates the peer pending supply flag
				 *          before a possible connection close
				 *
				 * @param eid    client identifier
				 * @param buffer address of the supplied data buffer pointer
				 * @param size   request capacity on input and supplied data size on output
				 * @return       data pull continuation flag
				 *
				 * \~
				 */
				bool source(const event::id_t eid, const uint8_t ** buffer, size_t & size) noexcept;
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
			private:
				/**
				 * \~russian
				 * @brief Метод отправки октетов клиенту с учётом входящего транспортного шифрования
				 *
				 * @details При активном TLS октеты шифруются, а шифротекст уходит в сокет
				 *          через событие шифрования TLS; без TLS октеты отправляются напрямую
				 *
				 * @param eid    идентификатор клиента
				 * @param buffer буфер данных для отправки
				 * @param size   размер данных для отправки
				 * @return       количество отправленных данных
				 *
				 * \~english
				 * @brief Method of sending the octets to a client taking the incoming transport encryption into account
				 *
				 * @details With the active TLS the octets are encrypted and the ciphertext
				 *          goes to the socket through the TLS encryption event; without TLS
				 *          the octets are sent directly
				 *
				 * @param eid    client identifier
				 * @param buffer data buffer for the sending
				 * @param size   size of the data for the sending
				 * @return       amount of the sent data
				 *
				 * \~
				 */
				size_t sendWire(const event::id_t eid, const void * buffer, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки октетов клиенту без накопления неотправленного хвоста
				 *
				 * @details Отправка выполняется напрямую: при активном TLS октеты шифруются,
				 *          а шифротекст уходит в сокет через событие шифрования TLS; без TLS
				 *          октеты отправляются в сетевой движок, который вправе принять
				 *          меньше заказанного
				 *
				 * @param eid    идентификатор клиента
				 * @param buffer буфер данных для отправки
				 * @param size   размер данных для отправки
				 * @return       количество принятых к отправке данных
				 *
				 * \~english
				 * @brief Method of sending the octets to a client without accumulating the unsent tail
				 *
				 * @details The sending is performed directly: with the active TLS the octets
				 *          are encrypted and the ciphertext goes to the socket through the TLS
				 *          encryption event; without TLS the octets are sent to the network
				 *          engine, which is entitled to accept less than requested
				 *
				 * @param eid    client identifier
				 * @param buffer data buffer for the sending
				 * @param size   size of the data for the sending
				 * @return       amount of the data accepted for the sending
				 *
				 * \~
				 */
				size_t sendEngine(const event::id_t eid, const void * buffer, const size_t size) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод разбора открытых октетов клиента
				 *
				 * @details Обслуживает октеты, уже прошедшие транспортный уровень:
				 *          без TLS это данные сетевого движка, при TLS — расшифрованные
				 *          событием дешифрования половины, и повторное дешифрование
				 *          здесь не выполняется
				 *
				 * @param eid    идентификатор клиента
				 * @param buffer буфер открытых данных клиента
				 * @param size   размер открытых данных клиента
				 * @param ctx    промежуточный контекст для передачи в функцию обратного вызова
				 *
				 * \~english
				 * @brief Method of parsing the plaintext octets of a client
				 *
				 * @details Serves the octets that have already passed the transport layer:
				 *          without TLS these are the network engine data, with TLS they are
				 *          decrypted by the decryption event, and the repeated decryption
				 *          is not performed here
				 *
				 * @param eid    client identifier
				 * @param buffer plaintext client data buffer
				 * @param size   plaintext client data size
				 * @param ctx    intermediate context for passing into the callback function
				 *
				 * \~
				 */
				void readPlain(const event::id_t eid, const uint8_t * buffer, const size_t size, void * ctx) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки событий доступности очереди отправки сервера
				 *
				 * @details По освобождении очереди отправки сетевого движка досылает
				 *          накопленный хвост проводных данных пира
				 *
				 * @param eid    идентификатор клиента
				 * @param status новый статус очереди отправки
				 * @param size   размер доступного места в очереди отправки
				 * @param ctx    промежуточный контекст для передачи в функцию обратного вызова
				 *
				 * \~english
				 * @brief Method processing the events of the server send queue availability
				 *
				 * @details When the network engine send queue frees up, sends the accumulated
				 *          tail of the wire data of the peer
				 *
				 * @param eid    client identifier
				 * @param status new send queue status
				 * @param size   size of the available space in the send queue
				 * @param ctx    intermediate context for passing into the callback function
				 *
				 * \~
				 */
				void available(const event::id_t eid, const event::status_t status, const size_t size, void * ctx) noexcept;
			private:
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
				void read(const event::id_t eid, peer_t & peer, const uint8_t * buffer, const size_t size, const uint32_t sid = 0) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод проверки активного входящего транспортного шифрования пира
				 *
				 * @param eid идентификатор клиента
				 * @return    результат проверки
				 *
				 * \~english
				 * @brief Method checking the active incoming transport encryption of a peer
				 *
				 * @param eid client identifier
				 * @return    check result
				 *
				 * \~
				 */
				bool activeTLS(const event::id_t eid) const noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки событий состояния транспортного шифрования TLS
				 *
				 * @details После рукопожатия клиент принимается обычным путём фасада,
				 *          при отказе либо разрушении транспорта клиент уничтожается
				 *
				 * @param id    идентификатор транспортного уровня TLS
				 * @param eid   идентификатор клиента
				 * @param state состояние транспортного уровня TLS
				 *
				 * \~english
				 * @brief Method processing the events of the TLS transport state
				 *
				 * @details After the handshake the client is accepted by the usual facade path,
				 *          on a failure or transport destruction the client is destroyed
				 *
				 * @param id    TLS transport identifier
				 * @param eid   client identifier
				 * @param state TLS transport state
				 *
				 * \~
				 */
				void stateTLS(const tls::coder::id_t id, const event::id_t eid, const tls::coder::state_t state) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки событий шифрования/дешифрования транспортного уровня TLS
				 *
				 * @details Расшифрованные октеты клиента уходят в обычный разбор фасада,
				 *          шифротекст ответа накапливается и выдаётся сетевому движку
				 *
				 * @param id     идентификатор транспортного уровня TLS
				 * @param eid    идентификатор клиента
				 * @param event  тип события TLS
				 * @param buffer буфер данных события TLS
				 * @param size   размер данных события TLS
				 * @param ctx    промежуточный контекст для передачи в функцию обратного вызова
				 *
				 * \~english
				 * @brief Method processing the events of the TLS transport encryption/decryption
				 *
				 * @details The decrypted client octets go to the usual facade parsing,
				 *          the answer ciphertext is accumulated and given out to the network engine
				 *
				 * @param id     TLS transport identifier
				 * @param eid    client identifier
				 * @param event  TLS event type
				 * @param buffer TLS event data buffer
				 * @param size   TLS event data size
				 * @param ctx    intermediate context for passing into the callback function
				 *
				 * \~
				 */
				void processTLS(const tls::coder::id_t id, const event::id_t eid, const tls::coder::event_t event, const uint8_t * buffer, const size_t size, void * ctx) noexcept;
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
			/**
			 * Приём сообщений SCTP собирается лишь на системах с нативным SCTP
			 */
			#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun) || defined(DOXYGEN)
			private:
				/**
				 * \~russian
				 * @brief Метод обработки принятого сообщения SCTP от клиента
				 *
				 * @details Сообщение ассоциации SOCK_SEQPACKET разбирает базовый сервер потоком
				 *          приложения, а на SCTP SOCK_STREAM данные ведёт обработчик чтения,
				 *          поэтому дублирующий отклик сообщения не обрабатывается.
				 *
				 * @param cid  идентификатор клиента
				 * @param data данные принятого сообщения
				 * @param size размер данных принятого сообщения
				 * @param info метаданные принятого сообщения SCTP
				 * @param ctx  промежуточный контекст для передачи в функцию обратного вызова
				 *
				 * \~english
				 * @brief Method processing a received SCTP message from a client
				 *
				 * @details The SOCK_SEQPACKET association message is parsed by the base server as an
				 *          application stream, while on SCTP SOCK_STREAM the read handler drives the data,
				 *          so the duplicate message response is not processed.
				 *
				 * @param cid  client identifier
				 * @param data received message data
				 * @param size received message data size
				 * @param info metadata of the received SCTP message
				 * @param ctx  intermediate context for passing into the callback function
				 *
				 * \~
				 */
				void message(const event::id_t cid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t & info, void * ctx) noexcept;
			#endif
			private:
				/**
				 * \~russian
				 * @brief Метод выдачи данных туннеля клиенту
				 *
				 * @param eid       идентификатор пира
				 * @param peer      параметры пира
				 * @param buffer    буфер данных туннеля
				 * @param size      размер данных туннеля
				 * @param endStream признак завершения потока
				 * @param sid       идентификатор потока, ноль для активного потока
				 * @return          результат отправки данных
				 *
				 * \~english
				 * @brief Method sending tunnel data to the client
				 *
				 * @param eid       peer identifier
				 * @param peer      peer parameters
				 * @param buffer    tunnel data buffer
				 * @param size      tunnel data size
				 * @param endStream stream completion flag
				 * @param sid       stream identifier, zero for the active stream
				 * @return          data sending result
				 *
				 * \~
				 */
				bool sendData(const event::id_t eid, peer_t & peer, const uint8_t * buffer, const size_t size, const bool endStream, const uint32_t sid = 0) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обслуживания отложенных состояний потоков
				 *
				 * \~english
				 * @brief Method servicing deferred stream states
				 *
				 * \~
				 */
				void sweepStreams() noexcept;
				/**
				 * \~russian
				 * @brief Метод удаления состояния пира и связанных соединений
				 *
				 * @param eid идентификатор пира
				 *
				 * \~english
				 * @brief Method removing the peer state and related connections
				 *
				 * @param eid peer identifier
				 *
				 * \~
				 */
				void dropPeer(const event::id_t eid) noexcept;
				/**
				 * \~russian
				 * @brief Метод проверки признака отложенного закрытия потока
				 *
				 * @param peer параметры пира
				 * @param sid  идентификатор потока, ноль для активного потока
				 * @return     признак отложенного закрытия потока
				 *
				 * \~english
				 * @brief Method checking the deferred closure flag of a stream
				 *
				 * @param peer peer parameters
				 * @param sid  stream identifier, zero for the active stream
				 * @return     deferred closure flag of the stream
				 *
				 * \~
				 */
				bool streamRetired(const peer_t & peer, const uint32_t sid) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод запуска прослушивания основного слушателя фасада
				 *
				 * @details Слушатель ассоциаций SCTP SOCK_SEQPACKET поднимает бюджет потоков
				 *          под нумерацию потоков HTTP/3.
				 *
				 * @param max максимальное количество ожидающих подключений
				 * @return    результат запуска прослушивания
				 *
				 * \~english
				 * @brief Method starting the listening of the main listener of the facade
				 *
				 * @details A listener of SCTP SOCK_SEQPACKET associations raises the stream budget
				 *          for the numbering of the HTTP/3 streams.
				 *
				 * @param max maximum number of the pending connections
				 * @return    listening start result
				 *
				 * \~
				 */
				bool listen(const uint16_t max) noexcept;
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
				 * @brief Метод обработки событий записи данных клиентом
				 *
				 * @param eid  идентификатор клиента
				 * @param size размер данных для записи
				 * @param ctx  промежуточный контекст для передачи в функцию обратного вызова
				 *
				 * \~english
				 * @brief Method of the processing of the events of the writing of the data by the client
				 *
				 * @param eid  client identifier
				 * @param size size of the data to write
				 * @param ctx  intermediate context for passing into the callback function
				 *
				 * \~
				 */
				void write(const event::id_t eid, const size_t size, void * ctx) noexcept;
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
				void callback(const callback_t & callback) noexcept;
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
				 * @brief Метод установки транспорта исходящих соединений
				 *
				 * @details Транспорт сохраняется ровно таким, каким его задало приложение:
				 *          библиотека тип сокета и протокол не подменяет. По умолчанию
				 *          исходящие соединения к целевым узлам открываются потоковым
				 *          транспортом TCP.
				 *
				 * @param type     тип сокета транспорта исходящих соединений
				 * @param protocol протокол транспорта исходящих соединений
				 *
				 * \~english
				 * @brief Method setting the transport of the outgoing connections
				 *
				 * @details The transport is stored exactly as the application set it:
				 *          the library does not replace the socket type and the protocol.
				 *          By default the outgoing connections to the target nodes are opened
				 *          by the stream transport TCP.
				 *
				 * @param type     socket type of the transport of the outgoing connections
				 * @param protocol protocol of the transport of the outgoing connections
				 *
				 * \~
				 */
				void targetTransport(const event::type_t type = event::type_t::STREAM, const event::protocol_t protocol = event::protocol_t::TCP) noexcept;
			public:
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
				void mode(const proto::http::auth_t::mode_t mode) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки пользовательской страницы ошибки
				 *
				 * \~english
				 * @brief Method setting a custom error page
				 *
				 * \~
				 */
				void errorPage(const uint16_t code, const string & body) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки лимитов безопасности парсеров
				 *
				 * @param limits лимиты безопасности парсеров
				 *
				 * \~english
				 * @brief Method setting parser security limits
				 *
				 * @param limits parser security limits
				 *
				 * \~
				 */
				void limits(const proto::http::parser_http_t::limits_t & limits) noexcept;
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
			public:
				/**
				 * \~russian
				 * @brief Метод установки цепочки вышестоящих прокси
				 *
				 * @details Звенья проходятся в порядке перечисления, каждое звено
				 *          несёт собственные тип и учётные данные; пустая цепочка
				 *          либо цепочка с первым звеном NONE возвращает прямые соединения.
				 *          Учётные данные первого звена дублируют upstreamUser() при
				 *          его вызове после установки цепочки.
				 *
				 * @param hops звенья цепочки в порядке прохождения
				 * @return     результат установки
				 *
				 * \~english
				 * @brief Method setting the upstream proxy chain
				 *
				 * @details The hops are traversed in the listed order, each hop carries
				 *          its own type and credentials; an empty chain or a chain with
				 *          the first hop NONE restores the direct connections.
				 *
				 * @param hops chain hops in the order of traversal
				 * @return     setting result
				 *
				 * \~
				 */
				bool upstream(const vector <upstream_t> & hops) noexcept;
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
				bool upstream(const upstream_type_t type, string_view host, const uint16_t port) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод записи структурированного события журнала
				 *
				 * \~english
				 * @brief Method writing a structured journal event
				 *
				 * \~
				 */
				void journal(const string & event, const event::id_t eid, const string & message) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки схемы авторизации клиентов на прокси
				 *
				 * @param type схема авторизации (NONE — открытый прокси)
				 * @param hash хеш-функция схем Digest/HMAC (по умолчанию MD5)
				 *
				 * \~english
				 * @brief Method setting the scheme of the authorization of clients on the proxy
				 *
				 * @param type authorization scheme (NONE — open proxy)
				 * @param hash hash function of the schemes Digest/HMAC (MD5 by default)
				 *
				 * \~
				 */
				void scheme(const proto::http::auth_t::type_t type, const proto::http::auth_t::hash_t hash = proto::http::auth_t::hash_t::MD5) noexcept;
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
				/**
				 * \~russian
				 * @brief Метод установки функции структурированного журнала
				 *
				 * \~english
				 * @brief Method setting the structured journal callback
				 *
				 * \~
				 */
				void callbackJournal(function <void (const string &, const event::id_t, const string &)> callback) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки функции проверки доступа к целевому узлу
				 *
				 * \~english
				 * @brief Method setting the access check function for the target node
				 *
				 * \~
				 */
				void callbackACL(function <bool (const event::id_t, const string &, const uint16_t, const string &)> callback) noexcept;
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
				 * @brief Конструктор по умолчанию класса Пространство имён сервера
				 *
				 * \~english
				 * @brief Constructor by default
				 *
				 * \~
				 */
				explicit HttpProxy() noexcept;
				/**
				 * \~russian
				 * @brief Конструктор класса Пространство имён сервера с заданными параметрами
				 *
				 * @param dns объект DNS-резолвера
				 *
				 * \~english
				 * @brief Constructor with the specified parameters
				 *
				 * @param dns DNS resolver object
				 *
				 * \~
				 */
				explicit HttpProxy(unit::dns_t * dns) noexcept;
				/**
				 * \~russian
				 * @brief Конструктор класса Пространство имён сервера с заданными параметрами
				 *
				 * @param cts идентификатор шаблона контекста безопасности
				 *
				 * \~english
				 * @brief Constructor with the specified parameters
				 *
				 * @param cts security context template identifier
				 *
				 * \~
				 */
				explicit HttpProxy(const tls::coder::id_t cts) noexcept;
				/**
				 * \~russian
				 * @brief Конструктор класса Пространство имён сервера с заданными параметрами
				 *
				 * @param cts идентификатор шаблона контекста безопасности
				 * @param dns объект DNS-резолвера
				 *
				 * \~english
				 * @brief Constructor with the specified parameters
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
				 * @brief Деструктор класса Пространство имён сервера
				 *
				 * \~english
				 * @brief Destructor of the class
				 *
				 * \~
				 */
				~HttpProxy() noexcept;
		} http_proxy_t;
	};
};

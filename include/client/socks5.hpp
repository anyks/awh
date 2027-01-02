/**
 * @file socks5.hpp
 * @date 2026-05-26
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
 * @brief Заголовочный файл клиента SOCKS5-прокси — публичный API класса client::Socks5,
 *        выполняющего согласование методов авторизации, установку туннеля через прокси-сервер (CONNECT, BIND,
 *        UDP ASSOCIATE) и проксирование прикладного трафика поверх базового клиента
 *
 * \~english
 * @brief Header file of the SOCKS5 proxy client — the public API of the client::Socks5 class
 *        performing the negotiation of authorization methods, the establishment of a tunnel through a proxy server (CONNECT, BIND,
 *        UDP ASSOCIATE) and the proxying of application traffic on top of the base client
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

/**
 * Подключаем заголовочные файлы проекта
 */
#include "client.hpp"
#include "../proto/socks5/client.hpp"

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
	 * @brief Пространство имён клиента
	 *
	 * \~english
	 * @brief Client namespace
	 *
	 * \~
	 */
	namespace client {
		/**
		 * \~russian
		 * @brief Класс клиента SOCKS5-прокси
		 *
		 * \~english
		 * @brief SOCKS5 proxy client class
		 *
		 * \~
		 */
		typedef class __AWH_SHARED_EXPORT__ Socks5 : public client_t {
			private:
				/**
				 * \~russian
				 * @brief Структура конечной точки клиента, работающего через прокси
				 *
				 * \~english
				 * @brief Structure of the endpoint of a client working through a proxy
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Endpoint {
					/**
					 * \~russian
					 * @brief Идентификатор события UDP-клиента
					 *
					 * \~english
					 * @brief Identifier of the UDP client event
					 *
					 * \~
					 */
					struct {
						// Идентификатор события клиента
						event::id_t eid = 0;
						// Признак незаданного исходящего адреса UDP-клиента (все нули)
						bool wildcard = false;
						// Объект контекста заголовка UDP пакета
						proto::socks5_t::udp_head_t ctx{};
					} udp;
					// Атрибуты сети для конечной точки
					unique_ptr <net::attr_t> attr;
					/**
					 * \~russian
					 * @brief Конструктор структуры конечной точки клиента, работающего через прокси
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit Endpoint() noexcept;
				} endpoint_t;
			private:
				// Конечная точка клиента, работающего через прокси
				endpoint_t _endpoint;
			private:
				// Контекст для хранения параметров сообщений
				proto::socks5_t::ctx_t _ctx;
				// Объект для работы с протоколом SOCKS5
				proto::socks5::client_t _socks5;
			private:
				// Тип сокета соединения с целевым узлом
				event::type_t _targetType;
				// Протокол транспорта соединения с целевым узлом
				event::protocol_t _targetProtocol;
			private:
				// Накопитель записей потоков туннеля
				string _frames;
			private:
				// Буфер накопления входящих SOCKS5-кадров по TCP
				vector <uint8_t> _rx;
			private:
				/**
				 * \~russian
				 * @brief Метод проверки туннеля, несущего записи потоков
				 *
				 * @details Туннель несёт записи потоков, когда транспорт соединения
				 *          с целевым узлом мультиплексирует потоки: это соединение QUIC
				 *          либо ассоциация SCTP SOCK_SEQPACKET.
				 *
				 * @return признак туннеля, несущего записи потоков
				 *
				 * \~english
				 * @brief Method checking the tunnel carrying the stream records
				 *
				 * @details The tunnel carries the stream records when the transport of the connection
				 *          with the target node multiplexes the streams: it is a QUIC connection
				 *          or an SCTP SOCK_SEQPACKET association.
				 *
				 * @return flag of the tunnel carrying the stream records
				 *
				 * \~
				 */
				bool streamTunnel() const noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод разбора записей потоков туннеля
				 *
				 * @details Принятые октеты туннеля разбираются на записи потоков,
				 *          каждая из которых выдаётся прикладному обмену откликом `stream`.
				 *
				 * @param buffer буфер октетов туннеля
				 * @param size   размер октетов туннеля
				 *
				 * \~english
				 * @brief Method parsing the stream records of the tunnel
				 *
				 * @details The received octets of the tunnel are parsed into the stream records,
				 *          each of which is given to the application exchange by the `stream` callback.
				 *
				 * @param buffer buffer of the octets of the tunnel
				 * @param size   size of the octets of the tunnel
				 *
				 * \~
				 */
				void records(const uint8_t * buffer, const size_t size) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод изменения статуса клиента
				 *
				 * @param index  индекс очереди запускаемого события
				 * @param status новый статус клиента
				 *
				 * \~english
				 * @brief Client status change method
				 *
				 * @param index  index of the queue of the event being started
				 * @param status new client status
				 *
				 * \~
				 */
				void status(const uint8_t index, const event::status_t status) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки событий подключения клиента к удалённому серверу
				 *
				 * @param eid идентификатор клиента
				 * @param ok  результат подключения
				 *
				 * \~english
				 * @brief Method processing the events of the client connecting to a remote server
				 *
				 * @param eid client identifier
				 * @param ok  connection result
				 *
				 * \~
				 */
				void connect(const event::id_t eid, const bool ok) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод обработки событий записи данных клиентом
				 *
				 * @param      идентификатор клиента
				 * @param size размер данных для записи
				 *
				 * \~english
				 * @brief Method processing the events of data being written by the client
				 *
				 * @param      client identifier
				 * @param size size of the data to write
				 *
				 * \~
				 */
				void write(const event::id_t, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки событий изменения состояния клиента
				 *
				 * @param eid    идентификатор клиента
				 * @param status новый статус клиента
				 *
				 * \~english
				 * @brief Method processing the events of the client state changing
				 *
				 * @param eid    client identifier
				 * @param status new client status
				 *
				 * \~
				 */
				void state(const event::id_t eid, const event::status_t status) noexcept;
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
				void read(const event::id_t eid, const uint8_t * buffer, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод разбора октетов обмена с прокси-сервером
				 *
				 * @param eid    идентификатор клиента
				 * @param buffer буфер данных клиента
				 * @param size   размер данных клиента
				 *
				 * \~english
				 * @brief Method parsing the octets of the exchange with the proxy server
				 *
				 * @param eid    client identifier
				 * @param buffer client data buffer
				 * @param size   client data size
				 *
				 * \~
				 */
				void parse(const event::id_t eid, const uint8_t * buffer, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки октетов прокси-серверу
				 *
				 * @details Потоковый транспорт принимает октеты как есть, а ассоциация SCTP
				 *          SOCK_SEQPACKET — записью потока сессии
				 *
				 * @param eid    идентификатор события клиента
				 * @param buffer буфер отправляемых данных
				 * @param size   размер отправляемых данных
				 * @return       количество принятых к отправке октетов
				 *
				 * \~english
				 * @brief Method sending octets to the proxy server
				 *
				 * @details A stream transport accepts the octets as they are, and an SCTP
				 *          SOCK_SEQPACKET association — by a record of the session stream
				 *
				 * @param eid    client event identifier
				 * @param buffer buffer of the sent data
				 * @param size   size of the sent data
				 * @return       number of the octets accepted for the sending
				 *
				 * \~
				 */
				size_t sendProxy(const event::id_t eid, const void * buffer, const size_t size) noexcept;
			/**
			 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
			 */
			#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun) || defined(DOXYGEN)
			private:
				/**
				 * \~russian
				 * @brief Метод обработки принятого сообщения SCTP
				 *
				 * @details Обмен с прокси-сервером ведёт сам фасад, поэтому запись потока
				 *          ассоциации разбирается без транспортного слоя TLS базового клиента.
				 *
				 * @param eid  идентификатор события клиента
				 * @param data данные принятого сообщения
				 * @param size размер данных принятого сообщения
				 * @param info метаданные принятого сообщения SCTP
				 *
				 * \~english
				 * @brief Method processing a received SCTP message
				 *
				 * @details The exchange with the proxy server is driven by the facade itself,
				 *          therefore a record of the association stream is parsed without.
				 *          the transport TLS layer of the base client
				 *
				 * @param eid  client event identifier
				 * @param data received message data
				 * @param size received message data size
				 * @param info metadata of the received SCTP message
				 *
				 * \~
				 */
				void message(const event::id_t eid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t & info) noexcept;
			#endif
			private:
				/**
				 * \~russian
				 * @brief Метод разрешения доменного имени удалённого хоста в сетевой адрес
				 *
				 * @param        идентификатор DNS-запроса
				 * @param family семейство адресов (IPv4/IPv6)
				 * @param domain доменное имя для разрешения
				 * @param addr   указатель на структуру для хранения результата разрешения
				 *
				 * \~english
				 * @brief Method resolving the domain name of a remote host into a network address
				 *
				 * @param        DNS request identifier
				 * @param family address family (IPv4/IPv6)
				 * @param domain domain name to resolve
				 * @param addr   pointer to the structure for storing the resolution result
				 *
				 * \~
				 */
				void resolve(const unit::dns_t::id_t, const event::family_t family, const string & domain, const net::addr_t * addr) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод получения состояния TLS
				 *
				 * @param       идентификатор TLS
				 * @param state состояние TLS
				 *
				 * \~english
				 * @brief TLS state obtaining method
				 *
				 * @param       TLS identifier
				 * @param state TLS state
				 *
				 * \~
				 */
				void stateTLS(const tls::coder::id_t, const tls::coder::state_t state) noexcept;
				/**
				 * \~russian
				 * @brief Метод получения событий шифрования/дешифрования данных TLS
				 *
				 * @param        идентификатор TLS
				 * @param event  тип события TLS
				 * @param buffer буфер данных для события шифрования/дешифрования TLS
				 * @param size   размер данных для события шифрования/дешифрования TLS
				 *
				 * \~english
				 * @brief Method obtaining the events of TLS data encryption/decryption
				 *
				 * @param        TLS identifier
				 * @param event  TLS event type
				 * @param buffer data buffer for the TLS encryption/decryption event
				 * @param size   data size for the TLS encryption/decryption event
				 *
				 * \~
				 */
				void processTLS(const tls::coder::id_t, const tls::coder::event_t event, const uint8_t * buffer, const size_t size) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод приостановки работы клиента
				 *
				 * @return результат выполнения приостановки работы
				 *
				 * \~english
				 * @brief Client operation suspension method
				 *
				 * @return result of performing the operation suspension
				 *
				 * \~
				 */
				bool pause() noexcept;
				/**
				 * \~russian
				 * @brief Метод возобновления работы клиента
				 *
				 * @return результат выполнения возобновления работы
				 *
				 * \~english
				 * @brief Client operation resumption method
				 *
				 * @return result of performing the operation resumption
				 *
				 * \~
				 */
				bool resume() noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод мультиподключения клиентов к удалённым хостам (заглушка для клиента SOCKS5)
				 *
				 * @return результат выполнения подключения
				 *
				 * \~english
				 * @brief Method of multi-connecting clients to remote hosts (a stub for the SOCKS5 client)
				 *
				 * @return result of performing the connection
				 *
				 * \~
				 */
				bool connect() noexcept;
				/**
				 * \~russian
				 * @brief Метод отключения клиента от удалённого сервера (заглушка для клиента SOCKS5)
				 *
				 * @return результат выполнения отключения
				 *
				 * \~english
				 * @brief Method disconnecting the client from a remote server (a stub for the SOCKS5 client)
				 *
				 * @return result of performing the disconnection
				 *
				 * \~
				 */
				bool disconnect() noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения данных от сервера
				 *
				 * @return результат получения данных
				 *
				 * \~english
				 * @brief Method of receiving data from the server
				 *
				 * @return data receiving result
				 *
				 * \~
				 */
				bool recv() noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки данных серверу
				 *
				 * @param buffer буфер данных для отправки
				 * @param size   размер данных для отправки
				 * @return       количество байт данных, отправленных серверу
				 *
				 * \~english
				 * @brief Method of sending data to the server
				 *
				 * @param buffer data buffer to send
				 * @param size   size of the data to send
				 * @return       number of data bytes sent to the server
				 *
				 * \~
				 */
				size_t send(const void * buffer, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки данных целевому узлу потоком сессии
				 *
				 * @details В туннеле, несущем записи потоков, данные уходят записью с номером
				 *          потока и признаком завершения. В остальных случаях октеты уходят
				 *          единственным потоком соединения
				 *
				 * @param sid    номер потока сессии
				 * @param buffer буфер данных для отправки
				 * @param size   размер данных для отправки
				 * @param fin    признак завершения потока
				 * @return       количество байт данных, принятых к отправке
				 *
				 * \~english
				 * @brief Method of sending the data to the target node by the session stream
				 *
				 * @details In the tunnel carrying the stream records the data goes by a record with the number
				 *          of the stream and the sign of the completion. In the other cases the octets go
				 *          by the only stream of the connection
				 *
				 * @param sid    number of the session stream
				 * @param buffer data buffer for sending
				 * @param size   size of the data for sending
				 * @param fin    stream completion flag
				 * @return       number of the data bytes accepted for sending
				 *
				 * \~
				 */
				size_t send(const uint64_t sid, const void * buffer, const size_t size, const bool fin = false) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод объединения данных между клиентом и другим событием (заглушка для клиента SOCKS5)
				 *
				 * @return результат выполнения объединения
				 *
				 * \~english
				 * @brief Method of splicing data between the client and another event (a stub for the SOCKS5 client)
				 *
				 * @return result of performing the splicing
				 *
				 * \~
				 */
				bool splice(const event::id_t, const event::direct_t) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки пропускной способности клиента
				 *
				 * @param limiting  режим ограничения пропускной способности клиента (egress или ingress)
				 * @param bandwidth пропускная способность клиента для установки (например, "65536bps", "1280kbps", "100Mbps", "1Gbps", "10Gbps" или "auto")
				 * @return          результат выполнения установки
				 *
				 * \~english
				 * @brief Client bandwidth setting method
				 *
				 * @param limiting  client bandwidth limiting mode (egress or ingress)
				 * @param bandwidth client bandwidth to set (for example, "65536bps", "1280kbps", "100Mbps", "1Gbps", "10Gbps" or "auto")
				 * @return          result of performing the setting
				 *
				 * \~
				 */
				bool bandwidth(const event::limiting_t limiting, string_view bandwidth) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод активации/деактивации мультикаст группы (заглушка для клиента SOCKS5)
				 *
				 * @return результат выполнения установки
				 *
				 * \~english
				 * @brief Method of activating/deactivating a multicast group (a stub for the SOCKS5 client)
				 *
				 * @return result of performing the setting
				 *
				 * \~
				 */
				bool membership(const event::mode_t, string_view, string_view, const uint16_t) noexcept;
				/**
				 * \~russian
				 * @brief Метод активации/деактивации мультикаст группы (заглушка для клиента SOCKS5)
				 *
				 * @return результат выполнения установки
				 *
				 * \~english
				 * @brief Method of activating/deactivating a multicast group (a stub for the SOCKS5 client)
				 *
				 * @return result of performing the setting
				 *
				 * \~
				 */
				bool membership(const event::mode_t, const net::addr_t *, const net::addr_t *, const uint16_t) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки параметров авторизации
				 *
				 * @param username имя пользователя для авторизации на сервере
				 * @param password пароль пользователя для авторизации на сервере
				 *
				 * \~english
				 * @brief Authorization parameters setting method
				 *
				 * @param username user name for authorization on the server
				 * @param password user password for authorization on the server
				 *
				 * \~
				 */
				void setUser(const string & username, const string & password) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки транспорта соединения с целевым узлом
				 *
				 * @details Транспорт с мультиплексированием потоков (соединение QUIC либо
				 *          ассоциация SCTP SOCK_SEQPACKET) переводит туннель в режим записей:
				 *          приём отдаётся откликом `stream`, отправка ведётся по номеру потока.
				 *
				 * @param type     тип сокета соединения с целевым узлом
				 * @param protocol протокол транспорта соединения с целевым узлом
				 *
				 * \~english
				 * @brief Method setting the transport of the connection with the target node
				 *
				 * @details A transport with the multiplexing of the streams (a QUIC connection or
				 *          an SCTP SOCK_SEQPACKET association) switches the tunnel into the records mode:
				 *          the reception is given by the `stream` callback, the sending is done by the stream number.
				 *
				 * @param type     socket type of the connection with the target node
				 * @param protocol transport protocol of the connection with the target node
				 *
				 * \~
				 */
				void targetTransport(const event::type_t type = event::type_t::STREAM, const event::protocol_t protocol = event::protocol_t::TCP) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки исходящего адреса для UDP-клиента
				 *
				 * @param addr исходящий адрес для UDP-клиента
				 * @return 	   результат выполнения установки исходящего адреса для UDP-клиента
				 *
				 * \~english
				 * @brief Method of setting the outgoing address for the UDP client
				 *
				 * @param addr outgoing address for the UDP client
				 * @return     result of performing the setting of the outgoing address for the UDP client
				 *
				 * \~
				 */
				bool udp(const net::attr_net_t * addr) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки исходящего адреса для UDP-клиента
				 *
				 * @param addr исходящий адрес для UDP-клиента
				 * @param port исходящий порт для UDP-клиента
				 * @return     результат выполнения установки исходящего адреса для UDP-клиента
				 *
				 * \~english
				 * @brief Method of setting the outgoing address for the UDP client
				 *
				 * @param addr outgoing address for the UDP client
				 * @param port outgoing port for the UDP client
				 * @return     result of performing the setting of the outgoing address for the UDP client
				 *
				 * \~
				 */
				bool udp(string_view addr, const uint16_t port = 0) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки конечной точки клиента
				 *
				 * @param attr параметры подключения для установки конечной точки
				 * @return     результат выполнения установки конечной точки
				 *
				 * \~english
				 * @brief Client endpoint setting method
				 *
				 * @param attr connection parameters for setting the endpoint
				 * @return     result of performing the endpoint setting
				 *
				 * \~
				 */
				bool endpoint(const net::attr_t * attr) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки конечной точки клиента
				 *
				 * @param addr адрес хоста для установки
				 * @param port порт хоста для установки
				 * @return     результат выполнения установки конечной точки
				 *
				 * \~english
				 * @brief Client endpoint setting method
				 *
				 * @param addr host address to set
				 * @param port host port to set
				 * @return     result of performing the endpoint setting
				 *
				 * \~
				 */
				bool endpoint(string_view addr, const uint16_t port) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Конструктор копирования (запрещён)
				 *
				 * \~english
				 * @brief Copy constructor (forbidden)
				 *
				 * \~
				 */
				Socks5(const Socks5 &) = delete;
				/**
				 * \~russian
				 * @brief Оператор копирования (запрещён)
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
				Socks5 & operator = (const Socks5 &) = delete;
			public:
				/**
				 * \~russian
				 * @brief Конструктор по умолчанию класса Пространство имён клиента
				 *
				 * \~english
				 * @brief Constructor by default
				 *
				 * \~
				 */
				explicit Socks5() noexcept;
				/**
				 * \~russian
				 * @brief Конструктор класса Пространство имён клиента с заданными параметрами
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
				explicit Socks5(unit::dns_t * dns) noexcept;
				/**
				 * \~russian
				 * @brief Конструктор класса Пространство имён клиента с заданными параметрами
				 *
				 * @param ctl идентификатор контекста безопасности
				 *
				 * \~english
				 * @brief Constructor with the specified parameters
				 *
				 * @param ctl security context identifier
				 *
				 * \~
				 */
				explicit Socks5(const tls::coder::id_t ctl) noexcept;
				/**
				 * \~russian
				 * @brief Конструктор класса Пространство имён клиента с заданными параметрами
				 *
				 * @param ctl идентификатор контекста безопасности
				 * @param dns объект DNS-резолвера
				 *
				 * \~english
				 * @brief Constructor with the specified parameters
				 *
				 * @param ctl security context identifier
				 * @param dns DNS resolver object
				 *
				 * \~
				 */
				explicit Socks5(const tls::coder::id_t ctl, unit::dns_t * dns) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Деструктор класса Пространство имён клиента
				 *
				 * \~english
				 * @brief Destructor of the class
				 *
				 * \~
				 */
				~Socks5() noexcept;
		} socks5_t;
	};
};

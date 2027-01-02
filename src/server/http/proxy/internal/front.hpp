/**
 * @file front.hpp
 * @date 2026-12-01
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
 * @brief Протокольные фронты мультиплексированных соединений HTTP-прокси
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Защита от повторного включения заголовка
 */
#pragma once

/**
 * Подключаем заголовочные файлы проекта
 */
#include "chain.hpp"
#include "../../../../../include/server/http/proxy.hpp"
#include "../../../../../include/proto/http/parser/http2/http.hpp"
#include "../../../../../include/proto/http/parser/http3/http.hpp"

/**
 * Объявляем классы протокольных фронтов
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
		 * @brief Класс базового протокольного фронта мультиплексированного соединения
		 *
		 * @details Хранит общее для HTTP/2 и HTTP/3 состояние соединения: карту потоков
		 *          по внутреннему идентификатору, активный поток и отложенные состояния.
		 *
		 * \~english
		 * @brief Class of the base protocol front-end for a multiplexed connection
		 *
		 * @details Stores the connection state common for HTTP/2 and HTTP/3: the stream map
		 *          keyed by the internal identifier, the active stream and deferred states.
		 *
		 * \~
		 */
		typedef class http_proxy_t::Front {
			protected:
				// Признак активного обмена по протоколу фронта
				bool _active;
				// Признак ошибки отправки исходящих кадров
				bool _failed;
			protected:
				// Идентификатор активного потока
				uint32_t _sid;
				// Следующий внутренний идентификатор потока
				uint32_t _nsid;
			protected:
				// Идентификатор события соединения
				event::id_t _eid;
			protected:
				// Фасад прокси-сервера, которому принадлежит соединение
				http_proxy_t & _server;
			protected:
				// Состояния потоков, ожидающие безопасного разрушения
				vector <peer_t::stream_t> _retired;
				// Состояния потоков по внутренним идентификаторам
				unordered_map <uint32_t, peer_t::stream_t> _streams;
			protected:
				/**
				 * \~russian
				 * @brief Метод поиска состояния потока
				 *
				 * @param sid идентификатор потока, ноль для активного потока
				 * @return    состояние потока либо nullptr
				 *
				 * \~english
				 * @brief Method looking up the stream state
				 *
				 * @param sid stream identifier, zero for the active stream
				 * @return    stream state or nullptr
				 *
				 * \~
				 */
				peer_t::stream_t * state(const uint32_t sid) noexcept;
				/**
				 * \~russian
				 * @brief Метод поиска состояния потока
				 *
				 * @param sid идентификатор потока, ноль для активного потока
				 * @return    состояние потока либо nullptr
				 *
				 * \~english
				 * @brief Method looking up the stream state
				 *
				 * @param sid stream identifier, zero for the active stream
				 * @return    stream state or nullptr
				 *
				 * \~
				 */
				const peer_t::stream_t * state(const uint32_t sid) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод освобождения ресурсов всех потоков соединения
				 *
				 * \~english
				 * @brief Method releasing the resources of all connection streams
				 *
				 * \~
				 */
				void close() noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод обслуживания отложенных состояний потоков
				 *
				 * \~english
				 * @brief Method servicing deferred stream states
				 *
				 * \~
				 */
				void sweep() noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения признака активного обмена
				 *
				 * @return признак активного обмена
				 *
				 * \~english
				 * @brief Method obtaining the active exchange flag
				 *
				 * @return active exchange flag
				 *
				 * \~
				 */
				bool active() const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения числа обслуживаемых потоков
				 *
				 * @return число обслуживаемых потоков
				 *
				 * \~english
				 * @brief Method obtaining the number of served streams
				 *
				 * @return number of served streams
				 *
				 * \~
				 */
				size_t size() const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения идентификатора активного потока
				 *
				 * @return идентификатор активного потока
				 *
				 * \~english
				 * @brief Method obtaining the active stream identifier
				 *
				 * @return active stream identifier
				 *
				 * \~
				 */
				uint32_t sid() const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод отложенного закрытия потока
				 *
				 * @param sid идентификатор потока
				 *
				 * \~english
				 * @brief Method deferring the closure of a stream
				 *
				 * @param sid stream identifier
				 *
				 * \~
				 */
				void retire(const uint32_t sid) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод проверки признака отложенного закрытия потока
				 *
				 * @param sid идентификатор потока, ноль для активного потока
				 * @return    признак отложенного закрытия потока
				 *
				 * \~english
				 * @brief Method checking the deferred closure flag of a stream
				 *
				 * @param sid stream identifier, zero for the active stream
				 * @return    deferred closure flag of the stream
				 *
				 * \~
				 */
				bool retired(const uint32_t sid = 0) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод выбора состояния запроса потока
				 *
				 * @param sid идентификатор потока, ноль для активного потока
				 * @return    состояние запроса либо nullptr
				 *
				 * \~english
				 * @brief Method selecting the request state of a stream
				 *
				 * @param sid stream identifier, zero for the active stream
				 * @return    request state or nullptr
				 *
				 * \~
				 */
				request_t * request(const uint32_t sid = 0) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод дочистки неотправленного хвоста исходящих кадров
				 *
				 * \~english
				 * @brief Method draining the unsent tail of outgoing frames
				 *
				 * \~
				 */
				virtual void drain() noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки готовности потока принимать данные
				 *
				 * @param sid идентификатор потока транспорта
				 *
				 * \~english
				 * @brief Method processing the ready state of a stream
				 *
				 * @param sid transport stream identifier
				 *
				 * \~
				 */
				virtual void writable(const uint64_t sid) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки датаграммы приложения
				 *
				 * @param data данные датаграммы
				 *
				 * \~english
				 * @brief Method processing an application datagram
				 *
				 * @param data datagram data
				 *
				 * \~
				 */
				virtual void message(const string & data) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки истечения таймаута соединения
				 *
				 * @param action тип действия истёкшего таймаута
				 * @return       признак завершения соединения
				 *
				 * \~english
				 * @brief Method processing the connection timeout expiration
				 *
				 * @param action expired timeout action type
				 * @return       connection termination flag
				 *
				 * \~
				 */
				virtual bool timeout(const event::action_t action) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод выдачи заголовков потокового ответа кадрами
				 *
				 * @param peer параметры пира
				 * @param sid  идентификатор потока, ноль для активного потока
				 * @return     результат выдачи заголовков
				 *
				 * \~english
				 * @brief Method sending the headers of a streaming answer by frames
				 *
				 * @param peer peer parameters
				 * @param sid  stream identifier, zero for the active stream
				 * @return     header sending result
				 *
				 * \~
				 */
				virtual bool streamHead(peer_t & peer, const uint32_t sid = 0) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод обработки собранных данных потока
				 *
				 * @param sid  идентификатор потока транспорта
				 * @param data данные потока
				 * @param fin  признак завершения потока
				 *
				 * \~english
				 * @brief Method processing assembled stream data
				 *
				 * @param sid  transport stream identifier
				 * @param data stream data
				 * @param fin  stream completion flag
				 *
				 * \~
				 */
				virtual void stream(const uint64_t sid, const string & data, const bool fin) noexcept;
				/**
				 * \~russian
				 * @brief Метод маршрутизации полезной нагрузки UDP
				 *
				 * @param sid    идентификатор потока
				 * @param buffer буфер полезной нагрузки
				 * @param size   размер полезной нагрузки
				 * @return       признак обслуживания полезной нагрузки фронтом
				 *
				 * \~english
				 * @brief Method routing a UDP payload
				 *
				 * @param sid    stream identifier
				 * @param buffer payload buffer
				 * @param size   payload size
				 * @return       payload processing flag of the front
				 *
				 * \~
				 */
				virtual bool datagram(const uint32_t sid, const void * buffer, const size_t size) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод сброса потока
				 *
				 * @param sid идентификатор потока
				 * @return    признак обслуживания сброса фронтом
				 *
				 * \~english
				 * @brief Method resetting a stream
				 *
				 * @param sid stream identifier
				 * @return    reset processing flag of the front
				 *
				 * \~
				 */
				virtual bool reset(const uint32_t sid) noexcept = 0;
				/**
				 * \~russian
				 * @brief Метод выдачи накопленных данных потока
				 *
				 * @param sid идентификатор потока
				 * @return    результат выдачи данных
				 *
				 * \~english
				 * @brief Method sending queued stream data
				 *
				 * @param sid stream identifier
				 * @return    data sending result
				 *
				 * \~
				 */
				virtual bool flush(const uint32_t sid) noexcept = 0;
				/**
				 * \~russian
				 * @brief Метод передачи разобранного запроса в модуль HTTP/1.x
				 *
				 * @param peer параметры пира
				 * @param sid  идентификатор потока
				 * @return     результат постановки запроса на обслуживание
				 *
				 * \~english
				 * @brief Method passing a parsed request into the HTTP/1.x module
				 *
				 * @param peer peer parameters
				 * @param sid  stream identifier
				 * @return     request submission result
				 *
				 * \~
				 */
				virtual bool submit(peer_t & peer, const uint32_t sid) noexcept = 0;
			public:
				/**
				 * \~russian
				 * @brief Метод разбора входящих данных соединения
				 *
				 * @param peer   параметры пира
				 * @param buffer буфер входящих данных
				 * @param size   размер входящих данных
				 * @return       признак обработки данных фронтом
				 *
				 * \~english
				 * @brief Method parsing the incoming connection data
				 *
				 * @param peer   peer parameters
				 * @param buffer incoming data buffer
				 * @param size   incoming data size
				 * @return       data processing flag of the front
				 *
				 * \~
				 */
				virtual bool read(peer_t & peer, const uint8_t * buffer, const size_t size) noexcept = 0;
				/**
				 * \~russian
				 * @brief Метод выдачи собранного ответа кадрами
				 *
				 * @param peer     параметры пира
				 * @param dropPeer закрыть пира после отправки ответа об ошибке
				 * @param sid      идентификатор потока, ноль для активного потока
				 * @return         результат отправки ответа
				 *
				 * \~english
				 * @brief Method sending the assembled answer by frames
				 *
				 * @param peer     peer parameters
				 * @param dropPeer close the peer after the sending of an error answer
				 * @param sid      stream identifier, zero for the active stream
				 * @return         answer sending result
				 *
				 * \~
				 */
				virtual bool answer(peer_t & peer, const bool dropPeer, const uint32_t sid = 0) noexcept = 0;
			public:
				/**
				 * \~russian
				 * @brief Метод постановки данных потока в очередь кадров DATA
				 *
				 * @param buffer    буфер данных потока
				 * @param size      размер данных потока
				 * @param endStream признак завершения потока
				 * @param sid       идентификатор потока, ноль для активного потока
				 * @return          результат постановки данных в очередь
				 *
				 * \~english
				 * @brief Method queuing stream data for DATA frames
				 *
				 * @param buffer    stream data buffer
				 * @param size      stream data size
				 * @param endStream stream completion flag
				 * @param sid       stream identifier, zero for the active stream
				 * @return          data queueing result
				 *
				 * \~
				 */
				virtual bool queue(const uint8_t * buffer, const size_t size, const bool endStream, const uint32_t sid = 0) noexcept = 0;
				/**
				 * \~russian
				 * @brief Метод выдачи данных туннеля потоком
				 *
				 * @param buffer    буфер данных туннеля
				 * @param size      размер данных туннеля
				 * @param endStream признак завершения потока
				 * @param sid       идентификатор потока, ноль для активного потока
				 * @return          результат отправки данных
				 *
				 * \~english
				 * @brief Method sending tunnel data by a stream
				 *
				 * @param buffer    tunnel data buffer
				 * @param size      tunnel data size
				 * @param endStream stream completion flag
				 * @param sid       stream identifier, zero for the active stream
				 * @return          data sending result
				 *
				 * \~
				 */
				virtual bool data(const uint8_t * buffer, const size_t size, const bool endStream, const uint32_t sid = 0) noexcept = 0;
			public:
				/**
				 * \~russian
				 * @brief Конструктор класса сервера для работы с протоколом WebSocket
				 *
				 * @param server фасад прокси-сервера
				 * @param eid    идентификатор события соединения
				 *
				 * \~english
				 * @brief Constructor of the class WebSocket protocol server
				 *
				 * @param server proxy server facade
				 * @param eid    connection event identifier
				 *
				 * \~
				 */
				explicit Front(http_proxy_t & server, const event::id_t eid) noexcept;
				/**
				 * \~russian
				 * @brief Деструктор класса сервера для работы с протоколом WebSocket
				 *
				 * \~english
				 * @brief Destructor of the class WebSocket protocol server
				 *
				 * \~
				 */
				virtual ~Front() noexcept;
		} front_t;
		/**
		 * \~russian
		 * @brief Протокольный фронт соединения HTTP/2
		 *
		 * \~english
		 * @brief Protocol front of an HTTP/2 connection
		 *
		 * \~
		 */
		typedef class http_proxy_t::Http2 : public front_t {
			private:
				// Признак определения протокола подключившегося клиента
				bool _checked;
			private:
				// Буфер накопления преамбулы соединения HTTP/2
				string _preface;
			private:
				// Парсер сессии HTTP/2
				unique_ptr <proto::http::parser_http2_t> _parser;
			private:
				/**
				 * \~russian
				 * @brief Метод запуска парсера HTTP/2 и разбора первых кадров
				 *
				 * @param peer  параметры пира
				 * @param input накопленные октеты соединения
				 *
				 * \~english
				 * @brief Method starting the HTTP/2 parser and parsing the first frames
				 *
				 * @param peer  peer parameters
				 * @param input accumulated connection octets
				 *
				 * \~
				 */
				void start(peer_t & peer, const string & input) noexcept;
				/**
				 * \~russian
				 * @brief Метод передачи заголовков потокового запроса в модуль HTTP/1.x
				 *
				 * @param peer параметры пира
				 * @param sid  идентификатор потока
				 * @return     результат постановки заголовков запроса
				 *
				 * \~english
				 * @brief Method passing the headers of a streaming request into the HTTP/1.x module
				 *
				 * @param peer peer parameters
				 * @param sid  stream identifier
				 * @return     request header submission result
				 *
				 * \~
				 */
				bool submitHead(peer_t & peer, const uint32_t sid) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод разбора кадров HTTP/2
				 *
				 * @param buffer буфер входящих данных
				 * @param size   размер входящих данных
				 *
				 * \~english
				 * @brief Method parsing HTTP/2 frames
				 *
				 * @param buffer incoming data buffer
				 * @param size   incoming data size
				 *
				 * \~
				 */
				void parse(const uint8_t * buffer, const size_t size) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод дочистки неотправленного хвоста исходящих кадров
				 *
				 * \~english
				 * @brief Method draining the unsent tail of outgoing frames
				 *
				 * \~
				 */
				void drain() noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод обработки истечения таймаута соединения
				 *
				 * @param action тип действия истёкшего таймаута
				 * @return       признак завершения соединения
				 *
				 * \~english
				 * @brief Method processing the connection timeout expiration
				 *
				 * @param action expired timeout action type
				 * @return       connection termination flag
				 *
				 * \~
				 */
				bool timeout(const event::action_t action) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод сброса потока
				 *
				 * @param sid идентификатор потока
				 * @return    признак обслуживания сброса фронтом
				 *
				 * \~english
				 * @brief Method resetting a stream
				 *
				 * @param sid stream identifier
				 * @return    reset processing flag of the front
				 *
				 * \~
				 */
				bool reset(const uint32_t sid) noexcept override;
				/**
				 * \~russian
				 * @brief Метод выдачи накопленных данных потока
				 *
				 * @param sid идентификатор потока
				 * @return    результат выдачи данных
				 *
				 * \~english
				 * @brief Method sending queued stream data
				 *
				 * @param sid stream identifier
				 * @return    data sending result
				 *
				 * \~
				 */
				bool flush(const uint32_t sid) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод передачи разобранного запроса в модуль HTTP/1.x
				 *
				 * @param peer параметры пира
				 * @param sid  идентификатор потока
				 * @return     результат постановки запроса на обслуживание
				 *
				 * \~english
				 * @brief Method passing a parsed request into the HTTP/1.x module
				 *
				 * @param peer peer parameters
				 * @param sid  stream identifier
				 * @return     request submission result
				 *
				 * \~
				 */
				bool submit(peer_t & peer, const uint32_t sid) noexcept override;
				/**
				 * \~russian
				 * @brief Метод выдачи заголовков потокового ответа кадрами
				 *
				 * @param peer параметры пира
				 * @param sid  идентификатор потока, ноль для активного потока
				 * @return     результат выдачи заголовков
				 *
				 * \~english
				 * @brief Method sending the headers of a streaming answer by frames
				 *
				 * @param peer peer parameters
				 * @param sid  stream identifier, zero for the active stream
				 * @return     header sending result
				 *
				 * \~
				 */
				bool streamHead(peer_t & peer, const uint32_t sid = 0) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод разбора входящих данных соединения
				 *
				 * @param peer   параметры пира
				 * @param buffer буфер входящих данных
				 * @param size   размер входящих данных
				 * @return       признак обработки данных фронтом
				 *
				 * \~english
				 * @brief Method parsing the incoming connection data
				 *
				 * @param peer   peer parameters
				 * @param buffer incoming data buffer
				 * @param size   incoming data size
				 * @return       data processing flag of the front
				 *
				 * \~
				 */
				bool read(peer_t & peer, const uint8_t * buffer, const size_t size) noexcept override;
				/**
				 * \~russian
				 * @brief Метод выдачи собранного ответа кадрами
				 *
				 * @param peer     параметры пира
				 * @param dropPeer закрыть пира после отправки ответа об ошибке
				 * @param sid      идентификатор потока, ноль для активного потока
				 * @return         результат отправки ответа
				 *
				 * \~english
				 * @brief Method sending the assembled answer by frames
				 *
				 * @param peer     peer parameters
				 * @param dropPeer close the peer after the sending of an error answer
				 * @param sid      stream identifier, zero for the active stream
				 * @return         answer sending result
				 *
				 * \~
				 */
				bool answer(peer_t & peer, const bool dropPeer, const uint32_t sid = 0) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод постановки данных потока в очередь кадров DATA
				 *
				 * @param buffer    буфер данных потока
				 * @param size      размер данных потока
				 * @param endStream признак завершения потока
				 * @param sid       идентификатор потока, ноль для активного потока
				 * @return          результат постановки данных в очередь
				 *
				 * \~english
				 * @brief Method queuing stream data for DATA frames
				 *
				 * @param buffer    stream data buffer
				 * @param size      stream data size
				 * @param endStream stream completion flag
				 * @param sid       stream identifier, zero for the active stream
				 * @return          data queueing result
				 *
				 * \~
				 */
				bool queue(const uint8_t * buffer, const size_t size, const bool endStream, const uint32_t sid = 0) noexcept override;
				/**
				 * \~russian
				 * @brief Метод выдачи данных туннеля потоком
				 *
				 * @param buffer    буфер данных туннеля
				 * @param size      размер данных туннеля
				 * @param endStream признак завершения потока
				 * @param sid       идентификатор потока, ноль для активного потока
				 * @return          результат отправки данных
				 *
				 * \~english
				 * @brief Method sending tunnel data by a stream
				 *
				 * @param buffer    tunnel data buffer
				 * @param size      tunnel data size
				 * @param endStream stream completion flag
				 * @param sid       stream identifier, zero for the active stream
				 * @return          data sending result
				 *
				 * \~
				 */
				bool data(const uint8_t * buffer, const size_t size, const bool endStream, const uint32_t sid = 0) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Конструктор класса протокольного фронта соединения HTTP/2
				 *
				 * @param server фасад прокси-сервера
				 * @param eid    идентификатор события соединения
				 *
				 * \~english
				 * @brief Constructor of the class HTTP/2 connection protocol front
				 *
				 * @param server proxy server facade
				 * @param eid    connection event identifier
				 *
				 * \~
				 */
				explicit Http2(http_proxy_t & server, const event::id_t eid) noexcept;
		} http2_proxy_t;
		/**
		 * \~russian
		 * @brief Протокольный фронт соединения HTTP/3
		 *
		 * \~english
		 * @brief Protocol front of an HTTP/3 connection
		 *
		 * \~
		 */
		typedef class http_proxy_t::Http3 : public front_t {
			private:
				// Потоки, завершение которых несёт секция трейлеров транспорта SCTP
				vector <uint64_t> _ended;
			private:
				// Проводные данные потоков QUIC, не принятые транспортом
				unordered_map <uint64_t, string> _wire;
				// Признаки завершения потоков QUIC, ожидающие опустошения проводного буфера
				unordered_map <uint64_t, bool> _wireFin;
				// Соответствие идентификаторов QUIC и внутренних потоков
				unordered_map <uint64_t, uint32_t> _quic;
			private:
				// Парсер сессии HTTP/3
				unique_ptr <proto::http::parser_http3_t> _parser;
			private:
				/**
				 * \~russian
				 * @brief Метод применения завершения потоков, отмеченных секцией трейлеров
				 *
				 * @details Транспорт SCTP SOCK_SEQPACKET границ записи не завершает поток
				 *          HTTP/3, поэтому завершение потока несёт секция трейлеров, а
				 *          применяется оно после выхода из разбора кадров.
				 *
				 * \~english
				 * @brief Method applying the completion of the streams marked by the trailer section
				 *
				 * @details The SCTP SOCK_SEQPACKET transport does not complete an HTTP/3 stream
				 *          by the record boundary, therefore the stream completion is carried by
				 *          the trailer section and is applied after leaving the frame parsing.
				 *
				 * \~
				 */
				void apply() noexcept;
				/**
				 * \~russian
				 * @brief Метод проверки работы соединения по протоколу SCTP
				 *
				 * @return признак работы соединения по протоколу SCTP
				 *
				 * \~english
				 * @brief Method checking the connection operation by the SCTP protocol
				 *
				 * @return flag of the connection operation by the SCTP protocol
				 *
				 * \~
				 */
				bool sctp() const noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод досылки проводного буфера потока QUIC
				 *
				 * @param sid идентификатор потока QUIC
				 *
				 * \~english
				 * @brief Method sending the remainder of the wire buffer of a QUIC stream
				 *
				 * @param sid QUIC stream identifier
				 *
				 * \~
				 */
				void drainWire(const uint64_t sid) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод отложенного закрытия потока QUIC
				 *
				 * @param sid идентификатор потока QUIC
				 *
				 * \~english
				 * @brief Method deferring the closure of a QUIC stream
				 *
				 * @param sid QUIC stream identifier
				 *
				 * \~
				 */
				void retireQuic(const uint64_t sid) noexcept;
				/**
				 * \~russian
				 * @brief Метод поиска внутреннего идентификатора потока
				 *
				 * @param sid идентификатор потока QUIC
				 * @return    внутренний идентификатор потока
				 *
				 * \~english
				 * @brief Method looking up the internal stream identifier
				 *
				 * @param sid QUIC stream identifier
				 * @return    internal stream identifier
				 *
				 * \~
				 */
				uint32_t streamId(const uint64_t sid) const noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод открытия UDP-сокета к цели connect-udp
				 *
				 * @param peer параметры пира
				 * @param sid  идентификатор потока
				 * @return     результат открытия UDP-сокета
				 *
				 * \~english
				 * @brief Method opening a UDP socket to a connect-udp target
				 *
				 * @param peer peer parameters
				 * @param sid  stream identifier
				 * @return     UDP socket opening result
				 *
				 * \~
				 */
				bool openUDP(peer_t & peer, const uint32_t sid) noexcept;
				/**
				 * \~russian
				 * @brief Метод передачи заголовков потокового запроса в модуль HTTP/1.x
				 *
				 * @param peer параметры пира
				 * @param sid  идентификатор потока
				 * @return     результат постановки заголовков запроса
				 *
				 * \~english
				 * @brief Method passing the headers of a streaming request into the HTTP/1.x module
				 *
				 * @param peer peer parameters
				 * @param sid  stream identifier
				 * @return     request header submission result
				 *
				 * \~
				 */
				bool submitHead(peer_t & peer, const uint32_t sid) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод маршрутизации полезной нагрузки HTTP Datagram
				 *
				 * @param sid    идентификатор потока
				 * @param buffer буфер полезной нагрузки
				 * @param size   размер полезной нагрузки
				 *
				 * \~english
				 * @brief Method routing an HTTP Datagram payload
				 *
				 * @param sid    stream identifier
				 * @param buffer payload buffer
				 * @param size   payload size
				 *
				 * \~
				 */
				void route(const uint32_t sid, const char * buffer, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод разбора цели connect-udp из шаблона MASQUE
				 *
				 * @param path путь запроса
				 * @param host имя узла UDP-цели
				 * @param port порт UDP-цели
				 * @return     результат разбора цели
				 *
				 * \~english
				 * @brief Method parsing a connect-udp target from the MASQUE template
				 *
				 * @param path request path
				 * @param host UDP target host
				 * @param port UDP target port
				 * @return     target parsing result
				 *
				 * \~
				 */
				bool target(const string & path, string & host, uint16_t & port) const noexcept;
				/**
				 * \~russian
				 * @brief Метод разбора капсул DATAGRAM потока
				 *
				 * @param sid    идентификатор потока
				 * @param buffer буфер данных потока
				 * @param size   размер данных потока
				 * @return       результат разбора капсул
				 *
				 * \~english
				 * @brief Method parsing DATAGRAM capsules of a stream
				 *
				 * @param sid    stream identifier
				 * @param buffer stream data buffer
				 * @param size   stream data size
				 * @return       capsule parsing result
				 *
				 * \~
				 */
				bool capsule(const uint32_t sid, const uint8_t * buffer, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки полезной нагрузки UDP клиенту
				 *
				 * @param qsid   идентификатор потока QUIC
				 * @param buffer буфер полезной нагрузки
				 * @param size   размер полезной нагрузки
				 * @return       результат отправки датаграммы
				 *
				 * \~english
				 * @brief Method sending a UDP payload to the client
				 *
				 * @param qsid   QUIC stream identifier
				 * @param buffer payload buffer
				 * @param size   payload size
				 * @return       datagram sending result
				 *
				 * \~
				 */
				bool sendDatagram(const uint64_t qsid, const void * buffer, const size_t size) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод дочистки неотправленного хвоста исходящих кадров
				 *
				 * \~english
				 * @brief Method draining the unsent tail of outgoing frames
				 *
				 * \~
				 */
				void drain() noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод обработки готовности потока принимать данные
				 *
				 * @param sid идентификатор потока транспорта
				 *
				 * \~english
				 * @brief Method processing the ready state of a stream
				 *
				 * @param sid transport stream identifier
				 *
				 * \~
				 */
				void writable(const uint64_t sid) noexcept override;
				/**
				 * \~russian
				 * @brief Метод обработки датаграммы приложения
				 *
				 * @param data данные датаграммы
				 *
				 * \~english
				 * @brief Method processing an application datagram
				 *
				 * @param data datagram data
				 *
				 * \~
				 */
				void message(const string & data) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод обработки собранных данных потока
				 *
				 * @param sid  идентификатор потока транспорта
				 * @param data данные потока
				 * @param fin  признак завершения потока
				 *
				 * \~english
				 * @brief Method processing assembled stream data
				 *
				 * @param sid  transport stream identifier
				 * @param data stream data
				 * @param fin  stream completion flag
				 *
				 * \~
				 */
				void stream(const uint64_t sid, const string & data, const bool fin) noexcept override;
				/**
				 * \~russian
				 * @brief Метод маршрутизации полезной нагрузки UDP
				 *
				 * @param sid    идентификатор потока
				 * @param buffer буфер полезной нагрузки
				 * @param size   размер полезной нагрузки
				 * @return       признак обслуживания полезной нагрузки фронтом
				 *
				 * \~english
				 * @brief Method routing a UDP payload
				 *
				 * @param sid    stream identifier
				 * @param buffer payload buffer
				 * @param size   payload size
				 * @return       payload processing flag of the front
				 *
				 * \~
				 */
				bool datagram(const uint32_t sid, const void * buffer, const size_t size) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод сброса потока
				 *
				 * @param sid идентификатор потока
				 * @return    признак обслуживания сброса фронтом
				 *
				 * \~english
				 * @brief Method resetting a stream
				 *
				 * @param sid stream identifier
				 * @return    reset processing flag of the front
				 *
				 * \~
				 */
				bool reset(const uint32_t sid) noexcept override;
				/**
				 * \~russian
				 * @brief Метод выдачи накопленных данных потока
				 *
				 * @param sid идентификатор потока
				 * @return    результат выдачи данных
				 *
				 * \~english
				 * @brief Method sending queued stream data
				 *
				 * @param sid stream identifier
				 * @return    data sending result
				 *
				 * \~
				 */
				bool flush(const uint32_t sid) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод передачи разобранного запроса в модуль HTTP/1.x
				 *
				 * @param peer параметры пира
				 * @param sid  идентификатор потока
				 * @return     результат постановки запроса на обслуживание
				 *
				 * \~english
				 * @brief Method passing a parsed request into the HTTP/1.x module
				 *
				 * @param peer peer parameters
				 * @param sid  stream identifier
				 * @return     request submission result
				 *
				 * \~
				 */
				bool submit(peer_t & peer, const uint32_t sid) noexcept override;
				/**
				 * \~russian
				 * @brief Метод выдачи заголовков потокового ответа кадрами
				 *
				 * @param peer параметры пира
				 * @param sid  идентификатор потока, ноль для активного потока
				 * @return     результат выдачи заголовков
				 *
				 * \~english
				 * @brief Method sending the headers of a streaming answer by frames
				 *
				 * @param peer peer parameters
				 * @param sid  stream identifier, zero for the active stream
				 * @return     header sending result
				 *
				 * \~
				 */
				bool streamHead(peer_t & peer, const uint32_t sid = 0) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод разбора входящих данных соединения
				 *
				 * @param peer   параметры пира
				 * @param buffer буфер входящих данных
				 * @param size   размер входящих данных
				 * @return       признак обработки данных фронтом
				 *
				 * \~english
				 * @brief Method parsing the incoming connection data
				 *
				 * @param peer   peer parameters
				 * @param buffer incoming data buffer
				 * @param size   incoming data size
				 * @return       data processing flag of the front
				 *
				 * \~
				 */
				bool read(peer_t & peer, const uint8_t * buffer, const size_t size) noexcept override;
				/**
				 * \~russian
				 * @brief Метод выдачи собранного ответа кадрами
				 *
				 * @param peer     параметры пира
				 * @param dropPeer закрыть пира после отправки ответа об ошибке
				 * @param sid      идентификатор потока, ноль для активного потока
				 * @return         результат отправки ответа
				 *
				 * \~english
				 * @brief Method sending the assembled answer by frames
				 *
				 * @param peer     peer parameters
				 * @param dropPeer close the peer after the sending of an error answer
				 * @param sid      stream identifier, zero for the active stream
				 * @return         answer sending result
				 *
				 * \~
				 */
				bool answer(peer_t & peer, const bool dropPeer, const uint32_t sid = 0) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод постановки данных потока в очередь кадров DATA
				 *
				 * @param buffer    буфер данных потока
				 * @param size      размер данных потока
				 * @param endStream признак завершения потока
				 * @param sid       идентификатор потока, ноль для активного потока
				 * @return          результат постановки данных в очередь
				 *
				 * \~english
				 * @brief Method queuing stream data for DATA frames
				 *
				 * @param buffer    stream data buffer
				 * @param size      stream data size
				 * @param endStream stream completion flag
				 * @param sid       stream identifier, zero for the active stream
				 * @return          data queueing result
				 *
				 * \~
				 */
				bool queue(const uint8_t * buffer, const size_t size, const bool endStream, const uint32_t sid = 0) noexcept override;
				/**
				 * \~russian
				 * @brief Метод выдачи данных туннеля потоком
				 *
				 * @param buffer    буфер данных туннеля
				 * @param size      размер данных туннеля
				 * @param endStream признак завершения потока
				 * @param sid       идентификатор потока, ноль для активного потока
				 * @return          результат отправки данных
				 *
				 * \~english
				 * @brief Method sending tunnel data by a stream
				 *
				 * @param buffer    tunnel data buffer
				 * @param size      tunnel data size
				 * @param endStream stream completion flag
				 * @param sid       stream identifier, zero for the active stream
				 * @return          data sending result
				 *
				 * \~
				 */
				bool data(const uint8_t * buffer, const size_t size, const bool endStream, const uint32_t sid = 0) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Конструктор класса протокольного фронта соединения HTTP/3
				 *
				 * @param server фасад прокси-сервера
				 * @param eid    идентификатор события соединения
				 *
				 * \~english
				 * @brief Constructor of the class HTTP/3 connection protocol front
				 *
				 * @param server proxy server facade
				 * @param eid    connection event identifier
				 *
				 * \~
				 */
				explicit Http3(http_proxy_t & server, const event::id_t eid) noexcept;
		} http3_proxy_t;
	};
};

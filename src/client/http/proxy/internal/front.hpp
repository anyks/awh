/**
 * @file front.hpp
 * @date 2026-12-03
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
 * @brief Внутренние протокольные фронты клиента HTTP-прокси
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
#include <unordered_map>

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../../../../include/client/http/proxy.hpp"
#include "../../../../../include/proto/http/parser/http2/http.hpp"
#include "../../../../../include/proto/http/parser/http3/http.hpp"

/**
 * Объявляем протокольные фронты клиента HTTP-прокси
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
		 * @brief Класс базового протокольного фронта клиента HTTP-прокси
		 *
		 * @details Хранит состояние активного потока, очередь исходящих байтов и
		 *          общий мост между ответом HTTP/2 либо HTTP/3 и модулем HTTP/1.x.
		 *
		 * \~english
		 * @brief HTTP proxy client base protocol front-end class
		 *
		 * @details Stores the active stream state, the outgoing byte queue and
		 *          the common bridge between HTTP/2 or HTTP/3 and the HTTP/1.x module.
		 *
		 * \~
		 */
		typedef class http_proxy_t::Front {
			protected:
				/**
				 * \~russian
				 * @brief Структура состояния потока запроса клиента
				 *
				 * \~english
				 * @brief Structure of the client request flow state
				 *
				 * \~
				 */
				typedef struct Stream {
					// Признак завершения потока после выдачи очереди
					bool end;
					// Признак запроса HEAD
					bool head;
					// Признак ответа без тела
					bool empty;
					// Признак завершённого ответа
					bool ended;
					// Признак установленного туннеля
					bool tunnel;
					// Признак отложенной повторной выдачи
					bool wakeup;
					// Признак активной выдачи данных
					bool sending;
					// Признак выведенного из работы потока
					bool retired;
					// Идентификатор потока транспорта
					uint64_t sid;
					// Очередь данных для парсера протокола
					string dataQueue;
					// Поля заголовков ответа
					vector <pair <string, string>> fields;
					// Трейлеры ответа
					vector <pair <string, string>> trailers;
					/**
					 * \~russian
					 * @brief Конструктор класса состояния одного потока (RFC 9113 §5.1)
					 *
					 * \~english
					 * @brief Constructor of the structure of the state of one stream (RFC 9113 §5.1)
					 *
					 * \~
					 */
					explicit Stream() noexcept;
				} stream_t;
			protected:
				// Признак активного протокольного обмена
				bool _active;
				// Признак необходимости отправить следующий запрос
				bool _resume;
				// Признак ошибки протокольного обмена
				bool _failed;
				// Признак обрыва потока прокси до завершения ответа
				bool _aborted;
				// Признак выполнения досылки транспорта
				bool _flushing;
			protected:
				// Идентификатор активного потока транспорта
				uint64_t _sid;
			protected:
				// Фасад клиента, которому принадлежит фронт
				http_proxy_t & _owner;
			protected:
				// Состояния потоков, ожидающие безопасного разрушения
				vector <stream_t> _retired;
			protected:
				// Состояния активных потоков
				unordered_map <uint64_t, stream_t> _streams;
				// Неотправленные байты и завершение потоков транспорта
				unordered_map <uint64_t, pair <string, bool>> _wire;
			protected:
				/**
				 * \~russian
				 * @brief Метод обслуживания отложенных состояний и следующего запроса
				 *
				 * \~english
				 * @brief Method servicing deferred states and the next request
				 *
				 * \~
				 */
				void service() noexcept;
			protected:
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
			protected:
				/**
				 * \~russian
				 * @brief Метод завершения ответа в модуле HTTP/1.x
				 *
				 * @param stream состояние потока
				 *
				 * \~english
				 * @brief Method completing the response in the HTTP/1.x module
				 *
				 * @param stream stream state
				 *
				 * \~
				 */
				void finish(stream_t & stream) noexcept;
				/**
				 * \~russian
				 * @brief Метод обработки обрыва потока прокси до завершения ответа
				 *
				 * @param sid идентификатор оборванного потока
				 *
				 * \~english
				 * @brief Method processing the proxy stream abort before the response completion
				 *
				 * @param sid identifier of the aborted stream
				 *
				 * \~
				 */
				void abort(const uint64_t sid) noexcept;
			protected:
				/**
				 * \~russian
				 * @brief Метод досылки байтов потока транспорта
				 *
				 * @param sid идентификатор потока транспорта
				 *
				 * \~english
				 * @brief Method draining the transport stream bytes
				 *
				 * @param sid transport stream identifier
				 *
				 * \~
				 */
				void flushWire(const uint64_t sid) noexcept;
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
				stream_t * state(const uint64_t sid = 0) noexcept;
			protected:
				/**
				 * \~russian
				 * @brief Метод проверки запрещённого заголовка HTTP
				 *
				 * @param name название заголовка
				 * @return     признак запрещённого заголовка
				 *
				 * \~english
				 * @brief Method checking a forbidden HTTP header
				 *
				 * @param name header name
				 * @return     forbidden header flag
				 *
				 * \~
				 */
				static bool forbidden(const string_view name) noexcept;
			protected:
				/**
				 * \~russian
				 * @brief Метод передачи головы ответа в модуль HTTP/1.x
				 *
				 * @param provider  провайдер ответа
				 * @param endStream признак завершения потока
				 * @return          результат обработки головы
				 *
				 * \~english
				 * @brief Method passing the response head into the HTTP/1.x module
				 *
				 * @param provider  response provider
				 * @param endStream stream completion flag
				 * @return          head processing result
				 *
				 * \~
				 */
				bool head(stream_t & stream, const proto::http::provider_t * provider, const bool endStream) noexcept;
				/**
				 * \~russian
				 * @brief Метод передачи тела ответа в модуль HTTP/1.x
				 *
				 * @param stream    состояние потока
				 * @param data      данные ответа
				 * @param size      размер данных
				 * @param endStream признак завершения потока
				 *
				 * \~english
				 * @brief Method passing the response body into the HTTP/1.x module
				 *
				 * @param stream    stream state
				 * @param data      response data
				 * @param size      data size
				 * @param endStream stream completion flag
				 *
				 * \~
				 */
				void data(stream_t & stream, const void * data, const size_t size, const bool endStream) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод отправки очередного запроса выбранным протоколом
				 *
				 * @return результат постановки запроса в фронт
				 *
				 * \~english
				 * @brief Method sending the next request by the selected protocol
				 *
				 * @return request queueing result
				 *
				 * \~
				 */
				bool send() noexcept;
				/**
				 * \~russian
				 * @brief Метод проверки активного протокольного обмена
				 *
				 * @return признак активного обмена
				 *
				 * \~english
				 * @brief Method checking the active protocol exchange
				 *
				 * @return active exchange flag
				 *
				 * \~
				 */
				bool active() const noexcept;
				/**
				 * \~russian
				 * @brief Метод проверки наличия активного потока
				 *
				 * @return признак активного потока
				 *
				 * \~english
				 * @brief Method checking the active stream presence
				 *
				 * @return active stream flag
				 *
				 * \~
				 */
				bool pending() const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод отправки данных туннеля
				 *
				 * @param data данные туннеля
				 * @param size размер данных
				 * @return     результат принятия данных фронтом
				 *
				 * \~english
				 * @brief Method sending tunnel data
				 *
				 * @param data tunnel data
				 * @param size data size
				 * @return     front acceptance result
				 *
				 * \~
				 */
				bool tunnel(const void * data, const size_t size) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод дочистки неотправленного хвоста кадров
				 *
				 * @return результат дочистки кадров
				 * \~english
				 * @brief Method draining the unsent frame tail
				 *
				 * @return frame tail draining result
				 *
				 * \~
				 */
				virtual void drain() noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод остановки фронта
				 *
				 * \~english
				 * @brief Method stopping the front
				 *
				 * \~
				 */
				virtual void stop() noexcept;
				/**
				 * \~russian
				 * @brief Метод запуска парсера выбранного протокола
				 *
				 * @return результат запуска фронта
				 *
				 * \~english
				 * @brief Method starting the selected protocol parser
				 *
				 * @return front start result
				 *
				 * \~
				 */
				virtual bool start() noexcept = 0;
			public:
				/**
				 * \~russian
				 * @brief Метод возобновления отправки после освобождения буфера
				 *
				 * @param sid идентификатор потока
				 *
				 * \~english
				 * @brief Method resuming sending after buffer release
				 *
				 * @param sid stream identifier
				 *
				 * \~
				 */
				virtual void writable(const uint64_t sid) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод разбора данных HTTP/2
				 *
				 * @param data данные соединения
				 * @param size размер данных
				 *
				 * \~english
				 * @brief Method parsing HTTP/2 data
				 *
				 * @param data connection data
				 * @param size data size
				 *
				 * \~
				 */
				virtual void parse(const void * data, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод разбора данных потока HTTP/3
				 *
				 * @param sid  идентификатор потока
				 * @param data данные потока
				 * @param size размер данных
				 * @param fin  признак завершения потока
				 *
				 * \~english
				 * @brief Method parsing HTTP/3 stream data
				 *
				 * @param sid  stream identifier
				 * @param data stream data
				 * @param size data size
				 * @param fin  stream completion flag
				 *
				 * \~
				 */
				virtual void parse(const uint64_t sid, const void * data, const size_t size, const bool fin) noexcept;
			public:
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
				virtual bool flush(const uint64_t sid) noexcept = 0;
				/**
				 * \~russian
				 * @brief Метод открытия потока и отправки заголовков запроса
				 *
				 * @param headers заголовки запроса
				 * @param body    тело запроса
				 * @return        результат отправки заголовков
				 *
				 * \~english
				 * @brief Method opening a stream and sending request headers
				 *
				 * @param headers request headers
				 * @param body    request body
				 * @return        header sending result
				 *
				 * \~
				 */
				virtual bool request(const proto::http::headers_t & headers, const string & body) noexcept = 0;
				/**
				 * \~russian
				 * @brief Метод постановки данных потока в очередь
				 *
				 * @param buffer    буфер данных потока
				 * @param size      размер данных потока
				 * @param endStream признак завершения потока
				 * @param sid       идентификатор потока, ноль для активного потока
				 * @return          результат постановки данных в очередь
				 *
				 * \~english
				 * @brief Method queueing stream data
				 *
				 * @param buffer    stream data buffer
				 * @param size      stream data size
				 * @param endStream stream completion flag
				 * @param sid       stream identifier, zero for the active stream
				 * @return          data queueing result
				 *
				 * \~
				 */
				virtual bool queue(const uint8_t * buffer, const size_t size, const bool endStream, const uint64_t sid = 0) noexcept = 0;
			public:
				/**
				 * \~russian
				 * @brief Конструктор фронта клиента HTTP-прокси
				 *
				 * @param owner фасад клиента HTTP-прокси
				 *
				 * \~english
				 * @brief Constructor of the HTTP proxy front
				 *
				 * @param owner HTTP proxy client facade
				 *
				 * \~
				 */
				explicit Front(http_proxy_t & owner) noexcept;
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
				// Парсер сессии HTTP/2
				unique_ptr <proto::http::parser_http2_t> _parser;
			public:
				/**
				 * \~russian
				 * @brief Метод остановки парсера HTTP/2
				 *
				 * \~english
				 * @brief Method stopping the HTTP/2 parser
				 *
				 * \~
				 */
				void stop() noexcept;
				/**
				 * \~russian
				 * @brief Метод запуска парсера HTTP/2
				 *
				 * @return результат запуска фронта
				 *
				 * \~english
				 * @brief Method starting the HTTP/2 parser
				 *
				 * @return front start result
				 *
				 * \~
				 */
				bool start() noexcept;
				/**
				 * \~russian
				 * @brief Метод дочистки неотправленного хвоста кадров HTTP/2
				 *
				 * \~english
				 * @brief Method draining the unsent HTTP/2 frame tail
				 *
				 * \~
				 */
				void drain() noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод выдачи накопленных данных потока HTTP/2
				 *
				 * @param sid идентификатор потока
				 * @return    результат выдачи данных
				 *
				 * \~english
				 * @brief Method sending queued HTTP/2 stream data
				 *
				 * @param sid stream identifier
				 * @return    data sending result
				 *
				 * \~
				 */
				bool flush(const uint64_t sid) noexcept;
				/**
				 * \~russian
				 * @brief Метод разбора кадров HTTP/2
				 *
				 * @param buffer буфер входящих данных
				 * @param size   размер входящих данных
				 * @return      результат разбора кадров
				 *
				 * \~english
				 * @brief Method parsing HTTP/2 frames
				 *
				 * @param buffer incoming data buffer
				 * @param size   incoming data size
				 * @return      frame parsing result
				 *
				 * \~
				 */
				void parse(const void * buffer, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод открытия потока и отправки заголовков HTTP/2
				 *
				 * @param headers заголовки запроса
				 * @param body    тело запроса
				 * @return        результат отправки заголовков
				 *
				 * \~english
				 * @brief Method opening a stream and sending HTTP/2 headers
				 *
				 * @param headers request headers
				 * @param body    request body
				 * @return        header sending result
				 *
				 * \~
				 */
				bool request(const proto::http::headers_t & headers, const string & body) noexcept;
				/**
				 * \~russian
				 * @brief Метод постановки данных потока HTTP/2 в очередь
				 *
				 * @param buffer    буфер данных потока
				 * @param size      размер данных потока
				 * @param endStream признак завершения потока
				 * @param sid       идентификатор потока, ноль для активного потока
				 * @return          результат постановки данных в очередь
				 *
				 * \~english
				 * @brief Method queueing HTTP/2 stream data
				 *
				 * @param buffer    stream data buffer
				 * @param size      stream data size
				 * @param endStream stream completion flag
				 * @param sid       stream identifier, zero for the active stream
				 * @return          data queueing result
				 *
				 * \~
				 */
				bool queue(const uint8_t * buffer, const size_t size, const bool endStream, const uint64_t sid = 0) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Конструктор фронта HTTP/2
				 *
				 * @param owner фасад клиента HTTP-прокси
				 *
				 * \~english
				 * @brief Конструктор HTTP/2
				 *
				 * @param owner HTTP proxy client facade
				 *
				 * \~
				 */
				explicit Http2(http_proxy_t & owner) noexcept;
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
			public:
				/**
				 * \~russian
				 * @brief Метод остановки парсера HTTP/3
				 *
				 * \~english
				 * @brief Method stopping the HTTP/3 parser
				 *
				 * \~
				 */
				void stop() noexcept;
				/**
				 * \~russian
				 * @brief Метод запуска парсера HTTP/3
				 *
				 * @return результат запуска фронта
				 *
				 * \~english
				 * @brief Method starting the HTTP/3 parser
				 *
				 * @return front start result
				 *
				 * \~
				 */
				bool start() noexcept;
				/**
				 * \~russian
				 * @brief Метод дочистки неотправленного хвоста кадров HTTP/3
				 *
				 * \~english
				 * @brief Method draining the unsent HTTP/3 frame tail
				 *
				 * \~
				 */
				void drain() noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод выдачи накопленных данных потока HTTP/3
				 *
				 * @param sid идентификатор потока
				 * @return    результат выдачи данных
				 *
				 * \~english
				 * @brief Method sending queued HTTP/3 stream data
				 *
				 * @param sid stream identifier
				 * @return    data sending result
				 *
				 * \~
				 */
				bool flush(const uint64_t sid) noexcept;
				/**
				 * \~russian
				 * @brief Метод открытия потока и отправки заголовков HTTP/3
				 *
				 * @param headers заголовки запроса
				 * @param body    тело запроса
				 * @return        результат отправки заголовков
				 *
				 * \~english
				 * @brief Method opening a stream and sending HTTP/3 headers
				 *
				 * @param headers request headers
				 * @param body    request body
				 * @return        header sending result
				 *
				 * \~
				 */
				bool request(const proto::http::headers_t & headers, const string & body) noexcept;
				/**
				 * \~russian
				 * @brief Метод разбора данных потока HTTP/3
				 *
				 * @param sid  идентификатор потока
				 * @param data данные потока
				 * @param size размер данных
				 * @param fin  признак завершения потока
				 *
				 * \~english
				 * @brief Method parsing HTTP/3 stream data
				 *
				 * @param sid  stream identifier
				 * @param data stream data
				 * @param size data size
				 * @param fin  stream completion flag
				 *
				 * \~
				 */
				void parse(const uint64_t sid, const void * data, const size_t size, const bool fin) noexcept;
				/**
				 * \~russian
				 * @brief Метод постановки данных потока HTTP/3 в очередь
				 *
				 * @param buffer    буфер данных потока
				 * @param size      размер данных потока
				 * @param endStream признак завершения потока
				 * @param sid       идентификатор потока, ноль для активного потока
				 * @return          результат постановки данных в очередь
				 *
				 * \~english
				 * @brief Method queueing HTTP/3 stream data
				 *
				 * @param buffer    stream data buffer
				 * @param size      stream data size
				 * @param endStream stream completion flag
				 * @param sid       stream identifier, zero for the active stream
				 * @return          data queueing result
				 *
				 * \~
				 */
				bool queue(const uint8_t * buffer, const size_t size, const bool endStream, const uint64_t sid = 0) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Конструктор фронта HTTP/3
				 *
				 * @param owner фасад клиента HTTP-прокси
				 *
				 * \~english
				 * @brief Конструктор HTTP/3
				 *
				 * @param owner HTTP proxy client facade
				 *
				 * \~
				 */
				explicit Http3(http_proxy_t & owner) noexcept;
		} http3_proxy_t;
	};
};

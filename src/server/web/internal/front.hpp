/**
 * @file front.hpp
 * @date 2026-12-17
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
 * @brief Заголовочный файл протокольных фронтов серверного фасада WEB (HTTP)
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
#include "../../../../include/net/uri.hpp"
#include "../../../../include/server/web.hpp"
#include "../../../../include/compressor/stream.hpp"
#include "../../../../include/proto/http/parser/http1/http.hpp"
#include "../../../../include/proto/http/parser/http2/http.hpp"
#include "../../../../include/proto/http/parser/http3/http.hpp"

/**
 * Объявляем классы протокольных фронтов сервера
 */
namespace awh {
	/**
	 * Используем стандартное пространство имён
	 */
	using namespace std;

	/**
	 * @brief Пространство имён серверных фасадов
	 *
	 */
	namespace server {
		/**
		 * @brief Класс базового протокольного фронта сервера WEB
		 *
		 * @details Хранит состояния запросов соединения по идентификаторам потоков,
		 *          общий разбор запросов, декодирование тела и отправку ответов.
		 *
		 */
		typedef class web_t::Front {
			protected:
				/**
				 * @brief Состояние одного запроса соединения
				 *
				 */
				typedef struct State {
					// Признак отложенного завершения потока HTTP/3
					bool wirefin;
					// Признак выполняемой в данный момент досылки очереди тела
					bool flushing;
					// Признак отказа авторизации запроса
					bool rejected;
					// Признак активного потокового декодирования тела запроса
					bool decoding;
					// Признак активного потокового кодирования тела ответа
					bool encoding;
					// Признак переключения потока на внешний протокол
					bool upgraded;
					// Признак передачи конца тела в коллбэк
					bool bodyEnded;
					// Признак завершения запроса
					bool completed;
					// Признак назначенного вытягивающего источника
					bool hasSource;
					// Признак завершения ответа после опустошения очереди тела
					bool pendingEnd;
					// Признак полученных заголовков запроса
					bool headersDone;
					// Признак полученных трейлеров запроса
					bool trailersDone;
					// Признак отказа потокового декодирования тела запроса
					bool decodeFailed;
					// Признак отложенной отправки трейлеров ответа
					bool trailersPending;
					// Идентификатор потока запроса
					uint64_t sid;
					// Смещение уже принятой части очереди тела ответа
					size_t pendingOffset;
					// Разобранный адрес запроса
					uri_t uri;
					// Источник тела ответа для вытягивающей отправки
					web_t::body_source_t source;
					// Потоковый кодировщик тела ответа
					compressor::stream_t encoder;
					// Трейлеры запроса
					proto::http::headers_t trailers;
					// Заголовки запроса с провайдером
					proto::http::headers_t requestHeaders;
					// Трейлеры ответа, ожидающие опустошения очереди тела
					proto::http::headers_t pendingTrailers;
					// Собранное декодированное тело запроса
					vector <uint8_t> body;
					// Проводный буфер потока HTTP/3, не принятый транспортом QUIC
					vector <uint8_t> wire;
					// Сырое тело запроса до декодирования
					vector <uint8_t> rawBody;
					// Очередь октетов тела ответа, не принятых парсером
					vector <uint8_t> pending;
					// Потоковые декодеры слоёв кодирования тела запроса
					vector <compressor::stream_t> decoders;
					// Провайдер запроса клиента
					unique_ptr <proto::http::request_t> request;
					/**
					 * @brief Конструктор структуры состояния буфера DATA
					 *
					 */
					explicit State() noexcept;
				} state_t;
			protected:
				// Фасад сервера WEB, которому принадлежит соединение
				web_t & _server;
			protected:
				// Идентификатор события соединения
				event::id_t _eid;
			protected:
				// Очередь недосланных транспортом октетов
				vector <uint8_t> _outgoing;
			protected:
				// Состояния запросов по идентификаторам потоков
				unordered_map <uint64_t, unique_ptr <state_t>> _streams;
			protected:
				/**
				 * @brief Метод создания нового состояния запроса
				 *
				 * @param sid идентификатор потока
				 * @return    состояние запроса
				 *
				 */
				state_t & create(const uint64_t sid) noexcept;
			protected:
				/**
				 * @brief Метод поиска состояния запроса
				 *
				 * @param sid идентификатор потока
				 * @return    состояние запроса либо nullptr
				 *
				 */
				state_t * state(const uint64_t sid) noexcept;
				/**
				 * @brief Метод поиска состояния запроса по константному указателю
				 *
				 * @param sid идентификатор потока
				 * @return    состояние запроса либо nullptr
				 *
				 */
				const state_t * state(const uint64_t sid) const noexcept;
			protected:
				/**
				 * @brief Метод декодирования собранного тела запроса
				 *
				 * @param state состояние запроса
				 * @return      признак успешного декодирования
				 *
				 */
				bool decode(state_t & state) noexcept;
				/**
				 * @brief Метод досылки очереди тела ответа
				 *
				 * @param state состояние запроса
				 * @return      признак сохранения недосланных данных
				 *
				 */
				bool flushData(state_t & state) noexcept;
				/**
				 * @brief Метод запуска потокового декодирования тела запроса
				 *
				 * @param state состояние запроса
				 * @return      признак включения потокового декодирования
				 *
				 */
				bool startDecoders(state_t & state) noexcept;
				/**
				 * @brief Метод завершения потокового декодирования тела запроса
				 *
				 * @param state состояние запроса
				 * @return      признак успешного завершения декодирования
				 *
				 */
				bool finishDecoders(state_t & state) noexcept;
				/**
				 * @brief Метод запуска потокового кодирования тела ответа
				 *
				 * @param state    состояние запроса
				 * @param encoding имя выбранного кодирования
				 * @return         признак включения потокового кодирования
				 *
				 */
				bool startEncoder(state_t & state, string & encoding) noexcept;
				/**
				 * @brief Метод подачи октетов тела запроса потоковым декодерам
				 *
				 * @param state  состояние запроса
				 * @param data   буфер октетов тела запроса
				 * @param size   размер буфера октетов тела запроса
				 * @return       признак успешного декодирования
				 *
				 */
				bool feedDecoders(state_t & state, const uint8_t * data, const size_t size) noexcept;
			protected:
				/**
				 * @brief Метод проверки HTTP-авторизации запроса
				 *
				 * @param state     состояние запроса
				 * @param challenge вызов авторизации для ответа 401
				 * @return          результат проверки авторизации
				 *
				 */
				bool authorize(const state_t & state, string & challenge) noexcept;
			protected:
				/**
				 * @brief Метод подготовки разобранного адреса запроса
				 *
				 * @param state состояние запроса
				 *
				 */
				void parseURI(state_t & state) noexcept;
				/**
				 * @brief Метод передачи фрагмента тела в коллбэк потребителя
				 *
				 * @param state состояние запроса
				 * @param data  буфер фрагмента тела
				 * @param size  размер фрагмента тела
				 * @param end   признак завершения тела
				 *
				 */
				void emitBody(state_t & state, const uint8_t * data, const size_t size, const bool end) noexcept;
			protected:
				/**
				 * @brief Метод подготовки заголовков ответа к отправке
				 *
				 * @param state   состояние запроса
				 * @param headers заголовки ответа
				 * @return        заголовки ответа после подготовки
				 *
				 */
				proto::http::headers_t prepare(const state_t & state, const proto::http::headers_t & headers) const noexcept;
				/**
				 * @brief Метод компрессии тела ответа выбранным кодеком
				 *
				 * @param state    состояние запроса
				 * @param buffer   буфер тела ответа
				 * @param size     размер буфера тела ответа
				 * @param encoding имя выбранного кодирования
				 * @param result   буфер сжатого тела ответа
				 * @return         признак выполненной компрессии
				 *
				 */
				bool encode(const state_t & state, const void * buffer, const size_t size, string & encoding, vector <uint8_t> & result) noexcept;
			protected:
				/**
				 * @brief Метод завершения разбора запроса
				 *
				 * @param sid идентификатор потока
				 *
				 */
				void complete(const uint64_t sid) noexcept;
			protected:
				/**
				 * @brief Метод отправки октетов в транспорт с досылкой остатка
				 *
				 * @param buffer буфер отправляемых октетов
				 * @param size   размер буфера отправляемых октетов
				 *
				 */
				void write(const void * buffer, const size_t size) noexcept;
			protected:
				/**
				 * @brief Метод обработки фрагмента тела запроса
				 *
				 * @param sid       идентификатор потока
				 * @param buffer    буфер фрагмента тела
				 * @param size      размер фрагмента тела
				 * @param endStream признак завершения тела
				 * @return          результат обработки
				 *
				 */
				bool data(const uint64_t sid, const void * buffer, const size_t size, const bool endStream) noexcept;
				/**
				 * @brief Метод обработки провайдера заголовков запроса
				 *
				 * @param sid       идентификатор потока
				 * @param provider  провайдер запроса либо nullptr для трейлеров
				 * @param endStream признак завершения сообщения
				 * @return          результат обработки
				 *
				 */
				bool provider(const uint64_t sid, const proto::http::provider_t * provider, const bool endStream) noexcept;
				/**
				 * @brief Метод обработки фазы разбора запроса
				 *
				 * @param sid   идентификатор потока
				 * @param phase фаза разбора
				 * @param part  часть сообщения
				 * @return      результат обработки
				 *
				 */
				bool phase(const uint64_t sid, const proto::http::parser_t::phase_t phase, const proto::http::parser_t::part_t part) noexcept;
				/**
				 * @brief Метод обработки заголовка или трейлера запроса
				 *
				 * @param sid   идентификатор потока
				 * @param name  имя заголовка
				 * @param value значение заголовка
				 * @param part  часть сообщения
				 * @return      результат обработки
				 *
				 */
				bool header(const uint64_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept;
			protected:
				/**
				 * @brief Метод вывода HTTP-сообщения в стандартный поток вывода
				 *
				 * @param banner заголовок направления сообщения
				 * @param text   текст HTTP-сообщения
				 *
				 */
				static void debug(const string & banner, const string & text) noexcept;
			protected:
				/**
				 * @brief Метод вывода запроса в стандартный поток вывода
				 *
				 * @param state состояние запроса
				 *
				 */
				void debugRequest(const state_t & state) noexcept;
				/**
				 * @brief Метод вывода ответа в стандартный поток вывода
				 *
				 * @param headers заголовки ответа с провайдером
				 *
				 */
				void debugResponse(const proto::http::headers_t & headers) noexcept;
				/**
				 * @brief Метод вывода тела запроса в стандартный поток вывода
				 *
				 * @param buffer буфер тела запроса
				 * @param size   размер буфера тела запроса
				 *
				 */
				void debugRequestBody(const void * buffer, const size_t size) noexcept;
				/**
				 * @brief Метод вывода тела ответа в стандартный поток вывода
				 *
				 * @param buffer буфер тела ответа
				 * @param size   размер буфера тела ответа
				 *
				 */
				void debugResponseBody(const void * buffer, const size_t size) noexcept;
				/**
				 * @brief Метод вывода блока заголовков в стандартный поток вывода
				 *
				 * @param banner  заголовок блока
				 * @param headers заголовки для вывода
				 *
				 */
				void debugHeaders(const string & banner, const proto::http::headers_t & headers) noexcept;
			protected:
				/**
				 * @brief Метод сброса состояния парсера после завершения сообщения
				 *
				 */
				virtual void resetMessage() noexcept;
			protected:
				/**
				 * @brief Метод назначения вытягивающего источника тела ответа
				 *
				 * @param state состояние запроса
				 * @return      результат назначения
				 *
				 */
				virtual bool sourceImpl(state_t & state) noexcept = 0;
				/**
				 * @brief Метод отправки трейлеров ответа
				 *
				 * @param sid      идентификатор потока
				 * @param trailers трейлеры ответа
				 * @return         результат отправки
				 *
				 */
				virtual bool sendTrailersImpl(const uint64_t sid, const proto::http::headers_t & trailers) noexcept = 0;
				/**
				 * @brief Метод отправки фрагмента тела ответа
				 *
				 * @param sid       идентификатор потока
				 * @param buffer    буфер фрагмента тела
				 * @param size      размер фрагмента тела
				 * @param endStream признак завершения ответа
				 * @return          количество октетов, принятых парсером
				 *
				 */
				virtual size_t sendDataImpl(const uint64_t sid, const void * buffer, const size_t size, const bool endStream) noexcept = 0;
				/**
				 * @brief Метод отправки заголовков ответа
				 *
				 * @param sid       идентификатор потока
				 * @param headers   заголовки ответа
				 * @param endStream признак завершения ответа
				 * @return          результат отправки
				 *
				 */
				virtual bool sendHeadersImpl(const uint64_t sid, const proto::http::headers_t & headers, const bool endStream) noexcept = 0;
			public:
				/**
				 * @brief Метод обработки получения октетов соединения
				 *
				 * @param buffer буфер входящих октетов
				 * @param size   размер буфера входящих октетов
				 *
				 */
				virtual void read(const uint8_t * buffer, const size_t size) noexcept = 0;
			public:
				/**
				 * @brief Метод отправки PING
				 *
				 * @param token токен проверки
				 * @return      признак постановки PING в отправку
				 *
				 */
				virtual bool ping(const uint64_t token) noexcept;
			public:
				/**
				 * @brief Метод обработки освобождения очереди отправки соединения
				 *
				 * @param room объём освободившейся очереди отправки
				 *
				 */
				virtual void available(const size_t room) noexcept;
				/**
				 * @brief Метод закрытия соединения фронта
				 *
				 * @param code   код закрытия
				 * @param reason причина закрытия
				 *
				 */
				virtual void close(const uint64_t code, string_view reason) noexcept;
				/**
				 * @brief Метод обработки готовности потока к отправке
				 *
				 * @param sid  идентификатор потока
				 * @param room объём доступного окна потока
				 *
				 */
				virtual void writable(const uint64_t sid, const size_t room) noexcept;
				/**
				 * @brief Метод обработки данных потока QUIC
				 *
				 * @param sid  идентификатор потока
				 * @param data данные потока
				 * @param fin  признак завершения потока
				 *
				 */
				virtual void stream(const uint64_t sid, const string & data, const bool fin) noexcept;
			public:
				/**
				 * @brief Метод назначения вытягивающего источника тела ответа
				 *
				 * @param sid    идентификатор потока
				 * @param source источник тела ответа
				 * @return       результат назначения
				 *
				 */
				bool dataSource(const uint64_t sid, const web_t::body_source_t & source) noexcept;
			public:
				/**
				 * @brief Метод завершения поточной отправки ответа
				 *
				 * @param sid идентификатор потока
				 * @return    результат завершения
				 *
				 */
				bool sendEnd(const uint64_t sid) noexcept;
				/**
				 * @brief Метод отправки трейлеров ответа
				 *
				 * @param sid      идентификатор потока
				 * @param trailers трейлеры ответа
				 * @return         результат отправки
				 *
				 */
				bool sendTrailers(const uint64_t sid, const proto::http::headers_t & trailers) noexcept;
				/**
				 * @brief Метод отправки заголовков ответа переключения протокола
				 *
				 * @param sid     идентификатор потока
				 * @param headers заголовки ответа
				 * @return        результат отправки
				 *
				 */
				bool sendUpgradeHeaders(const uint64_t sid, const proto::http::headers_t & headers) noexcept;
				/**
				 * @brief Метод отправки части тела ответа
				 *
				 * @param sid       идентификатор потока
				 * @param buffer    буфер части тела
				 * @param size      размер части тела
				 * @param endStream признак завершения ответа
				 * @return          результат отправки
				 *
				 */
				bool sendData(const uint64_t sid, const void * buffer, const size_t size, const bool endStream) noexcept;
				/**
				 * @brief Метод начала поточной отправки ответа
				 *
				 * @param sid       идентификатор потока
				 * @param headers   заголовки ответа
				 * @param endStream признак завершения ответа
				 * @return          результат отправки
				 *
				 */
				bool sendHeaders(const uint64_t sid, const proto::http::headers_t & headers, const bool endStream) noexcept;
				/**
				 * @brief Метод отправки ответа фиксированным буфером
				 *
				 * @param sid     идентификатор потока
				 * @param headers заголовки ответа
				 * @param buffer  буфер тела ответа
				 * @param size    размер тела ответа
				 * @return        результат отправки
				 *
				 */
				bool send(const uint64_t sid, const proto::http::headers_t & headers, const void * buffer, const size_t size) noexcept;
			public:
				/**
				 * @brief Метод получения разобранного адреса запроса
				 *
				 * @param sid идентификатор потока
				 * @return    разобранный адрес запроса
				 *
				 */
				uri_t requestURI(const uint64_t sid) const noexcept;
			public:
				/**
				 * @brief Метод получения собранного тела запроса
				 *
				 * @param sid идентификатор потока
				 * @return    тело запроса либо nullptr
				 *
				 */
				const vector <uint8_t> * body(const uint64_t sid) const noexcept;
			public:
				/**
				 * @brief Метод получения собранных заголовков запроса
				 *
				 * @param sid идентификатор потока
				 * @return    заголовки запроса либо nullptr
				 *
				 */
				const proto::http::headers_t * headers(const uint64_t sid) const noexcept;
				/**
				 * @brief Метод получения собранных трейлеров запроса
				 *
				 * @param sid идентификатор потока
				 * @return    трейлеры запроса либо nullptr
				 *
				 */
				const proto::http::headers_t * trailers(const uint64_t sid) const noexcept;
				/**
				 * @brief Метод получения провайдера запроса
				 *
				 * @param sid идентификатор потока
				 * @return    провайдер запроса либо nullptr
				 *
				 */
				const proto::http::provider_t * request(const uint64_t sid) const noexcept;
			public:
				/**
				 * @brief Конструктор класса сервера для работы с протоколом WebSocket
				 *
				 * @param server фасад сервера WEB
				 * @param eid    идентификатор события соединения
				 *
				 */
				explicit Front(web_t & server, const event::id_t eid) noexcept;
				/**
				 * @brief Деструктор класса сервера для работы с протоколом WebSocket
				 *
				 */
				virtual ~Front() noexcept;
		} front_t;
		/**
		 * @brief Класс протокольного фронта сервера HTTP/1.1
		 *
		 */
		typedef class web_t::Http1 : public front_t {
			private:
				// Признак переключения соединения на внешний протокол
				bool _upgraded;
			private:
				// Парсер HTTP/1.1 запроса клиента
				proto::http::parser_http_t _parser;
				// Парсер HTTP/1.1 ответа сервера
				proto::http::parser_http_t _response;
			private:
				/**
				 * @brief Метод назначения вытягивающего источника тела ответа
				 *
				 * @param state состояние запроса
				 * @return      результат назначения
				 *
				 */
				bool sourceImpl(state_t & state) noexcept override;
				/**
				 * @brief Метод отправки трейлеров ответа
				 *
				 * @param sid      идентификатор потока
				 * @param trailers трейлеры ответа
				 * @return         результат отправки
				 *
				 */
				bool sendTrailersImpl(const uint64_t sid, const proto::http::headers_t & trailers) noexcept override;
				/**
				 * @brief Метод отправки заголовков ответа
				 *
				 * @param sid       идентификатор потока
				 * @param headers   заголовки ответа
				 * @param endStream признак завершения ответа
				 * @return          результат отправки
				 *
				 */
				bool sendHeadersImpl(const uint64_t sid, const proto::http::headers_t & headers, const bool endStream) noexcept override;
				/**
				 * @brief Метод отправки фрагмента тела ответа
				 *
				 * @param sid       идентификатор потока
				 * @param buffer    буфер фрагмента тела
				 * @param size      размер фрагмента тела
				 * @param endStream признак завершения ответа
				 * @return          количество октетов, принятых парсером
				 *
				 */
				size_t sendDataImpl(const uint64_t sid, const void * buffer, const size_t size, const bool endStream) noexcept override;
			public:
				/**
				 * @brief Метод обработки освобождения очереди отправки соединения
				 *
				 * @param room объём освободившейся очереди отправки
				 *
				 */
				void available(const size_t room) noexcept override;
				/**
				 * @brief Метод обработки получения октетов соединения
				 *
				 * @param buffer буфер входящих октетов
				 * @param size   размер буфера входящих октетов
				 *
				 */
				void read(const uint8_t * buffer, const size_t size) noexcept override;
			public:
				/**
				 * @brief Конструктор класса протокольного фронта соединения HTTP/1.1
				 *
				 * @param server фасад сервера WEB
				 * @param eid    идентификатор события соединения
				 *
				 */
				explicit Http1(web_t & server, const event::id_t eid) noexcept;
				/**
				 * @brief Деструктор класса протокольного фронта соединения HTTP/1.1
				 *
				 */
				~Http1() noexcept override;
		} http1_t;
		/**
		 * @brief Класс протокольного фронта сервера HTTP/2
		 *
		 */
		typedef class web_t::Http2 : public front_t {
			private:
				// Парсер HTTP/2 запроса клиента
				proto::http::parser_http2_t _parser;
			private:
				/**
				 * @brief Метод назначения вытягивающего источника тела ответа
				 *
				 * @param state состояние запроса
				 * @return      результат назначения
				 *
				 */
				bool sourceImpl(state_t & state) noexcept override;
				/**
				 * @brief Метод отправки трейлеров ответа
				 *
				 * @param sid      идентификатор потока
				 * @param trailers трейлеры ответа
				 * @return         результат отправки
				 *
				 */
				bool sendTrailersImpl(const uint64_t sid, const proto::http::headers_t & trailers) noexcept override;
				/**
				 * @brief Метод отправки заголовков ответа
				 *
				 * @param sid       идентификатор потока
				 * @param headers   заголовки ответа
				 * @param endStream признак завершения ответа
				 * @return          результат отправки
				 *
				 */
				bool sendHeadersImpl(const uint64_t sid, const proto::http::headers_t & headers, const bool endStream) noexcept override;
				/**
				 * @brief Метод отправки фрагмента тела ответа
				 *
				 * @param sid       идентификатор потока
				 * @param buffer    буфер фрагмента тела
				 * @param size      размер фрагмента тела
				 * @param endStream признак завершения ответа
				 * @return          количество октетов, принятых парсером
				 *
				 */
				size_t sendDataImpl(const uint64_t sid, const void * buffer, const size_t size, const bool endStream) noexcept override;
			public:
				/**
				 * @brief Метод обработки получения октетов соединения
				 *
				 * @param buffer буфер входящих октетов
				 * @param size   размер буфера входящих октетов
				 *
				 */
				void read(const uint8_t * buffer, const size_t size) noexcept override;
				/**
				 * @brief Метод обработки готовности потока к отправке
				 *
				 * @param sid  идентификатор потока
				 * @param room объём доступного окна потока
				 *
				 */
				void writable(const uint64_t sid, const size_t room) noexcept override;
			public:
				/**
				 * @brief Метод отправки PING
				 *
				 * @param token токен проверки
				 * @return      признак постановки PING в отправку
				 *
				 */
				bool ping(const uint64_t token) noexcept override;
			public:
				/**
				 * @brief Конструктор класса протокольного фронта соединения HTTP/2
				 *
				 * @param server фасад сервера WEB
				 * @param eid    идентификатор события соединения
				 *
				 */
				explicit Http2(web_t & server, const event::id_t eid) noexcept;
				/**
				 * @brief Деструктор класса протокольного фронта соединения HTTP/2
				 *
				 */
				~Http2() noexcept override;
		} http2_t;
		/**
		 * @brief Класс протокольного фронта сервера HTTP/3
		 *
		 */
		typedef class web_t::Http3 : public front_t {
			private:
				// Флаг идущей досылки очередей потоков
				bool _draining;
			private:
				// Следующий идентификатор однонаправленного потока SCTP
				uint64_t _uni;
			private:
				// Парсер HTTP/3 запроса клиента
				proto::http::parser_http3_t _parser;
			private:
				/**
				 * @brief Метод проверки работы соединения по протоколу SCTP
				 *
				 * @return признак работы по протоколу SCTP
				 *
				 */
				bool sctp() const noexcept;
			private:
				/**
				 * @brief Метод открытия потока соединения
				 *
				 * @param uni признак однонаправленного потока
				 * @return    идентификатор открытого потока
				 *
				 */
				uint64_t openStream(const bool uni) noexcept;
			private:
				/**
				 * @brief Метод обработки исходящих октетов потока HTTP/3
				 *
				 * @param sid    идентификатор потока
				 * @param buffer буфер октетов
				 * @param size   размер буфера октетов
				 * @param fin    признак завершения потока
				 *
				 */
				void write(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept;
				/**
				 * @brief Метод отправки октетов потока в транспорт
				 *
				 * @param sid    идентификатор потока
				 * @param buffer буфер октетов
				 * @param size   размер буфера октетов
				 * @param fin    признак завершения потока
				 * @return       количество принятых октетов
				 *
				 */
				size_t transport(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept;
			private:
				/**
				 * @brief Метод назначения вытягивающего источника тела ответа
				 *
				 * @param state состояние запроса
				 * @return      результат назначения
				 *
				 */
				bool sourceImpl(state_t & state) noexcept override;
				/**
				 * @brief Метод отправки трейлеров ответа
				 *
				 * @param sid      идентификатор потока
				 * @param trailers трейлеры ответа
				 * @return         результат отправки
				 *
				 */
				bool sendTrailersImpl(const uint64_t sid, const proto::http::headers_t & trailers) noexcept override;
				/**
				 * @brief Метод отправки заголовков ответа
				 *
				 * @param sid       идентификатор потока
				 * @param headers   заголовки ответа
				 * @param endStream признак завершения ответа
				 * @return          результат отправки
				 *
				 */
				bool sendHeadersImpl(const uint64_t sid, const proto::http::headers_t & headers, const bool endStream) noexcept override;
				/**
				 * @brief Метод отправки фрагмента тела ответа
				 *
				 * @param sid       идентификатор потока
				 * @param buffer    буфер фрагмента тела
				 * @param size      размер фрагмента тела
				 * @param endStream признак завершения ответа
				 * @return          количество октетов, принятых парсером
				 *
				 */
				size_t sendDataImpl(const uint64_t sid, const void * buffer, const size_t size, const bool endStream) noexcept override;
			public:
				/**
				 * @brief Метод обработки освобождения очереди отправки соединения
				 *
				 * @param room объём освободившейся очереди отправки
				 *
				 */
				void available(const size_t room) noexcept override;
				/**
				 * @brief Метод обработки получения октетов соединения
				 *
				 * @param buffer буфер входящих октетов
				 * @param size   размер буфера входящих октетов
				 *
				 */
				void read(const uint8_t * buffer, const size_t size) noexcept override;
				/**
				 * @brief Метод обработки готовности потока к отправке
				 *
				 * @param sid  идентификатор потока
				 * @param room объём доступного окна потока
				 *
				 */
				void writable(const uint64_t sid, const size_t room) noexcept override;
				/**
				 * @brief Метод обработки данных потока QUIC
				 *
				 * @param sid  идентификатор потока
				 * @param data данные потока
				 * @param fin  признак завершения потока
				 *
				 */
				void stream(const uint64_t sid, const string & data, const bool fin) noexcept override;
			public:
				/**
				 * @brief Метод отправки PING
				 *
				 * @param token токен проверки
				 * @return      признак постановки PING в отправку
				 *
				 */
				bool ping(const uint64_t token) noexcept override;
				/**
				 * @brief Метод закрытия соединения фронта
				 *
				 * @param code   код закрытия
				 * @param reason причина закрытия
				 *
				 */
				void close(const uint64_t code, string_view reason) noexcept override;
			public:
				/**
				 * @brief Конструктор класса протокольного фронта соединения HTTP/3
				 *
				 * @param server фасад сервера WEB
				 * @param eid    идентификатор события соединения
				 *
				 */
				explicit Http3(web_t & server, const event::id_t eid) noexcept;
				/**
				 * @brief Деструктор класса протокольного фронта соединения HTTP/3
				 *
				 */
				~Http3() noexcept override;
		} http3_t;
	};
};

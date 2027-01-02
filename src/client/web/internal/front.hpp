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
 * @brief Заголовочный файл протокольных фронтов клиентского фасада WEB (HTTP)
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
#include "../../../../include/client/web.hpp"
#include "../../../../include/unit/timer.hpp"
#include "../../../../include/compressor/stream.hpp"
#include "../../../../include/proto/http/parser/http1/http.hpp"
#include "../../../../include/proto/http/parser/http2/http.hpp"
#include "../../../../include/proto/http/parser/http3/http.hpp"

/**
 * Объявляем классы протокольных фронтов клиента
 */
namespace awh {
	/**
	 * Используем стандартное пространство имён
	 */
	using namespace std;

	/**
	 * @brief Пространство имён клиентских фасадов
	 *
	 */
	namespace client {
		/**
		 * @brief Класс базового протокольного фронта клиента WEB
		 *
		 * @details Хранит состояния запросов по идентификаторам, общий разбор ответов,
		 *          декодирование тела и повторную отправку при перенаправлениях.
		 *
		 */
		typedef class web_t::Front {
			protected:
				/**
				 * @brief Состояние одного запроса клиента
				 *
				 */
				typedef struct State {
					// Признак отложенного завершения потока HTTP/3
					bool wirefin;
					// Признак выполняемой в данный момент досылки очереди тела
					bool flushing;
					// Признак активного потокового декодирования тела ответа
					bool decoding;
					// Признак передачи конца тела в коллбэк
					bool bodyEnded;
					// Признак повторной отправки после вызова авторизации
					bool authRetry;
					// Признак завершения запроса
					bool completed;
					// Признак назначенного вытягивающего источника
					bool hasSource;
					// Признак завершения запроса после опустошения очереди тела
					bool pendingEnd;
					// Признак выполненной повторной отправки после вызова авторизации
					bool authRetried;
					// Признак прерывания ответа перенаправлением
					bool redirecting;
					// Признак перенаправления с переподключением к другому origin
					bool retargeting;
					// Признак полученных заголовков ответа
					bool headersDone;
					// Признак привязки запроса к транспортному потоку
					bool streamBound;
					// Признак отказа потокового декодирования тела ответа
					bool decodeFailed;
					// Признак запущенного переподключения к другому origin
					bool reconnecting;
					// Признак воспроизводимости тела запроса при перенаправлении
					bool reproducible;
					// Признак полученных трейлеров ответа
					bool trailersDone;
					// Количество выполненных перенаправлений в цепочке
					uint8_t redirects;
					// Код перенаправления
					uint16_t redirectCode;
					// Идентификатор запроса в фасаде
					uint64_t rid;
					// Идентификатор транспортного потока запроса
					uint64_t stream;
					// Смещение уже принятой части очереди тела запроса
					size_t pendingOffset;
					// Разобранный адрес запроса
					uri_t uri;
					// Источник тела запроса для вытягивающей отправки
					web_t::body_source_t source;
					// Трейлеры ответа сервера
					proto::http::headers_t trailers;
					// Заголовки исходного запроса с провайдером
					proto::http::headers_t requestHeaders;
					// Заголовки ответа сервера
					proto::http::headers_t responseHeaders;
					// Адрес перенаправления
					string redirectLocation;
					// Проводный буфер потока HTTP/3, не принятый транспортом QUIC
					vector <uint8_t> wire;
					// Собранное декодированное тело ответа
					vector <uint8_t> body;
					// Сырое тело ответа до декодирования
					vector <uint8_t> rawBody;
					// Очередь октетов тела запроса, не принятых парсером
					vector <uint8_t> pending;
					// Тело исходного запроса для повторов
					vector <uint8_t> requestBody;
					// Потоковые декодеры слоёв кодирования тела ответа
					vector <compressor::stream_t> decoders;
					// Провайдер исходного запроса
					unique_ptr <proto::http::request_t> request;
					// Провайдер ответа сервера
					unique_ptr <proto::http::response_t> response;
					/**
					 * @brief Конструктор структуры состояния буфера DATA
					 *
					 */
					explicit State() noexcept;
				} state_t;
			protected:
				// Фасад клиента WEB, которому принадлежит соединение
				web_t & _client;
			protected:
				// Идентификатор очередного запроса
				uint64_t _nextRid;
			protected:
				// Таймер отложенного переподключения к другому origin
				unit::timer_t _timer;
			protected:
				// Очередь недосланных транспортом октетов
				vector <uint8_t> _outgoing;
			protected:
				// Соответствие транспортных потоков идентификаторам запросов
				unordered_map <uint64_t, uint64_t> _routes;
				// Состояния запросов по идентификаторам
				unordered_map <uint64_t, unique_ptr <state_t>> _requests;
			protected:
				/**
				 * @brief Метод получения идентификатора запроса по транспортному потоку
				 *
				 * @param sid идентификатор транспортного потока
				 * @return    идентификатор запроса
				 *
				 */
				uint64_t route(const uint64_t sid) const noexcept;
			protected:
				/**
				 * @brief Метод поиска состояния запроса
				 *
				 * @param rid идентификатор запроса
				 * @return    состояние запроса либо nullptr
				 *
				 */
				state_t * state(const uint64_t rid) noexcept;
				/**
				 * @brief Метод поиска состояния запроса по константному указателю
				 *
				 * @param rid идентификатор запроса
				 * @return    состояние запроса либо nullptr
				 *
				 */
				const state_t * state(const uint64_t rid) const noexcept;
			protected:
				/**
				 * @brief Метод декодирования собранного тела ответа
				 *
				 * @param state состояние запроса
				 * @return      признак успешного декодирования
				 *
				 */
				bool decode(state_t & state) noexcept;
				/**
				 * @brief Метод сброса состояния ответа перед повторным запросом
				 *
				 * @param state состояние запроса
				 *
				 */
				void restore(state_t & state) noexcept;
				/**
				 * @brief Метод досылки очереди тела запроса
				 *
				 * @param state состояние запроса
				 * @return      признак сохранения недосланных данных
				 *
				 */
				bool flushData(state_t & state) noexcept;
				/**
				 * @brief Метод запуска потокового декодирования тела ответа
				 *
				 * @param state состояние запроса
				 * @return      признак включения потокового декодирования
				 *
				 */
				bool startDecoders(state_t & state) noexcept;
				/**
				 * @brief Метод завершения потокового декодирования тела ответа
				 *
				 * @param state состояние запроса
				 * @return      признак успешного завершения декодирования
				 *
				 */
				bool finishDecoders(state_t & state) noexcept;
				/**
				 * @brief Метод подачи октетов тела ответа потоковым декодерам
				 *
				 * @param state  состояние запроса
				 * @param data   буфер октетов тела ответа
				 * @param size   размер буфера октетов тела ответа
				 * @return       признак успешного декодирования
				 *
				 */
				bool feedDecoders(state_t & state, const uint8_t * data, const size_t size) noexcept;
			protected:
				/**
				 * @brief Метод завершения разбора ответа сервера
				 *
				 * @param rid идентификатор запроса
				 *
				 */
				void complete(const uint64_t rid) noexcept;
				/**
				 * @brief Метод запуска перенаправления после завершения ответа
				 *
				 * @param rid идентификатор запроса
				 * @return    признак запущенного перенаправления
				 *
				 */
				bool redirect(const uint64_t rid) noexcept;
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
				 * @param state состояние запроса
				 *
				 */
				void debugResponse(const state_t & state) noexcept;
				/**
				 * @brief Метод вывода тела ответа в стандартный поток вывода
				 *
				 * @param state состояние запроса
				 *
				 */
				void debugResponseBody(const state_t & state) noexcept;
				/**
				 * @brief Метод вывода тела запроса в стандартный поток вывода
				 *
				 * @param buffer буфер тела запроса
				 * @param size   размер буфера тела запроса
				 *
				 */
				void debugRequestBody(const void * buffer, const size_t size) noexcept;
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
				 * @brief Метод подготовки заголовков запроса к отправке
				 *
				 * @param state состояние запроса
				 * @return      результат подготовки заголовков
				 *
				 */
				bool prepareHeaders(state_t & state) noexcept;
				/**
				 * @brief Метод копирования заголовков запроса с клонированием провайдера
				 *
				 * @param headers заголовки исходного запроса
				 * @param state   состояние запроса
				 * @return        результат копирования
				 *
				 */
				bool apply(const proto::http::headers_t & headers, state_t & state) noexcept;
				/**
				 * @brief Метод формирования заголовков HTTP-авторизации запроса
				 *
				 * @param state     состояние запроса
				 * @param challenge вызов авторизации сервера
				 * @return          признак успешного формирования заголовков
				 *
				 */
				bool authenticate(state_t & state, const string_view challenge = "") noexcept;
				/**
				 * @brief Метод разбора и подготовки адреса запроса
				 *
				 * @param headers заголовки запроса с провайдером
				 * @param state   состояние подготавливаемого запроса
				 * @return        результат подготовки
				 *
				 */
				bool prepare(const proto::http::headers_t & headers, state_t & state) noexcept;
			protected:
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
				 * @brief Метод обработки фрагмента тела ответа сервера
				 *
				 * @param rid       идентификатор запроса
				 * @param buffer    буфер фрагмента тела
				 * @param size      размер фрагмента тела
				 * @param endStream признак завершения тела
				 * @return          результат обработки
				 *
				 */
				bool data(const uint64_t rid, const void * buffer, const size_t size, const bool endStream) noexcept;
				/**
				 * @brief Метод обработки провайдера заголовков ответа сервера
				 *
				 * @param rid       идентификатор запроса
				 * @param provider  провайдер ответа либо nullptr для трейлеров
				 * @param endStream признак завершения сообщения
				 * @return          результат обработки
				 *
				 */
				bool provider(const uint64_t rid, const proto::http::provider_t * provider, const bool endStream) noexcept;
				/**
				 * @brief Метод обработки фазы разбора ответа сервера
				 *
				 * @param rid   идентификатор запроса
				 * @param phase фаза разбора
				 * @param part  часть сообщения
				 * @return      результат обработки
				 *
				 */
				bool phase(const uint64_t rid, const proto::http::parser_t::phase_t phase, const proto::http::parser_t::part_t part) noexcept;
				/**
				 * @brief Метод обработки заголовка ответа сервера
				 *
				 * @param rid   идентификатор запроса
				 * @param name  имя заголовка
				 * @param value значение заголовка
				 * @param part  часть сообщения
				 * @return      результат обработки
				 *
				 */
				bool header(const uint64_t rid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept;
			protected:
				/**
				 * @brief Метод сброса состояния парсера после завершения сообщения
				 *
				 */
				virtual void resetMessage() noexcept;
			protected:
				/**
				 * @brief Метод выделения идентификатора нового запроса
				 *
				 * @return идентификатор запроса (ноль при отказе)
				 *
				 */
				virtual uint64_t allocate() noexcept = 0;
				/**
				 * @brief Метод назначения вытягивающего источника тела запроса
				 *
				 * @param state состояние запроса
				 * @return      результат назначения
				 *
				 */
				virtual bool sourceImpl(state_t & state) noexcept = 0;
			protected:
				/**
				 * @brief Метод отправки заголовков запроса
				 *
				 * @param state     состояние запроса
				 * @param endStream признак завершения запроса
				 * @return          результат отправки
				 *
				 */
				virtual bool sendHeadersImpl(state_t & state, const bool endStream) noexcept = 0;
				/**
				 * @brief Метод отправки трейлеров запроса
				 *
				 * @param state    состояние запроса
				 * @param trailers трейлеры запроса
				 * @return         результат отправки
				 *
				 */
				virtual bool sendTrailersImpl(state_t & state, const proto::http::headers_t & trailers) noexcept = 0;
				/**
				 * @brief Метод отправки фрагмента тела запроса
				 *
				 * @param state     состояние запроса
				 * @param buffer    буфер фрагмента тела
				 * @param size      размер фрагмента тела
				 * @param endStream признак завершения запроса
				 * @return          количество октетов, принятых парсером
				 *
				 */
				virtual size_t sendDataImpl(state_t & state, const void * buffer, const size_t size, const bool endStream) noexcept = 0;
			public:
				/**
				 * @brief Метод начала обмена по протоколу фронта
				 *
				 * @return результат начала обмена
				 *
				 */
				virtual bool start() noexcept = 0;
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
				 * @brief Метод подготовки фронта к работе поверх нового соединения
				 *
				 */
				virtual void reconnect() noexcept;
			public:
				/**
				 * @brief Метод обработки освобождения очереди отправки соединения
				 *
				 * @param room объём освободившейся очереди отправки
				 *
				 */
				virtual void available(const size_t room) noexcept;
			public:
				/**
				 * @brief Метод отправки PING
				 *
				 * @param token токен проверки
				 * @return      признак постановки PING к отправке
				 *
				 */
				virtual bool ping(const uint64_t token) noexcept;
				/**
				 * @brief Метод закрытия соединения фронта
				 *
				 * @param code   код закрытия
				 * @param reason причина закрытия
				 *
				 */
				virtual void close(const uint64_t code, string_view reason) noexcept;
			public:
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
				 * @brief Метод возобновления отложенного перенаправления после переподключения
				 *
				 */
				void resume() noexcept;
				/**
				 * @brief Метод проверки наличия незавершённых запросов
				 *
				 * @return признак наличия незавершённых запросов
				 *
				 */
				bool pending() const noexcept;
			public:
				/**
				 * @brief Метод переноса состояний запросов из прежнего фронта при смене протокола
				 *
				 * @param previous прежний протокольный фронт соединения
				 *
				 */
				void adopt(Front & previous) noexcept;
			public:
				/**
				 * @brief Метод завершения отложенного перенаправления при отказе переподключения
				 *
				 */
				void retargetFailed() noexcept;
				/**
				 * @brief Метод запуска отложенного переподключения к другому origin
				 *
				 * @param tid идентификатор сработавшего таймера
				 *
				 */
				void retargetPending(const event::id_t tid) noexcept;
			public:
				/**
				 * @brief Метод начала поточной отправки запроса
				 *
				 * @param headers   заголовки запроса
				 * @param endStream признак завершения запроса
				 * @return          идентификатор запроса
				 *
				 */
				uint64_t sendHeaders(const proto::http::headers_t & headers, const bool endStream) noexcept;
				/**
				 * @brief Метод отправки запроса фиксированным буфером
				 *
				 * @param headers заголовки запроса
				 * @param buffer  буфер тела запроса
				 * @param size    размер тела запроса
				 * @return        идентификатор запроса
				 *
				 */
				uint64_t send(const proto::http::headers_t & headers, const void * buffer, const size_t size) noexcept;
			public:
				/**
				 * @brief Метод завершения поточной отправки запроса
				 *
				 * @param rid идентификатор запроса
				 * @return    результат завершения
				 *
				 */
				bool sendEnd(const uint64_t rid) noexcept;
				/**
				 * @brief Метод отправки трейлеров запроса
				 *
				 * @param rid      идентификатор запроса
				 * @param trailers трейлеры запроса
				 * @return         результат отправки
				 *
				 */
				bool sendTrailers(const uint64_t rid, const proto::http::headers_t & trailers) noexcept;
				/**
				 * @brief Метод отправки части тела запроса
				 *
				 * @param rid       идентификатор запроса
				 * @param buffer    буфер части тела
				 * @param size      размер части тела
				 * @param endStream признак завершения запроса
				 * @return          результат отправки
				 *
				 */
				bool sendData(const uint64_t rid, const void * buffer, const size_t size, const bool endStream) noexcept;
			public:
				/**
				 * @brief Метод назначения вытягивающего источника тела запроса
				 *
				 * @param rid    идентификатор запроса
				 * @param source источник тела запроса
				 * @return       результат назначения
				 *
				 */
				bool dataSource(const uint64_t rid, const web_t::body_source_t & source) noexcept;
			public:
				/**
				 * @brief Метод получения разобранного адреса запроса
				 *
				 * @param rid идентификатор запроса
				 * @return    разобранный адрес запроса
				 *
				 */
				uri_t requestURI(const uint64_t rid) const noexcept;
			public:
				/**
				 * @brief Метод получения собранного тела ответа
				 *
				 * @param rid идентификатор запроса
				 * @return    тело ответа либо nullptr
				 *
				 */
				const vector <uint8_t> * body(const uint64_t rid) const noexcept;
			public:
				/**
				 * @brief Метод получения собранных заголовков ответа
				 *
				 * @param rid идентификатор запроса
				 * @return    заголовки ответа либо nullptr
				 *
				 */
				const proto::http::headers_t * headers(const uint64_t rid) const noexcept;
				/**
				 * @brief Метод получения собранных трейлеров ответа
				 *
				 * @param rid идентификатор запроса
				 * @return    трейлеры ответа либо nullptr
				 *
				 */
				const proto::http::headers_t * trailers(const uint64_t rid) const noexcept;
				/**
				 * @brief Метод получения провайдера ответа
				 *
				 * @param rid идентификатор запроса
				 * @return    провайдер ответа либо nullptr
				 *
				 */
				const proto::http::provider_t * response(const uint64_t rid) const noexcept;
			public:
				/**
				 * @brief Конструктор класса сервера для работы с протоколом WebSocket
				 *
				 * @param client фасад клиента WEB
				 *
				 */
				explicit Front(web_t & client) noexcept;
				/**
				 * @brief Деструктор класса сервера для работы с протоколом WebSocket
				 *
				 */
				virtual ~Front() noexcept;
		} front_t;
		/**
		 * @brief Класс протокольного фронта клиента HTTP/1.1
		 *
		 */
		typedef class web_t::Http1 : public front_t {
			private:
				// Идентификатор активного запроса соединения
				uint64_t _active;
			private:
				// Парсер HTTP/1.1 ответа сервера
				proto::http::parser_http_t _parser;
				// Парсер HTTP/1.1 запроса клиента
				proto::http::parser_http_t _request;
			private:
				/**
				 * @brief Метод выделения идентификатора нового запроса
				 *
				 * @return идентификатор запроса
				 *
				 */
				uint64_t allocate() noexcept override;
			private:
				/**
				 * @brief Метод сброса парсера после завершения сообщения
				 *
				 */
				void resetMessage() noexcept override;
			private:
				/**
				 * @brief Метод назначения вытягивающего источника тела запроса
				 *
				 * @param state состояние запроса
				 * @return      результат назначения
				 *
				 */
				bool sourceImpl(state_t & state) noexcept override;
				/**
				 * @brief Метод отправки заголовков запроса
				 *
				 * @param state     состояние запроса
				 * @param endStream признак завершения запроса
				 * @return          результат отправки
				 *
				 */
				bool sendHeadersImpl(state_t & state, const bool endStream) noexcept override;
				/**
				 * @brief Метод отправки трейлеров запроса
				 *
				 * @param state    состояние запроса
				 * @param trailers трейлеры запроса
				 * @return         результат отправки
				 *
				 */
				bool sendTrailersImpl(state_t & state, const proto::http::headers_t & trailers) noexcept override;
				/**
				 * @brief Метод отправки фрагмента тела запроса
				 *
				 * @param state     состояние запроса
				 * @param buffer    буфер фрагмента тела
				 * @param size      размер фрагмента тела
				 * @param endStream признак завершения запроса
				 * @return          количество октетов, принятых парсером
				 *
				 */
				size_t sendDataImpl(state_t & state, const void * buffer, const size_t size, const bool endStream) noexcept override;
			public:
				/**
				 * @brief Метод начала обмена по протоколу фронта
				 *
				 * @return результат начала обмена
				 *
				 */
				bool start() noexcept override;
			public:
				/**
				 * @brief Метод подготовки фронта HTTP/1.1 к работе поверх нового соединения
				 *
				 */
				void reconnect() noexcept override;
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
				 * @param client фасад клиента WEB
				 *
				 */
				explicit Http1(web_t & client) noexcept;
				/**
				 * @brief Деструктор класса протокольного фронта соединения HTTP/1.1
				 *
				 */
				~Http1() noexcept override;
		} http1_t;
		/**
		 * @brief Класс протокольного фронта клиента HTTP/2
		 *
		 */
		typedef class web_t::Http2 : public front_t {
			private:
				// Парсер HTTP/2 ответа сервера
				proto::http::parser_http2_t _parser;
			private:
				/**
				 * @brief Метод выделения идентификатора нового запроса
				 *
				 * @return идентификатор потока запроса
				 *
				 */
				uint64_t allocate() noexcept override;
			private:
				/**
				 * @brief Метод назначения вытягивающего источника тела запроса
				 *
				 * @param state состояние запроса
				 * @return      результат назначения
				 *
				 */
				bool sourceImpl(state_t & state) noexcept override;
				/**
				 * @brief Метод отправки заголовков запроса
				 *
				 * @param state     состояние запроса
				 * @param endStream признак завершения запроса
				 * @return          результат отправки
				 *
				 */
				bool sendHeadersImpl(state_t & state, const bool endStream) noexcept override;
				/**
				 * @brief Метод отправки трейлеров запроса
				 *
				 * @param state    состояние запроса
				 * @param trailers трейлеры запроса
				 * @return         результат отправки
				 *
				 */
				bool sendTrailersImpl(state_t & state, const proto::http::headers_t & trailers) noexcept override;
				/**
				 * @brief Метод отправки фрагмента тела запроса
				 *
				 * @param state     состояние запроса
				 * @param buffer    буфер фрагмента тела
				 * @param size      размер фрагмента тела
				 * @param endStream признак завершения запроса
				 * @return          количество октетов, принятых парсером
				 *
				 */
				size_t sendDataImpl(state_t & state, const void * buffer, const size_t size, const bool endStream) noexcept override;
			public:
				/**
				 * @brief Метод начала обмена по протоколу фронта
				 *
				 * @return результат начала обмена
				 *
				 */
				bool start() noexcept override;
			public:
				/**
				 * @brief Метод подготовки фронта HTTP/2 к работе поверх нового соединения
				 *
				 */
				void reconnect() noexcept override;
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
				 * @brief Конструктор класса протокольного фронта соединения HTTP/2
				 *
				 * @param client фасад клиента WEB
				 *
				 */
				explicit Http2(web_t & client) noexcept;
				/**
				 * @brief Деструктор класса протокольного фронта соединения HTTP/2
				 *
				 */
				~Http2() noexcept override;
		} http2_t;
		/**
		 * @brief Класс протокольного фронта клиента HTTP/3
		 *
		 */
		typedef class web_t::Http3 : public front_t {
			private:
				// Флаг идущей досылки очередей потоков
				bool _draining;
			private:
				// Следующий идентификатор однонаправленного потока SCTP
				uint64_t _uni;
				// Следующий идентификатор двунаправленного потока SCTP
				uint64_t _bidi;
			private:
				// Парсер HTTP/3 ответа сервера
				unique_ptr <proto::http::parser_http3_t> _parser;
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
				 * @brief Метод создания парсера HTTP/3 и назначения его коллбэков
				 *
				 */
				void prepareParser() noexcept;
			private:
				/**
				 * @brief Метод выделения идентификатора нового запроса
				 *
				 * @return идентификатор потока запроса
				 *
				 */
				uint64_t allocate() noexcept override;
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
				 * @brief Метод назначения вытягивающего источника тела запроса
				 *
				 * @param state состояние запроса
				 * @return      результат назначения
				 *
				 */
				bool sourceImpl(state_t & state) noexcept override;
				/**
				 * @brief Метод отправки заголовков запроса
				 *
				 * @param state     состояние запроса
				 * @param endStream признак завершения запроса
				 * @return          результат отправки
				 *
				 */
				bool sendHeadersImpl(state_t & state, const bool endStream) noexcept override;
				/**
				 * @brief Метод отправки трейлеров запроса
				 *
				 * @param state    состояние запроса
				 * @param trailers трейлеры запроса
				 * @return         результат отправки
				 *
				 */
				bool sendTrailersImpl(state_t & state, const proto::http::headers_t & trailers) noexcept override;
				/**
				 * @brief Метод отправки фрагмента тела запроса
				 *
				 * @param state     состояние запроса
				 * @param buffer    буфер фрагмента тела
				 * @param size      размер фрагмента тела
				 * @param endStream признак завершения запроса
				 * @return          количество октетов, принятых парсером
				 *
				 */
				size_t sendDataImpl(state_t & state, const void * buffer, const size_t size, const bool endStream) noexcept override;
			public:
				/**
				 * @brief Метод начала обмена по протоколу фронта
				 *
				 * @return результат начала обмена
				 *
				 */
				bool start() noexcept override;
			public:
				/**
				 * @brief Метод подготовки фронта HTTP/3 к работе поверх нового соединения
				 *
				 */
				void reconnect() noexcept override;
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
				 * @brief Конструктор класса протокольного фронта соединения HTTP/3
				 *
				 * @param client фасад клиента WEB
				 *
				 */
				explicit Http3(web_t & client) noexcept;
				/**
				 * @brief Деструктор класса протокольного фронта соединения HTTP/3
				 *
				 */
				~Http3() noexcept override;
		} http3_t;
	};
};

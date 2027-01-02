/**
 * @file front.hpp
 * @date 2026-12-09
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
 * @brief Заголовочный файл протокольных фронтов соединений серверного фасада WebSocket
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
#include "../../../../include/server/websocket.hpp"
#include "../../../../include/proto/http/parser/http1/http.hpp"
#include "../../../../include/proto/http/parser/http2/http.hpp"
#include "../../../../include/proto/http/parser/http3/http.hpp"

/**
 * Объявляем классы протокольных фронтов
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
		 * @brief Класс базового протокольного фронта соединения WebSocket
		 *
		 * @details Хранит общее для всех транспортов состояние сессий по идентификаторам
		 *          потоков и разбор кадров RFC 6455. Без наследника обслуживает SCTP,
		 *          где кадры идут напрямую без рукопожатия HTTP.
		 *
		 */
		typedef class websocket_t::Front {
			protected:
				// Признак выполняемой досылки очереди отправки
				bool _flushing;
			protected:
				// Идентификатор события соединения
				event::id_t _eid;
			protected:
				// Идентификатор последнего отправленного пинга
				uint64_t _pingSeq;
			protected:
				// Фасад сервера WebSocket, которому принадлежит соединение
				websocket_t & _server;
			protected:
				// Состояния сессий WebSocket по идентификаторам потоков
				unordered_map <uint64_t, peer_t> _streams;
			protected:
				/**
				 * @brief Метод поиска состояния сессии
				 *
				 * @param sid идентификатор потока, ноль для единственной сессии соединения
				 * @return    состояние сессии либо nullptr
				 *
				 */
				peer_t * state(const uint64_t sid) noexcept;
			protected:
				/**
				 * @brief Метод проверки HTTP-авторизации переключения протокола
				 *
				 * @param peer состояние сессии
				 * @return     результат проверки учётных данных
				 *
				 */
				bool authorize(peer_t & peer) noexcept;
				/**
				 * @brief Метод проверки запроса рукопожатия WebSocket
				 *
				 * @param peer состояние сессии
				 * @return     результат проверки запроса
				 *
				 */
				bool handshake(peer_t & peer) noexcept;
				/**
				 * @brief Метод диспетчеризации разобранного кадра WebSocket
				 *
				 * @param sid  идентификатор потока
				 * @param peer состояние сессии
				 * @return     признак продолжения разбора потока
				 *
				 */
				bool dispatch(const uint64_t sid, peer_t & peer) noexcept;
			protected:
				/**
				 * @brief Метод вывода HTTP-сообщения рукопожатия в стандартный поток вывода
				 *
				 * @param banner заголовок направления сообщения
				 * @param text   текст HTTP-сообщения
				 *
				 */
				static void debug(const string & banner, const string & text) noexcept;
			protected:
				/**
				 * @brief Метод вывода ответа рукопожатия по псевдозаголовку статуса
				 *
				 * @param version версия HTTP протокола
				 * @param fields  заголовки ответа с псевдозаголовком статуса
				 *
				 */
				void debugResponse(const string & version, const proto::http::headers_t & fields) noexcept;
				/**
				 * @brief Метод вывода ответа рукопожатия в стандартный поток вывода
				 *
				 * @param version версия HTTP протокола
				 * @param code    код состояния ответа
				 * @param message сообщение ответа
				 * @param fields  заголовки ответа
				 *
				 */
				void debugResponse(const string & version, const uint16_t code, const string & message, const proto::http::headers_t & fields) noexcept;
			protected:
				/**
				 * @brief Метод вывода запроса рукопожатия в стандартный поток вывода
				 *
				 * @param version версия HTTP протокола
				 * @param method  метод запроса
				 * @param url     адрес запроса
				 * @param fields  заголовки запроса
				 *
				 */
				void debugRequest(const string & version, const string & method, const string & url, const proto::http::headers_t & fields) noexcept;
				/**
				 * @brief Метод вывода кадра WebSocket в стандартный поток вывода
				 *
				 * @param banner  заголовок направления кадра
				 * @param opcode  код операции кадра
				 * @param payload полезная нагрузка кадра
				 * @param fin     признак завершающего кадра
				 *
				 */
				void debugFrame(const string & banner, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept;
			protected:
				/**
				 * @brief Метод сборки полезной нагрузки кадра закрытия
				 *
				 * @param code   код закрытия соединения
				 * @param reason причина закрытия соединения
				 * @return       полезная нагрузка кадра закрытия
				 *
				 */
				static vector <uint8_t> closePayload(const uint64_t code, string_view reason) noexcept;
			protected:
				/**
				 * @brief Метод досылки очереди отправки сессии
				 *
				 * @param sid  идентификатор потока
				 * @param peer состояние сессии
				 *
				 */
				void flush(const uint64_t sid, peer_t & peer) noexcept;
				/**
				 * @brief Метод разбора кадров WebSocket из октетов потока
				 *
				 * @param sid  идентификатор потока
				 * @param peer состояние сессии
				 * @param data буфер разбираемых октетов
				 * @param size размер буфера разбираемых октетов
				 *
				 */
				void parse(const uint64_t sid, peer_t & peer, const uint8_t * data, const size_t size) noexcept;
				/**
				 * @brief Метод сборки заголовков ответа рукопожатия
				 *
				 * @param headers заголовки ответа с провайдером response_t
				 * @param sid     идентификатор потока
				 * @param peer    состояние сессии
				 *
				 */
				void responseHeaders(proto::http::headers_t & headers, const uint64_t sid, const peer_t & peer) noexcept;
			public:
				/**
				 * @brief Метод отправки кадра PING всем активным сессиям соединения
				 *
				 * @param buffer буфер полезной нагрузки кадра
				 * @param size   размер буфера полезной нагрузки кадра
				 * @return       результат отправки хотя бы одной сессии
				 *
				 */
				bool broadcast(const void * buffer, const size_t size) noexcept;
				/**
				 * @brief Метод таймера проверки живости сессий соединения
				 *
				 * @param interval интервал отправки пингов в миллисекундах
				 * @param waitPong время ожидания ответа на пинг в миллисекундах
				 * @param sid      идентификатор потерявшей живость сессии
				 * @return         признак обнаружения потерявшей живость сессии
				 *
				 */
				bool pinging(const uint32_t interval, const uint32_t waitPong, uint64_t & sid) noexcept;
			public:
				/**
				 * @brief Метод открытия состояния сессии
				 *
				 * @param sid     идентификатор потока, ноль для единственной сессии соединения
				 * @param framing способ кадрирования транспорта
				 * @return        состояние сессии
				 *
				 */
				peer_t & open(const uint64_t sid, const proto::websocket_t::framing_t framing) noexcept;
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
				 * @brief Метод завершения сессии после принятого кадра закрытия
				 *
				 * @param sid  идентификатор потока
				 * @param code код закрытия соединения
				 *
				 */
				virtual void drop(const uint64_t sid, const uint64_t code) noexcept;
				/**
				 * @brief Метод обработки получения данных соединения
				 *
				 * @param buffer буфер входящих данных
				 * @param size   размер буфера входящих данных
				 *
				 */
				virtual void read(const uint8_t * buffer, const size_t size) noexcept;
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
				 * @param sid  идентификатор потока QUIC
				 * @param data данные потока
				 * @param fin  признак завершения потока
				 *
				 */
				virtual void stream(const uint64_t sid, const string & data, const bool fin) noexcept;
			public:
				/**
				 * @brief Метод отправки кадра PING сессии
				 *
				 * @param sid    идентификатор потока
				 * @param buffer буфер полезной нагрузки кадра
				 * @param size   размер буфера полезной нагрузки кадра
				 * @return       результат отправки кадра
				 *
				 */
				virtual bool ping(const uint64_t sid, const void * buffer, const size_t size) noexcept;
			public:
				/**
				 * @brief Метод закрытия сессии кадром закрытия
				 *
				 * @param sid    идентификатор потока
				 * @param code   код закрытия соединения
				 * @param reason причина закрытия соединения
				 *
				 */
				virtual void close(const uint64_t sid, const uint64_t code, string_view reason) noexcept;
			public:
				/**
				 * @brief Метод отправки сообщения сессии
				 *
				 * @param sid    идентификатор потока
				 * @param buffer буфер данных сообщения
				 * @param size   размер буфера данных сообщения
				 * @param text   признак текстового сообщения
				 * @return       результат отправки сообщения
				 *
				 */
				virtual bool send(const uint64_t sid, const void * buffer, const size_t size, const bool text) noexcept;
				/**
				 * @brief Метод отправки кадра WebSocket сессии
				 *
				 * @param sid     идентификатор потока
				 * @param opcode  код операции кадра
				 * @param payload полезная нагрузка кадра
				 * @param fin     признак завершающего кадра
				 * @return        результат отправки кадра
				 *
				 */
				virtual bool sendFrame(const uint64_t sid, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept;
			public:
				/**
				 * @brief Конструктор класса сервера для работы с протоколом WebSocket
				 *
				 * @param server фасад сервера WebSocket
				 * @param eid    идентификатор события соединения
				 *
				 */
				explicit Front(websocket_t & server, const event::id_t eid) noexcept;
				/**
				 * @brief Деструктор класса сервера для работы с протоколом WebSocket
				 *
				 */
				virtual ~Front() noexcept;
		} front_t;
		/**
		 * @brief Класс протокольного фронта соединения HTTP/1.1
		 *
		 * @details Соединение несёт единственную сессию с идентификатором потока ноль:
		 *          запрос Upgrade разбирается парсером HTTP/1.1, после переключения
		 *          протокола октеты соединения идут кадрами RFC 6455.
		 *
		 */
		typedef class websocket_t::Http1 : public front_t {
			private:
				// Парсер HTTP/1.1 запроса переключения протокола
				proto::http::parser_http_t _parser;
			private:
				/**
				 * @brief Метод выполнения переключения протокола на WebSocket
				 *
				 * @param peer состояние сессии
				 * @return     результат переключения протокола
				 *
				 */
				bool upgrade(peer_t & peer) noexcept;
			private:
				/**
				 * @brief Метод обработки провайдера запроса переключения протокола
				 *
				 * @param sid       идентификатор сообщения парсера
				 * @param provider  провайдер разобранного запроса
				 * @param endStream признак завершения сообщения
				 * @return          результат обработки провайдера
				 *
				 */
				bool provider(const uint32_t sid, const proto::http::provider_t * provider, const bool endStream) noexcept;
				/**
				 * @brief Метод обработки фазы разбора запроса переключения протокола
				 *
				 * @param sid   идентификатор сообщения парсера
				 * @param phase фаза разбора
				 * @param part  часть сообщения
				 * @return      результат обработки фазы
				 *
				 */
				bool phase(const uint32_t sid, const proto::http::parser_t::phase_t phase, const proto::http::parser_t::part_t part) noexcept;
				/**
				 * @brief Метод обработки заголовка запроса переключения протокола
				 *
				 * @param sid   идентификатор сообщения парсера
				 * @param name  имя заголовка
				 * @param value значение заголовка
				 * @param part  часть сообщения
				 * @return      результат обработки заголовка
				 *
				 */
				bool header(const uint32_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept;
			public:
				/**
				 * @brief Метод обработки получения данных соединения
				 *
				 * @param buffer буфер входящих данных
				 * @param size   размер буфера входящих данных
				 *
				 */
				void read(const uint8_t * buffer, const size_t size) noexcept override;
			public:
				/**
				 * @brief Конструктор класса протокольного фронта соединения HTTP/1.1
				 *
				 * @param server фасад сервера WebSocket
				 * @param eid    идентификатор события соединения
				 *
				 */
				explicit Http1(websocket_t & server, const event::id_t eid) noexcept;
		} http1_t;
		/**
		 * @brief Класс протокольного фронта соединения HTTP/2
		 *
		 * @details Каждый поток расширенного CONNECT RFC 8441 с протоколом websocket —
		 *          отдельная сессия WebSocket со своим контекстом кодека.
		 *
		 */
		typedef class websocket_t::Http2 : public front_t {
			private:
				// Парсер HTTP/2 соединения в роли сервера
				proto::http::parser_http2_t _parser;
			private:
				/**
				 * @brief Метод отправки исходящих кадров HTTP/2 в сеть
				 *
				 * @param frame буфер исходящих кадров
				 * @param size  размер буфера исходящих кадров
				 * @return      количество отправленных октетов
				 *
				 */
				size_t written(const void * frame, const size_t size) noexcept;
			private:
				/**
				 * @brief Метод выполнения переключения потока HTTP/2 на WebSocket
				 *
				 * @param sid  идентификатор потока
				 * @param peer состояние сессии
				 *
				 */
				void upgrade(const uint32_t sid, peer_t & peer) noexcept;
				/**
				 * @brief Метод обработки закрытия потока HTTP/2
				 *
				 * @param sid идентификатор потока
				 * @param     код ошибки закрытия
				 *
				 */
				void closed(const uint32_t sid, const proto::http::parser_http2_t::error_t) noexcept;
			private:
				/**
				 * @brief Метод обработки открытия потока HTTP/2
				 *
				 * @param sid идентификатор потока
				 * @return    результат обработки открытия потока
				 *
				 */
				bool begin(const uint32_t sid) noexcept;
				/**
				 * @brief Метод обработки данных потока HTTP/2
				 *
				 * @param sid       идентификатор потока
				 * @param buffer    буфер данных DATA
				 * @param size      размер буфера данных DATA
				 * @param endStream признак завершения потока клиентом
				 * @return          результат обработки данных
				 *
				 */
				bool data(const uint32_t sid, const void * buffer, const size_t size, const bool endStream) noexcept;
				/**
				 * @brief Метод обработки провайдера запроса потока HTTP/2
				 *
				 * @param sid       идентификатор потока
				 * @param provider  провайдер разобранного запроса
				 * @param endStream признак завершения потока клиентом
				 * @return          результат обработки провайдера
				 *
				 */
				bool provider(const uint32_t sid, const proto::http::provider_t * provider, const bool endStream) noexcept;
				/**
				 * @brief Метод обработки заголовка запроса потока HTTP/2
				 *
				 * @param sid   идентификатор потока
				 * @param name  имя заголовка
				 * @param value значение заголовка
				 * @param part  часть сообщения
				 * @return      результат обработки заголовка
				 *
				 */
				bool header(const uint32_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept;
			public:
				/**
				 * @brief Метод обработки получения данных соединения
				 *
				 * @param buffer буфер входящих данных
				 * @param size   размер буфера входящих данных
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
				 * @brief Метод завершения сессии после принятого кадра закрытия
				 *
				 * @param sid  идентификатор потока
				 * @param code код закрытия соединения
				 *
				 */
				void drop(const uint64_t sid, const uint64_t code) noexcept override;
				/**
				 * @brief Метод закрытия сессии кадром закрытия
				 *
				 * @param sid    идентификатор потока
				 * @param code   код закрытия соединения
				 * @param reason причина закрытия соединения
				 *
				 */
				void close(const uint64_t sid, const uint64_t code, string_view reason) noexcept override;
			public:
				/**
				 * @brief Метод отправки кадра WebSocket потоком HTTP/2
				 *
				 * @param sid     идентификатор потока
				 * @param opcode  код операции кадра
				 * @param payload полезная нагрузка кадра
				 * @param fin     признак завершающего кадра
				 * @return        результат отправки кадра
				 *
				 */
				bool sendFrame(const uint64_t sid, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept override;
			public:
				/**
				 * @brief Конструктор класса протокольного фронта соединения HTTP/2
				 *
				 * @param server фасад сервера WebSocket
				 * @param eid    идентификатор события соединения
				 *
				 */
				explicit Http2(websocket_t & server, const event::id_t eid) noexcept;
		} http2_t;
		/**
		 * @brief Класс протокольного фронта соединения HTTP/3
		 *
		 * @details Каждый поток расширенного CONNECT RFC 9220 поверх QUIC с протоколом
		 *          websocket — отдельная сессия WebSocket со своим контекстом кодека.
		 *
		 */
		typedef class websocket_t::Http3 : public front_t {
			private:
				// Признак текущей досылки по освобождению очереди
				bool _draining;
			private:
				// Следующий идентификатор однонаправленного потока сервера
				uint64_t _uni;
			private:
				// Парсер HTTP/3 соединения в роли сервера
				proto::http::parser_http3_t _parser;
			private:
				/**
				 * @brief Метод проверки работы соединения по протоколу SCTP
				 *
				 * @return признак работы соединения по протоколу SCTP
				 *
				 */
				bool sctp() const noexcept;
				/**
				 * @brief Метод открытия потока соединения
				 *
				 * @param uni признак однонаправленного потока
				 * @return    идентификатор открытого потока
				 *
				 */
				uint64_t openStream(const bool uni) noexcept;
				/**
				 * @brief Метод отправки кадра потока в транспорт соединения
				 *
				 * @param sid    идентификатор потока
				 * @param buffer буфер исходящих кадров
				 * @param size   размер буфера исходящих кадров
				 * @param fin    признак завершения потока
				 * @return       количество октетов, принятых транспортом
				 *
				 */
				size_t transport(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept;
			private:
				/**
				 * @brief Метод выполнения переключения потока HTTP/3 на WebSocket
				 *
				 * @param sid  идентификатор потока QUIC
				 * @param peer состояние сессии
				 *
				 */
				void upgrade(const uint64_t sid, peer_t & peer) noexcept;
				/**
				 * @brief Метод обработки закрытия потока HTTP/3
				 *
				 * @param sid идентификатор потока QUIC
				 * @param     код ошибки закрытия
				 *
				 */
				void closed(const uint64_t sid, const proto::http::parser_http3_t::error_t) noexcept;
				/**
				 * @brief Метод отправки исходящих кадров HTTP/3 потока в транспорт соединения
				 *
				 * @param sid    идентификатор потока QUIC
				 * @param buffer буфер исходящих кадров
				 * @param size   размер буфера исходящих кадров
				 * @param fin    признак завершения потока
				 *
				 */
				void write(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept;
			private:
				/**
				 * @brief Метод обработки открытия потока HTTP/3
				 *
				 * @param sid идентификатор потока QUIC
				 * @return    результат обработки открытия потока
				 *
				 */
				bool begin(const uint64_t sid) noexcept;
				/**
				 * @brief Метод обработки данных потока HTTP/3
				 *
				 * @param sid       идентификатор потока QUIC
				 * @param buffer    буфер данных DATA
				 * @param size      размер буфера данных DATA
				 * @param endStream признак завершения потока клиентом
				 * @return          результат обработки данных
				 *
				 */
				bool data(const uint64_t sid, const void * buffer, const size_t size, const bool endStream) noexcept;
				/**
				 * @brief Метод обработки провайдера запроса потока HTTP/3
				 *
				 * @param sid       идентификатор потока QUIC
				 * @param provider  провайдер разобранного запроса
				 * @param endStream признак завершения потока клиентом
				 * @return          результат обработки провайдера
				 *
				 */
				bool provider(const uint64_t sid, const proto::http::provider_t * provider, const bool endStream) noexcept;
				/**
				 * @brief Метод обработки заголовка запроса потока HTTP/3
				 *
				 * @param sid   идентификатор потока QUIC
				 * @param name  имя заголовка
				 * @param value значение заголовка
				 * @param part  часть сообщения
				 * @return      результат обработки заголовка
				 *
				 */
				bool header(const uint64_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept;
			public:
				/**
				 * @brief Метод обработки освобождения очереди отправки соединения
				 *
				 * @param room объём освободившейся очереди отправки
				 *
				 */
				void available(const size_t room) noexcept override;
				/**
				 * @brief Метод обработки готовности потока к отправке
				 *
				 * @param sid  идентификатор потока QUIC
				 * @param room объём доступного окна потока
				 *
				 */
				void writable(const uint64_t sid, const size_t room) noexcept override;
			public:
				/**
				 * @brief Метод завершения сессии после принятого кадра закрытия
				 *
				 * @param sid  идентификатор потока
				 * @param code код закрытия соединения
				 *
				 */
				void drop(const uint64_t sid, const uint64_t code) noexcept override;
				/**
				 * @brief Метод закрытия сессии кадром закрытия
				 *
				 * @param sid    идентификатор потока
				 * @param code   код закрытия соединения
				 * @param reason причина закрытия соединения
				 *
				 */
				void close(const uint64_t sid, const uint64_t code, string_view reason) noexcept override;
			public:
				/**
				 * @brief Метод обработки данных потока QUIC
				 *
				 * @param sid  идентификатор потока QUIC
				 * @param data данные потока
				 * @param fin  признак завершения потока
				 *
				 */
				void stream(const uint64_t sid, const string & data, const bool fin) noexcept override;
				/**
				 * @brief Метод отправки кадра WebSocket потоком HTTP/3
				 *
				 * @param sid     идентификатор потока QUIC
				 * @param opcode  код операции кадра
				 * @param payload полезная нагрузка кадра
				 * @param fin     признак завершающего кадра
				 * @return        результат отправки кадра
				 *
				 */
				bool sendFrame(const uint64_t sid, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept override;
			public:
				/**
				 * @brief Конструктор класса протокольного фронта соединения HTTP/3
				 *
				 * @param server фасад сервера WebSocket
				 * @param eid    идентификатор события соединения
				 *
				 */
				explicit Http3(websocket_t & server, const event::id_t eid) noexcept;
		} http3_t;
	};
};

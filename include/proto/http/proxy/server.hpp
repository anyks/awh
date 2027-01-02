/**
 * @file server.hpp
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
 * @brief Заголовочный файл серверной стороны протокола HTTP-прокси — класс Server,
 *        разбирающий запросы клиентов CONNECT и absolute-form, собирающий ответы прокси
 *        и проверяющий авторизацию на прокси (Basic/Digest/Bearer) поверх парсера HTTP/1.x
 *
 * \~english
 * @brief Header file of the server side of the HTTP proxy protocol — the Server class,
 *        which parses the requests of the clients CONNECT and absolute-form, assembles the answers of the proxy
 *        and checks the authorization on the proxy (Basic/Digest/Bearer) on top of the parser of HTTP/1.x
 *
 * \~
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Экранируем повторную инициализацию модуля
 */
#pragma once

/**
 * Стандартные заголовочные файлы
 */
#include <deque>
#include <string>
#include <vector>
#include <utility>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <unordered_map>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../http.hpp"
#include "../headers.hpp"
#include "../auth/auth.hpp"
#include "../parser/http1/http.hpp"
#include "../../../sys/macro/global.hpp"

/**
 * Подавляем системные макросы, занявшие имена членов перечислений ниже:
 * DELETE и ERROR у MS Windows, CS и PRIVATE у Sun Solaris, CS5 у termios.
 * Имена снимаются лишь на время объявлений - возврат в конце файла
 */
#include "../../../sys/macro/suppress.hpp"

/**
 * \~russian
 * @brief основное пространство имён
 *
 * \~english
 * @brief main namespace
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
	 * @brief Пространство имён протоколов
	 *
	 * \~english
	 * @brief Protocols namespace
	 *
	 * \~
	 */
	namespace proto {
		/**
		 * \~russian
		 * @brief Пространство имён HTTP-протокола
		 *
		 * \~english
		 * @brief HTTP protocol namespace
		 *
		 * \~
		 */
		namespace http {
			/**
			 * \~russian
			 * @brief Пространство имён прокси-клиента
			 *
			 * \~english
			 * @brief Proxy client namespace
			 *
			 * \~
			 */
			namespace proxy {
				/**
				 * \~russian
				 * @brief Класс сервера для работы с HTTP-прокси
				 *
				 * @details Инкапсулирует обслуживание клиентов прокси поверх HTTP/1.x: разбор
				 *          запросов установки туннеля методом CONNECT (RFC 9110 §9.3.6) и обычных
				 *          HTTP-запросов в absolute-form, сборку ответов прокси (200 Connection
				 *          established, 407 с вызовом авторизации, ответы ошибок) и проверку
				 *          учётных данных клиентов модулем авторизации в режиме прокси
				 *          (Proxy-Authorization/Proxy-Authenticate). Запросы в origin-form и
				 *          asterisk-form отвергаются: прокси обслуживает только absolute-form и
				 *          authority-form. Поддерживается конвейер запросов (RFC 9112 §9.3.2).
				 *
				 * \~english
				 * @brief Server class for working with an HTTP proxy
				 *
				 * @details Encapsulates the serving of the clients of the proxy over HTTP/1.x: the parsing
				 *          of the requests of the establishment of a tunnel by the method CONNECT (RFC 9110 §9.3.6) and of ordinary
				 *          HTTP requests in absolute-form, the assembly of the answers of the proxy (200 Connection
				 *          established, 407 with a challenge of the authorization, the answers of the errors) and the checking
				 *          of the credentials of the clients by the module of the authorization in the mode of the proxy
				 *          (Proxy-Authorization/Proxy-Authenticate). The requests in origin-form and
				 *          asterisk-form are rejected: the proxy serves only absolute-form and
				 *          authority-form. The pipeline of the requests is supported (RFC 9112 §9.3.2).
				 *
				 * \~
				 */
				typedef class __AWH_SHARED_EXPORT__ Server {
					public:
						/**
						 * \~russian
						 * @brief Максимальное число запросов в очереди конвейера
						 *
						 * @details Ограничивает число разобранных, но ещё не обслуженных запросов
						 *          конвейера в одном соединении: переполнение означает ошибку обмена.
						 *
						 * \~english
						 * @brief Maximum number of the requests in the queue of the pipeline
						 *
						 * @details Limits the number of the parsed, but not yet served requests of the pipeline
						 *          in one connection: an overflow means an error of the exchange.
						 *
						 * \~
						 */
						static constexpr size_t HTTP_PROXY_SRV_MAX_PIPELINE = 64;
						/**
						 * \~russian
						 * @brief Максимальный суммарный размер заголовков запроса клиента
						 *
						 * \~english
						 * @brief Maximum total size of the headers of a request of the client
						 *
						 * \~
						 */
						static constexpr size_t HTTP_PROXY_SRV_RX_MAX_HEADERS = (16 * 1024);
						/**
						 * \~russian
						 * @brief Ёмкость выходного буфера отправки ответа клиенту
						 *
						 * \~english
						 * @brief Capacity of the output buffer of the sending of an answer to the client
						 *
						 * \~
						 */
						static constexpr size_t HTTP_PROXY_SRV_TX_HIGH_WATER = (1024 * 1024);
					public:
						/**
						 * \~russian
						 * @brief Создаём тип данных списка полей
						 *
						 * \~english
						 * @brief Creating a field list data type
						 *
						 * \~
						 */
						using fields_t = vector <pair <string, string>>;
						/**
						 * \~russian
						 * @brief Тип функции обратного вызова потокового фрагмента тела
						 *
						 * \~english
						 * @brief Type of callback function for a streaming body fragment
						 *
						 * \~
						 */
						using body_callback_t = function <bool (const void *, const size_t, const bool)>;
					public:
						/**
						 * \~russian
						 * @brief Режимы обслуживания клиента прокси
						 *
						 * \~english
						 * @brief Modes of the serving of a client of the proxy
						 *
						 * \~
						 */
						enum class mode_t : uint8_t {
							TUNNEL  = 0x00, // Туннель методом CONNECT (RFC 9110 §9.3.6)
							FORWARD = 0x01  // Пересылка обычных HTTP-запросов в absolute-form
						};
						/**
						 * \~russian
						 * @brief Стейты работы модуля
						 *
						 * \~english
						 * @brief States of the work of the module
						 *
						 * \~
						 */
						enum class state_t : uint8_t {
							NONE      = 0x00, // Состояние не определено (ожидается запрос клиента)
							REQUEST   = 0x01, // Запрос клиента разобран, ожидается решение вызывающей стороны
							AUTH      = 0x02, // Отправлен ответ 407, ожидается повторный запрос с учётными данными
							COMPLETED = 0x03, // Туннель установлен, последующие байты принадлежат туннелю
							BROKEN    = 0x04  // Бракованные данные либо ошибка обмена
						};
					public:
						/**
						 * \~russian
						 * @brief Структура промежуточного контекста
						 *
						 * @details Хранит состояние соединения и параметры текущего запроса клиента:
						 *          режим и состояние обмена, метод и цель запроса, разобранные адресат
						 *          (host/port), заголовки, трейлеры и тело запроса, признаки keep-alive
						 *          и Expect: 100-continue.
						 *
						 * \~english
						 * @brief Structure of the intermediate context
						 *
						 * @details Stores the state of the connection and the parameters of the current request of the client:
						 *          the mode and the state of the exchange, the method and the target of the request, the parsed addressee
						 *          (host/port), the headers, the trailers and the body of the request, the signs of keep-alive
						 *          and Expect: 100-continue.
						 *
						 * \~
						 */
						typedef struct __AWH_SHARED_EXPORT__ Context {
							// Флаг запроса переключения протокола (Connection: upgrade + Upgrade)
							bool upgrade;
							// Флаг сохранения соединения (keep-alive)
							bool keepAlive;
							// Флаг ожидания промежуточного ответа 100 Continue
							bool expectContinue;
							// Число выданных вызовов авторизации в соединении
							uint8_t retries;
							// Код состояния собранного ответа либо ошибки обмена
							uint16_t code;
							// Порт адресата (0 — порт не указан)
							uint16_t port;
							// Режим обслуживания клиента прокси
							mode_t mode;
							// Текущее состояние
							state_t state;
							// Метод текущего запроса клиента
							method_t method;
							// Версия HTTP текущего запроса клиента
							version_t version;
							// Цель запроса клиента в принятом виде
							string uri;
							// Имя узла адресата (без скобок литерала IPv6)
							string host;
							// Тело запроса клиента
							string body;
							// Оригинальное написание метода запроса
							string methodName;
							// Заголовки запроса клиента
							fields_t headers;
							// Трейлеры запроса клиента
							fields_t trailers;
							/**
							 * \~russian
							 * @brief Конструктор структуры промежуточного контекста
							 *
							 * \~english
							 * @brief Constructor of the structure
							 *
							 * \~
							 */
							explicit Context() noexcept;
						} ctx_t;
					private:
						/**
						 * \~russian
						 * @brief Структура разобранного запроса в очереди конвейера
						 *
						 * @details Хранит параметры полностью разобранного запроса клиента до его
						 *          обслуживания вызывающей стороной. Запросы обслуживаются в порядке
						 *          FIFO: ответы конвейера выдаются в том же порядке, что и запросы.
						 *
						 * \~english
						 * @brief Structure of a parsed request in the queue of the pipeline
						 *
						 * @details Stores the parameters of a fully parsed request of the client until its
						 *          serving by the calling side. The requests are served in the order
						 *          FIFO: the answers of the pipeline are issued in the same order as the requests.
						 *
						 * \~
						 */
						typedef struct __AWH_SHARED_EXPORT__ Parsed_Request {
							// Флаг запроса переключения протокола (Connection: upgrade + Upgrade)
							bool upgrade;
							// Флаг сохранения соединения (keep-alive)
							bool keepAlive;
							// Флаг ожидания промежуточного ответа 100 Continue
							bool expectContinue;
							// Порт адресата (0 — порт не указан)
							uint16_t port;
							// Метод запроса клиента
							method_t method;
							// Версия HTTP запроса клиента
							version_t version;
							// Цель запроса клиента в принятом виде
							string uri;
							// Имя узла адресата (без скобок литерала IPv6)
							string host;
							// Тело запроса клиента
							string body;
							// Оригинальное написание метода запроса
							string methodName;
							// Заголовки запроса клиента
							fields_t headers;
							// Трейлеры запроса клиента
							fields_t trailers;
							/**
							 * \~russian
							 * @brief Конструктор структуры разобранного запроса в очереди конвейера
							 *
							 * \~english
							 * @brief Constructor of the structure
							 *
							 * \~
							 */
							explicit Parsed_Request() noexcept;
						} parsed_request_t;
					private:
						// Флаг запроса переключения протокола текущего запроса
						bool _upgrade;
						// Флаг сохранения соединения текущего запроса
						bool _keepAlive;
						// Признак потокового режима без полной буферизации тела
						bool _streaming;
						// Признак готовности заголовков потокового запроса к ранней постановке
						bool _streamingHead;
						// Флаг ожидания 100 Continue текущего запроса
						bool _expectContinue;
						// Флаг необходимости выдачи промежуточного ответа 100 Continue
						bool _continuePending;
						// Признак ранней постановки потокового запроса в очередь
						bool _streamingQueued;
						// Признак потоковой передачи тела запроса
						bool _streamingRequest;
						// Признак потоковой передачи тела ответа
						bool _streamingResponse;
						// Признак завершения потоковой передачи тела запроса
						bool _streamingRequestCompleted;
						// Признак завершения потоковой передачи тела ответа
						bool _streamingResponseCompleted;
					private:
						// Порт адресата текущего запроса
						uint16_t _port;
						// Код состояния разбираемого ответа целевого узла
						uint16_t _respCode;
					private:
						// Объект авторизации в режиме прокси (сторона сервера)
						auth_t _auth;
						// Метод текущего разбираемого запроса
						method_t _method;
						// Версия HTTP текущего разбираемого запроса
						version_t _version;
					private:
						// Объект парсера запросов клиентов
						parser_http_t _rx;
						// Объект парсера и отправителя ответов клиенту
						parser_http_t _tx;
						// Объект парсера ответов целевого узла (режим FORWARD)
						parser_http_t _originRx;
						// Объект отправителя запросов целевому узлу (режим FORWARD)
						parser_http_t _originTx;
					private:
						// Цель URI текущего разбираемого запроса
						string _uri;
						// Тело текущего разбираемого запроса
						string _body;
						// Имя узла адресата текущего запроса
						string _host;
						// Тело разбираемого ответа целевого узла
						string _respBody;
						// Оригинальное написание метода текущего запроса
						string _methodName;
					private:
						// Заголовки текущего разбираемого запроса
						fields_t _fields;
						// Трейлеры текущего разбираемого запроса
						fields_t _trailers;
						// Заголовки разбираемого ответа целевого узла
						fields_t _respFields;
						// Трейлеры разбираемого ответа целевого узла
						fields_t _respTrailers;
						// Функция выдачи фрагмента тела запроса клиента
						body_callback_t _requestBody;
						// Функция выдачи фрагмента тела ответа целевого узла
						body_callback_t _responseBody;
					private:
						// Очередь конвейера разобранных запросов
						deque <parsed_request_t> _queue;
					private:
						// Пользовательские страницы ошибок по кодам состояния
						unordered_map <uint16_t, string> _errorPages;
					private:
						// Активный контекст разбора
						ctx_t * _ctx;
					private:
						/**
						 * \~russian
						 * @brief Метод настройки парсеров и подписки на их события
						 *
						 * \~english
						 * @brief Method of the setting of the parsers and the subscription to their events
						 *
						 * \~
						 */
						void setup() noexcept;
						/**
						 * \~russian
						 * @brief Метод проверки и постановки разобранного запроса в очередь конвейера
						 *
						 * @details Проверяет форму цели запроса (authority-form для CONNECT,
						 *          absolute-form для прочих методов) и версию протокола, разбирает
						 *          адресат и ставит запрос в очередь. При нарушении устанавливает
						 *          код ошибки и состояние ошибки обмена в контексте.
						 *
						 * @param ctx объект контекста для установки параметров сообщения
						 * @return    результат постановки запроса в очередь
						 *
						 * \~english
						 * @brief Method of the checking and the placement of a parsed request into the queue of the pipeline
						 *
						 * @details Checks the form of the target of the request (authority-form for CONNECT,
						 *          absolute-form for the other methods) and the version of the protocol, parses
						 *          the addressee and places the request into the queue. At a violation sets
						 *          the code of the error and the state of the error of the exchange into the context.
						 *
						 * @param ctx object of the context for the setting of the parameters of the message
						 * @return    result of the placement of the request into the queue
						 *
						 * \~
						 */
						bool enqueue(ctx_t & ctx) noexcept;
						/**
						 * \~russian
						 * @brief Метод выдачи головы очереди конвейера в контекст
						 *
						 * @details Переносит параметры первого необслуженного запроса в контекст
						 *          и устанавливает состояние ожидания решения вызывающей стороны.
						 *
						 * @param ctx объект контекста для установки параметров сообщения
						 *
						 * \~english
						 * @brief Method of the issuing of the head of the queue of the pipeline into the context
						 *
						 * @details Transfers the parameters of the first unserved request into the context
						 *          and sets the state of the waiting for the decision of the calling side.
						 *
						 * @param ctx object of the context for the setting of the parameters of the message
						 *
						 * \~
						 */
						void surface(ctx_t & ctx) noexcept;
					private:
						/**
						 * \~russian
						 * @brief Метод сборки заголовков пересылаемого запроса
						 *
						 * @details Формирует провайдер запроса в origin-form и контейнер заголовков
						 *          для режима FORWARD: Host по адресату, заголовки клиента без
						 *          hop-by-hop, Via и Connection.
						 *
						 * @param ctx объект контекста с параметрами запроса клиента
						 * @return    контейнер заголовков пересылаемого запроса
						 *
						 * \~english
						 * @brief Method of the assembly of the headers of a forwarded request
						 *
						 * @details Builds the request provider in origin-form and the header container
						 *          for the mode FORWARD: Host by the addressee, the headers of the client
						 *          without hop-by-hop ones, Via and Connection.
						 *
						 * @param ctx object of the context with the parameters of the request of the client
						 * @return    header container of the forwarded request
						 *
						 * \~
						 */
						headers_t requestHeaders(ctx_t & ctx) noexcept;
					private:
						/**
						 * \~russian
						 * @brief Метод обработки провайдера разобранного запроса клиента
						 *
						 * @param id       идентификатор потока
						 * @param provider объект провайдера стартовой строки запроса
						 * @param end      флаг завершения сообщения
						 * @return         результат обработки
						 *
						 * \~english
						 * @brief Method of the processing of the provider of a parsed request of the client
						 *
						 * @param id       stream identifier
						 * @param provider object of the provider of the starting line of the request
						 * @param end      flag of the completion of the message
						 * @return         result of the processing
						 *
						 * \~
						 */
						bool requestProvider(const uint32_t id, const provider_t * provider, const bool end) noexcept;
						/**
						 * \~russian
						 * @brief Метод обработки фрагмента тела разобранного запроса клиента
						 *
						 * @param id     идентификатор потока
						 * @param buffer буфер фрагмента тела
						 * @param size   размер фрагмента тела
						 * @param end    флаг завершения тела
						 * @return       результат обработки
						 *
						 * \~english
						 * @brief Method of the processing of a fragment of the body of a parsed request of the client
						 *
						 * @param id     stream identifier
						 * @param buffer buffer of the fragment of the body
						 * @param size   size of the fragment of the body
						 * @param end    flag of the completion of the body
						 * @return       result of the processing
						 *
						 * \~
						 */
						bool requestBody(const uint32_t id, const void * buffer, const size_t size, const bool end) noexcept;
						/**
						 * \~russian
						 * @brief Метод обработки фазы разбора запроса клиента
						 *
						 * @details Отмечает необходимость выдачи промежуточного ответа 100 Continue
						 *          в момент завершения блока заголовков запроса с ожиданием продолжения.
						 *
						 * @param id    идентификатор потока
						 * @param phase фаза разбора части сообщения
						 * @param part  часть сообщения (заголовки/тело/трейлеры)
						 * @return      результат обработки
						 *
						 * \~english
						 * @brief Method of the processing of a phase of the parsing of a request of the client
						 *
						 * @details Marks the need to issue the interim answer 100 Continue
						 *          at the moment of the completion of the block of the headers of the request expecting the continuation.
						 *
						 * @param id    stream identifier
						 * @param phase phase of the parsing of the part of the message
						 * @param part  part of the message (headers/body/trailers)
						 * @return      result of the processing
						 *
						 * \~
						 */
						bool requestPhase(const uint32_t id, const parser_t::phase_t phase, const parser_t::part_t part) noexcept;
						/**
						 * \~russian
						 * @brief Метод обработки заголовков разобранного запроса клиента
						 *
						 * @param id    идентификатор потока
						 * @param name  имя заголовка
						 * @param value значение заголовка
						 * @param part  часть сообщения (заголовки/трейлеры)
						 * @return      результат обработки
						 *
						 * \~english
						 * @brief Method of the processing of the headers of a parsed request of the client
						 *
						 * @param id    stream identifier
						 * @param name  name of the header
						 * @param value value of the header
						 * @param part  part of the message (headers/trailers)
						 * @return      result of the processing
						 *
						 * \~
						 */
						bool requestHeader(const uint32_t id, const string_view name, const string_view value, const parser_t::part_t part) noexcept;
					private:
						/**
						 * \~russian
						 * @brief Метод обработки провайдера разобранного ответа целевого узла
						 *
						 * @param id       идентификатор потока
						 * @param provider объект провайдера стартовой строки ответа
						 * @param end      флаг завершения сообщения
						 * @return         результат обработки
						 *
						 * \~english
						 * @brief Method of the processing of the provider of a parsed answer of the target node
						 *
						 * @param id       stream identifier
						 * @param provider object of the provider of the starting line of the answer
						 * @param end      flag of the completion of the message
						 * @return         result of the processing
						 *
						 * \~
						 */
						bool originProvider(const uint32_t id, const provider_t * provider, const bool end) noexcept;
						/**
						 * \~russian
						 * @brief Метод обработки фрагмента тела разобранного ответа целевого узла
						 *
						 * @param id     идентификатор потока
						 * @param buffer буфер фрагмента тела
						 * @param size   размер фрагмента тела
						 * @param end    флаг завершения тела
						 * @return       результат обработки
						 *
						 * \~english
						 * @brief Method of the processing of a fragment of the body of a parsed answer of the target node
						 *
						 * @param id     stream identifier
						 * @param buffer buffer of the fragment of the body
						 * @param size   size of the fragment of the body
						 * @param end    flag of the completion of the body
						 * @return       result of the processing
						 *
						 * \~
						 */
						bool originData(const uint32_t id, const void * buffer, const size_t size, const bool end) noexcept;
						/**
						 * \~russian
						 * @brief Метод обработки фазы разбора ответа целевого узла
						 *
						 * @param id    идентификатор потока
						 * @param phase фаза разбора части сообщения
						 * @param part  часть сообщения (заголовки/тело/трейлеры)
						 * @return      результат обработки
						 *
						 * \~english
						 * @brief Method of the processing of a phase of the parsing of an answer of the target node
						 *
						 * @param id    stream identifier
						 * @param phase phase of the parsing of the part of the message
						 * @param part  part of the message (headers/body/trailers)
						 * @return      result of the processing
						 *
						 * \~
						 */
						bool originPhase(const uint32_t id, const parser_t::phase_t phase, const parser_t::part_t part) noexcept;
						/**
						 * \~russian
						 * @brief Метод обработки заголовков разобранного ответа целевого узла
						 *
						 * @param id    идентификатор потока
						 * @param name  имя заголовка
						 * @param value значение заголовка
						 * @param part  часть сообщения (заголовки/трейлеры)
						 * @return      результат обработки
						 *
						 * \~english
						 * @brief Method of the processing of the headers of a parsed answer of the target node
						 *
						 * @param id    stream identifier
						 * @param name  name of the header
						 * @param value value of the header
						 * @param part  part of the message (headers/trailers)
						 * @return      result of the processing
						 *
						 * \~
						 */
						bool originHeader(const uint32_t id, const string_view name, const string_view value, const parser_t::part_t part) noexcept;
					public:
						/**
						 * \~russian
						 * @brief Метод уведомления о завершении потока данных от клиента
						 *
						 * @details Вызывается при закрытии соединения клиентом. Если запрос клиента
						 *          не был разобран полностью, фиксирует ошибку обмена; для установленного
						 *          туннеля уведомляет парсер о завершении потока.
						 *
						 * @param ctx объект контекста для установки параметров сообщения
						 *
						 * \~english
						 * @brief Method of the notification about the completion of the stream of the data from the client
						 *
						 * @details Called at the closing of the connection by the client. If a request of the client
						 *          has not been parsed fully, fixes an error of the exchange; for an established
						 *          tunnel notifies the parser about the completion of the stream.
						 *
						 * @param ctx object of the context for the setting of the parameters of the message
						 *
						 * \~
						 */
						void eof(ctx_t & ctx) noexcept;
					public:
						/**
						 * \~russian
						 * @brief Метод полной очистки для нового соединения
						 *
						 * @param ctx объект контекста для сброса параметров сообщения
						 *
						 * \~english
						 * @brief Method of the full clearing for a new connection
						 *
						 * @param ctx object of the context for the reset of the parameters of the message
						 *
						 * \~
						 */
						void clear(ctx_t & ctx) noexcept;
						/**
						 * \~russian
						 * @brief Метод подготовки к следующему обмену в том же соединении
						 *
						 * @details Дешёвый сброс между сообщениями (keep-alive): сохраняет настройки
						 *          и очередь конвейера, очищает состояние разбора и параметры текущего
						 *          запроса в контексте.
						 *
						 * @param ctx объект контекста для сброса параметров сообщения
						 *
						 * \~english
						 * @brief Method of the preparation for the next exchange in the same connection
						 *
						 * @details A cheap reset between the messages (keep-alive): preserves the settings
						 *          and the queue of the pipeline, clears the state of the parsing and the parameters
						 *          of the current request in the context.
						 *
						 * @param ctx object of the context for the reset of the parameters of the message
						 *
						 * \~
						 */
						void reset(ctx_t & ctx) noexcept;
					public:
						/**
						 * \~russian
						 * @brief Метод получения названия текущей ошибки разбора
						 *
						 * @return название текущей ошибки разбора запроса клиента
						 *
						 * \~english
						 * @brief Method of the getting of the name of the current error of the parsing
						 *
						 * @return name of the current error of the parsing of a request of the client
						 *
						 * \~
						 */
						string_view error() const noexcept;
					public:
						/**
						 * \~russian
						 * @brief Метод освобождения отправленных байтов ответа
						 *
						 * @param size число отправленных байтов
						 *
						 * \~english
						 * @brief Method of the release of the sent octets of the answer
						 *
						 * @param size number of the sent octets
						 *
						 * \~
						 */
						void consume(const size_t size) noexcept;
						/**
						 * \~russian
						 * @brief Метод установки лимитов безопасности парсеров модуля
						 *
						 * @param limits лимиты безопасности парсеров
						 *
						 * \~english
						 * @brief Method setting security limits of the module parsers
						 *
						 * @param limits security limits of the parsers
						 *
						 * \~
						 */
						void limits(const parser_http_t::limits_t & limits) noexcept;
					public:
						/**
						 * \~russian
						 * @brief Метод установки области авторизации (realm)
						 *
						 * @param realm область авторизации для вызова клиенту
						 *
						 * \~english
						 * @brief Method of the setting of the realm of the authorization (realm)
						 *
						 * @param realm realm of the authorization for the challenge to the client
						 *
						 * \~
						 */
						void realm(const string & realm) noexcept;
						/**
						 * \~russian
						 * @brief Метод установки режима строгости проверки учётных данных
						 *
						 * @param mode режим строгости (SIMPLE/STRICT)
						 *
						 * \~english
						 * @brief Method of the setting of the mode of the strictness of the checking of the credentials
						 *
						 * @param mode mode of the strictness (SIMPLE/STRICT)
						 *
						 * \~
						 */
						void mode(const auth_t::mode_t mode) noexcept;
					public:
						/**
						 * \~russian
						 * @brief Метод установки схемы авторизации вызова
						 *
						 * @details Схема определяет вид вызова Proxy-Authenticate и проверку
						 *          учётных данных Proxy-Authorization. По умолчанию установлена Basic.
						 *
						 * @param type схема авторизации (Basic/Digest/Bearer)
						 * @param hash алгоритм хэш-суммы для схемы Digest (по умолчанию MD5)
						 *
						 * \~english
						 * @brief Method of the setting of the scheme of the authorization of the challenge
						 *
						 * @details The scheme determines the kind of the challenge Proxy-Authenticate and the checking
						 *          of the credentials Proxy-Authorization. By default Basic is set.
						 *
						 * @param type scheme of the authorization (Basic/Digest/Bearer)
						 * @param hash algorithm of the hash sum for the scheme Digest (MD5 by default)
						 *
						 * \~
						 */
						void scheme(const auth_t::type_t type, const auth_t::hash_t hash = auth_t::hash_t::MD5) noexcept;
					public:
						/**
						 * \~russian
						 * @brief Метод установки функции обратного вызова проверки токена доступа
						 *
						 * @param callback функция обратного вызова проверки токена доступа (схема Bearer)
						 *
						 * \~english
						 * @brief Method of the setting of the callback function of the checking of the token of the access
						 *
						 * @param callback callback function of the checking of the token of the access (the scheme Bearer)
						 *
						 * \~
						 */
						void callbackCheckToken(function <bool (const string &)> callback) noexcept;
						/**
						 * \~russian
						 * @brief Метод установки функции обратного вызова извлечения ключа по идентификатору
						 *
						 * @param callback функция обратного вызова извлечения ключа по идентификатору (схема HMAC)
						 *
						 * \~english
						 * @brief Method of the setting of the callback function of the extraction of the key by the identifier
						 *
						 * @param callback callback function of the extraction of the key by the identifier (the scheme HMAC)
						 *
						 * \~
						 */
						void callbackExtractKey(function <string (const string &)> callback) noexcept;
						/**
						 * \~russian
						 * @brief Метод установки функции обратного вызова извлечения пароля по логину
						 *
						 * @param callback функция обратного вызова извлечения пароля по логину (схема Digest)
						 *
						 * \~english
						 * @brief Method of the setting of the callback function of the extraction of the password by the login
						 *
						 * @param callback callback function of the extraction of the password by the login (the scheme Digest)
						 *
						 * \~
						 */
						void callbackExtractPass(function <string (const string &)> callback) noexcept;
						/**
						 * \~russian
						 * @brief Метод установки функции обратного вызова проверки пары логин/пароль
						 *
						 * @param callback функция обратного вызова проверки пары логин/пароль (схема Basic)
						 *
						 * \~english
						 * @brief Method of the setting of the callback function of the checking of the pair login/password
						 *
						 * @param callback callback function of the checking of the pair login/password (the scheme Basic)
						 *
						 * \~
						 */
						void callbackCheckUser(function <bool (const string &, const string &)> callback) noexcept;
					public:
						/**
						 * \~russian
						 * @brief Метод сборки ответа 407 с вызовом авторизации
						 *
						 * @details Собирает ответ [407 Proxy Authentication Required] с заголовками
						 *          Proxy-Authenticate настроенной схемы и переводит контекст в состояние
						 *          ожидания повторного запроса с учётными данными. Соединение сохраняется.
						 *
						 * @param ctx объект контекста для установки параметров сообщения
						 * @return    результат сборки ответа
						 *
						 * \~english
						 * @brief Method of the assembly of an answer 407 with a challenge of the authorization
						 *
						 * @details Assembles the answer [407 Proxy Authentication Required] with the headers
						 *          Proxy-Authenticate of the configured scheme and transfers the context into the state
						 *          of the waiting for a repeated request with the credentials. The connection is preserved.
						 *
						 * @param ctx object of the context for the setting of the parameters of the message
						 * @return    result of the assembly of the answer
						 *
						 * \~
						 */
						bool challenge(ctx_t & ctx) noexcept;
						/**
						 * \~russian
						 * @brief Метод проверки учётных данных запроса клиента
						 *
						 * @details Ищет заголовок Proxy-Authorization в запросе, разбирает его
						 *          настроенной схемой и проверяет учётные данные. Возвращает false,
						 *          если заголовок отсутствует, схема не совпадает с настроенной либо
						 *          проверка не пройдена — вызывающая сторона выдаёт вызов 407.
						 *
						 * @param ctx объект контекста с заголовками запроса клиента
						 * @return    результат проверки учётных данных
						 *
						 * \~english
						 * @brief Method of the checking of the credentials of a request of the client
						 *
						 * @details Searches for the header Proxy-Authorization in the request, parses it
						 *          by the configured scheme and checks the credentials. Returns false,
						 *          if the header is absent, the scheme does not coincide with the configured one or
						 *          the checking is not passed — the calling side issues a challenge 407.
						 *
						 * @param ctx object of the context with the headers of the request of the client
						 * @return    result of the checking of the credentials
						 *
						 * \~
						 */
						bool authorize(ctx_t & ctx) noexcept;
						/**
						 * \~russian
						 * @brief Метод сборки успешного ответа на запрос CONNECT
						 *
						 * @details Собирает ответ [200 Connection established] без тела и переводит
						 *          контекст в состояние установленного туннеля: последующие байты
						 *          соединения принадлежат прикладному обмену, а не парсеру.
						 *
						 * @param ctx объект контекста для установки параметров сообщения
						 * @return    результат сборки ответа
						 *
						 * \~english
						 * @brief Method of the assembly of a successful answer to a request CONNECT
						 *
						 * @details Assembles the answer [200 Connection established] without a body and transfers
						 *          the context into the state of the established tunnel: the subsequent octets
						 *          of the connection belong to the application exchange, not to the parser.
						 *
						 * @param ctx object of the context for the setting of the parameters of the message
						 * @return    result of the assembly of the answer
						 *
						 * \~
						 */
						bool established(ctx_t & ctx) noexcept;
						/**
						 * \~russian
						 * @brief Метод уведомления о завершении потока данных от целевого узла
						 *
						 * @details Вызывается при закрытии соединения целевым узлом. Если ответ кадрируемый
						 *          закрытием соединения дочитан полностью, переносит параметры ответа в контекст
						 *          и устанавливает состояние завершённого обмена.
						 *
						 * @param ctx объект контекста для установки параметров ответа
						 *
						 * \~english
						 * @brief Method of the notification about the completion of the stream of the data from the target node
						 *
						 * @details Called at the closing of the connection by the target node. If the answer framed
						 *          by the closing of the connection is read out fully, transfers the parameters of the answer into the context
						 *          and sets the state of the completed exchange.
						 *
						 * @param ctx object of the context for the setting of the parameters of the answer
						 *
						 * \~
						 */
						void eofResponse(ctx_t & ctx) noexcept;
						/**
						 * \~russian
						 * @brief Метод сборки ответа 101 Switching Protocols
						 *
						 * @details Собирает ответ 101 Switching Protocols для переключения протокола
						 *          по запросу Upgrade: копирует заголовки ответа целевого узла, сохраняя
						 *          заголовки переключения (Connection, Upgrade), тела не несёт. После
						 *          выдачи ответа соединение переходит в режим туннеля (mode TUNNEL).
						 *
						 * @param ctx объект контекста с параметрами ответа целевого узла
						 * @return    результат сборки ответа
						 *
						 * \~english
						 * @brief Method of the assembly of the answer 101 Switching Protocols
						 *
						 * @details Assembles the answer 101 Switching Protocols for the switching of the protocol
						 *          by the request Upgrade: copies the headers of the answer of the target node, preserving
						 *          the headers of the switching (Connection, Upgrade), carries no body. After
						 *          the issuing of the answer the connection passes into the mode of the tunnel (mode TUNNEL).
						 *
						 * @param ctx object of the context with the parameters of the answer of the target node
						 * @return    result of the assembly of the answer
						 *
						 * \~
						 */
						bool switchProtocol(ctx_t & ctx) noexcept;
					public:
						/**
						 * \~russian
						 * @brief Метод сборки заголовков пересылаемого запроса
						 *
						 * @details Собирает блок заголовков запроса для режима FORWARD без тела:
						 *          заголовок Host по адресату, заголовки клиента без hop-by-hop,
						 *          Via и Connection. Применяется в потоковом режиме, когда тело
						 *          передаётся дальше фрагментами через forwardChunk.
						 *
						 * @param ctx  объект контекста с параметрами запроса клиента
						 * @param wire ссылка на строку для приёма собранных байтов заголовков
						 * @return     результат сборки заголовков
						 *
						 * \~english
						 * @brief Method of the assembly of the headers of a forwarded request
						 *
						 * @details Assembles the header block of a request for the mode FORWARD without
						 *          a body: the header Host by the addressee, the headers of the client
						 *          without hop-by-hop ones, Via and Connection. Used in the streaming mode,
						 *          when the body is passed further in fragments via forwardChunk.
						 *
						 * @param ctx  object of the context with the parameters of the request of the client
						 * @param wire reference to the string for the reception of the assembled header octets
						 * @return     result of the assembly of the headers
						 *
						 * \~
						 */
						bool forwardHead(ctx_t & ctx, string & wire) noexcept;
						/**
						 * \~russian
						 * @brief Метод сборки пересылаемого запроса к целевому узлу в origin-form
						 *
						 * @details Собирает запрос для режима FORWARD: переписывает цель из absolute-form
						 *          в origin-form, выставляет заголовок Host по адресату, копирует заголовки
						 *          клиента, исключая не пересылаемые (hop-by-hop, названные токенами Connection,
						 *          Proxy-Authorization/Proxy-Connection), добавляет заголовок Via. Тело и трейлеры
						 *          кадрируются заново. Собранные байты возвращаются вызывающей стороне для отправки
						 *          целевому узлу.
						 *
						 * @param ctx  объект контекста с параметрами запроса клиента
						 * @param wire ссылка на строку для приёма собранных байтов запроса
						 * @return     результат сборки запроса
						 *
						 * \~english
						 * @brief Method of the assembly of a forwarded request to the target node in origin-form
						 *
						 * @details Assembles a request for the mode FORWARD: rewrites the target from absolute-form
						 *          into origin-form, sets the header Host by the addressee, copies the headers
						 *          of the client, excluding the not forwarded ones (hop-by-hop, the ones nominated by the tokens
						 *          of Connection, Proxy-Authorization/Proxy-Connection), adds the header Via. The body and the trailers
						 *          are framed anew. The assembled octets are returned to the calling side for the sending
						 *          to the target node.
						 *
						 * @param ctx  object of the context with the parameters of the request of the client
						 * @param wire reference to the string for the reception of the assembled octets of the request
						 * @return     result of the assembly of the request
						 *
						 * \~
						 */
						bool forwardRequest(ctx_t & ctx, string & wire) noexcept;
						/**
						 * \~russian
						 * @brief Метод сборки завершения пересылаемого запроса
						 *
						 * @details Завершает тело запроса: закрывает chunked-кадрирование либо
						 *          выдаёт завершающий блок трейлеров.
						 *
						 * @param trailers трейлеры запроса клиента
						 * @param wire     ссылка на строку для приёма собранных октетов
						 * @return         результат сборки завершения
						 *
						 * \~english
						 * @brief Method of the assembly of the completion of a forwarded request
						 *
						 * @details Completes the request body: closes the chunked framing or emits
						 *          the final trailer block.
						 *
						 * @param trailers trailers of the request of the client
						 * @param wire     reference to the string for the reception of the assembled octets
						 * @return         result of the assembly of the completion
						 *
						 * \~
						 */
						bool forwardTail(const fields_t & trailers, string & wire) noexcept;
						/**
						 * \~russian
						 * @brief Метод сборки фрагмента тела пересылаемого запроса
						 *
						 * @details Передаёт фрагмент тела отправителю с кадрированием, заданным
						 *          заголовками forwardHead (Content-Length либо chunked), и возвращает
						 *          готовые к отправке октеты.
						 *
						 * @param buffer буфер фрагмента тела
						 * @param size   размер фрагмента тела
						 * @param wire   ссылка на строку для приёма собранных октетов
						 * @return       результат сборки фрагмента
						 *
						 * \~english
						 * @brief Method of the assembly of a body fragment of a forwarded request
						 *
						 * @details Passes a body fragment to the sender with the framing set by the
						 *          forwardHead headers (Content-Length or chunked) and returns the octets
						 *          ready for sending.
						 *
						 * @param buffer buffer of the body fragment
						 * @param size   size of the body fragment
						 * @param wire   reference to the string for the reception of the assembled octets
						 * @return       result of the assembly of the fragment
						 *
						 * \~
						 */
						bool forwardChunk(const void * buffer, const size_t size, string & wire) noexcept;
					public:
						/**
						 * \~russian
						 * @brief Метод завершения потокового обмена ответа
						 *
						 * @details Фиксирует код ответа, переводит контекст в ожидание нового запроса
						 *          при сохранении соединения (с выдачей головы конвейера) либо в ошибку
						 *          обмена при закрытии.
						 *
						 * @param ctx объект контекста обмена
						 * @return    результат завершения обмена
						 *
						 * \~english
						 * @brief Method of the completion of the streaming answer exchange
						 *
						 * @details Fixes the answer code, moves the context to the waiting for a new request
						 *          on a kept-alive connection (surfacing the pipeline head) or to an exchange
						 *          error on closure.
						 *
						 * @param ctx object of the exchange context
						 * @return    exchange completion result
						 *
						 * \~
						 */
						bool streamComplete(ctx_t & ctx) noexcept;
						/**
						 * \~russian
						 * @brief Метод сборки промежуточного ответа 100 Continue
						 *
						 * @details Собирает информационный ответ 100 Continue для клиента, ожидающего
						 *          продолжения передачи тела запроса (Expect: 100-continue). Ответ тела
						 *          не несёт; после отправки вызывается consume(). Вызывается до получения
						 *          тела запроса, когда заголовки уже разобраны.
						 *
						 * @param ctx объект контекста для установки параметров сообщения
						 * @return    результат сборки ответа
						 *
						 * \~english
						 * @brief Method of the assembly of the interim answer 100 Continue
						 *
						 * @details Assembles the informational answer 100 Continue for the client expecting
						 *          the continuation of the transmission of the body of the request (Expect: 100-continue). The answer carries
						 *          no body; after the sending consume() is called. It is called before the receipt
						 *          of the body of the request, when the headers are already parsed.
						 *
						 * @param ctx object of the context for the setting of the parameters of the message
						 * @return    result of the assembly of the answer
						 *
						 * \~
						 */
						bool continueResponse(ctx_t & ctx) noexcept;
						/**
						 * \~russian
						 * @brief Метод сборки заголовков пересылаемого ответа
						 *
						 * @details Собирает блок заголовков ответа клиенту без тела по разобранному
						 *          ответу целевого узла: код состояния, заголовки без hop-by-hop,
						 *          Date и chunked-кадрирование потокового тела.
						 *
						 * @param ctx  объект контекста обмена
						 * @param wire ссылка на строку для приёма собранных байтов заголовков
						 * @return     результат сборки заголовков ответа
						 *
						 * \~english
						 * @brief Method of the assembly of the headers of a forwarded answer
						 *
						 * @details Assembles the response header block to the client without a body
						 *          from the parsed answer of the target node: the status code, the headers
						 *          without hop-by-hop ones, Date and the chunked framing of the streaming body.
						 *
						 * @param ctx  object of the exchange context
						 * @param wire reference to the string for the reception of the assembled header octets
						 * @return     result of the assembly of the answer headers
						 *
						 * \~
						 */
						bool responseHead(ctx_t & ctx, string & wire) noexcept;
						/**
						 * \~russian
						 * @brief Метод сборки завершения пересылаемого ответа
						 *
						 * @details Завершает тело ответа: закрывает chunked-кадрирование либо
						 *          выдаёт завершающий блок трейлеров.
						 *
						 * @param trailers трейлеры ответа целевого узла
						 * @param wire     ссылка на строку для приёма собранных октетов
						 * @return         результат сборки завершения
						 *
						 * \~english
						 * @brief Method of the assembly of the completion of a forwarded answer
						 *
						 * @details Completes the response body: closes the chunked framing or emits
						 *          the final trailer block.
						 *
						 * @param trailers trailers of the answer of the target node
						 * @param wire     reference to the string for the reception of the assembled octets
						 * @return         result of the assembly of the completion
						 *
						 * \~
						 */
						bool responseTail(const fields_t & trailers, string & wire) noexcept;
						/**
						 * \~russian
						 * @brief Метод сборки фрагмента тела пересылаемого ответа
						 *
						 * @details Передаёт фрагмент тела ответа отправителю с chunked-кадрированием
						 *          и возвращает готовые к отправке октеты.
						 *
						 * @param buffer буфер фрагмента тела
						 * @param size   размер фрагмента тела
						 * @param wire   ссылка на строку для приёма собранных октетов
						 * @return       результат сборки фрагмента
						 *
						 * \~english
						 * @brief Method of the assembly of a body fragment of a forwarded answer
						 *
						 * @details Passes a response body fragment to the sender with the chunked framing
						 *          and returns the octets ready for sending.
						 *
						 * @param buffer buffer of the body fragment
						 * @param size   size of the body fragment
						 * @param wire   reference to the string for the reception of the assembled octets
						 * @return       result of the assembly of the fragment
						 *
						 * \~
						 */
						bool responseChunk(const void * buffer, const size_t size, string & wire) noexcept;
					public:
						/**
						 * \~russian
						 * @brief Метод сборки ответа ошибки прокси
						 *
						 * @details Собирает ответ ошибки (400/403/502/504/505 и др.) с кратким телом
						 *          и заголовком Connection: close и переводит контекст в состояние ошибки
						 *          обмена: соединение подлежит закрытию после отправки ответа.
						 *
						 * @param ctx  объект контекста для установки параметров сообщения
						 * @param code код состояния ответа ошибки
						 * @return     результат сборки ответа
						 *
						 * \~english
						 * @brief Method of the assembly of an answer of an error of the proxy
						 *
						 * @details Assembles the answer of an error (400/403/502/504/505 and others) with a short body
						 *          and the header Connection: close and transfers the context into the state of the error
						 *          of the exchange: the connection is subject to the closing after the sending of the answer.
						 *
						 * @param ctx  object of the context for the setting of the parameters of the message
						 * @param code code of the state of the answer of the error
						 * @return     result of the assembly of the answer
						 *
						 * \~
						 */
						bool failure(ctx_t & ctx, const uint16_t code) noexcept;
						/**
						 * \~russian
						 * @brief Метод установки страницы ошибки для кода состояния
						 *
						 * \~english
						 * @brief Method setting an error page for a status code
						 *
						 * \~
						 */
						void errorPage(const uint16_t code, const string & body) noexcept;
					public:
						/**
						 * \~russian
						 * @brief Метод получения признака потоковой передачи тела запроса
						 *
						 * @return признак потоковой передачи тела запроса
						 *
						 * \~english
						 * @brief Method obtaining the streaming flag of the request body
						 *
						 * @return streaming flag of the request body
						 *
						 * \~
						 */
						bool streamingRequest() const noexcept;
						/**
						 * \~russian
						 * @brief Метод получения признака потоковой передачи тела ответа
						 *
						 * @return признак потоковой передачи тела ответа
						 *
						 * \~english
						 * @brief Method obtaining the streaming flag of the response body
						 *
						 * @return streaming flag of the response body
						 *
						 * \~
						 */
						bool streamingResponse() const noexcept;
						/**
						 * \~russian
						 * @brief Метод включения потокового режима тела
						 *
						 * \~english
						 * @brief Method enabling streaming body mode
						 *
						 * \~
						 */
						void streaming(const bool mode, body_callback_t request = nullptr, body_callback_t response = nullptr) noexcept;
					public:
						/**
						 * \~russian
						 * @brief Метод сборки пересылаемого ответа целевого узла
						 *
						 * @details Собирает ответ целевого узла для режима FORWARD: копирует заголовки
						 *          узла, исключая не пересылаемые (hop-by-hop и названные токенами
						 *          Connection), заново кадрирует тело и трейлеры. Ответ на HEAD тела
						 *          не несёт. По завершении выдачи контекст переходит к следующему запросу
						 *          конвейера либо к ожиданию нового запроса (keep-alive).
						 *
						 * @param ctx      объект контекста для установки параметров сообщения
						 * @param code     код состояния ответа целевого узла
						 * @param headers  заголовки ответа целевого узла
						 * @param body     тело ответа целевого узла
						 * @param trailers трейлеры ответа целевого узла
						 * @return         результат сборки ответа
						 *
						 * \~english
						 * @brief Method of the assembly of a forwarded answer of the target node
						 *
						 * @details Assembles the answer of the target node for the mode FORWARD: copies the headers
						 *          of the node, excluding the not forwarded ones (hop-by-hop and the ones nominated by the tokens
						 *          of Connection), frames the body and the trailers anew. An answer to HEAD carries
						 *          no body. On the completion of the issuing the context passes to the next request
						 *          of the pipeline or to the waiting for a new request (keep-alive).
						 *
						 * @param ctx      object of the context for the setting of the parameters of the message
						 * @param code     code of the state of the answer of the target node
						 * @param headers  headers of the answer of the target node
						 * @param body     body of the answer of the target node
						 * @param trailers trailers of the answer of the target node
						 * @return         result of the assembly of the answer
						 *
						 * \~
						 */
						bool response(ctx_t & ctx, const uint16_t code, const fields_t & headers, const string & body, const fields_t & trailers) noexcept;
					public:
						/**
						 * \~russian
						 * @brief Метод извлечения буфера ответа клиенту
						 *
						 * @details Буфер принадлежит отправителю и действителен до следующего вызова
						 *          методов модуля; после отправки вызывается consume().
						 *
						 * @param buffer указатель на буфер для извлечения данных
						 * @param size   ссылка на размер буфера для извлечения данных
						 * @param ctx    объект контекста для установки параметров сообщения
						 * @return       результат извлечения данных в буфер
						 *
						 * \~english
						 * @brief Method of the extraction of the buffer of an answer to the client
						 *
						 * @details The buffer belongs to the sender and is valid until the next call
						 *          of the methods of the module; after the sending consume() is called.
						 *
						 * @param buffer pointer to the buffer for the extraction of the data
						 * @param size   reference to the size of the buffer for the extraction of the data
						 * @param ctx    object of the context for the setting of the parameters of the message
						 * @return       result of the extraction of the data into the buffer
						 *
						 * \~
						 */
						bool buffer(uint8_t ** buffer, size_t & size, ctx_t & ctx) noexcept;
						/**
						 * \~russian
						 * @brief Метод парсинга входящих данных от клиента
						 *
						 * @details Потребляет байты запросов клиента и двигает состояние контекста.
						 *          Возвращает число потреблённых байтов: хвост буфера за ними после
						 *          установки туннеля принадлежит прикладному обмену, а не парсеру.
						 *          Поддерживается конвейер запросов: несколько сообщений в одном буфере
						 *          разбираются по порядку и ставятся в очередь без потерь.
						 *
						 * @param buffer бинарный буфер входящих данных
						 * @param size   размер бинарного буфера входящих данных
						 * @param ctx    объект для извлечения параметров сообщения
						 * @return       количество потреблённых байт данных
						 *
						 * \~english
						 * @brief Method of the parsing of the incoming data from the client
						 *
						 * @details Consumes the octets of the requests of the client and moves the state of the context.
						 *          Returns the number of the consumed octets: the tail of the buffer behind them after
						 *          the establishment of the tunnel belongs to the application exchange, not to the parser.
						 *          The pipeline of the requests is supported: several messages in one buffer
						 *          are parsed in order and placed into the queue without losses.
						 *
						 * @param buffer binary buffer of the incoming data
						 * @param size   size of the binary buffer of the incoming data
						 * @param ctx    object for the extraction of the parameters of the message
						 * @return       number of the consumed octets of the data
						 *
						 * \~
						 */
						size_t parse(const void * buffer, const size_t size, ctx_t & ctx) noexcept;
						/**
						 * \~russian
						 * @brief Метод парсинга входящих данных от целевого узла
						 *
						 * @details Потребляет байты ответа целевого узла в режиме FORWARD и по завершении
						 *          разбора переносит код состояния, заголовки, тело и трейлеры ответа в контекст,
						 *          устанавливая состояние завершённого обмена. Возвращает число потреблённых байтов.
						 *          Ответ, кадрируемый закрытием соединения, дочитывается вызовом eofResponse().
						 *
						 * @param buffer бинарный буфер входящих данных
						 * @param size   размер бинарного буфера входящих данных
						 * @param ctx    объект для извлечения параметров ответа
						 * @return       количество потреблённых байт данных
						 *
						 * \~english
						 * @brief Method of the parsing of the incoming data from the target node
						 *
						 * @details Consumes the octets of the answer of the target node in the mode FORWARD and on the completion
						 *          of the parsing transfers the code of the state, the headers, the body and the trailers of the answer into the context,
						 *          setting the state of the completed exchange. Returns the number of the consumed octets.
						 *          An answer framed by the closing of the connection is read out by the call of eofResponse().
						 *
						 * @param buffer binary buffer of the incoming data
						 * @param size   size of the binary buffer of the incoming data
						 * @param ctx    object for the extraction of the parameters of the answer
						 * @return       number of the consumed octets of the data
						 *
						 * \~
						 */
						size_t parseResponse(const void * buffer, const size_t size, ctx_t & ctx) noexcept;
					public:
						/**
						 * \~russian
						 * @brief Конструктор класса сервера для работы с HTTP-прокси
						 *
						 * \~english
						 * @brief Constructor of the class
						 *
						 * \~
						 */
						explicit Server() noexcept;
						/**
						 * \~russian
						 * @brief Деструктор класса сервера для работы с HTTP-прокси
						 *
						 * \~english
						 * @brief Destructor of the class
						 *
						 * \~
						 */
						~Server() noexcept;
				} server_t;
			};
		};
	};
};

/**
 * Возвращаем системные макросы потребителю библиотеки:
 * имена, подавленные в начале файла, снова принадлежат ему
 */
#include "../../../sys/macro/restore.hpp"

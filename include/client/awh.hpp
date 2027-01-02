/**
 * @file awh.hpp
 * @date 2026-12-23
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
 * @brief Заголовочный файл единого клиентского фасада AWH — выбор HTTP или Websocket
 *        по схеме URL и режиму, асинхронный и синхронный HTTP, прокси из URL
 *
 * \~english
 * @brief Header file of the unified AWH client facade — choosing HTTP or Websocket
 *        by the URL scheme and mode, asynchronous and synchronous HTTP, proxy from URL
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
#include <cstdint>
#include <string_view>
#include <type_traits>
#include <unordered_map>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "web.hpp"
#include "websocket.hpp"
#include "../net/uri.hpp"
#include "../sys/callback.hpp"
#include "../proto/quic/params.hpp"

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
	 * @brief Пространство имён клиентских фасадов
	 *
	 * \~english
	 * @brief Namespace of the client facades
	 *
	 * \~
	 */
	namespace client {
		/**
		 * \~russian
		 * @brief Класс единого клиента AWH
		 *
		 * @details Один экземпляр обслуживает одно активное соединение. Протокол
		 *          выбирается по схеме URL и режиму: http и https дают HTTP, ws и wss
		 *          дают Websocket. Для HTTP доступны асинхронный и синхронный режимы,
		 *          для Websocket — только асинхронный.
		 *
		 * \~english
		 * @brief Class of the unified AWH client
		 *
		 * @details One instance serves one active connection. The protocol is selected
		 *          by the URL scheme and mode: http and https give HTTP, ws and wss
		 *          give Websocket. HTTP supports asynchronous and synchronous modes,
		 *          Websocket supports the asynchronous mode only.
		 *
		 * \~
		 */
		typedef class __AWH_SHARED_EXPORT__ Awh {
			private:
				/**
				 * \~russian
				 * @brief Состояние синхронного HTTP-обмена
				 *
				 * \~english
				 * @brief Synchronous HTTP Exchange Status
				 *
				 * \~
				 */
				struct Sync;
			public:
				/**
				 * \~russian
				 * @brief Режим выбора прикладного протокола
				 *
				 * \~english
				 * @brief Mode of selecting the application protocol
				 *
				 * \~
				 */
				enum class mode_t : uint8_t {
					AUTO      = 0x00, // Протокол выбирается по схеме URL
					HTTP      = 0x01, // Принудительно используется HTTP
					WEBSOCKET = 0x02  // Принудительно используется Websocket
				};
			public:
				/**
				 * \~russian
				 * @brief Функция произвольного кодека компрессии
				 *
				 * \~english
				 * @brief Function of an arbitrary compression codec
				 *
				 * \~
				 */
				using compress_callback_t = web_t::compress_callback_t;
				/**
				 * \~russian
				 * @brief Функция произвольного кодека декомпрессии
				 *
				 * \~english
				 * @brief Function of an arbitrary decompression codec
				 *
				 * \~
				 */
				using decompress_callback_t = web_t::decompress_callback_t;
			private:
				/**
				 * \~russian
				 * @brief Структура активации компрессии/декомпрессии Websocket
				 *
				 * \~english
				 * @brief Websocket Compression/Decompression Activation Structure
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Permessage {
					// Признак сжатия исходящих сообщений permessage-deflate
					bool encode;
					// Признак приёма сжатых сообщений permessage-deflate
					bool decode;
					/**
					 * \~russian
					 * @brief Конструктор структуры активации компрессии/декомпрессии Websocket
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit Permessage() noexcept;
				} permessage_t;
			public:
				/**
				 * \~russian
				 * @brief Класс результата синхронного HTTP-запроса
				 *
				 * \~english
				 * @brief Result class of a synchronous HTTP request
				 *
				 * \~
				 */
				typedef class __AWH_SHARED_EXPORT__ Response {
					public:
						// Код состояния HTTP
						uint16_t code;
						// Код ошибки обмена: 0 — нет ошибки, 1 — сбой обмена, 2 — цикл занят, 3 — таймаут
						uint16_t error;
					public:
						// Итоговый адрес запроса после перенаправлений
						uri_t url;
					public:
						// Сообщение кода состояния HTTP
						string message;
					public:
						// Заголовки ответа
						proto::http::headers_t headers;
					public:
						// Тело ответа
						vector <uint8_t> body;
					public:
						/**
						 * \~russian
						 * @brief Метод проверки успешного ответа
						 *
						 * @return результат проверки
						 *
						 * \~english
						 * @brief Method of checking a successful response
						 *
						 * @return result of the checking
						 *
						 * \~
						 */
						bool ok() const noexcept;
					public:
						/**
						 * \~russian
						 * @brief Конструктор класса результата синхронного HTTP-запроса
						 *
						 * \~english
						 * @brief Constructor of the class
						 *
						 * \~
						 */
						explicit Response() noexcept;
				} response_t;
			private:
				// Предел автоматических перенаправлений
				uint8_t _redirects;
			private:
				// Таймаут синхронного HTTP-обмена в миллисекундах
				uint32_t _timeout;
			private:
				// Идентификатор активной Websocket-сессии
				uint64_t _wid;
			private:
				// Адрес активного назначения
				uri_t _url;
				// Адрес прокси-сервера
				uri_t _proxy;
				// Выбранный режим прикладного протокола
				mode_t _mode;
				// Объект управления функциями обратного вызова
				callback_t _callback;
			private:
				// Параметры компрессии Websocket-сессии
				permessage_t _permessage;
			private:
				// Идентификатор шаблона контекста безопасности TLS
				tls::coder::id_t _ctl;
			private:
				// Тип сокета транспорта
				event::type_t _type;
				// Семейство адресов транспорта
				event::family_t _family;
				// Протокол транспорта
				event::protocol_t _protocol;
			private:
				// Тип сокета целевого транспорта прокси-сервера
				event::type_t _proxyTargetType;
				// Тип сокета транспорта обмена с прокси-сервером
				event::type_t _proxyExchangeType;
			private:
				// Протокол целевого транспорта прокси-сервера
				event::protocol_t _proxyTargetProtocol;
				// Протокол транспорта обмена с прокси-сервером
				event::protocol_t _proxyExchangeProtocol;
			private:
				// Алгоритм хэширования HTTP-авторизации
				proto::http::auth_t::hash_t _hash;
				// Схема HTTP-авторизации
				proto::http::auth_t::type_t _scheme;
			private:
				// Версия протокола HTTP
				proto::http::version_t _version;
				// Транспортные параметры соединения QUIC
				proto::quic::params::params_t _quic;
			private:
				// Логин пользователя HTTP-авторизации
				string _user;
				// Пароль пользователя HTTP-авторизации
				string _pass;
			private:
				// Метка подписи запроса HMAC
				string _label;
				// Токен доступа BEARER
				string _token;
				// Значение заголовка Origin запроса Websocket
				string _origin;
			private:
				// Секретный ключ подписи HMAC
				string _key;
				// Идентификатор ключа подписи HMAC
				string _keyId;
			private:
				// Список предлагаемых подпротоколов Websocket
				vector <string> _subprotocols;
				// Список поддерживаемых встроенных кодеков компрессии
				vector <compressor::method_t> _compressors;
			private:
				// Карта произвольных кодеков компрессии и декомпрессии по имени кодирования
				unordered_map <string, pair <compress_callback_t, decompress_callback_t>> _codecs;
			private:
				// Объект HTTP-клиента
				unique_ptr <web_t> _web;
				// Объект Websocket-клиента
				unique_ptr <websocket_t> _websocket;
			private:
				// Объект DNS-резолвера
				unit::dns_t * _dns;
			private:
				/**
				 * \~russian
				 * @brief Метод передачи общих откликов HTTP-клиенту
				 *
				 * @param client объект HTTP-клиента
				 *
				 * \~english
				 * @brief Method of passing common callbacks to the HTTP client
				 *
				 * @param client HTTP client object
				 *
				 * \~
				 */
				void subscribe(web_t & client) noexcept;
				/**
				 * \~russian
				 * @brief Метод передачи общих откликов Websocket-клиенту
				 *
				 * @param client объект Websocket-клиента
				 *
				 * \~english
				 * @brief Method of passing common callbacks to the Websocket client
				 *
				 * @param client Websocket client object
				 *
				 * \~
				 */
				void subscribe(websocket_t & client) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод проверки применимости режима к схеме URL
				 *
				 * @param url адрес назначения
				 * @return    выбранный прикладной протокол либо NONE при отказе
				 *
				 * \~english
				 * @brief Method of checking the applicability of the mode to the URL scheme
				 *
				 * @param url destination address
				 * @return    selected application protocol or NONE at refusal
				 *
				 * \~
				 */
				mode_t select(const uri_t & url) const noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод настройки HTTP-клиента по адресу
				 *
				 * @param client объект HTTP-клиента
				 * @param url    адрес назначения
				 * @return       результат настройки
				 *
				 * \~english
				 * @brief Method of configuring the HTTP client by the address
				 *
				 * @param client HTTP client object
				 * @param url    destination address
				 * @return       result of the configuration
				 *
				 * \~
				 */
				bool setup(web_t & client, const uri_t & url) noexcept;
				/**
				 * \~russian
				 * @brief Метод настройки Websocket-клиента по адресу
				 *
				 * @param client объект Websocket-клиента
				 * @param url    адрес назначения
				 * @return       результат настройки
				 *
				 * \~english
				 * @brief Method of configuring the Websocket client by the address
				 *
				 * @param client Websocket client object
				 * @param url    destination address
				 * @return       result of the configuration
				 *
				 * \~
				 */
				bool setup(websocket_t & client, const uri_t & url) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод подготовки заголовков HTTP-запроса
				 *
				 * @param headers исходные заголовки
				 * @param url     адрес запроса
				 * @return        подготовленные заголовки
				 *
				 * \~english
				 * @brief Method of preparing the HTTP request headers
				 *
				 * @param headers source headers
				 * @param url     request address
				 * @return        prepared headers
				 *
				 * \~
				 */
				proto::http::headers_t headers(const proto::http::headers_t & headers, const uri_t & url) const noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод отложенного освобождения клиента синхронного обмена
				 *
				 * @details Ждёт несколько оборотов активного цикла, чтобы движок успел
				 *          собрать уничтоженные события клиента до освобождения объекта.
				 *
				 * @param state состояние синхронного обмена
				 * @param turns число оставшихся оборотов цикла
				 *
				 * \~english
				 * @brief Method of the deferred release of a synchronous exchange client
				 *
				 * @details Waits several turns of the active loop so the engine can
				 *          collect the destroyed events of the client before releasing the object.
				 *
				 * @param state state of the synchronous exchange
				 * @param turns number of remaining loop turns
				 *
				 * \~
				 */
				static void reap(const shared_ptr <Sync> & state, const uint8_t turns) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод остановки активного клиента
				 *
				 * \~english
				 * @brief Method of stopping the active client
				 *
				 * \~
				 */
				void stop() noexcept;
				/**
				 * \~russian
				 * @brief Метод запуска активного клиента
				 *
				 * \~english
				 * @brief Method of starting the active client
				 *
				 * \~
				 */
				void start() noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод подготовки подключения по адресу
				 *
				 * @param url адрес назначения
				 * @return    результат подготовки
				 *
				 * \~english
				 * @brief Method of preparing the connection by the address
				 *
				 * @param url destination address
				 * @return    result of the preparation
				 *
				 * \~
				 */
				bool open(const uri_t & url) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения режима прикладного протокола
				 *
				 * @return режим прикладного протокола
				 *
				 * \~english
				 * @brief Method of getting the application protocol mode
				 *
				 * @return application protocol mode
				 *
				 * \~
				 */
				mode_t mode() const noexcept;
				/**
				 * \~russian
				 * @brief Метод установки режима прикладного протокола
				 *
				 * @param mode режим прикладного протокола
				 *
				 * \~english
				 * @brief Method of setting the application protocol mode
				 *
				 * @param mode application protocol mode
				 *
				 * \~
				 */
				void mode(const mode_t mode) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения таймаута синхронного HTTP-обмена
				 *
				 * @return таймаут в миллисекундах
				 *
				 * \~english
				 * @brief Method of getting the timeout of the synchronous HTTP exchange
				 *
				 * @return timeout in milliseconds
				 *
				 * \~
				 */
				uint32_t timeout() const noexcept;
				/**
				 * \~russian
				 * @brief Метод установки таймаута синхронного HTTP-обмена
				 *
				 * @param msec таймаут в миллисекундах (ноль отключает ограничение)
				 *
				 * \~english
				 * @brief Method of setting the timeout of the synchronous HTTP exchange
				 *
				 * @param msec timeout in milliseconds (zero disables the limit)
				 *
				 * \~
				 */
				void timeout(const uint32_t msec) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки значения заголовка Origin запроса Websocket
				 *
				 * @param origin значение заголовка Origin запроса переключения протокола
				 *
				 * \~english
				 * @brief Method of setting the value of the Origin header of a Websocket request
				 *
				 * @param origin value of the Origin header of the protocol switching request
				 *
				 * \~
				 */
				void origin(string_view origin) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки предела автоматических перенаправлений
				 *
				 * @param limit предел перенаправлений на цепочку запроса (ноль отключает)
				 *
				 * \~english
				 * @brief Method of setting the limit of automatic redirects
				 *
				 * @param limit limit of the redirects per request chain (zero disables)
				 *
				 * \~
				 */
				void redirects(const uint8_t limit = 15) noexcept;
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
				void callback(const callback_t & callback) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки адреса прокси-сервера
				 *
				 * @param proxy адрес прокси-сервера
				 *
				 * \~english
				 * @brief Method of setting the proxy server address
				 *
				 * @param proxy proxy server address
				 *
				 * \~
				 */
				void proxy(const uri_t & proxy) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки целевого транспорта прокси-сервера
				 *
				 * @param type     тип сокета целевого транспорта прокси-сервера
				 * @param protocol протокол целевого транспорта прокси-сервера
				 *
				 * \~english
				 * @brief Method of setting the target transport of the proxy server
				 *
				 * @param type     socket type of the target transport of the proxy server
				 * @param protocol transport protocol of the target transport of the proxy server
				 *
				 * \~
				 */
				void proxyTarget(const event::type_t type, const event::protocol_t protocol) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки транспорта обмена с прокси-сервером
				 *
				 * @param type     тип сокета транспорта обмена с прокси-сервером
				 * @param protocol протокол транспорта обмена с прокси-сервером
				 *
				 * \~english
				 * @brief Method of setting the transport of the exchange with the proxy server
				 *
				 * @param type     socket type of the transport of the exchange with the proxy server
				 * @param protocol transport protocol of the exchange with the proxy server
				 *
				 * \~
				 */
				void proxyExchange(const event::type_t type, const event::protocol_t protocol) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод включения permessage-deflate
				 *
				 * @param enabled признак включения сжатия сообщений
				 *
				 * \~english
				 * @brief Method of enabling permessage-deflate
				 *
				 * @param enabled sign of enabling message compression
				 *
				 * \~
				 */
				void permessageDeflate(const bool enabled = true) noexcept;
				/**
				 * \~russian
				 * @brief Метод включения направления permessage-deflate
				 *
				 * @param event   направление обработки данных
				 * @param enabled признак включения сжатия направления
				 *
				 * \~english
				 * @brief Method of enabling a direction of permessage-deflate
				 *
				 * @param event   direction of the data processing
				 * @param enabled sign of enabling the compression of the direction
				 *
				 * \~
				 */
				void permessageDeflate(const compressor::event_t event, const bool enabled) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки списка предлагаемых подпротоколов Websocket
				 *
				 * @param subprotocols список предлагаемых подпротоколов
				 *
				 * \~english
				 * @brief Method of setting the list of the offered Websocket subprotocols
				 *
				 * @param subprotocols list of the offered subprotocols
				 *
				 * \~
				 */
				void subprotocols(const vector <string> & subprotocols) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки версии протокола HTTP
				 *
				 * @param version версия протокола HTTP
				 *
				 * \~english
				 * @brief Method of setting the HTTP protocol version
				 *
				 * @param version HTTP protocol version
				 *
				 * \~
				 */
				void version(const proto::http::version_t version) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки транспортных параметров QUIC
				 *
				 * @param params транспортные параметры соединения QUIC
				 *
				 * \~english
				 * @brief Method of setting the transport parameters of QUIC
				 *
				 * @param params transport parameters of the QUIC connection
				 *
				 * \~
				 */
				void params(const proto::quic::params::params_t & params) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки транспорта
				 *
				 * @param type     тип сокета транспорта
				 * @param protocol протокол транспорта
				 *
				 * \~english
				 * @brief Method of setting the transport
				 *
				 * @param type     socket type of the transport
				 * @param protocol protocol of the transport
				 *
				 * \~
				 */
				void transport(const event::type_t type, const event::protocol_t protocol) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки списка встроенных кодеков компрессии
				 *
				 * @param compressors список методов компрессии
				 *
				 * \~english
				 * @brief Method of setting the list of the built-in compression codecs
				 *
				 * @param compressors list of the compression methods
				 *
				 * \~
				 */
				void compressors(const vector <compressor::method_t> & compressors) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки произвольного кодека компрессии и декомпрессии
				 *
				 * @param encoding   имя кодирования (content-coding)
				 * @param compress   функция компрессии
				 * @param decompress функция декомпрессии
				 *
				 * \~english
				 * @brief Method of setting an arbitrary compression and decompression codec
				 *
				 * @param encoding   name of the encoding (content-coding)
				 * @param compress   compression function
				 * @param decompress decompression function
				 *
				 * \~
				 */
				void codec(const string_view encoding, compress_callback_t compress, decompress_callback_t decompress) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки схемы HTTP-авторизации
				 *
				 * @param type схема HTTP-авторизации
				 * @param hash алгоритм хэширования
				 *
				 * \~english
				 * @brief Method of setting the HTTP authorization scheme
				 *
				 * @param type HTTP authorization scheme
				 * @param hash hashing algorithm
				 *
				 * \~
				 */
				void scheme(const proto::http::auth_t::type_t type, const proto::http::auth_t::hash_t hash = proto::http::auth_t::hash_t::NONE) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки логина пользователя
				 *
				 * @param user логин пользователя
				 *
				 * \~english
				 * @brief Method of setting the user login
				 *
				 * @param user user login
				 *
				 * \~
				 */
				void user(string_view user) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки пароля пользователя
				 *
				 * @param pass пароль пользователя
				 *
				 * \~english
				 * @brief Method of setting the user password
				 *
				 * @param pass user password
				 *
				 * \~
				 */
				void pass(string_view pass) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки метки подписи запроса
				 *
				 * @param label метка подписи запроса
				 *
				 * \~english
				 * @brief Method of setting the label of the signing of the request
				 *
				 * @param label label of the signing of the request
				 *
				 * \~
				 */
				void label(string_view label) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки токена доступа
				 *
				 * @param token токен доступа
				 *
				 * \~english
				 * @brief Method of setting the access token
				 *
				 * @param token access token
				 *
				 * \~
				 */
				void token(string_view token) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки секретного ключа подписи HMAC
				 *
				 * @param key секретный ключ подписи HMAC
				 *
				 * \~english
				 * @brief Method of setting the secret key of the HMAC signature
				 *
				 * @param key secret key of the HMAC signature
				 *
				 * \~
				 */
				void key(string_view key) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки идентификатора ключа подписи HMAC
				 *
				 * @param keyId идентификатор ключа подписи HMAC
				 *
				 * \~english
				 * @brief Method of setting the identifier of the HMAC signature key
				 *
				 * @param keyId identifier of the HMAC signature key
				 *
				 * \~
				 */
				void keyId(string_view keyId) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод завершения поточной отправки HTTP-запроса
				 *
				 * @param rid идентификатор запроса
				 * @return    результат завершения
				 *
				 * \~english
				 * @brief Method of the completion of the streaming sending of an HTTP request
				 *
				 * @param rid request identifier
				 * @return    result of the completion
				 *
				 * \~
				 */
				bool sendEnd(const uint64_t rid) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки трейлеров HTTP-запроса
				 *
				 * @param rid      идентификатор запроса
				 * @param trailers трейлеры запроса
				 * @return         результат отправки
				 *
				 * \~english
				 * @brief Method of sending the trailers of an HTTP request
				 *
				 * @param rid      request identifier
				 * @param trailers request trailers
				 * @return         result of the sending
				 *
				 * \~
				 */
				bool sendTrailers(const uint64_t rid, const proto::http::headers_t & trailers) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки части тела HTTP-запроса
				 *
				 * @param rid       идентификатор запроса
				 * @param buffer    буфер части тела запроса
				 * @param size      размер буфера части тела запроса
				 * @param endStream признак завершения запроса
				 * @return          результат отправки
				 *
				 * \~english
				 * @brief Method of sending a part of the body of an HTTP request
				 *
				 * @param rid       request identifier
				 * @param buffer    buffer of the part of the request body
				 * @param size      size of the buffer of the part of the request body
				 * @param endStream sign of the completion of the request
				 * @return          result of the sending
				 *
				 * \~
				 */
				bool sendData(const uint64_t rid, const void * buffer, const size_t size, const bool endStream = false) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод начала поточной отправки HTTP-запроса заголовками
				 *
				 * @param method    метод запроса
				 * @param url       адрес запроса
				 * @param headers   заголовки запроса
				 * @param endStream признак завершения запроса заголовками
				 * @return          идентификатор запроса (ноль при отказе)
				 *
				 * \~english
				 * @brief Method of the beginning of the streaming sending of an HTTP request by headers
				 *
				 * @param method    request method
				 * @param url       request address
				 * @param headers   request headers
				 * @param endStream sign of the completion of the request by headers
				 * @return          request identifier (zero at refusal)
				 *
				 * \~
				 */
				uint64_t sendHeaders(const proto::http::method_t method, const uri_t & url, const proto::http::headers_t & headers = proto::http::headers_t(), const bool endStream = false) noexcept;
				/**
				 * \~russian
				 * @brief Метод асинхронной отправки HTTP-запроса
				 *
				 * @param method  метод запроса
				 * @param url     адрес запроса
				 * @param headers заголовки запроса
				 * @param buffer  буфер тела запроса
				 * @param size    размер буфера тела запроса
				 * @return        идентификатор запроса (ноль при отказе)
				 *
				 * \~english
				 * @brief Method of asynchronous sending of an HTTP request
				 *
				 * @param method  request method
				 * @param url     request address
				 * @param headers request headers
				 * @param buffer  request body buffer
				 * @param size    size of the request body buffer
				 * @return        request identifier (zero at refusal)
				 *
				 * \~
				 */
				uint64_t send(const proto::http::method_t method, const uri_t & url, const proto::http::headers_t & headers = proto::http::headers_t(), const void * buffer = nullptr, const size_t size = 0) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод выполнения синхронного GET-запроса
				 *
				 * @param url     адрес запроса
				 * @param headers заголовки запроса
				 * @return        результат запроса
				 *
				 * \~english
				 * @brief Method of performing a synchronous GET request
				 *
				 * @param url     request address
				 * @param headers request headers
				 * @return        request result
				 *
				 * \~
				 */
				response_t get(const uri_t & url, const proto::http::headers_t & headers = proto::http::headers_t()) noexcept;
				/**
				 * \~russian
				 * @brief Метод выполнения синхронного DELETE-запроса
				 *
				 * @param url     адрес запроса
				 * @param headers заголовки запроса
				 * @return        результат запроса
				 *
				 * \~english
				 * @brief Method of performing a synchronous DELETE request
				 *
				 * @param url     request address
				 * @param headers request headers
				 * @return        request result
				 *
				 * \~
				 */
				response_t del(const uri_t & url, const proto::http::headers_t & headers = proto::http::headers_t()) noexcept;
				/**
				 * \~russian
				 * @brief Метод выполнения синхронного HEAD-запроса
				 *
				 * @param url     адрес запроса
				 * @param headers заголовки запроса
				 * @return        результат запроса
				 *
				 * \~english
				 * @brief Method of performing a synchronous HEAD request
				 *
				 * @param url     request address
				 * @param headers request headers
				 * @return        request result
				 *
				 * \~
				 */
				response_t head(const uri_t & url, const proto::http::headers_t & headers = proto::http::headers_t()) noexcept;
				/**
				 * \~russian
				 * @brief Метод выполнения синхронного OPTIONS-запроса
				 *
				 * @param url     адрес запроса
				 * @param headers заголовки запроса
				 * @return        результат запроса
				 *
				 * \~english
				 * @brief Method of performing a synchronous OPTIONS request
				 *
				 * @param url     request address
				 * @param headers request headers
				 * @return        request result
				 *
				 * \~
				 */
				response_t options(const uri_t & url, const proto::http::headers_t & headers = proto::http::headers_t()) noexcept;
				/**
				 * \~russian
				 * @brief Метод выполнения синхронного PUT-запроса
				 *
				 * @param url     адрес запроса
				 * @param buffer  буфер тела запроса
				 * @param size    размер буфера тела запроса
				 * @param headers заголовки запроса
				 * @return        результат запроса
				 *
				 * \~english
				 * @brief Method of performing a synchronous PUT request
				 *
				 * @param url     request address
				 * @param buffer  request body buffer
				 * @param size    size of the request body buffer
				 * @param headers request headers
				 * @return        request result
				 *
				 * \~
				 */
				response_t put(const uri_t & url, const void * buffer, const size_t size, const proto::http::headers_t & headers = proto::http::headers_t()) noexcept;
				/**
				 * \~russian
				 * @brief Метод выполнения синхронного POST-запроса
				 *
				 * @param url     адрес запроса
				 * @param buffer  буфер тела запроса
				 * @param size    размер буфера тела запроса
				 * @param headers заголовки запроса
				 * @return        результат запроса
				 *
				 * \~english
				 * @brief Method of performing a synchronous POST request
				 *
				 * @param url     request address
				 * @param buffer  request body buffer
				 * @param size    size of the request body buffer
				 * @param headers request headers
				 * @return        request result
				 *
				 * \~
				 */
				response_t post(const uri_t & url, const void * buffer, const size_t size, const proto::http::headers_t & headers = proto::http::headers_t()) noexcept;
				/**
				 * \~russian
				 * @brief Метод выполнения синхронного PATCH-запроса
				 *
				 * @param url     адрес запроса
				 * @param buffer  буфер тела запроса
				 * @param size    размер буфера тела запроса
				 * @param headers заголовки запроса
				 * @return        результат запроса
				 *
				 * \~english
				 * @brief Method of performing a synchronous PATCH request
				 *
				 * @param url     request address
				 * @param buffer  request body buffer
				 * @param size    size of the request body buffer
				 * @param headers request headers
				 * @return        request result
				 *
				 * \~
				 */
				response_t patch(const uri_t & url, const void * buffer, const size_t size, const proto::http::headers_t & headers = proto::http::headers_t()) noexcept;
				/**
				 * \~russian
				 * @brief Метод выполнения синхронного HTTP-запроса
				 *
				 * @param method  метод запроса
				 * @param url     адрес запроса
				 * @param headers заголовки запроса
				 * @param buffer  буфер тела запроса
				 * @param size    размер буфера тела запроса
				 * @return        результат запроса
				 *
				 * \~english
				 * @brief Method of performing a synchronous HTTP request
				 *
				 * @param method  request method
				 * @param url     request address
				 * @param headers request headers
				 * @param buffer  request body buffer
				 * @param size    size of the request body buffer
				 * @return        request result
				 *
				 * \~
				 */
				response_t request(const proto::http::method_t method, const uri_t & url, const proto::http::headers_t & headers = proto::http::headers_t(), const void * buffer = nullptr, const size_t size = 0) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод отправки PING Websocket
				 *
				 * @param buffer буфер полезной нагрузки
				 * @param size   размер полезной нагрузки
				 * @return       результат отправки
				 *
				 * \~english
				 * @brief Method of sending a Websocket PING
				 *
				 * @param buffer payload buffer
				 * @param size   payload size
				 * @return       result of the sending
				 *
				 * \~
				 */
				bool ping(const void * buffer = nullptr, const size_t size = 0) noexcept;
				/**
				 * \~russian
				 * @brief Метод закрытия соединения
				 *
				 * @param code   код закрытия
				 * @param reason причина закрытия
				 *
				 * \~english
				 * @brief Method of closing the connection
				 *
				 * @param code   close code
				 * @param reason close reason
				 *
				 * \~
				 */
				void close(const uint64_t code = 1000, string_view reason = "") noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод отправки сообщения Websocket
				 *
				 * @param buffer буфер полезной нагрузки
				 * @param size   размер полезной нагрузки
				 * @param text   признак текстового сообщения
				 * @return       результат отправки
				 *
				 * \~english
				 * @brief Method of sending a Websocket message
				 *
				 * @param buffer payload buffer
				 * @param size   payload size
				 * @param text   sign of a text message
				 * @return       result of the sending
				 *
				 * \~
				 */
				bool sendMessage(const void * buffer, const size_t size, const bool text = true) noexcept;
				/**
				 * \~russian
				 * @brief Метод отправки сообщения Websocket в поток
				 *
				 * @param sid    идентификатор потока
				 * @param buffer буфер полезной нагрузки
				 * @param size   размер полезной нагрузки
				 * @param text   признак текстового сообщения
				 * @return       результат отправки
				 *
				 * \~english
				 * @brief Method of sending a Websocket message to a stream
				 *
				 * @param sid    stream identifier
				 * @param buffer payload buffer
				 * @param size   payload size
				 * @param text   sign of a text message
				 * @return       result of the sending
				 *
				 * \~
				 */
				bool sendMessage(const uint64_t sid, const void * buffer, const size_t size, const bool text = true) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Шаблон метода подключения функции обратного вызова
				 *
				 * @tparam T    тип функции обратного вызова
				 * @tparam Args аргументы функции обратного вызова
				 *
				 * \~english
				 * @brief Template of the callback function connection method
				 *
				 * @tparam T    callback function type
				 * @tparam Args callback function arguments
				 *
				 * \~
				 */
				template <typename T, class... Args>
				/**
				 * \~russian
				 * @brief Метод подключения функции обратного вызова
				 *
				 * @param name идентификатор функции обратного вызова
				 * @param args аргументы функции обратного вызова
				 * @return     идентификатор добавленной функции обратного вызова
				 *
				 * \~english
				 * @brief Method of connecting a callback function
				 *
				 * @param name callback function identifier
				 * @param args callback function arguments
				 * @return     identifier of the added callback function
				 *
				 * \~
				 */
				auto on(const char * name, Args... args) noexcept -> uint32_t {
					// Если мы получили название функции обратного вызова
					if(name != nullptr)
						// Устанавливаем функцию обратного вызова
						return this->_callback.on <T> (name, args...);
					// Возвращаем значение по умолчанию
					return 0;
				}
				/**
				 * \~russian
				 * @brief Шаблон метода подключения функции обратного вызова
				 *
				 * @tparam T    тип функции обратного вызова
				 * @tparam Args аргументы функции обратного вызова
				 *
				 * \~english
				 * @brief Template of the callback function connection method
				 *
				 * @tparam T    callback function type
				 * @tparam Args callback function arguments
				 *
				 * \~
				 */
				template <typename T, class... Args>
				/**
				 * \~russian
				 * @brief Метод подключения функции обратного вызова
				 *
				 * @param name идентификатор функции обратного вызова
				 * @param args аргументы функции обратного вызова
				 * @return     идентификатор добавленной функции обратного вызова
				 *
				 * \~english
				 * @brief Method of connecting a callback function
				 *
				 * @param name callback function identifier
				 * @param args callback function arguments
				 * @return     identifier of the added callback function
				 *
				 * \~
				 */
				auto on(string_view name, Args... args) noexcept -> uint32_t {
					// Если мы получили название функции обратного вызова
					if(!name.empty())
						// Устанавливаем функцию обратного вызова
						return this->_callback.on <T> (name, args...);
					// Возвращаем значение по умолчанию
					return 0;
				}
				/**
				 * \~russian
				 * @brief Шаблон метода подключения функции обратного вызова
				 *
				 * @tparam T    тип функции обратного вызова
				 * @tparam Args аргументы функции обратного вызова
				 *
				 * \~english
				 * @brief Template of the callback function connection method
				 *
				 * @tparam T    callback function type
				 * @tparam Args callback function arguments
				 *
				 * \~
				 */
				template <typename T, class... Args>
				/**
				 * \~russian
				 * @brief Метод подключения функции обратного вызова
				 *
				 * @param name идентификатор функции обратного вызова
				 * @param args аргументы функции обратного вызова
				 * @return     идентификатор добавленной функции обратного вызова
				 *
				 * \~english
				 * @brief Method of connecting a callback function
				 *
				 * @param name callback function identifier
				 * @param args callback function arguments
				 * @return     identifier of the added callback function
				 *
				 * \~
				 */
				auto on(const string & name, Args... args) noexcept -> uint32_t {
					// Если мы получили название функции обратного вызова
					if(!name.empty())
						// Устанавливаем функцию обратного вызова
						return this->_callback.on <T> (name, args...);
					// Возвращаем значение по умолчанию
					return 0;
				}
				/**
				 * \~russian
				 * @brief Шаблон метода подключения функции обратного вызова
				 *
				 * @tparam T    тип функции обратного вызова
				 * @tparam Args аргументы функции обратного вызова
				 *
				 * \~english
				 * @brief Template of the callback function connection method
				 *
				 * @tparam T    callback function type
				 * @tparam Args callback function arguments
				 *
				 * \~
				 */
				template <typename T, class... Args>
				/**
				 * \~russian
				 * @brief Метод подключения функции обратного вызова
				 *
				 * @param fid  идентификатор функции обратного вызова
				 * @param args аргументы функции обратного вызова
				 * @return     идентификатор добавленной функции обратного вызова
				 *
				 * \~english
				 * @brief Method of connecting a callback function
				 *
				 * @param fid  callback function identifier
				 * @param args callback function arguments
				 * @return     identifier of the added callback function
				 *
				 * \~
				 */
				auto on(const uint32_t fid, Args... args) noexcept -> uint32_t {
					// Если мы получили идентификатор функции обратного вызова
					if(fid > 0)
						// Устанавливаем функцию обратного вызова
						return this->_callback.on <T> (fid, args...);
					// Возвращаем значение по умолчанию
					return 0;
				}
				/**
				 * \~russian
				 * @brief Шаблон метода подключения функции обратного вызова
				 *
				 * @tparam A    тип идентификатора функции
				 * @tparam B    тип функции обратного вызова
				 * @tparam Args аргументы функции обратного вызова
				 *
				 * \~english
				 * @brief Template of the callback function connection method
				 *
				 * @tparam A    function identifier type
				 * @tparam B    callback function type
				 * @tparam Args callback function arguments
				 *
				 * \~
				 */
				template <typename A, typename B, class... Args>
				/**
				 * \~russian
				 * @brief Метод подключения функции обратного вызова
				 *
				 * @param fid  идентификатор функции обратного вызова
				 * @param args аргументы функции обратного вызова
				 * @return     идентификатор добавленной функции обратного вызова
				 *
				 * \~english
				 * @brief Method of connecting a callback function
				 *
				 * @param fid  callback function identifier
				 * @param args callback function arguments
				 * @return     identifier of the added callback function
				 *
				 * \~
				 */
				auto on(const A fid, Args... args) noexcept -> uint32_t {
					// Если мы получили на вход число
					if constexpr (is_arithmetic_v <A> || is_enum_v <A>)
						// Устанавливаем функцию обратного вызова
						return this->_callback.on <B> (static_cast <uint32_t> (fid), args...);
					// Возвращаем значение по умолчанию
					return 0;
				}
			public:
				/**
				 * \~russian
				 * @brief Конструктор класса единого клиента AWH
				 *
				 * \~english
				 * @brief Constructor of the class
				 *
				 * \~
				 */
				explicit Awh() noexcept;
				/**
				 * \~russian
				 * @brief Конструктор с контекстом безопасности TLS
				 *
				 * @param ctl идентификатор шаблона контекста безопасности TLS
				 *
				 * \~english
				 * @brief Constructor with a TLS security context
				 *
				 * @param ctl identifier of the template of the TLS security context
				 *
				 * \~
				 */
				explicit Awh(const tls::coder::id_t ctl) noexcept;
				/**
				 * \~russian
				 * @brief Конструктор с контекстом безопасности TLS и DNS-резолвером
				 *
				 * @param ctl идентификатор шаблона контекста безопасности TLS
				 * @param dns объект DNS-резолвера
				 *
				 * \~english
				 * @brief Constructor with a TLS security context and a DNS resolver
				 *
				 * @param ctl identifier of the template of the TLS security context
				 * @param dns DNS resolver object
				 *
				 * \~
				 */
				explicit Awh(const tls::coder::id_t ctl, unit::dns_t * dns) noexcept;
				/**
				 * \~russian
				 * @brief Деструктор класса единого клиента AWH
				 *
				 * \~english
				 * @brief Destructor of the class
				 *
				 * \~
				 */
				virtual ~Awh() noexcept;
		} awh_t;
	};
};

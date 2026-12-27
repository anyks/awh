/**
 * @file common.hpp
 * @date 2026-12-25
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
 * @brief Общие средства примеров единого клиента и сервера AWH — сквозной обмен
 *        HTTP и Websocket по локальной петле, авторизация, сжатие, потоковая
 *        отправка, переключение протоколов и выбор транспорта
 *
 * @copyright Copyright © 2026
 *
 */

#pragma once

/**
 * Стандартные модули
 */
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <iostream>
#include <algorithm>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/fmk.hpp"
#include "../../include/sys/log.hpp"
#include "../../include/client/awh.hpp"
#include "../../include/server/awh.hpp"
#include "../../include/unit/notifier.hpp"
#include "../../include/compressor/types.hpp"
#include "../../include/proto/quic/params.hpp"
#include "../../include/cryptography/tls/coder.hpp"
#include "../../tests/proto/http/proxy/port.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;
/**
 * Используем стандартное пространство имён
 */
using namespace std;
/**
 * Используем пространство имён местозаполнителей
 */
using namespace std::placeholders;

/**
 * @brief Пространство имён общих средств примеров единого AWH
 *
 */
namespace awhdemo {
	/**
	 * @brief Вид выполняемого обмена
	 *
	 */
	enum class kind_t : uint8_t {
		HTTP_ASYNC = 0x00, // Асинхронный HTTP-запрос
		HTTP_SYNC  = 0x01, // Синхронные HTTP-запросы
		WEBSOCKET  = 0x02  // Сессия Websocket
	};
	/**
	 * @brief Режим сжатия тела HTTP-ответа
	 *
	 */
	enum class codec_t : uint8_t {
		NONE   = 0x00, // Без сжатия
		GZIP   = 0x01, // Встроенный кодек GZip
		CUSTOM = 0x02  // Произвольный кодек x-rev
	};
	/**
	 * @brief Направление сжатия permessage-deflate
	 *
	 */
	enum class deflate_t : uint8_t {
		NONE      = 0x00, // Сжатие не используется
		BOTH      = 0x01, // Сжатие в обе стороны
		TO_SERVER = 0x02, // Сжимает клиент, принимает сервер
		TO_CLIENT = 0x03  // Сжимает сервер, принимает клиент
	};

	/**
	 * @brief Описание одной демонстрации единого AWH
	 *
	 */
	typedef struct Case {
		// Признак защищённого TLS-соединения
		bool tls;
		// Признак потоковой отправки HTTP-запроса и ответа
		bool stream;
		// Признак прямого Websocket без HTTP-рукопожатия
		bool direct;
		// Признак выбора сертификата MULTICERT по SNI
		bool multicert;
		// Признак недоступности SCTP на платформе
		bool unsupported;
		// Признак ожидаемого отказа обмена
		bool expectFailure;
		// Признак передачи неверных учётных данных авторизации
		bool badCredentials;
		// Признак ожидаемого отказа подготовки подключения
		bool expectOpenFailure;
		// Порт прослушивания сервера
		uint16_t port;
		// Предельный размер сообщения Websocket
		size_t maxMessage;
		// Вид выполняемого обмена
		kind_t kind;
		// Режим сжатия тела HTTP-ответа
		codec_t codec;
		// Направление сжатия permessage-deflate
		deflate_t deflate;
		// Тип сокета транспорта демонстрации
		event::type_t type;
		// Протокол транспорта демонстрации
		event::protocol_t protocol;
		// Режим прикладного протокола клиента
		client::awh_t::mode_t mode;
		// Версия HTTP транспорта демонстрации
		proto::http::version_t version;
		// Режим обслуживаемых протоколов сервера
		server::awh_t::mode_t serverMode;
		// Алгоритм хэширования HTTP-авторизации демонстрации
		proto::http::auth_t::hash_t hash;
		// Схема HTTP-авторизации демонстрации
		proto::http::auth_t::type_t scheme;
		// Путь запроса клиента
		string path;
		// Название демонстрации
		string name;
		// Значение заголовка Origin запроса Websocket
		string origin;
		// Полный адрес запроса клиента вместо схемы, порта и пути
		string address;
		// Тело HTTP-запроса либо сообщение Websocket
		string message;
		// Предлагаемый подпротокол Websocket
		string subprotocol;
		// Значение заголовка Origin, разрешённое сервером
		string serverOrigin;
		// Поддерживаемый сервером подпротокол Websocket
		string serverSubprotocol = "";
		/**
		 * @brief Конструктор структуры "Case"
		 *
		 */
		explicit Case() noexcept :
		 tls(false), stream(false), direct(false),
		 multicert(false), unsupported(false),
		 expectFailure(false), badCredentials(false),
		 expectOpenFailure(false), port(0), maxMessage(0),
		 kind(kind_t::HTTP_ASYNC), codec(codec_t::NONE),
		 deflate(deflate_t::NONE), type(event::type_t::STREAM),
		 protocol(event::protocol_t::TCP), mode(client::awh_t::mode_t::AUTO),
		 version(proto::http::version_t::HTTP1_1), serverMode(server::awh_t::mode_t::BOTH),
		 hash(proto::http::auth_t::hash_t::NONE), scheme(proto::http::auth_t::type_t::NONE),
		 path{""}, name{""}, origin{""}, address{""}, message{""},
		 subprotocol{""}, serverOrigin{""}, serverSubprotocol{""} {}
	} case_t;

	/**
	 * @brief Класс демонстрационного окружения единого AWH
	 *
	 * @details Поднимает единый сервер и единый клиент в одном процессе на локальной
	 *          петле: выполняет HTTP-запрос или Websocket-эхо, проверяет авторизацию,
	 *          сжатие, потоковую отправку и переключение протоколов
	 *
	 */
	typedef class Demo {
		private:
			// Признак завершения обмена
			bool _done;
			// Признак выбора именованного сертификата MULTICERT по SNI
			bool _named;
			// Признак отказа обмена
			bool _failed;
			// Признак полученного Websocket-эха
			bool _echoed;
			// Признак потоковой отправки HTTP-запроса и ответа
			bool _stream;
			// Признак получения трейлеров ответа
			bool _trailers;
			// Признак режима MULTICERT
			bool _multicert;
		private:
			// Код состояния HTTP-ответа
			uint16_t _code;
			// Порт прослушивания сервера
			uint16_t _port;
			// Код закрытия Websocket-сессии
			uint16_t _closeCode;
		private:
			// Адрес запроса клиента
			uri_t _url;
			// Вид выполняемого обмена
			kind_t _kind;
			// Режим сжатия тела HTTP-ответа
			codec_t _codec;
		private:
			// Идентификатор транспортного уровня TLS клиента
			tls::coder::id_t _ctl;
		private:
			// Идентификатор события уведомителя сторожевого таймаута
			event::id_t _watchdog;
			// Уведомитель сторожевого таймаута
			unit::notifier_t _notifier;
		private:
			// Тип сокета транспорта демонстрации
			event::type_t _type;
			// Протокол транспорта демонстрации
			event::protocol_t _protocol;
		private:
			// Версия HTTP транспорта демонстрации
			proto::http::version_t _version;
		private:
			// Тело HTTP-запроса либо сообщение Websocket
			string _message;
			// Собранное сервером тело запроса
			string _request;
			// Собранное клиентом тело ответа
			string _response;
		private:
			// Серверный фасад единого AWH
			unique_ptr <server::awh_t> _server;
			// Клиентский фасад единого AWH
			unique_ptr <client::awh_t> _client;
		private:
			/**
			 * @brief Метод формирования параметров соединения QUIC
			 *
			 * @return параметры соединения QUIC
			 *
			 */
			proto::quic::params::params_t makeParams() const noexcept {
				// Параметры соединения QUIC
				proto::quic::params::params_t params;
				// Устанавливаем таймаут простоя соединения
				params.maxIdleTimeout = 30000;
				// Устанавливаем лимит данных соединения
				params.initialMaxData = 1048576;
				// Устанавливаем лимит числа однонаправленных потоков
				params.initialMaxStreamsUni = 100;
				// Устанавливаем лимит числа двунаправленных потоков
				params.initialMaxStreamsBidi = 100;
				// Устанавливаем предельный размер датаграммы приложения
				params.maxDatagramFrameSize = 1200;
				// Устанавливаем лимит данных однонаправленных потоков
				params.initialMaxStreamDataUni = 262144;
				// Устанавливаем лимит данных локальных двунаправленных потоков
				params.initialMaxStreamDataBidiLocal = 262144;
				// Устанавливаем лимит данных удалённых двунаправленных потоков
				params.initialMaxStreamDataBidiRemote = 262144;
				// Выводим параметры соединения QUIC
				return params;
			}
		private:
			/**
			 * @brief Метод обработки триггера сторожевого таймаута
			 *
			 */
			void watchdog(const event::id_t, const size_t) noexcept {
				// Помечаем отказ обмена по таймауту
				this->_failed = true;
				// Останавливаем клиента
				if(this->_client != nullptr)
					// Останавливаем событие клиента
					this->_client->stop();
				// Останавливаем сервер
				if(this->_server != nullptr)
					// Будим цикл событий сервера
					this->_server->stop();
			}
		private:
			/**
			 * @brief Метод обработки отказа клиентского фасада
			 *
			 * @param code код отказа
			 *
			 */
			void clientError(const uint16_t code) noexcept {
				// Помечаем отказ обмена при ненулевом коде
				this->_failed = (code != 0);
				// Останавливаем клиент
				this->_client->stop();
				// Будим цикл событий сервера
				this->_server->stop();
			}
			/**
			 * @brief Метод обработки завершения ответа сервера клиентом
			 *
			 */
			void clientComplete(const uint64_t) noexcept {
				// Отмечаем завершение обмена
				this->_done = true;
				// Останавливаем клиент
				this->_client->stop();
				// Будим цикл событий сервера
				this->_server->stop();
			}
			/**
			 * @brief Метод обработки закрытия Websocket-сессии клиентом
			 *
			 * @param code код закрытия сессии
			 *
			 */
			void clientClose(const uint64_t, const uint16_t code) noexcept {
				// Запоминаем код закрытия сессии
				this->_closeCode = code;
				// Отмечаем завершение обмена
				this->_done = true;
				// Останавливаем клиент
				this->_client->stop();
				// Будим цикл событий сервера
				this->_server->stop();
			}
			/**
			 * @brief Метод обработки открытия соединения клиентом
			 *
			 */
			void clientOpen(const uint64_t sid) noexcept {
				// Если включён режим MULTICERT и клиент работает по TLS
				if(this->_multicert && (this->_ctl > 0)){
					// Субъект предъявленного сервером сертификата
					const string peer = tls::coder::peer::info(this->_ctl);
					// Если субъект получен — проверяем выбор именованного сертификата
					if(!peer.empty()){
						// Выводим субъект сертификата сервера
						cout << "Server certificate: " << peer << endl;
						// Запоминаем что сервер выбрал именованный сертификат по SNI
						this->_named = (peer.find("server.anyks.com") != string::npos);
					}
				}
				// Если выполняется Websocket-обмен
				if(this->_kind == kind_t::WEBSOCKET){
					// Отправляем сообщение серверу
					this->_client->sendMessage(sid, this->_message.data(), this->_message.size(), true);
					// Выходим из обработчика
					return;
				}
				// Заголовки HTTP-запроса
				proto::http::headers_t headers(make_unique <proto::http::request_t> (this->_version, proto::http::method_t::POST, "/echo"));
				// Дописываем заголовок адресата
				headers.emplace("Host", fmk::format("127.0.0.1:%u", this->_port), proto::http::headers_t::mode_t::REPLACE);
				// Добавляем стандартные заголовки запроса
				static_cast <void> (headers.addDefaultHeaders());
				// Если запрос отправляется потоково
				if(this->_stream){
					// Отправляем заголовки запроса
					const uint64_t rid = this->_client->sendHeaders(proto::http::method_t::POST, this->_url, headers, false);
					// Если заголовки отправлены
					if(rid > 0){
						// Делим тело запроса на две части
						const size_t half = (this->_message.size() / 2);
						// Отправляем первую часть тела запроса
						this->_client->sendData(rid, this->_message.data(), half, false);
						// Отправляем вторую часть тела запроса с завершением
						this->_client->sendData(rid, (this->_message.data() + half), (this->_message.size() - half), true);
					}
				// Иначе отправляем фиксированный запрос
				} else
					// Отправляем запрос с телом
					this->_client->send(proto::http::method_t::POST, this->_url, headers, this->_message.data(), this->_message.size());
			}
		private:
			/**
			 * @brief Метод обработки строки ответа сервера клиентом
			 *
			 * @param code код состояния ответа
			 *
			 */
			void clientResponse(const uint64_t, const uint16_t code, const string &) noexcept {
				// Запоминаем код состояния ответа
				this->_code = code;
			}
			/**
			 * @brief Метод обработки трейлеров ответа сервера клиентом
			 *
			 * @param trailers трейлеры ответа
			 *
			 */
			void clientTrailers(const uint64_t, const proto::http::headers_t & trailers) noexcept {
				// Отмечаем получение трейлеров
				this->_trailers = trailers.has("X-Checksum");
			}
			/**
			 * @brief Метод обработки фрагмента тела ответа сервера клиентом
			 *
			 * @param data буфер данных тела
			 * @param size размер буфера данных тела
			 *
			 */
			void clientBody(const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
				// Дописываем принятые данные тела ответа
				if((data != nullptr) && (size > 0))
					// Дописываем данные в накопитель
					this->_response.append(reinterpret_cast <const char *> (data), size);
			}
			/**
			 * @brief Метод обработки сообщения Websocket клиентом
			 *
			 * @param data буфер данных сообщения
			 * @param size размер буфера данных сообщения
			 *
			 */
			void clientMessage(const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
				// Собираем принятое сообщение
				const string message((data != nullptr) ? reinterpret_cast <const char *> (data) : "", ((data != nullptr) ? size : 0));
				// Проверяем доставленное эхо сообщения
				this->_echoed = (message == this->_message);
				// Закрываем Websocket-сессию
				this->_client->close(1000, "");
				// Отмечаем завершение обмена
				this->_done = true;
				// Останавливаем клиент
				this->_client->stop();
				// Будим цикл событий сервера
				this->_server->stop();
			}
		private:
			/**
			 * @brief Метод обработки принятого сервером тела запроса
			 *
			 * @param data буфер данных тела
			 * @param size размер буфера данных тела
			 *
			 */
			void serverBody(const event::id_t, const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
				// Дописываем принятые данные тела запроса
				if((data != nullptr) && (size > 0))
					// Дописываем данные в накопитель
					this->_request.append(reinterpret_cast <const char *> (data), size);
			}
			/**
			 * @brief Метод обработки завершения HTTP-запроса сервером
			 *
			 * @param cid идентификатор события соединения
			 * @param sid идентификатор потока
			 *
			 */
			void serverComplete(const event::id_t cid, const uint64_t sid) noexcept {
				// Заголовки ответа с провайдером
				proto::http::headers_t response(make_unique <proto::http::response_t> (this->_version, static_cast <uint16_t> (200), "OK"));
				// Устанавливаем заголовок типа содержимого
				response.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
				// Добавляем стандартные заголовки ответа
				static_cast <void> (response.addDefaultHeaders());
				// Если включён режим потоковой отправки ответа
				if(this->_stream){
					// Отправляем заголовки потокового ответа
					this->_server->sendHeaders(cid, sid, response, false);
					// Делим тело ответа на две части
					const size_t half = (this->_request.size() / 2);
					// Отправляем первую часть тела ответа
					this->_server->sendData(cid, sid, this->_request.data(), half, false);
					// Отправляем вторую часть тела ответа
					this->_server->sendData(cid, sid, (this->_request.data() + half), (this->_request.size() - half), false);
					// Трейлеры ответа
					proto::http::headers_t trailers;
					// Устанавливаем трейлер контрольной суммы
					trailers.emplace("X-Checksum", "5d41402a", proto::http::headers_t::mode_t::REPLACE);
					// Отправляем трейлеры ответа с завершением
					this->_server->sendTrailers(cid, sid, trailers);
				// Иначе отправляем фиксированный ответ
				} else {
					// Тело ответа по умолчанию
					string payload(this->_request);
					// Провайдер собранного запроса сервера
					const proto::http::provider_t * provider = this->_server->request(cid, sid);
					// Если провайдер является запросом клиента
					if((provider != nullptr) && (provider->direct == proto::http::direct_t::REQUEST)){
						// Приводим провайдер к запросу HTTP
						const proto::http::request_t * request = static_cast <const proto::http::request_t *> (provider);
						// Если тело запроса пустое, отвечаем именем метода
						if(payload.empty())
							// Формируем тело ответа из имени метода запроса
							payload = string(proto::http::methodName(request));
						// Для HEAD тело ответа не отправляем
						if(request->method == proto::http::method_t::HEAD)
							// Очищаем тело ответа
							payload.clear();
					}
					// Отправляем эхо тела запроса ответом сервера
					this->_server->send(cid, sid, response, payload.data(), payload.size());
				}
				// Очищаем собранное тело запроса для следующего запроса
				this->_request.clear();
			}
			/**
			 * @brief Метод обработки сообщения Websocket сервером
			 *
			 * @param cid  идентификатор события соединения
			 * @param sid  идентификатор потока
			 * @param data буфер данных сообщения
			 * @param size размер буфера данных сообщения
			 * @param text признак текстового сообщения
			 *
			 */
			void serverMessage(const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
				// Отправляем эхо полученного сообщения
				this->_server->sendMessage(cid, sid, data, size, text);
			}
		private:
			/**
			 * @brief Метод настройки встроенных и произвольных кодеков сторон
			 *
			 */
			void codecs() noexcept {
				// Если включён встроенный кодек GZip
				if(this->_codec == codec_t::GZIP){
					// Устанавливаем встроенный кодек GZip серверу
					this->_server->compressors({compressor::method_t::GZIP});
					// Устанавливаем встроенный кодек GZip клиенту
					this->_client->compressors({compressor::method_t::GZIP});
				// Если включён произвольный кодек переворота октетов
				} else if(this->_codec == codec_t::CUSTOM) {
					// Произвольный кодек сервера
					this->_server->codec("x-rev", [](const string_view, const void * buffer, const size_t size, vector <uint8_t> & result) noexcept -> bool {
						// Копируем октеты тела в обратном порядке
						result.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
						// Разворачиваем порядок октетов тела
						::reverse(result.begin(), result.end());
						// Выводим успешный результат
						return true;
					}, [](const string_view, const void * buffer, const size_t size, vector <uint8_t> & result) noexcept -> bool {
						// Копируем октеты тела в обратном порядке
						result.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
						// Разворачиваем порядок октетов тела
						::reverse(result.begin(), result.end());
						// Выводим успешный результат
						return true;
					});
					// Произвольный кодек клиента
					this->_client->codec("x-rev", [](const string_view, const void * buffer, const size_t size, vector <uint8_t> & result) noexcept -> bool {
						// Копируем октеты тела в обратном порядке
						result.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
						// Разворачиваем порядок октетов тела
						::reverse(result.begin(), result.end());
						// Выводим успешный результат
						return true;
					}, [](const string_view, const void * buffer, const size_t size, vector <uint8_t> & result) noexcept -> bool {
						// Копируем октеты тела в обратном порядке
						result.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
						// Разворачиваем порядок октетов тела
						::reverse(result.begin(), result.end());
						// Выводим успешный результат
						return true;
					});
				}
			}
			/**
			 * @brief Метод настройки направлений permessage-deflate сторон
			 *
			 * @param deflate направление сжатия
			 *
			 */
			void deflate(const deflate_t deflate) noexcept {
				// Без сжатия направления не настраиваем
				if(deflate == deflate_t::NONE)
					// Выходим из настройки
					return;
				// Включаем сжатие исходящих сообщений клиента по направлению
				this->_client->permessageDeflate(compressor::event_t::ENCODE, ((deflate == deflate_t::BOTH) || (deflate == deflate_t::TO_SERVER)));
				// Включаем приём сжатых сообщений клиентом по направлению
				this->_client->permessageDeflate(compressor::event_t::DECODE, ((deflate == deflate_t::BOTH) || (deflate == deflate_t::TO_CLIENT)));
				// Включаем сжатие исходящих сообщений сервера по направлению
				this->_server->permessageDeflate(compressor::event_t::ENCODE, ((deflate == deflate_t::BOTH) || (deflate == deflate_t::TO_CLIENT)));
				// Включаем приём сжатых сообщений сервером по направлению
				this->_server->permessageDeflate(compressor::event_t::DECODE, ((deflate == deflate_t::BOTH) || (deflate == deflate_t::TO_SERVER)));
			}
		private:
			/**
			 * @brief Метод создания контекстов безопасности TLS сторон
			 *
			 * @param version версия HTTP транспорта
			 * @param protocol транспорт QUIC либо TCP
			 *
			 */
			void security(const proto::http::version_t version, const event::protocol_t protocol) noexcept {
				// Список поддерживаемых протоколов ALPN
				vector <tls::coder::alpn_t> alpn = {{0, "http/1.1"}};
				// Для HTTP/2 выбираем протокол ALPN h2
				if(version == proto::http::version_t::HTTP2)
					// Устанавливаем протокол ALPN h2
					alpn = {{0, "h2"}};
				// Для HTTP/3 выбираем протокол ALPN h3
				else if(version == proto::http::version_t::HTTP3)
					// Устанавливаем протокол ALPN h3
					alpn = {{0, "h3"}};
				// Контекст безопасности сервера
				const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, protocol);
				// Если контекст безопасности сервера создан
				if(cts > 0){
					// Устанавливаем список протоколов ALPN серверу
					tls::coder::alpn::set(cts, alpn);
					// Устанавливаем сертификат сервера
					tls::coder::certificate::set(cts, "../sh/certificates/server/cert.pem");
					// Устанавливаем приватный ключ сервера
					tls::coder::certificate::privateKey(cts, "../sh/certificates/server/key.pem");
					// Отключаем проверку имени сервера в сертификате
					tls::coder::sni::validate(cts, false);
				}
				// Контекст безопасности клиента
				const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, protocol);
				// Если контекст безопасности клиента создан
				if(ctl > 0){
					// Устанавливаем список протоколов ALPN клиенту
					tls::coder::alpn::set(ctl, alpn);
					// Отключаем проверку имени сервера в сертификате
					tls::coder::sni::validate(ctl, false);
				}
				// Создаём серверный фасад на серверном контексте безопасности
				this->_server = make_unique <server::awh_t> (cts);
				// Создаём клиентский фасад на клиентском транспорте безопасности
				this->_client = make_unique <client::awh_t> (tls::coder::io::transport(ctl));
			}
		private:
			/**
			 * @brief Метод настройки серверного фасада
			 *
			 * @param settings описание демонстрации
			 * @param secure   признак защищённого соединения
			 * @return         результат настройки
			 *
			 */
			bool setupServer(const case_t & settings, const bool secure) noexcept {
				// Устанавливаем режим обслуживаемых протоколов
				this->_server->mode(settings.serverMode);
				// Если транспорт SCTP, инициализируем слушатель вручную
				if(settings.protocol == event::protocol_t::SCTP){
					// Включаем прямой Websocket без HTTP-рукопожатия
					if(settings.direct)
						// Устанавливаем признак прямого режима
						this->_server->direct(true);
					// Устанавливаем версию HTTP серверного фасада
					this->_server->version(settings.version);
					// Инициализируем событие сервера транспортом SCTP
					this->_server->init(event::family_t::IPV4, settings.type, settings.protocol);
					// Включаем распознавание протоколов по преамбуле
					if(!settings.direct)
						// Устанавливаем мультипротокольный режим
						this->_server->multi(true);
					// Устанавливаем хост сервера на локальной петле
					this->_server->setHost("127.0.0.1");
					// Устанавливаем порт прослушивания сервера
					this->_server->setPort(this->_port);
				// Иначе настраиваем слушатель по адресу
				} else {
					// Устанавливаем версию HTTP серверного фасада
					this->_server->version(settings.version);
					// Адрес слушателя на локальной петле
					uri_t address;
					// Разбираем адрес слушателя
					address.parse(string((secure ? "https" : "http")) + "://127.0.0.1:" + ::to_string(this->_port));
					// Настраиваем слушатель по адресу
					if(!this->_server->bind(address))
						// Возвращаем отказ настройки
						return false;
				}
				// Устанавливаем схему HTTP-авторизации сервера
				this->_server->scheme(settings.scheme, settings.hash);
				// Устанавливаем название сервера вызова Digest-авторизации
				this->_server->realm("awh.local");
				// Регистрируем проверку токена BEARER
				this->_server->callbackCheckToken([](const string & token) noexcept -> bool {
					// Проверяем токен доступа
					return (token == "token");
				});
				// Регистрируем извлечение пароля DIGEST
				this->_server->callbackExtractPass([](const string & user) noexcept -> string {
					// Выводим пароль пользователя по умолчанию
					return (user == "login" ? "secret" : "");
				});
				// Регистрируем извлечение ключа HMAC
				this->_server->callbackExtractKey([](const string & keyId) noexcept -> string {
					// Выводим секретный ключ подписи по идентификатору
					return (keyId == "test-key" ? "shared-secret-key" : "");
				});
				// Регистрируем проверку пары логин/пароль BASIC
				this->_server->callbackCheckUser([](const string & user, const string & pass) noexcept -> bool {
					// Сравниваем логин и пароль пользователя
					return ((user == "login") && (pass == "secret"));
				});
				// Разрешённый сервером источник запроса Websocket
				const string origin = (!settings.serverOrigin.empty() ? settings.serverOrigin : settings.origin);
				// Если источник запроса задан, регистрируем его
				if(!origin.empty())
					// Устанавливаем разрешённый источник запроса
					this->_server->origins({origin});
				// Поддерживаемый сервером подпротокол Websocket
				const string subprotocol = (!settings.serverSubprotocol.empty() ? settings.serverSubprotocol : settings.subprotocol);
				// Если подпротокол задан, регистрируем его
				if(!subprotocol.empty())
					// Устанавливаем поддерживаемый подпротокол
					this->_server->subprotocols({subprotocol});
				// Если задан предельный размер сообщения Websocket
				if(settings.maxMessage > 0)
					// Устанавливаем предельный размер сообщения
					this->_server->maxMessage(settings.maxMessage);
				// Настраиваем кодеки сжатия сторон
				this->codecs();
				// Настраиваем направления permessage-deflate
				this->deflate(settings.deflate);
				// Возвращаем успешную настройку
				return true;
			}
			/**
			 * @brief Метод настройки клиентского фасада
			 *
			 * @param settings описание демонстрации
			 *
			 */
			void setupClient(const case_t & settings) noexcept {
				// Устанавливаем режим прикладного протокола клиента
				this->_client->mode(settings.mode);
				// Устанавливаем версию протокола HTTP
				this->_client->version(settings.version);
				// Для транспорта SCTP задаём тип сокета и протокол
				if(settings.protocol == event::protocol_t::SCTP)
					// Устанавливаем транспорт SCTP
					this->_client->transport(settings.type, settings.protocol);
				// Устанавливаем схему HTTP-авторизации клиента
				this->_client->scheme(settings.scheme, settings.hash);
				// Если задана схема авторизации, передаём учётные данные
				if(settings.scheme != proto::http::auth_t::type_t::NONE){
					// Устанавливаем логин пользователя
					this->_client->user("login");
					// Устанавливаем пароль пользователя
					this->_client->pass(settings.badCredentials ? "wrong" : "secret");
					// Устанавливаем метку подписи запроса
					this->_client->label("sig1");
					// Устанавливаем токен доступа
					this->_client->token(settings.badCredentials ? "wrong-token" : "token");
					// Устанавливаем идентификатор ключа подписи
					this->_client->keyId("test-key");
					// Устанавливаем секретный ключ подписи
					this->_client->key(settings.badCredentials ? "wrong-secret-key" : "shared-secret-key");
				}
				// Если задан источник запроса Websocket, устанавливаем его
				if(!settings.origin.empty())
					// Устанавливаем значение заголовка Origin
					this->_client->origin(settings.origin);
				// Если задан предлагаемый подпротокол Websocket
				if(!settings.subprotocol.empty())
					// Устанавливаем список предлагаемых подпротоколов
					this->_client->subprotocols({settings.subprotocol});
				// Настраиваем кодеки сжатия сторон
				this->codecs();
				// Настраиваем направления permessage-deflate
				this->deflate(settings.deflate);
			}
			/**
			 * @brief Метод регистрации откликов серверного и клиентского фасадов
			 *
			 */
			void callbacks() noexcept {
				// Регистрируем отклик открытия соединения клиентом
				this->_client->on <void (const uint64_t)> ("open", &Demo::clientOpen, this, _1);
				// Регистрируем отклик отказа клиентского фасада
				this->_client->on <void (const uint16_t)> ("error", &Demo::clientError, this, _1);
				// Регистрируем отклик завершения ответа сервера
				this->_client->on <void (const uint64_t)> ("complete", &Demo::clientComplete, this, _1);
				// Регистрируем отклик закрытия Websocket-сессии
				this->_client->on <void (const uint64_t, const uint16_t)> ("close", &Demo::clientClose, this, _1, _2);
				// Регистрируем отклик завершения HTTP-запроса сервером
				this->_server->on <void (const event::id_t, const uint64_t)> ("complete", &Demo::serverComplete, this, _1, _2);
				// Регистрируем отклик трейлеров ответа сервера
				this->_client->on <void (const uint64_t, const proto::http::headers_t &)> ("trailers", &Demo::clientTrailers, this, _1, _2);
				// Регистрируем отклик строки ответа сервера
				this->_client->on <void (const uint64_t, const uint16_t, const string &)> ("response", &Demo::clientResponse, this, _1, _2, _3);
				// Регистрируем отклик тела ответа сервера
				this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &Demo::clientBody, this, _1, _2, _3, _4);
				// Регистрируем отклик сообщения Websocket клиентом
				this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &Demo::clientMessage, this, _1, _2, _3, _4);
				// Регистрируем отклик принятого сервером тела запроса
				this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &Demo::serverBody, this, _1, _2, _3, _4, _5);
				// Регистрируем отклик сообщения Websocket сервером
				this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &Demo::serverMessage, this, _1, _2, _3, _4, _5);
			}
			/**
			 * @brief Метод выполнения синхронных HTTP-запросов
			 *
			 * @return признак успешного выполнения всех запросов
			 *
			 */
			bool sync() noexcept {
				// Результат запроса GET
				const client::awh_t::response_t get = this->_client->get(this->_url);
				// Тело запроса POST
				const string postBody = "post-body";
				// Результат запроса POST
				const client::awh_t::response_t post = this->_client->post(this->_url, postBody.data(), postBody.size());
				// Тело запроса PUT
				const string putBody = "put-body";
				// Результат запроса PUT
				const client::awh_t::response_t put = this->_client->put(this->_url, putBody.data(), putBody.size());
				// Тело запроса PATCH
				const string patchBody = "patch-body";
				// Результат запроса PATCH
				const client::awh_t::response_t patch = this->_client->patch(this->_url, patchBody.data(), patchBody.size());
				// Результат запроса DELETE
				const client::awh_t::response_t del = this->_client->del(this->_url);
				// Результат запроса HEAD
				const client::awh_t::response_t head = this->_client->head(this->_url);
				// Результат запроса OPTIONS
				const client::awh_t::response_t options = this->_client->options(this->_url);
				// Проверяем успешность и тела всех ответов
				const bool success = (
					get.ok() && (string(get.body.begin(), get.body.end()) == "GET") &&
					post.ok() && (string(post.body.begin(), post.body.end()) == postBody) &&
					put.ok() && (string(put.body.begin(), put.body.end()) == putBody) &&
					patch.ok() && (string(patch.body.begin(), patch.body.end()) == patchBody) &&
					del.ok() && (string(del.body.begin(), del.body.end()) == "DELETE") &&
					head.ok() && head.body.empty() &&
					options.ok() && (string(options.body.begin(), options.body.end()) == "OPTIONS")
				);
				// Выводим итог синхронных запросов
				cout << "HTTP sync: " << (success ? "OK" : "FAIL") << ", code=" << get.code << endl;
				// Возвращаем признак успешного выполнения
				return success;
			}
		public:
			/**
			 * @brief Метод выполнения демонстрации
			 *
			 * @param settings описание демонстрации
			 * @return         признак успешного выполнения
			 *
			 */
			bool execute(const case_t & settings) noexcept {
				// Выводим название запускаемой демонстрации
				cout << "== " << settings.name << " ==" << endl;
				// Сбрасываем идентификатор транспортного уровня TLS
				this->_ctl = 0;
				// Сбрасываем код ответа прошлой демонстрации
				this->_code = 0;
				// Сбрасываем код закрытия прошлой демонстрации
				this->_closeCode = 0;
				// Запоминаем вид выполняемого обмена
				this->_kind = settings.kind;
				// Запоминаем тип сокета транспорта
				this->_type = settings.type;
				// Запоминаем режим сжатия
				this->_codec = settings.codec;
				// Запоминаем признак потоковой отправки
				this->_stream = settings.stream;
				// Запоминаем версию HTTP транспорта
				this->_version = settings.version;
				// Сбрасываем признак выбора именованного сертификата
				this->_named = !settings.multicert;
				// Запоминаем протокол транспорта
				this->_protocol = settings.protocol;
				// Запоминаем признак режима MULTICERT
				this->_multicert = settings.multicert;
				// Сбрасываем признаки прошлой демонстрации
				this->_done = (this->_failed = this->_trailers = this->_echoed = false);
				// Подбираем свободный порт при отсутствии заданного
				this->_port = ((settings.port > 0) ? settings.port : pickTestPort(28000));
				// Запоминаем тело запроса либо сообщение Websocket
				this->_message = ((!settings.message.empty()) ? settings.message : ((settings.kind == kind_t::WEBSOCKET) ? "Hello AWH" : "Hello AWH"));
				// Очищаем собранное сервером тело запроса
				this->_request.clear();
				// Очищаем собранное клиентом тело ответа
				this->_response.clear();
				// Определяем признак защищённого соединения
				const bool secure = (settings.tls || (settings.protocol == event::protocol_t::QUIC));
				// Если включён режим MULTICERT поверх TLS
				if(settings.multicert){
					// Контекст безопасности сервера TCP базового шаблона
					const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
					// Устанавливаем режим мультисертификатов базового шаблона
					tls::coder::mode::set(cts, tls::coder::mode_t::MULTICERT);
					// Контекст безопасности сервера TCP шаблона с точным доменным именем
					const tls::coder::id_t ctsNamed = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
					// Устанавливаем режим мультисертификатов шаблона с точным именем
					tls::coder::mode::set(ctsNamed, tls::coder::mode_t::MULTICERT);
					// Устанавливаем точное доменное имя шаблона после режима MULTICERT
					tls::coder::sni::set(ctsNamed, "anyks.com");
					// Устанавливаем сертификат базового шаблона мультисертификатов
					tls::coder::certificate::set(cts, "../sh/certificates/example/cert.pem");
					// Устанавливаем приватный ключ базового шаблона мультисертификатов
					tls::coder::certificate::privateKey(cts, "../sh/certificates/example/key.pem");
					// Устанавливаем сертификат шаблона с точным доменным именем
					tls::coder::certificate::set(ctsNamed, "../sh/certificates/server/cert.pem");
					// Устанавливаем приватный ключ шаблона с точным доменным именем
					tls::coder::certificate::privateKey(ctsNamed, "../sh/certificates/server/key.pem");
					// Устанавливаем ALPN протокола серверу по версии HTTP
					tls::coder::alpn::set(cts, ((settings.version == proto::http::version_t::HTTP2) ? vector <tls::coder::alpn_t> {{0, "h2"}} : vector <tls::coder::alpn_t> {{0, "http/1.1"}}));
					// Отключаем проверку имени сервера в сертификате
					tls::coder::sni::validate(cts, false);
					// Создаём серверный фасад на серверном контексте безопасности
					this->_server = make_unique <server::awh_t> (cts);
					// Контекст безопасности клиента TCP
					const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
					// Устанавливаем ALPN клиента по версии HTTP
					tls::coder::alpn::set(ctl, ((settings.version == proto::http::version_t::HTTP2) ? vector <tls::coder::alpn_t> {{0, "h2"}} : vector <tls::coder::alpn_t> {{0, "http/1.1"}}));
					// Отключаем проверку имени сервера в сертификате
					tls::coder::sni::validate(ctl, false);
					// Устанавливаем имя сервера в SNI запроса для выбора сертификата
					tls::coder::sni::set(ctl, "anyks.com");
					// Создаём транспортный уровень TLS клиента
					this->_ctl = tls::coder::io::transport(ctl);
					// Создаём клиентский фасад на транспортном контексте безопасности
					this->_client = make_unique <client::awh_t> (this->_ctl);
				// Если нужны контексты безопасности TLS
				} else if(secure)
					// Создаём фасады на контекстах безопасности TLS
					this->security(settings.version, settings.protocol);
				// Иначе создаём фасады без контекста безопасности
				else {
					// Создаём серверный фасад без контекста безопасности
					this->_server = make_unique <server::awh_t> ();
					// Создаём клиентский фасад без контекста безопасности
					this->_client = make_unique <client::awh_t> ();
				}
				// Устанавливаем транспортные параметры QUIC
				if(settings.protocol == event::protocol_t::QUIC){
					// Устанавливаем параметры QUIC серверу
					this->_server->params(this->makeParams());
					// Устанавливаем параметры QUIC клиенту
					this->_client->params(this->makeParams());
				}
				// Настраиваем серверный фасад
				if(!this->setupServer(settings, secure))
					// Возвращаем отказ при настройке сервера
					return false;
				// Настраиваем клиентский фасад
				this->setupClient(settings);
				// Схема адреса запроса клиента
				const string scheme = ((settings.kind == kind_t::WEBSOCKET) ? (secure ? "wss" : "ws") : (secure ? "https" : "http"));
				// Путь запроса клиента по умолчанию
				const string path = ((!settings.path.empty()) ? settings.path : ((settings.kind == kind_t::WEBSOCKET) ? "/chat" : "/echo"));
				// Если задан полный адрес запроса, разбираем его
				if(!settings.address.empty())
					// Разбираем заданный адрес запроса клиента
					this->_url.parse(settings.address);
				// Иначе формируем адрес из схемы, порта и пути
				else
					// Разбираем сформированный адрес запроса клиента
					this->_url.parse(scheme + "://127.0.0.1:" + ::to_string(this->_port) + path);
				// Для синхронного режима подключение через open не готовится
				if(settings.kind != kind_t::HTTP_SYNC){
					// Подготавливаем подключение по адресу
					const bool opened = this->_client->open(this->_url);
					// Если ожидается отказ подготовки подключения
					if(settings.expectOpenFailure){
						// Выводим итог проверки отказа подготовки
						cout << "Prepare: " << (!opened ? "OK (refused)" : "FAIL (opened)") << endl;
						// Возвращаем результат проверки отказа
						return !opened;
					}
					// Без подготовленного подключения обмен невозможен
					if(!opened){
						// Выводим итог подготовки подключения
						cout << "Prepare: FAIL" << endl;
						// Возвращаем отказ выполнения
						return false;
					}
				}
				// Регистрируем отклики серверного и клиентского фасадов
				this->callbacks();
				// Создаём событие уведомителя сторожевого таймаута
				this->_watchdog = this->_notifier.create();
				// Регистрируем отклик триггера уведомителя
				this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &Demo::watchdog, this, _1, _2);
				// Обещание готовности сервера в синхронном режиме
				promise<void> launched;
				// Ожидание готовности сервера в синхронном режиме
				future<void> ready = launched.get_future();
				// Регистрируем отклик статуса сервера
				this->_server->on <void (const event::status_t)> ("status", [this, &launched](const event::status_t status) noexcept {
					// Если цикл событий сервера запущен
					if(status == event::status_t::LAUNCHED){
						// Начинаем прослушивание подключений
						this->_server->listen(100);
						// В синхронном режиме будим основной поток
						if(this->_kind == kind_t::HTTP_SYNC)
							// Сообщаем о готовности сервера
							launched.set_value();
						// В асинхронном режиме запускаем клиента в том же потоке цикла
						else this->_client->start();
					}
				}, _1);
				// Обещание завершения работы фонового потока цикла событий
				promise<void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				future<void> waiter = finished.get_future();
				// Запускаем сервер-лаунчер в фоновом потоке
				thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий сервера
					this->_server->start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// В синхронном режиме ожидаем готовности сервера
				if(settings.kind == kind_t::HTTP_SYNC){
					// Ожидаем готовности сервера в пределах сторожевого таймаута
					const bool readyServer = (ready.wait_for(chrono::seconds(5)) != future_status::timeout);
					// Выполняем синхронные запросы при готовом сервере
					const bool success = (readyServer && this->sync());
					// Останавливаем сервер
					this->_server->stop();
					// Дожидаемся завершения фонового потока
					if(worker.joinable())
						// Соединяем фоновый поток
						worker.join();
					// Возвращаем признак успеха синхронных запросов
					return success;
				}
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(chrono::milliseconds(10000)) == future_status::timeout){
					// Октет сигнала сторожевого таймаута
					const uint8_t signal = 1;
					// Передаём остановку в поток цикла через уведомитель
					this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
					// Ожидаем завершения фонового потока
					waiter.wait_for(chrono::seconds(5));
				}
				// Дожидаемся завершения фонового потока
				if(worker.joinable())
					// Соединяем фоновый поток
					worker.join();
				// Признак успешного выполнения обмена
				bool success = false;
				// Если ожидается отказ обмена
				if(settings.expectFailure){
					// Успехом считается отказ клиента, ошибочный код ответа либо закрытие с ошибкой
					success = (this->_failed || (this->_done && (this->_code >= 400)) || ((this->_closeCode > 0) && (this->_closeCode != 1000)));
					// Выводим итог ожидаемого отказа
					cout << "Rejected: " << (success ? "OK" : "FAIL") << ", code=" << this->_code << endl;
					// Возвращаем признак успеха
					return success;
				}
				// Если выполняется Websocket-обмен
				if(settings.kind == kind_t::WEBSOCKET){
					// Проверяем доставленное эхо сообщения
					success = (!this->_failed && this->_echoed && (!this->_multicert || this->_named));
					// Выводим итог Websocket-обмена
					cout << "WebSocket echo: " << (success ? "OK" : "FAIL") << endl;
				// Иначе проверяем HTTP-обмен
				} else {
					// Ожидаемое тело ответа
					const string expected = this->_message;
					// Проверяем корректность HTTP-обмена
					success = (!this->_failed && this->_done && (this->_code == 200) && (this->_response == expected) && (!this->_stream || this->_trailers) && (!this->_multicert || this->_named));
					// Выводим итог HTTP-обмена
					cout << "HTTP echo: " << (success ? "OK" : "FAIL") << ", code=" << this->_code << ", body=\"" << this->_response << "\"" << endl;
				}
				// Возвращаем признак успешного выполнения
				return success;
			}
			/**
			 * @brief Конструктор класса "Demo"
			 *
			 */
			explicit Demo() noexcept :
			 _done(false), _named(true), _failed(false),
			 _echoed(false), _stream(false), _trailers(false), _multicert(false),
			 _code(0), _port(0), _closeCode(0), _kind(kind_t::HTTP_ASYNC), _codec(codec_t::NONE),
			 _ctl(0), _watchdog(0), _type(event::type_t::STREAM), _protocol(event::protocol_t::TCP),
			 _version(proto::http::version_t::HTTP1_1), _message{""}, _request{""}, _response{""},
			 _server(nullptr), _client(nullptr) {}
	} demo_t;

	/**
	 * @brief Метод выполнения списка демонстраций
	 *
	 * @param cases список описаний демонстраций
	 * @return      признак успешного выполнения всех демонстраций
	 *
	 */
	static __AWH_INLINE__ bool run(const vector <case_t> & cases) noexcept {
		// Признак успеха всех демонстраций
		bool success = true;
		/**
		 * Перебираем описания демонстраций
		 */
		for(const auto & item : cases){
			// Пропускаем недоступные на платформе демонстрации
			if(item.unsupported)
				// Переходим к следующей демонстрации
				continue;
			// Выполняем очередную демонстрацию
			if(!demo_t().execute(item))
				// Помечаем неуспех набора демонстраций
				success = false;
		}
		// Возвращаем признак успеха всех демонстраций
		return success;
	}
	/**
	 * @brief Метод формирования демонстраций HTTP-авторизации
	 *
	 * @param scheme схема HTTP-авторизации
	 * @param hash   алгоритм хэширования авторизации
	 * @return       список демонстраций авторизации
	 *
	 */
	static __AWH_INLINE__ vector <case_t> authCases(const proto::http::auth_t::type_t scheme, const proto::http::auth_t::hash_t hash) noexcept {
		// Список демонстраций авторизации
		vector <case_t> cases;
		// Демонстрация HTTP/1.1 TCP
		case_t http1;
		// Устанавливаем название демонстрации
		http1.name = "HTTP auth over HTTP/1.1 TCP";
		// Выбираем асинхронный HTTP-запрос
		http1.kind = kind_t::HTTP_ASYNC;
		// Устанавливаем алгоритм хэширования
		http1.hash = hash;
		// Устанавливаем схему авторизации
		http1.scheme = scheme;
		// Добавляем демонстрацию в список
		cases.push_back(http1);
		// Демонстрация Websocket HTTP/1.1 TCP
		case_t wsHttp1;
		// Устанавливаем название демонстрации
		wsHttp1.name = "WebSocket auth over HTTP/1.1 TCP";
		// Выбираем Websocket-обмен
		wsHttp1.kind = kind_t::WEBSOCKET;
		// Устанавливаем алгоритм хэширования
		wsHttp1.hash = hash;
		// Устанавливаем схему авторизации
		wsHttp1.scheme = scheme;
		// Добавляем демонстрацию в список
		cases.push_back(wsHttp1);
		// Демонстрация HTTP/2 TCP
		case_t http2;
		// Устанавливаем название демонстрации
		http2.name = "HTTP auth over HTTP/2 TCP";
		// Выбираем асинхронный HTTP-запрос
		http2.kind = kind_t::HTTP_ASYNC;
		// Устанавливаем версию HTTP/2
		http2.version = proto::http::version_t::HTTP2;
		// Устанавливаем алгоритм хэширования
		http2.hash = hash;
		// Устанавливаем схему авторизации
		http2.scheme = scheme;
		// Добавляем демонстрацию в список
		cases.push_back(http2);
		// Демонстрация Websocket HTTP/2 TCP
		case_t wsHttp2;
		// Устанавливаем название демонстрации
		wsHttp2.name = "WebSocket auth over HTTP/2 TCP";
		// Выбираем Websocket-обмен
		wsHttp2.kind = kind_t::WEBSOCKET;
		// Устанавливаем версию HTTP/2
		wsHttp2.version = proto::http::version_t::HTTP2;
		// Устанавливаем алгоритм хэширования
		wsHttp2.hash = hash;
		// Устанавливаем схему авторизации
		wsHttp2.scheme = scheme;
		// Добавляем демонстрацию в список
		cases.push_back(wsHttp2);
		// Демонстрация HTTP/1.1 TLS
		case_t httpTls;
		// Устанавливаем название демонстрации
		httpTls.name = "HTTP auth over TLS HTTP/1.1";
		// Выбираем асинхронный HTTP-запрос
		httpTls.kind = kind_t::HTTP_ASYNC;
		// Включаем защищённое соединение TLS
		httpTls.tls = true;
		// Устанавливаем алгоритм хэширования
		httpTls.hash = hash;
		// Устанавливаем схему авторизации
		httpTls.scheme = scheme;
		// Добавляем демонстрацию в список
		cases.push_back(httpTls);
		// Демонстрация Websocket TLS
		case_t wsTls;
		// Устанавливаем название демонстрации
		wsTls.name = "WebSocket auth over TLS HTTP/1.1";
		// Выбираем Websocket-обмен
		wsTls.kind = kind_t::WEBSOCKET;
		// Включаем защищённое соединение TLS
		wsTls.tls = true;
		// Устанавливаем алгоритм хэширования
		wsTls.hash = hash;
		// Устанавливаем схему авторизации
		wsTls.scheme = scheme;
		// Добавляем демонстрацию в список
		cases.push_back(wsTls);
		// Демонстрация HTTP/2 TLS
		case_t http2Tls;
		// Устанавливаем название демонстрации
		http2Tls.name = "HTTP auth over TLS HTTP/2";
		// Выбираем асинхронный HTTP-запрос
		http2Tls.kind = kind_t::HTTP_ASYNC;
		// Включаем защищённое соединение TLS
		http2Tls.tls = true;
		// Устанавливаем версию HTTP/2
		http2Tls.version = proto::http::version_t::HTTP2;
		// Устанавливаем алгоритм хэширования
		http2Tls.hash = hash;
		// Устанавливаем схему авторизации
		http2Tls.scheme = scheme;
		// Добавляем демонстрацию в список
		cases.push_back(http2Tls);
		// Демонстрация Websocket TLS HTTP/2
		case_t ws2Tls;
		// Устанавливаем название демонстрации
		ws2Tls.name = "WebSocket auth over TLS HTTP/2";
		// Выбираем Websocket-обмен
		ws2Tls.kind = kind_t::WEBSOCKET;
		// Включаем защищённое соединение TLS
		ws2Tls.tls = true;
		// Устанавливаем версию HTTP/2
		ws2Tls.version = proto::http::version_t::HTTP2;
		// Устанавливаем алгоритм хэширования
		ws2Tls.hash = hash;
		// Устанавливаем схему авторизации
		ws2Tls.scheme = scheme;
		// Добавляем демонстрацию в список
		cases.push_back(ws2Tls);
		// Демонстрация HTTP/3 QUIC
		case_t http3;
		// Устанавливаем название демонстрации
		http3.name = "HTTP auth over HTTP/3 QUIC";
		// Выбираем асинхронный HTTP-запрос
		http3.kind = kind_t::HTTP_ASYNC;
		// Устанавливаем транспорт QUIC
		http3.protocol = event::protocol_t::QUIC;
		// Устанавливаем версию HTTP/3
		http3.version = proto::http::version_t::HTTP3;
		// Устанавливаем алгоритм хэширования
		http3.hash = hash;
		// Устанавливаем схему авторизации
		http3.scheme = scheme;
		// Добавляем демонстрацию в список
		cases.push_back(http3);
		// Демонстрация Websocket HTTP/3 QUIC
		case_t wsHttp3;
		// Устанавливаем название демонстрации
		wsHttp3.name = "WebSocket auth over HTTP/3 QUIC";
		// Выбираем Websocket-обмен
		wsHttp3.kind = kind_t::WEBSOCKET;
		// Устанавливаем транспорт QUIC
		wsHttp3.protocol = event::protocol_t::QUIC;
		// Устанавливаем версию HTTP/3
		wsHttp3.version = proto::http::version_t::HTTP3;
		// Устанавливаем алгоритм хэширования
		wsHttp3.hash = hash;
		// Устанавливаем схему авторизации
		wsHttp3.scheme = scheme;
		// Добавляем демонстрацию в список
		cases.push_back(wsHttp3);
		// Демонстрация отказа HTTP/1.1 при неверных данных
		case_t httpReject;
		// Устанавливаем название демонстрации
		httpReject.name = "HTTP auth reject over HTTP/1.1 TCP";
		// Выбираем асинхронный HTTP-запрос
		httpReject.kind = kind_t::HTTP_ASYNC;
		// Устанавливаем алгоритм хэширования
		httpReject.hash = hash;
		// Устанавливаем схему авторизации
		httpReject.scheme = scheme;
		// Ожидаем отказ авторизации
		httpReject.expectFailure = true;
		// Передаём неверные учётные данные
		httpReject.badCredentials = true;
		// Добавляем демонстрацию в список
		cases.push_back(httpReject);
		// Демонстрация отказа Websocket при неверных данных
		case_t wsReject;
		// Устанавливаем название демонстрации
		wsReject.name = "WebSocket auth reject over HTTP/1.1 TCP";
		// Выбираем Websocket-обмен
		wsReject.kind = kind_t::WEBSOCKET;
		// Устанавливаем алгоритм хэширования
		wsReject.hash = hash;
		// Устанавливаем схему авторизации
		wsReject.scheme = scheme;
		// Ожидаем отказ авторизации
		wsReject.expectFailure = true;
		// Передаём неверные учётные данные
		wsReject.badCredentials = true;
		// Добавляем демонстрацию в список
		cases.push_back(wsReject);
		// Возвращаем список демонстраций авторизации
		return cases;
	}
	/**
	 * @brief Метод формирования демонстраций всех транспортов и версий HTTP
	 *
	 * @return список демонстраций транспортов
	 *
	 */
	static __AWH_INLINE__ vector <case_t> transportsCases() noexcept {
		// Список демонстраций транспортов
		vector <case_t> cases;
		// Демонстрация HTTP/1.1 TCP
		case_t http1;
		// Устанавливаем название демонстрации
		http1.name = "HTTP/1.1 TCP";
		// Выбираем асинхронный HTTP-запрос
		http1.kind = kind_t::HTTP_ASYNC;
		// Добавляем демонстрацию в список
		cases.push_back(http1);
		// Демонстрация HTTP/2 TCP
		case_t http2;
		// Устанавливаем название демонстрации
		http2.name = "HTTP/2 TCP";
		// Выбираем асинхронный HTTP-запрос
		http2.kind = kind_t::HTTP_ASYNC;
		// Устанавливаем версию HTTP/2
		http2.version = proto::http::version_t::HTTP2;
		// Добавляем демонстрацию в список
		cases.push_back(http2);
		// Демонстрация HTTP/3 QUIC
		case_t http3;
		// Устанавливаем название демонстрации
		http3.name = "HTTP/3 QUIC";
		// Выбираем асинхронный HTTP-запрос
		http3.kind = kind_t::HTTP_ASYNC;
		// Устанавливаем транспорт QUIC
		http3.protocol = event::protocol_t::QUIC;
		// Устанавливаем версию HTTP/3
		http3.version = proto::http::version_t::HTTP3;
		// Добавляем демонстрацию в список
		cases.push_back(http3);
		// Демонстрация HTTP/1.1 TLS
		case_t httpTls;
		// Устанавливаем название демонстрации
		httpTls.name = "HTTP/1.1 TLS";
		// Выбираем асинхронный HTTP-запрос
		httpTls.kind = kind_t::HTTP_ASYNC;
		// Включаем защищённое соединение TLS
		httpTls.tls = true;
		// Добавляем демонстрацию в список
		cases.push_back(httpTls);
		// Демонстрация HTTP/2 TLS
		case_t http2Tls;
		// Устанавливаем название демонстрации
		http2Tls.name = "HTTP/2 TLS";
		// Выбираем асинхронный HTTP-запрос
		http2Tls.kind = kind_t::HTTP_ASYNC;
		// Включаем защищённое соединение TLS
		http2Tls.tls = true;
		// Устанавливаем версию HTTP/2
		http2Tls.version = proto::http::version_t::HTTP2;
		// Добавляем демонстрацию в список
		cases.push_back(http2Tls);
		// Демонстрация Websocket HTTP/1.1 TCP
		case_t wsHttp1;
		// Устанавливаем название демонстрации
		wsHttp1.name = "WebSocket HTTP/1.1 TCP";
		// Выбираем Websocket-обмен
		wsHttp1.kind = kind_t::WEBSOCKET;
		// Добавляем демонстрацию в список
		cases.push_back(wsHttp1);
		// Демонстрация Websocket HTTP/2 TCP
		case_t wsHttp2;
		// Устанавливаем название демонстрации
		wsHttp2.name = "WebSocket HTTP/2 TCP";
		// Выбираем Websocket-обмен
		wsHttp2.kind = kind_t::WEBSOCKET;
		// Устанавливаем версию HTTP/2
		wsHttp2.version = proto::http::version_t::HTTP2;
		// Добавляем демонстрацию в список
		cases.push_back(wsHttp2);
		// Демонстрация Websocket HTTP/3 QUIC
		case_t wsHttp3;
		// Устанавливаем название демонстрации
		wsHttp3.name = "WebSocket HTTP/3 QUIC";
		// Выбираем Websocket-обмен
		wsHttp3.kind = kind_t::WEBSOCKET;
		// Устанавливаем транспорт QUIC
		wsHttp3.protocol = event::protocol_t::QUIC;
		// Устанавливаем версию HTTP/3
		wsHttp3.version = proto::http::version_t::HTTP3;
		// Добавляем демонстрацию в список
		cases.push_back(wsHttp3);
		// Демонстрация Websocket TLS HTTP/1.1
		case_t wsTls;
		// Устанавливаем название демонстрации
		wsTls.name = "WebSocket TLS HTTP/1.1";
		// Выбираем Websocket-обмен
		wsTls.kind = kind_t::WEBSOCKET;
		// Включаем защищённое соединение TLS
		wsTls.tls = true;
		// Добавляем демонстрацию в список
		cases.push_back(wsTls);
		// Демонстрация Websocket TLS HTTP/2
		case_t ws2Tls;
		// Устанавливаем название демонстрации
		ws2Tls.name = "WebSocket TLS HTTP/2";
		// Выбираем Websocket-обмен
		ws2Tls.kind = kind_t::WEBSOCKET;
		// Включаем защищённое соединение TLS
		ws2Tls.tls = true;
		// Устанавливаем версию HTTP/2
		ws2Tls.version = proto::http::version_t::HTTP2;
		// Добавляем демонстрацию в список
		cases.push_back(ws2Tls);
		// Демонстрация синхронных методов HTTP/1.1 TCP
		case_t syncHttp1;
		// Устанавливаем название демонстрации
		syncHttp1.name = "HTTP sync methods over HTTP/1.1 TCP";
		// Выбираем синхронные HTTP-запросы
		syncHttp1.kind = kind_t::HTTP_SYNC;
		// Добавляем демонстрацию в список
		cases.push_back(syncHttp1);
		// Демонстрация синхронных методов HTTP/2 TCP
		case_t syncHttp2;
		// Устанавливаем название демонстрации
		syncHttp2.name = "HTTP sync methods over HTTP/2 TCP";
		// Выбираем синхронные HTTP-запросы
		syncHttp2.kind = kind_t::HTTP_SYNC;
		// Устанавливаем версию HTTP/2
		syncHttp2.version = proto::http::version_t::HTTP2;
		// Добавляем демонстрацию в список
		cases.push_back(syncHttp2);
		// Демонстрация синхронных методов HTTP/3 QUIC
		case_t syncHttp3;
		// Устанавливаем название демонстрации
		syncHttp3.name = "HTTP sync methods over HTTP/3 QUIC";
		// Выбираем синхронные HTTP-запросы
		syncHttp3.kind = kind_t::HTTP_SYNC;
		// Устанавливаем транспорт QUIC
		syncHttp3.protocol = event::protocol_t::QUIC;
		// Устанавливаем версию HTTP/3
		syncHttp3.version = proto::http::version_t::HTTP3;
		// Добавляем демонстрацию в список
		cases.push_back(syncHttp3);
		/**
		 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
		 */
		#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
			// Демонстрация HTTP/1.1 SCTP STREAM
			case_t sctpHttp;
			// Устанавливаем название демонстрации
			sctpHttp.name = "HTTP/1.1 SCTP STREAM";
			// Выбираем асинхронный HTTP-запрос
			sctpHttp.kind = kind_t::HTTP_ASYNC;
			// Устанавливаем транспорт SCTP
			sctpHttp.protocol = event::protocol_t::SCTP;
			// Добавляем демонстрацию в список
			cases.push_back(sctpHttp);
			// Демонстрация HTTP/3 SCTP SEQPACKET
			case_t sctpHttp3;
			// Устанавливаем название демонстрации
			sctpHttp3.name = "HTTP/3 SCTP SEQPACKET";
			// Выбираем асинхронный HTTP-запрос
			sctpHttp3.kind = kind_t::HTTP_ASYNC;
			// Устанавливаем тип сокета SCTP SEQPACKET
			sctpHttp3.type = event::type_t::SEQPACKET;
			// Устанавливаем транспорт SCTP
			sctpHttp3.protocol = event::protocol_t::SCTP;
			// Устанавливаем версию HTTP/3
			sctpHttp3.version = proto::http::version_t::HTTP3;
			// Добавляем демонстрацию в список
			cases.push_back(sctpHttp3);
			// Демонстрация прямого Websocket SCTP STREAM
			case_t sctpWs;
			// Устанавливаем название демонстрации
			sctpWs.name = "WebSocket direct SCTP STREAM";
			// Выбираем Websocket-обмен
			sctpWs.kind = kind_t::WEBSOCKET;
			// Включаем прямой режим без HTTP-рукопожатия
			sctpWs.direct = true;
			// Устанавливаем транспорт SCTP
			sctpWs.protocol = event::protocol_t::SCTP;
			// Устанавливаем явный режим Websocket
			sctpWs.mode = client::awh_t::mode_t::WEBSOCKET;
			// Добавляем демонстрацию в список
			cases.push_back(sctpWs);
			// Демонстрация прямого Websocket SCTP SEQPACKET
			case_t sctpWsSeq;
			// Устанавливаем название демонстрации
			sctpWsSeq.name = "WebSocket direct SCTP SEQPACKET";
			// Выбираем Websocket-обмен
			sctpWsSeq.kind = kind_t::WEBSOCKET;
			// Включаем прямой режим без HTTP-рукопожатия
			sctpWsSeq.direct = true;
			// Устанавливаем тип сокета SCTP SEQPACKET
			sctpWsSeq.type = event::type_t::SEQPACKET;
			// Устанавливаем транспорт SCTP
			sctpWsSeq.protocol = event::protocol_t::SCTP;
			// Устанавливаем явный режим Websocket
			sctpWsSeq.mode = client::awh_t::mode_t::WEBSOCKET;
			// Добавляем демонстрацию в список
			cases.push_back(sctpWsSeq);
		#endif
		// Возвращаем список демонстраций транспортов
		return cases;
	}
	/**
	 * @brief Метод формирования демонстраций сжатия HTTP и permessage-deflate
	 *
	 * @return список демонстраций сжатия
	 *
	 */
	static __AWH_INLINE__ vector <case_t> deflateCases() noexcept {
		// Список демонстраций сжатия
		vector <case_t> cases;
		// Демонстрация сжатия GZip поверх HTTP/1.1 TCP
		case_t gzipHttp1;
		// Устанавливаем название демонстрации
		gzipHttp1.name = "HTTP GZip over HTTP/1.1 TCP";
		// Выбираем встроенный кодек GZip
		gzipHttp1.codec = codec_t::GZIP;
		// Выбираем асинхронный HTTP-запрос
		gzipHttp1.kind = kind_t::HTTP_ASYNC;
		// Добавляем демонстрацию в список
		cases.push_back(gzipHttp1);
		// Демонстрация сжатия GZip поверх HTTP/2 TCP
		case_t gzipHttp2;
		// Устанавливаем название демонстрации
		gzipHttp2.name = "HTTP GZip over HTTP/2 TCP";
		// Выбираем встроенный кодек GZip
		gzipHttp2.codec = codec_t::GZIP;
		// Выбираем асинхронный HTTP-запрос
		gzipHttp2.kind = kind_t::HTTP_ASYNC;
		// Устанавливаем версию HTTP/2
		gzipHttp2.version = proto::http::version_t::HTTP2;
		// Добавляем демонстрацию в список
		cases.push_back(gzipHttp2);
		// Демонстрация сжатия GZip поверх HTTP/3 QUIC
		case_t gzipHttp3;
		// Устанавливаем название демонстрации
		gzipHttp3.name = "HTTP GZip over HTTP/3 QUIC";
		// Выбираем встроенный кодек GZip
		gzipHttp3.codec = codec_t::GZIP;
		// Выбираем асинхронный HTTP-запрос
		gzipHttp3.kind = kind_t::HTTP_ASYNC;
		// Устанавливаем транспорт QUIC
		gzipHttp3.protocol = event::protocol_t::QUIC;
		// Устанавливаем версию HTTP/3
		gzipHttp3.version = proto::http::version_t::HTTP3;
		// Добавляем демонстрацию в список
		cases.push_back(gzipHttp3);
		// Демонстрация произвольного кодека x-rev поверх HTTP/1.1 TCP
		case_t customHttp;
		// Устанавливаем название демонстрации
		customHttp.name = "HTTP custom codec x-rev over HTTP/1.1 TCP";
		// Выбираем произвольный кодек x-rev
		customHttp.codec = codec_t::CUSTOM;
		// Выбираем асинхронный HTTP-запрос
		customHttp.kind = kind_t::HTTP_ASYNC;
		// Добавляем демонстрацию в список
		cases.push_back(customHttp);
		// Демонстрация сжатия permessage-deflate в обе стороны поверх HTTP/1.1 TCP
		case_t wsBoth;
		// Устанавливаем название демонстрации
		wsBoth.name = "WebSocket permessage-deflate both over HTTP/1.1 TCP";
		// Выбираем Websocket-обмен
		wsBoth.kind = kind_t::WEBSOCKET;
		// Включаем сжатие в обе стороны
		wsBoth.deflate = deflate_t::BOTH;
		// Добавляем демонстрацию в список
		cases.push_back(wsBoth);
		// Демонстрация сжатия только исходящих сообщений клиента
		case_t wsToServer;
		// Устанавливаем название демонстрации
		wsToServer.name = "WebSocket permessage-deflate client to server over HTTP/1.1 TCP";
		// Выбираем Websocket-обмен
		wsToServer.kind = kind_t::WEBSOCKET;
		// Включаем сжатие в направлении клиент-сервер
		wsToServer.deflate = deflate_t::TO_SERVER;
		// Добавляем демонстрацию в список
		cases.push_back(wsToServer);
		// Демонстрация сжатия только исходящих сообщений сервера
		case_t wsToClient;
		// Устанавливаем название демонстрации
		wsToClient.name = "WebSocket permessage-deflate server to client over HTTP/1.1 TCP";
		// Выбираем Websocket-обмен
		wsToClient.kind = kind_t::WEBSOCKET;
		// Включаем сжатие в направлении сервер-клиент
		wsToClient.deflate = deflate_t::TO_CLIENT;
		// Добавляем демонстрацию в список
		cases.push_back(wsToClient);
		// Демонстрация сжатия permessage-deflate в обе стороны поверх HTTP/2 TCP
		case_t wsBothHttp2;
		// Устанавливаем название демонстрации
		wsBothHttp2.name = "WebSocket permessage-deflate both over HTTP/2 TCP";
		// Выбираем Websocket-обмен
		wsBothHttp2.kind = kind_t::WEBSOCKET;
		// Включаем сжатие в обе стороны
		wsBothHttp2.deflate = deflate_t::BOTH;
		// Устанавливаем версию HTTP/2
		wsBothHttp2.version = proto::http::version_t::HTTP2;
		// Добавляем демонстрацию в список
		cases.push_back(wsBothHttp2);
		// Демонстрация сжатия в обе стороны поверх HTTP/3 QUIC
		case_t wsBothHttp3;
		// Устанавливаем название демонстрации
		wsBothHttp3.name = "WebSocket permessage-deflate both over HTTP/3 QUIC";
		// Выбираем Websocket-обмен
		wsBothHttp3.kind = kind_t::WEBSOCKET;
		// Включаем сжатие в обе стороны
		wsBothHttp3.deflate = deflate_t::BOTH;
		// Устанавливаем транспорт QUIC
		wsBothHttp3.protocol = event::protocol_t::QUIC;
		// Устанавливаем версию HTTP/3
		wsBothHttp3.version = proto::http::version_t::HTTP3;
		// Добавляем демонстрацию в список
		cases.push_back(wsBothHttp3);
		// Возвращаем список демонстраций сжатия
		return cases;
	}
	/**
	 * @brief Метод формирования демонстраций потоковой отправки HTTP
	 *
	 * @return список демонстраций потоковой отправки
	 *
	 */
	static __AWH_INLINE__ vector <case_t> streamCases() noexcept {
		// Список демонстраций потоковой отправки
		vector <case_t> cases;
		// Демонстрация потокового обмена поверх HTTP/1.1 TCP
		case_t http1;
		// Устанавливаем название демонстрации
		http1.name = "HTTP streaming with trailers over HTTP/1.1 TCP";
		// Включаем потоковую отправку запроса и ответа
		http1.stream = true;
		// Выбираем асинхронный HTTP-запрос
		http1.kind = kind_t::HTTP_ASYNC;
		// Добавляем демонстрацию в список
		cases.push_back(http1);
		// Демонстрация потокового обмена поверх HTTP/2 TCP
		case_t http2;
		// Устанавливаем название демонстрации
		http2.name = "HTTP streaming with trailers over HTTP/2 TCP";
		// Включаем потоковую отправку запроса и ответа
		http2.stream = true;
		// Выбираем асинхронный HTTP-запрос
		http2.kind = kind_t::HTTP_ASYNC;
		// Устанавливаем версию HTTP/2
		http2.version = proto::http::version_t::HTTP2;
		// Добавляем демонстрацию в список
		cases.push_back(http2);
		// Демонстрация потокового обмена поверх HTTP/3 QUIC
		case_t http3;
		// Устанавливаем название демонстрации
		http3.name = "HTTP streaming with trailers over HTTP/3 QUIC";
		// Включаем потоковую отправку запроса и ответа
		http3.stream = true;
		// Выбираем асинхронный HTTP-запрос
		http3.kind = kind_t::HTTP_ASYNC;
		// Устанавливаем транспорт QUIC
		http3.protocol = event::protocol_t::QUIC;
		// Устанавливаем версию HTTP/3
		http3.version = proto::http::version_t::HTTP3;
		// Добавляем демонстрацию в список
		cases.push_back(http3);
		// Демонстрация потокового обмена поверх TLS HTTP/2
		case_t tls2;
		// Устанавливаем название демонстрации
		tls2.name = "HTTP streaming with trailers over TLS HTTP/2";
		// Включаем защищённое соединение TLS
		tls2.tls = true;
		// Включаем потоковую отправку запроса и ответа
		tls2.stream = true;
		// Выбираем асинхронный HTTP-запрос
		tls2.kind = kind_t::HTTP_ASYNC;
		// Устанавливаем версию HTTP/2
		tls2.version = proto::http::version_t::HTTP2;
		// Добавляем демонстрацию в список
		cases.push_back(tls2);
		/**
		 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
		 */
		#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
			// Демонстрация потокового обмена поверх HTTP/1.1 SCTP STREAM
			case_t sctp;
			// Устанавливаем название демонстрации
			sctp.name = "HTTP streaming with trailers over HTTP/1.1 SCTP STREAM";
			// Включаем потоковую отправку запроса и ответа
			sctp.stream = true;
			// Выбираем асинхронный HTTP-запрос
			sctp.kind = kind_t::HTTP_ASYNC;
			// Устанавливаем транспорт SCTP
			sctp.protocol = event::protocol_t::SCTP;
			// Добавляем демонстрацию в список
			cases.push_back(sctp);
		#endif
		// Возвращаем список демонстраций потоковой отправки
		return cases;
	}
	/**
	 * @brief Метод формирования демонстраций переключения режимов
	 *
	 * @return список демонстраций режимов работы
	 *
	 */
	static __AWH_INLINE__ vector <case_t> modeCases() noexcept {
		// Список демонстраций режимов работы
		vector <case_t> cases;
		// Описываем автоматический выбор HTTP по схеме URL
		case_t autoHttp;
		// Устанавливаем название демонстрации
		autoHttp.name = "AUTO mode selects HTTP by http scheme";
		// Устанавливаем автоматический режим клиента
		autoHttp.mode = client::awh_t::mode_t::AUTO;
		// Добавляем демонстрацию в список
		cases.push_back(autoHttp);
		// Описываем автоматический выбор Websocket по схеме URL
		case_t autoWs;
		// Устанавливаем название демонстрации
		autoWs.name = "AUTO mode selects WebSocket by ws scheme";
		// Выбираем Websocket-обмен
		autoWs.kind = kind_t::WEBSOCKET;
		// Устанавливаем автоматический режим клиента
		autoWs.mode = client::awh_t::mode_t::AUTO;
		// Добавляем демонстрацию в список
		cases.push_back(autoWs);
		// Описываем явный HTTP-режим
		case_t explicitHttp;
		// Устанавливаем название демонстрации
		explicitHttp.name = "Explicit HTTP mode over http scheme";
		// Устанавливаем явный режим HTTP
		explicitHttp.mode = client::awh_t::mode_t::HTTP;
		// Добавляем демонстрацию в список
		cases.push_back(explicitHttp);
		// Описываем явный режим Websocket
		case_t explicitWs;
		// Устанавливаем название демонстрации
		explicitWs.name = "Explicit WEBSOCKET mode over ws scheme";
		// Выбираем Websocket-обмен
		explicitWs.kind = kind_t::WEBSOCKET;
		// Устанавливаем явный режим Websocket
		explicitWs.mode = client::awh_t::mode_t::WEBSOCKET;
		// Добавляем демонстрацию в список
		cases.push_back(explicitWs);
		// Описываем отказ HTTP-режима для схемы Websocket
		case_t mismatchHttp;
		// Устанавливаем название демонстрации
		mismatchHttp.name = "HTTP mode refuses ws scheme";
		// Ожидаем отказ подготовки подключения
		mismatchHttp.expectOpenFailure = true;
		// Выбираем Websocket-обмен
		mismatchHttp.kind = kind_t::WEBSOCKET;
		// Устанавливаем явный режим HTTP
		mismatchHttp.mode = client::awh_t::mode_t::HTTP;
		// Добавляем демонстрацию в список
		cases.push_back(mismatchHttp);
		// Описываем отказ режима Websocket для схемы HTTP
		case_t mismatchWs;
		// Устанавливаем название демонстрации
		mismatchWs.name = "WEBSOCKET mode refuses http scheme";
		// Ожидаем отказ подготовки подключения
		mismatchWs.expectOpenFailure = true;
		// Устанавливаем явный режим Websocket
		mismatchWs.mode = client::awh_t::mode_t::WEBSOCKET;
		// Добавляем демонстрацию в список
		cases.push_back(mismatchWs);
		// Описываем отказ автоматического режима для неизвестной схемы
		case_t unsupported;
		// Устанавливаем название демонстрации
		unsupported.name = "AUTO mode refuses unknown scheme";
		// Устанавливаем адрес с неизвестной схемой
		unsupported.address = "ftp://127.0.0.1:1/file";
		// Ожидаем отказ подготовки подключения
		unsupported.expectOpenFailure = true;
		// Добавляем демонстрацию в список
		cases.push_back(unsupported);
		// Описываем сервер в режиме только HTTP — Websocket отклоняется
		case_t httpOnly;
		// Устанавливаем название демонстрации
		httpOnly.name = "Server HTTP mode refuses WebSocket upgrade";
		// Ожидаем отказ Websocket-обмена
		httpOnly.expectFailure = true;
		// Выбираем Websocket-обмен
		httpOnly.kind = kind_t::WEBSOCKET;
		// Устанавливаем режим сервера только HTTP
		httpOnly.serverMode = server::awh_t::mode_t::HTTP;
		// Добавляем демонстрацию в список
		cases.push_back(httpOnly);
		// Описываем сервер в режиме только Websocket — HTTP отклоняется
		case_t wsOnly;
		// Устанавливаем название демонстрации
		wsOnly.name = "Server WEBSOCKET mode refuses HTTP request";
		// Ожидаем отказ HTTP-обмена
		wsOnly.expectFailure = true;
		// Устанавливаем режим сервера только Websocket
		wsOnly.serverMode = server::awh_t::mode_t::WEBSOCKET;
		// Добавляем демонстрацию в список
		cases.push_back(wsOnly);
		// Описываем сервер в режиме только Websocket — Websocket обслуживается
		case_t wsOnlyOk;
		// Устанавливаем название демонстрации
		wsOnlyOk.name = "Server WEBSOCKET mode serves WebSocket";
		// Выбираем Websocket-обмен
		wsOnlyOk.kind = kind_t::WEBSOCKET;
		// Устанавливаем режим сервера только Websocket
		wsOnlyOk.serverMode = server::awh_t::mode_t::WEBSOCKET;
		// Добавляем демонстрацию в список
		cases.push_back(wsOnlyOk);
		// Возвращаем список демонстраций режимов работы
		return cases;
	}
	/**
	 * @brief Метод формирования демонстраций серверного HTTP
	 *
	 * @return список демонстраций серверного HTTP
	 *
	 */
	static __AWH_INLINE__ vector <case_t> serverWebCases() noexcept {
		// Список демонстраций серверного HTTP
		vector <case_t> cases;
		// Демонстрация HTTP/1.1 TCP
		case_t http1;
		// Устанавливаем название демонстрации
		http1.name = "Server HTTP/1.1 TCP";
		// Выбираем асинхронный HTTP-запрос
		http1.kind = kind_t::HTTP_ASYNC;
		// Добавляем демонстрацию в список
		cases.push_back(http1);
		// Демонстрация HTTP/2 TCP
		case_t http2;
		// Устанавливаем название демонстрации
		http2.name = "Server HTTP/2 TCP";
		// Выбираем асинхронный HTTP-запрос
		http2.kind = kind_t::HTTP_ASYNC;
		// Устанавливаем версию HTTP/2
		http2.version = proto::http::version_t::HTTP2;
		// Добавляем демонстрацию в список
		cases.push_back(http2);
		// Демонстрация HTTP/3 QUIC
		case_t http3;
		// Устанавливаем название демонстрации
		http3.name = "Server HTTP/3 QUIC";
		// Выбираем асинхронный HTTP-запрос
		http3.kind = kind_t::HTTP_ASYNC;
		// Устанавливаем транспорт QUIC
		http3.protocol = event::protocol_t::QUIC;
		// Устанавливаем версию HTTP/3
		http3.version = proto::http::version_t::HTTP3;
		// Добавляем демонстрацию в список
		cases.push_back(http3);
		// Демонстрация HTTP/1.1 TLS
		case_t httpTls;
		// Включаем защищённое соединение TLS
		httpTls.tls = true;
		// Устанавливаем название демонстрации
		httpTls.name = "Server HTTP/1.1 TLS";
		// Выбираем асинхронный HTTP-запрос
		httpTls.kind = kind_t::HTTP_ASYNC;
		// Добавляем демонстрацию в список
		cases.push_back(httpTls);
		// Демонстрация HTTP/2 TLS
		case_t http2Tls;
		// Включаем защищённое соединение TLS
		http2Tls.tls = true;
		// Устанавливаем название демонстрации
		http2Tls.name = "Server HTTP/2 TLS";
		// Выбираем асинхронный HTTP-запрос
		http2Tls.kind = kind_t::HTTP_ASYNC;
		// Устанавливаем версию HTTP/2
		http2Tls.version = proto::http::version_t::HTTP2;
		// Добавляем демонстрацию в список
		cases.push_back(http2Tls);
		// Демонстрация сервера только HTTP с обслуживанием запроса
		case_t httpOnly;
		// Устанавливаем название демонстрации
		httpOnly.name = "Server HTTP mode serves HTTP request";
		// Выбираем асинхронный HTTP-запрос
		httpOnly.kind = kind_t::HTTP_ASYNC;
		// Устанавливаем режим сервера только HTTP
		httpOnly.serverMode = server::awh_t::mode_t::HTTP;
		// Добавляем демонстрацию в список
		cases.push_back(httpOnly);
		// Демонстрация синхронных методов через сервер
		case_t syncHttp;
		// Устанавливаем название демонстрации
		syncHttp.name = "Server HTTP sync methods";
		// Выбираем синхронные HTTP-запросы
		syncHttp.kind = kind_t::HTTP_SYNC;
		// Добавляем демонстрацию в список
		cases.push_back(syncHttp);
		/**
		 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
		 */
		#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
			// Демонстрация HTTP/1.1 SCTP STREAM
			case_t sctpHttp;
			// Устанавливаем название демонстрации
			sctpHttp.name = "Server HTTP/1.1 SCTP STREAM";
			// Выбираем асинхронный HTTP-запрос
			sctpHttp.kind = kind_t::HTTP_ASYNC;
			// Устанавливаем транспорт SCTP
			sctpHttp.protocol = event::protocol_t::SCTP;
			// Добавляем демонстрацию в список
			cases.push_back(sctpHttp);
			// Демонстрация HTTP/3 SCTP SEQPACKET
			case_t sctpHttp3;
			// Устанавливаем название демонстрации
			sctpHttp3.name = "Server HTTP/3 SCTP SEQPACKET";
			// Выбираем асинхронный HTTP-запрос
			sctpHttp3.kind = kind_t::HTTP_ASYNC;
			// Устанавливаем тип сокета SCTP SEQPACKET
			sctpHttp3.type = event::type_t::SEQPACKET;
			// Устанавливаем транспорт SCTP
			sctpHttp3.protocol = event::protocol_t::SCTP;
			// Устанавливаем версию HTTP/3
			sctpHttp3.version = proto::http::version_t::HTTP3;
			// Добавляем демонстрацию в список
			cases.push_back(sctpHttp3);
		#endif
		// Возвращаем список демонстраций серверного HTTP
		return cases;
	}
	/**
	 * @brief Метод формирования демонстраций серверного Websocket
	 *
	 * @return список демонстраций серверного Websocket
	 *
	 */
	static __AWH_INLINE__ vector <case_t> serverWebsocketCases() noexcept {
		// Список демонстраций серверного Websocket
		vector <case_t> cases;
		// Демонстрация Websocket HTTP/1.1 TCP
		case_t wsHttp1;
		// Устанавливаем название демонстрации
		wsHttp1.name = "Server WebSocket HTTP/1.1 TCP";
		// Выбираем Websocket-обмен
		wsHttp1.kind = kind_t::WEBSOCKET;
		// Добавляем демонстрацию в список
		cases.push_back(wsHttp1);
		// Демонстрация Websocket HTTP/2 TCP
		case_t wsHttp2;
		// Устанавливаем название демонстрации
		wsHttp2.name = "Server WebSocket HTTP/2 TCP";
		// Выбираем Websocket-обмен
		wsHttp2.kind = kind_t::WEBSOCKET;
		// Устанавливаем версию HTTP/2
		wsHttp2.version = proto::http::version_t::HTTP2;
		// Добавляем демонстрацию в список
		cases.push_back(wsHttp2);
		// Демонстрация Websocket HTTP/3 QUIC
		case_t wsHttp3;
		// Устанавливаем название демонстрации
		wsHttp3.name = "Server WebSocket HTTP/3 QUIC";
		// Выбираем Websocket-обмен
		wsHttp3.kind = kind_t::WEBSOCKET;
		// Устанавливаем транспорт QUIC
		wsHttp3.protocol = event::protocol_t::QUIC;
		// Устанавливаем версию HTTP/3
		wsHttp3.version = proto::http::version_t::HTTP3;
		// Добавляем демонстрацию в список
		cases.push_back(wsHttp3);
		// Демонстрация Websocket TLS HTTP/1.1
		case_t wsTls;
		// Устанавливаем название демонстрации
		wsTls.name = "Server WebSocket TLS HTTP/1.1";
		// Включаем защищённое соединение TLS
		wsTls.tls = true;
		// Выбираем Websocket-обмен
		wsTls.kind = kind_t::WEBSOCKET;
		// Добавляем демонстрацию в список
		cases.push_back(wsTls);
		// Демонстрация Websocket TLS HTTP/2
		case_t ws2Tls;
		// Устанавливаем название демонстрации
		ws2Tls.name = "Server WebSocket TLS HTTP/2";
		// Включаем защищённое соединение TLS
		ws2Tls.tls = true;
		// Выбираем Websocket-обмен
		ws2Tls.kind = kind_t::WEBSOCKET;
		// Устанавливаем версию HTTP/2
		ws2Tls.version = proto::http::version_t::HTTP2;
		// Добавляем демонстрацию в список
		cases.push_back(ws2Tls);
		// Демонстрация разрешённого источника запроса
		case_t originOk;
		// Устанавливаем название демонстрации
		originOk.name = "Server WebSocket accepts allowed Origin";
		// Выбираем Websocket-обмен
		originOk.kind = kind_t::WEBSOCKET;
		// Устанавливаем источник запроса клиента
		originOk.origin = "http://allowed.test";
		// Добавляем демонстрацию в список
		cases.push_back(originOk);
		// Демонстрация отказа по неразрешённому источнику запроса
		case_t originReject;
		// Устанавливаем название демонстрации
		originReject.name = "Server WebSocket refuses forbidden Origin";
		// Выбираем Websocket-обмен
		originReject.kind = kind_t::WEBSOCKET;
		// Устанавливаем источник запроса клиента
		originReject.origin = "http://denied.test";
		// Устанавливаем разрешённый сервером источник запроса
		originReject.serverOrigin = "http://allowed.test";
		// Ожидаем отказ рукопожатия
		originReject.expectFailure = true;
		// Добавляем демонстрацию в список
		cases.push_back(originReject);
		// Демонстрация согласования подпротокола
		case_t subprotocolOk;
		// Устанавливаем название демонстрации
		subprotocolOk.name = "Server WebSocket accepts supported subprotocol";
		// Выбираем Websocket-обмен
		subprotocolOk.kind = kind_t::WEBSOCKET;
		// Устанавливаем предлагаемый подпротокол
		subprotocolOk.subprotocol = "chat";
		// Добавляем демонстрацию в список
		cases.push_back(subprotocolOk);
		// Демонстрация отказа по превышению размера сообщения
		case_t maxMessageReject;
		// Устанавливаем название демонстрации
		maxMessageReject.name = "Server WebSocket closes oversized message";
		// Выбираем Websocket-обмен
		maxMessageReject.kind = kind_t::WEBSOCKET;
		// Устанавливаем предельный размер сообщения меньше отправляемого
		maxMessageReject.maxMessage = 4;
		// Ожидаем закрытие сессии с ошибкой
		maxMessageReject.expectFailure = true;
		// Добавляем демонстрацию в список
		cases.push_back(maxMessageReject);
		/**
		 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
		 */
		#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
			// Демонстрация прямого Websocket SCTP STREAM
			case_t sctpWs;
			// Устанавливаем название демонстрации
			sctpWs.name = "Server direct WebSocket SCTP STREAM";
			// Выбираем Websocket-обмен
			sctpWs.kind = kind_t::WEBSOCKET;
			// Включаем прямой режим без HTTP-рукопожатия
			sctpWs.direct = true;
			// Устанавливаем транспорт SCTP
			sctpWs.protocol = event::protocol_t::SCTP;
			// Устанавливаем явный режим Websocket
			sctpWs.mode = client::awh_t::mode_t::WEBSOCKET;
			// Добавляем демонстрацию в список
			cases.push_back(sctpWs);
			// Демонстрация прямого Websocket SCTP SEQPACKET
			case_t sctpWsSeq;
			// Устанавливаем название демонстрации
			sctpWsSeq.name = "Server direct WebSocket SCTP SEQPACKET";
			// Выбираем Websocket-обмен
			sctpWsSeq.kind = kind_t::WEBSOCKET;
			// Включаем прямой режим без HTTP-рукопожатия
			sctpWsSeq.direct = true;
			// Устанавливаем тип сокета SCTP SEQPACKET
			sctpWsSeq.type = event::type_t::SEQPACKET;
			// Устанавливаем транспорт SCTP
			sctpWsSeq.protocol = event::protocol_t::SCTP;
			// Устанавливаем явный режим Websocket
			sctpWsSeq.mode = client::awh_t::mode_t::WEBSOCKET;
			// Добавляем демонстрацию в список
			cases.push_back(sctpWsSeq);
		#endif
		// Возвращаем список демонстраций серверного Websocket
		return cases;
	}
	/**
	 * @brief Метод выполнения одновременного HTTP- и Websocket-обмена на одном порту
	 *
	 * @return признак успешного выполнения обоих обменов
	 *
	 */
	static __AWH_INLINE__ bool samePort() noexcept {
		// Выводим название демонстрации
		cout << "== Same port HTTP and WebSocket ==" << endl;
		// Подбираем свободный порт сервера
		const uint16_t port = pickTestPort(28600);
		// Признак завершения Websocket-обмена
		bool wsDone = false;
		// Признак отказа обмена
		bool failed = false;
		// Признак завершения HTTP-обмена
		bool httpDone = false;
		// Признак завершения обоих обменов
		bool finished = false;
		// Код состояния HTTP-ответа
		uint16_t code = 0;
		// Полученное Websocket-эхо
		string echoed = "";
		// Тело HTTP-ответа
		string httpBody = "";
		// Создаём единый сервер
		server::awh_t server;
		// Адрес слушателя на локальной петле
		uri_t address;
		// Разбираем адрес слушателя
		address.parse("http://127.0.0.1:" + ::to_string(port));
		// Настраиваем слушатель на локальной петле
		if(!server.bind(address))
			// Возвращаем отказ настройки
			return false;
		// Отвечаем на HTTP-запрос сервера
		server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
			// Заголовки ответа сервера
			proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (200), "OK"));
			// Устанавливаем тип содержимого
			headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
			// Добавляем стандартные заголовки ответа
			static_cast <void> (headers.addDefaultHeaders());
			// Отправляем HTTP-ответ
			server.send(cid, sid, headers, "http-ok", 7);
		}, _1, _2);
		// Возвращаем эхо сообщений Websocket
		server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
			// Отправляем эхо сообщения
			server.sendMessage(cid, sid, data, size, text);
		}, _1, _2, _3, _4, _5);
		// Создаём HTTP-клиент
		client::awh_t httpClient;
		// Выбираем явный режим HTTP
		httpClient.mode(client::awh_t::mode_t::HTTP);
		// Создаём Websocket-клиент
		client::awh_t wsClient;
		// Выбираем явный режим Websocket
		wsClient.mode(client::awh_t::mode_t::WEBSOCKET);
		// Адрес Websocket-клиента
		uri_t wsUrl;
		// Разбираем адрес Websocket-клиента
		wsUrl.parse("ws://127.0.0.1:" + ::to_string(port) + "/ws");
		// Адрес HTTP-запроса клиента
		uri_t httpUrl;
		// Разбираем адрес HTTP-запроса
		httpUrl.parse("http://127.0.0.1:" + ::to_string(port) + "/http");
		// Событие уведомителя сторожевого таймаута
		unit::notifier_t notifier;
		// Идентификатор события уведомителя
		const event::id_t watchdog = notifier.create();
		// Функция остановки всех сторон обмена
		auto stopAll = [&]() noexcept {
			// Останавливаем HTTP-клиент
			httpClient.stop();
			// Останавливаем Websocket-клиент
			wsClient.stop();
			// Останавливаем сервер и цикл событий
			server.stop();
		};
		// Функция проверки завершения обоих обменов
		auto finish = [&]() noexcept {
			// Проверяем завершение обоих обменов
			if(!httpDone || !wsDone || finished)
				// Возвращаемся к ожиданию
				return;
			// Отмечаем завершение обоих обменов
			finished = true;
			// Останавливаем все стороны обмена
			stopAll();
		};
		// Завершаем проверку при ошибке Websocket-клиента
		wsClient.on <void (const uint16_t)> ("error", [&](const uint16_t) noexcept {
			// Помечаем отказ обмена
			failed = true;
			// Отмечаем завершение Websocket-обмена
			wsDone = true;
			// Проверяем завершение обоих обменов
			finish();
		}, _1);
		// Отправляем HTTP-запрос после открытия соединения
		httpClient.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
			// Заголовки HTTP-запроса
			proto::http::headers_t headers;
			// Отправляем GET-запрос
			httpClient.send(proto::http::method_t::GET, httpUrl, headers);
		}, _1);
		// Завершаем проверку при ошибке HTTP-клиента
		httpClient.on <void (const uint16_t)> ("error", [&](const uint16_t) noexcept {
			// Помечаем отказ обмена
			failed = true;
			// Отмечаем завершение HTTP-обмена
			httpDone = true;
			// Проверяем завершение обоих обменов
			finish();
		}, _1);
		// Отправляем сообщение после открытия Websocket-сессии
		wsClient.on <void (const uint64_t)> ("open", [&](const uint64_t sid) noexcept {
			// Отправляем текстовое сообщение
			wsClient.sendMessage(sid, "hello", 5, true);
		}, _1);
		// Завершаем HTTP-этап после получения ответа
		httpClient.on <void (const uint64_t)> ("complete", [&](const uint64_t) noexcept {
			// Отмечаем завершение HTTP-обмена
			httpDone = true;
			// Проверяем завершение обоих обменов
			finish();
		}, _1);
		// Обрабатываем срабатывание сторожевого таймаута
		notifier.on <void (const event::id_t, const size_t)> ("trigger", [&](const event::id_t, const size_t) noexcept {
			// Помечаем отказ обмена по таймауту
			failed = true;
			// Останавливаем все стороны обмена
			stopAll();
		}, _1, _2);
		// Запоминаем код ответа HTTP
		httpClient.on <void (const uint64_t, const uint16_t, const string &)> ("response", [&](const uint64_t, const uint16_t responseCode, const string &) noexcept {
			// Запоминаем код ответа
			code = responseCode;
		}, _1, _2, _3);
		// Накапливаем тело HTTP-ответа
		httpClient.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
			// Дописываем октеты тела ответа
			httpBody.append(reinterpret_cast <const char *> (data), size);
		}, _1, _2, _3, _4);
		// Завершаем Websocket-этап после получения эха
		wsClient.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
			// Запоминаем полученное сообщение
			echoed.assign(reinterpret_cast <const char *> (data), size);
			// Закрываем Websocket-сессию
			wsClient.close(1000, "");
			// Отмечаем завершение Websocket-обмена
			wsDone = true;
			// Проверяем завершение обоих обменов
			finish();
		}, _1, _2, _3, _4);
		// Подготавливаем HTTP-клиент до запуска цикла событий
		if(!httpClient.open(httpUrl))
			// Возвращаем отказ подготовки HTTP-клиента
			return false;
		// Подготавливаем Websocket-клиент до запуска цикла событий
		if(!wsClient.open(wsUrl))
			// Возвращаем отказ подготовки Websocket-клиента
			return false;
		// Запускаем слушатель и обоих клиентов при запуске цикла сервера
		server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
			// Если цикл событий сервера запущен
			if(status == event::status_t::LAUNCHED){
				// Начинаем прослушивание подключений
				server.listen(100);
				// Запускаем HTTP-клиент в текущем потоке цикла
				httpClient.start();
				// Запускаем Websocket-клиент в текущем потоке цикла
				wsClient.start();
			}
		}, _1);
		// Обещание завершения фонового потока цикла событий
		promise <void> finishedThread;
		// Ожидание завершения фонового потока цикла событий
		future <void> waiter = finishedThread.get_future();
		// Запускаем сервер в фоновом потоке
		thread worker([&]() noexcept {
			// Запускаем цикл событий сервера
			server.start();
			// Сигнализируем завершение работы фонового потока
			finishedThread.set_value();
		});
		// Ожидаем завершения обмена в пределах сторожевого таймаута
		if(waiter.wait_for(chrono::milliseconds(10000)) == future_status::timeout){
			// Октет сигнала сторожевого таймаута
			const uint8_t signal = 1;
			// Передаём остановку в поток цикла через уведомитель
			notifier.trigger(watchdog, &signal, sizeof(signal));
			// Ожидаем завершения фонового потока
			waiter.wait_for(chrono::seconds(5));
		}
		// Дожидаемся завершения фонового потока
		if(worker.joinable())
			// Соединяем фоновый поток
			worker.join();
		// Проверяем успешность обоих обменов
		const bool success = (!failed && httpDone && wsDone && (code == 200) && (httpBody == "http-ok") && (echoed == "hello"));
		// Выводим итог одновременных обменов
		cout << "Same port HTTP and WebSocket: " << (success ? "OK" : "FAIL") << ", code=" << code << ", body=\"" << httpBody << "\", echo=\"" << echoed << "\"" << endl;
		// Возвращаем признак успеха
		return success;
	}
	/**
	 * @brief Метод формирования полного набора демонстраций единого AWH
	 *
	 * @return список всех демонстраций
	 *
	 */
	static __AWH_INLINE__ vector <case_t> scenariosCases() noexcept {
		// Полный список демонстраций
		vector <case_t> cases;
		/**
		 * Добавляем демонстрации всех транспортов
		 */
		for(const auto & item : transportsCases())
			// Добавляем демонстрацию в общий список
			cases.push_back(item);
		/**
		 * Добавляем демонстрации авторизации Basic
		 */
		for(const auto & item : authCases(proto::http::auth_t::type_t::BASIC, proto::http::auth_t::hash_t::NONE))
			// Добавляем демонстрацию в общий список
			cases.push_back(item);
		/**
		 * Добавляем демонстрации авторизации Bearer
		 */
		for(const auto & item : authCases(proto::http::auth_t::type_t::BEARER, proto::http::auth_t::hash_t::NONE))
			// Добавляем демонстрацию в общий список
			cases.push_back(item);
		/**
		 * Добавляем демонстрации авторизации Digest
		 */
		for(const auto & item : authCases(proto::http::auth_t::type_t::DIGEST, proto::http::auth_t::hash_t::MD5))
			// Добавляем демонстрацию в общий список
			cases.push_back(item);
		/**
		 * Добавляем демонстрации авторизации HMAC
		 */
		for(const auto & item : authCases(proto::http::auth_t::type_t::HMAC, proto::http::auth_t::hash_t::SHA256))
			// Добавляем демонстрацию в общий список
			cases.push_back(item);
		/**
		 * Добавляем демонстрации сжатия
		 */
		for(const auto & item : deflateCases())
			// Добавляем демонстрацию в общий список
			cases.push_back(item);
		/**
		 * Добавляем демонстрации потоковой отправки
		 */
		for(const auto & item : streamCases())
			// Добавляем демонстрацию в общий список
			cases.push_back(item);
		/**
		 * Добавляем демонстрации режимов работы
		 */
		for(const auto & item : modeCases())
			// Добавляем демонстрацию в общий список
			cases.push_back(item);
		// Возвращаем полный список демонстраций
		return cases;
	}
	/**
	 * @brief Метод формирования демонстраций MULTICERT с выбором по SNI
	 *
	 * @return список демонстраций MULTICERT
	 *
	 */
	static __AWH_INLINE__ vector <case_t> multicertCases() noexcept {
		// Список демонстраций MULTICERT
		vector <case_t> cases;
		// Демонстрация MULTICERT HTTP/1.1 TLS
		case_t httpTls;
		// Устанавливаем название демонстрации
		httpTls.name = "MULTICERT HTTP/1.1 over TLS (SNI)";
		// Выбираем асинхронный HTTP-запрос
		httpTls.kind = kind_t::HTTP_ASYNC;
		// Включаем защищённое соединение TLS
		httpTls.tls = true;
		// Включаем выбор сертификата MULTICERT по SNI
		httpTls.multicert = true;
		// Добавляем демонстрацию в список
		cases.push_back(httpTls);
		// Демонстрация MULTICERT HTTP/2 TLS
		case_t http2Tls;
		// Устанавливаем название демонстрации
		http2Tls.name = "MULTICERT HTTP/2 over TLS (SNI)";
		// Выбираем асинхронный HTTP-запрос
		http2Tls.kind = kind_t::HTTP_ASYNC;
		// Включаем защищённое соединение TLS
		http2Tls.tls = true;
		// Включаем выбор сертификата MULTICERT по SNI
		http2Tls.multicert = true;
		// Устанавливаем версию HTTP/2
		http2Tls.version = proto::http::version_t::HTTP2;
		// Добавляем демонстрацию в список
		cases.push_back(http2Tls);
		// Демонстрация MULTICERT Websocket TLS HTTP/1.1
		case_t wsTls;
		// Устанавливаем название демонстрации
		wsTls.name = "MULTICERT WebSocket over TLS HTTP/1.1 (SNI)";
		// Выбираем Websocket-обмен
		wsTls.kind = kind_t::WEBSOCKET;
		// Включаем защищённое соединение TLS
		wsTls.tls = true;
		// Включаем выбор сертификата MULTICERT по SNI
		wsTls.multicert = true;
		// Добавляем демонстрацию в список
		cases.push_back(wsTls);
		// Демонстрация MULTICERT Websocket TLS HTTP/2
		case_t ws2Tls;
		// Устанавливаем название демонстрации
		ws2Tls.name = "MULTICERT WebSocket over TLS HTTP/2 (SNI)";
		// Выбираем Websocket-обмен
		ws2Tls.kind = kind_t::WEBSOCKET;
		// Включаем защищённое соединение TLS
		ws2Tls.tls = true;
		// Включаем выбор сертификата MULTICERT по SNI
		ws2Tls.multicert = true;
		// Устанавливаем версию HTTP/2
		ws2Tls.version = proto::http::version_t::HTTP2;
		// Добавляем демонстрацию в список
		cases.push_back(ws2Tls);
		// Возвращаем список демонстраций MULTICERT
		return cases;
	}
};

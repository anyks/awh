/**
 * @file facade.cpp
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
 * @brief Интеграционный тест фасадов WEB (HTTP-клиент и HTTP-сервер) поверх TCP
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <algorithm>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <chrono>
#include <cstdint>

/**
 * Подключаем заголовочные файлы тестового фреймворка
 */
#include <gtest/gtest.h>

/**
 * Подключаем заголовочный файл выбора свободного порта тестового узла
 */
#include "../http/proxy/port.hpp"

/**
 * Подключаем заголовочные файлы фасадов сервера и клиента WEB
 */
#include "../../../include/server/web.hpp"
#include "../../../include/client/web.hpp"
#include "../../../include/compressor/block.hpp"
#include "../../../include/unit/notifier.hpp"
#include "../../../include/cryptography/tls/coder.hpp"
#include "../../../include/proto/quic/params.hpp"
#include "../../../include/cryptography/fingerprint.hpp"
#include "../quic/quic.hpp"

/**
 * Снимаем макросы MS Windows, сталкивающиеся с именами членов перечислений AWH
 *
 * @details Проверка называет члены STRICT, TEXT и FAILED в своём коде, а заголовки
 *          AWH возвращают эти имена потребителю следом за своими объявлениями.
 *          Потому файл защищает себя той же парой, как в tests/net/io/static.cpp:
 *          снятие после всех подключений и возврат в самом конце файла
 *
 */
#include "../../../include/sys/macro/suppress.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;
/**
 * Используем пространство имён заполнителей связывания функций
 */
using namespace std::placeholders;

/**
 * @brief Внутренние средства интеграционного окружения фасадов WEB
 *
 */
namespace {
	/**
	 * @brief Структура итогов прогона
	 *
	 */
	typedef struct Result {
		// Признак полученного ответа сервера
		bool answered;
		// Признак прервания сторожевым таймаутом
		bool timedOut;
		// Код состояния ответа сервера
		uint16_t code;
		// Собранное тело ответа сервера
		std::string body;
		// Собранное тело запроса на сервере
		std::string request;
		// Метод запроса на сервере
		proto::http::method_t method;
		// Признак полученного сервером события request
		bool requested;
		// Признак полученного клиентом события redirect
		bool redirected;
		// Признак полученного клиентом события trailers
		bool trailersSeen;
		// Количество полученных сервером запросов
		uint8_t requests;
		// Метод последнего запроса на сервере
		proto::http::method_t finalMethod;
		// Путь последнего запроса на сервере
		std::string finalPath;
		// Собранное клиентом тело последнего запроса на сервере
		std::string finalBody;
		// Признак полученных клиентом заголовков ответа
		bool headersSeen;
		// Значение заголовка Content-Encoding ответа
		std::string encoding;
		// Значение первого трейлера ответа
		std::string trailer;
		// Количество фрагментов тела ответа
		size_t chunks;
		// Признак корректности геттеров клиента
		bool getters;
		// Признак корректности геттеров сервера
		bool serverGetters;
		// Признак полученного клиентом ответа PONG
		bool ponged;
		// Признак полученной сервером проверки доступности
		bool pinged;
		// Признак полученного сервером ответа PONG
		bool serverPonged;
		// Признак полученного сервером отпечатка TLS клиента
		bool fingerprint;
		// Отпечаток JA3 клиента
		std::string ja3;
		// Снимок профиля отпечатка клиента
		vector <uint8_t> snapshot;
		// Разобранный адрес последнего запроса сервера
		uri_t uri;
		// Разобранный адрес последнего запроса клиента
		uri_t clientURI;
		// Порт сервера прогона
		uint16_t port;
		// Признак полученного клиентом события error
		bool errorSeen;
		// Код ошибки клиентского фасада
		uint16_t errorCode;
		// Результат вызова ping клиентским фасадом
		bool pingResult;
		// Количество полевых коллбэков header клиента
		size_t clientHeaderFields;
		// Количество полевых коллбэков header сервера
		size_t serverHeaderFields;
		// Количество полевых коллбэков trailer клиента
		size_t clientTrailerFields;
		// Количество полевых коллбэков trailer сервера
		size_t serverTrailerFields;
		// Признак отказа декодирования тела сервером
		bool decodeFailed;
		/**
		 * @brief Конструктор структуры "Result"
		 *
		 */
		explicit Result() noexcept :
		 answered(false), timedOut(false), code(0), body(), request(), method(proto::http::method_t::NONE), requested(false),
		 redirected(false), trailersSeen(false), requests(0), finalMethod(proto::http::method_t::NONE), finalPath(), finalBody(),
		 headersSeen(false), encoding(), trailer(), chunks(0), getters(false), serverGetters(false),
		 ponged(false), pinged(false), serverPonged(false), fingerprint(false), ja3(), snapshot(),
		 uri(), clientURI(), port(0), errorSeen(false), errorCode(0), pingResult(false),
		 clientHeaderFields(0), serverHeaderFields(0), clientTrailerFields(0), serverTrailerFields(0), decodeFailed(false) {}
	} result_t;
	/**
	 * @brief Класс интеграционного окружения клиентского и серверного фасадов WEB
	 *
	 */
	class WebFacadeHarness {
		private:
			// Уведомитель сторожевого таймаута
			unit::notifier_t _notifier;
			// Идентификатор события уведомителя сторжевого таймаута
			event::id_t _watchdog;
			// Серверный фасад WEB
			std::unique_ptr <server::web_t> _server;
			// Второй серверный фасад WEB для перенаправления на другой origin QUIC
			std::unique_ptr <server::web_t> _serverB;
			// Клиентский фасад WEB
			std::unique_ptr <client::web_t> _client;
			// Порт прослушивания сервера
			uint16_t _port;
			// Итоги прогона
			result_t _result;
			// Версия протокола HTTP прогона
			proto::http::version_t _version;
			// Тип сокета транспорта прогона
			event::type_t _type;
			// Протокол транспорта прогона
			event::protocol_t _protocol;
			// Метод запроса клиента прогона
			proto::http::method_t _method;
			// Тестовое окружение транспортной безопасности QUIC
			QuicSecurity * _security;
			// Режим отправки запроса клиентом (0 — фиксированный, 1 — потоковый, 2 — вытягивающий)
			uint8_t _requestMode;
			// Режим отправки ответа сервером (0 — фиксированный, 1 — потоковый с трейлерами, 2 — вытягивающий)
			uint8_t _responseMode;
			// Идентификатор последнего отправленного клиентом запроса
			uint64_t _rid;
			// Признак отправки PING клиентом
			bool _clientPing;
			// Признак отправки PING сервером
			bool _serverPing;
			// Признак выполненной отправки PING сервером
			bool _serverPingSent;
			// Признак проверки отказа ping клиентом
			bool _pingUnsupported;
			// Токен проверки доступности прогона
			uint64_t _token;
			// Код перенаправления сервера прогона (ноль отключает)
			uint16_t _redirectCode;
			// Признак бесконечного цикла перенаправлений
			bool _redirectLoop;
			// Явный адрес перенаправления сервера прогона
			std::string _redirectLocation;
			// Порт второго слушателя сервера для перенаправления на другой origin
			uint16_t _portB;
			// Признак проверки перенаправления на другой origin
			bool _crossOrigin;
			// Признак добавленного второго слушателя
			bool _listeningB;
			// Признак второго слушателя QUIC на том же фасаде сервера (без отдельного serverB)
			bool _sameListenerB;
			// Тело запроса и ответа прогона
			std::string _payload;
			// Признак мультипротокольного режима сервера
			bool _multi;
			// Признак абсолютного адреса запроса
			bool _absolute;
			// Признак сжатия тела запроса встроенным кодеком GZip
			bool _requestGzip;
			// Метод сжатия тела запроса и имя его кодирования
			compressor::method_t _requestMethod;
			// Имя кодирования тела запроса при обобщённом сжатии
			std::string _requestEncoding;
			// Принудительный заголовок кодирования ответа
			std::string _forceEncoding;
			// Метод ручного сжатия тела ответа при обобщённом режиме
			compressor::method_t _responseMethod;
			// Имя кодирования тела ответа при обобщённом режиме
			std::string _responseEncoding;
			// Предел перенаправлений клиента прогона
			uint8_t _redirectLimit;
			// Список встроенных кодеков компрессии прогона
			vector <compressor::method_t> _compressors;
			// Список произвольных кодирований прогона
			vector <std::string> _codecs;
			// Признак отказа произвольного декодера клиента прогона
			bool _codecRefuse;
			// Схема HTTP-авторизации прогона
			proto::http::auth_t::type_t _scheme;
			// Алгоритм хэширования HTTP-авторизации прогона
			proto::http::auth_t::hash_t _hash;
			// Идентификатор шаблона контекста безопасности TLS сервера
			tls::coder::id_t _cts;
			// Идентификатор шаблона контекста безопасности TLS клиента
			tls::coder::id_t _ctl;
			// Идентификатор шаблона браузерного отпечатка клиента
			uint8_t _browserFid;
		private:
			/**
			 * @brief Метод обработки изменения статуса сервера
			 *
			 * @param status статус состояния
			 *
			 */
			void serverStatus(const event::status_t status) noexcept {
				// Если сервер запущен
				if(status == event::status_t::LAUNCHED){
					// Начинаем прослушивание подключений
					this->_server->listen(100);
					// Если проверяется перенаправление на другой origin - добавляем второй слушатель
					if(this->_crossOrigin && !this->_listeningB){
						// Если для нового origin поднят отдельный QUIC-сервер — запускаем его
						if(this->_serverB != nullptr)
							// Запускаем второй QUIC-сервер в общем цикле событий
							this->_serverB->start();
						// Иначе добавляем дополнительный слушатель тому же серверу
						else
							// Добавляем второй слушатель сервера для нового origin
							this->_server->addListener(event::family_t::IPV4, this->_type, this->_protocol, "127.0.0.1", this->_portB);
						// Помечаем второй слушатель добавленным
						this->_listeningB = true;
					}
					// Поднимаем клиента в том же потоке цикла
					this->_client->start();
				}
			}
			/**
			 * @brief Метод обработки открытия соединения клиентом
			 *
			 * @param sid идентификатор потока
			 *
			 */
			void clientOpen([[maybe_unused]] const uint64_t sid) noexcept {
				// Версия HTTP провайдера запроса
				const proto::http::version_t version = (
					(this->_version == proto::http::version_t::HTTP2) ?
					proto::http::version_t::HTTP2 :
					((this->_version == proto::http::version_t::HTTP3) ? proto::http::version_t::HTTP3 : proto::http::version_t::HTTP1_1)
				);
				// Адрес запроса
				const std::string uri = (
					(this->_method == proto::http::method_t::CONNECT) ?
					("http://" + this->fmtHost()) :
					(this->_absolute ? ("http://" + this->fmtHost() + "/echo?x=1") : std::string("/echo"))
				);
				// Заголовки запроса
				proto::http::headers_t headers(std::make_unique <proto::http::request_t> (version, this->_method, uri));
				// Дописываем заголовок адресата
				headers.emplace("Host", fmtHost(), proto::http::headers_t::mode_t::REPLACE);
				// Если задана отправка PING клиентом - отправляем проверку доступности
				if(this->_clientPing)
					// Отправляем PING соединения
					this->_client->ping(this->_token);
				// Если проверяется отказ ping на HTTP/1.1
				else if(this->_pingUnsupported)
					// Запоминаем результат вызова ping
					this->_result.pingResult = this->_client->ping(this->_token);
				// Если запрос отправляется фиксированным буфером
				if(this->_requestMode == 0){
					// Если запрос выполняется методом CONNECT - тело запроса не передаётся
					if(this->_method == proto::http::method_t::CONNECT)
						// Отправляем запрос без тела
						this->_rid = this->_client->send(headers, nullptr, 0);
					// Иначе отправляем запрос с телом
					else {
						// Сжатое тело запроса
						std::vector <uint8_t> compressed;
						// Отправляемое тело запроса
						const void * payload = this->_payload.data();
						// Размер отправляемого тела запроса
						size_t size = this->_payload.size();
						// Если включено сжатие тела запроса - сжимаем тело выбранным методом
						if(this->_requestGzip || (this->_requestMethod != compressor::method_t::NONE)){
							// Компрессор тела запроса
							compressor::Block block;
							// Метод сжатия тела запроса: обобщённый либо GZip по умолчанию
							const compressor::method_t method = ((this->_requestMethod != compressor::method_t::NONE) ? this->_requestMethod : compressor::method_t::GZIP);
							// Сжимаем тело запроса встроенным кодеком выбранного метода
							block.compress(this->_payload.data(), this->_payload.size(), method, compressed);
							// Переключаем отправляемое тело на сжатые данные
							payload = compressed.data();
							// Запоминаем размер сжатого тела запроса
							size = compressed.size();
							// Имя кодирования тела запроса: обобщённое либо gzip по умолчанию
							const std::string encoding = (!this->_requestEncoding.empty() ? this->_requestEncoding : std::string("gzip"));
							// Устанавливаем заголовок кодирования тела запроса
							headers.emplace("Content-Encoding", encoding, proto::http::headers_t::mode_t::REPLACE);
							// Устанавливаем длину сжатого тела запроса
							headers.emplace("Content-Length", std::to_string(size), proto::http::headers_t::mode_t::REPLACE);
						}
						// Отправляем запрос с телом
						this->_rid = this->_client->send(headers, payload, size);
					}
				// Если запрос отправляется потоково
				} else if(this->_requestMode == 1){
					// Отправляем заголовки запроса
					this->_rid = this->_client->sendHeaders(headers, false);
					// Отправляем первую часть тела запроса
					if(this->_rid > 0)
						// Отправляем первую часть тела
						this->_client->sendData(this->_rid, "Hel", 3, false);
					// Отправляем вторую часть тела запроса
					if(this->_rid > 0)
						// Отправляем вторую часть тела без завершения потока
						this->_client->sendData(this->_rid, "lo", 2, false);
					// Отправляем трейлеры запроса с завершением потока
					if(this->_rid > 0){
						// Трейлеры запроса
						proto::http::headers_t trailers;
						// Устанавливаем трейлер контрольной суммы запроса
						trailers.emplace("X-Checksum", "5d41402a", proto::http::headers_t::mode_t::REPLACE);
						// Отправляем трейлеры запроса с завершением
						this->_client->sendTrailers(this->_rid, trailers);
					}
				// Если запрос вытягивается источником
				} else {
					// Отправляем заголовки запроса
					this->_rid = this->_client->sendHeaders(headers, false);
					// Если заголовки отправлены
					if(this->_rid > 0){
						// Текст вытягиваемого тела запроса
						const std::string payload = this->_payload;
						// Позиция выданных данных источника
						auto offset = std::make_shared <size_t> (0);
						// Назначаем вытягивающий источник тела запроса
						this->_client->dataSource(this->_rid, [payload, offset](uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
							// Остаток невыданных данных тела
							const size_t left = (payload.size() - *offset);
							// Объём копируемых данных
							const size_t size = ((left < cap) ? left : cap);
							// Копируем данные тела в буфер
							if(size > 0)
								// Копируем октеты тела
								::memcpy(buffer, payload.data() + *offset, size);
							// Сдвигаем позицию выданных данных
							*offset += size;
							// Выставляем признак конца тела
							eof = (*offset >= payload.size());
							// Выводим количество выданных октетов
							return static_cast <int64_t> (size);
						});
					}
				}
			}
			/**
			 * @brief Метод формирования значения заголовка Host
			 *
			 * @return значение заголовка Host
			 *
			 */
			std::string fmtHost() const noexcept {
				// Формируем адрес локальной петли с портом сервера
				return "127.0.0.1:" + std::to_string(this->_port);
			}
			/**
			 * @brief Метод обработки полученного сервером запроса
			 *
			 * @param cid    идентификатор события соединения
			 * @param sid    идентификатор потока
			 * @param method метод запроса
			 * @param uri    разобранный адрес запроса
			 *
			 */
			void serverRequest([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const uint64_t sid, const proto::http::method_t method, const uri_t & uri) noexcept {
				// Если задана отправка PING сервером - отправляем проверку доступности
				if(this->_serverPing && !this->_serverPingSent){
					// Отправляем PING соединения
					this->_server->ping(cid, this->_token);
					// Больше PING не отправляем
					this->_serverPingSent = true;
				}
				// Запоминаем метод первого запроса
				if(this->_result.requests == 0)
					// Запоминаем метод запроса
					this->_result.method = method;
				// Запоминаем метод последнего запроса
				this->_result.finalMethod = method;
				// Запоминаем путь последнего запроса
				this->_result.finalPath = uri.print(uri_t::item_t::REQUEST);
				// Запоминаем разобранный адрес последнего запроса
				this->_result.uri = uri;
				// Запоминаем событие получения запроса
				this->_result.requested = true;
				// Увеличиваем количество полученных сервером запросов
				this->_result.requests++;
				// Очищаем накопитель тела очередного запроса
				this->_result.request.clear();
				// Проверяем путь первого запроса при отсутствии перенаправления
				if((this->_redirectCode == 0) && (this->_result.finalPath.compare(0, 5, "/echo") != 0))
					// Отмечаем неожиданный путь запроса
					this->_result.requested = false;
				// Если запрос пришёл после перенаправления - проверяем путь перехода
				if((this->_redirectCode != 0) && !this->_redirectLoop && (this->_result.requests > 1) && (this->_result.finalPath != "/final"))
					// Отмечаем неожиданный путь перехода
					this->_result.requested = false;
			}
			/**
			 * @brief Метод обработки принятого сервером тела запроса
			 *
			 * @param cid  идентификатор события соединения
			 * @param sid  идентификатор потока
			 * @param data буфер данных тела
			 * @param size размер буфера данных тела
			 * @param end  признак завершения тела
			 *
			 */
			void serverBody([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size, [[maybe_unused]] const bool end) noexcept {
				// Дописываем принятые данные тела запроса
				if((data != nullptr) && (size > 0))
					// Дописываем данные в накопитель
					this->_result.request.append(reinterpret_cast <const char *> (data), size);
			}
			/**
			 * @brief Метод обработки завершения запроса сервером
			 *
			 * @param cid идентификатор события соединения
			 * @param sid идентификатор потока
			 *
			 */
			void serverComplete(const event::id_t cid, const uint64_t sid) noexcept {
				// Заголовки ответа
				proto::http::headers_t headers;
				// Устанавливаем заголовок типа содержимого
				headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
				// Проверяем геттеры собранного запроса сервера
				const proto::http::headers_t * requestHeaders = this->_server->headers(cid, sid);
				// Тело собранного запроса сервера
				const vector <uint8_t> * requestBody = this->_server->body(cid, sid);
				// Провайдер собранного запроса сервера
				const proto::http::provider_t * requestProvider = this->_server->request(cid, sid);
				// Адрес собранного запроса сервера
				const uri_t requestURI = this->_server->requestURI(cid, sid);
				// Проверяем корректность геттеров сервера
				this->_result.serverGetters = (
					(requestHeaders != nullptr) && (requestBody != nullptr) && (requestProvider != nullptr) &&
					(requestProvider->direct == proto::http::direct_t::REQUEST) &&
					(requestURI.print(uri_t::item_t::REQUEST) == this->_result.finalPath) &&
					(std::string(requestBody->begin(), requestBody->end()) == this->_result.request)
				);
				// Если задано перенаправление запроса
				if((this->_redirectCode != 0) && (this->_redirectLoop || (this->_result.requests == 1))){
					// Устанавливаем адрес перенаправления
					headers.emplace("Location", (this->_redirectLocation.empty() ? (this->_redirectLoop ? "/echo" : "/final") : this->_redirectLocation), proto::http::headers_t::mode_t::REPLACE);
					// Отправляем ответ перенаправления
					this->_server->send(cid, sid, this->_redirectCode, "Redirect", headers);
				// Если ответ отправляется фиксированным буфером
				} else if(this->_responseMode == 0) {
					// Запоминаем тело последнего запроса
					this->_result.finalBody = this->_result.request;
					// Если задан принудительный заголовок кодирования - устанавливаем его
					if(!this->_forceEncoding.empty())
						// Устанавливаем заголовок кодирования ответа
						headers.emplace("Content-Encoding", this->_forceEncoding, proto::http::headers_t::mode_t::REPLACE);
					// Отправляем эхо тела запроса ответом сервера
					this->_server->send(cid, sid, 200, "OK", headers, this->_result.request.data(), this->_result.request.size());
				// Если ответ отправляется потоково с трейлерами
				} else if(this->_responseMode == 1) {
					// Версия HTTP провайдера ответа
					const proto::http::version_t version = (
						(this->_version == proto::http::version_t::HTTP2) ?
						proto::http::version_t::HTTP2 :
						((this->_version == proto::http::version_t::HTTP3) ? proto::http::version_t::HTTP3 : proto::http::version_t::HTTP1_1)
					);
					// Заголовки ответа с провайдером
					proto::http::headers_t response(std::make_unique <proto::http::response_t> (version, static_cast <uint16_t> (200), std::string("OK")));
					// Устанавливаем заголовок типа содержимого
					response.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
					// Отправляем заголовки ответа без завершения
					this->_server->sendHeaders(cid, sid, response, false);
					// Отправляем первую часть тела ответа
					this->_server->sendData(cid, sid, this->_result.request.data(), 3, false);
					// Отправляем вторую часть тела ответа
					this->_server->sendData(cid, sid, this->_result.request.data() + 3, this->_result.request.size() - 3, false);
					// Трейлеры ответа
					proto::http::headers_t trailers;
					// Устанавливаем трейлер контрольной суммы
					trailers.emplace("X-Checksum", "5d41402a", proto::http::headers_t::mode_t::REPLACE);
					// Отправляем трейлеры ответа с завершением
					this->_server->sendTrailers(cid, sid, trailers);
				// Если ответ вытягивается источником
				} else if(this->_responseMode == 2) {
					// Версия HTTP провайдера ответа
					const proto::http::version_t version = (
						(this->_version == proto::http::version_t::HTTP2) ?
						proto::http::version_t::HTTP2 :
						((this->_version == proto::http::version_t::HTTP3) ? proto::http::version_t::HTTP3 : proto::http::version_t::HTTP1_1)
					);
					// Заголовки ответа с провайдером
					proto::http::headers_t response(std::make_unique <proto::http::response_t> (version, static_cast <uint16_t> (200), std::string("OK")));
					// Устанавливаем заголовок типа содержимого
					response.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
					// Отправляем заголовки ответа без завершения
					this->_server->sendHeaders(cid, sid, response, false);
					// Текст вытягиваемого тела ответа
					const std::string payload = this->_result.request;
					// Позиция выданных данных источника
					auto offset = std::make_shared <size_t> (0);
					// Назначаем вытягивающий источник тела ответа
					this->_server->dataSource(cid, sid, [payload, offset](uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
						// Остаток невыданных данных тела
						const size_t left = (payload.size() - *offset);
						// Объём копируемых данных
						const size_t size = ((left < cap) ? left : cap);
						// Копируем данные тела в буфер
						if(size > 0)
							// Копируем октеты тела
							::memcpy(buffer, payload.data() + *offset, size);
						// Сдвигаем позицию выданных данных
						*offset += size;
						// Выставляем признак конца тела
						eof = (*offset >= payload.size());
						// Выводим количество выданных октетов
						return static_cast <int64_t> (size);
					});
				// Если ответ отправляется потоково сжатым GZip вручную
				} else if(this->_responseMode == 3) {
					// Версия HTTP провайдера ответа
					const proto::http::version_t version = (
						(this->_version == proto::http::version_t::HTTP2) ?
						proto::http::version_t::HTTP2 :
						((this->_version == proto::http::version_t::HTTP3) ? proto::http::version_t::HTTP3 : proto::http::version_t::HTTP1_1)
					);
					// Сжатое тело ответа
					std::vector <uint8_t> compressed;
					// Компрессор тела ответа
					compressor::Block block;
					// Сжимаем тело ответа встроенным кодеком GZip
					block.compress(this->_result.request.data(), this->_result.request.size(), compressor::method_t::GZIP, compressed);
					// Заголовки ответа с провайдером
					proto::http::headers_t response(std::make_unique <proto::http::response_t> (version, static_cast <uint16_t> (200), std::string("OK")));
					// Устанавливаем заголовок типа содержимого
					response.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
					// Устанавливаем заголовок кодирования тела
					response.emplace("Content-Encoding", "gzip", proto::http::headers_t::mode_t::REPLACE);
					// Отправляем заголовки ответа без завершения
					this->_server->sendHeaders(cid, sid, response, false);
					// Середина сжатого тела ответа
					const size_t half = (compressed.size() / 2);
					// Отправляем первую часть сжатого тела
					this->_server->sendData(cid, sid, compressed.data(), half, false);
					// Отправляем вторую часть сжатого тела с завершением
					this->_server->sendData(cid, sid, compressed.data() + half, (compressed.size() - half), true);
				// Если ответ отправляется потоково с автоматическим сжатием
				} else if(this->_responseMode == 4) {
					// Версия HTTP провайдера ответа
					const proto::http::version_t version = (
						(this->_version == proto::http::version_t::HTTP2) ?
						proto::http::version_t::HTTP2 :
						((this->_version == proto::http::version_t::HTTP3) ? proto::http::version_t::HTTP3 : proto::http::version_t::HTTP1_1)
					);
					// Заголовки ответа с провайдером
					proto::http::headers_t response(std::make_unique <proto::http::response_t> (version, static_cast <uint16_t> (200), std::string("OK")));
					// Устанавливаем заголовок типа содержимого
					response.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
					// Отправляем заголовки ответа без завершения
					this->_server->sendHeaders(cid, sid, response, false);
					// Середина тела ответа
					const size_t half = (this->_result.request.size() / 2);
					// Отправляем первую часть тела ответа без завершения
					this->_server->sendData(cid, sid, this->_result.request.data(), half, false);
					// Отправляем вторую часть тела ответа с завершением
					this->_server->sendData(cid, sid, this->_result.request.data() + half, (this->_result.request.size() - half), true);
				// Если ответ отправляется потоково сжатым обобщённым методом вручную
				} else if(this->_responseMode == 6) {
					// Версия HTTP провайдера ответа
					const proto::http::version_t version = (
						(this->_version == proto::http::version_t::HTTP2) ?
						proto::http::version_t::HTTP2 :
						((this->_version == proto::http::version_t::HTTP3) ? proto::http::version_t::HTTP3 : proto::http::version_t::HTTP1_1)
					);
					// Сжатое тело ответа
					std::vector <uint8_t> compressed;
					// Компрессор тела ответа
					compressor::Block block;
					// Сжимаем тело ответа встроенным кодеком обобщённого метода
					block.compress(this->_result.request.data(), this->_result.request.size(), this->_responseMethod, compressed);
					// Заголовки ответа с провайдером
					proto::http::headers_t response(std::make_unique <proto::http::response_t> (version, static_cast <uint16_t> (200), std::string("OK")));
					// Устанавливаем заголовок типа содержимого
					response.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
					// Устанавливаем заголовок кодирования тела обобщённым именем
					response.emplace("Content-Encoding", this->_responseEncoding, proto::http::headers_t::mode_t::REPLACE);
					// Отправляем заголовки ответа без завершения
					this->_server->sendHeaders(cid, sid, response, false);
					// Середина сжатого тела ответа
					const size_t half = (compressed.size() / 2);
					// Отправляем первую часть сжатого тела
					this->_server->sendData(cid, sid, compressed.data(), half, false);
					// Отправляем вторую часть сжатого тела с завершением
					this->_server->sendData(cid, sid, compressed.data() + half, (compressed.size() - half), true);
				// Иначе ответ отправляется потоково с двойным сжатием deflate + gzip
				} else {
					// Версия HTTP провайдера ответа
					const proto::http::version_t version = (
						(this->_version == proto::http::version_t::HTTP2) ?
						proto::http::version_t::HTTP2 :
						((this->_version == proto::http::version_t::HTTP3) ? proto::http::version_t::HTTP3 : proto::http::version_t::HTTP1_1)
					);
					// Тело после первого слоя сжатия Deflate
					std::vector <uint8_t> deflated;
					// Компрессор слоёв тела ответа
					compressor::Block block;
					// Сжимаем тело ответа встроенным кодеком Deflate
					block.compress(this->_result.request.data(), this->_result.request.size(), compressor::method_t::ZLIB, deflated);
					// Тело после второго слоя сжатия GZip
					std::vector <uint8_t> compressed;
					// Сжимаем тело ответа встроенным кодеком GZip
					block.compress(deflated.data(), deflated.size(), compressor::method_t::GZIP, compressed);
					// Заголовки ответа с провайдером
					proto::http::headers_t response(std::make_unique <proto::http::response_t> (version, static_cast <uint16_t> (200), std::string("OK")));
					// Устанавливаем заголовок типа содержимого
					response.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
					// Устанавливаем заголовок двух слоёв кодирования тела
					response.emplace("Content-Encoding", "deflate, gzip", proto::http::headers_t::mode_t::REPLACE);
					// Отправляем заголовки ответа без завершения
					this->_server->sendHeaders(cid, sid, response, false);
					// Середина сжатого тела ответа
					const size_t half = (compressed.size() / 2);
					// Отправляем первую часть сжатого тела
					this->_server->sendData(cid, sid, compressed.data(), half, false);
					// Отправляем вторую часть сжатого тела с завершением
					this->_server->sendData(cid, sid, compressed.data() + half, (compressed.size() - half), true);
				}
			}
			/**
			 * @brief Метод обработки строки ответа сервера клиентом
			 *
			 * @param rid     идентификатор запроса
			 * @param code    код состояния ответа
			 * @param message сообщение состояния ответа
			 *
			 */
			void clientResponse([[maybe_unused]] const uint64_t rid, const uint16_t code, [[maybe_unused]] const std::string & message) noexcept {
				// Запоминаем код состояния ответа
				this->_result.code = code;
			}
			/**
			 * @brief Метод обработки заголовков ответа сервера клиентом
			 *
			 * @param rid     идентификатор запроса
			 * @param headers заголовки ответа
			 *
			 */
			void clientHeaders([[maybe_unused]] const uint64_t rid, const proto::http::headers_t & headers) noexcept {
				// Отмечаем получение заголовков ответа
				this->_result.headersSeen = true;
				// Если заголовок кодирования тела задан
				if(headers.has("Content-Encoding"))
					// Запоминаем значение заголовка кодирования тела
					this->_result.encoding = headers.at("Content-Encoding");
			}
			/**
			 * @brief Метод обработки отдельного заголовка ответа сервера клиентом
			 *
			 * @param rid   идентификатор запроса
			 * @param name  имя заголовка
			 * @param value значение заголовка
			 *
			 */
			void clientHeader([[maybe_unused]] const uint64_t rid, [[maybe_unused]] const string_view name, [[maybe_unused]] const string_view value) noexcept {
				// Увеличиваем число полученных полевых заголовков ответа
				this->_result.clientHeaderFields++;
			}
			/**
			 * @brief Метод обработки отдельного трейлера ответа сервера клиентом
			 *
			 * @param rid   идентификатор запроса
			 * @param name  имя трейлера
			 * @param value значение трейлера
			 *
			 */
			void clientTrailer([[maybe_unused]] const uint64_t rid, [[maybe_unused]] const string_view name, [[maybe_unused]] const string_view value) noexcept {
				// Увеличиваем число полученных полевых трейлеров ответа
				this->_result.clientTrailerFields++;
			}
			/**
			 * @brief Метод обработки трейлеров ответа сервера клиентом
			 *
			 * @param rid      идентификатор запроса
			 * @param trailers трейлеры ответа
			 *
			 */
			void clientTrailers([[maybe_unused]] const uint64_t rid, const proto::http::headers_t & trailers) noexcept {
				// Отмечаем получение трейлеров ответа
				this->_result.trailersSeen = true;
				// Если трейлер контрольной суммы задан
				if(trailers.has("X-Checksum"))
					// Запоминаем значение трейлера
					this->_result.trailer = trailers.at("X-Checksum");
			}
			/**
			 * @brief Метод обработки фрагмента тела ответа сервера клиентом
			 *
			 * @param rid  идентификатор запроса
			 * @param data буфер данных тела
			 * @param size размер буфера данных тела
			 * @param end  признак завершения тела
			 *
			 */
			void clientBody([[maybe_unused]] const uint64_t rid, const uint8_t * data, const size_t size, [[maybe_unused]] const bool end) noexcept {
				// Увеличиваем количество принятых фрагментов тела
				this->_result.chunks++;
				// Дописываем принятые данные тела ответа
				if((data != nullptr) && (size > 0))
					// Дописываем данные в накопитель
					this->_result.body.append(reinterpret_cast <const char *> (data), size);
			}
			/**
			 * @brief Метод обработки завершения ответа сервера клиентом
			 *
			 * @param rid идентификатор запроса
			 *
			 */
			void clientPong(const uint64_t token) noexcept {
				// Отмечаем полученный ответ PONG
				this->_result.ponged = (token == this->_token);
				// Проверяем полноту выполнения прогона
				this->check();
			}
			/**
			 * @brief Метод обработки полученной сервером проверки доступности
			 *
			 * @param cid   идентификатор события соединения
			 * @param token токен проверки
			 *
			 */
			void serverPing([[maybe_unused]] const event::id_t cid, const uint64_t token) noexcept {
				// Отмечаем полученную сервером проверку доступности
				this->_result.pinged = (token == this->_token);
			}
			/**
			 * @brief Метод обработки полученного сервером ответа PONG
			 *
			 * @param cid   идентификатор события соединения
			 * @param token токен проверки
			 *
			 */
			void serverPong([[maybe_unused]] const event::id_t cid, const uint64_t token) noexcept {
				// Отмечаем полученный сервером ответ PONG
				this->_result.serverPonged = (token == this->_token);
				// Проверяем полноту выполнения прогона
				this->check();
			}
			/**
			 * @brief Метод обработки полученного сервером отпечатка TLS клиента
			 *
			 * @param id      идентификатор TLS
			 * @param eid     идентификатор события соединения
			 * @param profile профиль отпечатка приветствия клиента
			 *
			 */
			void serverFingerprint([[maybe_unused]] const tls::coder::id_t id, [[maybe_unused]] const event::id_t eid, const fingerprint::profile_t & profile) noexcept {
				// Отмечаем получение отпечатка TLS клиента
				this->_result.fingerprint = true;
				// Отпечатки приветствия клиента
				fingerprint::imprint_t prints;
				// Вычисляем отпечатки профиля приветствия клиента
				if(fingerprint::imprint(profile, prints))
					// Запоминаем отпечаток JA3
					this->_result.ja3 = prints.ja3;
				// Снимаем профиль отпечатка в двоичный снимок
				fingerprint::snapshot(profile, this->_result.snapshot);
			}
			/**
			 * @brief Метод обработки перенаправления клиентского фасада
			 *
			 * @param rid      идентификатор запроса
			 * @param code     код перенаправления
			 * @param location адрес перенаправления
			 *
			 */
			void clientRedirect([[maybe_unused]] const uint64_t rid, [[maybe_unused]] const uint32_t code, [[maybe_unused]] const std::string & location) noexcept {
				// Отмечаем полученное перенаправление
				this->_result.redirected = true;
			}
			/**
			 * @brief Метод обработки отдельного заголовка запроса сервером
			 *
			 * @param cid   идентификатор события соединения
			 * @param sid   идентификатор потока
			 * @param name  имя заголовка
			 * @param value значение заголовка
			 *
			 */
			void serverHeader([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const uint64_t sid, [[maybe_unused]] const string_view name, [[maybe_unused]] const string_view value) noexcept {
				// Увеличиваем число полученных сервером полевых заголовков запроса
				this->_result.serverHeaderFields++;
			}
			/**
			 * @brief Метод обработки отдельного трейлера запроса сервером
			 *
			 * @param cid   идентификатор события соединения
			 * @param sid   идентификатор потока
			 * @param name  имя трейлера
			 * @param value значение трейлера
			 *
			 */
			void serverTrailer([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const uint64_t sid, [[maybe_unused]] const string_view name, [[maybe_unused]] const string_view value) noexcept {
				// Увеличиваем число полученных сервером полевых трейлеров запроса
				this->_result.serverTrailerFields++;
			}
			/**
			 * @brief Метод обработки завершения ответа сервера клиентом
			 *
			 * @param rid идентификатор запроса
			 *
			 */
			void check() noexcept {
				// Признак завершения прогона
				bool complete = this->_result.answered;
				// Если исполняется проверка доступности PING
				if(this->_clientPing || this->_serverPing){
					// Учитываем полученный ответ PONG клиентом
					complete = complete && this->_result.ponged;
					// Учитываем полученный ответ PONG сервером
					complete = complete && this->_result.serverPonged;
				}
				// Если прогон завершён - останавливаем стороны
				if(complete){
					// Останавливаем клиента
					this->_client->stop();
					// Будим цикл событий сервера
					this->_server->stop();
				}
			}
			/**
			 * @brief Метод обработки завершения ответа сервера клиентом
			 *
			 * @param rid идентификатор запроса
			 *
			 */
			void clientComplete(const uint64_t rid) noexcept {
				// Проверяем геттеры собранного ответа клиента
				const proto::http::headers_t * responseHeaders = this->_client->headers(rid);
				// Тело собранного ответа клиента
				const vector <uint8_t> * responseBody = this->_client->body(rid);
				// Провайдер собранного ответа клиента
				const proto::http::provider_t * responseProvider = this->_client->response(rid);
				// Адрес запроса клиента
				const uri_t requestURI = this->_client->requestURI(rid);
				// Запоминаем разобранный адрес запроса клиента
				this->_result.clientURI = requestURI;
				// Проверяем корректность геттеров клиента
				this->_result.getters = (
					(responseHeaders != nullptr) && (responseBody != nullptr) && (responseProvider != nullptr) &&
					(responseProvider->direct == proto::http::direct_t::RESPONSE) &&
					((this->_method == proto::http::method_t::CONNECT) || (requestURI.print(uri_t::item_t::REQUEST).compare(0, 5, "/echo") == 0)) &&
					(std::string(responseBody->begin(), responseBody->end()) == this->_result.body)
				);
				// Отмечаем получение полного ответа сервера
				this->_result.answered = true;
				// Проверяем полноту выполнения прогона
				this->check();
			}
			/**
			 * @brief Метод обработки отказа клиентского фасада
			 *
			 * @param code код статуса ответа сервера
			 *
			 */
			void clientError([[maybe_unused]] const uint16_t code) noexcept {
				// Отмечаем получение клиентским фасадом события ошибки
				this->_result.errorSeen = true;
				// Отмечаем отказ клиентского фасада событием ошибки
				this->_result.decodeFailed = true;
				// Запоминаем код ошибки клиентского фасада
				this->_result.errorCode = code;
				// Останавливаем клиента
				this->_client->stop();
				// Останавливаем сервер
				this->_server->stop();
			}
			/**
			 * @brief Метод обработки изменения статуса второго сервера QUIC
			 *
			 * @param status статус состояния
			 *
			 */
			void serverBStatus(const event::status_t status) noexcept {
				// Если второй сервер запущен - начинаем прослушивание
				if(status == event::status_t::LAUNCHED)
					// Начинаем прослушивание подключений второго сервера
					this->_serverB->listen(100);
			}
			/**
			 * @brief Метод обработки полученного вторым сервером запроса
			 *
			 * @param cid    идентификатор события соединения
			 * @param sid    идентификатор потока
			 * @param method метод запроса
			 * @param uri    разобранный адрес запроса
			 *
			 */
			void serverBRequest([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const uint64_t sid, const proto::http::method_t method, const uri_t & uri) noexcept {
				// Запоминаем метод первого запроса
				if(this->_result.requests == 0)
					// Запоминаем метод запроса
					this->_result.method = method;
				// Запоминаем метод последнего запроса
				this->_result.finalMethod = method;
				// Запоминаем путь последнего запроса
				this->_result.finalPath = uri.print(uri_t::item_t::REQUEST);
				// Запоминаем разобранный адрес последнего запроса
				this->_result.uri = uri;
				// Запоминаем событие получения запроса
				this->_result.requested = true;
				// Увеличиваем количество полученных сервером запросов
				this->_result.requests++;
				// Очищаем накопитель тела очередного запроса
				this->_result.request.clear();
			}
			/**
			 * @brief Метод обработки принятого вторым сервером тела запроса
			 *
			 * @param cid  идентификатор события соединения
			 * @param sid  идентификатор потока
			 * @param data буфер данных тела
			 * @param size размер буфера данных тела
			 * @param end  признак завершения тела
			 *
			 */
			void serverBBody([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size, [[maybe_unused]] const bool end) noexcept {
				// Дописываем принятые данные тела запроса
				if((data != nullptr) && (size > 0))
					// Дописываем данные в накопитель
					this->_result.request.append(reinterpret_cast <const char *> (data), size);
			}
			/**
			 * @brief Метод обработки завершения запроса вторым сервером
			 *
			 * @param cid идентификатор события соединения
			 * @param sid идентификатор потока
			 *
			 */
			void serverBComplete(const event::id_t cid, const uint64_t sid) noexcept {
				// Заголовки ответа
				proto::http::headers_t headers;
				// Устанавливаем заголовок типа содержимого
				headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
				// Отправляем эхо тела запроса ответом второго сервера
				this->_serverB->send(cid, sid, 200, "OK", headers, this->_result.request.data(), this->_result.request.size());
			}
		private:
			/**
			 * @brief Метод обработки триггера сторожевого таймаута
			 *
			 * @param eid  идентификатор события уведомителя
			 * @param size размер принятого сигнала
			 *
			 */
			void watchdog([[maybe_unused]] const event::id_t eid, [[maybe_unused]] const size_t size) noexcept {
				// Помечаем прерывание прогона сторожевым таймаутом
				this->_result.timedOut = true;
				// Останавливаем клиента
				this->_client->stop();
				// Будим цикл событий сервера
				this->_server->stop();
			}
		public:
			/**
			 * @brief Метод выполнения прогона
			 *
			 * @param timeout сторожевой таймаут в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t execute(const uint32_t timeout) noexcept {
				// Выбираем свободный порт прослушивания
				this->_port = pickTestPort(24400);
				// Запоминаем порт сервера в итогах прогона
				this->_result.port = this->_port;
				// Протокол транспорта прогона
				const event::protocol_t protocol = ((this->_protocol == event::protocol_t::NONE) ? ((this->_version == proto::http::version_t::HTTP3) ? event::protocol_t::QUIC : event::protocol_t::TCP) : this->_protocol);
				// Тип сокета транспорта прогона
				const event::type_t type = ((this->_type == event::type_t::NONE) ? ((protocol == event::protocol_t::QUIC) ? event::type_t::DATAGRAM : event::type_t::STREAM) : this->_type);
				// Запоминаем разрешённые транспортные параметры прогона
				this->_protocol = protocol;
				// Запоминаем разрешённый тип сокета транспорта прогона
				this->_type = type;
				// Если заданы контексты безопасности TLS — фасады создаются на них
				if((this->_cts > 0) && (this->_ctl > 0)){
					// Создаём серверный фасад на серверном контексте безопасности
					this->_server = std::make_unique <server::web_t> (this->_cts);
					// Создаём клиентский фасад на транспортном контексте безопасности
					this->_client = std::make_unique <client::web_t> (tls::coder::io::transport(this->_ctl));
					// Создаём событие сервера потокового транспорта TCP
					this->_server->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Если транспорт QUIC — фасады создаются на контекстах безопасности TLS
				} else if(protocol == event::protocol_t::QUIC){
					// Создаём серверный фасад на серверном контексте безопасности
					this->_server = std::make_unique <server::web_t> (this->_security->context(awh::proto::quic::endpoint_t::SERVER));
					// Создаём клиентский фасад на клиентском контексте безопасности
					this->_client = std::make_unique <client::web_t> (awh::tls::coder::io::transport(this->_security->context(awh::proto::quic::endpoint_t::CLIENT)));
					// Устанавливаем транспортные параметры соединений QUIC серверу
					this->_server->params(this->makeParams());
					// Устанавливаем транспортные параметры соединения QUIC клиенту
					this->_client->params(this->makeParams());
					// Создаём событие сервера транспорта QUIC
					this->_server->init(event::family_t::IPV4, type, protocol);
				// Иначе фасады создаются поверх выбранного транспорта
				} else {
					// Создаём серверный фасад WEB
					this->_server = std::make_unique <server::web_t> ();
					// Создаём клиентский фасад WEB
					this->_client = std::make_unique <client::web_t> ();
					// Создаём событие сервера транспорта прогона
					this->_server->init(event::family_t::IPV4, type, protocol);
				}
				// Устанавливаем хост сервера на локальной петле
				this->_server->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания сервера
				this->_server->setPort(this->_port);
				// Если проверяется перенаправление на другой origin - поднимаем второй слушатель
				if(this->_crossOrigin){
					// Выбираем свободный порт второго слушателя
					this->_portB = pickTestPort(25400);
					/**
					 * Если порт совпал с основным - выбираем другой
					 */
					while(this->_portB == this->_port)
						// Выбираем следующий свободный порт
						this->_portB = pickTestPort(static_cast <uint16_t> (this->_portB + 1));
					// Формируем адрес перенаправления на второй слушатель
					this->_redirectLocation = ("http://127.0.0.1:" + std::to_string(this->_portB) + "/final");
					// Для QUIC создаём отдельный второй серверный фасад, если второй слушатель не размещается на том же сервере
					if((protocol == event::protocol_t::QUIC) && (this->_security != nullptr) && !this->_sameListenerB){
						// Создаём второй серверный фасад на серверном контексте безопасности
						this->_serverB = std::make_unique <server::web_t> (this->_security->context(awh::proto::quic::endpoint_t::SERVER));
						// Устанавливаем транспортные параметры соединений QUIC второму серверу
						this->_serverB->params(this->makeParams());
						// Создаём событие второго сервера транспорта QUIC
						this->_serverB->init(event::family_t::IPV4, type, protocol);
						// Устанавливаем хост второго сервера на локальной петле
						this->_serverB->setHost("127.0.0.1");
						// Устанавливаем порт второго сервера
						this->_serverB->setPort(this->_portB);
						// Устанавливаем версию HTTP второго сервера
						this->_serverB->version(this->_version);
						// Регистрируем коллбэк изменения статуса второго сервера
						this->_serverB->on <void (const event::status_t)> ("status", &WebFacadeHarness::serverBStatus, this, _1);
						// Регистрируем коллбэк получения запроса вторым сервером
						this->_serverB->on <void (const event::id_t, const uint64_t, const proto::http::method_t, const uri_t &)> ("request", &WebFacadeHarness::serverBRequest, this, _1, _2, _3, _4);
						// Регистрируем коллбэк принятого вторым сервером тела запроса
						this->_serverB->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &WebFacadeHarness::serverBBody, this, _1, _2, _3, _4, _5);
						// Регистрируем коллбэк завершения запроса вторым сервером
						this->_serverB->on <void (const event::id_t, const uint64_t)> ("complete", &WebFacadeHarness::serverBComplete, this, _1, _2);
					}
				}
				// Устанавливаем версию HTTP серверного фасада
				this->_server->version(this->_version);
				// Включаем мультипротокольный режим сервера при необходимости
				if(this->_multi)
					// Включаем мультипротокольный режим
					this->_server->multi(true);
				// Устанавливаем встроенные кодеки компрессии серверу
				this->_server->compressors(this->_compressors);
				/**
				 * Устанавливаем произвольные кодеки компрессии серверу
				 */
				for(const std::string & encoding : this->_codecs)
					// Регистрируем произвольный кодек обработки переворота октетов
					this->_server->codec(encoding, [encoding](const std::string_view, const void * buffer, const size_t size, vector <uint8_t> & result) noexcept -> bool {
						// Копируем октеты в обратном порядке
						result.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
						// Разворачиваем порядок октетов тела
						std::reverse(result.begin(), result.end());
						// Выводим успешный результат
						return true;
					}, [encoding](const std::string_view, const void * buffer, const size_t size, vector <uint8_t> & result) noexcept -> bool {
						// Копируем октеты в обратном порядке
						result.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
						// Разворачиваем порядок октетов тела
						std::reverse(result.begin(), result.end());
						// Выводим успешный результат
						return true;
					});
				// Устанавливаем схему HTTP-авторизации серверного фасада
				this->_server->scheme(this->_scheme, this->_hash);
				// Устанавливаем название сервера вызова Digest-авторизации
				this->_server->realm("web.local");
				// Регистрируем проверку пары логин/пароль BASIC тестового окружения
				this->_server->callbackCheckUser([](const std::string & user, const std::string & pass) noexcept -> bool { return ((user == "login") && (pass == "secret")); });
				// Регистрируем извлечение пароля DIGEST тестового окружения
				this->_server->callbackExtractPass([](const std::string & user) noexcept -> std::string { return (user == "login" ? std::string("secret") : std::string("")); });
				// Регистрируем проверку токена BEARER тестового окружения
				this->_server->callbackCheckToken([](const std::string & token) noexcept -> bool { return (token == "token"); });
				// Регистрируем извлечение ключа HMAC тестового окружения
				this->_server->callbackExtractKey([](const std::string & keyId) noexcept -> std::string { return (keyId == "test-key" ? std::string("shared-secret-key") : std::string("")); });
				// Регистрируем коллбэк изменения статуса сервера
				this->_server->on <void (const event::status_t)> ("status", &WebFacadeHarness::serverStatus, this, _1);
				// Регистрируем коллбэк получения запроса сервером
				this->_server->on <void (const event::id_t, const uint64_t, const proto::http::method_t, const uri_t &)> ("request", &WebFacadeHarness::serverRequest, this, _1, _2, _3, _4);
				// Регистрируем коллбэк отдельного заголовка запроса сервером
				this->_server->on <void (const event::id_t, const uint64_t, const string_view, const string_view)> ("header", &WebFacadeHarness::serverHeader, this, _1, _2, _3, _4);
				// Регистрируем коллбэк отдельного трейлера запроса сервером
				this->_server->on <void (const event::id_t, const uint64_t, const string_view, const string_view)> ("trailer", &WebFacadeHarness::serverTrailer, this, _1, _2, _3, _4);
				// Регистрируем коллбэк принятого сервером тела запроса
				this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &WebFacadeHarness::serverBody, this, _1, _2, _3, _4, _5);
				// Регистрируем коллбэк завершения запроса сервером
				this->_server->on <void (const event::id_t, const uint64_t)> ("complete", &WebFacadeHarness::serverComplete, this, _1, _2);
				// Создаём событие клиента транспорта прогона
				this->_client->init(event::family_t::IPV4, type, protocol);
				// Устанавливаем опции клиента для неблокирующего обмена в одном потоке цикла
				this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес сервера на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт сервера
				this->_client->setTargetPort(this->_port);
				// Устанавливаем версию HTTP клиентского фасада
				this->_client->version(this->_version);
				// Если задан шаблон браузерного отпечатка - налагаем его на клиента
				if(this->_browserFid > 0)
					// Налагаем браузерный отпечаток TLS на клиента
					this->_client->browser(this->_browserFid);
				// Устанавливаем предел перенаправлений клиентского фасада при необходимости
				if(this->_redirectLimit != 15)
					// Устанавливаем предел перенаправлений клиента
					this->_client->redirects(this->_redirectLimit);
				// Устанавливаем встроенные кодеки компрессии клиенту
				this->_client->compressors(this->_compressors);
				/**
				 * Устанавливаем произвольные кодеки компрессии клиенту
				 */
				for(const std::string & encoding : this->_codecs)
					// Регистрируем произвольный кодек обработки переворота октетов
					this->_client->codec(encoding, [encoding](const std::string_view, const void * buffer, const size_t size, vector <uint8_t> & result) noexcept -> bool {
						// Копируем октеты в обратном порядке
						result.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
						// Разворачиваем порядок октетов тела
						std::reverse(result.begin(), result.end());
						// Выводим успешный результат
						return true;
					}, [this, encoding](const std::string_view, const void * buffer, const size_t size, vector <uint8_t> & result) noexcept -> bool {
						/**
						 * При заданном отказе декодера сообщаем отказ разбора тела
						 */
						if(this->_codecRefuse)
							// Выводим отказ декодирования тела
							return false;
						// Копируем октеты в обратном порядке
						result.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
						// Разворачиваем порядок октетов тела
						std::reverse(result.begin(), result.end());
						// Выводим успешный результат
						return true;
					});
				// Устанавливаем схему HTTP-авторизации клиентского фасада
				this->_client->scheme(this->_scheme, this->_hash);
				// Устанавливаем логин пользователя авторизации
				this->_client->user("login");
				// Устанавливаем пароль пользователя авторизации
				this->_client->pass("secret");
				// Устанавливаем токен доступа авторизации
				this->_client->token("token");
				// Устанавливаем секретный ключ подписи HMAC
				this->_client->key("shared-secret-key");
				// Устанавливаем идентификатор ключа подписи HMAC
				this->_client->keyId("test-key");
				// Устанавливаем метку подписи HMAC
				this->_client->label("sig1");
				// Регистрируем коллбэк открытия соединения клиентом
				this->_client->on <void (const uint64_t)> ("open", &WebFacadeHarness::clientOpen, this, _1);
				// Регистрируем коллбэк строки ответа сервера
				this->_client->on <void (const uint64_t, const uint16_t, const std::string &)> ("response", &WebFacadeHarness::clientResponse, this, _1, _2, _3);
				// Регистрируем коллбэк тела ответа сервера
				this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &WebFacadeHarness::clientBody, this, _1, _2, _3, _4);
				// Регистрируем коллбэк завершения ответа сервера
				this->_client->on <void (const uint64_t)> ("complete", &WebFacadeHarness::clientComplete, this, _1);
				// Регистрируем коллбэк перенаправления клиентского фасада
				this->_client->on <void (const uint64_t, const uint32_t, const std::string &)> ("redirect", &WebFacadeHarness::clientRedirect, this, _1, _2, _3);
				// Регистрируем коллбэк заголовков ответа сервера
				this->_client->on <void (const uint64_t, const proto::http::headers_t &)> ("headers", &WebFacadeHarness::clientHeaders, this, _1, _2);
				// Регистрируем коллбэк отдельного заголовка ответа сервера
				this->_client->on <void (const uint64_t, const string_view, const string_view)> ("header", &WebFacadeHarness::clientHeader, this, _1, _2, _3);
				// Регистрируем коллбэк трейлеров ответа сервера
				this->_client->on <void (const uint64_t, const proto::http::headers_t &)> ("trailers", &WebFacadeHarness::clientTrailers, this, _1, _2);
				// Регистрируем коллбэк отдельного трейлера ответа сервера
				this->_client->on <void (const uint64_t, const string_view, const string_view)> ("trailer", &WebFacadeHarness::clientTrailer, this, _1, _2, _3);
				// Регистрируем коллбэк ответа на проверку доступности клиентского фасада
				this->_client->on <void (const uint64_t)> ("pong", &WebFacadeHarness::clientPong, this, _1);
				// Регистрируем коллбэк проверки доступности серверного фасада
				this->_server->on <void (const event::id_t, const uint64_t)> ("ping", &WebFacadeHarness::serverPing, this, _1, _2);
				// Регистрируем коллбэк ответа на проверку доступности серверного фасада
				this->_server->on <void (const event::id_t, const uint64_t)> ("pong", &WebFacadeHarness::serverPong, this, _1, _2);
				// Регистрируем коллбэк полученного сервером отпечатка TLS клиента
				this->_server->on <void (const tls::coder::id_t, const event::id_t, const fingerprint::profile_t &)> ("fingerprint_tls", &WebFacadeHarness::serverFingerprint, this, _1, _2, _3);
				// Регистрируем коллбэк отказа клиентского фасада
				this->_client->on <void (const uint16_t)> ("error", &WebFacadeHarness::clientError, this, _1);
				// Создаём событие уведомителя сторожевого таймаута
				this->_watchdog = this->_notifier.create();
				// Регистрируем отклик триггера уведомителя
				this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &WebFacadeHarness::watchdog, this, _1, _2);
				// Обещание завершения работы фонового потока цикла событий
				std::promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				std::future <void> waiter = finished.get_future();
				// Запускаем сервер-лаунчер в фоновом потоке
				std::thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий сервера
					this->_server->start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
					// Октет сигнала сторожевого таймаута
					const uint8_t signal = 1;
					// Передаём остановку в поток цикла через уведомитель
					this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
					// Ожидаем завершения фонового потока
					waiter.wait_for(std::chrono::seconds(5));
				}
				// Дожидаемся завершения фонового потока
				if(worker.joinable())
					// Соединяем фоновый поток
					worker.join();
				// Выводим итоги прогона
				return this->_result;
			}
		public:
			/**
			 * @brief Метод установки шаблона браузерного отпечатка клиента
			 *
			 * @param fid идентификатор шаблона отпечатка
			 *
			 */
			void browser(const uint8_t fid) noexcept {
				// Запоминаем идентификатор шаблона отпечатка клиента
				this->_browserFid = fid;
			}
			/**
			 * @brief Метод установки режимов отправки запроса и ответа
			 *
			 * @param request  режим отправки запроса клиентом
			 * @param response режим отправки ответа сервером
			 *
			 */
			void modes(const uint8_t request, const uint8_t response) noexcept {
				// Запоминаем режим отправки запроса
				this->_requestMode = request;
				// Запоминаем режим отправки ответа
				this->_responseMode = response;
			}
			/**
			 * @brief Метод установки встроенных кодеков компрессии обеих сторон
			 *
			 * @param compressors список методов компрессии
			 *
			 */
			void compressors(const vector <compressor::method_t> & compressors) noexcept {
				// Запоминаем встроенные кодеки компрессии
				this->_compressors = compressors;
			}
			/**
			 * @brief Метод включения проверки доступности PING сторонами прогона
			 *
			 * @param client признак отправки PING клиентом
			 * @param server признак отправки PING сервером
			 *
			 */
			void ping(const bool client, const bool server) noexcept {
				// Запоминаем признак отправки PING клиентом
				this->_clientPing = client;
				// Запоминаем признак отправки PING сервером
				this->_serverPing = server;
			}
			/**
			 * @brief Метод установки произвольного кодека компрессии обеих сторон
			 *
			 * @param encoding имя кодирования
			 *
			 */
			void codec(const std::string_view encoding) noexcept {
				// Запоминаем имя произвольного кодирования
				this->_codecs.push_back(std::string(encoding));
			}
			/**
			 * @brief Метод установки режима перенаправления сервера
			 *
			 * @param code код перенаправления
			 *
			 */
			void redirect(const uint16_t code, const bool loop = false) noexcept {
				// Запоминаем код перенаправления сервера
				this->_redirectCode = code;
				// Запоминаем признак цикла перенаправлений
				this->_redirectLoop = loop;
			}
			/**
			 * @brief Метод установки предела перенаправлений клиента
			 *
			 * @param limit предел перенаправлений
			 *
			 */
			void limit(const uint8_t limit) noexcept {
				// Запоминаем предел перенаправлений клиента
				this->_redirectLimit = limit;
			}
			/**
			 * @brief Метод установки явного адреса перенаправления сервера
			 *
			 * @param location адрес перенаправления
			 *
			 */
			void redirectLocation(const std::string_view location) noexcept {
				// Запоминаем явный адрес перенаправления
				this->_redirectLocation = std::string(location);
			}
			/**
			 * @brief Метод включения перенаправления на другой origin с вторым слушателем
			 *
			 * @param code код перенаправления
			 *
			 */
			void crossOrigin(const uint16_t code = 302) noexcept {
				// Включаем режим перенаправления на другой origin
				this->_crossOrigin = true;
				// Запоминаем код перенаправления сервера
				this->_redirectCode = code;
			}
			/**
			 * @brief Метод размещения второго слушателя QUIC на том же фасаде сервера
			 *
			 * @note Без этого признака второй origin QUIC поднимается отдельным серверным
			 *       фасадом; с ним оба слушателя живут на одном сервере (проверка нескольких
			 *       слушателей unit::QuicServer)
			 *
			 */
			void sameServerListener() noexcept {
				// Включаем размещение второго слушателя на том же сервере
				this->_sameListenerB = true;
			}
			/**
			 * @brief Метод установки размера тела запроса и ответа
			 *
			 * @param size размер тела в октетах
			 *
			 */
			void payload(const size_t size) noexcept {
				// Формируем тело заданного размера
				this->_payload.assign(size, 'A');
			}
			/**
			 * @brief Метод включения сжатия тела запроса встроенным кодеком GZip
			 *
			 */
			void requestGzip() noexcept {
				// Включаем сжатие тела запроса GZip
				this->_requestGzip = true;
			}
			/**
			 * @brief Метод включения сжатия тела запроса обобщённым встроенным кодеком
			 *
			 * @param method   метод сжатия тела запроса
			 * @param encoding имя кодирования тела запроса
			 *
			 */
			void requestCompressed(const compressor::method_t method, const std::string_view encoding) noexcept {
				// Запоминаем метод сжатия тела запроса
				this->_requestMethod = method;
				// Запоминаем имя кодирования тела запроса
				this->_requestEncoding.assign(encoding.data(), encoding.size());
			}
			/**
			 * @brief Метод включения мультипротокольного режима сервера
			 *
			 */
			void multi() noexcept {
				// Включаем мультипротокольный режим сервера
				this->_multi = true;
			}
			/**
			 * @brief Метод включения абсолютного адреса запроса
			 *
			 */
			void absolute() noexcept {
				// Включаем абсолютный адрес запроса
				this->_absolute = true;
			}
			/**
			 * @brief Метод включения отказа произвольного декодера клиента
			 *
			 */
			void codecRefuse() noexcept {
				// Включаем признак отказа декодирования тела клиентом
				this->_codecRefuse = true;
			}
			/**
			 * @brief Метод установки принудительного заголовка кодирования ответа
			 *
			 * @param encoding имя кодирования
			 *
			 */
			void forceEncoding(const std::string_view encoding) noexcept {
				// Запоминаем принудительный заголовок кодирования ответа
				this->_forceEncoding = std::string(encoding);
			}
			/**
			 * @brief Метод включения ручного сжатия тела ответа обобщённым встроенным кодеком
			 *
			 * @param method   метод сжатия тела ответа
			 * @param encoding имя кодирования тела ответа
			 *
			 */
			void responseCompressed(const compressor::method_t method, const std::string_view encoding) noexcept {
				// Запоминаем метод сжатия тела ответа
				this->_responseMethod = method;
				// Запоминаем имя кодирования тела ответа
				this->_responseEncoding.assign(encoding.data(), encoding.size());
				// Переключаем ответ в обобщённый ручной режим
				this->_responseMode = 6;
			}
			/**
			 * @brief Метод установки транспорта прогона
			 *
			 * @param type     тип сокета транспорта
			 * @param protocol протокол транспорта
			 *
			 */
			void transport(const event::type_t type, const event::protocol_t protocol) noexcept {
				// Запоминаем тип сокета транспорта прогона
				this->_type = type;
				// Запоминаем протокол транспорта прогона
				this->_protocol = protocol;
			}
			/**
			 * @brief Метод установки метода запроса клиента прогона
			 *
			 * @param method метод HTTP-запроса
			 *
			 */
			void method(const proto::http::method_t method) noexcept {
				// Запоминаем метод запроса клиента прогона
				this->_method = method;
			}
			/**
			 * @brief Метод проверки отказа ping на HTTP/1.1
			 *
			 */
			void pingUnsupported() noexcept {
				// Включаем проверку отказа ping на HTTP/1.1
				this->_pingUnsupported = true;
			}
		private:
			/**
			 * @brief Метод формирования транспортных параметров QUIC
			 *
			 * @return транспортные параметры соединения
			 *
			 */
			awh::proto::quic::params::params_t makeParams() const noexcept {
				// Локальные транспортные параметры соединения
				awh::proto::quic::params::params_t params;
				// Устанавливаем таймаут простоя соединения
				params.maxIdleTimeout = 30000;
				// Устанавливаем лимит данных соединения
				params.initialMaxData = 1048576;
				// Устанавливаем лимит данных локальных двунаправленных потоков
				params.initialMaxStreamDataBidiLocal = 262144;
				// Устанавливаем лимит данных удалённых двунаправленных потоков
				params.initialMaxStreamDataBidiRemote = 262144;
				// Устанавливаем лимит данных однонаправленных потоков
				params.initialMaxStreamDataUni = 262144;
				// Устанавливаем лимит числа двунаправленных потоков
				params.initialMaxStreamsBidi = 100;
				// Устанавливаем лимит числа однонаправленных потоков
				params.initialMaxStreamsUni = 100;
				// Устанавливаем предельный размер датаграммы приложения
				params.maxDatagramFrameSize = 1200;
				// Выводим сформированные параметры
				return params;
			}
		public:

			/**
			 * @brief Конструктор класса "WebFacadeHarness"
			 *
			 */
			explicit WebFacadeHarness(const proto::http::version_t version = proto::http::version_t::HTTP1_1, QuicSecurity * security = nullptr, const proto::http::auth_t::type_t scheme = proto::http::auth_t::type_t::NONE, const proto::http::auth_t::hash_t hash = proto::http::auth_t::hash_t::SHA256, const tls::coder::id_t cts = 0, const tls::coder::id_t ctl = 0) noexcept : _notifier(), _watchdog(0), _server(), _client(), _port(0), _result(), _version(version), _type(event::type_t::NONE), _protocol(event::protocol_t::NONE), _method(proto::http::method_t::POST), _security(security), _requestMode(0), _responseMode(0), _rid(0), _clientPing(false), _serverPing(false), _serverPingSent(false), _pingUnsupported(false), _token(42), _redirectCode(0), _redirectLoop(false), _redirectLocation(), _portB(0), _crossOrigin(false), _listeningB(false), _sameListenerB(false), _payload("Hello"), _multi(false), _absolute(false), _requestGzip(false), _requestMethod(compressor::method_t::NONE), _requestEncoding(), _forceEncoding(), _responseMethod(compressor::method_t::NONE), _responseEncoding(), _redirectLimit(15), _compressors(), _codecs(), _codecRefuse(false), _scheme(scheme), _hash(hash), _cts(cts), _ctl(ctl), _browserFid(0) {}
	};
}

/**
 * @brief Класс фикстуры интеграционных тестов фасадов WEB
 *
 */
class WebFacadeTest : public testing::Test {};

/**
 * @brief Метод проверки сквозного обмена WEB поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, EchoOverHttp1){
	// Создаём интеграционное окружение фасадов WEB
	WebFacadeHarness harness;
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер получил корректный запрос
	ASSERT_TRUE(result.requested);
	// Проверяем метод запроса
	ASSERT_EQ(result.method, proto::http::method_t::POST);
	// Проверяем что сервер принял тело запроса
	ASSERT_EQ(result.request, "Hello");
	// Проверяем что клиент получил ответ сервера
	ASSERT_TRUE(result.answered);
	// Проверяем код состояния ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем что отдельные коллбэки заголовков сработали на обеих сторонах
	ASSERT_GT(result.clientHeaderFields, static_cast <size_t> (0));
	// Проверяем что отдельные коллбэки заголовков запроса сработали на сервере
	ASSERT_GT(result.serverHeaderFields, static_cast <size_t> (0));
}

/**
 * @brief Метод проверки сквозного обмена WEB поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, EchoOverHttp2){
	// Создаём интеграционное окружение фасадов WEB поверх HTTP/2
	WebFacadeHarness harness(proto::http::version_t::HTTP2);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер получил корректный запрос
	ASSERT_TRUE(result.requested);
	// Проверяем метод запроса
	ASSERT_EQ(result.method, proto::http::method_t::POST);
	// Проверяем что сервер принял тело запроса
	ASSERT_EQ(result.request, "Hello");
	// Проверяем что клиент получил ответ сервера
	ASSERT_TRUE(result.answered);
	// Проверяем код состояния ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Класс фикстуры интеграционных тестов фасадов WEB поверх HTTP/3
 *
 */
class WebH3Fixture : public QuicFixture {};

/**
 * @brief Метод проверки сквозного обмена WEB поверх HTTP/3
 *
 */
TEST_F(WebH3Fixture, EchoOverHttp3){
	// Создаём интеграционное окружение фасадов WEB поверх HTTP/3
	WebFacadeHarness harness(proto::http::version_t::HTTP3, this->_security.get());
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер получил корректный запрос
	ASSERT_TRUE(result.requested);
	// Проверяем метод запроса
	ASSERT_EQ(result.method, proto::http::method_t::POST);
	// Проверяем что сервер принял тело запроса
	ASSERT_EQ(result.request, "Hello");
	// Проверяем что клиент получил ответ сервера
	ASSERT_TRUE(result.answered);
	// Проверяем код состояния ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки BASIC-авторизации WEB поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, AuthBasic){
	// Создаём интеграционное окружение с BASIC-авторизацией
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1, nullptr, proto::http::auth_t::type_t::BASIC);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки BEARER-авторизации WEB поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, AuthBearer){
	// Создаём интеграционное окружение с BEARER-авторизацией
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1, nullptr, proto::http::auth_t::type_t::BEARER);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки DIGEST-авторизации WEB поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, AuthDigest){
	// Создаём интеграционное окружение с DIGEST-авторизацией
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1, nullptr, proto::http::auth_t::type_t::DIGEST, proto::http::auth_t::hash_t::MD5);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки HMAC-авторизации WEB поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, AuthHmac){
	// Создаём интеграционное окружение с авторизацией подписью HMAC
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1, nullptr, proto::http::auth_t::type_t::HMAC, proto::http::auth_t::hash_t::SHA256);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки перенаправления 307 с обновлением подписи HMAC поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, Redirect307Hmac){
	// Создаём интеграционное окружение с авторизацией подписью HMAC
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1, nullptr, proto::http::auth_t::type_t::HMAC, proto::http::auth_t::hash_t::SHA256);
	// Включаем перенаправление первого запроса
	harness.redirect(307);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что перенаправление было выполнено
	ASSERT_TRUE(result.redirected);
	// Проверяем что сервер получил два запроса
	ASSERT_EQ(result.requests, 2);
	// Проверяем путь итогового запроса
	ASSERT_EQ(result.finalPath, "/final");
	// Проверяем что тело итогового запроса сохранено
	ASSERT_EQ(result.finalBody, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки перенаправления 302 с переключением POST на GET
 *
 */
TEST_F(WebFacadeTest, Redirect302PostToGet){
	// Создаём интеграционное окружение с перенаправлением 302
	WebFacadeHarness harness;
	// Включаем перенаправление первого запроса
	harness.redirect(302);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что перенаправление было выполнено
	ASSERT_TRUE(result.redirected);
	// Проверяем что сервер получил два запроса
	ASSERT_EQ(result.requests, 2);
	// Проверяем что итоговый запрос выполнен методом GET
	ASSERT_EQ(result.finalMethod, proto::http::method_t::GET);
	// Проверяем путь итогового запроса
	ASSERT_EQ(result.finalPath, "/final");
	// Проверяем что тело повторного запроса очищено
	ASSERT_TRUE(result.finalBody.empty());
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем что итоговое тело ответа пусто
	ASSERT_TRUE(result.body.empty());
}

/**
 * @brief Метод проверки перенаправления 307 с сохранением метода и тела
 *
 */
TEST_F(WebFacadeTest, Redirect307KeepMethodAndBody){
	// Создаём интеграционное окружение с перенаправлением 307
	WebFacadeHarness harness;
	// Включаем перенаправление первого запроса
	harness.redirect(307);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что перенаправление было выполнено
	ASSERT_TRUE(result.redirected);
	// Проверяем что сервер получил два запроса
	ASSERT_EQ(result.requests, 2);
	// Проверяем что метод итогового запроса сохранён
	ASSERT_EQ(result.finalMethod, proto::http::method_t::POST);
	// Проверяем путь итогового запроса
	ASSERT_EQ(result.finalPath, "/final");
	// Проверяем что тело итогового запроса сохранено
	ASSERT_EQ(result.finalBody, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки перенаправления 307 с переносом потока поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, Redirect307OverHttp2){
	// Создаём интеграционное окружение поверхности HTTP/2 с перенаправлением 307
	WebFacadeHarness harness(proto::http::version_t::HTTP2);
	// Включаем перенаправление первого запроса
	harness.redirect(307);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что перенаправление было выполнено
	ASSERT_TRUE(result.redirected);
	// Проверяем что сервер получил два запроса
	ASSERT_EQ(result.requests, 2);
	// Проверяем метод итогового запроса
	ASSERT_EQ(result.finalMethod, proto::http::method_t::POST);
	// Проверяем путь итогового запроса
	ASSERT_EQ(result.finalPath, "/final");
	// Проверяем тело итогового запроса
	ASSERT_EQ(result.finalBody, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки DIGEST-авторизации WEB поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, AuthDigestOverHttp2){
	// Создаём интеграционное окружение HTTP/2 с DIGEST-авторизацией
	WebFacadeHarness harness(proto::http::version_t::HTTP2, nullptr, proto::http::auth_t::type_t::DIGEST, proto::http::auth_t::hash_t::SHA256);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки перенаправления 307 поверх HTTP/3
 *
 */
TEST_F(WebH3Fixture, Redirect307OverHttp3){
	// Создаём интеграционное окружение HTTP/3 с перенаправлением 307
	WebFacadeHarness harness(proto::http::version_t::HTTP3, this->_security.get());
	// Включаем перенаправление первого запроса
	harness.redirect(307);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что перенаправление было выполнено
	ASSERT_TRUE(result.redirected);
	// Проверяем что сервер получил два запроса
	ASSERT_EQ(result.requests, 2);
	// Проверяем путь итогового запроса
	ASSERT_EQ(result.finalPath, "/final");
	// Проверяем тело итогового запроса
	ASSERT_EQ(result.finalBody, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки DIGEST-авторизации WEB поверх HTTP/3
 *
 */
TEST_F(WebH3Fixture, AuthDigestOverHttp3){
	// Создаём интеграционное окружение HTTP/3 с DIGEST-авторизацией
	WebFacadeHarness harness(proto::http::version_t::HTTP3, this->_security.get(), proto::http::auth_t::type_t::DIGEST, proto::http::auth_t::hash_t::SHA256);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки поточной отправки запроса и потокового ответа с трейлерами поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, StreamRequestResponseTrailers){
	// Создаём интеграционное окружение с потоковыми запросом и ответом
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем потоковую отправку запроса и ответа с трейлерами
	harness.modes(1, 1);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер получил тело потокового запроса
	ASSERT_EQ(result.request, "Hello");
	// Проверяем что клиент получил тело потокового ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем что ответ разбит на несколько фрагментов тела
	ASSERT_GE(result.chunks, 2u);
	// Проверяем что клиент получил трейлеры ответа
	ASSERT_TRUE(result.trailersSeen);
	// Проверяем значение трейлера ответа
	ASSERT_EQ(result.trailer, "5d41402a");
	// Проверяем что отдельные коллбэки трейлеров сработали на обеих сторонах
	ASSERT_GT(result.clientTrailerFields, static_cast <size_t> (0));
	// Проверяем что отдельные коллбэки трейлеров запроса сработали на сервере
	ASSERT_GT(result.serverTrailerFields, static_cast <size_t> (0));
	// Проверяем корректность геттеров клиента и сервера
	ASSERT_TRUE(result.getters);
	// Проверяем корректность геттеров сервера
	ASSERT_TRUE(result.serverGetters);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки вытягивающей отправки запроса и ответа поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, PullRequestResponse){
	// Создаём интеграционное окружение с вытягивающими запросом и ответом
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем вытягивающую отправку запроса и ответа
	harness.modes(2, 2);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер получил тело вытягиваемого запроса
	ASSERT_EQ(result.request, "Hello");
	// Проверяем что клиент получил тело вытягиваемого ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем корректность геттеров клиента и сервера
	ASSERT_TRUE(result.getters);
	// Проверяем корректность геттеров сервера
	ASSERT_TRUE(result.serverGetters);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки встроенной компрессии GZip поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressGzip){
	// Создаём интеграционное окружение с кодеком GZip
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек GZip на обеих сторонах
	harness.compressors({compressor::method_t::GZIP});
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ сжат кодеком gzip
	ASSERT_EQ(result.encoding, "gzip");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем что потоковое декодирование отдало тело по фрагментам до завершения
	ASSERT_GE(result.chunks, 2u);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки потоковой декомпрессии GZip ответа в два приёма поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressGzipStreamingResponse){
	// Создаём интеграционное окружение с потоковым сжатым ответом
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек GZip на обеих сторонах
	harness.compressors({compressor::method_t::GZIP});
	// Отправляем ответ потоково сжатым в два фрагмента
	harness.modes(0, 3);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ сжат кодеком gzip
	ASSERT_EQ(result.encoding, "gzip");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем что тело получено несколькими фрагментами
	ASSERT_GE(result.chunks, 2u);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки потоковой декомпрессии GZip большого ответа поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressGzipStreamingLargeResponse){
	// Создаём интеграционное окружение с большим потоковым сжатым ответом
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек GZip на обеих сторонах
	harness.compressors({compressor::method_t::GZIP});
	// Отправляем ответ потоково сжатым в два фрагмента
	harness.modes(0, 3);
	// Формируем большое тело запроса и ответа
	harness.payload(262144);
	// Ожидаемое тело запроса и ответа
	const std::string expected(262144, 'A');
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер получил большое тело запроса
	ASSERT_EQ(result.request, expected);
	// Проверяем что клиент декодировал большое тело ответа
	ASSERT_EQ(result.body, expected);
	// Проверяем что тело получено несколькими фрагментами
	ASSERT_GE(result.chunks, 2u);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки перенаправления 301 с переключением POST на GET
 *
 */
TEST_F(WebFacadeTest, Redirect301PostToGet){
	// Создаём интеграционное окружение с перенаправлением 301
	WebFacadeHarness harness;
	// Включаем перенаправление первого запроса
	harness.redirect(301);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что перенаправление было выполнено
	ASSERT_TRUE(result.redirected);
	// Проверяем что сервер получил два запроса
	ASSERT_EQ(result.requests, 2);
	// Проверяем что итоговый запрос выполнен методом GET
	ASSERT_EQ(result.finalMethod, proto::http::method_t::GET);
	// Проверяем путь итогового запроса
	ASSERT_EQ(result.finalPath, "/final");
	// Проверяем что тело повторного запроса очищено
	ASSERT_TRUE(result.finalBody.empty());
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем что итоговое тело ответа пусто
	ASSERT_TRUE(result.body.empty());
}

/**
 * @brief Метод проверки перенаправления 303 с переключением POST на GET
 *
 */
TEST_F(WebFacadeTest, Redirect303PostToGet){
	// Создаём интеграционное окружение с перенаправлением 303
	WebFacadeHarness harness;
	// Включаем перенаправление первого запроса
	harness.redirect(303);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что перенаправление было выполнено
	ASSERT_TRUE(result.redirected);
	// Проверяем что сервер получил два запроса
	ASSERT_EQ(result.requests, 2);
	// Проверяем что итоговый запрос выполнен методом GET
	ASSERT_EQ(result.finalMethod, proto::http::method_t::GET);
	// Проверяем путь итогового запроса
	ASSERT_EQ(result.finalPath, "/final");
	// Проверяем что тело повторного запроса очищено
	ASSERT_TRUE(result.finalBody.empty());
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем что итоговое тело ответа пусто
	ASSERT_TRUE(result.body.empty());
}

/**
 * @brief Метод проверки перенаправления 308 с сохранением метода и тела
 *
 */
TEST_F(WebFacadeTest, Redirect308KeepMethodAndBody){
	// Создаём интеграционное окружение с перенаправлением 308
	WebFacadeHarness harness;
	// Включаем перенаправление первого запроса
	harness.redirect(308);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что перенаправление было выполнено
	ASSERT_TRUE(result.redirected);
	// Проверяем что сервер получил два запроса
	ASSERT_EQ(result.requests, 2);
	// Проверяем что метод итогового запроса сохранён
	ASSERT_EQ(result.finalMethod, proto::http::method_t::POST);
	// Проверяем путь итогового запроса
	ASSERT_EQ(result.finalPath, "/final");
	// Проверяем что тело итогового запроса сохранено
	ASSERT_EQ(result.finalBody, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки возврата ответа при перенаправлении на другой origin
 *
 */
TEST_F(WebFacadeTest, RedirectCrossOriginDelivered){
	// Создаём интеграционное окружение с перенаправлением 307
	WebFacadeHarness harness;
	// Включаем перенаправление первого запроса
	harness.redirect(307);
	// Устанавливаем адрес перенаправления на другой origin
	harness.redirectLocation("http://127.0.0.1:1/final");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что событие перенаправления получено
	ASSERT_TRUE(result.redirected);
	// Проверяем что сервер получил только один запрос
	ASSERT_EQ(result.requests, 1);
	// Проверяем что клиент получил исходный ответ перенаправления
	ASSERT_EQ(result.code, 307);
	// Проверяем что автоматическое следование на другое соединение не выполнялось
	ASSERT_TRUE(result.body.empty());
}

/**
 * @brief Метод проверки следования перенаправлению на другой origin поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, RedirectCrossOriginHttp1){
	// Создаём интеграционное окружение с перенаправлением на другой origin
	WebFacadeHarness harness;
	// Включаем перенаправление 302 на второй слушатель сервера
	harness.crossOrigin(302);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что перенаправление было выполнено
	ASSERT_TRUE(result.redirected);
	// Проверяем что сервер получил оба запроса через разные origin
	ASSERT_EQ(result.requests, 2);
	// Проверяем путь итогового запроса на втором origin
	ASSERT_EQ(result.finalPath, "/final");
	// Проверяем что метод POST сменён на GET после 302
	ASSERT_EQ(result.finalMethod, proto::http::method_t::GET);
	// Проверяем что итоговый запрос принят вторым слушателем
	ASSERT_TRUE(result.requested);
	// Проверяем что итоговый ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа второго origin
	ASSERT_EQ(result.code, 200);
	// Проверяем отсутствие тела у GET-запроса после 302
	ASSERT_TRUE(result.body.empty());
}

/**
 * @brief Метод проверки следования перенаправлению 307 на другой origin поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, RedirectCrossOriginHttp2){
	// Создаём интеграционное окружение HTTP/2 с перенаправлением на другой origin
	WebFacadeHarness harness(proto::http::version_t::HTTP2);
	// Включаем перенаправление 307 на второй слушатель сервера
	harness.crossOrigin(307);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что перенаправление было выполнено
	ASSERT_TRUE(result.redirected);
	// Проверяем что сервер получил оба запроса через разные origin
	ASSERT_EQ(result.requests, 2);
	// Проверяем путь итогового запроса на втором origin
	ASSERT_EQ(result.finalPath, "/final");
	// Проверяем что метод POST сохранён после 307
	ASSERT_EQ(result.finalMethod, proto::http::method_t::POST);
	// Проверяем что тело запроса сохранено после 307
	ASSERT_EQ(result.request, "Hello");
	// Проверяем что итоговый запрос принят вторым слушателем
	ASSERT_TRUE(result.requested);
	// Проверяем что итоговый ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа второго origin
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела итогового ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки следования перенаправлению 307 на другой origin поверх HTTP/3
 *
 */
TEST_F(WebH3Fixture, RedirectCrossOriginHttp3){
	// Создаём интеграционное окружение HTTP/3 с перенаправлением на другой origin
	WebFacadeHarness harness(proto::http::version_t::HTTP3, this->_security.get());
	// Включаем перенаправление 307 на второй слушатель сервера
	harness.crossOrigin(307);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что перенаправление было выполнено
	ASSERT_TRUE(result.redirected);
	// Проверяем что сервер получил оба запроса через разные origin
	ASSERT_EQ(result.requests, 2);
	// Проверяем путь итогового запроса на втором origin
	ASSERT_EQ(result.finalPath, "/final");
	// Проверяем что метод POST сохранён после 307
	ASSERT_EQ(result.finalMethod, proto::http::method_t::POST);
	// Проверяем что тело запроса сохранено после 307
	ASSERT_EQ(result.request, "Hello");
	// Проверяем что итоговый запрос принят вторым слушателем
	ASSERT_TRUE(result.requested);
	// Проверяем что итоговый ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа второго origin
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела итогового ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки второго слушателя QUIC на том же серверном фасаде (HTTP/3)
 *
 * @details Второй origin поднимается дополнительным слушателем того же server::web_t,
 *          а не отдельным сервером: проверяется поддержка нескольких слушателей
 *          unit::QuicServer (issue заводит отдельное событие на каждый вызов)
 *
 */
TEST_F(WebH3Fixture, RedirectCrossOriginHttp3SameServer){
	// Создаём интеграционное окружение HTTP/3 с перенаправлением на другой origin
	WebFacadeHarness harness(proto::http::version_t::HTTP3, this->_security.get());
	// Включаем перенаправление 307 на второй слушатель сервера
	harness.crossOrigin(307);
	// Размещаем второй слушатель QUIC на том же серверном фасаде
	harness.sameServerListener();
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что перенаправление было выполнено
	ASSERT_TRUE(result.redirected);
	// Проверяем что сервер получил оба запроса через разные origin
	ASSERT_EQ(result.requests, 2);
	// Проверяем путь итогового запроса на втором origin
	ASSERT_EQ(result.finalPath, "/final");
	// Проверяем что итоговый запрос принят вторым слушателем того же сервера
	ASSERT_TRUE(result.requested);
	// Проверяем что итоговый ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа второго origin
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела итогового ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки ограничения цепочки перенаправлений по умолчанию
 *
 */
TEST_F(WebFacadeTest, RedirectDefaultLimit15){
	// Создаём интеграционное окружение с зацикленным перенаправлением
	WebFacadeHarness harness;
	// Включаем бесконечное перенаправление 302
	harness.redirect(302, true);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиент получил итоговый ответ
	ASSERT_TRUE(result.answered);
	// Проверяем что итоговый ответ содержит код перенаправления
	ASSERT_EQ(result.code, 302);
	// Проверяем что сервер получил шестнадцать запросов по пределу по умолчанию
	ASSERT_EQ(result.requests, 16);
}

/**
 * @brief Метод проверки отключения перенаправлений нулевым пределом
 *
 */
TEST_F(WebFacadeTest, RedirectDisabledByZero){
	// Создаём интеграционное окружение с перенаправлением 307
	WebFacadeHarness harness;
	// Включаем перенаправление первого запроса
	harness.redirect(307);
	// Отключаем автоматические перенаправления нулевым пределом
	harness.limit(0);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиент получил исходный ответ перенаправления
	ASSERT_EQ(result.code, 307);
	// Проверяем что сервер получил только один запрос
	ASSERT_EQ(result.requests, 1);
	// Проверяем что событие перенаправления не поднималось
	ASSERT_FALSE(result.redirected);
}

/**
 * @brief Метод проверки отказа ping на HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, PingUnsupportedHttp1){
	// Создаём интеграционное окружение WEB поверх HTTP/1.1
	WebFacadeHarness harness;
	// Включаем проверку отказа ping на HTTP/1.1
	harness.pingUnsupported();
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ping на HTTP/1.1 вернул отказ
	ASSERT_FALSE(result.pingResult);
	// Проверяем что обмен продолжился после отказа ping
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки разбора origin-form сервером и клиентского URL
 *
 */
TEST_F(WebFacadeTest, UriOriginFormServer){
	// Создаём интеграционное окружение WEB поверх HTTP/1.1
	WebFacadeHarness harness;
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем схему разобранного сервером адреса
	ASSERT_EQ(result.uri.scheme(), "http");
	// Проверяем хост разобранного сервером адреса
	ASSERT_EQ(result.uri.host(), "127.0.0.1");
	// Проверяем порт разобранного сервером адреса
	ASSERT_EQ(result.uri.port(), result.port);
	// Проверяем путь и параметры разобранного сервером адреса
	ASSERT_EQ(result.uri.print(uri_t::item_t::REQUEST), "/echo");
	// Проверяем схему разобранного клиентом адреса запроса
	ASSERT_EQ(result.clientURI.scheme(), "http");
	// Проверяем хост разобранного клиентом адреса запроса
	ASSERT_EQ(result.clientURI.host(), "127.0.0.1");
	// Проверяем порт разобранного клиентом адреса запроса
	ASSERT_EQ(result.clientURI.port(), result.port);
}

/**
 * @brief Метод проверки разбора абсолютного адреса клиентом
 *
 */
TEST_F(WebFacadeTest, UriAbsoluteClient){
	// Создаём интеграционное окружение с абсолютным адресом запроса
	WebFacadeHarness harness;
	// Включаем абсолютный адрес запроса
	harness.absolute();
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем схему разобранного клиентом адреса
	ASSERT_EQ(result.clientURI.scheme(), "http");
	// Проверяем хост разобранного клиентом адреса
	ASSERT_EQ(result.clientURI.host(), "127.0.0.1");
	// Проверяем порт разобранного клиентом адреса
	ASSERT_EQ(result.clientURI.port(), result.port);
	// Проверяем путь и параметры разобранного клиентом адреса
	ASSERT_EQ(result.clientURI.print(uri_t::item_t::REQUEST), "/echo?x=1");
	// Проверяем что сервер разобрал целевой путь с параметрами
	ASSERT_EQ(result.finalPath, "/echo?x=1");
}

/**
 * @brief Метод проверки authority-form запроса CONNECT на сервере
 *
 */
TEST_F(WebFacadeTest, UriAuthorityConnect){
	// Создаём интеграционное окружение с запросом CONNECT
	WebFacadeHarness harness;
	// Устанавливаем метод запроса CONNECT
	harness.method(proto::http::method_t::CONNECT);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер принял запрос методом CONNECT
	ASSERT_EQ(result.method, proto::http::method_t::CONNECT);
	// Проверяем хост разобранного сервером authority-form адреса
	ASSERT_EQ(result.uri.host(), "127.0.0.1");
	// Проверяем порт разобранного сервером authority-form адреса
	ASSERT_EQ(result.uri.port(), result.port);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки отказа при неизвестном Content-Encoding
 *
 */
TEST_F(WebFacadeTest, UnknownContentEncodingRejected){
	// Создаём интеграционное окружение с неизвестным кодированием ответа
	WebFacadeHarness harness;
	// Устанавливаем неизвестное кодирование тела ответа
	harness.forceEncoding("unknown");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиент сообщил об ошибке декодирования
	ASSERT_TRUE(result.errorSeen);
	// Проверяем код ошибки клиентского фасада
	ASSERT_EQ(result.errorCode, static_cast <uint16_t> (0));
	// Проверяем что тело неизвестного кодирования не отдано
	ASSERT_TRUE(result.body.empty());
}

/**
 * @brief Метод проверки отказа произвольного декодера тела клиентом
 *
 */
TEST_F(WebFacadeTest, CustomCodecDecodeRefused){
	// Создаём интеграционное окружение с произвольным кодеком
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем произвольный кодек с именем x-rev на обеих сторонах
	harness.codec("x-rev");
	// Заставляем декодер клиента отказывать телу ответа
	harness.codecRefuse();
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиент сообщил об ошибке декодирования
	ASSERT_TRUE(result.errorSeen);
	// Проверяем что тело отказавшего декодера не отдано
	ASSERT_TRUE(result.body.empty());
}

/**
 * @brief Метод проверки отказа встроенного декодера при снятом кодеке
 *
 */
TEST_F(WebFacadeTest, BuiltinGzipWithoutCodecRefused){
	// Создаём интеграционное окружение с потоковым сжатым GZip ответом
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Отправляем ответ потоково сжатым GZip вручную без встроенных кодеков
	harness.modes(0, 3);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиент сообщил об ошибке декодирования
	ASSERT_TRUE(result.errorSeen);
	// Проверяем что тело несжатого разбора не отдано
	ASSERT_TRUE(result.body.empty());
}

/**
 * @brief Метод проверки потоковой декомпрессии цепочки Deflate + GZip поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressGzipDeflateStreamingChain){
	// Создаём интеграционное окружение с двухслойным потоковым сжатием
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенные кодеки Deflate и GZip на обеих сторонах
	harness.compressors({compressor::method_t::ZLIB, compressor::method_t::GZIP});
	// Отправляем ответ потоково с двойным сжатием в два фрагмента
	harness.modes(0, 5);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ сжат двумя кодеками
	ASSERT_EQ(result.encoding, "deflate, gzip");
	// Проверяем что клиент декодировал оба слоя тела ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем что тело получено несколькими фрагментами
	ASSERT_GE(result.chunks, 2u);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки автоматического потокового сжатия GZip ответа поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressGzipAutoStreamingResponse){
	// Создаём интеграционное окружение с автоматическим сжатием потокового ответа
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек GZip на обеих сторонах
	harness.compressors({compressor::method_t::GZIP});
	// Отправляем ответ потоково в две части с завершением
	harness.modes(0, 4);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер автоматически сжал потоковый ответ
	ASSERT_EQ(result.encoding, "gzip");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем что тело получено несколькими фрагментами
	ASSERT_GE(result.chunks, 2u);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки автоматического потокового сжатия GZip ответа с трейлерами поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressGzipAutoStreamingTrailers){
	// Создаём интеграционное окружение с автоматическим сжатием потокового ответа с трейлерами
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек GZip на обеих сторонах
	harness.compressors({compressor::method_t::GZIP});
	// Отправляем потоковый ответ с трейлерами
	harness.modes(0, 1);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер автоматически сжал потоковый ответ
	ASSERT_EQ(result.encoding, "gzip");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем получение трейлеров ответа
	ASSERT_TRUE(result.trailersSeen);
	// Проверяем значение трейлера ответа
	ASSERT_EQ(result.trailer, "5d41402a");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки автоматического потокового сжатия GZip ответа с трейлерами поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, CompressGzipAutoStreamingTrailersHttp2){
	// Создаём интеграционное окружение HTTP/2 с автоматическим сжатием потокового ответа с трейлерами
	WebFacadeHarness harness(proto::http::version_t::HTTP2);
	// Включаем встроенный кодек GZip на обеих сторонах
	harness.compressors({compressor::method_t::GZIP});
	// Отправляем потоковый ответ с трейлерами
	harness.modes(0, 1);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер автоматически сжал потоковый ответ
	ASSERT_EQ(result.encoding, "gzip");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем получение трейлеров ответа
	ASSERT_TRUE(result.trailersSeen);
	// Проверяем значение трейлера ответа
	ASSERT_EQ(result.trailer, "5d41402a");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки потоковой декомпрессии GZip запроса поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressGzipRequestHttp1){
	// Создаём интеграционное окружение со сжатым запросом
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек GZip на обеих сторонах
	harness.compressors({compressor::method_t::GZIP});
	// Сжимаем тело запроса встроенным кодеком GZip
	harness.requestGzip();
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер декодировал тело сжатого запроса
	ASSERT_EQ(result.request, "Hello");
	// Проверяем что клиент получил эхо тела запроса
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки произвольного кодека компрессии поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressCustomCodec){
	// Создаём интеграционное окружение с произвольным кодеком
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем произвольный кодек с именем x-rev на обеих сторонах
	harness.codec("x-rev");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ сжат произвольным кодеком
	ASSERT_EQ(result.encoding, "x-rev");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки PING соединения HTTP/2
 *
 */
TEST_F(WebFacadeTest, PingOverHttp2){
	// Создаём интеграционное окружение HTTP/2 с проверкой доступности
	WebFacadeHarness harness(proto::http::version_t::HTTP2);
	// Включаем отправку PING клиентом и сервером
	harness.ping(true, true);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиент получил ответ PONG
	ASSERT_TRUE(result.ponged);
	// Проверяем что сервер получил проверку доступности
	ASSERT_TRUE(result.pinged);
	// Проверяем что сервер получил ответ PONG
	ASSERT_TRUE(result.serverPonged);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки PING соединения HTTP/3 через QUIC PING
 *
 */
TEST_F(WebH3Fixture, PingOverHttp3){
	// Создаём интеграционное окружение HTTP/3 с проверкой доступности
	WebFacadeHarness harness(proto::http::version_t::HTTP3, this->_security.get());
	// Включаем отправку PING клиентом и сервером
	harness.ping(true, true);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиент получил ответ PONG
	ASSERT_TRUE(result.ponged);
	// Проверяем что сервер получил ответ PONG
	ASSERT_TRUE(result.serverPonged);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки потоковых запроса и ответа с трейлерами поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, StreamRequestResponseTrailersHttp2){
	// Создаём интеграционное окружение HTTP/2 с потоковыми обменами
	WebFacadeHarness harness(proto::http::version_t::HTTP2);
	// Включаем потоковую отправку запроса и ответа с трейлерами
	harness.modes(1, 1);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем тело запроса на сервере
	ASSERT_EQ(result.request, "Hello");
	// Проверяем тело ответа у клиента
	ASSERT_EQ(result.body, "Hello");
	// Проверяем получение трейлеров ответа
	ASSERT_TRUE(result.trailersSeen);
	// Проверяем значение трейлера ответа
	ASSERT_EQ(result.trailer, "5d41402a");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки вытягивающих запроса и ответа поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, PullRequestResponseHttp2){
	// Создаём интеграционное окружение HTTP/2 с вытягивающими обменами
	WebFacadeHarness harness(proto::http::version_t::HTTP2);
	// Включаем вытягивающую отправку запроса и ответа
	harness.modes(2, 2);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем тело запроса на сервере
	ASSERT_EQ(result.request, "Hello");
	// Проверяем тело ответа у клиента
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки встроенной компрессии GZip поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, CompressGzipHttp2){
	// Создаём интеграционное окружение HTTP/2 с кодеком GZip
	WebFacadeHarness harness(proto::http::version_t::HTTP2);
	// Включаем встроенный кодек GZip на обеих сторонах
	harness.compressors({compressor::method_t::GZIP});
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ сжат кодеком gzip
	ASSERT_EQ(result.encoding, "gzip");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем что потоковое декодирование отдало тело по фрагментам до завершения
	ASSERT_GE(result.chunks, 2u);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки потоковой декомпрессии GZip ответа в два приёма поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, CompressGzipStreamingResponseHttp2){
	// Создаём интеграционное окружение HTTP/2 с потоковым сжатым ответом
	WebFacadeHarness harness(proto::http::version_t::HTTP2);
	// Включаем встроенный кодек GZip на обеих сторонах
	harness.compressors({compressor::method_t::GZIP});
	// Отправляем ответ потоково сжатым в два фрагмента
	harness.modes(0, 3);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ сжат кодеком gzip
	ASSERT_EQ(result.encoding, "gzip");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем что тело получено несколькими фрагментами
	ASSERT_GE(result.chunks, 2u);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки потоковой декомпрессии GZip запроса поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, CompressGzipRequestHttp2){
	// Создаём интеграционное окружение HTTP/2 со сжатым запросом
	WebFacadeHarness harness(proto::http::version_t::HTTP2);
	// Включаем встроенный кодек GZip на обеих сторонах
	harness.compressors({compressor::method_t::GZIP});
	// Сжимаем тело запроса встроенным кодеком GZip
	harness.requestGzip();
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер декодировал тело сжатого запроса
	ASSERT_EQ(result.request, "Hello");
	// Проверяем что клиент получил эхо тела запроса
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки потоковых запроса и ответа с трейлерами поверх HTTP/3
 *
 */
TEST_F(WebH3Fixture, StreamRequestResponseTrailersHttp3){
	// Создаём интеграционное окружение HTTP/3 с потоковыми обменами
	WebFacadeHarness harness(proto::http::version_t::HTTP3, this->_security.get());
	// Включаем потоковую отправку запроса и ответа с трейлерами
	harness.modes(1, 1);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем тело запроса на сервере
	ASSERT_EQ(result.request, "Hello");
	// Проверяем тело ответа у клиента
	ASSERT_EQ(result.body, "Hello");
	// Проверяем получение трейлеров ответа
	ASSERT_TRUE(result.trailersSeen);
	// Проверяем значение трейлера ответа
	ASSERT_EQ(result.trailer, "5d41402a");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки вытягивающих запроса и ответа поверх HTTP/3
 *
 */
TEST_F(WebH3Fixture, PullRequestResponseHttp3){
	// Создаём интеграционное окружение HTTP/3 с вытягивающими обменами
	WebFacadeHarness harness(proto::http::version_t::HTTP3, this->_security.get());
	// Включаем вытягивающую отправку запроса и ответа
	harness.modes(2, 2);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем тело запроса на сервере
	ASSERT_EQ(result.request, "Hello");
	// Проверяем тело ответа у клиента
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки ограничения цепочки перенаправлений при зацикливании
 *
 */
TEST_F(WebFacadeTest, RedirectLoopLimit){
	// Создаём интеграционное окружение с зацикленным перенаправлением
	WebFacadeHarness harness;
	// Включаем бесконечное перенаправление 302
	harness.redirect(302, true);
	// Устанавливаем предел перенаправлений два
	harness.limit(2);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что клиент получил итоговый ответ
	ASSERT_TRUE(result.answered);
	// Проверяем что итоговый ответ содержит код перенаправления
	ASSERT_EQ(result.code, 302);
	// Проверяем что сервер получил три запроса по пределу перенаправлений
	ASSERT_EQ(result.requests, 3);
}

/**
 * @brief Метод проверки абсолютного адреса запроса с параметрами
 *
 */
TEST_F(WebFacadeTest, AbsoluteURIWithQuery){
	// Создаём интеграционное окружение с абсолютным адресом запроса
	WebFacadeHarness harness;
	// Включаем абсолютный адрес запроса
	harness.absolute();
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем корректность разбора запроса сервером
	ASSERT_TRUE(result.requested);
	// Проверяем путь и параметры запроса на сервере
	ASSERT_EQ(result.finalPath, "/echo?x=1");
	// Проверяем что ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки крупного тела запроса и ответа поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, LargePayloadHttp1){
	// Создаём интеграционное окружение WEB поверх HTTP/1.1
	WebFacadeHarness harness;
	// Устанавливаем размер тела в двести пятьдесят шесть килобайт
	harness.payload(262144);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем размер принятого сервером тела запроса
	ASSERT_EQ(result.request.size(), 262144u);
	// Проверяем размер принятого клиентом тела ответа
	ASSERT_EQ(result.body.size(), 262144u);
	// Проверяем совпадение тела запроса и ответа
	ASSERT_EQ(result.body, result.request);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки крупного тела запроса и ответа поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, LargePayloadHttp2){
	// Создаём интеграционное окружение WEB поверх HTTP/2
	WebFacadeHarness harness(proto::http::version_t::HTTP2);
	// Устанавливаем размер тела в двести пятьдесят шесть килобайт
	harness.payload(262144);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем размер принятого сервером тела запроса
	ASSERT_EQ(result.request.size(), 262144u);
	// Проверяем размер принятого клиентом тела ответа
	ASSERT_EQ(result.body.size(), 262144u);
	// Проверяем совпадение тела запроса и ответа
	ASSERT_EQ(result.body, result.request);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки мультипротокольного выбора HTTP/1.1 по преамбуле
 *
 */
TEST_F(WebFacadeTest, MultiFallbackHttp1){
	// Создаём интеграционное окружение WEB поверх HTTP/1.1
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем мультипротокольный режим сервера
	harness.multi();
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер получил запрос
	ASSERT_TRUE(result.requested);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки мультипротокольного выбора HTTP/2 по преамбуле
 *
 */
TEST_F(WebFacadeTest, MultiFallbackHttp2){
	// Создаём интеграционное окружение WEB поверх HTTP/2
	WebFacadeHarness harness(proto::http::version_t::HTTP2);
	// Включаем мультипротокольный режим сервера
	harness.multi();
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер получил запрос
	ASSERT_TRUE(result.requested);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки встроенной компрессии GZip поверх HTTP/3
 *
 */
TEST_F(WebH3Fixture, CompressGzipHttp3){
	// Создаём интеграционное окружение HTTP/3 с кодеком GZip
	WebFacadeHarness harness(proto::http::version_t::HTTP3, this->_security.get());
	// Включаем встроенный кодек GZip на обеих сторонах
	harness.compressors({compressor::method_t::GZIP});
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ сжат кодеком gzip
	ASSERT_EQ(result.encoding, "gzip");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем что потоковое декодирование отдало тело по фрагментам до завершения
	ASSERT_GE(result.chunks, 2u);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки встроенной компрессии Deflate поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressDeflate){
	// Создаём интеграционное окружение с кодеком Deflate
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек Deflate на обеих сторонах
	harness.compressors({compressor::method_t::ZLIB});
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ сжат кодеком deflate
	ASSERT_EQ(result.encoding, "deflate");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки встроенной компрессии Brotli поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressBrotli){
	// Создаём интеграционное окружение с кодеком Brotli
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек Brotli на обеих сторонах
	harness.compressors({compressor::method_t::BROTLI});
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ сжат кодеком br
	ASSERT_EQ(result.encoding, "br");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки встроенной компрессии ZStandard поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressZstd){
	// Создаём интеграционное окружение с кодеком ZStandard
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек ZStandard на обеих сторонах
	harness.compressors({compressor::method_t::ZSTD});
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ сжат кодеком zstd
	ASSERT_EQ(result.encoding, "zstd");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки встроенной компрессии Deflate поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, CompressDeflateHttp2){
	// Создаём интеграционное окружение HTTP/2 с кодеком Deflate
	WebFacadeHarness harness(proto::http::version_t::HTTP2);
	// Включаем встроенный кодек Deflate на обеих сторонах
	harness.compressors({compressor::method_t::ZLIB});
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ сжат кодеком deflate
	ASSERT_EQ(result.encoding, "deflate");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки встроенной компрессии Brotli поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, CompressBrotliHttp2){
	// Создаём интеграционное окружение HTTP/2 с кодеком Brotli
	WebFacadeHarness harness(proto::http::version_t::HTTP2);
	// Включаем встроенный кодек Brotli на обеих сторонах
	harness.compressors({compressor::method_t::BROTLI});
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ сжат кодеком br
	ASSERT_EQ(result.encoding, "br");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки встроенной компрессии ZStandard поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, CompressZstdHttp2){
	// Создаём интеграционное окружение HTTP/2 с кодеком ZStandard
	WebFacadeHarness harness(proto::http::version_t::HTTP2);
	// Включаем встроенный кодек ZStandard на обеих сторонах
	harness.compressors({compressor::method_t::ZSTD});
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ сжат кодеком zstd
	ASSERT_EQ(result.encoding, "zstd");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки встроенной компрессии Deflate поверх HTTP/3
 *
 */
TEST_F(WebH3Fixture, CompressDeflateHttp3){
	// Создаём интеграционное окружение HTTP/3 с кодеком Deflate
	WebFacadeHarness harness(proto::http::version_t::HTTP3, this->_security.get());
	// Включаем встроенный кодек Deflate на обеих сторонах
	harness.compressors({compressor::method_t::ZLIB});
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ сжат кодеком deflate
	ASSERT_EQ(result.encoding, "deflate");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки встроенной компрессии Brotli поверх HTTP/3
 *
 */
TEST_F(WebH3Fixture, CompressBrotliHttp3){
	// Создаём интеграционное окружение HTTP/3 с кодеком Brotli
	WebFacadeHarness harness(proto::http::version_t::HTTP3, this->_security.get());
	// Включаем встроенный кодек Brotli на обеих сторонах
	harness.compressors({compressor::method_t::BROTLI});
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ сжат кодеком br
	ASSERT_EQ(result.encoding, "br");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки встроенной компрессии ZStandard поверх HTTP/3
 *
 */
TEST_F(WebH3Fixture, CompressZstdHttp3){
	// Создаём интеграционное окружение HTTP/3 с кодеком ZStandard
	WebFacadeHarness harness(proto::http::version_t::HTTP3, this->_security.get());
	// Включаем встроенный кодек ZStandard на обеих сторонах
	harness.compressors({compressor::method_t::ZSTD});
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ сжат кодеком zstd
	ASSERT_EQ(result.encoding, "zstd");
	// Проверяем что клиент декодировал тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Класс фикстуры интеграционных тестов фасадов WEB поверх TLS
 *
 */
class WebTlsFixture : public QuicFixture {};

/**
 * @brief Метод проверки отпечатка TLS клиента серверным фасадом
 *
 */
TEST_F(WebTlsFixture, FingerprintTls){
	// Создаём склад отпечатков приветствия клиента
	awh::fingerprint::Store store;
	// Устанавливаем склад отпечатков для кодера TLS
	tls::coder::browser::store(&store);
	// Создаём контекст безопасности сервера для TCP
	const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
	// Устанавливаем сертификат тестового сервера
	tls::coder::certificate::set(cts, "../sh/certificates/server/cert.pem");
	// Устанавливаем приватный ключ тестового сервера
	tls::coder::certificate::privateKey(cts, "../sh/certificates/server/key.pem");
	// Снимаем проверку имени сервера на серверном узле
	tls::coder::sni::validate(cts, false);
	// Устанавливаем ALPN протокола HTTP/1.1 серверу
	tls::coder::alpn::set(cts, {tls::coder::alpn_t{0, "http/1.1"}});
	// Создаём контекст безопасности клиента для TCP
	const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Устанавливаем доменное имя удалённого узла
	tls::coder::sni::set(ctl, "localhost");
	// Устанавливаем доверенный центр сертификации тестового узла
	tls::coder::certificate::ca(ctl, "../sh/certificates/ca.pem");
	// Снимаем проверку имени сервера на клиентском узле
	tls::coder::sni::validate(ctl, false);
	// Устанавливаем ALPN протокола HTTP/1.1 клиенту
	tls::coder::alpn::set(ctl, {tls::coder::alpn_t{0, "http/1.1"}});
	// Создаём интеграционное окружение WEB поверх TLS
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1, nullptr, proto::http::auth_t::type_t::NONE, proto::http::auth_t::hash_t::SHA256, cts, ctl);
	// Включаем мультипротокольный режим сервера для выбора фронта по ALPN
	harness.multi();
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что эхо доставлено поверх TLS
	ASSERT_EQ(result.body, "Hello");
	// Проверяем что сервер получил отпечаток TLS клиента
	ASSERT_TRUE(result.fingerprint);
	// Проверяем что отпечаток JA3 сформирован
	ASSERT_FALSE(result.ja3.empty());
	// Создаём контекст безопасности клиента с расширенным списком ALPN для отличного профиля
	const tls::coder::id_t captureCtl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Устанавливаем доменное имя удалённого узла
	tls::coder::sni::set(captureCtl, "localhost");
	// Устанавливаем доверенный центр сертификации тестового узла
	tls::coder::certificate::ca(captureCtl, "../sh/certificates/ca.pem");
	// Снимаем проверку имени сервера на клиентском узле
	tls::coder::sni::validate(captureCtl, false);
	// Устанавливаем расширенный список ALPN протоколов клиенту
	tls::coder::alpn::set(captureCtl, {tls::coder::alpn_t{0, "h2"}, tls::coder::alpn_t{1, "http/1.1"}});
	// Создаём окружение захвата отличного профиля отпечатка
	WebFacadeHarness captureHarness(proto::http::version_t::HTTP1_1, nullptr, proto::http::auth_t::type_t::NONE, proto::http::auth_t::hash_t::SHA256, cts, captureCtl);
	// Включаем мультипротокольный режим сервера для выбора фронта по ALPN
	captureHarness.multi();
	// Запускаем обмен со сторожевым таймаутом
	const result_t capture = captureHarness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(capture.timedOut);
	// Проверяем что эхо доставлено поверх TLS
	ASSERT_EQ(capture.body, "Hello");
	// Проверяем что отпечаток клиента снят сервером
	ASSERT_TRUE(capture.fingerprint);
	// Проверяем что профиль отпечатка отличается от исходного
	ASSERT_NE(capture.snapshot, result.snapshot);
	// Создаём склад отпечатков для установки браузерного шаблона
	awh::fingerprint::Store installed;
	// Загружаем снятый профиль отпечатка из двоичного снимка
	awh::fingerprint::profile_t loaded;
	// Проверяем загрузку профиля из снимка
	ASSERT_TRUE(awh::fingerprint::load(capture.snapshot.data(), capture.snapshot.size(), loaded));
	// Добавляем профиль в склад отпечатков
	const uint8_t fid = installed.add(loaded);
	// Проверяем что профиль склада получил опознаватель
	ASSERT_NE(fid, static_cast <uint8_t> (0));
	// Проверяем число профилей склада
	ASSERT_EQ(installed.count(), static_cast <size_t> (1));
	// Перечень опознавателей склада
	vector <uint8_t> ids;
	// Проверяем получение перечня опознавателей
	ASSERT_TRUE(installed.list(ids));
	// Проверяем число опознавателей склада
	ASSERT_EQ(ids.size(), static_cast <size_t> (1));
	// Проверяем опознаватель добавленного профиля
	ASSERT_EQ(ids[0], fid);
	// Найденный профиль склада
	awh::fingerprint::profile_t found;
	// Проверяем получение профиля из склада
	ASSERT_TRUE(installed.get(fid, found));
	// Снимок склада отпечатков
	vector <uint8_t> storeData;
	// Проверяем снятие переносимого снимка склада
	ASSERT_TRUE(installed.snapshot(storeData));
	// Склад, поднятый из снимка
	awh::fingerprint::Store restored;
	// Проверяем подъём склада из снимка
	ASSERT_TRUE(restored.load(storeData.data(), storeData.size()));
	// Проверяем число профилей поднятого склада
	ASSERT_EQ(restored.count(), static_cast <size_t> (1));
	// Перечень опознавателей поднятого склада
	vector <uint8_t> restoredIds;
	// Проверяем получение перечня опознавателей поднятого склада
	ASSERT_TRUE(restored.list(restoredIds));
	// Проверяем число опознавателей поднятого склада
	ASSERT_EQ(restoredIds.size(), static_cast <size_t> (1));
	// Проверяем опознаватель профиля поднятого склада
	ASSERT_EQ(restoredIds[0], fid);
	// Профиль поднятого склада
	awh::fingerprint::profile_t restoredProfile;
	// Проверяем получение профиля из поднятого склада
	ASSERT_TRUE(restored.get(fid, restoredProfile));
	// Устанавливаем склад отпечатков для кодера TLS
	tls::coder::browser::store(&installed);
	// Создаём второе окружение WEB поверх TLS с установкой браузерного шаблона
	WebFacadeHarness browserHarness(proto::http::version_t::HTTP1_1, nullptr, proto::http::auth_t::type_t::NONE, proto::http::auth_t::hash_t::SHA256, cts, ctl);
	// Включаем мультипротокольный режим сервера для выбора фронта по ALPN
	browserHarness.multi();
	// Устанавливаем браузерный шаблон отпечатка клиенту
	browserHarness.browser(fid);
	// Запускаем обмен с установленным отпечатком
	const result_t second = browserHarness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(second.timedOut);
	// Проверяем что эхо доставлено с установленным отпечатком
	ASSERT_EQ(second.body, "Hello");
	// Проверяем что отпечаток клиента снят сервером
	ASSERT_TRUE(second.fingerprint);
	// Проверяем что установленный шаблон изменил наблюдаемый профиль клиента
	ASSERT_NE(second.snapshot, result.snapshot);
}

/**
 * @brief Класс параметризованной фикстуры DIGEST-авторизации по алгоритмам хэширования
 *
 */
class WebDigestHashFixture : public ::testing::TestWithParam <proto::http::auth_t::hash_t> {};

/**
 * @brief Метод проверки DIGEST-авторизации поверх HTTP/1.1 для алгоритма хэширования
 *
 */
TEST_P(WebDigestHashFixture, DigestOverHttp1){
	// Создаём интеграционное окружение с DIGEST-авторизацией заданного алгоритма
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1, nullptr, proto::http::auth_t::type_t::DIGEST, GetParam());
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки DIGEST-авторизации поверх HTTP/2 для алгоритма хэширования
 *
 */
TEST_P(WebDigestHashFixture, DigestOverHttp2){
	// Создаём интеграционное окружение HTTP/2 с DIGEST-авторизацией заданного алгоритма
	WebFacadeHarness harness(proto::http::version_t::HTTP2, nullptr, proto::http::auth_t::type_t::DIGEST, GetParam());
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Набор алгоритмов хэширования DIGEST-авторизации
 *
 */
INSTANTIATE_TEST_SUITE_P(DigestHashes, WebDigestHashFixture, ::testing::Values(
	proto::http::auth_t::hash_t::MD5,
	proto::http::auth_t::hash_t::SHA1,
	proto::http::auth_t::hash_t::SHA224,
	proto::http::auth_t::hash_t::SHA256,
	proto::http::auth_t::hash_t::SHA384,
	proto::http::auth_t::hash_t::SHA512
));

/**
 * @brief Класс параметризованной фикстуры DIGEST-авторизации поверх HTTP/3
 *
 */
class WebH3DigestFixture : public QuicFixture, public ::testing::WithParamInterface <proto::http::auth_t::hash_t> {};

/**
 * @brief Метод проверки DIGEST-авторизации поверх HTTP/3 для алгоритма хэширования
 *
 */
TEST_P(WebH3DigestFixture, DigestOverHttp3){
	// Создаём интеграционное окружение HTTP/3 с DIGEST-авторизацией заданного алгоритма
	WebFacadeHarness harness(proto::http::version_t::HTTP3, this->_security.get(), proto::http::auth_t::type_t::DIGEST, GetParam());
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Набор алгоритмов хэширования DIGEST-авторизации поверх HTTP/3
 *
 */
INSTANTIATE_TEST_SUITE_P(DigestHashesHttp3, WebH3DigestFixture, ::testing::Values(
	proto::http::auth_t::hash_t::MD5,
	proto::http::auth_t::hash_t::SHA1,
	proto::http::auth_t::hash_t::SHA224,
	proto::http::auth_t::hash_t::SHA256,
	proto::http::auth_t::hash_t::SHA384,
	proto::http::auth_t::hash_t::SHA512
));

/**
 * @brief Метод проверки BASIC-авторизации WEB поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, AuthBasicHttp2){
	// Создаём интеграционное окружение HTTP/2 с BASIC-авторизацией
	WebFacadeHarness harness(proto::http::version_t::HTTP2, nullptr, proto::http::auth_t::type_t::BASIC);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки BEARER-авторизации WEB поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, AuthBearerHttp2){
	// Создаём интеграционное окружение HTTP/2 с BEARER-авторизацией
	WebFacadeHarness harness(proto::http::version_t::HTTP2, nullptr, proto::http::auth_t::type_t::BEARER);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки HMAC-авторизации WEB поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, AuthHmacHttp2){
	// Создаём интеграционное окружение HTTP/2 с авторизацией подписью HMAC
	WebFacadeHarness harness(proto::http::version_t::HTTP2, nullptr, proto::http::auth_t::type_t::HMAC, proto::http::auth_t::hash_t::SHA256);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки BASIC-авторизации WEB поверх HTTP/3
 *
 */
TEST_F(WebH3Fixture, AuthBasicHttp3){
	// Создаём интеграционное окружение HTTP/3 с BASIC-авторизацией
	WebFacadeHarness harness(proto::http::version_t::HTTP3, this->_security.get(), proto::http::auth_t::type_t::BASIC);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки BEARER-авторизации WEB поверх HTTP/3
 *
 */
TEST_F(WebH3Fixture, AuthBearerHttp3){
	// Создаём интеграционное окружение HTTP/3 с BEARER-авторизацией
	WebFacadeHarness harness(proto::http::version_t::HTTP3, this->_security.get(), proto::http::auth_t::type_t::BEARER);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Метод проверки HMAC-авторизации WEB поверх HTTP/3
 *
 */
TEST_F(WebH3Fixture, AuthHmacHttp3){
	// Создаём интеграционное окружение HTTP/3 с авторизацией подписью HMAC
	WebFacadeHarness harness(proto::http::version_t::HTTP3, this->_security.get(), proto::http::auth_t::type_t::HMAC, proto::http::auth_t::hash_t::SHA256);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что ответ получен
	ASSERT_TRUE(result.answered);
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
}

/**
 * @brief Внутренние средства проверки разбора request-target сервером
 *
 */
namespace {
	/**
	 * @brief Класс тестового клиента, инициирующего подключение на запуске
	 *
	 */
	class RawWebClient : public client_t {
		private:
			// Признак выполненного подключения
			bool _connected;
		public:
			/**
			 * @brief Метод обработки изменения статуса запуска события клиента
			 *
			 * @param index  индекс очереди запускаемого события
			 * @param status новый статус клиента
			 *
			 */
			void status(const uint8_t index, const event::status_t status) noexcept override {
				// Если запущено событие клиента и подключение ещё не выполнялось
				if((index == 0) && (status == event::status_t::LAUNCHED) && !this->_connected){
					// Инициируем подключение к серверу по идентификатору события клиента
					if(this->_unit->client.connect(static_cast <event::id_t> (this->_id.eid))){
						// Запоминаем признак выполненного подключения
						this->_connected = true;
						// Запускаем событие клиента после подключения
						this->_unit->client.launch(this->_id.eid);
					}
				}
			}
			/**
			 * @brief Конструктор класса "RawWebClient"
			 *
			 */
			explicit RawWebClient() noexcept : client_t(), _connected(false) {}
	};
	/**
	 * @brief Класс интеграционного окружения сервера WEB для разбора raw HTTP-запросов
	 *
	 */
	class RawWebHarness {
		private:
			// Уведомитель сторожевого таймаута
			unit::notifier_t _notifier;
			// Идентификатор события уведомителя сторожевого таймаута
			event::id_t _watchdog;
			// Серверный фасад WEB
			server::web_t _server;
			// Клиентский фасад raw-обмена по TCP
			RawWebClient _client;
			// Накопитель принятых клиентом октетов
			string _rx;
			// Отправляемый raw HTTP-запрос
			string _request;
			// Разобранный адрес последнего запроса сервера
			uri_t _uri;
			// Метод последнего запроса сервера
			proto::http::method_t _method;
			// Признак полученного сервером события request
			bool _requested;
			// Признак полученного клиентом ответа сервера
			bool _answered;
			// Признак прерывания прогона сторожевым таймаутом
			bool _timedOut;
			// Порт прослушивания сервера
			uint16_t _port;
		private:
			/**
			 * @brief Метод обработки изменения статуса сервера
			 *
			 * @param status статус состояния
			 *
			 */
			void serverStatus(const event::status_t status) noexcept {
				// Если сервер запущен
				if(status == event::status_t::LAUNCHED){
					// Начинаем прослушивание подключений
					this->_server.listen(100);
					// Поднимаем клиента в том же потоке цикла
					this->_client.start();
				}
			}
			/**
			 * @brief Метод обработки полученного сервером запроса
			 *
			 * @param method метод запроса
			 * @param uri    разобранный адрес запроса
			 *
			 */
			void serverRequest([[maybe_unused]] const event::id_t, [[maybe_unused]] const uint64_t, const proto::http::method_t method, const uri_t & uri) noexcept {
				// Запоминаем метод запроса
				this->_method = method;
				// Запоминаем разобранный адрес запроса
				this->_uri = uri;
				// Отмечаем получение запроса сервером
				this->_requested = true;
			}
			/**
			 * @brief Метод обработки завершения запроса сервером
			 *
			 * @param cid идентификатор события соединения
			 * @param sid идентификатор потока
			 *
			 */
			void serverComplete(const event::id_t cid, const uint64_t sid) noexcept {
				// Заголовки ответа с провайдером
				proto::http::headers_t headers(std::make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (200), string("OK")));
				// Устанавливаем пустую длину тела ответа
				headers.emplace("Content-Length", "0", proto::http::headers_t::mode_t::REPLACE);
				// Отправляем пустой успешный ответ
				this->_server.send(cid, sid, headers, nullptr, 0);
			}
			/**
			 * @brief Метод обработки подключения клиента
			 *
			 * @param ok результат подключения
			 *
			 */
			void clientConnect(const bool ok) noexcept {
				// Если подключение установлено - отправляем raw HTTP-запрос
				if(ok)
					// Отправляем raw HTTP-запрос серверу
					this->_client.send(this->_request.data(), this->_request.size());
			}
			/**
			 * @brief Метод обработки принятых клиентом данных
			 *
			 * @param buffer буфер входящих данных
			 * @param size   размер буфера входящих данных
			 *
			 */
			void clientRead(const uint8_t * buffer, const size_t size) noexcept {
				// Дописываем принятые октеты к накопителю
				this->_rx.append(reinterpret_cast <const char *> (buffer), size);
				// Если шапка ответа сервера получена полностью
				if(this->_rx.find("\r\n\r\n") != string::npos){
					// Отмечаем получение успешного ответа сервера
					this->_answered = (this->_rx.compare(0, 12, "HTTP/1.1 200") == 0);
					// Останавливаем клиента
					this->_client.stop();
					// Будим цикл событий сервера
					this->_server.stop();
				}
			}
			/**
			 * @brief Метод обработки триггера сторожевого таймаута
			 *
			 * @param eid  идентификатор события уведомителя
			 * @param size размер принятого сигнала
			 *
			 */
			void watchdog([[maybe_unused]] const event::id_t eid, [[maybe_unused]] const size_t size) noexcept {
				// Помечаем прерывание прогона сторожевым таймаутом
				this->_timedOut = true;
				// Останавливаем клиента
				this->_client.stop();
				// Будим цикл событий сервера
				this->_server.stop();
			}
		public:
			/**
			 * @brief Метод выполнения прогона с отправкой raw HTTP-запроса
			 *
			 * @param request raw HTTP-запрос
			 * @param timeout сторожевой таймаут в миллисекундах
			 *
			 */
			void execute(const string & request, const uint32_t timeout) noexcept {
				// Запоминаем отправляемый raw HTTP-запрос
				this->_request = request;
				// Выбираем свободный порт прослушивания
				this->_port = pickTestPort(24700);
				// Создаём событие сервера потокового транспорта TCP
				this->_server.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем хост сервера на локальной петле
				this->_server.setHost("127.0.0.1");
				// Устанавливаем порт прослушивания сервера
				this->_server.setPort(this->_port);
				// Устанавливаем версию HTTP серверного фасада
				this->_server.version(proto::http::version_t::HTTP1_1);
				// Регистрируем коллбэк изменения статуса сервера
				this->_server.on <void (const event::status_t)> ("status", &RawWebHarness::serverStatus, this, _1);
				// Регистрируем коллбэк получения запроса сервером
				this->_server.on <void (const event::id_t, const uint64_t, const proto::http::method_t, const uri_t &)> ("request", &RawWebHarness::serverRequest, this, _1, _2, _3, _4);
				// Регистрируем коллбэк завершения запроса сервером
				this->_server.on <void (const event::id_t, const uint64_t)> ("complete", &RawWebHarness::serverComplete, this, _1, _2);
				// Создаём событие клиента потокового транспорта TCP
				this->_client.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем опции клиента для неблокирующего обмена
				this->_client.setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес сервера на локальной петле
				this->_client.setTarget("127.0.0.1");
				// Устанавливаем порт сервера
				this->_client.setTargetPort(this->_port);
				// Регистрируем коллбэк подключения клиента
				this->_client.on <void (const bool)> ("connect", &RawWebHarness::clientConnect, this, _1);
				// Регистрируем коллбэк принятых клиентом данных
				this->_client.on <void (const uint8_t *, const size_t)> ("read", &RawWebHarness::clientRead, this, _1, _2);
				// Создаём событие уведомителя сторожевого таймаута
				this->_watchdog = this->_notifier.create();
				// Регистрируем отклик триггера уведомителя
				this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &RawWebHarness::watchdog, this, _1, _2);
				// Обещание завершения работы фонового потока цикла событий
				promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				future <void> waiter = finished.get_future();
				// Запускаем сервер-лаунчер в фоновом потоке
				std::thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий сервера
					this->_server.start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(chrono::milliseconds(timeout)) == future_status::timeout){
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
			}
			/**
			 * @brief Метод получения разобранного адреса последнего запроса
			 *
			 * @return разобранный адрес запроса
			 *
			 */
			const uri_t & uri() const noexcept {
				// Выводим разобранный адрес последнего запроса
				return this->_uri;
			}
			/**
			 * @brief Метод получения метода последнего запроса
			 *
			 * @return метод последнего запроса
			 *
			 */
			proto::http::method_t method() const noexcept {
				// Выводим метод последнего запроса
				return this->_method;
			}
			/**
			 * @brief Метод проверки получения сервером события request
			 *
			 * @return признак получения запроса
			 *
			 */
			bool requested() const noexcept {
				// Выводим признак получения запроса сервером
				return this->_requested;
			}
			/**
			 * @brief Метод проверки получения клиентом успешного ответа
			 *
			 * @return признак получения ответа
			 *
			 */
			bool answered() const noexcept {
				// Выводим признак получения ответа клиентом
				return this->_answered;
			}
			/**
			 * @brief Метод проверки прерывания прогона сторожевым таймаутом
			 *
			 * @return признак прерывания прогона
			 *
			 */
			bool timedOut() const noexcept {
				// Выводим признак прерывания прогона
				return this->_timedOut;
			}
			/**
			 * @brief Конструктор класса "RawWebHarness"
			 *
			 */
			explicit RawWebHarness() noexcept :
			 _notifier(), _watchdog(0), _server(), _client(),
			 _rx(), _request(), _uri(),
			 _method(proto::http::method_t::NONE),
			 _requested(false), _answered(false), _timedOut(false), _port(0) {}
	};
}

/**
 * @brief Метод проверки разбора absolute-form request-target сервером
 *
 */
TEST_F(WebFacadeTest, UriAbsoluteFormServer){
	// Создаём интеграционное окружение raw HTTP-запроса
	RawWebHarness harness;
	// Отправляем запрос с абсолютным адресом цели
	harness.execute("GET http://raw.example:8080/path?x=1 HTTP/1.1\r\nHost: raw.example:8080\r\nConnection: close\r\n\r\n", 8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(harness.timedOut());
	// Проверяем что сервер получил запрос
	ASSERT_TRUE(harness.requested());
	// Проверяем что клиент получил ответ сервера
	ASSERT_TRUE(harness.answered());
	// Проверяем метод запроса
	ASSERT_EQ(harness.method(), proto::http::method_t::GET);
	// Проверяем схему разобранного адреса
	ASSERT_EQ(harness.uri().scheme(), "http");
	// Проверяем хост разобранного адреса
	ASSERT_EQ(harness.uri().host(), "raw.example");
	// Проверяем порт разобранного адреса
	ASSERT_EQ(harness.uri().port(), static_cast <uint16_t> (8080));
	// Проверяем путь и параметры разобранного адреса
	ASSERT_EQ(harness.uri().print(uri_t::item_t::REQUEST), "/path?x=1");
}

/**
 * @brief Метод проверки разбора authority-form request-target сервером
 *
 */
TEST_F(WebFacadeTest, UriAuthorityFormServer){
	// Создаём интеграционное окружение raw HTTP-запроса
	RawWebHarness harness;
	// Отправляем запрос CONNECT с authority-form целью
	harness.execute("CONNECT raw.example:8443 HTTP/1.1\r\nHost: raw.example:8443\r\n\r\n", 8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(harness.timedOut());
	// Проверяем что сервер получил запрос
	ASSERT_TRUE(harness.requested());
	// Проверяем что клиент получил ответ сервера
	ASSERT_TRUE(harness.answered());
	// Проверяем метод запроса
	ASSERT_EQ(harness.method(), proto::http::method_t::CONNECT);
	// Проверяем хост разобранного authority-form адреса
	ASSERT_EQ(harness.uri().host(), "raw.example");
	// Проверяем порт разобранного authority-form адреса
	ASSERT_EQ(harness.uri().port(), static_cast <uint16_t> (8443));
}

/**
 * @brief Метод проверки разбора origin-form request-target сервером
 *
 */
TEST_F(WebFacadeTest, UriOriginFormRawServer){
	// Создаём интеграционное окружение raw HTTP-запроса
	RawWebHarness harness;
	// Отправляем запрос с origin-form целью
	harness.execute("GET /path?x=1 HTTP/1.1\r\nHost: raw.example:8080\r\n\r\n", 8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(harness.timedOut());
	// Проверяем что сервер получил запрос
	ASSERT_TRUE(harness.requested());
	// Проверяем что клиент получил ответ сервера
	ASSERT_TRUE(harness.answered());
	// Проверяем схему разобранного адреса
	ASSERT_EQ(harness.uri().scheme(), "http");
	// Проверяем хост разобранного адреса
	ASSERT_EQ(harness.uri().host(), "raw.example");
	// Проверяем порт разобранного адреса
	ASSERT_EQ(harness.uri().port(), static_cast <uint16_t> (8080));
	// Проверяем путь и параметры разобранного адреса
	ASSERT_EQ(harness.uri().print(uri_t::item_t::REQUEST), "/path?x=1");
}

/**
 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
/**
 * @brief Метод проверки сквозного обмена WEB поверх SCTP STREAM
 *
 */
TEST_F(WebFacadeTest, EchoOverSctpStream){
	// Создаём интеграционное окружение WEB поверх HTTP/1.1
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Устанавливаем транспорт SCTP STREAM
	harness.transport(event::type_t::STREAM, event::protocol_t::SCTP);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер принял тело запроса
	ASSERT_EQ(result.request, "Hello");
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки сквозного обмена WEB поверх HTTP/2 на SCTP STREAM
 *
 */
TEST_F(WebFacadeTest, EchoOverSctpStreamHttp2){
	// Создаём интеграционное окружение WEB поверх HTTP/2
	WebFacadeHarness harness(proto::http::version_t::HTTP2);
	// Устанавливаем транспорт SCTP STREAM
	harness.transport(event::type_t::STREAM, event::protocol_t::SCTP);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер принял тело запроса
	ASSERT_EQ(result.request, "Hello");
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки сквозного обмена WEB поверх HTTP/3 на SCTP SEQPACKET
 *
 */
TEST_F(WebFacadeTest, EchoOverSctpH3Seqpacket){
	// Создаём интеграционное окружение WEB поверх HTTP/3
	WebFacadeHarness harness(proto::http::version_t::HTTP3);
	// Устанавливаем транспорт SCTP SEQPACKET
	harness.transport(event::type_t::SEQPACKET, event::protocol_t::SCTP);
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(10000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер принял тело запроса
	ASSERT_EQ(result.request, "Hello");
	// Проверяем эхо тела ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}
#endif

/**
 * @brief Проверка отказов фасада web-сервера на недействительных вызовах
 *
 * @details Разрушение неизвестного события, прослушивание без события и
 *          повторная инициализация обязаны отказывать предсказуемо
 *
 */
TEST_F(WebFacadeTest, ServerRefusalsOnUnknownEvents){
	// Создаём фасад web-сервера без запуска
	awh::server::web_t server;
	// Разрушение неизвестного события обязано быть безопасным
	server.destroy(424242);
	// Разрушение нулевого события обязано быть безопасным
	server.destroy(0);
	// Прослушивание без инициализированного события обязано отказать
	ASSERT_FALSE(server.listen(100));
	// Инициализируем событие сервера четвёртой версии адресации
	const awh::event::id_t eid = server.init(awh::event::family_t::IPV4, awh::event::type_t::STREAM, awh::event::protocol_t::TCP);
	// Событие сервера обязано быть создано с положительным идентификатором
	ASSERT_GT(eid, 0);
	// Повторная инициализация того же сервера обязана вернуть то же событие
	ASSERT_EQ(server.init(awh::event::family_t::IPV4, awh::event::type_t::STREAM, awh::event::protocol_t::TCP), eid);
	// Разрушение созданного события обязано быть безопасным
	server.destroy(eid);
	// Повторное разрушение снятого события обязано быть безопасным
	server.destroy(eid);
}

/**
 * @brief Проверка отказов фасада web-клиента без соединения
 *
 * @details Синхронные запросы, отправка и закрытие на клиенте без открытого
 *          соединения обязаны отказывать предсказуемо и не висеть
 *
 */
TEST_F(WebFacadeTest, ClientRefusalsWithoutConnection){
	// Создаём фасад web-клиента без соединения
	awh::client::web_t client;
	// Отправка запроса без соединения обязана вернуть нулевой поток
	ASSERT_EQ(client.send(proto::http::method_t::GET, "http://127.0.0.1/", proto::http::headers_t()), 0u);
	// Отправка данных без соединения обязана вернуть нуль
	ASSERT_EQ(client.send("data", 4), 0U);
	// Отправка по неизвестному потоку обязана вернуть нуль
	ASSERT_EQ(client.send(424242, "data", 4), 0U);
	// Закрытие без соединения обязано быть безопасным
	client.close();
}

/**
 * @brief Проверка повторного закрытия web-клиента без соединения
 *
 * @details Повторное закрытие без соединения обязано оставаться безопасным,
 *          а отправка после закрытия обязана вернуть нуль
 *
 */
TEST_F(WebFacadeTest, ClientRepeatedCloseWithoutConnection){
	// Создаём фасад web-клиента без соединения
	awh::client::web_t client;
	// Первое закрытие без соединения обязано быть безопасным
	client.close();
	// Повторное закрытие без соединения обязано быть безопасным
	client.close();
	// Отправка после повторного закрытия обязана вернуть нуль
	ASSERT_EQ(client.send("data", 4), 0U);
	// Третье закрытие без соединения обязано быть безопасным
	client.close();
}

/**
 * @brief Проверка отказа PING HTTP/3 без QUIC-транспорта
 *
 * @details Клиент HTTP/3 поверх TCP обязан отказывать PING, так как
 *          HTTP/3 PING существует только поверх QUIC
 *
 */
TEST_F(WebFacadeTest, Http3PingOverTcpRefused){
	// Создаём фасад web-клиента без соединения
	awh::client::web_t client;
	// PING HTTP/3 без QUIC-транспорта обязан отказать
	ASSERT_FALSE(client.ping(424242));
	// Повторный PING без QUIC-транспорта обязан отказать так же
	ASSERT_FALSE(client.ping(424242));
}


/**
 * @brief Метод проверки отказа сервера на битом HTTP/1-запросе
 *
 * @details Сырой запрос с пустой стартовой строкой обязан завершаться
 *          без события запроса и без успешного ответа, но и без зависания
 *
 */
TEST_F(WebFacadeTest, RawBrokenRequestNoRequestEvent){
	// Создаём интеграционное окружение raw HTTP-запроса
	RawWebHarness harness;
	// Отправляем запрос с пустой стартовой строкой
	harness.execute("\r\nBad: value\r\n\r\n", 8000);
	// Прогон завершается сторожевым таймаутом: сервер ошибку не закрывает соединением
	ASSERT_TRUE(harness.timedOut());
	// Проверяем что событие запроса серверу не приходило
	ASSERT_FALSE(harness.requested());
	// Проверяем что успешного ответа клиент не получил
	ASSERT_FALSE(harness.answered());
}

/**
 * @brief Метод проверки HTTP/1.0-запроса сырым обменом
 *
 * @details Запрос версии HTTP/1.0 обязан разбираться сервером тем же
 *          путём, что и HTTP/1.1, и получать успешный ответ
 *
 */
TEST_F(WebFacadeTest, RawHttp10RequestAccepted){
	// Создаём интеграционное окружение raw HTTP-запроса
	RawWebHarness harness;
	// Отправляем запрос версии HTTP/1.0
	harness.execute("GET /legacy HTTP/1.0\r\nHost: raw.example\r\n\r\n", 8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(harness.timedOut());
	// Проверяем что сервер получил запрос
	ASSERT_TRUE(harness.requested());
	// Проверяем что клиент получил ответ сервера
	ASSERT_TRUE(harness.answered());
	// Проверяем метод запроса
	ASSERT_EQ(harness.method(), proto::http::method_t::GET);
}

/**
 * @brief Метод проверки декодирования тела запроса методом LZ4 поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressLz4RequestHttp1){
	// Создаём интеграционное окружение со сжатым запросом LZ4
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек LZ4 на обеих сторонах
	harness.compressors({compressor::method_t::LZ4});
	// Сжимаем тело запроса встроенным кодеком LZ4 с кодированием lz4
	harness.payload(256);
	// Сжимаем тело запроса встроенным кодеком LZ4 с кодированием lz4
	harness.requestCompressed(compressor::method_t::LZ4, "lz4");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер декодировал блочный фрейм сжатого запроса
	ASSERT_EQ(result.request, std::string(256, 'A'));
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки декодирования тела запроса методом BZIP2 поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressBzip2RequestHttp1){
	// Создаём интеграционное окружение со сжатым запросом BZIP2
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек BZIP2 на обеих сторонах
	harness.compressors({compressor::method_t::BZIP2});
	// Сжимаем тело запроса встроенным кодеком BZIP2 с кодированием bzip2
	harness.requestCompressed(compressor::method_t::BZIP2, "bzip2");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер декодировал тело сжатого запроса
	ASSERT_EQ(result.request, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки декодирования тела запроса методом LZMA поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressLzmaRequestHttp1){
	// Создаём интеграционное окружение со сжатым запросом LZMA
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек LZMA на обеих сторонах
	harness.compressors({compressor::method_t::LZMA});
	// Сжимаем тело запроса встроенным кодеком LZMA с кодированием lzma
	harness.requestCompressed(compressor::method_t::LZMA, "lzma");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер декодировал тело сжатого запроса
	ASSERT_EQ(result.request, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки декодирования тела запроса методом SNAPPY поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressSnappyRequestHttp1){
	// Создаём интеграционное окружение со сжатым запросом SNAPPY
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек SNAPPY на обеих сторонах
	harness.compressors({compressor::method_t::SNAPPY});
	// Сжимаем тело запроса встроенным кодеком SNAPPY с кодированием snappy
	harness.requestCompressed(compressor::method_t::SNAPPY, "snappy");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер декодировал тело сжатого запроса
	ASSERT_EQ(result.request, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки декодирования тела запроса методом LIZARD поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressLizardRequestHttp1){
	// Создаём интеграционное окружение со сжатым запросом LIZARD
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек LIZARD на обеих сторонах
	harness.compressors({compressor::method_t::LIZARD});
	// Сжимаем тело запроса встроенным кодеком LIZARD с кодированием lizard
	harness.payload(256);
	// Сжимаем тело запроса встроенным кодеком LIZARD с кодированием lizard
	harness.requestCompressed(compressor::method_t::LIZARD, "lizard");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер декодировал блочный фрейм сжатого запроса
	ASSERT_EQ(result.request, std::string(256, 'A'));
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки декодирования тела запроса методом DENSITY поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressDensityRequestHttp1){
	// Создаём интеграционное окружение со сжатым запросом DENSITY
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек DENSITY на обеих сторонах
	harness.compressors({compressor::method_t::DENSITY});
	// Сжимаем тело запроса встроенным кодеком DENSITY с кодированием density
	harness.requestCompressed(compressor::method_t::DENSITY, "density");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что сервер декодировал тело сжатого запроса
	ASSERT_EQ(result.request, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки потоковой декомпрессии LZ4 ответа поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressLz4StreamingResponse){
	// Создаём интеграционное окружение со сжатым LZ4 ответом
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек LZ4 на обеих сторонах
	harness.compressors({compressor::method_t::LZ4});
	// Увеличиваем тело обмена для фрейма LZ4
	harness.payload(256);
	// Сжимаем тело ответа вручную кодеком LZ4 с кодированием lz4
	harness.responseCompressed(compressor::method_t::LZ4, "lz4");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем кодирование тела ответа
	ASSERT_EQ(result.encoding, "lz4");
	// Проверяем декодированное тело ответа
	ASSERT_EQ(result.body, std::string(256, 'A'));
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки потоковой декомпрессии LZ4 ответа поверх HTTP/2
 *
 */
TEST_F(WebFacadeTest, CompressLz4StreamingResponseHttp2){
	// Создаём интеграционное окружение HTTP/2 со сжатым LZ4 ответом
	WebFacadeHarness harness(proto::http::version_t::HTTP2);
	// Включаем встроенный кодек LZ4 на обеих сторонах
	harness.compressors({compressor::method_t::LZ4});
	// Увеличиваем тело обмена для фрейма LZ4
	harness.payload(256);
	// Сжимаем тело ответа вручную кодеком LZ4 с кодированием lz4
	harness.responseCompressed(compressor::method_t::LZ4, "lz4");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем кодирование тела ответа
	ASSERT_EQ(result.encoding, "lz4");
	// Проверяем декодированное тело ответа
	ASSERT_EQ(result.body, std::string(256, 'A'));
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки потоковой декомпрессии BZIP2 ответа поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressBzip2StreamingResponse){
	// Создаём интеграционное окружение со сжатым BZIP2 ответом
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек BZIP2 на обеих сторонах
	harness.compressors({compressor::method_t::BZIP2});
	// Сжимаем тело ответа вручную кодеком BZIP2 с кодированием bzip2
	harness.responseCompressed(compressor::method_t::BZIP2, "bzip2");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем кодирование тела ответа
	ASSERT_EQ(result.encoding, "bzip2");
	// Проверяем декодированное тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки потоковой декомпрессии SNAPPY ответа поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressSnappyStreamingResponse){
	// Создаём интеграционное окружение со сжатым SNAPPY ответом
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек SNAPPY на обеих сторонах
	harness.compressors({compressor::method_t::SNAPPY});
	// Сжимаем тело ответа вручную кодеком SNAPPY с кодированием snappy
	harness.responseCompressed(compressor::method_t::SNAPPY, "snappy");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем кодирование тела ответа
	ASSERT_EQ(result.encoding, "snappy");
	// Проверяем декодированное тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки потоковой декомпрессии LZMA ответа поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressLzmaStreamingResponse){
	// Создаём интеграционное окружение со сжатым LZMA ответом
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек LZMA на обеих сторонах
	harness.compressors({compressor::method_t::LZMA});
	// Сжимаем тело ответа вручную кодеком LZMA с кодированием lzma
	harness.responseCompressed(compressor::method_t::LZMA, "lzma");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем кодирование тела ответа
	ASSERT_EQ(result.encoding, "lzma");
	// Проверяем декодированное тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки потоковой декомпрессии LIZARD ответа поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressLizardStreamingResponse){
	// Создаём интеграционное окружение со сжатым LIZARD ответом
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек LIZARD на обеих сторонах
	harness.compressors({compressor::method_t::LIZARD});
	// Увеличиваем тело обмена для фрейма LIZARD
	harness.payload(256);
	// Сжимаем тело ответа вручную кодеком LIZARD с кодированием lizard
	harness.responseCompressed(compressor::method_t::LIZARD, "lizard");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем кодирование тела ответа
	ASSERT_EQ(result.encoding, "lizard");
	// Проверяем декодированное тело ответа целиком
	ASSERT_EQ(result.body, std::string(256, 'A'));
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки потоковой декомпрессии DENSITY ответа поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, CompressDensityStreamingResponse){
	// Создаём интеграционное окружение со сжатым DENSITY ответом
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем встроенный кодек DENSITY на обеих сторонах
	harness.compressors({compressor::method_t::DENSITY});
	// Сжимаем тело ответа вручную кодеком DENSITY с кодированием density
	harness.responseCompressed(compressor::method_t::DENSITY, "density");
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем кодирование тела ответа
	ASSERT_EQ(result.encoding, "density");
	// Проверяем декодированное тело ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки перенаправления между слушателями одного сервера поверх HTTP/1.1
 *
 */
TEST_F(WebFacadeTest, RedirectCrossOriginHttp1SameServer){
	// Создаём интеграционное окружение HTTP/1.1 с перенаправлением на другой origin
	WebFacadeHarness harness(proto::http::version_t::HTTP1_1);
	// Включаем перенаправление 307 на второй слушатель сервера
	harness.crossOrigin(307);
	// Размещаем второй слушатель на том же серверном фасаде
	harness.sameServerListener();
	// Запускаем обмен со сторожевым таймаутом
	const result_t result = harness.execute(8000);
	// Проверяем что прогон не прерван таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем что перенаправление было выполнено
	ASSERT_TRUE(result.redirected);
	// Проверяем что сервер получил оба запроса через разные origin
	ASSERT_EQ(result.requests, 2);
	// Проверяем путь итогового запроса на втором origin
	ASSERT_EQ(result.finalPath, "/final");
	// Проверяем эхо тела итогового ответа
	ASSERT_EQ(result.body, "Hello");
	// Проверяем код успешного ответа второго origin
	ASSERT_EQ(result.code, 200);
}

/**
 * @brief Метод проверки настройки web-сервера без запущенного соединения
 *
 * @details Режим и схема авторизации, версия транспорта, встроенные кодеки
 *          и трейлеры неизвестного соединения обязаны приниматься и отдавать
 *          пустой результат без открытого соединения
 *
 */
TEST_F(WebFacadeTest, ServerWebSettingsWithoutConnection){
	// Создаём фасад web-сервера без запуска
	awh::server::web_t server;
	// Устанавливаем строгий режим проверки учётных данных
	server.mode(proto::http::auth_t::mode_t::STRICT);
	// Повторно устанавливаем совместимый режим проверки учётных данных
	server.mode(proto::http::auth_t::mode_t::SIMPLE);
	// Устанавливаем версию транспорта HTTP/2
	server.version(proto::http::version_t::HTTP2);
	// Возвращаем версию транспорта HTTP/1.1
	server.version(proto::http::version_t::HTTP1_1);
	// Устанавливаем схему авторизации с алгоритмом хэширования
	server.scheme(proto::http::auth_t::type_t::DIGEST, proto::http::auth_t::hash_t::SHA256);
	// Снимаем схему авторизации переключения протокола
	server.scheme(proto::http::auth_t::type_t::NONE, proto::http::auth_t::hash_t::NONE);
	// Устанавливаем встроенные кодеки компрессии тел
	server.compressors({compressor::method_t::GZIP, compressor::method_t::LZ4});
	// Снимаем встроенные кодеки компрессии пустым списком
	server.compressors({});
	// Устанавливаем пустой набор функций обратного вызова
	server.callback(callback_t());
	// Повторно устанавливаем пустой набор функций обратного вызова
	server.callback(callback_t());
	// Трейлеры неизвестного соединения обязаны отсутствовать
	ASSERT_EQ(server.trailers(424242, 7), nullptr);
	// Завершение отправки неизвестного потока обязано отказать
	ASSERT_FALSE(server.sendEnd(424242, 7));
	// Закрытие неизвестного соединения потоком обязано быть безопасным
	server.close(424242, 7, 1000, "bye");
	// Закрытие неизвестного соединения целиком обязано быть безопасным
	server.close(424242, 1000, "bye");
	// Повторное закрытие неизвестного соединения обязано быть безопасным
	server.close(424242, 1000, "bye");
}

/**
 * @brief Метод проверки настройки web-клиента без открытого соединения
 *
 * @details Схема авторизации, версия транспорта, предел перенаправлений и
 *          трейлеры без активного фронта обязаны приниматься и отдавать
 *          пустой результат без открытого соединения
 *
 */
TEST_F(WebFacadeTest, ClientWebSettingsWithoutConnection){
	// Создаём фасад web-клиента без соединения
	awh::client::web_t client;
	// Устанавливаем схему авторизации с алгоритмом хэширования
	client.scheme(proto::http::auth_t::type_t::BEARER, proto::http::auth_t::hash_t::NONE);
	// Снимаем схему авторизации переключения протокола
	client.scheme(proto::http::auth_t::type_t::NONE, proto::http::auth_t::hash_t::NONE);
	// Устанавливаем версию транспорта HTTP/3
	client.version(proto::http::version_t::HTTP3);
	// Возвращаем версию транспорта HTTP/1.1
	client.version(proto::http::version_t::HTTP1_1);
	// Устанавливаем предел автоматических перенаправлений
	client.redirects(5);
	// Снимаем предел автоматических перенаправлений нулём
	client.redirects(0);
	// Устанавливаем исходный предел автоматических перенаправлений
	client.redirects(15);
	// Устанавливаем пустой набор функций обратного вызова
	client.callback(callback_t());
	// Повторно устанавливаем пустой набор функций обратного вызова
	client.callback(callback_t());
	// Трейлеры неизвестного запроса без фронта обязаны отсутствовать
	ASSERT_EQ(client.trailers(424242), nullptr);
	// Повторный запрос трейлеров без фронта обязан так же отсутствовать
	ASSERT_EQ(client.trailers(424242), nullptr);
}

/**
 * @brief Проверка конструкторов web-клиента без соединения
 *
 * @details Клиент, заведённый без доводов, только с шаблоном контекста
 *          и с обоими доводами, обязан создаваться и разрушаться без запущенного
 *          цикла событий, а версии транспорта обязаны читаться исходной
 *
 */
TEST_F(WebFacadeTest, ClientWebCtorFormsSafe){
	// Создаём DNS-резолвер клиента (обязан переживать фасад клиента)
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Создаём web-клиента без доводов
	awh::client::web_t plain;
	// Создаём web-клиента только с шаблоном контекста
	awh::client::web_t withTls(4242);
	// Создаём web-клиента с обоими доводами
	awh::client::web_t withBoth(4242, &dns);
	// Отказ приёма клиента без доводов без соединения обязан быть предсказуемым
	ASSERT_FALSE(plain.recv());
	// Отказ приёма клиента с шаблоном без соединения обязан быть предсказуемым
	ASSERT_FALSE(withTls.recv());
	// Отказ приёма клиента с обоими доводами без соединения обязан быть предсказуемым
	ASSERT_FALSE(withBoth.recv());
}

/**
 * Возвращаем макросы, снятые перед проверками выше
 */
#include "../../../include/sys/macro/restore.hpp"

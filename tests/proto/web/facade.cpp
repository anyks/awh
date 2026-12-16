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
#include "../../../include/unit/notifier.hpp"
#include "../../../include/cryptography/tls/coder.hpp"
#include "../../../include/proto/quic/params.hpp"
#include "../../../include/cryptography/fingerprint.hpp"
#include "../quic/quic.hpp"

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
		/**
		 * @brief Конструктор
		 *
		 */
		explicit Result() noexcept :
		 answered(false), timedOut(false), code(0), body(), request(), method(proto::http::method_t::NONE), requested(false),
		 redirected(false), trailersSeen(false), requests(0), finalMethod(proto::http::method_t::NONE), finalPath(), finalBody(),
		 headersSeen(false), encoding(), trailer(), chunks(0), getters(false), serverGetters(false),
		 ponged(false), pinged(false), serverPonged(false), fingerprint(false), ja3(), snapshot() {}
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
			// Клиентский фасад WEB
			std::unique_ptr <client::web_t> _client;
			// Порт прослушивания сервера
			uint16_t _port;
			// Итоги прогона
			result_t _result;
			// Признак формирования тела ответа с трейлерами
			bool _trailers;
			// Счётчик полученных сервером запросов
			uint8_t _requests;
			// Версия протокола HTTP прогона
			proto::http::version_t _version;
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
			// Токен проверки доступности прогона
			uint64_t _token;
			// Код перенаправления сервера прогона (ноль отключает)
			uint16_t _redirectCode;
			// Признак бесконечного цикла перенаправлений
			bool _redirectLoop;
			// Тело запроса и ответа прогона
			std::string _payload;
			// Признак мультипротокольного режима сервера
			bool _multi;
			// Признак абсолютного адреса запроса
			bool _absolute;
			// Принудительный заголовок кодирования ответа
			std::string _forceEncoding;
			// Предел перенаправлений клиента прогона
			uint8_t _redirectLimit;
			// Список встроенных кодеков компрессии прогона
			vector <compressor::method_t> _compressors;
			// Список произвольных кодирований прогона
			vector <std::string> _codecs;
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
				const std::string uri = (this->_absolute ? ("http://" + this->fmtHost() + "/echo?x=1") : std::string("/echo"));
				// Заголовки запроса
				proto::http::headers_t headers(std::make_unique <proto::http::request_t> (version, proto::http::method_t::POST, uri));
				// Дописываем заголовок адресата
				headers.emplace("Host", fmtHost(), proto::http::headers_t::mode_t::REPLACE);
				// Если задана отправка PING клиентом - отправляем проверку доступности
				if(this->_clientPing)
					// Отправляем PING соединения
					this->_client->ping(this->_token);
				// Если запрос отправляется фиксированным буфером
				if(this->_requestMode == 0)
					// Отправляем запрос с телом
					this->_rid = this->_client->send(headers, this->_payload.data(), this->_payload.size());
				// Если запрос отправляется потоково
				else if(this->_requestMode == 1){
					// Отправляем заголовки запроса
					this->_rid = this->_client->sendHeaders(headers, false);
					// Отправляем первую часть тела запроса
					if(this->_rid > 0)
						// Отправляем первую часть тела
						this->_client->sendData(this->_rid, "Hel", 3, false);
					// Отправляем вторую часть тела с завершением
					if(this->_rid > 0)
						// Отправляем завершающую часть тела
						this->_client->sendData(this->_rid, "lo", 2, true);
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
					headers.emplace("Location", (this->_redirectLoop ? "/echo" : "/final"), proto::http::headers_t::mode_t::REPLACE);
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
				// Иначе ответ вытягивается источником
				} else {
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
				// Проверяем корректность геттеров клиента
				this->_result.getters = (
					(responseHeaders != nullptr) && (responseBody != nullptr) && (responseProvider != nullptr) &&
					(responseProvider->direct == proto::http::direct_t::RESPONSE) &&
					(requestURI.print(uri_t::item_t::REQUEST).compare(0, 5, "/echo") == 0) &&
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
				// Останавливаем клиента
				this->_client->stop();
				// Останавливаем сервер
				this->_server->stop();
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
				// Если заданы контексты безопасности TLS — фасады создаются на них
				if((this->_cts > 0) && (this->_ctl > 0)){
					// Создаём серверный фасад на серверном контексте безопасности
					this->_server = std::make_unique <server::web_t> (this->_cts);
					// Создаём клиентский фасад на транспортном контексте безопасности
					this->_client = std::make_unique <client::web_t> (tls::coder::transport(this->_ctl));
					// Создаём событие сервера потокового транспорта TCP
					this->_server->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Если транспорт QUIC — фасады создаются на контекстах безопасности TLS
				} else if(this->_version == proto::http::version_t::HTTP3){
					// Создаём серверный фасад на серверном контексте безопасности
					this->_server = std::make_unique <server::web_t> (this->_security->context(awh::proto::quic::endpoint_t::SERVER));
					// Создаём клиентский фасад на клиентском контексте безопасности
					this->_client = std::make_unique <client::web_t> (awh::tls::coder::transport(this->_security->context(awh::proto::quic::endpoint_t::CLIENT)));
					// Устанавливаем транспортные параметры соединений QUIC серверу
					this->_server->params(this->makeParams());
					// Устанавливаем транспортные параметры соединения QUIC клиенту
					this->_client->params(this->makeParams());
					// Создаём событие сервера транспорта QUIC
					this->_server->init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::QUIC);
				// Иначе фасады создаются поверх потокового транспорта TCP
				} else {
					// Создаём серверный фасад WEB
					this->_server = std::make_unique <server::web_t> ();
					// Создаём клиентский фасад WEB
					this->_client = std::make_unique <client::web_t> ();
					// Создаём событие сервера потокового транспорта TCP
					this->_server->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				}
				// Устанавливаем хост сервера на локальной петле
				this->_server->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания сервера
				this->_server->setPort(this->_port);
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
				// Регистрируем коллбэк принятого сервером тела запроса
				this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &WebFacadeHarness::serverBody, this, _1, _2, _3, _4, _5);
				// Регистрируем коллбэк завершения запроса сервером
				this->_server->on <void (const event::id_t, const uint64_t)> ("complete", &WebFacadeHarness::serverComplete, this, _1, _2);
				// Создаём событие клиента транспорта прогона
				if(this->_version == proto::http::version_t::HTTP3)
					// Создаём событие клиента транспорта QUIC
					this->_client->init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::QUIC);
				else
					// Создаём событие клиента потокового транспорта TCP
					this->_client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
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
					}, [encoding](const std::string_view, const void * buffer, const size_t size, vector <uint8_t> & result) noexcept -> bool {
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
				// Регистрируем коллбэк трейлеров ответа сервера
				this->_client->on <void (const uint64_t, const proto::http::headers_t &)> ("trailers", &WebFacadeHarness::clientTrailers, this, _1, _2);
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
			 * @brief Метод установки принудительного заголовка кодирования ответа
			 *
			 * @param encoding имя кодирования
			 *
			 */
			void forceEncoding(const std::string_view encoding) noexcept {
				// Запоминаем принудительный заголовок кодирования ответа
				this->_forceEncoding = std::string(encoding);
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
			 * @brief Конструктор
			 *
			 */
			explicit WebFacadeHarness(const proto::http::version_t version = proto::http::version_t::HTTP1_1, QuicSecurity * security = nullptr, const proto::http::auth_t::type_t scheme = proto::http::auth_t::type_t::NONE, const proto::http::auth_t::hash_t hash = proto::http::auth_t::hash_t::SHA256, const tls::coder::id_t cts = 0, const tls::coder::id_t ctl = 0) noexcept : _notifier(), _watchdog(0), _server(), _client(), _port(0), _result(), _trailers(false), _requests(0), _version(version), _security(security), _requestMode(0), _responseMode(0), _rid(0), _clientPing(false), _serverPing(false), _serverPingSent(false), _token(42), _redirectCode(0), _redirectLoop(false), _payload("Hello"), _multi(false), _absolute(false), _forceEncoding(), _redirectLimit(15), _scheme(scheme), _hash(hash), _cts(cts), _ctl(ctl), _browserFid(0), _compressors(), _codecs() {}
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
	tls::coder::fingerprint(&store);
	// Создаём контекст безопасности сервера для TCP
	const tls::coder::id_t cts = tls::coder::context(event::node_t::SERVER, event::protocol_t::TCP);
	// Устанавливаем сертификат тестового сервера
	tls::coder::certificate(cts, "../sh/certificates/server/cert.pem");
	// Устанавливаем приватный ключ тестового сервера
	tls::coder::privateKey(cts, "../sh/certificates/server/key.pem");
	// Снимаем проверку имени сервера на серверном узле
	tls::coder::validateServerNameIndication(cts, false);
	// Устанавливаем ALPN протокола HTTP/1.1 серверу
	tls::coder::alpn(cts, {tls::coder::alpn_t{0, "http/1.1"}});
	// Создаём контекст безопасности клиента для TCP
	const tls::coder::id_t ctl = tls::coder::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Устанавливаем доменное имя удалённого узла
	tls::coder::serverNameIndication(ctl, "localhost");
	// Устанавливаем доверенный центр сертификации тестового узла
	tls::coder::ca(ctl, "../sh/certificates/ca.pem");
	// Снимаем проверку имени сервера на клиентском узле
	tls::coder::validateServerNameIndication(ctl, false);
	// Устанавливаем ALPN протокола HTTP/1.1 клиенту
	tls::coder::alpn(ctl, {tls::coder::alpn_t{0, "http/1.1"}});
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
	// Создаём склад отпечатков для установки браузерного шаблона
	awh::fingerprint::Store installed;
	// Загружаем снятый профиль отпечатка из двоичного снимка
	awh::fingerprint::profile_t loaded;
	// Проверяем загрузку профиля из снимка
	ASSERT_TRUE(awh::fingerprint::load(result.snapshot.data(), result.snapshot.size(), loaded));
	// Добавляем профиль в склад отпечатков
	const uint8_t fid = installed.add(loaded);
	// Проверяем что профиль склада получил опознаватель
	ASSERT_NE(fid, static_cast <uint8_t> (0));
	// Устанавливаем склад отпечатков для кодера TLS
	tls::coder::fingerprint(&installed);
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
}

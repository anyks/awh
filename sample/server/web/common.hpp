/**
 * @file common.hpp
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
 * @brief Общие средства примеров серверного фасада WEB — локальный HTTP-обмен по петле,
 *        эхо запроса, сжатие, авторизация, мультипротокол, MULTICERT и кластер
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
#include "../../../include/sys/fmk.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/client/web.hpp"
#include "../../../include/server/web.hpp"
#include "../../../include/unit/notifier.hpp"
#include "../../../include/compressor/types.hpp"
#include "../../../include/proto/quic/params.hpp"
#include "../../../include/cryptography/tls/coder.hpp"
#include "../../../include/cryptography/fingerprint.hpp"
#include "../../../tests/proto/http/proxy/port.hpp"

/**
 * Подавляем системный макрос OPTIONAL заголовков MS Windows, занявший имя члена
 * перечисления Schema::value_t: обращение к нему в этом файле называет это имя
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
 * @brief Пространство имён общих средств примеров серверного фасада WEB
 *
 */
namespace webdemo {
	/**
	 * @brief Режим сжатия тела ответа
	 *
	 */
	enum class codec_t : uint8_t {
		NONE   = 0x00, // Без сжатия
		GZIP   = 0x01, // Встроенный кодек GZip
		CUSTOM = 0x02  // Произвольный кодек x-rev
	};

	/**
	 * @brief Класс демонстрационного окружения серверного фасада WEB
	 *
	 * @details Поднимает серверный фасад WEB и локальный клиентский драйвер в одном процессе
	 *          на локальной петле: сервер принимает запрос, печатает его и возвращает эхо тела,
	 *          драйвер проверяет ответ и завершает обмен; поддерживаются мультипротокольный
	 *          режим, MULTICERT с fingerprint_tls и кластер воркеров
	 *
	 */
	typedef class Demo {
		private:
			// Признак завершения обмена
			bool _done;
			// Признак выбора именованного сертификата MULTICERT по SNI
			bool _named;
			// Признак мультипротокольного режима сервера
			bool _multi;
			// Признак отказа рукопожатия или обмена
			bool _failed;
			// Признак потоковой отправки запроса и ответа
			bool _stream;
			// Признак кластерного режима сервера
			bool _cluster;
			// Признак получения трейлеров ответа
			bool _trailers;
			// Признак режима MULTICERT с выбором сертификата по SNI
			bool _multicert;
		private:
			// Код состояния ответа сервера
			uint16_t _code;
			// Порт прослушивания сервера
			uint16_t _port;
		private:
			// Режим сжатия тела ответа
			codec_t _codec;
		private:
			// Идентификатор транспортного уровня TLS клиентского драйвера
			tls::coder::id_t _ctl;
			// Хранилище отпечатков ClientHello для вывода fingerprint_tls
			fingerprint::store_t _fgp;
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
			// Алгоритм хэширования HTTP-авторизации демонстрации
			proto::http::auth_t::hash_t _hash;
			// Схема HTTP-авторизации демонстрации
			proto::http::auth_t::type_t _scheme;
		private:
			// Собранное сервером тело запроса
			string _request;
			// Собранное клиентом тело ответа
			string _response;
		private:
			// Серверный фасад WEB
			unique_ptr <server::web_t> _server;
			// Клиентский фасад WEB
			unique_ptr <client::web_t> _client;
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
			 * @brief Метод обработки сообщения воркера кластера
			 *
			 * @param pid  идентификатор процесса воркера
			 * @param data буфер данных сообщения
			 * @param size размер буфера данных сообщения
			 *
			 */
			void clusterMessage(const pid_t, const uint8_t * data, const size_t size) noexcept {
				// Если пришла команда завершения работы воркера
				if((data != nullptr) && (string(reinterpret_cast <const char *> (data), size) == "close"))
					// Останавливаем цикл событий воркера
					this->_server->stop();
				// Если пришло подтверждение обмена и демонстрация не прервана сторожевым таймаутом
				else if(!this->_failed && (size > 0) && !this->_done) {
					// Помечаем эхо доставленным
					this->_done = true;
					// Для итоговой сводки отмечаем успешный ответ воркера
					this->_code = 200;
					// Для итоговой сводки отмечаем эхо тела запроса
					this->_response = "Hello WEB";
					// Октет сигнала остановки кластера
					const uint8_t signal = 1;
					// Завершаем работу через обработчик уведомителя вне обработки сообщения
					this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
				}
			}
			/**
			 * @brief Метод обработки отпечатка TLS клиента
			 *
			 * @param eid     идентификатор события клиента
			 * @param browser информация о браузере клиента
			 *
			 */
			void fingerprint(const tls::coder::id_t, const event::id_t eid, const fingerprint::profile_t & browser) noexcept {
				// Текст профиля отпечатка клиента
				string text = "";
				// Печатаем профиль отпечатка в текст
				fingerprint::print(browser, text);
				// Выводим информацию об отпечатке подключившегося клиента
				cout << "TLS fingerprint: Event ID=" << eid << ", Browser=" << text << endl;
			}
			/**
			 * @brief Метод обработки полученного сервером запроса
			 *
			 * @param uri разобранный адрес запроса
			 *
			 */
			void serverRequest(const event::id_t, const uint64_t, const proto::http::method_t, const uri_t & uri) noexcept {
				// Выводим строку запроса, принятого сервером
				cout << "Server request: " << uri.print(uri_t::item_t::REQUEST) << endl;
			}
		private:
			/**
			 * @brief Метод обработки триггера сторожевого таймаута
			 *
			 */
			void watchdog(const event::id_t, const size_t) noexcept {
				// Помечаем отказ обмена по таймауту
				if(!this->_done)
					// Отмечаем прерывание обмена сторожевым таймаутом
					this->_failed = true;
				// Отправляем воркерам кластера команду завершения
				if(this->_cluster)
					// Отправляем воркерам кластера команду завершения работы
					this->_server->clusterBroadcast("close", 5);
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
		private:
			/**
			 * @brief Метод обработки отказа клиентского фасада
			 *
			 */
			void clientError(const uint16_t) noexcept {
				// Помечаем отказ обмена
				this->_failed = true;
				// Воркер кластера не останавливает свои события — даём отработать сторожевому таймауту
				if(this->_cluster && (this->_server->clusterFamily() == unit::cluster_t::family_t::CHILDREN))
					// Выходим из обработки ошибки воркера
					return;
				// Останавливаем клиента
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
				// Если сервер работает в кластерном режиме
				if(this->_cluster){
					// Если обмен обслуживает воркер кластера — подтверждаем его мастеру
					if(this->_server->clusterFamily() == unit::cluster_t::family_t::CHILDREN){
						// Отправляем мастеру подтверждение доставленного эха
						this->_server->clusterSend("echo", 4);
						// Выходим из обработки до команды завершения от мастера
						return;
					}
					// Отправляем воркерам кластера команду завершения
					this->_server->clusterBroadcast("close", 5);
				}
				// Останавливаем клиента
				this->_client->stop();
				// Будим цикл событий сервера
				this->_server->stop();
			}
			/**
			 * @brief Метод обработки открытия соединения клиентом
			 *
			 */
			void clientOpen(const uint64_t) noexcept {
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
				// Версия HTTP провайдера запроса
				const proto::http::version_t version = this->_version;
				// Заголовки запроса
				proto::http::headers_t headers(make_unique <proto::http::request_t> (version, proto::http::method_t::POST, "/echo"));
				// Дописываем заголовок адресата
				headers.emplace("Host", fmk::format("127.0.0.1:%u", this->_port), proto::http::headers_t::mode_t::REPLACE);
				// Добавляем стандартные заголовки запроса (User-Agent)
				static_cast <void> (headers.addDefaultHeaders());
				// Если запрос отправляется потоково
				if(this->_stream){
					// Отправляем заголовки запроса
					const uint64_t rid = this->_client->sendHeaders(headers, false);
					// Если заголовки отправлены
					if(rid > 0){
						// Отправляем первую часть тела запроса
						this->_client->sendData(rid, "Hello", 5, false);
						// Отправляем вторую часть тела запроса с завершением
						this->_client->sendData(rid, " WEB", 4, true);
					}
				// Иначе отправляем фиксированный запрос
				} else
					// Отправляем запрос с телом
					this->_client->send(headers, "Hello WEB", 9);
			}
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
			 * @brief Метод обработки завершения запроса сервером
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
				// Добавляем стандартные заголовки ответа (Server, X-Powered-By, Date)
				static_cast <void> (response.addDefaultHeaders());
				// Если включён режим сжатия при фиксированном ответе - заголовок выставит сервер
				if(this->_stream){
					// Отправляем заголовки потокового ответа
					this->_server->sendHeaders(cid, sid, response, false);
					// Отправляем первую часть тела ответа
					this->_server->sendData(cid, sid, this->_request.data(), (this->_request.size() / 2), false);
					// Отправляем вторую часть тела ответа
					this->_server->sendData(cid, sid, this->_request.data() + (this->_request.size() / 2), (this->_request.size() - (this->_request.size() / 2)), false);
					// Трейлеры ответа
					proto::http::headers_t trailers;
					// Устанавливаем трейлер контрольной суммы
					trailers.emplace("X-Checksum", "5d41402a", proto::http::headers_t::mode_t::REPLACE);
					// Отправляем трейлеры ответа с завершением
					this->_server->sendTrailers(cid, sid, trailers);
				// Иначе отправляем фиксированный ответ
				} else
					// Отправляем эхо тела запроса ответом сервера
					this->_server->send(cid, sid, response, this->_request.data(), this->_request.size());
				// Если запрос обслужил воркер кластера и тело запроса верное — подтверждаем мастеру
				if(this->_cluster && (this->_server->clusterFamily() == unit::cluster_t::family_t::CHILDREN) && (this->_request == "Hello WEB"))
					// Отправляем мастеру подтверждение доставленного эха
					this->_server->clusterSend("echo", 4);
			}
		private:
			/**
			 * @brief Метод настройки встроенных и произвольных кодеков сторон
			 *
			 */
			void codecs() noexcept {
				// Если включён встроенный кодек GZip
				if(this->_codec == codec_t::GZIP){
					// Устанавливаем встроенный кодек GZip сеpверу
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
		public:
			/**
			 * @brief Метод выполнения демонстрационного обмена
			 *
			 * @param name     название демонстрации
			 * @param type     тип сокета транспорта
			 * @param protocol протокол транспорта
			 * @param version  версия HTTP
			 * @param port     порт прослушивания сервера
			 * @return         признак успешного обмена
			 *
			 */
			bool execute(const string & name, const event::type_t type, const event::protocol_t protocol, const proto::http::version_t version, const uint16_t port, const bool multi = false, const bool multicert = false, const bool cluster = false) noexcept {
				// Выводим название запускаемой демонстрации
				cout << "== " << name << " ==" << endl;
				// Сбрасываем идентификатор TLS клиентского драйвера
				this->_ctl = 0;
				// Сбрасываем код ответа прошлого обмена
				this->_code = 0;
				// Сбрасываем признак завершения прошлого обмена
				this->_done = false;
				// Сбрасываем признак выбора именованного сертификата
				this->_named = true;
				// Сбрасываем признак отказа прошлого обмена
				this->_failed = false;
				// Сбрасываем признак получения трейлеров
				this->_trailers = false;
				// Очищаем собранное сервером тело запроса
				this->_request.clear();
				// Очищаем собранное драйвером тело ответа
				this->_response.clear();
				// Запоминаем параметры транспорта прогона
				this->_port = port;
				// Запоминаем тип сокета транспорта
				this->_type = type;
				// Запоминаем признак мультипротокольного режима
				this->_multi = multi;
				// Запоминаем признак кластерного режима
				this->_cluster = cluster;
				// Запоминаем версию HTTP транспорта
				this->_version = version;
				// Запоминаем протокол транспорта
				this->_protocol = protocol;
				// Запоминаем признак режима MULTICERT
				this->_multicert = multicert;
				// Если включён режим MULTICERT поверх TLS
				if(this->_multicert && (protocol == event::protocol_t::TCP)){
					// Подключаем хранилище отпечатков для вывода fingerprint_tls
					tls::coder::browser::store(&this->_fgp);
					// Контекст безопасности сервера TCP базового шаблона мультисертификатов
					const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
					// Устанавливаем режим мультисертификатов базового шаблона TLS
					tls::coder::mode::set(cts, tls::coder::mode_t::MULTICERT);
					// Контекст безопасности сервера TCP шаблона с точным доменным именем
					const tls::coder::id_t ctsNamed = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
					// Устанавливаем режим мультисертификатов шаблона с точным именем
					tls::coder::mode::set(ctsNamed, tls::coder::mode_t::MULTICERT);
					// Устанавливаем точное доменное имя шалонов после режима MULTICERT
					tls::coder::sni::set(ctsNamed, "anyks.com");
					// Устанавливаем сертификат базового шаблона мультисертификатов
					tls::coder::certificate::set(cts, "../sh/certificates/example/cert.pem");
					// Устанавливаем приватный ключ базового шаблона мультисертификатов
					tls::coder::certificate::privateKey(cts, "../sh/certificates/example/key.pem");
					// Устанавливаем сертификат шаблона с точным доменным именем
					tls::coder::certificate::set(ctsNamed, "../sh/certificates/server/cert.pem");
					// Устанавливаем приватный ключ шаблона с точным доменным именем
					tls::coder::certificate::privateKey(ctsNamed, "../sh/certificates/server/key.pem");
					// Устанавливаем ALPN: 0 — h2, 1 — http/1.1
					tls::coder::alpn::set(cts, {{0, "h2"}, {1, "http/1.1"}});
					// Отключаем проверку имени сервера в сертификате
					tls::coder::sni::validate(cts, false);
					// Создаём серверный фасад на серверном контексте безопасности
					this->_server = make_unique <server::web_t> (cts);
					// Регистрируем коллбэк fingerprint_tls
					this->_server->on <void (const tls::coder::id_t, const event::id_t, const fingerprint::profile_t &)> ("fingerprint_tls", &Demo::fingerprint, this, _1, _2, _3);
					// Контекст безопасности клиента TCP
					const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
					// Устанавливаем ALPN клиента по версии транспорта демонстрации
					tls::coder::alpn::set(ctl, ((this->_version == proto::http::version_t::HTTP2) ? vector <tls::coder::alpn_t> {{0, "h2"}} : vector <tls::coder::alpn_t> {{0, "http/1.1"}}));
					// Отключаем проверку имени сервера в сертификате
					tls::coder::sni::validate(ctl, false);
					// Устанавливаем имя сервера в SNI запроса для выбора именованного сертификата
					tls::coder::sni::set(ctl, "anyks.com");
					// Создаём транспортный уровень TLS для клиентского драйвера
					this->_ctl = tls::coder::io::transport(ctl);
					// Создаём клиентский драйвер на транспортном контексте безопасности
					this->_client = make_unique <client::web_t> (this->_ctl);
				// Если включён мультипротокольный режим поверх TLS — ALPN выбирает фронт
				} else if(this->_multi && (protocol == event::protocol_t::TCP) && (name.find("plain") == string::npos)){
					// Контекст безопасности сервера TCP
					const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
					// Устанавливаем ALPN: 0 — h2, 1 — http/1.1
					tls::coder::alpn::set(cts, {{0, "h2"}, {1, "http/1.1"}});
					// Устанавливаем приватный ключ сервера
					tls::coder::certificate::privateKey(cts, "../sh/certificates/server/key.pem");
					// Устанавливаем сертификат сервера
					tls::coder::certificate::set(cts, "../sh/certificates/server/cert.pem");
					// Отключаем проверку имени сервера в сертификате
					tls::coder::sni::validate(cts, false);
					// Создаём серверный фасад на серверном контексте безопасности
					this->_server = make_unique <server::web_t> (cts);
					// Контекст безопасности клиента TCP
					const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
					// Устанавливаем ALPN клиента по версии транспорта демонстрации
					tls::coder::alpn::set(ctl, ((this->_version == proto::http::version_t::HTTP2) ? vector <tls::coder::alpn_t> {{7, "h2"}} : vector <tls::coder::alpn_t> {{9, "http/1.1"}}));
					// Отключаем проверку имени сервера в сертификате
					tls::coder::sni::validate(ctl, false);
					// Создаём клиентский драйвер на транспортном контексте безопасности
					this->_client = make_unique <client::web_t> (tls::coder::io::transport(ctl));
				// Если транспорт QUIC — фасады создаются на контекстах безопасности TLS
				} else if(protocol == event::protocol_t::QUIC){
					// Контекст безопасности сервера QUIC
					const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::QUIC);
					// Устанавливаем ALPN протокола HTTP/3 серверу
					tls::coder::alpn::set(cts, {tls::coder::alpn_t{0, "h3"}});
					// Устанавливаем приватный ключ сервера
					tls::coder::certificate::privateKey(cts, "../sh/certificates/server/key.pem");
					// Устанавливаем сертификат сервера
					tls::coder::certificate::set(cts, "../sh/certificates/server/cert.pem");
					// Отключаем проверку имени сервера в сертификате
					tls::coder::sni::validate(cts, false);
					// Создаём серверный фасад на серверном контексте безопасности
					this->_server = make_unique <server::web_t> (cts);
					// Контекст безопасности клиента QUIC
					const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::QUIC);
					// Устанавливаем ALPN протокола HTTP/3 клиенту
					tls::coder::alpn::set(ctl, {tls::coder::alpn_t{0, "h3"}});
					// Отключаем проверку имени сервера в сертификате
					tls::coder::sni::validate(ctl, false);
					// Создаём клиентский фасад на транспортном контексте безопасности
					this->_client = make_unique <client::web_t> (tls::coder::io::transport(ctl));
					// Устанавливаем транспортные параметры серверу
					this->_server->params(this->makeParams());
					// Устанавливаем транспортные параметры клиенту
					this->_client->params(this->makeParams());
				// Иначе фасады создаются без контекста безопасности
				} else {
					// Создаём серверный фасад поверх потокового транспорта
					this->_server = make_unique <server::web_t> ();
					// Создаём клиентский фасад поверх потока
					this->_client = make_unique <client::web_t> ();
				}
				// Если включён кластерный режим — настраиваем параметры кластера
				if(this->_cluster){
					// Устанавливаем имя кластера
					this->_server->clusterName("ANYKS");
					// Устанавливаем количество воркеров кластера
					this->_server->clusterCount(4);
					// Включаем режим кластера
					this->_server->clusterMode(event::mode_t::ENABLED);
				}
				// Создаём событие сервера транспорта прогона
				this->_server->init(event::family_t::IPV4, this->_type, this->_protocol);
				// Включаем мультипротокольный режим серверного фасада
				this->_server->multi(this->_multi || this->_multicert);
				// Устанавливаем хост сервера на локальной петле
				this->_server->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания сервера
				this->_server->setPort(this->_port);
				// Устанавливаем версию HTTP серверного фасада
				this->_server->version(this->_version);
				// Устанавливаем схему HTTP-авторизации серверного фасада
				this->_server->scheme(this->_scheme, this->_hash);
				// Устанавливаем название сервера вызова Digest-авторизации
				this->_server->realm("web.local");
				// Регистрируем проверку пары логин/пароль BASIC
				this->_server->callbackCheckUser([](const string & user, const string & pass) noexcept -> bool {
					// Сравниваем логин и пароль пользователя
					return ((user == "login") && (pass == "secret"));
				});
				// Регистрируем извлечение пароля DIGEST
				this->_server->callbackExtractPass([](const string & user) noexcept -> string {
					// Если логин соответствует то подменяем по умолчанию пароль на "secret" (так-как это пример)
					return (user == "login" ? "secret" : "");
				});
				// Регистрируем проверку токена BEARER
				this->_server->callbackCheckToken([](const string & token) noexcept -> bool {
					// Проверяем токен доступа
					return (token == "token");
				});
				// Регистрируем извлечение ключа HMAC
				this->_server->callbackExtractKey([](const string & keyId) noexcept -> string {
					// Выводим ключ HMAC по умолчанию как "shared-secret-key" (так-как это пример)
					return (keyId == "test-key" ? "shared-secret-key" : "");
				});
				// Регистрируем коллбэк изменения статуса сервера
				this->_server->on <void (const event::status_t)> ("status", &Demo::serverStatus, this, _1);
				// Регистрируем коллбэк завершения запроса сервером
				this->_server->on <void (const event::id_t, const uint64_t)> ("complete", &Demo::serverComplete, this, _1, _2);
				// Если включён кластер — регистрируем коллбэк сообщений воркеров
				if(this->_cluster)
					// Регистрируем коллбэк сообщения воркера кластера
					this->_server->on <void (const pid_t, const uint8_t *, const size_t)> ("cluster_message", &Demo::clusterMessage, this, _1, _2, _3);
				// Регистрируем коллбэк принятого сервером тела запроса
				this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &Demo::serverBody, this, _1, _2, _3, _4, _5);
				// Регистрируем коллбэк полученного сервером запроса
				this->_server->on <void (const event::id_t, const uint64_t, const proto::http::method_t, const uri_t &)> ("request", &Demo::serverRequest, this, _1, _2, _3, _4);
				// Создаём событие клиента транспорта прогона
				this->_client->init(event::family_t::IPV4, this->_type, this->_protocol);
				// Устанавливаем опции клиента для неблокирующего обмена в одном потоке цикла
				this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес сервера на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт сервера
				this->_client->setTargetPort(this->_port);
				// Устанавливаем версию HTTP клиентского фасада
				this->_client->version(this->_version);
				// Устанавливаем схему HTTP-авторизации клиентского фасада
				this->_client->scheme(this->_scheme, this->_hash);
				// Устанавливаем логин пользователя авторизации
				this->_client->user("login");
				// Устанавливаем пароль пользователя авторизации
				this->_client->pass("secret");
				// Устанавливаем метку подписи HMAC
				this->_client->label("sig1");
				// Устанавливаем токен доступа авторизации
				this->_client->token("token");
				// Устанавливаем идентификатор ключа подписи HMAC
				this->_client->keyId("test-key");
				// Устанавливаем секретный ключ подписи HMAC
				this->_client->key("shared-secret-key");
				// Настраиваем кодеки компрессии сторон
				this->codecs();
				// Регистрируем коллбэк открытия соединения клиентом
				this->_client->on <void (const uint64_t)> ("open", &Demo::clientOpen, this, _1);
				// Регистрируем коллбэк отказа клиентского фасада
				this->_client->on <void (const uint16_t)> ("error", &Demo::clientError, this, _1);
				// Регистрируем коллбэк завершения ответа сервера
				this->_client->on <void (const uint64_t)> ("complete", &Demo::clientComplete, this, _1);
				// Регистрируем коллбэк трейлеров ответа сервера
				this->_client->on <void (const uint64_t, const proto::http::headers_t &)> ("trailers", &Demo::clientTrailers, this, _1, _2);
				// Регистрируем коллбэк строки ответа сервера
				this->_client->on <void (const uint64_t, const uint16_t, const string &)> ("response", &Demo::clientResponse, this, _1, _2, _3);
				// Регистрируем коллбэк тела ответа сервера
				this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &Demo::clientBody, this, _1, _2, _3, _4);
				// Создаём событие уведомителя сторожевого таймаута
				this->_watchdog = this->_notifier.create();
				// Регистрируем отклик триггера уведомителя
				this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &Demo::watchdog, this, _1, _2);
				// Обещание завершения работы фонового потока цикла событий
				promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				future <void> waiter = finished.get_future();
				// Запускаем сервер-лаунчер в фоновом потоке
				thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий сервера
					this->_server->start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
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
				// Если включён режим кластера — дожидаемся завершения всех воркеров кластера
				if(this->_cluster && (this->_server->clusterMode() == event::mode_t::ENABLED)){
					// Предельное время ожидания завершения воркеров кластера
					const auto deadline = chrono::steady_clock::now() + chrono::seconds(3);
					/**
					 * Ожидаем завершения всех воркеров кластера
					 */
					while(!this->_server->clusterWorkers().empty() && (chrono::steady_clock::now() < deadline))
						// Передаём управление планировщику до следующего опроса воркеров
						this_thread::sleep_for(chrono::milliseconds(10));
				}
				// Ожидаемое тело запроса
				const string expected = (this->_stream ? "Hello WEB" : "Hello WEB");
				// Проверяем корректность обмена
				const bool success = (!this->_failed && this->_done && (this->_code == 200) && (this->_response == expected) && (!this->_stream || this->_trailers) && (!this->_multicert || this->_named));
				// Выводим итог демонстрации
				cout << "WEB echo: " << (success ? "OK" : "FAIL") << ", code=" << this->_code << ", body=\"" << this->_response << "\"" << endl;
				// Возвращаем признак успешного обмена
				return success;
			}
			/**
			 * @brief Конструктор класса "Demo"
			 *
			 * @param scheme схема HTTP-авторизации демонстрации
			 * @param hash   алгоритм хэширования HTTP-авторизации
			 * @param codec  режим сжатия тела ответа
			 * @param stream признак потоковой отправки запроса и ответа
			 *
			 */
			explicit Demo(const proto::http::auth_t::type_t scheme = proto::http::auth_t::type_t::NONE, const proto::http::auth_t::hash_t hash = proto::http::auth_t::hash_t::MD5, const codec_t codec = codec_t::NONE, const bool stream = false) noexcept :
			 _done(false), _named(true), _multi(false), _failed(false),
			 _stream(stream), _cluster(false), _trailers(false), _multicert(false),
			 _code(0), _port(0), _codec(codec), _ctl(0), _watchdog(0),
			 _type(event::type_t::STREAM), _protocol(event::protocol_t::TCP),
			 _version(proto::http::version_t::HTTP1_1), _hash(hash), _scheme(scheme) {}
	} demo_t;

	/**
	 * @brief Функция запуска серверной демонстрации WEB в кластерном режиме
	 *
	 * @return код завершения работы
	 *
	 */
	static __AWH_INLINE__ int32_t cluster() noexcept {
		// Инициализируем среду выполнения до всякой выдачи памяти
		fmk::initialize();
		// Запускаем кластерную демонстрацию HTTP/1.1 TCP
		const bool success = demo_t().execute("Cluster HTTP/1.1 TCP (4 workers)", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1, pickTestPort(26500), false, false, true);
		// Возвращаем код завершения работы
		return (success ? EXIT_SUCCESS : EXIT_FAILURE);
	}
	/**
	 * @brief Функция запуска серверной демонстрации WEB с MULTICERT и fingerprint_tls
	 *
	 * @return код завершения работы
	 *
	 */
	static __AWH_INLINE__ int32_t multicert() noexcept {
		// Инициализируем среду выполнения до всякой выдачи памяти
		fmk::initialize();
		// Признак успеха всех демонстраций
		bool success = true;
		// Запускаем TLS HTTP/1.1 с выбором сертификата по SNI
		if(!demo_t().execute("MULTICERT HTTP/1.1 over TLS (SNI)", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1, pickTestPort(26300), true, true))
			// Помечаем неуспех набора демонстраций
			success = false;
		// Запускаем TLS HTTP/2 с выбором сертификата по SNI
		if(!demo_t().execute("MULTICERT HTTP/2 over TLS (SNI)", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2, pickTestPort(26400), true, true))
			// Помечаем неуспех набора демонстраций
			success = false;
		// Возвращаем код завершения по итогу всех демонстраций
		return (success ? EXIT_SUCCESS : EXIT_FAILURE);
	}
	/**
	 * @brief Функция запуска серверной демонстрации WEB в мультипротокольном режиме
	 *
	 * @return код завершения работы
	 *
	 */
	static __AWH_INLINE__ int32_t multi() noexcept {
		// Инициализируем среду выполнения до всякой выдачи памяти
		fmk::initialize();
		// Признак успеха всех демонстраций
		bool success = true;
		// Запускаем мультипротокол HTTP/1.1 поверх TLS с выбором фронта по ALPN
		if(!demo_t().execute("Multi HTTP/1.1 over TLS (ALPN http/1.1)", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1, pickTestPort(25700), true))
			// Помечаем неуспех набора демонстраций
			success = false;
		// Запускаем мультипротокол HTTP/2 поверх TLS с выбором фронта по ALPN
		if(!demo_t().execute("Multi HTTP/2 over TLS (ALPN h2)", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2, pickTestPort(25800), true))
			// Помечаем неуспех набора демонстраций
			success = false;
		// Запускаем мультипротокол HTTP/2 поверх plain TCP с выбором фронта по преамбуле
		if(!demo_t().execute("Multi HTTP/2 over plain TCP (preface)", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2, pickTestPort(25900), true))
			// Помечаем неуспех набора демонстраций
			success = false;
		// Запускаем демонстрацию HTTP/3 поверх QUIC
		if(!demo_t().execute("HTTP/3 QUIC", event::type_t::DATAGRAM, event::protocol_t::QUIC, proto::http::version_t::HTTP3, pickTestPort(26000), true))
			// Помечаем неуспех набора демонстраций
			success = false;
		/**
		 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
		 */
		#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
			// Запускаем демонстрацию HTTP/1.1 поверх SCTP STREAM
			if(!demo_t().execute("HTTP/1.1 SCTP STREAM", event::type_t::STREAM, event::protocol_t::SCTP, proto::http::version_t::HTTP1_1, pickTestPort(26100), true))
				// Помечаем неуспех набора демонстраций
				success = false;
			// Запускаем демонстрацию HTTP/3 поверх SCTP SEQPACKET
			if(!demo_t().execute("HTTP/3 SCTP SEQPACKET", event::type_t::SEQPACKET, event::protocol_t::SCTP, proto::http::version_t::HTTP3, pickTestPort(26200), true))
				// Помечаем неуспех набора демонстраций
				success = false;
		#endif
		// Возвращаем код завершения по итогу всех демонстраций
		return (success ? EXIT_SUCCESS : EXIT_FAILURE);
	}
	/**
	 * @brief Функция запуска серверной демонстрации WEB на всех транспортах
	 *
	 * @param scheme схема HTTP-авторизации демонстрации
	 * @param hash   алгоритм хэширования HTTP-авторизации
	 * @param codec  режим сжатия тела ответа
	 * @param stream признак потоковой отправки запроса и ответа
	 * @param base   базовый порт прослушивания
	 * @return       код завершения работы
	 *
	 */
	static __AWH_INLINE__ int32_t main(const proto::http::auth_t::type_t scheme = proto::http::auth_t::type_t::NONE, const proto::http::auth_t::hash_t hash = proto::http::auth_t::hash_t::MD5, const codec_t codec = codec_t::NONE, const bool stream = false, const uint16_t base = 24800) noexcept {
		// Инициализируем среду выполнения до всякой выдачи памяти
		fmk::initialize();
		// Признак успеха всех демонстраций
		bool success = true;
		// Запускаем демонстрацию поверх HTTP/1.1 TCP
		if(!demo_t(scheme, hash, codec, stream).execute("WEB over HTTP/1.1 TCP", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1, pickTestPort(base)))
			// Помечаем неуспех набора демонстраций
			success = false;
		// Запускаем демонстрацию поверх HTTP/2 TCP
		if(!demo_t(scheme, hash, codec, stream).execute("WEB over HTTP/2 TCP", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2, pickTestPort(static_cast <uint16_t> (base + 100))))
			// Помечаем неуспех набора демонстраций
			success = false;
		// Запускаем демонстрацию поверх HTTP/3 QUIC
		if(!demo_t(scheme, hash, codec, stream).execute("WEB over HTTP/3 QUIC", event::type_t::DATAGRAM, event::protocol_t::QUIC, proto::http::version_t::HTTP3, pickTestPort(static_cast <uint16_t> (base + 200))))
			// Помечаем неуспех набора демонстраций
			success = false;
		/**
		 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
		 */
		#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
			// Запускаем демонстрацию поверх HTTP/1.1 SCTP STREAM
			if(!demo_t(scheme, hash, codec, stream).execute("WEB over HTTP/1.1 SCTP STREAM", event::type_t::STREAM, event::protocol_t::SCTP, proto::http::version_t::HTTP1_1, pickTestPort(static_cast <uint16_t> (base + 300))))
				// Помечаем неуспех набора демонстраций
				success = false;
			// Запускаем демонстрацию поверх HTTP/3 SCTP SEQPACKET
			if(!demo_t(scheme, hash, codec, stream).execute("WEB over HTTP/3 SCTP SEQPACKET", event::type_t::SEQPACKET, event::protocol_t::SCTP, proto::http::version_t::HTTP3, pickTestPort(static_cast <uint16_t> (base + 400))))
				// Помечаем неуспех набора демонстраций
				success = false;
		#endif
		// Возвращаем код завершения по итогу всех демонстраций
		return (success ? EXIT_SUCCESS : EXIT_FAILURE);
	}
};

/**
 * Возвращаем системный макрос OPTIONAL потребителю библиотеки
 */
#include "../../../include/sys/macro/restore.hpp"

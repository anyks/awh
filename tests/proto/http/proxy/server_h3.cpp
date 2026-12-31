/**
 * @file server_h3.cpp
 * @date 2026-12-02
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
 * @brief Интеграционный тест потоковой выдачи большого тела ответа через HTTP/3 фасад прокси
 *
 * @details Поднимаются три фасада в одном цикле событий: HTTP/1 сервер-источник,
 *          QUIC-сервер HTTP-прокси и QUIC-клиент с парсером HTTP/3. Клиент запрашивает
 *          GET, источник отдаёт тело в 64 КБ, прокси обязан переслать его потоково
 *          кадрами DATA, не собирая ответ целиком
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <atomic>
#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <vector>

/**
 * Подключаем заголовочные файлы тестового фреймворка и окружения QUIC
 */
#include "../../quic/quic.hpp"
#include "port.hpp"

/**
 * Подключаем заголовочные файлы фасадов и парсера HTTP/3
 */
#include "../../../../include/client/client.hpp"
#include "../../../../include/server/server.hpp"
#include "../../../../include/server/http/proxy.hpp"
#include "../../../../include/proto/http/parser/http3/http.hpp"
#include "../../../../include/sys/log.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;
/**
 * Используем пространство имён заполнителей связывания функций
 */
using namespace std::placeholders;

/**
 * @brief Внутренние средства интеграционного окружения HTTP/3
 *
 */
namespace {
	/**
	 * @brief Итоги прогона HTTP/3
	 *
	 */
	struct h3_result_t {
		// Клиент подключился к прокси
		bool connected = false;
		// Обмен завершён штатно
		bool completed = false;
		// Прогон прерван сторожевым таймаутом
		bool timedOut = false;
		// Цикл событий не откликнулся на остановку
		bool unstoppable = false;
		// Код состояния ответа
		uint16_t code = 0;
		// Накопленное тело ответа
		std::string body = "";
		// Тела параллельных ответов по идентификаторам потоков
		std::unordered_map <uint64_t, std::string> bodies;
		// Признак получения тел обоих параллельных потоков
		bool parallelMatched = false;
		// Признак получения эха туннеля
		bool tunnelMatched = false;
		// Источник принял запрос
		bool originRequested = false;
		// Источник принял подключение
		bool originAccepted = false;
		// Источник принял потоковое тело запроса целиком
		bool originMatched = false;
	};
	// Объём тела ответа источника
	static constexpr size_t H3_BODY_SIZE = (64 * 1024);
	// Объём потокового тела запроса клиента
	static constexpr size_t H3_REQ_SIZE = (64 * 1024);
	// Предел ожидания отклика цикла событий на остановку в секундах
	static constexpr uint32_t H3_SHUTDOWN_TIMEOUT = 5;
	/**
	 * @brief Метод доступа к хранилищу неостановленных фасадов
	 *
	 * @return хранилище фасадов, оставленных работать до конца процесса
	 *
	 */
	static std::vector <std::tuple <std::unique_ptr <awh::server_t>, std::unique_ptr <awh::server::http_proxy_t>, std::unique_ptr <awh::client_t>, std::unique_ptr <awh::proto::http::parser_http3_t>>> & abandoned() noexcept {
		// Хранилище фасадов, оставленных работать до конца процесса
		static std::vector <std::tuple <std::unique_ptr <awh::server_t>, std::unique_ptr <awh::server::http_proxy_t>, std::unique_ptr <awh::client_t>, std::unique_ptr <awh::proto::http::parser_http3_t>>> result;
		// Выводим хранилище фасадов
		return result;
	}
	/**
	 * @brief Класс интеграционного окружения потокового HTTP/3
	 *
	 */
	class H3Harness {
		private:
			// Итоги прогона
			h3_result_t _result;
			// Порт прослушивания источника HTTP/1
			uint16_t _originPort;
			// Порт прослушивания QUIC-прокси
			uint16_t _proxyPort;
			// Признак потокового тела запроса вместо большого ответа
			bool _requestMode;
			// Признак двух параллельных потоков
			bool _parallelMode;
			// Признак проверки CONNECT-туннеля
			bool _connectMode;
			// Признак проверки запроса HEAD с ответом без тела
			bool _headMode;
			// Признак проверки ответа 204 без тела
			bool _noContentMode;
			// Окружение транспортной безопасности
			QuicSecurity * _security;
			// Фасад сервера-источника HTTP/1
			std::unique_ptr <awh::server_t> _origin;
			// Фасад QUIC-сервера HTTP-прокси
			std::unique_ptr <awh::server::http_proxy_t> _proxy;
			// Фасад QUIC-клиента
			std::unique_ptr <awh::client_t> _client;
			// Парсер HTTP/3 в роли клиента
			std::unique_ptr <awh::proto::http::parser_http3_t> _parser;
			// Накопление запроса источника по идентификаторам клиентов
			std::string _originRx;
			// Идентификатор запроса клиента
			uint64_t _stream;
			// Идентификатор второго параллельного потока
			uint64_t _streamSecond;
			// Признак отправки данных туннеля
			bool _tunnelSent;
			// Признак завершения обмена
			std::atomic <bool> _finishing;
		private:
			/**
			 * @brief Метод завершения обмена и остановки цикла событий
			 *
			 */
			void finish() noexcept {
				// Ожидаемое состояние флага завершения
				bool expected = false;
				// Атомарно захватываем однократное завершение обмена
				if(this->_finishing.compare_exchange_strong(expected, true)){
					// Помечаем обмен завершённым штатно
					this->_result.completed = true;
					// Останавливаем событие клиента
					this->_client->stop();
					// Останавливаем событие прокси
					this->_proxy->stop();
					// Останавливаем цикл событий сервера-лаунчера
					this->_origin->stop();
				}
			}
			/**
			 * @brief Метод формирования транспортных параметров QUIC
			 *
			 * @return сформированные транспортные параметры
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
			/**
			 * @brief Метод обработки изменения статуса сервера-источника
			 *
			 * @param status новый статус сервера
			 *
			 */
			void originStatus(const event::status_t status) noexcept {
				// Когда цикл событий поднят — слушаем порт и запускаем прокси
				if(status == event::status_t::LAUNCHED){
					// Переводим источник в режим прослушивания
					this->_origin->listen(100);
					// Запускаем прокси в том же цикле
					this->_proxy->start();
				}
			}
			/**
			 * @brief Метод обработки приёма подключения источником
			 *
			 * @param cid идентификатор принятого клиента
			 *
			 */
			void originAccept(const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept {
				// Помечаем приём подключения источником
				this->_result.originAccepted = true;
				// Устанавливаем опции принятого клиента
				this->_origin->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
			}
			/**
			 * @brief Метод обработки данных, принятых источником
			 *
			 * @param eid    идентификатор клиента
			 * @param buffer буфер принятых данных
			 * @param size   размер принятых данных
			 * @param ctx    промежуточный контекст
			 *
			 */
			void originRead(const event::id_t eid, const uint8_t * buffer, const size_t size, void *) noexcept {
				// Если проверяется CONNECT-туннель — возвращаем принятые данные эхом
				if(this->_connectMode){
					// Отправляем принятые данные туннеля обратно прокси
					this->_origin->send(eid, buffer, size);
					// Выходим из метода
					return;
				}
				// Накапливаем принятый запрос
				this->_originRx.append(reinterpret_cast <const char *> (buffer), size);
				/**
				 * Если проверяются параллельные потоки — отвечаем малым телом
				 */
				if(this->_parallelMode){
					// Если заголовки запроса приняты — отдаём маркер ответа
					if(this->_originRx.find("\r\n\r\n") != std::string::npos){
						// Ответ источника с маркером
						const std::string reply = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nConnection: close\r\n\r\nh3-ok";
						// Отправляем ответ источнику запроса
						this->_origin->send(eid, reply.data(), reply.size());
						// Очищаем накопление запроса
						this->_originRx.clear();
					}
					// Выходим из метода
					return;
				}
				/**
				 * Если проверяется потоковое тело запроса — ждём его целиком
				 */
				if(this->_requestMode){
					// Позиция завершения заголовков принятого запроса
					const size_t headEnd = this->_originRx.find("\r\n\r\n");
					/**
					 * Если заголовки приняты и тело запроса получено целиком
					 */
					if((headEnd != std::string::npos) && (this->_originRx.size() >= (headEnd + 4 + H3_REQ_SIZE))){
						// Принятое тело запроса
						const std::string body = this->_originRx.substr(headEnd + 4, H3_REQ_SIZE);
						// Помечаем приём запроса источником
						this->_result.originRequested = true;
						// Помечаем совпадение потокового тела с эталоном
						this->_result.originMatched = (body == std::string(H3_REQ_SIZE, 'q'));
						// Ответ источника малому телу
						const std::string reply = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nConnection: close\r\n\r\nh3-ok";
						// Отправляем ответ источнику запроса
						this->_origin->send(eid, reply.data(), reply.size());
						// Очищаем накопление запроса
						this->_originRx.clear();
					}
					// Выходим из метода
					return;
				}
				// Если проверяется ответ без тела — отдаём только заголовки
				if((this->_headMode || this->_noContentMode) && (this->_originRx.find("\r\n\r\n") != std::string::npos)){
					// Помечаем приём запроса источником
					this->_result.originRequested = true;
					// Отвечаем заголовками с кодом по режиму без тела
					const std::string reply = (this->_noContentMode ? "HTTP/1.1 204 No Content\r\nContent-Length: 0\r\nConnection: close\r\n\r\n" : "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nConnection: close\r\n\r\nh3-ok");
					// Отправляем ответ источнику запроса
					this->_origin->send(eid, reply.data(), reply.size());
					// Очищаем накопление запроса
					this->_originRx.clear();
					// Выходим из метода
					return;
				}
				// Если заголовки запроса приняты — отдаём большое тело
				if(this->_originRx.find("\r\n\r\n") != std::string::npos){
					// Помечаем приём запроса источником
					this->_result.originRequested = true;
					// Тело ответа источника
					std::string body(H3_BODY_SIZE, 'd');
					// Дописываем маркер завершения тела
					body += "h3-ok";
					// Проводной ответ источника
					const std::string reply = ("HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
					// Отправляем ответ источнику запроса
					this->_origin->send(eid, reply.data(), reply.size());
					// Очищаем накопление запроса
					this->_originRx.clear();
				}
			}
			/**
			 * @brief Метод обработки изменения статуса прокси
			 *
			 * @param status новый статус прокси
			 *
			 */
			void proxyStatus(const event::status_t status) noexcept {
				// Когда прокси поднят — слушаем порт и запускаем клиента
				if(status == event::status_t::LAUNCHED){
					// Переводим прокси в режим прослушивания
					this->_proxy->listen(100);
					// Запускаем клиента в том же цикле событий
					this->_client->start();
				}
			}
			/**
			 * @brief Метод обработки изменения статуса клиента
			 *
			 * @param status новый статус клиента
			 *
			 */
			void clientStatus(const event::status_t status) noexcept {
				// Когда клиент поднят — подключаемся к прокси
				if(status == event::status_t::LAUNCHED)
					// Подключаем клиента к прокси
					this->_client->connect();
			}
			/**
			 * @brief Метод обработки подключения клиента к прокси
			 *
			 * @param ok результат подключения
			 *
			 */
			void clientConnect(const bool ok) noexcept {
				// Запоминаем результат подключения
				this->_result.connected = ok;
				// Если подключение не выполнено — завершаем обмен
				if(!ok){
					// Завершаем обмен
					this->finish();
					// Выходим из метода
					return;
				}
				// Отправляем клиентские SETTINGS и открываем служебные потоки
				this->_parser->sendSettings();
				// Открываем двунаправленный поток запроса
				this->_stream = this->_client->open(false);
				// Если поток открыть не удалось — завершаем обмен
				if(this->_stream == awh::proto::quic::connection_t::INVALID_STREAM){
					// Завершаем обмен
					this->finish();
					// Выходим из метода
					return;
				}
				/**
				 * Если проверяются параллельные потоки — открываем второй поток
				 */
				if(this->_parallelMode){
					// Открываем второй двунаправленный поток
					this->_streamSecond = this->_client->open(false);
					// Если второй поток открыть не удалось — завершаем обмен
					if(this->_streamSecond == awh::proto::quic::connection_t::INVALID_STREAM){
						// Завершаем обмен
						this->finish();
						// Выходим из метода
						return;
					}
				}
				// Поля заголовков запроса
				std::vector <awh::proto::http::h3::qpack::field_t> fields;
				/**
				 * Если проверяется CONNECT-туннель — собираем authority-form
				 */
				if(this->_connectMode){
					// Дописываем псевдо-заголовок метода CONNECT
					fields.emplace_back(":method", "CONNECT");
					// Дописываем псевдо-заголовок полномочий
					fields.emplace_back(":authority", "127.0.0.1:" + std::to_string(this->_originPort));
					// Отправляем заголовки без завершения потока
					this->_parser->sendHeaders(this->_stream, fields, false);
					// Выходим из метода
					return;
				}
				// Дописываем псевдо-заголовок метода
				fields.emplace_back(":method", (this->_headMode ? "HEAD" : (this->_requestMode ? "POST" : "GET")));
				// Дописываем псевдо-заголовок схемы
				fields.emplace_back(":scheme", "http");
				// Дописываем псевдо-заголовок пути
				fields.emplace_back(":path", "/");
				// Дописываем псевдо-заголовок полномочий
				fields.emplace_back(":authority", "127.0.0.1:" + std::to_string(this->_originPort));
				/**
				 * Если проверяется потоковое тело запроса — объявляем длину и шлём тело
				 */
				if(this->_requestMode){
					// Объявляем длину потокового тела
					fields.emplace_back("content-length", std::to_string(H3_REQ_SIZE));
					// Отправляем заголовки запроса без завершения потока
					this->_parser->sendHeaders(this->_stream, fields, false);
					// Тело потокового запроса
					const std::string body(H3_REQ_SIZE, 'q');
					// Отправляем тело запроса кадрами DATA
					this->_parser->sendData(this->_stream, body.data(), body.size(), false);
					// Завершаем поток запроса
					this->_parser->sendData(this->_stream, nullptr, 0, true);
				// Иначе отправляем заголовки без тела с завершением потока
				} else {
					// Отправляем заголовки запроса с завершением потока
					this->_parser->sendHeaders(this->_stream, fields, true);
					/**
					 * Если проверяются параллельные потоки — отправляем второй запрос
					 */
					if(this->_parallelMode)
						// Отправляем заголовки второго запроса с завершением потока
						this->_parser->sendHeaders(this->_streamSecond, fields, true);
				}
			}
			/**
			 * @brief Метод обработки завершения соединения клиента
			 *
			 * @param error код ошибки транспорта
			 *
			 */
			void clientDisconnect([[maybe_unused]] const awh::proto::quic::error_t error) noexcept {
				// Если обмен не завершён — останавливаем прогон
				if(!this->_result.completed)
					// Завершаем обмен
					this->finish();
			}
			/**
			 * @brief Метод обработки собранных данных потока клиента
			 *
			 * @param sid  идентификатор потока
			 * @param data данные потока
			 * @param fin  признак завершения потока
			 *
			 */
			void clientStream(const uint64_t sid, const std::string & data, const bool fin) noexcept {
				// Передаём собранные данные потока парсеру HTTP/3
				this->_parser->parse(sid, reinterpret_cast <const uint8_t *> (data.data()), data.size(), fin);
			}
		public:
			/**
			 * @brief Метод выполнения прогона
			 *
			 * @param timeout сторожевой таймаут прогона в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			h3_result_t execute(const uint32_t timeout) noexcept {
				// Транспортные параметры QUIC
				const awh::proto::quic::params::params_t params = this->makeParams();
				// Создаём сервер-источник HTTP/1
				this->_origin = std::make_unique <awh::server_t> ();
				// Создаём событие источника поверх TCP
				this->_origin->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем адрес источника
				this->_origin->setHost("127.0.0.1");
				// Устанавливаем порт источника
				this->_origin->setPort(this->_originPort);
				// Регистрируем коллбэк статуса источника
				this->_origin->on <void (const event::status_t)> ("status", &H3Harness::originStatus, this, _1);
				// Регистрируем коллбэк приёма подключения источником
				this->_origin->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", &H3Harness::originAccept, this, _1, _2, _3);
				// Регистрируем коллбэк принятых источником данных
				this->_origin->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", &H3Harness::originRead, this, _1, _2, _3, _4);
				// Создаём QUIC-сервер HTTP-прокси на серверном контексте безопасности
				this->_proxy = std::make_unique <awh::server::http_proxy_t> (this->_security->context(awh::proto::quic::endpoint_t::SERVER));
				// Создаём событие прокси транспорта QUIC
				this->_proxy->init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::QUIC);
				// Устанавливаем транспортные параметры соединений
				this->_proxy->params(params);
				// Устанавливаем адрес прокси
				this->_proxy->setHost("127.0.0.1");
				// Устанавливаем порт прокси
				this->_proxy->setPort(this->_proxyPort);
				// Регистрируем коллбэк статуса прокси
				this->_proxy->on <void (const event::status_t)> ("status", &H3Harness::proxyStatus, this, _1);
				// Создаём QUIC-клиента на клиентском контексте безопасности
				this->_client = std::make_unique <awh::client_t> (awh::tls::coder::io::transport(this->_security->context(awh::proto::quic::endpoint_t::CLIENT)));
				// Создаём событие клиента транспорта QUIC
				this->_client->init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::QUIC);
				// Устанавливаем транспортные параметры соединения клиента
				this->_client->params(params);
				// Устанавливаем адрес прокси
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт прокси
				this->_client->setTargetPort(this->_proxyPort);
				// Регистрируем коллбэк статуса клиента
				this->_client->on <void (const event::status_t)> ("status", &H3Harness::clientStatus, this, _1);
				// Регистрируем коллбэк подключения клиента
				this->_client->on <void (const bool)> ("connect", &H3Harness::clientConnect, this, _1);
				// Регистрируем коллбэк завершения соединения клиента
				this->_client->on <void (const awh::proto::quic::error_t)> ("disconnect", &H3Harness::clientDisconnect, this, _1);
				// Создаём клиентский парсер HTTP/3
				this->_parser = std::make_unique <awh::proto::http::parser_http3_t> (awh::proto::http::direct_t::RESPONSE);
				// Регистрируем открытие служебного потока QUIC
				this->_parser->on(awh::proto::http::parser_http3_t::open_callback_t([this]() noexcept -> int64_t {
					// Открываем однонаправленный поток приложения
					const uint64_t sid = this->_client->open(true);
					// Возвращаем идентификатор потока либо отказ
					return ((sid == awh::proto::quic::connection_t::INVALID_STREAM) ? -1 : static_cast <int64_t> (sid));
				}));
				// Регистрируем запись исходящих кадров клиента
				this->_parser->on(awh::proto::http::parser_http3_t::write_callback_t([this](const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
					// Отправляем кадр в поток QUIC
					this->_client->send(sid, buffer, size, fin);
				}));
				// Регистрируем открытие потока ответа
				this->_parser->on(awh::proto::http::parser_http3_t::begin_callback_t([](const uint64_t) noexcept -> bool {
					// Продолжаем разбор
					return true;
				}));
				// Регистрируем провайдера ответа
				this->_parser->on(awh::proto::http::parser_http3_t::provider_callback_t([this](const uint64_t, const awh::proto::http::provider_t * provider, const bool) noexcept -> bool {
					// Если получен провайдер ответа — запоминаем код
					if((provider != nullptr) && (provider->direct == awh::proto::http::direct_t::RESPONSE)){
						// Запоминаем код состояния
						this->_result.code = static_cast <const awh::proto::http::response_t *> (provider)->code;
						/**
						 * Если проверяются ответы без тела — завершаем обмен по заголовкам
						 */
						if(this->_headMode || this->_noContentMode)
							// Завершаем обмен по полученным заголовкам ответа без тела
							this->finish();
						/**
						 * Если проверяется CONNECT-туннель — отправляем данные после ответа 200
						 */
						if(this->_connectMode && (this->_result.code == 200) && !this->_tunnelSent){
							// Помечаем отправку данных туннеля
							this->_tunnelSent = true;
							// Отправляем данные туннеля кадром DATA
							this->_parser->sendData(this->_stream, "ping", 4, false);
						}
					}
					// Продолжаем разбор
					return true;
				}));
				// Регистрируем приём DATA-кадров ответа
				this->_parser->on(awh::proto::http::parser_http3_t::data_callback_t([this](const uint64_t sid, const void * data, const size_t size, const bool) noexcept -> bool {
					// Накапливаем тело ответа потока
					std::string & body = this->_result.bodies[sid];
					// Дописываем данные тела ответа
					body.append(reinterpret_cast <const char *> (data), size);
					// Накапливаем общее тело ответа
					this->_result.body.append(reinterpret_cast <const char *> (data), size);
					/**
					 * Если проверяется CONNECT-туннель — ждём эхо данных
					 */
					if(this->_connectMode){
						// Если эхо данных туннеля получено — завершаем обмен
						if(body.find("ping") != std::string::npos){
							// Помечаем получение эха туннеля
							this->_result.tunnelMatched = true;
							// Завершаем обмен
							this->finish();
						}
					/**
					 * Если проверяются параллельные потоки — ждём тела обоих потоков
					 */
					} else if(this->_parallelMode){
						// Если тело первого потока получено
						auto first = this->_result.bodies.find(this->_stream);
						// Если тело второго потока получено
						auto second = this->_result.bodies.find(this->_streamSecond);
						// Если оба тела содержат маркер — завершаем обмен
						if((first != this->_result.bodies.end()) && (second != this->_result.bodies.end()) && (first->second.find("h3-ok") != std::string::npos) && (second->second.find("h3-ok") != std::string::npos)){
							// Помечаем совпадение тел параллельных потоков
							this->_result.parallelMatched = true;
							// Завершаем обмен
							this->finish();
						}
					// Иначе завершаем обмен по маркеру одиночного тела
					} else if(this->_result.body.find("h3-ok") != std::string::npos)
						// Завершаем обмен
						this->finish();
					// Продолжаем разбор
					return true;
				}));
				// Регистрируем приём данных потока клиента
				this->_client->on <void (const uint64_t, const std::string &, const bool)> ("stream", &H3Harness::clientStream, this, _1, _2, _3);
				// Обещание завершения работы цикла событий
				std::promise <void> finished;
				// Ожидание завершения работы цикла событий
				std::future <void> waiter = finished.get_future();
				// Запускаем цикл событий в фоновом потоке
				std::thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий сервера-лаунчера
					this->_origin->start();
					// Сигнализируем завершение цикла
					finished.set_value();
				});
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
					// Помечаем прерывание прогона
					this->_result.timedOut = true;
					// Останавливаем клиента
					this->_client->stop();
					// Останавливаем прокси
					this->_proxy->stop();
					// Будим цикл сервера-лаунчера
					this->_origin->stop();
					// Ожидаем остановки цикла, но не бесконечно
					if(waiter.wait_for(std::chrono::seconds(H3_SHUTDOWN_TIMEOUT)) == std::future_status::timeout){
						// Помечаем неостановимый цикл
						this->_result.unstoppable = true;
						// Отпускаем фоновый поток
						worker.detach();
						// Продлеваем жизнь фасадов
						abandoned().emplace_back(std::move(this->_origin), std::move(this->_proxy), std::move(this->_client), std::move(this->_parser));
						// Выводим итоги
						return this->_result;
					}
				}
				// Дожидаемся завершения фонового потока
				worker.join();
				// Выводим итоги
				return this->_result;
			}
		public:
			/**
			 * @brief Конструктор класса "H3Harness"
			 *
			 * @param originPort порт источника HTTP/1
			 * @param proxyPort  порт QUIC-прокси
			 * @param security   окружение транспортной безопасности
			 *
			 */
			H3Harness(const uint16_t originPort, const uint16_t proxyPort, QuicSecurity * security, const bool requestMode = false, const bool parallelMode = false, const bool connectMode = false, const bool headMode = false, const bool noContentMode = false) noexcept :
			 _originPort(originPort), _proxyPort(proxyPort), _requestMode(requestMode), _parallelMode(parallelMode), _connectMode(connectMode), _headMode(headMode), _noContentMode(noContentMode), _security(security),
			 _originRx{""}, _stream(awh::proto::quic::connection_t::INVALID_STREAM), _streamSecond(awh::proto::quic::connection_t::INVALID_STREAM), _tunnelSent(false), _finishing(false) {}
			/**
			 * @brief Деструктор класса "H3Harness"
			 *
			 */
			~H3Harness() noexcept {
				// Разрушаем парсер HTTP/3
				this->_parser.reset(nullptr);
				// Разрушаем клиента
				this->_client.reset(nullptr);
				// Разрушаем прокси
				this->_proxy.reset(nullptr);
				// Разрушаем источник
				this->_origin.reset(nullptr);
			}
	};
};

/**
 * @brief Класс фикстуры интеграционных тестов HTTP/3
 *
 */
class HttpProxyH3Test : public QuicFixture {
	protected:
		/**
		 * @brief Метод подбора свободного порта
		 *
		 * @return подобранный порт
		 *
		 */
		uint16_t pickPort() const noexcept {
			// Выводим свободный порт в отдельном диапазоне
			return pickTestPort(57100);
		}
	public:
		/**
		 * @brief Метод настройки тестового окружения
		 *
		 */
		void SetUp() override {
			// Подготавливаем окружение транспортной безопасности
			QuicFixture::SetUp();
			// Отключаем вывод логов
			awh::log::level(awh::log::level_t::NONE);
		}
		/**
		 * @brief Метод очистки тестового окружения
		 *
		 */
		void TearDown() override {
			// Освобождаем окружение транспортной безопасности
			QuicFixture::TearDown();
		}
};

/**
 * @brief Тест потоковой выдачи большого тела ответа через HTTP/3
 *
 */
TEST_F(HttpProxyH3Test, ForwardStreamingResponseBody){
	// Создаём интеграционное окружение HTTP/3
	H3Harness harness(this->pickPort(), this->pickPort(), this->_security.get());
	// Запускаем прогон обмена
	const h3_result_t result = harness.execute(30000);
	// Проверяем отсутствие сторожевого таймаута
	ASSERT_FALSE(result.timedOut) << "h3 streaming answer timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем код состояния ответа
	ASSERT_EQ(result.code, 200u);
	// Проверяем, что тело ответа принято целиком
	EXPECT_NE(result.body.find("h3-ok"), std::string::npos);
	// Проверяем объём принятого тела
	EXPECT_GE(result.body.size(), H3_BODY_SIZE);
}
/**
 * @brief Тест потоковой передачи большого тела запроса через HTTP/3
 *
 */
TEST_F(HttpProxyH3Test, ForwardStreamingRequestBody){
	// Создаём интеграционное окружение HTTP/3 с потоковым телом запроса
	H3Harness harness(this->pickPort(), this->pickPort(), this->_security.get(), true);
	// Запускаем прогон обмена
	const h3_result_t result = harness.execute(30000);
	// Проверяем отсутствие сторожевого таймаута
	ASSERT_FALSE(result.timedOut) << "h3 streaming request timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что источник принял потоковое тело целиком
	ASSERT_TRUE(result.originMatched);
	// Проверяем, что тело ответа получено
	EXPECT_NE(result.body.find("h3-ok"), std::string::npos);
}
/**
 * @brief Тест двух параллельных потоковых ответов HTTP/3
 *
 */
TEST_F(HttpProxyH3Test, ForwardStreamingParallel){
	// Создаём интеграционное окружение HTTP/3 с параллельными потоками
	H3Harness harness(this->pickPort(), this->pickPort(), this->_security.get(), false, true);
	// Запускаем прогон обмена
	const h3_result_t result = harness.execute(30000);
	// Проверяем отсутствие сторожевого таймаута
	ASSERT_FALSE(result.timedOut) << "h3 streaming parallel timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что оба параллельных потока получили тела
	EXPECT_TRUE(result.parallelMatched);
}
/**
 * @brief Тест CONNECT-туннеля через HTTP/3
 *
 */
TEST_F(HttpProxyH3Test, ConnectTunnelEcho){
	// Создаём интеграционное окружение HTTP/3 с CONNECT-туннелем
	H3Harness harness(this->pickPort(), this->pickPort(), this->_security.get(), false, false, true);
	// Запускаем прогон обмена
	const h3_result_t result = harness.execute(30000);
	// Проверяем отсутствие сторожевого таймаута
	ASSERT_FALSE(result.timedOut) << "h3 connect tunnel timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем код установки туннеля
	ASSERT_EQ(result.code, 200u);
	// Проверяем, что эхо данных туннеля получено
	EXPECT_TRUE(result.tunnelMatched);
}

/**
 * @brief Проверка отказов фасада сервера HTTP-прокси в H3-наборе на недействительных вызовах
 *
 * @details Разрушение неизвестного события, прослушивание без события и
 *          повторная инициализация обязаны отказывать предсказуемо
 *
 */
TEST_F(HttpProxyH3Test, ServerRefusalsOnUnknownEvents){
	// Создаём фасад сервера HTTP-прокси без запуска
	awh::server::http_proxy_t server;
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
 * @brief Тест ответа на HEAD-запрос без тела через HTTP/3
 *
 */
TEST_F(HttpProxyH3Test, ForwardHeadNoBody){
	// Создаём интеграционное окружение HTTP/3 с HEAD-запросом
	H3Harness harness(this->pickPort(), this->pickPort(), this->_security.get(), false, false, false, true);
	// Запускаем прогон обмена
	const h3_result_t result = harness.execute(30000);
	// Проверяем отсутствие сторожевого таймаута
	ASSERT_FALSE(result.timedOut) << "h3 head timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем код состояния ответа
	ASSERT_EQ(result.code, 200u);
}

/**
 * @brief Тест ответа 204 без тела через HTTP/3
 *
 */
TEST_F(HttpProxyH3Test, ForwardNoContent204){
	// Создаём интеграционное окружение HTTP/3 с ответом 204
	H3Harness harness(this->pickPort(), this->pickPort(), this->_security.get(), false, false, false, false, true);
	// Запускаем прогон обмена
	const h3_result_t result = harness.execute(30000);
	// Проверяем отсутствие сторожевого таймаута
	ASSERT_FALSE(result.timedOut) << "h3 no-content timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем код состояния ответа без тела
	ASSERT_EQ(result.code, 204u);
}

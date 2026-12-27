/**
 * @file scenarios.cpp
 * @date 2026-12-18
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
 * @brief Семпл последовательной проверки всех режимов клиентского фасада WEB —
 *        методы HTTP, тела fixed/stream/pull, трейлеры, сжатие, авторизация,
 *        перенаправления, переключение HTTP/2 и HTTP/1.1, ALPN, TLS, IPv6 и PING
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовок ожидания дочерних процессов в POSIX-системах
 */
#if !defined(_WIN32) && !defined(_WIN64)
	#include <sys/wait.h>
#endif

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
#include <functional>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fmk.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/sys/locker.hpp"
#include "../../../include/client/web.hpp"
#include "../../../include/server/web.hpp"
#include "../../../include/unit/notifier.hpp"
#include "../../../include/compressor/block.hpp"
#include "../../../include/proto/quic/params.hpp"
#include "../../../include/num/lexical/lexical.hpp"
#include "../../../include/cryptography/tls/coder.hpp"
#include "../../../tests/proto/http/proxy/port.hpp"

/**
 * Подключаем общий раннер клиентских запросов WEB
 */
#include "runner.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;
/**
 * Используем пространство имён раннера
 */
using namespace webclient;
/**
 * Используем пространство имён заполнителей связывания функций
 */
using namespace std::placeholders;

/**
 * @brief Пространство имён сценариев проверки WEB
 *
 */
namespace scenarios {
	/**
	 * @brief Метод получения параметров соединения QUIC
	 *
	 * @return параметры соединения QUIC
	 *
	 */
	static proto::quic::params::params_t makeParams() noexcept {
		// Параметры соединения QUIC
		proto::quic::params::params_t params;
		// Устанавливаем таймаут простоя соединения
		params.maxIdleTimeout = 30000;
		// Устанавливаем лимит данных соединения
		params.initialMaxData = 1048576;
		// Устанавливаем лимит числа однонаправленных потоков
		params.initialMaxStreamsUni = 100;
		// Устанавливаем предельный размер датаграммы приложения
		params.maxDatagramFrameSize = 1200;
		// Устанавливаем лимит числа двунаправленных потоков
		params.initialMaxStreamsBidi = 100;
		// Устанавливаем лимит данных однонаправленных потоков
		params.initialMaxStreamDataUni = 262144;
		// Устанавливаем лимит данных локальных двунаправленных потоков
		params.initialMaxStreamDataBidiLocal = 262144;
		// Устанавливаем лимит данных удалённых двунаправленных потоков
		params.initialMaxStreamDataBidiRemote = 262144;
		// Выводим параметры соединения QUIC
		return params;
	}
	/**
	 * @brief Параметры локального сервера сценариев
	 *
	 */
	typedef struct ServerSettings {
		// Признак защищённого TLS-сервера
		bool tls;
		// Признак мультипротокольного TLS-сервера по ALPN
		bool multi;
		// Объявляем basePort
		uint16_t basePort;
		// Код, путь и адрес перенаправления сервера
		uint16_t redirectCode;
		// Тип сокета сервера
		event::type_t type;
		// Транспорт сервера
		event::family_t family;
		// Протокол транспорта сервера
		event::protocol_t protocol;
		// Версия HTTP сервера
		proto::http::version_t version;
		// Алгоритм хэширования HTTP-авторизации сервера
		proto::http::auth_t::hash_t hash;
		// Схема HTTP-авторизации сервера
		proto::http::auth_t::type_t scheme;
		// Хост и базовый порт прослушивания
		string host;
		// Набор ALPN сервера: h2, http/1.1 или both
		string alpn;
		// Объявляем redirectPath
		string redirectPath;
		// Объявляем redirectLocation
		string redirectLocation = "";
		/**
		 * @brief Конструктор структуры "ServerSettings"
		 *
		 */
		explicit ServerSettings() noexcept :
		 tls(false), multi(false),
		 basePort(25400), redirectCode(0),
		 type(event::type_t::STREAM),
		 family(event::family_t::IPV4),
		 protocol(event::protocol_t::TCP),
		 version(proto::http::version_t::HTTP1_1),
		 hash(proto::http::auth_t::hash_t::SHA256),
		 scheme(proto::http::auth_t::type_t::NONE),
		 host{"127.0.0.1"}, alpn{"http/1.1"},
		 redirectPath{""}, redirectLocation{""} {}
	} server_settings_t;

	/**
	 * @brief Класс локального сервера сценариев
	 *
	 * @details Обслуживает один активный запрос за раз и маршрутизирует ответы
	 *          по путям: эхо, методы, трейлеры, вытягивающий источник, сжатие,
	 *          перенаправления и статусы.
	 *
	 */
	typedef class LocalServer {
		private:
			// Порт прослушивания сервера
			uint16_t _port;
		public:
			// Количество фрагментов тела запроса
			size_t bodyChunks;
			// Количество принятых запросов
			size_t requestCount;
		private:
			// Идентификатор события уведомителя остановки
			event::id_t _watchdog;
			// Идентификатор события уведомителя задач цикла
			event::id_t _taskWatchdog;
		private:
			// Уведомитель остановки сервера
			unit::notifier_t _notifier;
			// Уведомитель задач внешнего цикла
			unit::notifier_t _taskNotifier;
		private:
			// Признак готовности прослушивания
			enabled_property_t _ready;
		private:
			// Настройки сервера
			server_settings_t _settings;
		private:
			// Текущий метод, путь и тело запроса
			proto::http::method_t _method;
		private:
			// Поток цикла событий сервера
			thread _worker;
			// Ожидание завершения потока сервера
			future <void> _waiter;
			// Обещание завершения потока сервера
			promise <void> _finished;
			// Состояние блокировки очереди задач внешнего цикла
			lock_state_t <> _taskMutex;
		private:
			// Объявляем _path
			string _path;
			// Объявляем _body
			string _body;
		public:
			// Объявляем lastPath
			string lastPath;
			// Объявляем lastBody
			string lastBody;
			// Последний метод, путь и тело запроса
			string lastMethod;
			// Последний полученный трейлер запроса
			string lastTrailer;
			// Последнее значение заголовка X-Test запроса
			string lastTestHeader;
		private:
			// Очередь задач внешнего цикла
			vector <function <void ()>> _tasks;
		private:
			// Серверный фасад WEB
			unique_ptr <server::web_t> _server;
		private:
			/**
			 * @brief Метод подготовки серверного фасада к запуску
			 *
			 * @return признак успешной подготовки
			 *
			 */
			bool prepare() noexcept {
				// Сбрасываем признак готовности прослушивания
				this->_ready = false;
				// Если задан TLS-транспорт — создаём контекст безопасности сервера
				if(this->_settings.tls || (this->_settings.protocol == event::protocol_t::QUIC)){
					// Протокол контекста безопасности
					const event::protocol_t protocol = ((this->_settings.protocol == event::protocol_t::QUIC) ? event::protocol_t::QUIC : event::protocol_t::TCP);
					// Шаблон контекста безопасности сервера
					const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, protocol);
					// Устанавливаем сертификат сервера
					tls::coder::certificate::set(cts, "../sh/certificates/server/cert.pem");
					// Устанавливаем приватный ключ сервера
					tls::coder::certificate::privateKey(cts, "../sh/certificates/server/key.pem");
					// Отключаем проверку имени клиента сервером
					tls::coder::sni::validate(cts, false);
					// Список ALPN протоколов сервера
					vector <tls::coder::alpn_t> alpn;
					// Если транспорт QUIC — устанавливаем HTTP/3
					if(this->_settings.protocol == event::protocol_t::QUIC)
						// Устанавливаем ALPN HTTP/3
						alpn = {tls::coder::alpn_t{0, "h3"}};
					// Явный ALPN HTTP/2
					else if(this->_settings.alpn == "h2")
						// Устанавливаем ALPN HTTP/2
						alpn = {tls::coder::alpn_t{0, "h2"}};
					// Оба протокола
					else if(this->_settings.alpn == "both")
						// Устанавливаем оба протокола
						alpn = {tls::coder::alpn_t{0, "h2"}, tls::coder::alpn_t{1, "http/1.1"}};
					// Явный ALPN HTTP/1.1
					else
						// Устанавливаем ALPN HTTP/1.1
						alpn = {tls::coder::alpn_t{0, "http/1.1"}};
					// Устанавливаем ALPN серверу
					tls::coder::alpn::set(cts, alpn);
					// Создаём серверный фасад на контексте безопасности
					this->_server = make_unique <server::web_t> (cts);
					// Для QUIC задаём параметры соединения
					if(this->_settings.protocol == event::protocol_t::QUIC)
						// Устанавливаем параметры соединений QUIC
						this->_server->params(makeParams());
				// Без TLS — обычный серверный фасад
				} else
					// Создаём серверный фасад без TLS
					this->_server = make_unique <server::web_t> ();
				// Создаём событие сервера на выбранном транспорте
				this->_server->init(this->_settings.family, this->_settings.type, this->_settings.protocol);
				// Устанавливаем хост сервера
				this->_server->setHost(this->_settings.host);
				// Устанавливаем порт сервера
				this->_server->setPort(this->_port);
				// Устанавливаем версию HTTP сервера
				this->_server->version(this->_settings.version);
				// Включаем мультипротокольный режим при необходимости
				this->_server->multi(this->_settings.multi);
				// Устанавливаем встроенные кодеки сжатия сервера
				this->_server->compressors({compressor::method_t::GZIP, compressor::method_t::ZLIB, compressor::method_t::BROTLI, compressor::method_t::ZSTD});
				// Устанавливаем схему HTTP-авторизации сервера
				this->_server->scheme(this->_settings.scheme, this->_settings.hash);
				// Устанавливаем название сервера Digest-авторизации
				this->_server->realm("web.local");
				// Регистрируем проверку логина и пароля Basic
				this->_server->callbackCheckUser([](const string & user, const string & pass) noexcept -> bool {
					// Проверяем тестовую пару логина и пароля
					return ((user == "login") && (pass == "secret"));
				});
				// Регистрируем извлечение пароля Digest
				this->_server->callbackExtractPass([](const string & user) noexcept -> string {
					// Выводим пароль тестового пользователя
					return ((user == "login") ? string("secret") : string(""));
				});
				// Регистрируем проверку токена Bearer
				this->_server->callbackCheckToken([](const string & token) noexcept -> bool {
					// Проверяем тестовый токен доступа
					return (token == "token");
				});
				// Регистрируем извлечение ключа HMAC
				this->_server->callbackExtractKey([](const string & keyId) noexcept -> string {
					// Выводим ключ тестового идентификатора
					return ((keyId == "test-key") ? string("shared-secret-key") : string(""));
				});
				// Регистрируем коллбэк статуса сервера
				this->_server->on <void (const event::status_t)> ("status", &LocalServer::serverStatus, this, _1);
				// Регистрируем коллбэк завершения запроса
				this->_server->on <void (const event::id_t, const uint64_t)> ("complete", &LocalServer::serverComplete, this, _1, _2);
				// Регистрируем коллбэк заголовка запроса
				this->_server->on <void (const event::id_t, const uint64_t, const string_view, const string_view)> ("header", &LocalServer::serverHeader, this, _1, _2, _3, _4);
				// Регистрируем коллбэк трейлера запроса
				this->_server->on <void (const event::id_t, const uint64_t, const string_view, const string_view)> ("trailer", &LocalServer::serverTrailer, this, _1, _2, _3, _4);
				// Регистрируем коллбэк тела запроса
				this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &LocalServer::serverBody, this, _1, _2, _3, _4, _5);
				// Регистрируем коллбэк получения запроса
				this->_server->on <void (const event::id_t, const uint64_t, const proto::http::method_t, const uri_t &)> ("request", &LocalServer::serverRequest, this, _1, _2, _3, _4);
				// Создаём событие уведомителя остановки
				this->_watchdog = this->_notifier.create();
				// Создаём событие уведомителя задач цикла
				this->_taskWatchdog = this->_taskNotifier.create();
				// Регистрируем обработчик уведомителя остановки
				this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &LocalServer::watchdog, this, _1, _2);
				// Регистрируем обработчик задач цикла
				this->_taskNotifier.on <void (const event::id_t, const size_t)> ("trigger", &LocalServer::tasks, this, _1, _2);
				// Выводим успешный результат подготовки
				return true;
			}
			/**
			 * @brief Метод остановки сервера по сигналу уведомителя
			 *
			 * @param eid  идентификатор события уведомителя
			 * @param size размер принятого сигнала
			 *
			 */
			void watchdog(const event::id_t, const size_t) noexcept {
				// Останавливаем серверный цикл событий
				if(this->_server != nullptr)
					// Останавливаем сервер
					this->_server->stop();
			}
			/**
			 * @brief Метод выполнения задач внешнего цикла
			 *
			 * @param eid  идентификатор события уведомителя
			 * @param size размер принятого сигнала
			 *
			 */
			void tasks(const event::id_t, const size_t) noexcept {
				// Извлечённые из очереди задачи
				vector <function <void ()>> pending;
				{
					// Блокируем очередь задач на время извлечения
					locker_t <> lock(this->_taskMutex);
					// Переносим накопленные задачи в локальный список
					pending.swap(this->_tasks);
				}
				/**
				 * Исполняем извлечённые задачи по очереди
				 */
				for(auto & task : pending){
					// Исполняем очередную задачу
					if(task != nullptr)
						// Вызываем задачу
						task();
				}
			}
			/**
			 * @brief Метод обработки статуса сервера
			 *
			 * @param status статус состояния сервера
			 *
			 */
			void serverStatus(const event::status_t status) noexcept {
				// Если сервер запущен — начинаем прослушивание
				if(status == event::status_t::LAUNCHED){
					// Начинаем прослушивание подключений
					this->_server->listen(1024);
					// Отмечаем готовность сервера
					this->_ready = true;
				}
			}
			/**
			 * @brief Метод обработки получения запроса сервером
			 *
			 * @param cid    идентификатор соединения
			 * @param sid    идентификатор потока
			 * @param method метод запроса
			 * @param uri    разобранный адрес запроса
			 *
			 */
			void serverRequest(const event::id_t, const uint64_t, const proto::http::method_t method, const uri_t & uri) noexcept {
				// Запоминаем метод запроса
				this->_method = method;
				// Запоминаем путь запроса
				this->_path = uri.print(uri_t::item_t::REQUEST);
				// Очищаем тело запроса
				this->_body.clear();
				// Увеличиваем счётчик запросов
				this->requestCount++;
				// Сбрасываем счётчик фрагментов тела
				this->bodyChunks = 0;
				// Сбрасываем последний трейлер запроса
				this->lastTrailer.clear();
				// Создаём временный провайдер для имени метода
				proto::http::request_t request(this->_settings.version, method, this->_path);
				// Запоминаем имя метода запроса
				this->lastMethod = string(proto::http::methodName(&request));
				// Запоминаем путь последнего запроса
				this->lastPath = this->_path;
			}
			/**
			 * @brief Метод обработки заголовка запроса
			 *
			 * @param cid   идентификатор соединения
			 * @param sid   идентификатор потока
			 * @param name  имя заголовка
			 * @param value значение заголовка
			 *
			 */
			void serverHeader(const event::id_t, const uint64_t, const string_view name, const string_view value) noexcept {
				// Если это проверяемый заголовок X-Test — запоминаем значение
				if(fmk::compare(name, "X-Test"))
					// Запоминаем значение заголовка X-Test
					this->lastTestHeader = string(value);
			}
			/**
			 * @brief Метод обработки трейлера запроса
			 *
			 * @param cid   идентификатор соединения
			 * @param sid   идентификатор потока
			 * @param name  имя трейлера
			 * @param value значение трейлера
			 *
			 */
			void serverTrailer(const event::id_t, const uint64_t, const string_view name, const string_view value) noexcept {
				// Дописываем трейлер запроса в накопитель
				this->lastTrailer.append(string(name));
				// Дописываем разделитель трейлера
				this->lastTrailer.append("=");
				// Дописываем значение трейлера
				this->lastTrailer.append(string(value));
				// Дописываем разделитель трейлеров
				this->lastTrailer.append(";");
			}
			/**
			 * @brief Метод обработки тела запроса
			 *
			 * @param cid  идентификатор соединения
			 * @param sid  идентификатор потока
			 * @param data буфер данных тела
			 * @param size размер буфера данных тела
			 * @param end  признак завершения тела
			 *
			 */
			void serverBody(const event::id_t, const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
				// Если данные переданы — дописываем их в тело запроса
				if((data != nullptr) && (size > 0)){
					// Дописываем октеты тела запроса
					this->_body.append(reinterpret_cast <const char *> (data), size);
					// Увеличиваем счётчик фрагментов тела
					this->bodyChunks++;
				}
			}
			/**
			 * @brief Метод формирования заголовков ответа с провайдером
			 *
			 * @param code    код состояния ответа
			 * @param message сообщение ответа
			 * @return        заголовки ответа с провайдером
			 *
			 */
			proto::http::headers_t responseHeaders(const uint16_t code = 200, const string & message = "OK") noexcept {
				// Заголовки ответа с провайдером фактической версии
				proto::http::headers_t headers(make_unique <proto::http::response_t> (this->_settings.version, code, message));
				// Добавляем стандартные заголовки ответа (Server, X-Powered-By, Date)
				static_cast <void> (headers.addDefaultHeaders());
				// Выводим заголовки ответа
				return headers;
			}
			/**
			 * @brief Метод обработки завершения запроса сервером
			 *
			 * @param cid идентификатор соединения
			 * @param sid идентификатор потока
			 *
			 */
			void serverComplete(const event::id_t cid, const uint64_t sid) noexcept {
				// Запоминаем тело последнего запроса
				this->lastBody = this->_body;
				// Путь запроса
				const string path = this->_path;
				// Метод запроса в распознанном виде
				const proto::http::method_t method = this->_method;
				// Имя метода запроса
				proto::http::request_t request(this->_settings.version, method, path);
				// Текст имени метода запроса
				const string methodName(proto::http::methodName(&request));
				// Признак метода HEAD
				const bool head = (method == proto::http::method_t::HEAD);
				// Если задано перенаправление стартового пути
				if((this->_settings.redirectCode != 0) && (path == this->_settings.redirectPath)){
					// Заголовки ответа перенаправления
					proto::http::headers_t headers = this->responseHeaders(this->_settings.redirectCode, "Redirect");
					// Устанавливаем адрес перенаправления
					headers.emplace("Location", this->_settings.redirectLocation, proto::http::headers_t::mode_t::REPLACE);
					// Отправляем ответ перенаправления
					this->_server->send(cid, sid, this->_settings.redirectCode, string(proto::http::statusMessage(this->_settings.redirectCode)), headers);
					// Завершаем обработку
					return;
				}
				// Если запрошено перенаправление по пути /redir или /loop
				if((path == "/loop") || (path.rfind("/redir", 0) == 0)){
					// Код перенаправления из пути либо по умолчанию
					uint16_t code = 302;
					// Если путь задаёт код перенаправления
					if(path != "/loop"){
						// Суффикс пути с кодом перенаправления
						const string_view suffix(path.data() + 7, (path.size() - 7));
						// Код перенаправления, разобранный из суффикса
						uint32_t value = 0;
						// Разбираем код перенаправления лексическим модулем
						const auto parsed = lexical::fromChars(suffix.data(), (suffix.data() + suffix.size()), value);
						// Если код перенаправления разобран целиком
						if(parsed && (parsed.ptr == (suffix.data() + suffix.size())))
							// Устанавливаем код перенаправления из пути
							code = static_cast <uint16_t> (value);
					}
					// Адрес перенаправления
					string location = this->_settings.redirectLocation;
					// Если адрес не задан — выбираем путь по умолчанию
					if(location.empty())
						// Устанавливаем путь по умолчанию
						location = ((path == "/loop") ? "/loop" : "/final");
					// Заголовки ответа перенаправления
					proto::http::headers_t headers = this->responseHeaders(code, "Redirect");
					// Устанавливаем адрес перенаправления
					headers.emplace("Location", location, proto::http::headers_t::mode_t::REPLACE);
					// Отправляем ответ перенаправления
					this->_server->send(cid, sid, code, string(proto::http::statusMessage(code)), headers);
					// Завершаем обработку
					return;
				}
				// Если запрошен статусный ответ /status/КОД
				if(path.rfind("/status/", 0) == 0){
					// Код состояния из пути
					uint16_t code = 200;
					// Суффикс пути с кодом состояния
					const string_view suffix(path.data() + 8, (path.size() - 8));
					// Код состояния, разобранный из суффикса
					uint32_t value = 0;
					// Разбираем код состояния лексическим модулем
					const auto parsed = lexical::fromChars(suffix.data(), (suffix.data() + suffix.size()), value);
					// Если код состояния разобран целиком
					if(parsed && (parsed.ptr == (suffix.data() + suffix.size())))
						// Устанавливаем код состояния из пути
						code = static_cast <uint16_t> (value);
					// Заголовки ответа
					proto::http::headers_t headers = this->responseHeaders(code, string(proto::http::statusMessage(code)));
					// Устанавливаем тип содержимого
					headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
					// Текст ответа
					const string body = ("status-" + fmk::itoa <uint16_t> (code, 10));
					// Отправляем статусный ответ
					this->_server->send(cid, sid, code, string(proto::http::statusMessage(code)), headers, body.data(), body.size());
					// Завершаем обработку
					return;
				}
				// Если запрошен ответ 204 без тела
				if(path == "/empty"){
					// Заголовки ответа
					proto::http::headers_t headers = this->responseHeaders(204, "No Content");
					// Отправляем ответ без тела
					this->_server->send(cid, sid, 204, "No Content", headers);
					// Завершаем обработку
					return;
				}
				// Если запрошен потоковый ответ с трейлерами
				if(path == "/trailers"){
					// Заголовки потокового ответа
					proto::http::headers_t headers = this->responseHeaders(200, "OK");
					// Устанавливаем тип содержимого
					headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
					// Отправляем заголовки без завершения
					this->_server->sendHeaders(cid, sid, headers, false);
					// Отправляем первую часть тела
					this->_server->sendData(cid, sid, "part1", 5, false);
					// Отправляем вторую часть тела
					this->_server->sendData(cid, sid, "part2", 5, false);
					// Трейлеры ответа
					proto::http::headers_t trailers;
					// Устанавливаем трейлер контрольной суммы
					trailers.emplace("X-Checksum", "abc123", proto::http::headers_t::mode_t::REPLACE);
					// Отправляем трейлеры с завершением
					this->_server->sendTrailers(cid, sid, trailers);
					// Завершаем обработку
					return;
				}
				// Если запрошен вытягивающий ответ
				if(path == "/pull"){
					// Заголовки потокового ответа
					proto::http::headers_t headers = this->responseHeaders(200, "OK");
					// Устанавливаем тип содержимого
					headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
					// Отправляем заголовки без завершения
					this->_server->sendHeaders(cid, sid, headers, false);
					// Вытягиваемое тело ответа
					auto payload = make_shared <const string> ("pull-body-0123456789");
					// Позиция выданных данных источника
					auto offset = make_shared <size_t> (0);
					// Назначаем вытягивающий источник тела ответа
					this->_server->dataSource(cid, sid, [payload, offset](uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
						// Остаток невыданных данных
						const size_t left = (payload->size() - (* offset));
						// Порция выдачи ограничена пятью октетами
						size_t size = ((left < cap) ? left : cap);
						// Ограничиваем размер порции источника
						if(size > 5)
							// Уменьшаем порцию до пяти октетов
							size = 5;
						// Копируем октеты порции в буфер
						if(size > 0)
							// Копируем данные в буфер
							::memcpy(buffer, (payload->data() + (* offset)), size);
						// Сдвигаем позицию выданных данных
						(* offset) += size;
						// Выставляем признак конца тела
						eof = ((* offset) >= payload->size());
						// Выводим количество выданных октетов
						return static_cast <int64_t> (size);
					});
					// Завершаем обработку
					return;
				}
				// Если запрошен ответ со сжатием
				if((path == "/gzip") || (path == "/deflate") || (path == "/br") || (path == "/zstd") || (path == "/gzip-stream")){
					// Исходное тело ответа
					const string source = "Coding-Payload-0123456789";
					// Метод компрессора
					compressor::method_t codec = compressor::method_t::GZIP;
					// Имя кодирования
					string encoding = "gzip";
					// Выбираем кодек по пути запроса
					if(path == "/deflate"){
						// Устанавливаем Zlib
						codec = compressor::method_t::ZLIB;
						// Устанавливаем имя кодирования
						encoding = "deflate";
					// Кодек Brotli
					} else if(path == "/br") {
						// Устанавливаем Brotli
						codec = compressor::method_t::BROTLI;
						// Устанавливаем имя кодирования
						encoding = "br";
					// Кодек ZStandard
					} else if(path == "/zstd") {
						// Устанавливаем ZStandard
						codec = compressor::method_t::ZSTD;
						// Устанавливаем имя кодирования
						encoding = "zstd";
					}
					// Компрессор тела ответа
					compressor::Block block;
					// Сжатое тело ответа
					vector <uint8_t> compressed;
					// Сжимаем тело ответа выбранным кодеком
					block.compress(source.data(), source.size(), codec, compressed);
					// Если это потоковый сжатый ответ
					if(path == "/gzip-stream"){
						// Заголовки потокового ответа
						proto::http::headers_t headers = this->responseHeaders(200, "OK");
						// Устанавливаем кодирование тела
						headers.emplace("Content-Encoding", encoding, proto::http::headers_t::mode_t::REPLACE);
						// Отправляем заголовки без завершения
						this->_server->sendHeaders(cid, sid, headers, false);
						// Середина сжатого тела
						const size_t half = (compressed.size() / 2);
						// Отправляем первую часть сжатого тела
						this->_server->sendData(cid, sid, compressed.data(), half, false);
						// Отправляем вторую часть с завершением
						this->_server->sendData(cid, sid, (compressed.data() + half), (compressed.size() - half), true);
					// Иначе отправляем фиксированный сжатый ответ
					} else {
						// Заголовки ответа
						proto::http::headers_t headers = this->responseHeaders(200, "OK");
						// Устанавливаем кодирование тела
						headers.emplace("Content-Encoding", encoding, proto::http::headers_t::mode_t::REPLACE);
						// Отправляем сжатый ответ
						this->_server->send(cid, sid, headers, compressed.data(), compressed.size());
					}
					// Завершаем обработку
					return;
				}
				// Если запрошен ответ с произвольным кодеком x-rev
				if(path == "/custom"){
					// Исходное тело ответа
					const string source = "custom-encoding-body";
					// Развёрнутое тело ответа
					string reversed = source;
					// Разворачиваем порядок октетов тела
					::reverse(reversed.begin(), reversed.end());
					// Заголовки ответа
					proto::http::headers_t headers = this->responseHeaders(200, "OK");
					// Устанавливаем произвольное кодирование тела
					headers.emplace("Content-Encoding", "x-rev", proto::http::headers_t::mode_t::REPLACE);
					// Отправляем ответ с развёрнутым телом
					this->_server->send(cid, sid, headers, reversed.data(), reversed.size());
					// Завершаем обработку
					return;
				}
				// Если запрошено большое тело ответа
				if(path == "/big"){
					// Большое тело ответа
					string big;
					// Резервируем размер тела ответа
					big.reserve(200000);
					/**
					 * Формируем большое тело ответа
					 */
					for(size_t i = 0; i < 200000; i++)
						// Дописываем очередной октет тела
						big.push_back(static_cast <char> ('0' + (i % 10)));
					// Заголовки ответа
					proto::http::headers_t headers = this->responseHeaders(200, "OK");
					// Устанавливаем тип содержимого
					headers.emplace("Content-Type", "application/octet-stream", proto::http::headers_t::mode_t::REPLACE);
					// Отправляем большое тело ответа
					this->_server->send(cid, sid, headers, big.data(), big.size());
					// Завершаем обработку
					return;
				}
				// Итоговый ответ перенаправления
				if(path == "/final"){
					// Заголовки ответа
					proto::http::headers_t headers = this->responseHeaders(200, "OK");
					// Устанавливаем заголовок метода
					headers.emplace("X-Method", methodName, proto::http::headers_t::mode_t::REPLACE);
					// Тело итогового ответа
					const string body = ("final:" + methodName + ":" + this->_body);
					// Отправляем итоговый ответ
					this->_server->send(cid, sid, 200, "OK", headers, (head ? nullptr : body.data()), (head ? 0 : body.size()));
					// Завершаем обработку
					return;
				}
				// Ответ эха запроса по умолчанию
				proto::http::headers_t headers = this->responseHeaders(200, "OK");
				// Устанавливаем тип содержимого
				headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
				// Устанавливаем заголовок метода
				headers.emplace("X-Method", methodName, proto::http::headers_t::mode_t::REPLACE);
				// Отправляем эхо тела запроса
				this->_server->send(cid, sid, 200, "OK", headers, (head ? nullptr : this->_body.data()), (head ? 0 : this->_body.size()));
			}
		public:
			/**
			 * @brief Метод запуска сервера
			 *
			 * @return признак успешного запуска
			 *
			 */
			bool start() noexcept {
				// Выбираем свободный порт прослушивания
				this->_port = pickTestPort(this->_settings.basePort);
				// Готовим серверный фасад к запуску
				if(!this->prepare())
					// Выводим отказ подготовки
					return false;
				// Получаем ожидание завершения потока сервера
				this->_waiter = this->_finished.get_future();
				// Запускаем серверный цикл событий в фоновом потоке
				this->_worker = thread([this]() noexcept {
					// Запускаем цикл событий сервера
					this->_server->start();
					// Сигнализируем завершение потока сервера
					this->_finished.set_value();
				});
				/**
				 * Ожидаем готовности прослушивания до двух секунд
				 */
				for(size_t i = 0; (i < 400) && !this->_ready; i++)
					// Ожидаем короткую долю секунды
					this_thread::sleep_for(chrono::milliseconds(5));
				// Выводим признак готовности сервера
				return this->_ready;
			}
			/**
			 * @brief Метод остановки сервера
			 *
			 */
			void stop() noexcept {
				// Если поток сервера запущен — останавливаем его
				if(this->_worker.joinable()){
					// Октет сигнала остановки
					const uint8_t signal = 1;
					// Передаём сигнал остановки через уведомитель
					this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
					// Ожидаем завершения потока сервера
					this->_waiter.wait_for(chrono::seconds(3));
					// Соединяем поток сервера
					this->_worker.join();
				}
			}
			/**
			 * @brief Метод планирования задачи в потоке цикла сервера
			 *
			 * @param task задача для выполнения
			 *
			 */
			void post(function <void ()> task) noexcept {
				// Если задача пустая — выполнять нечего
				if(!task)
					// Выходим из метода
					return;
				{
					// Блокируем очередь задач на время добавления
					locker_t <> lock(this->_taskMutex);
					// Добавляем задачу в очередь
					this->_tasks.push_back(::move(task));
				}
				// Будим цикл событий сервера для выполнения задачи
				if(this->_taskWatchdog > 0){
					// Октет сигнала задачи
					const uint8_t signal = 1;
					// Передаём сигнал задачи через уведомитель
					this->_taskNotifier.trigger(this->_taskWatchdog, &signal, sizeof(signal));
				}
			}
			/**
			 * @brief Метод получения порта сервера
			 *
			 * @return порт прослушивания
			 *
			 */
			uint16_t port() const noexcept {
				// Выводим порт прослушивания
				return this->_port;
			}
			/**
			 * @brief Конструктор класса "LocalServer"
			 *
			 * @param settings настройки сервера
			 *
			 */
			explicit LocalServer(const server_settings_t & settings) noexcept :
			 _port(0), bodyChunks(0), requestCount(0), _watchdog(0), _taskWatchdog(0),
			 _ready(false), _settings(settings), _method(proto::http::method_t::NONE),
			 _path{""}, _body{""}, lastPath{""}, lastBody{""}, lastMethod{""}, lastTrailer{""},
			 lastTestHeader{""}, _server(nullptr) {}
			/**
			 * @brief Деструктор класса "LocalServer"
			 *
			 */
			~LocalServer() noexcept {
				// Останавливаем сервер при разрушении
				this->stop();
			}
	} local_server_t;

	/**
	 * @brief Класс проверки автоматического переключения протокола при перенаправлении
	 *
	 * @details Выполняет один запрос через фасад с автоматическими перенаправлениями:
	 *          первый origin отвечает кодом перенаправления на второй, после чего фасад
	 *          переподключается и выбирает фронт по новому ALPN.
	 *
	 */
	typedef class FacadeSwitch {
		private:
			// Признак завершения обмена
			bool _done;
			// Признак отказа обмена
			bool _failed;
			// Код состояния ответа
			uint16_t _code;
			// Порт первого origin
			uint16_t _port;
		private:
			// Идентификатор контекста TLS транспортного уровня
			tls::coder::id_t _ctl;
		private:
			// Собранное тело ответа
			string _body;
		private:
			// Клиентский фасад WEB
			unique_ptr <client::web_t> _client;
			// Обещание завершения обмена
			shared_ptr <promise <void>> _finished;
		private:
			// Уведомление о завершении обмена
			function <void ()> _notify;
			// Функция планирования задач внешнего цикла
			function <void (function <void ()>)> _post;
		private:
			/**
			 * @brief Метод определения версии HTTP для заголовков запроса
			 *
			 * @return версия HTTP по согласованному ALPN
			 *
			 */
			proto::http::version_t requestVersion() noexcept {
				// Идентификатор согласованного протокола ALPN
				const uint8_t selected = tls::coder::alpn::get(this->_ctl);
				// Список настроенных протоколов ALPN
				const vector <tls::coder::alpn_t> protocols = tls::coder::alpn::protocols(this->_ctl);
				/**
				 * Ищем согласованный протокол в списке
				 */
				for(const auto & item : protocols)
					// Если протокол согласован и равен h2 — выводим HTTP/2
					if((item.id == selected) && (item.protocol == "h2"))
						// Выводим HTTP/2
						return proto::http::version_t::HTTP2;
				// По умолчанию используется HTTP/1.1
				return proto::http::version_t::HTTP1_1;
			}
			/**
			 * @brief Метод отложенного уведомления о завершении обмена
			 *
			 */
			void notifyDone() noexcept {
				// Если задан внешний цикл и обещание завершения
				if(this->_post && this->_finished){
					// Захватываем обещание для отложенной задачи
					auto finished = this->_finished;
					// Планируем уведомление после выхода из колбэка
					this->_post([finished]() noexcept {
						/**
						 * Выполняем перехват ошибок
						 */
						try {
							// Устанавливаем значение завершения обмена
							finished->set_value();
						/**
						 * Если возникает ошибка
						 */
						} catch(const exception &) {}
					});
				// Иначе вызываем прямое уведомление
				} else if(this->_notify)
					// Вызываем уведомление о завершении обмена
					this->_notify();
			}
			/**
			 * @brief Метод обработки открытия соединения клиентом
			 *
			 * @param sid идентификатор потока
			 *
			 */
			void clientOpen(const uint64_t) noexcept {
				// Версия HTTP для провайдера запроса
				const proto::http::version_t version = this->requestVersion();
				// Заголовки запроса с провайдером
				proto::http::headers_t headers(make_unique <proto::http::request_t> (version, proto::http::method_t::GET, "/start"));
				// Устанавливаем заголовок адресата
				headers.emplace("Host", fmk::format("127.0.0.1:%u", this->_port), proto::http::headers_t::mode_t::REPLACE);
				// Добавляем стандартные заголовки запроса (User-Agent)
				static_cast <void> (headers.addDefaultHeaders());
				// Отправляем запрос
				this->_client->send(headers);
			}
			/**
			 * @brief Метод обработки строки состояния ответа
			 *
			 * @param rid  идентификатор запроса
			 * @param code код состояния ответа
			 *
			 */
			void clientResponse(const uint64_t, const uint16_t code, const string &) noexcept {
				// Запоминаем код состояния ответа
				this->_code = code;
			}
			/**
			 * @brief Метод обработки тела ответа
			 *
			 * @param rid  идентификатор запроса
			 * @param data буфер данных тела
			 * @param size размер буфера данных тела
			 * @param end  признак завершения тела
			 *
			 */
			void clientBody(const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
				// Если данные переданы — дописываем их в тело ответа
				if((data != nullptr) && (size > 0))
					// Дописываем октеты тела ответа
					this->_body.append(reinterpret_cast <const char *> (data), size);
			}
			/**
			 * @brief Метод обработки завершения ответа
			 *
			 * @param rid идентификатор запроса
			 *
			 */
			void clientComplete(const uint64_t) noexcept {
				// Отмечаем успешное завершение обмена
				this->_done = true;
				// Откладываем уведомление ожидающего о завершении обмена
				this->notifyDone();
			}
			/**
			 * @brief Метод обработки отказа фасада
			 *
			 * @param code код отказа
			 *
			 */
			void clientError(const uint16_t) noexcept {
				// Помечаем отказ обмена
				this->_failed = true;
				// Откладываем уведомление ожидающего о завершении обмена
				this->notifyDone();
			}
		public:
			/**
			 * @brief Метод выполнения обмена с автоматическим перенаправлением
			 *
			 * @param port порт первого origin
			 * @param code итоговый код ответа
			 * @param body итоговое тело ответа
			 * @return     признак успешного обмена
			 *
			 */
			bool execute(const uint16_t port, uint16_t & code, string & body, const function <void (function <void ()>)> & post) noexcept {
				// Сбрасываем код и тело ответа
				this->_code = 0;
				// Запоминаем порт первого origin
				this->_port = port;
				// Сбрасываем признаки обмена
				this->_done = false;
				// Задаём значение _failed
				this->_failed = false;
				// Очищаем тело прошлого ответа
				this->_body.clear();
				// Шаблон контекста безопасности клиента
				const tls::coder::id_t cts = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
				// Устанавливаем имя сервера для SNI
				tls::coder::sni::set(cts, "localhost");
				// Отключаем проверку сертификата локального стенда
				tls::coder::sni::validate(cts, false);
				// Устанавливаем оба протокола ALPN
				tls::coder::alpn::set(cts, {tls::coder::alpn_t{0, "http/1.1"}, tls::coder::alpn_t{1, "h2"}});
				// Создаём транспортный контекст безопасности клиента
				this->_ctl = tls::coder::io::transport(cts);
				// Создаём клиентский фасад WEB на контексте безопасности
				this->_client = make_unique <client::web_t> (this->_ctl);
				// Создаём событие клиента потокового транспорта TCP
				this->_client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем опции неблокирующего обмена
				this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес первого origin
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт первого origin
				this->_client->setTargetPort(this->_port);
				// Устанавливаем автоматический выбор версии HTTP по ALPN
				this->_client->version(proto::http::version_t::NONE);
				// Включаем автоматические перенаправления
				this->_client->redirects(10);
				// Регистрируем коллбэк открытия соединения
				this->_client->on <void (const uint64_t)> ("open", &FacadeSwitch::clientOpen, this, _1);
				// Регистрируем коллбэк отказа фасада
				this->_client->on <void (const uint16_t)> ("error", &FacadeSwitch::clientError, this, _1);
				// Регистрируем коллбэк завершения ответа
				this->_client->on <void (const uint64_t)> ("complete", &FacadeSwitch::clientComplete, this, _1);
				// Регистрируем коллбэк строки состояния ответа
				this->_client->on <void (const uint64_t, const uint16_t, const string &)> ("response", &FacadeSwitch::clientResponse, this, _1, _2, _3);
				// Регистрируем коллбэк тела ответа
				this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &FacadeSwitch::clientBody, this, _1, _2, _3, _4);
				// Обещание завершения обмена во внешнем цикле
				this->_finished = make_shared <promise <void>> ();
				// Ожидание завершения обмена во внешнем цикле
				future <void> waiter = this->_finished->get_future();
				// Запоминаем функцию планирования задач внешнего цикла
				this->_post = post;
				// Запускаем клиент во внешнем цикле
				if(this->_client != nullptr)
					// Запускаем клиент
					this->_client->start();
				// Ожидаем завершения обмена до восьми секунд
				if(waiter.wait_for(chrono::seconds(8)) == future_status::timeout){
					// Помечаем отказ по таймауту
					this->_failed = true;
					// Планируем остановку клиента в потоке внешнего цикла
					post([this]() noexcept {
						// Останавливаем клиент во внешнем цикле
						if(this->_client != nullptr)
							// Останавливаем клиент
							this->_client->stop();
					});
					// Ожидаем остановки клиента после таймаута
					waiter.wait_for(chrono::seconds(3));
				}
				// Сбрасываем уведомление о завершении обмена
				this->_notify = nullptr;
				// Снимаем колбэки потребителя с клиентского фасада
				if(this->_client != nullptr)
					// Очищаем функции обратного вызова клиента
					this->_client->callback(callback_t());
				// Удерживаем клиентский фасад до остановки внешнего цикла
				if(this->_client != nullptr)
					// Переносим клиентский фасад в общий склад
					runner_t::park(::move(this->_client));
				// Задаём значение _post
				this->_post = nullptr;
				// Сбрасываем обещание и функцию внешнего цикла
				this->_finished = nullptr;
				// Выводим код и тело ответа
				code = this->_code;
				// Задаём значение body
				body = this->_body;
				// Выводим признак успешного обмена
				return (this->_done && !this->_failed && (this->_code == 200));
			}
			/**
			 * @brief Конструктор класса "FacadeSwitch"
			 *
			 */
			explicit FacadeSwitch() noexcept :
			 _done(false), _failed(false),
			 _code(0), _port(0), _ctl(0), _body{""},
			 _client(nullptr), _finished(nullptr),
			 _notify(nullptr),  _post(nullptr) {}
	} facade_switch_t;

	/**
	 * @brief Класс последовательного прогона сценариев
	 *
	 */
	typedef class Suite {
		private:
			// Число пройденных проверок
			size_t _passed;
			// Число проваленных проверок
			size_t _failed;
		private:
			// Удерживаемые локальные серверы сценариев
			vector <unique_ptr <local_server_t>> _servers;
		private:
			// Функция планирования задач в потоке цикла активного сервера
			function <void (function <void ()>)> _post;
		private:
			/**
			 * @brief Метод вывода итога одной проверки
			 *
			 * @param name название проверки
			 * @param ok   результат проверки
			 * @param info пояснение к результату
			 *
			 */
			void check(const string & name, const bool ok, const string & info = "") noexcept {
				// Если проверка пройдена — увеличиваем счётчик успешных
				if(ok)
					// Увеличиваем счётчик пройденных проверок
					this->_passed++;
				// Иначе увеличиваем счётчик проваленных
				else
					// Увеличиваем счётчик проваленных проверок
					this->_failed++;
				// Выводим итог проверки
				cout << (ok ? "[PASS] " : "[FAIL] ") << name << ((info.empty() ? "" : (" — " + info))) << endl;
			}
			/**
			 * @brief Метод создания удерживаемого локального сервера
			 *
			 * @param settings настройки сервера
			 * @return         созданный локальный сервер
			 *
			 */
			local_server_t & makeServer(const server_settings_t & settings) noexcept {
				// Создаём локальный сервер с удержанием до конца работы набора
				this->_servers.push_back(make_unique <local_server_t> (settings));
				// Выводим созданный локальный сервер
				return *this->_servers.back();
			}
			/**
			 * @brief Метод остановки сервера с освобождением удерживаемых клиентов
			 *
			 * @param server локальный сервер, владеющий циклом событий
			 *
			 */
			void release(local_server_t & server) noexcept {
				// Останавливаем цикл сервера с удержанием всех клиентов до конца процесса
				server.stop();
			}
			/**
			 * @brief Метод формирования URL локального сервера
			 *
			 * @param host     хост сервера
			 * @param port     порт сервера
			 * @param path     путь запроса
			 * @param tls      признак HTTPS
			 * @param ipv6     признак IPv6-хоста
			 * @return         адрес запроса
			 *
			 */
			string url(const string & host, const uint16_t port, const string & path, const bool tls = false, const bool ipv6 = false) noexcept {
				// Форматируем хост с квадратными скобками для IPv6
				const string address = (ipv6 ? ("[" + host + "]") : host);
				// Выводим полный адрес запроса
				return fmk::format("%s://%s:%u%s", (tls ? "https" : "http"), address.c_str(), port, path.c_str());
			}
			/**
			 * @brief Метод привязки раннера к потоку цикла локального сервера
			 *
			 * @param server локальный сервер, владеющий циклом событий
			 *
			 */
			void attach(local_server_t & server) noexcept {
				// Запоминаем функцию планирования задач в потоке сервера
				this->_post = [&server](function <void ()> task) noexcept {
					// Планируем задачу в потоке цикла сервера
					server.post(::move(task));
				};
			}
			/**
			 * @brief Метод подготовки параметров запроса к внешнему циклу
			 *
			 * @param options параметры запроса
			 * @return        параметры с привязанным внешним циклом
			 *
			 */
			options_t bind(options_t options) noexcept {
				// Если цикл сервера привязан — включаем внешний режим
				if(this->_post){
					// Разрешаем повторы шага при редком таймауте внешнего цикла
					options.retries = 3;
					// Устанавливаем короткий сторожевой таймаут локального стенда
					options.timeout = 2000;
					// Устанавливаем функцию планирования задач
					options.post = this->_post;
					// Включаем работу во внешнем цикле
					options.externalLoop = true;
				}
				// Выводим подготовленные параметры
				return options;
			}
		public:
			/**
			 * @brief Метод проверки всех HTTP-методов
			 *
			 */
			void methods() noexcept {
				// Настройки сервера HTTP/1.1
				server_settings_t http1;
				// Устанавливаем ALPN HTTP/1.1
				http1.alpn = "http/1.1";
				// Устанавливаем базовый порт сервера HTTP/1.1
				http1.basePort = 25500;
				// Устанавливаем версию HTTP/1.1
				http1.version = proto::http::version_t::HTTP1_1;
				// Настройки сервера HTTP/2 h2c
				server_settings_t http2 = http1;
				// Устанавливаем версию HTTP/2
				http2.version = proto::http::version_t::HTTP2;
				// Устанавливаем базовый порт сервера HTTP/2 h2c
				http2.basePort = 25520;
				// Настройки сервера HTTP/3 QUIC
				server_settings_t http3 = http1;
				// Устанавливаем тип сокета QUIC
				http3.type = event::type_t::DATAGRAM;
				// Устанавливаем транспорт QUIC
				http3.protocol = event::protocol_t::QUIC;
				// Устанавливаем версию HTTP/3
				http3.version = proto::http::version_t::HTTP3;
				// Включаем TLS для QUIC
				http3.tls = true;
				// Устанавливаем базовый порт сервера HTTP/3 QUIC
				http3.basePort = 25540;
				// Список проверяемых методов
				const vector <string> list = {"OPTIONS", "GET", "HEAD", "POST", "PUT", "PATCH", "DELETE", "TRACE", "PURGE"};
				// Проверяемые транспорты: HTTP/1.1, HTTP/2 h2c, HTTP/3 QUIC
				const vector <pair <version_t, server_settings_t>> modes = {
					{version_t::HTTP1_1, http1},
					{version_t::HTTP2, http2},
					{version_t::HTTP3, http3}
				};
				/**
				 * Проверяем методы на каждом транспорте
				 */
				for(const auto & item : modes){
					// Запускаем локальный сервер выбранного транспорта
					local_server_t & server = this->makeServer(item.second);
					// Если сервер не запущен — отмечаем отказ
					if(!server.start()){
						// Отмечаем отказ запуска сервера
						this->check("methods transport", false, "server start failed");
						// Переходим к следующему транспорту
						continue;
					}
					// Привязываем раннер к потоку цикла сервера
					this->attach(server);
					/**
					 * Проверяем каждый метод
					 */
					for(const string & method : list){
						// Параметры запроса
						options_t options;
						// Устанавливаем адрес эхо-запроса
						options.url = this->url("127.0.0.1", server.port(), "/echo");
						// Устанавливаем проверяемый метод
						options.method = method;
						// Устанавливаем версию HTTP
						options.version = item.first;
						// Для QUIC отключаем проверку сертификата
						options.insecure = (item.first == version_t::HTTP3);
						// Тело задаём для методов с телом
						if((method == "POST") || (method == "PUT") || (method == "PATCH") || (method == "DELETE") || (method == "PURGE"))
							// Устанавливаем тело запроса
							options.body = ("body-" + method);
						// Отправляем запрос
						runner_t runner;
						// Получаем итоги запроса
						const result_t result = runner.execute(this->bind(options));
						// Ожидаемое тело ответа
						const string expected = ((method == "HEAD") ? string("") : options.body);
						// Проверяем код, метод на сервере и тело ответа
						const bool ok = (
							result.ok && (result.last.code == 200) &&
							(server.lastMethod == method) &&
							(result.last.body == expected) &&
							(!result.last.hasHeaders || (result.last.headers.at("X-Method") == method))
						);
						// Отмечаем итог проверки метода
						this->check(("method " + method + " " + result.last.protocol), ok, (ok ? "" : ("code=" + fmk::itoa <uint16_t> (result.last.code, 10) + " server=" + server.lastMethod + " body=" + result.last.body + " error=" + result.last.error)));
					}
					// Останавливаем сервер и освобождаем удерживаемых клиентов
					this->release(server);
				}
				// Отвязываем внешний цикл после остановки сервера
				this->_post = nullptr;
			}
			/**
			 * @brief Метод проверки режимов отправки тела и трейлеров
			 *
			 */
			void bodyModes() noexcept {
				// Настройки локального сервера HTTP/1.1
				server_settings_t settings;
				// Устанавливаем базовый порт сервера
				settings.basePort = 25560;
				// Устанавливаем версию HTTP/1.1 и базовый порт
				settings.version = proto::http::version_t::HTTP1_1;
				// Запускаем локальный сервер
				local_server_t & server = this->makeServer(settings);
				// Если сервер не запущен — отмечаем отказ
				if(!server.start()){
					// Отмечаем отказ запуска сервера
					this->check("body modes server", false, "server start failed");
					// Выходим из сценария
					return;
				}
				// Привязываем раннер к потоку цикла сервера
				this->attach(server);
				// Адрес эхо-запроса
				const string address = this->url("127.0.0.1", server.port(), "/echo");
				// Проверяем фиксированную отправку тела
				{
					// Параметры запроса
					options_t options;
					// Устанавливаем адрес и метод
					options.url = address;
					// Задаём значение options.method
					options.method = "POST";
					// Устанавливаем тело фиксированного запроса
					options.body = "fixed-request-body";
					// Устанавливаем пользовательский заголовок
					options.headers.emplace_back("X-Test", "header-value");
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем фиксированную отправку
					this->check("body fixed", (result.ok && (result.last.body == "fixed-request-body") && (server.lastBody == "fixed-request-body") && (server.lastTestHeader == "header-value")), ("error=" + result.last.error + " resp=" + result.last.body + " req=" + server.lastBody + " hdr=" + server.lastTestHeader + " code=" + fmk::itoa <uint16_t> (result.last.code, 10)));
				}
				// Проверяем потоковую отправку тела с трейлерами
				{
					// Параметры запроса
					options_t options;
					// Устанавливаем адрес и метод
					options.url = address;
					// Задаём значение options.method
					options.method = "PUT";
					// Устанавливаем потоковый режим
					options.mode = body_mode_t::STREAM;
					// Устанавливаем тело потокового запроса
					options.body = "stream-request-body";
					// Устанавливаем трейлер запроса
					options.trailers.emplace_back("X-Req-Trailer", "trailer-value");
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем потоковую отправку и трейлеры запроса
					this->check("body stream + request trailers", (result.ok && (result.last.body == "stream-request-body") && (server.lastTrailer.find("X-Req-Trailer=trailer-value") != string::npos)), ("error=" + result.last.error + " trailer=" + server.lastTrailer));
				}
				// Проверяем вытягивающую отправку тела
				{
					// Параметры запроса
					options_t options;
					// Устанавливаем адрес и метод
					options.url = address;
					// Устанавливаем порцию вытягивающего источника
					options.pullChunk = 3;
					// Задаём значение options.method
					options.method = "POST";
					// Устанавливаем вытягивающий режим
					options.mode = body_mode_t::PULL;
					// Устанавливаем тело вытягиваемого запроса
					options.body = "pull-request-body";
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем вытягивающую отправку и разбиение на фрагменты
					this->check("body pull source", (result.ok && (result.last.body == "pull-request-body") && (server.bodyChunks > 1)), ("error=" + result.last.error + " chunks=" + fmk::itoa <uint64_t> (static_cast <uint64_t> (server.bodyChunks), 10)));
				}
				// Проверяем сжатие тела запроса GZip
				{
					// Параметры запроса
					options_t options;
					// Устанавливаем адрес и метод
					options.url = address;
					// Задаём значение options.method
					options.method = "POST";
					// Включаем сжатие тела запроса
					options.requestGzip = true;
					// Устанавливаем тело запроса
					options.body = "gzip-request-body";
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем декодирование сжатого запроса сервером
					this->check("request gzip", (result.ok && (server.lastBody == "gzip-request-body") && (result.last.body == "gzip-request-body")), ("error=" + result.last.error + " server=" + server.lastBody));
				}
				// Проверяем трейлеры ответа
				{
					// Параметры запроса
					options_t options;
					// Устанавливаем адрес потокового ответа с трейлерами
					options.url = this->url("127.0.0.1", server.port(), "/trailers");
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем тело и трейлеры ответа
					this->check("response trailers", (result.ok && (result.last.body == "part1part2") && result.last.hasTrailers && (result.last.trailers.at("X-Checksum") == "abc123")), ("error=" + result.last.error + " body=" + result.last.body));
				}
				// Проверяем вытягивающий ответ
				{
					// Параметры запроса
					options_t options;
					// Устанавливаем адрес вытягивающего ответа
					options.url = this->url("127.0.0.1", server.port(), "/pull");
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем вытянутое тело ответа
					this->check("response pull source", (result.ok && (result.last.body == "pull-body-0123456789")), ("error=" + result.last.error + " body=" + result.last.body));
				}
				// Проверяем большое тело ответа
				{
					// Параметры запроса
					options_t options;
					// Устанавливаем адрес большого ответа
					options.url = this->url("127.0.0.1", server.port(), "/big");
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем размер и границы большого тела ответа
					const bool ok = (result.ok && (result.last.body.size() == 200000) && (result.last.body.front() == '0') && (result.last.body.back() == '9'));
					// Отмечаем итог проверки большого тела
					this->check("large response body", ok, ("error=" + result.last.error + " size=" + fmk::itoa <uint64_t> (static_cast <uint64_t> (result.last.body.size()), 10)));
				}
				// Проверяем статусные ответы 204 и 404
				{
					// Параметры запроса
					options_t options;
					// Устанавливаем адрес ответа 204
					options.url = this->url("127.0.0.1", server.port(), "/empty");
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем ответ 204 без тела
					this->check("status 204 empty", (result.ok && (result.last.code == 204) && result.last.body.empty()), ("code=" + fmk::itoa <uint16_t> (result.last.code, 10) + " error=" + result.last.error));
				}
				{
					// Параметры запроса
					options_t options;
					// Устанавливаем адрес ответа 404
					options.url = this->url("127.0.0.1", server.port(), "/status/404");
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем ответ 404 с телом
					this->check("status 404 body", (result.ok && (result.last.code == 404) && (result.last.body == "status-404")), ("code=" + fmk::itoa <uint16_t> (result.last.code, 10) + " body=" + result.last.body));
				}
				// Останавливаем сервер и освобождаем удерживаемых клиентов
				this->release(server);
				// Отвязываем внешний цикл после остановки сервера
				this->_post = nullptr;
			}
			/**
			 * @brief Метод проверки сжатия ответов
			 *
			 */
			void compression() noexcept {
				// Настройки локального сервера HTTP/1.1
				server_settings_t settings;
				// Задаём значение settings.basePort
				settings.basePort = 25580;
				// Устанавливаем версию HTTP/1.1 и базовый порт
				settings.version = proto::http::version_t::HTTP1_1;
				// Запускаем локальный сервер
				local_server_t & server = this->makeServer(settings);
				// Если сервер не запущен — отмечаем отказ
				if(!server.start()){
					// Отмечаем отказ запуска сервера
					this->check("compression server", false, "server start failed");
					// Выходим из сценария
					return;
				}
				// Привязываем раннер к потоку цикла сервера
				this->attach(server);
				// Список проверяемых кодирований
				const vector <pair <string, string>> codecs = {
					{"/gzip", "Coding-Payload-0123456789"},
					{"/deflate", "Coding-Payload-0123456789"},
					{"/br", "Coding-Payload-0123456789"},
					{"/zstd", "Coding-Payload-0123456789"},
					{"/gzip-stream", "Coding-Payload-0123456789"},
					{"/custom", "custom-encoding-body"}
				};
				/**
				 * Проверяем каждый кодек
				 */
				for(const auto & item : codecs){
					// Параметры запроса
					options_t options;
					// Включаем произвольный кодек x-rev
					options.customCodec = true;
					// Устанавливаем адрес запроса
					options.url = this->url("127.0.0.1", server.port(), item.first);
					// Включаем встроенные кодеки сжатия
					options.compressors = {"gzip", "deflate", "br", "zstd"};
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем декодированное тело ответа
					this->check(("compression " + item.first), (result.ok && (result.last.body == item.second)), ("error=" + result.last.error + " body=" + result.last.body));
				}
				// Останавливаем сервер и освобождаем удерживаемых клиентов
				this->release(server);
				// Отвязываем внешний цикл после остановки сервера
				this->_post = nullptr;
			}
			/**
			 * @brief Метод проверки HTTP-авторизации
			 *
			 */
			void auth() noexcept {
				// Список проверяемых схем авторизации
				const vector <pair <scheme_t, proto::http::auth_t::type_t>> schemes = {
					{scheme_t::BASIC, proto::http::auth_t::type_t::BASIC},
					{scheme_t::DIGEST, proto::http::auth_t::type_t::DIGEST},
					{scheme_t::BEARER, proto::http::auth_t::type_t::BEARER},
					{scheme_t::HMAC, proto::http::auth_t::type_t::HMAC}
				};
				// Базовый порт серверов авторизации
				uint16_t basePort = 25600;
				/**
				 * Проверяем каждую схему авторизации
				 */
				for(const auto & item : schemes){
					// Настройки локального сервера
					server_settings_t settings;
					// Устанавливаем базовый порт сервера
					settings.basePort = basePort;
					// Устанавливаем схему авторизации сервера
					settings.scheme = item.second;
					// Устанавливаем версию HTTP/1.1
					settings.version = proto::http::version_t::HTTP1_1;
					// Сдвигаем базовый порт для следующей схемы
					basePort = static_cast <uint16_t> (basePort + 20);
					// Запускаем локальный сервер
					local_server_t & server = this->makeServer(settings);
					// Если сервер не запущен — отмечаем отказ
					if(!server.start()){
						// Отмечаем отказ запуска сервера
						this->check("auth server", false, "server start failed");
						// Переходим к следующей схеме
						continue;
					}
					// Привязываем раннер к потоку цикла сервера
					this->attach(server);
					// Параметры запроса
					options_t options;
					// Устанавливаем адрес запроса
					options.url = this->url("127.0.0.1", server.port(), "/echo");
					// Устанавливаем метод POST с телом
					options.method = "POST";
					// Устанавливаем тело запроса
					options.body = "auth-body";
					// Устанавливаем схему авторизации
					options.scheme = item.first;
					// Устанавливаем алгоритм хэширования
					options.hash = "SHA256";
					// Устанавливаем метку HMAC
					options.label = "sig1";
					// Устанавливаем логин и пароль
					options.user = "login";
					// Задаём значение options.pass
					options.pass = "secret";
					// Устанавливаем токен Bearer
					options.token = "token";
					// Устанавливаем ключ HMAC
					options.keyId = "test-key";
					// Задаём значение options.key
					options.key = "shared-secret-key";
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем успешную авторизацию и тело ответа
					this->check(("auth " + fmk::itoa <uint16_t> (static_cast <uint16_t> (item.second), 10)), (result.ok && (result.last.code == 200) && (result.last.body == "auth-body")), ("code=" + fmk::itoa <uint16_t> (result.last.code, 10) + " error=" + result.last.error));
					// Проверяем отказ при неверных учётных данных
					options_t bad = options;
					// Устанавливаем неверный пароль или токен
					bad.pass = "wrong";
					// Задаём значение bad.token
					bad.token = "wrong";
					// Задаём значение bad.key
					bad.key = "wrong-key";
					// Отправляем запрос с неверными данными
					runner_t badRunner;
					// Получаем итоги запроса с неверными данными
					const result_t rejected = badRunner.execute(this->bind(bad));
					// Проверяем отказ авторизации
					this->check(("auth reject " + fmk::itoa <uint16_t> (static_cast <uint16_t> (item.second), 10)), (rejected.ok && (rejected.last.code == 401)), ("code=" + fmk::itoa <uint16_t> (rejected.last.code, 10) + " error=" + rejected.last.error));
					// Останавливаем сервер и освобождаем удерживаемых клиентов
					this->release(server);
					// Отвязываем внешний цикл после остановки сервера
					this->_post = nullptr;
				}
			}
			/**
			 * @brief Метод проверки перенаправлений и переключения протоколов
			 *
			 */
			void redirects() noexcept {
				// Настройки локального сервера HTTP/1.1
				server_settings_t settings;
				// Устанавливаем версию HTTP/1.1 и базовый порт
				settings.version = proto::http::version_t::HTTP1_1;
				// Задаём значение settings.basePort
				settings.basePort = 25700;
				// Запускаем локальный сервер
				local_server_t & server = this->makeServer(settings);
				// Если сервер не запущен — отмечаем отказ
				if(!server.start()){
					// Отмечаем отказ запуска сервера
					this->check("redirects server", false, "server start failed");
					// Выходим из сценария
					return;
				}
				// Привязываем раннер к потоку цикла сервера
				this->attach(server);
				// Проверяем коды 301 и 302 для POST со сменой метода на GET
				const vector <string> getCodes = {"301", "302", "303"};
				/**
				 * Проверяем коды переписывания метода на GET
				 */
				for(const string & codeText : getCodes){
					// Параметры запроса
					options_t options;
					// Включаем следование перенаправлениям
					options.follow = true;
					// Устанавливаем метод POST
					options.method = "POST";
					// Устанавливаем тело запроса
					options.body = "redirect-body";
					// Устанавливаем адрес перенаправления
					options.url = this->url("127.0.0.1", server.port(), ("/redir/" + codeText));
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем переход и смену метода на GET
					const bool ok = (result.ok && (result.last.code == 200) && (result.last.body == "final:GET:") && (result.hops.size() == 2));
					// Отмечаем итог проверки кода
					this->check(("redirect " + codeText + " POST -> GET"), ok, ("body=" + result.last.body + " hops=" + fmk::itoa <uint64_t> (static_cast <uint64_t> (result.hops.size()), 10) + " error=" + result.last.error));
				}
				// Проверяем сохранение метода и тела для 307 и 308
				const vector <pair <string, string>> keepCodes = {{"307", "POST"}, {"308", "PUT"}};
				/**
				 * Проверяем коды сохранения метода и тела
				 */
				for(const auto & item : keepCodes){
					// Параметры запроса
					options_t options;
					// Включаем следование перенаправлениям
					options.follow = true;
					// Устанавливаем тело запроса
					options.body = "keep-body";
					// Устанавливаем метод запроса
					options.method = item.second;
					// Устанавливаем адрес перенаправления
					options.url = this->url("127.0.0.1", server.port(), ("/redir/" + item.first));
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Ожидаемое тело итогового ответа
					const string expected = ("final:" + item.second + ":keep-body");
					// Проверяем сохранение метода и тела
					const bool ok = (result.ok && (result.last.code == 200) && (result.last.body == expected) && (result.hops.size() == 2));
					// Отмечаем итог проверки кода
					this->check(("redirect " + item.first + " keeps method and body"), ok, ("body=" + result.last.body + " error=" + result.last.error));
				}
				// Проверяем отключённое следование перенаправлениям
				{
					// Параметры запроса
					options_t options;
					// Отключаем следование перенаправлениям
					options.follow = false;
					// Устанавливаем адрес перенаправления
					options.url = this->url("127.0.0.1", server.port(), "/redir/301");
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем получение исходного ответа 301
					this->check("redirect disabled", (result.ok && (result.last.code == 301) && (result.hops.size() == 1)), ("code=" + fmk::itoa <uint16_t> (result.last.code, 10)));
				}
				// Проверяем предел перенаправлений на петле
				{
					// Параметры запроса
					options_t options;
					// Включаем следование перенаправлениям
					options.follow = true;
					// Устанавливаем предел в три перехода
					options.redirects = 3;
					// Устанавливаем адрес петли перенаправлений
					options.url = this->url("127.0.0.1", server.port(), "/loop");
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем отказ по пределу перенаправлений
					this->check("redirect limit loop", (!result.ok && (result.last.error == "too many redirects") && (result.hops.size() == 4)), ("error=" + result.last.error + " hops=" + fmk::itoa <uint64_t> (static_cast <uint64_t> (result.hops.size()), 10)));
				}
				// Останавливаем базовый сервер и освобождаем удерживаемых клиентов
				this->release(server);
				// Отвязываем внешний цикл после остановки сервера
				this->_post = nullptr;
				// Проверяем переключение HTTP/2 -> HTTP/1.1 и обратное через редирект
				server_settings_t settingsA;
				// Первый сервер TLS с ALPN h2
				settingsA.version = proto::http::version_t::HTTP2;
				// Задаём значение settingsA.tls
				settingsA.tls = true;
				// Задаём значение settingsA.multi
				settingsA.multi = true;
				// Задаём значение settingsA.alpn
				settingsA.alpn = "h2";
				// Задаём значение settingsA.basePort
				settingsA.basePort = 25740;
				// Первый сервер перенаправляет на путь /final второго сервера
				settingsA.redirectCode = 302;
				// Задаём значение settingsA.redirectPath
				settingsA.redirectPath = "/start";
				// Настройки второго сервера TLS с ALPN http/1.1
				server_settings_t settingsB;
				// Задаём значение settingsB.version
				settingsB.version = proto::http::version_t::HTTP1_1;
				// Задаём значение settingsB.tls
				settingsB.tls = true;
				// Задаём значение settingsB.multi
				settingsB.multi = true;
				// Задаём значение settingsB.alpn
				settingsB.alpn = "http/1.1";
				// Задаём значение settingsB.basePort
				settingsB.basePort = 25760;
				// Запускаем второй сервер раньше, чтобы знать его порт
				local_server_t & serverB = this->makeServer(settingsB);
				// Если второй сервер не запущен — отмечаем отказ
				if(!serverB.start()){
					// Отмечаем отказ запуска сервера
					this->check("protocol switch server B", false, "server start failed");
					// Выходим из сценария
					return;
				}
				// Привязываем раннер к потоку цикла второго сервера
				this->attach(serverB);
				// Устанавливаем адрес перенаправления первого сервера на второй
				settingsA.redirectLocation = this->url("127.0.0.1", serverB.port(), "/final", true);
				// Запускаем первый сервер
				local_server_t & serverA = this->makeServer(settingsA);
				// Если первый сервер не запущен — отмечаем отказ
				if(!serverA.start()){
					// Отмечаем отказ запуска сервера
					this->check("protocol switch server A", false, "server start failed");
					// Останавливаем второй сервер и освобождаем удерживаемых клиентов
					this->release(serverB);
					// Выходим из сценария
					return;
				}
				// Проверяем ручное следование с переключением HTTP/2 -> HTTP/1.1
				{
					// Параметры запроса
					options_t options;
					// Включаем следование перенаправлениям
					options.follow = true;
					// Отключаем проверку сертификата локального стенда
					options.insecure = true;
					// Устанавливаем адрес первого TLS-сервера
					options.url = this->url("127.0.0.1", serverA.port(), "/start", true);
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем переключение протоколов по шагам
					const bool ok = (
						result.ok && (result.hops.size() == 2) &&
						(result.hops[0].protocol == "HTTP/2") &&
						(result.hops[1].protocol == "HTTP/1.1") &&
						(result.last.body == "final:GET:")
					);
					// Отмечаем итог проверки переключения
					this->check("redirect protocol switch HTTP/2 -> HTTP/1.1", ok, ("first=" + (result.hops.empty() ? string() : result.hops[0].protocol) + " last=" + result.last.protocol + " error=" + result.last.error));
				}
				// Проверяем автоматическое переключение HTTP/2 -> HTTP/1.1 фасадом
				{
					// Объявляем body
					string body = "";
					// Код и тело автоматического ответа
					uint16_t code = 0;
					// Проводим обмен с автоматическим перенаправлением
					facade_switch_t facade;
					// Получаем признак успешного обмена
					const bool ok = (facade.execute(serverA.port(), code, body, this->_post) && (code == 200) && (body == "final:GET:"));
					// Отмечаем итог проверки автоматического переключения
					this->check("facade auto redirect HTTP/2 -> HTTP/1.1", ok, ("code=" + fmk::itoa <uint16_t> (code, 10) + " body=" + body));
				}
				// Останавливаем первый сервер
				serverA.stop();
				// Останавливаем второй сервер и освобождаем удерживаемых клиентов
				this->release(serverB);
				// Отвязываем внешний цикл после остановки серверов
				this->_post = nullptr;
				// Проверяем обратное переключение HTTP/1.1 -> HTTP/2
				server_settings_t settingsC;
				// Первый сервер TLS с ALPN http/1.1
				settingsC.version = proto::http::version_t::HTTP1_1;
				// Задаём значение settingsC.tls
				settingsC.tls = true;
				// Задаём значение settingsC.multi
				settingsC.multi = true;
				// Задаём значение settingsC.alpn
				settingsC.alpn = "http/1.1";
				// Задаём значение settingsC.basePort
				settingsC.basePort = 25780;
				// Задаём значение settingsC.redirectCode
				settingsC.redirectCode = 302;
				// Задаём значение settingsC.redirectPath
				settingsC.redirectPath = "/start";
				// Настройки второго сервера TLS с ALPN h2
				server_settings_t settingsD;
				// Задаём значение settingsD.version
				settingsD.version = proto::http::version_t::HTTP2;
				// Задаём значение settingsD.tls
				settingsD.tls = true;
				// Задаём значение settingsD.multi
				settingsD.multi = true;
				// Задаём значение settingsD.alpn
				settingsD.alpn = "h2";
				// Задаём значение settingsD.basePort
				settingsD.basePort = 25800;
				// Запускаем второй сервер
				local_server_t & serverD = this->makeServer(settingsD);
				// Если второй сервер не запущен — отмечаем отказ
				if(!serverD.start()){
					// Отмечаем отказ запуска сервера
					this->check("reverse protocol switch server", false, "server start failed");
					// Выходим из сценария
					return;
				}
				// Привязываем раннер к потоку цикла второго сервера
				this->attach(serverD);
				// Устанавливаем адрес перенаправления на второй сервер
				settingsC.redirectLocation = this->url("127.0.0.1", serverD.port(), "/final", true);
				// Запускаем первый сервер
				local_server_t & serverC = this->makeServer(settingsC);
				// Если первый сервер не запущен — отмечаем отказ
				if(!serverC.start()){
					// Отмечаем отказ запуска сервера
					this->check("reverse protocol switch server A", false, "server start failed");
					// Останавливаем второй сервер и освобождаем удерживаемых клиентов
					this->release(serverD);
					// Выходим из сценария
					return;
				}
				// Проверяем ручное следование с переключением HTTP/1.1 -> HTTP/2
				{
					// Параметры запроса
					options_t options;
					// Включаем следование перенаправлениям
					options.follow = true;
					// Отключаем проверку сертификата локального стенда
					options.insecure = true;
					// Устанавливаем адрес первого TLS-сервера
					options.url = this->url("127.0.0.1", serverC.port(), "/start", true);
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем переключение протоколов по шагам
					const bool ok = (
						result.ok && (result.hops.size() == 2) &&
						(result.hops[0].protocol == "HTTP/1.1") &&
						(result.hops[1].protocol == "HTTP/2") &&
						(result.last.body == "final:GET:")
					);
					// Отмечаем итог проверки переключения
					this->check("redirect protocol switch HTTP/1.1 -> HTTP/2", ok, ("first=" + (result.hops.empty() ? string() : result.hops[0].protocol) + " last=" + result.last.protocol + " error=" + result.last.error));
				}
				// Проверяем автоматическое переключение HTTP/1.1 -> HTTP/2 фасадом
				{
					// Код и тело автоматического ответа
					uint16_t code = 0;
					// Объявляем body
					string body = "";
					// Проводим обмен с автоматическим перенаправлением
					facade_switch_t facade;
					// Получаем признак успешного обмена
					const bool ok = (facade.execute(serverC.port(), code, body, this->_post) && (code == 200) && (body == "final:GET:"));
					// Отмечаем итог проверки автоматического переключения
					this->check("facade auto redirect HTTP/1.1 -> HTTP/2", ok, ("code=" + fmk::itoa <uint16_t> (code, 10) + " body=" + body));
				}
				// Останавливаем серверы
				serverC.stop();
				// Останавливаем второй сервер и освобождаем удерживаемых клиентов
				this->release(serverD);
				// Отвязываем внешний цикл после остановки серверов
				this->_post = nullptr;
			}
			/**
			 * @brief Метод проверки ALPN, CA, IPv6 и PING
			 *
			 */
			void tlsAndNetwork() noexcept {
				// Настройки TLS-сервера с ALPN h2
				server_settings_t tlsSettings;
				// Задаём значение tlsSettings.tls
				tlsSettings.tls = true;
				// Задаём значение tlsSettings.multi
				tlsSettings.multi = true;
				// Задаём значение tlsSettings.alpn
				tlsSettings.alpn = "h2";
				// Задаём значение tlsSettings.basePort
				tlsSettings.basePort = 25820;
				// Устанавливаем версию HTTP/2 и TLS
				tlsSettings.version = proto::http::version_t::HTTP2;
				// Запускаем TLS-сервер
				local_server_t & tlsServer = this->makeServer(tlsSettings);
				// Если сервер не запущен — отмечаем отказ
				if(tlsServer.start()){
					// Привязываем раннер к потоку цикла TLS-сервера
					this->attach(tlsServer);
					// Параметры запроса с проверкой CA и SNI через подмену адреса
					options_t options;
					// Задаём значение options.resolveAddr
					options.resolveAddr = "127.0.0.1";
					// Подменяем адрес подключения на локальную петлю
					options.resolveHost = "server.anyks.com";
					// Устанавливаем файл доверенных центров без локального УЦ стенда
					options.cacert = "../sh/certificates/ca.pem";
					// Устанавливаем адрес с именем из сертификата
					options.url = this->url("server.anyks.com", tlsServer.port(), "/echo", true);
					// Отправляем запрос с проверкой сертификата
					runner_t runner;
					// Получаем итоги запроса с непроверенным сертификатом
					const result_t rejected = runner.execute(this->bind(options));
					// Проверяем отказ проверки сертификата локального стенда
					this->check("TLS rejects untrusted certificate", (!rejected.ok && (rejected.last.error.find("Certificate is not trusted") != string::npos)), ("code=" + fmk::itoa <uint16_t> (rejected.last.code, 10) + " error=" + rejected.last.error));
					// Отключаем проверку сертификата локального стенда для проверки SNI и ALPN
					options.insecure = true;
					// Отправляем запрос с выбором протокола по ALPN
					runner_t secureRunner;
					// Получаем итоги запроса с выбором протокола по ALPN
					const result_t result = secureRunner.execute(this->bind(options));
					// Проверяем выбор HTTP/2 по ALPN и успешный ответ
					this->check("TLS SNI/ALPN auto HTTP/2", (result.ok && (result.last.code == 200) && (result.last.protocol == "HTTP/2") && (result.last.alpn == "h2")), ("protocol=" + result.last.protocol + " alpn=" + result.last.alpn + " error=" + result.last.error));
					// Проверяем PING/PONG поверх HTTP/2
					options_t pingOptions = options;
					// Устанавливаем токен проверки живости
					pingOptions.pingToken = 42;
					// Отправляем запрос с PING
					runner_t pingRunner;
					// Получаем итоги запроса с PING
					const result_t pinged = pingRunner.execute(this->bind(pingOptions));
					// Проверяем отправку PING и получение PONG
					this->check("PING/PONG HTTP/2", (pinged.ok && pinged.last.pingSent && pinged.last.pongSeen), ("sent=" + fmk::itoa <uint8_t> (static_cast <uint8_t> (pinged.last.pingSent), 10) + " pong=" + fmk::itoa <uint8_t> (static_cast <uint8_t> (pinged.last.pongSeen), 10) + " error=" + pinged.last.error));
					// Останавливаем сервер и освобождаем удерживаемых клиентов
					this->release(tlsServer);
					// Отвязываем внешний цикл после остановки сервера
					this->_post = nullptr;
				// Если сервер не запущен — отмечаем отказ
				} else
					// Отмечаем отказ запуска TLS-сервера
					this->check("TLS server", false, "server start failed");
				// Настройки локального IPv6-сервера
				server_settings_t ipv6Settings;
				// Задаём значение ipv6Settings.host
				ipv6Settings.host = "::1";
				// Задаём значение ipv6Settings.basePort
				ipv6Settings.basePort = 25860;
				// Устанавливаем семейство IPv6 и адрес петли
				ipv6Settings.family = event::family_t::IPV6;
				// Запускаем IPv6-сервер
				local_server_t & ipv6Server = this->makeServer(ipv6Settings);
				// Если сервер не запущен — отмечаем отказ
				if(ipv6Server.start()){
					// Привязываем раннер к потоку цикла IPv6-сервера
					this->attach(ipv6Server);
					// Параметры запроса IPv6
					options_t options;
					// Устанавливаем тело запроса
					options.method = "POST";
					// Задаём значение options.body
					options.body = "ipv6-body";
					// Устанавливаем семейство IPv6
					options.family = event::family_t::IPV6;
					// Устанавливаем адрес IPv6-петли
					options.url = this->url("::1", ipv6Server.port(), "/echo", false, true);
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем обмен по IPv6
					this->check("IPv6 loopback", (result.ok && (result.last.code == 200) && (result.last.body == "ipv6-body")), ("code=" + fmk::itoa <uint16_t> (result.last.code, 10) + " error=" + result.last.error));
					// Останавливаем сервер и освобождаем удерживаемых клиентов
					this->release(ipv6Server);
					// Отвязываем внешний цикл после остановки сервера
					this->_post = nullptr;
				// Если сервер не запущен — отмечаем отказ
				} else
					// Отмечаем отказ запуска IPv6-сервера
					this->check("IPv6 loopback", false, "server start failed");
				// Настройки QUIC-сервера HTTP/3
				server_settings_t quicSettings;
				// Задаём значение quicSettings.tls
				quicSettings.tls = true;
				// Задаём значение quicSettings.alpn
				quicSettings.alpn = "h3";
				// Задаём значение quicSettings.basePort
				quicSettings.basePort = 25840;
				// Задаём значение quicSettings.type
				quicSettings.type = event::type_t::DATAGRAM;
				// Задаём значение quicSettings.protocol
				quicSettings.protocol = event::protocol_t::QUIC;
				// Устанавливаем версию HTTP/3 и QUIC
				quicSettings.version = proto::http::version_t::HTTP3;
				// Запускаем QUIC-сервер
				local_server_t & quicServer = this->makeServer(quicSettings);
				// Если сервер не запущен — отмечаем отказ
				if(quicServer.start()){
					// Привязываем раннер к потоку цикла QUIC-сервера
					this->attach(quicServer);
					// Параметры запроса HTTP/3
					options_t options;
					// Устанавливаем токен PING
					options.pingToken = 77;
					// Отключаем проверку сертификата локального стенда
					options.insecure = true;
					// Устанавливаем версию HTTP/3
					options.version = version_t::HTTP3;
					// Устанавливаем адрес QUIC-сервера
					options.url = this->url("127.0.0.1", quicServer.port(), "/echo", true);
					// Отправляем запрос
					runner_t runner;
					// Получаем итоги запроса
					const result_t result = runner.execute(this->bind(options));
					// Проверяем HTTP/3 и PING/PONG
					this->check("HTTP/3 QUIC + PING/PONG", (result.ok && (result.last.code == 200) && (result.last.protocol == "HTTP/3") && result.last.pingSent && result.last.pongSeen), ("protocol=" + result.last.protocol + " error=" + result.last.error));
					// Останавливаем сервер и освобождаем удерживаемых клиентов
					this->release(quicServer);
					// Отвязываем внешний цикл после остановки сервера
					this->_post = nullptr;
				// Если сервер не запущен — отмечаем отказ
				} else
					// Отмечаем отказ запуска QUIC-сервера
					this->check("QUIC server", false, "server start failed");
			}
			/**
			 * @brief Метод выполнения выбранной группы сценариев
			 *
			 * @param name имя группы сценариев
			 * @return     признак успешного выполнения группы
			 *
			 */
			bool runGroup(const string & name) noexcept {
				// Выбираем группу сценариев по имени
				if(name == "methods")
					// Проверяем методы HTTP
					this->methods();
				// Группа режимов тела
				else if(name == "body")
					// Проверяем режимы тела
					this->bodyModes();
				// Группа сжатия
				else if(name == "compression")
					// Проверяем сжатие
					this->compression();
				// Группа авторизации
				else if(name == "auth")
					// Проверяем авторизацию
					this->auth();
				// Группа перенаправлений
				else if(name == "redirects")
					// Проверяем перенаправления
					this->redirects();
				// Группа TLS и сети
				else if(name == "tls")
					// Проверяем TLS и сеть
					this->tlsAndNetwork();
				// Неизвестная группа
				else
					// Выводим отказ выбора группы
					return false;
				// Выводим итог группы
				cout << "Scenarios [" << name << "]: " << this->_passed << " passed, " << this->_failed << " failed" << endl;
				// Выводим признак успеха группы
				return (this->_failed == 0);
			}
			/**
			 * @brief Метод выполнения всех сценариев
			 *
			 * @return признак успешного выполнения всех сценариев
			 *
			 */
			bool run() noexcept {
				// Проходим сценарии по порядку
				this->methods();
				// Проверяем режимы тела и трейлеры
				this->bodyModes();
				// Проверяем сжатие ответов
				this->compression();
				// Проверяем авторизацию
				this->auth();
				// Проверяем перенаправления и переключение протоколов
				this->redirects();
				// Проверяем TLS/ALPN/PING/IPv6
				this->tlsAndNetwork();
				// Выводим итог всех проверок
				cout << "Scenarios: " << this->_passed << " passed, " << this->_failed << " failed" << endl;
				// Выводим признак успеха всех сценариев
				return (this->_failed == 0);
			}
			/**
			 * @brief Конструктор класса "Suite"
			 *
			 */
			explicit Suite() noexcept : _passed(0), _failed(0), _post(nullptr) {}
	} suite_t;
};

/**
 * @brief Точка входа семпла сценариев WEB
 *
 * @param argc число аргументов командной строки
 * @param argv аргументы запуска
 * @return     код завершения работы
 *
 */
int32_t main(const int32_t argc, char * argv[]) noexcept {
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Создаём набор сценариев на всё время работы процесса
	auto * suite = new scenarios::suite_t();
	// Если задано имя группы — выполняем только её
	if(argc > 1){
		// Имя выполняемой группы сценариев
		const string group = ((argv[1] != nullptr) ? argv[1] : "");
		// Результат выполнения выбранной группы
		const bool success = suite->runGroup(group);
		// Сбрасываем буферы вывода перед завершением процесса
		cout.flush();
		// Сбрасываем буферы диагностического вывода
		cerr.flush();
		// Завершаем дочерний процесс без разрушения цикла событий стенда
		::_Exit(success ? EXIT_SUCCESS : EXIT_FAILURE);
	}
	// Число успешно пройденных групп
	size_t passed = 0;
	// Признак успеха всех групп сценариев
	bool success = true;
	// Список групп сценариев для последовательного прогона
	const vector <string> groups = {"methods", "body", "compression", "auth", "redirects", "tls"};
	/**
	 * Прогоняем группы сценариев по очереди в отдельных процессах
	 */
	for(const string & group : groups){
		// Команда запуска дочернего прогона группы
		const string command = string("\"") + argv[0] + "\" " + group;
		// Запускаем дочерний прогон группы и получаем код возврата
		const int status = ::system(command.c_str());
		/**
		 * Проверяем успешное завершение дочернего прогона группы
		 */
		#if defined(_WIN32) || defined(_WIN64)
			// Код возврата дочернего процесса в Windows
			const bool ok = (status == 0);
		/**
		 * Код возврата дочернего процесса в POSIX
		 */
		#else
			// Код возврата дочернего процесса в POSIX
			const bool ok = ((status != -1) && (WIFEXITED(status)) && (WEXITSTATUS(status) == 0));
		#endif
		// Если группа завершилась успешно — учитываем её
		if(ok)
			// Увеличиваем число пройденных групп
			passed++;
		// Иначе помечаем общий отказ
		else
			// Помечаем неуспех общего прогона
			success = false;
		// Выводим итог группы
		cout << "Group " << group << ": " << (ok ? "PASS" : "FAIL") << endl;
	}
	// Выводим общий итог всех групп
	cout << "Scenarios groups: " << passed << " passed, " << (groups.size() - passed) << " failed" << endl;
	// Сбрасываем буферы вывода перед завершением процесса
	cout.flush();
	// Сбрасываем буферы диагностического вывода
	cerr.flush();
	// Завершаем родительский процесс без разрушения статики движка
	::_Exit(success ? EXIT_SUCCESS : EXIT_FAILURE);
	// Возвращаем успешный код завершения
	return EXIT_SUCCESS;
}

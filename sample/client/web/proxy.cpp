/**
 * @file proxy.cpp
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
 * @brief Пример работы клиентского фасада WEB через прокси-сервер — фасад динамически создаёт
 *        прокси-клиент, подставляет его вместо собственного транспорта и ведёт через его туннель
 *        HTTP-обмен, в том числе с TLS к целевому хосту поверх туннеля
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные модули
 */
#include <chrono>
#include <string>
#include <thread>
#include <future>
#include <cstdlib>
#include <cstdint>
#include <iostream>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fmk.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/unit/notifier.hpp"
#include "../../../include/client/web.hpp"
#include "../../../include/server/web.hpp"
#include "../../../include/server/http/proxy.hpp"
#include "../../../include/server/socks5.hpp"
#include "../../../include/cryptography/tls/coder.hpp"
#include "../../../include/proto/quic/params.hpp"
#include "../../../tests/proto/http/proxy/port.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;
/**
 * Используем пространство имён заполнителей связывания функций
 */
using namespace std::placeholders;

/**
 * @brief Класс демонстрационного окружения клиентского фасада WEB через прокси
 *
 */
typedef class Demo {
	public:
		/**
		 * @brief Структура транспорта
		 *
		 */
		typedef struct Transport {
			// Тип сокета транспорта
			event::type_t socket = event::type_t::STREAM;
			// Протокол транспорта
			event::protocol_t protocol = event::protocol_t::TCP;
		} transport_t;
		/**
		 * @brief Описание ноги демонстрации обмена через прокси
		 *
		 */
		typedef struct Leg {
			// Признак ведения обмена с TLS к целевому хосту поверх туннеля
			bool tls = false;
			// Признак использования прокси-сервера SOCKS5 вместо HTTP-прокси
			bool socks5 = false;
			// Название ноги демонстрации
			string name = "";
			// Транспорт целевого хоста туннеля
			transport_t target;
			// Транспорт обмена с прокси-сервером
			transport_t exchange;
			// Версия HTTP обмена с прокси-сервером
			proto::http::version_t version = proto::http::version_t::HTTP1_1;
		} leg_t;
	private:
		// Признак завершения обмена
		bool _done;
		// Признак отказа обмена
		bool _failed;
		// Признак принятого эха тела запроса
		bool _echoed;
	private:
		// Код состояния ответа сервера
		uint16_t _code;
	private:
		// Порт прослушивания прокси-сервера
		uint16_t _proxyPort;
		// Порт прослушивания целевого сервера WEB
		uint16_t _originPort;
	private:
		// Идентификатор события уведомителя сторожевого таймаута
		event::id_t _watchdog;
		// Уведомитель сторожевого таймаута
		unit::notifier_t _notifier;
	private:
		// Резолвер доменных имён прокси-сервера
		unit::dns_t _dns;
	private:
		// Версия HTTP обмена с целевым сервером
		proto::http::version_t _targetVersion;
	private:
		// Собранное целевым сервером тело запроса
		string _request;
		// Собранное клиентом тело ответа
		string _response;
	private:
		// Целевой серверный фасад WEB
		unique_ptr <server::web_t> _origin;
		// Клиентский фасад WEB
		unique_ptr <client::web_t> _client;
		// Серверный фасад SOCKS5-прокси
		unique_ptr <server::socks5_t> _socks;
		// Серверный фасад HTTP-прокси
		unique_ptr <server::http_proxy_t> _proxy;
	private:
		/**
		 * @brief Метод остановки всех сторон обмена
		 *
		 */
		void finish() noexcept {
			// Останавливаем работу клиента
			this->_client->stop();
			// Если задан SOCKS5-прокси — останавливаем его работу
			if(this->_socks != nullptr)
				// Останавливаем работу прокси-сервера SOCKS5
				this->_socks->stop();
			// Иначе останавливаем работу HTTP-прокси
			else
				// Останавливаем работу прокси-сервера HTTP
				this->_proxy->stop();
			// Останавливаем работу целевого сервера
			this->_origin->stop();
		}
	private:
		/**
		 * @brief Метод обработки отказа клиентского фасада
		 *
		 */
		void clientError(const uint16_t) noexcept {
			// Помечаем отказ обмена
			this->_failed = true;
			// Останавливаем все стороны обмена
			this->finish();
		}
		/**
		 * @brief Метод обработки завершения ответа сервера клиентским фасадом
		 *
		 */
		void clientComplete(const uint64_t) noexcept {
			// Отмечаем завершение обмена
			this->_done = true;
			// Останавливаем все стороны обмена
			this->finish();
		}
	private:
		/**
		 * @brief Метод обработки триггера сторожевого таймаута
		 *
		 */
		void watchdog(const event::id_t, const size_t) noexcept {
			// Помечаем отказ обмена по таймауту
			this->_failed = true;
			// Останавливаем все стороны обмена
			this->finish();
		}
	private:
		/**
		 * @brief Метод обработки изменения статуса целевого сервера
		 *
		 * @param status статус состояния
		 *
		 */
		void originStatus(const event::status_t status) noexcept {
			// Если целевой сервер запущен
			if(status == event::status_t::LAUNCHED){
				// Начинаем прослушивание подключений целевого сервера
				this->_origin->listen(100);
				// Если задан SOCKS5-прокси — поднимаем его
				if(this->_socks != nullptr)
					// Поднимаем прокси-сервер SOCKS5
					this->_socks->start();
				// Иначе поднимаем HTTP-прокси
				else
					// Поднимаем прокси-сервер HTTP
					this->_proxy->start();
			}
		}
		/**
		 * @brief Метод обработки изменения статуса прокси-сервера
		 *
		 * @param status статус состояния
		 *
		 */
		void proxyStatus(const event::status_t status) noexcept {
			// Если прокси-сервер запущен
			if(status == event::status_t::LAUNCHED){
				// Если задан SOCKS5-прокси — начинаем прослушивание его подключений
				if(this->_socks != nullptr)
					// Начинаем прослушивание подключений прокси-сервера SOCKS5
					this->_socks->listen(100);
				// Иначе начинаем прослушивание подключений HTTP-прокси
				else
					// Начинаем прослушивание подключений прокси-сервера HTTP
					this->_proxy->listen(100);
				// Поднимаем клиента
				this->_client->start();
			}
		}
		/**
		 * @brief Метод обработки принятого целевым сервером фрагмента тела запроса
		 *
		 * @param data буфер данных тела запроса
		 * @param size размер буфера данных тела запроса
		 *
		 */
		void originBody(const event::id_t, const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
			// Дописываем принятые данные тела запроса
			if((data != nullptr) && (size > 0))
				// Дописываем данные в накопитель
				this->_request.append(reinterpret_cast <const char *> (data), size);
		}
		/**
		 * @brief Метод обработки завершения запроса целевым сервером
		 *
		 * @param cid идентификатор события соединения
		 * @param sid идентификатор потока
		 *
		 */
		void originComplete(const event::id_t cid, const uint64_t sid) noexcept {
			// Выводим принятое целевым сервером тело запроса
			cout << "Origin received: " << this->_request << endl;
			// Заголовки ответа с провайдером
			proto::http::headers_t response(make_unique <proto::http::response_t> (this->_targetVersion, static_cast <uint16_t> (200), "OK"));
			// Устанавливаем заголовок типа содержимого
			response.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
			// Добавляем стандартные заголовки ответа (Server, X-Powered-By, Date)
			static_cast <void> (response.addDefaultHeaders());
			// Отправляем эхо тела запроса ответом сервера
			this->_origin->send(cid, sid, response, this->_request.data(), this->_request.size());
		}
		/**
		 * @brief Метод обработки открытия соединения клиентским фасадом
		 *
		 * @param sid идентификатор потока
		 *
		 */
		void clientOpen([[maybe_unused]] const uint64_t sid) noexcept {
			// Выводим факт открытия соединения клиентом
			cout << "Client connected (stream " << sid << ")" << endl;
			// Заголовки запроса с провайдером
			proto::http::headers_t headers(make_unique <proto::http::request_t> (this->_targetVersion, proto::http::method_t::POST, "/echo"));
			// Дописываем заголовок адресата
			headers.emplace("Host", fmk::format("127.0.0.1:%u", this->_originPort), proto::http::headers_t::mode_t::REPLACE);
			// Добавляем стандартные заголовки запроса (User-Agent)
			static_cast <void> (headers.addDefaultHeaders());
			// Отправляем запрос с телом к целевому серверу через туннель прокси
			this->_client->send(headers, "Hello WEB", 9);
		}
		/**
		 * @brief Метод обработки строки ответа сервера клиентским фасадом
		 *
		 * @param code код состояния ответа
		 *
		 */
		void clientResponse(const uint64_t, const uint16_t code, const string &) noexcept {
			// Запоминаем код состояния ответа
			this->_code = code;
		}
		/**
		 * @brief Метод обработки фрагмента тела ответа сервера клиентским фасадом
		 *
		 * @param data буфер данных тела ответа
		 * @param size размер буфера данных тела ответа
		 *
		 */
		void clientBody(const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
			// Дописываем принятые данные тела ответа
			if((data != nullptr) && (size > 0))
				// Дописываем данные в накопитель
				this->_response.append(reinterpret_cast <const char *> (data), size);
		}
	public:
		/**
		 * @brief Метод выполнения демонстрации
		 *
		 * @param leg описание ноги демонстрации
		 * @return    признак успешного обмена
		 *
		 */
		bool execute(const leg_t & leg) noexcept {
			// Сбрасываем код состояния ответа
			this->_code = 0;
			// Сбрасываем признак завершения обмена
			this->_done = false;
			// Сбрасываем признак отказа обмена
			this->_failed = false;
			// Сбрасываем состояние обмена для чистой демонстрации
			this->_echoed = false;
			// Очищаем собранное целевым сервером тело запроса
			this->_request.clear();
			// Очищаем собранное клиентом тело ответа
			this->_response.clear();
			// Выводим название запускаемой ноги демонстрации
			cout << "== " << leg.name << " ==" << endl;
			// Признак потокового туннеля к целевому хосту по SCTP SOCK_SEQPACKET
			const bool streamTunnel = ((leg.target.protocol == event::protocol_t::SCTP) && (leg.target.socket == event::type_t::SEQPACKET));
			// Версия HTTP обмена с целевым хостом
			this->_targetVersion = (streamTunnel ? proto::http::version_t::HTTP3 : proto::http::version_t::HTTP1_1);
			// Если обмен ведётся с TLS — целевой сервер работает на контексте безопасности
			if(leg.tls){
				// Контекст безопасности целевого сервера
				const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
				// Устанавливаем приватный ключ целевого сервера из каталога образцов
				tls::coder::certificate::privateKey(cts, "../sh/certificates/server/key.pem");
				// Устанавливаем сертификат целевого сервера из каталога образцов
				tls::coder::certificate::set(cts, "../sh/certificates/server/cert.pem");
				// Отключаем проверку имени сервера в сертификате
				tls::coder::sni::validate(cts, false);
				// Устанавливаем ALPN протоколов целевому серверу
				tls::coder::alpn::set(cts, {{0, "h2"}, {1, "http/1.1"}});
				// Создаём целевой серверный фасад WEB на контексте безопасности
				this->_origin = make_unique <server::web_t> (cts);
				// Включаем мультипротокольный режим выбора фронта по ALPN
				this->_origin->multi(true);
			// Иначе целевой сервер работает без TLS
			} else
				// Создаём целевой серверный фасад WEB
				this->_origin = make_unique <server::web_t> ();
			// Создаём событие целевого сервера на транспорте целевого хоста
			this->_origin->init(event::family_t::IPV4, leg.target.socket, leg.target.protocol);
			// Устанавливаем версию HTTP транспорта целевого сервера
			this->_origin->version(this->_targetVersion);
			// Устанавливаем хост целевого сервера на локальной петле
			this->_origin->setHost("127.0.0.1");
			// Устанавливаем порт прослушивания целевого сервера
			this->_origin->setPort(this->_originPort);
			// Регистрируем коллбэк изменения статуса целевого сервера
			this->_origin->on <void (const event::status_t)> ("status", &Demo::originStatus, this, _1);
			// Регистрируем коллбэк завершения запроса целевым сервером
			this->_origin->on <void (const event::id_t, const uint64_t)> ("complete", &Demo::originComplete, this, _1, _2);
			// Регистрируем коллбэк принятого целевым сервером тела запроса
			this->_origin->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &Demo::originBody, this, _1, _2, _3, _4, _5);
			// Если обмен с прокси-сервером идёт по QUIC — прокси-сервер работает на контексте безопасности
			if((leg.exchange.protocol == event::protocol_t::QUIC) && !leg.socks5){
				// Контекст безопасности прокси-сервера QUIC
				const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::QUIC);
				// Устанавливаем ALPN протокола HTTP/3 прокси-серверу
				tls::coder::alpn::set(cts, {tls::coder::alpn_t{0, "h3"}});
				// Устанавливаем приватный ключ прокси-сервера из каталога образцов
				tls::coder::certificate::privateKey(cts, "../sh/certificates/server/key.pem");
				// Устанавливаем сертификат прокси-сервера из каталога образцов
				tls::coder::certificate::set(cts, "../sh/certificates/server/cert.pem");
				// Отключаем проверку имени сервера в сертификате
				tls::coder::sni::validate(cts, false);
				// Создаём серверный фасад HTTP-прокси на контексте безопасности
				this->_proxy = make_unique <server::http_proxy_t> (cts);
				// Транспортные параметры соединений QUIC прокси-сервера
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
				// Применяем транспортные параметры соединений прокси-сервера
				this->_proxy->params(params);
			// Если задан SOCKS5-прокси — создаём серверный фасад SOCKS5
			} else if(leg.socks5)
				// Создаём серверный фасад SOCKS5
				this->_socks = make_unique <server::socks5_t> (&this->_dns);
			// Иначе прокси-сервер работает без TLS
			else
				// Создаём серверный фасад HTTP-прокси
				this->_proxy = make_unique <server::http_proxy_t> (&this->_dns);
			// Активный серверный фасад прокси
			server_t * proxy = ((this->_socks != nullptr) ? static_cast <server_t *> (this->_socks.get()) : static_cast <server_t *> (this->_proxy.get()));
			// Создаём событие прокси-сервера на выбранном транспорте обмена
			proxy->init(event::family_t::IPV4, leg.exchange.socket, leg.exchange.protocol);
			// Если задан SOCKS5-прокси — устанавливаем транспорт его исходящих соединений
			if(this->_socks != nullptr)
				// Устанавливаем транспорт исходящих соединений прокси-сервера SOCKS5
				this->_socks->targetTransport(leg.target.socket, leg.target.protocol);
			// Иначе устанавливаем транспорт исходящих соединений HTTP-прокси
			else
				// Устанавливаем транспорт исходящих соединений прокси-сервера HTTP
				this->_proxy->targetTransport(leg.target.socket, leg.target.protocol);
			// Устанавливаем хост прокси-сервера на локальной петле
			proxy->setHost("127.0.0.1");
			// Устанавливаем порт прослушивания прокси-сервера
			proxy->setPort(this->_proxyPort);
			// Регистрируем коллбэк изменения статуса прокси-сервера
			proxy->on <void (const event::status_t)> ("status", &Demo::proxyStatus, this, _1);
			// Если обмен ведётся с TLS — клиент работает на контексте безопасности к целевому хосту
			if(leg.tls){
				// Контекст безопасности клиента к целевому хосту
				const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
				// Отключаем проверку имени сервера в сертификате
				tls::coder::sni::validate(ctl, false);
				// Устанавливаем ALPN протокола клиенту
				tls::coder::alpn::set(ctl, {tls::coder::alpn_t{9, "http/1.1"}});
				// Создаём клиентский фасад WEB на контексте безопасности
				this->_client = make_unique <client::web_t> (tls::coder::io::transport(ctl));
			// Иначе клиент работает без TLS
			} else
				// Создаём клиентский фасад WEB
				this->_client = make_unique <client::web_t> ();
			// Создаём событие клиента
			this->_client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
			// Устанавливаем версию HTTP транспорта клиента
			this->_client->version(this->_targetVersion);
			// Устанавливаем адрес целевого сервера на локальной петле
			this->_client->setTarget("127.0.0.1");
			// Устанавливаем порт целевого сервера
			this->_client->setTargetPort(this->_originPort);
			// Формируем настройки прокси-клиента, создаваемого фасадом динамически
			client::web_t::proxy_t settings;
			// Указываем вид создаваемого прокси-клиента
			settings.type = (leg.socks5 ? client::web_t::proxy_t::type_t::SOCKS5 : client::web_t::proxy_t::type_t::HTTP);
			// Указываем адрес прокси-сервера
			settings.host = "127.0.0.1";
			// Указываем порт прокси-сервера
			settings.port = this->_proxyPort;
			// Указываем версию HTTP обмена с прокси-сервером
			settings.version = leg.version;
			// Указываем тип сокета обмена с прокси-сервером
			settings.exchange.socket = leg.exchange.socket;
			// Указываем протокол обмена с прокси-сервером
			settings.exchange.protocol = leg.exchange.protocol;
			// Если обмен с прокси-сервером идёт по QUIC — прокси-клиенту нужен контекст безопасности
			if(leg.exchange.protocol == event::protocol_t::QUIC){
				// Контекст безопасности клиента обмена с прокси-сервером
				const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::QUIC);
				// Устанавливаем ALPN протокола HTTP/3 клиенту обмена с прокси-сервером
				tls::coder::alpn::set(ctl, {tls::coder::alpn_t{0, "h3"}});
				// Отключаем проверку имени сервера в сертификате
				tls::coder::sni::validate(ctl, false);
				// Передаём транспортный контекст безопасности прокси-клиенту
				settings.ctl = tls::coder::io::transport(ctl);
			}
			// Указываем тип сокета транспорта целевого хоста туннеля
			settings.target.socket = leg.target.socket;
			// Указываем протокол транспорта целевого хоста туннеля
			settings.target.protocol = leg.target.protocol;
			// Подключаем клиента через прокси-сервер
			this->_client->proxy(settings);
			// Регистрируем коллбэк открытия соединения клиентским фасадом
			this->_client->on <void (const uint64_t)> ("open", &Demo::clientOpen, this, _1);
			// Регистрируем коллбэк отказа клиентского фасада
			this->_client->on <void (const uint16_t)> ("error", &Demo::clientError, this, _1);
			// Регистрируем коллбэк завершения ответа сервера
			this->_client->on <void (const uint64_t)> ("complete", &Demo::clientComplete, this, _1);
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
			// Запускаем целевой сервер в фоновом потоке
			thread worker([this, &finished]() noexcept {
				// Запускаем цикл событий целевого сервера
				this->_origin->start();
				// Сигнализируем завершение работы фонового потока
				finished.set_value();
			});
			// Ожидаем завершения обмена в пределах сторожевого таймаута
			if(waiter.wait_for(chrono::milliseconds(8000)) == future_status::timeout){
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
			// Проверяем корректность полученного эха
			this->_echoed = (!this->_failed && this->_done && (this->_code == 200) && (this->_response == "Hello WEB"));
			// Выводим итог демонстрации
			cout << "WEB echo through proxy [" << leg.name << "]: " << (this->_echoed ? "OK" : "FAIL") << ", code=" << this->_code << ", body=\"" << this->_response << "\"" << endl;
			// Возвращаем признак успешного обмена
			return this->_echoed;
		}
		/**
		 * @brief Конструктор класса "Demo"
		 *
		 */
		explicit Demo() noexcept :
		 _done(false), _failed(false),
		 _echoed(false), _code(0),
		 _proxyPort(pickTestPort(26900)),
		 _originPort(pickTestPort(26800)),
		 _watchdog(0), _dns(event::family_t::IPV4),
		 _targetVersion(proto::http::version_t::HTTP1_1) {}
} demo_t;

/**
 * @brief Функция запуска демонстрации
 *
 * @return код завершения приложения
 *
 */
int32_t main(){
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Признак успеха всех демонстраций
	bool success = true;
	// Ноги демонстрации обмена через прокси-сервер по TCP
	vector <demo_t::leg_t> legs = {
		{false, false, "HTTP/1.1 to proxy over TCP", {event::type_t::STREAM, event::protocol_t::TCP}, {event::type_t::STREAM, event::protocol_t::TCP}, proto::http::version_t::HTTP1_1},
		{true, false, "HTTP/1.1 to proxy over TCP, TLS to target", {event::type_t::STREAM, event::protocol_t::TCP}, {event::type_t::STREAM, event::protocol_t::TCP}, proto::http::version_t::HTTP1_1},
		{false, false, "HTTP/2 to proxy over TCP", {event::type_t::STREAM, event::protocol_t::TCP}, {event::type_t::STREAM, event::protocol_t::TCP}, proto::http::version_t::HTTP2},
		{false, false, "HTTP/3 to proxy over QUIC", {event::type_t::STREAM, event::protocol_t::TCP}, {event::type_t::DATAGRAM, event::protocol_t::QUIC}, proto::http::version_t::HTTP3},
		{false, true, "SOCKS5 to proxy over TCP", {event::type_t::STREAM, event::protocol_t::TCP}, {event::type_t::STREAM, event::protocol_t::TCP}, proto::http::version_t::HTTP1_1}
	};
	/**
	 * Обмен с прокси-сервером поверх SCTP собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Дополняем ноги демонстрации обменом с прокси-сервером поверх SCTP
		legs.push_back({false, false, "HTTP/1.1 to proxy over SCTP STREAM", {event::type_t::STREAM, event::protocol_t::TCP}, {event::type_t::STREAM, event::protocol_t::SCTP}, proto::http::version_t::HTTP1_1});
		legs.push_back({false, false, "HTTP/2 to proxy over SCTP STREAM", {event::type_t::STREAM, event::protocol_t::TCP}, {event::type_t::STREAM, event::protocol_t::SCTP}, proto::http::version_t::HTTP2});
		legs.push_back({false, false, "HTTP/3 to proxy over SCTP SEQPACKET", {event::type_t::STREAM, event::protocol_t::TCP}, {event::type_t::SEQPACKET, event::protocol_t::SCTP}, proto::http::version_t::HTTP3});
		legs.push_back({false, false, "HTTP/3 to target via stream tunnel", {event::type_t::SEQPACKET, event::protocol_t::SCTP}, {event::type_t::STREAM, event::protocol_t::TCP}, proto::http::version_t::HTTP1_1});
	#endif
	/**
	 * Запускаем все ноги демонстрации обмена через прокси-сервер
	 */
	for(auto & leg : legs)
		// Если нога демонстрации не выполнена — помечаем неуспех набора
		if(!demo_t().execute(leg))
			// Помечаем неуспех набора демонстраций
			success = false;
	// Возвращаем код завершения по итогу всех демонстраций
	return (success ? EXIT_SUCCESS : EXIT_FAILURE);
}

/**
 * @file binance.cpp
 * @date 2026-12-11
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
 * @brief Пример работы с клиентским фасадом WebSocket — подключение к публичному
 *        потоку Binance (wss://stream.binance.com:9443/ws), подписка SUBSCRIBE
 *        на aggTrade выбранных пар и вывод входящих сообщений
 *
 * @details По образцу AWH v4 `sample/wsClient2.cpp`: после рукопожатия клиент
 *          отправляет один JSON-запрос подписки, сервер отвечает служебным
 *          результатом и потоком aggTrade. Параметры запуска — модуль args:
 *          --symbols (потоки через запятую), --limit (число сообщений до
 *          завершения), --timeout (сторожевой таймаут в миллисекундах).
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные модули
 */
#include <chrono>
#include <string>
#include <vector>
#include <future>
#include <thread>
#include <fstream>
#include <cstdlib>
#include <cstdint>
#include <iterator>
#include <iostream>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fmk.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/net/addr.hpp"
#include "../../../include/args/args.hpp"
#include "../../../include/unit/dns/dns.hpp"
#include "../../../include/unit/notifier.hpp"
#include "../../../include/client/websocket.hpp"
#include "../../../include/num/lexical/lexical.hpp"
#include "../../../include/cryptography/tls/coder.hpp"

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
 * @brief Параметры DNS-резолвера демонстрации
 *
 */
typedef struct DnsOptions {
	// Признак включения OCSP-сшивки
	bool ocsp;
	// Признак включения GREASE-значений
	bool grease;
	// Порт DNS-сервера
	uint16_t port;
	// Семейство IP-адресов DNS-сервера
	event::family_t family;
	// Протокол DNS-резолвера
	unit::dns_t::protocol_t protocol;
	// Путь HTTP-ресурса DNS over HTTPS
	string path;
	// Путь к файлу доверенных центров DNS TLS
	string cafile;
	// Имя сервера DNS для TLS
	string serverName;
	// Перечень конфигураций ECH
	vector <uint8_t> ech;
	// Список адресов DNS-серверов
	vector <string> servers;
	// Алгоритмы сжатия цепочки сертификатов TLS
	vector <compressor::method_t> compressors;
	/**
	 * @brief Конструктор структуры "DnsOptions"
	 *
	 */
	explicit DnsOptions() noexcept :
	 ocsp(false), grease(false),
	 port(0), family(event::family_t::IPV4),
	 protocol(unit::dns_t::protocol_t::UDP),
	 path{"/dns-query"}, cafile{""},
	 serverName{"common.dot.dns.yandex.net"},
	 servers{"77.88.8.8", "77.88.8.1"} {}
} dns_options_t;

/**
 * @brief Класс демонстрационного окружения клиента публичного потока Binance
 *
 */
typedef class Demo {
	private:
		// Признак отказа переключения протокола
		bool _failed;
	private:
		// Предельное число принятых сообщений перед завершением
		size_t _limit;
		// Число принятых сообщений
		size_t _received;
	private:
		// Идентификатор события уведомителя сторожевого таймаута
		event::id_t _watchdog;
		// Уведомитель сторожевого таймаута
		unit::notifier_t _notifier;
	private:
		// Список потоков подписки aggTrade
		vector <string> _streams;
	private:
		// DNS-резолвер доменного имени публичного потока
		unique_ptr <unit::dns_t> _dns;
		// Клиентский фасад WebSocket
		unique_ptr <client::websocket_t> _client;
	private:
		/**
		 * @brief Метод обработки триггера сторожевого таймаута
		 *
		 */
		void watchdog(const event::id_t, const size_t) noexcept {
			// Останавливаем клиентское событие в потоке цикла
			this->_client->stop();
		}
	private:
		/**
		 * @brief Метод обработки открытия сессии клиентским фасадом
		 *
		 */
		void clientOpen([[maybe_unused]] const uint64_t sid) noexcept {
			// Выводим уведомление об открытии сессии
			cout << "Connected to Binance stream" << endl;
			// Собираем запрос подписки SUBSCRIBE в JSON
			string query = "{\"id\":1,\"method\":\"SUBSCRIBE\",\"params\":[";
			/**
			 * Перечисляем потоки подписки через запятую
			 */
			for(size_t item = 0; item < this->_streams.size(); item++){
				// Разделяем потоки подписки запятой
				if(item > 0)
					// Дописываем разделитель потоков подписки
					query.append(",");
				// Дописываем очередной поток подписки в кавычках
				query.append(fmk::format("\"%s\"", this->_streams[item].c_str()));
			}
			// Завершаем массив параметров и объект запроса подписки
			query.append("]}");
			// Отправляем запрос подписки серверу текстовым сообщением
			this->_client->sendMessage(query.data(), query.size(), true);
		}
		/**
		 * @brief Метод обработки принятого клиентским фасадом сообщения
		 *
		 * @param sid  идентификатор потока
		 * @param data буфер данных сообщения
		 * @param size размер буфера данных сообщения
		 * @param text признак текстового сообщения
		 *
		 */
		void clientMessage([[maybe_unused]] const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
			// Если предельное число сообщений уже достигнуто — лишнее сообщение не учитываем
			if((this->_limit > 0) && (this->_received >= this->_limit))
				// Завершаем обработку без вывода и учёта лишнего сообщения
				return;
			// Если сообщение текстовое — выводим его целиком
			if(text)
				// Выводим текст принятого сообщения
				cout << string(reinterpret_cast <const char *> (data), size) << endl;
			// Иначе выводим только размер принятого сообщения
			else
				// Выводим размер принятого двоичного сообщения
				cout << "binary message: " << size << " bytes" << endl;
			// Увеличиваем счётчик принятых сообщений
			this->_received++;
			// Если предельное число сообщений достигнуто — завершаем работу
			if((this->_limit > 0) && (this->_received >= this->_limit))
				// Останавливаем клиентское событие
				this->_client->stop();
		}
		/**
		 * @brief Метод обработки отказа резолвинга DNS клиентским фасадом
		 *
		 * @param id     идентификатор DNS-запроса
		 * @param record тип записи DNS
		 * @param domain доменное имя отказа резолвинга
		 *
		 */
		void clientDnsFailure([[maybe_unused]] const unit::dns_t::id_t id, const unit::dns_t::record_t record, const string & domain) noexcept {
			// Выводим отказ резолвинга доменного имени
			cout << "DNS failure: " << domain << " record=" << static_cast <uint16_t> (record) << endl;
		}
		/**
		 * @brief Метод обработки состояния TLS клиентским фасадом
		 *
		 * @param state состояние TLS
		 *
		 */
		void clientTlsState(const tls::coder::state_t state) noexcept {
			// Выводим состояние TLS соединения
			cout << "TLS state: " << static_cast <uint16_t> (state) << endl;
		}
		/**
		 * @brief Метод обработки ошибки TLS клиентским фасадом
		 *
		 * @param error   код ошибки TLS
		 * @param message сообщение об ошибке TLS
		 *
		 */
		void clientTlsError(const tls::coder::error_t error, const string & message) noexcept {
			// Выводим ошибку TLS соединения
			cout << "TLS error: " << static_cast <uint16_t> (error) << " " << message << endl;
		}
		/**
		 * @brief Метод обработки отказа клиентского фасада
		 *
		 * @param code код отказа переключения протокола
		 *
		 */
		void clientError(const uint16_t code) noexcept {
			// Запоминаем отказ переключения протокола
			this->_failed = true;
			// Выводим код отказа переключения протокола
			cout << "WebSocket refused: " << code << endl;
			// Останавливаем клиентское событие
			this->_client->stop();
		}
	public:
		/**
		 * @brief Метод выполнения демонстрации
		 *
		 * @param streams    список потоков подписки aggTrade
		 * @param limit      предельное число принятых сообщений (0 — без предела)
		 * @param timeout    сторожевой таймаут в миллисекундах (0 — без таймаута)
		 * @param dnsOptions параметры DNS-резолвера
		 * @return           признак успешного обмена
		 *
		 */
		bool execute(const vector <string> & streams, const size_t limit, const uint32_t timeout, const dns_options_t & dnsOptions) noexcept {
			// Результат работы функции
			bool result = false;
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				// Сбрасываем счётчик принятых сообщений
				this->_received = 0;
				// Сбрасываем признак отказа переключения протокола
				this->_failed = false;
				// Сохраняем предельное число принятых сообщений
				this->_limit = limit;
				// Сохраняем список потоков подписки
				this->_streams = streams;
				// Контекст безопасности клиента TCP
				const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
				// Если контекст безопасности клиента не создан
				if(ctl == 0)
					// Выходим из метода с отказом
					return result;
				// Устанавливаем ALPN протокола HTTP/1.1 клиенту
				tls::coder::alpn::set(ctl, {tls::coder::alpn_t{1, "http/1.1"}});
				// Отключаем проверку имени сервера в сертификате публичного потока
				tls::coder::sni::validate(ctl, false);
				// Создаём DNS-резолвер выбранного семейства
				this->_dns = make_unique <unit::dns_t> (dnsOptions.family);
				// Если список DNS-серверов задан
				if(!dnsOptions.servers.empty())
					// Устанавливаем DNS-серверы резолвинга имени потока
					this->_dns->setServers(dnsOptions.family, dnsOptions.servers);
				// Если выбран шифрованный протокол DNS
				if(dnsOptions.protocol != unit::dns_t::protocol_t::UDP){
					// Устанавливаем порт DNS-сервера
					this->_dns->setTargetPort((dnsOptions.port > 0) ? dnsOptions.port : static_cast <uint16_t> ((dnsOptions.protocol == unit::dns_t::protocol_t::DOT) ? 853 : 443));
					// Если имя сервера DNS задано
					if(!dnsOptions.serverName.empty())
						// Устанавливаем имя сервера для SNI и проверки сертификата
						this->_dns->setServerName(dnsOptions.serverName);
					// Устанавливаем путь HTTP-ресурса DNS over HTTPS
					this->_dns->setPath(dnsOptions.path);
					// Если файл доверенных центров DNS задан
					if(!dnsOptions.cafile.empty())
						// Устанавливаем файл доверенных центров
						this->_dns->setCAFile(dnsOptions.cafile);
					// Если включены GREASE-значения
					if(dnsOptions.grease)
						// Включаем GREASE-значения
						this->_dns->setGrease(true);
					// Если заданы алгоритмы сжатия цепочки сертификатов
					if(!dnsOptions.compressors.empty())
						// Устанавливаем алгоритмы сжатия цепочки сертификатов
						this->_dns->setCertificateCompression(dnsOptions.compressors);
					// Если включена OCSP-сшивка
					if(dnsOptions.ocsp)
						// Включаем OCSP-сшивку
						this->_dns->setOCSPStapling(true);
					// Если задан перечень конфигураций ECH
					if(!dnsOptions.ech.empty())
						// Устанавливаем перечень конфигураций ECH
						this->_dns->setECH(dnsOptions.ech);
					// Оставляем одно соединение в пуле резолверов
					this->_dns->init(dnsOptions.family, 1);
					// Включаем выбранный протокол DNS
					this->_dns->setProtocol(dnsOptions.protocol);
				// Иначе при явном порте применяем его к UDP-резолверу
				} else if(dnsOptions.port > 0)
					// Устанавливаем порт DNS-сервера
					this->_dns->setTargetPort(dnsOptions.port);
				// Создаём клиентский фасад на клиентском контексте безопасности с DNS-резолвером
				this->_client = make_unique <client::websocket_t> (tls::coder::io::transport(ctl), this->_dns.get());
				// Включаем расширение permessage-deflate клиентского фасада
				this->_client->permessageDeflate(true);
				// Включаем переиспользование контекста кодирования клиентского фасада
				this->_client->takeover(compressor::event_t::ENCODE, true);
				// Включаем переиспользование контекста декодирования клиентского фасада
				this->_client->takeover(compressor::event_t::DECODE, true);
				// Создаём событие клиента потокового транспорта TCP
				this->_client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем версию HTTP транспорта клиентского фасада
				this->_client->version(proto::http::version_t::HTTP1_1);
				// Устанавливаем адрес публичного потока Binance
				this->_client->setTarget("stream.binance.com");
				// Устанавливаем порт публичного потока Binance
				this->_client->setTargetPort(9443);
				// Устанавливаем путь комбинированного потока Binance
				this->_client->path("/stream");
				// Регистрируем коллбэк открытия сессии клиентским фасадом
				this->_client->on <void (const uint64_t)> ("open", &Demo::clientOpen, this, _1);
				// Регистрируем коллбэк отказа клиентского фасада
				this->_client->on <void (const uint16_t)> ("error", &Demo::clientError, this, _1);
				// Регистрируем коллбэк состояния TLS клиентского фасада
				this->_client->on <void (const tls::coder::state_t)> ("state_tls", &Demo::clientTlsState, this, _1);
				// Регистрируем коллбэк ошибок TLS клиентского фасада
				this->_client->on <void (const tls::coder::error_t, const string &)> ("error_tls", &Demo::clientTlsError, this, _1, _2);
				// Регистрируем коллбэк принятого клиентским фасадом сообщения
				this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &Demo::clientMessage, this, _1, _2, _3, _4);
				// Регистрируем коллбэк отказа резолвинга DNS клиентского фасада
				this->_client->on <void (const unit::dns_t::id_t, const unit::dns_t::record_t, const string &)> ("failure_dns", &Demo::clientDnsFailure, this, _1, _2, _3);
				// Создаём событие уведомителя сторожевого таймаута
				this->_watchdog = this->_notifier.create();
				// Регистрируем отклик триггера уведомителя
				this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &Demo::watchdog, this, _1, _2);
				// Обещание завершения работы фонового потока цикла событий
				promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				future <void> waiter = finished.get_future();
				// Запускаем клиент-лаунчер в фоновом потоке
				thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий клиента
					this->_client->start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// Если сторожевой таймаут задан — ждём его
				if(timeout > 0){
					// Ожидаем завершения обмена в пределах сторожевого таймаута
					if(waiter.wait_for(chrono::milliseconds(timeout)) == future_status::timeout){
						// Октет сигнала сторожевого таймаута
						const uint8_t signal = 1;
						// Передаём остановку в поток цикла через уведомитель
						this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
						// Ожидаем завершения фонового потока
						waiter.wait_for(chrono::seconds(5));
					}
				// Иначе обмен идёт до закрытия соединения
				} else
					// Ожидаем завершения работы фонового потока без ограничения по времени
					waiter.wait();
				// Дожидаемся завершения фонового потока
				if(worker.joinable())
					// Соединяем фоновый поток
					worker.join();
				// Сообщаем об успешном обмене при отсутствии отказа и принятых сообщениях
				result = (!this->_failed && (this->_received > 0));
				// Выводим итог демонстрации
				cout << "Binance stream: " << (result ? "OK" : "FAIL") << " (" << this->_received << " messages)" << endl;
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("%s", __PRETTY_FUNCTION__, {streams.size(), limit, timeout}, log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("%s", log::flag_t::CRITICAL, error.what());
				#endif
			}
			// Выводим результат работы функции
			return result;
		}
		/**
		 * @brief Конструктор класса "Demo"
		 *
		 */
		explicit Demo() noexcept : _failed(false), _limit(0), _received(0), _watchdog(0) {}
} demo_t;

/**
 * @brief Точка входа демонстрации клиентского фасада WebSocket к публичному потоку Binance
 *
 * @param argc число аргументов командной строки
 * @param argv аргументы запуска; потоки задаются параметром --symbols
 * @return     код завершения работы
 *
 */
int32_t main(const int32_t argc, char * argv[]) noexcept {
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Создаём объект сбора параметров запуска приложения
	args::args_t args;
	// Описываем включение GREASE-значений в рукопожатие DNS TLS
	static_cast <void> (args.schema().add("dns-grease", 0, args::Schema::value_t::NONE, "add GREASE values to DNS TLS handshake"));
	// Описываем включение OCSP-сшивки в рукопожатие DNS TLS
	static_cast <void> (args.schema().add("dns-ocsp", 0, args::Schema::value_t::NONE, "request and verify DNS TLS OCSP stapling"));
	// Описываем файл конфигураций ECH для DNS TLS
	static_cast <void> (args.schema().add("dns-ech-file", 0, args::Schema::value_t::REQUIRED, "file with ECHConfigList for DNS TLS"));
	// Описываем файл доверенных центров DNS TLS
	static_cast <void> (args.schema().add("dns-ca", 0, args::Schema::value_t::OPTIONAL, "trusted CA certificate file for DoT/DoH DNS"));
	// Описываем путь HTTP-ресурса DNS over HTTPS
	static_cast <void> (args.schema().add("dns-path", 0, args::Schema::value_t::OPTIONAL, "DoH HTTP resource path (default /dns-query)"));
	// Описываем порт DNS-сервера
	static_cast <void> (args.schema().add("dns-port", 0, args::Schema::value_t::OPTIONAL, "DNS server port (default 53 udp, 853 dot, 443 doh)"));
	// Описываем протокол DNS-резолвера
	static_cast <void> (args.schema().add("dns-protocol", 0, args::Schema::value_t::OPTIONAL, "DNS resolver protocol: udp, dot or doh (default udp)"));
	// Описываем параметр предельного числа принятых сообщений
	static_cast <void> (args.schema().add("limit", 'l', args::Schema::value_t::OPTIONAL, "message limit before completion (default 5, 0 - no limit)"));
	// Описываем список DNS-серверов через запятую
	static_cast <void> (args.schema().add("dns", 0, args::Schema::value_t::OPTIONAL, "DNS servers separated by commas (default 77.88.8.8,77.88.8.1)"));
	// Описываем сжатие цепочки сертификатов DNS TLS
	static_cast <void> (args.schema().add("dns-compress", 0, args::Schema::value_t::OPTIONAL, "DNS TLS certificate compression: zlib, brotli, zstd (no value: all)"));
	// Описываем имя сервера DNS для TLS
	static_cast <void> (args.schema().add("dns-server-name", 0, args::Schema::value_t::OPTIONAL, "TLS server name for DoT/DoH DNS (default common.dot.dns.yandex.net)"));
	// Описываем параметр потоков подписки через запятую
	static_cast <void> (args.schema().add("symbols", 's', args::Schema::value_t::OPTIONAL, "Binance threads separated by commas (default btcusdt@aggTrade,ethusdt@aggTrade)"));
	// Описываем параметр сторожевого таймаута в миллисекундах
	static_cast <void> (args.schema().add("timeout", 't', args::Schema::value_t::OPTIONAL, "watchdog timeout in milliseconds (default 30000 without --limit, 0 - no watchdog)"));
	// Разбираем набор аргументов запуска
	if(!args.parse(argc, const_cast <const char **> (argv))){
		/**
		 * Перебираем отказы разбора для вывода в журнал
		 */
		for(auto & error : args.errors())
			// Выводим сообщение об отказе разбора
			log::print("%s", log::flag_t::WARNING, args::message(error.first));
		// Выводим подсказку по запуску приложения
		cout << args.usage() << endl;
		// Выходим из приложения с кодом отказа
		return EXIT_FAILURE;
	}
	// Позиционные доводы с именованным параметром не сочетаются
	if(!args.operands().empty()){
		// Выводим подсказку по запуску приложения
		cout << args.usage() << endl;
		// Выходим из приложения с кодом отказа
		return EXIT_FAILURE;
	}
	// Список потоков подписки демонстрации
	vector <string> streams;
	// Потоки подписки из именованного параметра либо значение по умолчанию
	const string symbols = (args.has("symbols") ? args.get <string> ("symbols") : "btcusdt@aggTrade,ethusdt@aggTrade");
	// Разделяем значение параметра потоков на отдельные потоки
	fmk::split(symbols, ",", streams);
	// Если список потоков подписки пуст
	if(streams.empty()){
		// Выводим подсказку по запуску приложения
		cout << args.usage() << endl;
		// Выходим из приложения с кодом отказа
		return EXIT_FAILURE;
	}
	// Предельное число принятых сообщений из именованного параметра
	size_t limit = 5;
	// Если параметр предельного числа сообщений задан
	if(args.has("limit")){
		// Текст параметра предельного числа сообщений
		const string text = args.get <string> ("limit");
		// Разбираем предельное число сообщений собственным лексическим модулем
		const auto parsed = lexical::fromChars(text.data(), text.data() + text.size(), limit);
		// Если предельное число сообщений не разобрано
		if(!parsed){
			// Выводим подсказку по запуску приложения
			cout << args.usage() << endl;
			// Выходим из приложения с кодом отказа
			return EXIT_FAILURE;
		}
	}
	// Сторожевой таймаут демонстрации из именованного параметра
	uint32_t timeout = 30000;
	// Если параметр сторожевого таймаута задан
	if(args.has("timeout")){
		// Текст параметра сторожевого таймаута
		const string text = args.get <string> ("timeout");
		// Разбираем сторожевой таймаут собственным лексическим модулем
		const auto parsed = lexical::fromChars(text.data(), text.data() + text.size(), timeout);
		// Если сторожевой таймаут не разобран
		if(!parsed){
			// Выводим подсказку по запуску приложения
			cout << args.usage() << endl;
			// Выходим из приложения с кодом отказа
			return EXIT_FAILURE;
		}
	// Иначе при заданном пределе сообщений обмен идёт до его достижения
	} else if(args.has("limit"))
		// Снимаем сторожевой таймаут при заданном пределе сообщений
		timeout = 0;
	// Параметры DNS-резолвера демонстрации
	dns_options_t dnsOptions;
	// Если список DNS-серверов задан параметром запуска
	if(args.has("dns")){
		// Сбрасываем список DNS-серверов по умолчанию
		dnsOptions.servers.clear();
		// Разделяем список DNS-серверов через запятую
		fmk::split(args.get <string> ("dns"), ",", dnsOptions.servers);
		/**
		 * Убираем пробелы вокруг адресов DNS-серверов
		 */
		for(auto & server : dnsOptions.servers)
			// Убираем пробелы по краям адреса DNS-сервера
			fmk::transform(server, fmk::transform_t::TRIM);
	}
	// Если адреса DNS-серверов не заданы
	if(dnsOptions.servers.empty()){
		// Выводим подсказку по запуску приложения
		cout << args.usage() << endl;
		// Выходим из приложения с кодом отказа
		return EXIT_FAILURE;
	}
	// Проверяем адрес первого DNS-сервера и определяем семейство
	{
		// Объект для разбора адреса DNS-сервера
		net_addr_t addr;
		// Разбираем адрес первого DNS-сервера
		if(!addr.parse(dnsOptions.servers.front())){
			// Выводим сообщение об ошибке
			cout << "invalid DNS server address: " << dnsOptions.servers.front() << endl;
			// Выходим из приложения с кодом отказа
			return EXIT_FAILURE;
		}
		// Выбираем семейство по типу адреса DNS-сервера
		dnsOptions.family = ((addr.type() == net_addr_t::type_t::IPV6) ? event::family_t::IPV6 : event::family_t::IPV4);
	}
	// Если протокол DNS-резолвера задан параметром запуска
	if(args.has("dns-protocol")){
		// Имя протокола DNS в нижнем регистре
		const string name = fmk::transform(args.get <string> ("dns-protocol"), fmk::transform_t::LOWER_CASE);
		// Включаем протокол DoT
		if(name == "dot")
			// Протокол DoT
			dnsOptions.protocol = unit::dns_t::protocol_t::DOT;
		// Включаем протокол DoH
		else if(name == "doh")
			// Протокол DoH
			dnsOptions.protocol = unit::dns_t::protocol_t::DOH;
		// Включаем протокол UDP
		else if(name == "udp")
			// Протокол UDP
			dnsOptions.protocol = unit::dns_t::protocol_t::UDP;
		// Неизвестный протокол DNS
		else {
			// Выводим сообщение об ошибке
			cout << "unsupported DNS protocol: " << name << endl;
			// Выходим из приложения с кодом отказа
			return EXIT_FAILURE;
		}
	}
	// Если порт DNS-сервера задан параметром запуска
	if(args.has("dns-port")){
		// Текст порта DNS-сервера
		const string text = args.get <string> ("dns-port");
		// Разбираем порт DNS-сервера собственным лексическим модулем
		const auto parsed = lexical::fromChars(text.data(), (text.data() + text.size()), dnsOptions.port);
		// Проверяем корректность разбора порта
		if(!parsed || (dnsOptions.port == 0)){
			// Выводим сообщение об ошибке
			cout << "invalid DNS server port: " << text << endl;
			// Выходим из приложения с кодом отказа
			return EXIT_FAILURE;
		}
	}
	// Если имя сервера DNS задано параметром запуска
	if(args.has("dns-server-name"))
		// Устанавливаем имя сервера DNS для TLS
		dnsOptions.serverName = args.get <string> ("dns-server-name");
	// Если путь HTTP-ресурса DoH задан параметром запуска
	if(args.has("dns-path"))
		// Устанавливаем путь HTTP-ресурса DoH
		dnsOptions.path = args.get <string> ("dns-path");
	// Если файл доверенных центров DNS задан параметром запуска
	if(args.has("dns-ca"))
		// Устанавливаем файл доверенных центров DNS TLS
		dnsOptions.cafile = args.get <string> ("dns-ca");
	// Если включены GREASE-значения
	if(args.has("dns-grease"))
		// Включаем GREASE-значения
		dnsOptions.grease = true;
	// Если задано сжатие цепочки сертификатов DNS TLS
	if(args.has("dns-compress")){
		// Текст параметра сжатия цепочки сертификатов
		string text = args.get <string> ("dns-compress");
		// Если значение не задано — включаем все поддерживаемые алгоритмы
		if(text.empty() || (text == "true"))
			// Устанавливаем все поддерживаемые алгоритмы
			dnsOptions.compressors = {compressor::method_t::ZLIB, compressor::method_t::BROTLI, compressor::method_t::ZSTD};
		// Иначе разбираем перечень алгоритмов
		else {
			// Перечень имён алгоритмов сжатия
			vector <string> names;
			// Разделяем список алгоритмов по запятой
			fmk::split(text, ",", names);
			/**
			 * Перебираем имена алгоритмов сжатия
			 */
			for(auto & name : names){
				// Приводим имя алгоритма к нижнему регистру
				fmk::transform(name, fmk::transform_t::LOWER_CASE);
				// Убираем пробелы по краям имени алгоритма
				fmk::transform(name, fmk::transform_t::TRIM);
				// Если алгоритм сжатия Zlib
				if(name == "zlib")
					// Добавляем алгоритм сжатия Zlib
					dnsOptions.compressors.push_back(compressor::method_t::ZLIB);
				// Если алгоритм сжатия Brotli
				else if(name == "brotli")
					// Добавляем алгоритм сжатия Brotli
					dnsOptions.compressors.push_back(compressor::method_t::BROTLI);
				// Если алгоритм сжатия Zstandard
				else if(name == "zstd")
					// Добавляем алгоритм сжатия Zstandard
					dnsOptions.compressors.push_back(compressor::method_t::ZSTD);
				// Если алгоритм сжатия неизвестен
				else {
					// Выводим сообщение об ошибке
					cout << "invalid DNS compression method: " << name << endl;
					// Выходим из приложения с кодом отказа
					return EXIT_FAILURE;
				}
			}
		}
	}
	// Если включена OCSP-сшивка
	if(args.has("dns-ocsp"))
		// Включаем OCSP-сшивку
		dnsOptions.ocsp = true;
	// Если задан файл конфигураций ECH
	if(args.has("dns-ech-file")){
		// Путь к файлу конфигураций ECH
		const string filename = args.get <string> ("dns-ech-file");
		// Поток чтения файла конфигураций ECH
		ifstream file(filename, ios::binary);
		// Если файл не открыт
		if(!file){
			// Выводим сообщение об ошибке
			cout << "failed to open DNS ECH file: " << filename << endl;
			// Выходим из приложения с кодом отказа
			return EXIT_FAILURE;
		}
		// Читаем содержимое файла конфигураций ECH
		dnsOptions.ech.assign(istreambuf_iterator <char> (file), istreambuf_iterator <char> ());
		// Если файл конфигураций ECH пуст
		if(dnsOptions.ech.empty()){
			// Выводим сообщение об ошибке
			cout << "empty DNS ECH file: " << filename << endl;
			// Выходим из приложения с кодом отказа
			return EXIT_FAILURE;
		}
	}
	// Запускаем демонстрацию публичного потока Binance
	return (demo_t().execute(streams, limit, timeout, dnsOptions) ? EXIT_SUCCESS : EXIT_FAILURE);
}

/**
 * Возвращаем системный макрос OPTIONAL потребителю библиотеки
 */
#include "../../../include/sys/macro/restore.hpp"

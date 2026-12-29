/**
 * @file sctp2.cpp
 * @date 2026-05-20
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
 * @brief Пример сервера SCTP с настройкой параметров ассоциации —
 *        демонстрация установки количества входящих и исходящих потоков,
 *        числа попыток подключения и обслуживания клиентов
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем стандартные модули
 */
#include <cinttypes>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/log.hpp"
#include "../../include/sys/fmk.hpp"
#include "../../include/server/server.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем пространство имён placeholders
 */
using namespace placeholders;

/**
 * @brief Класс объекта исполнителя
 *
 */
class Executor {
	public:
		/**
		 * @brief Метод обработки событий записи данных клиентом
		 *
		 * @param eid  идентификатор клиента
		 * @param size размер данных для записи
		 *
		 */
		void write(const event::id_t eid, const size_t size, [[maybe_unused]] void * ctx) noexcept {
			// Записываем в лог информацию о событии записи данных клиентом
			log::print("Client write event: %zu bytes", log::flag_t::INFO, size);
		}
		/**
		 * @brief Метод обработки событий чтения данных клиентом
		 *
		 * @param eid    идентификатор клиента
		 * @param data   бинарный буфер данных
		 * @param size   размер данных
		 * @param server объект сервера
		 *
		 */
		void read([[maybe_unused]] const event::id_t eid, const uint8_t * data, const size_t size, [[maybe_unused]] void * ctx, server_t * server) noexcept {
			// Если данные получены
			if(size > 0)
				// Записываем данные в лог
				log::print("%s", log::flag_t::INFO, string(reinterpret_cast <const char *> (data), size).c_str());
			// Если данные не получены, то выводим сообщение об отсутствии данных
			else log::print("No data received", log::flag_t::WARNING);
			// Отправляем данные обратно клиенту
			if(server->send(eid, data, size) == 0)
				// Записываем ошибку в лог отправки данных клиентом на сервер
				log::print("Failed to send data to client", log::flag_t::WARNING);
		}
		/**
		 * @brief Метод обработки событий изменения статуса сервера
		 *
		 * @param eid    идентификатор сервера
		 * @param status новый статус сервера
		 * @param server объект сервера
		 *
		 */
		void status(const event::id_t eid, const event::status_t status, server_t * server) noexcept {
			/**
			 * Определяем состояние сервера
			 */
			switch(static_cast <uint8_t> (status)){
				// Если событие сервера запущено
				case static_cast <uint8_t> (event::status_t::LAUNCHED): {
					// Текст инициализационных сообщений SCTP
					net::sctp::initmsg_t initmsg;
					// Устанавливаем количество попыток подключения SCTP
					initmsg.attempts = 4;
					// Устанавливаем количество исходящих потоков SCTP
					initmsg.ostreams = 5;
					// Устанавливаем количество входящих потоков SCTP
					initmsg.istreams = 5;
					// Инициализируем сообщения SCTP
					engine::sctp::initMessages(eid, initmsg);
					// Выполняем прослушивание сервера на порту
					if(!server->listen(100))
						// Записываем ошибку в лог
						log::print("Failed to listen on port %d", log::flag_t::WARNING, server->getPort());
					// Если подключение выполнено, то выводим сообщение об успешном прослушивании порта
					else log::print("Successfully listening on port %d", log::flag_t::INFO, server->getPort());
				} break;
				// Если событие сервера остановлено
				case static_cast <uint8_t> (event::status_t::DESTROYED):
					// Записываем в лог сообщение об остановке события сервера
					log::print("Server destroyed", log::flag_t::INFO);
				break;
			}
		}
		/**
		 * @brief Метод обработки событий подключения клиента к серверу
		 *
		 * @param eid    идентификатор сервера
		 * @param cid    идентификатор клиента
		 * @param tid    идентификатор клиента TLS
		 * @param server объект сервера
		 * @param tls  объект TLS кодера
		 *
		 */
		void accept([[maybe_unused]] const event::id_t eid, const event::id_t cid, const tls::coder::id_t tid, server_t * server) noexcept {
			// Записываем в лог сообщение об успешной установке опций события
			cout << " Connection established: " << server->getAddress(cid, event::address_t::IPV4) << ":" << server->getPort(cid) << ", MAC: " << server->getAddress(cid, event::address_t::MAC) << endl;
			// Устананавливаем опции события
			if(server->setOptions(cid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY | event::options::AUTO_RECONNECT)){
				// Получаем информацию о сообщении SCTP-сокета
				const net::sctp::minfo_t & minfo = engine::sctp::messageInfo(cid);
				// Записываем в лог информацию о сообщении SCTP-сокета
				cout << " SCTP Message Info1: " << endl;
				cout << "  - Stream Number: " << minfo.num << endl;
				cout << "  - Payload Protocol ID: " << static_cast <uint16_t> (minfo.ppid) << endl;
				cout << "  - Context: " << minfo.ctx << endl;
				cout << "  - Time to Live: " << minfo.ttl << endl;
				cout << "  - Flags: " << minfo.flags.size() << endl;
				// Получаем статус SCTP-сокета
				const net::sctp::status_t & status = engine::sctp::status(cid);
				// Возвращаем статус SCTP-сокета
				cout << " SCTP Status: " << endl;
				cout << "  - ID: " << status.id << endl;
				cout << "  - State: " << static_cast <uint16_t> (status.state) << endl;
				cout << "  - Outbound Streams: " << status.ostreams << endl;
				cout << "  - Inbound Streams: " << status.istreams << endl;
				cout << "  - Fragmentation Point: " << status.fragpoint << endl;
				cout << "  - Rate Window: " << status.ratewind << endl;
				cout << "  - Unpack Data: " << status.unackdata << endl;
				cout << "  - Pending Data: " << status.penddata << endl;
				// Записываем в лог сообщение об успешном завершении рукопожатия TLS и выводим выбранный ALPN протокол
				cout << " !!!!!!!!!!!!!!!! HANDSHAKE COMPLETE !!!!!!!!!!!!!!!!!\n\n" << tls::coder::io::info(tid) << endl;
				cout << " !!!!!!!!!!!!!!!! SELECTED ALPN PROTOCOL !!!!!!!!!!!!!!!!!\n\n" << static_cast <uint16_t> (tls::coder::alpn::get(tid)) << endl;
				cout << " !!!!!!!!!!!!!!!! HOSTNAME !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!\n\n" << tls::coder::sni::get(tid) << endl << endl;
				cout << " !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!\n\n";
				cout << "A-NTS version: " << tls::coder::version() << endl << endl;
				cout << "Cipher: " << tls::coder::ciphers::info(tid) << endl << endl;
				cout << "Certificate: " << tls::coder::certificate::info(tid) << endl << endl;
				cout << "CRL Info: " << tls::coder::certificate::revocationListInfo(tid) << endl << endl;
				cout << "Certificate Validation: " << (tls::coder::certificate::validate(tid) ? "Valid" : "Invalid") << endl << endl;
				// Записываем в лог сообщение об успешном завершении рукопожатия TLS и выводим выбранный ALPN протокол
				log::print("TLS handshake completed: ID=%" PRIu64 ", ALPN protocol=%d", log::flag_t::INFO, tid, tls::coder::alpn::get(tid));
				// Выполняем подписку на SCTP события
				engine::sctp::subscription(cid, {
					net::sctp::event_type_t::ASSOC_CHANGE,
					net::sctp::event_type_t::SHUTDOWN_EVENT,
					net::sctp::event_type_t::SEND_FAILED_EVENT,
					net::sctp::event_type_t::REMOTE_ERROR
				});
				// Устанавливаем функцию обратного вызова на информацию о сообщении SCTP-сокета
				engine::sctp::on(cid, static_cast <engine::callback::sctp::minfo_t> (std::bind(&Executor::minfo, this, _1, _2)));
				// Устанавливаем функцию обратного вызова на создание события
				engine::sctp::on(cid, static_cast <engine::callback::sctp::events_t> (std::bind(&Executor::sctp, this, _1, _2)));
			}
		}
		/**
		 * @brief Метод обработки событий запуска сервера
		 *
		 * @param address адрес сервера
		 * @param port    порт сервера
		 * @param server  объект сервера
		 *
		 */
		void launch(const string & address, const uint16_t port, server_t * server) noexcept {
			// Записываем в лог сообщение о запуске сервера
			log::print("Server is launching to %s:%d", log::flag_t::INFO, address.c_str(), port);
		}
		/**
		 * @brief Метод получения событий SCTP
		 *
		 * @param eid   идентификатор клиента
		 * @param event событие SCTP
		 *
		 */
		void sctp([[maybe_unused]] const event::id_t eid, net::sctp_event_t event) noexcept {
			// Записываем в лог сообщение с идентификатором событий SCTP
			cout << " SCTP EVENT ID: " << event->id << endl;
			/**
			 * Определяем тип события SCTP
			 */
			switch(static_cast <uint8_t> (event->type)){
				// Если требуется уведомление о каждом входящем DATA-пакете
				case static_cast <uint8_t> (net::sctp::event_type_t::DATA_IO):
					// Записываем в лог сообщение о событии DATA IO
					cout << "  - DATA IO EVENT " << endl;
				break;
				// Если ошибка удалённого узла
				case static_cast <uint8_t> (net::sctp::event_type_t::REMOTE_ERROR):
					// Записываем в лог сообщение о событии REMOTE ERROR
					cout << "  - REMOTE ERROR EVENT " << endl;
				break;
				// Если изменение ассоциации
				case static_cast <uint8_t> (net::sctp::event_type_t::ASSOC_CHANGE):
					// Записываем в лог сообщение о событии ASSOC CHANGE
					cout << "  - ASSOC CHANGE EVENT " << endl;
				break;
				// Если событие завершения работы
				case static_cast <uint8_t> (net::sctp::event_type_t::SHUTDOWN_EVENT):
					// Записываем в лог сообщение о событии SHUTDOWN EVENT
					cout << "  - SHUTDOWN EVENT " << endl;
				break;
				// Если событие "отправитель сухой"
				case static_cast <uint8_t> (net::sctp::event_type_t::SENDER_DRY_EVENT):
					// Записываем в лог сообщение о событии SENDER DRY EVENT
					cout << "  - SENDER DRY EVENT " << endl;
				break;
				// Если изменение адреса однорангового узла
				case static_cast <uint8_t> (net::sctp::event_type_t::PEER_ADDR_CHANGE):
					// Записываем в лог сообщение о событии PEER ADDR CHANGE
					cout << "  - PEER ADDR CHANGE EVENT " << endl;
				break;
				// Если событие ошибки отправки
				case static_cast <uint8_t> (net::sctp::event_type_t::SEND_FAILED_EVENT):
					// Записываем в лог сообщение о событии SEND FAILED EVENT
					cout << "  - SEND FAILED EVENT " << endl;
				break;
				// Если событие сброса потока
				case static_cast <uint8_t> (net::sctp::event_type_t::STREAM_RESET_EVENT):
					// Записываем в лог сообщение о событии STREAM RESET EVENT
					cout << "  - STREAM RESET EVENT " << endl;
				break;
				// Если событие аутентификации
				case static_cast <uint8_t> (net::sctp::event_type_t::AUTHENTICATION_EVENT):
					// Записываем в лог сообщение о событии AUTHENTICATION EVENT
					cout << "  - AUTHENTICATION EVENT " << endl;
				break;
				// Если событие адаптационное указание
				case static_cast <uint8_t> (net::sctp::event_type_t::ADAPTATION_INDICATION):
					// Записываем в лог сообщение о событии ADAPTATION INDICATION
					cout << "  - ADAPTATION INDICATION EVENT " << endl;
				break;
				// Если событие частичной доставки
				case static_cast <uint8_t> (net::sctp::event_type_t::PARTIAL_DELIVERY_EVENT):
					// Записываем в лог сообщение о событии PARTIAL DELIVERY EVENT
					cout << "  - PARTIAL DELIVERY EVENT " << endl;
				break;
			}
			// Получаем статус SCTP-сокета
			const net::sctp::status_t & status = engine::sctp::status(eid);
			// Возвращаем статус SCTP-сокета
			cout << " SCTP Status: " << endl;
			cout << "  - ID: " << status.id << endl;
			cout << "  - State: " << static_cast <uint16_t> (status.state) << endl;
			cout << "  - Outbound Streams: " << status.ostreams << endl;
			cout << "  - Inbound Streams: " << status.istreams << endl;
			cout << "  - Fragmentation Point: " << status.fragpoint << endl;
			cout << "  - Rate Window: " << status.ratewind << endl;
			cout << "  - Unpack Data: " << status.unackdata << endl;
			cout << "  - Pending Data: " << status.penddata << endl;
		}
		/**
		 * @brief Метод обработки событий получения информации о сообщении SCTP-сокета
		 *
		 * @param eid    идентификатор клиента
		 * @param minfo  информация о сообщении SCTP-сокета
		 *
		 */
		void minfo(const event::id_t eid, const net::sctp::minfo_t & minfo) noexcept {
			// Записываем в лог информацию о сообщении SCTP-сокета
			log::print(
				"CTP Message Info: %d\n  - Stream Number: %d\n  - Payload Protocol ID: %d\n  - Context: %d\n  - Time to Live: %d\n  - Flags: %zu",
				log::flag_t::INFO, eid, minfo.num, minfo.ppid, minfo.ctx, minfo.ttl, minfo.flags.size()
			);
		}
		/**
		 * @brief Метод обработки событий готовности сервера к работе
		 *
		 * @param eid    идентификатор сервера
		 * @param family семейство адресов сервера
		 * @param domain доменное имя сервера
		 * @param ip     IP-адрес сервера
		 *
		 */
		void ready([[maybe_unused]] const event::id_t eid, [[maybe_unused]] const event::family_t family, const string & domain, const string & ip) noexcept {
			// Записываем в лог сообщение о готовности сервера к работе
			log::print("Server is ready to accept connections: %s (%s)", log::flag_t::INFO, domain.c_str(), ip.c_str());
		}
		/**
		 * @brief Метод обработки ошибок сервера
		 *
		 * @param eid    идентификатор сервера
		 * @param error  код ошибки
		 * @param message сообщение об ошибке
		 *
		 */
		void error([[maybe_unused]] const event::id_t eid, [[maybe_unused]] const event::error_t error, const string & message, [[maybe_unused]] void * ctx) noexcept {
			// Записываем ошибку в лог
			log::print("Server error: %s", log::flag_t::CRITICAL, message.c_str());
		}
		/**
		 * @brief Метод обработки ошибок транспортного уровня безопасности TLS
		 *
		 * @param id      идентификатор TLS
		 * @param error   код ошибки TLS
		 * @param message сообщение об ошибке TLS
		 *
		 */
		void errorTLS([[maybe_unused]] const tls::coder::id_t id, [[maybe_unused]] const tls::coder::error_t error, const string & message) noexcept {
			// Записываем ошибку в лог TLS
			log::print("TLS error: %s", log::flag_t::CRITICAL, message.c_str());
		}
		/**
		 * @brief Метод обработки TLS fingerprint клиента
		 *
		 * @param id      идентификатор TLS
		 * @param eid     идентификатор события сервера
		 * @param browser информация о браузере клиента
		 * @param fgp     объект отпечатка браузера
		 *
		 */
		void fingerprintTLS(const tls::coder::id_t id, const event::id_t eid, const awh::fingerprint::profile_t & browser, awh::fingerprint::Store * fgp) noexcept {
			// Записываем в лог информацию о браузере клиента, который подключился к серверу
			// Текст профиля отпечатка
			string text = "";
			// Печатаем профиль отпечатка в текст
			awh::fingerprint::print(browser, text);
			log::print("TLS fingerprint: ID=%" PRIu64 ", Event ID=%u, Browser=%s", log::flag_t::INFO, id, eid, text.c_str());
		}
	public:
		/**
		 * @brief Конструктор класса "Executor"
		 *
		 */
		Executor() {}
};

/**
 * @brief Главная функция приложения
 *
 * @param argc длина массива параметров
 * @param argv массив параметров
 * @return     код выхода из приложения
 *
 */
int32_t main(int32_t argc, char * argv[]){
	/**
	 * Выполняем заведение модуля ядра первым делом
	 *
	 * @note Заведение захватывает выдачу памяти процесса и обязано идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 */
	fmk::initialize();
	// Создаём объект SCTP протокола
	// Создаём объект исполнителя для обработки событий сервера
	Executor executor;
	// Создаём объект отпечатка браузера
	awh::fingerprint::Store fgp;
	// Устанавливаем объект для работы с отпечатками TLS
	tls::coder::browser::store(&fgp);
	// Регистрируем объект транспортного уровня безопасности
	const tls::coder::id_t cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::UDP);
	// Создаём объект сервера
	server_t server(cts);
	// Создаём событие сервера и сохраняем его идентификатор
	const event::id_t eid = server.init(event::family_t::IPV4, event::type_t::SEQPACKET, event::protocol_t::SCTP);
	// Устананавливаем опции события
	if(server.setOptions(eid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::REUSE_PORT | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY))
		// Записываем в лог сообщение об успешной установке опций события
		cout << " Successfully set event options!" << endl;
	// Записываем ошибку в лог установки опций события
	else cout << " Failed to set event options!" << endl;
	// Выполняем подписку на SCTP события
	engine::sctp::subscription(eid, {
		net::sctp::event_type_t::ASSOC_CHANGE,
		net::sctp::event_type_t::SHUTDOWN_EVENT,
		net::sctp::event_type_t::SEND_FAILED_EVENT,
		net::sctp::event_type_t::REMOTE_ERROR
	});
	// Устанавливаем ALPN протоколы TLS
	tls::coder::alpn::set(cts, {
		{0,"h3"},
		{1,"http/1.1"}
	});
	// Устанавливаем файл центра сертификации TLS
	tls::coder::certificate::ca(cts, "../sh/certificates", "ca.pem");
	// Устанавливаем список доступных шифров TLS
	tls::coder::ciphers::set(cts, {
		tls::cipher_t::TLS_AES_128_GCM_SHA256,
		tls::cipher_t::TLS_AES_256_GCM_SHA384,
		tls::cipher_t::TLS_CHACHA20_POLY1305_SHA256,
		tls::cipher_t::ECDHE_ECDSA_AES128_GCM_SHA256,
		tls::cipher_t::ECDHE_RSA_AES128_GCM_SHA256,
		tls::cipher_t::ECDHE_ECDSA_AES256_GCM_SHA384,
		tls::cipher_t::ECDHE_RSA_AES256_GCM_SHA384,
		tls::cipher_t::ECDHE_ECDSA_CHACHA20_POLY1305,
		tls::cipher_t::ECDHE_RSA_CHACHA20_POLY1305,
		tls::cipher_t::ECDHE_RSA_AES128_SHA,
		tls::cipher_t::ECDHE_RSA_AES256_SHA,
		tls::cipher_t::AES128_GCM_SHA256,
		tls::cipher_t::AES256_GCM_SHA384,
		tls::cipher_t::AES128_SHA,
		tls::cipher_t::AES256_SHA
	});
	// Устанавливаем компрессор для транспортного уровня TLS
	tls::coder::compressors::set(cts, {
		compressor::method_t::ZLIB,
		compressor::method_t::ZSTD,
		compressor::method_t::BROTLI
	});
	// Включаем проверку имени хоста TLS
	tls::coder::sni::validate(cts, false);
	// Устанавливаем клиентский сертификат TLS
	tls::coder::certificate::set(cts, "../sh/certificates/server/cert.pem");
	// Устанавливаем приватный ключ TLS
	tls::coder::certificate::privateKey(cts, "../sh/certificates/server/key.pem");
	// Устанавливаем порт и хост сервера
	if(server.setPort(3333) && server.setHost("127.0.0.1")){
		// Устанавливаем таймаут сервера на чтение данных 6 секунд
		server.setTimeout(event::action_t::READ, 6000);
		// Регистрируем функцию обратного вызова на событие изменения статуса сервера
		server.on <void (const event::status_t)> ("status", &Executor::status, &executor, eid, _1, &server);
		// Регистрируем функцию обратного вызова на событие записи данных сервером
		server.on <void (const event::id_t, const size_t, void *)> ("write", &Executor::write, &executor, _1, _2, _3);
		// Регистрируем функцию обратного вызова на событие запуска сервера
		server.on <void (const string &, const uint16_t)> ("launch", &Executor::launch, &executor, _1, _2, &server);
		// Регистрируем функцию обратного вызова на событие чтения данных сервером
		server.on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", &Executor::read, &executor, _1, _2, _3, _4, &server);
		// Регистрируем функцию обратного вызова на событие ошибок сервера
		server.on <void (const event::id_t, const event::error_t, const string &, void *)> ("error", &Executor::error, &executor, _1, _2, _3, _4);
		// Регистрируем функцию обратного вызова на событие готовности сервера к работе
		server.on <void (const event::id_t, const event::family_t, const string &, const string &)> ("ready", &Executor::ready, &executor, _1, _2, _3, _4);
		// Регистрируем функцию обратного вызова на событие подключения клиента к серверу
		server.on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", &Executor::accept, &executor, _1, _2, _3, &server);
		// Регистрируем функцию обратного вызова на событие ошибок транспортного уровня безопасности TLS
		server.on <void (const tls::coder::id_t, const tls::coder::error_t, const string &)> ("error_tls", &Executor::errorTLS, &executor, _1, _2, _3);
		// Регистрируем функцию обратного вызова на событие TLS fingerprint клиента
		server.on <void (const tls::coder::id_t, const event::id_t, const awh::fingerprint::profile_t &)> ("fingerprint_tls", &Executor::fingerprintTLS, &executor, _1, _2, _3, &fgp);
		// Запускаем событие сервера
		server.start();
	}
	// Возвращаем результат
	return EXIT_SUCCESS;
}

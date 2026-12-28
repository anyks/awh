/**
 * @file tls-multicert.cpp
 * @date 2026-05-18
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
 * @brief Пример сервера TLS с несколькими сертификатами — демонстрация выбора сертификата по имени,
 *        запрошенному клиентом в расширении SNI, через фасад сервера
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
	private:
		// Объект фреймворка
	public:
		/**
		 * @brief Метод обработки событий записи данных клиентом
		 *
		 * @param eid  идентификатор клиента
		 * @param size размер данных для записи
		 *
		 */
		void write([[maybe_unused]] const event::id_t eid, const size_t size, [[maybe_unused]] void * ctx) noexcept {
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
		 * @param status новый статус сервера
		 * @param server объект сервера
		 *
		 */
		void status(const event::status_t status, server_t * server) noexcept {
			/**
			 * Определяем состояние сервера
			 */
			switch(static_cast <uint8_t> (status)){
				// Если событие сервера запущено
				case static_cast <uint8_t> (event::status_t::LAUNCHED): {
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
				log::print("TLS handshake complete: ID=%" PRIu64 ", ALPN protocol=%d", log::flag_t::INFO, tid, tls::coder::alpn::get(tid));
			}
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
		void fingerprintTLS(const tls::coder::id_t id, const event::id_t eid, const awh::fingerprint::profile_t & browser, [[maybe_unused]] awh::fingerprint::Store * fgp) noexcept {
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
 * @return код выхода из приложения
 *
 */
int32_t main(){
	/**
	 * Выполняем заведение модуля ядра первым делом
	 *
	 * @note Заведение захватывает выдачу памяти процесса и обязано идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 */
	fmk::initialize();
	// Создаём объект исполнителя для обработки событий сервера
	Executor executor;
	// Создаём объект отпечатка браузера
	awh::fingerprint::Store fgp;
	// Устанавливаем объект для работы с отпечатками TLS
	tls::coder::browser::store(&fgp);
	// Создаём объект сервера
	// server_t server;
	// Создаём объект DNS-резолвера
	unit::dns_t dns(event::family_t::IPV4);
	// Регистрируем объект транспортного уровня безопасности для базового шаблона TLS
	const tls::coder::id_t cts1 = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
	// Создаём объект сервера
	server_t server(cts1, &dns);
	// Устанавливаем список поддерживаемых DNS-серверов
	dns.setServers(vector <string> {"77.88.8.8", "77.88.8.1"});
	// Устанавливаем имя кластера для сервера
	server.clusterName("ANYKS");
	// Устанавливаем количество вокеров кластера для сервера
	server.clusterCount(0);
	// Включаем режим кластера для сервера
	server.clusterMode(event::mode_t::ENABLED);
	// Создаём событие сервера и сохраняем его идентификатор
	const event::id_t eid = server.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Устананавливаем опции события
	if(server.setOptions(eid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::REUSE_PORT | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY))
		// Записываем в лог сообщение об успешной установке опций события
		cout << " Successfully set event options!" << endl;
	// Записываем ошибку в лог установки опций события
	else cout << " Failed to set event options!" << endl;
	// Регистрируем объект транспортного уровня безопасности для шаблона TLS с точным доменным именем
	const tls::coder::id_t cts2 = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
	// Устанавливаем режим работы TLS для базового шаблона TLS
	tls::coder::mode::set(cts1, tls::coder::mode_t::MULTICERT);
	// Устанавливаем режим работы TLS для шаблона TLS с точным доменным именем
	tls::coder::mode::set(cts2, tls::coder::mode_t::MULTICERT);
	// Устанавливаем ALPN протоколы TLS базового шаблона TLS
	tls::coder::alpn::set(cts1, {
		{0,"h2"},
		{1,"http/1.1"}
	});
	// Устанавливаем ALPN протоколы TLS для шаблона TLS с точным доменным именем
	tls::coder::alpn::set(cts2, {
		{0,"h2"},
		{1,"h3"},
		{2,"http/1.1"}
	});
	// Устанавливаем файл центра сертификации TLS для базового шаблона TLS
	tls::coder::certificate::ca(cts1, "../sh/certificates", "ca.pem");
	// Устанавливаем файл центра сертификации TLS для шаблона TLS с точным доменным именем
	tls::coder::certificate::ca(cts2, "../sh/certificates", "ca.pem");
	// Устанавливаем имя хоста TLS (Указывать нужно после установки режима работы мультисертификатного TLS!!!!!!!)
	tls::coder::sni::set(cts2, "anyks.com");
	// Устанавливаем клиентский сертификат TLS для базового шаблона TLS
	tls::coder::certificate::set(cts1, "../sh/certificates/example/cert.pem");
	// Устанавливаем приватный ключ TLS для базового шаблона TLS
	tls::coder::certificate::privateKey(cts1, "../sh/certificates/example/key.pem");
	// Устанавливаем клиентский сертификат TLS для шаблона TLS с точным доменным именем
	tls::coder::certificate::set(cts2, "../sh/certificates/server/cert.pem");
	// Устанавливаем приватный ключ TLS для шаблона TLS с точным доменным именем
	tls::coder::certificate::privateKey(cts2, "../sh/certificates/server/key.pem");
	// Включаем проверку имени хоста TLS для базового шаблона TLS
	tls::coder::sni::validate(cts1, false);
	// Включаем проверку имени хоста TLS для шаблона TLS с точным доменным именем
	tls::coder::sni::validate(cts2, false);
	// Устанавливаем список доступных шифров TLS для базового шаблона TLS
	tls::coder::ciphers::set(cts1, {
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
	// Устанавливаем список доступных шифров TLS для шаблона TLS с точным доменным именем
	tls::coder::ciphers::set(cts2, {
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
	// Устанавливаем компрессор для транспортного уровня TLS для базового шаблона TLS
	tls::coder::compressors::set(cts1, {
		compressor::method_t::ZLIB,
		compressor::method_t::ZSTD,
		compressor::method_t::BROTLI
	});
	// Устанавливаем компрессор для транспортного уровня TLS для шаблона TLS с точным доменным именем
	tls::coder::compressors::set(cts2, {
		compressor::method_t::ZLIB,
		compressor::method_t::ZSTD,
		compressor::method_t::BROTLI
	});
	// Устанавливаем порт и хост сервера
	// if(server.setPort(2222) && server.setHost("127.0.0.1")){
	if(server.setPort(2222) && server.setHost("localhost")){
		// Устанавливаем таймаут сервера на чтение данных 6 секунд
		server.setTimeout(event::action_t::READ, 6000);
		// Регистрируем функцию обратного вызова на событие изменения статуса сервера
		server.on <void (const event::status_t)> ("status", &Executor::status, &executor, _1, &server);
		// Регистрируем функцию обратного вызова на событие записи данных сервером
		server.on <void (const event::id_t, const size_t, void *)> ("write", &Executor::write, &executor, _1, _2, _3);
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

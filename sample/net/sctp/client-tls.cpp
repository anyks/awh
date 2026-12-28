/**
 * @file client.cpp
 * @date 2025-10-25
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
 * @brief Пример клиента SCTP поверх TLS —
 *        демонстрация установки защищённой потоковой ассоциации и обмена данными с сервером
 *
 * @copyright Copyright © 2025
 *
 */

/**
 * Стандартные модули
 */
#include <iostream>
#include <cinttypes>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/net/engine.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/sys/fmk.hpp"
#include "../../../include/cryptography/tls/coder.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем пространство имён placeholders
 */
using namespace placeholders;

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
	// Устанавливаем уровень логирования
	// log::level(log::level_t::NONE);
	// Добавляем новое событие клиента SCTP
	event::id_t eid = engine::io::event(event::node_t::CLIENT, event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::SCTP);
	// Устанавливаем порт события
	engine::target::port::set(eid, 2222);
	// Инициализируем асинхронный движок ввода-вывода
	if(engine::io::initialize()){
		// Флаг завершения работы
		bool stop = false;
		// Регистрируем объект транспортного уровня безопасности
		tls::coder::id_t cts = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
		// Устанавливаем ALPN протоколы TLS
		tls::coder::alpn::set(cts, {{0,"http/1.1"}});
		// tls::coder::alpn::set(cts, {{0,"http/1.1"},{2,"h3"}});
		// Устанавливаем файл центра сертификации TLS
		tls::coder::certificate::ca(cts, "../sh/certificates", "ca.pem");
		// Включаем проверку имени хоста TLS
		tls::coder::sni::validate(cts, false);
		// Устанавливаем имя хоста TLS
		tls::coder::sni::set(cts, "anyks.com");
		// Устанавливаем клиентский сертификат TLS
		tls::coder::certificate::set(cts, "../sh/certificates/client/cert.pem");
		// Устанавливаем приватный ключ TLS
		tls::coder::certificate::privateKey(cts, "../sh/certificates/client/key.pem");
		// Создаём идентификатор транспортного уровня DTLS
		tls::coder::id_t ctl = tls::coder::io::transport(cts);
		// Регистрируем функцию обратного вызова на успешное завершение рукопожатия TLS
		tls::coder::io::on(ctl, [](const tls::coder::id_t id, const tls::coder::state_t state) noexcept -> void {
			/**
			 * Обрабатываем входящие состояния DTLS
			 */
			switch(static_cast <uint8_t> (state)){
				// Если состояние ошибки транспортного уровня
				case static_cast <uint8_t> (tls::coder::state_t::FAILED):
					// Записываем ошибку в лог транспортного уровня TLS
					log::print("Ошибка транспортного уровня TLS: ID=%" PRIu64 "", log::flag_t::CRITICAL, id);
				break;
				// Если состояние уничтожения объекта транспортного уровня
				case static_cast <uint8_t> (tls::coder::state_t::DESTROYED):
					// Записываем в лог сообщение об успешном удалении контекста TLS
					log::print("Контекст TLS успешно удалён: ID=%" PRIu64 "", log::flag_t::INFO, id);
				break;
				// Если состояние рукопожатия успешно завершено
				case static_cast <uint8_t> (tls::coder::state_t::HANDSHAKED): {
					// Записываем в лог сообщение об успешном завершении рукопожатия TLS и выводим выбранный ALPN протокол
					cout << " !!!!!!!!!!!!!!!! HANDSHAKE COMPLETE !!!!!!!!!!!!!!!!!\n\n" << tls::coder::io::info(id) << endl;
					cout << " !!!!!!!!!!!!!!!! SELECTED ALPN PROTOCOL !!!!!!!!!!!!!!!!!\n\n" << static_cast <uint16_t> (tls::coder::alpn::get(id)) << endl;
					cout << " !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!\n\n";
					cout << "Версия A-NTS: " << tls::coder::version() << endl << endl;
					cout << "Cipher: " << tls::coder::ciphers::info(id) << endl << endl;
					cout << "Certificate: " << tls::coder::certificate::info(id) << endl << endl;
					cout << "CRL Info: " << tls::coder::certificate::revocationListInfo(id) << endl << endl;
					cout << "Certificate Validation: " << (tls::coder::certificate::validate(id) ? "Valid" : "Invalid") << endl << endl;
					// Возвращаем данные сертификата TLS
					cout << "Certificate data:\n" << tls::coder::certificate::extract(id) << endl << endl;
					// Записываем в лог информацию о TLS соединении
					cout << tls::coder::peer::info(id) << endl;
					// Текст запроса к серверу
					const string request =
						"GET / HTTP/1.1\r\n"
						"Host: www.google.com\r\n"
						"Connection: close\r\n"
						"User-Agent: iouring-opentls-sample/1.0\r\n"
						"\r\n";
					// Если данные успешно зашифрованы TLS
					if(tls::coder::io::encrypt(id, request.c_str(), request.size()))
						// Записываем в лог сообщение об успешном шифровании данных TLS
						log::print("Успешно зашифрованы данные TLS: ID=%" PRIu64 ", %zu байт", log::flag_t::INFO, id, request.size());
					// Если данные не отправлены
					else log::print("Ошибка шифрования: ID=%" PRIu64 "", log::flag_t::CRITICAL, id);
				} break;
			}
		});
		// Регистрируем функцию обратного вызова на получение ошибок TLS
		tls::coder::io::on(ctl, [](const tls::coder::id_t id, [[maybe_unused]] const tls::coder::error_t error, const string & message) noexcept -> void {
			// Записываем в лог сообщение о предупреждающей ошибке TLS
			log::print("Ошибка TLS: ID=%" PRIu64 ", Сообщение=%s", log::flag_t::CRITICAL, id, message.c_str());
		});
		// Регистрируем функцию обратного вызова на запись данных TLS
		tls::coder::io::on(ctl, [](const tls::coder::id_t id, const tls::coder::event_t event, const size_t size) noexcept -> void {
			/**
			 * Обрабатываем тип события TLS
			 */
			switch(static_cast <uint8_t> (event)){
				// Если событие шифрования данных TLS
				case static_cast <uint8_t> (tls::coder::event_t::ENCRYPTION):
					// Записываем в лог сообщение о записи зашифрованных данных TLS
					log::print("Записаны зашифрованные данные TLS: ID=%" PRIu64 ", Размер=%zu байт", log::flag_t::INFO, id, size);
				break;
				// Если событие дешифрования данных TLS
				case static_cast <uint8_t> (tls::coder::event_t::DECRYPTION):
					// Записываем в лог сообщение о записи дешифрованных данных TLS
					log::print("Записаны дешифрованные данные TLS: ID=%" PRIu64 ", Размер=%zu байт", log::flag_t::INFO, id, size);
				break;
			}
		});
		// Регистрируем функцию обратного вызова на чтение данных TLS
		tls::coder::io::on(ctl, [eid, &stop](const tls::coder::id_t id, const tls::coder::event_t event, const uint8_t * buffer, const size_t size) noexcept -> void {
			/**
			 * Обрабатываем тип события TLS
			 */
			switch(static_cast <uint8_t> (event)){
				// Если событие шифрования данных TLS
				case static_cast <uint8_t> (tls::coder::event_t::ENCRYPTION): {
					// Отправляем данные обратно клиенту
					if(engine::io::send(eid, reinterpret_cast <const char *> (buffer), size))
						// Если данные успешно отправлены
						log::print("Отправлено зашифрованных данных: ID=%u, %zu байт", log::flag_t::INFO, eid, size);
					// Если данные не отправлены
					else log::print("Ошибка отправки зашифрованных данных: ID=%u", log::flag_t::CRITICAL, eid);
				} break;
				// Если событие дешифрования данных TLS
				case static_cast <uint8_t> (tls::coder::event_t::DECRYPTION): {
					// Получаем ответ сервера в расшифрованном виде
					const string response(reinterpret_cast <const char *> (buffer), size);
					// Записываем в лог сообщение полученных данных с сервера
					log::print("Получены данные с сервера TLS: ID=%" PRIu64 ", Размер=%zu байт.\n\n%s", log::flag_t::INFO, id, size, response.c_str());
					// Если флаг остановки ещё не указан
					if(!stop)
						// Устанавливаем флаг завершения работы
						stop = (response.rfind("</html>") != string::npos);
				} break;
			}
		});
		// Устананавливаем опции события
		if(engine::options::set(eid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY))
			// Записываем в лог сообщение об успешной установке опций события
			cout << " Успешно установлены опции события!" << endl;
		// Записываем ошибку в лог установки опций события
		else cout << " Ошибка установки опций события!" << endl;
		// Создаём объект SCTP протокола
		// Выполняем подписку на SCTP события
		engine::sctp::subscription(eid, {
			net::sctp::event_type_t::ASSOC_CHANGE,
			net::sctp::event_type_t::SHUTDOWN_EVENT,
			net::sctp::event_type_t::SEND_FAILED_EVENT,
			net::sctp::event_type_t::REMOTE_ERROR
		});
		// Устанавливаем IP-адрес события
		if(engine::address::set(eid, event::address_t::IPV4, "0.0.0.0")){
			// Устанавливаем адрес сервера назначения
			if(engine::target::set(eid, "127.0.0.1")){
				// Устанавливаем функцию обратного вызова на изменение статуса события
				engine::io::on(eid, [](const event::id_t eid, const event::status_t status) noexcept -> void {
					/**
					 * Обрабатываем статус события
					 */
					switch(static_cast <uint8_t> (status)){
						// Если статус принятия
						case static_cast <uint8_t> (event::status_t::ACCEPTED):
							// Записываем в лог сообщение о принятии события
							log::print("Событие принято: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус уничтожения
						case static_cast <uint8_t> (event::status_t::DESTROYED):
							// Записываем в лог сообщение об уничтожении события
							log::print("Событие подлежит уничтожению: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус инициализации
						case static_cast <uint8_t> (event::status_t::INITIAL):
							// Записываем в лог сообщение об инициализации события
							log::print("Событие инициализировано: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус запуска события
						case static_cast <uint8_t> (event::status_t::LAUNCHED):
							// Записываем в лог сообщение о запуске события
							log::print("Событие запущено: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус паузы события
						case static_cast <uint8_t> (event::status_t::PAUSED):
							// Записываем в лог сообщение о паузе события
							log::print("Событие на паузе: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус возобновления события
						case static_cast <uint8_t> (event::status_t::RESUMED):
							// Записываем в лог сообщение о возобновлении события
							log::print("Событие возобновлено: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус успешного выполнения события
						case static_cast <uint8_t> (event::status_t::SUCCESS):
							// Записываем в лог сообщение о успешном выполнении события
							log::print("Событие успешно выполнено: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус неудачного выполнения события
						case static_cast <uint8_t> (event::status_t::FAILURE):
							// Записываем в лог сообщение о неудачном выполнении события
							log::print("Событие выполнено с ошибкой: ID=%u", log::flag_t::CRITICAL, eid);
						break;
						// Если статус выполнения события в ожидании
						case static_cast <uint8_t> (event::status_t::PENDING):
							// Записываем в лог сообщение о выполнении события в ожидании
							log::print("Событие в ожидании: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус подключения события
						case static_cast <uint8_t> (event::status_t::CONNECTED):
							// Записываем в лог сообщение о подключении события
							log::print("Событие подключено: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус отмены события
						case static_cast <uint8_t> (event::status_t::CANCELLED):
							// Записываем в лог сообщение об отмене события
							log::print("Событие отменено: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус переподключения события
						case static_cast <uint8_t> (event::status_t::RECONNECTED):
							// Записываем в лог сообщение о переподключении события
							log::print("Событие переподключено: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус прослушивания события
						case static_cast <uint8_t> (event::status_t::LISTENING):
							// Записываем в лог сообщение о прослушивании события
							log::print("Событие прослушивается: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус возрождения события
						case static_cast <uint8_t> (event::status_t::REBIRTHED): {
							// Записываем в лог сообщение об возрождении события
							log::print("Событие возрождено: ID=%u", log::flag_t::INFO, eid);
							// Выполняем подписку на SCTP события
							engine::sctp::subscription(eid, {
								net::sctp::event_type_t::ASSOC_CHANGE,
								net::sctp::event_type_t::SHUTDOWN_EVENT,
								net::sctp::event_type_t::SEND_FAILED_EVENT,
								net::sctp::event_type_t::REMOTE_ERROR
							});
						} break;
					}
				});
				// Устанавливаем функцию обратного вызова на запись в событие
				engine::io::on(eid, static_cast <engine::callback::write_t> ([](const event::id_t eid, const size_t size) noexcept -> void {
					// Записываем в лог сообщение о записи данных
					log::print("Записано: ID=%u, %zu байт", log::flag_t::INFO, eid, size);
				}));
				// Устанавливаем функцию обратного вызова на информацию о сообщении SCTP-сокета
				engine::sctp::on(eid, static_cast <engine::callback::sctp::minfo_t> ([](const event::id_t eid, const net::sctp::minfo_t & minfo) noexcept -> void {
					// Записываем в лог информацию о сообщении SCTP-сокета
					log::print(
						"CTP Message Info: %d\n  - Stream Number: %d\n  - Payload Protocol ID: %d\n  - Context: %d\n  - Time to Live: %d\n  - Flags: %zu",
						log::flag_t::INFO, eid, minfo.num, minfo.ppid, minfo.ctx, minfo.ttl, minfo.flags.size()
					);
				}));
				// Устанавливаем функцию обратного вызова на создание события
				engine::sctp::on(eid, [](const event::id_t eid, net::sctp_event_t event) noexcept -> void {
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
				});
				// Устанавливаем функцию обратного вызова на чтение из события
				engine::io::on(eid, [ctl](const event::id_t eid, const uint8_t * data, const size_t size) noexcept -> void {
					// Получаем информацию о сообщении SCTP-сокета
					const net::sctp::minfo_t & minfo = engine::sctp::messageInfo(eid);
					// Записываем в лог информацию о сообщении SCTP-сокета
					cout << " SCTP Message Info2: " << endl;
					cout << "  - Stream Number: " << minfo.num << endl;
					cout << "  - Payload Protocol ID: " << static_cast <uint16_t> (minfo.ppid) << endl;
					cout << "  - Context: " << minfo.ctx << endl;
					cout << "  - Time to Live: " << minfo.ttl << endl;
					cout << "  - Flags: " << minfo.flags.size() << endl;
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
					// Если данные успешно дешифрованы TLS
					if(tls::coder::io::decrypt(ctl, data, size))
						// Записываем в лог сообщение об успешном дешифровании данных TLS
						log::print("Успешно дешифрованы данные TLS: ID=%" PRIu64 ", %zu байт", log::flag_t::INFO, ctl, size);
					// Если данные не отправлены
					else log::print("Ошибка дешифрования: ID=%u", log::flag_t::CRITICAL, eid);
				});
				// Устанавливаем функцию обратного вызова на ошибку события
				engine::io::on(eid, [](const event::id_t eid, const event::error_t error, const string & description) noexcept -> void {
					/**
					 * Обрабатываем статус события
					 */
					switch(static_cast <uint8_t> (error)){
						// Если ошибка неизвестного события
						case static_cast <uint8_t> (event::error_t::UNKNOWN):
							// Записываем ошибку в лог неизвестного события
							log::print("Неизвестная ошибка события: ID=%u, Описание=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка недопустимой операции
						case static_cast <uint8_t> (event::error_t::INVALID):
							// Записываем ошибку в лог недопустимой операции
							log::print("Недопустимая операция события: ID=%u, Описание=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка доступа запрещёния
						case static_cast <uint8_t> (event::error_t::ACCESS_DENIED):
							// Записываем ошибку в лог доступа запрещёния
							log::print("Доступ к событию запрещён: ID=%u, Описание=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка уже существующего объекта
						case static_cast <uint8_t> (event::error_t::ALREADY_EXISTS):
							// Записываем ошибку в лог уже существующего объекта
							log::print("Объект события уже существует: ID=%u, Описание=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка доступа к сокету
						case static_cast <uint8_t> (event::error_t::INVALID_SOCKET):
							// Записываем ошибку в лог доступа к сокету
							log::print("Ошибка доступа к сокету события: ID=%u, Описание=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка некорректного адреса
						case static_cast <uint8_t> (event::error_t::INVALID_ADDRESS):
							// Записываем ошибку в лог некорректного адреса
							log::print("Некорректный адрес события: ID=%u, Описание=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка ошибки подключения
						case static_cast <uint8_t> (event::error_t::CONNECTION_FAIL):
							// Записываем ошибку в лог подключения
							log::print("Ошибка подключения события: ID=%u, Описание=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка недостаточно ресурсов
						case static_cast <uint8_t> (event::error_t::INSUFFICIENT_RES):
							// Записываем ошибку в лог недостаточно ресурсов
							log::print("Недостаточно ресурсов для события: ID=%u, Описание=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка события
						case static_cast <uint8_t> (event::error_t::EVENT_FAIL):
							// Записываем ошибку в лог события
							log::print("Ошибка события: ID=%u, Описание=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если объект не найден
						case static_cast <uint8_t> (event::error_t::NOT_FOUND):
							// Записываем ошибку в лог события
							log::print("Объект события не найден: ID=%u, Описание=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
					}
				});
				// Устанавливаем функцию обратного вызова на удачное подключение к серверу
				engine::io::on(eid, static_cast <engine::callback::connect_t> ([ctl](const event::id_t eid, const bool ok) noexcept -> void {
					// Записываем в лог сообщение о принятии события
					log::print("Событие подключения: ID=%u, результат: %s", log::flag_t::INFO, eid, ok ? "YES" : "NO");
					// Если подключение успешно
					if(ok){
						// Если рукопожатие TLS успешно
						if(tls::coder::io::handshake(ctl))
							// Записываем в лог сообщение о начале рукопожатия TLS
							log::print("Начинаем процесс рукопожатия: ID=%u", log::flag_t::INFO, ctl);
						// Если рукопожатие TLS не выполнено
						else log::print("Ошибка рукопожатия TLS: ID=%" PRIu64 "", log::flag_t::CRITICAL, ctl);
					}
				}));
				// Устанавливаем функцию обратного вызова на общее событие
				engine::io::on(eid, [](const event::id_t eid, const event::action_t action) noexcept -> void {
					/**
					 * Обрабатываем действие события
					 */
					switch(static_cast <uint8_t> (action)){
						// Если действие является чтением
						case static_cast <uint8_t> (event::action_t::READ):
							// Записываем в лог сообщение о чтении события
							log::print("Событие на чтение: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является записью
						case static_cast <uint8_t> (event::action_t::WRITE):
							// Записываем в лог сообщение о записи события
							log::print("Событие на запись: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является подключением
						case static_cast <uint8_t> (event::action_t::CONNECT):
							// Записываем в лог сообщение о подключении события
							log::print("Событие на подключение: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является отключением
						case static_cast <uint8_t> (event::action_t::DISCONNECT):
							// Записываем в лог сообщение об отключении события
							log::print("Событие на отключение: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является переподключением
						case static_cast <uint8_t> (event::action_t::RECONNECT):
							// Записываем в лог сообщение о переподключении события
							log::print("Событие на переподключение: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является закрытием
						case static_cast <uint8_t> (event::action_t::CLOSE):
							// Записываем в лог сообщение о закрытии события
							log::print("Событие на закрытие подключения: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является изменением
						case static_cast <uint8_t> (event::action_t::CHANGE):
							// Записываем в лог сообщение об изменении события
							log::print("Событие на изменение: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является удалением
						case static_cast <uint8_t> (event::action_t::DELETE):
							// Записываем в лог сообщение об удалении события
							log::print("Событие на удаление: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является переименованием
						case static_cast <uint8_t> (event::action_t::RENAME):
							// Записываем в лог сообщение о переименовании события
							log::print("Событие на переименование: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является изменением атрибутов
						case static_cast <uint8_t> (event::action_t::ATTRIB):
							// Записываем в лог сообщение об изменении атрибутов события
							log::print("Событие на изменение атрибутов: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является отзывом доступа
						case static_cast <uint8_t> (event::action_t::REVOKE):
							// Записываем в лог сообщение об отзыве доступа события
							log::print("Событие на отзыв доступа: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является изменением счётчика жёстких ссылок
						case static_cast <uint8_t> (event::action_t::HDLINK):
							// Записываем в лог сообщение о изменении счётчика жёстких ссылок события
							log::print("Событие на изменение счётчика жёстких ссылок: ID=%u", log::flag_t::INFO, eid);
						break;
					}
				});
				// Устанавливаем таймаут события на чтение
				// engine::timer::timeout(eid, event::action_t::READ, 3000);
				// Устанавливаем таймаут события на запись
				engine::timer::timeout(eid, event::action_t::WRITE, 3000);
				// Устанавливаем таймаут события на подключение
				engine::timer::timeout(eid, event::action_t::CONNECT, 5000);
				// Выполняем фиксацию настроек события сервера
				if(engine::io::commit(eid)){
					// Если подключение к серверу прошло успешно
					if(engine::io::connect(eid)){
						// Выполняем запуск события
						if(engine::io::launch(eid)){
							// Записываем в лог сообщение об успешном запуске события
							cout << " Событие успешно запущено!" << endl;
							/**
							 * Запускаем опрос событий
							 */
							while(!stop && engine::io::poll());
						// Записываем ошибку в лог запуска события
						} else cout << " Ошибка запуска события!" << endl;
					}
				}
			// Если адрес назначения не установлен
			} else cout << " Ошибка установки адреса сервера!" << endl;
		// Если адрес не установлен
		} else cout << " Ошибка установки адреса клиента!" << endl;
	}
	// Возвращаем результат
	return 0;
}

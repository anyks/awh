/**
 * @file server.cpp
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
 * @brief Пример мультикаст-сервера для сценария однорангового обнаружения (mDNS,
 *        SSDP) — демонстрация прослушивания мультикаст-группы и ответа на запросы клиентов в группу или напрямую
 *
 * @copyright Copyright © 2025
 *
 */

/**
 * 1. Peer-to-peer discovery (mDNS, SSDP)
 * Клиент отправляет запрос в мультикаст (224.0.0.251:5353 для mDNS),
 * Серверы слушают этот адрес и отвечают либо в мультикаст, либо напрямую клиенту.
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
	// Добавляем новое событие сервера
	event::id_t eid = engine::io::event(event::node_t::SERVER, event::family_t::IPV4, event::type_t::DATAGRAM);
	// Устанавливаем порт события
	engine::source::port::set(eid, 5000);
	// Инициализируем асинхронный движок ввода-вывода
	if(engine::io::initialize()){
		// Устанавливаем мультикастовый режим события
		if(engine::delivery::set(eid, event::delivery_mode_t::MULTICAST)){
			// Устанавливаем TTL для мультикастового события
			if(engine::hops::set(eid, event::hops_t::NETWORK)){
				// Устананавливаем опции события
				if(engine::options::set(eid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::REUSE_PORT | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::MULTICAST_LOOPBACK))
					// Записываем в лог сообщение об успешной установке опций события
					cout << " Успешно установлены опции события!" << endl;
				// Записываем ошибку в лог установки опций события
				else cout << " Ошибка установки опций события!" << endl;
				// Можно установить сетевой интерфейс через который пойдёт трафик
				// Или сначала установить IP-адрес который висит на сетевом интерфейсе, тогда он будет активирован, а потом установить группу мультикаста
				// engine::iface::set(eid, "en0");
				// Устанавливаем IP-адрес события
				if(engine::address::set(eid, event::address_t::IPV4, "239.1.2.3")){
					// Устанавливаем адрес сервера назначения
					if(engine::multicast::membership(eid, event::mode_t::ENABLED, "239.1.2.3", "0.0.0.0")){
						// Выполняем фиксацию настроек события сервера
						if(engine::io::commit(eid)){
							// Устанавливаем функцию обратного вызова на событие сервера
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
								}
							});
							// Устанавливаем функцию обратного вызова на подключение нового клиента
							engine::io::on(eid, static_cast <engine::callback::accept_t> ([](const event::id_t eid, const event::id_t cid) noexcept -> void {
								// Записываем в лог сообщение о принятии события
								log::print("Событие принято: ID=%u, Клиентский ID=%u, ADDR=%s:%d", log::flag_t::INFO, eid, cid, engine::address::get(cid, event::address_t::IPV4).c_str(), engine::source::port::get(cid));
								// Устанавливаем функцию обратного вызова на изменение статуса события
								engine::io::on(cid, [](const event::id_t eid, const event::status_t status) noexcept -> void {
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
									}
								});
								// Устанавливаем функцию обратного вызова на запись в событие
								engine::io::on(cid, static_cast <engine::callback::write_t> ([](const event::id_t eid, const size_t size) noexcept -> void {
									// Записываем в лог сообщение о записи данных
									log::print("Записано: ID=%u, %zu байт", log::flag_t::INFO, eid, size);
								}));
								// Флаг отправки сообщений
								static bool sending = false;
								// Устанавливаем функцию обратного вызова на чтение из события
								engine::io::on(cid, [eid](const event::id_t cid, const uint8_t * data, const size_t size) noexcept -> void {
									// Текст входящего сообщения
									string message(reinterpret_cast <const char *> (data), size);
									// Записываем в лог сообщение о чтении данных
									log::print("Прочитано: ID=%u, %zu байт, сообщение: %s", log::flag_t::INFO, cid, size, message.c_str());
									// Если сообщение ещё не отправлено
									if(!sending){
										// Устанавливаем флаг отправки сообщения
										sending = !sending;
										// Помечаем сообщение
										message.append("1");
										// Отправляем данные обратно клиенту
										if(engine::io::send(eid, message.c_str(), message.length()))
											// Если данные успешно отправлены
											log::print("Отправлено в группу: ID=%u, %zu байт", log::flag_t::INFO, eid, message.length());
										// Если данные не отправлены
										else log::print("Ошибка отправки в группу: ID=%u", log::flag_t::CRITICAL, eid);
										// Помечаем сообщение
										message.append("2");
										// Отправляем данные обратно клиенту
										if(engine::io::send(cid, message.c_str(), message.length()))
											// Если данные успешно отправлены
											log::print("Отправлено клиенту: ID=%u, %zu байт", log::flag_t::INFO, cid, message.length());
										// Если данные не отправлены
										else log::print("Ошибка отправки клиенту: ID=%u", log::flag_t::CRITICAL, cid);
									}
								});
								// Устанавливаем функцию обратного вызова на ошибку события
								engine::io::on(cid, [](const event::id_t eid, const event::error_t error, const string & description) noexcept -> void {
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
								// Устанавливаем функцию обратного вызова на общее событие
								engine::io::on(cid, [](const event::id_t eid, const event::action_t action) noexcept -> void {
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
							}));
							// Устанавливаем функцию обратного вызова на запись в событие
							engine::io::on(eid, static_cast <engine::callback::write_t> ([](const event::id_t eid, const size_t size) noexcept -> void {
								// Записываем в лог сообщение о записи данных
								log::print("Записано: ID=%u, %zu байт", log::flag_t::INFO, eid, size);
							}));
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
							// engine::timer::timeout(eid, event::action_t::READ, 5000);
							// Устанавливаем таймаут события на запись
							// engine::timer::timeout(eid, event::action_t::WRITE, 5000);
							// Выполняем запуск события сервера и таймера
							if(engine::io::launch(eid)){
								// Записываем в лог сообщение об успешном запуске события
								cout << " Событие успешно запущено!" << endl;
								/**
								 * Запускаем опрос событий
								 */
								while(engine::io::poll());
							// Записываем ошибку в лог запуска события
							} else cout << " Ошибка запуска события!" << endl;
						}
					}
				// Если адрес не установлен
				} else cout << " Ошибка установки адреса события!" << endl;
			// Если TTL мультикастового события не установлен
			} else {
				// Записываем ошибку в лог установки TTL мультикастового события
				cout << " Ошибка установки TTL мультикастового события!" << endl;
			}
		// Если мультикастовый режим события не установлен
		} else {
			// Записываем ошибку в лог установки мультикастового режима события
			cout << " Ошибка установки мультикастового режима события!" << endl;
		}
	}
	// Возвращаем результат
	return EXIT_SUCCESS;
}

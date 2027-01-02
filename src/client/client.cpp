/**
 * @file client.cpp
 * @date 2026-04-05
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
 * @brief Реализация фасада клиента — сборка транспорта, TLS и DNS-резолвера в единый объект подключения,
 *        маршрутизация событий движка ввода-вывода в пользовательские функции обратного вызова и управление жизненным
 *        циклом клиентских соединений TCP, UDP, SCTP, UDS, DTLS и QUIC
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/fmk.hpp"
#include "../../include/sys/log.hpp"
#include "../../include/client/client.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Используем пространство имён placeholders
 */
using namespace placeholders;

/**
 * @brief Конструктор структуры для хранения параметров DNS-резолвера
 *
 */
awh::Client::Domain_Name_System::Domain_Name_System() noexcept :
 id(0), alive(15000), client(nullptr) {}
	
/**
 * @brief Конструктор структуры идентификаторов клиента
 *
 */
awh::Client::Identifier::Identifier() noexcept : eid(0), ctl(0) {}

/**
 * @brief Конструктор структуры параметров протокола SCTP
 *
 */
awh::Client::SCTP::SCTP() noexcept : fin(false), rx(0), tx(0), stream(0) {}

/**
 * @brief Конструктор структуры общих параметров авторизации
 *
 */
awh::Client::Params::Params() noexcept :
 stream(proto::quic::connection_t::INVALID_STREAM),
 type(event::type_t::NONE),
 protocol(event::protocol_t::NONE) {}

/**
 * @brief Метод проверки рабочего состояния клиента
 *
 * @return результат проверки рабочего состояния
 *
 */
bool awh::Client::active() const noexcept {
	// Если объект юнита клиента не создан
	if(this->_unit == nullptr)
		// Выводим отрицательный результат
		return false;
	// Определяем тип адреса целевого хоста
	const net_addr_t::type_t hostType = this->_unit->addr.host(this->_host);
	// IP-литерал и UDS не требуют резолвинга
	const bool literal = (
		(hostType == net_addr_t::type_t::IPV4) ||
		(hostType == net_addr_t::type_t::IPV6) ||
		(hostType == net_addr_t::type_t::FS)
	);
	// Если объект DNS-резолвера установлен и хост требует резолвинга
	if(this->_dns.client != nullptr && !literal)
		// Выводим результат проверки рабочего состояния DNS-резолвера
		return this->_dns.client->working();
	/**
	 * Рабочее состояние проверяется на активном юните транспорта: для транспорта
	 * QUIC работает выделенный юнит, для остальных транспортов - общий юнит клиента
	 */
	return (
		(this->_params.protocol == event::protocol_t::QUIC) ?
		this->_unit->quic.working() :
		this->_unit->client.working()
	);
}
/**
 * @brief Метод изменения статуса клиента
 *
 * @param index  индекс очереди запускаемого события
 * @param status новый статус клиента
 *
 */
void awh::Client::status(const uint8_t index, const event::status_t status) noexcept {
	/**
	 * Временное состояние клиента
	 */
	switch(index){
		// Если мы получили статус события клиента
		case 0: {
			// Выполняем функцию обратного вызова
			this->_callback.call <void (const event::status_t)> ("status", status);
			// Если работа клиента запущена
			if(status == event::status_t::LAUNCHED){
				// Выполняем запуск работы клиента, если клиент не запущен
				if(!((this->_params.protocol == event::protocol_t::QUIC) ?
				      this->_unit->quic.launch(this->_id.eid) :
				      this->_unit->client.launch(this->_id.eid))){
					// Если функция обратного вызова не установлена
					if(!this->_callback.is("error")){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("This client ID=%u cannot be started", __PRETTY_FUNCTION__, {
								static_cast <uint16_t> (index),
								static_cast <uint16_t> (status)
							}, log::flag_t::WARNING, static_cast <event::id_t> (this->_id.eid));
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("This client ID=%u cannot be started", log::flag_t::WARNING, this->_id.eid);
						#endif
					}
				// Если клиент запущен удачно
				} else {
					// Получаем адрес назначения клиента
					const string & target = (
						(this->_params.protocol == event::protocol_t::QUIC) ?
						this->_unit->quic.getTarget(this->_id.eid) :
						this->_unit->client.getTarget(this->_id.eid)
					);
					// Получаем порт назначения клиента
					const uint16_t port = (
						(this->_params.protocol == event::protocol_t::QUIC) ?
						this->_unit->quic.getTargetPort(this->_id.eid) :
						this->_unit->client.getTargetPort(this->_id.eid)
					);
					// Выполняем функцию обратного вызова
					this->_callback.call <void (const string &, const uint16_t)> ("launch", target, port);
				}
			}
		} break;
		// Если мы получили статус события DNS-резолвера
		case 1: {
			/**
			 * В зависимости от статуса события DNS-резолвера выполняем определённые действия
			 */
			switch(static_cast <uint8_t> (status)){
				// Если событие DNS-резолвера запущено
				case static_cast <uint8_t> (event::status_t::LAUNCHED): {
					// Извлекаем семейство IP-адресов
					const event::family_t family = (
						(this->_params.protocol == event::protocol_t::QUIC) ?
						this->_unit->quic.family(this->_id.eid) :
						this->_unit->client.family(this->_id.eid)
					);
					/**
					 * Определяем принадлежит ли хост, к IP-адресу
					 */
					switch(static_cast <uint8_t> (this->_unit->addr.host(this->_host))){
						// Для типа IPv4
						case static_cast <uint8_t> (net_addr_t::type_t::IPV4):
						// Для типа IPv6
						case static_cast <uint8_t> (net_addr_t::type_t::IPV6): {
							// Получаем статус юнита клиента
							const event::status_t status = (
								(this->_params.protocol == event::protocol_t::QUIC) ?
								awh_cast <const unit::unit_t *> (&this->_unit->quic)->status(this->_id.eid) :
								awh_cast <const unit::unit_t *> (&this->_unit->client)->status(this->_id.eid)
							);
							// Если событие клиента не запущено, запускаем его
							if(status == event::status_t::NONE){
								// Устанавливаем адрес хоста целевой машины для клиента
								if((this->_params.protocol == event::protocol_t::QUIC) ?
								    this->_unit->quic.setTarget(this->_id.eid, this->_host) : this->_unit->client.setTarget(this->_id.eid, this->_host)){
									// Если событие клиента не запущено, запускаем его
									if((this->_params.protocol == event::protocol_t::QUIC) ?
									    this->_unit->quic.commit(this->_id.eid) : this->_unit->client.commit(this->_id.eid)){
										// Получаем адрес назначения клиента
										const string & target = (
											(this->_params.protocol == event::protocol_t::QUIC) ?
											this->_unit->quic.getTarget(this->_id.eid) :
											this->_unit->client.getTarget(this->_id.eid)
										);
										// Выполняем функцию обратного вызова
										this->_callback.call <void (const event::family_t, const string &, const string &)> ("ready", family, this->_host, target);
										// Если протокол активирован как QUIC
										if(this->_params.protocol == event::protocol_t::QUIC)
											// Запускаем активный юнит транспорта
											this->_unit->quic.start();
										// Запускаем активный юнит транспорта
										else this->_unit->client.start();
									}
								}
							}
							// Выходим из функции
							return;
						}
					}
					// Выполняем резолвинг доменного имени
					if(!this->_dns.client->resolve(this->_dns.id, family, this->_host, this->_dns.alive.load(std::memory_order_acquire))){
						// Создаём текст ошибки резолвинга доменного имени
						const string error = fmk::format("It was not possible to obtain an IP address for the domain name \"%s\"", this->_host.c_str());
						// Если функция обратного вызова не установлена
						if(!this->_callback.is("error")){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("%s", __PRETTY_FUNCTION__, {
									static_cast <uint16_t> (index),
									static_cast <uint16_t> (status)
								}, log::flag_t::WARNING, error.c_str());
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("%s", log::flag_t::WARNING, error.c_str());
							#endif
						// Выполняем функцию обратного вызова
						} else this->_callback.call <void (const event::error_t, const string &)> ("error", event::error_t::NOT_FOUND, error);
					}
				} break;
				// Если событие DNS-резолвера остановлено
				case static_cast <uint8_t> (event::status_t::DESTROYED):
					// Если протокол активирован как QUIC
					if(this->_params.protocol == event::protocol_t::QUIC)
						// Останавливаем активный юнит транспорта
						this->_unit->quic.stop();
					// Останавливаем активный юнит транспорта
					else this->_unit->client.stop();
				break;
			}
		} break;
	}
}
/**
 * @brief Метод обработки готовности к отправке ранних данных QUIC (RFC 9001 §4.6)
 *
 * @param идентификатор события
 *
 */
void awh::Client::earlyData(const event::id_t) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active())
		// Выполняем функцию обратного вызова
		this->_callback.call <void (void)> ("early");
}
/**
 * @brief Метод обработки событий подключения клиента к удалённому серверу
 *
 * @param    идентификатор клиента
 * @param ok результат подключения
 *
 */
void awh::Client::connect(const event::id_t, const bool ok) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active()){
		/**
		 * Для транспорта QUIC рукопожатие выполняется самим соединением, а его
		 * завершение юнит клиента уже транслировал сюда - слой TLS-over-stream обходим
		 */
		if(this->_params.protocol == event::protocol_t::QUIC){
			// При установлении соединения сбрасываем поток по умолчанию (началась новая сессия)
			if(ok)
				// Устанавливаем параметры потока
				this->_params.stream = proto::quic::connection_t::INVALID_STREAM;
			// Выполняем функцию обратного вызова о подключении к удалённому серверу
			this->_callback.call <void (const bool)> ("connect", ok);
			// Выходим из метода
			return;
		}
		// Если объект транспортного уровня безопасности установлен
		if(this->_id.ctl > 0){
			// Если подключение успешно
			if(ok){
				// Если рукопожатие TLS не выполнено
				if(!tls::coder::io::handshake(this->_id.ctl)){
					// Если функция обратного вызова не установлена
					if(!this->_callback.is("error_tls")){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("TLS handshake is failed", __PRETTY_FUNCTION__, {ok}, log::flag_t::WARNING);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("TLS handshake is failed", log::flag_t::WARNING);
						#endif
					}
				// Если рукопожатие TLS выполнено успешно, выходим из функции
				} else return;
			}
			// Если подключение успешное
			if(ok){
				// Если протокол активирован как QUIC
				if(this->_params.protocol == event::protocol_t::QUIC)
					// Уничтожаем событие клиента на активном юните транспорта
					this->_unit->quic.destroy(this->_id.eid);
				// Уничтожаем событие клиента на активном юните транспорта
				else this->_unit->client.destroy(this->_id.eid);
			}
			// Выполняем функцию обратного вызова
			this->_callback.call <void (const bool)> ("connect", false);
		// Если объект транспортного уровня безопасности не установлен, выполняем функцию обратного вызова
		} else this->_callback.call <void (const bool)> ("connect", ok);
	}
}
/**
 * @brief Метод обработки событий записи данных клиентом
 *
 * @param      идентификатор клиента
 * @param size размер данных для записи
 *
 */
void awh::Client::write(const event::id_t, const size_t size) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active())
		// Выполняем функцию обратного вызова
		this->_callback.call <void (const size_t)> ("write", size);
	/**
	 * Если отправка данных потоковым транспортом завершена флагом fin: по факту
	 * записи данных в сокет завершаем соединение (клиент всегда единственный)
	 */
	if(this->_fin){
		// Сбрасываем флаг завершения отправки данных потоковым транспортом
		this->_fin = false;
		// Завершаем соединение клиента
		this->destroy();
	}
}
/**
 * @brief Метод обработки принятой датаграммы приложения QUIC (RFC 9221)
 *
 * @param      идентификатор события
 * @param data данные принятой датаграммы
 *
 */
void awh::Client::message(const event::id_t, const string & data) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active())
		// Выполняем функцию обратного вызова
		this->_callback.call <void (const string &)> ("datagram", data);
}
/**
 * @brief Метод обработки освобождения буфера отправки потока соединения QUIC (сигнал writable)
 *
 * @param     идентификатор события
 * @param sid идентификатор потока приложения
 *
 */
void awh::Client::writable(const event::id_t, const uint64_t sid) noexcept {
	// Если клиент находится в рабочем состоянии
	if(this->active())
		// Выполняем функцию обратного вызова готовности потока принимать данные
		this->_callback.call <void (const uint64_t)> ("writable", sid);
}
/**
 * @brief Метод обработки событий изменения состояния клиента
 *
 * @param        идентификатор клиента
 * @param status новый статус клиента
 *
 */
void awh::Client::state(const event::id_t, const event::status_t status) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active()){
		// Выполняем функцию обратного вызова
		this->_callback.call <void (const event::status_t)> ("state", status);
		// Если статус клиента изменился на "уничтожен"
		if(status == event::status_t::DESTROYED){
			// Обнуляем идентификатор клиента
			this->_id.eid = 0;
			// Сбрасываем позицию чтения шифротекста
			this->_offset = 0;
			// Освобождаем буфер ожидающего отправки шифротекста
			this->_residue.clear();
			// Если объект DNS-резолвера установлен
			if(this->_dns.client != nullptr)
				// Останавливаем событие DNS-резолвера
				this->_dns.client->stop();
			// Если объект DNS-резолвера не установлен
			else {
				// Если протокол активирован как QUIC
				if(this->_params.protocol == event::protocol_t::QUIC)
					// Останавливаем активный юнит транспорта
					this->_unit->quic.stop();
				// Останавливаем активный юнит транспорта
				else this->_unit->client.stop();
			}
		}
	}
}
/**
 * @brief Метод обработки действий клиента
 *
 * @param        идентификатор клиента
 * @param action действие клиента
 *
 */
void awh::Client::action(const event::id_t, const event::action_t action) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active())
		// Выполняем функцию обратного вызова
		this->_callback.call <void (const event::action_t)> ("action", action);
}
/**
 * @brief Метод обработки информационных метаданных о дейтаграммном пакете
 *
 * @param      идентификатор события
 * @param info информационные метаданные о дейтаграммном пакете
 *
 */
void awh::Client::traffic(const event::id_t, const net::dgram_info_t & info) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active())
		// Выполняем функцию обратного вызова
		this->_callback.call <void (const net::dgram_info_t &)> ("traffic", info);
}
/**
 * @brief Метод обработки завершения соединения QUIC (RFC 9000 §10)
 *
 * @param       идентификатор события
 * @param error код ошибки завершения соединения
 *
 */
void awh::Client::closed(const event::id_t, const proto::quic::error_t error) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active())
		// Выполняем функцию обратного вызова
		this->_callback.call <void (const proto::quic::error_t)> ("disconnect", error);
}
/**
 * @brief Метод обработки аварийного завершения потока соединения QUIC удалённым эндпоинтом
 *
 * @param      идентификатор события
 * @param sid  идентификатор потока приложения
 * @param code код ошибки приложения принятого фрейма RESET_STREAM
 *
 */
void awh::Client::abort(const event::id_t, const uint64_t sid, const uint64_t code) noexcept {
	// Если клиент находится в рабочем состоянии
	if(this->active())
		// Извещаем приложение об аварийном завершении потока удалённым эндпоинтом
		this->_callback.call <void (const uint64_t, const uint64_t)> ("abort", sid, code);
}
/**
 * @brief Метод обработки событий получения данных клиентом
 *
 * @param        идентификатор клиента
 * @param buffer буфер данных клиента
 * @param size   размер данных клиента
 *
 */
void awh::Client::read(const event::id_t, const uint8_t * buffer, const size_t size) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active()){
		// Если объект транспортного уровня безопасности установлен
		if(this->_id.ctl > 0){
			// Если данные не расшифрованы
			if(!tls::coder::io::decrypt(this->_id.ctl, buffer, size)){
				// Если функция обратного вызова не установлена
				if(!this->_callback.is("error_tls")){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("TLS decryption data is failed", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("TLS decryption data is failed", log::flag_t::WARNING);
					#endif
				}
			}
		// Если объект транспортного уровня безопасности не установлен, выполняем функцию обратного вызова
		} else this->_callback.call <void (const uint8_t *, const size_t)> ("read", buffer, size);
	}
}
/**
 * @brief Метод обработки события ошибки
 *
 * @param         идентификатор события
 * @param error   код ошибки
 * @param message сообщение об ошибке
 *
 */
void awh::Client::error(const event::id_t, const event::error_t error, const string & message) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active())
		// Выполняем функцию обратного вызова
		this->_callback.call <void (const event::error_t, const string &)> ("error", error, message);
}
/**
 * @brief Метод обработки событий доступности/недоступности очереди исходящих данных клиента
 *
 * @param        идентификатор клиента
 * @param status статус доступности очереди
 * @param size   размер доступных данных очереди
 *
 */
void awh::Client::available(const event::id_t, const event::status_t status, const size_t size) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active())
		// Выполняем функцию обратного вызова
		this->_callback.call <void (const event::status_t, const size_t)> ("available", status, size);
}
/**
 * @brief Метод обработки событий истечения таймаута клиента
 *
 * @param        идентификатор клиента
 * @param action тип действия для истекшего таймаута
 * @param delay  задержка таймаута в миллисекундах
 * @return       нужно ли завершить клиента после истечения таймаута
 *
 */
bool awh::Client::timeout(const event::id_t, const event::action_t action, const uint32_t delay) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active()){
		// Выполняем получение идентификатора функции обратного вызова
		const callback_t::id_t fid = this->_callback.id("timeout");
		// Если функция обратного вызова установлена
		if(this->_callback.is(fid))
			// Выполняем функцию обратного вызова
			return this->_callback.call <bool (const event::action_t, const uint32_t)> (fid, action, delay);
	}
	// Возвращаем значение, указывающее на то, что клиента нужно завершить после истечения таймаута
	return true;
}
/**
 * @brief Метод обработки попыток подключения клиента к удалённому серверу
 *
 * @param          идентификатор DNS-запроса
 * @param domain   доменное имя для резолвинга
 * @param attempts количество попыток подключения
 *
 */
void awh::Client::attempts(const unit::dns_t::id_t, const string & domain, const uint8_t attempts) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии
	if(this->_dns.client->working())
		// Выполняем функцию обратного вызова
		this->_callback.call <void (const string &, const uint8_t)> ("attempts_dns", domain, attempts);
}
/**
 * @brief Метод обработки собранных данных потока соединения QUIC
 *
 * @param      идентификатор события
 * @param sid  идентификатор потока приложения
 * @param data собранные данные потока
 * @param fin  флаг завершения потока удалённым эндпоинтом
 *
 */
void awh::Client::stream(const event::id_t, const uint64_t sid, const string & data, const bool fin) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active())
		// Выполняем функцию обратного вызова
		this->_callback.call <void (const uint64_t, const string &, const bool)> ("stream", sid, data, fin);
}
/**
 * @brief Метод обработки неудачного резолвинга доменного имени
 *
 * @param        идентификатор DNS-запроса
 * @param record тип записи DNS
 * @param domain доменное имя
 *
 */
void awh::Client::failure(const unit::dns_t::id_t, const unit::dns_t::record_t record, const string & domain) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии
	if(this->_dns.client->working()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0){
			// Если протокол активирован как QUIC
			if(this->_params.protocol == event::protocol_t::QUIC)
				// Уничтожаем событие клиента на активном юните транспорта
				this->_unit->quic.destroy(this->_id.eid);
			// Уничтожаем событие клиента на активном юните транспорта
			else this->_unit->client.destroy(this->_id.eid);
		}
		// Выполняем функцию обратного вызова
		this->_callback.call <void (const unit::dns_t::record_t, const string &)> ("failure_dns", record, domain);
	}
}
/**
 * @brief Метод обработки события неотправленных данных клиента
 *
 * @param        идентификатор клиента
 * @param error  тип ошибки отправки данных
 * @param buffer данные, которые не удалось отправить
 * @param size   размер данных, которые не удалось отправить
 *
 */
void awh::Client::spool(const event::id_t, const event::send_error_t error, const uint8_t * buffer, const size_t size) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active())
		// Выполняем функцию обратного вызова
		this->_callback.call <void (const event::send_error_t, const uint8_t *, const size_t)> ("spool", error, buffer, size);
}
/**
 * @brief Метод резолвинга доменного имени в сетевой адрес
 *
 * @param        идентификатор DNS-запроса
 * @param family семейство адресов (IPv4/IPv6)
 * @param domain доменное имя для резолвинга
 * @param addr   указатель на структуру для хранения результата резолвинга
 *
 */
void awh::Client::resolve(const unit::dns_t::id_t, const event::family_t family, const string & domain, const net::addr_t * addr) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии
	if(this->_dns.client->working()){
		// Если событие клиента не запущено, запускаем его
		if(awh_cast <unit::unit_t *> (&this->_unit->client)->status(this->_id.eid) == event::status_t::NONE){
			// Устанавливаем адрес хоста целевой машины для клиента
			if((this->_params.protocol == event::protocol_t::QUIC) ?
			    this->_unit->quic.setTarget(this->_id.eid, addr) : this->_unit->client.setTarget(this->_id.eid, addr)){
				// Выполняем фиксацию параметров клиента
				if((this->_params.protocol == event::protocol_t::QUIC) ?
				    this->_unit->quic.commit(this->_id.eid) : this->_unit->client.commit(this->_id.eid)){
					// Получаем адрес назначения клиента
					const string & target = (
						(this->_params.protocol == event::protocol_t::QUIC) ?
						this->_unit->quic.getTarget(this->_id.eid) :
						this->_unit->client.getTarget(this->_id.eid)
					);
					// Выполняем функцию обратного вызова
					this->_callback.call <void (const event::family_t, const string &, const string &)> ("ready", family, domain, target);
					// Если резолвер или цикл событий остановлены из обработчика готовности, транспорт уже не запускаем
					if(!this->_dns.client->working() || !unit::active())
						// Выходим из функции
						return;
					// Если протокол активирован как QUIC
					if(this->_params.protocol == event::protocol_t::QUIC)
						// Запускаем активный юнит транспорта
						this->_unit->quic.start();
					// Запускаем активный юнит транспорта
					else this->_unit->client.start();
				}
			}
		}
	}
}
/**
 * Приём сообщений SCTP SOCK_SEQPACKET собирается лишь на системах с нативным SCTP
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
	/**
	 * @brief Метод обработки принятого сообщения SCTP SOCK_SEQPACKET
	 *
	 * @param eid  идентификатор события
	 * @param data данные принятого сообщения
	 * @param size размер данных принятого сообщения
	 * @param info метаданные принятого сообщения SCTP
	 *
	 */
	void awh::Client::message(const event::id_t eid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t & info) noexcept {
		// Если клиент находится в рабочем состоянии
		if(this->active()){
			// Сохраняем номер потока принятого сообщения на время расшифровки TLS
			this->_sctp.rx = info.num;
			// Запоминаем признак завершения записи принятого сообщения
			this->_sctp.fin = (info.flags.find(net::sctp::receipt_t::END_OF_RECORD) != info.flags.end());
			// Если объект транспортного уровня безопасности установлен
			if(this->_id.ctl > 0){
				// Расшифровываем полезную нагрузку сообщения слоем записей TLS (номер потока остаётся в заголовке SCTP)
				tls::coder::io::decrypt(this->_id.ctl, data, size);
			// Без TLS выдаём данные потока приложения напрямую
			} else this->stream(eid, info.num, string(reinterpret_cast <const char *> (data), size), this->_sctp.fin);
		}
	}
#endif
/**
 * @brief Метод выдачи шифротекста TLS сетевому движку
 *
 * @param        идентификатор клиента
 * @param buffer адрес указателя на буфер выдаваемых данных
 * @param size   ёмкость запроса на входе и размер выданных данных на выходе
 * @return       признак продолжения вытягивания данных
 *
 */
bool awh::Client::source(const event::id_t, const uint8_t ** buffer, size_t & size) noexcept {
	// Если ожидающего отправки шифротекста больше нет
	if(this->_offset >= this->_residue.size()){
		// Выданных данных нет
		size = 0;
		// Выводим отрицательный результат - источник исчерпан
		return false;
	}
	/**
	 * Выдаём столько шифротекста, сколько движок готов принять: записи TLS идут
	 * потоком байт, поэтому выдача по частям порядок не нарушает
	 */
	const size_t actual = ((size < (this->_residue.size() - this->_offset)) ? size : (this->_residue.size() - this->_offset));
	// Выдаём буфер ожидающего отправки шифротекста сетевому движку
	(* buffer) = reinterpret_cast <const uint8_t *> (this->_residue.data()) + this->_offset;
	// Выдаём размер выдаваемого шифротекста
	size = actual;
	/**
	 * Сдвигаем позицию чтения сразу: выданное движком принимается целиком, а буфер
	 * до возврата из функции не изменяется, поэтому выданный указатель остаётся годным
	 */
	this->_offset += actual;
	// Выводим положительный результат - вытягивание продолжается
	return true;
}
/**
 * @brief Метод постановки шифротекста TLS в очередь на отправку
 *
 * @param buffer буфер шифротекста
 * @param size   размер шифротекста
 *
 */
void awh::Client::residueTLS(const uint8_t * buffer, const size_t size) noexcept {
	// Если выданный сетевому движку шифротекст уже отправлен целиком
	if(this->_offset >= this->_residue.size()){
		// Сбрасываем позицию чтения шифротекста
		this->_offset = 0;
		// Освобождаем буфер шифротекста
		this->_residue.clear();
	// Иначе освобождаем буфер от уже отправленного шифротекста
	} else if(this->_offset > 0) {
		// Удаляем из буфера отправленную часть шифротекста
		this->_residue.erase(0, this->_offset);
		// Сбрасываем позицию чтения шифротекста
		this->_offset = 0;
	}
	/**
	 * Накапливаем шифротекст в буфере: записи TLS отправляются строго в порядке
	 * шифрования, поэтому новая запись становится в хвост, а не идёт в сокет
	 * мимо ожидающих отправки
	 */
	this->_residue.append(reinterpret_cast <const char *> (buffer), size);
	/**
	 * Для транспорта SCTP SOCK_SEQPACKET шифротекст уходит сообщением указанного потока
	 * ассоциации: номер потока сохраняется на время шифрования, вытягивание не используется
	 */
	if((this->_params.protocol == event::protocol_t::SCTP) && (this->_params.type == event::type_t::SEQPACKET)){
		/**
		 * Отправка потоком SCTP собирается лишь на системах с нативным SCTP
		 */
		#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
			// Метаданные отправляемого сообщения SCTP
			net::sctp::minfo_t info;
			// Устанавливаем номер потока приложения отправляемого сообщения
			info.num = static_cast <uint16_t> (this->_sctp.tx);
			// Отправляем накопленный шифротекст сообщением указанного потока SCTP
			this->_unit->client.send(this->_id.eid, this->_residue.data(), this->_residue.size(), info, true);
			// Освобождаем буфер шифротекста после отправки
			this->_residue.clear();
			// Сбрасываем позицию чтения шифротекста
			this->_offset = 0;
		#endif
	// Для остальных транспортов заводим вытягивание шифротекста сетевым движком
	} else this->_unit->client.send(this->_id.eid, nullptr, 0);
}
/**
 * @brief Метод получения состояния TLS
 *
 * @param       идентификатор TLS
 * @param state состояние TLS
 *
 */
void awh::Client::stateTLS(const tls::coder::id_t, const tls::coder::state_t state) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active()){
		// Выполняем функцию обратного вызова
		this->_callback.call <void (const tls::coder::state_t)> ("state_tls", state);
		// Если состояние рукопожатия успешно завершено
		if(state == tls::coder::state_t::HANDSHAKED)
			// Выполняем функцию обратного вызова
			this->_callback.call <void (const bool)> ("connect", true);
	}
}
/**
 * @brief Метод получения ошибок TLS
 *
 * @param         идентификатор TLS
 * @param error   код ошибки TLS
 * @param message сообщение об ошибке TLS
 *
 */
void awh::Client::errorTLS(const tls::coder::id_t, const tls::coder::error_t error, const string & message) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active()){
		// Если функция обратного вызова не установлена
		if(!this->_callback.is("error_tls")){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (error), message}, log::flag_t::CRITICAL, message.c_str());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, message.c_str());
			#endif
		// Выполняем функцию обратного вызова
		} else this->_callback.call <void (const tls::coder::error_t, const string &)> ("error_tls", error, message);
	}
}
/**
  @brief Метод получения событий шифрования/дешифрования данных TLS
 *
 * @param        идентификатор TLS
 * @param event  тип события TLS
 * @param buffer буфер данных для события шифрования/дешифрования TLS
 * @param size   размер полезной нагрузки в буфере для события шифрования/дешифрования TLS
 *
 */
void awh::Client::processTLS(const tls::coder::id_t, const tls::coder::event_t event, const uint8_t * buffer, const size_t size) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active()){
		/**
		 * Обрабатываем тип события TLS
		 */
		switch(static_cast <uint8_t> (event)){
			// Если событие шифрования данных TLS
			case static_cast <uint8_t> (tls::coder::event_t::ENCRYPTION):
				// Ставим шифротекст в очередь на отправку серверу
				this->residueTLS(buffer, size);
			break;
			// Если событие дешифрования данных TLS
			case static_cast <uint8_t> (tls::coder::event_t::DECRYPTION): {
				// Если транспорт SCTP SOCK_SEQPACKET выдаём расшифрованные данные потоком приложения
				if((this->_params.protocol == event::protocol_t::SCTP) && (this->_params.type == event::type_t::SEQPACKET))
					// Выдаём данные потока с сохранённым номером потока принятого сообщения
					this->stream(this->_id.eid, this->_sctp.rx, string(reinterpret_cast <const char *> (buffer), size), this->_sctp.fin);
				// Для остальных транспортов выполняем функцию обратного вызова чтения
				else this->_callback.call <void (const uint8_t *, const size_t)> ("read", buffer, size);
			} break;
		}
	}
}
/**
 * @brief Метод остановки клиента
 *
 */
void awh::Client::stop() noexcept {
	// Если DNS-резолвер или клиент находятся в рабочем состоянии
	if(this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0){
			// Определяем тип адреса целевого хоста
			const net_addr_t::type_t hostType = this->_unit->addr.host(this->_host);
			// IP-литерал и UDS не требуют резолвинга
			const bool literal = (
				(hostType == net_addr_t::type_t::IPV4) ||
				(hostType == net_addr_t::type_t::IPV6) ||
				(hostType == net_addr_t::type_t::FS)
			);
			// Если объект DNS-резолвера установлен и хост требует резолвинга
			if(this->_dns.client != nullptr && !literal)
				// Останавливаем событие DNS-резолвера
				this->_dns.client->stop();
			// Если резолвинг не требуется или DNS-резолвер не установлен
			else {
				// Если протокол активирован как QUIC
				if(this->_params.protocol == event::protocol_t::QUIC)
					// Останавливаем активный юнит транспорта
					this->_unit->quic.stop();
				// Останавливаем активный юнит транспорта
				else this->_unit->client.stop();
			}
		// Если идентификатор клиента не установлен
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
}
/**
 * @brief Метод запуска клиента
 *
 */
void awh::Client::start() noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0){
			// Определяем тип адреса целевого хоста
			const net_addr_t::type_t hostType = this->_unit->addr.host(this->_host);
			// IP-литерал и UDS не требуют резолвинга
			const bool literal = (
				(hostType == net_addr_t::type_t::IPV4) ||
				(hostType == net_addr_t::type_t::IPV6) ||
				(hostType == net_addr_t::type_t::FS)
			);
			// Если объект DNS-резолвера установлен и хост требует резолвинга
			if(this->_dns.client != nullptr && !literal)
				// Запускаем событие DNS-резолвера
				this->_dns.client->start();
			// Если резолвинг не требуется или DNS-резолвер не установлен
			else {
				// Если событие клиента не запущено, запускаем его
				if(awh_cast <unit::unit_t *> (&this->_unit->client)->status(this->_id.eid) == event::status_t::NONE){
					// Выполняем фиксацию параметров клиента
					if((this->_params.protocol == event::protocol_t::QUIC) ?
					    this->_unit->quic.commit(this->_id.eid) : this->_unit->client.commit(this->_id.eid)){
						// Выполняем получение идентификатора функции обратного вызова
						const callback_t::id_t fid = this->_callback.id("ready");
						// Если функция обратного вызова установлена
						if(this->_callback.is(fid)){
							// Получаем адрес назначения клиента
							const string & target = (
								(this->_params.protocol == event::protocol_t::QUIC) ?
								this->_unit->quic.getTarget(this->_id.eid) :
								this->_unit->client.getTarget(this->_id.eid)
							);
							// Извлекаем семейство IP-адресов
							const event::family_t family = (
								(this->_params.protocol == event::protocol_t::QUIC) ?
								this->_unit->quic.family(this->_id.eid) :
								this->_unit->client.family(this->_id.eid)
							);
							// Выполняем функцию обратного вызова
							this->_callback.call <void (const event::family_t, const string &, const string &)> (fid, family, target, target);
						}
						/**
						 * Бюджет потоков SCTP SOCK_SEQPACKET заказываем после commit (сокет создан) и до подключения
						 */
						#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
							// Если транспорт SCTP SOCK_SEQPACKET — поднимаем бюджет потоков ассоциации
							if((this->_params.protocol == event::protocol_t::SCTP) && (this->_params.type == event::type_t::SEQPACKET)){
								// Параметры инициализации ассоциации SCTP
								net::sctp::initmsg_t initmsg;
								// Устанавливаем число исходящих потоков ассоциации (нумерация в порядке QUIC тратит 4 номера на поток каждого типа)
								initmsg.ostreams = 256;
								// Устанавливаем число входящих потоков ассоциации
								initmsg.istreams = 256;
								// Заказываем бюджет потоков ассоциации до подключения
								this->_unit->client.initMessages(this->_id.eid, initmsg);
							}
						#endif
						// Если протокол активирован как QUIC
						if(this->_params.protocol == event::protocol_t::QUIC)
							// Запускаем активный юнит транспорта
							this->_unit->quic.start();
						// Запускаем активный юнит транспорта
						else this->_unit->client.start();
					}
				}
			}
		// Если идентификатор клиента не установлен
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
}
/**
 * @brief Метод приостановки работы клиента
 *
 * @return результат выполнения приостановки работы
 *
 */
bool awh::Client::pause() noexcept {
	// Если DNS-резолвер или клиент находятся в рабочем состоянии
	if(this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0)
			// Приостанавливаем событие клиента
			return (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.pause(this->_id.eid) :
				this->_unit->client.pause(this->_id.eid)
			);
		// Если идентификатор клиента не установлен
		else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод возобновления работы клиента
 *
 * @return результат выполнения возобновления работы
 *
 */
bool awh::Client::resume() noexcept {
	// Если DNS-резолвер или клиент находятся в рабочем состоянии
	if(this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0)
			// Возобновляем событие клиента
			return (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.resume(this->_id.eid) :
				this->_unit->client.resume(this->_id.eid)
			);
		// Если идентификатор клиента не установлен
		else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод уничтожения события клиента
 *
 */
void awh::Client::destroy() noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0){
		// Запоминаем идентификатор уничтожаемого клиента
		const event::id_t eid = this->_id.eid;
		// Обнуляем идентификатор клиента
		this->_id.eid = 0;
		// Сбрасываем позицию чтения шифротекста
		this->_offset = 0;
		// Освобождаем буфер ожидающего отправки шифротекста
		this->_residue.clear();
		// Если протокол активирован как QUIC
		if(this->_params.protocol == event::protocol_t::QUIC)
			// Уничтожаем событие клиента на активном юните транспорта
			this->_unit->quic.destroy(eid);
		// Уничтожаем событие клиента на активном юните транспорта
		else this->_unit->client.destroy(eid);
	// Если идентификатор клиента не установлен
	} else if(this->active()) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
}
/**
 * @brief Метод проверки, жив ли клиент
 *
 * @return результат проверки
 *
 */
bool awh::Client::isAlive() const noexcept {
	// Возвращаем результат проверки активности клиента
	return (this->_id.eid > 0);
}
/**
 * @brief Метод подключения клиента к удалённому хосту
 *
 * @return результат выполнения подключения
 *
 */
bool awh::Client::connect() noexcept {
	// Если DNS-резолвер или клиент находятся в рабочем состоянии
	if(this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0){
			/**
			 * @brief Копируем идентификатор события в переменную
			 *
			 * @note Поле принадлежит упакованной структуре, ссылку на него взять нельзя, а
			 *       подключение принимает именно ссылку
			 *
			 */
			const event::id_t eid = this->_id.eid;
			// Выполняем подключение к удалённому серверу
			return (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.connect(eid) :
				this->_unit->client.connect(eid)
			);
		// Если идентификатор клиента не установлен
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод отключения клиента от удалённого сервера
 *
 * @return результат выполнения отключения
 *
 */
bool awh::Client::disconnect() noexcept {
	// Если DNS-резолвер или клиент находятся в рабочем состоянии
	if(this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0)
			// Отключаем клиента от удалённого сервера
			return (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.disconnect(this->_id.eid) :
				this->_unit->client.disconnect(this->_id.eid)
			);
		// Если идентификатор клиента не установлен
		else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод установки функций обратного вызова
 *
 * @param callback функции обратного вызова
 *
 */
void awh::Client::callback(const callback_t & callback) noexcept {
	// Выполняем установку функции обратного вызова на событие получение данных от сервера
	this->_callback.set("read", callback);
	// Выполняем установку функции обратного вызова при отправке данных на сервер
	this->_callback.set("write", callback);
	// Выполняем установку функции обратного вызова на событие готовности клиента к работе
	this->_callback.set("ready", callback);
	// Выполняем установку функции обратного вызова при изменении состояния клиента
	this->_callback.set("state", callback);
	// Выполняем установку функции обратного вызова на событие неотправленных данных клиентом
	this->_callback.set("spool", callback);
	// Выполняем установку функции обратного вызова на событие получения ошибок
	this->_callback.set("error", callback);
	// Выполняем установку функции обратного вызова на событие изменения статуса клиента
	this->_callback.set("status", callback);
	// Выполняем установку функции обратного вызова на событие изменения состояния клиента
	this->_callback.set("action", callback);
	// Выполняем установку функции обратного вызова при получении информационных метаданных о дейтаграммном пакете
	this->_callback.set("traffic", callback);
	// Выполняем установку функции обратного вызова на событие запуска клиента
	this->_callback.set("launch", callback);
	// Выполняем установку функции обратного вызова на событие истечения таймаута клиента
	this->_callback.set("timeout", callback);
	// Выполняем установку функции обратного вызова при подключении клиента к удалённому серверу
	this->_callback.set("connect", callback);
	// Выполняем установку функции обратного вызова на событие доступности/недоступности очереди исходящих данных клиента
	this->_callback.set("available", callback);
	// Выполняем установку функции обратного вызова на событие получения ошибок TLS
	this->_callback.set("error_tls", callback);
	// Выполняем установку функции обратного вызова на событие получения состояния TLS
	this->_callback.set("state_tls", callback);
	// Выполняем установку функции обратного вызова на событие неудачного резолвинга доменного имени DNS-резолвером
	this->_callback.set("failure_dns", callback);
	// Выполняем установку функции обратного вызова на событие завершения попыток резолвинга доменного имени DNS-резолвером
	this->_callback.set("attempts_dns", callback);
}
/**
 * @brief Метод получения данных от сервера
 *
 * @return результат получения данных
 *
 */
bool awh::Client::recv() noexcept {
	// Если DNS-резолвер или клиент находятся в рабочем состоянии
	if(this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0)
			// Выполняем получение данных от сервера
			return (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.recv(this->_id.eid) :
				this->_unit->client.recv(this->_id.eid)
			);
		// Если идентификатор клиента не установлен
		else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод отправки данных серверу
 *
 * @param buffer буфер данных для отправки
 * @param size   размер данных для отправки
 * @return       количество байт данных, отправленных серверу
 *
 */
size_t awh::Client::send(const void * buffer, const size_t size) noexcept {
	// Если DNS-резолвер или клиент находятся в рабочем состоянии
	if(this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0){
			/**
			 * Для транспорта QUIC данные без явного потока уходят в неявный поток по
			 * умолчанию: открываем его лениво при первой отправке и переиспользуем далее
			 * (для мультиплекса используйте send(sid, buffer, size))
			 */
			if(this->_params.protocol == event::protocol_t::QUIC){
				// Если поток по умолчанию ещё не открыт
				if(this->_params.stream == proto::quic::connection_t::INVALID_STREAM)
					// Открываем двунаправленный поток по умолчанию для неявной отправки
					this->_params.stream = this->open(false);
				// Отправляем данные в поток по умолчанию
				return this->send(this->_params.stream, buffer, size, false);
			}
			// Если идентификатор TLS и объект TLS установлены
			if(this->_id.ctl > 0){
				// Если шифрование данных TLS выполнено успешно
				if(tls::coder::io::encrypt(this->_id.ctl, buffer, size))
					// Возвращаем размер отправленных данных
					return size;
				// Возвращаем значение по умолчанию
				return 0;
			}
			// Выполняем отправку данных серверу
			return (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.send(this->_id.eid, buffer, size) :
				this->_unit->client.send(this->_id.eid, buffer, size)
			);
		// Если идентификатор клиента не установлен
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод проверки принятия ранних данных удалённым сервером QUIC (RFC 9001 §4.6.2)
 *
 * @return результат проверки
 *
 */
bool awh::Client::early() const noexcept {
	// Выводим результат принятия ранних данных соединением QUIC
	return this->_unit->quic.early();
}
/**
 * @brief Метод установки уведомления о перегрузке пути QUIC (RFC 9000 §13.4)
 *
 * @param mode режим уведомления о перегрузке пути
 *
 */
void awh::Client::ecn(const bool mode) noexcept {
	// Устанавливаем режим уведомления о перегрузке пути QUIC
	this->_unit->quic.ecn(mode);
}
/**
 * @brief Метод установки локальных транспортных параметров соединения QUIC (RFC 9000 §7.4)
 *
 * @param params локальные транспортные параметры
 *
 */
void awh::Client::params(const proto::quic::params::params_t & params) noexcept {
	// Устанавливаем локальные транспортные параметры соединения QUIC
	this->_unit->quic.params(params);
}
/**
 * @brief Метод извлечения сохранённого токена проверки адреса QUIC (RFC 9000 §8.1.3)
 *
 * @return токен проверки адреса (пусто - токен не получен)
 *
 */
const string & awh::Client::token() const noexcept {
	// Выводим сохранённый токен проверки адреса QUIC
	return this->_unit->quic.token();
}
/**
 * @brief Метод установки сохранённого токена проверки адреса QUIC (RFC 9000 §8.1.3)
 *
 * @param token токен проверки адреса
 *
 */
void awh::Client::token(string_view token) noexcept {
	// Устанавливаем сохранённый токен проверки адреса QUIC
	this->_unit->quic.token(token);
}
/**
 * @brief Метод получения предельного размера отправляемой датаграммы QUIC (RFC 9221 §3)
 *
 * @return предельный размер данных датаграммы в октетах (0 - датаграммы не поддерживаются)
 *
 */
size_t awh::Client::datagrams() const noexcept {
	/**
	 * Определяем протокол транспорта клиента: предельный размер датаграммы
	 * адресуется общим методом, а его источник зависит от протокола
	 */
	switch(static_cast <uint8_t> (this->_params.protocol)){
		// Для транспорта QUIC - предел датаграммы приложения соединения (RFC 9221 §3)
		case static_cast <uint8_t> (event::protocol_t::QUIC):
			// Выводим предельный размер данных отправляемой датаграммы QUIC
			return this->_unit->quic.datagrams();
	}
	/**
	 * Датаграммы доступны только датаграммным транспортам (UDP, SCTP SEQPACKET);
	 * для них предел оценивается по MTU сетевого интерфейса за вычетом заголовков
	 * IP и UDP, что позволяет отправлять датаграммы без фрагментации на пути
	 */
	if((this->_params.type == event::type_t::DATAGRAM) || (this->_params.type == event::type_t::SEQPACKET)){
		// Извлекаем семейство IP-адресов
		const event::family_t family = (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.family(this->_id.eid) :
			this->_unit->client.family(this->_id.eid)
		);
		// Извлекаем MTU сетевого интерфейса события клиента
		const uint32_t mtu = this->_unit->client.getMaximumTransmissionUnit(this->_id.eid);
		// Накладные расходы заголовков IP и UDP по семейству адресов (IPv4 - 20+8, IPv6 - 40+8)
		const uint16_t overhead = ((family == event::family_t::IPV6) ? 48 : 28);
		// Выводим предельный размер данных датаграммы (MTU за вычетом заголовков)
		return ((mtu > overhead) ? static_cast <size_t> (mtu - overhead) : 0);
	}
	// Для потоковых транспортов (TCP, SCTP STREAM) датаграммы не поддерживаются
	return 0;
}
/**
 * @brief Метод отправки датаграммы приложения серверу QUIC (RFC 9221)
 *
 * @param buffer буфер данных датаграммы для отправки
 * @param size   размер данных датаграммы для отправки
 * @return       результат отправки
 *
 */
bool awh::Client::datagram(const void * buffer, const size_t size) noexcept {
	/**
	 * Определяем протокол транспорта клиента: отправка датаграммы адресуется общим
	 * методом, а её доставка зависит от протокола
	 */
	switch(static_cast <uint8_t> (this->_params.protocol)){
		// Для транспорта QUIC отправляем ненадёжную датаграмму приложения (RFC 9221)
		case static_cast <uint8_t> (event::protocol_t::QUIC):
			// Выполняем отправку датаграммы приложения серверу
			return this->_unit->quic.datagram(string_view(reinterpret_cast <const char *> (buffer), size));
	}
	/**
	 * Датаграммы доступны только датаграммным транспортам (UDP, SCTP SEQPACKET);
	 * для потоковых транспортов (TCP, SCTP STREAM) отправка датаграмм не поддерживается,
	 * иначе метод давал бы неоднозначное поведение
	 */
	if((this->_params.type == event::type_t::DATAGRAM) || (this->_params.type == event::type_t::SEQPACKET))
		// Отправляем данные одной датаграммой через общий метод отправки
		return (this->send(buffer, size) > 0);
	// Для потоковых транспортов отправка датаграмм не поддерживается
	return false;
}
/**
 * @brief Метод открытия потока приложения соединения QUIC
 *
 * @param mode режим однонаправленного потока
 * @return     идентификатор открытого потока
 *
 */
uint64_t awh::Client::open(const bool mode) noexcept {
	/**
	 * Определяем протокол транспорта клиента: открытие потока адресуется общим
	 * методом, а его смысл зависит от протокола
	 */
	switch(static_cast <uint8_t> (this->_params.protocol)){
		// Для транспорта QUIC открываем новый поток приложения соединения
		case static_cast <uint8_t> (event::protocol_t::QUIC):
			// Выводим идентификатор открытого потока приложения
			return this->_unit->quic.open(mode);
		// Для транспорта SCTP SOCK_SEQPACKET выделяем номер потока приложения (мультиплексирование ведёт ядро SCTP)
		case static_cast <uint8_t> (event::protocol_t::SCTP): {
			// Если тип сокета SEQPACKET — транспорт мультиплексирует потоки
			if(this->_params.type == event::type_t::SEQPACKET){
				// Номер потока в порядке QUIC: клиентские двунаправленные 0,4,8…, однонаправленные 2,6,10…
				const uint64_t sid = ((this->_sctp.stream * 4) + (mode ? 2 : 0));
				// Увеличиваем счётчик открытых потоков транспорта
				this->_sctp.stream += 1;
				// Выводим идентификатор открытого потока приложения
				return sid;
			}
		} break;
	}
	/**
	 * Для транспортов без мультиплексирования соединение представляет собой
	 * единственный поток с нулевым идентификатором
	 */
	return 0;
}
/**
 * @brief Метод аварийного завершения потока приложения
 *
 * @details Способ завершения зависит от транспорта: QUIC сбрасывает поток кадрами
 *          RESET_STREAM/STOP_SENDING, не закрывая соединение; SCTP SOCK_SEQPACKET
 *          завершает указанный поток терминальной записью с признаком конца (пустую
 *          запись движок не отправляет, а покадрового сброса с кодом ошибки SCTP не
 *          несёт); у транспортов без мультиплексирования единственный поток есть
 *          соединение, и его сброс разрушает событие клиента.
 *
 * @param sid  идентификатор потока приложения
 * @param code код ошибки приложения
 * @return     результат сброса
 *
 */
bool awh::Client::reset(const uint64_t sid, const uint64_t code) noexcept {
	// Если клиент не находится в рабочем состоянии — сбрасывать нечего
	if(!this->active())
		// Возвращаем отрицательный результат
		return false;
	/**
	 * Определяем протокол транспорта клиента: сброс адресуется общим методом,
	 * а способ завершения потока зависит от протокола
	 */
	switch(static_cast <uint8_t> (this->_params.protocol)){
		// Для транспорта QUIC аварийно завершаем поток соединения, не закрывая его
		case static_cast <uint8_t> (event::protocol_t::QUIC):
			// Сбрасываем поток приложения кадрами RESET_STREAM/STOP_SENDING
			return this->_unit->quic.reset(sid, code);
		/**
		 * Завершение потока SCTP SOCK_SEQPACKET собирается лишь на системах с нативным SCTP
		 */
		#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
			// Для транспорта SCTP завершаем указанный поток ассоциации
			case static_cast <uint8_t> (event::protocol_t::SCTP): {
				// Если тип сокета SEQPACKET — транспорт мультиплексирует потоки
				if(this->_params.type == event::type_t::SEQPACKET){
					// Метаданные завершающей записи потока SCTP
					net::sctp::minfo_t info;
					// Устанавливаем номер завершаемого потока приложения
					info.num = static_cast <uint16_t> (sid);
					// Терминальный октет завершающей записи: пустую запись движок не отправляет
					static const uint8_t marker = 0;
					// Завершаем поток терминальной записью с признаком конца, не разрывая ассоциацию
					this->_unit->client.send(this->_id.eid, &marker, 1, info, true);
					// Возвращаем положительный результат
					return true;
				}
			} break;
		#endif
	}
	/**
	 * Для транспортов без мультиплексирования единственный поток есть соединение:
	 * аварийное завершение потока эквивалентно разрушению события клиента
	 */
	this->destroy();
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод завершения соединения QUIC приложением (RFC 9000 §10.2)
 *
 * @param code   код ошибки приложения
 * @param reason человекочитаемая причина завершения
 *
 */
void awh::Client::close(const uint64_t code, string_view reason) noexcept {
	/**
	 * Определяем протокол транспорта клиента: завершение соединения адресуется общим
	 * методом, а способ завершения зависит от протокола
	 */
	switch(static_cast <uint8_t> (this->_params.protocol)){
		// Для транспорта QUIC отправляем фрейм завершения соединения (RFC 9000 §10.2)
		case static_cast <uint8_t> (event::protocol_t::QUIC): {
			// Выполняем завершение соединения приложением
			this->_unit->quic.close(code, reason);
			// Прерываем дальнейшую обработку после завершения соединения QUIC
			return;
		}
	}
	/**
	 * Для остальных транспортов завершаем соединение уничтожением события клиента
	 * (для потоковых транспортов завершение эквивалентно destroy)
	 */
	this->destroy();
}
/**
 * @brief Метод установки водяных меток буфера отправки (backpressure)
 *
 * @details Для транспорта QUIC задаются водяные метки буфера отправки потоков
 *          соединения; для остальных транспортов верхняя метка задаёт ёмкость
 *          буфера отправки соединения (движок извещает об освобождении места
 *          откликом "writable"), нижняя метка отдельно не применяется.
 *
 * @param high верхняя водяная метка (ёмкость буфера отправки потока)
 * @param low  нижняя водяная метка (порог сигнала "writable")
 *
 */
void awh::Client::sendWaterMarks(const size_t high, const size_t low) noexcept {
	/**
	 * Определяем протокол транспорта клиента: водяные метки адресуется общим
	 * методом, а их смысл зависит от протокола
	 */
	switch(static_cast <uint8_t> (this->_params.protocol)){
		// Для транспорта QUIC устанавливаем водяные метки буфера отправки потоков
		case static_cast <uint8_t> (event::protocol_t::QUIC): {
			// Устанавливаем водяные метки буфера отправки потоков соединения
			this->_unit->quic.sendWaterMarks(high, low);
			// Прерываем дальнейшую обработку после установки меток QUIC
			return;
		}
	}
	// Для остальных транспортов верхняя метка задаёт ёмкость буфера отправки соединения
	this->_unit->client.setBufferSize(this->_id.eid, event::action_t::WRITE, high);
}
/**
 * @brief Метод назначения pull-источника данных потока приложения
 *
 * @details Для транспорта QUIC источник назначается потоку соединения (RFC 9000 §2.2);
 *          для остальных транспортов QUIC-коллбэк оборачивается в адаптер источника
 *          движка (вытягивание ведёт движок через отклик source).
 *
 * @param sid    идентификатор потока приложения
 * @param source pull-источник данных тела потока
 *
 */
void awh::Client::dataSource(const uint64_t sid, proto::quic::connection_t::data_source_callback_t source) noexcept {
	/**
	 * Определяем протокол транспорта клиента: источник адресуется общим методом,
	 * а модель вытягивания зависит от протокола
	 */
	switch(static_cast <uint8_t> (this->_params.protocol)){
		// Для транспорта QUIC назначаем pull-источник данных потока
		case static_cast <uint8_t> (event::protocol_t::QUIC): {
			// Назначаем pull-источник данных тела потока
			this->_unit->quic.dataSource(sid, source);
			// Прерываем дальнейшую обработку после назначения источника QUIC
			return;
		}
	}
	// Признак исчерпания источника после последнего куска
	auto eof = make_shared <bool> (false);
	// Признак выдачи буфера движку (освобождается на следующем запросе)
	auto handed = make_shared <bool> (false);
	/**
	 * @brief Удерживаемый буфер вытянутых данных источника
	 *
	 * @details Для остальных транспортов вытягивание ведёт движок через отклик source,
	 *          отдающий указатель на собственный буфер; QUIC-источник заполняет выданный
	 *          буфер, поэтому оборачиваем его в адаптер с удерживаемым буфером.
	 *
	 */
	auto buffer = make_shared <vector <uint8_t>> ();
	// Назначаем движку источник-адаптер поверх QUIC-коллбэка
	this->_unit->client.source(this->_id.eid, [source, sid, buffer, handed, eof](const event::id_t, const uint8_t ** data, size_t & size) noexcept -> bool {
		// Если предыдущий буфер движком уже принят - освобождаем его
		if(* handed){
			// Очищаем буфер под следующий кусок
			buffer->clear();
			// Снимаем признак выдачи буфера
			(* handed) = false;
		}
		// Если источник исчерпан после последнего куска - вытягивание завершено
		if(* eof){
			// Выданных данных нет
			size = 0;
			// Возвращаем отрицательный результат
			return false;
		}
		// Если удерживаемого буфера нет - запрашиваем кусок у QUIC-источника
		if(buffer->empty()){
			// Выделяем буфер под отданную движком ёмкость
			buffer->resize(size);
			// Признак конца данных от источника
			bool end = false;
			// Заполняем буфер данными источника
			const int64_t filled = source(sid, buffer->data(), size, end);
			// Если источник отказал - вытягивание завершено
			if(filled < 0){
				// Выданных данных нет
				size = 0;
				// Возвращаем отрицательный результат
				return false;
			}
			// Если данных пока нет - приостанавливаем вытягивание до следующего слива
			if(filled == 0){
				// Выданных данных нет
				size = 0;
				// Возвращаем результат: конец данных завершает вытягивание
				return !end;
			}
			// Усекаем буфер до фактически выданного размера
			buffer->resize(static_cast <size_t> (filled));
			// Запоминаем признак конца данных
			(* eof) = end;
		}
		// Выдаём движку указатель на буфер источника
		(* data) = buffer->data();
		// Выдаём размер вытянутых данных
		size = buffer->size();
		// Поднимаем признак выдачи буфера
		(* handed) = true;
		// Возвращаем положительный результат - вытягивание продолжается
		return true;
	});
}
/**
 * @brief Метод отправки данных в поток приложения соединения QUIC
 *
 * @param sid    идентификатор потока приложения
 * @param buffer буфер данных для отправки
 * @param size   размер данных для отправки
 * @param fin    флаг завершения потока
 * @return       количество байт данных, поставленных в очередь отправки
 *
 */
size_t awh::Client::send(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
	/**
	 * Определяем протокол транспорта клиента: отправка адресуется общим методом,
	 * а адресация потока зависит от протокола
	 */
	switch(static_cast <uint8_t> (this->_params.protocol)){
		// Для транспорта QUIC отправляем данные в указанный поток соединения
		case static_cast <uint8_t> (event::protocol_t::QUIC):
			// Возвращаем число поставленных в очередь данных (частичный приём)
			return this->_unit->quic.send(sid, string_view(reinterpret_cast <const char *> (buffer), size), fin);
		/**
		 * Отправка потоком SCTP SOCK_SEQPACKET собирается лишь на системах с нативным SCTP
		 */
		#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
			// Для транспорта SCTP SOCK_SEQPACKET отправляем данные в указанный поток ассоциации
			case static_cast <uint8_t> (event::protocol_t::SCTP): {
				// Если тип сокета SEQPACKET — транспорт мультиплексирует потоки
				if(this->_params.type == event::type_t::SEQPACKET){
					// Если объект транспортного уровня безопасности установлен — шифруем полезную нагрузку
					if(this->_id.ctl > 0){
						// Сохраняем номер потока отправляемого сообщения на время шифрования TLS
						this->_sctp.tx = sid;
						// Шифруем полезную нагрузку сообщения слоем записей TLS (номер потока уходит в заголовке SCTP)
						tls::coder::io::encrypt(this->_id.ctl, buffer, size);
						// Возвращаем размер данных, принятых к отправке
						return size;
					}
					// Метаданные отправляемого сообщения SCTP
					net::sctp::minfo_t info;
					// Устанавливаем номер потока приложения отправляемого сообщения
					info.num = static_cast <uint16_t> (sid);
					// Отправляем сообщение указанным потоком SCTP с признаком завершения
					return this->_unit->client.send(this->_id.eid, buffer, size, info, fin);
				}
			} break;
		#endif
	}
	/**
	 * Для транспортов без мультиплексирования идентификатор потока не используется,
	 * данные уходят единственным потоком соединения через общий метод отправки.
	 * Флаг завершения потока запоминается: по факту записи данных в сокет
	 * соединение будет завершено (клиент потокового транспорта всегда единственный)
	 */
	if(fin)
		// Запоминаем завершение отправки данных потоковым транспортом
		this->_fin = true;
	// Выполняем отправку данных единственным потоком соединения
	return this->send(buffer, size);
}
/**
 * @brief Метод объединения данных между клиентом и другим событием
 *
 * @param eid    идентификатор события
 * @param direct направление объединения данных (клиент -> событие, событие -> клиент)
 * @return       результат выполнения объединения
 *
 */
bool awh::Client::splice(const event::id_t eid, const event::direct_t direct) noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0){
		/**
		 * Обрабатываем направление объединения данных. Для транспорта QUIC объединение
		 * ведётся на уровне сессии выделенным юнитом: собранные данные соединения
		 * перенаправляются в событие-приёмник, а входящие байты отправляются туннельным
		 * потоком с шифрованием на уровне соединения
		 */
		switch(static_cast <uint8_t> (direct)){
			// Если направление объединения данных от клиента к событию
			case static_cast <uint8_t> (event::direct_t::FORWARD):
				// Выполняем объединение данных между клиентом и другим событием на активном юните транспорта
				return (
					this->_params.protocol == event::protocol_t::QUIC ?
					this->_unit->quic.splice(this->_id.eid, eid) :
					this->_unit->client.splice(this->_id.eid, eid)
				);
			// Если направление объединения данных от события к клиенту
			case static_cast <uint8_t> (event::direct_t::REVERSE):
				// Выполняем объединение данных между другим событием и клиентом на активном юните транспорта
				return (
					this->_params.protocol == event::protocol_t::QUIC ?
					this->_unit->quic.splice(eid, this->_id.eid) :
					this->_unit->client.splice(eid, this->_id.eid)
				);
		}
	// Если идентификатор клиента не установлен
	} else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {eid, static_cast <uint16_t> (direct)}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения опций клиента
 *
 * @return опции клиента
 *
 */
uint16_t awh::Client::getOptions() const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Извлекаем опции клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.getOptions(this->_id.eid) :
			this->_unit->client.getOptions(this->_id.eid)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод установки опций клиента
 *
 * @param options опции клиента для установки
 * @return        результат выполнения установки
 *
 */
bool awh::Client::setOptions(const uint16_t options) noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Устанавливаем опции клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.setOptions(this->_id.eid, options) :
			this->_unit->client.setOptions(this->_id.eid, options)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {options}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод установки опции клиента
 *
 * @param option опция клиента для установки
 * @param mode   режим установки опции клиента
 * @return       результат выполнения установки
 *
 */
bool awh::Client::setOption(const uint16_t option, const bool mode) noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Устанавливаем опцию клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.setOption(this->_id.eid, option, mode) :
			this->_unit->client.setOption(this->_id.eid, option, mode)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {option, mode}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения метаданных последнего принятого дейтаграммного пакета
 *
 * @return метаданные последнего принятого дейтаграммного пакета
 *
 */
awh::net::dgram_info_t awh::Client::getTrafficInfo() const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Получаем метаданные последнего принятого дейтаграммного пакета
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.getTrafficInfo(this->_id.eid) :
			this->_unit->client.getTrafficInfo(this->_id.eid)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return net::dgram_info_t();
}
/**
 * @brief Метод получения количества хопов последнего принятого пакета
 *
 * @return количество хопов последнего принятого пакета
 *
 */
uint8_t awh::Client::getCountHops() const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Получаем количество хопов последнего принятого пакета
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.getCountHops(this->_id.eid) :
			this->_unit->client.getCountHops(this->_id.eid)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод установки количества хопов последнего принятого пакета
 *
 * @param hops количество хопов последнего принятого пакета
 * @return     результат выполнения установки
 *
 */
bool awh::Client::setCountHops(const uint8_t hops) noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Устанавливаем количество хопов последнего принятого пакета
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.setCountHops(this->_id.eid, hops) :
			this->_unit->client.setCountHops(this->_id.eid, hops)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {static_cast <uint16_t> (hops)}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения максимального количества хопов, через которые может пройти пакет
 *
 * @return максимальное количество хопов
 *
 */
awh::event::hops_t awh::Client::getHops() const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Получаем максимальное количество хопов
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.getHops(this->_id.eid) :
			this->_unit->client.getHops(this->_id.eid)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return event::hops_t::LOOPBACK;
}
/**
 * @brief Метод установки максимального количества хопов, через которые может пройти пакет
 *
 * @param hops максимальное количество хопов
 * @return     результат работы функции
 *
 */
bool awh::Client::setHops(const event::hops_t hops) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0)
			// Устанавливаем максимальное количество хопов
			return (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.setHops(this->_id.eid, hops) :
				this->_unit->client.setHops(this->_id.eid, hops)
			);
		// Если идентификатор клиента не установлен
		else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {static_cast <uint16_t> (hops)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения сетевого интерфейса клиента
 *
 * @return сетевой интерфейс клиента
 *
 */
string awh::Client::getIface() const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Извлекаем сетевой интерфейс клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.getIface(this->_id.eid) :
			this->_unit->client.getIface(this->_id.eid)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return "";
}
/**
 * @brief Метод установки сетевого интерфейса клиента
 *
 * @param name имя сетевого интерфейса для установки
 * @return     результат выполнения установки
 *
 */
bool awh::Client::setIface(string_view name) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0)
			// Устанавливаем сетевой интерфейс клиента
			return (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.setIface(this->_id.eid, name) :
				this->_unit->client.setIface(this->_id.eid, name)
			);
		// Если идентификатор клиента не установлен
		else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {name}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения внутреннего порта события
 *
 * @return внутренний порт события
 *
 */
uint16_t awh::Client::getSourcePort() const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Извлекаем внутренний порт события для клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.getSourcePort(this->_id.eid) :
			this->_unit->client.getSourcePort(this->_id.eid)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод установки внутреннего порта события
 *
 * @param port внутренний порт события
 * @return     результат выполнения установки
 *
 */
bool awh::Client::setSourcePort(const uint16_t port) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0)
			// Устанавливаем внутренний порт события для клиента
			return (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.setSourcePort(this->_id.eid, port) :
				this->_unit->client.setSourcePort(this->_id.eid, port)
			);
		// Если идентификатор клиента не установлен
		else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {port}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения порта удаленного сервера
 *
 * @return порт удаленного сервера
 *
 */
uint16_t awh::Client::getTargetPort() const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Извлекаем порт удаленного сервера для клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.getTargetPort(this->_id.eid) :
			this->_unit->client.getTargetPort(this->_id.eid)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод установки порта удаленного сервера
 *
 * @param port порт удаленного сервера для установки
 * @return     результат выполнения установки
 *
 */
bool awh::Client::setTargetPort(const uint16_t port) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0)
			// Устанавливаем порт удаленного сервера для клиента
			return (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.setTargetPort(this->_id.eid, port) :
				this->_unit->client.setTargetPort(this->_id.eid, port)
			);
		// Если идентификатор клиента не установлен
		else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {port}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения адреса хоста целевой машины
 *
 * @return адрес хоста целевой машины
 *
 */
string awh::Client::getTarget() const noexcept {
	// Если сохранённый адрес хоста целевой машины для клиента не пустой
	if(!this->_host.empty())
		// Возвращаем сохранённый адрес хоста целевой машины для клиента
		return this->_host;
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Выводим адрес назначения клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.getTarget(this->_id.eid) :
			this->_unit->client.getTarget(this->_id.eid)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return "";
}
/**
 * @brief Метод установки адреса хоста целевой машины
 *
 * @param target адрес хоста целевой машины
 * @return       результат выполнения установки
 *
 */
bool awh::Client::setTarget(string_view target) noexcept {
	// Переменная результата
	bool result = false;
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active()){
		/**
		 * Определяем тип полученного IP-адреса
		 */
		switch(static_cast <uint8_t> (this->_unit->addr.host(target))){
			// Для типа Unix Domain Socket
			case static_cast <uint8_t> (net_addr_t::type_t::FS):
			// Для типа IPv4
			case static_cast <uint8_t> (net_addr_t::type_t::IPV4):
			// Для типа IPv6
			case static_cast <uint8_t> (net_addr_t::type_t::IPV6): {
				// Если идентификатор клиента установлен
				if(this->_id.eid > 0){
					// Устанавливаем адрес хоста целевой машины для клиента
					result = (
						(this->_params.protocol == event::protocol_t::QUIC) ?
						this->_unit->quic.setTarget(this->_id.eid, target) :
						this->_unit->client.setTarget(this->_id.eid, target)
					);
					// Если адрес установлен успешно, сохраняем его
					if(result)
						// Сохраняем адрес хоста целевой машины для клиента
						this->_host = (
							(this->_params.protocol == event::protocol_t::QUIC) ?
							this->_unit->quic.getTarget(this->_id.eid) :
							this->_unit->client.getTarget(this->_id.eid)
						);
				// Если идентификатор клиента не установлен
				} else {
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Client is not initialized", __PRETTY_FUNCTION__, {target}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Client is not initialized", log::flag_t::WARNING);
					#endif
				}
			} break;
			// Для остальных типов адресов
			default: {
				// Если адрес не является IP-адресом, устанавливаем его как есть
				if((result = !target.empty()))
					// Устанавливаем адрес хоста целевой машины для клиента
					this->_host = target;
			}
		}
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод установки адреса хоста целевой машины
 *
 * @param target адрес хоста целевой машины
 * @return       результат выполнения установки
 *
 */
bool awh::Client::setTarget(const net::addr_t * target) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0){
			// Устанавливаем адрес хоста целевой машины для клиента
			const bool result = (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.setTarget(this->_id.eid, target) :
				this->_unit->client.setTarget(this->_id.eid, target)
			);
			// Если адрес установлен успешно, сохраняем его
			if(result)
				// Сохраняем адрес хоста целевой машины для клиента
				this->_host = (
					(this->_params.protocol == event::protocol_t::QUIC) ?
					this->_unit->quic.getTarget(this->_id.eid) :
					this->_unit->client.getTarget(this->_id.eid)
				);
			// Возвращаем результат установки адреса хоста целевой машины для клиента
			return result;
		// Если идентификатор клиента не установлен
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения адреса хоста целевой машины
 *
 * @param target объект для извлечения адреса хоста целевой машины
 * @return       результат выполнения извлечения адреса хоста целевой машины
 *
 */
bool awh::Client::getTarget(unique_ptr <net::addr_t> & target) const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Извлекаем адрес хоста целевой машины для клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.getTarget(this->_id.eid, target) :
			this->_unit->client.getTarget(this->_id.eid, target)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод смены цели активного клиента с переподключением
 *
 * @param target адрес хоста новой целевой машины
 * @param port   порт нового удалённого узла
 * @return       результат выполнения переподключения
 *
 */
bool awh::Client::retarget(string_view target, const uint16_t port) noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0){
		// Меняем цель активного клиента и переподключаем его к новой цели
		const bool result = (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.retarget(this->_id.eid, target, port) :
			this->_unit->client.retarget(this->_id.eid, target, port)
		);
		// Если переподключение удалось, сохраняем новый адрес хоста
		if(result)
			// Сохраняем адрес хоста целевой машины для клиента
			this->_host = (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.getTarget(this->_id.eid) :
				this->_unit->client.getTarget(this->_id.eid)
			);
		// Возвращаем результат переподключения
		return result;
	// Если идентификатор клиента не установлен
	} else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {target, port}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения адреса клиента
 *
 * @param address тип адреса клиента
 * @return        значение адреса клиента
 *
 */
string awh::Client::getAddress(const event::address_t address) const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Извлекаем адрес клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.getAddress(this->_id.eid, address) :
			this->_unit->client.getAddress(this->_id.eid, address)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {static_cast <uint16_t> (address)}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return "";
}
/**
 * @brief Метод установки адреса клиента
 *
 * @param address тип адреса клиента
 * @param value   значение адреса клиента
 * @return        результат выполнения установки
 *
 */
bool awh::Client::setAddress(const event::address_t address, string_view value) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0)
			// Устанавливаем адрес клиента
			return (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.setAddress(this->_id.eid, address, value) :
				this->_unit->client.setAddress(this->_id.eid, address, value)
			);
		// Если идентификатор клиента не установлен
		else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {static_cast <uint16_t> (address), value}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод установки адреса клиента
 *
 * @param address тип адреса клиента
 * @param value   значение адреса клиента
 * @return        результат выполнения установки
 *
 */
bool awh::Client::setAddress(const event::address_t address, const net::addr_t * value) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0)
			// Устанавливаем адрес клиента
			return (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.setAddress(this->_id.eid, address, value) :
				this->_unit->client.setAddress(this->_id.eid, address, value)
			);
		// Если идентификатор клиента не установлен
		else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {static_cast <uint16_t> (address)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения адреса клиента
 *
 * @param address тип адреса клиента
 * @param value   объект для извлечения адреса клиента
 * @return        результат выполнения извлечения адреса клиента
 *
 */
bool awh::Client::getAddress(const event::address_t address, unique_ptr <net::addr_t> & value) const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Извлекаем адрес клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.getAddress(this->_id.eid, address, value) :
			this->_unit->client.getAddress(this->_id.eid, address, value)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {static_cast <uint16_t> (address)}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения режима трансляции пакетов клиента
 *
 * @return режим трансляции пакетов (unicast, multicast, broadcast)
 *
 */
awh::event::delivery_mode_t awh::Client::getDelivery() const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Извлекаем режим трансляции пакетов клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.getDelivery(this->_id.eid) :
			this->_unit->client.getDelivery(this->_id.eid)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return event::delivery_mode_t::NONE;
}
/**
 * @brief Метод установки режима трансляции пакетов клиента
 *
 * @param delivery режим трансляции пакетов (unicast, multicast, broadcast)
 * @return         результат выполнения установки
 *
 */
bool awh::Client::setDelivery(const event::delivery_mode_t delivery) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0)
			// Устанавливаем режим трансляции пакетов клиента
			return (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.setDelivery(this->_id.eid, delivery) :
				this->_unit->client.setDelivery(this->_id.eid, delivery)
			);
		// Если идентификатор клиента не установлен
		else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {static_cast <uint16_t> (delivery)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения размера буфера клиента
 *
 * @param action тип действия клиента
 * @return       размер буфера клиента
 *
 */
size_t awh::Client::getBufferSize(const event::action_t action) const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Извлекаем размер буфера клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.getBufferSize(this->_id.eid, action) :
			this->_unit->client.getBufferSize(this->_id.eid, action)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {static_cast <uint16_t> (action)}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод установки размера буфера клиента
 *
 * @param action тип действия клиента
 * @param size   размер буфера клиента
 * @return       результат выполнения установки
 *
 */
bool awh::Client::setBufferSize(const event::action_t action, const size_t size) noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Устанавливаем размер буфера клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.setBufferSize(this->_id.eid, action, size) :
			this->_unit->client.setBufferSize(this->_id.eid, action, size)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {static_cast <uint16_t> (action), size}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения времени жизни DNS запроса
 *
 * @return время жизни DNS запроса в миллисекундах
 *
 */
uint32_t awh::Client::getAliveDNS() const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Возвращаем время жизни DNS запроса для клиента
		return this->_dns.alive.load(std::memory_order_acquire);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод установки времени жизни DNS запроса
 *
 * @param alive время жизни DNS запроса в миллисекундах
 *
 */
void awh::Client::setAliveDNS(const uint32_t alive) noexcept {
	// Устанавливаем время жизни DNS запроса для клиента
	this->_dns.alive.store(alive, std::memory_order_release);
}
/**
 * @brief Метод получения режима использования таймаута на чтение события
 *
 * @return режим использования таймаута на чтение события
 *
 */
awh::event::usage_t awh::Client::getUsageReadTimeout() const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Извлекаем режим использования таймаута на чтение события
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.getUsageReadTimeout(this->_id.eid) :
			this->_unit->client.getUsageReadTimeout(this->_id.eid)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return event::usage_t::NONE;
}
/**
 * @brief Метод установки режима использования таймаута на чтение события
 *
 * @param usage режим использования таймаута на чтение события (reusable или disposable)
 *
 */
void awh::Client::setUsageReadTimeout(const event::usage_t usage) noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Устанавливаем режим использования таймаута на чтение события
		(
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.setUsageReadTimeout(this->_id.eid, usage) :
			this->_unit->client.setUsageReadTimeout(this->_id.eid, usage)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {static_cast <uint16_t> (usage)}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
}
/**
 * @brief Метод получения таймаута клиента
 *
 * @param action тип действия клиента
 * @return       значение таймаута в миллисекундах
 *
 */
uint32_t awh::Client::getTimeout(const event::action_t action) const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Извлекаем таймаут клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.getTimeout(this->_id.eid, action) :
			this->_unit->client.getTimeout(this->_id.eid, action)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {static_cast <uint16_t> (action)}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод установки таймаута клиента
 *
 * @param action  тип действия клиента
 * @param timeout значение таймаута в миллисекундах
 *
 */
void awh::Client::setTimeout(const event::action_t action, const uint32_t timeout) noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Устанавливаем таймаут клиента
		(
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.setTimeout(this->_id.eid, action, timeout) :
			this->_unit->client.setTimeout(this->_id.eid, action, timeout)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {static_cast <uint16_t> (action), timeout}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
}
/**
 * @brief Метод установки пропускной способности клиента
 *
 * @param limiting  режим ограничения пропускной способности клиента (egress или ingress)
 * @param bandwidth пропускная способность клиента для установки (например, "65536bps", "1280kbps", "100Mbps", "1Gbps", "10Gbps" или "auto")
 * @return          результат выполнения установки
 *
 */
bool awh::Client::bandwidth(const event::limiting_t limiting, string_view bandwidth) noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Устанавливаем пропускную способность клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.bandwidth(this->_id.eid, limiting, bandwidth) :
			this->_unit->client.bandwidth(this->_id.eid, limiting, bandwidth)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {static_cast <uint16_t> (limiting), bandwidth}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод установки параметров keep-alive для клиента
 *
 * @param cnt   количество пакетов keep-alive
 * @param idle  время простоя перед отправкой первого пакета keep-alive в секундах
 * @param intvl интервал между пакетами keep-alive в секундах
 * @return      результат выполнения установки
 *
 */
bool awh::Client::keepAlive(const int32_t cnt, const int32_t idle, const int32_t intvl) noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Устанавливаем параметры keep-alive для клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.keepAlive(this->_id.eid, cnt, idle, intvl) :
			this->_unit->client.keepAlive(this->_id.eid, cnt, idle, intvl)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {cnt, idle, intvl}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения значения поля Differentiated Services Code Point (DSCP) в заголовке IP-пакета
 *
 * @return значение DSCP
 *
 */
awh::event::dscp_t awh::Client::getDifferentiatedServicesCodePoint() const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Получаем значение DSCP для клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.getDifferentiatedServicesCodePoint(this->_id.eid) :
			this->_unit->client.getDifferentiatedServicesCodePoint(this->_id.eid)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return event::dscp_t::CS0;
}
/**
 * @brief Метод установки значения поля Differentiated Services Code Point (DSCP) в заголовке IP-пакета
 *
 * @param dscp значение DSCP
 * @return     результат работы функции
 *
 */
bool awh::Client::setDifferentiatedServicesCodePoint(const event::dscp_t dscp) const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Устанавливаем значение DSCP для клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.setDifferentiatedServicesCodePoint(this->_id.eid, dscp) :
			this->_unit->client.setDifferentiatedServicesCodePoint(this->_id.eid, dscp)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {static_cast <uint16_t> (dscp)}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения режима обнаружения максимального размера пакета (MTU)
 *
 * @return режим обнаружения максимального размера пакета (MTU)
 *
 */
awh::event::mtu_discover_t awh::Client::getMaximumTransmissionUnitDiscover() const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Получаем режим обнаружения максимального размера пакета (MTU) для клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.getMaximumTransmissionUnitDiscover(this->_id.eid) :
			this->_unit->client.getMaximumTransmissionUnitDiscover(this->_id.eid)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return event::mtu_discover_t::NONE;
}
/**
 * @brief Метод установки обнаружения максимального размера пакета (MTU)
 *
 * @param mode режим обнаружения максимального размера пакета (MTU)
 * @return     результат работы функции
 *
 */
bool awh::Client::setMaximumTransmissionUnitDiscover(const event::mtu_discover_t mode) const noexcept {
	// Если идентификатор клиента установлен
	if(this->_id.eid > 0)
		// Устанавливаем режим обнаружения максимального размера пакета (MTU) для клиента
		return (
			(this->_params.protocol == event::protocol_t::QUIC) ?
			this->_unit->quic.setMaximumTransmissionUnitDiscover(this->_id.eid, mode) :
			this->_unit->client.setMaximumTransmissionUnitDiscover(this->_id.eid, mode)
		);
	// Если идентификатор клиента не установлен
	else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client is not initialized", __PRETTY_FUNCTION__, {static_cast <uint16_t> (mode)}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client is not initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод активации/деактивации мультикаст группы
 *
 * @param mode   режим активации/деактивации
 * @param group  мультикаст-группа для активации/деактивации
 * @param source адрес сетевого интерфейса с которого выполняется подписка
 * @param port   порт мультикаст-группы с которого выполняется подписка
 * @return       результат выполнения установки
 *
 */
bool awh::Client::membership(const event::mode_t mode, string_view group, string_view source, const uint16_t port) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0)
			// Устанавливаем активацию/деактивацию мультикаст группы для клиента
			return (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.membership(this->_id.eid, mode, group, source, port) :
				this->_unit->client.membership(this->_id.eid, mode, group, source, port)
			);
		// Если идентификатор клиента не установлен
		else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {static_cast <uint16_t> (mode), group, source, port}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод активации/деактивации мультикаст группы
 *
 * @param mode   режим активации/деактивации
 * @param group  мультикаст-группа для активации/деактивации
 * @param source адрес сетевого интерфейса с которого выполняется подписка
 * @param port   порт мультикаст-группы с которого выполняется подписка
 * @return       результат выполнения установки
 *
 */
bool awh::Client::membership(const event::mode_t mode, const net::addr_t * group, const net::addr_t * source, const uint16_t port) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active()){
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0)
			// Устанавливаем активацию/деактивацию мультикаст группы для клиента
			return (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.membership(this->_id.eid, mode, group, source, port) :
				this->_unit->client.membership(this->_id.eid, mode, group, source, port)
			);
		// Если идентификатор клиента не установлен
		else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Client is not initialized", __PRETTY_FUNCTION__, {static_cast <uint16_t> (mode), group, source, port}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Client is not initialized", log::flag_t::WARNING);
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод инициализации клиента
 *
 * @param family   семейство адресов
 * @param type     тип события
 * @param protocol протокол события
 * @return         идентификатор созданного клиента
 *
 */
awh::event::id_t awh::Client::init(const event::family_t family, const event::type_t type, const event::protocol_t protocol) noexcept {
	// Если идентификатор клиента не установлен
	if(this->_id.eid == 0){
		// Если DNS-резолвер установлен
		if(this->_dns.client != nullptr)
			// Выдаём новый идентификатор DNS-резолвера для клиента
			this->_dns.id = this->_dns.client->issue();
		/**
		 * @brief Запоминаем протокол транспорта клиента
		 *
		 * @details Если запрошен транспорт QUIC: рукопожатие TLS 1.3 ведёт само соединение,
		 *          поэтому шаблон контекста безопасности переносится в юнит клиента, а слой
		 *          записей TLS-over-stream в дальнейшем обходится (RFC 9001).
		 *
		 */
		this->_params.protocol = protocol;
		// Сбрасываем идентификатор потока по умолчанию
		this->_params.stream = proto::quic::connection_t::INVALID_STREAM;
		// Запоминаем тип сокета транспорта клиента (для QUIC соединение работает поверх дейтаграммного сокета)
		this->_params.type = ((protocol == event::protocol_t::QUIC) ? event::type_t::DATAGRAM : type);
		/**
		 * Для транспорта QUIC событие создаётся на выделенном юните клиента QUIC:
		 * ему же переносится шаблон контекста безопасности, а слой записей
		 * TLS-over-stream в дальнейшем обходится (RFC 9001). Остальные транспорты
		 * создают событие на общем юните клиента
		 */
		if(protocol == event::protocol_t::QUIC){
			// Если шаблон контекста безопасности установлен
			if(this->_id.ctl > 0)
				// Передаём шаблон контекста безопасности соединениям выделенного юнита клиента QUIC
				this->_unit->quic.context(this->_id.ctl);
			// Инициализируем новое событие клиента на выделенном юните клиента QUIC
			this->_id.eid = this->_unit->quic.issue(family, type, protocol);
		// Инициализируем новое событие клиента на общем юните клиента
		} else {
			// Инициализируем новое событие клиента на общем юните клиента
			this->_id.eid = this->_unit->client.issue(family, type, protocol);
			/**
			 * Если установлен транспортный уровень безопасности - назначаем источник
			 * шифротекста: движок забирает записи TLS ровно тогда, когда готов их
			 * отправить, поэтому при переполнении очереди они не теряются
			 */
			if(this->_id.ctl > 0)
				// Устанавливаем функцию выдачи шифротекста TLS сетевому движку
				this->_unit->client.source(this->_id.eid, std::bind(&client_t::source, this, _1, _2, _3));
		}
	// Если идентификатор клиента не установлен
	} else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("This client has already been initialized", __PRETTY_FUNCTION__, {
				static_cast <uint16_t> (family),
				static_cast <uint16_t> (type),
				static_cast <uint16_t> (protocol)
			}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("This client has already been initialized", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем значение по умолчанию
	return this->_id.eid;
}
/**
 * @brief Конструктор структуры для управления состоянием ICMP-клиента
 *
 */
awh::Client::Client() noexcept :
 _fin(false), _offset(0), _host{""}, _residue{""}, _unit(nullptr) {
	// Создаём объект юнита клиента
	this->_unit = make_unique <unit_t> ();
	// Устанавливаем функцию обратного вызова на событие изменения статуса клиента
	this->_unit->client.on <void (const event::status_t)> ("status", &client_t::status, this, 0, _1);
	// Устанавливаем функцию обратного вызова на событие записи данных
	this->_unit->client.on <void (const event::id_t, const size_t)> ("write", &client_t::write, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие изменения состояния клиента
	this->_unit->client.on <void (const event::id_t, const event::status_t)> ("state", &client_t::state, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие обработки действий клиента
	this->_unit->client.on <void (const event::id_t, const event::action_t)> ("action", &client_t::action, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие информационных метаданных о дейтаграммном пакете
	this->_unit->client.on <void (const event::id_t, const net::dgram_info_t &)> ("traffic", &client_t::traffic, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие получения данных клиентом
	this->_unit->client.on <void (const event::id_t, const uint8_t *, const size_t)> ("read", &client_t::read, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие ошибок клиента
	this->_unit->client.on <void (const event::id_t, const event::error_t, const string &)> ("error", &client_t::error, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие истечения таймаута клиента
	this->_unit->client.on <bool (const event::id_t, const event::action_t, const uint32_t)> ("timeout", &client_t::timeout, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие доступности/недоступности очереди исходящих данных клиента
	this->_unit->client.on <void (const event::id_t, const event::status_t, const size_t)> ("available", &client_t::available, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие неотправленных данных клиента
	this->_unit->client.on <void (const event::id_t, const event::send_error_t, const uint8_t *, const size_t)> ("spool", &client_t::spool, this, _1, _2, _3, _4);
	// Устанавливаем функцию обратного вызова на событие подключения клиента к удалённому серверу
	this->_unit->client.on <void (const event::id_t, const bool)> ("connect", static_cast <void (client_t::*)(const event::id_t, const bool)> (&client_t::connect), this, _1, _2);
	/**
	 * Приём сообщений SCTP SOCK_SEQPACKET с метаданными собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Подписываемся на приём сообщений SCTP SOCK_SEQPACKET с метаданными потока (производные фасады перерегистрируют отклик позже)
		this->_unit->client.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> ("message", static_cast <void (client_t::*)(const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> (&client_t::message), this, _1, _2, _3, _4);
	#endif
	/**
	 * @brief Устанавливаем функцию обратного вызова на событие готовности к отправке ранних данных QUIC
	 *
	 * @details Функции обратного вызова выделенного юнита клиента QUIC: юнит QUIC работает
	 *          собственной событийной моделью (соединение поверх одного UDP-сокета), поэтому
	 *          его колбэки подписываются отдельно от общего юнита клиента.
	 *
	 */
	this->_unit->quic.on <void (const event::id_t)> ("early", &client_t::earlyData, this, _1);
	// Устанавливаем функцию обратного вызова на событие изменения статуса выделенного юнита клиента QUIC
	this->_unit->quic.on <void (const event::status_t)> ("status", &client_t::status, this, 0, _1);
	// Устанавливаем функцию обратного вызова на освобождение буфера отправки потока
	this->_unit->quic.on <void (const event::id_t, const uint64_t)> ("writable", &client_t::writable, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие завершения соединения QUIC
	this->_unit->quic.on <void (const event::id_t, const proto::quic::error_t)> ("close", &client_t::closed, this, _1, _2);
	// Устанавливаем функцию обратного вызова на аварийное завершение потока удалённым эндпоинтом
	this->_unit->quic.on <void (const event::id_t, const uint64_t, const uint64_t)> ("abort", &client_t::abort, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие собранных данных потока соединения QUIC
	this->_unit->quic.on <void (const event::id_t, const uint64_t, const string &, const bool)> ("read", &client_t::stream, this, _1, _2, _3, _4);
	// Устанавливаем функцию обратного вызова на событие установленного соединения QUIC (транслируется как подключение)
	this->_unit->quic.on <void (const event::id_t)> ("open", static_cast <void (client_t::*)(const event::id_t, const bool)> (&client_t::connect), this, _1, true);
	// Устанавливаем функцию обратного вызова на событие принятой датаграммы приложения QUIC
	this->_unit->quic.on <void (const event::id_t, const string &)> ("datagram", static_cast <void (client_t::*)(const event::id_t, const string &)> (&client_t::message), this, _1, _2);
}
/**
 * @brief Конструктор класса клиента с заданными параметрами
 *
 * @param dns объект DNS-резолвера
 *
 */
awh::Client::Client(unit::dns_t * dns) noexcept :
 _fin(false), _offset(0), _host{""}, _residue{""}, _unit(nullptr) {
	// Создаём объект юнита клиента
	this->_unit = make_unique <unit_t> ();
	// Устанавливаем функцию обратного вызова на событие изменения статуса клиента
	this->_unit->client.on <void (const event::status_t)> ("status", &client_t::status, this, 0, _1);
	// Устанавливаем функцию обратного вызова на событие записи данных
	this->_unit->client.on <void (const event::id_t, const size_t)> ("write", &client_t::write, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие изменения состояния клиента
	this->_unit->client.on <void (const event::id_t, const event::status_t)> ("state", &client_t::state, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие обработки действий клиента
	this->_unit->client.on <void (const event::id_t, const event::action_t)> ("action", &client_t::action, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие информационных метаданных о дейтаграммном пакете
	this->_unit->client.on <void (const event::id_t, const net::dgram_info_t &)> ("traffic", &client_t::traffic, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие получения данных клиентом
	this->_unit->client.on <void (const event::id_t, const uint8_t *, const size_t)> ("read", &client_t::read, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие ошибок клиента
	this->_unit->client.on <void (const event::id_t, const event::error_t, const string &)> ("error", &client_t::error, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие истечения таймаута клиента
	this->_unit->client.on <bool (const event::id_t, const event::action_t, const uint32_t)> ("timeout", &client_t::timeout, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие доступности/недоступности очереди исходящих данных клиента
	this->_unit->client.on <void (const event::id_t, const event::status_t, const size_t)> ("available", &client_t::available, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие неотправленных данных клиента
	this->_unit->client.on <void (const event::id_t, const event::send_error_t, const uint8_t *, const size_t)> ("spool", &client_t::spool, this, _1, _2, _3, _4);
	// Устанавливаем функцию обратного вызова на событие подключения клиента к удалённому серверу
	this->_unit->client.on <void (const event::id_t, const bool)> ("connect", static_cast <void (client_t::*)(const event::id_t, const bool)> (&client_t::connect), this, _1, _2);
	/**
	 * Приём сообщений SCTP SOCK_SEQPACKET с метаданными собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Подписываемся на приём сообщений SCTP SOCK_SEQPACKET с метаданными потока (производные фасады перерегистрируют отклик позже)
		this->_unit->client.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> ("message", static_cast <void (client_t::*)(const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> (&client_t::message), this, _1, _2, _3, _4);
	#endif
	/**
	 * @brief Устанавливаем функцию обратного вызова на событие готовности к отправке ранних данных QUIC
	 *
	 * @details Функции обратного вызова выделенного юнита клиента QUIC: юнит QUIC работает
	 *          собственной событийной моделью (соединение поверх одного UDP-сокета), поэтому
	 *          его колбэки подписываются отдельно от общего юнита клиента.
	 *
	 */
	this->_unit->quic.on <void (const event::id_t)> ("early", &client_t::earlyData, this, _1);
	// Устанавливаем функцию обратного вызова на событие изменения статуса выделенного юнита клиента QUIC
	this->_unit->quic.on <void (const event::status_t)> ("status", &client_t::status, this, 0, _1);
	// Устанавливаем функцию обратного вызова на освобождение буфера отправки потока
	this->_unit->quic.on <void (const event::id_t, const uint64_t)> ("writable", &client_t::writable, this, _1, _2);
	// Устанавливаем функцию обратного вызова на аварийное завершение потока удалённым эндпоинтом
	this->_unit->quic.on <void (const event::id_t, const uint64_t, const uint64_t)> ("abort", &client_t::abort, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие завершения соединения QUIC
	this->_unit->quic.on <void (const event::id_t, const proto::quic::error_t)> ("close", &client_t::closed, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие собранных данных потока соединения QUIC
	this->_unit->quic.on <void (const event::id_t, const uint64_t, const string &, const bool)> ("read", &client_t::stream, this, _1, _2, _3, _4);
	// Устанавливаем функцию обратного вызова на событие установленного соединения QUIC (транслируется как подключение)
	this->_unit->quic.on <void (const event::id_t)> ("open", static_cast <void (client_t::*)(const event::id_t, const bool)> (&client_t::connect), this, _1, true);
	// Устанавливаем функцию обратного вызова на событие принятой датаграммы приложения QUIC
	this->_unit->quic.on <void (const event::id_t, const string &)> ("datagram", static_cast <void (client_t::*)(const event::id_t, const string &)> (&client_t::message), this, _1, _2);
	// Устанавливаем переданный объект DNS-резолвера для клиента
	this->_dns.client = dns;
	// Если объект DNS-резолвера установлен
	if(this->_dns.client != nullptr){
		// Устанавливаем функции обратного вызова для обработки событий статуса DNS-резолвера
		this->_dns.client->on <void (const event::status_t)> ("status", &client_t::status, this, 1, _1);
		// Устанавливаем функции обратного вызова для обработки событий ошибок DNS-резолвера
		this->_dns.client->on <void (const event::id_t, const event::error_t, const string &)> ("error", &client_t::error, this, _1, _2, _3);
		// Устанавливаем функции обратного вызова для обработки попыток подключения клиента к удалённому серверу
		this->_dns.client->on <void (const unit::dns_t::id_t, const string &, const uint8_t)> ("attempts", &client_t::attempts, this, _1, _2, _3);
		// Устанавливаем функции обратного вызова для обработки событий неотправленных данных DNS-резолвера
		this->_dns.client->on <void (const unit::dns_t::id_t, const unit::dns_t::record_t, const string &)>  ("failure", &client_t::failure, this, _1, _2, _3);
		// Устанавливаем функции обратного вызова для обработки резолвинга доменного имени в сетевой адрес
		this->_dns.client->on <void (const unit::dns_t::id_t, const event::family_t, const string &, const net::addr_t *)> ("address", &client_t::resolve, this, _1, _2, _3, _4);
	// Если объект DNS-резолвера не установлен
	} else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("DNS resolver object is not set", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("DNS resolver object is not set", log::flag_t::CRITICAL);
		#endif
		// Выходим из приложения
		::_exit(EXIT_FAILURE);
	}
}
/**
 * @brief Конструктор класса клиента с заданными параметрами
 *
 * @param ctl идентификатор контекста безопасности
 *
 */
awh::Client::Client(const tls::coder::id_t ctl) noexcept :
 _fin(false), _offset(0), _host{""}, _residue{""}, _unit(nullptr) {
	/**
	 * Устанавливаем идентификатор контекста безопасности и подписываемся
	 * на события транспортного уровня: до запуска клиента менять их некому,
	 * поэтому проверок рабочего состояния здесь не требуется
	 */
	if(ctl > 0){
		// Устанавливаем идентификатор контекста безопасности
		this->_id.ctl = ctl;
		// Устанавливаем функцию обратного вызова на событие состояния TLS
		tls::coder::io::on(this->_id.ctl, std::bind(&client_t::stateTLS, this, _1, _2));
		// Устанавливаем функцию обратного вызова на событие ошибок TLS
		tls::coder::io::on(this->_id.ctl, std::bind(&client_t::errorTLS, this, _1, _2, _3));
		// Устанавливаем функцию обратного вызова на событие шифрования/дешифрования данных TLS
		tls::coder::io::on(this->_id.ctl, std::bind(&client_t::processTLS, this, _1, _2, _3, _4));
	}
	// Создаём объект юнита клиента
	this->_unit = make_unique <unit_t> ();
	// Устанавливаем функцию обратного вызова на событие изменения статуса клиента
	this->_unit->client.on <void (const event::status_t)> ("status", &client_t::status, this, 0, _1);
	// Устанавливаем функцию обратного вызова на событие записи данных
	this->_unit->client.on <void (const event::id_t, const size_t)> ("write", &client_t::write, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие изменения состояния клиента
	this->_unit->client.on <void (const event::id_t, const event::status_t)> ("state", &client_t::state, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие обработки действий клиента
	this->_unit->client.on <void (const event::id_t, const event::action_t)> ("action", &client_t::action, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие информационных метаданных о дейтаграммном пакете
	this->_unit->client.on <void (const event::id_t, const net::dgram_info_t &)> ("traffic", &client_t::traffic, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие получения данных клиентом
	this->_unit->client.on <void (const event::id_t, const uint8_t *, const size_t)> ("read", &client_t::read, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие ошибок клиента
	this->_unit->client.on <void (const event::id_t, const event::error_t, const string &)> ("error", &client_t::error, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие истечения таймаута клиента
	this->_unit->client.on <bool (const event::id_t, const event::action_t, const uint32_t)> ("timeout", &client_t::timeout, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие доступности/недоступности очереди исходящих данных клиента
	this->_unit->client.on <void (const event::id_t, const event::status_t, const size_t)> ("available", &client_t::available, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие неотправленных данных клиента
	this->_unit->client.on <void (const event::id_t, const event::send_error_t, const uint8_t *, const size_t)> ("spool", &client_t::spool, this, _1, _2, _3, _4);
	// Устанавливаем функцию обратного вызова на событие подключения клиента к удалённому серверу
	this->_unit->client.on <void (const event::id_t, const bool)> ("connect", static_cast <void (client_t::*)(const event::id_t, const bool)> (&client_t::connect), this, _1, _2);
	/**
	 * Приём сообщений SCTP SOCK_SEQPACKET с метаданными собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Подписываемся на приём сообщений SCTP SOCK_SEQPACKET с метаданными потока (производные фасады перерегистрируют отклик позже)
		this->_unit->client.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> ("message", static_cast <void (client_t::*)(const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> (&client_t::message), this, _1, _2, _3, _4);
	#endif
	/**
	 * @brief Устанавливаем функцию обратного вызова на событие готовности к отправке ранних данных QUIC
	 *
	 * @details Функции обратного вызова выделенного юнита клиента QUIC: юнит QUIC работает
	 *          собственной событийной моделью (соединение поверх одного UDP-сокета), поэтому
	 *          его колбэки подписываются отдельно от общего юнита клиента.
	 *
	 */
	this->_unit->quic.on <void (const event::id_t)> ("early", &client_t::earlyData, this, _1);
	// Устанавливаем функцию обратного вызова на событие изменения статуса выделенного юнита клиента QUIC
	this->_unit->quic.on <void (const event::status_t)> ("status", &client_t::status, this, 0, _1);
	// Устанавливаем функцию обратного вызова на освобождение буфера отправки потока
	this->_unit->quic.on <void (const event::id_t, const uint64_t)> ("writable", &client_t::writable, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие завершения соединения QUIC
	this->_unit->quic.on <void (const event::id_t, const proto::quic::error_t)> ("close", &client_t::closed, this, _1, _2);
	// Устанавливаем функцию обратного вызова на аварийное завершение потока удалённым эндпоинтом
	this->_unit->quic.on <void (const event::id_t, const uint64_t, const uint64_t)> ("abort", &client_t::abort, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие собранных данных потока соединения QUIC
	this->_unit->quic.on <void (const event::id_t, const uint64_t, const string &, const bool)> ("read", &client_t::stream, this, _1, _2, _3, _4);
	// Устанавливаем функцию обратного вызова на событие установленного соединения QUIC (транслируется как подключение)
	this->_unit->quic.on <void (const event::id_t)> ("open", static_cast <void (client_t::*)(const event::id_t, const bool)> (&client_t::connect), this, _1, true);
	// Устанавливаем функцию обратного вызова на событие принятой датаграммы приложения QUIC
	this->_unit->quic.on <void (const event::id_t, const string &)> ("datagram", static_cast <void (client_t::*)(const event::id_t, const string &)> (&client_t::message), this, _1, _2);
}
/**
 * @brief Конструктор класса клиента с заданными параметрами
 *
 * @param ctl идентификатор контекста безопасности
 * @param dns объект DNS-резолвера
 *
 */
awh::Client::Client(const tls::coder::id_t ctl, unit::dns_t * dns) noexcept :
 _fin(false), _offset(0), _host{""}, _residue{""}, _unit(nullptr) {
	/**
	 * Устанавливаем идентификатор контекста безопасности и подписываемся
	 * на события транспортного уровня: до запуска клиента менять их некому,
	 * поэтому проверок рабочего состояния здесь не требуется
	 */
	if(ctl > 0){
		// Устанавливаем идентификатор контекста безопасности
		this->_id.ctl = ctl;
		// Устанавливаем функцию обратного вызова на событие состояния TLS
		tls::coder::io::on(this->_id.ctl, std::bind(&client_t::stateTLS, this, _1, _2));
		// Устанавливаем функцию обратного вызова на событие ошибок TLS
		tls::coder::io::on(this->_id.ctl, std::bind(&client_t::errorTLS, this, _1, _2, _3));
		// Устанавливаем функцию обратного вызова на событие шифрования/дешифрования данных TLS
		tls::coder::io::on(this->_id.ctl, std::bind(&client_t::processTLS, this, _1, _2, _3, _4));
	}
	// Создаём объект юнита клиента
	this->_unit = make_unique <unit_t> ();
	// Устанавливаем функцию обратного вызова на событие изменения статуса клиента
	this->_unit->client.on <void (const event::status_t)> ("status", &client_t::status, this, 0, _1);
	// Устанавливаем функцию обратного вызова на событие записи данных
	this->_unit->client.on <void (const event::id_t, const size_t)> ("write", &client_t::write, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие изменения состояния клиента
	this->_unit->client.on <void (const event::id_t, const event::status_t)> ("state", &client_t::state, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие обработки действий клиента
	this->_unit->client.on <void (const event::id_t, const event::action_t)> ("action", &client_t::action, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие информационных метаданных о дейтаграммном пакете
	this->_unit->client.on <void (const event::id_t, const net::dgram_info_t &)> ("traffic", &client_t::traffic, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие получения данных клиентом
	this->_unit->client.on <void (const event::id_t, const uint8_t *, const size_t)> ("read", &client_t::read, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие ошибок клиента
	this->_unit->client.on <void (const event::id_t, const event::error_t, const string &)> ("error", &client_t::error, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие истечения таймаута клиента
	this->_unit->client.on <bool (const event::id_t, const event::action_t, const uint32_t)> ("timeout", &client_t::timeout, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие доступности/недоступности очереди исходящих данных клиента
	this->_unit->client.on <void (const event::id_t, const event::status_t, const size_t)> ("available", &client_t::available, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие неотправленных данных клиента
	this->_unit->client.on <void (const event::id_t, const event::send_error_t, const uint8_t *, const size_t)> ("spool", &client_t::spool, this, _1, _2, _3, _4);
	// Устанавливаем функцию обратного вызова на событие подключения клиента к удалённому серверу
	this->_unit->client.on <void (const event::id_t, const bool)> ("connect", static_cast <void (client_t::*)(const event::id_t, const bool)> (&client_t::connect), this, _1, _2);
	/**
	 * Приём сообщений SCTP SOCK_SEQPACKET с метаданными собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Подписываемся на приём сообщений SCTP SOCK_SEQPACKET с метаданными потока (производные фасады перерегистрируют отклик позже)
		this->_unit->client.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> ("message", static_cast <void (client_t::*)(const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> (&client_t::message), this, _1, _2, _3, _4);
	#endif
	/**
	 * @brief Устанавливаем функцию обратного вызова на событие готовности к отправке ранних данных QUIC
	 *
	 * @details Функции обратного вызова выделенного юнита клиента QUIC: юнит QUIC работает
	 *          собственной событийной моделью (соединение поверх одного UDP-сокета), поэтому
	 *          его колбэки подписываются отдельно от общего юнита клиента.
	 *
	 */
	this->_unit->quic.on <void (const event::id_t)> ("early", &client_t::earlyData, this, _1);
	// Устанавливаем функцию обратного вызова на событие изменения статуса выделенного юнита клиента QUIC
	this->_unit->quic.on <void (const event::status_t)> ("status", &client_t::status, this, 0, _1);
	// Устанавливаем функцию обратного вызова на освобождение буфера отправки потока
	this->_unit->quic.on <void (const event::id_t, const uint64_t)> ("writable", &client_t::writable, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие завершения соединения QUIC
	this->_unit->quic.on <void (const event::id_t, const proto::quic::error_t)> ("close", &client_t::closed, this, _1, _2);
	// Устанавливаем функцию обратного вызова на аварийное завершение потока удалённым эндпоинтом
	this->_unit->quic.on <void (const event::id_t, const uint64_t, const uint64_t)> ("abort", &client_t::abort, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие собранных данных потока соединения QUIC
	this->_unit->quic.on <void (const event::id_t, const uint64_t, const string &, const bool)> ("read", &client_t::stream, this, _1, _2, _3, _4);
	// Устанавливаем функцию обратного вызова на событие установленного соединения QUIC (транслируется как подключение)
	this->_unit->quic.on <void (const event::id_t)> ("open", static_cast <void (client_t::*)(const event::id_t, const bool)> (&client_t::connect), this, _1, true);
	// Устанавливаем функцию обратного вызова на событие принятой датаграммы приложения QUIC
	this->_unit->quic.on <void (const event::id_t, const string &)> ("datagram", static_cast <void (client_t::*)(const event::id_t, const string &)> (&client_t::message), this, _1, _2);
	// Устанавливаем переданный объект DNS-резолвера для клиента
	this->_dns.client = dns;
	// Если объект DNS-резолвера установлен
	if(this->_dns.client != nullptr){
		// Устанавливаем функции обратного вызова для обработки событий статуса DNS-резолвера
		this->_dns.client->on <void (const event::status_t)> ("status", &client_t::status, this, 1, _1);
		// Устанавливаем функции обратного вызова для обработки событий ошибок DNS-резолвера
		this->_dns.client->on <void (const event::id_t, const event::error_t, const string &)> ("error", &client_t::error, this, _1, _2, _3);
		// Устанавливаем функции обратного вызова для обработки попыток подключения клиента к удалённому серверу
		this->_dns.client->on <void (const unit::dns_t::id_t, const string &, const uint8_t)> ("attempts", &client_t::attempts, this, _1, _2, _3);
		// Устанавливаем функции обратного вызова для обработки событий неотправленных данных DNS-резолвера
		this->_dns.client->on <void (const unit::dns_t::id_t, const unit::dns_t::record_t, const string &)>  ("failure", &client_t::failure, this, _1, _2, _3);
		// Устанавливаем функции обратного вызова для обработки резолвинга доменного имени в сетевой адрес
		this->_dns.client->on <void (const unit::dns_t::id_t, const event::family_t, const string &, const net::addr_t *)> ("address", &client_t::resolve, this, _1, _2, _3, _4);
	// Если объект DNS-резолвера не установлен
	} else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("DNS resolver object is not set", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("DNS resolver object is not set", log::flag_t::CRITICAL);
		#endif
		// Выходим из приложения
		::_exit(EXIT_FAILURE);
	}
}
/**
 * @brief Деструктор структуры для управления состоянием NTP-клиента
 *
 */
awh::Client::~Client() noexcept {
	// Удаляем объект юнита клиента
	this->_unit.reset(nullptr);
}

/**
 * @file proxy.cpp
 * @date 2026-11-23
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
 * @brief Реализация клиента HTTP-прокси — установка туннеля через прокси-сервер методом CONNECT,
 *        пересылка обычных HTTP-запросов в absolute-form, авторизация на прокси (Basic/Digest/Bearer),
 *        обмен по HTTP/1.1, HTTP/2 и HTTP/3 и прозрачное проксирование прикладного трафика
 *        поверх базового клиента
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартный заголовочный файл
 */
#include <cstring>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fmk.hpp"
#include "../../../include/sys/log.hpp"

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../../include/client/http/proxy.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "proxy/internal/front.hpp"

/**
 * Подключаем внутренний формат записи потока туннеля
 */
#include "../../proto/internal/tunnel.inc"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Используем пространство имён placeholders
 */
using namespace placeholders;

/**
 * @brief Метод уведомления модуля HTTP/1.x об обрыве соединения с прокси
 *
 */
void awh::client::HttpProxy::eof() noexcept {
	// Если ответ прокси ещё не доставлен полностью — уведомляем модуль об обрыве
	if(this->_ctx.state == proto::http::proxy::client_t::state_t::REQUEST){
		// Уведомляем модуль HTTP/1.x о закрытии соединения прокси
		this->_proxy.eof(this->_ctx);
		// Если ответ прокси так и не доставлен — обмен с прокси сломан
		if(this->_ctx.state == proto::http::proxy::client_t::state_t::REQUEST)
			// Устанавливаем состояние ошибки обмена
			this->_ctx.state = proto::http::proxy::client_t::state_t::BROKEN;
		// Если разбор ответа завершён ошибкой — доставляем отказ потребителю
		if(this->_ctx.state == proto::http::proxy::client_t::state_t::BROKEN)
			// Доставляем потребителю отказ оборванного обмена
			this->broken();
	}
}
/**
 * @brief Метод доставки потребителю отказа оборванного обмена с прокси
 *
 */
void awh::client::HttpProxy::broken() noexcept {
	// Текст ошибки обмена с прокси
	string error = "";
	// Название текущей ошибки разбора ответа прокси
	const string_view reason = this->_proxy.error();
	// Если разбор ответа прокси завершён ошибкой — сообщаем именно её
	if(reason != "NONE")
		// Создаём текст ошибки разбора ответа прокси
		error = fmk::format("Failed to parse data from proxy server: %s", string(reason).c_str());
	// Если прокси вернул код состояния — сообщаем его
	else if(this->_ctx.code > 0)
		// Создаём текст кода состояния ответа прокси
		error = fmk::format("Proxy server returned status %u", this->_ctx.code);
	// Иначе ответ прокси не был доставлен вовсе
	else
		// Создаём текст обрыва обмена с прокси
		error = "Proxy server closed the connection before the response";
	// Если функция обратного вызова не установлена
	if(!this->_callback.is("error")){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.c_str());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.c_str());
		#endif
	// Вызываем функцию обратного вызова
	} else this->_callback.call <void (const event::error_t, const string &)> ("error", event::error_t::CONNECTION_FAIL, error);
	// Вызываем функцию обратного вызова
	this->_callback.call <void (const bool)> ("connect", false);
}
/**
 * @brief Метод активации установленного туннеля
 *
 */
void awh::client::HttpProxy::handshake() noexcept {
	// Порт хоста для подключения к удалённому серверу
	uint16_t port = 0;
	// Адрес хоста для подключения к удалённому серверу
	string target = "";
	// Если конечная точка клиента установлена
	if(this->_endpoint != nullptr){
		/**
		 * Определяем тип данных адреса конечной точки
		 */
		switch(static_cast <uint8_t> (this->_endpoint->type)){
			// Если тип данных соответствует FQDN
			case static_cast <uint8_t> (net::type_t::FQDN): {
				// Устанавливаем порт хоста для дальнейшего использования
				port = awh_cast <net::attr_fqdn_t *> (this->_endpoint.get())->port;
				// Устанавливаем доменное имя хоста для дальнейшего использования
				target = awh_cast <net::attr_fqdn_t *> (this->_endpoint.get())->domain;
			} break;
			// Если тип данных соответствует IPv4
			case static_cast <uint8_t> (net::type_t::IPV4):
			// Если тип данных соответствует IPv6
			case static_cast <uint8_t> (net::type_t::IPV6): {
				// Устанавливаем IP-адрес хоста для дальнейшего использования
				this->_unit->addr.source(awh_cast <net::attr_net_t *> (this->_endpoint.get())->ip.get());
				// Устанавливаем адрес хоста для дальнейшего использования
				target = static_cast <string> (this->_unit->addr);
				// Устанавливаем порт хоста для дальнейшего использования
				port = awh_cast <net::attr_net_t *> (this->_endpoint.get())->port;
			} break;
		}
	}
	// Если адрес хоста для подключения к удалённому серверу получен успешно
	if(!target.empty()){
		// Доменное имя хоста для callback ready
		string domain = target;
		// Если конечная точка клиента установлена как FQDN
		if((this->_endpoint != nullptr) && (this->_endpoint->type == net::type_t::FQDN))
			// Устанавливаем доменное имя хоста
			domain = awh_cast <net::attr_fqdn_t *> (this->_endpoint.get())->domain;
		// Устанавливаем состояние обмена как "завершённый"
		this->_ctx.state = proto::http::proxy::client_t::state_t::COMPLETED;
		// Отключаем переподключение: туннель установлен, далее идёт прикладной обмен
		(this->_params.protocol == event::protocol_t::QUIC ? this->_unit->quic.setOption(this->_id.eid, event::options::AUTO_RECONNECT, false) : this->_unit->client.setOption(this->_id.eid, event::options::AUTO_RECONNECT, false));
		// Вызываем функцию обратного вызова
		this->_callback.call <void (const event::family_t, const string &, const string &)> ("ready", (this->_params.protocol == event::protocol_t::QUIC ? this->_unit->quic.family(this->_id.eid) : this->_unit->client.family(this->_id.eid)), domain, target);
		// Вызываем функцию обратного вызова
		this->_callback.call <void (const string &, const uint16_t)> ("launch", target, port);
		// Если объект транспортного уровня безопасности к цели установлен
		if(this->_ctl > 0){
			// Если рукопожатие TLS к цели не выполнено
			if(!tls::coder::io::handshake(this->_ctl)){
				// Если функция обратного вызова не установлена
				if(!this->_callback.is("error_tls")){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("TLS handshake is failed", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("TLS handshake is failed", log::flag_t::WARNING);
					#endif
				}
			}
		// Если объект транспортного уровня безопасности к цели не установлен
		} else
			// Вызываем функцию обратного вызова
			this->_callback.call <void (const bool)> ("connect", true);
	// Если адрес хоста для подключения к удалённому серверу не получен
	} else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Client endpoint is not set", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Client endpoint is not set", log::flag_t::WARNING);
		#endif
		// Вызываем функцию обратного вызова
		this->_callback.call <void (const bool)> ("connect", false);
	}
}
/**
 * @brief Метод подготовки конечной точки туннеля
 *
 */
void awh::client::HttpProxy::prepareTarget() noexcept {
	// Если конечная точка установлена, а хост в контексте ещё не заполнен
	if((this->_endpoint != nullptr) && (this->_ctx.host == nullptr)){
		/**
		 * Определяем тип адреса конечной точки
		 */
		switch(static_cast <uint8_t> (this->_endpoint->type)){
			// Если тип данных соответствует FQDN
			case static_cast <uint8_t> (net::type_t::FQDN): {
				// Создаём объект параметров адреса целевого хоста
				this->_ctx.host = make_unique <net::attr_fqdn_t> ();
				// Устанавливаем тип адреса целевого хоста
				this->_ctx.host->type = net::type_t::FQDN;
				// Устанавливаем порт целевого хоста
				awh_cast <net::attr_fqdn_t *> (this->_ctx.host.get())->port = awh_cast <net::attr_fqdn_t *> (this->_endpoint.get())->port;
				// Устанавливаем доменное имя целевого хоста
				awh_cast <net::attr_fqdn_t *> (this->_ctx.host.get())->domain = awh_cast <net::attr_fqdn_t *> (this->_endpoint.get())->domain;
			} break;
			// Если тип данных соответствует IPv4
			case static_cast <uint8_t> (net::type_t::IPV4): {
				// Создаём объект параметров адреса целевого хоста
				this->_ctx.host = make_unique <net::attr_net_t> ();
				// Устанавливаем тип адреса целевого хоста
				this->_ctx.host->type = net::type_t::IPV4;
				// Устанавливаем порт целевого хоста
				awh_cast <net::attr_net_t *> (this->_ctx.host.get())->port = awh_cast <net::attr_net_t *> (this->_endpoint.get())->port;
				// Создаём новый объект адреса IPv4
				awh_cast <net::attr_net_t *> (this->_ctx.host.get())->ip = make_unique <net::addr_net_ipv4_t> ();
				// Устанавливаем IP-адрес целевого хоста
				awh_cast <net::addr_net_ipv4_t *> (awh_cast <net::attr_net_t *> (this->_ctx.host.get())->ip.get())->address = awh_cast <net::addr_net_ipv4_t *> (awh_cast <net::attr_net_t *> (this->_endpoint.get())->ip.get())->address;
			} break;
			// Если тип данных соответствует IPv6
			case static_cast <uint8_t> (net::type_t::IPV6): {
				// Создаём объект параметров адреса целевого хоста
				this->_ctx.host = make_unique <net::attr_net_t> ();
				// Устанавливаем тип адреса целевого хоста
				this->_ctx.host->type = net::type_t::IPV6;
				// Устанавливаем порт целевого хоста
				awh_cast <net::attr_net_t *> (this->_ctx.host.get())->port = awh_cast <net::attr_net_t *> (this->_endpoint.get())->port;
				// Создаём новый объект адреса IPv6
				awh_cast <net::attr_net_t *> (this->_ctx.host.get())->ip = make_unique <net::addr_net_ipv6_t> ();
				// Устанавливаем IP-адрес целевого хоста
				::memcpy(&awh_cast <net::addr_net_ipv6_t *> (awh_cast <net::attr_net_t *> (this->_ctx.host.get())->ip.get())->address[0], &awh_cast <net::addr_net_ipv6_t *> (awh_cast <net::attr_net_t *> (this->_endpoint.get())->ip.get())->address[0], 16);
			} break;
		}
	}
}
/**
 * @brief Метод проверки мультиплексированного транспорта обмена с прокси
 *
 * @return признак мультиплексированного транспорта
 *
 */
bool awh::client::HttpProxy::multiplexed() const noexcept {
	// Соединение QUIC и ассоциация SCTP SOCK_SEQPACKET несут потоки HTTP/3
	return (
		(this->_params.protocol == event::protocol_t::QUIC) ||
		((this->_params.protocol == event::protocol_t::SCTP) &&
		(this->_params.type == event::type_t::SEQPACKET))
	);
}
/**
 * @brief Метод проверки туннеля, несущего записи потоков
 *
 * @return признак туннеля, несущего записи потоков
 *
 */
bool awh::client::HttpProxy::streamTunnel() const noexcept {
	// Туннель несёт записи потоков, когда транспорт цели мультиплексирует потоки
	return (
		(this->_targetProtocol == event::protocol_t::QUIC) ||
		((this->_targetProtocol == event::protocol_t::SCTP) &&
		(this->_targetType == event::type_t::SEQPACKET))
	);
}
/**
 * @brief Метод разбора записей потоков туннеля
 *
 * @param buffer буфер октетов туннеля
 * @param size   размер октетов туннеля
 *
 */
void awh::client::HttpProxy::records(const uint8_t * buffer, const size_t size) noexcept {
	// Разобранные записи потоков туннеля
	vector <proto::tunnel::record_t> records;
	// Если разбор накопленных записей не выполнен — обмен с прокси завершён ошибкой
	if(!proto::tunnel::decode(this->_frames, buffer, size, records)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Stream records of the tunnel are broken", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::CRITICAL);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Stream records of the tunnel are broken", log::flag_t::CRITICAL);
		#endif
		// Вызываем функцию обратного вызова ошибок
		this->_callback.call <void (const event::error_t, const string &)> ("error", event::error_t::CONNECTION_FAIL, "Stream records of the tunnel are broken");
		// Выходим из метода
		return;
	}
	/**
	 * Выдаём разобранные записи потоков прикладному обмену
	 */
	for(auto & record : records)
		// Вызываем функцию обратного вызова потока сессии
		this->_callback.call <void (const uint64_t, const string &, const bool)> ("stream", record.sid, record.data, record.fin);
}
/**
 * @brief Метод изменения статуса клиента
 *
 * @param index  индекс очереди запускаемого события
 * @param status новый статус клиента
 *
 */
void awh::client::HttpProxy::status(const uint8_t index, const event::status_t status) noexcept {
	// Для транспорта QUIC используем штатную обработку базового клиента
	if(this->_params.protocol == event::protocol_t::QUIC){
		// До запуска события инициируем подключение к прокси-серверу
		if((status == event::status_t::LAUNCHED) && !this->client_t::connect()){
			// Вызываем функцию обратного вызова отказа
			this->_callback.call <void (const bool)> ("connect", false);
			// Прекращаем обработку статуса
			return;
		}
		// Передаём статус события базовому клиенту
		this->client_t::status(index, status);
		// Выходим из метода
		return;
	}
	/**
	 * Временное состояние клиента
	 */
	switch(index){
		// Если мы получили статус события клиента
		case 0: {
			/**
			 * Определяем состояние клиента
			 */
			switch(static_cast <uint8_t> (status)){
				// Если событие клиента запущено
				case static_cast <uint8_t> (event::status_t::LAUNCHED): {
					// Заказываем бюджет потоков ассоциации до подключения
					this->streams();
					// Подключаем клиента к прокси-серверу
					if(!this->_unit->client.connect(static_cast <event::id_t> (this->_id.eid))){
						// Если функция обратного вызова не установлена
						if(!this->_callback.is("error")){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("Failed to connect to proxy server", __PRETTY_FUNCTION__, {
									static_cast <uint16_t> (status),
									static_cast <uint16_t> (index)
								}, log::flag_t::WARNING);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("Failed to connect to proxy server", log::flag_t::WARNING);
							#endif
						}
					// Если подключение выполнено
					} else {
						// Запускаем работу клиента, если клиент не запущен
						if(!this->_unit->client.launch(this->_id.eid)){
							// Если функция обратного вызова не установлена
							if(!this->_callback.is("error")){
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("This client ID=%u cannot be started", __PRETTY_FUNCTION__, {
										static_cast <uint16_t> (status),
										static_cast <uint16_t> (index)
									}, log::flag_t::WARNING, static_cast <event::id_t> (this->_id.eid));
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("This client ID=%u cannot be started", log::flag_t::WARNING, this->_id.eid);
								#endif
							}
						// Если клиент запущен удачно, вызываем функцию обратного вызова
						} else this->_callback.call <void (const string &, const uint16_t)> ("launch", this->_unit->client.getTarget(this->_id.eid), this->_unit->client.getTargetPort(this->_id.eid));
					}
				} break;
				// Если событие клиента остановлено
				case static_cast <uint8_t> (event::status_t::DESTROYED):
					// Вызываем функцию обратного вызова
					this->_callback.call <void (const event::status_t)> ("status", status);
				break;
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
					/**
					 * Определяем принадлежит ли хост, к IP-адресу
					 */
					switch(static_cast <uint8_t> (this->_unit->addr.host(this->_host))){
						// Для типа IPv4
						case static_cast <uint8_t> (net_addr_t::type_t::IPV4):
						// Для типа IPv6
						case static_cast <uint8_t> (net_addr_t::type_t::IPV6): {
							// Устанавливаем адрес прокси-сервера для клиента
							if(this->_unit->client.setTarget(this->_id.eid, this->_host)){
								/**
								 * В зависимости от статуса события клиента выполняем запуск
								 */
								switch(static_cast <uint8_t> (awh_cast <unit::unit_t *> (&this->_unit->client)->status(this->_id.eid))){
									// Если событие клиента не запущено, запускаем его
									case static_cast <uint8_t> (event::status_t::NONE): {
										// Если событие клиента не запущено, запускаем его
										if(this->_unit->client.commit(this->_id.eid)){
											// Вызываем функцию обратного вызова
											this->_callback.call <void (const event::family_t, const string &, const string &)> ("ready", this->_unit->client.family(this->_id.eid), this->_host, this->_unit->client.getTarget(this->_id.eid));
											// Запускаем клиента
											this->_unit->client.start();
										}
									} break;
									// Если событие клиента инициализировано, запускаем его
									case static_cast <uint8_t> (event::status_t::INITIAL):
									// Если событие находится в состоянии успешного подключения
									case static_cast <uint8_t> (event::status_t::SUCCESS):
										// Запускаем клиента
										this->_unit->client.start();
									break;
								}
							}
							// Выходим из функции
							return;
						}
					}
					// Разрешаем доменное имя прокси-сервера
					if(!this->_dns.client->resolve(this->_dns.id, this->_unit->client.family(this->_id.eid), this->_host, this->_dns.alive.load(std::memory_order_acquire))){
						// Создаём текст ошибки разрешения доменного имени
						const string error = fmk::format("It was not possible to obtain an IP address for the domain name \"%s\"", this->_host.c_str());
						// Если функция обратного вызова не установлена
						if(!this->_callback.is("error")){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("%s", __PRETTY_FUNCTION__, {
									static_cast <uint16_t> (status),
									static_cast <uint16_t> (index)
								}, log::flag_t::WARNING, error.c_str());
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("%s", log::flag_t::WARNING, error.c_str());
							#endif
						// Вызываем функцию обратного вызова
						} else this->_callback.call <void (const event::error_t, const string &)> ("error", event::error_t::NOT_FOUND, error);
					}
				} break;
				// Если событие DNS-резолвера остановлено
				case static_cast <uint8_t> (event::status_t::DESTROYED):
					// Останавливаем клиента
					this->_unit->client.stop();
				break;
			}
		} break;
	}
}
/**
 * @brief Метод обработки событий подключения клиента к прокси-серверу
 *
 * @param eid идентификатор клиента
 * @param ok  результат подключения
 *
 */
void awh::client::HttpProxy::connect(const event::id_t eid, const bool ok) noexcept {
	/**
	 * Для транспорта QUIC рукопожатие TLS выполняет само соединение, а ассоциация SCTP
	 * SOCK_SEQPACKET без отдельного слоя TLS сразу несёт потоки HTTP/3
	 */
	if(this->multiplexed() && ((this->_params.protocol == event::protocol_t::QUIC) || (this->_id.ctl == 0))){
		// Если подключение выполнено
		if(ok){
			// Запускаем фронт HTTP/3 и отправляет первый запрос
			if(!this->_front->start())
				// Вызываем функцию обратного вызова отказа
				this->_callback.call <void (const bool)> ("connect", false);
			// Иначе отправляем запрос CONNECT либо очередь пересылки
			else {
				// Если очередь пуста, соединение готово к приёму запросов
				if((this->_ctx.mode == proto::http::proxy::client_t::mode_t::FORWARD) && (this->_ctx.state == proto::http::proxy::client_t::state_t::NONE))
					// Вызываем функцию обратного вызова готовности
					this->_callback.call <void (const bool)> ("connect", true);
				// Иначе отправляем накопленный запрос
				else this->sendRequest();
			}
		// Если подключение не выполнено
		} else this->_callback.call <void (const bool)> ("connect", false);
		// Выходим из метода
		return;
	}
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active()){
		// Если подключение выполнено успешно
		if(ok){
			// Если объект транспортного уровня безопасности к прокси установлен
			if(this->_id.ctl > 0){
				// Для HTTP/1.x завершаем ответ предыдущего соединения, кадрируемый закрытием
				if(this->_version == proto::http::version_t::HTTP1_1)
					// Финализируем ответ предыдущего соединения, кадрируемый закрытием (407 без Content-Length)
					this->_proxy.eof(this->_ctx);
				// Если обмен с прокси завершён ошибкой либо туннель уже установлен
				if((this->_ctx.state == proto::http::proxy::client_t::state_t::BROKEN) || (this->_ctx.state == proto::http::proxy::client_t::state_t::COMPLETED))
					// Отключаем переподключение: обмен завершён, новый запрос к прокси не собираем
					this->_unit->client.setOption(this->_id.eid, event::options::AUTO_RECONNECT, false);
				// Обмен с прокси продолжается — допускаем переподключение и новое рукопожатие TLS
				else {
					// Включаем самостоятельное переподключение движка на этапе общения с прокси
					this->_unit->client.setOption(this->_id.eid, event::options::AUTO_RECONNECT, true);
					// Задаём задержку переподключения после обрыва соединения прокси
					this->_unit->client.setTimeout(this->_id.eid, event::action_t::RECONNECT, 100);
					// Если сброс контекста TLS под новый сокет либо рукопожатие TLS к прокси не выполнены
					if(!tls::coder::io::reset(this->_id.ctl) || !tls::coder::io::handshake(this->_id.ctl)){
						// Если функция обратного вызова не установлена
						if(!this->_callback.is("error_tls")){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("TLS handshake is failed", __PRETTY_FUNCTION__, {eid, ok}, log::flag_t::WARNING);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("TLS handshake is failed", log::flag_t::WARNING);
							#endif
						}
						// Уничтожаем событие клиента
						this->_unit->client.destroy(eid);
						// Вызываем функцию обратного вызова
						this->_callback.call <void (const bool)> ("connect", false);
					}
				}
			// Если объект транспортного уровня безопасности к прокси не установлен
			} else {
				// Для HTTP/1.x завершаем ответ предыдущего соединения, кадрируемый закрытием
				if(this->_version == proto::http::version_t::HTTP1_1)
					// Финализируем ответ предыдущего соединения, кадрируемый закрытием (407 без Content-Length)
					this->_proxy.eof(this->_ctx);
				// Если обмен с прокси завершён ошибкой либо туннель уже установлен
				if((this->_ctx.state == proto::http::proxy::client_t::state_t::BROKEN) || (this->_ctx.state == proto::http::proxy::client_t::state_t::COMPLETED))
					// Отключаем переподключение: обмен завершён, новый запрос к прокси не собираем
					this->_unit->client.setOption(this->_id.eid, event::options::AUTO_RECONNECT, false);
				// Обмен с прокси продолжается — допускаем переподключение и отправку запроса
				else {
					// Включаем самостоятельное переподключение движка на этапе общения с прокси
					this->_unit->client.setOption(this->_id.eid, event::options::AUTO_RECONNECT, true);
					// Задаём задержку переподключения после обрыва соединения прокси
					this->_unit->client.setTimeout(this->_id.eid, event::action_t::RECONNECT, 100);
					// Для HTTP/2 без TLS запускаем фронт перед отправкой запроса
					if(this->_version == proto::http::version_t::HTTP2){
						// Если парсер HTTP/2 не запущен
						if(!this->_front->start()){
							// Вызываем функцию обратного вызова отказа
							this->_callback.call <void (const bool)> ("connect", false);
							// Выходим из метода
							return;
						}
					}
					// Если режим работы — туннель
					if(this->_ctx.mode == proto::http::proxy::client_t::mode_t::TUNNEL)
						// Отправляем запрос CONNECT к прокси-серверу (с учётными данными после вызова 407)
						this->sendRequest();
					// Если режим работы — пересылка и очередь ждёт отправки (повторная авторизация)
					else if(this->_ctx.state == proto::http::proxy::client_t::state_t::REQUEST)
						// Отправляем запросы конвейера (в т.ч. повторную авторизацию)
						this->sendRequest();
					// Если режим работы — пересылка, соединение готово к приёму запросов
					else this->_callback.call <void (const bool)> ("connect", true);
				}
			}
		// Если подключение не выполнено, вызываем функцию обратного вызова
		} else this->_callback.call <void (const bool)> ("connect", false);
	}
}
/**
 * @brief Метод обработки событий записи данных клиентом
 *
 * @param eid  идентификатор клиента
 * @param size размер данных для записи
 *
 */
void awh::client::HttpProxy::write(const event::id_t, const size_t size) noexcept {
	// Для транспорта QUIC используем штатную обработку базового клиента
	if(this->_params.protocol == event::protocol_t::QUIC){
		// Вызываем функцию обратного вызова базового клиента
		this->client_t::write(this->_id.eid, size);
		// Выходим из метода
		return;
	}
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active()){
		// Дочищаем неотправленный хвост кадров HTTP/2
		this->_front->drain();
		// Вызываем функцию обратного вызова
		this->_callback.call <void (const size_t)> ("write", size);
	}
}
/**
 * @brief Метод обработки готовности потока QUIC к отправке данных
 *
 * @param eid идентификатор клиента
 * @param sid идентификатор потока
 *
 */
void awh::client::HttpProxy::writable(const event::id_t eid, const uint64_t sid) noexcept {
	// Вызываем функцию обратного вызова базового клиента
	this->client_t::writable(eid, sid);
	// Возобновляем досылку фронта после освобождения буфера QUIC
	this->_front->writable(sid);
}
/**
 * @brief Метод обработки событий изменения состояния клиента
 *
 * @param eid    идентификатор клиента
 * @param status новый статус клиента
 *
 */
void awh::client::HttpProxy::state(const event::id_t eid, const event::status_t status) noexcept {
	// Для транспорта QUIC используем штатную обработку базового клиента
	if(this->_params.protocol == event::protocol_t::QUIC){
		// Передаём состояние события базовому клиенту
		this->client_t::state(eid, status);
		// Если соединение уничтожено, останавливаем фронт
		if(status == event::status_t::DESTROYED){
			// Уведомляем модуль об обрыве недоставленного ответа
			this->eof();
			// Сбрасываем парсеры фронта
			this->_front->stop();
		}
		// Выходим из метода
		return;
	}
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active()){
		// Вызываем функцию обратного вызова
		this->_callback.call <void (const event::status_t)> ("state", status);
		// Если статус клиента изменился на "уничтожен"
		if((eid == this->_id.eid) && (status == event::status_t::DESTROYED)){
			// Если режим работы — пересылка и протокол кадрирует ответы явно
			if((this->_version == proto::http::version_t::HTTP1_1) &&
			   (this->_ctx.mode == proto::http::proxy::client_t::mode_t::FORWARD))
				// Завершаем разбор тела, кадрируемого закрытием соединения
				this->_proxy.eof();
			// Иначе уведомляем модуль об обрыве недоставленного ответа
			else this->eof();
			// Сбрасываем парсеры фронта
			this->_front->stop();
			// Обнуляем идентификатор клиента
			this->_id.eid = 0;
			// Если объект DNS-резолвера установлен
			if(this->_dns.client != nullptr)
				// Останавливаем событие DNS-резолвера
				this->_dns.client->stop();
			// Останавливаем событие клиента
			else this->_unit->client.stop();
		}
	}
}
/**
 * @brief Метод обработки завершения соединения QUIC
 *
 * @param eid   идентификатор клиента
 * @param error код ошибки завершения
 *
 */
void awh::client::HttpProxy::closed(const event::id_t eid, const proto::quic::error_t error) noexcept {
	// Уведомляем модуль об обрыве недоставленного ответа
	this->eof();
	// Сбрасываем парсеры фронта
	this->_front->stop();
	// Вызываем функцию обратного вызова базового клиента
	this->client_t::closed(eid, error);
}
/**
 * @brief Метод обработки событий получения данных клиентом
 *
 * @param eid    идентификатор клиента
 * @param buffer буфер данных клиента
 * @param size   размер данных клиента
 *
 */
void awh::client::HttpProxy::read(const event::id_t eid, const uint8_t * buffer, const size_t size) noexcept {
	// Если транспорт SCTP SOCK_SEQPACKET — записи разбирает обработчик потока, дублирующий отклик чтения не разбираем
	if((this->_unit != nullptr) && (this->_unit->client.protocol(eid) == event::protocol_t::SCTP) && (this->_unit->client.type(eid) == event::type_t::SEQPACKET))
		// Выходим из метода
		return;
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Если объект транспортного уровня безопасности к прокси установлен и данные ещё не расшифрованы
			if((this->_id.ctl > 0) && !this->_plain){
				// Если данные не расшифрованы
				if(!tls::coder::io::decrypt(this->_id.ctl, buffer, size)){
					// Если функция обратного вызова не установлена
					if(!this->_callback.is("error_tls")){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("TLS decryption data is failed", __PRETTY_FUNCTION__, {eid, buffer, size}, log::flag_t::WARNING);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("TLS decryption data is failed", log::flag_t::WARNING);
						#endif
					}
				}
				// Выходим: расшифрованные данные вернутся повторным входом через processTLS
				return;
			}
			// Если выбран протокол HTTP/2, разбираем расшифрованные кадры фронтом
			if(this->_version == proto::http::version_t::HTTP2){
				// Передаём расшифрованные данные парсеру HTTP/2
				this->_front->parse(buffer, size);
				// Выходим из HTTP/1-разбора
				return;
			}
			// Если туннель установлен и активен
			if(this->_ctx.state == proto::http::proxy::client_t::state_t::COMPLETED)
				// Выдаём данные туннеля прикладному обмену
				this->tunnel(buffer, size);
			// Если текущее состояние находится ещё в процессе общения с прокси-сервером
			else {
				// Смещение потреблённых байт в буфере
				size_t offset = 0;
				// Число байт, потреблённых последним разбором
				size_t consumed = 0;
				/**
				 * Разбираем ответы прокси: конвейер в режиме пересылки, один ответ в туннеле
				 */
				do {
					// Разбираем данные ответа прокси
					consumed = this->_proxy.parse(buffer + offset, size - offset, this->_ctx);
					// Продвигаем смещение на число потреблённых байт
					offset += consumed;
					// Хвост буфера за потреблёнными байтами
					const uint8_t * tail = buffer + offset;
					// Размер хвоста буфера
					const size_t rest = size - offset;
					/**
					 * Определяем состояние обмена с прокси
					 */
					switch(static_cast <uint8_t> (this->_ctx.state)){
						// Если текущее состояние соответствует ошибке обмена с прокси
						case static_cast <uint8_t> (proto::http::proxy::client_t::state_t::BROKEN): {
							// Доставляем потребителю отказ оборванного обмена
							this->broken();
							// Отключаем переподключение: обмен с прокси завершён ошибкой
							this->_unit->client.setOption(this->_id.eid, event::options::AUTO_RECONNECT, false);
						} break;
						// Если текущее состояние соответствует повторной авторизации
						case static_cast <uint8_t> (proto::http::proxy::client_t::state_t::AUTH):
							// Отправляем повторный запрос с учётными данными
							this->sendRequest();
						break;
						// Если текущее состояние соответствует успешной установке туннеля
						case static_cast <uint8_t> (proto::http::proxy::client_t::state_t::HANDSHAKE): {
							// Активируем установленный туннель
							this->handshake();
							// Байты за головой ответа относятся к туннелю
							if(rest > 0)
								// Выдаём ранние данные туннеля прикладному обмену
								this->tunnel(tail, rest);
						} break;
					}
					// Если режим пересылки и очередь ждёт ответа — отправляем неотправленные запросы
					if((this->_ctx.mode == proto::http::proxy::client_t::mode_t::FORWARD) && (this->_ctx.state == proto::http::proxy::client_t::state_t::REQUEST))
						// Отправляем запросы конвейера (в т.ч. повторную авторизацию)
						this->sendRequest();
					// Если режим пересылки и финальный ответ доставлен — обмен с прокси завершён
					if((this->_ctx.mode == proto::http::proxy::client_t::mode_t::FORWARD) && (this->_ctx.state == proto::http::proxy::client_t::state_t::NONE))
						// Отключаем переподключение: очередь конвейера пуста
						this->_unit->client.setOption(this->_id.eid, event::options::AUTO_RECONNECT, false);
					// В режиме туннеля разбирается один ответ, хвост уходит в туннель
					if(this->_ctx.mode == proto::http::proxy::client_t::mode_t::TUNNEL)
						// Выходим из цикла разбора
						break;
				/**
				 * Продолжаем разбор конвейера, пока есть байты и очередь ждёт ответа
				 */
				} while((offset < size) && (this->_ctx.state == proto::http::proxy::client_t::state_t::REQUEST) && (consumed > 0));
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {eid, buffer, size}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
}
/**
 * @brief Метод обработки данных потока QUIC
 *
 * @param eid  идентификатор клиента
 * @param sid  идентификатор потока
 * @param data данные потока
 * @param fin  признак завершения потока
 *
 */
void awh::client::HttpProxy::stream(const event::id_t, const uint64_t sid, const string & data, const bool fin) noexcept {
	// Передаём данные потока фронту HTTP/3
	this->_front->parse(sid, data.data(), data.size(), fin);
}
/**
 * Приём сообщений SCTP собирается лишь на системах с нативным SCTP
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
	/**
	 * @brief Метод обработки принятого сообщения SCTP
	 *
	 * @param eid  идентификатор клиента
	 * @param data данные принятого сообщения
	 * @param size размер данных принятого сообщения
	 * @param info метаданные принятого сообщения SCTP
	 *
	 */
	void awh::client::HttpProxy::message(const event::id_t eid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t & info) noexcept {
		// Если транспорт SCTP SOCK_SEQPACKET — сообщение обрабатывает базовый клиент потоком приложения
		if((this->_unit != nullptr) && (this->_unit->client.protocol(eid) == event::protocol_t::SCTP) && (this->_unit->client.type(eid) == event::type_t::SEQPACKET))
			// Передаём сообщение базовому клиенту
			client_t::message(eid, data, size, info);
	}
#endif
/**
 * @brief Метод разрешения доменного имени прокси-сервера в сетевой адрес
 *
 * @param id     идентификатор DNS-запроса
 * @param family семейство адресов (IPv4/IPv6)
 * @param domain доменное имя для разрешения
 * @param addr   указатель на структуру для хранения результата разрешения
 *
 */
void awh::client::HttpProxy::resolve(const unit::dns_t::id_t, const event::family_t family, const string & domain, const net::addr_t * addr) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если DNS-резолвер установлен и находится в рабочем состоянии
		if((this->_dns.client != nullptr) && this->_dns.client->working()){
			// Если событие клиента не запущено, запускаем его
			if(awh_cast <unit::unit_t *> (&this->_unit->client)->status(this->_id.eid) == event::status_t::NONE){
				// Устанавливаем адрес прокси-сервера для клиента
				if(this->_unit->client.setTarget(this->_id.eid, addr)){
					// Фиксация параметров клиента в сетевом движке выполнена удачно
					if(this->_unit->client.commit(this->_id.eid)){
						// Вызываем функцию обратного вызова
						this->_callback.call <void (const event::family_t, const string &, const string &)> ("ready", family, domain, this->_unit->client.getTarget(this->_id.eid));
						// Запускаем клиента
						this->_unit->client.start();
					}
				}
			}
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (family), domain}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод получения состояния TLS к прокси-серверу
 *
 * @param       идентификатор TLS
 * @param state состояние TLS
 *
 */
void awh::client::HttpProxy::stateTLS(const tls::coder::id_t, const tls::coder::state_t state) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active()){
		// Вызываем функцию обратного вызова
		this->_callback.call <void (const tls::coder::state_t)> ("state_tls", state);
		// Если состояние рукопожатия TLS к прокси успешно завершено
		if(state == tls::coder::state_t::HANDSHAKED){
			// Для HTTP/2 и потоков HTTP/3 поверх SCTP запускаем фронт после рукопожатия TLS
			if((this->_version == proto::http::version_t::HTTP2) ||
			   (this->multiplexed() && (this->_params.protocol != event::protocol_t::QUIC) &&
			   (this->_version == proto::http::version_t::HTTP3))){
				// Если парсер выбранного протокола не запущен
				if(!this->_front->start()){
					// Вызываем функцию обратного вызова отказа
					this->_callback.call <void (const bool)> ("connect", false);
					// Выходим из метода
					return;
				}
			}
			// Если режим работы — туннель
			if(this->_ctx.mode == proto::http::proxy::client_t::mode_t::TUNNEL)
				// Отправляем запрос CONNECT к прокси-серверу
				this->sendRequest();
			// Если режим работы — пересылка и очередь ждёт отправки (повторная авторизация)
			else if(this->_ctx.state == proto::http::proxy::client_t::state_t::REQUEST)
				// Отправляем запросы конвейера (в т.ч. повторную авторизацию)
				this->sendRequest();
			// Если режим работы — пересылка, соединение готово к приёму запросов
			else this->_callback.call <void (const bool)> ("connect", true);
		}
	}
}
/**
 * @brief Метод получения событий шифрования/дешифрования данных TLS к прокси
 *
 * @param ctl    идентификатор TLS
 * @param event  тип события TLS
 * @param buffer буфер данных для события шифрования/дешифрования TLS
 * @param size   размер данных для события шифрования/дешифрования TLS
 *
 */
void awh::client::HttpProxy::processTLS(const tls::coder::id_t id, const tls::coder::event_t event, const uint8_t * buffer, const size_t size) noexcept {
	// На транспорте SCTP SOCK_SEQPACKET шифрование и дешифрование записей ведёт базовый клиент
	if(this->multiplexed() && (this->_params.protocol == event::protocol_t::SCTP)){
		// Передаём событие TLS базовому клиенту
		this->client_t::processTLS(id, event, buffer, size);
		// Выходим из метода
		return;
	}
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			/**
			 * Обрабатываем тип события TLS
			 */
			switch(static_cast <uint8_t> (event)){
				// Если событие шифрования данных TLS к прокси
				case static_cast <uint8_t> (tls::coder::event_t::ENCRYPTION):
					// Ставим шифротекст в очередь отправки прокси-серверу
					this->residueTLS(buffer, size);
				break;
				// Если событие дешифрования данных TLS к прокси
				case static_cast <uint8_t> (tls::coder::event_t::DECRYPTION): {
					// Помечаем повторный вход с уже расшифрованными данными
					this->_plain = true;
					// Обрабатываем расшифрованные данные как данные обмена с прокси
					this->read(this->_id.eid, buffer, size);
					// Снимаем пометку повторного входа
					this->_plain = false;
				} break;
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {id, static_cast <uint16_t> (event), buffer, size}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
}
/**
 * @brief Метод получения состояния TLS к целевому хосту
 *
 * @param       идентификатор TLS
 * @param state состояние TLS
 *
 */
void awh::client::HttpProxy::stateTargetTLS(const tls::coder::id_t, const tls::coder::state_t state) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active()){
		// Если состояние рукопожатия TLS к цели успешно завершено
		if(state == tls::coder::state_t::HANDSHAKED)
			// Вызываем функцию обратного вызова
			this->_callback.call <void (const bool)> ("connect", true);
	}
}
/**
 * @brief Метод получения ошибок TLS к целевому хосту
 *
 * @param         идентификатор TLS
 * @param error   код ошибки TLS
 * @param message сообщение об ошибке TLS
 *
 */
void awh::client::HttpProxy::errorTargetTLS(const tls::coder::id_t, const tls::coder::error_t error, const string & message) noexcept {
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
		// Вызываем функцию обратного вызова
		} else this->_callback.call <void (const tls::coder::error_t, const string &)> ("error_tls", error, message);
	}
}
/**
 * @brief Метод получения событий шифрования/дешифрования данных TLS к цели
 *
 * @param        идентификатор TLS
 * @param event  тип события TLS
 * @param buffer буфер данных для события шифрования/дешифрования TLS
 * @param size   размер данных для события шифрования/дешифрования TLS
 *
 */
void awh::client::HttpProxy::processTargetTLS(const tls::coder::id_t, const tls::coder::event_t event, const uint8_t * buffer, const size_t size) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или клиент находится в рабочем состоянии
	if(this->active()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			/**
			 * Обрабатываем тип события TLS
			 */
			switch(static_cast <uint8_t> (event)){
				// Если событие шифрования данных TLS к цели
				case static_cast <uint8_t> (tls::coder::event_t::ENCRYPTION): {
					// Размер отправленного шифротекста
					size_t sent = 0;
					// Для HTTP/2 и HTTP/3 шифротекст цели передаётся активному потоку
					if((this->_version == proto::http::version_t::HTTP2) || (this->_version == proto::http::version_t::HTTP3))
						// Передаём шифротекст потоковому фронту
						sent = (this->_front->tunnel(buffer, size) ? size : 0);
					// Для HTTP/1.1 шифротекст уходит соединению прокси
					else sent = this->sendToProxy(buffer, size);
					// Если отправка шифротекста через туннель не выполнена
					if(sent != size){
						// Если функция обратного вызова не установлена
						if(!this->_callback.is("error")){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("Failed to send data to remote server", __PRETTY_FUNCTION__, {static_cast <uint16_t> (event), buffer, size}, log::flag_t::WARNING);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("Failed to send data to remote server", log::flag_t::WARNING);
							#endif
						}
					}
				} break;
				// Если событие дешифрования данных TLS к цели
				case static_cast <uint8_t> (tls::coder::event_t::DECRYPTION):
					// Вызываем функцию обратного вызова
					this->_callback.call <void (const uint8_t *, const size_t)> ("read", buffer, size);
				break;
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (event), buffer, size}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
}
/**
 * @brief Метод выдачи данных туннеля прикладному обмену
 *
 * @param buffer буфер данных туннеля
 * @param size   размер данных туннеля
 *
 */
void awh::client::HttpProxy::tunnel(const uint8_t * buffer, const size_t size) noexcept {
	// Если туннель несёт записи потоков — разбираем записи и выдаём их потоками
	if(this->streamTunnel()){
		// Разбираем записи потоков туннеля
		this->records(buffer, size);
		// Выходим из метода
		return;
	}
	// Если объект транспортного уровня безопасности к цели установлен
	if(this->_ctl > 0){
		// Если данные туннеля не расшифрованы
		if(!tls::coder::io::decrypt(this->_ctl, buffer, size)){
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
	// Если объект транспортного уровня безопасности к цели не установлен, вызываем функцию обратного вызова
	} else this->_callback.call <void (const uint8_t *, const size_t)> ("read", buffer, size);
}
/**
 * @brief Метод отправки запроса к прокси-серверу
 *
 */
void awh::client::HttpProxy::sendRequest() noexcept {
	// Для HTTP/2 и HTTP/3 запрос формирует внутренний фронт
	if(this->_version != proto::http::version_t::HTTP1_1){
		// Если запрос не принят фронтом и не ожидает ответа активного потока
		if(!this->_front->send() && !this->_front->pending())
			// Вызываем функцию обратного вызова отказа
			this->_callback.call <void (const bool)> ("connect", false);
		// Выходим из HTTP/1-отправки
		return;
	}
	// Если режим работы — пересылка, отправляем все неотправленные запросы конвейера
	if(this->_ctx.mode == proto::http::proxy::client_t::mode_t::FORWARD){
		// Размер буфера данных запроса
		size_t size = 0;
		// Буфер данных запроса
		uint8_t * buffer = nullptr;
		/**
		 * Отправляем запросы конвейера по порядку, пока они есть в очереди
		 */
		while(this->_proxy.buffer(&buffer, size, this->_ctx)){
			// Если отправка запроса на прокси-сервер не выполнена
			if(this->sendToProxy(buffer, size) != size){
				// Если функция обратного вызова не установлена
				if(!this->_callback.is("error")){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Failed to send data to proxy server", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Failed to send data to proxy server", log::flag_t::WARNING);
					#endif
				}
				// Прерываем отправку конвейера
				break;
			}
			// Освобождаем отправленные байты запроса
			this->_proxy.consume(size);
		}
		// Выходим из функции
		return;
	}
	// Подготавливаем конечную точку туннеля
	this->prepareTarget();
	// Размер буфера данных запроса
	size_t size = 0;
	// Буфер данных запроса
	uint8_t * buffer = nullptr;
	// Если извлечение буфера данных запроса выполнено успешно
	if(this->_proxy.buffer(&buffer, size, this->_ctx)){
		// Если отправка запроса на прокси-сервер не выполнена
		if(this->sendToProxy(buffer, size) != size){
			// Если функция обратного вызова не установлена
			if(!this->_callback.is("error")){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Failed to send data to proxy server", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Failed to send data to proxy server", log::flag_t::WARNING);
				#endif
			}
			// Вызываем функцию обратного вызова
			this->_callback.call <void (const bool)> ("connect", false);
		// Если запрос отправлен, освобождаем отправленные байты
		} else this->_proxy.consume(size);
	// Если сборка запроса к прокси не выполнена
	} else {
		// Если функция обратного вызова не установлена
		if(!this->_callback.is("error")){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Failed to build request to proxy server", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Failed to build request to proxy server", log::flag_t::WARNING);
			#endif
		// Вызываем функцию обратного вызова
		} else this->_callback.call <void (const event::error_t, const string &)> ("error", event::error_t::CONNECTION_FAIL, "Failed to build request to proxy server");
		// Вызываем функцию обратного вызова
		this->_callback.call <void (const bool)> ("connect", false);
	}
}
/**
 * @brief Метод отправки данных прокси-серверу
 *
 * @param buffer буфер данных для отправки
 * @param size   размер данных для отправки
 * @return       количество байт данных, отправленных прокси-серверу
 *
 */
size_t awh::client::HttpProxy::sendToProxy(const void * buffer, const size_t size) noexcept {
	// Если объект транспортного уровня безопасности к прокси установлен
	if(this->_id.ctl > 0){
		// Если шифрование данных TLS к прокси выполнено успешно
		if(tls::coder::io::encrypt(this->_id.ctl, buffer, size))
			// Возвращаем размер отправленных данных
			return size;
		// Возвращаем значение по умолчанию
		return 0;
	}
	// Отправляем данные прокси-серверу
	return this->_unit->client.send(this->_id.eid, buffer, size);
}
/**
 * @brief Метод приостановки работы клиента
 *
 * @return результат выполнения приостановки работы
 *
 */
bool awh::client::HttpProxy::pause() noexcept {
	// Переменная результата
	bool result = false;
	// Если DNS-резолвер или клиент находятся в рабочем состоянии
	if(this->active()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Если идентификатор клиента установлен
			if(this->_id.eid > 0)
				// Приостанавливаем событие клиента
				result = (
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
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод возобновления работы клиента
 *
 * @return результат выполнения возобновления работы
 *
 */
bool awh::client::HttpProxy::resume() noexcept {
	// Переменная результата
	bool result = false;
	// Если DNS-резолвер или клиент находятся в рабочем состоянии
	if(this->active()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Если идентификатор клиента установлен
			if(this->_id.eid > 0)
				// Возобновляем работу события клиента
				result = (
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
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод установки бюджета потоков ассоциации SCTP SOCK_SEQPACKET
 *
 */
void awh::client::HttpProxy::streams() noexcept {
	/**
	 * Число потоков SCTP задаётся лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Если транспорт несёт потоки HTTP/3 — поднимаем бюджет потоков под их нумерацию
		if((this->_id.eid > 0) && (this->_params.protocol == event::protocol_t::SCTP) && (this->_params.type == event::type_t::SEQPACKET)){
			// Параметры инициализации ассоциации SCTP
			net::sctp::initmsg_t initmsg;
			// Задаём число исходящих потоков ассоциации
			initmsg.ostreams = 512;
			// Задаём число входящих потоков ассоциации
			initmsg.istreams = 512;
			// Заказываем бюджет потоков ассоциации до подключения
			this->_unit->client.initMessages(this->_id.eid, initmsg);
		}
	#endif
}
/**
 * @brief Метод мультиподключения клиентов к удалённым хостам (заглушка для клиента HTTP-прокси)
 *
 * @return результат выполнения подключения
 *
 */
bool awh::client::HttpProxy::connect() noexcept {
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод отключения клиента от удалённого сервера (заглушка для клиента HTTP-прокси)
 *
 * @return результат выполнения отключения
 *
 */
bool awh::client::HttpProxy::disconnect() noexcept {
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения данных от сервера
 *
 * @return результат получения данных
 *
 */
bool awh::client::HttpProxy::recv() noexcept {
	// Если DNS-резолвер или клиент находятся в рабочем состоянии
	if(this->active()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Получаем данные от прокси-сервера
			return (
				(this->_params.protocol == event::protocol_t::QUIC) ?
				this->_unit->quic.recv(this->_id.eid) :
				this->_unit->client.recv(this->_id.eid)
			);
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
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
size_t awh::client::HttpProxy::send(const void * buffer, const size_t size) noexcept {
	// Если DNS-резолвер или клиент находятся в рабочем состоянии
	if(this->active()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Если режим работы — туннель
			if(this->_ctx.mode == proto::http::proxy::client_t::mode_t::TUNNEL){
				// Если туннель ещё не установлен
				if(this->_ctx.state != proto::http::proxy::client_t::state_t::COMPLETED)
					// Данные не отправлены
					return 0;
				// Если объект транспортного уровня безопасности к цели установлен
				if(this->_ctl > 0){
					// Если шифрование данных TLS к цели выполнено успешно
					if(tls::coder::io::encrypt(this->_ctl, buffer, size))
						// Возвращаем размер отправленных данных
						return size;
					// Возвращаем значение по умолчанию
					return 0;
				}
				// Для потоковых протоколов данные туннеля принимает парсер фронта
				if(this->_version != proto::http::version_t::HTTP1_1)
					// Возвращаем результат отправки данных потоком
					return (this->_front->tunnel(buffer, size) ? size : 0);
				// Отправляем данные через туннель прокси-серверу
				return this->sendToProxy(buffer, size);
			// Если режим работы — пересылка
			} else {
				// Принимаем запросы пользователя для пересылки (конвейер)
				if(!this->_proxy.forward(buffer, size, this->_ctx))
					// Данные не приняты
					return 0;
				// Отправляем собранные запросы конвейера прокси-серверу
				this->sendRequest();
				// Возвращаем размер принятых данных
				return size;
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод отправки данных целевому узлу потоком сессии
 *
 * @param sid    номер потока сессии
 * @param buffer буфер данных для отправки
 * @param size   размер данных для отправки
 * @param fin    признак завершения потока
 * @return       количество байт данных, принятых к отправке
 *
 */
size_t awh::client::HttpProxy::send(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
	// Если туннель не несёт записи потоков — октеты уходят единственным потоком соединения
	if(!this->streamTunnel())
		// Возвращаем результат отправки октетов общим методом
		return this->send(buffer, size);
	// Если DNS-резолвер или клиент не находятся в рабочем состоянии — данные не отправлены
	if(!this->active())
		// Возвращаем значение по умолчанию
		return 0;
	// Если режим работы не туннель либо туннель ещё не установлен — данные не отправлены
	if((this->_ctx.mode != proto::http::proxy::client_t::mode_t::TUNNEL) || (this->_ctx.state != proto::http::proxy::client_t::state_t::COMPLETED))
		// Возвращаем значение по умолчанию
		return 0;
	// Проводное представление записи потока туннеля
	string wire = "";
	// Собираем запись потока туннеля
	proto::tunnel::encode(wire, sid, buffer, size, fin);
	// Если версия обмена с прокси потоковая — запись принимает фронт
	if(this->_version != proto::http::version_t::HTTP1_1)
		// Возвращаем размер принятых к отправке данных
		return (this->_front->tunnel(wire.data(), wire.size()) ? size : 0);
	// Возвращаем размер принятых к отправке данных
	return ((this->sendToProxy(wire.data(), wire.size()) == wire.size()) ? size : 0);
}
/**
 * @brief Метод объединения данных между клиентом и другим событием (заглушка для клиента HTTP-прокси)
 *
 * @return результат выполнения объединения
 *
 */
bool awh::client::HttpProxy::splice(const event::id_t, const event::direct_t) noexcept {
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод установки пропускной способности клиента
 *
 * @param limiting  режим ограничения пропускной способности клиента (egress или ingress)
 * @param bandwidth пропускная способность клиента для установки (например, "65536bps", "1280kbps", "100Mbps", "1Gbps", "10Gbps" или "auto")
 * @return          результат выполнения установки
 *
 */
bool awh::client::HttpProxy::bandwidth(const event::limiting_t limiting, string_view bandwidth) noexcept {
	// Переменная результата
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если идентификатор клиента установлен
		if(this->_id.eid > 0)
			// Устанавливаем пропускную способность клиента
			result = this->_unit->client.bandwidth(this->_id.eid, limiting, bandwidth);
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
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (limiting), bandwidth}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод активации/деактивации мультикаст группы (заглушка для клиента HTTP-прокси)
 *
 * @return результат выполнения установки
 *
 */
bool awh::client::HttpProxy::membership(const event::mode_t, string_view, string_view, const uint16_t) noexcept {
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод активации/деактивации мультикаст группы (заглушка для клиента HTTP-прокси)
 *
 * @return результат выполнения установки
 *
 */
bool awh::client::HttpProxy::membership(const event::mode_t, const net::addr_t *, const net::addr_t *, const uint16_t) noexcept {
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод установки контекста безопасности TLS к целевому хосту
 *
 * @param ctl идентификатор контекста безопасности TLS к целевому хосту
 * @return    результат выполнения установки
 *
 */
bool awh::client::HttpProxy::targetTLS(const tls::coder::id_t ctl) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active()){
		// Если идентификатор контекста безопасности установлен
		if(ctl > 0){
			// Устанавливаем идентификатор контекста безопасности TLS к цели
			this->_ctl = ctl;
			// Подписываемся на событие состояния TLS к цели
			tls::coder::io::on(this->_ctl, std::bind(&http_proxy_t::stateTargetTLS, this, _1, _2));
			// Подписываемся на событие ошибок TLS к цели
			tls::coder::io::on(this->_ctl, std::bind(&http_proxy_t::errorTargetTLS, this, _1, _2, _3));
			// Подписываемся на событие шифрования/дешифрования данных TLS к цели
			tls::coder::io::on(this->_ctl, std::bind(&http_proxy_t::processTargetTLS, this, _1, _2, _3, _4));
			// Возвращаем положительный результат
			return true;
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод установки токена доступа BEARER для авторизации на прокси
 *
 * @param token токен доступа для авторизации на прокси
 *
 */
void awh::client::HttpProxy::setToken(const string & token) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active())
		// Устанавливаем токен доступа для объекта клиента
		this->_proxy.setToken(token);
}
/**
 * @brief Метод установки параметров авторизации на прокси
 *
 * @param username имя пользователя для авторизации на прокси
 * @param password пароль пользователя для авторизации на прокси
 *
 */
void awh::client::HttpProxy::setUser(const string & username, const string & password) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active())
		// Устанавливаем параметры авторизации для объекта клиента
		this->_proxy.setUser(username, password);
}
/**
 * @brief Метод установки схемы авторизации на прокси
 *
 * @param type схема авторизации (NONE — выбор по вызову прокси)
 * @param hash алгоритм хэширования для схем Digest/HMAC
 *
 */
void awh::client::HttpProxy::scheme(const proto::http::auth_t::type_t type, const proto::http::auth_t::hash_t hash) noexcept {
	// Пока клиент не запущен
	if(!this->active())
		// Устанавливаем схему авторизации для объекта клиента
		this->_proxy.scheme(type, hash);
}
/**
 * @brief Метод установки транспорта соединения с целевым узлом
 *
 * @param type     тип сокета соединения с целевым узлом
 * @param protocol протокол транспорта соединения с целевым узлом
 *
 */
void awh::client::HttpProxy::targetTransport(const event::type_t type, const event::protocol_t protocol) noexcept {
	// Устанавливаем тип сокета соединения с целевым узлом
	this->_targetType = type;
	// Устанавливаем протокол транспорта соединения с целевым узлом
	this->_targetProtocol = protocol;
	// Очищаем накопитель записей потоков туннеля
	this->_frames.clear();
}
/**
 * @brief Метод получения версии HTTP обмена с прокси-сервером
 *
 * @return выбранная версия HTTP-протокола
 *
 */
awh::proto::http::version_t awh::client::HttpProxy::version() const noexcept {
	// Возвращаем выбранную версию HTTP обмена с прокси
	return this->_version;
}
/**
 * @brief Метод установки версии HTTP обмена с прокси-сервером
 *
 * @param version версия HTTP-протокола
 *
 */
void awh::client::HttpProxy::version(const proto::http::version_t version) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active()){
		// Устанавливаем версию HTTP обмена с прокси
		this->_version = version;
		// Выбираем протокольный фронт соответствующей версии
		if(version == proto::http::version_t::HTTP3)
			// Создаём фронт HTTP/3
			this->_front = make_unique <Http3> (* this);
		// Для HTTP/1.1 и HTTP/2 используется фронт HTTP/2
		else this->_front = make_unique <Http2> (* this);
	}
}
/**
 * @brief Метод установки режима превентивной авторизации на прокси
 *
 * @param mode флаг превентивной отправки учётных данных
 *
 */
void awh::client::HttpProxy::preemptive(const bool mode) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active())
		// Устанавливаем режим превентивной авторизации для объекта клиента
		this->_proxy.preemptive(mode);
}
/**
 * @brief Метод установки режима работы через прокси
 *
 * @param mode режим работы (TUNNEL — туннель CONNECT, FORWARD — пересылка запросов)
 *
 */
void awh::client::HttpProxy::mode(const proto::http::proxy::client_t::mode_t mode) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active())
		// Устанавливаем режим работы через прокси
		this->_ctx.mode = mode;
}
/**
 * @brief Метод установки конечной точки клиента
 *
 * @param attr параметры подключения для установки конечной точки
 * @return     результат выполнения установки конечной точки
 *
 */
bool awh::client::HttpProxy::endpoint(const net::attr_t * attr) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Если указатель на адрес конечной точки не пустой
			if(attr != nullptr){
				// Сбрасываем объект атрибутов конечной точки
				this->_endpoint.reset(nullptr);
				// Сбрасываем адрес целевого хоста в контексте обмена
				this->_ctx.host.reset(nullptr);
				/**
				 * Определяем тип полученного адреса
				 */
				switch(static_cast <uint8_t> (attr->type)){
					// Для типа FQDN
					case static_cast <uint8_t> (net::type_t::FQDN): {
						// Создаём объект параметров подключения конечной точки
						this->_endpoint = make_unique <net::attr_fqdn_t> ();
						// Устанавливаем тип параметров подключения конечной точки
						this->_endpoint->type = net::type_t::FQDN;
						// Устанавливаем полученный порт
						awh_cast <net::attr_fqdn_t *> (this->_endpoint.get())->port = awh_cast <const net::attr_fqdn_t *> (attr)->port;
						// Устанавливаем полученное доменное имя
						awh_cast <net::attr_fqdn_t *> (this->_endpoint.get())->domain = awh_cast <const net::attr_fqdn_t *> (attr)->domain;
					} break;
					// Для типа IPv4
					case static_cast <uint8_t> (net::type_t::IPV4): {
						// Получаем объект переданных атрибутов сетевого адреса
						const net::attr_net_t * source = awh_cast <const net::attr_net_t *> (attr);
						// Если в переданных атрибутах IP-адрес не установлен
						if(source->ip == nullptr)
							// Прерываем выполнение
							break;
						// Создаём объект параметров подключения конечной точки
						this->_endpoint = make_unique <net::attr_net_t> ();
						// Устанавливаем тип параметров подключения конечной точки
						this->_endpoint->type = net::type_t::IPV4;
						// Устанавливаем полученный порт
						awh_cast <net::attr_net_t *> (this->_endpoint.get())->port = source->port;
						// Создаём новый объект адреса IPv4
						awh_cast <net::attr_net_t *> (this->_endpoint.get())->ip = make_unique <net::addr_net_ipv4_t> ();
						// Устанавливаем полученный IP-адрес
						awh_cast <net::addr_net_ipv4_t *> (awh_cast <net::attr_net_t *> (this->_endpoint.get())->ip.get())->address = awh_cast <net::addr_net_ipv4_t *> (source->ip.get())->address;
					} break;
					// Для типа IPv6
					case static_cast <uint8_t> (net::type_t::IPV6): {
						// Получаем объект переданных атрибутов сетевого адреса
						const net::attr_net_t * source = awh_cast <const net::attr_net_t *> (attr);
						// Если в переданных атрибутах IP-адрес не установлен
						if(source->ip == nullptr)
							// Прерываем выполнение
							break;
						// Создаём объект параметров подключения конечной точки
						this->_endpoint = make_unique <net::attr_net_t> ();
						// Устанавливаем тип параметров подключения конечной точки
						this->_endpoint->type = net::type_t::IPV6;
						// Создаём новый объект адреса IPv6
						awh_cast <net::attr_net_t *> (this->_endpoint.get())->ip = make_unique <net::addr_net_ipv6_t> ();
						// Устанавливаем полученный порт
						awh_cast <net::attr_net_t *> (this->_endpoint.get())->port = source->port;
						// Устанавливаем полученный IP-адрес
						::memcpy(&awh_cast <net::addr_net_ipv6_t *> (awh_cast <net::attr_net_t *> (this->_endpoint.get())->ip.get())->address[0], &awh_cast <const net::addr_net_ipv6_t *> (source->ip.get())->address[0], 16);
					} break;
				}
				// Возвращаем результат наличия объекта атрибутов конечной точки
				return ((this->_endpoint != nullptr) && (this->_endpoint->type != net::type_t::NONE));
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод установки конечной точки клиента
 *
 * @param addr адрес хоста для установки
 * @param port порт хоста для установки
 * @return     результат выполнения установки конечной точки
 *
 */
bool awh::client::HttpProxy::endpoint(string_view addr, const uint16_t port) noexcept {
	// Если DNS-резолвер или клиент находятся в нерабочем состоянии
	if(!this->active()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Если адрес для установки конечной точки не пустой
			if(!addr.empty()){
				// Сбрасываем объект атрибутов конечной точки
				this->_endpoint.reset(nullptr);
				// Сбрасываем адрес целевого хоста в контексте обмена
				this->_ctx.host.reset(nullptr);
				// Разбираем IP-адрес
				if(this->_unit->addr.parse(addr)){
					/**
					 * Определяем тип полученного IP-адреса
					 */
					switch(static_cast <uint8_t> (this->_unit->addr.type())){
						// Для типа FQDN
						case static_cast <uint8_t> (net_addr_t::type_t::FQDN): {
							// Создаём объект параметров подключения конечной точки
							this->_endpoint = make_unique <net::attr_fqdn_t> ();
							// Устанавливаем тип параметров подключения конечной точки
							this->_endpoint->type = net::type_t::FQDN;
							// Устанавливаем полученный порт
							awh_cast <net::attr_fqdn_t *> (this->_endpoint.get())->port = port;
							// Устанавливаем полученное доменное имя хоста для подключения
							awh_cast <net::attr_fqdn_t *> (this->_endpoint.get())->domain = addr;
						} break;
						// Для типа IPv4
						case static_cast <uint8_t> (net_addr_t::type_t::IPV4): {
							// Создаём объект параметров подключения конечной точки
							this->_endpoint = make_unique <net::attr_net_t> ();
							// Устанавливаем тип параметров подключения конечной точки
							this->_endpoint->type = net::type_t::IPV4;
							// Устанавливаем полученный порт
							awh_cast <net::attr_net_t *> (this->_endpoint.get())->port = port;
							// Устанавливаем полученный IP-адрес
							awh_cast <net::attr_net_t *> (this->_endpoint.get())->ip = this->_unit->addr.source(net_addr_t::endian_t::LITTLE);
						} break;
						// Для типа IPv6
						case static_cast <uint8_t> (net_addr_t::type_t::IPV6): {
							// Создаём объект параметров подключения конечной точки
							this->_endpoint = make_unique <net::attr_net_t> ();
							// Устанавливаем тип параметров подключения конечной точки
							this->_endpoint->type = net::type_t::IPV6;
							// Устанавливаем полученный порт
							awh_cast <net::attr_net_t *> (this->_endpoint.get())->port = port;
							// Устанавливаем полученный IP-адрес
							awh_cast <net::attr_net_t *> (this->_endpoint.get())->ip = this->_unit->addr.source(net_addr_t::endian_t::LITTLE);
						} break;
					}
				// Если распарсить адрес не удалось, значит будем считать, что это FQDN
				} else {
					// Создаём объект параметров подключения конечной точки
					this->_endpoint = make_unique <net::attr_fqdn_t> ();
					// Устанавливаем тип параметров подключения конечной точки
					this->_endpoint->type = net::type_t::FQDN;
					// Устанавливаем полученный порт
					awh_cast <net::attr_fqdn_t *> (this->_endpoint.get())->port = port;
					// Устанавливаем полученное доменное имя хоста для подключения
					awh_cast <net::attr_fqdn_t *> (this->_endpoint.get())->domain = addr;
				}
				// Возвращаем результат наличия объекта атрибутов конечной точки
				return (this->_endpoint != nullptr);
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {addr, port}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Конструктор по умолчанию класса Пространство имён сервера
 *
 */
awh::client::HttpProxy::HttpProxy() noexcept :
 _plain(false), _frames{""}, _ctl(0),
 _targetType(event::type_t::STREAM),
 _targetProtocol(event::protocol_t::TCP),
 _version(proto::http::version_t::HTTP1_1),
 _front(make_unique <Http2> (* this)), _endpoint(nullptr) {
	// Подписываем кодек на выдачу признака завершения ответа прикладному обмену
	this->_proxy.on(proto::http::proxy::client_t::completed_callback_t([this]() noexcept {
		// Вызываем функцию обратного вызова завершения ответа
		this->_callback.call <void ()> ("completed");
	}));
	// Подписываем кодек на выдачу трейлеров ответа прокси прикладному обмену
	this->_proxy.on(proto::http::proxy::client_t::trailer_callback_t([this](const vector <pair <string, string>> & trailers) noexcept {
		// Вызываем функцию обратного вызова готовности трейлеров ответа
		this->_callback.call <void (const vector <pair <string, string>> &)> ("trailer", trailers);
	}));
	// Подписываем кодек на выдачу тела ответа прокси прикладному обмену
	this->_proxy.on(proto::http::parser_http_t::data_callback_t([this](const uint32_t, const void * buffer, const size_t size, const bool) noexcept -> bool {
		// Вызываем функцию обратного вызова чтения данных
		this->_callback.call <void (const uint8_t *, const size_t)> ("read", static_cast <const uint8_t *> (buffer), size);
		// Продолжаем разбор
		return true;
	}));
	// Подписываем кодек на выдачу головы ответа прокси прикладному обмену
	this->_proxy.on(proto::http::proxy::client_t::response_callback_t([this](const uint16_t code, const vector <pair <string, string>> & headers) noexcept {
		// Вызываем функцию обратного вызова готовности головы ответа
		this->_callback.call <void (const uint16_t, const vector <pair <string, string>> &)> ("response", code, headers);
	}));
}
/**
 * @brief Конструктор класса Пространство имён сервера с заданными параметрами
 *
 * @param dns объект DNS-резолвера
 *
 */
awh::client::HttpProxy::HttpProxy(unit::dns_t * dns) noexcept :
 client_t(dns), _plain(false), _frames{""}, _ctl(0),
 _targetType(event::type_t::STREAM),
 _targetProtocol(event::protocol_t::TCP),
 _version(proto::http::version_t::HTTP1_1),
 _front(make_unique <Http2> (* this)), _endpoint(nullptr) {
	// Подписываем кодек на выдачу признака завершения ответа прикладному обмену
	this->_proxy.on(proto::http::proxy::client_t::completed_callback_t([this]() noexcept {
		// Вызываем функцию обратного вызова завершения ответа
		this->_callback.call <void ()> ("completed");
	}));
	// Подписываем кодек на выдачу трейлеров ответа прокси прикладному обмену
	this->_proxy.on(proto::http::proxy::client_t::trailer_callback_t([this](const vector <pair <string, string>> & trailers) noexcept {
		// Вызываем функцию обратного вызова готовности трейлеров ответа
		this->_callback.call <void (const vector <pair <string, string>> &)> ("trailer", trailers);
	}));
	// Подписываем кодек на выдачу тела ответа прокси прикладному обмену
	this->_proxy.on(proto::http::parser_http_t::data_callback_t([this](const uint32_t, const void * buffer, const size_t size, const bool) noexcept -> bool {
		// Вызываем функцию обратного вызова чтения данных
		this->_callback.call <void (const uint8_t *, const size_t)> ("read", static_cast <const uint8_t *> (buffer), size);
		// Продолжаем разбор
		return true;
	}));
	// Подписываем кодек на выдачу головы ответа прокси прикладному обмену
	this->_proxy.on(proto::http::proxy::client_t::response_callback_t([this](const uint16_t code, const vector <pair <string, string>> & headers) noexcept {
		// Вызываем функцию обратного вызова готовности головы ответа
		this->_callback.call <void (const uint16_t, const vector <pair <string, string>> &)> ("response", code, headers);
	}));
}
/**
 * @brief Конструктор класса клиента HTTP-прокси с заданными параметрами
 *
 * @param ctl идентификатор контекста безопасности TLS к прокси-серверу
 *
 */
awh::client::HttpProxy::HttpProxy(const tls::coder::id_t ctl) noexcept :
 client_t(ctl), _plain(false), _frames{""}, _ctl(0),
 _targetType(event::type_t::STREAM),
 _targetProtocol(event::protocol_t::TCP),
 _version(proto::http::version_t::HTTP1_1),
 _front(make_unique <Http2> (* this)), _endpoint(nullptr) {
	// Подписываем кодек на выдачу признака завершения ответа прикладному обмену
	this->_proxy.on(proto::http::proxy::client_t::completed_callback_t([this]() noexcept {
		// Вызываем функцию обратного вызова завершения ответа
		this->_callback.call <void ()> ("completed");
	}));
	// Подписываем кодек на выдачу трейлеров ответа прокси прикладному обмену
	this->_proxy.on(proto::http::proxy::client_t::trailer_callback_t([this](const vector <pair <string, string>> & trailers) noexcept {
		// Вызываем функцию обратного вызова готовности трейлеров ответа
		this->_callback.call <void (const vector <pair <string, string>> &)> ("trailer", trailers);
	}));
	// Подписываем кодек на выдачу тела ответа прокси прикладному обмену
	this->_proxy.on(proto::http::parser_http_t::data_callback_t([this](const uint32_t, const void * buffer, const size_t size, const bool) noexcept -> bool {
		// Вызываем функцию обратного вызова чтения данных
		this->_callback.call <void (const uint8_t *, const size_t)> ("read", static_cast <const uint8_t *> (buffer), size);
		// Продолжаем разбор
		return true;
	}));
	// Подписываем кодек на выдачу головы ответа прокси прикладному обмену
	this->_proxy.on(proto::http::proxy::client_t::response_callback_t([this](const uint16_t code, const vector <pair <string, string>> & headers) noexcept {
		// Вызываем функцию обратного вызова готовности головы ответа
		this->_callback.call <void (const uint16_t, const vector <pair <string, string>> &)> ("response", code, headers);
	}));
}
/**
 * @brief Конструктор класса клиента HTTP-прокси с заданными параметрами
 *
 * @param ctl идентификатор контекста безопасности TLS к прокси-серверу
 * @param dns объект DNS-резолвера
 *
 */
awh::client::HttpProxy::HttpProxy(const tls::coder::id_t ctl, unit::dns_t * dns) noexcept :
 client_t(ctl, dns), _plain(false), _frames{""}, _ctl(0),
 _targetType(event::type_t::STREAM),
 _targetProtocol(event::protocol_t::TCP),
 _version(proto::http::version_t::HTTP1_1),
 _front(make_unique <Http2> (* this)), _endpoint(nullptr) {
	// Подписываем кодек на выдачу признака завершения ответа прикладному обмену
	this->_proxy.on(proto::http::proxy::client_t::completed_callback_t([this]() noexcept {
		// Вызываем функцию обратного вызова завершения ответа
		this->_callback.call <void ()> ("completed");
	}));
	// Подписываем кодек на выдачу трейлеров ответа прокси прикладному обмену
	this->_proxy.on(proto::http::proxy::client_t::trailer_callback_t([this](const vector <pair <string, string>> & trailers) noexcept {
		// Вызываем функцию обратного вызова готовности трейлеров ответа
		this->_callback.call <void (const vector <pair <string, string>> &)> ("trailer", trailers);
	}));
	// Подписываем кодек на выдачу тела ответа прокси прикладному обмену
	this->_proxy.on(proto::http::parser_http_t::data_callback_t([this](const uint32_t, const void * buffer, const size_t size, const bool) noexcept -> bool {
		// Вызываем функцию обратного вызова чтения данных
		this->_callback.call <void (const uint8_t *, const size_t)> ("read", static_cast <const uint8_t *> (buffer), size);
		// Продолжаем разбор
		return true;
	}));
	// Подписываем кодек на выдачу головы ответа прокси прикладному обмену
	this->_proxy.on(proto::http::proxy::client_t::response_callback_t([this](const uint16_t code, const vector <pair <string, string>> & headers) noexcept {
		// Вызываем функцию обратного вызова готовности головы ответа
		this->_callback.call <void (const uint16_t, const vector <pair <string, string>> &)> ("response", code, headers);
	}));
}
/**
 * @brief Деструктор класса Пространство имён сервера
 *
 */
awh::client::HttpProxy::~HttpProxy() noexcept = default;

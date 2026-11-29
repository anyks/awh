/**
 * @file proxy.cpp
 * @date 2026-11-28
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
 * @brief Реализация сервера HTTP-прокси — авторизация клиентов,
 *        установка исходящих соединений методом CONNECT и двунаправленная
 *        перекачка данных туннеля между клиентом и целевым узлом
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <cstring>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <sys/fmk.hpp>
#include <sys/log.hpp>
#include <server/http/proxy.hpp>
#include <client/socks5.hpp>
#include <client/http/proxy.hpp>

/**
 * Подключаем внутренний заголовочный файл
 */
#include "../../net/internal/eth.inc"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Используем пространство имён placeholders
 */
using namespace placeholders;

/**
 * @brief Конструктор
 *
 */
awh::server::HttpProxy::Callbacks::Callbacks() noexcept :
 checkToken(nullptr), extractKey(nullptr),
 extractPass(nullptr), checkUser(nullptr) {}

/**
 * @brief Конструктор
 *
 */
awh::server::HttpProxy::Peer::Peer() noexcept :
 upAnswer(false), upForward(false), upChunked(false),
 port(0), eid(0), did(0), host{""}, upTrailers{""},
 upstream(nullptr), resolver(nullptr), module(nullptr) {}

/**
 * @brief Метод завершения клиента вышестоящего прокси пира
 *
 * @param peer параметры пира с фасадом клиента вышестоящего прокси
 *
 */
void awh::server::HttpProxy::dropUpstream(peer_t & peer) noexcept {
	// Если фасад клиента вышестоящего прокси создан
	if(peer.upstream != nullptr){
		// Останавливаем событие клиента вышестоящего прокси
		peer.upstream->stop();
		// Создаём запись отложенного разрушения соединения вышестоящего прокси
		peer_t retired;
		// Переносим резолвер соединения в запись отложенного разрушения
		retired.resolver = ::move(peer.resolver);
		// Переносим фасад клиента в запись отложенного разрушения
		retired.upstream = ::move(peer.upstream);
		// Добавляем соединение в список отложенного разрушения
		this->_retired.push_back(::move(retired));
	}
}
/**
 * @brief Метод удаления связи DNS-запроса с пиром
 *
 * @param did идентификатор DNS-запроса
 *
 */
void awh::server::HttpProxy::dropResolve(const unit::dns_t::id_t did) noexcept {
	// Ищем идентификатор DNS-запроса в списке сопоставления
	auto entry = this->_resolves.find(did);
	// Если идентификатор DNS-запроса найден
	if(entry != this->_resolves.end())
		// Удаляем связь DNS-резолвера и идентификатора пира
		this->_resolves.erase(entry);
}
/**
 * @brief Метод обслуживания разобранного запроса пира
 *
 * @param eid  идентификатор пира
 * @param peer параметры пира с разобранным запросом
 *
 */
void awh::server::HttpProxy::serveRequest(const event::id_t eid, peer_t & peer) noexcept {
	// Если авторизация клиентов на прокси настроена
	if(this->_scheme != http::auth_t::type_t::NONE){
		// Если учётные данные запроса не прошли проверку
		if(!peer.module->authorize(peer.ctx)){
			// Собираем ответ 407 с вызовом авторизации
			peer.module->challenge(peer.ctx);
			// Отправляем вызов авторизации, сохраняя соединение пира
			this->sendAnswer(eid, peer, false);
			// Вызываем функцию обратного вызова на событие аутентификации клиента
			this->_callback.call <void (const event::id_t, const bool)> ("auth", eid, false);
			// Выходим из функции
			return;
		}
		// Вызываем функцию обратного вызова на событие аутентификации клиента
		this->_callback.call <void (const event::id_t, const bool)> ("auth", eid, true);
	}
	// Сохраняем имя узла адресата для исходящего соединения
	peer.host = peer.ctx.host;
	// Порт адресата по умолчанию зависит от режима: туннель CONNECT — 443, пересылка FORWARD — 80
	const uint16_t defport = ((peer.ctx.mode == http::proxy::server_t::mode_t::FORWARD) ? static_cast <uint16_t> (80) : static_cast <uint16_t> (443));
	// Сохраняем порт адресата (явный порт запроса либо порт по умолчанию для режима)
	peer.port = ((peer.ctx.port != 0) ? peer.ctx.port : defport);
	// Получаем семейство адресов для подключения к целевому узлу
	const event::family_t family = this->_unit->server.family(eid);
	/**
	 * Определяем тип имени узла адресата
	 */
	switch(static_cast <uint8_t> (this->_unit->addr.host(peer.host))){
		// Если адресат является литералом IPv4
		case static_cast <uint8_t> (net::type_t::IPV4):
		// Если адресат является литералом IPv6
		case static_cast <uint8_t> (net::type_t::IPV6):
			// Открываем исходящее соединение по литералу адреса
			this->openTarget(eid, peer, family, nullptr);
		break;
		// Если адресат является доменным именем
		default: {
			// Если DNS-резолвер не установлен или не находится в рабочем состоянии
			if((this->_dns.client == nullptr) || !this->_dns.client->working()){
				// Собираем ответ о недоступности целевого узла
				peer.module->failure(peer.ctx, 502);
				// Отправляем ответ и закрываем пира
				this->sendAnswer(eid, peer, true);
				// Выходим из функции
				return;
			}
			// Создаём идентификатор резолвера для текущего пира
			peer.did = this->_dns.client->issue();
			// Добавляем связь DNS-резолвера и идентификатора пира
			auto ret = this->_resolves.emplace(peer.did, eid);
			// Если резолвинг доменного имени не выполнен
			if(!this->_dns.client->resolve(ret.first->first, family, peer.host, this->_dns.alive.load(std::memory_order_acquire))){
				// Удаляем связь DNS-резолвера и идентификатора пира
				this->dropResolve(ret.first->first);
				// Обнуляем идентификатор DNS-резолвера
				peer.did = 0;
				// Собираем ответ о недоступности целевого узла
				peer.module->failure(peer.ctx, 502);
				// Отправляем ответ и закрываем пира
				this->sendAnswer(eid, peer, true);
			}
		} break;
	}
}
/**
 * @brief Метод выдачи пересылаемого ответа клиенту в режиме FORWARD
 *
 * @param eid  идентификатор пира
 * @param peer параметры пира с разобранным ответом целевого узла
 *
 */
void awh::server::HttpProxy::forwardAnswer(const event::id_t eid, peer_t & peer) noexcept {
	// Помечаем ответ через вышестоящий прокси выданным клиенту пира
	peer.upAnswer = true;
	// Если целевой узел переключил протокол (101) — устанавливаем туннель, сохраняя соединение цели
	if((peer.ctx.mode == http::proxy::server_t::mode_t::TUNNEL) && (peer.ctx.code == 101)){
		// Собираем ответ 101 Switching Protocols клиенту
		if(peer.module->switchProtocol(peer.ctx)){
			// Отправляем ответ переключения протокола клиенту, не закрывая пира
			if(this->sendAnswer(eid, peer, false)){
				// Если соединение цели идёт через вышестоящий прокси — туннель перекачивается в пространстве пользователя
				if(peer.upstream != nullptr)
					// Вызываем функцию обратного вызова на событие успешного подключения
					this->_callback.call <void (const event::id_t, const event::id_t, const bool)> ("connect", static_cast <event::id_t> (this->_id.eid), eid, true);
				// Если объединение событий пира и исходящего клиента не выполнено
				else if(!this->_unit->server.splice(eid, peer.eid) || !this->_unit->server.splice(peer.eid, eid)) {
					// Удаляем исходящего клиента целевого узла
					this->_client.destroy(peer.eid);
					// Удаляем связь между исходящим клиентом и пиром
					this->_clients.erase(peer.eid);
					// Обнуляем идентификатор исходящего клиента пира
					peer.eid = 0;
					// Удаляем подключённого пира
					this->_unit->server.destroy(eid);
				// Если объединение событий пира и исходящего клиента выполнено
				} else
					// Вызываем функцию обратного вызова на событие успешного подключения
					this->_callback.call <void (const event::id_t, const event::id_t, const bool)> ("connect", static_cast <event::id_t> (this->_id.eid), eid, true);
			}
		// Если ответ 101 не собран — выдаём ответ о недоступности целевого узла
		} else {
			// Собираем ответ о недоступности целевого узла
			peer.module->failure(peer.ctx, 502);
			// Отправляем ответ и закрываем пира
			this->sendAnswer(eid, peer, true);
		}
		// Выходим из функции (соединение цели сохраняется для туннеля)
		return;
	}
	// Сохраняем идентификатор исходящего клиента целевого узла до возможного удаления пира
	const event::id_t origin = peer.eid;
	// Если ответ целевого узла разобран полностью
	if(peer.ctx.state == http::proxy::server_t::state_t::COMPLETED){
		// Собираем пересылаемый ответ клиенту из ответа целевого узла
		peer.module->response(peer.ctx, peer.ctx.code, peer.ctx.headers, peer.ctx.body, peer.ctx.trailers);
	// Если ответ целевого узла не собран
	} else
		// Собираем ответ о недоступности целевого узла
		peer.module->failure(peer.ctx, 502);
	// Отправляем ответ клиенту; закрываем пира, если модуль отметил соединение закрытым
	this->sendAnswer(eid, peer, (peer.ctx.state == http::proxy::server_t::state_t::BROKEN));
	// Если исходящий клиент целевого узла создан — завершаем одноразовое соединение
	if(origin != 0){
		// Удаляем исходящего клиента целевого узла
		this->_client.destroy(origin);
		// Удаляем связь между исходящим клиентом и пиром
		this->_clients.erase(origin);
		// Обнуляем идентификатор исходящего клиента пира
		peer.eid = 0;
	// Если соединение цели идёт через вышестоящий прокси — останавливаем его без разрушения фасада
	} else if(peer.upstream != nullptr)
		// Останавливаем клиента вышестоящего прокси (разрушение отложено до безопасного момента)
		peer.upstream->stop();
	// Если модуль выдал следующий запрос конвейера — обслуживаем его
	if(peer.ctx.state == http::proxy::server_t::state_t::REQUEST)
		// Обслуживаем следующий разобранный запрос пира
		this->serveRequest(eid, peer);
}
/**
 * @brief Метод отправки собранного ответа прокси-клиенту
 *
 * @param eid      идентификатор пира
 * @param peer     параметры пира с собранным ответом модуля
 * @param dropPeer закрыть пира после отправки ответа об ошибке
 * @return         результат отправки ответа
 *
 */
bool awh::server::HttpProxy::sendAnswer(const event::id_t eid, peer_t & peer, const bool dropPeer) noexcept {
	// Размер буфера данных ответа
	size_t size = 0;
	// Буфер данных ответа
	uint8_t * buffer = nullptr;
	// Если извлечение буфера данных ответа не выполнено
	if(!peer.module->buffer(&buffer, size, peer.ctx)){
		// Если требуется закрыть пира после ответа об ошибке
		if(dropPeer)
			// Удаляем подключённого пира
			this->_unit->server.destroy(eid);
		// Возвращаем отрицательный результат
		return false;
	}
	// Отправляем ответ прокси-клиенту
	const size_t sent = this->_unit->server.send(eid, buffer, size);
	// Потребляем отправленные байты ответа в модуле
	peer.module->consume(size);
	// Если отправка ответа прокси-клиенту не выполнена
	if(sent != size){
		// Удаляем подключённого пира
		this->_unit->server.destroy(eid);
		// Возвращаем отрицательный результат
		return false;
	}
	// Если требуется закрыть пира после ответа об ошибке
	if(dropPeer)
		// Удаляем подключённого пира
		this->_unit->server.destroy(eid);
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод открытия исходящего соединения к целевому узлу
 *
 * @param eid    идентификатор пира
 * @param peer   параметры пира
 * @param family семейство адресов исходящего соединения
 * @param addr   адрес целевого узла (nullptr — использовать литерал host)
 *
 */
void awh::server::HttpProxy::openTarget(const event::id_t eid, peer_t & peer, const event::family_t family, const net::addr_t * addr) noexcept {
	// Если исходящие соединения идут через вышестоящий прокси
	if(this->_upstream != upstream_t::NONE){
		// Открываем соединение через фасад клиента вышестоящего прокси
		this->openUpstream(eid, peer, family, addr);
		// Выходим из функции
		return;
	}
	// Создаём исходящего клиента для подключения к целевому узлу
	peer.eid = this->_client.issue(family, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем опции события исходящего клиента
	if(this->_client.setOptions(peer.eid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY)){
		// Извлекаем сетевой интерфейс пира для подключения к целевому узлу
		const string & iface = this->_unit->server.getIface(eid);
		// Устанавливаем интерфейс для подключения к целевому узлу
		if(this->_client.setIface(peer.eid, iface)){
			// Устанавливаем адрес целевого узла: разрешённый адрес либо литерал имени узла
			const bool target = ((addr != nullptr) ? this->_client.setTarget(peer.eid, addr) : this->_client.setTarget(peer.eid, peer.host));
			// Если адрес и порт целевого узла установлены
			if(target && this->_client.setTargetPort(peer.eid, peer.port)){
				// Получаем идентификатор функции обратного вызова готовности
				const callback_t::id_t fid = this->_callback.id("ready");
				// Если функция обратного вызова готовности установлена
				if(this->_callback.is(fid)){
					// Получаем адрес для подключения к целевому узлу
					const string & address = this->_client.getTarget(peer.eid);
					// Вызываем функцию обратного вызова готовности
					this->_callback.call <void (const event::id_t, const event::family_t, const string &, const string &)> (fid, eid, family, address, address);
				}
				// Вызываем функцию обратного вызова на событие разрешения подключения
				this->_callback.call <void (const event::id_t, const event::id_t)> ("accept", static_cast <event::id_t> (this->_id.eid), eid);
				// Если фиксация настроек события исходящего клиента выполнена
				if(this->_client.commit(peer.eid)){
					// Если подключение к целевому узлу выполнено
					if(this->_client.connect(peer.eid)){
						// Если запуск события исходящего клиента не выполнен
						if(!this->_client.launch(peer.eid)){
							// Если функция обратного вызова ошибок не установлена
							if(!this->_callback.is("error")){
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("Creating client for peer ID=%u is failed", __PRETTY_FUNCTION__, {eid, family}, log::flag_t::WARNING, eid);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("Creating client for peer ID=%u is failed", log::flag_t::WARNING, eid);
								#endif
							}
						// Если запуск события исходящего клиента выполнен
						} else {
							// Получаем опции события исходящего клиента
							uint16_t options = this->_client.getOptions(peer.eid);
							// Если опция AUTO_RECONNECT установлена
							if(options & event::options::AUTO_RECONNECT){
								// Сбрасываем опцию AUTO_RECONNECT для события исходящего клиента
								options &= ~event::options::AUTO_RECONNECT;
								// Устанавливаем опции события исходящего клиента
								this->_client.setOptions(peer.eid, options);
							}
							// Добавляем связь между исходящим клиентом и пиром, которому он принадлежит
							this->_clients.emplace(peer.eid, eid);
							// Выходим из функции
							return;
						}
					// Если подключение к целевому узлу не выполнено
					} else {
						// Если функция обратного вызова ошибок не установлена
						if(!this->_callback.is("error")){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("Connection to the target \"%s:%u\" is failed", __PRETTY_FUNCTION__, {eid, family}, log::flag_t::WARNING, this->_client.getTarget(peer.eid).c_str(), peer.port);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("Connection to the target \"%s:%u\" is failed", log::flag_t::WARNING, this->_client.getTarget(peer.eid).c_str(), peer.port);
							#endif
						}
					}
				// Если фиксация настроек события исходящего клиента не выполнена
				} else {
					// Если функция обратного вызова ошибок не установлена
					if(!this->_callback.is("error")){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("Client parameters were not committed for peer ID=%u", __PRETTY_FUNCTION__, {eid, family}, log::flag_t::WARNING, eid);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("Client parameters were not committed for peer ID=%u", log::flag_t::WARNING, eid);
						#endif
					}
				}
			}
		}
	}
	// Если исходящий клиент был создан — удаляем его
	if(peer.eid != 0){
		// Удаляем исходящего клиента
		this->_client.destroy(peer.eid);
		// Обнуляем идентификатор исходящего клиента
		peer.eid = 0;
	}
	// Собираем ответ о недоступности целевого узла
	peer.module->failure(peer.ctx, 502);
	// Отправляем ответ и закрываем пира
	this->sendAnswer(eid, peer, true);
}
/**
 * @brief Метод открытия соединения через вышестоящий прокси
 *
 * @param eid    идентификатор пира
 * @param peer   параметры пира
 * @param family семейство адресов исходящего соединения
 * @param addr   адрес целевого узла (nullptr — использовать литерал host)
 *
 */
void awh::server::HttpProxy::openUpstream(const event::id_t eid, peer_t & peer, const event::family_t family, const net::addr_t * addr) noexcept {
	// Если за пиром уже закреплён клиент вышестоящего прокси
	if(peer.upstream != nullptr){
		// Останавливаем событие прежнего клиента вышестоящего прокси
		peer.upstream->stop();
		// Создаём запись отложенного разрушения прежнего соединения
		peer_t retired;
		// Переносим резолвер прежнего соединения в запись отложенного разрушения
		retired.resolver = ::move(peer.resolver);
		// Переносим фасад прежнего клиента в запись отложенного разрушения
		retired.upstream = ::move(peer.upstream);
		// Добавляем прежнее соединение в список отложенного разрушения
		this->_retired.push_back(::move(retired));
	}
	// Вычисляем строковый литерал адреса целевого узла для конечной точки туннеля
	string target = peer.host;
	// Если адрес целевого узла разрешён DNS-резолвером
	if(addr != nullptr){
		// Устанавливаем разрешённый адрес в конвертер представлений
		this->_unit->addr.source(addr);
		// Получаем строковый литерал разрешённого адреса
		target = static_cast <string> (this->_unit->addr);
	}
	// Создаём собственный DNS-резолвер соединения через вышестоящий прокси
	peer.resolver = make_unique <unit::dns_t> (family);
	/**
	 * Создаём фасад клиента вышестоящего прокси по настроенному типу
	 */
	switch(static_cast <uint8_t> (this->_upstream)){
		// Если цепочка идёт через вышестоящий прокси SOCKS5
		case static_cast <uint8_t> (upstream_t::SOCKS5): {
			// Создаём фасад клиента SOCKS5 на собственном резолвере пира
			auto client = make_unique <client::socks5_t> (peer.resolver.get());
			// Устанавливаем конечную точку туннеля: целевой узел за вышестоящим прокси
			client->endpoint(target, peer.port);
			// Если учётные данные для вышестоящего прокси заданы
			if(!this->_upstreamUser.empty())
				// Устанавливаем пару имя/пароль для авторизации на вышестоящем прокси
				client->setUser(this->_upstreamUser, this->_upstreamPass);
			// Закрепляем фасад клиента SOCKS5 за пиром
			peer.upstream = ::move(client);
		} break;
		// Если цепочка идёт через вышестоящий HTTP-прокси
		default: {
			// Создаём фасад клиента HTTP-прокси на собственном резолвере пира
			auto client = make_unique <client::http_proxy_t> (peer.resolver.get());
			// Если запрос клиента требует пересылки обычного HTTP-запроса
			if(peer.ctx.mode == http::proxy::server_t::mode_t::FORWARD)
				// Устанавливаем режим пересылки запросов через вышестоящий прокси
				client->mode(http::proxy::client_t::mode_t::FORWARD);
			// Устанавливаем конечную точку туннеля: целевой узел за вышестоящим прокси
			client->endpoint(target, peer.port);
			// Если учётные данные для вышестоящего прокси заданы
			if(!this->_upstreamUser.empty())
				// Устанавливаем пару имя/пароль для авторизации на вышестоящем прокси
				client->setUser(this->_upstreamUser, this->_upstreamPass);
			// Закрепляем фасад клиента HTTP-прокси за пиром
			peer.upstream = ::move(client);
		} break;
	}
	// Сбрасываем признак выдачи ответа через вышестоящий прокси
	peer.upAnswer = false;
	// Сбрасываем признак кадрирования тела ответа механизмом chunked
	peer.upChunked = false;
	// Помечаем пересылку через вышестоящий HTTP-прокси в режиме FORWARD
	peer.upForward = ((this->_upstream == upstream_t::HTTP) && (peer.ctx.mode == http::proxy::server_t::mode_t::FORWARD));
	// Очищаем накопленные трейлеры ответа вышестоящего прокси
	peer.upTrailers.clear();
	// Создаём событие клиента вышестоящего прокси потокового транспорта поверх TCP
	peer.upstream->init(family, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем опции события клиента вышестоящего прокси
	peer.upstream->setOptions(event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY);
	// Извлекаем сетевой интерфейс пира для подключения к вышестоящему прокси
	const string & iface = this->_unit->server.getIface(eid);
	// Устанавливаем интерфейс для подключения к вышестоящему прокси
	peer.upstream->setIface(iface);
	// Устанавливаем адрес вышестоящего прокси
	peer.upstream->setTarget(this->_upstreamHost);
	// Устанавливаем порт вышестоящего прокси
	peer.upstream->setTargetPort(this->_upstreamPort);
	// Получаем идентификатор функции обратного вызова готовности
	const callback_t::id_t fid = this->_callback.id("ready");
	// Если функция обратного вызова готовности установлена
	if(this->_callback.is(fid))
		// Вызываем функцию обратного вызова готовности
		this->_callback.call <void (const event::id_t, const event::family_t, const string &, const string &)> (fid, eid, family, this->_upstreamHost, this->_upstreamHost);
	// Вызываем функцию обратного вызова на событие разрешения подключения
	this->_callback.call <void (const event::id_t, const event::id_t)> ("accept", static_cast <event::id_t> (this->_id.eid), eid);
	// Устанавливаем функцию обратного вызова на событие установки туннеля через вышестоящий прокси
	peer.upstream->on <void (const bool)> ("connect", &server::http_proxy_t::connectUpstream, this, eid, peer.upstream.get(), _1);
	// Устанавливаем функцию обратного вызова на событие изменения состояния клиента вышестоящего прокси
	peer.upstream->on <void (const event::status_t)> ("state", &server::http_proxy_t::statusUpstream, this, eid, peer.upstream.get(), _1);
	// Устанавливаем функцию обратного вызова на событие получения данных от вышестоящего прокси
	peer.upstream->on <void (const uint8_t *, const size_t)> ("read", &server::http_proxy_t::readUpstream, this, eid, peer.upstream.get(), _1, _2);
	// Устанавливаем функцию обратного вызова на событие готовности головы ответа вышестоящего HTTP-прокси
	peer.upstream->on <void (const uint16_t, const vector <pair <string, string>> &)> ("response", &server::http_proxy_t::responseUpstream, this, eid, peer.upstream.get(), _1, _2);
	// Устанавливаем функцию обратного вызова на событие готовности трейлеров ответа вышестоящего HTTP-прокси
	peer.upstream->on <void (const vector <pair <string, string>> &)> ("trailer", &server::http_proxy_t::trailerUpstream, this, eid, peer.upstream.get(), _1);
	// Устанавливаем функцию обратного вызова на событие завершения ответа вышестоящего HTTP-прокси
	peer.upstream->on <void ()> ("completed", &server::http_proxy_t::completedUpstream, this, eid, peer.upstream.get());
	// Устанавливаем функцию обратного вызова на событие ошибок клиента вышестоящего прокси
	peer.upstream->on <void (const event::error_t, const string &)> ("error", &server::http_proxy_t::errorUpstream, this, eid, _1, _2);
	// Устанавливаем функцию обратного вызова на событие истечения таймаута клиента вышестоящего прокси
	peer.upstream->on <bool (const event::action_t, const uint32_t)> ("timeout", &server::http_proxy_t::timeoutUpstream, this, eid, _1, _2);
	// Запускаем клиента вышестоящего прокси (подключение выполняется фасадом на статусе LAUNCHED)
	peer.upstream->start();
}
/**
 * @brief Метод обработки событий подключения клиента к удалённому серверу
 *
 * @param eid идентификатор исходящего клиента
 * @param ok  результат подключения
 *
 */
void awh::server::HttpProxy::connectClient(const event::id_t eid, const bool ok) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или сервер находится в рабочем состоянии
	if(this->_dns.client != nullptr ? this->_dns.client->working() : (this->_unit != nullptr ? this->_unit->server.working() : false)){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Ищем идентификатор исходящего клиента в списке сопоставления с пирами
			auto entry = this->_clients.find(eid);
			// Если идентификатор исходящего клиента найден
			if(entry != this->_clients.end()){
				// Ищем пира, которому принадлежит исходящий клиент
				auto linked = this->_peers.find(entry->second);
				// Если пир найден в списке активных пиров
				if(linked != this->_peers.end()){
					// Если подключение к целевому узлу не выполнено
					if(!ok){
						// Собираем ответ о недоступности целевого узла
						linked->second.module->failure(linked->second.ctx, 502);
						// Отправляем ответ и закрываем пира
						this->sendAnswer(entry->second, linked->second, true);
						// Если исходящий клиент был создан
						if(linked->second.eid != 0){
							// Удаляем исходящего клиента
							this->_client.destroy(linked->second.eid);
							// Обнуляем идентификатор исходящего клиента
							linked->second.eid = 0;
						}
						// Удаляем связь между исходящим клиентом и пиром
						this->_clients.erase(entry);
						// Выходим из функции
						return;
					}
					// Если запрос клиента требует пересылки обычного HTTP-запроса
					if(linked->second.ctx.mode == http::proxy::server_t::mode_t::FORWARD){
						// Буфер собранного запроса к целевому узлу в origin-form
						string request = "";
						// Если запрос к целевому узлу собран
						if(linked->second.module->forwardRequest(linked->second.ctx, request)){
							// Отправляем запрос целевому узлу
							this->_client.send(linked->second.eid, request.data(), request.size());
							// Вызываем функцию обратного вызова на событие успешного подключения
							this->_callback.call <void (const event::id_t, const event::id_t, const bool)> ("connect", static_cast <event::id_t> (this->_id.eid), entry->second, true);
						// Если запрос к целевому узлу не собран
						} else
							// Выдаём ответ о недоступности целевого узла и завершаем соединение
							this->forwardAnswer(entry->second, linked->second);
						// Выходим из функции
						return;
					}
					// Собираем успешный ответ на запрос CONNECT и устанавливаем туннель
					if(linked->second.module->established(linked->second.ctx)){
						// Если отправка ответа прокси-клиенту не выполнена
						if(!this->sendAnswer(entry->second, linked->second, false)){
							// Удаляем подключённого пира
							this->_unit->server.destroy(entry->second);
							// Выходим из функции
							return;
						}
						// Если объединение событий пира и исходящего клиента не выполнено
						if(!this->_unit->server.splice(entry->second, linked->second.eid) || !this->_unit->server.splice(linked->second.eid, entry->second)){
							// Если функция обратного вызова ошибок не установлена
							if(!this->_callback.is("error")){
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("Splicing tunnel for peer ID=%u is failed", __PRETTY_FUNCTION__, {eid, ok}, log::flag_t::WARNING, entry->second);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("Splicing tunnel for peer ID=%u is failed", log::flag_t::WARNING, entry->second);
								#endif
							}
							// Удаляем подключённого пира
							this->_unit->server.destroy(entry->second);
						// Если объединение событий пира и исходящего клиента выполнено
						} else {
							// Если накоплены ранние данные туннеля — пересылаем их целевому узлу
							if(!linked->second.rx.empty()){
								// Отправляем ранние данные туннеля целевому узлу
								this->_client.send(linked->second.eid, linked->second.rx.data(), linked->second.rx.size());
								// Очищаем буфер накопления ранних данных туннеля
								linked->second.rx.clear();
							}
							// Вызываем функцию обратного вызова на событие успешного подключения
							this->_callback.call <void (const event::id_t, const event::id_t, const bool)> ("connect", static_cast <event::id_t> (this->_id.eid), entry->second, true);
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
				log::debug("%s", __PRETTY_FUNCTION__, {eid, ok}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки событий изменения состояния клиента
 *
 * @param eid    идентификатор события клиента
 * @param status новый статус события
 *
 */
void awh::server::HttpProxy::statusClient(const event::id_t eid, const event::status_t status) noexcept {
	// Ищем идентификатор исходящего клиента в списке сопоставления с пирами
	auto entry = this->_clients.find(eid);
	// Если идентификатор исходящего клиента найден
	if(entry != this->_clients.end()){
		// Извлекаем идентификатор пира, которому принадлежит клиент
		const event::id_t peer = entry->second;
		/**
		 * Обрабатываем статус события
		 */
		switch(static_cast <uint8_t> (status)){
			// Если статус уничтожения
			case static_cast <uint8_t> (event::status_t::DESTROYED): {
				// Ищем пира, которому принадлежит исходящий клиент
				auto linked = this->_peers.find(peer);
				// Если пир найден и запрос клиента требует пересылки обычного HTTP-запроса
				if((linked != this->_peers.end()) && (linked->second.ctx.mode == http::proxy::server_t::mode_t::FORWARD)){
					// Если ответ целевого узла ещё не собран — дочитываем тело, кадрируемое закрытием
					if((linked->second.ctx.state != http::proxy::server_t::state_t::COMPLETED) && (linked->second.ctx.state != http::proxy::server_t::state_t::BROKEN))
						// Уведомляем модуль о закрытии соединения целевым узлом
						linked->second.module->eofResponse(linked->second.ctx);
					// Соединение целевого узла уже закрыто движком — снимаем связь без повторного удаления клиента
					this->_clients.erase(eid);
					// Обнуляем идентификатор исходящего клиента пира
					linked->second.eid = 0;
					// Выдаём пересылаемый ответ клиенту
					this->forwardAnswer(peer, linked->second);
				// Если пир не найден либо запрос устанавливает туннель
				} else
					// Удаляем подключённого пира
					this->_unit->server.destroy(peer);
			} break;
		}
		// Вызываем функцию обратного вызова на событие изменения состояния
		this->_callback.call <void (const event::id_t, const event::status_t, void *)> ("state", peer, status, nullptr);
	}
}
/**
 * @brief Метод обработки событий получения данных клиентом
 *
 * @param eid    идентификатор клиента
 * @param buffer буфер данных клиента
 * @param size   размер данных клиента
 *
 */
void awh::server::HttpProxy::readClient(const event::id_t eid, const uint8_t * buffer, const size_t size) noexcept {
	// Ищем идентификатор исходящего клиента в списке сопоставления с пирами
	auto entry = this->_clients.find(eid);
	// Если идентификатор исходящего клиента найден
	if(entry != this->_clients.end()){
		// Ищем пира, которому принадлежит исходящий клиент
		auto linked = this->_peers.find(entry->second);
		// Если пир найден в списке активных пиров
		if(linked != this->_peers.end()){
			// Если запрос клиента требует пересылки обычного HTTP-запроса
			if(linked->second.ctx.mode == http::proxy::server_t::mode_t::FORWARD){
				// Разбираем входящие данные ответа целевого узла
				const size_t consumed = linked->second.module->parseResponse(buffer, size, linked->second.ctx);
				// Если ответ целевого узла разобран полностью либо обмен сломан
				if((linked->second.ctx.state == http::proxy::server_t::state_t::COMPLETED) || (linked->second.ctx.state == http::proxy::server_t::state_t::BROKEN))
					// Выдаём пересылаемый ответ клиенту и завершаем соединение с целевым узлом
					this->forwardAnswer(entry->second, linked->second);
				// Если протокол переключён и за ответом 101 остались ранние данные туннеля
				if((linked->second.ctx.mode == http::proxy::server_t::mode_t::TUNNEL) && (linked->second.ctx.state == http::proxy::server_t::state_t::COMPLETED) && (consumed < size))
					// Отправляем ранние данные туннеля прокси-клиенту
					this->_unit->server.send(entry->second, buffer + consumed, size - consumed);
				// Выходим из функции
				return;
			}
			// Если туннель установлен — перекачиваем данные целевого узла клиенту
			if(linked->second.ctx.state == http::proxy::server_t::state_t::COMPLETED)
				// Отправляем данные целевого узла прокси-клиенту
				this->_unit->server.send(entry->second, buffer, size);
		}
	}
}
/**
 * @brief Метод получения события ошибок клиента
 *
 * @param eid     идентификатор события
 * @param error   код ошибки
 * @param message сообщение об ошибке
 *
 */
void awh::server::HttpProxy::errorClient(const event::id_t eid, const event::error_t error, const string & message) noexcept {
	// Получаем идентификатор функции обратного вызова ошибок
	const callback_t::id_t fid = this->_callback.id("error");
	// Если функция обратного вызова ошибок установлена
	if(this->_callback.is(fid)){
		// Ищем идентификатор исходящего клиента в списке сопоставления с пирами
		auto entry = this->_clients.find(eid);
		// Если идентификатор исходящего клиента найден
		if(entry != this->_clients.end())
			// Вызываем функцию обратного вызова ошибок
			this->_callback.call <void (const event::id_t, const event::error_t, const string &, void *)> (fid, entry->second, error, message, nullptr);
	}
}
/**
 * @brief Метод обработки событий истечения таймаута клиента
 *
 * @param eid    идентификатор клиента
 * @param action тип действия для истекшего таймаута
 * @param delay  задержка таймаута в миллисекундах
 * @return       нужно ли завершить клиента после истечения таймаута
 *
 */
bool awh::server::HttpProxy::timeoutClient(const event::id_t eid, const event::action_t action, const uint32_t delay) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или сервер находится в рабочем состоянии
	if(this->_dns.client != nullptr ? this->_dns.client->working() : (this->_unit != nullptr ? this->_unit->server.working() : false)){
		// Получаем идентификатор функции обратного вызова таймаута
		const callback_t::id_t fid = this->_callback.id("timeout");
		// Если функция обратного вызова таймаута установлена
		if(this->_callback.is(fid)){
			// Ищем идентификатор исходящего клиента в списке сопоставления с пирами
			auto entry = this->_clients.find(eid);
			// Если идентификатор исходящего клиента найден
			if(entry != this->_clients.end())
				// Вызываем функцию обратного вызова таймаута
				return this->_callback.call <bool (const event::id_t, const event::action_t, const uint32_t, void *)> (fid, entry->second, action, delay, nullptr);
		}
	}
	// Возвращаем значение, указывающее на то, что клиента нужно завершить после истечения таймаута
	return true;
}
/**
 * @brief Метод обработки событий завершения ответа вышестоящего HTTP-прокси
 *
 * @param eid    идентификатор пира
 * @param source указатель на фасад клиента вышестоящего прокси, выдавший событие
 *
 */
void awh::server::HttpProxy::completedUpstream(const event::id_t eid, client_t * source) noexcept {
	// Ищем пира, которому принадлежит клиент вышестоящего прокси
	auto linked = this->_peers.find(eid);
	// Если пир найден в списке активных пиров
	if(linked != this->_peers.end()){
		// Если событие выдано прежним клиентом вышестоящего прокси пира
		if(source != linked->second.upstream.get())
			// Выходим из функции
			return;
		// Если ответ через вышестоящий прокси уже выдан клиенту пира
		if(linked->second.upAnswer)
			// Выходим из функции
			return;
		// Если тело ответа кадрируется механизмом chunked и ответ ещё не собран полностью
		if(linked->second.upChunked && (linked->second.ctx.state != http::proxy::server_t::state_t::COMPLETED) && (linked->second.ctx.state != http::proxy::server_t::state_t::BROKEN)){
			// Собираем завершающий чанк с накопленными трейлерами ответа
			const string tail = ("0\r\n" + linked->second.upTrailers + "\r\n");
			// Разбираем завершающий чанк ответа целевого узла
			linked->second.module->parseResponse(tail.data(), tail.size(), linked->second.ctx);
		}
		// Если ответ ещё не собран полностью — кадрирование закрытием соединения
		if((linked->second.ctx.state != http::proxy::server_t::state_t::COMPLETED) && (linked->second.ctx.state != http::proxy::server_t::state_t::BROKEN))
			// Уведомляем модуль о закрытии соединения целевым узлом
			linked->second.module->eofResponse(linked->second.ctx);
		// Выдаём пересылаемый ответ клиенту пира
		this->forwardAnswer(eid, linked->second);
	}
}
/**
 * @brief Метод обработки событий установки туннеля через вышестоящий прокси
 *
 * @param eid    идентификатор пира
 * @param source указатель на фасад клиента вышестоящего прокси, выдавший событие
 * @param ok     результат установки туннеля
 *
 */
void awh::server::HttpProxy::connectUpstream(const event::id_t eid, client_t * source, const bool ok) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или сервер находится в рабочем состоянии
	if(this->_dns.client != nullptr ? this->_dns.client->working() : (this->_unit != nullptr ? this->_unit->server.working() : false)){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Ищем пира, которому принадлежит клиент вышестоящего прокси
			auto linked = this->_peers.find(eid);
			// Если пир найден в списке активных пиров
			if(linked != this->_peers.end()){
				// Если событие выдано прежним клиентом вышестоящего прокси пира
				if(source != linked->second.upstream.get())
					// Выходим из функции
					return;
				// Если туннель через вышестоящий прокси не установлен
				if(!ok){
					// Помечаем ответ через вышестоящий прокси выданным
					linked->second.upAnswer = true;
					// Собираем ответ о недоступности целевого узла
					linked->second.module->failure(linked->second.ctx, 502);
					// Отправляем ответ и закрываем пира
					this->sendAnswer(eid, linked->second, true);
					// Останавливаем клиента вышестоящего прокси (разрушение выполняется при удалении пира)
					linked->second.upstream->stop();
					// Выходим из функции
					return;
				}
				// Если запрос клиента требует пересылки обычного HTTP-запроса
				if(linked->second.ctx.mode == http::proxy::server_t::mode_t::FORWARD){
					// Буфер собранного запроса к целевому узлу в origin-form
					string request = "";
					// Если запрос к целевому узлу собран
					if(linked->second.module->forwardRequest(linked->second.ctx, request)){
						// Отправляем запрос целевому узлу сквозь туннель вышестоящего прокси
						linked->second.upstream->send(request.data(), request.size());
						// Вызываем функцию обратного вызова на событие успешного подключения
						this->_callback.call <void (const event::id_t, const event::id_t, const bool)> ("connect", static_cast <event::id_t> (this->_id.eid), eid, true);
					// Если запрос к целевому узлу не собран
					} else
						// Выдаём ответ о недоступности целевого узла и завершаем соединение
						this->forwardAnswer(eid, linked->second);
					// Выходим из функции
					return;
				}
				// Собираем успешный ответ на запрос CONNECT и устанавливаем туннель
				if(linked->second.module->established(linked->second.ctx)){
					// Если отправка ответа прокси-клиенту не выполнена
					if(!this->sendAnswer(eid, linked->second, false)){
						// Удаляем подключённого пира
						this->_unit->server.destroy(eid);
						// Выходим из функции
						return;
					}
					// Если накоплены ранние данные туннеля — пересылаем их целевому узлу
					if(!linked->second.rx.empty()){
						// Отправляем ранние данные туннеля сквозь туннель вышестоящего прокси
						linked->second.upstream->send(linked->second.rx.data(), linked->second.rx.size());
						// Очищаем буфер накопления ранних данных туннеля
						linked->second.rx.clear();
					}
					// Вызываем функцию обратного вызова на событие успешного подключения
					this->_callback.call <void (const event::id_t, const event::id_t, const bool)> ("connect", static_cast <event::id_t> (this->_id.eid), eid, true);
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
				log::debug("%s", __PRETTY_FUNCTION__, {eid, ok}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки событий изменения состояния клиента вышестоящего прокси
 *
 * @param eid    идентификатор пира
 * @param source указатель на фасад клиента вышестоящего прокси, выдавший событие
 * @param status новый статус клиента вышестоящего прокси
 *
 */
void awh::server::HttpProxy::statusUpstream(const event::id_t eid, client_t * source, const event::status_t status) noexcept {
	// Ищем пира, которому принадлежит клиент вышестоящего прокси
	auto linked = this->_peers.find(eid);
	// Если пир найден в списке активных пиров
	if(linked != this->_peers.end()){
		// Если событие выдано прежним клиентом вышестоящего прокси пира
		if(source != linked->second.upstream.get())
			// Выходим из функции
			return;
		/**
		 * Обрабатываем статус события
		 */
		switch(static_cast <uint8_t> (status)){
			// Если статус уничтожения
			case static_cast <uint8_t> (event::status_t::DESTROYED): {
				// Если запрос клиента требует пересылки обычного HTTP-запроса
				if(linked->second.ctx.mode == http::proxy::server_t::mode_t::FORWARD){
					// Если ответ через вышестоящий прокси ещё не выдан клиенту пира
					if(!linked->second.upAnswer){
						// Если ответ целевого узла ещё не собран — дочитываем тело, кадрируемое закрытием
						if((linked->second.ctx.state != http::proxy::server_t::state_t::COMPLETED) && (linked->second.ctx.state != http::proxy::server_t::state_t::BROKEN))
							// Уведомляем модуль о закрытии соединения целевым узлом
							linked->second.module->eofResponse(linked->second.ctx);
						// Выдаём пересылаемый ответ клиенту (клиент вышестоящего прокси останавливается там же)
						this->forwardAnswer(eid, linked->second);
					}
				// Если запрос устанавливает туннель
				} else
					// Удаляем подключённого пира
					this->_unit->server.destroy(eid);
			} break;
		}
		// Вызываем функцию обратного вызова на событие изменения состояния
		this->_callback.call <void (const event::id_t, const event::status_t, void *)> ("state", eid, status, nullptr);
	}
}
/**
 * @brief Метод получения события ошибок клиента вышестоящего прокси
 *
 * @param eid     идентификатор пира
 * @param error   код ошибки
 * @param message сообщение об ошибке
 *
 */
void awh::server::HttpProxy::errorUpstream(const event::id_t eid, const event::error_t error, const string & message) noexcept {
	// Получаем идентификатор функции обратного вызова ошибок
	const callback_t::id_t fid = this->_callback.id("error");
	// Если функция обратного вызова ошибок установлена
	if(this->_callback.is(fid))
		// Вызываем функцию обратного вызова ошибок
		this->_callback.call <void (const event::id_t, const event::error_t, const string &, void *)> (fid, eid, error, message, nullptr);
}
/**
 * @brief Метод обработки событий истечения таймаута клиента вышестоящего прокси
 *
 * @param eid    идентификатор пира
 * @param action тип действия для истекшего таймаута
 * @param delay  задержка таймаута в миллисекундах
 * @return       нужно ли завершить клиента после истечения таймаута
 *
 */
bool awh::server::HttpProxy::timeoutUpstream(const event::id_t eid, const event::action_t action, const uint32_t delay) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или сервер находится в рабочем состоянии
	if(this->_dns.client != nullptr ? this->_dns.client->working() : (this->_unit != nullptr ? this->_unit->server.working() : false)){
		// Получаем идентификатор функции обратного вызова таймаута
		const callback_t::id_t fid = this->_callback.id("timeout");
		// Если функция обратного вызова таймаута установлена
		if(this->_callback.is(fid))
			// Вызываем функцию обратного вызова таймаута
			return this->_callback.call <bool (const event::id_t, const event::action_t, const uint32_t, void *)> (fid, eid, action, delay, nullptr);
	}
	// Возвращаем значение, указывающее на то, что клиента нужно завершить после истечения таймаута
	return true;
}
/**
 * @brief Метод обработки событий получения данных от вышестоящего прокси
 *
 * @param eid    идентификатор пира
 * @param source указатель на фасад клиента вышестоящего прокси, выдавший событие
 * @param buffer буфер данных клиента вышестоящего прокси
 * @param size   размер данных клиента вышестоящего прокси
 *
 */
void awh::server::HttpProxy::readUpstream(const event::id_t eid, client_t * source, const uint8_t * buffer, const size_t size) noexcept {
	// Ищем пира, которому принадлежит клиент вышестоящего прокси
	auto linked = this->_peers.find(eid);
	// Если пир найден в списке активных пиров
	if(linked != this->_peers.end()){
		// Если событие выдано прежним клиентом вышестоящего прокси пира
		if(source != linked->second.upstream.get())
			// Выходим из функции
			return;
		// Если запрос клиента требует пересылки обычного HTTP-запроса
		if(linked->second.ctx.mode == http::proxy::server_t::mode_t::FORWARD){
			// Если тело ответа вышестоящего HTTP-прокси кадрируется механизмом chunked
			if(linked->second.upForward && linked->second.upChunked){
				// Восстанавливаем проводное представление фрагмента тела ответа (чанк)
				const string chunk = (fmk::format("%zx", size) + "\r\n" + string(reinterpret_cast <const char *> (buffer), size) + "\r\n");
				// Разбираем восстановленный чанк ответа целевого узла
				linked->second.module->parseResponse(chunk.data(), chunk.size(), linked->second.ctx);
			// Данные ответа поступают в проводном виде (туннель SOCKS5/CONNECT либо кадрирование длиной/закрытием)
			} else
				// Разбираем входящие данные ответа целевого узла
				linked->second.module->parseResponse(buffer, size, linked->second.ctx);
			// Если ответ целевого узла разобран полностью либо обмен сломан
			if((linked->second.ctx.state == http::proxy::server_t::state_t::COMPLETED) || (linked->second.ctx.state == http::proxy::server_t::state_t::BROKEN))
				// Выдаём пересылаемый ответ клиенту и завершаем соединение с целевым узлом
				this->forwardAnswer(eid, linked->second);
			// Выходим из функции
			return;
		}
		// Если туннель установлен — перекачиваем данные целевого узла клиенту
		if(linked->second.ctx.state == http::proxy::server_t::state_t::COMPLETED)
			// Отправляем данные целевого узла прокси-клиенту
			this->_unit->server.send(eid, buffer, size);
	}
}
/**
 * @brief Метод обработки событий готовности трейлеров ответа вышестоящего HTTP-прокси
 *
 * @param eid      идентификатор пира
 * @param source   указатель на фасад клиента вышестоящего прокси, выдавший событие
 * @param trailers трейлеры ответа
 *
 */
void awh::server::HttpProxy::trailerUpstream(const event::id_t eid, client_t * source, const vector <pair <string, string>> & trailers) noexcept {
	// Ищем пира, которому принадлежит клиент вышестоящего прокси
	auto linked = this->_peers.find(eid);
	// Если пир найден в списке активных пиров
	if(linked != this->_peers.end()){
		// Если событие выдано прежним клиентом вышестоящего прокси пира
		if(source != linked->second.upstream.get())
			// Выходим из функции
			return;
		/**
		 * Накапливаем трейлеры ответа в проводном представлении
		 */
		for(const auto & field : trailers)
			// Добавляем трейлер ответа в проводное представление
			linked->second.upTrailers += (field.first + ": " + field.second + "\r\n");
	}
}
/**
 * @brief Метод обработки событий готовности головы ответа вышестоящего HTTP-прокси
 *
 * @param eid     идентификатор пира
 * @param source  указатель на фасад клиента вышестоящего прокси, выдавший событие
 * @param code    код состояния ответа
 * @param headers заголовки ответа
 *
 */
void awh::server::HttpProxy::responseUpstream(const event::id_t eid, client_t * source, const uint16_t code, const vector <pair <string, string>> & headers) noexcept {
	// Ищем пира, которому принадлежит клиент вышестоящего прокси
	auto linked = this->_peers.find(eid);
	// Если пир найден в списке активных пиров
	if(linked != this->_peers.end()){
		// Если событие выдано прежним клиентом вышестоящего прокси пира
		if(source != linked->second.upstream.get())
			// Выходим из функции
			return;
		// Восстанавливаем стартовую строку ответа (пояснение к коду модуль подставит при сборке)
		string head = ("HTTP/1.1 " + ::to_string(code) + " \r\n");
		// Сбрасываем признак кадрирования тела ответа механизмом chunked
		linked->second.upChunked = false;
		/**
		 * Восстанавливаем проводное представление заголовков ответа
		 */
		for(const auto & field : headers){
			// Добавляем заголовок ответа в проводное представление
			head += (field.first + ": " + field.second + "\r\n");
			// Если заголовок объявляет кадрирование тела ответа механизмом chunked
			if((fmk::transform(field.first, fmk::transform_t::LOWER_CASE) == "transfer-encoding") &&
			   (fmk::transform(field.second, fmk::transform_t::LOWER_CASE).find("chunked") != string::npos))
				// Помечаем кадрирование тела ответа механизмом chunked
				linked->second.upChunked = true;
		}
		// Завершаем блок заголовков ответа пустой строкой
		head += "\r\n";
		// Разбираем восстановленную голову ответа целевого узла
		linked->second.module->parseResponse(head.data(), head.size(), linked->second.ctx);
		// Если обмен сломан на голове ответа целевого узла
		if(linked->second.ctx.state == http::proxy::server_t::state_t::BROKEN)
			// Выдаём ответ о недоступности целевого узла и завершаем соединение
			this->forwardAnswer(eid, linked->second);
	}
}
/**
 * @brief Метод обработки события разрешения подключения
 *
 * @param eid идентификатор сервера
 * @param cid идентификатор клиента
 *
 */
void awh::server::HttpProxy::accept(const event::id_t eid, const event::id_t cid) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если DNS-резолвер находится в рабочем состоянии или сервер находится в рабочем состоянии
		if(this->_dns.client != nullptr ? this->_dns.client->working() : (this->_unit != nullptr ? this->_unit->server.working() : false)){
			// Если накоплены выведенные из работы клиенты вышестоящих прокси
			if(!this->_retired.empty())
				// Разрушаем отложенные фасады вне их собственных функций обратного вызова
				this->_retired.clear();
			// Если идентификатор сервера соответствует идентификатору HTTP-прокси
			if(eid == this->_id.eid){
				// Добавляем пира в список активных пиров
				auto ret = this->_peers.emplace(cid, peer_t{});
				// Если пир был добавлен успешно
				if(ret.second){
					// Устанавливаем опции события подключённого пира
					if(this->_unit->server.setOptions(cid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::REUSE_PORT | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY)){
						// Создаём протокольный модуль обслуживания соединения пира
						ret.first->second.module = make_unique <http::proxy::server_t> ();
						// Устанавливаем область авторизации вызова 407
						ret.first->second.module->realm(this->_realm);
						// Устанавливаем схему авторизации клиентов на прокси
						ret.first->second.module->scheme(this->_scheme, this->_hash);
						// Устанавливаем режим строгости проверки учётных данных
						ret.first->second.module->mode(this->_mode);
						// Если функция проверки пары имя пользователя/пароль установлена
						if(this->_callbacks.checkUser)
							// Передаём функцию проверки учётных данных Basic в модуль пира
							ret.first->second.module->callbackCheckUser(this->_callbacks.checkUser);
						// Если функция извлечения пароля пользователя установлена
						if(this->_callbacks.extractPass)
							// Передаём функцию извлечения пароля для схемы Digest в модуль пира
							ret.first->second.module->callbackExtractPass(this->_callbacks.extractPass);
						// Если функция извлечения ключа пользователя установлена
						if(this->_callbacks.extractKey)
							// Передаём функцию извлечения ключа для схемы HMAC в модуль пира
							ret.first->second.module->callbackExtractKey(this->_callbacks.extractKey);
						// Если функция проверки токена доступа установлена
						if(this->_callbacks.checkToken)
							// Передаём функцию проверки токена для схемы Bearer в модуль пира
							ret.first->second.module->callbackCheckToken(this->_callbacks.checkToken);
						// Вызываем функцию обратного вызова на событие разрешения подключения
						this->_callback.call <void (const event::id_t, const event::id_t)> ("accept", eid, cid);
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid, cid}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки событий изменения состояния сервера
 *
 * @param eid    идентификатор клиента
 * @param status новый статус сервера
 * @param ctx    промежуточный контекст для передачи в функцию обратного вызова
 *
 */
void awh::server::HttpProxy::state(const event::id_t eid, const event::status_t status, void * ctx) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если DNS-резолвер находится в рабочем состоянии или сервер находится в рабочем состоянии
		if(this->_dns.client != nullptr ? this->_dns.client->working() : (this->_unit != nullptr ? this->_unit->server.working() : false)){
			// Вызываем функцию обратного вызова на событие изменения состояния
			this->_callback.call <void (const event::id_t, const event::status_t, void *)> ("state", eid, status, ctx);
			// Если статус сервера изменился на "уничтожен"
			if(status == event::status_t::DESTROYED){
				// Если производится завершение работы текущего сервера
				if(eid == this->_id.eid)
					// Обнуляем идентификатор сервера
					this->_id.eid = 0;
				// Если производится завершение работы клиента, подключённого к серверу
				else {
					// Ищем пира, которому принадлежит идентификатор
					auto entry = this->_peers.find(eid);
					// Если пир для этого идентификатора найден
					if(entry != this->_peers.end()){
						// Ищем идентификатор исходящего клиента, принадлежащего этому пиру
						auto linked = this->_clients.find(entry->second.eid);
						// Если идентификатор исходящего клиента найден
						if(linked != this->_clients.end()){
							// Удаляем подключённого исходящего клиента
							this->_client.destroy(linked->first);
							// Удаляем связь между исходящим клиентом и пиром
							this->_clients.erase(linked);
						}
						// Если для пира создан DNS-запрос — удаляем связь с резолвером
						if(entry->second.did != 0)
							// Удаляем связь DNS-резолвера и идентификатора пира
							this->dropResolve(entry->second.did);
						// Если за пиром закреплён клиент вышестоящего прокси — завершаем его
						if(entry->second.upstream != nullptr)
							// Завершаем клиента вышестоящего прокси и его резолвер
							this->dropUpstream(entry->second);
						// Удаляем пира из списка активных пиров
						this->_peers.erase(entry);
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid, static_cast <uint16_t> (status)}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки событий получения данных сервером
 *
 * @param eid    идентификатор клиента
 * @param buffer буфер данных сервера
 * @param size   размер данных сервера
 * @param ctx    промежуточный контекст для передачи в функцию обратного вызова
 *
 */
void awh::server::HttpProxy::read(const event::id_t eid, const uint8_t * buffer, const size_t size, [[maybe_unused]] void * ctx) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или сервер находится в рабочем состоянии
	if(this->_dns.client != nullptr ? this->_dns.client->working() : (this->_unit != nullptr ? this->_unit->server.working() : false)){
		// Если накоплены выведенные из работы клиенты вышестоящих прокси
		if(!this->_retired.empty())
			// Разрушаем отложенные фасады вне их собственных функций обратного вызова
			this->_retired.clear();
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Ищем пира, которому принадлежит идентификатор
			auto entry = this->_peers.find(eid);
			// Если пир для этого идентификатора найден
			if(entry != this->_peers.end()){
				// Если туннель установлен — последующие байты принадлежат прикладному обмену
				if(entry->second.ctx.state == http::proxy::server_t::state_t::COMPLETED){
					// Если соединение цели идёт через вышестоящий прокси — пересылаем данные сквозь его туннель
					if(entry->second.upstream != nullptr)
						// Отправляем данные туннеля целевому узлу через вышестоящий прокси
						entry->second.upstream->send(buffer, size);
					// Если исходящий клиент пира создан — пересылаем данные целевому узлу
					else if(entry->second.eid != 0)
						// Отправляем данные туннеля целевому узлу
						this->_client.send(entry->second.eid, buffer, size);
					// Выходим из функции
					return;
				}
				// Разбираем входящие данные запросов клиента
				const size_t consumed = entry->second.module->parse(buffer, size, entry->second.ctx);
				// Если заголовки запроса завершены с ожиданием 100 Continue, а тело ещё не получено
				if((entry->second.ctx.state == http::proxy::server_t::state_t::NONE) && entry->second.ctx.expectContinue){
					// Собираем промежуточный ответ 100 Continue
					if(entry->second.module->continueResponse(entry->second.ctx))
						// Отправляем промежуточный ответ клиенту, не закрывая пира
						this->sendAnswer(eid, entry->second, false);
					// Снимаем сигнал ожидания продолжения передачи тела
					entry->second.ctx.expectContinue = false;
				}
				// Если разбор завершён ошибкой обмена
				if(entry->second.ctx.state == http::proxy::server_t::state_t::BROKEN){
					// Собираем ответ ошибки разбора запроса
					entry->second.module->failure(entry->second.ctx, ((entry->second.ctx.code != 0) ? entry->second.ctx.code : static_cast <uint16_t> (400)));
					// Отправляем ответ и закрываем пира
					this->sendAnswer(eid, entry->second, true);
					// Выходим из функции
					return;
				}
				// Если запрос клиента разобран и ожидает решения
				if(entry->second.ctx.state == http::proxy::server_t::state_t::REQUEST){
					// Если запрос устанавливает туннель и за ним остались ранние данные
					if((entry->second.ctx.mode == http::proxy::server_t::mode_t::TUNNEL) && (consumed < size))
						// Сохраняем ранние данные туннеля для пересылки после подключения
						entry->second.rx.assign(buffer + consumed, buffer + size);
					// Обслуживаем разобранный запрос пира
					this->serveRequest(eid, entry->second);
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
 * @brief Метод обработки неудачного резолвинга доменного имени
 *
 * @param id     идентификатор DNS-запроса
 * @param record тип записи DNS
 * @param domain доменное имя
 *
 */
void awh::server::HttpProxy::failure(const unit::dns_t::id_t id, const unit::dns_t::record_t record, const string & domain) noexcept {
	// Если DNS-резолвер не установлен или не находится в рабочем состоянии
	if((this->_dns.client == nullptr) || !this->_dns.client->working())
		// Выходим из функции
		return;
	// Ищем идентификатор DNS-запроса для получения идентификатора пира
	auto entry = this->_resolves.find(id);
	// Если идентификатор DNS-запроса найден
	if(entry != this->_resolves.end()){
		// Получаем идентификатор пира, которому принадлежит этот DNS-запрос
		const event::id_t peer = entry->second;
		// Ищем пира в списке активных пиров
		auto linked = this->_peers.find(peer);
		// Если пир найден в списке активных пиров
		if(linked != this->_peers.end()){
			// Собираем ответ о недоступности целевого узла
			linked->second.module->failure(linked->second.ctx, 502);
			// Отправляем ответ и закрываем пира
			this->sendAnswer(peer, linked->second, true);
		}
		// Удаляем связь DNS-резолвера и идентификатора пира
		this->_resolves.erase(entry);
		// Вызываем функцию обратного вызова на событие неудачного резолвинга
		this->_callback.call <void (const event::id_t, const unit::dns_t::id_t, const unit::dns_t::record_t, const string &)> ("failure_dns", peer, id, record, domain);
	// Если идентификатор DNS-запроса не найден — уведомляем о неудачном резолвинге сервера
	} else this->_callback.call <void (const event::id_t, const unit::dns_t::id_t, const unit::dns_t::record_t, const string &)> ("failure_dns", static_cast <event::id_t> (this->_id.eid), id, record, domain);
}
/**
 * @brief Метод резолвинга доменного имени удалённого хоста в сетевой адрес
 *
 * @param id     идентификатор DNS-запроса
 * @param family семейство адресов (IPv4/IPv6)
 * @param domain доменное имя для резолвинга
 * @param addr   указатель на структуру для хранения результата резолвинга
 *
 */
void awh::server::HttpProxy::resolve(const unit::dns_t::id_t id, const event::family_t family, const string & domain, const net::addr_t * addr) noexcept {
	// Если DNS-резолвер не установлен или не находится в рабочем состоянии
	if((this->_dns.client == nullptr) || !this->_dns.client->working())
		// Выходим из функции
		return;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если идентификатор DNS-запроса соответствует идентификатору DNS-резолвера сервера
		if(id == this->_dns.id){
			/**
			 * Определяем семейство адресов, с которым работает сервер
			 */
			switch(static_cast <uint8_t> (family)){
				// Если сервер работает с адресами IPv4
				case static_cast <uint8_t> (event::family_t::IPV4): {
					// Устанавливаем адрес хоста текущей машины
					if(this->_unit->server.setAddress(this->_id.eid, event::address_t::IPV4, addr)){
						// Если фиксация настроек события сервера выполнена
						if(this->_unit->server.commit(this->_id.eid)){
							// Вызываем функцию обратного вызова готовности
							this->_callback.call <void (const event::id_t, const event::family_t, const string &, const string &)> ("ready", static_cast <event::id_t> (this->_id.eid), family, domain, this->_unit->server.getAddress(static_cast <event::id_t> (this->_id.eid), event::address_t::IPV4));
							// Запускаем сервер
							this->_unit->server.start();
						}
					}
				} break;
				// Если сервер работает с адресами IPv6
				case static_cast <uint8_t> (event::family_t::IPV6): {
					// Устанавливаем адрес хоста текущей машины
					if(this->_unit->server.setAddress(this->_id.eid, event::address_t::IPV6, addr)){
						// Если фиксация настроек события сервера выполнена
						if(this->_unit->server.commit(this->_id.eid)){
							// Вызываем функцию обратного вызова готовности
							this->_callback.call <void (const event::id_t, const event::family_t, const string &, const string &)> ("ready", static_cast <event::id_t> (this->_id.eid), family, domain, this->_unit->server.getAddress(static_cast <event::id_t> (this->_id.eid), event::address_t::IPV6));
							// Запускаем сервер
							this->_unit->server.start();
						}
					}
				} break;
			}
		// Если это клиентский запрос на резолвинг доменного имени целевого узла
		} else {
			// Ищем идентификатор DNS-запроса для получения идентификатора пира
			auto entry = this->_resolves.find(id);
			// Если идентификатор DNS-запроса найден
			if(entry != this->_resolves.end()){
				// Получаем идентификатор пира, которому принадлежит DNS-запрос
				const event::id_t peer = entry->second;
				// Ищем пира в списке активных пиров
				auto linked = this->_peers.find(peer);
				// Если пир найден в списке активных пиров
				if(linked != this->_peers.end())
					// Открываем исходящее соединение по разрешённому адресу целевого узла
					this->openTarget(peer, linked->second, family, addr);
				// Удаляем связь DNS-резолвера и идентификатора пира
				this->_resolves.erase(entry);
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
			log::debug("%s", __PRETTY_FUNCTION__, {id, static_cast <uint16_t> (family), domain}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод установки функций обратного вызова
 *
 * @param callback функции обратного вызова
 *
 */
void awh::server::HttpProxy::callback(const callback_t & callback) noexcept {
	// Устанавливаем функцию обратного вызова для родительского юнита
	server_t::callback(callback);
	// Устанавливаем функцию обратного вызова на событие аутентификации клиента
	this->_callback.set("auth", callback);
	// Устанавливаем функцию обратного вызова на событие успешного подключения к целевому узлу
	this->_callback.set("connect", callback);
}
/**
 * @brief Метод получения данных от клиента (заглушка для сервера HTTP-прокси)
 *
 * @return результат получения данных
 *
 */
bool awh::server::HttpProxy::recv(const event::id_t) noexcept {
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод перемещения данных между сервером и другим событием (заглушка для сервера HTTP-прокси)
 *
 * @return результат выполнения перемещения
 *
 */
bool awh::server::HttpProxy::splice(const event::id_t, const event::id_t) noexcept {
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод отправки данных клиенту (заглушка для сервера HTTP-прокси)
 *
 * @return количество байт данных, отправленных клиенту
 *
 */
size_t awh::server::HttpProxy::send(const event::id_t, const void *, const size_t) noexcept {
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод приостановки работы пира
 *
 * @param eid идентификатор события пира
 * @return    результат выполнения приостановки работы
 *
 */
bool awh::server::HttpProxy::pause(const event::id_t eid) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем идентификатор события подключённого пира
		auto entry = this->_peers.find(eid);
		// Если идентификатор события подключённого пира найден
		if((entry != this->_peers.end()) && this->_unit->server.pause(entry->first)){
			// Если соединение цели идёт через вышестоящий прокси — приостанавливаем его клиент
			if(entry->second.upstream != nullptr)
				// Приостанавливаем работу клиента вышестоящего прокси
				return entry->second.upstream->pause();
			// Приостанавливаем работу события исходящего клиента, принадлежащего пиру
			return this->_client.pause(entry->second.eid);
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод возобновления работы пира
 *
 * @param eid идентификатор события пира
 * @return    результат выполнения возобновления работы
 *
 */
bool awh::server::HttpProxy::resume(const event::id_t eid) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем идентификатор события подключённого пира
		auto entry = this->_peers.find(eid);
		// Если идентификатор события подключённого пира найден
		if((entry != this->_peers.end()) && this->_unit->server.resume(entry->first)){
			// Если соединение цели идёт через вышестоящий прокси — возобновляем его клиент
			if(entry->second.upstream != nullptr)
				// Возобновляем работу клиента вышестоящего прокси
				return entry->second.upstream->resume();
			// Возобновляем работу события исходящего клиента, принадлежащего пиру
			return this->_client.resume(entry->second.eid);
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод уничтожения события пира
 *
 * @param eid идентификатор события пира для уничтожения
 *
 */
void awh::server::HttpProxy::destroy(const event::id_t eid) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если идентификатор сервера установлен
		if(eid == this->_id.eid)
			// Уничтожаем событие сервера
			return this->_unit->server.destroy(this->_id.eid);
		// Если идентификатор принадлежит пиру, подключённому к серверу
		else {
			// Ищем идентификатор события подключённого пира
			auto entry = this->_peers.find(eid);
			// Если идентификатор события подключённого пира найден
			if(entry != this->_peers.end())
				// Уничтожаем событие подключённого пира
				this->_unit->server.destroy(entry->first);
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод получения опций события
 *
 * @param eid идентификатор события
 * @return    опции события
 *
 */
uint16_t awh::server::HttpProxy::getOptions(const event::id_t eid) const noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если идентификатор сервера установлен
		if(eid == this->_id.eid)
			// Получаем опции сервера
			return this->_unit->server.getOptions(this->_id.eid);
		// Если идентификатор принадлежит пиру, подключённому к серверу
		else {
			// Ищем идентификатор события подключённого пира
			auto entry = this->_peers.find(eid);
			// Если идентификатор события подключённого пира найден
			if(entry != this->_peers.end()){
				// Если соединение цели идёт через вышестоящий прокси — опции принадлежат его клиенту
				if(entry->second.upstream != nullptr)
					// Извлекаем опции события клиента вышестоящего прокси
					return entry->second.upstream->getOptions();
				// Извлекаем опции события исходящего клиента, принадлежащего пиру
				return this->_client.getOptions(entry->second.eid);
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод установки опций события
 *
 * @param eid     идентификатор события
 * @param options опции события для установки
 * @return        результат выполнения установки
 *
 */
bool awh::server::HttpProxy::setOptions(const event::id_t eid, const uint16_t options) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если идентификатор сервера установлен
		if(eid == this->_id.eid)
			// Устанавливаем опции сервера
			return this->_unit->server.setOptions(this->_id.eid, options);
		// Если идентификатор принадлежит пиру, подключённому к серверу
		else {
			// Ищем идентификатор события подключённого пира
			auto entry = this->_peers.find(eid);
			// Если идентификатор события подключённого пира найден
			if(entry != this->_peers.end()){
				// Если опция AUTO_RECONNECT установлена
				if(options & event::options::AUTO_RECONNECT)
					// Сбрасываем опцию AUTO_RECONNECT для события исходящего клиента
					const_cast <uint16_t &> (options) &= ~event::options::AUTO_RECONNECT;
				// Если соединение цели идёт через вышестоящий прокси — опции принадлежат его клиенту
				if(entry->second.upstream != nullptr)
					// Устанавливаем опции события клиента вышестоящего прокси
					return entry->second.upstream->setOptions(options);
				// Устанавливаем опции события исходящего клиента, принадлежащего пиру
				return this->_client.setOptions(entry->second.eid, options);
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid, options}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод установки опции события
 *
 * @param eid    идентификатор события
 * @param option опция события для установки
 * @param mode   режим установки опции события
 * @return       результат выполнения установки
 *
 */
bool awh::server::HttpProxy::setOption(const event::id_t eid, const uint16_t option, const bool mode) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если идентификатор сервера установлен
		if(eid == this->_id.eid)
			// Устанавливаем опцию сервера
			return this->_unit->server.setOption(this->_id.eid, option, mode);
		// Если идентификатор принадлежит пиру, подключённому к серверу
		else {
			// Если опция AUTO_RECONNECT установлена
			if(option == event::options::AUTO_RECONNECT)
				// Возвращаем отрицательный результат: опция AUTO_RECONNECT недоступна исходящему клиенту
				return false;
			// Ищем идентификатор события подключённого пира
			auto entry = this->_peers.find(eid);
			// Если идентификатор события подключённого пира найден
			if(entry != this->_peers.end()){
				// Если соединение цели идёт через вышестоящий прокси — опция принадлежит его клиенту
				if(entry->second.upstream != nullptr)
					// Устанавливаем опцию события клиента вышестоящего прокси
					return entry->second.upstream->setOption(option, mode);
				// Устанавливаем опцию события исходящего клиента, принадлежащего пиру
				return this->_client.setOption(entry->second.eid, option, mode);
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid, option, mode}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения адреса хоста целевой машины пира
 *
 * @param eid идентификатор события пира
 * @return    адрес хоста целевой машины
 *
 */
string awh::server::HttpProxy::getTarget(const event::id_t eid) const noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем идентификатор события подключённого пира
		auto entry = this->_peers.find(eid);
		// Если идентификатор события подключённого пира найден
		if(entry != this->_peers.end()){
			// Если соединение цели идёт через вышестоящий прокси — возвращаем сохранённый хост цели пира
			if(entry->second.upstream != nullptr)
				// Возвращаем адрес хоста целевой машины пира
				return entry->second.host;
			// Извлекаем адрес хоста целевой машины исходящего клиента, принадлежащего пиру
			return this->_client.getTarget(entry->second.eid);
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем значение по умолчанию
	return "";
}
/**
 * @brief Метод получения порта удалённого узла пира
 *
 * @param eid идентификатор события пира
 * @return    порт удалённого узла
 *
 */
uint16_t awh::server::HttpProxy::getTargetPort(const event::id_t eid) const noexcept {
	// Ищем идентификатор события подключённого пира
	auto entry = this->_peers.find(eid);
	// Если идентификатор события подключённого пира найден
	if(entry != this->_peers.end()){
		// Если соединение цели идёт через вышестоящий прокси — возвращаем сохранённый порт цели пира
		if(entry->second.upstream != nullptr)
			// Возвращаем порт целевой машины пира
			return entry->second.port;
		// Получаем порт целевого узла исходящего клиента, принадлежащего пиру
		return this->_client.getTargetPort(entry->second.eid);
	}
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод получения адреса хоста целевой машины пира
 *
 * @param eid    идентификатор события пира
 * @param target объект для извлечения адреса хоста целевой машины
 * @return       результат выполнения извлечения адреса хоста целевой машины
 *
 */
bool awh::server::HttpProxy::getTarget(const event::id_t eid, unique_ptr <net::addr_t> & target) const noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем идентификатор события подключённого пира
		auto entry = this->_peers.find(eid);
		// Если идентификатор события подключённого пира найден
		if(entry != this->_peers.end()){
			// Если соединение цели идёт через вышестоящий прокси — адрес берём из литерала хоста пира
			if(entry->second.upstream != nullptr){
				// Создаём локальный конвертер сетевых адресов
				net_addr_t addr;
				// Если хост пира является литералом IP-адреса
				if(addr.parse(entry->second.host)){
					// Извлекаем адрес целевой машины пира в объектном виде
					target = addr.source();
					// Возвращаем результат извлечения адреса
					return (target != nullptr);
				}
				// Возвращаем отрицательный результат: доменное имя разрешает вышестоящий прокси
				return false;
			}
			// Извлекаем адрес хоста целевой машины исходящего клиента, принадлежащего пиру
			return this->_client.getTarget(entry->second.eid, target);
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод установки области авторизации вызова 407
 *
 * @param realm область авторизации (realm)
 *
 */
void awh::server::HttpProxy::realm(const string & realm) noexcept {
	// Сохраняем область авторизации вызова 407
	this->_realm = realm;
}
/**
 * @brief Метод установки режима строгости проверки учётных данных
 *
 * @param mode режим строгости проверки
 *
 */
void awh::server::HttpProxy::mode(const http::auth_t::mode_t mode) noexcept {
	// Сохраняем режим строгости проверки учётных данных
	this->_mode = mode;
}
/**
 * @brief Метод установки учётных данных для авторизации на вышестоящем прокси
 *
 * @param user имя пользователя
 * @param pass пароль
 *
 */
void awh::server::HttpProxy::upstreamUser(string_view user, string_view pass) noexcept {
	// Сохраняем имя пользователя для авторизации на вышестоящем прокси
	this->_upstreamUser = user;
	// Сохраняем пароль для авторизации на вышестоящем прокси
	this->_upstreamPass = pass;
}
/**
 * @brief Метод установки вышестоящего прокси для исходящих соединений
 *
 * @param type тип вышестоящего прокси
 * @param host имя узла вышестоящего прокси (FQDN либо литерал IP)
 * @param port порт вышестоящего прокси
 * @return     результат установки
 *
 */
bool awh::server::HttpProxy::upstream(const upstream_t type, string_view host, const uint16_t port) noexcept {
	// Если выбран режим цепочки через вышестоящий прокси
	if(type != upstream_t::NONE){
		// Если имя узла либо порт вышестоящего прокси не заданы
		if(host.empty() || (port == 0))
			// Выводим отрицательный результат установки
			return false;
	}
	// Сохраняем тип вышестоящего прокси
	this->_upstream = type;
	// Сохраняем имя узла вышестоящего прокси
	this->_upstreamHost = host;
	// Сохраняем порт вышестоящего прокси
	this->_upstreamPort = port;
	// Выводим положительный результат установки
	return true;
}
/**
 * @brief Метод установки схемы авторизации клиентов на прокси
 *
 * @param type схема авторизации (NONE — открытый прокси)
 * @param hash хеш-функция схем Digest/HMAC
 *
 */
void awh::server::HttpProxy::scheme(const http::auth_t::type_t type, const http::auth_t::hash_t hash) noexcept {
	// Сохраняем хеш-функцию схем Digest/HMAC
	this->_hash = hash;
	// Сохраняем схему авторизации клиентов на прокси
	this->_scheme = type;
}
/**
 * @brief Метод установки функции проверки токена доступа
 *
 * @param callback функция проверки токена для схемы Bearer
 *
 */
void awh::server::HttpProxy::callbackCheckToken(function <bool (const string &)> callback) noexcept {
	// Сохраняем функцию проверки токена для схемы Bearer
	this->_callbacks.checkToken = ::move(callback);
}
/**
 * @brief Метод установки функции извлечения ключа пользователя
 *
 * @param callback функция извлечения ключа для схемы HMAC
 *
 */
void awh::server::HttpProxy::callbackExtractKey(function <string (const string &)> callback) noexcept {
	// Сохраняем функцию извлечения ключа для схемы HMAC
	this->_callbacks.extractKey = ::move(callback);
}
/**
 * @brief Метод установки функции извлечения пароля пользователя
 *
 * @param callback функция извлечения пароля для схемы Digest
 *
 */
void awh::server::HttpProxy::callbackExtractPass(function <string (const string &)> callback) noexcept {
	// Сохраняем функцию извлечения пароля для схемы Digest
	this->_callbacks.extractPass = ::move(callback);
}
/**
 * @brief Метод установки функции проверки пары имя пользователя/пароль
 *
 * @param callback функция проверки учётных данных Basic
 *
 */
void awh::server::HttpProxy::callbackCheckUser(function <bool (const string &, const string &)> callback) noexcept {
	// Сохраняем функцию проверки учётных данных Basic
	this->_callbacks.checkUser = ::move(callback);
}
/**
 * @brief Конструктор
 *
 */
awh::server::HttpProxy::HttpProxy() noexcept :
 _upstreamPort(0),
 _upstream(upstream_t::NONE),
 _hash(http::auth_t::hash_t::MD5),
 _mode(http::auth_t::mode_t::SIMPLE),
 _scheme(http::auth_t::type_t::NONE), 
 _realm{""}, _upstreamHost{""},
 _upstreamUser{""}, _upstreamPass{""} {
	// Настраиваем сетевые параметры операционной системы
	net::netboost();
	// Устанавливаем функцию обратного вызова на событие подключения клиента к целевому узлу
	this->_client.on <void (const event::id_t, const bool)> ("connect", &server::http_proxy_t::connectClient, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие изменения состояния клиента
	this->_client.on <void (const event::id_t, const event::status_t)> ("state", &server::http_proxy_t::statusClient, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие получения данных от клиента
	this->_client.on <void (const event::id_t, const uint8_t *, const size_t)> ("read", &server::http_proxy_t::readClient, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие ошибок клиента
	this->_client.on <void (const event::id_t, const event::error_t, const string &)> ("error", &server::http_proxy_t::errorClient, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие истечения таймаута клиента
	this->_client.on <bool (const event::id_t, const event::action_t, const uint32_t)> ("timeout", &server::http_proxy_t::timeoutClient, this, _1, _2, _3);
}
/**
 * @brief Конструктор
 *
 * @param dns объект DNS-резолвера
 *
 */
awh::server::HttpProxy::HttpProxy(unit::dns_t * dns) noexcept :
 server_t(dns), _upstreamPort(0),
 _upstream(upstream_t::NONE),
 _hash(http::auth_t::hash_t::MD5),
 _mode(http::auth_t::mode_t::SIMPLE),
 _scheme(http::auth_t::type_t::NONE), 
 _realm{""}, _upstreamHost{""},
 _upstreamUser{""}, _upstreamPass{""} {
	// Настраиваем сетевые параметры операционной системы
	net::netboost();
	// Устанавливаем функцию обратного вызова на событие подключения клиента к целевому узлу
	this->_client.on <void (const event::id_t, const bool)> ("connect", &server::http_proxy_t::connectClient, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие изменения состояния клиента
	this->_client.on <void (const event::id_t, const event::status_t)> ("state", &server::http_proxy_t::statusClient, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие получения данных от клиента
	this->_client.on <void (const event::id_t, const uint8_t *, const size_t)> ("read", &server::http_proxy_t::readClient, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие ошибок клиента
	this->_client.on <void (const event::id_t, const event::error_t, const string &)> ("error", &server::http_proxy_t::errorClient, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие истечения таймаута клиента
	this->_client.on <bool (const event::id_t, const event::action_t, const uint32_t)> ("timeout", &server::http_proxy_t::timeoutClient, this, _1, _2, _3);
}
/**
 * @brief Конструктор
 *
 * @param cts идентификатор шаблона контекста безопасности
 *
 */
awh::server::HttpProxy::HttpProxy(const tls::coder::id_t cts) noexcept :
 server_t(cts), _upstreamPort(0),
 _upstream(upstream_t::NONE),
 _hash(http::auth_t::hash_t::MD5),
 _mode(http::auth_t::mode_t::SIMPLE),
 _scheme(http::auth_t::type_t::NONE), 
 _realm{""}, _upstreamHost{""},
 _upstreamUser{""}, _upstreamPass{""} {
	// Настраиваем сетевые параметры операционной системы
	net::netboost();
	// Устанавливаем функцию обратного вызова на событие подключения клиента к целевому узлу
	this->_client.on <void (const event::id_t, const bool)> ("connect", &server::http_proxy_t::connectClient, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие изменения состояния клиента
	this->_client.on <void (const event::id_t, const event::status_t)> ("state", &server::http_proxy_t::statusClient, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие получения данных от клиента
	this->_client.on <void (const event::id_t, const uint8_t *, const size_t)> ("read", &server::http_proxy_t::readClient, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие ошибок клиента
	this->_client.on <void (const event::id_t, const event::error_t, const string &)> ("error", &server::http_proxy_t::errorClient, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие истечения таймаута клиента
	this->_client.on <bool (const event::id_t, const event::action_t, const uint32_t)> ("timeout", &server::http_proxy_t::timeoutClient, this, _1, _2, _3);
}
/**
 * @brief Конструктор
 *
 * @param cts идентификатор шаблона контекста безопасности
 * @param dns объект DNS-резолвера
 *
 */
awh::server::HttpProxy::HttpProxy(const tls::coder::id_t cts, unit::dns_t * dns) noexcept :
 server_t(cts, dns), _upstreamPort(0),
 _upstream(upstream_t::NONE),
 _hash(http::auth_t::hash_t::MD5),
 _mode(http::auth_t::mode_t::SIMPLE),
 _scheme(http::auth_t::type_t::NONE), 
 _realm{""}, _upstreamHost{""},
 _upstreamUser{""}, _upstreamPass{""} {
	// Настраиваем сетевые параметры операционной системы
	net::netboost();
	// Устанавливаем функцию обратного вызова на событие подключения клиента к целевому узлу
	this->_client.on <void (const event::id_t, const bool)> ("connect", &server::http_proxy_t::connectClient, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие изменения состояния клиента
	this->_client.on <void (const event::id_t, const event::status_t)> ("state", &server::http_proxy_t::statusClient, this, _1, _2);
	// Устанавливаем функцию обратного вызова на событие получения данных от клиента
	this->_client.on <void (const event::id_t, const uint8_t *, const size_t)> ("read", &server::http_proxy_t::readClient, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие ошибок клиента
	this->_client.on <void (const event::id_t, const event::error_t, const string &)> ("error", &server::http_proxy_t::errorClient, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие истечения таймаута клиента
	this->_client.on <bool (const event::id_t, const event::action_t, const uint32_t)> ("timeout", &server::http_proxy_t::timeoutClient, this, _1, _2, _3);
}
/**
 * @brief Деструктор
 *
 */
awh::server::HttpProxy::~HttpProxy() noexcept = default;

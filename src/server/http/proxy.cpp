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
#include <cctype>
#include <cstring>
#include <algorithm>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <sys/fmk.hpp>
#include <sys/log.hpp>
#include <client/socks5.hpp>
#include <client/http/proxy.hpp>
#include <server/http/proxy.hpp>
#include <proto/http/parser/http1/http.hpp>
#include <proto/http/parser/http2/http.hpp>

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
 * @brief Внутренние константы адаптера HTTP/2
 *
 */
namespace {
	/**
	 * Используем пространство имён AWH
	 */
	using namespace awh;

	/**
	 * @brief Предел одновременно обслуживаемых потоков HTTP/2
	 *
	 */
	static constexpr uint32_t H2_MAX_STREAMS = 64;
	/**
	 * @brief Предел ожидания подтверждения собственного SETTINGS в миллисекундах
	 *
	 */
	static constexpr uint32_t H2_SETTINGS_TIMEOUT = 5000;
	/**
	 * @brief Добавка к начальному окну приёма соединения HTTP/2
	 *
	 */
	static constexpr uint32_t H2_WINDOW_INCREMENT = static_cast <uint32_t> (awh::http::h2::proto::MAX_WINDOW_SIZE - awh::http::h2::proto::DEFAULT_WINDOW_SIZE);

	/**
	 * @brief Функция проверки заголовка, запрещённого в HTTP/2
	 *
	 * @param name название заголовка
	 * @return     признак запрещённого заголовка
	 *
	 */
	static __AWH_INLINE__ bool __awh_forbidden_http2_header__(const string_view name) noexcept {
		// Служебные поля соединения и кадрирование HTTP/1.x в HTTP/2 не переходят
		return (
			fmk::compare(name, "te") ||
			fmk::compare(name, "trailer") ||
			fmk::compare(name, "upgrade") ||
			fmk::compare(name, "connection") ||
			fmk::compare(name, "keep-alive") ||
			fmk::compare(name, "proxy-connection") ||
			fmk::compare(name, "transfer-encoding")
		);
	}
	/**
	 * @brief Функция приведения названия заголовка к нижнему регистру HTTP/2
	 *
	 * @param name название заголовка
	 * @return     название заголовка в нижнем регистре
	 *
	 */
	static __AWH_INLINE__ string __awh_lower_http2_header__(const string_view name) noexcept {
		// Название заголовка в нижнем регистре
		string result(name);
		/**
		 * Приводим октеты названия к нижнему регистру
		 */
		for(char & letter : result)
			// Приводим очередной октет к нижнему регистру
			letter = static_cast <char> (::tolower(static_cast <unsigned char> (letter)));
		// Выводим название заголовка в нижнем регистре
		return result;
	}
};

/**
 * @brief Конструктор
 *
 */
awh::server::HttpProxy::Request::Request() noexcept :
 upForward(false), upChunked(false), upResponse(false),
 port(0), eid(0), did(0), host{""}, upTrailers{""},
 upstream(nullptr), resolver(nullptr), module(nullptr) {}

/**
 * @brief Конструктор
 *
 */
awh::server::HttpProxy::Peer::TX::TX() noexcept :
 end(false), reset(false), wakeup(false), sending(false) {}

/**
 * @brief Конструктор
 *
 */
awh::server::HttpProxy::Peer::H2_Stream::H2_Stream() noexcept :
 tunnel(false), paused(false), started(false), retired(false),
 answered(false), submitted(false), endStream(false), sid(0),
 path{""}, body{""}, method{""}, scheme{""},
 protocol{""}, authority{""}, dataQueue{""}, earlyTunnel{""} {}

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
 active(false), failed(false), checked(false),
 sid(0), preface{""}, parser(nullptr) {}

/**
 * @brief Метод завершения клиента вышестоящего прокси пира
 *
 * @param peer параметры пира с фасадом клиента вышестоящего прокси
 *
 */
void awh::server::HttpProxy::dropUpstream(request_t & request) noexcept {
	// Если фасад клиента вышестоящего прокси создан
	if(request.upstream != nullptr){
		// Останавливаем событие клиента вышестоящего прокси
		request.upstream->stop();
		// Создаём запись отложенного разрушения соединения вышестоящего прокси
		request_t retired;
		// Переносим резолвер соединения в запись отложенного разрушения
		retired.resolver = ::move(request.resolver);
		// Переносим фасад клиента в запись отложенного разрушения
		retired.upstream = ::move(request.upstream);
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
	// Удаляем связь DNS-запроса с потоком HTTP/2
	this->_resolveStreams.erase(did);
}
/**
 * @brief Метод настройки протокольного модуля состояния запроса
 *
 * @param request состояние запроса
 *
 */
void awh::server::HttpProxy::setupRequest(request_t & request) noexcept {
	// Создаём протокольный модуль обслуживания запроса
	request.module = make_unique <http::proxy::server_t> ();
	// Устанавливаем режим строгости проверки учётных данных
	request.module->mode(this->_mode);
	// Устанавливаем область авторизации вызова 407
	request.module->realm(this->_realm);
	// Устанавливаем схему авторизации клиентов на прокси
	request.module->scheme(this->_scheme, this->_hash);
	// Если функция проверки пары имя пользователя/пароль установлена
	if(this->_callbacks.checkUser)
		// Передаём функцию проверки учётных данных Basic в модуль запроса
		request.module->callbackCheckUser(this->_callbacks.checkUser);
	// Если функция извлечения пароля пользователя установлена
	if(this->_callbacks.extractPass)
		// Передаём функцию извлечения пароля для схемы Digest в модуль запроса
		request.module->callbackExtractPass(this->_callbacks.extractPass);
	// Если функция извлечения ключа пользователя установлена
	if(this->_callbacks.extractKey)
		// Передаём функцию извлечения ключа для схемы HMAC в модуль запроса
		request.module->callbackExtractKey(this->_callbacks.extractKey);
	// Если функция проверки токена доступа установлена
	if(this->_callbacks.checkToken)
		// Передаём функцию проверки токена для схемы Bearer в модуль запроса
		request.module->callbackCheckToken(this->_callbacks.checkToken);
}
/**
 * @brief Метод выбора состояния запроса пира или потока HTTP/2
 *
 * @param peer параметры пира
 * @param sid  идентификатор потока HTTP/2, ноль для HTTP/1.x
 * @return     состояние выбранного запроса
 *
 */
awh::server::HttpProxy::request_t & awh::server::HttpProxy::requestState(peer_t & peer, const uint32_t sid) noexcept {
	// Идентификатор потока для поиска состояния
	const uint32_t streamId = ((sid != 0) ? sid : peer.sid);
	// Если соединение работает по HTTP/2 — ищем состояние потока
	if(peer.active && (streamId != 0)){
		// Ищем состояние потока HTTP/2
		auto stream = peer.streams.find(streamId);
		// Если состояние потока найдено и не выведено из работы — возвращаем его
		if((stream != peer.streams.end()) && !stream->second.retired)
			// Возвращаем состояние потока
			return stream->second;
	}
	// Возвращаем состояние соединения HTTP/1.x
	return peer;
}
/**
 * @brief Метод обслуживания отложенных состояний потоков HTTP/2
 *
 */
void awh::server::HttpProxy::sweepHTTP2Streams() noexcept {
	// Если накоплены состояния потоков предыдущего прохода — разрушаем их
	if(!this->_retiredStreams.empty())
		// Разрушаем состояния вне функций обратного вызова парсера
		this->_retiredStreams.clear();
	/**
	 * Переносим помеченные состояния потоков всех пиров в хранилище отложенного разрушения
	 */
	for(auto & item : this->_peers){
		/**
		 * Обходим состояния потоков пира и снимаем помеченные записи из карты
		 */
		for(auto i = item.second.streams.begin(); i != item.second.streams.end();){
			// Если поток не выведен из работы — переходим к следующему состоянию
			if(!i->second.retired){
				// Переходим к следующему состоянию потока
				i++;
				// Продолжаем обход
				continue;
			}
			// Состояние потока, выведенного из работы
			request_t & state = i->second;
			// Если исходящий источник приостановлен из-за backpressure — возобновляем его
			if(i->second.paused){
				// Если соединение цели идёт через вышестоящий прокси — возобновляем его клиента
				if(state.upstream != nullptr)
					// Возобновляем клиента вышестоящего прокси
					state.upstream->resume();
				// Если исходящий клиент создан — возобновляем прямое соединение
				else if(state.eid != 0)
					// Возобновляем прямой исходящий клиент
					this->_client.resume(state.eid);
				// Снимаем признак приостановки источника
				i->second.paused = false;
			}
			// Если исходящий клиент потока ещё связан с пиром — удаляем его
			if(state.eid != 0){
				// Ищем связь исходящего клиента с пиром
				auto client = this->_clients.find(state.eid);
				// Если связь найдена — удаляем исходящего клиента
				if(client != this->_clients.end()){
					// Удаляем исходящего клиента целевого узла
					this->_client.destroy(state.eid);
					// Удаляем связь исходящего клиента с пиром
					this->_clients.erase(client);
				}
				// Удаляем привязку исходящего клиента к потоку HTTP/2
				this->_clientStreams.erase(state.eid);
				// Обнуляем идентификатор исходящего клиента
				state.eid = 0;
			}
			// Если для потока создан DNS-запрос — удаляем связь с резолвером
			if(state.did != 0){
				// Удаляем связь DNS-запроса с потоком HTTP/2
				this->dropResolve(state.did);
				// Обнуляем идентификатор DNS-запроса
				state.did = 0;
			}
			// Если за потоком закреплён клиент вышестоящего прокси — завершаем его
			if(state.upstream != nullptr)
				// Завершаем клиента вышестоящего прокси и его резолвер
				this->dropUpstream(state);
			// Переносим состояние потока в хранилище отложенного разрушения
			this->_retiredStreams.push_back(::move(i->second));
			// Откладываем разрушение состояния потока из карты пира
			i = item.second.streams.erase(i);
		}
	}
}
/**
 * @brief Метод отложенного закрытия потока HTTP/2
 *
 * @param peer параметры пира
 * @param sid  идентификатор потока HTTP/2
 *
 */
void awh::server::HttpProxy::retireHTTP2Stream(peer_t & peer, const uint32_t sid) noexcept {
	// Ищем состояние потока HTTP/2
	auto stream = peer.streams.find(sid);
	// Если состояние потока не найдено — закрывать нечего
	if(stream == peer.streams.end())
		// Выходим из функции
		return;
	// Если поток уже выведен из работы — повторная пометка не нужна
	if(stream->second.retired)
		// Выходим из функции
		return;
	// Помечаем поток ожидающим безопасного разрушения
	stream->second.retired = true;
	// Если закрываемый поток был активным — снимаем активный идентификатор
	if(peer.sid == sid)
		// Сбрасываем активный идентификатор потока
		peer.sid = 0;
}
/**
 * @brief Метод проверки признака отложенного закрытия потока HTTP/2
 *
 * @param peer параметры пира
 * @param sid  идентификатор потока HTTP/2, ноль для активного потока
 * @return     признак отложенного закрытия потока
 *
 */
bool awh::server::HttpProxy::http2StreamRetired(const peer_t & peer, const uint32_t sid) const noexcept {
	// Идентификатор потока для проверки состояния
	const uint32_t streamId = ((sid != 0) ? sid : peer.sid);
	// Если соединение не работает по HTTP/2 или поток не выбран — закрытых потоков нет
	if(!peer.active || (streamId == 0))
		// Возвращаем отрицательный результат
		return false;
	// Ищем состояние потока HTTP/2
	auto stream = peer.streams.find(streamId);
	// Если состояние потока не найдено — закрытых потоков нет
	if(stream == peer.streams.end())
		// Возвращаем отрицательный результат
		return false;
	// Возвращаем признак отложенного закрытия потока
	return stream->second.retired;
}
/**
 * @brief Метод обслуживания разобранного запроса пира
 *
 * @param eid  идентификатор пира
 * @param peer параметры пира с разобранным запросом
 *
 */
void awh::server::HttpProxy::serveRequest(const event::id_t eid, peer_t & peer, const uint32_t sid) noexcept {
	// Состояние выбранного запроса
	request_t & state = this->requestState(peer, sid);
	// Если авторизация клиентов на прокси настроена
	if(this->_scheme != http::auth_t::type_t::NONE){
		// Если учётные данные запроса не прошли проверку
		if(!state.module->authorize(state.ctx)){
			// Собираем ответ 407 с вызовом авторизации
			state.module->challenge(state.ctx);
			// Отправляем вызов авторизации, сохраняя соединение пира
			this->sendResponse(eid, peer, false, sid);
			// Вызываем функцию обратного вызова на событие аутентификации клиента
			this->_callback.call <void (const event::id_t, const bool)> ("auth", eid, false);
			// Выходим из функции
			return;
		}
		// Вызываем функцию обратного вызова на событие аутентификации клиента
		this->_callback.call <void (const event::id_t, const bool)> ("auth", eid, true);
	}
	// Сохраняем имя узла адресата для исходящего соединения
	state.host = state.ctx.host;
	// Порт адресата по умолчанию зависит от режима: туннель CONNECT — 443, пересылка FORWARD — 80
	const uint16_t defport = ((state.ctx.mode == http::proxy::server_t::mode_t::FORWARD) ? static_cast <uint16_t> (80) : static_cast <uint16_t> (443));
	// Сохраняем порт адресата (явный порт запроса либо порт по умолчанию для режима)
	state.port = ((state.ctx.port != 0) ? state.ctx.port : defport);
	// Получаем семейство адресов для подключения к целевому узлу
	const event::family_t family = this->_unit->server.family(eid);
	/**
	 * Определяем тип имени узла адресата
	 */
	switch(static_cast <uint8_t> (this->_unit->addr.host(state.host))){
		// Если адресат является литералом IPv4
		case static_cast <uint8_t> (net::type_t::IPV4):
		// Если адресат является литералом IPv6
		case static_cast <uint8_t> (net::type_t::IPV6):
			// Открываем исходящее соединение по литералу адреса
			this->openTarget(eid, peer, family, nullptr, sid);
		break;
		// Если адресат является доменным именем
		default: {
			// Если DNS-резолвер не установлен или не находится в рабочем состоянии
			if((this->_dns.client == nullptr) || !this->_dns.client->working()){
				// Собираем ответ о недоступности целевого узла
				state.module->failure(state.ctx, 502);
				// Отправляем ответ и закрываем пира
				this->sendResponse(eid, peer, true, sid);
				// Выходим из функции
				return;
			}
			// Создаём идентификатор резолвера для текущего пира
			state.did = this->_dns.client->issue();
			// Добавляем связь DNS-резолвера и идентификатора пира
			auto ret = this->_resolves.emplace(state.did, eid);
			// Если выбран поток HTTP/2 — запоминаем его идентификатор
			if(sid != 0)
				// Добавляем связь DNS-запроса с потоком HTTP/2
				this->_resolveStreams.emplace(state.did, sid);
			// Если резолвинг доменного имени не выполнен
			if(!this->_dns.client->resolve(ret.first->first, family, state.host, this->_dns.alive.load(std::memory_order_acquire))){
				// Удаляем связь DNS-резолвера и идентификатора пира
				this->dropResolve(ret.first->first);
				// Обнуляем идентификатор DNS-резолвера
				state.did = 0;
				// Собираем ответ о недоступности целевого узла
				state.module->failure(state.ctx, 502);
				// Отправляем ответ и закрываем пира
				this->sendResponse(eid, peer, true, sid);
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
void awh::server::HttpProxy::forwardResponse(const event::id_t eid, peer_t & peer, const uint32_t sid) noexcept {
	// Состояние выбранного запроса
	request_t & state = this->requestState(peer, sid);
	// Помечаем ответ через вышестоящий прокси выданным клиенту пира
	state.upResponse = true;
	// Если целевой узел переключил протокол (101) — устанавливаем туннель, сохраняя соединение цели
	if((state.ctx.mode == http::proxy::server_t::mode_t::TUNNEL) && (state.ctx.code == 101)){
		// Собираем ответ 101 Switching Protocols клиенту
		if(state.module->switchProtocol(state.ctx)){
			// Отправляем ответ переключения протокола клиенту, не закрывая пира
			if(this->sendResponse(eid, peer, false, sid)){
				// Если соединение цели идёт через вышестоящий прокси — туннель перекачивается в пространстве пользователя
				if(state.upstream != nullptr)
					// Вызываем функцию обратного вызова на событие успешного подключения
					this->_callback.call <void (const event::id_t, const event::id_t, const bool)> ("connect", static_cast <event::id_t> (this->_id.eid), eid, true);
				// Если HTTP/2 активен — splicing общего соединения запрещён
				else if(peer.active)
					// Вызываем функцию обратного вызова на событие успешного подключения
					this->_callback.call <void (const event::id_t, const event::id_t, const bool)> ("connect", static_cast <event::id_t> (this->_id.eid), eid, true);
				// Если объединение событий пира и исходящего клиента не выполнено
				else if(!this->_unit->server.splice(eid, state.eid) || !this->_unit->server.splice(state.eid, eid)) {
					// Удаляем исходящего клиента целевого узла
					this->_client.destroy(state.eid);
					// Удаляем связь между исходящим клиентом и пиром
					this->_clients.erase(state.eid);
					// Обнуляем идентификатор исходящего клиента пира
					state.eid = 0;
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
			state.module->failure(state.ctx, 502);
			// Отправляем ответ и закрываем пира
			this->sendResponse(eid, peer, true, sid);
		}
		// Выходим из функции (соединение цели сохраняется для туннеля)
		return;
	}
	// Сохраняем идентификатор исходящего клиента целевого узла до возможного удаления пира
	const event::id_t origin = state.eid;
	// Если ответ целевого узла разобран полностью
	if(state.ctx.state == http::proxy::server_t::state_t::COMPLETED){
		// Собираем пересылаемый ответ клиенту из ответа целевого узла
		state.module->response(state.ctx, state.ctx.code, state.ctx.headers, state.ctx.body, state.ctx.trailers);
	// Если ответ целевого узла не собран
	} else
		// Собираем ответ о недоступности целевого узла
		state.module->failure(state.ctx, 502);
	// Отправляем ответ клиенту; закрываем пира, если модуль отметил соединение закрытым
	this->sendResponse(eid, peer, (state.ctx.state == http::proxy::server_t::state_t::BROKEN), sid);
	// Если исходящий клиент целевого узла создан — завершаем одноразовое соединение
	if(origin != 0){
		// Удаляем исходящего клиента целевого узла
		this->_client.destroy(origin);
		// Удаляем связь между исходящим клиентом и пиром
		this->_clients.erase(origin); this->_clientStreams.erase(origin);
		// Обнуляем идентификатор исходящего клиента пира
		state.eid = 0;
	// Если соединение цели идёт через вышестоящий прокси — останавливаем его без разрушения фасада
	} else if(state.upstream != nullptr)
		// Останавливаем клиента вышестоящего прокси (разрушение отложено до безопасного момента)
		state.upstream->stop();
	// Если модуль выдал следующий запрос конвейера — обслуживаем его
	if(state.ctx.state == http::proxy::server_t::state_t::REQUEST)
		// Обслуживаем следующий разобранный запрос пира
		this->serveRequest(eid, peer, sid);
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
bool awh::server::HttpProxy::sendResponse(const event::id_t eid, peer_t & peer, const bool dropPeer, const uint32_t sid) noexcept {
	// Состояние выбранного запроса
	request_t & state = this->requestState(peer, sid);
	// Идентификатор потока для выдачи ответа
	const uint32_t streamId = ((sid != 0) ? sid : peer.sid);
	// Если пир обслуживается адаптером HTTP/2 — выдаём ответ кадрами
	if(peer.active && (peer.parser != nullptr) && (streamId != 0))
		// Выдаём собранный ответ кадрами HTTP/2
		return this->sendHTTP2Response(peer, dropPeer, sid);
	// Размер буфера данных ответа
	size_t size = 0;
	// Буфер данных ответа
	uint8_t * buffer = nullptr;
	// Если извлечение буфера данных ответа не выполнено
	if(!state.module->buffer(&buffer, size, state.ctx)){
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
	state.module->consume(size);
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
 * @brief Метод выдачи накопленных данных потока кадрами DATA HTTP/2
 *
 * @param peer параметры пира
 * @param sid  идентификатор потока HTTP/2
 * @return     результат выдачи данных
 *
 */
bool awh::server::HttpProxy::flushHTTP2Stream(peer_t & peer, const uint32_t sid) noexcept {
	// Ищем состояние потока HTTP/2
	auto stream = peer.streams.find(sid);
	// Если состояние потока не найдено либо выведено из работы — выдача невозможна
	if((stream == peer.streams.end()) || stream->second.retired)
		// Возвращаем отрицательный результат
		return false;
	// Если сигнал writable пришёл реентерабельно — откладываем повторную выдачу
	if(stream->second.tx.sending){
		// Запоминаем необходимость повторной выдачи после текущего вызова sendData
		stream->second.tx.wakeup = true;
		// Возвращаем положительный результат
		return true;
	}
	// Помечаем активную передачу данных для защиты очереди от реентерабельного изменения
	stream->second.tx.sending = true;
	// Состояние выбранного запроса
	request_t & state = stream->second;
	/**
	 * Передаём данные порциями до короткого приёма, закрытого окна либо опустошения очереди
	 */
	while(!stream->second.dataQueue.empty()){
		// Сбрасываем признак повторной выдачи перед очередным обращением к парсеру
		stream->second.tx.wakeup = false;
		// Размер очередной порции данных с учётом верхнего порога парсера
		const size_t chunk = ::min(stream->second.dataQueue.size(), static_cast <size_t> (http::parser_http2_t::SEND_HIGH_WATER));
		// Признак финальной порции данных потока
		const bool last = (stream->second.tx.end && (chunk == stream->second.dataQueue.size()));
		// Число октетов, принятых парсером в кадры DATA
		const size_t sent = peer.parser->sendData(sid, stream->second.dataQueue.data(), chunk, last);
		// Если парсер не принял данных — ждём сигнала writable либо WINDOW_UPDATE
		if(sent == 0)
			// Прекращаем выдачу до открытия окна
			break;
		// Удаляем принятую часть из очереди потока
		stream->second.dataQueue.erase(0, sent);
		// Если принята не вся порция — ждём готовности потока принять остаток
		if(sent < chunk)
			// Прекращаем выдачу до сигнала writable
			break;
	}
	// Снимаем защиту очереди от реентерабельного изменения
	stream->second.tx.sending = false;
	// Если writable пришёл во время передачи — повторяем выдачу после выхода из sendData
	if(stream->second.tx.wakeup && !stream->second.dataQueue.empty()){
		// Сбрасываем признак повторной выдачи
		stream->second.tx.wakeup = false;
		// Повторяем выдачу с актуальным состоянием очереди
		return this->flushHTTP2Stream(peer, sid);
	}
	// Если очередь опустошена и поток помечен к завершению либо сбросу — выполняем отложенную реакцию
	if(stream->second.dataQueue.empty() && (stream->second.tx.end || stream->second.tx.reset)){
		// Если после ответа об ошибке требуется сбросить поток — отправляем RST_STREAM
		if(stream->second.tx.reset && !stream->second.retired){
			// Отправляем RST_STREAM для потока с ошибкой
			peer.parser->sendRstStream(sid, http::parser_http2_t::error_t::INTERNAL_ERROR);
			// Откладываем разрушение состояния потока
			this->retireHTTP2Stream(peer, sid);
		}
		// Снимаем признаки завершения и сброса потока
		stream->second.tx.end = false; stream->second.tx.reset = false;
	}
	// Если очередь выросла выше high-water — приостанавливаем исходящий источник
	if((stream->second.dataQueue.size() >= static_cast <size_t> (http::parser_http2_t::SEND_HIGH_WATER)) && !stream->second.paused){
		// Если соединение цели идёт через вышестоящий прокси — приостанавливаем его клиента
		if(state.upstream != nullptr)
			// Приостанавливаем клиента вышестоящего прокси
			stream->second.paused = state.upstream->pause();
		// Если исходящий клиент создан — приостанавливаем прямое соединение
		else if(state.eid != 0)
			// Приостанавливаем прямой исходящий клиент
			stream->second.paused = this->_client.pause(state.eid);
	// Если очередь опустилась ниже low-water — возобновляем ранее приостановленный источник
	} else if(stream->second.paused && (stream->second.dataQueue.size() <= static_cast <size_t> (http::parser_http2_t::SEND_LOW_WATER))) {
		// Если соединение цели идёт через вышестоящий прокси — возобновляем его клиента
		if(state.upstream != nullptr)
			// Возобновляем клиента вышестоящего прокси
			state.upstream->resume();
		// Если исходящий клиент создан — возобновляем прямое соединение
		else if(state.eid != 0)
			// Возобновляем прямой исходящий клиент
			this->_client.resume(state.eid);
		// Снимаем признак приостановки источника
		stream->second.paused = false;
	}
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод передачи разобранного запроса HTTP/2 в модуль HTTP/1.x
 *
 * @param eid  идентификатор пира
 * @param peer параметры пира
 * @param sid  идентификатор потока HTTP/2
 * @return     результат постановки запроса на обслуживание
 *
 */
bool awh::server::HttpProxy::submitHTTP2Request(const event::id_t eid, peer_t & peer, const uint32_t sid) noexcept {
	// Искомое состояние потока HTTP/2
	auto stream = peer.streams.find(sid);
	// Если состояние потока не найдено, выведено из работы либо запрос уже передан
	if((stream == peer.streams.end()) || stream->second.retired || stream->second.submitted)
		// Возвращаем отрицательный результат
		return false;
	// Проводное представление запроса HTTP/1.1
	string wire = "";
	// Цель запроса в absolute-form либо authority-form
	string target = "";
	// Помечаем запрос переданным в модуль HTTP/1.x
	stream->second.submitted = true;
	// Признак CONNECT
	const bool connect = fmk::compare(stream->second.method, "CONNECT");
	// Если :protocol указан вне CONNECT — запрос некорректен
	if(!stream->second.protocol.empty() && !connect)
		// Возвращаем отрицательный результат
		return false;
	// Если запрос CONNECT — целью является authority-form
	if(connect)
		// Устанавливаем цель CONNECT
		target = stream->second.authority;
	// Если путь уже absolute-form — оставляем его без изменений
	else if((stream->second.path.rfind("http://", 0) == 0) || (stream->second.path.rfind("https://", 0) == 0))
		// Устанавливаем цель из пути запроса
		target = stream->second.path;
	// Иначе собираем absolute-form из схемы, полномочий и пути
	else {
		// Устанавливаем схему по умолчанию
		const string scheme = (stream->second.scheme.empty() ? "http" : stream->second.scheme);
		// Устанавливаем путь по умолчанию
		const string path = (stream->second.path.empty() ? "/" : stream->second.path);
		// Собираем absolute-form цель запроса
		target = (scheme + "://" + stream->second.authority + path);
	}
	// Если цель запроса пустая — запрос не может быть обслужен
	if(target.empty()){
		// Собираем ответ о некорректном запросе
		request_t & state = stream->second; state.module->failure(state.ctx, 400);
		// Выдаём ответ кадрами HTTP/2
		this->sendHTTP2Response(peer, true, sid);
		// Возвращаем отрицательный результат
		return false;
	}
	// Формируем стартовую строку HTTP/1.1
	wire = (stream->second.method + " " + target + " HTTP/1.1\r\n");
	// Если полномочия получены — формируем заголовок Host
	if(!stream->second.authority.empty())
		// Дописываем заголовок Host
		wire += ("Host: " + stream->second.authority + "\r\n");
	// Если заявлен протокол расширенного CONNECT — переносим его в проводной запрос
	if(!stream->second.protocol.empty())
		// Дописываем заголовок протокола туннеля
		wire += ("X-AWH-Tunnel-Protocol: " + stream->second.protocol + "\r\n");
	/**
	 * Переносим обычные заголовки запроса в проводное представление
	 */
	for(const http::h2::hpack::field_t & field : stream->second.headers)
		// Дописываем очередной заголовок запроса
		wire += (field.name + ": " + field.value + "\r\n");
	// Если тело запроса непустое — объявляем его длину
	if(!stream->second.body.empty())
		// Дописываем длину тела запроса
		wire += ("Content-Length: " + ::to_string(stream->second.body.size()) + "\r\n");
	// Завершаем блок заголовков запроса
	wire += "\r\n";
	// Дописываем тело запроса
	wire += stream->second.body;
	// Готовим протокольный модуль к новому запросу
	request_t & state = stream->second; state.module->reset(state.ctx);
	// Разбираем проводное представление запроса модулем HTTP/1.x
	this->readHTTP1(eid, peer, reinterpret_cast <const uint8_t *> (wire.data()), wire.size(), sid);
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод выдачи собранного ответа кадрами HTTP/2
 *
 * @param peer     параметры пира с собранным ответом модуля
 * @param dropPeer закрыть пира после отправки ответа об ошибке
 * @return         результат отправки ответа
 *
 */
bool awh::server::HttpProxy::sendHTTP2Response(peer_t & peer, const bool dropPeer, const uint32_t sid) noexcept {
	// Идентификатор потока для выдачи ответа
	const uint32_t streamId = ((sid != 0) ? sid : peer.sid);
	// Если поток уже выведен из работы — ответ не выдаём
	if((streamId != 0) && this->http2StreamRetired(peer, streamId))
		// Возвращаем отрицательный результат
		return false;
	// Размер буфера данных ответа
	size_t size = 0;
	// Буфер данных ответа
	uint8_t * buffer = nullptr;
	// Состояние выбранного запроса
	request_t & state = this->requestState(peer, streamId);
	// Если извлечение буфера данных ответа не выполнено
	if(!state.module->buffer(&buffer, size, state.ctx)){
		// Если требуется закрыть поток после ответа об ошибке
		if(dropPeer && (streamId != 0)){
			// Отправляем RST_STREAM для потока с ошибкой
			peer.parser->sendRstStream(streamId, http::parser_http2_t::error_t::INTERNAL_ERROR);
			// Откладываем разрушение состояния потока
			this->retireHTTP2Stream(peer, streamId);
		}
		// Возвращаем отрицательный результат
		return false;
	}
	// Тело проводного ответа
	string body = "";
	// Код состояния проводного ответа
	uint16_t code = 0;
	// Поля заголовков ответа HTTP/2
	vector <http::h2::hpack::field_t> fields;
	// Парсер проводного ответа HTTP/1.x
	http::parser_http_t response(http::direct_t::RESPONSE);
	// Регистрируем извлечение кода состояния из провайдера ответа
	response.on(http::parser_http_t::provider_callback_t([&code](const uint32_t, const http::provider_t * provider, const bool) noexcept -> bool {
		// Если получен провайдер финальных заголовков ответа
		if((provider != nullptr) && (provider->direct == http::direct_t::RESPONSE))
			// Запоминаем код состояния ответа
			code = static_cast <const http::response_t *> (provider)->code;
		// Продолжаем разбор
		return true;
	}));
	// Регистрируем перенос обычных заголовков ответа в HTTP/2
	response.on(http::parser_http_t::header_callback_t([&fields](const uint32_t, const string_view name, const string_view value, const http::parser_t::part_t part) noexcept -> bool {
		// Если заголовок не трейлер и не относится к служебным полям соединения — переносим его
		if((part != http::parser_t::part_t::TRAILER) && !::__awh_forbidden_http2_header__(name))
			// Дописываем поле в набор заголовков HTTP/2
			fields.emplace_back(::__awh_lower_http2_header__(name), string(value));
		// Продолжаем разбор
		return true;
	}));
	// Регистрируем накопление тела проводного ответа
	response.on(http::parser_http_t::data_callback_t([&body](const uint32_t, const void * data, const size_t length, const bool) noexcept -> bool {
		// Накапливаем очередной фрагмент тела ответа
		body.append(reinterpret_cast <const char *> (data), length);
		// Продолжаем разбор
		return true;
	}));
	// Разбираем проводной ответ модуля proxy-сервера
	response.parse(buffer, size);
	// Финализируем ответ, кадрируемый закрытием соединения
	response.eof();
	// Если код состояния не извлечён — считаем ответ недоступным
	if(code == 0)
		// Устанавливаем код недоступности шлюза
		code = 502;
	// Дописываем псевдо-заголовок статуса перед обычными полями
	fields.insert(fields.begin(), http::h2::hpack::field_t(":status", ::to_string(code)));
	// Признак установленного туннеля поверх потока HTTP/2
	const bool tunnel = ((state.ctx.mode == http::proxy::server_t::mode_t::TUNNEL) && (state.ctx.state == http::proxy::server_t::state_t::COMPLETED));
	// Искомое состояние активного потока HTTP/2
	auto stream = peer.streams.find(streamId);
	// Если состояние потока найдено — помечаем ответ выданным
	if(stream != peer.streams.end()){
		// Помечаем ответ HEADERS выданным
		stream->second.answered = true;
		// Запоминаем туннельный режим потока
		stream->second.tunnel = tunnel;
	}
	// Отправляем заголовки ответа кадром HEADERS
	peer.parser->sendHeaders(streamId, fields, (!tunnel && body.empty() && !dropPeer));
	// Если туннель установлен и ранние данные уже накоплены — пересылаем их цели
	if(tunnel && (stream != peer.streams.end()) && !stream->second.earlyTunnel.empty()){
		// Если соединение цели идёт через вышестоящий прокси — пересылаем ранние данные его клиенту
		if(state.upstream != nullptr)
			// Отправляем ранние данные через вышестоящий прокси
			state.upstream->send(stream->second.earlyTunnel.data(), stream->second.earlyTunnel.size());
		// Если исходящий клиент пира создан — пересылаем ранние данные напрямую
		else if(state.eid != 0)
			// Отправляем ранние данные целевому узлу
			this->_client.send(state.eid, stream->second.earlyTunnel.data(), stream->second.earlyTunnel.size());
		// Очищаем буфер ранних данных туннеля
		stream->second.earlyTunnel.clear();
	}
	// Если тело ответа непустое — ставим его в очередь кадров DATA
	if(!body.empty()){
		// Если после ответа об ошибке поток требуется сбросить — откладываем сброс до конца тела
		if(dropPeer && (stream != peer.streams.end()) && (streamId != 0))
			// Помечаем отложенный сброс потока
			stream->second.tx.reset = true;
		// Ставим тело ответа в очередь кадров DATA
		const bool queued = this->queueHTTP2Data(peer, reinterpret_cast <const uint8_t *> (body.data()), body.size(), (!tunnel && !dropPeer), streamId);
		// Потребляем отправленные байты ответа в модуле
		state.module->consume(size);
		// Если данные не поставлены в очередь — сбрасываем поток
		if(!queued){
			// Отправляем RST_STREAM для потока с ошибкой
			peer.parser->sendRstStream(streamId, http::parser_http2_t::error_t::INTERNAL_ERROR);
			// Откладываем разрушение состояния потока
			this->retireHTTP2Stream(peer, streamId);
			// Возвращаем отрицательный результат
			return false;
		}
		// Возвращаем положительный результат
		return true;
	}
	// Потребляем отправленные байты ответа в модуле
	state.module->consume(size);
	// Если требуется закрыть поток после ответа об ошибке
	if(dropPeer && (streamId != 0)){
		// Отправляем RST_STREAM для потока с ошибкой
		peer.parser->sendRstStream(streamId, http::parser_http2_t::error_t::INTERNAL_ERROR);
		// Откладываем разрушение состояния потока
		this->retireHTTP2Stream(peer, streamId);
	}
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод постановки данных потока в очередь кадров DATA HTTP/2
 *
 * @param peer      параметры пира
 * @param buffer    буфер данных потока
 * @param size      размер данных потока
 * @param endStream признак завершения потока
 * @param sid       идентификатор потока HTTP/2, ноль для активного потока
 * @return          результат постановки данных в очередь
 *
 */
bool awh::server::HttpProxy::queueHTTP2Data(peer_t & peer, const uint8_t * buffer, const size_t size, const bool endStream, const uint32_t sid) noexcept {
	// Идентификатор потока для выдачи данных
	const uint32_t streamId = ((sid != 0) ? sid : peer.sid);
	// Если адаптер HTTP/2 не готов принять данные потока — постановка невозможна
	if(!peer.active || (peer.parser == nullptr) || (streamId == 0))
		// Возвращаем отрицательный результат
		return false;
	// Ищем состояние потока HTTP/2
	auto stream = peer.streams.find(streamId);
	// Если состояние потока не найдено либо выведено из работы — данные не принимаем
	if((stream == peer.streams.end()) || stream->second.retired)
		// Возвращаем отрицательный результат
		return false;
	// Если буфер данных непустой — дописываем его в очередь потока
	if(size > 0)
		// Дописываем данные в очередь кадров DATA
		stream->second.dataQueue.append(reinterpret_cast <const char *> (buffer), size);
	// Если получен признак завершения потока — запоминаем его до опустошения очереди
	if(endStream)
		// Помечаем завершение потока после выдачи очереди
		stream->second.tx.end = true;
	// Передаём накопленные данные парсеру с учётом окон и короткого приёма
	return this->flushHTTP2Stream(peer, streamId);
}
/**
 * @brief Метод выдачи данных туннеля кадром DATA HTTP/2
 *
 * @param eid       идентификатор пира
 * @param peer      параметры пира
 * @param buffer    буфер данных туннеля
 * @param size      размер данных туннеля
 * @param endStream признак завершения потока
 * @return          результат отправки данных
 *
 */
bool awh::server::HttpProxy::sendHTTP2Data(const event::id_t eid, peer_t & peer, const uint8_t * buffer, const size_t size, const bool endStream, const uint32_t sid) noexcept {
	// Идентификатор потока для выдачи данных
	const uint32_t streamId = ((sid != 0) ? sid : peer.sid);
	// Если пир обслуживается адаптером HTTP/2 — данные уходят кадром DATA
	if(peer.active && (peer.parser != nullptr) && (streamId != 0))
		// Ставим данные в очередь кадров DATA с учётом flow control
		return this->queueHTTP2Data(peer, buffer, size, endStream, streamId);
	// Отправляем данные туннеля клиенту в проводном виде HTTP/1.x
	return (this->_unit->server.send(eid, buffer, size) == size);
}
/**
 * @brief Метод обработки истечения таймаута события сервера
 *
 * @param eid    идентификатор клиента
 * @param action тип действия истёкшего таймаута
 * @param delay  задержка таймаута в миллисекундах
 * @param ctx    промежуточный контекст для передачи в функцию обратного вызова
 * @return       нужно ли завершить клиента после истечения таймаута
 *
 */
bool awh::server::HttpProxy::timeout(const event::id_t eid, const event::action_t action, const uint32_t delay, void * ctx) noexcept {
	// Ищем пира, которому принадлежит истёкший таймаут
	auto entry = this->_peers.find(eid);
	// Если таймаут SETTINGS HTTP/2 истёк до подтверждения — закрываем соединение
	if((entry != this->_peers.end()) && entry->second.active && (entry->second.parser != nullptr) &&
	   (action == event::action_t::READ) && !entry->second.parser->isSettingsAcked()){
		// Отправляем GOAWAY с кодом SETTINGS_TIMEOUT
		entry->second.parser->sendGoaway(http::parser_http2_t::error_t::SETTINGS_TIMEOUT);
		// Удаляем подключённого пира
		this->_unit->server.destroy(eid);
		// Возвращаем признак завершения клиента
		return true;
	}
	// Передаём остальные таймауты базовому фасаду сервера
	return server_t::timeout(eid, action, delay, ctx);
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
void awh::server::HttpProxy::openTarget(const event::id_t eid, peer_t & peer, const event::family_t family, const net::addr_t * addr, const uint32_t sid) noexcept {
	// Состояние выбранного запроса
	request_t & state = this->requestState(peer, sid);
	// Если исходящие соединения идут через вышестоящий прокси
	if(this->_upstream != upstream_t::NONE){
		// Открываем соединение через фасад клиента вышестоящего прокси
		this->openUpstream(eid, peer, family, addr, sid);
		// Выходим из функции
		return;
	}
	// Создаём исходящего клиента для подключения к целевому узлу
	state.eid = this->_client.issue(family, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем опции события исходящего клиента
	if(this->_client.setOptions(state.eid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY)){
		// Извлекаем сетевой интерфейс пира для подключения к целевому узлу
		const string & iface = this->_unit->server.getIface(eid);
		// Устанавливаем интерфейс для подключения к целевому узлу
		if(this->_client.setIface(state.eid, iface)){
			// Устанавливаем адрес целевого узла: разрешённый адрес либо литерал имени узла
			const bool target = ((addr != nullptr) ? this->_client.setTarget(state.eid, addr) : this->_client.setTarget(state.eid, state.host));
			// Если адрес и порт целевого узла установлены
			if(target && this->_client.setTargetPort(state.eid, state.port)){
				// Получаем идентификатор функции обратного вызова готовности
				const callback_t::id_t fid = this->_callback.id("ready");
				// Если функция обратного вызова готовности установлена
				if(this->_callback.is(fid)){
					// Получаем адрес для подключения к целевому узлу
					const string & address = this->_client.getTarget(state.eid);
					// Вызываем функцию обратного вызова готовности
					this->_callback.call <void (const event::id_t, const event::family_t, const string &, const string &)> (fid, eid, family, address, address);
				}
				// Вызываем функцию обратного вызова на событие разрешения подключения
				this->_callback.call <void (const event::id_t, const event::id_t)> ("accept", static_cast <event::id_t> (this->_id.eid), eid);
				// Если фиксация настроек события исходящего клиента выполнена
				if(this->_client.commit(state.eid)){
					// Если подключение к целевому узлу выполнено
					if(this->_client.connect(state.eid)){
						// Если запуск события исходящего клиента не выполнен
						if(!this->_client.launch(state.eid)){
							// Если функция обратного вызова ошибок не установлена
							if(!this->_callback.is("error")){
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("Creating client for peer ID=%u is failed", __PRETTY_FUNCTION__, {eid, static_cast <uint16_t> (family), sid}, log::flag_t::WARNING, eid);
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
							uint16_t options = this->_client.getOptions(state.eid);
							// Если опция AUTO_RECONNECT установлена
							if(options & event::options::AUTO_RECONNECT){
								// Сбрасываем опцию AUTO_RECONNECT для события исходящего клиента
								options &= ~event::options::AUTO_RECONNECT;
								// Устанавливаем опции события исходящего клиента
								this->_client.setOptions(state.eid, options);
							}
							// Добавляем связь между исходящим клиентом и пиром, которому он принадлежит
							this->_clients.emplace(state.eid, eid);
							// Если выбран поток HTTP/2 — запоминаем его идентификатор
							if(sid != 0)
								// Добавляем связь исходящего клиента с потоком HTTP/2
								this->_clientStreams.emplace(state.eid, sid);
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
								log::debug("Connection to the target \"%s:%u\" is failed", __PRETTY_FUNCTION__, {eid, static_cast <uint16_t> (family), sid}, log::flag_t::WARNING, this->_client.getTarget(state.eid).c_str(), state.port);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("Connection to the target \"%s:%u\" is failed", log::flag_t::WARNING, this->_client.getTarget(state.eid).c_str(), state.port);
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
							log::debug("Client parameters were not committed for peer ID=%u", __PRETTY_FUNCTION__, {eid, static_cast <uint16_t> (family), sid}, log::flag_t::WARNING, eid);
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
	if(state.eid != 0){
		// Удаляем исходящего клиента
		this->_client.destroy(state.eid);
		// Обнуляем идентификатор исходящего клиента
		state.eid = 0;
	}
	// Собираем ответ о недоступности целевого узла
	state.module->failure(state.ctx, 502);
	// Отправляем ответ и закрываем пира
	this->sendResponse(eid, peer, true, sid);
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
void awh::server::HttpProxy::openUpstream(const event::id_t eid, peer_t & peer, const event::family_t family, const net::addr_t * addr, const uint32_t sid) noexcept {
	// Состояние выбранного запроса
	request_t & state = this->requestState(peer, sid);
	// Если за пиром уже закреплён клиент вышестоящего прокси
	if(state.upstream != nullptr){
		// Создаём запись отложенного разрушения прежнего соединения
		peer_t retired;
		// Останавливаем событие прежнего клиента вышестоящего прокси
		state.upstream->stop();
		// Переносим резолвер прежнего соединения в запись отложенного разрушения
		retired.resolver = ::move(state.resolver);
		// Переносим фасад прежнего клиента в запись отложенного разрушения
		retired.upstream = ::move(state.upstream);
		// Добавляем прежнее соединение в список отложенного разрушения
		this->_retired.push_back(::move(retired));
	}
	// Вычисляем строковый литерал адреса целевого узла для конечной точки туннеля
	string target = state.host;
	// Если адрес целевого узла разрешён DNS-резолвером
	if(addr != nullptr){
		// Устанавливаем разрешённый адрес в конвертер представлений
		this->_unit->addr.source(addr);
		// Получаем строковый литерал разрешённого адреса
		target = static_cast <string> (this->_unit->addr);
	}
	// Создаём собственный DNS-резолвер соединения через вышестоящий прокси
	state.resolver = make_unique <unit::dns_t> (family);
	/**
	 * Создаём фасад клиента вышестоящего прокси по настроенному типу
	 */
	switch(static_cast <uint8_t> (this->_upstream)){
		// Если цепочка идёт через вышестоящий прокси SOCKS5
		case static_cast <uint8_t> (upstream_t::SOCKS5): {
			// Создаём фасад клиента SOCKS5 на собственном резолвере пира
			auto client = make_unique <client::socks5_t> (state.resolver.get());
			// Устанавливаем конечную точку туннеля: целевой узел за вышестоящим прокси
			client->endpoint(target, state.port);
			// Если учётные данные для вышестоящего прокси заданы
			if(!this->_upstreamUser.empty())
				// Устанавливаем пару имя/пароль для авторизации на вышестоящем прокси
				client->setUser(this->_upstreamUser, this->_upstreamPass);
			// Закрепляем фасад клиента SOCKS5 за пиром
			state.upstream = ::move(client);
		} break;
		// Если цепочка идёт через вышестоящий HTTP-прокси
		default: {
			// Создаём фасад клиента HTTP-прокси на собственном резолвере пира
			auto client = make_unique <client::http_proxy_t> (state.resolver.get());
			// Если запрос клиента требует пересылки обычного HTTP-запроса
			if(state.ctx.mode == http::proxy::server_t::mode_t::FORWARD)
				// Устанавливаем режим пересылки запросов через вышестоящий прокси
				client->mode(http::proxy::client_t::mode_t::FORWARD);
			// Устанавливаем конечную точку туннеля: целевой узел за вышестоящим прокси
			client->endpoint(target, state.port);
			// Если учётные данные для вышестоящего прокси заданы
			if(!this->_upstreamUser.empty())
				// Устанавливаем пару имя/пароль для авторизации на вышестоящем прокси
				client->setUser(this->_upstreamUser, this->_upstreamPass);
			// Закрепляем фасад клиента HTTP-прокси за пиром
			state.upstream = ::move(client);
		} break;
	}
	// Сбрасываем признак кадрирования тела ответа механизмом chunked
	state.upChunked = false;
	// Сбрасываем признак выдачи ответа через вышестоящий прокси
	state.upResponse = false;
	// Очищаем накопленные трейлеры ответа вышестоящего прокси
	state.upTrailers.clear();
	// Помечаем пересылку через вышестоящий HTTP-прокси в режиме FORWARD
	state.upForward = ((this->_upstream == upstream_t::HTTP) && (state.ctx.mode == http::proxy::server_t::mode_t::FORWARD));
	// Создаём событие клиента вышестоящего прокси потокового транспорта поверх TCP
	state.upstream->init(family, event::type_t::STREAM, event::protocol_t::TCP);
	// Устанавливаем опции события клиента вышестоящего прокси
	state.upstream->setOptions(event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY);
	// Извлекаем сетевой интерфейс пира для подключения к вышестоящему прокси
	const string & iface = this->_unit->server.getIface(eid);
	// Устанавливаем интерфейс для подключения к вышестоящему прокси
	state.upstream->setIface(iface);
	// Устанавливаем адрес вышестоящего прокси
	state.upstream->setTarget(this->_upstreamHost);
	// Устанавливаем порт вышестоящего прокси
	state.upstream->setTargetPort(this->_upstreamPort);
	// Получаем идентификатор функции обратного вызова готовности
	const callback_t::id_t fid = this->_callback.id("ready");
	// Если функция обратного вызова готовности установлена
	if(this->_callback.is(fid))
		// Вызываем функцию обратного вызова готовности
		this->_callback.call <void (const event::id_t, const event::family_t, const string &, const string &)> (fid, eid, family, this->_upstreamHost, this->_upstreamHost);
	// Вызываем функцию обратного вызова на событие разрешения подключения
	this->_callback.call <void (const event::id_t, const event::id_t)> ("accept", static_cast <event::id_t> (this->_id.eid), eid);
	// Устанавливаем функцию обратного вызова на событие установки туннеля через вышестоящий прокси
	state.upstream->on <void (const bool)> ("connect", &server::http_proxy_t::connectUpstream, this, eid, state.upstream.get(), sid, _1);
	// Устанавливаем функцию обратного вызова на событие изменения состояния клиента вышестоящего прокси
	state.upstream->on <void (const event::status_t)> ("state", &server::http_proxy_t::statusUpstream, this, eid, state.upstream.get(), sid, _1);
	// Устанавливаем функцию обратного вызова на событие получения данных от вышестоящего прокси
	state.upstream->on <void (const uint8_t *, const size_t)> ("read", &server::http_proxy_t::readUpstream, this, eid, state.upstream.get(), sid, _1, _2);
	// Устанавливаем функцию обратного вызова на событие готовности головы ответа вышестоящего HTTP-прокси
	state.upstream->on <void (const uint16_t, const vector <pair <string, string>> &)> ("response", &server::http_proxy_t::responseUpstream, this, eid, state.upstream.get(), sid, _1, _2);
	// Устанавливаем функцию обратного вызова на событие готовности трейлеров ответа вышестоящего HTTP-прокси
	state.upstream->on <void (const vector <pair <string, string>> &)> ("trailer", &server::http_proxy_t::trailerUpstream, this, eid, state.upstream.get(), sid, _1);
	// Устанавливаем функцию обратного вызова на событие завершения ответа вышестоящего HTTP-прокси
	state.upstream->on <void ()> ("completed", &server::http_proxy_t::completedUpstream, this, eid, state.upstream.get(), sid);
	// Устанавливаем функцию обратного вызова на событие ошибок клиента вышестоящего прокси
	state.upstream->on <void (const event::error_t, const string &)> ("error", &server::http_proxy_t::errorUpstream, this, eid, sid, _1, _2);
	// Устанавливаем функцию обратного вызова на событие истечения таймаута клиента вышестоящего прокси
	state.upstream->on <bool (const event::action_t, const uint32_t)> ("timeout", &server::http_proxy_t::timeoutUpstream, this, eid, sid, _1, _2);
	// Запускаем клиента вышестоящего прокси (подключение выполняется фасадом на статусе LAUNCHED)
	state.upstream->start();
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
			// Идентификатор потока HTTP/2 для исходящего клиента
			uint32_t sid = 0;
			// Ищем идентификатор исходящего клиента в списке сопоставления с пирами
			auto entry = this->_clients.find(eid);
			// Ищем привязку исходящего клиента к потоку HTTP/2
			auto binding = this->_clientStreams.find(eid);
			// Если привязка найдена — запоминаем идентификатор потока
			if(binding != this->_clientStreams.end())
				// Запоминаем идентификатор потока HTTP/2
				sid = binding->second;
			// Если идентификатор исходящего клиента найден
			if(entry != this->_clients.end()){
				// Ищем пира, которому принадлежит исходящий клиент
				auto linked = this->_peers.find(entry->second);
				// Если пир найден в списке активных пиров
				if(linked != this->_peers.end()){
					// Если поток уже выведен из работы — событие не обслуживаем
					if((sid != 0) && this->http2StreamRetired(linked->second, sid))
						// Выходим из функции
						return;
					// Состояние выбранного запроса
					request_t & state = this->requestState(linked->second, sid);
					// Если подключение к целевому узлу не выполнено
					if(!ok){
						// Собираем ответ о недоступности целевого узла
						state.module->failure(state.ctx, 502);
						// Отправляем ответ и закрываем пира
						this->sendResponse(entry->second, linked->second, true, sid);
						// Если исходящий клиент был создан
						if(state.eid != 0){
							// Удаляем исходящего клиента
							this->_client.destroy(state.eid);
							// Обнуляем идентификатор исходящего клиента
							state.eid = 0;
						}
						// Удаляем связь между исходящим клиентом и пиром
						this->_clients.erase(entry); this->_clientStreams.erase(eid);
						// Выходим из функции
						return;
					}
					// Если запрос клиента требует пересылки обычного HTTP-запроса
					if(state.ctx.mode == http::proxy::server_t::mode_t::FORWARD){
						// Буфер собранного запроса к целевому узлу в origin-form
						string request = "";
						// Если запрос к целевому узлу собран
						if(state.module->forwardRequest(state.ctx, request)){
							// Отправляем запрос целевому узлу
							this->_client.send(state.eid, request.data(), request.size());
							// Вызываем функцию обратного вызова на событие успешного подключения
							this->_callback.call <void (const event::id_t, const event::id_t, const bool)> ("connect", static_cast <event::id_t> (this->_id.eid), entry->second, true);
						// Если запрос к целевому узлу не собран
						} else
							// Выдаём ответ о недоступности целевого узла и завершаем соединение
							this->forwardResponse(entry->second, linked->second, sid);
						// Выходим из функции
						return;
					}
					// Собираем успешный ответ на запрос CONNECT и устанавливаем туннель
					if(state.module->established(state.ctx)){
						// Если отправка ответа прокси-клиенту не выполнена
						if(!this->sendResponse(entry->second, linked->second, false, sid)){
							// Удаляем подключённого пира
							this->_unit->server.destroy(entry->second);
							// Выходим из функции
							return;
						}
						// Если HTTP/2 активен — splicing общего соединения запрещён
						if(linked->second.active){
							// Если накоплены ранние данные туннеля — пересылаем их целевому узлу
							if(!state.rx.empty()){
								// Отправляем ранние данные туннеля целевому узлу
								this->_client.send(state.eid, state.rx.data(), state.rx.size());
								// Очищаем буфер накопления ранних данных туннеля
								state.rx.clear();
							}
							// Вызываем функцию обратного вызова на событие успешного подключения
							this->_callback.call <void (const event::id_t, const event::id_t, const bool)> ("connect", static_cast <event::id_t> (this->_id.eid), entry->second, true);
						// Если объединение событий пира и исходящего клиента не выполнено
						} else if(!this->_unit->server.splice(entry->second, state.eid) || !this->_unit->server.splice(state.eid, entry->second)) {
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
							if(!state.rx.empty()){
								// Отправляем ранние данные туннеля целевому узлу
								this->_client.send(state.eid, state.rx.data(), state.rx.size());
								// Очищаем буфер накопления ранних данных туннеля
								state.rx.clear();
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
	// Идентификатор потока HTTP/2 для исходящего клиента
	uint32_t sid = 0;
	// Ищем идентификатор исходящего клиента в списке сопоставления с пирами
	auto entry = this->_clients.find(eid);
	// Ищем привязку исходящего клиента к потоку HTTP/2
	auto binding = this->_clientStreams.find(eid);
	// Если привязка найдена — запоминаем идентификатор потока
	if(binding != this->_clientStreams.end())
		// Запоминаем идентификатор потока HTTP/2
		sid = binding->second;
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
				// Если пир не найден — закрываем соединение целиком
				if(linked == this->_peers.end())
					// Удаляем подключённого пира
					this->_unit->server.destroy(peer);
				// Если пир найден — обслуживаем состояние выбранного запроса
				else {
					// Если поток уже выведен из работы — событие не обслуживаем
					if((sid != 0) && this->http2StreamRetired(linked->second, sid))
						// Выходим из функции
						return;
					// Состояние выбранного запроса
					request_t & state = this->requestState(linked->second, sid);
					// Если запрос требует пересылки обычного HTTP-запроса
					if(state.ctx.mode == http::proxy::server_t::mode_t::FORWARD){
						// Если ответ целевого узла ещё не собран — дочитываем тело, кадрируемое закрытием
						if((state.ctx.state != http::proxy::server_t::state_t::COMPLETED) && (state.ctx.state != http::proxy::server_t::state_t::BROKEN))
							// Уведомляем модуль о закрытии соединения целевым узлом
							state.module->eofResponse(state.ctx);
						// Соединение целевого узла уже закрыто движком — снимаем связь без повторного удаления клиента
						this->_clients.erase(eid); this->_clientStreams.erase(eid);
						// Обнуляем идентификатор исходящего клиента пира
						state.eid = 0;
						// Выдаём пересылаемый ответ клиенту
						this->forwardResponse(peer, linked->second, sid);
					// Если соединение работает по HTTP/2 — сбрасываем только поток
					} else if(linked->second.active && (sid != 0)) {
						// Отправляем RST_STREAM для закрытого потока HTTP/2
						linked->second.parser->sendRstStream(sid, http::parser_http2_t::error_t::INTERNAL_ERROR);
						// Удаляем состояние закрытого потока
						this->retireHTTP2Stream(linked->second, sid);
						// Удаляем привязку исходящего клиента к потоку
						this->_clientStreams.erase(eid);
					// В HTTP/1.x закрываем соединение целиком
					} else
						// Удаляем подключённого пира
						this->_unit->server.destroy(peer);
				}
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
	// Идентификатор потока HTTP/2 для исходящего клиента
	uint32_t sid = 0;
	// Ищем идентификатор исходящего клиента в списке сопоставления с пирами
	auto entry = this->_clients.find(eid);
	// Ищем привязку исходящего клиента к потоку HTTP/2
	auto binding = this->_clientStreams.find(eid);
	// Если привязка найдена — запоминаем идентификатор потока
	if(binding != this->_clientStreams.end())
		// Запоминаем идентификатор потока HTTP/2
		sid = binding->second;
	// Если идентификатор исходящего клиента найден
	if(entry != this->_clients.end()){
		// Ищем пира, которому принадлежит исходящий клиент
		auto linked = this->_peers.find(entry->second);
		// Если пир найден в списке активных пиров
		if(linked != this->_peers.end()){
			// Если поток уже выведен из работы — событие не обслуживаем
			if((sid != 0) && this->http2StreamRetired(linked->second, sid))
				// Выходим из функции
				return;
			// Состояние выбранного запроса
			request_t & state = this->requestState(linked->second, sid);
			// Если запрос клиента требует пересылки обычного HTTP-запроса
			if(state.ctx.mode == http::proxy::server_t::mode_t::FORWARD){
				// Разбираем входящие данные ответа целевого узла
				const size_t consumed = state.module->parseResponse(buffer, size, state.ctx);
				// Если ответ целевого узла разобран полностью либо обмен сломан
				if((state.ctx.state == http::proxy::server_t::state_t::COMPLETED) || (state.ctx.state == http::proxy::server_t::state_t::BROKEN))
					// Выдаём пересылаемый ответ клиенту и завершаем соединение с целевым узлом
					this->forwardResponse(entry->second, linked->second, sid);
				// Если протокол переключён и за ответом 101 остались ранние данные туннеля
				if((state.ctx.mode == http::proxy::server_t::mode_t::TUNNEL) && (state.ctx.state == http::proxy::server_t::state_t::COMPLETED) && (consumed < size))
					// Отправляем ранние данные туннеля прокси-клиенту кадром DATA
					this->sendHTTP2Data(entry->second, linked->second, buffer + consumed, size - consumed, false, sid);
				// Выходим из функции
				return;
			}
			// Если туннель установлен — перекачиваем данные целевого узла клиенту
			if(state.ctx.state == http::proxy::server_t::state_t::COMPLETED)
				// Отправляем данные целевого узла прокси-клиенту кадром DATA
				this->sendHTTP2Data(entry->second, linked->second, buffer, size, false, sid);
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
 * @param sid    идентификатор потока HTTP/2, ноль для HTTP/1.x
 *
 */
void awh::server::HttpProxy::completedUpstream(const event::id_t eid, client_t * source, const uint32_t sid) noexcept {
	// Ищем пира, которому принадлежит клиент вышестоящего прокси
	auto linked = this->_peers.find(eid);
	// Если пир найден в списке активных пиров
	if(linked != this->_peers.end()){
		// Если поток уже выведен из работы — событие не обслуживаем
		if((sid != 0) && this->http2StreamRetired(linked->second, sid))
			// Выходим из функции
			return;
		// Состояние выбранного запроса
		request_t & state = this->requestState(linked->second, sid);
		// Если событие выдано прежним клиентом вышестоящего прокси — выходим
		if(source != state.upstream.get())
			// Выходим из функции
			return;
		// Если ответ через вышестоящий прокси уже выдан клиенту пира
		if(state.upResponse)
			// Выходим из функции
			return;
		// Если тело ответа кадрируется chunked и ответ ещё не собран полностью
		if(state.upChunked && (state.ctx.state != http::proxy::server_t::state_t::COMPLETED) && (state.ctx.state != http::proxy::server_t::state_t::BROKEN)){
			// Собираем завершающий чанк с накопленными трейлерами ответа
			const string tail = ("0\r\n" + state.upTrailers + "\r\n");
			// Разбираем завершающий чанк ответа целевого узла
			state.module->parseResponse(tail.data(), tail.size(), state.ctx);
		}
		// Если ответ ещё не собран полностью — кадрирование закрытием соединения
		if((state.ctx.state != http::proxy::server_t::state_t::COMPLETED) && (state.ctx.state != http::proxy::server_t::state_t::BROKEN))
			// Уведомляем модуль о закрытии соединения целевым узлом
			state.module->eofResponse(state.ctx);
		// Выдаём пересылаемый ответ клиенту пира
		this->forwardResponse(eid, linked->second, sid);
	}
}
/**
 * @brief Метод обработки событий установки туннеля через вышестоящий прокси
 *
 * @param eid    идентификатор пира
 * @param source указатель на фасад клиента вышестоящего прокси, выдавший событие
 * @param sid    идентификатор потока HTTP/2, ноль для HTTP/1.x
 * @param ok     результат установки туннеля
 *
 */
void awh::server::HttpProxy::connectUpstream(const event::id_t eid, client_t * source, const uint32_t sid, const bool ok) noexcept {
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
				// Если поток уже выведен из работы — событие не обслуживаем
				if((sid != 0) && this->http2StreamRetired(linked->second, sid))
					// Выходим из функции
					return;
				// Состояние выбранного запроса
				request_t & state = this->requestState(linked->second, sid);
				// Если событие выдано прежним клиентом вышестоящего прокси — выходим
				if(source != state.upstream.get())
					// Выходим из функции
					return;
				// Если туннель через вышестоящий прокси не установлен
				if(!ok){
					// Помечаем ответ через вышестоящий прокси выданным
					state.upResponse = true;
					// Собираем ответ о недоступности целевого узла
					state.module->failure(state.ctx, 502);
					// Отправляем ответ и закрываем пира
					this->sendResponse(eid, linked->second, true, sid);
					// Останавливаем клиента вышестоящего прокси
					if(state.upstream != nullptr)
						// Останавливаем событие клиента вышестоящего прокси
						state.upstream->stop();
					// Выходим из функции
					return;
				}
				// Если запрос клиента требует пересылки обычного HTTP-запроса
				if(state.ctx.mode == http::proxy::server_t::mode_t::FORWARD){
					// Буфер собранного запроса к целевому узлу в origin-form
					string request = "";
					// Если запрос к целевому узлу собран
					if(state.module->forwardRequest(state.ctx, request)){
						// Отправляем запрос целевому узлу сквозь туннель вышестоящего прокси
						state.upstream->send(request.data(), request.size());
						// Вызываем функцию обратного вызова на событие успешного подключения
						this->_callback.call <void (const event::id_t, const event::id_t, const bool)> ("connect", static_cast <event::id_t> (this->_id.eid), eid, true);
					// Если запрос к целевому узлу не собран
					} else
						// Выдаём ответ о недоступности целевого узла и завершаем соединение
						this->forwardResponse(eid, linked->second, sid);
					// Выходим из функции
					return;
				}
				// Собираем успешный ответ на запрос CONNECT и устанавливаем туннель
				if(state.module->established(state.ctx)){
					// Если отправка ответа прокси-клиенту не выполнена
					if(!this->sendResponse(eid, linked->second, false, sid)){
						// Удаляем подключённого пира
						this->_unit->server.destroy(eid);
						// Выходим из функции
						return;
					}
					// Если накоплены ранние данные туннеля — пересылаем их целевому узлу
					if(!state.rx.empty()){
						// Отправляем ранние данные туннеля сквозь туннель вышестоящего прокси
						state.upstream->send(state.rx.data(), state.rx.size());
						// Очищаем буфер накопления ранних данных туннеля
						state.rx.clear();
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
				log::debug("%s", __PRETTY_FUNCTION__, {eid, sid, ok}, log::flag_t::CRITICAL, error.what());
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
 * @param sid    идентификатор потока HTTP/2, ноль для HTTP/1.x
 * @param status новый статус клиента вышестоящего прокси
 *
 */
void awh::server::HttpProxy::statusUpstream(const event::id_t eid, client_t * source, const uint32_t sid, const event::status_t status) noexcept {
	// Ищем пира, которому принадлежит клиент вышестоящего прокси
	auto linked = this->_peers.find(eid);
	// Если пир найден в списке активных пиров
	if(linked != this->_peers.end()){
		// Если поток уже выведен из работы — событие не обслуживаем
		if((sid != 0) && this->http2StreamRetired(linked->second, sid))
			// Выходим из функции
			return;
		// Состояние выбранного запроса
		request_t & state = this->requestState(linked->second, sid);
		// Если событие выдано прежним клиентом вышестоящего прокси — выходим
		if(source != state.upstream.get())
			// Выходим из функции
			return;
		/**
		 * Обрабатываем статус события
		 */
		switch(static_cast <uint8_t> (status)){
			// Если статус уничтожения
			case static_cast <uint8_t> (event::status_t::DESTROYED): {
				// Если запрос клиента требует пересылки обычного HTTP-запроса
				if(state.ctx.mode == http::proxy::server_t::mode_t::FORWARD){
					// Если ответ через вышестоящий прокси ещё не выдан клиенту пира
					if(!state.upResponse){
						// Если ответ целевого узла ещё не собран — дочитываем тело, кадрируемое закрытием
						if((state.ctx.state != http::proxy::server_t::state_t::COMPLETED) && (state.ctx.state != http::proxy::server_t::state_t::BROKEN))
							// Уведомляем модуль о закрытии соединения целевым узлом
							state.module->eofResponse(state.ctx);
						// Выдаём пересылаемый ответ клиенту
						this->forwardResponse(eid, linked->second, sid);
					}
				// Если соединение работает по HTTP/2 — сбрасываем только поток
				} else if((sid != 0) && linked->second.active) {
					// Отправляем RST_STREAM для закрытого потока HTTP/2
					linked->second.parser->sendRstStream(sid, http::parser_http2_t::error_t::INTERNAL_ERROR);
					// Откладываем разрушение состояния потока
					this->retireHTTP2Stream(linked->second, sid);
				// В HTTP/1.x закрываем соединение целиком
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
 * @param sid     идентификатор потока HTTP/2, ноль для HTTP/1.x
 * @param error   код ошибки
 * @param message сообщение об ошибке
 *
 */
void awh::server::HttpProxy::errorUpstream(const event::id_t eid, const uint32_t sid, const event::error_t error, const string & message) noexcept {
	// Ищем пира, которому принадлежит клиент вышестоящего прокси
	auto linked = this->_peers.find(eid);
	// Если поток уже выведен из работы — уведомление не выдаём
	if((linked != this->_peers.end()) && (sid != 0) && this->http2StreamRetired(linked->second, sid))
		// Выходим из функции
		return;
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
 * @param sid    идентификатор потока HTTP/2, ноль для HTTP/1.x
 * @param action тип действия для истекшего таймаута
 * @param delay  задержка таймаута в миллисекундах
 * @return       нужно ли завершить клиента после истечения таймаута
 *
 */
bool awh::server::HttpProxy::timeoutUpstream(const event::id_t eid, const uint32_t sid, const event::action_t action, const uint32_t delay) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или сервер находится в рабочем состоянии
	if(this->_dns.client != nullptr ? this->_dns.client->working() : (this->_unit != nullptr ? this->_unit->server.working() : false)){
		// Ищем пира, которому принадлежит клиент вышестоящего прокси
		auto linked = this->_peers.find(eid);
		// Если поток уже выведен из работы — завершаем клиента без внешнего уведомления
		if((linked != this->_peers.end()) && (sid != 0) && this->http2StreamRetired(linked->second, sid))
			// Возвращаем положительный результат
			return true;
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
 * @param sid    идентификатор потока HTTP/2, ноль для HTTP/1.x
 * @param buffer буфер данных клиента вышестоящего прокси
 * @param size   размер данных клиента вышестоящего прокси
 *
 */
void awh::server::HttpProxy::readUpstream(const event::id_t eid, client_t * source, const uint32_t sid, const uint8_t * buffer, const size_t size) noexcept {
	// Ищем пира, которому принадлежит клиент вышестоящего прокси
	auto linked = this->_peers.find(eid);
	// Если пир найден в списке активных пиров
	if(linked != this->_peers.end()){
		// Если поток уже выведен из работы — событие не обслуживаем
		if((sid != 0) && this->http2StreamRetired(linked->second, sid))
			// Выходим из функции
			return;
		// Состояние выбранного запроса
		request_t & state = this->requestState(linked->second, sid);
		// Если событие выдано прежним клиентом вышестоящего прокси — выходим
		if(source != state.upstream.get())
			// Выходим из функции
			return;
		// Если запрос клиента требует пересылки обычного HTTP-запроса
		if(state.ctx.mode == http::proxy::server_t::mode_t::FORWARD){
			// Если тело ответа вышестоящего HTTP-прокси кадрируется механизмом chunked
			if(state.upForward && state.upChunked){
				// Восстанавливаем проводное представление фрагмента тела ответа (чанк)
				const string chunk = (fmk::format("%zx", size) + "\r\n" + string(reinterpret_cast <const char *> (buffer), size) + "\r\n");
				// Разбираем восстановленный чанк ответа целевого узла
				state.module->parseResponse(chunk.data(), chunk.size(), state.ctx);
			// Данные ответа поступают в проводном виде
			} else
				// Разбираем входящие данные ответа целевого узла
				state.module->parseResponse(buffer, size, state.ctx);
			// Если ответ целевого узла разобран полностью либо обмен сломан
			if((state.ctx.state == http::proxy::server_t::state_t::COMPLETED) || (state.ctx.state == http::proxy::server_t::state_t::BROKEN))
				// Выдаём пересылаемый ответ клиенту и завершаем соединение с целевым узлом
				this->forwardResponse(eid, linked->second, sid);
			// Выходим из функции
			return;
		}
		// Если туннель установлен — перекачиваем данные целевого узла клиенту
		if(state.ctx.state == http::proxy::server_t::state_t::COMPLETED)
			// Отправляем данные целевого узла прокси-клиенту кадром DATA
			this->sendHTTP2Data(eid, linked->second, buffer, size, false, sid);
	}
}
/**
 * @brief Метод обработки событий готовности трейлеров ответа вышестоящего HTTP-прокси
 *
 * @param eid      идентификатор пира
 * @param source   указатель на фасад клиента вышестоящего прокси, выдавший событие
 * @param sid      идентификатор потока HTTP/2, ноль для HTTP/1.x
 * @param trailers трейлеры ответа
 *
 */
void awh::server::HttpProxy::trailerUpstream(const event::id_t eid, client_t * source, const uint32_t sid, const vector <pair <string, string>> & trailers) noexcept {
	// Ищем пира, которому принадлежит клиент вышестоящего прокси
	auto linked = this->_peers.find(eid);
	// Если пир найден в списке активных пиров
	if(linked != this->_peers.end()){
		// Если поток уже выведен из работы — событие не обслуживаем
		if((sid != 0) && this->http2StreamRetired(linked->second, sid))
			// Выходим из функции
			return;
		// Состояние выбранного запроса
		request_t & state = this->requestState(linked->second, sid);
		// Если событие выдано прежним клиентом вышестоящего прокси — выходим
		if(source != state.upstream.get())
			// Выходим из функции
			return;
		/**
		 * Накапливаем трейлеры ответа в проводном представлении
		 */
		for(const auto & field : trailers)
			// Добавляем трейлер ответа в проводное представление
			state.upTrailers += (field.first + ": " + field.second + "\r\n");
	}
}
/**
 * @brief Метод обработки событий готовности головы ответа вышестоящего HTTP-прокси
 *
 * @param eid     идентификатор пира
 * @param source  указатель на фасад клиента вышестоящего прокси, выдавший событие
 * @param sid     идентификатор потока HTTP/2, ноль для HTTP/1.x
 * @param code    код состояния ответа
 * @param headers заголовки ответа
 *
 */
void awh::server::HttpProxy::responseUpstream(const event::id_t eid, client_t * source, const uint32_t sid, const uint16_t code, const vector <pair <string, string>> & headers) noexcept {
	// Ищем пира, которому принадлежит клиент вышестоящего прокси
	auto linked = this->_peers.find(eid);
	// Если пир найден в списке активных пиров
	if(linked != this->_peers.end()){
		// Если поток уже выведен из работы — событие не обслуживаем
		if((sid != 0) && this->http2StreamRetired(linked->second, sid))
			// Выходим из функции
			return;
		// Состояние выбранного запроса
		request_t & state = this->requestState(linked->second, sid);
		// Если событие выдано прежним клиентом вышестоящего прокси — выходим
		if(source != state.upstream.get())
			// Выходим из функции
			return;
		// Восстанавливаем стартовую строку ответа
		string head = ("HTTP/1.1 " + ::to_string(code) + " \r\n");
		// Сбрасываем признак кадрирования тела ответа механизмом chunked
		state.upChunked = false;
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
				state.upChunked = true;
		}
		// Завершаем блок заголовков ответа пустой строкой
		head += "\r\n";
		// Разбираем восстановленную голову ответа целевого узла
		state.module->parseResponse(head.data(), head.size(), state.ctx);
		// Если обмен сломан на голове ответа целевого узла
		if(state.ctx.state == http::proxy::server_t::state_t::BROKEN)
			// Выдаём ответ о недоступности целевого узла и завершаем соединение
			this->forwardResponse(eid, linked->second, sid);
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
			// Разрушаем отложенные состояния потоков HTTP/2 вне колбэков парсера
			this->sweepHTTP2Streams();
			// Если идентификатор сервера соответствует идентификатору HTTP-прокси
			if(eid == this->_id.eid){
				// Добавляем пира в список активных пиров
				auto ret = this->_peers.emplace(cid, peer_t{});
				// Если пир был добавлен успешно
				if(ret.second){
					// Устанавливаем опции события подключённого пира
					if(this->_unit->server.setOptions(cid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::REUSE_PORT | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY)){
						// Настраиваем протокольный модуль состояния пира
						this->setupRequest(ret.first->second);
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
			// Разрушаем отложенные состояния потоков HTTP/2 вне колбэков парсера
			this->sweepHTTP2Streams();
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
						/**
						 * Завершаем исходящие соединения всех потоков HTTP/2
						 */
						for(auto & item : entry->second.streams){
							// Состояние запроса потока HTTP/2
							request_t & state = item.second;
							// Если исходящий клиент потока создан — удаляем его
							if(state.eid != 0){
								// Удаляем исходящий клиент потока
								this->_client.destroy(state.eid);
								// Удаляем связь исходящего клиента с пиром
								this->_clients.erase(state.eid);
								// Удаляем связь исходящего клиента с потоком HTTP/2
								this->_clientStreams.erase(state.eid);
							}
							// Если для потока создан DNS-запрос — удаляем связь с резолвером
							if(state.did != 0)
								// Удаляем связь DNS-резолвера и состояния запроса
								this->dropResolve(state.did);
							// Если за потоком закреплён клиент вышестоящего прокси — завершаем его
							if(state.upstream != nullptr)
								// Завершаем клиента вышестоящего прокси и его резолвер
								this->dropUpstream(state);
						}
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
		// Разрушаем отложенные состояния потоков HTTP/2 вне колбэков парсера
		this->sweepHTTP2Streams();
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Ищем пира, которому принадлежит идентификатор
			auto entry = this->_peers.find(eid);
			// Если пир для этого идентификатора найден
			if(entry != this->_peers.end()){
				// Если соединение уже работает по HTTP/2 — все октеты принадлежат кадрам
				if(entry->second.active){
					// Разбираем входящие кадры адаптером HTTP/2
					this->readHTTP2(eid, entry->second, buffer, size);
					// Выходим из функции
					return;
				}
				// Если туннель HTTP/1.x установлен — последующие байты принадлежат прикладному обмену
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
				// Если данные обработаны адаптером HTTP/2 — дальнейший разбор не выполняем
				if(this->readHTTP2(eid, entry->second, buffer, size))
					// Выходим из функции
					return;
				// Разбираем входящие данные запросов клиента протокольным модулем HTTP/1.x
				this->readHTTP1(eid, entry->second, buffer, size);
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
	// Идентификатор потока HTTP/2 для DNS-запроса
	uint32_t sid = 0;
	// Ищем идентификатор DNS-запроса для получения идентификатора пира
	auto entry = this->_resolves.find(id);
	// Ищем привязку DNS-запроса к потоку HTTP/2
	auto binding = this->_resolveStreams.find(id);
	// Если привязка найдена — запоминаем идентификатор потока
	if(binding != this->_resolveStreams.end())
		// Запоминаем идентификатор потока HTTP/2
		sid = binding->second;
	// Если идентификатор DNS-запроса найден
	if(entry != this->_resolves.end()){
		// Получаем идентификатор пира, которому принадлежит этот DNS-запрос
		const event::id_t peer = entry->second;
		// Ищем пира в списке активных пиров
		auto linked = this->_peers.find(peer);
		// Если пир найден в списке активных пиров
		if(linked != this->_peers.end()){
			// Если поток не выведен из работы — выдаём ответ о недоступности целевого узла
			if((sid == 0) || !this->http2StreamRetired(linked->second, sid)){
				// Состояние выбранного запроса
				request_t & state = this->requestState(linked->second, sid);
				// Собираем ответ о недоступности целевого узла
				state.module->failure(state.ctx, 502);
				// Отправляем ответ и закрываем пира
				this->sendResponse(peer, linked->second, true, sid);
			}
		}
		// Удаляем связь DNS-резолвера и идентификатора пира
		this->_resolves.erase(entry); this->_resolveStreams.erase(id);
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
			// Идентификатор потока HTTP/2 для DNS-запроса
			uint32_t sid = 0;
			// Ищем идентификатор DNS-запроса для получения идентификатора пира
			auto entry = this->_resolves.find(id);
			// Ищем привязку DNS-запроса к потоку HTTP/2
			auto binding = this->_resolveStreams.find(id);
			// Если привязка найдена — запоминаем идентификатор потока
			if(binding != this->_resolveStreams.end())
				// Запоминаем идентификатор потока HTTP/2
				sid = binding->second;
			// Если идентификатор DNS-запроса найден
			if(entry != this->_resolves.end()){
				// Получаем идентификатор пира, которому принадлежит DNS-запрос
				const event::id_t peer = entry->second;
				// Ищем пира в списке активных пиров
				auto linked = this->_peers.find(peer);
				// Если пир найден в списке активных пиров
				if(linked != this->_peers.end()){
					// Если поток не выведен из работы — открываем исходящее соединение
					if((sid == 0) || !this->http2StreamRetired(linked->second, sid))
						// Открываем исходящее соединение по разрешённому адресу целевого узла
						this->openTarget(peer, linked->second, family, addr, sid);
				}
				// Удаляем связь DNS-резолвера и идентификатора пира
				this->_resolves.erase(entry); this->_resolveStreams.erase(id);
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
 * @brief Метод распознавания и обслуживания соединения HTTP/2 пира
 *
 * @param eid    идентификатор пира
 * @param peer   параметры пира
 * @param buffer буфер входящих данных
 * @param size   размер входящих данных
 * @return       признак обработки данных адаптером HTTP/2
 *
 */
bool awh::server::HttpProxy::readHTTP2(const event::id_t eid, peer_t & peer, const uint8_t * buffer, const size_t size) noexcept {
	// Число октетов текущей порции, добавленных в преамбулу
	size_t count = 0;
	// Буфер объединённых входящих октетов для преамбулы и текущей порции
	string input = "";
	// Если протокол соединения ещё не определён — накапливаем преамбулу HTTP/2
	if(!peer.checked){
		// Добавляем доступные октеты до полного размера преамбулы HTTP/2
		count = std::min(size, (http::h2::proto::PREFACE.size() - peer.preface.size()));
		// Накапливаем октеты преамбулы из текущей порции
		peer.preface.append(reinterpret_cast <const char *> (buffer), count);
		// Сверяем накопленные октеты с началом преамбулы HTTP/2
		const bool matched = (::memcmp(peer.preface.data(), http::h2::proto::PREFACE.data(), peer.preface.size()) == 0);
		// Если накопленные октеты не принадлежат преамбуле HTTP/2 — возвращаем их в HTTP/1.x
		if(!matched){
			// Помечаем протокол соединения как HTTP/1.x
			peer.checked = true;
			// Собираем накопленные октеты и хвост текущей порции
			input.assign(peer.preface);
			// Дописываем хвост текущей порции после накопленных октетов
			input.append(reinterpret_cast <const char *> (buffer + count), size - count);
			// Очищаем буфер преамбулы соединения
			peer.preface.clear();
			// Разбираем объединённую порцию протокольным модулем HTTP/1.x
			this->readHTTP1(eid, peer, reinterpret_cast <const uint8_t *> (input.data()), input.size());
			// Выходим из функции
			return true;
		// Если преамбула получена целиком — поднимаем адаптер HTTP/2
		} else if(peer.preface.size() == http::h2::proto::PREFACE.size()) {
			// Помечаем обмен с клиентом как HTTP/2
			peer.active = true;
			// Помечаем протокол соединения как определённый
			peer.checked = true;
			// Собираем преамбулу и хвост текущей порции для разбора кадров
			input.assign(peer.preface);
			// Дописываем хвост текущей порции после преамбулы
			input.append(reinterpret_cast <const char *> (buffer + count), size - count);
			// Очищаем буфер преамбулы соединения
			peer.preface.clear();
			// Создаём парсер сессии HTTP/2 в роли сервера
			peer.parser = make_unique <http::Parser_HTTP2> (http::direct_t::REQUEST);
			// Создаём собственные параметры SETTINGS соединения
			http::parser_http2_t::settings_t settings;
			// Разрешаем расширенный CONNECT RFC 8441
			settings.enableConnectProtocol = 1;
			// Ограничиваем число одновременно обслуживаемых потоков
			settings.maxConcurrentStreams = H2_MAX_STREAMS;
			// Применяем собственные параметры SETTINGS соединения
			peer.parser->settings(settings);
			// Регистрируем отправку исходящих кадров HTTP/2 пиру
			peer.parser->on(http::parser_http2_t::write_callback_t([this, eid](const void * frame, const size_t frameSize) noexcept {
				// Ищем пира, которому принадлежит исходящий кадр
				auto linked = this->_peers.find(eid);
				// Если пир уже выведен из работы — кадр никуда не отправляем
				if(linked == this->_peers.end())
					// Выходим из функции
					return;
				// Если кадр отправлен не целиком — помечаем ошибку адаптера
				if(this->_unit->server.send(eid, frame, frameSize) != frameSize)
					// Запоминаем ошибку отправки исходящего кадра
					linked->second.failed = true;
			}));
			// Регистрируем готовность потока принять очередную часть данных DATA
			peer.parser->on(http::parser_http2_t::writable_callback_t([this, eid](const uint32_t sid) noexcept {
				// Ищем пира, которому принадлежит готовый поток
				auto linked = this->_peers.find(eid);
				// Если пир уже выведен из работы — данные никуда не отправляем
				if(linked == this->_peers.end())
					// Выходим из функции
					return;
				// Если поток уже выведен из работы — досылка не нужна
				if(this->http2StreamRetired(linked->second, sid))
					// Выходим из функции
					return;
				// Передаём накопленную часть данных потока парсеру
				this->flushHTTP2Stream(linked->second, sid);
			}));
			// Регистрируем открытие нового потока HTTP/2
			peer.parser->on(http::parser_http2_t::begin_callback_t([this, eid](const uint32_t sid) noexcept -> bool {
				// Ищем пира, которому принадлежит новый поток
				auto linked = this->_peers.find(eid);
				// Если пир уже выведен из работы — поток не обслуживаем
				if(linked == this->_peers.end())
					// Отвергаем поток
					return false;
				// Если достигнут предел параллельных потоков — отвергаем новый поток
				if(linked->second.streams.size() >= H2_MAX_STREAMS)
					// Отвергаем поток
					return false;
				// Создаём состояние нового потока
				auto stream = linked->second.streams.try_emplace(sid);
				// Если состояние потока уже выведено из работы — отвергаем поток
				if(stream.first->second.retired)
					// Отвергаем поток
					return false;
				// Настраиваем протокольный модуль состояния потока
				this->setupRequest(stream.first->second);
				// Помечаем поток получившим событие begin
				stream.first->second.started = true;
				// Запоминаем идентификатор потока
				stream.first->second.sid = sid;
				// Назначаем поток активным
				linked->second.sid = sid;
				// Продолжаем разбор потока
				return true;
			}));
			// Регистрируем перенос заголовков потока в проводное представление
			peer.parser->on(http::parser_http2_t::header_callback_t([this, eid](const uint32_t sid, const string_view name, const string_view value, const http::parser_t::part_t part) noexcept -> bool {
				// Ищем пира, которому принадлежит поток
				auto linked = this->_peers.find(eid);
				// Если пир не найден — прекращаем разбор потока
				if(linked == this->_peers.end())
					// Отвергаем поток
					return false;
				// Ищем состояние потока
				auto stream = linked->second.streams.find(sid);
				// Если состояние потока не найдено — прекращаем разбор потока
				if(stream == linked->second.streams.end())
					// Отвергаем поток
					return false;
				// Если поток уже выведен из работы — прекращаем разбор потока
				if(stream->second.retired)
					// Отвергаем поток
					return false;
				// Трейлеры запроса в 6.2 не транслируются
				if(part == http::parser_t::part_t::TRAILER)
					// Продолжаем разбор
					return true;
				// Если получен псевдо-заголовок метода
				if(name == ":method")
					// Запоминаем метод запроса
					stream->second.method = string(value);
				// Если получен псевдо-заголовок схемы
				else if(name == ":scheme")
					// Запоминаем схему запроса
					stream->second.scheme = string(value);
				// Если получен псевдо-заголовок пути
				else if(name == ":path")
					// Запоминаем путь запроса
					stream->second.path = string(value);
				// Если получен псевдо-заголовок полномочий
				else if(name == ":authority")
					// Запоминаем полномочия запроса
					stream->second.authority = string(value);
				// Если получен псевдо-заголовок протокола расширенного CONNECT
				else if(name == ":protocol")
					// Запоминаем протокол расширенного CONNECT
					stream->second.protocol = string(value);
				// Обычные заголовки переносятся в HTTP/1.1 по правилам RFC 9113
				else if(!name.empty() && (name.front() != ':')) {
					// Если получено поле cookie — склеиваем его с прежним значением
					if(fmk::compare(name, "cookie")){
						// Признак найденного прежнего поля cookie
						bool joined = false;
						/**
						 * Ищем прежнее поле cookie для склейки
						 */
						for(auto & field : stream->second.headers){
							// Если прежнее поле cookie найдено — склеиваем значения
							if(fmk::compare(field.name, "cookie")){
								// Дописываем разделитель cookie
								field.value += "; ";
								// Дописываем очередное значение cookie
								field.value += string(value);
								// Помечаем склейку выполненной
								joined = true;
								// Прекращаем поиск
								break;
							}
						}
						// Если прежнего поля не было — добавляем новое поле
						if(!joined)
							// Дописываем поле cookie
							stream->second.headers.emplace_back(string(name), string(value));
					// Остальные обычные заголовки добавляются без изменений
					} else
						// Дописываем обычный заголовок запроса
						stream->second.headers.emplace_back(string(name), string(value));
				}
				// Продолжаем разбор
				return true;
			}));
			// Регистрируем завершение блока заголовков запроса
			peer.parser->on(http::parser_http2_t::provider_callback_t([this, eid](const uint32_t sid, const http::provider_t * provider, const bool endStream) noexcept -> bool {
				// Провайдер трейлеров в 6.2 не обслуживается
				if(provider == nullptr)
					// Продолжаем разбор
					return true;
				// Ищем пира, которому принадлежит поток
				auto linked = this->_peers.find(eid);
				// Если пир не найден — прекращаем разбор потока
				if(linked == this->_peers.end())
					// Отвергаем поток
					return false;
				// Ищем состояние потока
				auto stream = linked->second.streams.find(sid);
				// Если состояние потока не найдено — прекращаем разбор потока
				if(stream == linked->second.streams.end())
					// Отвергаем поток
					return false;
				// Если поток уже выведен из работы — прекращаем разбор потока
				if(stream->second.retired)
					// Отвергаем поток
					return false;
				// Если провайдер запроса получен — уточняем метод, путь и протокол
				if(provider->direct == http::direct_t::REQUEST){
					// Провайдер разобранного запроса HTTP/2
					const http::request_t * request = static_cast <const http::request_t *> (provider);
					// Уточняем метод запроса по провайдеру
					stream->second.method = string(http::methodName(request));
					// Уточняем путь запроса по провайдеру
					if(!request->uri.empty())
						// Запоминаем путь запроса
						stream->second.path = request->uri;
					// Запоминаем протокол расширенного CONNECT из провайдера
					if(!request->protocol.empty())
						// Сохраняем протокол RFC 8441
						stream->second.protocol = request->protocol;
				}
				// Если поток завершён без DATA либо это CONNECT — передаём запрос в модуль HTTP/1.x
				if(endStream || fmk::compare(stream->second.method, "CONNECT")){
					// Помечаем поток завершённым клиентом
					stream->second.endStream = endStream;
					// Передаём запрос в модуль HTTP/1.x
					if(!this->submitHTTP2Request(eid, linked->second, sid))
						// Отвергаем поток
						return false;
				}
				// Продолжаем разбор
				return true;
			}));
			// Регистрируем приём DATA-кадров запроса либо туннеля
			peer.parser->on(http::parser_http2_t::data_callback_t([this, eid](const uint32_t sid, const void * data, const size_t length, const bool endStream) noexcept -> bool {
				// Ищем пира, которому принадлежит поток
				auto linked = this->_peers.find(eid);
				// Если пир не найден — прекращаем разбор потока
				if(linked == this->_peers.end())
					// Отвергаем поток
					return false;
				// Ищем состояние потока
				auto stream = linked->second.streams.find(sid);
				// Если состояние потока не найдено — прекращаем разбор потока
				if(stream == linked->second.streams.end())
					// Отвергаем поток
					return false;
				// Если поток уже выведен из работы — прекращаем разбор потока
				if(stream->second.retired)
					// Отвергаем поток
					return false;
				// Состояние запроса потока HTTP/2
				request_t & state = stream->second;
				// Если ответ уже выдан и поток стал туннелем — пересылаем данные цели
				if(stream->second.answered && stream->second.tunnel){
					// Если соединение цели идёт через вышестоящий прокси — пересылаем данные его клиенту
					if(state.upstream != nullptr)
						// Отправляем данные туннеля через вышестоящий прокси
						state.upstream->send(data, length);
					// Если исходящий клиент потока создан — пересылаем данные напрямую
					else if(state.eid != 0)
						// Отправляем данные туннеля целевому узлу
						this->_client.send(state.eid, data, length);
					// Иначе накапливаем ранние данные туннеля
					else
						// Сохраняем ранние данные туннеля до подключения
						stream->second.earlyTunnel.append(reinterpret_cast <const char *> (data), length);
				// До ответа DATA-кадры образуют тело запроса HTTP/1.1
				} else {
					// Накапливаем тело запроса
					stream->second.body.append(reinterpret_cast <const char *> (data), length);
					// Если клиент завершил поток — передаём запрос в модуль HTTP/1.x
					if((stream->second.endStream = endStream)){
						// Передаём запрос в модуль HTTP/1.x
						if(!this->submitHTTP2Request(eid, linked->second, sid))
							// Отвергаем поток
							return false;
					}
				}
				// Возвращаем окно приёма потока
				linked->second.parser->sendWindowUpdate(sid, static_cast <uint32_t> (length));
				// Возвращаем окно приёма соединения
				linked->second.parser->sendWindowUpdate(0, static_cast <uint32_t> (length));
				// Продолжаем разбор
				return true;
			}));
			// Регистрируем закрытие потока HTTP/2
			peer.parser->on(http::parser_http2_t::close_callback_t([this, eid](const uint32_t sid, const http::parser_http2_t::error_t) noexcept {
				// Ищем пира, которому принадлежит поток
				auto linked = this->_peers.find(eid);
				// Если пир не найден — состояние уже уничтожено
				if(linked == this->_peers.end())
					// Выходим из функции
					return;
				// Откладываем разрушение состояния закрытого потока
				this->retireHTTP2Stream(linked->second, sid);
			}));
			// Регистрируем применение параметров SETTINGS пира
			peer.parser->on(http::parser_http2_t::settings_callback_t([this, eid]() noexcept {
				// Ищем пира, которому принадлежат параметры SETTINGS
				auto linked = this->_peers.find(eid);
				// Если пир не найден — окно поднимать некому
				if(linked == this->_peers.end())
					// Выходим из функции
					return;
				// Поднимаем начальное окно приёма соединения
				linked->second.parser->sendWindowUpdate(0, H2_WINDOW_INCREMENT);
			}));
			// Регистрируем ошибку уровня соединения HTTP/2
			peer.parser->on(http::parser_http2_t::error_callback_t([this, eid](const http::parser_http2_t::error_t, const string_view) noexcept {
				// Ищем пира, которому принадлежит ошибка соединения
				auto linked = this->_peers.find(eid);
				// Если пир найден — помечаем ошибку адаптера
				if(linked != this->_peers.end())
					// Запоминаем ошибку уровня соединения
					linked->second.failed = true;
			}));
			// Устанавливаем многоразовый режим таймаута чтения для ожидания SETTINGS ACK
			this->_unit->server.setUsageReadTimeout(eid, event::usage_t::REUSABLE);
			// Взводим таймер ожидания подтверждения SETTINGS
			this->_unit->server.setTimeout(eid, event::action_t::READ, H2_SETTINGS_TIMEOUT);
			// Отправляем серверный SETTINGS до разбора клиентских кадров
			peer.parser->sendPreface();
			// Разбираем преамбулу и первые кадры клиента
			peer.parser->parse(reinterpret_cast <const uint8_t *> (input.data()), input.size());
			// Если собственный SETTINGS подтверждён — снимаем таймер ожидания
			if(peer.parser->isSettingsAcked())
				// Снимаем таймер ожидания подтверждения SETTINGS
				this->_unit->server.setTimeout(eid, event::action_t::READ, 0);
			// Если отправка кадров не удалась или сессия завершилась — закрываем соединение
			if(peer.failed || (peer.parser->status() != http::parser_t::status_t::PARTIAL)){
				// Отправляем GOAWAY с кодом ошибки протокола
				peer.parser->sendGoaway(http::parser_http2_t::error_t::PROTOCOL_ERROR);
				// Удаляем подключённого пира
				this->_unit->server.destroy(eid);
			}
			// Выходим из функции
			return true;
		// Если преамбула ещё не полная — ожидаем следующую порцию
		} else
			// Выходим из функции
			return true;
	}
	// Если соединение уже работает по HTTP/2 — разбираем входящие кадры
	if(peer.active){
		// Разбираем входящие кадры HTTP/2
		peer.parser->parse(buffer, size);
		// Если собственный SETTINGS подтверждён — снимаем таймер ожидания
		if(peer.parser->isSettingsAcked())
			// Снимаем таймер ожидания подтверждения SETTINGS
			this->_unit->server.setTimeout(eid, event::action_t::READ, 0);
		// Если отправка кадров не удалась или сессия завершилась — закрываем соединение
		if(peer.failed || (peer.parser->status() != http::parser_t::status_t::PARTIAL)){
			// Отправляем GOAWAY с кодом ошибки протокола
			peer.parser->sendGoaway(http::parser_http2_t::error_t::PROTOCOL_ERROR);
			// Удаляем подключённого пира
			this->_unit->server.destroy(eid);
		}
		// Выходим из функции
		return true;
	}
	// Передаём исходную порцию разбору HTTP/1.x
	return false;
}
/**
 * @brief Метод разбора входящих данных HTTP/1.x пира
 *
 * @param eid    идентификатор пира
 * @param peer   параметры пира
 * @param buffer буфер входящих данных
 * @param size   размер входящих данных
 *
 */
void awh::server::HttpProxy::readHTTP1(const event::id_t eid, peer_t & peer, const uint8_t * buffer, const size_t size, const uint32_t sid) noexcept {
	// Состояние выбранного запроса
	request_t & state = this->requestState(peer, sid);
	// Разбираем входящие данные запросов клиента
	const size_t consumed = state.module->parse(buffer, size, state.ctx);
	// Если заголовки запроса завершены с ожиданием 100 Continue, а тело ещё не получено
	if((state.ctx.state == http::proxy::server_t::state_t::NONE) && state.ctx.expectContinue){
		// Собираем промежуточный ответ 100 Continue
		if(state.module->continueResponse(state.ctx))
			// Отправляем промежуточный ответ клиенту, не закрывая пира
			this->sendResponse(eid, peer, false, sid);
		// Снимаем сигнал ожидания продолжения передачи тела
		state.ctx.expectContinue = false;
	}
	// Если разбор завершён ошибкой обмена
	if(state.ctx.state == http::proxy::server_t::state_t::BROKEN){
		// Собираем ответ ошибки разбора запроса
		state.module->failure(state.ctx, ((state.ctx.code != 0) ? state.ctx.code : static_cast <uint16_t> (400)));
		// Отправляем ответ и закрываем пира
		this->sendResponse(eid, peer, true, sid);
		// Выходим из функции
		return;
	}
	// Если запрос клиента разобран и ожидает решения
	if(state.ctx.state == http::proxy::server_t::state_t::REQUEST){
		// Если запрос устанавливает туннель и за ним остались ранние данные
		if((state.ctx.mode == http::proxy::server_t::mode_t::TUNNEL) && (consumed < size))
			// Сохраняем ранние данные туннеля для пересылки после подключения
			state.rx.assign(buffer + consumed, buffer + size);
		// Обслуживаем разобранный запрос пира
		this->serveRequest(eid, peer, sid);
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

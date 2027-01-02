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
#include <optional>
#include <algorithm>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fmk.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/net/queue.hpp"
#include "../../../include/client/socks5.hpp"
#include "../../../include/client/http/proxy.hpp"
#include "../../../include/proto/http/parser/http1/http.hpp"

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../../include/server/http/proxy.hpp"

/**
 * Подключаем внутренние заголовочные файлы модуля
 */
#include "proxy/internal/front.hpp"
#include "proxy/internal/chain.hpp"
#include "../../net/internal/eth.inc"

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
 * @brief Конструктор структуры Звено цепочки вышестоящих прокси
 *
 */
awh::server::HttpProxy::Upstream::Upstream() noexcept :
 type(upstream_type_t::NONE), port(0), host{""}, user{""}, pass{""} {}
/**
 * @brief Конструктор звена цепочки
 *
 * @param type тип вышестоящего прокси звена
 * @param host имя узла вышестоящего прокси
 * @param port порт вышестоящего прокси
 * @param user имя пользователя для авторизации
 * @param pass пароль для авторизации
 *
 */
awh::server::HttpProxy::Upstream::Upstream(const upstream_type_t type, string_view host, const uint16_t port, string_view user, string_view pass) noexcept :
 type(type), port(port), host{host}, user{user}, pass{pass} {}

/**
 * @brief Конструктор структуры функция обратного вызова
 *
 */
awh::server::HttpProxy::Callbacks::Callbacks() noexcept :
 checkToken(nullptr), extractKey(nullptr),
 extractPass(nullptr), checkUser(nullptr),
 journal(nullptr), acl(nullptr) {}

/**
 * @brief Конструктор структуры точки назначения исходящего соединения
 *
 */
awh::server::HttpProxy::Endpoint::Endpoint() noexcept : port(0), host{""} {}

/**
 * @brief Конструктор по умолчанию структуры пары заголовка
 *
 */
awh::server::HttpProxy::Field::Field() noexcept : name{""}, value{""} {}
/**
 * @brief Конструктор структуры Нейтральное поле заголовка или трейлера сообщения с заданными параметрами
 *
 * @param name  имя поля
 * @param value значение поля
 *
 */
awh::server::HttpProxy::Field::Field(const string & name, const string & value) noexcept : name{name}, value{value} {}

/**
 * @brief Конструктор структуры контекста обмена текущего запроса
 *
 */
awh::server::HttpProxy::TX::TX() noexcept : end(false), head(false), body{""} {}

/**
 * @brief Конструктор структуры контекста обмена текущего запроса
 *
 */
awh::server::HttpProxy::RX::RX() noexcept : end(false), head(false), tail(false), body{""} {}

/**
 * @brief Конструктор по умолчанию класса HTTP-запроса клиента
 *
 */
awh::server::HttpProxy::Request::Request() noexcept :
 served(false), forward(false), chunked(false),
 response(false), eid(0), did(0), frames{""}, trailers{""},
 chain(nullptr), upstream(nullptr), resolver(nullptr), module(nullptr) {}

/**
 * @brief Конструктор структуры состояния буфера DATA
 *
 */
awh::server::HttpProxy::Peer::State::State() noexcept :
 end(false), reset(false), wakeup(false), sending(false) {}

/**
 * @brief Конструктор класса состояния одного потока (RFC 9113 §5.1)
 *
 */
awh::server::HttpProxy::Peer::Stream::Stream() noexcept :
 tunnel(false), paused(false), chunked(false), started(false),
 retired(false), answered(false), submitted(false), endStream(false),
 sid(0), qsid(0), path{""}, body{""}, method{""}, scheme{""},
 capsule{""}, protocol{""}, authority{""}, dataQueue{""}, earlyTunnel{""} {}

/**
 * @brief Конструктор структуры состояния сессии WebSocket
 *
 */
awh::server::HttpProxy::Peer::Peer() noexcept :
 paused(false), closing(false), pulling(false),
 pending{""}, front(nullptr) {}
/**
 * @brief Конструктор перемещения класса "Peer"
 *
 */
awh::server::HttpProxy::Peer::Peer(Peer && other) noexcept = default;
/**
 * @brief Оператор перемещения класса "Peer"
 *
 */
awh::server::HttpProxy::Peer & awh::server::HttpProxy::Peer::operator = (Peer && other) noexcept = default;
/**
 * @brief Деструктор класса для хранения информации о пирах
 *
 */
awh::server::HttpProxy::Peer::~Peer() noexcept = default;

/**
 * @brief Метод проверки транспорта цели, несущего потоки
 *
 * @return признак транспорта цели, несущего потоки
 *
 */
bool awh::server::HttpProxy::streamTarget() const noexcept {
	// Транспорт цели несёт потоки, когда ассоциация SCTP мультиплексирует их
	return ((this->_targetProtocol == event::protocol_t::SCTP) && (this->_targetType == event::type_t::SEQPACKET));
}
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
 * @brief Метод выбора состояния запроса пира или потока HTTP/2
 *
 * @param peer параметры пира
 * @param sid  идентификатор потока, ноль для HTTP/1.x
 * @return     состояние выбранного запроса
 *
 */
awh::server::HttpProxy::request_t & awh::server::HttpProxy::requestState(peer_t & peer, const uint32_t sid) noexcept {
	// Если за пиром закреплён протокольный фронт — ищем состояние потока
	if(peer.front != nullptr){
		// Искомое состояние запроса потока
		request_t * state = peer.front->request(sid);
		// Если состояние потока найдено и не выведено из работы — возвращаем его
		if(state != nullptr)
			// Возвращаем состояние потока
			return *state;
	}
	// Возвращаем состояние соединения HTTP/1.x
	return peer;
}
/**
 * @brief Метод постановки потокового фрагмента тела запроса
 *
 * @param peer   параметры пира
 * @param buffer буфер фрагмента тела
 * @param size   размер фрагмента тела
 * @param end    признак завершения тела
 * @return       результат обработки фрагмента
 *
 */
bool awh::server::HttpProxy::streamRequest(peer_t & peer, const uint32_t sid, const void * buffer, const size_t size, const bool end) noexcept {
	// Состояние обслуживаемого запроса
	request_t & state = this->requestState(peer, sid);
	// Если протокольный модуль отсутствует либо запрос не потоковый — фрагмент не принимаем
	if((state.module == nullptr) || !state.module->streamingRequest())
		// Возвращаем отрицательный результат
		return false;
	// Если заголовки запроса уже отправлены целевому узлу — досылаем фрагмент сразу
	if(state.tx.head){
		/**
		 * Если получен непустой фрагмент тела — кадрируем и отправляем его цели
		 */
		if((buffer != nullptr) && (size > 0)){
			// Собранные октеты фрагмента тела запроса
			string wire = "";
			// Если кадрирование фрагмента не выполнено — прекращаем разбор
			if(!state.module->forwardChunk(buffer, size, wire))
				// Отвергаем фрагмент
				return false;
			/**
			 * Если октеты фрагмента сформированы — отправляем их целевому узлу
			 */
			if(!wire.empty())
				// Отправляем фрагмент тела запроса целевому узлу
				this->sendOrigin(state, wire);
		}
		/**
		 * Если клиент завершил тело — завершаем пересылаемый запрос
		 */
		if(end){
			// Трейлеры пересылаемого запроса
			proto::http::proxy::server_t::fields_t trailers;
			// Собранные октеты завершения запроса
			string wire = "";
			// Если завершение запроса не собрано — прекращаем разбор
			if(!state.module->forwardTail(trailers, wire))
				// Отвергаем фрагмент
				return false;
			/**
			 * Если октеты завершения сформированы — отправляем их целевому узлу
			 */
			if(!wire.empty())
				// Отправляем завершение запроса целевому узлу
				this->sendOrigin(state, wire);
		}
	// Иначе накапливаем тело до готовности заголовков запроса
	} else {
		/**
		 * Если получен непустой фрагмент тела — дописываем его в накопитель
		 */
		if((buffer != nullptr) && (size > 0))
			// Дописываем фрагмент тела в накопитель запроса
			state.tx.body.append(static_cast <const char *> (buffer), size);
		/**
		 * Если клиент завершил тело — запоминаем завершение до отправки заголовков
		 */
		if(end)
			// Помечаем завершение тела запроса
			state.tx.end = true;
	}
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод настройки протокольного модуля состояния запроса
 *
 * @param request состояние запроса
 *
 */
void awh::server::HttpProxy::setupRequest(request_t & request, const event::id_t eid, const uint32_t sid, const bool stream) noexcept {
	// Создаём протокольный модуль обслуживания запроса
	request.module = make_unique <proto::http::proxy::server_t> ();
	// Применяем лимиты безопасности парсеров модуля
	request.module->limits(this->_limits);
	/**
	 * Переносим пользовательские страницы ошибок в новый модуль
	 */
	for(const auto & page : this->_errorPages)
		// Устанавливаем пользовательскую страницу ошибки
		request.module->errorPage(page.first, page.second);
	// Устанавливаем режим строгости проверки учётных данных
	request.module->mode(this->_mode);
	// Устанавливаем область авторизации вызова 407
	request.module->realm(this->_realm);
	// Устанавливаем схему авторизации клиентов на прокси
	request.module->scheme(this->_scheme, this->_hash);
	// Если функция проверки пары имя пользователя/пароль установлена
	if(this->_callbacks.checkUser != nullptr)
		// Передаём функцию проверки учётных данных Basic в модуль запроса
		request.module->callbackCheckUser(this->_callbacks.checkUser);
	// Если функция извлечения пароля пользователя установлена
	if(this->_callbacks.extractPass != nullptr)
		// Передаём функцию извлечения пароля для схемы Digest в модуль запроса
		request.module->callbackExtractPass(this->_callbacks.extractPass);
	// Если функция извлечения ключа пользователя установлена
	if(this->_callbacks.extractKey != nullptr)
		// Передаём функцию извлечения ключа для схемы HMAC в модуль запроса
		request.module->callbackExtractKey(this->_callbacks.extractKey);
	// Если функция проверки токена доступа установлена
	if(this->_callbacks.checkToken != nullptr)
		// Передаём функцию проверки токена для схемы Bearer в модуль запроса
		request.module->callbackCheckToken(this->_callbacks.checkToken);
	/**
	 * Если запрос обслуживается потоково — подключаем выдачу фрагментов тела
	 */
	if(stream){
		// Идентификатор пира для маршрутизации потоковых фрагментов
		const event::id_t peer = eid;
		// Идентификатор потока для маршрутизации потоковых фрагментов
		const uint32_t stream = sid;
		// Включаем потоковый режим тела запроса и тела ответа
		request.module->streaming(true, [this, peer, stream](const void * buffer, const size_t size, const bool end) noexcept -> bool {
			// Ищем пира, которому принадлежит потоковый запрос
			auto entry = this->_peers.find(peer);
			// Если пир не найден — прекращаем разбор
			if(entry == this->_peers.end())
				// Отвергаем фрагмент
				return false;
			// Передаём фрагмент тела запроса в маршрутизатор
			return this->streamRequest(entry->second, stream, buffer, size, end);
		}, [this, peer, stream](const void * buffer, const size_t size, const bool end) noexcept -> bool {
			// Ищем пира, которому принадлежит потоковый ответ
			auto entry = this->_peers.find(peer);
			// Если пир не найден — прекращаем разбор
			if(entry == this->_peers.end())
				// Отвергаем фрагмент
				return false;
			// Передаём фрагмент тела ответа в маршрутизатор
			return this->streamResponse(peer, entry->second, stream, buffer, size, end);
		});
	}
}
/**
 * @brief Метод отправки октетов запроса целевому узлу
 *
 * @param state состояние запроса
 * @param data  октеты запроса
 *
 */
void awh::server::HttpProxy::sendOrigin(request_t & state, const string & data) noexcept {
	// Пустые октеты не отправляются
	if(data.empty())
		// Выходим из функции
		return;
	// Если соединение цели идёт через вышестоящий прокси — отправляем октеты его клиенту
	if(state.upstream != nullptr)
		// Отправляем октеты через вышестоящий прокси
		state.upstream->send(data.data(), data.size());
	// Если исходящий клиент цели создан — отправляем октеты напрямую
	else if(state.eid != 0)
		// Отправляем октеты целевому узлу
		this->_client.send(state.eid, data.data(), data.size());
}
/**
 * @brief Метод пересылки данных туннеля целевому узлу
 *
 * @param state  состояние обслуживаемого запроса
 * @param buffer буфер данных туннеля
 * @param size   размер данных туннеля
 *
 */
void awh::server::HttpProxy::sendTunnel(request_t & state, const void * buffer, const size_t size) noexcept {
	// Если транспорт цели не несёт потоки — октеты уходят как есть
	if(!this->streamTarget()){
		// Отправляем октеты туннеля целевому узлу
		this->sendOrigin(state, string(static_cast <const char *> (buffer), size));
		// Выходим из метода
		return;
	}
	// Разобранные записи потоков туннеля
	vector <proto::tunnel::record_t> records;
	// Если разбор записей туннеля не выполнен — обмен с целевым узлом завершён
	if(!proto::tunnel::decode(state.frames, static_cast <const uint8_t *> (buffer), size, records)){
		// Записываем отказ разбора записей туннеля в журнал
		this->journal("tunnel_records_broken", state.eid, "");
		// Удаляем исходящего клиента целевого узла
		this->_client.destroy(state.eid);
		// Выходим из метода
		return;
	}
	/**
	 * Приём сообщений SCTP целевым узлом доступен лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		/**
		 * Перекладываем записи потоков к целевому узлу, сохраняя номер потока и границы
		 */
		for(auto & record : records){
			// Метаданные отправляемого сообщения SCTP
			net::sctp::minfo_t info;
			// Устанавливаем номер потока приложения отправляемого сообщения
			info.num = static_cast <uint16_t> (record.sid);
			// Если запись несёт данные потока — отправляем их сообщением SCTP
			if(!record.data.empty()){
				// Помечаем данные как полезную нагрузку DTLS
				info.ppid = net::sctp::ppid_t::DTLS;
				// Отправляем данные потока целевому узлу завершённым сообщением SCTP
				this->_client.send(state.eid, record.data.data(), record.data.size(), info, true);
			}
			// Если запись завершает поток — отправляем маркер завершения отдельной записью
			if(record.fin){
				// Помечаем запись как маркер завершения потока HTTP/3
				info.ppid = net::sctp::ppid_t::WEBRTC_BIN;
				// Октет-заглушка маркера завершения потока
				const uint8_t marker = 0;
				// Отправляем маркер завершения потока отдельной записью SCTP
				this->_client.send(state.eid, &marker, sizeof(marker), info, true);
			}
		}
	#endif
}
/**
 * @brief Метод завершения потокового обмена ответа
 *
 * @param eid  идентификатор пира
 * @param peer параметры пира
 * @param sid  идентификатор потока, ноль для HTTP/1.x
 *
 */
void awh::server::HttpProxy::forwardStream(const event::id_t eid, peer_t & peer, const uint32_t sid) noexcept {
	// Состояние выбранного запроса
	request_t & state = this->requestState(peer, sid);
	// Помечаем ответ выданным клиенту пира
	state.response = true;
	/**
	 * Если потоковый ответ не выдан полностью — выдаём накопленное клиенту
	 */
	if((state.module != nullptr) && state.module->streamingResponse() && !this->flushResponse(eid, peer, sid))
		// Закрываем подключённого пира
		return this->_unit->server.destroy(eid);
	/**
	 * Завершаем потоковый обмен в протокольном модуле
	 */
	if((state.module != nullptr) && state.module->streamingResponse())
		// Фиксируем код ответа и переводим контекст к следующему запросу
		state.module->streamComplete(state.ctx);
	// Если исходящий клиент целевого узла создан — завершаем одноразовое соединение
	if(state.eid != 0){
		// Удаляем исходящего клиента целевого узла
		this->_client.destroy(state.eid);
		// Удаляем связь между исходящим клиентом и пиром
		this->_clients.erase(state.eid); this->_clientStreams.erase(state.eid);
		// Обнуляем идентификатор исходящего клиента пира
		state.eid = 0;
	// Если соединение цели идёт через вышестоящий прокси — останавливаем его
	} else if(state.upstream != nullptr)
		// Останавливаем клиента вышестоящего прокси
		state.upstream->stop();
	// Если обмен сломан — закрываем поток либо клиента
	if(state.ctx.state == proto::http::proxy::server_t::state_t::BROKEN){
		/**
		 * Если соединение мультиплексировано — сбрасываем только поток
		 */
		if((peer.front != nullptr) && peer.front->active()){
			// Идентификатор потока для сброса
			const uint32_t streamId = ((sid != 0) ? sid : peer.front->sid());
			// Если поток сбросить не удалось — закрываем соединение целиком
			if((streamId == 0) || !peer.front->reset(streamId)){
				// Если транспорт пира — QUIC, завершаем соединение приложением
				if(this->_params.protocol == event::protocol_t::QUIC)
					// Завершаем соединение QUIC внутренней ошибкой HTTP/3
					this->close(eid, static_cast <uint64_t> (proto::http::parser_http3_t::error_t::H3_INTERNAL_ERROR), "");
				// Иначе удаляем подключённого пира
				else this->_unit->server.destroy(eid);
			}
		// Иначе закрываем подключённого клиента
		} else {
			// Завершённый ответ больше не допускает запросов на этом соединении.
			peer.closing = true;
			// Принятые движком байты могут ещё находиться в очереди.
			this->drainResponse(eid);
		}
	// Если модуль выдал следующий запрос конвейера — обслуживаем его
	} else if(state.ctx.state == proto::http::proxy::server_t::state_t::REQUEST) {
		// Снимаем признак обслуживания предыдущего запроса
		state.served = false;
		// Обслуживаем следующий разобранный запрос пира
		this->serveRequest(eid, peer, sid);
	}
}
/**
 * @brief Метод выдачи накопленного потокового ответа клиенту
 *
 * @param eid  идентификатор пира
 * @param peer параметры пира
 * @return     результат выдачи ответа
 *
 */
bool awh::server::HttpProxy::flushResponse(const event::id_t eid, peer_t & peer, const uint32_t sid) noexcept {
	// Состояние обслуживаемого запроса
	request_t & state = this->requestState(peer, sid);
	// Если протокольный модуль отсутствует либо ответ не потоковый — выдавать нечего
	if((state.module == nullptr) || !state.module->streamingResponse())
		// Возвращаем отрицательный результат
		return false;
	// Признак выдачи ответа кадрами протокольного фронта
	const bool frame = (peer.front != nullptr) && peer.front->active();
	// Идентификатор потока для выдачи кадрами
	const uint32_t streamId = (frame ? ((sid != 0) ? sid : peer.front->sid()) : 0);
	// Кадровая выдача требует выбранного потока
	if(frame && (streamId == 0))
		// Возвращаем отрицательный результат
		return false;
	/**
	 * Если заголовки ответа ещё не отправлены — собираем и отправляем их клиенту
	 */
	if(!state.rx.head){
		/**
		 * Если ответ выдаётся кадрами фронта — выдаём заголовки кадром HEADERS
		 */
		if(frame){
			// Если заголовки потокового ответа не выданы — прекращаем выдачу
			if(!peer.front->streamHead(peer, streamId))
				// Возвращаем отрицательный результат
				return false;
		// Иначе собираем и отправляем проводные заголовки ответа HTTP/1.x
		} else {
			// Собранные октеты заголовков ответа клиенту
			string wire = "";
			// Если заголовки ответа не собраны — прекращаем выдачу
			if(!state.module->responseHead(state.ctx, wire) || wire.empty())
				// Возвращаем отрицательный результат
				return false;
			// Отправляем заголовки ответа клиенту
			this->sendWire(eid, wire.data(), wire.size());
		}
		// Помечаем заголовки ответа отправленными
		state.rx.head = true;
	}
	/**
	 * Если накоплено тело ответа — досылаем его одним фрагментом
	 */
	if(!state.rx.body.empty()){
		/**
		 * Если ответ выдаётся кадрами фронта — отправляем фрагмент кадром
		 */
		if(frame){
			// Отправляем накопленное тело ответа кадром фронта
			if(!peer.front->data(reinterpret_cast <const uint8_t *> (state.rx.body.data()), state.rx.body.size(), false, streamId))
				// Возвращаем отрицательный результат
				return false;
		// Иначе кадрируем накопленное тело проводным представлением HTTP/1.x
		} else {
			// Собранные октеты накопленного тела ответа
			string wire = "";
			// Если кадрирование накопленного тела не выполнено — прекращаем выдачу
			if(!state.module->responseChunk(state.rx.body.data(), state.rx.body.size(), wire))
				// Возвращаем отрицательный результат
				return false;
			/**
			 * Если октеты накопленного тела сформированы — отправляем их клиенту
			 */
			if(!wire.empty())
				// Отправляем накопленное тело ответа клиенту
				this->sendWire(eid, wire.data(), wire.size());
		}
		// Очищаем накопитель тела ответа
		state.rx.body.clear();
	}
	/**
	 * Если ответ целевого узла завершён — закрываем тело ответа клиенту
	 */
	if(state.rx.end && !state.rx.tail){
		/**
		 * Если ответ выдаётся кадрами фронта — завершаем поток пустым кадром
		 */
		if(frame){
			// Завершаем поток ответа пустым кадром фронта
			if(!peer.front->data(nullptr, 0, true, streamId))
				// Возвращаем отрицательный результат
				return false;
		// Иначе закрываем проводное тело ответа HTTP/1.x
		} else {
			// Трейлеры пересылаемого ответа
			proto::http::proxy::server_t::fields_t trailers;
			// Собранные октеты завершения ответа
			string wire = "";
			// Если завершение ответа не собрано — прекращаем выдачу
			if(!state.module->responseTail(trailers, wire))
				// Возвращаем отрицательный результат
				return false;
			/**
			 * Если октеты завершения сформированы — отправляем их клиенту
			 */
			if(!wire.empty())
				// Отправляем завершение ответа клиенту
				this->sendWire(eid, wire.data(), wire.size());
		}
		// Помечаем завершение ответа отправленным
		state.rx.tail = true;
	}
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод постановки потокового фрагмента тела ответа
 *
 * @param eid    идентификатор пира
 * @param peer   параметры пира
 * @param buffer буфер фрагмента тела
 * @param size   размер фрагмента тела
 * @param end    признак завершения тела
 * @return       результат обработки фрагмента
 *
 */
bool awh::server::HttpProxy::streamResponse(const event::id_t eid, peer_t & peer, const uint32_t sid, const void * buffer, const size_t size, const bool end) noexcept {
	// Состояние обслуживаемого запроса
	request_t & state = this->requestState(peer, sid);
	// Если протокольный модуль отсутствует либо ответ не потоковый — фрагмент не принимаем
	if((state.module == nullptr) || !state.module->streamingResponse())
		// Возвращаем отрицательный результат
		return false;
	// Признак выдачи ответа кадрами протокольного фронта
	const bool frame = (peer.front != nullptr) && peer.front->active();
	// Идентификатор потока для выдачи кадрами
	const uint32_t streamId = (frame ? ((sid != 0) ? sid : peer.front->sid()) : 0);
	// Кадровая выдача требует выбранного потока
	if(frame && (streamId == 0))
		// Возвращаем отрицательный результат
		return false;
	// Если заголовки ответа уже отправлены клиенту — досылаем фрагмент сразу
	if(state.rx.head){
		/**
		 * Если получен непустой фрагмент тела — кадрируем и отправляем его клиенту
		 */
		if((buffer != nullptr) && (size > 0)){
			/**
			 * Если ответ выдаётся кадрами фронта — отправляем фрагмент кадром
			 */
			if(frame){
				// Отправляем фрагмент тела ответа кадром фронта
				if(!peer.front->data(static_cast <const uint8_t *> (buffer), size, false, streamId))
					// Отвергаем фрагмент
					return false;
			// Иначе кадрируем фрагмент проводным представлением HTTP/1.x
			} else {
				// Собранные октеты фрагмента тела ответа
				string wire = "";
				// Если кадрирование фрагмента не выполнено — прекращаем разбор
				if(!state.module->responseChunk(buffer, size, wire))
					// Отвергаем фрагмент
					return false;
				/**
				 * Если октеты фрагмента сформированы — отправляем их клиенту
				 */
				if(!wire.empty())
					// Отправляем фрагмент тела ответа клиенту
					this->sendWire(eid, wire.data(), wire.size());
			}
		}
		/**
		 * Если ответ целевого узла завершён — закрываем тело ответа клиенту
		 */
		if(end && !state.rx.tail){
			/**
			 * Если ответ выдаётся кадрами фронта — завершаем поток пустым кадром
			 */
			if(frame){
				// Завершаем поток ответа пустым кадром фронта
				if(!peer.front->data(nullptr, 0, true, streamId))
					// Отвергаем фрагмент
					return false;
			// Иначе закрываем проводное тело ответа HTTP/1.x
			} else {
				// Собранные октеты завершения ответа
				string wire = "";
				// Трейлеры пересылаемого ответа
				proto::http::proxy::server_t::fields_t trailers;
				// Если завершение ответа не собрано — прекращаем разбор
				if(!state.module->responseTail(trailers, wire))
					// Отвергаем фрагмент
					return false;
				/**
				 * Если октеты завершения сформированы — отправляем их клиенту
				 */
				if(!wire.empty())
					// Отправляем завершение ответа клиенту
					this->sendWire(eid, wire.data(), wire.size());
			}
			// Помечаем завершение ответа отправленным
			state.rx.tail = true;
		}
	// Иначе накапливаем тело до отправки заголовков ответа
	} else {
		/**
		 * Если получен непустой фрагмент тела — дописываем его в накопитель
		 */
		if((buffer != nullptr) && (size > 0))
			// Дописываем фрагмент тела в накопитель ответа
			state.rx.body.append(static_cast <const char *> (buffer), size);
		/**
		 * Если ответ целевого узла завершён — запоминаем завершение до отправки заголовков
		 */
		if(end)
			// Помечаем завершение тела ответа
			state.rx.end = true;
	}
	// Возвращаем положительный результат
	return true;
}
/**
 * Приём сообщений SCTP от целевого узла доступен лишь на системах с нативным SCTP
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
	/**
	 * @brief Метод обработки сообщения SCTP от целевого узла
	 *
	 * @param eid  идентификатор события исходящего клиента
	 * @param data данные принятого сообщения SCTP
	 * @param size размер данных принятого сообщения SCTP
	 * @param info метаданные принятого сообщения SCTP
	 *
	 */
	void awh::server::HttpProxy::messageClient(const event::id_t eid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t & info) noexcept {
		// Если транспорт цели не несёт потоки — записи в туннель не перекладываем
		if(!this->streamTarget())
			// Выходим из метода
			return;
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
		// Если идентификатор исходящего клиента не найден — выходим из метода
		if(entry == this->_clients.end())
			// Выходим из метода
			return;
		// Ищем пира, которому принадлежит исходящий клиент
		auto linked = this->_peers.find(entry->second);
		// Если пир не найден в списке активных пиров — выходим из метода
		if(linked == this->_peers.end())
			// Выходим из метода
			return;
		// Проводное представление записи потока туннеля
		string wire = "";
		// Если пришёл маркер завершения потока — собираем пустую завершающую запись
		if(info.ppid == static_cast <uint32_t> (net::sctp::ppid_t::WEBRTC_BIN))
			// Собираем пустую завершающую запись потока туннеля
			proto::tunnel::encode(wire, info.num, nullptr, 0, true);
		// Иначе собираем запись данных потока туннеля
		else
			// Собираем запись данных потока туннеля без признака завершения
			proto::tunnel::encode(wire, info.num, data, size, false);
		// Отправляем запись потока прокси-клиенту
		this->sendData(entry->second, linked->second, reinterpret_cast <const uint8_t *> (wire.data()), wire.size(), false, sid);
	}
#endif
/**
 * @brief Метод проверки готовности сетевого сервиса фасада
 *
 * @return признак рабочего состояния сервиса
 *
 */
bool awh::server::HttpProxy::serving() const noexcept {
	// При внешнем DNS-резолвере готовность определяется его работой
	if(this->_dns.client != nullptr)
		// Возвращаем признак работы внешнего резолвера
		return this->_dns.client->working();
	// Без юнита сервис не готов
	if(this->_unit == nullptr)
		// Возвращаем отрицательный результат
		return false;
	// Сервис готов при работе TCP-сервера либо QUIC-сервера
	return (this->_unit->server.working() || this->_unit->quic.working());
}
/**
 * @brief Метод обработки установленного соединения QUIC
 *
 */
void awh::server::HttpProxy::opened(const event::id_t cid) noexcept {
	// Если транспорт QUIC находится в рабочем состоянии — создаём состояние HTTP/3
	if(this->active()){
		// Разрушаем отложенные клиенты вышестоящих прокси вне их собственных функций
		if(!this->_retired.empty())
			// Очищаем отложенные фасады предыдущего прохода
			this->_retired.clear();
		// Разрушаем отложенные состояния потоков прошлого прохода
		this->sweepStreams();
		// Добавляем пира в список активных пиров
		auto ret = this->_peers.emplace(cid, peer_t());
		// Если пир добавлен успешно — создаём протокольный фронт соединения
		if(ret.second){
			// Настраиваем протокольный модуль состояния пира
			this->setupRequest(ret.first->second, cid, 0, true);
			// Создаём протокольный фронт соединения HTTP/3
			ret.first->second.front = make_unique <Http3> (*this, cid);
		}
	}
	// Передаём принятие QUIC-соединения внешним функциям обратного вызова
	server_t::opened(cid);
}
/**
 * @brief Метод обработки готовности потока QUIC принимать данные
 *
 */
void awh::server::HttpProxy::writable(const event::id_t cid, const uint64_t sid) noexcept {
	// Если транспорт QUIC находится в рабочем состоянии — досылаем очередь DATA
	if(this->active()){
		// Разрушаем отложенные состояния потоков прошлого прохода
		this->sweepStreams();
		// Ищем пира, которому принадлежит соединение QUIC
		auto entry = this->_peers.find(cid);
		// Если пир найден — продолжаем выдачу потока протокольным фронтом
		if((entry != this->_peers.end()) && (entry->second.front != nullptr))
			// Продолжаем выдачу очереди данных потока
			entry->second.front->writable(sid);
	}
	// Передаём готовность потока внешним функциям обратного вызова
	server_t::writable(cid, sid);
}
/**
 * @brief Метод обработки датаграммы приложения QUIC
 *
 */
void awh::server::HttpProxy::message(const event::id_t cid, const string & data) noexcept {
	// Ищем пира, которому принадлежит соединение QUIC
	auto entry = this->_peers.find(cid);
	// Если пир найден — передаём датаграмму протокольному фронту
	if((entry != this->_peers.end()) && (entry->second.front != nullptr))
		// Направляем датаграмму обработчику фронта
		entry->second.front->message(data);
	// Передаём датаграмму внешним функциям обратного вызова
	server_t::message(cid, data);
}
/**
 * @brief Метод обработки завершения соединения QUIC
 *
 */
void awh::server::HttpProxy::closed(const event::id_t cid, const proto::quic::error_t error) noexcept {
	// Удаляем состояние пира и останавливаем связанные исходящие соединения
	this->dropPeer(cid);
	// Передаём завершение соединения внешним функциям обратного вызова
	server_t::closed(cid, error);
}
/**
 * @brief Метод завершения соединения приложением
 *
 * @param cid    идентификатор соединения
 * @param code   код завершения соединения
 * @param reason причина завершения соединения
 *
 */
void awh::server::HttpProxy::close(const event::id_t cid, const uint64_t code, string_view reason) noexcept {
	// Ассоциация SCTP SOCK_SEQPACKET завершается уничтожением события клиента
	if((this->_unit != nullptr) && (this->_unit->server.protocol(cid) == event::protocol_t::SCTP) && (this->_unit->server.type(cid) == event::type_t::SEQPACKET)){
		// Уничтожаем событие клиента вместе с ассоциацией
		this->destroy(cid);
		// Выходим из метода
		return;
	}
	// Передаём завершение соединения базовому серверу
	server_t::close(cid, code, reason);
}
/**
 * @brief Метод обработки собранных данных потока QUIC
 *
 */
void awh::server::HttpProxy::stream(const event::id_t cid, const uint64_t sid, const string & data, const bool fin) noexcept {
	// Если транспорт QUIC находится в рабочем состоянии — разбираем кадры HTTP/3
	if(this->active()){
		// Разрушаем отложенные состояния потоков прошлого прохода
		this->sweepStreams();
		// Ищем пира, которому принадлежит соединение QUIC
		auto entry = this->_peers.find(cid);
		// Если пир найден — передаём октеты протокольному фронту
		if((entry != this->_peers.end()) && (entry->second.front != nullptr))
			// Разбираем входящие данные потока протокольным фронтом
			entry->second.front->stream(sid, data, fin);
	}
	// Передаём данные потока внешним функциям обратного вызова
	server_t::stream(cid, sid, data, fin);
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
	// Помечаем запрос запущенным в обслуживание
	state.served = true;
	// Сбрасываем признаки потоковой отправки запроса
	state.tx.body.clear(); state.tx.head = false; state.tx.end = false;
	// Сбрасываем признаки потоковой выдачи ответа
	state.rx.body.clear(); state.rx.head = false; state.rx.end = false; state.rx.tail = false;
	// Если авторизация клиентов на прокси настроена
	if(this->_scheme != proto::http::auth_t::type_t::NONE){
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
	state.target.host = state.ctx.host;
	// Порт адресата по умолчанию зависит от режима: туннель CONNECT — 443, пересылка FORWARD — 80
	const uint16_t defport = ((state.ctx.mode == proto::http::proxy::server_t::mode_t::FORWARD) ? static_cast <uint16_t> (80) : static_cast <uint16_t> (443));
	// Сохраняем порт адресата (явный порт запроса либо порт по умолчанию для режима)
	state.target.port = ((state.ctx.port != 0) ? state.ctx.port : defport);
	// Провайдер метода запроса для получения проводного названия
	proto::http::request_t provider(state.ctx.method);
	// Название метода запроса в проводном представлении
	const string method = ((!state.ctx.methodName.empty()) ? state.ctx.methodName : string(proto::http::methodName(& provider)));
	// Если внешняя проверка доступа к цели запрещает запрос — выдаём 403
	if((this->_callbacks.acl != nullptr) && !this->_callbacks.acl(eid, state.target.host, state.target.port, method)){
		// Записываем отказ ACL в структурированный журнал
		this->journal("acl_denied", eid, state.target.host);
		// Собираем ответ о запрете доступа к целевому узлу
		state.module->failure(state.ctx, 403);
		// Отправляем ответ и закрываем пира
		this->sendResponse(eid, peer, true, sid);
		// Выходим из функции
		return;
	}
	// Получаем семейство адресов для подключения к целевому узлу
	const event::family_t family = this->_unit->server.family(eid);
	/**
	 * Определяем тип имени узла адресата
	 */
	switch(static_cast <uint8_t> (this->_unit->addr.host(state.target.host))){
		// Если адресат является литералом IPv4
		case static_cast <uint8_t> (net::type_t::IPV4):
		// Если адресат является литералом IPv6
		case static_cast <uint8_t> (net::type_t::IPV6):
			// Открываем исходящее соединение по литералу адреса
			this->openTarget(eid, peer, family, nullptr, sid);
		break;
		// Если адресат является доменным именем
		default: {
			// Если исходящие соединения идут через вышестоящий прокси
			if(this->_upstream != upstream_type_t::NONE){
				// Открываем исходящее соединение по неразрешённому имени: DNS выполняет вышестоящий прокси
				this->openTarget(eid, peer, family, nullptr, sid);
				// Выходим из функции
				return;
			}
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
			if(!this->_dns.client->resolve(ret.first->first, family, state.target.host, this->_dns.alive.load(std::memory_order_acquire))){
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
	state.response = true;
	// Если целевой узел переключил протокол (101) — устанавливаем туннель, сохраняя соединение цели
	if((state.ctx.mode == proto::http::proxy::server_t::mode_t::TUNNEL) && (state.ctx.code == 101)){
		// Собираем ответ 101 Switching Protocols клиенту
		if(state.module->switchProtocol(state.ctx)){
			// Отправляем ответ переключения протокола клиенту, не закрывая пира
			if(this->sendResponse(eid, peer, false, sid)){
				// Если соединение цели идёт через вышестоящий прокси — туннель перекачивается в пространстве пользователя
				if(state.upstream != nullptr)
					// Вызываем функцию обратного вызова на событие успешного подключения
					this->_callback.call <void (const event::id_t, const event::id_t, const bool)> ("connect", static_cast <event::id_t> (this->_id.eid), eid, true);
				// Если соединение мультиплексировано, входящий транспорт зашифрован либо цель несёт потоки — splicing соединения запрещён
				else if(((peer.front != nullptr) && peer.front->active()) || this->activeTLS(eid) || this->streamTarget())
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
	if(state.ctx.state == proto::http::proxy::server_t::state_t::COMPLETED){
		// Собираем пересылаемый ответ клиенту из ответа целевого узла
		if(!state.module->response(state.ctx, state.ctx.code, state.ctx.headers, state.ctx.body, state.ctx.trailers))
			// Ответ не собран — соединение клиента подлежит закрытию
			state.ctx.state = proto::http::proxy::server_t::state_t::BROKEN;
	// Если ответ целевого узла не собран
	} else
		// Собираем ответ о недоступности целевого узла
		state.module->failure(state.ctx, 502);
	// Отправляем ответ клиенту; закрываем пира, если модуль отметил соединение закрытым
	this->sendResponse(eid, peer, (state.ctx.state == proto::http::proxy::server_t::state_t::BROKEN), sid);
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
	if(state.ctx.state == proto::http::proxy::server_t::state_t::REQUEST){
		// Снимаем признак обслуживания предыдущего запроса
		state.served = false;
		// Обслуживаем следующий разобранный запрос пира
		this->serveRequest(eid, peer, sid);
	}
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
	// Если за пиром закреплён протокольный фронт — выдаём ответ кадрами
	if(peer.front != nullptr){
		// Идентификатор потока для выдачи ответа
		const uint32_t streamId = ((sid != 0) ? sid : peer.front->sid());
		// Если поток выбран и не выведен из работы — выдаём ответ кадрами
		if((streamId != 0) && !peer.front->retired(streamId))
			// Выдаём собранный ответ кадрами протокола фронта
			return peer.front->answer(peer, dropPeer, streamId);
	}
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
	const size_t sent = this->sendWire(eid, buffer, size);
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
	if(dropPeer){
		// Флаг ставится после sendWire, чтобы синхронный write не оборвал укладку хвоста.
		peer.closing = true;
		// Принятые движком байты могут ещё находиться в очереди.
		this->drainResponse(eid);
	}
	// Возвращаем положительный результат
	return true;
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
	// Если протокольный фронт пира обслужил таймаут — закрываем соединение
	if((entry != this->_peers.end()) && (entry->second.front != nullptr) && entry->second.front->timeout(action)){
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
	if(this->_upstream != upstream_type_t::NONE){
		// Открываем соединение через фасад клиента вышестоящего прокси
		this->openUpstream(eid, peer, family, addr, sid);
		// Выходим из функции
		return;
	}
	// Создаём исходящего клиента для подключения к целевому узлу
	state.eid = this->_client.issue(family, this->_targetType, this->_targetProtocol);
	// Устанавливаем опции события исходящего клиента
	if(this->_client.setOptions(state.eid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY)){
		// Извлекаем сетевой интерфейс пира для подключения к целевому узлу
		const string & iface = this->_unit->server.getIface(eid);
		// Устанавливаем интерфейс для подключения к целевому узлу
		if(this->_client.setIface(state.eid, iface)){
			// Устанавливаем адрес целевого узла: разрешённый адрес либо литерал имени узла
			const bool target = ((addr != nullptr) ? this->_client.setTarget(state.eid, addr) : this->_client.setTarget(state.eid, state.target.host));
			// Если адрес и порт целевого узла установлены
			if(target && this->_client.setTargetPort(state.eid, state.target.port)){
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
					/**
					 * Бюджет потоков ассоциации задаётся лишь на системах с нативным SCTP
					 */
					#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
						// Если транспорт цели несёт потоки — заказываем бюджет потоков ассоциации
						if(this->streamTarget()){
							// Набор событий SCTP исходящего клиента
							net::sctp::event_types_t events;
							// Подписываем исходящего клиента на изменение состояния ассоциации
							events.emplace(net::sctp::event_type_t::ASSOC_CHANGE);
							// Подписываем исходящего клиента на приём данных ассоциации
							events.emplace(net::sctp::event_type_t::DATA_IO);
							// Устанавливаем подписку на события SCTP исходящего клиента
							this->_client.subscription(state.eid, events);
							// Параметры инициализации ассоциации SCTP
							net::sctp::initmsg_t initmsg;
							// Задаём число исходящих потоков ассоциации
							initmsg.ostreams = 512;
							// Задаём число входящих потоков ассоциации
							initmsg.istreams = 512;
							// Заказываем бюджет потоков ассоциации до подключения
							this->_client.initMessages(state.eid, initmsg);
						}
					#endif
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
								log::debug("Connection to the target \"%s:%u\" is failed", __PRETTY_FUNCTION__, {eid, static_cast <uint16_t> (family), sid}, log::flag_t::WARNING, this->_client.getTarget(state.eid).c_str(), state.target.port);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("Connection to the target \"%s:%u\" is failed", log::flag_t::WARNING, this->_client.getTarget(state.eid).c_str(), state.target.port);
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
	string target = state.target.host;
	// Если адрес целевого узла разрешён DNS-резолвером
	if(addr != nullptr){
		// Устанавливаем разрешённый адрес в конвертер представлений
		this->_unit->addr.source(addr);
		// Получаем строковый литерал разрешённого адреса
		target = static_cast <string> (this->_unit->addr);
	}
	// Порт конечной точки туннеля
	uint16_t port = state.target.port;
	// Если цепочка несёт звенья после первого — первая труба ведёт ко второму звену
	if(!this->_chain.empty()){
		// Устанавливаем адрес следующего звена цепочки
		target = this->_chain.front().host;
		// Устанавливаем порт следующего звена цепочки
		port = this->_chain.front().port;
		// Создаём исполнитель переговоров со звеньями после первого
		state.chain = make_unique <Chain> (this->_chain, state.target.host, state.target.port);
	}
	// Создаём собственный DNS-резолвер соединения через вышестоящий прокси
	state.resolver = make_unique <unit::dns_t> (family);
	/**
	 * Создаём фасад клиента вышестоящего прокси по настроенному типу
	 */
	switch(static_cast <uint8_t> (this->_upstream)){
		// Если цепочка идёт через вышестоящий прокси SOCKS5
		case static_cast <uint8_t> (upstream_type_t::SOCKS5): {
			// Создаём фасад клиента SOCKS5 на собственном резолвере пира
			auto client = make_unique <client::socks5_t> (state.resolver.get());
			// Устанавливаем конечную точку туннеля: целевой узел за вышестоящим прокси
			client->endpoint(target, port);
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
			if(state.ctx.mode == proto::http::proxy::server_t::mode_t::FORWARD)
				// Устанавливаем режим пересылки запросов через вышестоящий прокси
				client->mode(proto::http::proxy::client_t::mode_t::FORWARD);
			// Устанавливаем конечную точку туннеля: целевой узел за вышестоящим прокси
			client->endpoint(target, port);
			// Если учётные данные для вышестоящего прокси заданы
			if(!this->_upstreamUser.empty())
				// Устанавливаем пару имя/пароль для авторизации на вышестоящем прокси
				client->setUser(this->_upstreamUser, this->_upstreamPass);
			// Закрепляем фасад клиента HTTP-прокси за пиром
			state.upstream = ::move(client);
		} break;
	}
	// Сбрасываем признак кадрирования тела ответа механизмом chunked
	state.chunked = false;
	// Сбрасываем признак выдачи ответа через вышестоящий прокси
	state.response = false;
	// Очищаем накопленные трейлеры ответа вышестоящего прокси
	state.trailers.clear();
	// Помечаем пересылку через вышестоящий HTTP-прокси в режиме FORWARD
	state.forward = ((this->_upstream == upstream_type_t::HTTP) && (state.ctx.mode == proto::http::proxy::server_t::mode_t::FORWARD) && this->_chain.empty());
	// Создаём событие клиента вышестоящего прокси потокового транспорта
	state.upstream->init(family, this->_targetType, this->_targetProtocol);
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
	if(this->serving()){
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
					if((sid != 0) && this->streamRetired(linked->second, sid))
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
					if(state.ctx.mode == proto::http::proxy::server_t::mode_t::FORWARD){
						/**
						 * Если тело запроса передаётся потоково — выдаём голову и накопленное тело
						 */
						if(state.module->streamingRequest()){
							// Собранные октеты заголовков пересылаемого запроса
							string head = "";
							/**
							 * Если заголовки пересылаемого запроса не собраны — выдаём ошибку
							 */
							if(!state.module->forwardHead(state.ctx, head)){
								// Собираем ответ о недоступности целевого узла
								state.module->failure(state.ctx, 502);
								// Отправляем ответ и закрываем пира
								this->sendResponse(entry->second, linked->second, true, sid);
								// Выходим из функции
								return;
							}
							// Отправляем заголовки запроса целевому узлу
							this->sendOrigin(state, head);
							// Помечаем заголовки пересылаемого запроса отправленными
							state.tx.head = true;
							/**
							 * Если накоплено тело запроса — досылаем его одним фрагментом
							 */
							if(!state.tx.body.empty()){
								// Собранные октеты накопленного тела
								string wire = "";
								/**
								 * Если кадрирование накопленного тела не выполнено — выдаём ошибку
								 */
								if(!state.module->forwardChunk(state.tx.body.data(), state.tx.body.size(), wire)){
									// Собираем ответ о недоступности целевого узла
									state.module->failure(state.ctx, 502);
									// Отправляем ответ и закрываем пира
									this->sendResponse(entry->second, linked->second, true, sid);
									// Выходим из функции
									return;
								}
								// Очищаем накопитель тела запроса
								state.tx.body.clear();
								/**
								 * Если октеты накопленного тела сформированы — отправляем их цели
								 */
								if(!wire.empty())
									// Отправляем накопленное тело целевому узлу
									this->sendOrigin(state, wire);
							}
							/**
							 * Если клиент уже завершил тело — завершаем пересылаемый запрос
							 */
							if(state.tx.end){
								// Собранные октеты завершения запроса
								string wire = "";
								// Трейлеры пересылаемого запроса
								proto::http::proxy::server_t::fields_t trailers;
								// Если завершение запроса собрано — отправляем его целевому узлу
								if(state.module->forwardTail(trailers, wire) && !wire.empty())
									// Отправляем завершение запроса целевому узлу
									this->sendOrigin(state, wire);
								// Снимаем признак завершения тела
								state.tx.end = false;
							}
							// Вызываем функцию обратного вызова на событие успешного подключения
							this->_callback.call <void (const event::id_t, const event::id_t, const bool)> ("connect", static_cast <event::id_t> (this->_id.eid), entry->second, true);
							// Выходим из функции
							return;
						}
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
						// Если соединение мультиплексировано, входящий транспорт зашифрован либо цель несёт потоки — splicing соединения запрещён
						if(((linked->second.front != nullptr) && linked->second.front->active()) || this->activeTLS(entry->second) || this->streamTarget()){
							// Если накоплены ранние данные туннеля — пересылаем их целевому узлу
							if(!state.rx.buffer.empty()){
								// Отправляем ранние данные туннеля целевому узлу
								this->sendTunnel(state, state.rx.buffer.data(), state.rx.buffer.size());
								// Очищаем буфер накопления ранних данных туннеля
								state.rx.buffer.clear();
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
							if(!state.rx.buffer.empty()){
								// Отправляем ранние данные туннеля целевому узлу
								this->sendTunnel(state, state.rx.buffer.data(), state.rx.buffer.size());
								// Очищаем буфер накопления ранних данных туннеля
								state.rx.buffer.clear();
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
					if((sid != 0) && this->streamRetired(linked->second, sid))
						// Выходим из функции
						return;
					// Состояние выбранного запроса
					request_t & state = this->requestState(linked->second, sid);
					// Если запрос требует пересылки обычного HTTP-запроса
					if(state.ctx.mode == proto::http::proxy::server_t::mode_t::FORWARD){
						// Если ответ целевого узла ещё не собран — дочитываем тело, кадрируемое закрытием
						if((state.ctx.state != proto::http::proxy::server_t::state_t::COMPLETED) && (state.ctx.state != proto::http::proxy::server_t::state_t::BROKEN))
							// Уведомляем модуль о закрытии соединения целевым узлом
							state.module->eofResponse(state.ctx);
						// Соединение целевого узла уже закрыто движком — снимаем связь без повторного удаления клиента
						this->_clients.erase(eid); this->_clientStreams.erase(eid);
						// Обнуляем идентификатор исходящего клиента пира
						state.eid = 0;
						/**
						 * Если ответ обслуживается потоково — выдаём накопленное и завершаем обмен
						 */
						if(state.module->streamingResponse()){
							// Если выдача потокового ответа не выполнена — закрываем клиента
							if(!this->flushResponse(peer, linked->second, sid)){
								// Удаляем подключённого пира
								this->_unit->server.destroy(peer);
								// Выходим из функции
								return;
							}
							// Завершаем потоковый обмен ответа
							this->forwardStream(peer, linked->second, sid);
						// Иначе выдаём пересылаемый ответ клиенту
						} else
							// Выдаём пересылаемый ответ клиенту
							this->forwardResponse(peer, linked->second, sid);
					// Если соединение мультиплексировано — сбрасываем только поток
					} else if((sid != 0) && (linked->second.front != nullptr) && linked->second.front->reset(sid))
						// Удаляем привязку исходящего клиента к потоку
						this->_clientStreams.erase(eid);
					// В HTTP/1.x закрываем соединение целиком
					else this->_unit->server.destroy(peer);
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
	// Если транспорт цели несёт потоки — записи разбирает обработчик сообщений, дублирующий отклик чтения не разбираем
	if(this->streamTarget())
		// Выходим из метода
		return;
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
			if((sid != 0) && this->streamRetired(linked->second, sid))
				// Выходим из функции
				return;
			// Состояние выбранного запроса
			request_t & state = this->requestState(linked->second, sid);
			// Если запрос клиента требует пересылки обычного HTTP-запроса
			if(state.ctx.mode == proto::http::proxy::server_t::mode_t::FORWARD){
				// Разбираем входящие данные ответа целевого узла
				const size_t consumed = state.module->parseResponse(buffer, size, state.ctx);
				/**
				 * Если ответ целевого узла обслуживается потоково — выдаём накопленное клиенту
				 */
				if(state.module->streamingResponse()){
					// Если ответ ещё не завершён — выдаём накопленное клиенту
					if((state.ctx.state != proto::http::proxy::server_t::state_t::BROKEN) &&
					   (state.ctx.state != proto::http::proxy::server_t::state_t::COMPLETED) &&
					   !this->flushResponse(entry->second, linked->second, sid)){
						// Записываем отказ выдачи потокового ответа в журнал
						this->journal("stream_flush_failed", entry->second, "");
						// Удаляем подключённого пира
						this->_unit->server.destroy(entry->second);
						// Выходим из функции
						return;
					}
					// Если ответ целевого узла завершён либо обмен сломан — завершаем обмен
					if((state.ctx.state == proto::http::proxy::server_t::state_t::COMPLETED) || (state.ctx.state == proto::http::proxy::server_t::state_t::BROKEN))
						// Завершаем потоковый обмен ответа
						this->forwardStream(entry->second, linked->second, sid);
					// Выходим из функции
					return;
				}
				// Если ответ целевого узла разобран полностью либо обмен сломан
				if((state.ctx.state == proto::http::proxy::server_t::state_t::COMPLETED) || (state.ctx.state == proto::http::proxy::server_t::state_t::BROKEN))
					// Выдаём пересылаемый ответ клиенту и завершаем соединение с целевым узлом
					this->forwardResponse(entry->second, linked->second, sid);
				// Если протокол переключён и за ответом 101 остались ранние данные туннеля
				if((state.ctx.mode == proto::http::proxy::server_t::mode_t::TUNNEL) && (state.ctx.state == proto::http::proxy::server_t::state_t::COMPLETED) && (consumed < size))
					// Отправляем ранние данные туннеля прокси-клиенту кадром DATA
					this->sendData(entry->second, linked->second, buffer + consumed, size - consumed, false, sid);
				// Выходим из функции
				return;
			}
			// Если туннель установлен — перекачиваем данные целевого узла клиенту
			if(state.ctx.state == proto::http::proxy::server_t::state_t::COMPLETED)
				// Отправляем данные целевого узла прокси-клиенту кадром DATA
				this->sendData(entry->second, linked->second, buffer, size, false, sid);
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
	if(this->serving()){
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
		if((sid != 0) && this->streamRetired(linked->second, sid))
			// Выходим из функции
			return;
		// Состояние выбранного запроса
		request_t & state = this->requestState(linked->second, sid);
		// Если событие выдано прежним клиентом вышестоящего прокси — выходим
		if(source != state.upstream.get())
			// Выходим из функции
			return;
		// Если ответ через вышестоящий прокси уже выдан клиенту пира
		if(state.response)
			// Выходим из функции
			return;
		// Если тело ответа кадрируется chunked и ответ ещё не собран полностью
		if(state.chunked && (state.ctx.state != proto::http::proxy::server_t::state_t::COMPLETED) && (state.ctx.state != proto::http::proxy::server_t::state_t::BROKEN)){
			// Собираем завершающий чанк с накопленными трейлерами ответа
			const string tail = ("0\r\n" + state.trailers + "\r\n");
			// Разбираем завершающий чанк ответа целевого узла
			state.module->parseResponse(tail.data(), tail.size(), state.ctx);
		}
		// Если ответ ещё не собран полностью — кадрирование закрытием соединения
		if((state.ctx.state != proto::http::proxy::server_t::state_t::COMPLETED) && (state.ctx.state != proto::http::proxy::server_t::state_t::BROKEN))
			// Уведомляем модуль о закрытии соединения целевым узлом
			state.module->eofResponse(state.ctx);
		/**
		 * Если ответ обслуживается потоково — выдаём накопленное и завершаем обмен
		 */
		if(state.module->streamingResponse()){
			// Если выдача потокового ответа не выполнена — закрываем клиента
			if(!this->flushResponse(eid, linked->second, sid)){
				// Удаляем подключённого пира
				this->_unit->server.destroy(eid);
				// Выходим из функции
				return;
			}
			// Завершаем потоковый обмен ответа
			this->forwardStream(eid, linked->second, sid);
		// Иначе выдаём пересылаемый ответ клиенту пира
		} else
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
	if(this->serving()){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Ищем пира, которому принадлежит клиент вышестоящего прокси
			auto linked = this->_peers.find(eid);
			// Если пир найден в списке активных пиров
			if(linked != this->_peers.end()){
				// Если поток уже выведен из работы — событие не обслуживаем
				if((sid != 0) && this->streamRetired(linked->second, sid))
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
					state.response = true;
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
				// Если переговоры со звеньями цепочки не завершены — продвигаем их
				if((state.chain != nullptr) && !state.chain->finished()){
					// Продвигаем переговоры со звеньями цепочки
					this->runChain(eid, linked->second, sid, nullptr, 0);
					// Выходим из функции
					return;
				}
				// Если запрос клиента требует пересылки обычного HTTP-запроса
				if(state.ctx.mode == proto::http::proxy::server_t::mode_t::FORWARD){
					/**
					 * Если тело запроса передаётся потоково — выдаём голову и накопленное тело
					 */
					if(state.module->streamingRequest()){
						// Собранные октеты заголовков пересылаемого запроса
						string head = "";
						/**
						 * Если заголовки пересылаемого запроса не собраны — выдаём ошибку
						 */
						if(!state.module->forwardHead(state.ctx, head)){
							// Собираем ответ о недоступности целевого узла
							state.module->failure(state.ctx, 502);
							// Отправляем ответ и закрываем пира
							this->sendResponse(eid, linked->second, true, sid);
							// Выходим из функции
							return;
						}
						// Отправляем заголовки запроса целевому узлу через вышестоящий прокси
						this->sendOrigin(state, head);
						// Помечаем заголовки пересылаемого запроса отправленными
						state.tx.head = true;
						/**
						 * Если накоплено тело запроса — досылаем его одним фрагментом
						 */
						if(!state.tx.body.empty()){
							// Собранные октеты накопленного тела
							string wire = "";
							/**
							 * Если кадрирование накопленного тела не выполнено — выдаём ошибку
							 */
							if(!state.module->forwardChunk(state.tx.body.data(), state.tx.body.size(), wire)){
								// Собираем ответ о недоступности целевого узла
								state.module->failure(state.ctx, 502);
								// Отправляем ответ и закрываем пира
								this->sendResponse(eid, linked->second, true, sid);
								// Выходим из функции
								return;
							}
							// Очищаем накопитель тела запроса
							state.tx.body.clear();
							/**
							 * Если октеты накопленного тела сформированы — отправляем их цели
							 */
							if(!wire.empty())
								// Отправляем накопленное тело целевому узлу
								this->sendOrigin(state, wire);
						}
						/**
						 * Если клиент уже завершил тело — завершаем пересылаемый запрос
						 */
						if(state.tx.end){
							// Собранные октеты завершения запроса
							string wire = "";
							// Трейлеры пересылаемого запроса
							proto::http::proxy::server_t::fields_t trailers;
							// Если завершение запроса собрано — отправляем его целевому узлу
							if(state.module->forwardTail(trailers, wire) && !wire.empty())
								// Отправляем завершение запроса целевому узлу
								this->sendOrigin(state, wire);
							// Снимаем признак завершения тела
							state.tx.end = false;
						}
						// Вызываем функцию обратного вызова на событие успешного подключения
						this->_callback.call <void (const event::id_t, const event::id_t, const bool)> ("connect", static_cast <event::id_t> (this->_id.eid), eid, true);
						// Выходим из функции
						return;
					}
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
					if(!state.rx.buffer.empty()){
						// Отправляем ранние данные туннеля сквозь туннель вышестоящего прокси
						state.upstream->send(state.rx.buffer.data(), state.rx.buffer.size());
						// Очищаем буфер накопления ранних данных туннеля
						state.rx.buffer.clear();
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
		if((sid != 0) && this->streamRetired(linked->second, sid))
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
				if(state.ctx.mode == proto::http::proxy::server_t::mode_t::FORWARD){
					// Если ответ через вышестоящий прокси ещё не выдан клиенту пира
					if(!state.response){
						// Если ответ целевого узла ещё не собран — дочитываем тело, кадрируемое закрытием
						if((state.ctx.state != proto::http::proxy::server_t::state_t::COMPLETED) && (state.ctx.state != proto::http::proxy::server_t::state_t::BROKEN))
							// Уведомляем модуль о закрытии соединения целевым узлом
							state.module->eofResponse(state.ctx);
						/**
						 * Если ответ обслуживается потоково — выдаём накопленное и завершаем обмен
						 */
						if(state.module->streamingResponse()){
							// Если выдача потокового ответа не выполнена — закрываем клиента
							if(!this->flushResponse(eid, linked->second, sid)){
								// Удаляем подключённого пира
								this->_unit->server.destroy(eid);
								// Выходим из функции
								return;
							}
							// Завершаем потоковый обмен ответа
							this->forwardStream(eid, linked->second, sid);
						// Иначе выдаём пересылаемый ответ клиенту
						} else
							// Выдаём пересылаемый ответ клиенту
							this->forwardResponse(eid, linked->second, sid);
					}
				// Удаляем подключённого пира
				} else this->_unit->server.destroy(eid);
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
	if((linked != this->_peers.end()) && (sid != 0) && this->streamRetired(linked->second, sid))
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
	if(this->serving()){
		// Ищем пира, которому принадлежит клиент вышестоящего прокси
		auto linked = this->_peers.find(eid);
		// Если поток уже выведен из работы — завершаем клиента без внешнего уведомления
		if((linked != this->_peers.end()) && (sid != 0) && this->streamRetired(linked->second, sid))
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
		if((sid != 0) && this->streamRetired(linked->second, sid))
			// Выходим из функции
			return;
		// Состояние выбранного запроса
		request_t & state = this->requestState(linked->second, sid);
		// Если событие выдано прежним клиентом вышестоящего прокси — выходим
		if(source != state.upstream.get())
			// Выходим из функции
			return;
		// Если идут переговоры со звеньями цепочки — кормим их данными звена
		if(state.chain != nullptr){
			// Продвигаем переговоры со звеньями цепочки
			this->runChain(eid, linked->second, sid, buffer, size);
			// Выходим из функции
			return;
		}
		// Если запрос клиента требует пересылки обычного HTTP-запроса
		if(state.ctx.mode == proto::http::proxy::server_t::mode_t::FORWARD){
			// Если тело ответа вышестоящего HTTP-прокси кадрируется механизмом chunked
			if(state.forward && state.chunked){
				// Восстанавливаем проводное представление фрагмента тела ответа (чанк)
				const string chunk = (fmk::format("%zx", size) + "\r\n" + string(reinterpret_cast <const char *> (buffer), size) + "\r\n");
				// Разбираем восстановленный чанк ответа целевого узла
				state.module->parseResponse(chunk.data(), chunk.size(), state.ctx);
			// Данные ответа поступают в проводном виде
			} else
				// Разбираем входящие данные ответа целевого узла
				state.module->parseResponse(buffer, size, state.ctx);
			/**
			 * Если ответ обслуживается потоково — выдаём накопленное клиенту
			 */
			if(state.module->streamingResponse()){
				// Если выдача потокового ответа не выполнена — закрываем клиента
				if(!this->flushResponse(eid, linked->second, sid)){
					// Удаляем подключённого пира
					this->_unit->server.destroy(eid);
					// Выходим из функции
					return;
				}
				// Если ответ целевого узла завершён либо обмен сломан — завершаем обмен
				if((state.ctx.state == proto::http::proxy::server_t::state_t::COMPLETED) || (state.ctx.state == proto::http::proxy::server_t::state_t::BROKEN))
					// Завершаем потоковый обмен ответа
					this->forwardStream(eid, linked->second, sid);
				// Выходим из функции
				return;
			}
			// Если ответ целевого узла разобран полностью либо обмен сломан
			if((state.ctx.state == proto::http::proxy::server_t::state_t::COMPLETED) || (state.ctx.state == proto::http::proxy::server_t::state_t::BROKEN))
				// Выдаём пересылаемый ответ клиенту и завершаем соединение с целевым узлом
				this->forwardResponse(eid, linked->second, sid);
			// Выходим из функции
			return;
		}
		// Если фронт обслужил полезную нагрузку UDP — выходим из функции
		if((linked->second.front != nullptr) && (state.ctx.state == proto::http::proxy::server_t::state_t::COMPLETED) && linked->second.front->datagram(sid, buffer, size))
			// Выходим из функции
			return;
		// Если туннель установлен — перекачиваем данные целевого узла клиенту
		if(state.ctx.state == proto::http::proxy::server_t::state_t::COMPLETED)
			// Отправляем данные целевого узла прокси-клиенту потоком
			this->sendData(eid, linked->second, buffer, size, false, sid);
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
		if((sid != 0) && this->streamRetired(linked->second, sid))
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
			state.trailers += (field.first + ": " + field.second + "\r\n");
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
		if((sid != 0) && this->streamRetired(linked->second, sid))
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
		state.chunked = false;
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
				state.chunked = true;
		}
		// Завершаем блок заголовков ответа пустой строкой
		head += "\r\n";
		// Разбираем восстановленную голову ответа целевого узла
		state.module->parseResponse(head.data(), head.size(), state.ctx);
		// Если обмен сломан на голове ответа целевого узла
		if(state.ctx.state == proto::http::proxy::server_t::state_t::BROKEN)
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
	// Если настроен входящий транспорт TLS — запускаем рукопожатие с клиентом
	if((this->_unit != nullptr) && (this->_id.cts > 0)){
		// Создаём идентификатор транспортного уровня TLS
		tls::coder::id_t ctl = tls::coder::io::transport(this->_id.cts);
		// Если транспортный уровень TLS не создан — рукопожатие выполнить нечем
		if(ctl == 0){
			// Уничтожаем подключившегося клиента
			this->_unit->server.destroy(cid);
			// Выходим из функции
			return;
		}
		/**
		 * Если сопоставление клиента с транспортом TLS зарегистрировано
		 */
		if(this->_tls.safety.emplace(cid, ctl).second){
			// Назначаем клиенту источник шифротекста для сетевого движка
			this->_unit->server.source(cid, [this](const event::id_t id, const uint8_t ** buffer, size_t & size) noexcept -> bool {
				// Выдаём движку очередную порцию шифротекста клиента
				return this->source(id, buffer, size);
			});
			/**
			 * Определяем семейство адресов, с которым работает клиент
			 */
			switch(static_cast <uint8_t> (this->_unit->server.family(cid))){
				// Если клиент работает с адресами IPv4
				case static_cast <uint8_t> (event::family_t::IPV4):
					// Устанавливаем клиента TLS для события
					tls::coder::peer::set(ctl, this->_unit->server.getAddress(cid, event::address_t::IPV4), this->_unit->server.getPort(cid));
				break;
				// Если клиент работает с адресами IPv6
				case static_cast <uint8_t> (event::family_t::IPV6):
					// Устанавливаем клиента TLS для события
					tls::coder::peer::set(ctl, this->_unit->server.getAddress(cid, event::address_t::IPV6), this->_unit->server.getPort(cid));
				break;
			}
			// Регистрируем функцию обратного вызова на изменение состояния TLS
			tls::coder::io::on(ctl, [this, cid](const tls::coder::id_t id, const tls::coder::state_t state) noexcept {
				// Передаём изменение состояния транспортного уровня TLS
				this->stateTLS(id, cid, state);
			});
			// Регистрируем функцию обратного вызова на получение ошибок TLS
			tls::coder::io::on(ctl, [this, cid](const tls::coder::id_t id, const tls::coder::error_t error, const string & message) noexcept {
				// Передаём ошибку транспортного уровня TLS
				this->errorTLS(id, cid, error, message);
			});
			// Регистрируем функцию обратного вызова на получение снимка браузера отправившего ClientHello
			tls::coder::io::on(ctl, [this, cid](const tls::coder::id_t id, const fingerprint::profile_t & browser) noexcept {
				// Передаём снимок браузера отправившего ClientHello
				this->fingerprintTLS(id, cid, browser);
			});
			// Устанавливаем функцию обратного вызова на событие шифрования/дешифрования данных TLS
			tls::coder::io::on(ctl, [this, cid](const tls::coder::id_t id, const tls::coder::event_t event, const uint8_t * buffer, const size_t size) noexcept {
				// Передаём событие шифрования/дешифрования транспортного уровня TLS
				this->processTLS(id, cid, event, buffer, size, nullptr);
			});
			// Если рукопожатие TLS выполнено — ждём события его завершения
			if(tls::coder::io::handshake(ctl))
				// Выходим из функции
				return;
		}
		// Уничтожаем подключившегося клиента при отказе рукопожатия
		this->_unit->server.destroy(cid);
		// Выходим из функции
		return;
	}
	// Принимаем клиента без транспортного шифрования
	this->acceptClient(eid, cid);
}
/**
 * @brief Метод приёма клиента без транспортного шифрования либо после рукопожатия TLS
 *
 * @param eid идентификатор сервера
 * @param cid идентификатор клиента
 *
 */
void awh::server::HttpProxy::acceptClient(const event::id_t eid, const event::id_t cid) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если DNS-резолвер находится в рабочем состоянии или сервер находится в рабочем состоянии
		if(this->serving()){
			// Если накоплены выведенные из работы клиенты вышестоящих прокси
			if(!this->_retired.empty())
				// Разрушаем отложенные фасады вне их собственных функций обратного вызова
				this->_retired.clear();
			// Разрушаем отложенные состояния потоков HTTP/2 вне колбэков парсера
			this->sweepStreams();
			// Если идентификатор сервера соответствует идентификатору HTTP-прокси
			if(eid == this->_id.eid){
				// Добавляем пира в список активных пиров
				auto ret = this->_peers.emplace(cid, peer_t());
				// Если пир был добавлен успешно
				if(ret.second){
					// Устанавливаем опции события подключённого пира
					if(this->_unit->server.setOptions(cid, event::options::NO_SIGILL |
					   event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::REUSE_PORT |
					   event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY)){
						// Если соединение несёт потоки HTTP/3 поверх SCTP — создаём протокольный фронт
						if((this->_unit->server.protocol(cid) == event::protocol_t::SCTP) && (this->_unit->server.type(cid) == event::type_t::SEQPACKET)){
							// Настраиваем протокольный модуль состояния пира
							this->setupRequest(ret.first->second, cid, 0, true);
							// Создаём протокольный фронт соединения HTTP/3
							ret.first->second.front = make_unique <Http3> (*this, cid);
						// Иначе обмен ведёт модуль HTTP/1.x
						} else
							// Настраиваем протокольный модуль состояния пира
							this->setupRequest(ret.first->second);
						// Записываем принятие подключения в структурированный журнал
						this->journal("accept", cid, "client connected");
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
 * @brief Метод приостановки исходящего соединения пира
 *
 * @param peer параметры пира
 *
 */
void awh::server::HttpProxy::holdOrigin(peer_t & peer) noexcept {
	// Если исходящее соединение уже приостановлено — повторная приостановка не нужна
	if(peer.paused)
		// Выходим из функции
		return;
	// Помечаем исходящее соединение приостановленным
	peer.paused = true;
	// Если соединение цели идёт через вышестоящий прокси — приостанавливаем его клиент
	if(peer.upstream != nullptr)
		// Приостанавливаем работу клиента вышестоящего прокси
		peer.upstream->pause();
	// Если исходящий клиент целевого узла создан — приостанавливаем его событие
	else if(peer.eid != 0)
		// Приостанавливаем работу события исходящего клиента
		this->_client.pause(peer.eid);
}
/**
 * @brief Метод возобновления исходящего соединения пира
 *
 * @param peer параметры пира
 *
 */
void awh::server::HttpProxy::releaseOrigin(peer_t & peer) noexcept {
	// Если исходящее соединение не приостанавливалось — возобновлять нечего
	if(!peer.paused)
		// Выходим из функции
		return;
	// Снимаем признак приостановки исходящего соединения
	peer.paused = false;
	// Если соединение цели идёт через вышестоящий прокси — возобновляем его клиент
	if(peer.upstream != nullptr)
		// Возобновляем работу клиента вышестоящего прокси
		peer.upstream->resume();
	// Если исходящий клиент целевого узла создан — возобновляем его событие
	else if(peer.eid != 0)
		// Возобновляем работу события исходящего клиента
		this->_client.resume(peer.eid);
}
/**
 * @brief Метод закрытия HTTP/1 после досылки ответа
 *
 * @param eid идентификатор клиента
 *
 */
void awh::server::HttpProxy::drainResponse(const event::id_t eid) noexcept {
	// Внешний обработчик записи мог уже удалить пира.
	auto peer = this->_peers.find(eid);
	// Внутри выдачи источника короткий хвост ещё может не попасть в очередь.
	if((peer == this->_peers.end()) || !peer->second.closing || peer->second.pulling)
		// Отсутствие работы либо незавершённая отправка запрещают закрытие.
		return;
	// Шифротекст вне очереди движка также удерживает соединение.
	auto residue = this->_tls.residue.find(eid);
	// Выдача указателя источником ещё не означает отправку всего шифротекста.
	if((residue != this->_tls.residue.end()) && (residue->second.offset < residue->second.buffer.size()))
		// Остаток будет выдан движку следующим запросом источника.
		return;
	// Неотправленный хвост проводных данных пира также удерживает соединение.
	if(!peer->second.pending.empty())
		// Остаток будет дослан по освобождении очереди отправки движка.
		return;
	// Для TCP полная непрерывная ёмкость означает отсутствие данных в обоих регионах очереди.
	if(engine::buffer::available(eid) == static_cast <size_t> (AWH_NETWORK_QUEUE_BUFFER_SIZE))
		// Теперь закрытие сокета не отбрасывает очередь приложения.
		this->_unit->server.destroy(eid);
}
/**
 * @brief Метод досылки накопленного хвоста проводных данных пира
 *
 * @param eid  идентификатор клиента
 * @param peer параметры пира
 *
 */
void awh::server::HttpProxy::flushWire(const event::id_t eid, peer_t & peer) noexcept {
	// Если накопитель пира пуст — досылать нечего
	if(peer.pending.empty())
		// Выходим из функции
		return;
	// Отправляем накопленный хвост клиента в сетевой движок
	const size_t sent = this->sendEngine(eid, peer.pending.data(), peer.pending.size());
	// Удаляем из накопителя принятую сетевым движком часть хвоста
	peer.pending.erase(0, sent);
	// Если накопитель пира опустел — возобновляем исходящее соединение пира
	if(peer.pending.empty()){
		// Возобновляем исходящее соединение пира
		this->releaseOrigin(peer);
		// Досылка хвоста могла стать последней записью соединения
		this->drainResponse(eid);
	}
}
/**
 * @brief Метод накопления неотправленного хвоста проводных данных пира
 *
 * @param peer   параметры пира
 * @param buffer буфер данных для отправки
 * @param size   размер данных для отправки
 * @return       количество принятых приложением данных
 *
 */
size_t awh::server::HttpProxy::queueWire(peer_t & peer, const void * buffer, const size_t size) noexcept {
	// Накапливаем данные в буфере отправки пира
	peer.pending.append(static_cast <const char *> (buffer), size);
	// Приостанавливаем исходящее соединение пира
	this->holdOrigin(peer);
	// Возвращаем размер принятых приложением данных
	return size;
}
/**
 * @brief Метод выдачи шифротекста TLS клиента
 *
 * @param eid    идентификатор клиента
 * @param buffer адрес указателя на буфер выдаваемых данных
 * @param size   ёмкость запроса на входе и размер выданных данных на выходе
 * @return       признак продолжения вытягивания данных
 *
 */
bool awh::server::HttpProxy::source(const event::id_t eid, const uint8_t ** buffer, size_t & size) noexcept {
	// Ищем пира, которому принадлежит идентификатор события
	auto peer = this->_peers.find(eid);
	// Базовый источник сохраняет владение буфером после возврата указателя.
	const bool result = server_t::source(eid, buffer, size);
	// Закрытие HTTP относится только к уже принятому пиру.
	if(peer != this->_peers.end()){
		// write вызывается до укладки короткого хвоста; следующий запрос источника идёт уже после неё.
		peer->second.pulling = (size > 0);
		// Последняя порция могла уйти синхронно без будущего события записи.
		if(!peer->second.pulling)
			// Проверка здесь не даст такому соединению остаться незакрытым.
			this->drainResponse(eid);
	}
	// Признак продолжения принадлежит базовому источнику TLS.
	return result;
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
		if(this->serving()){
			// Разрушаем отложенные состояния потоков HTTP/2 вне колбэков парсера
			this->sweepStreams();
			// Вызываем функцию обратного вызова на событие изменения состояния
			this->_callback.call <void (const event::id_t, const event::status_t, void *)> ("state", eid, status, ctx);
			// Если статус сервера изменился на "уничтожен"
			if(status == event::status_t::DESTROYED){
				// Если производится завершение работы текущего сервера
				if(eid == this->_id.eid)
					// Обнуляем идентификатор сервера
					this->_id.eid = 0;
				// Если производится завершение работы клиента, подключённого к серверу
				else
					// Удаляем состояние пира и связанные соединения
					this->dropPeer(eid);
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
 * @brief Метод отправки октетов клиенту с учётом входящего транспортного шифрования
 *
 * @param eid    идентификатор клиента
 * @param buffer буфер данных для отправки
 * @param size   размер данных для отправки
 * @return       количество отправленных данных
 *
 */
size_t awh::server::HttpProxy::sendWire(const event::id_t eid, const void * buffer, const size_t size) noexcept {
	// Ищем идентификатор TLS по идентификатору события клиента
	auto record = this->_tls.safety.find(eid);
	// Если для клиента установлен транспорт TLS — шифруем исходящие данные
	if(record != this->_tls.safety.end())
		// Возвращаем размер принятых к шифрованию данных
		return this->sendEngine(eid, buffer, size);
	// Ищем пира, которому принадлежит идентификатор события
	auto entry = this->_peers.find(eid);
	// Если пир не найден — отправляем данные напрямую в сетевой движок
	if(entry == this->_peers.end())
		// Возвращаем размер принятых движком данных
		return this->sendEngine(eid, buffer, size);
	// Параметры найденного пира
	peer_t & peer = entry->second;
	// Если у пира накоплен неотправленный хвост — дописываем данные в него
	if(!peer.pending.empty())
		// Возвращаем размер принятых приложением данных
		return this->queueWire(peer, buffer, size);
	// Отправляем данные клиента в сетевой движок
	const size_t sent = this->sendEngine(eid, buffer, size);
	// Если сетевой движок принял не все данные — остаток ставим в накопитель пира
	if(sent < size)
		// Накапливаем неотправленный остаток проводных данных пира
		this->queueWire(peer, static_cast <const char *> (buffer) + sent, size - sent);
	// Возвращаем размер принятых приложением данных
	return size;
}
/**
 * @brief Метод отправки октетов клиенту без накопления неотправленного хвоста
 *
 * @param eid    идентификатор клиента
 * @param buffer буфер данных для отправки
 * @param size   размер данных для отправки
 * @return       количество принятых к отправке данных
 *
 */
size_t awh::server::HttpProxy::sendEngine(const event::id_t eid, const void * buffer, const size_t size) noexcept {
	// Ищем идентификатор TLS по идентификатору события клиента
	auto record = this->_tls.safety.find(eid);
	// Если для клиента установлен транспорт TLS — шифруем исходящие данные
	if(record != this->_tls.safety.end()){
		// Шифруем данные клиента; шифротекст уйдёт в сокет через событие шифрования TLS
		if(!tls::coder::io::encrypt(record->second, buffer, size))
			// Возвращаем нулевой результат при отказе шифрования
			return 0;
		// Возвращаем размер принятых к шифрованию данных
		return size;
	}
	// Отправляем данные клиента напрямую в сетевой движок
	return this->_unit->server.send(eid, buffer, size);
}
/**
 * @brief Метод разбора открытых октетов клиента
 *
 * @param eid    идентификатор клиента
 * @param buffer буфер открытых данных клиента
 * @param size   размер открытых данных клиента
 * @param ctx    промежуточный контекст для передачи в функцию обратного вызова
 *
 */
void awh::server::HttpProxy::readPlain(const event::id_t eid, const uint8_t * buffer, const size_t size, [[maybe_unused]] void * ctx) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или сервер находится в рабочем состоянии
	if(this->serving()){
		// Если накоплены выведенные из работы клиенты вышестоящих прокси
		if(!this->_retired.empty())
			// Разрушаем отложенные фасады вне их собственных функций обратного вызова
			this->_retired.clear();
		// Разрушаем отложенные состояния потоков HTTP/2 вне колбэков парсера
		this->sweepStreams();
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Ищем пира, которому принадлежит идентификатор
			auto entry = this->_peers.find(eid);
			// Если пир для этого идентификатора найден
			if(entry != this->_peers.end()){
				// После Connection: close новые запросы не должны добавлять ответы за завершающим.
				if(entry->second.closing)
					// Досылка ответа продолжится независимо от новых входящих данных.
					return;
				// Создаём фронт HTTP/2 для соединения, если он ещё не создан
				if(entry->second.front == nullptr)
					// Создаём фронт распознавания протокола соединения
					entry->second.front = make_unique <Http2> (*this, eid);
				// Если фронт уже обслуживает соединение — все октеты принадлежат ему
				if(entry->second.front->active()){
					// Разбираем входящие данные протокольным фронтом
					entry->second.front->read(entry->second, buffer, size);
					// Выходим из функции
					return;
				}
				// Если туннель HTTP/1.x установлен — последующие байты принадлежат прикладному обмену
				if(entry->second.ctx.state == proto::http::proxy::server_t::state_t::COMPLETED){
					// Если соединение цели идёт через вышестоящий прокси — пересылаем данные сквозь его туннель
					if(entry->second.upstream != nullptr)
						// Отправляем данные туннеля целевому узлу через вышестоящий прокси
						entry->second.upstream->send(buffer, size);
					// Если исходящий клиент пира создан — пересылаем данные целевому узлу
					else if(entry->second.eid != 0)
						// Отправляем данные туннеля целевому узлу
						this->sendTunnel(this->requestState(entry->second), buffer, size);
					// Выходим из функции
					return;
				}
				// Если данные обработаны протокольным фронтом — дальнейший разбор не выполняем
				if(entry->second.front->read(entry->second, buffer, size))
					// Выходим из функции
					return;
				// Разбираем входящие данные запросов клиента протокольным модулем HTTP/1.x
				this->read(eid, entry->second, buffer, size);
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
 * @brief Метод обработки событий доступности очереди отправки сервера
 *
 * @param eid    идентификатор клиента
 * @param status новый статус очереди отправки
 * @param size   размер доступного места в очереди отправки
 * @param ctx    промежуточный контекст для передачи в функцию обратного вызова
 *
 */
void awh::server::HttpProxy::available(const event::id_t eid, const event::status_t status, const size_t size, void * ctx) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Вызываем обработчик доступности очереди отправки базового сервера
		server_t::available(eid, status, size, ctx);
		// Если очередь отправки сетевого движка освободилась — досылаем накопленный хвост пира
		if(status == event::status_t::QUEUE_AVAILABLE){
			// Ищем пира, которому принадлежит идентификатор события
			auto entry = this->_peers.find(eid);
			// Если пир найден — досылаем накопленный хвост проводных данных
			if(entry != this->_peers.end())
				// Досылаем накопленный хвост проводных данных пира
				this->flushWire(eid, entry->second);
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
	// Если транспорт SCTP SOCK_SEQPACKET — записи разбирает обработчик потока, дублирующий отклик чтения не разбираем
	if((this->_unit != nullptr) && (this->_unit->server.protocol(eid) == event::protocol_t::SCTP) && (this->_unit->server.type(eid) == event::type_t::SEQPACKET))
		// Выходим из метода
		return;
	// Если DNS-резолвер находится в рабочем состоянии или сервер находится в рабочем состоянии
	if(this->serving()){
		/**
		 * Если для клиента установлен транспорт TLS — данные приходят в шифротексте
		 */
		if(this->activeTLS(eid)){
			// Если данные клиента не расшифрованы — сообщаем об ошибке транспортного уровня
			if(!tls::coder::io::decrypt(this->_tls.safety[eid], buffer, size)){
				// Если функция обратного вызова не установлена
				if(!this->_callback.is("error_tls")){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("TLS data decryption failed", __PRETTY_FUNCTION__, {eid, buffer, size, ctx}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("TLS data decryption failed", log::flag_t::WARNING);
					#endif
				}
			}
			// Выходим из функции: расшифрованные октеты придут событием дешифрования TLS
			return;
		}
		// Разбираем открытые октеты клиента без повторного дешифрования
		this->readPlain(eid, buffer, size, ctx);
	}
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
void awh::server::HttpProxy::read(const event::id_t eid, peer_t & peer, const uint8_t * buffer, const size_t size, const uint32_t sid) noexcept {
	// Состояние выбранного запроса
	request_t & state = this->requestState(peer, sid);
	// Состояние контекста до разбора порции данных
	const auto prior = state.ctx.state;
	// Разбираем входящие данные запросов клиента
	const size_t consumed = state.module->parse(buffer, size, state.ctx);
	/**
	 * Если разбор вывел новый запрос — снимаем признак обслуживания предыдущего
	 */
	if((state.ctx.state == proto::http::proxy::server_t::state_t::REQUEST) && (prior != proto::http::proxy::server_t::state_t::REQUEST))
		// Снимаем признак обслуживания предыдущего запроса
		state.served = false;
	// Если заголовки запроса завершены с ожиданием 100 Continue, а тело ещё не получено
	if((state.ctx.state == proto::http::proxy::server_t::state_t::NONE) && state.ctx.expectContinue){
		// Собираем промежуточный ответ 100 Continue
		if(state.module->continueResponse(state.ctx))
			// Отправляем промежуточный ответ клиенту, не закрывая пира
			this->sendResponse(eid, peer, false, sid);
		// Снимаем сигнал ожидания продолжения передачи тела
		state.ctx.expectContinue = false;
	}
	// Если разбор завершён ошибкой обмена
	if(state.ctx.state == proto::http::proxy::server_t::state_t::BROKEN){
		// Собираем ответ ошибки разбора запроса
		state.module->failure(state.ctx, ((state.ctx.code != 0) ? state.ctx.code : static_cast <uint16_t> (400)));
		// Отправляем ответ и закрываем пира
		this->sendResponse(eid, peer, true, sid);
		// Выходим из функции
		return;
	}
	// Если запрос клиента разобран и ожидает решения
	if((state.ctx.state == proto::http::proxy::server_t::state_t::REQUEST) && !state.served){
		// Если запрос устанавливает туннель и за ним остались ранние данные
		if((state.ctx.mode == proto::http::proxy::server_t::mode_t::TUNNEL) && (consumed < size))
			// Сохраняем ранние данные туннеля для пересылки после подключения
			state.rx.buffer.assign(buffer + consumed, buffer + size);
		// Обслуживаем разобранный запрос пира
		this->serveRequest(eid, peer, sid);
	}
}
/**
 * @brief Метод проверки активного входящего транспортного шифрования пира
 *
 * @param eid идентификатор клиента
 * @return    результат проверки
 *
 */
bool awh::server::HttpProxy::activeTLS(const event::id_t eid) const noexcept {
	// Если входящий транспорт TLS не настроен — шифрования нет
	if(this->_id.cts == 0)
		// Возвращаем отрицательный результат проверки
		return false;
	// Ищем идентификатор TLS по идентификатору события клиента
	return (this->_tls.safety.find(eid) != this->_tls.safety.end());
}
/**
 * @brief Метод обработки событий состояния транспортного шифрования TLS
 *
 * @param id    идентификатор транспортного уровня TLS
 * @param eid   идентификатор клиента
 * @param state состояние транспортного уровня TLS
 *
 */
void awh::server::HttpProxy::stateTLS(const tls::coder::id_t id, const event::id_t eid, const tls::coder::state_t state) noexcept {
	// Если DNS-резолвер находится в рабочем состоянии или сервер находится в рабочем состоянии
	if(this->serving()){
		// Вызываем функцию обратного вызова на изменение состояния TLS
		this->_callback.call <void (const tls::coder::id_t, const event::id_t, const tls::coder::state_t)> ("state_tls", id, eid, state);
		/**
		 * Обрабатываем входящие состояния транспортного уровня TLS
		 */
		switch(static_cast <uint8_t> (state)){
			// Если состояние ошибки транспортного уровня
			case static_cast <uint8_t> (tls::coder::state_t::FAILED):
				// Уничтожаем подключившегося клиента
				this->_unit->server.destroy(eid);
			break;
			// Если состояние уничтожения объекта транспортного уровня
			case static_cast <uint8_t> (tls::coder::state_t::DESTROYED): {
				// Если сервер ещё живой
				if(this->_unit != nullptr){
					// Ищем идентификатор TLS по идентификатору события клиента
					auto record = this->_tls.safety.find(eid);
					// Если для данного идентификатора события клиента найден идентификатор TLS
					if(record != this->_tls.safety.end()){
						// Удаляем ожидающий отправки шифротекст клиента
						this->_tls.residue.erase(eid);
						// Удаляем сопоставление идентификатора клиента с идентификатором TLS
						this->_tls.safety.erase(record);
					}
					// Уничтожаем подключившегося клиента
					this->_unit->server.destroy(eid);
				}
			} break;
			// Если состояние рукопожатия успешно завершено
			case static_cast <uint8_t> (tls::coder::state_t::HANDSHAKED):
				// Принимаем клиента после завершения рукопожатия
				this->acceptClient(static_cast <event::id_t> (this->_id.eid), eid);
			break;
		}
	}
}
/**
 * @brief Метод обработки событий шифрования/дешифрования транспортного уровня TLS
 *
 * @param id     идентификатор транспортного уровня TLS
 * @param eid    идентификатор клиента
 * @param event  тип события TLS
 * @param buffer буфер данных события TLS
 * @param size   размер данных события TLS
 * @param ctx    промежуточный контекст для передачи в функцию обратного вызова
 *
 */
void awh::server::HttpProxy::processTLS(const tls::coder::id_t id, const event::id_t eid, const tls::coder::event_t event, const uint8_t * buffer, const size_t size, void * ctx) noexcept {
	// На транспорте SCTP SOCK_SEQPACKET шифрование и дешифрование записей ведёт базовый сервер
	if((this->_unit != nullptr) && (this->_unit->server.protocol(eid) == event::protocol_t::SCTP) && (this->_unit->server.type(eid) == event::type_t::SEQPACKET)){
		// Передаём событие TLS базовому серверу
		server_t::processTLS(id, eid, event, buffer, size, ctx);
		// Выходим из метода
		return;
	}
	// Если DNS-резолвер находится в рабочем состоянии или сервер находится в рабочем состоянии
	if(this->serving()){
		/**
		 * Обрабатываем тип события TLS
		 */
		switch(static_cast <uint8_t> (event)){
			// Если событие шифрования данных TLS
			case static_cast <uint8_t> (tls::coder::event_t::ENCRYPTION): {
				// Получаем ожидающий отправки шифротекст клиента
				auto & residue = this->_tls.residue[eid];
				// Если выданный сетевому движку шифротекст уже отправлен целиком
				if(residue.offset >= residue.buffer.size()){
					// Освобождаем буфер шифротекста
					residue.buffer.clear();
					// Сбрасываем позицию чтения шифротекста
					residue.offset = 0;
				// Иначе освобождаем буфер от уже отправленного шифротекста
				} else if(residue.offset > 0) {
					// Удаляем из буфера отправленную часть шифротекста
					residue.buffer.erase(0, residue.offset);
					// Сбрасываем позицию чтения шифротекста
					residue.offset = 0;
				}
				// Накапливаем шифротекст в буфере отправки клиента
				residue.buffer.append(reinterpret_cast <const char *> (buffer), size);
				// Заводим вытягивание шифротекста сетевым движком
				this->_unit->server.send(eid, nullptr, 0);
			} break;
			// Если событие дешифрования данных TLS
			case static_cast <uint8_t> (tls::coder::event_t::DECRYPTION):
				// Разбираем расшифрованные октеты без повторного дешифрования
				this->readPlain(eid, buffer, size, ctx);
			break;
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
			if((sid == 0) || !this->streamRetired(linked->second, sid)){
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
					if((sid == 0) || !this->streamRetired(linked->second, sid))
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
 * Приём сообщений SCTP собирается лишь на системах с нативным SCTP
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
	/**
	 * @brief Метод обработки принятого сообщения SCTP от клиента
	 *
	 * @param cid  идентификатор клиента
	 * @param data данные принятого сообщения
	 * @param size размер данных принятого сообщения
	 * @param info метаданные принятого сообщения SCTP
	 * @param ctx  промежуточный контекст для передачи в функцию обратного вызова
	 *
	 */
	void awh::server::HttpProxy::message(const event::id_t cid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t & info, void * ctx) noexcept {
		// Если транспорт SCTP SOCK_SEQPACKET — сообщение обрабатывает базовый сервер потоком приложения
		if((this->_unit != nullptr) && (this->_unit->server.protocol(cid) == event::protocol_t::SCTP) && (this->_unit->server.type(cid) == event::type_t::SEQPACKET))
			// Передаём сообщение базовому серверу
			server_t::message(cid, data, size, info, ctx);
	}
#endif
/**
 * @brief Метод выдачи данных туннеля клиенту
 *
 * @param eid       идентификатор пира
 * @param peer      параметры пира
 * @param buffer    буфер данных туннеля
 * @param size      размер данных туннеля
 * @param endStream признак завершения потока
 * @param sid       идентификатор потока, ноль для активного потока
 * @return          результат отправки данных
 *
 */
bool awh::server::HttpProxy::sendData(const event::id_t eid, peer_t & peer, const uint8_t * buffer, const size_t size, const bool endStream, const uint32_t sid) noexcept {
	// Если за пиром закреплён протокольный фронт — выдаём данные его потоком
	if(peer.front != nullptr){
		// Идентификатор потока для выдачи данных
		const uint32_t streamId = ((sid != 0) ? sid : peer.front->sid());
		// Если поток выбран — выдаём данные кадрами протокола фронта
		if(streamId != 0)
			// Ставим данные в очередь кадров DATA потока
			return peer.front->data(buffer, size, endStream, streamId);
	}
	// Отправляем данные туннеля клиенту в проводном виде HTTP/1.x
	return (this->sendWire(eid, buffer, size) == size);
}
/**
 * @brief Метод обслуживания отложенных состояний потоков
 *
 */
void awh::server::HttpProxy::sweepStreams() noexcept {
	/**
	 * Обслуживаем отложенные состояния потоков каждого пира
	 */
	for(auto & item : this->_peers){
		// Если за пиром закреплён протокольный фронт — обслуживаем его потоки
		if(item.second.front != nullptr)
			// Разрушаем отложенные состояния потоков пира
			item.second.front->sweep();
	}
}
/**
 * @brief Метод удаления состояния пира и связанных соединений
 *
 * @param eid идентификатор пира
 *
 */
void awh::server::HttpProxy::dropPeer(const event::id_t eid) noexcept {
	// Ищем пира, которому принадлежит идентификатор
	auto entry = this->_peers.find(eid);
	// Если пир не найден — связанные ресурсы уже освобождены
	if(entry == this->_peers.end())
		// Выходим из функции
		return;
	// Освобождаем ресурсы потоков протокольного фронта
	if(entry->second.front != nullptr)
		// Освобождаем ресурсы всех потоков соединения
		entry->second.front->close();
	// Если у пира есть прямое исходящее соединение — удаляем его
	if(entry->second.eid != 0){
		// Удаляем исходящего клиента целевого узла
		this->_client.destroy(entry->second.eid);
		// Удаляем связь исходящего клиента с пиром
		this->_clients.erase(entry->second.eid);
	}
	// Если для пира создан DNS-запрос — удаляем связь с резолвером
	if(entry->second.did != 0)
		// Удаляем связь DNS-запроса с пиром
		this->dropResolve(entry->second.did);
	// Если за пиром закреплён клиент вышестоящего прокси — откладываем его разрушение
	if(entry->second.upstream != nullptr)
		// Завершаем клиента вышестоящего прокси
		this->dropUpstream(entry->second);
	// Удаляем пира из списка активных пиров
	this->_peers.erase(entry);
}
/**
 * @brief Метод проверки признака отложенного закрытия потока
 *
 * @param peer параметры пира
 * @param sid  идентификатор потока, ноль для активного потока
 * @return     признак отложенного закрытия потока
 *
 */
bool awh::server::HttpProxy::streamRetired(const peer_t & peer, const uint32_t sid) const noexcept {
	// Проверяем признак закрытия потока протокольного фронта
	return ((peer.front != nullptr) && peer.front->retired(sid));
}
/**
 * @brief Метод запуска прослушивания основного слушателя фасада
 *
 * @param max максимальное количество ожидающих подключений
 * @return    результат запуска прослушивания
 *
 */
bool awh::server::HttpProxy::listen(const uint16_t max) noexcept {
	// Результат запуска прослушивания базового сервера
	const bool result = server_t::listen(max);
	/**
	 * Число потоков SCTP задаётся лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Если слушатель несёт потоки HTTP/3 — поднимаем бюджет потоков под их нумерацию
		if((this->_id.eid > 0) && (this->_unit != nullptr) && (this->_unit->server.protocol(this->_id.eid) == event::protocol_t::SCTP) && (this->_unit->server.type(this->_id.eid) == event::type_t::SEQPACKET)){
			// Параметры инициализации SCTP слушателя
			net::sctp::initmsg_t initmsg;
			// Задаём число исходящих потоков слушателя
			initmsg.ostreams = 512;
			// Задаём число входящих потоков слушателя
			initmsg.istreams = 512;
			// Устанавливаем параметры инициализации слушателя
			this->_unit->server.initMessages(this->_id.eid, initmsg);
		}
	#endif
	// Выводим результат
	return result;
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
 * @brief Метод обработки событий записи данных клиентом
 *
 * @param eid  идентификатор клиента
 * @param size размер данных для записи
 * @param ctx  промежуточный контекст для передачи в функцию обратного вызова
 *
 */
void awh::server::HttpProxy::write(const event::id_t eid, const size_t, [[maybe_unused]] void * ctx) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем пира, которому принадлежит событие записи
		auto entry = this->_peers.find(eid);
		// Если пир найден — дочищаем исходящие кадры протокольного фронта
		if((entry != this->_peers.end()) && (entry->second.front != nullptr))
			// Дочищаем неотправленный хвост исходящих кадров
			entry->second.front->drain();
		// Вызываем обработчик события записи базового сервера
		server_t::write(eid, 0, ctx);
		// После асинхронной досылки больше может не быть событий этого пира.
		this->drainResponse(eid);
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
	// Забираем внешнюю функцию структурированного журнала
	this->_callbacks.journal = callback.get <void (const string &, const event::id_t, const string &)> ("journal");
	// Забираем внешнюю функцию проверки доступа
	this->_callbacks.acl = callback.get <bool (const event::id_t, const string &, const uint16_t, const string &)> ("acl");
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
 * @brief Метод установки транспорта исходящих соединений
 *
 * @param type     тип сокета транспорта исходящих соединений
 * @param protocol протокол транспорта исходящих соединений
 *
 */
void awh::server::HttpProxy::targetTransport(const event::type_t type, const event::protocol_t protocol) noexcept {
	// Сохраняем тип сокета транспорта исходящих соединений
	this->_targetType = type;
	// Сохраняем протокол транспорта исходящих соединений
	this->_targetProtocol = protocol;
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
			return entry->second.target.port;
		// Получаем порт целевого узла исходящего клиента, принадлежащего пиру
		return this->_client.getTargetPort(entry->second.eid);
	}
	// Возвращаем значение по умолчанию
	return 0;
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
				return entry->second.target.host;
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
				if(addr.parse(entry->second.target.host)){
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
void awh::server::HttpProxy::mode(const proto::http::auth_t::mode_t mode) noexcept {
	// Сохраняем режим строгости проверки учётных данных
	this->_mode = mode;
}
/**
 * @brief Метод установки пользовательской страницы ошибки
 *
 */
void awh::server::HttpProxy::errorPage(const uint16_t code, const string & body) noexcept {
	// Запоминаем пользовательскую страницу ошибки
	this->_errorPages[code] = body;
}
/**
 * @brief Метод установки лимитов безопасности парсеров
 *
 */
void awh::server::HttpProxy::limits(const proto::http::parser_http_t::limits_t & limits) noexcept {
	// Запоминаем лимиты для новых протокольных модулей
	this->_limits = limits;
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
 * @brief Метод установки цепочки вышестоящих прокси
 *
 * @param hops звенья цепочки в порядке прохождения
 * @return     результат установки
 *
 */
bool awh::server::HttpProxy::upstream(const vector <upstream_t> & hops) noexcept {
	// Если цепочка пуста — возвращаем прямые соединения
	if(hops.empty()){
		// Сбрасываем звенья цепочки после первого
		this->_chain.clear();
		// Сбрасываем имя узла вышестоящего прокси
		this->_upstreamHost.clear();
		// Сбрасываем порт вышестоящего прокси
		this->_upstreamPort = 0;
		// Сбрасываем первое звено цепочки
		this->_upstream = upstream_type_t::NONE;
		// Выводим положительный результат установки
		return true;
	}
	/**
	 * Проверяем корректность звеньев цепочки: у каждого звена с типом
	 * прокси обязаны быть заданы имя узла и порт
	 */
	for(const auto & hop : hops){
		// Если тип звена NONE — проверка не требуется
		if(hop.type == upstream_type_t::NONE)
			// Переходим к следующему звену
			continue;
		// Если имя узла либо порт звена не заданы
		if(hop.host.empty() || (hop.port == 0))
			// Выводим отрицательный результат установки
			return false;
	}
	// Сохраняем тип первого звена цепочки
	this->_upstream = hops.front().type;
	// Сохраняем имя узла первого звена цепочки
	this->_upstreamHost = hops.front().host;
	// Сохраняем порт первого звена цепочки
	this->_upstreamPort = hops.front().port;
	// Сохраняем учётные данные первого звена цепочки
	this->_upstreamUser = hops.front().user;
	// Сохраняем пароль первого звена цепочки
	this->_upstreamPass = hops.front().pass;
	// Копируем звенья цепочки после первого
	this->_chain.assign(hops.begin() + 1, hops.end());
	// Выводим положительный результат установки
	return true;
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
bool awh::server::HttpProxy::upstream(const upstream_type_t type, string_view host, const uint16_t port) noexcept {
	// Если выбран режим цепочки через вышестоящий прокси
	if(type != upstream_type_t::NONE){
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
	// Сбрасываем звенья цепочки после первого
	this->_chain.clear();
	// Выводим положительный результат установки
	return true;
}
/**
 * @brief Метод записи структурированного события журнала
 *
 */
void awh::server::HttpProxy::journal(const string & event, const event::id_t eid, const string & message) noexcept {
	// Если внешняя функция журнала установлена — передаём событие потребителю
	if(this->_callbacks.journal != nullptr)
		// Вызываем внешнюю функцию журнала
		this->_callbacks.journal(event, eid, message);
}
/**
 * @brief Метод установки схемы авторизации клиентов на прокси
 *
 * @param type схема авторизации (NONE — открытый прокси)
 * @param hash хеш-функция схем Digest/HMAC
 *
 */
void awh::server::HttpProxy::scheme(const proto::http::auth_t::type_t type, const proto::http::auth_t::hash_t hash) noexcept {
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
 * @brief Метод установки функции структурированного журнала
 *
 */
void awh::server::HttpProxy::callbackJournal(function <void (const string &, const event::id_t, const string &)> callback) noexcept {
	// Сохраняем функцию структурированного журнала
	this->_callbacks.journal = ::move(callback);
}
/**
 * @brief Метод установки функции проверки доступа к целевому узлу
 *
 */
void awh::server::HttpProxy::callbackACL(function <bool (const event::id_t, const string &, const uint16_t, const string &)> callback) noexcept {
	// Сохраняем функцию проверки доступа в наборе функций фасада
	this->_callbacks.acl = ::move(callback);
}
/**
 * @brief Конструктор по умолчанию класса Пространство имён сервера
 *
 */
awh::server::HttpProxy::HttpProxy() noexcept :
 _upstreamPort(0),
 _upstream(upstream_type_t::NONE),
 _targetType(event::type_t::STREAM),
 _targetProtocol(event::protocol_t::TCP),
 _hash(proto::http::auth_t::hash_t::NONE),
 _mode(proto::http::auth_t::mode_t::SIMPLE),
 _scheme(proto::http::auth_t::type_t::NONE), 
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
	/**
	 * Приём сообщений SCTP от целевого узла доступен лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Устанавливаем функцию обратного вызова на событие получения сообщения SCTP от клиента
		this->_client.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> ("message", &server::http_proxy_t::messageClient, this, _1, _2, _3, _4);
	#endif
	// Устанавливаем функцию обратного вызова на событие ошибок клиента
	this->_client.on <void (const event::id_t, const event::error_t, const string &)> ("error", &server::http_proxy_t::errorClient, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие истечения таймаута клиента
	this->_client.on <bool (const event::id_t, const event::action_t, const uint32_t)> ("timeout", &server::http_proxy_t::timeoutClient, this, _1, _2, _3);
}
/**
 * @brief Конструктор класса Пространство имён сервера с заданными параметрами
 *
 * @param dns объект DNS-резолвера
 *
 */
awh::server::HttpProxy::HttpProxy(unit::dns_t * dns) noexcept :
 server_t(dns), _upstreamPort(0),
 _upstream(upstream_type_t::NONE),
 _targetType(event::type_t::STREAM),
 _targetProtocol(event::protocol_t::TCP),
 _hash(proto::http::auth_t::hash_t::NONE),
 _mode(proto::http::auth_t::mode_t::SIMPLE),
 _scheme(proto::http::auth_t::type_t::NONE), 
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
	/**
	 * Приём сообщений SCTP от целевого узла доступен лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Устанавливаем функцию обратного вызова на событие получения сообщения SCTP от клиента
		this->_client.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> ("message", &server::http_proxy_t::messageClient, this, _1, _2, _3, _4);
	#endif
	// Устанавливаем функцию обратного вызова на событие ошибок клиента
	this->_client.on <void (const event::id_t, const event::error_t, const string &)> ("error", &server::http_proxy_t::errorClient, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие истечения таймаута клиента
	this->_client.on <bool (const event::id_t, const event::action_t, const uint32_t)> ("timeout", &server::http_proxy_t::timeoutClient, this, _1, _2, _3);
}
/**
 * @brief Конструктор класса Пространство имён сервера с заданными параметрами
 *
 * @param cts идентификатор шаблона контекста безопасности
 *
 */
awh::server::HttpProxy::HttpProxy(const tls::coder::id_t cts) noexcept :
 server_t(cts), _upstreamPort(0),
 _upstream(upstream_type_t::NONE),
 _targetType(event::type_t::STREAM),
 _targetProtocol(event::protocol_t::TCP),
 _hash(proto::http::auth_t::hash_t::NONE),
 _mode(proto::http::auth_t::mode_t::SIMPLE),
 _scheme(proto::http::auth_t::type_t::NONE), 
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
	/**
	 * Приём сообщений SCTP от целевого узла доступен лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Устанавливаем функцию обратного вызова на событие получения сообщения SCTP от клиента
		this->_client.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> ("message", &server::http_proxy_t::messageClient, this, _1, _2, _3, _4);
	#endif
	// Устанавливаем функцию обратного вызова на событие ошибок клиента
	this->_client.on <void (const event::id_t, const event::error_t, const string &)> ("error", &server::http_proxy_t::errorClient, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие истечения таймаута клиента
	this->_client.on <bool (const event::id_t, const event::action_t, const uint32_t)> ("timeout", &server::http_proxy_t::timeoutClient, this, _1, _2, _3);
}
/**
 * @brief Конструктор класса Пространство имён сервера с заданными параметрами
 *
 * @param cts идентификатор шаблона контекста безопасности
 * @param dns объект DNS-резолвера
 *
 */
awh::server::HttpProxy::HttpProxy(const tls::coder::id_t cts, unit::dns_t * dns) noexcept :
 server_t(cts, dns), _upstreamPort(0),
 _upstream(upstream_type_t::NONE),
 _targetType(event::type_t::STREAM),
 _targetProtocol(event::protocol_t::TCP),
 _hash(proto::http::auth_t::hash_t::NONE),
 _mode(proto::http::auth_t::mode_t::SIMPLE),
 _scheme(proto::http::auth_t::type_t::NONE), 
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
	/**
	 * Приём сообщений SCTP от целевого узла доступен лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Устанавливаем функцию обратного вызова на событие получения сообщения SCTP от клиента
		this->_client.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> ("message", &server::http_proxy_t::messageClient, this, _1, _2, _3, _4);
	#endif
	// Устанавливаем функцию обратного вызова на событие ошибок клиента
	this->_client.on <void (const event::id_t, const event::error_t, const string &)> ("error", &server::http_proxy_t::errorClient, this, _1, _2, _3);
	// Устанавливаем функцию обратного вызова на событие истечения таймаута клиента
	this->_client.on <bool (const event::id_t, const event::action_t, const uint32_t)> ("timeout", &server::http_proxy_t::timeoutClient, this, _1, _2, _3);
}
/**
 * @brief Деструктор класса Пространство имён сервера
 *
 */
awh::server::HttpProxy::~HttpProxy() noexcept = default;

/**
 * @file websocket.cpp
 * @date 2026-12-08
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
 * @brief Реализация серверного фасада протокола WebSocket — класс Websocket, принимающий соединения,
 *        выполняющий переключение протокола и обмен кадрами RFC 6455 поверх HTTP/1.1, HTTP/2, HTTP/3 и SCTP
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/log.hpp"
#include "../../include/sys/fmk.hpp"
#include "../../include/sys/macro/lib.hpp"
#include "../../include/cryptography/tls/coder.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "websocket/internal/front.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Используем пространство имён placeholders
 */
using namespace placeholders;

/**
 * @brief Конструктор структуры вида транспорта дополнительного слушателя
 *
 */
awh::server::Websocket::Listener::Listener() noexcept :
 type(event::type_t::NONE), protocol(event::protocol_t::NONE) {}

/**
 * @brief Конструктор структуры состояния сессии WebSocket
 *
 */
awh::server::Websocket::Peer::Peer() noexcept :
 wirefin(false), upgraded(false), forbidden(false),
 sendPing(0), respPong(0), pingToken(0),
 authorization(proto::http::auth_t::owner_t::SERVER) {}

/**
 * @brief Метод настройки таймера пингов
 *
 */
void awh::server::Websocket::timers() noexcept {
	// Снимаем прежний таймер пингов
	if(this->_pingTimer){
		// Останавливаем ранее созданный таймер
		this->_timer.clear();
		// Сбрасываем признак активного таймера пингов
		this->_pingTimer = false;
	}
	// Если интервал отправки пингов задан
	if(this->_pingInterval > 0){
		// Создаём интервальный таймер проверки живости
		const event::id_t tid = this->_timer.interval(this->_pingInterval);
		// Если таймер создан
		if(tid > 0){
			// Устанавливаем функцию обратного вызова на срабатывание таймера
			this->_timer.on <void (const event::id_t)> (tid, [this](const event::id_t) noexcept -> void {
				// Проверяем живость сессий соединений по таймеру
				this->pinging();
			}, placeholders::_1);
			// Запоминаем признак активного таймера пингов
			this->_pingTimer = true;
		}
	}
}
/**
 * @brief Метод обработки срабатывания таймера пингов
 *
 */
void awh::server::Websocket::pinging() noexcept {
	// Список идентификаторов активных соединений для обхода
	vector <event::id_t> cids;
	// Резервируем ёмкость под число активных соединений
	cids.reserve(this->_fronts.size());
	/**
	 * Собираем идентификаторы активных соединений
	 */
	for(const auto & item : this->_fronts)
		// Запоминаем идентификатор события соединения
		cids.push_back(item.first);
	/**
	 * Проверяем живость сессий каждого соединения
	 */
	for(const event::id_t cid : cids){
		// Ищем протокольный фронт соединения
		auto entry = this->_fronts.find(cid);
		// Если соединение уже закрыто
		if(entry == this->_fronts.end())
			// Пропускаем закрытое соединение
			continue;
		// Идентификатор потерявшей живость сессии
		uint64_t sid = 0;
		// Проверяем сессии соединения и рассылаем очередные пинги
		if(entry->second->pinging(this->_pingInterval, this->_waitPong, sid)){
			// Отсоединяем фронт от фасада, чтобы закрытие не освободило его до конца обработки
			auto front = ::move(entry->second);
			// Удаляем фронт из списка активных соединений
			this->_fronts.erase(entry);
			// Уведомляем потребителя о закрытии сессии по отсутствию ответа на пинг
			if(this->_callback.is("close"))
				// Передаём код закрытия по истечении ожидания ответа
				this->_callback.call <void (const event::id_t, const uint64_t, const uint16_t)> ("close", cid, sid, 1001);
			// Отправляем кадр закрытия с причиной отсутствия ответа
			front->close(sid, 1001, "PING response not received");
			// Разрываем соединение с потерявшим живость клиентом
			front->drop(sid, 1001);
		}
	}
}
/**
 * @brief Метод обработки открытия соединения QUIC
 *
 * @param cid идентификатор события соединения
 *
 */
void awh::server::Websocket::opened(const event::id_t cid) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если транспорт HTTP/3 — создаём протокольный фронт поверх QUIC
		if(this->_version == proto::http::version_t::HTTP3)
			// Создаём протокольный фронт соединения HTTP/3
			this->_fronts.emplace(cid, make_unique <http3_t> (* this, cid));
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {cid}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки готовности потока QUIC к отправке
 *
 * @param cid идентификатор события соединения
 * @param sid идентификатор потока QUIC
 *
 */
void awh::server::Websocket::writable(const event::id_t cid, const uint64_t sid) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем протокольный фронт соединения по идентификатору
		auto entry = this->_fronts.find(cid);
		// Если фронт найден
		if(entry != this->_fronts.end())
			// Досылаем очередь недосланных октетов потока
			entry->second->writable(sid, 0);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {cid, sid}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки принятия соединения
 *
 * @param eid идентификатор события слушателя
 * @param cid идентификатор события соединения
 *
 */
void awh::server::Websocket::accept(const event::id_t eid, const event::id_t cid) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если событие принадлежит дополнительному слушателю фасада
		if(this->_listeners.find(eid) != this->_listeners.end()){
			// Устанавливаем опции события соединения
			this->_unit->server.setOptions(cid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::REUSE_PORT | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY);
			// Определяем протокол транспорта принятого соединения
			const event::protocol_t protocol = this->_unit->server.protocol(cid);
			// Если транспорт SCTP — кадры WebSocket идут напрямую без рукопожатия HTTP
			if(protocol == event::protocol_t::SCTP){
				// Тип сокета соединения задаёт способ кадрирования
				const event::type_t type = this->_unit->server.type(cid);
				// Если выбран транспорт HTTP/2 — потоковый сокет SCTP несёт мультиплексированные потоки
				if((this->_version == proto::http::version_t::HTTP2) && (type == event::type_t::STREAM)){
					// Создаём протокольный фронт соединения HTTP/2 поверх SCTP
					this->_fronts.emplace(cid, make_unique <http2_t> (* this, cid));
					// Завершаем обработку принятого соединения
					return;
				}
				// Если выбран транспорт HTTP/3 — сокет SEQPACKET несёт потоки HTTP/3
				if((this->_version == proto::http::version_t::HTTP3) && (type == event::type_t::SEQPACKET)){
					// Создаём протокольный фронт соединения HTTP/3 поверх SCTP
					this->_fronts.emplace(cid, make_unique <http3_t> (* this, cid));
					// Завершаем обработку принятого соединения
					return;
				}
				// SEQPACKET сохраняет границы сообщений, STREAM разбирает поток байтов
				const proto::websocket_t::framing_t framing = (
					(type == event::type_t::SEQPACKET) ?
					proto::websocket_t::framing_t::MESSAGE :
					proto::websocket_t::framing_t::STREAM
				);
				// Создаём базовый протокольный фронт соединения SCTP
				auto front = make_unique <front_t> (* this, cid);
				// Рукопожатие HTTP не требуется — сессия сразу готова к кадрам
				front->open(0, framing).upgraded = true;
				// Добавляем протокольный фронт в список активных
				this->_fronts.emplace(cid, ::move(front));
			// Если транспорт TCP — требуется переключение протокола Upgrade
			} else
				// Создаём протокольный фронт соединения HTTP/1.1
				this->_fronts.emplace(cid, make_unique <http1_t> (* this, cid));
		// Если идентификатор события соответствует слушателю сервера
		} else if(eid == this->_id.eid) {
			// Устанавливаем опции события соединения
			this->_unit->server.setOptions(cid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::REUSE_PORT | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY);
			// Если включён мультипротокольный режим и задан контекст TLS — TLS ведёт базовый сервер
			if(this->_multi && (this->_id.cts > 0)){
				// Передаём принятие соединения базовому серверу для создания TLS-соединения
				server_t::accept(eid, cid);
				// Дальше соединение не обрабатываем до выбора фронта по ALPN
				return;
			}
			// Если включён мультипротокольный режим без TLS — фронт создаётся позже по преамбуле
			if(this->_multi)
				// Дальше соединение не обрабатываем до выбора фронта
				return;
			// Определяем протокол транспорта принятого соединения
			const event::protocol_t protocol = this->_unit->server.protocol(cid);
			// Если транспорт SCTP — кадры WebSocket идут напрямую без рукопожатия HTTP
			if(protocol == event::protocol_t::SCTP){
				// Тип сокета соединения задаёт способ кадрирования
				const event::type_t type = this->_unit->server.type(cid);
				// Если выбран транспорт HTTP/2 — потоковый сокет SCTP несёт мультиплексированные потоки
				if((this->_version == proto::http::version_t::HTTP2) && (type == event::type_t::STREAM)){
					// Создаём протокольный фронт соединения HTTP/2 поверх SCTP
					this->_fronts.emplace(cid, make_unique <http2_t> (* this, cid));
					// Завершаем обработку принятого соединения
					return;
				}
				// Если выбран транспорт HTTP/3 — сокет SEQPACKET несёт потоки HTTP/3
				if((this->_version == proto::http::version_t::HTTP3) && (type == event::type_t::SEQPACKET)){
					// Создаём протокольный фронт соединения HTTP/3 поверх SCTP
					this->_fronts.emplace(cid, make_unique <http3_t> (* this, cid));
					// Завершаем обработку принятого соединения
					return;
				}
				// SEQPACKET сохраняет границы сообщений, STREAM разбирает поток байтов
				const proto::websocket_t::framing_t framing = (
					(type == event::type_t::SEQPACKET) ?
					proto::websocket_t::framing_t::MESSAGE :
					proto::websocket_t::framing_t::STREAM
				);
				// Создаём базовый протокольный фронт соединения SCTP
				auto front = make_unique <front_t> (* this, cid);
				// Рукопожатие HTTP не требуется — сессия сразу готова к кадрам
				front->open(0, framing).upgraded = true;
				// Добавляем протокольный фронт в список активных
				this->_fronts.emplace(cid, ::move(front));
				// Завершаем обработку принятого соединения
				return;
			}
			// Если транспорт HTTP/3 — фронт создаётся по открытию соединения QUIC
			if(this->_version == proto::http::version_t::HTTP3)
				// Завершаем обработку до открытия соединения QUIC
				return;
			// Если транспорт HTTP/2 — соединение несёт мультиплексированные потоки
			if(this->_version == proto::http::version_t::HTTP2)
				// Создаём протокольный фронт соединения HTTP/2
				this->_fronts.emplace(cid, make_unique <http2_t> (* this, cid));
			// Если транспорт TCP — требуется переключение протокола Upgrade
			else
				// Создаём протокольный фронт соединения HTTP/1.1
				this->_fronts.emplace(cid, make_unique <http1_t> (* this, cid));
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
 * @brief Метод создания протокольного фронта соединения по версии транспорта
 *
 * @param cid     идентификатор события соединения
 * @param version версия HTTP выбранного фронта
 *
 */
void awh::server::Websocket::front(const event::id_t cid, const proto::http::version_t version) noexcept {
	// Если соединение мультиплексировано — создаём фронт HTTP/2
	if(version == proto::http::version_t::HTTP2)
		// Создаём протокольный фронт соединения HTTP/2
		this->_fronts.emplace(cid, make_unique <http2_t> (* this, cid));
	// Если соединение обычное — создаём фронт HTTP/1.1
	else
		// Создаём протокольный фронт соединения HTTP/1.1
		this->_fronts.emplace(cid, make_unique <http1_t> (* this, cid));
}
/**
 * @brief Метод выбора фронта мультипротокольного соединения по октетам преамбулы
 *
 * @param eid    идентификатор события соединения
 * @param buffer буфер входящих октетов
 * @param size   размер буфера входящих октетов
 * @return       признак выбора фронта и передачи октетов фронту
 *
 */
bool awh::server::Websocket::sniff(const event::id_t eid, const uint8_t * buffer, const size_t size) noexcept {
	// Результат работы функции
	bool result = false;
	// Накопленные октеты преамбулы соединения
	vector <uint8_t> & pending = this->_preface[eid];
	// Дописываем входящие октеты в накопление преамбулы
	pending.insert(pending.end(), buffer, buffer + size);
	// Клиентская преамбула HTTP/2
	const string_view preface = proto::http::h2::proto::PREFACE;
	// Если накопление короче преамбулы и является её началом
	if((pending.size() < preface.size()) && (string_view(reinterpret_cast <const char *> (pending.data()), pending.size()) == preface.substr(0, pending.size())))
		// Преамбула ещё не собрана целиком — ждём остальные октеты
		return result;
	// Помечаем выбор фронта выполненным
	result = true;
	// Если накопление начинается с клиентской преамбулы HTTP/2
	if((pending.size() >= preface.size()) && (string_view(reinterpret_cast <const char *> (pending.data()), preface.size()) == preface))
		// Создаём фронт HTTP/2 мультипротокольного соединения
		this->front(eid, proto::http::version_t::HTTP2);
	// Иначе соединение несёт HTTP/1.1
	else
		// Создаём фронт HTTP/1.1 мультипротокольного соединения
		this->front(eid, proto::http::version_t::HTTP1_1);
	// Если фронт выбран
	if(result){
		// Ищем созданный фронт соединения
		auto entry = this->_fronts.find(eid);
		// Если фронт найден — передаём накопленные октеты ему целиком
		if(entry != this->_fronts.end())
			// Передаём октеты преамбулы протокольному фронту соединения
			entry->second->read(pending.data(), pending.size());
		// Очищаем накопление преамбулы выбранного соединения
		this->_preface.erase(eid);
	}
	// Выводим результат выбора фронта
	return result;
}
/**
 * @brief Метод обработки изменения состояния TLS
 *
 * @details Базовый сервер при TLS не вызывает виртуальный accept до рукопожатия,
 *          а по его завершении транслирует событие accept потребителю. Здесь
 *          мультипротокольный фасад сам создаёт фронт соединения по имени
 *          согласованного ALPN-протокола именно этого TLS-соединения, поэтому
 *          конфигурация контекста сервера и клиента может различаться
 *          идентификаторами ALPN.
 *
 * @param id    идентификатор TLS
 * @param eid   идентификатор клиента
 * @param state состояние TLS
 *
 */
void awh::server::Websocket::stateTLS(const tls::coder::id_t id, const event::id_t eid, [[maybe_unused]] const tls::coder::state_t state) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если рукопожатие TLS успешно завершено и включён мультипротокольный режим
		if((state == tls::coder::state_t::HANDSHAKED) && this->_multi){
			// Устанавливаем опции события TLS-соединения аналогично обычному принятию
			this->_unit->server.setOptions(eid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::REUSE_PORT | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY);
			// Маркер имени согласованного ALPN-протокола в информационной строке
			const string marker = "Protocol ALPN: ";
			// Информационная строка TLS-соединения с согласованным именем ALPN
			const string info = tls::coder::io::info(id);
			// Начало имени согласованного ALPN-протокола в информационной строке
			const size_t begin = info.find(marker);
			// Имя согласованного ALPN-протокола этого соединения с переводом строки
			string negotiated = ((begin != string::npos) ? info.substr(begin + marker.size()) : "");
			/**
			 * Удаляем переводы строки из хвоста имени согласованного ALPN-протокола
			 */
			while(!negotiated.empty() && ((negotiated.back() == '\n') || (negotiated.back() == '\r')))
				// Удаляем завершающий перевод строки имени ALPN-протокола
				negotiated.pop_back();
			// Версия HTTP выбранного по имени ALPN фронта соединения
			const proto::http::version_t version = (
				fmk::compare(negotiated, "h2") ?
				proto::http::version_t::HTTP2 :
				proto::http::version_t::HTTP1_1
			);
			// Создаём фронт соединения по имени согласованного ALPN-протокола
			this->front(eid, version);
			// Ищем ранние расшифрованные октеты, полученные до выбора фронта
			auto pending = this->_preface.find(eid);
			// Если ранние октеты накоплены — отдаём их созданному фронту
			if((pending != this->_preface.end()) && !pending->second.empty()){
				// Ищем созданный фронт соединения
				auto entry = this->_fronts.find(eid);
				// Если фронт найден — передаём накопленные октеты ему целиком
				if(entry != this->_fronts.end())
					// Передаём ранние октеты протокольному фронту соединения
					entry->second->read(pending->second.data(), pending->second.size());
				// Удаляем накопление ранних октетов выбранного соединения
				this->_preface.erase(pending);
			}
		}
		// Иначе передаём состояние TLS базовому серверу
		else
			// Обрабатываем состояние TLS средствами базового фасада
			server_t::stateTLS(id, eid, state);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {id, eid, static_cast <uint16_t> (state)}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки события шифрования и дешифрования TLS
 *
 * @details Шифротекст обрабатывается базовым сервером (его residue-очередь),
 *          а расшифрованные октеты мультипротокольного соединения сразу
 *          уходят выбранному фронту минуя потребительский read.
 *
 * @param id     идентификатор TLS
 * @param eid    идентификатор клиента
 * @param event  тип события TLS
 * @param buffer буфер данных события TLS
 * @param size   размер данных события TLS
 * @param ctx    промежуточный контекст для передачи в функцию обратного вызова
 *
 */
void awh::server::Websocket::processTLS(const tls::coder::id_t id, const event::id_t eid, const tls::coder::event_t event, const uint8_t * buffer, const size_t size, void * ctx) noexcept {
	// Если включён мультипротокольный режим и пришло расшифрование — октеты принадлежат фронту
	if(this->_multi && (event == tls::coder::event_t::DECRYPTION)){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Ищем протокольный фронт соединения по идентификатору
			auto entry = this->_fronts.find(eid);
			// Если фронт найден — передаём расшифрованные октеты ему
			if(entry != this->_fronts.end())
				// Передаём октеты соединения протокольному фронту
				entry->second->read(buffer, size);
			// Иначе фронт ещё не выбран — накапливаем ранние октеты до выбора по ALPN
			else
				// Дописываем расшифрованные октеты в накопление соединения
				this->_preface[eid].insert(this->_preface[eid].end(), buffer, buffer + size);
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {id, eid, static_cast <uint16_t> (event), buffer, size, ctx}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
		// Дальше событие не обрабатываем — октеты уже у фронта
		return;
	}
	// Иначе обрабатываем событие средствами базового фасада
	server_t::processTLS(id, eid, event, buffer, size, ctx);
}
/**
 * @brief Метод обработки закрытия соединения QUIC
 *
 * @param cid   идентификатор события соединения
 * @param error код ошибки закрытия
 *
 */
void awh::server::Websocket::closed(const event::id_t cid, [[maybe_unused]] const proto::quic::error_t error) noexcept {
	// Удаляем протокольный фронт соединения из списка активных
	this->_fronts.erase(cid);
	// Удаляем накопление преамбулы закрытого соединения
	this->_preface.erase(cid);
}
/**
 * @brief Метод обработки изменения состояния соединения
 *
 * @param eid    идентификатор события соединения
 * @param status статус состояния
 * @param ctx    контекст события
 *
 */
void awh::server::Websocket::state(const event::id_t eid, const event::status_t status, [[maybe_unused]] void * ctx) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если соединение удалено
		if(status == event::status_t::DESTROYED){
			// Удаляем протокольный фронт соединения из списка активных
			this->_fronts.erase(eid);
			// Удаляем накопление преамбулы уничтоженного соединения
			this->_preface.erase(eid);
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid, static_cast <uint16_t> (status), ctx}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки получения данных
 *
 * @param eid    идентификатор события соединения
 * @param buffer буфер входящих данных
 * @param size   размер буфера входящих данных
 * @param ctx    контекст события
 *
 */
void awh::server::Websocket::read(const event::id_t eid, const uint8_t * buffer, const size_t size, [[maybe_unused]] void * ctx) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если задан контекст безопасности TLS — шифротекст расшифровывает базовый сервер
		if(this->_id.cts > 0){
			// Делегируем получение октетов базовому серверу
			server_t::read(eid, buffer, size, ctx);
			// Завершаем обработку — октеты принадлежат транспорту TLS
			return;
		}
		// Ищем протокольный фронт соединения по идентификатору
		auto entry = this->_fronts.find(eid);
		/**
		 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
		 */
		#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
			// Если соединение несёт HTTP/3 поверх SCTP — октеты приходят откликом сообщения с метаданными
			if((entry != this->_fronts.end()) && (dynamic_cast <http3_t *> (entry->second.get()) != nullptr))
				// Завершаем обработку — октеты уже переданы откликом сообщения
				return;
		#endif
		// Если фронт найден
		if(entry != this->_fronts.end())
			// Передаём входящие октеты протокольному фронту
			entry->second->read(buffer, size);
		// Если фронт ещё не выбран в мультипротокольном режиме — выбираем по преамбуле
		else if(this->_multi && (buffer != nullptr) && (size > 0))
			// Выбираем фронт по накопленным октетам преамбулы
			static_cast <void> (this->sniff(eid, buffer, size));
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {eid, buffer, size, ctx}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки освобождения очереди отправки соединения
 *
 * @param eid    идентификатор события соединения
 * @param status статус события соединения
 * @param size   объём освободившейся очереди отправки
 * @param ctx    промежуточный контекст отклика
 *
 */
void awh::server::Websocket::available(const event::id_t eid, [[maybe_unused]] const event::status_t status, const size_t size, [[maybe_unused]] void * ctx) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем протокольный фронт соединения по идентификатору
		auto entry = this->_fronts.find(eid);
		// Если фронт найден — досылаем очередь отправки сессии
		if(entry != this->_fronts.end())
			// Досылаем накопленные октеты сессии
			entry->second->available(size);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {eid, static_cast <uint16_t> (status), size, ctx}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки данных потока QUIC
 *
 * @param cid  идентификатор события соединения
 * @param sid  идентификатор потока QUIC
 * @param data данные потока
 * @param fin  признак завершения потока
 *
 */
void awh::server::Websocket::stream(const event::id_t cid, const uint64_t sid, const string & data, const bool fin) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем протокольный фронт соединения по идентификатору
		auto entry = this->_fronts.find(cid);
		// Если фронт найден
		if(entry != this->_fronts.end())
			// Передаём данные потока протокольному фронту
			entry->second->stream(sid, data, fin);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {cid, sid, data, fin}, log::flag_t::CRITICAL, error.what());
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
 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
	/**
	 * @brief Метод обработки сообщения SCTP вместе с метаданными потока
	 *
	 * @param eid  идентификатор события соединения
	 * @param data данные принятого сообщения SCTP
	 * @param size размер данных принятого сообщения SCTP
	 * @param info метаданные принятого сообщения SCTP
	 * @param ctx  контекст события
	 *
	 */
	void awh::server::Websocket::message(const event::id_t eid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t & info, [[maybe_unused]] void * ctx) noexcept {
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Ищем протокольный фронт соединения по идентификатору
			auto entry = this->_fronts.find(eid);
			// Если фронт найден и несёт HTTP/3 поверх SCTP
			if((entry != this->_fronts.end()) && (dynamic_cast <http3_t *> (entry->second.get()) != nullptr)){
				// Собираем октеты принятого сообщения потока
				const string message = (((data != nullptr) && (size > 0)) ? string(reinterpret_cast <const char *> (data), size) : string());
				// Передаём сообщение потока протокольному фронту
				entry->second->stream(static_cast <uint64_t> (info.num), message, (size == 0));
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
				log::debug("%s", __PRETTY_FUNCTION__, {eid, data, size, ctx}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	}
#endif
/**
 * @brief Метод остановки работы сервера
 *
 */
void awh::server::Websocket::stop() noexcept {
	// Останавливаем таймер пингов
	this->_timer.clear();
	// Сбрасываем признак активного таймера пингов
	this->_pingTimer = false;
	// Останавливаем работу базового сервера
	server_t::stop();
}
/**
 * @brief Метод запуска работы сервера
 *
 */
void awh::server::Websocket::start() noexcept {
	// Настраиваем таймер пингов до входа в цикл событий
	this->timers();
	// Запускаем работу базового сервера
	server_t::start();
}
/**
 * @brief Метод запуска прослушивания основного слушателя фасада
 *
 * @param max максимальное количество ожидающих подключений
 * @return    результат запуска прослушивания
 *
 */
bool awh::server::Websocket::listen(const uint16_t max) noexcept {
	/**
	 * Число потоков SCTP задаётся лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Если слушатель несёт потоки HTTP/3 — задаём число потоков SCTP под них
		if((this->_id.eid > 0) && (this->_unit->server.protocol(this->_id.eid) == event::protocol_t::SCTP) && (this->_unit->server.type(this->_id.eid) == event::type_t::SEQPACKET) && (this->_version == proto::http::version_t::HTTP3)){
			// Параметры инициализации SCTP слушателя
			net::sctp::initmsg_t initmsg;
			// Задаём число исходящих потоков слушателя
			initmsg.ostreams = 64;
			// Задаём число входящих потоков слушателя
			initmsg.istreams = 64;
			// Устанавливаем параметры инициализации слушателя
			this->_unit->server.initMessages(this->_id.eid, initmsg);
		}
	#endif
	// Передаём запуск прослушивания базовому серверу
	return server_t::listen(max);
}
/**
 * @brief Метод установки названия сервера для Digest-вызова авторизации
 *
 * @param realm название сервера
 *
 */
void awh::server::Websocket::realm(string_view realm) noexcept {
	// Запоминаем название сервера для Digest-вызова авторизации
	this->_realm = string(realm);
}
/**
 * @brief Метод включения мультипротокольного режима выбора фронта
 *
 * @param enabled признак включения мультипротокольного режима
 *
 */
void awh::server::Websocket::multi(const bool enabled) noexcept {
	// Запоминаем признак мультипротокольного режима фасада
	this->_multi = enabled;
}
/**
 * @brief Метод установки режима строгости проверки учётных данных
 *
 * @param mode режим проверки (SIMPLE либо STRICT)
 *
 */
void awh::server::Websocket::mode(const proto::http::auth_t::mode_t mode) noexcept {
	// Запоминаем режим строгости проверки учётных данных
	this->_mode = mode;
}
/**
 * @brief Метод установки версии HTTP транспорта
 *
 * @param version версия HTTP (HTTP1_1, HTTP2 либо HTTP3)
 *
 */
void awh::server::Websocket::version(const proto::http::version_t version) noexcept {
	// Запоминаем версию HTTP транспорта фасада
	this->_version = version;
}
/**
 * @brief Метод включения расширения permessage-deflate (RFC 7692)
 *
 * @param enabled признак включения расширения
 *
 */
void awh::server::Websocket::permessageDeflate(const bool enabled) noexcept {
	// Запоминаем признак готовности к расширению permessage-deflate
	this->_permessage = enabled;
	// Включаем кодирование permessage-deflate
	this->_encode.enabled = enabled;
	// Включаем декодирование permessage-deflate
	this->_decode.enabled = enabled;
}
/**
 * @brief Метод включения направления permessage-deflate (RFC 7692)
 *
 * @param event   направление обработки данных
 * @param enabled признак включения сжатия направления
 *
 */
void awh::server::Websocket::permessageDeflate(const compressor::event_t event, const bool enabled) noexcept {
	// Если направление кодирования — запоминаем признак сжатия исходящих сообщений
	if(event == compressor::event_t::ENCODE)
		// Запоминаем признак кодирования permessage-deflate
		this->_encode.enabled = enabled;
	// Если направление декодирования — запоминаем признак приёма сжатых сообщений
	else if(event == compressor::event_t::DECODE)
		// Запоминаем признак декодирования permessage-deflate
		this->_decode.enabled = enabled;
	// Расширение согласуется, пока включено хотя бы одно направление
	this->_permessage = (this->_encode.enabled || this->_decode.enabled);
}
/**
 * @brief Метод установки функций обратного вызова
 *
 * @param callback функции обратного вызова
 *
 */
void awh::server::Websocket::callback(const callback_t & callback) noexcept {
	// Запоминаем функции обратного вызова потребителя
	this->_callback = callback;
}
/**
 * @brief Метод установки поддерживаемых подпротоколов
 *
 * @param subprotocols список поддерживаемых подпротоколов
 *
 */
void awh::server::Websocket::subprotocols(const vector <string> & subprotocols) noexcept {
	// Запоминаем список поддерживаемых подпротоколов
	this->_subprotocols = subprotocols;
}
/**
 * @brief Метод установки дополнительного заголовка ответа переключения протокола
 *
 * @param name  название заголовка
 * @param value значение заголовка
 *
 */
void awh::server::Websocket::header(string_view name, string_view value) noexcept {
	// Устанавливаем дополнительный заголовок ответа с заменой прежнего значения
	this->_headers.emplace(name, value, proto::http::headers_t::mode_t::REPLACE);
}
/**
 * @brief Метод установки дополнительных заголовков ответа переключения протокола
 *
 * @param headers дополнительные заголовки ответа
 *
 */
void awh::server::Websocket::headers(const proto::http::headers_t & headers) noexcept {
	// Запоминаем дополнительные заголовки ответа переключения протокола
	this->_headers = headers;
}
/**
 * @brief Метод установки переиспользования контекста направления (RFC 7692)
 *
 * @param event    направление обработки данных
 * @param takeover признак переиспользования контекста направления
 *
 */
void awh::server::Websocket::takeover(const compressor::event_t event, const bool takeover) noexcept {
	// Если направление кодирования — запоминаем признак переиспользования контекста
	if(event == compressor::event_t::ENCODE)
		// Запоминаем переиспользование контекста кодирования фасада
		this->_encode.takeover = takeover;
	// Если направление декодирования — запоминаем признак переиспользования контекста
	else if(event == compressor::event_t::DECODE)
		// Запоминаем переиспользование контекста декодирования фасада
		this->_decode.takeover = takeover;
}
/**
 * @brief Метод установки поддержки окна направления в предложении (RFC 7692)
 *
 * @param event   направление обработки данных
 * @param offered признак поддержки параметра max_window_bits направления в предложении
 *
 */
void awh::server::Websocket::offerWindow(const compressor::event_t event, const bool offered) noexcept {
	// Если направление кодирования — запоминаем поддержку окна кодирования в предложении
	if(event == compressor::event_t::ENCODE)
		// Запоминаем поддержку окна кодирования в предложении фасада
		this->_encode.offerWindow = offered;
	// Если направление декодирования — запоминаем поддержку окна декодирования в предложении
	else if(event == compressor::event_t::DECODE)
		// Запоминаем поддержку окна декодирования в предложении фасада
		this->_decode.offerWindow = offered;
}
/**
 * @brief Метод установки окна направления permessage-deflate (RFC 7692)
 *
 * @param event      направление обработки данных
 * @param windowBits размер окна направления (0 — умолчание)
 *
 */
void awh::server::Websocket::windowBits(const compressor::event_t event, const uint16_t windowBits) noexcept {
	// Если направление кодирования — запоминаем размер окна кодирования
	if(event == compressor::event_t::ENCODE)
		// Запоминаем размер окна кодирования permessage-deflate
		this->_encode.windowBits = windowBits;
	// Если направление декодирования — запоминаем размер окна декодирования
	else if(event == compressor::event_t::DECODE)
		// Запоминаем размер окна декодирования permessage-deflate
		this->_decode.windowBits = windowBits;
}
/**
 * @brief Метод установки предельного размера сообщения
 *
 * @param size предельный размер сообщения в октетах (0 — предел не задан)
 *
 */
void awh::server::Websocket::maxMessage(const size_t size) noexcept {
	// Запоминаем предельный размер сообщения
	this->_maxMessage = size;
}
/**
 * @brief Метод установки списка разрешённых источников запроса
 *
 * @param origins список разрешённых значений заголовка Origin (пустой — проверка не ведётся)
 *
 */
void awh::server::Websocket::origins(const vector <string> & origins) noexcept {
	// Запоминаем список разрешённых источников запроса
	this->_origins = origins;
}
/**
 * @brief Метод установки порядка выбора подпротокола
 *
 * @param enabled признак выбора по порядку предложения клиента
 *
 */
void awh::server::Websocket::subprotocolClientFirst(const bool enabled) noexcept {
	// Запоминаем порядок выбора подпротокола
	this->_clientFirst = enabled;
}
/**
 * @brief Метод установки схемы HTTP-авторизации переключения протокола
 *
 * @param type схема авторизации (NONE отключает проверку)
 * @param hash алгоритм хэширования для DIGEST и HMAC
 *
 */
void awh::server::Websocket::scheme(const proto::http::auth_t::type_t type, const proto::http::auth_t::hash_t hash) noexcept {
	// Запоминаем алгоритм хэширования HTTP-авторизации
	this->_hash = hash;
	// Запоминаем схему HTTP-авторизации переключения протокола
	this->_scheme = type;
}
/**
 * @brief Метод добавления дополнительного слушателя
 *
 * @details Событие слушателя заводится на общем юните транспорта и запускается прослушиванием:
 *          общий цикл событий опрашивает все слушатели фасада.
 *
 * @param family   семейство адресов слушателя
 * @param type     тип сокета транспорта слушателя
 * @param protocol протокол транспорта слушателя
 * @param host     адрес хоста слушателя
 * @param port     порт прослушивания
 * @param max      максимальное количество ожидающих подключений
 * @return         идентификатор события слушателя (0 — слушатель не создан)
 *
 */
awh::event::id_t awh::server::Websocket::addListener(const event::family_t family, const event::type_t type, const event::protocol_t protocol, string_view host, const uint16_t port, const uint16_t max) noexcept {
	// Признак транспорта QUIC слушателя
	const bool quic = (protocol == event::protocol_t::QUIC);
	// Тип сокета транспорта слушателя: для QUIC соединения идут поверх дейтаграммного сокета
	const event::type_t socket = (quic ? event::type_t::DATAGRAM : type);
	// Выдаём событие слушателя на юните выбранного транспорта
	const event::id_t eid = (quic ? this->_unit->quic.issue(family, socket, protocol) : this->_unit->server.issue(family, socket, protocol));
	// Если событие слушателя создано
	if(eid > 0){
		// Тип адреса слушателя по семейству адресов
		const event::address_t address = (
			(family == event::family_t::IPV6) ? event::address_t::IPV6 :
			((family == event::family_t::UDS) ? event::address_t::UDS : event::address_t::IPV4)
		);
		// Вид транспорта дополнительного слушателя
		listener_t listener;
		// Запоминаем тип сокета транспорта слушателя
		listener.type = socket;
		// Запоминаем протокол транспорта слушателя
		listener.protocol = protocol;
		// Добавляем слушатель в список дополнительных слушателей фасада
		this->_listeners.emplace(eid, listener);
		// Если транспорт слушателя QUIC — настраиваем событие на юните QUIC
		if(quic){
			// Устанавливаем адрес слушателя
			this->_unit->quic.setAddress(eid, address, host);
			// Устанавливаем порт слушателя
			this->_unit->quic.setPort(eid, port);
			// Фиксируем параметры события слушателя
			this->_unit->quic.commit(eid);
			// Запускаем прослушивание события слушателя
			this->_unit->quic.listen(eid, max);
		// Иначе настраиваем событие на общем юните сервера
		} else {
			// Устанавливаем адрес слушателя
			this->_unit->server.setAddress(eid, address, host);
			// Устанавливаем порт слушателя
			this->_unit->server.setPort(eid, port);
			// Фиксируем параметры события слушателя
			this->_unit->server.commit(eid);
			/**
			 * Число потоков SCTP задаётся лишь на системах с нативным SCTP
			 */
			#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
				// Если слушатель несёт потоки HTTP/3 — задаём число потоков SCTP под них
				if((protocol == event::protocol_t::SCTP) && (socket == event::type_t::SEQPACKET) && (this->_version == proto::http::version_t::HTTP3)){
					// Параметры инициализации SCTP слушателя
					net::sctp::initmsg_t initmsg;
					// Задаём число исходящих потоков слушателя
					initmsg.ostreams = 64;
					// Задаём число входящих потоков слушателя
					initmsg.istreams = 64;
					// Устанавливаем параметры инициализации слушателя
					this->_unit->server.initMessages(eid, initmsg);
				}
			#endif
			// Запускаем прослушивание события слушателя
			this->_unit->server.listen(eid, max);
		}
	}
	// Возвращаем идентификатор события слушателя
	return eid;
}
/**
 * @brief Метод установки времени ожидания ответа на пинг
 *
 * @param sec время ожидания ответа в секундах (ноль отключает проверку)
 *
 */
void awh::server::Websocket::waitPong(const uint16_t sec) noexcept {
	// Устанавливаем время ожидания ответа на пинг в миллисекундах
	this->_waitPong = (static_cast <uint32_t> (sec) * 1000);
}
/**
 * @brief Метод установки интервала отправки пингов
 *
 * @param sec интервал времени выполнения пингов в секундах (ноль отключает)
 *
 */
void awh::server::Websocket::pingInterval(const uint16_t sec) noexcept {
	// Устанавливаем интервал отправки пингов в миллисекундах
	this->_pingInterval = (static_cast <uint32_t> (sec) * 1000);
	// Если таймер пингов активен - пересоздаём его с новым интервалом
	if(this->_pingTimer)
		// Перенастраиваем таймер пингов
		this->timers();
}
/**
 * @brief Метод отправки кадра PING проверки доступности клиента
 *
 * @param cid    идентификатор события соединения
 * @param buffer буфер полезной нагрузки кадра
 * @param size   размер буфера полезной нагрузки кадра
 * @return       результат отправки кадра
 *
 */
bool awh::server::Websocket::ping(const event::id_t cid, const void * buffer, const size_t size) noexcept {
	// Ищем протокольный фронт соединения
	auto entry = this->_fronts.find(cid);
	// Если соединение не найдено
	if(entry == this->_fronts.end())
		// Выводим отказ
		return false;
	// Отправляем кадр PING всем активным сессиям соединения
	return entry->second->broadcast(buffer, size);
}
/**
 * @brief Метод установки функции проверки токена доступа BEARER
 *
 * @param callback функция проверки токена доступа
 *
 */
void awh::server::Websocket::callbackCheckToken(function <bool (const string &)> callback) noexcept {
	// Запоминаем функцию проверки токена доступа BEARER
	this->_callbacks.checkToken = callback;
}
/**
 * @brief Метод установки функции извлечения секретного ключа HMAC
 *
 * @param callback функция извлечения секретного ключа по идентификатору ключа
 *
 */
void awh::server::Websocket::callbackExtractKey(function <string (const string &)> callback) noexcept {
	// Запоминаем функцию извлечения секретного ключа HMAC
	this->_callbacks.extractKey = callback;
}
/**
 * @brief Метод установки функции извлечения пароля DIGEST по логину
 *
 * @param callback функция извлечения пароля по логину
 *
 */
void awh::server::Websocket::callbackExtractPass(function <string (const string &)> callback) noexcept {
	// Запоминаем функцию извлечения пароля DIGEST
	this->_callbacks.extractPass = callback;
}
/**
 * @brief Метод установки функции проверки пары логин/пароль BASIC
 *
 * @param callback функция проверки пары логин/пароль
 *
 */
void awh::server::Websocket::callbackCheckUser(function <bool (const string &, const string &)> callback) noexcept {
	// Запоминаем функцию проверки пары логин/пароль BASIC
	this->_callbacks.checkUser = callback;
}
/**
 * @brief Метод закрытия соединения кадром закрытия
 *
 * @param cid    идентификатор события соединения
 * @param code   код закрытия соединения
 * @param reason причина закрытия соединения
 *
 */
void awh::server::Websocket::close(const event::id_t cid, const uint64_t code, string_view reason) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем протокольный фронт соединения по идентификатору
		auto entry = this->_fronts.find(cid);
		// Если фронт найден
		if(entry != this->_fronts.end())
			// Закрываем единственную сессию соединения кадром закрытия
			entry->second->close(0, code, reason);
		// Закрываем соединение средствами базового фасада
		this->server_t::close(cid, code, reason);
		// Удаляем протокольный фронт соединения из списка активных
		this->_fronts.erase(cid);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {cid, code, reason}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод закрытия потока HTTP/2 и HTTP/3 кадром закрытия
 *
 * @param cid    идентификатор события соединения
 * @param sid    идентификатор потока
 * @param code   код закрытия соединения
 * @param reason причина закрытия соединения
 *
 */
void awh::server::Websocket::close(const event::id_t cid, const uint64_t sid, const uint64_t code, string_view reason) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем протокольный фронт соединения по идентификатору
		auto entry = this->_fronts.find(cid);
		// Если фронт найден
		if(entry != this->_fronts.end())
			// Закрываем сессию потока кадром закрытия и признаком конца DATA
			entry->second->close(sid, code, reason);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {cid, sid, code, reason}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод отправки сообщения соединению
 *
 * @param cid    идентификатор события соединения
 * @param buffer буфер данных сообщения
 * @param size   размер буфера данных сообщения
 * @param text   признак текстового сообщения
 * @return       результат отправки сообщения
 *
 */
bool awh::server::Websocket::sendMessage(const event::id_t cid, const void * buffer, const size_t size, const bool text) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем протокольный фронт соединения по идентификатору
		auto entry = this->_fronts.find(cid);
		// Если фронт найден
		if(entry != this->_fronts.end())
			// Отправляем сообщение единственной сессии соединения
			result = entry->second->send(0, buffer, size, text);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {cid, buffer, size, text}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Сообщаем о неудачной отправке сообщения
		result = false;
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод отправки сообщения потоку HTTP/2 и HTTP/3
 *
 * @param cid    идентификатор события соединения
 * @param sid    идентификатор потока
 * @param buffer буфер данных сообщения
 * @param size   размер буфера данных сообщения
 * @param text   признак текстового сообщения
 * @return       результат отправки сообщения
 *
 */
bool awh::server::Websocket::sendMessage(const event::id_t cid, const uint64_t sid, const void * buffer, const size_t size, const bool text) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем протокольный фронт соединения по идентификатору
		auto entry = this->_fronts.find(cid);
		// Если фронт найден
		if(entry != this->_fronts.end())
			// Отправляем сообщение сессии потока
			result = entry->second->send(sid, buffer, size, text);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {cid, sid, buffer, size, text}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Сообщаем о неудачной отправке сообщения
		result = false;
	}
	// Выводим результат
	return result;
}
/**
 * @brief Конструктор класса Пространство имён протоколов
 *
 */
awh::server::Websocket::Websocket() noexcept :
 _multi(false), _pingTimer(false),
 _permessage(false), _clientFirst(true), 
 _waitPong(AWH_PING_INTERVAL * 2),
 _pingInterval(AWH_PING_INTERVAL), _maxMessage(0),
 _version(proto::http::version_t::HTTP1_1),
 _hash(proto::http::auth_t::hash_t::NONE),
 _mode(proto::http::auth_t::mode_t::SIMPLE),
 _scheme(proto::http::auth_t::type_t::NONE),
 _realm{""} {
	/**
	 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Подписываемся на приём сообщений SCTP вместе с метаданными потока
		this->_unit->server.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &, void *)> ("message", static_cast <void (websocket_t::*)(const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &, void *)> (&websocket_t::message), this, _1, _2, _3, _4, _5);
	#endif
}
/**
 * @brief Конструктор с контекстом безопасности TLS
 *
 * @param cts идентификатор шаблона контекста безопасности TLS
 *
 */
awh::server::Websocket::Websocket(const tls::coder::id_t cts) noexcept :
 server_t(cts),
 _multi(false), _pingTimer(false),
 _permessage(false), _clientFirst(true), 
 _waitPong(AWH_PING_INTERVAL * 2),
 _pingInterval(AWH_PING_INTERVAL), _maxMessage(0),
 _version(proto::http::version_t::HTTP1_1),
 _hash(proto::http::auth_t::hash_t::NONE),
 _mode(proto::http::auth_t::mode_t::SIMPLE),
 _scheme(proto::http::auth_t::type_t::NONE),
 _realm{""} {
	/**
	 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Подписываемся на приём сообщений SCTP вместе с метаданными потока
		this->_unit->server.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &, void *)> ("message", static_cast <void (websocket_t::*)(const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &, void *)> (&websocket_t::message), this, _1, _2, _3, _4, _5);
	#endif
}
/**
 * @brief Деструктор класса Пространство имён протоколов
 *
 */
awh::server::Websocket::~Websocket() noexcept {
	// Останавливаем таймер пингов
	this->_timer.clear();
}

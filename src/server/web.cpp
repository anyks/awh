/**
 * @file web.cpp
 * @date 2026-12-17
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
 * @brief Реализация серверного фасада WEB (HTTP) — класс Web, принимающий соединения
 *        HTTP/1.1, HTTP/2 и HTTP/3 поверх TCP, TLS, QUIC и SCTP, поддерживающий сжатие,
 *        пинги, произвольные источники тела и несколько слушателей
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/log.hpp"
#include "../../include/sys/fmk.hpp"
#include "../../include/cryptography/tls/coder.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "web/internal/front.hpp"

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
awh::server::Web::Listener::Listener() noexcept :
 type(event::type_t::NONE), protocol(event::protocol_t::NONE) {}

/**
 * @brief Метод обработки открытия соединения QUIC
 *
 * @param cid идентификатор события соединения
 *
 */
void awh::server::Web::opened(const event::id_t cid) noexcept {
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
void awh::server::Web::writable(const event::id_t cid, const uint64_t sid) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем протокольный фронт соединения по идентификатору
		auto entry = this->_fronts.find(cid);
		// Если фронт найден — досылаем очередь потока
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
void awh::server::Web::accept(const event::id_t eid, const event::id_t cid) noexcept {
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
			// Если транспорт SCTP — выбираем транспорт HTTP/2, HTTP/3 либо HTTP/1.1
			if(protocol == event::protocol_t::SCTP){
				// Тип сокета соединения задаёт способ кадрирования
				const event::type_t type = this->_unit->server.type(cid);
				// Если включён прямой протокол — передаём соединение внешнему обработчику
				if(this->directProtocol(cid, type, protocol))
					// Завершаем обработку принятого соединения
					return;
				// Если выбран транспорт HTTP/2 — потоковый сокет SCTP несёт мультиплексированные потоки
				if((this->_version == proto::http::version_t::HTTP2) && (type == event::type_t::STREAM))
					// Создаём протокольный фронт соединения HTTP/2 поверх SCTP
					this->_fronts.emplace(cid, make_unique <http2_t> (* this, cid));
				// Если выбран транспорт HTTP/3 — сокет SEQPACKET несёт потоки HTTP/3
				else if((this->_version == proto::http::version_t::HTTP3) && (type == event::type_t::SEQPACKET))
					// Создаём протокольный фронт соединения HTTP/3 поверх SCTP
					this->_fronts.emplace(cid, make_unique <http3_t> (* this, cid));
				// Иначе создаём протокольный фронт соединения HTTP/1.1
				else
					// Создаём протокольный фронт соединения HTTP/1.1
					this->_fronts.emplace(cid, make_unique <http1_t> (* this, cid));
			// Если транспорт HTTP/2 — соединение несёт мультиплексированные потоки
			} else if(this->_version == proto::http::version_t::HTTP2)
				// Создаём протокольный фронт соединения HTTP/2
				this->_fronts.emplace(cid, make_unique <http2_t> (* this, cid));
			// Иначе создаём протокольный фронт HTTP/1.1
			else
				// Создаём протокольный фронт соединения HTTP/1.1
				this->_fronts.emplace(cid, make_unique <http1_t> (* this, cid));
		// Если идентификатор события соответствует слушателю сервера
		} else if(eid == this->_id.eid) {
			// Устанавливаем опции события соединения
			this->_unit->server.setOptions(cid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::REUSE_PORT | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY);
			// Если транспорт SCTP — проверяем прямой протокол до мультипротокольного выбора
			if((this->_unit->server.protocol(cid) == event::protocol_t::SCTP) && this->directProtocol(cid, this->_unit->server.type(cid), event::protocol_t::SCTP))
				// Завершаем обработку принятого соединения
				return;
			// Если транспорт SCTP SEQPACKET несёт HTTP/3 — фронт создаётся сразу, без выбора по преамбуле
			if((this->_version == proto::http::version_t::HTTP3) && (this->_unit->server.protocol(cid) == event::protocol_t::SCTP) && (this->_unit->server.type(cid) == event::type_t::SEQPACKET)){
				// Создаём протокольный фронт соединения HTTP/3 поверх SCTP
				this->_fronts.emplace(cid, make_unique <http3_t> (* this, cid));
				// Завершаем обработку принятого соединения
				return;
			}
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
			// Если транспорт SCTP — выбираем транспорт HTTP/2, HTTP/3 либо HTTP/1.1
			if(protocol == event::protocol_t::SCTP){
				// Тип сокета соединения задаёт способ кадрирования
				const event::type_t type = this->_unit->server.type(cid);
				// Если выбран транспорт HTTP/2 — потоковый сокет SCTP несёт мультиплексированные потоки
				if((this->_version == proto::http::version_t::HTTP2) && (type == event::type_t::STREAM))
					// Создаём протокольный фронт соединения HTTP/2 поверх SCTP
					this->_fronts.emplace(cid, make_unique <http2_t> (* this, cid));
				// Если выбран транспорт HTTP/3 — сокет SEQPACKET несёт потоки HTTP/3
				else if((this->_version == proto::http::version_t::HTTP3) && (type == event::type_t::SEQPACKET))
					// Создаём протокольный фронт соединения HTTP/3 поверх SCTP
					this->_fronts.emplace(cid, make_unique <http3_t> (* this, cid));
				// Иначе создаём протокольный фронт соединения HTTP/1.1
				else
					// Создаём протокольный фронт соединения HTTP/1.1
					this->_fronts.emplace(cid, make_unique <http1_t> (* this, cid));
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
			// Иначе создаём протокольный фронт соединения HTTP/1.1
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
void awh::server::Web::front(const event::id_t cid, const proto::http::version_t version) noexcept {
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
bool awh::server::Web::sniff(const event::id_t eid, const uint8_t * buffer, const size_t size) noexcept {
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
		// Иначе фронт не создан - сообщаем об ошибке
		else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Protocol front is not found for connection %u after preface detection", __PRETTY_FUNCTION__, {eid, buffer, size}, log::flag_t::WARNING, static_cast <uint32_t> (eid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем предупреждение в лог
				log::print("Protocol front is not found for connection %u after preface detection", log::flag_t::WARNING, static_cast <uint32_t> (eid));
			#endif
		}
		// Очищаем накопление преамбулы выбранного соединения
		this->_preface.erase(eid);
	}
	// Выводим результат выбора фронта
	return result;
}
/**
 * @brief Метод обработки изменения состояния TLS
 *
 * @param id    идентификатор TLS
 * @param eid   идентификатор события слушателя
 * @param state состояние TLS
 *
 */
void awh::server::Web::stateTLS(const tls::coder::id_t id, const event::id_t eid, const tls::coder::state_t state) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если рукопожатие TLS завершилось ошибкой - сообщаем об ошибке
		if((state == tls::coder::state_t::FAILED) || (state == tls::coder::state_t::HANDSHAKE_FAILED)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("TLS state of HTTP server connection failed (state %u, context %llu, event %u)", __PRETTY_FUNCTION__, {id, eid, static_cast <uint16_t> (state)}, log::flag_t::WARNING, static_cast <uint8_t> (state), static_cast <unsigned long long> (id), static_cast <uint32_t> (eid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("TLS state of HTTP server connection failed (state %u, context %llu, event %u)", log::flag_t::WARNING, static_cast <uint8_t> (state), static_cast <unsigned long long> (id), static_cast <uint32_t> (eid));
			#endif
		}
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
 * @param id     идентификатор TLS
 * @param eid    идентификатор события слушателя
 * @param event  тип события TLS
 * @param buffer буфер данных события TLS
 * @param size   размер данных события TLS
 * @param ctx    промежуточный контекст для передачи в функцию обратного вызова
 *
 */
void awh::server::Web::processTLS(const tls::coder::id_t id, const event::id_t eid, const tls::coder::event_t event, const uint8_t * buffer, const size_t size, void * ctx) noexcept {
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
void awh::server::Web::closed(const event::id_t cid, const proto::quic::error_t error) noexcept {
	// Если соединение закрыто с ошибкой - сообщаем об ошибке
	if(error != proto::quic::error_t::NO_ERROR){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("HTTP server connection %u closed with error %llu", __PRETTY_FUNCTION__, {cid, static_cast <uint16_t> (error)}, log::flag_t::WARNING, static_cast <uint32_t> (cid), static_cast <unsigned long long> (error));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем предупреждение в лог
			log::print("HTTP server connection %u closed with error %llu", log::flag_t::WARNING, static_cast <uint32_t> (cid), static_cast <unsigned long long> (error));
		#endif
	}
	// Уведомляем внешний обработчик о закрытии соединения
	this->upgradeClosed(cid);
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
void awh::server::Web::state(const event::id_t eid, const event::status_t status, [[maybe_unused]] void * ctx) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если соединение удалено
		if(status == event::status_t::DESTROYED){
			// Уведомляем внешний обработчик о закрытии соединения
			this->upgradeClosed(eid);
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
void awh::server::Web::read(const event::id_t eid, const uint8_t * buffer, const size_t size, [[maybe_unused]] void * ctx) noexcept {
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
		// Если соединение обслуживается прямым протоколом — передаём октеты ему
		else if(this->directRead(eid, buffer, size))
			// Данные прямого протокола обработаны
			return;
		// Если фронт ещё не выбран в мультипротокольном режиме — выбираем по преамбуле
		else if(this->_multi && (buffer != nullptr) && (size > 0))
			// Выбираем фронт по накопленным октетам преамбулы
			static_cast <void> (this->sniff(eid, buffer, size));
		// Иначе данные пришли для соединения без протокольного фронта - сообщаем об ошибке
		else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("HTTP data received for connection %u without protocol front (%llu bytes)", __PRETTY_FUNCTION__, {eid, buffer, size, ctx}, log::flag_t::WARNING, static_cast <uint32_t> (eid), static_cast <unsigned long long> (size));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем предупреждение в лог
				log::print("HTTP data received for connection %u without protocol front (%llu bytes)", log::flag_t::WARNING, static_cast <uint32_t> (eid), static_cast <unsigned long long> (size));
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
void awh::server::Web::available(const event::id_t eid, [[maybe_unused]] const event::status_t status, const size_t size, [[maybe_unused]] void * ctx) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем протокольный фронт соединения по идентификатору
		auto entry = this->_fronts.find(eid);
		// Если фронт найден — досылаем очередь отправки соединения
		if(entry != this->_fronts.end())
			// Досылаем накопленные октеты соединения
			entry->second->available(size);
		// Для соединения прямого протокола уведомляем внешний обработчик
		else this->upgradeWritable(eid, 0);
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
void awh::server::Web::stream(const event::id_t cid, const uint64_t sid, const string & data, const bool fin) noexcept {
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
		// Иначе поток пришёл для неизвестного соединения - сообщаем об ошибке
		else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("HTTP stream %llu data received for unknown connection %u", __PRETTY_FUNCTION__, {cid, sid, data, fin}, log::flag_t::WARNING, static_cast <unsigned long long> (sid), static_cast <uint32_t> (cid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем предупреждение в лог
				log::print("HTTP stream %llu data received for unknown connection %u", log::flag_t::WARNING, static_cast <unsigned long long> (sid), static_cast <uint32_t> (cid));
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
	void awh::server::Web::message(const event::id_t eid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t & info, [[maybe_unused]] void * ctx) noexcept {
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Ищем протокольный фронт соединения по идентификатору
			auto entry = this->_fronts.find(eid);
			// Если фронт найден и несёт HTTP/3 поверх SCTP
			if((entry != this->_fronts.end()) && (dynamic_cast <http3_t *> (entry->second.get()) != nullptr)){
				// Если пришёл маркер завершения потока HTTP/3
				if(info.ppid == static_cast <uint32_t> (net::sctp::ppid_t::WEBRTC_BIN))
					// Завершаем поток протокольному фронту
					entry->second->stream(static_cast <uint64_t> (info.num), "", true);
				// Иначе передаём данные сообщения потока
				else {
					// Собираем октеты принятого сообщения потока
					const string message = (((data != nullptr) && (size > 0)) ? string(reinterpret_cast <const char *> (data), size) : "");
					// Передаём сообщение потока протокольному фронту
					entry->second->stream(static_cast <uint64_t> (info.num), message, (size == 0));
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
 * @brief Метод обработки прямых данных соединения
 *
 * @param cid    идентификатор события соединения
 * @param buffer буфер данных
 * @param size   размер буфера данных
 * @return       признак обработки данных
 *
 */
bool awh::server::Web::directRead([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const uint8_t * buffer, [[maybe_unused]] const size_t size) noexcept {
	// По умолчанию прямые данные не обрабатываются
	return false;
}
/**
 * @brief Метод проверки прямого протокола соединения
 *
 * @param cid      идентификатор события соединения
 * @param type     тип сокета соединения
 * @param protocol протокол транспорта соединения
 * @return         признак перехвата соединения
 *
 */
bool awh::server::Web::directProtocol([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const event::type_t type, [[maybe_unused]] const event::protocol_t protocol) noexcept {
	// По умолчанию прямое соединение не перехватывается
	return false;
}
/**
 * @brief Метод обработки закрытия соединения с переключёнными потоками
 *
 * @param cid идентификатор события соединения
 *
 */
void awh::server::Web::upgradeClosed([[maybe_unused]] const event::id_t cid) noexcept {}
/**
 * @brief Метод обработки готовности переключённого потока к записи
 *
 * @param cid идентификатор события соединения
 * @param sid идентификатор потока
 *
 */
void awh::server::Web::upgradeWritable([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const uint64_t sid) noexcept {}
/**
 * @brief Метод обработки данных переключённого потока
 *
 * @param cid  идентификатор события соединения
 * @param sid  идентификатор потока
 * @param data буфер данных
 * @param size размер буфера данных
 * @param fin  признак завершения потока
 *
 */
void awh::server::Web::upgradeData([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const uint64_t sid, [[maybe_unused]] const uint8_t * data, [[maybe_unused]] const size_t size, [[maybe_unused]] const bool fin) noexcept {}
/**
 * @brief Метод отправки заголовков ответа переключения протокола
 *
 * @param cid     идентификатор события соединения
 * @param sid     идентификатор потока
 * @param headers заголовки ответа
 * @return        результат отправки
 *
 */
bool awh::server::Web::upgradeHeaders(const event::id_t cid, const uint64_t sid, const proto::http::headers_t & headers) noexcept {
	// Ищем протокольный фронт соединения
	auto entry = this->_fronts.find(cid);
	// Если фронт найден, отправляем заголовки ответа
	if(entry != this->_fronts.end())
		// Отправляем заголовки ответа переключения протокола
		return entry->second->sendUpgradeHeaders(sid, headers);
	// Фронт соединения не найден
	return false;
}
/**
 * @brief Метод обработки запроса переключения протокола
 *
 * @param cid     идентификатор события соединения
 * @param sid     идентификатор потока
 * @param request разобранный запрос клиента
 * @param headers заголовки запроса клиента
 * @return        признак перехвата запроса
 *
 */
bool awh::server::Web::upgradeRequest([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const uint64_t sid, [[maybe_unused]] const proto::http::request_t & request, [[maybe_unused]] const proto::http::headers_t & headers) noexcept {
	// По умолчанию переключение протокола не выполняется
	return false;
}
/**
 * @brief Метод остановки работы сервера
 *
 */
void awh::server::Web::stop() noexcept {
	// Останавливаем работу базового сервера
	server_t::stop();
}
/**
 * @brief Метод запуска работы сервера
 *
 */
void awh::server::Web::start() noexcept {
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
bool awh::server::Web::listen(const uint16_t max) noexcept {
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
	const bool result = server_t::listen(max);
	// Если прослушивание не запущено - сообщаем об ошибке
	if(!result){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to start listening for HTTP connections", __PRETTY_FUNCTION__, {max}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to start listening for HTTP connections", log::flag_t::WARNING);
		#endif
	}
	// Выводим результат запуска прослушивания
	return result;
}
/**
 * @brief Метод установки названия сервера для Digest-авторизации
 *
 * @param realm название сервера
 *
 */
void awh::server::Web::realm(string_view realm) noexcept {
	// Запоминаем название сервера для Digest-авторизации
	this->_realm = string(realm);
}
/**
 * @brief Метод установки мультипротокольного режима работы
 *
 * @param enabled признак мультипротокольного режима
 *
 */
void awh::server::Web::multi(const bool enabled) noexcept {
	// Запоминаем признак мультипротокольного режима
	this->_multi = enabled;
}
/**
 * @brief Метод установки режима HTTP-авторизации
 *
 * @param mode режим HTTP-авторизации
 *
 */
void awh::server::Web::mode(const proto::http::auth_t::mode_t mode) noexcept {
	// Запоминаем режим HTTP-авторизации
	this->_mode = mode;
}
/**
 * @brief Метод установки версии протокола HTTP
 *
 * @param version версия протокола HTTP
 *
 */
void awh::server::Web::version(const proto::http::version_t version) noexcept {
	// Запоминаем версию протокола HTTP
	this->_version = version;
}
/**
 * @brief Метод установки функций обратного вызова
 *
 * @param callback функции обратного вызова
 *
 */
void awh::server::Web::callback(const callback_t & callback) noexcept {
	// Запоминаем функции обратного вызова потребителя
	this->_callback = callback;
}
/**
 * @brief Метод установки схемы HTTP-авторизации
 *
 * @param type схема авторизации (NONE отключает проверку)
 * @param hash алгоритм хэширования для DIGEST и HMAC
 *
 */
void awh::server::Web::scheme(const proto::http::auth_t::type_t type, const proto::http::auth_t::hash_t hash) noexcept {
	// Запоминаем алгоритм хэширования HTTP-авторизации
	this->_hash = hash;
	// Запоминаем схему HTTP-авторизации
	this->_scheme = type;
}
/**
 * @brief Метод установки списка встроенных кодеков компрессии
 *
 * @param compressors список методов компрессии
 *
 */
void awh::server::Web::compressors(const vector <compressor::method_t> & compressors) noexcept {
	// Запоминаем список встроенных кодеков компрессии
	this->_compressors = compressors;
}
/**
 * @brief Метод установки произвольного кодека компрессии и декомпрессии
 *
 * @param encoding   имя кодирования (content-coding)
 * @param compress   функция компрессии
 * @param decompress функция декомпрессии
 *
 */
void awh::server::Web::codec(const string_view encoding, compress_callback_t compress, decompress_callback_t decompress) noexcept {
	// Запоминаем произвольный кодек по имени кодирования
	this->_codecs[string(encoding)] = make_pair(::move(compress), ::move(decompress));
}
/**
 * @brief Метод установки функции проверки токена доступа BEARER
 *
 * @param callback функция проверки токена доступа
 *
 */
void awh::server::Web::callbackCheckToken(function <bool (const string &)> callback) noexcept {
	// Запоминаем функцию проверки токена доступа BEARER
	this->_callbacks.checkToken = callback;
}
/**
 * @brief Метод установки функции извлечения секретного ключа HMAC
 *
 * @param callback функция извлечения секретного ключа HMAC
 *
 */
void awh::server::Web::callbackExtractKey(function <string (const string &)> callback) noexcept {
	// Запоминаем функцию извлечения секретного ключа HMAC
	this->_callbacks.extractKey = callback;
}
/**
 * @brief Метод установки функции извлечения пароля DIGEST по логину
 *
 * @param callback функция извлечения пароля по логину
 *
 */
void awh::server::Web::callbackExtractPass(function <string (const string &)> callback) noexcept {
	// Запоминаем функцию извлечения пароля DIGEST
	this->_callbacks.extractPass = callback;
}
/**
 * @brief Метод установки функции проверки пары логин/пароль BASIC
 *
 * @param callback функция проверки пары логин/пароль
 *
 */
void awh::server::Web::callbackCheckUser(function <bool (const string &, const string &)> callback) noexcept {
	// Запоминаем функцию проверки пары логин/пароль BASIC
	this->_callbacks.checkUser = callback;
}
/**
 * @brief Метод добавления дополнительного слушателя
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
awh::event::id_t awh::server::Web::addListener(const event::family_t family, const event::type_t type, const event::protocol_t protocol, string_view host, const uint16_t port, const uint16_t max) noexcept {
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
			// Запускаем прослушивание и работу события слушателя
			if(this->_unit->quic.listen(eid, max))
				// Запускаем работу события слушателя
				this->_unit->quic.launch(eid);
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
			// Запускаем прослушивание и работу события слушателя
			if(this->_unit->server.listen(eid, max))
				// Запускаем работу события слушателя
				this->_unit->server.launch(eid);
		}
	// Иначе событие слушателя не создано - сообщаем об ошибке
	} else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to create HTTP listener event for %.*s:%u", __PRETTY_FUNCTION__, {
				static_cast <uint16_t> (family),
				static_cast <uint16_t> (type),
				static_cast <uint16_t> (protocol),
				host, port, max
			}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to create HTTP listener event for %.*s:%u", log::flag_t::WARNING);
		#endif
	}
	// Возвращаем идентификатор события слушателя
	return eid;
}
/**
 * @brief Метод отправки PING
 *
 * @param cid   идентификатор события соединения
 * @param token токен проверки
 * @return      признак постановки PING в отправку
 *
 */
bool awh::server::Web::ping(const event::id_t cid, const uint64_t token) noexcept {
	// Ищем протокольный фронт соединения
	auto entry = this->_fronts.find(cid);
	// Если соединение не найдено
	if(entry == this->_fronts.end()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot send PING: HTTP connection %u is not found", __PRETTY_FUNCTION__, {cid, token}, log::flag_t::WARNING, static_cast <uint32_t> (cid));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot send PING: HTTP connection %u is not found", log::flag_t::WARNING, static_cast <uint32_t> (cid));
		#endif
		// Выводим отказ отправки PING
		return false;
	}
	// Отправляем PING соединению
	return entry->second->ping(token);
}
/**
 * @brief Метод отправки ответа фиксированным буфером
 *
 * @param cid     идентификатор события соединения
 * @param sid     идентификатор потока
 * @param headers заголовки ответа
 * @param buffer  буфер тела ответа
 * @param size    размер тела ответа
 * @return        результат отправки
 *
 */
bool awh::server::Web::send(const event::id_t cid, const uint64_t sid, const proto::http::headers_t & headers, const void * buffer, const size_t size) noexcept {
	// Ищем протокольный фронт соединения
	auto entry = this->_fronts.find(cid);
	// Если соединение не найдено
	if(entry == this->_fronts.end()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot send response: HTTP connection %u is not found", __PRETTY_FUNCTION__, {cid, sid, buffer, size}, log::flag_t::WARNING, static_cast <uint32_t> (cid));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot send response: HTTP connection %u is not found", log::flag_t::WARNING, static_cast <uint32_t> (cid));
		#endif
		// Выводим отказ отправки
		return false;
	}
	// Отправляем ответ фиксированным буфером
	return entry->second->send(sid, headers, buffer, size);
}
/**
 * @brief Метод отправки ответа фиксированным буфером по коду и сообщению
 *
 * @param cid     идентификатор события соединения
 * @param sid     идентификатор потока
 * @param code    код состояния ответа
 * @param message сообщение состояния ответа
 * @param headers заголовки ответа
 * @param buffer  буфер тела ответа
 * @param size    размер тела ответа
 * @return        результат отправки
 *
 */
bool awh::server::Web::send(const event::id_t cid, const uint64_t sid, const uint16_t code, const string & message, const proto::http::headers_t & headers, const void * buffer, const size_t size) noexcept {
	// Ищем протокольный фронт соединения
	auto entry = this->_fronts.find(cid);
	// Если соединение не найдено
	if(entry == this->_fronts.end()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot send response: HTTP connection %u is not found", __PRETTY_FUNCTION__, {cid, sid, code, message, buffer, size}, log::flag_t::WARNING, static_cast <uint32_t> (cid));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot send response: HTTP connection %u is not found", log::flag_t::WARNING, static_cast <uint32_t> (cid));
		#endif
		// Выводим отказ отправки
		return false;
	}
	// Копия заголовков для привязки провайдера ответа
	proto::http::headers_t copy(headers);
	// Версия HTTP провайдера ответа
	const proto::http::version_t version = (
		(this->_version == proto::http::version_t::HTTP2) ?
		proto::http::version_t::HTTP2 :
		((this->_version == proto::http::version_t::HTTP3) ? proto::http::version_t::HTTP3 : proto::http::version_t::HTTP1_1)
	);
	// Устанавливаем провайдер ответа из кода и сообщения
	copy.provider(make_unique <proto::http::response_t> (version, code, message));
	// Отправляем ответ фиксированным буфером
	return entry->second->send(sid, copy, buffer, size);
}
/**
 * @brief Метод завершения поточной отправки ответа
 *
 * @param cid идентификатор события соединения
 * @param sid идентификатор потока
 * @return    результат завершения
 *
 */
bool awh::server::Web::sendEnd(const event::id_t cid, const uint64_t sid) noexcept {
	// Ищем протокольный фронт соединения
	auto entry = this->_fronts.find(cid);
	// Если соединение не найдено
	if(entry == this->_fronts.end()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot complete sending response: HTTP connection %u is not found", __PRETTY_FUNCTION__, {cid, sid}, log::flag_t::WARNING, static_cast <uint32_t> (cid));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot complete sending response: HTTP connection %u is not found", log::flag_t::WARNING, static_cast <uint32_t> (cid));
		#endif
		// Выводим отказ завершения
		return false;
	}
	// Завершаем поточную отправку ответа
	return entry->second->sendEnd(sid);
}
/**
 * @brief Метод назначения вытягивающего источника тела ответа
 *
 * @param cid    идентификатор события соединения
 * @param sid    идентификатор потока
 * @param source источник тела ответа
 * @return       результат назначения
 *
 */
bool awh::server::Web::dataSource(const event::id_t cid, const uint64_t sid, const body_source_t & source) noexcept {
	// Ищем протокольный фронт соединения
	auto entry = this->_fronts.find(cid);
	// Если соединение не найдено
	if(entry == this->_fronts.end()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot assign response body source: HTTP connection %u is not found", __PRETTY_FUNCTION__, {cid, sid}, log::flag_t::WARNING, static_cast <uint32_t> (cid));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot assign response body source: HTTP connection %u is not found", log::flag_t::WARNING, static_cast <uint32_t> (cid));
		#endif
		// Выводим отказ назначения
		return false;
	}
	// Назначаем вытягивающий источник тела ответа
	return entry->second->dataSource(sid, source);
}
/**
 * @brief Метод отправки трейлеров ответа
 *
 * @param cid      идентификатор события соединения
 * @param sid      идентификатор потока
 * @param trailers трейлеры ответа
 * @return         результат отправки
 *
 */
bool awh::server::Web::sendTrailers(const event::id_t cid, const uint64_t sid, const proto::http::headers_t & trailers) noexcept {
	// Ищем протокольный фронт соединения
	auto entry = this->_fronts.find(cid);
	// Если соединение не найдено
	if(entry == this->_fronts.end()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot send response trailers: HTTP connection %u is not found", __PRETTY_FUNCTION__, {cid, sid}, log::flag_t::WARNING, static_cast <uint32_t> (cid));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot send response trailers: HTTP connection %u is not found", log::flag_t::WARNING, static_cast <uint32_t> (cid));
		#endif
		// Выводим отказ отправки
		return false;
	}
	// Отправляем трейлеры ответа
	return entry->second->sendTrailers(sid, trailers);
}
/**
 * @brief Метод отправки части тела ответа
 *
 * @param cid       идентификатор события соединения
 * @param sid       идентификатор потока
 * @param buffer    буфер части тела
 * @param size      размер части тела
 * @param endStream признак завершения ответа
 * @return          результат отправки
 *
 */
bool awh::server::Web::sendData(const event::id_t cid, const uint64_t sid, const void * buffer, const size_t size, const bool endStream) noexcept {
	// Ищем протокольный фронт соединения
	auto entry = this->_fronts.find(cid);
	// Если соединение не найдено
	if(entry == this->_fronts.end()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot send response body: HTTP connection %u is not found", __PRETTY_FUNCTION__, {cid, sid, buffer, size, endStream}, log::flag_t::WARNING, static_cast <uint32_t> (cid));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot send response body: HTTP connection %u is not found", log::flag_t::WARNING, static_cast <uint32_t> (cid));
		#endif
		// Выводим отказ отправки
		return false;
	}
	// Отправляем часть тела ответа
	return entry->second->sendData(sid, buffer, size, endStream);
}
/**
 * @brief Метод начала поточной отправки ответа
 *
 * @param cid       идентификатор события соединения
 * @param sid       идентификатор потока
 * @param headers   заголовки ответа
 * @param endStream признак завершения ответа
 * @return          результат отправки
 *
 */
bool awh::server::Web::sendHeaders(const event::id_t cid, const uint64_t sid, const proto::http::headers_t & headers, const bool endStream) noexcept {
	// Ищем протокольный фронт соединения
	auto entry = this->_fronts.find(cid);
	// Если соединение не найдено
	if(entry == this->_fronts.end()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot send response headers: HTTP connection %u is not found", __PRETTY_FUNCTION__, {cid, sid, endStream}, log::flag_t::WARNING, static_cast <uint32_t> (cid));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot send response headers: HTTP connection %u is not found", log::flag_t::WARNING, static_cast <uint32_t> (cid));
		#endif
		// Выводим отказ отправки
		return false;
	}
	// Отправляем заголовки ответа
	return entry->second->sendHeaders(sid, headers, endStream);
}
/**
 * @brief Метод получения разобранного адреса запроса
 *
 * @param cid идентификатор события соединения
 * @param sid идентификатор потока
 * @return    разобранный адрес запроса
 *
 */
awh::uri_t awh::server::Web::requestURI(const event::id_t cid, const uint64_t sid) const noexcept {
	// Ищем протокольный фронт соединения
	auto entry = this->_fronts.find(cid);
	// Выводим разобранный адрес запроса либо пустой адрес
	return ((entry != this->_fronts.end()) ? entry->second->requestURI(sid) : uri_t());
}
/**
 * @brief Метод получения собранного тела запроса
 *
 * @param cid идентификатор события соединения
 * @param sid идентификатор потока
 * @return    тело запроса либо nullptr
 *
 */
const vector <uint8_t> * awh::server::Web::body(const event::id_t cid, const uint64_t sid) const noexcept {
	// Ищем протокольный фронт соединения
	auto entry = this->_fronts.find(cid);
	// Выводим тело запроса либо nullptr
	return ((entry != this->_fronts.end()) ? entry->second->body(sid) : nullptr);
}
/**
 * @brief Метод получения собранных заголовков запроса
 *
 * @param cid идентификатор события соединения
 * @param sid идентификатор потока
 * @return    заголовки запроса либо nullptr
 *
 */
const awh::proto::http::headers_t * awh::server::Web::headers(const event::id_t cid, const uint64_t sid) const noexcept {
	// Ищем протокольный фронт соединения
	auto entry = this->_fronts.find(cid);
	// Выводим заголовки запроса либо nullptr
	return ((entry != this->_fronts.end()) ? entry->second->headers(sid) : nullptr);
}
/**
 * @brief Метод получения собранных трейлеров запроса
 *
 * @param cid идентификатор события соединения
 * @param sid идентификатор потока
 * @return    трейлеры запроса либо nullptr
 *
 */
const awh::proto::http::headers_t * awh::server::Web::trailers(const event::id_t cid, const uint64_t sid) const noexcept {
	// Ищем протокольный фронт соединения
	auto entry = this->_fronts.find(cid);
	// Выводим трейлеры запроса либо nullptr
	return ((entry != this->_fronts.end()) ? entry->second->trailers(sid) : nullptr);
}
/**
 * @brief Метод получения провайдера запроса
 *
 * @param cid идентификатор события соединения
 * @param sid идентификатор потока
 * @return    провайдер запроса либо nullptr
 *
 */
const awh::proto::http::provider_t * awh::server::Web::request(const event::id_t cid, const uint64_t sid) const noexcept {
	// Ищем протокольный фронт соединения
	auto entry = this->_fronts.find(cid);
	// Выводим провайдер запроса либо nullptr
	return ((entry != this->_fronts.end()) ? entry->second->request(sid) : nullptr);
}
/**
 * @brief Метод закрытия соединения
 *
 * @param cid    идентификатор события соединения
 * @param code   код закрытия
 * @param reason причина закрытия
 *
 */
void awh::server::Web::close(const event::id_t cid, const uint64_t code, string_view reason) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем протокольный фронт соединения по идентификатору
		auto entry = this->_fronts.find(cid);
		// Если фронт найден — закрываем соединение фронта
		if(entry != this->_fronts.end())
			// Закрываем соединение протокольного фронта
			entry->second->close(code, reason);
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
 * @brief Метод закрытия потока HTTP/2 и HTTP/3
 *
 * @param cid    идентификатор события соединения
 * @param sid    идентификатор потока
 * @param code   код закрытия
 * @param reason причина закрытия
 *
 */
void awh::server::Web::close(const event::id_t cid, [[maybe_unused]] const uint64_t sid, const uint64_t code, string_view reason) noexcept {
	// Закрываем соединение целиком средствами базового фасада
	this->close(cid, code, reason);
}
/**
 * @brief Конструктор класса сервера для работы с WEB (HTTP)
 *
 */
awh::server::Web::Web() noexcept :
 _multi(false),
 _version(proto::http::version_t::HTTP1_1),
 _auth(proto::http::auth_t::owner_t::SERVER),
 _hash(proto::http::auth_t::hash_t::NONE),
 _mode(proto::http::auth_t::mode_t::SIMPLE),
 _scheme(proto::http::auth_t::type_t::NONE),
 _authHash(proto::http::auth_t::hash_t::NONE),
 _realm{""} {
	// Подписываемся на события PING соединения QUIC
	this->_unit->quic.on <void (const event::id_t, const uint64_t, const bool)> ("ping", [this](const event::id_t oid, const uint64_t token, const bool acked) noexcept {
		// Имя события проверки доступности
		const char * event = (acked ? "pong" : "ping");
		// Если функция обратного вызова установлена
		if(this->_callback.is(event))
			// Уведомляем потребителя о фрейме PING или PONG
			this->_callback.call <void (const event::id_t, const uint64_t)> (event, oid, token);
	}, _1, _2, _3);
	/**
	 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Подписываемся на приём сообщений SCTP вместе с метаданными потока
		this->_unit->server.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &, void *)> ("message", static_cast <void (web_t::*)(const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &, void *)> (&web_t::message), this, _1, _2, _3, _4, _5);
	#endif
}
/**
 * @brief Конструктор с контекстом безопасности TLS
 *
 * @param cts идентификатор шаблона контекста безопасности TLS
 *
 */
awh::server::Web::Web(const tls::coder::id_t cts) noexcept :
 server_t(cts), _multi(false),
 _version(proto::http::version_t::HTTP1_1),
 _auth(proto::http::auth_t::owner_t::SERVER),
 _hash(proto::http::auth_t::hash_t::NONE),
 _mode(proto::http::auth_t::mode_t::SIMPLE),
 _scheme(proto::http::auth_t::type_t::NONE),
 _authHash(proto::http::auth_t::hash_t::NONE),
 _realm{""} {
	// Подписываемся на события PING соединения QUIC
	this->_unit->quic.on <void (const event::id_t, const uint64_t, const bool)> ("ping", [this](const event::id_t oid, const uint64_t token, const bool acked) noexcept {
		// Имя события проверки доступности
		const char * event = (acked ? "pong" : "ping");
		// Если функция обратного вызова установлена
		if(this->_callback.is(event))
			// Уведомляем потребителя о фрейме PING или PONG
			this->_callback.call <void (const event::id_t, const uint64_t)> (event, oid, token);
	}, _1, _2, _3);
	/**
	 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Подписываемся на приём сообщений SCTP вместе с метаданными потока
		this->_unit->server.on <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &, void *)> ("message", static_cast <void (web_t::*)(const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &, void *)> (&web_t::message), this, _1, _2, _3, _4, _5);
	#endif
}
/**
 * @brief Деструктор класса сервера для работы с WEB (HTTP)
 *
 */
awh::server::Web::~Web() noexcept = default;

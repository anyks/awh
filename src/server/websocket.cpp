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
#include <sys/log.hpp>

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "websocket/internal/front.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Конструктор
 *
 */
awh::server::Websocket::Peer::Peer() noexcept :
 wirefin(false), upgraded(false) {}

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
		// Если идентификатор события соответствует слушателю сервера
		if(eid == this->_id.eid){
			// Устанавливаем опции события соединения
			this->_unit->server.setOptions(cid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::REUSE_PORT | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY);
			// Если транспорт HTTP/3 — фронт создаётся по открытию соединения QUIC
			if(this->_version == proto::http::version_t::HTTP3)
				// Завершаем обработку до открытия соединения QUIC
				return;
			// Если транспорт HTTP/2 — соединение несёт мультиплексированные потоки
			if(this->_version == proto::http::version_t::HTTP2)
				// Создаём протокольный фронт соединения HTTP/2
				this->_fronts.emplace(cid, make_unique <http2_t> (* this, cid));
			// Если транспорт HTTP/1.1 поверх TCP либо SCTP
			else {
				// Определяем протокол транспорта принятого соединения
				const event::protocol_t protocol = this->_unit->server.protocol(cid);
				// Если транспорт SCTP — кадры WebSocket идут напрямую без рукопожатия HTTP
				if(protocol == event::protocol_t::SCTP){
					// Тип сокета соединения задаёт способ кадрирования
					const event::type_t type = this->_unit->server.type(cid);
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
 * @brief Метод обработки закрытия соединения QUIC
 *
 * @param cid   идентификатор события соединения
 * @param error код ошибки закрытия
 *
 */
void awh::server::Websocket::closed(const event::id_t cid, [[maybe_unused]] const awh::proto::quic::error_t error) noexcept {
	// Удаляем протокольный фронт соединения из списка активных
	this->_fronts.erase(cid);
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
		if(status == event::status_t::DESTROYED)
			// Удаляем протокольный фронт соединения из списка активных
			this->_fronts.erase(eid);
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
		// Ищем протокольный фронт соединения по идентификатору
		auto entry = this->_fronts.find(eid);
		// Если фронт найден
		if(entry != this->_fronts.end())
			// Передаём входящие октеты протокольному фронту
			entry->second->read(buffer, size);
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
bool awh::server::Websocket::send(const event::id_t cid, const void * buffer, const size_t size, const bool text) noexcept {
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
 * @brief Конструктор
 *
 */
awh::server::Websocket::Websocket() noexcept :
 _version(proto::http::version_t::HTTP1_1) {}
/**
 * @brief Конструктор с контекстом безопасности TLS
 *
 * @param cts идентификатор шаблона контекста безопасности TLS
 *
 */
awh::server::Websocket::Websocket(const tls::coder::id_t cts) noexcept :
 server_t(cts), _version(proto::http::version_t::HTTP1_1) {}
/**
 * @brief Деструктор
 *
 */
awh::server::Websocket::~Websocket() noexcept = default;

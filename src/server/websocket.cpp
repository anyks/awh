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
 * @brief Реализация серверного фасада протокола WebSocket поверх HTTP/1.1 — принятие соединений,
 *        переключение протокола Upgrade, обмен кадрами RFC 6455 и диспетчеризация сообщений
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <cstring>
#include <functional>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <sys/log.hpp>
#include <sys/fmk.hpp>
#include <server/websocket.hpp>

/**
 * Используем стандартное пространство имён
 */
using namespace std;
/**
 * Используем пространство имён заполнителей привязки
 */
using namespace std::placeholders;

/**
 * @brief Конструктор
 *
 */
awh::server::Websocket::Peer::Peer() noexcept :
 upgraded(false), parser(awh::proto::http::direct_t::REQUEST) {}

/**
 * @brief Метод выполнения переключения протокола на WebSocket
 *
 * @param cid  идентификатор события соединения
 * @param peer состояние соединения
 *
 */
void awh::server::Websocket::upgrade(const event::id_t cid, peer_t & peer) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Извлекаем ключ клиента из заголовков запроса
		peer.handshake.key = peer.fields.has("sec-websocket-key") ? peer.fields.at("sec-websocket-key") : "";
		// Извлекаем версию протокола из заголовков запроса
		peer.handshake.version = peer.fields.has("sec-websocket-version") ? static_cast <uint16_t> (std::stoi(peer.fields.at("sec-websocket-version"))) : 0;
		// Проверяем наличие заголовка переключения протокола
		const bool upgradeToken = peer.fields.has("upgrade") && fmk::compare(peer.fields.at("upgrade"), "websocket");
		// Проверяем запрос рукопожатия кодеком и признак переключения
		if(upgradeToken && peer.codec.validate(peer.handshake)){
			// Формируем параметры ответа сервера
			const proto::websocket_t::handshake_t answer = peer.codec.response(peer.handshake);
			// Собираем стартовую строку ответа переключения протокола
			string response = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + answer.accept + "\r\n";
			// Если подпротокол выбран
			if(!answer.protocol.empty())
				// Добавляем заголовок выбранного подпротокола
				response += "Sec-WebSocket-Protocol: " + answer.protocol + "\r\n";
			// Завершаем шапку ответа пустой строкой
			response += "\r\n";
			// Отправляем ответ переключения протокола соединению
			if(this->_unit->server.send(cid, reinterpret_cast <const uint8_t *> (response.data()), response.size()) == response.size()){
				// Ставим признак выполненного переключения протокола
				peer.upgraded = true;
				// Сбрасываем парсер HTTP для освобождения состояния запроса
				peer.parser.reset();
			}
		// Если запрос рукопожатия некорректный
		} else {
			// Собираем ответ отказа переключения протокола
			const string response = "HTTP/1.1 400 Bad Request\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
			// Отправляем ответ отказа соединению
			this->_unit->server.send(cid, reinterpret_cast <const uint8_t *> (response.data()), response.size());
			// Закрываем соединение с кодом нарушения протокола
			this->close(cid, static_cast <uint64_t> (proto::websocket_t::close_t::PROTOCOL_ERROR), "");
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
 * @brief Метод диспетчеризации разобранного кадра WebSocket
 *
 * @param cid  идентификатор события соединения
 * @param peer состояние соединения
 *
 */
void awh::server::Websocket::dispatch(const event::id_t cid, peer_t & peer) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * Определяем код операции разобранного кадра
		 */
		switch(static_cast <uint8_t> (peer.ctx.frame.opcode)){
			// Если кадр несёт текстовые данные
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::TEXT):
			// Если кадр несёт двоичные данные
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::BINARY): {
				// Сообщение отдаётся потребителю только по завершающему кадру
				if(peer.ctx.frame.fin && this->_callback.is("message"))
					// Передаём собранное сообщение потребителю
					this->_callback.call <void (const event::id_t, const uint8_t *, const size_t, const bool)> ("message", cid, peer.ctx.message.data(), peer.ctx.message.size(), peer.ctx.frame.opcode == proto::websocket_t::opcode_t::TEXT);
			} break;
			// Если кадр проверяет доступность
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::PING): {
				// Отвечаем кадром PONG с той же полезной нагрузкой
				this->sendFrame(cid, proto::websocket_t::opcode_t::PONG, peer.ctx.frame.payload, true);
				// Если функция обратного вызова установлена
				if(this->_callback.is("ping"))
					// Уведомляем потребителя о проверке доступности
					this->_callback.call <void (const event::id_t, const uint8_t *, const size_t)> ("ping", cid, peer.ctx.frame.payload.data(), peer.ctx.frame.payload.size());
			} break;
			// Если кадр отвечает на проверку доступности
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::PONG): {
				// Если функция обратного вызова установлена
				if(this->_callback.is("pong"))
					// Уведомляем потребителя об ответе на проверку
					this->_callback.call <void (const event::id_t, const uint8_t *, const size_t)> ("pong", cid, peer.ctx.frame.payload.data(), peer.ctx.frame.payload.size());
			} break;
			// Если кадр закрывает соединение
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::CLOSE): {
				// Если функция обратного вызова установлена
				if(this->_callback.is("close"))
					// Уведомляем потребителя о закрытии соединения
					this->_callback.call <void (const event::id_t, const uint16_t)> ("close", cid, static_cast <uint16_t> (peer.ctx.closeCode));
				// Закрываем соединение ответным кадром закрытия
				this->close(cid, static_cast <uint64_t> (peer.ctx.closeCode), "");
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
 * @brief Метод отправки кадра WebSocket соединению
 *
 * @param cid     идентификатор события соединения
 * @param opcode  код операции кадра
 * @param payload полезная нагрузка кадра
 * @param fin     признак завершающего кадра
 * @return        результат отправки кадра
 *
 */
bool awh::server::Websocket::sendFrame(const event::id_t cid, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения по идентификатору
		auto entry = this->_peers.find(cid);
		// Если соединение найдено и переключено на WebSocket
		if((entry != this->_peers.end()) && entry->second.upgraded){
			// Размер собранного кадра
			size_t size = 0;
			// Буфер собранного кадра
			uint8_t * data = nullptr;
			// Устанавливаем признак завершающего кадра
			entry->second.ctx.frame.fin = fin;
			// Устанавливаем код операции собираемого кадра
			entry->second.ctx.frame.opcode = opcode;
			// Передаём полезную нагрузку кадра
			entry->second.ctx.frame.payload = payload;
			// Собираем немаскированный кадр сервера
			if(entry->second.codec.buffer(&data, size, entry->second.ctx))
				// Отправляем кадр соединению и сверяем размер отправки
				result = (this->_unit->server.send(cid, data, size) == size);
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
			log::debug("%s", __PRETTY_FUNCTION__, {cid, static_cast <uint16_t> (opcode), payload.size(), fin}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Сообщаем о неудачной отправке кадра
		result = false;
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод обработки фазы разбора запроса переключения протокола
 *
 * @param cid   идентификатор события соединения
 * @param sid   идентификатор сообщения парсера
 * @param phase фаза разбора
 * @param part  часть сообщения
 * @return      результат обработки фазы
 *
 */
bool awh::server::Websocket::requestPhase(const event::id_t cid, const uint32_t sid, const awh::proto::http::parser_t::phase_t phase, const awh::proto::http::parser_t::part_t part) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения по идентификатору
		auto entry = this->_peers.find(cid);
		// Переключение протокола выполняется в read по завершении разбора запроса
		result = (entry != this->_peers.end());
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {cid, sid, static_cast <uint16_t> (phase), static_cast <uint16_t> (part)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Сообщаем о неудачной обработке фазы
		result = false;
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод обработки заголовка запроса переключения протокола
 *
 * @param cid   идентификатор события соединения
 * @param sid   идентификатор сообщения парсера
 * @param name  имя заголовка
 * @param value значение заголовка
 * @param part  часть сообщения
 * @return      результат обработки заголовка
 *
 */
bool awh::server::Websocket::requestHeader(const event::id_t cid, const uint32_t sid, const string_view name, const string_view value, const awh::proto::http::parser_t::part_t part) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения по идентификатору
		auto entry = this->_peers.find(cid);
		// Если соединение найдено и заголовок относится к шапке запроса
		if((result = (entry != this->_peers.end()) && (part == awh::proto::http::parser_t::part_t::HEADERS)))
			// Запоминаем заголовок запроса переключения протокола
			entry->second.fields.emplace(string(name), string(value), awh::proto::http::headers_t::mode_t::APPEND);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {cid, sid, name, value, static_cast <uint16_t> (part)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Сообщаем о неудачной обработке заголовка
		result = false;
	}
	// Выводим результат
	return result;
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
			// Добавляем соединение в список активных
			auto ret = this->_peers.emplace(cid, peer_t{});
			// Если соединение добавлено успешно
			if(ret.second){
				// Устанавливаем опции события соединения
				this->_unit->server.setOptions(cid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::REUSE_PORT | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY);
				// Устанавливаем режим строгого кадрирования переключения протокола
				ret.first->second.parser.proto(awh::proto::http::proto_t::WEBSOCKET1);
				// Устанавливаем кодеку объект криптографии фасада
				ret.first->second.codec.crypto(&this->_crypto);
				// Передаём кодеку поддерживаемые подпротоколы
				ret.first->second.codec.subprotocols(this->_subprotocols);
				// Устанавливаем потоковое кадрирование транспорта TCP
				ret.first->second.ctx.framing = proto::websocket_t::framing_t::STREAM;
				// Подписываем парсер на обработку фаз разбора запроса
				ret.first->second.parser.on(awh::proto::http::parser_http_t::phase_callback_t(std::bind(&server::websocket_t::requestPhase, this, cid, _1, _2, _3)));
				// Подписываем парсер на обработку заголовков запроса
				ret.first->second.parser.on(awh::proto::http::parser_http_t::header_callback_t(std::bind(&server::websocket_t::requestHeader, this, cid, _1, _2, _3, _4)));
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
 * @brief Метод обработки изменения состояния соединения
 *
 * @param eid    идентификатор события соединения
 * @param status статус состояния
 * @param ctx    контекст события
 *
 */
void awh::server::Websocket::state(const event::id_t eid, const event::status_t status, void * ctx) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если соединение удалено
		if((status == event::status_t::DESTROYED))
			// Удаляем состояние соединения из списка активных
			this->_peers.erase(eid);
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
void awh::server::Websocket::read(const event::id_t eid, const uint8_t * buffer, const size_t size, void * ctx) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения по идентификатору
		auto entry = this->_peers.find(eid);
		// Если соединение найдено и данные переданы
		if((entry != this->_peers.end()) && (buffer != nullptr) && (size > 0)){
			// Размер разбираемых октетов
			size_t left = size;
			// Указатель на разбираемые октеты
			const uint8_t * data = buffer;
			// Если протокол ещё не переключён
			if(!entry->second.upgraded){
				// Кормим парсер HTTP запросом переключения протокола
				const size_t consumed = entry->second.parser.parse(buffer, size);
				// Если запрос переключения протокола разобран целиком
				if(entry->second.parser.status() == awh::proto::http::parser_t::status_t::COMPLETE){
					// Переключаем протокол соединения на WebSocket
					this->upgrade(eid, entry->second);
					// Если переключение выполнено и за запросом остались октеты кадров
					if(entry->second.upgraded && (consumed < size)){
						// Уменьшаем остаток на размер запроса
						left = (size - consumed);
						// Переводим разбор на остаток за запросом
						data = (buffer + consumed);
					// Если переключение не выполнено
					} else
						// Завершаем обработку до получения остальных байтов запроса
						return;
				// Если запрос разобран не полностью
				} else
					// Завершаем обработку до получения остальных байтов запроса
					return;
			}
			/**
			 * Разбираем кадры WebSocket из потока
			 */
			while(left > 0){
				// Сбрасываем размер поглощённых октетов
				entry->second.ctx.consumed = 0;
				// Разбираем очередной кадр кодеком сервера
				if(!entry->second.codec.parse(data, left, entry->second.ctx))
					// Прерываем разбор за некорректным кадром
					break;
				// Если кадр неполный
				if(entry->second.ctx.state == proto::websocket_t::state_t::INCOMPLETE)
					// Прерываем разбор до получения остальных октетов
					break;
				// Размер поглощённых кадром октетов
				const size_t used = entry->second.ctx.consumed;
				// Если кадр не поглотил октетов
				if(used == 0)
					// Прерываем разбор во избежание вечного цикла
					break;
				// Диспетчеризуем разобранный кадр
				this->dispatch(eid, entry->second);
				// Смещаем указатель за разобранный кадр
				data += used;
				// Уменьшаем остаток на размер кадра
				left -= used;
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
		// Ищем состояние соединения по идентификатору
		auto entry = this->_peers.find(cid);
		// Если соединение найдено и переключено на WebSocket
		if((entry != this->_peers.end()) && entry->second.upgraded){
			// Формируем полезную нагрузку кадра закрытия
			vector <uint8_t> payload;
			// Добавляем старший октет кода закрытия
			payload.push_back(static_cast <uint8_t> ((code >> 8) & 0xFF));
			// Добавляем младший октет кода закрытия
			payload.push_back(static_cast <uint8_t> (code & 0xFF));
			// Добавляем текст причины закрытия
			payload.insert(payload.end(), reason.begin(), reason.end());
			// Отправляем кадр закрытия соединению
			this->sendFrame(cid, proto::websocket_t::opcode_t::CLOSE, payload, true);
		}
		// Закрываем соединение средствами базового фасада
		this->server_t::close(cid, code, reason);
		// Удаляем состояние соединения из списка активных
		this->_peers.erase(cid);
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
		// Формируем полезную нагрузку сообщения
		const vector <uint8_t> payload(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
		// Выбираем код операции по виду сообщения
		const proto::websocket_t::opcode_t opcode = text ? proto::websocket_t::opcode_t::TEXT : proto::websocket_t::opcode_t::BINARY;
		// Отправляем сообщение завершающим кадром
		result = this->sendFrame(cid, opcode, payload, true);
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
 * @brief Конструктор
 *
 */
awh::server::Websocket::Websocket() noexcept = default;
/**
 * @brief Деструктор
 *
 */
awh::server::Websocket::~Websocket() noexcept = default;

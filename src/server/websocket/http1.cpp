/**
 * @file http1.cpp
 * @date 2026-12-09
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
 * @brief Реализация протокольного фронта соединения HTTP/1.1 серверного фасада WebSocket
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/log.hpp"
#include "../../../include/sys/fmk.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "internal/front.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Метод выполнения переключения протокола на WebSocket
 *
 * @param peer состояние сессии
 * @return     результат переключения протокола
 *
 */
bool awh::server::Websocket::Http1::upgrade(peer_t & peer) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Проверяем наличие заголовка переключения протокола
		const bool upgradeToken = peer.fields.has("upgrade") && fmk::compare(peer.fields.at("upgrade"), "websocket");
		// Если запрос рукопожатия корректный
		if(upgradeToken && this->handshake(peer)){
			// Формируем параметры ответа сервера
			const proto::websocket_t::handshake_t answer = peer.codec.response(peer.handshake);
			// Собираем стартовую строку ответа переключения протокола
			string response = fmk::format("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n", answer.accept.c_str());
			// Если подпротокол выбран
			if(!answer.protocol.empty())
				// Добавляем заголовок выбранного подпротокола
				response.append(fmk::format("Sec-WebSocket-Protocol: %s\r\n", answer.protocol.c_str()));
			// Завершаем шапку ответа пустой строкой
			response.append("\r\n");
			// Отправляем ответ переключения протокола соединению
			if((result =  this->_server._unit->server.send(this->_eid, reinterpret_cast <const uint8_t *> (response.data()), response.size()) == response.size())){
				// Ставим признак выполненного переключения протокола
				peer.upgraded = true;
				// Сбрасываем парсер HTTP для освобождения состояния запроса
				this->_parser.reset();
			}
		// Если запрос рукопожатия некорректный
		} else {
			// Собираем ответ отказа переключения протокола
			const string response = "HTTP/1.1 400 Bad Request\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
			// Отправляем ответ отказа соединению
			this->_server._unit->server.send(this->_eid, reinterpret_cast <const uint8_t *> (response.data()), response.size());
			// Закрываем соединение с кодом нарушения протокола
			this->_server.close(this->_eid, static_cast <uint64_t> (proto::websocket_t::close_t::PROTOCOL_ERROR), "");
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
	// Выводим результат
	return result;
}
/**
 * @brief Метод обработки фазы разбора запроса переключения протокола
 *
 * @param sid   идентификатор сообщения парсера
 * @param phase фаза разбора
 * @param part  часть сообщения
 * @return      результат обработки фазы
 *
 */
bool awh::server::Websocket::Http1::phase([[maybe_unused]] const uint32_t sid, [[maybe_unused]] const proto::http::parser_t::phase_t phase, [[maybe_unused]] const proto::http::parser_t::part_t part) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Переключение протокола выполняется в read по завершении разбора запроса
		result = (this->state(0) != nullptr);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {sid, static_cast <uint16_t> (phase), static_cast <uint16_t> (part)}, log::flag_t::CRITICAL, error.what());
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
 * @param sid   идентификатор сообщения парсера
 * @param name  имя заголовка
 * @param value значение заголовка
 * @param part  часть сообщения
 * @return      результат обработки заголовка
 *
 */
bool awh::server::Websocket::Http1::header([[maybe_unused]] const uint32_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние единственной сессии соединения
		peer_t * peer = this->state(0);
		// Если сессия найдена и заголовок относится к шапке запроса
		if((peer != nullptr) && (part == proto::http::parser_t::part_t::HEADERS)){
			// Запоминаем заголовок запроса переключения протокола
			peer->fields.emplace(string(name), string(value), proto::http::headers_t::mode_t::APPEND);
			// Сообщаем об успешной обработке заголовка
			result = true;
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
			log::debug("%s", __PRETTY_FUNCTION__, {sid, name, value, static_cast <uint16_t> (part)}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки получения данных соединения
 *
 * @param buffer буфер входящих данных
 * @param size   размер буфера входящих данных
 *
 */
void awh::server::Websocket::Http1::read(const uint8_t * buffer, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние единственной сессии соединения
		peer_t * peer = this->state(0);
		// Если сессия найдена и данные переданы
		if((peer != nullptr) && (buffer != nullptr) && (size > 0)){
			// Размер разбираемых октетов
			size_t left = size;
			// Указатель на разбираемые октеты
			const uint8_t * data = buffer;
			// Если протокол ещё не переключён
			if(!peer->upgraded){
				// Кормим парсер HTTP запросом переключения протокола
				const size_t consumed = this->_parser.parse(buffer, size);
				// Если запрос переключения протокола разобран не полностью
				if(this->_parser.status() != proto::http::parser_t::status_t::COMPLETE)
					// Завершаем обработку до получения остальных байтов запроса
					return;
				// Переключаем протокол соединения на WebSocket
				if(!this->upgrade(*peer))
					// Завершаем обработку за отказом переключения протокола
					return;
				// Если за запросом не осталось октетов кадров
				if(consumed >= size)
					// Завершаем обработку до получения кадров
					return;
				// Уменьшаем остаток на размер запроса
				left = (size - consumed);
				// Переводим разбор на остаток за запросом
				data = (buffer + consumed);
			}
			// Разбираем кадры WebSocket из потока соединения
			this->parse(0, *peer, data, left);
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
/**
 * @brief Конструктор
 *
 * @param server фасад сервера WebSocket
 * @param eid    идентификатор события соединения
 *
 */
awh::server::Websocket::Http1::Http1(websocket_t & server, const event::id_t eid) noexcept :
 front_t(server, eid), _parser(proto::http::direct_t::REQUEST) {
	// Открываем единственную сессию соединения потоковым кадрированием
	this->open(0, proto::websocket_t::framing_t::STREAM);
	// Устанавливаем режим строгого кадрирования переключения протокола
	this->_parser.proto(proto::http::proto_t::WEBSOCKET1);
	// Подписываем парсер на обработку фаз разбора запроса
	this->_parser.on(proto::http::parser_http_t::phase_callback_t([this](const uint32_t sid, const proto::http::parser_t::phase_t phase, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Подтверждаем фазу разбора наличием сессии соединения
		return this->phase(sid, phase, part);
	}));
	// Подписываем парсер на обработку заголовков запроса
	this->_parser.on(proto::http::parser_http_t::header_callback_t([this](const uint32_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Собираем заголовки запроса переключения протокола
		return this->header(sid, name, value, part);
	}));
}

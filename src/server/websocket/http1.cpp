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
		const bool upgradeToken = (
			peer.fields.has("upgrade") &&
			fmk::compare(peer.fields.at("upgrade"), "websocket")
		);
		// Если HTTP-авторизация не пройдена — вызываем авторизацию и закрываем соединение
		if(!this->authorize(peer)){
			// Заголовки ответа вызова авторизации
			proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (401), string(proto::http::statusMessage(401))));
			// Добавляем заголовок вызова авторизации из сессии
			headers.emplace("WWW-Authenticate", peer.authorization.header());
			// Завершаем тело ответа нулевой длины
			headers.emplace("Content-Length", "0");
			// Собираем пользовательские и стандартные заголовки ответа
			this->responseHeaders(headers, 0, peer);
			// Собираем ответ вызова авторизации переключения протокола
			const string response = headers.print(proto::http::proto_t::WEBSOCKET1);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Выводим ответ вызова авторизации в стандартный поток вывода
				this->debug("RESPONSE", response);
			#endif
			// Отправляем ответ вызова авторизации соединению
			this->_server.server_t::send(this->_eid, reinterpret_cast <const uint8_t *> (response.data()), response.size());
			// Сбрасываем парсер HTTP для повторного запроса авторизации на этом соединении
			this->_parser.reset();
			// Очищаем заголовки первого запроса перед повторным разбором
			peer.fields.clear();
			// Выходим из метода: клиент повторит запрос на этом соединении
			return result;
		}
		// Если запрос рукопожатия корректный
		if(upgradeToken && this->handshake(peer)){
			// Формируем параметры ответа сервера
			const proto::websocket_t::handshake_t answer = peer.codec.response(peer.handshake);
			// Заголовки ответа переключения протокола
			proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (101), string(proto::http::statusMessage(101))));
			// Устанавливаем заголовок переключения протокола
			headers.emplace("Upgrade", "websocket");
			// Устанавливаем заголовок соединения
			headers.emplace("Connection", "Upgrade");
			// Устанавливаем ключ ответа сервера
			headers.emplace("Sec-WebSocket-Accept", answer.accept);
			// Если подпротокол выбран
			if(!answer.protocol.empty())
				// Добавляем заголовок выбранного подпротокола
				headers.emplace("Sec-WebSocket-Protocol", answer.protocol);
			// Если расширение permessage-deflate согласовано — добавляем его заголовок
			if(answer.permessageDeflate){
				// Значение заголовка согласованного расширения permessage-deflate
				string agreed = "permessage-deflate";
				// Если серверу запрещён takeover в согласованных параметрах — добавляем параметр
				if(!answer.server.takeover)
					// Дописываем запрет контекста сервера в согласованное расширение
					agreed.append("; server_no_context_takeover");
				// Если клиенту запрещён takeover в согласованных параметрах — добавляем параметр
				if(!answer.client.takeover)
					// Дописываем запрет контекста клиента в согласованное расширение
					agreed.append("; client_no_context_takeover");
				// Если окно сервера согласовано — добавляем его в расширение
				if(answer.server.windowBits != 0)
					// Дописываем окно сервера в согласованное расширение
					agreed.append(fmk::format("; server_max_window_bits=%u", static_cast <unsigned> (answer.server.windowBits)));
				// Если окно клиента согласовано — добавляем его в расширение
				if(answer.client.windowBits != 0)
					// Дописываем окно клиента в согласованное расширение
					agreed.append(fmk::format("; client_max_window_bits=%u", static_cast <unsigned> (answer.client.windowBits)));
				// Добавляем заголовок согласованного расширения permessage-deflate
				headers.emplace("Sec-WebSocket-Extensions", agreed);
			}
			// Собираем пользовательские и стандартные заголовки ответа
			this->responseHeaders(headers, 0, peer);
			// Собираем ответ переключения протокола
			const string response = headers.print(proto::http::proto_t::WEBSOCKET1);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Выводим ответ переключения протокола в стандартный поток вывода
				this->debug("RESPONSE", response);
			#endif
			// Отправляем ответ переключения протокола соединению
			if((result =  this->_server.server_t::send(this->_eid, reinterpret_cast <const uint8_t *> (response.data()), response.size()) == response.size())){
				// Включаем сжатие исходящих сообщений при согласованном расширении
				peer.ctx.compressed = answer.permessageDeflate;
				// Помечаем контекст сессии согласованным расширением
				peer.ctx.negotiated = answer.permessageDeflate;
				// Ставим признак выполненного переключения протокола
				peer.upgraded = true;
				// Сбрасываем парсер HTTP для освобождения состояния запроса
				this->_parser.reset();
			}
		// Если запрос рукопожатия некорректный
		} else {
			// Код состояния ответа отказа переключения протокола
			const uint16_t code = (peer.forbidden ? 403 : 400);
			// Заголовки ответа отказа переключения протокола
			proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, code, string(proto::http::statusMessage(code))));
			// Устанавливаем заголовок закрытия соединения
			headers.emplace("Connection", "close");
			// Завершаем тело ответа нулевой длины
			headers.emplace("Content-Length", "0");
			// Собираем пользовательские и стандартные заголовки ответа
			this->responseHeaders(headers, 0, peer);
			// Собираем ответ отказа переключения протокола
			const string response = headers.print(proto::http::proto_t::WEBSOCKET1);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Выводим ответ отказа переключения протокола в стандартный поток вывода
				this->debug("RESPONSE", response);
			#endif
			// Отправляем ответ отказа соединению
			this->_server.server_t::send(this->_eid, reinterpret_cast <const uint8_t *> (response.data()), response.size());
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
 * @brief Метод обработки провайдера запроса переключения протокола
 *
 * @param sid       идентификатор сообщения парсера
 * @param provider  провайдер разобранного запроса
 * @param endStream признак завершения сообщения
 * @return          результат обработки провайдера
 *
 */
bool awh::server::Websocket::Http1::provider([[maybe_unused]] const uint32_t sid, const proto::http::provider_t * provider, [[maybe_unused]] const bool endStream) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние единственной сессии соединения
		peer_t * peer = this->state(0);
		// Если сессия найдена и провайдер является запросом клиента
		if((result = ((peer != nullptr) && (provider != nullptr) && (provider->direct == proto::http::direct_t::REQUEST)))){
			// Приводим провайдер к запросу HTTP
			const proto::http::request_t * request = static_cast <const proto::http::request_t *> (provider);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Собираем текст запроса клиента с заголовками
				proto::http::headers_t headers(peer->fields);
				// Устанавливаем протокол представления заголовков запроса
				headers.proto(proto::http::proto_t::WEBSOCKET1);
				// Устанавливаем провайдер запроса для формирования стартовой строки
				headers.provider(provider);
				// Выводим запрос клиента в стандартный поток вывода
				this->debug("REQUEST", headers.print());
			#endif
			// Запоминаем метод запроса для авторизации HTTP-переключения
			peer->fields.emplace(":method", string(proto::http::methodName(request)), proto::http::headers_t::mode_t::APPEND);
			// Запоминаем путь запроса для авторизации HTTP-переключения
			peer->fields.emplace(":path", request->uri, proto::http::headers_t::mode_t::APPEND);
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
			log::debug("%s", __PRETTY_FUNCTION__, {sid, provider, endStream}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Сообщаем о неудачной обработке провайдера
		result = false;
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
	// Подписываем парсер на провайдер запроса переключения протокола
	this->_parser.on(proto::http::parser_http_t::provider_callback_t([this](const uint32_t sid, const proto::http::provider_t * provider, const bool endStream) noexcept -> bool {
		// Запоминаем метод и путь запроса для авторизации переключения
		return this->provider(sid, provider, endStream);
	}));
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

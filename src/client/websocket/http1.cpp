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
 * @brief Реализация протокольного фронта клиента HTTP/1.1 клиентского фасада WebSocket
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
 * @brief Метод обработки ответа сервера на запрос переключения протокола
 *
 * @param peer состояние сессии
 * @return     результат переключения протокола
 *
 */
bool awh::client::Websocket::Http1::upgrade(peer_t & peer) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если сервер ответил переключением протокола и ключ ответа сошёлся
		if((result = ((this->_code == 101) && this->answer(peer)))){
			// Ставим признак выполненного переключения протокола
			peer.upgraded = true;
			// Сбрасываем парсер HTTP для освобождения состояния ответа
			this->_parser.reset();
			// Если функция обратного вызова установлена
			if(this->_client._callback.is("open"))
				// Уведомляем потребителя об открытии сессии
				this->_client._callback.call <void (const uint64_t)> ("open", 0);
		// Если сервер вызвал авторизацию и повтор ещё не выполнялся
		} else if((this->_code == 401) && (peer.challenged < this->_client._authAttempts) && peer.fields.has("www-authenticate")) {
			// Сбрасываем код первого ответа
			this->_code = 0;
			// Увеличиваем счётчик повторных отправок после вызова авторизации
			peer.challenged++;
			// Разбираем вызов авторизации сервера
			peer.authorization.parse(peer.fields.at("www-authenticate"));
			// Очищаем заголовки первого ответа перед повторным разбором
			peer.fields.clear();
			// Сбрасываем парсер HTTP перед повторным разбором
			this->_parser.reset();
			// Отправляем повторный запрос с учётными данными
			this->sendPeer(peer);
			// Сообщаем о повторной отправке после вызова авторизации
			result = true;
		// Если сервер отказал в переключении протокола
		} else {
			// Если функция обратного вызова установлена
			if(this->_client._callback.is("error"))
				// Уведомляем потребителя об отказе переключения протокола
				this->_client._callback.call <void (const uint16_t)> ("error", this->_code);
			// Закрываем соединение с кодом нарушения протокола
			this->_client.close(static_cast <uint64_t> (proto::websocket_t::close_t::PROTOCOL_ERROR), "");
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
 * @brief Метод отправки запроса переключения протокола
 *
 * @param peer состояние сессии
 * @return     результат отправки запроса
 *
 */
bool awh::client::Websocket::Http1::sendPeer(peer_t & peer) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Идентификатор события соединения клиента
		const event::id_t eid = static_cast <event::id_t> (this->_client._id.eid);
		// Заголовки запроса переключения протокола с провайдером запроса
		proto::http::headers_t headers(make_unique <proto::http::request_t> (proto::http::version_t::HTTP1_1, proto::http::method_t::GET, this->_client._path));
		// Устанавливаем протокол представления заголовков запроса
		headers.proto(proto::http::proto_t::WEBSOCKET1);
		// Устанавливаем заголовок адресата из цели соединения
		headers.emplace("Host", fmk::format("%s:%u", this->_client._unit->client.getTarget(eid).c_str(), this->_client._unit->client.getTargetPort(eid)), proto::http::headers_t::mode_t::REPLACE);
		// Устанавливаем заголовок переключения протокола
		headers.emplace("Upgrade", "websocket", proto::http::headers_t::mode_t::REPLACE);
		// Устанавливаем заголовок соединения
		headers.emplace("Connection", "Upgrade", proto::http::headers_t::mode_t::REPLACE);
		// Собираем заголовки запроса переключения протокола
		this->requestHeaders(headers, peer);
		// Собираем стартовую строку запроса переключения протокола
		string request = headers.startline();
		// Завершаем стартовую строку переводом строки
		request.append("\r\n");
		/**
		 * Перебираем заголовки запроса переключения протокола
		 */
		for(const auto & header : headers){
			// Название заголовка в каноническом написании WebSocket
			string name = header.name;
			// Восстанавливаем написание ключа рукопожатия
			if(fmk::compare(name, "Sec-Websocket-Key"))
				// Устанавливаем каноническое написание ключа рукопожатия
				name = "Sec-WebSocket-Key";
			// Восстанавливаем написание версии протокола
			else if(fmk::compare(name, "Sec-Websocket-Version"))
				// Устанавливаем каноническое написание версии протокола
				name = "Sec-WebSocket-Version";
			// Восстанавливаем написание подпротоколов
			else if(fmk::compare(name, "Sec-Websocket-Protocol"))
				// Устанавливаем каноническое написание подпротоколов
				name = "Sec-WebSocket-Protocol";
			// Восстанавливаем написание расширений
			else if(fmk::compare(name, "Sec-Websocket-Extensions"))
				// Устанавливаем каноническое написание расширений
				name = "Sec-WebSocket-Extensions";
			// Дописываем строку заголовка запроса
			request.append(name).append(": ").append(header.value).append("\r\n");
		}
		// Завершаем шапку запроса пустой строкой
		request.append("\r\n");
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим запрос переключения протокола в стандартный поток вывода
			this->debug("REQUEST", request);
		#endif
		// Отправляем запрос переключения протокола серверу
		result = (this->_client.transportSend(reinterpret_cast <const uint8_t *> (request.data()), request.size()) == request.size());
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
 * @brief Метод обработки провайдера ответа переключения протокола
 *
 * @param sid       идентификатор сообщения парсера
 * @param provider  провайдер разобранного ответа
 * @param endStream признак завершения сообщения
 * @return          результат обработки провайдера
 *
 */
bool awh::client::Websocket::Http1::provider([[maybe_unused]] const uint32_t sid, const proto::http::provider_t * provider, [[maybe_unused]] const bool endStream) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если провайдер является ответом сервера
		if((result = ((provider != nullptr) && (provider->direct == proto::http::direct_t::RESPONSE)))){
			// Запоминаем код состояния ответа сервера
			this->_code = static_cast <const proto::http::response_t *> (provider)->code;
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Ищем состояние единственной сессии соединения
				peer_t * peer = this->state(0);
				// Если сессия найдена — выводим ответ сервера в стандартный поток вывода
				if(peer != nullptr){
					// Собираем текст ответа сервера с заголовками
					proto::http::headers_t headers(peer->fields);
					// Устанавливаем протокол представления заголовков ответа
					headers.proto(proto::http::proto_t::WEBSOCKET1);
					// Устанавливаем провайдер ответа для формирования стартовой строки
					headers.provider(provider);
					// Выводим ответ сервера в стандартный поток вывода
					this->debug("RESPONSE", headers.print());
				}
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
 * @brief Метод обработки фазы разбора ответа переключения протокола
 *
 * @param sid   идентификатор сообщения парсера
 * @param phase фаза разбора
 * @param part  часть сообщения
 * @return      результат обработки фазы
 *
 */
bool awh::client::Websocket::Http1::phase([[maybe_unused]] const uint32_t sid, [[maybe_unused]] const proto::http::parser_t::phase_t phase, [[maybe_unused]] const proto::http::parser_t::part_t part) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Переключение протокола выполняется в read по завершении разбора ответа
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
 * @brief Метод обработки заголовка ответа переключения протокола
 *
 * @param sid   идентификатор сообщения парсера
 * @param name  имя заголовка
 * @param value значение заголовка
 * @param part  часть сообщения
 * @return      результат обработки заголовка
 *
 */
bool awh::client::Websocket::Http1::header([[maybe_unused]] const uint32_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние единственной сессии соединения
		peer_t * peer = this->state(0);
		// Если сессия найдена и заголовок относится к шапке ответа
		if((result = ((peer != nullptr) && (part == proto::http::parser_t::part_t::HEADERS))))
			// Запоминаем заголовок ответа сервера
			peer->fields.emplace(string(name), string(value), proto::http::headers_t::mode_t::APPEND);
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
 * @brief Метод начала обмена по протоколу фронта
 *
 * @return результат начала обмена
 *
 */
bool awh::client::Websocket::Http1::start() noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Открываем единственную сессию соединения потоковым кадрированием
		peer_t & peer = this->open(0, proto::websocket_t::framing_t::STREAM);
		// Готовим учётные данные авторизации сессии
		this->prepare(peer);
		// Вырабатываем параметры запроса рукопожатия кодеком клиента
		peer.handshake = peer.codec.request(this->_client._subprotocols, vector <string> ());
		// Отправляем запрос переключения протокола серверу
		result = this->sendPeer(peer);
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
 * @brief Метод обработки получения данных соединения
 *
 * @param buffer буфер входящих данных
 * @param size   размер буфера входящих данных
 *
 */
void awh::client::Websocket::Http1::read(const uint8_t * buffer, const size_t size) noexcept {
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
				// Кормим парсер HTTP ответом сервера
				const size_t consumed = this->_parser.parse(buffer, size);
				// Если ответ переключения протокола разобран не полностью
				if(this->_parser.status() != proto::http::parser_t::status_t::COMPLETE)
					// Завершаем обработку до получения остальных байтов ответа
					return;
				// Проверяем ответ и переключаем протокол на WebSocket
				if(!this->upgrade(*peer))
					// Завершаем обработку за отказом переключения протокола
					return;
				// Если за ответом не осталось октетов кадров
				if(consumed >= size)
					// Завершаем обработку до получения кадров
					return;
				// Уменьшаем остаток на размер ответа
				left = (size - consumed);
				// Переводим разбор на остаток за ответом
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
 * @brief Конструктор класса протокольного фронта соединения HTTP/1.1
 *
 * @param client фасад клиента WebSocket
 *
 */
awh::client::Websocket::Http1::Http1(websocket_t & client) noexcept :
 front_t(client), _code(0), _parser(awh::proto::http::direct_t::RESPONSE) {
	// Устанавливаем режим строгого кадрирования переключения протокола
	this->_parser.proto(awh::proto::http::proto_t::WEBSOCKET1);
	// Подписываем парсер на провайдер ответа сервера
	this->_parser.on(awh::proto::http::parser_http_t::provider_callback_t([this](const uint32_t sid, const awh::proto::http::provider_t * provider, const bool endStream) noexcept -> bool {
		// Запоминаем код состояния ответа сервера
		return this->provider(sid, provider, endStream);
	}));
	// Подписываем парсер на обработку фаз разбора ответа
	this->_parser.on(awh::proto::http::parser_http_t::phase_callback_t([this](const uint32_t sid, const awh::proto::http::parser_t::phase_t phase, const awh::proto::http::parser_t::part_t part) noexcept -> bool {
		// Подтверждаем фазу разбора наличием сессии соединения
		return this->phase(sid, phase, part);
	}));
	// Подписываем парсер на обработку заголовков ответа
	this->_parser.on(awh::proto::http::parser_http_t::header_callback_t([this](const uint32_t sid, const string_view name, const string_view value, const awh::proto::http::parser_t::part_t part) noexcept -> bool {
		// Собираем заголовки ответа сервера на запрос переключения
		return this->header(sid, name, value, part);
	}));
}

/**
 * @file http2.cpp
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
 * @brief Реализация протокольного фронта соединения HTTP/2 серверного фасада WebSocket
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
 * @brief Метод отправки исходящих кадров HTTP/2 в сеть
 *
 * @param frame буфер исходящих кадров
 * @param size  размер буфера исходящих кадров
 * @return      количество отправленных октетов
 *
 */
size_t awh::server::Websocket::Http2::written(const void * frame, const size_t size) noexcept {
	// Результат работы функции
	size_t result = 0;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Отправляем исходящие кадры соединению
		result = this->_server.server_t::send(this->_eid, frame, size);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {frame, size}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод выполнения переключения потока HTTP/2 на WebSocket
 *
 * @param sid  идентификатор потока
 * @param peer состояние сессии
 *
 */
void awh::server::Websocket::Http2::upgrade(const uint32_t sid, peer_t & peer) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если HTTP-авторизация не пройдена — вызываем авторизацию и завершаем поток
		if(!this->authorize(peer)){
			// Собираем заголовки вызова авторизации расширенного CONNECT
			proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP2, static_cast <uint16_t> (401), string(proto::http::statusMessage(401))));
			// Устанавливаем заголовок вызова авторизации из сессии
			headers.emplace("www-authenticate", peer.authorization.header());
			// Собираем пользовательские и стандартные заголовки ответа
			this->responseHeaders(headers, sid, peer);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Выводим ответ вызова авторизации в стандартный поток вывода
				this->debugResponse("HTTP/2", headers);
			#endif
			// Отправляем заголовки вызова авторизации и завершаем поток
			this->_parser.sendHeaders(sid, headers, true);
			// Выходим из метода
			return;
		}
		// Если запрос рукопожатия корректный
		if(this->handshake(peer)){
			// Формируем параметры ответа сервера
			const proto::websocket_t::handshake_t answer = peer.codec.response(peer.handshake);
			// Собираем заголовки успешного ответа расширенного CONNECT
			proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP2, static_cast <uint16_t> (200), string(proto::http::statusMessage(200))));
			// Устанавливаем ключ ответа сервера
			headers.emplace("sec-websocket-accept", answer.accept);
			// Если подпротокол выбран
			if(!answer.protocol.empty())
				// Устанавливаем выбранный подпротокол
				headers.emplace("sec-websocket-protocol", answer.protocol);
			// Если расширение permessage-deflate согласовано — устанавливаем его заголовок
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
				// Устанавливаем заголовок согласованного расширения permessage-deflate
				headers.emplace("sec-websocket-extensions", agreed);
			}
			// Собираем пользовательские и стандартные заголовки ответа
			this->responseHeaders(headers, sid, peer);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Выводим ответ переключения протокола в стандартный поток вывода
				this->debugResponse("HTTP/2", headers);
			#endif
			// Отправляем заголовки ответа потоку
			this->_parser.sendHeaders(sid, headers, false);
			// Ставим признак выполненного переключения потока
			peer.upgraded = true;
			// Включаем сжатие исходящих сообщений при согласованном расширении
			peer.ctx.compressed = answer.permessageDeflate;
			// Помечаем контекст сессии согласованным расширением
			peer.ctx.negotiated = answer.permessageDeflate;
		// Если запрос рукопожатия некорректный
		} else {
			// Код состояния ответа отказа
			const uint16_t code = (peer.forbidden ? 403 : 400);
			// Собираем заголовки ответа отказа
			proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP2, code, string(proto::http::statusMessage(code))));
			// Собираем пользовательские и стандартные заголовки ответа
			this->responseHeaders(headers, sid, peer);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Выводим ответ отказа переключения протокола в стандартный поток вывода
				this->debugResponse("HTTP/2", headers);
			#endif
			// Отправляем заголовки отказа и завершаем поток
			this->_parser.sendHeaders(sid, headers, true);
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
			log::debug("%s", __PRETTY_FUNCTION__, {sid}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки закрытия потока HTTP/2
 *
 * @param sid идентификатор потока
 * @param     код ошибки закрытия
 *
 */
void awh::server::Websocket::Http2::closed(const uint32_t sid, [[maybe_unused]] const proto::http::parser_http2_t::error_t) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Удаляем состояние закрытого потока
		this->_streams.erase(sid);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {sid}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки открытия потока HTTP/2
 *
 * @param sid идентификатор потока
 * @return    результат обработки открытия потока
 *
 */
bool awh::server::Websocket::Http2::begin(const uint32_t sid) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Открываем состояние сессии потока потоковым кадрированием DATA
		this->open(sid, proto::websocket_t::framing_t::STREAM);
		// Сообщаем об успешном открытии потока
		result = true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {sid}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки данных потока HTTP/2
 *
 * @param sid       идентификатор потока
 * @param buffer    буфер данных DATA
 * @param size      размер буфера данных DATA
 * @param endStream признак завершения потока клиентом
 * @return          результат обработки данных
 *
 */
bool awh::server::Websocket::Http2::data(const uint32_t sid, const void * buffer, const size_t size, [[maybe_unused]] const bool endStream) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние сессии по идентификатору потока
		peer_t * peer = this->state(sid);
		// Если сессия найдена
		if((result = (peer != nullptr))){
			// Если сессия переключена и данные переданы
			if(peer->upgraded && (buffer != nullptr) && (size > 0))
				// Разбираем кадры WebSocket из полезной нагрузки DATA
				this->parse(sid, *peer, static_cast <const uint8_t *> (buffer), size);
			// Пополняем окно потока принятым объёмом DATA
			this->_parser.sendWindowUpdate(sid, static_cast <uint32_t> (size));
			// Пополняем окно соединения принятым объёмом DATA
			this->_parser.sendWindowUpdate(0, static_cast <uint32_t> (size));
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
			log::debug("%s", __PRETTY_FUNCTION__, {sid, buffer, size, endStream}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки провайдера запроса потока HTTP/2
 *
 * @param sid       идентификатор потока
 * @param provider  провайдер разобранного запроса
 * @param endStream признак завершения потока клиентом
 * @return          результат обработки провайдера
 *
 */
bool awh::server::Websocket::Http2::provider(const uint32_t sid, const proto::http::provider_t * provider, [[maybe_unused]] const bool endStream) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние сессии по идентификатору потока
		peer_t * peer = this->state(sid);
		// Если сессия найдена
		if((result = (peer != nullptr))){
			// Приводим провайдер к запросу HTTP/2
			const proto::http::request_t * request = static_cast <const proto::http::request_t *> (provider);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Метод запроса
				const string method = string{proto::http::methodName(request)};
				// Схема запроса из псевдозаголовка либо защищённая по умолчанию
				const string scheme = (peer->fields.has(":scheme") ? peer->fields.at(":scheme") : "https");
				// Полномочия цели запроса
				const string authority = (peer->fields.has(":authority") ? peer->fields.at(":authority") : (peer->fields.has("host") ? peer->fields.at("host") : ""));
				// Путь запроса
				const string path = (peer->fields.has(":path") ? peer->fields.at(":path") : request->uri);
				// Абсолютный адрес запроса
				const string url = fmk::format("%s://%s%s", scheme.c_str(), authority.c_str(), path.c_str());
				// Выводим запрос клиента в стандартный поток вывода
				this->debugRequest("HTTP/2", method, url, peer->fields);
			#endif
			// Если запрос — расширенный CONNECT с протоколом websocket
			if(fmk::compare(proto::http::methodName(request), "CONNECT") && fmk::compare(request->protocol, "websocket"))
				// Переключаем поток HTTP/2 на WebSocket
				this->upgrade(sid, * peer);
			// Если запрос — расширенный CONNECT с неподдерживаемым протоколом туннеля
			else if(fmk::compare(proto::http::methodName(request), "CONNECT") && !request->protocol.empty()) {
				// Собираем заголовки отказа реализации протокола туннеля
				proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP2, static_cast <uint16_t> (501), string(proto::http::statusMessage(501))));
				// Собираем пользовательские и стандартные заголовки ответа
				this->responseHeaders(headers, sid, *peer);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Выводим ответ отказа переключения протокола в стандартный поток вывода
					this->debugResponse("HTTP/2", headers);
				#endif
				// Отправляем заголовки отказа и завершаем поток
				this->_parser.sendHeaders(sid, headers, true);
			// Если запрос не является расширенным CONNECT
			} else {
				// Собираем заголовки отказа некорректного запроса
				proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP2, static_cast <uint16_t> (400), string(proto::http::statusMessage(400))));
				// Собираем пользовательские и стандартные заголовки ответа
				this->responseHeaders(headers, sid, *peer);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Выводим ответ отказа переключения протокола в стандартный поток вывода
					this->debugResponse("HTTP/2", headers);
				#endif
				// Отправляем заголовки отказа и завершаем поток
				this->_parser.sendHeaders(sid, headers, true);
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
 * @brief Метод обработки заголовка запроса потока HTTP/2
 *
 * @param sid   идентификатор потока
 * @param name  имя заголовка
 * @param value значение заголовка
 * @param part  часть сообщения
 * @return      результат обработки заголовка
 *
 */
bool awh::server::Websocket::Http2::header(const uint32_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние сессии по идентификатору потока
		peer_t * peer = this->state(sid);
		// Если сессия найдена и заголовок относится к шапке запроса
		if((result = ((peer != nullptr) && (part == proto::http::parser_t::part_t::HEADERS))))
			// Запоминаем заголовок запроса переключения протокола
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
 * @brief Метод обработки получения данных соединения
 *
 * @param buffer буфер входящих данных
 * @param size   размер буфера входящих данных
 *
 */
void awh::server::Websocket::Http2::read(const uint8_t * buffer, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если данные переданы
		if((buffer != nullptr) && (size > 0))
			// Кормим парсер HTTP/2 входящими октетами
			this->_parser.parse(buffer, size);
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
 * @brief Метод обработки готовности потока к отправке
 *
 * @param sid  идентификатор потока
 * @param room объём доступного окна потока
 *
 */
void awh::server::Websocket::Http2::writable(const uint64_t sid, [[maybe_unused]] const size_t room) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние сессии по идентификатору потока
		peer_t * peer = this->state(sid);
		// Если сессия найдена и очередь досылки не пуста
		if((peer != nullptr) && !peer->outbox.empty()){
			// Досылаем накопленный хвост DATA потока
			const size_t sent = this->_parser.sendData(static_cast <uint32_t> (sid), peer->outbox.data(), peer->outbox.size(), false);
			// Если часть хвоста принята
			if(sent > 0)
				// Удаляем принятую часть из очереди досылки
				peer->outbox.erase(peer->outbox.begin(), peer->outbox.begin() + sent);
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
			log::debug("%s", __PRETTY_FUNCTION__, {sid, room}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод завершения сессии после принятого кадра закрытия
 *
 * @param sid  идентификатор потока
 * @param code код закрытия соединения
 *
 */
void awh::server::Websocket::Http2::drop(const uint64_t sid, const uint64_t code) noexcept {
	// Завершаем поток ответным кадром закрытия и признаком конца DATA
	this->close(sid, code, "");
}
/**
 * @brief Метод закрытия сессии кадром закрытия
 *
 * @param sid    идентификатор потока
 * @param code   код закрытия соединения
 * @param reason причина закрытия соединения
 *
 */
void awh::server::Websocket::Http2::close(const uint64_t sid, const uint64_t code, string_view reason) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Отправляем кадр закрытия сессии базовым фронтом
		front_t::close(sid, code, reason);
		// Если состояние потока найдено
		if(this->state(sid) != nullptr)
			// Завершаем поток HTTP/2 пустым DATA с признаком конца
			this->_parser.sendData(static_cast <uint32_t> (sid), nullptr, 0, true);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {sid, code, reason}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод отправки кадра WebSocket потоком HTTP/2
 *
 * @param sid     идентификатор потока
 * @param opcode  код операции кадра
 * @param payload полезная нагрузка кадра
 * @param fin     признак завершающего кадра
 * @return        результат отправки кадра
 *
 */
bool awh::server::Websocket::Http2::sendFrame(const uint64_t sid, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние сессии по идентификатору потока
		peer_t * peer = this->state(sid);
		// Если сессия найдена и переключена на WebSocket
		if((peer != nullptr) && peer->upgraded){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Выводим отправляемый кадр в стандартный поток вывода
				this->debugFrame("SEND MESSAGE", opcode, payload, fin);
			#endif
			// Размер собранного кадра
			size_t size = 0;
			// Буфер собранного кадра
			uint8_t * data = nullptr;
			// Устанавливаем признак завершающего кадра
			peer->ctx.frame.fin = fin;
			// Устанавливаем код операции собираемого кадра
			peer->ctx.frame.opcode = opcode;
			// Передаём полезную нагрузку кадра
			peer->ctx.frame.payload = payload;
			// Собираем немаскированный кадр сервера
			if(peer->codec.buffer(&data, size, peer->ctx)){
				// Отправляем кадр полезной нагрузкой DATA потока
				const size_t sent = this->_parser.sendData(static_cast <uint32_t> (sid), data, size, false);
				// Если кадр принят не целиком
				if(sent < size)
					// Сохраняем недосланный хвост для досылки по готовности
					peer->outbox.insert(peer->outbox.end(), data + sent, data + size);
				// Сообщаем об успешной сборке кадра
				result = true;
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
			log::debug("%s", __PRETTY_FUNCTION__, {sid, static_cast <uint16_t> (opcode), payload.size(), fin}, log::flag_t::CRITICAL, error.what());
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
 * @brief Конструктор
 *
 * @param server фасад сервера WebSocket
 * @param eid    идентификатор события соединения
 *
 */
awh::server::Websocket::Http2::Http2(websocket_t & server, const event::id_t eid) noexcept :
 front_t(server, eid), _parser(awh::proto::http::direct_t::REQUEST) {
	// Разрешаем расширенный CONNECT RFC 8441
	proto::http::parser_http2_t::settings_t settings;
	// Включаем протокол расширенного CONNECT
	settings.enableConnectProtocol = 1;
	// Применяем параметры SETTINGS соединения
	this->_parser.settings(settings);
	// Переводим парсер в роль соединения, несущего WebSocket поверх расширенного CONNECT
	this->_parser.proto(proto::http::proto_t::WEBSOCKET2);
	// Подписываем парсер на открытие потока
	this->_parser.on(proto::http::parser_http2_t::begin_callback_t([this](const uint32_t sid) noexcept -> bool {
		// Передаём открытие потока фронту соединения
		return this->begin(sid);
	}));
	// Подписываем парсер на готовность потока к отправке
	this->_parser.on(proto::http::parser_http2_t::writable_callback_t([this](const uint32_t sid) noexcept {
		// Досылаем очередь потока по готовности транспорта
		this->writable(sid, 0);
	}));
	// Подписываем парсер на отправку исходящих кадров в сеть
	this->_parser.on(proto::http::parser_http2_t::written_callback_t([this](const void * frame, const size_t size) noexcept -> size_t {
		// Выдаём исходящие кадры соединению
		return this->written(frame, size);
	}));
	// Подписываем парсер на закрытие потока
	this->_parser.on(proto::http::parser_http2_t::close_callback_t([this](const uint32_t sid, const awh::proto::http::parser_http2_t::error_t error) noexcept {
		// Освобождаем состояние закрытого потока
		this->closed(sid, error);
	}));
	// Подписываем парсер на данные DATA потока
	this->_parser.on(proto::http::parser_http2_t::data_callback_t([this](const uint32_t sid, const void * buffer, const size_t size, const bool endStream) noexcept -> bool {
		// Разбираем кадры WebSocket из полезной нагрузки DATA
		return this->data(sid, buffer, size, endStream);
	}));
	// Подписываем парсер на провайдер запроса потока
	this->_parser.on(proto::http::parser_http2_t::provider_callback_t([this](const uint32_t sid, const awh::proto::http::provider_t * provider, const bool endStream) noexcept -> bool {
		// Переключаем поток на WebSocket по расширенному CONNECT
		return this->provider(sid, provider, endStream);
	}));
	// Подписываем парсер на заголовки запроса потока
	this->_parser.on(proto::http::parser_http2_t::header_callback_t([this](const uint32_t sid, const string_view name, const string_view value, const awh::proto::http::parser_t::part_t part) noexcept -> bool {
		// Собираем заголовки запроса переключения протокола
		return this->header(sid, name, value, part);
	}));
	// Отправляем серверную преамбулу и SETTINGS соединения
	this->_parser.sendPreface();
}

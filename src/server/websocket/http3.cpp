/**
 * @file http3.cpp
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
 * @brief Реализация протокольного фронта соединения HTTP/3 серверного фасада WebSocket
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
 * @brief Метод проверки работы соединения по протоколу SCTP
 *
 * @return признак работы соединения по протоколу SCTP
 *
 */
bool awh::server::Websocket::Http3::sctp() const noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Определение протокола SCTP собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Определяем протокол транспорта соединения по идентификатору события
		result = (this->_server._unit->server.protocol(this->_eid) == event::protocol_t::SCTP);
	#endif
	// Выводим результат
	return result;
}
/**
 * @brief Метод открытия потока соединения
 *
 * @param uni признак однонаправленного потока
 * @return    идентификатор открытого потока
 *
 */
uint64_t awh::server::Websocket::Http3::openStream(const bool uni) noexcept {
	// Результат работы функции
	uint64_t result = proto::quic::connection_t::INVALID_STREAM;
	// Следующий идентификатор однонаправленного потока сервера
	[[maybe_unused]] const uint64_t next = this->_uni;
	// Если соединение работает по протоколу SCTP — поток выдаётся нумерацией SCTP
	if(this->sctp()){
		/**
		 * Нумерация потоков SCTP собирается лишь на системах с нативным SCTP
		 */
		#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
			// Если запрошен однонаправленный поток сервера
			if(uni){
				// Выдаём идентификатор однонаправленного потока сервера
				result = next;
				// Сдвигаем нумерацию на следующий однонаправленный поток сервера
				this->_uni += 4;
			}
		#endif
	// Иначе поток открывает транспорт QUIC
	} else
		// Открываем поток приложения транспортом QUIC
		result = this->_server.open(this->_eid, uni);
	// Выводим результат
	return result;
}
/**
 * @brief Метод отправки кадра потока в транспорт соединения
 *
 * @param sid    идентификатор потока
 * @param buffer буфер исходящих кадров
 * @param size   размер буфера исходящих кадров
 * @param fin    признак завершения потока
 * @return       количество октетов, принятых транспортом
 *
 */
size_t awh::server::Websocket::Http3::transport(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
	// Результат работы функции
	size_t result = 0;
	// Если соединение работает по протоколу SCTP — кадр уходит сообщением потока
	if(this->sctp()){
		/**
		 * Отправка сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
		 */
		#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
			// Если кадр несёт октеты — отправляем их сообщением потока SCTP
			if(size > 0){
				// Размер неотправленного остатка кадра
				size_t left = size;
				// Указатель на неотправленный остаток кадра
				const uint8_t * cursor = static_cast <const uint8_t *> (buffer);
				// Получаем метаданные сообщения SCTP соединения
				net::sctp::minfo_t info = this->_server._unit->server.messageInfo(this->_eid);
				// Возвращаем метке данных значение протокола по умолчанию после маркера
				info.ppid = net::sctp::ppid_t::DTLS;
				// Устанавливаем номер потока SCTP по идентификатору потока HTTP/3
				info.num = static_cast <uint16_t> (sid);
				/**
				 * Отправляем кадр одним сообщением; нарезка — только при отказе транспорта
				 */
				while(left > 0){
					// Объём, принятый транспортом по очередному куску
					size_t sent = 0;
					// Размер очередного куска кадра, уменьшаемый при отказе транспорта
					size_t chunk = left;
					/**
					 * Отправляем кусок кадра, уменьшая его при неделимости записи
					 */
					while(chunk > 0){
						// Отправляем кусок кадра сообщением потока SCTP с границей записи на каждом куске
						sent = this->_server._unit->server.send(this->_eid, cursor, chunk, info, true);
						// Если кусок принят целиком — завершаем его отправку
						if(sent == chunk)
							// Прерываем отправку куска
							break;
						// Если транспорт не принял октетов — уменьшаем кусок вдвое
						if(sent == 0){
							// Уменьшаем размер куска
							chunk /= 2;
							// Продолжаем отправку уменьшенного куска
							continue;
						}
						// Принят неполный кусок — завершаем отправку
						break;
					}
					// Если транспорт не принял октетов — завершаем отправку до сигнала available
					if(sent == 0)
						// Прерываем цикл отправки
						break;
					// Сдвигаем указатель на принятый транспортом кусок
					cursor += sent;
					// Уменьшаем остаток кадра на принятый кусок
					left -= sent;
					// Увеличиваем принятый объём кадра
					result += sent;
					// Если кусок принят не целиком — завершаем отправку до сигнала available
					if(sent < chunk)
						// Прерываем цикл отправки
						break;
				}
			// Если поток завершается — отправляем маркер завершения отдельной записью
			} else if(fin) {
				// Получаем метаданные сообщения SCTP соединения
				net::sctp::minfo_t info = this->_server._unit->server.messageInfo(this->_eid);
				// Устанавливаем номер потока SCTP по идентификатору потока HTTP/3
				info.num = static_cast <uint16_t> (sid);
				// Помечаем запись как маркер завершения потока HTTP/3
				info.ppid = net::sctp::ppid_t::WEBRTC_BIN;
				// Октет-заглушка маркера завершения потока
				const uint8_t marker = 0;
				// Отправляем маркер завершения потока отдельной записью SCTP
				this->_server._unit->server.send(this->_eid, &marker, sizeof(marker), info, true);
			}
		#endif
	// Иначе кадр уходит потоком транспорта QUIC
	} else
		// Отправляем кадр потоку транспортом QUIC
		result = this->_server.server_t::send(this->_eid, sid, buffer, size, fin);
	// Выводим результат
	return result;
}
/**
 * @brief Метод выполнения переключения потока HTTP/3 на WebSocket
 *
 * @param sid  идентификатор потока QUIC
 * @param peer состояние сессии
 *
 */
void awh::server::Websocket::Http3::upgrade(const uint64_t sid, peer_t & peer) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если HTTP-авторизация не пройдена — вызываем авторизацию и завершаем поток
		if(!this->authorize(peer)){
			// Собираем заголовки вызова авторизации расширенного CONNECT
			proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP3, static_cast <uint16_t> (401), string(proto::http::statusMessage(401))));
			// Устанавливаем заголовок вызова авторизации из сессии
			headers.emplace("www-authenticate", peer.authorization.header());
			// Собираем пользовательские и стандартные заголовки ответа
			this->responseHeaders(headers, sid, peer);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Выводим ответ вызова авторизации в стандартный поток вывода
				this->debugResponse("HTTP/3", headers);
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
			proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP3, static_cast <uint16_t> (200), string(proto::http::statusMessage(200))));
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
				this->debugResponse("HTTP/3", headers);
			#endif
			// Отправляем заголовки ответа потоку
			this->_parser.sendHeaders(sid, headers, false);
			// Ставим признак выполненного переключения потока
			peer.upgraded = true;
			// Будим очередь потока без ожидания освобождения очереди
			this->writable(sid, 0);
			// Включаем сжатие исходящих сообщений при согласованном расширении
			peer.ctx.compressed = answer.permessageDeflate;
			// Помечаем контекст сессии согласованным расширением
			peer.ctx.negotiated = answer.permessageDeflate;
		// Если запрос рукопожатия некорректный
		} else {
			// Код состояния ответа отказа
			const uint16_t code = (peer.forbidden ? 403 : 400);
			// Собираем заголовки ответа отказа
			proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP3, code, string(proto::http::statusMessage(code))));
			// Собираем пользовательские и стандартные заголовки ответа
			this->responseHeaders(headers, sid, peer);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Выводим ответ отказа переключения протокола в стандартный поток вывода
				this->debugResponse("HTTP/3", headers);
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
 * @brief Метод обработки закрытия потока HTTP/3
 *
 * @param sid идентификатор потока QUIC
 * @param     код ошибки закрытия
 *
 */
void awh::server::Websocket::Http3::closed(const uint64_t sid, [[maybe_unused]] const proto::http::parser_http3_t::error_t) noexcept {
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
 * @brief Метод отправки исходящих кадров HTTP/3 потока в транспорт соединения
 *
 * @param sid    идентификатор потока QUIC
 * @param buffer буфер исходящих кадров
 * @param size   размер буфера исходящих кадров
 * @param fin    признак завершения потока
 *
 */
void awh::server::Websocket::Http3::write(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние сессии по идентификатору потока
		peer_t * peer = this->state(sid);
		// Если сессия найдена и прежние кадры ещё не приняты транспортом
		if((peer != nullptr) && !peer->wire.empty()){
			// Если кадр несёт октеты
			if(size > 0)
				// Дописываем октеты кадра в проводный буфер потока
				peer->wire.insert(peer->wire.end(), static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
			// Если кадр завершает поток — завершение откладывается до досылки буфера
			if(fin)
				// Помечаем отложенное завершение потока
				peer->wirefin = true;
			// Завершаем обработку без нарушения порядка кадров
			return;
		}
		// Отправляем кадр потоку транспортом соединения
		const size_t sent = this->transport(sid, buffer, size, false);
		// Если сессия найдена и транспорт принял не весь кадр
		if((peer != nullptr) && (sent < size))
			// Сохраняем непринятый остаток кадра в проводном буфере
			peer->wire.insert(peer->wire.end(), static_cast <const uint8_t *> (buffer) + sent, static_cast <const uint8_t *> (buffer) + size);
		// Если кадр завершает поток
		if(fin){
			// Если кадр принят целиком
			if(sent == size)
				// Выдаём признак завершения потока отдельной пустой записью
				this->transport(sid, nullptr, 0, true);
			// Иначе завершение откладывается до опустошения проводного буфера
			else if(peer != nullptr)
				// Помечаем отложенное завершение потока
				peer->wirefin = true;
		}
		// Если сессия найдена и досылка не идёт — досылаем проводный буфер и очередь потока без ожидания сигнала парсера
		if((peer != nullptr) && !this->_draining)
			// Досылаем очередь потока
			this->writable(sid, 0);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {sid, buffer, size, fin}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки открытия потока HTTP/3
 *
 * @param sid идентификатор потока QUIC
 * @return    результат обработки открытия потока
 *
 */
bool awh::server::Websocket::Http3::begin(const uint64_t sid) noexcept {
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
 * @brief Метод обработки данных потока HTTP/3
 *
 * @param sid       идентификатор потока QUIC
 * @param buffer    буфер данных DATA
 * @param size      размер буфера данных DATA
 * @param endStream признак завершения потока клиентом
 * @return          результат обработки данных
 *
 */
bool awh::server::Websocket::Http3::data(const uint64_t sid, const void * buffer, const size_t size, [[maybe_unused]] const bool endStream) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние сессии по идентификатору потока
		peer_t * peer = this->state(sid);
		// Если сессия найдена
		if(peer != nullptr){
			// Если сессия переключена и данные переданы
			if(peer->upgraded && (buffer != nullptr) && (size > 0))
				// Разбираем кадры WebSocket из полезной нагрузки DATA
				this->parse(sid, * peer, static_cast <const uint8_t *> (buffer), size);
			// Сообщаем об успешной обработке данных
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
 * @brief Метод обработки провайдера запроса потока HTTP/3
 *
 * @param sid       идентификатор потока QUIC
 * @param provider  провайдер разобранного запроса
 * @param endStream признак завершения потока клиентом
 * @return          результат обработки провайдера
 *
 */
bool awh::server::Websocket::Http3::provider(const uint64_t sid, const proto::http::provider_t * provider, [[maybe_unused]] const bool endStream) noexcept {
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
			// Приводим провайдер к запросу HTTP/3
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
				this->debugRequest("HTTP/3", method, url, peer->fields);
			#endif
			// Если запрос — расширенный CONNECT с протоколом websocket
			if(fmk::compare(proto::http::methodName(request), "CONNECT") && fmk::compare(request->protocol, "websocket"))
				// Переключаем поток HTTP/3 на WebSocket
				this->upgrade(sid, *peer);
			// Если запрос — расширенный CONNECT с неподдерживаемым протоколом туннеля
			else if(fmk::compare(proto::http::methodName(request), "CONNECT") && !request->protocol.empty()) {
				// Собираем заголовки отказа реализации протокола туннеля
				proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP3, static_cast <uint16_t> (501), string(proto::http::statusMessage(501))));
				// Собираем пользовательские и стандартные заголовки ответа
				this->responseHeaders(headers, sid, *peer);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Выводим ответ отказа переключения протокола в стандартный поток вывода
					this->debugResponse("HTTP/3", headers);
				#endif
				// Отправляем заголовки отказа и завершаем поток
				this->_parser.sendHeaders(sid, headers, true);
			// Если запрос не является расширенным CONNECT
			} else {
				// Собираем заголовки отказа некорректного запроса
				proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP3, static_cast <uint16_t> (400), string(proto::http::statusMessage(400))));
				// Собираем пользовательские и стандартные заголовки ответа
				this->responseHeaders(headers, sid, *peer);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Выводим ответ отказа переключения протокола в стандартный поток вывода
					this->debugResponse("HTTP/3", headers);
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
 * @brief Метод обработки заголовка запроса потока HTTP/3
 *
 * @param sid   идентификатор потока QUIC
 * @param name  имя заголовка
 * @param value значение заголовка
 * @param part  часть сообщения
 * @return      результат обработки заголовка
 *
 */
bool awh::server::Websocket::Http3::header(const uint64_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept {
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
 * @brief Метод обработки освобождения очереди отправки соединения
 *
 * @param room объём освободившейся очереди отправки
 *
 */
void awh::server::Websocket::Http3::available(const size_t room) noexcept {
	// Если соединение работает не по протоколу SCTP — освобождение обрабатывает базовый фронт
	if(!this->sctp()){
		// Передаём освобождение очереди базовому фронту
		front_t::available(room);
		// Завершаем обработку
		return;
	}
	// Если досылка уже идёт — повторное освобождение обработает текущий проход
	if(this->_draining)
		// Завершаем обработку без рекурсии в транспорт
		return;
	/**
	 * Перебираем потоки соединения
	 */
	for(auto & stream : this->_streams){
		// Если у потока есть недосланные кадры — досылаем их по готовности соединения
		if(!stream.second.wire.empty() || !stream.second.outbox.empty())
			// Досылаем очередь потока
			this->writable(stream.first, room);
	}
}
/**
 * @brief Метод обработки готовности потока к отправке
 *
 * @param sid  идентификатор потока QUIC
 * @param room объём доступного окна потока
 *
 */
void awh::server::Websocket::Http3::writable(const uint64_t sid, [[maybe_unused]] const size_t room) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние сессии по идентификатору потока
		peer_t * peer = this->state(sid);
		// Если сессия не найдена или досылка уже идёт — досылать нечего
		if((peer == nullptr) || this->_draining)
			// Завершаем обработку
			return;
		// Помечаем текущую досылку
		this->_draining = true;
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Признак прогресса текущего прохода досылки
			bool progressed = false;
			/**
			 * Досылаем до исчерпания прогресса транспорта и парсера
			 */
			for(;;){
				// Сбрасываем признак прогресса текущего прохода досылки
				progressed = false;
				// Если проводный буфер потока не пуст
				if(!peer->wire.empty()){
					// Досылаем накопленные кадры DATA транспортом соединения
					const size_t sent = this->transport(sid, peer->wire.data(), peer->wire.size(), false);
					// Если часть буфера принята
					if((progressed = (sent > 0)))
						// Удаляем принятую часть из проводного буфера
						peer->wire.erase(peer->wire.begin(), peer->wire.begin() + sent);
					// Если буфер опустел и завершение потока было отложено
					if((progressed = (peer->wire.empty() && peer->wirefin))){
						// Снимаем признак отложенного завершения
						peer->wirefin = false;
						// Выдаём признак завершения потока отдельной пустой записью
						this->transport(sid, nullptr, 0, true);
					}
					// Пока проводный буфер не пуст, новые кадры парсеру не отдаём
					if(!peer->wire.empty()){
						// Если транспорт не принял октетов — завершаем обработку до следующей готовности потока
						if(!progressed)
							// Прерываем цикл досылки
							break;
						// Иначе повторяем досылку того же буфера
						continue;
					}
				}
				// Если очередь кадров, не принятых парсером, не пуста
				if(!peer->outbox.empty()){
					// Досылаем накопленные кадры WebSocket парсеру HTTP/3
					const size_t sent = this->_parser.sendData(sid, peer->outbox.data(), peer->outbox.size(), false);
					// Если часть очереди принята
					if((progressed = (sent > 0)))
						// Удаляем принятую часть из очереди
						peer->outbox.erase(peer->outbox.begin(), peer->outbox.begin() + sent);
				}
				// Если прогресса нет — завершаем обработку до следующей готовности потока
				if(!progressed)
					// Прерываем цикл досылки
					break;
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception &) {
			// Снимаем признак текущей досылки перед обработкой ошибки
			this->_draining = false;
			// Пробрасываем ошибку во внешний перехват метода
			throw;
		}
		// Снимаем признак текущей досылки
		this->_draining = false;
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
void awh::server::Websocket::Http3::drop(const uint64_t sid, const uint64_t code) noexcept {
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
void awh::server::Websocket::Http3::close(const uint64_t sid, const uint64_t code, string_view reason) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Отправляем кадр закрытия сессии базовым фронтом
		front_t::close(sid, code, reason);
		// Если состояние потока найдено
		if(this->state(sid) != nullptr)
			// Завершаем поток HTTP/3 пустым DATA с признаком конца
			this->_parser.sendData(sid, nullptr, 0, true);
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
 * @brief Метод обработки данных потока QUIC
 *
 * @param sid  идентификатор потока QUIC
 * @param data данные потока
 * @param fin  признак завершения потока
 *
 */
void awh::server::Websocket::Http3::stream(const uint64_t sid, const string & data, const bool fin) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Кормим парсер HTTP/3 данными потока QUIC
		this->_parser.parse(sid, reinterpret_cast <const uint8_t *> (data.data()), data.size(), fin);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {sid, data, fin}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод отправки кадра WebSocket потоком HTTP/3
 *
 * @param sid     идентификатор потока QUIC
 * @param opcode  код операции кадра
 * @param payload полезная нагрузка кадра
 * @param fin     признак завершающего кадра
 * @return        результат отправки кадра
 *
 */
bool awh::server::Websocket::Http3::sendFrame(const uint64_t sid, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept {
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
			if((result = peer->codec.buffer(&data, size, peer->ctx))){
				// Отправляем кадр полезной нагрузкой DATA потока
				const size_t sent = this->_parser.sendData(sid, data, size, false);
				// Если парсер принял кадр не целиком
				if(sent < size){
					// Сохраняем непринятый парсером хвост для досылки по готовности
					peer->outbox.insert(peer->outbox.end(), data + sent, data + size);
					// Досылаем очередь потока без ожидания сигнала парсера
					this->writable(sid, 0);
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
awh::server::Websocket::Http3::Http3(websocket_t & server, const event::id_t eid) noexcept :
 front_t(server, eid), _draining(false), _uni(3),
 _parser(awh::proto::http::direct_t::REQUEST) {
	// Разрешаем расширенный CONNECT RFC 9220
	proto::http::parser_http3_t::settings_t settings;
	// Включаем протокол расширенного CONNECT
	settings.enableConnectProtocol = true;
	// Применяем параметры SETTINGS соединения
	this->_parser.settings(settings);
	// Переводим парсер в роль соединения, несущего WebSocket поверх расширенного CONNECT
	this->_parser.proto(proto::http::proto_t::WEBSOCKET3);
	// Подписываем парсер на открытие однонаправленных служебных потоков QUIC
	this->_parser.on(proto::http::parser_http3_t::open_callback_t([this]() noexcept -> int64_t {
		// Открываем однонаправленный поток приложения
		const uint64_t sid = this->openStream(true);
		// Если поток открыть не удалось — сообщаем парсеру о повторе позже
		if(sid == proto::quic::connection_t::INVALID_STREAM)
			// Возвращаем отрицательный результат
			return -1;
		// Возвращаем идентификатор открытого потока
		return static_cast <int64_t> (sid);
	}));
	// Подписываем парсер на открытие потока
	this->_parser.on(proto::http::parser_http3_t::begin_callback_t([this](const uint64_t sid) noexcept -> bool {
		// Передаём открытие потока фронту соединения
		return this->begin(sid);
	}));
	// Подписываем парсер на готовность потока к отправке
	this->_parser.on(proto::http::parser_http3_t::writable_callback_t([this](const uint64_t sid, const size_t room) noexcept {
		// Досылаем очередь потока по готовности транспорта
		this->writable(sid, room);
	}));
	// Подписываем парсер на закрытие потока
	this->_parser.on(proto::http::parser_http3_t::close_callback_t([this](const uint64_t sid, const awh::proto::http::parser_http3_t::error_t error) noexcept {
		// Освобождаем состояние закрытого потока
		this->closed(sid, error);
	}));
	// Подписываем парсер на отправку исходящих кадров потока в транспорт QUIC
	this->_parser.on(proto::http::parser_http3_t::write_callback_t([this](const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
		// Выдаём исходящие кадры транспорту QUIC
		this->write(sid, buffer, size, fin);
	}));
	// Подписываем парсер на данные DATA потока
	this->_parser.on(proto::http::parser_http3_t::data_callback_t([this](const uint64_t sid, const void * buffer, const size_t size, const bool endStream) noexcept -> bool {
		// Разбираем кадры WebSocket из полезной нагрузки DATA
		return this->data(sid, buffer, size, endStream);
	}));
	// Подписываем парсер на провайдер запроса потока
	this->_parser.on(proto::http::parser_http3_t::provider_callback_t([this](const uint64_t sid, const awh::proto::http::provider_t * provider, const bool endStream) noexcept -> bool {
		// Переключаем поток на WebSocket по расширенному CONNECT
		return this->provider(sid, provider, endStream);
	}));
	// Подписываем парсер на заголовки запроса потока
	this->_parser.on(proto::http::parser_http3_t::header_callback_t([this](const uint64_t sid, const string_view name, const string_view value, const awh::proto::http::parser_t::part_t part) noexcept -> bool {
		// Собираем заголовки запроса переключения протокола
		return this->header(sid, name, value, part);
	}));
	// Отправляем серверные SETTINGS соединения
	this->_parser.sendSettings();
}

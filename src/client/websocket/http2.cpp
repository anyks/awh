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
 * @brief Реализация протокольного фронта клиента HTTP/2 клиентского фасада WebSocket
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
 * @brief Метод отправки запроса расширенного CONNECT сессии
 *
 * @param peer состояние сессии
 * @return     результат отправки запроса
 *
 */
bool awh::client::Websocket::Http2::sendPeer(peer_t & peer) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Вырабатываем параметры запроса рукопожатия кодеком клиента
		peer.handshake = peer.codec.request(this->_client._subprotocols, vector <string> ());
		// Идентификатор события соединения клиента
		const event::id_t eid = static_cast <event::id_t> (this->_client._id.eid);
		// Полномочия цели запроса из адреса соединения
		const string authority = fmk::format("%s:%u", this->_client._unit->client.getTarget(eid).c_str(), this->_client._unit->client.getTargetPort(eid));
		// Поля заголовков расширенного CONNECT RFC 8441
		vector <proto::http::h2::hpack::field_t> fields;
		// Дописываем псевдо-заголовок метода CONNECT
		fields.emplace_back(":method", "CONNECT");
		// Дописываем псевдо-заголовок полномочий цели
		fields.emplace_back(":authority", authority);
		// Дописываем псевдо-заголовок протокола туннеля
		fields.emplace_back(":protocol", "websocket");
		// Дописываем псевдо-заголовок схемы цели: https для защищённого соединения, http для открытого
		fields.emplace_back(":scheme", (this->_client._id.ctl > 0) ? "https" : "http");
		// Дописываем псевдо-заголовок пути цели
		fields.emplace_back(":path", this->_client._path);
		// Формируем стандартные заголовки запроса
		proto::http::headers_t defaults(make_unique <proto::http::request_t> (proto::http::version_t::HTTP2, proto::http::method_t::CONNECT, this->_client._path));
		// Дополняем запрос стандартными заголовками
		defaults.addDefaultHeaders();
		// Если агент сформирован — добавляем его в поля запроса
		if(defaults.has("User-Agent"))
			// Дописываем заголовок агента
			fields.emplace_back("user-agent", defaults.at("User-Agent"));
		// Если источник запроса задан — добавляем его заголовок
		if(!this->_client._origin.empty())
			// Дописываем заголовок источника запроса
			fields.emplace_back("origin", this->_client._origin);
		// Дописываем ключ запроса рукопожатия
		fields.emplace_back("sec-websocket-key", peer.handshake.key);
		// Дописываем версию протокола WebSocket
		fields.emplace_back("sec-websocket-version", fmk::itoa <uint16_t> (peer.handshake.version, 10));
		// Если подпротоколы предложены
		if(!peer.handshake.subprotocols.empty()){
			// Перечисление предложенных подпротоколов
			string offered = "";
			/**
			 * Перечисляем предложенные подпротоколы через запятую
			 */
			for(size_t item = 0; item < peer.handshake.subprotocols.size(); item++){
				// Разделяем подпротоколы запятой с пробелом
				if(item > 0)
					// Дописываем разделитель перечисления
					offered.append(", ");
				// Дописываем очередной предложенный подпротокол
				offered.append(peer.handshake.subprotocols[item]);
			}
			// Дописываем заголовок предложенных подпротоколов
			fields.emplace_back("sec-websocket-protocol", offered);
		}
		// Если кодек готов к permessage-deflate — добавляем поле расширения в запрос
		if(this->_client._permessage)
			// Дописываем поле предложенного расширения permessage-deflate
			fields.emplace_back("sec-websocket-extensions", peer.codec.offerDeflate());
		// Если это первый запрос соединения — отправляем клиентскую преамбулу и SETTINGS
		if(peer.challenged == 0)
			// Отправляем клиентскую преамбулу и SETTINGS соединения
			this->_parser.sendPreface();
		/**
		 * Перебираем заголовки авторизации для дописывания в запрос
		 */
		for(auto & header : this->credentials(peer))
			// Дописываем очередной заголовок авторизации в запрос
			fields.emplace_back(header.first, header.second);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Схема цели запроса
			const string scheme = ((this->_client._id.ctl > 0) ? "https" : "http");
			// Собираем текст запроса переключения протокола с заголовками
			string dump = fmk::format("CONNECT %s://%s%s HTTP/2\r\n", scheme.c_str(), authority.c_str(), this->_client._path.c_str());
			/**
			 * Перебираем заголовки запроса
			 */
			for(const auto & field : fields)
				// Дописываем очередной заголовок запроса
				dump.append(field.name).append(": ").append(field.value).append("\r\n");
			// Завершаем шапку запроса пустой строкой
			dump.append("\r\n");
			// Выводим запрос переключения протокола в стандартный поток вывода
			this->debug("REQUEST", dump);
		#endif
		// Отправляем HEADERS расширенного CONNECT без завершения потока
		this->_parser.sendHeaders(this->_sid, fields, false);
		// Сообщаем об успешном начале обмена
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
 * @brief Метод отправки исходящих кадров HTTP/2 в сеть
 *
 * @param frame буфер исходящих кадров
 * @param size  размер буфера исходящих кадров
 * @return      количество отправленных октетов
 *
 */
size_t awh::client::Websocket::Http2::written(const void * frame, const size_t size) noexcept {
	// Результат работы функции
	size_t result = 0;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Отправляем исходящие кадры соединению
		result = this->_client.transportSend(frame, size);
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
 * @brief Метод обработки закрытия потока HTTP/2
 *
 * @param sid идентификатор потока
 * @param     код ошибки закрытия
 *
 */
void awh::client::Websocket::Http2::closed(const uint32_t sid, [[maybe_unused]] const proto::http::parser_http2_t::error_t) noexcept {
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
 * @brief Метод обработки данных потока HTTP/2
 *
 * @param sid       идентификатор потока
 * @param buffer    буфер данных DATA
 * @param size      размер буфера данных DATA
 * @param endStream признак завершения потока сервером
 * @return          результат обработки данных
 *
 */
bool awh::client::Websocket::Http2::data(const uint32_t sid, const void * buffer, const size_t size, [[maybe_unused]] const bool endStream) noexcept {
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
				this->parse(sid, *peer, static_cast <const uint8_t *> (buffer), size);
			// Пополняем окно потока принятым объёмом DATA
			this->_parser.sendWindowUpdate(sid, static_cast <uint32_t> (size));
			// Пополняем окно соединения принятым объёмом DATA
			this->_parser.sendWindowUpdate(0, static_cast <uint32_t> (size));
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
 * @brief Метод обработки провайдера ответа потока HTTP/2
 *
 * @param sid       идентификатор потока
 * @param provider  провайдер разобранного ответа
 * @param endStream признак завершения потока сервером
 * @return          результат обработки провайдера
 *
 */
bool awh::client::Websocket::Http2::provider(const uint32_t sid, const proto::http::provider_t * provider, [[maybe_unused]] const bool endStream) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние сессии по идентификатору потока
		peer_t * peer = this->state(sid);
		// Если сессия найдена и провайдер является ответом сервера
		if((result = ((peer != nullptr) && (provider != nullptr) && (provider->direct == proto::http::direct_t::RESPONSE)))){
			// Код состояния ответа расширенного CONNECT
			const uint16_t code = static_cast <const proto::http::response_t *> (provider)->code;
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Сообщение ответа сервера
				string message = static_cast <const proto::http::response_t *> (provider)->message;
				// Если сообщение не задано - берём стандартное по коду ответа
				if(message.empty())
					// Подставляем стандартное сообщение ответа
					message = proto::http::statusMessage(code);
				// Выводим ответ сервера в стандартный поток вывода
				this->debugResponse("HTTP/2", code, message, peer->fields);
			#endif
			// Если сервер вызвал авторизацию и повтор ещё не выполнялся
			if((code == 401) && (peer->challenged < this->_client._authAttempts) && peer->fields.has("www-authenticate")){
				// Увеличиваем счётчик повторных отправок после вызова авторизации
				peer->challenged++;
				// Разбираем вызов авторизации сервера
				peer->authorization.parse(peer->fields.at("www-authenticate"));
				// Завершаем отказавший поток пустым DATA с признаком конца
				this->_parser.sendData(sid, nullptr, 0, true);
				// Запоминаем вызов авторизации для повторного разбора новым потоком
				const string challenge = peer->fields.at("www-authenticate");
				// Выделяем идентификатор потока повторного запроса
				this->_sid = this->_parser.nextStreamId();
				// Открываем состояние сессии повторного потока
				peer_t & retried = this->open(this->_sid, proto::websocket_t::framing_t::STREAM);
				// Готовим учётные данные авторизации повторной сессии
				this->prepare(retried);
				// Переносим в новый поток счётчик повторных отправок после вызова
				retried.challenged = peer->challenged;
				// Разбираем вызов авторизации повторной сессией
				retried.authorization.parse(challenge);
				// Отправляем повторный запрос учётных данных новым потоком
				this->sendPeer(retried);
			// Если сервер ответил успехом и ключ ответа сошёлся
			} else if((code >= 200) && (code < 300) && this->answer(* peer)) {
				// Ставим признак выполненного переключения потока
				peer->upgraded = true;
				// Если функция обратного вызова установлена
				if(this->_client._callback.is("open"))
					// Уведомляем потребителя об открытии сессии
					this->_client._callback.call <void (const uint64_t)> ("open", sid);
			// Если сервер отказал в переключении протокола
			} else {
				// Если функция обратного вызова установлена
				if(this->_client._callback.is("error"))
					// Уведомляем потребителя об отказе переключения протокола
					this->_client._callback.call <void (const uint16_t)> ("error", code);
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
 * @brief Метод обработки заголовка ответа потока HTTP/2
 *
 * @param sid   идентификатор потока
 * @param name  имя заголовка
 * @param value значение заголовка
 * @param part  часть сообщения
 * @return      результат обработки заголовка
 *
 */
bool awh::client::Websocket::Http2::header(const uint32_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние сессии по идентификатору потока
		peer_t * peer = this->state(sid);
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
bool awh::client::Websocket::Http2::start() noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Выделяем идентификатор потока запроса парсером HTTP/2
		this->_sid = this->_parser.nextStreamId();
		// Открываем состояние сессии потока запроса потоковым кадрированием DATA
		peer_t & peer = this->open(this->_sid, proto::websocket_t::framing_t::STREAM);
		// Готовим учётные данные авторизации сессии
		this->prepare(peer);
		// Отправляем запрос расширенного CONNECT сессии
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
void awh::client::Websocket::Http2::read(const uint8_t * buffer, const size_t size) noexcept {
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
void awh::client::Websocket::Http2::writable(const uint64_t sid, [[maybe_unused]] const size_t room) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние сессии по идентификатору потока
		peer_t * peer = this->state(sid);
		// Если сессия найдена и очередь досылки не пуста
		if((peer != nullptr) && !peer->outbox.empty()){
			// Досылаем накопленные кадры WebSocket парсеру HTTP/2
			const size_t sent = this->_parser.sendData(static_cast <uint32_t> (sid), peer->outbox.data(), peer->outbox.size(), false);
			// Если часть очереди принята
			if(sent > 0)
				// Удаляем принятую часть из очереди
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
void awh::client::Websocket::Http2::drop(const uint64_t sid, const uint64_t code) noexcept {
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
void awh::client::Websocket::Http2::close(const uint64_t sid, const uint64_t code, string_view reason) noexcept {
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
bool awh::client::Websocket::Http2::sendFrame(const uint64_t sid, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept {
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
			// Собираем маскированный кадр клиента
			if((result = peer->codec.buffer(&data, size, peer->ctx))){
				// Отправляем кадр полезной нагрузкой DATA потока
				const size_t sent = this->_parser.sendData(static_cast <uint32_t> (sid), data, size, false);
				// Если парсер принял кадр не целиком
				if(sent < size)
					// Сохраняем непринятый парсером хвост для досылки по готовности
					peer->outbox.insert(peer->outbox.end(), data + sent, data + size);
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
 * @param client фасад клиента WebSocket
 *
 */
awh::client::Websocket::Http2::Http2(websocket_t & client) noexcept :
 front_t(client), _sid(0), _parser(awh::proto::http::direct_t::RESPONSE) {
	// Разрешаем расширенный CONNECT RFC 8441
	proto::http::parser_http2_t::settings_t settings;
	// Включаем протокол расширенного CONNECT
	settings.enableConnectProtocol = 1;
	// Применяем параметры SETTINGS соединения
	this->_parser.settings(settings);
	// Переводим парсер в роль соединения, несущего WebSocket поверх расширенного CONNECT
	this->_parser.proto(proto::http::proto_t::WEBSOCKET2);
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
	// Подписываем парсер на провайдер ответа потока
	this->_parser.on(proto::http::parser_http2_t::provider_callback_t([this](const uint32_t sid, const awh::proto::http::provider_t * provider, const bool endStream) noexcept -> bool {
		// Проверяем успешный ответ расширенного CONNECT
		return this->provider(sid, provider, endStream);
	}));
	// Подписываем парсер на заголовки ответа потока
	this->_parser.on(proto::http::parser_http2_t::header_callback_t([this](const uint32_t sid, const string_view name, const string_view value, const awh::proto::http::parser_t::part_t part) noexcept -> bool {
		// Собираем заголовки ответа сервера на запрос переключения
		return this->header(sid, name, value, part);
	}));
}

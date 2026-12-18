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
 * @brief Реализация протокольного фронта клиента HTTP/3 клиентского фасада WebSocket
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
bool awh::client::Websocket::Http3::sctp() const noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Определение протокола SCTP собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Определяем протокол транспорта соединения по идентификатору события
		result = (this->_client.transportProtocol() == event::protocol_t::SCTP);
	#endif
	// Выводим результат
	return result;
}
/**
 * @brief Метод отправки запроса расширенного CONNECT сессии
 *
 * @param peer состояние сессии
 * @return     результат отправки запроса
 *
 */
bool awh::client::Websocket::Http3::sendPeer(peer_t & peer) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Вырабатываем параметры запроса рукопожатия кодеком клиента
		peer.handshake = peer.codec.request(this->_client._subprotocols, vector <string> ());
		// Поля заголовков расширенного CONNECT RFC 9220
		vector <proto::http::h3::qpack::field_t> fields;
		// Идентификатор события соединения клиента
		const event::id_t eid = static_cast <event::id_t> (this->_client._id.eid);
		// Адрес хоста цели запроса из адреса соединения
		const string target = (
			(this->_client._params.protocol == event::protocol_t::QUIC) ?
			this->_client._unit->quic.getTarget(eid) :
			this->_client._unit->client.getTarget(eid)
		);
		// Порт цели запроса из адреса соединения
		const uint16_t port = (
			(this->_client._params.protocol == event::protocol_t::QUIC) ?
			this->_client._unit->quic.getTargetPort(eid) :
			this->_client._unit->client.getTargetPort(eid)
		);
		// Полномочия цели запроса из адреса соединения
		const string authority = fmk::format("%s:%u", target.c_str(), port);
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
		proto::http::headers_t defaults(make_unique <proto::http::request_t> (proto::http::version_t::HTTP3, proto::http::method_t::CONNECT, this->_client._path));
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
			for(size_t item = 0; (item < peer.handshake.subprotocols.size()); item++){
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
		/**
		 * @brief Если кодек готов к permessage-deflate — добавляем поле расширения в запрос
		 *
		 * @note Отправляем клиентские SETTINGS соединения
		 *
		 */
		if(this->_client._permessage)
			// Дописываем поле предложенного расширения permessage-deflate
			fields.emplace_back("sec-websocket-extensions", peer.codec.offerDeflate());
		// Отправляем SETTINGS соединения перед заголовками
		this->_parser.sendSettings();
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
			string dump = fmk::format("CONNECT %s://%s%s HTTP/3\r\n", scheme.c_str(), authority.c_str(), this->_client._path.c_str());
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
 * @brief Метод открытия потока соединения
 *
 * @param uni признак однонаправленного потока
 * @return    идентификатор открытого потока
 *
 */
uint64_t awh::client::Websocket::Http3::openStream(const bool uni) noexcept {
	// Результат работы функции
	uint64_t result = proto::quic::connection_t::INVALID_STREAM;
	// Следующий идентификатор двунаправленного потока клиента
	[[maybe_unused]] const uint64_t bidi = this->_bidi;
	// Следующий идентификатор однонаправленного потока клиента
	[[maybe_unused]] const uint64_t next = this->_uni;
	// Если транспорт несёт потоки нумерацией фасада — поток выдаётся счётчиком
	if(this->sctp() || this->_client.tunnelStreams()){
		/**
		 * Нумерация потоков SCTP собирается лишь на системах с нативным SCTP
		 */
		#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
			// Если запрошен однонаправленный поток клиента
			if(uni){
				// Выдаём идентификатор однонаправленного потока клиента
				result = next;
				// Сдвигаем нумерацию на следующий однонаправленный поток клиента
				this->_uni += 4;
			// Иначе запрошен двунаправленный поток клиента
			} else {
				// Выдаём идентификатор двунаправленного потока клиента
				result = bidi;
				// Сдвигаем нумерацию на следующий двунаправленный поток клиента
				this->_bidi += 4;
			}
		#endif
	// Иначе поток открывает транспорт QUIC
	} else
		// Открываем поток приложения транспортом QUIC
		result = this->_client.open(uni);
	// Выводим результат
	return result;
}
/**
 * @brief Метод обработки закрытия потока HTTP/3
 *
 * @param sid идентификатор потока QUIC
 * @param     код ошибки закрытия
 *
 */
void awh::client::Websocket::Http3::closed(const uint64_t sid, const proto::http::parser_http3_t::error_t) noexcept {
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
void awh::client::Websocket::Http3::write(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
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
 * @brief Метод отправки кадра потока в транспорт соединения
 *
 * @param sid    идентификатор потока
 * @param buffer буфер исходящих кадров
 * @param size   размер буфера исходящих кадров
 * @param fin    признак завершения потока
 * @return       количество октетов, принятых транспортом
 *
 */
size_t awh::client::Websocket::Http3::transport(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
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
				net::sctp::minfo_t info = this->_client._unit->client.messageInfo(this->_client._id.eid);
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
						sent = this->_client._unit->client.send(this->_client._id.eid, cursor, chunk, info, true);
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
			}
		#endif
	// Иначе кадр уходит потоком транспорта QUIC
	} else
		// Отправляем кадр потоку транспортом QUIC
		result = this->_client.transportSend(sid, buffer, size, fin);
	// Выводим результат
	return result;
}
/**
 * @brief Метод обработки данных потока HTTP/3
 *
 * @param sid       идентификатор потока QUIC
 * @param buffer    буфер данных DATA
 * @param size      размер буфера данных DATA
 * @param endStream признак завершения потока сервером
 * @return          результат обработки данных
 *
 */
bool awh::client::Websocket::Http3::data(const uint64_t sid, const void * buffer, const size_t size, [[maybe_unused]] const bool endStream) noexcept {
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
 * @brief Метод обработки провайдера ответа потока HTTP/3
 *
 * @param sid       идентификатор потока QUIC
 * @param provider  провайдер разобранного ответа
 * @param endStream признак завершения потока сервером
 * @return          результат обработки провайдера
 *
 */
bool awh::client::Websocket::Http3::provider(const uint64_t sid, const proto::http::provider_t * provider, [[maybe_unused]] const bool endStream) noexcept {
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
				this->debugResponse("HTTP/3", code, message, peer->fields);
			#endif
			// Если сервер вызвал авторизацию и повтор ещё не выполнялся
			if((code == 401) && (peer->challenged < this->_client._authAttempts) && peer->fields.has("www-authenticate")){
				// Помечаем сессию повторной отправкой после вызова авторизации
				peer->challenged++;
				// Разбираем вызов авторизации сервера
				peer->authorization.parse(peer->fields.at("www-authenticate"));
				// Завершаем отказавший поток пустым DATA с признаком конца
				this->_parser.sendData(sid, nullptr, 0, true);
				// Запоминаем вызов авторизации для повторного разбора новым потоком
				const string challenge = peer->fields.at("www-authenticate");
				// Открываем двунаправленный поток повторного запроса
				this->_sid = this->openStream(false);
				// Если поток повторного запроса открыть не удалось
				if(this->_sid == proto::quic::connection_t::INVALID_STREAM)
					// Выходим из метода — повторный запрос невозможен
					return result;
				// Открываем состояние сессии повторного потока
				peer_t & retried = this->open(this->_sid, proto::websocket_t::framing_t::STREAM);
				// Готовим учётные данные авторизации повторной сессии
				this->prepare(retried);
				// Переносим в новый поток признак повторной отправки после вызова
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
				// Будим очередь потока без ожидания освобождения очереди
				this->writable(sid, 0);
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
 * @brief Метод обработки заголовка ответа потока HTTP/3
 *
 * @param sid   идентификатор потока QUIC
 * @param name  имя заголовка
 * @param value значение заголовка
 * @param part  часть сообщения
 * @return      результат обработки заголовка
 *
 */
bool awh::client::Websocket::Http3::header(const uint64_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept {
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
bool awh::client::Websocket::Http3::start() noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Открываем двунаправленный поток запроса
		this->_sid = this->openStream(false);
		// Если поток открыть не удалось
		if(this->_sid == proto::quic::connection_t::INVALID_STREAM)
			// Завершаем обработку отказом
			return result;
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
 * @brief Метод обработки освобождения очереди отправки соединения
 *
 * @param room объём освободившейся очереди отправки
 *
 */
void awh::client::Websocket::Http3::available(const size_t room) noexcept {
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
void awh::client::Websocket::Http3::writable(const uint64_t sid, [[maybe_unused]] const size_t room) noexcept {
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
 * @param sid  идентификатор потока QUIC
 * @param code код закрытия соединения
 *
 */
void awh::client::Websocket::Http3::drop(const uint64_t sid, const uint64_t code) noexcept {
	// Завершаем поток ответным кадром закрытия и признаком конца DATA
	this->close(sid, code, "");
}
/**
 * @brief Метод закрытия сессии кадром закрытия
 *
 * @param sid    идентификатор потока QUIC
 * @param code   код закрытия соединения
 * @param reason причина закрытия соединения
 *
 */
void awh::client::Websocket::Http3::close(const uint64_t sid, const uint64_t code, string_view reason) noexcept {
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
void awh::client::Websocket::Http3::stream(const uint64_t sid, const string & data, const bool fin) noexcept {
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
bool awh::client::Websocket::Http3::sendFrame(const uint64_t sid, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept {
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
 * @param client фасад клиента WebSocket
 *
 */
awh::client::Websocket::Http3::Http3(websocket_t & client) noexcept :
 front_t(client), _draining(false),
 _uni(2), _sid(proto::quic::connection_t::INVALID_STREAM),
 _bidi(0), _parser(awh::proto::http::direct_t::RESPONSE) {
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
	// Подписываем парсер на готовность потока к отправке
	this->_parser.on(proto::http::parser_http3_t::writable_callback_t([this](const uint64_t sid, const size_t room) noexcept {
		// Досылаем очередь потока по готовности транспорта
		this->writable(sid, room);
	}));
	// Подписываем парсер на закрытие потока
	this->_parser.on(proto::http::parser_http3_t::close_callback_t([this](const uint64_t sid, const proto::http::parser_http3_t::error_t error) noexcept {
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
	// Подписываем парсер на провайдер ответа потока
	this->_parser.on(proto::http::parser_http3_t::provider_callback_t([this](const uint64_t sid, const awh::proto::http::provider_t * provider, const bool endStream) noexcept -> bool {
		// Проверяем успешный ответ расширенного CONNECT
		return this->provider(sid, provider, endStream);
	}));
	// Подписываем парсер на заголовки ответа потока
	this->_parser.on(proto::http::parser_http3_t::header_callback_t([this](const uint64_t sid, const string_view name, const string_view value, const awh::proto::http::parser_t::part_t part) noexcept -> bool {
		// Собираем заголовки ответа сервера на запрос переключения
		return this->header(sid, name, value, part);
	}));
}

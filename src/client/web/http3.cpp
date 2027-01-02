/**
 * @file http3.cpp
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
 * @brief Реализация протокольного фронта клиента HTTP/3 клиентского фасада WEB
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
bool awh::client::Web::Http3::sctp() const noexcept {
	// Признак работы по протоколу SCTP
	bool result = false;
	/**
	 * Определение протокола SCTP собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Определяем протокол транспорта соединения по идентификатору события
		result = (this->_client.transportProtocol() == event::protocol_t::SCTP);
	#endif
	// Выводим признак работы по протоколу SCTP
	return result;
}
/**
 * @brief Метод создания парсера HTTP/3 и назначения его коллбэков
 *
 */
void awh::client::Web::Http3::prepareParser() noexcept {
	// Создаём новый парсер HTTP/3 с чистым состоянием соединения
	this->_parser = make_unique <proto::http::parser_http3_t> (proto::http::direct_t::RESPONSE);
	// Подписываем парсер на открытие однонаправленных служебных потоков QUIC
	this->_parser->on(proto::http::parser_http3_t::open_callback_t([this]() noexcept -> int64_t {
		// Открываем однонаправленный поток приложения
		const uint64_t sid = this->openStream(true);
		// Если поток открыть не удалось — сообщаем парсеру о повторе позже
		if(sid == proto::quic::connection_t::INVALID_STREAM){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Failed to open unidirectional HTTP/3 stream", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем предупреждение в лог
				log::print("Failed to open unidirectional HTTP/3 stream", log::flag_t::WARNING);
			#endif
			// Возвращаем отрицательный результат
			return -1;
		}
		// Возвращаем идентификатор открытого потока
		return static_cast <int64_t> (sid);
	}));
	// Подписываем парсер на готовность потока к отправке
	this->_parser->on(proto::http::parser_http3_t::writable_callback_t([this](const uint64_t sid, const size_t room) noexcept {
		// Досылаем очередь потока по готовности окна
		this->writable(sid, room);
	}));
	// Подписываем парсер на отправку исходящих октетов потока в транспорт QUIC
	this->_parser->on(proto::http::parser_http3_t::write_callback_t([this](const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
		// Выдаём исходящие октеты потоку транспорта QUIC
		this->write(sid, buffer, size, fin);
	}));
	// Подписываем парсер на данные DATA потока
	this->_parser->on(proto::http::parser_http3_t::data_callback_t([this](const uint64_t sid, const void * buffer, const size_t size, const bool endStream) noexcept -> bool {
		// Обрабатываем фрагмент тела ответа сервера
		return this->data(this->route(sid), buffer, size, endStream);
	}));
	// Подписываем парсер на провайдер ответа потока
	this->_parser->on(proto::http::parser_http3_t::provider_callback_t([this](const uint64_t sid, const proto::http::provider_t * provider, const bool endStream) noexcept -> bool {
		// Обрабатываем провайдер ответа сервера
		return this->provider(this->route(sid), provider, endStream);
	}));
	// Подписываем парсер на фазы разбора сообщения
	this->_parser->on(proto::http::parser_http3_t::phase_callback_t([this](const uint64_t sid, const proto::http::parser_t::phase_t phase, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Обрабатываем фазу разбора ответа сервера
		return this->phase(this->route(sid), phase, part);
	}));
	// Подписываем парсер на заголовки и трейлеры потока
	this->_parser->on(proto::http::parser_http3_t::header_callback_t([this](const uint64_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Обрабатываем заголовок или трейлер ответа сервера
		return this->header(this->route(sid), name, value, part);
	}));
	// Подписываем парсер на закрытие потока
	this->_parser->on(proto::http::parser_http3_t::close_callback_t([](const uint64_t sid, const proto::http::parser_http3_t::error_t error) noexcept {
		// Если поток закрыт с ошибкой - сообщаем об ошибке
		if(error != proto::http::parser_http3_t::error_t::H3_NO_ERROR){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("HTTP/3 stream %llu closed with error %llu", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, static_cast <unsigned long long> (sid), static_cast <unsigned long long> (error));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем предупреждение в лог
				log::print("HTTP/3 stream %llu closed with error %llu", log::flag_t::WARNING, static_cast <unsigned long long> (sid), static_cast <unsigned long long> (error));
			#endif
		}
	}));
}

/**
 * @brief Метод выделения идентификатора нового запроса
 *
 * @return идентификатор потока запроса
 *
 */
uint64_t awh::client::Web::Http3::allocate() noexcept {
	// Выдаём очередной идентификатор запроса
	return (++this->_nextRid);
}
/**
 * @brief Метод открытия потока соединения
 *
 * @param uni признак однонаправленного потока
 * @return    идентификатор открытого потока
 *
 */
uint64_t awh::client::Web::Http3::openStream(const bool uni) noexcept {
	// Результат работы функции
	uint64_t result = proto::quic::connection_t::INVALID_STREAM;
	// Следующий идентификатор однонаправленного потока клиента
	[[maybe_unused]] const uint64_t next = this->_uni;
	// Следующий идентификатор двунаправленного потока клиента
	[[maybe_unused]] const uint64_t bidi = this->_bidi;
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
 * @brief Метод обработки исходящих октетов потока HTTP/3
 *
 * @param sid    идентификатор потока
 * @param buffer буфер октетов
 * @param size   размер буфера октетов
 * @param fin    признак завершения потока
 *
 */
void awh::client::Web::Http3::write(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние запроса по идентификатору потока
		state_t * current = this->state(this->route(sid));
		// Если состояние найдено и прежние октеты ещё не приняты транспортом
		if((current != nullptr) && !current->wire.empty()){
			// Если кадр несёт октеты
			if(size > 0)
				// Дописываем октеты кадра в проводный буфер потока
				current->wire.insert(current->wire.end(), static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
			// Если кадр завершает поток — завершение откладывается до досылки буфера
			if(fin)
				// Помечаем отложенное завершение потока
				current->wirefin = true;
			// Завершаем обработку без нарушения порядка кадров
			return;
		}
		// Отправляем кадр потоку транспортом соединения
		const size_t sent = this->transport(sid, buffer, size, false);
		// Если состояние найдено и транспорт принял не весь кадр
		if((current != nullptr) && (sent < size))
			// Сохраняем непринятый остаток кадра в проводном буфере
			current->wire.insert(current->wire.end(), static_cast <const uint8_t *> (buffer) + sent, static_cast <const uint8_t *> (buffer) + size);
		// Если кадр завершает поток
		if(fin){
			// Если кадр принят целиком
			if(sent == size)
				// Выдаём признак завершения потока отдельной пустой записью
				this->transport(sid, nullptr, 0, true);
			// Иначе завершение откладывается до опустошения проводного буфера
			else if(current != nullptr)
				// Помечаем отложенное завершение потока
				current->wirefin = true;
		}
		// Если состояние найдено и досылка не идёт — досылаем проводный буфер и очередь потока
		if((current != nullptr) && !this->_draining)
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
 * @brief Метод отправки октетов потока в транспорт
 *
 * @param sid    идентификатор потока
 * @param buffer буфер октетов
 * @param size   размер буфера октетов
 * @param fin    признак завершения потока
 * @return       количество принятых октетов
 *
 */
size_t awh::client::Web::Http3::transport(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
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
			// Если поток завершается — отправляем маркер завершения отдельной записью
			} else if(fin) {
				// Получаем метаданные сообщения SCTP соединения
				net::sctp::minfo_t info = this->_client._unit->client.messageInfo(this->_client._id.eid);
				// Устанавливаем номер потока SCTP по идентификатору потока HTTP/3
				info.num = static_cast <uint16_t> (sid);
				// Помечаем запись как маркер завершения потока HTTP/3
				info.ppid = net::sctp::ppid_t::WEBRTC_BIN;
				// Октет-заглушка маркера завершения потока
				const uint8_t marker = 0;
				// Отправляем маркер завершения потока отдельной записью SCTP
				this->_client._unit->client.send(this->_client._id.eid, &marker, sizeof(marker), info, true);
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
 * @brief Метод назначения вытягивающего источника тела запроса
 *
 * @param state состояние запроса
 * @return      результат назначения
 *
 */
bool awh::client::Web::Http3::sourceImpl(state_t & state) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Идентификатор потока запроса
		const uint64_t sid = state.stream;
		// Устанавливаем вытягивающий источник тела в парсер HTTP/3
		this->_parser->dataSource(sid, [this, sid]([[maybe_unused]] const uint64_t id, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
			// Ищем состояние запроса источника
			state_t * current = this->state(this->route(sid));
			// Если состояние и источник найдены - запрашиваем данные тела
			if((current != nullptr) && current->hasSource && current->source)
				// Выдаём данные тела из вытягивающего источника
				return current->source(buffer, cap, eof);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Request body source is not available for HTTP/3 stream ID=%llu", __PRETTY_FUNCTION__, {sid}, log::flag_t::WARNING, static_cast <unsigned long long> (sid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Request body source is not available for HTTP/3 stream ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (sid));
			#endif
			// Выводим отказ вытягивания
			return -1;
		});
		// Выводим успешный результат назначения
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to assign request body source for request ID=%llu: %s", __PRETTY_FUNCTION__, {state.rid}, log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to assign request body source for request ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		#endif
		// Выводим отказ назначения
		return false;
	}
}
/**
 * @brief Метод отправки заголовков запроса
 *
 * @param state     состояние запроса
 * @param endStream признак завершения запроса
 * @return          результат отправки
 *
 */
bool awh::client::Web::Http3::sendHeadersImpl(state_t & state, const bool endStream) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Устанавливаем версию HTTP запроса
		state.request->version = proto::http::version_t::HTTP3;
		// Обновляем провайдер заголовков под фактическую версию протокола
		state.requestHeaders.provider(state.request.get());
		// Если запрос ещё не привязан к транспортному потоку - открываем поток
		if(!state.streamBound){
			// Открываем двунаправленный поток запроса
			const uint64_t sid = this->openStream(false);
			// Без корректного потока запрос отправить нельзя
			if(sid == proto::quic::connection_t::INVALID_STREAM){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Failed to open HTTP/3 stream for request ID=%llu", __PRETTY_FUNCTION__, {state.rid, endStream}, log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Failed to open HTTP/3 stream for request ID=%llu", log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid));
				#endif
				// Выводим отказ отправки
				return false;
			}
			// Запоминаем идентификатор транспортного потока
			state.stream = sid;
			// Помечаем привязку к транспортному потоку выполненной
			state.streamBound = true;
			// Запоминаем соответствие потока запросу
			this->_routes[sid] = state.rid;
		}
		// Схема запроса из адреса либо по защищённости соединения
		const string scheme = (state.uri.scheme().empty() ? ((this->_client._id.ctl > 0) ? "https" : "http") : state.uri.scheme());
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим запрос в стандартный поток вывода
			this->debugRequest(state);
		#endif
		// Отправляем заголовки запроса потоком HTTP/3
		this->_parser->sendHeaders(state.stream, state.requestHeaders, endStream, scheme);
		// Досылаем октеты потока
		this->writable(state.stream, 0);
		// Выводим успешный результат отправки
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to send request headers of request ID=%llu: %s", __PRETTY_FUNCTION__, {state.rid, endStream}, log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to send request headers of request ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		#endif
		// Выводим отказ отправки
		return false;
	}
}
/**
 * @brief Метод отправки трейлеров запроса
 *
 * @param state    состояние запроса
 * @param trailers трейлеры запроса
 * @return         результат отправки
 *
 */
bool awh::client::Web::Http3::sendTrailersImpl(state_t & state, const proto::http::headers_t & trailers) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим трейлеры запроса в стандартный поток вывода
			this->debugHeaders("REQUEST TRAILERS", trailers);
		#endif
		// Отправляем трейлеры запроса с завершением потока
		this->_parser->sendHeaders(state.stream, trailers, true);
		// Досылаем октеты потока
		this->writable(state.stream, 0);
		// Выводим успешный результат отправки
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to send request trailers of request ID=%llu: %s", __PRETTY_FUNCTION__, {state.rid}, log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to send request trailers of request ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		#endif
		// Выводим отказ отправки
		return false;
	}
}
/**
 * @brief Метод отправки фрагмента тела запроса
 *
 * @param state     состояние запроса
 * @param buffer    буфер фрагмента тела
 * @param size      размер фрагмента тела
 * @param endStream признак завершения запроса
 * @return          количество октетов, принятых парсером
 *
 */
size_t awh::client::Web::Http3::sendDataImpl(state_t & state, const void * buffer, const size_t size, const bool endStream) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим тело запроса в стандартный поток вывода
			this->debugRequestBody(buffer, size);
		#endif
		// Отправляем фрагмент тела запроса потоком HTTP/3
		const size_t accepted = this->_parser->sendData(state.stream, buffer, size, endStream);
		// Досылаем октеты потока
		this->writable(state.stream, 0);
		// Выводим количество принятых парсером октетов
		return accepted;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to send request body of request ID=%llu: %s", __PRETTY_FUNCTION__, {state.rid, buffer, size, endStream}, log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to send request body of request ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		#endif
		// Выводим отказ отправки
		return 0;
	}
}
/**
 * @brief Метод начала обмена по протоколу фронта
 *
 * @return результат начала обмена
 *
 */
bool awh::client::Web::Http3::start() noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Отправляем SETTINGS соединения HTTP/3
		this->_parser->sendSettings();
		// Выводим успешный результат начала обмена
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to start HTTP/3 exchange: %s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to start HTTP/3 exchange: %s", log::flag_t::CRITICAL, error.what());
		#endif
		// Выводим отказ начала обмена
		return false;
	}
}
/**
 * @brief Метод подготовки фронта HTTP/3 к работе поверх нового соединения
 *
 */
void awh::client::Web::Http3::reconnect() noexcept {
	// Сбрасываем транспортное состояние базового фронта
	front_t::reconnect();
	// Сбрасываем счётчик однонаправленных потоков SCTP
	this->_uni = 2;
	// Сбрасываем счётчик двунаправленных потоков SCTP
	this->_bidi = 0;
	// Создаём новый парсер HTTP/3 с чистым состоянием соединения и коллбэками
	this->prepareParser();
}
/**
 * @brief Метод отправки PING
 *
 * @param token токен проверки
 * @return      признак постановки PING в отправку
 *
 */
bool awh::client::Web::Http3::ping(const uint64_t token) noexcept {
	// PING HTTP/3 выполняется через QUIC PING только поверх QUIC
	if(this->_client._params.protocol != event::protocol_t::QUIC){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("PING over HTTP/3 is supported only over QUIC transport", __PRETTY_FUNCTION__, {token}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем предупреждение в лог
			log::print("PING over HTTP/3 is supported only over QUIC transport", log::flag_t::WARNING);
		#endif
		// Выводим отказ отправки PING
		return false;
	}
	// Отправляем QUIC PING соединения
	const bool result = this->_client._unit->quic.ping(token);
	// Если QUIC PING не поставлен в очередь - сообщаем об ошибке
	if(!result){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to queue QUIC PING for token %llu", __PRETTY_FUNCTION__, {token}, log::flag_t::WARNING, static_cast <unsigned long long> (token));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем предупреждение в лог
			log::print("Failed to queue QUIC PING for token %llu", log::flag_t::WARNING, static_cast <unsigned long long> (token));
		#endif
	}
	// Выводим результат отправки PING
	return result;
}
/**
 * @brief Метод обработки освобождения очереди отправки соединения
 *
 * @param room объём освободившейся очереди отправки
 *
 */
void awh::client::Web::Http3::available(const size_t room) noexcept {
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
	for(auto & item : this->_requests){
		// Если у потока есть недосланные октеты — досылаем их по готовности соединения
		if(item.second->streamBound && (!item.second->wire.empty() || !item.second->pending.empty()))
			// Досылаем очередь потока
			this->writable(item.second->stream, room);
	}
}
/**
 * @brief Метод обработки получения октетов соединения
 *
 * @param buffer буфер входящих октетов
 * @param size   размер буфера входящих октетов
 *
 */
void awh::client::Web::Http3::read([[maybe_unused]] const uint8_t * buffer, [[maybe_unused]] const size_t size) noexcept {}
/**
 * @brief Метод обработки готовности потока к отправке
 *
 * @param sid  идентификатор потока
 * @param room объём доступного окна потока
 *
 */
void awh::client::Web::Http3::writable(const uint64_t sid, [[maybe_unused]] const size_t room) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние запроса по идентификатору потока
		state_t * current = this->state(this->route(sid));
		// Если состояние не найдено или досылка уже идёт — досылать нечего
		if((current == nullptr) || this->_draining)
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
				if(!current->wire.empty()){
					// Досылаем накопленные октеты потока транспортом соединения
					const size_t sent = this->transport(sid, current->wire.data(), current->wire.size(), false);
					// Если часть буфера принята - учитываем её
					if((progressed = (sent > 0)))
						// Удаляем принятую часть из проводного буфера
						current->wire.erase(current->wire.begin(), current->wire.begin() + sent);
					// Если буфер опустел и завершение потока было отложено
					if((progressed = (current->wire.empty() && current->wirefin))){
						// Снимаем признак отложенного завершения
						current->wirefin = false;
						// Выдаём признак завершения потока отдельной пустой записью
						this->transport(sid, nullptr, 0, true);
					}
					// Пока проводный буфер не пуст, новые кадры парсеру не отдаём
					if(!current->wire.empty()){
						// Если транспорт не принял октетов — завершаем обработку до следующей готовности потока
						if(!progressed)
							// Прерываем цикл досылки
							break;
						// Иначе повторяем досылку того же буфера
						continue;
					}
				}
				// Если очередь тела запроса не пуста
				if(!current->pending.empty()){
					// Досылаем очередь тела запроса в парсер HTTP/3
					const size_t before = current->pending.size() - current->pendingOffset;
					// Досылаем данные тела запроса
					this->flushData(*current);
					// Проверяем прогресс досылки тела
					progressed = ((current->pending.size() - current->pendingOffset) < before);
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
		// Если коллбэк готовности установлен
		if(this->_client._callback.is("writable"))
			// Уведомляем потребителя о готовности к отправке
			this->_client._callback.call <void (const uint64_t)> ("writable", current->rid);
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
 * @brief Метод обработки данных потока QUIC
 *
 * @param sid  идентификатор потока
 * @param data данные потока
 * @param fin  признак завершения потока
 *
 */
void awh::client::Web::Http3::stream(const uint64_t sid, const string & data, const bool fin) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Кормим парсер HTTP/3 данными потока QUIC
		this->_parser->parse(sid, reinterpret_cast <const uint8_t *> (data.data()), data.size(), fin);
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
 * @brief Конструктор класса протокольного фронта соединения HTTP/3
 *
 * @param client фасад клиента WEB
 *
 */
awh::client::Web::Http3::Http3(web_t & client) noexcept :
 front_t(client), _draining(false), _uni(2), _bidi(0), _parser(nullptr) {
	// Создаём парсер HTTP/3 и назначаем его коллбэки
	this->prepareParser();
}
/**
 * @brief Деструктор класса протокольного фронта соединения HTTP/3
 *
 */
awh::client::Web::Http3::~Http3() noexcept = default;

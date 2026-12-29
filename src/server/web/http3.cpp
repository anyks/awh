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
 * @brief Реализация протокольного фронта сервера HTTP/3 серверного фасада WEB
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
 * @return признак работы по протоколу SCTP
 *
 */
bool awh::server::Web::Http3::sctp() const noexcept {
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
uint64_t awh::server::Web::Http3::openStream(const bool uni) noexcept {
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
 * @brief Метод обработки исходящих октетов потока HTTP/3
 *
 * @param sid    идентификатор потока
 * @param buffer буфер октетов
 * @param size   размер буфера октетов
 * @param fin    признак завершения потока
 *
 */
void awh::server::Web::Http3::write(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние запроса по идентификатору потока
		state_t * current = this->state(sid);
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
size_t awh::server::Web::Http3::transport(const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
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
 * @brief Метод назначения вытягивающего источника тела ответа
 *
 * @param state состояние запроса
 * @return      результат назначения
 *
 */
bool awh::server::Web::Http3::sourceImpl(state_t & state) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Идентификатор потока запроса
		const uint64_t sid = state.sid;
		// Идентификатор состояния запроса
		const uint64_t rid = state.sid;
		// Устанавливаем вытягивающий источник тела в парсер HTTP/3
		this->_parser.dataSource(sid, [this, rid](const uint64_t, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
			// Ищем состояние запроса источника
			state_t * current = this->state(rid);
			// Если состояние и источник найдены - запрашиваем данные тела
			if((current != nullptr) && current->hasSource && current->source)
				// Выдаём данные тела из вытягивающего источника
				return current->source(buffer, cap, eof);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Response body source is not available for HTTP/3 stream ID=%llu", __PRETTY_FUNCTION__, {rid}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Response body source is not available for HTTP/3 stream ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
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
			log::debug("Failed to assign response body source for stream ID=%llu: %s", __PRETTY_FUNCTION__, {state.sid}, log::flag_t::CRITICAL, static_cast <unsigned long long> (state.sid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to assign response body source for stream ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (state.sid), error.what());
		#endif
		// Выводим отказ назначения
		return false;
	}
}
/**
 * @brief Метод отправки трейлеров ответа
 *
 * @param sid      идентификатор потока
 * @param trailers трейлеры ответа
 * @return         результат отправки
 *
 */
bool awh::server::Web::Http3::sendTrailersImpl(const uint64_t sid, const proto::http::headers_t & trailers) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим трейлеры ответа в стандартный поток вывода
			this->debugHeaders("RESPONSE TRAILERS", trailers);
		#endif
		// Отправляем трейлеры ответа с завершением потока
		this->_parser.sendHeaders(sid, trailers, true);
		// Досылаем октеты потока
		this->writable(sid, 0);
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
			log::debug("Failed to send response trailers for stream ID=%llu: %s", __PRETTY_FUNCTION__, {sid}, log::flag_t::CRITICAL, static_cast <unsigned long long> (sid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to send response trailers for stream ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (sid), error.what());
		#endif
		// Выводим отказ отправки
		return false;
	}
}
/**
 * @brief Метод отправки заголовков ответа
 *
 * @param sid       идентификатор потока
 * @param headers   заголовки ответа
 * @param endStream признак завершения ответа
 * @return          результат отправки
 *
 */
bool awh::server::Web::Http3::sendHeadersImpl(const uint64_t sid, const proto::http::headers_t & headers, const bool endStream) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Схема запроса по защищённости соединения
		const string scheme = ((this->_server._id.cts > 0) ? "https" : "http");
		// Отправляем заголовки ответа потоком HTTP/3
		this->_parser.sendHeaders(sid, headers, endStream, scheme);
		// Досылаем октеты потока
		this->writable(sid, 0);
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
			log::debug("Failed to send response headers for stream ID=%llu: %s", __PRETTY_FUNCTION__, {sid, endStream}, log::flag_t::CRITICAL, static_cast <unsigned long long> (sid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to send response headers for stream ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (sid), error.what());
		#endif
		// Выводим отказ отправки
		return false;
	}
}
/**
 * @brief Метод отправки фрагмента тела ответа
 *
 * @param sid       идентификатор потока
 * @param buffer    буфер фрагмента тела
 * @param size      размер фрагмента тела
 * @param endStream признак завершения ответа
 * @return          количество октетов, принятых парсером
 *
 */
size_t awh::server::Web::Http3::sendDataImpl(const uint64_t sid, const void * buffer, const size_t size, const bool endStream) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим тело ответа в стандартный поток вывода
			this->debugResponseBody(buffer, size);
		#endif
		// Отправляем фрагмент тела ответа потоком HTTP/3
		const size_t accepted = this->_parser.sendData(sid, buffer, size, endStream);
		// Досылаем октеты потока
		this->writable(sid, 0);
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
			log::debug("Failed to send response body for stream ID=%llu: %s", __PRETTY_FUNCTION__, {sid, buffer, size, endStream}, log::flag_t::CRITICAL, static_cast <unsigned long long> (sid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to send response body for stream ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (sid), error.what());
		#endif
		// Выводим отказ отправки
		return 0;
	}
}
/**
 * @brief Метод обработки освобождения очереди отправки соединения
 *
 * @param room объём освободившейся очереди отправки
 *
 */
void awh::server::Web::Http3::available(const size_t room) noexcept {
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
	for(auto & item : this->_streams){
		// Если у потока есть недосланные октеты — досылаем их по готовности соединения
		if(!item.second->wire.empty() || !item.second->pending.empty())
			// Досылаем очередь потока
			this->writable(item.first, room);
	}
}
/**
 * @brief Метод обработки получения октетов соединения
 *
 * @param buffer буфер входящих октетов
 * @param size   размер буфера входящих октетов
 *
 */
void awh::server::Web::Http3::read([[maybe_unused]] const uint8_t * buffer, [[maybe_unused]] const size_t size) noexcept {}
/**
 * @brief Метод обработки готовности потока к отправке
 *
 * @param sid  идентификатор потока
 * @param room объём доступного окна потока
 *
 */
void awh::server::Web::Http3::writable(const uint64_t sid, [[maybe_unused]] const size_t room) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние запроса по идентификатору потока
		state_t * current = this->state(sid);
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
					// Пока проводный буфер не пуст, новые данные парсеру не отдаём
					if(!current->wire.empty()){
						// Если транспорт не принял октетов — завершаем обработку до следующей готовности потока
						if(!progressed)
							// Прерываем цикл досылки
							break;
						// Иначе повторяем досылку того же буфера
						continue;
					}
				}
				// Если очередь тела ответа не пуста
				if(!current->pending.empty()){
					// Размер очереди тела до досылки
					const size_t before = current->pending.size() - current->pendingOffset;
					// Досылаем данные тела ответа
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
		if(this->_server._callback.is("writable"))
			// Уведомляем потребителя о готовности к отправке
			this->_server._callback.call <void (const event::id_t, const uint64_t)> ("writable", this->_eid, sid);
		// Если поток переключён на внешний протокол - уведомляем его
		if(current->upgraded)
			// Уведомляем внешний обработчик о готовности потока к записи
			this->_server.upgradeWritable(this->_eid, sid);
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
void awh::server::Web::Http3::stream(const uint64_t sid, const string & data, const bool fin) noexcept {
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
 * @brief Метод отправки PING
 *
 * @param token токен проверки
 * @return      признак постановки PING в отправку
 *
 */
bool awh::server::Web::Http3::ping(const uint64_t token) noexcept {
	// PING HTTP/3 выполняется через QUIC PING только поверх QUIC
	if(this->_server._params.protocol != event::protocol_t::QUIC){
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
	const bool result = this->_server._unit->quic.ping(this->_eid, token);
	// Если QUIC PING не поставлен в очередь - сообщаем об ошибке
	if(!result){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to queue QUIC PING for stream token %llu on event %u", __PRETTY_FUNCTION__, {token}, log::flag_t::WARNING, static_cast <unsigned long long> (token), static_cast <uint32_t> (this->_eid));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем предупреждение в лог
			log::print("Failed to queue QUIC PING for stream token %llu on event %u", log::flag_t::WARNING, static_cast <unsigned long long> (token), static_cast <uint32_t> (this->_eid));
		#endif
	}
	// Выводим результат отправки PING
	return result;
}
/**
 * @brief Метод закрытия соединения фронта
 *
 * @param code   код закрытия
 * @param reason причина закрытия
 *
 */
void awh::server::Web::Http3::close([[maybe_unused]] const uint64_t code, [[maybe_unused]] string_view reason) noexcept {}
/**
 * @brief Конструктор класса "Http3"
 *
 * @param server фасад сервера WEB
 * @param eid    идентификатор события соединения
 *
 */
awh::server::Web::Http3::Http3(web_t & server, const event::id_t eid) noexcept :
 front_t(server, eid), _draining(false), _uni(3),
 _parser(proto::http::direct_t::REQUEST) {
	// Разрешаем расширенный CONNECT RFC 9220
	proto::http::parser_http3_t::settings_t settings;
	// Включаем протокол расширенного CONNECT
	settings.enableConnectProtocol = true;
	// Применяем параметры SETTINGS соединения
	this->_parser.settings(settings);
	// Подписываем парсер на открытие однонаправленных служебных потоков QUIC
	this->_parser.on(proto::http::parser_http3_t::open_callback_t([this]() noexcept -> int64_t {
		// Открываем однонаправленный поток приложения
		const uint64_t sid = this->openStream(true);
		// Если поток открыть не удалось — сообщаем парсеру о повторе позже
		if(sid == proto::quic::connection_t::INVALID_STREAM){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Failed to open unidirectional HTTP/3 stream", __PRETTY_FUNCTION__, {eid}, log::flag_t::WARNING);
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
	// Подписываем парсер на открытие потока запроса
	this->_parser.on(proto::http::parser_http3_t::begin_callback_t([this](const uint64_t sid) noexcept -> bool {
		// Заводим состояние нового запроса потока
		this->create(sid);
		// Продолжаем разбор запроса
		return true;
	}));
	// Подписываем парсер на готовность потока к отправке
	this->_parser.on(proto::http::parser_http3_t::writable_callback_t([this](const uint64_t sid, const size_t room) noexcept {
		// Досылаем очередь потока по готовности окна
		this->writable(sid, room);
	}));
	// Подписываем парсер на отправку исходящих октетов потока в транспорт QUIC
	this->_parser.on(proto::http::parser_http3_t::write_callback_t([this](const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
		// Выдаём исходящие октеты потоку транспорта QUIC
		this->write(sid, buffer, size, fin);
	}));
	// Подписываем парсер на данные DATA потока
	this->_parser.on(proto::http::parser_http3_t::data_callback_t([this](const uint64_t sid, const void * buffer, const size_t size, const bool endStream) noexcept -> bool {
		// Обрабатываем фрагмент тела запроса клиента
		return this->data(sid, buffer, size, endStream);
	}));
	// Подписываем парсер на провайдер запроса потока
	this->_parser.on(proto::http::parser_http3_t::provider_callback_t([this](const uint64_t sid, const proto::http::provider_t * provider, const bool endStream) noexcept -> bool {
		// Обрабатываем провайдер запроса клиента
		return this->provider(sid, provider, endStream);
	}));
	// Подписываем парсер на фазы разбора сообщения
	this->_parser.on(proto::http::parser_http3_t::phase_callback_t([this](const uint64_t sid, const proto::http::parser_t::phase_t phase, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Обрабатываем фазу разбора запроса клиента
		return this->phase(sid, phase, part);
	}));
	// Подписываем парсер на заголовки и трейлеры потока
	this->_parser.on(proto::http::parser_http3_t::header_callback_t([this](const uint64_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Обрабатываем заголовок или трейлер запроса клиента
		return this->header(sid, name, value, part);
	}));
	// Подписываем парсер на закрытие потока
	/**
	 * Если включён режим отладки
	 */
#if defined(DEBUG_MODE)
	// Подписываем обработчик закрытия с захватом идентификатора для лога
	this->_parser.on(proto::http::parser_http3_t::close_callback_t([eid](const uint64_t sid, const awh::proto::http::parser_http3_t::error_t error) noexcept {
	/**
	 * Если режим отладки не включён
	 */
#else
	// Подписываем обработчик закрытия без захвата: в логе идентификатор не нужен
	this->_parser.on(proto::http::parser_http3_t::close_callback_t([](const uint64_t sid, const awh::proto::http::parser_http3_t::error_t error) noexcept {
#endif
		// Если поток закрыт с ошибкой - сообщаем об ошибке
		if(error != awh::proto::http::parser_http3_t::error_t::H3_NO_ERROR){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("HTTP/3 stream %llu closed with error %llu", __PRETTY_FUNCTION__, {eid}, log::flag_t::WARNING, static_cast <unsigned long long> (sid), static_cast <unsigned long long> (error));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем предупреждение в лог
				log::print("HTTP/3 stream %llu closed with error %llu", log::flag_t::WARNING, static_cast <unsigned long long> (sid), static_cast <unsigned long long> (error));
			#endif
		}
	}));
	// Отправляем серверные SETTINGS соединения
	this->_parser.sendSettings();
}
/**
 * @brief Деструктор класса "Http3"
 *
 */
awh::server::Web::Http3::~Http3() noexcept = default;

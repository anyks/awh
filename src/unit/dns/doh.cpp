/**
 * @file doh.cpp
 * @date 2026-12-26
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
 * @brief Реализация DNS over HTTPS (RFC 8484) для DNS-резолвера — HTTP/2-клиент
 *        поверх пула защищённых соединений, отправка DNS-пакетов методом POST
 *        и сборка ответов
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "internal.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Внутренние служебные средства модуля
 */
namespace {
	/**
	 * @brief Функция формирования псевдозаголовка authority запроса DoH
	 *
	 * @param name доменное имя сервера DNS
	 * @param port порт сервера DNS
	 * @return     значение псевдозаголовка authority
	 *
	 */
	static __AWH_INLINE__ string __awh_doh_authority__(const string & name, const uint16_t port) noexcept {
		// Формируемое значение псевдозаголовка authority
		string result = name;
		// Если имя является IPv6-литералом — заключаем его в квадратные скобки
		if((result.find(':') != string::npos) && ((result.empty() || (result.front() != '['))))
			// Заключаем IPv6-литерал в квадратные скобки
			result = ("[" + result + "]");
		// Если порт задан и не является стандартным для HTTPS
		if((port != 0) && (port != 443))
			// Дописываем порт к значению authority
			result.append(":").append(::to_string(port));
		// Возвращаем значение псевдозаголовка authority
		return result;
	}
	/**
	 * @brief Функция проверки типа содержимого DNS over HTTPS
	 *
	 * @param value значение заголовка content-type
	 * @return      признак типа содержимого application/dns-message
	 *
	 */
	static __AWH_INLINE__ bool __awh_doh_content__(const string_view value) noexcept {
		// Начало значимой части типа содержимого
		size_t begin = 0;
		/**
		 * Пропускаем пробелы в начале значения
		 */
		while((begin < value.size()) && ((value[begin] == ' ') || (value[begin] == '\t')))
			// Сдвигаем начало значимой части
			begin++;
		// Конец значимой части до параметров типа содержимого
		size_t end = value.find(';', begin);
		// Если параметры типа содержимого отсутствуют
		if(end == string_view::npos)
			// Устанавливаем конец значением всего заголовка
			end = value.size();
		/**
		 * Убираем пробелы в конце значения
		 */
		while((end > begin) && ((value[end - 1] == ' ') || (value[end - 1] == '\t')))
			// Сдвигаем конец значимой части
			end--;
		// Сличаем тип содержимого без учёта регистра
		return fmk::compare(value.substr(begin, (end - begin)), string_view("application/dns-message"));
	}
};

/**
 * @brief Метод создания парсера HTTP/2 соединения DoH
 *
 * @param slot состояние соединения
 * @return     результат создания парсера HTTP/2
 *
 */
bool awh::unit::DNS::Secure::createHTTP2(slot_t & slot) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Создаём парсер HTTP/2 в роли клиента
		slot.http2 = make_unique <proto::http::parser_http2_t> (proto::http::direct_t::RESPONSE);
		// Если парсер HTTP/2 не создан
		if(slot.http2 == nullptr)
			// Возвращаем отказ
			return false;
		// Сбрасываем идентификатор активного потока
		slot.stream = 0;
		// Сбрасываем код состояния ответа
		slot.status = 0;
		// Очищаем очередь исходящих кадров HTTP/2
		slot.httpOut.clear();
		// Сбрасываем тип содержимого ответа
		slot.contentType.clear();
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Очищаем накопленные заголовки ответа
			slot.debugHeaders.clear();
		#endif
		// Сбрасываем признак запланированного отказа
		slot.failing = false;
		// Сбрасываем состояние HTTP/2 соединения
		slot.http2Started = false;
		// Идентификатор события соединения
		const event::id_t eid = slot.eid;
		// Регистрируем отдачу исходящих кадров HTTP/2
		slot.http2->on(proto::http::parser_http2_t::written_callback_t([this, eid](const void * data, const size_t size) noexcept -> size_t {
			// Принимаем исходящий кадр HTTP/2
			return this->writeHTTP2(eid, data, size);
		}));
		// Регистрируем закрытие потока HTTP/2
		slot.http2->on(proto::http::parser_http2_t::close_callback_t([this, eid](const uint32_t sid, const proto::http::parser_http2_t::error_t error) noexcept {
			// Обрабатываем закрытие потока HTTP/2
			this->closeHTTP2(eid, sid, error);
		}));
		// Регистрируем ошибку парсера HTTP/2
		slot.http2->on(proto::http::parser_http2_t::error_callback_t([this, eid](const proto::http::parser_http2_t::error_t error, const string_view message) noexcept {
			// Обрабатываем ошибку парсера HTTP/2
			this->errorHTTP2(eid, error, message);
		}));
		// Регистрируем получение тела ответа
		slot.http2->on(proto::http::parser_http2_t::data_callback_t([this, eid](const uint32_t sid, const void * data, const size_t size, const bool endStream) noexcept -> bool {
			// Обрабатываем фрагмент тела ответа
			return this->dataHTTP2(eid, sid, data, size, endStream);
		}));
		// Регистрируем получение провайдера заголовков ответа
		slot.http2->on(proto::http::parser_http2_t::provider_callback_t([this, eid](const uint32_t sid, const proto::http::provider_t * provider, const bool endStream) noexcept -> bool {
			// Обрабатываем провайдер заголовков ответа
			return this->providerHTTP2(eid, sid, provider, endStream);
		}));
		// Регистрируем получение кадра GOAWAY
		slot.http2->on(proto::http::parser_http2_t::goaway_callback_t([this, eid](const uint32_t sid, const proto::http::parser_http2_t::error_t error, const string_view debug) noexcept {
			// Обрабатываем кадр GOAWAY
			this->goawayHTTP2(eid, sid, error, debug);
		}));
		// Регистрируем получение заголовков ответа
		slot.http2->on(proto::http::parser_http2_t::header_callback_t([this, eid](const uint32_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept -> bool {
			// Обрабатываем заголовок ответа
			return this->headerHTTP2(eid, sid, name, value, part);
		}));
		// Возвращаем успешный результат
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
			log::debug("%s", __PRETTY_FUNCTION__, {slot.eid}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем отказ
	return false;
}
/**
 * @brief Метод освобождения парсера HTTP/2 соединения DoH
 *
 * @param slot состояние соединения
 *
 */
void awh::unit::DNS::Secure::destroyHTTP2(slot_t & slot) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Освобождаем парсер HTTP/2 соединения
		slot.http2.reset();
		// Сбрасываем идентификатор активного потока
		slot.stream = 0;
		// Сбрасываем код состояния ответа
		slot.status = 0;
		// Очищаем очередь исходящих кадров HTTP/2
		slot.httpOut.clear();
		// Сбрасываем тип содержимого ответа
		slot.contentType.clear();
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Очищаем накопленные заголовки ответа
			slot.debugHeaders.clear();
		#endif
		// Сбрасываем признак запланированного отказа
		slot.failing = false;
		// Сбрасываем признак отправленной преамбулы HTTP/2
		slot.http2Started = false;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {slot.eid}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод отправки накопленных кадров HTTP/2 в TLS
 *
 * @param eid идентификатор события резолвера
 * @return    результат отправки
 *
 */
bool awh::unit::DNS::Secure::flushHTTP2(const event::id_t eid) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено — выходим
		if(slotIt == this->_slots.end())
			// Возвращаем успешный результат
			return true;
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		// Если исходящих кадров HTTP/2 нет — выходим
		if(slot.httpOut.empty())
			// Возвращаем успешный результат
			return true;
		// Если соединение помечено отказом — отбрасываем исходящие кадры
		if(slot.failing){
			// Очищаем очередь исходящих кадров HTTP/2
			slot.httpOut.clear();
			// Возвращаем успешный результат
			return true;
		}
		// Если транспортный контекст TLS отсутствует
		if(slot.ctl == 0){
			// Очищаем очередь исходящих кадров HTTP/2
			slot.httpOut.clear();
			// Планируем отказ соединения
			this->abortHTTP2(eid, "DNS DoH connection is not established");
			// Возвращаем отказ
			return false;
		}
		// Извлекаем накопленные исходящие кадры HTTP/2
		vector <uint8_t> data;
		// Обмениваем буфер исходящих кадров
		data.swap(slot.httpOut);
		// Если шифрование кадров HTTP/2 не выполнено
		if(!tls::coder::io::encrypt(slot.ctl, data.data(), data.size())){
			// Планируем отказ соединения
			this->abortHTTP2(eid, "DNS TLS encryption failed");
			// Возвращаем отказ
			return false;
		}
		// Возвращаем успешный результат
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем отказ
	return false;
}
/**
 * @brief Метод отправки DNS-запроса методом POST поверх HTTP/2
 *
 * @param slot состояние соединения
 * @param data данные DNS-запроса
 * @param size размер DNS-запроса
 * @return     результат отправки
 *
 */
bool awh::unit::DNS::Secure::sendHTTP2(slot_t & slot, const uint8_t * data, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Проверяем наличие DNS-запроса, парсера HTTP/2 и имени сервера
		if((data == nullptr) || (size == 0) || (slot.http2 == nullptr) || this->_dns->_resolver.serverName.empty()){
			// Планируем отказ соединения
			this->abortHTTP2(slot.eid, "DNS DoH is not configured");
			// Возвращаем отказ
			return false;
		}
		// Если транспортный контекст TLS отсутствует
		if(slot.ctl == 0){
			// Планируем отказ соединения
			this->abortHTTP2(slot.eid, "DNS DoH connection is not established");
			// Возвращаем отказ
			return false;
		}
		// Если соединение уже обрабатывает активный поток
		if(slot.stream != 0){
			// Планируем отказ соединения
			this->abortHTTP2(slot.eid, "DNS DoH stream is busy");
			// Возвращаем отказ
			return false;
		}
		// Если клиентская преамбула HTTP/2 ещё не отправлена
		if(!slot.http2Started){
			// Отправляем клиентскую преамбулу и SETTINGS
			slot.http2->sendPreface();
			// Отмечаем отправленную клиентскую преамбулу
			slot.http2Started = true;
		}
		// Выделяем идентификатор потока HTTP/2
		const uint32_t sid = slot.http2->nextStreamId();
		// Если идентификатор потока не выделен
		if(sid == 0){
			// Планируем отказ соединения
			this->abortHTTP2(slot.eid, "DNS DoH stream is not allocated");
			// Возвращаем отказ
			return false;
		}
		// Значение псевдозаголовка пути запроса
		const string path = (this->_dns->_resolver.path.empty() ? "/dns-query" : this->_dns->_resolver.path);
		// Значение псевдозаголовка authority
		const string authority = ::__awh_doh_authority__(this->_dns->_resolver.serverName, this->_dns->_resolver.port);
		// Заголовки POST-запроса DNS over HTTPS
		vector <proto::http::h2::hpack::field_t> fields;
		// Дописываем псевдозаголовок метода POST
		fields.emplace_back(":method", "POST");
		// Дописываем псевдозаголовок схемы HTTPS
		fields.emplace_back(":scheme", "https");
		// Дописываем псевдозаголовок authority
		fields.emplace_back(":authority", authority);
		// Дописываем псевдозаголовок пути запроса
		fields.emplace_back(":path", path);
		// Дописываем тип отправляемого содержимого
		fields.emplace_back("content-type", "application/dns-message");
		// Дописываем ожидаемый тип принимаемого содержимого
		fields.emplace_back("accept", "application/dns-message");
		// Дописываем длину тела DNS-запроса
		fields.emplace_back("content-length", ::to_string(size));
		// Запоминаем идентификатор активного потока
		slot.stream = sid;
		// Сбрасываем код состояния ответа
		slot.status = 0;
		// Очищаем накопитель тела ответа
		slot.rx.clear();
		// Сбрасываем тип содержимого ответа
		slot.contentType.clear();
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Очищаем накопленные заголовки ответа
			slot.debugHeaders.clear();
			// Формируем стартовую строку запроса
			string head = "POST https://" + authority + path + " HTTP/2\r\n";
			// Дописываем псевдозаголовок метода
			head.append(":method: POST\r\n");
			// Дописываем псевдозаголовок схемы
			head.append(":scheme: https\r\n");
			// Дописываем псевдозаголовок authority
			head.append(":authority: ").append(authority).append("\r\n");
			// Дописываем псевдозаголовок пути
			head.append(":path: ").append(path).append("\r\n");
			// Дописываем тип содержимого запроса
			head.append("content-type: application/dns-message\r\n");
			// Дописываем ожидаемый тип содержимого
			head.append("accept: application/dns-message\r\n");
			// Дописываем длину тела запроса
			head.append("content-length: ").append(::to_string(size)).append("\r\n");
			// Выводим заголовки запроса DoH
			secure_t::debug("REQUEST", head);
			// Выводим DNS-запрос DoH
			secure_t::debug("REQUEST BODY", secure_t::debugMessage(data, size));
		#endif
		// Отправляем заголовки POST-запроса
		slot.http2->sendHeaders(sid, fields, false);
		// Если тело DNS-запроса не принято парсером HTTP/2
		if(slot.http2->sendData(sid, data, size, true) != size){
			// Планируем отказ соединения
			this->abortHTTP2(slot.eid, "DNS DoH request body is not accepted");
			// Возвращаем отказ
			return false;
		}
		// Отправляем накопленные кадры HTTP/2 в TLS
		return this->flushHTTP2(slot.eid);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {slot.eid, data, size}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем отказ
	return false;
}
/**
 * @brief Метод приёма исходящих кадров HTTP/2 от парсера
 *
 * @param eid  идентификатор события резолвера
 * @param data данные исходящих кадров HTTP/2
 * @param size размер исходящих кадров HTTP/2
 * @return     число принятых октетов
 *
 */
size_t awh::unit::DNS::Secure::writeHTTP2(const event::id_t eid, const void * data, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено или данных нет
		if((slotIt == this->_slots.end()) || (data == nullptr) || (size == 0))
			// Возвращаем число принятых октетов
			return size;
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		// Если соединение помечено отказом — отбрасываем кадр
		if(slot.failing)
			// Возвращаем число принятых октетов
			return size;
		// Буфер исходящих кадров HTTP/2
		const uint8_t * buffer = static_cast <const uint8_t *> (data);
		// Дописываем исходящий кадр в очередь кадров HTTP/2
		slot.httpOut.insert(slot.httpOut.end(), buffer, (buffer + size));
		// Возвращаем число принятых октетов
		return size;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {eid, data, size}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем отказ приёма кадра
	return 0;
}
/**
 * @brief Метод завершения и проверки ответа HTTP/2
 *
 * @param eid идентификатор события резолвера
 * @param sid идентификатор потока HTTP/2
 *
 */
void awh::unit::DNS::Secure::finishHTTP2(const event::id_t eid, const uint32_t sid) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено — выходим
		if(slotIt == this->_slots.end())
			// Завершаем обработку
			return;
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		// Если соединение помечено отказом или поток не является активным
		if(slot.failing || (slot.stream == 0) || (sid != slot.stream))
			// Завершаем обработку
			return;
		// Запоминаем код состояния ответа
		const uint16_t status = slot.status;
		// Запоминаем тип содержимого ответа
		const string contentType = slot.contentType;
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Формируем строку состояния ответа HTTP/2
			string head = fmk::format("HTTP/2 %u %s\r\n", static_cast <uint32_t> (status), string(proto::http::statusMessage(status)).c_str());
			// Дописываем полученные заголовки ответа
			head.append(slot.debugHeaders);
			// Выводим заголовки ответа DoH
			secure_t::debug("RESPONSE", head);
			// Если тело ответа не пустое
			if(!slot.rx.empty())
				// Выводим DNS-ответ DoH
				secure_t::debug("RESPONSE BODY", secure_t::debugMessage(slot.rx.data(), slot.rx.size()));
			// Очищаем накопленные заголовки ответа
			slot.debugHeaders.clear();
		#endif
		// Сбрасываем идентификатор активного потока
		slot.stream = 0;
		// Сбрасываем код состояния ответа
		slot.status = 0;
		// Сбрасываем тип содержимого ответа
		slot.contentType.clear();
		// Если код состояния ответа не равен 200
		if(status != 200){
			// Планируем отказ соединения
			this->abortHTTP2(eid, fmk::format("DNS HTTP/2 status %u", status));
			// Завершаем обработку
			return;
		}
		// Если тип содержимого ответа не application/dns-message
		if(!::__awh_doh_content__(contentType)){
			// Планируем отказ соединения
			this->abortHTTP2(eid, "DNS HTTP/2 invalid content-type");
			// Завершаем обработку
			return;
		}
		// Извлекаем тело DNS-ответа
		vector <uint8_t> body = ::move(slot.rx);
		// Очищаем накопитель тела ответа
		slot.rx.clear();
		// Передаём DNS-ответ общему обработчику резолвера
		this->_dns->response(slot.eid, body.data(), body.size());
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {eid, sid}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Планируем отказ соединения
		this->abortHTTP2(eid, "DNS HTTP/2 response processing failed");
	}
}
/**
 * @brief Метод планирования отказа соединения HTTP/2
 *
 * @param eid         идентификатор события резолвера
 * @param description описание ошибки
 *
 */
void awh::unit::DNS::Secure::abortHTTP2(const event::id_t eid, const string & description) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено — выходим
		if(slotIt == this->_slots.end())
			// Завершаем обработку
			return;
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		// Если отказ уже запланирован — выходим
		if(slot.failing)
			// Завершаем обработку
			return;
		// Отмечаем запланированный отказ соединения
		slot.failing = true;
		// Сбрасываем идентификатор активного потока
		slot.stream = 0;
		// Планируем отказ привязанного запроса на следующий оборот цикла событий
		unit::post([this, eid, description]() noexcept {
			// Ищем состояние соединения события
			auto slotIt = this->_slots.find(eid);
			// Если состояние соединения найдено
			if(slotIt != this->_slots.end()){
				// Снимаем признак запланированного отказа
				slotIt->second.failing = false;
				// Завершаем привязанный DNS-запрос отказом
				this->fail(eid, event::error_t::CONNECTION_FAIL, description);
			}
		});
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {eid, description}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод разбора расшифрованных октетов HTTP/2
 *
 * @param eid  идентификатор события резолвера
 * @param data данные ответа HTTP/2
 * @param size размер данных ответа HTTP/2
 *
 */
void awh::unit::DNS::Secure::parseHTTP2(const event::id_t eid, const uint8_t * data, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено — выходим
		if(slotIt == this->_slots.end())
			// Завершаем обработку
			return;
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		// Если парсер HTTP/2 не заведён или соединение помечено отказом — выходим
		if((slot.http2 == nullptr) || slot.failing)
			// Завершаем обработку
			return;
		// Если данных нет — выходим
		if((data == nullptr) || (size == 0))
			// Завершаем обработку
			return;
		// Передаём расшифрованные октеты парсеру HTTP/2
		slot.http2->parse(data, size);
		// Если парсер завершился ошибкой уровня соединения
		if(slot.http2->status() == proto::http::parser_t::status_t::ERROR)
			// Планируем отказ соединения
			this->abortHTTP2(eid, "DNS HTTP/2 parser failed");
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {eid, data, size}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Планируем отказ соединения
		this->abortHTTP2(eid, "DNS HTTP/2 parsing failed");
	}
}
/**
 * @brief Метод обработки закрытия потока HTTP/2
 *
 * @param eid   идентификатор события резолвера
 * @param sid   идентификатор потока HTTP/2
 * @param error код ошибки закрытия потока
 *
 */
void awh::unit::DNS::Secure::closeHTTP2(const event::id_t eid, const uint32_t sid, const proto::http::parser_http2_t::error_t code) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено — выходим
		if(slotIt == this->_slots.end())
			// Завершаем обработку
			return;
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		// Если соединение помечено отказом или поток не является активным
		if(slot.failing || (slot.stream == 0) || (sid != slot.stream))
			// Завершаем обработку
			return;
		// Если поток закрыт с ошибкой
		if(code != proto::http::parser_http2_t::error_t::NO_ERROR)
			// Планируем отказ соединения
			this->abortHTTP2(eid, "DNS HTTP/2 stream closed with error");
		// Если поток закрыт до получения полного ответа
		else this->abortHTTP2(eid, "DNS HTTP/2 stream closed before response");
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {eid, sid, static_cast <uint16_t> (code)}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки ошибки парсера HTTP/2
 *
 * @param eid     идентификатор события резолвера
 * @param error   код ошибки протокола HTTP/2
 * @param message описание ошибки протокола HTTP/2
 *
 */
void awh::unit::DNS::Secure::errorHTTP2(const event::id_t eid, const proto::http::parser_http2_t::error_t error, const string_view message) noexcept {
	// Формируем описание ошибки протокола HTTP/2
	const string description = fmk::format("DNS HTTP/2 parser error %u: %s", static_cast <uint16_t> (error), string(message).c_str());
	// Планируем отказ соединения
	this->abortHTTP2(eid, description);
}
/**
 * @brief Метод обработки фрагмента тела ответа HTTP/2
 *
 * @param eid       идентификатор события резолвера
 * @param sid       идентификатор потока HTTP/2
 * @param data      данные фрагмента тела ответа
 * @param size      размер фрагмента тела ответа
 * @param endStream признак завершения потока
 * @return          признак продолжения разбора
 *
 */
bool awh::unit::DNS::Secure::dataHTTP2(const event::id_t eid, const uint32_t sid, const void * data, const size_t size, const bool endStream) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено — выходим
		if(slotIt == this->_slots.end())
			// Продолжаем разбор
			return true;
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		// Если соединение помечено отказом или поток не является активным
		if(slot.failing || (slot.stream == 0) || (sid != slot.stream))
			// Продолжаем разбор
			return true;
		// Проверяем предельный размер тела ответа
		if((slot.rx.size() + size) > 0x20000){
			// Планируем отказ соединения
			this->abortHTTP2(eid, "DNS HTTP/2 response is too large");
			// Продолжаем разбор
			return true;
		}
		// Если фрагмент тела ответа не пустой
		if((data != nullptr) && (size > 0)){
			// Буфер фрагмента тела ответа
			const uint8_t * buffer = static_cast <const uint8_t *> (data);
			// Дописываем фрагмент тела ответа в накопитель
			slot.rx.insert(slot.rx.end(), buffer, (buffer + size));
		}
		// Если поток завершён
		if(endStream)
			// Завершаем обработку ответа HTTP/2
			this->finishHTTP2(eid, sid);
		// Продолжаем разбор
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid, sid, data, size, endStream}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Планируем отказ соединения
		this->abortHTTP2(eid, "DNS HTTP/2 response processing failed");
		// Продолжаем разбор
		return true;
	}
}
/**
 * @brief Метод обработки провайдера заголовков ответа HTTP/2
 *
 * @param eid       идентификатор события резолвера
 * @param sid       идентификатор потока HTTP/2
 * @param provider  провайдер заголовков ответа
 * @param endStream признак завершения потока
 * @return          признак продолжения разбора
 *
 */
bool awh::unit::DNS::Secure::providerHTTP2(const event::id_t eid, const uint32_t sid, const proto::http::provider_t * provider, const bool endStream) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено — выходим
		if(slotIt == this->_slots.end())
			// Продолжаем разбор
			return true;
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		// Если соединение помечено отказом или поток не является активным
		if(slot.failing || (slot.stream == 0) || (sid != slot.stream))
			// Продолжаем разбор
			return true;
		// Если получен провайдер ответа сервера
		if((provider != nullptr) && (provider->direct == proto::http::direct_t::RESPONSE))
			// Запоминаем код состояния ответа
			slot.status = static_cast <const proto::http::response_t *> (provider)->code;
		// Если поток завершён заголовками или трейлерами
		if(endStream)
			// Завершаем обработку ответа HTTP/2
			this->finishHTTP2(eid, sid);
		// Продолжаем разбор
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid, sid, provider, endStream}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Планируем отказ соединения
		this->abortHTTP2(eid, "DNS HTTP/2 provider failed");
		// Продолжаем разбор
		return true;
	}
}
/**
 * @brief Метод обработки кадра GOAWAY HTTP/2
 *
 * @param eid   идентификатор события резолвера
 * @param sid   последний обработанный идентификатор потока
 * @param error код ошибки завершения соединения
 * @param debug отладочные данные кадра GOAWAY
 *
 */
void awh::unit::DNS::Secure::goawayHTTP2(const event::id_t eid, [[maybe_unused]] const uint32_t sid, [[maybe_unused]] const proto::http::parser_http2_t::error_t code, [[maybe_unused]] const string_view debug) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено — выходим
		if(slotIt == this->_slots.end())
			// Завершаем обработку
			return;
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		// Если соединение помечено отказом — выходим
		if(slot.failing)
			// Завершаем обработку
			return;
		// Если есть активный поток — отказываем привязанному запросу
		if(slot.stream != 0)
			// Планируем отказ соединения
			this->abortHTTP2(eid, "DNS HTTP/2 connection closed by GOAWAY");
		// Отмечаем соединение требующим пересоздания при следующем запросе
		slot.phase = phase_t::IDLE;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {eid, sid, static_cast <uint16_t> (code), debug}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки заголовка ответа HTTP/2
 *
 * @param eid   идентификатор события резолвера
 * @param sid   идентификатор потока HTTP/2
 * @param name  имя HTTP-заголовка
 * @param value значение HTTP-заголовка
 * @param part  часть HTTP-сообщения
 * @return      признак продолжения разбора
 *
 */
bool awh::unit::DNS::Secure::headerHTTP2(const event::id_t eid, const uint32_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено — выходим
		if(slotIt == this->_slots.end())
			// Продолжаем разбор
			return true;
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		// Если соединение помечено отказом или поток не является активным
		if(slot.failing || (slot.stream == 0) || (sid != slot.stream))
			// Продолжаем разбор
			return true;
		// Если получен заголовок заголовочной части ответа
		if(part == proto::http::parser_t::part_t::HEADERS){
			// Если получен заголовок content-type
			if(fmk::compare(name, string_view("content-type")))
				// Запоминаем тип содержимого ответа
				slot.contentType.assign(value.data(), value.size());
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Если заголовок не является псевдозаголовком
				if(!name.empty() && (name.front() != ':'))
					// Дописываем заголовок ответа для отладочной печати
					slot.debugHeaders.append(name.data(), name.size()).append(": ").append(value.data(), value.size()).append("\r\n");
			#endif
		}
		// Продолжаем разбор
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid, sid, name, value, static_cast <uint16_t> (part)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Планируем отказ соединения
		this->abortHTTP2(eid, "DNS HTTP/2 header processing failed");
		// Продолжаем разбор
		return true;
	}
}

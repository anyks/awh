/**
 * @file http2.cpp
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
 * @brief Реализация протокольного фронта сервера HTTP/2 серверного фасада WEB
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <cstring>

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
 * @brief Метод назначения вытягивающего источника тела ответа
 *
 * @param state состояние запроса
 * @return      результат назначения
 *
 */
bool awh::server::Web::Http2::sourceImpl(state_t & state) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Идентификатор потока запроса
		const uint32_t sid = static_cast <uint32_t> (state.sid);
		// Идентификатор состояния запроса
		const uint64_t rid = state.sid;
		// Устанавливаем вытягивающий источник тела в парсер HTTP/2
		this->_parser.dataSource(sid, [this, rid]([[maybe_unused]] const uint32_t id, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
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
				log::debug("Response body source is not available for stream ID=%llu", __PRETTY_FUNCTION__, {rid}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Response body source is not available for stream ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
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
bool awh::server::Web::Http2::sendTrailersImpl(const uint64_t sid, const proto::http::headers_t & trailers) noexcept {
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
		this->_parser.sendHeaders(static_cast <uint32_t> (sid), trailers, true);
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
bool awh::server::Web::Http2::sendHeadersImpl(const uint64_t sid, const proto::http::headers_t & headers, const bool endStream) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Схема запроса по защищённости соединения
		const string scheme = ((this->_server._id.cts > 0) ? "https" : "http");
		// Отправляем заголовки ответа потоком HTTP/2
		this->_parser.sendHeaders(static_cast <uint32_t> (sid), headers, endStream, scheme);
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
size_t awh::server::Web::Http2::sendDataImpl(const uint64_t sid, const void * buffer, const size_t size, const bool endStream) noexcept {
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
		// Отправляем фрагмент тела ответа потоком HTTP/2
		return this->_parser.sendData(static_cast <uint32_t> (sid), buffer, size, endStream);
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
 * @brief Метод обработки получения октетов соединения
 *
 * @param buffer буфер входящих октетов
 * @param size   размер буфера входящих октетов
 *
 */
void awh::server::Web::Http2::read(const uint8_t * buffer, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Передаём входящие октеты парсеру HTTP/2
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
void awh::server::Web::Http2::writable(const uint64_t sid, [[maybe_unused]] const size_t room) noexcept {
	// Ищем состояние запроса по идентификатору потока
	state_t * current = this->state(sid);
	// Если состояние запроса найдено
	if(current != nullptr){
		// Досылаем очередь тела ответа
		this->flushData(* current);
		// Если коллбэк готовности установлен
		if(this->_server._callback.is("writable"))
			// Уведомляем потребителя о готовности к отправке
			this->_server._callback.call <void (const event::id_t, const uint64_t)> ("writable", this->_eid, sid);
		// Если поток переключён на внешний протокол - уведомляем его
		if(current->upgraded)
			// Уведомляем внешний обработчик о готовности потока к записи
			this->_server.upgradeWritable(this->_eid, sid);
	}
}
/**
 * @brief Метод отправки PING
 *
 * @param token токен проверки
 * @return      признак постановки PING в отправку
 *
 */
bool awh::server::Web::Http2::ping(const uint64_t token) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Непрозрачные данные фрейма PING
		uint8_t opaque[8];
		// Переносим токен проверки в непрозрачные данные PING
		::memcpy(opaque, &token, sizeof(token));
		// Отправляем фрейм PING соединения
		this->_parser.sendPing(opaque);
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
			log::debug("Failed to send PING frame: %s", __PRETTY_FUNCTION__, {token}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to send PING frame: %s", log::flag_t::CRITICAL, error.what());
		#endif
		// Выводим отказ отправки
		return false;
	}
}
/**
 * @brief Конструктор класса протокольного фронта соединения HTTP/2
 *
 * @param server фасад сервера WEB
 * @param eid    идентификатор события соединения
 *
 */
awh::server::Web::Http2::Http2(web_t & server, const event::id_t eid) noexcept :
 front_t(server, eid), _parser(proto::http::direct_t::REQUEST) {
	// Разрешаем расширенный CONNECT RFC 8441
	proto::http::parser_http2_t::settings_t settings;
	// Включаем протокол расширенного CONNECT
	settings.enableConnectProtocol = 1;
	// Применяем параметры SETTINGS соединения
	this->_parser.settings(settings);
	// Подписываем парсер на открытие потока запроса
	this->_parser.on(proto::http::parser_http2_t::begin_callback_t([this](const uint32_t sid) noexcept -> bool {
		// Заводим состояние нового запроса потока
		this->create(sid);
		// Продолжаем разбор запроса
		return true;
	}));
	// Подписываем парсер на готовность потока к отправке
	this->_parser.on(proto::http::parser_http2_t::writable_callback_t([this](const uint32_t sid) noexcept {
		// Досылаем очередь потока по готовности окна
		this->writable(sid, 0);
	}));
	// Подписываем парсер на фреймы PING соединения
	this->_parser.on(proto::http::parser_http2_t::ping_callback_t([this](const uint8_t * opaque, const bool ack) noexcept {
		// Токен проверки из непрозрачных данных фрейма PING
		uint64_t token = 0;
		// Извлекаем токен проверки из фрейма PING
		::memcpy(&token, opaque, sizeof(token));
		// Имя события проверки доступности
		const char * event = (ack ? "pong" : "ping");
		// Если функция обратного вызова установлена
		if(this->_server._callback.is(event))
			// Уведомляем потребителя о фрейме PING или PONG
			this->_server._callback.call <void (const event::id_t, const uint64_t)> (event, this->_eid, token);
	}));
	// Подписываем парсер на отправку исходящих кадров в соединение
	this->_parser.on(proto::http::parser_http2_t::written_callback_t([this](const void * frame, const size_t size) noexcept -> size_t {
		// Выдаём исходящие кадры соединению
		return this->_server.server_t::send(this->_eid, frame, size);
	}));
	// Подписываем парсер на данные DATA потока
	this->_parser.on(proto::http::parser_http2_t::data_callback_t([this](const uint32_t sid, const void * buffer, const size_t size, const bool endStream) noexcept -> bool {
		// Обрабатываем фрагмент тела запроса клиента
		return this->data(sid, buffer, size, endStream);
	}));
	// Подписываем парсер на провайдер запроса потока
	this->_parser.on(proto::http::parser_http2_t::provider_callback_t([this](const uint32_t sid, const proto::http::provider_t * provider, const bool endStream) noexcept -> bool {
		// Обрабатываем провайдер запроса клиента
		return this->provider(sid, provider, endStream);
	}));
	// Подписываем парсер на фазы разбора сообщения
	this->_parser.on(proto::http::parser_http2_t::phase_callback_t([this](const uint32_t sid, const proto::http::parser_t::phase_t phase, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Обрабатываем фазу разбора запроса клиента
		return this->phase(sid, phase, part);
	}));
	// Подписываем парсер на заголовки и трейлеры потока
	this->_parser.on(proto::http::parser_http2_t::header_callback_t([this](const uint32_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Обрабатываем заголовок или трейлер запроса клиента
		return this->header(sid, name, value, part);
	}));
	// Подписываем парсер на закрытие потока
	this->_parser.on(proto::http::parser_http2_t::close_callback_t([](const uint32_t sid, const awh::proto::http::parser_http2_t::error_t error) noexcept {
		// Если поток закрыт с ошибкой - сообщаем об ошибке
		if(error != awh::proto::http::parser_http2_t::error_t::NO_ERROR){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("HTTP/2 stream %u closed with error %u", __PRETTY_FUNCTION__, {sid, static_cast <uint16_t> (error)}, log::flag_t::WARNING, sid, static_cast <uint32_t> (error));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем предупреждение в лог
				log::print("HTTP/2 stream %u closed with error %u", log::flag_t::WARNING, sid, static_cast <uint32_t> (error));
			#endif
		}
	}));
	// Отправляем серверную преамбулу и SETTINGS соединения
	this->_parser.sendPreface();
}
/**
 * @brief Деструктор класса протокольного фронта соединения HTTP/2
 *
 */
awh::server::Web::Http2::~Http2() noexcept = default;

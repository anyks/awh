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
 * @brief Реализация протокольного фронта клиента HTTP/2 клиентского фасада WEB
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
 * @brief Метод выделения идентификатора нового запроса
 *
 * @return идентификатор потока запроса
 *
 */
uint64_t awh::client::Web::Http2::allocate() noexcept {
	// Выдаём очередной идентификатор запроса
	return (++this->_nextRid);
}
/**
 * @brief Метод назначения вытягивающего источника тела запроса
 *
 * @param state состояние запроса
 * @return      результат назначения
 *
 */
bool awh::client::Web::Http2::sourceImpl(state_t & state) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Идентификатор запроса источника
		const uint64_t rid = state.rid;
		// Идентификатор потока запроса
		const uint32_t sid = static_cast <uint32_t> (state.stream);
		// Устанавливаем вытягивающий источник тела в парсер HTTP/2
		this->_parser.dataSource(sid, [this, rid](const uint32_t, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
			// Ищем состояние запроса источника
			state_t * current = this->state(rid);
			// Если состояние и источник найдены - запрашиваем данные тела
			if((current != nullptr) && current->hasSource && current->source)
				// Выдаём данные тела из вытягивающего источника
				return current->source(buffer, cap, eof);
			// Выводим отказ вытягивания
			return -1;
		});
		// Выводим успешный результат назначения
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception &) {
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
bool awh::client::Web::Http2::sendHeadersImpl(state_t & state, const bool endStream) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Устанавливаем версию HTTP запроса
		state.request->version = proto::http::version_t::HTTP2;
		// Если запрос ещё не привязан к транспортному потоку - выделяем поток
		if(!state.streamBound){
			// Выделяем идентификатор потока запроса
			const uint64_t sid = static_cast <uint64_t> (this->_parser.nextStreamId());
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
			// Выводим заголовки запроса в стандартный поток вывода
			this->debug("REQUEST", state.requestHeaders.print());
		#endif
		// Отправляем заголовки запроса потоком HTTP/2
		this->_parser.sendHeaders(static_cast <uint32_t> (state.stream), state.requestHeaders, endStream, scheme);
		// Выводим успешный результат отправки
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception &) {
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
bool awh::client::Web::Http2::sendTrailersImpl(state_t & state, const proto::http::headers_t & trailers) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Отправляем трейлеры запроса с завершением потока
		this->_parser.sendHeaders(static_cast <uint32_t> (state.stream), trailers, true);
		// Выводим успешный результат отправки
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception &) {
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
size_t awh::client::Web::Http2::sendDataImpl(state_t & state, const void * buffer, const size_t size, const bool endStream) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Отправляем фрагмент тела запроса потоком HTTP/2
		return this->_parser.sendData(static_cast <uint32_t> (state.stream), buffer, size, endStream);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception &) {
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
bool awh::client::Web::Http2::start() noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Отправляем клиентскую преамбулу и SETTINGS соединения
		this->_parser.sendPreface();
		// Выводим успешный результат начала обмена
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception &) {
		// Выводим отказ начала обмена
		return false;
	}
}
/**
 * @brief Метод отправки PING
 *
 * @param token токен проверки
 * @return      признак постановки PING в отправку
 *
 */
bool awh::client::Web::Http2::ping(const uint64_t token) noexcept {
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
	} catch(const exception &) {
		// Выводим отказ отправки
		return false;
	}
}
/**
 * @brief Метод обработки получения октетов соединения
 *
 * @param buffer буфер входящих октетов
 * @param size   размер буфера входящих октетов
 *
 */
void awh::client::Web::Http2::read(const uint8_t * buffer, const size_t size) noexcept {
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
 * @param sid идентификатор потока
 *
 */
void awh::client::Web::Http2::writable(const uint64_t sid, const size_t) noexcept {
	// Ищем состояние запроса по идентификатору потока
	state_t * current = this->state(this->route(sid));
	// Если состояние запроса найдено
	if(current != nullptr){
		// Досылаем очередь тела запроса
		this->flushData(*current);
		// Если коллбэк готовности установлен
		if(this->_client._callback.is("writable"))
			// Уведомляем потребителя о готовности к отправке
			this->_client._callback.call <void (const uint64_t)> ("writable", current->rid);
	}
}
/**
 * @brief Конструктор
 *
 * @param client фасад клиента WEB
 *
 */
awh::client::Web::Http2::Http2(web_t & client) noexcept :
 front_t(client), _parser(proto::http::direct_t::RESPONSE) {
	// Подписываем парсер на готовность потока к отправке
	this->_parser.on(proto::http::parser_http2_t::writable_callback_t([this](const uint32_t sid) noexcept {
		// Досылаем очередь потока по готовности окна
		this->writable(sid, 0);
	}));
	// Подписываем парсер на отправку исходящих кадров в сеть
	this->_parser.on(proto::http::parser_http2_t::written_callback_t([this](const void * frame, const size_t size) noexcept -> size_t {
		// Выдаём исходящие кадры соединению
		return this->_client.transportSend(frame, size);
	}));
	// Подписываем парсер на данные DATA потока
	this->_parser.on(proto::http::parser_http2_t::data_callback_t([this](const uint32_t sid, const void * buffer, const size_t size, const bool endStream) noexcept -> bool {
		// Обрабатываем фрагмент тела ответа сервера
		return this->data(this->route(sid), buffer, size, endStream);
	}));
	// Подписываем парсер на провайдер ответа потока
	this->_parser.on(proto::http::parser_http2_t::provider_callback_t([this](const uint32_t sid, const awh::proto::http::provider_t * provider, const bool endStream) noexcept -> bool {
		// Обрабатываем провайдер ответа сервера
		return this->provider(this->route(sid), provider, endStream);
	}));
	// Подписываем парсер на заголовки и трейлеры потока
	this->_parser.on(proto::http::parser_http2_t::header_callback_t([this](const uint32_t sid, const string_view name, const string_view value, const awh::proto::http::parser_t::part_t part) noexcept -> bool {
		// Обрабатываем заголовок или трейлер ответа сервера
		return this->header(this->route(sid), name, value, part);
	}));
	// Подписываем парсер на фазы разбора сообщения
	this->_parser.on(proto::http::parser_http2_t::phase_callback_t([this](const uint32_t sid, const awh::proto::http::parser_t::phase_t phase, const awh::proto::http::parser_t::part_t part) noexcept -> bool {
		// Обрабатываем фазу разбора ответа сервера
		return this->phase(this->route(sid), phase, part);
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
		if(this->_client._callback.is(event))
			// Уведомляем потребителя о фрейме PING или PONG
			this->_client._callback.call <void (const uint64_t)> (event, token);
	}));
}
/**
 * @brief Деструктор
 *
 */
awh::client::Web::Http2::~Http2() noexcept = default;

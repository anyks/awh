/**
 * @file http1.cpp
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
 * @brief Реализация протокольного фронта сервера HTTP/1.1 серверного фасада WEB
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
 * @brief Метод назначения вытягивающего источника тела ответа
 *
 * @param state состояние запроса
 * @return      результат назначения
 *
 */
bool awh::server::Web::Http1::sourceImpl(state_t & state) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Идентификатор потока запроса
		const uint64_t sid = state.sid;
		// Устанавливаем вытягивающий источник тела в парсер HTTP/1.1
		this->_response.dataSource([this, sid](const uint32_t, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
			// Ищем состояние запроса источника
			state_t * current = this->state(sid);
			// Если состояние и источник найдены - запрашиваем данные тела
			if((current != nullptr) && current->hasSource && current->source)
				// Выдаём данные тела из вытягивающего источника
				return current->source(buffer, cap, eof);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Response body source is not available for stream ID=%llu", __PRETTY_FUNCTION__, {sid}, log::flag_t::WARNING, static_cast <unsigned long long> (sid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Response body source is not available for stream ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (sid));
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
bool awh::server::Web::Http1::sendTrailersImpl([[maybe_unused]] const uint64_t sid, const proto::http::headers_t & trailers) noexcept {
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
		// Отправляем трейлеры ответа с завершением сообщения
		this->_response.sendHeaders(trailers, true);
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
bool awh::server::Web::Http1::sendHeadersImpl([[maybe_unused]] const uint64_t sid, const proto::http::headers_t & headers, const bool endStream) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Отправляем заголовки ответа парсером HTTP/1.1
		this->_response.sendHeaders(headers, endStream);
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
size_t awh::server::Web::Http1::sendDataImpl([[maybe_unused]] const uint64_t sid, const void * buffer, const size_t size, const bool endStream) noexcept {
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
		// Отправляем фрагмент тела ответа парсером HTTP/1.1
		return this->_response.sendData(buffer, size, endStream);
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
void awh::server::Web::Http1::available(const size_t room) noexcept {
	// Досылаем очередь октетов соединения
	front_t::available(room);
	// Ищем состояние единственного запроса соединения
	state_t * current = this->state(0);
	// Если очередь тела запроса не пуста - досылаем её
	if((current != nullptr) && !current->pending.empty())
		// Досылаем очередь тела ответа
		this->flushData(*current);
	// Если соединение переключено на внешний протокол - досылаем его очередь
	if(this->_upgraded)
		// Уведомляем внешний обработчик о готовности к записи
		this->_server.upgradeWritable(this->_eid, 0);
}
/**
 * @brief Метод обработки получения октетов соединения
 *
 * @param buffer буфер входящих октетов
 * @param size   размер буфера входящих октетов
 *
 */
void awh::server::Web::Http1::read(const uint8_t * buffer, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если октеты не переданы - обрабатывать нечего
		if((buffer == nullptr) || (size == 0))
			// Выходим из метода
			return;
		// Если соединение переключено на внешний протокол - передаём октеты ему
		if(this->_upgraded){
			// Передаём октеты внешнему обработчику
			this->_server.upgradeData(this->_eid, 0, buffer, size, false);
			// Выходим из метода
			return;
		}
		// Смещение обработанной части буфера
		size_t offset = 0;
		/**
		 * Разбираем входящие октеты до исчерпания буфера
		 */
		while(offset < size){
			// Разбираем очередную часть входящих октетов
			const size_t used = this->_parser.parse(buffer + offset, size - offset);
			// Учитываем обработанные парсером октеты
			offset += used;
			// Если разбор запроса завершился ошибкой - сообщаем об ошибке
			if(this->_parser.status() == proto::http::parser_t::status_t::ERROR){
				// Получаем название ошибки разбора
				const string_view name = this->_parser.errorName();
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("HTTP/1 request parsing failed with error %.*s", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::WARNING, static_cast <int32_t> (name.size()), name.data());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("HTTP/1 request parsing failed with error %.*s", log::flag_t::WARNING, static_cast <int32_t> (name.size()), name.data());
				#endif
				// Выходим из цикла разбора
				break;
			}
			// Если запрос полностью разобран - готовим парсер к следующему
			if(this->_parser.status() == proto::http::parser_t::status_t::COMPLETE){
				// Ищем состояние единственного запроса соединения
				state_t * current = this->state(0);
				// Если запрос переключил протокол - переходим на внешний обработчик
				if((this->_upgraded = ((current != nullptr) && current->upgraded))){
					// Сбрасываем парсер HTTP
					this->_parser.reset();
					// Если в буфере остались октеты нового протокола - передаём их
					if(offset < size)
						// Передаём остаток буфера внешнему обработчику
						this->_server.upgradeData(this->_eid, 0, buffer + offset, size - offset, false);
					// Выходим из метода
					return;
				}
				// Сбрасываем парсер для разбора следующего запроса
				this->_parser.reset();
				// Если парсер не обработал октеты - прерываем разбор
				if(used == 0)
					// Выходим из цикла разбора
					break;
			// Если парсер не обработал октеты или запрос не завершён - ждём остальные данные
			} else if(used == 0)
				// Выходим из цикла разбора
				break;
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
 * @param server фасад сервера WEB
 * @param eid    идентификатор события соединения
 *
 */
awh::server::Web::Http1::Http1(web_t & server, const event::id_t eid) noexcept :
 front_t(server, eid), _upgraded(false),
 _parser(proto::http::direct_t::REQUEST),
 _response(proto::http::direct_t::RESPONSE) {
	// Подписываем парсер ответа на запись исходящих октетов в соединение
	this->_response.on(proto::http::parser_http_t::write_callback_t([this](const void * buffer, const size_t size) noexcept {
		// Отправляем исходящие октеты соединению
		this->write(buffer, size);
	}));
	// Подписываем парсер ответа на готовность к приёму данных тела
	this->_response.on(proto::http::parser_http_t::writable_callback_t([this](const uint32_t) noexcept {
		// Ищем состояние единственного запроса соединения
		state_t * current = this->state(0);
		// Если состояние запроса найдено
		if(current != nullptr){
			// Досылаем очередь тела ответа
			this->flushData(*current);
			// Если коллбэк готовности установлен
			if(this->_server._callback.is("writable"))
				// Уведомляем потребителя о готовности к отправке
				this->_server._callback.call <void (const event::id_t, const uint64_t)> ("writable", this->_eid, 0);
		}
	}));
	// Подписываем парсер на фрагменты тела сообщения
	this->_parser.on(proto::http::parser_http_t::data_callback_t([this](const uint32_t, const void * buffer, const size_t size, const bool endStream) noexcept -> bool {
		// Обрабатываем фрагмент тела запроса клиента
		return this->data(0, buffer, size, endStream);
	}));
	// Подписываем парсер на провайдер заголовков сообщения
	this->_parser.on(proto::http::parser_http_t::provider_callback_t([this](const uint32_t, const proto::http::provider_t * provider, const bool endStream) noexcept -> bool {
		// Обрабатываем провайдер запроса клиента
		return this->provider(0, provider, endStream);
	}));
	// Подписываем парсер на фазы разбора сообщения
	this->_parser.on(proto::http::parser_http_t::phase_callback_t([this](const uint32_t, const proto::http::parser_t::phase_t phase, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Обрабатываем фазу разбора запроса клиента
		return this->phase(0, phase, part);
	}));
	// Подписываем парсер на заголовки и трейлеры сообщения
	this->_parser.on(proto::http::parser_http_t::header_callback_t([this](const uint32_t, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Обрабатываем заголовок или трейлер запроса клиента
		return this->header(0, name, value, part);
	}));
}
/**
 * @brief Деструктор класса протокольного фронта соединения HTTP/1.1
 *
 */
awh::server::Web::Http1::~Http1() noexcept = default;

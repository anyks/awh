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
 * @brief Реализация протокольного фронта клиента HTTP/1.1 клиентского фасада WEB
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
 * @brief Метод выделения идентификатора нового запроса
 *
 * @return идентификатор запроса
 *
 */
uint64_t awh::client::Web::Http1::allocate() noexcept {
	// Выдаём очередной идентификатор запроса
	return (++this->_nextRid);
}
/**
 * @brief Метод сброса парсера после завершения сообщения
 *
 */
void awh::client::Web::Http1::resetMessage() noexcept {}
/**
 * @brief Метод назначения вытягивающего источника тела запроса
 *
 * @param state состояние запроса
 * @return      результат назначения
 *
 */
bool awh::client::Web::Http1::sourceImpl(state_t & state) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Идентификатор запроса источника
		const uint64_t rid = state.rid;
		// Устанавливаем вытягивающий источник тела в парсер HTTP/1.1
		this->_request.dataSource([this, rid](const uint32_t, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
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
				log::debug("Request body source is not available for request ID=%llu", __PRETTY_FUNCTION__, {rid}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Request body source is not available for request ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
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
bool awh::client::Web::Http1::sendHeadersImpl(state_t & state, const bool endStream) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Привязываем запрос к единственному потоку соединения
		state.stream = 0;
		// Помечаем привязку к транспортному потоку выполненной
		state.streamBound = true;
		// Устанавливаем версию HTTP запроса
		state.request->version = proto::http::version_t::HTTP1_1;
		// Обновляем провайдер заголовков под фактическую версию протокола
		state.requestHeaders.provider(state.request.get());
		// Устанавливаем метод запроса для разбора ожидаемого ответа
		this->_parser.method(state.request->method);
		// Запоминаем идентификатор активного запроса соединения
		this->_active = state.rid;
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим запрос в стандартный поток вывода
			this->debugRequest(state);
		#endif
		// Отправляем заголовки запроса парсером HTTP/1.1
		this->_request.sendHeaders(state.requestHeaders, endStream);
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
bool awh::client::Web::Http1::sendTrailersImpl(state_t & state, const proto::http::headers_t & trailers) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Запоминаем идентификатор активного запроса соединения
		this->_active = state.rid;
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим трейлеры запроса в стандартный поток вывода
			this->debugHeaders("REQUEST TRAILERS", trailers);
		#endif
		// Отправляем трейлеры запроса с завершением сообщения
		this->_request.sendHeaders(trailers, true);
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
size_t awh::client::Web::Http1::sendDataImpl(state_t & state, const void * buffer, const size_t size, const bool endStream) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Запоминаем идентификатор активного запроса соединения
		this->_active = state.rid;
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим тело запроса в стандартный поток вывода
			this->debugRequestBody(buffer, size);
		#endif
		// Отправляем фрагмент тела запроса парсером HTTP/1.1
		return this->_request.sendData(buffer, size, endStream);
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
bool awh::client::Web::Http1::start() noexcept {
	// Протокол HTTP/1.1 готов к отправке запросов сразу
	return true;
}
/**
 * @brief Метод подготовки фронта HTTP/1.1 к работе поверх нового соединения
 *
 */
void awh::client::Web::Http1::reconnect() noexcept {
	// Сбрасываем транспортное состояние базового фронта
	front_t::reconnect();
	// Сбрасываем идентификатор активного запроса прежнего соединения
	this->_active = 0;
	// Готовим парсер ответа к разбору нового соединения
	this->_parser.reset();
	// Готовим парсер запроса к отправке нового запроса
	this->_request.reset();
	// Сбрасываем состояние отправителя после завершённого прежнего запроса
	this->_request.resetSender();
}
/**
 * @brief Метод обработки освобождения очереди отправки соединения
 *
 * @param room объём освободившейся очереди отправки
 *
 */
void awh::client::Web::Http1::available(const size_t room) noexcept {
	// Досылаем очередь октетов соединения
	front_t::available(room);
	// Ищем состояние активного запроса
	state_t * current = this->state(this->_active);
	// Если очередь тела активного запроса не пуста - досылаем её
	if((current != nullptr) && !current->pending.empty())
		// Досылаем очередь тела запроса
		this->flushData(*current);
}
/**
 * @brief Метод обработки получения октетов соединения
 *
 * @param buffer буфер входящих октетов
 * @param size   размер буфера входящих октетов
 *
 */
void awh::client::Web::Http1::read(const uint8_t * buffer, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если октеты не переданы - обрабатывать нечего
		if((buffer == nullptr) || (size == 0))
			// Выходим из метода
			return;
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
			// Если разбор ответа завершился ошибкой - сообщаем об ошибке
			if(this->_parser.status() == proto::http::parser_t::status_t::ERROR){
				// Получаем название ошибки разбора
				const string_view name = this->_parser.errorName();
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("HTTP/1 response parsing failed with error %.*s", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::WARNING, static_cast <int32_t> (name.size()), name.data());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("HTTP/1 response parsing failed with error %.*s", log::flag_t::WARNING, static_cast <int32_t> (name.size()), name.data());
				#endif
				// Выходим из цикла разбора
				break;
			}
			// Если сообщение полностью разобрано - готовим парсер к следующему
			if(this->_parser.status() == proto::http::parser_t::status_t::COMPLETE){
				// Сбрасываем парсер для разбора следующего ответа
				this->_parser.reset();
				// Если парсер не обработал октеты - прерываем разбор
				if(used == 0)
					// Выходим из цикла разбора
					break;
			// Если парсер не обработал октеты или сообщение не завершено - ждём остальные данные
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
 * @param client фасад клиента WEB
 *
 */
awh::client::Web::Http1::Http1(web_t & client) noexcept :
 front_t(client), _active(0),
 _parser(proto::http::direct_t::RESPONSE),
 _request(proto::http::direct_t::REQUEST) {
	// Подписываем парсер запроса на запись исходящих октетов в транспорт
	this->_request.on(proto::http::parser_http_t::write_callback_t([this](const void * buffer, const size_t size) noexcept {
		// Отправляем исходящие октеты в транспорт
		this->write(buffer, size);
	}));
	// Подписываем парсер запроса на готовность к приёму данных тела
	this->_request.on(proto::http::parser_http_t::writable_callback_t([this](const uint32_t) noexcept {
		// Ищем состояние активного запроса
		state_t * current = this->state(this->_active);
		// Если состояние запроса найдено
		if(current != nullptr){
			// Досылаем очередь тела запроса
			this->flushData(*current);
			// Если коллбэк готовности установлен
			if(this->_client._callback.is("writable"))
				// Уведомляем потребителя о готовности к отправке
				this->_client._callback.call <void (const uint64_t)> ("writable", current->rid);
		}
	}));
	// Подписываем парсер на фрагменты тела сообщения
	this->_parser.on(proto::http::parser_http_t::data_callback_t([this](const uint32_t, const void * buffer, const size_t size, const bool endStream) noexcept -> bool {
		// Обрабатываем фрагмент тела ответа сервера
		return this->data(this->_active, buffer, size, endStream);
	}));
	// Подписываем парсер на провайдер заголовков сообщения
	this->_parser.on(proto::http::parser_http_t::provider_callback_t([this](const uint32_t, const proto::http::provider_t * provider, const bool endStream) noexcept -> bool {
		// Обрабатываем провайдер ответа сервера
		return this->provider(this->_active, provider, endStream);
	}));
	// Подписываем парсер на фазы разбора сообщения
	this->_parser.on(proto::http::parser_http_t::phase_callback_t([this](const uint32_t, const proto::http::parser_t::phase_t phase, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Обрабатываем фазу разбора ответа сервера
		return this->phase(this->_active, phase, part);
	}));
	// Подписываем парсер на заголовки и трейлеры сообщения
	this->_parser.on(proto::http::parser_http_t::header_callback_t([this](const uint32_t, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Обрабатываем заголовок или трейлер ответа сервера
		return this->header(this->_active, name, value, part);
	}));
}
/**
 * @brief Деструктор класса протокольного фронта соединения HTTP/1.1
 *
 */
awh::client::Web::Http1::~Http1() noexcept = default;

/**
 * @file http2.cpp
 * @date 2026-12-03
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
 * @brief Реализация протокольного фронта HTTP/2 клиента HTTP-прокси
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "internal/front.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Метод остановки парсера HTTP/2
 *
 */
void awh::client::http_proxy_t::Http2::stop() noexcept {
	// Уничтожаем парсер HTTP/2
	this->_parser.reset();
	// Освобождаем состояние базового фронта
	this->front_t::stop();
}
/**
 * @brief Метод запуска парсера HTTP/2
 *
 * @return результат запуска фронта
 *
 */
bool awh::client::http_proxy_t::Http2::start() noexcept {
	// Останавливаем предыдущую сессию
	this->stop();
	// Помечаем протокольный обмен активным
	this->_active = true;
	// Создаём параметры SETTINGS клиента
	awh::proto::http::parser_http2_t::settings_t settings;
	// Запрещаем push-запросы
	settings.enablePush = 0;
	// Разрешаем установление туннелей CONNECT
	settings.enableConnectProtocol = 1;
	// Создаём парсер ответов HTTP/2
	this->_parser = make_unique <awh::proto::http::parser_http2_t> (awh::proto::http::direct_t::RESPONSE);
	// Применяем параметры SETTINGS
	this->_parser->settings(settings);
	// Устанавливаем пороги выдачи данных парсера HTTP/2
	this->_parser->sendWaterMarks(awh::proto::http::parser_http2_t::SEND_HIGH_WATER, awh::proto::http::parser_http2_t::SEND_LOW_WATER);
	// Подписываем готовность потока к дальнейшей отправке
	this->_parser->on(awh::proto::http::parser_http2_t::writable_callback_t([this](const uint32_t sid) noexcept {
		// Досылаем данные активного потока после короткой записи
		if(sid == this->_sid)
			// Продолжаем отправку накопленных данных
			this->flush(sid);
	}));
	// Подписываем отправку кадров HTTP/2
	this->_parser->on(awh::proto::http::parser_http2_t::written_callback_t([this](const void * data, const size_t size) noexcept -> size_t {
		// Отправляем кадры с учётом TLS к прокси
		return this->_owner.sendToProxy(data, size);
	}));
	// Подписываем применение SETTINGS прокси
	this->_parser->on(awh::proto::http::parser_http2_t::settings_callback_t([this]() noexcept {
		// Увеличиваем начальное окно приёма соединения
		this->_parser->sendWindowUpdate(0, static_cast <uint32_t> (awh::proto::http::h2::proto::MAX_WINDOW_SIZE - awh::proto::http::h2::proto::DEFAULT_WINDOW_SIZE));
	}));
	// Подписываем закрытие потока прокси
	this->_parser->on(awh::proto::http::parser_http2_t::close_callback_t([this](const uint32_t sid, [[maybe_unused]] const awh::proto::http::parser_http2_t::error_t) noexcept {
		// Обрабатываем обрыв потока до завершения ответа
		this->abort(sid);
	}));
	// Подписываем готовность головы ответа
	this->_parser->on(awh::proto::http::parser_http2_t::provider_callback_t([this](const uint32_t sid, const awh::proto::http::provider_t * provider, const bool endStream) noexcept -> bool {
		// Ищем состояние активного потока
		stream_t * stream = this->state(sid);
		// Если поток не найден либо провайдер трейлеров получен — продолжаем разбор
		if((stream == nullptr) || (provider == nullptr))
			// Продолжаем разбор
			return true;
		// Передаём голову ответа в HTTP/1-модуль
		return this->head(*stream, provider, endStream);
	}));
	// Подписываем приём тела ответа и данных туннеля
	this->_parser->on(awh::proto::http::parser_http2_t::data_callback_t([this](const uint32_t sid, const void * data, const size_t size, const bool endStream) noexcept -> bool {
		// Ищем состояние активного потока
		stream_t * stream = this->state(sid);
		// Если поток не найден — продолжаем разбор
		if(stream == nullptr)
			// Продолжаем разбор
			return true;
		// Обрабатываем порцию данных ответа
		this->data(*stream, data, size, endStream);
		// Возвращаем окно приёма потока
		this->_parser->sendWindowUpdate(sid, static_cast <uint32_t> (size));
		// Возвращаем окно приёма соединения
		this->_parser->sendWindowUpdate(0, static_cast <uint32_t> (size));
		// Продолжаем разбор
		return true;
	}));
	// Подписываем ошибку уровня соединения
	this->_parser->on(awh::proto::http::parser_http2_t::error_callback_t([this]([[maybe_unused]] const awh::proto::http::parser_http2_t::error_t, [[maybe_unused]] const string_view) noexcept {
		// Запоминаем ошибку уровня соединения
		this->_failed = true;
	}));
	// Подписываем получение полей заголовков и трейлеров ответа
	this->_parser->on(awh::proto::http::parser_http2_t::header_callback_t([this](const uint32_t sid, const string_view name, const string_view value, const awh::proto::http::parser_t::part_t part) noexcept -> bool {
		// Ищем состояние активного потока
		stream_t * stream = this->state(sid);
		// Если поток не найден — продолжаем разбор
		if(stream == nullptr)
			// Продолжаем разбор
			return true;
		// Дописываем поле заголовков либо трейлеров
		if(part == awh::proto::http::parser_t::part_t::TRAILER)
			// Сохраняем поле трейлера
			stream->trailers.emplace_back(string(name), string(value));
		// Дописываем поле заголовков
		else stream->fields.emplace_back(string(name), string(value));
		// Продолжаем разбор
		return true;
	}));
	// Отправляем преамбулу вместе с параметрами SETTINGS
	this->_parser->sendPreface();
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод дочистки неотправленного хвоста кадров HTTP/2
 *
 */
void awh::client::http_proxy_t::Http2::drain() noexcept {
	// Если парсер HTTP/2 создан — дочищаем неотправленный хвост
	if(this->_parser != nullptr)
		// Дочищаем неотправленный хвост кадров
		this->_parser->drain();
}
/**
 * @brief Метод выдачи накопленных данных потока HTTP/2
 *
 * @param sid идентификатор потока
 * @return    результат выдачи данных
 *
 */
bool awh::client::http_proxy_t::Http2::flush(const uint64_t sid) noexcept {
	// Ищем состояние потока
	stream_t * stream = this->state(sid);
	// Если состояние не найдено или выведено из работы — выдача невозможна
	if((stream == nullptr) || stream->retired || (this->_parser == nullptr))
		// Возвращаем отрицательный результат
		return false;
	// Если сигнал готовности пришёл реентерабельно — откладываем повторную выдачу
	if(stream->sending){
		// Запоминаем необходимость повторной выдачи
		stream->wakeup = true;
		// Возвращаем положительный результат
		return true;
	}
	// Помечаем активную передачу данных
	stream->sending = true;
	/**
	 * Передаём данные порциями до короткого приёма либо опустошения очереди
	 */
	while(!stream->dataQueue.empty()){
		// Сбрасываем признак повторной выдачи перед обращением к парсеру
		stream->wakeup = false;
		// Размер очередной порции данных
		const size_t chunk = ::min(stream->dataQueue.size(), static_cast <size_t> (awh::proto::http::parser_http2_t::SEND_HIGH_WATER));
		// Признак финальной порции данных потока
		const bool last = (stream->end && (chunk == stream->dataQueue.size()));
		// Число октетов, принятых парсером
		const size_t sent = this->_parser->sendData(static_cast <uint32_t> (stream->sid), stream->dataQueue.data(), chunk, last);
		// Если парсер не принял данных — прекращаем выдачу
		if(sent == 0)
			// Прекращаем выдачу до открытия окна
			break;
		// Удаляем принятую часть из очереди потока
		stream->dataQueue.erase(0, sent);
		// Если финальная порция принята целиком — повторный END_STREAM не отправляем
		if(last && (sent == chunk))
			// Снимаем отложенный признак завершения потока
			stream->end = false;
		// Если принята не вся порция — ждём готовности потока
		if(sent < chunk)
			// Прекращаем выдачу до сигнала готовности
			break;
	}
	// Снимаем защиту очереди от реентерабельного изменения
	stream->sending = false;
	// Если готовность пришла во время передачи — повторяем выдачу
	if(stream->wakeup && !stream->dataQueue.empty()){
		// Сбрасываем признак повторной выдачи
		stream->wakeup = false;
		// Повторяем выдачу с актуальным состоянием очереди
		return this->flush(stream->sid);
	}
	// Если очередь опустела и поток помечен к завершению
	if(stream->dataQueue.empty() && stream->end && !stream->retired){
		// Отправляем пустой кадр DATA с признаком завершения потока
		this->_parser->sendData(static_cast <uint32_t> (stream->sid), nullptr, 0, true);
		// Снимаем признак завершения потока
		stream->end = false;
	}
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод разбора кадров HTTP/2
 *
 * @param buffer буфер входящих данных
 * @param size   размер входящих данных
 *
 */
void awh::client::http_proxy_t::Http2::parse(const void * buffer, const size_t size) noexcept {
	// Если парсер HTTP/2 создан
	if(this->_parser != nullptr){
		// Разбираем входящие кадры HTTP/2
		this->_parser->parse(buffer, size);
		// Обслуживаем отложенные состояния потока
		this->service();
	}
	// Если возникла ошибка уровня соединения — закрываем прокси
	if(this->_failed)
		// Завершаем соединение с прокси
		this->_owner.close();
	// Если поток оборван прокси до завершения ответа — уведомляем модуль об обрыве
	else if(this->_aborted) {
		// Сбрасываем признак обрыва потока
		this->_aborted = false;
		// Уведомляем модуль HTTP/1.x об обрыве недоставленного ответа
		this->_owner.eof();
	}
}
/**
 * @brief Метод открытия потока и отправки заголовков HTTP/2
 *
 * @param headers заголовки запроса
 * @param body    тело запроса
 * @return        результат отправки заголовков
 *
 */
bool awh::client::http_proxy_t::Http2::request(const awh::proto::http::headers_t & headers, const string & body) noexcept {
	// Если парсер HTTP/2 отсутствует — запрос отправить нельзя
	if(this->_parser == nullptr)
		// Возвращаем отрицательный результат
		return false;
	// Получаем идентификатор нового потока
	const uint32_t sid = this->_parser->nextStreamId();
	// Если идентификатор потока не получен
	if(sid == 0)
		// Возвращаем отрицательный результат
		return false;
	// Создаём состояние нового потока
	auto stream = this->_streams.try_emplace(sid);
	// Состояние нового потока
	stream_t & state = stream.first->second;
	// Запоминаем идентификатор потока транспорта
	state.sid = sid;
	// Снимаем отложенное завершение потока: очередь нового обмена пуста
	state.end = false;
	// Снимаем признак выданного ответа
	state.ended = false;
	// Снимаем признак ответа без тела
	state.empty = false;
	// Снимаем сигнал готовности, пришедший реентерабельно в прошлом обмене
	state.wakeup = false;
	// Снимаем признак установленного туннеля
	state.tunnel = false;
	// Снимаем признак выведенного из работы потока
	state.retired = false;
	// Снимаем защиту очереди от реентерабельного изменения
	state.sending = false;
	// Очищаем поля заголовков ответа прошлого обмена
	state.fields.clear();
	// Очищаем трейлеры прошлого обмена
	state.trailers.clear();
	// Очищаем очередь неотправленных данных прошлого обмена
	state.dataQueue.clear();
	// Определяем метод запроса
	const awh::proto::http::request_t * meta = static_cast <const awh::proto::http::request_t *> (headers.provider());
	// Запоминаем признак запроса без тела ответа
	state.head = (meta->method == awh::proto::http::method_t::HEAD);
	// Признак запроса CONNECT
	const bool connect = (meta->method == awh::proto::http::method_t::CONNECT);
	// Назначаем поток активным
	this->_sid = sid;
	// Отправляем заголовки запроса без END_STREAM для CONNECT
	this->_parser->sendHeaders(sid, headers, body.empty() && !connect, "http");
	// Возвращаем результат постановки тела запроса в очередь
	return this->queue(reinterpret_cast <const uint8_t *> (body.data()), body.size(), !body.empty());
}
/**
 * @brief Метод постановки данных потока HTTP/2 в очередь
 *
 * @param buffer    буфер данных потока
 * @param size      размер данных потока
 * @param endStream признак завершения потока
 * @param sid       идентификатор потока, ноль для активного потока
 * @return          результат постановки данных в очередь
 *
 */
bool awh::client::http_proxy_t::Http2::queue(const uint8_t * buffer, const size_t size, const bool endStream, const uint64_t sid) noexcept {
	// Ищем состояние потока
	stream_t * stream = this->state(sid);
	// Если состояние не найдено или выведено из работы — данные не принимаем
	if((stream == nullptr) || stream->retired || (this->_parser == nullptr))
		// Возвращаем отрицательный результат
		return false;
	// Если буфер данных непустой — дописываем его в очередь потока
	if(size > 0)
		// Дописываем данные в очередь кадров DATA
		stream->dataQueue.append(reinterpret_cast <const char *> (buffer), size);
	// Если получен признак завершения потока — запоминаем его
	if(endStream)
		// Помечаем завершение потока после выдачи очереди
		stream->end = true;
	// Передаём накопленные данные парсеру
	return this->flush(stream->sid);
}
/**
 * @brief Конструктор фронта HTTP/2
 *
 * @param owner фасад клиента HTTP-прокси
 *
 */
awh::client::http_proxy_t::Http2::Http2(http_proxy_t & owner) noexcept :
 front_t(owner), _parser(nullptr) {}

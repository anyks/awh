/**
 * @file http3.cpp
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
 * @brief Реализация протокольного фронта HTTP/3 клиента HTTP-прокси
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <algorithm>

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "internal/front.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Метод применения завершения потоков, отмеченных секцией трейлеров
 *
 */
void awh::client::http_proxy_t::Http3::apply() noexcept {
	// Если парсер HTTP/3 отсутствует — завершать нечего
	if(this->_parser == nullptr)
		// Выходим из метода
		return;
	// Забираем потоки, отмеченные секцией трейлеров
	const vector <uint64_t> ended = ::move(this->_ended);
	// Очищаем список отмеченных потоков до выхода в разбор
	this->_ended.clear();
	/**
	 * Применяем завершение отмеченных потоков
	 */
	for(const uint64_t sid : ended)
		// Завершаем приём сообщения потока признаком транспорта
		this->_parser->parse(sid, nullptr, 0, true);
}
/**
 * @brief Метод остановки парсера HTTP/3
 *
 */
void awh::client::http_proxy_t::Http3::stop() noexcept {
	// Уничтожаем парсер HTTP/3
	this->_parser.reset();
	// Освобождаем состояние базового фронта
	this->front_t::stop();
}
/**
 * @brief Метод запуска парсера HTTP/3
 *
 * @return результат запуска фронта
 *
 */
bool awh::client::http_proxy_t::Http3::start() noexcept {
	// Останавливаем предыдущую сессию
	this->stop();
	// Помечаем протокольный обмен активным
	this->_active = true;
	// Создаём параметры SETTINGS клиента
	proto::http::parser_http3_t::settings_t settings;
	// Отключаем HTTP Datagram
	settings.datagram = false;
	// Создаём парсер ответов HTTP/3
	this->_parser = make_unique <proto::http::parser_http3_t> (proto::http::direct_t::RESPONSE);
	// Применяем параметры SETTINGS
	this->_parser->settings(settings);
	// Устанавливаем пороги выдачи данных парсера HTTP/3
	this->_parser->sendWaterMarks(proto::http::parser_http3_t::SEND_HIGH_WATER, proto::http::parser_http3_t::SEND_LOW_WATER);
	// Устанавливаем пороги буфера отправки потоков QUIC
	this->_owner.sendWaterMarks(proto::http::parser_http3_t::SEND_HIGH_WATER, proto::http::parser_http3_t::SEND_LOW_WATER);
	// Подписываем открытие служебных потоков HTTP/3
	this->_parser->on(proto::http::parser_http3_t::open_callback_t([this]() noexcept -> int64_t {
		// Открываем однонаправленный поток QUIC
		const uint64_t sid = this->_owner.open(true);
		// Если поток не открыт — сообщаем парсеру о повторе позже
		if(sid == proto::quic::connection_t::INVALID_STREAM)
			// Возвращаем отрицательный результат
			return -1;
		// Возвращаем идентификатор открытого потока
		return static_cast <int64_t> (sid);
	}));
	// Подписываем готовность потока к дальнейшей отправке
	this->_parser->on(proto::http::parser_http3_t::writable_callback_t([this](const uint64_t sid, const size_t) noexcept {
		// Досылаем данные выбранного потока
		this->flush(sid);
	}));
	// Подписываем ошибку уровня соединения
	this->_parser->on(proto::http::parser_http3_t::error_callback_t([this](const proto::http::parser_http3_t::error_t error, const string_view message) noexcept {
		// Запоминаем ошибку уровня соединения
		this->_failed = true;
		// Завершаем соединение с указанной ошибкой
		this->_owner.close(static_cast <uint64_t> (error), message);
	}));
	// Подписываем отправку байтов в потоки HTTP/3
	this->_parser->on(proto::http::parser_http3_t::write_callback_t([this](const uint64_t sid, const void * data, const size_t size, const bool fin) noexcept {
		// Сохраняем кадр до полной приёмки транспортом
		auto & pending = this->_wire[sid];
		// Дописываем неотправленный кадр
		if(size > 0)
			// Сохраняем байты кадра
			pending.first.append(static_cast <const char *> (data), size);
		// Сохраняем запрос завершения потока
		pending.second = (pending.second || fin);
		// Досылаем накопленные кадры
		this->flushWire(sid);
	}));
	// Подписываем приём тела ответа и данных туннеля
	this->_parser->on(proto::http::parser_http3_t::data_callback_t([this](const uint64_t sid, const void * data, const size_t size, const bool endStream) noexcept -> bool {
		// Ищем состояние активного потока
		stream_t * stream = this->state(sid);
		// Если поток не найден — продолжаем разбор
		if(stream == nullptr)
			// Продолжаем разбор
			return true;
		// Обрабатываем порцию данных ответа
		this->data(*stream, data, size, endStream);
		// Продолжаем разбор
		return true;
	}));
	// Подписываем готовность головы ответа
	this->_parser->on(proto::http::parser_http3_t::provider_callback_t([this](const uint64_t sid, const proto::http::provider_t * provider, const bool endStream) noexcept -> bool {
		// Ищем состояние активного потока
		stream_t * stream = this->state(sid);
		// Если поток не найден либо провайдер трейлеров получен — продолжаем разбор
		if((stream == nullptr) || (provider == nullptr))
			// Продолжаем разбор
			return true;
		// Передаём голову ответа в HTTP/1-модуль
		return this->head(*stream, provider, endStream);
	}));
	// Подписываем завершение сообщения потока HTTP/3
	this->_parser->on(proto::http::parser_http3_t::phase_callback_t([this](const uint64_t sid, const proto::http::parser_http3_t::phase_t phase, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Секция трейлеров на транспорте SCTP несёт завершение потока
		if(this->sctp() && (phase == proto::http::parser_http3_t::phase_t::END) && (part == proto::http::parser_t::part_t::TRAILER)){
			// Запоминаем поток, завершение которого применяется после разбора кадров
			this->_ended.push_back(sid);
			// Продолжаем разбор
			return true;
		}
		// Ищем состояние активного потока
		stream_t * stream = this->state(sid);
		// FIN потока мог прийти отдельно от последнего кадра DATA
		if((stream != nullptr) && (phase == proto::http::parser_http3_t::phase_t::END) &&
		   (part == proto::http::parser_t::part_t::NONE) && !stream->tunnel)
			// Завершаем ответ в HTTP/1-модуле
			this->finish(*stream);
		// Продолжаем разбор
		return true;
	}));
	// Подписываем запрос обрыва потока
	this->_parser->on(proto::http::parser_http3_t::abort_callback_t([this](const uint64_t sid, [[maybe_unused]] const proto::http::parser_http3_t::error_t, [[maybe_unused]] const bool) noexcept {
		// Обрабатываем обрыв потока до завершения ответа
		this->abort(sid);
	}));
	// Подписываем получение полей заголовков и трейлеров ответа
	this->_parser->on(proto::http::parser_http3_t::header_callback_t([this](const uint64_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Ищем состояние активного потока
		stream_t * stream = this->state(sid);
		// Если поток не найден — продолжаем разбор
		if(stream == nullptr)
			// Продолжаем разбор
			return true;
		// Дописываем поле заголовков либо трейлеров
		if(part == proto::http::parser_t::part_t::TRAILER)
			// Сохраняем поле трейлера
			stream->trailers.emplace_back(string(name), string(value));
		// Дописываем поле заголовков
		else stream->fields.emplace_back(string(name), string(value));
		// Продолжаем разбор
		return true;
	}));
	// Отправляем параметры SETTINGS и открываем служебные потоки
	this->_parser->sendSettings();
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод дочистки неотправленного хвоста кадров HTTP/3
 *
 */
void awh::client::http_proxy_t::Http3::drain() noexcept {
	// Потоки с неотправленным хвостом кадров
	vector <uint64_t> streams;
	/**
	 * Перебираем неотправленные байты потоков
	 */
	for(const auto & item : this->_wire)
		// Запоминаем идентификатор потока с неотправленным хвостом
		streams.push_back(item.first);
	/**
	 * Досылаем хвост каждого потока
	 */
	for(const uint64_t sid : streams)
		// Досылаем байты потока транспорта
		this->flushWire(sid);
}
/**
 * @brief Метод выдачи накопленных данных потока HTTP/3
 *
 * @param sid идентификатор потока
 * @return    результат выдачи данных
 *
 */
bool awh::client::http_proxy_t::Http3::flush(const uint64_t sid) noexcept {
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
	// Досылаем байты транспорта перед новой порцией DATA
	this->flushWire(stream->sid);
	/**
	 * Передаём данные порциями до короткого приёма либо опустошения очереди
	 */
	while(!stream->dataQueue.empty()){
		// Сбрасываем признак повторной выдачи перед обращением к парсеру
		stream->wakeup = false;
		// Размер очередной порции данных
		const size_t chunk = ::min(stream->dataQueue.size(), static_cast <size_t> (proto::http::parser_http3_t::SEND_HIGH_WATER));
		// Признак финальной порции данных потока: на SCTP завершение потока несёт секция трейлеров
		const bool last = (!this->sctp() && stream->end && (chunk == stream->dataQueue.size()));
		// Число октетов, принятых парсером
		const size_t sent = this->_parser->sendData(stream->sid, stream->dataQueue.data(), chunk, last);
		// Если парсер не принял данных — прекращаем выдачу
		if(sent == 0)
			// Прекращаем выдачу до открытия окна
			break;
		// Удаляем принятую часть из очереди потока
		stream->dataQueue.erase(0, sent);
		// Если финальная порция принята целиком — повторный FIN не отправляем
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
		// Если соединение работает по протоколу SCTP — завершение потока несёт секция трейлеров
		if(this->sctp()){
			// Туннель завершения потока не несёт: его завершает закрытие ассоциации
			if(!stream->tunnel){
				// Поля секции трейлеров, завершающей поток
				vector <proto::http::h3::qpack::field_t> fields;
				// Отправляем секцию трейлеров, завершая ею поток
				this->_parser->sendHeaders(stream->sid, fields, true);
			}
		// Иначе завершение потока несёт признак транспорта
		} else
			// Отправляем пустой кадр DATA с признаком завершения потока
			this->_parser->sendData(stream->sid, nullptr, 0, true);
		// Снимаем признак завершения потока
		stream->end = false;
	}
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод открытия потока и отправки заголовков HTTP/3
 *
 * @param headers заголовки запроса
 * @param body    тело запроса
 * @return        результат отправки заголовков
 *
 */
bool awh::client::http_proxy_t::Http3::request(const proto::http::headers_t & headers, const string & body) noexcept {
	// Если парсер HTTP/3 отсутствует — запрос отправить нельзя
	if(this->_parser == nullptr)
		// Возвращаем отрицательный результат
		return false;
	// Открываем двунаправленный поток запроса
	const uint64_t sid = this->_owner.open(false);
	// Если поток не открыт
	if(sid == proto::quic::connection_t::INVALID_STREAM)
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
	// Снимаем признак ответа без тела
	state.empty = false;
	// Снимаем признак выданного ответа
	state.ended = false;
	// Снимаем признак установленного туннеля
	state.tunnel = false;
	// Снимаем сигнал готовности, пришедший реентерабельно в прошлом обмене
	state.wakeup = false;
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
	const proto::http::request_t * meta = static_cast <const proto::http::request_t *> (headers.provider());
	// Запоминаем признак запроса без тела ответа
	state.head = (meta->method == proto::http::method_t::HEAD);
	// Признак запроса CONNECT
	const bool connect = (meta->method == proto::http::method_t::CONNECT);
	// Назначаем поток активным
	this->_sid = sid;
	// Признак завершения потока вместе с заголовками запроса
	const bool endStream = (body.empty() && !connect);
	// Отправляем заголовки запроса без FIN для CONNECT
	this->_parser->sendHeaders(sid, headers, (this->sctp() ? false : endStream), "http");
	// На транспорте SCTP завершение потока несёт секция трейлеров
	if(this->sctp() && endStream){
		// Поля секции трейлеров, завершающей поток
		vector <proto::http::h3::qpack::field_t> fields;
		// Отправляем секцию трейлеров, завершая ею поток
		this->_parser->sendHeaders(sid, fields, true);
	}
	// Возвращаем результат постановки тела запроса в очередь
	return this->queue(reinterpret_cast <const uint8_t *> (body.data()), body.size(), !body.empty());
}
/**
 * @brief Метод разбора данных потока HTTP/3
 *
 * @param sid  идентификатор потока
 * @param data данные потока
 * @param size размер данных
 * @param fin  признак завершения потока
 *
 */
void awh::client::http_proxy_t::Http3::parse(const uint64_t sid, const void * data, const size_t size, const bool fin) noexcept {
	// Если парсер HTTP/3 создан
	if(this->_parser != nullptr){
		// На транспорте SCTP граница записи поток HTTP/3 не завершает
		const bool end = (this->sctp() ? (size == 0) : fin);
		// Разбираем кадры выбранного потока
		this->_parser->parse(sid, static_cast <const uint8_t *> (data), size, end);
		// Применяем завершение потоков, отмеченных секцией трейлеров
		this->apply();
		// Обслуживаем отложенные состояния потока
		this->service();
	}
	// Если поток оборван прокси до завершения ответа — уведомляем модуль об обрыве
	if(this->_aborted){
		// Сбрасываем признак обрыва потока
		this->_aborted = false;
		// Уведомляем модуль HTTP/1.x об обрыве недоставленного ответа
		this->_owner.eof();
	}
}
/**
 * @brief Метод постановки данных потока HTTP/3 в очередь
 *
 * @param buffer    буфер данных потока
 * @param size      размер данных потока
 * @param endStream признак завершения потока
 * @param sid       идентификатор потока, ноль для активного потока
 * @return          результат постановки данных в очередь
 *
 */
bool awh::client::http_proxy_t::Http3::queue(const uint8_t * buffer, const size_t size, const bool endStream, const uint64_t sid) noexcept {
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
 * @brief Конструктор фронта HTTP/3
 *
 * @param owner фасад клиента HTTP-прокси
 *
 */
awh::client::http_proxy_t::Http3::Http3(http_proxy_t & owner) noexcept :
 front_t(owner), _parser(nullptr) {}

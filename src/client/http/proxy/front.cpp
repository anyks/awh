/**
 * @file front.cpp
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
 * @brief Реализация базового протокольного фронта клиента HTTP-прокси
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../../include/sys/fmk.hpp"
#include "../../../../include/proto/http/parser/http1/http.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "internal/front.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Конструктор класса состояния одного потока (RFC 9113 §5.1)
 *
 */
awh::client::HttpProxy::Front::Stream::Stream() noexcept :
 end(false), head(false), empty(false), ended(false), tunnel(false),
 wakeup(false), sending(false), retired(false), sid(0), dataQueue{""} {}

/**
 * @brief Метод обслуживания отложенных состояний и следующего запроса
 *
 */
void awh::client::HttpProxy::Front::service() noexcept {
	/**
	 * Удаление отложенных состояний завершённых потоков
	 */
	for(const auto & stream : this->_retired)
		// Удаляем состояние завершённого потока
		this->_streams.erase(stream.sid);
	// Освобождаем отложенные состояния
	this->_retired.clear();
	// Если очередь FORWARD пуста, повторное подключение не требуется
	if((this->_owner._params.type == event::type_t::STREAM) &&
	   (this->_owner._ctx.state == proto::http::proxy::client_t::state_t::NONE) &&
	   (this->_owner._ctx.mode == proto::http::proxy::client_t::mode_t::FORWARD))
		// Отключаем переподключение после завершения очереди
		this->_owner._unit->client.setOption(this->_owner._id.eid, event::options::AUTO_RECONNECT, false);
	// Если накоплен следующий запрос или требуется повторная авторизация
	if(this->_resume && ((this->_owner._ctx.state == proto::http::proxy::client_t::state_t::REQUEST) || (this->_owner._ctx.state == proto::http::proxy::client_t::state_t::AUTH))){
		// Сбрасываем признак отправки следующего запроса
		this->_resume = false;
		// Отправляем следующий запрос
		this->_owner.sendRequest();
	// Иначе сбрасываем отложенный запрос
	} else this->_resume = false;
}
/**
 * @brief Метод проверки работы соединения по протоколу SCTP
 *
 * @return признак работы соединения по протоколу SCTP
 *
 */
bool awh::client::HttpProxy::Front::sctp() const noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Определение протокола SCTP собирается лишь на системах с нативным SCTP
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Определяем протокол и тип сокета транспорта клиента
		result = (
			(this->_owner._params.protocol == event::protocol_t::SCTP) &&
			(this->_owner._params.type == event::type_t::SEQPACKET)
		);
	#endif
	// Выводим результат
	return result;
}
/**
 * @brief Метод завершения ответа в модуле HTTP/1.x
 *
 * @param stream состояние потока
 *
 */
void awh::client::HttpProxy::Front::finish(stream_t & stream) noexcept {
	// Если ответ уже завершён либо установлен туннель
	if(stream.ended || stream.tunnel)
		// Выходим из метода
		return;
	// Помечаем ответ завершённым
	stream.ended = true;
	// Завершающий chunked-кадр
	string wire = (stream.empty ? "" : "0\r\n");
	/**
	 * Дописываем полученные трейлеры
	 */
	for(const auto & trailer : stream.trailers)
		// Дописываем поле трейлера
		wire += (trailer.first + ": " + trailer.second + "\r\n");
	// Если ответ имеет тело
	if(!stream.empty){
		// Завершаем тело ответа
		wire += "\r\n";
		// Передаём завершение ответа в HTTP/1-модуль
		this->_owner._proxy.parse(reinterpret_cast <const uint8_t *> (wire.data()), wire.size(), this->_owner._ctx);
	}
	// Помечаем поток выведенным из работы
	stream.retired = true;
	// Сбрасываем идентификатор активного потока
	this->_sid = proto::quic::connection_t::INVALID_STREAM;
	// Откладываем разрушение состояния потока до выхода из парсера
	this->_retired.push_back(::move(stream));
	// Следующий запрос отправляется после выхода из парсера
	this->_resume = true;
}
/**
 * @brief Метод обработки обрыва потока прокси до завершения ответа
 *
 * @param sid идентификатор оборванного потока
 *
 */
void awh::client::HttpProxy::Front::abort(const uint64_t sid) noexcept {
	// Ищем состояние оборванного потока
	stream_t * stream = this->state(sid);
	// Если состояние не найдено либо ответ уже завершён — обрывать нечего
	if((stream == nullptr) || stream->ended)
		// Выходим из метода
		return;
	// Помечаем поток выведенным из работы
	stream->retired = true;
	// Сбрасываем идентификатор активного потока
	this->_sid = proto::quic::connection_t::INVALID_STREAM;
	// Откладываем разрушение состояния потока до выхода из парсера
	this->_retired.push_back(::move(*stream));
	// Запоминаем обрыв недоставленного ответа
	this->_aborted = true;
}
/**
 * @brief Метод досылки байтов потока транспорта
 *
 * @param sid идентификатор потока транспорта
 *
 */
void awh::client::HttpProxy::Front::flushWire(const uint64_t sid) noexcept {
	// Повторный вход в досылку из синхронного события недопустим
	if(this->_flushing)
		// Выходим из метода
		return;
	// Помечаем выполнение досылки
	this->_flushing = true;
	// Признак работы соединения по протоколу SCTP
	const bool sctp = this->sctp();
	// Ищем накопленные байты потока
	auto item = this->_wire.find(sid);
	// Если байты найдены
	if(item != this->_wire.end()){
		// Ссылка на буфер байтов потока
		auto & pending = item->second;
		/**
		 * Досылаем буфер до полной приёмки
		 */
		while(!pending.first.empty()){
			// Число байт, принятых транспортом: на SCTP каждая отправка несёт границу записи
			const size_t sent = this->_owner.client_t::send(sid, pending.first.data(), pending.first.size(), sctp);
			// Если транспорт не принял данные — ожидаем следующего события
			if(sent == 0)
				// Прерываем досылку
				break;
			// Удаляем принятую часть буфера
			pending.first.erase(0, sent);
		}
		// Если буфер опустошён
		if(pending.first.empty()){
			// Если запрошено завершение потока — передаём его транспорту
			if(pending.second && !sctp)
				// Передаём завершение потока транспорту
				this->_owner.client_t::send(sid, nullptr, 0, true);
			// Удаляем опустошённую запись
			this->_wire.erase(item);
		}
	}
	// Снимаем признак выполнения досылки
	this->_flushing = false;
}
/**
 * @brief Метод поиска состояния потока
 *
 * @param sid идентификатор потока, ноль для активного потока
 * @return    состояние потока либо nullptr
 *
 */
awh::client::HttpProxy::Front::stream_t * awh::client::HttpProxy::Front::state(const uint64_t sid) noexcept {
	// Идентификатор потока для поиска состояния
	const uint64_t streamId = ((sid != 0) ? sid : this->_sid);
	// Ищем состояние потока по идентификатору
	auto stream = this->_streams.find(streamId);
	// Возвращаем состояние потока либо nullptr
	return ((stream != this->_streams.end()) ? &stream->second : nullptr);
}
/**
 * @brief Метод проверки запрещённого заголовка HTTP
 *
 * @param name название заголовка
 * @return     признак запрещённого заголовка
 *
 */
bool awh::client::HttpProxy::Front::forbidden(const string_view name) noexcept {
	// Служебные поля соединения и кадрирование HTTP/1.x не переносятся
	return (
		(!name.empty() && (name.front() == ':')) ||
		fmk::compare(name, "upgrade") ||
		fmk::compare(name, "connection") ||
		fmk::compare(name, "keep-alive") ||
		fmk::compare(name, "content-length") ||
		fmk::compare(name, "proxy-connection") ||
		fmk::compare(name, "transfer-encoding")
	);
}
/**
 * @brief Метод передачи головы ответа в модуль HTTP/1.x
 *
 * @param provider  провайдер ответа
 * @param endStream признак завершения потока
 * @return          результат обработки головы
 *
 */
bool awh::client::HttpProxy::Front::head(stream_t & stream, const proto::http::provider_t * provider, const bool endStream) noexcept {
	// Если провайдер не является ответом
	if(provider->direct != proto::http::direct_t::RESPONSE)
		// Продолжаем разбор
		return true;
	// Получаем ответ прокси
	const proto::http::response_t & response = * static_cast <const proto::http::response_t *> (provider);
	// Ответы informational не передаются прикладному HTTP/1-модулю
	if((response.code >= 100) && (response.code < 200)){
		// Очищаем поля информационного ответа
		stream.fields.clear();
		// Очищаем трейлеры информационного ответа
		stream.trailers.clear();
		// Продолжаем разбор
		return true;
	}
	// Причина статуса для моста HTTP/1.x: HTTP/2 и HTTP/3 не передают reason phrase
	const string message = (response.message.empty() ? "Response" : response.message);
	// Формируем стартовую строку HTTP/1.1
	string wire = fmk::format("HTTP/1.1 %u %s\r\n", response.code, message.c_str());
	// Признак туннеля CONNECT
	stream.tunnel = ((this->_owner._ctx.mode == proto::http::proxy::client_t::mode_t::TUNNEL) && (response.code >= 200) && (response.code < 300));
	// Признак ответа без тела
	const bool empty = (response.code == 204) || (response.code == 205) || (response.code == 304) || stream.head;
	// Запоминаем признак ответа без тела
	stream.empty = empty;
	// HTTP/1-модуль завершает ответ 205 по явной нулевой длине
	if(response.code == 205)
		// Дописываем нулевую длину тела
		wire.append("Content-Length: 0\r\n");
	/**
	 * Переносим поля заголовков ответа
	 */
	for(const auto & header : stream.fields){
		// Пропускаем служебные поля соединения
		if(forbidden(header.first))
			// Переходим к следующему полю
			continue;
		// Дописываем поле ответа
		wire.append(header.first + ": " + header.second + "\r\n");
	}
	// Если ответ имеет тело, используем chunked-кадрирование HTTP/1.1
	if(!stream.tunnel && !empty)
		// Дописываем признак chunked-кадрирования
		wire.append("Transfer-Encoding: chunked\r\n");
	// Завершаем голову ответа
	wire.append("\r\n");
	// Передаём голову ответа в HTTP/1-модуль
	this->_owner._proxy.parse(reinterpret_cast <const uint8_t *> (wire.data()), wire.size(), this->_owner._ctx);
	// Если туннель установлен
	if(stream.tunnel)
		// Активируем прикладной обмен через туннель
		this->_owner.handshake();
	// Если поток завершён без отдельного тела
	else if(endStream || (empty && (response.code >= 200)))
		// Завершаем ответ в HTTP/1-модуле
		this->finish(stream);
	// Продолжаем разбор
	return true;
}
/**
 * @brief Метод передачи тела ответа в модуль HTTP/1.x
 *
 * @param stream    состояние потока
 * @param data      данные ответа
 * @param size      размер данных
 * @param endStream признак завершения потока
 *
 */
void awh::client::HttpProxy::Front::data(stream_t & stream, const void * data, const size_t size, const bool endStream) noexcept {
	// Если установлен туннель
	if(stream.tunnel){
		// Передаём данные прикладному обмену
		if(size > 0)
			// Выдаём данные туннеля
			this->_owner.tunnel(static_cast <const uint8_t *> (data), size);
	// Если ответ ещё не завершён и допускает тело
	} else if(!stream.ended && !stream.empty && (size > 0)) {
		// Формируем chunked-кадр HTTP/1.1
		string wire = fmk::format("%zx\r\n", size);
		// Дописываем данные кадра
		wire.append(reinterpret_cast <const char *> (data), size);
		// Дописываем завершение кадра
		wire.append("\r\n");
		// Передаём тело в HTTP/1-модуль
		this->_owner._proxy.parse(reinterpret_cast <const uint8_t *> (wire.data()), wire.size(), this->_owner._ctx);
	}
	// Если поток завершён
	if(endStream && !stream.tunnel)
		// Завершаем ответ в HTTP/1-модуле
		this->finish(stream);
}
/**
 * @brief Метод отправки очередного запроса выбранным протоколом
 *
 * @return результат постановки запроса в фронт
 *
 */
bool awh::client::HttpProxy::Front::send() noexcept {
	// Если туннель уже установлен либо активный поток ещё не завершён
	if((this->_owner._ctx.state == proto::http::proxy::client_t::state_t::HANDSHAKE) ||
	   (this->_owner._ctx.state == proto::http::proxy::client_t::state_t::COMPLETED) || this->pending())
		// Новый запрос отправлять нельзя
		return false;
	// Разрушаем состояния потоков предыдущего ответа
	this->_retired.clear();
	// Подготавливаем конечную точку туннеля
	this->_owner.prepareTarget();
	// Размер сформированного запроса
	size_t size = 0;
	// Буфер сформированного запроса
	uint8_t * buffer = nullptr;
	// Если запрос не сформирован
	if(!this->_owner._proxy.buffer(&buffer, size, this->_owner._ctx))
		// Возвращаем отрицательный результат
		return false;
	// Парсер проводного запроса HTTP/1.1
	proto::http::parser_http_t request(proto::http::direct_t::REQUEST);
	// Устанавливаем протокол соединения с прокси
	request.proto(proto::http::proto_t::PROXY1);
	// Тело разобранного запроса
	string body = "";
	// Поля заголовков разобранного запроса
	vector <pair <string, string>> fields;
	// Провайдер разобранного запроса
	unique_ptr <proto::http::provider_t> provider;
	// Подписываем готовность провайдера запроса
	request.on(proto::http::parser_http_t::provider_callback_t([&provider](const uint32_t, const proto::http::provider_t * item, const bool) noexcept -> bool {
		// Сохраняем копию провайдера
		provider = item->clone();
		// Продолжаем разбор
		return true;
	}));
	// Подписываем получение полей заголовков
	request.on(proto::http::parser_http_t::header_callback_t([&fields](const uint32_t, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Дописываем поля заголовков запроса
		if(part == proto::http::parser_t::part_t::HEADERS)
			// Сохраняем очередное поле
			fields.emplace_back(string(name), string(value));
		// Продолжаем разбор
		return true;
	}));
	// Подписываем получение тела запроса
	request.on(proto::http::parser_http_t::data_callback_t([&body](const uint32_t, const void * data, const size_t length, const bool) noexcept -> bool {
		// Дописываем порцию тела запроса
		body.append(reinterpret_cast <const char *> (data), length);
		// Продолжаем разбор
		return true;
	}));
	// Разбираем сформированный запрос
	request.parse(buffer, size);
	// Если провайдер не получен
	if((provider == nullptr) || (provider->direct != proto::http::direct_t::REQUEST))
		// Возвращаем отрицательный результат
		return false;
	// Контейнер заголовков потокового запроса
	proto::http::headers_t headers(::move(provider));
	/**
	 * Переносим обычные поля заголовков в контейнер
	 */
	for(const auto & field : fields)
		// Дописываем поле заголовка
		headers.emplace(field.first, field.second);
	// Открываем поток и отправляем заголовки запроса
	if(!this->request(headers, body))
		// Возвращаем отрицательный результат
		return false;
	// Освобождаем переданные фронту байты запроса
	this->_owner._proxy.consume(size);
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод проверки активного протокольного обмена
 *
 * @return признак активного обмена
 *
 */
bool awh::client::HttpProxy::Front::active() const noexcept {
	// Возвращаем признак активного обмена
	return this->_active;
}
/**
 * @brief Метод проверки наличия активного потока
 *
 * @return признак активного потока
 *
 */
bool awh::client::HttpProxy::Front::pending() const noexcept {
	// Возвращаем признак наличия активного потока
	return (this->_sid != proto::quic::connection_t::INVALID_STREAM);
}
/**
 * @brief Метод отправки данных туннеля
 *
 * @param data данные туннеля
 * @param size размер данных
 * @return     результат принятия данных фронтом
 *
 */
bool awh::client::HttpProxy::Front::tunnel(const void * data, const size_t size) noexcept {
	// Ставим данные туннеля в очередь активного потока без завершения
	return this->queue(static_cast <const uint8_t *> (data), size, false);
}
/**
 * @brief Метод дочистки неотправленного хвоста кадров
 *
 */
void awh::client::HttpProxy::Front::drain() noexcept {}
/**
 * @brief Метод остановки фронта
 *
 */
void awh::client::HttpProxy::Front::stop() noexcept {
	// Сбрасываем признак активного обмена
	this->_active = false;
	// Сбрасываем признак ошибки обмена
	this->_failed = false;
	// Сбрасываем признак обрыва потока
	this->_aborted = false;
	// Сбрасываем признак отправки следующего запроса
	this->_resume = false;
	// Сбрасываем признак выполнения досылки
	this->_flushing = false;
	// Очищаем неотправленные байты потоков
	this->_wire.clear();
	// Разрушаем состояния потоков
	this->_streams.clear();
	// Разрушаем отложенные состояния потоков
	this->_retired.clear();
	// Сбрасываем идентификатор активного потока
	this->_sid = proto::quic::connection_t::INVALID_STREAM;
}
/**
 * @brief Метод возобновления отправки после освобождения буфера
 *
 * @param sid идентификатор потока
 *
 */
void awh::client::HttpProxy::Front::writable(const uint64_t sid) noexcept {
	// Досылаем накопленные байты транспорта
	this->flushWire(sid);
	// Продолжаем выдачу очереди выбранного потока
	this->flush(sid);
}
/**
 * @brief Метод разбора данных HTTP/2
 *
 * @param data данные соединения
 * @param size размер данных
 *
 */
void awh::client::HttpProxy::Front::parse([[maybe_unused]] const void * data, [[maybe_unused]] const size_t size) noexcept {}
/**
 * @brief Метод разбора данных потока HTTP/3
 *
 * @param sid  идентификатор потока
 * @param data данные потока
 * @param size размер данных
 * @param fin  признак завершения потока
 *
 */
void awh::client::HttpProxy::Front::parse([[maybe_unused]] const uint64_t sid, [[maybe_unused]] const void * data, [[maybe_unused]] const size_t size, [[maybe_unused]] const bool fin) noexcept {}
/**
 * @brief Конструктор фронта
 *
 * @param owner фасад клиента HTTP-прокси
 *
 */
awh::client::HttpProxy::Front::Front(http_proxy_t & owner) noexcept :
 _active(false), _resume(false),
 _failed(false), _aborted(false), _flushing(false),
 _sid(proto::quic::connection_t::INVALID_STREAM), _owner(owner) {}
/**
 * @brief Деструктор: очищает сервера для работы с протоколом WebSocket
 *
 */
awh::client::HttpProxy::Front::~Front() noexcept {
	// Освобождаем состояния потоков
	this->_streams.clear();
	// Освобождаем отложенные состояния потоков
	this->_retired.clear();
}

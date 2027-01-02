/**
 * @file http2.cpp
 * @date 2026-12-01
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
 * @brief Реализация протокольного фронта соединения HTTP/2 HTTP-прокси
 *
 * @copyright Copyright © 2026
 *
 */
/**
 * Стандартные заголовочные файлы
 */
#include <cstring>
#include <algorithm>

/**
 * Подключаем заголовочный файл проекта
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
 * @brief Внутренние константы фронта HTTP/2
 *
 */
namespace {
	/**
	 * Используем пространство имён AWH
	 */
	using namespace awh;

	/**
	 * @brief Предел одновременно обслуживаемых потоков HTTP/2
	 *
	 */
	static constexpr uint32_t H2_MAX_STREAMS = 64;
	/**
	 * @brief Предел ожидания подтверждения собственного SETTINGS в миллисекундах
	 *
	 */
	static constexpr uint32_t H2_SETTINGS_TIMEOUT = 5000;
	/**
	 * @brief Добавка к начальному окну приёма соединения HTTP/2
	 *
	 */
	static constexpr uint32_t H2_WINDOW_INCREMENT = static_cast <uint32_t> (awh::proto::http::h2::proto::MAX_WINDOW_SIZE - awh::proto::http::h2::proto::DEFAULT_WINDOW_SIZE);
	/**
	 * @brief Функция проверки заголовка, запрещённого в HTTP/2
	 *
	 * @param name название заголовка
	 * @return     признак запрещённого заголовка
	 *
	 */
	static __AWH_INLINE__ bool __awh_forbidden_http2_header__(const string_view name) noexcept {
		// Служебные поля соединения и кадрирование HTTP/1.x в HTTP/2 не переходят
		return (
			fmk::compare(name, "te") ||
			fmk::compare(name, "trailer") ||
			fmk::compare(name, "upgrade") ||
			fmk::compare(name, "connection") ||
			fmk::compare(name, "keep-alive") ||
			fmk::compare(name, "proxy-connection") ||
			fmk::compare(name, "transfer-encoding")
		);
	}
	/**
	 * @brief Функция приведения названия заголовка к нижнему регистру HTTP/2
	 *
	 * @param name название заголовка
	 * @return     название заголовка в нижнем регистре
	 *
	 */
	static __AWH_INLINE__ string __awh_lower_http2_header__(const string_view name) noexcept {
		// Название заголовка в нижнем регистре
		string result(name);
		/**
		 * Приводим октеты названия к нижнему регистру
		 */
		for(char & letter : result)
			// Приводим очередной октет к нижнему регистру
			letter = static_cast <char> (::tolower(static_cast <unsigned char> (letter)));
		// Выводим название заголовка в нижнем регистре
		return result;
	}
};

/**
 * @brief Метод запуска парсера HTTP/2 и разбора первых кадров
 *
 * @param peer  параметры пира
 * @param input накопленные октеты соединения
 *
 */
void awh::server::HttpProxy::Http2::start([[maybe_unused]] peer_t & peer, const string & input) noexcept {
	// Помечаем обмен с клиентом как HTTP/2
	this->_active = true;
	// Помечаем протокол соединения как определённый
	this->_checked = true;
	// Создаём парсер сессии HTTP/2 в роли сервера
	this->_parser = make_unique <awh::proto::http::parser_http2_t> (awh::proto::http::direct_t::REQUEST);
	// Создаём собственные параметры SETTINGS соединения
	awh::proto::http::parser_http2_t::settings_t settings;
	// Разрешаем расширенный CONNECT RFC 8441
	settings.enableConnectProtocol = 1;
	// Ограничиваем число одновременно обслуживаемых потоков
	settings.maxConcurrentStreams = H2_MAX_STREAMS;
	// Применяем собственные параметры SETTINGS соединения
	this->_parser->settings(settings);
	// Регистрируем отправку исходящих кадров HTTP/2 пиру
	this->_parser->on(awh::proto::http::parser_http2_t::written_callback_t([this](const void * frame, const size_t frameSize) noexcept -> size_t {
		// Ищем пира, которому принадлежит исходящий кадр
		auto linked = this->_server._peers.find(this->_eid);
		// Если пир уже выведен из работы — кадр никуда не отправляем
		if(linked == this->_server._peers.end())
			// Возвращаем нулевой результат
			return 0;
		// Отправляем исходящий кадр пиру с учётом входящего транспортного шифрования
		const size_t sent = this->_server.sendWire(this->_eid, frame, frameSize);
		// Если кадр принят не целиком — парсер сохранит хвост до следующей дочистки
		if(sent != frameSize)
			// Записываем короткую отправку кадра в структурированный журнал
			this->_server.journal("h2_write_short", this->_eid, fmk::format("%zu/%zu", frameSize, sent));
		// Возвращаем число байт, принятых сетевым слоем
		return sent;
	}));
	// Регистрируем готовность потока принять очередную часть данных DATA
	this->_parser->on(awh::proto::http::parser_http2_t::writable_callback_t([this](const uint32_t sid) noexcept {
		// Ищем пира, которому принадлежит готовый поток
		auto linked = this->_server._peers.find(this->_eid);
		// Если пир уже выведен из работы — данные никуда не отправляем
		if(linked == this->_server._peers.end())
			// Выходим из функции
			return;
		// Если поток уже выведен из работы — досылка не нужна
		if(this->retired(sid))
			// Выходим из функции
			return;
		// Передаём накопленную часть данных потока парсеру
		this->flush(sid);
	}));
	// Регистрируем открытие нового потока HTTP/2
	this->_parser->on(awh::proto::http::parser_http2_t::begin_callback_t([this](const uint32_t sid) noexcept -> bool {
		// Ищем пира, которому принадлежит новый поток
		auto linked = this->_server._peers.find(this->_eid);
		// Если пир уже выведен из работы — поток не обслуживаем
		if(linked == this->_server._peers.end())
			// Отвергаем поток
			return false;
		// Если достигнут предел параллельных потоков — отвергаем новый поток
		if(this->_streams.size() >= H2_MAX_STREAMS)
			// Отвергаем поток
			return false;
		// Создаём состояние нового потока
		auto stream = this->_streams.try_emplace(sid);
		// Если состояние потока уже выведено из работы — отвергаем поток
		if(stream.first->second.retired)
			// Отвергаем поток
			return false;
		// Настраиваем протокольный модуль состояния потока
		this->_server.setupRequest(stream.first->second, this->_eid, sid, true);
		// Помечаем поток получившим событие begin
		stream.first->second.started = true;
		// Запоминаем идентификатор потока
		stream.first->second.sid = sid;
		// Назначаем поток активным
		this->_sid = sid;
		// Продолжаем разбор потока
		return true;
	}));
	// Регистрируем перенос заголовков потока в проводное представление
	this->_parser->on(awh::proto::http::parser_http2_t::header_callback_t([this](const uint32_t sid, const string_view name, const string_view value, const awh::proto::http::parser_t::part_t part) noexcept -> bool {
		// Ищем состояние потока
		peer_t::stream_t * stream = this->state(sid);
		// Если состояние потока не найдено либо выведено из работы — прекращаем разбор
		if((stream == nullptr) || stream->retired)
			// Отвергаем поток
			return false;
		// Трейлеры запроса в текущем фронте не транслируются
		if(part == awh::proto::http::parser_t::part_t::TRAILER)
			// Продолжаем разбор
			return true;
		// Если получен псевдо-заголовок метода
		if(name == ":method")
			// Запоминаем метод запроса
			stream->method = string(value);
		// Если получен псевдо-заголовок схемы
		else if(name == ":scheme")
			// Запоминаем схему запроса
			stream->scheme = string(value);
		// Если получен псевдо-заголовок пути
		else if(name == ":path")
			// Запоминаем путь запроса
			stream->path = string(value);
		// Если получен псевдо-заголовок полномочий
		else if(name == ":authority")
			// Запоминаем полномочия запроса
			stream->authority = string(value);
		// Если получен псевдо-заголовок протокола расширенного CONNECT
		else if(name == ":protocol")
			// Запоминаем протокол расширенного CONNECT
			stream->protocol = string(value);
		// Обычные заголовки переносятся в HTTP/1.1 по правилам RFC 9113
		else if(!name.empty() && (name.front() != ':')) {
			// Если получено поле cookie — склеиваем его с прежним значением
			if(fmk::compare(name, "cookie")){
				// Признак найденного прежнего поля cookie
				bool joined = false;
				/**
				 * Ищем прежнее поле cookie для склейки
				 */
				for(auto & field : stream->headers){
					// Если прежнее поле cookie найдено — склеиваем значения
					if(fmk::compare(field.name, "cookie")){
						// Дописываем разделитель cookie
						field.value += "; ";
						// Дописываем очередное значение cookie
						field.value += string(value);
						// Помечаем склейку выполненной
						joined = true;
						// Прекращаем поиск
						break;
					}
				}
				// Если прежнего поля не было — добавляем новое поле
				if(!joined)
					// Дописываем поле cookie
					stream->headers.emplace_back(string(name), string(value));
			// Остальные обычные заголовки добавляются без изменений
			} else
				// Дописываем обычный заголовок запроса
				stream->headers.emplace_back(string(name), string(value));
		}
		// Продолжаем разбор
		return true;
	}));
	// Регистрируем завершение блока заголовков запроса
	this->_parser->on(awh::proto::http::parser_http2_t::provider_callback_t([this](const uint32_t sid, const awh::proto::http::provider_t * provider, const bool endStream) noexcept -> bool {
		// Провайдер трейлеров в текущем фронте не обслуживается
		if(provider == nullptr)
			// Продолжаем разбор
			return true;
		// Ищем состояние потока
		peer_t::stream_t * stream = this->state(sid);
		// Если состояние потока не найдено либо выведено из работы — прекращаем разбор
		if((stream == nullptr) || stream->retired)
			// Отвергаем поток
			return false;
		// Если провайдер запроса получен — уточняем метод, путь и протокол
		if(provider->direct == awh::proto::http::direct_t::REQUEST){
			// Провайдер разобранного запроса HTTP/2
			const awh::proto::http::request_t * request = static_cast <const awh::proto::http::request_t *> (provider);
			// Уточняем метод запроса по провайдеру
			stream->method = string(awh::proto::http::methodName(request));
			// Уточняем путь запроса по провайдеру
			if(!request->uri.empty())
				// Запоминаем путь запроса
				stream->path = request->uri;
			// Запоминаем протокол расширенного CONNECT из провайдера
			if(!request->protocol.empty())
				// Сохраняем протокол RFC 8441
				stream->protocol = request->protocol;
		}
		// Если поток завершён без DATA либо это CONNECT — передаём запрос в модуль HTTP/1.x
		if(endStream || fmk::compare(stream->method, "CONNECT")){
			// Помечаем поток завершённым клиентом
			stream->endStream = endStream;
			// Передаём запрос в модуль HTTP/1.x
			if(auto linked = this->_server._peers.find(this->_eid); (linked != this->_server._peers.end()) && !this->submit(linked->second, sid))
				// Отвергаем поток
				return false;
		// Иначе запускаем потоковую передачу: заголовки выдаются до тела
		} else {
			// Помечаем поток незавершённым клиентом
			stream->endStream = false;
			// Выдаём заголовки запроса в модуль до получения тела
			if(auto linked = this->_server._peers.find(this->_eid); (linked == this->_server._peers.end()) || !this->submitHead(linked->second, sid))
				// Отвергаем поток
				return false;
		}
		// Продолжаем разбор
		return true;
	}));
	// Регистрируем приём DATA-кадров запроса либо туннеля
	this->_parser->on(awh::proto::http::parser_http2_t::data_callback_t([this](const uint32_t sid, const void * data, const size_t length, const bool endStream) noexcept -> bool {
		// Ищем состояние потока
		peer_t::stream_t * stream = this->state(sid);
		// Если состояние потока не найдено либо выведено из работы — прекращаем разбор
		if((stream == nullptr) || stream->retired)
			// Отвергаем поток
			return false;
		// Состояние запроса потока
		request_t & state = *stream;
		// Если ответ уже выдан и поток стал туннелем — пересылаем данные цели
		if(stream->answered && stream->tunnel){
			// Если соединение цели идёт через вышестоящий прокси — пересылаем данные его клиенту
			if(state.upstream != nullptr)
				// Отправляем данные туннеля через вышестоящий прокси
				state.upstream->send(data, length);
			// Если исходящий клиент потока создан — пересылаем данные напрямую
			else if(state.eid != 0)
				// Отправляем данные туннеля целевому узлу
				this->_server.sendTunnel(state, data, length);
			// Иначе накапливаем ранние данные туннеля
			else
				// Сохраняем ранние данные туннеля до подключения
				stream->earlyTunnel.append(reinterpret_cast <const char *> (data), length);
		// До ответа DATA-кадры образуют тело запроса HTTP/1.1
		} else if(stream->submitted) {
			// Ищем пира, которому принадлежит поток
			auto linked = this->_server._peers.find(this->_eid);
			// Если пир не найден — прекращаем разбор потока
			if(linked == this->_server._peers.end())
				// Отвергаем поток
				return false;
			/**
			 * Если тело кадрируется chunked — подаём DATA-кадр модуля в chunked-кадре
			 */
			if(stream->chunked){
				// Заголовок размера chunked-кадра
				string frame = fmk::format("%zx", length);
				// Дописываем разделитель заголовка кадра
				frame += "\r\n";
				// Дописываем данные кадра
				frame.append(reinterpret_cast <const char *> (data), length);
				// Дописываем завершитель кадра
				frame += "\r\n";
				// Подаём DATA-кадр тела в модуль HTTP/1.x
				this->_server.read(this->_eid, linked->second, reinterpret_cast <const uint8_t *> (frame.data()), frame.size(), stream->sid);
			// Иначе подаём сырые данные тела в модуль HTTP/1.x
			} else
				// Подаём DATA-кадр тела в модуль HTTP/1.x
				this->_server.read(this->_eid, linked->second, reinterpret_cast <const uint8_t *> (data), length, stream->sid);
			/**
			 * Если клиент завершил поток и тело кадрируется chunked — закрываем тело
			 */
			if(endStream && stream->chunked){
				// Завершающий chunked-кадр тела
				const string tail = "0\r\n\r\n";
				// Подаём завершающий кадр тела в модуль HTTP/1.x
				this->_server.read(this->_eid, linked->second, reinterpret_cast <const uint8_t *> (tail.data()), tail.size(), stream->sid);
			}
			// Помечаем завершение тела клиентом
			stream->endStream = endStream;
		// Иначе накапливаем тело до завершения потока
		} else {
			// Накапливаем тело запроса
			stream->body.append(reinterpret_cast <const char *> (data), length);
			// Если клиент завершил поток — передаём запрос в модуль HTTP/1.x
			if((stream->endStream = endStream)){
				// Передаём запрос в модуль HTTP/1.x
				if(auto linked = this->_server._peers.find(this->_eid); (linked == this->_server._peers.end()) || !this->submit(linked->second, sid))
					// Отвергаем поток
					return false;
			}
		}
		// Возвращаем окно приёма потока
		this->_parser->sendWindowUpdate(sid, static_cast <uint32_t> (length));
		// Возвращаем окно приёма соединения
		this->_parser->sendWindowUpdate(0, static_cast <uint32_t> (length));
		// Продолжаем разбор
		return true;
	}));
	// Регистрируем закрытие потока HTTP/2
	this->_parser->on(awh::proto::http::parser_http2_t::close_callback_t([this](const uint32_t sid, [[maybe_unused]] const awh::proto::http::parser_http2_t::error_t) noexcept {
		// Откладываем разрушение состояния закрытого потока
		this->retire(sid);
	}));
	// Регистрируем применение параметров SETTINGS пира
	this->_parser->on(awh::proto::http::parser_http2_t::settings_callback_t([this]() noexcept {
		// Поднимаем начальное окно приёма соединения
		this->_parser->sendWindowUpdate(0, H2_WINDOW_INCREMENT);
	}));
	// Регистрируем ошибку уровня соединения HTTP/2
	this->_parser->on(awh::proto::http::parser_http2_t::error_callback_t([this]([[maybe_unused]] const awh::proto::http::parser_http2_t::error_t, [[maybe_unused]] const string_view) noexcept {
		// Запоминаем ошибку уровня соединения
		this->_failed = true;
	}));
	// Устанавливаем многоразовый режим таймаута чтения для ожидания SETTINGS ACK
	this->_server._unit->server.setUsageReadTimeout(this->_eid, event::usage_t::REUSABLE);
	// Взводим таймер ожидания подтверждения SETTINGS
	this->_server._unit->server.setTimeout(this->_eid, event::action_t::READ, H2_SETTINGS_TIMEOUT);
	// Отправляем серверный SETTINGS до разбора клиентских кадров
	this->_parser->sendPreface();
	// Разбираем преамбулу и первые кадры клиента
	this->parse(reinterpret_cast <const uint8_t *> (input.data()), input.size());
}
/**
 * @brief Метод передачи заголовков потокового запроса в модуль HTTP/1.x
 *
 * @param peer параметры пира
 * @param sid  идентификатор потока
 * @return     результат постановки заголовков запроса
 *
 */
bool awh::server::HttpProxy::Http2::submitHead(peer_t & peer, const uint32_t sid) noexcept {
	// Искомое состояние потока
	peer_t::stream_t * stream = this->state(sid);
	// Если состояние не найдено, выведено из работы либо запрос уже передан
	if((stream == nullptr) || stream->retired || stream->submitted)
		// Возвращаем отрицательный результат
		return false;
	// Проводное представление заголовков запроса HTTP/1.1
	string wire = "";
	// Цель запроса в absolute-form
	string target = "";
	// Если путь уже absolute-form — оставляем его без изменений
	if((stream->path.rfind("http://", 0) == 0) || (stream->path.rfind("https://", 0) == 0))
		// Устанавливаем цель из пути запроса
		target = stream->path;
	// Иначе собираем absolute-form из схемы, полномочий и пути
	else {
		// Устанавливаем схему по умолчанию
		const string scheme = (stream->scheme.empty() ? "http" : stream->scheme);
		// Устанавливаем путь по умолчанию
		const string path = (stream->path.empty() ? "/" : stream->path);
		// Собираем absolute-form цель запроса
		target = (scheme + "://" + stream->authority + path);
	}
	// Если цель запроса пустая — заголовки не выдаём
	if(target.empty()){
		// Собираем ответ о некорректном запросе
		request_t & state = *stream; state.module->failure(state.ctx, 400);
		// Выдаём ответ кадрами HTTP/2
		this->answer(peer, true, stream->sid);
		// Возвращаем отрицательный результат
		return false;
	}
	// Формируем стартовую строку HTTP/1.1
	wire = (stream->method + " " + target + " HTTP/1.1\r\n");
	// Если полномочия получены — формируем заголовок Host
	if(!stream->authority.empty())
		// Дописываем заголовок Host
		wire += ("Host: " + stream->authority + "\r\n");
	// Если заявлен протокол расширенного CONNECT — переносим его в проводной запрос
	if(!stream->protocol.empty())
		// Дописываем заголовок протокола туннеля
		wire += ("X-AWH-Tunnel-Protocol: " + stream->protocol + "\r\n");
	// Признак объявленной длины тела запроса
	bool lengthSeen = false;
	// Признак chunked-кадрирования тела запроса
	bool chunked = false;
	/**
	 * Переносим обычные заголовки запроса в проводное представление
	 */
	for(const field_t & field : stream->headers){
		// Если заголовок объявляет длину тела
		if(fmk::compare(field.name, "content-length"))
			// Помечаем объявленную длину тела
			lengthSeen = true;
		// Если заголовок объявляет chunked-кадрирование
		else if(fmk::compare(field.name, "transfer-encoding") && (field.value.find("chunked") != string::npos))
			// Помечаем chunked-кадрирование тела
			chunked = true;
		// Дописываем очередной заголовок запроса
		wire += (field.name + ": " + field.value + "\r\n");
	}
	/**
	 * Если кадрирование тела не задано — объявляем chunked для потоковой передачи
	 */
	if(!lengthSeen && !chunked){
		// Объявляем chunked-кадрирование потокового тела запроса
		wire += "Transfer-Encoding: chunked\r\n";
		// Помечаем chunked-кадрирование тела потока
		stream->chunked = true;
	// Иначе запоминаем chunked-кадрирование заголовков клиента
	} else stream->chunked = chunked;
	// Завершаем блок заголовков запроса
	wire += "\r\n";
	// Помечаем запрос переданным в модуль HTTP/1.x
	stream->submitted = true;
	// Готовим протокольный модуль к новому запросу
	request_t & state = *stream; state.module->reset(state.ctx);
	// Разбираем проводные заголовки запроса модулем HTTP/1.x
	this->_server.read(this->_eid, peer, reinterpret_cast <const uint8_t *> (wire.data()), wire.size(), stream->sid);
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
void awh::server::HttpProxy::Http2::parse(const uint8_t * buffer, const size_t size) noexcept {
	// Разбираем входящие кадры HTTP/2
	this->_parser->parse(buffer, size);
	// Если собственный SETTINGS подтверждён — снимаем таймер ожидания
	if(this->_parser->isSettingsAcked())
		// Снимаем таймер ожидания подтверждения SETTINGS
		this->_server._unit->server.setTimeout(this->_eid, event::action_t::READ, 0);
	// Если отправка кадров не удалась или сессия завершилась — закрываем соединение
	if(this->_failed || (this->_parser->status() != awh::proto::http::parser_t::status_t::PARTIAL)){
		// Отправляем GOAWAY с кодом ошибки протокола
		this->_parser->sendGoaway(awh::proto::http::parser_http2_t::error_t::PROTOCOL_ERROR);
		// Удаляем подключённого пира
		this->_server._unit->server.destroy(this->_eid);
	}
}
/**
 * @brief Метод дочистки неотправленного хвоста исходящих кадров
 *
 */
void awh::server::HttpProxy::Http2::drain() noexcept {
	// Если соединение работает по HTTP/2 — дочищаем хвост исходящих кадров
	if(this->_active && (this->_parser != nullptr))
		// Дочищаем неотправленный хвост исходящих кадров HTTP/2
		this->_parser->drain();
}
/**
 * @brief Метод обработки истечения таймаута соединения
 *
 * @param action тип действия истёкшего таймаута
 * @return       признак завершения соединения
 *
 */
bool awh::server::HttpProxy::Http2::timeout(const event::action_t action) noexcept {
	// Если таймаут SETTINGS HTTP/2 истёк до подтверждения — закрываем соединение
	if(this->_active && (this->_parser != nullptr) && (action == event::action_t::READ) && !this->_parser->isSettingsAcked()){
		// Отправляем GOAWAY с кодом SETTINGS_TIMEOUT
		this->_parser->sendGoaway(awh::proto::http::parser_http2_t::error_t::SETTINGS_TIMEOUT);
		// Возвращаем признак обслуживания таймаута фронтом
		return true;
	}
	// Возвращаем отсутствие обслуживания таймаута фронтом
	return false;
}
/**
 * @brief Метод сброса потока
 *
 * @param sid идентификатор потока
 * @return    признак обслуживания сброса фронтом
 *
 */
bool awh::server::HttpProxy::Http2::reset(const uint32_t sid) noexcept {
	// Искомое состояние потока
	peer_t::stream_t * stream = this->state(sid);
	// Если состояние потока не найдено либо выведено из работы — сбрасывать нечего
	if((stream == nullptr) || stream->retired || (this->_parser == nullptr))
		// Возвращаем отрицательный результат
		return false;
	// Отправляем RST_STREAM для закрытого потока HTTP/2
	this->_parser->sendRstStream(stream->sid, awh::proto::http::parser_http2_t::error_t::INTERNAL_ERROR);
	// Откладываем разрушение состояния потока
	this->retire(stream->sid);
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод выдачи накопленных данных потока
 *
 * @param sid идентификатор потока
 * @return    результат выдачи данных
 *
 */
bool awh::server::HttpProxy::Http2::flush(const uint32_t sid) noexcept {
	// Искомое состояние потока
	peer_t::stream_t * stream = this->state(sid);
	// Если состояние потока не найдено либо выведено из работы — выдача невозможна
	if((stream == nullptr) || stream->retired)
		// Возвращаем отрицательный результат
		return false;
	// Если сигнал writable пришёл реентерабельно — откладываем повторную выдачу
	if(stream->state.sending){
		// Запоминаем необходимость повторной выдачи после текущего вызова sendData
		stream->state.wakeup = true;
		// Возвращаем положительный результат
		return true;
	}
	// Помечаем активную передачу данных для защиты очереди от реентерабельного изменения
	stream->state.sending = true;
	// Состояние выбранного запроса
	request_t & state = *stream;
	/**
	 * Передаём данные порциями до короткого приёма, закрытого окна либо опустошения очереди
	 */
	while(!stream->dataQueue.empty()){
		// Сбрасываем признак повторной выдачи перед очередным обращением к парсеру
		stream->state.wakeup = false;
		// Размер очередной порции данных с учётом верхнего порога парсера
		const size_t chunk = ::min(stream->dataQueue.size(), static_cast <size_t> (awh::proto::http::parser_http2_t::SEND_HIGH_WATER));
		// Признак финальной порции данных потока
		const bool last = (stream->state.end && (chunk == stream->dataQueue.size()));
		// Число октетов, принятых парсером в кадры DATA
		const size_t sent = this->_parser->sendData(stream->sid, stream->dataQueue.data(), chunk, last);
		// Если парсер не принял данных — ждём сигнала writable либо WINDOW_UPDATE
		if(sent == 0)
			// Прекращаем выдачу до открытия окна
			break;
		// Удаляем принятую часть из очереди потока
		stream->dataQueue.erase(0, sent);
		// Если принята не вся порция — ждём готовности потока принять остаток
		if(sent < chunk)
			// Прекращаем выдачу до сигнала writable
			break;
	}
	// Снимаем защиту очереди от реентерабельного изменения
	stream->state.sending = false;
	// Если writable пришёл во время передачи — повторяем выдачу после выхода из sendData
	if(stream->state.wakeup && !stream->dataQueue.empty()){
		// Сбрасываем признак повторной выдачи
		stream->state.wakeup = false;
		// Повторяем выдачу с актуальным состоянием очереди
		return this->flush(stream->sid);
	}
	/**
	 * Если очередь опустошена и поток помечен к завершению — закрываем поток пустым кадром DATA
	 */
	if(stream->dataQueue.empty() && stream->state.end && !stream->retired){
		// Отправляем пустой кадр DATA с признаком завершения потока
		this->_parser->sendData(stream->sid, nullptr, 0, true);
		// Снимаем признак завершения потока
		stream->state.end = false;
		// Откладываем разрушение завершённого потока
		this->retire(stream->sid);
	}
	// Если очередь опустошена и поток помечен к завершению либо сбросу — выполняем отложенную реакцию
	if(stream->dataQueue.empty() && (stream->state.end || stream->state.reset)){
		// Если после ответа об ошибке требуется сбросить поток — отправляем RST_STREAM
		if(stream->state.reset && !stream->retired){
			// Отправляем RST_STREAM для потока с ошибкой
			this->_parser->sendRstStream(stream->sid, awh::proto::http::parser_http2_t::error_t::INTERNAL_ERROR);
			// Откладываем разрушение состояния потока
			this->retire(stream->sid);
		}
		// Снимаем признаки завершения и сброса потока
		stream->state.end = false; stream->state.reset = false;
	}
	// Если очередь выросла выше high-water — приостанавливаем исходящий источник
	if((stream->dataQueue.size() >= static_cast <size_t> (awh::proto::http::parser_http2_t::SEND_HIGH_WATER)) && !stream->paused){
		// Если соединение цели идёт через вышестоящий прокси — приостанавливаем его клиента
		if(state.upstream != nullptr)
			// Приостанавливаем клиента вышестоящего прокси
			stream->paused = state.upstream->pause();
		// Если исходящий клиент создан — приостанавливаем прямое соединение
		else if(state.eid != 0)
			// Приостанавливаем прямой исходящий клиент
			stream->paused = this->_server._client.pause(state.eid);
	// Если очередь опустилась ниже low-water — возобновляем ранее приостановленный источник
	} else if(stream->paused && (stream->dataQueue.size() <= static_cast <size_t> (awh::proto::http::parser_http2_t::SEND_LOW_WATER))) {
		// Если соединение цели идёт через вышестоящий прокси — возобновляем его клиента
		if(state.upstream != nullptr)
			// Возобновляем клиента вышестоящего прокси
			state.upstream->resume();
		// Если исходящий клиент создан — возобновляем прямое соединение
		else if(state.eid != 0)
			// Возобновляем прямой исходящий клиент
			this->_server._client.resume(state.eid);
		// Снимаем признак приостановки источника
		stream->paused = false;
	}
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод передачи разобранного запроса в модуль HTTP/1.x
 *
 * @param peer параметры пира
 * @param sid  идентификатор потока
 * @return     результат постановки запроса на обслуживание
 *
 */
bool awh::server::HttpProxy::Http2::submit(peer_t & peer, const uint32_t sid) noexcept {
	// Искомое состояние потока
	peer_t::stream_t * stream = this->state(sid);
	// Если состояние потока не найдено, выведено из работы либо запрос уже передан
	if((stream == nullptr) || stream->retired || stream->submitted)
		// Возвращаем отрицательный результат
		return false;
	// Проводное представление запроса HTTP/1.1
	string wire = "";
	// Цель запроса в absolute-form либо authority-form
	string target = "";
	// Помечаем запрос переданным в модуль HTTP/1.x
	stream->submitted = true;
	// Признак CONNECT
	const bool connect = fmk::compare(stream->method, "CONNECT");
	// Если :protocol указан вне CONNECT — запрос некорректен
	if(!stream->protocol.empty() && !connect)
		// Возвращаем отрицательный результат
		return false;
	// Если запрос CONNECT — целью является authority-form
	if(connect)
		// Устанавливаем цель CONNECT
		target = stream->authority;
	// Если путь уже absolute-form — оставляем его без изменений
	else if((stream->path.rfind("http://", 0) == 0) || (stream->path.rfind("https://", 0) == 0))
		// Устанавливаем цель из пути запроса
		target = stream->path;
	// Иначе собираем absolute-form из схемы, полномочий и пути
	else {
		// Устанавливаем схему по умолчанию
		const string scheme = (stream->scheme.empty() ? "http" : stream->scheme);
		// Устанавливаем путь по умолчанию
		const string path = (stream->path.empty() ? "/" : stream->path);
		// Собираем absolute-form цель запроса
		target = (scheme + "://" + stream->authority + path);
	}
	// Если цель запроса пустая — запрос не может быть обслужен
	if(target.empty()){
		// Собираем ответ о некорректном запросе
		request_t & state = (* stream);
		// Вызываем модуль HTTP/1.x для формирования ответа о некорректном запросе
		state.module->failure(state.ctx, 400);
		// Выдаём ответ кадрами HTTP/2
		this->answer(peer, true, stream->sid);
		// Возвращаем отрицательный результат
		return false;
	}
	// Формируем стартовую строку HTTP/1.1
	wire = (stream->method + " " + target + " HTTP/1.1\r\n");
	// Если полномочия получены — формируем заголовок Host
	if(!stream->authority.empty())
		// Дописываем заголовок Host
		wire += ("Host: " + stream->authority + "\r\n");
	// Если заявлен протокол расширенного CONNECT — переносим его в проводной запрос
	if(!stream->protocol.empty())
		// Дописываем заголовок протокола туннеля
		wire += ("X-AWH-Tunnel-Protocol: " + stream->protocol + "\r\n");
	/**
	 * Переносим обычные заголовки запроса в проводное представление
	 */
	for(const field_t & field : stream->headers)
		// Дописываем очередной заголовок запроса
		wire += (field.name + ": " + field.value + "\r\n");
	// Если тело запроса непустое — объявляем его длину
	if(!stream->body.empty())
		// Дописываем длину тела запроса
		wire += ("Content-Length: " + ::to_string(stream->body.size()) + "\r\n");
	// Завершаем блок заголовков запроса
	wire += "\r\n";
	// Дописываем тело запроса
	wire += stream->body;
	// Готовим протокольный модуль к новому запросу
	request_t & state = (* stream);
	// Сбрасываем состояние протокольного модуля
	state.module->reset(state.ctx);
	// Разбираем проводное представление запроса модулем HTTP/1.x
	this->_server.read(this->_eid, peer, reinterpret_cast <const uint8_t *> (wire.data()), wire.size(), stream->sid);
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод выдачи заголовков потокового ответа кадрами
 *
 * @param peer параметры пира
 * @param sid  идентификатор потока, ноль для активного потока
 * @return     результат выдачи заголовков
 *
 */
bool awh::server::HttpProxy::Http2::streamHead(peer_t & peer, const uint32_t sid) noexcept {
	// Искомое состояние потока
	peer_t::stream_t * stream = this->state(sid);
	// Если состояние не найдено либо выведено из работы — заголовки не выдаём
	if((stream == nullptr) || stream->retired || (this->_parser == nullptr))
		// Возвращаем отрицательный результат
		return false;
	// Идентификатор потока для выдачи заголовков
	const uint32_t streamId = stream->sid;
	// Состояние выбранного запроса
	request_t & state = this->_server.requestState(peer, streamId);
	// Если протокольный модуль отсутствует либо ответ не потоковый — заголовки не выдаём
	if((state.module == nullptr) || !state.module->streamingResponse())
		// Возвращаем отрицательный результат
		return false;
	// Собранные октеты заголовков потокового ответа
	string wire = "";
	// Если заголовки ответа не собраны — прекращаем выдачу
	if(!state.module->responseHead(state.ctx, wire) || wire.empty())
		// Возвращаем отрицательный результат
		return false;
	// Код состояния потокового ответа
	uint16_t code = 0;
	// Поля заголовков потокового ответа HTTP/2
	vector <awh::proto::http::h2::hpack::field_t> fields;
	// Парсер проводного ответа HTTP/1.x
	awh::proto::http::parser_http_t response(awh::proto::http::direct_t::RESPONSE);
	// Регистрируем извлечение кода состояния из провайдера ответа
	response.on(awh::proto::http::parser_http_t::provider_callback_t([&code](const uint32_t, const awh::proto::http::provider_t * provider, const bool) noexcept -> bool {
		// Если получен провайдер финальных заголовков ответа
		if((provider != nullptr) && (provider->direct == awh::proto::http::direct_t::RESPONSE))
			// Запоминаем код состояния ответа
			code = static_cast <const awh::proto::http::response_t *> (provider)->code;
		// Продолжаем разбор
		return true;
	}));
	// Регистрируем перенос обычных заголовков ответа в HTTP/2
	response.on(awh::proto::http::parser_http_t::header_callback_t([&fields](const uint32_t, const string_view name, const string_view value, const awh::proto::http::parser_t::part_t part) noexcept -> bool {
		// Если заголовок не трейлер и не относится к служебным полям соединения — переносим его
		if((part != awh::proto::http::parser_t::part_t::TRAILER) && !::__awh_forbidden_http2_header__(name))
			// Дописываем поле в набор заголовков HTTP/2
			fields.emplace_back(::__awh_lower_http2_header__(name), string(value));
		// Продолжаем разбор
		return true;
	}));
	// Разбираем проводную голову потокового ответа
	response.parse(reinterpret_cast <const uint8_t *> (wire.data()), wire.size());
	// Финализируем разбор головы ответа
	response.eof();
	// Если код состояния не извлечён — заголовки не выдаём
	if(code == 0)
		// Возвращаем отрицательный результат
		return false;
	// Дописываем псевдо-заголовок статуса перед обычными полями
	fields.insert(fields.begin(), awh::proto::http::h2::hpack::field_t(":status", ::to_string(code)));
	// Помечаем ответ HEADERS выданным
	stream->answered = true;
	// Отправляем заголовки ответа кадром HEADERS без завершения потока
	this->_parser->sendHeaders(streamId, fields, false);
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод разбора входящих данных соединения
 *
 * @param peer   параметры пира
 * @param buffer буфер входящих данных
 * @param size   размер входящих данных
 * @return       признак обработки данных фронтом
 *
 */
bool awh::server::HttpProxy::Http2::read(peer_t & peer, const uint8_t * buffer, const size_t size) noexcept {
	// Буфер объединённых входящих октетов для преамбулы и текущей порции
	string input = "";
	// Если протокол соединения ещё не определён — накапливаем преамбулу HTTP/2
	if(!this->_checked){
		// Добавляем доступные октеты до полного размера преамбулы HTTP/2
		const size_t count = ::min(size, (awh::proto::http::h2::proto::PREFACE.size() - this->_preface.size()));
		// Накапливаем октеты преамбулы из текущей порции
		this->_preface.append(reinterpret_cast <const char *> (buffer), count);
		// Сверяем накопленные октеты с началом преамбулы HTTP/2
		const bool matched = (::memcmp(this->_preface.data(), awh::proto::http::h2::proto::PREFACE.data(), this->_preface.size()) == 0);
		// Если накопленные октеты не принадлежат преамбуле HTTP/2 — возвращаем их в HTTP/1.x
		if(!matched){
			// Помечаем протокол соединения как HTTP/1.x
			this->_checked = true;
			// Собираем накопленные октеты и хвост текущей порции
			input.assign(this->_preface);
			// Дописываем хвост текущей порции после накопленных октетов
			input.append(reinterpret_cast <const char *> (buffer + count), size - count);
			// Очищаем буфер преамбулы соединения
			this->_preface.clear();
			// Разбираем объединённую порцию протокольным модулем HTTP/1.x
			this->_server.read(this->_eid, peer, reinterpret_cast <const uint8_t *> (input.data()), input.size());
			// Данные обработаны фронтом
			return true;
		// Если преамбула получена целиком — поднимаем адаптер HTTP/2
		} else if(this->_preface.size() == awh::proto::http::h2::proto::PREFACE.size()) {
			// Собираем преамбулу и хвост текущей порции для разбора кадров
			input.assign(this->_preface);
			// Дописываем хвост текущей порции после преамбулы
			input.append(reinterpret_cast <const char *> (buffer + count), size - count);
			// Очищаем буфер преамбулы соединения
			this->_preface.clear();
			// Запускаем парсер HTTP/2 и разбираем первые кадры
			this->start(peer, input);
			// Данные обработаны фронтом
			return true;
		// Если преамбула ещё не полная — ожидаем следующую порцию
		} else
			// Данные обработаны фронтом
			return true;
	}
	// Если соединение уже работает по HTTP/2 — разбираем входящие кадры
	if(this->_active){
		// Разбираем входящие кадры HTTP/2
		this->parse(buffer, size);
		// Данные обработаны фронтом
		return true;
	}
	// Данные не принадлежат фронту HTTP/2
	return false;
}
/**
 * @brief Метод выдачи собранного ответа кадрами
 *
 * @param peer     параметры пира
 * @param dropPeer закрыть пира после отправки ответа об ошибке
 * @param sid      идентификатор потока, ноль для активного потока
 * @return         результат отправки ответа
 *
 */
bool awh::server::HttpProxy::Http2::answer(peer_t &, const bool dropPeer, const uint32_t sid) noexcept {
	// Искомое состояние потока
	peer_t::stream_t * stream = this->state(sid);
	// Если состояние потока не найдено либо выведено из работы — ответ не выдаём
	if((stream == nullptr) || stream->retired)
		// Возвращаем отрицательный результат
		return false;
	// Идентификатор потока для выдачи ответа
	const uint32_t streamId = stream->sid;
	// Размер буфера данных ответа
	size_t size = 0;
	// Буфер данных ответа
	uint8_t * buffer = nullptr;
	// Состояние выбранного запроса
	request_t & state = *stream;
	// Если извлечение буфера данных ответа не выполнено
	if(!state.module->buffer(&buffer, size, state.ctx)){
		// Если требуется закрыть поток после ответа об ошибке
		if(dropPeer){
			// Отправляем RST_STREAM для потока с ошибкой
			this->_parser->sendRstStream(streamId, awh::proto::http::parser_http2_t::error_t::INTERNAL_ERROR);
			// Откладываем разрушение состояния потока
			this->retire(streamId);
		}
		// Возвращаем отрицательный результат
		return false;
	}
	// Тело проводного ответа
	string body = "";
	// Код состояния проводного ответа
	uint16_t code = 0;
	// Поля заголовков ответа HTTP/2
	vector <awh::proto::http::h2::hpack::field_t> fields;
	// Парсер проводного ответа HTTP/1.x
	awh::proto::http::parser_http_t response(awh::proto::http::direct_t::RESPONSE);
	// Регистрируем извлечение кода состояния из провайдера ответа
	response.on(awh::proto::http::parser_http_t::provider_callback_t([&code](const uint32_t, const awh::proto::http::provider_t * provider, const bool) noexcept -> bool {
		// Если получен провайдер финальных заголовков ответа
		if((provider != nullptr) && (provider->direct == awh::proto::http::direct_t::RESPONSE))
			// Запоминаем код состояния ответа
			code = static_cast <const awh::proto::http::response_t *> (provider)->code;
		// Продолжаем разбор
		return true;
	}));
	// Регистрируем перенос обычных заголовков ответа в HTTP/2
	response.on(awh::proto::http::parser_http_t::header_callback_t([&fields](const uint32_t, const string_view name, const string_view value, const awh::proto::http::parser_t::part_t part) noexcept -> bool {
		// Если заголовок не трейлер и не относится к служебным полям соединения — переносим его
		if((part != awh::proto::http::parser_t::part_t::TRAILER) && !::__awh_forbidden_http2_header__(name))
			// Дописываем поле в набор заголовков HTTP/2
			fields.emplace_back(::__awh_lower_http2_header__(name), string(value));
		// Продолжаем разбор
		return true;
	}));
	// Регистрируем накопление тела проводного ответа
	response.on(awh::proto::http::parser_http_t::data_callback_t([&body](const uint32_t, const void * data, const size_t length, const bool) noexcept -> bool {
		// Накапливаем очередной фрагмент тела ответа
		body.append(reinterpret_cast <const char *> (data), length);
		// Продолжаем разбор
		return true;
	}));
	// Разбираем проводной ответ модуля proxy-сервера
	response.parse(buffer, size);
	// Финализируем ответ, кадрируемый закрытием соединения
	response.eof();
	// Если код состояния не извлечён — считаем ответ недоступным
	if(code == 0)
		// Устанавливаем код недоступности шлюза
		code = 502;
	// Дописываем псевдо-заголовок статуса перед обычными полями
	fields.insert(fields.begin(), awh::proto::http::h2::hpack::field_t(":status", ::to_string(code)));
	// Признак установленного туннеля поверх потока HTTP/2
	const bool tunnel = ((state.ctx.mode == awh::proto::http::proxy::server_t::mode_t::TUNNEL) && (state.ctx.state == awh::proto::http::proxy::server_t::state_t::COMPLETED));
	// Помечаем ответ HEADERS выданным
	stream->answered = true;
	// Запоминаем туннельный режим потока
	stream->tunnel = tunnel;
	// Отправляем заголовки ответа кадром HEADERS
	this->_parser->sendHeaders(streamId, fields, (!tunnel && body.empty() && !dropPeer));
	// Если туннель установлен и ранние данные уже накоплены — пересылаем их цели
	if(tunnel && !stream->earlyTunnel.empty()){
		// Если соединение цели идёт через вышестоящий прокси — пересылаем ранние данные его клиенту
		if(state.upstream != nullptr)
			// Отправляем ранние данные через вышестоящий прокси
			state.upstream->send(stream->earlyTunnel.data(), stream->earlyTunnel.size());
		// Если исходящий клиент пира создан — пересылаем ранние данные напрямую
		else if(state.eid != 0)
			// Отправляем ранние данные целевому узлу
			this->_server.sendTunnel(state, stream->earlyTunnel.data(), stream->earlyTunnel.size());
		// Очищаем буфер ранних данных туннеля
		stream->earlyTunnel.clear();
	}
	// Если тело ответа непустое — ставим его в очередь кадров DATA
	if(!body.empty()){
		// Если после ответа об ошибке поток требуется сбросить — откладываем сброс до конца тела
		if(dropPeer)
			// Помечаем отложенный сброс потока
			stream->state.reset = true;
		// Ставим тело ответа в очередь кадров DATA
		const bool queued = this->queue(reinterpret_cast <const uint8_t *> (body.data()), body.size(), (!tunnel && !dropPeer), streamId);
		// Потребляем отправленные байты ответа в модуле
		state.module->consume(size);
		// Если данные не поставлены в очередь — сбрасываем поток
		if(!queued){
			// Отправляем RST_STREAM для потока с ошибкой
			this->_parser->sendRstStream(streamId, awh::proto::http::parser_http2_t::error_t::INTERNAL_ERROR);
			// Откладываем разрушение состояния потока
			this->retire(streamId);
			// Возвращаем отрицательный результат
			return false;
		}
		// Возвращаем положительный результат
		return true;
	}
	// Потребляем отправленные байты ответа в модуле
	state.module->consume(size);
	// Если требуется закрыть поток после ответа об ошибке
	if(dropPeer){
		// Отправляем RST_STREAM для потока с ошибкой
		this->_parser->sendRstStream(streamId, awh::proto::http::parser_http2_t::error_t::INTERNAL_ERROR);
		// Откладываем разрушение состояния потока
		this->retire(streamId);
	}
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод постановки данных потока в очередь кадров DATA
 *
 * @param buffer    буфер данных потока
 * @param size      размер данных потока
 * @param endStream признак завершения потока
 * @param sid       идентификатор потока, ноль для активного потока
 * @return          результат постановки данных в очередь
 *
 */
bool awh::server::HttpProxy::Http2::queue(const uint8_t * buffer, const size_t size, const bool endStream, const uint32_t sid) noexcept {
	// Искомое состояние потока
	peer_t::stream_t * stream = this->state(sid);
	// Если состояние потока не найдено либо выведено из работы — данные не принимаем
	if((stream == nullptr) || stream->retired || (this->_parser == nullptr))
		// Возвращаем отрицательный результат
		return false;
	// Если буфер данных непустой — дописываем его в очередь потока
	if(size > 0)
		// Дописываем данные в очередь кадров DATA
		stream->dataQueue.append(reinterpret_cast <const char *> (buffer), size);
	// Если получен признак завершения потока — запоминаем его до опустошения очереди
	if(endStream)
		// Помечаем завершение потока после выдачи очереди
		stream->state.end = true;
	// Передаём накопленные данные парсеру с учётом окон и короткого приёма
	return this->flush(stream->sid);
}
/**
 * @brief Метод выдачи данных туннеля потоком
 *
 * @param buffer    буфер данных туннеля
 * @param size      размер данных туннеля
 * @param endStream признак завершения потока
 * @param sid       идентификатор потока, ноль для активного потока
 * @return          результат отправки данных
 *
 */
bool awh::server::HttpProxy::Http2::data(const uint8_t * buffer, const size_t size, const bool endStream, const uint32_t sid) noexcept {
	// Ставим данные в очередь кадров DATA с учётом flow control
	return this->queue(buffer, size, endStream, sid);
}
/**
 * @brief Конструктор класса протокольного фронта соединения HTTP/2
 *
 * @param server фасад прокси-сервера
 * @param eid    идентификатор события соединения
 *
 */
awh::server::HttpProxy::Http2::Http2(http_proxy_t & server, const event::id_t eid) noexcept :
 front_t(server, eid), _checked(false), _preface{""}, _parser(nullptr) {}

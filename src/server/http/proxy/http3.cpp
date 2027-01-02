/**
 * @file http3.cpp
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
 * @brief Реализация протокольного фронта соединения HTTP/3 HTTP-прокси
 *
 * @copyright Copyright © 2026
 *
 */
/**
 * Стандартные заголовочные файлы
 */
#include <optional>
#include <algorithm>

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../../../include/sys/fmk.hpp"
#include "../../../../include/proto/http/parser/http1/http.hpp"
#include "../../../../include/num/lexical/lexical.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "internal/front.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Внутренние константы фронта HTTP/3
 *
 */
namespace {
	/**
	 * Используем пространство имён AWH
	 */
	using namespace awh;

	/**
	 * @brief Предел одновременно обслуживаемых потоков HTTP/3
	 *
	 */
	static constexpr uint32_t H3_MAX_STREAMS = 64;

	/**
	 * @brief Функция проверки заголовка, запрещённого в HTTP/2 и HTTP/3
	 *
	 * @param name название заголовка
	 * @return     признак запрещённого заголовка
	 *
	 */
	static __AWH_INLINE__ bool __awh_forbidden_http3_header__(const string_view name) noexcept {
		// Служебные поля соединения и кадрирование HTTP/1.x в HTTP/3 не переходят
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
	 * @brief Функция приведения названия заголовка к нижнему регистру HTTP/3
	 *
	 * @param name название заголовка
	 * @return     название заголовка в нижнем регистре
	 *
	 */
	static __AWH_INLINE__ string __awh_lower_http3_header__(const string_view name) noexcept {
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
	/**
	 * @brief Функция проверки ответа, завершаемого клиентом по заголовкам
	 *
	 * @param code   код состояния ответа
	 * @param method метод запроса
	 * @return       признак ответа, завершаемого по заголовкам
	 *
	 */
	static __AWH_INLINE__ bool __awh_headless_response__(const uint16_t code, const string & method) noexcept {
		// Ответы без тела и ответ на запрос HEAD клиент завершает по заголовкам
		return ((code == 204) || (code == 205) || (code == 304) || fmk::compare(method, "HEAD"));
	}
	/**
	 * @brief Функция чтения целого переменной длины QUIC
	 *
	 * @param buffer буфер исходных октетов
	 * @param size   размер исходных октетов
	 * @param offset смещение прочитанного префикса
	 * @return       значение либо пустой результат при неполном префиксе
	 *
	 */
	static __AWH_INLINE__ optional <uint64_t> __awh_read_varint__(const uint8_t * buffer, const size_t size, size_t & offset) noexcept {
		// Если буфер пустой — прочитать префикс невозможно
		if(offset >= size)
			// Возвращаем пустой результат
			return nullopt;
		/**
		 * Длина значения определяется старшими разрядами первого октета: литерал
		 * 64-разрядный, иначе 32-разрядный сдвиг расширяется неявно (C4334 у cl.exe)
		 */
		const size_t length = static_cast <size_t> (1ULL << (buffer[offset] >> 6));
		// Если значение не помещается в текущую порцию — ожидаем продолжения
		if((offset + length) > size)
			// Возвращаем пустой результат
			return nullopt;
		// Запоминаем первый октет без двух старших разрядов длины
		uint64_t result = (buffer[offset] & 0x3F);
		/**
		 * Собираем значение из оставшихся октетов
		 */
		for(size_t i = 1; i < length; i++)
			// Дописываем очередной октет значения
			result = ((result << 8) | buffer[offset + i]);
		// Смещаем позицию разбора за пределы значения
		offset += length;
		// Возвращаем прочитанное значение
		return result;
	}
	/**
	 * @brief Функция записи целого переменной длины QUIC
	 *
	 * @param value  записываемое значение
	 * @param buffer буфер назначения
	 *
	 */
	static __AWH_INLINE__ void __awh_write_varint__(const uint64_t value, string & buffer) noexcept {
		// Если значение помещается в один октет
		if(value < 0x40)
			// Дописываем одноктетовое значение
			buffer.push_back(static_cast <char> (value));
		// Если значение помещается в два октета
		else if(value < 0x4000) {
			// Дописываем старший октет с признаком двухоктетового значения
			buffer.push_back(static_cast <char> ((value >> 8) | 0x40));
			// Дописываем младший октет значения
			buffer.push_back(static_cast <char> (value));
		// Если значение помещается в четыре октета
		} else if(value < 0x40000000) {
			// Дописываем старший октет с признаком четырёхоктетового значения
			buffer.push_back(static_cast <char> ((value >> 24) | 0x80));
			// Дописываем второй октет значения
			buffer.push_back(static_cast <char> (value >> 16));
			// Дописываем третий октет значения
			buffer.push_back(static_cast <char> (value >> 8));
			// Дописываем младший октет значения
			buffer.push_back(static_cast <char> (value));
		// Для большего значения используется восьмиоктетовая форма
		} else {
			// Дописываем старший октет с признаком восьмиоктетового значения
			buffer.push_back(static_cast <char> ((value >> 56) | 0xC0));
			/**
			 * Дописываем оставшиеся октеты восьмиоктетовой формы
			 */
			for(size_t shift = 48; ; shift -= 8){
				// Дописываем очередной октет значения
				buffer.push_back(static_cast <char> (value >> shift));
				// Если младший октет уже записан — прекращаем запись
				if(shift == 0)
					// Прекращаем обход
					break;
			}
		}
	}
};

/**
 * @brief Метод применения завершения потоков, отмеченных секцией трейлеров
 *
 */
void awh::server::HttpProxy::Http3::apply() noexcept {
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
 * @brief Метод проверки работы соединения по протоколу SCTP
 *
 * @return признак работы соединения по протоколу SCTP
 *
 */
bool awh::server::HttpProxy::Http3::sctp() const noexcept {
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
 * @brief Метод досылки проводного буфера потока QUIC
 *
 * @param sid идентификатор потока QUIC
 *
 */
void awh::server::HttpProxy::Http3::drainWire(const uint64_t sid) noexcept {
	// Ищем проводный буфер потока QUIC
	auto item = this->_wire.find(sid);
	// Если проводный буфер отсутствует — досылать нечего
	if(item == this->_wire.end())
		// Выходим из метода
		return;
	// Признак работы соединения по протоколу SCTP
	const bool sctp = this->sctp();
	/**
	 * Досылаем накопленные октеты до короткого приёма транспортом
	 */
	while(!item->second.empty()){
		// Число октетов, принятых транспортом: на SCTP каждая отправка несёт границу записи
		const size_t sent = this->_server.server_t::send(this->_eid, sid, item->second.data(), item->second.size(), sctp);
		// Если транспорт ничего не принял — ожидаем следующего сигнала готовности
		if(sent == 0)
			// Выходим из метода
			return;
		// Удаляем принятую часть проводного буфера
		item->second.erase(0, sent);
	}
	// Ищем отложенный признак завершения потока
	auto fin = this->_wireFin.find(sid);
	// Если завершение потока было отложено — выдаём его пустой записью
	if((fin != this->_wireFin.end()) && fin->second){
		// Снимаем отложенный признак завершения потока
		fin->second = false;
		// На транспорте SCTP пустые записи не отправляются
		if(!sctp)
			// Отправляем признак завершения потока транспорту QUIC
			this->_server.server_t::send(this->_eid, sid, nullptr, 0, true);
	}
	// Освобождаем опустевший проводный буфер потока
	this->_wire.erase(item);
	// Освобождаем снятый признак завершения потока
	if(fin != this->_wireFin.end())
		// Удаляем запись отложенного завершения потока
		this->_wireFin.erase(fin);
}
/**
 * @brief Метод отложенного закрытия потока QUIC
 *
 * @param sid идентификатор потока QUIC
 *
 */
void awh::server::HttpProxy::Http3::retireQuic(const uint64_t sid) noexcept {
	// Ищем внутренний идентификатор потока HTTP/3
	const uint32_t streamId = this->streamId(sid);
	// Если соответствие не найдено — закрывать нечего
	if(streamId == 0)
		// Выходим из функции
		return;
	// Помечаем поток ожидающим безопасного разрушения
	this->retire(streamId);
	// Удаляем соответствие идентификаторов QUIC и внутренних потоков
	this->_quic.erase(sid);
}
/**
 * @brief Метод поиска внутреннего идентификатора потока
 *
 * @param sid идентификатор потока QUIC
 * @return    внутренний идентификатор потока
 *
 */
uint32_t awh::server::HttpProxy::Http3::streamId(const uint64_t sid) const noexcept {
	// Ищем соответствие идентификаторов QUIC и внутренних потоков
	auto item = this->_quic.find(sid);
	// Возвращаем внутренний идентификатор потока либо ноль
	return ((item != this->_quic.end()) ? item->second : 0);
}
/**
 * @brief Метод открытия UDP-сокета к цели connect-udp
 *
 * @param peer параметры пира
 * @param sid  идентификатор потока
 * @return     результат открытия UDP-сокета
 *
 */
bool awh::server::HttpProxy::Http3::openUDP([[maybe_unused]] peer_t & peer, const uint32_t sid) noexcept {
	// Ищем состояние потока
	peer_t::stream_t * stream = this->state(sid);
	// Если состояние не найдено либо выведено из работы — туннель не открываем
	if((stream == nullptr) || stream->retired)
		// Возвращаем отрицательный результат
		return false;
	// Состояние выбранного запроса
	request_t & state = *stream;
	// Если протокол не connect-udp — UDP-сокет не нужен
	if(!fmk::compare(stream->protocol, "connect-udp"))
		// Возвращаем отрицательный результат
		return false;
	// Если цель MASQUE не разобрана — туннель не открываем
	if(!this->target(stream->path, state.udpTarget.host, state.udpTarget.port))
		// Возвращаем отрицательный результат
		return false;
	// Создаём UDP-клиент к целевой точке
	state.eid = this->_server._client.issue(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::UDP);
	// Если UDP-клиент не создан — туннель не открываем
	if(state.eid == 0)
		// Возвращаем отрицательный результат
		return false;
	// Устанавливаем адрес целевой точки
	if(!this->_server._client.setTarget(state.eid, state.udpTarget.host))
		// Возвращаем отрицательный результат
		return false;
	// Устанавливаем порт целевой точки
	if(!this->_server._client.setTargetPort(state.eid, state.udpTarget.port))
		// Возвращаем отрицательный результат
		return false;
	// Связываем UDP-клиент с пиром
	this->_server._clients.emplace(state.eid, this->_eid);
	// Связываем UDP-клиент с внутренним потоком HTTP/3
	this->_server._clientStreams.emplace(state.eid, stream->sid);
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод передачи заголовков потокового запроса в модуль HTTP/1.x
 *
 * @param peer параметры пира
 * @param sid  идентификатор потока
 * @return     результат постановки заголовков запроса
 *
 */
bool awh::server::HttpProxy::Http3::submitHead(peer_t & peer, const uint32_t sid) noexcept {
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
		// Выдаём ответ кадрами HTTP/3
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
	// Признак chunked-кадрирования тела запроса
	bool chunked = false;
	// Признак объявленной длины тела запроса
	bool lengthSeen = false;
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
 * @brief Метод маршрутизации полезной нагрузки HTTP Datagram
 *
 * @param sid    идентификатор потока
 * @param buffer буфер полезной нагрузки
 * @param size   размер полезной нагрузки
 *
 */
void awh::server::HttpProxy::Http3::route(const uint32_t sid, const char * buffer, const size_t size) noexcept {
	// Ищем состояние потока
	peer_t::stream_t * stream = this->state(sid);
	// Если состояние не найдено либо выведено из работы — полезную нагрузку отбрасываем
	if((stream == nullptr) || stream->retired)
		// Выходим из функции
		return;
	// Позиция разбора Context ID
	size_t offset = 0;
	// Читаем Context ID полезной нагрузки RFC 9298
	auto context = ::__awh_read_varint__(reinterpret_cast <const uint8_t *> (buffer), size, offset);
	// Если Context ID не прочитан или не равен нулю — отбрасываем датаграмму
	if(!context.has_value() || (context.value() != 0))
		// Выходим из функции
		return;
	// Состояние выбранного запроса
	request_t & state = *stream;
	// Если целевой UDP-клиент потока создан — отправляем полезную нагрузку цели
	if(state.eid != 0)
		// Отправляем полезную нагрузку UDP целевому узлу
		this->_server._client.send(state.eid, buffer + offset, size - offset);
}
/**
 * @brief Метод разбора цели connect-udp из шаблона MASQUE
 *
 * @param path путь запроса
 * @param host имя узла UDP-цели
 * @param port порт UDP-цели
 * @return     результат разбора цели
 *
 */
bool awh::server::HttpProxy::Http3::target(const string & path, string & host, uint16_t & port) const noexcept {
	// Префикс шаблона UDP-прокси по умолчанию
	const string prefix = "/.well-known/masque/udp/";
	// Если путь не принадлежит шаблону — цель не распознана
	if((path.rfind(prefix, 0) != 0) || (path.size() <= (prefix.size() + 2)) || (path.back() != '/'))
		// Возвращаем отрицательный результат
		return false;
	// Позиция разделителя имени узла и порта
	const size_t separator = path.rfind('/', path.size() - 2);
	// Если разделитель не найден после префикса — цель не распознана
	if((separator == string::npos) || (separator <= prefix.size()))
		// Возвращаем отрицательный результат
		return false;
	// Извлекаем имя узла из шаблона
	host = path.substr(prefix.size(), separator - prefix.size());
	// Извлекаем строковое представление порта из шаблона
	const string value = path.substr(separator + 1, path.size() - separator - 2);
	/**
	 * Проверяем, что порт состоит только из десятичных разрядов
	 */
	for(char letter : value){
		// Если найден неразряд — цель не распознана
		if((letter < '0') || (letter > '9'))
			// Возвращаем отрицательный результат
			return false;
	}
	// Число, разобранное из строкового представления порта
	uint64_t number = 0;
	// Разбираем порт средством lexical без исключений
	const auto & parsed = lexical::fromChars(value.data(), (value.data() + value.size()), number);
	// Если порт разобран не целиком либо вне диапазона UDP — цель не распознана
	if(!static_cast <bool> (parsed) || (parsed.ptr != (value.data() + value.size())) || (number == 0) || (number > 65535))
		// Возвращаем отрицательный результат
		return false;
	// Сохраняем порт UDP-цели
	port = static_cast <uint16_t> (number);
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод разбора капсул DATAGRAM потока
 *
 * @param sid    идентификатор потока
 * @param buffer буфер данных потока
 * @param size   размер данных потока
 * @return       результат разбора капсул
 *
 */
bool awh::server::HttpProxy::Http3::capsule(const uint32_t sid, const uint8_t * buffer, const size_t size) noexcept {
	// Ищем состояние потока
	peer_t::stream_t * stream = this->state(sid);
	// Если состояние не найдено либо выведено из работы — капсулу не принимаем
	if((stream == nullptr) || stream->retired)
		// Возвращаем отрицательный результат
		return false;
	// Дописываем поступившие октеты в накопитель капсул
	stream->capsule.append(reinterpret_cast <const char *> (buffer), size);
	/**
	 * Разбираем все полные капсулы, накопленные в потоке данных
	 */
	while(!stream->capsule.empty()){
		// Позиция разбора текущей капсулы
		size_t offset = 0;
		// Читаем тип капсулы
		auto type = ::__awh_read_varint__(reinterpret_cast <const uint8_t *> (stream->capsule.data()), stream->capsule.size(), offset);
		// Если тип ещё не получен целиком — ожидаем продолжения потока
		if(!type.has_value())
			// Прекращаем разбор до следующей порции
			break;
		// Читаем длину значения капсулы
		auto length = ::__awh_read_varint__(reinterpret_cast <const uint8_t *> (stream->capsule.data()), stream->capsule.size(), offset);
		// Если длина ещё не получена целиком — ожидаем продолжения потока
		if(!length.has_value())
			// Прекращаем разбор до следующей порции
			break;
		// Если значение капсулы ещё не получено целиком — ожидаем продолжения потока
		if((offset + length.value()) > stream->capsule.size())
			// Прекращаем разбор до следующей порции
			break;
		// Если получена DATAGRAM capsule — передаём HTTP Datagram Payload маршрутизатору
		if(type.value() == 0)
			// Направляем полезную нагрузку капсулы в датаграммный обработчик
			this->route(sid, stream->capsule.data() + offset, length.value());
		// Удаляем обработанную капсулу из накопителя
		stream->capsule.erase(0, offset + length.value());
	}
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод отправки полезной нагрузки UDP клиенту
 *
 * @param qsid   идентификатор потока QUIC
 * @param buffer буфер полезной нагрузки
 * @param size   размер полезной нагрузки
 * @return       результат отправки датаграммы
 *
 */
bool awh::server::HttpProxy::Http3::sendDatagram(const uint64_t qsid, const void * buffer, const size_t size) noexcept {
	// Если датаграммы QUIC не поддерживаются — отправка невозможна
	if(this->_server.datagrams(this->_eid) == 0)
		// Возвращаем отрицательный результат
		return false;
	// Буфер полезной нагрузки HTTP/3 Datagram
	string payload = "";
	// Дописываем Quarter Stream ID
	::__awh_write_varint__(qsid >> 2, payload);
	// Дописываем Context ID нулевого UDP-потока
	::__awh_write_varint__(0, payload);
	// Дописываем полезную нагрузку UDP
	payload.append(reinterpret_cast <const char *> (buffer), size);
	// Если датаграмма превышает предел транспорта — отбрасываем её
	if(payload.size() > this->_server.datagrams(this->_eid))
		// Возвращаем отрицательный результат
		return false;
	// Отправляем датаграмму приложения QUIC
	return this->_server.datagram(this->_eid, payload.data(), payload.size());
}
/**
 * @brief Метод дочистки неотправленного хвоста исходящих кадров
 *
 */
void awh::server::HttpProxy::Http3::drain() noexcept {
	// Потоки с неотправленным хвостом исходящих кадров
	vector <uint64_t> streams;
	/**
	 * Перебираем проводные буферы потоков
	 */
	for(const auto & item : this->_wire)
		// Запоминаем идентификатор потока с неотправленным хвостом
		streams.push_back(item.first);
	/**
	 * Досылаем хвост каждого потока
	 */
	for(const uint64_t sid : streams)
		// Досылаем проводный буфер потока
		this->drainWire(sid);
}
/**
 * @brief Метод обработки готовности потока принимать данные
 *
 * @param sid идентификатор потока транспорта
 *
 */
void awh::server::HttpProxy::Http3::writable(const uint64_t sid) noexcept {
	// Досылаем октеты, не принятые транспортом QUIC в прошлом проходе
	this->drainWire(sid);
	// Ищем внутренний идентификатор потока HTTP/3
	const uint32_t streamId = this->streamId(sid);
	// Если поток найден — передаём накопленные данные парсеру
	if(streamId != 0)
		// Продолжаем выдачу очереди DATA
		this->flush(streamId);
}
/**
 * @brief Метод обработки датаграммы приложения
 *
 * @param data данные датаграммы
 *
 */
void awh::server::HttpProxy::Http3::message(const string & data) noexcept {
	// Позиция разбора Quarter Stream ID
	size_t offset = 0;
	// Читаем Quarter Stream ID из полезной нагрузки QUIC DATAGRAM
	auto quarter = ::__awh_read_varint__(reinterpret_cast <const uint8_t *> (data.data()), data.size(), offset);
	// Если Quarter Stream ID не прочитан — датаграмму отбрасываем
	if(!quarter.has_value())
		// Выходим из функции
		return;
	// Восстанавливаем идентификатор клиентского двунаправленного потока QUIC
	const uint64_t qsid = (quarter.value() << 2);
	// Ищем внутренний идентификатор потока HTTP/3
	const uint32_t streamId = this->streamId(qsid);
	// Если поток найден — направляем HTTP Datagram Payload обработчику
	if(streamId != 0)
		// Направляем полезную нагрузку RFC 9298 обработчику потока
		this->route(streamId, data.data() + offset, data.size() - offset);
}
/**
 * @brief Метод обработки собранных данных потока
 *
 * @param sid  идентификатор потока транспорта
 * @param data данные потока
 * @param fin  признак завершения потока
 *
 */
void awh::server::HttpProxy::Http3::stream(const uint64_t sid, const string & data, const bool fin) noexcept {
	// Если парсер HTTP/3 отсутствует — разбор невозможен
	if(this->_parser == nullptr)
		// Выходим из функции
		return;
	// На транспорте SCTP граница записи поток HTTP/3 не завершает
	const bool end = (this->sctp() ? data.empty() : fin);
	// Разбираем кадры конкретного потока QUIC
	this->_parser->parse(sid, reinterpret_cast <const uint8_t *> (data.data()), data.size(), end);
	// Применяем завершение потоков, отмеченных секцией трейлеров
	this->apply();
	// Если соединение завершено ошибкой — закрываем соединение QUIC
	if(this->_failed || this->_parser->isClosed())
		// Завершаем соединение QUIC с внутренней ошибкой HTTP/3
		this->_server.close(this->_eid, static_cast <uint64_t> (proto::http::parser_http3_t::error_t::H3_INTERNAL_ERROR), "");
}
/**
 * @brief Метод маршрутизации полезной нагрузки UDP
 *
 * @param sid    идентификатор потока
 * @param buffer буфер полезной нагрузки
 * @param size   размер полезной нагрузки
 * @return       признак обслуживания полезной нагрузки фронтом
 *
 */
bool awh::server::HttpProxy::Http3::datagram(const uint32_t sid, const void * buffer, const size_t size) noexcept {
	// Ищем состояние потока
	peer_t::stream_t * stream = this->state(sid);
	// Если поток не найден либо не является connect-udp — нагрузку не обслуживаем
	if((stream == nullptr) || stream->retired || !fmk::compare(stream->protocol, "connect-udp"))
		// Возвращаем отсутствие обслуживания
		return false;
	// Отправляем UDP payload клиенту кадром HTTP/3 DATAGRAM
	this->sendDatagram(stream->qsid, buffer, size);
	// Возвращаем признак обслуживания полезной нагрузки
	return true;
}
/**
 * @brief Метод сброса потока
 *
 * @param sid идентификатор потока
 * @return    признак обслуживания сброса фронтом
 *
 */
bool awh::server::HttpProxy::Http3::reset(const uint32_t sid) noexcept {
	// Искомое состояние потока
	peer_t::stream_t * stream = this->state(sid);
	// Если состояние потока не найдено либо выведено из работы — сбрасывать нечего
	if((stream == nullptr) || stream->retired)
		// Возвращаем отрицательный результат
		return false;
	// Идентификатор потока QUIC для сброса
	const uint64_t qsid = stream->qsid;
	// На транспорте SCTP сброса потока нет: состояние потока выводим из работы
	if(this->sctp()){
		// Откладываем разрушение состояния потока
		this->retireQuic(qsid);
		// Возвращаем положительный результат
		return true;
	}
	// Сбрасываем поток QUIC без закрытия соединения
	if(!this->_server.reset(this->_eid, qsid, static_cast <uint64_t> (proto::http::parser_http3_t::error_t::H3_INTERNAL_ERROR)))
		// Возвращаем отрицательный результат
		return false;
	// Откладываем разрушение состояния потока
	this->retireQuic(qsid);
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
bool awh::server::HttpProxy::Http3::flush(const uint32_t sid) noexcept {
	// Искомое состояние потока
	peer_t::stream_t * stream = this->state(sid);
	// Если состояние не найдено либо выведено из работы — выдача невозможна
	if((stream == nullptr) || stream->retired || (this->_parser == nullptr))
		// Возвращаем отрицательный результат
		return false;
	// Если сигнал готовности пришёл реентерабельно — откладываем повторную выдачу
	if(stream->state.sending){
		// Запоминаем необходимость повторной выдачи после текущего вызова записи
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
		// Ищем проводный буфер потока QUIC
		auto wire = this->_wire.find(stream->qsid);
		// Если транспорт не принял прежние кадры — новые кадры собирать рано
		if((wire != this->_wire.end()) && (wire->second.size() >= static_cast <size_t> (proto::http::parser_http3_t::SEND_HIGH_WATER)))
			// Прекращаем выдачу до сигнала готовности транспорта
			break;
		// Размер очередной порции данных с учётом верхнего порога парсера
		const size_t chunk = ::min(stream->dataQueue.size(), static_cast <size_t> (proto::http::parser_http3_t::SEND_HIGH_WATER));
		// Признак финальной порции данных потока: на SCTP завершение потока несёт секция трейлеров
		const bool last = (!this->sctp() && stream->state.end && (chunk == stream->dataQueue.size()));
		// Число октетов, принятых парсером в кадры DATA
		const size_t sent = this->_parser->sendData(stream->qsid, stream->dataQueue.data(), chunk, last);
		// Если парсер не принял данных — ожидаем готовности потока
		if(sent == 0)
			// Прекращаем выдачу до открытия окна
			break;
		// Удаляем принятую часть из очереди потока
		stream->dataQueue.erase(0, sent);
		// Если принята не вся порция — ожидаем готовности потока
		if(sent < chunk)
			// Прекращаем выдачу до сигнала готовности
			break;
	}
	// Снимаем защиту очереди от реентерабельного изменения
	stream->state.sending = false;
	// Если сигнал готовности пришёл во время передачи — повторяем выдачу после выхода из записи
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
		// Если соединение работает по протоколу SCTP — завершение потока несёт секция трейлеров
		if(this->sctp()){
			// Туннель завершения потока не несёт: его завершает закрытие ассоциации
			if(!stream->tunnel){
				// Поля секции трейлеров, завершающей поток
				vector <proto::http::h3::qpack::field_t> fields;
				// Отправляем секцию трейлеров, завершая ею поток
				this->_parser->sendHeaders(stream->qsid, fields, true);
			}
		// Иначе завершение потока несёт признак транспорта
		} else
			// Отправляем пустой кадр DATA с признаком завершения потока
			this->_parser->sendData(stream->qsid, nullptr, 0, true);
		// Снимаем признак завершения потока
		stream->state.end = false;
		// Откладываем разрушение завершённого потока
		this->retireQuic(stream->qsid);
	}
	// Если очередь опустошена и поток помечен к завершению либо сбросу — выполняем отложенную реакцию
	if(stream->dataQueue.empty() && (stream->state.end || stream->state.reset)){
		// Если после ответа об ошибке поток требуется закрыть — откладываем разрушение состояния
		if(stream->state.reset && !stream->retired)
			// Помечаем поток выведенным из работы
			this->retireQuic(stream->qsid);
		// Снимаем признаки завершения и сброса потока
		stream->state.end = false; stream->state.reset = false;
	}
	// Если очередь выросла выше верхнего порога — приостанавливаем исходящий источник
	if((stream->dataQueue.size() >= static_cast <size_t> (proto::http::parser_http3_t::SEND_HIGH_WATER)) && !stream->paused){
		// Если соединение цели идёт через вышестоящий прокси — приостанавливаем его клиента
		if(state.upstream != nullptr)
			// Приостанавливаем клиента вышестоящего прокси
			stream->paused = state.upstream->pause();
		// Если исходящий клиент создан — приостанавливаем прямое соединение
		else if(state.eid != 0)
			// Приостанавливаем прямой исходящий клиент
			stream->paused = this->_server._client.pause(state.eid);
	// Если очередь опустилась ниже нижнего порога — возобновляем ранее приостановленный источник
	} else if(stream->paused && (stream->dataQueue.size() <= static_cast <size_t> (proto::http::parser_http3_t::SEND_LOW_WATER))) {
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
bool awh::server::HttpProxy::Http3::submit(peer_t & peer, const uint32_t sid) noexcept {
	// Искомое состояние потока
	peer_t::stream_t * stream = this->state(sid);
	// Если состояние не найдено, выведено из работы либо запрос уже передан
	if((stream == nullptr) || stream->retired || stream->submitted)
		// Возвращаем отрицательный результат
		return false;
	// Помечаем запрос переданным в модуль HTTP/1.x
	stream->submitted = true;
	// Проводное представление запроса HTTP/1.1
	string wire = "";
	// Цель запроса в absolute-form либо authority-form
	string target = "";
	// Признак CONNECT
	const bool connect = fmk::compare(stream->method, "CONNECT");
	// Если протокол расширенного CONNECT указан вне CONNECT — запрос некорректен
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
		request_t & state = *stream; state.module->failure(state.ctx, 400);
		// Выдаём ответ кадрами HTTP/3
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
	// Если заявлен connect-udp — открываем UDP-сокет к цели до разбора запроса модулем HTTP/1.x
	if(fmk::compare(stream->protocol, "connect-udp") && !this->openUDP(peer, stream->sid))
		// Возвращаем отрицательный результат
		return false;
	// Готовим протокольный модуль к новому запросу
	request_t & state = *stream; state.module->reset(state.ctx);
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
bool awh::server::HttpProxy::Http3::streamHead(peer_t & peer, const uint32_t sid) noexcept {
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
	// Поля заголовков потокового ответа HTTP/3
	vector <proto::http::h3::qpack::field_t> fields;
	// Парсер проводного ответа HTTP/1.x
	proto::http::parser_http_t response(proto::http::direct_t::RESPONSE);
	// Регистрируем извлечение кода состояния из провайдера ответа
	response.on(proto::http::parser_http_t::provider_callback_t([&code](const uint32_t, const proto::http::provider_t * provider, const bool) noexcept -> bool {
		// Если получен провайдер финальных заголовков ответа
		if((provider != nullptr) && (provider->direct == proto::http::direct_t::RESPONSE))
			// Запоминаем код состояния ответа
			code = static_cast <const proto::http::response_t *> (provider)->code;
		// Продолжаем разбор
		return true;
	}));
	// Регистрируем перенос обычных заголовков ответа в HTTP/3
	response.on(proto::http::parser_http_t::header_callback_t([&fields](const uint32_t, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Если заголовок не трейлер и не относится к служебным полям соединения — переносим его
		if((part != proto::http::parser_t::part_t::TRAILER) && !::__awh_forbidden_http3_header__(name))
			// Дописываем поле в набор заголовков HTTP/3
			fields.emplace_back(::__awh_lower_http3_header__(name), string(value));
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
	fields.insert(fields.begin(), proto::http::h3::qpack::field_t(":status", ::to_string(code)));
	// Помечаем ответ HEADERS выданным
	stream->answered = true;
	// Отправляем заголовки ответа кадром HEADERS без завершения потока
	this->_parser->sendHeaders(stream->qsid, fields, false);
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
bool awh::server::HttpProxy::Http3::read([[maybe_unused]] peer_t & peer, [[maybe_unused]] const uint8_t * buffer, [[maybe_unused]] const size_t size) noexcept {
	// Данные соединения HTTP/3 поступают отдельными потоками QUIC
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
bool awh::server::HttpProxy::Http3::answer(peer_t &, const bool dropPeer, const uint32_t sid) noexcept {
	// Искомое состояние потока
	peer_t::stream_t * stream = this->state(sid);
	// Если состояние не найдено либо выведено из работы — ответ не выдаём
	if((stream == nullptr) || stream->retired || (this->_parser == nullptr))
		// Возвращаем отрицательный результат
		return false;
	// Размер буфера данных ответа
	size_t size = 0;
	// Буфер данных ответа
	uint8_t * buffer = nullptr;
	// Состояние выбранного запроса
	request_t & state = (* stream);
	// Идентификатор потока QUIC
	const uint64_t qsid = stream->qsid;
	// Если извлечение буфера данных ответа не выполнено
	if(!state.module->buffer(&buffer, size, state.ctx)){
		// Если требуется закрыть поток после ответа об ошибке — откладываем разрушение
		if(dropPeer)
			// Помечаем поток выведенным из работы
			this->retireQuic(qsid);
		// Возвращаем отрицательный результат
		return false;
	}
	// Тело проводного ответа
	string body = "";
	// Код состояния проводного ответа
	uint16_t code = 0;
	// Поля заголовков ответа HTTP/3
	vector <proto::http::h3::qpack::field_t> fields;
	// Парсер проводного ответа HTTP/1.x
	proto::http::parser_http_t response(proto::http::direct_t::RESPONSE);
	// Регистрируем извлечение кода состояния из провайдера ответа
	response.on(proto::http::parser_http_t::provider_callback_t([&code](const uint32_t, const proto::http::provider_t * provider, const bool) noexcept -> bool {
		// Если получен провайдер финальных заголовков ответа
		if((provider != nullptr) && (provider->direct == proto::http::direct_t::RESPONSE))
			// Запоминаем код состояния ответа
			code = static_cast <const proto::http::response_t *> (provider)->code;
		// Продолжаем разбор
		return true;
	}));
	// Регистрируем перенос обычных заголовков ответа в HTTP/3
	response.on(proto::http::parser_http_t::header_callback_t([&fields](const uint32_t, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Если заголовок не трейлер и не относится к служебным полям соединения — переносим его
		if((part != proto::http::parser_t::part_t::TRAILER) && !::__awh_forbidden_http3_header__(name))
			// Дописываем поле в набор заголовков HTTP/3
			fields.emplace_back(::__awh_lower_http3_header__(name), string(value));
		// Продолжаем разбор
		return true;
	}));
	// Регистрируем накопление тела проводного ответа
	response.on(proto::http::parser_http_t::data_callback_t([&body](const uint32_t, const void * data, const size_t length, const bool) noexcept -> bool {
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
	fields.insert(fields.begin(), proto::http::h3::qpack::field_t(":status", ::to_string(code)));
	// Признак установленного туннеля поверх потока HTTP/3
	const bool tunnel = ((state.ctx.mode == proto::http::proxy::server_t::mode_t::TUNNEL) && (state.ctx.state == proto::http::proxy::server_t::state_t::COMPLETED));
	// Помечаем ответ HEADERS выданным
	stream->answered = true;
	// Запоминаем туннельный режим потока
	stream->tunnel = tunnel;
	// Признак завершения потока вместе с заголовками ответа
	const bool endStream = (!tunnel && body.empty());
	// Отправляем заголовки ответа кадром HEADERS
	this->_parser->sendHeaders(qsid, fields, (this->sctp() ? false : endStream));
	// На транспорте SCTP завершение потока несёт секция трейлеров
	if(this->sctp() && endStream && !::__awh_headless_response__(code, stream->method)){
		// Поля секции трейлеров, завершающей поток
		vector <proto::http::h3::qpack::field_t> trailers;
		// Отправляем секцию трейлеров, завершая ею поток
		this->_parser->sendHeaders(qsid, trailers, true);
	}
	// Если туннель установлен и ранние данные уже накоплены — пересылаем их цели
	if(tunnel && !stream->earlyTunnel.empty()){
		// Если соединение цели идёт через вышестоящий прокси — пересылаем данные его клиенту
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
		// Если после ответа об ошибке поток требуется закрыть — откладываем разрушение до конца тела
		if(dropPeer)
			// Помечаем отложенное закрытие потока
			stream->state.reset = true;
		// Ставим тело ответа в очередь кадров DATA
		const bool queued = this->queue(reinterpret_cast <const uint8_t *> (body.data()), body.size(), !tunnel, stream->sid);
		// Потребляем отправленные байты ответа в модуле
		state.module->consume(size);
		// Если данные не поставлены в очередь — откладываем разрушение потока
		if(!queued){
			// Помечаем поток выведенным из работы
			this->retireQuic(qsid);
			// Возвращаем отрицательный результат
			return false;
		}
		// Возвращаем положительный результат
		return true;
	}
	// Потребляем отправленные байты ответа в модуле
	state.module->consume(size);
	// Если требуется закрыть поток после ответа об ошибке — откладываем разрушение
	if(dropPeer)
		// Помечаем поток выведенным из работы
		this->retireQuic(qsid);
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
bool awh::server::HttpProxy::Http3::queue(const uint8_t * buffer, const size_t size, const bool endStream, const uint32_t sid) noexcept {
	// Искомое состояние потока
	peer_t::stream_t * stream = this->state(sid);
	// Если состояние не найдено либо выведено из работы — данные не принимаем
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
bool awh::server::HttpProxy::Http3::data(const uint8_t * buffer, const size_t size, const bool endStream, const uint32_t sid) noexcept {
	// Ставим данные в очередь кадров DATA HTTP/3
	return this->queue(buffer, size, endStream, sid);
}
/**
 * @brief Конструктор класса протокольного фронта соединения HTTP/3
 *
 * @param server фасад прокси-сервера
 * @param eid    идентификатор события соединения
 *
 */
awh::server::HttpProxy::Http3::Http3(http_proxy_t & server, const event::id_t eid) noexcept : front_t(server, eid), _parser(nullptr) {
	// Помечаем соединение как работающее по HTTP/3
	this->_active = true;
	// Создаём парсер HTTP/3 в роли сервера
	this->_parser = make_unique <proto::http::parser_http3_t> (proto::http::direct_t::REQUEST);
	// Создаём собственные параметры SETTINGS соединения
	proto::http::parser_http3_t::settings_t settings;
	// Разрешаем HTTP/3 Datagram для RFC 9297 и RFC 9298
	settings.datagram = true;
	// Разрешаем расширенный CONNECT RFC 9220
	settings.enableConnectProtocol = true;
	// Применяем параметры до отправки SETTINGS
	this->_parser->settings(settings);
	// Устанавливаем пороги выдачи данных парсера HTTP/3
	this->_parser->sendWaterMarks(proto::http::parser_http3_t::SEND_HIGH_WATER, proto::http::parser_http3_t::SEND_LOW_WATER);
	// Устанавливаем пороги буфера отправки потоков QUIC
	this->_server.sendWaterMarks(this->_eid, proto::http::parser_http3_t::SEND_HIGH_WATER, proto::http::parser_http3_t::SEND_LOW_WATER);
	// Регистрируем открытие однонаправленных потоков QUIC
	this->_parser->on(proto::http::parser_http3_t::open_callback_t([this]() noexcept -> int64_t {
		// Открываем однонаправленный поток приложения QUIC
		const uint64_t sid = this->_server.open(this->_eid, true);
		// Если поток открыть не удалось — сообщаем парсеру о повторе позже
		if(sid == proto::quic::connection_t::INVALID_STREAM)
			// Возвращаем отрицательный результат
			return -1;
		// Возвращаем идентификатор открытого потока
		return static_cast <int64_t> (sid);
	}));
	// Регистрируем запись исходящих кадров в потоки QUIC
	this->_parser->on(proto::http::parser_http3_t::write_callback_t([this](const uint64_t sid, const void * buffer, const size_t size, const bool fin) noexcept {
		// Признак работы соединения по протоколу SCTP
		const bool sctp = this->sctp();
		// На транспорте SCTP пустые записи не отправляются: завершение потока несёт секция трейлеров
		if(sctp && (size == 0))
			// Выходим из функции
			return;
		// Ищем проводный буфер потока QUIC
		auto item = this->_wire.find(sid);
		// Если прежние кадры потока ещё не приняты транспортом — порядок кадров нарушать нельзя
		if((item != this->_wire.end()) && !item->second.empty()){
			// Если кадр непустой — дописываем его в проводный буфер потока
			if(size > 0)
				// Дописываем октеты кадра в проводный буфер потока
				item->second.append(reinterpret_cast <const char *> (buffer), size);
			// Если кадр завершает поток — откладываем признак завершения
			if(fin && !sctp)
				// Помечаем завершение потока отложенным до опустошения проводного буфера
				this->_wireFin[sid] = true;
			// Выходим из функции
			return;
		}
		// Число октетов, принятых транспортом: на SCTP каждая отправка несёт границу записи
		const size_t sent = this->_server.server_t::send(this->_eid, sid, buffer, size, sctp);
		// Если транспорт принял не весь кадр — остаток уходит в проводный буфер потока
		if(sent < size)
			// Дописываем непринятый остаток кадра в проводный буфер потока
			this->_wire[sid].append(reinterpret_cast <const char *> (buffer) + sent, (size - sent));
		// Если кадр завершает поток
		if(fin && !sctp){
			// Если кадр принят целиком — признак завершения выдаём отдельной пустой записью
			if(sent == size)
				// Отправляем признак завершения потока транспорту QUIC
				this->_server.server_t::send(this->_eid, sid, nullptr, 0, true);
			// Иначе завершение откладывается до опустошения проводного буфера
			else
				// Помечаем завершение потока отложенным
				this->_wireFin[sid] = true;
		}
	}));
	// Регистрируем фазы приёма сообщения потока HTTP/3
	this->_parser->on(proto::http::parser_http3_t::phase_callback_t([this](const uint64_t sid, const proto::http::parser_http3_t::phase_t phase, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Секция трейлеров на транспорте SCTP несёт завершение потока
		if(this->sctp() && (phase == proto::http::parser_http3_t::phase_t::END) && (part == proto::http::parser_t::part_t::TRAILER)){
			// Запоминаем поток, завершение которого применяется после разбора кадров
			this->_ended.push_back(sid);
			// Продолжаем разбор
			return true;
		}
		// Завершение сообщения запроса: тело chunked требует завершающего кадра
		if((phase == proto::http::parser_http3_t::phase_t::END) && (part == proto::http::parser_t::part_t::NONE)){
			// Ищем внутренний идентификатор потока HTTP/3
			const uint32_t streamId = this->streamId(sid);
			// Ищем состояние потока
			peer_t::stream_t * stream = ((streamId != 0) ? this->state(streamId) : nullptr);
			// Если тело запроса кадрируется chunked и ещё не закрыто — закрываем его
			if((stream != nullptr) && !stream->retired && stream->submitted && stream->chunked && !stream->endStream && !stream->tunnel){
				// Ищем пира, которому принадлежит поток
				auto linked = this->_server._peers.find(this->_eid);
				// Если пир найден — подаём завершающий кадр тела модулю HTTP/1.x
				if(linked != this->_server._peers.end()){
					// Завершающий chunked-кадр тела
					const string tail = "0\r\n\r\n";
					// Подаём завершающий кадр тела в модуль HTTP/1.x
					this->_server.read(this->_eid, linked->second, reinterpret_cast <const uint8_t *> (tail.data()), tail.size(), streamId);
				}
				// Помечаем завершение тела клиентом
				stream->endStream = true;
			}
		}
		// Продолжаем разбор
		return true;
	}));
	// Регистрируем применение SETTINGS удалённой стороны
	this->_parser->on(proto::http::parser_http3_t::settings_callback_t([]() noexcept {}));
	// Регистрируем открытие нового потока HTTP/3
	this->_parser->on(proto::http::parser_http3_t::begin_callback_t([this](const uint64_t sid) noexcept -> bool {
		// Если достигнут предел параллельных потоков — отвергаем новый поток
		if(this->_quic.size() >= H3_MAX_STREAMS)
			// Отвергаем поток
			return false;
		// Выделяем внутренний идентификатор потока HTTP/3
		const uint32_t streamId = this->_nsid++;
		// Создаём состояние нового потока
		auto stream = this->_streams.try_emplace(streamId);
		// Если состояние уже выведено из работы — отвергаем поток
		if(stream.first->second.retired)
			// Отвергаем поток
			return false;
		// Настраиваем протокольный модуль состояния потока
		this->_server.setupRequest(stream.first->second, this->_eid, streamId, true);
		// Помечаем поток получившим событие begin
		stream.first->second.started = true;
		// Запоминаем внутренний идентификатор потока
		stream.first->second.sid = streamId;
		// Запоминаем идентификатор потока QUIC
		stream.first->second.qsid = sid;
		// Назначаем поток активным
		this->_sid = streamId;
		// Сохраняем соответствие идентификаторов QUIC и HTTP/3
		this->_quic.emplace(sid, streamId);
		// Продолжаем разбор потока
		return true;
	}));
	// Регистрируем перенос полей потока в проводное представление
	this->_parser->on(proto::http::parser_http3_t::header_callback_t([this](const uint64_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept -> bool {
		// Ищем внутренний идентификатор потока HTTP/3
		const uint32_t streamId = this->streamId(sid);
		// Если поток не найден — прекращаем разбор
		if(streamId == 0)
			// Отвергаем поток
			return false;
		// Ищем состояние потока
		peer_t::stream_t * stream = this->state(streamId);
		// Если состояние не найдено либо выведено из работы — прекращаем разбор
		if((stream == nullptr) || stream->retired)
			// Отвергаем поток
			return false;
		// Трейлеры запроса в текущем фронте не переносятся
		if(part == proto::http::parser_t::part_t::TRAILER)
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
		// Обычные поля переносим в проводное представление
		else if(!name.empty() && (name.front() != ':'))
			// Дописываем обычное поле запроса
			stream->headers.emplace_back(string(name), string(value));
		// Продолжаем разбор
		return true;
	}));
	// Регистрируем завершение блока полей запроса
	this->_parser->on(proto::http::parser_http3_t::provider_callback_t([this](const uint64_t sid, const proto::http::provider_t * provider, const bool endStream) noexcept -> bool {
		// Провайдер трейлеров не обслуживается
		if(provider == nullptr)
			// Продолжаем разбор
			return true;
		// Ищем внутренний идентификатор потока HTTP/3
		const uint32_t streamId = this->streamId(sid);
		// Если поток не найден — прекращаем разбор
		if(streamId == 0)
			// Отвергаем поток
			return false;
		// Ищем состояние потока
		peer_t::stream_t * stream = this->state(streamId);
		// Если состояние не найдено либо выведено из работы — прекращаем разбор
		if((stream == nullptr) || stream->retired)
			// Отвергаем поток
			return false;
		// Если провайдер запроса получен — уточняем метод, путь и протокол
		if((provider != nullptr) && (provider->direct == proto::http::direct_t::REQUEST)){
			// Провайдер разобранного запроса HTTP/3
			const proto::http::request_t * request = static_cast <const proto::http::request_t *> (provider);
			// Уточняем метод запроса по провайдеру
			stream->method = string(proto::http::methodName(request));
			// Уточняем путь запроса по провайдеру
			if(!request->uri.empty())
				// Запоминаем путь запроса
				stream->path = request->uri;
			// Запоминаем протокол расширенного CONNECT
			if(!request->protocol.empty())
				// Сохраняем протокол RFC 9220
				stream->protocol = request->protocol;
		}
		// Если поток завершён без DATA либо это CONNECT — передаём запрос в модуль HTTP/1.x
		if(endStream || fmk::compare(stream->method, "CONNECT")){
			// Если клиент завершил поток — запоминаем признак завершения
			if(endStream)
				// Помечаем поток завершённым клиентом
				stream->endStream = true;
			// Передаём запрос в модуль HTTP/1.x
			if(auto linked = this->_server._peers.find(this->_eid); (linked != this->_server._peers.end()) && !this->submit(linked->second, streamId))
				// Отвергаем поток
				return false;
		// Иначе запускаем потоковую передачу: заголовки выдаются до тела
		} else {
			// Помечаем поток незавершённым клиентом
			stream->endStream = false;
			// Выдаём заголовки запроса в модуль до получения тела
			if(auto linked = this->_server._peers.find(this->_eid); (linked == this->_server._peers.end()) || !this->submitHead(linked->second, streamId))
				// Отвергаем поток
				return false;
		}
		// Продолжаем разбор
		return true;
	}));
	// Регистрируем приём DATA-кадров запроса либо туннеля
	this->_parser->on(proto::http::parser_http3_t::data_callback_t([this](const uint64_t sid, const void * data, const size_t size, const bool endStream) noexcept -> bool {
		// Ищем внутренний идентификатор потока HTTP/3
		const uint32_t streamId = this->streamId(sid);
		// Если поток не найден — прекращаем разбор
		if(streamId == 0)
			// Отвергаем поток
			return false;
		// Ищем состояние потока
		peer_t::stream_t * stream = this->state(streamId);
		// Если состояние не найдено либо выведено из работы — прекращаем разбор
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
				state.upstream->send(data, size);
			// Если исходящий клиент потока создан — пересылаем данные напрямую
			else if(state.eid != 0)
				// Отправляем данные туннеля целевому узлу
				this->_server.sendTunnel(state, data, size);
			// Иначе накапливаем ранние данные туннеля
			else
				// Сохраняем ранние данные туннеля до подключения
				stream->earlyTunnel.append(reinterpret_cast <const char *> (data), size);
		// Если поток connect-udp уже отвечает капсулами — разбираем DATAGRAM capsule
		} else if(stream->answered && fmk::compare(stream->protocol, "connect-udp")) {
			// Разбираем капсулы из текущей порции потока данных
			if(!this->capsule(streamId, reinterpret_cast <const uint8_t *> (data), size))
				// Отвергаем поток
				return false;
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
				string frame = fmk::format("%zx", size);
				// Дописываем разделитель заголовка кадра
				frame += "\r\n";
				// Дописываем данные кадра
				frame.append(reinterpret_cast <const char *> (data), size);
				// Дописываем завершитель кадра
				frame += "\r\n";
				// Подаём DATA-кадр тела в модуль HTTP/1.x
				this->_server.read(this->_eid, linked->second, reinterpret_cast <const uint8_t *> (frame.data()), frame.size(), streamId);
			// Иначе подаём сырые данные тела в модуль HTTP/1.x
			} else
				// Подаём DATA-кадр тела в модуль HTTP/1.x
				this->_server.read(this->_eid, linked->second, reinterpret_cast <const uint8_t *> (data), size, streamId);
			/**
			 * Если клиент завершил поток и тело кадрируется chunked — закрываем тело
			 */
			if(endStream && stream->chunked){
				// Завершающий chunked-кадр тела
				const string tail = "0\r\n\r\n";
				// Подаём завершающий кадр тела в модуль HTTP/1.x
				this->_server.read(this->_eid, linked->second, reinterpret_cast <const uint8_t *> (tail.data()), tail.size(), streamId);
			}
			// Помечаем завершение тела клиентом
			stream->endStream = endStream;
		// Иначе накапливаем тело до завершения потока
		} else {
			// Накапливаем тело запроса
			stream->body.append(reinterpret_cast <const char *> (data), size);
			// Если клиент завершил поток — передаём запрос в модуль HTTP/1.x
			if(endStream){
				// Помечаем поток завершённым клиентом
				stream->endStream = true;
				// Передаём запрос в модуль HTTP/1.x
				if(auto linked = this->_server._peers.find(this->_eid); (linked == this->_server._peers.end()) || !this->submit(linked->second, streamId))
					// Отвергаем поток
					return false;
			}
		}
		// Продолжаем разбор
		return true;
	}));
	// Регистрируем закрытие потока HTTP/3
	this->_parser->on(proto::http::parser_http3_t::close_callback_t([this](const uint64_t sid, [[maybe_unused]] const proto::http::parser_http3_t::error_t code) noexcept {
		// Откладываем разрушение состояния потока
		this->retireQuic(sid);
	}));
	// Регистрируем ошибку уровня соединения HTTP/3
	this->_parser->on(proto::http::parser_http3_t::error_callback_t([this](const proto::http::parser_http3_t::error_t code, const string_view message) noexcept {
		// Запоминаем ошибку уровня соединения
		this->_failed = true;
		// Закрываем соединение QUIC с кодом ошибки протокола HTTP/3
		this->_server.close(this->_eid, static_cast <uint64_t> (code), message);
	}));
	// Регистрируем готовность потока принимать данные DATA
	this->_parser->on(proto::http::parser_http3_t::writable_callback_t([this](const uint64_t sid, [[maybe_unused]] const size_t room) noexcept {
		// Ищем внутренний идентификатор потока HTTP/3
		const uint32_t streamId = this->streamId(sid);
		// Если поток найден — передаём накопленные данные парсеру
		if(streamId != 0)
			// Продолжаем выдачу очереди DATA
			this->flush(streamId);
	}));
	// Регистрируем обрыв потока HTTP/3 транспортом QUIC
	this->_parser->on(proto::http::parser_http3_t::abort_callback_t([this](const uint64_t sid, [[maybe_unused]] const proto::http::parser_http3_t::error_t code, [[maybe_unused]] const bool stop) noexcept {
		// Откладываем разрушение состояния потока
		this->retireQuic(sid);
	}));
	// Отправляем серверный SETTINGS и открываем служебные потоки
	this->_parser->sendSettings();
}

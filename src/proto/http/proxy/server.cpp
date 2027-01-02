/**
 * @file server.cpp
 * @date 2026-11-28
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
 * @brief Реализация серверной стороны протокола HTTP-прокси — разбор запросов клиентов CONNECT
 *        и absolute-form парсером HTTP/1.x, сборка ответов прокси и проверка авторизации
 *        на прокси (Basic/Digest/Bearer)
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартный заголовочный файл
 */
#include <cstring>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../../include/sys/fmk.hpp"
#include "../../../../include/sys/log.hpp"
#include "../../../../include/sys/chrono.hpp"

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../../../include/proto/http/proxy/server.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Используем пространство имён placeholders
 */
using namespace placeholders;

/**
 * @brief Инкапсулируем статические функции в пространство имён
 *
 */
namespace {
	/**
	 * Используем пространство имён AWH
	 */
	using namespace awh;

	/**
	 * @brief Функция формирования текущей даты в формате HTTP (RFC 9110 §5.6.7)
	 *
	 * @return текущая дата в формате IMF-fixdate (заголовок Date)
	 *
	 */
	static __AWH_INLINE__ string __awh_http_date__() noexcept {
		// Объект работы с датой и временем
		static thread_local chrono_t chrono;
		// Текущий штамп времени в секундах
		const uint64_t stamp = chrono.timestamp(chrono_t::type_t::SECONDS);
		// Возвращаем дату в формате HTTP-заголовка Date
		return chrono.format(stamp, chrono_t::standard_t::RFC1123);
	}
	/**
	 * @brief Функция извлечения токена схемы авторизации из значения заголовка
	 *
	 * @param value значение заголовка авторизации
	 * @return      токен схемы авторизации
	 *
	 */
	static __AWH_INLINE__ string_view __awh_scheme__(const string_view value) noexcept {
		// Позиция первого пробельного символа после токена схемы
		const size_t pos = value.find_first_of(" \t");
		// Возвращаем токен схемы авторизации
		return ((pos == string_view::npos) ? value : value.substr(0, pos));
	}
	/**
	 * @brief Функция получения токена схемы по типу авторизации
	 *
	 * @param type тип (схема) авторизации
	 * @return     токен схемы авторизации
	 *
	 */
	static constexpr string_view __awh_scheme_name__(const awh::proto::http::auth_t::type_t type) noexcept {
		/**
		 * Определяем токен схемы по её типу
		 */
		switch(static_cast <uint8_t> (type)){
			// Для схемы Basic
			case static_cast <uint8_t> (awh::proto::http::auth_t::type_t::BASIC):
				// Возвращаем токен схемы Basic
				return "basic";
			// Для схемы Digest
			case static_cast <uint8_t> (awh::proto::http::auth_t::type_t::DIGEST):
				// Возвращаем токен схемы Digest
				return "digest";
			// Для схемы Bearer
			case static_cast <uint8_t> (awh::proto::http::auth_t::type_t::BEARER):
				// Возвращаем токен схемы Bearer
				return "bearer";
			// Для схемы HMAC
			case static_cast <uint8_t> (awh::proto::http::auth_t::type_t::HMAC):
				// Возвращаем токен схемы HMAC
				return "hmac";
			// Для прочих типов
			default:
				// Токен схемы не определён
				return "";
		}
	}
	/**
	 * @brief Функция регистронезависимого сравнения строк (ASCII)
	 *
	 * @param left  первая строка
	 * @param right вторая строка
	 * @return      результат сравнения
	 *
	 */
	static __AWH_INLINE__ bool __awh_iequals__(const string_view left, const string_view right) noexcept {
		// Если длины строк не совпадают
		if(left.size() != right.size())
			// Строки не равны
			return false;
		/**
		 * Сравниваем строки посимвольно
		 */
		for(size_t i = 0; i < left.size(); i++){
			// Символ левой строки в нижнем регистре
			const char leftChar = ((left[i] >= 'A') && (left[i] <= 'Z')) ? static_cast <char> (left[i] + ('a' - 'A')) : left[i];
			// Символ правой строки в нижнем регистре
			const char rightChar = ((right[i] >= 'A') && (right[i] <= 'Z')) ? static_cast <char> (right[i] + ('a' - 'A')) : right[i];
			// Если символы не совпадают
			if(leftChar != rightChar)
				// Строки не равны
				return false;
		}
		// Строки равны
		return true;
	}
	/**
	 * @brief Функция проверки принадлежности заголовка к hop-by-hop
	 *
	 * @details Заголовки hop-by-hop и заголовки кадрирования тела не пересылаются
	 *          через прокси: они относятся к одному соединению, а тело сообщения
	 *          кадрируется заново при сборке пересылаемого ответа.
	 *
	 * @param name имя заголовка
	 * @return     признак того, что заголовок не пересылается
	 *
	 */
	static __AWH_INLINE__ bool __awh_hop_by_hop__(const string_view name) noexcept {
		// Заголовки, не пересылаемые через прокси
		static constexpr string_view HOP_BY_HOP[] = {
			"host", "connection", "keep-alive", "proxy-authenticate", "proxy-authorization",
			"proxy-connection", "te", "trailer", "transfer-encoding", "upgrade", "content-length"
		};
		/**
		 * Перебираем заголовки, не пересылаемые через прокси
		 */
		for(const auto & item : HOP_BY_HOP){
			// Если имя заголовка совпадает с не пересылаемым
			if(::__awh_iequals__(name, item))
				// Заголовок не пересылается
				return true;
		}
		// Заголовок пересылается
		return false;
	}
	/**
	 * @brief Функция проверки заголовка по токенам Connection
	 *
	 * @details Заголовки, названные токенами заголовка Connection, не пересылаются
	 *          через прокси (RFC 9110 §7.6.1).
	 *
	 * @param name   имя заголовка
	 * @param tokens токены заголовка Connection
	 * @return       признак того, что заголовок не пересылается
	 *
	 */
	static __AWH_INLINE__ bool __awh_nominated__(const string_view name, const vector <string_view> & tokens) noexcept {
		/**
		 * Перебираем токены заголовка Connection
		 */
		for(const auto & token : tokens){
			// Если имя заголовка совпадает с токеном
			if(::__awh_iequals__(name, token))
				// Заголовок назван токеном и не пересылается
				return true;
		}
		// Заголовок токенами не назван
		return false;
	}
	/**
	 * @brief Функция сбора токенов заголовка Connection
	 *
	 * @details Токены разделяются запятыми, окружающие пробельные символы
	 *          не значимы (RFC 9110 §5.6.1); собранные токены называют
	 *          заголовки, не пересылаемые через прокси (§7.6.1).
	 *
	 * @param value  значение заголовка Connection
	 * @param tokens контейнер собранных токенов
	 *
	 */
	static __AWH_INLINE__ void __awh_connection_tokens__(const string_view value, vector <string_view> & tokens) noexcept {
		// Позиция начала очередного токена
		size_t begin = 0;
		/**
		 * Разбираем список токенов, разделённых запятыми
		 */
		while(begin <= value.size()){
			// Позиция разделителя после текущего токена
			const size_t pos = value.find(',', begin);
			// Позиция конца текущего токена
			const size_t end = ((pos == string_view::npos) ? value.size() : pos);
			// Позиция конца токена без хвостовых пробельных символов
			size_t last = end;
			// Позиция начала токена без ведущих пробельных символов
			size_t first = begin;
			/**
			 * Пропускаем ведущие пробельные символы токена
			 */
			while((first < last) && ((value[first] == ' ') || (value[first] == '\t')))
				// Сдвигаем начало токена
				first++;
			/**
			 * Пропускаем хвостовые пробельные символы токена
			 */
			while((last > first) && ((value[last - 1] == ' ') || (value[last - 1] == '\t')))
				// Сдвигаем конец токена
				last--;
			// Если токен не пуст
			if(last > first)
				// Сохраняем токен
				tokens.push_back(value.substr(first, last - first));
			// Если разделитель не найден
			if(pos == string_view::npos)
				// Завершаем разбор списка
				break;
			// Сдвигаем начало за разделитель
			begin = pos + 1;
		}
	}
	/**
	 * @brief Функция разбора адресата запроса на имя узла и порт
	 *
	 * @details Для метода CONNECT цель разбирается как authority-form (host:port,
	 *          порт обязателен, литерал IPv6 в скобках). Для прочих методов цель
	 *          разбирается как absolute-form со схемой http:// (порт необязателен).
	 *          Цели в origin-form, asterisk-form и со схемой https:// отвергаются.
	 *
	 * @param target  цель запроса клиента
	 * @param connect флаг метода CONNECT (authority-form)
	 * @param host    имя узла адресата для установки (без скобок литерала IPv6)
	 * @param port    порт адресата для установки (0 — порт не указан)
	 * @return        результат разбора адресата
	 *
	 */
	static __AWH_INLINE__ bool __awh_authority__(const string & target, const bool connect, string & host, uint16_t & port) noexcept {
		// Очищаем имя узла адресата
		host.clear();
		// Сбрасываем порт адресата
		port = 0;
		// Представление строки authority цели запроса
		string_view authority = target;
		// Если метод запроса — CONNECT
		if(connect){
			// Если цель не в authority-form (схема, путь либо пустая цель)
			if((target.find("://") != string::npos) || target.empty() || (target[0] == '/'))
				// Адресат не разобран
				return false;
		// Прочие методы требуют цель в absolute-form со схемой http://
		} else {
			// Если цель короче минимальной absolute-form
			if(target.size() < 8)
				// Адресат не разобран
				return false;
			// Если схема цели не http://
			if(!::__awh_iequals__(string_view(target.data(), 7), "http://"))
				// Адресат не разобран
				return false;
			// Позиция конца authority (первый разделитель пути/запроса/фрагмента)
			const size_t end = target.find_first_of("/?#", 7);
			// Выделяем строку authority цели запроса
			authority = string_view(target.data() + 7, ((end == string::npos) ? target.size() : end) - 7);
		}
		// Если строка authority пуста
		if(authority.empty())
			// Адресат не разобран
			return false;
		// Указатель на начало строки authority
		const char * begin = authority.data();
		// Указатель на конец строки authority
		const char * limit = (begin + authority.size());
		// Указатель на начало поиска разделителя порта
		const char * search = begin;
		// Флаг литерала IPv6 в скобках
		bool bracketed = false;
		// Если authority начинается с литерала IPv6
		if(* begin == '['){
			// Ищем закрывающую скобку литерала IPv6
			const char * bracket = static_cast <const char *> (::memchr(begin, ']', static_cast <size_t> (limit - begin)));
			// Если закрывающая скобка не найдена
			if(bracket == nullptr)
				// Адресат не разобран
				return false;
			// Смещаем начало поиска разделителя порта за закрывающую скобку
			search = bracket;
			// Помечаем литерал IPv6 в скобках
			bracketed = true;
		}
		// Указатель на разделитель порта
		const char * separator = nullptr;
		/**
		 * Ищем последнее двоеточие начиная с вычисленной позиции
		 */
		for(const char * current = search; current < limit; ++current){
			// Если обнаружено двоеточие
			if(* current == ':')
				// Запоминаем позицию разделителя порта
				separator = current;
		}
		// Указатель на начало имени узла
		const char * hostBegin = begin;
		// Указатель на конец имени узла
		const char * hostEnd = ((separator == nullptr) ? limit : separator);
		// Если имя узла является литералом IPv6 в скобках
		if((hostEnd > hostBegin) && (* hostBegin == '[') && (*(hostEnd - 1) == ']')){
			// Смещаем начало имени узла за открывающую скобку
			hostBegin++;
			// Смещаем конец имени узла перед закрывающую скобку
			hostEnd--;
		}
		// Если имя узла пусто
		if(hostEnd <= hostBegin)
			// Адресат не разобран
			return false;
		// Сохраняем имя узла адресата
		host.assign(hostBegin, static_cast <size_t> (hostEnd - hostBegin));
		// Если двоеточия внутри имени узла не обрамлены скобками литерала IPv6
		if(!bracketed && (host.find(':') != string::npos))
			// Адресат не разобран
			return false;
		// Если разделитель порта обнаружен
		if(separator != nullptr){
			// Разобранное значение порта
			uint64_t value = 0;
			// Указатель на начало записи порта
			const char * portBegin = (separator + 1);
			// Длина записи порта
			const size_t portSize = static_cast <size_t> (limit - portBegin);
			// Если запись порта пуста
			if(portSize == 0)
				// Адресат не разобран
				return false;
			/**
			 * Разбираем порт как непустую последовательность цифр
			 */
			for(size_t i = 0; i < portSize; i++){
				// Если символ записи порта не является цифрой
				if((portBegin[i] < '0') || (portBegin[i] > '9'))
					// Адресат не разобран
					return false;
				// Накопляем значение порта
				value = ((value * 10) + static_cast <uint64_t> (portBegin[i] - '0'));
				// Если значение порта выходит за разрядность номера порта
				if(value > 65535)
					// Адресат не разобран
					return false;
			}
			// Если порт нулевой
			if(value == 0)
				// Адресат не разобран
				return false;
			// Устанавливаем разобранный порт
			port = static_cast <uint16_t> (value);
		// Если порт не указан, а метод требует его обязательного наличия
		} else if(connect)
			// Адресат не разобран
			return false;
		// Адресат разобран
		return true;
	}
	/**
	 * @brief Функция получения стандартного пояснения к коду состояния
	 *
	 * @param code код состояния HTTP-ответа
	 * @return     стандартное пояснение к коду состояния (пустое, если неизвестно)
	 *
	 */
	static __AWH_INLINE__ string_view __awh_reason__(const uint16_t code) noexcept {
		// Таблица стандартных пояснений к кодам состояния
		static constexpr pair <uint16_t, string_view> REASONS[] = {
			{100, "Continue"}, {101, "Switching Protocols"}, {200, "OK"}, {204, "No Content"},
			{301, "Moved Permanently"}, {302, "Found"}, {304, "Not Modified"},
			{400, "Bad Request"}, {403, "Forbidden"}, {404, "Not Found"}, {405, "Method Not Allowed"},
			{407, "Proxy Authentication Required"}, {408, "Request Timeout"}, {413, "Payload Too Large"},
			{431, "Request Header Fields Too Large"}, {500, "Internal Server Error"}, {501, "Not Implemented"},
			{502, "Bad Gateway"}, {503, "Service Unavailable"}, {504, "Gateway Timeout"},
			{505, "HTTP Version Not Supported"}
		};
		/**
		 * Перебираем таблицу стандартных пояснений
		 */
		for(const auto & item : REASONS){
			// Если код состояния совпадает с записью таблицы
			if(item.first == code)
				// Возвращаем пояснение к коду состояния
				return item.second;
		}
		// Пояснение к коду состояния не найдено
		return "";
	}
};

/**
 * @brief Конструктор структуры контекста разбора и сборки
 *
 */
awh::proto::http::proxy::Server::Context::Context() noexcept :
 upgrade(false), keepAlive(true), expectContinue(false),
 retries(0), code(0), port(0),
 mode(mode_t::TUNNEL), state(state_t::NONE),
 method(method_t::NONE), version(version_t::NONE),
 uri{""}, host{""}, body{""}, methodName{""} {}

/**
 * @brief Конструктор структуры разобранного запроса в очереди конвейера
 *
 */
awh::proto::http::proxy::Server::Parsed_Request::Parsed_Request() noexcept :
 upgrade(false), keepAlive(true), expectContinue(false),
 port(0), method(method_t::NONE), version(version_t::NONE),
 uri{""}, host{""}, body{""}, methodName{""} {}

/**
 * @brief Метод настройки парсеров и подписки на их события
 *
 */
void awh::proto::http::proxy::Server::setup() noexcept {
	// Устанавливаем протокол работы парсера запросов — соединение с прокси-сервером
	this->_rx.proto(proto_t::PROXY1);
	// Устанавливаем протокол работы парсера ответов — соединение с прокси-сервером
	this->_tx.proto(proto_t::PROXY1);
	// Объект лимитов безопасности парсера запросов
	parser_http_t::limits_t limits;
	// Устанавливаем лимит суммарного размера заголовков запроса клиента
	limits.maxHeadersTotal = HTTP_PROXY_SRV_RX_MAX_HEADERS;
	// Применяем лимиты безопасности к парсеру запросов
	this->_rx.limits(limits);
	// Устанавливаем ёмкость выходного буфера отправки ответов
	this->_tx.sendWaterMarks(HTTP_PROXY_SRV_TX_HIGH_WATER, parser_http_t::SEND_LOW_WATER);
	// Подписываемся на событие смены фазы разбора запроса клиента
	this->_rx.on(parser_http_t::phase_callback_t(std::bind(&server_t::requestPhase, this, _1, _2, _3)));
	// Подписываемся на событие обработки тела запроса клиента
	this->_rx.on(parser_http_t::data_callback_t(std::bind(&server_t::requestBody, this, _1, _2, _3, _4)));
	// Подписываемся на событие готовности провайдера запроса клиента
	this->_rx.on(parser_http_t::provider_callback_t(std::bind(&server_t::requestProvider, this, _1, _2, _3)));
	// Подписываемся на событие обработки заголовков запроса клиента
	this->_rx.on(parser_http_t::header_callback_t(std::bind(&server_t::requestHeader, this, _1, _2, _3, _4)));
	// Устанавливаем протокол работы парсера ответов целевого узла
	this->_originRx.proto(proto_t::PROXY1);
	// Применяем лимиты безопасности к парсеру ответов целевого узла
	this->_originRx.limits(limits);
	// Подписываемся на событие смены фазы разбора ответа целевого узла
	this->_originRx.on(parser_http_t::phase_callback_t(std::bind(&server_t::originPhase, this, _1, _2, _3)));
	// Подписываемся на событие обработки тела ответа целевого узла
	this->_originRx.on(parser_http_t::data_callback_t(std::bind(&server_t::originData, this, _1, _2, _3, _4)));
	// Подписываемся на событие готовности провайдера ответа целевого узла
	this->_originRx.on(parser_http_t::provider_callback_t(std::bind(&server_t::originProvider, this, _1, _2, _3)));
	// Подписываемся на событие обработки заголовков ответа целевого узла
	this->_originRx.on(parser_http_t::header_callback_t(std::bind(&server_t::originHeader, this, _1, _2, _3, _4)));
	// Устанавливаем протокол работы отправителя запросов целевому узлу
	this->_originTx.proto(proto_t::PROXY1);
	// Устанавливаем ёмкость выходного буфера отправки запросов целевому узлу
	this->_originTx.sendWaterMarks(HTTP_PROXY_SRV_TX_HIGH_WATER, parser_http_t::SEND_LOW_WATER);
}
/**
 * @brief Метод проверки и постановки разобранного запроса в очередь конвейера
 *
 * @param ctx объект контекста для установки параметров сообщения
 * @return    результат постановки запроса в очередь
 *
 */
bool awh::proto::http::proxy::Server::enqueue(ctx_t & ctx) noexcept {
	// Если метод запроса клиента не определён
	if((this->_method == method_t::NONE) && this->_methodName.empty()){
		// Устанавливаем код ошибки разбора запроса
		ctx.code = 400;
		// Устанавливаем состояние ошибки обмена
		ctx.state = state_t::BROKEN;
		// Запрос не поставлен в очередь
		return false;
	}
	// Если версия запроса не принадлежит семейству HTTP/1.x
	if((this->_version != version_t::HTTP1_0) && (this->_version != version_t::HTTP1_1)){
		// Устанавливаем код ошибки версии протокола
		ctx.code = 505;
		// Устанавливаем состояние ошибки обмена
		ctx.state = state_t::BROKEN;
		// Запрос не поставлен в очередь
		return false;
	}
	// Если очередь конвейера переполнена
	if(this->_queue.size() >= HTTP_PROXY_SRV_MAX_PIPELINE){
		// Устанавливаем код ошибки переполнения конвейера
		ctx.code = 503;
		// Устанавливаем состояние ошибки обмена
		ctx.state = state_t::BROKEN;
		// Запрос не поставлен в очередь
		return false;
	}
	// Объект разобранного запроса клиента
	parsed_request_t request;
	// Сохраняем цель запроса клиента
	request.uri = this->_uri;
	// Сохраняем тело запроса клиента
	request.body = this->_body;
	// Сохраняем метод запроса клиента
	request.method = this->_method;
	// Сохраняем заголовки запроса клиента
	request.headers = this->_fields;
	// Сохраняем версию запроса клиента
	request.version = this->_version;
	// Сохраняем флаг запроса переключения протокола
	request.upgrade = this->_upgrade;
	// Сохраняем трейлеры запроса клиента
	request.trailers = this->_trailers;
	// Сохраняем флаг сохранения соединения
	request.keepAlive = this->_keepAlive;
	// Сохраняем оригинальное написание метода запроса
	request.methodName = this->_methodName;
	// Сохраняем флаг ожидания 100 Continue
	request.expectContinue = this->_expectContinue;
	// Разбираем адресат запроса (authority-form для CONNECT, absolute-form для прочих методов)
	if(!::__awh_authority__(this->_uri, (this->_method == method_t::CONNECT), request.host, request.port)){
		// Устанавливаем код ошибки формы цели запроса
		ctx.code = 400;
		// Устанавливаем состояние ошибки обмена
		ctx.state = state_t::BROKEN;
		// Запрос не поставлен в очередь
		return false;
	}
	// Ставим запрос в очередь конвейера
	this->_queue.push_back(::move(request));
	// Запрос поставлен в очередь
	return true;
}
/**
 * @brief Метод выдачи головы очереди конвейера в контекст
 *
 * @param ctx объект контекста для установки параметров сообщения
 *
 */
void awh::proto::http::proxy::Server::surface(ctx_t & ctx) noexcept {
	// Если очередь конвейера пуста
	if(this->_queue.empty())
		// Выдавать нечего
		return;
	// Извлекаем запрос из головы очереди
	parsed_request_t request = ::move(this->_queue.front());
	// Удаляем запрос из головы очереди
	this->_queue.pop_front();
	// Сбрасываем код состояния ответа
	ctx.code = 0;
	// Сохраняем порт адресата
	ctx.port = request.port;
	// Сохраняем метод запроса клиента
	ctx.method = request.method;
	// Сохраняем флаг запроса переключения протокола
	ctx.upgrade = request.upgrade;
	// Сохраняем версию запроса клиента
	ctx.version = request.version;
	// Сохраняем флаг сохранения соединения
	ctx.keepAlive = request.keepAlive;
	// Сохраняем флаг ожидания 100 Continue
	ctx.expectContinue = request.expectContinue;
	// Устанавливаем состояние ожидания решения вызывающей стороны
	ctx.state = state_t::REQUEST;
	// Устанавливаем режим обслуживания по методу запроса
	ctx.mode = ((request.method == method_t::CONNECT) ? mode_t::TUNNEL : mode_t::FORWARD);
	// Сохраняем цель запроса клиента
	ctx.uri = ::move(request.uri);
	// Сохраняем имя узла адресата
	ctx.host = ::move(request.host);
	// Сохраняем тело запроса клиента
	ctx.body = ::move(request.body);
	// Сохраняем заголовки запроса клиента
	ctx.headers = ::move(request.headers);
	// Сохраняем трейлеры запроса клиента
	ctx.trailers = ::move(request.trailers);
	// Сохраняем оригинальное написание метода запроса
	ctx.methodName = ::move(request.methodName);
}
/**
 * @brief Метод сборки заголовков пересылаемого запроса
 *
 * @param ctx объект контекста с параметрами запроса клиента
 * @return    контейнер заголовков пересылаемого запроса
 *
 */
awh::proto::http::headers_t awh::proto::http::proxy::Server::requestHeaders(ctx_t & ctx) noexcept {
	// Цель запроса к целевому узлу в origin-form
	string target = ctx.uri;
	// Если цель запроса задана в absolute-form
	if((target.size() >= 7) && ::__awh_iequals__(string_view(target.data(), 7), "http://")){
		// Позиция первого символа пути в цели запроса
		const size_t end = target.find('/', 7);
		// Переписываем цель в origin-form (путь и запрос, либо корень)
		target = ((end == string::npos) ? string("/") : target.substr(end));
	}
	// Объект провайдера пересылаемого запроса
	auto provider = make_unique <request_t> (version_t::HTTP1_1, ctx.method, target);
	// Если метод запроса не распознан парсером
	if(ctx.method == method_t::UNKNOWN)
		// Устанавливаем оригинальное написание метода
		provider->methodName = ctx.methodName;
	// Контейнер заголовков пересылаемого запроса
	headers_t headers(::move(provider));
	// Токены заголовков, названных заголовком Connection запроса клиента
	vector <string_view> nominated;
	/**
	 * Собираем токены заголовка Connection запроса клиента
	 */
	for(const auto & field : ctx.headers){
		// Если заголовок является заголовком Connection
		if(::__awh_iequals__(field.first, "connection"))
			// Собираем токены значения заголовка
			::__awh_connection_tokens__(field.second, nominated);
	}
	// Флаг наличия заголовка Host в запросе клиента
	bool hasHost = false;
	// Значение заголовка Host запроса клиента
	string hostHeader = "";
	/**
	 * Копируем заголовки запроса клиента, исключая не пересылаемые
	 */
	for(const auto & field : ctx.headers){
		// Если запрос требует переключения протокола — заголовки Connection и Upgrade пересылаются дословно
		if(ctx.upgrade && (::__awh_iequals__(field.first, "connection") || ::__awh_iequals__(field.first, "upgrade"))){
			// Добавляем заголовок переключения протокола
			headers.emplace(field.first, field.second, headers_t::mode_t::APPEND);
			// Переходим к следующему заголовку
			continue;
		}
		// Если заголовок не пересылается через прокси
		if(::__awh_hop_by_hop__(field.first) || ::__awh_nominated__(field.first, nominated))
			// Переходим к следующему заголовку
			continue;
		// Если заголовок является учётными данными на прокси
		if(::__awh_iequals__(field.first, "proxy-authorization") || ::__awh_iequals__(field.first, "proxy-connection"))
			// Переходим к следующему заголовку
			continue;
		// Если заголовок объявляет ожидание 100 Continue (прокси обслужил его самостоятельно)
		if(::__awh_iequals__(field.first, "expect"))
			// Переходим к следующему заголовку
			continue;
		// Если заголовок является заголовком Host
		if(::__awh_iequals__(field.first, "host")){
			// Помечаем наличие заголовка Host
			hasHost = true;
			// Сохраняем значение заголовка Host
			hostHeader = field.second;
			// Переходим к следующему заголовку
			continue;
		}
		// Добавляем заголовок запроса клиента
		headers.emplace(field.first, field.second, headers_t::mode_t::APPEND);
	}
	// Если запрос клиента не содержит заголовка Host
	if(!hasHost){
		// Формируем authority адресата для заголовка Host
		hostHeader = ctx.host;
		// Если порт адресата отличен от порта HTTP по умолчанию
		if((ctx.port != 0) && (ctx.port != 80))
			// Добавляем порт к authority заголовка Host
			hostHeader += (":" + ::to_string(ctx.port));
	}
	// Добавляем заголовок Host по адресату запроса
	headers.emplace("Host", hostHeader);
	// Добавляем заголовок Via с отметкой о прохождении через прокси
	headers.emplace("Via", "1.1 awh");
	// Если запрос не требует переключения протокола — закрываем соединение с целевым узлом после ответа
	if(!ctx.upgrade)
		// Управляем соединением с целевым узлом: закрываем его после ответа
		headers.emplace("Connection", "close");
	// Возвращаем контейнер заголовков пересылаемого запроса
	return headers;
}
/**
 * @brief Метод обработки провайдера разобранного запроса клиента
 *
 * @param id       идентификатор потока
 * @param provider объект провайдера стартовой строки запроса
 * @param end      флаг завершения сообщения
 * @return         результат обработки
 *
 */
bool awh::proto::http::proxy::Server::requestProvider(const uint32_t, const provider_t * provider, const bool end) noexcept {
	// Если провайдер не установлен
	if(provider == nullptr)
		// Продолжаем разбор
		return true;
	// Устанавливаем признак потоковой передачи тела запроса
	this->_streamingRequest = (this->_streaming && this->_requestBody && !end);
	// Сбрасываем признаки ранней постановки потокового запроса
	this->_streamingHead = false;
	// Сбрасываем признак ранней постановки потокового запроса
	this->_streamingQueued = false;
	// Сбрасываем признак завершения потоковой передачи тела запроса
	this->_streamingRequestCompleted = false;
	// Получаем объект провайдера запроса клиента
	const request_t * request = awh_cast <const request_t *> (provider);
	// Сохраняем цель URI запроса клиента
	this->_uri = request->uri;
	// Сохраняем метод запроса клиента
	this->_method = request->method;
	// Сохраняем версию HTTP запроса клиента
	this->_version = request->version;
	// Сохраняем оригинальное написание метода запроса
	this->_methodName = request->methodName;
	// Продолжаем разбор
	return true;
}
/**
 * @brief Метод обработки фрагмента тела разобранного запроса клиента
 *
 * @param id     идентификатор потока
 * @param buffer буфер фрагмента тела
 * @param size   размер фрагмента тела
 * @param end    флаг завершения тела
 * @return       результат обработки
 *
 */
bool awh::proto::http::proxy::Server::requestBody(const uint32_t, const void * buffer, const size_t size, const bool end) noexcept {
	// Если потоковый режим включён и функция выдачи установлена — отдаём фрагмент сразу
	if(this->_streaming && this->_requestBody && ((buffer != nullptr) || end)){
		// Помечаем завершение потоковой передачи тела запроса
		if(end){
			// Устанавливаем признак завершения потоковой передачи тела запроса
			this->_streamingRequestCompleted = true;
		}
		// Возвращаем результат обработки фрагмента потребителем
		return this->_requestBody(buffer, size, end);
	}
	// Если фрагмент тела не пустой
	if((buffer != nullptr) && (size > 0))
		// Добавляем фрагмент тела к телу запроса клиента
		this->_body.append(static_cast <const char *> (buffer), size);
	// Продолжаем разбор
	return true;
}
/**
 * @brief Метод обработки фазы разбора запроса клиента
 *
 * @param phase фаза разбора части сообщения
 * @param part  часть сообщения (заголовки/тело/трейлеры)
 * @return      результат обработки
 *
 */
bool awh::proto::http::proxy::Server::requestPhase(const uint32_t, const parser_t::phase_t phase, const parser_t::part_t part) noexcept {
	// Если завершён блок заголовков запроса с ожиданием 100 Continue
	if((phase == parser_t::phase_t::END) && (part == parser_t::part_t::HEADERS) && this->_expectContinue)
		// Отмечаем необходимость выдачи промежуточного ответа 100 Continue
		this->_continuePending = true;
	// Если завершён блок заголовков потокового запроса — разрешаем раннюю постановку
	if(this->_streamingRequest && (phase == parser_t::phase_t::END) && (part == parser_t::part_t::HEADERS))
		// Помечаем готовность заголовков потокового запроса к ранней постановке
		this->_streamingHead = true;
	// Если завершено потоковое тело запроса без собственного признака завершения
	if(this->_streamingRequest && (phase == parser_t::phase_t::END) &&
	 ((part == parser_t::part_t::BODY) || (part == parser_t::part_t::NONE)) && !this->_streamingRequestCompleted){
		// Сообщаем потребителю о завершении тела запроса
		if(!this->_requestBody(nullptr, 0, true))
			// Прерываем разбор
			return false;
		// Помечаем завершение потокового тела запроса
		this->_streamingRequestCompleted = true;
	}
	// Продолжаем разбор
	return true;
}
/**
 * @brief Метод обработки заголовков разобранного запроса клиента
 *
 * @param id    идентификатор потока
 * @param name  имя заголовка
 * @param value значение заголовка
 * @param part  часть сообщения (заголовки/трейлеры)
 * @return      результат обработки
 *
 */
bool awh::proto::http::proxy::Server::requestHeader(const uint32_t, const string_view name, const string_view value, const parser_t::part_t part) noexcept {
	// Если получен трейлер запроса клиента
	if(part == parser_t::part_t::TRAILER)
		// Сохраняем трейлер запроса
		this->_trailers.emplace_back(string(name), string(value));
	// Если получен заголовок запроса клиента
	else if(part == parser_t::part_t::HEADERS){
		// Сохраняем заголовок запроса
		this->_fields.emplace_back(string(name), string(value));
		// Если заголовок объявляет ожидание промежуточного ответа 100 Continue
		if(::__awh_iequals__(name, "expect") && ::__awh_iequals__(value, "100-continue"))
			// Отмечаем ожидание продолжения передачи тела запроса
			this->_expectContinue = true;
	}
	// Продолжаем разбор
	return true;
}
/**
 * @brief Метод обработки провайдера разобранного ответа целевого узла
 *
 * @param provider объект провайдера стартовой строки ответа
 * @return         результат обработки
 *
 */
bool awh::proto::http::proxy::Server::originProvider(const uint32_t, const provider_t * provider, const bool end) noexcept {
	// Если провайдер не установлен
	if(provider == nullptr)
		// Продолжаем разбор
		return true;
	// Сбрасываем признак завершения потоковой передачи тела ответа
	this->_streamingResponseCompleted = false;
	// Устанавливаем признак потоковой передачи тела ответа
	this->_streamingResponse = (this->_streaming && this->_responseBody && !end);
	// Сохраняем код состояния ответа целевого узла
	this->_respCode = awh_cast <const response_t *> (provider)->code;
	// Продолжаем разбор
	return true;
}
/**
 * @brief Метод обработки фрагмента тела разобранного ответа целевого узла
 *
 * @param buffer буфер фрагмента тела
 * @param size   размер фрагмента тела
 * @return       результат обработки
 *
 */
bool awh::proto::http::proxy::Server::originData(const uint32_t, const void * buffer, const size_t size, const bool end) noexcept {
	// Если потоковый режим включён и функция выдачи установлена — отдаём фрагмент сразу
	if(this->_streaming && this->_responseBody && ((buffer != nullptr) || end)){
		// Помечаем завершение потоковой передачи тела ответа
		if(end)
			// Устанавливаем признак завершения потоковой передачи тела ответа
			this->_streamingResponseCompleted = end;
		// Возвращаем результат обработки фрагмента потребителем
		return this->_responseBody(buffer, size, end);
	}
	// Если фрагмент тела не пустой
	if((buffer != nullptr) && (size > 0))
		// Добавляем фрагмент тела к телу ответа целевого узла
		this->_respBody.append(static_cast <const char *> (buffer), size);
	// Продолжаем разбор
	return true;
}
/**
 * @brief Метод обработки фазы разбора ответа целевого узла
 *
 * @param id    идентификатор потока
 * @param phase фаза разбора части сообщения
 * @param part  часть сообщения (заголовки/тело/трейлеры)
 * @return      результат обработки
 *
 */
bool awh::proto::http::proxy::Server::originPhase(const uint32_t, const parser_t::phase_t phase, const parser_t::part_t part) noexcept {
	// Если завершено потоковое тело ответа без собственного признака завершения
	if(this->_streamingResponse && (phase == parser_t::phase_t::END) &&
	 ((part == parser_t::part_t::BODY) || (part == parser_t::part_t::NONE)) && !this->_streamingResponseCompleted){
		// Сообщаем потребителю о завершении тела ответа
		if(!this->_responseBody(nullptr, 0, true))
			// Прерываем разбор
			return false;
		// Помечаем завершение потокового тела ответа
		this->_streamingResponseCompleted = true;
	}
	// Продолжаем разбор
	return true;
}
/**
 * @brief Метод обработки заголовков разобранного ответа целевого узла
 *
 * @param name  имя заголовка
 * @param value значение заголовка
 * @param part  часть сообщения (заголовки/трейлеры)
 * @return      результат обработки
 *
 */
bool awh::proto::http::proxy::Server::originHeader(const uint32_t, const string_view name, const string_view value, const parser_t::part_t part) noexcept {
	// Если получен трейлер ответа целевого узла
	if(part == parser_t::part_t::TRAILER)
		// Сохраняем трейлер ответа целевого узла
		this->_respTrailers.emplace_back(string(name), string(value));
	// Если получен заголовок ответа целевого узла
	else if(part == parser_t::part_t::HEADERS)
		// Сохраняем заголовок ответа целевого узла
		this->_respFields.emplace_back(string(name), string(value));
	// Продолжаем разбор
	return true;
}
/**
 * @brief Метод уведомления о завершении потока данных от клиента
 *
 * @param ctx объект контекста для установки параметров сообщения
 *
 */
void awh::proto::http::proxy::Server::eof(ctx_t & ctx) noexcept {
	// Уведомляем парсер запросов о закрытии соединения клиентом
	this->_rx.eof();
	// Если туннель установлен — завершение потока принадлежит прикладному обмену
	if(ctx.state == state_t::COMPLETED)
		// Состояние обмена не меняем
		return;
	// Если запрос клиента не был разобран полностью
	if(this->_rx.status() != parser_t::status_t::COMPLETE){
		// Устанавливаем код ошибки обрыва запроса
		ctx.code = 400;
		// Устанавливаем состояние ошибки обмена
		ctx.state = state_t::BROKEN;
	}
}
/**
 * @brief Метод полной очистки для нового соединения
 *
 * @param ctx объект контекста для сброса параметров сообщения
 *
 */
void awh::proto::http::proxy::Server::clear(ctx_t & ctx) noexcept {
	// Очищаем парсер запросов полностью
	this->_rx.clear();
	// Очищаем парсер ответов полностью
	this->_tx.clear();
	// Очищаем очередь конвейера разобранных запросов
	this->_queue.clear();
	// Очищаем парсер ответов целевого узла полностью
	this->_originRx.clear();
	// Очищаем отправитель запросов целевому узлу полностью
	this->_originTx.clear();
	// Восстанавливаем настройки парсеров и подписки на их события
	this->setup();
	// Сбрасываем временное состояние схемы авторизации
	this->_auth.reset();
	// Сбрасываем состояние обмена и накопленные параметры
	this->reset(ctx);
	// Сбрасываем счётчик выданных вызовов авторизации
	ctx.retries = 0;
}
/**
 * @brief Метод подготовки к следующему обмену в том же соединении
 *
 * @param ctx объект контекста для сброса параметров сообщения
 *
 */
void awh::proto::http::proxy::Server::reset(ctx_t & ctx) noexcept {
	// Сбрасываем код состояния ответа
	ctx.code = 0;
	// Сбрасываем порт адресата в контексте
	ctx.port = 0;
	// Устанавливаем флаг сохранения соединения по умолчанию
	ctx.keepAlive = true;
	// Сбрасываем флаг ожидания 100 Continue
	ctx.expectContinue = false;
	// Устанавливаем неопределённое состояние обмена
	ctx.state = state_t::NONE;
	// Сбрасываем метод запроса в контексте
	ctx.method = method_t::NONE;
	// Сбрасываем версию HTTP запроса в контексте
	ctx.version = version_t::NONE;
	// Очищаем цель запроса в контексте
	ctx.uri.clear();
	// Очищаем тело запроса в контексте
	ctx.body.clear();
	// Очищаем имя узла адресата в контексте
	ctx.host.clear();
	// Очищаем заголовки запроса в контексте
	ctx.headers.clear();
	// Очищаем трейлеры запроса в контексте
	ctx.trailers.clear();
	// Очищаем оригинальное написание метода в контексте
	ctx.methodName.clear();
	// Сбрасываем порт адресата
	this->_port = 0;
	// Сбрасываем код состояния ответа целевого узла
	this->_respCode = 0;
	// Сбрасываем активный контекст разбора
	this->_ctx = nullptr;
	// Сбрасываем флаг запроса переключения протокола
	this->_upgrade = false;
	// Устанавливаем флаг сохранения соединения по умолчанию
	this->_keepAlive = true;
	// Сбрасываем флаг ожидания 100 Continue
	this->_expectContinue = false;
	// Сбрасываем флаг необходимости выдачи промежуточного ответа 100 Continue
	this->_continuePending = false;
	// Сбрасываем признак потоковой передачи тела запроса
	this->_streamingRequest = false;
	// Сбрасываем признак потоковой передачи тела ответа
	this->_streamingResponse = false;
	// Сбрасываем признак завершения потоковой передачи тела запроса
	this->_streamingRequestCompleted = false;
	// Сбрасываем признак завершения потоковой передачи тела ответа
	this->_streamingResponseCompleted = false;
	// Сбрасываем метод запроса
	this->_method = method_t::NONE;
	// Сбрасываем версию HTTP запроса
	this->_version = version_t::NONE;
	// Сбрасываем состояние разбора запросов клиента
	this->_rx.reset();
	// Сбрасываем состояние разбора ответов целевого узла
	this->_originRx.reset();
	// Сбрасываем состояние отправителя запросов целевому узлу
	this->_originTx.reset();
	// Очищаем цель URI текущего запроса
	this->_uri.clear();
	// Очищаем накопленное тело запроса
	this->_body.clear();
	// Очищаем имя узла адресата
	this->_host.clear();
	// Очищаем накопленные заголовки запроса
	this->_fields.clear();
	// Очищаем накопленное тело ответа целевого узла
	this->_respBody.clear();
	// Очищаем накопленные трейлеры запроса
	this->_trailers.clear();
	// Очищаем оригинальное написание метода запроса
	this->_methodName.clear();
	// Очищаем накопленные заголовки ответа целевого узла
	this->_respFields.clear();
	// Очищаем накопленные трейлеры ответа целевого узла
	this->_respTrailers.clear();
}
/**
 * @brief Метод получения названия текущей ошибки разбора
 *
 * @return название текущей ошибки разбора запроса клиента
 *
 */
string_view awh::proto::http::proxy::Server::error() const noexcept {
	// Возвращаем название текущей ошибки разбора запроса клиента
	return this->_rx.errorName();
}
/**
 * @brief Метод освобождения отправленных байтов ответа
 *
 * @param size число отправленных байтов
 *
 */
void awh::proto::http::proxy::Server::consume(const size_t size) noexcept {
	// Освобождаем отправленные байты ответа отправителя
	this->_tx.consumePending(size);
}
/**
 * @brief Метод установки лимитов безопасности парсеров модуля
 *
 */
void awh::proto::http::proxy::Server::limits(const parser_http_t::limits_t & limits) noexcept {
	// Применяем лимиты безопасности к парсеру запросов клиента
	this->_rx.limits(limits);
	// Применяем лимиты безопасности к парсеру ответов целевого узла
	this->_originRx.limits(limits);
}
/**
 * @brief Метод установки области авторизации (realm)
 *
 * @param realm область авторизации для вызова клиенту
 *
 */
void awh::proto::http::proxy::Server::realm(const string & realm) noexcept {
	// Устанавливаем область авторизации в объект авторизации
	this->_auth.realm(realm);
}
/**
 * @brief Метод установки режима строгости проверки учётных данных
 *
 * @param mode режим строгости (SIMPLE/STRICT)
 *
 */
void awh::proto::http::proxy::Server::mode(const auth_t::mode_t mode) noexcept {
	// Устанавливаем режим строгости в объект авторизации
	this->_auth.mode(mode);
}
/**
 * @brief Метод установки схемы авторизации вызова
 *
 * @param type схема авторизации (Basic/Digest/Bearer)
 * @param hash алгоритм хэш-суммы для схемы Digest
 *
 */
void awh::proto::http::proxy::Server::scheme(const auth_t::type_t type, const auth_t::hash_t hash) noexcept {
	// Устанавливаем схему авторизации в объект авторизации
	this->_auth.type(type, hash);
}
/**
 * @brief Метод установки функции обратного вызова проверки токена доступа
 *
 * @param callback функция обратного вызова проверки токена доступа (схема Bearer)
 *
 */
void awh::proto::http::proxy::Server::callbackCheckToken(function <bool (const string &)> callback) noexcept {
	// Устанавливаем функцию обратного вызова проверки токена доступа
	this->_auth.callbackCheckToken(::move(callback));
}
/**
 * @brief Метод установки функции обратного вызова извлечения ключа по идентификатору
 *
 * @param callback функция обратного вызова извлечения ключа по идентификатору (схема HMAC)
 *
 */
void awh::proto::http::proxy::Server::callbackExtractKey(function <string (const string &)> callback) noexcept {
	// Устанавливаем функцию обратного вызова извлечения ключа по идентификатору
	this->_auth.callbackExtractKey(::move(callback));
}
/**
 * @brief Метод установки функции обратного вызова извлечения пароля по логину
 *
 * @param callback функция обратного вызова извлечения пароля по логину (схема Digest)
 *
 */
void awh::proto::http::proxy::Server::callbackExtractPass(function <string (const string &)> callback) noexcept {
	// Устанавливаем функцию обратного вызова извлечения пароля по логину
	this->_auth.callbackExtractPass(::move(callback));
}
/**
 * @brief Метод установки функции обратного вызова проверки пары логин/пароль
 *
 * @param callback функция обратного вызова проверки пары логин/пароль (схема Basic)
 *
 */
void awh::proto::http::proxy::Server::callbackCheckUser(function <bool (const string &, const string &)> callback) noexcept {
	// Устанавливаем функцию обратного вызова проверки пары логин/пароль
	this->_auth.callbackCheckUser(::move(callback));
}
/**
 * @brief Метод сборки ответа 407 с вызовом авторизации
 *
 * @param ctx объект контекста для установки параметров сообщения
 * @return    результат сборки ответа
 *
 */
bool awh::proto::http::proxy::Server::challenge(ctx_t & ctx) noexcept {
	// Контейнер заголовков вызова авторизации настроенной схемы
	fields_t authenticate;
	// Формируем заголовки вызова авторизации
	this->_auth.headers(authenticate);
	// Контейнер заголовков ответа 407
	headers_t headers(make_unique <response_t> (version_t::HTTP1_1, 407, "Proxy Authentication Required"));
	/**
	 * Добавляем заголовки вызова авторизации в ответ
	 */
	for(const auto & header : authenticate)
		// Добавляем заголовок вызова авторизации
		headers.emplace(header.first, header.second, headers_t::mode_t::APPEND);
	// Тело ответа 407
	const string body = "407 Proxy Authentication Required";
	// Добавляем обязательный заголовок даты ответа
	headers.emplace("Date", ::__awh_http_date__());
	// Объявляем тип тела ответа
	headers.emplace("Content-Type", "text/plain");
	// Объявляем размер тела ответа
	headers.emplace("Content-Length", ::to_string(body.size()));
	// Сохраняем соединение для повторного запроса с учётными данными
	headers.emplace("Connection", "keep-alive");
	// Устанавливаем метод запроса для кадрирования тела ответа
	this->_tx.method(ctx.method);
	// Готовим отправитель к сборке ответа
	this->_tx.resetSender();
	// Отправляем блок заголовков ответа
	this->_tx.sendHeaders(headers, false);
	// Отправляем тело ответа, завершая сообщение
	if(this->_tx.sendData(body.data(), body.size(), true) != body.size())
		// Ответ не собран
		return false;
	// Если исходящий буфер пуст
	if(this->_tx.pending().empty())
		// Ответ не собран
		return false;
	// Устанавливаем код состояния ответа
	ctx.code = 407;
	// Увеличиваем счётчик выданных вызовов авторизации
	ctx.retries++;
	// Устанавливаем состояние ожидания повторного запроса с учётными данными
	ctx.state = state_t::AUTH;
	// Ответ собран
	return true;
}
/**
 * @brief Метод проверки учётных данных запроса клиента
 *
 * @param ctx объект контекста с заголовками запроса клиента
 * @return    результат проверки учётных данных
 *
 */
bool awh::proto::http::proxy::Server::authorize(ctx_t & ctx) noexcept {
	// Если схема авторизации не установлена
	if(this->_auth.type() == auth_t::type_t::NONE)
		// Учётные данные не проверены
		return false;
	// Значение заголовка учётных данных клиента
	string_view credentials = "";
	/**
	 * Ищем заголовок Proxy-Authorization в запросе клиента
	 */
	for(const auto & header : ctx.headers){
		// Если заголовок является заголовком учётных данных на прокси
		if(::__awh_iequals__(header.first, "proxy-authorization")){
			// Сохраняем значение заголовка учётных данных
			credentials = header.second;
			// Завершаем поиск
			break;
		}
	}
	// Если заголовок учётных данных отсутствует
	if(credentials.empty())
		// Учётные данные не проверены
		return false;
	// Если схема учётных данных не совпадает с настроенной
	if(!::__awh_iequals__(::__awh_scheme__(credentials), ::__awh_scheme_name__(this->_auth.type())))
		// Учётные данные не проверены
		return false;
	// Разбираем учётные данные клиента настроенной схемой
	if(!this->_auth.parse(credentials))
		// Учётные данные не проверены
		return false;
	// Объект провайдера запроса для получения имени метода
	request_t method(ctx.method);
	// Устанавливаем оригинальное написание метода
	method.methodName = ctx.methodName;
	// Устанавливаем метод запроса для расчёта ответа Digest
	this->_auth.method(string(methodName(&method)));
	// Устанавливаем цель запроса для расчёта ответа Digest
	this->_auth.uri(ctx.uri);
	// Проверяем учётные данные клиента
	return this->_auth.check();
}
/**
 * @brief Метод сборки успешного ответа на запрос CONNECT
 *
 * @param ctx объект контекста для установки параметров сообщения
 * @return    результат сборки ответа
 *
 */
bool awh::proto::http::proxy::Server::established(ctx_t & ctx) noexcept {
	// Контейнер заголовков успешного ответа на CONNECT
	headers_t headers(make_unique <response_t> (version_t::HTTP1_1, 200, "Connection established"));
	// Добавляем обязательный заголовок даты ответа
	headers.emplace("Date", ::__awh_http_date__());
	// Устанавливаем метод запроса: ответ на CONNECT открывает туннель и тела не имеет
	this->_tx.method(method_t::CONNECT);
	// Готовим отправитель к сборке ответа
	this->_tx.resetSender();
	// Отправляем блок заголовков ответа (тела нет)
	this->_tx.sendHeaders(headers, true);
	// Если исходящий буфер пуст
	if(this->_tx.pending().empty())
		// Ответ не собран
		return false;
	// Устанавливаем код состояния ответа
	ctx.code = 200;
	// Устанавливаем состояние установленного туннеля
	ctx.state = state_t::COMPLETED;
	// Ответ собран
	return true;
}
/**
 * @brief Метод уведомления о завершении потока данных от целевого узла
 *
 * @param ctx объект контекста для установки параметров ответа
 *
 */
void awh::proto::http::proxy::Server::eofResponse(ctx_t & ctx) noexcept {
	// Уведомляем парсер ответов о закрытии соединения целевым узлом
	this->_originRx.eof();
	// Если ответ кадрируемый закрытием соединения дочитан полностью
	if(this->_originRx.status() == parser_t::status_t::COMPLETE){
		// Переносим код состояния ответа в контекст
		ctx.code = this->_respCode;
		// Устанавливаем состояние завершённого обмена с целевым узлом
		ctx.state = state_t::COMPLETED;
		// Переносим тело ответа в контекст
		ctx.body = ::move(this->_respBody);
		// Переносим заголовки ответа в контекст
		ctx.headers = ::move(this->_respFields);
		// Переносим трейлеры ответа в контекст
		ctx.trailers = ::move(this->_respTrailers);
	// Если ответ оборван закрытием соединения — обмен с целевым узлом сломан
	} else if(this->_originRx.status() == parser_t::status_t::ERROR)
		// Устанавливаем состояние ошибки обмена
		ctx.state = state_t::BROKEN;
}
/**
 * @brief Метод сборки ответа 101 Switching Protocols
 *
 * @param ctx объект контекста с параметрами ответа целевого узла
 * @return    результат сборки ответа
 *
 */
bool awh::proto::http::proxy::Server::switchProtocol(ctx_t & ctx) noexcept {
	// Флаг наличия заголовка даты в ответе узла
	bool hasDate = false;
	// Контейнер заголовков ответа переключения протокола
	headers_t fields(make_unique <response_t> (version_t::HTTP1_1, 101, string(::__awh_reason__(101))));
	/**
	 * Копируем заголовки ответа узла, сохраняя заголовки переключения протокола
	 */
	for(const auto & field : ctx.headers){
		// Если заголовок кадрирует тело — ответ 101 тела не несёт
		if(::__awh_iequals__(field.first, "content-length") || ::__awh_iequals__(field.first, "transfer-encoding"))
			// Переходим к следующему заголовку
			continue;
		// Если заголовок является заголовком даты
		if(::__awh_iequals__(field.first, "date"))
			// Помечаем наличие заголовка даты
			hasDate = true;
		// Добавляем заголовок ответа узла (Connection и Upgrade сохраняются)
		fields.emplace(field.first, field.second, headers_t::mode_t::APPEND);
	}
	// Если ответ узла не содержит заголовка даты
	if(!hasDate)
		// Добавляем обязательный заголовок даты ответа
		fields.emplace("Date", ::__awh_http_date__());
	// Устанавливаем метод запроса для кадрирования ответа
	this->_tx.method(ctx.method);
	// Готовим отправитель к сборке ответа
	this->_tx.resetSender();
	// Отправляем блок заголовков ответа переключения протокола без тела
	this->_tx.sendHeaders(fields, true);
	// Если исходящий буфер пуст
	if(this->_tx.pending().empty())
		// Ответ не собран
		return false;
	// Устанавливаем код состояния ответа переключения протокола
	ctx.code = 101;
	// Устанавливаем состояние установленного туннеля
	ctx.state = state_t::COMPLETED;
	// Ответ собран
	return true;
}
/**
 * @brief Метод сборки заголовков пересылаемого запроса
 *
 * @param ctx  объект контекста с параметрами запроса клиента
 * @param wire ссылка на строку для приёма собранных байтов заголовков
 * @return     результат сборки заголовков
 *
 */
bool awh::proto::http::proxy::Server::forwardHead(ctx_t & ctx, string & wire) noexcept {
	// Потоковая передача тела запроса должна быть активна
	if(!this->_streamingRequest)
		// Возвращаем отрицательный результат
		return false;
	// Признак chunked-кадрирования тела запроса клиента
	bool chunked = false;
	// Признак объявленной длины тела запроса клиента
	bool lengthSeen = false;
	// Объявленная длина тела запроса клиента
	string lengthValue = "";
	/**
	 * Ищем объявление кадрирования тела в заголовках клиента
	 */
	for(const auto & field : ctx.headers){
		// Если заголовок объявляет chunked-кадрирование
		if(::__awh_iequals__(field.first, "transfer-encoding") && (field.second.find("chunked") != string::npos))
			// Помечаем chunked-кадрирование тела
			chunked = true;
		// Если заголовок объявляет длину тела
		else if(::__awh_iequals__(field.first, "content-length")) {
			// Помечаем наличие объявленной длины тела
			lengthSeen = true;
			// Запоминаем объявленную длину тела
			lengthValue = field.second;
		}
	}
	// Собираем заголовки пересылаемого запроса
	headers_t headers = this->requestHeaders(ctx);
	// Переносим chunked-кадрирование в запрос к целевому узлу
	if(chunked)
		// Объявляем chunked-кадрирование пересылаемого тела
		headers.emplace("Transfer-Encoding", "chunked");
	// Иначе переносим объявленную длину тела в запрос к целевому узлу
	else if(lengthSeen)
		// Объявляем длину пересылаемого тела
		headers.emplace("Content-Length", lengthValue);
	// Устанавливаем метод запроса для кадрирования тела
	this->_originTx.method(ctx.method);
	// Готовим отправитель к сборке заголовков
	this->_originTx.resetSender();
	// Отправляем блок заголовков без завершения сообщения
	this->_originTx.sendHeaders(headers, false);
	// Извлекаем готовые октеты заголовков
	const auto & pending = this->_originTx.pending();
	/**
	 * Если октеты заголовков сформированы
	 */
	if(!pending.empty()){
		// Сохраняем сформированные октеты заголовков
		wire.assign(pending.data(), pending.size());
		// Освобождаем исходящий буфер отправителя
		this->_originTx.consumePending(wire.size());
	}
	// Возвращаем результат сборки заголовков
	return !wire.empty();
}
/**
 * @brief Метод сборки пересылаемого запроса к целевому узлу в origin-form
 *
 * @param ctx  объект контекста с параметрами запроса клиента
 * @param wire ссылка на строку для приёма собранных байтов запроса
 * @return     результат сборки запроса
 *
 */
bool awh::proto::http::proxy::Server::forwardRequest(ctx_t & ctx, string & wire) noexcept {
	// Собираем заголовки пересылаемого запроса
	headers_t headers = this->requestHeaders(ctx);
	// Устанавливаем метод запроса для кадрирования тела
	this->_originTx.method(ctx.method);
	// Готовим отправитель к сборке запроса
	this->_originTx.resetSender();
	// Если тело запроса клиента отсутствует
	if(ctx.body.empty())
		// Отправляем блок заголовков пересылаемого запроса (тела нет)
		this->_originTx.sendHeaders(headers, true);
	// Если у запроса клиента есть трейлеры
	else if(!ctx.trailers.empty()) {
		// Отправляем блок заголовков пересылаемого запроса (тело кадрируется chunked)
		this->_originTx.sendHeaders(headers, false);
		// Отправляем тело запроса без завершения сообщения
		if(this->_originTx.sendData(ctx.body.data(), ctx.body.size(), false) != ctx.body.size())
			// Запрос не собран
			return false;
		// Контейнер трейлеров пересылаемого запроса
		headers_t trailers;
		/**
		 * Копируем трейлеры запроса клиента
		 */
		for(const auto & field : ctx.trailers)
			// Добавляем трейлер запроса клиента
			trailers.emplace(field.first, field.second, headers_t::mode_t::APPEND);
		// Отправляем блок трейлеров, завершающий тело сообщения
		this->_originTx.sendHeaders(trailers, true);
	// Если тело запроса клиента присутствует без трейлеров
	} else {
		// Объявляем размер тела пересылаемого запроса
		headers.emplace("Content-Length", ::to_string(ctx.body.size()));
		// Отправляем блок заголовков пересылаемого запроса
		this->_originTx.sendHeaders(headers, false);
		// Отправляем тело запроса, завершая сообщение
		if(this->_originTx.sendData(ctx.body.data(), ctx.body.size(), true) != ctx.body.size())
			// Запрос не собран
			return false;
	}
	// Если исходящий буфер пуст
	if(this->_originTx.pending().empty())
		// Запрос не собран
		return false;
	// Сохраняем сформированные байты запроса
	wire.assign(this->_originTx.pending().data(), this->_originTx.pending().size());
	// Освобождаем исходящий буфер отправителя
	this->_originTx.consumePending(wire.size());
	// Запрос собран
	return true;
}
/**
 * @brief Метод сборки завершения пересылаемого запроса
 *
 * @param trailers трейлеры запроса клиента
 * @param wire     ссылка на строку для приёма собранных октетов
 * @return         результат сборки завершения
 *
 */
bool awh::proto::http::proxy::Server::forwardTail(const fields_t & trailers, string & wire) noexcept {
	// Потоковая передача тела запроса должна быть активна
	if(!this->_streamingRequest)
		// Возвращаем отрицательный результат
		return false;
	// Если у запроса клиента есть трейлеры — выдаём завершающий блок трейлеров
	if(!trailers.empty()){
		// Контейнер трейлеров пересылаемого запроса
		headers_t fields;
		/**
		 * Копируем трейлеры запроса клиента
		 */
		for(const auto & field : trailers)
			// Добавляем трейлер запроса клиента
			fields.emplace(field.first, field.second, headers_t::mode_t::APPEND);
		// Отправляем блок трейлеров, завершающий тело сообщения
		this->_originTx.sendHeaders(fields, true);
	// Иначе закрываем тело запроса без трейлеров
	} else
		// Завершаем тело запроса
		this->_originTx.sendData(nullptr, 0, true);
	// Извлекаем готовые октеты завершения
	const auto & pending = this->_originTx.pending();
	/**
	 * Если октеты завершения сформированы
	 */
	if(!pending.empty()){
		// Сохраняем сформированные октеты завершения
		wire.assign(pending.data(), pending.size());
		// Освобождаем исходящий буфер отправителя
		this->_originTx.consumePending(wire.size());
	}
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод сборки фрагмента тела пересылаемого запроса
 *
 * @param buffer буфер фрагмента тела
 * @param size   размер фрагмента тела
 * @param wire   ссылка на строку для приёма собранных октетов
 * @return       результат сборки фрагмента
 *
 */
bool awh::proto::http::proxy::Server::forwardChunk(const void * buffer, const size_t size, string & wire) noexcept {
	// Потоковая передача тела запроса должна быть активна
	if(!this->_streamingRequest)
		// Возвращаем отрицательный результат
		return false;
	// Пустой указатель при непустом размере недопустим
	if((buffer == nullptr) && (size > 0))
		// Возвращаем отрицательный результат
		return false;
	/**
	 * Если фрагмент тела не пустой — передаём его отправителю без завершения сообщения
	 */
	if(size > 0){
		// Смещение переданной части фрагмента
		size_t offset = 0;
		/**
		 * Передаём фрагмент до полного приёма отправителем
		 */
		while(offset < size){
			// Число принятых отправителем октетов
			const size_t sent = this->_originTx.sendData((static_cast <const uint8_t *> (buffer) + offset), (size - offset), false);
			// Если отправитель не принял данных — прекращаем передачу
			if(sent == 0)
				// Возвращаем отрицательный результат
				return false;
			// Продвигаем смещение переданной части
			offset += sent;
			// Извлекаем готовые октеты очередной части
			const auto & pending = this->_originTx.pending();
			/**
			 * Если октеты части сформированы — дописываем их в результат
			 */
			if(!pending.empty()){
				// Дописываем сформированные октеты части
				wire.append(pending.data(), pending.size());
				// Освобождаем исходящий буфер отправителя
				this->_originTx.consumePending(pending.size());
			}
		}
	}
	// Извлекаем готовые октеты фрагмента
	const auto & pending = this->_originTx.pending();
	/**
	 * Если октеты фрагмента сформированы
	 */
	if(!pending.empty()){
		// Сохраняем сформированные октеты фрагмента
		wire.assign(pending.data(), pending.size());
		// Освобождаем исходящий буфер отправителя
		this->_originTx.consumePending(wire.size());
	}
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод завершения потокового обмена ответа
 *
 * @param ctx объект контекста обмена
 * @return    результат завершения обмена
 *
 */
bool awh::proto::http::proxy::Server::streamComplete(ctx_t & ctx) noexcept {
	// Устанавливаем код состояния пересылаемого ответа
	ctx.code = this->_respCode;
	// Если обмен с целевым узлом сломан — состояние обмена не меняем
	if(ctx.state == state_t::BROKEN)
		// Обмен завершён
		return true;
	// Если соединение сохраняется
	if(ctx.keepAlive){
		// Устанавливаем состояние ожидания нового запроса
		ctx.state = state_t::NONE;
		// Если очередь конвейера не пуста — выдаём следующий запрос
		if(!this->_queue.empty())
			// Выдаём голову очереди конвейера в контекст
			this->surface(ctx);
	// Соединение подлежит закрытию
	} else ctx.state = state_t::BROKEN;
	// Обмен завершён
	return true;
}
/**
 * @brief Метод сборки промежуточного ответа 100 Continue
 *
 * @param ctx объект контекста для установки параметров сообщения
 * @return    результат сборки ответа
 *
 */
bool awh::proto::http::proxy::Server::continueResponse(ctx_t & ctx) noexcept {
	// Контейнер заголовков промежуточного ответа
	headers_t fields(make_unique <response_t> (version_t::HTTP1_1, 100, string(::__awh_reason__(100))));
	// Устанавливаем метод запроса для кадрирования ответа
	this->_tx.method(ctx.method);
	// Готовим отправитель к сборке ответа
	this->_tx.resetSender();
	// Отправляем блок заголовков промежуточного ответа без тела
	this->_tx.sendHeaders(fields, true);
	// Если исходящий буфер пуст
	if(this->_tx.pending().empty())
		// Ответ не собран
		return false;
	// Ответ собран
	return true;
}
/**
 * @brief Метод сборки заголовков пересылаемого ответа
 *
 * @param ctx  объект контекста обмена
 * @param wire ссылка на строку для приёма собранных байтов заголовков
 * @return     результат сборки заголовков ответа
 *
 */
bool awh::proto::http::proxy::Server::responseHead(ctx_t & ctx, string & wire) noexcept {
	// Потоковая передача тела ответа должна быть активна
	if(!this->_streamingResponse)
		// Возвращаем отрицательный результат
		return false;
	// Токены заголовков, названных заголовком Connection ответа узла
	vector <string_view> nominated;
	// Контейнер заголовков пересылаемого ответа
	headers_t fields(make_unique <response_t> (version_t::HTTP1_1, this->_respCode, string(::__awh_reason__(this->_respCode))));
	/**
	 * Собираем токены заголовка Connection ответа целевого узла
	 */
	for(const auto & field : this->_respFields){
		// Если заголовок является заголовком Connection
		if(::__awh_iequals__(field.first, "connection"))
			// Собираем токены значения заголовка
			::__awh_connection_tokens__(field.second, nominated);
	}
	// Флаг наличия заголовка даты в ответе узла
	bool hasDate = false;
	// Признак объявленной длины тела ответа узла
	bool lengthSeen = false;
	// Объявленная длина тела ответа узла
	string lengthValue = "";
	/**
	 * Копируем заголовки ответа узла, исключая не пересылаемые
	 */
	for(const auto & field : this->_respFields){
		/**
		 * Если заголовок объявляет длину тела ответа узла
		 */
		if(::__awh_iequals__(field.first, "content-length")){
			// Помечаем наличие объявленной длины тела
			lengthSeen = true;
			// Запоминаем объявленную длину тела
			lengthValue = field.second;
		}
		// Если заголовок не пересылается через прокси
		if(::__awh_hop_by_hop__(field.first) || ::__awh_nominated__(field.first, nominated))
			// Переходим к следующему заголовку
			continue;
		// Если заголовок является заголовком даты
		if(::__awh_iequals__(field.first, "date"))
			// Помечаем наличие заголовка даты
			hasDate = true;
		// Добавляем заголовок ответа узла
		fields.emplace(field.first, field.second, headers_t::mode_t::APPEND);
	}
	// Если ответ узла не содержит заголовка даты
	if(!hasDate)
		// Добавляем обязательный заголовок даты ответа
		fields.emplace("Date", ::__awh_http_date__());
	// Если клиент работает по HTTP/1.0 — тело ограничивается закрытием соединения
	if(ctx.version == version_t::HTTP1_0)
		// Закрываем соединение после потокового тела ответа
		fields.emplace("Connection", "close");
	// Если длина тела ответа известна — объявляем её для потоковой выдачи
	else if(lengthSeen)
		// Объявляем длину потокового тела ответа
		fields.emplace("Content-Length", lengthValue);
	// Иначе объявляем chunked-кадрирование потокового тела ответа
	else
		// Объявляем chunked-кадрирование потокового тела ответа
		fields.emplace("Transfer-Encoding", "chunked");
	// Устанавливаем метод запроса для кадрирования тела ответа
	this->_tx.method(ctx.method);
	// Готовим отправитель к сборке заголовков ответа
	this->_tx.resetSender();
	// Отправляем блок заголовков без завершения сообщения
	this->_tx.sendHeaders(fields, false);
	// Извлекаем готовые октеты заголовков
	const auto & pending = this->_tx.pending();
	/**
	 * Если октеты заголовков сформированы
	 */
	if(!pending.empty()){
		// Сохраняем сформированные октеты заголовков
		wire.assign(pending.data(), pending.size());
		// Освобождаем исходящий буфер отправителя
		this->_tx.consumePending(wire.size());
	}
	// Возвращаем результат сборки заголовков ответа
	return !wire.empty();
}
/**
 * @brief Метод сборки завершения пересылаемого ответа
 *
 * @param trailers трейлеры ответа целевого узла
 * @param wire     ссылка на строку для приёма собранных октетов
 * @return         результат сборки завершения
 *
 */
bool awh::proto::http::proxy::Server::responseTail(const fields_t & trailers, string & wire) noexcept {
	// Потоковая передача тела ответа должна быть активна
	if(!this->_streamingResponse)
		// Возвращаем отрицательный результат
		return false;
	// Если у ответа узла есть трейлеры — выдаём завершающий блок трейлеров
	if(!trailers.empty()){
		// Контейнер трейлеров пересылаемого ответа
		headers_t fields;
		/**
		 * Копируем трейлеры ответа целевого узла
		 */
		for(const auto & field : trailers)
			// Добавляем трейлер ответа целевого узла
			fields.emplace(field.first, field.second, headers_t::mode_t::APPEND);
		// Отправляем блок трейлеров, завершающий тело сообщения
		this->_tx.sendHeaders(fields, true);
	// Иначе закрываем тело ответа без трейлеров
	} else
		// Завершаем тело ответа
		this->_tx.sendData(nullptr, 0, true);
	// Извлекаем готовые октеты завершения
	const auto & pending = this->_tx.pending();
	/**
	 * Если октеты завершения сформированы
	 */
	if(!pending.empty()){
		// Сохраняем сформированные октеты завершения
		wire.assign(pending.data(), pending.size());
		// Освобождаем исходящий буфер отправителя
		this->_tx.consumePending(wire.size());
	}
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод сборки фрагмента тела пересылаемого ответа
 *
 * @param buffer буфер фрагмента тела
 * @param size   размер фрагмента тела
 * @param wire   ссылка на строку для приёма собранных октетов
 * @return       результат сборки фрагмента
 *
 */
bool awh::proto::http::proxy::Server::responseChunk(const void * buffer, const size_t size, string & wire) noexcept {
	// Потоковая передача тела ответа должна быть активна
	if(!this->_streamingResponse)
		// Возвращаем отрицательный результат
		return false;
	// Пустой указатель при непустом размере недопустим
	if((buffer == nullptr) && (size > 0))
		// Возвращаем отрицательный результат
		return false;
	/**
	 * Если фрагмент тела не пустой — передаём его отправителю без завершения сообщения
	 */
	if(size > 0){
		// Смещение переданной части фрагмента
		size_t offset = 0;
		/**
		 * Передаём фрагмент до полного приёма отправителем
		 */
		while(offset < size){
			// Число принятых отправителем октетов
			const size_t sent = this->_tx.sendData((static_cast <const uint8_t *> (buffer) + offset), (size - offset), false);
			// Если отправитель не принял данных — прекращаем передачу
			if(sent == 0)
				// Возвращаем отрицательный результат
				return false;
			// Продвигаем смещение переданной части
			offset += sent;
			// Извлекаем готовые октеты очередной части
			const auto & pending = this->_tx.pending();
			/**
			 * Если октеты части сформированы — дописываем их в результат
			 */
			if(!pending.empty()){
				// Дописываем сформированные октеты части
				wire.append(pending.data(), pending.size());
				// Освобождаем исходящий буфер отправителя
				this->_tx.consumePending(pending.size());
			}
		}
	}
	// Извлекаем готовые октеты фрагмента
	const auto & pending = this->_tx.pending();
	/**
	 * Если октеты фрагмента сформированы
	 */
	if(!pending.empty()){
		// Сохраняем сформированные октеты фрагмента
		wire.assign(pending.data(), pending.size());
		// Освобождаем исходящий буфер отправителя
		this->_tx.consumePending(wire.size());
	}
	// Возвращаем положительный результат
	return true;
}
/**
 * @brief Метод сборки ответа ошибки прокси
 *
 * @param ctx  объект контекста для установки параметров сообщения
 * @param code код состояния ответа ошибки
 * @return     результат сборки ответа
 *
 */
bool awh::proto::http::proxy::Server::failure(ctx_t & ctx, const uint16_t code) noexcept {
	// Стандартное пояснение к коду состояния ошибки
	const string_view reason = ::__awh_reason__(code);
	// Контейнер заголовков ответа ошибки
	headers_t headers(make_unique <response_t> (version_t::HTTP1_1, code, string(reason)));
	// Ищем пользовательскую страницу ошибки для кода состояния
	auto page = this->_errorPages.find(code);
	// Тело ответа ошибки: пользовательская страница либо стандартный текст
	const string body = ((page != this->_errorPages.end()) ? page->second : (::to_string(code) + " " + string(reason)));
	// Добавляем обязательный заголовок даты ответа
	headers.emplace("Date", ::__awh_http_date__());
	// Объявляем тип тела ответа
	headers.emplace("Content-Type", "text/plain");
	// Объявляем размер тела ответа
	headers.emplace("Content-Length", ::to_string(body.size()));
	// Закрываем соединение после отправки ответа ошибки
	headers.emplace("Connection", "close");
	// Устанавливаем метод запроса для кадрирования тела ответа
	this->_tx.method(ctx.method);
	// Готовим отправитель к сборке ответа
	this->_tx.resetSender();
	// Отправляем блок заголовков ответа
	this->_tx.sendHeaders(headers, false);
	// Отправляем тело ответа, завершая сообщение
	if(this->_tx.sendData(body.data(), body.size(), true) != body.size())
		// Ответ не собран
		return false;
	// Если исходящий буфер пуст
	if(this->_tx.pending().empty())
		// Ответ не собран
		return false;
	// Устанавливаем код состояния ответа
	ctx.code = code;
	// Устанавливаем состояние ошибки обмена
	ctx.state = state_t::BROKEN;
	// Ответ собран
	return true;
}
/**
 * @brief Метод установки страницы ошибки для кода состояния
 *
 */
void awh::proto::http::proxy::Server::errorPage(const uint16_t code, const string & body) noexcept {
	// Запоминаем пользовательскую страницу ошибки
	this->_errorPages[code] = body;
}
/**
 * @brief Метод получения признака потоковой передачи тела запроса
 *
 * @return признак потоковой передачи тела запроса
 *
 */
bool awh::proto::http::proxy::Server::streamingRequest() const noexcept {
	// Возвращаем признак потоковой передачи тела запроса
	return this->_streamingRequest;
}
/**
 * @brief Метод получения признака потоковой передачи тела ответа
 *
 * @return признак потоковой передачи тела ответа
 *
 */
bool awh::proto::http::proxy::Server::streamingResponse() const noexcept {
	// Возвращаем признак потоковой передачи тела ответа
	return this->_streamingResponse;
}
/**
 * @brief Метод включения потокового режима тела
 *
 */
void awh::proto::http::proxy::Server::streaming(const bool mode, body_callback_t request, body_callback_t response) noexcept {
	// Запоминаем признак потокового режима
	this->_streaming = mode;
	// Запоминаем функцию выдачи фрагментов тела запроса
	this->_requestBody = ::move(request);
	// Запоминаем функцию выдачи фрагментов тела ответа
	this->_responseBody = ::move(response);
}
/**
 * @brief Метод сборки пересылаемого ответа целевого узла
 *
 * @param ctx      объект контекста для установки параметров сообщения
 * @param code     код состояния ответа целевого узла
 * @param headers  заголовки ответа целевого узла
 * @param body     тело ответа целевого узла
 * @param trailers трейлеры ответа целевого узла
 * @return         результат сборки ответа
 *
 */
bool awh::proto::http::proxy::Server::response(ctx_t & ctx, const uint16_t code, const fields_t & headers, const string & body, const fields_t & trailers) noexcept {
	// Контейнер заголовков пересылаемого ответа
	headers_t fields(make_unique <response_t> (version_t::HTTP1_1, code, string(::__awh_reason__(code))));
	// Токены заголовков, названных заголовком Connection ответа узла
	vector <string_view> nominated;
	/**
	 * Собираем токены заголовка Connection ответа целевого узла
	 */
	for(const auto & field : headers){
		// Если заголовок является заголовком Connection
		if(::__awh_iequals__(field.first, "connection"))
			// Собираем токены значения заголовка
			::__awh_connection_tokens__(field.second, nominated);
	}
	// Флаг наличия заголовка даты в ответе узла
	bool hasDate = false;
	/**
	 * Копируем заголовки ответа узла, исключая не пересылаемые
	 */
	for(const auto & field : headers){
		// Если заголовок не пересылается через прокси
		if(::__awh_hop_by_hop__(field.first) || ::__awh_nominated__(field.first, nominated))
			// Переходим к следующему заголовку
			continue;
		// Если заголовок является заголовком даты
		if(::__awh_iequals__(field.first, "date"))
			// Помечаем наличие заголовка даты
			hasDate = true;
		// Добавляем заголовок ответа узла
		fields.emplace(field.first, field.second, headers_t::mode_t::APPEND);
	}
	// Если ответ узла не содержит заголовка даты
	if(!hasDate)
		// Добавляем обязательный заголовок даты ответа
		fields.emplace("Date", ::__awh_http_date__());
	// Устанавливаем метод запроса для кадрирования тела ответа
	this->_tx.method(ctx.method);
	// Готовим отправитель к сборке ответа
	this->_tx.resetSender();
	/**
	 * Тело ответа целевого узла уже находится в памяти целиком, поэтому на время
	 * сборки ёмкость выходного буфера расширяется под него: тело больше high-water
	 * иначе принимается частично, а его остаток терялся бы без следа
	 */
	this->_tx.sendWaterMarks((body.size() + HTTP_PROXY_SRV_TX_HIGH_WATER), parser_http_t::SEND_LOW_WATER);
	// Если запрос клиента — HEAD (ответ тела не несёт)
	if(ctx.method == method_t::HEAD)
		// Отправляем блок заголовков ответа без тела
		this->_tx.sendHeaders(fields, true);
	// Если у ответа узла есть трейлеры
	else if(!trailers.empty()) {
		// Отправляем блок заголовков ответа (тело кадрируется chunked)
		this->_tx.sendHeaders(fields, false);
		// Отправляем тело ответа без завершения сообщения
		if(this->_tx.sendData(body.data(), body.size(), false) != body.size()){
			// Возвращаем ёмкость выходного буфера отправки
			this->_tx.sendWaterMarks(HTTP_PROXY_SRV_TX_HIGH_WATER, parser_http_t::SEND_LOW_WATER);
			// Ответ не собран
			return false;
		}
		// Контейнер трейлеров пересылаемого ответа
		headers_t last;
		/**
		 * Копируем трейлеры ответа узла
		 */
		for(const auto & field : trailers)
			// Добавляем трейлер ответа узла
			last.emplace(field.first, field.second, headers_t::mode_t::APPEND);
		// Отправляем блок трейлеров, завершающий тело сообщения
		this->_tx.sendHeaders(last, true);
	// Если тело ответа отсутствует без трейлеров
	} else if(body.empty())
		// Отправляем блок заголовков ответа без тела
		this->_tx.sendHeaders(fields, true);
	// Если тело ответа присутствует без трейлеров
	else {
		// Объявляем размер тела пересылаемого ответа
		fields.emplace("Content-Length", ::to_string(body.size()));
		// Отправляем блок заголовков ответа
		this->_tx.sendHeaders(fields, false);
		// Отправляем тело ответа, завершая сообщение
		if(this->_tx.sendData(body.data(), body.size(), true) != body.size()){
			// Возвращаем ёмкость выходного буфера отправки
			this->_tx.sendWaterMarks(HTTP_PROXY_SRV_TX_HIGH_WATER, parser_http_t::SEND_LOW_WATER);
			// Ответ не собран
			return false;
		}
	}
	// Возвращаем ёмкость выходного буфера отправки
	this->_tx.sendWaterMarks(HTTP_PROXY_SRV_TX_HIGH_WATER, parser_http_t::SEND_LOW_WATER);
	// Если исходящий буфер пуст
	if(this->_tx.pending().empty())
		// Ответ не собран
		return false;
	// Устанавливаем код состояния ответа
	ctx.code = code;
	// Если соединение сохраняется
	if(ctx.keepAlive){
		// Устанавливаем состояние ожидания нового запроса
		ctx.state = state_t::NONE;
		// Если очередь конвейера не пуста — выдаём следующий запрос
		if(!this->_queue.empty())
			// Выдаём голову очереди конвейера в контекст
			this->surface(ctx);
	// Соединение подлежит закрытию
	} else ctx.state = state_t::BROKEN;
	// Ответ собран
	return true;
}
/**
 * @brief Метод извлечения буфера ответа клиенту
 *
 * @param buffer указатель на буфер для извлечения данных
 * @param size   ссылка на размер буфера для извлечения данных
 * @return       результат извлечения данных в буфер
 *
 */
bool awh::proto::http::proxy::Server::buffer(uint8_t ** buffer, size_t & size, ctx_t &) noexcept {
	// Если указатель на буфер не установлен
	if(buffer == nullptr)
		// Буфер не извлечён
		return false;
	// Представление ещё не отправленных исходящих байтов
	const string_view pending = this->_tx.pending();
	// Если исходящий буфер пуст
	if(pending.empty())
		// Буфер не извлечён
		return false;
	// Устанавливаем указатель на буфер ответа
	(* buffer) = const_cast <uint8_t *> (reinterpret_cast <const uint8_t *> (pending.data()));
	// Устанавливаем размер буфера ответа
	size = pending.size();
	// Буфер извлечён
	return true;
}
/**
 * @brief Метод парсинга входящих данных от клиента
 *
 * @param buffer бинарный буфер входящих данных
 * @param size   размер бинарного буфера входящих данных
 * @param ctx    объект для извлечения параметров сообщения
 * @return       количество потреблённых байт данных
 *
 */
size_t awh::proto::http::proxy::Server::parse(const void * buffer, const size_t size, ctx_t & ctx) noexcept {
	// Если данные не переданы, туннель установлен либо обмен сломан
	if((buffer == nullptr) || (size == 0) || (ctx.state == state_t::COMPLETED) || (ctx.state == state_t::BROKEN))
		// Данные не потребляются
		return 0;
	// Устанавливаем активный контекст разбора
	this->_ctx = &ctx;
	// Буфер данных запросов клиента
	const uint8_t * data = static_cast <const uint8_t *> (buffer);
	// Смещение потреблённых байт в буфере
	size_t offset = 0;
	/**
	 * Разбираем конвейер запросов клиента по одному сообщению
	 */
	while(offset < size){
		// Если предыдущее сообщение разобрано полностью — готовим парсер к следующему
		if(this->_rx.status() == parser_t::status_t::COMPLETE)
			// Сбрасываем состояние разбора запроса
			this->_rx.reset();
		// Если парсер находится в чистом состоянии — начинается новое сообщение
		if(this->_rx.status() == parser_t::status_t::NONE){
			// Сбрасываем порт адресата
			this->_port = 0;
			// Очищаем цель URI текущего запроса
			this->_uri.clear();
			// Очищаем накопленное тело запроса
			this->_body.clear();
			// Очищаем имя узла адресата
			this->_host.clear();
			// Очищаем накопленные заголовки запроса
			this->_fields.clear();
			// Очищаем накопленные трейлеры запроса
			this->_trailers.clear();
			// Очищаем оригинальное написание метода запроса
			this->_methodName.clear();
			// Сбрасываем флаг запроса переключения протокола
			this->_upgrade = false;
			// Устанавливаем флаг сохранения соединения по умолчанию
			this->_keepAlive = true;
			// Сбрасываем флаг ожидания 100 Continue
			this->_expectContinue = false;
			// Сбрасываем флаг необходимости выдачи промежуточного ответа 100 Continue
			this->_continuePending = false;
			// Сбрасываем метод запроса
			this->_method = method_t::NONE;
			// Сбрасываем версию HTTP запроса
			this->_version = version_t::NONE;
		}
		// Разбираем очередную порцию данных запроса
		const size_t consumed = this->_rx.parse(data + offset, size - offset);
		// Продвигаем смещение на число потреблённых байт
		offset += consumed;
		// Если разбор завершён ошибкой
		if(this->_rx.status() == parser_t::status_t::ERROR){
			// Устанавливаем код ошибки разбора запроса
			ctx.code = 400;
			// Устанавливаем состояние ошибки обмена
			ctx.state = state_t::BROKEN;
			// Выходим из цикла разбора
			break;
		}
		// Если сообщение ещё не завершено — ожидаем продолжение
		if(this->_rx.status() != parser_t::status_t::COMPLETE){
			/**
			 * Если получены заголовки потокового запроса — ставим его в очередь до тела
			 */
			if(this->_streamingHead && (ctx.state == state_t::NONE)){
				// Ставим потоковый запрос в очередь конвейера по заголовкам
				if(this->enqueue(ctx))
					// Помечаем запрос поставленным в очередь по заголовкам
					this->_streamingQueued = true;
				// Снимаем признак готовности заголовков
				this->_streamingHead = false;
			}
			// Выходим из цикла разбора
			break;
		}
		// Получаем флаги состояния разобранного сообщения
		const auto & message = this->_rx.message();
		// Сохраняем флаг сохранения соединения
		this->_keepAlive = message.flags.keepAlive;
		// Сохраняем флаг ожидания 100 Continue
		this->_expectContinue = message.flags.expectContinue;
		// Сохраняем флаг запроса переключения протокола
		this->_upgrade = message.flags.upgrade;
		// Ставим разобранный запрос в очередь конвейера, если он не поставлен по заголовкам
		if(!this->_streamingQueued && !this->enqueue(ctx))
			// Выходим из цикла разбора
			break;
		// Сбрасываем признаки ранней постановки потокового запроса
		this->_streamingHead = false; this->_streamingQueued = false;
		// Если запрос устанавливает туннель — последующие байты принадлежат прикладному обмену
		if(this->_method == method_t::CONNECT)
			// Выходим из цикла разбора, оставляя хвост буфера туннелю
			break;
	}
	// Сбрасываем активный контекст разбора
	this->_ctx = nullptr;
	// Если заголовки запроса завершены с ожиданием 100 Continue, а тело ещё не получено
	if(this->_continuePending && (ctx.state == state_t::NONE)){
		// Сигнализируем вызывающей стороне о необходимости выдачи 100 Continue
		ctx.expectContinue = true;
		// Снимаем флаг необходимости выдачи промежуточного ответа
		this->_continuePending = false;
	}
	// Если обмен не сломан, туннель не установлен и очередь не пуста — выдаём голову очереди
	if((ctx.state == state_t::NONE) || (ctx.state == state_t::AUTH)){
		// Если очередь конвейера не пуста
		if(!this->_queue.empty())
			// Выдаём голову очереди конвейера в контекст
			this->surface(ctx);
	}
	// Возвращаем количество потреблённых байт данных
	return offset;
}
/**
 * @brief Метод парсинга входящих данных от целевого узла
 *
 * @param buffer бинарный буфер входящих данных
 * @param size   размер бинарного буфера входящих данных
 * @param ctx    объект для извлечения параметров ответа
 * @return       количество потреблённых байт данных
 *
 */
size_t awh::proto::http::proxy::Server::parseResponse(const void * buffer, const size_t size, ctx_t & ctx) noexcept {
	// Если буфер не установлен или пуст
	if((buffer == nullptr) || (size == 0))
		// Потреблённых байтов нет
		return 0;
	// Если предыдущий ответ дочитан полностью — готовим парсер к следующему ответу
	if(this->_originRx.status() == parser_t::status_t::COMPLETE)
		// Сбрасываем состояние разбора ответа целевого узла
		this->_originRx.reset();
	// Если парсер находится в чистом состоянии — начинается новый ответ
	if(this->_originRx.status() == parser_t::status_t::NONE){
		// Сбрасываем код состояния ответа целевого узла
		this->_respCode = 0;
		// Очищаем накопленное тело ответа целевого узла
		this->_respBody.clear();
		// Очищаем накопленные заголовки ответа целевого узла
		this->_respFields.clear();
		// Очищаем накопленные трейлеры ответа целевого узла
		this->_respTrailers.clear();
	}
	// Разбираем очередную порцию данных ответа целевого узла
	const size_t consumed = this->_originRx.parse(buffer, size);
	// Если разбор завершён ошибкой
	if(this->_originRx.status() == parser_t::status_t::ERROR){
		// Устанавливаем код ошибки разбора ответа целевого узла
		ctx.code = 502;
		// Устанавливаем состояние ошибки обмена
		ctx.state = state_t::BROKEN;
		// Возвращаем количество потреблённых байт данных
		return consumed;
	}
	// Если ответ дочитан полностью
	if(this->_originRx.status() == parser_t::status_t::COMPLETE){
		// Переносим код состояния ответа в контекст
		ctx.code = this->_respCode;
		// Переносим тело ответа в контекст
		ctx.body = ::move(this->_respBody);
		// Переносим заголовки ответа в контекст
		ctx.headers = ::move(this->_respFields);
		// Переносим трейлеры ответа в контекст
		ctx.trailers = ::move(this->_respTrailers);
		// Устанавливаем состояние завершённого обмена с целевым узлом
		ctx.state = state_t::COMPLETED;
		// Если запрос требовал переключения протокола и целевой узел ответил 101 — переходим в туннель
		if(ctx.upgrade && (this->_respCode == 101))
			// Устанавливаем режим туннеля для переключённого протокола
			ctx.mode = mode_t::TUNNEL;
	}
	// Возвращаем количество потреблённых байт данных
	return consumed;
}
/**
 * @brief Конструктор класса сервера
 *
 */
awh::proto::http::proxy::Server::Server() noexcept :
 _upgrade(false), _keepAlive(true), _streaming(false),
 _streamingHead(false), _expectContinue(false), _continuePending(false),
 _streamingQueued(false), _streamingRequest(false), _streamingResponse(false),
 _streamingRequestCompleted(false), _streamingResponseCompleted(false),
 _port(0), _respCode(0), _auth(auth_t::owner_t::SERVER), _method(method_t::NONE),
 _version(version_t::NONE), _rx(direct_t::REQUEST), _tx(direct_t::RESPONSE),
 _originRx(direct_t::RESPONSE), _originTx(direct_t::REQUEST),
 _uri{""}, _body{""}, _host{""}, _respBody{""}, _methodName{""}, _ctx(nullptr) {
	// Настраиваем парсеры и подписываемся на их события
	this->setup();
	// Устанавливаем режим работы через прокси для объекта авторизации
	this->_auth.proxy(true);
	// Устанавливаем схему авторизации по умолчанию
	this->_auth.type(auth_t::type_t::BASIC);
}
/**
 * @brief Деструктор класса сервера
 *
 */
awh::proto::http::proxy::Server::~Server() noexcept = default;

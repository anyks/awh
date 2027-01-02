/**
 * @file front.cpp
 * @date 2026-12-09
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
 * @brief Реализация базового протокольного фронта клиентского фасада WebSocket
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <cstring>
#include <iostream>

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
 * @brief Вспомогательные функции клиентского фронта WebSocket
 *
 */
namespace {
	/**
	 * @brief Функция проверки пригодности заголовка к отправке
	 *
	 * @param name  название заголовка
	 * @param value значение заголовка
	 * @return      результат проверки
	 *
	 */
	static constexpr bool __awh_ws_header_valid__(const string_view name, const string_view value) noexcept {
		// Название заголовка обязано быть непустым токеном
		if(name.empty())
			// Название пустое — заголовок непригоден
			return false;
		/**
		 * Перебираем символы названия заголовка
		 */
		for(const char letter : name){
			// Код проверяемого символа названия
			const uint8_t code = static_cast <uint8_t> (letter);
			// Признак латинской буквы или цифры в названии
			const bool token = (
				((code >= '0') && (code <= '9')) ||
				((code >= 'A') && (code <= 'Z')) ||
				((code >= 'a') && (code <= 'z'))
			);
			// Признак допустимого разделителя токена в названии
			const bool symbol = (
				(letter == '!') || (letter == '#') || (letter == '$') ||
				(letter == '%') || (letter == '&') || (letter == '\'') ||
				(letter == '*') || (letter == '+') || (letter == '-') ||
				(letter == '.') || (letter == '^') || (letter == '_') ||
				(letter == '`') || (letter == '|') || (letter == '~')
			);
			// Если символ не относится к токену — заголовок непригоден
			if(!token && !symbol)
				// Заголовок непригоден к отправке
				return false;
		}
		/**
		 * Перебираем символы значения заголовка
		 */
		for(const char letter : value){
			// Код проверяемого символа значения
			const uint8_t code = static_cast <uint8_t> (letter);
			// Управляющие символы, включая CR и LF, недопустимы
			if(((code < 0x20) && (code != '\t')) || (code == 0x7F))
				// Заголовок непригоден к отправке
				return false;
		}
		// Заголовок пригоден к отправке
		return true;
	}
};

/**
 * @brief Метод поиска состояния сессии
 *
 * @param sid идентификатор потока, ноль для единственной сессии соединения
 * @return    состояние сессии либо nullptr
 *
 */
awh::client::Websocket::peer_t * awh::client::Websocket::Front::state(const uint64_t sid) noexcept {
	// Ищем состояние сессии по идентификатору потока
	auto stream = this->_streams.find(sid);
	// Возвращаем состояние сессии либо nullptr
	return ((stream != this->_streams.end()) ? &stream->second : nullptr);
}
/**
 * @brief Метод подготовки учётных данных сессии
 *
 * @param peer состояние сессии
 *
 */
void awh::client::Websocket::Front::prepare(peer_t & peer) noexcept {
	// Если сессия уже разобрала вызов авторизации — повторно не настраиваем
	if(peer.challenged >= this->_client._authAttempts)
		// Выходим из метода
		return;
	// Если схема авторизации не установлена — учётные данные не нужны
	if(this->_client._scheme == proto::http::auth_t::type_t::NONE)
		// Выходим из метода
		return;
	// Настраиваем авторизацию сессии выбранной схемой
	peer.authorization.type(this->_client._scheme, this->_client._hash);
	// Устанавливаем логин пользователя сессии
	peer.authorization.user(this->_client._user);
	// Устанавливаем пароль пользователя сессии
	peer.authorization.pass(this->_client._pass);
	// Устанавливаем токен доступа сессии
	peer.authorization.token(this->_client._token);
	// Устанавливаем секретный ключ подписи HMAC сессии
	peer.authorization.key(this->_client._key);
	// Устанавливаем идентификатор ключа подписи HMAC сессии
	peer.authorization.keyId(this->_client._keyId);
	// Устанавливаем метку подписи HMAC сессии
	peer.authorization.label(this->_client._label);
	// Устанавливаем метод запроса переключения протокола
	peer.authorization.method((this->_client._version == proto::http::version_t::HTTP1_1) ? "GET" : "CONNECT");
	// Устанавливаем цель запроса переключения протокола
	peer.authorization.uri(this->_client._path);
	// Если схема авторизации — подпись HMAC
	if(this->_client._scheme == proto::http::auth_t::type_t::HMAC){
		// Идентификатор события соединения клиента
		const event::id_t eid = static_cast <event::id_t> (this->_client._id.eid);
		// Адрес хоста цели запроса из адреса соединения
		const string target = (
			(this->_client._params.protocol == event::protocol_t::QUIC) ?
			this->_client._unit->quic.getTarget(eid) :
			this->_client._unit->client.getTarget(eid)
		);
		// Порт цели запроса из адреса соединения
		const uint16_t port = (
			(this->_client._params.protocol == event::protocol_t::QUIC) ?
			this->_client._unit->quic.getTargetPort(eid) :
			this->_client._unit->client.getTargetPort(eid)
		);
		// Полномочия цели запроса из адреса соединения
		const string authority = fmk::format("%s:%u", target.c_str(), port);
		// Добавляем покрываемый подписью компонент метода запроса
		peer.authorization.component("@method", (this->_client._version == proto::http::version_t::HTTP1_1) ? "GET" : "CONNECT");
		// Добавляем покрываемый подписью компонент полномочий цели
		peer.authorization.component("@authority", authority);
		// Добавляем покрываемый подписью компонент пути цели
		peer.authorization.component("@path", this->_client._path);
	}
}
/**
 * @brief Метод проверки ответа сервера на запрос рукопожатия
 *
 * @param peer состояние сессии
 * @return     результат проверки ответа
 *
 */
bool awh::client::Websocket::Front::answer(peer_t & peer) noexcept {
	// Ни ответ 101, ни ответ расширенного CONNECT не несут заголовка версии протокола
	peer.handshake.version = proto::websocket_t::WS_VERSION;
	// Извлекаем ключ ответа сервера из заголовков
	peer.handshake.accept = (peer.fields.has("sec-websocket-accept") ? peer.fields.at("sec-websocket-accept") : "");
	// Извлекаем выбранный сервером подпротокол
	peer.handshake.protocol = (peer.fields.has("sec-websocket-protocol") ? peer.fields.at("sec-websocket-protocol") : "");
	// Извлекаем согласованное расширение сервера из заголовков
	peer.handshake.extensions = (peer.fields.has("sec-websocket-extensions") ? vector <string>{peer.fields.at("sec-websocket-extensions")} : vector <string>());
	// Если сервером согласовано permessage-deflate — применяем согласованные параметры
	if(peer.handshake.extensions.size() > 0){
		// Разбираемое окно сервера согласованного расширения
		uint16_t serverBits = 0;
		// Разбираемое окно клиента согласованного расширения
		uint16_t clientBits = 0;
		// Признак наличия некорректного элемента ответа сервера
		bool invalid = false;
		// Признак запрета контекста сервера в согласованном расширении
		bool serverNoTakeover = false;
		// Признак запрета контекста клиента в согласованном расширении
		bool clientNoTakeover = false;
		// Признак поддержки окна клиента в согласованном расширении
		bool clientWindowSupported = false;
		// Если расширение согласовано — применяем его параметры к кодеку сессии
		if(peer.codec.parseDeflate(peer.handshake.extensions.front(), true, serverBits, serverNoTakeover, clientBits, clientNoTakeover, clientWindowSupported, invalid)){
			// Фиксируем согласованное расширение в параметрах рукопожатия
			peer.handshake.permessageDeflate = true;
			// Фиксируем окно сервера в согласованных параметрах
			peer.handshake.server.windowBits = serverBits;
			// Фиксируем окно клиента в согласованных параметрах
			peer.handshake.client.windowBits = clientBits;
			// Фиксируем переиспользование контекста сервера в согласованных параметрах
			peer.handshake.server.takeover = !serverNoTakeover;
			// Фиксируем переиспользование контекста клиента в согласованных параметрах
			peer.handshake.client.takeover = !clientNoTakeover;
			// Применяем окно декодирования согласованного расширения к кодеку сессии
			peer.codec.windowBits(compressor::event_t::DECODE, serverBits);
			// Применяем окно кодирования согласованного расширения к кодеку сессии
			peer.codec.windowBits(compressor::event_t::ENCODE, clientBits);
			// Применяем согласованный запрет сервера к декодированию сессии
			peer.codec.takeover(compressor::event_t::DECODE, !serverNoTakeover);
			// Применяем согласованный запрет клиента к кодированию сессии
			peer.codec.takeover(compressor::event_t::ENCODE, !clientNoTakeover);
			// Помечаем контекст сессии согласованным расширением
			peer.ctx.negotiated = true;
			// Применяем окно кодирования согласованного расширения к контексту сессии
			peer.ctx.encode.windowBits = clientBits;
			// Применяем окно декодирования согласованного расширения к контексту сессии
			peer.ctx.decode.windowBits = serverBits;
			// Применяем согласованный контекст кодирования к контексту сессии
			peer.ctx.encode.takeover = !clientNoTakeover;
			// Применяем согласованный контекст декодирования к контексту сессии
			peer.ctx.decode.takeover = !serverNoTakeover;
			// Включаем кодирование при разрешённом направлении
			peer.ctx.encode.enabled = this->_client._encode.enabled;
			// Включаем декодирование при разрешённом направлении
			peer.ctx.decode.enabled = this->_client._decode.enabled;
		// Если ответ сервера содержит некорректный элемент расширения — разрываем соединение
		} else if(invalid)
			// Сообщаем о неудачной проверке ответа сервера
			return false;
	}
	// Проверяем ответ кодеком клиентской стороны
	return peer.codec.validate(peer.handshake);
}
/**
 * @brief Метод диспетчеризации разобранного кадра WebSocket
 *
 * @param sid  идентификатор потока
 * @param peer состояние сессии
 * @return     признак продолжения разбора потока
 *
 */
bool awh::client::Websocket::Front::dispatch(const uint64_t sid, peer_t & peer) noexcept {
	// Признак продолжения разбора потока
	bool result = true;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим принятый кадр в стандартный поток вывода
			this->debugFrame("RECEIVE MESSAGE", peer.ctx.frame.opcode, peer.ctx.frame.payload, peer.ctx.frame.fin);
		#endif
		/**
		 * Определяем код операции разобранного кадра
		 */
		switch(static_cast <uint8_t> (peer.ctx.frame.opcode)){
			// Если кадр несёт текстовые данные
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::TEXT):
			// Если кадр несёт двоичные данные
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::BINARY): {
				// Сообщение отдаётся потребителю только по завершающему кадру
				if(peer.ctx.frame.fin && this->_client._callback.is("message"))
					// Передаём собранное сообщение потребителю с идентификатором потока
					this->_client._callback.call <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", sid, peer.ctx.message.data(), peer.ctx.message.size(), peer.ctx.frame.opcode == proto::websocket_t::opcode_t::TEXT);
			} break;
			// Если кадр проверяет доступность
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::PING): {
				// Отвечаем кадром PONG с той же полезной нагрузкой
				this->sendFrame(sid, proto::websocket_t::opcode_t::PONG, peer.ctx.frame.payload, true);
				// Если функция обратного вызова установлена
				if(this->_client._callback.is("ping"))
					// Уведомляем потребителя о проверке доступности
					this->_client._callback.call <void (const uint64_t, const uint8_t *, const size_t)> ("ping", sid, peer.ctx.frame.payload.data(), peer.ctx.frame.payload.size());
			} break;
			// Если кадр отвечает на проверку доступности
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::PONG): {
				// Если функция обратного вызова установлена
				if(this->_client._callback.is("pong"))
					// Уведомляем потребителя об ответе на проверку
					this->_client._callback.call <void (const uint64_t, const uint8_t *, const size_t)> ("pong", sid, peer.ctx.frame.payload.data(), peer.ctx.frame.payload.size());
				// Если пришло подтверждение нашего последнего пинга - обновляем контроль времени ответа
				if((peer.ctx.frame.payload.size() == sizeof(uint64_t)) && (peer.pingToken != 0)){
					// Токен из полезной нагрузки кадра PONG
					uint64_t token = 0;
					// Извлекаем токен ответа
					::memcpy(&token, peer.ctx.frame.payload.data(), sizeof(token));
					// Сверяем токен с последним отправленным пингом
					if(token == peer.pingToken)
						// Запоминаем время получения подтверждения
						peer.respPong = fmk::milliseconds();
				}
			} break;
			// Если кадр закрывает соединение
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::CLOSE): {
				// Если функция обратного вызова установлена
				if(this->_client._callback.is("close"))
					// Уведомляем потребителя о закрытии сессии
					this->_client._callback.call <void (const uint64_t, const uint16_t)> ("close", sid, static_cast <uint16_t> (peer.ctx.closeCode));
				// Завершаем сессию ответным кадром закрытия
				this->drop(sid, static_cast <uint64_t> (peer.ctx.closeCode));
				// Прерываем разбор потока за кадром закрытия
				result = false;
			} break;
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
			log::debug("%s", __PRETTY_FUNCTION__, {sid}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод вывода HTTP-сообщения рукопожатия в стандартный поток вывода
 *
 * @param banner заголовок направления сообщения
 * @param text   текст HTTP-сообщения
 *
 */
void awh::client::Websocket::Front::debug(const string & banner, const string & text) noexcept {
	// Выводим заголовок направления сообщения
	std::cout << "\x1B[33m\x1B[1m^^^^^^^^^ " << banner << " ^^^^^^^^^\x1B[0m" << std::endl;
	// Выводим текст HTTP-сообщения
	std::cout << text << endl << std::flush;
}
/**
 * @brief Метод вывода ответа рукопожатия в стандартный поток вывода
 *
 * @param version версия HTTP протокола
 * @param code    код состояния ответа
 * @param message сообщение ответа
 * @param fields  заголовки ответа
 *
 */
void awh::client::Websocket::Front::debugResponse(const string & version, const uint16_t code, const string & message, const proto::http::headers_t & fields) noexcept {
	// Текст ответа для вывода
	string text = "";
	// Формируем строку состояния ответа
	text.append(version).append(1, ' ').append(fmk::itoa <uint16_t> (code, 10)).append(1, ' ').append(message).append("\r\n");
	/**
	 * Перебираем заголовки ответа
	 */
	for(const auto & field : fields)
		// Дописываем строку заголовка ответа
		text.append(field.name).append(": ").append(field.value).append("\r\n");
	// Выводим ответ в стандартный поток вывода
	this->debug("RESPONSE", text);
}
/**
 * @brief Метод вывода кадра WebSocket в стандартный поток вывода
 *
 * @param banner  заголовок направления кадра
 * @param opcode  код операции кадра
 * @param payload полезная нагрузка кадра
 * @param fin     признак завершающего кадра
 *
 */
void awh::client::Websocket::Front::debugFrame(const string & banner, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept {
	// Имя кода операции кадра
	string name = "";
	// Если кадр несёт текстовые данные
	if(opcode == proto::websocket_t::opcode_t::TEXT)
		// Устанавливаем имя текстового кадра
		name = "TEXT";
	// Если кадр несёт двоичные данные
	else if(opcode == proto::websocket_t::opcode_t::BINARY)
		// Устанавливаем имя двоичного кадра
		name = "BINARY";
	// Если кадр продолжает сообщение
	else if(opcode == proto::websocket_t::opcode_t::CONTINUATION)
		// Устанавливаем имя кадра продолжения
		name = "CONTINUATION";
	// Если кадр проверяет доступность
	else if(opcode == proto::websocket_t::opcode_t::PING)
		// Устанавливаем имя кадра проверки доступности
		name = "PING";
	// Если кадр отвечает на проверку доступности
	else if(opcode == proto::websocket_t::opcode_t::PONG)
		// Устанавливаем имя кадра ответа на проверку
		name = "PONG";
	// Если кадр закрывает соединение
	else if(opcode == proto::websocket_t::opcode_t::CLOSE)
		// Устанавливаем имя кадра закрытия
		name = "CLOSE";
	// Иначе имя кода операции неизвестно
	else name = "UNKNOWN";
	// Текст кадра для вывода
	string text = fmk::format("opcode=%s, fin=%u, size=%llu bytes\r\n", name.c_str(), static_cast <uint32_t> (fin ? 1 : 0), static_cast <unsigned long long> (payload.size()));
	// Признак возможности прямого вывода полезной нагрузки
	bool printable = (!payload.empty() && (payload.size() <= 1024));
	/**
	 * Проверяем полезную нагрузку на печатаемость
	 */
	if(printable){
		/**
		 * Перебираем октеты полезной нагрузки
		 */
		for(const uint8_t symbol : payload){
			// Непечатаемые символы запрещают прямой вывод кадра
			if((symbol < 0x20) && (symbol != '\r') && (symbol != '\n') && (symbol != '\t')){
				// Запрещаем прямой вывод полезной нагрузки
				printable = false;
				// Прерываем проверку
				break;
			}
		}
	}
	// Выводим полезную нагрузку либо пометку об её опущении
	if(printable)
		// Дописываем полезную нагрузку кадра
		text.append(reinterpret_cast <const char *> (payload.data()), payload.size());
	// Непечатаемую либо крупную нагрузку опускаем
	else if(!payload.empty())
		// Дописываем пометку об опущении нагрузки
		text.append((payload.size() > 1024) ? "... (payload preview omitted)\r\n" : "... (binary payload omitted)\r\n");
	// Выводим кадр в стандартный поток вывода
	this->debug(banner, text);
}
/**
 * @brief Метод формирования заголовков авторизации сессии
 *
 * @param peer состояние сессии
 * @return     заголовки авторизации запроса
 *
 */
vector <pair <string, string>> awh::client::Websocket::Front::credentials(peer_t & peer) noexcept {
	// Заголовки авторизации запроса
	vector <pair <string, string>> result;
	// Если схема авторизации не установлена — заголовков нет
	if(this->_client._scheme == proto::http::auth_t::type_t::NONE)
		// Выводим пустой набор заголовков авторизации
		return result;
	// Если вызов авторизации не получен — учётные данные формируются для схем без вызова
	if((peer.challenged == 0) && (this->_client._scheme == proto::http::auth_t::type_t::DIGEST))
		// Выводим пустой набор заголовков авторизации
		return result;
	// Формируем заголовки авторизации запроса
	peer.authorization.headers(result);
	// Если заголовки уходят в HTTP/2 и HTTP/3 — названия обязаны быть в нижнем регистре
	if((this->_client._version == proto::http::version_t::HTTP2) || (this->_client._version == proto::http::version_t::HTTP3)){
		/**
		 * Перебираем сформированные заголовки авторизации
		 */
		for(auto & header : result)
			// Приводим название очередного заголовка авторизации к нижнему регистру
			header.first = fmk::transform(header.first, fmk::transform_t::LOWER_CASE);
	}
	// Выводим заголовки авторизации запроса
	return result;
}
/**
 * @brief Метод сборки полезной нагрузки кадра закрытия
 *
 * @param code   код закрытия соединения
 * @param reason причина закрытия соединения
 * @return       полезная нагрузка кадра закрытия
 *
 */
vector <uint8_t> awh::client::Websocket::Front::closePayload(const uint64_t code, string_view reason) noexcept {
	// Полезная нагрузка кадра закрытия
	vector <uint8_t> payload;
	// Коды 1005, 1006 и 1015 на провод не отправляются, нулевой код означает закрытие без статуса (RFC 6455 §7.4.1)
	if((code == 0) || (code == 1005) || (code == 1006) || (code == 1015))
		// Возвращаем пустую полезную нагрузку кадра закрытия
		return payload;
	// Добавляем старший октет кода закрытия
	payload.push_back(static_cast <uint8_t> ((code >> 8) & 0xFF));
	// Добавляем младший октет кода закрытия
	payload.push_back(static_cast <uint8_t> (code & 0xFF));
	// Добавляем текст причины закрытия
	payload.insert(payload.end(), reason.begin(), reason.end());
	// Возвращаем полезную нагрузку кадра закрытия
	return payload;
}
/**
 * @brief Метод досылки очереди отправки сессии
 *
 * @param sid  идентификатор потока
 * @param peer состояние сессии
 *
 */
void awh::client::Websocket::Front::flush([[maybe_unused]] const uint64_t sid, peer_t & peer) noexcept {
	// Повторный вход из синхронного вызова available запрещаем
	if(this->_flushing)
		// Выходим, досылка очереди уже выполняется
		return;
	// Помечаем начатую досылку очереди
	this->_flushing = true;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * Пока в очереди отправки сессии есть октеты
		 */
		while(!peer.outgoing.empty()){
			// Отправляем накопленные октеты транспорту соединения
			const size_t sent = this->_client.transportSend(peer.outgoing.data(), peer.outgoing.size());
			// Если транспорт не принял октетов — ждём готовности соединения
			if(sent == 0)
				// Завершаем досылку до готовности транспорта
				break;
			// Удаляем принятую транспортом часть очереди
			peer.outgoing.erase(peer.outgoing.begin(), peer.outgoing.begin() + sent);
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
			log::debug("%s", __PRETTY_FUNCTION__, {sid}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Снимаем признак выполняемой досылки очереди
	this->_flushing = false;
}
/**
 * @brief Метод сборки заголовков запроса переключения протокола
 *
 * @param headers заголовки запроса с провайдером request_t
 * @param peer    состояние сессии
 *
 */
void awh::client::Websocket::Front::requestHeaders(proto::http::headers_t & headers, peer_t & peer) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * Перебираем дополнительные заголовки запроса потребителя
		 */
		for(const auto & header : this->_client._headers){
			// Псевдозаголовки задаются фасадом и в обычные заголовки не попадают
			if(header.name.empty() || (header.name.front() == ':'))
				// Переходим к следующему заголовку
				continue;
			// Служебные поля рукопожатия остаются под управлением фасада
			const bool reserved = (
				fmk::compare(header.name, "Host") ||
				fmk::compare(header.name, "Upgrade") ||
				fmk::compare(header.name, "Connection") ||
				fmk::compare(header.name, "Sec-WebSocket-Key") ||
				fmk::compare(header.name, "Sec-WebSocket-Version") ||
				fmk::compare(header.name, "Sec-WebSocket-Protocol") ||
				fmk::compare(header.name, "Sec-WebSocket-Extensions")
			);
			// Если заголовок служебный — не добавляем его
			if(reserved)
				// Переходим к следующему заголовку
				continue;
			// Проверяем пригодность дополнительного заголовка к отправке
			if(!::__awh_ws_header_valid__(header.name, header.value)){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем предупреждение о пропущенном заголовке
					log::debug("WebSocket header [%s] is invalid and skipped", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, header.name.c_str());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем предупреждение о пропущенном заголовке
					log::print("WebSocket header [%s] is invalid and skipped", log::flag_t::WARNING, header.name.c_str());
				#endif
				// Переходим к следующему заголовку
				continue;
			}
			// Добавляем дополнительный заголовок с сохранением одноимённых значений
			headers.emplace(header.name, header.value, proto::http::headers_t::mode_t::APPEND);
		}
		// Устанавливаем заголовок источника запроса при его наличии
		if(!this->_client._origin.empty())
			// Заменяем значение заголовка источника запроса
			headers.emplace("Origin", this->_client._origin, proto::http::headers_t::mode_t::REPLACE);
		// Устанавливаем ключ запроса рукопожатия
		headers.emplace("Sec-WebSocket-Key", peer.handshake.key, proto::http::headers_t::mode_t::REPLACE);
		// Устанавливаем версию протокола WebSocket
		headers.emplace("Sec-WebSocket-Version", fmk::itoa <uint16_t> (peer.handshake.version, 10), proto::http::headers_t::mode_t::REPLACE);
		// Если подпротоколы предложены — устанавливаем их общий заголовок
		if(!peer.handshake.subprotocols.empty()){
			// Перечисление предложенных подпротоколов
			string offered = "";
			/**
			 * Перечисляем предложенные подпротоколы через запятую
			 */
			for(size_t item = 0; item < peer.handshake.subprotocols.size(); item++){
				// Разделяем подпротоколы запятой с пробелом
				if(item > 0)
					// Дописываем разделитель перечисления
					offered.append(", ");
				// Дописываем очередной предложенный подпротокол
				offered.append(peer.handshake.subprotocols[item]);
			}
			// Заменяем заголовок предложенных подпротоколов
			headers.emplace("Sec-WebSocket-Protocol", offered, proto::http::headers_t::mode_t::REPLACE);
		}
		// Если кодек готов к permessage-deflate — устанавливаем заголовок расширения
		if(this->_client._permessage)
			// Заменяем заголовок предложенного расширения permessage-deflate
			headers.emplace("Sec-WebSocket-Extensions", peer.codec.offerDeflate(), proto::http::headers_t::mode_t::REPLACE);
		/**
		 * Перебираем заголовки авторизации для установки в запрос
		 */
		for(auto & header : this->credentials(peer))
			// Заменяем очередной заголовок авторизации
			headers.emplace(header.first, header.second, proto::http::headers_t::mode_t::REPLACE);
		// Дополняем запрос стандартными заголовками при их отсутствии
		static_cast <void> (headers.addDefaultHeaders());
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод разбора кадров WebSocket из октетов потока
 *
 * @param sid  идентификатор потока
 * @param peer состояние сессии
 * @param data буфер разбираемых октетов
 * @param size размер буфера разбираемых октетов
 *
 */
void awh::client::Websocket::Front::parse(const uint64_t sid, peer_t & peer, const uint8_t * data, const size_t size) noexcept {
	// Входящие октеты подтверждают живость удалённой стороны
	if((data != nullptr) && (size > 0)){
		// Обновляем контрольную точку получения данных
		peer.respPong = fmk::milliseconds();
		// Сбрасываем отсчёт интервала до очередного пинга
		peer.sendPing = peer.respPong;
	}
	// Если транспорт потоковый — октеты передаются кодеку один раз, дальше разбирается накопленное
	if(peer.ctx.framing == proto::websocket_t::framing_t::STREAM){
		// Признак переданных кодеку новых октетов
		bool fed = false;
		/**
		 * Разбираем кадры WebSocket из потока
		 */
		for(;;){
			// Сбрасываем размер поглощённых октетов
			peer.ctx.consumed = 0;
			// Первый проход передаёт новые октеты, дальше разбирается накопленное кодеком
			const bool parsed = (fed ? peer.codec.parse(nullptr, 0, peer.ctx) : (fed = peer.codec.parse(data, size, peer.ctx)));
			// Если кадр нарушает протокол
			if(!parsed){
				// Если кадр нарушает протокол — завершаем сессию кадром закрытия с кодом ошибки протокола
				if(peer.ctx.state == proto::websocket_t::state_t::BAD)
					// Завершаем сессию по ошибке протокола (RFC 6455 §7.1.7)
					this->drop(sid, static_cast <uint64_t> (peer.ctx.failCode));
				// Прерываем разбор за некорректным кадром
				break;
			}
			// Если кадр неполный
			if(peer.ctx.state == proto::websocket_t::state_t::INCOMPLETE)
				// Прерываем разбор до получения остальных октетов
				break;
			// Кадр закрытия завершает сессию и разбор потока
			if(!this->dispatch(sid, peer))
				// Прерываем разбор за завершением сессии
				break;
		}
	// Иначе транспорт несёт границы сообщений — каждый вызов разбирает одно сообщение
	} else {
		// Размер разбираемых октетов
		size_t left = size;
		/**
		 * Разбираем кадры WebSocket из октетов сообщения
		 */
		while(left > 0){
			// Сбрасываем размер поглощённых октетов
			peer.ctx.consumed = 0;
			// Разбираем очередной кадр кодеком клиента
			if(!peer.codec.parse(data, left, peer.ctx)){
				// Если кадр нарушает протокол — завершаем сессию кадром закрытия с кодом ошибки протокола
				if(peer.ctx.state == proto::websocket_t::state_t::BAD)
					// Завершаем сессию по ошибке протокола (RFC 6455 §7.1.7)
					this->drop(sid, static_cast <uint64_t> (peer.ctx.failCode));
				// Прерываем разбор за некорректным кадром
				break;
			}
			// Если кадр неполный
			if(peer.ctx.state == proto::websocket_t::state_t::INCOMPLETE)
				// Прерываем разбор до получения остальных октетов
				break;
			// Размер поглощённых кадром октетов
			const size_t used = peer.ctx.consumed;
			// Если кадр не поглотил октетов
			if(used == 0)
				// Прерываем разбор во избежание вечного цикла
				break;
			// Смещаем указатель за разобранный кадр
			data += used;
			// Уменьшаем остаток на размер кадра
			left -= used;
			// Кадр закрытия завершает сессию и разбор потока
			if(!this->dispatch(sid, peer))
				// Прерываем разбор за завершением сессии
				break;
		}
	}
}
/**
 * @brief Метод таймера проверки живости сессий соединения
 *
 * @param interval интервал отправки пингов в миллисекундах
 * @param waitPong время ожидания ответа на пинг в миллисекундах
 * @param sid      идентификатор потерявшей живость сессии
 * @return         признак обнаружения потерявшей живость сессии
 *
 */
bool awh::client::Websocket::Front::pinging(const uint32_t interval, const uint32_t waitPong, uint64_t & sid) noexcept {
	// Проверка живости не ведётся при отключённом интервале либо нулевом ожидании
	if((interval == 0) || (waitPong == 0))
		// Выходим из метода
		return false;
	// Текущее время в миллисекундах
	const uint64_t now = fmk::milliseconds();
	/**
	 * Перебираем активные сессии соединения
	 */
	for(auto & item : this->_streams){
		// Состояние проверяемой сессии
		peer_t & peer = item.second;
		// Проверяем только сессии, переключённые на WebSocket
		if(!peer.upgraded)
			// Переходим к следующей сессии
			continue;
		// Инициализируем контрольные точки времени при первом обращении
		if(peer.respPong == 0){
			// Запоминаем время начала контроля ответа
			peer.respPong = now;
			// Запоминаем время отсчёта интервала отправки
			peer.sendPing = now;
		}
		// Если ответ на пинг не пришёл за отведённое время - сообщаем о потере живости
		if((now - peer.respPong) >= waitPong){
			// Возвращаем идентификатор потерявшей живость сессии
			sid = item.first;
			// Сообщаем об обнаружении потерявшей живость сессии
			return true;
		}
		// Если с прошлого пинга прошло больше половины интервала - шлём очередной пинг
		if((now - peer.sendPing) > static_cast <uint64_t> (interval / 2)){
			// Очередной токен пинга
			const uint64_t token = (++this->_pingSeq);
			// Отправляем пинг с токеном
			this->ping(item.first, &token, sizeof(token));
		}
	}
	// Потерявших живость сессий не обнаружено
	return false;
}
/**
 * @brief Метод открытия состояния сессии
 *
 * @param sid     идентификатор потока, ноль для единственной сессии соединения
 * @param framing способ кадрирования транспорта
 * @return        состояние сессии
 *
 */
awh::client::Websocket::peer_t & awh::client::Websocket::Front::open(const uint64_t sid, const proto::websocket_t::framing_t framing) noexcept {
	// Создаём состояние сессии по идентификатору потока
	auto stream = this->_streams.try_emplace(sid);
	// Устанавливаем кодеку сессии объект криптографии фасада
	stream.first->second.codec.crypto(&this->_client._crypto);
	// Устанавливаем предельный размер сообщения кодека сессии
	stream.first->second.codec.maxMessage(this->_client._maxMessage);
	// Устанавливаем готовность кодека сессии к расширению permessage-deflate
	stream.first->second.codec.permessageDeflate(this->_client._permessage);
	// Устанавливаем порядок выбора подпротокола кодека сессии
	stream.first->second.codec.subprotocolClientFirst(this->_client._clientFirst);
	// Устанавливаем переиспользование контекста кодирования кодека сессии
	stream.first->second.codec.takeover(compressor::event_t::ENCODE, this->_client._encode.takeover);
	// Устанавливаем переиспользование контекста декодирования кодека сессии
	stream.first->second.codec.takeover(compressor::event_t::DECODE, this->_client._decode.takeover);
	// Устанавливаем поддержку окна кодирования в предложении кодека сессии
	stream.first->second.codec.offerWindow(compressor::event_t::ENCODE, this->_client._encode.offerWindow);
	// Устанавливаем поддержку окна декодирования в предложении кодека сессии
	stream.first->second.codec.offerWindow(compressor::event_t::DECODE, this->_client._decode.offerWindow);
	// Устанавливаем окно кодирования кодека сессии permessage-deflate
	stream.first->second.codec.windowBits(compressor::event_t::ENCODE, this->_client._encode.windowBits);
	// Устанавливаем окно декодирования кодека сессии permessage-deflate
	stream.first->second.codec.windowBits(compressor::event_t::DECODE, this->_client._decode.windowBits);
	// Устанавливаем способ кадрирования транспорта сессии
	stream.first->second.ctx.framing = framing;
	// Возвращаем состояние сессии
	return stream.first->second;
}
/**
 * @brief Метод начала обмена по протоколу фронта
 *
 * @return результат начала обмена
 *
 */
bool awh::client::Websocket::Front::start() noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Открываем единственную сессию соединения кадрированием транспорта
		peer_t & peer = this->open(0, this->_framing);
		// Рукопожатие HTTP не требуется — сессия сразу готова к кадрам
		peer.upgraded = true;
		// Если функция обратного вызова установлена
		if(this->_client._callback.is("open"))
			// Уведомляем потребителя об открытии сессии
			this->_client._callback.call <void (const uint64_t)> ("open", 0);
		// Сообщаем об успешном начале обмена
		result = true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод обработки освобождения очереди отправки соединения
 *
 * @param room объём освободившейся очереди отправки
 *
 */
void awh::client::Websocket::Front::available([[maybe_unused]] const size_t room) noexcept {
	// Ищем состояние единственной сессии соединения
	peer_t * peer = this->state(0);
	// Если сессия найдена — досылаем накопленные октеты
	if(peer != nullptr)
		// Досылаем очередь отправки сессии
		this->flush(0, *peer);
}
/**
 * @brief Метод обработки получения данных соединения
 *
 * @param buffer буфер входящих данных
 * @param size   размер буфера входящих данных
 *
 */
void awh::client::Websocket::Front::read(const uint8_t * buffer, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние единственной сессии соединения
		peer_t * peer = this->state(0);
		// Если сессия переключена и данные переданы
		if((peer != nullptr) && peer->upgraded && (buffer != nullptr) && (size > 0))
			// Разбираем кадры WebSocket из октетов соединения
			this->parse(0, *peer, buffer, size);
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
void awh::client::Websocket::Front::writable(const uint64_t sid, [[maybe_unused]] const size_t room) noexcept {
	// Ищем состояние сессии по идентификатору потока
	peer_t * peer = this->state(sid);
	// Если сессия найдена — досылаем накопленные октеты
	if(peer != nullptr)
		// Досылаем очередь отправки сессии
		this->flush(sid, * peer);
}
/**
 * @brief Метод обработки данных потока QUIC
 *
 * @param sid  идентификатор потока QUIC
 * @param data данные потока
 * @param fin  признак завершения потока
 *
 */
void awh::client::Websocket::Front::stream([[maybe_unused]] const uint64_t sid, [[maybe_unused]] const string & data, [[maybe_unused]] const bool fin) noexcept {}
/**
 * @brief Метод отправки кадра WebSocket сессии
 *
 * @param sid     идентификатор потока
 * @param opcode  код операции кадра
 * @param payload полезная нагрузка кадра
 * @param fin     признак завершающего кадра
 * @return        результат отправки кадра
 *
 */
bool awh::client::Websocket::Front::ping(const uint64_t sid, const void * buffer, const size_t size) noexcept {
	// Полезная нагрузка кадра PING
	vector <uint8_t> payload;
	// Если передана полезная нагрузка - копируем её в кадр
	if((buffer != nullptr) && (size > 0))
		// Копируем переданные октеты в полезную нагрузку кадра
		payload.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
	// Идентификатор потока для отправки кадра
	uint64_t stream = sid;
	// Для мультиплексированного соединения без явного потока берём единственную активную сессию
	if((this->state(stream) == nullptr) && (this->_streams.size() == 1))
		// Запоминаем идентификатор единственной сессии соединения
		stream = this->_streams.begin()->first;
	// Отправляем кадр PING сессии и проверяем результат
	const bool result = this->sendFrame(stream, proto::websocket_t::opcode_t::PING, payload, true);
	// Если кадр отправлен - запоминаем время отправки и токен для сверки ответа
	if(result){
		// Состояние сессии по идентификатору потока
		peer_t * peer = this->state(stream);
		// Если состояние сессии найдено
		if(peer != nullptr){
			// Запоминаем время отправленного пинга
			peer->sendPing = fmk::milliseconds();
			// Если полезная нагрузка несёт токен - запоминаем его для сверки PONG
			if(payload.size() == sizeof(uint64_t)){
				// Токен из полезной нагрузки пинга
				uint64_t token = 0;
				// Извлекаем токен пинга
				::memcpy(&token, payload.data(), sizeof(token));
				// Запоминаем токен отправленного пинга
				peer->pingToken = token;
			}
		}
	}
	// Выводим результат отправки кадра
	return result;
}
/**
 * @brief Метод завершения сессии после принятого кадра закрытия
 *
 * @param sid  идентификатор потока
 * @param code код закрытия соединения
 *
 */
void awh::client::Websocket::Front::drop([[maybe_unused]] const uint64_t sid, const uint64_t code) noexcept {
	// Соединение без мультиплексирования закрывается целиком
	this->_client.close(code, "");
}
/**
 * @brief Метод закрытия сессии кадром закрытия
 *
 * @param sid    идентификатор потока
 * @param code   код закрытия соединения
 * @param reason причина закрытия соединения
 *
 */
void awh::client::Websocket::Front::close(const uint64_t sid, const uint64_t code, string_view reason) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние сессии по идентификатору потока
		peer_t * peer = this->state(sid);
		// Если сессия найдена и переключена на WebSocket
		if((peer != nullptr) && peer->upgraded)
			// Отправляем кадр закрытия сессии
			this->sendFrame(sid, proto::websocket_t::opcode_t::CLOSE, this->closePayload(code, reason), true);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {sid, code, reason}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод отправки сообщения сессии
 *
 * @param sid    идентификатор потока
 * @param buffer буфер данных сообщения
 * @param size   размер буфера данных сообщения
 * @param text   признак текстового сообщения
 * @return       результат отправки сообщения
 *
 */
bool awh::client::Websocket::Front::send(const uint64_t sid, const void * buffer, const size_t size, const bool text) noexcept {
	// Формируем полезную нагрузку сообщения
	const vector <uint8_t> payload(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
	// Выбираем код операции по виду сообщения
	const proto::websocket_t::opcode_t opcode = text ? proto::websocket_t::opcode_t::TEXT : proto::websocket_t::opcode_t::BINARY;
	// Отправляем сообщение завершающим кадром
	return this->sendFrame(sid, opcode, payload, true);
}
/**
 * @brief Метод отправки кадра WebSocket сессии
 *
 * @param sid     идентификатор потока
 * @param opcode  код операции кадра
 * @param payload полезная нагрузка кадра
 * @param fin     признак завершающего кадра
 * @return        результат отправки кадра
 *
 */
bool awh::client::Websocket::Front::sendFrame(const uint64_t sid, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние сессии по идентификатору потока
		peer_t * peer = this->state(sid);
		// Если сессия найдена и переключена на WebSocket
		if((peer != nullptr) && peer->upgraded){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Выводим отправляемый кадр в стандартный поток вывода
				this->debugFrame("SEND MESSAGE", opcode, payload, fin);
			#endif
			// Размер собранного кадра
			size_t size = 0;
			// Буфер собранного кадра
			uint8_t * data = nullptr;
			// Устанавливаем признак завершающего кадра
			peer->ctx.frame.fin = fin;
			// Устанавливаем код операции собираемого кадра
			peer->ctx.frame.opcode = opcode;
			// Передаём полезную нагрузку кадра
			peer->ctx.frame.payload = payload;
			// Собираем маскированный кадр клиента
			if(peer->codec.buffer(&data, size, peer->ctx)){
				// Если транспорт несёт границы сообщений — запись неделима, досылка остатка недопустима
				if(peer->ctx.framing == proto::websocket_t::framing_t::MESSAGE)
					// Отправляем кадр соединению и сверяем размер отправки
					result = (this->_client.transportSend(data, size) == size);
				// Иначе кадр ставится в очередь и досылается по готовности транспорта
				else {
					// Добавляем собранный кадр в очередь отправки сессии
					peer->outgoing.insert(peer->outgoing.end(), data, data + size);
					// Досылаем очередь отправки сессии
					this->flush(sid, *peer);
					// Кадр принят к доставке
					result = true;
				}
			}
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
			log::debug("%s", __PRETTY_FUNCTION__, {sid, static_cast <uint16_t> (opcode), payload.size(), fin}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Сообщаем о неудачной отправке кадра
		result = false;
	}
	// Выводим результат
	return result;
}
/**
 * @brief Конструктор класса сервера для работы с протоколом WebSocket
 *
 * @param client  фасад клиента WebSocket
 * @param framing способ кадрирования транспорта единственной сессии
 *
 */
awh::client::Websocket::Front::Front(websocket_t & client, const proto::websocket_t::framing_t framing) noexcept :
 _flushing(false), _pingSeq(0), _client(client), _framing(framing) {}
/**
 * @brief Деструктор класса сервера для работы с протоколом WebSocket
 *
 */
awh::client::Websocket::Front::~Front() noexcept = default;

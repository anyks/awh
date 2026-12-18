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
 * @brief Реализация базового протокольного фронта соединения серверного фасада WebSocket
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
#include "../../../include/num/lexical/lexical.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "internal/front.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Вспомогательные функции серверного фронта WebSocket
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
awh::server::Websocket::peer_t * awh::server::Websocket::Front::state(const uint64_t sid) noexcept {
	// Ищем состояние сессии по идентификатору потока
	auto stream = this->_streams.find(sid);
	// Возвращаем состояние сессии либо nullptr
	return ((stream != this->_streams.end()) ? &stream->second : nullptr);
}
/**
 * @brief Метод проверки HTTP-авторизации переключения протокола
 *
 * @param peer состояние сессии
 * @return     результат проверки учётных данных
 *
 */
bool awh::server::Websocket::Front::authorize(peer_t & peer) noexcept {
	// Если схема авторизации не установлена — проверка не требуется
	if(this->_server._scheme == proto::http::auth_t::type_t::NONE)
		// Сообщаем об отсутствии требования авторизации
		return true;
	// Настраиваем авторизацию сессии выбранной схемой
	peer.authorization.type(this->_server._scheme, this->_server._hash);
	// Устанавливаем режим строгости проверки учётных данных
	peer.authorization.mode(this->_server._mode);
	// Устанавливаем название сервера вызова авторизации
	peer.authorization.realm(this->_server._realm);
	// Устанавливаем метод запроса переключения протокола
	peer.authorization.method(peer.fields.has(":method") ? peer.fields.at(":method") : "GET");
	// Устанавливаем цель запроса переключения протокола
	peer.authorization.uri(peer.fields.has(":path") ? peer.fields.at(":path") : (peer.fields.has("host") ? peer.fields.at("host") : ""));
	// Если схема авторизации — подпись HMAC
	if(this->_server._scheme == proto::http::auth_t::type_t::HMAC){
		// Добавляем покрываемый подписью компонент метода запроса
		peer.authorization.component("@method", peer.fields.has(":method") ? peer.fields.at(":method") : "GET");
		// Добавляем покрываемый подписью компонент полномочий цели
		peer.authorization.component("@authority", peer.fields.has(":authority") ? peer.fields.at(":authority") : (peer.fields.has("host") ? peer.fields.at("host") : ""));
		// Добавляем покрываемый подписью компонент пути цели
		peer.authorization.component("@path", peer.fields.has(":path") ? peer.fields.at(":path") : "");
	}
	// Передаём функции проверки учётных данных сессии
	peer.authorization.callbackCheckToken(this->_server._callbacks.checkToken);
	// Передаём функцию извлечения секретного ключа HMAC сессии
	peer.authorization.callbackExtractKey(this->_server._callbacks.extractKey);
	// Передаём функцию извлечения пароля DIGEST сессии
	peer.authorization.callbackExtractPass(this->_server._callbacks.extractPass);
	// Передаём функцию проверки пары логин/пароль BASIC сессии
	peer.authorization.callbackCheckUser(this->_server._callbacks.checkUser);
	// Если заголовок учётных данных передан — разбираем его
	if(peer.fields.has("authorization"))
		// Разбираем учётные данные клиента
		peer.authorization.parse(peer.fields.at("authorization"));
	// Если заголовок входа подписи передан — разбираем его
	if(peer.fields.has("signature-input"))
		// Разбираем вход подписи клиента
		peer.authorization.parse("Signature-Input", peer.fields.at("signature-input"));
	// Если заголовок подписи передан — разбираем его
	if(peer.fields.has("signature"))
		// Разбираем подпись клиента
		peer.authorization.parse("Signature", peer.fields.at("signature"));
	// Проверяем учётные данные сессии
	const bool checked = peer.authorization.check();
	// Выводим результат проверки учётных данных сессии
	return checked;
}
/**
 * @brief Метод проверки запроса рукопожатия WebSocket
 *
 * @param peer состояние сессии
 * @return     результат проверки запроса
 *
 */
bool awh::server::Websocket::Front::handshake(peer_t & peer) noexcept {
	// Если список разрешённых источников задан — проверяем заголовок Origin (RFC 6455 §4.2.1)
	if(!this->_server._origins.empty()){
		// Признак разрешённого источника запроса
		bool allowed = false;
		// Значение заголовка источника запроса
		const string origin = (peer.fields.has("origin") ? peer.fields.at("origin") : "");
		/**
		 * Перебираем разрешённые источники запроса
		 */
		for(const string & item : this->_server._origins){
			// Если источник запроса совпадает с разрешённым
			if((allowed = (item == origin)))
				// Прерываем перебор разрешённых источников
				break;
		}
		// Если источник запроса не разрешён — отказываем рукопожатию
		if((peer.forbidden = !allowed))
			// Сообщаем о неудачной проверке рукопожатия
			return false;
	}
	// Извлекаем ключ клиента из заголовков запроса
	peer.handshake.key = (peer.fields.has("sec-websocket-key") ? peer.fields.at("sec-websocket-key") : "");
	// Сбрасываем версию протокола перед разбором заголовка
	peer.handshake.version = 0;
	// Если заголовок версии протокола передан
	if(peer.fields.has("sec-websocket-version")){
		// Текст заголовка версии протокола
		const string & text = peer.fields.at("sec-websocket-version");
		// Разбираем версию собственным лексическим модулем
		const lexical::result_t <char> parsed = lexical::fromChars(text.data(), text.data() + text.size(), peer.handshake.version);
		// Если версия не разобрана
		if(!parsed)
			// Сбрасываем версию за некорректным заголовком
			peer.handshake.version = 0;
	}
	// Извлекаем предложенные клиентом расширения из заголовков
	peer.handshake.extensions = (peer.fields.has("sec-websocket-extensions") ? vector <string> {peer.fields.at("sec-websocket-extensions")} : vector <string> ());
	// Проверяем запрос рукопожатия кодеком серверной стороны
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
bool awh::server::Websocket::Front::dispatch(const uint64_t sid, peer_t & peer) noexcept {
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
				if(peer.ctx.frame.fin && this->_server._callback.is("message"))
					// Передаём собранное сообщение потребителю с идентификатором потока
					this->_server._callback.call <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", this->_eid, sid, peer.ctx.message.data(), peer.ctx.message.size(), peer.ctx.frame.opcode == proto::websocket_t::opcode_t::TEXT);
			} break;
			// Если кадр проверяет доступность
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::PING): {
				// Отвечаем кадром PONG с той же полезной нагрузкой
				this->sendFrame(sid, proto::websocket_t::opcode_t::PONG, peer.ctx.frame.payload, true);
				// Если функция обратного вызова установлена
				if(this->_server._callback.is("ping"))
					// Уведомляем потребителя о проверке доступности
					this->_server._callback.call <void (const event::id_t, const uint64_t, const uint8_t *, const size_t)> ("ping", this->_eid, sid, peer.ctx.frame.payload.data(), peer.ctx.frame.payload.size());
			} break;
			// Если кадр отвечает на проверку доступности
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::PONG): {
				// Если функция обратного вызова установлена
				if(this->_server._callback.is("pong"))
					// Уведомляем потребителя об ответе на проверку
					this->_server._callback.call <void (const event::id_t, const uint64_t, const uint8_t *, const size_t)> ("pong", this->_eid, sid, peer.ctx.frame.payload.data(), peer.ctx.frame.payload.size());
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
				if(this->_server._callback.is("close"))
					// Уведомляем потребителя о закрытии сессии
					this->_server._callback.call <void (const event::id_t, const uint64_t, const uint16_t)> ("close", this->_eid, sid, static_cast <uint16_t> (peer.ctx.closeCode));
				// Завершаем сессию ответным кадром закрытия
				this->drop(sid, static_cast <uint64_t> (peer.ctx.closeCode));
				// Прерываем разбор потока за кадром закрытия
				result = false;
			} break;
			// Прочие коды операций диспетчеризации не подлежат
			default:
				// Пропускаем кадр без диспетчеризации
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
void awh::server::Websocket::Front::debug(const string & banner, const string & text) noexcept {
	// Выводим заголовок направления сообщения
	std::cout << "\x1B[33m\x1B[1m^^^^^^^^^ " << banner << " ^^^^^^^^^\x1B[0m" << std::endl;
	// Выводим текст HTTP-сообщения
	std::cout << text << endl << std::flush;
}
/**
 * @brief Метод вывода ответа рукопожатия по псевдозаголовку статуса
 *
 * @param version версия HTTP протокола
 * @param fields  заголовки ответа с псевдозаголовком статуса
 *
 */
void awh::server::Websocket::Front::debugResponse(const string & version, const proto::http::headers_t & fields) noexcept {
	// Код состояния ответа
	uint16_t code = 0;
	// Получаем объект провайдера контейнера заголовков
	const proto::http::provider_t * provider = fields.provider();
	// Если ответ несёт провайдер — берём код состояния из него
	if((provider != nullptr) && (provider->direct == proto::http::direct_t::RESPONSE))
		// Код состояния из провайдера ответа
		code = static_cast <const proto::http::response_t *> (provider)->code;
	// Иначе берём код состояния из псевдозаголовка статуса
	else if(fields.has(":status"))
		// Код состояния из псевдозаголовка статуса
		code = fmk::atoi <uint16_t> (fields.at(":status"));
	// Сообщение ответа по коду состояния
	const string message = string(proto::http::statusMessage(code));
	// Выводим ответ с найденным кодом состояния
	this->debugResponse(version, code, message, fields);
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
void awh::server::Websocket::Front::debugResponse(const string & version, const uint16_t code, const string & message, const proto::http::headers_t & fields) noexcept {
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
 * @brief Метод вывода запроса рукопожатия в стандартный поток вывода
 *
 * @param version версия HTTP протокола
 * @param method  метод запроса
 * @param url     адрес запроса
 * @param fields  заголовки запроса
 *
 */
void awh::server::Websocket::Front::debugRequest(const string & version, const string & method, const string & url, const proto::http::headers_t & fields) noexcept {
	// Текст запроса для вывода
	string text = "";
	// Формируем стартовую строку запроса
	text.append(method).append(1, ' ').append(url).append(1, ' ').append(version).append("\r\n");
	/**
	 * Перебираем заголовки запроса
	 */
	for(const auto & field : fields)
		// Дописываем строку заголовка запроса
		text.append(field.name).append(": ").append(field.value).append("\r\n");
	// Выводим запрос в стандартный поток вывода
	this->debug("REQUEST", text);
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
void awh::server::Websocket::Front::debugFrame(const string & banner, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept {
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
	// Признак возможности прямого вывода полезной нагрузки
	bool printable = (!payload.empty() && (payload.size() <= 1024));
	// Текст кадра для вывода
	string text = fmk::format("opcode=%s, fin=%u, size=%llu bytes\r\n", name.c_str(), static_cast <uint32_t> (fin ? 1 : 0), static_cast <unsigned long long> (payload.size()));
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
 * @brief Метод сборки полезной нагрузки кадра закрытия
 *
 * @param code   код закрытия соединения
 * @param reason причина закрытия соединения
 * @return       полезная нагрузка кадра закрытия
 *
 */
vector <uint8_t> awh::server::Websocket::Front::closePayload(const uint64_t code, string_view reason) noexcept {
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
void awh::server::Websocket::Front::flush([[maybe_unused]] const uint64_t sid, peer_t & peer) noexcept {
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
			const size_t sent = this->_server.server_t::send(this->_eid, peer.outgoing.data(), peer.outgoing.size());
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
 * @brief Метод разбора кадров WebSocket из октетов потока
 *
 * @param sid  идентификатор потока
 * @param peer состояние сессии
 * @param data буфер разбираемых октетов
 * @param size размер буфера разбираемых октетов
 *
 */
void awh::server::Websocket::Front::parse(const uint64_t sid, peer_t & peer, const uint8_t * data, const size_t size) noexcept {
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
			// Разбираем очередной кадр кодеком сервера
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
 * @brief Метод сборки заголовков ответа рукопожатия
 *
 * @param headers заголовки ответа с провайдером response_t
 * @param sid     идентификатор потока
 * @param peer    состояние сессии
 *
 */
void awh::server::Websocket::Front::responseHeaders(proto::http::headers_t & headers, const uint64_t sid, const peer_t & peer) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * Перебираем дополнительные заголовки ответа потребителя
		 */
		for(const auto & header : this->_server._headers){
			// Псевдозаголовки задаются фасадом и в обычные заголовки не попадают
			if(header.name.empty() || (header.name.front() == ':'))
				// Переходим к следующему заголовку
				continue;
			// Служебные поля рукопожатия остаются под управлением фасада
			const bool reserved = (
				fmk::compare(header.name, "Upgrade") ||
				fmk::compare(header.name, "Connection") ||
				fmk::compare(header.name, "Sec-WebSocket-Accept") ||
				fmk::compare(header.name, "Sec-WebSocket-Protocol") ||
				fmk::compare(header.name, "Sec-WebSocket-Extensions") ||
				fmk::compare(header.name, "Content-Length") ||
				fmk::compare(header.name, "WWW-Authenticate")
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
					log::debug("WebSocket header [%s] is invalid and skipped", __PRETTY_FUNCTION__, {sid}, log::flag_t::WARNING, header.name.c_str());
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
		// Код состояния ответа из провайдера заголовков
		uint16_t code = 0;
		// Получаем объект провайдера контейнера заголовков
		const proto::http::provider_t * provider = headers.provider();
		// Если ответ несёт провайдер — берём код состояния из него
		if((provider != nullptr) && (provider->direct == proto::http::direct_t::RESPONSE))
			// Код состояния из провайдера ответа
			code = static_cast <const proto::http::response_t *> (provider)->code;
		// Дополняем ответ стандартными заголовками при их отсутствии
		static_cast <void> (headers.addDefaultHeaders());
		// Если обработчик заголовков ответа установлен — вызываем его
		if(this->_server._callback.is("headers"))
			// Передаём запрос потребителя и изменяемые заголовки ответа
			this->_server._callback.call <void (const event::id_t, const uint64_t, const uint16_t, const proto::http::headers_t &, proto::http::headers_t &)> ("headers", this->_eid, sid, code, peer.fields, headers);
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
}
/**
 * @brief Метод отправки кадра PING всем активным сессиям соединения
 *
 * @param buffer буфер полезной нагрузки кадра
 * @param size   размер буфера полезной нагрузки кадра
 * @return       результат отправки хотя бы одной сессии
 *
 */
bool awh::server::Websocket::Front::broadcast(const void * buffer, const size_t size) noexcept {
	// Результат отправки кадра хотя бы одной сессии
	bool result = false;
	/**
	 * Перебираем активные сессии соединения
	 */
	for(const auto & item : this->_streams){
		// Отправляем кадр PING только переключённым на WebSocket сессиям
		if(item.second.upgraded && this->ping(item.first, buffer, size))
			// Запоминаем успешную отправку кадра
			result = true;
	}
	// Выводим результат отправки кадра
	return result;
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
bool awh::server::Websocket::Front::pinging(const uint32_t interval, const uint32_t waitPong, uint64_t & sid) noexcept {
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
awh::server::Websocket::peer_t & awh::server::Websocket::Front::open(const uint64_t sid, const proto::websocket_t::framing_t framing) noexcept {
	// Создаём состояние сессии по идентификатору потока
	auto stream = this->_streams.try_emplace(sid);
	// Устанавливаем способ кадрирования транспорта сессии
	stream.first->second.ctx.framing = framing;
	// Настраиваем авторизацию сессии выбранной схемой
	stream.first->second.authorization.type(this->_server._scheme, this->_server._hash);
	// Устанавливаем режим строгости проверки учётных данных сессии
	stream.first->second.authorization.mode(this->_server._mode);
	// Устанавливаем название сервера вызова авторизации сессии
	stream.first->second.authorization.realm(this->_server._realm);
	// Передаём функции проверки учётных данных сессии
	stream.first->second.authorization.callbackCheckToken(this->_server._callbacks.checkToken);
	// Передаём функцию извлечения секретного ключа HMAC сессии
	stream.first->second.authorization.callbackExtractKey(this->_server._callbacks.extractKey);
	// Передаём функцию извлечения пароля DIGEST сессии
	stream.first->second.authorization.callbackExtractPass(this->_server._callbacks.extractPass);
	// Передаём функцию проверки пары логин/пароль BASIC сессии
	stream.first->second.authorization.callbackCheckUser(this->_server._callbacks.checkUser);
	// Устанавливаем кодеку сессии объект криптографии фасада
	stream.first->second.codec.crypto(&this->_server._crypto);
	// Устанавливаем предельный размер сообщения кодека сессии
	stream.first->second.codec.maxMessage(this->_server._maxMessage);
	// Устанавливаем готовность кодека сессии к расширению permessage-deflate
	stream.first->second.codec.permessageDeflate(this->_server._permessage);
	// Передаём кодеку сессии поддерживаемые подпротоколы
	stream.first->second.codec.subprotocols(this->_server._subprotocols);
	// Устанавливаем порядок выбора подпротокола кодека сессии
	stream.first->second.codec.subprotocolClientFirst(this->_server._clientFirst);
	// Устанавливаем поддержку окна кодирования в предложении кодека сессии
	stream.first->second.codec.offerWindow(compressor::event_t::ENCODE, this->_server._encode.offerWindow);
	// Устанавливаем поддержку окна декодирования в предложении кодека сессии
	stream.first->second.codec.offerWindow(compressor::event_t::DECODE, this->_server._decode.offerWindow);
	// Устанавливаем переиспользование контекста кодирования кодека сессии
	stream.first->second.codec.takeover(compressor::event_t::ENCODE, this->_server._encode.takeover);
	// Устанавливаем переиспользование контекста декодирования кодека сессии
	stream.first->second.codec.takeover(compressor::event_t::DECODE, this->_server._decode.takeover);
	// Устанавливаем окно кодирования кодека сессии permessage-deflate
	stream.first->second.codec.windowBits(compressor::event_t::ENCODE, this->_server._encode.windowBits);
	// Устанавливаем окно декодирования кодека сессии permessage-deflate
	stream.first->second.codec.windowBits(compressor::event_t::DECODE, this->_server._decode.windowBits);
	// Возвращаем состояние сессии
	return stream.first->second;
}
/**
 * @brief Метод обработки освобождения очереди отправки соединения
 *
 * @param room объём освободившейся очереди отправки
 *
 */
void awh::server::Websocket::Front::available([[maybe_unused]] const size_t room) noexcept {
	// Ищем состояние единственной сессии соединения
	peer_t * peer = this->state(0);
	// Если сессия найдена — досылаем накопленные октеты
	if(peer != nullptr)
		// Досылаем очередь отправки сессии
		this->flush(0, * peer);
}
/**
 * @brief Метод завершения сессии после принятого кадра закрытия
 *
 * @param sid  идентификатор потока
 * @param code код закрытия соединения
 *
 */
void awh::server::Websocket::Front::drop([[maybe_unused]] const uint64_t sid, const uint64_t code) noexcept {
	// Соединение без мультиплексирования закрывается целиком
	this->_server.close(this->_eid, code, "");
}
/**
 * @brief Метод обработки получения данных соединения
 *
 * @param buffer буфер входящих данных
 * @param size   размер буфера входящих данных
 *
 */
void awh::server::Websocket::Front::read(const uint8_t * buffer, const size_t size) noexcept {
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
void awh::server::Websocket::Front::writable(const uint64_t sid, [[maybe_unused]] const size_t room) noexcept {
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
void awh::server::Websocket::Front::stream([[maybe_unused]] const uint64_t sid, [[maybe_unused]] const string & data, [[maybe_unused]] const bool fin) noexcept {}
/**
 * @brief Метод отправки кадра PING сессии
 *
 * @param sid    идентификатор потока
 * @param buffer буфер полезной нагрузки кадра
 * @param size   размер буфера полезной нагрузки кадра
 * @return       результат отправки кадра
 *
 */
bool awh::server::Websocket::Front::ping(const uint64_t sid, const void * buffer, const size_t size) noexcept {
	// Полезная нагрузка кадра PING
	vector <uint8_t> payload;
	// Если передана полезная нагрузка - копируем её в кадр
	if((buffer != nullptr) && (size > 0))
		// Копируем переданные октеты в полезную нагрузку кадра
		payload.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
	// Отправляем кадр PING сессии и проверяем результат
	const bool result = this->sendFrame(sid, proto::websocket_t::opcode_t::PING, payload, true);
	// Если кадр отправлен - запоминаем время отправки и токен для сверки ответа
	if(result){
		// Состояние сессии по идентификатору потока
		peer_t * peer = this->state(sid);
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
 * @brief Метод закрытия сессии кадром закрытия
 *
 * @param sid    идентификатор потока
 * @param code   код закрытия соединения
 * @param reason причина закрытия соединения
 *
 */
void awh::server::Websocket::Front::close(const uint64_t sid, const uint64_t code, string_view reason) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние сессии по идентификатору потока
		peer_t * peer = this->state(sid);
		// Если сессия найдена и переключена на WebSocket
		if((peer != nullptr) && peer->upgraded)
			// Отправляем кадр закрытия сессии
			this->sendFrame(sid, proto::websocket_t::opcode_t::CLOSE, closePayload(code, reason), true);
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
bool awh::server::Websocket::Front::send(const uint64_t sid, const void * buffer, const size_t size, const bool text) noexcept {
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
bool awh::server::Websocket::Front::sendFrame(const uint64_t sid, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept {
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
			// Собираем немаскированный кадр сервера
			if(peer->codec.buffer(&data, size, peer->ctx)){
				// Если транспорт несёт границы сообщений — запись неделима, досылка остатка недопустима
				if(peer->ctx.framing == proto::websocket_t::framing_t::MESSAGE)
					// Отправляем кадр соединению и сверяем размер отправки
					result = (this->_server.server_t::send(this->_eid, data, size) == size);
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
 * @brief Конструктор
 *
 * @param server фасад сервера WebSocket
 * @param eid    идентификатор события соединения
 *
 */
awh::server::Websocket::Front::Front(websocket_t & server, const event::id_t eid) noexcept :
 _flushing(false), _eid(eid), _pingSeq(0), _server(server) {}
/**
 * @brief Деструктор
 *
 */
awh::server::Websocket::Front::~Front() noexcept = default;

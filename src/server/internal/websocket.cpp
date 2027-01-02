/**
 * @file websocket.cpp
 * @date 2026-12-23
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
 * @brief Реализация общего компонента Websocket-сессии серверных фасадов —
 *        разбор рукопожатия, кадров, сжатия и сборка ответов
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fmk.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/num/lexical/lexical.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "websocket.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Пространство имён анонимных помощников
 *
 */
namespace {
	/**
	 * @brief Функция разбора списка токенов через запятую
	 *
	 * @param text строка списка токенов
	 * @return     список выделенных токенов
	 *
	 */
	static __AWH_INLINE__ vector <string> __awh_ws_tokens__(const string & text) noexcept {
		// Начало очередного токена
		size_t begin = 0;
		// Список выделенных токенов
		vector <string> result;
		/**
		 * Перебираем токены строки
		 */
		for(;;){
			// Позиция ближайшего разделителя
			const size_t comma = text.find(',', begin);
			// Позиция конца очередного токена
			const size_t end = ((comma == string::npos) ? text.size() : comma);
			// Извлекаем токен подпротокола
			string token = text.substr(begin, end - begin);
			// Убираем пробелы в конце токена
			const size_t last = token.find_last_not_of(" \t");
			// Убираем пробелы в начале токена
			const size_t first = token.find_first_not_of(" \t");
			// Если токен не пустой, добавляем его
			if((first != string::npos) && (last != string::npos))
				// Добавляем выделенный токен
				result.push_back(token.substr(first, last - first + 1));
			// Если достигнут конец строки, завершаем разбор
			if(comma == string::npos)
				// Прерываем перебор
				break;
			// Переходим к следующему токену
			begin = (comma + 1);
		}
		// Возвращаем список выделенных токенов
		return result;
	}
};

/**
 * @brief Метод формирования параметров ответа на рукопожатие
 *
 * @return параметры ответа сервера
 *
 */
awh::proto::websocket_t::handshake_t awh::server::WebsocketSession::response() const noexcept {
	// Формируем параметры ответа на рукопожатие
	return this->codec.response(this->handshake);
}
/**
 * @brief Метод настройки сессии
 *
 * @param crypto       объект криптографии для выработки ключа ответа
 * @param subprotocols список поддерживаемых подпротоколов
 * @param permessage   признак поддержки permessage-deflate
 * @param maxMessage   предельный размер сообщения
 *
 */
void awh::server::WebsocketSession::configure(const crypto_t * crypto, const vector <string> & subprotocols, const bool permessage, const size_t maxMessage) noexcept {
	// Устанавливаем кодеку объект криптографии
	this->codec.crypto(crypto);
	// Устанавливаем кодеку поддерживаемые подпротоколы
	this->codec.subprotocols(subprotocols);
	// Устанавливаем кодеку предельный размер сообщения
	this->codec.maxMessage(maxMessage);
	// Устанавливаем кодеку поддержку permessage-deflate
	this->codec.permessageDeflate(permessage);
}
/**
 * @brief Метод проверки запроса рукопожатия
 *
 * @param headers   заголовки запроса переключения протокола
 * @param origins   список разрешённых источников запроса
 * @param forbidden признак отказа по неразрешённому источнику
 * @return          результат проверки запроса
 *
 */
bool awh::server::WebsocketSession::handshakeRequest(const proto::http::headers_t & headers, const vector <string> & origins, bool & forbidden) noexcept {
	// Сбрасываем признак запрета источника запроса
	forbidden = false;
	// Разбираем заголовки запроса рукопожатия
	websocketParseHandshake(headers, this->handshake);
	// Проверяем источник запроса при заданном списке разрешённых
	if(!websocketOriginAllowed(headers, origins)){
		// Помечаем запрос запрещённым по источнику
		forbidden = true;
		// Возвращаем отказ проверки запроса
		return false;
	}
	// Проверяем ключ и версию протокола кодеком серверной стороны
	return this->codec.validate(this->handshake);
}
/**
 * @brief Метод сборки кадра Websocket
 *
 * @param opcode  код операции кадра
 * @param payload полезная нагрузка кадра
 * @param fin     признак завершающего кадра
 * @param output  буфер собранного кадра
 * @return        результат сборки кадра
 *
 */
bool awh::server::WebsocketSession::frame(const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin, vector <uint8_t> & output) noexcept {
	// Собираем кадр общим помощником
	return websocketBuildFrame(this->codec, this->ctx, opcode, payload, fin, output);
}
/**
 * @brief Метод разбора кадров Websocket
 *
 * @param data    буфер входящих октетов
 * @param size    размер буфера входящих октетов
 * @param onFrame обработчик разобранного кадра
 * @param onFail  обработчик нарушения протокола
 * @return        результат разбора
 *
 */
bool awh::server::WebsocketSession::parse(const uint8_t * data, const size_t size, const function <bool ()> & onFrame, const function <void (const proto::websocket_t::close_t)> & onFail) noexcept {
	// Разбираем кадры общим помощником
	return websocketParseFrames(this->codec, this->ctx, data, size, onFrame, onFail);
}

/**
 * @brief Функция формирования заголовка согласованного расширения permessage-deflate
 *
 * @param answer параметры ответа на рукопожатие
 * @return       значение заголовка расширения либо пустая строка
 *
 */
string awh::server::websocketExtensionHeader(const proto::websocket_t::handshake_t & answer) noexcept {
	// Без согласованного сжатия заголовок не формируется
	if(!answer.permessageDeflate)
		// Возвращаем пустой заголовок
		return "";
	// Значение заголовка согласованного расширения permessage-deflate
	string agreed = "permessage-deflate";
	// Если серверу запрещён takeover в согласованных параметрах — добавляем параметр
	if(!answer.server.takeover)
		// Дописываем запрет контекста сервера в согласованное расширение
		agreed.append("; server_no_context_takeover");
	// Если клиенту запрещён takeover в согласованных параметрах — добавляем параметр
	if(!answer.client.takeover)
		// Дописываем запрет контекста клиента в согласованное расширение
		agreed.append("; client_no_context_takeover");
	// Если окно сервера согласовано — добавляем его в расширение
	if(answer.server.windowBits != 0)
		// Дописываем окно сервера в согласованное расширение
		agreed.append(fmk::format("; server_max_window_bits=%u", static_cast <unsigned> (answer.server.windowBits)));
	// Если окно клиента согласовано — добавляем его в расширение
	if(answer.client.windowBits != 0)
		// Дописываем окно клиента в согласованное расширение
		agreed.append(fmk::format("; client_max_window_bits=%u", static_cast <unsigned> (answer.client.windowBits)));
	// Возвращаем значение заголовка расширения
	return agreed;
}
/**
 * @brief Функция проверки разрешённого источника запроса
 *
 * @param headers заголовки запроса переключения протокола
 * @param origins список разрешённых источников запроса
 * @return        признак разрешённого источника
 *
 */
bool awh::server::websocketOriginAllowed(const proto::http::headers_t & headers, const vector <string> & origins) noexcept {
	// Пустой список источников отключает проверку
	if(origins.empty())
		// Разрешаем запрос
		return true;
	// Значение заголовка источника запроса
	const string origin = (headers.has("origin") ? headers.at("origin") : "");
	/**
	 * Перебираем разрешённые источники запроса
	 */
	for(const string & item : origins){
		// Если источник запроса совпадает с разрешённым
		if(item == origin)
			// Разрешаем запрос
			return true;
	}
	// Источник запроса не разрешён
	return false;
}
/**
 * @brief Функция разбора заголовков рукопожатия Websocket
 *
 * @param headers   заголовки запроса переключения протокола
 * @param handshake параметры рукопожатия запроса
 *
 */
void awh::server::websocketParseHandshake(const proto::http::headers_t & headers, proto::websocket_t::handshake_t & handshake) noexcept {
	// Сбрасываем параметры рукопожатия перед разбором
	handshake = proto::websocket_t::handshake_t();
	// Сбрасываем версию протокола перед разбором заголовка
	handshake.version = 0;
	// Извлекаем ключ клиента из заголовков запроса
	handshake.key = (headers.has("sec-websocket-key") ? headers.at("sec-websocket-key") : "");
	// Если заголовок версии протокола передан
	if(headers.has("sec-websocket-version")){
		// Текст заголовка версии протокола
		const string & text = headers.at("sec-websocket-version");
		// Разбираем версию собственным лексическим модулем
		const lexical::result_t <char> parsed = lexical::fromChars(text.data(), text.data() + text.size(), handshake.version);
		// Если версия не разобрана
		if(!parsed)
			// Сбрасываем версию за некорректным заголовком
			handshake.version = 0;
	}
	// Если заголовок расширений передан, сохраняем предложенные расширения
	if(headers.has("sec-websocket-extensions"))
		// Добавляем предложенное расширение
		handshake.extensions.push_back(headers.at("sec-websocket-extensions"));
	// Если заголовок подпротоколов передан, разбираем предложенный список
	if(headers.has("sec-websocket-protocol"))
		// Добавляем предложенные подпротоколы
		handshake.subprotocols = ::__awh_ws_tokens__(headers.at("sec-websocket-protocol"));
}
/**
 * @brief Функция сборки кадра Websocket
 *
 * @param codec   кодек серверной стороны Websocket
 * @param ctx     контекст разбора и сборки кадров
 * @param opcode  код операции кадра
 * @param payload полезная нагрузка кадра
 * @param fin     признак завершающего кадра
 * @param output  буфер собранного кадра
 * @return        результат сборки кадра
 *
 */
bool awh::server::websocketBuildFrame(const proto::websocket::server_t & codec, proto::websocket_t::ctx_t & ctx, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin, vector <uint8_t> & output) noexcept {
	// Размер собранного кадра
	size_t size = 0;
	// Буфер собранного кадра
	uint8_t * data = nullptr;
	// Устанавливаем признак завершающего кадра
	ctx.frame.fin = fin;
	// Устанавливаем код операции собираемого кадра
	ctx.frame.opcode = opcode;
	// Передаём полезную нагрузку кадра
	ctx.frame.payload = payload;
	// Собираем немаскированный кадр сервера
	if(codec.buffer(&data, size, ctx)){
		// Копируем собранный кадр в буфер вывода
		output.assign(data, data + size);
		// Возвращаем успешную сборку
		return true;
	}
	// Очищаем буфер вывода при отказе
	output.clear();
	// Возвращаем отказ сборки
	return false;
}
/**
 * @brief Функция разбора кадров Websocket
 *
 * @param codec    кодек серверной стороны Websocket
 * @param ctx      контекст разбора и сборки кадров
 * @param data     буфер входящих октетов
 * @param size     размер буфера входящих октетов
 * @param onFrame  обработчик разобранного кадра
 * @param onFail   обработчик нарушения протокола
 * @return         результат разбора
 *
 */
bool awh::server::websocketParseFrames(proto::websocket::server_t & codec, proto::websocket_t::ctx_t & ctx, const uint8_t * data, const size_t size, const function <bool ()> & onFrame, const function <void (const proto::websocket_t::close_t)> & onFail) noexcept {
	// Результат разбора
	bool result = true;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если транспорт потоковый — разбираем накопленный поток октетов
		if(ctx.framing == proto::websocket_t::framing_t::STREAM){
			// Признак переданных кодеку новых октетов
			bool fed = false;
			/**
			 * Разбираем кадры Websocket из потока
			 */
			for(;;){
				// Сбрасываем размер поглощённых октетов
				ctx.consumed = 0;
				// Первый проход передаёт новые октеты, дальше разбирается накопленное кодеком
				const bool parsed = (fed ? codec.parse(nullptr, 0, ctx) : (fed = codec.parse(data, size, ctx)));
				// Если кадр нарушает протокол - прерываем разбор
				if(!parsed){
					// При нарушении протокола уведомляем обработчик отказа
					if((ctx.state == proto::websocket_t::state_t::BAD) && (onFail != nullptr))
						// Передаём код нарушения протокола
						onFail(ctx.failCode);
					// Формируем отрицательный результат
					result = false;
					// Прерываем разбор
					break;
				}
				// Если кадр неполный - ждём остальные октеты
				if(ctx.state == proto::websocket_t::state_t::INCOMPLETE)
					// Прерываем разбор
					break;
				// Диспетчеризуем разобранный кадр
				if((onFrame != nullptr) && !onFrame()){
					// Формируем отрицательный результат
					result = false;
					// Прерываем разбор после закрытия сессии
					break;
				}
			}
		// Иначе транспорт сохраняет границы сообщений — разбираем каждое сообщение отдельно
		} else {
			// Размер оставшихся октетов сообщения
			size_t left = size;
			/**
			 * Разбираем кадры Websocket из сообщения
			 */
			while(left > 0){
				// Сбрасываем размер поглощённых октетов
				ctx.consumed = 0;
				// Разбираем очередной кадр кодеком сервера
				if(!codec.parse(data, left, ctx)){
					// При нарушении протокола уведомляем обработчик отказа
					if((ctx.state == proto::websocket_t::state_t::BAD) && (onFail != nullptr))
						// Передаём код нарушения протокола
						onFail(ctx.failCode);
					// Формируем отрицательный результат
					result = false;
					// Прерываем разбор
					break;
				}
				// Если кадр неполный - прерываем разбор
				if(ctx.state == proto::websocket_t::state_t::INCOMPLETE){
					// Формируем отрицательный результат
					result = false;
					// Прерываем разбор
					break;
				}
				// Размер поглощённых кадром октетов
				const size_t used = ctx.consumed;
				// Если кадр не поглотил октетов, прерываем разбор
				if(used == 0){
					// Формируем отрицательный результат
					result = false;
					// Прерываем разбор
					break;
				}
				// Смещаем указатель за разобранный кадр
				data += used;
				// Уменьшаем остаток на размер кадра
				left -= used;
				// Диспетчеризуем разобранный кадр
				if((onFrame != nullptr) && !onFrame()){
					// Формируем отрицательный результат
					result = false;
					// Прерываем разбор после закрытия сессии
					break;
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
			log::debug("%s", __PRETTY_FUNCTION__, {data, size}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Сообщаем об отказе разбора
		result = false;
	}
	// Возвращаем результат разбора
	return result;
}
/**
 * @brief Конструктор класса общей серверной Websocket-сессии
 *
 */
awh::server::WebsocketSession::WebsocketSession() noexcept = default;

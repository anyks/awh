/**
 * @file client.cpp
 * @date 2026-12-08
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
 * @brief Реализация клиентской стороны протокола WebSocket — маскирование исходящих кадров,
 *        выработка ключа запроса рукопожатия и проверка ключа ответа сервера
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../../include/sys/log.hpp"

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../../include/proto/websocket/client.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Метод проверки ответа сервера на рукопожатие
 *
 * @param answer параметры ответа сервера
 * @return       результат проверки ответа сервера
 *
 */
bool awh::proto::websocket::Client::validate(const handshake_t & answer) const noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ключ ответа сервера обязан совпасть с выработанным от ключа клиента
		result = (!this->_key.empty() && (answer.version == WS_VERSION) && (answer.accept == this->accept(this->_key)));
		// Если кодек не готов к расширению, но сервер его согласовал — ответ недействителен
		if(!this->_permessage && answer.permessageDeflate)
			// Сообщаем о неудачной проверке ответа сервера
			result = false;
		// Если расширение согласовано — проверяем допустимость согласованных параметров
		if(result && answer.permessageDeflate){
			// Разбираемое окно собственного предложения клиента
			uint16_t offeredServer = 0;
			// Разбираемое окно клиента собственного предложения
			uint16_t offeredClient = 0;
			// Признак наличия некорректного элемента собственного предложения
			bool invalid = false;
			// Признак поддержки окна клиента в собственном предложении
			bool offeredClientWindow = false;
			// Признак запрета контекста сервера в собственном предложении
			bool offeredServerNoTakeover = false;
			// Признак запрета контекста клиента в собственном предложении
			bool offeredClientNoTakeover = false;
			// Разбираем собственное предложение расширения для сверки ответа
			static_cast <void> (this->parseDeflate(this->offerDeflate(), false, offeredServer, offeredServerNoTakeover, offeredClient, offeredClientNoTakeover, offeredClientWindow, invalid));
			// Серверное окно допустимо только в предложенном клиентом диапазоне
			if((answer.server.windowBits != 0) && ((answer.server.windowBits < 8) || (answer.server.windowBits > 15) || ((offeredServer != 0) && (answer.server.windowBits > offeredServer))))
				// Сообщаем о неудачной проверке ответа сервера
				result = false;
			// Клиентское окно допустимо только при поддержке параметра в предложении
			if((answer.client.windowBits != 0) && !offeredClientWindow)
				// Сообщаем о неудачной проверке ответа сервера
				result = false;
			// Клиентское окно обязано быть в диапазоне протокола
			if((answer.client.windowBits != 0) && ((answer.client.windowBits < 8) || (answer.client.windowBits > 15)))
				// Сообщаем о неудачной проверке ответа сервера
				result = false;
			// Окно кодирования 8 наш компрессор не поддерживает — конфигурация ответа недопустима
			if(answer.client.windowBits == 8)
				// Сообщаем о неудачной проверке ответа сервера
				result = false;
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
			log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Сообщаем о неудачной проверке
		result = false;
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод разбора входящих данных
 *
 * @param buffer бинарный буфер входящих данных
 * @param size   размер бинарного буфера входящих данных
 * @param ctx    объект для извлечения параметров кадра
 * @return       результат разбора входящих данных
 *
 */
bool awh::proto::websocket::Client::parse(const void * buffer, const size_t size, ctx_t & ctx) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Клиент принимает кадры сервера без маскирования
		ctx.role = role_t::CLIENT;
		// Разбираем кадр общим кодеком протокола
		result = this->decodeFrame(buffer, size, ctx);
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
		// Сообщаем о неудачном разборе
		result = false;
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод извлечения буфера кадра
 *
 * @param buffer указатель на буфер для извлечения данных
 * @param size   ссылка на размер буфера для извлечения данных
 * @param ctx    объект для установки параметров кадра
 * @return       результат извлечения данных в буфер
 *
 */
bool awh::proto::websocket::Client::buffer(uint8_t ** buffer, size_t & size, ctx_t & ctx) const noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Клиент маскирует исходящие кадры
		ctx.role = role_t::CLIENT;
		// Собираем кадр общим кодеком протокола
		result = this->encodeFrame(buffer, size, ctx);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Сообщаем о неудачной сборке
		result = false;
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод формирования параметров запроса рукопожатия
 *
 * @param subprotocols список предложенных подпротоколов
 * @param extensions   список предложенных расширений
 * @return             параметры запроса рукопожатия
 *
 */
awh::proto::websocket_t::handshake_t awh::proto::websocket::Client::request(const vector <string> & subprotocols, const vector <string> & extensions) noexcept {
	// Результат работы функции
	handshake_t result;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Вырабатываем случайный ключ рукопожатия
		this->_key = this->key();
		// Передаём выработанный ключ в параметры запроса
		result.key = this->_key;
		// Устанавливаем версию протокола WebSocket
		result.version = WS_VERSION;
		// Передаём предложенные расширения
		result.extensions = extensions;
		// Передаём предложенные подпротоколы
		result.subprotocols = subprotocols;
		// Если кодек готов к permessage-deflate — добавляем предложение расширения
		if(this->_permessage)
			// Добавляем предложение permessage-deflate в параметры запроса
			result.extensions.push_back(this->offerDeflate());
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {subprotocols.size(), extensions.size()}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Сбрасываем ключ за неудачной выработкой
		this->_key = "";
	}
	// Выводим результат
	return result;
}
/**
 * @brief Конструктор структуры для управления состоянием ICMP-клиента
 *
 */
awh::proto::websocket::Client::Client() noexcept : _key{""} {}
/**
 * @brief Деструктор структуры для управления состоянием NTP-клиента
 *
 */
awh::proto::websocket::Client::~Client() noexcept = default;

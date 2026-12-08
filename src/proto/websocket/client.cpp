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
#include <sys/log.hpp>

/**
 * Подключаем заголовочный файл модуля
 */
#include <proto/websocket/client.hpp>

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
		// Передаём предложенные подпротоколы
		result.subprotocols = subprotocols;
		// Передаём предложенные расширения
		result.extensions = extensions;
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
 * @brief Конструктор
 *
 */
awh::proto::websocket::Client::Client() noexcept : _key{""} {}
/**
 * @brief Деструктор
 *
 */
awh::proto::websocket::Client::~Client() noexcept = default;

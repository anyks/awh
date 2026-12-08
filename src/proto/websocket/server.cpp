/**
 * @file server.cpp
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
 * @brief Реализация серверной стороны протокола WebSocket — приём немаскированных кадров,
 *        проверка запроса клиента, выработка ключа ответа и выбор подпротокола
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
#include <proto/websocket/server.hpp>

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Метод проверки запроса клиента на рукопожатие
 *
 * @param request параметры запроса клиента
 * @return        результат проверки запроса клиента
 *
 */
bool awh::proto::websocket::Server::validate(const handshake_t & request) const noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Запрос обязан нести ключ и версию протокола WebSocket
		result = (!request.key.empty() && (request.version == WS_VERSION));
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
 * @brief Метод формирования параметров ответа на рукопожатие
 *
 * @param request параметры запроса клиента
 * @return        параметры ответа сервера
 *
 */
awh::proto::websocket_t::handshake_t awh::proto::websocket::Server::response(const handshake_t & request) const noexcept {
	// Результат работы функции
	handshake_t result;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Вырабатываем ключ ответа от ключа клиента
		result.accept = this->accept(request.key);
		// Устанавливаем версию протокола WebSocket
		result.version = WS_VERSION;
		/**
		 * Выбираем первый поддерживаемый подпротокол из предложенных
		 */
		for(const string & offered : request.subprotocols){
			/**
			 * Сличаем предложенный подпротокол с поддерживаемыми
			 */
			for(const string & supported : this->_subprotocols){
				// Если предложенный подпротокол поддерживается сервером
				if(offered == supported){
					// Фиксируем выбранный подпротокол
					result.protocol = offered;
					// Прерываем перебор поддерживаемых
					break;
				}
			}
			// Если подпротокол уже выбран
			if(!result.protocol.empty())
				// Прерываем перебор предложенных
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
			log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Сбрасываем ключ ответа за неудачной выработкой
		result.accept = "";
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод установки поддерживаемых подпротоколов
 *
 * @param subprotocols список поддерживаемых подпротоколов
 *
 */
void awh::proto::websocket::Server::subprotocols(const vector <string> & subprotocols) noexcept {
	// Запоминаем список поддерживаемых подпротоколов
	this->_subprotocols = subprotocols;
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
bool awh::proto::websocket::Server::parse(const void * buffer, const size_t size, ctx_t & ctx) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Сервер принимает маскированные кадры клиента
		ctx.role = role_t::SERVER;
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
bool awh::proto::websocket::Server::buffer(uint8_t ** buffer, size_t & size, ctx_t & ctx) const noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Сервер не маскирует исходящие кадры
		ctx.role = role_t::SERVER;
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
 * @brief Конструктор
 *
 */
awh::proto::websocket::Server::Server() noexcept = default;
/**
 * @brief Деструктор
 *
 */
awh::proto::websocket::Server::~Server() noexcept = default;

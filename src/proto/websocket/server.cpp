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
#include "../../../include/sys/log.hpp"

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../../include/proto/websocket/server.hpp"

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
		// Запрос обязан нести корректный ключ и версию протокола WebSocket
		result = (websocket_t::keyValid(request.key) && (request.version == WS_VERSION));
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
		// Устанавливаем версию протокола WebSocket
		result.version = WS_VERSION;
		// Вырабатываем ключ ответа от ключа клиента
		result.accept = this->accept(request.key);
		// Если кодек готов к permessage-deflate — разбираем предложение клиента
		if(this->_permessage){
			/**
			 * Перебираем предложенные клиентом расширения для согласования
			 */
			for(const string & offered : request.extensions){
				// Разбираемое окно сервера предложения клиента
				uint16_t serverBits = 0;
				// Разбираемое окно клиента предложения клиента
				uint16_t clientBits = 0;
				// Признак наличия некорректного элемента предложения клиента
				bool invalid = false;
				// Признак запрета контекста сервера в предложении клиента
				bool serverNoTakeover = false;
				// Признак запрета контекста клиента в предложении клиента
				bool clientNoTakeoverHint = false;
				// Признак поддержки окна клиента в предложении клиента
				bool clientWindowSupported = false;
				// Если предложение является корректным permessage-deflate — согласуем расширение
				if(this->parseDeflate(offered, false, serverBits, serverNoTakeover, clientBits, clientNoTakeoverHint, clientWindowSupported, invalid)){
					// Если окно сервера выходит за пределы протокола либо не поддерживается компрессором — отклоняем предложение
					if((serverBits != 0) && ((serverBits < 9) || (serverBits > 15)))
						// Переходим к следующему предложенному расширению
						continue;
					// Если окно клиента выходит за пределы протокола — отклоняем предложение
					if((clientBits != 0) && ((clientBits < 8) || (clientBits > 15)))
						// Переходим к следующему предложенному расширению
						continue;
					// Фиксируем согласованное расширение в параметрах ответа
					result.permessageDeflate = true;
					// Фиксируем переиспользование контекста сервера с учётом запрета клиента
					result.server.takeover = (this->_encode.takeover && !serverNoTakeover);
					// Фиксируем окно сервера не больше предложенного клиентом и собственного предела
					result.server.windowBits = ((serverBits != 0) && (this->_encode.windowBits != 0) ? ((serverBits < this->_encode.windowBits) ? serverBits : this->_encode.windowBits) : ((serverBits != 0) ? serverBits : this->_encode.windowBits));
					// Фиксируем переиспользование контекста клиента по собственному решению сервера
					result.client.takeover = this->_decode.takeover;
					// Фиксируем окно клиента только при поддержке параметра клиентом
					result.client.windowBits = (clientWindowSupported ? ((clientBits != 0) && (this->_decode.windowBits != 0) ? ((clientBits < this->_decode.windowBits) ? clientBits : this->_decode.windowBits) : ((clientBits != 0) ? clientBits : this->_decode.windowBits)) : 0);
					// Применяем согласованное переиспользование контекста к декодированию сервера
					const_cast <server_t &> (* this).takeover(compressor::event_t::DECODE, result.client.takeover);
					// Применяем согласованное переиспользование контекста к кодированию сервера
					const_cast <server_t &> (* this).takeover(compressor::event_t::ENCODE, result.server.takeover);
					// Применяем согласованное окно к кодированию сервера
					const_cast <server_t &> (* this).windowBits(compressor::event_t::ENCODE, result.server.windowBits);
					// Прерываем перебор предложенных расширений
					break;
				}
			}
		}
		// Если подпротокол выбирается по порядку предложения клиента
		if(this->_clientFirst){
			/**
			 * Перебираем предложенные клиентом подпротоколы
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
		// Иначе подпротокол выбирается по порядку поддерживаемых сервером
		} else {
			/**
			 * Перебираем поддерживаемые сервером подпротоколы
			 */
			for(const string & supported : this->_subprotocols){
				/**
				 * Сличаем поддерживаемый подпротокол с предложенными
				 */
				for(const string & offered : request.subprotocols){
					// Если поддерживаемый подпротокол предложен клиентом
					if(offered == supported){
						// Фиксируем выбранный подпротокол
						result.protocol = supported;
						// Прерываем перебор предложенных
						break;
					}
				}
				// Если подпротокол уже выбран
				if(!result.protocol.empty())
					// Прерываем перебор поддерживаемых
					break;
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
 * @brief Конструктор класса "Server"
 *
 */
awh::proto::websocket::Server::Server() noexcept = default;
/**
 * @brief Деструктор класса "Server"
 *
 */
awh::proto::websocket::Server::~Server() noexcept = default;

/**
 * @file server.hpp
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
 * \~russian
 * @brief Заголовочный файл серверной стороны протокола WebSocket — класс Server_Websocket,
 *        не маскирующий исходящие кадры, проверяющий запрос клиента и вырабатывающий ключ ответа
 *
 * \~english
 * @brief Header file of the server side of the WebSocket protocol — the Server_Websocket class,
 *        which does not mask the outgoing frames, checks the request of the client and generates the key of the answer
 *
 * \~
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Экранируем повторную инициализацию модуля
 */
#pragma once

/**
 * Подключаем заголовочный файл проекта
 */
#include "websocket.hpp"

/**
 * \~russian
 * @brief основное пространство имён
 *
 * \~english
 * @brief main namespace
 *
 * \~
 */
namespace awh {
	/**
	 * Используем стандартное пространство имён
	 */
	using namespace std;

	/**
	 * \~russian
	 * @brief Пространство имён протоколов
	 *
	 * \~english
	 * @brief Protocols namespace
	 *
	 * \~
	 */
	namespace proto {
		/**
		 * \~russian
		 * @brief Пространство имён протокола Websocket
		 *
		 * \~english
		 * @brief Namespace of the Websocket protocol
		 *
		 * \~
		 */
		namespace websocket {
			/**
			 * \~russian
			 * @brief Класс сервера для работы с протоколом WebSocket
			 *
			 * \~english
			 * @brief Server class for working with the WebSocket protocol
			 *
			 * \~
			 */
			typedef class __AWH_SHARED_EXPORT__ Server : public websocket_t {
				private:
					// Список поддерживаемых сервером подпротоколов
					vector <string> _subprotocols;
				public:
					/**
					 * \~russian
					 * @brief Метод проверки запроса клиента на рукопожатие
					 *
					 * @param request параметры запроса клиента
					 * @return        результат проверки запроса клиента
					 *
					 * \~english
					 * @brief Method of the checking of the request of the client to the handshake
					 *
					 * @param request parameters of the request of the client
					 * @return        result of the checking of the request of the client
					 *
					 * \~
					 */
					bool validate(const handshake_t & request) const noexcept;
					/**
					 * \~russian
					 * @brief Метод формирования параметров ответа на рукопожатие
					 *
					 * @param request параметры запроса клиента
					 * @return        параметры ответа сервера
					 *
					 * \~english
					 * @brief Method of the forming of the parameters of the answer to the handshake
					 *
					 * @param request parameters of the request of the client
					 * @return        parameters of the answer of the server
					 *
					 * \~
					 */
					handshake_t response(const handshake_t & request) const noexcept;
					/**
					 * \~russian
					 * @brief Метод установки поддерживаемых подпротоколов
					 *
					 * @param subprotocols список поддерживаемых подпротоколов
					 *
					 * \~english
					 * @brief Method of setting the supported subprotocols
					 *
					 * @param subprotocols list of the supported subprotocols
					 *
					 * \~
					 */
					void subprotocols(const vector <string> & subprotocols) noexcept;
				public:
					/**
					 * \~russian
					 * @brief Метод разбора входящих данных
					 *
					 * @param buffer бинарный буфер входящих данных
					 * @param size   размер бинарного буфера входящих данных
					 * @param ctx    объект для извлечения параметров кадра
					 * @return       результат разбора входящих данных
					 *
					 * \~english
					 * @brief Method of the parsing of the incoming data
					 *
					 * @param buffer binary buffer of the incoming data
					 * @param size   size of the binary buffer of the incoming data
					 * @param ctx    object for extracting the parameters of the frame
					 * @return       result of the parsing of the incoming data
					 *
					 * \~
					 */
					bool parse(const void * buffer, const size_t size, ctx_t & ctx) noexcept override;
					/**
					 * \~russian
					 * @brief Метод извлечения буфера кадра
					 *
					 * @param buffer указатель на буфер для извлечения данных
					 * @param size   ссылка на размер буфера для извлечения данных
					 * @param ctx    объект для установки параметров кадра
					 * @return       результат извлечения данных в буфер
					 *
					 * \~english
					 * @brief Method of extracting the buffer of a frame
					 *
					 * @param buffer pointer to the buffer for extracting the data
					 * @param size   reference to the size of the buffer for extracting the data
					 * @param ctx    object for setting the parameters of the frame
					 * @return       result of the extracting of the data into the buffer
					 *
					 * \~
					 */
					bool buffer(uint8_t ** buffer, size_t & size, ctx_t & ctx) const noexcept override;
				public:
					/**
					 * \~russian
					 * @brief Конструктор класса Пространство имён протокола Websocket
					 *
					 * \~english
					 * @brief Constructor of the class
					 *
					 * \~
					 */
					explicit Server() noexcept;
					/**
					 * \~russian
					 * @brief Деструктор класса Пространство имён протокола Websocket
					 *
					 * \~english
					 * @brief Destructor of the class
					 *
					 * \~
					 */
					virtual ~Server() noexcept override;
			} server_t;
		};
	};
};

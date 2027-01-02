/**
 * @file client.hpp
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
 * @brief Заголовочный файл клиентской стороны протокола WebSocket — класс Client_Websocket,
 *        маскирующий исходящие кадры, вырабатывающий ключ рукопожатия и проверяющий ключ ответа сервера
 *
 * \~english
 * @brief Header file of the client side of the WebSocket protocol — the Client_Websocket class,
 *        which masks the outgoing frames, generates the key of the handshake and checks the key of the answer of the server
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
			 * @brief Класс клиента для работы с протоколом WebSocket
			 *
			 * \~english
			 * @brief Client class for working with the WebSocket protocol
			 *
			 * \~
			 */
			typedef class __AWH_SHARED_EXPORT__ Client : public websocket_t {
				private:
					// Ключ рукопожатия, вырабатываемый клиентом
					string _key;
				public:
					/**
					 * \~russian
					 * @brief Метод проверки ответа сервера на рукопожатие
					 *
					 * @param answer параметры ответа сервера
					 * @return       результат проверки ответа сервера
					 *
					 * \~english
					 * @brief Method of the checking of the answer of the server to the handshake
					 *
					 * @param answer parameters of the answer of the server
					 * @return       result of the checking of the answer of the server
					 *
					 * \~
					 */
					bool validate(const handshake_t & answer) const noexcept;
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
					 * @brief Метод формирования параметров запроса рукопожатия
					 *
					 * @param subprotocols список предложенных подпротоколов
					 * @param extensions   список предложенных расширений
					 * @return             параметры запроса рукопожатия
					 *
					 * \~english
					 * @brief Method of the forming of the parameters of the request of the handshake
					 *
					 * @param subprotocols list of the offered subprotocols
					 * @param extensions   list of the offered extensions
					 * @return             parameters of the request of the handshake
					 *
					 * \~
					 */
					handshake_t request(const vector <string> & subprotocols, const vector <string> & extensions) noexcept;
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
					explicit Client() noexcept;
					/**
					 * \~russian
					 * @brief Деструктор класса Пространство имён протокола Websocket
					 *
					 * \~english
					 * @brief Destructor of the class
					 *
					 * \~
					 */
					virtual ~Client() noexcept override;
			} client_t;
		};
	};
};

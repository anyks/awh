/**
 * @file websocket.hpp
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
 * @brief Внутренний компонент Websocket-сессии серверных фасадов — общий разбор рукопожатия,
 *        кадров, сжатия и сборки ответов для server::Websocket и server::Awh
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Защита от повторного включения заголовка
 */
#pragma once

/**
 * Стандартные заголовочные файлы
 */
#include <string>
#include <vector>
#include <functional>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/proto/http/headers.hpp"
#include "../../../include/proto/websocket/server.hpp"

/**
 * \~russian
 * @brief Основное пространство имён
 *
 * \~english
 * @brief Main namespace
 *
 * \~
 */
namespace awh {
	/**
	 * Используем стандартное пространство имён
	 */
	using namespace std;

	/**
	 * @brief Пространство имён серверных фасадов
	 *
	 */
	namespace server {
		/**
		 * @brief Класс общей серверной Websocket-сессии
		 *
		 * @details Хранит кодек, контекст разбора и параметры рукопожатия сессии.
		 *          Используется единым сервером и разделяет разбор кадров и
		 *          формирование ответа с сервером Websocket.
		 *
		 */
		typedef class WebsocketSession {
			public:
				// Контекст разбора и сборки кадров
				proto::websocket_t::ctx_t ctx;
				// Кодек серверной стороны Websocket
				proto::websocket::server_t codec;
				// Параметры рукопожатия запроса
				proto::websocket_t::handshake_t handshake;
			public:
				/**
				 * @brief Метод формирования параметров ответа на рукопожатие
				 *
				 * @return параметры ответа сервера
				 *
				 */
				proto::websocket_t::handshake_t response() const noexcept;
			public:
				/**
				 * @brief Метод настройки сессии
				 *
				 * @param crypto       объект криптографии для выработки ключа ответа
				 * @param subprotocols список поддерживаемых подпротоколов
				 * @param permessage   признак поддержки permessage-deflate
				 * @param maxMessage   предельный размер сообщения
				 *
				 */
				void configure(const crypto_t * crypto, const vector <string> & subprotocols, const bool permessage, const size_t maxMessage) noexcept;
			public:
				/**
				 * @brief Метод проверки запроса рукопожатия
				 *
				 * @param headers  заголовки запроса переключения протокола
				 * @param origins  список разрешённых источников запроса
				 * @param forbidden признак отказа по неразрешённому источнику
				 * @return         результат проверки запроса
				 *
				 */
				bool handshakeRequest(const proto::http::headers_t & headers, const vector <string> & origins, bool & forbidden) noexcept;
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
				bool frame(const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin, vector <uint8_t> & output) noexcept;
				/**
				 * @brief Метод разбора кадров Websocket
				 *
				 * @param data     буфер входящих октетов
				 * @param size     размер буфера входящих октетов
				 * @param onFrame  обработчик разобранного кадра
				 * @param onFail   обработчик нарушения протокола
				 * @return         результат разбора
				 *
				 */
				bool parse(const uint8_t * data, const size_t size, const function <bool ()> & onFrame, const function <void (const proto::websocket_t::close_t)> & onFail) noexcept;
			public:
				/**
				 * @brief Конструктор класса Пространство имён серверных фасадов
				 *
				 */
				explicit WebsocketSession() noexcept;
		} ws_session_t;

		/**
		 * @brief Функция формирования заголовка согласованного расширения permessage-deflate
		 *
		 * @param answer параметры ответа на рукопожатие
		 * @return       значение заголовка расширения либо пустая строка
		 *
		 */
		__AWH_SHARED_EXPORT__ string websocketExtensionHeader(const proto::websocket_t::handshake_t & answer) noexcept;
		/**
		 * @brief Функция проверки разрешённого источника запроса
		 *
		 * @param headers заголовки запроса переключения протокола
		 * @param origins список разрешённых источников запроса
		 * @return        признак разрешённого источника
		 *
		 */
		__AWH_SHARED_EXPORT__ bool websocketOriginAllowed(const proto::http::headers_t & headers, const vector <string> & origins) noexcept;
		/**
		 * @brief Функция разбора заголовков рукопожатия Websocket
		 *
		 * @param headers   заголовки запроса переключения протокола
		 * @param handshake параметры рукопожатия запроса
		 *
		 */
		__AWH_SHARED_EXPORT__ void websocketParseHandshake(const proto::http::headers_t & headers, proto::websocket_t::handshake_t & handshake) noexcept;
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
		__AWH_SHARED_EXPORT__ bool websocketBuildFrame(const proto::websocket::server_t & codec, proto::websocket_t::ctx_t & ctx, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin, vector <uint8_t> & output) noexcept;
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
		__AWH_SHARED_EXPORT__ bool websocketParseFrames(proto::websocket::server_t & codec, proto::websocket_t::ctx_t & ctx, const uint8_t * data, const size_t size, const function <bool ()> & onFrame, const function <void (const proto::websocket_t::close_t)> & onFail) noexcept;
	};
};

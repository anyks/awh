/**
 * @file common.hpp
 * @date 2026-12-02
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
 * @brief Общие средства примеров сервера HTTP-прокси — запуск HTTP/1.1,
 *        HTTP/2 и HTTP/3 в режимах CONNECT и FORWARD
 *
 * @copyright Copyright © 2026
 *
 */

#pragma once

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../../include/sys/fmk.hpp"
#include "../../../../include/sys/log.hpp"
#include "../../../../include/server/http/proxy.hpp"

/**
 * @brief Пространство имён примеров
 *
 */
namespace sample {
	/**
	 * Используем пространство имён AWH
	 */
	using namespace awh;

	/**
	 * @brief Пространство имён примеров сервера
	 *
	 */
	namespace server {
		/**
		 * @brief Пространство имён примеров сервера HTTP-прокси
		 *
		 */
		namespace proxy {
			/**
			 * @brief Режим демонстрации сервера HTTP-прокси
			 *
			 */
			enum class mode_t : uint8_t {
				CONNECT = 0x00, // Туннель CONNECT к целевому узлу
				FORWARD = 0x01  // Пересылка запросов в absolute-form
			};
			/**
			 * @brief Функция запуска примера HTTP/1.1 без транспортного шифрования
			 *
			 * @param mode   режим демонстрации
			 * @param port   порт прослушивания прокси
			 * @param listen протокол транспорта приёма клиентов (TCP либо SCTP)
			 * @param target протокол транспорта исходящих соединений к целевым узлам (TCP либо SCTP)
			 * @return       код выхода из приложения
			 *
			 */
			int32_t http(const mode_t mode, const uint16_t port, const event::protocol_t listen = event::protocol_t::TCP, const event::protocol_t target = event::protocol_t::TCP) noexcept;
			/**
			 * @brief Функция запуска примера HTTP/2 поверх TLS
			 *
			 * @param mode   режим демонстрации
			 * @param port   порт прослушивания прокси
			 * @param cert   путь к сертификату сервера
			 * @param key    путь к приватному ключу сервера
			 * @param listen протокол транспорта приёма клиентов (TCP либо SCTP)
			 * @param target протокол транспорта исходящих соединений к целевым узлам (TCP либо SCTP)
			 * @return       код выхода из приложения
			 *
			 */
			int32_t http2(const mode_t mode, const uint16_t port, const string & cert, const string & key, const event::protocol_t listen = event::protocol_t::TCP, const event::protocol_t target = event::protocol_t::TCP) noexcept;
			/**
			 * @brief Функция запуска примера HTTP/3 поверх QUIC
			 *
			 * @param mode режим демонстрации
			 * @param port порт прослушивания прокси
			 * @param cert путь к сертификату сервера
			 * @param key  путь к приватному ключу сервера
			 * @return     код выхода из приложения
			 *
			 */
			int32_t http3(const mode_t mode, const uint16_t port, const string & cert, const string & key) noexcept;
			/**
			 * @brief Функция запуска примера HTTP/3 поверх SCTP SOCK_SEQPACKET
			 *
			 * @param mode   режим демонстрации
			 * @param port   порт прослушивания прокси
			 * @param target протокол транспорта исходящих соединений к целевым узлам (TCP либо SCTP)
			 * @return       код выхода из приложения
			 *
			 */
			int32_t http3sctp(const mode_t mode, const uint16_t port, const event::protocol_t target = event::protocol_t::TCP) noexcept;
		};
	};
};

/**
 * @file common.hpp
 * @date 2026-12-03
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
 * @brief Общие средства примеров клиента HTTP-прокси — HTTP/1.1, HTTP/2 и HTTP/3
 *
 * @copyright Copyright © 2026
 *
 */

#pragma once

#include "../../../../include/sys/fmk.hpp"
#include "../../../../include/client/http/proxy.hpp"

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
	 * @brief Пространство имён примеров клиента
	 *
	 */
	namespace client {
		/**
		 * @brief Пространство имён примеров клиента HTTP-прокси
		 *
		 */
		namespace proxy {
			/**
			 * @brief Функция запуска примера клиента HTTP-прокси
			 *
			 * @param version   версия HTTP
			 * @param mode      режим работы прокси
			 * @param targetTLS признак защиты TLS к целевому хосту поверх туннеля
			 * @param argc      количество аргументов командной строки
			 * @param argv      аргументы командной строки
			 * @param transport протокол транспорта до прокси (TCP либо SCTP)
			 * @return          код выхода из приложения
			 *
			 */
			int32_t run(const awh::proto::http::version_t version, const awh::proto::http::proxy::client_t::mode_t mode, const bool targetTLS, const int32_t argc, char ** argv, const awh::event::protocol_t transport = awh::event::protocol_t::TCP) noexcept;
		};
	};
};

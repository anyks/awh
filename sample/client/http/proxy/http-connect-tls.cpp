/**
 * @file http-connect-tls.cpp
 * @date 2026-12-04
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
 * @brief Пример клиента HTTP-прокси HTTP/1.1 в режиме CONNECT с TLS к целевому хосту поверх туннеля
 *
 * @copyright Copyright © 2026
 *
 */

#include "common.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * @brief Функция главного входа в приложение
 *
 * @param argc количество аргументов командной строки
 * @param argv аргументы командной строки
 * @return код выхода из приложения
 *
 */
int32_t main(int32_t argc, char ** argv){
	// Заводим модуль ядра первым делом
	fmk::initialize();
	// Запускаем пример клиента HTTP/1.1 в режиме CONNECT с TLS к целевому хосту
	return sample::client::proxy::run(awh::proto::http::version_t::HTTP1_1, awh::proto::http::proxy::client_t::mode_t::TUNNEL, true, argc, argv);
}

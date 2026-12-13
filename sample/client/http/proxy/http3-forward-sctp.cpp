/**
 * @file http3-forward-sctp.cpp
 * @date 2026-12-13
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
 * @brief Пример клиента HTTP-прокси HTTP/3 в режиме FORWARD поверх SCTP SOCK_SEQPACKET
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
 * @return     код выхода из приложения
 *
 */
int32_t main(int32_t argc, char ** argv){
	// Заводим модуль ядра первым делом
	fmk::initialize();
	// Запускаем пример клиента HTTP/3 в режиме FORWARD поверх SCTP SOCK_SEQPACKET
	return sample::client::proxy::run(proto::http::version_t::HTTP3, proto::http::proxy::client_t::mode_t::FORWARD, false, argc, argv, event::protocol_t::SCTP);
}

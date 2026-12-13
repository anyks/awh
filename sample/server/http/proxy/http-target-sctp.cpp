/**
 * @file http-target-sctp.cpp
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
 * @brief Пример сервера HTTP-прокси HTTP/1.1 в режиме CONNECT с исходящими соединениями к целевым узлам поверх SCTP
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
 * @brief Функция main — главная функция приложения
 *
 * @return код выхода из приложения
 *
 */
int32_t main(){
	/**
	 * @brief Заводим модуль ядра первым делом
	 *
	 * @note Заведение захватывает выдачу памяти процесса и обязательно идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 *
	 */
	fmk::initialize();
	// Запускаем пример сервера HTTP-прокси с исходящими соединениями к целевым узлам поверх SCTP
	return sample::server::proxy::http(sample::server::proxy::mode_t::CONNECT, 3128, event::protocol_t::TCP, event::protocol_t::SCTP);
}

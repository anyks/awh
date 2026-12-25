/**
 * @file web.cpp
 * @date 2026-12-25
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
 * @brief Пример работы единого сервера AWH в HTTP-режимах на всех транспортах —
 *        приём HTTP-запросов, синхронные методы и режим только HTTP (loopback)
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем общие средства примеров единого AWH
 */
#include "../../awh/common.hpp"

/**
 * @brief Точка входа демонстрации HTTP-режимов единого сервера AWH
 *
 * @return код завершения работы
 *
 */
int32_t main() noexcept {
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Возвращаем итог выполнения демонстраций серверного HTTP
	return (awhdemo::run(awhdemo::serverWebCases()) ? EXIT_SUCCESS : EXIT_FAILURE);
}

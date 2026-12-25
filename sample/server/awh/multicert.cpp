/**
 * @file multicert.cpp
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
 * @brief Пример работы единого сервера AWH с MULTICERT — выбор сертификата
 *        по SNI для HTTP и Websocket поверх TLS (loopback)
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем общие средства примеров единого AWH
 */
#include "../../awh/common.hpp"

/**
 * @brief Точка входа демонстрации MULTICERT единого сервера AWH
 *
 * @return код завершения работы
 *
 */
int32_t main() noexcept {
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Возвращаем итог выполнения демонстраций MULTICERT
	return (awhdemo::run(awhdemo::multicertCases()) ? EXIT_SUCCESS : EXIT_FAILURE);
}

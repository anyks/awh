/**
 * @file stream.cpp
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
 * @brief Пример потоковой отправки HTTP единым сервером AWH — заголовки, части
 *        тела и трейлеры запроса и ответа поверх всех транспортов (loopback)
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем общие средства примеров единого AWH
 */
#include "../../awh/common.hpp"

/**
 * @brief Точка входа демонстрации потоковой отправки единого сервера AWH
 *
 * @return код завершения работы
 *
 */
int32_t main() noexcept {
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Возвращаем итог выполнения демонстраций потоковой отправки
	return (awhdemo::run(awhdemo::streamCases()) ? EXIT_SUCCESS : EXIT_FAILURE);
}

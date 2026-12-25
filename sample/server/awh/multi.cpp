/**
 * @file multi.cpp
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
 * @brief Пример работы единого сервера AWH во всех режимах — HTTP и Websocket
 *        на одном слушателе, режимы BOTH, HTTP и WEBSOCKET (loopback)
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем общие средства примеров единого AWH
 */
#include "../../awh/common.hpp"

/**
 * @brief Точка входа демонстрации всех режимов единого сервера AWH
 *
 * @return код завершения работы
 *
 */
int32_t main() noexcept {
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Признак успеха всех демонстраций
	bool success = true;
	// Запускаем демонстрации серверного HTTP
	if(!awhdemo::run(awhdemo::serverWebCases()))
		// Помечаем неуспех набора демонстраций
		success = false;
	// Запускаем демонстрации серверного Websocket
	if(!awhdemo::run(awhdemo::serverWebsocketCases()))
		// Помечаем неуспех набора демонстраций
		success = false;
	// Запускаем демонстрации переключения режимов
	if(!awhdemo::run(awhdemo::modeCases()))
		// Помечаем неуспех набора демонстраций
		success = false;
	// Проверяем одновременный обмен HTTP и Websocket на одном порту
	if(!awhdemo::samePort())
		// Помечаем неуспех набора демонстраций
		success = false;
	// Возвращаем итог выполнения всех демонстраций
	return (success ? EXIT_SUCCESS : EXIT_FAILURE);
}

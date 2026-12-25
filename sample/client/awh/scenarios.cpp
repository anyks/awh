/**
 * @file scenarios.cpp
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
 * @brief Семпл последовательной проверки всех режимов единого клиента AWH —
 *        транспорты, авторизация, сжатие, потоковая отправка, переключение
 *        протоколов и одновременный обмен HTTP и Websocket на одном порту
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем общие средства примеров единого AWH
 */
#include "../../awh/common.hpp"

/**
 * @brief Точка входа последовательной проверки режимов единого AWH
 *
 * @return код завершения работы
 *
 */
int32_t main() noexcept {
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Признак успеха всех сценариев
	bool success = true;
	// Запускаем сценарии всех режимов единого AWH
	if(!awhdemo::run(awhdemo::scenariosCases()))
		// Помечаем неуспех набора сценариев
		success = false;
	// Проверяем одновременный обмен HTTP и Websocket на одном порту
	if(!awhdemo::samePort())
		// Помечаем неуспех набора сценариев
		success = false;
	// Возвращаем итог выполнения всех сценариев
	return (success ? EXIT_SUCCESS : EXIT_FAILURE);
}

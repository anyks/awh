/**
 * @file cluster.cpp
 * @date 2026-12-18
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
 * @brief Пример работы с серверным фасадом WEB в кластерном режиме из 4 процессов — эхо и завершение воркеров (loopback)
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем общий файл серверной демонстрации WEB
 */
#include "common.hpp"

/**
 * @brief Функция запуска серверной демонстрации WEB
 *
 * @return код завершения работы
 *
 */
int32_t main() noexcept {
	// Запускаем серверную демонстрацию WEB в кластерном режиме
	return webdemo::cluster();
}

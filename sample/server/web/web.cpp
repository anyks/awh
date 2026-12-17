/**
 * @file web.cpp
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
 * @brief Пример работы с серверным фасадом WEB на всех транспортах — эхо запроса, заголовки, трейлеры, сжатие и авторизация (loopback)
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
	// Запускаем серверную демонстрацию WEB на всех транспортах
	return webdemo::main(proto::http::auth_t::type_t::NONE, proto::http::auth_t::hash_t::SHA256, webdemo::codec_t::NONE, false);
}

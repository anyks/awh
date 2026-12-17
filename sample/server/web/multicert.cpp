/**
 * @file multicert.cpp
 * @date 2026-12-17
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
 * @brief Пример работы с серверным фасадом WEB через локальный клиентский фасад
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем общий файл демонстрации WEB
 */
#include "../../client/web/common.hpp"

/**
 * @brief Точка входа демонстрации WEB
 *
 * @param argc число аргументов командной строки
 * @param argv аргументы запуска
 * @return     код завершения работы
 *
 */
int32_t main(const int32_t argc, char * argv[]) noexcept {
	// Запускаем демонстрацию WEB с заданной схемой авторизации
	return webdemo::main(argc, argv, proto::http::auth_t::type_t::NONE, proto::http::auth_t::hash_t::SHA256, webdemo::codec_t::NONE, false);
}

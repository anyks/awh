/**
 * @file digest.cpp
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
 * @brief Пример работы единого сервера AWH с авторизацией Digest — HTTP-запросы
 *        и рукопожатия Websocket на всех транспортах (loopback)
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем общие средства примеров единого AWH
 */
#include "../../awh/common.hpp"

/**
 * @brief Точка входа демонстрации авторизации Digest единого сервера AWH
 *
 * @return код завершения работы
 *
 */
int32_t main() noexcept {
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Возвращаем итог выполнения демонстраций Digest-авторизации
	return (awhdemo::run(awhdemo::authCases(proto::http::auth_t::type_t::DIGEST, proto::http::auth_t::hash_t::MD5)) ? EXIT_SUCCESS : EXIT_FAILURE);
}

/**
 * @file fingerprint.hpp
 * @date 2026-12-06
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
 * @brief Внутренний заголовок отпечатков приветствия клиента: тела непрозрачных типов
 *
 * @copyright Copyright © 2026
 *
 */

#pragma once

/**
 * Подключаем заголовочный файл библиотеки A-NTS
 */
#include <fingerprint/fingerprint.hpp>

/**
 * Подключаем заголовочный файл модуля
 */
#include <cryptography/fingerprint.hpp>

/**
 * @brief Профиль отпечатка приветствия клиента
 *
 * @details Тело непрозрачного типа: публичный заголовок AWH типов A-NTS не тянет
 *
 */
struct awh::fingerprint::Profile {
	// Профиль отпечатка приветствия клиента A-NTS
	const nts::fingerprint::profile_t * value;
};
/**
 * @brief Тело склада отпечатков приветствия клиента
 *
 */
struct awh::fingerprint::Store::Impl {
	// Склад отпечатков приветствия клиента A-NTS
	nts::fingerprint::store_t store;
};
/**
 * @brief Внутренний доступ к складу отпечатков
 *
 * @details Доступ даётся только реализации модуля: потребителю склад A-NTS не виден
 *
 */
struct awh::fingerprint::Access {
	/**
	 * @brief Функция получения склада отпечатков A-NTS
	 *
	 * @param source склад отпечатков приветствия клиента
	 * @return       склад отпечатков A-NTS
	 *
	 */
	static const nts::fingerprint::store_t * store(const awh::fingerprint::store_t * source) noexcept;
};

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
#include <nts/fingerprint/fingerprint.hpp>

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../../include/cryptography/fingerprint.hpp"

/**
 * @brief Тело профиля отпечатка приветствия клиента
 *
 * @details Профиль либо заимствуется у источника (коллбэк кодера, склад), либо
 *          принадлежит самому объекту после подъёма из снимка
 *
 */
struct awh::fingerprint::Profile::Impl {
	// Признак владения профилем самим объектом
	bool owned;
	// Собственный профиль отпечатка A-NTS
	nts::fingerprint::profile_t own;
	// Заимствованный профиль отпечатка A-NTS
	const nts::fingerprint::profile_t * view;
	/**
	 * @brief Конструктор структуры тела якоря сервиса времени
	 *
	 */
	explicit Impl() noexcept : owned(false), view(nullptr) {}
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
 * @brief Внутренний доступ к отпечаткам приветствия клиента
 *
 * @details Доступ даётся только реализации модуля и кодеру TLS: потребителю
 *          ни склад, ни профиль A-NTS не видны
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
	static const nts::fingerprint::store_t * store(const fingerprint::store_t * source) noexcept;
	/**
	 * @brief Функция получения профиля отпечатка A-NTS
	 *
	 * @param source профиль отпечатка приветствия клиента
	 * @return       профиль отпечатка A-NTS либо nullptr
	 *
	 */
	static const nts::fingerprint::profile_t * profile(const fingerprint::profile_t & source) noexcept;
	/**
	 * @brief Функция заимствования профиля отпечатка A-NTS
	 *
	 * @param target профиль отпечатка приветствия клиента, принимающий заимствование
	 * @param source заимствуемый профиль отпечатка A-NTS
	 *
	 */
	static void borrow(fingerprint::profile_t & target, const nts::fingerprint::profile_t * source) noexcept;
	/**
	 * @brief Функция принятия профиля отпечатка A-NTS во владение
	 *
	 * @param target профиль отпечатка приветствия клиента, принимающий владение
	 * @param source собственный профиль отпечатка A-NTS
	 *
	 */
	static void adopt(fingerprint::profile_t & target, const nts::fingerprint::profile_t & source) noexcept;
};

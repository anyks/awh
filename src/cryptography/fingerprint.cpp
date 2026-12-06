/**
 * @file fingerprint.cpp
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
 * @brief Реализация отпечатков приветствия клиента
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <string>
#include <memory>

/**
 * Подключаем заголовочный файл модуля
 */
#include <cryptography/fingerprint.hpp>

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "internal/fingerprint.hpp"

/**
 * Подписываемся на стандартное пространство имён
 */
using namespace std;

/**
 * @brief Функция получения склада отпечатков A-NTS
 *
 * @param source склад отпечатков приветствия клиента
 * @return       склад отпечатков A-NTS
 *
 */
const nts::fingerprint::store_t * awh::fingerprint::Access::store(const awh::fingerprint::store_t * source) noexcept {
	// Если склад не передан
	if(source == nullptr)
		// Выводим пустоту
		return nullptr;
	// Выводим склад отпечатков A-NTS
	return &source->_impl->store;
}
/**
 * @brief Функция печати профиля отпечатка в текст
 *
 * @param profile профиль отпечатка приветствия клиента
 * @param text    строка, в которую помещается печать профиля
 * @return        признак того, что профиль напечатан
 *
 */
bool awh::fingerprint::print(const profile_t & profile, string & text) noexcept {
	// Результат печати профиля отпечатка
	bool result = false;
	// Если профиль отпечатка на месте
	if(profile.value != nullptr)
		// Печатаем профиль отпечатка в текст
		result = (nts::fingerprint::print(* profile.value, text) == nts::fingerprint::error_t::NONE);
	// Выводим результат
	return result;
}
/**
 * @brief Конструктор
 *
 */
awh::fingerprint::Store::Store() noexcept : _impl(make_unique <Impl> ()) {}
/**
 * @brief Деструктор
 *
 */
awh::fingerprint::Store::~Store() noexcept = default;

/**
 * @file auth.cpp
 * @date 2026-07-14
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
 * @brief Реализация тестовой фикстуры модуля HTTP-авторизации —
 *        создание объектов тестового окружения перед каждым тестом и их освобождение после его завершения
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файлы проекта
 */
#include "auth.hpp"

/**
 * @brief Метод настройки тестового окружения
 *
 */
void AuthFixture::SetUp(){
}

/**
 * @brief Метод очистки тестового окружения
 *
 */
void AuthFixture::TearDown() {}

/**
 * @brief Фабричный метод создания модуля авторизации
 *
 * @param owner сторона работы (клиент/сервер)
 * @return      сформированный объект модуля авторизации
 *
 */
std::unique_ptr <awh::proto::http::auth_t> AuthFixture::make(const awh::proto::http::auth_t::owner_t owner) const noexcept {
	// Создаём и возвращаем объект модуля авторизации
	return std::make_unique <awh::proto::http::auth_t> (owner);
}

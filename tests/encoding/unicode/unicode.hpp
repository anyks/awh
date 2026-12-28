/**
 * @file unicode.hpp
 * @date 2026-12-28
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
 * @brief Заголовочный файл тестовой фикстуры модуля Юникода — объявление класса
 *        фикстуры Google Test, подготавливающего и освобождающего тестовое окружение
 *
 * @copyright Copyright © 2026
 *
 */

#pragma once

/**
 * Подключаем общие заголовки тестов
 */
#include "../../main.hpp"

/**
 * Стандартные заголовочные файлы
 */
#include <cstdint>
#include <string>
#include <vector>

/**
 * Подключаем модуль Юникода
 */
#include "../../../include/encoding/unicode/unicode.hpp"

/**
 * @brief Тестовый класс модуля Юникода
 *
 */
class UnicodeFixture : public testing::Test {
	protected:
		/**
		 * @brief Метод настройки тестового окружения
		 *
		 */
		void SetUp() override;
		/**
		 * @brief Метод очистки тестового окружения
		 *
		 */
		void TearDown() override;
};

/**
 * @file binbox.cpp
 * @date 2026-12-27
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
 * @brief Реализация тестовой фикстуры бинарного контейнера —
 *        создание объекта тестового окружения перед каждым тестом и его освобождение после его завершения
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файлы проекта
 */
#include "binbox.hpp"

/**
 * @brief Метод инициализации тестовой среды
 *
 */
void BinBoxFixture::SetUp(){
	// Создаём объект бинарного контейнера
	this->_binbox = std::make_unique <awh::binbox_t> ();
}

/**
 * @brief Метод очистки тестовой среды
 *
 */
void BinBoxFixture::TearDown() {}

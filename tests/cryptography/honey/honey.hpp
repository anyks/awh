/**
 * @file honey.hpp
 * @date 2026-12-04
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
 * @brief Заголовочный файл тестовой фикстуры модуля honey-контейнера — объявление класса фикстуры
 *        Google Test, подготавливающего и освобождающего тестовое окружение набора тестов
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Экранируем повторную инициализацию модуля
 */
#pragma once

/**
 * Стандартные заголовочные файлы
 */
#include <vector>
#include <memory>
#include <cstdint>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../main.hpp"
#include "../../../include/cryptography/honey.hpp"
#include "../../../src/cryptography/honey/internal/honey.hpp"

/**
 * @brief Класс фикстуры для тестов honey-контейнера
 *
 * @details Фикстура заводит объект контейнера, собирает в нём корпус обманки и обучает на нём
 *          модель. Данные корпуса она держит ещё и у себя: тесты обратимости и равномерности
 *          берут груз именно из корпуса, потому что приёмка этапа говорит об обратимости
 *          на корпусе, а не на произвольных данных
 *
 */
class HoneyFixture : public testing::Test {
	protected:
		// Объект honey-контейнера
		std::unique_ptr <awh::honey_t> _honey;
		// Данные корпуса обманки
		std::vector <uint8_t> _corpus;
	public:
		/**
		 * @brief Метод настройки тестового окружения
		 *
		 */
		void SetUp();
		/**
		 * @brief Метод очистки тестового окружения
		 *
		 */
		void TearDown();
};
/**
 * @brief Класс фикстуры для тестов honey-контейнера текстового профиля
 *
 * @details Фикстура заводит объект контейнера, включает в нём профиль TEXT, собирает текстовый
 *          корпус обманки и обучает на нём модель. Данные корпуса она держит ещё и у себя:
 *          тесты обратимости берут груз именно из корпуса, потому что приёмка этапа говорит
 *          об обратимости на корпусе, а не на произвольных данных
 *
 */
class HoneyTextFixture : public testing::Test {
	protected:
		// Объект honey-контейнера текстового профиля
		std::unique_ptr <awh::honey_t> _honey;
		// Данные корпуса обманки
		std::vector <uint8_t> _corpus;
	public:
		/**
		 * @brief Метод настройки тестового окружения
		 *
		 */
		void SetUp();
		/**
		 * @brief Метод очистки тестового окружения
		 *
		 */
		void TearDown();
};

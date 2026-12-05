/**
 * @file honey.cpp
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
 * @brief Реализация тестовой фикстуры модуля honey-контейнера — создание объектов тестового
 *        окружения перед каждым тестом и их освобождение после его завершения
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочные файлы проекта
 */
#include "honey.hpp"

/**
 * @brief Метод настройки тестового окружения
 *
 */
void HoneyFixture::SetUp(){
	// Создаём объект honey-контейнера
	this->_honey = std::make_unique <awh::honey_t> ();
	// Хэш привязки модели к корпусу, который проверке не нужен
	uint64_t binding = 0;
	// Собираем данные корпуса обманки для использования их в тестах
	ASSERT_TRUE(awh::honey::corpus(awh::honey::profile_t::BINARY, "", this->_corpus, binding));
	// Собираем корпус обманки в самом контейнере
	ASSERT_TRUE(this->_honey->corpus(""));
	// Обучаем модель на корпусе обманки
	ASSERT_TRUE(this->_honey->train());
}

/**
 * @brief Метод очистки тестового окружения
 *
 */
void HoneyFixture::TearDown(){
	// Очищаем данные корпуса обманки
	this->_corpus.clear();
}

/**
 * @brief Метод настройки тестового окружения текстового профиля
 *
 */
void HoneyTextFixture::SetUp(){
	// Создаём объект honey-контейнера
	this->_honey = std::make_unique <awh::honey_t> ();
	// Включаем текстовый профиль модели
	this->_honey->profile(awh::honey::profile_t::TEXT);
	// Хэш привязки модели к корпусу, который проверке не нужен
	uint64_t binding = 0;
	// Собираем данные корпуса обманки для использования их в тестах
	ASSERT_TRUE(awh::honey::corpus(awh::honey::profile_t::TEXT, "", this->_corpus, binding));
	// Собираем корпус обманки в самом контейнере
	ASSERT_TRUE(this->_honey->corpus(""));
	// Обучаем модель на корпусе обманки
	ASSERT_TRUE(this->_honey->train());
}

/**
 * @brief Метод очистки тестового окружения текстового профиля
 *
 */
void HoneyTextFixture::TearDown(){
	// Очищаем данные корпуса обманки
	this->_corpus.clear();
}

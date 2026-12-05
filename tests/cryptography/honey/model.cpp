/**
 * @file model.cpp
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
 * @brief Тесты модели honey-контейнера: размер таблицы, воспроизводимость обучения, привязка
 *        к корпусу, равномерная модель пустого корпуса и приём статистики из заголовка
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <vector>
#include <cstdint>
#include <algorithm>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "honey.hpp"

/**
 * @brief Тест размера таблицы квантованной статистики модели
 *
 */
TEST_F(HoneyFixture, ModelHasFixedTableSize){
	// Модель обязана быть обучена
	ASSERT_TRUE(this->_honey->ready());
	// Размер таблицы обязан совпадать с размером таблицы модели
	EXPECT_EQ(this->_honey->model().size(), awh::honey::TABLE);
	// Размер таблицы обязан укладываться в открытый заголовок контейнера
	EXPECT_LE(awh::honey::TABLE, static_cast <size_t> (0x10000));
}
/**
 * @brief Тест воспроизводимости обучения модели на одном и том же корпусе
 *
 */
TEST_F(HoneyFixture, TrainingIsDeterministic){
	// Первый объект honey-контейнера
	awh::honey_t first;
	// Второй объект honey-контейнера
	awh::honey_t second;
	// Оба обязаны собрать корпус обманки
	ASSERT_TRUE(first.corpus(""));
	ASSERT_TRUE(second.corpus(""));
	// Оба обязаны обучить модель
	ASSERT_TRUE(first.train());
	ASSERT_TRUE(second.train());
	// Статистика моделей обязана совпасть
	EXPECT_EQ(first.model(), second.model());
	// Статистика обязана совпасть со статистикой фикстуры
	EXPECT_EQ(first.model(), this->_honey->model());
}
/**
 * @brief Тест привязки модели к корпусу обманки
 *
 */
TEST_F(HoneyFixture, BindingFollowsTheCorpus){
	// Объект honey-контейнера с автоматически создаваемым корпусом
	awh::honey_t honey;
	// Собираем корпус обманки
	ASSERT_TRUE(honey.corpus(""));
	// Привязка обязана совпасть с привязкой фикстуры
	EXPECT_EQ(honey.binding(), this->_honey->binding());
	// Привязка непустого корпуса обязана быть ненулевой
	EXPECT_NE(honey.binding(), static_cast <uint64_t> (0));
	// Смена корпуса обязана сменить привязку
	ASSERT_TRUE(honey.corpus("honey-model-missing-path") == false);
	// Привязка сброшенного корпуса обязана стать нулевой
	EXPECT_EQ(honey.binding(), static_cast <uint64_t> (0));
}
/**
 * @brief Тест равномерной модели пустого корпуса
 *
 */
TEST_F(HoneyFixture, EmptyCorpusGivesUniformModel){
	// Объект honey-контейнера без корпуса обманки
	awh::honey_t honey;
	// Обучение на пустом корпусе обязано удаться
	ASSERT_TRUE(honey.train());
	// Модель обязана быть обучена
	ASSERT_TRUE(honey.ready());
	// Размер таблицы обязан совпадать с размером таблицы модели
	ASSERT_EQ(honey.model().size(), awh::honey::TABLE);
	// Все вероятности обязаны остаться начальными
	EXPECT_EQ(std::count(honey.model().begin(), honey.model().end(), awh::honey::INITIAL), static_cast <ptrdiff_t> (awh::honey::TABLE));
	// Обратимость на равномерной модели обязана сохраняться
	const std::vector <uint8_t> payload = {0x00, 0xFF, 0x10, 0x20, 0x30};
	// Буфер семени
	std::vector <uint8_t> seed;
	// Кодируем груз в семя
	ASSERT_TRUE(honey.encode(payload.data(), payload.size(), seed, 1048576));
	// Буфер декодированного груза
	std::vector <uint8_t> back;
	// Декодируем семя в груз
	ASSERT_TRUE(honey.decode(seed.data(), seed.size(), payload.size(), back));
	// Декодированный груз обязан совпасть с исходным
	EXPECT_EQ(back, payload);
}
/**
 * @brief Тест приёма квантованной статистики модели из заголовка
 *
 */
TEST_F(HoneyFixture, ForeignModelIsRejected){
	// Объект honey-контейнера
	awh::honey_t honey;
	// Статистика чужого размера
	const awh::honey::model_t foreign(awh::honey::TABLE - 1, awh::honey::INITIAL);
	// Статистика чужого размера обязана быть отвергнута
	EXPECT_FALSE(honey.model(foreign));
	// Модель обязана остаться непригодной
	EXPECT_FALSE(honey.ready());
	// Статистика пустого размера обязана быть отвергнута
	EXPECT_FALSE(honey.model(awh::honey::model_t()));
	// Статистика верного размера обязана быть принята
	EXPECT_TRUE(honey.model(this->_honey->model()));
	// Модель обязана стать пригодной
	EXPECT_TRUE(honey.ready());
	// Принятая статистика обязана совпасть с поданной
	EXPECT_EQ(honey.model(), this->_honey->model());
	// Обратимость на принятой статистике обязана сохраняться
	const std::vector <uint8_t> payload = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
	// Буфер семени
	std::vector <uint8_t> seed;
	// Кодируем груз в семя
	ASSERT_TRUE(honey.encode(payload.data(), payload.size(), seed, 1048576));
	// Буфер декодированного груза
	std::vector <uint8_t> back;
	// Декодируем семя в груз
	ASSERT_TRUE(honey.decode(seed.data(), seed.size(), payload.size(), back));
	// Декодированный груз обязан совпасть с исходным
	EXPECT_EQ(back, payload);
}

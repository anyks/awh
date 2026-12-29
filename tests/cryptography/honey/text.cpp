/**
 * @file text.cpp
 * @date 2026-12-05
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
 * @brief Тесты текстового профиля honey-контейнера: размер таблицы модели, обратимость на валидном
 *        UTF-8, отказ на невалидном грузе, валидность любого вывода декодера и приём статистики
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <vector>
#include <cstdint>
#include <cstring>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <nts/entropy/entropy.hpp>
#include "honey.hpp"
#include "../../../src/cryptography/honey/internal/text.inc"

/**
 * @brief Функция получения очередного псевдослучайного числа
 *
 * @param state состояние генератора псевдослучайных чисел
 * @return      очередное псевдослучайное число
 *
 */
static uint64_t next(uint64_t & state) {
	// Сдвигаем состояние генератора
	state ^= (state << 13);
	// Сдвигаем состояние генератора
	state ^= (state >> 7);
	// Сдвигаем состояние генератора
	state ^= (state << 17);
	// Выводим очередное псевдослучайное число
	return state;
}
/**
 * @brief Функция независимой проверки данных на валидность UTF-8
 *
 * @details Проверка написана отдельно от автомата модели: она идёт по классическим диапазонам
 *          лидов, проверяет минимальное значение кодовой точки, суррогаты и верхнюю границу
 *          Unicode. Поэтому проверка вывода декодера не опирается на те же таблицы, по которым
 *          декодер этот вывод построил
 *
 * @param data буфер проверяемых данных
 * @return     признак того, что данные есть валидный UTF-8
 *
 */
static bool utf8(const std::vector <uint8_t> & data) {
	// Позиция очередного символа в данных
	size_t index = 0;
	/**
	 * Перебираем все символы данных
	 */
	while(index < data.size()){
		// Получаем лид очередного символа
		const uint8_t lead = data[index];
		// Число октетов символа
		size_t size = 0;
		// Кодовая точка символа
		uint32_t point = 0;
		// Наименьшее значение кодовой точки символа
		uint32_t minimum = 0;
		/**
		 * Если символ есть октет ASCII
		 */
		if(lead < 0x80){
			// Переходим к следующему символу
			index++;
			continue;
		/**
		 * Если символ есть двухоктетный
		 */
		} else if((lead >= 0xC2) && (lead <= 0xDF)) {
			// Число октетов символа
			size = 2;
			// Кодовая точка символа
			point = (lead & 0x1F);
			// Наименьшее значение кодовой точки символа
			minimum = 0x80;
		/**
		 * Если символ есть трёхоктетный
		 */
		} else if((lead >= 0xE0) && (lead <= 0xEF)) {
			// Число октетов символа
			size = 3;
			// Кодовая точка символа
			point = (lead & 0x0F);
			// Наименьшее значение кодовой точки символа
			minimum = 0x800;
		/**
		 * Если символ есть четырёхоктетный
		 */
		} else if((lead >= 0xF0) && (lead <= 0xF4)) {
			// Число октетов символа
			size = 4;
			// Кодовая точка символа
			point = (lead & 0x07);
			// Наименьшее значение кодовой точки символа
			minimum = 0x10000;
		/**
		 * Если лид символа недопустим
		 */
		} else {
			// Данные не являются валидным UTF-8
			return false;
		}
		/**
		 * Если символ в данные не помещается
		 */
		if((index + size) > data.size())
			// Данные не являются валидным UTF-8
			return false;
		/**
		 * Перебираем все октеты продолжения символа
		 */
		for(size_t i = 1; i < size; i++){
			// Получаем очередной октет продолжения
			const uint8_t next = data[index + i];
			/**
			 * Если октет продолжения недопустим
			 */
			if((next & 0xC0) != 0x80)
				// Данные не являются валидным UTF-8
				return false;
			// Дополняем кодовую точку очередным октетом продолжения
			point = ((point << 6) | (next & 0x3F));
		}
		/**
		 * Если кодовая точка короче наименьшего значения
		 */
		if(point < minimum)
			// Данные не являются валидным UTF-8
			return false;
		/**
		 * Если кодовая точка есть суррогат
		 */
		if((point >= 0xD800) && (point <= 0xDFFF))
			// Данные не являются валидным UTF-8
			return false;
		/**
		 * Если кодовая точка лежит за верхней границей Unicode
		 */
		if(point > 0x10FFFF)
			// Данные не являются валидным UTF-8
			return false;
		// Переходим к следующему символу
		index += size;
	}
	// Данные являются валидным UTF-8
	return true;
}
/**
 * @brief Функция получения наибольшего валидного префикса заданной длины
 *
 * @param data   буфер данных корпуса
 * @param length наибольшая длина префикса
 * @return       префикс данных, который является валидным UTF-8
 *
 */
static std::vector <uint8_t> validPrefix(const std::vector <uint8_t> & data, const size_t length) {
	// Префикс данных
	std::vector <uint8_t> result(data.begin(), data.begin() + static_cast <long> ((length < data.size()) ? length : data.size()));
	/**
	 * Снимаем октеты незавершённого символа, пока префикс не станет валидным
	 */
	while(!result.empty() && !utf8(result))
		// Снимаем последний октет префикса
		result.pop_back();
	// Выводим префикс данных
	return result;
}
/**
 * @brief Тест размера таблицы квантованной статистики текстового профиля
 *
 */
TEST_F(HoneyTextFixture, TextModelHasFixedTableSize){
	// Модель обязана быть обучена
	ASSERT_TRUE(this->_honey->ready());
	// Размер таблицы обязан совпадать с размером таблицы модели текстового профиля
	EXPECT_EQ(this->_honey->model().size(), awh::honey::TABLE_TEXT);
	// Размер таблицы обязан укладываться в открытый заголовок контейнера
	EXPECT_LE(awh::honey::TABLE_TEXT, static_cast <size_t> (0x10000));
}
/**
 * @brief Тест валидности автоматически создаваемого текстового корпуса
 *
 */
TEST_F(HoneyTextFixture, TextCorpusIsValidUtf8){
	// Объём корпуса обязан совпасть с объёмом автоматически создаваемого корпуса
	ASSERT_EQ(this->_corpus.size(), awh::honey::GENERATED);
	// Текстовый корпус обязан быть валидным UTF-8
	EXPECT_TRUE(utf8(this->_corpus));
	// Хэш привязки двоичного корпуса
	uint64_t binding = 0;
	// Данные двоичного корпуса
	std::vector <uint8_t> data;
	// Собираем двоичный корпус обманки
	ASSERT_TRUE(awh::honey::corpus(awh::honey::profile_t::BINARY, "", data, binding));
	// Привязка текстового корпуса обязана отличаться от привязки двоичного
	EXPECT_NE(binding, this->_honey->binding());
}
/**
 * @brief Тест обратимости на всех длинах валидного груза
 *
 */
TEST_F(HoneyTextFixture, EveryTextLengthSurvivesRoundTrip){
	// Наибольшая длина груза в проверке
	const size_t limit = 4096;
	// Буфер семени
	std::vector <uint8_t> seed;
	// Буфер декодированного груза
	std::vector <uint8_t> back;
	/**
	 * Перебираем все длины груза от нуля до предела
	 */
	for(size_t length = 0; length <= limit; length++){
		// Валидный префикс корпуса заданной длины
		const std::vector <uint8_t> payload = validPrefix(this->_corpus, length);
		// Кодируем груз в семя
		ASSERT_TRUE(this->_honey->encode(payload.data(), payload.size(), seed, 1048576));
		// Декодируем семя в груз
		ASSERT_TRUE(this->_honey->decode(seed.data(), seed.size(), payload.size(), back));
		// Размер декодированного груза обязан совпасть с запрошенным
		ASSERT_EQ(back.size(), payload.size());
		// Содержимое декодированного груза обязано совпасть с исходным
		ASSERT_EQ(back, payload);
	}
}
/**
 * @brief Тест обратимости на всём текстовом корпусе обманки
 *
 */
TEST_F(HoneyTextFixture, TextCorpusSurvivesRoundTrip){
	// Буфер семени
	std::vector <uint8_t> seed;
	// Кодируем весь корпус обманки в семя
	ASSERT_TRUE(this->_honey->encode(this->_corpus.data(), this->_corpus.size(), seed, 16777216));
	// Буфер декодированного груза
	std::vector <uint8_t> back;
	// Декодируем семя в груз
	ASSERT_TRUE(this->_honey->decode(seed.data(), seed.size(), this->_corpus.size(), back));
	// Декодированный груз обязан совпасть с корпусом
	EXPECT_EQ(back, this->_corpus);
}
/**
 * @brief Тест отказа на грузе, который не является валидным UTF-8
 *
 * @details Отказ обязан быть полным: семя не пишется вовсе, усечённого груза не бывает
 *
 */
TEST_F(HoneyTextFixture, InvalidUtf8PayloadIsRefused){
	// Список грузов, которые не являются валидным UTF-8
	const std::vector <std::vector <uint8_t>> payloads = {
		{0x80},
		{0xBF},
		{0xC0, 0x80},
		{0xC1, 0xBF},
		{0xC2},
		{0xE0, 0x80, 0x80},
		{0xE0, 0xA0},
		{0xE0, 0xA0, 0x80, 0x80},
		{0xED, 0xA0, 0x80},
		{0xED, 0xBF, 0xBF},
		{0xF0, 0x80, 0x80, 0x80},
		{0xF0, 0x90, 0x80},
		{0xF4, 0x90, 0x80, 0x80},
		{0xF5, 0x80, 0x80, 0x80},
		{0xF8, 0x88, 0x80, 0x80, 0x80},
		{0xFF},
		{0x41, 0xC2, 0x41},
		{0x41, 0xF0, 0x9F, 0x98, 0x41}
	};
	// Буфер семени
	std::vector <uint8_t> seed;
	/**
	 * Перебираем все невалидные грузы
	 */
	for(size_t i = 0; i < payloads.size(); i++){
		// Кодирование невалидного груза обязано отказать
		EXPECT_FALSE(this->_honey->encode(payloads[i].data(), payloads[i].size(), seed, 1048576)) << "груз " << i;
		// Отказ не обязан оставлять следа
		EXPECT_TRUE(seed.empty()) << "груз " << i;
	}
}
/**
 * @brief Тест валидности любого вывода декодера текстового профиля
 *
 * @details Проверка идёт по случайным семенам случайного размера и по всем длинам груза:
 *          вывод декодера обязан быть валидным UTF-8 ровно запрошенной длины на любом входе
 *
 */
TEST_F(HoneyTextFixture, DecoderOutputIsAlwaysValidUtf8){
	// Число случайных входов проверки
	const size_t runs = 10000000;
	// Наибольший размер семени в проверке
	const size_t maxSeed = 128;
	// Наибольшая длина груза в проверке
	const size_t maxLength = 1024;
	// Пул случайных октетов
	std::vector <uint8_t> pool(0x100000);
	// Заполняем пул случайных октетов
	ASSERT_TRUE(nts::entropy::bytes(pool.data(), pool.size()));
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0;
	// Заполняем состояние генератора из источника энтропии
	ASSERT_TRUE(nts::entropy::bytes(reinterpret_cast <uint8_t *> (&state), sizeof(state)));
	// Состояние генератора обязано быть ненулевым
	state |= 0x01;
	// Буфер декодированного груза
	std::vector <uint8_t> back;
	/**
	 * Перебираем все случайные входы проверки
	 */
	for(size_t i = 0; i < runs; i++){
		// Смещение в пуле случайных октетов
		const size_t offset = (static_cast <size_t> (next(state)) % (pool.size() - maxSeed));
		// Размер семени в проверке
		const size_t size = (static_cast <size_t> (next(state)) % (maxSeed + 1));
		// Длина груза в проверке
		const size_t length = (static_cast <size_t> (next(state)) % (maxLength + 1));
		// Декодер обязан дать груз на любом входе
		ASSERT_TRUE(this->_honey->decode(pool.data() + offset, size, length, back));
		// Размер груза обязан совпасть с запрошенным
		ASSERT_EQ(back.size(), length);
		// Вывод декодера обязан быть валидным UTF-8
		ASSERT_TRUE(utf8(back)) << "вход " << i << ", длина " << length;
	}
}
/**
 * @brief Тест отбраковки испорченной статистики текстового профиля
 *
 */
TEST_F(HoneyTextFixture, TamperedTextModelIsRejected){
	// Объект honey-контейнера текстового профиля
	awh::honey_t honey;
	// Включаем текстовый профиль модели
	honey.profile(awh::honey::profile_t::TEXT);
	// Квантованная статистика обученной модели
	const awh::honey::model_t model = this->_honey->model();
	// Размер статистики обязан совпадать с размером таблицы текстового профиля
	ASSERT_EQ(model.size(), awh::honey::TABLE_TEXT);
	// Статистика двоичного профиля обязана быть отвергнута
	EXPECT_FALSE(honey.model(awh::honey::model_t(awh::honey::TABLE, awh::honey::INITIAL)));
	// Положение запрещённой ветви первого режима
	size_t forcedPlace = 0;
	// Положение свободной ветви первого режима
	size_t freePlace = 0;
	/**
	 * Перебираем все узлы битового дерева первого режима
	 */
	for(size_t position = 1; position <= awh::honey::NODES; position++){
		/**
		 * Если ветвь узла запрещена
		 */
		if(awh::honey::forced(0, position)){
			/**
			 * Если запрещённая ветвь ещё не найдена
			 */
			if(forcedPlace == 0)
				// Запоминаем положение запрещённой ветви
				forcedPlace = position;
		/**
		 * Если ветвь узла свободна
		 */
		} else {
			/**
			 * Если свободная ветвь ещё не найдена
			 */
			if(freePlace == 0)
				// Запоминаем положение свободной ветви
				freePlace = position;
		}
	}
	// Запрещённая и свободная ветви обязаны существовать
	ASSERT_NE(forcedPlace, static_cast <size_t> (0));
	ASSERT_NE(freePlace, static_cast <size_t> (0));
	// Статистика с ненулевой запрещённой ветвью
	awh::honey::model_t broken = model;
	// Разрешаем запрещённую ветвь
	broken[awh::honey::nodeOf(0, 0, forcedPlace)] = awh::honey::INITIAL;
	// Такая статистика обязана быть отвергнута
	EXPECT_FALSE(honey.model(broken));
	// Статистика с нулевой свободной ветвью
	broken = model;
	// Запрещаем свободную ветвь
	broken[awh::honey::nodeOf(0, 0, freePlace)] = 0;
	// Такая статистика обязана быть отвергнута
	EXPECT_FALSE(honey.model(broken));
	// Верная статистика обязана быть принята
	EXPECT_TRUE(honey.model(model));
	// Модель обязана стать пригодной
	EXPECT_TRUE(honey.ready());
}
/**
 * @brief Тест сброса модели при смене профиля
 *
 */
TEST_F(HoneyTextFixture, ProfileSwitchClearsModel){
	// Модель обязана быть обучена
	ASSERT_TRUE(this->_honey->ready());
	// Меняем профиль модели на двоичный
	this->_honey->profile(awh::honey::profile_t::BINARY);
	// Признак обученной модели обязан быть снят
	EXPECT_FALSE(this->_honey->ready());
	// Статистика модели обязана быть очищена
	EXPECT_TRUE(this->_honey->model().empty());
	// Статистика текстового профиля для двоичного не годится
	EXPECT_FALSE(this->_honey->model(awh::honey::model_t(awh::honey::TABLE_TEXT, awh::honey::INITIAL)));
}

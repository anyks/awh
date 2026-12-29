/**
 * @file coder.cpp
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
 * @brief Тесты кодера honey-контейнера: обратимость байт в байт, отказ без усечения, старт
 *        со смещением, тотальность декодера и равномерность семени
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <cmath>
#include <vector>
#include <cstdint>
#include <cstring>
#include <algorithm>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <nts/entropy/entropy.hpp>
#include "honey.hpp"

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
 * @brief Функция вероятности статистики хи-квадрат
 *
 * @details Вероятность считается приближением Уилсона - Хилферти: при сотнях степеней свободы
 *          оно отличается от точного значения в пределах тысячных долей, а порог приёмки
 *          отстоит от единицы на порядки
 *
 * @param statistic значение статистики хи-квадрат
 * @param dof       число степеней свободы
 * @return          вероятность превышения статистики
 *
 */
static double chiSquareP(const double statistic, const size_t dof) {
	// Число степеней свободы в вычислении
	const double freedom = static_cast <double> (dof);
	// Поправка на асимметрию распределения
	const double shift = (2.0 / (9.0 * freedom));
	// Нормированное отклонение статистики
	const double value = ((std::pow(statistic / freedom, 1.0 / 3.0) - (1.0 - shift)) / std::sqrt(shift));
	// Выводим вероятность превышения статистики
	return (0.5 * std::erfc(value / std::sqrt(2.0)));
}
/**
 * @brief Функция вероятности монобита
 *
 * @param ones  число единичных битов
 * @param total общее число битов
 * @return      вероятность отклонения доли единиц от половины
 *
 */
static double monobitP(const size_t ones, const size_t total) {
	// Общее число битов в вычислении
	const double count = static_cast <double> (total);
	// Нормированное отклонение числа единиц
	const double value = ((static_cast <double> (ones) - (count / 2.0)) / std::sqrt(count / 4.0));
	// Выводим вероятность отклонения
	return std::erfc(std::fabs(value) / std::sqrt(2.0));
}
/**
 * @brief Тест обратимости на всех длинах груза
 *
 */
TEST_F(HoneyFixture, EveryLengthSurvivesRoundTrip){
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
		// Кодируем груз в семя
		ASSERT_TRUE(this->_honey->encode(this->_corpus.data(), length, seed, 1048576));
		// Декодируем семя в груз
		ASSERT_TRUE(this->_honey->decode(seed.data(), seed.size(), length, back));
		// Размер декодированного груза обязан совпасть с запрошенным
		ASSERT_EQ(back.size(), length);
		// Содержимое декодированного груза обязано совпасть с исходным
		ASSERT_EQ(std::memcmp(this->_corpus.data(), back.data(), length), 0);
	}
}
/**
 * @brief Тест обратимости на пустом грузе
 *
 */
TEST_F(HoneyFixture, EmptyPayloadSurvivesRoundTrip){
	// Буфер семени
	std::vector <uint8_t> seed;
	// Кодируем пустой груз в семя
	ASSERT_TRUE(this->_honey->encode(nullptr, 0, seed, 1048576));
	// Семя пустого груза обязано нести окно и хвост
	ASSERT_EQ(seed.size(), static_cast <size_t> (4) + awh::honey::TAIL);
	// Буфер декодированного груза
	std::vector <uint8_t> back(11, 0xEE);
	// Декодируем семя в пустой груз
	ASSERT_TRUE(this->_honey->decode(seed.data(), seed.size(), 0, back));
	// Декодированный груз обязан оказаться пустым
	EXPECT_TRUE(back.empty());
}
/**
 * @brief Тест обратимости на всём корпусе обманки
 *
 */
TEST_F(HoneyFixture, CorpusSurvivesRoundTrip){
	// Буфер семени
	std::vector <uint8_t> seed;
	// Кодируем весь корпус обманки в семя
	ASSERT_TRUE(this->_honey->encode(this->_corpus.data(), this->_corpus.size(), seed, 16777216));
	// Буфер декодированного груза
	std::vector <uint8_t> back;
	// Декодируем семя в груз
	ASSERT_TRUE(this->_honey->decode(seed.data(), seed.size(), this->_corpus.size(), back));
	// Размер декодированного груза обязан совпасть с размером корпуса
	ASSERT_EQ(back.size(), this->_corpus.size());
	// Декодированный груз обязан совпасть с корпусом
	EXPECT_EQ(back, this->_corpus);
}
/**
 * @brief Тест старта декодера со смещением в буфере контейнера
 *
 */
TEST_F(HoneyFixture, OffsetStartReadsTheSamePayload){
	// Груз проверки
	const std::vector <uint8_t> payload(this->_corpus.begin(), this->_corpus.begin() + 1000);
	// Буфер семени
	std::vector <uint8_t> seed;
	// Кодируем груз в семя
	ASSERT_TRUE(this->_honey->encode(payload.data(), payload.size(), seed, 1048576));
	// Префикс контейнера перед семенем
	const std::vector <uint8_t> prefix(37, 0xAB);
	// Суффикс контейнера за семенем
	const std::vector <uint8_t> suffix(53, 0xCD);
	// Буфер контейнера
	std::vector <uint8_t> container(prefix);
	// Дополняем контейнер семенем
	container.insert(container.end(), seed.begin(), seed.end());
	// Дополняем контейнер суффиксом
	container.insert(container.end(), suffix.begin(), suffix.end());
	// Буфер декодированного груза
	std::vector <uint8_t> back;
	// Декодируем семя со смещением начала чтения
	ASSERT_TRUE(this->_honey->decode(container.data(), container.size(), payload.size(), back, prefix.size()));
	// Декодированный груз обязан совпасть с исходным
	EXPECT_EQ(back, payload);
}
/**
 * @brief Тест отказа по пределу без усечения семени
 *
 */
TEST_F(HoneyFixture, LimitIsRefusedWithoutTruncation){
	// Груз проверки
	const std::vector <uint8_t> payload(this->_corpus.begin(), this->_corpus.begin() + 4096);
	// Буфер семени
	std::vector <uint8_t> seed;
	// Кодируем груз в семя без ограничения
	ASSERT_TRUE(this->_honey->encode(payload.data(), payload.size(), seed, 1048576));
	// Размер семени без ограничения
	const size_t size = seed.size();
	// Буфер семени при отказе
	std::vector <uint8_t> refused(9, 0xEE);
	// Кодирование в предел на октет меньше обязано отказать
	EXPECT_FALSE(this->_honey->encode(payload.data(), payload.size(), refused, size - 1));
	// Отказ не обязан оставлять следа
	EXPECT_TRUE(refused.empty());
	// Кодирование ровно в предел обязано удаться
	EXPECT_TRUE(this->_honey->encode(payload.data(), payload.size(), refused, size));
	// Размер семени обязан совпасть
	EXPECT_EQ(refused.size(), size);
}
/**
 * @brief Тест тотальности декодера на усечённом и пустом семени
 *
 */
TEST_F(HoneyFixture, TruncatedSeedStillGivesPayload){
	// Груз проверки
	const std::vector <uint8_t> payload(this->_corpus.begin(), this->_corpus.begin() + 700);
	// Буфер семени
	std::vector <uint8_t> seed;
	// Кодируем груз в семя
	ASSERT_TRUE(this->_honey->encode(payload.data(), payload.size(), seed, 1048576));
	// Буфер декодированного груза
	std::vector <uint8_t> back;
	// Декодируем половину семени
	ASSERT_TRUE(this->_honey->decode(seed.data(), seed.size() / 2, payload.size(), back));
	// Размер груза обязан совпасть с запрошенным
	EXPECT_EQ(back.size(), payload.size());
	// Декодируем семя с размером больше фактического
	ASSERT_TRUE(this->_honey->decode(seed.data(), seed.size() * 2, payload.size(), back));
	// Размер груза обязан совпасть с запрошенным
	EXPECT_EQ(back.size(), payload.size());
	// Декодируем пустое семя
	ASSERT_TRUE(this->_honey->decode(nullptr, 0, payload.size(), back));
	// Размер груза обязан совпасть с запрошенным
	EXPECT_EQ(back.size(), payload.size());
	// Декодируем семя нулевой длины
	ASSERT_TRUE(this->_honey->decode(seed.data(), 0, payload.size(), back));
	// Размер груза обязан совпасть с запрошенным
	EXPECT_EQ(back.size(), payload.size());
}
/**
 * @brief Тест тотальности декодера на случайных входах
 *
 * @details Проверка идёт по десяти миллионам случайных входов: размер семени и длина груза
 *          берутся случайно, нулевая и наибольшая длина попадают в перебор вместе с остальными
 *
 */
TEST_F(HoneyFixture, DecoderIsTotalOnRandomSeeds){
	// Число случайных входов проверки тотальности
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
	 * Перебираем все случайные входы проверки тотальности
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
	}
}
/**
 * @brief Тест равномерности случайного хвоста семени
 *
 * @details Хвост семени декодером не читается и наполняется источником энтропии. Проверяется
 *          распределение октетов хи-квадратом и распределение битов монобитом на более чем
 *          миллионе октетов
 *
 */
TEST_F(HoneyFixture, SeedTailIsUniform){
	// Число кодирований для сбора хвоста
	const size_t runs = 20000;
	// Число октетов хвоста в одном семени
	const size_t tail = awh::honey::TAIL;
	// Число попыток сбора: отказ на одной попытке проверяется повтором
	const size_t attempts = 3;
	// Общее число собранных октетов хвоста
	size_t total = 0;
	// Вероятность хи-квадрат
	double square = 0.0;
	// Вероятность монобита
	double monobit = 0.0;
	/**
	 * Перебираем попытки сбора хвоста
	 */
	for(size_t attempt = 0; attempt < attempts; attempt++){
		// Гистограмма октетов хвоста
		std::vector <size_t> histogram(0x100, 0);
		// Число единичных битов хвоста
		size_t ones = 0;
		// Общее число битов хвоста
		size_t bits = 0;
		// Буфер семени
		std::vector <uint8_t> seed;
		/**
		 * Перебираем все кодирования одного и того же груза
		 */
		for(size_t i = 0; i < runs; i++){
			// Кодируем груз в семя
			ASSERT_TRUE(this->_honey->encode(this->_corpus.data(), 256, seed, 1048576));
			/**
			 * Перебираем все октеты хвоста семени
			 */
			for(size_t j = 0; j < tail; j++){
				// Получаем очередной октет хвоста
				const uint8_t octet = seed[(seed.size() - tail) + j];
				// Увеличиваем счётчик значения в гистограмме
				histogram[octet]++;
				/**
				 * Перебираем все биты октета хвоста
				 */
				for(uint8_t shift = 0; shift < 8; shift++){
					// Увеличиваем число единичных битов
					ones += ((octet >> shift) & 0x01);
					// Увеличиваем общее число битов
					bits++;
				}
			}
		}
		// Общее число собранных октетов хвоста
		total = (runs * tail);
		// Ожидаемое число октетов каждого значения
		const double expected = (static_cast <double> (total) / 256.0);
		// Статистика хи-квадрат
		double statistic = 0.0;
		/**
		 * Перебираем все значения октетов
		 */
		for(size_t i = 0; i < 0x100; i++){
			// Отклонение от ожидаемого числа
			const double deviation = (static_cast <double> (histogram[i]) - expected);
			// Накапливаем статистику хи-квадрат
			statistic += ((deviation * deviation) / expected);
		}
		// Вероятность хи-квадрат
		square = chiSquareP(statistic, 255);
		// Вероятность монобита
		monobit = monobitP(ones, bits);
		// Если обе статистики приняты, повтор не нужен
		if((square >= 0.01) && (monobit >= 0.01))
			// Сбор принят
			break;
	}
	// Число собранных октетов обязано быть достаточным
	ASSERT_GE(total, static_cast <size_t> (1000000));
	// Распределение октетов хвоста обязано быть равномерным
	EXPECT_GE(square, 0.01);
	// Распределение битов хвоста обязано быть равномерным
	EXPECT_GE(monobit, 0.01);
}
/**
 * @brief Тест равномерности младшего октета кода
 *
 * @details Младший октет кода есть последний октет перед хвостом. Он свободен от груза:
 *          внутри интервала сообщения отбирается равномерная точка, и младшие разряды её
 *          равномерны. Старшие октеты кода грузом определены и равномерными быть не могут
 *
 */
TEST_F(HoneyFixture, LowestCodeOctetIsUniform){
	// Число кодирований для сбора младшего октета кода
	const size_t runs = 1000000;
	// Число попыток сбора: отказ на одной попытке проверяется повтором
	const size_t attempts = 3;
	// Вероятность хи-квадрат
	double square = 0.0;
	// Вероятность монобита
	double monobit = 0.0;
	/**
	 * Перебираем попытки сбора младшего октета кода
	 */
	for(size_t attempt = 0; attempt < attempts; attempt++){
		// Гистограмма младших октетов кода
		std::vector <size_t> histogram(0x100, 0);
		// Число единичных битов младшего октета кода
		size_t ones = 0;
		// Общее число битов младшего октета кода
		size_t bits = 0;
		// Буфер семени
		std::vector <uint8_t> seed;
		/**
		 * Перебираем все кодирования одного и того же груза
		 */
		for(size_t i = 0; i < runs; i++){
			// Кодируем груз в семя
			ASSERT_TRUE(this->_honey->encode(this->_corpus.data(), 256, seed, 1048576));
			// Получаем младший октет кода
			const uint8_t octet = seed[(seed.size() - awh::honey::TAIL) - 1];
			// Увеличиваем счётчик значения в гистограмме
			histogram[octet]++;
			/**
			 * Перебираем все биты младшего октета кода
			 */
			for(uint8_t shift = 0; shift < 8; shift++){
				// Увеличиваем число единичных битов
				ones += ((octet >> shift) & 0x01);
				// Увеличиваем общее число битов
				bits++;
			}
		}
		// Ожидаемое число октетов каждого значения
		const double expected = (static_cast <double> (runs) / 256.0);
		// Статистика хи-квадрат
		double statistic = 0.0;
		/**
		 * Перебираем все значения октетов
		 */
		for(size_t i = 0; i < 0x100; i++){
			// Отклонение от ожидаемого числа
			const double deviation = (static_cast <double> (histogram[i]) - expected);
			// Накапливаем статистику хи-квадрат
			statistic += ((deviation * deviation) / expected);
		}
		// Вероятность хи-квадрат
		square = chiSquareP(statistic, 255);
		// Вероятность монобита
		monobit = monobitP(ones, bits);
		// Если обе статистики приняты, повтор не нужен
		if((square >= 0.01) && (monobit >= 0.01))
			// Сбор принят
			break;
	}
	// Распределение младших октетов кода обязано быть равномерным
	EXPECT_GE(square, 0.01);
	// Распределение битов младших октетов кода обязано быть равномерным
	EXPECT_GE(monobit, 0.01);
}

/**
 * @brief Тест отказов обманки на нулевом пределе и пустом семени
 *
 * @details Кодирование с нулевым пределом обязано отказать, а декодирование
 *          пустого семени обязано остаться тотальным и дать груз
 *
 */
TEST_F(HoneyFixture, ZeroLimitAndEmptySeedRefused){
	// Буфер семени
	std::vector <uint8_t> seed;
	// Кодирование с нулевым пределом обязано отказать
	ASSERT_FALSE(this->_honey->encode(this->_corpus.data(), 16, seed, 0));
	// Буфер декодированного груза
	std::vector <uint8_t> back;
	// Декодирование пустого семени обязано остаться тотальным и дать запрошенный груз
	ASSERT_TRUE(this->_honey->decode(nullptr, 0, 16, back));
	// Декодированный из пустого семени груз обязан иметь запрошенный размер
	ASSERT_EQ(back.size(), static_cast <size_t> (16));
	// Кодирование с ненулевым пределом тот же груз обязано принять
	ASSERT_TRUE(this->_honey->encode(this->_corpus.data(), 16, seed, 1048576));
}

/**
 * @file distinguisher.cpp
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
 * @brief Различитель текстового профиля honey-контейнера — сравнение вывода декодера на случайных
 *        семенах с окнами настоящего корпуса обманки по семи признакам окна
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <cmath>
#include <string>
#include <vector>
#include <cstdint>
#include <algorithm>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <nts/entropy/entropy.hpp>
#include "honey.hpp"

/**
 * @brief Число признаков окна в проверке
 *
 */
static const size_t FEATURES = 7;
/**
 * @brief Функция получения очередного числа генератора псевдослучайных чисел
 *
 * @param state состояние генератора псевдослучайных чисел
 * @return      очередное число генератора
 *
 */
static uint64_t next(uint64_t & state) noexcept {
	// Сдвигаем состояние генератора влево
	state ^= (state << 13);
	// Сдвигаем состояние генератора вправо
	state ^= (state >> 7);
	// Сдвигаем состояние генератора влево ещё раз
	state ^= (state << 17);
	// Выводим очередное число генератора
	return state;
}
/**
 * @brief Функция вычисления медианы выборки
 *
 * @param values выборка значений
 * @return       медиана выборки
 *
 */
static double median(std::vector <double> values) noexcept {
	// Упорядочиваем выборку по возрастанию
	std::sort(values.begin(), values.end());
	// Размер выборки
	const size_t size = values.size();
	// Выводим медиану выборки
	return (((size % 2) == 1) ? values[size / 2] : ((values[(size / 2) - 1] + values[size / 2]) / 2.0));
}
/**
 * @brief Функция вероятности неразличимости двух выборок
 *
 * @details Применяется двухвыборочный критерий Колмогорова–Смирнова: статистика есть
 *          наибольшее расхождение эмпирических функций распределения, а её вероятность
 *          считается асимптотическим рядом Колмогорова
 *
 * @param first  первая выборка
 * @param second вторая выборка
 * @return       вероятность неразличимости выборок
 *
 */
static double ksTwoSample(std::vector <double> first, std::vector <double> second) noexcept {
	// Упорядочиваем первую выборку по возрастанию
	std::sort(first.begin(), first.end());
	// Упорядочиваем вторую выборку по возрастанию
	std::sort(second.begin(), second.end());
	// Размер первой выборки
	const size_t firstSize = first.size();
	// Размер второй выборки
	const size_t secondSize = second.size();
	// Позиция в первой выборке
	size_t firstIndex = 0;
	// Позиция во второй выборке
	size_t secondIndex = 0;
	// Наибольшее расхождение эмпирических функций распределения
	double distance = 0.0;
	/**
	 * Перебираем обе выборки, пока не дойдём до конца одной из них
	 */
	while((firstIndex < firstSize) && (secondIndex < secondSize)){
		// Меньшее из очередных значений выборок
		const double value = std::min(first[firstIndex], second[secondIndex]);
		/**
		 * Перебираем значения первой выборки, не превосходящие найденное
		 */
		while((firstIndex < firstSize) && (first[firstIndex] <= value)) firstIndex++;
		/**
		 * Перебираем значения второй выборки, не превосходящие найденное
		 */
		while((secondIndex < secondSize) && (second[secondIndex] <= value)) secondIndex++;
		// Доля первой выборки, не превосходящая найденное значение
		const double left = (static_cast <double> (firstIndex) / static_cast <double> (firstSize));
		// Доля второй выборки, не превосходящая найденное значение
		const double right = (static_cast <double> (secondIndex) / static_cast <double> (secondSize));
		// Обновляем наибольшее расхождение функций распределения
		distance = std::max(distance, std::fabs(left - right));
	}
	// Эффективный размер обеих выборок
	const double effective = ((static_cast <double> (firstSize) * static_cast <double> (secondSize)) / static_cast <double> (firstSize + secondSize));
	// Поправка на размер выборок
	const double lambda = ((std::sqrt(effective) + 0.12 + (0.11 / std::sqrt(effective))) * distance);
	// Сумма асимптотического ряда Колмогорова
	double sum = 0.0;
	/**
	 * Перебираем члены асимптотического ряда Колмогорова
	 */
	for(size_t k = 1; k <= 100; k++){
		// Очередной член ряда
		const double term = std::exp(-2.0 * static_cast <double> (k * k) * lambda * lambda);
		// Добавляем очередной член ряда с чередованием знака
		sum += (((k % 2) == 1) ? term : -term);
	}
	// Выводим вероятность неразличимости выборок
	return std::max(0.0, std::min(1.0, 2.0 * sum));
}
/**
 * @brief Функция вычисления признаков окна
 *
 * @details Признаки окна есть доли октетов ASCII, октетов продолжения, лидов двухоктетных,
 *          трёхоктетных и четырёхоктетных символов, энтропия октетов в битах и доля октетов,
 *          равных предыдущему октету
 *
 * @param window буфер окна
 * @return       признаки окна
 *
 */
static std::vector <double> features(const std::vector <uint8_t> & window) {
	// Число октетов окна
	const double size = static_cast <double> (window.size());
	// Гистограмма октетов окна
	std::vector <size_t> histogram(0x100, 0);
	// Число октетов ASCII
	size_t ascii = 0;
	// Число октетов продолжения
	size_t continuation = 0;
	// Число лидов двухоктетных символов
	size_t second = 0;
	// Число лидов трёхоктетных символов
	size_t third = 0;
	// Число лидов четырёхоктетных символов
	size_t fourth = 0;
	// Число октетов, равных предыдущему октету
	size_t repeats = 0;
	/**
	 * Перебираем все октеты окна
	 */
	for(size_t i = 0; i < window.size(); i++){
		// Получаем очередной октет окна
		const uint8_t octet = window[i];
		// Увеличиваем счётчик значения в гистограмме
		histogram[octet]++;
		/**
		 * Если октет есть октет ASCII
		 */
		if(octet < 0x80)
			// Увеличиваем число октетов ASCII
			ascii++;
		/**
		 * Если октет есть октет продолжения
		 */
		else if((octet & 0xC0) == 0x80)
			// Увеличиваем число октетов продолжения
			continuation++;
		/**
		 * Если октет есть лид двухоктетного символа
		 */
		else if(octet <= 0xDF)
			// Увеличиваем число лидов двухоктетных символов
			second++;
		/**
		 * Если октет есть лид трёхоктетного символа
		 */
		else if(octet <= 0xEF)
			// Увеличиваем число лидов трёхоктетных символов
			third++;
		else
			// Увеличиваем число лидов четырёхоктетных символов
			fourth++;
		/**
		 * Если октет равен предыдущему октету
		 */
		if((i > 0) && (octet == window[i - 1]))
			// Увеличиваем число октетов, равных предыдущему октету
			repeats++;
	}
	// Энтропия октетов окна в битах
	double entropy = 0.0;
	/**
	 * Перебираем все значения октетов
	 */
	for(size_t i = 0; i < 0x100; i++){
		/**
		 * Если значение встречается в окне
		 */
		if(histogram[i] > 0){
			// Доля значения в окне
			const double share = (static_cast <double> (histogram[i]) / size);
			// Накапливаем энтропию октетов окна
			entropy -= (share * std::log2(share));
		}
	}
	// Признаки окна
	std::vector <double> result;
	// Добавляем долю октетов ASCII
	result.push_back(static_cast <double> (ascii) / size);
	// Добавляем долю октетов продолжения
	result.push_back(static_cast <double> (continuation) / size);
	// Добавляем долю лидов двухоктетных символов
	result.push_back(static_cast <double> (second) / size);
	// Добавляем долю лидов трёхоктетных символов
	result.push_back(static_cast <double> (third) / size);
	// Добавляем долю лидов четырёхоктетных символов
	result.push_back(static_cast <double> (fourth) / size);
	// Добавляем энтропию октетов окна
	result.push_back(entropy);
	// Добавляем долю октетов, равных предыдущему октету
	result.push_back(static_cast <double> (repeats) / size);
	// Выводим признаки окна
	return result;
}
/**
 * @brief Проверка неотличимости вывода неверного пароля от окон корпуса обманки
 *
 * @details Метод и порог зафиксированы в протоколе до прогона: окно в 8192 октетов, две выборки
 *          по 2000 окон, семь признаков окна, двухвыборочный критерий Колмогорова–Смирнова
 *          с поправкой Бонферрони на семейство из семи признаков и предел относительной разницы
 *          медиан в пять процентов. При провале меняется модель, а не порог
 *
 */
TEST_F(HoneyTextFixture, WrongPasswordOutputIsIndistinguishable){
	// Длина окна в проверке
	const size_t window = 8192;
	// Число окон в каждой выборке
	const size_t samples = 2000;
	// Порог вероятности одного признака с поправкой Бонферрони
	const double alpha = (0.01 / static_cast <double> (FEATURES));
	// Предел относительной разницы медиан
	const double spread = 0.05;
	// Текст груза, который не пересекается с корпусом обманки
	const std::string unit = "Проверка различителя honey-контейнера на текстовом профиле модели. ";
	// Груз проверки
	std::vector <uint8_t> payload;
	/**
	 * Набираем груз из целых повторений текста
	 */
	for(size_t i = 0; i < 64; i++)
		// Добавляем очередное повторение текста в груз
		payload.insert(payload.end(), unit.begin(), unit.end());
	// Верное семя груза
	std::vector <uint8_t> right;
	// Кодируем груз в семя
	ASSERT_TRUE(this->_honey->encode(payload.data(), payload.size(), right, 16777216));
	// Пул случайных октетов для неверных семян
	std::vector <uint8_t> pool(0x100000);
	// Заполняем пул случайных октетов
	ASSERT_TRUE(nts::entropy::bytes(pool.data(), pool.size()));
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0;
	// Заполняем состояние генератора из источника энтропии
	ASSERT_TRUE(nts::entropy::bytes(reinterpret_cast <uint8_t *> (&state), sizeof(state)));
	// Состояние генератора обязано быть ненулевым
	state |= 0x01;
	// Выборки признаков окон корпуса обманки
	std::vector <double> corpus[FEATURES];
	// Выборки признаков окон вывода декодера
	std::vector <double> output[FEATURES];
	// Шаг обхода корпуса
	const size_t stride = ((this->_corpus.size() - window) / samples);
	// Буфер декодированного груза
	std::vector <uint8_t> back;
	/**
	 * Перебираем все окна обеих выборок
	 */
	for(size_t i = 0; i < samples; i++){
		// Начало окна в корпусе
		size_t begin = (i * stride);
		/**
		 * Сдвигаем начало окна к началу символа
		 */
		while((begin < this->_corpus.size()) && ((this->_corpus[begin] & 0xC0) == 0x80)) begin++;
		// Конец окна в корпусе
		size_t end = (begin + window);
		/**
		 * Сдвигаем конец окна к концу символа
		 */
		while((end < this->_corpus.size()) && ((this->_corpus[end] & 0xC0) == 0x80)) end++;
		// Окно корпуса обманки
		const std::vector <uint8_t> first(this->_corpus.begin() + static_cast <long> (begin), this->_corpus.begin() + static_cast <long> (end));
		// Признаки окна корпуса обманки
		const std::vector <double> firstFeatures = features(first);
		// Смещение неверного семени в пуле случайных октетов
		const size_t offset = (static_cast <size_t> (next(state)) % (pool.size() - right.size()));
		// Декодируем неверное семя в окно
		ASSERT_TRUE(this->_honey->decode(pool.data() + offset, right.size(), window, back));
		// Признаки окна вывода декодера
		const std::vector <double> secondFeatures = features(back);
		/**
		 * Перебираем все признаки окна
		 */
		for(size_t f = 0; f < FEATURES; f++){
			// Добавляем признак окна корпуса в выборку
			corpus[f].push_back(firstFeatures[f]);
			// Добавляем признак окна вывода в выборку
			output[f].push_back(secondFeatures[f]);
		}
	}
	/**
	 * Перебираем все признаки окна
	 */
	for(size_t f = 0; f < FEATURES; f++){
		// Обе выборки обязаны набрать заданное число окон
		ASSERT_EQ(corpus[f].size(), samples);
		ASSERT_EQ(output[f].size(), samples);
		// Медиана признака на окнах корпуса
		const double first = median(corpus[f]);
		// Медиана признака на окнах вывода декодера
		const double second = median(output[f]);
		// Относительная разница медиан
		const double difference = (std::fabs(first - second) / first);
		// Вероятность неразличимости выборок
		const double probability = ksTwoSample(corpus[f], output[f]);
		// Выборки обязаны быть статистически неразличимы
		EXPECT_GE(probability, alpha) << "признак " << f << ", корпус " << first << ", вывод " << second;
		// Разница медиан обязана укладываться в предел
		EXPECT_LE(difference, spread) << "признак " << f << ", корпус " << first << ", вывод " << second;
	}
}

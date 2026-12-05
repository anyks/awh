/**
 * @file timing.cpp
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
 * @brief Проверка независимости времени декодера от семени — две выборки времени на верном
 *        и неверном семени сравниваются двухвыборочным критерием Колмогорова–Смирнова
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <cmath>
#include <vector>
#include <string>
#include <cstdint>
#include <algorithm>
#include <chrono>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <entropy/entropy.hpp>
#include "honey.hpp"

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
 * @brief Функция вычисления вероятности неразличимости двух выборок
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
 * @brief Проверка независимости времени декодера от семени
 *
 * @details Верное семя есть семя груза, взятого из корпуса обманки, неверное — случайные
 *          октеты того же размера. Обе выборки собираются в одном цикле со случайным
 *          порядком, а семя перед замером копируется в общий буфер, чтобы раскладка памяти
 *          у выборок была одна и та же
 *
 */
TEST_F(HoneyFixture, DecoderTimeDoesNotDependOnSeed){
	// Длина груза в замере
	const size_t length = 8192;
	// Число прогонов каждой выборки
	const size_t runs = 10000;
	// Число прогревов декодера перед замером
	const size_t warmup = 500;
	// Груз, который кодируется верным семенем
	const std::vector <uint8_t> payload(this->_corpus.begin(), this->_corpus.begin() + static_cast <long> (length));
	// Верное семя
	std::vector <uint8_t> right;
	// Неверное семя
	std::vector <uint8_t> wrong;
	// Буфер, в который копируется семя перед замером
	std::vector <uint8_t> scratch;
	// Буфер декодированного груза
	std::vector <uint8_t> back;
	// Кодируем груз в верное семя
	ASSERT_TRUE(this->_honey->encode(payload.data(), length, right, 16777216));
	// Заполняем неверное семя случайными октетами того же размера
	wrong.assign(right.size(), 0x00);
	// Заполняем неверное семя случайными октетами
	ASSERT_TRUE(nts::entropy::bytes(wrong.data(), wrong.size()));
	/**
	 * Прогреваем декодер на верном семени
	 */
	for(size_t i = 0; i < warmup; i++){
		// Копируем верное семя в буфер замера
		scratch.assign(right.begin(), right.end());
		// Декодируем семя в груз
		ASSERT_TRUE(this->_honey->decode(scratch.data(), scratch.size(), length, back));
	}
	// Порядок прогонов: половина на верном семени, половина на неверном
	std::vector <uint8_t> order(2 * runs);
	/**
	 * Заполняем порядок прогонов чередованием выборок
	 */
	for(size_t i = 0; i < order.size(); i++)
		// Чередуем выборки в порядке прогонов
		order[i] = static_cast <uint8_t> (i & 0x01);
	// Состояние генератора перемешивания порядка прогонов
	uint64_t state = 0x243F6A8885A308D3;
	/**
	 * Перемешиваем порядок прогонов
	 */
	for(size_t i = (order.size() - 1); i > 0; i--){
		// Получаем очередное число генератора перемешивания
		const uint64_t value = next(state);
		// Позиция, с которой меняется очередной элемент порядка
		const size_t place = static_cast <size_t> ((value >> 16) % (i + 1));
		// Меняем местами очередной элемент порядка и выбранный
		std::swap(order[i], order[place]);
	}
	// Выборки времени декодера на верном и неверном семени
	std::vector <double> times[2];
	/**
	 * Перебираем все прогоны замера
	 */
	for(size_t i = 0; i < order.size(); i++){
		// Номер выборки, к которой относится прогон
		const size_t which = order[i];
		// Семя, которое декодируется в прогоне
		const std::vector <uint8_t> & origin = ((which == 0) ? right : wrong);
		// Копируем семя в буфер замера, чтобы раскладка памяти у выборок была общей
		scratch.assign(origin.begin(), origin.end());
		// Момент начала работы декодера
		const auto begin = std::chrono::steady_clock::now();
		// Декодируем семя в груз
		this->_honey->decode(scratch.data(), scratch.size(), length, back);
		// Момент завершения работы декодера
		const auto end = std::chrono::steady_clock::now();
		// Добавляем время прогона в выборку
		times[which].push_back(std::chrono::duration <double, std::micro> (end - begin).count());
	}
	// Обе выборки обязаны набрать не менее десяти тысяч прогонов
	ASSERT_GE(times[0].size(), runs);
	ASSERT_GE(times[1].size(), runs);
	// Медиана времени декодера на верном семени
	const double first = median(times[0]);
	// Медиана времени декодера на неверном семени
	const double second = median(times[1]);
	// Относительная разница медиан
	const double difference = (std::fabs(first - second) / first);
	// Вероятность неразличимости выборок
	const double probability = ksTwoSample(times[0], times[1]);
	// Выборки обязаны быть статистически неразличимы
	EXPECT_GE(probability, 0.01) << "верное " << first << " мкс, неверное " << second << " мкс";
	// Разница медиан обязана укладываться в два процента
	EXPECT_LE(difference, 0.02) << "верное " << first << " мкс, неверное " << second << " мкс";
}
/**
 * @brief Проверка независимости времени декодера текстового профиля от семени
 *
 * @details Верное семя есть семя груза, взятого из текстового корпуса обманки, неверное —
 *          случайные октеты того же размера. Метод и порог те же, что и у двоичного профиля:
 *          двухвыборочный критерий Колмогорова–Смирнова при p не ниже сотой и разница медиан
 *          не более двух процентов
 *
 */
TEST_F(HoneyTextFixture, TextDecoderTimeDoesNotDependOnSeed){
	// Длина груза в замере
	const size_t length = 8192;
	// Число прогонов каждой выборки
	const size_t runs = 10000;
	// Число прогревов декодера перед замером
	const size_t warmup = 500;
	// Начало груза в корпусе обманки
	size_t begin = 0;
	/**
	 * Сдвигаем начало груза к началу символа
	 */
	while((begin < this->_corpus.size()) && ((this->_corpus[begin] & 0xC0) == 0x80)) begin++;
	// Конец груза в корпусе обманки
	size_t end = (begin + length);
	/**
	 * Сдвигаем конец груза к концу символа
	 */
	while((end < this->_corpus.size()) && ((this->_corpus[end] & 0xC0) == 0x80)) end++;
	// Груз, который кодируется верным семенем
	const std::vector <uint8_t> payload(this->_corpus.begin() + static_cast <long> (begin), this->_corpus.begin() + static_cast <long> (end));
	// Верное семя
	std::vector <uint8_t> right;
	// Неверное семя
	std::vector <uint8_t> wrong;
	// Буфер, в который копируется семя перед замером
	std::vector <uint8_t> scratch;
	// Буфер декодированного груза
	std::vector <uint8_t> back;
	// Кодируем груз в верное семя
	ASSERT_TRUE(this->_honey->encode(payload.data(), payload.size(), right, 16777216));
	// Заполняем неверное семя случайными октетами того же размера
	wrong.assign(right.size(), 0x00);
	// Заполняем неверное семя случайными октетами
	ASSERT_TRUE(nts::entropy::bytes(wrong.data(), wrong.size()));
	/**
	 * Прогреваем декодер на верном семени
	 */
	for(size_t i = 0; i < warmup; i++){
		// Копируем верное семя в буфер замера
		scratch.assign(right.begin(), right.end());
		// Декодируем семя в груз
		ASSERT_TRUE(this->_honey->decode(scratch.data(), scratch.size(), payload.size(), back));
	}
	// Порядок прогонов: половина на верном семени, половина на неверном
	std::vector <uint8_t> order(2 * runs);
	/**
	 * Заполняем порядок прогонов чередованием выборок
	 */
	for(size_t i = 0; i < order.size(); i++)
		// Чередуем выборки в порядке прогонов
		order[i] = static_cast <uint8_t> (i & 0x01);
	// Состояние генератора перемешивания порядка прогонов
	uint64_t state = 0x243F6A8885A308D3;
	/**
	 * Перемешиваем порядок прогонов
	 */
	for(size_t i = (order.size() - 1); i > 0; i--){
		// Получаем очередное число генератора перемешивания
		const uint64_t value = next(state);
		// Позиция, с которой меняется очередной элемент порядка
		const size_t place = static_cast <size_t> ((value >> 16) % (i + 1));
		// Меняем местами очередной элемент порядка и выбранный
		std::swap(order[i], order[place]);
	}
	// Выборки времени декодера на верном и неверном семени
	std::vector <double> times[2];
	/**
	 * Перебираем все прогоны замера
	 */
	for(size_t i = 0; i < order.size(); i++){
		// Номер выборки, к которой относится прогон
		const size_t which = order[i];
		// Семя, которое декодируется в прогоне
		const std::vector <uint8_t> & origin = ((which == 0) ? right : wrong);
		// Копируем семя в буфер замера, чтобы раскладка памяти у выборок была общей
		scratch.assign(origin.begin(), origin.end());
		// Момент начала работы декодера
		const auto beginTime = std::chrono::steady_clock::now();
		// Декодируем семя в груз
		this->_honey->decode(scratch.data(), scratch.size(), payload.size(), back);
		// Момент завершения работы декодера
		const auto endTime = std::chrono::steady_clock::now();
		// Добавляем время прогона в выборку
		times[which].push_back(std::chrono::duration <double, std::micro> (endTime - beginTime).count());
	}
	// Обе выборки обязаны набрать не менее десяти тысяч прогонов
	ASSERT_GE(times[0].size(), runs);
	ASSERT_GE(times[1].size(), runs);
	// Медиана времени декодера на верном семени
	const double first = median(times[0]);
	// Медиана времени декодера на неверном семени
	const double second = median(times[1]);
	// Относительная разница медиан
	const double difference = (std::fabs(first - second) / first);
	// Вероятность неразличимости выборок
	const double probability = ksTwoSample(times[0], times[1]);
	// Выборки обязаны быть статистически неразличимы
	EXPECT_GE(probability, 0.01) << "верное " << first << " мкс, неверное " << second << " мкс";
	// Разница медиан обязана укладываться в два процента
	EXPECT_LE(difference, 0.02) << "верное " << first << " мкс, неверное " << second << " мкс";
}
/**
 * @brief Проверка неразличимости времени чтения контейнера на верном и неверном пароле
 *
 * @details Оба пароля проходят один и тот же вывод ключа Argon2id на одной соли и одно и то же
 *          покрытие поля семени гаммой, различаясь только выводом декодера, время которого от семени
 *          не зависит. Выборки собираются в одном цикле со случайным порядком, метод и порог те же,
 *          что и у замера декодера
 *
 */
TEST(HoneyContainerTiming, ReadTimeDoesNotDependOnPassword){
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Данные малого корпуса обманки
	std::vector <uint8_t> corpus(65536);
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x243F6A8885A308D3;
	/**
	 * Заполняем малый корпус обманки
	 */
	for(size_t i = 0; i < corpus.size(); i++){
		// Записываем очередной октет корпуса
		corpus[i] = static_cast <uint8_t> (next(state));
	}
	// Обучаем модель на малом корпусе обманки
	ASSERT_TRUE(awh::honey::train(awh::honey::profile_t::BINARY, corpus, model));
	// Длина груза в замере
	const size_t length = 4096;
	// Число прогонов каждой выборки
	const size_t runs = 4000;
	// Число прогревов чтения перед замером
	const size_t warmup = 400;
	// Груз записи
	const std::vector <uint8_t> payload(corpus.begin(), corpus.begin() + static_cast <long> (length));
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Строка верного пароля
	const std::string rightText = "верный пароль";
	// Строка неверного пароля
	const std::string wrongText = "чужой пароль";
	// Вид верного пароля
	const nts::view_t right(reinterpret_cast <const uint8_t *> (rightText.data()), rightText.size());
	// Вид неверного пароля
	const nts::view_t wrong(reinterpret_cast <const uint8_t *> (wrongText.data()), wrongText.size());
	// Контейнер записи
	std::vector <uint8_t> container;
	// Буфер декодированного груза
	std::vector <uint8_t> back;
	// Записываем контейнер
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, payload.data(), payload.size(), right, container, awh::honey::CONTAINER_LIMIT, 0, params));
	// Читаем контейнер на верном пароле
	ASSERT_TRUE(awh::honey::read(container.data(), container.size(), right, back));
	// Груз обязан совпасть с исходным
	ASSERT_EQ(back, payload);
	// Читаем контейнер на неверном пароле
	ASSERT_TRUE(awh::honey::read(container.data(), container.size(), wrong, back));
	// Длина вывода на неверном пароле обязана совпасть с длиной груза
	ASSERT_EQ(back.size(), payload.size());
	/**
	 * Прогреваем чтение на верном пароле
	 */
	for(size_t i = 0; i < warmup; i++)
		// Читаем контейнер на верном пароле
		awh::honey::read(container.data(), container.size(), right, back);
	// Порядок прогонов: половина на верном пароле, половина на неверном
	std::vector <uint8_t> order(2 * runs);
	/**
	 * Заполняем порядок прогонов чередованием выборок
	 */
	for(size_t i = 0; i < order.size(); i++)
		// Чередуем выборки в порядке прогонов
		order[i] = static_cast <uint8_t> (i & 0x01);
	// Состояние генератора перемешивания порядка прогонов
	uint64_t orderState = 0x243F6A8885A308D3;
	/**
	 * Перемешиваем порядок прогонов
	 */
	for(size_t i = (order.size() - 1); i > 0; i--){
		// Получаем очередное число генератора перемешивания
		const uint64_t value = next(orderState);
		// Позиция, с которой меняется очередной элемент порядка
		const size_t place = static_cast <size_t> ((value >> 16) % (i + 1));
		// Меняем местами очередной элемент порядка и выбранный
		std::swap(order[i], order[place]);
	}
	// Выборки времени чтения на верном и неверном пароле
	std::vector <double> times[2];
	/**
	 * Перебираем все прогоны замера
	 */
	for(size_t i = 0; i < order.size(); i++){
		// Номер выборки, к которой относится прогон
		const size_t which = order[i];
		// Пароль, на котором читается контейнер
		const nts::view_t & password = ((which == 0) ? right : wrong);
		// Момент начала чтения контейнера
		const auto beginTime = std::chrono::steady_clock::now();
		// Читаем контейнер
		awh::honey::read(container.data(), container.size(), password, back);
		// Момент завершения чтения контейнера
		const auto endTime = std::chrono::steady_clock::now();
		// Добавляем время прогона в выборку
		times[which].push_back(std::chrono::duration <double, std::micro> (endTime - beginTime).count());
	}
	// Обе выборки обязаны набрать не менее заданного числа прогонов
	ASSERT_GE(times[0].size(), runs);
	ASSERT_GE(times[1].size(), runs);
	// Медиана времени чтения на верном пароле
	const double first = median(times[0]);
	// Медиана времени чтения на неверном пароле
	const double second = median(times[1]);
	// Относительная разница медиан
	const double difference = (std::fabs(first - second) / first);
	// Вероятность неразличимости выборок
	const double probability = ksTwoSample(times[0], times[1]);
	// Выборки обязаны быть статистически неразличимы
	EXPECT_GE(probability, 0.01) << "верный " << first << " мкс, неверный " << second << " мкс";
	// Разница медиан обязана укладываться в два процента
	EXPECT_LE(difference, 0.02) << "верный " << first << " мкс, неверный " << second << " мкс";
}

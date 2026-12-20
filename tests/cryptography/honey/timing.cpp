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
 * @brief Проверка независимости времени декодера от семени — время на верном и неверном семени
 *        собирается парами, а разности внутри пар проверяются критерием Уилкоксона для связанных
 *        выборок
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
 * @brief Функция вероятности симметрии разностей внутри пар относительно нуля
 *
 * @details Применяется критерий Уилкоксона для связанных выборок: модули разностей ранжируются
 *          по возрастанию, сумма рангов положительных разностей сравнивается с ожиданием при
 *          симметрии относительно нуля, а вероятность считается нормальным приближением
 *          с поправкой на совпадения рангов и на непрерывность. Нулевые разности отбрасываются:
 *          сведений о сдвиге они не несут, а при квантованном времени их много, и оставленные
 *          в ранжировании они завышают ожидание суммы рангов
 *
 * @param differences разности времени внутри пар
 * @return            вероятность симметрии разностей относительно нуля
 *
 */
static double wilcoxon(const std::vector <double> & differences) noexcept {
	// Ненулевые разности внутри пар
	std::vector <double> values;
	// Резервируем место под ненулевые разности
	values.reserve(differences.size());
	/**
	 * Перебираем разности внутри пар
	 */
	for(size_t i = 0; i < differences.size(); i++){
		// Нулевая разность сведений о сдвиге не несёт и в ранжировании не участвует
		if(differences[i] != 0.0)
			// Записываем ненулевую разность
			values.push_back(differences[i]);
	}
	// Число пар с ненулевой разностью
	const size_t count = values.size();
	// Если таких пар нет
	if(count == 0)
		// Разности симметричны по определению
		return 1.0;
	// Модули разностей
	std::vector <double> modules;
	// Резервируем место под модули разностей
	modules.reserve(count);
	/**
	 * Перебираем ненулевые разности внутри пар
	 */
	for(size_t i = 0; i < count; i++)
		// Записываем модуль очередной разности
		modules.push_back(std::fabs(values[i]));
	// Упорядочиваем модули разностей по возрастанию
	std::sort(modules.begin(), modules.end());
	// Сумма рангов положительных разностей
	double positive = 0.0;
	/**
	 * Перебираем ненулевые разности внутри пар
	 */
	for(size_t i = 0; i < count; i++){
		// Модуль очередной разности
		const double module = std::fabs(values[i]);
		// Границы группы совпавших модулей
		const auto range = std::equal_range(modules.begin(), modules.end(), module);
		// Начало группы совпавших модулей
		const size_t start = static_cast <size_t> (range.first - modules.begin());
		// Конец группы совпавших модулей
		const size_t finish = static_cast <size_t> (range.second - modules.begin());
		// Ранг разности как среднее по группе совпадений
		const double rank = ((static_cast <double> (start + finish) + 1.0) / 2.0);
		// Если разность положительна
		if(values[i] > 0.0)
			// Добавляем её ранг к сумме положительных
			positive += rank;
	}
	// Поправка на совпадения рангов
	double ties = 0.0;
	// Позиция в упорядоченных модулях
	size_t position = 0;
	/**
	 * Перебираем упорядоченные модули, собирая группы совпадений
	 */
	while(position < count){
		// Граница очередной группы совпадений
		size_t finish = position;
		/**
		 * Пока модули совпадают, сдвигаем границу группы
		 */
		while((finish < count) && (modules[finish] == modules[position])) finish++;
		// Размер группы совпадений
		const double group = static_cast <double> (finish - position);
		// Добавляем поправку на совпадения рангов
		ties += ((group * group * group) - group);
		// Переходим к следующей группе совпадений
		position = finish;
	}
	// Ожидание суммы рангов при симметрии разностей
	const double expected = ((static_cast <double> (count) * static_cast <double> (count + 1)) / 4.0);
	// Разброс суммы рангов при симметрии разностей
	const double variance = (((static_cast <double> (count) * static_cast <double> (count + 1) * static_cast <double> ((2 * count) + 1)) / 24.0) - (ties / 48.0));
	// Если разброс вырожден
	if(variance <= 0.0)
		// Разности симметричны по определению
		return 1.0;
	// Отклонение суммы рангов от ожидания с поправкой на непрерывность
	const double deviation = (std::fabs(positive - expected) - 0.5);
	// Если отклонение не положительно
	if(deviation <= 0.0)
		// Разности симметричны по определению
		return 1.0;
	// Статистика критерия
	const double statistic = (deviation / std::sqrt(variance));
	// Выводим вероятность симметрии разностей относительно нуля
	return std::erfc(statistic / std::sqrt(2.0));
}

/**
 * @brief Проверка независимости времени декодера от семени
 *
 * @details Верное семя есть семя груза, взятого из корпуса обманки, неверное — случайные
 *          октеты того же размера. Замер идёт парами: оба семени идут вплотную друг к другу
 *          в случайном порядке внутри пары, поэтому дрейф среды измерения из разности
 *          вычитается. Разности внутри пар проверяются критерием Уилкоксона для связанных
 *          выборок, а семя перед замером копируется в общий буфер, чтобы раскладка памяти
 *          у выборок была одна и та же
 *
 */
TEST_F(HoneyFixture, DecoderTimeDoesNotDependOnSeed){
	// Длина груза в замере
	const size_t length = 8192;
	// Число прогонов каждой выборки
	const size_t runs = 4000;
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
	// Порядок прогонов: пары из верного и неверного семени
	std::vector <uint8_t> order((2 * runs), 0x00);
	// Номера выборок, которые идут первыми в парах
	std::vector <uint8_t> leaders(runs, 0x00);
	// Состояние генератора порядка внутри пары
	uint64_t state = 0x243F6A8885A308D3;
	/**
	 * Заполняем первые выборки пар: верная и неверная идут первыми поровну, иначе перекос порядка
	 * превращает эффект позиции внутри пары в систематический сдвиг разностей
	 */
	for(size_t i = 0; i < runs; i++)
		// Записываем первую выборку пары: до половины верная, дальше неверная
		leaders[i] = static_cast <uint8_t> ((i < (runs / 2)) ? 0x00 : 0x01);
	/**
	 * Перемешиваем первые выборки пар
	 */
	for(size_t i = (runs - 1); i > 0; i--){
		// Получаем очередное число генератора порядка
		const uint64_t value = next(state);
		// Номер пары, с которой меняемся местами
		const size_t other = static_cast <size_t> (value % (i + 1));
		// Меняем первые выборки пар местами
		std::swap(leaders[i], leaders[other]);
	}
	/**
	 * Заполняем порядок прогонов: обе выборки внутри пары в случайном порядке
	 */
	for(size_t i = 0; i < runs; i++){
		// Номер выборки, которая идёт первой в паре
		const uint8_t leading = leaders[i];
		// Номер выборки, которая идёт второй в паре
		const uint8_t trailing = (leading ^ 0x01);
		// Записываем первое семя пары
		order[(2 * i)] = leading;
		// Записываем второе семя пары
		order[(2 * i) + 1] = trailing;
	}
	// Выборки времени декодера на верном и неверном семени
	std::vector <double> times[2];
	// Разности времени внутри пар
	std::vector <double> differences;
	/**
	 * Перебираем все пары замера
	 */
	for(size_t i = 0; i < runs; i++){
		// Время декодера на верном и неверном семени в паре
		double measured[2] = {0.0, 0.0};
		/**
		 * Перебираем оба прогона пары
		 */
		for(size_t step = 0; step < 2; step++){
			// Номер выборки, к которой относится прогон
			const size_t which = order[(2 * i) + step];
			// Семя, которое декодируется в прогоне
			const std::vector <uint8_t> & origin = ((which == 0) ? right : wrong);
			// Копируем семя в буфер замера, чтобы раскладка памяти у выборок была общей
			scratch.assign(origin.begin(), origin.end());
			// Момент начала работы декодера
			const auto beginTime = std::chrono::steady_clock::now();
			// Декодируем семя в груз
			this->_honey->decode(scratch.data(), scratch.size(), length, back);
			// Момент завершения работы декодера
			const auto endTime = std::chrono::steady_clock::now();
			// Записываем время прогона в пару
			measured[which] = std::chrono::duration <double, std::micro> (endTime - beginTime).count();
		}
		// Добавляем время верного семени в первую выборку
		times[0].push_back(measured[0]);
		// Добавляем время неверного семени во вторую выборку
		times[1].push_back(measured[1]);
		// Добавляем разность времени внутри пары
		differences.push_back((measured[0] - measured[1]));
	}
	// Обе выборки обязаны набрать не менее четырёх тысяч прогонов
	ASSERT_GE(times[0].size(), runs);
	ASSERT_GE(times[1].size(), runs);
	// Медиана времени декодера на верном семени
	const double first = median(times[0]);
	// Медиана времени декодера на неверном семени
	const double second = median(times[1]);
	// Относительная разница медиан
	const double difference = (std::fabs(first - second) / first);
	// Вероятность симметрии разностей внутри пар
	const double probability = wilcoxon(differences);
	// Разности внутри пар обязаны быть симметричны относительно нуля
	EXPECT_GE(probability, 0.01) << "верное " << first << " мкс, неверное " << second << " мкс";
	// Разница медиан обязана укладываться в два процента
	EXPECT_LE(difference, 0.02) << "верное " << first << " мкс, неверное " << second << " мкс";
}
/**
 * @brief Проверка независимости времени декодера текстового профиля от семени
 *
 * @details Верное семя есть семя груза, взятого из текстового корпуса обманки, неверное —
 *          случайные октеты того же размера. Метод и порог те же, что и у двоичного профиля:
 *          парный замер, критерий Уилкоксона для связанных выборок при p не ниже сотой и
 *          разница медиан не более двух процентов
 *
 */
TEST_F(HoneyTextFixture, TextDecoderTimeDoesNotDependOnSeed){
	// Длина груза в замере
	const size_t length = 8192;
	// Число прогонов каждой выборки
	const size_t runs = 4000;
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
	// Порядок прогонов: пары из верного и неверного семени
	std::vector <uint8_t> order((2 * runs), 0x00);
	// Номера выборок, которые идут первыми в парах
	std::vector <uint8_t> leaders(runs, 0x00);
	// Состояние генератора порядка внутри пары
	uint64_t state = 0x243F6A8885A308D3;
	/**
	 * Заполняем первые выборки пар: верная и неверная идут первыми поровну, иначе перекос порядка
	 * превращает эффект позиции внутри пары в систематический сдвиг разностей
	 */
	for(size_t i = 0; i < runs; i++)
		// Записываем первую выборку пары: до половины верная, дальше неверная
		leaders[i] = static_cast <uint8_t> ((i < (runs / 2)) ? 0x00 : 0x01);
	/**
	 * Перемешиваем первые выборки пар
	 */
	for(size_t i = (runs - 1); i > 0; i--){
		// Получаем очередное число генератора порядка
		const uint64_t value = next(state);
		// Номер пары, с которой меняемся местами
		const size_t other = static_cast <size_t> (value % (i + 1));
		// Меняем первые выборки пар местами
		std::swap(leaders[i], leaders[other]);
	}
	/**
	 * Заполняем порядок прогонов: обе выборки внутри пары в случайном порядке
	 */
	for(size_t i = 0; i < runs; i++){
		// Номер выборки, которая идёт первой в паре
		const uint8_t leading = leaders[i];
		// Номер выборки, которая идёт второй в паре
		const uint8_t trailing = (leading ^ 0x01);
		// Записываем первое семя пары
		order[(2 * i)] = leading;
		// Записываем второе семя пары
		order[(2 * i) + 1] = trailing;
	}
	// Выборки времени декодера на верном и неверном семени
	std::vector <double> times[2];
	// Разности времени внутри пар
	std::vector <double> differences;
	/**
	 * Перебираем все пары замера
	 */
	for(size_t i = 0; i < runs; i++){
		// Время декодера на верном и неверном семени в паре
		double measured[2] = {0.0, 0.0};
		/**
		 * Перебираем оба прогона пары
		 */
		for(size_t step = 0; step < 2; step++){
			// Номер выборки, к которой относится прогон
			const size_t which = order[(2 * i) + step];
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
			// Записываем время прогона в пару
			measured[which] = std::chrono::duration <double, std::micro> (endTime - beginTime).count();
		}
		// Добавляем время верного семени в первую выборку
		times[0].push_back(measured[0]);
		// Добавляем время неверного семени во вторую выборку
		times[1].push_back(measured[1]);
		// Добавляем разность времени внутри пары
		differences.push_back((measured[0] - measured[1]));
	}
	// Обе выборки обязаны набрать не менее четырёх тысяч прогонов
	ASSERT_GE(times[0].size(), runs);
	ASSERT_GE(times[1].size(), runs);
	// Медиана времени декодера на верном семени
	const double first = median(times[0]);
	// Медиана времени декодера на неверном семени
	const double second = median(times[1]);
	// Относительная разница медиан
	const double difference = (std::fabs(first - second) / first);
	// Вероятность симметрии разностей внутри пар
	const double probability = wilcoxon(differences);
	// Разности внутри пар обязаны быть симметричны относительно нуля
	EXPECT_GE(probability, 0.01) << "верное " << first << " мкс, неверное " << second << " мкс";
	// Разница медиан обязана укладываться в два процента
	EXPECT_LE(difference, 0.02) << "верное " << first << " мкс, неверное " << second << " мкс";
}
/**
 * @brief Проверка неразличимости времени чтения контейнера на верном и неверном пароле
 *
 * @details Оба пароля проходят один и тот же вывод ключа Argon2id на одной соли и одно и то же
 *          покрытие поля семени гаммой, различаясь только выводом декодера, время которого от семени
 *          не зависит. Замер идёт парами в случайном порядке внутри пары, метод и порог те же,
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
	// Порядок прогонов: пары из верного и неверного пароля
	std::vector <uint8_t> order((2 * runs), 0x00);
	// Номера выборок, которые идут первыми в парах
	std::vector <uint8_t> leaders(runs, 0x00);
	// Состояние генератора порядка внутри пары
	uint64_t orderState = 0x243F6A8885A308D3;
	/**
	 * Заполняем первые выборки пар: верная и неверная идут первыми поровну, иначе перекос порядка
	 * превращает эффект позиции внутри пары в систематический сдвиг разностей
	 */
	for(size_t i = 0; i < runs; i++)
		// Записываем первую выборку пары: до половины верная, дальше неверная
		leaders[i] = static_cast <uint8_t> ((i < (runs / 2)) ? 0x00 : 0x01);
	/**
	 * Перемешиваем первые выборки пар
	 */
	for(size_t i = (runs - 1); i > 0; i--){
		// Получаем очередное число генератора порядка
		const uint64_t value = next(orderState);
		// Номер пары, с которой меняемся местами
		const size_t other = static_cast <size_t> (value % (i + 1));
		// Меняем первые выборки пар местами
		std::swap(leaders[i], leaders[other]);
	}
	/**
	 * Заполняем порядок прогонов: обе выборки внутри пары в случайном порядке
	 */
	for(size_t i = 0; i < runs; i++){
		// Номер выборки, которая идёт первой в паре
		const uint8_t leading = leaders[i];
		// Номер выборки, которая идёт второй в паре
		const uint8_t trailing = (leading ^ 0x01);
		// Записываем первый пароль пары
		order[(2 * i)] = leading;
		// Записываем второй пароль пары
		order[(2 * i) + 1] = trailing;
	}
	// Выборки времени чтения на верном и неверном пароле
	std::vector <double> times[2];
	// Разности времени внутри пар
	std::vector <double> differences;
	/**
	 * Перебираем все пары замера
	 */
	for(size_t i = 0; i < runs; i++){
		// Время чтения на верном и неверном пароле в паре
		double measured[2] = {0.0, 0.0};
		/**
		 * Перебираем оба прогона пары
		 */
		for(size_t step = 0; step < 2; step++){
			// Номер выборки, к которой относится прогон
			const size_t which = order[(2 * i) + step];
			// Пароль, на котором читается контейнер
			const nts::view_t & password = ((which == 0) ? right : wrong);
			// Момент начала чтения контейнера
			const auto beginTime = std::chrono::steady_clock::now();
			// Читаем контейнер
			awh::honey::read(container.data(), container.size(), password, back);
			// Момент завершения чтения контейнера
			const auto endTime = std::chrono::steady_clock::now();
			// Записываем время прогона в пару
			measured[which] = std::chrono::duration <double, std::micro> (endTime - beginTime).count();
		}
		// Добавляем время верного пароля в первую выборку
		times[0].push_back(measured[0]);
		// Добавляем время неверного пароля во вторую выборку
		times[1].push_back(measured[1]);
		// Добавляем разность времени внутри пары
		differences.push_back((measured[0] - measured[1]));
	}
	// Обе выборки обязаны набрать не менее четырёх тысяч прогонов
	ASSERT_GE(times[0].size(), runs);
	ASSERT_GE(times[1].size(), runs);
	// Медиана времени чтения на верном пароле
	const double first = median(times[0]);
	// Медиана времени чтения на неверном пароле
	const double second = median(times[1]);
	// Относительная разница медиан
	const double difference = (std::fabs(first - second) / first);
	// Вероятность симметрии разностей внутри пар
	const double probability = wilcoxon(differences);
	// Разности внутри пар обязаны быть симметричны относительно нуля
	EXPECT_GE(probability, 0.01) << "верный " << first << " мкс, неверный " << second << " мкс";
	// Разница медиан обязана укладываться в два процента
	EXPECT_LE(difference, 0.02) << "верный " << first << " мкс, неверный " << second << " мкс";
}

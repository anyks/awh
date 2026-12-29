/**
 * @file container.cpp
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
 * @brief Тесты формата honey-контейнера: обратимость, размер контейнера, предел без усечения,
 *        отказ на мутациях заголовка, поля политики вне вывода, соль и параметры как открытый вход,
 *        подпись и текстовый профиль
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <vector>
#include <string>
#include <utility>
#include <cstdint>
#include <cstring>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <nts/sign/ed25519.hpp>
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
 * @brief Функция получения груза заданной длины
 *
 * @param length длина груза в октетах
 * @param state  состояние генератора псевдослучайных чисел
 * @return       груз заданной длины
 *
 */
static std::vector <uint8_t> payloadOf(const size_t length, uint64_t & state) {
	// Груз заданной длины
	std::vector <uint8_t> payload(length);
	/**
	 * Заполняем груз
	 */
	for(size_t i = 0; i < length; i++){
		// Записываем очередной октет груза
		payload[i] = static_cast <uint8_t> (next(state));
	}
	// Выводим груз
	return payload;
}
/**
 * @brief Функция обучения модели на малом корпусе обманки
 *
 * @param profile профиль модели
 * @param model   квантованная статистика модели
 * @return        признак того, что модель обучена
 *
 */
static bool trained(const awh::honey::profile_t profile, awh::honey::model_t & model) {
	// Данные малого корпуса обманки
	std::vector <uint8_t> data(65536);
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x2545F4914F6CDD1D;
	/**
	 * Заполняем малый корпус обманки
	 */
	for(size_t i = 0; i < data.size(); i++){
		// Записываем очередной октет корпуса
		data[i] = static_cast <uint8_t> (next(state));
	}
	// Обучаем модель на малом корпусе обманки
	return awh::honey::train(profile, data, model);
}
/**
 * @brief Функция обучения текстовой модели на малом текстовом корпусе
 *
 * @param model квантованная статистика модели
 * @return      признак того, что модель обучена
 *
 */
static bool trainedText(awh::honey::model_t & model) {
	// Строка текстового корпуса
	const std::string text = "Обманка honey-контейнера держит статистику только на корпусе обманки. ";
	// Данные малого текстового корпуса
	std::vector <uint8_t> data;
	/**
	 * Набираем малый текстовый корпус
	 */
	while(data.size() < 65536){
		// Дописываем строку в корпус
		data.insert(data.end(), text.begin(), text.end());
	}
	// Обучаем модель на малом текстовом корпусе
	return awh::honey::train(awh::honey::profile_t::TEXT, data, model);
}
/**
 * @brief Функция получения вида пароля из строки
 *
 * @param text строка пароля
 * @return      вид пароля
 *
 */
static nts::view_t viewOf(const std::string & text) {
	// Вид пароля
	return nts::view_t(reinterpret_cast <const uint8_t *> (text.data()), text.size());
}
/**
 * @brief Функция получения копии контейнера с изменённым октетом
 *
 * @details Если октет уже равен заданному значению, запись была бы пустой мутацией: контейнер
 *          не меняется, и проверка приняла бы исходный контейнер за изменённый. Поля соли и
 *          подписи случайны, поэтому совпадение там возможно - в таком случае пишется соседнее
 *          значение, у которого переключён младший разряд
 *
 * @param container контейнер, копию которого берём
 * @param offset    смещение изменяемого октета
 * @param value     новое значение октета
 * @return          копия контейнера с изменённым октетом
 *
 */
static std::vector <uint8_t> mutated(const std::vector <uint8_t> & container, const size_t offset, const uint8_t value) {
	// Копия контейнера
	std::vector <uint8_t> copy = container;
	// Значение, которое пишется в октет: пустая мутация недопустима
	const uint8_t fresh = ((container[offset] == value) ? static_cast <uint8_t> (value ^ 0x01) : value);
	// Правим октет копии контейнера
	copy[offset] = fresh;
	// Выводим копию контейнера
	return copy;
}
/**
 * @brief Тест обратимости записи и чтения контейнера
 *
 */
TEST(HoneyContainer, RoundTripRecoversPayload){
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Обучаем модель на малом корпусе обманки
	ASSERT_TRUE(trained(awh::honey::profile_t::BINARY, model));
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x1122334455667788;
	// Груз записи
	const std::vector <uint8_t> payload = payloadOf(8192, state);
	// Строка пароля
	const std::string text = "пароль";
	// Вид пароля
	const nts::view_t password = viewOf(text);
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Контейнер записи
	std::vector <uint8_t> container;
	// Записываем контейнер
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, payload.data(), payload.size(), password, container, awh::honey::CONTAINER_LIMIT, 0, params));
	// Размер контейнера обязан сложиться из заголовка, таблицы модели и поля семени
	ASSERT_EQ(container.size(), (awh::honey::HEADER + (model.size() * sizeof(uint16_t)) + awh::honey::field(payload.size())));
	// Поле семени обязано зависеть только от длины груза
	ASSERT_EQ(awh::honey::field(payload.size()), ((payload.size() * 2) + awh::honey::FIELD));
	// Груз чтения
	std::vector <uint8_t> back;
	// Читаем контейнер
	ASSERT_TRUE(awh::honey::read(container.data(), container.size(), password, back));
	// Груз обязан совпасть с исходным
	EXPECT_EQ(back, payload);
}
/**
 * @brief Тест обратимости пустого груза
 *
 */
TEST(HoneyContainer, EmptyPayloadRoundTrip){
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Обучаем модель на малом корпусе обманки
	ASSERT_TRUE(trained(awh::honey::profile_t::BINARY, model));
	// Строка пароля
	const std::string text = "пароль";
	// Вид пароля
	const nts::view_t password = viewOf(text);
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Контейнер записи
	std::vector <uint8_t> container;
	// Записываем контейнер пустого груза
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, nullptr, 0, password, container, awh::honey::CONTAINER_LIMIT, 0, params));
	// Поле семени пустого груза обязано равняться постоянной части
	ASSERT_EQ(awh::honey::field(0), awh::honey::FIELD);
	// Груз чтения
	std::vector <uint8_t> back(11, 0xEE);
	// Читаем контейнер
	ASSERT_TRUE(awh::honey::read(container.data(), container.size(), password, back));
	// Груз обязан оказаться пустым
	EXPECT_TRUE(back.empty());
}
/**
 * @brief Тест отказа по пределу размера до записи
 *
 */
TEST(HoneyContainer, LimitIsRefusedBeforeWriting){
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Обучаем модель на малом корпусе обманки
	ASSERT_TRUE(trained(awh::honey::profile_t::BINARY, model));
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x8877665544332211;
	// Груз записи
	const std::vector <uint8_t> payload = payloadOf(8192, state);
	// Строка пароля
	const std::string text = "пароль";
	// Вид пароля
	const nts::view_t password = viewOf(text);
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Размер контейнера без единицы
	const size_t limit = ((awh::honey::HEADER + (model.size() * sizeof(uint16_t)) + awh::honey::field(payload.size())) - 1);
	// Контейнер записи
	std::vector <uint8_t> container(11, 0xEE);
	// Записываем контейнер в предел, которого не хватает
	EXPECT_FALSE(awh::honey::write(awh::honey::profile_t::BINARY, model, payload.data(), payload.size(), password, container, limit, 0, params));
	// Усечённого контейнера не бывает
	EXPECT_TRUE(container.empty());
	// Записываем контейнер в предел, которого хватает
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, payload.data(), payload.size(), password, container, (limit + 1), 0, params));
	// Размер контейнера обязан уложиться в предел
	EXPECT_LE(container.size(), (limit + 1));
}
/**
 * @brief Тест зависимости поля семени только от длины груза
 *
 */
TEST(HoneyContainer, FieldDependsOnLengthOnly){
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Обучаем модель на малом корпусе обманки
	ASSERT_TRUE(trained(awh::honey::profile_t::BINARY, model));
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x0BADF00DDEADBEEF;
	// Первый груз одной длины
	const std::vector <uint8_t> first = payloadOf(4096, state);
	// Второй груз той же длины
	const std::vector <uint8_t> second = payloadOf(4096, state);
	// Третий груз другой длины
	const std::vector <uint8_t> third = payloadOf(2048, state);
	// Строка пароля
	const std::string text = "пароль";
	// Вид пароля
	const nts::view_t password = viewOf(text);
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Контейнер первого груза
	std::vector <uint8_t> one;
	// Контейнер второго груза
	std::vector <uint8_t> two;
	// Контейнер третьего груза
	std::vector <uint8_t> three;
	// Записываем контейнер первого груза
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, first.data(), first.size(), password, one, awh::honey::CONTAINER_LIMIT, 0, params));
	// Записываем контейнер второго груза
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, second.data(), second.size(), password, two, awh::honey::CONTAINER_LIMIT, 0, params));
	// Записываем контейнер третьего груза
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, third.data(), third.size(), password, three, awh::honey::CONTAINER_LIMIT, 0, params));
	// Размеры контейнеров грузов одной длины обязаны совпасть
	ASSERT_EQ(one.size(), two.size());
	// Размер контейнера груза другой длины обязан отличаться
	EXPECT_NE(one.size(), three.size());
	// Поле семени обязано зависеть только от длины груза
	EXPECT_EQ(awh::honey::field(4096), ((4096 * 2) + awh::honey::FIELD));
	// Поле семени обязано зависеть только от длины груза
	EXPECT_EQ(awh::honey::field(2048), ((2048 * 2) + awh::honey::FIELD));
}
/**
 * @brief Тест отказа на мутациях полей заголовка
 *
 */
TEST(HoneyContainer, HeaderMutationsAreRefused){
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Обучаем модель на малом корпусе обманки
	ASSERT_TRUE(trained(awh::honey::profile_t::BINARY, model));
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0xCAFE0BEEF0CACC1A;
	// Груз записи
	const std::vector <uint8_t> payload = payloadOf(1024, state);
	// Строка верного пароля
	const std::string right = "пароль";
	// Строка неверного пароля
	const std::string wrong = "чужой";
	// Вид верного пароля
	const nts::view_t password = viewOf(right);
	// Вид неверного пароля
	const nts::view_t foreign = viewOf(wrong);
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Контейнер записи
	std::vector <uint8_t> container;
	// Записываем контейнер
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, payload.data(), payload.size(), password, container, awh::honey::CONTAINER_LIMIT, 0, params));
	// Мутации заголовка, которые обязаны давать отказ
	const std::vector <std::pair <size_t, uint8_t>> mutations = {
		{0x00, 0x00}, {0x08, 0x02}, {0x09, 0x02}, {0x0A, 0x00}, {0x0B, 0x02},
		{0x10, 0xFF}, {0x1B, 0x7F}, {0x1C, 0x00}, {0x20, 0x00}, {0x34, 0xFF}, {0x3C, 0xFF}
	};
	// Груз чтения
	std::vector <uint8_t> back;
	/**
	 * Перебираем мутации заголовка
	 */
	for(const auto & mutation : mutations){
		// Копия контейнера с мутацией заголовка
		const std::vector <uint8_t> broken = mutated(container, mutation.first, mutation.second);
		// Мутация заголовка обязана давать отказ на верном пароле
		EXPECT_FALSE(awh::honey::read(broken.data(), broken.size(), password, back));
		// Мутация заголовка обязана давать отказ на неверном пароле
		EXPECT_FALSE(awh::honey::read(broken.data(), broken.size(), foreign, back));
	}
}
/**
 * @brief Тест независимости вывода от полей политики
 *
 */
TEST(HoneyContainer, PolicyDoesNotChangeOutput){
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Обучаем модель на малом корпусе обманки
	ASSERT_TRUE(trained(awh::honey::profile_t::BINARY, model));
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x00FF00FF00FF00FF;
	// Груз записи
	const std::vector <uint8_t> payload = payloadOf(2048, state);
	// Строка пароля
	const std::string text = "пароль";
	// Вид пароля
	const nts::view_t password = viewOf(text);
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Контейнер с пустыми полями политики
	std::vector <uint8_t> plain;
	// Контейнер с заполненными полями политики
	std::vector <uint8_t> marked;
	// Записываем контейнер с пустыми полями политики
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, payload.data(), payload.size(), password, plain, awh::honey::CONTAINER_LIMIT, 0, params));
	// Записываем контейнер с заполненными полями политики
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, payload.data(), payload.size(), password, marked, awh::honey::CONTAINER_LIMIT, 0xDEADBEEF, params));
	// Копия контейнера с изменёнными полями политики
	const std::vector <uint8_t> broken = mutated(plain, 0x0C, 0xA5);
	// Груз контейнера с пустыми полями политики
	std::vector <uint8_t> first;
	// Груз контейнера с заполненными полями политики
	std::vector <uint8_t> second;
	// Груз контейнера с изменёнными полями политики
	std::vector <uint8_t> third;
	// Читаем контейнер с пустыми полями политики
	ASSERT_TRUE(awh::honey::read(plain.data(), plain.size(), password, first));
	// Читаем контейнер с заполненными полями политики
	ASSERT_TRUE(awh::honey::read(marked.data(), marked.size(), password, second));
	// Читаем контейнер с изменёнными полями политики
	ASSERT_TRUE(awh::honey::read(broken.data(), broken.size(), password, third));
	// Поля политики на вывод не влияют
	EXPECT_EQ(first, payload);
	// Поля политики на вывод не влияют
	EXPECT_EQ(second, payload);
	// Поля политики на вывод не влияют
	EXPECT_EQ(third, payload);
}
/**
 * @brief Тест соли и параметров вывода ключа как открытого входа
 *
 */
TEST(HoneyContainer, SaltAndParamsAreOpenInput){
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Обучаем модель на малом корпусе обманки
	ASSERT_TRUE(trained(awh::honey::profile_t::BINARY, model));
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x5A5A5A5AA5A5A5A5;
	// Груз записи
	const std::vector <uint8_t> payload = payloadOf(1024, state);
	// Строка пароля
	const std::string text = "пароль";
	// Вид пароля
	const nts::view_t password = viewOf(text);
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Контейнер записи
	std::vector <uint8_t> container;
	// Записываем контейнер
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, payload.data(), payload.size(), password, container, awh::honey::CONTAINER_LIMIT, 0, params));
	// Копия контейнера с изменённой солью
	const std::vector <uint8_t> salted = mutated(container, 0x24, 0x5A);
	// Копия контейнера с изменённым числом проходов
	const std::vector <uint8_t> passed = mutated(container, 0x1C, 0x02);
	// Вывод на изменённой соли
	std::vector <uint8_t> first;
	// Вывод на изменённом числе проходов
	std::vector <uint8_t> second;
	// Соль открыта: чтение даёт вывод, а не отказ
	ASSERT_TRUE(awh::honey::read(salted.data(), salted.size(), password, first));
	// Число проходов открыто: чтение даёт вывод, а не отказ
	ASSERT_TRUE(awh::honey::read(passed.data(), passed.size(), password, second));
	// Длина вывода на изменённой соли обязана совпасть с длиной груза
	ASSERT_EQ(first.size(), payload.size());
	// Длина вывода на изменённом числе проходов обязана совпасть с длиной груза
	ASSERT_EQ(second.size(), payload.size());
	// Вывод на изменённой соли не обязан совпасть с грузом
	EXPECT_NE(first, payload);
	// Вывод на изменённом числе проходов не обязан совпасть с грузом
	EXPECT_NE(second, payload);
}
/**
 * @brief Тест подписи контейнера
 *
 */
TEST(HoneyContainer, SignatureRoundTrip){
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Обучаем модель на малом корпусе обманки
	ASSERT_TRUE(trained(awh::honey::profile_t::BINARY, model));
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x33CC6699F00F0F0F;
	// Груз записи
	const std::vector <uint8_t> payload = payloadOf(1024, state);
	// Строка пароля
	const std::string text = "пароль";
	// Вид пароля
	const nts::view_t password = viewOf(text);
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Модуль подписи
	nts::sign::ed25519_t signer;
	// Модуль чужой подписи
	nts::sign::ed25519_t alien;
	// Зерно ключа подписи
	uint8_t secret[32];
	// Открытый ключ проверки подписи
	uint8_t key[32];
	// Чужое зерно ключа подписи
	uint8_t seed[32];
	// Чужой открытый ключ проверки подписи
	uint8_t foreign[32];
	// Порождаем ключ подписи
	ASSERT_TRUE(signer.generate(secret, sizeof(secret)));
	// Получаем открытый ключ проверки подписи
	ASSERT_TRUE(signer.key(key, sizeof(key)));
	// Порождаем чужой ключ подписи
	ASSERT_TRUE(alien.generate(seed, sizeof(seed)));
	// Получаем чужой открытый ключ проверки подписи
	ASSERT_TRUE(alien.key(foreign, sizeof(foreign)));
	// Подписанный контейнер
	std::vector <uint8_t> signed_;
	// Неподписанный контейнер
	std::vector <uint8_t> plain;
	// Записываем подписанный контейнер
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, payload.data(), payload.size(), password, signed_, awh::honey::CONTAINER_LIMIT, 0, params, nts::view_t(secret, sizeof(secret))));
	// Записываем неподписанный контейнер
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, payload.data(), payload.size(), password, plain, awh::honey::CONTAINER_LIMIT, 0, params));
	// Копия подписанного контейнера с изменённой подписью
	const std::vector <uint8_t> broken = mutated(signed_, 0x44, 0x5A);
	// Груз чтения
	std::vector <uint8_t> back;
	// Читаем подписанный контейнер на верном ключе проверки
	ASSERT_TRUE(awh::honey::read(signed_.data(), signed_.size(), password, back, nts::view_t(key, sizeof(key))));
	// Груз обязан совпасть с исходным
	EXPECT_EQ(back, payload);
	// Читаем подписанный контейнер без ключа проверки
	EXPECT_FALSE(awh::honey::read(signed_.data(), signed_.size(), password, back));
	// Читаем подписанный контейнер на чужом ключе проверки
	EXPECT_FALSE(awh::honey::read(signed_.data(), signed_.size(), password, back, nts::view_t(foreign, sizeof(foreign))));
	// Читаем подписанный контейнер с изменённой подписью
	EXPECT_FALSE(awh::honey::read(broken.data(), broken.size(), password, back, nts::view_t(key, sizeof(key))));
	// Читаем неподписанный контейнер с ключом проверки
	ASSERT_TRUE(awh::honey::read(plain.data(), plain.size(), password, back, nts::view_t(key, sizeof(key))));
	// Груз обязан совпасть с исходным
	EXPECT_EQ(back, payload);
}
/**
 * @brief Тест обратимости текстового профиля
 *
 */
TEST(HoneyContainer, TextProfileRoundTrip){
	// Квантованная статистика текстовой модели
	awh::honey::model_t model;
	// Обучаем текстовую модель на малом текстовом корпусе
	ASSERT_TRUE(trainedText(model));
	// Строка груза
	const std::string text = "Груз honey-контейнера в текстовом профиле. ";
	// Груз записи
	std::vector <uint8_t> payload;
	/**
	 * Набираем груз из строки
	 */
	while(payload.size() < 2048){
		// Дописываем строку в груз
		payload.insert(payload.end(), text.begin(), text.end());
	}
	// Строка верного пароля
	const std::string right = "пароль";
	// Строка неверного пароля
	const std::string wrong = "чужой";
	// Вид верного пароля
	const nts::view_t password = viewOf(right);
	// Вид неверного пароля
	const nts::view_t foreign = viewOf(wrong);
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Контейнер записи
	std::vector <uint8_t> container;
	// Записываем контейнер
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::TEXT, model, payload.data(), payload.size(), password, container, awh::honey::CONTAINER_LIMIT, 0, params));
	// Груз на верном пароле
	std::vector <uint8_t> back;
	// Читаем контейнер на верном пароле
	ASSERT_TRUE(awh::honey::read(container.data(), container.size(), password, back));
	// Груз обязан совпасть с исходным
	EXPECT_EQ(back, payload);
	// Вывод на неверном пароле
	std::vector <uint8_t> decoy;
	// Читаем контейнер на неверном пароле
	ASSERT_TRUE(awh::honey::read(container.data(), container.size(), foreign, decoy));
	// Длина вывода на неверном пароле обязана совпасть с длиной груза
	EXPECT_EQ(decoy.size(), payload.size());
	// Вывод на неверном пароле не обязан совпасть с грузом
	EXPECT_NE(decoy, payload);
}

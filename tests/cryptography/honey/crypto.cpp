/**
 * @file crypto.cpp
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
 * @brief Тесты криптографии honey-контейнера: новая соль на каждую запись, вывод на неверном пароле,
 *        границы параметров вывода ключа, подпись до вывода ключа, снятие тайны ключа со склада
 *        и покрытие поля гаммой со смещением
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <vector>
#include <string>
#include <cstdint>
#include <cstring>
#include <chrono>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <nts/sign/ed25519.hpp>
#include "../../../include/cryptography/vault.hpp"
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
 * @details Малый корпус держит тесты быстрыми: статистика таблицы от объёма корпуса не зависит,
 *          а таблица получается того же размера, что и на полном корпусе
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
 * @brief Тест различия двух записей одного груза
 *
 */
TEST(HoneyCrypto, TwoWritesOfOnePayloadDiffer){
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Обучаем модель на малом корпусе обманки
	ASSERT_TRUE(trained(awh::honey::profile_t::BINARY, model));
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x9E3779B97F4A7C15;
	// Груз записи
	const std::vector <uint8_t> payload = payloadOf(4096, state);
	// Строка пароля
	const std::string text = "пароль";
	// Вид пароля
	const nts::view_t password = viewOf(text);
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Первый контейнер одного груза
	std::vector <uint8_t> first;
	// Второй контейнер одного груза
	std::vector <uint8_t> second;
	// Записываем первый контейнер
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, payload.data(), payload.size(), password, first, awh::honey::CONTAINER_LIMIT, 0, params));
	// Записываем второй контейнер
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, payload.data(), payload.size(), password, second, awh::honey::CONTAINER_LIMIT, 0, params));
	// Размеры контейнеров одного груза обязаны совпасть
	ASSERT_EQ(first.size(), second.size());
	// Контейнеры одного груза обязаны различаться
	EXPECT_NE(std::memcmp(first.data(), second.data(), first.size()), 0);
	// Груз первого контейнера
	std::vector <uint8_t> back;
	// Читаем первый контейнер
	ASSERT_TRUE(awh::honey::read(first.data(), first.size(), password, back));
	// Груз обязан совпасть с исходным
	EXPECT_EQ(back, payload);
}
/**
 * @brief Тест вывода на неверном пароле вместо отказа
 *
 */
TEST(HoneyCrypto, WrongPasswordGivesOutput){
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Обучаем модель на малом корпусе обманки
	ASSERT_TRUE(trained(awh::honey::profile_t::BINARY, model));
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x1234567890ABCDEF;
	// Груз записи
	const std::vector <uint8_t> payload = payloadOf(4096, state);
	// Строка верного пароля
	const std::string right = "верный пароль";
	// Строка неверного пароля
	const std::string wrong = "неверный пароль";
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
	// Вывод на неверном пароле
	std::vector <uint8_t> decoy;
	// Читаем контейнер на неверном пароле
	ASSERT_TRUE(awh::honey::read(container.data(), container.size(), foreign, decoy));
	// Длина вывода на неверном пароле обязана совпасть с длиной груза
	ASSERT_EQ(decoy.size(), payload.size());
	// Вывод на неверном пароле не обязан совпасть с грузом
	EXPECT_NE(decoy, payload);
	// Груз на верном пароле
	std::vector <uint8_t> back;
	// Читаем контейнер на верном пароле
	ASSERT_TRUE(awh::honey::read(container.data(), container.size(), password, back));
	// Груз обязан совпасть с исходным
	EXPECT_EQ(back, payload);
}
/**
 * @brief Тест отказа по границам параметров вывода ключа
 *
 */
TEST(HoneyCrypto, ArgonBoundsAreRefused){
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Обучаем модель на малом корпусе обманки
	ASSERT_TRUE(trained(awh::honey::profile_t::BINARY, model));
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x0F1E2D3C4B5A6978;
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
	// Параметры вывода ключа с памятью сверх границы модуля
	const awh::honey::params_t excess(awh::honey::MEMORY_LIMIT + 1, 1, 1);
	// Контейнер записи
	std::vector <uint8_t> container(11, 0xEE);
	// Записываем контейнер с памятью сверх границы
	EXPECT_FALSE(awh::honey::write(awh::honey::profile_t::BINARY, model, payload.data(), payload.size(), password, container, awh::honey::CONTAINER_LIMIT, 0, excess));
	// Контейнер обязан остаться пустым
	EXPECT_TRUE(container.empty());
	// Параметры вывода ключа в границах модуля
	const awh::honey::params_t params(8, 1, 1);
	// Записываем контейнер
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, payload.data(), payload.size(), password, container, awh::honey::CONTAINER_LIMIT, 0, params));
	// Смещение памяти вывода ключа в заголовке
	const size_t offset = 0x18;
	// Правим память вывода ключа в заголовке на сверхграничную
	container[offset] = 0xFF;
	// Правим память вывода ключа в заголовке на сверхграничную
	container[(offset + 1)] = 0xFF;
	// Правим память вывода ключа в заголовке на сверхграничную
	container[(offset + 2)] = 0xFF;
	// Правим память вывода ключа в заголовке на сверхграничную
	container[(offset + 3)] = 0x7F;
	// Груз чтения
	std::vector <uint8_t> back;
	// Читаем контейнер на верном пароле
	EXPECT_FALSE(awh::honey::read(container.data(), container.size(), password, back));
	// Читаем контейнер на неверном пароле
	EXPECT_FALSE(awh::honey::read(container.data(), container.size(), foreign, back));
}
/**
 * @brief Тест проверки подписи до вывода ключа
 *
 */
TEST(HoneyCrypto, SignatureIsCheckedBeforeArgon){
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Обучаем модель на малом корпусе обманки
	ASSERT_TRUE(trained(awh::honey::profile_t::BINARY, model));
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0xA5A5A5A55A5A5A5A;
	// Груз записи
	const std::vector <uint8_t> payload = payloadOf(1024, state);
	// Строка пароля
	const std::string text = "пароль";
	// Вид пароля
	const nts::view_t password = viewOf(text);
	// Параметры вывода ключа с заметной ценой
	const awh::honey::params_t params(65536, 3, 4);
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
	// Контейнер записи
	std::vector <uint8_t> container;
	// Записываем подписанный контейнер
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, payload.data(), payload.size(), password, container, awh::honey::CONTAINER_LIMIT, 0, params, nts::view_t(secret, sizeof(secret))));
	// Груз чтения
	std::vector <uint8_t> back;
	// Начало чтения на чужом ключе проверки
	const std::chrono::steady_clock::time_point refusedStart = std::chrono::steady_clock::now();
	// Читаем контейнер на чужом ключе проверки
	EXPECT_FALSE(awh::honey::read(container.data(), container.size(), password, back, nts::view_t(foreign, sizeof(foreign))));
	// Конец чтения на чужом ключе проверки
	const std::chrono::steady_clock::time_point refusedStop = std::chrono::steady_clock::now();
	// Начало чтения на верном ключе проверки
	const std::chrono::steady_clock::time_point acceptedStart = std::chrono::steady_clock::now();
	// Читаем контейнер на верном ключе проверки
	ASSERT_TRUE(awh::honey::read(container.data(), container.size(), password, back, nts::view_t(key, sizeof(key))));
	// Конец чтения на верном ключе проверки
	const std::chrono::steady_clock::time_point acceptedStop = std::chrono::steady_clock::now();
	// Время чтения на чужом ключе проверки
	const double refused = std::chrono::duration <double> (refusedStop - refusedStart).count();
	// Время чтения на верном ключе проверки
	const double accepted = std::chrono::duration <double> (acceptedStop - acceptedStart).count();
	// Груз обязан совпасть с исходным
	EXPECT_EQ(back, payload);
	// Отказ на подписи обязан обойтись без вывода ключа
	EXPECT_LT((refused * 4.0), accepted);
}
/**
 * @brief Тест затирания ключа в хранилище секретов
 *
 */
TEST(HoneyCrypto, KeyIsErasedFromVault){
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Обучаем модель на малом корпусе обманки
	ASSERT_TRUE(trained(awh::honey::profile_t::BINARY, model));
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x13579BDF2468ACE0;
	// Груз записи
	const std::vector <uint8_t> payload = payloadOf(2048, state);
	// Строка пароля
	const std::string text = "пароль";
	// Вид пароля
	const nts::view_t password = viewOf(text);
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Название тайны ключа на складе
	const std::string name = "honey::key";
	// Контейнер записи
	std::vector <uint8_t> container;
	// Тайны ключа на складе до записи быть не должно
	ASSERT_FALSE(awh::Vault::local().has(name));
	// Записываем контейнер
	ASSERT_TRUE(awh::honey::write(awh::honey::profile_t::BINARY, model, payload.data(), payload.size(), password, container, awh::honey::CONTAINER_LIMIT, 0, params));
	// Тайны ключа на складе после записи быть не должно
	EXPECT_FALSE(awh::Vault::local().has(name));
	// Груз чтения
	std::vector <uint8_t> back;
	// Читаем контейнер
	ASSERT_TRUE(awh::honey::read(container.data(), container.size(), password, back));
	// Тайны ключа на складе после чтения быть не должно
	EXPECT_FALSE(awh::Vault::local().has(name));
	// Груз обязан совпасть с исходным
	EXPECT_EQ(back, payload);
	// Читаем контейнер ещё раз
	ASSERT_TRUE(awh::honey::read(container.data(), container.size(), password, back));
	// Тайны ключа на складе после второго чтения быть не должно
	EXPECT_FALSE(awh::Vault::local().has(name));
}
/**
 * @brief Тест гаммы со смещением внутри поля семени
 *
 */
TEST(HoneyCrypto, GammaCoversFromOffset){
	// Строка пароля
	const std::string text = "пароль";
	// Вид пароля
	const nts::view_t password = viewOf(text);
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Соль вывода ключа
	uint8_t salt[16] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10};
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0xF0E1D2C3B4A59687;
	// Размер поля семени
	const size_t size = ((awh::honey::GAMMA_BLOCK * 2) + 100);
	// Поле семени
	const std::vector <uint8_t> field = payloadOf(size, state);
	// Покрытое поле семени
	std::vector <uint8_t> covered = field;
	// Покрываем всё поле гаммой
	ASSERT_TRUE(awh::honey::gamma(params, password, nts::view_t(salt, sizeof(salt)), covered.data(), covered.size(), 0));
	// Смещение начала участка
	const size_t offset = (awh::honey::GAMMA_BLOCK - 10);
	// Размер участка
	const size_t part = 100;
	// Участок поля
	std::vector <uint8_t> region(field.begin() + offset, field.begin() + offset + part);
	// Покрываем участок гаммой со смещением
	ASSERT_TRUE(awh::honey::gamma(params, password, nts::view_t(salt, sizeof(salt)), region.data(), region.size(), offset));
	// Участок обязан совпасть с тем же участком покрытого поля
	EXPECT_EQ(std::memcmp(region.data(), (covered.data() + offset), part), 0);
	// Снимаем гамму с участка
	ASSERT_TRUE(awh::honey::gamma(params, password, nts::view_t(salt, sizeof(salt)), region.data(), region.size(), offset));
	// Участок обязан вернуться к исходному
	EXPECT_EQ(std::memcmp(region.data(), (field.data() + offset), part), 0);
	// Покрытое поле не обязано совпасть с исходным
	EXPECT_NE(std::memcmp(covered.data(), field.data(), size), 0);
}
/**
 * @brief Тест границ параметров вывода ключа
 *
 */
TEST(HoneyCrypto, ParamsBoundsAreChecked){
	// Параметры в границах модуля
	EXPECT_TRUE(awh::honey::allowed(awh::honey::params_t(8, 1, 1)));
	// Умолчание модуля
	EXPECT_TRUE(awh::honey::allowed(awh::honey::params_t()));
	// Память сверх границы модуля
	EXPECT_FALSE(awh::honey::allowed(awh::honey::params_t((awh::honey::MEMORY_LIMIT + 1), 1, 1)));
	// Проходов нет
	EXPECT_FALSE(awh::honey::allowed(awh::honey::params_t(8, 0, 1)));
	// Дорожек нет
	EXPECT_FALSE(awh::honey::allowed(awh::honey::params_t(8, 1, 0)));
	// Проходов сверх границы модуля
	EXPECT_FALSE(awh::honey::allowed(awh::honey::params_t(8, (awh::honey::PASSES_LIMIT + 1), 1)));
	// Дорожек сверх границы модуля
	EXPECT_FALSE(awh::honey::allowed(awh::honey::params_t(8, 1, (awh::honey::LANES_LIMIT + 1))));
	// Памяти на дорожки не хватает
	EXPECT_FALSE(awh::honey::allowed(awh::honey::params_t(8, 1, 4)));
}

/**
 * @file anchor.cpp
 * @date 2026-12-09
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
 * @brief Тесты якоря срока жизни: доказательство подписывается якорем по хэшу контейнера и сроку,
 *        читатель без якоря получает отказ, истёкший срок и битое доказательство отвергаются до
 *        вывода ключа и одинаково при любом пароле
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
#include <string_view>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <nts/sign/ed25519.hpp>
#include "honey.hpp"

/**
 * @brief Класс якоря срока жизни для тестов
 *
 * @details Подпись делается на Ed25519, а текущее время якоря задаёт тест
 *
 */
class TestAnchor : public awh::honey::anchor_t {
	private:
		// Модуль подписи
		nts::sign::ed25519_t _signer;
		// Закрытый ключ подписи
		uint8_t _secret[32];
		// Открытый ключ проверки
		uint8_t _key[32];
		// Текущее время якоря
		uint64_t _now;
	public:
		/**
		 * @brief Конструктор класса "TestAnchor"
		 *
		 * @param now текущее время якоря
		 *
		 */
		explicit TestAnchor(const uint64_t now) noexcept : _now(now) {
			// Генерируем ключи подписи
			this->_signer.generate(this->_secret, sizeof(this->_secret));
			// Получаем открытый ключ проверки
			this->_signer.key(this->_key, sizeof(this->_key));
		}
		/**
		 * @brief Метод подписи сообщения доказательства
		 *
		 * @param message   сообщение доказательства
		 * @param size      размер сообщения в октетах
		 * @param signature подпись сообщения
		 * @return          признак того, что сообщение подписано
		 *
		 */
		bool sign(const void * message, const size_t size, std::vector <uint8_t> & signature) noexcept override {
			// Подпись сообщения
			uint8_t raw[64];
			// Если подпись не получена
			if(!this->_signer.secret(nts::view_t(this->_secret, sizeof(this->_secret))) || !this->_signer.make(nts::view_t(static_cast <const uint8_t *> (message), size), raw))
				// Сообщение не подписано
				return false;
			// Записываем подпись сообщения
			signature.assign(raw, (raw + sizeof(raw)));
			// Сообщение подписано
			return true;
		}
		/**
		 * @brief Метод проверки подписи сообщения доказательства
		 *
		 * @param message   сообщение доказательства
		 * @param size      размер сообщения в октетах
		 * @param signature подпись сообщения
		 * @return          признак того, что подпись верна
		 *
		 */
		bool check(const void * message, const size_t size, const std::vector <uint8_t> & signature) noexcept override {
			// Выводим результат проверки подписи
			return (this->_signer.key(nts::view_t(this->_key, sizeof(this->_key))) && this->_signer.check(nts::view_t(static_cast <const uint8_t *> (message), size), nts::view_t(signature.data(), signature.size())));
		}
		/**
		 * @brief Метод получения текущего времени якоря
		 *
		 * @param time текущее время якоря в секундах
		 * @return     признак того, что время получено
		 *
		 */
		bool now(uint64_t & time) noexcept override {
			// Выводим текущее время якоря
			time = this->_now;
			// Время получено
			return true;
		}
};
/**
 * @brief Функция получения псевдослучайного буфера заданного размера
 *
 * @param size  размер буфера в октетах
 * @param state состояние генератора псевдослучайных чисел
 * @return      буфер заданного размера
 *
 */
static std::vector <uint8_t> bufferOf(const size_t size, uint64_t & state) {
	// Буфер заданного размера
	std::vector <uint8_t> data(size);
	/**
	 * Заполняем буфер
	 */
	for(size_t i = 0; i < size; i++){
		// Сдвигаем состояние генератора
		state ^= (state << 13);
		// Сдвигаем состояние генератора
		state ^= (state >> 7);
		// Сдвигаем состояние генератора
		state ^= (state << 17);
		// Записываем очередной октет буфера
		data[i] = static_cast <uint8_t> (state);
	}
	// Выводим буфер
	return data;
}
/**
 * @brief Функция обучения модели на малом корпусе обманки
 *
 * @param model квантованная статистика модели
 * @return      признак того, что модель обучена
 *
 */
static bool trained(awh::honey::model_t & model) {
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x2545F4914F6CDD1D;
	// Данные малого корпуса обманки
	const std::vector <uint8_t> data = bufferOf(65536, state);
	// Обучаем модель на малом корпусе обманки
	return awh::honey::train(awh::honey::profile_t::BINARY, data, model);
}
/**
 * @brief Функция получения вида пароля из строки
 *
 * @param text строка пароля
 * @return      вид пароля
 *
 */
static std::string_view viewOf(const std::string & text) {
	// Вид пароля
	return std::string_view(text.data(), text.size());
}
/**
 * @brief Функция получения контейнера с грузом
 *
 * @param payload груз контейнера
 * @param file    контейнер
 * @return        признак того, что контейнер записан
 *
 */
static bool containerOf(const std::vector <uint8_t> & payload, std::vector <uint8_t> & file) {
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Если модель не обучена
	if(!trained(model))
		// Контейнер не записан
		return false;
	// Объект honey-контейнера
	awh::honey_t honey;
	// Включаем двоичный профиль модели
	honey.profile(awh::honey::profile_t::BINARY);
	// Если модель не передана
	if(!honey.model(model))
		// Контейнер не записан
		return false;
	// Строка пароля
	const std::string text = "пароль";
	// Записываем контейнер
	return honey.write(payload.data(), payload.size(), viewOf(text), file, awh::honey::CONTAINER_LIMIT, 0, awh::honey::params_t(8, 1, 1));
}
/**
 * @brief Проверка чтения в пределах срока жизни
 *
 * @details Доказательство подписывается якорем, и контейнер читается, пока срок не истёк
 *
 */
TEST(HoneyAnchor, StampAndReadWithinLifetime){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x6A09E667F3BCC908;
	// Груз контейнера
	const std::vector <uint8_t> payload = bufferOf(4096, state);
	// Буфер контейнера
	std::vector <uint8_t> file;
	// Записываем контейнер
	ASSERT_TRUE(::containerOf(payload, file));
	// Объект honey-контейнера
	awh::honey_t honey;
	// Якорь срока жизни
	TestAnchor anchor(1000);
	// Доказательство срока жизни
	std::vector <uint8_t> proof;
	// Получаем доказательство срока жизни
	ASSERT_TRUE(honey.stamp(file.data(), file.size(), 2000, anchor, proof));
	// Доказательство не должно быть пустым
	ASSERT_FALSE(proof.empty());
	// Строка пароля
	const std::string text = "пароль";
	// Груз чтения
	std::vector <uint8_t> back;
	// Читаем контейнер с доказательством
	ASSERT_TRUE(honey.read(file.data(), file.size(), viewOf(text), back, std::string_view(), proof.data(), proof.size(), &anchor));
	// Груз обязан совпасть с исходным
	EXPECT_EQ(back, payload);
}
/**
 * @brief Проверка отказа по истёкшему сроку жизни
 *
 * @details Отказ даётся до вывода ключа, поэтому он одинаков при любом пароле
 *
 */
TEST(HoneyAnchor, ExpiredProofIsRefused){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0xBB67AE8584CAA73B;
	// Груз контейнера
	const std::vector <uint8_t> payload = bufferOf(2048, state);
	// Буфер контейнера
	std::vector <uint8_t> file;
	// Записываем контейнер
	ASSERT_TRUE(::containerOf(payload, file));
	// Объект honey-контейнера
	awh::honey_t honey;
	// Якорь срока жизни
	TestAnchor anchor(1000);
	// Доказательство срока жизни
	std::vector <uint8_t> proof;
	// Получаем доказательство срока жизни
	ASSERT_TRUE(honey.stamp(file.data(), file.size(), 1000, anchor, proof));
	// Якорь с истёкшим сроком
	TestAnchor late(2000);
	// Строка верного пароля
	const std::string right = "пароль";
	// Строка неверного пароля
	const std::string wrong = "чужой";
	// Груз чтения на верном пароле
	std::vector <uint8_t> back;
	// Истёкший срок обязан быть отвергнут на верном пароле
	EXPECT_FALSE(honey.read(file.data(), file.size(), viewOf(right), back, std::string_view(), proof.data(), proof.size(), &late));
	// Груз чтения на неверном пароле
	std::vector <uint8_t> decoy;
	// Истёкший срок обязан быть отвергнут на неверном пароле
	EXPECT_FALSE(honey.read(file.data(), file.size(), viewOf(wrong), decoy, std::string_view(), proof.data(), proof.size(), &late));
}
/**
 * @brief Проверка отказа без якоря
 *
 * @details Доказательство без якоря не проверяется, поэтому контейнер с доказательством не читается
 *
 */
TEST(HoneyAnchor, ProofWithoutAnchorIsRefused){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x3C6EF372FE94F82B;
	// Груз контейнера
	const std::vector <uint8_t> payload = bufferOf(1024, state);
	// Буфер контейнера
	std::vector <uint8_t> file;
	// Записываем контейнер
	ASSERT_TRUE(::containerOf(payload, file));
	// Объект honey-контейнера
	awh::honey_t honey;
	// Якорь срока жизни
	TestAnchor anchor(1000);
	// Доказательство срока жизни
	std::vector <uint8_t> proof;
	// Получаем доказательство срока жизни
	ASSERT_TRUE(honey.stamp(file.data(), file.size(), 2000, anchor, proof));
	// Строка пароля
	const std::string text = "пароль";
	// Груз чтения
	std::vector <uint8_t> back;
	// Контейнер с доказательством без якоря обязан быть отвергнут
	EXPECT_FALSE(honey.read(file.data(), file.size(), viewOf(text), back, std::string_view(), proof.data(), proof.size()));
}
/**
 * @brief Проверка отказа на битом доказательстве
 *
 * @details Битая подпись, битый срок и лишние октеты доказательства отвергаются одинаково
 *
 */
TEST(HoneyAnchor, BrokenProofIsRefused){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0xA54FF53A5F1D36F1;
	// Груз контейнера
	const std::vector <uint8_t> payload = bufferOf(1024, state);
	// Буфер контейнера
	std::vector <uint8_t> file;
	// Записываем контейнер
	ASSERT_TRUE(::containerOf(payload, file));
	// Объект honey-контейнера
	awh::honey_t honey;
	// Якорь срока жизни
	TestAnchor anchor(1000);
	// Доказательство срока жизни
	std::vector <uint8_t> proof;
	// Получаем доказательство срока жизни
	ASSERT_TRUE(honey.stamp(file.data(), file.size(), 2000, anchor, proof));
	// Строка пароля
	const std::string text = "пароль";
	// Груз чтения
	std::vector <uint8_t> back;
	// Доказательство с битой подписью
	std::vector <uint8_t> signature = proof;
	// Ломаем октет подписи
	signature[signature.size() - 1] = static_cast <uint8_t> (signature[signature.size() - 1] ^ 0x01);
	// Битая подпись обязана быть отвергнута
	EXPECT_FALSE(honey.read(file.data(), file.size(), viewOf(text), back, std::string_view(), signature.data(), signature.size(), &anchor));
	// Доказательство с битым сроком
	std::vector <uint8_t> expires = proof;
	// Ломаем октет срока жизни
	expires[10] = static_cast <uint8_t> (expires[10] ^ 0x01);
	// Битый срок обязан быть отвергнут
	EXPECT_FALSE(honey.read(file.data(), file.size(), viewOf(text), back, std::string_view(), expires.data(), expires.size(), &anchor));
	// Доказательство с лишними октетами
	std::vector <uint8_t> longer = proof;
	// Дописываем лишний октет
	longer.push_back(0x00);
	// Лишние октеты обязаны быть отвергнуты
	EXPECT_FALSE(honey.read(file.data(), file.size(), viewOf(text), back, std::string_view(), longer.data(), longer.size(), &anchor));
	// Доказательство чужого контейнера
	std::vector <uint8_t> other;
	// Записываем другой контейнер
	ASSERT_TRUE(::containerOf(bufferOf(1024, state), other));
	// Доказательство чужого контейнера обязано быть отвергнуто
	EXPECT_FALSE(honey.read(other.data(), other.size(), viewOf(text), back, std::string_view(), proof.data(), proof.size(), &anchor));
}
/**
 * @brief Проверка отказа на битом контейнере
 *
 * @details Хэш контейнера входит в подпись, поэтому подменённый контейнер не читается
 *
 */
TEST(HoneyAnchor, BrokenContainerIsRefused){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x510E527FADE682D1;
	// Груз контейнера
	const std::vector <uint8_t> payload = bufferOf(1024, state);
	// Буфер контейнера
	std::vector <uint8_t> file;
	// Записываем контейнер
	ASSERT_TRUE(::containerOf(payload, file));
	// Объект honey-контейнера
	awh::honey_t honey;
	// Якорь срока жизни
	TestAnchor anchor(1000);
	// Доказательство срока жизни
	std::vector <uint8_t> proof;
	// Получаем доказательство срока жизни
	ASSERT_TRUE(honey.stamp(file.data(), file.size(), 2000, anchor, proof));
	// Подменённый контейнер
	std::vector <uint8_t> broken = file;
	// Ломаем октет поля семени
	broken[broken.size() - 1] = static_cast <uint8_t> (broken[broken.size() - 1] ^ 0x01);
	// Строка пароля
	const std::string text = "пароль";
	// Груз чтения
	std::vector <uint8_t> back;
	// Подменённый контейнер обязан быть отвергнут
	EXPECT_FALSE(honey.read(broken.data(), broken.size(), viewOf(text), back, std::string_view(), proof.data(), proof.size(), &anchor));
}
/**
 * @brief Проверка чтения без доказательства
 *
 * @details Контейнер без доказательства читается как раньше: срок жизни без якоря не проверяется
 *
 */
TEST(HoneyAnchor, WithoutProofContainerReadsAsBefore){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x9B05688C2B3E6C1F;
	// Груз контейнера
	const std::vector <uint8_t> payload = bufferOf(1024, state);
	// Буфер контейнера
	std::vector <uint8_t> file;
	// Записываем контейнер
	ASSERT_TRUE(::containerOf(payload, file));
	// Объект honey-контейнера
	awh::honey_t honey;
	// Строка пароля
	const std::string text = "пароль";
	// Груз чтения
	std::vector <uint8_t> back;
	// Контейнер без доказательства обязан читаться
	ASSERT_TRUE(honey.read(file.data(), file.size(), viewOf(text), back));
	// Груз обязан совпасть с исходным
	EXPECT_EQ(back, payload);
}

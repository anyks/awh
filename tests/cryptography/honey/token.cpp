/**
 * @file token.cpp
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
 * @brief Тесты якоря срока жизни на аппаратном токене PKCS#11: подпись ключом токена, проверка по
 *        сертификату ключа, отказ по истёкшему сроку и без якоря
 *
 * @details Параметры токена подаются переменными окружения: `AWH_HONEY_TOKEN_MODULE` (путь к модулю
 *          PKCS#11), `AWH_HONEY_TOKEN_URI` (адрес токена и ключа), `AWH_HONEY_TOKEN_PIN` (PIN
 *          пользователя) и `AWH_HONEY_TOKEN_SCHEME` (`pkcs1`, `pss` либо `ecdsa`). Без адреса и PIN
 *          проверки пропускаются: PIN в командную строку не попадает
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
#include <cstdlib>
#include <string_view>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fs.hpp"
#include "honey.hpp"

/**
 * @brief Класс якоря времени для проверок
 *
 * @details Время якоря задаёт проверка: подпись и проверку этот якорь не делает
 *
 */
class FixedClock : public awh::honey::anchor_t {
	private:
		// Время якоря
		uint64_t _time;
	public:
		/**
		 * @brief Конструктор класса "FixedClock"
		 *
		 * @param time время якоря в секундах
		 *
		 */
		explicit FixedClock(const uint64_t time) noexcept : _time(time) {}
		/**
		 * @brief Метод подписи сообщения доказательства
		 *
		 * @param message   сообщение доказательства
		 * @param size      размер сообщения в октетах
		 * @param signature подпись сообщения
		 * @return          признак того, что сообщение подписано
		 *
		 */
		bool sign([[maybe_unused]] const void * message, [[maybe_unused]] const size_t size, [[maybe_unused]] std::vector <uint8_t> & signature) noexcept override {
			// Якорь времени подписи не делает
			return false;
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
		bool check([[maybe_unused]] const void * message, [[maybe_unused]] const size_t size, [[maybe_unused]] const std::vector <uint8_t> & signature) noexcept override {
			// Якорь времени подписи не проверяет
			return false;
		}
		/**
		 * @brief Метод получения текущего времени якоря
		 *
		 * @param time текущее время якоря в секундах
		 * @return     признак того, что время получено
		 *
		 */
		bool now(uint64_t & time) noexcept override {
			// Выводим время якоря
			time = this->_time;
			// Время получено
			return true;
		}
};
/**
 * @brief Функция чтения текстового файла
 *
 * @param address путь файла
 * @return        содержимое файла без окружающих пробелов и переводов строки
 *
 */
static std::string textOf(const std::string & address) {
	// Содержимое файла
	std::string text = "";
	// Читаем файл
	awh::fs::readfile(address, 0x1000, [&text](const void * buffer, const size_t size) noexcept -> void {
		// Данные очередной части файла
		const char * bytes = static_cast <const char *> (buffer);
		// Дописываем часть файла в содержимое
		text.append(bytes, size);
	});
	// Начало содержимого без пробелов
	const size_t begin = text.find_first_not_of(" \t\r\n");
	// Если содержимое пусто
	if(begin == std::string::npos)
		// Выводим пустую строку
		return "";
	// Конец содержимого без пробелов
	const size_t end = text.find_last_not_of(" \t\r\n");
	// Выводим содержимое файла
	return text.substr(begin, (end - begin + 1));
}
/**
 * @brief Функция получения значения переменной окружения
 *
 * @param name имя переменной окружения
 * @return     значение переменной окружения либо пустая строка
 *
 */
static std::string envOf(const char * name) {
	// Значение переменной окружения
	const char * value = std::getenv(name);
	// Выводим значение переменной окружения
	return (value == nullptr ? std::string() : std::string(value));
}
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
	if(!::trained(model))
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
 * @brief Набор проверок якоря токена
 *
 * @details Токен открывается по параметрам из окружения, время даёт якорь проверки
 *
 */
class TokenFixture : public ::testing::Test {
	protected:
		// Путь к модулю PKCS#11
		std::string module;
		// Адрес токена и ключа
		std::string uri;
		// PIN пользователя
		std::string pin;
		// Схема подписи ключом токена
		awh::honey::token_t::scheme_t scheme;
		// Якорь времени
		FixedClock clock;
		// Якорь токена
		std::unique_ptr <awh::honey::token_t> anchor;
		/**
		 * @brief Конструктор класса "TokenFixture"
		 *
		 */
		TokenFixture() noexcept : scheme(awh::honey::token_t::scheme_t::PKCS1), clock(1000) {}
		/**
		 * @brief Метод подготовки набора проверок
		 *
		 */
		void SetUp() override {
			// Путь к модулю PKCS#11
			this->module = ::envOf("AWH_HONEY_TOKEN_MODULE");
			// Если путь к модулю не задан
			if(this->module.empty())
				// Берём модуль Yubico из стандартного места
				this->module = "/opt/homebrew/lib/libykcs11.2.dylib";
			// Адрес токена и ключа
			this->uri = ::envOf("AWH_HONEY_TOKEN_URI");
			// PIN пользователя
			this->pin = ::envOf("AWH_HONEY_TOKEN_PIN");
			// Если PIN в окружении не задан
			if(this->pin.empty()){
				// Путь файла с PIN
				const std::string file = ::envOf("AWH_HONEY_TOKEN_PIN_FILE");
				// Домашний каталог пользователя
				const char * home = std::getenv("HOME");
				// Если путь файла не задан
				if(file.empty())
					// Берём файл с PIN из домашнего каталога
					this->pin = ::textOf((home == nullptr ? std::string(".awh-honey-token-pin") : (std::string(home) + "/.awh-honey-token-pin")));
				// Иначе читаем PIN из заданного файла
				else
					// Читаем PIN из файла
					this->pin = ::textOf(file);
			}
			// Если адрес токена либо PIN не заданы
			if(this->uri.empty() || this->pin.empty())
				// Пропускаем проверки без параметров токена
				GTEST_SKIP() << "не заданы AWH_HONEY_TOKEN_URI и PIN (AWH_HONEY_TOKEN_PIN либо файл ~/.awh-honey-token-pin): проверки якоря токена пропущены";
			// Схема подписи из окружения
			const std::string name = ::envOf("AWH_HONEY_TOKEN_SCHEME");
			// Если задана схема PSS
			if(name == "pss")
				// Берём схему PSS
				this->scheme = awh::honey::token_t::scheme_t::PSS;
			// Иначе если задана схема ECDSA
			else if(name == "ecdsa")
				// Берём схему ECDSA
				this->scheme = awh::honey::token_t::scheme_t::ECDSA;
			// Заводим якорь токена
			this->anchor.reset(new awh::honey::token_t(this->module, this->uri, this->pin, this->scheme, this->clock));
			// Если токен не готов
			if(!this->anchor->ready())
				// Пропускаем проверки без открытого токена
				GTEST_SKIP() << "токен не открыт либо сертификат его ключа не разобран: проверки якоря токена пропущены";
		}
};
/**
 * @brief Проверка подписи и чтения в пределах срока жизни
 *
 * @details Доказательство подписывает ключ токена, проверяется оно по сертификату ключа, а время даёт
 *          якорь времени; на неверном пароле отказа нет
 *
 */
TEST_F(TokenFixture, StampAndReadWithinLifetime){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x6A09E667F3BCC908;
	// Груз контейнера
	const std::vector <uint8_t> payload = bufferOf(2048, state);
	// Буфер контейнера
	std::vector <uint8_t> file;
	// Записываем контейнер
	ASSERT_TRUE(::containerOf(payload, file));
	// Объект honey-контейнера
	awh::honey_t honey;
	// Текущее время якоря
	uint64_t now = 0;
	// Время якоря обязано быть получено
	ASSERT_TRUE(this->anchor->now(now));
	// Доказательство срока жизни
	std::vector <uint8_t> proof;
	// Получаем доказательство срока жизни
	ASSERT_TRUE(honey.stamp(file.data(), file.size(), (now + 3600), *this->anchor, proof));
	// Доказательство не должно быть пустым
	ASSERT_FALSE(proof.empty());
	// Строка верного пароля
	const std::string right = "пароль";
	// Груз чтения на верном пароле
	std::vector <uint8_t> back;
	// Читаем контейнер с доказательством
	ASSERT_TRUE(honey.read(file.data(), file.size(), viewOf(right), back, std::string_view(), proof.data(), proof.size(), this->anchor.get()));
	// Груз обязан совпасть с исходным
	EXPECT_EQ(back, payload);
	// Сертификат ключа токена обязан быть выдан
	EXPECT_FALSE(this->anchor->certificate().empty());
	// Строка неверного пароля
	const std::string wrong = "чужой";
	// Груз чтения на неверном пароле
	std::vector <uint8_t> decoy;
	// На неверном пароле отказа быть не должно
	EXPECT_TRUE(honey.read(file.data(), file.size(), viewOf(wrong), decoy, std::string_view(), proof.data(), proof.size(), this->anchor.get()));
	// Обманка не обязана совпасть с настоящим грузом
	EXPECT_NE(decoy, payload);
}
/**
 * @brief Проверка отказа по истёкшему сроку жизни
 *
 * @details Отказ даётся до вывода ключа, поэтому он одинаков при любом пароле
 *
 */
TEST_F(TokenFixture, ExpiredProofIsRefused){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0xBB67AE8584CAA73B;
	// Груз контейнера
	const std::vector <uint8_t> payload = bufferOf(1024, state);
	// Буфер контейнера
	std::vector <uint8_t> file;
	// Записываем контейнер
	ASSERT_TRUE(::containerOf(payload, file));
	// Объект honey-контейнера
	awh::honey_t honey;
	// Текущее время якоря
	uint64_t now = 0;
	// Время якоря обязано быть получено
	ASSERT_TRUE(this->anchor->now(now));
	// Доказательство срока жизни
	std::vector <uint8_t> proof;
	// Получаем доказательство со сроком, который истёк уже в миг подписи
	ASSERT_TRUE(honey.stamp(file.data(), file.size(), now, *this->anchor, proof));
	// Строка верного пароля
	const std::string right = "пароль";
	// Строка неверного пароля
	const std::string wrong = "чужой";
	// Груз чтения на верном пароле
	std::vector <uint8_t> back;
	// Истёкший срок обязан быть отвергнут на верном пароле
	EXPECT_FALSE(honey.read(file.data(), file.size(), viewOf(right), back, std::string_view(), proof.data(), proof.size(), this->anchor.get()));
	// Груз чтения на неверном пароле
	std::vector <uint8_t> decoy;
	// Истёкший срок обязан быть отвергнут на неверном пароле
	EXPECT_FALSE(honey.read(file.data(), file.size(), viewOf(wrong), decoy, std::string_view(), proof.data(), proof.size(), this->anchor.get()));
}
/**
 * @brief Проверка отказа без якоря и на чужом доказательстве
 *
 * @details Без якоря доказательство не проверяется, а доказательство чужого контейнера не подходит
 *
 */
TEST_F(TokenFixture, ForeignProofIsRefused){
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
	// Текущее время якоря
	uint64_t now = 0;
	// Время якоря обязано быть получено
	ASSERT_TRUE(this->anchor->now(now));
	// Доказательство срока жизни
	std::vector <uint8_t> proof;
	// Получаем доказательство срока жизни
	ASSERT_TRUE(honey.stamp(file.data(), file.size(), (now + 3600), *this->anchor, proof));
	// Строка пароля
	const std::string text = "пароль";
	// Груз чтения
	std::vector <uint8_t> back;
	// Контейнер с доказательством без якоря обязан быть отвергнут
	EXPECT_FALSE(honey.read(file.data(), file.size(), viewOf(text), back, std::string_view(), proof.data(), proof.size()));
	// Буфер чужого контейнера
	std::vector <uint8_t> other;
	// Записываем чужой контейнер
	ASSERT_TRUE(::containerOf(bufferOf(1024, state), other));
	// Доказательство чужого контейнера обязано быть отвергнуто
	EXPECT_FALSE(honey.read(other.data(), other.size(), viewOf(text), back, std::string_view(), proof.data(), proof.size(), this->anchor.get()));
}

/**
 * @brief Проверка локальных отказов якоря токена без модуля
 *
 * @details Токен с отсутствующим модулем PKCS#11 обязан быть неготовым:
 *          сертификат пуст, подпись и проверка отказывают, а время
 *          якоря обязано отдаваться делегированием часам проверки
 *
 */
TEST(HoneyTokenLocal, MissingModuleIsNotReady){
	// Часы проверки с заданным временем
	FixedClock clock(424242);
	// Якорь токена с отсутствующим модулем
	awh::honey::token_t anchor("/nonexistent/awh-no-such-pkcs11.so", "pkcs11:token=absent", "", awh::honey::token_t::scheme_t::PKCS1, clock);
	// Токен без модуля обязан быть неготовым
	ASSERT_FALSE(anchor.ready());
	// Сертификат неготового токена обязан быть пустым
	ASSERT_TRUE(anchor.certificate().empty());
	// Подпись неготовым токеном обязана отказать
	std::vector <uint8_t> signature;
	// Подписываем сообщение неготовым токеном и проверяем отказ
	ASSERT_FALSE(anchor.sign("proof-message", 13, signature));
	// Подпись после отказа обязана остаться пустой
	ASSERT_TRUE(signature.empty());
	// Проверка подписи неготовым токеном обязана отказать
	ASSERT_FALSE(anchor.check("proof-message", 13, signature));
	// Время якоря обязано делегироваться часам проверки
	uint64_t now = 0;
	// Получаем время якоря и проверяем делегацию
	ASSERT_TRUE(anchor.now(now));
	// Время якоря обязано совпасть с временем часов проверки
	ASSERT_EQ(now, 424242U);
}

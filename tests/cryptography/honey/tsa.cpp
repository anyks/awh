/**
 * @file tsa.cpp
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
 * @brief Тесты якоря срока жизни на сервисе меток времени: подпись и проверка доказательства против
 *        живого сервиса `openssl ts`, отказ по истёкшему сроку и без якоря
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
#include <chrono>
#include <string_view>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fs.hpp"
#include "honey.hpp"

/**
 * @brief Функция записи буфера в файл
 *
 * @param address путь файла
 * @param data    буфер записи
 * @return        признак того, что файл записан
 *
 */
static bool spill(const std::string & address, const std::vector <uint8_t> & data) {
	// Выводим результат записи файла
	return awh::fs::write(address, data.data(), data.size());
}
/**
 * @brief Функция чтения файла в буфер
 *
 * @param address путь файла
 * @return        содержимое файла
 *
 */
static std::vector <uint8_t> slurp(const std::string & address) {
	// Содержимое файла
	std::vector <uint8_t> data;
	// Читаем файл
	awh::fs::readfile(address, 0x10000, [&data](const void * buffer, const size_t size) noexcept -> void {
		// Данные очередной части файла
		const uint8_t * bytes = static_cast <const uint8_t *> (buffer);
		// Дописываем часть файла в содержимое
		data.insert(data.end(), bytes, (bytes + size));
	});
	// Выводим содержимое файла
	return data;
}
/**
 * @brief Функция запуска команды оболочки
 *
 * @param command команда оболочки
 * @return        код завершения команды
 *
 */
static int shell(const std::string & command) {
	// Выводим код завершения команды
	return std::system(command.c_str());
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
 * @brief Набор проверок якоря сервиса времени
 *
 * @details Сервис меток времени поднимается локально на `openssl ts`: корневой сертификат и
 *          сертификат подписывающего с назначением меток времени
 *
 */
class TsaFixture : public ::testing::Test {
	protected:
		// Основа путей файлов обмена
		std::string base;
		// Сертификаты цепочки сервиса в кодировке DER
		std::vector <std::vector <uint8_t>> trusted;
		/**
		 * @brief Метод подготовки набора проверок
		 *
		 */
		void SetUp() override {
			// Основа путей файлов обмена
			// Основа путей: своя на процесс, чтобы параллельные прогоны не затирали файлы
			const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
			// Записываем основу путей файлов обмена
			this->base = ("/tmp/awh-honey-tsa-" + std::to_string(stamp));
			// Если сервис меток времени недоступен
			if(::shell("openssl ts -help >/dev/null 2>&1") != 0)
				// Пропускаем проверки без сервиса меток времени
				GTEST_SKIP() << "openssl без ts: проверки якоря сервиса времени пропущены";
			// Минимальная настройка openssl: на NetBSD файла по умолчанию нет
			const std::string openssl = "[ req ]\ndefault_bits = 2048\ndistinguished_name = req_distinguished_name\n[ req_distinguished_name ]\n";
			// Кладём настройку openssl
			ASSERT_TRUE(::spill((this->base + "-openssl.cnf"), std::vector <uint8_t> (openssl.begin(), openssl.end())));
			// Корневой сертификат сервиса
			ASSERT_EQ(::shell("openssl req -x509 -newkey rsa:2048 -keyout " + this->base + "-ca.key -out " + this->base + "-ca.crt -days 3650 -nodes -subj /CN=AWH-TSA-Test-CA -config " + this->base + "-openssl.cnf >/dev/null 2>&1"), 0);
			// Запрос сертификата подписывающего
			ASSERT_EQ(::shell("openssl req -newkey rsa:2048 -keyout " + this->base + "-tsa.key -out " + this->base + "-tsa.csr -nodes -subj /CN=AWH-TSA-Test-TSA -config " + this->base + "-openssl.cnf >/dev/null 2>&1"), 0);
			// Назначение сертификата подписывающего: метки времени
			const std::string ext = "extendedKeyUsage=critical,timeStamping\n";
			// Кладём назначение сертификата
			ASSERT_TRUE(::spill((this->base + "-ext.cnf"), std::vector <uint8_t> (ext.begin(), ext.end())));
			// Сертификат подписывающего за подписью корня
			ASSERT_EQ(::shell("openssl x509 -req -in " + this->base + "-tsa.csr -CA " + this->base + "-ca.crt -CAkey " + this->base + "-ca.key -CAcreateserial -out " + this->base + "-tsa.crt -days 3650 -extfile " + this->base + "-ext.cnf >/dev/null 2>&1"), 0);
			// Настройки сервиса меток времени
			const std::string config = "[ tsa ]\ndefault_tsa = tsa_config1\n[ tsa_config1 ]\ndir = /tmp\nserial = " + this->base + "-serial\nsigner_cert = " + this->base + "-tsa.crt\nsigner_key = " + this->base + "-tsa.key\ncerts = " + this->base + "-ca.crt\ndefault_policy = 1.2.3.4.5\ndigests = sha256,sha384,sha512\nsigner_digest = sha256\naccuracy = secs:1\nordering = no\ntsa_name = no\n";
			// Кладём настройки сервиса
			ASSERT_TRUE(::spill((this->base + ".cnf"), std::vector <uint8_t> (config.begin(), config.end())));
			// Переводим корневой сертификат в кодировку DER
			ASSERT_EQ(::shell("openssl x509 -in " + this->base + "-ca.crt -outform DER -out " + this->base + "-ca.der >/dev/null 2>&1"), 0);
			// Корневой сертификат в кодировке DER
			const std::vector <uint8_t> ca = ::slurp((this->base + "-ca.der"));
			// Корневой сертификат обязан быть прочитан
			ASSERT_FALSE(ca.empty());
			// Кладём корневой сертификат в цепочку доверия
			this->trusted.push_back(ca);
		}
		/**
		 * @brief Метод снятия набора проверок
		 *
		 */
		void TearDown() override {
			// Снимаем файлы обмена
			(void) ::shell("rm -f " + this->base + ".tsq " + this->base + ".tsr " + this->base + ".cnf " + this->base + "-ca.key " + this->base + "-ca.crt " + this->base + "-ca.der " + this->base + "-ca.srl " + this->base + "-tsa.key " + this->base + "-tsa.csr " + this->base + "-tsa.crt " + this->base + "-ext.cnf " + this->base + "-openssl.cnf " + this->base + "-serial* >/dev/null 2>&1");
		}
		/**
		 * @brief Метод получения транспорта обмена с сервисом времени
		 *
		 * @return функция обмена с сервисом времени
		 *
		 */
		awh::honey::tsa_t::transport_t transport() const {
			// Основа путей файлов обмена
			const std::string base = this->base;
			// Выводим функцию обмена с сервисом времени
			return [base](const std::vector <uint8_t> & request, std::vector <uint8_t> & response) -> bool {
				// Если запрос в файл не положен
				if(!::spill((base + ".tsq"), request))
					// Обмен не состоялся
					return false;
				// Если сервис не составил ответ
				if(::shell("openssl ts -reply -queryfile " + base + ".tsq -signer " + base + "-tsa.crt -inkey " + base + "-tsa.key -config " + base + ".cnf -out " + base + ".tsr >/dev/null 2>&1") != 0)
					// Обмен не состоялся
					return false;
				// Читаем ответ сервиса
				response = ::slurp((base + ".tsr"));
				// Выводим итог обмена
				return !response.empty();
			};
		}
		/**
		 * @brief Метод получения контейнера с грузом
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
};
/**
 * @brief Проверка подписи и чтения в пределах срока жизни
 *
 * @details Доказательство подписывает сервис меток времени, контейнер читается на верном пароле, а на
 *          неверном пароле отказа нет: доказательство от пароля не зависит
 *
 */
TEST_F(TsaFixture, StampAndReadWithinLifetime){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x6A09E667F3BCC908;
	// Груз контейнера
	const std::vector <uint8_t> payload = bufferOf(4096, state);
	// Буфер контейнера
	std::vector <uint8_t> file;
	// Записываем контейнер
	ASSERT_TRUE(TsaFixture::containerOf(payload, file));
	// Объект honey-контейнера
	awh::honey_t honey;
	// Якорь сервиса времени
	awh::honey::tsa_t anchor(this->transport(), this->trusted);
	// Текущее время якоря
	uint64_t now = 0;
	// Время якоря обязано быть получено
	ASSERT_TRUE(anchor.now(now));
	// Доказательство срока жизни
	std::vector <uint8_t> proof;
	// Получаем доказательство срока жизни
	ASSERT_TRUE(honey.stamp(file.data(), file.size(), (now + 3600), anchor, proof));
	// Доказательство не должно быть пустым
	ASSERT_FALSE(proof.empty());
	// Строка верного пароля
	const std::string right = "пароль";
	// Груз чтения на верном пароле
	std::vector <uint8_t> back;
	// Читаем контейнер с доказательством
	ASSERT_TRUE(honey.read(file.data(), file.size(), viewOf(right), back, std::string_view(), proof.data(), proof.size(), &anchor));
	// Груз обязан совпасть с исходным
	EXPECT_EQ(back, payload);
	// Сертификат подписавшего сервиса обязан быть выдан
	EXPECT_FALSE(anchor.certificate().empty());
	// Строка неверного пароля
	const std::string wrong = "чужой";
	// Груз чтения на неверном пароле
	std::vector <uint8_t> decoy;
	// На неверном пароле отказа быть не должно
	EXPECT_TRUE(honey.read(file.data(), file.size(), viewOf(wrong), decoy, std::string_view(), proof.data(), proof.size(), &anchor));
	// Обманка не обязана совпасть с настоящим грузом
	EXPECT_NE(decoy, payload);
}
/**
 * @brief Проверка отказа по истёкшему сроку жизни
 *
 * @details Отказ даётся до вывода ключа, поэтому он одинаков при любом пароле
 *
 */
TEST_F(TsaFixture, ExpiredProofIsRefused){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0xBB67AE8584CAA73B;
	// Груз контейнера
	const std::vector <uint8_t> payload = bufferOf(2048, state);
	// Буфер контейнера
	std::vector <uint8_t> file;
	// Записываем контейнер
	ASSERT_TRUE(TsaFixture::containerOf(payload, file));
	// Объект honey-контейнера
	awh::honey_t honey;
	// Якорь сервиса времени
	awh::honey::tsa_t anchor(this->transport(), this->trusted);
	// Доказательство срока жизни
	std::vector <uint8_t> proof;
	// Получаем доказательство с истёкшим сроком
	ASSERT_TRUE(honey.stamp(file.data(), file.size(), 1, anchor, proof));
	// Строка верного пароля
	const std::string right = "пароль";
	// Строка неверного пароля
	const std::string wrong = "чужой";
	// Груз чтения на верном пароле
	std::vector <uint8_t> back;
	// Истёкший срок обязан быть отвергнут на верном пароле
	EXPECT_FALSE(honey.read(file.data(), file.size(), viewOf(right), back, std::string_view(), proof.data(), proof.size(), &anchor));
	// Груз чтения на неверном пароле
	std::vector <uint8_t> decoy;
	// Истёкший срок обязан быть отвергнут на неверном пароле
	EXPECT_FALSE(honey.read(file.data(), file.size(), viewOf(wrong), decoy, std::string_view(), proof.data(), proof.size(), &anchor));
}
/**
 * @brief Проверка отказа без якоря и на чужом доказательстве
 *
 * @details Без якоря доказательство не проверяется, а доказательство чужого контейнера не подходит
 *
 */
TEST_F(TsaFixture, ForeignProofIsRefused){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x3C6EF372FE94F82B;
	// Груз контейнера
	const std::vector <uint8_t> payload = bufferOf(1024, state);
	// Буфер контейнера
	std::vector <uint8_t> file;
	// Записываем контейнер
	ASSERT_TRUE(TsaFixture::containerOf(payload, file));
	// Объект honey-контейнера
	awh::honey_t honey;
	// Якорь сервиса времени
	awh::honey::tsa_t anchor(this->transport(), this->trusted);
	// Текущее время якоря
	uint64_t now = 0;
	// Время якоря обязано быть получено
	ASSERT_TRUE(anchor.now(now));
	// Доказательство срока жизни
	std::vector <uint8_t> proof;
	// Получаем доказательство срока жизни
	ASSERT_TRUE(honey.stamp(file.data(), file.size(), (now + 3600), anchor, proof));
	// Строка пароля
	const std::string text = "пароль";
	// Груз чтения
	std::vector <uint8_t> back;
	// Контейнер с доказательством без якоря обязан быть отвергнут
	EXPECT_FALSE(honey.read(file.data(), file.size(), viewOf(text), back, std::string_view(), proof.data(), proof.size()));
	// Чужой контейнер
	std::vector <uint8_t> other;
	// Записываем чужой контейнер
	ASSERT_TRUE(TsaFixture::containerOf(bufferOf(1024, state), other));
	// Доказательство чужого контейнера обязано быть отвергнуто
	EXPECT_FALSE(honey.read(other.data(), other.size(), viewOf(text), back, std::string_view(), proof.data(), proof.size(), &anchor));
}

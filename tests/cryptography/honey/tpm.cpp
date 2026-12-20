/**
 * @file tpm.cpp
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
 * @brief Тесты якоря срока жизни на модуле TPM 2.0: подпись и проверка доказательства против
 *        симулятора `swtpm`, отказ по истёкшему сроку и без якоря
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
#include <cstring>
#include <string_view>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "honey.hpp"

/**
 * @brief Условие сборки проверок на сокетах POSIX
 *
 */
#if !defined(_WIN32) && !defined(_WIN64)
	#include <unistd.h>
	#include <sys/un.h>
	#include <sys/socket.h>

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
 * @brief Функция чтения заданного числа октетов из сокета
 *
 * @param sock   дескриптор сокета
 * @param buffer накопитель прочитанного
 * @param place  место, с которого читаем
 * @param size   число октетов
 * @return       признак того, что октеты прочитаны
 *
 */
static bool readOf(const int sock, std::vector <uint8_t> & buffer, const size_t place, const size_t size) {
	// Место, до которого чтение дошло
	size_t offset = place;
	/**
	 * Читаем, пока не набрано заданное число октетов
	 */
	while(offset < (place + size)){
		// Число прочитанных октетов за раз
		const ssize_t got = ::recv(sock, (buffer.data() + offset), ((place + size) - offset), 0);
		// Если чтение отказало
		if(got <= 0)
			// Октеты не прочитаны
			return false;
		// Сдвигаем место чтения
		offset += static_cast <size_t> (got);
	}
	// Октеты прочитаны
	return true;
}
/**
 * @brief Набор проверок якоря модуля TPM
 *
 * @details Модуль TPM поднимается симулятором `swtpm` на локальном сокете: ключ подписи заводится в
 *          модуле, время берётся из подписанного ответа модуля
 *
 */
class TpmFixture : public ::testing::Test {
	protected:
		// Основа путей симулятора
		std::string base;
		// Дескриптор сокета симулятора
		int sock;
		/**
		 * @brief Метод подготовки набора проверок
		 *
		 */
		void SetUp() override {
			// Основа путей симулятора
			// Основа путей: своя на процесс, чтобы параллельные прогоны не затирали файлы
			const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
			// Записываем основу путей файлов обмена
			this->base = ("/tmp/awh-honey-tpm-" + std::to_string(stamp));
			// Сокета симулятора ещё нет
			this->sock = -1;
			// Если симулятор недоступен
			if(::shell("swtpm --version >/dev/null 2>&1") != 0)
				// Пропускаем проверки без симулятора
				GTEST_SKIP() << "swtpm недоступен: проверки якоря модуля TPM пропущены";
			// Готовим каталог состояния симулятора
			ASSERT_EQ(::shell("rm -rf " + this->base + " && mkdir -p " + this->base), 0);
			// Запускаем симулятор
			ASSERT_EQ(::shell("swtpm socket --tpm2 --tpmstate dir=" + this->base + " --server type=unixio,path=" + this->base + "/sock --ctrl type=unixio,path=" + this->base + "/ctrl --flags not-need-init,startup-clear -d >" + this->base + "/log 2>&1"), 0);
			// Сокет симулятора
			this->sock = ::socket(AF_UNIX, SOCK_STREAM, 0);
			// Сокет обязан быть создан
			ASSERT_GE(this->sock, 0);
			// Адрес сокета симулятора
			struct sockaddr_un address;
			// Очищаем адрес сокета
			std::memset(&address, 0, sizeof(address));
			// Семейство адреса сокета
			address.sun_family = AF_UNIX;
			// Путь сокета симулятора
			std::strncpy(address.sun_path, (this->base + "/sock").c_str(), (sizeof(address.sun_path) - 1));
			// Подключаемся к симулятору
			ASSERT_EQ(::connect(this->sock, reinterpret_cast <struct sockaddr *> (&address), sizeof(address)), 0);
		}
		/**
		 * @brief Метод снятия набора проверок
		 *
		 */
		void TearDown() override {
			// Если сокет симулятора открыт
			if(this->sock >= 0)
				// Закрываем сокет симулятора
				::close(this->sock);
			// Снимаем симулятор и его файлы
			(void) ::shell("pkill -f 'swtpm socket.*" + this->base + "' >/dev/null 2>&1; rm -rf " + this->base + " >/dev/null 2>&1");
		}
		/**
		 * @brief Метод получения транспорта обмена с модулем TPM
		 *
		 * @return функция обмена с модулем TPM
		 *
		 */
		awh::honey::tpm_t::transport_t transport() const {
			// Дескриптор сокета симулятора
			const int sock = this->sock;
			// Выводим функцию обмена с модулем TPM
			return [sock](const std::vector <uint8_t> & command, std::vector <uint8_t> & response) -> bool {
				// Место, до которого запись дошла
				size_t place = 0;
				/**
				 * Записываем команду целиком
				 */
				while(place < command.size()){
					// Число записанных октетов за раз
					const ssize_t sent = ::send(sock, (command.data() + place), (command.size() - place), 0);
					// Если запись отказала
					if(sent <= 0)
						// Обмен не состоялся
						return false;
					// Сдвигаем место записи
					place += static_cast <size_t> (sent);
				}
				// Заголовок ответа модуля
				std::vector <uint8_t> head(10, 0x00);
				// Если заголовок не прочитан
				if(!::readOf(sock, head, 0, head.size()))
					// Обмен не состоялся
					return false;
				// Размер ответа целиком
				const size_t size = ((static_cast <size_t> (head[2]) << 24) | (static_cast <size_t> (head[3]) << 16) | (static_cast <size_t> (head[4]) << 8) | head[5]);
				// Если размер ответа негоден
				if((size < 10) || (size > 0x10000))
					// Обмен не состоялся
					return false;
				// Готовим ответ целиком
				response.assign(size, 0x00);
				// Переносим заголовок в ответ
				std::memcpy(response.data(), head.data(), head.size());
				// Если тело ответа не прочитано
				if((size > 10) && !::readOf(sock, response, 10, (size - 10)))
					// Обмен не состоялся
					return false;
				// Обмен состоялся
				return true;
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
 * @details Доказательство подписывает ключ в модуле TPM, контейнер читается на верном пароле, а на
 *          неверном пароле отказа нет: доказательство от пароля не зависит
 *
 */
TEST_F(TpmFixture, StampAndReadWithinLifetime){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x6A09E667F3BCC908;
	// Груз контейнера
	const std::vector <uint8_t> payload = bufferOf(2048, state);
	// Буфер контейнера
	std::vector <uint8_t> file;
	// Записываем контейнер
	ASSERT_TRUE(TpmFixture::containerOf(payload, file));
	// Объект honey-контейнера
	awh::honey_t honey;
	// Якорь модуля TPM
	awh::honey::tpm_t anchor(this->transport());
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
	// Сертификат проверки ключа модуля обязан быть выдан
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
TEST_F(TpmFixture, ExpiredProofIsRefused){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0xBB67AE8584CAA73B;
	// Груз контейнера
	const std::vector <uint8_t> payload = bufferOf(1024, state);
	// Буфер контейнера
	std::vector <uint8_t> file;
	// Записываем контейнер
	ASSERT_TRUE(TpmFixture::containerOf(payload, file));
	// Объект honey-контейнера
	awh::honey_t honey;
	// Якорь модуля TPM
	awh::honey::tpm_t anchor(this->transport());
	// Текущее время якоря
	uint64_t now = 0;
	// Время якоря обязано быть получено
	ASSERT_TRUE(anchor.now(now));
	// Доказательство срока жизни
	std::vector <uint8_t> proof;
	// Получаем доказательство со сроком, который истёк уже в миг подписи
	ASSERT_TRUE(honey.stamp(file.data(), file.size(), now, anchor, proof));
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
TEST_F(TpmFixture, ForeignProofIsRefused){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x3C6EF372FE94F82B;
	// Груз контейнера
	const std::vector <uint8_t> payload = bufferOf(1024, state);
	// Буфер контейнера
	std::vector <uint8_t> file;
	// Записываем контейнер
	ASSERT_TRUE(TpmFixture::containerOf(payload, file));
	// Объект honey-контейнера
	awh::honey_t honey;
	// Якорь модуля TPM
	awh::honey::tpm_t anchor(this->transport());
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
	// Буфер чужого контейнера
	std::vector <uint8_t> other;
	// Записываем чужой контейнер
	ASSERT_TRUE(TpmFixture::containerOf(bufferOf(1024, state), other));
	// Доказательство чужого контейнера обязано быть отвергнуто
	EXPECT_FALSE(honey.read(other.data(), other.size(), viewOf(text), back, std::string_view(), proof.data(), proof.size(), &anchor));
}
/**
 * @brief Иначе проверки собираются без сокетов POSIX
 *
 */
#else
/**
 * @brief Проверка пропуска на системе без сокетов POSIX
 *
 */
TEST(HoneyTpm, SkippedWithoutPosixSockets){
	// Пропускаем проверки якоря модуля TPM
	GTEST_SKIP() << "проверки якоря модуля TPM пропущены: транспорт симулятора собран на сокетах POSIX";
}
#endif

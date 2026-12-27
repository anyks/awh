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
 *        живого сервиса `a-nts ts`, отказ по истёкшему сроку и без якоря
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
 * Для операционной системы MS Windows
 */
#if defined(_WIN32) || defined(_WIN64)
	/**
	 * Подключаем единую точку подключения системных заголовков MS Windows
	 */
	#include "../../../include/sys/macro/win32.hpp"
#endif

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
 * @brief Функция запуска команды A-NTS
 *
 * @param binary    путь командной строки A-NTS
 * @param arguments аргументы командной строки
 * @return          код завершения команды
 *
 */
static int run(const std::string & binary, const std::string & arguments) {
	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		// Выводим код завершения команды: оболочка там cmd.exe, вывод гасится в NUL
		return ::shell("\"" + binary + "\" " + arguments + " >NUL 2>&1");
	/**
	 * Для остальных операционных систем
	 */
	#else
		// Выводим код завершения команды
		return ::shell("\"" + binary + "\" " + arguments + " >/dev/null 2>&1");
	#endif
}
/**
 * @brief Функция получения пути к временному каталогу с завершающим разделителем
 *
 * @details Под MS Windows путь берётся у самой системы и переводится в короткий вид: аргументы
 *          командной строки пробелов не терпят, а оболочка там разбирает команду по своим правилам
 *
 * @return путь к временному каталогу
 *
 */
static std::string directory() {
	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		// Буфер под путь к временному каталогу
		char buffer[MAX_PATH + 1]{0};
		// Получаем путь к временному каталогу у системы
		const DWORD size = ::GetTempPathA(static_cast <DWORD> (sizeof(buffer)), buffer);
		// Если путь к временному каталогу получен
		if((size > 0) && (size <= MAX_PATH)){
			// Буфер короткого пути к временному каталогу
			char shortPath[MAX_PATH + 1]{0};
			// Получаем короткий путь к временному каталогу
			const DWORD shortSize = ::GetShortPathNameA(buffer, shortPath, static_cast <DWORD> (sizeof(shortPath)));
			// Если короткий путь получен
			if((shortSize > 0) && (shortSize <= MAX_PATH))
				// Выводим короткий путь к временному каталогу
				return std::string(shortPath, static_cast <size_t> (shortSize));
			// Выводим путь к временному каталогу
			return std::string(buffer, static_cast <size_t> (size));
		}
		// Выводим запасной путь: текущий каталог
		return std::string(".\\");
	/**
	 * Для остальных операционных систем
	 */
	#else
		// Выводим путь временного каталога
		return std::string("/tmp/");
	#endif
}
/**
 * @brief Функция получения пути командной строки A-NTS
 *
 * @details Путь берётся из переменной окружения `A_NTS`, затем из каталога зависимостей сборки,
 *          затем из пути поиска оболочки. Найденная командная строка проверяется запуском `version`
 *
 * @return путь командной строки A-NTS либо пустая строка, если она недоступна
 *
 */
static std::string binaryOf() {
	// Путь командной строки из переменной окружения
	const char * env = std::getenv("A_NTS");
	// Если путь задан переменной окружения
	if((env != nullptr) && (env[0] != '\0')){
		// Путь командной строки из переменной окружения
		const std::string path = env;
		// Если командная строка отвечает
		if(::run(path, "version") == 0)
			// Выводим путь командной строки
			return path;
		// Выводим пустую строку: заданный путь не отвечает
		return std::string();
	}
	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		// Суффикс имени исполняемого файла
		const std::string suffix = ".exe";
		// Путь командной строки в каталоге зависимостей сборки: cmd.exe относительный путь с прямыми слэшами не запускает
		const std::string local = ("..\\third_party\\bin\\a-nts" + suffix);
	/**
	 * Для остальных операционных систем
	 */
	#else
		// Суффикс имени исполняемого файла
		const std::string suffix = "";
		// Путь командной строки в каталоге зависимостей сборки
		const std::string local = ("../third_party/bin/a-nts" + suffix);
	#endif
	// Если командная строка отвечает
	if(::run(local, "version") == 0)
		// Выводим путь командной строки
		return local;
	// Путь командной строки в пути поиска оболочки
	const std::string found = ("a-nts" + suffix);
	// Если командная строка отвечает
	if(::run(found, "version") == 0)
		// Выводим путь командной строки
		return found;
	// Выводим пустую строку: командная строка недоступна
	return std::string();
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
 * @details Сервис меток времени поднимается локально на `a-nts ts`: корневой сертификат и
 *          сертификат подписывающего с назначением меток времени
 *
 */
class TsaFixture : public ::testing::Test {
	protected:
		// Основа путей файлов обмена
		std::string base;
		// Путь командной строки A-NTS
		std::string binary;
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
			this->base = (::directory() + "awh-honey-tsa-" + std::to_string(stamp));
			// Путь командной строки A-NTS
			this->binary = ::binaryOf();
			// Если командная строка A-NTS недоступна
			if(this->binary.empty())
				// Пропускаем проверки без сервиса меток времени
				GTEST_SKIP() << "a-nts недоступен: проверки якоря сервиса времени пропущены";
			// Ключ корневого сертификата сервиса
			ASSERT_EQ(::run(this->binary, "genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out " + this->base + "-ca.key"), 0);
			// Запрос корневого сертификата сервиса
			ASSERT_EQ(::run(this->binary, "req -new -key " + this->base + "-ca.key -out " + this->base + "-ca.csr -subj /C=RU/CN=AWH-TSA-Test-CA"), 0);
			// Корневой сертификат сервиса за собственной подписью
			ASSERT_EQ(::run(this->binary, "x509 -req -in " + this->base + "-ca.csr -signkey " + this->base + "-ca.key -out " + this->base + "-ca.crt -days 3650"), 0);
			// Ключ подписывающего сервиса
			ASSERT_EQ(::run(this->binary, "genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out " + this->base + "-tsa.key"), 0);
			// Запрос сертификата подписывающего с назначением меток времени
			ASSERT_EQ(::run(this->binary, "req -new -key " + this->base + "-tsa.key -out " + this->base + "-tsa.csr -subj /C=RU/CN=AWH-TSA-Test-TSA -addext extendedKeyUsage=critical,timeStamping"), 0);
			// Сертификат подписывающего за подписью корня
			ASSERT_EQ(::run(this->binary, "x509 -req -in " + this->base + "-tsa.csr -CA " + this->base + "-ca.crt -CAkey " + this->base + "-ca.key -out " + this->base + "-tsa.crt -days 3650"), 0);
			// Переводим корневой сертификат в кодировку DER
			ASSERT_EQ(::run(this->binary, "x509 -in " + this->base + "-ca.crt -outform DER -out " + this->base + "-ca.der"), 0);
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
			/**
			 * Снимаем файлы обмена
			 */
			for(const std::string & suffix : {".tsq", ".tsr", "-ca.key", "-ca.csr", "-ca.crt", "-ca.der", "-tsa.key", "-tsa.csr", "-tsa.crt"})
				// Снимаем очередной файл обмена
				(void) awh::fs::unlink((this->base + suffix));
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
			// Путь командной строки A-NTS
			const std::string binary = this->binary;
			// Выводим функцию обмена с сервисом времени
			return [base, binary](const std::vector <uint8_t> & request, std::vector <uint8_t> & response) -> bool {
				// Если запрос в файл не положен
				if(!::spill((base + ".tsq"), request))
					// Обмен не состоялся
					return false;
				// Если сервис не составил ответ
				if(::run(binary, "ts -reply -queryfile " + base + ".tsq -signer " + base + "-tsa.crt -inkey " + base + "-tsa.key -certs " + base + "-ca.crt -policy 1.2.3.4.5 -digests sha256,sha384,sha512 -signer_digest sha256 -accuracy 1 -ordering no -tsa_name no -out " + base + ".tsr") != 0)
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
/**
 * @brief Проверка локальных отказов якоря сервиса времени с мёртвым транспортом
 *
 * @details Транспорт, всегда отказывающий обмену и отвечающий пустотой,
 *          обязан давать отказ подписи, проверки и времени якоря без
 *          обращения к живому сервису
 *
 */
TEST(HoneyTsaLocal, DeadTransportIsRefused){
	// Транспорт обмена, всегда отказывающий
	awh::honey::tsa_t dead([](const std::vector <uint8_t> &, std::vector <uint8_t> &) noexcept -> bool {
		// Мёртвый транспорт обмен не состоялся
		return false;
	}, {});
	// Подпись мёртвым транспортом обязана отказать
	std::vector <uint8_t> signature;
	// Подписываем сообщение мёртвым якорем и проверяем отказ
	ASSERT_FALSE(dead.sign("proof-message", 13, signature));
	// Подпись после отказа обязана остаться пустой
	ASSERT_TRUE(signature.empty());
	// Проверка подписи мёртвым транспортом обязана отказать
	ASSERT_FALSE(dead.check("proof-message", 13, signature));
	// Время мёртвого якоря обязано отказать
	uint64_t now = 0;
	// Получаем время мёртвого якоря и проверяем отказ
	ASSERT_FALSE(dead.now(now));
	// Сертификат мёртвого якоря обязан быть пустым
	ASSERT_TRUE(dead.certificate().empty());
	// Транспорт, отвечающий пустотой, обязан отказываться обменом
	awh::honey::tsa_t empty([](const std::vector <uint8_t> &, std::vector <uint8_t> & response) noexcept -> bool {
		// Транспорт отвечает пустым буфером
		response.clear();
		// Флаг обмена формально истинный при пустом ответе
		return true;
	}, {});
	// Подпись пустым транспортом обязана отказать
	ASSERT_FALSE(empty.sign("proof-message", 13, signature));
}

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

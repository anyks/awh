/**
 * @file chunk.cpp
 * @date 2026-08-19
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
 * @brief Проверки кадра бинарного контейнера ABC — круговой обход укладки, сжатие с
 *        подбором метода, шифрование поодиночке и стойкость снятия к порче
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <vector>
#include <string>
#include <memory>
#include <cstdint>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <gtest/gtest.h>
#include "../../../include/codec/abc/abc.hpp"
#include "../../../include/cryptography/hash.hpp"
#include "../../../include/sys/log.hpp"


/**
 * Используем стандартное пространство имён
 */
using namespace std;
/**
 * Подключаем пространство имён проекта AWH
 */
using namespace awh;
/**
 * Подключаем пространство имён кодека AWH
 */
using namespace awh::codec;

/**
 * @brief Пространство имён работ, доступных лишь этому файлу
 *
 */
namespace {
	/**
	 * @brief Класс опоры проверок кадра
	 *
	 * @details Модуль сжатия и модуль шифрования заводит потребитель, а не кодек: у них
	 *          свои зависимости, и кодек их за потребителя не заводит
	 *
	 */
	class ChunkFixture : public testing::Test {
		protected:
			// Объект сжатия данных
			unique_ptr <compressor::block_t> _compressor;
			// Объект шифрования данных
			unique_ptr <crypto_t> _crypto;
		public:
			/**
			 * @brief Метод заведения опоры проверок
			 *
			 */
			void SetUp() override {
				// Выполняем заведение объекта сжатия данных
				this->_compressor = make_unique <compressor::block_t> ();
				// Выполняем заведение объекта шифрования данных
				this->_crypto = make_unique <crypto_t> ();
				// Выполняем установку соли шифрования
				this->_crypto->salt("соль контейнера");
				// Выполняем установку пароля шифрования
				this->_crypto->password("пароль владельца");
			}
	};
	/**
	 * @brief Функция сборки рассеянного содержимого, сжатию не поддающегося
	 *
	 * @param size размер собираемого содержимого
	 * @return     собранное содержимое
	 *
	 */
	string scattered(const size_t size) noexcept {
		// Собираемое содержимое
		string result;
		// Выполняем заведение места под собираемое содержимое
		result.reserve(size);
		// Состояние выработки рассеянных октетов
		uint64_t state = 0x9E3779B97F4A7C15ull;
		/**
		 * Выполняем сборку рассеянного содержимого закреплённой выработкой:
		 * случайный источник дал бы проверку, воспроизводимую не всегда
		 */
		for(size_t i = 0; i < size; i++){
			// Выполняем шаг выработки рассеянных октетов
			state = ((state * 6364136223846793005ull) + 1442695040888963407ull);
			// Выполняем добавление очередного рассеянного октета
			result.push_back(static_cast <char> ((state >> 33) & 0xFF));
		}
		// Выводим собранное содержимое
		return result;
	}
	/**
	 * @brief Функция сборки хорошо сжимаемого содержимого
	 *
	 * @param count количество повторений
	 * @return      собранное содержимое
	 *
	 */
	string repeated(const size_t count) noexcept {
		// Собираемое содержимое
		string result;
		/**
		 * Выполняем сборку хорошо сжимаемого содержимого
		 */
		for(size_t i = 0; i < count; i++)
			// Выполняем добавление очередного повторения
			result.append("повторяющийся текст, какой сожмётся отменно; ");
		// Выводим собранное содержимое
		return result;
	}
};

/**
 * @brief Проверка кругового обхода кадра без сжатия и шифрования
 *
 */
TEST_F(ChunkFixture, PlainRoundtrip) {
	// Укладчик кадров
	abc::packer_t packer;
	// Укладываемое содержимое кадра
	const string payload = "содержимое кадра";
	// Буфер уложенного кадра
	vector <uint8_t> record;
	// Выполняем укладку кадра
	ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 7, 3, record))
		<< "код отказа: " << abc::message(packer.error());
	// Выполняем проверку длины уложенного кадра
	ASSERT_EQ(record.size(), abc::CHUNK_HEADER + payload.size());
	// Смещение снятия кадра
	size_t offset = 0;
	// Снятое содержимое кадра
	vector <uint8_t> content;
	// Снятые сведения о кадре
	abc::chunk_t chunk;
	// Выполняем снятие кадра
	ASSERT_TRUE(packer.unpack(record.data(), record.size(), offset, content, chunk))
		<< "код отказа: " << abc::message(packer.error());
	// Выполняем проверку смещения снятия кадра
	ASSERT_EQ(offset, record.size());
	// Выполняем проверку снятого содержимого кадра
	ASSERT_EQ(string(content.begin(), content.end()), payload);
	// Выполняем проверку порядкового номера кадра
	ASSERT_EQ(chunk.number, 7u);
	// Выполняем проверку поколения записи кадра
	ASSERT_EQ(chunk.generation, 3u);
	// Выполняем проверку того, что содержимое кадра не сжато
	ASSERT_EQ(chunk.method, compressor::method_t::NONE);
	// Выполняем проверку того, что содержимое кадра не зашифровано
	ASSERT_FALSE(chunk.encrypted);
	// Выполняем проверку длины исходного содержимого кадра
	ASSERT_EQ(chunk.origin, payload.size());
}
/**
 * @brief Проверка снятия кадра в тот же буфер, где он лежал
 *
 */
TEST_F(ChunkFixture, UnpackWorksInPlace) {
	// Укладчик кадров
	abc::packer_t packer;
	// Укладываемое содержимое кадра
	const string payload = "содержимое кадра";
	// Буфер уложенного кадра
	vector <uint8_t> record;
	// Выполняем укладку кадра
	ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 7, 3, record))
		<< "код отказа: " << abc::message(packer.error());
	// Смещение снятия кадра
	size_t offset = 0;
	// Снятые сведения о кадре
	abc::chunk_t chunk;
	// Выполняем снятие кадра в его собственный буфер
	ASSERT_TRUE(packer.unpack(record.data(), record.size(), offset, record, chunk))
		<< "код отказа: " << abc::message(packer.error());
	// Выполняем проверку снятого содержимого кадра
	ASSERT_EQ(string(record.begin(), record.end()), payload);
}
/**
 * @brief Проверка укладки пустого содержимого кадра
 *
 */
TEST_F(ChunkFixture, EmptyPayload) {
	// Укладчик кадров
	abc::packer_t packer;
	// Буфер уложенного кадра
	vector <uint8_t> record;
	// Выполняем укладку кадра с пустым содержимым
	ASSERT_TRUE(packer.pack(nullptr, 0, abc::payload_t::MIXED, 0, 0, record))
		<< "код отказа: " << abc::message(packer.error());
	// Выполняем проверку длины уложенного кадра
	ASSERT_EQ(record.size(), abc::CHUNK_HEADER);
	// Смещение снятия кадра
	size_t offset = 0;
	// Снятое содержимое кадра
	vector <uint8_t> content;
	// Снятые сведения о кадре
	abc::chunk_t chunk;
	// Выполняем снятие кадра
	ASSERT_TRUE(packer.unpack(record.data(), record.size(), offset, content, chunk))
		<< "код отказа: " << abc::message(packer.error());
	// Выполняем проверку пустоты снятого содержимого
	ASSERT_TRUE(content.empty());
	// Выполняем проверку длины исходного содержимого кадра
	ASSERT_EQ(chunk.origin, 0u);
}
/**
 * @brief Проверка сжатия содержимого кадра
 *
 * @details Сжатие, выигрыша не давшее, отбрасывается: заголовок метода и словарь съели
 * бы больше, чем сберегли
 *
 */
TEST_F(ChunkFixture, Compression) {
	// Укладчик кадров
	abc::packer_t packer;
	// Выполняем установку модуля сжатия
	packer.compressor(this->_compressor.get());
	// Укладываемое хорошо сжимаемое содержимое
	const string payload = repeated(200);
	// Буфер уложенного кадра
	vector <uint8_t> record;
	// Выполняем укладку кадра
	ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 1, 0, record))
		<< "код отказа: " << abc::message(packer.error());
	// Смещение снятия кадра
	size_t offset = 0;
	// Снятое содержимое кадра
	vector <uint8_t> content;
	// Снятые сведения о кадре
	abc::chunk_t chunk;
	// Выполняем снятие кадра
	ASSERT_TRUE(packer.unpack(record.data(), record.size(), offset, content, chunk))
		<< "код отказа: " << abc::message(packer.error());
	// Выполняем проверку снятого содержимого кадра
	ASSERT_EQ(string(content.begin(), content.end()), payload);
	// Выполняем проверку длины исходного содержимого кадра
	ASSERT_EQ(chunk.origin, payload.size());
	/**
	 * Выполняем проверку того, что содержимое действительно сжато.
	 *
	 * Проверка условная здесь негодна: при отключённом сжатии она прошла бы вхолостую
	 * и молча, а сжатие числилось бы проверенным. Метод подбирается настройками, и
	 * подобранный обязан быть в сборке
	 */
	ASSERT_NE(chunk.method, compressor::method_t::NONE)
		<< "сжатие не выполнено, метод подобран: " << static_cast <uint32_t> (packer.suggest(abc::payload_t::TEXT));
	// Выполняем проверку того, что уложенный кадр короче исходного содержимого
	ASSERT_LT(record.size(), payload.size()) << "метод сжатия: " << static_cast <uint32_t> (chunk.method);
	// Выполняем проверку того, что уложенная длина короче исходной
	ASSERT_LT(chunk.length, chunk.origin);
	// Выполняем проверку того, что выигрыш сжатия существен
	ASSERT_LT(chunk.length, (chunk.origin / 2));
	// Выполняем проверку того, что мелкое содержимое не сжимается вовсе
	{
		// Укладываемое мелкое содержимое
		const string small = "мелочь";
		// Буфер уложенного кадра
		vector <uint8_t> record;
		// Выполняем укладку кадра
		ASSERT_TRUE(packer.pack(small.data(), small.size(), abc::payload_t::TEXT, 2, 0, record));
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем снятие кадра
		ASSERT_TRUE(packer.unpack(record.data(), record.size(), offset, content, chunk));
		// Выполняем проверку того, что мелкое содержимое не сжато
		ASSERT_EQ(chunk.method, compressor::method_t::NONE);
		// Выполняем проверку снятого содержимого кадра
		ASSERT_EQ(string(content.begin(), content.end()), small);
	}
	/**
	 * Выполняем проверку того, что порог соблюдается и на сжимаемом содержимом.
	 *
	 * Мелкое содержимое не сжимается по двум разным причинам сразу: порог не даёт
	 * даже взяться за него, а сжатие без выигрыша отбрасывается. Разделить их можно
	 * лишь содержимым, какое ниже порога, но сжалось бы отменно
	 */
	{
		// Настройки укладки кадра с высоким порогом сжатия
		abc::packer_t::settings_t settings;
		// Выполняем установку порога, какого содержимое не достигает
		settings.threshold = 4096;
		// Выполняем установку настроек укладки кадра
		packer.settings(settings);
		// Укладываемое сжимаемое содержимое ниже порога
		const string below = repeated(20);
		// Выполняем проверку того, что содержимое действительно ниже порога
		ASSERT_LT(below.size(), settings.threshold);
		// Буфер уложенного кадра
		vector <uint8_t> record;
		// Выполняем укладку кадра
		ASSERT_TRUE(packer.pack(below.data(), below.size(), abc::payload_t::TEXT, 3, 0, record));
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем снятие кадра
		ASSERT_TRUE(packer.unpack(record.data(), record.size(), offset, content, chunk));
		// Выполняем проверку того, что содержимое ниже порога не сжато вовсе
		ASSERT_EQ(chunk.method, compressor::method_t::NONE)
			<< "порог сжатия не соблюдён на содержимом длиною " << below.size();
		// Выполняем проверку снятого содержимого кадра
		ASSERT_EQ(string(content.begin(), content.end()), below);
	}
	/**
	 * Выполняем проверку того, что сжатие без выигрыша отбрасывается.
	 *
	 * Рассеянное содержимое сжатию не поддаётся и от него лишь растёт. Взятое
	 * несмотря на это, оно удлинило бы кадр, а разбор о том не узнал бы вовсе
	 */
	{
		// Настройки укладки кадра
		abc::packer_t::settings_t settings;
		// Выполняем установку низкого порога сжатия
		settings.threshold = 16;
		// Выполняем установку настроек укладки кадра
		packer.settings(settings);
		// Укладываемое рассеянное содержимое
		const string noise = scattered(1024);
		// Буфер уложенного кадра
		vector <uint8_t> record;
		// Выполняем укладку кадра
		ASSERT_TRUE(packer.pack(noise.data(), noise.size(), abc::payload_t::BINARY, 4, 0, record));
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем снятие кадра
		ASSERT_TRUE(packer.unpack(record.data(), record.size(), offset, content, chunk));
		// Выполняем проверку того, что рассеянное содержимое не сжато
		ASSERT_EQ(chunk.method, compressor::method_t::NONE)
			<< "взято сжатие без выигрыша, уложено " << chunk.length << " при исходных " << chunk.origin;
		// Выполняем проверку того, что кадр не вырос сверх содержимого и заголовка
		ASSERT_EQ(record.size(), abc::CHUNK_HEADER + noise.size());
		// Выполняем проверку снятого содержимого кадра
		ASSERT_EQ(string(content.begin(), content.end()), noise);
	}
}
/**
 * @brief Проверка подбора метода сжатия под вид содержимого
 *
 */
TEST_F(ChunkFixture, Suggestion) {
	// Укладчик кадров
	abc::packer_t packer;
	// Настройки укладки кадра
	abc::packer_t::settings_t settings;
	// Выполняем установку метода сжатия знакового текста
	settings.text = compressor::method_t::BROTLI;
	// Выполняем установку метода сжатия сырых октетов
	settings.binary = compressor::method_t::LZ4;
	// Выполняем установку метода сжатия однородных чисел
	settings.numeric = compressor::method_t::ZSTD;
	// Выполняем установку метода сжатия содержимого вперемешку
	settings.mixed = compressor::method_t::GZIP;
	// Выполняем установку настроек укладки кадра
	packer.settings(settings);
	// Выполняем проверку подбора метода сжатия знакового текста
	ASSERT_EQ(packer.suggest(abc::payload_t::TEXT), compressor::method_t::BROTLI);
	// Выполняем проверку подбора метода сжатия сырых октетов
	ASSERT_EQ(packer.suggest(abc::payload_t::BINARY), compressor::method_t::LZ4);
	// Выполняем проверку подбора метода сжатия однородных чисел
	ASSERT_EQ(packer.suggest(abc::payload_t::NUMERIC), compressor::method_t::ZSTD);
	// Выполняем проверку подбора метода сжатия содержимого вперемешку
	ASSERT_EQ(packer.suggest(abc::payload_t::MIXED), compressor::method_t::GZIP);
}
/**
 * @brief Проверка шифрования содержимого кадра
 *
 * @details Всякий кадр шифруется своим вызовом, и вызов этот заводит свой вектор
 * инициализации. Оттого два кадра с одним и тем же содержимым обязаны дать разную
 * запись: совпадение их означало бы повтор вектора, а повтор его при том же ключе - это
 * взлом, и по работе программы он не виден вовсе
 *
 */
TEST_F(ChunkFixture, Encryption) {
	// Укладчик кадров
	abc::packer_t packer;
	// Настройки укладки кадра
	abc::packer_t::settings_t settings;
	// Выполняем объявление шифрования содержимого кадра
	settings.encrypt = true;
	// Выполняем установку настроек укладки кадра
	packer.settings(settings);
	// Выполняем установку модуля шифрования
	packer.crypto(this->_crypto.get());
	// Укладываемое содержимое кадра
	const string payload = "тайное содержимое кадра";
	// Буфер первого уложенного кадра
	vector <uint8_t> first;
	// Выполняем укладку первого кадра
	ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 1, 0, first))
		<< "код отказа: " << abc::message(packer.error());
	// Буфер второго уложенного кадра
	vector <uint8_t> second;
	// Выполняем укладку второго кадра с тем же содержимым
	ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 2, 0, second))
		<< "код отказа: " << abc::message(packer.error());
	// Выполняем проверку того, что записи кадров с одним содержимым разошлись
	ASSERT_NE(first, second) << "вектор инициализации повторился у двух кадров";
	// Смещение снятия кадра
	size_t offset = 0;
	// Снятое содержимое кадра
	vector <uint8_t> content;
	// Снятые сведения о кадре
	abc::chunk_t chunk;
	// Выполняем снятие первого кадра
	ASSERT_TRUE(packer.unpack(first.data(), first.size(), offset, content, chunk))
		<< "код отказа: " << abc::message(packer.error());
	// Выполняем проверку признака зашифрованности содержимого
	ASSERT_TRUE(chunk.encrypted);
	// Выполняем проверку снятого содержимого кадра
	ASSERT_EQ(string(content.begin(), content.end()), payload);
	// Выполняем проверку того, что содержимое кадра не лежит открыто
	{
		// Запись уложенного кадра строкою
		const string record(first.begin() + abc::CHUNK_HEADER, first.end());
		// Выполняем проверку того, что открытого содержимого в записи нет
		ASSERT_EQ(record.find(payload), string::npos);
	}
	// Выполняем проверку отказа снятия кадра без модуля шифрования
	{
		// Укладчик кадров без модуля шифрования
		abc::packer_t plain;
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем проверку отказа снятия зашифрованного кадра
		ASSERT_FALSE(plain.unpack(first.data(), first.size(), offset, content, chunk));
		// Выполняем проверку кода отказа
		ASSERT_EQ(plain.error(), abc::error_t::ENCRYPTION_FAILED);
	}
}
/**
 * @brief Проверка укладки череды кадров подряд
 *
 */
TEST_F(ChunkFixture, Sequence) {
	// Укладчик кадров
	abc::packer_t packer;
	// Буфер уложенных кадров
	vector <uint8_t> record;
	/**
	 * Выполняем укладку череды кадров подряд
	 */
	for(uint64_t i = 0; i < 5; i++){
		// Укладываемое содержимое очередного кадра
		const string payload = ("кадр номер " + to_string(i));
		// Выполняем укладку очередного кадра
		ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, i, 0, record))
			<< "номер кадра: " << i;
	}
	// Смещение снятия кадров
	size_t offset = 0;
	// Количество снятых кадров
	uint64_t count = 0;
	/**
	 * Выполняем снятие всех уложенных кадров
	 */
	while(offset < record.size()){
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем снятие очередного кадра
		ASSERT_TRUE(packer.unpack(record.data(), record.size(), offset, content, chunk))
			<< "номер кадра: " << count << ", код отказа: " << abc::message(packer.error());
		// Выполняем проверку порядкового номера снятого кадра
		ASSERT_EQ(chunk.number, count);
		// Выполняем проверку содержимого снятого кадра
		ASSERT_EQ(string(content.begin(), content.end()), ("кадр номер " + to_string(count)));
		// Выполняем учёт снятого кадра
		count++;
	}
	// Выполняем проверку количества снятых кадров
	ASSERT_EQ(count, 5u);
}
/**
 * @brief Проверка отказов снятия кадра
 *
 */
TEST_F(ChunkFixture, Failures) {
	/**
	 * @brief Функция обновления контрольной суммы правленого кадра
	 *
	 * @details Кадр несёт контрольную сумму, и сличается она ПРЕЖДЕ толкования полей его.
	 *          Проверка эта поверяет поля, а не сумму, оттого правка поля обязана сумму
	 *          обновить - иначе отказ придёт по сумме, и до поверяемого дело не дойдёт
	 *
	 * @param data октеты правленого кадра
	 *
	 */
	const auto refresh = [](vector <uint8_t> & data) noexcept -> void {
		// Если кадр короче заголовка своего
		if(data.size() < abc::CHUNK_HEADER) return;
		// Выполняем получение длины уложенного содержимого кадра
		const size_t length = static_cast <size_t> (abc::gather(data.data() + 4, 4));
		// Если содержимое кадра в поданные октеты не умещается
		if((abc::CHUNK_HEADER + length) > data.size()) return;
		// Выполняем укладку обновлённой контрольной суммы кадра
		abc::fixed(data.data() + abc::CHUNK_DIGEST,
		 abc::digest(data.data(), abc::CHUNK_HEADER + length), 8);
	};
	// Укладчик кадров
	abc::packer_t packer;
	// Укладываемое содержимое кадра
	const string payload = "содержимое кадра";
	// Буфер уложенного кадра
	vector <uint8_t> record;
	// Выполняем укладку кадра
	ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 1, 0, record));
	/**
	 * Выполняем перебор всех неполных подач кадра
	 */
	for(size_t size = 0; size < record.size(); size++){
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем проверку отказа снятия оборванного кадра
		ASSERT_FALSE(packer.unpack(record.data(), size, offset, content, chunk)) << "подано октетов: " << size;
		// Выполняем проверку кода отказа
		ASSERT_EQ(packer.error(), abc::error_t::TRUNCATED_CHUNK) << "подано октетов: " << size;
		// Выполняем проверку того, что смещение осталось нетронутым
		ASSERT_EQ(offset, 0u) << "подано октетов: " << size;
	}
	// Выполняем проверку отказа на неведомые разряды кадра
	{
		// Буфер повреждаемого кадра
		vector <uint8_t> damaged = record;
		// Выполняем установку неведомого разряда кадра
		damaged.at(1) = 0x80;
		// Выполняем обновление контрольной суммы правленого кадра
		refresh(damaged);
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем проверку отказа снятия кадра с неведомыми разрядами
		ASSERT_FALSE(packer.unpack(damaged.data(), damaged.size(), offset, content, chunk));
		// Выполняем проверку кода отказа
		ASSERT_EQ(packer.error(), abc::error_t::INVALID_CHUNK);
	}
	// Выполняем проверку отказа на расхождение объявленной длины с действительной
	{
		// Буфер повреждаемого кадра
		vector <uint8_t> damaged = record;
		// Выполняем порчу объявленной длины исходного содержимого
		damaged.at(8) = static_cast <uint8_t> (damaged.at(8) + 1);
		// Выполняем обновление контрольной суммы правленого кадра
		refresh(damaged);
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем проверку отказа снятия кадра с расходящейся длиной
		ASSERT_FALSE(packer.unpack(damaged.data(), damaged.size(), offset, content, chunk));
		// Выполняем проверку кода отказа
		ASSERT_EQ(packer.error(), abc::error_t::INVALID_CHUNK);
	}
	// Выполняем проверку отказа снятия отсутствующего кадра
	{
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем проверку отказа снятия отсутствующего кадра
		ASSERT_FALSE(packer.unpack(nullptr, abc::CHUNK_HEADER, offset, content, chunk));
		// Выполняем проверку кода отказа
		ASSERT_EQ(packer.error(), abc::error_t::INTERNAL);
	}
}
/**
 * @brief Проверка отказа снятия кадра с неведомым методом сжатия
 *
 * @details Октет метода сжатия приходит с провода наравне с октетом разрядов, и
 *          опознан обязан быть так же. Проверка эта сторожит равнение одного на
 *          другое: неопознанный метод без него уходил бы разжатию как настоящий
 *
 */
TEST_F(ChunkFixture, UnknownMethod) {
	/**
	 * @brief Функция обновления контрольной суммы правленого кадра
	 *
	 * @details Кадр несёт контрольную сумму, и сличается она ПРЕЖДЕ толкования полей его.
	 *          Проверка эта поверяет поля, а не сумму, оттого правка поля обязана сумму
	 *          обновить - иначе отказ придёт по сумме, и до поверяемого дело не дойдёт
	 *
	 * @param data октеты правленого кадра
	 *
	 */
	const auto refresh = [](vector <uint8_t> & data) noexcept -> void {
		// Если кадр короче заголовка своего
		if(data.size() < abc::CHUNK_HEADER) return;
		// Выполняем получение длины уложенного содержимого кадра
		const size_t length = static_cast <size_t> (abc::gather(data.data() + 4, 4));
		// Если содержимое кадра в поданные октеты не умещается
		if((abc::CHUNK_HEADER + length) > data.size()) return;
		// Выполняем укладку обновлённой контрольной суммы кадра
		abc::fixed(data.data() + abc::CHUNK_DIGEST,
		 abc::digest(data.data(), abc::CHUNK_HEADER + length), 8);
	};
	// Укладчик кадров
	abc::packer_t packer;
	// Выполняем установку модуля сжатия
	packer.compressor(this->_compressor.get());
	// Укладываемое содержимое кадра
	const string payload = "содержимое кадра";
	// Буфер уложенного кадра
	vector <uint8_t> record;
	// Выполняем укладку кадра
	ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 1, 0, record))
		<< "код отказа: " << abc::message(packer.error());
	// Выполняем проверку того, что содержимое кадра не сжато
	ASSERT_EQ(record.at(0), 0x00) << "содержимое кадра сжато, проверка негодна";
	/**
	 * Выполняем перебор неведомых значений октета метода сжатия
	 */
	for(uint16_t method = 0x0C; method <= 0xFF; method++){
		// Буфер повреждаемого кадра
		vector <uint8_t> damaged = record;
		// Выполняем установку неведомого метода сжатия
		damaged.at(0) = static_cast <uint8_t> (method);
		// Выполняем обновление контрольной суммы правленого кадра
		refresh(damaged);
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем проверку отказа снятия кадра с неведомым методом сжатия
		ASSERT_FALSE(packer.unpack(damaged.data(), damaged.size(), offset, content, chunk))
			<< "метод сжатия: " << method;
		// Выполняем проверку кода отказа
		ASSERT_EQ(packer.error(), abc::error_t::INVALID_CHUNK) << "метод сжатия: " << method;
		// Выполняем проверку того, что смещение осталось нетронутым
		ASSERT_EQ(offset, 0u) << "метод сжатия: " << method;
	}
	/**
	 * Выполняем проверку отказа на пустом кадре.
	 *
	 * Кадр пустой опасен более прочего: разжатие пустого содержимого даёт пустое
	 * и без всякого метода, и сличение длин на нём проходит, а неведомый октет
	 * уходил бы потребителю в снятых сведениях о кадре
	 */
	{
		// Буфер уложенного пустого кадра
		vector <uint8_t> empty;
		// Выполняем укладку пустого кадра
		ASSERT_TRUE(packer.pack(nullptr, 0, abc::payload_t::TEXT, 2, 0, empty));
		// Выполняем установку неведомого метода сжатия
		empty.at(0) = 0x7F;
		// Выполняем обновление контрольной суммы правленого кадра
		refresh(empty);
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем проверку отказа снятия пустого кадра с неведомым методом сжатия
		ASSERT_FALSE(packer.unpack(empty.data(), empty.size(), offset, content, chunk));
		// Выполняем проверку кода отказа
		ASSERT_EQ(packer.error(), abc::error_t::INVALID_CHUNK);
	}
	/**
	 * Выполняем проверку того, что ведомые методы сжатия отказом опознания не отвечены.
	 *
	 * Укладчик здесь берётся без модуля сжатия нарочно: ведомый метод отвечается
	 * отказом сжатия, а не опознания, и разжимать мусор всеми движками подряд ради
	 * одного этого различия ни к чему
	 */
	abc::packer_t plain;
	/**
	 * Выполняем перебор всех ведомых значений октета метода сжатия
	 */
	for(uint8_t method = 0x00; method <= 0x0B; method++){
		// Буфер повреждаемого кадра
		vector <uint8_t> damaged = record;
		// Выполняем установку ведомого метода сжатия
		damaged.at(0) = method;
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		/**
		 * Выполняем снятие кадра с ведомым методом сжатия
		 *
		 * @note Исход снятия здесь НЕ проверяется намеренно: кадр испорчен, и отказ
		 *       на нём законен. Проверке важен не сам отказ, а его ПРИЧИНА - её и
		 *       утверждает строка ниже. Оттого исход забирается и помечается, а не
		 *       отбрасывается молча: отброшенный он неотличим от забытого
		 *
		 */
		[[maybe_unused]] const bool unpacked = plain.unpack(damaged.data(), damaged.size(), offset, content, chunk);
		// Выполняем проверку того, что кадр не отвечен отказом опознания
		ASSERT_NE(plain.error(), abc::error_t::INVALID_CHUNK) << "метод сжатия: " << static_cast <uint16_t> (method);
	}
}
/**
 * @brief Проверка контрольной суммы кадра
 *
 * @details Кадр несёт сумму, кроющую заголовок его вместе с содержимым. Без неё порча
 *          октета внутри кадра проходила МОЛЧА: развёртка 25.08.2026 дала 10 392
 *          молчаливо неверных чтения из 11 880 у контейнера без подписи и шифрования
 *
 * @note Разряд мусора в сумму НЕ входит: им фиксация метит прежнее оглавление правкой
 *       одного октета уже уложенного кадра, и пересчитывать сумму она не обязана
 *
 */
/**
 * @brief Проверка обёртки уложенной записи кадром
 *
 * @details Обёртка ставит заголовок кадра ВПЕРЕДИ поданной записи, метит его мусором и
 *          кладёт контрольную сумму. Проверяется, что вышедший кадр снимается штатным
 *          снятием, объявлен мусором, содержимое отдаёт то самое, а сумма его сходится
 *
 */
TEST_F(ChunkFixture, EnvelopeWraps) {
	// Укладчик кадра
	abc::packer_t packer;
	// Обёртываемая запись
	const string payload(300, 'w');
	// Буфер обёртываемой записи
	vector <uint8_t> record(payload.begin(), payload.end());
	// Выполняем обёртку записи кадром
	ASSERT_TRUE(abc::envelope(record, 7, 3));
	// Выполняем проверку того, что кадр вырос ровно на заголовок свой
	ASSERT_EQ(record.size(), payload.size() + abc::CHUNK_HEADER);
	// Смещение снятия кадра
	size_t offset = 0;
	// Снятое содержимое кадра
	vector <uint8_t> content;
	// Снятые сведения о кадре
	abc::chunk_t chunk;
	// Выполняем снятие обёрнутого кадра
	ASSERT_TRUE(packer.unpack(record.data(), record.size(), offset, content, chunk))
		<< "код отказа: " << abc::message(packer.error());
	// Выполняем проверку того, что кадр объявлен мусором
	ASSERT_TRUE(chunk.waste);
	// Выполняем проверку того, что содержимое кадра не сжато
	ASSERT_EQ(chunk.method, compressor::method_t::NONE);
	// Выполняем проверку того, что содержимое кадра не зашифровано
	ASSERT_FALSE(chunk.encrypted);
	// Выполняем проверку порядкового номера снятого кадра
	ASSERT_EQ(chunk.number, static_cast <uint64_t> (7));
	// Выполняем проверку поколения записи снятого кадра
	ASSERT_EQ(chunk.generation, static_cast <uint32_t> (3));
	// Выполняем проверку снятого содержимого кадра
	ASSERT_EQ(string(content.begin(), content.end()), payload);
	// Выполняем проверку того, что смещение сдвинулось на весь кадр
	ASSERT_EQ(offset, record.size());
	/**
	 * Выполняем проверку того, что сумма обёртки сходится: порча октета содержимого
	 * обязана быть поймана ею наравне с кадром, уложенным укладчиком
	 */
	record.at(abc::CHUNK_HEADER + 10) ^= 0xFF;
	// Выполняем сброс смещения снятия кадра
	offset = 0;
	// Выполняем проверку отказа снятия порченого кадра
	ASSERT_FALSE(packer.unpack(record.data(), record.size(), offset, content, chunk));
	// Выполняем проверку кода отказа снятия порченого кадра
	ASSERT_EQ(packer.error(), abc::error_t::INVALID_CHECKSUM);
}
// Проверка того, что контрольная сумма ловит порчу всякого октета кадра тремя способами
TEST_F(ChunkFixture, ChecksumRefusal) {
	// Укладчик кадра
	abc::packer_t packer;
	// Укладываемое содержимое кадра
	const string payload(512, 'z');
	// Буфер уложенного кадра
	vector <uint8_t> record;
	// Выполняем укладку кадра
	ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 1, 0, record));
	/**
	 * Выполняем проверку того, что нетронутый кадр снимается
	 */
	{
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем проверку снятия нетронутого кадра
		ASSERT_TRUE(packer.unpack(record.data(), record.size(), offset, content, chunk))
			<< "код отказа: " << abc::message(packer.error());
		// Выполняем проверку снятого содержимого кадра
		ASSERT_EQ(string(content.begin(), content.end()), payload);
	}
	/**
	 * Выполняем порчу всякого октета кадра тремя способами: сумма обязана поймать всё
	 */
	{
		// Количество порч, отвеченных отказом суммы
		size_t caught = 0;
		// Количество порч, отвеченных иным отказом
		size_t other = 0;
		// Количество порч, прошедших молча
		size_t silent = 0;
		/**
		 * Выполняем перебор всех октетов уложенного кадра
		 */
		for(size_t place = 0; place < record.size(); place++){
			/**
			 * Выполняем перебор всех способов порчи октета
			 */
			for(const uint8_t mask : {static_cast <uint8_t> (0x01),
			 static_cast <uint8_t> (0x80), static_cast <uint8_t> (0xFF)}){
				// Буфер повреждаемого кадра
				vector <uint8_t> damaged = record;
				// Выполняем порчу очередного октета кадра
				damaged.at(place) = static_cast <uint8_t> (damaged.at(place) ^ mask);
				/**
				 * Если порча пришлась на разряд мусора, кадр остаётся годным: разряд
				 * этот учётный, и сумма ему не следует
				 */
				if((place == abc::CHUNK_FLAGS) && ((mask & ~abc::CHUNK_WASTE) == 0))
					// Переходим к следующему способу порчи
					continue;
				// Смещение снятия кадра
				size_t offset = 0;
				// Снятое содержимое кадра
				vector <uint8_t> content;
				// Снятые сведения о кадре
				abc::chunk_t chunk;
				// Если испорченный кадр снялся
				if(packer.unpack(damaged.data(), damaged.size(), offset, content, chunk)){
					// Если снятое содержимое сошлось с исходным, порча прошла молча
					if(string(content.begin(), content.end()) == payload)
						// Выполняем учёт порчи, прошедшей молча без вреда
						continue;
					// Выполняем учёт порчи, прошедшей молча
					silent++;
				// Если отказ объявлен несошедшейся суммой
				} else if(packer.error() == abc::error_t::INVALID_CHECKSUM)
					// Выполняем учёт порчи, пойманной суммой
					caught++;
				// Иначе выполняем учёт порчи, пойманной иным сторожем
				else other++;
			}
		}
		// Выполняем проверку того, что молча не прошла ни одна порча
		ASSERT_EQ(silent, 0ul) << "порч прошло молча: " << silent
			<< ", поймано суммой: " << caught << ", иными сторожами: " << other;
		// Выполняем проверку того, что сумма поймала подавляющее большинство порч
		ASSERT_GT(caught, other) << "поймано суммой: " << caught << ", иными сторожами: " << other;
	}
	/**
	 * Выполняем проверку того, что пометка кадра мусором суммы не ломает
	 */
	{
		// Буфер помечаемого кадра
		vector <uint8_t> marked = record;
		// Выполняем пометку кадра мусором правкой одного октета
		marked.at(abc::CHUNK_FLAGS) = static_cast <uint8_t> (marked.at(abc::CHUNK_FLAGS) | abc::CHUNK_WASTE);
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем проверку снятия помеченного кадра
		ASSERT_TRUE(packer.unpack(marked.data(), marked.size(), offset, content, chunk))
			<< "код отказа: " << abc::message(packer.error());
		// Выполняем проверку того, что содержимое помеченного кадра снялось верно
		ASSERT_EQ(string(content.begin(), content.end()), payload);
		// Выполняем проверку того, что кадр объявлен мусором
		ASSERT_TRUE(chunk.waste);
	}
}
/**
 * @brief Проверка соответствия заголовка кадра объявленной раскладке
 *
 * @details Раскладка заголовка кадра по октетам объявлена у `CHUNK_HEADER`, а вместе с
 *          нею и выработка контрольной суммы: заголовок с обнулённой суммой и снятым
 *          разрядом мусора, зерно `0x41424348554E4B01`, затем содержимое кадра тем же
 *          зерном. Проверка эта читает поля ПО СМЕЩЕНИЯМ и складывает сумму ПО ЗАПИСИ
 *
 * @note Опора здесь ВНЕ поверяемого: поля читаются не снятием кадра, а прямо из октетов,
 *       и сумма складывается зовом свёртки напрямую, а не через `abc::digest`. Круговой
 *       ход укладки со снятием расхождения такого не видит вовсе - сдвиг поля переживает
 *       его, покуда обе стороны сдвинуты разом
 *
 * @note Величины полей взяты РАЗЛИЧИМЫМИ намеренно: на совпадающих перестановка двух
 *       полей местами прошла бы зелёной
 *
 */
TEST_F(ChunkFixture, HeaderLayout) {
	// Укладчик кадров
	abc::packer_t packer;
	// Укладываемое содержимое кадра
	const string payload = "содержимое кадра";
	// Буфер уложенного кадра
	vector <uint8_t> record;
	// Выполняем укладку кадра с различимыми номером и поколением
	ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 0x1122334455667788ull, 0x09ABCDEFu, record))
		<< "код отказа: " << abc::message(packer.error());
	// Выполняем проверку длины уложенного кадра
	ASSERT_EQ(record.size(), abc::CHUNK_HEADER + payload.size());
	/**
	 * @brief Функция снятия числа с объявленного смещения заголовка кадра
	 *
	 * @param offset смещение снимаемого числа
	 * @param width  ширина снимаемого числа в октетах
	 * @return       снятое число
	 *
	 */
	auto taken = [&record](const size_t offset, const size_t width) noexcept -> uint64_t {
		// Снимаемое с заголовка кадра число
		uint64_t result = 0;
		/**
		 * Выполняем перебор октетов снимаемого числа от младшего к старшему
		 */
		for(size_t i = 0; i < width; i++)
			// Выполняем внесение очередного октета снимаемого числа
			result |= (static_cast <uint64_t> (record.at(offset + i)) << (i * 8));
		// Выводим снятое число
		return result;
	};
	// Метод сжатия содержимого кадра обязан стоять первым октетом
	ASSERT_EQ(record.at(0), static_cast <uint8_t> (compressor::method_t::NONE));
	// Разряды кадра обязаны быть пусты: содержимое не зашифровано и мусором не помечено
	ASSERT_EQ(record.at(abc::CHUNK_FLAGS), 0x00);
	// Место запаса обязано быть заполнено нулями
	ASSERT_EQ(taken(2, 2), 0ull);
	// Длина уложенного содержимого обязана стоять на смещении четыре
	ASSERT_EQ(taken(4, 4), static_cast <uint64_t> (payload.size()));
	// Длина исходного содержимого обязана стоять на смещении восемь
	ASSERT_EQ(taken(8, 4), static_cast <uint64_t> (payload.size()));
	// Порядковый номер кадра обязан стоять на смещении двенадцать
	ASSERT_EQ(taken(12, 8), 0x1122334455667788ull);
	// Поколение записи кадра обязано стоять на смещении двадцать
	ASSERT_EQ(taken(20, 4), 0x09ABCDEFull);
	// Заголовок кадра, приведённый к виду выработки суммы
	vector <uint8_t> head(record.begin(), record.begin() + abc::CHUNK_HEADER);
	// Выполняем снятие разряда мусора с признаков кадра
	head.at(abc::CHUNK_FLAGS) = static_cast <uint8_t> (head.at(abc::CHUNK_FLAGS) & ~abc::CHUNK_WASTE);
	/**
	 * Выполняем обнуление места самой контрольной суммы: в себя она не входит
	 */
	for(size_t i = 0; i < 8; i++)
		// Выполняем обнуление очередного октета контрольной суммы
		head.at(abc::CHUNK_DIGEST + i) = 0x00;
	// Выполняем выработку суммы по заголовку кадра с объявленным зерном
	uint64_t checksum = hashing::generate(head.data(), head.size(), 0x41424348554E4B01ull);
	// Выполняем выработку суммы по содержимому кадра с зерном заголовка
	checksum = hashing::generate(record.data() + abc::CHUNK_HEADER, record.size() - abc::CHUNK_HEADER, checksum);
	// Контрольная сумма обязана стоять на смещении двадцать четыре и отвечать сложенной
	ASSERT_EQ(taken(abc::CHUNK_DIGEST, 8), checksum);
}
/**
 * @brief Проверка отказа снятия кадра с занятыми октетами запаса
 *
 * @details Октеты `2…3` заголовка кадра оставлены впрок, укладка кладёт их нулями, и
 *          снятие нулевыми их требует. Требование равняется на сличение разрядов кадра
 *          и на то же требование у строки оглавления: поле приходит с провода и обязано
 *          быть опознано, иначе занятые кем-то октеты проходят молча
 *
 * @note Сумма кадра здесь пересобирается намеренно: без того отказ пришёл бы о
 *       несошедшейся сумме, и проверка закрепляла бы сумму, а не опознание запаса
 *
 */
TEST_F(ChunkFixture, ReservedOctetsRefused) {
	// Укладчик кадров
	abc::packer_t packer;
	// Укладываемое содержимое кадра
	const string payload = "содержимое кадра";
	/**
	 * Выполняем перебор обоих октетов запаса заголовка кадра
	 */
	for(size_t i = 2; i < 4; i++){
		// Буфер уложенного кадра
		vector <uint8_t> record;
		// Выполняем укладку кадра
		ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 7, 3, record))
			<< "код отказа: " << abc::message(packer.error());
		// Октет запаса обязан быть уложен нулём
		EXPECT_EQ(record.at(i), 0x00) << "смещение октета: " << i;
		// Выполняем занятие очередного октета запаса
		record.at(i) = 0x01;
		// Выполняем пересборку контрольной суммы кадра по правленому заголовку
		abc::fixed(record.data() + abc::CHUNK_DIGEST, abc::digest(record.data(), record.size()), 8);
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Занятый октет запаса обязан отвечаться отказом опознания кадра
		EXPECT_FALSE(packer.unpack(record.data(), record.size(), offset, content, chunk))
			<< "смещение октета: " << i;
		// Отказ обязан быть именно об опознании кадра
		EXPECT_EQ(packer.error(), abc::error_t::INVALID_CHUNK) << "смещение октета: " << i;
	}
}

/**
 * @brief Проверка отказов укладки кадра, у каких причина своя
 *
 * @details Заслонов у укладки два, и причины у них РАЗНЫЕ: буфер, поданный пустым
 *          указателем при объявленных октетах, есть отказ внутренний, а содержимое,
 *          в поле длины кадра не вмещающееся, - отказ длины
 *
 * @note Заведена находкой 05.09.2026, добытой сплошным щупом по местам отказа: обе
 *       причины стояли ненаблюдаемыми
 *
 * @note Половина длины требует размера шире четырёх гигабайт и оттого пропускается там,
 *       где разрядность размера системы полю кадра не шире: сторож там недостижим по
 *       устройству, а не по недосмотру. Память при том НЕ отводится - подаётся один лишь
 *       объявленный размер, ибо сличение стоит ДО обращения к буферу
 *
 */
TEST_F(ChunkFixture, PackingNamesItsRefusals) {
	// Укладчик кадра
	abc::packer_t packer;
	// Буфер собираемого кадра
	vector <uint8_t> record;
	// Укладываемое содержимое кадра
	const string payload(64, 'p');
	/**
	 * Половина первая: буфер, поданный пустым указателем при объявленных октетах
	 */
	ASSERT_FALSE(packer.pack(nullptr, payload.size(), abc::payload_t::TEXT, 1, 0, record));
	// Выполняем проверку названной причины отказа
	ASSERT_EQ(packer.error(), abc::error_t::INTERNAL) << abc::message(packer.error());
	/**
	 * Половина вторая: содержимое, в поле длины кадра не вмещающееся
	 */
	if(numeric_limits <size_t>::max() > static_cast <size_t> (numeric_limits <uint32_t>::max())){
		// Размер содержимого, поле длины кадра превышающий
		const size_t size = (static_cast <size_t> (numeric_limits <uint32_t>::max()) + 1);
		// Выполняем проверку отказа укладки содержимого сверх поля длины кадра
		ASSERT_FALSE(packer.pack(payload.data(), size, abc::payload_t::TEXT, 1, 0, record));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(packer.error(), abc::error_t::INVALID_LENGTH) << abc::message(packer.error());
	}
	/**
	 * Укладка годного содержимого при том работает: без этой половины проверка прошла бы
	 * и у укладчика, не кладущего ничего вовсе
	 */
	ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 1, 0, record))
	 << abc::message(packer.error());
	// Выполняем проверку того, что отказа по укладке годного содержимого не объявлено
	ASSERT_EQ(packer.error(), abc::error_t::NONE) << abc::message(packer.error());
}
/**
 * @brief Проверка того, что снятие сжатого кадра без разжимателя отвечено отказом
 *
 * @details Кадр несёт метод сжатия в себе, а разжиматель кадру не принадлежит: его отдаёт
 *          зовущий. Оттого укладчик и снимающий могут разойтись оснасткою, и кадр,
 *          уложенный сжимающим, попадёт снимающему, сжатия не знающему вовсе
 *
 * @note Это НЕ отказ подсистемы сжатия, каким место числилось прежде: подсистема здесь
 *       исправна, её просто НЕТ. Отказ подсистемы требовал бы поддельного разжимателя,
 *       разлад же оснастки воспроизводится прямо (05.09.2026)
 *
 */
TEST_F(ChunkFixture, UnpackingCompressedWithoutTheCompressorIsRefused) {
	// Буфер уложенного кадра
	vector <uint8_t> record;
	// Укладываемое хорошо сжимаемое содержимое
	const string payload = repeated(200);
	{
		// Укладчик кадров, сжатием оснащённый
		abc::packer_t packer;
		// Выполняем установку модуля сжатия
		packer.compressor(this->_compressor.get());
		// Выполняем укладку кадра
		ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 1, 0, record))
			<< "код отказа: " << abc::message(packer.error());
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем снятие кадра оснащённым укладчиком
		ASSERT_TRUE(packer.unpack(record.data(), record.size(), offset, content, chunk))
			<< "код отказа: " << abc::message(packer.error());
		/**
		 * Выполняем проверку того, что содержимое кадра действительно сжато: без сжатия
		 * заслон ниже стерёг бы пустоту, и проверка проходила бы вхолостую
		 */
		ASSERT_NE(chunk.method, compressor::method_t::NONE)
			<< "сжатие не выполнено, метод подобран: " << static_cast <uint32_t> (packer.suggest(abc::payload_t::TEXT));
	}
	{
		// Укладчик кадров, сжатием НЕ оснащённый
		abc::packer_t packer;
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем проверку того, что снятие сжатого кадра отвечено отказом
		ASSERT_FALSE(packer.unpack(record.data(), record.size(), offset, content, chunk));
		// Выполняем проверку того, что отказ объявлен неудачей сжатия
		ASSERT_EQ(packer.error(), abc::error_t::COMPRESSION_FAILED);
		// Выполняем проверку того, что смещение снятия осталось нетронутым
		ASSERT_EQ(offset, 0u);
		/**
		 * Выполняем проверку того, что заслон стережёт именно сжатие: кадр НЕсжатый тот же
		 * укладчик снимает без всякой оснастки
		 */
		vector <uint8_t> plain;
		// Выполняем укладку несжатого кадра
		ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 1, 0, plain))
			<< "код отказа: " << abc::message(packer.error());
		// Выполняем сброс смещения снятия кадра
		offset = 0;
		// Выполняем проверку того, что несжатый кадр снимается
		ASSERT_TRUE(packer.unpack(plain.data(), plain.size(), offset, content, chunk))
			<< "код отказа: " << abc::message(packer.error());
		// Выполняем проверку снятого содержимого кадра
		ASSERT_EQ(string(content.begin(), content.end()), payload);
	}
}
/**
 * @brief Проверка того, что расхождение ключей отвечено отказом шифрования
 *
 * @details Кадр шифруется отданным извне модулем, а ключ тот выводится из соли и пароля
 *          владельца. Снимающий волен подать модуль с ИНЫМ паролем - и расшифровка
 *          вернёт пустое, а не чужое содержимое. Пустое при непустом исходном и есть
 *          признак отказа
 *
 * @note Место числилось отказом самой подсистемы шифрования и оттого слепым. Подсистема
 *       же здесь исправна: расходятся КЛЮЧИ, и наводится это прямо (05.09.2026)
 *
 */
TEST_F(ChunkFixture, DecryptionWithAForeignKeyIsRefused) {
	// Укладываемое содержимое кадра
	const string payload = "тайное содержимое кадра";
	// Буфер уложенного кадра
	vector <uint8_t> record;
	{
		// Укладчик кадров
		abc::packer_t packer;
		// Настройки укладки кадра
		abc::packer_t::settings_t settings;
		// Выполняем объявление шифрования содержимого кадра
		settings.encrypt = true;
		// Выполняем установку настроек укладки кадра
		packer.settings(settings);
		// Выполняем установку модуля шифрования владельца
		packer.crypto(this->_crypto.get());
		// Выполняем укладку кадра
		ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 1, 0, record))
			<< "код отказа: " << abc::message(packer.error());
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		/**
		 * Выполняем проверку того, что своим же модулем кадр снимается: иначе отказ ниже
		 * принадлежал бы укладке, а не расхождению ключей
		 */
		ASSERT_TRUE(packer.unpack(record.data(), record.size(), offset, content, chunk))
			<< "код отказа: " << abc::message(packer.error());
		// Выполняем проверку снятого содержимого кадра
		ASSERT_EQ(string(content.begin(), content.end()), payload);
	}
	{
		// Модуль шифрования постороннего, паролем расходящийся с владельцем
		crypto_t foreign;
		// Выполняем установку соли шифрования постороннего
		foreign.salt("соль контейнера");
		// Выполняем установку пароля шифрования постороннего
		foreign.password("пароль постороннего");
		// Укладчик кадров постороннего
		abc::packer_t packer;
		// Выполняем установку модуля шифрования постороннего
		packer.crypto(&foreign);
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем проверку того, что снятие кадра чужим ключом отвечено отказом
		ASSERT_FALSE(packer.unpack(record.data(), record.size(), offset, content, chunk));
		// Выполняем проверку того, что отказ объявлен неудачей шифрования
		ASSERT_EQ(packer.error(), abc::error_t::ENCRYPTION_FAILED) << abc::message(packer.error());
		// Выполняем проверку того, что смещение снятия осталось нетронутым
		ASSERT_EQ(offset, 0u);
	}
}
/**
 * @brief Проверка того, что шифрование без пароля отвечено отказом
 *
 * @details Ключ шифрования выводится из соли и ПАРОЛЯ владельца, а модуль шифрования
 *          отдаётся извне и настраивается зовущим. Модуль, пароля не получивший, ключа не
 *          выведет, и шифрование вернёт пустое при непустом исходном - то и есть отказ
 *
 * @note Место числилось отказом самой подсистемы шифрования и оттого слепым. Подсистема
 *       здесь исправна, ей просто нечем работать: настройка модуля - забота зовущего, и
 *       забыть её он волен (05.09.2026)
 *
 */
TEST_F(ChunkFixture, EncryptionWithoutThePasswordIsRefused) {
	// Укладываемое содержимое кадра
	const string payload = "тайное содержимое кадра";
	{
		// Модуль шифрования, пароля не получивший
		crypto_t bare;
		// Выполняем установку соли шифрования
		bare.salt("соль контейнера");
		// Укладчик кадров
		abc::packer_t packer;
		// Настройки укладки кадра
		abc::packer_t::settings_t settings;
		// Выполняем объявление шифрования содержимого кадра
		settings.encrypt = true;
		// Выполняем установку настроек укладки кадра
		packer.settings(settings);
		// Выполняем установку модуля шифрования без пароля
		packer.crypto(&bare);
		// Буфер уложенного кадра
		vector <uint8_t> record;
		// Выполняем проверку того, что укладка кадра отвечена отказом
		ASSERT_FALSE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 1, 0, record));
		// Выполняем проверку того, что отказ объявлен неудачей шифрования
		ASSERT_EQ(packer.error(), abc::error_t::ENCRYPTION_FAILED) << abc::message(packer.error());
	}
	/**
	 * Выполняем проверку того, что отказ принадлежал НЕДОСТАЮЩЕМУ ПАРОЛЮ: с паролем тот
	 * же кадр укладывается и снимается
	 */
	{
		// Укладчик кадров
		abc::packer_t packer;
		// Настройки укладки кадра
		abc::packer_t::settings_t settings;
		// Выполняем объявление шифрования содержимого кадра
		settings.encrypt = true;
		// Выполняем установку настроек укладки кадра
		packer.settings(settings);
		// Выполняем установку модуля шифрования владельца
		packer.crypto(this->_crypto.get());
		// Буфер уложенного кадра
		vector <uint8_t> record;
		// Выполняем укладку кадра
		ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 1, 0, record))
			<< "код отказа: " << abc::message(packer.error());
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем снятие кадра
		ASSERT_TRUE(packer.unpack(record.data(), record.size(), offset, content, chunk))
			<< "код отказа: " << abc::message(packer.error());
		// Выполняем проверку снятого содержимого кадра
		ASSERT_EQ(string(content.begin(), content.end()), payload);
	}
}
/**
 * @brief Проверка того, что порча сжатого содержимого отвечена отказом сжатия
 *
 * @details Содержимое кадра сжато, а разжатие идёт по октетам, прочитанным из самого
 *          контейнера: испорченные, они разжимателю негодны, и тот вернёт пустое.
 *          Пустое при непустом ИСХОДНОМ и есть признак отказа - длина исходного объявлена
 *          кадром и потому известна
 *
 * @note Сумма кадра пересчитывается: без того отказ придёт по ней, не дойдя до разжатия,
 *       и проверка стерегла бы вовсе не то место. До 05.09.2026 место стояло слепым
 *
 */
TEST_F(ChunkFixture, CorruptedCompressedContentIsRefused) {
	// Укладчик кадров
	abc::packer_t packer;
	// Выполняем установку модуля сжатия
	packer.compressor(this->_compressor.get());
	// Укладываемое хорошо сжимаемое содержимое
	const string payload = repeated(200);
	// Буфер уложенного кадра
	vector <uint8_t> record;
	// Выполняем укладку кадра
	ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 1, 0, record))
		<< "код отказа: " << abc::message(packer.error());
	{
		// Смещение снятия кадра
		size_t offset = 0;
		// Снятое содержимое кадра
		vector <uint8_t> content;
		// Снятые сведения о кадре
		abc::chunk_t chunk;
		// Выполняем снятие нетронутого кадра
		ASSERT_TRUE(packer.unpack(record.data(), record.size(), offset, content, chunk))
			<< "код отказа: " << abc::message(packer.error());
		/**
		 * Выполняем проверку того, что содержимое кадра сжато: без сжатия порча ниже
		 * пришлась бы на открытые октеты, и отказ был бы не тот
		 */
		ASSERT_NE(chunk.method, compressor::method_t::NONE)
			<< "сжатие не выполнено, метод подобран: " << static_cast <uint32_t> (packer.suggest(abc::payload_t::TEXT));
	}
	// Выполняем проверку того, что содержимое кадра в запись умещается
	ASSERT_GT(record.size(), static_cast <size_t> (abc::CHUNK_HEADER) + 4);
	/**
	 * Выполняем порчу сжатого содержимого кадра: правятся октеты ЗА заголовком, сама же
	 * объявленная длина остаётся прежней
	 */
	for(size_t i = 0; i < 4; i++)
		// Выполняем порчу очередного октета сжатого содержимого
		record.at(static_cast <size_t> (abc::CHUNK_HEADER) + i) ^= 0xFF;
	/**
	 * Выполняем обновление контрольной суммы кадра: без того отказ придёт по сумме, не
	 * дойдя до разжатия
	 */
	{
		// Выполняем получение длины уложенного содержимого кадра
		const size_t length = static_cast <size_t> (abc::gather(record.data() + 4, 4));
		// Выполняем укладку обновлённой контрольной суммы кадра
		abc::fixed(record.data() + abc::CHUNK_DIGEST,
		 abc::digest(record.data(), abc::CHUNK_HEADER + length), 8);
	}
	// Смещение снятия кадра
	size_t offset = 0;
	// Снятое содержимое кадра
	vector <uint8_t> content;
	// Снятые сведения о кадре
	abc::chunk_t chunk;
	// Выполняем проверку того, что снятие порченого кадра отвечено отказом
	ASSERT_FALSE(packer.unpack(record.data(), record.size(), offset, content, chunk));
	// Выполняем проверку того, что отказ объявлен неудачей сжатия
	ASSERT_EQ(packer.error(), abc::error_t::COMPRESSION_FAILED) << abc::message(packer.error());
	// Выполняем проверку того, что смещение снятия осталось нетронутым
	ASSERT_EQ(offset, 0u);
}
/**
 * @brief Проверка того, что содержимое длиннее объявленного отвергается пределом разжатия
 *
 * @details Объявленная длина исходного отдаётся разжимателю пределом. Кадр, объявивший
 *          исходное короче настоящего, разжиматель отвергает пустым ответом, не отведя
 *          памяти сверх предела, и отказ объявляется неудачей сжатия
 *
 * @note Проверка ЗРЯЧА по коду отказа: без передачи предела разжатие проходит целиком,
 *       и тот же кадр отвергается уже сличением длины после разжатия - кодом
 *       INVALID_CHUNK, а не COMPRESSION_FAILED. Разница в памяти этим и отражена
 *
 */
TEST_F(ChunkFixture, ContentLongerThanDeclaredIsRefusedByTheLimit) {
	// Укладчик кадров
	abc::packer_t packer;
	// Выполняем установку модуля сжатия
	packer.compressor(this->_compressor.get());
	// Укладываемое хорошо сжимаемое содержимое
	const string payload = repeated(200);
	// Буфер уложенного кадра
	vector <uint8_t> record;
	// Выполняем укладку кадра
	ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 1, 0, record))
		<< "код отказа: " << abc::message(packer.error());
	// Выполняем проверку того, что кадр уложен сжатым
	ASSERT_NE(static_cast <compressor::method_t> (record.at(0)), compressor::method_t::NONE);
	// Выполняем проверку того, что объявлена настоящая длина исходного
	ASSERT_EQ(abc::gather(record.data() + 8, 4), payload.size());
	// Выполняем занижение объявленной длины исходного
	abc::fixed(record.data() + 8, payload.size() - 1, 4);
	{
		// Выполняем получение длины уложенного содержимого кадра
		const size_t length = static_cast <size_t> (abc::gather(record.data() + 4, 4));
		// Выполняем укладку обновлённой контрольной суммы кадра
		abc::fixed(record.data() + abc::CHUNK_DIGEST,
		 abc::digest(record.data(), abc::CHUNK_HEADER + length), 8);
	}
	// Смещение снятия кадра
	size_t offset = 0;
	// Снятое содержимое кадра
	vector <uint8_t> content;
	// Снятые сведения о кадре
	abc::chunk_t chunk;
	// Выполняем проверку того, что снятие кадра отвечено отказом
	ASSERT_FALSE(packer.unpack(record.data(), record.size(), offset, content, chunk));
	// Выполняем проверку того, что отказ дан разжимателем по пределу
	ASSERT_EQ(packer.error(), abc::error_t::COMPRESSION_FAILED) << abc::message(packer.error());
	// Выполняем проверку того, что смещение снятия осталось нетронутым
	ASSERT_EQ(offset, 0u);
}
/**
 * @brief Проверка того, что сжатый кадр, объявивший пустое исходное, отвергается
 *
 * @details Укладка такого кадра не даёт, и отвергается он ДО разжатия: нулевой предел
 *          разжимателю означает общий предел в 1 ГиБ
 *
 * @note Исходом заслон НЕ ЗРЯЧ: без него тот же кадр отвергается сличением длины тем же
 *       кодом INVALID_CHUNK. Проверка закрепляет отказ, а не место его
 *
 */
TEST_F(ChunkFixture, CompressedChunkDeclaringNoOriginIsRefused) {
	// Укладчик кадров
	abc::packer_t packer;
	// Выполняем установку модуля сжатия
	packer.compressor(this->_compressor.get());
	// Укладываемое хорошо сжимаемое содержимое
	const string payload = repeated(200);
	// Буфер уложенного кадра
	vector <uint8_t> record;
	// Выполняем укладку кадра
	ASSERT_TRUE(packer.pack(payload.data(), payload.size(), abc::payload_t::TEXT, 1, 0, record))
		<< "код отказа: " << abc::message(packer.error());
	// Выполняем проверку того, что кадр уложен сжатым
	ASSERT_NE(static_cast <compressor::method_t> (record.at(0)), compressor::method_t::NONE);
	// Выполняем обнуление объявленной длины исходного
	abc::fixed(record.data() + 8, 0, 4);
	{
		// Выполняем получение длины уложенного содержимого кадра
		const size_t length = static_cast <size_t> (abc::gather(record.data() + 4, 4));
		// Выполняем укладку обновлённой контрольной суммы кадра
		abc::fixed(record.data() + abc::CHUNK_DIGEST,
		 abc::digest(record.data(), abc::CHUNK_HEADER + length), 8);
	}
	// Смещение снятия кадра
	size_t offset = 0;
	// Снятое содержимое кадра
	vector <uint8_t> content;
	// Снятые сведения о кадре
	abc::chunk_t chunk;
	// Выполняем проверку того, что снятие кадра отвечено отказом
	ASSERT_FALSE(packer.unpack(record.data(), record.size(), offset, content, chunk));
	// Выполняем проверку того, что отказ объявлен неопознанием кадра
	ASSERT_EQ(packer.error(), abc::error_t::INVALID_CHUNK) << abc::message(packer.error());
	// Выполняем проверку того, что смещение снятия осталось нетронутым
	ASSERT_EQ(offset, 0u);
}
/**
 * @brief Проверка того, что воронка отказа укладчика доносит причину журналу
 *
 * @details Воронка `Packer::fail` заводит код отказа и объявляет его журналу. Объявление
 *          это - единственный путь, каким об отказе узнаёт СТОРОННИЙ наблюдатель: зовущий
 *          видит лишь ложь возврата, а причину спрашивает не всякий
 *
 * @note Воронка эта ЧЕТВЁРТАЯ в своём роду и закрепляется ПОРОЗНЬ. Близнецы её -
 *       `Editor::fail`, `Fetcher::fail` и `Merkle::fail` - молчали тем же молчанием и
 *       закреплены каждая своею проверкою: работы разные, и закрепление одной другую не
 *       стережёт. Молчание всех четырёх об одном: набор спрашивал причину работою
 *       `error()`, а журнала не спрашивал никто
 *
 */
TEST_F(ChunkFixture, ThePackerFunnelReportsItsCauseToTheJournal) {
	/**
	 * Возвращаем уровень записей, гашение снимая.
	 *
	 * @warning Поверке этой журнал НУЖЕН, и она обязана заявить нужду свою САМА:
	 *          сторож гашения своего набора глушит журнал у всякой его проверки,
	 *          а полагаться на состояние, оставленное соседями, значило бы городить
	 *          поверку, чей исход зависит от порядка запуска
	 *
	 */
	awh::log::level(awh::log::level_t::ALL);
	// Донесения, снятые с журнала подпискою
	vector <string> journal;
	// Разрешаем отложенный вывод: подписка кормится именно им
	awh::log::mode({awh::log::mode_t::DEFERRED});
	// Выполняем подписку на журнал ради разбора донесений об отказах
	awh::log::subscribe([&journal](const awh::log::flag_t, const string_view text) noexcept -> void {
		// Выполняем накопление очередного донесения журнала
		journal.emplace_back(text);
	});
	// Укладчик кадров контейнера
	abc::packer_t packer;
	// Смещение снятия кадра
	size_t offset = 0;
	// Содержимое снятого кадра
	vector <uint8_t> payload;
	// Сведения о снятом кадре
	abc::chunk_t chunk;
	/**
	 * Выполняем снятие кадра из НЕДОСТАЮЩИХ октетов: работа обязана быть отвечена отказом
	 */
	const vector <uint8_t> shortage(4, 0x00);
	// Выполняем проверку того, что снятие короткого кадра отвечено отказом
	ASSERT_FALSE(packer.unpack(shortage.data(), shortage.size(), offset, payload, chunk))
		<< "короткий кадр снят, проверка негодна";
	// Выполняем получение объявленной причины отказа
	const abc::error_t cause = packer.error();
	// Выполняем проверку того, что причина отказа объявлена
	ASSERT_NE(cause, abc::error_t::NONE) << "отказ причины не объявил, проверка негодна";
	// Выполняем проверку того, что журнал донесение об отказе принял
	ASSERT_FALSE(journal.empty()) << "отказ журналу не объявлен вовсе";
	// Признак того, что донесение несёт объявленную причину отказа
	bool named = false;
	/**
	 * Выполняем перебор всех накопленных донесений журнала
	 */
	for(const string & line : journal)
		// Отмечаем, что очередное донесение несёт объявленную причину отказа
		named = (named || (line.find(abc::message(cause)) != string::npos));
	/**
	 * Выполняем проверку того, что донесение несёт ИМЕННО объявленную причину
	 */
	ASSERT_TRUE(named) << "донесение не несёт объявленной причины «" << abc::message(cause)
		<< "», первое из принятых: " << journal.front();
	// Выполняем снятие подписки на журнал
	awh::log::subscribe(nullptr);
}
/**
 * @brief Проверка того, что сумма недостающих октетов кадра пуста
 *
 * @details Выработка суммы кадра отвечает не отказом, а ЧИСЛОМ, и потому заслон здесь -
 *          единственное, что стоит между коротким буфером и переносом тридцати двух октетов
 *          заголовка. Обесточенный, он обратил бы всякий короткий буфер в чтение за его
 *          пределом, а итогом отдал бы сумму, выработанную по чужой памяти: сумму
 *          НЕПОВТОРИМУЮ, отчего сличение её с уложенной отказывало бы то и дело
 *
 * @note Утверждается НУЛЬ намеренно: у работы, отвечающей числом, нуль и есть объявленный
 *       признак невыработки, иного она подать не может
 *
 */
TEST_F(ChunkFixture, TheDigestOfAShortChunkIsEmpty) {
	// Выполняем проверку того, что сумма пустого указателя пуста
	ASSERT_EQ(abc::digest(nullptr, abc::CHUNK_HEADER), 0ull) << "сумма пустого указателя выработана";
	/**
	 * Выполняем перебор всех длин буфера, заголовку кадра недостающих
	 */
	for(size_t length = 1; length < abc::CHUNK_HEADER; length++){
		/**
		 * Поданные октеты кадра: буфер отводится РОВНО по длине, оттого чтение за его
		 * пределом остаётся чтением за пределом, а не чтением запаса
		 */
		const vector <uint8_t> buffer(length, 0x5A);
		// Выполняем проверку того, что сумма недостающих октетов пуста
		ASSERT_EQ(abc::digest(buffer.data(), buffer.size()), 0ull)
			<< "сумма выработана по короткому кадру, длина: " << length;
	}
	/**
	 * Выполняем проверку того, что кадр ПОЛНОЙ длины сумму даёт: без того проверка
	 * прошла бы и у работы, отвечающей нулём всегда
	 */
	{
		// Поданные октеты кадра полной длины
		const vector <uint8_t> buffer(abc::CHUNK_HEADER, 0x5A);
		// Выполняем проверку того, что сумма кадра полной длины выработана
		ASSERT_NE(abc::digest(buffer.data(), buffer.size()), 0ull) << "сумма целого кадра не выработана";
	}
}

/**
 * @brief Проверка снятия кадра из пустого буфера
 *
 * @details Снятие кадра из пустого буфера обязано отказать с установленной
 *          причиной, а содержимое после отказа обязано очиститься
 *
 */
TEST_F(ChunkFixture, UnpackEmptyBufferRefused) {
	// Укладчик кадров контейнера
	abc::packer_t packer;
	// Смещение снятия кадра
	size_t offset = 7;
	// Содержимое снятого кадра прежнее
	vector <uint8_t> payload = {0x41};
	// Сведения о снятом кадре
	abc::chunk_t chunk;
	// Снятие кадра из пустого буфера обязано отказать
	ASSERT_FALSE(packer.unpack(nullptr, 0, offset, payload, chunk));
	// Причина отказа обязана быть объявлена
	ASSERT_NE(packer.error(), abc::error_t::NONE);
	// Содержимое после отказа обязано очиститься
	ASSERT_TRUE(payload.empty());
}

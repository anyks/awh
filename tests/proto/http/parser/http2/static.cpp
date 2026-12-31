/**
 * @file static.cpp
 * @date 2026-07-19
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
 * @brief Статические тесты парсера протокола HTTP/2 — проверка создания и сброса объекта модуля,
 *        а также корректности разбора фреймов, управления состояниями потоков,
 *        окнами flow control и кодирования HPACK
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <string>
#include <memory>
#include <vector>
#include <utility>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <functional>

/**
 * Подключаем заголовочный файлы проекта
 */
#include "http2.hpp"

/**
 * Подписываемся на пространство имён HTTP-протокола
 */
using namespace awh::proto::http;

/**
 * @brief Вспомогательные функции тестов (внутренняя компоновка)
 *
 */
namespace {
	/**
	 * @brief Функция сборки произвольного кадра HTTP/2
	 *
	 * @param type    тип кадра
	 * @param flags   флаги кадра
	 * @param sid     идентификатор потока
	 * @param payload полезная нагрузка кадра
	 * @return        собранный кадр
	 *
	 */
	std::string frame(const uint8_t type, const uint8_t flags, const uint32_t sid, const std::string & payload) noexcept {
		// Результат работы функции - собранный кадр
		std::string result;
		// Дописываем 24-битную длину полезной нагрузки
		result.push_back(static_cast <char> ((payload.size() >> 16) & 0xFF));
		result.push_back(static_cast <char> ((payload.size() >> 8) & 0xFF));
		result.push_back(static_cast <char> (payload.size() & 0xFF));
		// Дописываем тип кадра
		result.push_back(static_cast <char> (type));
		// Дописываем флаги кадра
		result.push_back(static_cast <char> (flags));
		// Дописываем идентификатор потока
		result.push_back(static_cast <char> ((sid >> 24) & 0x7F));
		result.push_back(static_cast <char> ((sid >> 16) & 0xFF));
		result.push_back(static_cast <char> ((sid >> 8) & 0xFF));
		result.push_back(static_cast <char> (sid & 0xFF));
		// Дописываем полезную нагрузку
		result += payload;
		// Выводим собранный кадр
		return result;
	}
	/**
	 * @brief Функция сборки блока заголовков литералами без индексирования (RFC 7541 §6.2.2)
	 *
	 * @details Литерал без индексирования динамическую таблицу не меняет, поэтому
	 *          собранный вручную блок не расходится с состоянием кодера пира.
	 *          Названия и значения кодируются без Хаффмана и длиной до 127 октетов -
	 *          для проверок этого достаточно
	 *
	 * @param fields список полей блока
	 * @return       собранный блок заголовков
	 *
	 */
	std::string block(const std::vector <std::pair <std::string, std::string>> & fields) noexcept {
		// Результат работы функции - собранный блок заголовков
		std::string result;
		/**
		 * Выполняем перебор всех полей блока
		 */
		for(const auto & field : fields){
			// Дописываем префикс литерала без индексирования с новым названием
			result.push_back('\x00');
			// Дописываем длину названия поля
			result.push_back(static_cast <char> (field.first.size() & 0x7F));
			// Дописываем название поля
			result += field.first;
			// Дописываем длину значения поля
			result.push_back(static_cast <char> (field.second.size() & 0x7F));
			// Дописываем значение поля
			result += field.second;
		}
		// Выводим собранный блок заголовков
		return result;
	}
}

/**
 * ==================== HPACK: целочисленное кодирование (RFC 7541 §5.1) ====================
 */

/**
 * @brief Метод проверки кодирования и декодирования целых с префиксом переменной длины
 *
 */
TEST(Http2Hpack, IntegerCodecTest){
	// Буфер закодированного целого
	std::string out;
	// Кодируем значение 10 с префиксом 5 бит (RFC 7541 C.1.1 - помещается в префикс)
	h2::hpack::prefixed::encode(out, 10, 5, 0x00);
	// Проверяем что значение закодировано одним байтом
	ASSERT_EQ(out.size(), 1u);
	// Проверяем байт закодированного значения
	ASSERT_EQ(static_cast <uint8_t> (out[0]), 0x0A);
	// Очищаем буфер закодированного целого
	out.clear();
	// Кодируем значение 1337 с префиксом 5 бит (RFC 7541 C.1.2 - многобайтовое продолжение)
	h2::hpack::prefixed::encode(out, 1337, 5, 0x00);
	// Проверяем что значение закодировано тремя байтами
	ASSERT_EQ(out.size(), 3u);
	// Проверяем первый байт (префикс заполнен целиком)
	ASSERT_EQ(static_cast <uint8_t> (out[0]), 0x1F);
	// Проверяем второй байт продолжения
	ASSERT_EQ(static_cast <uint8_t> (out[1]), 0x9A);
	// Проверяем третий байт продолжения
	ASSERT_EQ(static_cast <uint8_t> (out[2]), 0x0A);
	// Декодированное значение
	uint64_t value = 0;
	// Количество прочитанных байт
	size_t consumed = 0;
	// Декодируем закодированное значение обратно
	ASSERT_EQ(h2::hpack::prefixed::decode(reinterpret_cast <const uint8_t *> (out.data()), out.size(), 5, value, consumed), h2::status_t::OK);
	// Проверяем декодированное значение
	ASSERT_EQ(value, 1337u);
	// Проверяем количество прочитанных байт
	ASSERT_EQ(consumed, 3u);
	// Декодируем неполный буфер (без последнего байта продолжения)
	ASSERT_EQ(h2::hpack::prefixed::decode(reinterpret_cast <const uint8_t *> (out.data()), out.size() - 1, 5, value, consumed), h2::status_t::INCOMPLETE);
	// Формируем заведомо переполняющую последовательность продолжений
	const std::string overflow = "\x1F\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\x7F";
	// Декодируем переполняющую последовательность - ожидаем ошибку
	ASSERT_EQ(h2::hpack::prefixed::decode(reinterpret_cast <const uint8_t *> (overflow.data()), overflow.size(), 5, value, consumed), h2::status_t::ERROR);
}

/**
 * @brief Метод проверки Huffman-кодирования строк (RFC 7541 Appendix B)
 *
 */
TEST(Http2Hpack, HuffmanCodecTest){
	// Буфер закодированной строки
	std::string encoded;
	// Кодируем строку из примера RFC 7541 C.4.1
	h2::hpack::huffman::encode("www.example.com", encoded);
	// Формируем эталон закодированной строки из RFC 7541 C.4.1
	const std::string expected = "\xF1\xE3\xC2\xE5\xF2\x3A\x6B\xA0\xAB\x90\xF4\xFF";
	// Проверяем что строка закодирована как в эталоне
	ASSERT_EQ(encoded, expected);
	// Проверяем что предвычисленная длина совпадает с фактической
	ASSERT_EQ(h2::hpack::huffman::length("www.example.com"), encoded.size());
	// Буфер декодированной строки
	std::string decoded;
	// Декодируем закодированную строку обратно
	ASSERT_TRUE(h2::hpack::huffman::decode(reinterpret_cast <const uint8_t *> (encoded.data()), encoded.size(), decoded));
	// Проверяем что строка декодирована без искажений
	ASSERT_EQ(decoded, "www.example.com");
	// Формируем строку со всеми значениями октетов
	std::string binary;
	/**
	 * Выполняем формирование строки со всеми значениями октетов
	 */
	for(uint16_t i = 0; i < 256; ++i)
		// Дописываем очередной октет
		binary.push_back(static_cast <char> (i));
	// Очищаем буфер закодированной строки
	encoded.clear();
	// Очищаем буфер декодированной строки
	decoded.clear();
	// Кодируем бинарную строку
	h2::hpack::huffman::encode(binary, encoded);
	// Декодируем бинарную строку обратно
	ASSERT_TRUE(h2::hpack::huffman::decode(reinterpret_cast <const uint8_t *> (encoded.data()), encoded.size(), decoded));
	// Проверяем что бинарная строка пережила кодирование без искажений
	ASSERT_EQ(decoded, binary);
	/**
	 * Декодирование идёт табличными шагами по шестнадцать бит, а хвост, на котором
	 * шага уже не набирается, и коды длиннее шестнадцати бит - побитовым спуском
	 * по дереву. Переход между путями обязан быть незаметен на любом выравнивании
	 * хвоста и на любом символе, поэтому перебираются все значения октета
	 * во всех длинах, дающих различные остатки по модулю восьми бит
	 */
	for(uint16_t letter = 0; letter < 256; ++letter){
		/**
		 * Выполняем перебор всех длин строки, покрывающих все выравнивания хвоста
		 */
		for(size_t length = 1; length <= 24; ++length){
			// Формируем строку из повторяющегося октета
			const std::string sample(length, static_cast <char> (letter));
			// Очищаем буфер закодированной строки
			encoded.clear();
			// Очищаем буфер декодированной строки
			decoded.clear();
			// Кодируем строку из повторяющегося октета
			h2::hpack::huffman::encode(sample, encoded);
			// Проверяем что предвычисленная длина совпадает с фактической
			ASSERT_EQ(h2::hpack::huffman::length(sample), encoded.size());
			// Декодируем строку обратно
			ASSERT_TRUE(h2::hpack::huffman::decode(reinterpret_cast <const uint8_t *> (encoded.data()), encoded.size(), decoded));
			// Проверяем что строка пережила кодирование без искажений
			ASSERT_EQ(decoded, sample);
		}
	}
	/**
	 * Заполнение хвоста задано единичными битами и не длиннее семи (RFC 7541 §5.2):
	 * нулевой бит в заполнении и заполнение в целый октет - ошибка сжатия
	 */
	const std::string zero = "\xF1\xE3\xC2\xE5\xF2\x3A\x6B\xA0\xAB\x90\xF4\xFE";
	// Декодируем строку с нулевым битом в заполнении - ожидаем ошибку
	ASSERT_FALSE(h2::hpack::huffman::decode(reinterpret_cast <const uint8_t *> (zero.data()), zero.size(), decoded));
	// Формируем строку с заполнением длиною в целый октет
	const std::string padded = "\xF1\xE3\xC2\xE5\xF2\x3A\x6B\xA0\xAB\x90\xF4\xFF\xFF";
	// Декодируем строку с избыточным заполнением - ожидаем ошибку
	ASSERT_FALSE(h2::hpack::huffman::decode(reinterpret_cast <const uint8_t *> (padded.data()), padded.size(), decoded));
	// Формируем строку с кодом символа EOS, который внутри потока недопустим
	const std::string eos = "\xFF\xFF\xFF\xFF\xFF";
	// Декодируем строку с кодом EOS - ожидаем ошибку
	ASSERT_FALSE(h2::hpack::huffman::decode(reinterpret_cast <const uint8_t *> (eos.data()), eos.size(), decoded));
}

/**
 * @brief Метод проверки статической таблицы HPACK (RFC 7541 Appendix A)
 *
 */
TEST(Http2Hpack, StaticTableTest){
	// Получаем первую запись статической таблицы
	const h2::hpack::static_entry_t * first = h2::hpack::staticTable(1);
	// Проверяем что запись существует
	ASSERT_TRUE(first != nullptr);
	// Проверяем название заголовка первой записи
	ASSERT_EQ(first->name, ":authority");
	// Получаем вторую запись статической таблицы
	const h2::hpack::static_entry_t * second = h2::hpack::staticTable(2);
	// Проверяем название заголовка второй записи
	ASSERT_EQ(second->name, ":method");
	// Проверяем значение заголовка второй записи
	ASSERT_EQ(second->value, "GET");
	// Получаем последнюю запись статической таблицы
	const h2::hpack::static_entry_t * last = h2::hpack::staticTable(h2::hpack::STATIC_TABLE_SIZE);
	// Проверяем название заголовка последней записи
	ASSERT_EQ(last->name, "www-authenticate");
	// Проверяем что нулевой индекс невалиден
	ASSERT_TRUE(h2::hpack::staticTable(0) == nullptr);
	// Проверяем что индекс за пределами таблицы невалиден
	ASSERT_TRUE(h2::hpack::staticTable(h2::hpack::STATIC_TABLE_SIZE + 1) == nullptr);
}

/**
 * @brief Метод проверки динамической таблицы HPACK с вытеснением по размеру (RFC 7541 §4)
 *
 */
TEST(Http2Hpack, DynamicTableTest){
	// Создаём динамическую таблицу
	h2::hpack::dynamic_table_t table(4096);
	// Добавляем запись в таблицу
	table.add("host", "anyks.com");
	// Проверяем количество записей таблицы
	ASSERT_EQ(table.count(), 1u);
	// Проверяем суммарный размер таблицы (len(name) + len(value) + 32, RFC 7541 §4.1)
	ASSERT_EQ(table.size(), static_cast <uint32_t> (4 + 9 + 32));
	// Добавляем вторую запись в таблицу
	table.add("user-agent", "awh");
	// Проверяем что свежая запись доступна под индексом 1
	ASSERT_EQ(table.at(1)->name, "user-agent");
	// Проверяем что старая запись сместилась на индекс 2
	ASSERT_EQ(table.at(2)->name, "host");
	// Проверяем что индекс за пределами таблицы невалиден
	ASSERT_TRUE(table.at(3) == nullptr);
	// Уменьшаем лимит размера таблицы до размера одной записи
	table.setMaxSize(static_cast <uint32_t> (10 + 3 + 32));
	// Проверяем что старая запись вытеснена
	ASSERT_EQ(table.count(), 1u);
	// Проверяем что осталась самая свежая запись
	ASSERT_EQ(table.at(1)->name, "user-agent");
	// Обнуляем лимит размера таблицы
	table.setMaxSize(0);
	// Проверяем что таблица полностью очищена
	ASSERT_EQ(table.count(), 0u);
}

/**
 * @brief Метод проверки сквозного кодирования и декодирования заголовков (Encoder -> Decoder)
 *
 */
TEST(Http2Hpack, EncoderDecoderRoundtripTest){
	// Создаём кодер HPACK
	h2::hpack::encoder_t encoder;
	// Создаём декодер HPACK
	h2::hpack::decoder_t decoder;
	// Формируем список кодируемых заголовков
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода (полное совпадение со статической таблицей)
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок пути
	fields.emplace_back(":path", "/index.html?q=awh");
	// Дописываем обычный заголовок (попадёт в динамическую таблицу)
	fields.emplace_back("user-agent", "awh/1.0");
	// Дописываем чувствительный заголовок (Literal Never Indexed, в таблицу не попадёт)
	fields.emplace_back("authorization", "Bearer secret-token");
	// Буфер первого закодированного блока
	std::string first;
	// Кодируем первый блок заголовков
	encoder.encode(fields, first, true);
	// Список декодированных заголовков (представления в арену декодера)
	std::vector <h2::hpack::field_view_t> decoded;
	// Код ошибки протокола
	h2::error_t err = h2::error_t::NO_ERROR;
	// Декодируем первый блок заголовков
	ASSERT_EQ(decoder.decode(first, decoded, 0, err), h2::status_t::OK);
	// Проверяем количество декодированных заголовков
	ASSERT_EQ(decoded.size(), fields.size());
	/**
	 * Выполняем сверку всех декодированных заголовков с оригиналом
	 */
	for(size_t i = 0; i < fields.size(); ++i){
		// Проверяем название заголовка
		ASSERT_EQ(decoded[i].name, fields[i].name);
		// Проверяем значение заголовка
		ASSERT_EQ(decoded[i].value, fields[i].value);
	}
	// Проверяем что чувствительный заголовок не попал в динамическую таблицу кодера
	ASSERT_EQ(encoder.table().count(), 2u);
	// Буфер второго закодированного блока
	std::string second;
	// Кодируем тот же список заголовков повторно (индексация через динамическую таблицу)
	encoder.encode(fields, second, true);
	// Проверяем что повторный блок закодирован компактнее первого
	ASSERT_LT(second.size(), first.size());
	// Очищаем список декодированных заголовков
	decoded.clear();
	// Декодируем второй блок заголовков (динамические таблицы синхронны)
	ASSERT_EQ(decoder.decode(second, decoded, 0, err), h2::status_t::OK);
	// Проверяем количество декодированных заголовков
	ASSERT_EQ(decoded.size(), fields.size());
	/**
	 * Выполняем сверку всех декодированных заголовков с оригиналом
	 */
	for(size_t i = 0; i < fields.size(); ++i){
		// Проверяем название заголовка (взято из динамической таблицы)
		ASSERT_EQ(decoded[i].name, fields[i].name);
		// Проверяем значение заголовка
		ASSERT_EQ(decoded[i].value, fields[i].value);
	}
}

/**
 * @brief Метод проверки пофиледного кодирования заголовков (zero-copy API кодера)
 *
 */
TEST(Http2Hpack, EncoderPerFieldTest){
	// Создаём кодер HPACK для пофиледного кодирования
	h2::hpack::encoder_t fieldEncoder;
	// Создаём кодер HPACK для кодирования списком
	h2::hpack::encoder_t listEncoder;
	// Буфер блока пофиледного кодирования
	std::string fieldBlock;
	// Начинаем кодирование блока заголовков
	fieldEncoder.begin(fieldBlock);
	// Кодируем заголовки по одному
	fieldEncoder.encode(":method", "POST", fieldBlock);
	// Кодируем очередной заголовок
	fieldEncoder.encode(":path", "/upload", fieldBlock);
	// Кодируем очередной заголовок
	fieldEncoder.encode("content-type", "text/plain", fieldBlock);
	// Кодируем чувствительный заголовок явно
	fieldEncoder.encode("x-token", "secret", fieldBlock, true);
	// Формируем тот же список заголовков
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода
	fields.emplace_back(":method", "POST");
	// Дописываем псевдо-заголовок пути
	fields.emplace_back(":path", "/upload");
	// Дописываем обычный заголовок
	fields.emplace_back("content-type", "text/plain");
	// Дописываем чувствительный заголовок
	fields.emplace_back("x-token", "secret", true);
	// Буфер блока кодирования списком
	std::string listBlock;
	// Кодируем список заголовков целиком
	listEncoder.encode(fields, listBlock, true);
	// Проверяем что оба способа кодирования дают идентичный блок
	ASSERT_EQ(fieldBlock, listBlock);
	// Проверяем что чувствительный заголовок не попал в динамическую таблицу
	ASSERT_EQ(fieldEncoder.table().count(), 2u);
}

/**
 * @brief Метод проверки защиты декодера от decompression bomb (лимит размера списка)
 *
 */
TEST(Http2Hpack, DecoderListSizeLimitTest){
	// Создаём кодер HPACK
	h2::hpack::encoder_t encoder;
	// Создаём декодер HPACK
	h2::hpack::decoder_t decoder;
	// Формируем список заголовков с большим суммарным размером
	std::vector <h2::hpack::field_t> fields;
	// Дописываем заголовок с длинным значением
	fields.emplace_back("x-large", std::string(1024, 'a'));
	// Буфер закодированного блока
	std::string block;
	// Кодируем блок заголовков
	encoder.encode(fields, block, true);
	// Список декодированных заголовков (представления в арену декодера)
	std::vector <h2::hpack::field_view_t> decoded;
	// Код ошибки протокола
	h2::error_t err = h2::error_t::NO_ERROR;
	/**
	 * Декодируем блок с лимитом меньше распакованного размера. Блок разбирается целиком -
	 * иначе динамическая таблица разъедется с кодером пира и соединение придётся рвать, -
	 * но заголовки наружу не отдаются
	 */
	ASSERT_EQ(decoder.decode(block, decoded, 100, err), h2::status_t::OK);
	// Проверяем что зафиксировано превышение лимита
	ASSERT_TRUE(decoder.overflowed());
	// Проверяем что зафиксирован код ошибки чрезмерного поведения
	ASSERT_EQ(err, h2::error_t::ENHANCE_YOUR_CALM);
	// Проверяем что заголовки наружу не отданы
	ASSERT_TRUE(decoded.empty());
	// Проверяем что заголовок всё же попал в динамическую таблицу (состояние HPACK синхронно)
	ASSERT_EQ(decoder.table().count(), 1u);
	// Очищаем буфер закодированного блока
	block.clear();
	// Кодируем тот же заголовок повторно - кодер сошлётся на запись динамической таблицы
	encoder.encode(fields, block, true);
	// Декодируем второй блок без ограничения размера списка
	ASSERT_EQ(decoder.decode(block, decoded, 0, err), h2::status_t::OK);
	// Проверяем что превышение больше не фиксируется
	ASSERT_FALSE(decoder.overflowed());
	// Проверяем что заголовок разрешён по индексу - таблица не рассинхронизировалась
	ASSERT_EQ(decoded.size(), 1u);
	// Проверяем название разрешённого заголовка
	ASSERT_EQ(decoded.front().name, "x-large");
	// Проверяем значение разрешённого заголовка
	ASSERT_EQ(decoded.front().value, std::string(1024, 'a'));
}

/**
 * @brief Метод проверки переживания заголовком вытеснения его записи внутри блока
 *
 * @details Декодер отдаёт наружу представления прямо в строки динамической таблицы,
 *          не копируя их. Заголовок, разрешённый по индексу, обязан пережить
 *          вытеснение своей записи заголовками того же блока: вытеснение отложено
 *          до начала следующего разбора
 *
 */
TEST(Http2Hpack, DecoderEvictedEntrySurvivesBlockTest){
	/**
	 * @brief Функция дописывания представления Literal with Incremental Indexing
	 *
	 * @param block буфер собираемого блока заголовков
	 * @param name  название заголовка
	 * @param value значение заголовка
	 *
	 */
	auto literal = [](std::string & block, const std::string & name, const std::string & value) noexcept -> void {
		// Дописываем представление с новым названием (RFC 7541 §6.2.1)
		block.push_back(static_cast <char> (0x40));
		// Дописываем длину названия заголовка без Huffman-кодирования
		h2::hpack::prefixed::encode(block, name.size(), 7, 0x00);
		// Дописываем название заголовка
		block.append(name);
		// Дописываем длину значения заголовка без Huffman-кодирования
		h2::hpack::prefixed::encode(block, value.size(), 7, 0x00);
		// Дописываем значение заголовка
		block.append(value);
	};
	/**
	 * Строки берутся длинными намеренно: короткие стандартная библиотека держит
	 * внутри самого объекта, и разрушение записи оставило бы их читаемыми - проверка
	 * прошла бы и без отложенного вытеснения. Длинные лежат в отдельной памяти,
	 * и обращение к вытесненной записи стало бы обращением к освобождённой
	 */
	const std::string first(40, 'a'), second(40, 'b'), third(40, 'c');
	/**
	 * Размер таблицы выбран так, чтобы вместить ровно две записи: размер записи
	 * равен сумме длин названия и значения плюс 32 (RFC 7541 §4.1), то есть 112
	 */
	h2::hpack::decoder_t decoder(240);
	// Буфер собираемого блока заголовков
	std::string block;
	// Дописываем заголовок, который попадёт в динамическую таблицу
	literal(block, first, first);
	// Дописываем ссылку на только что добавленную запись (Indexed Header Field, индекс 62)
	block.push_back(static_cast <char> (0xBE));
	// Дописываем второй заголовок в таблицу
	literal(block, second, second);
	// Дописываем третий заголовок - он вытеснит первый
	literal(block, third, third);
	// Список декодированных заголовков (представления в арену и в таблицу декодера)
	std::vector <h2::hpack::field_view_t> decoded;
	// Код ошибки протокола
	h2::error_t err = h2::error_t::NO_ERROR;
	// Декодируем собранный блок заголовков
	ASSERT_EQ(decoder.decode(block, decoded, 0, err), h2::status_t::OK);
	// Проверяем что отданы все четыре заголовка блока
	ASSERT_EQ(decoded.size(), 4u);
	// Проверяем что первый заголовок разобран верно
	ASSERT_EQ(decoded[0].name, first);
	// Проверяем значение первого заголовка
	ASSERT_EQ(decoded[0].value, first);
	/**
	 * Второй заголовок разрешён по индексу, а его запись вытеснена четвёртым:
	 * представление обязано остаться действительным до конца разбора
	 */
	ASSERT_EQ(decoded[1].name, first);
	// Проверяем значение заголовка, чья запись вытеснена внутри блока
	ASSERT_EQ(decoded[1].value, first);
	// Проверяем что третий заголовок разобран верно
	ASSERT_EQ(decoded[2].name, second);
	// Проверяем значение третьего заголовка
	ASSERT_EQ(decoded[2].value, second);
	// Проверяем что четвёртый заголовок разобран верно
	ASSERT_EQ(decoded[3].name, third);
	// Проверяем значение четвёртого заголовка
	ASSERT_EQ(decoded[3].value, third);
	// Проверяем что в таблице остались только две последние записи
	ASSERT_EQ(decoder.table().count(), 2u);
	// Очищаем буфер собираемого блока заголовков
	block.clear();
	/**
	 * Тот же случай, но вытеснение вызвано записью, не помещающейся в таблицу целиком:
	 * такая запись очищает таблицу вовсе (RFC 7541 §4.4)
	 */
	const std::string fourth(40, 'd');
	// Дописываем заголовок, который попадёт в динамическую таблицу
	literal(block, fourth, fourth);
	// Дописываем ссылку на только что добавленную запись
	block.push_back(static_cast <char> (0xBE));
	// Дописываем заголовок, не помещающийся в таблицу целиком
	literal(block, std::string(40, 'e'), std::string(200, 'e'));
	// Декодируем собранный блок заголовков
	ASSERT_EQ(decoder.decode(block, decoded, 0, err), h2::status_t::OK);
	// Проверяем что отданы все три заголовка блока
	ASSERT_EQ(decoded.size(), 3u);
	// Проверяем что заголовок, чья запись очищена вместе с таблицей, читается верно
	ASSERT_EQ(decoded[1].name, fourth);
	// Проверяем значение заголовка, чья запись очищена вместе с таблицей
	ASSERT_EQ(decoded[1].value, fourth);
	// Проверяем что негабаритная запись очистила таблицу целиком
	ASSERT_EQ(decoder.table().count(), 0u);
	// Проверяем что вытесненные записи действительно удерживаются до конца разбора
	ASSERT_GT(decoder.table().retained(), 0u);
	// Очищаем буфер собираемого блока заголовков
	block.clear();
	// Дописываем один заголовок, не вытесняющий ничего
	literal(block, std::string(10, 'f'), std::string(10, 'f'));
	// Декодируем следующий блок заголовков
	ASSERT_EQ(decoder.decode(block, decoded, 0, err), h2::status_t::OK);
	// Проверяем что удержание снято началом следующего разбора
	ASSERT_EQ(decoder.table().retained(), 0u);
}

/**
 * @brief Метод проверки ограниченности удержания вытесненных записей
 *
 * @details Удержание вытесненных записей идёт по вставкам, а лимит распакованного
 *          списка считается по выданным наружу заголовкам. Блок из одних вставок
 *          со ссылкой на длинное название порождает запись размером с таблицу
 *          на каждые три октета входа, и без снятия удержания при превышении лимита
 *          он обходил бы саму защиту от decompression bomb: восемнадцать килобайт
 *          блока удерживали бы восемнадцать мегабайт
 *
 */
TEST(Http2Hpack, DecoderRetainedEntriesBoundedTest){
	// Длина названия вставляемых записей
	static constexpr size_t LENGTH = 3800;
	// Буфер собираемого блока заголовков
	std::string block;
	// Дописываем вставку с литеральным названием: она заводит длинную запись
	block.push_back(static_cast <char> (0x40));
	// Дописываем длину названия заголовка
	h2::hpack::prefixed::encode(block, LENGTH, 7, 0x00);
	// Дописываем длинное название заголовка
	block.append(std::string(LENGTH, 'a'));
	// Дописываем длину значения заголовка
	h2::hpack::prefixed::encode(block, 1, 7, 0x00);
	// Дописываем значение заголовка
	block.push_back('x');
	/**
	 * Дальше идут вставки со ссылкой на название самой свежей записи: каждая копирует
	 * длинное название в новую запись и вытесняет предыдущую
	 */
	for(size_t i = 0; i < 5000; ++i){
		// Дописываем представление со ссылкой на название записи с индексом 62
		block.push_back(static_cast <char> (0x40 | 62));
		// Дописываем длину значения заголовка
		block.push_back(static_cast <char> (1));
		// Дописываем значение заголовка
		block.push_back('y');
	}
	// Создаём декодер HPACK с таблицей по умолчанию
	h2::hpack::decoder_t decoder(4096);
	// Список декодированных заголовков
	std::vector <h2::hpack::field_view_t> decoded;
	// Код ошибки протокола
	h2::error_t err = h2::error_t::NO_ERROR;
	// Декодируем блок с лимитом распакованного списка
	ASSERT_EQ(decoder.decode(block, decoded, 8192, err), h2::status_t::OK);
	// Проверяем что превышение лимита зафиксировано
	ASSERT_TRUE(decoder.overflowed());
	// Проверяем что заголовки наружу не отданы
	ASSERT_TRUE(decoded.empty());
	/**
	 * Главная проверка: блок, превысивший лимит, не оставляет за собой удерживаемых
	 * записей. Их у него было бы пять тысяч по четыре килобайта каждая
	 */
	ASSERT_EQ(decoder.table().retained(), 0u);
}

/**
 * ==================== Framing: разбор и сборка фреймов (RFC 9113 §4-6) ====================
 */

/**
 * @brief Метод проверки сборки и разбора фрейма SETTINGS
 *
 */
TEST(Http2Frame, SettingsRoundtripTest){
	// Формируем список параметров SETTINGS
	h2::frame::setting_entry_t items[2];
	// Устанавливаем параметр размера динамической таблицы HPACK
	items[0].id = h2::setting_t::HEADER_TABLE_SIZE;
	// Устанавливаем значение параметра
	items[0].value = 8192;
	// Устанавливаем параметр максимального размера фрейма
	items[1].id = h2::setting_t::MAX_FRAME_SIZE;
	// Устанавливаем значение параметра
	items[1].value = 32768;
	// Буфер собранного фрейма
	std::string out;
	// Собираем фрейм SETTINGS
	h2::frame::serialize::settings(out, items, 2, false);
	// Разобранный заголовок фрейма
	h2::frame::header_t header;
	// Разбираем заголовок фрейма
	ASSERT_TRUE(h2::frame::parser::header(reinterpret_cast <const uint8_t *> (out.data()), out.size(), header));
	// Проверяем тип фрейма
	ASSERT_EQ(header.type, h2::frame_t::SETTINGS);
	// Проверяем длину полезной нагрузки (2 параметра по 6 байт)
	ASSERT_EQ(header.length, 12u);
	// Проверяем идентификатор потока (SETTINGS - фрейм соединения)
	ASSERT_EQ(header.streamId, 0u);
	// Список разобранных параметров
	std::vector <h2::frame::setting_entry_t> parsed;
	// Код ошибки протокола
	h2::error_t err = h2::error_t::NO_ERROR;
	// Разбираем полезную нагрузку SETTINGS
	ASSERT_EQ(h2::frame::parser::settings(header, reinterpret_cast <const uint8_t *> (out.data()) + h2::proto::FRAME_HEADER_SIZE, parsed, err), h2::status_t::OK);
	// Проверяем количество разобранных параметров
	ASSERT_EQ(parsed.size(), 2u);
	// Проверяем идентификатор первого параметра
	ASSERT_EQ(parsed[0].id, h2::setting_t::HEADER_TABLE_SIZE);
	// Проверяем значение первого параметра
	ASSERT_EQ(parsed[0].value, 8192u);
	// Проверяем значение второго параметра
	ASSERT_EQ(parsed[1].value, 32768u);
}

/**
 * @brief Метод проверки сборки и разбора фрейма DATA (включая padding)
 *
 */
TEST(Http2Frame, DataRoundtripTest){
	// Буфер собранного фрейма
	std::string out;
	// Собираем фрейм DATA с флагом END_STREAM
	h2::frame::serialize::data(out, 1, "Hello, HTTP/2!", true);
	// Разобранный заголовок фрейма
	h2::frame::header_t header;
	// Разбираем заголовок фрейма
	ASSERT_TRUE(h2::frame::parser::header(reinterpret_cast <const uint8_t *> (out.data()), out.size(), header));
	// Проверяем тип фрейма
	ASSERT_EQ(header.type, h2::frame_t::DATA);
	// Проверяем идентификатор потока
	ASSERT_EQ(header.streamId, 1u);
	// Разобранная полезная нагрузка DATA
	h2::frame::data_t data;
	// Код ошибки протокола
	h2::error_t err = h2::error_t::NO_ERROR;
	// Разбираем полезную нагрузку DATA
	ASSERT_EQ(h2::frame::parser::data(header, reinterpret_cast <const uint8_t *> (out.data()) + h2::proto::FRAME_HEADER_SIZE, data, err), h2::status_t::OK);
	// Проверяем данные тела
	ASSERT_EQ(data.data, "Hello, HTTP/2!");
	// Проверяем флаг завершения потока
	ASSERT_TRUE(data.endStream);
	// Формируем заголовок padded-фрейма вручную (Pad Length = 2)
	h2::frame::header_t padded;
	// Устанавливаем длину полезной нагрузки (1 байт Pad Length + 2 байта данных + 2 байта padding)
	padded.length = 5;
	// Устанавливаем тип фрейма
	padded.type = h2::frame_t::DATA;
	// Устанавливаем флаг наличия padding
	padded.flags = h2::flag::PADDED;
	// Устанавливаем идентификатор потока
	padded.streamId = 1;
	// Формируем полезную нагрузку padded-фрейма
	const uint8_t payload[5] = {0x02, 'h', 'i', 0x00, 0x00};
	// Разбираем полезную нагрузку padded-фрейма
	ASSERT_EQ(h2::frame::parser::data(padded, payload, data, err), h2::status_t::OK);
	// Проверяем что padding снят и данные извлечены корректно
	ASSERT_EQ(data.data, "hi");
	// Формируем некорректный padding (Pad Length >= длины нагрузки)
	const uint8_t broken[2] = {0x05, 'x'};
	// Корректируем длину полезной нагрузки
	padded.length = 2;
	// Разбираем некорректную полезную нагрузку - ожидаем ошибку
	ASSERT_EQ(h2::frame::parser::data(padded, broken, data, err), h2::status_t::ERROR);
	// Проверяем код ошибки протокола
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
}

/**
 * @brief Метод проверки нарезки большого блока заголовков на HEADERS + CONTINUATION
 *
 */
TEST(Http2Frame, HeaderBlockSplitTest){
	// Формируем большой блок заголовков (40000 байт при лимите фрейма 16384)
	const std::string block(40000, 'h');
	// Буфер собранных фреймов
	std::string out;
	// Собираем блок заголовков с нарезкой на HEADERS + CONTINUATION
	h2::frame::serialize::headerBlock(out, 1, block, true, h2::proto::DEFAULT_MAX_FRAME_SIZE);
	// Буфер собранного обратно блока заголовков
	std::string reassembled;
	// Позиция разбора в буфере фреймов
	size_t pos = 0;
	// Счётчик разобранных фреймов
	size_t frames = 0;
	// Код ошибки протокола
	h2::error_t err = h2::error_t::NO_ERROR;
	/**
	 * Выполняем разбор всех собранных фреймов
	 */
	while(pos < out.size()){
		// Разобранный заголовок фрейма
		h2::frame::header_t header;
		// Разбираем заголовок очередного фрейма
		ASSERT_TRUE(h2::frame::parser::header(reinterpret_cast <const uint8_t *> (out.data()) + pos, out.size() - pos, header));
		// Смещаемся на полезную нагрузку фрейма
		pos += h2::proto::FRAME_HEADER_SIZE;
		// Проверяем что размер полезной нагрузки не превышает лимит фрейма
		ASSERT_LE(header.length, h2::proto::DEFAULT_MAX_FRAME_SIZE);
		// Если разобран первый фрейм
		if(frames == 0){
			// Проверяем что первый фрейм имеет тип HEADERS
			ASSERT_EQ(header.type, h2::frame_t::HEADERS);
			// Разобранная полезная нагрузка HEADERS
			h2::frame::headers_t headers;
			// Разбираем полезную нагрузку HEADERS
			ASSERT_EQ(h2::frame::parser::headers(header, reinterpret_cast <const uint8_t *> (out.data()) + pos, headers, err), h2::status_t::OK);
			// Проверяем что END_STREAM установлен на первом фрейме
			ASSERT_TRUE(headers.endStream);
			// Проверяем что блок продолжается в CONTINUATION
			ASSERT_FALSE(headers.endHeaders);
			// Собираем фрагмент блока заголовков
			reassembled.append(headers.block);
		// Если разобран последующий фрейм
		} else {
			// Проверяем что последующие фреймы имеют тип CONTINUATION
			ASSERT_EQ(header.type, h2::frame_t::CONTINUATION);
			// Фрагмент блока заголовков
			std::string_view fragment;
			// Флаг завершения блока заголовков
			bool endHeaders = false;
			// Разбираем полезную нагрузку CONTINUATION
			ASSERT_EQ(h2::frame::parser::continuation(header, reinterpret_cast <const uint8_t *> (out.data()) + pos, fragment, endHeaders, err), h2::status_t::OK);
			// Собираем фрагмент блока заголовков
			reassembled.append(fragment);
			// Если это последний фрейм буфера - на нём обязан стоять END_HEADERS
			if((pos + header.length) >= out.size())
				// Проверяем флаг завершения блока заголовков
				ASSERT_TRUE(endHeaders);
		}
		// Смещаемся на следующий фрейм
		pos += header.length;
		// Считаем разобранные фреймы
		frames++;
	}
	// Проверяем что блок нарезан на три фрейма (16384 + 16384 + 7232)
	ASSERT_EQ(frames, 3u);
	// Проверяем что блок собран обратно без искажений
	ASSERT_EQ(reassembled, block);
}

/**
 * @brief Метод проверки сборки и разбора управляющих фреймов (PING/GOAWAY/WINDOW_UPDATE/RST_STREAM)
 *
 */
TEST(Http2Frame, ControlFramesRoundtripTest){
	// Код ошибки протокола
	h2::error_t err = h2::error_t::NO_ERROR;
	// Разобранный заголовок фрейма
	h2::frame::header_t header;
	{
		// Формируем opaque-данные PING
		const uint8_t opaque[8] = {1, 2, 3, 4, 5, 6, 7, 8};
		// Буфер собранного фрейма
		std::string out;
		// Собираем фрейм PING
		h2::frame::serialize::ping(out, opaque, false);
		// Разбираем заголовок фрейма
		ASSERT_TRUE(h2::frame::parser::header(reinterpret_cast <const uint8_t *> (out.data()), out.size(), header));
		// Проверяем тип фрейма
		ASSERT_EQ(header.type, h2::frame_t::PING);
		// Извлечённые opaque-данные
		uint8_t parsed[8] = {0};
		// Разбираем полезную нагрузку PING
		ASSERT_EQ(h2::frame::parser::ping(header, reinterpret_cast <const uint8_t *> (out.data()) + h2::proto::FRAME_HEADER_SIZE, parsed, err), h2::status_t::OK);
		// Проверяем что opaque-данные извлечены без искажений
		ASSERT_EQ(::memcmp(parsed, opaque, 8), 0);
	}
	{
		// Буфер собранного фрейма
		std::string out;
		// Собираем фрейм GOAWAY с отладочными данными
		h2::frame::serialize::goaway(out, 5, h2::error_t::ENHANCE_YOUR_CALM, "too fast");
		// Разбираем заголовок фрейма
		ASSERT_TRUE(h2::frame::parser::header(reinterpret_cast <const uint8_t *> (out.data()), out.size(), header));
		// Разобранная полезная нагрузка GOAWAY
		h2::frame::goaway_t goaway;
		// Разбираем полезную нагрузку GOAWAY
		ASSERT_EQ(h2::frame::parser::goaway(header, reinterpret_cast <const uint8_t *> (out.data()) + h2::proto::FRAME_HEADER_SIZE, goaway, err), h2::status_t::OK);
		// Проверяем наибольший идентификатор обработанного потока
		ASSERT_EQ(goaway.lastStreamId, 5u);
		// Проверяем код ошибки завершения соединения
		ASSERT_EQ(goaway.code, h2::error_t::ENHANCE_YOUR_CALM);
		// Проверяем отладочные данные
		ASSERT_EQ(goaway.debugData, "too fast");
	}
	{
		// Буфер собранного фрейма
		std::string out;
		// Собираем фрейм WINDOW_UPDATE
		h2::frame::serialize::windowUpdate(out, 3, 65535);
		// Разбираем заголовок фрейма
		ASSERT_TRUE(h2::frame::parser::header(reinterpret_cast <const uint8_t *> (out.data()), out.size(), header));
		// Извлечённый инкремент окна
		uint32_t increment = 0;
		// Разбираем полезную нагрузку WINDOW_UPDATE
		ASSERT_EQ(h2::frame::parser::windowUpdate(header, reinterpret_cast <const uint8_t *> (out.data()) + h2::proto::FRAME_HEADER_SIZE, increment, err), h2::status_t::OK);
		// Проверяем инкремент окна
		ASSERT_EQ(increment, 65535u);
	}
	{
		// Буфер собранного фрейма
		std::string out;
		// Собираем фрейм RST_STREAM
		h2::frame::serialize::rstStream(out, 7, h2::error_t::CANCEL);
		// Разбираем заголовок фрейма
		ASSERT_TRUE(h2::frame::parser::header(reinterpret_cast <const uint8_t *> (out.data()), out.size(), header));
		// Извлечённый код ошибки сброса потока
		h2::error_t code = h2::error_t::NO_ERROR;
		// Разбираем полезную нагрузку RST_STREAM
		ASSERT_EQ(h2::frame::parser::rstStream(header, reinterpret_cast <const uint8_t *> (out.data()) + h2::proto::FRAME_HEADER_SIZE, code, err), h2::status_t::OK);
		// Проверяем код ошибки сброса потока
		ASSERT_EQ(code, h2::error_t::CANCEL);
	}
}

/**
 * ==================== Session: полный жизненный цикл соединения ====================
 */

/**
 * @brief Метод проверки рукопожатия соединения (preface + обмен SETTINGS)
 *
 */
TEST_F(ParserHttp2Fixture, HandshakeTest){
	// Создаём объект парсера сервера (разбирает запросы клиента)
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента (разбирает ответы сервера)
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Настраиваем нестандартные параметры SETTINGS клиента
	parser_http2_t::settings_t settings;
	// Устанавливаем нестандартный размер динамической таблицы HPACK
	settings.headerTableSize = 8192;
	// Устанавливаем нестандартный лимит одновременных потоков
	settings.maxConcurrentStreams = 42;
	// Применяем параметры SETTINGS клиента
	client->settings(settings);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Проверяем что сервер применил SETTINGS клиента
	ASSERT_EQ(serverEvents.settingsApplied, 1u);
	// Проверяем что клиент применил SETTINGS сервера
	ASSERT_EQ(clientEvents.settingsApplied, 1u);
	// Проверяем что сервер видит параметры SETTINGS клиента
	ASSERT_EQ(server->remoteSettings().headerTableSize, 8192u);
	// Проверяем что сервер видит лимит одновременных потоков клиента
	ASSERT_EQ(server->remoteSettings().maxConcurrentStreams, 42u);
	// Проверяем что соединение сервера живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем что соединение клиента живо
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
	// Проверяем что ошибок уровня соединения нет
	ASSERT_EQ(server->error(), parser_http2_t::error_t::NO_ERROR);
	// Проверяем что соединение не помечено на завершение
	ASSERT_FALSE(server->isClosed());
}

/**
 * @brief Метод проверки полного обмена запросом и ответом с телами
 *
 */
TEST_F(ParserHttp2Fixture, SimpleExchangeTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Проверяем что клиент получил нечётный идентификатор потока
	ASSERT_EQ(sid, 1u);
	// Формируем заголовки POST-запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "POST");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/api/upload");
	// Дописываем псевдо-заголовок авторитета запроса
	fields.emplace_back(":authority", "anyks.com");
	// Дописываем обычный заголовок
	fields.emplace_back("content-type", "application/json");
	// Отправляем заголовки запроса (тело последует отдельно)
	client->sendHeaders(sid, fields, false);
	// Отправляем тело запроса с завершением потока
	client->sendData(sid, "{\"id\":7}", 8, true);
	// Проверяем что сервер увидел открытие потока
	ASSERT_EQ(serverEvents.begins.size(), 1u);
	// Проверяем идентификатор открытого потока
	ASSERT_EQ(serverEvents.begins.front(), sid);
	// Проверяем что сервер получил все заголовки запроса
	ASSERT_EQ(serverEvents.headers.size(), 5u);
	// Проверяем что провайдер заголовков собран
	ASSERT_EQ(serverEvents.providers.size(), 1u);
	// Проверяем метод запроса из провайдера
	ASSERT_EQ(serverEvents.method, method_t::POST);
	// Проверяем параметры URI-запроса из провайдера
	ASSERT_EQ(serverEvents.uri, "/api/upload");
	// Проверяем что сервер получил тело запроса
	ASSERT_EQ(serverEvents.bodies[sid], "{\"id\":7}");
	// Формируем заголовки ответа сервера
	std::vector <h2::hpack::field_t> response;
	// Дописываем псевдо-заголовок статуса ответа
	response.emplace_back(":status", "200");
	// Дописываем обычный заголовок
	response.emplace_back("content-type", "application/json");
	// Отправляем заголовки ответа (тело последует отдельно)
	server->sendHeaders(sid, response, false);
	// Отправляем тело ответа с завершением потока
	server->sendData(sid, "{\"ok\":true}", 11, true);
	// Проверяем что клиент получил статус-код ответа
	ASSERT_EQ(clientEvents.code, 200u);
	// Проверяем что клиент получил тело ответа
	ASSERT_EQ(clientEvents.bodies[sid], "{\"ok\":true}");
	// Проверяем что поток клиента закрыт штатно
	ASSERT_EQ(clientEvents.closes.size(), 1u);
	// Проверяем код закрытия потока клиента
	ASSERT_EQ(clientEvents.closes.front().second, parser_http2_t::error_t::NO_ERROR);
	// Проверяем что поток сервера закрыт штатно
	ASSERT_EQ(serverEvents.closes.size(), 1u);
	// Проверяем что соединения живы (готовы к следующим потокам)
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем статус клиента
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки отправки PING и уведомлений о входящем PING/подтверждении
 *
 */
TEST_F(ParserHttp2Fixture, PingExchangeTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Устанавливаем соединение парсеров: преамбула и обмен SETTINGS
	this->handshake(* client, * server);
	// Формируем непрозрачные данные исходящего PING клиента
	const uint8_t opaque[8] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
	// Отправляем PING от клиента серверу
	client->sendPing(opaque);
	// Проверяем что сервер получил запрос проверки живости
	ASSERT_EQ(serverEvents.pings.size(), 1u);
	// Проверяем признак запроса (не подтверждение)
	ASSERT_FALSE(serverEvents.pings.front().second);
	// Проверяем что непрозрачные данные доставлены без изменений
	ASSERT_EQ(serverEvents.pings.front().first, std::string(reinterpret_cast <const char *> (opaque), sizeof(opaque)));
	// Проверяем что клиент получил подтверждение своего PING
	ASSERT_EQ(clientEvents.pings.size(), 1u);
	// Проверяем признак подтверждения
	ASSERT_TRUE(clientEvents.pings.front().second);
	// Проверяем что непрозрачные данные подтверждения совпадают
	ASSERT_EQ(clientEvents.pings.front().first, std::string(reinterpret_cast <const char *> (opaque), sizeof(opaque)));
	// Проверяем отсутствие ошибок уровня соединения у обеих сторон
	ASSERT_FALSE(clientEvents.errorFired);
	ASSERT_FALSE(serverEvents.errorFired);
}

/**
 * @brief Метод проверки отправки заголовков из контейнера headers_t (zero-copy)
 *
 */
TEST_F(ParserHttp2Fixture, ContainerHeadersTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем контейнер заголовков запроса с провайдером
	headers_t request(std::make_unique <request_t> (version_t::HTTP2, method_t::GET, std::string("/index.html")));
	// Дописываем заголовок Host (конвертируется в псевдо-заголовок [:authority])
	request.emplace("Host", "anyks.com");
	// Дописываем заголовок в смешанном регистре (приводится к нижнему)
	request.emplace("User-Agent", "awh");
	// Дописываем запрещённый в HTTP/2 connection-specific заголовок (выбрасывается)
	request.emplace("Connection", "keep-alive");
	// Дописываем заголовок TE с недопустимым значением (выбрасывается)
	request.emplace("TE", "gzip");
	// Отправляем заголовки запроса из контейнера с завершением потока
	client->sendHeaders(sid, request, true);
	// Проверяем что сервер получил ровно пять заголовков (Host конвертирован, запрещённые выброшены)
	ASSERT_EQ(serverEvents.headers.size(), 5u);
	// Проверяем псевдо-заголовок метода запроса
	ASSERT_EQ(std::get <1> (serverEvents.headers[0]), ":method");
	// Проверяем значение псевдо-заголовка метода
	ASSERT_EQ(std::get <2> (serverEvents.headers[0]), "GET");
	// Проверяем псевдо-заголовок схемы запроса
	ASSERT_EQ(std::get <1> (serverEvents.headers[1]), ":scheme");
	// Проверяем значение схемы по умолчанию
	ASSERT_EQ(std::get <2> (serverEvents.headers[1]), "https");
	// Проверяем псевдо-заголовок авторитета запроса (конвертирован из Host)
	ASSERT_EQ(std::get <1> (serverEvents.headers[2]), ":authority");
	// Проверяем значение авторитета запроса
	ASSERT_EQ(std::get <2> (serverEvents.headers[2]), "anyks.com");
	// Проверяем псевдо-заголовок пути запроса
	ASSERT_EQ(std::get <1> (serverEvents.headers[3]), ":path");
	// Проверяем значение пути запроса
	ASSERT_EQ(std::get <2> (serverEvents.headers[3]), "/index.html");
	// Проверяем что название обычного заголовка приведено к нижнему регистру
	ASSERT_EQ(std::get <1> (serverEvents.headers[4]), "user-agent");
	// Проверяем метод запроса из провайдера
	ASSERT_EQ(serverEvents.method, method_t::GET);
	// Проверяем параметры URI-запроса из провайдера
	ASSERT_EQ(serverEvents.uri, "/index.html");
	// Формируем контейнер заголовков ответа с провайдером
	headers_t response(std::make_unique <response_t> (version_t::HTTP2, static_cast <uint16_t> (404)));
	// Дописываем обычный заголовок ответа
	response.emplace("Content-Type", "text/html");
	// Отправляем заголовки ответа из контейнера с завершением потока
	server->sendHeaders(sid, response, true);
	// Проверяем что клиент получил статус-код ответа
	ASSERT_EQ(clientEvents.code, 404u);
	// Проверяем что клиент получил оба заголовка ответа
	ASSERT_EQ(clientEvents.headers.size(), 2u);
	// Проверяем псевдо-заголовок статуса ответа
	ASSERT_EQ(std::get <1> (clientEvents.headers[0]), ":status");
	// Проверяем значение статуса ответа
	ASSERT_EQ(std::get <2> (clientEvents.headers[0]), "404");
}

/**
 * @brief Метод проверки запроса методом CONNECT (RFC 9113 §8.5)
 *
 */
TEST_F(ParserHttp2Fixture, ConnectRequestTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем контейнер заголовков CONNECT-запроса
	headers_t request(std::make_unique <request_t> (version_t::HTTP2, method_t::CONNECT));
	// Дописываем заголовок Host (конвертируется в псевдо-заголовок [:authority])
	request.emplace("Host", "anyks.com:443");
	// Отправляем заголовки CONNECT-запроса (туннель остаётся открытым)
	client->sendHeaders(sid, request, false);
	// Проверяем что сервер получил ровно два заголовка ([:scheme]/[:path] запрещены для CONNECT)
	ASSERT_EQ(serverEvents.headers.size(), 2u);
	// Проверяем псевдо-заголовок метода запроса
	ASSERT_EQ(std::get <2> (serverEvents.headers[0]), "CONNECT");
	// Проверяем псевдо-заголовок авторитета запроса
	ASSERT_EQ(std::get <1> (serverEvents.headers[1]), ":authority");
	// Проверяем значение авторитета запроса
	ASSERT_EQ(std::get <2> (serverEvents.headers[1]), "anyks.com:443");
	// Проверяем метод запроса из провайдера
	ASSERT_EQ(serverEvents.method, method_t::CONNECT);
	// Проверяем что соединение сервера живо (CONNECT прошёл валидацию)
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки данных туннеля после END_STREAM запроса CONNECT
 *
 * @details Завершение запроса закрывает только локальную половину потока;
 *          данные туннеля остаются допустимы в обоих направлениях (RFC 9113 §8.5)
 *
 */
TEST_F(ParserHttp2Fixture, ConnectTunnelAfterEndStream){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Устанавливаем соединение HTTP/2
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем контейнер заголовков CONNECT-запроса
	headers_t request(std::make_unique <request_t> (version_t::HTTP2, method_t::CONNECT));
	// Дописываем заголовок Host
	request.emplace("Host", "anyks.com:443");
	// Завершаем запрос вместе с заголовками
	client->sendHeaders(sid, request, true);
	// Проверяем распознавание завершённого CONNECT-запроса
	ASSERT_EQ(serverEvents.method, method_t::CONNECT);
	// Отправляем данные туннеля после END_STREAM
	ASSERT_EQ(client->sendData(sid, "hello", 5, false), 5u);
	// Отправляем ответ на установление туннеля
	headers_t response(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Завершаем секцию ответа, не закрывая туннель
	server->sendHeaders(sid, response, true);
	// Отправляем данные туннеля в обратном направлении
	ASSERT_EQ(server->sendData(sid, "world", 5, false), 5u);
	// Проверяем приём данных туннеля сервером
	ASSERT_EQ(serverEvents.bodies[sid], "hello") << "closes=" << serverEvents.closes.size();
	// Проверяем приём данных туннеля клиентом
	ASSERT_EQ(clientEvents.bodies[sid], "world");
	// Проверяем отсутствие ошибок уровня соединения
	ASSERT_FALSE(serverEvents.errorFired);
	// Проверяем отсутствие ошибок уровня соединения
	ASSERT_FALSE(clientEvents.errorFired);
}

/**
 * @brief Метод проверки отправки трейлеров (контейнер без провайдера)
 *
 */
TEST_F(ParserHttp2Fixture, TrailersTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем контейнер заголовков запроса с провайдером
	headers_t request(std::make_unique <request_t> (version_t::HTTP2, method_t::POST, std::string("/upload")));
	// Дописываем заголовок Host
	request.emplace("Host", "anyks.com");
	// Отправляем заголовки запроса (тело и трейлеры последуют)
	client->sendHeaders(sid, request, false);
	// Отправляем тело запроса (поток остаётся открытым для трейлеров)
	client->sendData(sid, "hello", 5, false);
	// Формируем контейнер трейлеров (без провайдера - псевдо-заголовки не формируются)
	headers_t trailers;
	// Дописываем трейлер контрольной суммы
	trailers.emplace("X-Checksum", "5d41402a");
	// Отправляем трейлеры с завершением потока
	client->sendHeaders(sid, trailers, true);
	// Проверяем что сервер получил тело запроса
	ASSERT_EQ(serverEvents.bodies[sid], "hello");
	// Ищем полученный сервером трейлер
	bool trailerFound = false;
	/**
	 * Выполняем перебор всех собранных заголовков сервера
	 */
	for(const auto & header : serverEvents.headers){
		// Если найден трейлер контрольной суммы
		if(std::get <3> (header) == parser_t::part_t::TRAILER){
			// Помечаем что трейлер найден
			trailerFound = true;
			// Проверяем название трейлера (приведено к нижнему регистру)
			ASSERT_EQ(std::get <1> (header), "x-checksum");
			// Проверяем значение трейлера
			ASSERT_EQ(std::get <2> (header), "5d41402a");
		}
	}
	// Проверяем что трейлер получен
	ASSERT_TRUE(trailerFound);
	// Проверяем что провайдер трейлеров передан как nullptr
	ASSERT_EQ(serverEvents.providers.size(), 2u);
	// Проверяем флаг трейлеров второго события провайдера
	ASSERT_TRUE(std::get <1> (serverEvents.providers[1]));
	// Формируем заголовки ответа сервера (для полного закрытия потока)
	std::vector <h2::hpack::field_t> response;
	// Дописываем псевдо-заголовок статуса ответа
	response.emplace_back(":status", "200");
	// Отправляем заголовки ответа с завершением потока
	server->sendHeaders(sid, response, true);
	// Проверяем что поток сервера закрыт штатно (обе половины завершены)
	ASSERT_EQ(serverEvents.closes.size(), 1u);
	// Проверяем код закрытия потока сервера
	ASSERT_EQ(serverEvents.closes.front().second, parser_http2_t::error_t::NO_ERROR);
}

/**
 * @brief Метод проверки последовательности фазовых событий приёма сообщений потоков
 *
 */
TEST_F(ParserHttp2Fixture, PhaseSequenceTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	/**
	 * Сценарий 1: запрос без тела (END_STREAM с заголовками)
	 */
	const uint32_t sid1 = client->nextStreamId();
	// Формируем контейнер заголовков запроса без тела
	headers_t getRequest(std::make_unique <request_t> (version_t::HTTP2, method_t::GET, std::string("/")));
	// Дописываем заголовок Host
	getRequest.emplace("Host", "anyks.com");
	// Отправляем заголовки запроса с завершением потока
	client->sendHeaders(sid1, getRequest, true);
	/**
	 * Сценарий 2: запрос с телом и трейлерами
	 */
	const uint32_t sid2 = client->nextStreamId();
	// Формируем контейнер заголовков запроса с телом
	headers_t postRequest(std::make_unique <request_t> (version_t::HTTP2, method_t::POST, std::string("/upload")));
	// Дописываем заголовок Host
	postRequest.emplace("Host", "anyks.com");
	// Отправляем заголовки запроса (тело и трейлеры последуют)
	client->sendHeaders(sid2, postRequest, false);
	// Отправляем тело запроса (поток остаётся открытым для трейлеров)
	client->sendData(sid2, "hello", 5, false);
	// Формируем контейнер трейлеров (без провайдера - псевдо-заголовки не формируются)
	headers_t trailers;
	// Дописываем трейлер контрольной суммы
	trailers.emplace("X-Checksum", "5d41402a");
	// Отправляем трейлеры с завершением потока
	client->sendHeaders(sid2, trailers, true);
	// Собранные фазовые события по каждому из потоков
	std::vector <std::pair <parser_t::phase_t, parser_t::part_t>> phases1, phases2;
	/**
	 * Выполняем разбор собранных фазовых событий сервера по потокам
	 */
	for(const auto & phase : serverEvents.phases){
		// Если событие принадлежит потоку запроса без тела
		if(std::get <0> (phase) == sid1)
			// Собираем фазовое событие потока запроса без тела
			phases1.emplace_back(std::get <1> (phase), std::get <2> (phase));
		// Если событие принадлежит потоку запроса с телом и трейлерами
		else if(std::get <0> (phase) == sid2)
			// Собираем фазовое событие потока запроса с телом и трейлерами
			phases2.emplace_back(std::get <1> (phase), std::get <2> (phase));
	}
	// Ожидаемая последовательность фаз для запроса без тела
	const std::vector <std::pair <parser_t::phase_t, parser_t::part_t>> expected1 = {
		{parser_t::phase_t::BEGIN, parser_t::part_t::NONE},
		{parser_t::phase_t::END, parser_t::part_t::HEADERS},
		{parser_t::phase_t::END, parser_t::part_t::NONE}
	};
	// Ожидаемая последовательность фаз для запроса с телом и трейлерами
	const std::vector <std::pair <parser_t::phase_t, parser_t::part_t>> expected2 = {
		{parser_t::phase_t::BEGIN, parser_t::part_t::NONE},
		{parser_t::phase_t::END, parser_t::part_t::HEADERS},
		{parser_t::phase_t::BEGIN, parser_t::part_t::BODY},
		{parser_t::phase_t::END, parser_t::part_t::BODY},
		{parser_t::phase_t::BEGIN, parser_t::part_t::TRAILER},
		{parser_t::phase_t::END, parser_t::part_t::TRAILER},
		{parser_t::phase_t::END, parser_t::part_t::NONE}
	};
	// Проверяем последовательность фаз для запроса без тела
	ASSERT_EQ(phases1, expected1);
	// Проверяем последовательность фаз для запроса с телом и трейлерами
	ASSERT_EQ(phases2, expected2);
	/**
	 * Сценарий 3: тело завершается фреймом DATA с END_STREAM (без трейлеров)
	 */
	const uint32_t sid3 = client->nextStreamId();
	// Формируем контейнер заголовков запроса с телом без трейлеров
	headers_t putRequest(std::make_unique <request_t> (version_t::HTTP2, method_t::PUT, std::string("/data")));
	// Дописываем заголовок Host
	putRequest.emplace("Host", "anyks.com");
	// Отправляем заголовки запроса (тело последует)
	client->sendHeaders(sid3, putRequest, false);
	// Отправляем тело запроса с завершением потока
	client->sendData(sid3, "world", 5, true);
	// Собранные фазовые события потока с телом без трейлеров
	std::vector <std::pair <parser_t::phase_t, parser_t::part_t>> phases3;
	/**
	 * Выполняем разбор собранных фазовых событий сервера по потокам
	 */
	for(const auto & phase : serverEvents.phases){
		// Если событие принадлежит потоку с телом без трейлеров
		if(std::get <0> (phase) == sid3)
			// Собираем фазовое событие потока с телом без трейлеров
			phases3.emplace_back(std::get <1> (phase), std::get <2> (phase));
	}
	// Ожидаемая последовательность фаз для тела, завершённого фреймом DATA
	const std::vector <std::pair <parser_t::phase_t, parser_t::part_t>> expected3 = {
		{parser_t::phase_t::BEGIN, parser_t::part_t::NONE},
		{parser_t::phase_t::END, parser_t::part_t::HEADERS},
		{parser_t::phase_t::BEGIN, parser_t::part_t::BODY},
		{parser_t::phase_t::END, parser_t::part_t::BODY},
		{parser_t::phase_t::END, parser_t::part_t::NONE}
	};
	// Проверяем последовательность фаз для тела, завершённого фреймом DATA
	ASSERT_EQ(phases3, expected3);
}

/**
 * @brief Метод проверки flow control при отправке тела больше окна и буфера отправки
 *
 */
TEST_F(ParserHttp2Fixture, LargeBodyFlowControlTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Формируем тело больше окна flow control (65535) и буфера отправки (256 КиБ)
	std::string body(300000, '\0');
	/**
	 * Выполняем заполнение тела псевдослучайным паттерном
	 */
	for(size_t i = 0; i < body.size(); ++i)
		// Заполняем очередной байт тела
		body[i] = static_cast <char> ((i * 31 + 7) & 0xFF);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "POST");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/big");
	// Отправляем заголовки запроса
	client->sendHeaders(sid, fields, false);
	// Смещение отправки тела
	size_t offset = 0;
	// Ограничитель количества попыток отправки (защита теста от зависания)
	size_t attempts = 0;
	/**
	 * Отправляем тело порциями: sendData принимает столько, сколько влезает в буфер
	 * до high-water, а прокачка отправки и WINDOW_UPDATE выполняются автоматически
	 */
	while((offset < body.size()) && (attempts++ < 100))
		// Отправляем очередную порцию тела с завершением потока на последнем фрагменте
		offset += client->sendData(sid, body.data() + offset, body.size() - offset, true);
	// Проверяем что всё тело принято парсером
	ASSERT_EQ(offset, body.size());
	// Проверяем что сервер получил всё тело без искажений
	ASSERT_EQ(serverEvents.bodies[sid], body);
	// Проверяем что сигнал готовности потока принимать данные подавался
	ASSERT_FALSE(clientEvents.writables.empty());
	// Формируем заголовки ответа сервера (для полного закрытия потока)
	std::vector <h2::hpack::field_t> response;
	// Дописываем псевдо-заголовок статуса ответа
	response.emplace_back(":status", "200");
	// Отправляем заголовки ответа с завершением потока
	server->sendHeaders(sid, response, true);
	// Проверяем что поток сервера закрыт штатно (обе половины завершены)
	ASSERT_EQ(serverEvents.closes.size(), 1u);
	// Проверяем код закрытия потока сервера
	ASSERT_EQ(serverEvents.closes.front().second, parser_http2_t::error_t::NO_ERROR);
}

/**
 * @brief Метод проверки уведомления о превышении лимита тела до сброса потока
 *
 */
TEST_F(ParserHttp2Fixture, BodyLimitCallbackTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Ограничиваем суммарный размер тела потока
	parser_http2_t::limits_t limits = server->limits();
	// Устанавливаем заведомо малый лимит тела
	limits.maxBodySize = 1000;
	// Применяем лимиты безопасности сервера
	server->limits(limits);
	// Признак и параметры уведомления о превышении лимита
	uint32_t limitFired = 0;
	// Идентификатор потока, принятый объём и разрешённый лимит
	uint64_t limId = 0, limReceived = 0, limLimit = 0;
	// Подписываем проверку на событие превышения лимита тела
	server->on(parser_http2_t::limit_callback_t([&limitFired, &limId, &limReceived, &limLimit](const uint64_t id, const uint64_t received, const uint64_t limit) noexcept {
		// Отмечаем факт уведомления
		++limitFired;
		// Запоминаем идентификатор потока
		limId = id;
		// Запоминаем принятый объём тела
		limReceived = received;
		// Запоминаем разрешённый лимит
		limLimit = limit;
	}));
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Проводим рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "POST");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/over");
	// Отправляем заголовки запроса
	client->sendHeaders(sid, fields, false);
	// Формируем тело больше лимита
	const std::string body(5000, 'x');
	// Смещение отправки тела
	size_t offset = 0;
	// Ограничитель количества попыток отправки
	size_t attempts = 0;
	/**
	 * Отправляем тело, пока клиент принимает данные
	 */
	while((offset < body.size()) && (attempts++ < 100)){
		// Отправляем очередную порцию тела
		const size_t sent = client->sendData(sid, body.data() + offset, body.size() - offset, true);
		// Если данные не приняты, прекращаем отправку
		if(sent == 0) break;
		// Смещаем позицию отправки
		offset += sent;
	}
	// Уведомление обязано прийти до сброса потока
	ASSERT_EQ(limitFired, 1u);
	// Идентификатор обязан совпадать с потоком запроса
	ASSERT_EQ(limId, sid);
	// Лимит обязан совпадать с установленным
	ASSERT_EQ(limLimit, 1000u);
	// Принятый объём обязан превышать лимит
	ASSERT_GT(limReceived, limLimit);
	// Соединение обязано остаться живым
	ASSERT_NE(server->status(), parser_t::status_t::ERROR);
}

/**
 * @brief Метод проверки pull-источника данных тела потока
 *
 */
TEST_F(ParserHttp2Fixture, DataSourceTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/download");
	// Отправляем заголовки запроса с завершением потока
	client->sendHeaders(sid, fields, true);
	// Формируем тело ответа сервера
	std::string payload(100000, '\0');
	/**
	 * Выполняем заполнение тела псевдослучайным паттерном
	 */
	for(size_t i = 0; i < payload.size(); ++i)
		// Заполняем очередной байт тела
		payload[i] = static_cast <char> ((i * 17 + 3) & 0xFF);
	// Формируем заголовки ответа сервера
	std::vector <h2::hpack::field_t> response;
	// Дописываем псевдо-заголовок статуса ответа
	response.emplace_back(":status", "200");
	// Отправляем заголовки ответа (тело выдаст pull-источник)
	server->sendHeaders(sid, response, false);
	// Счётчик выданных источником байт
	auto offset = std::make_shared <size_t> (0);
	// Назначаем pull-источник данных тела потока
	server->dataSource(sid, [offset, &payload](const uint32_t id, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
		// Не используемый параметр
		(void) id;
		// Вычисляем размер очередной порции (не более 7000 байт за раз)
		const size_t chunk = std::min({cap, payload.size() - (* offset), static_cast <size_t> (7000)});
		// Копируем порцию тела в буфер парсера
		::memcpy(buffer, payload.data() + (* offset), chunk);
		// Смещаем счётчик выданных байт
		(* offset) += chunk;
		// Помечаем достижение конца тела
		eof = ((* offset) >= payload.size());
		// Выводим число записанных байт
		return static_cast <int64_t> (chunk);
	});
	// Проверяем что источник выдал всё тело
	ASSERT_EQ(* offset, payload.size());
	// Проверяем что клиент получил всё тело без искажений
	ASSERT_EQ(clientEvents.bodies[sid], payload);
	// Проверяем что поток клиента закрыт штатно
	ASSERT_EQ(clientEvents.closes.size(), 1u);
	// Проверяем код закрытия потока клиента
	ASSERT_EQ(clientEvents.closes.front().second, parser_http2_t::error_t::NO_ERROR);
}

/**
 * @brief Метод проверки сброса потока прямо из pull-источника данных тела
 *
 * @details Источник вызывается для живого объекта потока, поэтому его закрытие
 *          изнутри обязано прекращать дозагрузку, а не продолжать работу
 *          с уничтоженным буфером отправки
 *
 */
TEST_F(ParserHttp2Fixture, DataSourceClosesStreamTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/download");
	// Отправляем заголовки запроса с завершением потока
	client->sendHeaders(sid, fields, true);
	// Формируем заголовки ответа сервера
	std::vector <h2::hpack::field_t> response;
	// Дописываем псевдо-заголовок статуса ответа
	response.emplace_back(":status", "200");
	// Отправляем заголовки ответа (тело выдаст pull-источник)
	server->sendHeaders(sid, response, false);
	// Счётчик обращений к источнику данных
	size_t calls = 0;
	// Назначаем pull-источник данных тела, сбрасывающий поток изнутри
	server->dataSource(sid, [&](const uint32_t id, uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
		// Считаем обращения к источнику данных
		calls++;
		// Приложение решило прервать передачу прямо из источника
		server->sendRstStream(id, parser_http2_t::error_t::CANCEL);
		// Помечаем достижение конца тела
		eof = true;
		// Не используемые параметры
		(void) buffer;
		(void) cap;
		// Данных нет
		return 0;
	});
	// Проверяем что источник вызван ровно один раз (дозагрузка прекращена)
	ASSERT_EQ(calls, 1u);
	// Проверяем что поток сервера закрыт
	ASSERT_EQ(serverEvents.closes.size(), 1u);
	// Проверяем код закрытия потока сервера
	ASSERT_EQ(serverEvents.closes.front().second, parser_http2_t::error_t::CANCEL);
	// Проверяем что клиент получил сброс потока
	ASSERT_EQ(clientEvents.closes.size(), 1u);
	// Проверяем что соединение сервера осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем что соединение клиента осталось живо
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки server push (PUSH_PROMISE)
 *
 */
TEST_F(ParserHttp2Fixture, PushPromiseTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса страницы
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/index.html");
	// Отправляем заголовки запроса с завершением потока
	client->sendHeaders(sid, fields, true);
	// Формируем заголовки обещанного запроса (стиль как у запроса клиента)
	std::vector <h2::hpack::field_t> promise;
	// Дописываем псевдо-заголовок метода обещанного запроса
	promise.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы обещанного запроса
	promise.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	promise.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути обещанного запроса
	promise.emplace_back(":path", "/style.css");
	// Анонсируем server push на потоке запроса клиента
	const uint32_t promisedSid = server->sendPushPromise(sid, promise);
	// Проверяем что push-поток получил чётный идентификатор
	ASSERT_EQ(promisedSid, 2u);
	// Проверяем что клиент получил анонс server push
	ASSERT_EQ(clientEvents.pushes.size(), 1u);
	// Проверяем идентификатор ассоциированного потока клиента
	ASSERT_EQ(clientEvents.pushes.front().first, sid);
	// Проверяем идентификатор обещанного потока
	ASSERT_EQ(clientEvents.pushes.front().second, promisedSid);
	// Проверяем что провайдер обещанного запроса собран (метод и путь)
	ASSERT_EQ(clientEvents.method, method_t::GET);
	// Проверяем параметры URI-запроса обещанного запроса
	ASSERT_EQ(clientEvents.uri, "/style.css");
	// Формируем заголовки ответа push-потока
	std::vector <h2::hpack::field_t> response;
	// Дописываем псевдо-заголовок статуса ответа
	response.emplace_back(":status", "200");
	// Дописываем обычный заголовок
	response.emplace_back("content-type", "text/css");
	// Отправляем заголовки ответа push-потока
	server->sendHeaders(promisedSid, response, false);
	// Отправляем тело ответа push-потока с завершением потока
	server->sendData(promisedSid, "body{color:red}", 15, true);
	// Проверяем что клиент получил статус-код ответа push-потока
	ASSERT_EQ(clientEvents.code, 200u);
	// Проверяем что клиент получил тело ответа push-потока
	ASSERT_EQ(clientEvents.bodies[promisedSid], "body{color:red}");
	// Ищем событие штатного закрытия push-потока клиента
	bool pushClosed = false;
	/**
	 * Выполняем перебор всех событий закрытия потоков клиента
	 */
	for(const auto & close : clientEvents.closes){
		// Если найдено штатное закрытие push-потока
		if((close.first == promisedSid) && (close.second == parser_http2_t::error_t::NO_ERROR))
			// Помечаем что push-поток закрыт штатно
			pushClosed = true;
	}
	// Проверяем что push-поток клиента закрыт штатно
	ASSERT_TRUE(pushClosed);
}

/**
 * @brief Метод проверки отклонения server push клиентом
 *
 */
TEST_F(ParserHttp2Fixture, PushRejectTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Переустанавливаем функцию обратного вызова анонса server push на отклонение
	client->on(parser_http2_t::push_callback_t([&clientEvents](const uint32_t sid, const uint32_t promisedSid) noexcept -> bool {
		// Собираем событие анонса server push
		clientEvents.pushes.emplace_back(sid, promisedSid);
		// Отклоняем push
		return false;
	}));
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса страницы
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/index.html");
	// Отправляем заголовки запроса с завершением потока
	client->sendHeaders(sid, fields, true);
	// Формируем заголовки обещанного запроса
	std::vector <h2::hpack::field_t> promise;
	// Дописываем псевдо-заголовок метода обещанного запроса
	promise.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы обещанного запроса
	promise.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	promise.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути обещанного запроса
	promise.emplace_back(":path", "/style.css");
	// Анонсируем server push (клиент отклонит его RST_STREAM с кодом CANCEL)
	const uint32_t promisedSid = server->sendPushPromise(sid, promise);
	// Проверяем что push-поток был зарезервирован
	ASSERT_EQ(promisedSid, 2u);
	// Проверяем что клиент получил анонс server push
	ASSERT_EQ(clientEvents.pushes.size(), 1u);
	// Ищем событие отклонения push-потока на сервере
	bool pushRejected = false;
	/**
	 * Выполняем перебор всех событий закрытия потоков сервера
	 */
	for(const auto & close : serverEvents.closes){
		// Если найдено отклонение push-потока
		if((close.first == promisedSid) && (close.second == parser_http2_t::error_t::CANCEL))
			// Помечаем что push-поток отклонён
			pushRejected = true;
	}
	// Проверяем что сервер получил отклонение push-потока
	ASSERT_TRUE(pushRejected);
	// Проверяем что соединение сервера живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки сброса потока функцией обратного вызова (возврат false)
 *
 */
TEST_F(ParserHttp2Fixture, HeaderCallbackResetTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Переустанавливаем функцию обратного вызова заголовков сервера на отклонение
	server->on(parser_http2_t::header_callback_t([](const uint32_t sid, const std::string_view name, const std::string_view value, const parser_t::part_t part) noexcept -> bool {
		// Не используемые параметры
		(void) sid; (void) name; (void) value; (void) part;
		// Требуем сбросить поток
		return false;
	}));
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Отправляем заголовки запроса с завершением потока
	client->sendHeaders(sid, fields, true);
	// Проверяем что клиент получил сброс потока с кодом CANCEL
	ASSERT_EQ(clientEvents.closes.size(), 1u);
	// Проверяем идентификатор сброшенного потока
	ASSERT_EQ(clientEvents.closes.front().first, sid);
	// Проверяем код сброса потока
	ASSERT_EQ(clientEvents.closes.front().second, parser_http2_t::error_t::CANCEL);
	// Проверяем что соединения живы (потоковая ошибка не рушит соединение)
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем статус клиента
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки аварийного закрытия потока (RST_STREAM)
 *
 */
TEST_F(ParserHttp2Fixture, RstStreamTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/slow");
	// Отправляем заголовки запроса (поток остаётся открытым)
	client->sendHeaders(sid, fields, false);
	// Отменяем запрос аварийным закрытием потока
	client->sendRstStream(sid, parser_http2_t::error_t::CANCEL);
	// Проверяем что сервер получил закрытие потока
	ASSERT_EQ(serverEvents.closes.size(), 1u);
	// Проверяем идентификатор закрытого потока
	ASSERT_EQ(serverEvents.closes.front().first, sid);
	// Проверяем код закрытия потока
	ASSERT_EQ(serverEvents.closes.front().second, parser_http2_t::error_t::CANCEL);
	// Проверяем что соединения живы
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем статус клиента
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки штатного завершения соединения (GOAWAY + eof)
 *
 */
TEST_F(ParserHttp2Fixture, GoawayTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Отправляем GOAWAY с отладочными данными
	client->sendGoaway(parser_http2_t::error_t::NO_ERROR, "bye");
	// Проверяем что клиент помечен на завершение
	ASSERT_TRUE(client->isClosed());
	// Проверяем что сервер получил GOAWAY
	ASSERT_TRUE(serverEvents.goawayFired);
	// Проверяем код ошибки завершения соединения
	ASSERT_EQ(serverEvents.goawayCode, parser_http2_t::error_t::NO_ERROR);
	// Проверяем отладочные данные завершения соединения
	ASSERT_EQ(serverEvents.goawayDebug, "bye");
	// Проверяем что сервер помечен на завершение
	ASSERT_TRUE(server->isClosed());
	// Уведомляем парсеры о закрытии соединения
	server->eof();
	// Уведомляем клиента о закрытии соединения
	client->eof();
	// Проверяем что соединение сервера завершено корректно
	ASSERT_EQ(server->status(), parser_t::status_t::COMPLETE);
	// Проверяем что соединение клиента завершено корректно
	ASSERT_EQ(client->status(), parser_t::status_t::COMPLETE);
}

/**
 * @brief Метод проверки реакции на некорректный connection preface
 *
 */
TEST_F(ParserHttp2Fixture, BrokenPrefaceTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, events);
	// Формируем данные HTTP/1.1-запроса вместо connection preface
	const std::string garbage = "GET / HTTP/1.1\r\nHost: anyks.com\r\n\r\n";
	// Выполняем разбор некорректных данных
	server->parse(garbage.data(), garbage.size());
	// Проверяем что зафиксирована ошибка уровня соединения
	ASSERT_EQ(server->status(), parser_t::status_t::ERROR);
	// Проверяем код ошибки уровня соединения
	ASSERT_EQ(server->error(), parser_http2_t::error_t::PROTOCOL_ERROR);
	// Проверяем что функция обратного вызова ошибки вызвана
	ASSERT_TRUE(events.errorFired);
	// Проверяем код ошибки из функции обратного вызова
	ASSERT_EQ(events.errorCode, parser_http2_t::error_t::PROTOCOL_ERROR);
	// Проверяем что название ошибки формируется
	ASSERT_EQ(server->errorName(), "PROTOCOL_ERROR");
}

/**
 * @brief Метод проверки обрыва соединения посреди активных потоков
 *
 */
TEST_F(ParserHttp2Fixture, UnexpectedEofTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "POST");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/upload");
	// Отправляем заголовки запроса (поток остаётся открытым - тело не дослано)
	client->sendHeaders(sid, fields, false);
	// Уведомляем сервер о закрытии соединения посреди активного потока
	server->eof();
	// Проверяем что зафиксирована ошибка уровня соединения
	ASSERT_EQ(server->status(), parser_t::status_t::ERROR);
	// Проверяем код ошибки уровня соединения
	ASSERT_EQ(server->error(), parser_http2_t::error_t::PROTOCOL_ERROR);
}

/**
 * @brief Метод проверки отклонения малформированного блока заголовков (RFC 9113 §8.1.1)
 *
 */
TEST_F(ParserHttp2Fixture, MalformedHeadersTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, events);
	// Формируем сырые байты соединения: connection preface клиента
	std::string raw(h2::proto::PREFACE);
	// Дописываем пустой SETTINGS клиента
	h2::frame::serialize::settings(raw, nullptr, 0, false);
	// Создаём кодер HPACK для формирования малформированного блока
	h2::hpack::encoder_t encoder;
	// Формируем заголовки с названием в верхнем регистре (запрещено RFC 9113 §8.2.1)
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Дописываем заголовок с названием в верхнем регистре
	fields.emplace_back("X-Bad-Header", "1");
	// Буфер закодированного блока заголовков
	std::string block;
	// Кодируем малформированный блок заголовков
	encoder.encode(fields, block, true);
	// Дописываем блок заголовков с завершением потока
	h2::frame::serialize::headerBlock(raw, 1, block, true, h2::proto::DEFAULT_MAX_FRAME_SIZE);
	// Выполняем разбор сырых байтов соединения
	server->parse(raw.data(), raw.size());
	// Проверяем что поток открывался
	ASSERT_EQ(events.begins.size(), 1u);
	// Проверяем что малформированный поток сброшен
	ASSERT_EQ(events.closes.size(), 1u);
	// Проверяем код сброса малформированного потока
	ASSERT_EQ(events.closes.front().second, parser_http2_t::error_t::PROTOCOL_ERROR);
	// Проверяем что заголовки малформированного блока не доставлялись
	ASSERT_TRUE(events.headers.empty());
	// Проверяем что соединение живо (потоковая ошибка не рушит соединение)
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки лимитов безопасности на заголовки и тело потока
 *
 */
TEST_F(ParserHttp2Fixture, SecurityLimitsTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Формируем строгие лимиты безопасности сервера
	parser_http2_t::limits_t limits;
	// Ограничиваем число заголовков в одном блоке
	limits.maxHeaderCount = 4;
	// Ограничиваем суммарный размер тела потока
	limits.maxBodySize = 10;
	// Применяем лимиты безопасности сервера
	server->limits(limits);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t first = client->nextStreamId();
	// Формируем заголовки запроса с превышением лимита количества
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Дописываем первый обычный заголовок
	fields.emplace_back("x-one", "1");
	// Дописываем второй обычный заголовок (пятый в блоке - превышение лимита)
	fields.emplace_back("x-two", "2");
	// Отправляем заголовки запроса с завершением потока
	client->sendHeaders(first, fields, true);
	// Проверяем что поток сброшен из-за превышения лимита заголовков
	ASSERT_EQ(serverEvents.closes.size(), 1u);
	// Проверяем код сброса потока
	ASSERT_EQ(serverEvents.closes.front().second, parser_http2_t::error_t::ENHANCE_YOUR_CALM);
	// Проверяем что соединение живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Выделяем идентификатор следующего потока клиента
	const uint32_t second = client->nextStreamId();
	// Формируем корректные заголовки запроса
	std::vector <h2::hpack::field_t> valid;
	// Дописываем псевдо-заголовок метода запроса
	valid.emplace_back(":method", "POST");
	// Дописываем псевдо-заголовок схемы запроса
	valid.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	valid.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	valid.emplace_back(":path", "/upload");
	// Отправляем заголовки запроса (тело последует отдельно)
	client->sendHeaders(second, valid, false);
	// Отправляем тело запроса больше лимита размера тела
	client->sendData(second, "0123456789ABCDEF", 16, true);
	// Проверяем что второй поток сброшен из-за превышения лимита тела
	ASSERT_EQ(serverEvents.closes.size(), 2u);
	// Проверяем код сброса второго потока
	ASSERT_EQ(serverEvents.closes.back().second, parser_http2_t::error_t::ENHANCE_YOUR_CALM);
	// Проверяем что тело сверх лимита не доставлялось
	ASSERT_TRUE(serverEvents.bodies.find(second) == serverEvents.bodies.end());
	// Проверяем что соединение живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки защиты от атаки Rapid Reset (CVE-2023-44487)
 *
 */
TEST_F(ParserHttp2Fixture, RapidResetProtectionTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Формируем строгий лимит частоты входящих RST_STREAM
	parser_http2_t::limits_t limits;
	// Ограничиваем стартовый запас лимита частоты RST_STREAM
	limits.rstLimitBurst = 3;
	// Ограничиваем пополнение лимита частоты RST_STREAM
	limits.rstLimitRate = 1;
	// Применяем лимиты безопасности сервера
	server->limits(limits);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	/**
	 * Выполняем атаку Rapid Reset: открытие потока и немедленный сброс
	 */
	for(size_t i = 0; i < 5; ++i){
		// Выделяем идентификатор нового потока клиента
		const uint32_t sid = client->nextStreamId();
		// Формируем заголовки запроса
		std::vector <h2::hpack::field_t> fields;
		// Дописываем псевдо-заголовок метода запроса
		fields.emplace_back(":method", "GET");
		// Дописываем псевдо-заголовок схемы запроса
		fields.emplace_back(":scheme", "https");
		// Дописываем псевдо-заголовок адресата запроса
		fields.emplace_back(":authority", "example.com");
		// Дописываем псевдо-заголовок пути запроса
		fields.emplace_back(":path", "/");
		// Отправляем заголовки запроса (поток остаётся открытым)
		client->sendHeaders(sid, fields, false);
		// Немедленно сбрасываем поток
		client->sendRstStream(sid, parser_http2_t::error_t::CANCEL);
	}
	// Проверяем что сервер зафиксировал ошибку уровня соединения
	ASSERT_EQ(server->status(), parser_t::status_t::ERROR);
	// Проверяем код ошибки уровня соединения
	ASSERT_EQ(server->error(), parser_http2_t::error_t::ENHANCE_YOUR_CALM);
	// Проверяем что функция обратного вызова ошибки вызвана
	ASSERT_TRUE(serverEvents.errorFired);
	// Проверяем что клиент получил GOAWAY с кодом чрезмерного поведения
	ASSERT_TRUE(clientEvents.goawayFired);
	// Проверяем код ошибки завершения соединения
	ASSERT_EQ(clientEvents.goawayCode, parser_http2_t::error_t::ENHANCE_YOUR_CALM);
}

/**
 * @brief Метод проверки pull-модели выборки исходящих байтов (pending/consumePending)
 *
 */
TEST_F(ParserHttp2Fixture, PullOutputModelTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	/**
	 * @brief Функция передачи исходящих байтов между парсерами (эмуляция записи в сокет)
	 *
	 * @param from парсер-отправитель
	 * @param to   парсер-получатель
	 *
	 */
	auto transfer = [](parser_http2_t & from, parser_http2_t & to) noexcept {
		/**
		 * Передаём исходящие байты, пока они есть
		 */
		while(!from.pending().empty()){
			// Копируем исходящие байты (view инвалидируется методами парсера)
			const std::string data(from.pending());
			// Освобождаем отправленные байты из исходящего буфера
			from.consumePending(data.size());
			// Выполняем разбор переданных байтов на получателе
			to.parse(data.data(), data.size());
		}
	};
	// Клиент отправляет magic-строку и свой SETTINGS (исходящие байты копятся в буфере)
	client->sendPreface();
	// Проверяем что исходящие байты доступны для выборки
	ASSERT_FALSE(client->pending().empty());
	// Передаём исходящие байты клиента серверу
	transfer(* client, * server);
	// Проверяем что исходящий буфер клиента опустошён
	ASSERT_TRUE(client->pending().empty());
	// Сервер отправляет свой SETTINGS
	server->sendPreface();
	// Передаём исходящие байты сервера клиенту (SETTINGS + ACK)
	transfer(* server, * client);
	// Передаём ответный ACK клиента серверу
	transfer(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/pull");
	// Отправляем заголовки запроса с завершением потока
	client->sendHeaders(sid, fields, true);
	// Передаём исходящие байты клиента серверу
	transfer(* client, * server);
	// Проверяем что сервер получил запрос
	ASSERT_EQ(serverEvents.providers.size(), 1u);
	// Проверяем параметры URI-запроса из провайдера
	ASSERT_EQ(serverEvents.uri, "/pull");
	// Проверяем что оба соединения живы
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки клонирования парсера (фабрика с теми же настройками)
 *
 */
TEST_F(ParserHttp2Fixture, CloneTest){
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Формируем нестандартные лимиты безопасности
	parser_http2_t::limits_t limits;
	// Устанавливаем нестандартный лимит числа заголовков
	limits.maxHeaderCount = 42;
	// Устанавливаем нестандартный лимит размера тела потока
	limits.maxBodySize = 12345;
	// Применяем лимиты безопасности
	client->limits(limits);
	// Формируем нестандартные параметры SETTINGS
	parser_http2_t::settings_t settings;
	// Устанавливаем нестандартный лимит одновременных потоков
	settings.maxConcurrentStreams = 7;
	// Устанавливаем нестандартное начальное окно потока
	settings.windowSize = 32768;
	// Применяем параметры SETTINGS
	client->settings(settings);
	// Выполняем клонирование объекта парсера
	auto clone = client->clone();
	// Получаем объект клонированного парсера HTTP/2
	parser_http2_t * copy = static_cast <parser_http2_t *> (clone.get());
	// Проверяем что лимит числа заголовков унаследован
	ASSERT_EQ(copy->limits().maxHeaderCount, 42u);
	// Проверяем что лимит размера тела унаследован
	ASSERT_EQ(copy->limits().maxBodySize, 12345u);
	// Проверяем что лимит одновременных потоков унаследован
	ASSERT_EQ(copy->settings().maxConcurrentStreams, 7u);
	// Проверяем что начальное окно потока унаследовано
	ASSERT_EQ(copy->settings().windowSize, 32768);
	// Проверяем что клон получил чистое состояние соединения
	ASSERT_EQ(copy->status(), parser_t::status_t::NONE);
	// Проверяем что ошибок уровня соединения нет
	ASSERT_EQ(copy->error(), parser_http2_t::error_t::NO_ERROR);
	// Проверяем что клон не помечен на завершение
	ASSERT_FALSE(copy->isClosed());
}

/**
 * @brief Метод проверки полного сброса состояния соединения (переиспользование парсера)
 *
 */
TEST_F(ParserHttp2Fixture, ResetTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/first");
	// Отправляем заголовки запроса с завершением потока
	client->sendHeaders(sid, fields, true);
	// Завершаем соединение штатно
	client->sendGoaway(parser_http2_t::error_t::NO_ERROR);
	// Проверяем что клиент помечен на завершение
	ASSERT_TRUE(client->isClosed());
	// Выполняем полный сброс состояния соединения на обоих концах
	server->reset();
	// Выполняем сброс клиента
	client->reset();
	// Проверяем что итоговый статус разбора сброшен
	ASSERT_EQ(client->status(), parser_t::status_t::NONE);
	// Проверяем что код ошибки сброшен
	ASSERT_EQ(client->error(), parser_http2_t::error_t::NO_ERROR);
	// Проверяем что пометка завершения снята
	ASSERT_FALSE(client->isClosed());
	// Очищаем собранные события сервера
	serverEvents.bodies.clear();
	// Очищаем собранные параметры URI-запроса
	serverEvents.uri.clear();
	// Выполняем рукопожатие нового соединения (функции обратного вызова сохранены)
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента (нумерация начата заново)
	const uint32_t next = client->nextStreamId();
	// Проверяем что нумерация потоков начата заново
	ASSERT_EQ(next, 1u);
	// Формируем заголовки нового запроса
	std::vector <h2::hpack::field_t> second;
	// Дописываем псевдо-заголовок метода запроса
	second.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	second.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	second.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	second.emplace_back(":path", "/second");
	// Отправляем заголовки нового запроса с завершением потока
	client->sendHeaders(next, second, true);
	// Проверяем что сервер получил новый запрос
	ASSERT_EQ(serverEvents.uri, "/second");
	// Проверяем что оба соединения живы
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем статус клиента
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки промежуточных информационных ответов 1xx (RFC 9113 §8.1)
 *
 */
TEST_F(ParserHttp2Fixture, InformationalResponseTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/hints");
	// Отправляем заголовки запроса с завершением потока
	client->sendHeaders(sid, fields, true);
	// Формируем промежуточный информационный ответ (Early Hints)
	headers_t interim(std::make_unique <response_t> (version_t::HTTP2, 103));
	// Отправляем информационный ответ без завершения потока
	server->sendHeaders(sid, interim, false);
	// Проверяем что информационный ответ доставлен клиенту
	ASSERT_EQ(clientEvents.providers.size(), 1u);
	// Проверяем что доставлен именно информационный статус-код
	ASSERT_EQ(clientEvents.code, 103);
	// Проверяем что фазы приёма сообщения по промежуточному ответу не начинались
	ASSERT_TRUE(clientEvents.phases.empty());
	// Формируем финальный ответ сервера
	headers_t response(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Отправляем финальный ответ с завершением потока
	server->sendHeaders(sid, response, true);
	// Проверяем что финальный ответ доставлен отдельным событием провайдера
	ASSERT_EQ(clientEvents.providers.size(), 2u);
	// Проверяем что статус-код финального ответа получен без искажений
	ASSERT_EQ(clientEvents.code, 200);
	// Проверяем что фазы приёма сообщения начались только с финальным ответом
	ASSERT_FALSE(clientEvents.phases.empty());
	// Проверяем что приём сообщения потока начат
	ASSERT_EQ(std::get <1> (clientEvents.phases.front()), parser_t::phase_t::BEGIN);
	// Проверяем что первая фаза относится к сообщению целиком
	ASSERT_EQ(std::get <2> (clientEvents.phases.front()), parser_t::part_t::NONE);
	// Проверяем что приём сообщения потока завершён
	ASSERT_EQ(std::get <1> (clientEvents.phases.back()), parser_t::phase_t::END);
	// Проверяем что последняя фаза относится к сообщению целиком
	ASSERT_EQ(std::get <2> (clientEvents.phases.back()), parser_t::part_t::NONE);
	// Проверяем что соединение живо
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
	// Проверяем статус сервера
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки отклонения информационного ответа с флагом END_STREAM
 *
 */
TEST_F(ParserHttp2Fixture, InformationalEndStreamTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/hints");
	// Отправляем заголовки запроса с завершением потока
	client->sendHeaders(sid, fields, true);
	// Формируем информационный ответ, ошибочно завершающий поток
	headers_t interim(std::make_unique <response_t> (version_t::HTTP2, 100));
	// Отправляем информационный ответ с завершением потока
	server->sendHeaders(sid, interim, true);
	// Проверяем что малформированный ответ клиенту не доставлен
	ASSERT_TRUE(clientEvents.providers.empty());
	// Проверяем что клиент сбросил поток
	ASSERT_EQ(clientEvents.closes.size(), 1u);
	// Проверяем код сброса потока
	ASSERT_EQ(clientEvents.closes.front().second, parser_http2_t::error_t::PROTOCOL_ERROR);
	// Проверяем что фазы приёма сообщения не начинались
	ASSERT_TRUE(clientEvents.phases.empty());
	// Проверяем что соединение живо
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
	// Проверяем статус сервера
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки отбраковки недопустимых имён и значений заголовков (RFC 9113 §8.2.1)
 *
 */
TEST_F(ParserHttp2Fixture, HeaderFieldValidationTest){
	/**
	 * @brief Структура проверяемого некорректного заголовка
	 *
	 */
	struct Entry {
		// Название заголовка
		std::string name;
		// Значение заголовка
		std::string value;
	};
	// Таблица недопустимых заголовков
	const Entry entries[] = {
		{"x-inject", "value\r\nevil: 1"},          // перевод строки в значении
		{"x-inject", "value\r"},                   // возврат каретки в значении
		{"x-inject", std::string("a\0b", 3)},      // нулевой байт в значении
		{"bad name", "1"},                         // пробел в названии
		{"x-tab", "\tvalue"},                      // начальный пробельный символ значения
		{"x-tail", "value "},                      // конечный пробельный символ значения
		{"Upper", "1"},                            // верхний регистр в названии
		{"x:colon", "1"}                           // двоеточие не первым символом названия
	};
	/**
	 * Выполняем перебор всех проверяемых заголовков
	 */
	for(const auto & entry : entries){
		// Создаём объект парсера сервера
		auto server = this->make(direct_t::REQUEST);
		// Создаём объект парсера клиента
		auto client = this->make(direct_t::RESPONSE);
		// Создаём объекты сборщиков событий парсеров
		events_t serverEvents, clientEvents;
		// Подписываем сборщики событий на все функции обратного вызова парсеров
		this->attach(* server, serverEvents);
		// Подписываем сборщик событий клиента
		this->attach(* client, clientEvents);
		// Соединяем парсеры каналами записи
		this->connect(* client, * server);
		// Выполняем рукопожатие соединения
		this->handshake(* client, * server);
		// Выделяем идентификатор нового потока клиента
		const uint32_t sid = client->nextStreamId();
		// Формируем заголовки запроса
		std::vector <h2::hpack::field_t> fields;
		// Дописываем псевдо-заголовок метода запроса
		fields.emplace_back(":method", "GET");
		// Дописываем псевдо-заголовок схемы запроса
		fields.emplace_back(":scheme", "https");
		// Дописываем псевдо-заголовок адресата запроса
		fields.emplace_back(":authority", "example.com");
		// Дописываем псевдо-заголовок пути запроса
		fields.emplace_back(":path", "/");
		// Дописываем проверяемый некорректный заголовок
		fields.emplace_back(entry.name, entry.value);
		// Отправляем заголовки запроса с завершением потока
		client->sendHeaders(sid, fields, true);
		// Проверяем что малформированный запрос серверу не доставлен
		ASSERT_TRUE(serverEvents.providers.empty()) << "accepted header: " << entry.name;
		// Проверяем что поток сброшен как малформированный
		ASSERT_EQ(serverEvents.closes.size(), 1u) << "not reset for header: " << entry.name;
		// Проверяем код сброса потока
		ASSERT_EQ(serverEvents.closes.front().second, parser_http2_t::error_t::PROTOCOL_ERROR);
		// Проверяем что соединение осталось живо (малформированность - потоковая ошибка)
		ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL) << "connection killed by header: " << entry.name;
	}
}

/**
 * @brief Метод проверки строгого регистра псевдо-заголовков и метода запроса (RFC 9113 §8.2.1)
 *
 */
TEST_F(ParserHttp2Fixture, PseudoHeaderCaseTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса с псевдо-заголовком в верхнем регистре
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса в верхнем регистре
	fields.emplace_back(":METHOD", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Отправляем заголовки запроса с завершением потока
	client->sendHeaders(sid, fields, true);
	// Проверяем что запрос с псевдо-заголовком в верхнем регистре отклонён
	ASSERT_TRUE(serverEvents.providers.empty());
	// Проверяем что поток сброшен как малформированный
	ASSERT_EQ(serverEvents.closes.size(), 1u);
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки формы цели запроса (RFC 9113 §8.3.1)
 *
 * @details Схемы [http] и [https] задают форму цели: путь начинается с косой
 *          черты либо равен звёздочке, звёздочка допустима только методу OPTIONS,
 *          запрос обязан нести :authority либо Host и присутствующее поле
 *          непусто. Адресат при этом не несёт устаревший подкомпонент userinfo.
 *          Прочие схемы форму цели не задают - её задаёт не HTTP
 *
 */
TEST_F(ParserHttp2Fixture, RequestTargetFormTest){
	/**
	 * Перебираемые случаи: набор псевдо-заголовков и признак его допустимости.
	 * Нулевой указатель у адресата либо Host означает, что поле в секцию не входит
	 */
	struct probe_t {
		// Название проверяемого случая
		const char * label;
		// Признак допустимости запроса
		bool valid;
		// Значение псевдо-заголовка метода
		const char * method;
		// Значение псевдо-заголовка схемы
		const char * scheme;
		// Значение псевдо-заголовка адресата либо nullptr
		const char * authority;
		// Значение псевдо-заголовка пути
		const char * path;
		// Значение поля Host либо nullptr
		const char * host;
	};
	// Перечень проверяемых случаев
	const std::vector <probe_t> probes = {
		{"путь без косой черты", false, "GET", "https", "example.com", "index.html", nullptr},
		{"звёздочка не методу OPTIONS", false, "GET", "https", "example.com", "*", nullptr},
		{"звёздочка методу OPTIONS", true, "OPTIONS", "https", "example.com", "*", nullptr},
		{"схема в верхнем регистре", false, "GET", "HTTPS", "example.com", "index.html", nullptr},
		{"userinfo в адресате", false, "GET", "https", "user@example.com", "/", nullptr},
		{"пустой адресат", false, "GET", "https", "", "/", nullptr},
		{"без адресата и Host", false, "GET", "https", nullptr, "/", nullptr},
		{"только Host", true, "GET", "https", nullptr, "/", "example.com"},
		{"пустой Host без адресата", false, "GET", "https", nullptr, "/", ""},
		{"путь чужой схемы", true, "GET", "ftp", "example.com", "index.html", nullptr},
		{"userinfo чужой схемы", true, "GET", "ftp", "user@example.com", "/", nullptr},
		{"чужая схема без адресата", true, "GET", "ftp", nullptr, "index.html", nullptr},
		{"корректный запрос", true, "GET", "https", "example.com", "/index.html", nullptr}
	};
	/**
	 * Выполняем проверку всех случаев
	 */
	for(size_t i = 0; i < probes.size(); i++){
		// Создаём объект парсера сервера
		auto server = this->make(direct_t::REQUEST);
		// Создаём объект парсера клиента
		auto client = this->make(direct_t::RESPONSE);
		// Создаём объекты сборщиков событий парсеров
		events_t serverEvents, clientEvents;
		// Подписываем сборщик событий сервера
		this->attach(* server, serverEvents);
		// Подписываем сборщик событий клиента
		this->attach(* client, clientEvents);
		// Соединяем парсеры каналами записи
		this->connect(* client, * server);
		// Выполняем рукопожатие соединения
		this->handshake(* client, * server);
		// Выделяем идентификатор нового потока клиента
		const uint32_t sid = client->nextStreamId();
		// Формируем заголовки запроса
		std::vector <h2::hpack::field_t> fields;
		// Дописываем псевдо-заголовок метода запроса
		fields.emplace_back(":method", probes[i].method);
		// Дописываем псевдо-заголовок схемы запроса
		fields.emplace_back(":scheme", probes[i].scheme);
		// Если псевдо-заголовок адресата задан случаем
		if(probes[i].authority != nullptr)
			// Дописываем псевдо-заголовок адресата запроса
			fields.emplace_back(":authority", probes[i].authority);
		// Дописываем псевдо-заголовок пути запроса
		fields.emplace_back(":path", probes[i].path);
		// Если поле Host задано случаем
		if(probes[i].host != nullptr)
			// Дописываем поле адресата HTTP/1.1
			fields.emplace_back("host", probes[i].host);
		// Отправляем заголовки запроса с завершением потока
		client->sendHeaders(sid, fields, true);
		// Соединение обязано остаться живым в любом случае
		ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL) << probes[i].label;
		// Если запрос допустим - он обязан быть доставлен
		if(probes[i].valid)
			// Провайдер запроса обязан быть отдан потребителю
			ASSERT_FALSE(serverEvents.providers.empty()) << probes[i].label;
		// Иначе запрос отдан быть не должен
		else ASSERT_TRUE(serverEvents.providers.empty()) << probes[i].label;
	}
}

/**
 * @brief Метод проверки дублей и пустых значений обязательных псевдо-заголовков
 *
 * @details Повтор каждого псевдо-заголовка запроса и пустые значения метода,
 *          схемы и пути обязаны сбрасывать поток малформированным, а
 *          валидный эталонный блок обязан доходить штатно
 *
 */
TEST_F(ParserHttp2Fixture, DuplicateAndEmptyPseudoHeadersTest){
	/**
	 * Перебираемые случаи: набор полей блока и признак допустимости
	 */
	struct probe_t {
		// Название проверяемого случая
		const char * label;
		// Признак допустимости блока
		bool valid;
		// Полный набор полей блока
		std::vector <h2::hpack::field_t> fields;
	};
	// Перечень проверяемых случаев
	const std::vector <probe_t> probes = {
		{"дубль :method", false, {h2::hpack::field_t{":method", "GET"}, h2::hpack::field_t{":method", "POST"}, h2::hpack::field_t{":scheme", "https"}, h2::hpack::field_t{":authority", "example.com"}, h2::hpack::field_t{":path", "/"}}},
		{"дубль :scheme", false, {h2::hpack::field_t{":method", "GET"}, h2::hpack::field_t{":scheme", "https"}, h2::hpack::field_t{":scheme", "https"}, h2::hpack::field_t{":authority", "example.com"}, h2::hpack::field_t{":path", "/"}}},
		{"дубль :path", false, {h2::hpack::field_t{":method", "GET"}, h2::hpack::field_t{":scheme", "https"}, h2::hpack::field_t{":authority", "example.com"}, h2::hpack::field_t{":path", "/"}, h2::hpack::field_t{":path", "/other"}}},
		{"дубль :authority", false, {h2::hpack::field_t{":method", "GET"}, h2::hpack::field_t{":scheme", "https"}, h2::hpack::field_t{":authority", "example.com"}, h2::hpack::field_t{":authority", "example.com"}, h2::hpack::field_t{":path", "/"}}},
		{"пустой :method", false, {h2::hpack::field_t{":method", ""}, h2::hpack::field_t{":scheme", "https"}, h2::hpack::field_t{":authority", "example.com"}, h2::hpack::field_t{":path", "/"}}},
		{"пустая :scheme", false, {h2::hpack::field_t{":method", "GET"}, h2::hpack::field_t{":scheme", ""}, h2::hpack::field_t{":authority", "example.com"}, h2::hpack::field_t{":path", "/"}}},
		{"пустой :path", false, {h2::hpack::field_t{":method", "GET"}, h2::hpack::field_t{":scheme", "https"}, h2::hpack::field_t{":authority", "example.com"}, h2::hpack::field_t{":path", ""}}},
		{"эталонный блок", true, {h2::hpack::field_t{":method", "GET"}, h2::hpack::field_t{":scheme", "https"}, h2::hpack::field_t{":authority", "example.com"}, h2::hpack::field_t{":path", "/"}}}
	};
	/**
	 * Перебираем все случаи блоков
	 */
	for(const auto & probe : probes){
		// Создаём объект парсера сервера
		auto server = this->make(direct_t::REQUEST);
		// Создаём объект парсера клиента
		auto client = this->make(direct_t::RESPONSE);
		// Создаём объекты сборщиков событий парсеров
		events_t serverEvents, clientEvents;
		// Подписываем сборщик событий сервера
		this->attach(* server, serverEvents);
		// Подписываем сборщик событий клиента
		this->attach(* client, clientEvents);
		// Соединяем парсеры каналами записи
		this->connect(* client, * server);
		// Рукопожатие пары парсеров каналом записи
		this->handshake(* client, * server);
		// Выделяем идентификатор нового потока клиента
		const uint32_t sid = client->nextStreamId();
		// Отправляем заголовки запроса с завершением потока
		client->sendHeaders(sid, probe.fields, true);
		// Соединение обязано остаться живым в любом случае
		ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL) << probe.label;
		// Если блок допустим - он обязан быть доставлен
		if(probe.valid)
			// Провайдер запроса обязан быть отдан потребителю
			ASSERT_FALSE(serverEvents.providers.empty()) << probe.label;
		// Иначе запрос отдан быть не должен
		else ASSERT_TRUE(serverEvents.providers.empty()) << probe.label;
	}
}

/**
 * @brief Метод проверки сверки заголовка [host] с псевдо-заголовком [:authority] (RFC 9113 §8.3.1)
 *
 */
TEST_F(ParserHttp2Fixture, AuthorityHostMismatchTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса с расходящимися [host] и [:authority]
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Дописываем псевдо-заголовок авторитета запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем расходящийся с ним заголовок [host]
	fields.emplace_back("host", "evil.example.net");
	// Отправляем заголовки запроса с завершением потока
	client->sendHeaders(sid, fields, true);
	// Проверяем что расходящийся запрос серверу не доставлен
	ASSERT_TRUE(serverEvents.providers.empty());
	// Проверяем что поток сброшен как малформированный
	ASSERT_EQ(serverEvents.closes.size(), 1u);
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки живучести соединения при запоздалых фреймах на закрытом потоке (RFC 9113 §5.1)
 *
 */
TEST_F(ParserHttp2Fixture, LateFramesOnClosedStreamTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Отправляем заголовки запроса с завершением потока
	client->sendHeaders(sid, fields, true);
	// Формируем финальный ответ сервера
	headers_t response(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Отправляем ответ с завершением потока (после этого поток закрыт и удалён)
	server->sendHeaders(sid, response, true);
	// Проверяем что обмен завершён и ответ доставлен
	ASSERT_EQ(clientEvents.code, 200);
	// Сервер шлёт запоздалый WINDOW_UPDATE на уже закрытом потоке клиента
	server->sendWindowUpdate(sid, 1024);
	// Проверяем что запоздалый WINDOW_UPDATE не обрушил соединение
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
	// Проверяем что ошибка уровня соединения не зафиксирована
	ASSERT_FALSE(clientEvents.errorFired);
	// Сервер шлёт запоздалый RST_STREAM на том же потоке
	server->sendRstStream(sid, parser_http2_t::error_t::NO_ERROR);
	// Проверяем что запоздалый RST_STREAM не обрушил соединение
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
	// Проверяем что ошибка уровня соединения не зафиксирована
	ASSERT_FALSE(clientEvents.errorFired);
}

/**
 * @brief Метод проверки того, что исключение из пользовательской функции не рушит процесс
 *
 */
TEST_F(ParserHttp2Fixture, CallbackExceptionTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий сервера
	events_t serverEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Устанавливаем функцию обратного вызова заголовков, бросающую исключение
	server->on(parser_http2_t::header_callback_t([](const uint32_t, const std::string_view, const std::string_view, const parser_t::part_t) -> bool {
		// Бросаем исключение из пользовательской функции
		throw std::runtime_error("header callback failed");
	}));
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Отправляем заголовки запроса с завершением потока
	client->sendHeaders(sid, fields, true);
	// Проверяем что поток сброшен, а не завершён процесс
	ASSERT_EQ(serverEvents.closes.size(), 1u);
	// Проверяем код сброса потока
	ASSERT_EQ(serverEvents.closes.front().second, parser_http2_t::error_t::CANCEL);
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки того, что первым кадром соединения обязан быть SETTINGS (RFC 9113 §3.4)
 *
 */
TEST_F(ParserHttp2Fixture, FirstFrameMustBeSettingsTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий сервера
	events_t serverEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Отправляем клиентский preface без SETTINGS
	server->parse(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Формируем кадр PING вместо ожидаемого SETTINGS
	const uint8_t ping[] = {
		0x00, 0x00, 0x08, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00,
		0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08
	};
	// Выполняем разбор кадра PING
	server->parse(ping, sizeof(ping));
	// Проверяем что зафиксирована ошибка уровня соединения
	ASSERT_TRUE(serverEvents.errorFired);
	// Проверяем код ошибки уровня соединения
	ASSERT_EQ(serverEvents.errorCode, parser_http2_t::error_t::PROTOCOL_ERROR);
	// Проверяем итоговый статус разбора
	ASSERT_EQ(server->status(), parser_t::status_t::ERROR);
}

/**
 * @brief Метод проверки сохранения признака Literal Never Indexed при перекодировании (RFC 7541 §7.1.3)
 *
 */
TEST(Http2Hpack, NeverIndexedRoundTripTest){
	// Создаём объект кодера
	h2::hpack::encoder_t encoder;
	// Создаём объект декодера
	h2::hpack::decoder_t decoder;
	// Формируем список кодируемых заголовков
	std::vector <h2::hpack::field_t> fields;
	// Дописываем обычный заголовок
	fields.emplace_back("x-plain", "public");
	// Дописываем заголовок, явно помеченный чувствительным
	fields.emplace_back("x-secret", "topsecret", true);
	// Буфер закодированного блока
	std::string block;
	// Кодируем блок заголовков
	encoder.encode(fields, block, true);
	// Список декодированных заголовков
	std::vector <h2::hpack::field_view_t> decoded;
	// Код ошибки протокола
	h2::error_t err = h2::error_t::NO_ERROR;
	// Декодируем блок заголовков
	ASSERT_EQ(decoder.decode(block, decoded, 0, err), h2::status_t::OK);
	// Проверяем количество декодированных заголовков
	ASSERT_EQ(decoded.size(), 2u);
	// Проверяем что обычный заголовок чувствительным не помечен
	ASSERT_FALSE(decoded[0].sensitive);
	// Проверяем что чувствительный заголовок распознан как never indexed
	ASSERT_TRUE(decoded[1].sensitive);
	// Проверяем что значение чувствительного заголовка не попало в динамическую таблицу
	ASSERT_EQ(decoder.table().count(), 1u);
	/**
	 * Выполняем перекодирование разобранного блока: признак обязан сохраниться,
	 * иначе значение уйдёт в динамическую таблицу следующего узла
	 */
	h2::hpack::encoder_t proxy;
	// Буфер перекодированного блока
	std::string forwarded;
	// Перекодируем декодированные заголовки
	proxy.encode(decoded, forwarded, true);
	// Создаём объект декодера следующего узла
	h2::hpack::decoder_t next;
	// Список заголовков следующего узла
	std::vector <h2::hpack::field_view_t> result;
	// Декодируем перекодированный блок
	ASSERT_EQ(next.decode(forwarded, result, 0, err), h2::status_t::OK);
	// Проверяем количество декодированных заголовков
	ASSERT_EQ(result.size(), 2u);
	// Проверяем что признак чувствительности пережил перекодирование
	ASSERT_TRUE(result[1].sensitive);
	// Проверяем что чувствительное значение не проиндексировано и на следующем узле
	ASSERT_EQ(next.table().count(), 1u);
	// Проверяем что значения заголовков переданы без искажений
	ASSERT_EQ(result[1].value, "topsecret");
}

/**
 * @brief Метод проверки сверки принятого тела с заголовком content-length (RFC 9113 §8.1.1)
 *
 */
TEST_F(ParserHttp2Fixture, ContentLengthMismatchTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса с объявленной длиной тела
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "POST");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/upload");
	// Дописываем объявленную длину тела запроса
	fields.emplace_back("content-length", "100");
	// Отправляем заголовки запроса (тело последует)
	client->sendHeaders(sid, fields, false);
	// Проверяем что запрос доставлен серверу
	ASSERT_FALSE(serverEvents.providers.empty());
	// Формируем тело короче объявленного
	const std::string body(50, 'x');
	// Отправляем тело с завершением потока
	client->sendData(sid, body.data(), body.size(), true);
	// Проверяем что поток сброшен как малформированный
	ASSERT_EQ(serverEvents.closes.size(), 1u);
	// Проверяем код сброса потока
	ASSERT_EQ(serverEvents.closes.front().second, parser_http2_t::error_t::PROTOCOL_ERROR);
	// Проверяем что сообщение не было объявлено полностью принятым
	ASSERT_EQ(std::count_if(
		serverEvents.phases.begin(), serverEvents.phases.end(),
		[](const auto & item) noexcept -> bool {
			// Отбираем события завершения приёма всего сообщения
			return ((std::get <1> (item) == parser_t::phase_t::END) && (std::get <2> (item) == parser_t::part_t::NONE));
		}
	), 0);
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки закрытия необработанных потоков по входящему GOAWAY (RFC 9113 §6.8)
 *
 */
TEST_F(ParserHttp2Fixture, GoawayRefusesUnprocessedStreamsTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Выделяем идентификатор первого потока клиента
	const uint32_t first = client->nextStreamId();
	// Открываем первый поток
	client->sendHeaders(first, fields, false);
	// Выделяем идентификатор второго потока клиента
	const uint32_t second = client->nextStreamId();
	// Открываем второй поток
	client->sendHeaders(second, fields, false);
	/**
	 * Сервер завершает соединение, объявив наибольшим обработанным первый поток:
	 * кадр собирается вручную, чтобы задать lastStreamId меньше фактически принятого
	 */
	const uint8_t goaway[] = {
		0x00, 0x00, 0x08, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00,
		0x00, 0x00, 0x00, static_cast <uint8_t> (first),
		0x00, 0x00, 0x00, 0x00
	};
	// Подаём клиенту кадр завершения соединения
	client->parse(goaway, sizeof(goaway));
	// Проверяем что клиент получил GOAWAY
	ASSERT_TRUE(clientEvents.goawayFired);
	// Проверяем что необработанный поток закрыт с кодом отклонения
	ASSERT_EQ(clientEvents.closes.size(), 1u);
	// Проверяем идентификатор закрытого потока
	ASSERT_EQ(clientEvents.closes.front().first, second);
	// Проверяем код закрытия потока (запрос можно повторить на новом соединении)
	ASSERT_EQ(clientEvents.closes.front().second, parser_http2_t::error_t::REFUSED_STREAM);
	// Проверяем что новые потоки после GOAWAY не открываются
	const uint32_t third = client->nextStreamId();
	// Пытаемся открыть поток после полученного GOAWAY
	client->sendHeaders(third, fields, false);
	// Проверяем что поток не был открыт
	ASSERT_EQ(serverEvents.begins.size(), 2u);
}

/**
 * @brief Метод проверки отправки данных из функции обратного вызова закрытия по GOAWAY
 *
 * @details Отправка реентрантно запускает прокачку потоков, а та переиспользует
 *          собственный снимок идентификаторов: перебор закрываемых потоков не
 *          должен от этого разъезжаться
 *
 */
TEST_F(ParserHttp2Fixture, GoawaySendFromCloseCallbackTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "POST");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Идентификаторы открытых потоков клиента
	std::vector <uint32_t> ids;
	/**
	 * Открываем набор потоков: снимок закрываемых потоков должен быть заметно
	 * меньше набора всех потоков, иначе перезаполнение чужого снимка незаметно
	 */
	for(size_t i = 0; i < 12; i++){
		// Выделяем идентификатор очередного потока клиента
		ids.push_back(client->nextStreamId());
		// Открываем очередной поток
		client->sendHeaders(ids.back(), fields, false);
	}
	// Признак первой отправки из функции обратного вызова
	bool once = true;
	// Устанавливаем функцию обратного вызова закрытия потока
	client->on(parser_http2_t::close_callback_t([&](const uint32_t sid, const parser_http2_t::error_t code) noexcept {
		// Собираем событие закрытия потока
		clientEvents.closes.emplace_back(sid, code);
		// Если отправка ещё не выполнялась
		if(once){
			// Сбрасываем признак первой отправки
			once = false;
			// Отправляем тело в первый поток (реентерабельная прокачка отправки)
			client->sendData(ids.front(), "hello", 5, false);
		}
	}));
	/**
	 * Сервер завершает соединение, объявив обработанными все потоки кроме двух последних
	 */
	const uint8_t goaway[] = {
		0x00, 0x00, 0x08, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00,
		0x00, 0x00, 0x00, static_cast <uint8_t> (ids[9]),
		0x00, 0x00, 0x00, 0x00
	};
	// Подаём клиенту кадр завершения соединения
	client->parse(goaway, sizeof(goaway));
	// Проверяем что закрыты ровно два необработанных потока
	ASSERT_EQ(clientEvents.closes.size(), 2u);
	// Собираем идентификаторы закрытых потоков (порядок задаёт карта потоков)
	std::vector <uint32_t> closed;
	/**
	 * Выполняем перебор всех событий закрытия потоков
	 */
	for(const auto & item : clientEvents.closes){
		// Собираем идентификатор закрытого потока
		closed.push_back(item.first);
		// Проверяем код закрытия потока (запрос можно повторить на новом соединении)
		ASSERT_EQ(item.second, parser_http2_t::error_t::REFUSED_STREAM);
	}
	// Упорядочиваем идентификаторы закрытых потоков
	std::sort(closed.begin(), closed.end());
	// Проверяем идентификатор первого закрытого потока
	ASSERT_EQ(closed[0], ids[10]);
	// Проверяем идентификатор второго закрытого потока
	ASSERT_EQ(closed[1], ids[11]);
}

/**
 * @brief Метод проверки закрытия парного потока из функции обратного вызова закрытия
 *
 * @details Закрытие потока обязано быть однократным: пока запись остаётся в карте
 *          потоков, взаимные сбросы связанных потоков вызывали бы друг друга
 *          до исчерпания стека
 *
 */
TEST_F(ParserHttp2Fixture, CloseFromCloseCallbackTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Выделяем идентификатор первого потока клиента
	const uint32_t first = client->nextStreamId();
	// Открываем первый поток
	client->sendHeaders(first, fields, false);
	// Выделяем идентификатор второго потока клиента
	const uint32_t second = client->nextStreamId();
	// Открываем второй поток
	client->sendHeaders(second, fields, false);
	// Глубина вложенности уведомлений о закрытии
	size_t depth = 0;
	// Устанавливаем функцию обратного вызова закрытия потока
	client->on(parser_http2_t::close_callback_t([&](const uint32_t sid, const parser_http2_t::error_t code) noexcept {
		// Собираем событие закрытия потока
		clientEvents.closes.emplace_back(sid, code);
		// Если вложенность вышла за пределы разумного - прекращаем сбросы
		if(++depth > 4)
			// Выходим из функции обратного вызова
			return;
		// Сбрасываем парный поток
		client->sendRstStream(((sid == first) ? second : first), parser_http2_t::error_t::CANCEL);
	}));
	// Сбрасываем первый поток
	client->sendRstStream(first, parser_http2_t::error_t::CANCEL);
	// Проверяем что каждый поток закрыт ровно один раз
	ASSERT_EQ(clientEvents.closes.size(), 2u);
	// Проверяем идентификатор первого закрытого потока
	ASSERT_EQ(clientEvents.closes[0].first, first);
	// Проверяем идентификатор второго закрытого потока
	ASSERT_EQ(clientEvents.closes[1].first, second);
}

/**
 * @brief Метод проверки сброса парсера из функции обратного вызова ошибки соединения
 *
 * @details Приложение вправе переиспользовать парсер под новое соединение прямо
 *          из обработчика ошибки: GOAWAY прежнего соединения не должен оказаться
 *          в очереди нового - там первым обязан идти connection preface
 *
 */
TEST_F(ParserHttp2Fixture, ResetFromErrorCallbackTest){
	// Создаём объект парсера клиента (pull-модель: функция записи не установлена)
	auto client = this->make(direct_t::RESPONSE);
	// Признак полученной ошибки уровня соединения
	bool failed = false;
	// Устанавливаем функцию обратного вызова ошибки уровня соединения
	client->on(parser_http2_t::error_callback_t([&](const parser_http2_t::error_t, const std::string_view) noexcept {
		// Помечаем что ошибка получена
		failed = true;
		// Приложение переиспользует парсер под новое соединение
		client->reset();
	}));
	// Отправляем preface клиента
	client->sendPreface();
	// Подаём SETTINGS сервера на разбор
	const std::string settings = ::frame(0x04, 0x00, 0, "");
	// Выполняем разбор SETTINGS сервера
	client->parse(settings.data(), settings.size());
	// Освобождаем всю очередь исходящих данных (соединение отработало)
	client->consumePending(client->pending().size());
	// Формируем кадр PING недопустимой длины (7 байт вместо 8)
	const std::string ping = ::frame(0x06, 0x00, 0, std::string(7, '\0'));
	// Подаём некорректный кадр на разбор
	client->parse(ping.data(), ping.size());
	// Проверяем что ошибка уровня соединения зафиксирована
	ASSERT_TRUE(failed);
	// Проверяем что очередь исходящих данных пуста (GOAWAY прежнего соединения отброшен)
	ASSERT_TRUE(client->pending().empty());
	// Начинаем новое соединение
	client->sendPreface();
	// Проверяем что новое соединение начинается с magic-строки preface
	ASSERT_EQ(client->pending().compare(0, h2::proto::PREFACE.size(), h2::proto::PREFACE), 0);
}

/**
 * @brief Метод проверки сброса парсера из функции обратного вызова открытия потока
 *
 * @details Сборка блока заголовков после сброса наполнила бы динамическую таблицу
 *          HPACK нового соединения записями, которых пир не присылал
 *
 */
TEST_F(ParserHttp2Fixture, ResetFromBeginCallbackTest){
	// Создаём объект парсера сервера (pull-модель: функция записи не установлена)
	auto server = this->make(direct_t::REQUEST);
	// Идентификаторы открытых пиром потоков
	std::vector <uint32_t> begins;
	// Устанавливаем функцию обратного вызова открытия нового потока
	server->on(parser_http2_t::begin_callback_t([&](const uint32_t sid) noexcept -> bool {
		// Собираем идентификатор открытого потока
		begins.push_back(sid);
		// Приложение переиспользует парсер под новое соединение
		server->reset();
		// Поток не принимаем
		return false;
	}));
	// Отправляем preface сервера
	server->sendPreface();
	// Освобождаем всю очередь исходящих данных
	server->consumePending(server->pending().size());
	// Буфер входящего потока клиента
	std::string input;
	// Дописываем magic-строку preface клиента
	input.append(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Дописываем SETTINGS клиента
	input += ::frame(0x04, 0x00, 0, "");
	// Создаём объект кодера заголовков клиента
	h2::hpack::encoder_t encoder;
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Дописываем псевдо-заголовок авторитета запроса
	fields.emplace_back(":authority", "example.com");
	// Буфер закодированного блока заголовков
	std::string block;
	// Кодируем блок заголовков запроса
	encoder.encode(fields, block, false);
	// Дописываем кадр заголовков запроса
	input += ::frame(0x01, 0x04, 1, block);
	// Подаём входящий поток клиента на разбор
	server->parse(input.data(), input.size());
	// Проверяем что поток был открыт ровно один раз
	ASSERT_EQ(begins.size(), 1u);
	// Проверяем что очередь исходящих данных пуста (кадры прежнего соединения отброшены)
	ASSERT_TRUE(server->pending().empty());
	// Начинаем новое соединение
	server->sendPreface();
	// Проверяем что новое соединение начинается с кадра SETTINGS
	ASSERT_EQ(static_cast <uint8_t> (server->pending()[3]), 0x04);
}

/**
 * @brief Метод проверки сброса парсера из функции обратного вызова тела потока
 *
 * @details Учёт окна приёма относится к прежнему соединению: после сброса
 *          WINDOW_UPDATE не должен попасть в очередь нового
 *
 */
TEST_F(ParserHttp2Fixture, ResetFromDataCallbackTest){
	// Создаём объект парсера клиента (pull-модель: функция записи не установлена)
	auto client = this->make(direct_t::RESPONSE);
	// Получаем параметры SETTINGS парсера
	auto settings = client->settings();
	// Поднимаем анонсируемый максимальный размер кадра
	settings.maxFrameSize = 40000;
	// Применяем параметры SETTINGS парсера
	client->settings(settings);
	// Суммарный объём принятого тела
	size_t received = 0;
	// Устанавливаем функцию обратного вызова тела потока
	client->on(parser_http2_t::data_callback_t([&](const uint32_t, const void *, const size_t size, const bool) noexcept -> bool {
		// Накапливаем объём принятого тела
		received += size;
		// Приложение переиспользует парсер под новое соединение
		client->reset();
		// Продолжаем разбор
		return true;
	}));
	// Отправляем preface клиента
	client->sendPreface();
	// Подаём SETTINGS сервера на разбор
	const std::string peer = ::frame(0x04, 0x00, 0, "");
	// Выполняем разбор SETTINGS сервера
	client->parse(peer.data(), peer.size());
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Отправляем заголовки запроса с завершением потока
	client->sendHeaders(sid, fields, true);
	// Освобождаем всю очередь исходящих данных
	client->consumePending(client->pending().size());
	// Создаём объект кодера заголовков сервера
	h2::hpack::encoder_t encoder;
	// Формируем заголовки ответа сервера
	std::vector <h2::hpack::field_t> response;
	// Дописываем псевдо-заголовок статуса ответа
	response.emplace_back(":status", "200");
	// Буфер закодированного блока заголовков
	std::string block;
	// Кодируем блок заголовков ответа
	encoder.encode(response, block, false);
	// Формируем кадр заголовков ответа сервера
	const std::string headers = ::frame(0x01, 0x04, sid, block);
	// Подаём клиенту заголовки ответа сервера
	client->parse(headers.data(), headers.size());
	// Формируем крупный кадр тела ответа
	const std::string data = ::frame(0x00, 0x00, sid, std::string(40000, 'x'));
	// Подаём клиенту кадр тела ответа
	client->parse(data.data(), data.size());
	// Проверяем что тело доставлено приложению
	ASSERT_EQ(received, 40000u);
	// Проверяем что очередь исходящих данных пуста (WINDOW_UPDATE прежнего соединения отброшен)
	ASSERT_TRUE(client->pending().empty());
	// Начинаем новое соединение
	client->sendPreface();
	// Проверяем что новое соединение начинается с magic-строки preface
	ASSERT_EQ(client->pending().compare(0, h2::proto::PREFACE.size(), h2::proto::PREFACE), 0);
}

/**
 * @brief Метод проверки лимита частоты кадров приоритета
 *
 * @details Кадры приоритета состояния не меняют, но обрабатываются, поэтому их
 *          поток ограничен отдельным лимитом
 *
 */
TEST_F(ParserHttp2Fixture, PriorityFloodProtectionTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Формируем строгий лимит частоты кадров приоритета
	parser_http2_t::limits_t limits;
	// Ограничиваем стартовый запас лимита частоты кадров приоритета
	limits.prioLimitBurst = 3;
	// Ограничиваем пополнение лимита частоты кадров приоритета
	limits.prioLimitRate = 1;
	// Применяем лимиты безопасности сервера
	server->limits(limits);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	/**
	 * Выполняем поток кадров обновления приоритета
	 */
	for(size_t i = 0; i < 5; ++i){
		// Формируем полезную нагрузку кадра обновления приоритета
		std::string payload;
		// Дописываем идентификатор приоритизируемого потока
		payload.push_back(0x00);
		payload.push_back(0x00);
		payload.push_back(0x00);
		payload.push_back(static_cast <char> (1 + (2 * i)));
		// Дописываем значение поля приоритета
		payload += "u=3";
		// Формируем кадр обновления приоритета
		const std::string current = ::frame(0x10, 0x00, 0, payload);
		// Подаём кадр обновления приоритета серверу
		server->parse(current.data(), current.size());
	}
	// Проверяем что сервер зафиксировал ошибку уровня соединения
	ASSERT_EQ(server->status(), parser_t::status_t::ERROR);
	// Проверяем код ошибки уровня соединения
	ASSERT_EQ(server->error(), parser_http2_t::error_t::ENHANCE_YOUR_CALM);
	// Проверяем что функция обратного вызова ошибки вызвана
	ASSERT_TRUE(serverEvents.errorFired);
}

/**
 * @brief Метод проверки штатного потока кадров приоритета при лимитах по умолчанию
 *
 * @details Переустановка приоритетов на каждый загружаемый ресурс - нормальное
 *          поведение клиента и не должна обрываться защитой
 *
 */
TEST_F(ParserHttp2Fixture, PriorityBurstAllowedTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	/**
	 * Выполняем штатный поток кадров обновления приоритета
	 */
	for(size_t i = 0; i < 500; ++i){
		// Формируем полезную нагрузку кадра обновления приоритета
		std::string payload;
		// Дописываем идентификатор приоритизируемого потока
		payload.push_back(0x00);
		payload.push_back(0x00);
		payload.push_back(0x00);
		payload.push_back(0x01);
		// Дописываем значение поля приоритета
		payload += "u=5, i";
		// Формируем кадр обновления приоритета
		const std::string current = ::frame(0x10, 0x00, 0, payload);
		// Подаём кадр обновления приоритета серверу
		server->parse(current.data(), current.size());
	}
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем что ошибка уровня соединения не фиксировалась
	ASSERT_FALSE(serverEvents.errorFired);
}

/**
 * @brief Метод проверки блока заголовков на закрытом потоке (RFC 9113 §5.1)
 *
 * @details Это потоковая ошибка, а не ошибка соединения, но блок обязан быть
 *          декодирован - иначе динамическая таблица HPACK разъедется с кодером пира
 *
 */
TEST_F(ParserHttp2Fixture, HeadersOnClosedStreamTest){
	// Создаём объект парсера сервера (pull-модель: функция записи не установлена)
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t serverEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, serverEvents);
	// Отправляем preface сервера
	server->sendPreface();
	// Создаём объект кодера заголовков клиента
	h2::hpack::encoder_t encoder;
	// Буфер входящего потока клиента
	std::string input;
	// Дописываем magic-строку preface клиента
	input.append(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Дописываем SETTINGS клиента
	input += ::frame(0x04, 0x00, 0, "");
	// Формируем заголовки первого запроса
	std::vector <h2::hpack::field_t> first;
	// Дописываем псевдо-заголовки первого запроса
	first.emplace_back(":method", "GET");
	first.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	first.emplace_back(":authority", "example.com");
	first.emplace_back(":path", "/first");
	// Буфер закодированного блока первого запроса
	std::string block;
	// Кодируем блок первого запроса
	encoder.encode(first, block, false);
	// Дописываем кадр заголовков первого запроса
	input += ::frame(0x01, 0x04, 1, block);
	// Дописываем кадр сброса первого потока клиентом
	input += ::frame(0x03, 0x00, 1, std::string("\x00\x00\x00\x08", 4));
	// Подаём входящий поток клиента на разбор
	server->parse(input.data(), input.size());
	// Проверяем что первый поток закрыт
	ASSERT_EQ(serverEvents.closes.size(), 1u);
	// Освобождаем всю очередь исходящих данных
	server->consumePending(server->pending().size());
	// Формируем заголовки запроса на уже закрытом потоке
	std::vector <h2::hpack::field_t> closed;
	// Дописываем псевдо-заголовки запроса
	closed.emplace_back(":method", "GET");
	closed.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	closed.emplace_back(":authority", "example.com");
	closed.emplace_back(":path", "/closed");
	// Дописываем заголовок, попадающий в динамическую таблицу
	closed.emplace_back("x-marker", "value");
	// Очищаем буфер закодированного блока
	block.clear();
	// Кодируем блок запроса на закрытом потоке
	encoder.encode(closed, block, false);
	// Формируем кадр заголовков на закрытом потоке
	const std::string late = ::frame(0x01, 0x04, 1, block);
	// Подаём кадр на разбор
	server->parse(late.data(), late.size());
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем что ошибка уровня соединения не фиксировалась
	ASSERT_FALSE(serverEvents.errorFired);
	// Проверяем что сервер ответил сбросом потока
	ASSERT_FALSE(server->pending().empty());
	// Проверяем что отправлен именно кадр RST_STREAM
	ASSERT_EQ(static_cast <uint8_t> (server->pending()[3]), 0x03);
	// Проверяем код сброса потока (закрытый поток)
	ASSERT_EQ(static_cast <uint8_t> (server->pending()[12]), static_cast <uint8_t> (parser_http2_t::error_t::STREAM_CLOSED));
	// Освобождаем всю очередь исходящих данных
	server->consumePending(server->pending().size());
	// Формируем заголовки следующего запроса со ссылкой на запись динамической таблицы
	std::vector <h2::hpack::field_t> next;
	// Дописываем псевдо-заголовки следующего запроса
	next.emplace_back(":method", "GET");
	next.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	next.emplace_back(":authority", "example.com");
	next.emplace_back(":path", "/next");
	// Дописываем заголовок, который кодер передаст индексом
	next.emplace_back("x-marker", "value");
	// Очищаем буфер закодированного блока
	block.clear();
	// Кодируем блок следующего запроса
	encoder.encode(next, block, false);
	// Формируем кадр заголовков следующего запроса
	const std::string following = ::frame(0x01, 0x05, 3, block);
	// Подаём кадр на разбор
	server->parse(following.data(), following.size());
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем что следующий запрос доставлен
	ASSERT_FALSE(serverEvents.providers.empty());
	// Проверяем путь доставленного запроса
	ASSERT_EQ(serverEvents.uri, "/next");
	// Флаг наличия заголовка, переданного индексом
	bool hasMarker = false;
	/**
	 * Выполняем перебор всех доставленных заголовков
	 */
	for(const auto & item : serverEvents.headers){
		// Если получен заголовок, переданный индексом
		if((std::get <1> (item) == "x-marker") && (std::get <2> (item) == "value"))
			// Помечаем что заголовок разрешён по индексу
			hasMarker = true;
	}
	// Проверяем что заголовок разрешён по индексу - таблица HPACK осталась синхронной
	ASSERT_TRUE(hasMarker);
}

/**
 * @brief Метод проверки данных тела на зарезервированном потоке (RFC 9113 §5.1)
 *
 * @details Зарезервированный под push поток до блока заголовков тела не принимает,
 *          и это ошибка соединения: пир рассинхронизирован
 *
 */
TEST_F(ParserHttp2Fixture, DataOnReservedStreamRecvTest){
	// Создаём объект парсера сервера (pull-модель: функция записи не установлена)
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t serverEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, serverEvents);
	// Отправляем preface сервера
	server->sendPreface();
	// Создаём объект кодера заголовков клиента
	h2::hpack::encoder_t encoder;
	// Буфер входящего потока клиента
	std::string input;
	// Дописываем magic-строку preface клиента
	input.append(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Дописываем SETTINGS клиента
	input += ::frame(0x04, 0x00, 0, "");
	// Формируем заголовки запроса клиента
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовки запроса
	fields.emplace_back(":method", "GET");
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	fields.emplace_back(":path", "/");
	// Буфер закодированного блока заголовков
	std::string block;
	// Кодируем блок заголовков запроса
	encoder.encode(fields, block, false);
	// Дописываем кадр заголовков запроса
	input += ::frame(0x01, 0x04, 1, block);
	// Подаём входящий поток клиента на разбор
	server->parse(input.data(), input.size());
	// Формируем заголовки обещанного запроса
	std::vector <h2::hpack::field_t> promise;
	// Дописываем псевдо-заголовки обещанного запроса
	promise.emplace_back(":method", "GET");
	promise.emplace_back(":scheme", "https");
	promise.emplace_back(":path", "/push");
	promise.emplace_back(":authority", "example.com");
	// Отправляем анонс server push
	const uint32_t pushed = server->sendPushPromise(1, promise);
	// Проверяем что push-поток зарезервирован
	ASSERT_NE(pushed, 0u);
	// Формируем кадр тела на зарезервированном потоке
	const std::string data = ::frame(0x00, 0x00, pushed, "body");
	// Подаём кадр тела на разбор
	server->parse(data.data(), data.size());
	// Проверяем что зафиксирована ошибка уровня соединения
	ASSERT_EQ(server->status(), parser_t::status_t::ERROR);
	// Проверяем код ошибки уровня соединения
	ASSERT_EQ(server->error(), parser_http2_t::error_t::PROTOCOL_ERROR);
}

/**
 * @brief Метод проверки анонса параметра разрешения server push (RFC 9113 §6.5.2)
 *
 * @details Параметром распоряжается только клиент. Сервер отправлять его не вправе:
 *          значение 1 от сервера обязывает клиента оборвать соединение
 *
 */
TEST_F(ParserHttp2Fixture, EnablePushAnnouncementTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Отправляем preface сервера
	server->sendPreface();
	// Отправляем preface клиента
	client->sendPreface();
	/**
	 * @brief Функция поиска параметра в кадре SETTINGS
	 *
	 * @param output очередь исходящих данных парсера
	 * @param id     искомый идентификатор параметра
	 * @return       признак наличия параметра
	 *
	 */
	auto has = [](const std::string_view output, const uint16_t id) noexcept -> bool {
		// Текущая позиция разбора очереди
		size_t pos = 0;
		// Очередь клиента начинается с magic-строки preface, а не с кадра
		if((output.size() >= h2::proto::PREFACE.size()) && (output.compare(0, h2::proto::PREFACE.size(), h2::proto::PREFACE) == 0))
			// Пропускаем magic-строку preface
			pos = h2::proto::PREFACE.size();
		/**
		 * Выполняем перебор всех кадров очереди
		 */
		while((pos + 9) <= output.size()){
			// Извлекаем длину полезной нагрузки кадра
			const size_t length = (
				(static_cast <size_t> (static_cast <uint8_t> (output[pos])) << 16) |
				(static_cast <size_t> (static_cast <uint8_t> (output[pos + 1])) << 8) |
				static_cast <size_t> (static_cast <uint8_t> (output[pos + 2]))
			);
			// Если кадр целиком не поместился - прекращаем разбор
			if((pos + 9 + length) > output.size())
				// Прекращаем разбор очереди
				break;
			// Если получен кадр параметров соединения
			if(static_cast <uint8_t> (output[pos + 3]) == 0x04){
				/**
				 * Выполняем перебор всех параметров кадра
				 */
				for(size_t i = 0; (i + 6) <= length; i += 6){
					// Извлекаем идентификатор параметра
					const uint16_t current = static_cast <uint16_t> (
						(static_cast <uint16_t> (static_cast <uint8_t> (output[pos + 9 + i])) << 8) |
						static_cast <uint16_t> (static_cast <uint8_t> (output[pos + 10 + i]))
					);
					// Если параметр найден
					if(current == id)
						// Параметр присутствует
						return true;
				}
			}
			// Сдвигаем позицию за разобранный кадр
			pos += (9 + length);
		}
		// Параметр отсутствует
		return false;
	};
	// Проверяем что сервер параметр разрешения push не анонсирует
	ASSERT_FALSE(has(server->pending(), 0x02));
	// Проверяем что клиент параметр разрешения push анонсирует
	ASSERT_TRUE(has(client->pending(), 0x02));
}

/**
 * @brief Метод проверки отклонения параметра разрешения push от сервера
 *
 * @details Клиент обязан оборвать соединение, если сервер прислал
 *          SETTINGS_ENABLE_PUSH со значением, отличным от нуля (RFC 9113 §6.5.2)
 *
 */
TEST_F(ParserHttp2Fixture, ServerEnablePushRejectedTest){
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера
	events_t clientEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* client, clientEvents);
	// Отправляем preface клиента
	client->sendPreface();
	// Формируем полезную нагрузку SETTINGS сервера с разрешением push
	std::string payload;
	// Дописываем идентификатор параметра разрешения push
	payload.push_back(0x00);
	payload.push_back(0x02);
	// Дописываем значение параметра
	payload.push_back(0x00);
	payload.push_back(0x00);
	payload.push_back(0x00);
	payload.push_back(0x01);
	// Формируем кадр SETTINGS сервера
	const std::string settings = ::frame(0x04, 0x00, 0, payload);
	// Подаём кадр SETTINGS сервера на разбор
	client->parse(settings.data(), settings.size());
	// Проверяем что зафиксирована ошибка уровня соединения
	ASSERT_EQ(client->status(), parser_t::status_t::ERROR);
	// Проверяем код ошибки уровня соединения
	ASSERT_EQ(client->error(), parser_http2_t::error_t::PROTOCOL_ERROR);
	// Проверяем что функция обратного вызова ошибки вызвана
	ASSERT_TRUE(clientEvents.errorFired);
}

/**
 * @brief Метод проверки приёма параметра разрешения push сервером
 *
 * @details Клиент вправе анонсировать параметр в любом допустимом значении -
 *          сервер обязан его принять
 *
 */
TEST_F(ParserHttp2Fixture, ClientEnablePushAcceptedTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t serverEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, serverEvents);
	// Отправляем preface сервера
	server->sendPreface();
	// Буфер входящего потока клиента
	std::string input;
	// Дописываем magic-строку preface клиента
	input.append(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Формируем полезную нагрузку SETTINGS клиента с разрешением push
	std::string payload;
	// Дописываем идентификатор параметра разрешения push
	payload.push_back(0x00);
	payload.push_back(0x02);
	// Дописываем значение параметра
	payload.push_back(0x00);
	payload.push_back(0x00);
	payload.push_back(0x00);
	payload.push_back(0x01);
	// Дописываем кадр SETTINGS клиента
	input += ::frame(0x04, 0x00, 0, payload);
	// Подаём входящий поток клиента на разбор
	server->parse(input.data(), input.size());
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем что ошибка уровня соединения не фиксировалась
	ASSERT_FALSE(serverEvents.errorFired);
	// Проверяем что разрешение push от клиента принято
	ASSERT_EQ(server->remoteSettings().enablePush, 1u);
}

/**
 * @brief Метод проверки блока заголовков на потоке, завершённом END_STREAM
 *
 * @details В отличие от потока, оборванного RST_STREAM, здесь пир закрыл поток сам
 *          и знает об этом, поэтому блок заголовков на нём - ошибка соединения
 *          (RFC 9113 §5.1)
 *
 */
TEST_F(ParserHttp2Fixture, HeadersOnFinishedStreamTest){
	// Создаём объект парсера сервера (pull-модель: функция записи не установлена)
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t serverEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, serverEvents);
	// Устанавливаем функцию обратного вызова фазы приёма сообщения
	server->on(parser_http2_t::phase_callback_t([&](const uint32_t sid, const parser_t::phase_t phase, const parser_t::part_t part) noexcept -> bool {
		// Если приём запроса завершён полностью
		if((phase == parser_t::phase_t::END) && (part == parser_t::part_t::NONE)){
			// Формируем заголовки ответа сервера
			std::vector <h2::hpack::field_t> response;
			// Дописываем псевдо-заголовок статуса ответа
			response.emplace_back(":status", "200");
			// Отправляем ответ с завершением потока
			server->sendHeaders(sid, response, true);
		}
		// Продолжаем разбор
		return true;
	}));
	// Отправляем preface сервера
	server->sendPreface();
	// Создаём объект кодера заголовков клиента
	h2::hpack::encoder_t encoder;
	// Буфер входящего потока клиента
	std::string input;
	// Дописываем magic-строку preface клиента
	input.append(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Дописываем SETTINGS клиента
	input += ::frame(0x04, 0x00, 0, "");
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовки запроса
	fields.emplace_back(":method", "GET");
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	fields.emplace_back(":path", "/");
	// Буфер закодированного блока заголовков
	std::string block;
	// Кодируем блок заголовков запроса
	encoder.encode(fields, block, false);
	// Дописываем кадр заголовков запроса с завершением потока
	input += ::frame(0x01, 0x05, 1, block);
	// Подаём входящий поток клиента на разбор
	server->parse(input.data(), input.size());
	// Проверяем что обмен по потоку завершён
	ASSERT_EQ(serverEvents.closes.size(), 1u);
	// Очищаем буфер закодированного блока
	block.clear();
	// Кодируем повторный блок заголовков
	encoder.encode(fields, block, false);
	// Формируем кадр заголовков на завершённом потоке
	const std::string late = ::frame(0x01, 0x04, 1, block);
	// Подаём кадр на разбор
	server->parse(late.data(), late.size());
	// Проверяем что зафиксирована ошибка уровня соединения
	ASSERT_EQ(server->status(), parser_t::status_t::ERROR);
	// Проверяем код ошибки уровня соединения
	ASSERT_EQ(server->error(), parser_http2_t::error_t::STREAM_CLOSED);
}

/**
 * @brief Метод проверки замкнутой на себя зависимости потока (RFC 9113 §5.3.1)
 *
 * @details Приоритеты RFC 7540 признаны устаревшими и игнорируются, но поток,
 *          объявленный зависимым от самого себя, обязан быть отвергнут
 *
 */
TEST_F(ParserHttp2Fixture, SelfDependentStreamTest){
	// Создаём объект парсера сервера (pull-модель: функция записи не установлена)
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t serverEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, serverEvents);
	// Отправляем preface сервера
	server->sendPreface();
	// Создаём объект кодера заголовков клиента
	h2::hpack::encoder_t encoder;
	// Буфер входящего потока клиента
	std::string input;
	// Дописываем magic-строку preface клиента
	input.append(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Дописываем SETTINGS клиента
	input += ::frame(0x04, 0x00, 0, "");
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовки запроса
	fields.emplace_back(":method", "GET");
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	fields.emplace_back(":path", "/");
	// Буфер закодированного блока заголовков
	std::string block;
	// Кодируем блок заголовков запроса
	encoder.encode(fields, block, false);
	// Формируем полезную нагрузку с полями приоритета
	std::string payload;
	// Дописываем идентификатор потока зависимости (тот же поток)
	payload.push_back(0x00);
	payload.push_back(0x00);
	payload.push_back(0x00);
	payload.push_back(0x01);
	// Дописываем вес потока
	payload.push_back(0x10);
	// Дописываем блок заголовков
	payload += block;
	// Дописываем кадр заголовков с полями приоритета
	input += ::frame(0x01, 0x24, 1, payload);
	// Подаём входящий поток клиента на разбор
	server->parse(input.data(), input.size());
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем что заголовки приложению не доставлены
	ASSERT_TRUE(serverEvents.providers.empty());
	// Освобождаем очередь до кадра приоритета
	server->consumePending(server->pending().size());
	// Формируем полезную нагрузку кадра приоритета с зависимостью от себя
	std::string priority;
	// Дописываем идентификатор потока зависимости (тот же поток)
	priority.push_back(0x00);
	priority.push_back(0x00);
	priority.push_back(0x00);
	priority.push_back(0x03);
	// Дописываем вес потока
	priority.push_back(0x10);
	// Формируем кадр приоритета
	const std::string frame = ::frame(0x02, 0x00, 3, priority);
	// Подаём кадр приоритета на разбор
	server->parse(frame.data(), frame.size());
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем что отправлен кадр сброса потока
	ASSERT_FALSE(server->pending().empty());
	// Проверяем тип отправленного кадра
	ASSERT_EQ(static_cast <uint8_t> (server->pending()[3]), 0x03);
	// Проверяем код сброса потока
	ASSERT_EQ(static_cast <uint8_t> (server->pending()[12]), static_cast <uint8_t> (parser_http2_t::error_t::PROTOCOL_ERROR));
}

/**
 * @brief Метод проверки синхронности таблицы HPACK после отклонённого самозависимого потока
 *
 * @details Самозависимый поток отвергается потоковой ошибкой (RFC 9113 §5.3.1),
 *          но блок его заголовков обязан быть декодирован: кодер пира уже занёс
 *          литералы в свою динамическую таблицу и следующий блок сошлётся на них
 *          по индексу. Пропуск декодирования разъезжает таблицы и обрывает живое
 *          соединение ошибкой сжатия на следующем же запросе
 *
 */
TEST_F(ParserHttp2Fixture, SelfDependentStreamKeepsHpackSyncTest){
	// Создаём объект парсера сервера (pull-модель: функция записи не установлена)
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t serverEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, serverEvents);
	// Отправляем preface сервера
	server->sendPreface();
	// Создаём объект кодера заголовков клиента
	h2::hpack::encoder_t encoder;
	// Буфер входящего потока клиента
	std::string input;
	// Дописываем magic-строку preface клиента
	input.append(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Дописываем SETTINGS клиента
	input += ::frame(0x04, 0x00, 0, "");
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовки запроса
	fields.emplace_back(":method", "GET");
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	fields.emplace_back(":path", "/");
	// Дописываем заголовок, попадающий в динамическую таблицу кодера
	fields.emplace_back("x-audit", "self-dependent-stream-keeps-hpack-sync");
	// Буфер закодированного блока заголовков первого запроса
	std::string first;
	// Кодируем блок заголовков первого запроса
	encoder.encode(fields, first, false);
	// Формируем полезную нагрузку с полями приоритета
	std::string payload;
	// Дописываем идентификатор потока зависимости (тот же поток)
	payload.push_back(0x00);
	payload.push_back(0x00);
	payload.push_back(0x00);
	payload.push_back(0x01);
	// Дописываем вес потока
	payload.push_back(0x10);
	// Дописываем блок заголовков
	payload += first;
	// Дописываем кадр заголовков с полями приоритета
	input += ::frame(0x01, 0x24, 1, payload);
	// Подаём входящий поток клиента на разбор
	server->parse(input.data(), input.size());
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем что заголовки отклонённого потока приложению не доставлены
	ASSERT_TRUE(serverEvents.providers.empty());
	// Буфер закодированного блока заголовков второго запроса
	std::string second;
	// Кодируем тот же набор заголовков повторно
	encoder.encode(fields, second, false);
	/**
	 * Второй блок обязан выйти короче первого: кодер сослался на записи своей
	 * динамической таблицы по индексу. Без этого проверка синхронности таблиц
	 * прошла бы вхолостую - индексов в блоке просто не было бы
	 */
	ASSERT_LT(second.size(), first.size());
	// Формируем кадр заголовков второго запроса
	const std::string tail = ::frame(0x01, 0x05, 3, second);
	// Подаём кадр заголовков второго запроса на разбор
	server->parse(tail.data(), tail.size());
	// Проверяем что соединение осталось живо (таблица декодера синхронна кодеру пира)
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем что ошибка уровня соединения не зафиксирована
	ASSERT_FALSE(serverEvents.errorFired);
	// Проверяем что заголовки второго запроса доставлены приложению
	ASSERT_EQ(serverEvents.providers.size(), 1u);
	// Признак доставки заголовка, разобранного по индексу динамической таблицы
	bool indexed = false;
	// Выполняем перебор всех доставленных заголовков
	for(const auto & item : serverEvents.headers){
		// Если заголовок принадлежит второму потоку и разобран по индексу
		if((std::get <0> (item) == 3u) && (std::get <1> (item) == "x-audit"))
			// Сверяем значение заголовка с отправленным
			indexed = (std::get <2> (item) == "self-dependent-stream-keeps-hpack-sync");
	}
	// Проверяем что заголовок из динамической таблицы разобран верно
	ASSERT_TRUE(indexed);
}

/**
 * @brief Метод проверки кадра, пришедшего на отклонённый нами поток
 *
 * @details Поток, отклонённый нашим RST_STREAM, пир ещё не считает закрытым:
 *          кадры на нём были отправлены до того, как он получил сброс. Это
 *          потоковая ошибка (RFC 9113 §5.1), а не ошибка соединения
 *
 */
TEST_F(ParserHttp2Fixture, HeadersOnRefusedStreamTest){
	// Создаём объект парсера сервера (pull-модель: функция записи не установлена)
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t serverEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, serverEvents);
	// Отправляем preface сервера
	server->sendPreface();
	// Создаём объект кодера заголовков клиента
	h2::hpack::encoder_t encoder;
	// Буфер входящего потока клиента
	std::string input;
	// Дописываем magic-строку preface клиента
	input.append(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Дописываем SETTINGS клиента
	input += ::frame(0x04, 0x00, 0, "");
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовки запроса
	fields.emplace_back(":method", "GET");
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	fields.emplace_back(":path", "/");
	// Буфер закодированного блока заголовков
	std::string block;
	// Кодируем блок заголовков запроса
	encoder.encode(fields, block, false);
	/**
	 * Отклоняем поток самозависимостью и намеренно без END_STREAM: пир вправе
	 * продолжать слать в него кадры, пока не получит наш сброс
	 */
	std::string payload;
	// Дописываем идентификатор потока зависимости (тот же поток)
	payload.push_back(0x00);
	payload.push_back(0x00);
	payload.push_back(0x00);
	payload.push_back(0x01);
	// Дописываем вес потока
	payload.push_back(0x10);
	// Дописываем блок заголовков
	payload += block;
	// Дописываем кадр заголовков с полями приоритета (без END_STREAM)
	input += ::frame(0x01, 0x24, 1, payload);
	// Подаём входящий поток клиента на разбор
	server->parse(input.data(), input.size());
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Буфер закодированного блока заголовков второго кадра
	std::string second;
	// Кодируем второй блок заголовков того же потока
	encoder.encode(fields, second, false);
	// Формируем второй кадр заголовков на отклонённом потоке
	const std::string tail = ::frame(0x01, 0x05, 1, second);
	// Освобождаем накопленную очередь отправки
	server->consumePending(server->pending().size());
	// Подаём второй кадр заголовков на разбор
	server->parse(tail.data(), tail.size());
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем что ошибка уровня соединения не зафиксирована
	ASSERT_FALSE(serverEvents.errorFired);
	// Проверяем что заголовки приложению не доставлены
	ASSERT_TRUE(serverEvents.providers.empty());
	/**
	 * Повторный кадр сброса не отправляется: пир уже получил наш RST_STREAM,
	 * и кадры на закрытом им потоке обязаны быть просто проигнорированы (§5.1)
	 */
	ASSERT_TRUE(server->pending().empty());
}
/**
 * @brief Метод проверки тела, пришедшего на поток, сброшенный нами самими
 *
 * @details Кадры на потоке, оборванном нашим RST_STREAM, обязаны молча
 *          игнорироваться, а окно приёма соединения - пополняться на их длину:
 *          пир списал её со своего окна отправки ещё до того, как получил сброс
 *
 */
TEST_F(ParserHttp2Fixture, DataOnLocallyResetStreamTest){
	// Создаём объект парсера сервера (pull-модель: функция записи не установлена)
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t serverEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, serverEvents);
	// Отправляем preface сервера
	server->sendPreface();
	// Создаём объект кодера заголовков клиента
	h2::hpack::encoder_t encoder;
	// Буфер входящего потока клиента
	std::string input;
	// Дописываем magic-строку preface клиента
	input.append(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Дописываем SETTINGS клиента
	input += ::frame(0x04, 0x00, 0, "");
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовки запроса
	fields.emplace_back(":method", "POST");
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	fields.emplace_back(":path", "/upload");
	// Буфер закодированного блока заголовков
	std::string block;
	// Кодируем блок заголовков запроса
	encoder.encode(fields, block, false);
	// Дописываем кадр заголовков запроса без завершения потока
	input += ::frame(0x01, 0x04, 1, block);
	// Подаём входящий поток клиента на разбор
	server->parse(input.data(), input.size());
	// Проверяем что поток открыт
	ASSERT_FALSE(serverEvents.begins.empty());
	// Обрываем поток своим сбросом
	server->sendRstStream(1, parser_http2_t::error_t::CANCEL);
	// Освобождаем всю очередь исходящих данных
	server->consumePending(server->pending().size());
	// Формируем кадр тела на сброшенном нами потоке
	const std::string late = ::frame(0x00, 0x00, 1, std::string(64, 'x'));
	// Подаём кадр тела на разбор
	server->parse(late.data(), late.size());
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем что ошибка уровня соединения не зафиксирована
	ASSERT_FALSE(serverEvents.errorFired);
	// Проверяем что тело приложению не доставлено
	ASSERT_TRUE(serverEvents.bodies.empty());
	/**
	 * Повторный кадр сброса не отправляется, а вот пополнение окна приёма
	 * соединения уйти обязано: принятые байты списаны с окна и без возврата
	 * оно исчерпалось бы на потоках, к сбросу отношения не имеющих
	 */
	if(!server->pending().empty())
		// Проверяем что отправлен именно кадр WINDOW_UPDATE
		ASSERT_EQ(static_cast <uint8_t> (server->pending()[3]), 0x08);
}
/**
 * @brief Метод проверки запоздалого ответа на поток, сброшенный нами самими
 *
 * @details Учёт оборванных потоков обязан работать в обе стороны: клиент,
 *          сбросивший собственный запрос, получает ответ сервера, который тот
 *          отправил до сброса. Инициатор потока роли не играет (RFC 9113 §5.1)
 *
 */
TEST_F(ParserHttp2Fixture, HeadersOnLocallyResetStreamTest){
	// Создаём объект парсера клиента (pull-модель: функция записи не установлена)
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера
	events_t clientEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* client, clientEvents);
	// Отправляем preface клиента
	client->sendPreface();
	// Формируем SETTINGS сервера
	const std::string settings = ::frame(0x04, 0x00, 0, "");
	// Подаём SETTINGS сервера на разбор
	client->parse(settings.data(), settings.size());
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовки запроса
	fields.emplace_back(":method", "GET");
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	fields.emplace_back(":path", "/");
	// Отправляем блок заголовков запроса
	client->sendHeaders(sid, fields, true);
	// Обрываем собственный поток своим сбросом
	client->sendRstStream(sid, parser_http2_t::error_t::CANCEL);
	// Создаём объект кодера заголовков сервера
	h2::hpack::encoder_t encoder;
	// Формируем заголовки ответа
	std::vector <h2::hpack::field_t> response;
	// Дописываем псевдо-заголовок статуса ответа
	response.emplace_back(":status", "200");
	// Буфер закодированного блока заголовков ответа
	std::string block;
	// Кодируем блок заголовков ответа
	encoder.encode(response, block, false);
	// Формируем запоздалый ответ сервера на сброшенный нами поток
	const std::string tail = ::frame(0x01, 0x05, sid, block);
	// Освобождаем накопленную очередь отправки
	client->consumePending(client->pending().size());
	// Подаём запоздалый ответ на разбор
	client->parse(tail.data(), tail.size());
	// Проверяем что соединение осталось живо
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
	// Проверяем что ошибка уровня соединения не зафиксирована
	ASSERT_FALSE(clientEvents.errorFired);
	// Проверяем что ответ приложению не доставлен
	ASSERT_TRUE(clientEvents.providers.empty());
	/**
	 * Повторный кадр сброса не отправляется: сервер уже получил наш RST_STREAM,
	 * и кадры на закрытом им потоке обязаны быть просто проигнорированы (§5.1)
	 */
	ASSERT_TRUE(client->pending().empty());
}
/**
 * @brief Метод проверки запоминания нескольких оборванных сбросом потоков
 *
 * @details Один запомненный идентификатор вытеснялся бы следующим сбросом,
 *          пока кадры предыдущего потока ещё в сети: под нагрузкой сбросы
 *          идут подряд, поэтому помнить надо все недавние
 *
 */
TEST_F(ParserHttp2Fixture, MultipleResetStreamsRememberedTest){
	// Создаём объект парсера клиента (pull-модель: функция записи не установлена)
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера
	events_t clientEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* client, clientEvents);
	// Отправляем preface клиента
	client->sendPreface();
	// Формируем SETTINGS сервера
	const std::string settings = ::frame(0x04, 0x00, 0, "");
	// Подаём SETTINGS сервера на разбор
	client->parse(settings.data(), settings.size());
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовки запроса
	fields.emplace_back(":method", "GET");
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	fields.emplace_back(":path", "/");
	// Выделяем идентификатор первого потока клиента
	const uint32_t first = client->nextStreamId();
	// Отправляем блок заголовков первого запроса
	client->sendHeaders(first, fields, true);
	// Обрываем первый поток своим сбросом
	client->sendRstStream(first, parser_http2_t::error_t::CANCEL);
	// Выделяем идентификатор второго потока клиента
	const uint32_t second = client->nextStreamId();
	// Отправляем блок заголовков второго запроса
	client->sendHeaders(second, fields, true);
	// Обрываем второй поток своим сбросом
	client->sendRstStream(second, parser_http2_t::error_t::CANCEL);
	// Создаём объект кодера заголовков сервера
	h2::hpack::encoder_t encoder;
	// Формируем заголовки ответа
	std::vector <h2::hpack::field_t> response;
	// Дописываем псевдо-заголовок статуса ответа
	response.emplace_back(":status", "200");
	// Буфер закодированного блока заголовков ответа
	std::string block;
	// Кодируем блок заголовков ответа
	encoder.encode(response, block, false);
	// Формируем запоздалый ответ сервера на ПЕРВЫЙ сброшенный поток
	const std::string tail = ::frame(0x01, 0x05, first, block);
	// Освобождаем накопленную очередь отправки
	client->consumePending(client->pending().size());
	// Подаём запоздалый ответ на разбор
	client->parse(tail.data(), tail.size());
	// Проверяем что соединение осталось живо
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
	// Проверяем что ошибка уровня соединения не зафиксирована
	ASSERT_FALSE(clientEvents.errorFired);
}
/**
 * @brief Метод проверки лимита частоты подтверждений PING
 *
 * @details Подтверждение ответа не требует и потому не попадает ни под какой
 *          другой учёт, но разбор каждого кадра стоит нам работы, а пиру - ничего
 *
 */
TEST_F(ParserHttp2Fixture, PingAckFloodTest){
	// Создаём объект парсера сервера (pull-модель: функция записи не установлена)
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t serverEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, serverEvents);
	// Отправляем preface сервера
	server->sendPreface();
	// Буфер входящего потока клиента
	std::string input;
	// Дописываем magic-строку preface клиента
	input.append(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Дописываем SETTINGS клиента
	input += ::frame(0x04, 0x00, 0, "");
	// Подаём входящий поток клиента на разбор
	server->parse(input.data(), input.size());
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Формируем подтверждение PING с произвольными опорными данными
	const std::string ack = ::frame(0x06, 0x01, 0, std::string(8, '\x00'));
	// Буфер потока подтверждений
	std::string flood;
	/**
	 * Выполняем сборку потока подтверждений заведомо сверх стартового запаса
	 * лимита частоты управляющих кадров
	 */
	for(size_t i = 0; i < (parser_http2_t::CTRL_LIMIT_BURST + 16); i++)
		// Дописываем очередное подтверждение PING
		flood += ack;
	// Подаём поток подтверждений на разбор
	server->parse(flood.data(), flood.size());
	// Проверяем что зафиксирована ошибка уровня соединения
	ASSERT_TRUE(serverEvents.errorFired);
	// Проверяем код ошибки уровня соединения
	ASSERT_EQ(serverEvents.errorCode, parser_http2_t::error_t::ENHANCE_YOUR_CALM);
}
/**
 * @brief Метод проверки отклонения подтверждения SETTINGS, которого мы не отправляли
 *
 * @details ACK на неотправленный SETTINGS - ошибка соединения (RFC 9113 §6.5.3).
 *          Подтверждение не несёт параметров и потому не попадает ни под какой
 *          другой учёт: без счётчика неподтверждённых отправок пустые ACK бесплатны
 *
 */
TEST_F(ParserHttp2Fixture, UnexpectedSettingsAckTest){
	// Создаём объект парсера сервера (свой SETTINGS намеренно не отправляем)
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t serverEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, serverEvents);
	// Отправляем клиентский preface
	server->parse(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Формируем пустой кадр SETTINGS с флагом подтверждения
	const std::string ack = ::frame(0x04, 0x01, 0, "");
	// Подаём подтверждение на разбор
	server->parse(ack.data(), ack.size());
	// Проверяем что зафиксирована ошибка уровня соединения
	ASSERT_TRUE(serverEvents.errorFired);
	// Проверяем код ошибки уровня соединения
	ASSERT_EQ(serverEvents.errorCode, parser_http2_t::error_t::PROTOCOL_ERROR);
}

/**
 * @brief Метод проверки отклонения повторного подтверждения одного SETTINGS
 *
 * @details Каждому отправленному SETTINGS соответствует ровно одно подтверждение
 *          (RFC 9113 §6.5.3): второе - ошибка соединения
 *
 */
TEST_F(ParserHttp2Fixture, DoubleSettingsAckTest){
	// Создаём объект парсера сервера (pull-модель: функция записи не установлена)
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t serverEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, serverEvents);
	// Отправляем preface сервера (один SETTINGS ждёт подтверждения)
	server->sendPreface();
	// Проверяем что подтверждения нашего SETTINGS ещё нет
	ASSERT_FALSE(server->isSettingsAcked());
	// Буфер входящего потока клиента
	std::string input;
	// Дописываем magic-строку preface клиента
	input.append(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Дописываем SETTINGS клиента
	input += ::frame(0x04, 0x00, 0, "");
	// Дописываем подтверждение нашего SETTINGS
	input += ::frame(0x04, 0x01, 0, "");
	// Подаём входящий поток клиента на разбор
	server->parse(input.data(), input.size());
	// Проверяем что подтверждение принято
	ASSERT_TRUE(server->isSettingsAcked());
	// Проверяем что ошибка уровня соединения не зафиксирована
	ASSERT_FALSE(serverEvents.errorFired);
	// Формируем повторное подтверждение того же SETTINGS
	const std::string repeat = ::frame(0x04, 0x01, 0, "");
	// Подаём повторное подтверждение на разбор
	server->parse(repeat.data(), repeat.size());
	// Проверяем что зафиксирована ошибка уровня соединения
	ASSERT_TRUE(serverEvents.errorFired);
	// Проверяем код ошибки уровня соединения
	ASSERT_EQ(serverEvents.errorCode, parser_http2_t::error_t::PROTOCOL_ERROR);
}

/**
 * @brief Метод проверки снятия флага подтверждения при повторной отправке SETTINGS
 *
 * @details Новые параметры вступают в силу для пира только после его подтверждения,
 *          поэтому до него isSettingsAcked() обязан отвечать отрицательно - иначе
 *          таймер SETTINGS_TIMEOUT сторожил бы уже неактуальную отправку
 *
 */
TEST_F(ParserHttp2Fixture, SettingsAckResetOnResendTest){
	// Создаём объект парсера сервера (pull-модель: функция записи не установлена)
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t serverEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, serverEvents);
	// Отправляем preface сервера
	server->sendPreface();
	// Буфер входящего потока клиента
	std::string input;
	// Дописываем magic-строку preface клиента
	input.append(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Дописываем SETTINGS клиента
	input += ::frame(0x04, 0x00, 0, "");
	// Дописываем подтверждение нашего SETTINGS
	input += ::frame(0x04, 0x01, 0, "");
	// Подаём входящий поток клиента на разбор
	server->parse(input.data(), input.size());
	// Проверяем что подтверждение принято
	ASSERT_TRUE(server->isSettingsAcked());
	// Отправляем свой SETTINGS повторно
	server->sendSettings();
	// Проверяем что флаг подтверждения снят до подтверждения новой отправки
	ASSERT_FALSE(server->isSettingsAcked());
	// Формируем подтверждение повторной отправки
	const std::string ack = ::frame(0x04, 0x01, 0, "");
	// Подаём подтверждение на разбор
	server->parse(ack.data(), ack.size());
	// Проверяем что подтверждение повторной отправки принято
	ASSERT_TRUE(server->isSettingsAcked());
	// Проверяем что ошибка уровня соединения не зафиксирована
	ASSERT_FALSE(serverEvents.errorFired);
}

/**
 * @brief Метод проверки подтверждения нескольких неподтверждённых SETTINGS
 *
 * @details Обвязка вправе отправить SETTINGS дважды подряд, не дожидаясь
 *          подтверждения первого. Подтверждённым наш SETTINGS считается только
 *          когда неподтверждённых отправок не осталось: иначе таймер
 *          SETTINGS_TIMEOUT перестал бы сторожить вторую отправку по первому ACK
 *
 */
TEST_F(ParserHttp2Fixture, PendingSettingsAckCountTest){
	// Создаём объект парсера сервера (pull-модель: функция записи не установлена)
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t serverEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, serverEvents);
	// Отправляем preface сервера (первый SETTINGS ждёт подтверждения)
	server->sendPreface();
	// Отправляем свой SETTINGS повторно, не дожидаясь подтверждения первого
	server->sendSettings();
	// Буфер входящего потока клиента
	std::string input;
	// Дописываем magic-строку preface клиента
	input.append(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Дописываем SETTINGS клиента
	input += ::frame(0x04, 0x00, 0, "");
	// Дописываем подтверждение первой отправки
	input += ::frame(0x04, 0x01, 0, "");
	// Подаём входящий поток клиента на разбор
	server->parse(input.data(), input.size());
	// Проверяем что ошибка уровня соединения не зафиксирована
	ASSERT_FALSE(serverEvents.errorFired);
	// Проверяем что вторая отправка подтверждённой ещё не считается
	ASSERT_FALSE(server->isSettingsAcked());
	// Формируем подтверждение второй отправки
	const std::string ack = ::frame(0x04, 0x01, 0, "");
	// Подаём подтверждение второй отправки на разбор
	server->parse(ack.data(), ack.size());
	// Проверяем что теперь подтверждены обе отправки
	ASSERT_TRUE(server->isSettingsAcked());
	// Формируем лишнее подтверждение
	const std::string extra = ::frame(0x04, 0x01, 0, "");
	// Подаём лишнее подтверждение на разбор
	server->parse(extra.data(), extra.size());
	// Проверяем что лишнее подтверждение отвергнуто ошибкой уровня соединения
	ASSERT_TRUE(serverEvents.errorFired);
	// Проверяем код ошибки уровня соединения
	ASSERT_EQ(serverEvents.errorCode, parser_http2_t::error_t::PROTOCOL_ERROR);
}

/**
 * @brief Метод проверки запрета отправки заголовков после завершения потока
 *
 * @details После отправленного END_STREAM наша половина потока закрыта
 *          (RFC 9113 §5.1) и слать в неё нечего: блок заголовков в сеть не уходит
 *
 */
TEST_F(ParserHttp2Fixture, HeadersAfterLocalEndStreamTest){
	// Создаём объект парсера клиента (pull-модель: функция записи не установлена)
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера
	events_t clientEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* client, clientEvents);
	// Отправляем preface клиента
	client->sendPreface();
	// Освобождаем очередь отправки до блока заголовков
	client->consumePending(client->pending().size());
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовки запроса
	fields.emplace_back(":method", "GET");
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	fields.emplace_back(":path", "/");
	// Отправляем блок заголовков с завершением потока
	client->sendHeaders(sid, fields, true);
	// Проверяем что блок заголовков поставлен в очередь отправки
	ASSERT_FALSE(client->pending().empty());
	// Освобождаем очередь отправки
	client->consumePending(client->pending().size());
	// Отправляем блок заголовков в уже завершённый нами поток
	client->sendHeaders(sid, fields, false);
	// Проверяем что в сеть ничего не ушло
	ASSERT_TRUE(client->pending().empty());
}

/**
 * @brief Метод проверки кадра приоритета некорректной длины на закрытом потоке
 *
 * @details Кадр приоритета допустим в любом состоянии потока, поэтому ответ
 *          на некорректную длину не зависит от того, существует ли поток
 *          (RFC 9113 §6.3)
 *
 */
TEST_F(ParserHttp2Fixture, PriorityBadLengthUnknownStreamTest){
	// Создаём объект парсера сервера (pull-модель: функция записи не установлена)
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t serverEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, serverEvents);
	// Отправляем preface сервера
	server->sendPreface();
	// Буфер входящего потока клиента
	std::string input;
	// Дописываем magic-строку preface клиента
	input.append(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Дописываем SETTINGS клиента
	input += ::frame(0x04, 0x00, 0, "");
	// Подаём входящий поток клиента на разбор
	server->parse(input.data(), input.size());
	// Освобождаем всю очередь исходящих данных
	server->consumePending(server->pending().size());
	// Формируем кадр приоритета недопустимой длины на неизвестном потоке
	const std::string frame = ::frame(0x02, 0x00, 5, std::string(4, '\0'));
	// Подаём кадр приоритета на разбор
	server->parse(frame.data(), frame.size());
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем что отправлен кадр сброса потока
	ASSERT_FALSE(server->pending().empty());
	// Проверяем тип отправленного кадра
	ASSERT_EQ(static_cast <uint8_t> (server->pending()[3]), 0x03);
	// Проверяем код сброса потока
	ASSERT_EQ(static_cast <uint8_t> (server->pending()[12]), static_cast <uint8_t> (parser_http2_t::error_t::FRAME_SIZE_ERROR));
}

/**
 * @brief Метод проверки переполнения окна отправки потока (RFC 9113 §6.9.1)
 *
 * @details Переполнение окна потока обрывает только этот поток, тогда как
 *          переполнение окна соединения завершает соединение
 *
 */
TEST_F(ParserHttp2Fixture, StreamWindowOverflowTest){
	// Создаём объект парсера сервера (pull-модель: функция записи не установлена)
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t serverEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, serverEvents);
	// Отправляем preface сервера
	server->sendPreface();
	// Создаём объект кодера заголовков клиента
	h2::hpack::encoder_t encoder;
	// Буфер входящего потока клиента
	std::string input;
	// Дописываем magic-строку preface клиента
	input.append(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Дописываем SETTINGS клиента
	input += ::frame(0x04, 0x00, 0, "");
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовки запроса
	fields.emplace_back(":method", "GET");
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	fields.emplace_back(":path", "/");
	// Буфер закодированного блока заголовков
	std::string block;
	// Кодируем блок заголовков запроса
	encoder.encode(fields, block, false);
	// Дописываем кадр заголовков запроса (поток остаётся открытым)
	input += ::frame(0x01, 0x04, 1, block);
	// Подаём входящий поток клиента на разбор
	server->parse(input.data(), input.size());
	// Освобождаем всю очередь исходящих данных
	server->consumePending(server->pending().size());
	// Формируем инкремент, переполняющий окно потока
	std::string payload;
	// Дописываем максимально возможный инкремент окна
	payload.push_back(0x7F);
	payload.push_back(0xFF);
	payload.push_back(0xFF);
	payload.push_back(0xFF);
	// Формируем кадр обновления окна потока
	const std::string window = ::frame(0x08, 0x00, 1, payload);
	// Подаём кадр обновления окна на разбор
	server->parse(window.data(), window.size());
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем что поток сброшен
	ASSERT_EQ(serverEvents.closes.size(), 1u);
	// Проверяем код сброса потока
	ASSERT_EQ(serverEvents.closes.front().second, parser_http2_t::error_t::FLOW_CONTROL_ERROR);
	// Проверяем что отправлен кадр сброса потока
	ASSERT_FALSE(server->pending().empty());
	// Проверяем тип отправленного кадра
	ASSERT_EQ(static_cast <uint8_t> (server->pending()[3]), 0x03);
}

/**
 * @brief Метод проверки расширенного метода CONNECT (RFC 8441)
 *
 */
TEST_F(ParserHttp2Fixture, ExtendedConnectTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Получаем параметры SETTINGS сервера
	auto settings = server->settings();
	// Разрешаем расширенный метод CONNECT
	settings.enableConnectProtocol = 1;
	// Применяем параметры SETTINGS сервера
	server->settings(settings);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Проверяем что клиент получил разрешение на расширенный CONNECT
	ASSERT_EQ(client->remoteSettings().enableConnectProtocol, 1u);
	// Формируем провайдер запроса расширенного CONNECT
	auto request = std::make_unique <request_t> (version_t::HTTP2, method_t::CONNECT, "/chat");
	// Устанавливаем протокол поднимаемого туннеля
	request->protocol = "websocket";
	// Формируем контейнер заголовков запроса
	headers_t headers(std::move(request));
	// Дописываем заголовок авторитета запроса
	headers.emplace("Host", "example.com");
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Отправляем запрос расширенного CONNECT (туннель остаётся открытым)
	client->sendHeaders(sid, headers, false);
	// Проверяем что запрос доставлен серверу
	ASSERT_FALSE(serverEvents.providers.empty());
	// Проверяем что метод запроса распознан как CONNECT
	ASSERT_EQ(serverEvents.method, method_t::CONNECT);
	// Проверяем что путь запроса доставлен (расширенный CONNECT его требует)
	ASSERT_EQ(serverEvents.uri, "/chat");
	// Проверяем что соединение живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Флаг наличия псевдо-заголовка протокола
	bool hasProtocol = false;
	/**
	 * Выполняем перебор всех доставленных серверу заголовков
	 */
	for(const auto & item : serverEvents.headers){
		// Если получен псевдо-заголовок протокола туннеля
		if(std::get <1> (item) == ":protocol"){
			// Помечаем что псевдо-заголовок получен
			hasProtocol = true;
			// Проверяем значение протокола туннеля
			ASSERT_EQ(std::get <2> (item), "websocket");
		}
	}
	// Проверяем что псевдо-заголовок протокола доставлен
	ASSERT_TRUE(hasProtocol);
}

/**
 * @brief Метод проверки отказа от отправки расширенного CONNECT без разрешения пира
 *
 * @details Клиент не вправе отправлять псевдо-заголовок [:protocol], пока сервер
 *          не анонсировал SETTINGS_ENABLE_CONNECT_PROTOCOL (RFC 8441 §3)
 *
 */
TEST_F(ParserHttp2Fixture, ExtendedConnectNotAnnouncedTest){
	// Создаём объект парсера сервера (расширенный CONNECT не разрешён)
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Проверяем что расширенный CONNECT сервером не анонсирован
	ASSERT_EQ(client->remoteSettings().enableConnectProtocol, 0u);
	// Формируем провайдер запроса расширенного CONNECT
	auto request = std::make_unique <request_t> (version_t::HTTP2, method_t::CONNECT, "/chat");
	// Устанавливаем протокол поднимаемого туннеля
	request->protocol = "websocket";
	// Формируем контейнер заголовков запроса
	headers_t headers(std::move(request));
	// Дописываем заголовок авторитета запроса
	headers.emplace("Host", "example.com");
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Пытаемся отправить запрос расширенного CONNECT
	client->sendHeaders(sid, headers, false);
	// Проверяем что запрос не отправлен (поток на сервере не открыт)
	ASSERT_TRUE(serverEvents.begins.empty());
	// Проверяем что заголовки серверу не доставлены
	ASSERT_TRUE(serverEvents.providers.empty());
	// Проверяем что соединение клиента живо
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
	// Проверяем что соединение сервера живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки отправки блока заголовков сверх лимита списка пира
 *
 * @details SETTINGS_MAX_HEADER_LIST_SIZE носит рекомендательный характер
 *          (RFC 9113 §6.5.2): отправку не блокируем, но пир вправе отвергнуть
 *          такой блок - именно это и должно быть видно приложению
 *
 */
TEST_F(ParserHttp2Fixture, PeerHeaderListLimitTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Получаем параметры SETTINGS сервера
	auto settings = server->settings();
	// Анонсируем строгий лимит списка заголовков
	settings.maxHeaderListSize = 200;
	// Применяем параметры SETTINGS сервера
	server->settings(settings);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Проверяем что клиент принял анонсированный сервером лимит
	ASSERT_EQ(client->remoteSettings().maxHeaderListSize, 200u);
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Дописываем заголовок, выводящий список за анонсированный лимит
	fields.emplace_back("x-large", std::string(512, 'v'));
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Отправляем запрос с завершением потока
	client->sendHeaders(sid, fields, true);
	// Проверяем что отправка не заблокирована - поток на сервере открыт
	ASSERT_EQ(serverEvents.begins.size(), 1u);
	// Проверяем что сервер отверг блок сверх собственного лимита
	ASSERT_TRUE(serverEvents.providers.empty());
	// Проверяем что поток сброшен
	ASSERT_EQ(serverEvents.closes.size(), 1u);
	// Проверяем код сброса потока
	ASSERT_EQ(serverEvents.closes.front().second, parser_http2_t::error_t::ENHANCE_YOUR_CALM);
	/**
	 * Проверяем что соединение осталось живо: раздутые заголовки одного сообщения
	 * не вправе уносить с собой остальные потоки соединения
	 */
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем что клиент не получил GOAWAY
	ASSERT_FALSE(clientEvents.goawayFired);
	// Формируем заголовки следующего запроса
	std::vector <h2::hpack::field_t> next;
	// Дописываем псевдо-заголовок метода запроса
	next.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	next.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	next.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	next.emplace_back(":path", "/next");
	// Выделяем идентификатор следующего потока клиента
	const uint32_t following = client->nextStreamId();
	// Отправляем следующий запрос по тому же соединению
	client->sendHeaders(following, next, true);
	// Проверяем что следующий запрос доставлен - состояние HPACK не разъехалось
	ASSERT_FALSE(serverEvents.providers.empty());
	// Проверяем путь доставленного запроса
	ASSERT_EQ(serverEvents.uri, "/next");
}

/**
 * @brief Метод проверки отклонения расширенного CONNECT без разрешения сервера (RFC 8441 §3)
 *
 */
TEST_F(ParserHttp2Fixture, ExtendedConnectDeniedTest){
	// Создаём объект парсера сервера (расширенный CONNECT не разрешён)
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Проверяем что расширенный CONNECT сервером не анонсирован
	ASSERT_EQ(client->remoteSettings().enableConnectProtocol, 0u);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса расширенного CONNECT вручную
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "CONNECT");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/chat");
	// Дописываем псевдо-заголовок авторитета запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок протокола туннеля
	fields.emplace_back(":protocol", "websocket");
	// Отправляем запрос расширенного CONNECT
	client->sendHeaders(sid, fields, false);
	// Проверяем что запрос отклонён как малформированный
	ASSERT_TRUE(serverEvents.providers.empty());
	// Проверяем что поток сброшен
	ASSERT_EQ(serverEvents.closes.size(), 1u);
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки отклонения CONNECT с пустым авторитетом (RFC 9113 §8.5)
 *
 */
TEST_F(ParserHttp2Fixture, ConnectEmptyAuthorityTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса CONNECT вручную
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "CONNECT");
	// Дописываем псевдо-заголовок авторитета запроса с пустым значением
	fields.emplace_back(":authority", "");
	// Отправляем запрос туннеля без адресата
	client->sendHeaders(sid, fields, false);
	// Проверяем что запрос отклонён как малформированный
	ASSERT_TRUE(serverEvents.providers.empty());
	// Проверяем что поток сброшен
	ASSERT_EQ(serverEvents.closes.size(), 1u);
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки запрещённых заголовков в секции трейлеров (RFC 9110 §6.5.1)
 *
 */
TEST_F(ParserHttp2Fixture, ForbiddenTrailerTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "POST");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/upload");
	// Отправляем заголовки запроса (тело последует)
	client->sendHeaders(sid, fields, false);
	// Формируем тело запроса
	const std::string body(16, 'x');
	// Отправляем тело без завершения потока (завершат трейлеры)
	client->sendData(sid, body.data(), body.size(), false);
	// Формируем секцию трейлеров с запрещённым в ней заголовком
	std::vector <h2::hpack::field_t> trailers;
	// Дописываем запрещённый в трейлерах заголовок
	trailers.emplace_back("content-length", "16");
	// Отправляем трейлеры с завершением потока
	client->sendHeaders(sid, trailers, true);
	// Проверяем что поток сброшен как малформированный
	ASSERT_EQ(serverEvents.closes.size(), 1u);
	// Проверяем код сброса потока
	ASSERT_EQ(serverEvents.closes.front().second, parser_http2_t::error_t::PROTOCOL_ERROR);
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки полноты списка запрещённых в трейлерах полей (RFC 9110 §6.5.1)
 *
 * @details RFC перечисляет категории, а не поля: кадрирование, маршрутизация,
 *          модификаторы и условные поля запроса, аутентификация, управляющие
 *          данные ответа, состояние сессии. Проверяется по представителю каждой
 *          категории, а заодно и обратное: в обычном блоке заголовков то же поле
 *          проходит - запрет принадлежит секции трейлеров, а не самому полю
 *
 */
TEST_F(ParserHttp2Fixture, ForbiddenTrailerCategoriesTest){
	/**
	 * Таблица проверяемых полей: представитель категории и признак запрета
	 * в секции трейлеров
	 */
	const std::vector <std::pair <const char *, bool>> probes = {
		{"age", true},                // управляющие данные ответа
		{"authorization", true},      // поле аутентификации запроса
		{"cookie", true},             // состояние сессии
		{"content-type", true},       // описание содержимого
		{"cache-control", true},      // управление кэшированием
		{"expect", true},             // ожидание промежуточного ответа
		{"if-match", true},           // условные поля запроса
		{"location", true},           // поле перенаправления ответа
		{"max-forwards", true},       // ограничение промежуточных узлов
		{"pragma", true},             // совместимость с HTTP/1.0
		{"proxy-authenticate", true}, // аутентификация на прокси
		{"range", true},              // запрос диапазона
		{"trailer", true},            // объявление трейлеров
		{"if-modified-since", true},  // условные поля запроса
		{"date", true},               // управляющие данные ответа
		{"set-cookie", true},         // состояние сессии
		{"www-authenticate", true},   // запрос аутентификации ответа
		{"vary", true},               // управляющие данные ответа
		{"x-checksum", false}         // поле без определённой семантики - разрешено
	};
	/**
	 * Выполняем перебор всех проверяемых полей
	 */
	for(const auto & probe : probes){
		/**
		 * Проверяем обе секции: в трейлерах поле обязано быть отвергнуто,
		 * а в обычном блоке заголовков - принято
		 */
		for(int variant = 0; variant < 2; ++variant){
			// Создаём объект парсера сервера
			auto server = this->make(direct_t::REQUEST);
			// Создаём объект парсера клиента
			auto client = this->make(direct_t::RESPONSE);
			// Создаём объекты сборщиков событий парсеров
			events_t serverEvents, clientEvents;
			// Подписываем сборщик событий сервера
			this->attach(* server, serverEvents);
			// Подписываем сборщик событий клиента
			this->attach(* client, clientEvents);
			// Соединяем парсеры каналами записи
			this->connect(* client, * server);
			// Выполняем рукопожатие соединения
			this->handshake(* client, * server);
			// Выделяем идентификатор нового потока клиента
			const uint32_t sid = client->nextStreamId();
			// Формируем заголовки запроса
			std::vector <h2::hpack::field_t> fields;
			// Дописываем псевдо-заголовок метода запроса
			fields.emplace_back(":method", "POST");
			// Дописываем псевдо-заголовок схемы запроса
			fields.emplace_back(":scheme", "https");
			// Дописываем псевдо-заголовок адресата запроса
			fields.emplace_back(":authority", "example.com");
			// Дописываем псевдо-заголовок пути запроса
			fields.emplace_back(":path", "/upload");
			// Если проверяется обычный блок заголовков - кладём поле в него
			if(variant == 1)
				// Дописываем проверяемое поле в блок заголовков запроса
				fields.emplace_back(probe.first, "value");
			// Отправляем заголовки запроса (тело последует)
			client->sendHeaders(sid, fields, false);
			// Формируем тело запроса
			const std::string body(16, 'x');
			// Отправляем тело без завершения потока (завершат трейлеры)
			client->sendData(sid, body.data(), body.size(), false);
			// Формируем секцию трейлеров
			std::vector <h2::hpack::field_t> trailers;
			// Дописываем в трейлеры проверяемое поле либо заведомо разрешённое
			trailers.emplace_back(((variant == 0) ? probe.first : "x-trailer"), "value");
			// Отправляем трейлеры с завершением потока
			client->sendHeaders(sid, trailers, true);
			// Признак ожидаемого отказа: запрещённое поле только в секции трейлеров
			const bool rejected = (probe.second && (variant == 0));
			// Если поток обязан быть сброшен как малформированный
			if(rejected){
				// Проверяем что поток сброшен
				ASSERT_EQ(serverEvents.closes.size(), 1u) << "field: " << probe.first << ", variant: " << variant;
				// Проверяем код сброса потока
				ASSERT_EQ(serverEvents.closes.front().second, parser_http2_t::error_t::PROTOCOL_ERROR) << "field: " << probe.first;
			// Иначе поток обязан быть принят целиком
			} else {
				/**
				 * Сброса быть не должно: поток остаётся открытым, потому что своей
				 * половины сервер ещё не завершил, и события закрытия не будет вовсе
				 */
				ASSERT_TRUE(serverEvents.closes.empty()) << "field: " << probe.first << ", variant: " << variant;
				// Признак доставки секции трейлеров приложению
				bool delivered = false;
				/**
				 * Выполняем поиск поля секции трейлеров среди собранных сервером полей
				 */
				for(const auto & item : serverEvents.headers){
					// Если найдено поле секции трейлеров
					if(std::get <3> (item) == parser_t::part_t::TRAILER)
						// Запоминаем что секция трейлеров доставлена
						delivered = true;
				}
				// Секция трейлеров обязана дойти до приложения
				ASSERT_TRUE(delivered) << "field: " << probe.first << ", variant: " << variant;
			}
			// Проверяем что соединение осталось живо в любом случае
			ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL) << "field: " << probe.first << ", variant: " << variant;
		}
	}
}

/**
 * @brief Метод проверки отбраковки трейлеров в принимаемых ответах 204 и 304 (RFC 9110 §15.3.5, §15.4.5)
 *
 * @details Оба ответа завершаются концом секции заголовков и не несут ни
 *          содержимого, ни трейлеров. Тело на приёме отвергалось и раньше,
 *          а секция трейлеров проходила: запрет был односторонним - действовал
 *          на отправке и не действовал на приёме
 *
 */
TEST_F(ParserHttp2Fixture, NoContentResponseTrailersRejectedTest){
	/**
	 * Проверяем оба статуса: правило у них общее, а формулировки в RFC раздельные
	 */
	for(const uint16_t code : {204, 304}){
		// Создаём объект парсера сервера
		auto server = this->make(direct_t::REQUEST);
		// Создаём объект парсера клиента
		auto client = this->make(direct_t::RESPONSE);
		// Создаём объекты сборщиков событий парсеров
		events_t serverEvents, clientEvents;
		// Подписываем сборщик событий сервера
		this->attach(* server, serverEvents);
		// Подписываем сборщик событий клиента
		this->attach(* client, clientEvents);
		// Соединяем парсеры каналами записи
		this->connect(* client, * server);
		// Выполняем рукопожатие соединения
		this->handshake(* client, * server);
		// Формируем заголовки запроса
		std::vector <h2::hpack::field_t> fields;
		// Дописываем псевдо-заголовок метода запроса
		fields.emplace_back(":method", "GET");
		// Дописываем псевдо-заголовок схемы запроса
		fields.emplace_back(":scheme", "https");
		// Дописываем псевдо-заголовок адресата запроса
		fields.emplace_back(":authority", "example.com");
		// Дописываем псевдо-заголовок пути запроса
		fields.emplace_back(":path", "/data");
		// Выделяем идентификатор нового потока клиента
		const uint32_t sid = client->nextStreamId();
		// Отправляем запрос с завершением потока
		client->sendHeaders(sid, fields, true);
		// Формируем заголовки ответа проверяемым статусом
		headers_t response(std::make_unique <response_t> (version_t::HTTP2, code));
		// Отправляем заголовки ответа без завершения потока
		server->sendHeaders(sid, response, false);
		// Проверяем что ответ доставлен клиенту
		ASSERT_EQ(clientEvents.code, code) << "code: " << code;
		/**
		 * Секция трейлеров кодируется литералом без индексирования: собственный
		 * сервер её больше не выпустит, а посторонний кодер разошёлся бы
		 * с динамической таблицей клиента
		 */
		const std::string block = std::string("\x10\x0A", 2) + "x-checksum" + std::string("\x08", 1) + "deadbeef";
		// Собираем кадр секции трейлеров с завершением потока
		const std::string trailers = ::frame(0x01, 0x05, sid, block);
		// Подаём кадр секции трейлеров на разбор клиенту
		client->parse(trailers.data(), trailers.size());
		// Проверяем что поток сброшен как малформированный
		ASSERT_EQ(clientEvents.closes.size(), 1u) << "code: " << code;
		// Проверяем код сброса потока
		ASSERT_EQ(clientEvents.closes.front().second, parser_http2_t::error_t::PROTOCOL_ERROR) << "code: " << code;
		// Проверяем что соединение осталось живо
		ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL) << "code: " << code;
	}
}

/**
 * @brief Метод проверки семейства протоколов, принимаемых парсером
 *
 * @details Парсер разбирает только HTTP/2, поэтому указание протокола другого
 *          семейства обязано быть отвергнуто, а установленное ранее значение -
 *          сохранено. Клон получает роль узла наравне с прочими настройками:
 *          иначе фабрика, настроенная промежуточным узлом, выпускала бы
 *          соединения, эту роль потерявшие
 *
 */
TEST_F(ParserHttp2Fixture, ProtoFamilyGuardTest){
	// Создаём объект парсера сервера
	auto parser = this->make(direct_t::REQUEST);
	// По умолчанию парсер работает прямым соединением с узлом
	ASSERT_EQ(parser->proto(), proto_t::HTTP2);
	// Устанавливаем режим работы промежуточным узлом
	parser->proto(proto_t::PROXY2);
	// Проверяем что режим установлен
	ASSERT_EQ(parser->proto(), proto_t::PROXY2);
	/**
	 * Выполняем перебор протоколов чужих семейств
	 */
	for(const proto_t proto : {proto_t::HTTP1, proto_t::PROXY1, proto_t::HTTP3, proto_t::PROXY3, proto_t::WEBSOCKET1}){
		// Выполняем попытку установки протокола чужого семейства
		parser->proto(proto);
		// Проверяем что установленный ранее протокол сохранён
		ASSERT_EQ(parser->proto(), proto_t::PROXY2) << "proto: " << static_cast <uint16_t> (proto);
	}
	// Устанавливаем режим туннеля WebSocket поверх расширенного CONNECT
	parser->proto(proto_t::WEBSOCKET2);
	// Проверяем что режим своего семейства принят
	ASSERT_EQ(parser->proto(), proto_t::WEBSOCKET2);
	// Возвращаем режим работы промежуточным узлом
	parser->proto(proto_t::PROXY2);
	// Создаём клон объекта парсера
	auto clone = parser->clone();
	// Проверяем что клон создан
	ASSERT_NE(clone, nullptr);
	// Проверяем что клон получил роль узла оригинала
	ASSERT_EQ(static_cast <parser_http2_t *> (clone.get())->proto(), proto_t::PROXY2);
	// Выполняем полную очистку парсера
	parser->clear();
	// Проверяем что протокол вернулся к значению по умолчанию
	ASSERT_EQ(parser->proto(), proto_t::HTTP2);
}

/**
 * @brief Метод проверки отбраковки объявленной длины тела у ответов 1xx и 204 промежуточным узлом (RFC 9113 §10.3)
 *
 * @details В HTTP/2 границу сообщения задаёт END_STREAM, поэтому объявленная у
 *          безтелесного ответа длина ни на что не влияет - RFC 9113 §8.1.1
 *          разрешает её прямо, и прямому соединению отвергать такой ответ незачем.
 *          Узел, передающий ответ дальше по цепочке, отправить это поле следующему
 *          звену не вправе (RFC 9112 §6.1), а звено, всё же его получившее и
 *          уважившее, прочитает следующий ответ как тело этого. Ровно на это
 *          указывает RFC 9113 §10.3
 *
 */
TEST_F(ParserHttp2Fixture, ProxyBodylessResponseFramingTest){
	/**
	 * Проверяем обе роли узла: расхождение поведения и есть предмет проверки
	 */
	for(const bool proxy : {false, true}){
		/**
		 * Проверяем оба класса ответов, кадрирования не несущих вовсе
		 */
		for(const std::string & code : {std::string("100"), std::string("204")}){
			// Создаём объект парсера сервера
			auto server = this->make(direct_t::REQUEST);
			// Создаём объект парсера клиента
			auto client = this->make(direct_t::RESPONSE);
			// Устанавливаем роль узла проверяемому парсеру
			client->proto(proxy ? proto_t::PROXY2 : proto_t::HTTP2);
			// Создаём объекты сборщиков событий парсеров
			events_t serverEvents, clientEvents;
			// Подписываем сборщик событий сервера
			this->attach(* server, serverEvents);
			// Подписываем сборщик событий клиента
			this->attach(* client, clientEvents);
			// Соединяем парсеры каналами записи
			this->connect(* client, * server);
			// Выполняем рукопожатие соединения
			this->handshake(* client, * server);
			// Формируем заголовки запроса
			std::vector <h2::hpack::field_t> fields;
			// Дописываем псевдо-заголовок метода запроса
			fields.emplace_back(":method", "GET");
			// Дописываем псевдо-заголовок схемы запроса
			fields.emplace_back(":scheme", "https");
			// Дописываем псевдо-заголовок адресата запроса
			fields.emplace_back(":authority", "example.com");
			// Дописываем псевдо-заголовок пути запроса
			fields.emplace_back(":path", "/data");
			// Выделяем идентификатор нового потока клиента
			const uint32_t sid = client->nextStreamId();
			// Отправляем запрос с завершением потока
			client->sendHeaders(sid, fields, true);
			/**
			 * Блок заголовков ответа собирается вручную: собственный сервер объявленную
			 * длину тела к такому ответу не приписывает, а проверяется здесь приём
			 */
			const std::string headers = ::frame(0x01, 0x04, sid, ::block({{":status", code}, {"content-length", "5"}}));
			// Подаём блок заголовков ответа на разбор клиенту
			client->parse(headers.data(), headers.size());
			// Если парсер работает промежуточным узлом
			if(proxy){
				// Проверяем что поток сброшен как малформированный
				ASSERT_EQ(clientEvents.closes.size(), 1u) << "code: " << code;
				// Проверяем код сброса потока
				ASSERT_EQ(clientEvents.closes.front().second, parser_http2_t::error_t::PROTOCOL_ERROR) << "code: " << code;
			// Прямое соединение такой ответ принимает
			} else ASSERT_TRUE(clientEvents.closes.empty()) << "code: " << code;
			// Проверяем что соединение осталось живо в любом случае
			ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL) << "code: " << code;
		}
	}
}

/**
 * @brief Метод проверки отбраковки управляющих символов в значениях полей промежуточным узлом (RFC 9113 §10.3)
 *
 * @details Минимальная проверка RFC 9113 §8.2.1 отсеивает только NUL, CR и LF -
 *          прочие управляющие символы конечный получатель передаёт приложению
 *          как есть. Узел, транслирующий сообщение в HTTP/1.1, так поступить не
 *          может: грамматика field-content управляющих символов не допускает, а
 *          вертикальную табуляцию и перевод страницы часть реализаций HTTP/1.1
 *          разбирает как разделители строк
 *
 */
TEST_F(ParserHttp2Fixture, ProxyFieldValueControlCharacterTest){
	/**
	 * Проверяем обе роли узла: расхождение поведения и есть предмет проверки
	 */
	for(const bool proxy : {false, true}){
		/**
		 * Проверяем управляющие символы, минимальной проверкой не отсеиваемые
		 */
		for(const char letter : {'\x01', '\x0B', '\x0C', '\x1F', '\x7F'}){
			// Создаём объект парсера сервера
			auto server = this->make(direct_t::REQUEST);
			// Создаём объект парсера клиента
			auto client = this->make(direct_t::RESPONSE);
			// Устанавливаем роль узла проверяемому парсеру
			server->proto(proxy ? proto_t::PROXY2 : proto_t::HTTP2);
			// Создаём объекты сборщиков событий парсеров
			events_t serverEvents, clientEvents;
			// Подписываем сборщик событий сервера
			this->attach(* server, serverEvents);
			// Подписываем сборщик событий клиента
			this->attach(* client, clientEvents);
			// Соединяем парсеры каналами записи
			this->connect(* client, * server);
			// Выполняем рукопожатие соединения
			this->handshake(* client, * server);
			/**
			 * Дальше сервер разбирает поток, открытый в обход клиента, поэтому его
			 * исходящие байты клиенту не адресованы: сброс потока, которого клиент
			 * не открывал, оборвал бы соединение по причине, к проверке не относящейся
			 */
			server->on(parser_http2_t::write_callback_t([](const void *, const size_t) noexcept {}));
			// Собираем значение поля с управляющим символом внутри
			const std::string value = std::string("a") + std::string(1, letter) + std::string("b");
			/**
			 * Блок заголовков запроса собирается вручную: собственный клиент такого
			 * значения не выпустит, а проверяется здесь приём
			 */
			const std::string headers = ::frame(0x01, 0x05, 1, ::block({
				{":method", "GET"}, {":scheme", "https"}, {":authority", "example.com"},
				{":path", "/data"}, {"x-probe", value}
			}));
			// Подаём блок заголовков запроса на разбор серверу
			server->parse(headers.data(), headers.size());
			// Если парсер работает промежуточным узлом
			if(proxy){
				// Проверяем что поток сброшен как малформированный
				ASSERT_EQ(serverEvents.closes.size(), 1u) << "letter: " << static_cast <uint16_t> (static_cast <uint8_t> (letter));
				// Проверяем код сброса потока
				ASSERT_EQ(serverEvents.closes.front().second, parser_http2_t::error_t::PROTOCOL_ERROR)
					<< "letter: " << static_cast <uint16_t> (static_cast <uint8_t> (letter));
			// Прямое соединение такой запрос принимает
			} else {
				// Сброса потока быть не должно
				ASSERT_TRUE(serverEvents.closes.empty()) << "letter: " << static_cast <uint16_t> (static_cast <uint8_t> (letter));
				// Признак доставки поля приложению
				bool delivered = false;
				/**
				 * Выполняем поиск проверяемого поля среди собранных сервером
				 */
				for(const auto & item : serverEvents.headers){
					// Если найдено проверяемое поле с исходным значением
					if((std::get <1> (item) == "x-probe") && (std::get <2> (item) == value))
						// Запоминаем что поле доставлено
						delivered = true;
				}
				// Поле обязано дойти до приложения без изменений
				ASSERT_TRUE(delivered) << "letter: " << static_cast <uint16_t> (static_cast <uint8_t> (letter));
			}
			// Проверяем что соединение осталось живо в любом случае
			ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL)
				<< "letter: " << static_cast <uint16_t> (static_cast <uint8_t> (letter));
		}
	}
}

/**
 * @brief Метод проверки отбраковки псевдо-заголовков, расщепляющих стартовую строку (RFC 9113 §10.3)
 *
 * @details Правил проверки псевдо-заголовков RFC 9113 §8.2 не содержит вовсе, и
 *          §10.3 указывает на это прямо: простая склейка [:scheme], [:authority]
 *          и [:path] в единый URI безопасной не является. Пробел внутри значения
 *          расщепляет стартовую строку HTTP/1.1 на элементы, которых отправитель
 *          туда не помещал, а метод сверх того обязан быть токеном (RFC 9110 §9.1)
 *
 */
TEST_F(ParserHttp2Fixture, ProxyPseudoHeaderSplittingTest){
	// Проверяемые псевдо-заголовки: название поля и значение, стартовую строку расщепляющее
	const std::vector <std::pair <std::string, std::string>> probes = {
		{":path", "/data /evil"},
		{":authority", "example.com evil.com"},
		{":method", "GE T"},
		{":method", "GET/evil"},
		{":scheme", "ht tps"}
	};
	/**
	 * Проверяем обе роли узла: расхождение поведения и есть предмет проверки
	 */
	for(const bool proxy : {false, true}){
		/**
		 * Выполняем перебор всех проверяемых псевдо-заголовков
		 */
		for(const auto & probe : probes){
			// Создаём объект парсера сервера
			auto server = this->make(direct_t::REQUEST);
			// Создаём объект парсера клиента
			auto client = this->make(direct_t::RESPONSE);
			// Устанавливаем роль узла проверяемому парсеру
			server->proto(proxy ? proto_t::PROXY2 : proto_t::HTTP2);
			// Создаём объекты сборщиков событий парсеров
			events_t serverEvents, clientEvents;
			// Подписываем сборщик событий сервера
			this->attach(* server, serverEvents);
			// Подписываем сборщик событий клиента
			this->attach(* client, clientEvents);
			// Соединяем парсеры каналами записи
			this->connect(* client, * server);
			// Выполняем рукопожатие соединения
			this->handshake(* client, * server);
			/**
			 * Дальше сервер разбирает поток, открытый в обход клиента, поэтому его
			 * исходящие байты клиенту не адресованы: сброс потока, которого клиент
			 * не открывал, оборвал бы соединение по причине, к проверке не относящейся
			 */
			server->on(parser_http2_t::write_callback_t([](const void *, const size_t) noexcept {}));
			// Собираем псевдо-заголовки запроса значениями по умолчанию
			std::vector <std::pair <std::string, std::string>> fields = {
				{":method", "GET"}, {":scheme", "https"}, {":authority", "example.com"}, {":path", "/data"}
			};
			/**
			 * Выполняем подстановку проверяемого значения в соответствующий псевдо-заголовок
			 */
			for(auto & field : fields){
				// Если найден проверяемый псевдо-заголовок
				if(field.first == probe.first)
					// Подставляем проверяемое значение
					field.second = probe.second;
			}
			/**
			 * Блок заголовков запроса собирается вручную: собственный клиент такого
			 * значения не выпустит, а проверяется здесь приём
			 */
			const std::string headers = ::frame(0x01, 0x05, 1, ::block(fields));
			// Подаём блок заголовков запроса на разбор серверу
			server->parse(headers.data(), headers.size());
			// Если парсер работает промежуточным узлом
			if(proxy){
				// Проверяем что поток сброшен как малформированный
				ASSERT_EQ(serverEvents.closes.size(), 1u) << "pseudo: " << probe.first << ", value: " << probe.second;
				// Проверяем код сброса потока
				ASSERT_EQ(serverEvents.closes.front().second, parser_http2_t::error_t::PROTOCOL_ERROR)
					<< "pseudo: " << probe.first << ", value: " << probe.second;
			// Прямое соединение такой запрос принимает
			} else ASSERT_TRUE(serverEvents.closes.empty()) << "pseudo: " << probe.first << ", value: " << probe.second;
			// Проверяем что соединение осталось живо в любом случае
			ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL) << "pseudo: " << probe.first << ", value: " << probe.second;
		}
	}
}

/**
 * @brief Метод проверки разрешения расширенного CONNECT ролью узла (RFC 8441 §3)
 *
 * @details Соединение, объявленное несущим WebSocket, без анонса
 *          SETTINGS_ENABLE_CONNECT_PROTOCOL бессмысленно: клиент не вправе слать
 *          расширенный CONNECT, не получив разрешения, а мы обязаны такой запрос
 *          отвергать. Роль выдаёт разрешение сама, не требуя дублировать его
 *          параметром, а без роли поведение остаётся прежним
 *
 */
TEST_F(ParserHttp2Fixture, WebSocketRoleEnablesExtendedConnectTest){
	/**
	 * Проверяем обе роли узла: расхождение поведения и есть предмет проверки
	 */
	for(const bool websocket : {false, true}){
		// Создаём объект парсера сервера
		auto server = this->make(direct_t::REQUEST);
		// Создаём объект парсера клиента
		auto client = this->make(direct_t::RESPONSE);
		// Устанавливаем роль узла проверяемому парсеру
		server->proto(websocket ? proto_t::WEBSOCKET2 : proto_t::HTTP2);
		// Создаём объекты сборщиков событий парсеров
		events_t serverEvents, clientEvents;
		// Подписываем сборщик событий сервера
		this->attach(* server, serverEvents);
		// Подписываем сборщик событий клиента
		this->attach(* client, clientEvents);
		// Соединяем парсеры каналами записи
		this->connect(* client, * server);
		// Выполняем рукопожатие соединения
		this->handshake(* client, * server);
		// Проверяем что разрешение расширенного CONNECT анонсировано ролью
		ASSERT_EQ(client->remoteSettings().enableConnectProtocol, (websocket ? 1u : 0u)) << "websocket: " << websocket;
		// Формируем провайдер запроса расширенного CONNECT
		auto request = std::make_unique <request_t> (version_t::HTTP2, method_t::CONNECT, "/chat");
		// Устанавливаем протокол поднимаемого туннеля
		request->protocol = "websocket";
		// Формируем контейнер заголовков запроса
		headers_t headers(std::move(request));
		// Дописываем заголовок авторитета запроса
		headers.emplace("Host", "example.com");
		// Выделяем идентификатор нового потока клиента
		const uint32_t sid = client->nextStreamId();
		// Отправляем запрос расширенного CONNECT
		client->sendHeaders(sid, headers, false);
		// Если соединение объявлено несущим WebSocket
		if(websocket){
			// Поток на сервере обязан открыться
			ASSERT_EQ(serverEvents.begins.size(), 1u) << "websocket: " << websocket;
			// Заголовки запроса обязаны дойти до приложения
			ASSERT_FALSE(serverEvents.providers.empty()) << "websocket: " << websocket;
			// Сброса потока быть не должно
			ASSERT_TRUE(serverEvents.closes.empty()) << "websocket: " << websocket;
		// Без роли клиент запрос не отправляет вовсе: разрешения он не получал
		} else {
			// Поток на сервере открыться не должен
			ASSERT_TRUE(serverEvents.begins.empty()) << "websocket: " << websocket;
			// Заголовки запроса доставлены быть не должны
			ASSERT_TRUE(serverEvents.providers.empty()) << "websocket: " << websocket;
		}
		// Проверяем что соединение осталось живо в любом случае
		ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL) << "websocket: " << websocket;
	}
}

/**
 * @brief Метод проверки схемы цели запроса WebSocket на приёме (RFC 8441 §5)
 *
 * @details Схему цели запроса WebSocket задаёт RFC 8441 §5: [https] для адресов
 *          [wss] и [http] для адресов [ws]. Схема самого адреса в псевдо-заголовок
 *          не переносится - узел, принявший [wss] за схему цели, соберёт из
 *          псевдо-заголовков не тот URI, который имел в виду отправитель.
 *          На обычном соединении расширенный CONNECT поднимает туннель любого
 *          зарегистрированного протокола, и правила WebSocket к нему не относятся
 *
 */
TEST_F(ParserHttp2Fixture, WebSocketTargetSchemeTest){
	/**
	 * Проверяем обе роли узла: расхождение поведения и есть предмет проверки
	 */
	for(const bool websocket : {false, true}){
		/**
		 * Проверяем схему цели запроса, задающую форму URI, и схему адреса WebSocket
		 */
		for(const std::string & scheme : {std::string("https"), std::string("wss")}){
			// Создаём объект парсера сервера
			auto server = this->make(direct_t::REQUEST);
			// Создаём объект парсера клиента
			auto client = this->make(direct_t::RESPONSE);
			// Устанавливаем роль узла проверяемому парсеру
			server->proto(websocket ? proto_t::WEBSOCKET2 : proto_t::HTTP2);
			// Если роль узла разрешения расширенного CONNECT не подразумевает
			if(!websocket){
				// Получаем параметры SETTINGS сервера
				auto settings = server->settings();
				// Разрешаем расширенный CONNECT параметром
				settings.enableConnectProtocol = 1;
				// Применяем параметры SETTINGS сервера
				server->settings(settings);
			}
			// Создаём объекты сборщиков событий парсеров
			events_t serverEvents, clientEvents;
			// Подписываем сборщик событий сервера
			this->attach(* server, serverEvents);
			// Подписываем сборщик событий клиента
			this->attach(* client, clientEvents);
			// Соединяем парсеры каналами записи
			this->connect(* client, * server);
			// Выполняем рукопожатие соединения
			this->handshake(* client, * server);
			/**
			 * Дальше сервер разбирает поток, открытый в обход клиента, поэтому его
			 * исходящие байты клиенту не адресованы: сброс потока, которого клиент
			 * не открывал, оборвал бы соединение по причине, к проверке не относящейся
			 */
			server->on(parser_http2_t::write_callback_t([](const void *, const size_t) noexcept {}));
			/**
			 * Блок заголовков запроса собирается вручную: собственный клиент схему
			 * адреса WebSocket в псевдо-заголовок цели не поставит, а проверяется
			 * здесь приём
			 */
			const std::string headers = ::frame(0x01, 0x04, 1, ::block({
				{":method", "CONNECT"}, {":protocol", "websocket"}, {":scheme", scheme},
				{":authority", "example.com"}, {":path", "/chat"}
			}));
			// Подаём блок заголовков запроса на разбор серверу
			server->parse(headers.data(), headers.size());
			// Если соединение объявлено несущим WebSocket, а схема цели недопустима
			if(websocket && (scheme != "https")){
				// Проверяем что поток сброшен как малформированный
				ASSERT_EQ(serverEvents.closes.size(), 1u) << "websocket: " << websocket << ", scheme: " << scheme;
				// Проверяем код сброса потока
				ASSERT_EQ(serverEvents.closes.front().second, parser_http2_t::error_t::PROTOCOL_ERROR)
					<< "websocket: " << websocket << ", scheme: " << scheme;
			// В остальных случаях запрос принимается
			} else {
				// Сброса потока быть не должно
				ASSERT_TRUE(serverEvents.closes.empty()) << "websocket: " << websocket << ", scheme: " << scheme;
				// Заголовки запроса обязаны дойти до приложения
				ASSERT_FALSE(serverEvents.providers.empty()) << "websocket: " << websocket << ", scheme: " << scheme;
			}
			// Проверяем что соединение осталось живо в любом случае
			ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL) << "websocket: " << websocket << ", scheme: " << scheme;
		}
	}
}

/**
 * @brief Метод проверки схемы цели запроса WebSocket на отправке (RFC 8441 §5)
 *
 * @details Отправить [wss] схемой цели значило бы собрать у принимающей стороны
 *          не тот URI, который имелся в виду. Запрос не отправляется целиком:
 *          подменять схему за приложение парсер не вправе - оно адресовало
 *          запрос осознанно
 *
 */
TEST_F(ParserHttp2Fixture, WebSocketTargetSchemeNotSentTest){
	/**
	 * Проверяем схему цели запроса, задающую форму URI, и схему адреса WebSocket
	 */
	for(const std::string & scheme : {std::string("https"), std::string("wss")}){
		// Создаём объект парсера сервера
		auto server = this->make(direct_t::REQUEST);
		// Создаём объект парсера клиента
		auto client = this->make(direct_t::RESPONSE);
		// Объявляем обе стороны несущими WebSocket
		server->proto(proto_t::WEBSOCKET2);
		// Устанавливаем роль узла клиенту
		client->proto(proto_t::WEBSOCKET2);
		// Создаём объекты сборщиков событий парсеров
		events_t serverEvents, clientEvents;
		// Подписываем сборщик событий сервера
		this->attach(* server, serverEvents);
		// Подписываем сборщик событий клиента
		this->attach(* client, clientEvents);
		// Соединяем парсеры каналами записи
		this->connect(* client, * server);
		// Выполняем рукопожатие соединения
		this->handshake(* client, * server);
		// Проверяем что сервер анонсировал разрешение расширенного CONNECT
		ASSERT_EQ(client->remoteSettings().enableConnectProtocol, 1u) << "scheme: " << scheme;
		// Формируем провайдер запроса расширенного CONNECT
		auto request = std::make_unique <request_t> (version_t::HTTP2, method_t::CONNECT, "/chat");
		// Устанавливаем протокол поднимаемого туннеля
		request->protocol = "websocket";
		// Формируем контейнер заголовков запроса
		headers_t headers(std::move(request));
		// Дописываем заголовок авторитета запроса
		headers.emplace("Host", "example.com");
		// Выделяем идентификатор нового потока клиента
		const uint32_t sid = client->nextStreamId();
		// Отправляем запрос расширенного CONNECT проверяемой схемой цели
		client->sendHeaders(sid, headers, false, scheme);
		// Если схема цели запроса допустима
		if(scheme == "https"){
			// Поток на сервере обязан открыться
			ASSERT_EQ(serverEvents.begins.size(), 1u) << "scheme: " << scheme;
			// Заголовки запроса обязаны дойти до приложения
			ASSERT_FALSE(serverEvents.providers.empty()) << "scheme: " << scheme;
		// Запрос со схемой адреса WebSocket отправлен быть не должен
		} else {
			// Поток на сервере открыться не должен
			ASSERT_TRUE(serverEvents.begins.empty()) << "scheme: " << scheme;
			// Заголовки запроса доставлены быть не должны
			ASSERT_TRUE(serverEvents.providers.empty()) << "scheme: " << scheme;
		}
		// Проверяем что соединение осталось живо в любом случае
		ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL) << "scheme: " << scheme;
	}
}

/**
 * @brief Метод проверки плавного завершения соединения двухфазным GOAWAY (RFC 9113 §6.8)
 *
 */
TEST_F(ParserHttp2Fixture, GracefulShutdownTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/early");
	// Выделяем идентификатор потока, открытого до предупреждения
	const uint32_t early = client->nextStreamId();
	// Открываем поток до объявления о завершении (тело последует)
	client->sendHeaders(early, fields, false);
	// Сервер объявляет о предстоящем завершении соединения
	server->sendShutdown();
	// Проверяем что клиент получил предупреждение
	ASSERT_TRUE(clientEvents.goawayFired);
	// Проверяем что предупреждение не отклоняет ни одного потока (RFC 9113 §6.8)
	ASSERT_EQ(clientEvents.goawayLast, 0x7FFFFFFFu);
	// Проверяем что ни один из открытых потоков не закрыт
	ASSERT_TRUE(clientEvents.closes.empty());
	// Проверяем что предупреждение не помечает соединение завершаемым для сервера
	ASSERT_FALSE(server->isClosed());
	// Формируем тело уже открытого потока
	const std::string body(64, 'x');
	// Проверяем что начатый до предупреждения поток продолжает работать
	ASSERT_EQ(client->sendData(early, body.data(), body.size(), true), body.size());
	// Проверяем что тело доставлено серверу
	ASSERT_EQ(serverEvents.bodies[early].size(), body.size());
	// Выделяем идентификатор нового потока
	const uint32_t late = client->nextStreamId();
	// Пытаемся открыть новый поток после предупреждения
	client->sendHeaders(late, fields, true);
	// Проверяем что новый поток не открыт: предупреждение запрещает новые запросы
	ASSERT_EQ(serverEvents.begins.size(), 1u);
	// Сервер завершает соединение второй фазой
	server->sendGoaway(parser_http2_t::error_t::NO_ERROR);
	// Проверяем что соединение помечено завершаемым
	ASSERT_TRUE(server->isClosed());
	// Проверяем что клиент получил фактический наибольший обработанный поток
	ASSERT_EQ(clientEvents.goawayLast, early);
}

/**
 * @brief Метод проверки расширенных приоритетов потоков (RFC 9218)
 *
 */
TEST_F(ParserHttp2Fixture, ExtensiblePriorityTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Получаем параметры SETTINGS клиента
	auto settings = client->settings();
	/**
	 * Закрываем начальное окно приёма клиента: сервер сможет поставить тела обоих
	 * потоков в очередь, но не отправит их, пока окно не будет открыто. Это позволяет
	 * проверить именно порядок планирования, а не порядок постановки в очередь
	 */
	settings.windowSize = 0;
	// Применяем параметры SETTINGS клиента
	client->settings(settings);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Проверяем что отказ от приоритетов RFC 7540 согласован обеими сторонами
	ASSERT_EQ(client->remoteSettings().noRfc7540Priorities, 1u);
	// Проверяем согласование на стороне сервера
	ASSERT_EQ(server->remoteSettings().noRfc7540Priorities, 1u);
	// Порядок, в котором сервер отдаёт тела потоков
	std::vector <uint32_t> order;
	// Устанавливаем функцию обратного вызова тела на клиенте для сбора порядка отдачи
	client->on(parser_http2_t::data_callback_t([&order, &clientEvents](const uint32_t sid, const void * buffer, const size_t size, const bool) noexcept -> bool {
		// Если поток ещё не отмечен последним в порядке отдачи
		if(order.empty() || (order.back() != sid))
			// Запоминаем поток, отдающий данные
			order.push_back(sid);
		// Собираем фрагмент тела потока (функция обратного вызова фикстуры замещена)
		clientEvents.bodies[sid].append(static_cast <const char *> (buffer), size);
		// Продолжаем разбор
		return true;
	}));
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/data");
	// Выделяем идентификатор первого потока клиента (срочность по умолчанию)
	const uint32_t first = client->nextStreamId();
	// Открываем первый поток
	client->sendHeaders(first, fields, true);
	// Формируем заголовки запроса повышенной срочности
	std::vector <h2::hpack::field_t> urgent = fields;
	// Дописываем заголовок расширенного приоритета (RFC 9218 §5)
	urgent.emplace_back("priority", "u=0");
	// Выделяем идентификатор второго потока клиента
	const uint32_t second = client->nextStreamId();
	// Открываем второй поток с повышенной срочностью
	client->sendHeaders(second, urgent, true);
	// Формируем заголовки ответа первого потока
	headers_t first_response(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Отправляем заголовки ответа первого потока
	server->sendHeaders(first, first_response, false);
	// Формируем заголовки ответа второго потока
	headers_t second_response(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Отправляем заголовки ответа второго потока
	server->sendHeaders(second, second_response, false);
	// Формируем тело ответа
	const std::string body(8 * 1024, 'z');
	// Ставим тело в очередь отправки первого потока (менее срочный)
	server->sendData(first, body.data(), body.size(), true);
	// Ставим тело в очередь отправки второго потока (более срочный)
	server->sendData(second, body.data(), body.size(), true);
	// Проверяем что при закрытом окне приёма ни один поток данных не отдал
	ASSERT_TRUE(order.empty());
	// Открываем начальное окно приёма клиента
	settings.windowSize = 65535;
	// Применяем параметры SETTINGS клиента
	client->settings(settings);
	// Отправляем обновлённые параметры: сервер сдвинет окна обоих потоков и прокачает отправку
	client->sendSettings();
	// Проверяем что оба потока получили данные
	ASSERT_EQ(order.size(), 2u);
	// Проверяем что более срочный поток обслужен первым
	ASSERT_EQ(order.front(), second);
	// Проверяем что тела обоих потоков доставлены полностью
	ASSERT_EQ(clientEvents.bodies[first].size(), body.size());
	// Проверяем размер тела более срочного потока
	ASSERT_EQ(clientEvents.bodies[second].size(), body.size());
}

/**
 * @brief Метод проверки безтелесных ответов с объявленным content-length (RFC 9110 §8.6, §9.3.2)
 *
 */
TEST_F(ParserHttp2Fixture, BodylessContentLengthTest){
	/**
	 * Выполняем проверку для запроса методом HEAD и для ответа со статусом 304:
	 * оба объявляют длину тела, которого не будет
	 */
	for(int variant = 0; variant < 2; ++variant){
		// Создаём объект парсера сервера
		auto server = this->make(direct_t::REQUEST);
		// Создаём объект парсера клиента
		auto client = this->make(direct_t::RESPONSE);
		// Создаём объекты сборщиков событий парсеров
		events_t serverEvents, clientEvents;
		// Подписываем сборщики событий на все функции обратного вызова парсеров
		this->attach(* server, serverEvents);
		// Подписываем сборщик событий клиента
		this->attach(* client, clientEvents);
		// Соединяем парсеры каналами записи
		this->connect(* client, * server);
		// Выполняем рукопожатие соединения
		this->handshake(* client, * server);
		// Выделяем идентификатор нового потока клиента
		const uint32_t sid = client->nextStreamId();
		// Формируем заголовки запроса
		std::vector <h2::hpack::field_t> fields;
		// Дописываем псевдо-заголовок метода запроса
		fields.emplace_back(":method", ((variant == 0) ? "HEAD" : "GET"));
		// Дописываем псевдо-заголовок схемы запроса
		fields.emplace_back(":scheme", "https");
		// Дописываем псевдо-заголовок адресата запроса
		fields.emplace_back(":authority", "example.com");
		// Дописываем псевдо-заголовок пути запроса
		fields.emplace_back(":path", "/resource");
		// Отправляем запрос с завершением потока
		client->sendHeaders(sid, fields, true);
		// Формируем заголовки ответа с объявленной длиной отсутствующего тела
		std::vector <h2::hpack::field_t> response;
		// Дописываем псевдо-заголовок статуса ответа
		response.emplace_back(":status", ((variant == 0) ? "200" : "304"));
		// Дописываем объявленную длину тела
		response.emplace_back("content-length", "4096");
		// Отправляем ответ с завершением потока и без тела
		server->sendHeaders(sid, response, true);
		// Проверяем что ответ доставлен приложению, а не отброшен как малформированный
		ASSERT_FALSE(clientEvents.providers.empty()) << "variant: " << variant;
		// Проверяем что поток не сброшен
		ASSERT_TRUE(clientEvents.closes.empty() || (clientEvents.closes.front().second == parser_http2_t::error_t::NO_ERROR));
		// Проверяем что соединение осталось живо
		ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL) << "variant: " << variant;
	}
}

/**
 * @brief Метод проверки того, что SETTINGS ACK не закрывает требование connection preface (RFC 9113 §3.4)
 *
 */
TEST_F(ParserHttp2Fixture, SettingsAckIsNotPrefaceTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий сервера
	events_t serverEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Отправляем свой SETTINGS: подтверждение ожидается только на отправленный кадр (RFC 9113 §6.5.3)
	server->sendPreface();
	// Отправляем клиентский preface
	server->parse(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Формируем пустой кадр SETTINGS с флагом подтверждения
	const uint8_t ack[] = {0x00, 0x00, 0x00, 0x04, 0x01, 0x00, 0x00, 0x00, 0x00};
	// Подтверждение допустимо само по себе и ошибкой не является
	server->parse(ack, sizeof(ack));
	// Проверяем что подтверждение соединение не обрушило
	ASSERT_FALSE(serverEvents.errorFired);
	// Формируем кадр PING вместо ожидаемого объявления параметров
	const uint8_t ping[] = {
		0x00, 0x00, 0x08, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00,
		0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08
	};
	// Выполняем разбор кадра PING
	server->parse(ping, sizeof(ping));
	// Проверяем что содержательный кадр до объявления параметров отвергнут
	ASSERT_TRUE(serverEvents.errorFired);
	// Проверяем код ошибки уровня соединения
	ASSERT_EQ(serverEvents.errorCode, parser_http2_t::error_t::PROTOCOL_ERROR);
}

/**
 * @brief Метод проверки отклонения тела до финального блока заголовков (RFC 9113 §8.1)
 *
 */
TEST_F(ParserHttp2Fixture, DataBeforeFinalHeadersTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/hints");
	// Отправляем запрос (поток остаётся открытым)
	client->sendHeaders(sid, fields, false);
	// Формируем промежуточный информационный ответ
	headers_t interim(std::make_unique <response_t> (version_t::HTTP2, 103));
	// Отправляем информационный ответ без завершения потока
	server->sendHeaders(sid, interim, false);
	// Проверяем что промежуточный ответ доставлен
	ASSERT_EQ(clientEvents.code, 103);
	// Формируем тело, отправляемое до финального блока заголовков
	const std::string body(32, 'x');
	// Сервер отправляет тело, не прислав финальных заголовков
	server->sendData(sid, body.data(), body.size(), false);
	// Проверяем что тело клиенту не доставлено
	ASSERT_TRUE(clientEvents.bodies[sid].empty());
	// Проверяем что поток сброшен как малформированный
	ASSERT_EQ(clientEvents.closes.size(), 1u);
	// Проверяем код сброса потока
	ASSERT_EQ(clientEvents.closes.front().second, parser_http2_t::error_t::PROTOCOL_ERROR);
	// Проверяем что соединение осталось живо
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки приведения некорректных параметров SETTINGS к допустимому диапазону
 *
 */
TEST_F(ParserHttp2Fixture, InvalidLocalSettingsTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Получаем параметры SETTINGS сервера
	auto settings = server->settings();
	// Задаём отрицательное начальное окно потока
	settings.windowSize = -1;
	// Задаём размер фрейма ниже допустимого протоколом
	settings.maxFrameSize = 1024;
	// Задаём недопустимое значение разрешения server push
	settings.enablePush = 5;
	// Применяем некорректные параметры SETTINGS
	server->settings(settings);
	// Проверяем что начальное окно потока приведено к значению по умолчанию
	ASSERT_EQ(server->settings().windowSize, 65535);
	// Проверяем что размер фрейма приведён к значению по умолчанию
	ASSERT_EQ(server->settings().maxFrameSize, 16384u);
	// Проверяем что разрешение server push приведено к значению по умолчанию
	ASSERT_EQ(server->settings().enablePush, 1u);
	// Создаём объект сборщика событий клиента
	events_t clientEvents;
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Проверяем что соединение установлено, а не оборвано на некорректном параметре
	ASSERT_FALSE(clientEvents.errorFired);
	// Проверяем что клиент принял приведённые параметры
	ASSERT_EQ(client->remoteSettings().maxFrameSize, 16384u);
}

/**
 * @brief Метод проверки безопасного сброса парсера из пользовательской функции обратного вызова
 *
 */
TEST_F(ParserHttp2Fixture, ResetFromCallbackTest){
	/**
	 * Выполняем проверку сброса из разных обработчиков: заголовков и тела.
	 * Каждый из них вызывается посреди разбора, когда парсер ещё перебирает
	 * собственные списки и снимки
	 */
	for(int variant = 0; variant < 2; ++variant){
		// Создаём объект парсера сервера
		auto server = this->make(direct_t::REQUEST);
		// Создаём объект сборщика событий сервера
		events_t serverEvents;
		// Подписываем сборщик событий сервера
		this->attach(* server, serverEvents);
		// Получаем сырой указатель на парсер для использования в функциях обратного вызова
		parser_http2_t * parser = server.get();
		// Если проверяется сброс из обработчика заголовков
		if(variant == 0){
			// Устанавливаем функцию обратного вызова заголовков, сбрасывающую парсер
			server->on(parser_http2_t::header_callback_t([parser](const uint32_t, const std::string_view, const std::string_view, const parser_t::part_t) noexcept -> bool {
				// Сбрасываем состояние соединения прямо из обработчика
				parser->reset();
				// Продолжаем разбор
				return true;
			}));
		// Если проверяется сброс из обработчика тела
		} else {
			// Устанавливаем функцию обратного вызова тела, очищающую парсер
			server->on(parser_http2_t::data_callback_t([parser](const uint32_t, const void *, const size_t, const bool) noexcept -> bool {
				// Выполняем полную очистку парсера прямо из обработчика
				parser->clear();
				// Продолжаем разбор
				return true;
			}));
		}
		// Отправляем свой preface
		server->sendPreface();
		// Формируем входящий поток байт
		std::string input(h2::proto::PREFACE);
		// Дописываем пустой кадр SETTINGS клиента
		const uint8_t settings[] = {0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00};
		// Дописываем кадр SETTINGS во входящий поток
		input.append(reinterpret_cast <const char *> (settings), sizeof(settings));
		// Создаём объект кодера заголовков
		h2::hpack::encoder_t encoder;
		// Формируем заголовки запроса
		std::vector <h2::hpack::field_t> fields;
		// Дописываем псевдо-заголовок метода запроса
		fields.emplace_back(":method", "POST");
		// Дописываем псевдо-заголовок схемы запроса
		fields.emplace_back(":scheme", "https");
		// Дописываем псевдо-заголовок адресата запроса
		fields.emplace_back(":authority", "example.com");
		// Дописываем псевдо-заголовок пути запроса
		fields.emplace_back(":path", "/reset");
		// Буфер закодированного блока заголовков
		std::string block;
		// Кодируем блок заголовков
		encoder.encode(fields, block, false);
		// Формируем заголовок кадра HEADERS
		std::string frame;
		// Дописываем длину полезной нагрузки кадра
		frame.push_back(static_cast <char> ((block.size() >> 16) & 0xFF));
		// Дописываем средний байт длины
		frame.push_back(static_cast <char> ((block.size() >> 8) & 0xFF));
		// Дописываем младший байт длины
		frame.push_back(static_cast <char> (block.size() & 0xFF));
		// Дописываем тип кадра HEADERS
		frame.push_back(0x01);
		// Дописываем флаг завершения блока заголовков
		frame.push_back(0x04);
		// Дописываем идентификатор потока
		frame.append("\x00\x00\x00\x01", 4);
		// Дописываем блок заголовков
		frame.append(block);
		// Дописываем кадр HEADERS во входящий поток
		input.append(frame);
		// Формируем кадр тела запроса
		const uint8_t data[] = {
			0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 'b', 'o', 'd', 'y'
		};
		// Дописываем кадр тела во входящий поток
		input.append(reinterpret_cast <const char *> (data), sizeof(data));
		// Дописываем ещё два кадра PING, идущих после точки сброса
		const uint8_t ping[] = {
			0x00, 0x00, 0x08, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00,
			0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08
		};
		// Дописываем первый кадр PING
		input.append(reinterpret_cast <const char *> (ping), sizeof(ping));
		// Дописываем второй кадр PING
		input.append(reinterpret_cast <const char *> (ping), sizeof(ping));
		// Выполняем разбор всего потока одной порцией
		server->parse(input.data(), input.size());
		/**
		 * Сброс посреди разбора обязан свернуть его безопасно: устаревшие байты
		 * не должны быть разобраны как кадры уже нового соединения
		 */
		ASSERT_FALSE(serverEvents.errorFired) << "variant: " << variant << ", error: " << serverEvents.errorMessage;
		// Проверяем что парсер остался работоспособен
		ASSERT_NE(server->status(), parser_t::status_t::ERROR) << "variant: " << variant;
		// Проверяем что состояние соединения действительно сброшено
		ASSERT_EQ(server->error(), parser_http2_t::error_t::NO_ERROR) << "variant: " << variant;
	}
}

/**
 * @brief Метод проверки отклонения PRIORITY_UPDATE с нулевым приоритизируемым потоком (RFC 9218 §7.1)
 *
 */
TEST_F(ParserHttp2Fixture, PriorityUpdateZeroStreamTest){
	/**
	 * Проверяем обе роли: по чётности идентификатора ноль неотличим от потока,
	 * инициированного сервером, поэтому у клиента дефект проявляется отдельно
	 */
	for(int variant = 0; variant < 2; ++variant){
		// Создаём объект парсера проверяемой роли
		auto parser = this->make((variant == 0) ? direct_t::REQUEST : direct_t::RESPONSE);
		// Создаём объект сборщика событий парсера
		events_t events;
		// Подписываем сборщик событий парсера
		this->attach(* parser, events);
		// Отправляем свой preface
		parser->sendPreface();
		// Если проверяется сервер - подаём клиентский preface
		if(variant == 0)
			// Выполняем разбор клиентского preface
			parser->parse(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
		// Формируем пустой кадр SETTINGS пира
		const uint8_t settings[] = {0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00};
		// Выполняем разбор кадра SETTINGS
		parser->parse(settings, sizeof(settings));
		// Формируем кадр PRIORITY_UPDATE с нулевым приоритизируемым потоком
		const uint8_t update[] = {
			0x00, 0x00, 0x07, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
			0x00, 0x00, 0x00, 0x00, 'u', '=', '0'
		};
		// Выполняем разбор кадра PRIORITY_UPDATE
		parser->parse(update, sizeof(update));
		// Проверяем что зафиксирована ошибка уровня соединения
		ASSERT_TRUE(events.errorFired) << "variant: " << variant;
		// Проверяем код ошибки уровня соединения
		ASSERT_EQ(events.errorCode, parser_http2_t::error_t::PROTOCOL_ERROR) << "variant: " << variant;
	}
}

/**
 * @brief Метод проверки отклонения PUSH_PROMISE на недопустимом ассоциированном потоке (RFC 9113 §6.6)
 *
 */
TEST_F(ParserHttp2Fixture, PushPromiseInvalidAssocTest){
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий клиента
	events_t clientEvents;
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Отправляем свой preface
	client->sendPreface();
	// Формируем пустой кадр SETTINGS сервера
	const uint8_t settings[] = {0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00};
	// Выполняем разбор кадра SETTINGS
	client->parse(settings, sizeof(settings));
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Отправляем запрос с завершением потока
	client->sendHeaders(sid, fields, true);
	// Создаём объект кодера заголовков сервера
	h2::hpack::encoder_t encoder;
	// Формируем заголовки ответа сервера
	std::vector <h2::hpack::field_t> response;
	// Дописываем псевдо-заголовок статуса ответа
	response.emplace_back(":status", "200");
	// Буфер закодированного блока заголовков ответа
	std::string block;
	// Кодируем блок заголовков ответа
	encoder.encode(response, block, false);
	// Формируем кадр HEADERS ответа без завершения потока
	std::string frame;
	// Дописываем длину полезной нагрузки кадра
	frame.push_back(static_cast <char> ((block.size() >> 16) & 0xFF));
	// Дописываем средний байт длины
	frame.push_back(static_cast <char> ((block.size() >> 8) & 0xFF));
	// Дописываем младший байт длины
	frame.push_back(static_cast <char> (block.size() & 0xFF));
	// Дописываем тип кадра HEADERS
	frame.push_back(0x01);
	// Дописываем флаги завершения блока заголовков и потока
	frame.push_back(0x05);
	// Дописываем идентификатор потока
	frame.append("\x00\x00\x00\x01", 4);
	// Дописываем блок заголовков
	frame.append(block);
	// Выполняем разбор ответа: после него поток закрыт с обеих сторон
	client->parse(frame.data(), frame.size());
	// Проверяем что ответ доставлен
	ASSERT_EQ(clientEvents.code, 200);
	// Формируем блок заголовков обещанного запроса
	std::vector <h2::hpack::field_t> promised;
	// Дописываем псевдо-заголовок метода обещанного запроса
	promised.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы обещанного запроса
	promised.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок пути обещанного запроса
	promised.emplace_back(":path", "/push");
	// Дописываем псевдо-заголовок авторитета обещанного запроса
	promised.emplace_back(":authority", "example.com");
	// Буфер закодированного блока обещанного запроса
	std::string promise;
	// Кодируем блок заголовков обещанного запроса
	encoder.encode(promised, promise, false);
	// Формируем кадр PUSH_PROMISE на уже отработавшем потоке
	std::string push;
	// Вычисляем длину полезной нагрузки кадра с учётом идентификатора обещанного потока
	const size_t length = (promise.size() + 4);
	// Дописываем длину полезной нагрузки кадра
	push.push_back(static_cast <char> ((length >> 16) & 0xFF));
	// Дописываем средний байт длины
	push.push_back(static_cast <char> ((length >> 8) & 0xFF));
	// Дописываем младший байт длины
	push.push_back(static_cast <char> (length & 0xFF));
	// Дописываем тип кадра PUSH_PROMISE
	push.push_back(0x05);
	// Дописываем флаг завершения блока заголовков
	push.push_back(0x04);
	// Дописываем идентификатор ассоциированного потока
	push.append("\x00\x00\x00\x01", 4);
	// Дописываем идентификатор обещанного потока
	push.append("\x00\x00\x00\x02", 4);
	// Дописываем блок заголовков обещанного запроса
	push.append(promise);
	// Выполняем разбор кадра PUSH_PROMISE
	client->parse(push.data(), push.size());
	// Проверяем что промис на недопустимом потоке отвергнут
	ASSERT_TRUE(clientEvents.errorFired);
	// Проверяем код ошибки уровня соединения
	ASSERT_EQ(clientEvents.errorCode, parser_http2_t::error_t::PROTOCOL_ERROR);
	// Проверяем что анонс push приложению не доставлен
	ASSERT_TRUE(clientEvents.pushes.empty());
}

/**
 * @brief Метод проверки отклонения тела в сообщении, которое его нести не может
 *
 */
TEST_F(ParserHttp2Fixture, BodyInBodylessMessageTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса методом HEAD
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "HEAD");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/resource");
	// Отправляем запрос с завершением потока
	client->sendHeaders(sid, fields, true);
	// Формируем заголовки ответа сервера
	headers_t response(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Отправляем заголовки ответа без завершения потока
	server->sendHeaders(sid, response, false);
	// Проверяем что ответ доставлен
	ASSERT_EQ(clientEvents.code, 200);
	// Формируем тело, недопустимое в ответе на HEAD
	const std::string body(32, 'x');
	/**
	 * Тело подаётся сырыми байтами: собственный сервер его больше не выпустит,
	 * подавляя тело ответа на HEAD у себя (RFC 9110 §9.3.2), а проверяется здесь
	 * реакция принимающей стороны на пира, который этого правила не соблюдает
	 */
	const std::string data = ::frame(0x00, 0x01, sid, body);
	// Подаём кадр данных тела на разбор клиенту
	client->parse(data.data(), data.size());
	// Проверяем что тело приложению не доставлено
	ASSERT_TRUE(clientEvents.bodies[sid].empty());
	// Проверяем что поток сброшен как малформированный
	ASSERT_EQ(clientEvents.closes.size(), 1u);
	// Проверяем код сброса потока
	ASSERT_EQ(clientEvents.closes.front().second, parser_http2_t::error_t::PROTOCOL_ERROR);
	// Проверяем что соединение осталось живо
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки нулевого инкремента WINDOW_UPDATE на потоке и на соединении (RFC 9113 §6.9)
 *
 */
TEST_F(ParserHttp2Fixture, ZeroWindowUpdateTest){
	/**
	 * Нулевой инкремент на потоке - потоковая ошибка, на соединении - ошибка
	 * уровня соединения: проверяем обе ветки
	 */
	for(int variant = 0; variant < 2; ++variant){
		// Создаём объект парсера сервера
		auto server = this->make(direct_t::REQUEST);
		// Создаём объект парсера клиента
		auto client = this->make(direct_t::RESPONSE);
		// Создаём объекты сборщиков событий парсеров
		events_t serverEvents, clientEvents;
		// Подписываем сборщики событий на все функции обратного вызова парсеров
		this->attach(* server, serverEvents);
		// Подписываем сборщик событий клиента
		this->attach(* client, clientEvents);
		// Соединяем парсеры каналами записи
		this->connect(* client, * server);
		// Выполняем рукопожатие соединения
		this->handshake(* client, * server);
		// Выделяем идентификатор нового потока клиента
		const uint32_t sid = client->nextStreamId();
		// Формируем заголовки запроса
		std::vector <h2::hpack::field_t> fields;
		// Дописываем псевдо-заголовок метода запроса
		fields.emplace_back(":method", "POST");
		// Дописываем псевдо-заголовок схемы запроса
		fields.emplace_back(":scheme", "https");
		// Дописываем псевдо-заголовок адресата запроса
		fields.emplace_back(":authority", "example.com");
		// Дописываем псевдо-заголовок пути запроса
		fields.emplace_back(":path", "/");
		// Открываем поток (тело последует)
		client->sendHeaders(sid, fields, false);
		// Определяем идентификатор потока проверяемого кадра
		const uint8_t target = ((variant == 0) ? static_cast <uint8_t> (sid) : 0x00);
		// Формируем кадр WINDOW_UPDATE с нулевым инкрементом
		const uint8_t update[] = {
			0x00, 0x00, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00, target,
			0x00, 0x00, 0x00, 0x00
		};
		// Выполняем разбор кадра WINDOW_UPDATE на сервере
		server->parse(update, sizeof(update));
		// Если проверяется нулевой инкремент на потоке
		if(variant == 0){
			// Проверяем что соединение осталось живо
			ASSERT_FALSE(serverEvents.errorFired);
			// Проверяем что поток сброшен
			ASSERT_EQ(serverEvents.closes.size(), 1u);
			// Проверяем код сброса потока
			ASSERT_EQ(serverEvents.closes.front().second, parser_http2_t::error_t::PROTOCOL_ERROR);
		// Если проверяется нулевой инкремент на соединении
		} else {
			// Проверяем что зафиксирована ошибка уровня соединения
			ASSERT_TRUE(serverEvents.errorFired);
			// Проверяем код ошибки уровня соединения
			ASSERT_EQ(serverEvents.errorCode, parser_http2_t::error_t::PROTOCOL_ERROR);
		}
	}
}

/**
 * @brief Метод проверки отклонения Dynamic Table Size Update не в начале блока (RFC 7541 §4.2)
 *
 */
TEST(Http2Hpack, SizeUpdateNotAtBlockStartTest){
	// Создаём объект кодера
	h2::hpack::encoder_t encoder;
	// Создаём объект декодера
	h2::hpack::decoder_t decoder;
	// Формируем список кодируемых заголовков
	std::vector <h2::hpack::field_t> fields;
	// Дописываем обычный заголовок
	fields.emplace_back("x-first", "1");
	// Буфер закодированного блока
	std::string block;
	// Кодируем блок заголовков
	encoder.encode(fields, block, false);
	// Дописываем Dynamic Table Size Update в середину блока (паттерн 001xxxxx)
	block.push_back(static_cast <char> (0x20));
	// Формируем второй список кодируемых заголовков
	std::vector <h2::hpack::field_t> tail;
	// Дописываем ещё один заголовок после запрещённого обновления
	tail.emplace_back("x-second", "2");
	// Буфер второй части блока
	std::string rest;
	// Кодируем вторую часть блока
	encoder.encode(tail, rest, false);
	// Дописываем вторую часть блока
	block.append(rest);
	// Список декодированных заголовков
	std::vector <h2::hpack::field_view_t> decoded;
	// Код ошибки протокола
	h2::error_t err = h2::error_t::NO_ERROR;
	// Проверяем что блок отвергнут
	ASSERT_EQ(decoder.decode(block, decoded, 0, err), h2::status_t::ERROR);
	// Проверяем что зафиксирована ошибка состояния HPACK
	ASSERT_EQ(err, h2::error_t::COMPRESSION_ERROR);
}

/**
 * @brief Метод проверки сигнализации серии изменений размера таблицы (RFC 7541 §4.2)
 *
 */
TEST(Http2Hpack, TableSizeSeriesTest){
	// Создаём объект кодера
	h2::hpack::encoder_t encoder;
	// Уменьшаем размер таблицы
	encoder.setMaxTableSize(0);
	// Возвращаем размер таблицы обратно
	encoder.setMaxTableSize(4096);
	// Буфер закодированного блока
	std::string block;
	// Формируем список кодируемых заголовков
	std::vector <h2::hpack::field_t> fields;
	// Дописываем заголовок
	fields.emplace_back("x-a", "1");
	// Кодируем блок заголовков
	encoder.encode(fields, block, false);
	/**
	 * Кодер обязан сигнализировать наименьший размер серии и только затем итоговый:
	 * первый байт - update со значением 0, следом - update со значением 4096
	 */
	ASSERT_GE(block.size(), 4u);
	// Проверяем что первым идёт обновление наименьшего размера серии
	ASSERT_EQ(static_cast <uint8_t> (block[0]), 0x20);
	// Проверяем что следом идёт обновление итогового размера
	ASSERT_EQ(static_cast <uint8_t> (block[1]), 0x3F);
	// Создаём объект декодера
	h2::hpack::decoder_t decoder;
	// Список декодированных заголовков
	std::vector <h2::hpack::field_view_t> decoded;
	// Код ошибки протокола
	h2::error_t err = h2::error_t::NO_ERROR;
	// Проверяем что декодер принимает серию обновлений в начале блока
	ASSERT_EQ(decoder.decode(block, decoded, 0, err), h2::status_t::OK);
	// Проверяем что заголовок декодирован
	ASSERT_EQ(decoded.size(), 1u);
	// Проверяем название декодированного заголовка
	ASSERT_EQ(decoded.front().name, "x-a");
}

/**
 * @brief Метод проверки адаптивной индексации: разовые значения в таблицу не попадают
 *
 * @details Заголовок с разовым значением, попав в динамическую таблицу, вытесняет
 *          из неё повторяющиеся заголовки - на следующем блоке их приходится
 *          передавать литералами заново, и таблица входит в постоянное вытеснение
 *          сама себя. Кодер обязан заносить в таблицу только то, что уже встречалось
 *
 */
/**
 * @brief Метод проверки полноты индекса статической таблицы
 *
 * @details Индекс статической таблицы ключуется хешем названия и хранит диапазон
 *          записей с этим названием. Столкновение хешей при построении потеряло бы
 *          запись молча: полное совпадение перестало бы находиться, а заголовок
 *          кодировался бы литералом вместо одного октета
 *
 */
TEST(Http2Hpack, StaticIndexCoverageTest){
	/**
	 * Выполняем перебор всех записей статической таблицы
	 */
	for(size_t i = 1; i <= h2::hpack::STATIC_TABLE_SIZE; i++){
		// Получаем очередную запись статической таблицы
		const h2::hpack::static_entry_t * entry = h2::hpack::staticTable(i);
		// Проверяем что запись получена
		ASSERT_NE(entry, nullptr);
		// Записи без значения индексом полного совпадения не кодируются
		if(entry->value.empty())
			// Переходим к следующей записи
			continue;
		// Создаём чистый кодер на каждую запись
		h2::hpack::encoder_t encoder;
		// Отключаем определение чувствительных заголовков
		encoder.sensitiveHeuristic(false);
		// Буфер закодированного блока
		std::string block;
		// Формируем список кодируемых заголовков
		std::vector <h2::hpack::field_t> fields;
		// Дописываем запись статической таблицы как есть
		fields.emplace_back(std::string(entry->name), std::string(entry->value));
		// Кодируем блок заголовков
		encoder.encode(fields, block, true);
		/**
		 * Полное совпадение обязано кодироваться одним октетом с индексом:
		 * старший бит 1 (RFC 7541 §6.1), значение префикса - номер записи
		 */
		ASSERT_EQ(block.size(), 1u);
		ASSERT_EQ((static_cast <uint8_t> (block[0]) & 0x80), 0x80);
		ASSERT_EQ((static_cast <uint8_t> (block[0]) & 0x7F), i);
	}
}

/**
 * @brief Метод сверки индексов динамической таблицы с полным перебором
 *
 * @details Таблица индексирована дважды: по хешу пары название-значение для полного
 *          совпадения и по хешу названия для ссылки только на название. Оба индекса
 *          обязаны давать в точности тот же результат, что и перебор записей,
 *          при любом чередовании вставок и вытеснений
 *
 */
TEST(Http2Hpack, DynamicTableIndexTest){
	// Названия с повторами: в таблице должны копиться одноимённые записи
	const char * names[] = {":path", "cookie", "set-cookie", "x-a", "x-b", "user-agent", "etag"};
	// Создаём объект кодера ради доступа к его таблице
	h2::hpack::encoder_t encoder;
	// Получаем динамическую таблицу кодера
	h2::hpack::dynamic_table_t & table = encoder.table();
	// Состояние генератора псевдослучайной последовательности
	uint64_t state = 20260726;
	/**
	 * Выполняем чередование вставок и сверок
	 */
	for(size_t round = 0; round < 2000; round++){
		// Продвигаем состояние генератора
		state = ((state * 6364136223846793005ULL) + 1442695040888963407ULL);
		// Добавляем в таблицу очередную запись
		table.add(names[(state >> 33) % 7], ("v-" + std::to_string((state >> 13) % 400)));
		// Продвигаем состояние генератора
		state = ((state * 6364136223846793005ULL) + 1442695040888963407ULL);
		// Формируем название искомого заголовка
		const std::string name = names[(state >> 33) % 7];
		// Формируем значение искомого заголовка
		const std::string value = ("v-" + std::to_string((state >> 13) % 400));
		// Индекс совпадения по названию, полученный индексом
		uint64_t indexName = 0;
		// Выполняем поиск по индексу
		const uint64_t found = table.find(name, value, indexName);
		// Индекс полного совпадения, полученный перебором
		uint64_t bruteFull = 0;
		// Индекс совпадения по названию, полученный перебором
		uint64_t bruteName = 0;
		/**
		 * Выполняем поиск полным перебором записей таблицы
		 */
		for(size_t i = 1; i <= table.count(); i++){
			// Получаем очередную запись таблицы
			const h2::hpack::field_t * entry = table.at(i);
			// Если запись не получена либо название не совпало
			if((entry == nullptr) || (entry->name != name))
				// Переходим к следующей записи
				continue;
			// Запоминаем первое совпадение по названию
			if(bruteName == 0)
				// Запоминаем индекс совпадения по названию
				bruteName = i;
			// Если значение совпало и полное совпадение ещё не найдено
			if((bruteFull == 0) && (entry->value == value))
				// Запоминаем индекс полного совпадения
				bruteFull = i;
		}
		// Проверяем совпадение полного поиска с перебором
		ASSERT_EQ(found, bruteFull);
		// Проверяем совпадение поиска по названию с перебором
		ASSERT_EQ(indexName, bruteName);
	}
	// Проверяем что вытеснение действительно происходило
	ASSERT_LT(table.count(), 2000u);
}

TEST(Http2Hpack, AdaptiveIndexingTest){
	// Создаём объект кодера
	h2::hpack::encoder_t encoder;
	// Отключаем определение чувствительных заголовков: оно к проверке отношения не имеет
	encoder.sensitiveHeuristic(false);
	// Буфер закодированного блока
	std::string block;
	/**
	 * Кодируем сотню заголовков с уникальными значениями: этого заведомо хватает,
	 * чтобы кольцо истории заполнилось целиком и прогрев закончился
	 */
	for(size_t i = 0; i < 100; i++){
		// Очищаем буфер закодированного блока
		block.clear();
		// Формируем список кодируемых заголовков
		std::vector <h2::hpack::field_t> fields;
		// Дописываем заголовок с уникальным значением
		fields.emplace_back("x-request-id", ("id-" + std::to_string(i)));
		// Кодируем блок заголовков
		encoder.encode(fields, block, true);
	}
	// Очищаем буфер закодированного блока
	block.clear();
	// Формируем список с ещё одним разовым значением
	std::vector <h2::hpack::field_t> fresh;
	// Дописываем заголовок с новым уникальным значением
	fresh.emplace_back("x-request-id", "id-fresh");
	// Кодируем блок заголовков
	encoder.encode(fresh, block, true);
	// Проверяем что блок не пустой
	ASSERT_FALSE(block.empty());
	/**
	 * Проверяем выбранное представление по старшим битам первого байта:
	 * 01xxxxxx - Literal with Incremental Indexing (RFC 7541 §6.2.1), заголовок
	 * заносится в таблицу; всё остальное - представления без занесения.
	 * Разовое значение после прогрева индексироваться не должно
	 */
	ASSERT_NE((static_cast <uint8_t> (block[0]) & 0xC0), 0x40);
	// Создаём объект кодера для повторяющегося значения
	h2::hpack::encoder_t repeated;
	// Отключаем определение чувствительных заголовков
	repeated.sensitiveHeuristic(false);
	/**
	 * Кодируем двести заголовков с одним и тем же значением
	 */
	for(size_t i = 0; i < 200; i++){
		// Очищаем буфер закодированного блока
		block.clear();
		// Формируем список кодируемых заголовков
		std::vector <h2::hpack::field_t> fields;
		// Дописываем заголовок с постоянным значением
		fields.emplace_back("x-request-id", "constant");
		// Кодируем блок заголовков
		repeated.encode(fields, block, true);
	}
	// Повторяющееся значение обязано попасть в таблицу ровно одной записью
	ASSERT_EQ(repeated.table().count(), 1u);
	/**
	 * Проверяем что выключение режима возвращает индексацию всего подряд:
	 * тот же поток разовых значений обязан заполнить таблицу
	 */
	h2::hpack::encoder_t plain;
	// Отключаем определение чувствительных заголовков
	plain.sensitiveHeuristic(false);
	// Отключаем адаптивную индексацию
	plain.adaptiveIndexing(false);
	/**
	 * Кодируем сотню заголовков с уникальными значениями
	 */
	for(size_t i = 0; i < 100; i++){
		// Очищаем буфер закодированного блока
		block.clear();
		// Формируем список кодируемых заголовков
		std::vector <h2::hpack::field_t> fields;
		// Дописываем заголовок с уникальным значением
		fields.emplace_back("x-request-id", ("id-" + std::to_string(i)));
		// Кодируем блок заголовков
		plain.encode(fields, block, true);
	}
	// Очищаем буфер закодированного блока
	block.clear();
	// Кодируем блок заголовков с новым уникальным значением
	plain.encode(fresh, block, true);
	// Проверяем что блок не пустой
	ASSERT_FALSE(block.empty());
	// Без адаптивной индексации разовое значение обязано заноситься в таблицу
	ASSERT_EQ((static_cast <uint8_t> (block[0]) & 0xC0), 0x40);
	// Таблица при этом обязана быть заполнена заметно плотнее
	ASSERT_GT(plain.table().count(), encoder.table().count());
}

/**
 * @brief Метод проверки согласованности решения об индексации с представлением
 *
 * @details Декодер пира добавляет запись в динамическую таблицу по представлению:
 *          Literal with Incremental Indexing добавляет, Literal without Indexing нет.
 *          Если кодер выберет представление, не соответствующее своему решению,
 *          таблицы разъедутся и все последующие индексы станут указывать не туда
 *
 */
TEST(Http2Hpack, AdaptiveIndexingSyncTest){
	// Создаём объект кодера
	h2::hpack::encoder_t encoder;
	// Отключаем определение чувствительных заголовков
	encoder.sensitiveHeuristic(false);
	// Создаём объект декодера
	h2::hpack::decoder_t decoder;
	// Список декодированных заголовков
	std::vector <h2::hpack::field_view_t> decoded;
	// Код ошибки протокола
	h2::error_t err = h2::error_t::NO_ERROR;
	/**
	 * Прогоняем поток блоков через пару кодер-декодер: часть значений уникальна,
	 * часть повторяется, поэтому кодер выберет оба представления
	 */
	for(size_t i = 0; i < 300; i++){
		// Буфер закодированного блока
		std::string block;
		// Формируем список кодируемых заголовков
		std::vector <h2::hpack::field_t> fields;
		// Дописываем заголовок с постоянным значением
		fields.emplace_back("x-constant", "value");
		// Дописываем заголовок с разовым значением
		fields.emplace_back("x-unique", ("id-" + std::to_string(i)));
		// Кодируем блок заголовков
		encoder.encode(fields, block, true);
		// Проверяем что блок декодирован без ошибок
		ASSERT_EQ(decoder.decode(block, decoded, 0, err), h2::status_t::OK);
		// Проверяем что декодированы оба заголовка
		ASSERT_EQ(decoded.size(), 2u);
		// Проверяем значение постоянного заголовка
		ASSERT_EQ(decoded[0].value, "value");
		// Проверяем значение разового заголовка
		ASSERT_EQ(decoded[1].value, ("id-" + std::to_string(i)));
		/**
		 * Таблицы кодера и декодера обязаны совпадать по числу записей: расхождение
		 * означает, что представление разошлось с решением об индексации
		 */
		ASSERT_EQ(encoder.table().count(), decoder.table().count());
	}
}

/**
 * @brief Метод проверки порядка секции трейлеров относительно недоотправленного тела
 *
 */
TEST_F(ParserHttp2Fixture, TrailersAfterPendingBodyTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Получаем параметры SETTINGS клиента
	auto settings = client->settings();
	/**
	 * Закрываем начальное окно приёма клиента: тело ответа осядет в буфере отправки
	 * сервера, и секция трейлеров окажется готова раньше, чем данные уйдут в сеть
	 */
	settings.windowSize = 0;
	// Применяем параметры SETTINGS клиента
	client->settings(settings);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/stream");
	// Отправляем запрос с завершением потока
	client->sendHeaders(sid, fields, true);
	// Формируем заголовки ответа сервера
	headers_t response(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Отправляем заголовки ответа без завершения потока
	server->sendHeaders(sid, response, false);
	// Формируем тело ответа
	const std::string body(4096, 'x');
	// Передаём тело: окно закрыто, поэтому данные осядут в буфере отправки
	ASSERT_EQ(server->sendData(sid, body.data(), body.size(), false), body.size());
	// Проверяем что тело клиенту ещё не доставлено
	ASSERT_TRUE(clientEvents.bodies[sid].empty());
	// Формируем секцию трейлеров
	std::vector <h2::hpack::field_t> trailers;
	// Дописываем заголовок секции трейлеров
	trailers.emplace_back("x-checksum", "deadbeef");
	// Отправляем секцию трейлеров с завершением потока
	server->sendHeaders(sid, trailers, true);
	// Проверяем что трейлеры не обогнали тело и клиенту пока не доставлены
	ASSERT_TRUE(clientEvents.headers.empty() || (std::get <3> (clientEvents.headers.back()) != parser_t::part_t::TRAILER));
	// Открываем начальное окно приёма клиента
	settings.windowSize = 65535;
	// Применяем параметры SETTINGS клиента
	client->settings(settings);
	// Отправляем обновлённые параметры: сервер дошлёт тело, а затем трейлеры
	client->sendSettings();
	// Проверяем что тело доставлено полностью
	ASSERT_EQ(clientEvents.bodies[sid].size(), body.size());
	// Проверяем что секция трейлеров доставлена
	ASSERT_FALSE(clientEvents.headers.empty());
	// Проверяем что последним доставлен именно трейлер
	ASSERT_EQ(std::get <3> (clientEvents.headers.back()), parser_t::part_t::TRAILER);
	// Проверяем название доставленного трейлера
	ASSERT_EQ(std::get <1> (clientEvents.headers.back()), "x-checksum");
	// Проверяем что приём сообщения завершён
	ASSERT_EQ(std::get <1> (clientEvents.phases.back()), parser_t::phase_t::END);
	// Проверяем что завершено именно сообщение целиком
	ASSERT_EQ(std::get <2> (clientEvents.phases.back()), parser_t::part_t::NONE);
	// Проверяем что соединение живо
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
	// Проверяем статус сервера
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки запрета тела в потоке, не готовом его принимать (RFC 9113 §5.1)
 *
 */
TEST_F(ParserHttp2Fixture, DataOnReservedStreamTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщики событий на все функции обратного вызова парсеров
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/index.html");
	// Отправляем запрос без завершения потока
	client->sendHeaders(sid, fields, false);
	// Формируем заголовки обещанного запроса
	std::vector <h2::hpack::field_t> promise;
	// Дописываем псевдо-заголовок метода обещанного запроса
	promise.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы обещанного запроса
	promise.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок пути обещанного запроса
	promise.emplace_back(":path", "/style.css");
	// Дописываем псевдо-заголовок авторитета обещанного запроса
	promise.emplace_back(":authority", "example.com");
	// Анонсируем server push
	const uint32_t pushed = server->sendPushPromise(sid, promise);
	// Проверяем что push-поток зарезервирован
	ASSERT_NE(pushed, 0u);
	// Формируем тело обещанного ответа
	const std::string body(64, 'z');
	/**
	 * Приложение ошибается порядком: тело раньше заголовков ответа. Поток
	 * зарезервирован, но ещё не открыт, поэтому данные приниматься не должны
	 */
	ASSERT_EQ(server->sendData(pushed, body.data(), body.size(), true), 0u);
	// Проверяем что клиенту тело не доставлено
	ASSERT_TRUE(clientEvents.bodies[pushed].empty());
	// Проверяем что соединение осталось живо
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
	// Формируем заголовки обещанного ответа
	headers_t response(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Отправляем заголовки обещанного ответа
	server->sendHeaders(pushed, response, false);
	// После открытия потока тело принимается штатно
	ASSERT_EQ(server->sendData(pushed, body.data(), body.size(), true), body.size());
	// Проверяем что тело доставлено клиенту
	ASSERT_EQ(clientEvents.bodies[pushed].size(), body.size());
}

/**
 * @brief Метод проверки учёта выданного вручную кредита окна приёма (RFC 9113 §6.9)
 *
 */
TEST_F(ParserHttp2Fixture, ManualWindowUpdateAccountedTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Получаем параметры соединения сервера
	parser_http2_t::settings_t settings = server->settings();
	// Поднимаем предельный размер кадра, чтобы тело пришло одним кадром DATA
	settings.maxFrameSize = (1024 * 1024);
	// Применяем параметры соединения сервера
	server->settings(settings);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "POST");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/upload");
	// Открываем поток (тело последует)
	client->sendHeaders(sid, fields, false);
	/**
	 * Вручную выдаём пиру кредит окна приёма соединения и потока: сервер обязан
	 * помнить собственное разрешение, иначе тело в объявленных границах порвёт
	 * соединение по исчерпанию окна
	 */
	server->sendWindowUpdate(0, 200000);
	// Выдаём кредит окна приёма потока
	server->sendWindowUpdate(sid, 200000);
	/**
	 * Тело приходит одним кадром, заведомо превышающим окно приёма по умолчанию
	 * (65535 октет): автоматическое пополнение окна между кадрами тут не работает,
	 * поэтому проверяется именно учёт выданного вручную кредита
	 */
	const std::string body(100000, 'x');
	// Формируем кадр DATA с телом потока
	const std::string data = ::frame(0x00, 0x01, sid, body);
	// Выполняем разбор кадра DATA на сервере
	server->parse(data.data(), data.size());
	// Проверяем что ошибка уровня соединения не зафиксирована
	ASSERT_FALSE(serverEvents.errorFired);
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
	// Проверяем что тело доставлено целиком
	ASSERT_EQ(serverEvents.bodies[sid], body);
}

/**
 * @brief Метод проверки отказа от заведомо ошибочного WINDOW_UPDATE
 *
 */
TEST_F(ParserHttp2Fixture, ManualWindowUpdateRejectedTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Отправляем preface сервера
	server->sendPreface();
	// Запоминаем объём исходящих байтов до попыток отправки WINDOW_UPDATE
	const size_t pending = server->pending().size();
	// Нулевой инкремент пир обязан считать ошибкой - кадр отправляться не должен
	server->sendWindowUpdate(0, 0);
	// Проверяем что кадр не отправлен
	ASSERT_EQ(server->pending().size(), pending);
	// Кредит несуществующему потоку пир вправе считать ошибкой - кадр не отправляем
	server->sendWindowUpdate(1, 100);
	// Проверяем что кадр не отправлен
	ASSERT_EQ(server->pending().size(), pending);
	// Кредит окну соединения отправляется штатно
	server->sendWindowUpdate(0, 100);
	// Проверяем что кадр WINDOW_UPDATE добавлен в исходящие байты
	ASSERT_EQ(server->pending().size(), (pending + 13));
}

/**
 * @brief Метод проверки отказа от WINDOW_UPDATE с инкрементом вне диапазона (RFC 9113 §6.9)
 *
 */
TEST_F(ParserHttp2Fixture, ManualWindowUpdateOversizedTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "POST");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/upload");
	// Открываем поток (тело последует)
	client->sendHeaders(sid, fields, false);
	/**
	 * Расходуем часть окна приёма потока, но меньше половины - автоматическое
	 * пополнение при такой просадке ещё не срабатывает
	 */
	const std::string data = ::frame(0x00, 0x00, sid, std::string(16384, 'x'));
	// Выполняем разбор кадра DATA на сервере
	server->parse(data.data(), data.size());
	// Получаем параметры соединения сервера
	parser_http2_t::settings_t settings = server->settings();
	// Обнуляем анонсируемое начальное окно приёма потока
	settings.windowSize = 0;
	// Применяем параметры соединения сервера
	server->settings(settings);
	/**
	 * Снижение анонсируемого начального окна сдвигает окна приёма всех открытых
	 * потоков на дельту (§6.9.2), уводя окно этого потока в минус
	 */
	server->sendSettings();
	// Проверяем что соединение осталось живо после смены параметров
	ASSERT_TRUE(clientEvents.closes.empty());
	/**
	 * Инкремент вне диапазона на отрицательном окне укладывается в проверку суммы,
	 * а сборка кадра снимет reserved-бит и отправит пиру нулевой инкремент, который
	 * тот обязан считать ошибкой
	 */
	server->sendWindowUpdate(sid, 0x80000000);
	// Проверяем что кадр не отправлен и поток у клиента не сброшен
	ASSERT_TRUE(clientEvents.closes.empty());
	// Проверяем что ошибка уровня соединения у клиента не зафиксирована
	ASSERT_FALSE(clientEvents.errorFired);
	// Проверяем что соединение осталось живо
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки сохранности буфера тела при реентрантном разборе
 *
 */
TEST_F(ParserHttp2Fixture, NestedParseKeepsBodyViewTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Собранное обработчиком тело потока
	std::string collected;
	// Формируем кадр PING, который обработчик подаст на разбор реентрантно
	const std::string nested = ::frame(0x06, 0x00, 0, std::string(8, '\x00'));
	/**
	 * Обработчик тела реентрантно скармливает парсеру новые байты, а затем
	 * дочитывает выданный ему буфер: вложенное дописывание не должно
	 * перевыделять входной буфер под уже отданным наружу указателем
	 */
	server->on(parser_http2_t::data_callback_t([&](const uint32_t sid, const void * buffer, const size_t size, const bool endStream) noexcept -> bool {
		// Подаём дополнительные байты на разбор изнутри обработчика
		server->parse(nested.data(), nested.size());
		// Дочитываем выданный буфер тела уже после вложенного разбора
		collected.append(static_cast <const char *> (buffer), size);
		// Не используемые параметры
		(void) sid;
		// Не используемый параметр завершения потока
		(void) endStream;
		// Продолжаем разбор
		return true;
	}));
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "POST");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/upload");
	// Открываем поток (тело последует)
	client->sendHeaders(sid, fields, false);
	// Формируем тело потока
	const std::string body(4096, 'q');
	// Формируем кадр DATA с телом потока
	const std::string data = ::frame(0x00, 0x01, sid, body);
	// Выполняем разбор кадра DATA на сервере
	server->parse(data.data(), data.size());
	// Проверяем что тело прочитано после вложенного разбора без искажений
	ASSERT_EQ(collected, body);
	// Проверяем что ошибка уровня соединения не зафиксирована
	ASSERT_FALSE(serverEvents.errorFired);
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки пополнения rate-лимита при скачке часов вперёд
 *
 */
TEST_F(ParserHttp2Fixture, RatelimClockJumpTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий сервера
	events_t serverEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Формируем лимиты безопасности с малым запасом управляющих кадров
	parser_http2_t::limits_t limits;
	// Устанавливаем стартовый запас лимита частоты управляющих фреймов
	limits.ctrlLimitBurst = 4;
	// Устанавливаем пополнение лимита частоты управляющих фреймов
	limits.ctrlLimitRate = 4;
	// Применяем лимиты безопасности
	server->limits(limits);
	// Отправляем preface сервера
	server->sendPreface();
	// Формируем клиентский preface
	std::string input(h2::proto::PREFACE);
	// Дописываем пустой кадр SETTINGS клиента
	input += ::frame(0x04, 0x00, 0, "");
	// Выполняем разбор клиентского preface
	server->parse(input.data(), input.size());
	// Формируем кадр PING
	const std::string ping = ::frame(0x06, 0x00, 0, std::string(8, '\x00'));
	// Расходуем остаток стартового запаса токенов (один уже списан на SETTINGS клиента)
	for(uint32_t i = 0; i < 3; i++)
		// Выполняем разбор кадра PING на сервере
		server->parse(ping.data(), ping.size());
	// Проверяем что стартовый запас израсходован без ошибки
	ASSERT_FALSE(serverEvents.errorFired);
	/**
	 * Сообщаем скачок часов далеко вперёд: произведение скорости пополнения на
	 * число прошедших секунд переполняет счётчик и обнуляет пополнение, из-за
	 * чего парсер рвёт соединение на первом же следующем управляющем кадре
	 */
	server->updateTime(static_cast <uint64_t> (1) << 63);
	// Расходуем восстановленный запас токенов целиком
	for(uint32_t i = 0; i < 4; i++)
		// Выполняем разбор кадра PING на сервере
		server->parse(ping.data(), ping.size());
	// Проверяем что запас токенов восстановлен и соединение осталось живо
	ASSERT_FALSE(serverEvents.errorFired);
	// Проверяем что соединение осталось живо
	ASSERT_EQ(server->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки замещающей семантики сигнала приоритета (RFC 9218 §4)
 *
 */
TEST_F(ParserHttp2Fixture, PriorityUpdateReplacesDefaultsTest){
	/**
	 * Сигнал задаёт приоритет целиком: [u=3] без признака [i] обязан снять
	 * инкрементальность, выставленную прежним сигналом. Проверяем обе ветки -
	 * без обновления потоки обслуживаются вперемежку, с обновлением последовательно
	 */
	for(uint32_t variant = 0; variant < 2; variant++){
		// Создаём объект парсера сервера
		auto server = this->make(direct_t::REQUEST);
		// Создаём объект парсера клиента
		auto client = this->make(direct_t::RESPONSE);
		// Получаем параметры SETTINGS клиента
		auto settings = client->settings();
		/**
		 * Закрываем начальное окно приёма клиента: сервер поставит тела обоих потоков
		 * в очередь, но не отправит их, пока окно закрыто. Проверяется именно порядок
		 * планирования, а не порядок постановки в очередь
		 */
		settings.windowSize = 0;
		// Применяем параметры SETTINGS клиента
		client->settings(settings);
		// Создаём объекты сборщиков событий парсеров
		events_t serverEvents, clientEvents;
		// Подписываем сборщик событий сервера
		this->attach(* server, serverEvents);
		// Подписываем сборщик событий клиента
		this->attach(* client, clientEvents);
		// Соединяем парсеры каналами записи
		this->connect(* client, * server);
		// Выполняем рукопожатие соединения
		this->handshake(* client, * server);
		// Порядок, в котором сервер отдаёт тела потоков
		std::vector <uint32_t> order;
		// Устанавливаем функцию обратного вызова тела на клиенте для сбора порядка отдачи
		client->on(parser_http2_t::data_callback_t([&order, &clientEvents](const uint32_t sid, const void * buffer, const size_t size, const bool) noexcept -> bool {
			// Если поток ещё не отмечен последним в порядке отдачи
			if(order.empty() || (order.back() != sid))
				// Запоминаем поток, отдающий данные
				order.push_back(sid);
			// Собираем фрагмент тела потока (функция обратного вызова фикстуры замещена)
			clientEvents.bodies[sid].append(static_cast <const char *> (buffer), size);
			// Продолжаем разбор
			return true;
		}));
		// Формируем заголовки запроса с инкрементальной доставкой (RFC 9218 §5)
		std::vector <h2::hpack::field_t> fields;
		// Дописываем псевдо-заголовок метода запроса
		fields.emplace_back(":method", "GET");
		// Дописываем псевдо-заголовок схемы запроса
		fields.emplace_back(":scheme", "https");
		// Дописываем псевдо-заголовок адресата запроса
		fields.emplace_back(":authority", "example.com");
		// Дописываем псевдо-заголовок пути запроса
		fields.emplace_back(":path", "/data");
		// Дописываем заголовок расширенного приоритета с инкрементальной доставкой
		fields.emplace_back("priority", "u=3, i");
		// Выделяем идентификатор первого потока клиента
		const uint32_t first = client->nextStreamId();
		// Открываем первый поток
		client->sendHeaders(first, fields, true);
		// Выделяем идентификатор второго потока клиента
		const uint32_t second = client->nextStreamId();
		// Открываем второй поток
		client->sendHeaders(second, fields, true);
		// Формируем заголовки ответа первого потока
		headers_t firstResponse(std::make_unique <response_t> (version_t::HTTP2, 200));
		// Отправляем заголовки ответа первого потока
		server->sendHeaders(first, firstResponse, false);
		// Формируем заголовки ответа второго потока
		headers_t secondResponse(std::make_unique <response_t> (version_t::HTTP2, 200));
		// Отправляем заголовки ответа второго потока
		server->sendHeaders(second, secondResponse, false);
		// Формируем тело ответа, не помещающееся в один кадр
		const std::string body(24 * 1024, 'z');
		// Ставим тело в очередь отправки первого потока
		server->sendData(first, body.data(), body.size(), true);
		// Ставим тело в очередь отправки второго потока
		server->sendData(second, body.data(), body.size(), true);
		// Если проверяется ветка с обновлением приоритета
		if(variant == 1){
			// Отправляем сигнал приоритета первого потока без признака инкрементальности
			client->sendPriority(first, 3, false);
			// Отправляем сигнал приоритета второго потока без признака инкрементальности
			client->sendPriority(second, 3, false);
		}
		// Открываем начальное окно приёма клиента
		settings.windowSize = 65535;
		// Применяем параметры SETTINGS клиента
		client->settings(settings);
		// Отправляем обновлённые параметры: сервер сдвинет окна потоков и прокачает отправку
		client->sendSettings();
		// Проверяем что тела обоих потоков доставлены полностью
		ASSERT_EQ(clientEvents.bodies[first].size(), body.size());
		// Проверяем размер тела второго потока
		ASSERT_EQ(clientEvents.bodies[second].size(), body.size());
		// Если проверяется ветка без обновления приоритета
		if(variant == 0)
			// Инкрементальные потоки обязаны обслуживаться вперемежку
			ASSERT_GT(order.size(), 2u);
		// Иначе потоки обязаны обслуживаться последовательно
		else ASSERT_EQ(order.size(), 2u);
	}
}

/**
 * @brief Метод проверки блока заголовков на нашем завершённом потоке (роль клиента)
 *
 * @details Зеркало HeadersOnFinishedStreamTest: поток завершён END_STREAM,
 *          но инициировали его мы сами. Пир закрыл поток и знает об этом,
 *          поэтому блок заголовков на нём - ошибка соединения STREAM_CLOSED
 *          (RFC 9113 §5.1), а не PROTOCOL_ERROR по чётности идентификатора
 *
 */
TEST_F(ParserHttp2Fixture, HeadersOnOwnFinishedStreamTest){
	// Создаём объект парсера клиента (pull-модель: функция записи не установлена)
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера
	events_t clientEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* client, clientEvents);
	// Отправляем preface клиента
	client->sendPreface();
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Открываем поток запроса с завершением потока
	client->sendHeaders(sid, fields, true);
	// Создаём объект кодера заголовков сервера
	h2::hpack::encoder_t encoder;
	// Буфер входящего потока сервера
	std::string input;
	// Дописываем SETTINGS сервера
	input += ::frame(0x04, 0x00, 0, "");
	// Формируем заголовки ответа
	std::vector <h2::hpack::field_t> response;
	// Дописываем псевдо-заголовок статуса ответа
	response.emplace_back(":status", "200");
	// Буфер закодированного блока заголовков
	std::string block;
	// Кодируем блок заголовков ответа
	encoder.encode(response, block, false);
	// Дописываем кадр заголовков ответа с завершением потока
	input += ::frame(0x01, 0x05, sid, block);
	// Подаём входящий поток сервера на разбор
	client->parse(input.data(), input.size());
	// Проверяем что обмен по потоку завершён
	ASSERT_EQ(clientEvents.closes.size(), 1u);
	// Очищаем буфер закодированного блока
	block.clear();
	// Кодируем повторный блок заголовков
	encoder.encode(response, block, false);
	// Формируем кадр заголовков на завершённом потоке
	const std::string late = ::frame(0x01, 0x04, sid, block);
	// Подаём кадр на разбор
	client->parse(late.data(), late.size());
	// Проверяем что зафиксирована ошибка уровня соединения
	ASSERT_EQ(client->status(), parser_t::status_t::ERROR);
	// Проверяем код ошибки уровня соединения
	ASSERT_EQ(client->error(), parser_http2_t::error_t::STREAM_CLOSED);
}

/**
 * @brief Метод проверки блока заголовков на потоке, нами не открывавшемся
 *
 * @details Идентификатор нашего класса, которого мы не использовали, - это
 *          поток в состоянии idle: сервер запросов не шлёт, и такой блок
 *          заголовков остаётся ошибкой PROTOCOL_ERROR (RFC 9113 §5.1.1)
 *
 */
TEST_F(ParserHttp2Fixture, HeadersOnIdleOwnStreamTest){
	// Создаём объект парсера клиента (pull-модель: функция записи не установлена)
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий парсера
	events_t clientEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* client, clientEvents);
	// Отправляем preface клиента
	client->sendPreface();
	// Создаём объект кодера заголовков сервера
	h2::hpack::encoder_t encoder;
	// Буфер входящего потока сервера
	std::string input;
	// Дописываем SETTINGS сервера
	input += ::frame(0x04, 0x00, 0, "");
	// Формируем заголовки ответа
	std::vector <h2::hpack::field_t> response;
	// Дописываем псевдо-заголовок статуса ответа
	response.emplace_back(":status", "200");
	// Буфер закодированного блока заголовков
	std::string block;
	// Кодируем блок заголовков ответа
	encoder.encode(response, block, false);
	// Дописываем кадр заголовков на нечётном потоке, который мы не открывали
	input += ::frame(0x01, 0x04, 7, block);
	// Подаём входящий поток сервера на разбор
	client->parse(input.data(), input.size());
	// Проверяем что зафиксирована ошибка уровня соединения
	ASSERT_EQ(client->status(), parser_t::status_t::ERROR);
	// Проверяем код ошибки уровня соединения
	ASSERT_EQ(client->error(), parser_http2_t::error_t::PROTOCOL_ERROR);
}

/**
 * @brief Метод проверки отсутствия фазы приёма тела у безтелесного сообщения
 *
 * @details Ответы 204 и 304, а равно ответ на HEAD, тела не несут по определению:
 *          отсутствие END_STREAM на блоке заголовков этого не меняет
 *
 */
TEST_F(ParserHttp2Fixture, HeadlessMessageSkipsBodyPhaseTest){
	/**
	 * Проверяем обе ветки безтелесности: статус 204 и ответ на запрос HEAD
	 */
	for(uint32_t variant = 0; variant < 2; variant++){
		// Создаём объект парсера сервера
		auto server = this->make(direct_t::REQUEST);
		// Создаём объект парсера клиента
		auto client = this->make(direct_t::RESPONSE);
		// Создаём объекты сборщиков событий парсеров
		events_t serverEvents, clientEvents;
		// Подписываем сборщик событий сервера
		this->attach(* server, serverEvents);
		// Подписываем сборщик событий клиента
		this->attach(* client, clientEvents);
		// Соединяем парсеры каналами записи
		this->connect(* client, * server);
		// Выполняем рукопожатие соединения
		this->handshake(* client, * server);
		// Выделяем идентификатор нового потока клиента
		const uint32_t sid = client->nextStreamId();
		// Формируем заголовки запроса
		std::vector <h2::hpack::field_t> fields;
		// Дописываем псевдо-заголовок метода запроса
		fields.emplace_back(":method", ((variant == 0) ? "GET" : "HEAD"));
		// Дописываем псевдо-заголовок схемы запроса
		fields.emplace_back(":scheme", "https");
		// Дописываем псевдо-заголовок адресата запроса
		fields.emplace_back(":authority", "example.com");
		// Дописываем псевдо-заголовок пути запроса
		fields.emplace_back(":path", "/index.html");
		// Отправляем запрос с завершением потока
		client->sendHeaders(sid, fields, true);
		// Формируем заголовки ответа
		std::vector <h2::hpack::field_t> response;
		// Дописываем псевдо-заголовок статуса ответа
		response.emplace_back(":status", ((variant == 0) ? "204" : "200"));
		// Если проверяется ответ на запрос HEAD
		if(variant == 1)
			// Дописываем объявленную длину тела, которого не будет
			response.emplace_back("content-length", "100");
		// Отправляем ответ без завершения потока
		server->sendHeaders(sid, response, false);
		// Собранная последовательность фазовых событий клиента
		std::string phases;
		/**
		 * Выполняем сборку последовательности фазовых событий потока
		 */
		for(const auto & item : clientEvents.phases){
			// Если событие относится к другому потоку - пропускаем
			if(std::get <0> (item) != sid)
				// Переходим к следующему событию
				continue;
			// Дописываем фазу события
			phases += ((std::get <1> (item) == parser_t::phase_t::BEGIN) ? "BEGIN:" : "END:");
			/**
			 * Дописываем часть сообщения
			 */
			switch(std::get <2> (item)){
				case parser_t::part_t::BODY: phases += "BODY "; break;
				case parser_t::part_t::HEADERS: phases += "HEADERS "; break;
				case parser_t::part_t::TRAILER: phases += "TRAILER "; break;
				default: phases += "NONE "; break;
			}
		}
		// Фаза приёма тела у безтелесного сообщения открываться не должна
		ASSERT_EQ(phases, "BEGIN:NONE END:HEADERS ");
		// Ошибка уровня соединения зафиксирована быть не должна
		ASSERT_FALSE(clientEvents.errorFired);
	}
}

/**
 * @brief Метод проверки разбора приоритета с параметрами structured fields
 *
 * @details Член словаря вправе нести параметры (RFC 8941 §3.1.2): неизвестные
 *          игнорируются, но само значение члена от этого не отменяется.
 *          Проверяется через планировщик отправки: повышенная срочность
 *          с параметром обязана обслуживаться первой
 *
 */
TEST_F(ParserHttp2Fixture, PriorityParametersIgnoredTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Получаем параметры SETTINGS клиента
	auto settings = client->settings();
	/**
	 * Закрываем начальное окно приёма клиента: сервер поставит тела обоих потоков
	 * в очередь, но не отправит их, пока окно закрыто
	 */
	settings.windowSize = 0;
	// Применяем параметры SETTINGS клиента
	client->settings(settings);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Порядок, в котором сервер отдаёт тела потоков
	std::vector <uint32_t> order;
	// Устанавливаем функцию обратного вызова тела на клиенте для сбора порядка отдачи
	client->on(parser_http2_t::data_callback_t([&order](const uint32_t sid, const void *, const size_t, const bool) noexcept -> bool {
		// Если поток ещё не отмечен последним в порядке отдачи
		if(order.empty() || (order.back() != sid))
			// Запоминаем поток, отдающий данные
			order.push_back(sid);
		// Продолжаем разбор
		return true;
	}));
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/data");
	// Выделяем идентификатор первого потока клиента (срочность по умолчанию)
	const uint32_t first = client->nextStreamId();
	// Открываем первый поток
	client->sendHeaders(first, fields, true);
	// Формируем заголовки запроса повышенной срочности с параметром члена словаря
	std::vector <h2::hpack::field_t> urgent = fields;
	// Дописываем заголовок расширенного приоритета с параметром
	urgent.emplace_back("priority", "u=0;q=0.5");
	// Выделяем идентификатор второго потока клиента
	const uint32_t second = client->nextStreamId();
	// Открываем второй поток с повышенной срочностью
	client->sendHeaders(second, urgent, true);
	// Формируем заголовки ответа первого потока
	headers_t firstResponse(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Отправляем заголовки ответа первого потока
	server->sendHeaders(first, firstResponse, false);
	// Формируем заголовки ответа второго потока
	headers_t secondResponse(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Отправляем заголовки ответа второго потока
	server->sendHeaders(second, secondResponse, false);
	// Формируем тело ответа
	const std::string body(8 * 1024, 'z');
	// Ставим тело в очередь отправки первого потока (срочность по умолчанию)
	server->sendData(first, body.data(), body.size(), true);
	// Ставим тело в очередь отправки второго потока (повышенная срочность)
	server->sendData(second, body.data(), body.size(), true);
	// Проверяем что при закрытом окне приёма ни один поток данных не отдал
	ASSERT_TRUE(order.empty());
	// Открываем начальное окно приёма клиента
	settings.windowSize = 65535;
	// Применяем параметры SETTINGS клиента
	client->settings(settings);
	// Отправляем обновлённые параметры: сервер сдвинет окна потоков и прокачает отправку
	client->sendSettings();
	// Проверяем что оба потока получили данные
	ASSERT_EQ(order.size(), 2u);
	// Проверяем что более срочный поток обслужен первым, несмотря на параметр члена
	ASSERT_EQ(order.front(), second);
}

/**
 * @brief Метод проверки приоритета, объявленного до открытия потока
 *
 * @details Кадр PRIORITY_UPDATE допустим для потока в состоянии idle и вправе
 *          опередить HEADERS (RFC 9218 §7.1): сигнал обязан примениться, когда
 *          поток откроется. Без этого приоритет терялся молча, и планировщик
 *          обслуживал потоки в порядке идентификаторов
 *
 */
TEST_F(ParserHttp2Fixture, PriorityUpdateBeforeStreamTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Получаем параметры SETTINGS клиента
	auto settings = client->settings();
	/**
	 * Закрываем начальное окно приёма клиента: сервер поставит тела обоих потоков
	 * в очередь, но не отправит их, пока окно закрыто
	 */
	settings.windowSize = 0;
	// Применяем параметры SETTINGS клиента
	client->settings(settings);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Порядок, в котором сервер отдаёт тела потоков
	std::vector <uint32_t> order;
	// Устанавливаем функцию обратного вызова тела на клиенте для сбора порядка отдачи
	client->on(parser_http2_t::data_callback_t([&order](const uint32_t sid, const void *, const size_t, const bool) noexcept -> bool {
		// Если поток ещё не отмечен последним в порядке отдачи
		if(order.empty() || (order.back() != sid))
			// Запоминаем поток, отдающий данные
			order.push_back(sid);
		// Продолжаем разбор
		return true;
	}));
	// Формируем заголовки запроса без объявления приоритета
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/data");
	// Выделяем идентификатор первого потока клиента (срочность по умолчанию)
	const uint32_t first = client->nextStreamId();
	// Открываем первый поток
	client->sendHeaders(first, fields, true);
	// Выделяем идентификатор второго потока клиента
	const uint32_t second = client->nextStreamId();
	/**
	 * Объявляем повышенную срочность второго потока до его открытия: на стороне
	 * сервера это поток в состоянии idle, объекта под него ещё нет
	 */
	client->sendPriority(second, 0, false);
	// Открываем второй поток без объявления приоритета в заголовках
	client->sendHeaders(second, fields, true);
	// Формируем заголовки ответа первого потока
	headers_t firstResponse(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Отправляем заголовки ответа первого потока
	server->sendHeaders(first, firstResponse, false);
	// Формируем заголовки ответа второго потока
	headers_t secondResponse(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Отправляем заголовки ответа второго потока
	server->sendHeaders(second, secondResponse, false);
	// Формируем тело ответа
	const std::string body(8 * 1024, 'z');
	// Ставим тело в очередь отправки первого потока (срочность по умолчанию)
	server->sendData(first, body.data(), body.size(), true);
	// Ставим тело в очередь отправки второго потока (срочность объявлена заранее)
	server->sendData(second, body.data(), body.size(), true);
	// Проверяем что при закрытом окне приёма ни один поток данных не отдал
	ASSERT_TRUE(order.empty());
	// Открываем начальное окно приёма клиента
	settings.windowSize = 65535;
	// Применяем параметры SETTINGS клиента
	client->settings(settings);
	// Отправляем обновлённые параметры: сервер сдвинет окна потоков и прокачает отправку
	client->sendSettings();
	// Проверяем что оба потока получили данные
	ASSERT_EQ(order.size(), 2u);
	// Проверяем что поток с заранее объявленной срочностью обслужен первым
	ASSERT_EQ(order.front(), second);
}

/**
 * @brief Метод проверки приоритета обещанного push-потока
 *
 * @details Кадр приоритизирует и поток запроса, и поток push (RFC 9218 §7.1):
 *          обещанный поток клиент вправе приоритизировать, и ошибкой соединения
 *          это не является. Проверяются обе половины: отправитель клиента обязан
 *          кадр выпустить, а сервер - применить его к своему push-потоку
 *
 */
TEST_F(ParserHttp2Fixture, PriorityUpdateOnPushStreamTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Получаем параметры SETTINGS клиента
	auto settings = client->settings();
	// Разрешаем серверу выдавать push
	settings.enablePush = 1;
	// Закрываем начальное окно приёма клиента (проверяется порядок планирования)
	settings.windowSize = 0;
	// Применяем параметры SETTINGS клиента
	client->settings(settings);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Порядок, в котором сервер отдаёт тела потоков
	std::vector <uint32_t> order;
	// Устанавливаем функцию обратного вызова тела на клиенте для сбора порядка отдачи
	client->on(parser_http2_t::data_callback_t([&order](const uint32_t sid, const void *, const size_t, const bool) noexcept -> bool {
		// Если поток ещё не отмечен последним в порядке отдачи
		if(order.empty() || (order.back() != sid))
			// Запоминаем поток, отдающий данные
			order.push_back(sid);
		// Продолжаем разбор
		return true;
	}));
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/index.html");
	// Выделяем идентификатор потока запроса клиента
	const uint32_t sid = client->nextStreamId();
	// Открываем поток запроса
	client->sendHeaders(sid, fields, true);
	// Формируем заголовки обещанного запроса
	std::vector <h2::hpack::field_t> promised = fields;
	// Заменяем путь обещанного запроса
	promised.back().value = "/style.css";
	// Выдаём обещание push на потоке запроса
	const uint32_t pushed = server->sendPushPromise(sid, promised);
	// Обещание обязано быть выдано
	ASSERT_NE(pushed, 0u);
	// Формируем заголовки ответа на запрос
	headers_t response(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Отправляем заголовки ответа на запрос
	server->sendHeaders(sid, response, false);
	// Формируем заголовки ответа обещанного потока
	headers_t pushedResponse(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Отправляем заголовки ответа обещанного потока
	server->sendHeaders(pushed, pushedResponse, false);
	// Формируем тело ответа
	const std::string body(8 * 1024, 'z');
	// Ставим тело в очередь отправки потока запроса (срочность по умолчанию)
	server->sendData(sid, body.data(), body.size(), true);
	// Ставим тело в очередь отправки обещанного потока
	server->sendData(pushed, body.data(), body.size(), true);
	// Повышаем срочность обещанного потока со стороны клиента
	client->sendPriority(pushed, 0, false);
	// Ошибка уровня соединения зафиксирована быть не должна
	ASSERT_FALSE(serverEvents.errorFired);
	// Открываем начальное окно приёма клиента
	settings.windowSize = 65535;
	// Применяем параметры SETTINGS клиента
	client->settings(settings);
	// Отправляем обновлённые параметры: сервер сдвинет окна потоков и прокачает отправку
	client->sendSettings();
	// Проверяем что оба потока получили данные
	ASSERT_EQ(order.size(), 2u);
	// Проверяем что приоритет применился к обещанному потоку
	ASSERT_EQ(order.front(), pushed);
}

/**
 * @brief Метод проверки приоритета push-потока в состоянии idle
 *
 * @details Единственный случай, которому §7.1 предписывает ошибку соединения:
 *          поток, идентификатор которого мы ещё не выдавали. Сторожит границу
 *          послабления, сделанного для обещанных потоков
 *
 */
TEST_F(ParserHttp2Fixture, PriorityUpdateOnIdlePushStreamTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t serverEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, serverEvents);
	// Буфер входящих байтов клиента
	std::string input;
	// Дописываем preface клиента
	input.append(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Собираем пустой кадр параметров соединения
	h2::frame::serialize::settings(input, nullptr, 0, false);
	// Собираем кадр приоритета потока, идентификатор которого мы не выдавали
	h2::frame::serialize::priorityUpdate(input, 100, "u=0");
	// Подаём входящие байты на разбор
	server->parse(input.data(), input.size());
	// Ошибка уровня соединения обязана быть зафиксирована
	ASSERT_TRUE(serverEvents.errorFired);
	// Код ошибки обязан указывать на нарушение протокола
	ASSERT_EQ(serverEvents.errorCode, parser_http2_t::error_t::PROTOCOL_ERROR);
}

/**
 * @brief Метод проверки отклонения клиентом входящего кадра приоритета (RFC 9218 §7.1)
 *
 * @details Приоритет объявляет только клиент: сервер отправлять кадр не вправе,
 *          а получивший его клиент ОБЯЗАН оборвать соединение. Отвергается сам
 *          факт кадра, а не его содержимое, поэтому кадр подаётся по открытому
 *          потоку самого клиента: придраться в нём больше не к чему, и ошибка
 *          не вправе объясняться ничем, кроме роли получателя
 *
 */
TEST_F(ParserHttp2Fixture, PriorityUpdateRejectedByClientTest){
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объект сборщика событий клиента
	events_t clientEvents;
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Отправляем свой preface
	client->sendPreface();
	// Формируем пустой кадр SETTINGS сервера
	std::string settings;
	// Собираем пустой кадр параметров соединения
	h2::frame::serialize::settings(settings, nullptr, 0, false);
	// Подаём параметры соединения на разбор
	client->parse(settings.data(), settings.size());
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Открываем поток запроса без завершения (поток переходит в состояние open)
	client->sendHeaders(sid, fields, false);
	// Буфер кадра приоритета
	std::string input;
	// Собираем кадр приоритета по открытому потоку самого клиента
	h2::frame::serialize::priorityUpdate(input, sid, "u=0");
	// Подаём кадр приоритета на разбор
	client->parse(input.data(), input.size());
	// Ошибка уровня соединения обязана быть зафиксирована
	ASSERT_TRUE(clientEvents.errorFired);
	// Код ошибки обязан указывать на нарушение протокола
	ASSERT_EQ(clientEvents.errorCode, parser_http2_t::error_t::PROTOCOL_ERROR);
}

/**
 * @brief Метод проверки запрета серверу отправлять кадр приоритета (RFC 9218 §7.1)
 *
 * @details Серверу отправка кадра запрещена прямо, поэтому запрос приложения
 *          обязан остаться без байтов на проводе. Поток при этом заведомо открыт
 *          и в состоянии, в котором кадр по нему был бы вполне осмысленным
 *
 */
TEST_F(ParserHttp2Fixture, PriorityUpdateNotSentByServerTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Открываем поток запроса без завершения (сервер получает поток в состоянии open)
	client->sendHeaders(sid, fields, false);
	// Проверяем что поток на сервере открыт
	ASSERT_EQ(serverEvents.begins.size(), 1u);
	// Буфер исходящих байтов сервера
	std::string output;
	// Перехватываем исходящие байты сервера вместо передачи их клиенту
	server->on(parser_http2_t::write_callback_t([&output](const void * buffer, const size_t size) noexcept {
		// Дописываем исходящие байты сервера в буфер
		output.append(static_cast <const char *> (buffer), size);
	}));
	// Запрашиваем отправку приоритета по открытому потоку клиента
	server->sendPriority(sid, 0, false);
	// Проверяем что сервер не отправил ни одного байта
	ASSERT_TRUE(output.empty());
}

/**
 * @brief Метод проверки лимита приоритизированных потоков в состоянии idle (RFC 9218 §7.1)
 *
 * @details Сумма приоритизированных потоков в состоянии idle и активных потоков
 *          пира не вправе превысить объявленный нами SETTINGS_MAX_CONCURRENT_STREAMS:
 *          иначе пир занимал бы сигналами приоритета слоты сверх выданного ему лимита
 *
 */
TEST_F(ParserHttp2Fixture, PriorityUpdateIdleLimitTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Получаем параметры SETTINGS сервера
	auto settings = server->settings();
	// Ограничиваем лимит одновременных потоков четырьмя
	settings.maxConcurrentStreams = 4;
	// Применяем параметры SETTINGS сервера
	server->settings(settings);
	// Создаём объект сборщика событий парсера
	events_t serverEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, serverEvents);
	// Буфер входящих байтов клиента
	std::string input;
	// Дописываем preface клиента
	input.append(h2::proto::PREFACE.data(), h2::proto::PREFACE.size());
	// Собираем пустой кадр параметров соединения
	h2::frame::serialize::settings(input, nullptr, 0, false);
	/**
	 * Приоритизируем ровно столько потоков в состоянии idle, сколько разрешает
	 * объявленный лимит: активных потоков у пира нет, поэтому все слоты свободны
	 */
	for(uint32_t sid = 1; sid < 9; sid += 2)
		// Собираем кадр приоритета ещё не открытого потока
		h2::frame::serialize::priorityUpdate(input, sid, "u=0");
	// Подаём входящие байты на разбор
	server->parse(input.data(), input.size());
	// Приоритеты в пределах лимита ошибкой не являются
	ASSERT_FALSE(serverEvents.errorFired);
	// Буфер кадра приоритета сверх лимита
	std::string extra;
	// Собираем кадр приоритета потока сверх объявленного лимита
	h2::frame::serialize::priorityUpdate(extra, 9, "u=0");
	// Подаём кадр сверх лимита на разбор
	server->parse(extra.data(), extra.size());
	// Ошибка уровня соединения обязана быть зафиксирована
	ASSERT_TRUE(serverEvents.errorFired);
	// Код ошибки обязан указывать на нарушение протокола
	ASSERT_EQ(serverEvents.errorCode, parser_http2_t::error_t::PROTOCOL_ERROR);
}

/**
 * @brief Метод проверки подавления тела ответа на запрос методом HEAD (RFC 9110 §9.3.2)
 *
 * @details Ответ на HEAD содержимого не несёт, поэтому тело, отданное приложением,
 *          обязано быть принято и отброшено: отказ приёмом нуля байт приложение
 *          прочло бы как заполненный буфер и ждало бы сигнала writable. Проверяется
 *          провод, а не приём клиента: клиент безтелесность ответа отслеживает сам
 *
 */
TEST_F(ParserHttp2Fixture, HeadResponseBodySuppressedTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Формируем заголовки запроса методом HEAD
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "HEAD");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/data");
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Отправляем запрос с завершением потока
	client->sendHeaders(sid, fields, true);
	// Проверяем что поток на сервере открыт
	ASSERT_EQ(serverEvents.begins.size(), 1u);
	// Буфер исходящих байтов сервера
	std::string output;
	// Перехватываем исходящие байты сервера вместо передачи их клиенту
	server->on(parser_http2_t::write_callback_t([&output](const void * buffer, const size_t size) noexcept {
		// Дописываем исходящие байты сервера в буфер
		output.append(static_cast <const char *> (buffer), size);
	}));
	// Формируем заголовки ответа
	headers_t response(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Отправляем заголовки ответа без завершения потока
	server->sendHeaders(sid, response, false);
	// Формируем тело ответа
	const std::string body(4 * 1024, 'z');
	// Отдаём тело ответа с завершением потока
	const size_t accepted = server->sendData(sid, body.data(), body.size(), true);
	// Тело обязано быть принято целиком: отказ приложение прочло бы как backpressure
	ASSERT_EQ(accepted, body.size());
	// Признак обнаружения кадра данных на проводе
	bool payload = false;
	// Признак обнаружения завершения потока на проводе
	bool completed = false;
	/**
	 * Разбираем исходящие байты сервера по заголовкам кадров: тела на проводе
	 * быть не должно, а завершение потока обязано дойти
	 */
	for(size_t offset = 0; (offset + 9) <= output.size();){
		// Вычисляем длину полезной нагрузки кадра
		const size_t length = ((static_cast <uint8_t> (output[offset]) << 16) | (static_cast <uint8_t> (output[offset + 1]) << 8) | static_cast <uint8_t> (output[offset + 2]));
		// Получаем тип кадра
		const uint8_t type = static_cast <uint8_t> (output[offset + 3]);
		// Получаем флаги кадра
		const uint8_t flags = static_cast <uint8_t> (output[offset + 4]);
		// Если кадр несёт данные тела
		if((type == 0x00) && (length > 0))
			// Запоминаем что тело ушло на провод
			payload = true;
		// Если кадр завершает поток
		if((flags & 0x01) != 0)
			// Запоминаем что завершение потока ушло на провод
			completed = true;
		// Переходим к следующему кадру
		offset += (9 + length);
	}
	// Тело ответа на HEAD на провод уйти не вправе
	ASSERT_FALSE(payload);
	// Завершение потока обязано дойти до клиента
	ASSERT_TRUE(completed);
}

/**
 * @brief Метод проверки допустимости трейлеров в ответе на запрос методом HEAD
 *
 * @details RFC 9110 §9.3.2 запрещает ответу на HEAD только содержимое, а секцию
 *          трейлеров не запрещает вовсе, и кадрирование HTTP/2 её допускает.
 *          Сторожит границу между двумя признаками безтелесности отправки:
 *          подавление тела не вправе заодно съесть разрешённое
 *
 */
TEST_F(ParserHttp2Fixture, HeadResponseAllowsTrailersTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Формируем заголовки запроса методом HEAD
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "HEAD");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/data");
	// Выделяем идентификатор нового потока клиента
	const uint32_t sid = client->nextStreamId();
	// Отправляем запрос с завершением потока
	client->sendHeaders(sid, fields, true);
	// Формируем заголовки ответа
	headers_t response(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Отправляем заголовки ответа без завершения потока
	server->sendHeaders(sid, response, false);
	// Формируем тело ответа
	const std::string body(1024, 'z');
	// Отдаём тело ответа без завершения потока (оно будет отброшено)
	server->sendData(sid, body.data(), body.size(), false);
	// Формируем секцию трейлеров
	std::vector <h2::hpack::field_t> trailers;
	// Дописываем поле секции трейлеров
	trailers.emplace_back("x-checksum", "deadbeef");
	// Отправляем секцию трейлеров с завершением потока
	server->sendHeaders(sid, trailers, true);
	// Признак получения клиентом поля секции трейлеров
	bool received = false;
	/**
	 * Выполняем поиск поля секции трейлеров среди собранных клиентом полей
	 */
	for(const auto & item : clientEvents.headers){
		// Если найдено поле секции трейлеров
		if((std::get <1> (item) == "x-checksum") && (std::get <3> (item) == parser_t::part_t::TRAILER))
			// Запоминаем что поле секции трейлеров доставлено
			received = true;
	}
	// Секция трейлеров ответа на HEAD обязана дойти до клиента
	ASSERT_TRUE(received);
	// Тело такого ответа приложению не доставляется
	ASSERT_TRUE(clientEvents.bodies[sid].empty());
}

/**
 * @brief Метод проверки подавления тела и трейлеров в ответах 204 и 304 (RFC 9110 §15.3.5, §15.4.5)
 *
 * @details Оба ответа завершаются концом секции заголовков и не несут ни
 *          содержимого, ни трейлеров. В отличие от ответа на HEAD, где запрещено
 *          только содержимое, здесь запрещено и то и другое, поэтому признака два
 *
 */
TEST_F(ParserHttp2Fixture, NoContentResponseBodySuppressedTest){
	/**
	 * Проверяем оба статуса: правило у них общее, а формулировки в RFC раздельные
	 */
	for(const uint16_t code : {204, 304}){
		// Создаём объект парсера сервера
		auto server = this->make(direct_t::REQUEST);
		// Создаём объект парсера клиента
		auto client = this->make(direct_t::RESPONSE);
		// Создаём объекты сборщиков событий парсеров
		events_t serverEvents, clientEvents;
		// Подписываем сборщик событий сервера
		this->attach(* server, serverEvents);
		// Подписываем сборщик событий клиента
		this->attach(* client, clientEvents);
		// Соединяем парсеры каналами записи
		this->connect(* client, * server);
		// Выполняем рукопожатие соединения
		this->handshake(* client, * server);
		// Формируем заголовки запроса
		std::vector <h2::hpack::field_t> fields;
		// Дописываем псевдо-заголовок метода запроса
		fields.emplace_back(":method", "GET");
		// Дописываем псевдо-заголовок схемы запроса
		fields.emplace_back(":scheme", "https");
		// Дописываем псевдо-заголовок адресата запроса
		fields.emplace_back(":authority", "example.com");
		// Дописываем псевдо-заголовок пути запроса
		fields.emplace_back(":path", "/data");
		// Выделяем идентификатор нового потока клиента
		const uint32_t sid = client->nextStreamId();
		// Отправляем запрос с завершением потока
		client->sendHeaders(sid, fields, true);
		// Проверяем что поток на сервере открыт
		ASSERT_EQ(serverEvents.begins.size(), 1u) << "code: " << code;
		// Буфер исходящих байтов сервера
		std::string output;
		// Перехватываем исходящие байты сервера вместо передачи их клиенту
		server->on(parser_http2_t::write_callback_t([&output](const void * buffer, const size_t size) noexcept {
			// Дописываем исходящие байты сервера в буфер
			output.append(static_cast <const char *> (buffer), size);
		}));
		// Формируем заголовки ответа проверяемым статусом
		headers_t response(std::make_unique <response_t> (version_t::HTTP2, code));
		// Отправляем заголовки ответа без завершения потока
		server->sendHeaders(sid, response, false);
		// Число кадров блока заголовков, ушедших на провод
		size_t blocks = 0;
		/**
		 * Считаем блоки заголовков, ушедшие до попытки отправить трейлеры:
		 * с ними сравнивается число блоков после неё
		 */
		for(size_t offset = 0; (offset + 9) <= output.size();){
			// Вычисляем длину полезной нагрузки кадра
			const size_t length = ((static_cast <uint8_t> (output[offset]) << 16) | (static_cast <uint8_t> (output[offset + 1]) << 8) | static_cast <uint8_t> (output[offset + 2]));
			// Если кадр несёт блок заголовков
			if(static_cast <uint8_t> (output[offset + 3]) == 0x01)
				// Наращиваем число блоков заголовков
				++blocks;
			// Переходим к следующему кадру
			offset += (9 + length);
		}
		// Блок заголовков ответа обязан уйти
		ASSERT_EQ(blocks, 1u) << "code: " << code;
		// Формируем тело ответа
		const std::string body(4 * 1024, 'z');
		// Отдаём тело ответа без завершения потока
		const size_t accepted = server->sendData(sid, body.data(), body.size(), false);
		// Тело обязано быть принято целиком: отказ приложение прочло бы как backpressure
		ASSERT_EQ(accepted, body.size()) << "code: " << code;
		// Формируем секцию трейлеров
		std::vector <h2::hpack::field_t> trailers;
		// Дописываем поле секции трейлеров
		trailers.emplace_back("x-checksum", "deadbeef");
		// Отправляем секцию трейлеров с завершением потока
		server->sendHeaders(sid, trailers, true);
		// Признак обнаружения кадра данных на проводе
		bool payload = false;
		// Число блоков заголовков после попытки отправить трейлеры
		size_t total = 0;
		/**
		 * Разбираем исходящие байты сервера по заголовкам кадров: ни тела,
		 * ни второго блока заголовков на проводе быть не должно
		 */
		for(size_t offset = 0; (offset + 9) <= output.size();){
			// Вычисляем длину полезной нагрузки кадра
			const size_t length = ((static_cast <uint8_t> (output[offset]) << 16) | (static_cast <uint8_t> (output[offset + 1]) << 8) | static_cast <uint8_t> (output[offset + 2]));
			// Получаем тип кадра
			const uint8_t type = static_cast <uint8_t> (output[offset + 3]);
			// Если кадр несёт данные тела
			if((type == 0x00) && (length > 0))
				// Запоминаем что тело ушло на провод
				payload = true;
			// Если кадр несёт блок заголовков
			if(type == 0x01)
				// Наращиваем число блоков заголовков
				++total;
			// Переходим к следующему кадру
			offset += (9 + length);
		}
		// Тело такого ответа на провод уйти не вправе
		ASSERT_FALSE(payload) << "code: " << code;
		// Секция трейлеров такого ответа на провод уйти не вправе
		ASSERT_EQ(total, blocks) << "code: " << code;
	}
}

/**
 * @brief Метод проверки старшинства опередившего кадра над заголовком приоритета
 *
 * @details Кадр PRIORITY_UPDATE перекрывает любой другой сигнал приоритета
 *          (RFC 9218 §7) независимо от порядка прихода: именно так RFC предписывает
 *          решать гонку, в которой кадр опередил секцию заголовков. Сторожит
 *          порядок применения: заголовок [priority] не вправе лечь поверх кадра
 *
 */
TEST_F(ParserHttp2Fixture, DeferredPriorityOverridesHeaderTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Получаем параметры SETTINGS клиента
	auto settings = client->settings();
	// Закрываем начальное окно приёма клиента (проверяется порядок планирования)
	settings.windowSize = 0;
	// Применяем параметры SETTINGS клиента
	client->settings(settings);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Порядок, в котором сервер отдаёт тела потоков
	std::vector <uint32_t> order;
	// Устанавливаем функцию обратного вызова тела на клиенте для сбора порядка отдачи
	client->on(parser_http2_t::data_callback_t([&order](const uint32_t sid, const void *, const size_t, const bool) noexcept -> bool {
		// Если поток ещё не отмечен последним в порядке отдачи
		if(order.empty() || (order.back() != sid))
			// Запоминаем поток, отдающий данные
			order.push_back(sid);
		// Продолжаем разбор
		return true;
	}));
	// Формируем заголовки запроса без объявления приоритета
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/data");
	// Выделяем идентификатор первого потока клиента (срочность по умолчанию)
	const uint32_t first = client->nextStreamId();
	// Открываем первый поток
	client->sendHeaders(first, fields, true);
	// Выделяем идентификатор второго потока клиента
	const uint32_t second = client->nextStreamId();
	// Объявляем наивысшую срочность второго потока до его открытия
	client->sendPriority(second, 0, false);
	// Формируем заголовки запроса с пониженной срочностью
	std::vector <h2::hpack::field_t> lazy = fields;
	// Дописываем заголовок расширенного приоритета с наименьшей срочностью
	lazy.emplace_back("priority", "u=7");
	// Открываем второй поток с объявленной заголовками срочностью
	client->sendHeaders(second, lazy, true);
	// Формируем заголовки ответа первого потока
	headers_t firstResponse(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Отправляем заголовки ответа первого потока
	server->sendHeaders(first, firstResponse, false);
	// Формируем заголовки ответа второго потока
	headers_t secondResponse(std::make_unique <response_t> (version_t::HTTP2, 200));
	// Отправляем заголовки ответа второго потока
	server->sendHeaders(second, secondResponse, false);
	// Формируем тело ответа
	const std::string body(8 * 1024, 'z');
	// Ставим тело в очередь отправки первого потока (срочность по умолчанию)
	server->sendData(first, body.data(), body.size(), true);
	// Ставим тело в очередь отправки второго потока (срочность понижена заголовком)
	server->sendData(second, body.data(), body.size(), true);
	// Открываем начальное окно приёма клиента
	settings.windowSize = 65535;
	// Применяем параметры SETTINGS клиента
	client->settings(settings);
	// Отправляем обновлённые параметры: сервер сдвинет окна потоков и прокачает отправку
	client->sendSettings();
	// Проверяем что оба потока получили данные
	ASSERT_EQ(order.size(), 2u);
	// Проверяем что опередивший кадр перекрыл срочность из заголовков
	ASSERT_EQ(order.front(), second);
}

/**
 * @brief Метод проверки анонса альтернативного сервиса кадром ALTSVC (RFC 7838 §4)
 *
 * @details Кадр соединения обязан нести origin, кадр потока - не нести: во втором
 *          случае origin определяется самим потоком. Оба вида доходят до клиента
 *          целиком, а всё, что RFC предписывает игнорировать, соединения не рвёт
 *
 */
TEST_F(ParserHttp2Fixture, AltSvcDeliveredToClientTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Полученные клиентом анонсы альтернативных сервисов
	std::vector <std::tuple <uint32_t, std::string, std::string>> announcements;
	// Устанавливаем функцию обратного вызова получения анонса
	client->on(parser_http2_t::altsvc_callback_t([&](const uint32_t sid, const std::string_view origin, const std::string_view value) noexcept {
		// Запоминаем полученный анонс
		announcements.emplace_back(sid, std::string(origin), std::string(value));
	}));
	// Отправляем анонс для соединения целиком
	server->sendAltSvc(0, "https://example.com", "h3=\":443\"; ma=3600");
	// Анонс обязан дойти до клиента
	ASSERT_EQ(announcements.size(), 1u);
	// Анонс соединения приходит с нулевым идентификатором потока
	ASSERT_EQ(std::get <0> (announcements.front()), 0u);
	// Origin анонса обязан дойти неизменным
	ASSERT_EQ(std::get <1> (announcements.front()), "https://example.com");
	// Значение поля Alt-Svc обязано дойти неизменным
	ASSERT_EQ(std::get <2> (announcements.front()), "h3=\":443\"; ma=3600");
	// Получаем идентификатор потока запроса клиента
	const uint32_t sid = client->nextStreamId();
	// Формируем заголовки запроса клиента
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Отправляем запрос клиента с завершением потока
	client->sendHeaders(sid, fields, true);
	// Отправляем анонс для открытого потока: origin в таком кадре пуст
	server->sendAltSvc(sid, "", "h3=\":8443\"");
	// Анонс потока обязан дойти до клиента
	ASSERT_EQ(announcements.size(), 2u);
	// Анонс потока приходит с его идентификатором
	ASSERT_EQ(std::get <0> (announcements.back()), sid);
	// Origin анонса потока обязан прийти пустым
	ASSERT_TRUE(std::get <1> (announcements.back()).empty());
	// Значение поля Alt-Svc обязано дойти неизменным
	ASSERT_EQ(std::get <2> (announcements.back()), "h3=\":8443\"");
	/**
	 * Кадр соединения без origin RFC предписывает игнорировать: собираем его
	 * вручную, потому что отправляющая сторона такой кадр не выпустит
	 */
	const std::string broken = ::frame(0x0a, 0x00, 0, std::string("\x00\x00", 2) + "h3=\":443\"");
	// Подаём некорректный кадр на разбор клиенту
	client->parse(broken.data(), broken.size());
	// Кадр обязан быть проигнорирован, а не доставлен
	ASSERT_EQ(announcements.size(), 2u);
	// Соединение клиента обязано остаться живым
	ASSERT_EQ(client->error(), parser_http2_t::error_t::NO_ERROR);
	// Соединение клиента обязано продолжать разбор
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки набора origin кадром ORIGIN (RFC 8336 §2)
 *
 * @details Набор доходит до клиента по одному origin на вызов, кадр в потоке
 *          игнорируется, а усечённая запись обесценивает кадр целиком - но
 *          не рвёт соединение
 *
 */
TEST_F(ParserHttp2Fixture, OriginDeliveredToClientTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Полученный клиентом набор origin
	std::vector <std::string> origins;
	// Устанавливаем функцию обратного вызова получения origin
	client->on(parser_http2_t::origin_callback_t([&](const std::string_view origin) noexcept {
		// Запоминаем очередной полученный origin
		origins.emplace_back(origin);
	}));
	// Отправляем набор из двух origin
	server->sendOrigin({"https://example.com", "https://cdn.example.com"});
	// Обе записи набора обязаны дойти до клиента
	ASSERT_EQ(origins.size(), 2u);
	// Первая запись набора обязана дойти неизменной
	ASSERT_EQ(origins[0], "https://example.com");
	// Вторая запись набора обязана дойти неизменной
	ASSERT_EQ(origins[1], "https://cdn.example.com");
	/**
	 * Кадр в потоке относится не к соединению и подлежит игнорированию:
	 * собираем его вручную, отправляющая сторона такой кадр не выпустит
	 */
	const std::string stream = ::frame(0x0c, 0x00, 1, std::string("\x00\x04", 2) + "test");
	// Подаём кадр потока на разбор клиенту
	client->parse(stream.data(), stream.size());
	// Кадр обязан быть проигнорирован
	ASSERT_EQ(origins.size(), 2u);
	// Формируем кадр с усечённой записью набора: длина обещает больше, чем есть
	const std::string truncated = ::frame(0x0c, 0x00, 0, std::string("\x00\x40", 2) + "short");
	// Подаём кадр с усечённой записью на разбор клиенту
	client->parse(truncated.data(), truncated.size());
	// Кадр обязан быть проигнорирован целиком, включая уже разобранные записи
	ASSERT_EQ(origins.size(), 2u);
	// Соединение клиента обязано остаться живым
	ASSERT_EQ(client->error(), parser_http2_t::error_t::NO_ERROR);
	// Соединение клиента обязано продолжать разбор
	ASSERT_EQ(client->status(), parser_t::status_t::PARTIAL);
}

/**
 * @brief Метод проверки объявления приоритета заголовком priority (RFC 9218 §5)
 *
 * @details Заголовок добавляется в секцию автоматически по объявленному
 *          приоритету, а заданный приложением вручную остаётся старшим:
 *          приложение вправе выразить приоритет точнее
 *
 */
TEST_F(ParserHttp2Fixture, PriorityHeaderAnnouncedTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	// Получаем идентификатор потока запроса клиента
	const uint32_t sid = client->nextStreamId();
	// Объявляем приоритет собственного потока до отправки секции заголовков
	client->priority(sid, 1, true);
	// Формируем провайдер запроса клиента
	auto request = std::make_unique <request_t> (version_t::HTTP2, method_t::GET, "/priority");
	// Формируем контейнер заголовков запроса
	headers_t headers(std::move(request));
	// Дописываем заголовок авторитета запроса
	headers.emplace("Host", "example.com");
	// Отправляем запрос клиента с завершением потока
	client->sendHeaders(sid, headers, true);
	/**
	 * @brief Функция поиска значения заголовка приоритета среди полученных сервером
	 *
	 */
	auto announced = [&]() noexcept -> std::string {
		// Найденное значение заголовка приоритета
		std::string result;
		/**
		 * Выполняем перебор всех полученных сервером заголовков
		 */
		for(const auto & item : serverEvents.headers){
			// Если очередной заголовок является заголовком приоритета
			if(std::get <1> (item) == "priority")
				// Запоминаем значение заголовка приоритета
				result = std::get <2> (item);
		}
		// Выводим найденное значение заголовка приоритета
		return result;
	};
	// Заголовок приоритета обязан дойти до сервера собранным из объявления
	ASSERT_EQ(announced(), "u=1, i");
	// Выделяем идентификатор второго потока клиента
	const uint32_t second = client->nextStreamId();
	// Объявляем приоритет второго потока
	client->priority(second, 5, false);
	// Формируем провайдер второго запроса клиента
	auto request2 = std::make_unique <request_t> (version_t::HTTP2, method_t::GET, "/manual");
	// Формируем контейнер заголовков второго запроса
	headers_t manual(std::move(request2));
	// Дописываем заголовок авторитета запроса
	manual.emplace("Host", "example.com");
	/**
	 * Задаём заголовок приоритета вручную: приложение вправе выразить приоритет
	 * точнее, чем позволяют срочность и инкрементальность
	 */
	manual.emplace("priority", "u=7, i");
	// Выполняем очистку собранных сервером заголовков
	serverEvents.headers.clear();
	// Отправляем второй запрос клиента с завершением потока
	client->sendHeaders(second, manual, true);
	// Заголовок, заданный приложением, обязан остаться старшим
	ASSERT_EQ(announced(), "u=7, i");
}
/**
 * @brief Проверка разбора цели запроса, заданной в абсолютной форме (RFC 9112 §3.2.2)
 *
 * @details Абсолютная форма цели законна в HTTP/1 и обязательна в запросе к прокси,
 *          а провайдер запроса общий для всех протоколов. Без разбора схема
 *          и авторитет уехали бы в псевдо-заголовок пути целиком вопреки
 *          RFC 9113 §8.3.1.
 *
 *          Замкнутый обход этого не ловит: на приёме URI собирается из того же
 *          псевдо-заголовка пути, поэтому отправка обратно даёт тот же результат.
 *          Поэтому сверяются сами псевдо-заголовки, принятые второй стороной.
 *
 */
TEST_F(ParserHttp2Fixture, AbsoluteTargetSplitTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	/**
	 * @brief Функция поиска значения псевдо-заголовка, принятого сервером
	 *
	 */
	auto field = [&](const uint32_t sid, const std::string & name) noexcept -> std::string {
		// Найденное значение псевдо-заголовка
		std::string result;
		/**
		 * Выполняем перебор всех принятых сервером заголовков
		 */
		for(const auto & item : serverEvents.headers){
			// Если заголовок принадлежит искомому потоку и совпал по названию
			if((std::get <0> (item) == sid) && (std::get <1> (item) == name))
				// Запоминаем значение найденного псевдо-заголовка
				result = std::get <2> (item);
		}
		// Выводим значение найденного псевдо-заголовка
		return result;
	};
	/**
	 * Цель в абсолютной форме с путём и строкой запроса
	 */
	{
		// Выделяем идентификатор потока запроса
		const uint32_t sid = client->nextStreamId();
		// Формируем провайдер запроса с целью в абсолютной форме
		auto request = std::make_unique <request_t> (version_t::HTTP2, method_t::GET, "https://origin.example.com/api?x=1");
		// Формируем контейнер заголовков запроса
		headers_t headers(std::move(request));
		/**
		 * Заголовок адресата намеренно расходится с авторитетом цели: получатель
		 * обязан заменить сведения Host авторитетом цели (RFC 9112 §3.2.2)
		 */
		headers.emplace("Host", "proxy.example.com");
		// Отправляем запрос клиента с завершением потока
		client->sendHeaders(sid, headers, true);
		// Схема обязана быть взята из самой цели
		ASSERT_EQ(field(sid, ":scheme"), "https");
		// Авторитет обязан быть взят из цели, а не из заголовка адресата
		ASSERT_EQ(field(sid, ":authority"), "origin.example.com");
		// Путь обязан нести только путь со строкой запроса
		ASSERT_EQ(field(sid, ":path"), "/api?x=1");
	}
	/**
	 * Цель в абсолютной форме без пути: строка запроса не должна уехать в авторитет
	 */
	{
		// Выделяем идентификатор потока запроса
		const uint32_t sid = client->nextStreamId();
		// Формируем провайдер запроса с целью без пути
		auto request = std::make_unique <request_t> (version_t::HTTP2, method_t::GET, "https://origin.example.com?x=1");
		// Формируем контейнер заголовков запроса
		headers_t headers(std::move(request));
		// Отправляем запрос клиента с завершением потока
		client->sendHeaders(sid, headers, true);
		// Авторитет обязан закончиться перед строкой запроса
		ASSERT_EQ(field(sid, ":authority"), "origin.example.com");
		// Путь обязан быть дополнен корневым разделителем
		ASSERT_EQ(field(sid, ":path"), "/?x=1");
	}
	/**
	 * Цель в происхождённой форме: поведение обязано остаться прежним
	 */
	{
		// Выделяем идентификатор потока запроса
		const uint32_t sid = client->nextStreamId();
		// Формируем провайдер запроса с целью в происхождённой форме
		auto request = std::make_unique <request_t> (version_t::HTTP2, method_t::GET, "/plain");
		// Формируем контейнер заголовков запроса
		headers_t headers(std::move(request));
		// Дописываем заголовок адресата запроса
		headers.emplace("Host", "plain.example.com");
		// Отправляем запрос клиента с завершением потока
		client->sendHeaders(sid, headers, true);
		// Схема обязана быть взята у вызывающей стороны
		ASSERT_EQ(field(sid, ":scheme"), "https");
		// Авторитет обязан быть взят из заголовка адресата
		ASSERT_EQ(field(sid, ":authority"), "plain.example.com");
		// Путь обязан дойти без изменений
		ASSERT_EQ(field(sid, ":path"), "/plain");
	}
	// Соединение обязано остаться живым
	ASSERT_FALSE(serverEvents.errorFired);
}
/**
 * @brief Проверка регистронезависимости значения поля TE и отсева
 *        connection-specific заголовков (RFC 9113 §8.2.2)
 *
 * @details Значения кодирований передачи регистр не различают (RFC 9110 §10.1.4),
 *          поэтому [TE: Trailers] законно, и строгое сравнение отвергало бы
 *          сообщение живого клиента целиком.
 *
 *          Заголовки управления соединением отсеиваются общей функцией: два
 *          перечисления одного списка расходятся от первой же правки одного из них.
 *
 */
TEST_F(ParserHttp2Fixture, TrailersValueCaseAndForbiddenFieldsTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект парсера клиента
	auto client = this->make(direct_t::RESPONSE);
	// Создаём объекты сборщиков событий парсеров
	events_t serverEvents, clientEvents;
	// Подписываем сборщик событий сервера
	this->attach(* server, serverEvents);
	// Подписываем сборщик событий клиента
	this->attach(* client, clientEvents);
	// Соединяем парсеры каналами записи
	this->connect(* client, * server);
	// Выполняем рукопожатие соединения
	this->handshake(* client, * server);
	/**
	 * @brief Функция поиска значения заголовка, принятого сервером
	 *
	 */
	auto field = [&](const uint32_t sid, const std::string & name) noexcept -> std::string {
		// Найденное значение заголовка
		std::string result;
		/**
		 * Выполняем перебор всех принятых сервером заголовков
		 */
		for(const auto & item : serverEvents.headers){
			// Если заголовок принадлежит искомому потоку и совпал по названию
			if((std::get <0> (item) == sid) && (std::get <1> (item) == name))
				// Запоминаем значение найденного заголовка
				result = std::get <2> (item);
		}
		// Выводим значение найденного заголовка
		return result;
	};
	/**
	 * Поле TE в ином регистре обязано пройти отправку и быть принятым
	 */
	{
		// Выделяем идентификатор потока запроса
		const uint32_t sid = client->nextStreamId();
		// Формируем провайдер запроса клиента
		auto request = std::make_unique <request_t> (version_t::HTTP2, method_t::GET, "/te");
		// Формируем контейнер заголовков запроса
		headers_t headers(std::move(request));
		// Дописываем заголовок адресата запроса
		headers.emplace("Host", "example.com");
		// Дописываем поле TE в написании, отличном от канонического
		headers.emplace("TE", "Trailers");
		// Отправляем запрос клиента с завершением потока
		client->sendHeaders(sid, headers, true);
		// Поле обязано дойти до сервера, а не быть отброшенным на отправке
		ASSERT_EQ(field(sid, "te"), "Trailers");
		// Соединение обязано пережить приём поля
		ASSERT_FALSE(serverEvents.errorFired);
	}
	/**
	 * Заголовки управления соединением отправлены быть не должны
	 */
	{
		// Выделяем идентификатор потока запроса
		const uint32_t sid = client->nextStreamId();
		// Формируем провайдер запроса клиента
		auto request = std::make_unique <request_t> (version_t::HTTP2, method_t::GET, "/forbidden");
		// Формируем контейнер заголовков запроса
		headers_t headers(std::move(request));
		// Дописываем заголовок адресата запроса
		headers.emplace("Host", "example.com");
		// Дописываем заголовок обновления протокола
		headers.emplace("Upgrade", "h2c");
		// Дописываем заголовок управления соединением
		headers.emplace("Connection", "keep-alive");
		// Дописываем заголовок удержания соединения
		headers.emplace("Keep-Alive", "timeout=5");
		// Дописываем заголовок управления соединением с прокси
		headers.emplace("Proxy-Connection", "keep-alive");
		// Дописываем допустимый заголовок для проверки того, что секция дошла
		headers.emplace("X-Kept", "yes");
		// Отправляем запрос клиента с завершением потока
		client->sendHeaders(sid, headers, true);
		// Допустимый заголовок обязан дойти до сервера
		ASSERT_EQ(field(sid, "x-kept"), "yes");
		// Заголовок обновления протокола дойти не должен
		ASSERT_TRUE(field(sid, "upgrade").empty());
		// Заголовок управления соединением дойти не должен
		ASSERT_TRUE(field(sid, "connection").empty());
		// Заголовок удержания соединения дойти не должен
		ASSERT_TRUE(field(sid, "keep-alive").empty());
		// Заголовок управления соединением с прокси дойти не должен
		ASSERT_TRUE(field(sid, "proxy-connection").empty());
		// Заголовок адресата обязан быть перенесён в псевдо-заголовок
		ASSERT_TRUE(field(sid, "host").empty());
		// Авторитет обязан быть собран из заголовка адресата
		ASSERT_EQ(field(sid, ":authority"), "example.com");
		// Соединение обязано остаться живым
		ASSERT_FALSE(serverEvents.errorFired);
	}
}

/**
 * @brief Проверка человекочитаемых названий кадров и ошибок HTTP/2
 *
 * @details Названия действующих типов обязаны совпадать с именами своими,
 *          а неизвестные тип и код обязаны называться UNKNOWN
 *
 */
TEST_F(ParserHttp2Fixture, HelperNamesForFramesAndErrors){
	/**
	 * Перебираем пары типов кадров и их названий
	 */
	for(const auto & pair : std::vector <std::pair <h2::frame_t, const char *>> {
		{h2::frame_t::DATA, "DATA"},
		{h2::frame_t::HEADERS, "HEADERS"},
		{h2::frame_t::PRIORITY, "PRIORITY"},
		{h2::frame_t::RST_STREAM, "RST_STREAM"},
		{h2::frame_t::SETTINGS, "SETTINGS"},
		{h2::frame_t::PUSH_PROMISE, "PUSH_PROMISE"},
		{h2::frame_t::PING, "PING"},
		{h2::frame_t::GOAWAY, "GOAWAY"},
		{h2::frame_t::WINDOW_UPDATE, "WINDOW_UPDATE"},
		{h2::frame_t::CONTINUATION, "CONTINUATION"},
		{h2::frame_t::PRIORITY_UPDATE, "PRIORITY_UPDATE"}
	}){
		// Название типа кадра обязано совпасть с именем своим
		ASSERT_EQ(h2::frameName(pair.first), pair.second) << "тип кадра " << static_cast <uint32_t> (pair.first);
	}
	// Неизвестный тип кадра обязан называться UNKNOWN
	ASSERT_EQ(h2::frameName(static_cast <h2::frame_t> (0xFF)), "UNKNOWN");
	/**
	 * Перебираем пары кодов ошибок и их названий
	 */
	for(const auto & pair : std::vector <std::pair <h2::error_t, const char *>> {
		{h2::error_t::NO_ERROR, "NO_ERROR"},
		{h2::error_t::PROTOCOL_ERROR, "PROTOCOL_ERROR"},
		{h2::error_t::INTERNAL_ERROR, "INTERNAL_ERROR"},
		{h2::error_t::FLOW_CONTROL_ERROR, "FLOW_CONTROL_ERROR"},
		{h2::error_t::SETTINGS_TIMEOUT, "SETTINGS_TIMEOUT"},
		{h2::error_t::STREAM_CLOSED, "STREAM_CLOSED"},
		{h2::error_t::FRAME_SIZE_ERROR, "FRAME_SIZE_ERROR"},
		{h2::error_t::REFUSED_STREAM, "REFUSED_STREAM"},
		{h2::error_t::CANCEL, "CANCEL"},
		{h2::error_t::COMPRESSION_ERROR, "COMPRESSION_ERROR"},
		{h2::error_t::CONNECT_ERROR, "CONNECT_ERROR"},
		{h2::error_t::ENHANCE_YOUR_CALM, "ENHANCE_YOUR_CALM"},
		{h2::error_t::INADEQUATE_SECURITY, "INADEQUATE_SECURITY"},
		{h2::error_t::HTTP_1_1_REQUIRED, "HTTP_1_1_REQUIRED"}
	}){
		// Название кода ошибки обязано совпасть с именем своим
		ASSERT_EQ(h2::errorName(pair.first), pair.second) << "код ошибки " << static_cast <uint32_t> (pair.first);
	}
	// Неизвестный код ошибки обязан называться UNKNOWN_ERROR
	ASSERT_EQ(h2::errorName(static_cast <h2::error_t> (0xFFFFFFFFu)), "UNKNOWN_ERROR");
}

/**
 * @brief Проверка конструкторов полей HPACK и граничных случаев префиксного декодера
 *
 * @details Пустые поле и представление обязаны давать пустые имя и значение
 *          без чувствительности, двухаргументный конструктор обязан нести
 *          имя и значение, трёхаргументный — ещё и чувствительность, а
 *          декодирование без данных обязано отвечать INCOMPLETE
 *
 */
TEST(Http2Hpack, FieldConstructorsAndPrefixedEdgesTest){
	// Пустое владеющее поле заголовка
	const h2::hpack::field_t empty;
	// Пустое поле обязано дать пустое имя
	ASSERT_TRUE(empty.name.empty());
	// Пустое поле обязано дать пустое значение
	ASSERT_TRUE(empty.value.empty());
	// Пустое поле не обязано быть чувствительным
	ASSERT_FALSE(empty.sensitive);
	// Пустое представление поля заголовка
	const h2::hpack::field_view_t emptyView;
	// Пустое представление обязано дать пустое имя
	ASSERT_TRUE(emptyView.name.empty());
	// Пустое представление обязано дать пустое значение
	ASSERT_TRUE(emptyView.value.empty());
	// Пустое представление не обязано быть чувствительным
	ASSERT_FALSE(emptyView.sensitive);
	// Владеющее поле из двух доводов
	const h2::hpack::field_t pair("x-test", "value");
	// Поле обязано нести имя заголовка
	ASSERT_EQ(pair.name, "x-test");
	// Поле обязано нести значение заголовка
	ASSERT_EQ(pair.value, "value");
	// Двухдоводное поле не обязано быть чувствительным
	ASSERT_FALSE(pair.sensitive);
	// Владеющее поле из трёх доводов
	const h2::hpack::field_t secret("authorization", "Bearer token", true);
	// Чувствительное поле обязано нести имя заголовка
	ASSERT_EQ(secret.name, "authorization");
	// Чувствительное поле обязано нести значение заголовка
	ASSERT_EQ(secret.value, "Bearer token");
	// Чувствительное поле обязано быть отмеченным чувствительным
	ASSERT_TRUE(secret.sensitive);
	// Декодируемое значение префиксного целого
	uint64_t value = 0;
	// Количество прочитанных байт префиксного целого
	size_t consumed = 0;
	// Декодирование без данных обязано отвечать нехваткой данных
	ASSERT_EQ(h2::hpack::prefixed::decode(nullptr, 0, 5, value, consumed), h2::status_t::INCOMPLETE);
}

/**
 * @brief Проверка отказов прямого разбора нагрузок кадров HTTP/2
 *
 * @details DATA и RST_STREAM на нулевом потоке, PING на потоке и с неверной
 *          длиной, WINDOW_UPDATE с неверной длиной и нулевым инкрементом,
 *          SETTINGS на потоке и с непустым ACK, а также PRIORITY с неверной
 *          длиной обязаны отвечать ошибкой с соответствующим кодом
 *
 */
TEST(Http2Frame, PayloadRefusalsTest){
	// Код ошибки протокола разбора
	h2::error_t err = h2::error_t::NO_ERROR;
	// Произвольная полезная нагрузка для отказов
	const uint8_t payload[8] = {0, 0, 0, 1, 2, 3, 4, 5};
	// Заголовок кадра нулевого потока
	h2::frame::header_t zeroStream;
	// Тип заголовка обязан быть DATA по умолчанию
	zeroStream.type = h2::frame_t::DATA;
	// Длина полезной нагрузки заголовка
	zeroStream.length = 1;
	// Данные на нулевом потоке обязаны отказать протоколом
	h2::frame::data_t data;
	// Разбор DATA нулевого потока обязан отказать
	ASSERT_EQ(h2::frame::parser::data(zeroStream, payload, data, err), h2::status_t::ERROR);
	// Код ошибки обязан стать PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
	// Разбор RST_STREAM нулевого потока обязан отказать
	h2::error_t code = h2::error_t::NO_ERROR;
	// Устанавливаем длину RST_STREAM корректной
	zeroStream.length = 4;
	// Разбор RST_STREAM нулевого потока обязан отказать
	ASSERT_EQ(h2::frame::parser::rstStream(zeroStream, payload, code, err), h2::status_t::ERROR);
	// Код ошибки обязан остаться PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
	// Заголовок кадра живого потока
	h2::frame::header_t streamed;
	// Тип заголовка обязан быть PING
	streamed.type = h2::frame_t::PING;
	// Длина полезной нагрузки PING обязана быть восемью байтами
	streamed.length = 8;
	// Идентификатор живого потока
	streamed.streamId = 1;
	// Извлекаемые opaque-данные PING
	uint8_t opaque[8] = {0};
	// Разбор PING на потоке обязан отказать протоколом
	ASSERT_EQ(h2::frame::parser::ping(streamed, payload, opaque, err), h2::status_t::ERROR);
	// Код ошибки PING на потоке обязан стать PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
	// Нулевой поток для PING
	streamed.streamId = 0;
	// Неверная длина PING обязана отказать размером кадра
	streamed.length = 7;
	// Разбор PING неверной длины обязан отказать
	ASSERT_EQ(h2::frame::parser::ping(streamed, payload, opaque, err), h2::status_t::ERROR);
	// Код ошибки неверной длины обязан стать FRAME_SIZE_ERROR
	ASSERT_EQ(err, h2::error_t::FRAME_SIZE_ERROR);
	// Длина WINDOW_UPDATE обязана быть четырьмя байтами
	streamed.length = 3;
	// Инкремент окна разбора
	uint32_t increment = 0;
	// Разбор WINDOW_UPDATE неверной длины обязан отказать
	ASSERT_EQ(h2::frame::parser::windowUpdate(streamed, payload, increment, err), h2::status_t::ERROR);
	// Код ошибки неверной длины окна обязан стать FRAME_SIZE_ERROR
	ASSERT_EQ(err, h2::error_t::FRAME_SIZE_ERROR);
	// Верная длина WINDOW_UPDATE кадра
	streamed.length = 4;
	// Полезная нагрузка нулевого инкремента окна
	const uint8_t zeroIncrement[4] = {0, 0, 0, 0};
	// Разбор нулевого инкремента обязан отказать протоколом
	ASSERT_EQ(h2::frame::parser::windowUpdate(streamed, zeroIncrement, increment, err), h2::status_t::ERROR);
	// Код ошибки нулевого инкремента обязан стать PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
	// SETTINGS на живом потоке обязан отказать протоколом
	streamed.type = h2::frame_t::SETTINGS;
	// Идентификатор живого потока для SETTINGS
	streamed.streamId = 3;
	// Длина SETTINGS обязана быть кратной шести
	streamed.length = 6;
	// Набор параметров SETTINGS разбора
	std::vector <h2::frame::setting_entry_t> settings;
	// Разбор SETTINGS на потоке обязан отказать
	ASSERT_EQ(h2::frame::parser::settings(streamed, payload, settings, err), h2::status_t::ERROR);
	// Код ошибки SETTINGS на потоке обязан стать PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
	// Подтверждение SETTINGS с непустой нагрузкой обязано отказать размером
	streamed.streamId = 0;
	// Флаг подтверждения SETTINGS
	streamed.flags = h2::flag::ACK;
	// Разбор непустого ACK SETTINGS обязан отказать
	ASSERT_EQ(h2::frame::parser::settings(streamed, payload, settings, err), h2::status_t::ERROR);
	// Код ошибки непустого ACK обязан стать FRAME_SIZE_ERROR
	ASSERT_EQ(err, h2::error_t::FRAME_SIZE_ERROR);
	// PRIORITY неверной длины обязан отказать размером кадра
	streamed.type = h2::frame_t::PRIORITY;
	// Идентификатор живого потока для PRIORITY
	streamed.streamId = 1;
	// Неверная длина PRIORITY
	streamed.length = 4;
	// Флаги PRIORITY без подтверждения
	streamed.flags = h2::flag::NONE;
	// Разобранная нагрузка PRIORITY
	h2::frame::priority_t priority;
	// Разбор PRIORITY неверной длины обязан отказать
	ASSERT_EQ(h2::frame::parser::priority(streamed, payload, priority, err), h2::status_t::ERROR);
	// Код ошибки неверной длины PRIORITY обязан стать FRAME_SIZE_ERROR
	ASSERT_EQ(err, h2::error_t::FRAME_SIZE_ERROR);
}

/**
 * @brief Проверка отказов GOAWAY, HEADERS, PUSH_PROMISE и CONTINUATION
 *
 * @details GOAWAY на потоке и короче восьми байт, HEADERS на нулевом потоке
 *          и с приоритетом короче пяти байт, PUSH_PROMISE на нулевом потоке
 *          и короче четырёх байт идентификатора, а также CONTINUATION на
 *          нулевом потоке обязаны отвечать ошибкой с соответствующим кодом
 *
 */
TEST(Http2Frame, StreamFrameRefusalsTest){
	// Код ошибки протокола разбора
	h2::error_t err = h2::error_t::NO_ERROR;
	// Произвольная полезная нагрузка для отказов
	const uint8_t payload[8] = {0, 0, 0, 1, 2, 3, 4, 5};
	// Заголовок GOAWAY живого потока
	h2::frame::header_t header;
	// Тип заголовка обязан быть GOAWAY
	header.type = h2::frame_t::GOAWAY;
	// Длина полезной нагрузки GOAWAY обязана быть не меньше восьми байт
	header.length = 8;
	// Идентификатор живого потока для GOAWAY соединения
	header.streamId = 1;
	// Разобранная нагрузка GOAWAY
	h2::frame::goaway_t goaway;
	// Разбор GOAWAY на потоке обязан отказать протоколом
	ASSERT_EQ(h2::frame::parser::goaway(header, payload, goaway, err), h2::status_t::ERROR);
	// Код ошибки GOAWAY на потоке обязан стать PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
	// Нулевой поток для GOAWAY соединения
	header.streamId = 0;
	// Укороченная длина GOAWAY ниже обязательных восьми байт
	header.length = 7;
	// Разбор укороченного GOAWAY обязан отказать размером кадра
	ASSERT_EQ(h2::frame::parser::goaway(header, payload, goaway, err), h2::status_t::ERROR);
	// Код ошибки укороченного GOAWAY обязан стать FRAME_SIZE_ERROR
	ASSERT_EQ(err, h2::error_t::FRAME_SIZE_ERROR);
	// HEADERS на нулевом потоке обязан отказать протоколом
	header.type = h2::frame_t::HEADERS;
	// Длина HEADERS для отказа по потоку
	header.length = 1;
	// Разобранная нагрузка HEADERS
	h2::frame::headers_t headers;
	// Разбор HEADERS нулевого потока обязан отказать
	ASSERT_EQ(h2::frame::parser::headers(header, payload, headers, err), h2::status_t::ERROR);
	// Код ошибки HEADERS нулевого потока обязан стать PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
	// Живой поток для HEADERS с приоритетом
	header.streamId = 1;
	// Флаг наличия полей приоритета HEADERS
	header.flags = h2::flag::PRIORITY;
	// Длина HEADERS короче полей приоритета
	header.length = 4;
	// Разбор HEADERS с коротким приоритетом обязан отказать размером кадра
	ASSERT_EQ(h2::frame::parser::headers(header, payload, headers, err), h2::status_t::ERROR);
	// Код ошибки короткого приоритета обязан стать FRAME_SIZE_ERROR
	ASSERT_EQ(err, h2::error_t::FRAME_SIZE_ERROR);
	// PUSH_PROMISE на нулевом потоке обязан отказать протоколом
	header.type = h2::frame_t::PUSH_PROMISE;
	// Нулевой поток для PUSH_PROMISE соединения
	header.streamId = 0;
	// Флаги PUSH_PROMISE без приоритета
	header.flags = h2::flag::NONE;
	// Длина PUSH_PROMISE для отказа по потоку
	header.length = 4;
	// Разобранная нагрузка PUSH_PROMISE
	h2::frame::push_promise_t promise;
	// Разбор PUSH_PROMISE нулевого потока обязан отказать
	ASSERT_EQ(h2::frame::parser::pushPromise(header, payload, promise, err), h2::status_t::ERROR);
	// Код ошибки PUSH_PROMISE нулевого потока обязан стать PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
	// Живой поток для PUSH_PROMISE короткой нагрузки
	header.streamId = 1;
	// Длина PUSH_PROMISE короче идентификатора обещанного потока
	header.length = 3;
	// Разбор короткого PUSH_PROMISE обязан отказать размером кадра
	ASSERT_EQ(h2::frame::parser::pushPromise(header, payload, promise, err), h2::status_t::ERROR);
	// Код ошибки короткого PUSH_PROMISE обязан стать FRAME_SIZE_ERROR
	ASSERT_EQ(err, h2::error_t::FRAME_SIZE_ERROR);
	// CONTINUATION на нулевом потоке обязан отказать протоколом
	header.type = h2::frame_t::CONTINUATION;
	// Нулевой поток для CONTINUATION
	header.streamId = 0;
	// Длина CONTINUATION для отказа по потоку
	header.length = 1;
	// Фрагмент блока заголовков CONTINUATION
	std::string_view fragment;
	// Флаг завершения блока CONTINUATION
	bool endHeaders = false;
	// Разбор CONTINUATION нулевого потока обязан отказать
	ASSERT_EQ(h2::frame::parser::continuation(header, payload, fragment, endHeaders, err), h2::status_t::ERROR);
	// Код ошибки CONTINUATION нулевого потока обязан стать PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
}

/**
 * @brief Проверка короткого заголовка и отказов ALTSVC/ORIGIN HTTP/2
 *
 * @details Заголовок короче девяти байт обязан отказать разбором, ALTSVC с
 *          origin разной применимости потоку и с длиной за нагрузкой обязан
 *          игнорироваться, а ORIGIN вне соединения и с оборванной записью
 *          обязан игнорироваться целиком с очисткой набора
 *
 */
TEST(Http2Frame, HeaderAndAltSvcOriginRefusalsTest){
	// Произвольная короткая запись заголовка кадра
	const uint8_t shortHeader[8] = {0, 0, 0, 0, 0, 0, 0, 0};
	// Разобранный заголовок кадра
	h2::frame::header_t header;
	// Короткий заголовок обязан отказать разбором
	ASSERT_FALSE(h2::frame::parser::header(shortHeader, sizeof(shortHeader), header));
	// Заголовок соединения для ALTSVC и ORIGIN
	header.streamId = 0;
	// Длина нагрузки ALTSVC с одним байтом
	header.length = 1;
	// Извлекаемый origin ALTSVC
	std::string_view origin;
	// Извлекаемое значение ALTSVC
	std::string_view value;
	// Произвольная полезная нагрузка ALTSVC
	uint8_t payload[8] = {0, 3, 'h', 't', 't', 'p', 's', ':'};
	// Слишком короткая нагрузка ALTSVC обязана игнорироваться
	ASSERT_FALSE(h2::frame::parser::altsvc(header, payload, origin, value));
	// Длина origin ALTSVC за пределами нагрузки обязана игнорироваться
	header.length = 4;
	// Длина origin в нагрузке превышает оставшуюся часть кадра
	payload[1] = 9;
	// ALTSVC с origin за нагрузкой обязан игнорироваться
	ASSERT_FALSE(h2::frame::parser::altsvc(header, payload, origin, value));
	// Origin кадра соединения не обязан игнорироваться по потоку
	header.length = 8;
	// Длина origin в нагрузке возвращается допустимой
	payload[1] = 3;
	// ALTSVC соединения с допустимым origin обязан разбираться
	ASSERT_TRUE(h2::frame::parser::altsvc(header, payload, origin, value));
	// Origin ALTSVC обязан совпасть с записанным
	ASSERT_EQ(origin, "htt");
	// Значение ALTSVC обязано быть остатком нагрузки после origin
	ASSERT_EQ(value, "ps:");
	// Кадр потока с непустым origin по ALTSVC обязан игнорироваться
	header.streamId = 1;
	// ALTSVC потока с origin обязан игнорироваться
	ASSERT_FALSE(h2::frame::parser::altsvc(header, payload, origin, value));
	// Набор origin кадра ORIGIN
	std::vector <std::string_view> origins;
	// ORIGIN вне соединения обязан игнорироваться
	ASSERT_FALSE(h2::frame::parser::origin(header, payload, origins));
	// Набор ORIGIN вне соединения обязан остаться пуст
	ASSERT_TRUE(origins.empty());
	// Кадр соединения для ORIGIN
	header.streamId = 0;
	// Длина ORIGIN с оборванной второй записью
	header.length = 5;
	// Полезная нагрузка ORIGIN с первой записью и оборванным хвостом
	uint8_t originPayload[5] = {0, 2, 'a', 'b', 0};
	// ORIGIN с оборванной записью обязан игнорироваться целиком
	ASSERT_FALSE(h2::frame::parser::origin(header, originPayload, origins));
	// Набор ORIGIN после отказа обязан очиститься
	ASSERT_TRUE(origins.empty());
	// Длина ORIGIN с записью за пределами нагрузки
	header.length = 4;
	// Первая запись ORIGIN превышает оставшуюся нагрузку
	originPayload[1] = 9;
	// ORIGIN с записью за нагрузкой обязан игнорироваться целиком
	ASSERT_FALSE(h2::frame::parser::origin(header, originPayload, origins));
	// Набор ORIGIN после отказа по длине обязан остаться пуст
	ASSERT_TRUE(origins.empty());
}

/**
 * @brief Проверка сборки и разбора HEADERS с приоритетом, PRIORITY и PUSH_PROMISE
 *
 * @details HEADERS с флагом PRIORITY обязан разбираться с зависимостью, весом
 *          и остатком блока, PRIORITY обязан кругово ходить через сборку и
 *          разбор, а PUSH_PROMISE обязан кругово нести обещанный поток и блок
 *
 */
TEST(Http2Frame, PriorityHeadersAndPushPromiseRoundtripTest){
	// Код ошибки протокола разбора
	h2::error_t err = h2::error_t::NO_ERROR;
	// Заголовок разобранного HEADERS с приоритетом
	h2::frame::header_t header;
	// Тип заголовка обязан быть HEADERS
	header.type = h2::frame_t::HEADERS;
	// Флаги HEADERS с приоритетом и завершением блока и потока
	header.flags = static_cast <uint8_t> (h2::flag::PRIORITY | h2::flag::END_HEADERS | h2::flag::END_STREAM);
	// Длина HEADERS: поля приоритета и блок
	header.length = 5 + 5;
	// Идентификатор живого потока HEADERS
	header.streamId = 3;
	// Полезная нагрузка HEADERS с зависимостью, весом и блоком
	const uint8_t headersPayload[10] = {0x80, 0, 0, 5, 15, 'h', 'e', 'a', 'd', 's'};
	// Разобранная нагрузка HEADERS
	h2::frame::headers_t headers;
	// HEADERS с приоритетом обязан разбираться
	ASSERT_EQ(h2::frame::parser::headers(header, headersPayload, headers, err), h2::status_t::OK);
	// Приоритет HEADERS обязан быть эксклюзивной зависимостью
	ASSERT_TRUE(headers.exclusive);
	// Зависимость HEADERS обязана совпасть с записанной
	ASSERT_EQ(headers.streamDep, 5u);
	// Вес HEADERS обязан совпасть с записанным
	ASSERT_EQ(headers.weight, 15u);
	// Блок HEADERS обязан быть остатком после приоритета
	ASSERT_EQ(headers.block, "heads");
	// Флаг завершения потока обязан быть поднят
	ASSERT_TRUE(headers.endStream);
	// Флаг завершения блока обязан быть поднят
	ASSERT_TRUE(headers.endHeaders);
	// Буфер собранного PRIORITY
	std::string priorityWire;
	// Собираем PRIORITY эксклюзивной зависимости
	h2::frame::serialize::priority(priorityWire, 9, true, 4, 240);
	// Разобранный заголовок PRIORITY
	ASSERT_TRUE(h2::frame::parser::header(reinterpret_cast <const uint8_t *> (priorityWire.data()), priorityWire.size(), header));
	// Разобранная нагрузка PRIORITY
	h2::frame::priority_t priority;
	// PRIORITY обязан разбираться из собранной записи
	ASSERT_EQ(h2::frame::parser::priority(header, reinterpret_cast <const uint8_t *> (priorityWire.data()) + h2::proto::FRAME_HEADER_SIZE, priority, err), h2::status_t::OK);
	// Эксклюзивная зависимость PRIORITY обязана совпасть с собранной
	ASSERT_TRUE(priority.exclusive);
	// Зависимость PRIORITY обязана совпасть с собранной
	ASSERT_EQ(priority.streamDep, 4u);
	// Вес PRIORITY обязан совпасть с собранным
	ASSERT_EQ(priority.weight, 240u);
	// Буфер собранного PUSH_PROMISE
	std::string promiseWire;
	// Собираем PUSH_PROMISE с завершением блока
	h2::frame::serialize::pushPromise(promiseWire, 3, 8, "block", true);
	// Разобранный заголовок PUSH_PROMISE
	ASSERT_TRUE(h2::frame::parser::header(reinterpret_cast <const uint8_t *> (promiseWire.data()), promiseWire.size(), header));
	// Разобранная нагрузка PUSH_PROMISE
	h2::frame::push_promise_t promise;
	// PUSH_PROMISE обязан разбираться из собранной записи
	ASSERT_EQ(h2::frame::parser::pushPromise(header, reinterpret_cast <const uint8_t *> (promiseWire.data()) + h2::proto::FRAME_HEADER_SIZE, promise, err), h2::status_t::OK);
	// Обещанный поток PUSH_PROMISE обязан совпасть с собранным
	ASSERT_EQ(promise.promisedStreamId, 8u);
	// Блок PUSH_PROMISE обязан совпасть с собранным
	ASSERT_EQ(promise.block, "block");
	// Завершение блока PUSH_PROMISE обязано быть поднято
	ASSERT_TRUE(promise.endHeaders);
}

/**
 * @brief Проверка пустых padding-входов и нарезки PUSH_PROMISE блока
 *
 * @details DATA, HEADERS и PUSH_PROMISE с флагом PADDED при пустой нагрузке
 *          обязаны отказать протоколом, а pushPromiseBlock с нулевым и
 *          малым лимитом кадра обязан нарезать блок на PUSH_PROMISE и
 *          CONTINUATION с полной сборкой обратно
 *
 */
TEST(Http2Frame, EmptyPaddingAndPushPromiseBlockTest){
	// Код ошибки протокола разбора
	h2::error_t err = h2::error_t::NO_ERROR;
	// Заголовок кадра с флагом PADDED и пустой нагрузкой
	h2::frame::header_t header;
	// Тип заголовка обязан быть DATA
	header.type = h2::frame_t::DATA;
	// Флаг PADDED обязан быть поднят для пустого отказа
	header.flags = h2::flag::PADDED;
	// Длина пустой нагрузки PADDED кадра
	header.length = 0;
	// Идентификатор живого потока PADDED кадра
	header.streamId = 1;
	// Произвольный байт нагрузки для пустого отказа
	const uint8_t payload[1] = {0};
	// Разобранная нагрузка DATA
	h2::frame::data_t data;
	// DATA с пустым PADDED обязан отказать протоколом
	ASSERT_EQ(h2::frame::parser::data(header, payload, data, err), h2::status_t::ERROR);
	// Код ошибки пустого DATA обязан стать PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
	// HEADERS с пустым PADDED обязан отказать протоколом
	header.type = h2::frame_t::HEADERS;
	// Разобранная нагрузка HEADERS
	h2::frame::headers_t headers;
	// Разбор HEADERS с пустым PADDED обязан отказать
	ASSERT_EQ(h2::frame::parser::headers(header, payload, headers, err), h2::status_t::ERROR);
	// Код ошибки пустого HEADERS обязан стать PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
	// PUSH_PROMISE с пустым PADDED обязан отказать протоколом
	header.type = h2::frame_t::PUSH_PROMISE;
	// Разобранная нагрузка PUSH_PROMISE
	h2::frame::push_promise_t promise;
	// Разбор PUSH_PROMISE с пустым PADDED обязан отказать
	ASSERT_EQ(h2::frame::parser::pushPromise(header, payload, promise, err), h2::status_t::ERROR);
	// Код ошибки пустого PUSH_PROMISE обязан стать PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
	// Блок обещания длиннее первого фрагмента при лимите четыре байта
	const std::string block = "abcdefghij";
	// Буфер собранной нарезки PUSH_PROMISE блока
	std::string wire;
	// Собираем блок обещания с минимальным лимитом кадра
	h2::frame::serialize::pushPromiseBlock(wire, 3, 8, block, 4);
	// Позиция разбора в собранной записи
	size_t pos = 0;
	// Собранный обратно блок обещания
	std::string reassembled;
	// Число разобранных кадров нарезки
	uint32_t frames = 0;
	// Заголовок разобранного кадра нарезки
	h2::frame::header_t parsed;
	/**
	 * Разбираем собранную нарезку до конца
	 */
	while(pos < wire.size()){
		// Заголовок очередного кадра нарезки обязан разбираться
		ASSERT_TRUE(h2::frame::parser::header(reinterpret_cast <const uint8_t *> (wire.data()) + pos, wire.size() - pos, parsed));
		// Смещаемся на полезную нагрузку очередного кадра
		pos += h2::proto::FRAME_HEADER_SIZE;
		// Первый кадр нарезки обязан быть PUSH_PROMISE
		if(frames == 0){
			// Тип первого кадра обязан быть PUSH_PROMISE
			ASSERT_EQ(parsed.type, h2::frame_t::PUSH_PROMISE);
			// Разобранная нагрузка первого PUSH_PROMISE
			h2::frame::push_promise_t first;
			// Первый PUSH_PROMISE обязан разбираться
			ASSERT_EQ(h2::frame::parser::pushPromise(parsed, reinterpret_cast <const uint8_t *> (wire.data()) + pos, first, err), h2::status_t::OK);
			// Обещанный поток первого кадра обязан совпасть с собранным
			ASSERT_EQ(first.promisedStreamId, 8u);
			// Первый фрагмент блока обещания обязан быть пустым при лимите четыре
			ASSERT_TRUE(first.block.empty());
			// Блок первого кадра не обязан быть завершён
			ASSERT_FALSE(first.endHeaders);
		// Последующие кадры нарезки обязаны быть CONTINUATION
		} else {
			// Тип последующего кадра обязан быть CONTINUATION
			ASSERT_EQ(parsed.type, h2::frame_t::CONTINUATION);
			// Фрагмент блока CONTINUATION
			std::string_view fragment;
			// Флаг завершения блока CONTINUATION
			bool endHeaders = false;
			// CONTINUATION обязан разбираться
			ASSERT_EQ(h2::frame::parser::continuation(parsed, reinterpret_cast <const uint8_t *> (wire.data()) + pos, fragment, endHeaders, err), h2::status_t::OK);
			// Дописываем фрагмент в собранный обратно блок
			reassembled.append(fragment);
		}
		// Смещаемся на следующий кадр нарезки
		pos += parsed.length;
		// Учитываем разобранный кадр нарезки
		frames++;
	}
	// Нарезка при лимите четыре обязана состоять из PUSH_PROMISE и трёх CONTINUATION
	ASSERT_EQ(frames, 4u);
	// Собранный обратно блок обязан совпасть с исходным
	ASSERT_EQ(reassembled, block);
}

/**
 * @brief Проверка оставшихся прямых отказов нагрузок кадров HTTP/2
 *
 * @details PADDED с длиной padding за нагрузкой у DATA, HEADERS и
 *          PUSH_PROMISE, RST_STREAM и PRIORITY на нулевом потоке и с
 *          неверной длиной, SETTINGS с длиной не кратной шести, а также
 *          PRIORITY_UPDATE на потоке и с короткой нагрузкой обязаны
 *          отвечать ошибкой с соответствующим кодом
 *
 */
TEST(Http2Frame, RemainingPayloadRefusalsTest){
	// Код ошибки протокола разбора
	h2::error_t err = h2::error_t::NO_ERROR;
	// Произвольная полезная нагрузка для отказов
	const uint8_t payload[8] = {9, 0, 0, 1, 2, 3, 4, 5};
	// Заголовок PADDED кадра с padding за пределами нагрузки
	h2::frame::header_t header;
	// Тип заголовка обязан быть DATA
	header.type = h2::frame_t::DATA;
	// Флаг PADDED обязан быть поднят для отказа по padding
	header.flags = h2::flag::PADDED;
	// Длина PADDED нагрузки меньше заявленного padding
	header.length = 2;
	// Идентификатор живого потока PADDED кадра
	header.streamId = 1;
	// Разобранная нагрузка DATA
	h2::frame::data_t data;
	// DATA с padding за нагрузкой обязан отказать протоколом
	ASSERT_EQ(h2::frame::parser::data(header, payload, data, err), h2::status_t::ERROR);
	// Код ошибки DATA с padding обязан стать PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
	// HEADERS с padding за нагрузкой обязан отказать протоколом
	header.type = h2::frame_t::HEADERS;
	// Разобранная нагрузка HEADERS
	h2::frame::headers_t headers;
	// Разбор HEADERS с padding за нагрузкой обязан отказать
	ASSERT_EQ(h2::frame::parser::headers(header, payload, headers, err), h2::status_t::ERROR);
	// Код ошибки HEADERS с padding обязан стать PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
	// PUSH_PROMISE с padding за нагрузкой обязан отказать протоколом
	header.type = h2::frame_t::PUSH_PROMISE;
	// Разобранная нагрузка PUSH_PROMISE
	h2::frame::push_promise_t promise;
	// Разбор PUSH_PROMISE с padding за нагрузкой обязан отказать
	ASSERT_EQ(h2::frame::parser::pushPromise(header, payload, promise, err), h2::status_t::ERROR);
	// Код ошибки PUSH_PROMISE с padding обязан стать PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
	// RST_STREAM на нулевом потоке обязан отказать протоколом
	header.type = h2::frame_t::RST_STREAM;
	// Флаги RST_STREAM без padding
	header.flags = h2::flag::NONE;
	// Нулевой поток для RST_STREAM
	header.streamId = 0;
	// Длина RST_STREAM для отказа по потоку
	header.length = 4;
	// Код ошибки сброса потока разбора
	h2::error_t code = h2::error_t::NO_ERROR;
	// Разбор RST_STREAM нулевого потока обязан отказать
	ASSERT_EQ(h2::frame::parser::rstStream(header, payload, code, err), h2::status_t::ERROR);
	// Код ошибки RST_STREAM нулевого потока обязан стать PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
	// Живой поток для RST_STREAM неверной длины
	header.streamId = 1;
	// Неверная длина RST_STREAM
	header.length = 3;
	// Разбор RST_STREAM неверной длины обязан отказать размером кадра
	ASSERT_EQ(h2::frame::parser::rstStream(header, payload, code, err), h2::status_t::ERROR);
	// Код ошибки неверной длины RST_STREAM обязан стать FRAME_SIZE_ERROR
	ASSERT_EQ(err, h2::error_t::FRAME_SIZE_ERROR);
	// PRIORITY на нулевом потоке обязан отказать протоколом
	header.type = h2::frame_t::PRIORITY;
	// Нулевой поток для PRIORITY
	header.streamId = 0;
	// Верная длина PRIORITY для отказа по потоку
	header.length = 5;
	// Разобранная нагрузка PRIORITY
	h2::frame::priority_t priority;
	// Разбор PRIORITY нулевого потока обязан отказать
	ASSERT_EQ(h2::frame::parser::priority(header, payload, priority, err), h2::status_t::ERROR);
	// Код ошибки PRIORITY нулевого потока обязан стать PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
	// SETTINGS с длиной не кратной шести обязан отказать размером кадра
	header.type = h2::frame_t::SETTINGS;
	// Нулевой поток для SETTINGS соединения
	header.streamId = 0;
	// Неверная длина SETTINGS
	header.length = 7;
	// Набор параметров SETTINGS разбора
	std::vector <h2::frame::setting_entry_t> settings;
	// Разбор SETTINGS неверной длины обязан отказать
	ASSERT_EQ(h2::frame::parser::settings(header, payload, settings, err), h2::status_t::ERROR);
	// Код ошибки неверной длины SETTINGS обязан стать FRAME_SIZE_ERROR
	ASSERT_EQ(err, h2::error_t::FRAME_SIZE_ERROR);
	// PRIORITY_UPDATE на живом потоке обязан отказать протоколом
	header.type = h2::frame_t::PRIORITY_UPDATE;
	// Живой поток для PRIORITY_UPDATE соединения
	header.streamId = 1;
	// Верная длина PRIORITY_UPDATE для отказа по потоку
	header.length = 4;
	// Идентификатор приоритезируемого потока разбора
	uint32_t streamId = 0;
	// Значение поля приоритета разбора
	std::string_view value;
	// Разбор PRIORITY_UPDATE на потоке обязан отказать
	ASSERT_EQ(h2::frame::parser::priorityUpdate(header, payload, streamId, value, err), h2::status_t::ERROR);
	// Код ошибки PRIORITY_UPDATE на потоке обязан стать PROTOCOL_ERROR
	ASSERT_EQ(err, h2::error_t::PROTOCOL_ERROR);
	// Короткая нагрузка PRIORITY_UPDATE соединения обязана отказать размером
	header.streamId = 0;
	// Длина PRIORITY_UPDATE короче идентификатора потока
	header.length = 3;
	// Разбор короткого PRIORITY_UPDATE обязан отказать
	ASSERT_EQ(h2::frame::parser::priorityUpdate(header, payload, streamId, value, err), h2::status_t::ERROR);
	// Код ошибки короткого PRIORITY_UPDATE обязан стать FRAME_SIZE_ERROR
	ASSERT_EQ(err, h2::error_t::FRAME_SIZE_ERROR);
}

/**
 * @brief Проверка fallback лимита кадра в serialize блоках HTTP/2
 *
 * @details Нулевой максимальный размер нагрузки в headerBlock и
 *          pushPromiseBlock обязан подменяться значением по умолчанию
 *          протокола, и малый блок обязан собираться одним кадром
 *
 */
TEST(Http2Frame, SerializeDefaultFrameLimitTest){
	// Буфер собранного HEADERS блока с нулевым лимитом
	std::string headersWire;
	// Собираем малый блок заголовков с нулевым лимитом кадра
	h2::frame::serialize::headerBlock(headersWire, 1, "block", true, 0);
	// Разобранный заголовок собранного HEADERS
	h2::frame::header_t header;
	// Заголовок собранного HEADERS обязан разбираться
	ASSERT_TRUE(h2::frame::parser::header(reinterpret_cast <const uint8_t *> (headersWire.data()), headersWire.size(), header));
	// Тип собранного кадра обязан быть HEADERS
	ASSERT_EQ(header.type, h2::frame_t::HEADERS);
	// Длина собранного HEADERS обязана быть длиной малого блока
	ASSERT_EQ(header.length, 5u);
	// Буфер собранного PUSH_PROMISE блока с нулевым лимитом
	std::string promiseWire;
	// Собираем малый блок обещания с нулевым лимитом кадра
	h2::frame::serialize::pushPromiseBlock(promiseWire, 3, 8, "block", 0);
	// Разобранный заголовок собранного PUSH_PROMISE
	ASSERT_TRUE(h2::frame::parser::header(reinterpret_cast <const uint8_t *> (promiseWire.data()), promiseWire.size(), header));
	// Тип собранного кадра обязан быть PUSH_PROMISE
	ASSERT_EQ(header.type, h2::frame_t::PUSH_PROMISE);
	// Длина собранного PUSH_PROMISE обязана включать идентификатор обещанного потока
	ASSERT_EQ(header.length, 9u);
	// Буфер собранного PUSH_PROMISE блока с лимитом ниже идентификатора
	std::string tinyWire;
	// Собираем малый блок обещания с лимитом ниже размера идентификатора
	h2::frame::serialize::pushPromiseBlock(tinyWire, 3, 8, "block", 2);
	// Разобранный заголовок собранного PUSH_PROMISE малого лимита
	ASSERT_TRUE(h2::frame::parser::header(reinterpret_cast <const uint8_t *> (tinyWire.data()), tinyWire.size(), header));
	// Тип собранного кадра малого лимита обязан быть PUSH_PROMISE
	ASSERT_EQ(header.type, h2::frame_t::PUSH_PROMISE);
	// Длина первого PUSH_PROMISE малого лимита обязана быть только идентификатором: блок уходит в CONTINUATION
	ASSERT_EQ(header.length, 4u);
}

/**
 * @brief Проверка размера списка кодера и неизменённой таблицы HPACK
 *
 * @details Размер списка обязан сбрасываться началом каждого блока и
 *          считаться по полям с накладными расходами, а повторная установка
 *          того же размера таблицы не обязана порождать обновление
 *
 */
TEST(Http2Hpack, EncoderListSizeAndUnchangedTableTest){
	// Создаём объект кодера заголовков
	h2::hpack::encoder_t encoder;
	// Отключаем эвристику чувствительности для детерминированного списка
	encoder.sensitiveHeuristic(false);
	// Отключаем адаптивную индексацию для детерминированного списка
	encoder.adaptiveIndexing(false);
	// Буфер первого закодированного блока
	std::string block;
	// Кодируем первый блок из двух полей
	encoder.encode(std::vector <h2::hpack::field_t> {h2::hpack::field_t("x-a", "1"), h2::hpack::field_t("x-bb", "22")}, block, false);
	// Размер списка первого блока обязан быть суммой записей с накладными расходами
	ASSERT_EQ(encoder.listSize(), static_cast <uint64_t> ((3 + 1 + 32) + (4 + 2 + 32)));
	// Неизменённый размер таблицы не обязан порождать обновление в следующем блоке
	encoder.setMaxTableSize(encoder.table().maxSize());
	// Буфер второго закодированного блока
	std::string second;
	// Кодируем второй блок из одного поля
	encoder.encode(std::vector <h2::hpack::field_t> {h2::hpack::field_t("x-c", "333")}, second, false);
	// Размер списка второго блока обязан считаться заново только по его полям
	ASSERT_EQ(encoder.listSize(), static_cast <uint64_t> (3 + 3 + 32));
	// Первый байт второго блока обязан быть литералом, а не Dynamic Table Size Update
	ASSERT_NE(static_cast <uint8_t> (second[0]) & 0xE0, 0x20);
	// Пустой список перекодирования обязан сбросить размер списка в ноль
	encoder.encode(std::vector <h2::hpack::field_view_t> {}, second, false);
	// Размер списка после пустого блока обязан быть нулевым
	ASSERT_EQ(encoder.listSize(), 0u);
}

/**
 * @brief Проверка отказов декодера HPACK на битых блоках заголовков
 *
 * @details Индексированное поле с отсутствующим индексом, обрезанный
 *          префикс индекса, оборванные строки литерала с индексацией и без
 *          неё, а также Dynamic Table Size Update вне начала блока и сверх
 *          протокольного предела обязаны отвечать COMPRESSION_ERROR
 *
 */
TEST(Http2Hpack, DecoderBrokenBlocksTest){
	// Создаём объект декодера HPACK
	h2::hpack::decoder_t decoder;
	// Список декодированных заголовков
	std::vector <h2::hpack::field_view_t> decoded;
	// Код ошибки протокола
	h2::error_t err = h2::error_t::NO_ERROR;
	// Индексированное поле с индексом за пределами обеих таблиц
	const std::string absentIndex = "\xFF\x7F";
	// Декодирование отсутствующего индекса обязано отказать сжатием
	ASSERT_EQ(decoder.decode(absentIndex, decoded, 0, err), h2::status_t::ERROR);
	// Код ошибки отсутствующего индекса обязан стать COMPRESSION_ERROR
	ASSERT_EQ(err, h2::error_t::COMPRESSION_ERROR);
	// Обрезанный префикс индекса индексированного поля
	const std::string cutIndex = "\xFF";
	// Декодирование обрезанного индекса обязано отказать сжатием
	ASSERT_EQ(decoder.decode(cutIndex, decoded, 0, err), h2::status_t::ERROR);
	// Код ошибки обрезанного индекса обязан стать COMPRESSION_ERROR
	ASSERT_EQ(err, h2::error_t::COMPRESSION_ERROR);
	// Литерал с инкрементальной индексацией и обрезанным значением
	std::string cutLiteral;
	// Дописываем префикс литерала с новым названием
	cutLiteral.push_back('\x40');
	// Дописываем длину названия, превышающую остаток блока
	cutLiteral.push_back('\x7F');
	// Декодирование оборванного названия литерала обязано отказать сжатием
	ASSERT_EQ(decoder.decode(cutLiteral, decoded, 0, err), h2::status_t::ERROR);
	// Код ошибки оборванного литерала обязан стать COMPRESSION_ERROR
	ASSERT_EQ(err, h2::error_t::COMPRESSION_ERROR);
	// Литерал без индексации с отсутствующим индексом названия
	const std::string absentName = "\x0F\x7F\x01x";
	// Декодирование отсутствующего названия литерала обязано отказать сжатием
	ASSERT_EQ(decoder.decode(absentName, decoded, 0, err), h2::status_t::ERROR);
	// Код ошибки отсутствующего названия обязан стать COMPRESSION_ERROR
	ASSERT_EQ(err, h2::error_t::COMPRESSION_ERROR);
	// Блок с полем и последующим запрещённым обновлением размера таблицы
	std::string lateUpdate;
	// Дописываем индексированное поле :path из статической таблицы
	lateUpdate.push_back(static_cast <char> (0x80 | 4));
	// Дописываем Dynamic Table Size Update после поля (паттерн 001xxxxx)
	lateUpdate.push_back('\x20');
	// Декодирование позднего обновления обязано отказать сжатием
	ASSERT_EQ(decoder.decode(lateUpdate, decoded, 0, err), h2::status_t::ERROR);
	// Код ошибки позднего обновления обязан стать COMPRESSION_ERROR
	ASSERT_EQ(err, h2::error_t::COMPRESSION_ERROR);
	// Обновление размера таблицы сверх протокольного предела декодера
	std::string oversizedUpdate;
	// Записываем обновление размера таблицы значением больше предела по умолчанию
	h2::hpack::prefixed::encode(oversizedUpdate, 4097, 5, 0x20);
	// Декодирование обновления сверх предела обязано отказать сжатием
	ASSERT_EQ(decoder.decode(oversizedUpdate, decoded, 0, err), h2::status_t::ERROR);
	// Код ошибки обновления сверх предела обязан стать COMPRESSION_ERROR
	ASSERT_EQ(err, h2::error_t::COMPRESSION_ERROR);
	// Литерал с инкрементальной индексацией и обрезанным префиксом индекса названия
	const std::string cutNameIndex = "\x7F";
	// Декодирование обрезанного префикса индекса обязано отказать сжатием
	ASSERT_EQ(decoder.decode(cutNameIndex, decoded, 0, err), h2::status_t::ERROR);
	// Литерал с инкрементальной индексацией и отсутствующим индексом названия
	const std::string absentIncrName = "\x7F\x7F\x01x";
	// Декодирование отсутствующего индекса названия обязано отказать сжатием
	ASSERT_EQ(decoder.decode(absentIncrName, decoded, 0, err), h2::status_t::ERROR);
	// Литерал с инкрементальной индексацией и оборванным значением
	std::string cutValue;
	// Дописываем префикс литерала с новым названием
	cutValue.push_back('\x40');
	// Дописываем длину названия заголовка без Huffman-кодирования
	cutValue.push_back('\x03');
	// Дописываем название заголовка
	cutValue.append("x-a");
	// Дописываем длину значения, превышающую остаток блока
	cutValue.push_back('\x7F');
	// Декодирование оборванного значения обязано отказать сжатием
	ASSERT_EQ(decoder.decode(cutValue, decoded, 0, err), h2::status_t::ERROR);
	// Литерал без индексации с обрезанным префиксом индекса названия
	const std::string cutPlainIndex = "\x0F";
	// Декодирование обрезанного префикса обязано отказать сжатием
	ASSERT_EQ(decoder.decode(cutPlainIndex, decoded, 0, err), h2::status_t::ERROR);
	// Литерал без индексации с полным названием и оборванным значением
	std::string cutPlainValue;
	// Дописываем префикс литерала без индексации с новым названием
	cutPlainValue.push_back('\x00');
	// Дописываем длину названия заголовка без Huffman-кодирования
	cutPlainValue.push_back('\x03');
	// Дописываем название заголовка
	cutPlainValue.append("x-a");
	// Дописываем длину значения, превышающую остаток блока
	cutPlainValue.push_back('\x7F');
	// Декодирование оборванного значения обязано отказать сжатием
	ASSERT_EQ(decoder.decode(cutPlainValue, decoded, 0, err), h2::status_t::ERROR);
	// Строка с Huffman-кодированием и недопустимым кодом EOS
	const std::string badHuffman = "\x41\x81\xFF";
	// Декодирование битого Huffman обязано отказать сжатием
	ASSERT_EQ(decoder.decode(badHuffman, decoded, 0, err), h2::status_t::ERROR);
	// Код ошибки битого Huffman обязан стать COMPRESSION_ERROR
	ASSERT_EQ(err, h2::error_t::COMPRESSION_ERROR);
	// Обновление размера таблицы с обрезанным префиксом значения
	const std::string cutUpdate = "\x3F";
	// Декодирование обрезанного обновления обязано отказать сжатием
	ASSERT_EQ(decoder.decode(cutUpdate, decoded, 0, err), h2::status_t::ERROR);
}

/**
 * @brief Проверка литералов HPACK со ссылками на названия из таблиц
 *
 * @details Литерал с инкрементальной индексацией и литерал без индексации
 *          берут название по индексу: сначала статической записи, затем
 *          динамической, добавленной предшествующим литералом того же блока
 *
 */
TEST(Http2Hpack, DecoderLiteralNameReferencesTest){
	// Создаём объект декодера HPACK
	h2::hpack::decoder_t decoder;
	// Буфер собираемого блока заголовков
	std::string block;
	// Дописываем литерал с инкрементальной индексацией и названием по индексу статической записи
	block.push_back(static_cast <char> (0x40 | 2));
	// Дописываем длину значения заголовка без Huffman-кодирования
	block.push_back('\x03');
	// Дописываем значение представления
	block.append("inc");
	// Дописываем литерал без индексации с названием по индексу статической записи
	block.push_back('\x06');
	// Дописываем длину значения заголовка без Huffman-кодирования
	block.push_back('\x03');
	// Дописываем значение представления
	block.append("nil");
	// Дописываем литерал с инкрементальной индексацией и новым названием
	block.push_back('\x40');
	// Дописываем длину названия заголовка без Huffman-кодирования
	block.push_back('\x03');
	// Дописываем название заголовка
	block.append("x-a");
	// Дописываем длину значения заголовка без Huffman-кодирования
	block.push_back('\x01');
	// Дописываем значение заголовка
	block.append("1");
	// Дописываем литерал с инкрементальной индексацией и названием по индексу динамической записи
	block.push_back(static_cast <char> (0x40 | 62));
	// Дописываем длину значения заголовка без Huffman-кодирования
	block.push_back('\x01');
	// Дописываем значение представления
	block.append("2");
	// Дописываем литерал без индексации и новым названием
	block.push_back('\x00');
	// Дописываем длину названия заголовка без Huffman-кодирования
	block.push_back('\x03');
	// Дописываем название заголовка
	block.append("x-b");
	// Дописываем длину значения заголовка без Huffman-кодирования
	block.push_back('\x01');
	// Дописываем значение представления
	block.append("3");
	// Дописываем литерал без индексации и названием по индексу динамической записи
	block.push_back('\x0F');
	// Дописываем остаток индекса динамической записи
	block.push_back('\x2F');
	// Дописываем длину значения заголовка без Huffman-кодирования
	block.push_back('\x01');
	// Дописываем значение представления
	block.append("4");
	// Список декодированных заголовков
	std::vector <h2::hpack::field_view_t> decoded;
	// Код ошибки протокола
	h2::error_t err = h2::error_t::NO_ERROR;
	// Декодирование блока обязано завершиться успешно
	ASSERT_EQ(decoder.decode(block, decoded, 0, err), h2::status_t::OK);
	// Проверяем количество разобранных заголовков
	ASSERT_EQ(decoded.size(), 6u);
	// Название первого литерала обязано взяться из статической таблицы
	ASSERT_EQ(decoded[0].name, ":method");
	// Значение первого литерала обязано разобрать
	ASSERT_EQ(decoded[0].value, "inc");
	// Название второго литерала обязано взяться из статической таблицы
	ASSERT_EQ(decoded[1].name, ":scheme");
	// Значение второго литерала обязано разобрать
	ASSERT_EQ(decoded[1].value, "nil");
	// Третий заголовок обязан разобрать
	ASSERT_EQ(decoded[2].name, "x-a");
	// Название четвёртого литерала обязано взяться из динамической таблицы
	ASSERT_EQ(decoded[3].name, "x-a");
	// Значение четвёртого литерала обязано разобрать
	ASSERT_EQ(decoded[3].value, "2");
	// Пятый заголовок обязан разобрать
	ASSERT_EQ(decoded[4].name, "x-b");
	// Название шестого литерала обязано взяться из динамической таблицы
	ASSERT_EQ(decoded[5].name, "x-a");
	// Значение шестого литерала обязано разобрать
	ASSERT_EQ(decoded[5].value, "4");
}

/**
 * @brief Проверка отказов префиксного декодера HPACK на переполнениях
 *
 * @details Длинное продолжение, сдвигающее старшие биты за разрядность,
 *          и продолжение, переполняющее уже накопленное значение, обязаны
 *          отвечать ERROR вместо молчаливого усечения (RFC 7541 §5.1)
 *
 */
TEST(Http2Hpack, PrefixedDecodeOverflowsTest){
	// Значение, заполняемое декодером
	uint64_t value = 0;
	// Количество прочитанных байт
	size_t consumed = 0;
	// Буфер с длинным продолжением из максимальных семибитников
	std::string longContinuation;
	// Записываем префикс максимального значения
	longContinuation.push_back('\xFF');
	/**
	 * Дописываем десять продолжающих байтов: сдвиг дойдёт до 63 и дальше,
	 * а очередной семибитник уже не поместится в разрядность
	 */
	for(int step = 0; step < 10; ++step)
		// Дописываем продолжающий байт с максимальными семью битами
		longContinuation.push_back(static_cast <char> (0xFF));
	// Дописываем завершающий байт
	longContinuation.push_back('\x7F');
	// Декодирование переполненного продолжения обязано отказать
	ASSERT_EQ(h2::hpack::prefixed::decode(reinterpret_cast <const uint8_t *> (longContinuation.data()), longContinuation.size(), 7, value, consumed), h2::status_t::ERROR);
	// Буфер с продолжением, переполняющим накопленное значение
	std::string overflowContinuation;
	// Записываем префикс максимального значения
	overflowContinuation.push_back('\xFF');
	/**
	 * Дописываем девять продолжающих максимальных байтов
	 */
	for(int step = 0; step < 9; ++step)
		// Дописываем продолжающий байт с максимальными семью битами
		overflowContinuation.push_back(static_cast <char> (0xFF));
	// Дописываем завершающий байт с большими битами
	overflowContinuation.push_back('\x7F');
	// Декодирование переполняющего продолжения обязано отказать
	ASSERT_EQ(h2::hpack::prefixed::decode(reinterpret_cast <const uint8_t *> (overflowContinuation.data()), overflowContinuation.size(), 7, value, consumed), h2::status_t::ERROR);
}

/**
 * @brief Проверка поиска и вытеснения записей динамической таблицы HPACK
 *
 * @details Полное совпадение пары название-значение, совпадение только по
 *          названию и вытеснение записей с очисткой обоих индексов обязаны
 *          отрабатывать по RFC 7541 §4.2 и §4.4
 *
 */
TEST(Http2Hpack, DynamicTableFindAndEvictionTest){
	/**
	 * Размер таблицы выбран так, чтобы вместить ровно две записи: размер записи
	 * равен сумме длин названия и значения плюс 32 (RFC 7541 §4.1)
	 */
	h2::hpack::DynamicTable table(80, true);
	// Индекс совпадения только по названию заголовка
	uint64_t nameIndex = 0;
	// Поиск в пустой таблице обязан не находить совпадений
	ASSERT_EQ(table.find("x-a", "1", nameIndex), 0u);
	// Индекс названия пустой таблицы обязан остаться нулевым
	ASSERT_EQ(nameIndex, 0u);
	// Добавляем первую запись таблицы
	table.add("x-a", "1");
	// Добавляем вторую запись с тем же названием и другим значением
	table.add("x-a", "22");
	// Полное совпадение второй записи обязано найти её индекс
	ASSERT_EQ(table.find("x-a", "22", nameIndex), 1u);
	// Совпадение только по названию обязано указать самую свежую запись с ним
	ASSERT_EQ(nameIndex, 1u);
	// Полное совпадение первой записи обязано найти её индекс
	ASSERT_EQ(table.find("x-a", "1", nameIndex), 2u);
	// Поиск по названию без значения обязан найти самую свежую запись с названием
	ASSERT_EQ(table.findName(std::hash <std::string_view> {}("x-a"), "x-a"), 1u);
	// Поиск отсутствующего названия обязан вернуть ноль
	ASSERT_EQ(table.findName(std::hash <std::string_view> {}("x-z"), "x-z"), 0u);
	// Добавляем третью запись, вытесняющую самую старую
	table.add("x-b", "333");
	// Полное совпадение вытесненной записи обязано исчезнуть
	ASSERT_EQ(table.find("x-a", "1", nameIndex), 0u);
	// Индекс названий вытесненного названия обязан остаться у свежей записи
	ASSERT_EQ(table.findName(std::hash <std::string_view> {}("x-a"), "x-a"), 2u);
	// Уменьшаем предел таблицы, вытесняя оставшуюся запись с названием x-a
	table.setMaxSize(74);
	// Индекс названий обязан сняться после вытеснения последней записи с ним
	ASSERT_EQ(table.findName(std::hash <std::string_view> {}("x-a"), "x-a"), 0u);
	// Полное совпадение оставшейся записи обязано сохраниться
	ASSERT_EQ(table.find("x-b", "333", nameIndex), 1u);
	// Добавляем запись больше всей таблицы, обязанной её очистить (RFC 7541 §4.4)
	table.add("x-huge-name", std::string(100, 'v'));
	// Таблица обязана опустеть после очистки
	ASSERT_EQ(table.count(), 0u);
	// Поиск в очищенной таблице обязан не находить совпадений
	ASSERT_EQ(table.find("x-b", "333", nameIndex), 0u);
}

/**
 * @brief Метод проверки защиты от флуда CONTINUATION
 *
 * @details Блок заголовков, нарезанный большим числом CONTINUATION при
 *          коротком лимите, обязан завершаться ошибкой соединения
 *          ENHANCE_YOUR_CALM, а не неограниченной сборкой
 *
 */
TEST_F(ParserHttp2Fixture, ContinuationFloodRefusedTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, events);
	// Получаем текущие лимиты безопасности
	parser_http2_t::limits_t limits = server->limits();
	// Устанавливаем короткий лимит числа кадров CONTINUATION в блоке
	limits.maxContinuationFrames = 2;
	// Применяем изменённые лимиты безопасности
	server->limits(limits);
	// Формируем сырые байты соединения: connection preface клиента
	std::string raw(h2::proto::PREFACE);
	// Дописываем пустой SETTINGS клиента
	h2::frame::serialize::settings(raw, nullptr, 0, false);
	// Создаём кодер HPACK для формирования блока заголовков
	h2::hpack::encoder_t encoder;
	// Формируем заголовки запроса
	std::vector <h2::hpack::field_t> fields;
	// Дописываем псевдо-заголовок метода запроса
	fields.emplace_back(":method", "GET");
	// Дописываем псевдо-заголовок схемы запроса
	fields.emplace_back(":scheme", "https");
	// Дописываем псевдо-заголовок адресата запроса
	fields.emplace_back(":authority", "example.com");
	// Дописываем псевдо-заголовок пути запроса
	fields.emplace_back(":path", "/");
	// Буфер закодированного блока заголовков
	std::string block;
	// Кодируем блок заголовков
	encoder.encode(fields, block, true);
	// Дописываем первую половину блока HEADERS без END_HEADERS
	h2::frame::serialize::headers(raw, 1, std::string_view(block).substr(0, block.size() / 2), false, false);
	/**
	 * Дописываем три CONTINUATION с пустым фрагментом без завершения
	 */
	for(uint32_t step = 0; step < 3; ++step)
		// Дописываем очередной фрагмент CONTINUATION без END_HEADERS
		h2::frame::serialize::continuation(raw, 1, std::string_view(), false);
	// Разбираем сырые байты соединения парсером сервера
	server->parse(raw.data(), raw.size());
	// Проверяем что зафиксирована ошибка соединения
	ASSERT_TRUE(events.errorFired);
	// Проверяем что код ошибки соответствует превышению спокойствия
	ASSERT_EQ(events.errorCode, parser_http2_t::error_t::ENHANCE_YOUR_CALM);
}

/**
 * @brief Метод проверки отказа соединения на коротком GOAWAY
 *
 * @details GOAWAY с полезной нагрузкой короче обязательных восьми байт
 *          обязан завершаться ошибкой соединения, а не разбором
 *
 */
TEST_F(ParserHttp2Fixture, ShortGoawayRefusedTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, events);
	// Формируем сырые байты соединения: connection preface клиента
	std::string raw(h2::proto::PREFACE);
	// Дописываем пустой SETTINGS клиента
	h2::frame::serialize::settings(raw, nullptr, 0, false);
	// Дописываем заголовок укороченного GOAWAY длиной четыре байта
	raw.append("\x00\x00\x04\x07\x00\x00\x00\x00\x00", 9);
	// Дописываем укороченную полезную нагрузку GOAWAY
	raw.append("\x00\x00\x00\x00", 4);
	// Разбираем сырые байты соединения парсером сервера
	server->parse(raw.data(), raw.size());
	// Проверяем что зафиксирована ошибка соединения
	ASSERT_TRUE(events.errorFired);
	// Проверяем что код ошибки соответствует размеру кадра
	ASSERT_EQ(events.errorCode, parser_http2_t::error_t::FRAME_SIZE_ERROR);
}

/**
 * @brief Метод проверки отказа соединения на флуде кадров PRIORITY
 *
 * @details Исчерпание запаса частоты кадров приоритета обязано завершаться
 *          ошибкой соединения ENHANCE_YOUR_CALM, а не молчаливым приёмом
 *
 */
TEST_F(ParserHttp2Fixture, PriorityFloodRefusedTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, events);
	// Формируем лимиты безопасности с малым запасом кадров приоритета
	parser_http2_t::limits_t limits = server->limits();
	// Устанавливаем стартовый запас лимита частоты кадров приоритета
	limits.prioLimitBurst = 2;
	// Устанавливаем пополнение лимита частоты кадров приоритета
	limits.prioLimitRate = 1;
	// Применяем лимиты безопасности
	server->limits(limits);
	// Отправляем preface сервера
	server->sendPreface();
	// Формируем клиентский preface
	std::string input(h2::proto::PREFACE);
	// Дописываем пустой кадр SETTINGS клиента
	input += ::frame(0x04, 0x00, 0, "");
	// Выполняем разбор клиентского preface
	server->parse(input.data(), input.size());
	// Формируем полезную нагрузку кадра PRIORITY
	std::string priority;
	// Дописываем зависимость и вес кадра приоритета
	priority.append("\x00\x00\x00\x00\x10", 5);
	// Формируем кадр PRIORITY на потоке три
	const std::string frameWire = ::frame(0x02, 0x00, 3, priority);
	/**
	 * Выполняем разбор трёх кадров PRIORITY подряд при запасе в два токена
	 */
	for(uint32_t step = 0; step < 3; ++step)
		// Выполняем разбор очередного кадра PRIORITY на сервере
		server->parse(frameWire.data(), frameWire.size());
	// Проверяем что зафиксирована ошибка соединения
	ASSERT_TRUE(events.errorFired);
	// Проверяем что код ошибки соответствует превышению спокойствия
	ASSERT_EQ(events.errorCode, parser_http2_t::error_t::ENHANCE_YOUR_CALM);
}

/**
 * @brief Метод проверки отказа соединения на недопустимых SETTINGS пира
 *
 * @details ENABLE_PUSH значением больше единицы и INITIAL_WINDOW_SIZE
 *          сверх протокольного предела обязаны рвать соединение
 *          соответствующими кодами ошибок
 *
 */
TEST_F(ParserHttp2Fixture, InvalidSettingsValuesRefusedTest){
	// Создаём объект парсера сервера для проверки ENABLE_PUSH
	auto pushServer = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера сервера
	events_t pushEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* pushServer, pushEvents);
	// Отправляем preface сервера
	pushServer->sendPreface();
	// Формируем клиентский preface
	std::string pushInput(h2::proto::PREFACE);
	// Дописываем кадр настроек клиента с запрещённым ENABLE_PUSH
	h2::frame::setting_entry_t pushItem;
	// Устанавливаем идентификатор параметра ENABLE_PUSH
	pushItem.id = h2::setting_t::ENABLE_PUSH;
	// Устанавливаем недопустимое значение параметра ENABLE_PUSH
	pushItem.value = 2;
	// Дописываем кадр настроек с одним запрещённым параметром
	h2::frame::serialize::settings(pushInput, &pushItem, 1, false);
	// Выполняем разбор клиентского preface с запрещённым параметром
	pushServer->parse(pushInput.data(), pushInput.size());
	// Проверяем что зафиксирована ошибка соединения
	ASSERT_TRUE(pushEvents.errorFired);
	// Проверяем что код ошибки соответствует протоколу
	ASSERT_EQ(pushEvents.errorCode, parser_http2_t::error_t::PROTOCOL_ERROR);
	// Создаём объект парсера сервера для проверки начального окна
	auto windowServer = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера окна
	events_t windowEvents;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* windowServer, windowEvents);
	// Отправляем preface сервера
	windowServer->sendPreface();
	// Формируем клиентский preface окна
	std::string windowInput(h2::proto::PREFACE);
	// Дописываем кадр настроек клиента с чрезмерным начальным окном
	h2::frame::setting_entry_t windowItem;
	// Устанавливаем идентификатор параметра начального окна
	windowItem.id = h2::setting_t::INITIAL_WINDOW_SIZE;
	// Устанавливаем значение окна сверх протокольного предела
	windowItem.value = static_cast <uint32_t> (h2::proto::MAX_WINDOW_SIZE) + 1;
	// Дописываем кадр настроек окна с одним чрезмерным параметром
	h2::frame::serialize::settings(windowInput, &windowItem, 1, false);
	// Разбираем клиентский preface с чрезмерным окном парсером окна
	windowServer->parse(windowInput.data(), windowInput.size());
	// Проверяем что зафиксирована ошибка соединения
	ASSERT_TRUE(windowEvents.errorFired);
	// Проверяем что код ошибки соответствует контролю потока
	ASSERT_EQ(windowEvents.errorCode, parser_http2_t::error_t::FLOW_CONTROL_ERROR);
}

/**
 * @brief Метод проверки отказа на неожиданном подтверждении SETTINGS
 *
 * @details Пустой SETTINGS ACK без предшествующей отправки наших настроек
 *          обязан завершаться ошибкой соединения PROTOCOL_ERROR
 *
 */
TEST_F(ParserHttp2Fixture, UnexpectedSettingsAckRefusedTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, events);
	// Формируем клиентский preface
	std::string input(h2::proto::PREFACE);
	// Дописываем пустой кадр настроек клиента
	h2::frame::serialize::settings(input, nullptr, 0, false);
	// Дописываем пустое подтверждение SETTINGS клиента без нашей отправки
	h2::frame::serialize::settings(input, nullptr, 0, true);
	// Выполняем разбор клиентского ввода парсером сервера
	server->parse(input.data(), input.size());
	// Проверяем что зафиксирована ошибка соединения
	ASSERT_TRUE(events.errorFired);
	// Проверяем что код ошибки соответствует протоколу
	ASSERT_EQ(events.errorCode, parser_http2_t::error_t::PROTOCOL_ERROR);
}

/**
 * @brief Метод проверки запрета отзыва ENABLE_CONNECT_PROTOCOL
 *
 * @details Второе объявление SETTINGS с отзывом уже данного разрешения
 *          расширенного CONNECT обязано рвать соединение ошибкой протокола
 *
 */
TEST_F(ParserHttp2Fixture, ConnectProtocolRevokeRefusedTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, events);
	// Отправляем preface сервера
	server->sendPreface();
	// Формируем клиентский preface
	std::string input(h2::proto::PREFACE);
	// Дописываем кадр настроек клиента с разрешением расширенного CONNECT
	h2::frame::setting_entry_t grantItem;
	// Устанавливаем идентификатор параметра разрешения CONNECT
	grantItem.id = h2::setting_t::ENABLE_CONNECT_PROTOCOL;
	// Разрешаем расширенный CONNECT параметром настроек
	grantItem.value = 1;
	// Дописываем кадр настроек с разрешением CONNECT
	h2::frame::serialize::settings(input, &grantItem, 1, false);
	// Разбираем клиентский preface с разрешением CONNECT парсером сервера
	server->parse(input.data(), input.size());
	// Проверяем что ошибок соединения после разрешения нет
	ASSERT_FALSE(events.errorFired);
	// Формируем кадр настроек с отзывом разрешения
	std::string revoke;
	// Отзываем разрешение расширенного CONNECT параметром настроек
	grantItem.value = 0;
	// Дописываем кадр настроек с отзывом CONNECT
	h2::frame::serialize::settings(revoke, &grantItem, 1, false);
	// Разбираем кадр отзыва разрешения парсером сервера
	server->parse(revoke.data(), revoke.size());
	// Проверяем что зафиксирована ошибка соединения
	ASSERT_TRUE(events.errorFired);
	// Проверяем что код ошибки соответствует протоколу
	ASSERT_EQ(events.errorCode, parser_http2_t::error_t::PROTOCOL_ERROR);
}

/**
 * @brief Метод проверки разбора пустого ввода парсером HTTP/2
 *
 * @details Нулевая длина до preface обязана приниматься без разобранного
 *          сообщения, а короткий заголовок кадра обязан отклоняться
 *
 */
TEST_F(ParserHttp2Fixture, EmptyAndShortInputTest){
	// Создаём объект парсера сервера
	auto server = this->make(direct_t::REQUEST);
	// Создаём объект сборщика событий парсера
	events_t events;
	// Подписываем сборщик событий на все функции обратного вызова парсера
	this->attach(* server, events);
	// Пустой ввод обязан принять ноль байт
	ASSERT_EQ(server->parse("", 0), 0u);
	// Ошибок после пустого ввода быть не обязано
	ASSERT_FALSE(events.errorFired);
	// Короткий заголовок кадра обязан разбираться в отказ заголовка
	h2::frame::header_t header;
	// Разобранная нагрузка короткого заголовка обязана отказать
	const uint8_t shortBytes[4] = {0, 0, 0, 0};
	// Разбор короткого заголовка обязан отказать
	ASSERT_FALSE(h2::frame::parser::header(shortBytes, sizeof(shortBytes), header));
	// Пустой ввод разбора заголовка обязан отказать
	ASSERT_FALSE(h2::frame::parser::header(nullptr, 0, header));
}

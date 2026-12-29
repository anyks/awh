/**
 * @file writer.cpp
 * @date 2026-08-18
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
 * @brief Проверки сборки записи бинарного контейнера ABC — учёт вместимых, строгий вид
 *        записи и круговой обход собранного через чтение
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
#include <limits>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <gtest/gtest.h>
#include "../../../include/codec/abc/abc.hpp"
#include "../../../include/sys/log.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;
/**
 * Подключаем пространство имён проекта
 */
using namespace awh;
/**
 * Подключаем пространство имён кодека ABC
 */
using namespace awh::codec;

/**
 * @brief Пространство имён работ, доступных лишь этому файлу
 *
 */
namespace {
	/**
	 * @brief Функция получения краткой записи собранных событий разбора
	 *
	 * @param data   разбираемая запись
	 * @param reader читатель бинарной записи
	 * @return       собранная последовательность событий разбора
	 *
	 */
	vector <string> replay(const vector <uint8_t> & data, abc::reader_t & reader) noexcept {
		// Собираемая последовательность событий разбора
		vector <string> result;
		// Если подача записи отвечена отказом
		if(!reader.feed(data.data(), data.size(), true))
			// Выводим собранную последовательность событий
			return result;
		/**
		 * Выполняем снятие всех собранных событий разбора
		 */
		while(reader.next()){
			// Выполняем получение значения текущего события
			const abc::reader_t::value_t value = reader.value();
			/**
			 * Определяем вид текущего события разбора
			 */
			switch(static_cast <uint8_t> (reader.event())){
				// Если событием является пустое значение
				case static_cast <uint8_t> (abc::event_t::NIL): result.push_back("null"); break;
				// Если событием является логическое значение
				case static_cast <uint8_t> (abc::event_t::BOOL): result.push_back(value.boolean ? "true" : "false"); break;
				// Если событием является начало массива
				case static_cast <uint8_t> (abc::event_t::ARRAY_BEGIN): result.push_back("["); break;
				// Если событием является конец массива
				case static_cast <uint8_t> (abc::event_t::ARRAY_END): result.push_back("]"); break;
				// Если событием является начало отображения
				case static_cast <uint8_t> (abc::event_t::MAP_BEGIN): result.push_back("{"); break;
				// Если событием является конец отображения
				case static_cast <uint8_t> (abc::event_t::MAP_END): result.push_back("}"); break;
				// Если событием является завершённый документ
				case static_cast <uint8_t> (abc::event_t::DOCUMENT): result.push_back(";"); break;
				// Если событием является окончание записи
				case static_cast <uint8_t> (abc::event_t::FINISH): result.push_back("."); break;
				// Если событием является отметка времени
				case static_cast <uint8_t> (abc::event_t::TIME): result.push_back("T" + to_string(value.integer)); break;
				// Если событием является опознаватель
				case static_cast <uint8_t> (abc::event_t::UUID): result.push_back("U" + to_string(value.data.size())); break;
				// Если событием являются двоичные данные
				case static_cast <uint8_t> (abc::event_t::BLOB): result.push_back("B" + to_string(value.data.size())); break;
				// Если событием является имя поля отображения
				case static_cast <uint8_t> (abc::event_t::KEY): result.push_back("K:" + string(value.data)); break;
				// Если событием является строка
				case static_cast <uint8_t> (abc::event_t::STRING): result.push_back("S:" + string(value.data)); break;
				// Если событием является число
				case static_cast <uint8_t> (abc::event_t::NUMBER): {
					// Если число является целым без знака
					if(static_cast <uint32_t> (value.type) & static_cast <uint32_t> (abc::type_t::UNSIGNED))
						// Выполняем добавление целого без знака
						result.push_back("N" + to_string(value.number));
					// Если число является целым со знаком
					else if(static_cast <uint32_t> (value.type) & static_cast <uint32_t> (abc::type_t::SIGNED))
						// Выполняем добавление целого со знаком
						result.push_back("N" + to_string(value.integer));
					// Если число является дробным
					else if(static_cast <uint32_t> (value.type) & static_cast <uint32_t> (abc::type_t::REAL))
						// Выполняем добавление дробного числа
						result.push_back("R" + to_string(value.real));
					// Если число является десятичным
					else if(value.type == abc::type_t::DECIMAL)
						// Выполняем добавление десятичного числа
						result.push_back("D" + string(value.negative ? "-" : "+") +
						 to_string(value.data.size()) + "e" + to_string(value.exponent));
					// Выполняем добавление целого неограниченной ширины
					else result.push_back("X" + string(value.negative ? "-" : "+") + to_string(value.data.size()));
				} break;
			}
		}
		// Выводим собранную последовательность событий
		return result;
	}
};

/**
 * @brief Проверка кругового обхода сборки и чтения
 *
 * @details Собранная запись обязана читаться своим же разбором, и выдача его обязана
 * совпадать с тем, что было уложено
 *
 */
TEST(CodecAbcWriter, Roundtrip) {
	// Сборщик бинарной записи
	abc::writer_t writer;
	// Октеты опознавателя
	const vector <uint8_t> identifier(16, 0x5A);
	// Октеты двоичного значения
	const vector <uint8_t> binary = {0x01, 0x02, 0x03};
	// Выполняем укладку отображения из шести пар
	ASSERT_TRUE(writer.mapBegin(6));
	// Выполняем укладку имени поля пустого значения
	ASSERT_TRUE(writer.text("пусто"));
	// Выполняем укладку пустого значения
	ASSERT_TRUE(writer.nil());
	// Выполняем укладку имени поля логического значения
	ASSERT_TRUE(writer.text("да"));
	// Выполняем укладку логического значения
	ASSERT_TRUE(writer.boolean(true));
	// Выполняем укладку имени поля числа
	ASSERT_TRUE(writer.text("число"));
	// Выполняем укладку целого числа со знаком
	ASSERT_TRUE(writer.number(static_cast <int64_t> (-70000)));
	// Выполняем укладку имени поля двоичных данных
	ASSERT_TRUE(writer.text("данные"));
	// Выполняем укладку двоичных данных
	ASSERT_TRUE(writer.blob(binary.data(), binary.size()));
	// Выполняем укладку имени поля опознавателя
	ASSERT_TRUE(writer.text("метка"));
	// Выполняем укладку опознавателя
	ASSERT_TRUE(writer.uuid(identifier.data(), identifier.size()));
	// Выполняем укладку имени поля массива
	ASSERT_TRUE(writer.text("список"));
	// Выполняем укладку массива из трёх значений
	ASSERT_TRUE(writer.arrayBegin(3));
	// Выполняем укладку строки
	ASSERT_TRUE(writer.text("строка"));
	// Выполняем укладку отметки времени
	ASSERT_TRUE(writer.timestamp(1755500000));
	// Выполняем укладку дробного числа двойной точности
	ASSERT_TRUE(writer.number(0.5));
	// Выполняем укладку конца массива
	ASSERT_TRUE(writer.arrayEnd());
	// Выполняем укладку конца отображения
	ASSERT_TRUE(writer.mapEnd());
	// Выполняем проверку завершённости собранной записи
	ASSERT_TRUE(writer.complete()) << "код отказа: " << abc::message(writer.error());
	// Читатель бинарной записи
	abc::reader_t reader;
	// Выполняем разбор собранной записи
	const vector <string> events = replay(writer.record(), reader);
	// Выполняем проверку собранной последовательности событий
	ASSERT_EQ(events, (vector <string> {"{", "K:пусто", "null", "K:да", "true", "K:число",
	 "N-70000", "K:данные", "B3", "K:метка", "U16", "K:список", "[", "S:строка",
	 "T1755500000", "R0.500000", "]", "}", ";", "."})) << "код отказа: " << abc::message(reader.error());
}
/**
 * @brief Проверка кругового обхода вместимых неопределённой длины
 *
 */
/**
 * @brief Проверка умещения малых чисел в один ведущий октет
 *
 * @details Целое разделено на два крупных вида по знаку НАМЕРЕННО, и довод тому один:
 * единый вид потребовал бы записи со смещённым нулём либо зигзагом, и малое
 * отрицательное число перестало бы умещаться в ведущий октет. Довод этот есть обещание о
 * размере записи, и держится он ровно до тех пор, покуда границы соблюдены
 *
 * @note Обещание такого рода уходит молча: запись, выросшая вдвое на всяком малом числе,
 * читается исправно и круговой ход проходит. Утверждается потому ДЛИНА записи, а не
 * целость её
 *
 */
TEST(CodecAbcWriter, SmallNumbersFitLeadingOctet){
	/**
	 * @brief Работа сборки записи одиночного числа
	 *
	 * @param value укладываемое число
	 * @return      собранная запись числа
	 *
	 */
	auto compose = [](const auto value) noexcept -> vector <uint8_t> {
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Если укладка числа отвечена отказом
		if(!writer.number(value))
			// Выводим пустую запись
			return vector <uint8_t> ();
		// Выводим собранную запись числа
		return writer.record();
	};
	/**
	 * Выполняем перебор всех малых чисел БЕЗ знака, умещающихся в ведущий октет
	 *
	 * @note Подробность ведущего октета значит само число, покуда оно меньше 24: значение
	 * 24 и выше объявляет ширину следующей за меткой длины
	 *
	 */
	for(uint64_t value = 0; value < 24; value++){
		// Выполняем сборку записи очередного числа без знака
		const vector <uint8_t> record = compose(value);
		// Запись обязана уместиться в один ведущий октет
		ASSERT_EQ(record.size(), static_cast <size_t> (1)) << "число: " << value;
		// Ведущий октет обязан нести крупный вид целого без знака и само число
		ASSERT_EQ(record.at(0), static_cast <uint8_t> (value)) << "число: " << value;
	}
	// Число 24 в ведущий октет уже не умещается
	ASSERT_EQ(compose(static_cast <uint64_t> (24)).size(), static_cast <size_t> (2));
	/**
	 * Выполняем перебор всех малых чисел СО знаком, умещающихся в ведущий октет
	 *
	 * @note Отрицательные числа кладутся своим крупным видом, и подробность их значит
	 * число, уменьшенное на единицу: нуля среди отрицательных нет, и место его отдано
	 * числу минус один
	 *
	 */
	for(int64_t value = -1; value >= -24; value--){
		// Выполняем сборку записи очередного числа со знаком
		const vector <uint8_t> record = compose(value);
		// Запись обязана уместиться в один ведущий октет
		ASSERT_EQ(record.size(), static_cast <size_t> (1)) << "число: " << value;
		// Ведущий октет обязан нести крупный вид отрицательного целого и само число
		ASSERT_EQ(record.at(0), static_cast <uint8_t> (0x20 + (-value - 1))) << "число: " << value;
	}
	// Число минус 25 в ведущий октет уже не умещается
	ASSERT_EQ(compose(static_cast <int64_t> (-25)).size(), static_cast <size_t> (2));
	/**
	 * Выполняем поверку кругового хода всех чисел, умещающихся в ведущий октет
	 *
	 * @note Половина вторая договора: краткость записи ничего не стоит, буде число из
	 * неё вычитывается иным
	 *
	 */
	for(int64_t value = -24; value < 24; value++){
		// Выполняем сборку записи очередного числа
		const vector <uint8_t> record = ((value < 0) ? compose(value) : compose(static_cast <uint64_t> (value)));
		// Дерево документа
		abc::document_t document;
		// Выполняем разбор записи в дерево документа
		ASSERT_TRUE(document.parse(record.data(), record.size())) << "число: " << value;
		// Снимаемое число со знаком
		int64_t number = 0;
		// Число обязано сняться со знаком
		ASSERT_TRUE(document.root().value(number)) << "число: " << value;
		// Снятое число обязано отвечать уложенному
		ASSERT_EQ(number, value) << "число: " << value;
	}
}
// Проверка кругового хода записи неопределённой длины
TEST(CodecAbcWriter, IndefiniteRoundtrip) {
	// Сборщик бинарной записи
	abc::writer_t writer;
	// Выполняем укладку массива неопределённой длины
	ASSERT_TRUE(writer.arrayBegin());
	// Выполняем укладку отображения неопределённой длины
	ASSERT_TRUE(writer.mapBegin());
	// Выполняем укладку имени поля отображения
	ASSERT_TRUE(writer.text("ключ"));
	// Выполняем укладку значения поля отображения
	ASSERT_TRUE(writer.number(static_cast <uint64_t> (5)));
	// Выполняем укладку конца отображения
	ASSERT_TRUE(writer.mapEnd());
	// Выполняем укладку конца массива
	ASSERT_TRUE(writer.arrayEnd());
	// Выполняем проверку завершённости собранной записи
	ASSERT_TRUE(writer.complete()) << "код отказа: " << abc::message(writer.error());
	// Читатель бинарной записи
	abc::reader_t reader;
	// Выполняем разбор собранной записи
	const vector <string> events = replay(writer.record(), reader);
	// Выполняем проверку собранной последовательности событий
	ASSERT_EQ(events, (vector <string> {"[", "{", "K:ключ", "N5", "}", "]", ";", "."}))
		<< "код отказа: " << abc::message(reader.error());
}
/**
 * @brief Проверка кругового обхода расширений
 *
 * @details Порядок, равный нулю, укладывается целым неограниченной ширины: значение у
 * них одно и то же, а строгий вид записи обязывает одному значению отвечать одной записи
 *
 */
TEST(CodecAbcWriter, ExtensionRoundtrip) {
	// Октеты величины числа
	const vector <uint8_t> magnitude = {0x39, 0x30, 0x01};
	// Сборщик бинарной записи
	abc::writer_t writer;
	// Выполняем укладку массива из трёх значений
	ASSERT_TRUE(writer.arrayBegin(3));
	// Выполняем укладку целого числа неограниченной ширины
	ASSERT_TRUE(writer.bignum(magnitude.data(), magnitude.size(), true));
	// Выполняем укладку десятичного числа
	ASSERT_TRUE(writer.decimal(magnitude.data(), magnitude.size(), false, -3));
	// Выполняем укладку десятичного числа с нулевым порядком
	ASSERT_TRUE(writer.decimal(magnitude.data(), magnitude.size(), false, 0));
	// Выполняем укладку конца массива
	ASSERT_TRUE(writer.arrayEnd());
	// Читатель бинарной записи
	abc::reader_t reader;
	// Выполняем разбор собранной записи
	const vector <string> events = replay(writer.record(), reader);
	// Выполняем проверку собранной последовательности событий
	ASSERT_EQ(events, (vector <string> {"[", "X-3", "D+3e-3", "X+3", "]", ";", "."}))
		<< "код отказа: " << abc::message(reader.error());
}
/**
 * @brief Проверка учёта вместимых сборкой
 *
 * @details Учёт ведётся сборкой, а не оставляется на разбор: запись, собранная неверно,
 * до разбора вовсе не доходит
 *
 */
TEST(CodecAbcWriter, ContainerAccounting) {
	// Выполняем проверку отказа на значение сверх объявленной длины
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем укладку массива из одного значения
		ASSERT_TRUE(writer.arrayBegin(1));
		// Выполняем укладку первого значения массива
		ASSERT_TRUE(writer.nil());
		// Выполняем проверку отказа на укладку значения сверх объявленной длины
		ASSERT_FALSE(writer.nil());
		// Выполняем проверку кода отказа
		ASSERT_EQ(writer.error(), abc::error_t::CONTAINER_OVERFLOW);
	}
	// Выполняем проверку отказа на вместимое, закрытое недособранным
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем укладку массива из двух значений
		ASSERT_TRUE(writer.arrayBegin(2));
		// Выполняем укладку первого значения массива
		ASSERT_TRUE(writer.nil());
		// Выполняем проверку отказа на закрытие недособранного массива
		ASSERT_FALSE(writer.arrayEnd());
		// Выполняем проверку кода отказа
		ASSERT_EQ(writer.error(), abc::error_t::UNBALANCED_CONTAINER);
	}
	// Выполняем проверку отказа на закрытие вместимого иного вида
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем укладку массива из нуля значений
		ASSERT_TRUE(writer.arrayBegin(0));
		// Выполняем проверку отказа на закрытие массива концом отображения
		ASSERT_FALSE(writer.mapEnd());
		// Выполняем проверку кода отказа
		ASSERT_EQ(writer.error(), abc::error_t::UNBALANCED_CONTAINER);
	}
	// Выполняем проверку отказа на конец вместимого вне вместимого
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем проверку отказа на закрытие вместимого, какого нет
		ASSERT_FALSE(writer.arrayEnd());
		// Выполняем проверку кода отказа
		ASSERT_EQ(writer.error(), abc::error_t::UNBALANCED_CONTAINER);
	}
	// Выполняем проверку отказа на отображение, закрытое на имени поля
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем укладку отображения неопределённой длины
		ASSERT_TRUE(writer.mapBegin());
		// Выполняем укладку имени поля отображения
		ASSERT_TRUE(writer.text("ключ"));
		// Выполняем проверку отказа на закрытие отображения без значения
		ASSERT_FALSE(writer.mapEnd());
		// Выполняем проверку кода отказа
		ASSERT_EQ(writer.error(), abc::error_t::MISSING_VALUE);
	}
	// Выполняем проверку отказа на вместимое именем поля отображения
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем укладку отображения из одной пары
		ASSERT_TRUE(writer.mapBegin(1));
		// Выполняем проверку отказа на укладку массива именем поля
		ASSERT_FALSE(writer.arrayBegin(0));
		// Выполняем проверку кода отказа
		ASSERT_EQ(writer.error(), abc::error_t::INVALID_KEY);
	}
	// Выполняем проверку незавершённости недособранной записи
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем укладку массива из одного значения
		ASSERT_TRUE(writer.arrayBegin(1));
		// Выполняем укладку значения массива
		ASSERT_TRUE(writer.nil());
		// Выполняем проверку незавершённости собранной записи
		ASSERT_FALSE(writer.complete());
		// Выполняем проверку глубины вложенности сборки
		ASSERT_EQ(writer.depth(), 1u);
	}
}
/**
 * @brief Проверка отказа на повторяющееся имя поля отображения
 *
 */
TEST(CodecAbcWriter, DuplicateKey) {
	// Сборщик бинарной записи
	abc::writer_t writer;
	// Выполняем укладку отображения из двух пар
	ASSERT_TRUE(writer.mapBegin(2));
	// Выполняем укладку имени первого поля отображения
	ASSERT_TRUE(writer.text("ключ"));
	// Выполняем укладку значения первого поля отображения
	ASSERT_TRUE(writer.nil());
	// Выполняем проверку отказа на повторяющееся имя поля
	ASSERT_FALSE(writer.text("ключ"));
	// Выполняем проверку кода отказа
	ASSERT_EQ(writer.error(), abc::error_t::DUPLICATE_KEY);
}
/**
 * @brief Проверка строгого вида записи
 *
 * @details Строгий вид нужен там, где запись подписывается: одинаковое содержимое
 * обязано давать одинаковые октеты, иначе подпись при пересборке перестаёт совпадать
 *
 */
TEST(CodecAbcWriter, Canonical) {
	// Настройки сборки записи строгого вида
	abc::writer_t::settings_t settings;
	// Выполняем установку признака строгого вида записи
	settings.canonical = true;
	// Выполняем проверку отказа на неопределённую длину вместимого
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем установку настроек сборки записи
		writer.settings(settings);
		// Выполняем проверку отказа на укладку массива неопределённой длины
		ASSERT_FALSE(writer.arrayBegin());
		// Выполняем проверку кода отказа
		ASSERT_EQ(writer.error(), abc::error_t::INDEFINITE_REFUSED);
	}
	// Выполняем проверку отказа на имена полей не по возрастанию
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем установку настроек сборки записи
		writer.settings(settings);
		// Выполняем укладку отображения из двух пар
		ASSERT_TRUE(writer.mapBegin(2));
		// Выполняем укладку имени первого поля отображения
		ASSERT_TRUE(writer.text("яблоко"));
		// Выполняем укладку значения первого поля отображения
		ASSERT_TRUE(writer.nil());
		// Выполняем проверку отказа на имя поля, стоящее ниже прежнего
		ASSERT_FALSE(writer.text("арбуз"));
		// Выполняем проверку кода отказа
		ASSERT_EQ(writer.error(), abc::error_t::UNORDERED_KEY);
	}
	// Выполняем проверку приёма имён полей по возрастанию
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем установку настроек сборки записи
		writer.settings(settings);
		// Выполняем укладку отображения из двух пар
		ASSERT_TRUE(writer.mapBegin(2));
		// Выполняем укладку имени первого поля отображения
		ASSERT_TRUE(writer.text("арбуз"));
		// Выполняем укладку значения первого поля отображения
		ASSERT_TRUE(writer.nil());
		// Выполняем укладку имени второго поля отображения
		ASSERT_TRUE(writer.text("яблоко"));
		// Выполняем укладку значения второго поля отображения
		ASSERT_TRUE(writer.nil());
		// Выполняем укладку конца отображения
		ASSERT_TRUE(writer.mapEnd());
		// Выполняем проверку завершённости собранной записи
		ASSERT_TRUE(writer.complete()) << "код отказа: " << abc::message(writer.error());
	}
	// Выполняем проверку того, что имена сличаются записью, а не длиною
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем установку настроек сборки записи
		writer.settings(settings);
		// Выполняем укладку отображения из двух пар
		ASSERT_TRUE(writer.mapBegin(2));
		// Выполняем укладку имени первого поля отображения
		ASSERT_TRUE(writer.text("аб"));
		// Выполняем укладку значения первого поля отображения
		ASSERT_TRUE(writer.nil());
		// Выполняем укладку имени второго поля отображения, начинающегося тем же
		ASSERT_TRUE(writer.text("абв"));
		// Выполняем укладку значения второго поля отображения
		ASSERT_TRUE(writer.nil());
		// Выполняем проверку завершённости укладки
		ASSERT_TRUE(writer.mapEnd()) << "код отказа: " << abc::message(writer.error());
	}
}
/**
 * @brief Проверка отказов укладки значений
 *
 */
TEST(CodecAbcWriter, ValueFailures) {
	// Выполняем проверку отказа на строку, кодировке не отвечающую
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем проверку отказа на укладку негодной строки
		ASSERT_FALSE(writer.text(string_view("\xC0\x80", 2)));
		// Выполняем проверку кода отказа
		ASSERT_EQ(writer.error(), abc::error_t::INVALID_ENCODING);
	}
	// Выполняем проверку отказа на опознаватель недопустимой ширины
	{
		// Октеты опознавателя недопустимой ширины
		const vector <uint8_t> identifier(8, 0x11);
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем проверку отказа на укладку опознавателя
		ASSERT_FALSE(writer.uuid(identifier.data(), identifier.size()));
		// Выполняем проверку кода отказа
		ASSERT_EQ(writer.error(), abc::error_t::INVALID_LENGTH);
	}
	// Выполняем проверку отказа на неканоническую запись величины
	{
		// Октеты величины с нулевым старшим октетом
		const vector <uint8_t> magnitude = {0x01, 0x00};
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем проверку отказа на укладку числа неограниченной ширины
		ASSERT_FALSE(writer.bignum(magnitude.data(), magnitude.size(), false));
		// Выполняем проверку кода отказа
		ASSERT_EQ(writer.error(), abc::error_t::INVALID_BIGNUM);
	}
	// Выполняем проверку отказа на величину, объявленную отрицательным нулём
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем проверку отказа на укладку отрицательного нуля
		ASSERT_FALSE(writer.bignum(nullptr, 0, true));
		// Выполняем проверку кода отказа
		ASSERT_EQ(writer.error(), abc::error_t::INVALID_BIGNUM);
	}
	// Выполняем проверку того, что отказ сборки останавливает её насовсем
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем проверку отказа на укладку негодной строки
		ASSERT_FALSE(writer.text(string_view("\xFE", 1)));
		// Выполняем проверку отказа на укладку значения после отказа
		ASSERT_FALSE(writer.nil());
		// Выполняем проверку незавершённости собранной записи
		ASSERT_FALSE(writer.complete());
		// Выполняем сброс состояния сборки
		writer.reset();
		// Выполняем проверку укладки значения после сброса состояния
		ASSERT_TRUE(writer.nil());
		// Выполняем проверку завершённости собранной записи
		ASSERT_TRUE(writer.complete());
	}
}
/**
 * @brief Проверка наименьшей записи собранных значений
 *
 * @details Наименьшая запись обязана быть единственной: иначе одно и то же значение
 * записалось бы двумя видами, и подпись при пересборке перестала бы совпадать
 *
 */
TEST(CodecAbcWriter, SmallestRecord) {
	/**
	 * Проверяемые значения вместе с ожидаемой длиной записи
	 */
	const vector <pair <uint64_t, size_t>> values = {
		{0, 1}, {23, 1}, {24, 2}, {255, 2}, {256, 3}, {65535, 3}, {65536, 5},
		{4294967295ull, 5}, {4294967296ull, 9}, {numeric_limits <uint64_t>::max(), 9}
	};
	/**
	 * Выполняем перебор всех проверяемых значений
	 */
	for(const auto & item : values){
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем укладку целого числа без знака
		ASSERT_TRUE(writer.number(item.first));
		// Выполняем проверку длины собранной записи
		ASSERT_EQ(writer.record().size(), item.second) << "значение: " << item.first;
	}
	// Выполняем проверку того, что пустое отображение занимает один октет
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем укладку пустого отображения
		ASSERT_TRUE(writer.mapBegin(0));
		// Выполняем укладку конца отображения
		ASSERT_TRUE(writer.mapEnd());
		// Выполняем проверку длины собранной записи
		ASSERT_EQ(writer.record().size(), 1u);
	}
}

/**
 * @brief Проверка строки, собираемой кусками
 *
 * @details Строка эта кладётся, когда длина её наперёд неизвестна: так большой текст
 *          уходит в запись потоком, не собираясь в памяти целиком
 *
 */
TEST(CodecAbcWriter, SegmentedString) {
	// Сборщик бинарной записи
	abc::writer_t writer;
	// Выполняем укладку начала строки, собираемой кусками
	ASSERT_TRUE(writer.textBegin()) << "код отказа: " << abc::message(writer.error());
	// Выполняем укладку первого куска строки
	ASSERT_TRUE(writer.text("первый кусок, "));
	// Выполняем укладку второго куска строки
	ASSERT_TRUE(writer.text("второй кусок"));
	// Выполняем укладку конца строки, собираемой кусками
	ASSERT_TRUE(writer.textEnd()) << "код отказа: " << abc::message(writer.error());
	// Выполняем проверку завершённости собранной записи
	ASSERT_TRUE(writer.complete());
	// Разбиратель бинарной записи
	abc::reader_t reader;
	// Выполняем подачу собранной записи разбирателю
	ASSERT_TRUE(reader.feed(writer.record().data(), writer.record().size(), true))
		<< "код отказа: " << abc::message(reader.error());
	// Собираемое содержимое строки
	string content;
	// Виды снятых событий разбора
	vector <abc::event_t> events;
	/**
	 * Выполняем снятие всех событий разбора
	 */
	while(reader.next()){
		// Выполняем запоминание вида снятого события
		events.push_back(reader.event());
		// Если событием является кусок строки
		if(reader.event() == abc::event_t::STRING)
			// Выполняем накопление содержимого куска
			content.append(reader.value().data);
	}
	// Выполняем проверку череды снятых событий
	ASSERT_EQ(events, (vector <abc::event_t> {
		abc::event_t::STRING_BEGIN, abc::event_t::STRING, abc::event_t::STRING,
		abc::event_t::STRING_END, abc::event_t::DOCUMENT, abc::event_t::FINISH
	}));
	// Выполняем проверку собранного содержимого строки
	ASSERT_EQ(content, "первый кусок, второй кусок");
}
/**
 * @brief Проверка отказов при сборке значения кусками
 *
 */
TEST(CodecAbcWriter, SegmentedRefusals) {
	/**
	 * Выполняем проверку отказа неопределённой длины при строгом виде записи
	 */
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Получаем настройки сборки записи
		abc::writer_t::settings_t settings = writer.settings();
		// Выполняем установку строгого вида записи
		settings.canonical = true;
		// Выполняем установку настроек сборки записи
		writer.settings(settings);
		// Выполняем проверку отказа начала строки, собираемой кусками
		ASSERT_FALSE(writer.textBegin());
		// Выполняем проверку кода отказа
		ASSERT_EQ(writer.error(), abc::error_t::INDEFINITE_REFUSED);
	}
	/**
	 * Выполняем проверку отказа куска иного вида
	 */
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем укладку начала строки, собираемой кусками
		ASSERT_TRUE(writer.textBegin());
		// Выполняем проверку отказа укладки двоичных данных куском строки
		ASSERT_FALSE(writer.blob("октеты", 6));
		// Выполняем проверку кода отказа
		ASSERT_EQ(writer.error(), abc::error_t::INVALID_SEGMENT);
	}
	/**
	 * Выполняем проверку отказа значения иного вида внутри собираемого
	 */
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем укладку начала двоичных данных, собираемых кусками
		ASSERT_TRUE(writer.blobBegin());
		// Выполняем проверку отказа укладки числа внутрь собираемого значения
		ASSERT_FALSE(writer.number(static_cast <uint64_t> (7)));
		// Выполняем проверку кода отказа
		ASSERT_EQ(writer.error(), abc::error_t::INVALID_SEGMENT);
	}
	/**
	 * Выполняем проверку отказа собираемого значения именем поля отображения
	 */
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем укладку начала отображения
		ASSERT_TRUE(writer.mapBegin(1));
		// Выполняем проверку отказа собираемого значения именем поля
		ASSERT_FALSE(writer.textBegin());
		// Выполняем проверку кода отказа
		ASSERT_EQ(writer.error(), abc::error_t::INVALID_KEY);
	}
	/**
	 * Выполняем проверку отказа конца, не отвечающего началу
	 */
	{
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем укладку начала строки, собираемой кусками
		ASSERT_TRUE(writer.textBegin());
		// Выполняем проверку отказа конца двоичных данных у начатой строки
		ASSERT_FALSE(writer.blobEnd());
		// Выполняем проверку кода отказа
		ASSERT_EQ(writer.error(), abc::error_t::UNBALANCED_CONTAINER);
	}
}
/**
 * @brief Проверка сборки двоичных данных кусками внутри вместимого
 *
 */
TEST(CodecAbcWriter, SegmentedBlobInsideContainer) {
	// Сборщик бинарной записи
	abc::writer_t writer;
	// Выполняем укладку начала массива из двух значений
	ASSERT_TRUE(writer.arrayBegin(2));
	// Выполняем укладку начала двоичных данных, собираемых кусками
	ASSERT_TRUE(writer.blobBegin());
	// Выполняем укладку первого куска двоичных данных
	ASSERT_TRUE(writer.blob("\x01\x02", 2));
	// Выполняем укладку второго куска двоичных данных
	ASSERT_TRUE(writer.blob("\x03", 1));
	// Выполняем укладку конца двоичных данных
	ASSERT_TRUE(writer.blobEnd()) << "код отказа: " << abc::message(writer.error());
	/**
	 * Выполняем укладку второго значения массива: значение, собранное кусками, есть
	 * ОДНО значение вместившего, а не череда их
	 */
	ASSERT_TRUE(writer.number(static_cast <uint64_t> (42)));
	// Выполняем укладку конца массива
	ASSERT_TRUE(writer.arrayEnd()) << "код отказа: " << abc::message(writer.error());
	// Выполняем проверку завершённости собранной записи
	ASSERT_TRUE(writer.complete());
	// Разбиратель бинарной записи
	abc::reader_t reader;
	// Выполняем подачу собранной записи разбирателю
	ASSERT_TRUE(reader.feed(writer.record().data(), writer.record().size(), true))
		<< "код отказа: " << abc::message(reader.error());
	// Количество снятых значений массива
	size_t values = 0;
	// Собираемое содержимое двоичных данных
	string content;
	/**
	 * Выполняем снятие всех событий разбора
	 */
	while(reader.next()){
		// Если событием является кусок двоичных данных
		if(reader.event() == abc::event_t::BLOB)
			// Выполняем накопление содержимого куска
			content.append(reader.value().data);
		// Если событием является конец собранного значения либо число
		if((reader.event() == abc::event_t::BLOB_END) || (reader.event() == abc::event_t::NUMBER))
			// Выполняем учёт снятого значения массива
			values++;
	}
	// Выполняем проверку количества снятых значений массива
	ASSERT_EQ(values, 2ul);
	// Выполняем проверку собранного содержимого двоичных данных
	ASSERT_EQ(content.size(), 3ul);
}
/**
 * @brief Проверка укладки содержимого ссылкой
 *
 */
TEST(CodecAbcWriter, ReferencedContent){
	// Сборка бинарной записи
	abc::writer_t writer;
	// Выполняем получение настроек сборки записи
	abc::writer_t::settings_t settings = writer.settings();
	// Выполняем установку порога укладки содержимого ссылкой
	settings.reference = 16;
	// Выполняем установку настроек сборки записи
	writer.settings(settings);
	// Крупное значение, укладываемое ссылкой
	const string large(1024, 'a');
	// Мелкое значение, укладываемое копией
	const string small(4, 'b');
	// Выполняем укладку начала массива
	ASSERT_TRUE(writer.arrayBegin(static_cast <uint64_t> (2)));
	// Выполняем укладку крупного значения
	ASSERT_TRUE(writer.text(large)) << "код отказа: " << abc::message(writer.error());
	// Выполняем укладку мелкого значения
	ASSERT_TRUE(writer.text(small));
	// Выполняем укладку конца массива
	ASSERT_TRUE(writer.arrayEnd());
	// Выполняем проверку завершённости собранной записи
	ASSERT_TRUE(writer.complete());
	// Выполняем получение кусков собранной записи
	const vector <abc::piece_t> pieces = writer.pieces();
	/**
	 * Выполняем проверку того, что крупное значение уложено ссылкой: буфер собираемой
	 * записи октетов его не держит вовсе, и выдача идёт кусками
	 */
	ASSERT_GT(pieces.size(), 1ul);
	// Признак того, что октеты крупного значения выданы своей же памятью
	bool referenced = false;
	// Общая длина кусков собранной записи
	size_t length = 0;
	/**
	 * Выполняем перебор кусков собранной записи
	 */
	for(auto & piece : pieces){
		// Выполняем учёт длины куска собранной записи
		length += piece.size;
		// Если кусок выдан памятью крупного значения
		if(piece.buffer == large.data()){
			// Выполняем установку признака укладки ссылкой
			referenced = true;
			// Выполняем проверку размера куска собранной записи
			ASSERT_EQ(piece.size, large.size());
		}
	}
	// Выполняем проверку того, что крупное значение уложено ссылкой
	ASSERT_TRUE(referenced);
	// Выполняем проверку длины собранной записи
	ASSERT_EQ(length, writer.length());
	/**
	 * Выполняем проверку того, что цельная запись выходит той же самой: выдача её
	 * вклеивает содержимое, уложенное ссылкой, и потребителю ничего не меняется
	 */
	const vector <uint8_t> record = writer.record();
	// Выполняем проверку длины цельной записи
	ASSERT_EQ(record.size(), length);
	// Разбиратель бинарной записи
	abc::reader_t reader;
	// Выполняем подачу собранной записи разбирателю
	ASSERT_TRUE(reader.feed(record.data(), record.size(), true))
		<< "код отказа: " << abc::message(reader.error());
	// Собираемые значения массива
	vector <string> values;
	/**
	 * Выполняем снятие всех событий разбора
	 */
	while(reader.next()){
		// Если событием является строковое значение
		if(reader.event() == abc::event_t::STRING)
			// Выполняем накопление снятого значения
			values.push_back(string(reader.value().data));
	}
	// Выполняем проверку количества снятых значений
	ASSERT_EQ(values.size(), 2ul);
	// Выполняем проверку крупного значения
	ASSERT_EQ(values.front(), large);
	// Выполняем проверку мелкого значения
	ASSERT_EQ(values.back(), small);
}
/**
 * @brief Проверка укладки имени поля отображения копией
 *
 */
TEST(CodecAbcWriter, ReferencedKeysAreCopied){
	// Сборка бинарной записи
	abc::writer_t writer;
	// Выполняем получение настроек сборки записи
	abc::writer_t::settings_t settings = writer.settings();
	// Выполняем установку порога укладки содержимого ссылкой
	settings.reference = 8;
	// Выполняем установку строгого вида записи
	settings.canonical = true;
	// Выполняем установку настроек сборки записи
	writer.settings(settings);
	// Имена полей отображения, чья длина порог укладки ссылкой превышает
	const string first(32, 'a'), second(32, 'b');
	// Выполняем укладку начала отображения
	ASSERT_TRUE(writer.mapBegin(static_cast <uint64_t> (2)));
	// Выполняем укладку первого имени поля
	ASSERT_TRUE(writer.text(first)) << "код отказа: " << abc::message(writer.error());
	// Выполняем укладку значения первого поля
	ASSERT_TRUE(writer.number(static_cast <uint64_t> (1)));
	/**
	 * Выполняем укладку второго имени поля: сличается оно отрезком в буфере собираемой
	 * записи, и уложи мы имя ссылкой, сличать было бы нечего
	 */
	ASSERT_TRUE(writer.text(second)) << "код отказа: " << abc::message(writer.error());
	// Выполняем укладку значения второго поля
	ASSERT_TRUE(writer.number(static_cast <uint64_t> (2)));
	// Выполняем укладку конца отображения
	ASSERT_TRUE(writer.mapEnd());
	// Выполняем проверку завершённости собранной записи
	ASSERT_TRUE(writer.complete());
	// Выполняем проверку того, что имена полей уложены не по возрастанию
	abc::writer_t other;
	// Выполняем установку настроек сборки записи
	other.settings(settings);
	// Выполняем укладку начала отображения
	ASSERT_TRUE(other.mapBegin(static_cast <uint64_t> (2)));
	// Выполняем укладку первого имени поля
	ASSERT_TRUE(other.text(second));
	// Выполняем укладку значения первого поля
	ASSERT_TRUE(other.number(static_cast <uint64_t> (1)));
	// Выполняем проверку отказа на имя поля, стоящее не по возрастанию
	ASSERT_FALSE(other.text(first));
	// Выполняем проверку кода отказа сборки
	ASSERT_EQ(other.error(), abc::error_t::UNORDERED_KEY);
}
/**
 * @brief Проверка сличения имён полей после вклейки содержимого
 *
 */
TEST(CodecAbcWriter, FlattenKeepsKeys){
	// Сборка бинарной записи
	abc::writer_t writer;
	// Выполняем получение настроек сборки записи
	abc::writer_t::settings_t settings = writer.settings();
	// Выполняем установку порога укладки содержимого ссылкой
	settings.reference = 8;
	// Выполняем установку строгого вида записи
	settings.canonical = true;
	// Выполняем установку настроек сборки записи
	writer.settings(settings);
	// Крупное значение, укладываемое ссылкой
	const string large(256, 'z');
	// Выполняем укладку начала отображения
	ASSERT_TRUE(writer.mapBegin(static_cast <uint64_t> (3)));
	// Выполняем укладку первого имени поля
	ASSERT_TRUE(writer.text("bbb"));
	// Выполняем укладку крупного значения первого поля
	ASSERT_TRUE(writer.text(large));
	/**
	 * Выполняем укладку второго имени поля: стоит оно ПОСЛЕ содержимого, уложенного
	 * ссылкой, и вклейка того содержимого отрезок его сдвигает
	 */
	ASSERT_TRUE(writer.text("ccc"));
	// Выполняем укладку значения второго поля
	ASSERT_TRUE(writer.number(static_cast <uint64_t> (1)));
	/**
	 * Выполняем выдачу цельной записи посреди сборки: выдача эта вклеивает содержимое,
	 * уложенное ссылкой, и отрезок имени поля, уложенного прежде, обязан быть сдвинут
	 * на вклеенное - иначе сличение имён сличало бы не имена
	 */
	ASSERT_FALSE(writer.record().empty());
	/**
	 * Выполняем укладку третьего имени поля, стоящего по возрастанию: сдвинь мы отрезок
	 * имени неверно, сличалось бы оно с октетами крупного значения, и имя, стоящее по
	 * возрастанию, было бы отвергнуто ни за что
	 */
	ASSERT_TRUE(writer.text("ddd")) << "код отказа: " << abc::message(writer.error());
	// Выполняем укладку значения третьего поля
	ASSERT_TRUE(writer.number(static_cast <uint64_t> (2)));
	// Выполняем укладку конца отображения
	ASSERT_TRUE(writer.mapEnd());
	// Выполняем проверку завершённости собранной записи
	ASSERT_TRUE(writer.complete());
}
/**
 * @brief Проверка открытого расширения
 *
 */
TEST(CodecAbcWriter, CustomExtension){
	// Сборка бинарной записи
	abc::writer_t writer;
	// Октеты расширения, заведённого потребителем
	const string content = "\x01\x02\x03\x04";
	// Выполняем укладку начала массива
	ASSERT_TRUE(writer.arrayBegin(static_cast <uint64_t> (3)));
	// Выполняем укладку расширения с малым номером подвида
	ASSERT_TRUE(writer.custom(static_cast <uint64_t> (7), content.data(), content.size()))
		<< "код отказа: " << abc::message(writer.error());
	// Выполняем укладку расширения с крупным номером подвида
	ASSERT_TRUE(writer.custom(numeric_limits <uint64_t>::max(), content.data(), content.size()));
	// Выполняем укладку расширения без октетов
	ASSERT_TRUE(writer.custom(static_cast <uint64_t> (0), nullptr, 0));
	// Выполняем укладку конца массива
	ASSERT_TRUE(writer.arrayEnd());
	// Выполняем проверку завершённости собранной записи
	ASSERT_TRUE(writer.complete());
	// Разбиратель бинарной записи
	abc::reader_t reader;
	// Выполняем подачу собранной записи разбирателю
	ASSERT_TRUE(reader.feed(writer.record().data(), writer.record().size(), true))
		<< "код отказа: " << abc::message(reader.error());
	// Снятые номера подвидов расширения
	vector <uint64_t> subtypes;
	// Снятое содержимое расширений
	vector <string> contents;
	/**
	 * Выполняем снятие всех событий разбора
	 */
	while(reader.next()){
		// Если событием является открытое расширение
		if(reader.event() == abc::event_t::CUSTOM){
			// Выполняем получение значения текущего события
			const abc::reader_t::value_t value = reader.value();
			// Выполняем проверку вида значения
			ASSERT_EQ(value.type, abc::type_t::CUSTOM);
			// Выполняем накопление номера подвида расширения
			subtypes.push_back(value.number);
			// Выполняем накопление содержимого расширения
			contents.push_back(string(value.data));
		}
	}
	// Выполняем проверку количества снятых расширений
	ASSERT_EQ(subtypes.size(), 3ul);
	// Выполняем проверку малого номера подвида
	ASSERT_EQ(subtypes.at(0), static_cast <uint64_t> (7));
	// Выполняем проверку крупного номера подвида
	ASSERT_EQ(subtypes.at(1), numeric_limits <uint64_t>::max());
	// Выполняем проверку номера подвида расширения без октетов
	ASSERT_EQ(subtypes.at(2), static_cast <uint64_t> (0));
	// Выполняем проверку содержимого первого расширения
	ASSERT_EQ(contents.at(0), content);
	// Выполняем проверку содержимого расширения без октетов
	ASSERT_TRUE(contents.at(2).empty());
}
/**
 * @brief Проверка объявления размаха вместимого
 *
 * @details Размах даёт чтению пропустить вместимое одним сложением вместо обхода всех
 * его значений. Метка эта есть расширение проволочной записи, оттого настройка по
 * умолчанию снята: запись, собранная без неё, не отличается от прежней ни одним октетом
 *
 */
TEST(CodecAbcWriter, SpannedContainer) {
	// Сборщик записи без объявления размаха
	abc::writer_t plain;
	// Выполняем сборку записи с вложенным перечнем
	ASSERT_TRUE(plain.mapBegin(1));
	// Выполняем укладку имени поля отображения
	ASSERT_TRUE(plain.text("груз"));
	// Выполняем заведение вложенного перечня
	ASSERT_TRUE(plain.arrayBegin(4));
	/**
	 * Выполняем укладку значений вложенного перечня
	 */
	for(uint64_t i = 0; i < 4; i++)
		// Выполняем укладку очередного значения перечня
		ASSERT_TRUE(plain.number(i));
	// Выполняем закрытие вложенного перечня
	ASSERT_TRUE(plain.arrayEnd());
	// Выполняем закрытие отображения
	ASSERT_TRUE(plain.mapEnd());
	// Октеты записи без объявления размаха
	const vector <uint8_t> bare = plain.record();
	// Сборщик записи с объявлением размаха
	abc::writer_t spanned;
	// Настройки сборки записи
	abc::writer_t::settings_t settings = spanned.settings();
	// Выполняем установку порога объявления размаха
	settings.spanned = 4;
	// Выполняем установку настроек сборки записи
	spanned.settings(settings);
	// Выполняем сборку той же записи с объявлением размаха
	ASSERT_TRUE(spanned.mapBegin(1));
	// Выполняем укладку имени поля отображения
	ASSERT_TRUE(spanned.text("груз"));
	// Выполняем заведение вложенного перечня
	ASSERT_TRUE(spanned.arrayBegin(4));
	/**
	 * Выполняем укладку значений вложенного перечня
	 */
	for(uint64_t i = 0; i < 4; i++)
		// Выполняем укладку очередного значения перечня
		ASSERT_TRUE(spanned.number(i));
	// Выполняем закрытие вложенного перечня
	ASSERT_TRUE(spanned.arrayEnd());
	// Выполняем закрытие отображения
	ASSERT_TRUE(spanned.mapEnd());
	// Октеты записи с объявлением размаха
	const vector <uint8_t> wide = spanned.record();
	/**
	 * Выполняем проверку того, что запись с размахом длиннее ровно на метку и размах.
	 *
	 * Отображение из одной пары порога не достигает, и размах объявляется лишь у
	 * перечня: платит за размах только тот, кто его получает
	 */
	ASSERT_EQ(wide.size(), bare.size() + 1 + abc::SPAN_LENGTH);
	// Дерево документа записи без размаха
	abc::document_t first;
	// Выполняем разбор записи без размаха
	ASSERT_TRUE(first.parse(bare.data(), bare.size()));
	// Дерево документа записи с размахом
	abc::document_t second;
	/**
	 * Выполняем разбор записи с размахом: метка размаха разбору ПРОЗРАЧНА, и дерево
	 * обязано выйти тем же самым
	 */
	ASSERT_TRUE(second.parse(wide.data(), wide.size()));
	// Владеющее значение записи без размаха
	abc::value_t plainValue;
	// Выполняем разбор записи без размаха во владеющее значение
	ASSERT_TRUE(plainValue.parse(bare.data(), bare.size()));
	// Владеющее значение записи с размахом
	abc::value_t spannedValue;
	// Выполняем разбор записи с размахом во владеющее значение
	ASSERT_TRUE(spannedValue.parse(wide.data(), wide.size()));
	// Выполняем проверку того, что значения сошлись
	ASSERT_EQ(spannedValue, plainValue);
}
/**
 * @brief Проверка пропуска вместимого по объявленному размаху
 *
 */
TEST(CodecAbcWriter, SpannedSkip) {
	// Сборщик записи с объявлением размаха
	abc::writer_t writer;
	// Настройки сборки записи
	abc::writer_t::settings_t settings = writer.settings();
	// Выполняем установку порога объявления размаха
	settings.spanned = 8;
	// Выполняем установку настроек сборки записи
	writer.settings(settings);
	// Выполняем заведение отображения из двух полей
	ASSERT_TRUE(writer.mapBegin(2));
	// Выполняем укладку имени первого поля отображения
	ASSERT_TRUE(writer.text("груз"));
	// Выполняем заведение крупного вложенного перечня
	ASSERT_TRUE(writer.arrayBegin(64));
	/**
	 * Выполняем укладку значений крупного вложенного перечня
	 */
	for(uint64_t i = 0; i < 64; i++)
		// Выполняем укладку очередного значения перечня
		ASSERT_TRUE(writer.number(i));
	// Выполняем закрытие крупного вложенного перечня
	ASSERT_TRUE(writer.arrayEnd());
	// Выполняем укладку имени второго поля отображения
	ASSERT_TRUE(writer.text("хвост"));
	// Выполняем укладку искомого значения
	ASSERT_TRUE(writer.text("искомое"));
	// Выполняем закрытие отображения
	ASSERT_TRUE(writer.mapEnd());
	// Октеты собранной записи
	const vector <uint8_t> record = writer.record();
	/**
	 * @brief Опора прямой выдачи событий разбора
	 *
	 * @details Пропуск зовётся ТОЛЬКО из обработчика прямой выдачи: события копятся
	 * очередью, и к выдаче события разбор уходит вперёд - пропускать к тому времени
	 * уже нечего
	 *
	 */
	struct Sink {
		// Количество снятых событий разбора
		size_t counted = 0;
		// Снятое строковое значение
		string last;
	} sink;
	// Поточный разбиратель записи
	abc::reader_t reader;
	// Выполняем установку обработчика прямой выдачи событий разбора
	reader.handler([](void * context, abc::reader_t & reader, const abc::event_t event) noexcept -> void {
		// Выполняем получение опоры прямой выдачи событий
		Sink * sink = reinterpret_cast <Sink *> (context);
		// Выполняем учёт снятого события разбора
		sink->counted++;
		// Если снято событие начала перечня
		if(event == abc::event_t::ARRAY_BEGIN)
			// Выполняем пропуск крупного вложенного перечня целиком
			(void) reader.skip();
		// Если снято строковое значение
		else if(event == abc::event_t::STRING)
			// Выполняем запоминание снятого строкового значения
			sink->last = string(reader.value().data);
	}, & sink);
	// Выполняем подачу записи разбирателю целиком
	ASSERT_TRUE(reader.feed(record.data(), record.size()));
	/**
	 * Выполняем проверку того, что разбор дошёл до значения за пропущенным перечнем:
	 * ради него пропуск и заведён
	 */
	ASSERT_EQ(sink.last, "искомое");
	/**
	 * Выполняем проверку того, что значения пропущенного перечня событиями НЕ выданы:
	 * их шестьдесят четыре, и обойдись пропуск обходом - счёт событий выдал бы это
	 */
	ASSERT_LT(sink.counted, 20ul);
}
/**
 * @brief Проверка стойкости чтения к враждебному размаху вместимого
 *
 * @details Размах приходит ИЗВНЕ и доверия не заслуживает: объявленный слишком большим
 * он переполнил бы счёт мест записи, а слишком малым - увёл бы разбор назад, и
 * обработчик, пропускающий вместимое всякий раз, закружил бы разбор навсегда
 *
 */
TEST(CodecAbcWriter, SpannedHostile) {
	// Сборщик записи с объявлением размаха
	abc::writer_t writer;
	// Настройки сборки записи
	abc::writer_t::settings_t settings = writer.settings();
	// Выполняем установку порога объявления размаха
	settings.spanned = 4;
	// Выполняем установку настроек сборки записи
	writer.settings(settings);
	// Выполняем заведение отображения из двух полей
	ASSERT_TRUE(writer.mapBegin(2));
	// Выполняем укладку имени первого поля отображения
	ASSERT_TRUE(writer.text("груз"));
	// Выполняем заведение вложенного перечня
	ASSERT_TRUE(writer.arrayBegin(8));
	/**
	 * Выполняем укладку значений вложенного перечня
	 */
	for(uint64_t i = 0; i < 8; i++)
		// Выполняем укладку очередного значения перечня
		ASSERT_TRUE(writer.number(i));
	// Выполняем закрытие вложенного перечня
	ASSERT_TRUE(writer.arrayEnd());
	// Выполняем укладку имени второго поля отображения
	ASSERT_TRUE(writer.text("хвост"));
	// Выполняем укладку искомого значения
	ASSERT_TRUE(writer.text("искомое"));
	// Выполняем закрытие отображения
	ASSERT_TRUE(writer.mapEnd());
	// Октеты собранной записи
	const vector <uint8_t> origin = writer.record();
	// Место метки размаха в записи
	size_t place = origin.size();
	/**
	 * Выполняем разыскание метки размаха: крупный вид расширения в старших разрядах,
	 * разновидность размаха - в младших
	 */
	const uint8_t tag = static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::EXTEND) << 5) |
	 static_cast <uint8_t> (abc::extend_t::SPANNED));
	/**
	 * Выполняем перебор всех октетов записи
	 */
	for(size_t i = 0; i < origin.size(); i++){
		// Если очередной октет является меткой размаха
		if(origin.at(i) == tag){
			// Запоминаем место метки размаха
			place = i;
			// Прекращаем разыскание метки размаха
			break;
		}
	}
	// Выполняем проверку того, что метка размаха разыскана
	ASSERT_LT(place, origin.size()) << "метка размаха в записи не разыскана";
	/**
	 * @brief Функция подачи записи чтению с пропуском вместимых
	 *
	 * @param record подаваемая запись
	 * @param error  код отказа разбора
	 * @return       количество выданных событий разбора
	 *
	 */
	const auto submit = [](const vector <uint8_t> & record, abc::error_t & error) noexcept -> size_t {
		// Количество выданных событий разбора
		static size_t counted = 0;
		// Выполняем сброс количества выданных событий
		counted = 0;
		// Поточный разбиратель записи
		abc::reader_t reader;
		// Выполняем установку обработчика прямой выдачи событий разбора
		reader.handler([](void *, abc::reader_t & reader, const abc::event_t event) noexcept -> void {
			// Выполняем учёт выданного события разбора
			counted++;
			/**
			 * Если событий выдано заведомо больше, чем запись способна дать, разбор
			 * закружился: прекращаем работу, дабы проверка не висла до срока
			 */
			if(counted > 4096)
				// Выполняем прекращение работы
				::abort();
			// Если снято событие начала перечня
			if(event == abc::event_t::ARRAY_BEGIN)
				// Выполняем пропуск вложенного перечня целиком
				(void) reader.skip();
		}, nullptr);
		// Выполняем подачу записи разбирателю целиком
		(void) reader.feed(record.data(), record.size());
		// Выполняем установку кода отказа разбора
		error = reader.error();
		// Выводим количество выданных событий разбора
		return counted;
	};
	// Код отказа разбора записи
	abc::error_t error = abc::error_t::NONE;
	// Выполняем проверку того, что целая запись разбирается
	ASSERT_GT(submit(origin, error), 0ul);
	// Выполняем проверку того, что отказа на целой записи нет
	ASSERT_EQ(error, abc::error_t::NONE);
	/**
	 * Выполняем проверку записи с размахом, переполняющим счёт мест
	 */
	vector <uint8_t> huge = origin;
	/**
	 * Выполняем перебор всех октетов записи размаха
	 */
	for(size_t i = 0; i < abc::SPAN_LENGTH; i++)
		// Выполняем установку наибольшего значения октета размаха
		huge.at(place + 1 + i) = 0xFF;
	// Выполняем подачу записи с переполняющим размахом
	(void) submit(huge, error);
	/**
	 * Выполняем проверку кода отказа: размах, переполняющий счёт мест, обязан
	 * отвергаться разбором, а не обращаться сложением в место ПРЕЖДЕ нынешнего
	 */
	ASSERT_EQ(error, abc::error_t::INVALID_LENGTH);
	/**
	 * Выполняем проверку записи с нулевым размахом
	 */
	vector <uint8_t> zero = origin;
	/**
	 * Выполняем перебор всех октетов записи размаха
	 */
	for(size_t i = 0; i < abc::SPAN_LENGTH; i++)
		// Выполняем обнуление очередного октета размаха
		zero.at(place + 1 + i) = 0;
	/**
	 * Выполняем подачу записи с нулевым размахом.
	 *
	 * Пропуск по такому размаху увёл бы разбор назад, вместимое пошло бы разбираться
	 * наново, и обработчик закружил бы разбор навсегда. Пропуск обязан ОТКАЗАТЬ
	 */
	ASSERT_GT(submit(zero, error), 0ul);
	/**
	 * Выполняем проверку кода отказа: лживый размах отвергается разбором.
	 *
	 * Договор здесь ужесточён 22.08.2026. Прежде разбор нулевым размахом лишь не
	 * сбивался: пропуск отказывал, а запись проходила обычным ходом, и объявленному
	 * размаху верили на слово до тех пор, покуда разбор не натыкался на середину
	 * значения. Ныне размах поверяется у закрывающегося вместимого - настоящий конец
	 * его известен, - и лживый отвергается СРАЗУ, в том числе у того, кто пропуском
	 * не пользуется вовсе
	 */
	ASSERT_EQ(error, abc::error_t::INVALID_LENGTH);
	/**
	 * Выполняем проверку записи с размахом, объявленным на октет короче настоящего
	 *
	 * @note Случай этот прежде не ловился ничем: пропуск по такому размаху уводил в
	 *       середину значения, а разбор без пропуска расхождения не замечал вовсе
	 *
	 */
	vector <uint8_t> shortened = origin;
	// Выполняем проверку того, что размах есть чему укорачивать
	ASSERT_GT(shortened.at(place + 1), 0);
	// Выполняем уменьшение младшего октета размаха
	shortened.at(place + 1) = static_cast <uint8_t> (shortened.at(place + 1) - 1);
	// Поточный разбиратель записи с укороченным размахом
	abc::reader_t plain;
	// Выполняем подачу записи с укороченным размахом БЕЗ всякого пропуска
	(void) plain.feed(shortened.data(), shortened.size());
	/**
	 * Выполняем перебор всех событий разбора
	 */
	while(plain.next())
		// Выполняем продвижение разбора записи
		;
	/**
	 * Выполняем проверку кода отказа: у того, кто пропуском не пользуется, лживый
	 * размах вскрывается поверкою у закрывающегося вместимого, и код отказа тут
	 * определён однозначно
	 */
	ASSERT_EQ(plain.error(), abc::error_t::INVALID_LENGTH);
	// Выполняем подачу записи с укороченным размахом с пропуском вместимых
	(void) submit(shortened, error);
	/**
	 * Выполняем проверку того, что укороченный размах отвергается и при пропуске.
	 *
	 * Код отказа здесь НЕ закрепляется: пропуск уводит разбор по объявленному месту,
	 * а место это лживое, и что разбор встретит на нём - середину значения, метку не
	 * ту либо хвост за концом записи, - зависит от самой записи. Закреплено то, что
	 * разбор отвечает отказом, а не выдаёт запись за целую
	 */
	ASSERT_NE(error, abc::error_t::NONE);
}

/**
 * @brief Проверка принадлежности объявленного размаха ближайшему вместимому
 *
 * @details Метка размаха стоит впереди вместимого, и своя сборка иначе её не кладёт.
 *          Запись, однако, приходит извне: метка, поставленная перед НЕвместимым,
 *          оставляла размах висеть до следующего вместимого, и то пропускалось по
 *          чужому размаху - содержимое его пропадало, а запись отвергалась
 *
 */
TEST(CodecAbcWriter, SpannedBeforeSingle) {
	// Сборщик вложенного перечня записи
	abc::writer_t writer;
	// Выполняем заведение вложенного перечня из двух чисел
	ASSERT_TRUE(writer.arrayBegin(2));
	// Выполняем укладку первого числа вложенного перечня
	ASSERT_TRUE(writer.number(static_cast <uint64_t> (7)));
	// Выполняем укладку второго числа вложенного перечня
	ASSERT_TRUE(writer.number(static_cast <uint64_t> (8)));
	// Выполняем закрытие вложенного перечня
	ASSERT_TRUE(writer.arrayEnd());
	// Октеты вложенного перечня записи
	const vector <uint8_t> tail = writer.record();
	/**
	 * Выполняем перебор размахов, накрывающих разные места записи
	 */
	for(uint64_t width = 4; width <= 12; width += 2){
		// Октеты собираемой вручную записи
		vector <uint8_t> record;
		// Выполняем укладку метки корневого перечня из двух значений
		record.push_back(static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::ARRAY) << 5) | 2));
		// Выполняем укладку метки объявленного размаха
		record.push_back(static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::EXTEND) << 5) |
		 static_cast <uint8_t> (abc::extend_t::SPANNED)));
		/**
		 * Выполняем укладку самого размаха
		 */
		for(size_t i = 0; i < abc::SPAN_LENGTH; i++)
			// Выполняем укладку очередного октета размаха
			record.push_back(static_cast <uint8_t> ((width >> (i * 8)) & 0xFF));
		// Выполняем укладку метки строки длиною три октета
		record.push_back(static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::STRING) << 5) | 3));
		// Выполняем укладку октетов строки
		record.push_back('a');
		record.push_back('b');
		record.push_back('c');
		// Выполняем укладку вложенного перечня записи
		record.insert(record.end(), tail.begin(), tail.end());
		/**
		 * @brief Опора прямой выдачи событий разбора
		 *
		 */
		struct Sink {
			// Количество снятых событий разбора
			size_t counted = 0;
			// Количество состоявшихся пропусков
			size_t skipped = 0;
			// Количество снятых чисел записи
			size_t numbers = 0;
		} sink;
		// Поточный разбиратель записи
		abc::reader_t reader;
		// Выполняем установку обработчика прямой выдачи событий разбора
		reader.handler([](void * context, abc::reader_t & reader, const abc::event_t event) noexcept -> void {
			// Выполняем получение опоры прямой выдачи событий
			Sink * sink = reinterpret_cast <Sink *> (context);
			// Выполняем учёт снятого события разбора
			sink->counted++;
			// Если снято число записи
			if(event == abc::event_t::NUMBER)
				// Выполняем учёт снятого числа записи
				sink->numbers++;
			/**
			 * Выполняем пропуск на ВСЯКОМ событии: потребитель вправе звать пропуск где
			 * угодно, и там, где пропускать нечего, пропуск обязан отвечать отказом
			 */
			if(reader.skip())
				// Выполняем учёт состоявшегося пропуска
				sink->skipped++;
			// Если событий снято непомерно много
			if(sink->counted > 4096)
				// Прекращаем работу: разбор закружил
				::abort();
		}, & sink);
		// Выполняем подачу собранной записи разбирателю
		ASSERT_TRUE(reader.feed(record.data(), record.size(), true));
		/**
		 * Выполняем продвижение разбора записи
		 */
		while(reader.next())
			// Выполняем продвижение разбора записи
			;
		// Выполняем проверку отсутствия отказа разбора
		ASSERT_EQ(reader.error(), abc::error_t::NONE);
		// Выполняем проверку отсутствия состоявшихся пропусков
		ASSERT_EQ(sink.skipped, static_cast <size_t> (0));
		// Выполняем проверку сохранности содержимого вложенного перечня
		ASSERT_EQ(sink.numbers, static_cast <size_t> (2));
	}
}

/**
 * @brief Проверка поверки размаха у вместимого неопределённой длины
 *
 * @details Вместимое неопределённой длины закрывается меткою конца, а не исчерпанием
 *          значений, и сматывание его не касается: дорога закрытия здесь ВТОРАЯ. Своя
 *          сборка размаха неопределённому вместимому не объявляет вовсе, но запись
 *          приходит извне, и объявление надлежит поверить на обеих дорогах - иначе
 *          поверенным окажется один вид записи из двух
 *
 */
TEST(CodecAbcWriter, SpannedIndefinite) {
	/**
	 * @brief Функция сборки записи с объявленным размахом и неопределённой длиной
	 *
	 * @param width объявляемый размах вместимого
	 * @return      октеты собранной записи
	 *
	 */
	const auto compose = [](const uint64_t width) noexcept -> vector <uint8_t> {
		// Октеты собираемой записи
		vector <uint8_t> result;
		// Выполняем укладку метки объявленного размаха
		result.push_back(static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::EXTEND) << 5) |
		 static_cast <uint8_t> (abc::extend_t::SPANNED)));
		/**
		 * Выполняем укладку самого размаха
		 */
		for(size_t i = 0; i < abc::SPAN_LENGTH; i++)
			// Выполняем укладку очередного октета размаха
			result.push_back(static_cast <uint8_t> ((width >> (i * 8)) & 0xFF));
		// Выполняем укладку метки перечня неопределённой длины
		result.push_back(static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::ARRAY) << 5) | 0x1F));
		// Выполняем укладку первого значения перечня
		result.push_back(static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::UNSIGNED) << 5) | 1));
		// Выполняем укладку второго значения перечня
		result.push_back(static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::UNSIGNED) << 5) | 2));
		// Выполняем укладку метки конца перечня
		result.push_back(static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::SINGLE) << 5) | 0x1F));
		// Выводим октеты собранной записи
		return result;
	};
	/**
	 * @brief Функция подачи записи чтению
	 *
	 * @param record подаваемая запись
	 * @return       код отказа разбора
	 *
	 */
	const auto submit = [](const vector <uint8_t> & record) noexcept -> abc::error_t {
		// Поточный разбиратель записи
		abc::reader_t reader;
		// Выполняем подачу записи разбирателю целиком
		(void) reader.feed(record.data(), record.size(), true);
		/**
		 * Выполняем перебор всех событий разбора
		 */
		while(reader.next())
			// Выполняем продвижение разбора записи
			;
		// Выводим код отказа разбора
		return reader.error();
	};
	/**
	 * Выполняем проверку записи с верным размахом: метка конца принадлежит вместимому
	 * так же, как и его значения, и место за вместимым лежит ЗА нею
	 */
	ASSERT_EQ(submit(compose(4)), abc::error_t::NONE);
	// Выполняем проверку записи с размахом, объявленным короче настоящего
	ASSERT_EQ(submit(compose(3)), abc::error_t::INVALID_LENGTH);
	// Выполняем проверку записи с размахом, объявленным длиннее настоящего
	ASSERT_EQ(submit(compose(5)), abc::error_t::INVALID_LENGTH);
	// Выполняем проверку записи с нулевым размахом
	ASSERT_EQ(submit(compose(0)), abc::error_t::INVALID_LENGTH);
}
/**
 * @brief Проверка того, что порог укладки ссылкой записи не меняет
 *
 * @details Содержимое, чей размер порог превысил, ложится ВРЕЗКОЙ, а не копией в буфер.
 *          Собранная запись обязана от того не измениться ни единым октетом: по ней
 *          считается подпись контейнера, и запись, зависящая от порога, обратила бы
 *          подпись в лотерею. Ширина размаха при том обязана считать и уложенное
 *          ссылкой - без этого объявленный размах уводил бы пропуск не туда
 *
 * @note Поверяются разом три выдачи: цельный буфер, куски вразброс и объявленная длина
 *
 */
TEST(CodecAbcWriter, ReferenceKeepsRecord){
	/**
	 * @brief Функция сборки записи при заданном пороге укладки ссылкой
	 *
	 * @param reference порог укладки содержимого ссылкой в октетах
	 * @param width     ширина крупного содержимого записи
	 * @param spanned   признак объявления размаха вместимых
	 * @param pieces    буфер, куда следует сложить куски собранной записи подряд
	 * @param length    объявленная длина собранной записи
	 * @return          собранная запись цельным буфером
	 *
	 */
	const auto build = [](const size_t reference, const size_t width, const bool spanned,
	 vector <uint8_t> & pieces, size_t & length) noexcept -> vector <uint8_t> {
		// Сборка бинарной записи
		abc::writer_t writer;
		// Получаем настройки сборки записи
		abc::writer_t::settings_t settings = writer.settings();
		// Выполняем установку порога укладки содержимого ссылкой
		settings.reference = reference;
		// Выполняем установку порога объявления размаха вместимых
		settings.spanned = (spanned ? static_cast <uint64_t> (1) : static_cast <uint64_t> (0));
		// Выполняем установку настроек сборки записи
		writer.settings(settings);
		// Крупное содержимое, какое порог укладки ссылкой и превышает
		const string big(width, 'B');
		// Двоичное содержимое той же ширины
		const vector <uint8_t> blob(width, 0xAB);
		// Признак успешности укладки значений записи
		bool held = writer.mapBegin(static_cast <uint64_t> (3));
		// Выполняем укладку первой пары отображения
		held = held && writer.text("aa") && writer.text(big);
		// Выполняем укладку второй пары отображения
		held = held && writer.text("bb") && writer.blob(blob.data(), blob.size());
		// Выполняем укладку третьей пары отображения вместимым
		held = held && writer.text("cc") && writer.arrayBegin(static_cast <uint64_t> (3));
		// Выполняем укладку значений вместимого
		held = held && writer.text(big) && writer.number(static_cast <uint64_t> (42)) && writer.text("хвост");
		// Выполняем закрытие вместимого и отображения
		held = held && writer.arrayEnd() && writer.mapEnd();
		// Если уложить запись не удалось
		if(!held) return {};
		// Выполняем получение объявленной длины собранной записи
		length = writer.length();
		// Выполняем очистку буфера кусков собранной записи
		pieces.clear();
		/**
		 * Выполняем перебор всех кусков собранной записи
		 */
		for(const auto & piece : writer.pieces()){
			// Выполняем получение указателя на октеты очередного куска
			const uint8_t * octets = reinterpret_cast <const uint8_t *> (piece.buffer);
			// Выполняем складывание октетов очередного куска подряд
			pieces.insert(pieces.end(), octets, octets + piece.size);
		}
		// Выводим собранную запись цельным буфером
		return vector <uint8_t> (writer.record().begin(), writer.record().end());
	};
	/**
	 * Выполняем перебор ширины крупного содержимого записи
	 */
	for(const size_t width : {static_cast <size_t> (8), static_cast <size_t> (64),
	 static_cast <size_t> (512), static_cast <size_t> (4096)}){
		/**
		 * Выполняем перебор объявления размаха вместимых
		 */
		for(const bool spanned : {false, true}){
			// Буфер кусков эталонной записи
			vector <uint8_t> pieces;
			// Объявленная длина эталонной записи
			size_t length = 0;
			// Выполняем сборку эталонной записи: порог снят, всё копируется
			const vector <uint8_t> truth = build(0, width, spanned, pieces, length);
			// Выполняем проверку того, что эталонная запись собрана
			ASSERT_FALSE(truth.empty()) << "ширина: " << width;
			// Выполняем проверку того, что куски эталонной записи сошлись с нею
			ASSERT_EQ(pieces, truth) << "ширина: " << width;
			// Выполняем проверку того, что объявленная длина сошлась с записью
			ASSERT_EQ(length, truth.size()) << "ширина: " << width;
			/**
			 * Выполняем перебор порогов укладки содержимого ссылкой
			 */
			for(const size_t reference : {static_cast <size_t> (1), static_cast <size_t> (8),
			 static_cast <size_t> (64), static_cast <size_t> (512), static_cast <size_t> (4096)}){
				// Буфер кусков собранной записи
				vector <uint8_t> parts;
				// Объявленная длина собранной записи
				size_t declared = 0;
				// Выполняем сборку записи при очередном пороге укладки ссылкой
				const vector <uint8_t> record = build(reference, width, spanned, parts, declared);
				// Выполняем проверку того, что запись сошлась с эталонной октет в октет
				ASSERT_EQ(record, truth) << "ширина: " << width << ", порог: " << reference;
				// Выполняем проверку того, что куски сошлись с цельным буфером
				ASSERT_EQ(parts, record) << "ширина: " << width << ", порог: " << reference;
				// Выполняем проверку того, что объявленная длина считает и уложенное ссылкой
				ASSERT_EQ(declared, truth.size()) << "ширина: " << width << ", порог: " << reference;
			}
		}
	}
}
/**
 * @brief Проверка умолчаний настроек сборки записи
 *
 * @details Умолчания эти обещаны заголовком поимённо: строгий вид записи по умолчанию
 *          снят, укладка содержимого ссылкой по умолчанию снята, а отказ на повтор имени
 *          поля отображения взят умолчанием наравне с разбором
 *
 * @note Проверка заведена находкой 31.08.2026 вместе с сестрой своей у разбора
 *       (`CodecAbcReader.SettingsDefaults`): подмена умолчаний разбора была поставлена
 *       щупом, и набор ответил зеленью. Умолчания сборки не стерёг никто вовсе
 *
 * @note Умолчание `reference = 0` есть осанка ВЛАДЕНИЯ: содержимое, уложенное ссылкой,
 *       обязано пережить выдачу записи, и обязанность эта, как объявлено заголовком,
 *       ложится на потребителя. Впрягать её всем без спроса нельзя, и молчаливая
 *       подмена умолчания впрягла бы
 *
 */
TEST(CodecAbcWriter, SettingsDefaults){
	// Настройки сборки записи, взятые умолчанием
	const abc::writer_t::settings_t settings;
	// Строгий вид записи умолчанием снят
	ASSERT_FALSE(settings.canonical);
	// Поверка укладываемого умолчанием ведётся
	ASSERT_TRUE(settings.validate);
	// Повтор имени поля отображения умолчанием отвергается
	ASSERT_TRUE(settings.duplicates);
	// Предел глубины вложения умолчанием снят
	ASSERT_EQ(settings.maxDepth, 0u);
	// Порог укладки содержимого ссылкой умолчанием снят
	ASSERT_EQ(settings.reference, 0ul);
	// Порог укладки значения отрезками умолчанием снят
	ASSERT_EQ(settings.spanned, 0ull);
}
/**
 * @brief Проверка объявления размаха у вместимого, стоящего первым в записи
 *
 * @details Смещение отведённого места записи размаха хранится числом, а ноль служит
 *          признаком того, что размах не объявлен. Годится ноль признаком по доводу:
 *          перед размахом лежит хотя бы метка расширения, и нулевым смещение его быть не
 *          может НИКОГДА. Довод этот поверяется лишь там, где метка расширения стоит на
 *          смещении НОЛЬ, - сиречь у вместимого, открывающего запись
 *
 * @note Проверки размаха, стоящие выше, открывают запись отображением, и метка
 *       расширения ложится у них на смещение не первое. Довод про ноль они не поверяют
 *       вовсе: смещение у них и без того велико
 *
 * @note Опора вне сборки: размах сличается ЧИСЛОМ, снятым с записи по объявленной
 *       раскладке, и разбором записи в дерево. Признак успеха сборки сошёлся бы и у
 *       записи, где размах объявлен нулём
 *
 */
TEST(CodecAbcWriter, SpannedAtRecordStart) {
	// Сборщик бинарной записи
	abc::writer_t writer;
	// Получаем настройки сборки записи
	abc::writer_t::settings_t settings = writer.settings();
	// Выполняем установку порога объявления размаха, вмещающего всякое вместимое
	settings.spanned = 1;
	// Выполняем установку настроек сборки записи
	writer.settings(settings);
	// Выполняем открытие массива из трёх значений ПЕРВЫМ в записи
	ASSERT_TRUE(writer.arrayBegin(3)) << "код отказа: " << abc::message(writer.error());
	/**
	 * Выполняем укладку значений массива
	 */
	for(uint64_t i = 0; i < 3; i++)
		// Выполняем укладку очередного значения массива
		ASSERT_TRUE(writer.number(i)) << "код отказа: " << abc::message(writer.error());
	// Выполняем закрытие массива
	ASSERT_TRUE(writer.arrayEnd()) << "код отказа: " << abc::message(writer.error());
	// Собранная запись
	const vector <uint8_t> & record = writer.record();
	// Запись обязана быть собрана целиком
	ASSERT_TRUE(writer.complete()) << "код отказа: " << abc::message(writer.error());
	// Метка расширения размаха обязана стоять ПЕРВЫМ октетом записи
	ASSERT_EQ(record.at(0), 0xE3);
	// Записи обязано достать на метку, размах и само вместимое
	ASSERT_GT(record.size(), 9ul);
	// Объявленный размах вместимого
	uint64_t spanned = 0;
	/**
	 * Выполняем снятие объявленного размаха: восемь октетов за меткою, от младшего
	 * октета к старшему
	 */
	for(size_t i = 0; i < 8; i++)
		// Выполняем внесение очередного октета объявленного размаха
		spanned |= (static_cast <uint64_t> (record.at(1 + i)) << (i * 8));
	/**
	 * Объявленный размах обязан отвечать длине вместимого: ноль означал бы, что
	 * смещение места размаха сочтено признаком отсутствия и размах не вписан вовсе
	 */
	ASSERT_EQ(spanned, record.size() - 9ul);
	// Дерево разбираемого документа
	abc::document_t document;
	// Собранная запись обязана разбираться
	ASSERT_TRUE(document.parse(record.data(), record.size()))
		<< "код отказа: " << abc::message(document.error());
	// Разобранный массив обязан нести три значения
	ASSERT_EQ(document.root().size(), 3u);
}
/**
 * @brief Проверка того, что строгий вид отвергает повтор имени и при снятой поверке
 *
 * @details Настройки сборки несут ДВА правила об одном и том же: отказ на повторяющееся
 *          имя поля и строгий вид, обязывающий вести имена по возрастанию. Правила эти
 *          независимы, и потребитель вправе снять первое, оставив второе. Повтор при том
 *          обязан отвергаться ПОРЯДКОМ - повторное имя возрастающим не бывает
 *
 * @note Настройки приходят от потребителя, сиречь со стороны такой же ЧУЖОЙ, как провод:
 *       сочетание их кодек не собирает, а принимает. Сочетание «строгий вид без поверки
 *       повторов» противоречиво лишь с виду, и поверено оно замером, а не доводом
 *
 * @note Коды отказа сличаются, а не признак: правила разные, и отказ обязан называть
 *       ВИНОВНОЕ - `DUPLICATE_KEY` при поверке повторов, `UNORDERED_KEY` при строгом виде
 *       без неё. Сличение признака не отличило бы одно правило от другого
 *
 */
TEST(CodecAbcWriter, CanonicalRefusesDuplicateByOrder) {
	/**
	 * @brief Функция укладки отображения с повторяющимся именем поля
	 *
	 * @param canonical  признак строгого вида записи
	 * @param duplicates признак отказа на повторяющееся имя поля
	 * @param error      код отказа сборки записи
	 * @return           признак успешности сборки
	 *
	 */
	auto assemble = [](const bool canonical, const bool duplicates, abc::error_t & error) noexcept -> bool {
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Получаем настройки сборки записи
		abc::writer_t::settings_t settings = writer.settings();
		// Выполняем установку признака строгого вида записи
		settings.canonical = canonical;
		// Выполняем установку признака отказа на повторяющееся имя поля
		settings.duplicates = duplicates;
		// Выполняем установку настроек сборки записи
		writer.settings(settings);
		// Признак успешности укладки отображения
		bool result = writer.mapBegin(2);
		// Выполняем укладку первого поля отображения
		result = (result && writer.text("а") && writer.number(static_cast <uint64_t> (1)));
		// Выполняем укладку второго поля отображения с тем же именем
		result = (result && writer.text("а") && writer.number(static_cast <uint64_t> (2)));
		// Выполняем закрытие отображения
		result = (result && writer.mapEnd());
		// Выполняем снятие кода отказа сборки записи
		error = writer.error();
		// Выводим признак успешности укладки отображения
		return result;
	};
	// Код отказа сборки записи
	abc::error_t error = abc::error_t::NONE;
	// При поверке повторов вне строгого вида отказ обязан быть о повторе имени
	EXPECT_FALSE(assemble(false, true, error));
	// Отказ обязан называть виновным повторяющееся имя поля
	EXPECT_EQ(error, abc::error_t::DUPLICATE_KEY);
	// Вне строгого вида и без поверки повторов запись обязана собираться
	EXPECT_TRUE(assemble(false, false, error)) << "код отказа: " << abc::message(error);
	// При строгом виде и поверке повторов отказ обязан быть о повторе имени
	EXPECT_FALSE(assemble(true, true, error));
	// Отказ обязан называть виновным повторяющееся имя поля
	EXPECT_EQ(error, abc::error_t::DUPLICATE_KEY);
	/**
	 * При строгом виде БЕЗ поверки повторов отказ обязан прийти от ПОРЯДКА: повторное
	 * имя возрастающим не бывает, и правило порядка ловит его само
	 */
	EXPECT_FALSE(assemble(true, false, error));
	// Отказ обязан называть виновным порядок имён, а не повтор
	EXPECT_EQ(error, abc::error_t::UNORDERED_KEY);
}
/**
 * @brief Проверка того, что вид числа записан, а не выведен из величины
 *
 * @details Решение это объявлено намеренным у самого перечня видов: вид числа несётся
 *          ЗАПИСЬЮ, а не выводится из величины. Край его - число ЦЕЛОЕ ПО ВЕЛИЧИНЕ,
 *          уложенное видом дробным: соблазн уложить `1.0` целым велик, запись выходит
 *          короче на семь октетов, и разбор вернул бы ту же величину. Вернул бы он её
 *          иным ВИДОМ, а вид есть часть записанного
 *
 * @note Проверки видов, стоящие в наборе, укладывают числа НЕЦЕЛЫЕ (`-2.25`), и решения
 *       этого не поверяют вовсе: у нецелого дробный вид вынужден, а не выбран
 *
 * @note Сличается и метка, и разобранный вид узла: метка стережёт укладку, вид узла -
 *       обратный путь. Одной метки мало - разбор волен свести дробное к целому сам
 *
 */
TEST(CodecAbcWriter, NumberKindIsRecordedNotDeduced) {
	/**
	 * @brief Структура поверяемого случая вида числа
	 *
	 */
	struct probe_t {
		// Ожидаемая метка записи числа
		uint8_t tag;
		// Ожидаемая длина записи в октетах
		size_t length;
		// Ожидаемый вид разобранного узла
		abc::type_t type;
		// Имя поверяемого случая
		const char * name;
	};
	// Сборщик записи целого числа
	abc::writer_t whole;
	// Выполняем укладку целого числа
	ASSERT_TRUE(whole.number(static_cast <uint64_t> (1)));
	// Сборщик записи дробного числа одинарной точности
	abc::writer_t single;
	// Выполняем укладку дробного числа одинарной точности, целого по величине
	ASSERT_TRUE(single.number(static_cast <float> (1.0f)));
	// Сборщик записи дробного числа двойной точности
	abc::writer_t twofold;
	// Выполняем укладку дробного числа двойной точности, целого по величине
	ASSERT_TRUE(twofold.number(static_cast <double> (1.0)));
	// Перечень поверяемых случаев вида числа
	const vector <pair <const vector <uint8_t> *, probe_t>> probes = {
		{&whole.record(), {0x01, 1, abc::type_t::UINT8, "1: целое остаётся целым"}},
		{&single.record(), {static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::SINGLE) << 5) |
		 static_cast <uint8_t> (abc::single_t::FLOAT)), 5, abc::type_t::FLOAT,
		 "2: дробное одинарной точности остаётся дробным"}},
		{&twofold.record(), {static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::SINGLE) << 5) |
		 static_cast <uint8_t> (abc::single_t::DOUBLE)), 9, abc::type_t::DOUBLE,
		 "3: дробное двойной точности остаётся дробным"}}
	};
	/**
	 * Выполняем перебор поверяемых случаев вида числа
	 */
	for(auto & probe : probes){
		// Собранная запись числа
		const vector <uint8_t> & record = (* probe.first);
		// Длина записи обязана отвечать виду числа
		EXPECT_EQ(record.size(), probe.second.length) << probe.second.name;
		// Запись обязана быть не пуста
		ASSERT_FALSE(record.empty()) << probe.second.name;
		// Метка записи обязана отвечать виду числа
		EXPECT_EQ(record.at(0), probe.second.tag) << probe.second.name;
		// Дерево разбираемого документа
		abc::document_t document;
		// Запись обязана разбираться
		ASSERT_TRUE(document.parse(record.data(), record.size())) << probe.second.name;
		// Вид разобранного узла обязан отвечать уложенному, а не выводиться из величины
		EXPECT_EQ(document.root().type(), probe.second.type) << probe.second.name;
	}
}
/**
 * @brief Проверка отсева повтора имени поля при большом их числе
 *
 * @details Поверка повторов у сборки шла ОБХОДОМ всех прежних имён с полным сличением
 * октетов на всякой паре и росла квадратом их количества, тогда как у разбора та же
 * поверка давно ведётся свёрткой и указателем имён. Замер 03.09.2026 на отображении в
 * 16 000 имён: сборка 590 мс против 5.3 мс при снятой поверке, и она была вчетверо с
 * лишним медленнее РАЗБОРА той же записи. После заведения свёртки с указателем - 6.9 мс
 *
 * @note Поверка сличает не скорость, а ПРАВИЛЬНОСТЬ на всех трёх дорогах устройства:
 * ниже порога заведения указателя (обход), сразу за порогом (указатель заведён) и за
 * перестроением его (указатель расширен вдвое). Скорость мерить проверкой нельзя -
 * она зависит от машины, - а вот дороги обязаны отвечать одинаково
 *
 * @note Повтор ставится ПЕРВЫМ именем, а не последним: последнее лежит в указателе
 * ближе всего, и повтор его отсеялся бы даже при негодном указателе
 *
 */
TEST(CodecAbcWriter, DuplicateKeyIsCaughtAtEveryScale){
	/**
	 * Выполняем перебор числа имён по всем трём дорогам устройства поверки
	 */
	for(const size_t count : {static_cast <size_t> (8), static_cast <size_t> (40),
	 static_cast <size_t> (200)}){
		// Сборка бинарной записи
		abc::writer_t writer;
		// Выполняем укладку начала отображения неопределённой длины
		ASSERT_TRUE(writer.mapBegin()) << "число имён: " << count;
		/**
		 * Выполняем укладку всех пар отображения
		 */
		for(size_t i = 0; i < count; i++){
			// Выполняем укладку имени очередной пары
			ASSERT_TRUE(writer.text("поле-" + to_string(i))) << "число имён: " << count;
			// Выполняем укладку значения очередной пары
			ASSERT_TRUE(writer.number(static_cast <uint64_t> (i))) << "число имён: " << count;
		}
		// Повтор ПЕРВОГО имени обязан быть отвергнут
		ASSERT_FALSE(writer.text(string{"поле-0"})) << "число имён: " << count;
		// Поводом отказа обязан стоять повтор имени поля
		ASSERT_EQ(writer.error(), abc::error_t::DUPLICATE_KEY) << "число имён: " << count;
	}
	/**
	 * Имя, не бывшее прежде, обязано быть принято при том же числе имён
	 */
	{
		// Сборка бинарной записи
		abc::writer_t writer;
		// Выполняем укладку начала отображения неопределённой длины
		ASSERT_TRUE(writer.mapBegin());
		/**
		 * Выполняем укладку двухсот пар отображения
		 */
		for(size_t i = 0; i < 200; i++){
			// Выполняем укладку имени очередной пары
			ASSERT_TRUE(writer.text("поле-" + to_string(i)));
			// Выполняем укладку значения очередной пары
			ASSERT_TRUE(writer.number(static_cast <uint64_t> (i)));
		}
		// Имя, прежде не бывшее, обязано быть принято
		ASSERT_TRUE(writer.text(string{"поле-иное"}));
		// Выполняем укладку значения принятой пары
		ASSERT_TRUE(writer.number(static_cast <uint64_t> (1)));
		// Выполняем укладку конца отображения
		ASSERT_TRUE(writer.mapEnd());
		// Собранная запись обязана разбираться обратно
		abc::document_t document;
		// Разбор собранной записи обязан быть успешен
		ASSERT_TRUE(document.parse(writer.record().data(), writer.record().size()))
			<< "код отказа: " << abc::message(document.error());
		// Пар у разобранного отображения обязано выйти двести одна
		ASSERT_EQ(document.root().size(), static_cast <size_t> (201));
	}
	/**
	 * Указатель имён обязан быть свой у ВСЯКОГО вместимого: имя, бывшее у внешнего,
	 * во вложенном повтором не является
	 */
	{
		// Сборка бинарной записи
		abc::writer_t writer;
		// Выполняем укладку начала внешнего отображения
		ASSERT_TRUE(writer.mapBegin());
		/**
		 * Выполняем укладку сорока пар внешнего отображения
		 */
		for(size_t i = 0; i < 40; i++){
			// Выполняем укладку имени очередной пары
			ASSERT_TRUE(writer.text("поле-" + to_string(i)));
			// Выполняем укладку значения очередной пары
			ASSERT_TRUE(writer.number(static_cast <uint64_t> (i)));
		}
		// Выполняем укладку имени пары, несущей вложенное отображение
		ASSERT_TRUE(writer.text(string{"вложенное"}));
		// Выполняем укладку начала вложенного отображения
		ASSERT_TRUE(writer.mapBegin());
		// Имя, бывшее у внешнего отображения, во вложенном повтором не является
		ASSERT_TRUE(writer.text(string{"поле-0"}));
		// Выполняем укладку значения пары вложенного отображения
		ASSERT_TRUE(writer.number(static_cast <uint64_t> (1)));
		// Повтор же в самом вложенном обязан быть отвергнут
		ASSERT_FALSE(writer.text(string{"поле-0"}));
		// Поводом отказа обязан стоять повтор имени поля
		ASSERT_EQ(writer.error(), abc::error_t::DUPLICATE_KEY);
	}
}
/**
 * @brief Писатель не производит записи, какой читатель не примет
 *
 * @details Потолок вложенности стоит у обоих - у сборки и у разбора, - и стоять он
 * обязан НА ОДНОМ И ТОМ ЖЕ месте. Разойдись они на единицу в одну сторону - и писатель
 * стал бы выдавать запись, разбору не подлежащую, то есть кодек принимал бы от
 * потребителя то, чего сам прочесть не может; разойдись в другую - и запись, читателем
 * принимаемая, оказалась бы кодеку недоступна к сборке
 *
 * @warning Сличается КРАЙ, а не середина, и в том вся сила проверки. Глубина в сотню
 *          уровней прошла бы у обоих и при потолках, разъехавшихся на единицу: расхождение
 *          видно ровно на последнем допустимом уровне и на первом недопустимом. Оттого
 *          здесь и берутся четыре глубины подряд вокруг потолка, а не одна произвольная
 *
 * @note Проверка эта стережёт СОГЛАСИЕ двух постоянных, а не работу каждой порознь.
 *       Подними кто-нибудь потолок у одной половины, не тронув другой, - все проверки
 *       глубины у обеих останутся зелены, ибо всякая судит свою половину сама по себе
 *
 */
TEST(CodecAbcWriter, TheDepthCeilingAgreesWithTheReader){
	/**
	 * Работа сборки значения затребованной глубины вложенности
	 *
	 * @note Глубина здесь считается ВМЕСТИМЫМИ, а не уровнями вообще: лист цепи есть
	 *       число и вместимым не является. Счёт этот и есть то, чем меряется потолок
	 *
	 */
	const auto nested = [](const size_t depth) noexcept -> abc::value_t {
		// Собираемое значение, листом цепи вложенности являющееся
		abc::value_t result(static_cast <int64_t> (1));
		/**
		 * Выполняем оборачивание значения до затребованной глубины
		 */
		for(size_t i = 0; i < depth; i++){
			// Объект оборачивающего перечня
			abc::value_t wrapper;
			/**
			 * Если обернуть собранное значение не вышло
			 */
			if(!wrapper.push(result))
				// Выводим непригодное значение признаком неудачи
				return abc::value_t(abc::kind_t::NONE);
			// Выполняем замену собираемого значения обёрнутым
			result = wrapper;
		}
		// Выводим собранное значение
		return result;
	};
	/**
	 * Выполняем перебор глубин вокруг потолка вложенности
	 */
	for(const size_t depth : {static_cast <size_t> (1023), static_cast <size_t> (1024),
	 static_cast <size_t> (1025), static_cast <size_t> (1026)}){
		// Собираемое значение затребованной глубины
		const abc::value_t value = nested(depth);
		// Выполняем проверку того, что значение собрано владеющим деревом
		ASSERT_TRUE(value.valid()) << depth;
		// Собираемая двоичная запись
		vector <uint8_t> record;
		// Код отказа сборки записи
		abc::error_t error = abc::error_t::NONE;
		// Признак успешности сборки двоичной записи
		const bool written = value.dump(record, error);
		/**
		 * Если глубина лежит В ПРЕДЕЛАХ потолка
		 */
		if(depth <= static_cast <size_t> (abc::MAX_DEPTH)){
			// Выполняем проверку успешности сборки записи
			ASSERT_TRUE(written) << depth << ": " << abc::message(error);
			// Выполняем проверку непустоты собранной записи
			ASSERT_FALSE(record.empty()) << depth;
			// Объект документа
			abc::document_t document;
			/**
			 * Выполняем проверку того, что собранное ЧИТАЕТСЯ обратно
			 *
			 * @note Предел разбора снят нулём намеренно: сличается потолок МОДУЛЯ, а не
			 *       настройка, и настройка, поставленная тесной, скрыла бы расхождение
			 *
			 */
			abc::document_t::settings_t settings;
			// Выполняем снятие предела глубины у разбора
			settings.reader.maxDepth = 0;
			// Выполняем установку настроек документа
			document.settings(settings);
			// Выполняем проверку успешности разбора собранной записи
			ASSERT_TRUE(document.parse(record.data(), record.size()))
				<< depth << ": " << abc::message(document.error());
			// Выполняем проверку пригодности корня разобранного дерева
			ASSERT_TRUE(document.root().valid()) << depth;
		/**
		 * Иначе глубина потолок перерастает
		 */
		} else {
			// Выполняем проверку отказа сборки записи чрезмерной глубины
			ASSERT_FALSE(written) << depth;
			// Выполняем проверку названной причины отказа сборки
			ASSERT_EQ(error, abc::error_t::DEPTH_EXCEEDED) << abc::message(error);
			// Выполняем проверку пустоты записи, сборка какой отвергнута
			ASSERT_TRUE(record.empty()) << depth;
		}
	}
	/**
	 * Половина вторая: потолок сличается ЧИСЛОМ, а не именем своим
	 *
	 * @warning Половина эта дописана 04.09.2026 по следам грубой подмены: потолок,
	 * сдвинутый с 1024 до ЧЕТЫРЁХ, не покрасил ни единой проверки стенда - включая
	 * половину первую, заведённую как раз ради него. Довод её был верен, а устройство
	 * слепо: ветвление её спрашивает `depth <= MAX_DEPTH`, то есть сличает потолок С
	 * НИМ ЖЕ САМИМ. Сдвинься он куда угодно - обе стороны уедут согласно, писатель с
	 * читателем сойдутся, и проверка останется зелена, тогда как всякий документ глубже
	 * четырёх перестанет читаться
	 *
	 * @note Довод, по какому потолок сличается ЛИТЕРАЛОМ, тот же, что у величин договора
	 * с носителем: смена его обращает прежде читаемые контейнеры в отвергаемые. Ссылка
	 * на имя стережёт лишь СОГЛАСИЕ двух дорог, а величину не стережёт ничто
	 *
	 * @note Грубая подмена - до заведомо достижимой малости, а не на единицу - есть щуп
	 * кодека разметки: сдвиг на единицу слеп ко всякому пределу, у какого нет проверки
	 * ровно на границе, и молчание его означает «на границе никто не стоит», а вовсе не
	 * «предел не стережётся»
	 *
	 */
	{
		// Выполняем проверку величины потолка вложенности
		ASSERT_EQ(abc::MAX_DEPTH, 0x400u);
		// Собираемое значение глубины, потолку заведомо подлежащей
		const abc::value_t value = nested(1000);
		// Выполняем проверку того, что значение собрано владеющим деревом
		ASSERT_TRUE(value.valid());
		// Собираемая двоичная запись
		vector <uint8_t> record;
		// Код отказа сборки записи
		abc::error_t error = abc::error_t::NONE;
		/**
		 * Выполняем проверку того, что глубина тысячи потолком ПРИНИМАЕТСЯ
		 *
		 * @note Число здесь стоит записанным, а не выведенным из потолка, намеренно:
		 *       выведенное уехало бы вместе с ним
		 *
		 */
		ASSERT_TRUE(value.dump(record, error)) << abc::message(error);
		// Объект документа
		abc::document_t document;
		// Выполняем получение настроек документа
		abc::document_t::settings_t settings;
		// Выполняем снятие предела глубины у разбора
		settings.reader.maxDepth = 0;
		// Выполняем установку настроек документа
		document.settings(settings);
		// Выполняем проверку успешности разбора записи глубины тысячи
		ASSERT_TRUE(document.parse(record.data(), record.size()))
			<< abc::message(document.error());
		// Выполняем проверку пригодности корня разобранного дерева
		ASSERT_TRUE(document.root().valid());
	}
}

/**
 * @brief Проверка причин отказа у сборки значений, собираемых кусками
 *
 * @details Щуп по местам отказа показал у сборщика три молчащих места. Одно из них -
 *          заслон длины записи свыше четырёх гигабайт - требует настоящих четырёх
 *          гигабайт октетов и оттого стенду не подлежит; два прочих достижимы вполне и
 *          закрепляются здесь
 *
 * @note У причины «глубина» у сборщика ДВА места - одно при открытии вместимого, другое
 *       при начале сборки кусками, - и запись из вложенных перечней идёт первым, оставляя
 *       второе непокрытым. Довод общий: сличать надлежит число ПРОВЕРЕННЫХ мест с числом
 *       мест, причину наводящих
 *
 */
TEST(CodecAbcWriter, SegmentedBuildingNamesItsCauses) {
	/**
	 * Причина первая: строка внутри двоичных данных, собираемых кусками
	 */
	{
		// Сборка бинарной записи
		abc::writer_t writer;
		// Выполняем начало сборки двоичных данных кусками
		ASSERT_TRUE(writer.blobBegin()) << abc::message(writer.error());
		// Выполняем проверку отказа укладки строки куском двоичных данных
		ASSERT_FALSE(writer.text("кусок"));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(writer.error(), abc::error_t::INVALID_SEGMENT) << abc::message(writer.error());
	}
	/**
	 * Причина вторая: начало сборки кусками за пределом глубины вложенности
	 */
	{
		// Сборка бинарной записи
		abc::writer_t writer;
		// Выполняем получение настроек сборки записи
		abc::writer_t::settings_t settings = writer.settings();
		// Выполняем установку предела глубины вложенности
		settings.maxDepth = 1;
		// Выполняем установку настроек сборки записи
		writer.settings(settings);
		// Выполняем открытие перечня неопределённой длины
		ASSERT_TRUE(writer.arrayBegin()) << abc::message(writer.error());
		// Выполняем проверку отказа начала сборки кусками за пределом глубины
		ASSERT_FALSE(writer.textBegin());
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(writer.error(), abc::error_t::DEPTH_EXCEEDED) << abc::message(writer.error());
	}
}
/**
 * @brief Проверка того, что отказавшая сборка не принимает ни одной укладки
 *
 * @details Сборщик, однажды отвеченный отказом, обязан отвергать ВСЯКУЮ дальнейшую укладку:
 *          запись, собранная поверх отказа, вышла бы наполовину годной - начало её
 *          правильно, а хвост лёг мимо объявленного, - и негодность эта не читалась бы
 *          ничем до самого разбора
 *
 * @note Заслон этот стоит у КАЖДОЙ работы укладки порознь (одиннадцать мест по счёту щупа
 *       08.09.2026), и все одиннадцать молчали. Причина видна из набора: отказ у нас
 *       наводили, но следом за ним сборщика бросали, а не пользовались им далее. Оттого
 *       проверка перебирает работы ВСЕ до единой, а не берёт одну за образец: заслоны эти
 *       друг друга не стерегут, и пропуск любой работы оставил бы её слепой
 *
 * @note Утверждается ДЕЙСТВИЕ - отказ укладки, - а не причина: причину заводит то самое
 *       переполнение, каким отказ и наведён, и утверждать её значило бы стеречь чужой
 *       заслон
 *
 */
TEST(CodecAbcWriter, TheFailedBuildingAcceptsNothingFurther) {
	// Сборщик записи контейнера
	abc::writer_t writer;
	/**
	 * Выполняем объявление массива РОВНО об одном значении и укладку двух: вторая
	 * укладка переполняет объявленное и отвечается отказом
	 */
	ASSERT_TRUE(writer.arrayBegin(1));
	// Выполняем укладку единственного объявленного значения
	ASSERT_TRUE(writer.boolean(true));
	// Выполняем проверку того, что укладка сверх объявленного отвечена отказом
	ASSERT_FALSE(writer.boolean(false)) << "укладка сверх объявленного удалась, проверка негодна";
	/**
	 * Выполняем проверку того, что причина названа переполнением вместимого: без того
	 * отказ мог бы принадлежать иному заслону, и дальнейшее стерегло бы не то состояние
	 */
	ASSERT_EQ(writer.error(), abc::error_t::CONTAINER_OVERFLOW)
		<< "причина: " << abc::message(writer.error());
	// Октеты, подаваемые работам укладки двоичного вида
	const vector <uint8_t> octets(16, 0x41);
	/**
	 * Выполняем перебор ВСЕХ работ укладки значений: отказавший сборщик обязан отвергнуть
	 * каждую из них
	 */
	ASSERT_FALSE(writer.boolean(true)) << "отказавший сборщик принял истинность";
	ASSERT_FALSE(writer.number(static_cast <int64_t> (-1))) << "отказавший сборщик принял целое со знаком";
	ASSERT_FALSE(writer.number(static_cast <uint64_t> (1))) << "отказавший сборщик принял целое без знака";
	ASSERT_FALSE(writer.number(0.5)) << "отказавший сборщик принял дробное двойной точности";
	ASSERT_FALSE(writer.number(0.5f)) << "отказавший сборщик принял дробное одинарной точности";
	ASSERT_FALSE(writer.text("строка")) << "отказавший сборщик принял строку";
	ASSERT_FALSE(writer.blob(octets.data(), octets.size())) << "отказавший сборщик принял двоичные данные";
	ASSERT_FALSE(writer.timestamp(1755500000)) << "отказавший сборщик принял отметку времени";
	ASSERT_FALSE(writer.uuid(octets.data(), octets.size())) << "отказавший сборщик принял опознаватель";
	ASSERT_FALSE(writer.decimal(octets.data(), octets.size(), false, 0)) << "отказавший сборщик принял десятичное";
	ASSERT_FALSE(writer.custom(0x20, octets.data(), octets.size())) << "отказавший сборщик принял свой вид";
	ASSERT_FALSE(writer.textBegin()) << "отказавший сборщик принял начало строки кусками";
	ASSERT_FALSE(writer.blobBegin()) << "отказавший сборщик принял начало данных кусками";
	/**
	 * Выполняем проверку того, что и вместимые отказавшим сборщиком не принимаются
	 */
	ASSERT_FALSE(writer.arrayBegin()) << "отказавший сборщик принял начало массива";
	ASSERT_FALSE(writer.arrayBegin(2)) << "отказавший сборщик принял начало массива о двух значениях";
	ASSERT_FALSE(writer.mapBegin()) << "отказавший сборщик принял начало отображения";
	ASSERT_FALSE(writer.mapBegin(2)) << "отказавший сборщик принял начало отображения о двух парах";
	/**
	 * Выполняем проверку того, что и ЗАКРЫТИЕ вместимого отказавшим сборщиком не
	 * принимается: массив стоит открытым, и без заслона закрытие его удалось бы, отдав
	 * зовущему запись, объявленную ЗАВЕРШЁННОЙ поверх отказа
	 */
	ASSERT_FALSE(writer.arrayEnd()) << "отказавший сборщик закрыл вместимое";
	/**
	 * Выполняем проверку того, что причина отказа за всю череду НЕ подменилась: сборщик
	 * отвечает отказом прежней причиною, а новой не заводит
	 */
	ASSERT_EQ(writer.error(), abc::error_t::CONTAINER_OVERFLOW)
		<< "череда отказов подменила объявленную причину: " << abc::message(writer.error());
}
/**
 * @brief Проверка того, что отказавшая сборка не закрывает и значения, собираемого кусками
 *
 * @details Заслон отказа стоит и у конца значения, собираемого кусками, и стережёт он
 *          случай особый: стек несёт незакрытое звено куска, и без заслона конец его
 *          прошёл бы обычным путём, объявив кусками собранное значение готовым - поверх
 *          отказа, случившегося посреди сборки
 *
 * @note Проверка эта отделена от `TheFailedBuildingAcceptsNothingFurther` намеренно: там
 *       стек звена куска НЕ несёт, и конец куска отвергается СОСЕДНИМ заслоном - о
 *       несведённом вместимом. Заслон отказа она бы не стерегла, и щуп это показал
 *
 */
TEST(CodecAbcWriter, TheFailedBuildingDoesNotCloseASegment) {
	// Сборщик записи контейнера
	abc::writer_t writer;
	// Выполняем объявление строки, собираемой кусками
	ASSERT_TRUE(writer.textBegin());
	// Выполняем укладку первого куска строки
	ASSERT_TRUE(writer.text("начало"));
	/**
	 * Выполняем укладку числа внутрь строки, собираемой кусками: значение иного вида
	 * внутри куска негодно, и укладка отвечается отказом
	 */
	ASSERT_FALSE(writer.number(static_cast <int64_t> (1))) << "число внутри куска уложено, проверка негодна";
	/**
	 * Выполняем проверку того, что причина названа негодным звеном куска
	 */
	ASSERT_EQ(writer.error(), abc::error_t::INVALID_SEGMENT) << "причина: " << abc::message(writer.error());
	/**
	 * Выполняем проверку того, что конец строки, собираемой кусками, отвергнут: без
	 * заслона он прошёл бы обычным путём, ибо звено куска на стеке стоит и виду отвечает
	 */
	ASSERT_FALSE(writer.textEnd()) << "отказавший сборщик закрыл значение, собираемое кусками";
	/**
	 * Выполняем проверку того, что причина отказа НЕ подменилась
	 */
	ASSERT_EQ(writer.error(), abc::error_t::INVALID_SEGMENT)
		<< "конец куска подменил объявленную причину: " << abc::message(writer.error());
}
/**
 * @brief Проверка того, что воронка отказа сборщика доносит причину журналу
 *
 * @details Воронка `Writer::fail` заводит код отказа и объявляет его журналу. Объявление
 *          это - единственный путь, каким об отказе узнаёт СТОРОННИЙ наблюдатель: зовущий
 *          видит лишь ложь возврата, а причину спрашивает не всякий
 *
 * @note Воронка эта ПЯТАЯ в своём роду и закрепляется ПОРОЗНЬ, как и четыре прежние
 *       (`Editor::fail`, `Fetcher::fail`, `Merkle::fail`, `Packer::fail`). Все пять
 *       молчали об одном: набор спрашивал причину работою `error()`, а журнала не
 *       спрашивал никто
 *
 * @note Журнал здесь заводится СВОЙ, а не берётся общий: общий у набора погашен намеренно
 *       (проверок отказа тут большинство, и всякая писала бы записью), а погашенный
 *       журнал донесения не разносит вовсе. Гашение - настройка журнала, и подменять ею
 *       предмет проверки нельзя
 *
 */
TEST(CodecAbcWriter, TheWriterFunnelReportsItsCauseToTheJournal) {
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
	// Сборщик записи контейнера со своим журналом
	abc::writer_t writer;
	// Выполняем объявление массива ровно об одном значении
	ASSERT_TRUE(writer.arrayBegin(1));
	// Выполняем укладку единственного объявленного значения
	ASSERT_TRUE(writer.boolean(true));
	// Выполняем проверку того, что журнал донесений об удавшейся укладке НЕ принял
	ASSERT_TRUE(journal.empty()) << "журнал принял донесение об удавшейся укладке: " << journal.front();
	// Выполняем проверку того, что укладка сверх объявленного отвечена отказом
	ASSERT_FALSE(writer.boolean(false)) << "укладка сверх объявленного удалась, проверка негодна";
	// Выполняем получение объявленной причины отказа
	const abc::error_t cause = writer.error();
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
 * @brief Проверка того, что укладка пустого указателя при объявленных октетах отвергается
 *
 * @details Работы укладки двоичного вида берут указатель и длину порознь, и пара
 *          «пустой указатель при объявленной длине» есть беда УСТРОЙСТВА зовущего:
 *          октеты объявлены, а взять их неоткуда. Без заслона укладка перенесла бы в
 *          запись объявленное число октетов по пустому указателю
 *
 * @note Пара «пустой указатель при НУЛЕВОЙ длине» бедою НЕ является и здесь закрепляется
 *       обратной половиною: у пустого вместилища `data()` выдаёт ноль, и отвергать это
 *       значило бы запретить укладку пустых данных вовсе
 *
 * @note Опознаватель стоит особняком: у него длина закреплена видом записи, и пустой
 *       указатель отвергается им БЕЗ оглядки на длину
 *
 */
TEST(CodecAbcWriter, TheAbsentBufferWithDeclaredOctetsIsRefused) {
	/**
	 * Двоичные данные: пустой указатель при объявленных октетах отвергается
	 */
	{
		// Сборщик записи контейнера
		abc::writer_t writer;
		// Выполняем проверку того, что укладка отвечена отказом
		ASSERT_FALSE(writer.blob(nullptr, 16)) << "уложены двоичные данные по пустому указателю";
		// Выполняем проверку того, что причина названа внутренним отказом
		ASSERT_EQ(writer.error(), abc::error_t::INTERNAL) << "причина: " << abc::message(writer.error());
	}
	/**
	 * Двоичные данные: пустой указатель при НУЛЕВОЙ длине принимается
	 */
	{
		// Сборщик записи контейнера
		abc::writer_t writer;
		// Выполняем проверку того, что укладка пустых данных принята
		ASSERT_TRUE(writer.blob(nullptr, 0)) << "укладка пустых данных отвергнута: " << abc::message(writer.error());
		// Выполняем проверку завершённости собранной записи
		ASSERT_TRUE(writer.complete()) << "запись из пустых данных не завершена";
	}
	/**
	 * Десятичное число: пустой указатель при объявленных октетах отвергается
	 */
	{
		// Сборщик записи контейнера
		abc::writer_t writer;
		// Выполняем проверку того, что укладка отвечена отказом
		ASSERT_FALSE(writer.decimal(nullptr, 8, false, 0)) << "уложено десятичное по пустому указателю";
		// Выполняем проверку того, что причина названа внутренним отказом
		ASSERT_EQ(writer.error(), abc::error_t::INTERNAL) << "причина: " << abc::message(writer.error());
	}
	/**
	 * Свой вид записи: пустой указатель при объявленных октетах отвергается
	 */
	{
		// Сборщик записи контейнера
		abc::writer_t writer;
		// Выполняем проверку того, что укладка отвечена отказом
		ASSERT_FALSE(writer.custom(0x20, nullptr, 16)) << "уложен свой вид по пустому указателю";
		// Выполняем проверку того, что причина названа внутренним отказом
		ASSERT_EQ(writer.error(), abc::error_t::INTERNAL) << "причина: " << abc::message(writer.error());
	}
	/**
	 * Опознаватель: пустой указатель отвергается БЕЗ оглядки на длину, ибо длина его
	 * закреплена видом записи
	 */
	{
		// Сборщик записи контейнера
		abc::writer_t writer;
		// Выполняем проверку того, что укладка отвечена отказом
		ASSERT_FALSE(writer.uuid(nullptr, abc::UUID_WIDTH)) << "уложен опознаватель по пустому указателю";
		/**
		 * Выполняем проверку того, что причина названа ВНУТРЕННИМ отказом, а не негодною
		 * длиной: длина подана верная, и подмена причины означала бы, что отвечает
		 * соседний заслон
		 */
		ASSERT_EQ(writer.error(), abc::error_t::INTERNAL) << "причина: " << abc::message(writer.error());
	}
}
/**
 * @brief Проверка подачи собственной записи содержимым следующего значения
 *
 * @details Адрес записи остаётся у потребителя, а укладка заголовка нового значения
 *          может перераспределить её буфер прежде чтения содержимого
 *
 */
TEST(CodecAbcWriter, TheRecordCanBeTheInputOfTheNextValue) {
	/**
	 * Двоичные данные принимают собственную запись целиком
	 */
	{
		// Настройки записи, разрешающие укладку содержимого ссылкой
		abc::writer_t::settings_t settings;
		// Включаем укладку ссылкой для проверки времени жизни независимой копии
		settings.reference = 1;
		// Сборщик записи контейнера
		abc::writer_t writer(settings);
		// Исходная строка, заведомо требующая отдельного буфера
		const string big(4096, 'z');
		// Выполняем укладку исходного значения
		ASSERT_TRUE(writer.text(big));
		// Ожидаемая запись исходного значения
		const vector <uint8_t> expected = writer.record();
		// Адрес собственной записи, подаваемой двоичным значением
		const uint8_t * data = writer.record().data();
		// Длина собственной записи, подаваемой двоичным значением
		const size_t size = writer.record().size();
		// Выполняем укладку собственной записи следующим значением
		ASSERT_TRUE(writer.blob(data, size));
		// Получаем запись после переноса собственного содержимого
		const vector <uint8_t> & record = writer.record();
		// Выполняем проверку того, что исходная запись перенесена в хвост целиком
		ASSERT_EQ(vector <uint8_t> (record.end() - expected.size(), record.end()), expected);
	}
	/**
	 * Строка принимает собственную запись целиком
	 */
	{
		// Сборщик записи контейнера
		abc::writer_t writer;
		// Исходная строка, заведомо требующая отдельного буфера
		const string big(4096, 'z');
		// Выполняем укладку исходного значения
		ASSERT_TRUE(writer.text(big));
		// Ожидаемая запись исходного значения
		const vector <uint8_t> expected = writer.record();
		// Собственная запись, подаваемая строковым значением
		const string_view value(reinterpret_cast <const char *> (writer.record().data()), writer.record().size());
		// Выполняем укладку собственной записи следующим значением
		ASSERT_TRUE(writer.text(value));
		// Получаем запись после переноса собственного содержимого
		const vector <uint8_t> & record = writer.record();
		// Выполняем проверку того, что исходная запись перенесена в хвост целиком
		ASSERT_EQ(vector <uint8_t> (record.end() - expected.size(), record.end()), expected);
	}
	/**
	 * Десятичное число принимает собственную запись целиком
	 */
	{
		// Сборщик записи контейнера
		abc::writer_t writer;
		// Исходная строка, заведомо требующая отдельного буфера
		const string big(4096, 'z');
		// Выполняем укладку исходного значения
		ASSERT_TRUE(writer.text(big));
		// Ожидаемая запись исходного значения
		const vector <uint8_t> expected = writer.record();
		// Адрес собственной записи, подаваемой десятичным числом
		const uint8_t * data = writer.record().data();
		// Длина собственной записи, подаваемой десятичным числом
		const size_t size = writer.record().size();
		// Выполняем укладку собственной записи следующим значением
		ASSERT_TRUE(writer.decimal(data, size, false, 0));
		// Получаем запись после переноса собственного содержимого
		const vector <uint8_t> & record = writer.record();
		// Выполняем проверку того, что исходная запись перенесена в хвост целиком
		ASSERT_EQ(vector <uint8_t> (record.end() - expected.size(), record.end()), expected);
	}
	/**
	 * Открытое расширение принимает собственную запись целиком
	 */
	{
		// Сборщик записи контейнера
		abc::writer_t writer;
		// Исходная строка, заведомо требующая отдельного буфера
		const string big(4096, 'z');
		// Выполняем укладку исходного значения
		ASSERT_TRUE(writer.text(big));
		// Ожидаемая запись исходного значения
		const vector <uint8_t> expected = writer.record();
		// Адрес собственной записи, подаваемой открытым расширением
		const uint8_t * data = writer.record().data();
		// Длина собственной записи, подаваемой открытым расширением
		const size_t size = writer.record().size();
		// Выполняем укладку собственной записи следующим значением
		ASSERT_TRUE(writer.custom(0x20, data, size));
		// Получаем запись после переноса собственного содержимого
		const vector <uint8_t> & record = writer.record();
		// Выполняем проверку того, что исходная запись перенесена в хвост целиком
		ASSERT_EQ(vector <uint8_t> (record.end() - expected.size(), record.end()), expected);
	}
	/**
	 * Опознаватель принимает собственную запись подходящей длины целиком
	 */
	{
		// Сборщик записи контейнера
		abc::writer_t writer;
		// Выполняем укладку исходного значения, запись которого имеет длину опознавателя
		ASSERT_TRUE(writer.text(string(15, 'z')));
		// Ожидаемая запись исходного значения
		const vector <uint8_t> expected = writer.record();
		// Выполняем проверку длины исходной записи
		ASSERT_EQ(expected.size(), static_cast <size_t> (abc::UUID_WIDTH));
		// Адрес собственной записи, подаваемой опознавателем
		const uint8_t * data = writer.record().data();
		// Выполняем укладку собственной записи следующим значением
		ASSERT_TRUE(writer.uuid(data, expected.size()));
		// Получаем запись после переноса собственного содержимого
		const vector <uint8_t> & record = writer.record();
		// Выполняем проверку того, что исходная запись перенесена в хвост целиком
		ASSERT_EQ(vector <uint8_t> (record.end() - expected.size(), record.end()), expected);
	}
}
/**
 * @brief Проверка укладки строки, собираемой кусками, внутрь вместимого
 *
 * @details Значение, собранное кусками, есть ОДНО значение вместившего, а не череда их:
 * кусок есть часть значения, и учитывать его вместившим нельзя
 *
 * @note Проверка эта - близнец такой же у двоичных данных, и заведена она по перекосу,
 * найденному 09.09.2026: договор этот у ДВОИЧНЫХ данных внутри вместимого был закреплён
 * `SegmentedBlobInsideContainer`, а у СТРОКИ не был закреплён ничем - строка, собираемая
 * кусками, укладывалась в наборе лишь корнем записи, где учитывать её некому
 *
 * @warning Проверка эта закрепляет ДОГОВОР, а не скорый выход `if(chunk)` у укладки
 * строки: щуп нужности 09.09.2026 показал, что выход тот молчит и при ней, ибо затенён
 * самим учётом - `account` уменьшает счёт значений лишь у вместимого определённой длины,
 * а звено собираемого кусками заводится неопределённым. Держать проверку следует именно
 * за договор, и приписывать ей закрепление того выхода нельзя
 *
 */
TEST(CodecAbcWriter, SegmentedStringInsideContainer) {
	// Сборщик бинарной записи
	abc::writer_t writer;
	// Выполняем укладку начала массива из двух значений
	ASSERT_TRUE(writer.arrayBegin(2));
	// Выполняем укладку начала строки, собираемой кусками
	ASSERT_TRUE(writer.textBegin());
	// Выполняем укладку первого куска строки
	ASSERT_TRUE(writer.text("первый кусок, "));
	// Выполняем укладку второго куска строки
	ASSERT_TRUE(writer.text("второй кусок"));
	// Выполняем укладку конца строки, собираемой кусками
	ASSERT_TRUE(writer.textEnd()) << "код отказа: " << abc::message(writer.error());
	// Выполняем укладку второго значения массива
	ASSERT_TRUE(writer.number(static_cast <uint64_t> (42)));
	// Выполняем укладку конца массива
	ASSERT_TRUE(writer.arrayEnd()) << "код отказа: " << abc::message(writer.error());
	// Выполняем проверку завершённости собранной записи
	ASSERT_TRUE(writer.complete());
	// Разбиратель бинарной записи
	abc::reader_t reader;
	// Выполняем подачу собранной записи разбирателю
	ASSERT_TRUE(reader.feed(writer.record().data(), writer.record().size(), true))
		<< "код отказа: " << abc::message(reader.error());
	// Количество снятых значений массива
	size_t values = 0;
	// Собираемое содержимое строки
	string content;
	/**
	 * Выполняем снятие всех событий разбора
	 */
	while(reader.next()){
		// Если событием является кусок строки
		if(reader.event() == abc::event_t::STRING)
			// Выполняем накопление содержимого куска
			content.append(reader.value().data);
		// Если событием является конец собранного значения либо число
		if((reader.event() == abc::event_t::STRING_END) || (reader.event() == abc::event_t::NUMBER))
			// Выполняем учёт снятого значения массива
			values++;
	}
	// Выполняем проверку количества снятых значений массива
	ASSERT_EQ(values, 2ul);
	// Выполняем проверку собранного содержимого строки
	ASSERT_EQ(content, "первый кусок, второй кусок");
}
/**
 * @brief Проверка сохранности отрезков имён полей при вклейке содержимого, уложенного ссылкой
 *
 * @details Содержимое крупных значений кладётся ССЫЛКОЙ и вклеивается в запись лишь при
 * извлечении её целиком. Отрезки же уложенных имён полей отсчитаны от начала буфера, и
 * вклейка сдвигает их молча: сличение имён после того читало бы ЧУЖИЕ октеты, и повтор
 * имени прошёл бы незамеченным
 *
 * @note Проверка эта заведена по трём МОЛЧАВШИМ местам сдвига (щуп нужности 09.09.2026):
 * набор клал содержимое ссылкой лишь в ПЕРЕЧЕНЬ, где имён полей нет вовсе, а извлечения
 * записи ПОСРЕДИ сборки не делал никто - меж тем работа эта неразрушающая, и звать её
 * посреди сборки потребитель вправе
 *
 * @note Сдвиг у всякого имени свой: врезка, вставшая ПОСЛЕ имени, его не двигает. Оттого
 * проверка кладёт имя и до врезки, и после неё
 *
 */
TEST(CodecAbcWriter, TheKeySegmentsSurviveTheSpliceOfTheReferencedContent) {
	// Сборщик бинарной записи
	abc::writer_t writer;
	// Выполняем получение настроек сборки записи
	abc::writer_t::settings_t settings = writer.settings();
	// Выполняем установку порога укладки содержимого ссылкой
	settings.reference = 16;
	// Выполняем установку отказа на повтор имени поля отображения
	settings.duplicates = true;
	// Выполняем установку настроек сборки записи
	writer.settings(settings);
	// Крупное значение, укладываемое ссылкой
	const string large(1024, 'a');
	// Выполняем укладку начала отображения из трёх пар
	ASSERT_TRUE(writer.mapBegin(static_cast <uint64_t> (3)));
	// Выполняем укладку имени первого поля, стоящего ПЕРЕД врезкой
	ASSERT_TRUE(writer.text("первое"));
	// Выполняем укладку крупного значения, ложащегося ссылкой
	ASSERT_TRUE(writer.text(large)) << "код отказа: " << abc::message(writer.error());
	/**
	 * Выполняем извлечение записи целиком ПОСРЕДИ сборки: вклейка врезки идёт именно
	 * здесь, и отрезки уложенных имён обязаны сдвинуться вместе с нею
	 */
	static_cast <void> (writer.record());
	// Выполняем укладку имени второго поля, стоящего ПОСЛЕ врезки
	ASSERT_TRUE(writer.text("второе"));
	// Выполняем укладку значения второго поля
	ASSERT_TRUE(writer.number(static_cast <uint64_t> (7)));
	/**
	 * Повтор имени, уложенного ДО врезки, обязан быть отвергнут: без сдвига отрезка
	 * сличение читало бы чужие октеты, и повтор прошёл бы незамеченным
	 */
	ASSERT_FALSE(writer.text("первое")) << "повтор имени, уложенного до врезки, принят";
	// Выполняем проверку названной причины отказа
	ASSERT_EQ(writer.error(), abc::error_t::DUPLICATE_KEY) << abc::message(writer.error());
	/**
	 * Повтор имени, уложенного ПОСЛЕ врезки, отвергается той же сборкой заново: сдвиг
	 * его нулевой, и сличение обязано остаться верным и для него
	 */
	{
		// Сборщик бинарной записи
		abc::writer_t second;
		// Выполняем установку тех же настроек сборки записи
		second.settings(settings);
		// Выполняем укладку начала отображения из трёх пар
		ASSERT_TRUE(second.mapBegin(static_cast <uint64_t> (3)));
		// Выполняем укладку имени первого поля
		ASSERT_TRUE(second.text("первое"));
		// Выполняем укладку крупного значения, ложащегося ссылкой
		ASSERT_TRUE(second.text(large));
		// Выполняем укладку имени второго поля, стоящего после врезки
		ASSERT_TRUE(second.text("второе"));
		// Выполняем укладку значения второго поля
		ASSERT_TRUE(second.number(static_cast <uint64_t> (7)));
		// Выполняем извлечение записи целиком посреди сборки
		static_cast <void> (second.record());
		// Повтор имени, уложенного после врезки, обязан быть отвергнут
		ASSERT_FALSE(second.text("второе")) << "повтор имени, уложенного после врезки, принят";
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(second.error(), abc::error_t::DUPLICATE_KEY) << abc::message(second.error());
	}
	/**
	 * Тот же сдвиг у СТРОГОГО вида записи: имена там сличаются с ПРЕДЫДУЩИМ, а отрезок
	 * его хранится звеном стека, а не перечнем, - и сдвигается он своим путём
	 *
	 * @note Содержимое взято знаком `z` нарочно: пересдвинутый отрезок читал бы октеты
	 * самого содержимого, и совпади они с началом имени, ложь сличения осталась бы
	 * незамеченной
	 *
	 */
	{
		// Сборщик бинарной записи
		abc::writer_t strict;
		// Настройки сборки записи строгого вида
		abc::writer_t::settings_t canonical = settings;
		// Выполняем установку строгого вида записи
		canonical.canonical = true;
		// Выполняем установку настроек сборки записи
		strict.settings(canonical);
		// Крупное значение, укладываемое ссылкой
		const string content(1024, 'z');
		// Выполняем укладку начала отображения из трёх пар
		ASSERT_TRUE(strict.mapBegin(static_cast <uint64_t> (3)));
		// Выполняем укладку имени первого поля
		ASSERT_TRUE(strict.text("aaa"));
		// Выполняем укладку крупного значения, ложащегося ссылкой
		ASSERT_TRUE(strict.text(content)) << "код отказа: " << abc::message(strict.error());
		// Выполняем извлечение записи целиком посреди сборки
		static_cast <void> (strict.record());
		// Имя, идущее по возрастанию, обязано быть принято
		ASSERT_TRUE(strict.text("bbb")) << "код отказа: " << abc::message(strict.error());
		// Выполняем укладку значения второго поля
		ASSERT_TRUE(strict.number(static_cast <uint64_t> (7)));
		/**
		 * Имя, идущее НЕ по возрастанию, обязано быть отвергнуто: без сдвига отрезка
		 * предыдущего имени сличение читало бы октеты самого содержимого
		 */
		ASSERT_FALSE(strict.text("aaa")) << "имя не по возрастанию принято";
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(strict.error(), abc::error_t::UNORDERED_KEY) << abc::message(strict.error());
	}
}

/**
 * @brief Проверка сдвига места записи размаха при вклейке содержимого, уложенного ссылкой
 *
 * @details Вклейка сдвигает всё, что стоит за врезкою, - в том числе отведённое место
 *          записи размаха вместимого, ещё ОТКРЫТОГО к мигу извлечения. Сдвиг этого места
 *          не учитывался вовсе: закрытие вписывало размах по устаревшему смещению,
 *          перезаписывая октеты содержимого, и запись собственным разбором отвергалась
 *
 * @note Замер 04.10.2026: две сборки одной записи - с извлечением посреди сборки и без
 *       него - расходились октетами размаха, сместившимися ровно на размер врезки, и
 *       вторая запись отвечала разбору отказом «объявленная длина недопустима»
 *
 * @note Врезка обязана стоять ПРЕЖДЕ места размаха: врезка, вставшая за ним, места не
 *       двигает, и сличение записей не отличило бы сдвинутый размах от несдвинутого
 *
 */
TEST(CodecAbcWriter, TheSpanPlaceholderSurvivesTheSpliceOfTheReferencedContent) {
	/**
	 * @brief Функция сборки записи с извлечением посреди сборки либо без него
	 *
	 * @param midExtract признак извлечения записи посреди сборки
	 * @return           собранная запись
	 *
	 */
	const auto build = [](const bool midExtract) noexcept -> vector <uint8_t> {
		// Сборщик бинарной записи
		abc::writer_t writer;
		// Выполняем получение настроек сборки записи
		abc::writer_t::settings_t settings = writer.settings();
		// Выполняем установку порога укладки содержимого ссылкой
		settings.reference = 4;
		// Выполняем установку порога объявления размаха вместимого
		settings.spanned = 1;
		// Выполняем установку настроек сборки записи
		writer.settings(settings);
		// Выполняем укладку начала корневого отображения из двух пар
		static_cast <void> (writer.mapBegin(static_cast <uint64_t> (2)));
		// Выполняем укладку имени первого поля
		static_cast <void> (writer.text("a"));
		// Выполняем укладку значения, ложащегося ссылкой ПРЕЖДЕ вложенного размаха
		static_cast <void> (writer.blob("\x01\x02\x03\x04", 4));
		// Выполняем укладку имени второго поля
		static_cast <void> (writer.text("b"));
		// Выполняем укладку начала вложенного отображения с местом размаха
		static_cast <void> (writer.mapBegin(static_cast <uint64_t> (1)));
		// Выполняем укладку имени поля вложенного отображения
		static_cast <void> (writer.text("c"));
		// Выполняем укладку значения поля вложенного отображения
		static_cast <void> (writer.text("dd"));
		/**
		 * Выполняем извлечение записи целиком ПОСРЕДИ сборки: вклейка врезки идёт именно
		 * здесь, и место размаха обязано сдвинуться вместе с нею
		 */
		if(midExtract)
			// Извлекаем запись посреди сборки, вклейка врезки сдвинет место размаха
			static_cast <void> (writer.record());
		// Выполняем укладку конца вложенного отображения
		static_cast <void> (writer.mapEnd());
		// Выполняем укладку конца корневого отображения
		static_cast <void> (writer.mapEnd());
		// Выводим собранную запись
		return writer.record();
	};
	// Запись, собранная без извлечения посреди сборки
	const vector <uint8_t> clean = build(false);
	// Запись, собранная с извлечением посреди сборки
	const vector <uint8_t> spliced = build(true);
	// Выполняем проверку совпадения обеих сборок октет в октет
	ASSERT_EQ(spliced, clean) << "размах вписан по устаревшему месту";
	// Чтение бинарной записи
	abc::reader_t reader;
	// Выполняем подачу собранной записи целиком
	static_cast <void> (reader.feed(spliced.data(), spliced.size(), true));
	/**
	 * Выполняем снятие всех собранных событий
	 */
	while(reader.next()) ;
	// Выполняем проверку отсутствия отказа разбора
	ASSERT_EQ(reader.error(), abc::error_t::NONE) << abc::message(reader.error());
}

/**
 * @brief Проверка пустого писателя ABC
 *
 * @details Свежий писатель обязан давать пустую запись, а запись текста
 *          без открытого контейнера обязана дать корневое значение
 *
 */
TEST(CodecAbcWriter, EmptyWriterRecordIsEmpty) {
	// Сборщик бинарной записи без открытого контейнера
	abc::writer_t writer;
	// Свежая запись писателя обязана быть пустой
	ASSERT_TRUE(writer.record().empty());
	// Запись текста без открытого контейнера обязана дать корневое значение
	ASSERT_TRUE(writer.text("orphan"));
	// Запись после текста обязана быть непустой
	ASSERT_FALSE(writer.record().empty());
}

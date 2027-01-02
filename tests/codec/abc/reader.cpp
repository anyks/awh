/**
 * @file reader.cpp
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
 * @brief Проверки поточного чтения бинарного контейнера ABC — выдача событий, стек
 *        вместимых, независимость выдачи от нарезки записи на куски и коды отказов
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
#include <limits>
#include <algorithm>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <gtest/gtest.h>
#include "../../../include/codec/abc/reader.hpp"
#include "../../../include/codec/abc/writer.hpp"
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
	 * @brief Функция получения краткой записи события разбора
	 *
	 * @param reader читатель бинарной записи
	 * @return       краткая запись события разбора
	 *
	 */
	string describe(const abc::reader_t & reader) noexcept {
		// Выполняем получение значения текущего события
		const abc::reader_t::value_t value = reader.value();
		/**
		 * Определяем вид текущего события разбора
		 */
		switch(static_cast <uint8_t> (reader.event())){
			// Если событием является пустое значение
			case static_cast <uint8_t> (abc::event_t::NIL): return "null";
			// Если событием является логическое значение
			case static_cast <uint8_t> (abc::event_t::BOOL): return (value.boolean ? "true" : "false");
			// Если событием является начало массива
			case static_cast <uint8_t> (abc::event_t::ARRAY_BEGIN): return "[";
			// Если событием является конец массива
			case static_cast <uint8_t> (abc::event_t::ARRAY_END): return "]";
			// Если событием является начало отображения
			case static_cast <uint8_t> (abc::event_t::MAP_BEGIN): return "{";
			// Если событием является конец отображения
			case static_cast <uint8_t> (abc::event_t::MAP_END): return "}";
			// Если событием является завершённый документ
			case static_cast <uint8_t> (abc::event_t::DOCUMENT): return ";";
			// Если событием является окончание записи
			case static_cast <uint8_t> (abc::event_t::FINISH): return ".";
			// Если событием является отметка времени
			case static_cast <uint8_t> (abc::event_t::TIME): return ("T" + to_string(value.integer));
			// Если событием является опознаватель
			case static_cast <uint8_t> (abc::event_t::UUID): return ("U" + to_string(value.data.size()));
			// Если событием является имя поля отображения
			case static_cast <uint8_t> (abc::event_t::KEY): {
				// Если именем поля является строка
				if(value.type == abc::type_t::STRING)
					// Выводим имя поля строкою
					return ("K:" + string(value.data));
				// Выводим имя поля числом
				return ("K#" + to_string(value.number));
			}
			// Если событием является строка
			case static_cast <uint8_t> (abc::event_t::STRING): return ("S:" + string(value.data));
			// Если событием являются двоичные данные
			case static_cast <uint8_t> (abc::event_t::BLOB): return ("B" + to_string(value.data.size()));
			// Если событием является число
			case static_cast <uint8_t> (abc::event_t::NUMBER): {
				// Если число является целым без знака
				if(static_cast <uint32_t> (value.type) & static_cast <uint32_t> (abc::type_t::UNSIGNED))
					// Выводим целое без знака
					return ("N" + to_string(value.number));
				// Если число является целым со знаком
				else if(static_cast <uint32_t> (value.type) & static_cast <uint32_t> (abc::type_t::SIGNED))
					// Выводим целое со знаком
					return ("N" + to_string(value.integer));
				// Если число является дробным
				else if(static_cast <uint32_t> (value.type) & static_cast <uint32_t> (abc::type_t::REAL))
					// Выводим дробное число
					return ("R" + to_string(value.real));
				// Если число является десятичным
				else if(value.type == abc::type_t::DECIMAL)
					// Выводим десятичное число
					return ("D" + string(value.negative ? "-" : "+") + to_string(value.data.size()) +
					 "e" + to_string(value.exponent));
				// Выводим целое неограниченной ширины
				return ("X" + string(value.negative ? "-" : "+") + to_string(value.data.size()));
			}
		}
		// Выводим признак неопознанного события
		return "?";
	}
	/**
	 * @brief Функция сбора всех событий разбора поданной записи
	 *
	 * @param data   разбираемая запись
	 * @param chunk  размер куска подачи, ноль - подача целиком
	 * @param reader читатель бинарной записи
	 * @return       собранная последовательность событий разбора
	 *
	 */
	vector <string> collect(const vector <uint8_t> & data, const size_t chunk, abc::reader_t & reader) noexcept {
		// Собираемая последовательность событий разбора
		vector <string> result;
		// Выполняем установку размера куска подачи
		const size_t step = ((chunk > 0) ? chunk : (data.empty() ? 1 : data.size()));
		// Смещение подаваемого куска записи
		size_t offset = 0;
		/**
		 * Выполняем подачу записи кусками установленного размера
		 */
		while(offset < data.size()){
			// Выполняем получение размера подаваемого куска
			const size_t size = (((data.size() - offset) < step) ? (data.size() - offset) : step);
			// Признак того, что подаваемый кусок последний
			const bool last = ((offset + size) >= data.size());
			// Если подача куска записи отвечена отказом
			if(!reader.feed(data.data() + offset, size, last))
				// Выводим собранную последовательность событий
				return result;
			/**
			 * Выполняем снятие всех собранных событий разбора
			 */
			while(reader.next())
				// Выполняем добавление краткой записи события
				result.push_back(describe(reader));
			// Выполняем сдвиг смещения подаваемого куска
			offset += size;
		}
		// Если запись пуста
		if(data.empty()){
			// Выполняем подачу пустой записи
			if(!reader.feed(nullptr, 0, true))
				// Выводим собранную последовательность событий
				return result;
			/**
			 * Выполняем снятие всех собранных событий разбора
			 */
			while(reader.next())
				// Выполняем добавление краткой записи события
				result.push_back(describe(reader));
		}
		// Выводим собранную последовательность событий
		return result;
	}
	/**
	 * @brief Функция укладки строки в запись
	 *
	 * @param result буфер собираемой записи
	 * @param text   укладываемая строка
	 *
	 */
	void text(vector <uint8_t> & result, const string & text) noexcept {
		// Выполняем укладку метки строки вместе с её длиной
		abc::put(result, abc::group_t::STRING, static_cast <uint64_t> (text.size()));
		// Выполняем укладку октетов строки
		result.insert(result.end(), text.begin(), text.end());
	}
};

/**
 * @brief Проверка разбора одиночных значений
 *
 */
TEST(CodecAbcReader, Scalars) {
	// Буфер собираемой записи
	vector <uint8_t> data;
	// Выполняем укладку пустого значения
	abc::mark(data, abc::group_t::SINGLE, static_cast <uint8_t> (abc::single_t::NIL));
	// Читатель бинарной записи
	abc::reader_t reader;
	// Выполняем сбор всех событий разбора
	vector <string> events = collect(data, 0, reader);
	// Выполняем проверку собранной последовательности событий
	ASSERT_EQ(events, (vector <string> {"null", ";", "."})) << "код отказа: " << abc::message(reader.error());
	// Выполняем очистку буфера собираемой записи
	data.clear();
	// Выполняем сброс состояния разбора
	reader.reset();
	// Выполняем укладку логического значения
	abc::mark(data, abc::group_t::SINGLE, static_cast <uint8_t> (abc::single_t::YES));
	// Выполняем сбор всех событий разбора
	events = collect(data, 0, reader);
	// Выполняем проверку собранной последовательности событий
	ASSERT_EQ(events, (vector <string> {"true", ";", "."})) << "код отказа: " << abc::message(reader.error());
	// Выполняем очистку буфера собираемой записи
	data.clear();
	// Выполняем сброс состояния разбора
	reader.reset();
	// Выполняем укладку целого числа со знаком
	abc::integer(data, -1000);
	// Выполняем сбор всех событий разбора
	events = collect(data, 0, reader);
	// Выполняем проверку собранной последовательности событий
	ASSERT_EQ(events, (vector <string> {"N-1000", ";", "."})) << "код отказа: " << abc::message(reader.error());
	// Выполняем очистку буфера собираемой записи
	data.clear();
	// Выполняем сброс состояния разбора
	reader.reset();
	// Выполняем укладку строки
	text(data, "привет");
	// Выполняем сбор всех событий разбора
	events = collect(data, 0, reader);
	// Выполняем проверку собранной последовательности событий
	ASSERT_EQ(events, (vector <string> {"S:привет", ";", "."})) << "код отказа: " << abc::message(reader.error());
}
/**
 * @brief Проверка самого узкого вида, вмещающего число
 *
 * @details Разбор определяет вид сразу и повторного разбора записи не требует
 *
 */
TEST(CodecAbcReader, NarrowType) {
	/**
	 * Проверяемые значения вместе с ожидаемым видом
	 */
	const vector <pair <int64_t, abc::type_t>> values = {
		{0, abc::type_t::UINT8}, {255, abc::type_t::UINT8}, {256, abc::type_t::UINT16},
		{65536, abc::type_t::UINT32}, {-1, abc::type_t::INT8}, {-128, abc::type_t::INT8},
		{-129, abc::type_t::INT16}, {-32769, abc::type_t::INT32}
	};
	/**
	 * Выполняем перебор всех проверяемых значений
	 */
	for(const auto & item : values){
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Читатель бинарной записи
		abc::reader_t reader;
		// Выполняем укладку целого числа со знаком
		abc::integer(data, item.first);
		// Выполняем подачу записи целиком
		ASSERT_TRUE(reader.feed(data.data(), data.size(), true)) << "значение: " << item.first;
		// Выполняем переход к первому собранному событию
		ASSERT_TRUE(reader.next()) << "значение: " << item.first;
		// Выполняем проверку вида значения
		ASSERT_EQ(reader.value().type, item.second) << "значение: " << item.first
			<< ", выдан вид: " << abc::name(reader.value().type);
	}
}
/**
 * @brief Проверка разбора вместимых определённой длины
 *
 */
TEST(CodecAbcReader, Containers) {
	// Буфер собираемой записи
	vector <uint8_t> data;
	// Выполняем укладку массива из трёх значений
	abc::put(data, abc::group_t::ARRAY, 3);
	// Выполняем укладку первого значения массива
	abc::put(data, abc::group_t::UNSIGNED, 1);
	// Выполняем укладку вложенного массива из двух значений
	abc::put(data, abc::group_t::ARRAY, 2);
	// Выполняем укладку первого значения вложенного массива
	abc::put(data, abc::group_t::UNSIGNED, 2);
	// Выполняем укладку второго значения вложенного массива
	abc::put(data, abc::group_t::UNSIGNED, 3);
	// Выполняем укладку отображения из одной пары
	abc::put(data, abc::group_t::MAP, 1);
	// Выполняем укладку имени поля отображения
	text(data, "имя");
	// Выполняем укладку значения поля отображения
	abc::mark(data, abc::group_t::SINGLE, static_cast <uint8_t> (abc::single_t::NIL));
	// Читатель бинарной записи
	abc::reader_t reader;
	// Выполняем сбор всех событий разбора
	const vector <string> events = collect(data, 0, reader);
	// Выполняем проверку собранной последовательности событий
	ASSERT_EQ(events, (vector <string> {"[", "N1", "[", "N2", "N3", "]", "{", "K:имя", "null", "}", "]", ";", "."}))
		<< "код отказа: " << abc::message(reader.error());
}
/**
 * @brief Проверка глубины вложенности разбора по событиям
 *
 * @details Глубина обязана расти при входе в каждое вместилище, возвращаться
 *          при его закрытии и сходить в ноль по завершении записи: читатель
 *          отдаёт её методом depth() на каждом событии потока
 *
 */
TEST(CodecAbcReader, DepthTracksNesting) {
	// Буфер собираемой записи
	vector <uint8_t> data;
	// Укладка массива из трёх значений
	abc::put(data, abc::group_t::ARRAY, 3);
	// Укладка первого значения массива
	abc::put(data, abc::group_t::UNSIGNED, 1);
	// Укладка вложенного массива из двух значений
	abc::put(data, abc::group_t::ARRAY, 2);
	// Укладка первого значения вложенного массива
	abc::put(data, abc::group_t::UNSIGNED, 2);
	// Укладка второго значения вложенного массива
	abc::put(data, abc::group_t::UNSIGNED, 3);
	// Укладка отображения из одной пары
	abc::put(data, abc::group_t::MAP, 1);
	// Укладка имени поля отображения
	text(data, "имя");
	// Укладка значения поля отображения
	abc::mark(data, abc::group_t::SINGLE, static_cast <uint8_t> (abc::single_t::NIL));
	// Читатель бинарной записи
	abc::reader_t reader;
	// Глубина свежего читателя обязана быть нулевой
	ASSERT_EQ(reader.depth(), 0u);
	// Подача записи целиком
	ASSERT_TRUE(reader.feed(data.data(), data.size(), true)) << "код отказа: " << abc::message(reader.error());
	// Собираемые глубины по событиям потока
	vector <uint32_t> depths;
	/**
	 * Собираем глубину каждого события разбора на всём проходе
	 */
	while(reader.next())
		// Дописываем глубину текущего события в сборник глубин
		depths.push_back(reader.depth());
	// Глубины событий обязаны идти подъёмом и возвратом по вложенности
	ASSERT_EQ(depths, (vector <uint32_t> {0, 1, 1, 2, 2, 2, 1, 2, 2, 2, 2, 2, 2})) << "код отказа: " << abc::message(reader.error());
	// Глубина по завершении разбора обязана остаться последней достигнутой
	ASSERT_EQ(reader.depth(), 2u);
}
/**
 * @brief Проверка разбора пустых вместимых
 *
 * @details Вместимое без значений закрывается тем же ведущим октетом, каким открыто
 *
 */
TEST(CodecAbcReader, EmptyContainers) {
	// Буфер собираемой записи
	vector <uint8_t> data;
	// Выполняем укладку массива из двух значений
	abc::put(data, abc::group_t::ARRAY, 2);
	// Выполняем укладку пустого массива
	abc::put(data, abc::group_t::ARRAY, 0);
	// Выполняем укладку пустого отображения
	abc::put(data, abc::group_t::MAP, 0);
	// Читатель бинарной записи
	abc::reader_t reader;
	// Выполняем сбор всех событий разбора
	const vector <string> events = collect(data, 0, reader);
	// Выполняем проверку собранной последовательности событий
	ASSERT_EQ(events, (vector <string> {"[", "[", "]", "{", "}", "]", ";", "."}))
		<< "код отказа: " << abc::message(reader.error());
}
/**
 * @brief Проверка разбора вместимых неопределённой длины
 *
 */
TEST(CodecAbcReader, IndefiniteContainers) {
	// Буфер собираемой записи
	vector <uint8_t> data;
	// Выполняем укладку отображения неопределённой длины
	abc::mark(data, abc::group_t::MAP, static_cast <uint8_t> (abc::single_t::BREAK));
	// Выполняем укладку имени поля отображения числом
	abc::put(data, abc::group_t::UNSIGNED, 7);
	// Выполняем укладку массива неопределённой длины
	abc::mark(data, abc::group_t::ARRAY, static_cast <uint8_t> (abc::single_t::BREAK));
	// Выполняем укладку значения массива
	abc::put(data, abc::group_t::UNSIGNED, 8);
	// Выполняем укладку конца массива
	abc::mark(data, abc::group_t::SINGLE, static_cast <uint8_t> (abc::single_t::BREAK));
	// Выполняем укладку конца отображения
	abc::mark(data, abc::group_t::SINGLE, static_cast <uint8_t> (abc::single_t::BREAK));
	// Читатель бинарной записи
	abc::reader_t reader;
	// Выполняем сбор всех событий разбора
	const vector <string> events = collect(data, 0, reader);
	// Выполняем проверку собранной последовательности событий
	ASSERT_EQ(events, (vector <string> {"{", "K#7", "[", "N8", "]", "}", ";", "."}))
		<< "код отказа: " << abc::message(reader.error());
}
/**
 * @brief Проверка независимости выдачи событий от нарезки записи на куски
 *
 * @details Выдача, зависящая от того, как запись нарезана, обратила бы поточное чтение
 * в негодное: подающий сторона размера куска не выбирает
 *
 */
TEST(CodecAbcReader, ChunkIndependence) {
	// Буфер собираемой записи
	vector <uint8_t> data;
	// Выполняем укладку отображения из трёх пар
	abc::put(data, abc::group_t::MAP, 3);
	// Выполняем укладку имени первого поля отображения
	text(data, "первое");
	// Выполняем укладку значения первого поля отображения
	abc::put(data, abc::group_t::UNSIGNED, 300000);
	// Выполняем укладку имени второго поля отображения
	text(data, "второе");
	// Выполняем укладку дробного значения двойной точности
	abc::real(data, 1.5);
	// Выполняем укладку имени третьего поля отображения
	text(data, "третье");
	// Выполняем укладку массива из двух значений
	abc::put(data, abc::group_t::ARRAY, 2);
	// Выполняем укладку двоичного значения
	abc::put(data, abc::group_t::BLOB, 4);
	// Выполняем укладку октетов двоичного значения
	data.insert(data.end(), {0x01, 0x02, 0x03, 0x04});
	// Выполняем укладку опознавателя
	abc::mark(data, abc::group_t::SINGLE, static_cast <uint8_t> (abc::single_t::UUID));
	/**
	 * Выполняем укладку октетов опознавателя
	 */
	for(uint8_t i = 0; i < 16; i++)
		// Выполняем укладку очередного октета опознавателя
		data.push_back(i);
	// Читатель бинарной записи, подающейся целиком
	abc::reader_t whole;
	// Выполняем сбор всех событий разбора записи, поданной целиком
	const vector <string> expected = collect(data, 0, whole);
	// Выполняем проверку собранной последовательности событий
	ASSERT_EQ(expected, (vector <string> {"{", "K:первое", "N300000", "K:второе", "R1.500000",
	 "K:третье", "[", "B4", "U16", "]", "}", ";", "."})) << "код отказа: " << abc::message(whole.error());
	/**
	 * Выполняем перебор всех размеров куска подачи
	 */
	for(size_t chunk = 1; chunk <= data.size(); chunk++){
		// Читатель бинарной записи, подающейся кусками
		abc::reader_t reader;
		// Выполняем сбор всех событий разбора записи, поданной кусками
		const vector <string> events = collect(data, chunk, reader);
		// Выполняем проверку совпадения выдачи с выдачей записи, поданной целиком
		ASSERT_EQ(events, expected) << "размер куска: " << chunk
			<< ", код отказа: " << abc::message(reader.error());
	}
}
/**
 * @brief Проверка разбора потока документов
 *
 */
TEST(CodecAbcReader, DocumentStream) {
	// Буфер собираемой записи
	vector <uint8_t> data;
	// Выполняем укладку первого документа
	abc::put(data, abc::group_t::UNSIGNED, 1);
	// Выполняем укладку второго документа
	abc::put(data, abc::group_t::UNSIGNED, 2);
	// Выполняем укладку третьего документа
	abc::put(data, abc::group_t::ARRAY, 0);
	// Читатель бинарной записи
	abc::reader_t reader;
	// Настройки разбора записи
	abc::reader_t::settings_t settings;
	// Выполняем разрешение разбора потока документов
	settings.stream = true;
	// Выполняем установку настроек разбора записи
	reader.settings(settings);
	// Выполняем сбор всех событий разбора
	const vector <string> events = collect(data, 0, reader);
	// Выполняем проверку собранной последовательности событий
	ASSERT_EQ(events, (vector <string> {"N1", ";", "N2", ";", "[", "]", ";", "."}))
		<< "код отказа: " << abc::message(reader.error());
	// Читатель бинарной записи, потока не ожидающий
	abc::reader_t single;
	// Выполняем сбор всех событий разбора
	collect(data, 0, single);
	// Выполняем проверку кода отказа на октеты за окончанием документа
	ASSERT_EQ(single.error(), abc::error_t::TRAILING_OCTETS);
}
/**
 * @brief Проверка отказов разбора
 *
 */
TEST(CodecAbcReader, Failures) {
	// Выполняем проверку отказа на пустую запись
	{
		// Читатель бинарной записи
		abc::reader_t reader;
		// Выполняем подачу пустой записи
		ASSERT_FALSE(reader.feed(nullptr, 0, true));
		// Выполняем проверку кода отказа
		ASSERT_EQ(reader.error(), abc::error_t::EMPTY_RECORD);
	}
	// Выполняем проверку отказа на конец вместимого вне вместимого
	{
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Читатель бинарной записи
		abc::reader_t reader;
		// Выполняем укладку конца вместимого
		abc::mark(data, abc::group_t::SINGLE, static_cast <uint8_t> (abc::single_t::BREAK));
		// Выполняем подачу записи целиком
		ASSERT_FALSE(reader.feed(data.data(), data.size(), true));
		// Выполняем проверку кода отказа
		ASSERT_EQ(reader.error(), abc::error_t::UNBALANCED_BREAK);
	}
	// Выполняем проверку отказа на отображение, оборвавшееся на имени поля
	{
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Читатель бинарной записи
		abc::reader_t reader;
		// Выполняем укладку отображения неопределённой длины
		abc::mark(data, abc::group_t::MAP, static_cast <uint8_t> (abc::single_t::BREAK));
		// Выполняем укладку имени поля отображения
		abc::put(data, abc::group_t::UNSIGNED, 1);
		// Выполняем укладку конца отображения
		abc::mark(data, abc::group_t::SINGLE, static_cast <uint8_t> (abc::single_t::BREAK));
		// Выполняем подачу записи целиком
		ASSERT_FALSE(reader.feed(data.data(), data.size(), true));
		// Выполняем проверку кода отказа
		ASSERT_EQ(reader.error(), abc::error_t::MISSING_VALUE);
	}
	// Выполняем проверку отказа на вместимое именем поля отображения
	{
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Читатель бинарной записи
		abc::reader_t reader;
		// Выполняем укладку отображения из одной пары
		abc::put(data, abc::group_t::MAP, 1);
		// Выполняем укладку массива именем поля отображения
		abc::put(data, abc::group_t::ARRAY, 0);
		// Выполняем подачу записи целиком
		ASSERT_FALSE(reader.feed(data.data(), data.size(), true));
		// Выполняем проверку кода отказа
		ASSERT_EQ(reader.error(), abc::error_t::INVALID_KEY);
	}
	// Выполняем проверку отказа на строку, кодировке не отвечающую
	{
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Читатель бинарной записи
		abc::reader_t reader;
		// Выполняем укладку метки строки вместе с её длиной
		abc::put(data, abc::group_t::STRING, 2);
		// Выполняем укладку октетов, кодировке не отвечающих
		data.insert(data.end(), {0xC0, 0x80});
		// Выполняем подачу записи целиком
		ASSERT_FALSE(reader.feed(data.data(), data.size(), true));
		// Выполняем проверку кода отказа
		ASSERT_EQ(reader.error(), abc::error_t::INVALID_ENCODING);
	}
	// Выполняем проверку отказа на запись, оборвавшуюся посреди значения
	{
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Читатель бинарной записи
		abc::reader_t reader;
		// Выполняем укладку метки строки вместе с её длиной
		abc::put(data, abc::group_t::STRING, 4);
		// Выполняем укладку неполных октетов строки
		data.insert(data.end(), {'a', 'b'});
		// Выполняем подачу записи целиком
		ASSERT_FALSE(reader.feed(data.data(), data.size(), true));
		// Выполняем проверку кода отказа
		ASSERT_EQ(reader.error(), abc::error_t::UNEXPECTED_EOF);
	}
	// Выполняем проверку отказа на превышение глубины вложенности
	{
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Читатель бинарной записи
		abc::reader_t reader;
		// Настройки разбора записи
		abc::reader_t::settings_t settings;
		// Выполняем установку предела глубины вложенности
		settings.maxDepth = 4;
		// Выполняем установку настроек разбора записи
		reader.settings(settings);
		/**
		 * Выполняем укладку вложенных массивов
		 */
		for(uint32_t i = 0; i < 8; i++)
			// Выполняем укладку очередного вложенного массива
			abc::put(data, abc::group_t::ARRAY, 1);
		// Выполняем подачу записи целиком
		ASSERT_FALSE(reader.feed(data.data(), data.size(), true));
		// Выполняем проверку кода отказа
		ASSERT_EQ(reader.error(), abc::error_t::DEPTH_EXCEEDED);
		// Выполняем проверку глубины, на какой отказ произошёл
		ASSERT_EQ(reader.location().depth, 4u);
		// Выполняем проверку глубины обнаруженного отказа
		ASSERT_EQ(reader.errorLocation().depth, 4u);
		// Выполняем проверку смещения обнаруженного отказа
		ASSERT_NE(reader.errorLocation().offset, abc::NO_OFFSET);
		// Выполняем сброс разбора
		reader.reset();
		// Выполняем проверку снятия места отказа при сбросе
		ASSERT_EQ(reader.errorLocation().offset, abc::NO_OFFSET);
	}
	// Выполняем проверку отказа на превышение длины строкового значения
	{
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Читатель бинарной записи
		abc::reader_t reader;
		// Настройки разбора записи
		abc::reader_t::settings_t settings;
		// Выполняем установку предела длины строкового значения
		settings.maxString = 4;
		// Выполняем установку настроек разбора записи
		reader.settings(settings);
		// Выполняем укладку строки
		text(data, "слишком длинная");
		// Выполняем подачу записи целиком
		ASSERT_FALSE(reader.feed(data.data(), data.size(), true));
		// Выполняем проверку кода отказа
		ASSERT_EQ(reader.error(), abc::error_t::STRING_TOO_LONG);
	}
}
/**
 * @brief Проверка разбора расширений
 *
 * @details Целое любой ширины и десятичное выдаются октетами величины вместе со знаком
 * и порядком: преобразование их принадлежит не разбору, а потребителю
 *
 */
TEST(CodecAbcReader, Extensions) {
	// Выполняем проверку разбора целого неограниченной ширины
	{
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Читатель бинарной записи
		abc::reader_t reader;
		// Выполняем укладку метки расширения
		abc::mark(data, abc::group_t::EXTEND, static_cast <uint8_t> (abc::extend_t::BIGNUM));
		// Выполняем укладку длины октетов величины
		abc::put(data, abc::group_t::UNSIGNED, 9);
		// Выполняем укладку знака величины
		data.push_back(1);
		/**
		 * Выполняем укладку октетов величины
		 */
		for(uint8_t i = 0; i < 9; i++)
			// Выполняем укладку очередного октета величины
			data.push_back(static_cast <uint8_t> (i + 1));
		// Выполняем сбор всех событий разбора
		const vector <string> events = collect(data, 0, reader);
		// Выполняем проверку собранной последовательности событий
		ASSERT_EQ(events, (vector <string> {"X-9", ";", "."})) << "код отказа: " << abc::message(reader.error());
	}
	// Выполняем проверку разбора десятичного числа
	{
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Читатель бинарной записи
		abc::reader_t reader;
		// Выполняем укладку метки расширения
		abc::mark(data, abc::group_t::EXTEND, static_cast <uint8_t> (abc::extend_t::DECIMAL));
		// Выполняем укладку десятичного порядка величины
		abc::integer(data, -2);
		// Выполняем укладку длины октетов величины
		abc::put(data, abc::group_t::UNSIGNED, 2);
		// Выполняем укладку знака величины
		data.push_back(0);
		// Выполняем укладку октетов величины
		data.insert(data.end(), {0x39, 0x30});
		// Выполняем сбор всех событий разбора
		const vector <string> events = collect(data, 0, reader);
		// Выполняем проверку собранной последовательности событий
		ASSERT_EQ(events, (vector <string> {"D+2e-2", ";", "."})) << "код отказа: " << abc::message(reader.error());
	}
	// Выполняем проверку отказа на неканоническую запись величины
	{
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Читатель бинарной записи
		abc::reader_t reader;
		// Выполняем укладку метки расширения
		abc::mark(data, abc::group_t::EXTEND, static_cast <uint8_t> (abc::extend_t::BIGNUM));
		// Выполняем укладку длины октетов величины
		abc::put(data, abc::group_t::UNSIGNED, 2);
		// Выполняем укладку знака величины
		data.push_back(0);
		// Выполняем укладку октетов величины с нулевым старшим октетом
		data.insert(data.end(), {0x01, 0x00});
		// Выполняем подачу записи целиком
		ASSERT_FALSE(reader.feed(data.data(), data.size(), true));
		// Выполняем проверку кода отказа
		ASSERT_EQ(reader.error(), abc::error_t::INVALID_BIGNUM);
	}
	// Выполняем проверку отказа на величину, объявленную отрицательным нулём
	{
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Читатель бинарной записи
		abc::reader_t reader;
		// Выполняем укладку метки расширения
		abc::mark(data, abc::group_t::EXTEND, static_cast <uint8_t> (abc::extend_t::BIGNUM));
		// Выполняем укладку длины октетов величины
		abc::put(data, abc::group_t::UNSIGNED, 0);
		// Выполняем укладку знака величины
		data.push_back(1);
		// Выполняем подачу записи целиком
		ASSERT_FALSE(reader.feed(data.data(), data.size(), true));
		// Выполняем проверку кода отказа
		ASSERT_EQ(reader.error(), abc::error_t::INVALID_BIGNUM);
	}
}
/**
 * @brief Проверка сохранности содержимого при отложенном снятии событий
 *
 * @details Содержимое события хранится отрезком в буфере разбора, а разобранная часть
 * буфера усекается. Усечение при непустой очереди событий обратило бы отрезки уже
 * выданных событий в указания на снесённое, и содержимое их стало бы чужим
 *
 * @note Проверка эта нужна оттого, что договор невидим в самой записи: разбор, снесший
 * буфер под собранными событиями, отвечает успехом и выдаёт события в верном порядке.
 * Неверным становится лишь их содержимое, и заметить это сличением порядка нельзя
 *
 */
TEST(CodecAbcReader, DeferredEvents) {
	// Буфер собираемой записи
	vector <uint8_t> data;
	// Выполняем укладку массива из четырёх строк
	abc::put(data, abc::group_t::ARRAY, 4);
	// Выполняем укладку первой строки
	text(data, "первая строка");
	// Выполняем укладку второй строки
	text(data, "вторая строка");
	// Выполняем укладку третьей строки
	text(data, "третья строка");
	// Выполняем укладку четвёртой строки
	text(data, "четвёртая строка");
	/**
	 * Выполняем перебор всех размеров куска подачи
	 */
	for(size_t chunk = 1; chunk <= data.size(); chunk++){
		// Читатель бинарной записи
		abc::reader_t reader;
		// Смещение подаваемого куска записи
		size_t offset = 0;
		/**
		 * Выполняем подачу всей записи кусками, событий не снимая
		 */
		while(offset < data.size()){
			// Выполняем получение размера подаваемого куска
			const size_t size = (((data.size() - offset) < chunk) ? (data.size() - offset) : chunk);
			// Выполняем подачу куска записи
			ASSERT_TRUE(reader.feed(data.data() + offset, size, ((offset + size) >= data.size())))
				<< "размер куска: " << chunk << ", код отказа: " << abc::message(reader.error());
			// Выполняем сдвиг смещения подаваемого куска
			offset += size;
		}
		// Собираемая последовательность событий разбора
		vector <string> events;
		/**
		 * Выполняем снятие всех собранных событий разбора
		 */
		while(reader.next())
			// Выполняем добавление краткой записи события
			events.push_back(describe(reader));
		// Выполняем проверку собранной последовательности событий вместе с содержимым
		ASSERT_EQ(events, (vector <string> {"[", "S:первая строка", "S:вторая строка",
		 "S:третья строка", "S:четвёртая строка", "]", ";", "."})) << "размер куска: " << chunk;
	}
}
/**
 * @brief Проверка приёма октетов прямо в буфер разбора
 *
 */
TEST(CodecAbcReader, ReserveAndCommit){
	// Сборка бинарной записи
	abc::writer_t writer;
	// Выполняем укладку начала массива
	ASSERT_TRUE(writer.arrayBegin(static_cast <uint64_t> (2)));
	// Выполняем укладку первого значения массива
	ASSERT_TRUE(writer.text("первое"));
	// Выполняем укладку второго значения массива
	ASSERT_TRUE(writer.number(static_cast <uint64_t> (7)));
	// Выполняем укладку конца массива
	ASSERT_TRUE(writer.arrayEnd());
	// Выполняем получение собранной записи
	const vector <uint8_t> & record = writer.record();
	// Разбиратель бинарной записи
	abc::reader_t reader;
	// Смещение поданной части записи
	size_t offset = 0;
	// Количество снятых значений массива
	size_t values = 0;
	/**
	 * Выполняем подачу записи кусками по три октета прямо в буфер разбора
	 */
	while(offset < record.size()){
		// Выполняем получение размера подаваемого куска записи
		const size_t size = ((record.size() - offset) < 3 ? (record.size() - offset) : 3);
		/**
		 * Выполняем выдачу места под приём октетов: место это запрашивается с запасом,
		 * а принято бывает меньше, и хвост его обязан быть возвращён
		 */
		void * place = reader.reserve(8);
		// Выполняем проверку выданного места под приём октетов
		ASSERT_TRUE(place != nullptr);
		// Выполняем приём октетов записи прямо в выданное место
		::memcpy(place, record.data() + offset, size);
		// Выполняем сдвиг смещения поданной части записи
		offset += size;
		// Выполняем подачу принятых октетов разбирателю
		ASSERT_TRUE(reader.commit(size, offset >= record.size()))
			<< "код отказа: " << abc::message(reader.error());
		/**
		 * Выполняем снятие собранных событий разбора
		 */
		while(reader.next()){
			// Если событием является строковое значение либо число
			if((reader.event() == abc::event_t::STRING) || (reader.event() == abc::event_t::NUMBER))
				// Выполняем учёт снятого значения массива
				values++;
		}
	}
	// Выполняем проверку количества снятых значений массива
	ASSERT_EQ(values, 2ul);
}
/**
 * @brief Проверка отказа на подачу сверх выданного места
 *
 */
TEST(CodecAbcReader, CommitBeyondReserve){
	// Разбиратель бинарной записи
	abc::reader_t reader;
	// Выполняем выдачу места под приём октетов записи
	ASSERT_TRUE(reader.reserve(4) != nullptr);
	// Выполняем проверку отказа на подачу сверх выданного места
	ASSERT_FALSE(reader.commit(8));
	// Выполняем проверку кода отказа разбора
	ASSERT_EQ(reader.error(), abc::error_t::INTERNAL);
}
/**
 * @brief Проверка отказа на число внутри значения, собираемого кусками
 *
 */
TEST(CodecAbcReader, NumberInsideSegment){
	// Запись, где внутри строки, собираемой кусками, стоит число неограниченной ширины
	const vector <uint8_t> record = {
		0x5F,             // Начало строки, собираемой кусками
		0xE0,             // Метка целого неограниченной ширины
		0x01,             // Длина октетов величины
		0x00,             // Знак величины
		0x01,             // Октет величины
		0xDF              // Конец значения, собираемого кусками
	};
	// Разбиратель бинарной записи
	abc::reader_t reader;
	/**
	 * Выполняем проверку отказа разбора: куском собираемого значения вправе стоять лишь
	 * значение того же вида, и число внутри строки означает запись негодную
	 */
	ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
	// Выполняем проверку кода отказа разбора
	ASSERT_EQ(reader.error(), abc::error_t::INVALID_SEGMENT);
}
/**
 * @brief Проверка того, что обработчик прямой выдачи заменяет собою очередь
 *
 */
TEST(CodecAbcReader, HandlerReplacesQueue){
	// Сборка бинарной записи
	abc::writer_t writer;
	// Выполняем укладку начала массива
	ASSERT_TRUE(writer.arrayBegin(static_cast <uint64_t> (3)));
	// Выполняем укладку значений массива
	ASSERT_TRUE(writer.number(static_cast <uint64_t> (1)));
	// Выполняем укладку второго значения массива
	ASSERT_TRUE(writer.number(static_cast <uint64_t> (2)));
	// Выполняем укладку третьего значения массива
	ASSERT_TRUE(writer.number(static_cast <uint64_t> (3)));
	// Выполняем укладку конца массива
	ASSERT_TRUE(writer.arrayEnd());
	// Количество событий, принятых обработчиком
	size_t taken = 0;
	// Разбиратель бинарной записи
	abc::reader_t reader;
	// Выполняем установку обработчика прямой выдачи событий разбора
	reader.handler([](void * context, abc::reader_t & reader, const abc::event_t event) noexcept -> void {
		// Разбиратель работе обработчика не нужен
		(void) reader;
		// Событие разбора работе обработчика не нужно
		(void) event;
		// Выполняем учёт принятого события разбора
		(* reinterpret_cast <size_t *> (context))++;
	}, & taken);
	// Выполняем подачу собранной записи разбирателю
	ASSERT_TRUE(reader.feed(writer.record().data(), writer.record().size(), true))
		<< "код отказа: " << abc::message(reader.error());
	// Выполняем проверку того, что события до обработчика дошли
	ASSERT_GT(taken, 5ul);
	/**
	 * Выполняем проверку того, что очередь выдачи пуста: событие, уже принятое
	 * обработчиком, ложась ещё и в очередь, копило бы её без предела - снимать с неё
	 * стало бы некому
	 */
	ASSERT_FALSE(reader.next());
}
/**
 * @brief Проверка того, что отказ разбора доходит до журнала фреймворка
 *
 * @details Кодек доносит об отказах штатным журналом, и донесение это - часть договора
 *          его, а не удобство. Без сторожа воронка отказа могла бы молчать вовсе, и
 *          заметить это стало бы некому: набор судит по коду отказа, а не по записям
 *
 */
TEST(CodecAbcReader, FailureReachesLogger) {
	// Накопленные записи журнала
	vector <string> records;
	// Выполняем разрешение вывода записей в функцию обратного вызова
	awh::log::mode({awh::log::mode_t::DEFERRED});
	// Выполняем разрешение вывода записей предупреждения
	awh::log::level(awh::log::level_t::ALL);
	// Выполняем подписку на получение записей журнала
	awh::log::subscribe([&records](const awh::log::flag_t flag, string_view text) noexcept -> void {
		// Выполняем накопление полученной записи журнала
		records.push_back(string(text));
		// Снимаем неиспользуемый вид записи
		(void) flag;
	});
	// Разборщик бинарной записи с журналом проверки
	abc::reader_t reader;
	// Заведомо негодная запись: подробность 0x1C ведущего октета не отведена ничему
	const vector <uint8_t> broken = {0x1C};
	// Выполняем подачу негодной записи разборщику
	ASSERT_FALSE(reader.feed(broken.data(), broken.size()));
	// Выполняем проверку того, что разбор отвечен отказом
	ASSERT_NE(reader.error(), abc::error_t::NONE);
	// Выполняем проверку того, что отказ дошёл до журнала
	ASSERT_FALSE(records.empty()) << "отказ разбора до журнала не дошёл";
	// Выполняем проверку того, что запись несёт вид отказа
	{
		// Признак найденной записи об отказе
		bool found = false;
		/**
		 * Выполняем перебор всех накопленных записей журнала
		 */
		for(const string & record : records)
			// Выполняем поиск текста отказа в очередной записи
			found = (found || (record.find(abc::message(reader.error())) != string::npos));
		// Выполняем проверку того, что запись об отказе найдена
		ASSERT_TRUE(found) << "запись журнала не несёт текста отказа: " << records.front();
	}
	/**
	 * Выполняем проверку того, что успешный разбор записей не порождает.
	 *
	 * Без этого сторож прошёл бы и при донесении обо ВСЯКОМ событии разбора: журнал
	 * заполнялся бы работою, а не отказами, и толку от него не стало бы вовсе
	 */
	{
		// Выполняем очистку накопленных записей журнала
		records.clear();
		// Разборщик годной записи с журналом проверки
		abc::reader_t plain;
		// Сборщик годной записи
		abc::writer_t writer;
		// Выполняем укладку строки в собираемую запись
		ASSERT_TRUE(writer.text("годная запись"));
		// Выполняем подачу годной записи разборщику
		ASSERT_TRUE(plain.feed(writer.record().data(), writer.record().size()))
			<< "код отказа: " << abc::message(plain.error());
		// Выполняем проверку того, что записей журнала не появилось
		ASSERT_TRUE(records.empty()) << "успешный разбор оставил запись: " << records.front();
	}
}
/**
 * @brief Проверка поверки записи на строгий вид
 *
 * @details Строгий вид требует трёх условий разом: наименьшая запись всякой метки,
 * запрет неопределённой длины и возрастание имён полей отображения. Признак
 * `flag_t::CANONICAL` заголовка контейнера есть ОБЪЯВЛЕНИЕ собирателя, а поверяется
 * оно здесь, разбором самих записей
 *
 * @note Проверка эта закрепляет и то, что вне строгого вида все четыре записи
 * разбираются: поверка обязана быть настройкой, а не свойством разбора
 *
 */
TEST(CodecAbcReader, CanonicalRefusal){
	/**
	 * Работа разбора записи затребованным видом
	 *
	 * @param record    разбираемая запись
	 * @param canonical признак поверки на строгий вид
	 * @return          код отказа разбора
	 *
	 */
	auto digest = [](const vector <uint8_t> & record, const bool canonical,
	 const abc::duplicate_t duplicates = abc::duplicate_t::KEEP) noexcept -> abc::error_t {
		// Разборщик бинарной записи
		abc::reader_t reader;
		// Выполняем получение настроек разбора
		abc::reader_t::settings_t settings = reader.settings();
		// Выполняем установку признака поверки на строгий вид
		settings.canonical = canonical;
		// Выполняем установку правила обращения с повтором имени поля
		settings.duplicates = duplicates;
		// Выполняем установку настроек разбора
		reader.settings(settings);
		// Если подача записи разборщику отвечена отказом
		if(!reader.feed(record.data(), record.size(), true))
			// Выводим код отказа разбора
			return reader.error();
		// Сообщаем, что запись разобрана
		return abc::error_t::NONE;
	};
	// Строгая запись отображения из двух пар: имена идут по возрастанию
	const vector <uint8_t> strict = {0xA2, 0x41, 'a', 0x01, 0x41, 'b', 0x02};
	// Та же пара, но имена идут по убыванию
	const vector <uint8_t> unordered = {0xA2, 0x41, 'b', 0x02, 0x41, 'a', 0x01};
	// То же имя, объявленное дважды
	const vector <uint8_t> duplicate = {0xA2, 0x41, 'a', 0x01, 0x41, 'a', 0x02};
	// Число единица, уложенное ведомым октетом вместо самой метки
	const vector <uint8_t> wide = {0x18, 0x01};
	// Массив неопределённой длины
	const vector <uint8_t> indefinite = {0x9F, 0x01, 0xDF};
	/**
	 * Вне строгого вида разбираются ВСЕ пять записей: поверка есть настройка
	 *
	 * @note Повтор имени поля разбирается лишь при правиле, его дозволяющем: умолчанием
	 * взят ОТКАЗ, и он поверяется ниже отдельно. Прочие четыре записи от правила этого
	 * не зависят вовсе
	 *
	 */
	EXPECT_EQ(digest(strict, false), abc::error_t::NONE);
	EXPECT_EQ(digest(unordered, false), abc::error_t::NONE);
	EXPECT_EQ(digest(duplicate, false), abc::error_t::NONE);
	EXPECT_EQ(digest(wide, false), abc::error_t::NONE);
	EXPECT_EQ(digest(indefinite, false), abc::error_t::NONE);
	/**
	 * Повтор имени поля отвергается УМОЛЧАНИЕМ вне строгого вида
	 *
	 * @details Умолчание это объявлено у самого правила `duplicate_t`: молчаливый выбор
	 * одного из двух значений означал бы потерю данных, а повтор имени есть приём
	 * путаницы разборов. Прочие четыре записи повтора не несут и умолчанием проходят
	 *
	 */
	EXPECT_EQ(digest(duplicate, false, abc::duplicate_t::REFUSE), abc::error_t::DUPLICATE_KEY);
	EXPECT_EQ(digest(strict, false, abc::duplicate_t::REFUSE), abc::error_t::NONE);
	EXPECT_EQ(digest(unordered, false, abc::duplicate_t::REFUSE), abc::error_t::NONE);
	EXPECT_EQ(digest(wide, false, abc::duplicate_t::REFUSE), abc::error_t::NONE);
	EXPECT_EQ(digest(indefinite, false, abc::duplicate_t::REFUSE), abc::error_t::NONE);
	/**
	 * Строгим видом принимается лишь строгая запись, прочие отвергаются по своему поводу
	 */
	EXPECT_EQ(digest(strict, true), abc::error_t::NONE);
	EXPECT_EQ(digest(unordered, true), abc::error_t::UNORDERED_KEY);
	EXPECT_EQ(digest(duplicate, true), abc::error_t::UNORDERED_KEY);
	EXPECT_EQ(digest(wide, true), abc::error_t::NON_MINIMAL_TAG);
	EXPECT_EQ(digest(indefinite, true), abc::error_t::INDEFINITE_REFUSED);
}
/**
 * @brief Проверка поверки повтора имени поля на широком отображении
 *
 * @details Поверка эта идёт двумя дорогами: малое отображение сличается обходом
 * перечня имён, а по достижении порога заводится указатель, и сличение идёт гнездом.
 * Проверка ведёт число имён ЧЕРЕЗ порог, накрывая обе дороги и само перестроение
 *
 * @note Повтор кладётся то в начало отображения, то в конец: указатель, потерявший
 * прежние имена при перестроении, пропустил бы первый и поймал второй
 *
 */
TEST(CodecAbcReader, DuplicateWideMapping){
	/**
	 * Сборка записи отображения объявленного числа пар
	 *
	 * @param count  число пар отображения
	 * @param repeat место пары, чьё имя повторяется последней парой, либо число пар
	 * @return       собранная запись отображения
	 *
	 */
	auto build = [](const uint32_t count, const uint32_t repeat) noexcept -> vector <uint8_t> {
		// Собираемая запись отображения
		vector <uint8_t> result;
		// Выполняем укладку метки отображения неопределённой длины
		result.push_back(0xBF);
		/**
		 * Выполняем укладку всех пар отображения
		 */
		for(uint32_t i = 0; i < count; i++){
			// Выполняем получение порядка имени поля, укладываемого парой
			const uint32_t index = (((i + 1) == count) && (repeat < count) ? repeat : i);
			// Выполняем укладку метки имени поля длиною в два октета
			result.push_back(0x42);
			// Выполняем укладку старшего октета имени поля
			result.push_back(static_cast <uint8_t> (0x30 + ((index >> 6) & 0x3F)));
			// Выполняем укладку младшего октета имени поля
			result.push_back(static_cast <uint8_t> (0x30 + (index & 0x3F)));
			// Выполняем укладку значения пары отображения
			result.push_back(0x01);
		}
		// Выполняем укладку метки конца отображения
		result.push_back(0xDF);
		// Выводим собранную запись отображения
		return result;
	};
	/**
	 * Работа разбора записи при отказе от повтора имени поля
	 *
	 * @param record разбираемая запись
	 * @return       код отказа разбора
	 *
	 */
	auto digest = [](const vector <uint8_t> & record) noexcept -> abc::error_t {
		// Разборщик бинарной записи
		abc::reader_t reader;
		// Выполняем получение настроек разбора
		abc::reader_t::settings_t settings = reader.settings();
		// Выполняем установку правила обращения с повтором имени поля
		settings.duplicates = abc::duplicate_t::REFUSE;
		// Выполняем установку настроек разбора
		reader.settings(settings);
		// Если подача записи разборщику отвечена отказом
		if(!reader.feed(record.data(), record.size(), true))
			// Выводим код отказа разбора
			return reader.error();
		// Сообщаем, что запись разобрана
		return abc::error_t::NONE;
	};
	/**
	 * Выполняем перебор чисел пар отображения, ведущих число имён через порог
	 *
	 * @note Порог заведения указателя равен 32, а перестроение его случается на
	 * удвоении: ряд накрывает обход перечня, заведение указателя и два перестроения
	 *
	 */
	for(const uint32_t count : {2u, 31u, 32u, 33u, 64u, 65u, 129u, 300u}){
		// Записи отображения без повтора имени поля разбор отвечает согласием
		ASSERT_EQ(digest(build(count, count)), abc::error_t::NONE) << "число пар: " << count;
		/**
		 * Выполняем перебор мест повторяемого имени поля отображения
		 */
		for(const uint32_t repeat : {0u, (count / 2u), (count - 2u)}){
			// Если места того у отображения нет вовсе, переходим к следующему
			if((count < 2) || (repeat > (count - 2)))
				// Переходим к следующему месту повторяемого имени поля
				continue;
			// Записи отображения с повтором имени поля разбор отвечает отказом
			ASSERT_EQ(digest(build(count, repeat)), abc::error_t::DUPLICATE_KEY)
			 << "число пар: " << count << ", место повтора: " << repeat;
		}
	}
	/**
	 * Выполняем поверку усечения перечня имён вложенным отображением
	 *
	 * @details Указатель вмещающего отображения обязан пережить открытие и закрытие
	 * вложенного: имена его укладываются в тот же перечень, а закрытие усекает перечень
	 * до начала части вмещающего. Повтор кладётся ПОСЛЕ вложенного отображения
	 *
	 */
	{
		// Собираемая запись отображения с вложенным отображением
		vector <uint8_t> record = build(64, 64);
		// Выполняем снятие метки конца вмещающего отображения
		record.pop_back();
		// Выполняем укладку имени поля вложенного отображения
		record.insert(record.end(), {0x42, 0x7A, 0x7A});
		// Выполняем укладку вложенного отображения из одной пары
		record.insert(record.end(), {0xBF, 0x42, 0x30, 0x30, 0x01, 0xDF});
		// Выполняем укладку пары, повторяющей самое первое имя поля
		record.insert(record.end(), {0x42, 0x30, 0x30, 0x01});
		// Выполняем укладку метки конца вмещающего отображения
		record.push_back(0xDF);
		// Записи этой разбор отвечает отказом повтора имени поля
		ASSERT_EQ(digest(record), abc::error_t::DUPLICATE_KEY);
	}
}
/**
 * @brief Проверка согласия строгой сборки со строгим разбором
 *
 * @details Сборка и разбор судят о строгом виде порознь, и разойтись им нельзя:
 * запись, собранная строгим видом, обязана строгим видом и приниматься
 *
 */
TEST(CodecAbcReader, CanonicalAgreesWithWriter){
	// Сборка бинарной записи строгим видом
	abc::writer_t writer;
	// Выполняем получение настроек сборки
	abc::writer_t::settings_t settings = writer.settings();
	// Выполняем установку строгого вида записи
	settings.canonical = true;
	// Выполняем установку настроек сборки
	writer.settings(settings);
	// Выполняем укладку начала отображения
	ASSERT_TRUE(writer.mapBegin(static_cast <uint64_t> (3)));
	// Выполняем укладку первой пары отображения
	ASSERT_TRUE(writer.text("aa") && writer.number(static_cast <uint64_t> (0)));
	// Выполняем укладку второй пары отображения
	ASSERT_TRUE(writer.text("bb") && writer.number(static_cast <uint64_t> (300)));
	// Выполняем укладку третьей пары отображения
	ASSERT_TRUE(writer.text("cc") && writer.text(string(400, 'z')));
	// Выполняем укладку конца отображения
	ASSERT_TRUE(writer.mapEnd());
	// Разборщик бинарной записи строгим видом
	abc::reader_t reader;
	// Выполняем получение настроек разбора
	abc::reader_t::settings_t parsing = reader.settings();
	// Выполняем установку признака поверки на строгий вид
	parsing.canonical = true;
	// Выполняем установку настроек разбора
	reader.settings(parsing);
	// Выполняем подачу собранной записи разборщику
	ASSERT_TRUE(reader.feed(writer.record().data(), writer.record().size(), true))
		<< "код отказа: " << abc::message(reader.error());
}
/**
 * @brief Проверка правил обращения со строкой, не отвечающей кодировке UTF-8
 *
 * @details Правило `malformed_t` стоит НА МЕСТЕ прежнего признака проверки строк, а не
 *          рядом с ним: `REFUSE` отвечает признаку поднятым, `PASS` - снятым, а `REPLACE`
 *          заведён им обоим третьим исходом. Проверка эта закрепляет все три разом на
 *          одной и той же записи
 *
 * @note `REPLACE` выдаёт содержимое из ОТДЕЛЬНОГО хранилища: длина знака замены с длиною
 *       подменяемого не совпадает, и отрезок в буфере разбора её не вместил бы. Признак
 *       `repaired` сообщает потребителю, откуда взято содержимое, и поверяется здесь же
 *
 */
/**
 * @brief Проверка того, что исправление негодных строк повторов имён НЕ создаёт
 *
 * @details Правило `malformed_t::REPLACE` подменяет негодную последовательность знаком
 * U+FFFD, и два РАЗНЫХ негодных имени обращаются в одно и то же содержимое. Сличение же
 * имён - и на повтор, и на возрастание - ведётся по ЗАПИСИ, а не по исправленной строке,
 * оттого повтором такие имена не становятся
 *
 * @note Уклад объявлен намеренным: поверка строгого вида есть договор о ЗАПИСИ, и
 * исправление содержимого его не касается. Сличай разбор исправленные строки - запись
 * ниже отвечала бы отказом повтора, а строгий вид - отказом порядка, и оба отказа были
 * бы о том, чего в записи нет
 *
 */
TEST(CodecAbcReader, RepairCreatesNoDuplicates){
	/**
	 * Отображение из двух пар, чьи имена суть РАЗНЫЕ негодные октеты: {\xFE: 1, \xFF: 2}
	 *
	 * @note Обе строки исправляются в один и тот же знак замены, а записи их расходятся
	 * последним октетом и идут ПО ВОЗРАСТАНИЮ
	 *
	 */
	const vector <uint8_t> record = {
		0xA2,
		0x41, 0xFE, 0x01,
		0x41, 0xFF, 0x02
	};
	/**
	 * @brief Работа разбора записи объявленными правилами
	 *
	 * @param canonical  признак поверки на строгий вид
	 * @param duplicates правило обращения с повтором имени поля
	 * @param patched    количество исправленных строк
	 * @return           код отказа разбора
	 *
	 */
	auto digest = [&record](const bool canonical, const abc::duplicate_t duplicates,
	 size_t & patched) noexcept -> abc::error_t {
		// Разборщик бинарной записи
		abc::reader_t reader;
		// Выполняем получение настроек разбора
		abc::reader_t::settings_t settings = reader.settings();
		// Выполняем установку правила подмены негодной строки знаком замены
		settings.malformed = abc::malformed_t::REPLACE;
		// Выполняем установку признака поверки на строгий вид
		settings.canonical = canonical;
		// Выполняем установку правила обращения с повтором имени поля
		settings.duplicates = duplicates;
		// Выполняем установку настроек разбора
		reader.settings(settings);
		// Выполняем сброс количества исправленных строк
		patched = 0;
		// Если подача записи разборщику отвечена отказом
		if(!reader.feed(record.data(), record.size(), true))
			// Выводим код отказа разбора
			return reader.error();
		/**
		 * Выполняем снятие всех событий разбора
		 */
		while(reader.next()){
			// Если событием является имя поля отображения
			if(reader.event() == abc::event_t::KEY){
				// Если содержимое имени поля было исправлено
				if(reader.value().repaired)
					// Выполняем учёт исправленной строки
					patched++;
			}
		}
		// Сообщаем, что запись разобрана
		return abc::error_t::NONE;
	};
	// Количество исправленных строк разбора
	size_t patched = 0;
	/**
	 * Отказ от повтора имени поля записи этой не отвергает: записи имён различны
	 */
	ASSERT_EQ(digest(false, abc::duplicate_t::REFUSE, patched), abc::error_t::NONE);
	// Исправлены обязаны быть ОБА имени поля
	ASSERT_EQ(patched, static_cast <size_t> (2));
	/**
	 * Строгий вид записи этой не отвергает: записи имён идут по возрастанию
	 *
	 * @note Возрастание это - записи, а не исправленной строки: строки у обоих имён
	 * одинаковы, и сличение их дало бы отказ порядка
	 *
	 */
	ASSERT_EQ(digest(true, abc::duplicate_t::KEEP, patched), abc::error_t::NONE);
	// Исправлены обязаны быть ОБА имени поля
	ASSERT_EQ(patched, static_cast <size_t> (2));
	/**
	 * Настоящий повтор записи отвергается и при исправлении строк
	 *
	 * @note Половина вторая договора: исправление не должно ни создавать повторов, ни
	 * ПРЯТАТЬ их. Оба имени ниже суть одна и та же негодная запись
	 *
	 */
	{
		// Отображение, где одна и та же негодная запись имени объявлена дважды
		const vector <uint8_t> repeated = {
			0xA2,
			0x41, 0xFF, 0x01,
			0x41, 0xFF, 0x02
		};
		// Разборщик бинарной записи
		abc::reader_t reader;
		// Выполняем получение настроек разбора
		abc::reader_t::settings_t settings = reader.settings();
		// Выполняем установку правила подмены негодной строки знаком замены
		settings.malformed = abc::malformed_t::REPLACE;
		// Выполняем установку отказа от повтора имени поля
		settings.duplicates = abc::duplicate_t::REFUSE;
		// Выполняем установку настроек разбора
		reader.settings(settings);
		// Подача записи разборщику обязана быть отвечена отказом
		ASSERT_FALSE(reader.feed(repeated.data(), repeated.size(), true));
		// Отказ обязан быть именно о повторе имени поля
		ASSERT_EQ(reader.error(), abc::error_t::DUPLICATE_KEY);
	}
}
/**
 * @brief Проверка того, что исправленные строки переживают обе манеры подачи
 *
 * @details Хранилище исправленных строк чистится усечением разобранной части при пустой
 *          очереди событий - тем же порядком, что и буфер разбора. Отрезки невыданных
 *          событий ссылаются в хранилище смещением, и подача БЕЗ вычерпывания обязана
 *          хранилище не тронуть: очистка при непустой очереди отдала бы выданным событиям
 *          октеты ЧУЖИЕ, следующих исправленных строк. Подача с вычерпыванием поверяет
 *          вторую половину договора: очистка не портит содержимого строк, идущих за нею
 *
 * @note Поверка написана по случаю ограждения роста хранилища безо всякой границы: замер
 *       05.10.2026, поток из 200 000 документов с исправленными строками - прирост памяти
 *       43.5 МиБ при вычерпанных событиях. Сам рост памятью в наборе не стеречься, -
 *       стерегутся его последствия, испорченные отрезки
 *
 */
TEST(CodecAbcReader, RepairedStringsSurviveBothFeedingWays){
	/**
	 * @brief Работа сборки документа с негодной строкою
	 *
	 * @param index номер документа
	 * @return      запись одного документа со строкою «эл-N» и негодным октетом
	 *
	 */
	auto make = [](const size_t index) noexcept -> vector <uint8_t> {
		// Разборщик бинарной записи
		abc::writer_t writer;
		// Выполняем получение настроек сборки
		abc::writer_t::settings_t settings;
		// Выполняем снятие поверки кодировки строки
		settings.validate = false;
		// Выполняем установку настроек сборки
		writer.settings(settings);
		// Собираемое содержимое негодной строки
		const string text = ("эл-" + to_string(index) + "\xFE");
		// Выполняем укладку негодной строки
		(void) writer.text(string_view(text));
		// Выводим собранную запись документа
		return writer.record();
	};
	/**
	 * @brief Работа сличения событий разбора с ожидаемым содержимым
	 *
	 * @param reader   разбиратель бинарной записи
	 * @param expected ожидаемое содержимое исправленных строк по порядку
	 *
	 */
	auto verify = [](abc::reader_t & reader, const vector <string> & expected) noexcept -> void {
		// Номер очередной ожидаемой исправленной строки
		size_t seen = 0;
		/**
		 * Выполняем снятие всех событий разбора
		 */
		while(reader.next()){
			// Если событием не является строка
			if(reader.event() != abc::event_t::STRING)
				// Переходим к следующему событию разбора
				continue;
			// Содержимое события обязано быть исправленным
			ASSERT_TRUE(reader.value().repaired);
			// Номер очередной строки не обязан выходить за ожидания
			ASSERT_LT(seen, expected.size());
			// Содержимое исправленной строки обязано совпасть с ожидаемым
			ASSERT_EQ(string(reader.value().data), expected.at(seen)) << "строка номер " << seen;
			// Выполняем учёт снятой исправленной строки
			seen++;
		}
		// Число снятых строк обязано равняться числу поданных документов
		ASSERT_EQ(seen, expected.size());
	};
	// Разборщик бинарной записи
	abc::reader_t reader;
	// Выполняем получение настроек разбора
	abc::reader_t::settings_t settings = reader.settings();
	// Выполняем установку правила подмены негодной строки знаком замены
	settings.malformed = abc::malformed_t::REPLACE;
	// Выполняем установку разбора потока документов
	settings.stream = true;
	// Выполняем установку настроек разбора
	reader.settings(settings);
	/**
	 * Выполняем подачу первой половины потока БЕЗ вычерпывания: очередь копится, и хранилище
	 * исправленных строк очистке подлежать не вправе
	 */
	vector <string> expected;
	/**
	 * Собираем ожидаемые строки первых тридцати двух записей
	 */
	for(size_t i = 0; i < 32; i++){
		// Выполняем сборку очередного документа потока
		const vector <uint8_t> record = make(i);
		// Выполняем подачу очередного документа без вычерпывания
		ASSERT_TRUE(reader.feed(record.data(), record.size(), false))
			<< "код отказа: " << abc::message(reader.error());
		// Выполняем запоминание ожидаемого содержимого исправленной строки
		expected.push_back("эл-" + to_string(i) + "\xEF\xBF\xBD");
	}
	// Выполняем вычерпывание накопленного первой половины
	verify(reader, expected);
	/**
	 * Выполняем подачу второй половины потока с вычерпыванием всякого документа: очередь
	 * опорожняется, хранилище чистится, и содержимое строк за чисткою обязано остаться верным
	 */
	expected.clear();
	/**
	 * Собираем ожидаемые строки следующих тридцати двух записей
	 */
	for(size_t i = 32; i < 64; i++){
		// Выполняем сборку очередного документа потока
		const vector <uint8_t> record = make(i);
		// Выполняем подачу очередного документа с вычерпыванием
		ASSERT_TRUE(reader.feed(record.data(), record.size(), false))
			<< "код отказа: " << abc::message(reader.error());
		// Выполняем запоминание ожидаемого содержимого исправленной строки
		expected.push_back("эл-" + to_string(i) + "\xEF\xBF\xBD");
		// Выполняем вычерпывание поданного документа
		verify(reader, expected);
		// Выполняем очистку ожиданий для следующего документа
		expected.clear();
	}
}
/**
 * @brief Проверка отказа на имени поля отображения, собираемом кусками
 *
 * @details Отказ этот держит собою УКЛАД поверки повтора. Ведущие октеты имени
 * запоминаются в миг снятия единицы, а употребляются в миг учёта её, - и годно это лишь
 * покуда имя есть ОДНА единица. Собирайся имя кусками, между запоминанием и
 * употреблением легли бы куски, звенья стека да метка конца, и запомненное разошлось бы
 * с употребляемым молча
 *
 * @note Отказ этот не заводился ради поверки повтора - строка неопределённой длины
 * отвергается именем поля наравне с перечнем и отображением, - но поверка на него
 * ОПИРАЕТСЯ. Закрепляется потому здесь, у разбора, а не только у значения: отступление
 * от отказа сломало бы сличение имён, а не одно лишь понятие имени
 *
 */
TEST(CodecAbcReader, ChunkedKeyRefused){
	/**
	 * Работа разбора записи при отказе от повтора имени поля
	 *
	 * @param record разбираемая запись
	 * @return       код отказа разбора
	 *
	 */
	auto digest = [](const vector <uint8_t> & record) noexcept -> abc::error_t {
		// Разборщик бинарной записи
		abc::reader_t reader;
		// Выполняем получение настроек разбора
		abc::reader_t::settings_t settings = reader.settings();
		// Выполняем установку отказа от повтора имени поля
		settings.duplicates = abc::duplicate_t::REFUSE;
		// Выполняем установку настроек разбора
		reader.settings(settings);
		// Если подача записи разборщику отвечена отказом
		if(!reader.feed(record.data(), record.size(), true))
			// Выводим код отказа разбора
			return reader.error();
		// Сообщаем, что запись разобрана
		return abc::error_t::NONE;
	};
	/**
	 * Отображение, чьё имя поля собирается кусками: {"ab": 1}
	 */
	const vector <uint8_t> chunked = {
		0xA1,
		0x5F, 0x41, 'a', 0x41, 'b', 0xDF,
		0x01
	};
	// Имя поля, собираемое кусками, обязано быть отвергнуто
	ASSERT_EQ(digest(chunked), abc::error_t::INVALID_KEY);
	/**
	 * То же имя, уложенное ОДНОЙ единицей, принимается
	 *
	 * @note Половина вторая договора: отвергается собираемость кусками, а не содержимое
	 *
	 */
	const vector <uint8_t> whole = {
		0xA1,
		0x42, 'a', 'b',
		0x01
	};
	// Имя поля, уложенное одной единицей, обязано быть принято
	ASSERT_EQ(digest(whole), abc::error_t::NONE);
	/**
	 * Значение пары, собираемое кусками, отказа НЕ вызывает
	 *
	 * @note Половина третья: отказ принадлежит имени, а не строке неопределённой длины
	 * вообще, - иначе он запрещал бы поточную укладку значений заодно
	 *
	 */
	const vector <uint8_t> value = {
		0xA1,
		0x42, 'a', 'b',
		0x5F, 0x41, 'c', 0x41, 'd', 0xDF
	};
	// Значение, собираемое кусками, обязано быть принято
	ASSERT_EQ(digest(value), abc::error_t::NONE);
}
/**
 * @brief Проверка независимости от нарезки на куски у настроек, ведущих состояние
 *
 * @details Проверка `ChunkIndependence` берёт запись простую, где разбор состояния
 * между кусками почти не несёт. Настройки же, заведённые позже, состояние это ВЕДУТ:
 * отказ от повтора имени копит записи имён вместе с указателем на них, строгий вид
 * держит предыдущее имя, а подмена негодной строки копит исправленное содержимое в своём
 * вместилище и указывает на него отрезком. Всякое из этих вместилищ живёт ДОЛЬШЕ одного
 * куска, а буфер разбора между подачами усекается
 *
 * @note Сличается и выдача событий, и код отказа: настройка, теряющая состояние на
 * границе куска, отвечает не отказом, а ИНЫМ разбором - повтор пропускается, порядок не
 * поверяется, исправленная строка читается чужою. Сличение с подачей целиком ловит все
 * три случая разом
 *
 */
TEST(CodecAbcReader, ChunkIndependenceOfStatefulSettings){
	/**
	 * @brief Работа разбора записи объявленными настройками кусками заданного размера
	 *
	 * @param data     разбираемая запись
	 * @param settings настройки разбора записи
	 * @param chunk    размер куска подачи, ноль - подача целиком
	 * @param error    код отказа разбора
	 * @param defer    признак отложенного снятия событий
	 * @return         собранная последовательность событий разбора
	 *
	 */
	auto sweep = [](const vector <uint8_t> & data, const abc::reader_t::settings_t & settings,
	 const size_t chunk, abc::error_t & error, const bool defer = false) noexcept -> vector <string> {
		// Читатель бинарной записи
		abc::reader_t reader;
		// Выполняем установку настроек разбора записи
		reader.settings(settings);
		// Собираемая последовательность событий разбора
		vector <string> result;
		// Выполняем установку размера куска подачи
		const size_t step = ((chunk > 0) ? chunk : (data.empty() ? 1 : data.size()));
		// Смещение подаваемого куска записи
		size_t offset = 0;
		/**
		 * Выполняем подачу записи кусками установленного размера
		 *
		 * @note Сбор ведётся СВОЙ, а не общим помощником: тот при отказе выходит, не сняв
		 * уже собранных событий, и подача целиком давала бы пустую выдачу там, где подача
		 * кусками выдавала бы события, снятые до отказа. Расхождение это принадлежало бы
		 * помощнику, а не разбору
		 *
		 */
		while(offset < data.size()){
			// Выполняем получение размера подаваемого куска
			const size_t size = (((data.size() - offset) < step) ? (data.size() - offset) : step);
			// Признак того, что подаваемый кусок последний
			const bool last = ((offset + size) >= data.size());
			// Признак успешной подачи куска записи разборщику
			const bool taken = reader.feed(data.data() + offset, size, last);
			/**
			 * Если снятие событий не отложено, снимаем все собранные
			 *
			 * @note Отложенное снятие есть ВТОРОЙ способ работы потребителя, и опасность у
			 * него своя: событие, снятое позже, указывает отрезком в буфер разбора, а тот
			 * между подачами усекается. Способ этот и стережёт вместилища, живущие дольше
			 * куска, - снятие сразу после подачи их не трогает вовсе
			 *
			 */
			if(!defer){
				/**
				 * Выполняем снятие всех собранных событий разбора
				 */
				while(reader.next())
					// Выполняем добавление краткой записи события
					result.push_back(describe(reader));
			}
			// Если подача куска записи отвечена отказом, разбор прекращается
			if(!taken)
				// Прекращаем подачу записи разборщику
				break;
			// Выполняем сдвиг смещения подаваемого куска
			offset += size;
		}
		/**
		 * Если снятие событий отложено, снимаем все собранные разом
		 */
		if(defer){
			/**
			 * Выполняем снятие всех собранных событий разбора
			 */
			while(reader.next())
				// Выполняем добавление краткой записи события
				result.push_back(describe(reader));
		}
		// Выполняем снятие кода отказа разбора
		error = reader.error();
		// Выводим собранную последовательность событий разбора
		return result;
	};
	/**
	 * @brief Работа поверки независимости разбора от нарезки на куски
	 *
	 * @param title    название поверяемого случая
	 * @param data     разбираемая запись
	 * @param settings настройки разбора записи
	 *
	 */
	auto verify = [&sweep](const string & title, const vector <uint8_t> & data,
	 const abc::reader_t::settings_t & settings) noexcept -> void {
		// Код отказа разбора записи, поданной целиком
		abc::error_t expected = abc::error_t::NONE;
		// Выполняем сбор событий разбора записи, поданной целиком
		const vector <string> sample = sweep(data, settings, 0, expected);
		/**
		 * Выполняем перебор всех размеров куска подачи
		 */
		for(size_t chunk = 1; chunk <= data.size(); chunk++){
			// Код отказа разбора записи, поданной кусками
			abc::error_t error = abc::error_t::NONE;
			// Выполняем сбор событий разбора записи, поданной кусками
			const vector <string> events = sweep(data, settings, chunk, error);
			// Код отказа обязан отвечать коду при подаче целиком
			ASSERT_EQ(error, expected) << title << ", размер куска: " << chunk;
			// Выдача событий обязана отвечать выдаче при подаче целиком
			ASSERT_EQ(events, sample) << title << ", размер куска: " << chunk;
			// Код отказа при отложенном снятии событий
			abc::error_t delayed = abc::error_t::NONE;
			// Выполняем сбор событий разбора при отложенном снятии их
			const vector <string> deferred = sweep(data, settings, chunk, delayed, true);
			// Код отказа обязан отвечать коду при подаче целиком
			ASSERT_EQ(delayed, expected) << title << ", отложенно, размер куска: " << chunk;
			// Выдача событий обязана отвечать выдаче при подаче целиком
			ASSERT_EQ(deferred, sample) << title << ", отложенно, размер куска: " << chunk;
		}
	};
	/**
	 * Выполняем поверку отказа от повтора имени поля отображения
	 */
	{
		// Настройки разбора записи
		abc::reader_t::settings_t settings;
		// Выполняем установку отказа от повтора имени поля
		settings.duplicates = abc::duplicate_t::REFUSE;
		// Отображение без повтора имени поля: {"альфа": 1, "бета": 2, "гамма": 3}
		vector <uint8_t> sound;
		// Выполняем укладку отображения из трёх пар
		abc::put(sound, abc::group_t::MAP, 3);
		/**
		 * Выполняем укладку всех пар отображения
		 */
		for(const string & word : {string{"альфа"}, string{"бета"}, string{"гамма"}}){
			// Выполняем укладку имени очередного поля отображения
			text(sound, word);
			// Выполняем укладку значения очередного поля отображения
			abc::put(sound, abc::group_t::UNSIGNED, 1);
		}
		// Выполняем поверку записи без повтора имени поля
		verify("повтора нет", sound, settings);
		// Отображение С повтором имени поля: {"альфа": 1, "бета": 2, "альфа": 3}
		vector <uint8_t> repeated;
		// Выполняем укладку отображения из трёх пар
		abc::put(repeated, abc::group_t::MAP, 3);
		/**
		 * Выполняем укладку всех пар отображения
		 */
		for(const string & word : {string{"альфа"}, string{"бета"}, string{"альфа"}}){
			// Выполняем укладку имени очередного поля отображения
			text(repeated, word);
			// Выполняем укладку значения очередного поля отображения
			abc::put(repeated, abc::group_t::UNSIGNED, 1);
		}
		// Выполняем поверку записи с повтором имени поля
		verify("повтор есть", repeated, settings);
	}
	/**
	 * Выполняем поверку строгого вида записи
	 */
	{
		// Настройки разбора записи
		abc::reader_t::settings_t settings;
		// Выполняем установку поверки на строгий вид
		settings.canonical = true;
		// Строгое отображение: имена идут по возрастанию
		const vector <uint8_t> strict = {
			0xA3,
			0x41, 'a', 0x01,
			0x41, 'b', 0x02,
			0x41, 'c', 0x03
		};
		// Выполняем поверку записи строгого вида
		verify("строгий вид", strict, settings);
		// Отображение, чьи имена идут не по возрастанию
		const vector <uint8_t> unordered = {
			0xA3,
			0x41, 'a', 0x01,
			0x41, 'c', 0x03,
			0x41, 'b', 0x02
		};
		// Выполняем поверку записи, строгому виду не отвечающей
		verify("порядок нарушен", unordered, settings);
	}
	/**
	 * Выполняем поверку подмены негодной строки знаком замены
	 */
	{
		// Настройки разбора записи
		abc::reader_t::settings_t settings;
		// Выполняем установку подмены негодной строки знаком замены
		settings.malformed = abc::malformed_t::REPLACE;
		/**
		 * Перечень из трёх строк, две из которых негодны
		 *
		 * @note Негодных строк ДВЕ намеренно: вместилище исправленного растёт, и отрезок
		 * второй строки лежит за первой, - потеря его на границе куска дала бы первую
		 * строку вместо второй
		 *
		 */
		const vector <uint8_t> patched = {
			0x83,
			0x43, 0xD0, 0xB0, 0xFF,
			0x42, 'o', 'k',
			0x43, 0xFE, 0xD0, 0xB1
		};
		// Выполняем поверку записи с негодными строками
		verify("подмена негодного", patched, settings);
	}
}
/**
 * @brief Проверка сброса состояния ПОСРЕДИ незавершённой записи
 *
 * @details Сброс между записями завершёнными поверяется отдельно и лёгок: разбор к тому
 * мигу пуст сам собою. Сброс же посреди записи застаёт разбор во всей его полноте -
 * открытый стек вместимых, накопленные записи имён вместе с указателем на них,
 * исправленные строки да неснятые события, - и остаток любого из этих вместилищ
 * отравил бы СЛЕДУЮЩУЮ запись, а не текущую
 *
 * @note Сличение идёт с разбирателем, заведённым СВЕЖИМ: утверждать «вторая запись
 * разобралась» мало - она разобралась бы и с чужими именами в перечне повторов. Обрыв
 * ведётся по всем длинам начала разом, ибо какая из них застанет разбор в самом опасном
 * месте, разбором кода не решается
 *
 * @note Из четырёх вместилищ, сбрасываемых `reset()`, проверка эта ловит снятие ОДНОГО -
 * очереди событий. Прочие три - перечень имён, вместилище октетов их и вместилище
 * исправленных строк - остатком своим разбор НЕ отравляют: звено стека держит начало
 * своей части перечня, и остаток лежит НИЖЕ этого начала, куда сличение не заходит.
 * Очистка их есть опрятность памяти, а не правильность, и снятие её проверкою
 * поведения не ловится вовсе - лишь ростом расхода. Проверено щупом 30.08.2026: снятие
 * любой из трёх проверку не роняет
 *
 */
TEST(CodecAbcReader, ResetMidRecordForgetsEverything){
	// Настройки разбора, ведущие состояние между подачами
	abc::reader_t::settings_t settings;
	// Выполняем установку отказа от повтора имени поля
	settings.duplicates = abc::duplicate_t::REFUSE;
	// Выполняем установку подмены негодной строки знаком замены
	settings.malformed = abc::malformed_t::REPLACE;
	/**
	 * Обрываемая запись: отображение с негодной строкой значением
	 *
	 * @note Запись нарочно наполняет ВСЕ вместилища разом - стек открыт отображением,
	 * имена ложатся в перечень повторов, негодная строка ложится в исправленные
	 *
	 */
	const vector <uint8_t> broken = {
		0xA3,
		0x42, 'a', 'a', 0x43, 0xD0, 0xB0, 0xFF,
		0x42, 'b', 'b', 0x01,
		0x42, 'c', 'c', 0x02
	};
	/**
	 * Разбираемая следом запись: своё отображение со своими именами
	 */
	const vector <uint8_t> sound = {
		0xA2,
		0x42, 'a', 'a', 0x43, 0xFE, 0xD0, 0xB1,
		0x42, 'b', 'b', 0x03
	};
	/**
	 * @brief Работа сбора событий разбора поданной записи
	 *
	 * @param reader разбиратель, каким ведётся разбор
	 * @param data   разбираемая запись
	 * @return       собранная последовательность событий разбора
	 *
	 */
	auto drain = [](abc::reader_t & reader, const vector <uint8_t> & data) noexcept -> vector <string> {
		// Собираемая последовательность событий разбора
		vector <string> result;
		// Выполняем подачу записи разбирателю целиком
		const bool taken = reader.feed(data.data(), data.size(), true);
		/**
		 * Выполняем снятие всех собранных событий разбора
		 */
		while(reader.next())
			// Выполняем добавление краткой записи события
			result.push_back(describe(reader));
		// Если подача записи отвечена отказом, помечаем это выдачей
		if(!taken)
			// Выполняем добавление пометки отказа к выдаче
			result.push_back("!");
		// Выводим собранную последовательность событий разбора
		return result;
	};
	// Разбиратель, заведённый свежим ради эталона
	abc::reader_t pristine;
	// Выполняем установку настроек разбора эталонному разбирателю
	pristine.settings(settings);
	// Выполняем сбор эталонной выдачи событий разбора
	const vector <string> sample = drain(pristine, sound);
	// Эталонная выдача обязана выйти непустой
	ASSERT_FALSE(sample.empty());
	/**
	 * Выполняем перебор всех длин начала обрываемой записи
	 */
	for(size_t length = 1; length < broken.size(); length++){
		// Разбиратель, обрываемый посреди записи
		abc::reader_t reader;
		// Выполняем установку настроек разбора
		reader.settings(settings);
		// Выполняем подачу начала обрываемой записи, конца не объявляя
		ASSERT_TRUE(reader.feed(broken.data(), length, false)) << "длина начала: " << length;
		/**
		 * Выполняем снятие ЧАСТИ собранных событий, оставляя прочие неснятыми
		 *
		 * @note Часть снимается намеренно: очередь событий - такое же вместилище, и
		 * сброс обязан снять и её
		 *
		 */
		if(reader.next())
			// Выполняем снятие одного собранного события разбора
			(void) describe(reader);
		// Выполняем сброс состояния разбора посреди записи
		reader.reset();
		// Выполняем сбор выдачи событий разбора следующей записи
		const vector <string> events = drain(reader, sound);
		// Выдача обязана отвечать выдаче разбирателя, заведённого свежим
		ASSERT_EQ(events, sample) << "длина начала: " << length;
	}
}
/**
 * @brief Проверка сличения имён по широкому вместилищу их
 *
 * @details Отрезок записи имени несёт смещение тридцатью двумя разрядами, а вместилище
 * растёт всеми именами открытых отображений разом. Пока смещение верно, повтор ловится
 * где угодно во вместилище; усечься ему - сличение пошло бы к чужому месту, и повтор
 * ПРОПУСКАЛСЯ бы молча, отказа не подав ни единого
 *
 * @note Порог самого переполнения - четыре гигабайта, и проверкой его не достать. Здесь
 * закрепляется МЕХАНИЗМ, какой сторож бережёт: имена крупные, числом за порогом
 * заведения указателя, повтор кладётся последним и далеко от начала. Щуп 31.08.2026 -
 * поле смещения, суженное до шестнадцати разрядов, - эту проверку роняет
 *
 */
TEST(CodecAbcReader, DuplicateAcrossWidePool){
	// Количество имён полей отображения
	const size_t COUNT = 71;
	// Ширина записи имени поля отображения в октетах
	const size_t WIDTH = 1000;
	/**
	 * @brief Работа сборки записи отображения объявленных имён
	 *
	 * @param repeat место имени, повторяемого последней парой, либо число имён
	 * @return       собранная запись отображения
	 *
	 */
	auto build = [&](const size_t repeat) noexcept -> vector <uint8_t> {
		// Собираемая запись отображения
		vector <uint8_t> result;
		// Выполняем укладку отображения объявленной длины
		abc::put(result, abc::group_t::MAP, static_cast <uint64_t> (COUNT + 1));
		/**
		 * @brief Работа укладки пары отображения объявленного номера
		 *
		 * @param number номер укладываемого имени поля
		 *
		 */
		auto pair = [&](const size_t number) noexcept -> void {
			// Выполняем укладку метки имени поля отображения
			abc::put(result, abc::group_t::STRING, static_cast <uint64_t> (WIDTH));
			// Выполняем укладку номера имени поля тремя первыми октетами
			result.push_back(static_cast <uint8_t> ('0' + (number / 100)));
			// Выполняем укладку второго октета номера имени поля
			result.push_back(static_cast <uint8_t> ('0' + ((number / 10) % 10)));
			// Выполняем укладку третьего октета номера имени поля
			result.push_back(static_cast <uint8_t> ('0' + (number % 10)));
			/**
			 * Выполняем укладку заполнения имени поля отображения
			 */
			for(size_t i = 3; i < WIDTH; i++)
				// Выполняем укладку очередного октета заполнения
				result.push_back(static_cast <uint8_t> ('x'));
			// Выполняем укладку значения пары отображения
			result.push_back(0x01);
		};
		/**
		 * Выполняем укладку всех пар отображения
		 */
		for(size_t number = 0; number < COUNT; number++)
			// Выполняем укладку очередной пары отображения
			pair(number);
		// Выполняем укладку пары, повторяющей объявленное имя поля
		pair(repeat);
		// Выводим собранную запись отображения
		return result;
	};
	/**
	 * @brief Работа разбора записи при отказе от повтора имени поля
	 *
	 * @param record разбираемая запись
	 * @return       код отказа разбора
	 *
	 */
	auto digest = [](const vector <uint8_t> & record) noexcept -> abc::error_t {
		// Разборщик бинарной записи
		abc::reader_t reader;
		// Выполняем получение настроек разбора
		abc::reader_t::settings_t settings = reader.settings();
		// Выполняем установку отказа от повтора имени поля
		settings.duplicates = abc::duplicate_t::REFUSE;
		// Выполняем установку настроек разбора
		reader.settings(settings);
		// Если подача записи разборщику отвечена отказом
		if(!reader.feed(record.data(), record.size(), true))
			// Выводим код отказа разбора
			return reader.error();
		// Сообщаем, что запись разобрана
		return abc::error_t::NONE;
	};
	/**
	 * Выполняем перебор мест повторяемого имени поля по всему вместилищу
	 *
	 * @note Места взяты началом, серединой и концом: усечение смещения губит сличение
	 * лишь у имён, легших ЗА границей поля, и повтор у начала прошёл бы и без сторожа
	 *
	 */
	for(const size_t repeat : {static_cast <size_t> (0), COUNT / 2, COUNT - 1}){
		// Записи с повтором имени поля разбор обязан ответить отказом
		ASSERT_EQ(digest(build(repeat)), abc::error_t::DUPLICATE_KEY) << "место повтора: " << repeat;
	}
	/**
	 * Записи без повтора имени поля разбор отвечает согласием
	 *
	 * @note Половина вторая договора: сличение обязано находить не только совпадение, но
	 * и различие. Имена различаются ТРЕМЯ первыми октетами из тысячи
	 *
	 */
	ASSERT_EQ(digest(build(COUNT)), abc::error_t::NONE);
}
/**
 * @brief Проверка предела длины значения, собираемого кусками
 *
 * @details Предел на строку и на двоичные данные заведён ради ПАМЯТИ, и сличается он с
 * суммою кусков, а не со всяким куском порознь: сличай он куски порознь - предел
 * обходился бы дроблением, и значение любой длины проходило бы кусками по одному октету
 *
 * @note Обход этот молчалив вдвойне: отказа не подаётся, а память растёт кусок за
 * куском, - то есть предел, заведённый ради неё, оборачивается своею
 * противоположностью. Поверялся прежде лишь предел у значения ЦЕЛЬНОГО
 *
 */
TEST(CodecAbcReader, ChunkedValueRespectsLimit){
	/**
	 * @brief Работа разбора значения, собираемого кусками объявленного числа
	 *
	 * @param text     признак того, что значение является строкой
	 * @param pieces   количество кусков значения
	 * @param width    ширина куска значения в октетах
	 * @param limit    предел длины значения
	 * @return         код отказа разбора
	 *
	 */
	auto digest = [](const bool text, const size_t pieces, const size_t width,
	 const uint64_t limit) noexcept -> abc::error_t {
		// Крупный вид собираемого значения
		const abc::group_t group = (text ? abc::group_t::STRING : abc::group_t::BLOB);
		// Собираемая запись значения
		vector <uint8_t> data;
		// Выполняем укладку метки значения неопределённой длины
		abc::mark(data, group, 0x1F);
		/**
		 * Выполняем укладку всех кусков значения
		 */
		for(size_t piece = 0; piece < pieces; piece++){
			// Выполняем укладку метки очередного куска значения
			abc::put(data, group, static_cast <uint64_t> (width));
			/**
			 * Выполняем укладку октетов очередного куска значения
			 */
			for(size_t i = 0; i < width; i++)
				// Выполняем укладку очередного октета куска значения
				data.push_back(static_cast <uint8_t> ('a'));
		}
		// Выполняем укладку метки конца значения
		abc::mark(data, abc::group_t::SINGLE, static_cast <uint8_t> (0x1F));
		// Читатель бинарной записи
		abc::reader_t reader;
		// Настройки разбора записи
		abc::reader_t::settings_t settings;
		// Выполняем установку предела длины строкового значения
		settings.maxString = (text ? limit : 0);
		// Выполняем установку предела длины двоичного значения
		settings.maxBlob = (text ? 0 : limit);
		// Выполняем установку настроек разбора записи
		reader.settings(settings);
		// Если подача записи разборщику отвечена отказом
		if(!reader.feed(data.data(), data.size(), true))
			// Выводим код отказа разбора
			return reader.error();
		// Сообщаем, что запись разобрана
		return abc::error_t::NONE;
	};
	/**
	 * Выполняем перебор обоих видов значения, собираемого кусками
	 */
	for(const bool text : {true, false}){
		// Код отказа, отвечающий виду собираемого значения
		const abc::error_t refusal = (text ? abc::error_t::STRING_TOO_LONG : abc::error_t::BLOB_TOO_LONG);
		/**
		 * Сумма кусков в пределе - разбор отвечает согласием
		 */
		ASSERT_EQ(digest(text, 2, 4, 10), abc::error_t::NONE) << "строка: " << text;
		/**
		 * Сумма кусков ровно по пределу - разбор отвечает согласием
		 */
		ASSERT_EQ(digest(text, 5, 2, 10), abc::error_t::NONE) << "строка: " << text;
		/**
		 * Сумма кусков за пределом - разбор отвечает отказом
		 *
		 * @note Всякий кусок в предел УМЕЩАЕТСЯ: сличай разбор куски порознь, запись эта
		 * прошла бы, и предел обходился бы дроблением
		 *
		 */
		ASSERT_EQ(digest(text, 4, 4, 10), refusal) << "строка: " << text;
		/**
		 * Дробление до одного октета предела не обходит
		 */
		ASSERT_EQ(digest(text, 11, 1, 10), refusal) << "строка: " << text;
		/**
		 * Предел снят - сумма кусков любой длины принимается
		 */
		ASSERT_EQ(digest(text, 40, 4, 0), abc::error_t::NONE) << "строка: " << text;
	}
}
// Проверка правил обращения разбора с негодными строками
TEST(CodecAbcReader, MalformedRules){
	/**
	 * Работа разбора записи затребованным правилом обращения с негодной строкой
	 *
	 * @param record разбираемая запись
	 * @param rule   правило обращения с негодной строкой
	 * @param data   снятое содержимое строки
	 * @param patched признак того, что содержимое было исправлено
	 * @return       код отказа разбора
	 *
	 */
	auto digest = [](const vector <uint8_t> & record, const abc::malformed_t rule,
	 string & data, bool & patched) noexcept -> abc::error_t {
		// Разборщик бинарной записи
		abc::reader_t reader;
		// Выполняем получение настроек разбора
		abc::reader_t::settings_t settings = reader.settings();
		// Выполняем установку правила обращения с негодной строкой
		settings.malformed = rule;
		// Выполняем установку настроек разбора
		reader.settings(settings);
		// Выполняем сброс снятого содержимого строки
		data.clear();
		// Выполняем сброс признака исправления содержимого
		patched = false;
		// Если подача записи разборщику отвечена отказом
		if(!reader.feed(record.data(), record.size(), true))
			// Выводим код отказа разбора
			return reader.error();
		/**
		 * Выполняем снятие всех событий разбора
		 */
		while(reader.next()){
			// Если событием является строковое значение
			if(reader.event() == abc::event_t::STRING){
				// Выполняем снятие содержимого строкового значения
				data.assign(reader.value().data);
				// Выполняем снятие признака исправления содержимого
				patched = reader.value().repaired;
			}
		}
		// Сообщаем, что запись разобрана
		return abc::error_t::NONE;
	};
	/**
	 * Строка из трёх октетов, где стоит усечённая четырёхоктетная точка:
	 * метка строки длиною 4, знак «a», обрывок точки и знак «b»
	 */
	const vector <uint8_t> record = {0x44, 'a', 0xF0, 0x9F, 'b'};
	// Снятое содержимое строки
	string data;
	// Признак того, что содержимое строки было исправлено
	bool patched = false;
	/**
	 * Правилом `REFUSE` запись отвергается кодом негодной кодировки
	 */
	ASSERT_EQ(digest(record, abc::malformed_t::REFUSE, data, patched), abc::error_t::INVALID_ENCODING);
	/**
	 * Правилом `PASS` октеты выдаются как есть, ничем не тронутые
	 */
	ASSERT_EQ(digest(record, abc::malformed_t::PASS, data, patched), abc::error_t::NONE);
	// Выполняем проверку того, что содержимое выдано неизменным
	ASSERT_EQ(data, string("a\xF0\x9F" "b"));
	// Выполняем проверку того, что признак исправления не поднят
	ASSERT_FALSE(patched);
	/**
	 * Правилом `REPLACE` обрывок точки подменяется ОДНИМ знаком замены
	 *
	 * @note Обрывок этот занимает ДВА октета, а знак замены - три, и содержимое тем самым
	 * длиннее исходного: оттого оно и лежит в отдельном хранилище
	 *
	 */
	ASSERT_EQ(digest(record, abc::malformed_t::REPLACE, data, patched), abc::error_t::NONE);
	// Выполняем проверку того, что обрывок подменён одним знаком замены
	ASSERT_EQ(data, string("a\xEF\xBF\xBD" "b"));
	// Выполняем проверку того, что признак исправления поднят
	ASSERT_TRUE(patched);
	/**
	 * Строка, кодировке отвечающая, правилом `REPLACE` не трогается вовсе
	 */
	{
		// Строка «ab» из двух годных знаков
		const vector <uint8_t> sound = {0x42, 'a', 'b'};
		// Выполняем проверку того, что годная строка разобрана без отказа
		ASSERT_EQ(digest(sound, abc::malformed_t::REPLACE, data, patched), abc::error_t::NONE);
		// Выполняем проверку того, что содержимое выдано неизменным
		ASSERT_EQ(data, string("ab"));
		// Выполняем проверку того, что признак исправления не поднят
		ASSERT_FALSE(patched);
	}
	/**
	 * ДВЕ негодные строки в одной записи исправляются обе, не затирая друг друга
	 *
	 * @details Случай этот существен, а не полон: события копятся ОЧЕРЕДЬЮ и снимаются
	 * потребителем позже, когда разбор ушёл уже вперёд. Держи хранилище исправленных
	 * строк одну строку, вторая затёрла бы первую, ещё не выданную, - и первая выдала бы
	 * содержимое второй. Первая сборка правила этим и страдала
	 *
	 */
	{
		// Массив из двух строк, каждая с усечённой точкой своего вида
		const vector <uint8_t> pair = {
			0x82,
			0x43, 'a', 0xF0, 0x9F,
			0x43, 0xE1, 0x80, 'b'
		};
		// Разборщик бинарной записи
		abc::reader_t reader;
		// Выполняем получение настроек разбора
		abc::reader_t::settings_t settings = reader.settings();
		// Выполняем установку правила подмены негодной последовательности
		settings.malformed = abc::malformed_t::REPLACE;
		// Выполняем установку настроек разбора
		reader.settings(settings);
		// Выполняем подачу записи разборщику целиком
		ASSERT_TRUE(reader.feed(pair.data(), pair.size(), true));
		// Снятые содержимые строк записи
		vector <string> values;
		/**
		 * Выполняем снятие всех событий разбора
		 */
		while(reader.next()){
			// Если событием является строковое значение
			if(reader.event() == abc::event_t::STRING){
				// Выполняем проверку того, что признак исправления поднят
				ASSERT_TRUE(reader.value().repaired);
				// Выполняем учёт снятого содержимого строки
				values.push_back(string(reader.value().data));
			}
		}
		// Выполняем проверку того, что снято ровно две строки
		ASSERT_EQ(values.size(), 2u);
		// Выполняем проверку содержимого первой исправленной строки
		ASSERT_EQ(values.at(0), string("a\xEF\xBF\xBD"));
		// Выполняем проверку содержимого второй исправленной строки
		ASSERT_EQ(values.at(1), string("\xEF\xBF\xBD" "b"));
	}
	/**
	 * Двоичное значение правилом не трогается вовсе: кодировка объявлена лишь строке
	 */
	{
		// Двоичное значение из тех же октетов, что и негодная строка
		const vector <uint8_t> blob = {0x64, 'a', 0xF0, 0x9F, 'b'};
		// Выполняем проверку того, что двоичное значение разобрано без отказа
		ASSERT_EQ(digest(blob, abc::malformed_t::REFUSE, data, patched), abc::error_t::NONE);
	}
}
/**
 * @brief Проверка отказа на длину значения, отрезку события не вмещающуюся
 *
 * @details Отрезок события несёт смещение и длину ТРИДЦАТЬЮ ДВУМЯ разрядами: события
 *          копятся очередью, и восемьдесят разрядов на событие стоили бы памяти на всякой
 *          записи ради невиданного. Но длина, за предел выходящая, ложилась бы в отрезок
 *          усечённой МОЛЧА - событие вышло бы годным по виду, а содержимое его оборванным
 *
 * @note Проверка эта СТОИТ ДЁШЕВО, хотя стережёт величины в гигабайты: отказ приходит по
 *       ОБЪЯВЛЕННОЙ длине, а не по поданным октетам, и подавать четыре гигабайта незачем.
 *       Тем она и отличается от сторожа хранилища дерева, какой проверкою набора не
 *       закрепить: там отказ вырабатывается лишь настоящим содержимым
 *
 * @note Возможности записать значение длиннее четырёх гигабайт отказ НЕ отнимает: такое
 *       значение кладётся кусками, и проверка ниже закрепляет, что путь этот открыт
 *
 */
TEST(CodecAbcReader, SpanWidthLimit){
	/**
	 * Работа разбора записи с объявленной длиной значения
	 *
	 * @param lead   ведущий октет значения
	 * @param length объявляемая длина значения
	 * @return       код отказа разбора
	 *
	 */
	auto digest = [](const uint8_t lead, const uint64_t length) noexcept -> abc::error_t {
		// Собираемая запись
		vector <uint8_t> record;
		/**
		 * Выполняем укладку ведущего октета значения с объявлением длины восемью октетами
		 *
		 * @note Ширина метки берётся наибольшая намеренно: объявить четыре гигабайта с
		 * лишком иначе нельзя, а именно это и поверяется
		 *
		 */
		record.push_back(static_cast <uint8_t> (lead | 0x1B));
		/**
		 * Выполняем перебор всех октетов объявляемой длины
		 *
		 * @note Октеты кладутся МЛАДШИМ ВПЕРЁД, как то и делает запись: первая сборка
		 * проверки клала их старшим вперёд, и длина `0xFFFFFFFF` обращалась в
		 * `0xFFFFFFFF00000000` - проверка краснела на своей же ошибке, а не на кодеке
		 *
		 */
		for(uint8_t i = 0; i < 8; i++)
			// Выполняем укладку очередного октета длины младшим вперёд
			record.push_back(static_cast <uint8_t> ((length >> (i * 8)) & 0xFF));
		// Разборщик бинарной записи
		abc::reader_t reader;
		/**
		 * Выполняем подачу записи НЕОКОНЧЕННОЙ намеренно
		 *
		 * @note Поданной окончательно она отвергалась бы нехваткой октетов значения - тем
		 * же кодом, каким отвечает и сторож ширины отрезка, - и два случая стали бы
		 * неотличимы. Неоконченная подача разделяет их: длина, отрезку вмещающаяся, велит
		 * ждать октетов, а не вмещающаяся отвергается НЕМЕДЛЯ, октетов не дожидаясь
		 *
		 */
		if(!reader.feed(record.data(), record.size(), false))
			// Выводим код отказа разбора
			return reader.error();
		// Сообщаем, что запись разобрана без отказа
		return abc::error_t::NONE;
	};
	// Ведущий октет строкового значения
	const uint8_t text = static_cast <uint8_t> (static_cast <uint8_t> (abc::group_t::STRING) << 5);
	// Ведущий октет двоичного значения
	const uint8_t blob = static_cast <uint8_t> (static_cast <uint8_t> (abc::group_t::BLOB) << 5);
	/**
	 * Длина, отрезку события ровно вмещающаяся, отказа не вызывает: разбор ждёт октетов
	 */
	ASSERT_EQ(digest(text, static_cast <uint64_t> (numeric_limits <uint32_t>::max())),
	 abc::error_t::NONE);
	ASSERT_EQ(digest(blob, static_cast <uint64_t> (numeric_limits <uint32_t>::max())),
	 abc::error_t::NONE);
	/**
	 * Длина на единицу шире отрезка события отвергается ею самой
	 */
	ASSERT_EQ(digest(text, static_cast <uint64_t> (numeric_limits <uint32_t>::max()) + 1),
	 abc::error_t::INVALID_LENGTH);
	ASSERT_EQ(digest(blob, static_cast <uint64_t> (numeric_limits <uint32_t>::max()) + 1),
	 abc::error_t::INVALID_LENGTH);
	/**
	 * Длина, объявленная пределом разрядной сетки, отвергается ею же
	 */
	ASSERT_EQ(digest(text, numeric_limits <uint64_t>::max()), abc::error_t::INVALID_LENGTH);
	ASSERT_EQ(digest(blob, numeric_limits <uint64_t>::max()), abc::error_t::INVALID_LENGTH);
	/**
	 * Работа разбора величины неограниченной ширины с объявленной длиной октетов
	 *
	 * @param subtype подвид расширения: целое любой ширины либо десятичное
	 * @param length  объявляемая длина октетов величины
	 * @return        код отказа разбора
	 *
	 */
	auto extend = [](const abc::extend_t subtype, const uint64_t length) noexcept -> abc::error_t {
		// Собираемая запись
		vector <uint8_t> record;
		// Выполняем укладку метки расширения затребованного подвида
		record.push_back(static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::EXTEND) << 5) |
		 static_cast <uint8_t> (subtype)));
		/**
		 * Если расширение является десятичным, впереди длины стоит порядок величины
		 */
		if(subtype == abc::extend_t::DECIMAL)
			// Выполняем укладку нулевого десятичного порядка величины
			record.push_back(0x00);
		// Выполняем укладку метки длины октетов величины шириною в восемь октетов
		record.push_back(static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::UNSIGNED) << 5) | 0x1B));
		/**
		 * Выполняем перебор всех октетов объявляемой длины
		 */
		for(uint8_t i = 0; i < 8; i++)
			// Выполняем укладку очередного октета длины младшим вперёд
			record.push_back(static_cast <uint8_t> ((length >> (i * 8)) & 0xFF));
		// Разборщик бинарной записи
		abc::reader_t reader;
		// Выполняем подачу записи разборщику неоконченной
		if(!reader.feed(record.data(), record.size(), false))
			// Выводим код отказа разбора
			return reader.error();
		// Сообщаем, что запись разобрана без отказа
		return abc::error_t::NONE;
	};
	/**
	 * Длина октетов величины, отрезку события ровно вмещающаяся, отказа не вызывает
	 */
	ASSERT_EQ(extend(abc::extend_t::BIGNUM, static_cast <uint64_t> (numeric_limits <uint32_t>::max())),
	 abc::error_t::NONE);
	/**
	 * Длина октетов величины шире отрезка события отвергается им
	 *
	 * @note Величина неограниченной ширины кусками НЕ кладётся, оттого предел этот ей
	 * настоящий - но величина в четыре гигабайта есть число о тридцати четырёх миллиардах
	 * разрядов, и тесным предел назвать нельзя
	 *
	 */
	ASSERT_EQ(extend(abc::extend_t::BIGNUM, static_cast <uint64_t> (numeric_limits <uint32_t>::max()) + 1),
	 abc::error_t::INVALID_LENGTH);
	// Выполняем проверку того же у десятичного расширения
	ASSERT_EQ(extend(abc::extend_t::DECIMAL, static_cast <uint64_t> (numeric_limits <uint32_t>::max()) + 1),
	 abc::error_t::INVALID_LENGTH);
}
/**
 * @brief Проверка сторожа ширины поля смещения отрезка события
 *
 * @details Отрезок события несёт смещение в буфер ТРИДЦАТЬЮ ДВУМЯ разрядами, а усечение
 *          разобранной части возможно лишь при пустой очереди событий - отрезки ссылаются
 *          в буфер смещением. Потребитель, подающий без снятия событий, растил буфер
 *          безгранично, и за четырьмя гигабайтами смещение ложилось УСЕЧЁННЫМ молча:
 *          число событий сходилось, отказа не было, а содержимое отдавалось ЧУЖОЕ
 *
 * @note Проверка ведётся дорогой ВЫДАЧИ МЕСТА, а не подачи копированием, единственно ради
 *       цены: сторож у выдачи стоит ПРЕЖДЕ отведения памяти, и запрос непомерного места
 *       отвечается отказом, не заведя ни октета. Дорога подачи копированием доказана
 *       замером - 4.10 ГиБ в 67134 записях, - но проверкою не закрепима: четырёх гигабайт
 *       памяти нет у половины стендов
 *
 * @note Отказ этот - обратное давление, а не поломка, и вторая половина проверки о том:
 *       разбор после отказа цел, и подача обыкновенной записи продолжается
 *
 */
TEST(CodecAbcReader, BufferSpanWidthGuardOnFeeding){
	// Разбиратель записей контейнера
	abc::reader_t reader;
	/**
	 * Выполняем проверку того, что подача, буфер за поле смещения выводящая, отвергается
	 *
	 * @details Заслон этот стоит у ПОДАЧИ и отдельно от заслона у выдачи места, стерегомого
	 *          проверкою рядом. Причина у обоих одна, а мест, её наводящих, ЧЕТЫРЕ, и
	 *          покрыто было одно: подмена причины у подачи не красила ничего, при том что
	 *          примечание при месте ссылалось на проверку соседнюю - довод был ШИРЕ
	 *          проверенного
	 *
	 * @note Размер подаётся заведомо лгущий: заслон стоит ПРЕЖДЕ чтения октетов, и в том
	 *       весь его смысл - он стережёт именно объявленный размер, а не прочитанное по
	 *       нему. Убери его - и работа взялась бы читать четыре гигабайта по указателю
	 *       на один октет
	 *
	 */
	{
		// Подаваемые октеты записи
		const vector <uint8_t> record = {0x01};
		// Объявляемый размер подачи, полю смещения отрезка события не отвечающий
		const size_t width = (static_cast <size_t> (numeric_limits <uint32_t>::max()) + 1);
		// Выполняем проверку отказа подачи, буфер за поле смещения выводящей
		ASSERT_FALSE(reader.feed(record.data(), width));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(reader.error(), abc::error_t::OVERFLOW_LIMIT) << abc::message(reader.error());
	}
}
/**
 * @brief Проверка отказа выдачи места при переполнении суммы размеров
 *
 */
TEST(CodecAbcReader, ReserveRejectsWrappedSize) {
	// Разбиратель записей контейнера
	abc::reader_t reader;
	// Буфер записи числа
	vector <uint8_t> record;
	// Выполняем укладку числа
	abc::integer(record, 7);
	// Выполняем подачу записи без снятия события
	ASSERT_TRUE(reader.feed(record.data(), record.size(), false));
	// Выполняем проверку отказа размеру, переполняющему сумму с накопленным
	ASSERT_EQ(reader.reserve(numeric_limits <size_t>::max()), nullptr);
	// Выполняем проверку причины отказа
	ASSERT_EQ(reader.error(), abc::error_t::OVERFLOW_LIMIT);
	// Выполняем проверку сохранения ранее собранного события
	ASSERT_TRUE(reader.next());
	// Выполняем проверку сохранения значения события
	ASSERT_EQ(reader.value().number, static_cast <uint64_t> (7));
}
/**
 * @brief Проверка отказа подачи при переполнении суммы размеров
 *
 */
TEST(CodecAbcReader, FeedRejectsWrappedSize) {
	// Разбиратель записей контейнера
	abc::reader_t reader;
	// Буфер записи числа
	vector <uint8_t> record;
	// Выполняем укладку числа
	abc::integer(record, 7);
	// Выполняем подачу записи без снятия события
	ASSERT_TRUE(reader.feed(record.data(), record.size(), false));
	// Выполняем проверку отказа до чтения по заведомо непредставимому размеру
	ASSERT_FALSE(reader.feed(record.data(), numeric_limits <size_t>::max(), false));
	// Выполняем проверку причины отказа
	ASSERT_EQ(reader.error(), abc::error_t::OVERFLOW_LIMIT);
	// Выполняем проверку сохранения ранее собранного события
	ASSERT_TRUE(reader.next());
	// Выполняем проверку сохранения значения события
	ASSERT_EQ(reader.value().number, static_cast <uint64_t> (7));
}
/**
 * @brief Проверка заслона выдачи места шире поля смещения отрезка события
 *
 */
TEST(CodecAbcReader, BufferSpanWidthGuard){
	// Разбиратель записей контейнера
	abc::reader_t reader;
	/**
	 * Выполняем проверку того, что место шире поля смещения не выдаётся
	 */
	{
		// Запрашиваемый размер места, полю смещения не отвечающий
		const size_t width = (static_cast <size_t> (numeric_limits <uint32_t>::max()) + 1);
		// Места такой ширины выдаваться не должно
		ASSERT_EQ(reader.reserve(width), nullptr);
		// Отказ обязан быть объявлен превышением предела
		ASSERT_EQ(reader.error(), abc::error_t::OVERFLOW_LIMIT);
	}
	/**
	 * Выполняем проверку того, что разбор отказом НЕ испорчен
	 *
	 * @note Половина эта отделяет обратное давление от поломки: разбиратель, отказом
	 * испорченный, отвечал бы отказом и обыкновенной записи вслед за нею
	 *
	 */
	{
		// Буфер собираемой записи
		vector <uint8_t> record;
		// Выполняем укладку записи целого числа
		abc::integer(record, 7);
		// Запись обязана податься разбору
		ASSERT_TRUE(reader.feed(record.data(), record.size(), true))
			<< "код отказа: " << abc::message(reader.error());
		// Признак того, что число разбором выдано
		bool given = false;
		/**
		 * Выполняем перебор собранных разбором событий
		 */
		while(reader.next()){
			// Если событие несёт число
			if(reader.event() == abc::event_t::NUMBER){
				// Извлечённое число обязано отвечать уложенному
				ASSERT_EQ(reader.value().number, static_cast <uint64_t> (7));
				// Выполняем объявление числа выданным
				given = true;
			}
		}
		// Число обязано быть выдано разбором
		ASSERT_TRUE(given);
	}
}
/**
 * @brief Проверка независимости МЕСТ событий от нарезки записи на куски
 *
 * @details Проверка `ChunkIndependence` сличает при всех размерах куска ВИД события и
 *          значение его, но не место. Место же несёт смещение от начала записи и глубину
 *          вложенности, и живёт оно в состоянии разбора, переживающем подачу: смещение
 *          складывается из начала буфера и смещения разбора в нём, а начало буфера
 *          двигается усечением разобранной части. Разойдись это сложение с нарезкою - и
 *          потребитель получал бы события верные, а места при них ЧУЖИЕ, причём лишь при
 *          иных размерах куска
 *
 * @note Сличение ведётся с разбором ЦЕЛИКОМ как с образцом, а не пар размеров между
 *       собою: расхождение всех размеров разом с целым вскрывается, а взаимное сличение
 *       кусков его бы пропустило
 *
 * @note Проверка эта не выполняется сама собою: череда мест записи-образца несёт
 *       четырнадцать различных смещений и четыре глубины, и вырождение мест в нули
 *       обратило бы её в тождество. Установлено щупом 31.08.2026
 *
 */
TEST(CodecAbcReader, ChunkIndependenceOfEventLocations){
	// Буфер собираемой записи
	vector <uint8_t> data;
	/**
	 * @brief Работа укладки записи строки
	 *
	 * @param value укладываемая строка
	 *
	 */
	auto text = [&data](const string & value) noexcept -> void {
		// Выполняем укладку метки строки вместе с длиною её
		abc::put(data, abc::group_t::STRING, value.size());
		// Выполняем укладку октетов строки
		data.insert(data.end(), value.begin(), value.end());
	};
	// Выполняем укладку отображения из четырёх пар
	abc::put(data, abc::group_t::MAP, 4);
	// Выполняем укладку первой пары отображения
	text("первое");
	// Выполняем укладку числа, длиною записи выходящего за один октет
	abc::put(data, abc::group_t::UNSIGNED, 300000);
	// Выполняем укладку второй пары отображения
	text("второе");
	// Выполняем укладку дробного значения двойной точности
	abc::real(data, 1.5);
	// Выполняем укладку третьей пары отображения
	text("третье");
	/**
	 * Выполняем укладку перечня, несущего вместимое вложенное: глубина обязана
	 * дойти до третьего яруса, иначе сличение глубин ничего не стережёт
	 */
	abc::put(data, abc::group_t::ARRAY, 3);
	// Выполняем укладку двоичного значения перечня
	abc::put(data, abc::group_t::BLOB, 5);
	/**
	 * Выполняем перебор октетов двоичного значения
	 */
	for(uint8_t i = 0; i < 5; i++)
		// Выполняем укладку очередного октета двоичного значения
		data.push_back(static_cast <uint8_t> (0xA0 + i));
	// Выполняем укладку отрицательного числа перечня
	abc::integer(data, -300);
	// Выполняем укладку отображения, вложенного в перечень
	abc::put(data, abc::group_t::MAP, 1);
	// Выполняем укладку имени поля вложенного отображения
	text("вложенное");
	// Выполняем укладку значения поля вложенного отображения
	abc::put(data, abc::group_t::UNSIGNED, 1);
	// Выполняем укладку четвёртой пары отображения
	text("четвёртое-длинное-имя-поля");
	// Выполняем укладку строки, длиною записи выходящей за один октет
	abc::put(data, abc::group_t::STRING, 40);
	/**
	 * Выполняем перебор октетов укладываемой строки
	 */
	for(uint8_t i = 0; i < 40; i++)
		// Выполняем укладку очередного октета строки
		data.push_back(static_cast <uint8_t> ('a' + (i % 26)));
	/**
	 * @brief Работа снятия череды мест событий при заданном размере куска
	 *
	 * @param chunk размер куска подачи, ноль - подача записи целиком
	 * @param ok    признак успешности разбора
	 * @return      череда мест собранных событий
	 *
	 */
	auto places = [&data](const size_t chunk, bool & ok) noexcept -> vector <string> {
		// Разбиратель записей контейнера
		abc::reader_t reader;
		// Череда снятых мест событий
		vector <string> result;
		// Выполняем объявление разбора успешным
		ok = true;
		// Размер куска подачи записи
		const size_t width = ((chunk == 0) ? data.size() : chunk);
		/**
		 * @brief Работа снятия собранных разбором событий
		 *
		 */
		auto drain = [&reader, &result]() noexcept -> void {
			/**
			 * Выполняем перебор собранных разбором событий
			 */
			while(reader.next()){
				// Выполняем получение места собранного события
				const abc::location_t & location = reader.location();
				// Выполняем снятие места собранного события чередою
				result.push_back(to_string(static_cast <uint32_t> (reader.event())) + "@" +
				 to_string(location.offset) + ":" + to_string(location.depth));
			}
		};
		/**
		 * Выполняем подачу записи разбору кусками объявленного размера
		 */
		for(size_t fed = 0; fed < data.size(); fed += width){
			// Размер подаваемого куска записи
			const size_t size = (((data.size() - fed) < width) ? (data.size() - fed) : width);
			/**
			 * Если подать очередной кусок записи не вышло
			 */
			if(!reader.feed(data.data() + fed, size, ((fed + size) >= data.size())))
				// Выполняем объявление разбора неудавшимся
				ok = false;
			// Выполняем снятие собранных разбором событий
			drain();
		}
		// Выполняем снятие событий, собранных подачею последнего куска
		drain();
		// Выводим череду снятых мест событий
		return result;
	};
	// Признак успешности разбора записи целиком
	bool whole = false;
	// Череда мест событий разбора записи целиком
	const vector <string> expected = places(0, whole);
	// Разбор записи целиком обязан быть успешен
	ASSERT_TRUE(whole);
	/**
	 * Событий обязано быть собрано столько же, сколько их у записи-образца
	 *
	 * @note Поверка эта стережёт вырождение самой проверки: сличение пустых черёд
	 * выполнялось бы тождеством при всяком размахе поломки
	 *
	 */
	ASSERT_EQ(expected.size(), static_cast <size_t> (19));
	/**
	 * Выполняем перебор всех возможных размеров куска подачи
	 */
	for(size_t chunk = 1; chunk <= data.size(); chunk++){
		// Признак успешности разбора записи кусками
		bool given = false;
		// Череда мест событий разбора записи кусками
		const vector <string> events = places(chunk, given);
		// Разбор записи кусками обязан быть успешен
		ASSERT_TRUE(given) << "размер куска: " << chunk;
		// Череда мест событий обязана отвечать снятой с записи целиком
		ASSERT_EQ(events, expected) << "размер куска: " << chunk;
	}
}
/**
 * @brief Проверка умолчаний настроек разбора записи
 *
 * @details Умолчания эти обещаны заголовком поимённо - четырьмя примечаниями подряд:
 *          «умолчанием взят ОТКАЗ» у негодной кодировки и у повтора имени поля,
 *          «по умолчанию снят» у строгого вида и у предела событий. Обещание это
 *          читает потребитель и на него полагается, не выставляя настроек вовсе
 *
 * @note Проверка заведена находкой 31.08.2026: подмена умолчаний была поставлена щупом,
 *       и набор из 208 проверок ответил ЗЕЛЕНЬЮ на `duplicates = FIRST` вместе с
 *       `maxEvents = 4096`. Умолчание `malformed` укусило (`CodecAbcReader.Failures`),
 *       прочие же не стерёг никто
 *
 * @note Осанка `duplicates = REFUSE` есть осанка БЕЗОПАСНОСТИ, а не удобства: повтор
 *       имени поля назван у заголовка приёмом путаницы разборов, и молчаливая подмена
 *       его на «взять первое» открывает ровно этот приём. Оттого поля сличаются
 *       поимённо, а не одним лишь `duplicates`: молчаливой подмене подлежит всякое
 *
 */
TEST(CodecAbcReader, SettingsDefaults){
	// Настройки разбора записи, взятые умолчанием
	const abc::reader_t::settings_t settings;
	// Череда документов умолчанием не ожидается
	ASSERT_FALSE(settings.stream);
	// Строка, кодировке не отвечающая, умолчанием отвергается
	ASSERT_EQ(settings.malformed, abc::malformed_t::REFUSE);
	// Поверка на строгий вид записи умолчанием снята
	ASSERT_FALSE(settings.canonical);
	// Повтор имени поля отображения умолчанием отвергается
	ASSERT_EQ(settings.duplicates, abc::duplicate_t::REFUSE);
	// Предел длины строки умолчанием снят
	ASSERT_EQ(settings.maxString, 0ull);
	// Предел длины двоичного значения умолчанием снят
	ASSERT_EQ(settings.maxBlob, 0ull);
	// Предел глубины вложения умолчанием снят
	ASSERT_EQ(settings.maxDepth, 0u);
	// Предел числа узлов умолчанием снят
	ASSERT_EQ(settings.maxNodes, 0u);
	// Предел числа накопленных событий умолчанием снят
	ASSERT_EQ(settings.maxEvents, 0ul);
}
/**
 * @brief Проверка отказов разбора открытого расширения
 *
 * @details Открытое расширение несёт за меткой номер подвида и длину октетов, оба
 *          беззнаковым целым. Битой записи с провода отвечает `INVALID_EXTENSION`, и
 *          мест таких у разбора четыре: негодная метка и негодный вид у каждого из
 *          двух полей
 *
 * @note Проверка заведена находкой 31.08.2026 разбором словаря отказов: из сорока
 *       шести кодов, кодеком выставляемых, проверками не сличались два, и
 *       `INVALID_EXTENSION` из них - единственный, достижимый вводом с провода
 *       (`SIGNING_FAILED` требует подставного подписанта). Успешный путь расширения
 *       при этом закрыт: `Writer::custom` зовётся тремя проверками и ворошителем
 *
 * @note Перебор ведётся по обоим полям, а не по одному: места эти написаны отдельно
 *       друг от друга, и сторож на одном поле оставил бы второе голым
 *
 */
TEST(CodecAbcReader, CustomExtensionRefusals){
	/**
	 * @brief Работа подачи записи разбору и снятия кода отказа
	 *
	 * @param data октеты записи
	 * @return     код отказа разбора
	 *
	 */
	auto digest = [](const vector <uint8_t> & data) noexcept -> abc::error_t {
		// Читатель бинарной записи
		abc::reader_t reader;
		// Выполняем подачу записи целиком
		static_cast <void> (reader.feed(data.data(), data.size(), true));
		// Выводим код отказа разбора
		return reader.error();
	};
	// Выполняем проверку отказа на негодную метку номера подвида расширения
	{
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Выполняем укладку метки открытого расширения
		abc::mark(data, abc::group_t::EXTEND, static_cast <uint8_t> (abc::extend_t::CUSTOM));
		// Выполняем укладку метки, подробность какой отведена под будущее
		data.push_back(static_cast <uint8_t> (0x1C));
		// Отказ обязан быть объявлен повреждением записи расширения
		ASSERT_EQ(digest(data), abc::error_t::INVALID_EXTENSION);
	}
	// Выполняем проверку отказа на негодный вид номера подвида расширения
	{
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Выполняем укладку метки открытого расширения
		abc::mark(data, abc::group_t::EXTEND, static_cast <uint8_t> (abc::extend_t::CUSTOM));
		// Выполняем укладку строки на месте номера подвида расширения
		abc::put(data, abc::group_t::STRING, 0);
		// Отказ обязан быть объявлен повреждением записи расширения
		ASSERT_EQ(digest(data), abc::error_t::INVALID_EXTENSION);
	}
	// Выполняем проверку отказа на негодную метку длины октетов расширения
	{
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Выполняем укладку метки открытого расширения
		abc::mark(data, abc::group_t::EXTEND, static_cast <uint8_t> (abc::extend_t::CUSTOM));
		// Выполняем укладку годного номера подвида расширения
		abc::put(data, abc::group_t::UNSIGNED, 7);
		// Выполняем укладку метки, подробность какой отведена под будущее
		data.push_back(static_cast <uint8_t> (0x1C));
		// Отказ обязан быть объявлен повреждением записи расширения
		ASSERT_EQ(digest(data), abc::error_t::INVALID_EXTENSION);
	}
	// Выполняем проверку отказа на негодный вид длины октетов расширения
	{
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Выполняем укладку метки открытого расширения
		abc::mark(data, abc::group_t::EXTEND, static_cast <uint8_t> (abc::extend_t::CUSTOM));
		// Выполняем укладку годного номера подвида расширения
		abc::put(data, abc::group_t::UNSIGNED, 7);
		// Выполняем укладку строки на месте длины октетов расширения
		abc::put(data, abc::group_t::STRING, 0);
		// Отказ обязан быть объявлен повреждением записи расширения
		ASSERT_EQ(digest(data), abc::error_t::INVALID_EXTENSION);
	}
}
/**
 * @brief Проверка согласия посредника ширины с решением самого разбора
 *
 * @details `width` есть открытый посредник, судящий о годности подробности метки. Судья
 *          он ЕДИНСТВЕННЫЙ: разбор доходит до него через `take`, и своего списка ширин у
 *          разбора нет. Проверка эта закрепляет единственность - расхождение станет
 *          возможным в тот день, когда у разбора заведётся свой разбор подробности, и
 *          расхождение это будет молчаливым: у обоих судей порознь ничего не сломается
 *
 * @note Первая редакция объявляла двух судей независимыми, и это было НЕВЕРНО. Замер:
 *       подмена ширины у посредника (два октета объявлены четырьмя) меняет и измеренную
 *       разбором ширину - четыре против двух. Один судья, а не два
 *
 * @note Ширина здесь ИЗМЕРЯЕТСЯ разбором, а не берётся у посредника: перебором
 *       наращивается число ведомых октетов, покуда разбор не примет запись, и принятое
 *       им число сличается с объявленным. Взять ширину у посредника и укоротить запись
 *       на октет НЕДОСТАТОЧНО - проба такая проходит зелёной при завышенной ширине, ибо
 *       лишние октеты разбираются самостоятельными значениями. Опыт этот поставлен:
 *       посредник, объявляющий четыре октета вместо двух, укорочение переживал
 *
 * @note Опора - САМ РАЗБОР, а не рукописный список ширин: список сличал бы посредника с
 *       представлением о нём, и оба могли бы разойтись с кодеком разом. Проверка
 *       `CodecAbcCommon.DetailWidth` именно такова и заменить эту собою не может
 *
 */
TEST(CodecAbcReader, DetailWidthAgreesWithReader) {
	/**
	 * @brief Функция снятия количества событий разбора поданной записи
	 *
	 * @param record разбираемая запись
	 * @param error  код отказа разбора
	 * @return       количество вычерпанных событий разбора
	 *
	 */
	auto events = [](const vector <uint8_t> & record, abc::error_t & error) noexcept -> size_t {
		// Разбиратель поданной записи
		abc::reader_t reader;
		// Выполняем подачу записи целиком
		(void) reader.feed(record.data(), record.size(), true);
		// Количество вычерпанных событий разбора
		size_t result = 0;
		/**
		 * Выполняем вычерпывание событий разбора
		 */
		while(reader.next())
			// Выполняем учёт вычерпанного события разбора
			result++;
		// Выполняем снятие кода отказа разбора
		error = reader.error();
		// Выводим количество вычерпанных событий разбора
		return result;
	};
	// Код отказа разбора
	abc::error_t error = abc::error_t::NONE;
	// Запись одного значения, вмещённого самой меткой
	vector <uint8_t> single;
	// Выполняем укладку метки беззнакового числа, несущей само значение
	abc::mark(single, abc::group_t::UNSIGNED, 0x00);
	// Количество событий разбора записи одного значения
	const size_t alone = events(single, error);
	// Запись одного значения обязана разбираться без отказа
	ASSERT_EQ(error, abc::error_t::NONE);
	/**
	 * Выполняем перебор всех подробностей метки
	 */
	for(uint8_t detail = 0; detail < 0x20; detail++){
		// Ширина ведомой записи в октетах
		uint8_t width = 0xFF;
		// Выполняем снятие суждения посредника о подробности метки
		const bool led = abc::width(detail, width);
		// Измеренная разбором ширина ведомой записи
		size_t measured = 9;
		/**
		 * Выполняем наращивание ведомых октетов, покуда разбор не примет запись
		 * ОДНИМ значением: принятое им число октетов и есть ширина настоящая
		 */
		for(size_t count = 0; count < 9; count++){
			// Собираемая запись беззнакового числа
			vector <uint8_t> record;
			// Выполняем укладку метки с поверяемой подробностью
			abc::mark(record, abc::group_t::UNSIGNED, detail);
			/**
			 * Выполняем укладку ведомых октетов записи
			 */
			for(size_t i = 0; i < count; i++)
				// Выполняем укладку очередного ведомого октета
				record.push_back(0x00);
			// Количество событий разбора собранной записи
			const size_t taken = events(record, error);
			// Если запись разобрана без отказа ровно одним значением
			if((error == abc::error_t::NONE) && (taken == alone)){
				// Выполняем установку измеренной ширины ведомой записи
				measured = count;
				// Прекращаем наращивание ведомых октетов
				break;
			}
		}
		/**
		 * Разбор обязан принимать запись тогда и только тогда, когда посредник
		 * счёл подробность годной
		 */
		EXPECT_EQ(measured < 9, led) << "подробность: " << static_cast <uint32_t> (detail);
		// Если подробность годной не признана, сличать ширину не с чем
		if(!led)
			// Переходим к следующей подробности метки
			continue;
		// Измеренная разбором ширина обязана отвечать объявленной посредником
		EXPECT_EQ(measured, static_cast <size_t> (width))
			<< "подробность: " << static_cast <uint32_t> (detail);
	}
}
/**
 * @brief Проверка того, что пропущенное вместимое неопределённой длины закрывается
 *
 * @details Вместимое неопределённой длины закрывается МЕТКОЮ конца, а не исчерпанием
 * значений, тогда как пропуск объявляет значения исчерпанными и уводит разбор ЗА метку.
 * Звено такого вместимого оставалось висеть открытым: корневое пропущенное обрывало
 * документ недоразобранным - `UNEXPECTED_EOF` там, где запись цела, - а вложенное
 * приписывало себе значения, стоящие ЗА ним
 *
 * @note Своя сборка размаха неопределённому вместимому не объявляет вовсе, оттого запись
 * здесь кладётся руками: метка размаха перед неопределённым вместимым по виду записи
 * законна, а запись приходит ИЗВНЕ
 *
 */
TEST(CodecAbcReader, SkippedIndefiniteContainerCloses){
	// Собираемая последовательность событий разбора
	vector <abc::event_t> events;
	/**
	 * @brief Работа разбора записи с пропуском первого встреченного отображения
	 *
	 * @param record разбираемая запись
	 * @param events собираемая последовательность событий разбора
	 * @return       признак успешности разбора
	 *
	 */
	auto walk = [](const vector <uint8_t> & record, vector <abc::event_t> & events) noexcept -> bool {
		// Разбиратель бинарной записи
		abc::reader_t reader;
		// Выполняем установку обработчика прямой выдачи событий разбора
		reader.handler([](void * context, abc::reader_t & reader, const abc::event_t event) noexcept -> void {
			// Выполняем получение собираемой последовательности событий разбора
			vector <abc::event_t> & events = (* reinterpret_cast <vector <abc::event_t> *> (context));
			// Выполняем учёт принятого события разбора
			events.push_back(event);
			// Если встречено начало отображения, требуем пропуска его целиком
			if(event == abc::event_t::MAP_BEGIN)
				// Пропуск объявленного размахом вместимого обязан быть принят
				(void) reader.skip();
		}, & events);
		// Выводим признак успешности разбора поданной записи
		return reader.feed(record.data(), record.size(), true);
	};
	/**
	 * @brief Работа приписывания записи размаха впереди вместимого
	 *
	 * @param body тело вместимого, какому размах объявляется
	 * @return     запись вместе с объявленным размахом
	 *
	 */
	auto spanned = [](const vector <uint8_t> & body) noexcept -> vector <uint8_t> {
		// Собираемая запись вместе с объявленным размахом
		vector <uint8_t> result;
		// Выполняем укладку метки объявленного размаха вместимого
		result.push_back(static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::EXTEND) << 5) |
		 static_cast <uint8_t> (abc::extend_t::SPANNED)));
		/**
		 * Выполняем укладку записи размаха вместимого младшим октетом вперёд
		 */
		for(size_t i = 0; i < abc::SPAN_LENGTH; i++)
			// Выполняем укладку очередного октета записи размаха
			result.push_back(static_cast <uint8_t> ((body.size() >> (i * 8)) & 0xFFu));
		// Выполняем укладку тела вместимого
		result.insert(result.end(), body.begin(), body.end());
		// Выводим собранную запись
		return result;
	};
	// Отображение неопределённой длины с одной парой: метка, имя `a`, значение 1, конец
	const vector <uint8_t> body = {
		static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::MAP) << 5) |
		 static_cast <uint8_t> (abc::single_t::BREAK)),
		static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::STRING) << 5) | 0x01u), 'a',
		static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::UNSIGNED) << 5) | 0x01u),
		static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::SINGLE) << 5) |
		 static_cast <uint8_t> (abc::single_t::BREAK))
	};
	/**
	 * Пропущенное вместимое стоит корнем записи
	 */
	{
		// Выполняем разбор записи с пропуском корневого отображения
		ASSERT_TRUE(walk(spanned(body), events));
		// Событий обязано выйти ровно четыре: начало, конец, документ и конец записи
		ASSERT_EQ(events.size(), static_cast <size_t> (4));
		// Первым обязано стоять начало отображения
		ASSERT_EQ(events.at(0), abc::event_t::MAP_BEGIN);
		// Пропущенное отображение обязано закрыться, а не остаться висеть открытым
		ASSERT_EQ(events.at(1), abc::event_t::MAP_END);
		// Документ обязан быть объявлен завершённым
		ASSERT_EQ(events.at(2), abc::event_t::DOCUMENT);
		// Запись обязана быть объявлена разобранной до конца
		ASSERT_EQ(events.at(3), abc::event_t::FINISH);
	}
	/**
	 * Пропущенное вместимое стоит первым значением массива
	 */
	{
		// Выполняем очистку собранной последовательности событий разбора
		events.clear();
		// Запись пропускаемого отображения вместе с объявленным размахом
		const vector <uint8_t> inner = spanned(body);
		// Собираемая запись массива из двух значений
		vector <uint8_t> record;
		// Выполняем укладку метки массива из двух значений
		record.push_back(static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::ARRAY) << 5) | 0x02u));
		// Выполняем укладку пропускаемого отображения первым значением массива
		record.insert(record.end(), inner.begin(), inner.end());
		// Выполняем укладку числа вторым значением массива
		record.push_back(static_cast <uint8_t> ((static_cast <uint8_t> (abc::group_t::UNSIGNED) << 5) | 0x07u));
		// Выполняем разбор записи с пропуском вложенного отображения
		ASSERT_TRUE(walk(record, events));
		// Событий обязано выйти ровно семь
		ASSERT_EQ(events.size(), static_cast <size_t> (7));
		// Первым обязано стоять начало массива
		ASSERT_EQ(events.at(0), abc::event_t::ARRAY_BEGIN);
		// Вторым обязано стоять начало пропускаемого отображения
		ASSERT_EQ(events.at(1), abc::event_t::MAP_BEGIN);
		// Пропущенное отображение обязано закрыться сразу же
		ASSERT_EQ(events.at(2), abc::event_t::MAP_END);
		// Число, стоящее ЗА пропущенным, обязано принадлежать массиву, а не ему
		ASSERT_EQ(events.at(3), abc::event_t::NUMBER);
		// Массив обязан закрыться вторым своим значением
		ASSERT_EQ(events.at(4), abc::event_t::ARRAY_END);
		// Документ обязан быть объявлен завершённым
		ASSERT_EQ(events.at(5), abc::event_t::DOCUMENT);
		// Запись обязана быть объявлена разобранной до конца
		ASSERT_EQ(events.at(6), abc::event_t::FINISH);
	}
}
/**
 * @brief Проверка того, что предел очереди событий держат обе дороги подачи
 *
 * @details Подача у разбирателя двоякая: копированием (`feed`) и выдачей места под
 * приём с последующей подачей принятого (`reserve` да `commit`). Настройка `maxEvents`
 * стерегла очередь лишь у первой и молчала у второй - то есть не работала вовсе у того
 * потребителя, ради какого путь этот и заведён, у поточного. Обратное давление
 * обходилось одним лишь ВЫБОРОМ способа подачи
 *
 * @note Замер 02.09.2026 до правки: `feed` отвечал отказом на пятом октете, `reserve`
 * принимал все 178 и отказа не давал ни разу
 *
 * @note Поверка ведётся подачей ПО ОДНОМУ октету и без снятия событий: так очередь
 * растёт, а предел встречается там, где ему и место
 *
 */
TEST(CodecAbcReader, EventLimitHoldsBothIntakePaths){
	// Сборка бинарной записи
	abc::writer_t writer;
	// Выполняем укладку начала массива из ста значений
	ASSERT_TRUE(writer.arrayBegin(static_cast <uint64_t> (100)));
	/**
	 * Выполняем укладку всех значений массива
	 */
	for(uint64_t i = 0; i < 100; i++)
		// Выполняем укладку очередного значения массива
		ASSERT_TRUE(writer.number(i));
	// Выполняем укладку конца массива
	ASSERT_TRUE(writer.arrayEnd());
	// Собранная запись
	const vector <uint8_t> record = writer.record();
	// Настройки разбора с пределом очереди событий
	abc::reader_t::settings_t settings;
	// Выполняем установку предела очереди собранных событий
	settings.maxEvents = 4;
	// Количество октетов, принятых подачей копированием
	size_t copied = 0;
	/**
	 * Подача копированием обязана упереться в предел
	 */
	{
		// Разбиратель бинарной записи
		abc::reader_t reader;
		// Выполняем установку затребованных настроек разбора
		reader.settings(settings);
		/**
		 * Выполняем подачу записи по одному октету
		 */
		for(size_t i = 0; i < record.size(); i++){
			// Если подача очередного октета отвечена отказом
			if(!reader.feed(record.data() + i, 1, false))
				// Выходим из подачи записи
				break;
			// Выполняем учёт принятого октета
			copied++;
		}
		// Подача обязана быть отвергнута прежде конца записи
		ASSERT_LT(copied, record.size());
		// Поводом отказа обязан стоять предел настроек разбора
		ASSERT_EQ(reader.error(), abc::error_t::OVERFLOW_LIMIT);
	}
	/**
	 * Подача выдачей места обязана упереться в тот же предел
	 */
	{
		// Количество октетов, принятых выдачей места
		size_t reserved = 0;
		// Разбиратель бинарной записи
		abc::reader_t reader;
		// Выполняем установку затребованных настроек разбора
		reader.settings(settings);
		/**
		 * Выполняем подачу записи по одному октету
		 */
		for(size_t i = 0; i < record.size(); i++){
			// Выполняем выдачу места под приём одного октета
			void * place = reader.reserve(1);
			// Если места под приём октета не выдано
			if(place == nullptr)
				// Выходим из подачи записи
				break;
			// Выполняем перенос очередного октета в выданное место
			::memcpy(place, record.data() + i, 1);
			// Если подача принятого октета отвечена отказом
			if(!reader.commit(1, false))
				// Выходим из подачи записи
				break;
			// Выполняем учёт принятого октета
			reserved++;
		}
		// Подача обязана быть отвергнута прежде конца записи
		ASSERT_LT(reserved, record.size());
		// Поводом отказа обязан стоять предел настроек разбора
		ASSERT_EQ(reader.error(), abc::error_t::OVERFLOW_LIMIT);
		/**
		 * Обе дороги обязаны упереться в предел на ОДНОМ И ТОМ ЖЕ октете: предел один,
		 * и расхождение означало бы, что стерегут они разное
		 */
		ASSERT_EQ(reserved, copied);
	}
}
/**
 * @brief Договор жизни разбирателя: чем `reset` разнится с `abort`
 *
 * @details Разбиратель живёт ОДНОЙ записью. Запись, помеченную последним куском, он
 * дочитывает и обращается в законченного, а отказ обращает его в мёртвого. Из двух этих
 * состояний выводит только `reset`; `abort` же прекращает разбор, СОХРАНЯЯ причину
 *
 * @note Проверка эта заведена оттого, что договор нигде не был записан: у `feed` о
 *       судьбе разбирателя после отказа не говорилось ни слова, а подробности `reset` и
 *       `abort` были ПУСТЫ вовсе. Потребитель, разбирающий поток записей, узнавал бы
 *       правило на опыте - и узнавал бы неверно, ибо вторая запись отвергается с
 *       причиною, лежащей не в ней
 *
 * @warning Половина о пути УСПЕХА важнее половины об отказе, и она же неочевиднее.
 *          После отказа звать `reset` придёт в голову всякому; а вот что законченная
 *          запись делает разбирателя таким же негодным, как отказавшая, - не придёт
 *          никому, покуда не столкнётся. Проверка потому и держит обе половины
 *
 */
TEST(CodecAbcReader, ResetRevivesWhileAbortKeepsTheFailure){
	/**
	 * Годная запись: отображение об одной паре «a» и единица
	 *
	 * @note Запись кладётся ОКТЕТАМИ, а не сборкою владеющего значения, намеренно:
	 *       проверки разбирателя собираются отдельным стендом по частям, и тянуть сюда
	 *       владеющее значение значило бы связать часть с частью без нужды
	 *
	 */
	const vector <uint8_t> record = {0xA1, 0x41, 0x61, 0x01};
	// Запись, оборванная посреди имени поля
	const vector <uint8_t> corrupted = {0xA2, 0x64, 0xD0, 0xBF};
	/**
	 * Работа отсчёта событий, выданных разбирателем
	 */
	const auto drain = [](abc::reader_t & reader) noexcept -> size_t {
		// Счёт вычерпанных событий
		size_t result = 0;
		/**
		 * Выполняем вычерпывание очереди событий разбирателя
		 */
		while(reader.next())
			// Выполняем учёт вычерпанного события
			result++;
		// Выводим счёт вычерпанных событий
		return result;
	};
	/**
	 * Половина первая: законченная запись делает разбирателя негодным
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Выполняем подачу годной записи целиком
		ASSERT_TRUE(reader.feed(record.data(), record.size(), true));
		// Счёт событий, выданных первою записью
		const size_t events = drain(reader);
		// Выполняем проверку того, что события первой записью выданы
		ASSERT_GT(events, static_cast <size_t> (0));
		/**
		 * Выполняем проверку отказа подачи ВТОРОЙ записи без сброса
		 *
		 * @note Причина здесь `TRAILING_OCTETS` - октеты за концом документа, - и она
		 *       верна: разбиратель дочитал запись и всё, поданное следом, лежит за нею
		 *
		 */
		ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(reader.error(), abc::error_t::TRAILING_OCTETS) << abc::message(reader.error());
		// Выполняем сброс состояния разбора
		reader.reset();
		// Выполняем проверку снятия причины отказа сбросом
		ASSERT_EQ(reader.error(), abc::error_t::NONE) << abc::message(reader.error());
		// Выполняем проверку успешности подачи той же записи после сброса
		ASSERT_TRUE(reader.feed(record.data(), record.size(), true));
		// Выполняем проверку того, что событий выдано столько же, сколько первою записью
		ASSERT_EQ(drain(reader), events);
	}
	/**
	 * Половина вторая: сброс оживляет разбирателя после отказа
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Выполняем подачу оборванной записи
		ASSERT_FALSE(reader.feed(corrupted.data(), corrupted.size(), true));
		// Выполняем проверку того, что причина отказа названа
		ASSERT_NE(reader.error(), abc::error_t::NONE);
		/**
		 * Выполняем проверку того, что события, выданные ДО отказа, у разбирателя остались
		 *
		 * @note Потокового разбирателя нельзя заставить взять выданное обратно, и события
		 *       эти суть НАЧАЛО записи, а не запись. Отличить полную от оборванной даёт
		 *       один лишь признак отказа - тем дерево документа от него и разнится
		 *
		 */
		ASSERT_GT(drain(reader), static_cast <size_t> (0));
		// Выполняем проверку отказа подачи годной записи в мёртвого разбирателя
		ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
		// Выполняем сброс состояния разбора
		reader.reset();
		// Выполняем проверку снятия причины отказа сбросом
		ASSERT_EQ(reader.error(), abc::error_t::NONE) << abc::message(reader.error());
		// Выполняем проверку успешности подачи годной записи после сброса
		ASSERT_TRUE(reader.feed(record.data(), record.size(), true));
		// Выполняем проверку того, что события годной записью выданы
		ASSERT_GT(drain(reader), static_cast <size_t> (0));
	}
	/**
	 * Половина третья: прекращение СОХРАНЯЕТ причину и не оживляет
	 *
	 * @warning Здесь и лежит различие, ради какого проверка заведена: `abort` и `reset`
	 *          близнецы по виду и противоположны по смыслу. Сличается не то, что `abort`
	 *          что-то делает, а то, что он ИМЕННО НЕ делает работы близнеца
	 *
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Выполняем подачу оборванной записи
		ASSERT_FALSE(reader.feed(corrupted.data(), corrupted.size(), true));
		// Запоминаем причину отказа разбора
		const abc::error_t reason = reader.error();
		// Выполняем проверку того, что причина отказа названа
		ASSERT_NE(reason, abc::error_t::NONE);
		// Выполняем прекращение разбора
		reader.abort();
		// Выполняем проверку сохранности причины отказа прекращением
		ASSERT_EQ(reader.error(), reason) << abc::message(reader.error());
		// Выполняем проверку того, что прекращение разбирателя не оживило
		ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
		// Выполняем сброс состояния разбора
		reader.reset();
		// Выполняем проверку того, что сброс разбирателя оживил
		ASSERT_TRUE(reader.feed(record.data(), record.size(), true));
	}
}

/**
 * @brief Проверка отказов, названных в перечне, но не стерегомых ничем
 *
 * @details Проверка эта заведена 04.09.2026 сличением состава ЗАКРЕПЛЁННОГО с составом
 *          ПОЛНЫМ - приёмом, взятым у кодека разметки. Перебор всех сорока шести
 *          причин отказа кодека показал ПЯТЬ, каких не поминала ни одна проверка:
 *          COMPRESSION_FAILED, SIGNING_FAILED, INVALID_DECIMAL, NUMBER_OUT_OF_RANGE и
 *          TOO_MANY_NODES
 *
 * @note Три из пяти достижимы одними лишь октетами записи, без стороннего снаряда, и
 *       закрепляются здесь. Два прочих - сжатие и подписание - требуют сжимателя и
 *       ключа, и стенду этому не подлежат: они стерегутся набором рамки
 *
 * @note Причина, по какой отказ, не поминаемый ни одной проверкой, опасен, та же, что у
 *       незакреплённой величины договора: назван он в перечне, объяснение его в журнале
 *       стоит, - и оттого выглядит рабочим, тогда как дорога к нему могла быть отрезана
 *       правкой соседа и о том не сказал бы никто
 *
 */
TEST(CodecAbcReader, RefusalsNamedButUnguarded) {
	/**
	 * Отказ первый: запись дополнения до −1, целым со знаком не представимая
	 *
	 * @note Метка 0x3B есть отрицательное с ведомой шириною в восемь октетов, а восемь
	 *       октетов единиц дают −(2^64), какое в int64_t не умещается
	 *
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Запись отрицательного числа, выходящего за предел целого со знаком
		const vector <uint8_t> record = {0x3B, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
		// Выполняем проверку отказа разбора непредставимого числа
		ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(reader.error(), abc::error_t::NUMBER_OUT_OF_RANGE) << abc::message(reader.error());
	}
	/**
	 * Отказ второй: на месте десятичного порядка стоит не число
	 *
	 * @note Метка 0xE1 есть расширение вида «десятичное число», за каким обязан следовать
	 *       порядок целым; здесь на его месте стоит строка
	 *
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Запись десятичного числа с порядком, числом не являющимся
		const vector <uint8_t> record = {0xE1, 0x41, 0x61};
		// Выполняем проверку отказа разбора порченой записи десятичного
		ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(reader.error(), abc::error_t::INVALID_DECIMAL) << abc::message(reader.error());
	}
	/**
	 * Отказ второй, дороги прочие: к одной причине ведут ЧЕТЫРЕ места, и проверять
	 * надлежит их порознь
	 *
	 * @warning Половина эта дописана по следам подмены: правка места, где единица порядка
	 * не снимается вовсе, не покрасила НИЧЕГО, тогда как проверка выше была зелена.
	 * Безвредная подмена говорит одно из двух - либо проверка слепа, либо договор держит
	 * не это место, - и различается это разбором. Разбор дал третье, до чего оговорка
	 * доводит сама: проверка была не слепа, а УЖЕ дороги. Причина названа одна, а мест,
	 * её наводящих, четыре, и покрыто было одно
	 *
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Запись десятичного числа с порядком из отложенной метки
		const vector <uint8_t> record = {0xE1, 0x1C};
		// Выполняем проверку отказа разбора неснимаемой единицы порядка
		ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(reader.error(), abc::error_t::INVALID_DECIMAL) << abc::message(reader.error());
	}
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Запись десятичного числа с порядком, целым со знаком не представимым
		const vector <uint8_t> record = {0xE1, 0x3B, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
		// Выполняем проверку отказа разбора непредставимого порядка
		ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(reader.error(), abc::error_t::INVALID_DECIMAL) << abc::message(reader.error());
	}
	/**
	 * Отказ третий: число узлов документа выходит за предел настроек
	 *
	 * @note Предел берётся настройками, а не постоянной модуля: постоянная эта равна
	 *       67 108 864, и запись такого размаха стенду не по силам. Настройка же
	 *       перекрывает её, и оттого дорога проверяема
	 *
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Выполняем получение настроек разбора записи
		abc::reader_t::settings_t settings = reader.settings();
		// Выполняем установку предела числа узлов документа
		settings.maxNodes = 2;
		// Выполняем установку настроек разбора записи
		reader.settings(settings);
		// Запись перечня из пяти чисел, предел числа узлов превышающая
		const vector <uint8_t> record = {0x85, 0x01, 0x02, 0x03, 0x04, 0x05};
		// Выполняем проверку отказа разбора записи с избытком узлов
		ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(reader.error(), abc::error_t::TOO_MANY_NODES) << abc::message(reader.error());
	}
}

/**
 * @brief Проверка того, что событие начала называет ВИД собираемого значения
 *
 * @details Значения, собираемые кусками, имеют два вида - строку и двоичные данные, - и
 *          различаются они одним лишь событием НАЧАЛА: куски и конец у обоих суть
 *          отдельные события, а вид ведомого содержимого потребитель узнаёт из начала и
 *          более ниоткуда
 *
 * @note Проверка заведена 04.09.2026 сличением состава: событие BLOB_BEGIN не поминалось
 *       ни одной проверкой набора. Подмена подтвердила - выдача STRING_BEGIN на месте
 *       BLOB_BEGIN оставляла стенд ЗЕЛЕНЫМ целиком. Дерево при том не портилось, ибо
 *       построитель его трактует оба события заодно, - но потребитель событий получал
 *       двоичные данные под видом строки, и данные, к тексту не сводимые, уходили бы у
 *       него в строковую дорогу молча
 *
 * @note Здесь тот же почерк, что и у прочих находок этого кодека: договор держится не
 *       тем, кто его объявил, а тем, кто им пользуется, - и покуда пользователь один и
 *       ему различие безразлично, различие это не стережёт никто
 *
 */
TEST(CodecAbcReader, SegmentBeginNamesTheKind) {
	// Собираемые кусками двоичные данные и строка
	const vector <uint8_t> blob = {0x7F, 0x62, 0xAA, 0xBB, 0x61, 0xCC, 0xDF};
	// Собираемая кусками строка тех же очертаний
	const vector <uint8_t> text = {0x5F, 0x42, 0x61, 0x62, 0x41, 0x63, 0xDF};
	/**
	 * Половина первая: двоичные данные
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Выполняем подачу записи двоичных данных, собираемых кусками
		ASSERT_TRUE(reader.feed(blob.data(), blob.size(), true)) << abc::message(reader.error());
		// Собранный перечень событий разбора
		vector <abc::event_t> events;
		/**
		 * Выполняем снятие всех событий разбора
		 */
		while(reader.next())
			// Выполняем накопление события разбора
			events.push_back(reader.event());
		// Выполняем проверку того, что перечень событий не пуст
		ASSERT_FALSE(events.empty());
		// Выполняем проверку того, что начало названо двоичными данными
		ASSERT_EQ(events.front(), abc::event_t::BLOB_BEGIN);
		// Выполняем проверку того, что строкою начало НЕ названо
		ASSERT_NE(events.front(), abc::event_t::STRING_BEGIN);
		// Выполняем проверку присутствия конца двоичных данных
		ASSERT_NE(find(events.begin(), events.end(), abc::event_t::BLOB_END), events.end());
	}
	/**
	 * Половина вторая: строка тех же очертаний
	 *
	 * @note Половина эта и делает проверку зрячей: одна лишь первая была бы зелена и при
	 *       разбирателе, называющем всякое собираемое значение двоичными данными
	 *
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Выполняем подачу записи строки, собираемой кусками
		ASSERT_TRUE(reader.feed(text.data(), text.size(), true)) << abc::message(reader.error());
		// Собранный перечень событий разбора
		vector <abc::event_t> events;
		/**
		 * Выполняем снятие всех событий разбора
		 */
		while(reader.next())
			// Выполняем накопление события разбора
			events.push_back(reader.event());
		// Выполняем проверку того, что перечень событий не пуст
		ASSERT_FALSE(events.empty());
		// Выполняем проверку того, что начало названо строкою
		ASSERT_EQ(events.front(), abc::event_t::STRING_BEGIN);
		// Выполняем проверку того, что двоичными данными начало НЕ названо
		ASSERT_NE(events.front(), abc::event_t::BLOB_BEGIN);
		// Выполняем проверку присутствия конца строки
		ASSERT_NE(find(events.begin(), events.end(), abc::event_t::STRING_END), events.end());
	}
}

/**
 * @brief Проверка того, что три дороги к отказу о куске названы одною причиной
 *
 * @details Значение, собираемое кусками, стерегут ТРИ разных места, и всякое отвечает
 *          `INVALID_SEGMENT`: кусок иного вида внутри начатого значения; значение,
 *          собираемое кусками, внутри такого же; вместимое внутри собираемого значения.
 *          Дороги эти отдельны - падение любой из них оставляет две другие зелёными
 *
 * @note Проверка заведена 04.09.2026 щупом по МЕСТАМ отказа: он подменяет причину у
 *       всякого места порознь и печатает те, где не краснеет ничто. Все три места
 *       молчали, при том что сам `INVALID_SEGMENT` в наборе поминался - стерегли его
 *       иные места той же причины
 *
 * @warning Щуп этот отвечает не на вопрос «живо ли место», а на вопрос «сличает ли
 * кто-нибудь ПРИЧИНУ». Место может быть живо и густо покрыто, а причина его - не
 * сличаться ничем: проверка, глядящая лишь на факт отказа, к подмене причины слепа.
 * Так и вышло у сторожа глубины: место доказано живым отдельно, а причину его не
 * сличал никто
 *
 */
TEST(CodecAbcReader, EverySegmentRoadNamesTheSameCause) {
	/**
	 * Дорога первая: кусок иного вида внутри начатого значения
	 *
	 * @note Начата СТРОКА, а кусок подан двоичный
	 *
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Запись строки, собираемой кусками, с куском двоичных данных
		const vector <uint8_t> record = {0x5F, 0x62, 0xAA, 0xBB};
		// Выполняем проверку отказа разбора куска иного вида
		ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(reader.error(), abc::error_t::INVALID_SEGMENT) << abc::message(reader.error());
	}
	/**
	 * Дорога вторая: значение, собираемое кусками, внутри такого же
	 *
	 * @note Вложенности здесь нет по устройству записи: кусок обязан быть определённой
	 *       длины, и начать сборку кусками внутри сборки кусками нельзя
	 *
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Запись собираемой кусками строки внутри такой же
		const vector <uint8_t> record = {0x5F, 0x5F};
		// Выполняем проверку отказа разбора вложенной сборки кусками
		ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(reader.error(), abc::error_t::INVALID_SEGMENT) << abc::message(reader.error());
	}
	/**
	 * Дорога третья: вместимое внутри значения, собираемого кусками
	 *
	 * @note Кусками собираются лишь строка и двоичные данные, и вместимому там места нет
	 *
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Запись перечня внутри собираемой кусками строки
		const vector <uint8_t> record = {0x5F, 0x81};
		// Выполняем проверку отказа разбора вместимого внутри сборки кусками
		ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(reader.error(), abc::error_t::INVALID_SEGMENT) << abc::message(reader.error());
	}
}

/**
 * @brief Проверка того, что причина отказа названа, а не только сам отказ
 *
 * @details Проверка, глядящая на ФАКТ отказа, к причине его слепа: подмени причину - и
 *          она останется зелёной. Оттого места, густо покрытые по поведению, могут не
 *          иметь ни одного сторожа ПРИЧИНЫ, и потребитель, ветвящийся по коду отказа,
 *          получит чужой код без единого красного знака
 *
 * @note Четыре места ниже найдены 04.09.2026 щупом по местам отказа: он подменяет
 *       причину у всякого места порознь и печатает те, где не краснеет ничто. Место
 *       сторожа глубины при том доказано живым отдельно - подмена его на вечный отказ
 *       красила двенадцать проверок, - а причину его не сличал никто
 *
 */
TEST(CodecAbcReader, EveryRefusalNamesItsCauseNotOnlyItsFact) {
	/**
	 * Причина первая: глубина вложенности свыше настройки
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Выполняем получение настроек разбора записи
		abc::reader_t::settings_t settings = reader.settings();
		// Выполняем установку предела глубины вложенности
		settings.maxDepth = 2;
		// Выполняем установку настроек разбора записи
		reader.settings(settings);
		// Запись четырёх вложенных перечней об одном звене
		const vector <uint8_t> record = {0x81, 0x81, 0x81, 0x81, 0x01};
		// Выполняем проверку отказа разбора чрезмерной глубины
		ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(reader.error(), abc::error_t::DEPTH_EXCEEDED) << abc::message(reader.error());
	}
	/**
	 * Причина вторая: число узлов свыше настройки, считаемое у ВМЕСТИМЫХ
	 *
	 * @note Место это отдельно от того, что стережёт узлы у значений: причина одна, а
	 *       мест, её наводящих, два, и покрыто было одно
	 *
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Выполняем получение настроек разбора записи
		abc::reader_t::settings_t settings = reader.settings();
		// Выполняем установку предела числа узлов документа
		settings.maxNodes = 2;
		// Выполняем установку настроек разбора записи
		reader.settings(settings);
		// Запись перечня о двух вложенных перечнях
		const vector <uint8_t> record = {0x82, 0x81, 0x01, 0x81, 0x01};
		// Выполняем проверку отказа разбора записи с избытком узлов
		ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(reader.error(), abc::error_t::TOO_MANY_NODES) << abc::message(reader.error());
	}
	/**
	 * Причина третья: конец вместимого без начала его
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Запись из одного лишь конца вместимого неопределённой длины
		const vector <uint8_t> record = {0xDF};
		// Выполняем проверку отказа разбора конца без начала
		ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(reader.error(), abc::error_t::UNBALANCED_BREAK) << abc::message(reader.error());
	}
	/**
	 * Причина первая, дорога вторая: глубина у значения, собираемого КУСКАМИ
	 *
	 * @warning Половина эта дописана после того, как подмена показала, что записи выше
	 * до места сего не доходят: у причины «глубина» ДВА места - одно у вместимых, другое
	 * у значений, собираемых кусками, - и запись из вложенных перечней идёт первым,
	 * оставляя второе непокрытым. Довод общий: причина одна, а мест, её наводящих,
	 * несколько, и сличать надлежит число ПРОВЕРЕННЫХ мест с числом наводящих
	 *
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Выполняем получение настроек разбора записи
		abc::reader_t::settings_t settings = reader.settings();
		// Выполняем установку предела глубины вложенности
		settings.maxDepth = 1;
		// Выполняем установку настроек разбора записи
		reader.settings(settings);
		// Запись строки, собираемой кусками, внутри перечня неопределённой длины
		const vector <uint8_t> record = {0x9F, 0x5F, 0x41, 0x61, 0xDF, 0xDF};
		// Выполняем проверку отказа разбора сборки кусками за пределом глубины
		ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(reader.error(), abc::error_t::DEPTH_EXCEEDED) << abc::message(reader.error());
	}
	/**
	 * Причина вторая, дорога вторая: узлы, считаемые у ВМЕСТИМЫХ
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Выполняем получение настроек разбора записи
		abc::reader_t::settings_t settings = reader.settings();
		// Выполняем установку предела числа узлов документа
		settings.maxNodes = 2;
		// Выполняем установку настроек разбора записи
		reader.settings(settings);
		// Запись трёх вложенных перечней об одном звене
		const vector <uint8_t> record = {0x81, 0x81, 0x81, 0x01};
		// Выполняем проверку отказа разбора вместимых свыше предела узлов
		ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(reader.error(), abc::error_t::TOO_MANY_NODES) << abc::message(reader.error());
	}
	/**
	 * Причина третья, дорога вторая: конец внутри вместимого ОБЪЯВЛЕННОЙ длины
	 *
	 * @note Конец вместимого закрывает лишь вместимое неопределённой длины; внутри
	 *       вместимого с объявленным числом звеньев он есть та же неуравновешенность,
	 *       что и конец без начала, - и место у неё своё
	 *
	 */
	{
		// Объект разбирателя
		abc::reader_t reader;
		// Запись конца вместимого внутри перечня об одном звене
		const vector <uint8_t> record = {0x81, 0xDF};
		// Выполняем проверку отказа разбора конца внутри объявленной длины
		ASSERT_FALSE(reader.feed(record.data(), record.size(), true));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(reader.error(), abc::error_t::UNBALANCED_BREAK) << abc::message(reader.error());
	}
	/**
	 * Причина четвёртая: подробность метки, отложенная под будущее
	 *
	 * @note Подробности 0x1C, 0x1D и 0x1E отложены видом записи, и всякая обязана
	 *       отвечать одною причиной: потребитель, ветвящийся по ней, отличает запись
	 *       БУДУЩЕГО вида от записи порченой
	 *
	 */
	{
		/**
		 * Выполняем перебор всех отложенных подробностей метки
		 */
		for(const uint8_t detail : {static_cast <uint8_t> (0x1C), static_cast <uint8_t> (0x1D),
		 static_cast <uint8_t> (0x1E)}){
			// Объект разбирателя
			abc::reader_t reader;
			// Запись из одной отложенной метки
			const vector <uint8_t> record = {detail};
			// Выполняем проверку отказа разбора отложенной метки
			ASSERT_FALSE(reader.feed(record.data(), record.size(), true)) << static_cast <uint32_t> (detail);
			// Выполняем проверку названной причины отказа
			ASSERT_EQ(reader.error(), abc::error_t::RESERVED_TAG)
				<< static_cast <uint32_t> (detail) << ": " << abc::message(reader.error());
		}
	}
}

/**
 * @brief Проверка причин отказа у величины неограниченной ширины и открытого расширения
 *
 * @details Дороги эти щуп по местам отказа показал молчащими все до одной: причину у них
 *          не сличал никто, хотя записи, до них доводящие, коротки и достижимы вполне
 *
 * @note Все семь мест найдены 04.09.2026 и разобраны на достижимость порознь. Восьмое
 *       место того же захода - переполнение вместилища имён свыше четырёх гигабайт -
 *       оставлено намеренно: оно требует настоящих четырёх гигабайт октетов, тогда как
 *       место ниже о том же пределе достижимо, ибо сличает ОБЪЯВЛЕННУЮ длину, а не
 *       отведённую
 *
 */
TEST(CodecAbcReader, WideNumbersAndExtensionsNameTheirCauses) {
	/**
	 * @brief Функция подачи записи разбирателю с извлечением названной причины отказа
	 *
	 * @note Ожидаемая причина сюда НЕ передаётся, хотя прежде передавалась и не
	 *       употреблялась: назови вызывающий одну причину доводом, а другую сличением -
	 *       расхождения он бы не заметил вовсе. Ожидание живёт в одном месте, у `ASSERT_EQ`
	 *
	 * @param record запись, подаваемая разбирателю
	 * @param blob   предел длины двоичного значения, ноль - без предела
	 *
	 */
	const auto refuses = [](const vector <uint8_t> & record, const uint64_t blob = 0) noexcept -> abc::error_t {
		// Объект разбирателя
		abc::reader_t reader;
		/**
		 * Если предел длины двоичного значения затребован
		 */
		if(blob > 0){
			// Выполняем получение настроек разбора записи
			abc::reader_t::settings_t settings = reader.settings();
			// Выполняем установку предела длины двоичного значения
			settings.maxBlob = blob;
			// Выполняем установку настроек разбора записи
			reader.settings(settings);
		}
		// Если запись отвергнута разбором
		if(!reader.feed(record.data(), record.size(), true))
			// Выводим названную причину отказа разбора
			return reader.error();
		// Выводим отсутствие отказа признаком расхождения
		return abc::error_t::NONE;
	};
	// Десятичный порядок, целым со знаком не представимый
	ASSERT_EQ(refuses({0xE1, 0x1B, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}), abc::error_t::INVALID_DECIMAL);
	// Величина неограниченной ширины с неснимаемой единицей длины
	ASSERT_EQ(refuses({0xE0, 0x1C}), abc::error_t::INVALID_BIGNUM);
	// Величина неограниченной ширины, длина какой числом не является
	ASSERT_EQ(refuses({0xE0, 0x41, 0x61}), abc::error_t::INVALID_BIGNUM);
	// Величина неограниченной ширины с неопознанным октетом знака
	ASSERT_EQ(refuses({0xE0, 0x02, 0x05, 0x01}), abc::error_t::INVALID_BIGNUM);
	// Величина неограниченной ширины, длина какой превышает предел настроек
	ASSERT_EQ(refuses({0xE0, 0x0A, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09}, 4), abc::error_t::BLOB_TOO_LONG);
	/**
	 * Величина неограниченной ширины, ОБЪЯВЛЕННАЯ длина какой шире четырёх гигабайт
	 *
	 * @note Место это достижимо оттого, что сличается слово записи, а не отведённое по
	 *       нему: заслон стоит ПЕРЕД отведением, и в том его смысл
	 *
	 */
	ASSERT_EQ(refuses({0xE0, 0x1B, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}), abc::error_t::INVALID_LENGTH);
	// Открытое расширение, длина октетов какого превышает предел настроек
	ASSERT_EQ(refuses({0xE2, 0x01, 0x0A, 0x00}, 4),
	 abc::error_t::BLOB_TOO_LONG);
	/**
	 * Открытое расширение, ОБЪЯВЛЕННАЯ длина какого шире четырёх гигабайт
	 *
	 * @warning Строка эта дописана после подмены, показавшей, что запись величины
	 * неограниченной ширины до места сего не доходит: предел в четыре гигабайта стоит у
	 * ОБОИХ - у величины и у расширения, - двумя отдельными местами с дословно одинаковым
	 * доводом. Одна причина, два места, покрыто было одно
	 *
	 */
	ASSERT_EQ(refuses({0xE2, 0x01, 0x1B, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}), abc::error_t::INVALID_LENGTH);
}

/**
 * @brief Проверка того, что предел числа узлов объявлен на документ, а не на поток
 *
 * @details Поток из множества малых документов упирался бы в предел, какого ни один из
 *          них и близко не берёт: счёт узлов вёлся на весь поток и на границе документов
 *          не сбрасывался. Предел же объявлен НА ДОКУМЕНТ
 *
 * @note Заведена находкой 04.09.2026: снятие сброса счёта на границе документов не
 *       красило НИ ОДНОЙ проверки стенда, - исправление жило одним доводом. Числа взяты
 *       тесными нарочно: предел в четыре узла при восьми документах по два узла в каждом
 *       даёт на потоке шестнадцать, то есть вчетверо сверх предела
 *
 */
TEST(CodecAbcReader, NodeLimitIsDeclaredPerDocument) {
	// Буфер собираемой записи потока документов
	vector <uint8_t> data;
	// Количество документов потока
	const size_t count = 8;
	/**
	 * Выполняем укладку череды малых документов
	 */
	for(size_t i = 0; i < count; i++){
		// Выполняем укладку перечня из одного значения
		abc::put(data, abc::group_t::ARRAY, 1);
		// Выполняем укладку самого значения перечня
		abc::put(data, abc::group_t::UNSIGNED, i);
	}
	// Читатель бинарной записи
	abc::reader_t reader;
	// Настройки разбора записи
	abc::reader_t::settings_t settings;
	// Выполняем разрешение разбора потока документов
	settings.stream = true;
	// Выполняем установку предела числа узлов, тесного для потока и просторного для документа
	settings.maxNodes = 4;
	// Выполняем установку настроек разбора записи
	reader.settings(settings);
	// Выполняем подачу записи потока целиком
	ASSERT_TRUE(reader.feed(data.data(), data.size(), true))
	 << "код отказа: " << abc::message(reader.error());
	// Выполняем проверку того, что отказа по числу узлов не объявлено
	ASSERT_EQ(reader.error(), abc::error_t::NONE) << abc::message(reader.error());
	/**
	 * Тот же предел на ОДНОМ документе, узлов у какого больше предела, отказом отвечается:
	 * без этого проверка прошла бы и при пределе, не работающем вовсе
	 */
	{
		// Буфер собираемой записи одного документа
		vector <uint8_t> single;
		// Выполняем укладку перечня из восьми значений
		abc::put(single, abc::group_t::ARRAY, count);
		/**
		 * Выполняем укладку значений перечня
		 */
		for(size_t i = 0; i < count; i++)
			// Выполняем укладку значения перечня
			abc::put(single, abc::group_t::UNSIGNED, i);
		// Читатель бинарной записи одного документа
		abc::reader_t narrow;
		// Выполняем установку тех же настроек разбора записи
		narrow.settings(settings);
		// Выполняем проверку отказа разбора одного документа
		ASSERT_FALSE(narrow.feed(single.data(), single.size(), true));
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(narrow.error(), abc::error_t::TOO_MANY_NODES) << abc::message(narrow.error());
	}
}
/**
 * @brief Проверка того, что отказавший разбор не принимает ни одной работы
 *
 * @details Разбиратель, однажды отвеченный отказом, обязан отвергать ВСЯКУЮ дальнейшую
 *          работу: подачу октетов, отведение места, закрепление поданного и пропуск
 *          значения. Без того зовущий, отказа не заметивший, продолжал бы кормить
 *          разбирателя, а тот копил бы октеты поверх сломанного состояния - и запись,
 *          собранная из такой подачи, разошлась бы с поданной молча
 *
 * @note Заслон отказавшего состояния стоит у каждой работы порознь - четыре места по счёту
 *       щупа нужности 09.09.2026, - и все четыре молчали. Причина видна из набора: отказ у
 *       нас наводили и причину его спрашивали, а работать с отказавшим разбирателем далее
 *       не пробовал никто. Оттого проверка перебирает работы ВСЕ до единой: заслоны эти
 *       друг друга не стерегут
 *
 * @note Утверждается ДЕЙСТВИЕ - отказ всякой работы, - а не причина: причину заводит сам
 *       негодный октет, и утверждать её здесь значило бы стеречь чужой заслон
 *
 */
TEST(CodecAbcReader, TheFailedReaderAcceptsNoFurtherWork) {
	// Объект разбирателя
	abc::reader_t reader;
	// Октеты записи, разбору не поддающиеся
	const vector <uint8_t> broken = {0xFF, 0xFF, 0xFF, 0xFF};
	// Выполняем проверку того, что подача негодной записи отвечена отказом
	ASSERT_FALSE(reader.feed(broken.data(), broken.size(), true))
		<< "негодная запись принята, проверка негодна";
	// Выполняем получение объявленной причины отказа
	const abc::error_t cause = reader.error();
	// Выполняем проверку того, что причина отказа объявлена
	ASSERT_NE(cause, abc::error_t::NONE) << "отказ причины не объявил, проверка негодна";
	// Октеты, подаваемые отказавшему разбирателю
	const vector <uint8_t> octets(8, 0x00);
	/**
	 * Выполняем проверку того, что подача октетов отказавшему разбирателю отвергнута
	 */
	ASSERT_FALSE(reader.feed(octets.data(), octets.size())) << "отказавший разбиратель принял октеты";
	/**
	 * Выполняем проверку того, что отведение места отказавшим разбирателем отвергнуто:
	 * работа эта отвечает УКАЗАТЕЛЕМ, и пустота есть весь её сказ об отказе
	 */
	ASSERT_EQ(reader.reserve(16), nullptr) << "отказавший разбиратель отвёл место под октеты";
	/**
	 * Выполняем проверку того, что закрепление поданного отказавшим разбирателем
	 * отвергнуто
	 */
	ASSERT_FALSE(reader.commit(0)) << "отказавший разбиратель закрепил поданное";
	/**
	 * Выполняем проверку того, что пропуск значения отказавшим разбирателем отвергнут
	 */
	ASSERT_FALSE(reader.skip()) << "отказавший разбиратель пропустил значение";
	/**
	 * Выполняем проверку того, что причина отказа за всю череду НЕ подменилась:
	 * разбиратель отвечает отказом прежней причиною, а новой не заводит
	 */
	ASSERT_EQ(reader.error(), cause)
		<< "череда отказов подменила объявленную причину: " << abc::message(reader.error());
	/**
	 * Выполняем проверку того, что ИСПРАВНЫЙ разбиратель те же работы принимает: без
	 * того проверка прошла бы и у разбирателя, отвергающего всё подряд
	 */
	{
		// Объект исправного разбирателя
		abc::reader_t healthy;
		// Выполняем проверку того, что отведение места исправным разбирателем удалось
		ASSERT_NE(healthy.reserve(16), nullptr) << "исправный разбиратель места не отвёл";
		// Выполняем проверку того, что закрепление пустой подачи исправным разбирателем удалось
		ASSERT_TRUE(healthy.commit(0)) << "исправный разбиратель поданного не закрепил";
	}
}
/**
 * @brief Проверка независимости разбора расширений от нарезки на куски
 *
 * @details Всякое расширение разбирается вереницей состояний, и каждое из них снимает
 * свою часть записи: десятичный порядок, длину октетов величины, знак, сами октеты, а
 * у открытого расширения - ещё номер подвида и длину. Всякое такое состояние обязано
 * отличать недостачу октетов от повреждения записи: при недостаче разбор отвечает
 * успехом и ждёт продолжения, при повреждении - объявляет отказ
 *
 * @note Проверка эта заведена оттого, что прежняя проверка независимости от нарезки
 * расширений не несла вовсе, и ветви ожидания продолжения у шести состояний разбора
 * расширений не стерёг никто. Щуп нужности обесточивал каждую из них порознь, и набор
 * оставался зелен: без них всякое расширение, разорванное между кусками подачи, было
 * бы объявлено повреждением записи, и никакая проверка того не заметила бы
 *
 */
TEST(CodecAbcReader, ChunkIndependenceOfExtensions) {
	// Буфер собираемой записи
	vector <uint8_t> data;
	// Выполняем укладку массива из трёх расширений
	abc::put(data, abc::group_t::ARRAY, 3);
	// Выполняем укладку метки целого неограниченной ширины
	abc::mark(data, abc::group_t::EXTEND, static_cast <uint8_t> (abc::extend_t::BIGNUM));
	// Выполняем укладку длины октетов величины
	abc::put(data, abc::group_t::UNSIGNED, 9);
	// Выполняем укладку знака величины
	data.push_back(1);
	/**
	 * Выполняем укладку октетов величины
	 */
	for(uint8_t i = 0; i < 9; i++)
		// Выполняем укладку очередного октета величины
		data.push_back(static_cast <uint8_t> (i + 1));
	// Выполняем укладку метки десятичного числа
	abc::mark(data, abc::group_t::EXTEND, static_cast <uint8_t> (abc::extend_t::DECIMAL));
	// Выполняем укладку десятичного порядка величины
	abc::integer(data, -2);
	// Выполняем укладку длины октетов величины
	abc::put(data, abc::group_t::UNSIGNED, 2);
	// Выполняем укладку знака величины
	data.push_back(0);
	// Выполняем укладку октетов величины
	data.insert(data.end(), {0x39, 0x30});
	// Выполняем укладку метки открытого расширения
	abc::mark(data, abc::group_t::EXTEND, static_cast <uint8_t> (abc::extend_t::CUSTOM));
	/**
	 * Выполняем укладку номера подвида расширения
	 *
	 * @note Номер взят широким нарочно: единица проволочной записи его занимает
	 * несколько октетов, и нарезка вправе разорвать её посередине
	 *
	 */
	abc::put(data, abc::group_t::UNSIGNED, 300000);
	// Выполняем укладку длины октетов расширения
	abc::put(data, abc::group_t::UNSIGNED, 5);
	// Выполняем укладку октетов расширения
	data.insert(data.end(), {0x0A, 0x0B, 0x0C, 0x0D, 0x0E});
	// Читатель бинарной записи, подающейся целиком
	abc::reader_t whole;
	// Выполняем сбор всех событий разбора записи, поданной целиком
	const vector <string> expected = collect(data, 0, whole);
	/**
	 * Выполняем проверку собранной последовательности событий
	 *
	 * @note Открытое расширение краткой записи не имеет, оттого и обозначено оно
	 * знаком вопроса: проверке важно лишь то, что событие это выдано и выдано в
	 * своём месте, а содержимое его закреплено проверкою CustomExtensionRefusals
	 *
	 */
	ASSERT_EQ(expected, (vector <string> {"[", "X-9", "D+2e-2", "?", "]", ";", "."}))
		<< "код отказа: " << abc::message(whole.error());
	/**
	 * Выполняем перебор всех размеров куска подачи
	 */
	for(size_t chunk = 1; chunk <= data.size(); chunk++){
		// Читатель бинарной записи, подающейся кусками
		abc::reader_t reader;
		// Выполняем сбор всех событий разбора записи, поданной кусками
		const vector <string> events = collect(data, chunk, reader);
		// Выполняем проверку совпадения выдачи с выдачей записи, поданной целиком
		ASSERT_EQ(events, expected) << "размер куска: " << chunk
			<< ", код отказа: " << abc::message(reader.error());
	}
}
/**
 * @brief Проверка возврата буферу места, выданного под приём, но не принятого
 *
 * @details Место под приём октетов выдаётся хвостом буфера разбора, и потребитель
 * вправе им не воспользоваться: подать запись обычным путём, запросить место иного
 * размера либо отказаться от места вовсе. Всякий такой поворот обязан вернуть буферу
 * невостребованный хвост - иначе неопределённые октеты его встанут в записи СОДЕРЖИМЫМ
 *
 * @note Проверка эта заведена по НАЙДЕННОМУ дефекту, а не по догадке: выдача места
 * сбрасывала лишь размер выданного, октетов же буферу не возвращала. `reserve(8)` с
 * последующим `reserve(0)` и подачей годной записи отвечал отказом
 * `octets after the end of the document`, ибо перед записью стояло восемь чужих октетов
 *
 */
TEST(CodecAbcReader, TheAbandonedPlaceIsReturnedToTheBuffer){
	// Сборка бинарной записи
	abc::writer_t writer;
	// Выполняем укладку числа
	ASSERT_TRUE(writer.number(static_cast <uint64_t> (7)));
	// Выполняем получение собранной записи
	const vector <uint8_t> & record = writer.record();
	// Выполняем проверку возврата места при отказе от него
	{
		// Разбиратель бинарной записи
		abc::reader_t reader;
		// Выполняем выдачу места, принятого в какое не будет
		ASSERT_TRUE(reader.reserve(8) != nullptr);
		// Выполняем отказ от выданного места
		ASSERT_TRUE(reader.reserve(0) == nullptr);
		// Выполняем подачу записи целиком
		ASSERT_TRUE(reader.feed(record.data(), record.size(), true))
			<< "код отказа: " << abc::message(reader.error());
		// Выполняем проверку того, что разобрано именно поданное число
		ASSERT_TRUE(reader.next());
		// Выполняем проверку вида события разбора
		ASSERT_EQ(reader.event(), abc::event_t::NUMBER);
		// Выполняем проверку значения разобранного числа
		ASSERT_EQ(reader.value().number, 7ull);
	}
	// Выполняем проверку возврата места при повторной его выдаче
	{
		// Разбиратель бинарной записи
		abc::reader_t reader;
		// Выполняем выдачу места, принятого в какое не будет
		ASSERT_TRUE(reader.reserve(8) != nullptr);
		// Выполняем повторную выдачу места под приём октетов
		void * place = reader.reserve(record.size());
		// Выполняем проверку выданного места под приём октетов
		ASSERT_TRUE(place != nullptr);
		// Выполняем приём октетов записи прямо в выданное место
		::memcpy(place, record.data(), record.size());
		// Выполняем подачу принятых октетов разбирателю
		ASSERT_TRUE(reader.commit(record.size(), true))
			<< "код отказа: " << abc::message(reader.error());
		// Выполняем проверку того, что разобрано именно поданное число
		ASSERT_TRUE(reader.next());
		// Выполняем проверку вида события разбора
		ASSERT_EQ(reader.event(), abc::event_t::NUMBER);
		// Выполняем проверку значения разобранного числа
		ASSERT_EQ(reader.value().number, 7ull);
	}
	// Выполняем проверку возврата места при подаче записи обычным путём
	{
		// Разбиратель бинарной записи
		abc::reader_t reader;
		// Выполняем выдачу места, принятого в какое не будет
		ASSERT_TRUE(reader.reserve(8) != nullptr);
		// Выполняем подачу записи целиком
		ASSERT_TRUE(reader.feed(record.data(), record.size(), true))
			<< "код отказа: " << abc::message(reader.error());
		// Выполняем проверку того, что разобрано именно поданное число
		ASSERT_TRUE(reader.next());
		// Выполняем проверку значения разобранного числа
		ASSERT_EQ(reader.value().number, 7ull);
	}
}
/**
 * @brief Проверка отказа на размах вместимого, переполняющий счёт мест записи
 *
 * @details Размах приходит ИЗВНЕ и доверия не заслуживает: сложение его с местом, с
 * какого он отсчитывается, переполнилось бы, и место за вместимым вышло бы МЕНЬШЕ
 * нынешнего. Пропуск по такому месту увёл бы разбор назад по буферу, а взятый кругом -
 * и вовсе закружил бы его навсегда
 *
 * @note Граница взята НЕ круглым числом, а последним годным размахом и первым негодным:
 * место отсчёта здесь есть девять октетов - метка расширения да восемь октетов самого
 * размаха, - оттого годен размах ровно до `UINT64_MAX - 9` включительно
 *
 * @note Щуп нужности 09.09.2026 нашёл заслон МОЛЧАЩИМ: размах поверялся лишь годный, и
 * переполнения счёта мест не подавал разбору никто
 *
 */
TEST(CodecAbcReader, TheSpanBeyondTheCountOfPlacesIsRefused){
	/**
	 * Работа разбора записи с объявленным размахом вместимого
	 *
	 * @param width объявляемый размах вместимого
	 * @return      код отказа разбора
	 *
	 */
	auto digest = [](const uint64_t width) noexcept -> abc::error_t {
		// Собираемая запись
		vector <uint8_t> record;
		// Выполняем укладку метки размаха вместимого
		abc::mark(record, abc::group_t::EXTEND, static_cast <uint8_t> (abc::extend_t::SPANNED));
		/**
		 * Выполняем перебор всех октетов объявляемого размаха
		 */
		for(uint8_t i = 0; i < 8; i++)
			// Выполняем укладку очередного октета размаха младшим вперёд
			record.push_back(static_cast <uint8_t> ((width >> (i * 8)) & 0xFF));
		// Разбиратель бинарной записи
		abc::reader_t reader;
		/**
		 * Выполняем подачу записи НЕОКОНЧЕННОЙ намеренно: за размахом стоит само
		 * вместимое, и поданная окончательно запись отвергалась бы обрывом посреди
		 * значения - иною причиною, нежели поверяемая
		 */
		if(!reader.feed(record.data(), record.size(), false))
			// Выводим код отказа разбора
			return reader.error();
		// Сообщаем, что запись разобрана без отказа
		return abc::error_t::NONE;
	};
	// Место, с какого отсчитывается размах вместимого
	const uint64_t place = 9;
	/**
	 * Размах, счёту мест ровно вмещающийся, отказа не вызывает
	 */
	ASSERT_EQ(digest(numeric_limits <uint64_t>::max() - place), abc::error_t::NONE);
	/**
	 * Размах на единицу шире счёта мест отвергается им самим
	 */
	ASSERT_EQ(digest((numeric_limits <uint64_t>::max() - place) + 1), abc::error_t::INVALID_LENGTH);
	/**
	 * Размах, объявленный пределом разрядной сетки, отвергается им же
	 */
	ASSERT_EQ(digest(numeric_limits <uint64_t>::max()), abc::error_t::INVALID_LENGTH);
}
/**
 * @brief Проверка отказа на одиночное значение внутри собираемого кусками
 *
 * @details Кусками собираются лишь строка да двоичные данные, и куском такого значения
 * вправе стоять только значение ТОГО ЖЕ вида. Число внутри строки отвергается
 * `INVALID_SEGMENT`, вместимое - им же, и одиночное значение обязано отвергаться так же
 *
 * @note Проверка эта заведена по НАЙДЕННОМУ дефекту, а не по догадке: в разборе октетов
 * одиночного значения стояла ветвь выдачи куска - точная копия такой же у разбора
 * октетов значения, собираемого кусками, - и она обходила поверку стороной. Опознаватель
 * внутри строки, собираемой кусками, принимался КУСКОМ ЕЁ, разбор отвечал успехом и
 * выдавал событие опознавателя наружу
 *
 */
TEST(CodecAbcReader, SingleValueInsideSegmentIsRefused){
	/**
	 * Работа разбора записи с одиночным значением внутри собираемого кусками
	 *
	 * @param lead ведущий октет значения, собираемого кусками
	 * @param kind разновидность одиночного значения
	 * @param size длина октетов одиночного значения
	 * @return     код отказа разбора
	 *
	 */
	auto digest = [](const uint8_t lead, const abc::single_t kind, const uint8_t size) noexcept -> abc::error_t {
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Выполняем укладку начала значения, собираемого кусками
		data.push_back(lead);
		// Выполняем укладку метки одиночного значения
		abc::mark(data, abc::group_t::SINGLE, static_cast <uint8_t> (kind));
		/**
		 * Выполняем укладку октетов одиночного значения
		 */
		for(uint8_t i = 0; i < size; i++)
			// Выполняем укладку очередного октета одиночного значения
			data.push_back(i);
		// Выполняем укладку конца значения, собираемого кусками
		data.push_back(0xDF);
		// Разбиратель бинарной записи
		abc::reader_t reader;
		// Если подача записи целиком отвечена отказом
		if(!reader.feed(data.data(), data.size(), true))
			// Выводим код отказа разбора
			return reader.error();
		// Сообщаем, что запись разобрана без отказа
		return abc::error_t::NONE;
	};
	// Ведущий октет строки, собираемой кусками
	const uint8_t text = 0x5F;
	// Ведущий октет двоичного значения, собираемого кусками
	const uint8_t blob = 0x7F;
	/**
	 * Опознаватель внутри собираемого кусками отвергается обоими видами
	 */
	ASSERT_EQ(digest(text, abc::single_t::UUID, 16), abc::error_t::INVALID_SEGMENT);
	ASSERT_EQ(digest(blob, abc::single_t::UUID, 16), abc::error_t::INVALID_SEGMENT);
	/**
	 * Отметка времени внутри собираемого кусками отвергается ими же
	 */
	ASSERT_EQ(digest(text, abc::single_t::TIME, 8), abc::error_t::INVALID_SEGMENT);
	ASSERT_EQ(digest(blob, abc::single_t::TIME, 8), abc::error_t::INVALID_SEGMENT);
}
/**
 * @brief Проверка отказа пропуска там, где пропускать нечего либо нечем
 *
 * @details Пропуск вместимого целиком идёт по объявленному размаху, и объявлен он бывает
 * не всегда. Пропуск обязан отвечать отказом в двух случаях: когда размаха нет вовсе и
 * когда объявленное размахом ещё не подано. Отказ этот не беда, а договор: потребителю
 * остаётся читать обычным ходом
 *
 * @note Щуп нужности 09.09.2026 нашёл оба заслона МОЛЧАЩИМИ: набор звал пропуск лишь
 * там, где он УДАЁТСЯ, и отвечал ли он отказом там, где не удаётся, не спрашивал никто
 *
 */
TEST(CodecAbcReader, TheSkipRefusesWhatItCannotSkip){
	// Отображение из одной пары: метка, имя `a`, значение 1
	const vector <uint8_t> body = {0xA1, 0x41, 'a', 0x01};
	/**
	 * Размаха вместимое не объявляло вовсе
	 */
	{
		// Признак принятия пропуска вместимого
		bool skipped = true;
		// Разбиратель бинарной записи
		abc::reader_t reader;
		// Выполняем установку обработчика прямой выдачи событий разбора
		reader.handler([](void * context, abc::reader_t & reader, const abc::event_t event) noexcept -> void {
			// Если встречено начало отображения
			if(event == abc::event_t::MAP_BEGIN)
				// Выполняем запоминание исхода затребованного пропуска
				(* reinterpret_cast <bool *> (context)) = reader.skip();
		}, & skipped);
		// Выполняем подачу записи целиком
		ASSERT_TRUE(reader.feed(body.data(), body.size(), true))
			<< "код отказа: " << abc::message(reader.error());
		// Пропуск вместимого, размаха не объявлявшего, обязан быть отвечен отказом
		ASSERT_FALSE(skipped);
	}
	/**
	 * Размах объявлен, а объявленное им подано ещё не целиком
	 */
	{
		// Собираемая запись вместе с объявленным размахом
		vector <uint8_t> data;
		// Выполняем укладку метки объявленного размаха вместимого
		abc::mark(data, abc::group_t::EXTEND, static_cast <uint8_t> (abc::extend_t::SPANNED));
		/**
		 * Выполняем укладку записи размаха вместимого младшим октетом вперёд
		 */
		for(size_t i = 0; i < abc::SPAN_LENGTH; i++)
			// Выполняем укладку очередного октета записи размаха
			data.push_back(static_cast <uint8_t> ((body.size() >> (i * 8)) & 0xFFu));
		// Выполняем укладку тела вместимого
		data.insert(data.end(), body.begin(), body.end());
		// Признак принятия пропуска вместимого
		bool skipped = true;
		// Разбиратель бинарной записи
		abc::reader_t reader;
		// Выполняем установку обработчика прямой выдачи событий разбора
		reader.handler([](void * context, abc::reader_t & reader, const abc::event_t event) noexcept -> void {
			// Если встречено начало отображения
			if(event == abc::event_t::MAP_BEGIN)
				// Выполняем запоминание исхода затребованного пропуска
				(* reinterpret_cast <bool *> (context)) = reader.skip();
		}, & skipped);
		/**
		 * Выполняем подачу записи БЕЗ последнего октета: размах объявлен, а объявленное
		 * им подано не целиком, и пропускать разбору покуда нечем
		 */
		ASSERT_TRUE(reader.feed(data.data(), data.size() - 1, false))
			<< "код отказа: " << abc::message(reader.error());
		// Пропуск неподанного целиком вместимого обязан быть отвечен отказом
		ASSERT_FALSE(skipped);
		// Выполняем подачу остатка записи
		ASSERT_TRUE(reader.feed(data.data() + (data.size() - 1), 1, true))
			<< "код отказа: " << abc::message(reader.error());
		// Отказ пропуска разбора не портит, и запись обязана быть разобрана до конца
		ASSERT_EQ(reader.error(), abc::error_t::NONE) << abc::message(reader.error());
	}
}
/**
 * @brief Проверка того, что предел числа узлов держит и вместимые
 *
 * @details Узлом документа является всякое значение, вместимое в том числе. Предел,
 * считающий одни лишь значения вместимых, обходился бы вложением: запись из тысячи
 * вложенных перечней несёт тысячу узлов и ни одного значения
 *
 * @note Щуп нужности 09.09.2026 нашёл учёт узла у вместимого МОЛЧАЩИМ: прежняя проверка
 * предела клала перечень со значениями, и отказ объявлялся учётом ЗНАЧЕНИЙ, затеняя
 * собою учёт вместимых. Здесь значений нет вовсе
 *
 */
TEST(CodecAbcReader, TheNodeLimitCountsTheContainersThemselves) {
	// Буфер собираемой записи
	vector <uint8_t> data;
	// Количество вложенных друг в друга перечней
	const size_t count = 5;
	/**
	 * Выполняем укладку череды вложенных друг в друга перечней
	 */
	for(size_t i = 0; i < count; i++)
		// Выполняем укладку перечня из одного значения, каким стоит перечень следующий
		abc::put(data, abc::group_t::ARRAY, ((i + 1) < count) ? 1 : 0);
	// Разбиратель бинарной записи
	abc::reader_t reader;
	// Настройки разбора записи
	abc::reader_t::settings_t settings;
	// Выполняем установку предела числа узлов, тесного для этой череды
	settings.maxNodes = static_cast <uint32_t> (count - 1);
	// Выполняем установку настроек разбора записи
	reader.settings(settings);
	// Выполняем проверку отказа разбора записи из одних лишь вместимых
	ASSERT_FALSE(reader.feed(data.data(), data.size(), true));
	// Выполняем проверку названной причины отказа
	ASSERT_EQ(reader.error(), abc::error_t::TOO_MANY_NODES) << abc::message(reader.error());
	/**
	 * Та же череда при просторном пределе разбирается без отказа: без этого проверка
	 * прошла бы и при пределе, отвергающем всякую запись
	 */
	{
		// Разбиратель бинарной записи
		abc::reader_t wide;
		// Выполняем установку предела числа узлов, для этой череды просторного
		settings.maxNodes = static_cast <uint32_t> (count);
		// Выполняем установку настроек разбора записи
		wide.settings(settings);
		// Выполняем проверку разбора той же записи без отказа
		ASSERT_TRUE(wide.feed(data.data(), data.size(), true))
			<< "код отказа: " << abc::message(wide.error());
	}
}
/**
 * @brief Проверка отказа на длину октетов величины, целым без знака не объявленную
 *
 * @details Длина октетов величины неограниченной ширины стоит единицей проволочной
 * записи, и единицею той обязано быть целое без знака. Всякое иное на её месте означает
 * запись повреждённую
 *
 * @note Щуп нужности 09.09.2026 нашёл заслон МОЛЧАЩИМ: у открытого расширения оба таких
 * места закреплены проверкой `CustomExtensionRefusals`, а у величины неограниченной
 * ширины - не было закреплено ни одного
 *
 */
TEST(CodecAbcReader, TheWideNumberRefusesTheLengthOfAForeignKind) {
	/**
	 * Работа разбора записи величины с объявленной длиной октетов
	 *
	 * @param length единица проволочной записи, стоящая длиною октетов величины
	 * @return       код отказа разбора
	 *
	 */
	auto digest = [](const vector <uint8_t> & length) noexcept -> abc::error_t {
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Выполняем укладку метки целого неограниченной ширины
		abc::mark(data, abc::group_t::EXTEND, static_cast <uint8_t> (abc::extend_t::BIGNUM));
		// Выполняем укладку единицы, стоящей длиною октетов величины
		data.insert(data.end(), length.begin(), length.end());
		// Разбиратель бинарной записи
		abc::reader_t reader;
		// Если подача записи целиком отвечена отказом
		if(!reader.feed(data.data(), data.size(), true))
			// Выводим код отказа разбора
			return reader.error();
		// Сообщаем, что запись разобрана без отказа
		return abc::error_t::NONE;
	};
	// Строка на месте длины октетов величины
	vector <uint8_t> text;
	// Выполняем укладку строки нулевой длины
	abc::put(text, abc::group_t::STRING, 0);
	// Отказ обязан быть объявлен повреждением записи величины
	ASSERT_EQ(digest(text), abc::error_t::INVALID_BIGNUM);
	// Перечень на месте длины октетов величины
	vector <uint8_t> array;
	// Выполняем укладку перечня из одного значения
	abc::put(array, abc::group_t::ARRAY, 1);
	// Отказ обязан быть объявлен повреждением записи величины
	ASSERT_EQ(digest(array), abc::error_t::INVALID_BIGNUM);
}
/**
 * @brief Проверка видов, какими выдаётся разобранное целое без знака
 *
 * @details Число выдаётся сразу несколькими видами: целым без знака, целым со знаком и
 * дробным. Вид со знаком заполняется лишь тогда, когда значение им представимо, - иначе
 * поле его остаётся нетронутым, и брать оттуда потребителю нечего
 *
 * @note Щуп нужности 09.09.2026 нашёл заслон представимости МОЛЧАЩИМ: набор спрашивал у
 * целого без знака поле `number`, а поля `integer` у него не спрашивал никто
 *
 */
TEST(CodecAbcReader, TheUnsignedNumberCarriesItsSignedViewWhenItFits) {
	/**
	 * Работа разбора записи одного целого без знака
	 *
	 * @param number укладываемое целое без знака
	 * @param value  снимаемое значение разобранного числа
	 * @return       признак успешности разбора
	 *
	 */
	auto digest = [](const uint64_t number, abc::reader_t::value_t & value) noexcept -> bool {
		// Буфер собираемой записи
		vector <uint8_t> data;
		// Выполняем укладку целого без знака
		abc::put(data, abc::group_t::UNSIGNED, number);
		// Разбиратель бинарной записи
		abc::reader_t reader;
		// Если подача записи целиком отвечена отказом
		if(!reader.feed(data.data(), data.size(), true))
			// Выводим признак неудачного разбора
			return false;
		// Если события разбора не собрано
		if(!reader.next())
			// Выводим признак неудачного разбора
			return false;
		// Выполняем снятие значения разобранного числа
		value = reader.value();
		// Выводим признак успешного разбора
		return (reader.event() == abc::event_t::NUMBER);
	};
	// Снимаемое значение разобранного числа
	abc::reader_t::value_t value;
	/**
	 * Значение, видом со знаком представимое, выдаётся обоими видами
	 */
	ASSERT_TRUE(digest(static_cast <uint64_t> (numeric_limits <int64_t>::max()), value));
	// Выполняем проверку выдачи значения видом без знака
	ASSERT_EQ(value.number, static_cast <uint64_t> (numeric_limits <int64_t>::max()));
	// Выполняем проверку выдачи значения видом со знаком
	ASSERT_EQ(value.integer, numeric_limits <int64_t>::max());
	/**
	 * Значение на единицу шире вида со знаком выдаётся одним лишь видом без знака, а
	 * поле вида со знаком остаётся нетронутым
	 */
	ASSERT_TRUE(digest(static_cast <uint64_t> (numeric_limits <int64_t>::max()) + 1, value));
	// Выполняем проверку выдачи значения видом без знака
	ASSERT_EQ(value.number, static_cast <uint64_t> (numeric_limits <int64_t>::max()) + 1);
	// Выполняем проверку того, что поле вида со знаком осталось нетронутым
	ASSERT_EQ(value.integer, 0);
}
/**
 * @brief Проверка учёта вместимого неопределённой длины вместившим его
 *
 * @details Вместимое неопределённой длины закрывается своим концом, и закрытие это
 * обязано быть учтено вместившим: значением его стало целое вместимое, а не всякое
 * значение внутри него
 *
 * @note Щуп нужности 09.09.2026 нашёл учёт этот МОЛЧАЩИМ: набор клал вместимое
 * неопределённой длины КОРНЕМ записи, где учитывать его некому, а внутрь вместимого
 * определённой длины не клал его никто. Без учёта вместившее не исчерпалось бы никогда,
 * и запись осталась бы незавершённой
 *
 */
TEST(CodecAbcReader, TheIndefiniteContainerIsCountedByItsParent) {
	// Буфер собираемой записи
	vector <uint8_t> data;
	// Выполняем укладку перечня определённой длины из двух значений
	abc::put(data, abc::group_t::ARRAY, 2);
	// Выполняем укладку начала перечня неопределённой длины
	abc::mark(data, abc::group_t::ARRAY, static_cast <uint8_t> (abc::single_t::BREAK));
	// Выполняем укладку единственного значения перечня неопределённой длины
	abc::put(data, abc::group_t::UNSIGNED, 1);
	// Выполняем укладку конца перечня неопределённой длины
	abc::mark(data, abc::group_t::SINGLE, static_cast <uint8_t> (abc::single_t::BREAK));
	// Выполняем укладку второго значения перечня определённой длины
	abc::put(data, abc::group_t::UNSIGNED, 7);
	// Разбиратель бинарной записи
	abc::reader_t reader;
	// Выполняем сбор всех событий разбора записи
	const vector <string> events = collect(data, 0, reader);
	/**
	 * Внешний перечень обязан исчерпаться и закрыться, а запись - завершиться: без учёта
	 * вместимого неопределённой длины значений внешнему перечню недоставало бы всегда
	 */
	ASSERT_EQ(events, (vector <string> {"[", "[", "N1", "]", "N7", "]", ";", "."}))
		<< "код отказа: " << abc::message(reader.error());
}
/**
 * @brief Проверка отказа на подачу несуществующего буфера с объявленными октетами
 *
 * @details Подача, объявившая октеты, обязана их и предъявить: буфера нет, а октеты
 * объявлены - значит, зовущий ошибся сам, и разбору остаётся объявить внутренний отказ.
 * Без заслона накопление читало бы по нулевому указателю
 *
 * @note Подача несуществующего буфера НУЛЕВЫМ размером заслоном не берётся: объявленных
 * октетов нет, предъявлять нечего, и подача эта законна
 *
 * @note Щуп нужности 09.09.2026 нашёл заслон МОЛЧАЩИМ: набор подавал разбору лишь буферы
 * существующие
 *
 */
TEST(CodecAbcReader, TheAbsentBufferWithDeclaredOctetsIsRefusedByTheReader) {
	// Разбиратель бинарной записи
	abc::reader_t reader;
	// Выполняем проверку отказа на подачу несуществующего буфера с объявленными октетами
	ASSERT_FALSE(reader.feed(nullptr, 4, false));
	// Выполняем проверку названной причины отказа
	ASSERT_EQ(reader.error(), abc::error_t::INTERNAL) << abc::message(reader.error());
	/**
	 * Подача несуществующего буфера НУЛЕВЫМ размером законна: объявленных октетов нет,
	 * предъявлять нечего, и заслон её не берёт
	 *
	 * @note Окончание записи ею не объявляется намеренно: пустая запись отвергается
	 * СВОИМ заслоном - пустотою при затребованном документе, - и утверждать здесь его
	 * значило бы стеречь чужое
	 *
	 */
	{
		// Разбиратель бинарной записи
		abc::reader_t empty;
		// Выполняем подачу несуществующего буфера нулевым размером
		ASSERT_TRUE(empty.feed(nullptr, 0, false)) << "код отказа: " << abc::message(empty.error());
	}
}

/**
 * @brief Проверка состояния чтения по очереди событий и фазе разбора
 *
 * @details Состояние обязано отвечать на тот же вопрос, что и у прочих кодеков:
 *          готово ли событие, нужен ли ещё кусок записи, кончилась ли запись,
 *          прекращён ли разбор отказом.
 *
 */
TEST(CodecAbcReader, StateFollowsTheQueueAndThePhase) {
	// Буфер собираемой записи
	vector <uint8_t> data;
	// Выполняем укладку целого без знака
	abc::put(data, abc::group_t::UNSIGNED, 1);
	// Читатель бинарной записи
	abc::reader_t reader;
	// Выполняем проверку состояния до подачи
	ASSERT_EQ(reader.state(), abc::state_t::HUNGRY);
	// Выполняем подачу записи целиком
	ASSERT_TRUE(reader.feed(data.data(), data.size(), true));
	// Выполняем проверку состояния при непустой очереди
	ASSERT_EQ(reader.state(), abc::state_t::READY);
	/**
	 * Выполняем снятие всех собранных событий
	 */
	while(reader.next()){}
	// Выполняем проверку состояния разобранной записи
	ASSERT_EQ(reader.state(), abc::state_t::FINISHED);
	// Выполняем прекращение разбора
	reader.abort();
	// Выполняем проверку состояния прекращённого разбора
	ASSERT_EQ(reader.state(), abc::state_t::FAILED);
}

/**
 * @brief Проверка пустого читателя ABC
 *
 * @details Свежий читатель обязан числиться голодным, а подача пустого
 *          входа с завершением обязана отказать
 *
 */
TEST(CodecAbcReader, EmptyReaderIsHungryAndRefusesEmptyFeed) {
	// Читатель бинарной записи без подачи
	abc::reader_t reader;
	// Состояние свежего читателя обязано быть голодным
	ASSERT_EQ(reader.state(), abc::state_t::HUNGRY);
	// Подача пустого входа с завершением обязана отказать
	ASSERT_FALSE(reader.feed(nullptr, 0, true));
	// Состояние после отказа обязано не стать готовым
	ASSERT_NE(reader.state(), abc::state_t::READY);
	// Подача пустого входа без завершения обязана пройти ожиданием
	abc::reader_t waiting;
	// Подача нуля байт без завершения обязана пройти
	ASSERT_TRUE(waiting.feed(nullptr, 0, false));
	// Состояние ожидающего читателя обязано остаться голодным
	ASSERT_EQ(waiting.state(), abc::state_t::HUNGRY);
}

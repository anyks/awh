/**
 * @file common.cpp
 * @date 2026-08-12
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
 * @brief Реализация общих определений контейнера TOML — описания кодов ошибок разбора,
 *        названия кодировок исходного текста и типов значений, знаки конца строки и
 *        признак знака, допустимого в имени ключа без кавычек
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/encoding/ascii.hpp"
#include "../../../include/encoding/unicode/utf8.hpp"

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../../include/codec/toml/common.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Инкапсулируем вспомогательные функции и константы модуля в аннонимное пространство имён
 *
 */
namespace {
	/**
	 * Пространство имён библиотеки
	 */
	using namespace awh;

	/**
	 * @brief Функция сличения последовательностей знаков без учёта регистра
	 *
	 * @details Сличение ведётся по правилам US-ASCII: прочие знаки сличаются как есть.
	 *          Названия кодировок знаками US-ASCII ограничены, и привлекать сюда правила
	 *          местности незачем.
	 *
	 * @param first  первая последовательность знаков для сличения
	 * @param second вторая последовательность знаков для сличения
	 * @return       результат сличения
	 *
	 */
	static constexpr bool compare(const string_view first, const string_view second) noexcept {
		/**
		 * Если длины последовательностей знаков не совпадают
		 */
		if(first.length() != second.length())
			// Выводим отрицательный результат сличения
			return false;
		/**
		 * Выполняем перебор всех знаков последовательности
		 */
		for(size_t i = 0; i < first.length(); i++){
			/**
			 * Если очередные знаки не совпадают
			 */
			if(!ascii::equals(first[i], second[i]))
				// Выводим отрицательный результат сличения
				return false;
		}
		// Выводим положительный результат сличения
		return true;
	}
};

/**
 * @brief Функция получения описания кода ошибки
 *
 * @param error код ошибки разбора или записи
 * @return      описание кода ошибки
 *
 */
const char * awh::codec::toml::message(const error_t error) noexcept {
	/**
	 * Определяем код ошибки разбора или записи
	 */
	switch(static_cast <uint8_t> (error)){
		// Если ошибок не обнаружено
		case static_cast <uint8_t> (error_t::NONE):
			// Выводим описание кода ошибки
			return "no error";
		// Если обнаружена внутренняя ошибка разбора
		case static_cast <uint8_t> (error_t::INTERNAL):
			// Выводим описание кода ошибки
			return "internal parser error";
		// Если текст оборвался посреди записи
		case static_cast <uint8_t> (error_t::UNEXPECTED_EOF):
			// Выводим описание кода ошибки
			return "unexpected end of document";
		// Если знак недопустим в тексте настроек
		case static_cast <uint8_t> (error_t::INVALID_CHARACTER):
			// Выводим описание кода ошибки
			return "invalid character in document";
		// Если последовательность байтов не отвечает объявленной кодировке
		case static_cast <uint8_t> (error_t::INVALID_ENCODING):
			// Выводим описание кода ошибки
			return "byte sequence does not match the declared encoding";
		// Если объявленная кодировка не поддерживается
		case static_cast <uint8_t> (error_t::UNSUPPORTED_ENCODING):
			// Выводим описание кода ошибки
			return "declared encoding is not supported";
		// Если объявление таблицы построено ошибочно
		case static_cast <uint8_t> (error_t::INVALID_TABLE):
			// Выводим описание кода ошибки
			return "malformed table header";
		// Если объявление таблицы не закрыто квадратной скобкой
		case static_cast <uint8_t> (error_t::UNCLOSED_TABLE):
			// Выводим описание кода ошибки
			return "unterminated table header";
		// Если имя ключа пусто
		case static_cast <uint8_t> (error_t::EMPTY_KEY):
			// Выводим описание кода ошибки
			return "empty key name";
		// Если имя ключа содержит недопустимые знаки
		case static_cast <uint8_t> (error_t::INVALID_KEY):
			// Выводим описание кода ошибки
			return "malformed key name";
		// Если ключ с таким именем уже объявлен
		case static_cast <uint8_t> (error_t::DUPLICATE_KEY):
			// Выводим описание кода ошибки
			return "duplicate key";
		// Если таблица с таким именем уже объявлена
		case static_cast <uint8_t> (error_t::DUPLICATE_TABLE):
			// Выводим описание кода ошибки
			return "duplicate table";
		// Если объявление переопределяет уже заданное значение
		case static_cast <uint8_t> (error_t::REDEFINE_TABLE):
			// Выводим описание кода ошибки
			return "table redefines an existing value";
		// Если встроенная таблица дополняется после её закрытия
		case static_cast <uint8_t> (error_t::EXTEND_INLINE_TABLE):
			// Выводим описание кода ошибки
			return "inline table cannot be extended";
		// Если набор таблиц дополняет имя, набором таблиц не являющееся
		case static_cast <uint8_t> (error_t::APPEND_TO_TABLE):
			// Выводим описание кода ошибки
			return "array of tables appends to a non-array value";
		// Если строка не содержит знака равенства
		case static_cast <uint8_t> (error_t::MISSING_EQUALS):
			// Выводим описание кода ошибки
			return "expected equals sign after key";
		// Если значение за знаком равенства отсутствует
		case static_cast <uint8_t> (error_t::MISSING_VALUE):
			// Выводим описание кода ошибки
			return "expected value after equals sign";
		// Если значение построено ошибочно
		case static_cast <uint8_t> (error_t::INVALID_VALUE):
			// Выводим описание кода ошибки
			return "malformed value";
		// Если строковое значение не закрыто кавычкой
		case static_cast <uint8_t> (error_t::UNTERMINATED_STRING):
			// Выводим описание кода ошибки
			return "unterminated string value";
		// Если управляющая последовательность построена ошибочно
		case static_cast <uint8_t> (error_t::INVALID_ESCAPE):
			// Выводим описание кода ошибки
			return "malformed escape sequence";
		// Если запись числа построена ошибочно
		case static_cast <uint8_t> (error_t::INVALID_NUMBER):
			// Выводим описание кода ошибки
			return "malformed number";
		// Если число выходит за отведённый ему отрезок значений
		case static_cast <uint8_t> (error_t::NUMBER_OVERFLOW):
			// Выводим описание кода ошибки
			return "number is out of range";
		// Если отметка времени построена ошибочно
		case static_cast <uint8_t> (error_t::INVALID_DATETIME):
			// Выводим описание кода ошибки
			return "malformed date or time";
		// Если перечень не закрыт квадратной скобкой
		case static_cast <uint8_t> (error_t::UNCLOSED_ARRAY):
			// Выводим описание кода ошибки
			return "unterminated array";
		// Если встроенная таблица не закрыта фигурной скобкой
		case static_cast <uint8_t> (error_t::UNCLOSED_INLINE_TABLE):
			// Выводим описание кода ошибки
			return "unterminated inline table";
		// Если обнаружено содержимое за завершённой записью
		case static_cast <uint8_t> (error_t::UNEXPECTED_CONTENT):
			// Выводим описание кода ошибки
			return "unexpected content after the record";
		// Если длина логической строки превышает допустимую
		case static_cast <uint8_t> (error_t::LINE_TOO_LONG):
			// Выводим описание кода ошибки
			return "line length limit exceeded";
		// Если длина имени ключа превышает допустимую
		case static_cast <uint8_t> (error_t::KEY_TOO_LONG):
			// Выводим описание кода ошибки
			return "key length limit exceeded";
		// Если превышена допустимая глубина вложенности значений
		case static_cast <uint8_t> (error_t::DEPTH_EXCEEDED):
			// Выводим описание кода ошибки
			return "value nesting depth exceeded";
		// Если превышено допустимое количество частей имени ключа
		case static_cast <uint8_t> (error_t::PARTS_EXCEEDED):
			// Выводим описание кода ошибки
			return "key part count exceeded";
		// Если превышен предел, заданный настройками разбора
		case static_cast <uint8_t> (error_t::OVERFLOW_LIMIT):
			// Выводим описание кода ошибки
			return "configured parser limit exceeded";
		// Если настройки записи противоречат толкованию читающего
		case static_cast <uint8_t> (error_t::CONFLICTING_SETTINGS):
			// Выводим описание кода ошибки
			return "writer settings conflict with reader interpretation";
		// Если пара с таким именем деревом не объявлена
		case static_cast <uint8_t> (error_t::UNKNOWN_KEY):
			// Выводим описание кода ошибки
			return "no such key in the document";
		// Если таблица с таким именем деревом не объявлена
		case static_cast <uint8_t> (error_t::UNKNOWN_TABLE):
			// Выводим описание кода ошибки
			return "no such table in the document";
		// Если разбираемый текст не помещается в разрядность хранилища
		case static_cast <uint8_t> (error_t::STORAGE_EXHAUSTED):
			// Выводим описание кода ошибки
			return "the text does not fit the width of the parser storage";
		// Если файл настроек открыть не удалось
		case static_cast <uint8_t> (error_t::FILE_NOT_OPENED):
			// Выводим описание кода ошибки
			return "the file of the settings could not be opened";
		// Если текст настроек записать в файл не удалось
		case static_cast <uint8_t> (error_t::FILE_NOT_WRITTEN):
			// Выводим описание кода ошибки
			return "the text of the settings could not be written to the file";
		// Если текст настроек из файла прочитать не удалось
		case static_cast <uint8_t> (error_t::FILE_NOT_READ):
			// Выводим описание кода ошибки
			return "the text of the settings could not be read from the file";
		// Если подача текста продолжена после объявленного конца его
		case static_cast <uint8_t> (error_t::TEXT_ALREADY_ENDED):
			// Выводим описание кода ошибки
			return "the text feed continued after the declared end of it";
		// Если кодировка сменена посреди подачи текста
		case static_cast <uint8_t> (error_t::ENCODING_ALREADY_CHOSEN):
			// Выводим описание кода ошибки
			return "the encoding cannot be changed in the middle of the feed";
		// Если настройки сменены посреди подачи текста
		case static_cast <uint8_t> (error_t::SETTINGS_ALREADY_APPLIED):
			// Выводим описание кода ошибки
			return "the settings cannot be changed in the middle of the feed";
		// Если значение такого вида корнем текста TOML быть не может
		case static_cast <uint8_t> (error_t::UNREPRESENTABLE_VALUE):
			// Выводим описание кода ошибки
			return "the value cannot be the root of a TOML text";
	}
	// Выводим описание неизвестного кода ошибки
	return "unknown error";
}
/**
 * @brief Функция получения названия кодировки
 *
 * @param encoding кодировка исходного текста
 * @return         название кодировки
 *
 */
const char * awh::codec::toml::name(const encoding_t encoding) noexcept {
	/**
	 * Определяем кодировку исходного текста
	 */
	switch(static_cast <uint8_t> (encoding)){
		// Если кодировкой является UTF-8
		case static_cast <uint8_t> (encoding_t::UTF8):
			// Выводим название кодировки
			return "UTF-8";
		// Если кодировкой является UTF-16 с обратным порядком байтов
		case static_cast <uint8_t> (encoding_t::UTF16LE):
			// Выводим название кодировки
			return "UTF-16LE";
		// Если кодировкой является UTF-16 с прямым порядком байтов
		case static_cast <uint8_t> (encoding_t::UTF16BE):
			// Выводим название кодировки
			return "UTF-16BE";
		// Если кодировкой является UTF-32 с обратным порядком байтов
		case static_cast <uint8_t> (encoding_t::UTF32LE):
			// Выводим название кодировки
			return "UTF-32LE";
		// Если кодировкой является UTF-32 с прямым порядком байтов
		case static_cast <uint8_t> (encoding_t::UTF32BE):
			// Выводим название кодировки
			return "UTF-32BE";
		// Если кодировкой является ISO-8859-1
		case static_cast <uint8_t> (encoding_t::LATIN1):
			// Выводим название кодировки
			return "ISO-8859-1";
		// Если кодировкой является US-ASCII
		case static_cast <uint8_t> (encoding_t::ASCII):
			// Выводим название кодировки
			return "US-ASCII";
		// Если кодировкой является Windows-1252
		case static_cast <uint8_t> (encoding_t::CP1252):
			// Выводим название кодировки
			return "windows-1252";
		// Если кодировка однобайтовая, взятая таблицею
		case static_cast <uint8_t> (encoding_t::SINGLE):
			// Выводим обозначение вида кодировки
			return "single-byte";
		/**
		 * Если кодировка не определена вовсе
		 *
		 * @note Член NONE есть член перечня наравне с прочими, и имя ему положено своё:
		 *       «unknown» остаётся значению, членом перечня НЕ ЯВЛЯЮЩЕМУСЯ. Иначе имя
		 *       кодировки неопределённой неотличимо от имени мусора, и потребитель,
		 *       имя печатающий, о разнице не узнает
		 *
		 */
		case static_cast <uint8_t> (encoding_t::NONE):
			// Выводим название неопределённой кодировки
			return "none";
	}
	// Выводим название значения, членом перечня не являющегося
	return "unknown";
}
/**
 * @brief Функция получения названия типа значения
 *
 * @param type тип значения текста настроек
 * @return     название типа значения
 *
 */
const char * awh::codec::toml::name(const type_t type) noexcept {
	/**
	 * Определяем тип значения текста настроек
	 */
	switch(static_cast <uint8_t> (type)){
		// Если значение является последовательностью знаков
		case static_cast <uint8_t> (type_t::STRING):
			// Выводим название типа значения
			return "string";
		// Если значение является целым числом
		case static_cast <uint8_t> (type_t::INTEGER):
			// Выводим название типа значения
			return "integer";
		// Если значение является числом с плавающей точкой
		case static_cast <uint8_t> (type_t::FLOAT):
			// Выводим название типа значения
			return "float";
		// Если значение является логическим
		case static_cast <uint8_t> (type_t::BOOLEAN):
			// Выводим название типа значения
			return "boolean";
		// Если значение является отметкой времени со смещением часового пояса
		case static_cast <uint8_t> (type_t::OFFSET_DATETIME):
			// Выводим название типа значения
			return "offset date-time";
		// Если значение является отметкой времени без смещения часового пояса
		case static_cast <uint8_t> (type_t::LOCAL_DATETIME):
			// Выводим название типа значения
			return "local date-time";
		// Если значение является местной датой
		case static_cast <uint8_t> (type_t::LOCAL_DATE):
			// Выводим название типа значения
			return "local date";
		// Если значение является местным временем
		case static_cast <uint8_t> (type_t::LOCAL_TIME):
			// Выводим название типа значения
			return "local time";
		// Если значение является перечнем
		case static_cast <uint8_t> (type_t::ARRAY):
			// Выводим название типа значения
			return "array";
		// Если значение является таблицей
		case static_cast <uint8_t> (type_t::TABLE):
			// Выводим название типа значения
			return "table";
	}
	// Выводим название неопределённого типа значения
	return "none";
}
/**
 * @brief Функция получения последовательности знаков конца строки
 *
 * @param newline вид знака конца строки
 * @return        последовательность знаков конца строки
 *
 */
string_view awh::codec::toml::newline(const newline_t newline) noexcept {
	/**
	 * Если знаком конца строки является возврат каретки с переводом строки
	 */
	if(newline == newline_t::CRLF)
		// Выводим последовательность знаков конца строки
		return "\r\n";
	// Выводим последовательность знаков конца строки
	return "\n";
}
/**
 * @brief Функция проверки знака на допустимость в имени ключа без кавычек
 *
 * @param letter проверяемый знак имени
 * @return       результат проверки
 *
 */
bool awh::codec::toml::bare(const char letter) noexcept {
	/**
	 * Выводим результат проверки знака
	 *
	 * @note Набор задан описанием и знаками US-ASCII ограничен: буквы обоих регистров,
	 *       цифры, знак подчёркивания и знак переноса. Привлекать сюда правила местности
	 *       незачем - имя ключа запись протокольная, а не человеческая речь
	 *
	 */
	return (ascii::isAlpha(letter) || ascii::isDigit(letter) || (letter == '_') || (letter == '-'));
}
/**
 * @brief Функция проверки знака Юникода на допустимость в имени ключа без кавычек
 *
 * @param code проверяемый знак имени
 * @return     результат проверки
 *
 */
bool awh::codec::toml::named(const uint32_t code) noexcept {
	/**
	 * Границы наборов знаков Юникода, дозволенных имени без кавычек
	 *
	 * @note Набор взят из черновика следующей версии описания дословно: складывать его
	 *       по разрядам Юникода нельзя - разряды эти от издания к изданию пополняются,
	 *       и имя, законное сегодня, завтра читалось бы иначе
	 *
	 */
	static constexpr uint32_t BOUNDS[][2] = {
		{0x0000B2, 0x0000B3}, {0x0000B9, 0x0000B9}, {0x0000BC, 0x0000BE},
		{0x0000C0, 0x0000D6}, {0x0000D8, 0x0000F6}, {0x0000F8, 0x00037D},
		{0x00037F, 0x001FFF}, {0x00200C, 0x00200D}, {0x00203F, 0x002040},
		{0x002070, 0x00218F}, {0x002460, 0x0024FF}, {0x002C00, 0x002FEF},
		{0x003001, 0x00D7FF}, {0x00F900, 0x00FDCF}, {0x00FDF0, 0x00FFFD},
		{0x010000, 0x0EFFFF}
	};
	/**
	 * Выполняем перебор всех наборов знаков Юникода
	 */
	for(auto & bounds : BOUNDS){
		/**
		 * Если знак имени в набор укладывается
		 */
		if((code >= bounds[0]) && (code <= bounds[1]))
			// Выводим признак допустимости знака имени
			return true;
	}
	// Выводим признак недопустимости знака имени
	return false;
}
/**
 * @brief Функция получения длины последовательности UTF-8 по её ведущему байту
 *
 * @details Тело общее - `awh::utf8::sequence`, тело которого держится в единице
 *          трансляции: правило ведущего байта держится в одном месте. Подстановку в
 *          заголовке против этого тела меряли парой на кластере - выигрыша нет,
 *          отношения легли в полосу контроля двух сборок одного кода.
 *
 * @param leading ведущий байт последовательности знака
 * @return        количество байт последовательности, ноль - байт ведущим не является
 *
 */
size_t awh::codec::toml::sequence(const uint8_t leading) noexcept {
	// Выводим длину по общему телу, лежащему в единице трансляции кодировщика
	return awh::utf8::sequence(leading);
}
/**
 * @brief Функция разбора очередной последовательности UTF-8
 *
 * @param text   последовательность знаков, из которой ведётся чтение
 * @param offset положение начала знака в последовательности
 * @param code   получаемый знак Юникода, при неудачном разборе не выставляется
 * @param length количество байт, разбором пройденных, при нехватке байт нулевое
 * @return       исход разбора последовательности
 *
 */
awh::codec::toml::utf8_t awh::codec::toml::inspect(const string_view text, const size_t offset, uint32_t & code, size_t & length) noexcept {
	// Выполняем сброс количества пройденных разбором байт
	length = 0;
	/**
	 * Если читать знак неоткуда
	 *
	 * Если разбор начат за пределом переданного текста
	 *
	 * @warning Заход этот есть застава последнего рубежа, ничем не задетая: всякий зовущий
	 *          держит положение внутри текста и за предел его не заводит. Сносу заход не
	 *          подлежит: чтение за пределом текста иначе обратилось бы обращением к памяти чужой
	 *
	 * @note Зовущих ТРИ, и сочтены они грепом по `inspect(` во всём кодеке (07.09.2026),
	 *       за вычетом самого определения; прочтён каждый:
	 *       1. `encoding.cpp` у `decode(buffer, size, length)` - положение ноль, а пустой
	 *          кусок отсеян заставою `(buffer == nullptr) || (size == 0)` строкою выше;
	 *       2. `common.cpp` у `decode(text, offset, code)` - положение передаётся насквозь,
	 *          и зовут его двое: `encoding.cpp` разбором удержанного знака, где длина не
	 *          меньше числа байт последовательности, да `writer.cpp` перебором имени с
	 *          условием `i < part.name.length()`;
	 *       3. `reader.cpp` разбором знака Юникода имени - положение держится перебором
	 *          внутри накопленного текста
	 *
	 * @warning Довод прежде стоял в ЕДИНСТВЕННОМ числе - «зовущий перебирает знаки», - и тем
	 *          ручался за одного, покрывая собою троих. Разряд этот уже давал ложную метку
	 *          у `yaml/common.cpp` при `floating`, где зовущих оказалось трое и один доходил
	 *
	 * @note Снятие стража этого НЕРАЗЛИЧИМО: замерено сличением двух сборок, одним лишь им
	 *       и различных. Наборы трёх кодеков зелены (397, 278, 276), ворошители на трёх
	 *       зёрнах по 20 000 текстов дают выдачу побайтно ту же
	 *
	 * @warning Неразличимость есть НЕ ДОКАЗАТЕЛЬСТВО недостижимости, а лишь то, что ни одна
	 *          подача её не отличит. Сносу страж не подлежит: он держит договор между
	 *          слоями, и разойдись слои - станет видимым немедля
	 *
	 * @warning Метка эта долго стояла ВНЕ обхода: розыск шёл по слову «НЕДОСТИЖИМ», а здесь
	 *          написано «ничем не задетая». Искать надлежит МЕСТО - сторож при доводе, - а не
	 *          слово: слог у одной руки в разное время разный
	 *
	 */
	if(offset >= text.length())
		// Выводим признак нехватки байт последовательности
		return utf8_t::TRUNCATED;
	// Получаем ведущий байт знака Юникода
	const uint8_t leading = static_cast <uint8_t> (text[offset]);
	// Получаем количество байт последовательности знака Юникода
	const size_t count = sequence(leading);
	/**
	 * Если ведущий байт построен ошибочно
	 *
	 * Если длина последовательности по ведущему байту не разобрана
	 *
	 * @warning Заход этот ДОСТИЖИМ и СРАБАТЫВАЕТ. Доказано печатью, в условие
	 *          поставленной: за набором проверок TOML заход берётся. Прежде здесь
	 *          стояло «застава последнего рубежа, ничем не задетая», и довод при том
	 *          был ложен: приведение к UTF-8 отвергает не всякий байт, ведущим не
	 *          бывающий, и часть их доходит до разбора
	 *
	 * @warning Замер прежний - «подача „k\xFF = 1“ сюда управления не доводит» - был
	 *          ВЕРЕН и БЕСПОЛЕЗЕН: он закрыл дорогу известную, а не всякую. Разряд этот
	 *          пал сегодня семь раз у двух кодеков разом
	 *
	 * @note Отчего замер молчал прежде: сличение двух сборок отвечает на РАЗЛИЧИЕ снятия,
	 *       а не на срабатывание. Страж может браться и быть при том неразличимым, если
	 *       поверка ниже выдаёт тот же отказ. Достижимость доказывает лишь ПЕЧАТЬ в теле
	 *          Сносу заход не подлежит: разбор, зовущий это тело помимо приведения,
	 *          шагал бы по байтам вслепую и собрал бы имя, знаков не составляющее
	 *
	 */
	if(count == 0){
		// Запоминаем количество байт, разбором пройденных
		length = 1;
		// Выводим признак ошибочного построения последовательности
		return utf8_t::BROKEN;
	}
	/**
	 * Если знак записан одним байтом
	 */
	if(count == 1){
		// Запоминаем знак Юникода
		code = leading;
		// Запоминаем количество байт, разбором пройденных
		length = 1;
		// Выводим признак успешного разбора последовательности
		return utf8_t::VALID;
	}
	// Разряды знака Юникода, ведущим байтом заданные
	static constexpr uint32_t LEADING[] = {0x00, 0x00, 0x1F, 0x0F, 0x07};
	// Запоминаем разряды знака, ведущим байтом заданные
	uint32_t result = (leading & LEADING[count]);
	/**
	 * Выполняем перебор всех продолжающих байт знака Юникода
	 */
	for(size_t i = 1; i < count; i++){
		/**
		 * Если байтов знака в последовательности не хватает
		 *
		 * @note Поверка эта стоит **внутри** перебора, а не до него: прежде она стояла
		 *       раньше, и запись `E1 41` числилась оборванной, тогда как байт `41`
		 *       продолжающим не бывает и никакое продолжение записи той уже не выправит.
		 *       Чтение потоковое ждало бы такую запись до конца текста впустую
		 *
		 * @note Длиною при том выдаётся число байт, налицо имеющихся, - они и составляют
		 *       наибольшую часть последовательности. Прежде длина оставалась НУЛЁМ, и
		 *       зовущий, желавший перешагнуть оборванную последовательность целиком, шагал
		 *       по одному байту
		 *
		 */
		if((offset + i) >= text.length()){
			// Запоминаем количество байт последовательности, налицо имеющихся
			length = i;
			// Выводим признак нехватки байт последовательности
			return utf8_t::TRUNCATED;
		}
		// Получаем очередной продолжающий байт знака Юникода
		const uint8_t letter = static_cast <uint8_t> (text[offset + i]);
		/**
		 * Получаем нижний предел продолжающего байта
		 *
		 * @details Первый продолжающий байт предел свой берёт у байта ведущего, а не общий
		 *          `80..BF`: `E0` требует от него `A0`, а `F0` - `90`, ибо ниже пошла бы
		 *          запись длиннее необходимой, и предел общий её пропускал бы.
		 *
		 */
		const uint8_t bottom = ((i > 1) ? 0x80 : ((leading == 0xE0) ? 0xA0 : ((leading == 0xF0) ? 0x90 : 0x80)));
		/**
		 * Получаем верхний предел продолжающего байта
		 *
		 * @details `ED` требует от первого продолжающего байта не свыше `9F`, ибо выше
		 *          пошли бы суррогаты, а `F4` - не свыше `8F`, ибо выше пошли бы точки
		 *          свыше U+10FFFF.
		 *
		 * @note Пределами этими запись длиннее необходимой, суррогат и точка вне пределов
		 *       закрываются разом, а граница негодной последовательности ложится по
		 *       правилу наибольшей части - на первом байте, стоять там не могшем
		 *
		 * @note Пределы эти введены ВМЕСТО поверки готового значения по наименьшему
		 *       кодовому да по пределам Юникода, что стояла ЗА перебором: та отмеряла
		 *       негодной последовательности длину ЦЕЛИКОМ, тогда как наречие YAML тем же
		 *       телом отмеряет её по первому негодному байту. Расхождение видно подменою
		 *       знаком замены: на записи `E0 80 80` одно тело давало ОДИН знак, другое ТРИ
		 *
		 */
		const uint8_t ceiling = ((i > 1) ? 0xBF : ((leading == 0xED) ? 0x9F : ((leading == 0xF4) ? 0x8F : 0xBF)));
		/**
		 * Если байт продолжающим не является либо предел свой нарушает
		 */
		if((letter < bottom) || (letter > ceiling)){
			// Запоминаем количество байт, разбором пройденных
			length = i;
			// Выводим признак ошибочного построения последовательности
			return utf8_t::BROKEN;
		}
		// Выполняем добавление разрядов знака, байтом заданных
		result = ((result << 6) | (letter & 0x3F));
	}
	// Запоминаем количество байт, разбором пройденных
	length = count;
	// Запоминаем прочитанный знак Юникода
	code = result;
	// Выводим признак успешного разбора последовательности
	return utf8_t::VALID;
}
/**
 * @brief Функция получения очередного знака Юникода последовательности UTF-8
 *
 * @param text   последовательность знаков, из которой ведётся чтение
 * @param offset положение начала знака в последовательности
 * @param code   получаемый знак Юникода
 * @return       количество байт знака, ноль - знак битый либо оборванный
 *
 */
size_t awh::codec::toml::decode(const string_view text, const size_t offset, uint32_t & code) noexcept {
	// Количество байт, разбором пройденных
	size_t length = 0;
	/**
	 * Если разобрать очередную последовательность не удалось
	 */
	if(inspect(text, offset, code, length) != utf8_t::VALID)
		// Выводим количество байт битого знака
		return 0;
	// Выводим количество байт знака Юникода
	return length;
}
/**
 * @brief Функция проверки даты на существование её в календаре
 *
 * @param year  проверяемый год
 * @param month проверяемый месяц
 * @param day   проверяемый день месяца
 * @return      результат проверки
 *
 */
bool awh::codec::toml::calendar(const uint16_t year, const uint8_t month, const uint8_t day) noexcept {
	/**
	 * Если месяц за пределы года выходит
	 */
	if((month < 1) || (month > 12))
		// Выводим отрицательный результат проверки
		return false;
	/**
	 * Количество дней в месяцах года
	 *
	 * @note Февралю отведено двадцать девять дней, а год невисокосный отсекается
	 *       отдельно: держать две таблицы ради одного месяца незачем
	 *
	 */
	static constexpr uint8_t DAYS[12] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	/**
	 * Если день месяца за пределы месяца выходит
	 */
	if((day < 1) || (day > DAYS[month - 1]))
		// Выводим отрицательный результат проверки
		return false;
	/**
	 * Если днём является двадцать девятое февраля года невисокосного
	 */
	if((month == 2) && (day == 29) && (((year % 4) != 0) || (((year % 100) == 0) && ((year % 400) != 0))))
		// Выводим отрицательный результат проверки
		return false;
	// Выводим положительный результат проверки
	return true;
}
/**
 * @brief Функция определения кодировки по её названию
 *
 * @param text название кодировки в любом регистре
 * @return     определённая кодировка исходного текста
 *
 */
awh::codec::toml::encoding_t awh::codec::toml::encoding(const string_view text) noexcept {
	/**
	 * Если название кодировки не передано
	 */
	if(text.empty())
		// Выводим неопределённую кодировку
		return encoding_t::NONE;
	/**
	 * Если кодировкой является UTF-8
	 */
	if(::compare(text, "UTF-8") || ::compare(text, "UTF8"))
		// Выводим определённую кодировку
		return encoding_t::UTF8;
	/**
	 * Если кодировкой является UTF-16 с обратным порядком байтов
	 */
	if(::compare(text, "UTF-16LE") || ::compare(text, "UTF16LE"))
		// Выводим определённую кодировку
		return encoding_t::UTF16LE;
	/**
	 * Если кодировкой является UTF-16 с прямым порядком байтов
	 */
	if(::compare(text, "UTF-16BE") || ::compare(text, "UTF16BE"))
		// Выводим определённую кодировку
		return encoding_t::UTF16BE;
	/**
	 * Если кодировка объявлена как UTF-16 без указания порядка байтов
	 *
	 * @note Порядок байтов в таком случае определяется меткой в начале текста,
	 *       поэтому название разбирается в кодировку с прямым порядком лишь как
	 *       основание по умолчанию
	 *
	 */
	if(::compare(text, "UTF-16") || ::compare(text, "UTF16"))
		// Выводим определённую кодировку
		return encoding_t::UTF16BE;
	/**
	 * Если кодировкой является UTF-32 с обратным порядком байтов
	 */
	if(::compare(text, "UTF-32LE") || ::compare(text, "UTF32LE"))
		// Выводим определённую кодировку
		return encoding_t::UTF32LE;
	/**
	 * Если кодировкой является UTF-32 с прямым порядком байтов
	 */
	if(::compare(text, "UTF-32BE") || ::compare(text, "UTF32BE"))
		// Выводим определённую кодировку
		return encoding_t::UTF32BE;
	/**
	 * Если кодировка объявлена как UTF-32 без указания порядка байтов
	 */
	if(::compare(text, "UTF-32") || ::compare(text, "UTF32"))
		// Выводим определённую кодировку
		return encoding_t::UTF32BE;
	/**
	 * Если кодировкой является ISO-8859-1
	 */
	if(::compare(text, "ISO-8859-1") || ::compare(text, "ISO8859-1") || ::compare(text, "LATIN1") || ::compare(text, "L1"))
		// Выводим определённую кодировку
		return encoding_t::LATIN1;
	/**
	 * Если кодировкой является Windows-1252
	 *
	 * @note Кодировка эта с ISO-8859-1 не совпадает и отдельной ветвью разбирается
	 *       намеренно: там, где у ISO-8859-1 управляющие знаки области C1, у неё
	 *       знаки печатные - денежный знак евро, кавычки-лапки, тире
	 *
	 */
	if(::compare(text, "WINDOWS-1252") || ::compare(text, "CP1252") || ::compare(text, "WINDOWS1252"))
		// Выводим определённую кодировку
		return encoding_t::CP1252;
	/**
	 * Если кодировкой является US-ASCII
	 */
	if(::compare(text, "US-ASCII") || ::compare(text, "ASCII") || ::compare(text, "ANSI_X3.4-1968"))
		// Выводим определённую кодировку
		return encoding_t::ASCII;
	// Выводим неопределённую кодировку
	return encoding_t::NONE;
}
/**
 * @brief Конструктор структуры даты без времени
 *
 */
awh::codec::toml::Date::Date() noexcept :
 day(0), month(0), year(0) {}

/**
 * @brief Конструктор структуры времени без даты
 *
 */
awh::codec::toml::Time::Time() noexcept :
 hour(0), minute(0), second(0),
 digits(0), nanosecond(0) {}

/**
 * @brief Конструктор структуры отметки времени
 *
 */
awh::codec::toml::Stamp::Stamp() noexcept :
 zulu(false), spaced(false),
 negative(false), offset(NO_TIMEZONE) {}

/**
 * @brief Конструктор структуры составной части имени ключа
 *
 */
awh::codec::toml::Part::Part() noexcept : naming(naming_t::BARE) {}

/**
 * @brief Конструктор структуры значения пары либо перечня
 *
 */
awh::codec::toml::Content::Content() noexcept :
 real(0.0), boolean(false),
 type(type_t::NONE), radix(radix_t::DECIMAL),
 integer(0), quoting(string_t::BASIC) {}
/**
 * @brief Конструктор структуры примечания текста настроек
 *
 */
awh::codec::toml::Comment::Comment() noexcept : trailing(false) {}

/**
 * @file common.cpp
 * @date 2026-08-17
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
 * @brief Проверки общих объявлений контейнера YAML — описания кодов отказов, названия
 *        видов и событий, разрешение вида скалярного значения действующей схемой и
 *        согласие выбора ограды с этим разрешением
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <cmath>
#include <limits>
#include <string>
#include <vector>
#include <cstring>
#include <unordered_set>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <gtest/gtest.h>
#include "../../../include/codec/yaml/yaml.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;
/**
 * Используем пространство имён проекта
 */
using namespace awh;
/**
 * Используем пространство имён кодеков
 */
using namespace awh::codec;

/**
 * @brief Проверка описаний кодов отказов разбора
 *
 * @details Всякий объявленный код обязан нести своё описание: описание неизвестного
 * кода у объявленного означало бы, что отказ выдаётся, а объяснить его нечем
 *
 */
TEST(CodecYamlCommon, Messages) {
	/**
	 * Коды отказов разбора текста настроек
	 */
	/**
	 * @warning Перечень кодов писался ЗДЕСЬ РУКАМИ и отстал молча: в нём недоставало
	 *          `FILE_NOT_OPENED`, `FILE_NOT_WRITTEN`, `UNKNOWN_NODE` и прочих, заведённых
	 *          после его написания, - описания их никем не проверялись. Ныне перебор идёт
	 *          по ПРЕДЕЛУ перечня, и всякий новый код попадает в него сам. Тем же складом
	 *          устроены проверки кодеков INI и TOML
	 *
	 */
	// Собрание уже встреченных описаний
	unordered_set <string> descriptions;
	/**
	 * Выполняем перебор всех кодов отказов разбора
	 */
	for(uint32_t code = 0; code <= static_cast <uint32_t> (yaml::error_t::SETTINGS_ALREADY_APPLIED); code++){
		// Получаем очередной код отказа
		const yaml::error_t error = static_cast <yaml::error_t> (code);
		// Получаем описание очередного кода отказа
		const char * message = yaml::message(error);
		// Выполняем проверку того, что описание выдано
		ASSERT_NE(message, nullptr);
		// Выполняем проверку того, что описание не пусто
		ASSERT_GT(::strlen(message), 0u);
		/**
		 * Выполняем проверку того, что описание не является описанием неизвестного кода
		 *
		 * @warning Строка сличения обязана слово в слово равняться на ту, какую отдаёт
		 *          `message()` отказом неизвестным. Прежде здесь стояло «неизвестный код
		 *          отказа» - описания перевели на английский, а сличение осталось русским,
		 *          и утверждение это ОТКАЗАТЬ не могло вовсе: кодек такой строки не отдаёт
		 *          ни при каком коде
		 *
		 */
		ASSERT_STRNE(message, "unknown error");
		/**
		 * Выполняем проверку того, что описание не повторяет уже встреченного
		 *
		 * @note Два кода с одним описанием неразличимы для того, кто читает журнал, и
		 *       отказ, объяснённый чужим описанием, уводит поиск причины в сторону
		 *
		 */
		ASSERT_TRUE(descriptions.emplace(message).second) << "описание повторяется: " << message;
	}
	/**
	 * Выполняем проверку того, что предел перебора СТОИТ на последнем члене перечня
	 *
	 * @details Поверка эта обращает предупреждение о пределе в правило, само себя
	 *          блюдущее: заведи кто код за пределом - описание ему будет отведено, и
	 *          «unknown error» здесь не выйдет, а проверка отказом потребует предел
	 *          подвинуть. Без неё предупреждение остаётся одними словами и гниёт молча
	 *
	 * @note Приём взят у кодеков INI и TOML, где он уже стоял. У TOML он сработал
	 *       15.09.2026 на заведении `UNREPRESENTABLE_VALUE` и потребовал подвинуть предел
	 *       в ту же правку; у соседа по мосту тем же приёмом вскрылись два кода, не
	 *       проверявшихся вовсе. Здесь его недоставало
	 *
	 */
	ASSERT_STREQ(yaml::message(static_cast <yaml::error_t> (
	 static_cast <uint32_t> (yaml::error_t::SETTINGS_ALREADY_APPLIED) + 1)), "unknown error");
}
/**
 * @brief Проверка названий кодировок и их обратного разбора
 *
 * @details Кодек, кодировку принимающий, обязан уметь и назвать её, и опознать по
 * названию: иначе потребитель, взявший название из настроек, обратить его в кодировку
 * ничем не может. Договор этот один у INI, TOML и YAML
 *
 * @warning Границей перебора стоит ПОСЛЕДНИЙ член перечня, а не имя кодировки, некогда
 *          бывшее последним: заведённая следом кодировка выпала бы из перебора молча
 *
 */
TEST(CodecYamlCommon, EncodingNames) {
	/**
	 * Выполняем перебор всех поддерживаемых кодировок
	 */
	for(uint8_t i = static_cast <uint8_t> (yaml::encoding_t::UTF8); i <= static_cast <uint8_t> (yaml::encoding_t::CP1252); i++){
		// Получаем название очередной кодировки
		const string name(yaml::name(static_cast <yaml::encoding_t> (i)));
		// Выполняем проверку того, что название кодировки не пусто
		ASSERT_FALSE(name.empty()) << static_cast <uint32_t> (i);
		// Выполняем проверку того, что кодировка названа, а не помечена неизвестной
		ASSERT_NE(name, "unknown") << static_cast <uint32_t> (i);
		// Выполняем проверку обратного разбора названия кодировки
		ASSERT_EQ(yaml::encoding(name), static_cast <yaml::encoding_t> (i)) << name;
	}
	// Выполняем проверку того, что кодировка неопределённая имя своё имеет
	ASSERT_STREQ(yaml::name(yaml::encoding_t::NONE), "none");
	// Выполняем проверку названия кодировки, перечню не принадлежащей
	ASSERT_STREQ(yaml::name(static_cast <yaml::encoding_t> (200)), "unknown");
	/**
	 * Выполняем проверку того, что имя неопределённой кодировки от имени мусора отлично
	 *
	 * @note Договор един у INI, TOML, YAML, XML и JSON: член перечня имя имеет своё, а
	 *       «unknown» достаётся значению, членом перечня не являющемуся
	 *
	 */
	ASSERT_STRNE(yaml::name(yaml::encoding_t::NONE), yaml::name(static_cast <yaml::encoding_t> (200)));
	// Выполняем проверку обратного разбора названия неопределённой кодировки
	ASSERT_EQ(yaml::encoding(yaml::name(yaml::encoding_t::NONE)), yaml::encoding_t::NONE);
	// Выполняем проверку разбора названия кодировки без учёта регистра
	ASSERT_EQ(yaml::encoding("utf-8"), yaml::encoding_t::UTF8);
	// Выполняем проверку разбора названия кодировки без указания порядка байтов
	ASSERT_EQ(yaml::encoding("UTF-16"), yaml::encoding_t::UTF16BE);
	// Выполняем проверку разбора названия кодировки UTF-32 без указания порядка байтов
	ASSERT_EQ(yaml::encoding("UTF-32"), yaml::encoding_t::UTF32BE);
	// Выполняем проверку разбора обиходного названия кодировки ISO-8859-1
	ASSERT_EQ(yaml::encoding("latin1"), yaml::encoding_t::LATIN1);
	// Выполняем проверку разбора обиходного названия кодировки Windows-1252
	ASSERT_EQ(yaml::encoding("cp1252"), yaml::encoding_t::CP1252);
	// Выполняем проверку разбора неизвестного названия кодировки
	ASSERT_EQ(yaml::encoding("koi8-r"), yaml::encoding_t::NONE);
	// Выполняем проверку разбора пустого названия кодировки
	ASSERT_EQ(yaml::encoding(""), yaml::encoding_t::NONE);
}
/**
 * @brief Проверка названий видов узлов, видов значений и событий чтения
 *
 */
TEST(CodecYamlCommon, Names) {
	/**
	 * Виды узлов документа
	 */
	const vector <yaml::kind_t> kinds = {
		yaml::kind_t::NONE, yaml::kind_t::NIL, yaml::kind_t::BOOL, yaml::kind_t::NUMBER,
		yaml::kind_t::STRING, yaml::kind_t::BINARY, yaml::kind_t::STAMP,
		yaml::kind_t::SEQUENCE, yaml::kind_t::MAPPING
	};
	/**
	 * Выполняем перебор всех видов узлов документа
	 */
	for(const yaml::kind_t kind : kinds)
		// Выполняем проверку того, что вид узла назван
		ASSERT_STRNE(yaml::name(kind), "unknown");
	/**
	 * Точные виды значений документа
	 */
	const vector <yaml::type_t> types = {
		yaml::type_t::UNDEFINED, yaml::type_t::NIL, yaml::type_t::BOOL, yaml::type_t::STRING,
		yaml::type_t::SEQUENCE, yaml::type_t::MAPPING, yaml::type_t::INT8, yaml::type_t::INT16,
		yaml::type_t::INT32, yaml::type_t::INT64, yaml::type_t::UINT8, yaml::type_t::UINT16,
		yaml::type_t::UINT32, yaml::type_t::UINT64, yaml::type_t::FLOAT, yaml::type_t::DOUBLE,
		yaml::type_t::EXTENDED, yaml::type_t::BINARY, yaml::type_t::STAMP
	};
	/**
	 * Выполняем перебор всех точных видов значений
	 */
	for(const yaml::type_t type : types)
		// Выполняем проверку того, что вид значения назван
		ASSERT_STRNE(yaml::name(type), "unknown");
	/**
	 * Виды событий чтения текста
	 */
	const vector <yaml::event_t> events = {
		yaml::event_t::NONE, yaml::event_t::STREAM_START, yaml::event_t::STREAM_END,
		yaml::event_t::DOCUMENT_START, yaml::event_t::DOCUMENT_END,
		yaml::event_t::MAPPING_START, yaml::event_t::MAPPING_END,
		yaml::event_t::SEQUENCE_START, yaml::event_t::SEQUENCE_END,
		yaml::event_t::SCALAR, yaml::event_t::ALIAS, yaml::event_t::COMMENT,
		yaml::event_t::BLANK, yaml::event_t::FINISH
	};
	/**
	 * Выполняем перебор всех видов событий чтения
	 */
	for(const yaml::event_t event : events)
		// Выполняем проверку того, что событие названо
		ASSERT_STRNE(yaml::name(event), "UNKNOWN");
	/**
	 * Выполняем проверку названий, сличаемых с эталонным набором
	 *
	 * @note Названия эти совпадают с названиями `yaml-test-suite` дословно: сличение с
	 *       ним ведётся строка в строку, и переименование здесь сломало бы его молча
	 *
	 */
	ASSERT_STREQ(yaml::name(yaml::event_t::MAPPING_START), "MAPPING_START");
	ASSERT_STREQ(yaml::name(yaml::event_t::SEQUENCE_END), "SEQUENCE_END");
	ASSERT_STREQ(yaml::name(yaml::event_t::SCALAR), "SCALAR");
	ASSERT_STREQ(yaml::name(yaml::event_t::ALIAS), "ALIAS");
}
/**
 * @brief Проверка огрубления вида значения до вида узла
 *
 */
TEST(CodecYamlCommon, Kinds) {
	// Выполняем проверку того, что всякое число огрубляется до узла числа
	ASSERT_EQ(yaml::kind(yaml::type_t::INT8), yaml::kind_t::NUMBER);
	// Выполняем проверку огрубления целого без знака
	ASSERT_EQ(yaml::kind(yaml::type_t::UINT64), yaml::kind_t::NUMBER);
	// Выполняем проверку огрубления дробного
	ASSERT_EQ(yaml::kind(yaml::type_t::DOUBLE), yaml::kind_t::NUMBER);
	// Выполняем проверку огрубления числа, в родной вид не вместившегося
	ASSERT_EQ(yaml::kind(yaml::type_t::EXTENDED), yaml::kind_t::NUMBER);
	// Выполняем проверку огрубления строки
	ASSERT_EQ(yaml::kind(yaml::type_t::STRING), yaml::kind_t::STRING);
	// Выполняем проверку огрубления пустого значения
	ASSERT_EQ(yaml::kind(yaml::type_t::NIL), yaml::kind_t::NIL);
	// Выполняем проверку огрубления отметки времени
	ASSERT_EQ(yaml::kind(yaml::type_t::STAMP), yaml::kind_t::STAMP);
	// Выполняем проверку огрубления двоичного содержимого
	ASSERT_EQ(yaml::kind(yaml::type_t::BINARY), yaml::kind_t::BINARY);
	// Выполняем проверку огрубления неопределённого значения
	ASSERT_EQ(yaml::kind(yaml::type_t::UNDEFINED), yaml::kind_t::NONE);
}
/**
 * @brief Проверка разрешения видов ядровой схемой наречия 1.2
 *
 */
TEST(CodecYamlCommon, ResolveCore) {
	// Действующая схема разрешения
	const yaml::schema_t schema = yaml::schema_t::CORE;
	// Выполняем проверку написаний пустого значения
	ASSERT_EQ(yaml::resolve("~", schema), yaml::type_t::NIL);
	// Выполняем проверку написания пустого значения строчными буквами
	ASSERT_EQ(yaml::resolve("null", schema), yaml::type_t::NIL);
	// Выполняем проверку написания пустого значения прописными буквами
	ASSERT_EQ(yaml::resolve("NULL", schema), yaml::type_t::NIL);
	// Выполняем проверку пустой записи
	ASSERT_EQ(yaml::resolve("", schema), yaml::type_t::NIL);
	/**
	 * Выполняем проверку написания, описанием не предусмотренного
	 *
	 * @note Описание дозволяет ровно три написания, а не всякое: `nULL` есть строка
	 *
	 */
	ASSERT_EQ(yaml::resolve("nULL", schema), yaml::type_t::STRING);
	// Выполняем проверку логического значения
	ASSERT_EQ(yaml::resolve("true", schema), yaml::type_t::BOOL);
	// Выполняем проверку логического значения прописными буквами
	ASSERT_EQ(yaml::resolve("FALSE", schema), yaml::type_t::BOOL);
	/**
	 * Выполняем проверку написаний наречия 1.1, ядровой схемою не признаваемых
	 *
	 * @note Здесь и лежит беда, известная под именем норвежской: страна NO обязана
	 *       остаться строкой
	 *
	 */
	ASSERT_EQ(yaml::resolve("no", schema), yaml::type_t::STRING);
	// Выполняем проверку написания NO прописными буквами
	ASSERT_EQ(yaml::resolve("NO", schema), yaml::type_t::STRING);
	// Выполняем проверку написания on
	ASSERT_EQ(yaml::resolve("on", schema), yaml::type_t::STRING);
	// Выполняем проверку целого десятичного числа
	ASSERT_EQ(yaml::resolve("42", schema), yaml::type_t::NUMBER);
	// Выполняем проверку целого числа со знаком
	ASSERT_EQ(yaml::resolve("-42", schema), yaml::type_t::NUMBER);
	// Выполняем проверку целого числа с ведущим плюсом
	ASSERT_EQ(yaml::resolve("+42", schema), yaml::type_t::NUMBER);
	// Выполняем проверку восьмеричной записи наречия 1.2
	ASSERT_EQ(yaml::resolve("0o17", schema), yaml::type_t::NUMBER);
	// Выполняем проверку шестнадцатеричной записи
	ASSERT_EQ(yaml::resolve("0x1F", schema), yaml::type_t::NUMBER);
	/**
	 * Выполняем проверку записи с ведущим нулём
	 *
	 * @note Ядровая схема ведущего нуля восьмеричной записью не считает: `017` есть
	 *       обыкновенное десятичное семнадцать
	 *
	 */
	ASSERT_EQ(yaml::resolve("017", schema), yaml::type_t::NUMBER);
	// Выполняем проверку двоичной записи, ядровой схемою не признаваемой
	ASSERT_EQ(yaml::resolve("0b1010", schema), yaml::type_t::STRING);
	// Выполняем проверку разделения разрядов, ядровой схемою не признаваемого
	ASSERT_EQ(yaml::resolve("1_000", schema), yaml::type_t::STRING);
	// Выполняем проверку шестидесятиричной записи, ядровой схемою не признаваемой
	ASSERT_EQ(yaml::resolve("12:30", schema), yaml::type_t::STRING);
	// Выполняем проверку дробного числа
	ASSERT_EQ(yaml::resolve("3.14", schema), yaml::type_t::NUMBER);
	// Выполняем проверку записи числа порядком
	ASSERT_EQ(yaml::resolve("1e3", schema), yaml::type_t::NUMBER);
	// Выполняем проверку записи числа без целой части
	ASSERT_EQ(yaml::resolve(".5", schema), yaml::type_t::NUMBER);
	// Выполняем проверку записи порядка без цифр
	ASSERT_EQ(yaml::resolve("1e", schema), yaml::type_t::STRING);
	// Выполняем проверку записи бесконечности
	ASSERT_EQ(yaml::resolve(".inf", schema), yaml::type_t::DOUBLE);
	// Выполняем проверку записи бесконечности со знаком
	ASSERT_EQ(yaml::resolve("-.inf", schema), yaml::type_t::DOUBLE);
	// Выполняем проверку записи нечисловой величины
	ASSERT_EQ(yaml::resolve(".nan", schema), yaml::type_t::DOUBLE);
	/**
	 * Выполняем проверку записи даты
	 *
	 * @note Отметок времени наречие 1.2 не знает вовсе, и дата есть там строка
	 *
	 */
	ASSERT_EQ(yaml::resolve("2001-12-14", schema), yaml::type_t::STRING);
}
/**
 * @brief Проверка разрешения видов схемою наречия 1.1
 *
 */
TEST(CodecYamlCommon, ResolveLegacy) {
	// Действующая схема разрешения
	const yaml::schema_t schema = yaml::schema_t::LEGACY;
	// Выполняем проверку логического значения наречия 1.1
	ASSERT_EQ(yaml::resolve("no", schema), yaml::type_t::BOOL);
	// Выполняем проверку логического значения одною буквой
	ASSERT_EQ(yaml::resolve("y", schema), yaml::type_t::BOOL);
	// Выполняем проверку логического значения включением
	ASSERT_EQ(yaml::resolve("ON", schema), yaml::type_t::BOOL);
	// Выполняем проверку восьмеричной записи с ведущим нулём
	ASSERT_EQ(yaml::resolve("0777", schema), yaml::type_t::NUMBER);
	// Выполняем проверку двоичной записи
	ASSERT_EQ(yaml::resolve("0b1010", schema), yaml::type_t::NUMBER);
	// Выполняем проверку разделения разрядов знаком подчёркивания
	ASSERT_EQ(yaml::resolve("1_000", schema), yaml::type_t::NUMBER);
	// Выполняем проверку шестидесятиричной записи
	ASSERT_EQ(yaml::resolve("12:30", schema), yaml::type_t::NUMBER);
	// Выполняем проверку шестидесятиричной записи о трёх частях
	ASSERT_EQ(yaml::resolve("190:20:30", schema), yaml::type_t::NUMBER);
	// Выполняем проверку шестидесятиричной записи с дробной частью
	ASSERT_EQ(yaml::resolve("12:30.5", schema), yaml::type_t::NUMBER);
	// Выполняем проверку записи, шестидесятиричной не являющейся
	ASSERT_EQ(yaml::resolve("12:ab", schema), yaml::type_t::STRING);
	/**
	 * Выполняем проверку разделения разрядов знаком подчёркивания у записи по основанию
	 *
	 * @note Записи по основанию разбирает свой заход, отдельный от десятичной: дозволение
	 *       подчёркивания у него своё, и проверка `1_000` его не задевает вовсе
	 *
	 */
	ASSERT_EQ(yaml::resolve("0x1_F", schema), yaml::type_t::NUMBER);
	/**
	 * Выполняем проверку того, что записи восьмеричной наречия 1.2 наречие 1.1 не знает
	 *
	 * @note Описание 1.1 указателя `0o` не имеет вовсе - восьмеричное пишется там ведущим
	 *       нулём, `017`, - и запись `0o1_7` наречием тем есть строка. Прежде тут стояло
	 *       утверждение обратное, и оно закрепляло чтение, описанию противное
	 *
	 */
	ASSERT_EQ(yaml::resolve("0o1_7", schema), yaml::type_t::STRING);
	// Выполняем проверку того, что восьмеричное наречия 1.1 пишется ведущим нулём
	ASSERT_EQ(yaml::resolve("01_7", schema), yaml::type_t::NUMBER);
	// Выполняем проверку разделения разрядов у записи двоичной
	ASSERT_EQ(yaml::resolve("0b1_0", schema), yaml::type_t::NUMBER);
	/**
	 * Выполняем проверку того, что подчёркивание схемою ядровой не дозволено
	 *
	 * @note Заход этот стоит рядом нарочно: приятие подчёркивания всякою схемой отвечало
	 *       бы тем же ожиданиям, и порча дозволения осталась бы незамечена
	 *
	 */
	ASSERT_EQ(yaml::resolve("0x1_F", yaml::schema_t::CORE), yaml::type_t::STRING);
}
/**
 * @brief Проверка разрешения видов схемою строгого соответствия правилам JSON
 *
 */
TEST(CodecYamlCommon, ResolveJson) {
	// Действующая схема разрешения
	const yaml::schema_t schema = yaml::schema_t::JSON;
	// Выполняем проверку пустого значения
	ASSERT_EQ(yaml::resolve("null", schema), yaml::type_t::NIL);
	// Выполняем проверку написания пустого значения, правилам JSON не отвечающего
	ASSERT_EQ(yaml::resolve("~", schema), yaml::type_t::STRING);
	// Выполняем проверку написания логического значения с прописной буквы
	ASSERT_EQ(yaml::resolve("True", schema), yaml::type_t::STRING);
	// Выполняем проверку целого числа
	ASSERT_EQ(yaml::resolve("42", schema), yaml::type_t::NUMBER);
	// Выполняем проверку записи с ведущим нулём, правилами JSON запрещённой
	ASSERT_EQ(yaml::resolve("017", schema), yaml::type_t::STRING);
	// Выполняем проверку записи с ведущим плюсом, правилами JSON запрещённой
	ASSERT_EQ(yaml::resolve("+42", schema), yaml::type_t::STRING);
	// Выполняем проверку шестнадцатеричной записи, правилами JSON запрещённой
	ASSERT_EQ(yaml::resolve("0x1F", schema), yaml::type_t::STRING);
	// Выполняем проверку записи бесконечности, правилами JSON запрещённой
	ASSERT_EQ(yaml::resolve(".inf", schema), yaml::type_t::STRING);
}
/**
 * @brief Проверка разрешения видов схемою, признающей одни лишь строки
 *
 */
TEST(CodecYamlCommon, ResolveFailsafe) {
	// Действующая схема разрешения
	const yaml::schema_t schema = yaml::schema_t::FAILSAFE;
	// Выполняем проверку того, что пустое значение осталось строкой
	ASSERT_EQ(yaml::resolve("~", schema), yaml::type_t::STRING);
	// Выполняем проверку того, что логическое значение осталось строкой
	ASSERT_EQ(yaml::resolve("true", schema), yaml::type_t::STRING);
	// Выполняем проверку того, что число осталось строкой
	ASSERT_EQ(yaml::resolve("42", schema), yaml::type_t::STRING);
}
/**
 * @brief Проверка допустимости имён меток и ссылок
 *
 */
TEST(CodecYamlCommon, Anchors) {
	// Выполняем проверку обыкновенного имени метки
	ASSERT_TRUE(yaml::anchored("base"));
	// Выполняем проверку имени метки со знаком подчёркивания
	ASSERT_TRUE(yaml::anchored("base_1"));
	// Выполняем проверку пустого имени метки
	ASSERT_FALSE(yaml::anchored(""));
	// Выполняем проверку имени метки с пробелом
	ASSERT_FALSE(yaml::anchored("base one"));
	// Выполняем проверку имени метки со скобкой поточного построения
	ASSERT_FALSE(yaml::anchored("base[1]"));
	// Выполняем проверку имени метки с запятой
	ASSERT_FALSE(yaml::anchored("base,one"));
	// Выполняем проверку имени метки, предел длины превышающего
	/**
	 * Выполняем проверку имени метки длиною ровно в предел
	 *
	 * @note Проверялась прежде одна сторона границы - имя длиннее предела. Сторона
	 *       принимающая держится теперь тоже: без неё сдвиг предела на единицу проверкою
	 *       не ловится, что порчею и доказано
	 *
	 */
	ASSERT_TRUE(yaml::anchored(string(yaml::MAX_ANCHOR, 'a')));
	// Выполняем проверку отказа на имени метки длиною в MAX_ANCHOR + 1 знак
	ASSERT_FALSE(yaml::anchored(string((yaml::MAX_ANCHOR + 1), 'a')));
}
/**
 * @brief Проверка выбора вида записи скалярного значения
 *
 */
TEST(CodecYamlCommon, Quoting) {
	// Действующая схема разрешения
	const yaml::schema_t schema = yaml::schema_t::CORE;
	// Выполняем проверку обыкновенного значения
	ASSERT_EQ(yaml::quoting("hello", schema, false), yaml::style_t::PLAIN);
	// Выполняем проверку значения с пробелом
	ASSERT_EQ(yaml::quoting("hello world", schema, false), yaml::style_t::PLAIN);
	/**
	 * Выполняем проверку значения с двоеточием без пробела за ним
	 *
	 * @note Двоеточие отделяет имя пары лишь тогда, когда за ним стоит пробельный знак:
	 *       `a:b` есть значение целиком
	 *
	 */
	ASSERT_EQ(yaml::quoting("a:b", schema, false), yaml::style_t::PLAIN);
	// Выполняем проверку значения с двоеточием и пробелом за ним
	ASSERT_EQ(yaml::quoting("a: b", schema, false), yaml::style_t::SINGLE);
	/**
	 * Выполняем проверку двоеточия внутри имени пары
	 *
	 * @note Имя пары строже значения: там двоеточие оборвало бы имя на себе
	 *
	 */
	ASSERT_EQ(yaml::quoting("a:b", schema, true), yaml::style_t::SINGLE);
	/**
	 * Выполняем проверку знака примечания без пробела перед ним
	 *
	 * @note Примечание открывается решёткой лишь за пробельным знаком либо в начале
	 *       записи: `b#c` есть значение целиком
	 *
	 */
	ASSERT_EQ(yaml::quoting("b#c", schema, false), yaml::style_t::PLAIN);
	// Выполняем проверку знака примечания с пробелом перед ним
	ASSERT_EQ(yaml::quoting("b #c", schema, false), yaml::style_t::SINGLE);
	// Выполняем проверку знака примечания в начале записи
	ASSERT_EQ(yaml::quoting("#c", schema, false), yaml::style_t::SINGLE);
	// Выполняем проверку значения с обвязкой пробелами
	ASSERT_EQ(yaml::quoting(" x", schema, false), yaml::style_t::SINGLE);
	// Выполняем проверку пустого значения
	ASSERT_EQ(yaml::quoting("", schema, false), yaml::style_t::SINGLE);
	// Выполняем проверку значения с переводом строки
	ASSERT_EQ(yaml::quoting("одна\nдве", schema, false), yaml::style_t::DOUBLE);
	// Выполняем проверку значения со скобкой поточного построения
	ASSERT_EQ(yaml::quoting("[перечень]", schema, false), yaml::style_t::SINGLE);
	// Выполняем проверку значения со знаком доли, значащим лишь первым знаком
	ASSERT_EQ(yaml::quoting("100%", schema, false), yaml::style_t::PLAIN);
	// Выполняем проверку значения, начинающегося со знака объявления перечня
	ASSERT_EQ(yaml::quoting("- x", schema, false), yaml::style_t::SINGLE);
	// Выполняем проверку значения со знаком объявления перечня без пробела за ним
	ASSERT_EQ(yaml::quoting("-x", schema, false), yaml::style_t::PLAIN);
	/**
	 * Выполняем проверку значений, схемою разрешаемых не строкой
	 *
	 * @note Ограда здесь необходима: без неё строка `12` вернулась бы числом
	 *
	 */
	ASSERT_EQ(yaml::quoting("12", schema, false), yaml::style_t::SINGLE);
	// Выполняем проверку значения, разрешаемого логическим
	ASSERT_EQ(yaml::quoting("true", schema, false), yaml::style_t::SINGLE);
	// Выполняем проверку значения, ядровой схемою разрешаемого строкой
	ASSERT_EQ(yaml::quoting("yes", schema, false), yaml::style_t::PLAIN);
	// Выполняем проверку того же значения схемою наречия 1.1
	ASSERT_EQ(yaml::quoting("yes", yaml::schema_t::LEGACY, false), yaml::style_t::SINGLE);
}
/**
 * @brief Проверка согласия выбора ограды с разрешением видов
 *
 * @details Проверка эта стережёт главную опасность записи: значение, записанное без
 * ограды, обязано читаться обратно строкой. Расхождение здесь означало бы, что запись
 * выдаёт текст, который собственное чтение прочтёт иначе
 *
 * @note Два свода правил - разрешение и выбор ограды - разойдутся при первой же правке
 *       одного из них, и проверка эта сличает их сплошным перебором по всем схемам
 *
 */
TEST(CodecYamlCommon, QuotingAgreement) {
	/**
	 * Образцы значений, охватывающие оба наречия и оба положения записи
	 */
	const vector <string> samples = {
		"hello", "hello world", "a:b", "b#c", "-x", "12", "0x1F", "yes", "no", "on", "~",
		"null", ".inf", ".nan", "017", "0777", "1_000", "12:30", "3.14", "1e3", "", " x",
		"true", "False", "2001-12-14", "текст", "a: b", "b #c", "?", "-", ":", "@ссылка",
		"100%", "x*y", "a|b", "0b1010", "y", "N", "+42", ".5", "1.", "12:30.5"
	};
	/**
	 * Схемы разрешения видов скалярных значений
	 */
	const vector <yaml::schema_t> schemas = {
		yaml::schema_t::FAILSAFE, yaml::schema_t::JSON,
		yaml::schema_t::CORE, yaml::schema_t::LEGACY
	};
	/**
	 * Выполняем перебор всех схем разрешения
	 */
	for(const yaml::schema_t schema : schemas){
		/**
		 * Выполняем перебор всех образцов значений
		 */
		for(const string & sample : samples){
			/**
			 * Выполняем перебор записи значением и именем пары
			 */
			for(const bool key : {false, true}){
				/**
				 * Если образец записывается без ограды
				 */
				if(yaml::quoting(sample, schema, key) == yaml::style_t::PLAIN){
					// Выполняем проверку того, что образец читается обратно строкой
					ASSERT_EQ(yaml::resolve(sample, schema), yaml::type_t::STRING)
						<< "значение «" << sample << "» пишется без ограды, а читается видом "
						<< yaml::name(yaml::resolve(sample, schema));
				}
			}
		}
	}
}
/**
 * @brief Проверка разбора записи числа к самому узкому вмещающему виду
 *
 * @details Разбор ведётся действующей схемой: `0777` есть 511 по наречию 1.1 и строка
 * по наречию 1.2, а `12:30` есть 750 там же
 *
 * @note Потоковое чтение число не разбирает вовсе и выдаёт сборный вид `NUMBER`:
 *       разбирать всякое число, никем не затребованное, значило бы платить за то, чего
 *       потребитель не просил. Разбирает его дерево при постройке своей
 *
 */
TEST(CodecYamlCommon, Narrow) {
	/**
	 * Выполняем проверку выбора самого узкого вида, число вмещающего
	 */
	{
		// Разобранное число всеми видами его
		yaml::numeric_t number;
		// Выполняем проверку вида числа, в один байт без знака вмещающегося
		ASSERT_EQ(yaml::narrow("12", yaml::schema_t::CORE, number), yaml::type_t::UINT8);
		// Выполняем проверку разобранного числа
		ASSERT_EQ(number.natural, 12u);
		// Выполняем проверку вида числа, в один байт без знака не вмещающегося
		ASSERT_EQ(yaml::narrow("256", yaml::schema_t::CORE, number), yaml::type_t::UINT16);
		// Выполняем проверку вида числа со знаком
		ASSERT_EQ(yaml::narrow("-1250", yaml::schema_t::CORE, number), yaml::type_t::INT16);
		// Выполняем проверку разобранного числа со знаком
		ASSERT_EQ(number.integer, -1250);
	}
	/**
	 * Выполняем проверку разбора чисел иных систем счисления
	 */
	{
		// Разобранное число всеми видами его
		yaml::numeric_t number;
		// Выполняем проверку разбора шестнадцатеричной записи
		ASSERT_EQ(yaml::narrow("0x1F", yaml::schema_t::CORE, number), yaml::type_t::UINT8);
		// Выполняем проверку разобранного шестнадцатеричного числа
		ASSERT_EQ(number.natural, 31u);
		// Выполняем проверку разбора восьмеричной записи наречия 1.2
		ASSERT_EQ(yaml::narrow("0o755", yaml::schema_t::CORE, number), yaml::type_t::UINT16);
		// Выполняем проверку разобранного восьмеричного числа
		ASSERT_EQ(number.natural, 493u);
	}
	/**
	 * Выполняем проверку разбора дробных чисел
	 */
	{
		// Разобранное число всеми видами его
		yaml::numeric_t number;
		// Выполняем проверку разбора дробного числа
		ASSERT_EQ(yaml::narrow("3.14159", yaml::schema_t::CORE, number), yaml::type_t::DOUBLE);
		// Выполняем проверку разобранного дробного числа
		ASSERT_DOUBLE_EQ(number.real, 3.14159);
		// Выполняем проверку разбора числа показательного вида
		ASSERT_EQ(yaml::narrow("-2.5e-13", yaml::schema_t::CORE, number), yaml::type_t::DOUBLE);
		// Выполняем проверку разобранного числа показательного вида
		ASSERT_DOUBLE_EQ(number.real, -2.5e-13);
		// Выполняем проверку разбора бесконечности
		ASSERT_EQ(yaml::narrow("-.inf", yaml::schema_t::CORE, number), yaml::type_t::DOUBLE);
		// Выполняем проверку разобранной бесконечности
		ASSERT_TRUE(::isinf(number.real) && (number.real < 0));
		// Выполняем проверку разбора нечисловой величины
		ASSERT_EQ(yaml::narrow(".nan", yaml::schema_t::CORE, number), yaml::type_t::DOUBLE);
		// Выполняем проверку разобранной нечисловой величины
		ASSERT_TRUE(::isnan(number.real));
	}
	/**
	 * Выполняем проверку пределов целых чисел
	 */
	{
		// Разобранное число всеми видами его
		yaml::numeric_t number;
		// Выполняем проверку разбора наибольшего целого без знака
		ASSERT_EQ(yaml::narrow("18446744073709551615", yaml::schema_t::CORE, number), yaml::type_t::UINT64);
		// Выполняем проверку разобранного наибольшего целого без знака
		ASSERT_EQ(number.natural, 18446744073709551615ull);
		// Выполняем проверку разбора наименьшего целого со знаком
		ASSERT_EQ(yaml::narrow("-9223372036854775808", yaml::schema_t::CORE, number), yaml::type_t::INT64);
		// Выполняем проверку разобранного наименьшего целого со знаком
		ASSERT_EQ(number.integer, numeric_limits <int64_t>::min());
		/**
		 * Выполняем проверку разбора числа, ни в один родной вид не вместимого
		 *
		 * @note Число такое хранится записью своей и выдаётся дробным приближением:
		 *       отбросить его значило бы потерять содержимое, записанное текстом верно
		 *
		 */
		ASSERT_EQ(yaml::narrow("99999999999999999999999999", yaml::schema_t::CORE, number), yaml::type_t::EXTENDED);
		// Выполняем проверку дробного приближения числа
		ASSERT_DOUBLE_EQ(number.real, 1e26);
	}
	/**
	 * Выполняем проверку разбора чисел наречия 1.1
	 */
	{
		// Разобранное число всеми видами его
		yaml::numeric_t number;
		/**
		 * Выполняем проверку разбора восьмеричной записи с ведущим нулём
		 *
		 * @note Ведущий нуль знаменует здесь восьмеричную запись, и `0777` есть 511
		 *
		 */
		ASSERT_EQ(yaml::narrow("0777", yaml::schema_t::LEGACY, number), yaml::type_t::UINT16);
		// Выполняем проверку разобранного восьмеричного числа
		ASSERT_EQ(number.natural, 511u);
		// Выполняем проверку разбора двоичной записи
		ASSERT_EQ(yaml::narrow("0b1010", yaml::schema_t::LEGACY, number), yaml::type_t::UINT8);
		// Выполняем проверку разобранного двоичного числа
		ASSERT_EQ(number.natural, 10u);
		/**
		 * Выполняем проверку разбора шестидесятиричной записи
		 *
		 * @note Записью этой пользуются для времени и углов: `12:30` есть 750
		 *
		 */
		ASSERT_EQ(yaml::narrow("12:30", yaml::schema_t::LEGACY, number), yaml::type_t::UINT16);
		// Выполняем проверку разобранного шестидесятиричного числа
		ASSERT_EQ(number.natural, 750u);
		// Выполняем проверку разбора шестидесятиричной записи с дробной частью
		ASSERT_EQ(yaml::narrow("190:20:30.15", yaml::schema_t::LEGACY, number), yaml::type_t::DOUBLE);
		// Выполняем проверку разобранного шестидесятиричного числа с дробной частью
		ASSERT_DOUBLE_EQ(number.real, 685230.15);
		/**
		 * Выполняем проверку разбора записи со знаком подчёркивания
		 *
		 * @note Знак этот наречие 1.1 дозволяет между разрядами для удобочитаемости
		 *
		 */
		ASSERT_EQ(yaml::narrow("1_000_000", yaml::schema_t::LEGACY, number), yaml::type_t::UINT32);
		// Выполняем проверку разобранного числа со знаком подчёркивания
		ASSERT_EQ(number.natural, 1000000u);
	}
	/**
	 * Выполняем проверку отказа записи, числом не являющейся
	 *
	 * @note Разрешение стоит прежде разбора нарочно: своды правил у них разойтись не
	 *       вправе, и разбор берётся лишь за то, что разрешение числом признало
	 *
	 */
	{
		// Разобранное число всеми видами его
		yaml::numeric_t number;
		// Выполняем проверку отказа записи, числом не являющейся
		ASSERT_EQ(yaml::narrow("текст", yaml::schema_t::CORE, number), yaml::type_t::UNDEFINED);
		/**
		 * Выполняем проверку записи с ведущим нулём вне наречия 1.1
		 *
		 * @note Запись эта числом остаётся и здесь, но числом иным: наречие 1.2 читает её
		 *       десятичной и выдаёт 777, а наречие 1.1 - восьмеричной и выдаёт 511. Запрета
		 *       ведущего нуля наречие 1.2 не знает вовсе, и тем оно от JSON расходится
		 *
		 */
		ASSERT_EQ(yaml::narrow("0777", yaml::schema_t::CORE, number), yaml::type_t::UINT16);
		// Выполняем проверку разобранного десятичного числа
		ASSERT_EQ(number.natural, 777u);
		// Выполняем проверку отказа шестидесятиричной записи вне наречия 1.1
		ASSERT_EQ(yaml::narrow("12:30", yaml::schema_t::CORE, number), yaml::type_t::UNDEFINED);
		// Выполняем проверку отказа записи под схемою, признающей одни лишь строки
		ASSERT_EQ(yaml::narrow("12", yaml::schema_t::FAILSAFE, number), yaml::type_t::UNDEFINED);
	}
}
/**
 * @brief Проверка выбора двойной ограды по неотменимым знакам
 *
 * @details Знак управляющий записать без отмены нельзя вовсе, и двойная ограда нужна ему
 *          независимо от того, чем значение разрешается действующей схемой. Проверка
 *          неотменимых оттого идёт прежде разрешения вида, а не за ним
 *
 * @note Нашёл это ворошитель сличением перезаписи: значение с переводом строки
 *       разрешалось видом, строкою не являющимся, получало ограду одинарную и растекалось
 *       по строкам, обратным чтением уже не читаясь
 *
 */
TEST(CodecYamlCommon, QuotingEscapes) {
	// Выполняем проверку выбора двойной ограды для многострочного значения
	ASSERT_EQ(yaml::quoting("\"\"\n  a:b\n", yaml::schema_t::CORE, false), yaml::style_t::DOUBLE);
	// Выполняем проверку выбора двойной ограды для многострочного имени пары
	ASSERT_EQ(yaml::quoting("\"\"\n  a:b\n", yaml::schema_t::CORE, true), yaml::style_t::DOUBLE);
	// Выполняем проверку выбора двойной ограды для значения со знаком горизонтальной подачи
	ASSERT_EQ(yaml::quoting("12\t30", yaml::schema_t::CORE, false), yaml::style_t::DOUBLE);
	// Выполняем проверку выбора двойной ограды для записи, числом разрешаемой
	ASSERT_EQ(yaml::quoting("12\n30", yaml::schema_t::CORE, false), yaml::style_t::DOUBLE);
	// Выполняем проверку того, что запись без неотменимых знаков ограды двойной не требует
	ASSERT_EQ(yaml::quoting("12", yaml::schema_t::CORE, false), yaml::style_t::SINGLE);
}
/**
 * @brief Проверка разбора шестидесятиричной записи за пределом целого вида
 *
 * @details Разряды шестидесятиричной записи накапливаются дробным видом, и число их
 *          описанием не ограничено вовсе: запись из десятка разрядов выходит за предел
 *          целого. Приведение такого числа к целому есть неопределённое поведение, и
 *          оттого оно выдаётся дробным видом
 *
 * @note Нашёл это ворошитель под UBSan
 *
 */
TEST(CodecYamlCommon, NarrowSexagesimalOverflow) {
	// Разобранное число, видами своими
	yaml::numeric_t number;
	// Выполняем проверку выдачи дробного вида по числу за пределом целого
	ASSERT_EQ(yaml::narrow("1:1:1:1:1:1:1:1:1:1:1:1", yaml::schema_t::LEGACY, number), yaml::type_t::DOUBLE);
	// Выполняем проверку выдачи узкого целого вида по числу в пределе
	ASSERT_EQ(yaml::narrow("12:30", yaml::schema_t::LEGACY, number), yaml::type_t::UINT16);
	// Выполняем проверку разобранного числа
	ASSERT_EQ(number.natural, 750u);
}
/**
 * @brief Проверка дробного приближения записей иного основания
 *
 * @details Число, за предел целого вышедшее, хранится записью своей, а наружу выдаётся
 * приближением дробным. Собиралось оно разбором дробного числа, а тот основания записи
 * не знает: запись `0xFFFFFFFFFFFFFFFFFF` он читал нулём - разрядов шестнадцатеричных
 * без указателя он не признаёт, - а восьмеричную запись наречия 1.1 читал десятичной
 *
 * @note Нашло это чтение кода с нуля
 *
 */
TEST(CodecYamlCommon, NarrowRadixApproximation) {
	// Разобранное число записи
	yaml::numeric_t number;
	/**
	 * Выполняем проверку шестнадцатеричной записи за пределом целого
	 */
	ASSERT_EQ(yaml::narrow("0xFFFFFFFFFFFFFFFFFF", yaml::schema_t::CORE, number), yaml::type_t::EXTENDED);
	// Выполняем проверку дробного приближения шестнадцатеричной записи
	ASSERT_NEAR(number.real, 4722366482869645213695., 1e8);
	/**
	 * Выполняем проверку восьмеричной записи наречия 1.1 за пределом целого
	 */
	ASSERT_EQ(yaml::narrow("07777777777777777777777777", yaml::schema_t::LEGACY, number), yaml::type_t::EXTENDED);
	// Выполняем проверку дробного приближения восьмеричной записи
	ASSERT_NEAR(number.real, 37778931862957161709567., 1e9);
	/**
	 * Выполняем проверку двоичной записи наречия 1.1 за пределом целого
	 */
	ASSERT_EQ(yaml::narrow("0b" + string(80, '1'), yaml::schema_t::LEGACY, number), yaml::type_t::EXTENDED);
	// Выполняем проверку дробного приближения двоичной записи
	ASSERT_NEAR(number.real, 1208925819614629174706175., 1e11);
	/**
	 * Выполняем проверку того, что десятичная запись приближается по-прежнему
	 */
	ASSERT_EQ(yaml::narrow("99999999999999999999999999", yaml::schema_t::CORE, number), yaml::type_t::EXTENDED);
	// Выполняем проверку дробного приближения десятичной записи
	ASSERT_NEAR(number.real, 1e26, 1e12);
	/**
	 * Выполняем проверку того, что запись со знаком минус приближается верно
	 *
	 * @note Схема взята наречия 1.1: знак у записи шестнадцатеричной дозволен ОДНИМ
	 *       ЛИШЬ наречием 1.1, а описание 1.2 даёт целому лексику
	 *       `[-+]?[0-9]+ | 0o[0-7]+ | 0x[0-9a-fA-F]+`, где знак стоит у одной лишь
	 *       записи десятичной. Прежде тут стояла схема 1.2, и проверка закрепляла
	 *       чтение, описанию противное
	 *
	 */
	ASSERT_EQ(yaml::narrow("-0xFFFFFFFFFFFFFFFFFF", yaml::schema_t::LEGACY, number), yaml::type_t::EXTENDED);
	// Выполняем проверку знака дробного приближения
	ASSERT_NEAR(number.real, -4722366482869645213695., 1e8);
	/**
	 * Выполняем проверку того, что схема 1.2 записи той же числом не признаёт вовсе
	 */
	ASSERT_EQ(yaml::narrow("-0xFFFFFFFFFFFFFFFFFF", yaml::schema_t::CORE, number), yaml::type_t::UNDEFINED);
}
/**
 * @brief Проверка описаний кодов отказа и названий видов, набором не взятых
 *
 * @details Описания трёх кодов отказа - файла неоткрытого, узла ненайденного и пути
 *          ошибочного - и выдачи названий при виде неведомом лежали в стороне от всех
 *          трёх прогонов сразу: перечень кодов у проверки описаний три эти кода не
 *          нёс, а вида неведомого разбор не порождает вовсе
 *
 * @note Выдача при виде неведомом нужна журналу: получив число, перечню не
 *       принадлежащее, она обязана выдать слово, а не пустоту да не мусор с памяти
 *
 * @warning Порчею взяты два места из шести - описание узла ненайденного и название
 *          вида узла неведомого, - и подмена выдачи всякого из них проверку валит.
 *          Прочие четыре того же вида и держатся утверждениями теми же; порознь они
 *          не доказаны, ибо всякое доказательство здесь стоит полной пересборки стенда
 *
 */
TEST(CodecYamlCommon, MessagesAndUnknownNames) {
	/**
	 * Выполняем проверку описаний кодов отказа, перечнем проверки не взятых
	 */
	{
		// Коды отказа, описания каких проверяются
		const yaml::error_t errors[] = {
			// Файл документа открыть не удалось
			yaml::error_t::FILE_NOT_OPENED,
			// Узла по такому пути документ не несёт
			yaml::error_t::UNKNOWN_NODE,
			// Путь к узлу построен ошибочно
			yaml::error_t::INVALID_PATH,
			// Запись не отвечает построению, на этом месте открытому
			yaml::error_t::UNEXPECTED_CONTENT
		};
		/**
		 * Выполняем перебор проверяемых кодов отказа
		 */
		for(const yaml::error_t error : errors){
			// Получаем описание кода отказа
			const string description(yaml::message(error));
			// Выполняем проверку того, что описание не пусто
			ASSERT_FALSE(description.empty()) << static_cast <unsigned> (error);
			// Выполняем проверку того, что описание кодом отказа не является
			ASSERT_NE(description, "unknown error") << static_cast <unsigned> (error);
		}
	}
	/**
	 * Выполняем проверку выдачи описания при коде отказа неведомом
	 */
	{
		// Выполняем проверку описания, коду неведомому выдаваемого
		ASSERT_STREQ(yaml::message(static_cast <yaml::error_t> (0xFE)), "unknown error");
		/**
		 * Выполняем проверку того, что описание отказа дано по-английски
		 *
		 * @note Договор един у девяти кодеков рамки: описания отказов даются одним языком.
		 *       Кодек YAML был единственным, кто отвечал по-русски, - и отвечал вперемешку,
		 *       ибо коды, заведённые позже, описания имели уже английские
		 *
		 */
		for(uint16_t i = 0; i <= 0xFF; i++){
			// Получаем описание очередного кода отказа
			const string description(yaml::message(static_cast <yaml::error_t> (i)));
			/**
			 * Выполняем перебор всех знаков описания кода отказа
			 */
			for(const char letter : description)
				// Выполняем проверку того, что знак описания принадлежит набору ASCII
				ASSERT_LT(static_cast <uint8_t> (letter), 0x80) << i << ": " << description;
		}
	}
	/**
	 * Выполняем проверку выдачи названий при виде неведомом
	 */
	{
		// Выполняем проверку названия, виду узла неведомому выдаваемого
		ASSERT_STREQ(yaml::name(static_cast <yaml::kind_t> (0xFE)), "unknown");
		// Выполняем проверку названия, виду значения неведомому выдаваемого
		ASSERT_STREQ(yaml::name(static_cast <yaml::type_t> (0xFE000000)), "unknown");
		// Выполняем проверку названия, событию чтения неведомому выдаваемого
		ASSERT_STREQ(yaml::name(static_cast <yaml::event_t> (0xFE)), "UNKNOWN");
		// Выполняем проверку названия, кодировке неведомой выдаваемого
		ASSERT_STREQ(yaml::name(static_cast <yaml::encoding_t> (0xFE)), "unknown");
	}
}
/**
 * @brief Проверка вида записи значения с байтом, знака не составляющим
 *
 * @details Вид записи значения выбирается по его содержимому, и значение с байтом,
 *          последовательности Юникода не составляющим, обязано записываться двойною
 *          оградой: лишь она несёт управляющие последовательности, какими такой байт
 *          и записывается. Оградой одинарной либо вовсе без ограды он лёг бы в текст
 *          сырым, и читающий отверг бы запись собственного кодека
 *
 * @note Заход даётся прямым вызовом вывозимой связки: между проверкой и целью слоёв
 *       нет, и порча бьёт ровно в задуманное место
 *
 */
TEST(CodecYamlCommon, QuotingBrokenSequence) {
	// Значение с байтом, знака Юникода не составляющим
	const string broken = string("a\xFF" "b");
	// Выполняем проверку того, что значение записывается двойною оградой
	ASSERT_EQ(yaml::quoting(broken, yaml::schema_t::CORE, false), yaml::style_t::DOUBLE);
	// Выполняем проверку того, что значение обычное двойной ограды не требует
	ASSERT_NE(yaml::quoting("обычное", yaml::schema_t::CORE, false), yaml::style_t::DOUBLE);
}
/**
 * @brief Знак числа дозволен наречием 1.2 одной лишь записи десятичной
 *
 * @details Описание YAML 1.2 даёт целому лексику `[-+]?[0-9]+ | 0o[0-7]+ |
 *          0x[0-9a-fA-F]+`, и знак стоит в ней у ОДНОЙ ЛИШЬ записи десятичной.
 *          Наречие же 1.1 дозволяет знак и записи шестнадцатеричной с двоичной
 *
 * @note Прежде знак снимался разом для всех оснований, и запись `+0x10` читалась
 *       числом всякой схемою. Нашло это сличение записей с ведущим знаком по трём
 *       схемам разом - порознь ни одна схема порока не показывала
 *
 */
TEST(CodecYamlCommon, TheSignIsAllowedOnlyToTheDecimalNotationInTheDialect12){
	/**
	 * Выполняем проверку того, что знак у десятичной записи дозволен обоими наречиями
	 */
	ASSERT_EQ(yaml::resolve("+10", yaml::schema_t::CORE), yaml::type_t::NUMBER);
	// Выполняем проверку того, что знак у десятичной записи дозволен наречием 1.1
	ASSERT_EQ(yaml::resolve("-10", yaml::schema_t::LEGACY), yaml::type_t::NUMBER);
	/**
	 * Выполняем проверку того, что запись шестнадцатеричная без знака числом признаётся
	 */
	ASSERT_EQ(yaml::resolve("0x10", yaml::schema_t::CORE), yaml::type_t::NUMBER);
	/**
	 * Выполняем проверку того, что знак у записи шестнадцатеричной наречием 1.2 отвергнут
	 */
	ASSERT_EQ(yaml::resolve("+0x10", yaml::schema_t::CORE), yaml::type_t::STRING);
	// Выполняем проверку того, что и знак минуса у той же записи наречием 1.2 отвергнут
	ASSERT_EQ(yaml::resolve("-0x10", yaml::schema_t::CORE), yaml::type_t::STRING);
	/**
	 * Выполняем проверку того, что наречие 1.1 знак у записи шестнадцатеричной дозволяет
	 */
	ASSERT_EQ(yaml::resolve("+0x10", yaml::schema_t::LEGACY), yaml::type_t::NUMBER);
	// Выполняем проверку того, что наречие 1.1 дозволяет и знак минуса у той же записи
	ASSERT_EQ(yaml::resolve("-0x10", yaml::schema_t::LEGACY), yaml::type_t::NUMBER);
	/**
	 * Выполняем проверку того, что запись восьмеричная наречия 1.2 знака не терпит вовсе
	 *
	 * @note Запись `0o` есть принадлежность наречия 1.2, и знака описание ей не даёт;
	 *       наречие же 1.1 записи этой не знает вовсе, и знак ей не помощь
	 *
	 */
	ASSERT_EQ(yaml::resolve("+0o17", yaml::schema_t::CORE), yaml::type_t::STRING);
	// Выполняем проверку того, что запись восьмеричная без знака числом признаётся
	ASSERT_EQ(yaml::resolve("0o17", yaml::schema_t::CORE), yaml::type_t::NUMBER);
	/**
	 * Выполняем проверку того, что схема JSON ведущего плюса не терпит вовсе
	 *
	 * @note Описание JSON знака плюса числу не даёт, и запись `+10` там есть строка
	 *
	 */
	ASSERT_EQ(yaml::resolve("+10", yaml::schema_t::JSON), yaml::type_t::STRING);
	// Выполняем проверку того, что знак минуса схемою JSON дозволен
	ASSERT_EQ(yaml::resolve("-10", yaml::schema_t::JSON), yaml::type_t::NUMBER);
}
/**
 * @brief Указатель основания записи берётся строчным и по своему наречию
 *
 * @details Описание 1.2 даёт целому лексику `0x[0-9a-fA-F]+` да `0o[0-7]+`, описание
 *          1.1 - `[-+]?0x[0-9a-fA-F_]+` да ведущий нуль `[-+]?0[0-7_]+`. Заглавной
 *          буквы указателя нет ни в одном из описаний, а запись `0o` есть
 *          принадлежность одного лишь наречия 1.2
 *
 * @note Оба порока держались на том, что заход признания записи не сверялся со схемою
 *       вовсе: `0X10` признавалось числом обеими схемами, а `0o17` - и наречием 1.1,
 *       записи этой не знающим. Порознь ни одна схема порока не показывала
 *
 */
TEST(CodecYamlCommon, TheRadixMarkerIsLowercaseAndBelongsToItsOwnDialect){
	/**
	 * Выполняем проверку того, что указатель строчный признаётся обеими схемами
	 */
	ASSERT_EQ(yaml::resolve("0x1F", yaml::schema_t::CORE), yaml::type_t::NUMBER);
	// Выполняем проверку того, что указатель строчный признаётся наречием 1.1
	ASSERT_EQ(yaml::resolve("0x1F", yaml::schema_t::LEGACY), yaml::type_t::NUMBER);
	/**
	 * Выполняем проверку того, что указатель заглавный не признаётся ни одной схемою
	 */
	ASSERT_EQ(yaml::resolve("0X1F", yaml::schema_t::CORE), yaml::type_t::STRING);
	// Выполняем проверку того, что указатель заглавный не признаётся наречием 1.1
	ASSERT_EQ(yaml::resolve("0X1F", yaml::schema_t::LEGACY), yaml::type_t::STRING);
	/**
	 * Выполняем проверку того, что запись восьмеричная 1.2 признаётся схемою своей
	 */
	ASSERT_EQ(yaml::resolve("0o17", yaml::schema_t::CORE), yaml::type_t::NUMBER);
	/**
	 * Выполняем проверку того, что наречие 1.1 записи этой не знает вовсе
	 */
	ASSERT_EQ(yaml::resolve("0o17", yaml::schema_t::LEGACY), yaml::type_t::STRING);
	/**
	 * Выполняем проверку того, что восьмеричное наречия 1.1 пишется ведущим нулём
	 *
	 * @note Наречие 1.2 записи этой числом не признаёт: `017` есть там строка, и
	 *       расхождение это стережёт проверка `ResolveCore`
	 *
	 */
	ASSERT_EQ(yaml::resolve("017", yaml::schema_t::LEGACY), yaml::type_t::NUMBER);
}

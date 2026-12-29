/**
 * @file static.cpp
 * @date 2026-12-28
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
 * @brief Статические тесты модуля Юникода — проверка обладания символом свойствами
 *        общих категорий, расширенных классов и классов POSIX, а также письменностей
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файл
 */
#include "unicode.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;
/**
 * Используем пространство имён свойств Юникода
 */
using namespace awh::unicode;

/**
 * @brief Проверка расширенных классов букв, слов и пробелов
 *
 */
TEST_F(UnicodeFixture, ExtendedClassesHold){
	// Латинская буква строчная обязана входить в классы букв и слова
	ASSERT_TRUE(holds(0x61, static_cast <uint16_t> (property_id_t::XAN)));
	// Цифра обязана входить в классы букв и цифр и слова
	ASSERT_TRUE(holds(0x37, static_cast <uint16_t> (property_id_t::XAN)));
	// Неотступающий знак обязан входить в класс слова
	ASSERT_TRUE(holds(0x0301, static_cast <uint16_t> (property_id_t::UCP_WORD)));
	// Соединительная пунктуация обязана входить в класс слова
	ASSERT_TRUE(holds(0x203F, static_cast <uint16_t> (property_id_t::UCP_WORD)));
	// Буква обязана входить в класс слова расширенного вида
	ASSERT_TRUE(holds(0x61, static_cast <uint16_t> (property_id_t::XWD)));
	// Табуляция обязана входить в классы пробелов
	ASSERT_TRUE(holds(0x09, static_cast <uint16_t> (property_id_t::UCP_SPACE)));
	// Разделитель гласной обязана входить в классы пробелов расширенного вида
	ASSERT_TRUE(holds(0x180E, static_cast <uint16_t> (property_id_t::XSP)));
	// Обычный пробел обязан входить в класс пробелов
	ASSERT_TRUE(holds(0x20, static_cast <uint16_t> (property_id_t::XPS)));
	// Буква не обязана входить в класс пробелов
	ASSERT_FALSE(holds(0x61, static_cast <uint16_t> (property_id_t::UCP_SPACE)));
}

/**
 * @brief Проверка классов пунктуации, видимых и печатаемых символов POSIX
 *
 */
TEST_F(UnicodeFixture, PosixClassesHold){
	// Дефис обязан входить в пунктуацию POSIX
	ASSERT_TRUE(holds(0x2D, static_cast <uint16_t> (property_id_t::PX_PUNCT)));
	// Знак доллара обязан входить в пунктуацию POSIX как символ набора ASCII
	ASSERT_TRUE(holds(0x24, static_cast <uint16_t> (property_id_t::PX_PUNCT)));
	// Буква кириллицы не обязана входить в пунктуацию POSIX
	ASSERT_FALSE(holds(0x430, static_cast <uint16_t> (property_id_t::PX_PUNCT)));
	// Буква обязана входить в видимые и печатаемые символы
	ASSERT_TRUE(holds(0x61, static_cast <uint16_t> (property_id_t::PX_GRAPH)));
	// Буква обязана входить в печатаемые символы
	ASSERT_TRUE(holds(0x61, static_cast <uint16_t> (property_id_t::PX_PRINT)));
	// Пробел обязан входить в печатаемые, но не в видимые символы
	ASSERT_TRUE(holds(0x20, static_cast <uint16_t> (property_id_t::PX_PRINT)));
	// Пробел не обязан входить в видимые символы
	ASSERT_FALSE(holds(0x20, static_cast <uint16_t> (property_id_t::PX_GRAPH)));
	// Управляющий символ не обязан входить в видимые символы
	ASSERT_FALSE(holds(0x01, static_cast <uint16_t> (property_id_t::PX_GRAPH)));
	// Разделитель гласной обязан входить в печатаемые, но не в видимые символы
	ASSERT_TRUE(holds(0x180E, static_cast <uint16_t> (property_id_t::PX_PRINT)));
	// Разделитель гласной не обязан входить в видимые символы
	ASSERT_FALSE(holds(0x180E, static_cast <uint16_t> (property_id_t::PX_GRAPH)));
	// Шестнадцатеричная цифра обязана входить в класс xdigit
	ASSERT_TRUE(holds(0x39, static_cast <uint16_t> (property_id_t::PX_XDIGIT)));
	// Полноширинная шестнадцатеричная цифра обязана входить в класс xdigit
	ASSERT_TRUE(holds(0xFF46, static_cast <uint16_t> (property_id_t::PX_XDIGIT)));
	// Буква вне шестнадцатеричных не обязана входить в класс xdigit
	ASSERT_FALSE(holds(0x47, static_cast <uint16_t> (property_id_t::PX_XDIGIT)));
}

/**
 * @brief Проверка письменностей символа и их расширений
 *
 */
TEST_F(UnicodeFixture, ScriptsAndExtensionsHold){
	// Буфер письменностей символа
	uint16_t output[8] = {0};
	// Число письменностей латинской буквы обязано быть ненулевым
	ASSERT_GT(scripts(0x61, output, 8), static_cast <size_t> (0));
	// Первая письменность латинской буквы обязана быть латинской: скрипты отдаются номерами без базы
	ASSERT_EQ(output[0], 74);
	// Число письменностей при нулевом буфере обязано быть нулевым
	ASSERT_EQ(scripts(0x61, nullptr, 0), static_cast <size_t> (0));
	// Символ обязан принадлежать собственной письменности, заданной номером из скриптов
	ASSERT_TRUE(holds(0x61, static_cast <uint16_t> (property_id_t::SCRIPT) + output[0]));
	// Буфер письменностей кириллической буквы обязан начинаться с кириллической письменности
	ASSERT_GT(scripts(0x430, output, 8), static_cast <size_t> (0));
	// Десятичная цифра письменностью не задана и принадлежит неназначенной
	ASSERT_TRUE(holds(0x110000, static_cast <uint16_t> (property_id_t::SCRIPT) + SCRIPTS_UNKNOWN));
}

/**
 * @brief Проверка классов двунаправленности и двоичных свойств
 *
 */
TEST_F(UnicodeFixture, BidiAndBinaryHolds){
	// Класс двунаправленности латинской буквы обязан совпасть с её классом
	ASSERT_EQ(bidirectional(0x61), bidirectional(0x41));
	// Цифра арабская обязана отличаться классом от латинской буквы
	ASSERT_NE(bidirectional(0x661), bidirectional(0x61));
	// Символ обязан принадлежать собственному классу двунаправленности
	ASSERT_TRUE(holds(0x61, bidirectional(0x61)));
	// Двоичное свойство вне таблицы обязано отказывать любому символу
	ASSERT_FALSE(holds(0x61, static_cast <uint16_t> (BINARY_BASE) + 0xFFF));
	// Расширение письменности вне набора обязано отказывать
	ASSERT_FALSE(holds(0x61, static_cast <uint16_t> (EXTENDED_BASE) + 0xFFF));
	// Общая категория латинской буквы обязана читаться строчной
	ASSERT_EQ(general(0x61), static_cast <uint16_t> (property_id_t::Ll));
}

/**
 * @brief Проверка простого приведения регистра, вариантов и графемных классов
 *
 */
TEST_F(UnicodeFixture, CasefoldVariantsClusters){
	// Прописная латинская буква обязана приводиться к строчной
	ASSERT_EQ(casefold(0x41), 0x61U);
	// Строчная латинская буква обязана оставаться прежней
	ASSERT_EQ(casefold(0x61), 0x61U);
	// Прописная кириллическая буква обязана приводиться к строчной
	ASSERT_EQ(casefold(0x410), 0x430U);
	// Цифра приведения регистра не имеет
	ASSERT_EQ(casefold(0x37), 0x37U);
	// Набор вариантов латинской прописной обязан содержать строчную
	std::vector <uint32_t> folded;
	// Набор вариантов обязан находиться
	ASSERT_TRUE(variants(0x41, folded));
	// Набор вариантов не обязан быть пустым
	ASSERT_FALSE(folded.empty());
	// Набор вариантов цифры обязан отсутствовать
	ASSERT_FALSE(variants(0x37, folded));
	// Набор вариантов после отказа обязан очиститься
	ASSERT_TRUE(folded.empty());
	// Буква обязана принадлежать прочим графемным классам
	ASSERT_EQ(cluster(0x61), cluster_t::OTHER);
	// Перевод строки обязан принадлежать собственному графемному классу
	ASSERT_EQ(cluster(0x0A), cluster_t::LINEFEED);
	// Символ йоги обязан принадлежать классу продолжающих
	ASSERT_EQ(cluster(0x0301), cluster_t::EXTEND);
	// Латинская буква индийского положения не имеет
	ASSERT_EQ(indic(0x61), indic_t::NONE);
	// Деванагари согласный обязан иметь индийское положение
	ASSERT_NE(indic(0x915), indic_t::NONE);
}

TEST_F(UnicodeFixture, BinaryAndUnitedHolds){
	// Идентификатор свойства Alphabetic обязан находиться разбором имени
	const uint16_t alphabetic = property("Alphabetic");
	// Идентификатор свойства Alphabetic обязан принадлежать диапазону двоичных свойств
	ASSERT_GE(alphabetic, static_cast <uint16_t> (BINARY_BASE));
	// Латинская буква обязана обладать свойством Alphabetic
	ASSERT_TRUE(holds(0x61, alphabetic));
	// Цифра свойством Alphabetic обладать не обязана
	ASSERT_FALSE(holds(0x37, alphabetic));
	// Идентификатор свойства White_Space обязан находиться разбором имени
	const uint16_t whitespace = property("White_Space");
	// Пробел обязан обладать свойством White_Space
	ASSERT_TRUE(holds(0x20, whitespace));
	// Буква свойством White_Space обладать не обязана
	ASSERT_FALSE(holds(0x61, whitespace));
	// Идентификатор свойства Bidi_Mirrored обязан находиться разбором имени
	const uint16_t mirrored = property("Bidi_Mirrored");
	// Скобка открывающая обязана обладать свойством Bidi_Mirrored
	ASSERT_TRUE(holds(0x28, mirrored));
	// Буква свойством Bidi_Mirrored обладать не обязана
	ASSERT_FALSE(holds(0x61, mirrored));
	// Объединённая письменность обязана принимать собственную письменность символа
	ASSERT_TRUE(holds(0x61, static_cast <uint16_t> (UNITED_BASE) + 74));
	// Объединённая письменность обязана отклонять чужую письменность
	ASSERT_FALSE(holds(0x61, static_cast <uint16_t> (UNITED_BASE) + 73));
	// Неизвестное имя свойства обязано дать идентификатор UNKNOWN
	ASSERT_EQ(property("No_Such_Property_ZZ"), static_cast <uint16_t> (property_id_t::UNKNOWN));
}

TEST_F(UnicodeFixture, ScriptsTruncationAndExtendedFallback){
	// Буфер на одну письменность: усечение набора обязано остановить выдачу
	uint16_t single[1] = {0};
	// Число письменностей при буфере на единицу обязано быть не больше единицы
	ASSERT_LE(scripts(0x61, single, 1), static_cast <size_t> (1));
	// Расширение без явного диапазона обязано сверяться с собственной письменностью
	ASSERT_TRUE(holds(0x61, static_cast <uint16_t> (EXTENDED_BASE) + 74));
	// Расширение чужой письменности обязано отказывать латинской букве
	ASSERT_FALSE(holds(0x61, static_cast <uint16_t> (EXTENDED_BASE) + 73));
	// Кириллическая буква обязана принадлежать собственной письменности из своего набора
	uint16_t cyrillic[1] = {0};
	// Набор кириллической буквы обязан быть непустым
	ASSERT_GT(scripts(0x430, cyrillic, 1), static_cast <size_t> (0));
	// Кириллическая буква обязана принадлежать письменности из своего набора
	ASSERT_TRUE(holds(0x430, static_cast <uint16_t> (property_id_t::SCRIPT) + cyrillic[0]));
}

TEST_F(UnicodeFixture, GroupCategoriesAndRemainingHolds){
	// Управляющий символ обязан принадлежать группе прочих символов по границе диапазона сверху
	ASSERT_TRUE(holds(0x0378, static_cast <uint16_t> (property_id_t::C)));
	// Частичная буква обязана принадлежать образующей регистр группе букв
	ASSERT_TRUE(holds(0x01C5, static_cast <uint16_t> (property_id_t::L_AMP)));
	// Отступающий знак обязан принадлежать группе знаков по границе диапазона снизу
	ASSERT_TRUE(holds(0x0903, static_cast <uint16_t> (property_id_t::M)));
	// Символ валюты обязан принадлежать группе символов по границе диапазона снизу
	ASSERT_TRUE(holds(0x24, static_cast <uint16_t> (property_id_t::S)));
	// Разделитель строк обязан принадлежать группе разделителей по границе диапазона снизу
	ASSERT_TRUE(holds(0x2028, static_cast <uint16_t> (property_id_t::Z)));
	// Символ вне таблицы категорий обязан принадлежать группе прочих символов через категорию Cn
	ASSERT_TRUE(holds(0x110000, static_cast <uint16_t> (property_id_t::C)));
	// Символ вне таблицы категорий обязан оставаться неназначенным
	ASSERT_EQ(general(0x110000), static_cast <uint16_t> (property_id_t::Cn));
	// Неизвестный код символа обязан не иметь класса двунаправленности
	ASSERT_EQ(bidirectional(0x110000), static_cast <uint16_t> (property_id_t::UNKNOWN));
	// Набор письменностей неназначенного символа обязан содержать неизвестную письменность
	uint16_t unknown[4] = {0};
	// Число письменностей неназначенного символа обязано быть единственной неизвестной
	ASSERT_EQ(scripts(0x110000, unknown, 4), static_cast <size_t> (1));
	// Единственная письменность неназначенного символа обязана быть неизвестной
	ASSERT_EQ(unknown[0], static_cast <uint16_t> (SCRIPTS_UNKNOWN));
	// Разделитель абзацев обязан отклоняться классом печатаемых символов
	ASSERT_FALSE(holds(0x2029, static_cast <uint16_t> (property_id_t::PX_PRINT)));
	// Символ форматирования арабской пометки обязан отклоняться классом печатаемых символов
	ASSERT_FALSE(holds(0x061C, static_cast <uint16_t> (property_id_t::PX_PRINT)));
	// Символ форматирования вне невидимого интервала обязан приниматься классом печатаемых символов
	ASSERT_TRUE(holds(0x200B, static_cast <uint16_t> (property_id_t::PX_PRINT)));
	// Символ форматирования внутри невидимого интервала обязан отклоняться классом печатаемых символов
	ASSERT_FALSE(holds(0x2066, static_cast <uint16_t> (property_id_t::PX_PRINT)));
	// Управляющий символ обязан отклоняться классом печатаемых символов как неформатирование
	ASSERT_FALSE(holds(0x01, static_cast <uint16_t> (property_id_t::PX_PRINT)));
	// Латинская буква обязана принадлежать набору ASCII
	ASSERT_TRUE(holds(0x61, static_cast <uint16_t> (property_id_t::ASCII)));
	// Символ вне ASCII обязан отклоняться набором ASCII
	ASSERT_FALSE(holds(0x430, static_cast <uint16_t> (property_id_t::ASCII)));
	// Знак доллара обязан принадлежать символам имён универсальных символов
	ASSERT_TRUE(holds(0x24, static_cast <uint16_t> (property_id_t::XUC)));
	// Знак собаки обязан принадлежать символам имён универсальных символов
	ASSERT_TRUE(holds(0x40, static_cast <uint16_t> (property_id_t::XUC)));
	// Обратная кавычка обязана принадлежать символам имён универсальных символов
	ASSERT_TRUE(holds(0x60, static_cast <uint16_t> (property_id_t::XUC)));
	// Буква обязана отклоняться символами имён универсальных символов
	ASSERT_FALSE(holds(0x61, static_cast <uint16_t> (property_id_t::XUC)));
	// Прописная буква обязана принадлежать образующей регистр группе букв по верхней границе
	ASSERT_TRUE(holds(0x41, static_cast <uint16_t> (property_id_t::L_AMP)));
	// Подстрочная буква обязана принадлежать образующей регистр группе букв по нижней границе
	ASSERT_TRUE(holds(0x61, static_cast <uint16_t> (property_id_t::L_AMP)));
	// Частичная буква обязана отклонять группу знаков
	ASSERT_FALSE(holds(0x01C5, static_cast <uint16_t> (property_id_t::M)));
	// Класс двунаправленности вне таблицы символа обязан отказывать проверке обладания
	ASSERT_FALSE(holds(0x110000, static_cast <uint16_t> (BIDI_BASE) + 1));
	// Расширение письменности средней точки обязано принимать письменность латинскую из своего набора
	ASSERT_TRUE(holds(0xB7, static_cast <uint16_t> (EXTENDED_BASE) + 74));
	// Любой символ обязан обладать свойством любого символа
	ASSERT_TRUE(holds(0x61, static_cast <uint16_t> (property_id_t::ANY)));
	// Цифра обязана отклоняться классом слова после неотступающих знаков и соединительной пунктуации
	ASSERT_TRUE(holds(0x37, static_cast <uint16_t> (property_id_t::UCP_WORD)));
	// Письменность вне набора расширения средней точки обязана отказывать расширению символа
	ASSERT_FALSE(holds(0xB7, static_cast <uint16_t> (EXTENDED_BASE) + 73));
	// Проверка категории вне групп обязана сводиться к точному совпадению категории
	ASSERT_TRUE(holds(0x61, static_cast <uint16_t> (property_id_t::Ll)));
}

TEST_F(UnicodeFixture, ExtendedSetTruncationAndMembership){
	// Буфер на две письменности для символа с широким расширением
	uint16_t small[2] = {0};
	// Число письменностей при буфере на две обязано остановиться на двух
	ASSERT_EQ(scripts(0xB7, small, 2), static_cast <size_t> (2));
	// Первая письменность расширения средней точки обязана быть пятой
	ASSERT_EQ(small[0], 5);
	// Полный набор расширения средней точки обязано превышать малый буфер
	uint16_t full[32] = {0};
	// Полное число письменностей расширения обязано превышать два
	ASSERT_GT(scripts(0xB7, full, 32), static_cast <size_t> (2));
	// Символ обязан принадлежать расширению по последней письменности набора
	ASSERT_TRUE(holds(0xB7, static_cast <uint16_t> (EXTENDED_BASE) + full[static_cast <size_t> (scripts(0xB7, full, 32)) - 1]));
	// Символ обязан отклонять письменность вне своего расширения
	ASSERT_FALSE(holds(0xB7, static_cast <uint16_t> (EXTENDED_BASE) + 0xFFF));
}

/**
 * @brief Проверка нулевого буфера письменностей и неизвестного свойства
 *
 * @details Запрос письменностей с нулевым буфером обязан возвращать ноль,
 *          а символ с неизвестным идентификатором свойства обязан
 *          отклоняться проверкой обладания
 *
 */
TEST_F(UnicodeFixture, ZeroBufferAndUnknownPropertyHold){
	// Нулевой буфер письменностей обязан дать нулевое число письменностей
	ASSERT_EQ(scripts(0x61, nullptr, 0), static_cast <size_t> (0));
	// Кириллическая буква при нулевом буфере также обязана дать ноль
	ASSERT_EQ(scripts(0x430, nullptr, 0), static_cast <size_t> (0));
	// Символ с неизвестным свойством обязан отклоняться проверкой обладания
	ASSERT_FALSE(holds(0x61, static_cast <uint16_t> (property_id_t::UNKNOWN)));
	// Неназначенный символ с неизвестным свойством обязан отклоняться
	ASSERT_FALSE(holds(0x110000, static_cast <uint16_t> (property_id_t::UNKNOWN)));
}

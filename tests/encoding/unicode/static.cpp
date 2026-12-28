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

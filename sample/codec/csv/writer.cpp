/**
 * @file writer.cpp
 * @date 2026-08-23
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
 * @brief Пример записи текста CSV — построение записей по полям и целиком, правила
 *        обрамления полей кавычками, знак-разделитель, перевод строки и запись чисел
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные модули
 */
#include <iostream>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fmk.hpp"
#include "../../../include/codec/csv/writer.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Функция построения текста таблицы заданными настройками
 *
 * @param title    название разбираемого случая
 * @param settings настройки записи текста таблицы
 *
 */
static void build(const string & title, const codec::csv::writer_t::settings_t & settings) noexcept {
	// Объект записи текста таблицы
	codec::csv::writer_t writer(settings);
	// Выполняем запись записи заголовка целиком
	writer.record(vector <string> {"name", "price", "description"});
	// Выполняем запись поля записи
	writer.field("nail");
	// Выполняем запись целого числа полем записи
	writer.number(static_cast <int64_t> (10));
	// Выполняем запись поля записи
	writer.field("regular");
	// Выполняем завершение записи
	writer.record();
	/**
	 * Выполняем запись записи, поле которой несёт знак-разделитель
	 *
	 * @note Обрамление кавычками ставится по правилу настроек: правило `MINIMAL` берёт
	 *       в кавычки лишь поля, несущие разделитель, кавычку либо перевод строки
	 *
	 */
	writer.record(vector <string> {"hammer", "250", "with a wooden handle"});
	// Выполняем запись записи, поле которой несёт перевод строки
	writer.record(vector <string> {"screwdriver", "120", "first line\nsecond line"});
	// Выводим название разобранного случая
	cout << "== " << title << " ==" << endl;
	// Выводим записанный текст таблицы
	cout << writer.take();
	// Выводим отделитель разобранных случаев
	cout << endl;
}

/**
 * @brief Функция запуска приложения
 *
 * @param argc длина массива параметров
 * @param argv массив параметров
 * @return     код выхода из приложения
 *
 */
int32_t main(int32_t argc, char * argv[]) noexcept {
	/**
	 * Выполняем заведение модуля ядра первым делом
	 *
	 * @note Заведение захватывает выдачу памяти процесса и обязано идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 *
	 */
	fmk::initialize();
	// Блокируем неиспользуемую переменную
	(void) argc;
	// Блокируем неиспользуемую переменную
	(void) argv;
	// Настройки записи текста таблицы
	codec::csv::writer_t::settings_t settings;
	/**
	 * Задаём перевод строки, принятый в системах семейства UNIX
	 *
	 * @note Умолчанием взят возврат каретки с переводом строки, как велит RFC 4180
	 *
	 */
	settings.newline = codec::csv::newline_t::LF;
	// Выполняем построение текста таблицы правилом обрамления по надобности
	::build("quotes as needed", settings);
	// Задаём обрамление кавычками всех полей без разбора
	settings.quoting = codec::csv::quoting_t::ALL;
	// Выполняем построение текста таблицы обрамлением всех полей
	::build("quotes on all fields", settings);
	// Задаём обрамление кавычками всех полей, кроме записанных числом
	settings.quoting = codec::csv::quoting_t::NONNUMERIC;
	// Задаём знаком-разделителем точку с запятой
	settings.separator = ';';
	// Выполняем построение текста таблицы обрамлением полей нечисловых
	::build("quotes on non-numeric fields, separator is semicolon", settings);
	// Выводим код успешного выхода из приложения
	return EXIT_SUCCESS;
}

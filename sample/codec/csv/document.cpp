/**
 * @file document.cpp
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
 * @brief Пример работы с деревом таблицы CSV — разбор текста целиком, обращение к полям
 *        по номеру и по имени из записи заголовка, извлечение чисел, потоковый разбор
 *        отбором записей и обратная запись таблицы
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
#include "../../../include/codec/csv/document.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Разбираемый текст таблицы
 *
 */
static const char * TEXT =
	"name,price,description\n"
	"nail,10,regular\n"
	"hammer,250,\"with a wooden handle\"\n"
	"screwdriver,120,Phillips\n";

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
	// Настройки дерева таблицы
	codec::csv::document_t::settings_t settings;
	// Признаём первую строку записью заголовка
	settings.reader.header = codec::csv::header_t::PRESENT;
	// Создаём объект дерева таблицы
	codec::csv::document_t document(settings);
	/**
	 * Если разбор текста таблицы не удался
	 */
	if(!document.parse(TEXT)){
		// Выводим сведения об обнаруженной ошибке разбора
		cout << "error: " << codec::csv::message(document.error()) << endl;
		// Выводим код выхода из приложения с ошибкой
		return EXIT_FAILURE;
	}
	// Выводим размеры разобранной таблицы
	cout << "records: " << document.rows() << ", fields: " << document.cols() << endl;
	/**
	 * Выполняем перебор всех записей таблицы
	 */
	for(size_t row = 0; row < document.rows(); row++){
		// Выводим содержимое поля по номеру его
		cout << "  " << document.get(row, static_cast <size_t> (0));
		/**
		 * Выводим содержимое поля по имени его
		 *
		 * @note Обращение по имени возможно лишь при записи заголовка: имена берутся
		 *       из неё, а без заголовка полям остаются одни номера
		 *
		 */
		cout << " — " << document.get(row, "description");
		// Целое число значения поля
		int64_t price = 0;
		/**
		 * Если извлечение числа из поля удалось
		 */
		if(document.value(price, row, static_cast <size_t> (1)))
			// Выводим извлечённое число
			cout << " (" << price << ")";
		// Выводим перевод строки
		cout << endl;
	}
	// Выполняем заведение записи в конце таблицы
	document.append(vector <string> {"saw", "480", "hacksaw"});
	// Выводим обозначение перезаписи таблицы
	cout << endl << "== overwrite ==" << endl;
	// Выводим перезапись таблицы
	cout << document.dump();
	// Объект дерева таблицы для потокового разбора
	codec::csv::document_t stream(settings);
	// Выводим обозначение потокового разбора отбором записей
	cout << endl << "== stream filtering of records ==" << endl;
	/**
	 * Выполняем потоковый разбор текста таблицы отбором записей
	 *
	 * @note Разбор этот дерева не собирает: записи выдаются по одной, и текст любого
	 *       размера обходится памятью одной записи
	 *
	 */
	stream.parse(TEXT, [](const vector <string_view> & fields) noexcept -> bool {
		/**
		 * Если запись несёт менее двух полей
		 */
		if(fields.size() < 2)
			// Продолжаем разбор текста таблицы
			return true;
		/**
		 * Если поле цены записи превышает сотню
		 *
		 * @note Сличение ведётся по длине записи числа: образцу довольно и этого, а
		 *       извлечение числа показано выше
		 *
		 */
		if(fields.at(1).size() > 2)
			// Выводим отобранную запись таблицы
			cout << "  " << fields.at(0) << " = " << fields.at(1) << endl;
		// Продолжаем разбор текста таблицы
		return true;
	});
	// Выводим код успешного выхода из приложения
	return EXIT_SUCCESS;
}

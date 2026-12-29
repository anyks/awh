/**
 * @file reader.cpp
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
 * @brief Пример потокового чтения текста CSV — подача текста кусками произвольного
 *        размера, опознание знака-разделителя, поля заголовка, поля записей,
 *        закавыченные поля с переводами строк внутри и строки примечаний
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
#include "../../../include/codec/csv/reader.hpp"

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
 * @note Знак-разделитель нарочно взят точкой с запятой: он не задаётся настройкою, а
 *       опознаётся самим чтением по первым строкам текста
 *
 */
static const char * TEXT =
	"# goods list\n"
	"name;price;description\n"
	"nail;10;regular\n"
	"hammer;250;\"with a wooden,\nhandle\"\n"
	"screwdriver;120;\"quote \"\" inside\"\n";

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
	// Настройки разбора текста таблицы
	codec::csv::reader_t::settings_t settings;
	// Признаём первую строку записью заголовка
	settings.header = codec::csv::header_t::PRESENT;
	// Задаём знак начала строки примечания
	settings.comment = '#';
	// Просим выдачи строк примечаний отдельными событиями
	settings.emitComments = true;
	/**
	 * Просим опознания знака-разделителя по содержимому
	 *
	 * @note Умолчанием взята запятая, названная описанием. Ноль велит опознавать
	 *       разделитель самому чтению: выдача откладывается, покуда он не опознан
	 *
	 */
	settings.separator = 0;
	// Создаём объект потокового чтения текста таблицы
	codec::csv::reader_t reader(settings);
	// Разбираемый текст таблицы
	const string text = TEXT;
	/**
	 * Выполняем подачу текста таблицы кусками
	 *
	 * @note Размер куска взят нарочно малым и на границы полей не смотрит: разбор от
	 *       нарезки не зависит, и события выдаются те же, что при подаче целиком
	 *
	 */
	for(size_t offset = 0; offset < text.size();){
		// Размер подаваемого куска текста таблицы
		const size_t size = ((text.size() - offset) < 5 ? (text.size() - offset) : 5);
		// Признак того, что подаётся последний кусок текста таблицы
		const bool last = ((offset + size) >= text.size());
		/**
		 * Если подача очередного куска текста таблицы не удалась
		 */
		if(!reader.feed(text.data() + offset, size, last))
			// Выходим из цикла подачи текста таблицы
			break;
		// Выполняем смещение начала очередного куска подачи
		offset += size;
		/**
		 * Выполняем чтение всех выданных разбором событий
		 */
		while(reader.next()){
			/**
			 * Определяем разновидность выданного события
			 */
			switch(static_cast <uint8_t> (reader.event())){
				// Если выдано поле записи заголовка
				case static_cast <uint8_t> (codec::csv::event_t::HEADER):
					// Выводим содержимое поля заголовка
					cout << "title «" << reader.field().value << "»" << endl;
				break;
				// Если выдано поле записи
				case static_cast <uint8_t> (codec::csv::event_t::FIELD): {
					// Выводим содержимое поля записи
					cout << "  field «" << reader.field().value << "»";
					/**
					 * Если поле записано в кавычках
					 */
					if(reader.field().quoted)
						// Выводим признак поля, записанного в кавычках
						cout << " (quoted)";
					/**
					 * Если имя поля взято из записи заголовка
					 */
					if(!reader.field().name.empty())
						// Выводим имя поля из записи заголовка
						cout << " name=" << reader.field().name;
					// Выводим перевод строки
					cout << endl;
				} break;
				// Если запись окончена
				case static_cast <uint8_t> (codec::csv::event_t::RECORD):
					// Выводим обозначение конца записи
					cout << "record finished" << endl;
				break;
				// Если выдана строка примечания
				case static_cast <uint8_t> (codec::csv::event_t::COMMENT):
					// Выводим содержимое строки примечания
					cout << "note «" << reader.field().value << "»" << endl;
				break;
			}
		}
	}
	/**
	 * Если разбор текста таблицы завершился отказом
	 */
	if(reader.error() != codec::csv::error_t::NONE)
		// Выводим сведения об обнаруженной ошибке разбора
		cout << "error: " << codec::csv::message(reader.error()) << endl;
	// Выводим опознанный знак-разделитель полей
	else cout << endl << "separator character: «" << reader.separator() << "»" << endl;
	// Выводим код успешного выхода из приложения
	return EXIT_SUCCESS;
}

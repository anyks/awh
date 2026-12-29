/**
 * @file writer.cpp
 * @date 2026-08-10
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
 * @brief Пример записи текста настроек INI — сборка файла настроек разными наречиями,
 *        ограждение значений кавычками и отклонение неправильного построения записи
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
#include "../../../include/codec/ini/writer.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Функция сборки текста настроек заданным наречием записи
 *
 * @param title    название наречия записи
 * @param settings настройки записи текста настроек
 *
 */
static void build(const string & title, const codec::ini::writer_t::settings_t & settings) noexcept {
	// Создаём объект записи текста настроек
	codec::ini::writer_t writer(settings);
	// Выполняем запись примечания
	writer.comment("built by the application");
	// Выполняем запись объявления раздела
	writer.section("server");
	// Выполняем запись свойства с обозначением узла
	writer.property("host", "127.0.0.1");
	// Выполняем запись свойства с номером порта
	writer.number("port", 8080);
	// Выполняем запись свойства с признаком защищённого соединения
	writer.number("secure", true);
	// Выполняем запись объявления раздела
	writer.section("paths");
	/**
	 * Выполняем запись свойства со значением, требующим ограждения
	 *
	 * @note Значение несёт пробельную обвязку, и без кавычек разбор прочитал бы
	 *       его иначе: обвязка при чтении отбрасывается
	 *
	 */
	writer.property("prefix", " /opt/awh ");
	// Выводим название наречия записи
	cout << "== " << title << " ==" << endl;
	/**
	 * Если сборка текста настроек завершилась ошибкой
	 */
	if(writer.error() != codec::ini::error_t::NONE)
		// Выводим сведения об обнаруженной ошибке записи
		cout << "error: " << codec::ini::message(writer.error()) << endl;
	// Выводим собранный текст настроек
	else cout << writer.text();
	// Выводим знак конца строки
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
	// Выполняем сборку текста настроек наречием по умолчанию
	::build("default dialect", codec::ini::writer_t::settings_t());
	// Выполняем сборку текста настроек наречием настроек Git
	::build("Git settings dialect", codec::ini::writer_t::settings_t::git());
	/**
	 * Выполняем сборку текста настроек наречием MS Windows
	 *
	 * @note Наречие это кавычек при чтении не снимает, и ограждать ими значение
	 *       нельзя: запись отвечает отказом вместо того, чтобы выдать текст,
	 *       читаемый обратно неверно
	 *
	 */
	::build("MS Windows dialect", codec::ini::writer_t::settings_t::windows());
	// Создаём объект записи текста настроек
	codec::ini::writer_t writer;
	/**
	 * Если запись свойства с недопустимым именем отвергнута
	 */
	if(!writer.property("name = with equals sign", "value"))
		// Выводим сведения об обнаруженной ошибке записи
		cout << "property name rejected: " << codec::ini::message(writer.error()) << endl;
	// Выполняем сброс записи в исходное состояние
	writer.reset();
	/**
	 * Если запись значения со знаком конца строки отвергнута
	 */
	if(!writer.property("key", "first line\nsecond line"))
		// Выводим сведения об обнаруженной ошибке записи
		cout << "value rejected: " << codec::ini::message(writer.error()) << endl;
	// Выводим код успешного выхода из приложения
	return EXIT_SUCCESS;
}

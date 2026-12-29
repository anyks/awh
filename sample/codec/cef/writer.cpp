/**
 * @file writer.cpp
 * @date 2026-09-05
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
 * @brief Пример сборки записи CEF из дерева события — построение дерева заголовка и
 *        расширения своими руками, постановка отмены знаков порознь по областям и
 *        отказ сборки на дереве, записи CEF не поддающемся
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
#include "../../../include/codec/cef/writer.hpp"

/**
 * @brief Пространство имён образца
 *
 */
namespace {
	/**
	 * @brief Функция постановки поля дерева с поверкою итога
	 *
	 * @details Ход `insert` объявлен `[[nodiscard]]`, и брошенный его итог есть
	 * предупреждение сборки: постановка поля БЫВАЕТ отказной - имя уже занято, вместилище
	 * отображением не является, - и образец, итога не смотрящий, учил бы дурному
	 *
	 * @note Заведено 12.09.2026: образец давал 14 предупреждений `-Wunused-result`
	 *
	 * @param value вместилище, поле принимающее
	 * @param name  имя ставимого поля
	 * @param item  значение ставимого поля
	 * @return      признак успешности постановки поля
	 *
	 */
	bool place(awh::codec::abc::value_t & value, const ::std::string & name, const awh::codec::abc::value_t & item) noexcept {
		// Выводим признак успешности постановки поля дерева
		return value.insert(awh::codec::abc::value_t(name), item);
	}
}

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем стандартное пространство имён
 */
using namespace std;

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
	// Создаём объект записи событий
	codec::cef::writer_t writer;
	// Дерево собираемого события
	codec::abc::value_t root;
	/**
	 * Признак успешности построения дерева события
	 *
	 * @details Итоги постановки полей накапливаются, а не смотрятся порознь: отказ любой
	 * из них делает дерево неполным, и собирать запись из него нечего. Накопление ведётся
	 * так, чтобы ВСЕ постановки прошли - `&& built` стоит ВТОРЫМ доводом, - иначе первый
	 * же отказ отсекал бы остальные и образец учил бы сокращённому вычислению вместо
	 * поверки итога
	 *
	 */
	bool built = true;
	/**
	 * Выполняем построение заголовка записи
	 *
	 * @note Заголовок полей несёт ровно семь, и порядок их описанием закреплён:
	 *       version, vendor, product, release, signature, name, severity. Недостача
	 *       любого из них есть отказ сборки, ибо запись без него нечитаема
	 *
	 */
	codec::abc::value_t header;
	// Устанавливаем редакцию описания записи
	built = (::place(header, "version", codec::abc::value_t(static_cast <int64_t> (0))) && built);
	// Устанавливаем поставщика изделия
	built = (::place(header, "vendor", codec::abc::value_t(string("ANYKS"))) && built);
	// Устанавливаем изделие, событие породившее
	built = (::place(header, "product", codec::abc::value_t(string("AWH"))) && built);
	// Устанавливаем редакцию изделия
	built = (::place(header, "release", codec::abc::value_t(string("5.0.0"))) && built);
	/**
	 * Устанавливаем опознаватель события
	 *
	 * @note Черта внутри поля заголовка отменяется писателем сама: в заголовке она
	 *       поля и разделяет, оттого писать её надлежит отменённой
	 *
	 */
	built = (::place(header, "signature", codec::abc::value_t(string("net|drop"))) && built);
	// Устанавливаем человеческое название события
	built = (::place(header, "name", codec::abc::value_t(string("Connection dropped"))) && built);
	// Устанавливаем важность события
	built = (::place(header, "severity", codec::abc::value_t(static_cast <int64_t> (7))) && built);
	/**
	 * Выполняем построение расширения записи
	 *
	 * @note Знак равенства внутри значения отменяется писателем сам: в расширении он
	 *       имя от значения и разделяет. Черта же отмены в расширении не требует
	 *
	 */
	codec::abc::value_t extension;
	// Устанавливаем адрес источника события
	built = (::place(extension, "src", codec::abc::value_t(string("192.168.59.39"))) && built);
	// Устанавливаем порт источника события
	built = (::place(extension, "spt", codec::abc::value_t(static_cast <int64_t> (8082))) && built);
	// Устанавливаем сообщение события со знаком равенства внутри
	built = (::place(extension, "msg", codec::abc::value_t(string("reason=timeout"))) && built);
	// Устанавливаем заголовок записи деревом события
	built = (::place(root, "header", header) && built);
	// Устанавливаем расширение записи деревом события
	built = (::place(root, "extension", extension) && built);
	/**
	 * Если построение дерева события отказом завершилось
	 */
	if(!built){
		// Выводим сведения об отказе построения дерева события
		cout << "error: failed to build event tree" << endl;
		// Выводим код выхода из приложения с ошибкой
		return EXIT_FAILURE;
	}
	// Собираемая запись события
	string record;
	/**
	 * Если сборка записи отказом завершилась
	 */
	if(!writer.write(root, record)){
		// Выводим сведения об обнаруженной ошибке сборки
		cout << "error: " << codec::cef::message(writer.error()) << endl;
		// Выводим код выхода из приложения с ошибкой
		return EXIT_FAILURE;
	}
	// Выводим собранную запись события
	cout << record << endl;
	/**
	 * Выполняем заведение пары расширения с пробелом внутри имени
	 *
	 * @note Имя такое записи CEF не поддаётся: пробел пары и разделяет, и запись с ним
	 *       прочлась бы иначе, нежели писалась. Писатель отвечает отказом, а не пишет
	 *       заведомо испорченное
	 *
	 */
	built = (::place(extension, "bad key", codec::abc::value_t(string("value"))) && built);
	// Устанавливаем расширение записи деревом события
	built = (::place(root, "extension", extension) && built);
	/**
	 * Если постановка пары расширения отказом завершилась
	 */
	if(!built){
		// Выводим сведения об отказе построения дерева события
		cout << "error: failed to build event tree" << endl;
		// Выводим код выхода из приложения с ошибкой
		return EXIT_FAILURE;
	}
	// Выводим обозначение сборки дерева, записи не поддающегося
	cout << endl << "== tree that failed to parse ==" << endl;
	/**
	 * Если сборка записи отказом завершилась
	 */
	if(!writer.write(root, record))
		// Выводим сведения об обнаруженной ошибке сборки
		cout << "failure: " << codec::cef::message(writer.error()) << endl;
	// Выводим собранную запись события
	else cout << record << endl;
	// Выводим код успешного выхода из приложения
	return EXIT_SUCCESS;
}

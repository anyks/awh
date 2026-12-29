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
 * @brief Пример работы с деревом документа ABC — разбор записи в дерево, обращение к
 *        полям по имени и по номеру, перенос дерева во владеющее значение, потоковая
 *        сборка значения и обратная сборка записи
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
#include "../../../include/codec/abc/abc.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Подписываемся на пространство имён контейнеров данных
 */
using namespace awh::codec;

/**
 * @brief Метод сборки разбираемой записи
 *
 * @param writer объект сборки бинарной записи
 * @return       признак успешной сборки записи
 *
 */
static bool assemble(abc::writer_t & writer) noexcept {
	// Выполняем открытие отображения записи
	if(!writer.mapBegin(static_cast <uint64_t> (3)))
		// Выходим из метода: сборка отказала
		return false;
	// Укладываем имя поля службы
	if(!writer.text("service"))
		// Выходим из метода: сборка отказала
		return false;
	// Укладываем название службы
	if(!writer.text("orders"))
		// Выходим из метода: сборка отказала
		return false;
	// Укладываем имя поля версии
	if(!writer.text("version"))
		// Выходим из метода: сборка отказала
		return false;
	// Укладываем версию службы
	if(!writer.number(static_cast <uint64_t> (3)))
		// Выходим из метода: сборка отказала
		return false;
	// Укладываем имя поля узлов
	if(!writer.text("nodes"))
		// Выходим из метода: сборка отказала
		return false;
	// Выполняем открытие массива узлов
	if(!writer.arrayBegin(static_cast <uint64_t> (2)))
		// Выходим из метода: сборка отказала
		return false;
	// Укладываем название первого узла
	if(!writer.text("north"))
		// Выходим из метода: сборка отказала
		return false;
	// Укладываем название второго узла
	if(!writer.text("south"))
		// Выходим из метода: сборка отказала
		return false;
	// Выполняем закрытие массива узлов
	if(!writer.arrayEnd())
		// Выходим из метода: сборка отказала
		return false;
	// Выполняем закрытие отображения записи
	return writer.mapEnd();
}

/**
 * @brief Функция запуска приложения
 *
 * @param argc длина массива параметров
 * @param argv массив параметров
 * @return     код выхода из приложения
 *
 */
int main(int argc, char * argv[]) noexcept {
	/**
	 * Выполняем заведение модуля ядра первым делом
	 *
	 * @note Заведение захватывает выдачу памяти процесса и обязано идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 *
	 */
	awh::fmk::initialize();
	// Не используем параметры приложения
	(void) argc;
	// Не используем сам массив параметров приложения
	(void) argv;
	// Объект сборки разбираемой записи
	abc::writer_t writer;
	// Выполняем сборку разбираемой записи
	if(!::assemble(writer)){
		// Выводим сообщение об отказе сборки
		cout << "Failed to build record: " << abc::message(writer.error()) << endl;
		// Выходим из приложения
		return EXIT_FAILURE;
	}
	// Объект дерева документа
	abc::document_t document;
	// Выполняем разбор записи в дерево документа
	if(!document.parse(writer.record().data(), writer.record().size())){
		// Выводим сообщение об отказе разбора
		cout << "Failed to parse record: " << abc::message(document.error()) << endl;
		// Выходим из приложения
		return EXIT_FAILURE;
	}
	/**
	 * Получаем корень дерева документа
	 *
	 * @note Значение дерева содержимого не держит: оно указывает в буфер разбора, и
	 *       жить дольше дерева не вправе. Тем оно и дёшево - обращение к полю не
	 *       копирует ни октета
	 *
	 */
	const abc::document_t::value_t root = document.root();
	// Выводим заголовок обхода дерева документа
	cout << "Document tree:" << endl;
	// Выводим количество полей корня дерева
	cout << "  fields: " << root.size() << endl;
	// Выводим название службы, взятое по имени поля
	cout << "  service: " << string(root.get("service").data()) << endl;
	// Извлекаемая версия службы
	uint64_t version = 0;
	// Выполняем извлечение версии службы
	if(root.get("version").value(version))
		// Выводим версию службы
		cout << "  version: " << version << endl;
	// Получаем массив узлов службы
	const abc::document_t::value_t nodes = root.get("nodes");
	// Выводим количество узлов службы
	cout << "  nodes: " << nodes.size() << endl;
	/**
	 * Перебираем узлы службы по номеру
	 */
	for(size_t i = 0; i < nodes.size(); i++)
		// Выводим название очередного узла
		cout << "    node " << i << ": " << string(nodes.at(i).data()) << endl;
	/**
	 * Выполняем перенос дерева во владеющее значение
	 *
	 * @note Владеющее значение содержимое копирует к себе и живёт своею жизнью: оно
	 *       переживает и дерево, и буфер разбора. Платою за это идут выделения памяти,
	 *       оттого перенос делается лишь тогда, когда значение нужно сохранить
	 *
	 */
	const abc::value_t owned(root);
	// Выводим заголовок владеющего значения
	cout << endl << "Owning value:" << endl;
	// Выводим количество полей владеющего значения
	cout << "  fields: " << owned.size() << endl;
	// Выводим название службы владеющего значения
	cout << "  service: " << owned["service"].text() << endl;
	/**
	 * Выполняем обратную сборку записи из владеющего значения
	 *
	 * @note Собранная запись совпадает с исходной октет в октет: порядок полей
	 *       отображения кодек хранит, а ширина хранения числа выбирается по величине
	 *
	 */
	const vector <uint8_t> rebuilt = owned.dump();
	// Выводим итог сличения собранной записи с исходной
	cout << "  reassembly matched the original record: "
	     << ((rebuilt == writer.record()) ? "yes" : "no") << endl;
	// Объект потоковой сборки владеющего значения
	abc::builder_t builder;
	// Выводим заголовок потоковой сборки значения
	cout << endl << "Streaming value assembly:" << endl;
	/**
	 * Выполняем потоковую сборку владеющего значения
	 *
	 * @note Сборка эта заводит значение сразу владеющим, минуя и запись, и дерево:
	 *       она нужна там, где значение строится в коде, а не приходит извне
	 *
	 */
	if(builder.map() &&
	   builder.key("name") && builder.value(string("Yuri")) &&
	   builder.key("years") && builder.value(static_cast <uint64_t> (42)) &&
	   builder.key("marks") && builder.array() &&
	   builder.value(string("one")) && builder.value(string("two")) &&
	   builder.close() && builder.close()){
		// Выполняем изъятие собранного значения
		const abc::value_t assembled = builder.finish();
		// Выводим количество полей собранного значения
		cout << "  fields: " << assembled.size() << endl;
		// Выводим содержимое строкового поля
		cout << "  name: " << assembled["name"].text() << endl;
		// Выводим количество значений вложенного перечня
		cout << "  marks: " << assembled["marks"].size() << endl;
		// Выводим размер записи, собранной из значения
		cout << "  record: " << assembled.dump().size() << " octets" << endl;
	// Если потоковая сборка значения отказала
	} else cout << "  value assembly failed" << endl;
	// Выходим из приложения
	return EXIT_SUCCESS;
}

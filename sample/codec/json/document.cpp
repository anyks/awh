/**
 * @file document.cpp
 * @date 2026-08-15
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
 * @brief Пример работы с деревом документа JSON — обращение по имени поля и по номеру
 *        значения, обход вместилищ, извлечение значений всякого вида, обращение указателем
 *        JSON Pointer и обратная запись дерева в человекочитаемом виде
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
#include "../../../include/codec/json/json.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Подписываемся на пространство имён контейнеров данных
 */
using namespace awh::codec;

/**
 * @brief Метод обхода дерева документа
 *
 * @details Дерево обходится ссылками на значения: ссылка знает своё место в дереве и
 *          переходит к соседу за одно действие, ибо дети лежат сразу за родителем
 *
 * @param value обходимое значение документа
 * @param depth глубина вложенности обходимого значения
 *
 */
static void walk(const json::document_t::value_t & value, const size_t depth = 0) noexcept {
	// Выполняем отступ по глубине вложенности
	const string indent(depth * 2, ' ');
	/**
	 * Если значение является полем объекта
	 */
	if(!value.name().empty())
		// Выводим имя поля объекта
		cout << indent << "field «" << value.name() << "»: ";
	// Выводим отступ значения, имени не имеющего
	else cout << indent;
	/**
	 * Определяем вид обходимого значения
	 */
	switch(static_cast <uint8_t> (value.kind())){
		// Если значение является пустым
		case static_cast <uint8_t> (json::kind_t::NIL):
			// Выводим пустое значение
			cout << "empty" << endl;
		break;
		/**
		 * Если значение является логическим
		 */
		case static_cast <uint8_t> (json::kind_t::BOOL): {
			// Извлекаемое логическое значение
			bool state = false;
			// Выполняем извлечение логического значения
			value.value(state);
			// Выводим логическое значение
			cout << (state ? "true" : "false") << endl;
		} break;
		/**
		 * Если значение является числом
		 *
		 * @note Вид числа известен разбору точно, и спрашивать его надлежит вопросом
		 *       `is()`, а не пробою извлечения: извлечение отказом не отвечает, ибо вид
		 *       хранения ему не указ, - `12.5` извлекается целым видом как `12`
		 *
		 * @note Целое извлекается целым и не теряет точности за пределом 2^53, где живут
		 *       опознаватели записей, - вид `UINT64` разбор определяет сам
		 *
		 */
		case static_cast <uint8_t> (json::kind_t::NUMBER): {
			/**
			 * Если число является целым любой ширины и любой знаковости
			 */
			if(value.is(json::type_t::INT)){
				// Извлекаемое целое число
				int64_t number = 0;
				// Выполняем извлечение целого числа
				value.value(number);
				// Выводим целое число вместе с точным видом его
				cout << "integer " << number << " (kind " << json::name(value.type()) << ")" << endl;
			/**
			 * Если число является дробным любой точности
			 */
			} else if(value.is(json::type_t::REAL)) {
				// Извлекаемое число с плавающей запятой
				double real = 0.;
				// Выполняем извлечение числа с плавающей запятой
				value.value(real);
				// Выводим число с плавающей запятой вместе с точным видом его
				cout << "float " << real << " (kind " << json::name(value.type()) << ")" << endl;
			/**
			 * Если число не вместилось ни в один родной вид
			 */
			} else cout << "number outside native kinds (value «" << value.raw() << "»)" << endl;
		} break;
		/**
		 * Если значение является строкой
		 *
		 * @note Содержимое строки отдаётся отрезком без копии: экранирование с него уже
		 *       снято разбором, и знаки лежат готовыми в хранилище документа
		 *
		 */
		case static_cast <uint8_t> (json::kind_t::STRING):
			// Выводим содержимое строки
			cout << "line «" << value.text() << "»" << endl;
		break;
		/**
		 * Если значение является вместилищем
		 */
		case static_cast <uint8_t> (json::kind_t::ARRAY):
		case static_cast <uint8_t> (json::kind_t::OBJECT): {
			// Выводим вид вместилища вместе с количеством детей
			cout << ((value.kind() == json::kind_t::ARRAY) ? "array" : "object")
			     << " of " << value.size() << " values" << endl;
			/**
			 * Выполняем перебор всех значений вместилища
			 */
			for(json::document_t::value_t item = value.begin(); item.valid(); item = item.next())
				// Выполняем обход очередного значения вместилища
				::walk(item, (depth + 1));
		} break;
	}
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
	// Разбираемый текст документа
	const string text = R"({
		"service": "orders",
		"version": 3,
		"enabled": true,
		"limit": 12.5,
		"id": 9007199254740993,
		"nodes": [
			{"name": "first",  "port": 8080, "weight": 1.5},
			{"name": "second",  "port": 8081, "weight": 2.0},
			{"name": "third",  "port": 8082, "weight": null}
		]
	})";
	// Объект дерева документа
	json::document_t document;
	/**
	 * Если разбор текста документа завершился отказом
	 *
	 * @note Отказ несёт не только причину, но и место её в исходном тексте: строку,
	 *       положение в строке и смещение от начала
	 *
	 */
	if(!document.parse(text)){
		// Выводим причину отказа разбора вместе с местом её
		cerr << "Parse rejected: " << json::message(document.error())
		     << " (line " << document.errorLocation().line
		     << ", character " << document.errorLocation().column << ")" << endl;
		// Выходим из приложения с кодом ошибки
		return EXIT_FAILURE;
	}
	// Извлекаемое имя службы
	string name;
	// Извлекаемая версия службы
	int64_t version = 0;
	// Выполняем извлечение имени службы
	document["service"].value(name);
	// Выполняем извлечение версии службы
	document["version"].value(version);
	// Выводим извлечённые значения
	cout << "Service «" << name << "» version " << version << endl;
	/**
	 * Выполняем обращение к значению по номеру
	 *
	 * @note Обращение по номеру идёт за одно действие: дети лежат сплошным перечнем
	 *       сразу за родителем, и указаний на них узел не хранит вовсе
	 *
	 */
	cout << "Second node: " << document["nodes"][static_cast <size_t> (1)]["name"].text() << endl;
	/**
	 * Выполняем обращение указателем JSON Pointer
	 *
	 * @note Указатель отвечает договору RFC 6901 вместе с отменой знаков «~» и «/»
	 *
	 */
	cout << "Third node port: " << document.at("/nodes/2/port").raw() << endl;
	/**
	 * Выводим точный вид опознавателя записи
	 *
	 * @note Вид определяется разбором и хранится узлом: повторного разбора записи при
	 *       извлечении не бывает вовсе, а потребитель вправе выбрать по нему хранилище
	 *
	 */
	cout << "Identifier kind: " << json::name(document["id"].type()) << endl;
	/**
	 * Если поле в документе отсутствует
	 *
	 * @note Обращение к отсутствующему полю отказом не является: оно отдаёт
	 *       недействительную ссылку, и проверять её надлежит вызовом `valid()`
	 *
	 */
	if(!document["missing"].valid())
		// Выводим сообщение об отсутствии поля
		cout << "The field \"missing\" is not in the document" << endl;
	// Выводим заголовок обхода дерева документа
	cout << endl << "Full tree traversal:" << endl;
	// Выполняем обход дерева документа
	::walk(document.root());
	// Выводим заголовок записи дерева документа
	cout << endl << "Tree in human-readable form:" << endl;
	/**
	 * Выводим запись дерева документа
	 *
	 * @note Вид записи выбирается настройкой: сжатая запись идёт без единого лишнего
	 *       знака, а человекочитаемая - с отступами и переводами строк
	 *
	 */
	// Настройки записи текста документа
	json::document_t::settings_t writing;
	// Устанавливаем человекочитаемый вид записи дерева
	writing.writer.format = json::format_t::PRETTY;
	// Выполняем установку настроек записи документа
	document.settings(writing);
	// Выводим запись дерева документа
	cout << document.dump() << endl;
	// Выходим из приложения
	return EXIT_SUCCESS;
}

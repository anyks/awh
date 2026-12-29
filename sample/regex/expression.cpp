/**
 * @file expression.cpp
 * @date 2026-08-09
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
 * @brief Пример работы с регулярными выражениями — сборка выражений, проверка
 *        соответствия, извлечение границ и захваченных групп, обращение к группам
 *        по названию, режимы компиляции, разбор ошибок, хранилище собранных
 *        выражений и порождение машинного кода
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
#include "../../include/sys/fs.hpp"
#include "../../include/sys/fmk.hpp"
#include "../../include/regex/regex.hpp"
#include "../../include/regex/storage.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * @brief Пример проверки соответствия текста выражению
 *
 * @param regexp объект работы с регулярными выражениями
 *
 */
static void matching(const regexp_t & regexp) noexcept {
	// Выводим заголовок примера
	cout << "== Match check" << endl;
	// Выполняем сборку регулярного выражения
	const auto exp = regexp.build("^\\d{1,3}(\\.\\d{1,3}){3}$");
	/**
	 * Если сборка регулярного выражения не выполнена
	 */
	if(!exp){
		// Выводим сообщение об ошибке сборки
		cout << "Expression not built: " << regexp.message() << endl;
		// Выходим из примера
		return;
	}
	/**
	 * Выполняем перебор проверяемых текстов
	 */
	for(const auto & text : {"192.168.0.1", "1200.1.1.1", "not an address"})
		// Выводим результат проверки соответствия текста выражению
		cout << text << " -> " << (regexp.test(text, exp) ? "matches" : "does not match") << endl;
	// Выводим разделитель примеров
	cout << endl;
}
/**
 * @brief Пример извлечения границ совпадения и захваченных групп
 *
 * @param regexp объект работы с регулярными выражениями
 *
 */
static void capturing(const regexp_t & regexp) noexcept {
	// Выводим заголовок примера
	cout << "== Match boundaries and captured groups" << endl;
	// Текст, по какому ведётся сопоставление
	const string text = "order 4815 dated 16.08.2026 for 2342 rubles";
	// Выполняем сборку регулярного выражения
	const auto exp = regexp.build("(\\d{2})\\.(\\d{2})\\.(\\d{4})");
	/**
	 * Если сборка регулярного выражения не выполнена
	 */
	if(!exp)
		// Выходим из примера
		return;
	// Набор границ совпадения и захваченных групп
	vector <pair <size_t, size_t>> bounds;
	/**
	 * Если совпадение обнаружено
	 *
	 * @details Первая пара границ - совпадение целиком, последующие -
	 *          захваченные группы в порядке открывающих скобок
	 */
	if(regexp.match(text, exp, bounds)){
		/**
		 * Выполняем перебор набора границ совпадения
		 */
		for(size_t i = 0; i < bounds.size(); i++){
			// Выводим номер границы и извлечённый по ней отрезок текста
			cout << (i == 0 ? "match" : "group " + to_string(i)) << ": "
			     << text.substr(bounds.at(i).first, bounds.at(i).second - bounds.at(i).first) << endl;
		}
	}
	// Выполняем извлечение захваченных групп текстом
	const auto captures = regexp.exec(text, exp);
	// Выводим количество извлечённых значений
	cout << "values extracted: " << captures.size() << endl;
	// Выводим разделитель примеров
	cout << endl;
}
/**
 * @brief Пример обращения к захваченным группам по названию
 *
 * @param regexp объект работы с регулярными выражениями
 *
 */
static void naming(const regexp_t & regexp) noexcept {
	// Выводим заголовок примера
	cout << "== Named groups" << endl;
	// Текст, по какому ведётся сопоставление
	const string text = "write to forman@anyks.com today";
	// Выполняем сборку регулярного выражения
	const auto exp = regexp.build("(?<user>[a-z]+)@(?<host>[a-z.]+)");
	/**
	 * Если сборка регулярного выражения не выполнена
	 */
	if(!exp)
		// Выходим из примера
		return;
	// Набор извлечённых значений именованных групп
	unordered_map <string, string> values;
	/**
	 * Если извлечение именованных групп выполнено
	 */
	if(regexp.exec(text, exp, values)){
		// Выводим извлечённое имя пользователя
		cout << "user: " << values["user"] << endl;
		// Выводим извлечённое имя узла
		cout << "host: " << values["host"] << endl;
	}
	// Набор границ совпадения и захваченных групп
	vector <pair <size_t, size_t>> bounds;
	/**
	 * Если совпадение обнаружено
	 *
	 * @details Извлечение отрезком текста избавляет от копирования: выдаётся
	 *          вид на исходный текст, а не его копия
	 */
	if(regexp.match(text, exp, bounds))
		// Выводим отрезок текста, захваченный группой по её названию
		cout << "capture(host): " << regexp.capture(text, bounds, exp, "host") << endl;
	// Выводим номер группы захвата по её названию
	cout << "user group number: " << regexp.group(exp, "user") << endl;
	// Выводим количество захватывающих групп выражения
	cout << "capture groups: " << regexp.captures(exp) << endl;
	// Выводим разделитель примеров
	cout << endl;
}
/**
 * @brief Пример режимов компиляции выражения
 *
 * @param regexp объект работы с регулярными выражениями
 *
 */
static void modes(const regexp_t & regexp) noexcept {
	// Выводим заголовок примера
	cout << "== Compilation modes" << endl;
	// Выполняем сборку выражения без учёта регистра символов
	const auto careless = regexp.build("hello", {regexp_t::flag_t::CASELESS, regexp_t::flag_t::UTF, regexp_t::flag_t::UCP});
	/**
	 * Если сборка выражения выполнена
	 */
	if(careless)
		// Выводим результат сопоставления текста в ином регистре
		cout << "CASELESS: " << (regexp.test("HELLO", careless) ? "matched" : "did not match") << endl;
	// Выполняем сборку выражения с привязками к границам строк
	const auto lines = regexp.build("^second$", {regexp_t::flag_t::MULTILINE});
	/**
	 * Если сборка выражения выполнена
	 */
	if(lines)
		// Выводим результат сопоставления многострочного текста
		cout << "MULTILINE: " << (regexp.test("first\nsecond\nthird", lines) ? "matched" : "did not match") << endl;
	/**
	 * Выполняем сборку выражения с порождением машинного кода
	 *
	 * @details Порождение машинного кода ускоряет сопоставление в разы, а на
	 *          выражениях с захватом - на порядок. Поведение выражения от режима
	 *          этого не зависит: сопоставитель порождённый и сопоставитель
	 *          программный выдают одно и то же.
	 *
	 */
	const auto machine = regexp.build("([a-z]+)=([0-9]+)", {regexp_t::flag_t::JIT});
	/**
	 * Если сборка выражения выполнена
	 */
	if(machine)
		// Выводим результат сопоставления выражением с порождённым кодом
		cout << "JIT: extracted values " << regexp.exec("count=42", machine).size() << endl;
	// Выводим разделитель примеров
	cout << endl;
}
/**
 * @brief Пример разбора ошибки сборки выражения
 *
 * @param regexp объект работы с регулярными выражениями
 *
 */
static void failure(const regexp_t & regexp) noexcept {
	// Выводим заголовок примера
	cout << "== Build error" << endl;
	// Выполняем сборку заведомо неверного регулярного выражения
	const auto exp = regexp.build("(?<name>[a-z]+");
	/**
	 * Если сборка регулярного выражения не выполнена
	 */
	if(!exp){
		// Выводим описание ошибки сборки выражения
		cout << "message: " << regexp.message() << endl;
		// Выводим положение ошибки в тексте выражения
		cout << "position: " << regexp.offset() << endl;
		// Выводим код ошибки сборки выражения
		cout << "code: " << static_cast <uint32_t> (regexp.error()) << endl;
	}
	// Выводим разделитель примеров
	cout << endl;
}
/**
 * @brief Пример записи собранных выражений и восстановления их из записи
 *
 * @param regexp объект работы с регулярными выражениями
 *
 */
static void storing(const regexp_t & regexp) noexcept {
	// Выводим заголовок примера
	cout << "== Compiled expression storage" << endl;
	// Создаём объект хранилища собранных выражений
	const regex::storage_t storage;
	// Набор собираемых выражений
	vector <regex::storage_t::exp_t> expressions;
	/**
	 * Выполняем перебор набора текстов выражений
	 */
	for(const auto & pattern : {"(?<user>[a-z]+)@(?<host>[a-z.]+)", "\\b\\d{4}-\\d{2}-\\d{2}\\b", "^[A-Z][a-z]+$"}){
		// Выполняем сборку очередного регулярного выражения
		const auto exp = regexp.build(pattern);
		/**
		 * Если сборка регулярного выражения выполнена
		 */
		if(exp)
			// Выполняем добавление собранного выражения в набор
			expressions.push_back(exp);
	}
	// Запись хранилища собранных выражений
	string record;
	/**
	 * Если запись собранных выражений выполнена
	 *
	 * @details Запись избавляет от повторной сборки выражений при следующем
	 *          запуске: восстановление из неё обходится в разы дешевле разбора
	 *          текста выражения
	 *
	 */
	if(storage.save(expressions, record)){
		// Выводим размер полученной записи
		cout << "expressions written " << expressions.size() << ", record size " << record.size() << " bytes" << endl;
		// Набор восстановленных выражений
		vector <regex::storage_t::exp_t> restored;
		/**
		 * Если восстановление собранных выражений выполнено
		 */
		if(storage.load(record, restored)){
			// Выводим количество восстановленных выражений
			cout << "expressions restored " << restored.size() << endl;
			// Выводим результат сопоставления восстановленным выражением
			cout << "match against restored: "
			     << (regexp.test("forman@anyks.com", restored.front()) ? "matched" : "did not match") << endl;
		// Если восстановление собранных выражений не выполнено
		} else
			// Выводим код ошибки восстановления записи
			cout << "record not restored, code " << static_cast <uint32_t> (storage.error()) << endl;
	}
	// Выводим разделитель примеров
	cout << endl;
}
/**
 * @brief Пример хранения записи собранных выражений в файловой системе
 *
 * @param regexp объект работы с регулярными выражениями
 *
 * @details Модуль регулярных выражений файловой системы не касается вовсе:
 *          хранилище отдаёт запись строкою байтов, а куда её деть - дело
 *          вызывающей стороны. Оттого модуль и собирается на голой машине,
 *          не завися ни от файловой системы, ни от стороннего хранилища
 *
 */
static void keeping(const regexp_t & regexp) noexcept {
	// Выводим заголовок примера
	cout << "== Saving the storage to the filesystem" << endl;
	// Создаём объект хранилища собранных выражений
	const regex::storage_t storage;
	// Создаём объект работы с файловой системой
	// Путь к файлу записи собранных выражений
	const string filename = "expressions.rex";
	// Набор собираемых выражений
	vector <regex::storage_t::exp_t> expressions;
	/**
	 * Выполняем перебор набора текстов выражений
	 */
	for(const auto & pattern : {"(?<user>[a-z]+)@(?<host>[a-z.]+)", "\\b\\d{4}-\\d{2}-\\d{2}\\b"}){
		// Выполняем сборку очередного регулярного выражения
		const auto exp = regexp.build(pattern);
		/**
		 * Если сборка регулярного выражения выполнена
		 */
		if(exp)
			// Выполняем добавление собранного выражения в набор
			expressions.push_back(exp);
	}
	// Запись хранилища собранных выражений
	string record;
	/**
	 * Если запись собранных выражений не выполнена
	 */
	if(!storage.save(expressions, record)){
		// Выводим код ошибки записи собранных выражений
		cout << "record not received, code " << static_cast <uint32_t> (storage.error()) << endl;
		// Выходим из примера
		return;
	}
	// Выполняем запись набора собранных выражений в файл
	awh::fs::write(filename, record.data(), record.size());
	// Выводим размер записанного файла
	cout << "written to file " << filename << ", size " << awh::fs::size(filename) << " bytes" << endl;
	// Прочитанная из файла запись собранных выражений
	string readed;
	/**
	 * Выполняем чтение записи собранных выражений из файла
	 *
	 * @details Файл читается ЦЕЛИКОМ: восстановление ходит по записи адресами
	 *          и смещениями, отчего разбор её по частям договором не
	 *          предусмотрен вовсе
	 *
	 */
	awh::fs::read(filename, readed);
	// Набор восстановленных выражений
	vector <regex::storage_t::exp_t> restored;
	/**
	 * Если восстановление собранных выражений выполнено
	 *
	 * @details Восстановление ведётся методом «adopt»: запись передаётся
	 *          хранилищу во владение, отчего копирования её не происходит вовсе -
	 *          восстановленные выражения обозревают участки прямо внутри неё.
	 *          Метод «load» ту же работу выполняет копией, а метод «restore»
	 *          принимает запись разделяемым владением, когда одною записью
	 *          пользуются несколько программ разом
	 *
	 */
	if(storage.adopt(::move(readed), restored)){
		// Выводим количество восстановленных выражений
		cout << "expressions restored " << restored.size() << endl;
		// Выводим результат сопоставления восстановленным выражением
		cout << "match against restored: "
		     << (regexp.test("forman@anyks.com", restored.front()) ? "matched" : "did not match") << endl;
	// Если восстановление собранных выражений не выполнено
	} else cout << "record not restored, code " << static_cast <uint32_t> (storage.error()) << endl;
	/**
	 * Признак доверия порождённому машинному коду записи
	 *
	 * @details Порождённый машинный код запись несёт, однако по умолчанию
	 *          восстановление его НЕ берёт, а порождает заново: код исполняется,
	 *          а не разбирается, и проверить его нечем - проверить можно данные,
	 *          но не команды. Взводить признак допустимо лишь тогда, когда файл
	 *          лежит там, куда посторонний не пишет; выигрыш - около двенадцати
	 *          микросекунд на выражение
	 *
	 */
	// storage.trusted(true);
	// Выполняем удаление файла записи собранных выражений
	awh::fs::unlink(filename);
	// Выводим разделитель примеров
	cout << endl;
}
/**
 * @brief Главная функция приложения
 *
 * @return код выхода из приложения
 *
 */
int32_t main(){
	/**
	 * Выполняем заведение модуля ядра первым делом
	 *
	 * @note Заведение захватывает выдачу памяти процесса и обязано идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 */
	fmk::initialize();
	// Создаём объект работы с регулярными выражениями
	regexp_t regexp;
	// Выполняем пример проверки соответствия текста выражению
	matching(regexp);
	// Выполняем пример извлечения границ совпадения и захваченных групп
	capturing(regexp);
	// Выполняем пример обращения к захваченным группам по названию
	naming(regexp);
	// Выполняем пример режимов компиляции выражения
	modes(regexp);
	// Выполняем пример разбора ошибки сборки выражения
	failure(regexp);
	// Выполняем пример записи собранных выражений
	storing(regexp);
	// Выполняем пример хранения записи собранных выражений в файловой системе
	keeping(regexp);
	// Выполняем очистку памяти собранных выражений
	regexp.clear();
	// Выводим результат работы приложения
	return EXIT_SUCCESS;
}

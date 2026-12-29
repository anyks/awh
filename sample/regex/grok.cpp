/**
 * @file grok.cpp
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
 * @brief Пример разбора текста по шаблонам Grok — извлечение именованных полей
 *        встроенными шаблонами, объявление шаблонов своих, виды значений полей,
 *        вывод разобранного текста кодеком JSON и запись собранных шаблонов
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
#include "../../include/regex/grok/grok.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * @brief Пример извлечения полей встроенными шаблонами
 *
 * @param grok объект разбора текста по шаблонам Grok
 *
 */
static void builtin(const grok_t & grok) noexcept {
	// Выводим заголовок примера
	cout << "== Built-in patterns" << endl;
	// Запись журнала веб-сервера, подлежащая разбору
	const string text = "127.0.0.1 - frank [10/Oct/2000:13:55:36 -0700] \"GET /apache_pb.gif HTTP/1.0\" 200 2326";
	/**
	 * Выполняем сборку шаблона Grok
	 *
	 * @details Ссылка вида «%{NAME}» разворачивается текстом шаблона реестра,
	 *          а вид «%{NAME:поле}» вдобавок даёт захвату название
	 *
	 */
	const auto exp = grok.build("%{COMMONAPACHELOG}");
	/**
	 * Если сборка шаблона Grok не выполнена
	 */
	if(!exp){
		// Выводим код ошибки сборки шаблона
		cout << "pattern not built, code " << static_cast <uint32_t> (grok.error()) << endl;
		// Выходим из примера
		return;
	}
	// Набор извлечённых значений полей
	unordered_map <string, string> values;
	/**
	 * Если извлечение полей выполнено
	 */
	if(grok.exec(text, exp, values)){
		/**
		 * Выполняем перебор набора полей шаблона
		 *
		 * @details Перебор ведётся набором полей, а не набором извлечённых
		 *          значений: он хранит порядок объявления полей, тогда как
		 *          отображение значений порядка не хранит вовсе
		 *
		 */
		for(const auto & field : grok.fields(exp))
			// Выводим название поля и извлечённое по нему значение
			cout << field.name << ": " << values[field.name] << endl;
	}
	// Выводим разделитель примеров
	cout << endl;
}
/**
 * @brief Пример объявления шаблонов своих
 *
 * @param grok объект разбора текста по шаблонам Grok
 *
 */
static void custom(grok_t & grok) noexcept {
	// Выводим заголовок примера
	cout << "== Custom patterns" << endl;
	/**
	 * Выполняем наполнение реестра набором шаблонов из текста
	 *
	 * @details Набор записывается построчно видом «НАЗВАНИЕ выражение», и
	 *          шаблон вправе ссылаться на шаблоны, объявленные и выше, и ниже
	 *
	 */
	const size_t accepted = grok.read(
		"UNIT (?:bytes|KB|MB|GB)\n"
		"VOLUME %{NUMBER:size:float} ?%{UNIT:unit}\n"
	);
	// Выводим количество шаблонов, принятых реестром
	cout << "patterns accepted: " << accepted << endl;
	// Выводим результат проверки наличия шаблона в реестре
	cout << "VOLUME pattern known: " << (grok.has("VOLUME") ? "yes" : "no") << endl;
	// Выводим текст шаблона реестра
	cout << "VOLUME text: " << grok.pattern("VOLUME") << endl;
	// Выполняем сборку шаблона Grok со ссылкой на объявленный шаблон
	const auto exp = grok.build("transferred %{VOLUME} in %{NUMBER:seconds:float} s");
	/**
	 * Если сборка шаблона Grok не выполнена
	 */
	if(!exp){
		// Выводим код ошибки сборки шаблона
		cout << "pattern not built, code " << static_cast <uint32_t> (grok.error()) << endl;
		// Выходим из примера
		return;
	}
	// Набор извлечённых значений полей
	vector <grok::value_t> values;
	/**
	 * Если извлечение полей выполнено
	 *
	 * @details Извлечение набором значений хранит вид поля, объявленный третьей
	 *          частью ссылки: «%{NUMBER:размер:float}». Приведением значения
	 *          модуль не занимается - захват выдаётся текстом всегда, а вид
	 *          нужен потребителю для выбора представления
	 *
	 */
	if(grok.exec("transferred 12.5 MB in 3.2 s", exp, values)){
		/**
		 * Выполняем перебор набора извлечённых значений
		 */
		for(const auto & value : values){
			// Выводим название поля, вид его и извлечённое значение
			cout << value.name << " (" << (value.kind == grok::kind_t::FLOATING ? "float" :
			 (value.kind == grok::kind_t::INTEGER ? "integer" : "text")) << "): " << value.value << endl;
		}
	}
	// Выводим разделитель примеров
	cout << endl;
}
/**
 * @brief Пример вывода разобранного текста кодеком JSON
 *
 * @param grok объект разбора текста по шаблонам Grok
 *
 */
static void encoding(const grok_t & grok) noexcept {
	// Выводим заголовок примера
	cout << "== JSON codec output" << endl;
	// Выполняем сборку шаблона Grok
	const auto exp = grok.build("%{IP:client} %{WORD:method} %{URIPATHPARAM:request} %{INT:code:int}");
	/**
	 * Если сборка шаблона Grok не выполнена
	 */
	if(!exp)
		// Выходим из примера
		return;
	// Разобранный текст значением кодека JSON
	grok::json_t result;
	/**
	 * Если разбор текста выполнен
	 *
	 * @details Вид поля определяет представление значения: поле вида «int»
	 *          выводится числом, а не строкой. Надстройка отдаёт значение
	 *          кодека, а не текст: из значения доступен и точный вид данных,
	 *          и вывод текстом любого облика.
	 *
	 */
	if(grok.json("10.0.0.7 GET /index.html?a=1 200", exp, result))
		// Выводим разобранный текст в виде JSON
		cout << result.dump(codec::json::format_t::PRETTY) << endl;
	// Выводим разделитель примеров
	cout << endl;
}
/**
 * @brief Пример записи собранных шаблонов и восстановления их из записи
 *
 * @param grok объект разбора текста по шаблонам Grok
 *
 */
static void storing(const grok_t & grok) noexcept {
	// Выводим заголовок примера
	cout << "== Saving collected patterns" << endl;
	// Запись собранных шаблонов
	string record;
	/**
	 * Если запись собранных шаблонов выполнена
	 *
	 * @details Запись несёт и собранные выражения, и описания полей, отчего
	 *          восстановление из неё избавляет от разбора текста шаблонов
	 *          и от разворачивания ссылок
	 *
	 */
	if(grok.save({"%{IP:client} %{WORD:method}", "%{TIMESTAMP_ISO8601:time}"}, record)){
		// Выводим размер полученной записи
		cout << "record size " << record.size() << " bytes" << endl;
		// Набор восстановленных шаблонов
		vector <grok_t::exp_t> restored;
		/**
		 * Если восстановление собранных шаблонов выполнено
		 */
		if(grok.load(record, restored)){
			// Выводим количество восстановленных шаблонов
			cout << "patterns restored " << restored.size() << endl;
			// Набор извлечённых значений полей
			unordered_map <string, string> values;
			/**
			 * Если извлечение полей восстановленным шаблоном выполнено
			 */
			if(grok.exec("10.0.0.7 POST", restored.front(), values))
				// Выводим значения полей, извлечённые восстановленным шаблоном
				cout << "client: " << values["client"] << ", method: " << values["method"] << endl;
		// Если восстановление собранных шаблонов не выполнено
		} else
			// Выводим код ошибки восстановления записи
			cout << "record not restored, code " << static_cast <uint32_t> (grok.error()) << endl;
	}
	// Выводим разделитель примеров
	cout << endl;
}
/**
 * @brief Пример хранения записи собранных шаблонов в файловой системе
 *
 * @param grok объект разбора текста по шаблонам Grok
 *
 * @details Файловой системы модуль не касается вовсе: запись отдаётся строкою
 *          байтов, а куда её деть - дело вызывающей стороны. Тем же порядком
 *          устроено и чтение шаблонов из каталога: обход каталога ведёт
 *          вызывающая сторона пространством имён «awh::fs», а сюда подаётся уже текст
 *
 */
static void keeping(grok_t & grok) noexcept {
	// Выводим заголовок примера
	cout << "== Saving patterns to the filesystem" << endl;
	// Создаём объект работы с файловой системой
	// Путь к файлу записи собранных шаблонов
	const string filename = "patterns.grok";
	// Запись собранных шаблонов
	string record;
	/**
	 * Если запись собранных шаблонов не выполнена
	 */
	if(!grok.save({"%{IP:client} %{WORD:method}", "%{TIMESTAMP_ISO8601:time}"}, record)){
		// Выводим код ошибки записи собранных шаблонов
		cout << "record not received, code " << static_cast <uint32_t> (grok.error()) << endl;
		// Выходим из примера
		return;
	}
	// Выполняем запись набора собранных шаблонов в файл
	awh::fs::write(filename, record.data(), record.size());
	// Выводим размер записанного файла
	cout << "written to file " << filename << ", size " << awh::fs::size(filename) << " bytes" << endl;
	// Прочитанная из файла запись собранных шаблонов
	string readed;
	/**
	 * Выполняем чтение записи собранных шаблонов из файла
	 *
	 * @details Файл читается ЦЕЛИКОМ: восстановление ходит по записи адресами
	 *          и смещениями, отчего разбор её по частям договором не
	 *          предусмотрен вовсе
	 *
	 */
	awh::fs::read(filename, readed);
	/**
	 * Признак доверия порождённому машинному коду записи
	 *
	 * @details Порождённый машинный код запись несёт, однако по умолчанию
	 *          восстановление его НЕ берёт, а порождает заново: код исполняется,
	 *          а не разбирается, и проверить его нечем. Взводить признак
	 *          допустимо лишь тогда, когда файл лежит там, куда посторонний
	 *          не пишет - иначе доверие оборачивается исполнением чужих команд
	 *
	 */
	// grok.trusted(true);
	// Набор восстановленных шаблонов
	vector <grok_t::exp_t> restored;
	/**
	 * Если восстановление собранных шаблонов выполнено
	 */
	if(grok.load(readed, restored)){
		// Выводим количество восстановленных шаблонов
		cout << "patterns restored " << restored.size() << endl;
		// Набор извлечённых значений полей
		unordered_map <string, string> values;
		/**
		 * Если извлечение полей восстановленным шаблоном выполнено
		 */
		if(grok.exec("10.0.0.7 POST", restored.front(), values))
			// Выводим значения полей, извлечённые восстановленным шаблоном
			cout << "client: " << values["client"] << ", method: " << values["method"] << endl;
	// Если восстановление собранных шаблонов не выполнено
	} else cout << "record not restored, code " << static_cast <uint32_t> (grok.error()) << endl;
	// Выполняем удаление файла записи собранных шаблонов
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
	// Создаём объект разбора текста по шаблонам Grok
	grok_t grok;
	// Выводим количество шаблонов реестра
	cout << "patterns in registry: " << grok.patterns().size() << endl << endl;
	// Выполняем пример извлечения полей встроенными шаблонами
	builtin(grok);
	// Выполняем пример объявления шаблонов своих
	custom(grok);
	// Выполняем пример вывода разобранного текста кодеком JSON
	encoding(grok);
	// Выполняем пример записи собранных шаблонов
	storing(grok);
	// Выполняем пример хранения записи собранных шаблонов в файловой системе
	keeping(grok);
	/**
	 * Выполняем возврат реестра к набору встроенных шаблонов
	 *
	 * @details Сброс убирает шаблоны, объявленные потребителем, а очистка
	 *          методом «clear» опорожняет реестр целиком
	 *
	 */
	grok.reset();
	// Выводим количество шаблонов реестра по возвращении его к набору встроенных
	cout << "patterns after reset: " << grok.patterns().size() << endl;
	// Выводим результат работы приложения
	return EXIT_SUCCESS;
}
